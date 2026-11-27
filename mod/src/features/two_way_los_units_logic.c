/* Drawn units: the pure pair cache, its work order, each enemy's decision and the fog stamps; and the readers of
 * CombatZone's lists. */
#include "two_way_los_units.h"
#include <math.h>
#include <stdlib.h>
#include <string.h>

/* ---- the fog's cells ------------------------------------------------------------------------------------------ */
/* Mathf.RoundToInt is (int)Math.Round((double)f), which rounds a tie to the even neighbour. */
int wl3_lu_round_to_int(float f) {
    double d=(double)f,whole,frac=modf(d,&whole);
    if(frac==0.5 || frac==-0.5)return (int)(fmod(whole,2.0)!=0.0?whole+(frac>0.0?1.0:-1.0):whole);
    return (int)(d>=0.0?floor(d+0.5):ceil(d-0.5));
}
static int clampi(int v,int lo,int hi) {return v<lo?lo:v>hi?hi:v;}
static int axis(const wl3_lu_grid *g,float v,float origin) {return clampi(wl3_lu_round_to_int((v-origin)*g->factor),0,g->max);}
size_t wl3_lu_cell(const wl3_lu_grid *g,float x,float z) {
    return (size_t)g->size*(size_t)axis(g,z,g->origin_z)+(size_t)axis(g,x,g->origin_x);
}
size_t wl3_lu_footprint(const wl3_lu_grid *g,wl3_los_v3 at,float half,size_t *out,size_t capacity) {
    int x0=axis(g,at.x-half,g->origin_x),x1=axis(g,at.x+half,g->origin_x);
    int z0=axis(g,at.z-half,g->origin_z),z1=axis(g,at.z+half,g->origin_z),x,z;size_t n=0;
    for(z=z0;z<=z1;++z)for(x=x0;x<=x1 && n<capacity;++x)out[n++]=(size_t)g->size*(size_t)z+(size_t)x;
    return n;
}
float wl3_lu_half_extent(int square_shape) {
    switch(square_shape) {
    case 1:return 1.5f*WL3_LU_SQUARE_M;            /* ThreeByThree */
    case 2:case 3:return 2.5f*WL3_LU_SQUARE_M;     /* FiveByFive, ThreeByFive (its long side) */
    default:return 0.5f*WL3_LU_SQUARE_M;           /* One */
    }
}

/* ---- stamps, kept sorted by cell -------------------------------------------------------------------------------- */
static size_t stamp_at(const wl3_lu_stamps *st,size_t cell,int *found) {
    size_t lo=0,hi=st->n;
    while(lo<hi) {size_t mid=(lo+hi)/2;if(st->s[mid].cell<cell)lo=mid+1;else hi=mid;}
    *found=lo<st->n && st->s[lo].cell==cell;
    return lo;
}
size_t wl3_lu_stamp_apply(wl3_lu_stamps *st,const size_t *want,size_t n,unsigned char *r,size_t cells) {
    static wl3_lu_stamp next[WL3_LU_MAX_STAMPS];
    size_t i=0,j=0,k=0,writes=0;
    while(i<st->n || j<n) {
        if(j>=n || (i<st->n && st->s[i].cell<want[j])) {
            if(st->s[i].cell<cells){r[st->s[i].cell*4]=st->s[i].saved;++writes;}
            ++i;
        } else if(i>=st->n || want[j]<st->s[i].cell) {
            if(want[j]<cells) {
                if(k<WL3_LU_MAX_STAMPS) {
                    next[k].cell=want[j];next[k++].saved=r[want[j]*4];r[want[j]*4]=(unsigned char)WL3_LU_STAMPED;++writes;
                } else ++st->dropped;
            }
            ++j;
        } else {
            if(k<WL3_LU_MAX_STAMPS)next[k++]=st->s[i];
            ++i;++j;
        }
    }
    memcpy(st->s,next,k*sizeof(next[0]));st->n=k;
    return writes;
}
int wl3_lu_stamp_one(wl3_lu_stamps *st,size_t cell,unsigned char *r,size_t cells) {
    int found;size_t at=stamp_at(st,cell,&found);
    if(found || cell>=cells)return 0;
    if(st->n>=WL3_LU_MAX_STAMPS){++st->dropped;return 0;}
    memmove(&st->s[at+1],&st->s[at],(st->n-at)*sizeof(st->s[0]));
    st->s[at].cell=cell;st->s[at].saved=r[cell*4];r[cell*4]=(unsigned char)WL3_LU_STAMPED;++st->n;
    return 1;
}
void wl3_lu_stamps_forget(wl3_lu_stamps *st) {st->n=0;}
unsigned char wl3_lu_fog_byte(const wl3_lu_stamps *st,size_t cell,const unsigned char *r) {
    int found;size_t at=stamp_at(st,cell,&found);
    return found?st->s[at].saved:r[cell*4];
}
int wl3_lu_stamped(const wl3_lu_stamps *st,size_t cell) {int found;(void)stamp_at(st,cell,&found);return found;}
static int cell_order(const void *a,const void *b) {
    size_t x=*(const size_t *)a,y=*(const size_t *)b;return x<y?-1:x>y;
}
size_t wl3_lu_sort_cells(size_t *cells,size_t n) {
    size_t i,k=0;
    qsort(cells,n,sizeof(*cells),cell_order);
    for(i=0;i<n;++i)if(!k || cells[i]!=cells[k-1])cells[k++]=cells[i];
    return k;
}

/* ---- units, fights and keys ------------------------------------------------------------------------------------- */
void wl3_lu_reset(wl3_lu_cache *c) {memset(c,0,sizeof(*c));}
static long square_of(float v) {return (long)floorf(v/WL3_LU_SQUARE_M+0.5f);}
static int same_square(wl3_los_v3 a,wl3_los_v3 b) {
    return square_of(a.x)==square_of(b.x) && square_of(a.y)==square_of(b.y) && square_of(a.z)==square_of(b.z);
}
static float distance2(wl3_los_v3 a,wl3_los_v3 b) {float x=a.x-b.x,y=a.y-b.y,z=a.z-b.z;return x*x+y*y+z*z;}
static int resampled(const wl3_lu_unit *u,wl3_los_v3 eye) {
    return !same_square(eye,u->key_eye) ||
        (distance2(eye,u->eye)<=WL3_LU_STILL_M*WL3_LU_STILL_M && distance2(eye,u->key_eye)>WL3_LU_SETTLE_M*WL3_LU_SETTLE_M);
}
static wl3_lu_unit *units_of(wl3_lu_cache *c,wl3_lu_side side,size_t *count) {
    *count=side==WL3_LU_PARTY?WL3_LU_MAX_PARTY:WL3_LU_MAX_ENEMIES;
    return side==WL3_LU_PARTY?c->party:c->enemy;
}
int wl3_lu_find(const wl3_lu_cache *c,wl3_lu_side side,const void *mob) {
    size_t i,n;const wl3_lu_unit *u=units_of((wl3_lu_cache *)c,side,&n);
    if(!mob)return -1;
    for(i=0;i<n;++i)if(u[i].mob==mob)return (int)i;
    return -1;
}
int wl3_lu_find_renderer(const wl3_lu_cache *c,const void *renderer) {
    size_t i;
    if(!renderer)return -1;
    for(i=0;i<WL3_LU_MAX_ENEMIES;++i)if(c->enemy[i].mob && c->enemy[i].renderer==renderer)return (int)i;
    return -1;
}
static int zone_slot(wl3_lu_cache *c,const void *zone,uint32_t id) {
    size_t i;int free_slot=-1;
    for(i=0;i<WL3_LU_MAX_ZONES;++i) {
        if(c->zone[i].zone==zone)return (int)i;
        if(!c->zone[i].zone && free_slot<0)free_slot=(int)i;
    }
    if(free_slot>=0) {memset(&c->zone[free_slot],0,sizeof(c->zone[0]));c->zone[free_slot].zone=zone;c->zone[free_slot].id=id;}
    return free_slot;
}
static void bump(wl3_lu_cache *c,int zone,wl3_lu_trigger by) {
    ++c->zone[zone].counter;c->zone[zone].counter_seq=++c->seq;++c->zone[zone].stats.counter_moves[by];
}
static void forget_pairs(wl3_lu_cache *c,wl3_lu_side side,size_t slot) {
    size_t i;
    if(side==WL3_LU_PARTY)for(i=0;i<WL3_LU_MAX_ENEMIES;++i)c->pair[slot][i].result=-1;
    else for(i=0;i<WL3_LU_MAX_PARTY;++i)c->pair[i][slot].result=-1;
}
static void enter(wl3_lu_cache *c,wl3_lu_side side,size_t slot,const wl3_lu_seen *s,int zone) {
    size_t n;wl3_lu_unit *u=&units_of(c,side,&n)[slot];
    memset(u,0,sizeof(*u));
    u->mob=s->mob;u->renderer=s->renderer;u->zone=zone;u->down=s->down;u->rule_on=s->rule_on;u->seen=1;
    u->eye=u->key_eye=s->eye;u->decision=WL3_LU_FOG;
    forget_pairs(c,side,slot);
    bump(c,zone,WL3_LU_BY_UNIT);
}
static void update(wl3_lu_cache *c,wl3_lu_unit *u,const wl3_lu_seen *s,int zone,wl3_lu_changes *ch) {
    if(u->zone!=zone){bump(c,u->zone,WL3_LU_BY_UNIT);bump(c,zone,WL3_LU_BY_UNIT);u->zone=zone;++ch->entered;++ch->left;}
    if(u->down!=s->down){bump(c,zone,WL3_LU_BY_UNIT);u->down=s->down;++ch->state_changed;}
    if(resampled(u,s->eye)){u->key_eye=s->eye;u->key_seq=++c->seq;++ch->moved;}
    u->eye=s->eye;u->renderer=s->renderer;u->rule_on=s->rule_on;u->seen=1;
}
static void left_out(wl3_lu_cache *c,const wl3_lu_seen *s,wl3_lu_changes *ch) {
    ++ch->over_capacity;
    if(s->side==WL3_LU_PARTY)c->party_left_out=1;
}
static void observe_one(wl3_lu_cache *c,const wl3_lu_seen *s,wl3_lu_changes *ch) {
    size_t n,i;wl3_lu_unit *units=units_of(c,s->side,&n);int slot=wl3_lu_find(c,s->side,s->mob),zone;
    if(slot>=0 && units[slot].seen)return;
    if(slot<0)for(i=0;i<n && slot<0;++i)if(!units[i].mob)slot=(int)i;
    if(slot<0 || (zone=zone_slot(c,s->zone,s->zone_id))<0){left_out(c,s,ch);return;}
    if(units[slot].mob){update(c,&units[slot],s,zone,ch);return;}
    enter(c,s->side,(size_t)slot,s,zone);++ch->entered;
}
static void leave_unseen(wl3_lu_cache *c,wl3_lu_side side,wl3_lu_changes *ch) {
    size_t n,i;wl3_lu_unit *units=units_of(c,side,&n);
    for(i=0;i<n;++i) {
        if(!units[i].mob)continue;
        if(units[i].seen){units[i].seen=0;continue;}
        bump(c,units[i].zone,WL3_LU_BY_UNIT);forget_pairs(c,side,i);memset(&units[i],0,sizeof(units[i]));++ch->left;
    }
}
/* Units that entered this frame get one sequence number after every counter move of the frame, so their pairs come
 * ahead of the pairs their entry invalidated and tie among themselves. */
static void sequence_entries(wl3_lu_cache *c) {
    size_t i;uint32_t s=0;
    for(i=0;i<WL3_LU_MAX_PARTY;++i)if(c->party[i].mob && !c->party[i].key_seq)c->party[i].key_seq=s?s:(s=++c->seq);
    for(i=0;i<WL3_LU_MAX_ENEMIES;++i)if(c->enemy[i].mob && !c->enemy[i].key_seq)c->enemy[i].key_seq=s?s:(s=++c->seq);
}
static int zone_used(const wl3_lu_cache *c,int zone) {
    size_t i;
    for(i=0;i<WL3_LU_MAX_PARTY;++i)if(c->party[i].mob && c->party[i].zone==zone)return 1;
    for(i=0;i<WL3_LU_MAX_ENEMIES;++i)if(c->enemy[i].mob && c->enemy[i].zone==zone)return 1;
    return 0;
}
wl3_lu_changes wl3_lu_observe(wl3_lu_cache *c,const wl3_lu_seen *seen,size_t n,wl3_lu_zone *ended,size_t ended_capacity,
                              size_t *ended_count) {
    wl3_lu_changes ch;size_t i;
    memset(&ch,0,sizeof(ch));
    if(ended_count)*ended_count=0;
    c->party_left_out=0;
    for(i=0;i<n;++i)if(seen[i].mob && seen[i].zone)observe_one(c,&seen[i],&ch);
    leave_unseen(c,WL3_LU_PARTY,&ch);leave_unseen(c,WL3_LU_ENEMY,&ch);
    sequence_entries(c);
    for(i=0;i<WL3_LU_MAX_ZONES;++i) {
        if(!c->zone[i].zone || zone_used(c,(int)i))continue;
        if(ended && ended_count && *ended_count<ended_capacity)ended[(*ended_count)++]=c->zone[i];
        memset(&c->zone[i],0,sizeof(c->zone[i]));
    }
    return ch;
}
void wl3_lu_blockers_changed(wl3_lu_cache *c,wl3_lu_trigger by) {
    size_t i;
    for(i=0;i<WL3_LU_MAX_ZONES;++i)if(c->zone[i].zone)bump(c,(int)i,by);
}
int wl3_lu_pair_current(const wl3_lu_cache *c,size_t party,size_t enemy) {
    const wl3_lu_unit *p=&c->party[party],*e=&c->enemy[enemy];const wl3_lu_pair *k=&c->pair[party][enemy];
    return p->mob && e->mob && k->result>=0 && wl3_los_same_point(k->party_eye,p->key_eye) &&
        wl3_los_same_point(k->enemy_eye,e->key_eye) && k->party_counter==c->zone[p->zone].counter &&
        k->enemy_counter==c->zone[e->zone].counter;
}

/* ---- the work order ------------------------------------------------------------------------------------------- */
static uint32_t max2(uint32_t a,uint32_t b) {return a>b?a:b;}
static int work_order(const void *pa,const void *pb) {
    const wl3_lu_work *a=pa,*b=pb;
    if(a->due!=b->due)return a->due?1:-1;
    if(!a->due && a->invalidated!=b->invalidated)return a->invalidated>b->invalidated?-1:1;
    if(a->due && a->computed_ms!=b->computed_ms)return a->computed_ms<b->computed_ms?-1:1;
    if(a->distance2!=b->distance2)return a->distance2<b->distance2?-1:1;
    if(a->party!=b->party)return a->party<b->party?-1:1;
    return a->enemy<b->enemy?-1:a->enemy>b->enemy;
}
size_t wl3_lu_plan(const wl3_lu_cache *c,uint64_t now_ms,wl3_lu_work *out,size_t capacity,size_t *rule_on_pairs) {
    size_t p,e,n=0,all=0;
    for(p=0;p<WL3_LU_MAX_PARTY;++p)for(e=0;e<WL3_LU_MAX_ENEMIES;++e) {
        const wl3_lu_unit *pu=&c->party[p],*eu=&c->enemy[e];wl3_lu_work w;
        if(!pu->mob || !eu->mob || !eu->rule_on)continue;
        ++all;
        if(n>=capacity)continue;
        memset(&w,0,sizeof(w));
        if(!wl3_lu_pair_current(c,p,e))w.invalidated=max2(max2(pu->key_seq,eu->key_seq),
            max2(c->zone[pu->zone].counter_seq,c->zone[eu->zone].counter_seq));
        else if(now_ms-c->pair[p][e].computed_ms>=WL3_LU_RECHECK_MS){w.due=1;w.computed_ms=c->pair[p][e].computed_ms;}
        else continue;
        w.party=(unsigned char)p;w.enemy=(unsigned char)e;w.distance2=distance2(pu->key_eye,eu->key_eye);
        out[n++]=w;
    }
    qsort(out,n,sizeof(*out),work_order);
    if(rule_on_pairs)*rule_on_pairs=all;
    return n;
}
size_t wl3_lu_recheck_quota(size_t rows,uint64_t frame_ms) {
    uint64_t q=((uint64_t)rows*frame_ms+WL3_LU_RECHECK_MS-1)/WL3_LU_RECHECK_MS;
    return (size_t)(q<rows?q:rows);
}
void wl3_lu_record(wl3_lu_cache *c,wl3_lu_work w,int shares,uint64_t now_ms,uint64_t cost_us) {
    wl3_lu_pair *k=&c->pair[w.party][w.enemy];const wl3_lu_unit *p=&c->party[w.party],*e=&c->enemy[w.enemy];
    wl3_lu_stats *s;
    if(!p->mob || !e->mob)return;
    k->party_eye=p->key_eye;k->enemy_eye=e->key_eye;
    k->party_counter=c->zone[p->zone].counter;k->enemy_counter=c->zone[e->zone].counter;
    k->result=(signed char)(shares!=0);k->computed_ms=now_ms;
    s=&c->zone[e->zone].stats;++s->recomputes;
    if(!wl3_lu_clock_stepped_back(cost_us) && cost_us>s->max_pair_us)s->max_pair_us=cost_us;
}
wl3_lu_slice wl3_lu_slice_begin(wl3_lu_slice_rule rule,uint64_t deadline_us) {
    wl3_lu_slice s;
    s.rule=rule;s.deadline_us=deadline_us;s.last_us=0;s.dearest_us=0;
    return s;
}
static uint64_t next_piece_us(const wl3_lu_slice *s) {
    switch(s->rule) {
    case WL3_LU_SLICE_DEAREST: return s->dearest_us>WL3_LU_PIECE_FLOOR_US?s->dearest_us:WL3_LU_PIECE_FLOOR_US;
    case WL3_LU_SLICE_LAST: return s->last_us;
    }
    return UINT64_MAX;
}
/* Compared as the time left, not as now + piece: a clock read that stepped back makes a piece's cost wrap to nearly
 * 2^64, which then stops the slice instead of wrapping the sum past the deadline for the rest of the frame. */
int wl3_lu_slice_continue(const wl3_lu_slice *s,uint64_t now_us) {
    return now_us<=s->deadline_us && s->deadline_us-now_us>=next_piece_us(s);
}
void wl3_lu_slice_note(wl3_lu_slice *s,uint64_t cost_us) {
    s->last_us=cost_us;
    if(cost_us>s->dearest_us)s->dearest_us=cost_us;
}
const char *wl3_lu_slice_rule_name(wl3_lu_slice_rule rule) {
    switch(rule) {
    case WL3_LU_SLICE_DEAREST: return "dearest";
    case WL3_LU_SLICE_LAST: return "last";
    }
    return "?";
}
const char *wl3_lu_slice_label(unsigned rules) {
    switch(rules) {
    case 0: return "none";
    case 1u<<WL3_LU_SLICE_DEAREST: return wl3_lu_slice_rule_name(WL3_LU_SLICE_DEAREST);
    case 1u<<WL3_LU_SLICE_LAST: return wl3_lu_slice_rule_name(WL3_LU_SLICE_LAST);
    default: return "mixed";
    }
}
int wl3_lu_clock_stepped_back(uint64_t difference_us) {return difference_us>UINT64_MAX/2;}
void wl3_lu_note_frame(wl3_lu_cache *c,uint64_t elapsed_us,uint64_t budget_us,wl3_lu_slice_rule rule) {
    size_t i;
    for(i=0;i<WL3_LU_MAX_ZONES;++i) {
        wl3_lu_stats *s=&c->zone[i].stats;
        if(!c->zone[i].zone)continue;
        ++s->frames;s->slices|=1u<<rule;
        if(wl3_lu_clock_stepped_back(elapsed_us))continue;
        if(elapsed_us>budget_us)++s->frames_over_budget;
        if(elapsed_us>s->max_frame_us)s->max_frame_us=elapsed_us;
    }
}

/* ---- decisions ------------------------------------------------------------------------------------------------ */
wl3_lu_decision wl3_lu_decide(const wl3_lu_cache *c,size_t enemy,uint64_t now_ms) {
    const wl3_lu_unit *e=&c->enemy[enemy];size_t p;int computed=0,unknown=0;
    if(!e->mob || !e->rule_on)return WL3_LU_FOG;
    if(e->reveal_until>now_ms)return WL3_LU_DRAWN;
    if(c->party_left_out)return WL3_LU_FOG;
    for(p=0;p<WL3_LU_MAX_PARTY;++p) {
        if(!c->party[p].mob)continue;
        if(c->pair[p][enemy].result==1)return WL3_LU_DRAWN;
        if(c->pair[p][enemy].result<0)unknown=1;else computed=1;
    }
    if(!computed)return WL3_LU_FOG;
    return unknown?e->decision:WL3_LU_HIDDEN;
}
size_t wl3_lu_refold(wl3_lu_cache *c,uint64_t now_ms,size_t *changed,size_t capacity) {
    size_t e,n=0;
    for(e=0;e<WL3_LU_MAX_ENEMIES;++e) {
        wl3_lu_decision d;
        if(!c->enemy[e].mob)continue;
        d=wl3_lu_decide(c,e,now_ms);
        if(d==c->enemy[e].decision)continue;
        c->enemy[e].decision=d;
        if(n<capacity)changed[n++]=e;
    }
    return n;
}
int wl3_lu_reveal(wl3_lu_cache *c,const void *mob,uint64_t now_ms) {
    int e=wl3_lu_find(c,WL3_LU_ENEMY,mob);
    if(e<0 || !c->enemy[e].rule_on)return 0;
    c->enemy[e].reveal_until=now_ms+WL3_LU_REVEAL_MS;
    ++c->zone[c->enemy[e].zone].stats.reveals;
    return 1;
}
void wl3_lu_note_draw(wl3_lu_cache *c,size_t enemy,wl3_lu_decision decision,int fog_visible,uint64_t now_ms) {
    wl3_lu_unit *e=&c->enemy[enemy];wl3_lu_stats *s;
    if(!e->mob)return;
    s=&c->zone[e->zone].stats;
    if(decision==WL3_LU_DRAWN && !fog_visible && e->reveal_until<=now_ms && !(e->counted&WL3_LU_COUNTED_DRAWN)) {
        e->counted|=WL3_LU_COUNTED_DRAWN;++s->enemies_drawn_by_rule;
    } else if(decision==WL3_LU_HIDDEN && fog_visible && !(e->counted&WL3_LU_COUNTED_HIDDEN)) {
        e->counted|=WL3_LU_COUNTED_HIDDEN;++s->enemies_hidden_by_rule;
    }
}
void wl3_lu_note_renderer(wl3_lu_cache *c,size_t enemy,int hidden_by_rule) {
    if(c->enemy[enemy].mob)c->enemy[enemy].hidden_by_rule=hidden_by_rule;
}
int wl3_lu_reader_hidden(const wl3_lu_cache *c,size_t enemy) {
    const wl3_lu_unit *e=&c->enemy[enemy];
    return e->mob && e->hidden_by_rule && e->decision==WL3_LU_HIDDEN;
}

/* ---- CombatZone's lists ----------------------------------------------------------------------------------------- */
#define ZONE_FIELD(t,p,o) (*(t *)((const unsigned char *)(p)+(o)))
#define ZONE_NATIVE 0x10u
size_t wl3_lu_live_zones(void *const *zones,int count,void **out,size_t capacity) {
    int z;size_t n=0;
    for(z=0;z<count && n<capacity;++z) {
        void *zone=zones[z];
        if(zone && ZONE_FIELD(void *,zone,ZONE_NATIVE) && ZONE_FIELD(unsigned char,zone,WL3_LU_ZONE_IN_COMBAT))out[n++]=zone;
    }
    return n;
}
wl3_lu_zone_mobs wl3_lu_zone_mobs_of(const void *zone) {
    wl3_lu_zone_mobs m;void *list,*items;int count;
    memset(&m,0,sizeof(m));
    if(!zone)return m;
    m.car=ZONE_FIELD(void *,zone,WL3_LU_ZONE_CAR);
    list=ZONE_FIELD(void *,zone,WL3_LU_ZONE_MOBS);
    if(list && (items=ZONE_FIELD(void *,list,0x10))!=NULL && (count=ZONE_FIELD(int,list,0x18))>=0 &&
       (size_t)count<=ZONE_FIELD(size_t,items,0x18)) {
        m.items=(void *const *)((unsigned char *)items+0x20);m.count=count;
    }
    return m;
}

#include "los_cost.h"
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

/* ---- distributions ------------------------------------------------------------------------------------------ */
unsigned wl3_cost_bucket(uint64_t bucket_key) {
    unsigned b=0;
    while(bucket_key && b<WL3_COST_BUCKETS-1){bucket_key>>=1;++b;}
    return b;
}
uint64_t wl3_cost_bucket_floor(unsigned bucket) {return bucket?(uint64_t)1<<(bucket-1):0;}
void wl3_cost_dist_add(wl3_cost_dist *d,uint64_t aggregate,uint64_t bucket_key) {
    ++d->count;d->sum+=aggregate;
    if(aggregate>d->max)d->max=aggregate;
    ++d->bucket[wl3_cost_bucket(bucket_key)];
}
uint64_t wl3_cost_us(uint64_t ticks,uint64_t frequency) {
    return frequency?ticks/frequency*1000000u+ticks%frequency*1000000u/frequency:0;
}
uint64_t wl3_cost_ticks_of_us(uint64_t us,uint64_t frequency) {return us/1000000u*frequency+us%1000000u*frequency/1000000u;}
void wl3_cost_time(wl3_cost_dist *d,uint64_t ticks,uint64_t frequency) {wl3_cost_dist_add(d,ticks,wl3_cost_us(ticks,frequency));}
void wl3_cost_count(wl3_cost_dist *d,uint64_t n) {d->unit=WL3_COST_COUNTS;wl3_cost_dist_add(d,n,n);}

/* ---- the combat test -------------------------------------------------------------------------------------------- */
wl3_cost_class wl3_cost_class_of(int probe,int shooter_npc,int npc_turn) {
    if(probe)return WL3_COST_PROBE;
    if(shooter_npc)return npc_turn?WL3_COST_AI:WL3_COST_NPC;
    return WL3_COST_PARTY;
}
void wl3_cost_test_add(wl3_cost_tests *t,wl3_los_leg leg,uint64_t ticks,int result,uint64_t frequency) {
    if(leg==WL3_LOS_LEG_FORWARD) {
        wl3_cost_time(&t->forward,ticks,frequency);
        t->forward_failed+=result==0;
    } else {
        wl3_cost_time(&t->reverse,ticks,frequency);
        t->reverse_passed+=result>0;
    }
}

void wl3_cost_turn_open(wl3_cost_turn *t,int npc_group) {memset(t,0,sizeof(*t));t->npc_group=npc_group;}
void wl3_cost_turn_note(wl3_cost_turn *t,const void *npc,wl3_los_leg leg,uint64_t ticks) {
    size_t i;wl3_cost_npc *e=NULL;
    if(!t->npc_group)return;
    for(i=0;i<t->n && !e;++i)if(t->npc[i].npc==npc)e=&t->npc[i];
    if(!e) {
        if(t->n>=WL3_COST_TURN_NPCS){++t->dropped;return;}
        e=&t->npc[t->n++];memset(e,0,sizeof(*e));e->npc=npc;
    }
    if(leg==WL3_LOS_LEG_FORWARD){++e->tests;e->forward_ticks+=ticks;}
    else {++e->reverses;e->reverse_ticks+=ticks;}
}
void wl3_cost_turn_fold(wl3_cost_turn *t,wl3_cost_turns *into,uint64_t frequency) {
    size_t i;uint64_t group=0;
    if(t->npc_group) {
        ++into->group_turns;into->dropped+=t->dropped;
        for(i=0;i<t->n;++i) {
            const wl3_cost_npc *e=&t->npc[i];
            ++into->npc_turns;
            wl3_cost_time(&into->one_way,e->forward_ticks,frequency);
            wl3_cost_time(&into->two_way,e->forward_ticks+e->reverse_ticks,frequency);
            wl3_cost_count(&into->tests,e->tests);wl3_cost_count(&into->reverses,e->reverses);
            group+=e->forward_ticks+e->reverse_ticks;
        }
        if(t->n)wl3_cost_time(&into->group_two_way,group,frequency);
    }
    memset(t,0,sizeof(*t));
}

/* ---- the fog ---------------------------------------------------------------------------------------------------- */
void wl3_cost_fog_scheduled(wl3_cost_fog_state *s,uint64_t at,uint64_t ticks) {s->scheduled=1;s->schedule_at=at;s->schedule_ticks=ticks;}
wl3_cost_fog_done wl3_cost_fog_completed(wl3_cost_fog_state *s,uint64_t at,uint64_t ticks) {
    wl3_cost_fog_done d;
    memset(&d,0,sizeof(d));
    if(s->scheduled){d.update=1;d.update_ticks=s->schedule_ticks+ticks;d.latency_ticks=at-s->schedule_at;s->scheduled=0;}
    if(s->have_complete){d.period=1;d.period_ticks=at-s->last_complete_at;}
    s->last_complete_at=at;s->have_complete=1;
    return d;
}
void wl3_cost_fog_add_done(wl3_cost_fog *f,wl3_cost_fog_done d,uint64_t complete_ticks,uint64_t frequency) {
    wl3_cost_time(&f->complete,complete_ticks,frequency);
    if(d.update){wl3_cost_time(&f->update,d.update_ticks,frequency);wl3_cost_time(&f->latency,d.latency_ticks,frequency);}
    if(d.period)wl3_cost_time(&f->period,d.period_ticks,frequency);
}

/* ---- frames ----------------------------------------------------------------------------------------------------- */
void wl3_cost_frame_note(wl3_cost_frames *f,const wl3_cost_frame *frame,uint64_t budget_ticks,uint64_t frequency) {
    ++f->frames;
    wl3_cost_time(&f->tests,frame->tests,frequency);wl3_cost_time(&f->units,frame->units,frequency);
    wl3_cost_time(&f->units_share,frame->share,frequency);wl3_cost_count(&f->units_spans,frame->units_spans);
    wl3_cost_count(&f->spans,frame->spans);
    f->over_budget+=frame->units>budget_ticks;
}

/* ---- per fight -------------------------------------------------------------------------------------------------- */
void wl3_cost_record_restart(wl3_cost_record *r,uint64_t now) {
    memset(&r->fog,0,sizeof(r->fog));memset(r->tests,0,sizeof(r->tests));memset(&r->turns,0,sizeof(r->turns));
    memset(&r->frames,0,sizeof(r->frames));
    r->spans=r->spans_noted=0;r->start_at=now;++r->segment;
}
wl3_cost_record *wl3_cost_fight_find(wl3_cost_fights *t,const void *zone) {
    size_t i;
    if(!zone)return NULL;
    for(i=0;i<WL3_COST_FIGHTS;++i)if(t->f[i].zone==zone)return &t->f[i];
    return NULL;
}
size_t wl3_cost_fights_ended(const wl3_cost_fights *t,const void *const *zones,size_t n,size_t *ended) {
    size_t i,j,k=0;
    for(i=0;i<WL3_COST_FIGHTS;++i) {
        int live=0;
        if(!t->f[i].zone)continue;
        for(j=0;j<n && !live;++j)live=zones[j]==t->f[i].zone;
        if(!live)ended[k++]=i;
    }
    return k;
}
wl3_cost_record *wl3_cost_fight_open(wl3_cost_fights *t,const void *zone,uint32_t id,uint64_t now,int partial) {
    size_t i;wl3_cost_record *r=wl3_cost_fight_find(t,zone);
    if(r || !zone)return r;
    for(i=0;i<WL3_COST_FIGHTS;++i)if(!t->f[i].zone) {
        r=&t->f[i];memset(r,0,sizeof(*r));
        r->zone=zone;r->id=id;r->start_at=now;r->partial=partial!=0;
        return r;
    }
    return NULL;
}
void wl3_cost_fight_close(wl3_cost_fights *t,size_t i) {memset(&t->f[i],0,sizeof(t->f[i]));}

/* ---- the summary ------------------------------------------------------------------------------------------------ */
typedef struct { char *p; size_t size, n; } sink;
static void put(sink *s,const char *fmt,...) {
    va_list a;int k;
    va_start(a,fmt);k=vsnprintf(s->p+s->n,s->size-s->n,fmt,a);va_end(a);
    s->n=k<0 || (size_t)k>=s->size-s->n?s->size-1:s->n+(size_t)k;
}
static void dist(sink *s,const char *name,const wl3_cost_dist *d,uint64_t frequency) {
    double scale=d->unit==WL3_COST_COUNTS?1.0:1e6/(double)frequency;unsigned b;int first=1;
    if(!d->count){put(s," %s={n=0}",name);return;}
    put(s," %s={n=%llu mean=%.1f max=%.1f h=",name,(unsigned long long)d->count,(double)d->sum/(double)d->count*scale,
        (double)d->max*scale);
    for(b=0;b<WL3_COST_BUCKETS;++b)if(d->bucket[b]) {
        put(s,"%s%llu:%u",first?"":",",(unsigned long long)wl3_cost_bucket_floor(b),d->bucket[b]);first=0;
    }
    put(s,"}");
}
static void tests(sink *s,const char *name,const wl3_cost_tests *t,uint64_t frequency) {
    put(s,"tests %s: forward_failed=%llu reverse_passed=%llu",name,(unsigned long long)t->forward_failed,
        (unsigned long long)t->reverse_passed);
    dist(s,"forward_us",&t->forward,frequency);dist(s,"reverse_us",&t->reverse,frequency);
}
#define U(x) ((unsigned long long)(x))
/* Two distributions at most per line, so that a line with every bucket full fits the log's 1599-character message
 * (config_log.c), the "los_cost fight zone=N " prefix included. */
size_t wl3_cost_line(const wl3_cost_record *r,const wl3_cost_context *c,unsigned line,char *out,size_t size) {
    sink s;uint64_t f=c->frequency;const wl3_cost_turns *t=&r->turns;
    const wl3_cost_frames *fr=&r->frames;
    s.p=out;s.size=size;s.n=0;
    if(!size)return 0;
    out[0]=0;
    switch(line) {
    case 0:
        put(&s,"%s: partial=%d segment=%u seconds=%.1f frames=%llu spans=%llu timer_overhead_ms=%.2f",c->why,r->partial,
            r->segment,f?(double)(c->now-r->start_at)/(double)f:0.0,U(fr->frames),U(r->spans),
            (double)r->spans*c->span_ns/1e6);
        break;
    case 1:put(&s,"fog update:");dist(&s,"update_us",&r->fog.update,f);dist(&s,"schedule_us",&r->fog.schedule,f);break;
    case 2:put(&s,"fog update:");dist(&s,"complete_us",&r->fog.complete,f);dist(&s,"latency_us",&r->fog.latency,f);break;
    case 3:put(&s,"fog update:");dist(&s,"period_us",&r->fog.period,f);break;
    case 4:put(&s,"fog frames:");dist(&s,"managed_us",&r->fog.managed,f);dist(&s,"renderers_us",&r->fog.renderers,f);break;
    case 5:tests(&s,"ai",&r->tests[WL3_COST_AI],f);break;
    case 6:tests(&s,"party",&r->tests[WL3_COST_PARTY],f);break;
    case 7:tests(&s,"npc",&r->tests[WL3_COST_NPC],f);break;
    case 8:tests(&s,"probe",&r->tests[WL3_COST_PROBE],f);break;
    case 9:
        put(&s,"npc turns: npc_turns=%llu group_turns=%llu dropped=%llu",U(t->npc_turns),U(t->group_turns),U(t->dropped));
        dist(&s,"one_way_us",&t->one_way,f);dist(&s,"two_way_us",&t->two_way,f);
        break;
    case 10:put(&s,"npc turns:");dist(&s,"tests",&t->tests,f);dist(&s,"reverses",&t->reverses,f);break;
    case 11:put(&s,"npc turns:");dist(&s,"group_two_way_us",&t->group_two_way,f);break;
    case 12:
        put(&s,"frames: frames=%llu over_budget=%llu",U(fr->frames),U(fr->over_budget));
        dist(&s,"tests_us",&fr->tests,f);dist(&s,"units_us",&fr->units,f);
        break;
    case 13:put(&s,"frames:");dist(&s,"units_share_us",&fr->units_share,f);dist(&s,"units_spans_frame",&fr->units_spans,f);break;
    case 14:put(&s,"frames:");dist(&s,"spans_frame",&fr->spans,f);break;
    default:
        break;
    }
    return s.n;
}
#undef U

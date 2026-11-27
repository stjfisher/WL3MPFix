#include "two_way_los_rooms.h"
#include <emmintrin.h>
#include <stdlib.h>
#include <string.h>

/* ---- offsets ---------------------------------------------------------------------------------------------------- */
static int offset_order(const void *pa,const void *pb) {
    const wl3_room_offset *a=pa,*b=pb;int da=a->dx*a->dx+a->dz*a->dz,db=b->dx*b->dx+b->dz*b->dz;
    if(da!=db)return da<db?-1:1;
    if(a->dz!=b->dz)return a->dz<b->dz?-1:1;
    return a->dx<b->dx?-1:a->dx>b->dx;
}
size_t wl3_room_offsets(int radius,wl3_room_offset *out,size_t capacity) {
    int dx,dz;size_t n=0;
    if(radius<0 || radius>127)return 0;
    for(dz=-radius;dz<=radius;++dz)for(dx=-radius;dx<=radius;++dx) {
        if(dx*dx+dz*dz>radius*radius)continue;
        if(n>=capacity)return 0;
        out[n].dx=(signed char)dx;out[n++].dz=(signed char)dz;
    }
    qsort(out,n,sizeof(*out),offset_order);
    return n;
}
static int in_span(int d) {return d>=-WL3_ROOM_RADIUS && d<=WL3_ROOM_RADIUS;}
static size_t span_index(int dx,int dz) {return (size_t)(dz+WL3_ROOM_RADIUS)*WL3_ROOM_SPAN+(size_t)(dx+WL3_ROOM_RADIUS);}
void wl3_room_offset_index(const wl3_room_offset *o,size_t n,short index[WL3_ROOM_SPAN*WL3_ROOM_SPAN]) {
    size_t k;
    for(k=0;k<WL3_ROOM_SPAN*WL3_ROOM_SPAN;++k)index[k]=-1;
    for(k=0;k<n && k<WL3_ROOM_MAX_OFFSETS;++k)if(in_span(o[k].dx) && in_span(o[k].dz))index[span_index(o[k].dx,o[k].dz)]=(short)k;
}

/* ---- the rooms -------------------------------------------------------------------------------------------------- */
void wl3_room_reset(wl3_rooms *s) {memset(s,0,sizeof(*s));}
static void set_bit(uint64_t *bits,size_t i,int on) {
    uint64_t m=(uint64_t)1<<(i%64);
    if(on)bits[i/64]|=m;else bits[i/64]&=~m;
}
int wl3_room_bit(const uint64_t *bits,size_t i) {return (bits[i/64]>>(i%64)&1u)!=0;}
int wl3_room_zone_of(const wl3_rooms *s,const void *zone) {
    int i;
    if(!zone)return -1;
    for(i=0;i<WL3_ROOM_ZONES;++i)if(s->zone[i].zone==zone)return i;
    return -1;
}
static int room_of(const wl3_rooms *s,const void *mob) {
    int i;
    for(i=0;i<WL3_ROOM_SLOTS;++i)if(s->room[i].mob==mob)return i;
    return -1;
}
static int zone_pending(const wl3_rooms *s,const void *zone) {
    int i;
    for(i=0;i<WL3_ROOM_SLOTS;++i)if(s->room[i].mob && s->room[i].pending && s->room[i].zone==zone)return 1;
    return 0;
}
static int zone_shown(const wl3_rooms *s,const void *zone) {
    int i;
    for(i=0;i<WL3_ROOM_SLOTS;++i)if(s->room[i].mob && s->room[i].shown.valid && s->room[i].zone==zone)return 1;
    return 0;
}
void wl3_room_drop(wl3_rooms *s,int i) {if(i>=0 && i<WL3_ROOM_SLOTS)memset(&s->room[i],0,sizeof(s->room[i]));}
int wl3_room_pending(const wl3_rooms *s) {
    int i;
    for(i=0;i<WL3_ROOM_SLOTS;++i)if(s->room[i].mob && s->room[i].pending)return 1;
    return 0;
}
static int open_zone(wl3_rooms *s,const wl3_room_member *m,uint64_t now) {
    int i;
    for(i=0;i<WL3_ROOM_ZONES;++i)if(!s->zone[i].zone) {
        wl3_room_zone *z=&s->zone[i];
        memset(z,0,sizeof(*z));z->zone=m->zone;z->id=m->zone_id;z->party_waiting=1;z->party_start_us=now;
        return i;
    }
    return -1;
}
static void begin(wl3_room *r,const void *zone,uint32_t counter,int cx,int cz,wl3_los_v3 eye,wl3_room_trigger trigger,
                  uint64_t now) {
    r->zone=zone;r->counter=counter;r->trigger=trigger;r->pending=1;r->next=0;r->start_us=now;r->start_eye=eye;
    r->work.cx=cx;r->work.cz=cz;r->work.valid=0;
}
static float eye_distance2(wl3_los_v3 a,wl3_los_v3 b) {float x=a.x-b.x,y=a.y-b.y,z=a.z-b.z;return x*x+y*y+z*z;}
static int settled(const wl3_room *r,const wl3_room_member *m) {
    return eye_distance2(m->eye,r->last_eye)<=WL3_LU_STILL_M*WL3_LU_STILL_M &&
        eye_distance2(m->eye,r->start_eye)>WL3_LU_SETTLE_M*WL3_LU_SETTLE_M;
}
static wl3_room_trigger change_of(const wl3_room *r,const wl3_room_member *m) {
    if(r->zone!=m->zone)return WL3_ROOM_START;
    if(r->work.cx!=m->cx || r->work.cz!=m->cz || settled(r,m))return WL3_ROOM_MOVE;
    if(r->counter!=m->counter)return WL3_ROOM_BLOCKERS;
    return WL3_ROOM_TRIGGERS;
}
static int live_zone(const void *const *live,size_t n,const void *zone) {
    size_t i;
    for(i=0;i<n;++i)if(live[i]==zone)return 1;
    return 0;
}
static void backdate(wl3_rooms *s,uint64_t since_us) {
    size_t i;
    for(i=0;i<WL3_ROOM_SLOTS;++i)if(s->room[i].mob && s->room[i].pending && s->room[i].start_us>since_us)s->room[i].start_us=since_us;
    for(i=0;i<WL3_ROOM_ZONES;++i)if(s->zone[i].zone && s->zone[i].party_waiting && s->zone[i].party_start_us>since_us)
        s->zone[i].party_start_us=since_us;
}
static int oldest_finished(const wl3_rooms *s) {
    int i,best=-1;
    for(i=0;i<WL3_ROOM_SLOTS;++i) {
        const wl3_room *r=&s->room[i];
        if(r->mob && !r->pending && (best<0 || r->finished_us<s->room[best].finished_us))best=i;
    }
    return best;
}
unsigned wl3_room_observe(wl3_rooms *s,const wl3_room_member *m,size_t n,const void *const *live,size_t live_n,
                          uint64_t now_us,uint64_t recheck_us,wl3_room_zone *ended,size_t ended_capacity,size_t *ended_count) {
    int seen[WL3_ROOM_SLOTS],r;size_t i;unsigned left_out=0;
    memset(seen,0,sizeof(seen));*ended_count=0;
    for(i=0;i<n;++i) {
        int z;wl3_room *room;wl3_room_trigger t;
        if(!m[i].mob || !m[i].zone)continue;
        if((z=wl3_room_zone_of(s,m[i].zone))<0 && (z=open_zone(s,&m[i],now_us))<0){++left_out;continue;}
        if((r=room_of(s,m[i].mob))<0) {
            for(r=0;r<WL3_ROOM_SLOTS && s->room[r].mob;++r){}
            if(r==WL3_ROOM_SLOTS){++left_out;continue;}
            room=&s->room[r];memset(room,0,sizeof(*room));room->mob=m[i].mob;
            begin(room,m[i].zone,m[i].counter,m[i].cx,m[i].cz,m[i].eye,WL3_ROOM_START,now_us);
        } else if((t=change_of(room=&s->room[r],&m[i]))!=WL3_ROOM_TRIGGERS) {
            if(room->pending)++s->zone[z].stats.restarts;
            begin(room,m[i].zone,m[i].counter,m[i].cx,m[i].cz,m[i].eye,t,now_us);
        }
        room->last_eye=m[i].eye;seen[r]=1;
    }
    for(r=0;r<WL3_ROOM_SLOTS;++r)if(s->room[r].mob && !seen[r])memset(&s->room[r],0,sizeof(s->room[r]));
    for(i=0;i<WL3_ROOM_ZONES;++i) {
        wl3_room_zone *z=&s->zone[i];
        if(!z->zone)continue;
        if(!live_zone(live,live_n,z->zone)) {
            if(*ended_count<ended_capacity)ended[(*ended_count)++]=*z;
            memset(z,0,sizeof(*z));
        } else if(z->party_waiting && !zone_pending(s,z->zone))z->party_waiting=0;
    }
    if(!wl3_room_pending(s) && (r=oldest_finished(s))>=0 && now_us-s->room[r].finished_us>=recheck_us) {
        wl3_room *room=&s->room[r];
        begin(room,room->zone,room->counter,room->work.cx,room->work.cz,room->last_eye,WL3_ROOM_RECHECK,now_us);
    }
    if(s->owed){backdate(s,s->owed_since_us);s->owed=0;}
    return left_out;
}
int wl3_room_next(wl3_rooms *s) {
    size_t k;int any;
    for(any=0;any<2;++any)for(k=0;k<WL3_ROOM_SLOTS;++k) {
        size_t i=(s->turn+k)%WL3_ROOM_SLOTS;const wl3_room *r=&s->room[i];
        if(r->mob && r->pending && (any || r->trigger!=WL3_ROOM_RECHECK)){s->turn=(i+1)%WL3_ROOM_SLOTS;return (int)i;}
    }
    return -1;
}
static uint64_t elapsed(uint64_t from_us,uint64_t to_us) {
    uint64_t d=to_us-from_us;
    return wl3_lu_clock_stepped_back(d)?0:d;
}
void wl3_room_advance(wl3_rooms *s,int i,int has_node,int lit,uint64_t now_us,size_t offsets) {
    wl3_room *r;int z;uint64_t wall_us;
    if(i<0 || i>=WL3_ROOM_SLOTS || !s->room[i].mob || !s->room[i].pending || !offsets || offsets>WL3_ROOM_MAX_OFFSETS ||
       s->room[i].next>=offsets)return;
    r=&s->room[i];lit=has_node && lit;
    set_bit(r->work.node,r->next,has_node);set_bit(r->work.lit,r->next,lit);
    if((z=wl3_room_zone_of(s,r->zone))>=0){s->zone[z].stats.squares+=has_node!=0;s->zone[z].stats.lit+=lit!=0;}
    if(++r->next<offsets)return;
    r->pending=0;r->finished_us=now_us;r->work.valid=1;r->shown=r->work;wall_us=elapsed(r->start_us,now_us);
    if(z>=0) {
        wl3_room_zone *zone=&s->zone[z];
        ++zone->stats.finished[r->trigger];zone->stats.sum_us[r->trigger]+=wall_us;
        if(wall_us>zone->stats.max_us[r->trigger])zone->stats.max_us[r->trigger]=wall_us;
        if(zone->party_waiting && !zone_pending(s,r->zone)){zone->party_waiting=0;zone->stats.party_us=elapsed(zone->party_start_us,now_us);}
    }
}
void wl3_room_note_unscanned(wl3_rooms *s,uint64_t now_us,wl3_lu_slice_rule rule) {
    size_t i;
    for(i=0;i<WL3_ROOM_ZONES;++i)if(s->zone[i].zone){++s->zone[i].stats.unscanned;s->zone[i].stats.slices|=1u<<rule;}
    if(!s->owed){s->owed=1;s->owed_since_us=now_us;}
}
void wl3_room_note_square(wl3_rooms *s,int i,uint64_t us) {
    int z;
    if(i<0 || i>=WL3_ROOM_SLOTS || !s->room[i].mob || (z=wl3_room_zone_of(s,s->room[i].zone))<0 || wl3_lu_clock_stepped_back(us))return;
    if(us>s->zone[z].stats.max_square_us)s->zone[z].stats.max_square_us=us;
}
void wl3_room_note_scan(wl3_rooms *s,uint64_t us,wl3_lu_slice_rule rule) {
    size_t i;
    for(i=0;i<WL3_ROOM_ZONES;++i)if(s->zone[i].zone) {
        s->zone[i].stats.slices|=1u<<rule;
        if(!wl3_lu_clock_stepped_back(us) && us>s->zone[i].stats.max_scan_us)s->zone[i].stats.max_scan_us=us;
    }
}
void wl3_room_note_stamp(wl3_rooms *s,wl3_room_marked m,uint64_t us) {
    size_t i;
    for(i=0;i<WL3_ROOM_ZONES;++i)if(s->zone[i].zone && zone_shown(s,s->zone[i].zone)) {
        wl3_room_stats *st=&s->zone[i].stats;
        ++st->stamps;st->stamp_us_sum+=us;
        if(us>st->stamp_us_max)st->stamp_us_max=us;
        if(m.grey>st->grey_max)st->grey_max=m.grey;
        st->grey_last=m.grey;
    }
}
void wl3_room_note_skip(wl3_rooms *s) {
    size_t i;
    for(i=0;i<WL3_ROOM_ZONES;++i)if(s->zone[i].zone && zone_shown(s,s->zone[i].zone))++s->zone[i].stats.skipped;
}
int wl3_room_square_lit(const wl3_rooms *s,const short *index,int x,int z) {
    size_t i;
    for(i=0;i<WL3_ROOM_SLOTS;++i) {
        const wl3_room_squares *q=&s->room[i].shown;int dx=x-q->cx,dz=z-q->cz,k;
        if(!s->room[i].mob || !q->valid || !in_span(dx) || !in_span(dz) || (k=index[span_index(dx,dz)])<0)continue;
        if(wl3_room_bit(q->lit,(size_t)k))return 1;
    }
    return 0;
}

/* ---- the lit cells ---------------------------------------------------------------------------------------------- */
/* A room's squares lie on one grid, so each column's and row's cells are worked out once per room, with the float
 * operations wl3_lu_cell and wl3_lu_footprint make for a square there (one cell a square's centre, the footprint's ends
 * half a square each way, clamped to the grid; `on` when the centre is on it unclamped). */
typedef struct { int on, centre, lo, hi; } axis_cells;
static int clamp_cell(int v,int size) {return v<0?0:v>size-1?size-1:v;}
static void axis_of(const wl3_lu_grid *g,float origin,int centre_square,axis_cells *out) {
    const float half=0.5f*WL3_LU_SQUARE_M;int d;
    for(d=-WL3_ROOM_RADIUS;d<=WL3_ROOM_RADIUS;++d) {
        float v=(float)(centre_square+d)*WL3_LU_SQUARE_M,below=v-half,above=v+half;axis_cells *a=&out[d+WL3_ROOM_RADIUS];
        int k=wl3_lu_round_to_int((v-origin)*g->factor);
        a->on=k>=0 && k<=g->max;a->centre=clamp_cell(k,g->size);
        a->lo=clamp_cell(wl3_lu_round_to_int((below-origin)*g->factor),g->size);
        a->hi=clamp_cell(wl3_lu_round_to_int((above-origin)*g->factor),g->size);
    }
}
static void widen(wl3_room_box *b,int x0,int z0,int x1,int z1) {
    if(b->x1<b->x0){b->x0=x0;b->z0=z0;b->x1=x1;b->z1=z1;return;}
    if(x0<b->x0)b->x0=x0;
    if(z0<b->z0)b->z0=z0;
    if(x1>b->x1)b->x1=x1;
    if(z1>b->z1)b->z1=z1;
}
static void mark_square(wl3_room_marked *m,const wl3_lu_grid *g,const int32_t *r,uint8_t *mask,const axis_cells *ax,
                        const axis_cells *az) {
    size_t size=(size_t)g->size,centre;int x,z;
    if(!ax->on || !az->on)return;
    centre=size*(size_t)az->centre+(size_t)ax->centre;
    if(!(mask[centre]&WL3_ROOM_CELL_SQUARE)){mask[centre]|=WL3_ROOM_CELL_SQUARE;++m->squares;m->grey+=r[centre]==0;}
    for(z=az->lo;z<=az->hi;++z)for(x=ax->lo;x<=ax->hi;++x) {
        uint8_t *c=&mask[(size_t)z*size+(size_t)x];
        if(!(*c&WL3_ROOM_CELL_LIT)){*c|=WL3_ROOM_CELL_LIT;++m->cells;}
    }
    widen(&m->box,ax->lo,az->lo,ax->hi,az->hi);
}
wl3_room_marked wl3_room_mark(const wl3_rooms *s,const wl3_room_offset *o,size_t n,const wl3_lu_grid *g,
                              const int32_t *r,uint8_t *mask) {
    wl3_room_marked m;size_t i,k;axis_cells xs[WL3_ROOM_SPAN],zs[WL3_ROOM_SPAN];
    memset(&m,0,sizeof(m));m.box.x1=m.box.z1=-1;
    memset(mask,0,g->cells);
    for(i=0;i<WL3_ROOM_SLOTS;++i) {
        const wl3_room_squares *q=&s->room[i].shown;
        if(!s->room[i].mob || !q->valid)continue;
        axis_of(g,g->origin_x,q->cx,xs);axis_of(g,g->origin_z,q->cz,zs);
        for(k=0;k<n && k<WL3_ROOM_MAX_OFFSETS;++k)
            if(wl3_room_bit(q->lit,k) && in_span(o[k].dx) && in_span(o[k].dz))
                mark_square(&m,g,r,mask,&xs[o[k].dx+WL3_ROOM_RADIUS],&zs[o[k].dz+WL3_ROOM_RADIUS]);
    }
    return m;
}

/* ---- the stamp -------------------------------------------------------------------------------------------------- */
/* floor(sum / 9) for any sum of nine cells up to 255, as one SSE2 multiply: sum * 7282 / 65536 exceeds sum / 9 by
 * sum * 2 / 589,824, at most 0.008 for a sum of 2295, less than the 1/9 a fraction needs to cross an integer. */
#define WL3_ROOM_NINTH 7282u
/* FOWSystem's ParallelBlurBufferJob (FUN_181e65ec0) as the image has it, for one cell. Its end-of-row clamps differ from a
 * plain 3x3 box at the last column: the up-right read is the row's own first cell and the down-right read is the first
 * cell of the row two down. The fog's own R carries both, so the stamp's must too. */
static uint16_t kernel_cell(const uint16_t *in,int size,int last_row_start,int x,int z) {
    int row_start=z*size,row_end=row_start+size-1,i=row_start+x,c=in[i],left=i-1<=row_start?row_start:i-1,
        right=i+1>=row_end?row_end:i+1,top=c*3,bottom=c*3;
    if(z) {
        int up=i-size,up_left=up-1<=row_start-size?row_start-size:up-1,up_right=up+1>=row_start?row_start:up+1;
        top=in[up_left]+in[up_right]+in[up];
    }
    if(i<last_row_start) {
        int down=i+size,next=row_start+size,down_left=down-1<=next?next:down-1,down_right=down+1>=next+size?next+size:down+1;
        bottom=in[down_left]+in[down_right]+in[down];
    }
    return (uint16_t)((bottom+in[left]+in[right]+c+top)/9);
}
static void plain_run(const uint16_t *in,uint16_t *out,int size,int i,int n) {
    const __m128i ninth=_mm_set1_epi16((short)WL3_ROOM_NINTH);int k=0;
    for(;k+8<=n;k+=8) {
        const uint16_t *m=in+i+k,*u=m-size,*d=m+size;
        __m128i sum=_mm_add_epi16(_mm_loadu_si128((const __m128i *)(u-1)),_mm_loadu_si128((const __m128i *)u));
        sum=_mm_add_epi16(sum,_mm_loadu_si128((const __m128i *)(u+1)));
        sum=_mm_add_epi16(sum,_mm_loadu_si128((const __m128i *)(m-1)));
        sum=_mm_add_epi16(sum,_mm_loadu_si128((const __m128i *)m));
        sum=_mm_add_epi16(sum,_mm_loadu_si128((const __m128i *)(m+1)));
        sum=_mm_add_epi16(sum,_mm_loadu_si128((const __m128i *)(d-1)));
        sum=_mm_add_epi16(sum,_mm_loadu_si128((const __m128i *)d));
        sum=_mm_add_epi16(sum,_mm_loadu_si128((const __m128i *)(d+1)));
        _mm_storeu_si128((__m128i *)(out+i+k),_mm_mulhi_epu16(sum,ninth));
    }
    for(;k<n;++k) {
        const uint16_t *m=in+i+k,*u=m-size,*d=m+size;
        out[i+k]=(uint16_t)((uint32_t)(u[-1]+u[0]+u[1]+m[-1]+m[0]+m[1]+d[-1]+d[0]+d[1])*WL3_ROOM_NINTH>>16);
    }
}
static void blur(const uint16_t *in,uint16_t *out,int size,int last_row_start,wl3_room_box b) {
    int x,z;
    for(z=b.z0;z<=b.z1;++z) {
        int row=z*size,lo=b.x0<1?1:b.x0,hi=b.x1>size-2?size-2:b.x1;
        if(!z || row+size-2>=last_row_start || lo>hi) {
            for(x=b.x0;x<=b.x1;++x)out[row+x]=kernel_cell(in,size,last_row_start,x,z);
            continue;
        }
        for(x=b.x0;x<lo;++x)out[row+x]=kernel_cell(in,size,last_row_start,x,z);
        plain_run(in,out,size,row+lo,hi-lo+1);
        for(x=hi+1;x<=b.x1;++x)out[row+x]=kernel_cell(in,size,last_row_start,x,z);
    }
}
static wl3_room_box grow(wl3_room_box b,int size) {
    b.x0=clamp_cell(b.x0-1,size);b.z0=clamp_cell(b.z0-1,size);b.x1=clamp_cell(b.x1+1,size);b.z1=clamp_cell(b.z1+1,size);
    return b;
}
/* The cells one more pass can change: the neighbours, and through the last column's reads of the first, that column two
 * rows up. */
static wl3_room_box reach(wl3_room_box b,int size) {
    wl3_room_box n=grow(b,size);
    if(b.x0==0){n.x1=size-1;n.z0=clamp_cell(b.z0-2,size);}
    return n;
}
static wl3_room_box reads(wl3_room_box b,int size) {
    wl3_room_box n=grow(b,size);
    if(b.x1==size-1){n.x0=0;n.z1=clamp_cell(b.z1+2,size);}
    return n;
}
size_t wl3_room_stamp(const wl3_room_fog *f,const uint8_t *mask,wl3_room_box box,wl3_room_scratch scratch) {
    wl3_room_box pass[WL3_ROOM_BLUR_PASSES+1];int p,x,z,size=f->size;uint16_t *in=scratch.a,*out=scratch.b,*t;
    size_t written=0;
    if(size<=0 || f->last_row_start>size*size-size-1 || box.x1<box.x0 || box.z1<box.z0 || box.x0<0 || box.z0<0 ||
       box.x1>=size || box.z1>=size)return 0;
    pass[WL3_ROOM_BLUR_PASSES]=box;
    for(p=0;p<WL3_ROOM_BLUR_PASSES;++p)pass[WL3_ROOM_BLUR_PASSES]=reach(pass[WL3_ROOM_BLUR_PASSES],size);
    for(p=WL3_ROOM_BLUR_PASSES;p>0;--p)pass[p-1]=reads(pass[p],size);
    for(z=pass[0].z0;z<=pass[0].z1;++z)for(x=pass[0].x0;x<=pass[0].x1;++x) {
        size_t i=(size_t)z*(size_t)size+(size_t)x;
        in[i]=f->red[i] || f->white[i] || f->cached[i] || (mask[i]&WL3_ROOM_CELL_LIT)?255:0;
    }
    for(p=1;p<=WL3_ROOM_BLUR_PASSES;++p){blur(in,out,size,f->last_row_start,pass[p]);t=in;in=out;out=t;}
    for(z=pass[WL3_ROOM_BLUR_PASSES].z0;z<=pass[WL3_ROOM_BLUR_PASSES].z1;++z)
        for(x=pass[WL3_ROOM_BLUR_PASSES].x0;x<=pass[WL3_ROOM_BLUR_PASSES].x1;++x) {
            size_t i=(size_t)z*(size_t)size+(size_t)x;
            int32_t r=in[i]>f->r[i]?in[i]:f->r[i],g=mask[i]&WL3_ROOM_CELL_LIT?255:r>f->g[i]?r:f->g[i];
            if(r==f->r[i] && g==f->g[i])continue;
            f->r[i]=r;f->g[i]=g;f->g_copy[i]=g;f->color[4*i]=(uint8_t)r;f->color[4*i+1]=(uint8_t)g;++written;
        }
    return written;
}

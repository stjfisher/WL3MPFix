/* two_way_los_rooms: the pure core (the squares, the rooms' table, the lit cells and the stamp, the stamp held against
 * the fog's job chain as the image has it) and the real shell (the party characters, each square's two legs, the slice,
 * the Dispose gate and its guards, the fight line and the diagnostics) on fake game objects and a fake clock.
 * Usage: test_two_way_los_rooms [GameAssembly.dll]: with the DLL, the patch window, the branch into it and the completion
 * before it must equal the image's bytes. */
#define WL3_LR_TEST_STUBS
#include "../src/features/two_way_los_logic.c"
#include "../src/features/two_way_los_units_logic.c"
#include "../src/features/two_way_los_rooms_logic.c"
#include "../src/features/two_way_los_rooms.c"
_Static_assert(WL3_LU_PIECE_FLOOR_US>=1 && 4*WL3_LU_PIECE_FLOOR_US<=WL3_LU_FRAME_BUDGET_US,
               "the slice tests are written for a floor from 1 us to a quarter of the frame budget");
#include <math.h>
#include <stdarg.h>
#include <stdio.h>

static int errors,checks;
#define CHECK(x) do { ++checks; if(!(x)) {printf("FAIL two_way_los_rooms line %d: %s\n",__LINE__,#x); ++errors;} } while(0)

/* ---- framework, two_way_los and two_way_los_units stubs ------------------------------------------------------- */
static int rooms_active=1,local=232,logs;
static char log_lines[32][1600];
int wl3_feature_active(const wl3_feature *f) {(void)f;return rooms_active;}
static uint64_t log_cost_us,*log_clock;
void wl3_log(const char *fmt,...) {
    va_list a;va_start(a,fmt);vsnprintf(log_lines[logs%32],sizeof(log_lines[0]),fmt,a);va_end(a);++logs;
    if(log_clock)*log_clock+=log_cost_us;
}
int wl3_local_faction(void) {return local;}
static int local_test;
static wl3_config config;
int wl3_local_test(void) {return local_test;}
const wl3_config *wl3_settings(void) {return &config;}
static int logged_since(int mark,const char *text) {int i;for(i=mark;i<logs;++i)if(i>=logs-32 && strstr(log_lines[i%32],text))return 1;return 0;}
static const char *last_log(void) {return logs?log_lines[(logs-1)%32]:"";}
static wl3_los_v3 v3(float x,float y,float z) {wl3_los_v3 v;v.x=x;v.y=y;v.z=z;return v;}
static wl3_los_v3 v3_of(float x,float z) {return v3(x,0.0f,z);}

/* ---- the fog's job chain, as the image has it --------------------------------------------------------------- */
#define CHAIN_SIZE 24
#define CHAIN_CELLS (CHAIN_SIZE*CHAIN_SIZE)
typedef struct {
    int32_t r[CHAIN_CELLS],r_copy[CHAIN_CELLS],g[CHAIN_CELLS],g_copy[CHAIN_CELLS],blend_r[CHAIN_CELLS],blend_g[CHAIN_CELLS];
    uint8_t color[4*CHAIN_CELLS];
} chain_fog;
typedef struct { uint8_t red[CHAIN_CELLS],white[CHAIN_CELLS],cached[CHAIN_CELLS]; } chain_masks;
/* ResetBuffersJob (0x181E66060). */
static void reset_job(chain_fog *f,int i) {f->blend_r[i]=f->r[i];f->blend_g[i]=f->g[i];f->r[i]=0;f->r_copy[i]=0;}
/* CombineVisibleBufferJob (FUN_181e56730): red is the first mask, white and cached the other two. */
static void combine_job(chain_fog *f,const chain_masks *m,int i) {
    if(!m->white[i] && !m->cached[i]) {
        if(m->red[i]){f->r[i]=255;f->r_copy[i]=255;}
    } else {f->r[i]=255;f->r_copy[i]=255;f->g[i]=255;f->g_copy[i]=255;}
}
/* ParallelBlurBufferJob (FUN_181e65ec0) as decompiled: rowLength, rowLength - 1 and _BufferSizeLastRowIndex, reading R and
 * writing RCopy only where the value changes. */
static void blur_job(const int32_t *read,int32_t *write,int row_length,int row_length_less_one,int last_row,int i) {
    int centre=read[i],row=(i-i%row_length)/row_length+1,row_end=row_length*row-1,row_start=row_end-row_length_less_one;
    int left=i-1,right=i+1,top=centre*3,bottom=centre*3,v;
    if(i-1<=row_start)left=row_start;
    if(row_end<=i+1)right=row_end;
    if(row!=1) {
        int up=i-row_length,up_left=up-1,up_right=up+1;
        if(up-1<=row_start-row_length)up_left=row_start-row_length;
        if(row_start<=up+1)up_right=row_start;
        top=read[up_left]+read[up_right]+read[up];
    }
    if(i<last_row) {
        int down=row_length+i,next_start=row_length+row_start,down_left=down-1,down_right=down+1;
        if(down-1<=next_start)down_left=next_start;
        if(row_length+next_start<=down+1)down_right=row_length+next_start;
        bottom=read[down_left]+read[down_right]+read[down];
    }
    v=(bottom+read[left]+read[right]+centre+top)/9;
    if(v!=centre)write[i]=v;
}
/* RevealMapJob (0x181E660A0). */
static void reveal_job(chain_fog *f,int i) {if(f->r[i]>f->g[i])f->g_copy[i]=f->r[i];}
/* FillTextureBuffer (FUN_181e567a0). */
static void fill_job(chain_fog *f,int i) {
    f->color[4*i]=(uint8_t)f->r[i];f->color[4*i+1]=(uint8_t)f->g[i];f->color[4*i+2]=(uint8_t)f->blend_r[i];
    f->color[4*i+3]=(uint8_t)f->blend_g[i];
}
/* FOWSystem.ScheduleMainUpdate's order, each job over every cell before the next; the copy jobs as their own steps. */
static void chain_update(chain_fog *f,const chain_masks *m) {
    int i,p,last=CHAIN_CELLS-CHAIN_SIZE-1;
    for(i=0;i<CHAIN_CELLS;++i)reset_job(f,i);
    for(i=0;i<CHAIN_CELLS;++i)combine_job(f,m,i);
    for(p=0;p<4;++p) {
        for(i=0;i<CHAIN_CELLS;++i)blur_job(f->r,f->r_copy,CHAIN_SIZE,CHAIN_SIZE-1,last,i);
        for(i=0;i<CHAIN_CELLS;++i)f->r[i]=f->r_copy[i];
    }
    for(i=0;i<CHAIN_CELLS;++i)reveal_job(f,i);
    for(i=0;i<CHAIN_CELLS;++i)f->g[i]=f->g_copy[i];
    for(i=0;i<CHAIN_CELLS;++i)fill_job(f,i);
}
static uint32_t rng=12345u;
static uint32_t next_random(void) {rng^=rng<<13;rng^=rng>>17;rng^=rng<<5;return rng;}
static int below(int n) {return (int)(next_random()%(uint32_t)n);}
static void random_masks(chain_masks *m) {
    static const int densities[]={0,2,8,30};int dr=densities[below(4)],dw=densities[below(4)],dc=densities[below(3)],i;
    for(i=0;i<CHAIN_CELLS;++i){m->red[i]=below(100)<dr;m->white[i]=below(100)<dw;m->cached[i]=below(100)<dc;}
}
/* Lit squares as blocks of cells, a third of the trials against an edge of the texture. */
static int random_lit(uint8_t *lit) {
    int blocks=1+below(4),b,edge=below(3)==0;
    memset(lit,0,CHAIN_CELLS);
    for(b=0;b<blocks;++b) {
        int w=1+below(4),h=1+below(4),x=below(CHAIN_SIZE-w+1),z=below(CHAIN_SIZE-h+1),xx,zz;
        if(edge)switch(below(4)) {
            case 0:x=0;break;
            case 1:x=CHAIN_SIZE-w;break;
            case 2:z=0;break;
            default:z=CHAIN_SIZE-h;break;
        }
        for(zz=z;zz<z+h;++zz)for(xx=x;xx<x+w;++xx)lit[zz*CHAIN_SIZE+xx]=1;
    }
    return edge;
}
static uint16_t scratch_a[CHAIN_CELLS],scratch_b[CHAIN_CELLS];
static size_t stamp_chain(chain_fog *f,const chain_masks *m,const uint8_t *lit) {
    static uint8_t mask[CHAIN_CELLS];wl3_room_box box={0,0,-1,-1};wl3_room_fog v;wl3_room_scratch s;int i;
    for(i=0;i<CHAIN_CELLS;++i) {
        int x=i%CHAIN_SIZE,z=i/CHAIN_SIZE;
        mask[i]=lit[i]?(uint8_t)WL3_ROOM_CELL_LIT:0;
        if(!lit[i])continue;
        if(box.x1<box.x0){box.x0=box.x1=x;box.z0=box.z1=z;}
        if(x<box.x0)box.x0=x;
        if(x>box.x1)box.x1=x;
        if(z<box.z0)box.z0=z;
        if(z>box.z1)box.z1=z;
    }
    for(i=0;i<CHAIN_CELLS;++i)scratch_a[i]=scratch_b[i]=(uint16_t)(1000+i);
    v.r=f->r;v.g=f->g;v.g_copy=f->g_copy;v.color=f->color;v.red=m->red;v.white=m->white;v.cached=m->cached;
    v.size=CHAIN_SIZE;v.last_row_start=CHAIN_CELLS-CHAIN_SIZE-1;s.a=scratch_a;s.b=scratch_b;
    return wl3_room_stamp(&v,mask,box,s);
}
static void with_lit_as_white(chain_masks *out,const chain_masks *m,const uint8_t *lit) {
    int i;
    *out=*m;
    for(i=0;i<CHAIN_CELLS;++i)out->white[i]|=lit[i];
}
static int same_fog(const chain_fog *a,const chain_fog *b) {
    return !memcmp(a->r,b->r,sizeof(a->r)) && !memcmp(a->g,b->g,sizeof(a->g)) && !memcmp(a->g_copy,b->g_copy,sizeof(a->g_copy)) &&
        !memcmp(a->blend_r,b->blend_r,sizeof(a->blend_r)) && !memcmp(a->blend_g,b->blend_g,sizeof(a->blend_g)) &&
        !memcmp(a->color,b->color,sizeof(a->color));
}
static void random_history(chain_fog *f) {
    chain_masks m;int k,n=below(4);
    memset(f,0,sizeof(*f));
    for(k=0;k<n;++k){random_masks(&m);chain_update(f,&m);}
}
/* The last column moved although no lit cell is within the blur's reach of it: only its reads of the first column do. */
static int moved_by_the_row_ends(const chain_fog *with,const chain_fog *without,const uint8_t *lit) {
    int i,left=0,right=0;
    for(i=0;i<CHAIN_CELLS;++i)if(lit[i]){left|=i%CHAIN_SIZE<WL3_ROOM_BLUR_PASSES;right|=i%CHAIN_SIZE>=CHAIN_SIZE-1-WL3_ROOM_BLUR_PASSES;}
    if(!left || right)return 0;
    for(i=CHAIN_SIZE-1;i<CHAIN_CELLS;i+=CHAIN_SIZE)if(with->r[i]!=without->r[i])return 1;
    return 0;
}
static void the_stamp_is_the_chain_with_the_lit_cells_in_sight(void) {
    static chain_fog base,stamped,model,plain;static chain_masks m,lit_white;static uint8_t lit[CHAIN_CELLS];
    int trial,mismatches=0,edges=0,wrapped=0,trials=3000;
    for(trial=0;trial<trials;++trial) {
        random_history(&base);random_masks(&m);edges+=random_lit(lit);
        stamped=base;chain_update(&stamped,&m);(void)stamp_chain(&stamped,&m,lit);
        model=base;with_lit_as_white(&lit_white,&m,lit);chain_update(&model,&lit_white);
        plain=base;chain_update(&plain,&m);
        mismatches+=!same_fog(&stamped,&model);wrapped+=moved_by_the_row_ends(&model,&plain,lit);
    }
    CHECK(!mismatches && edges>trials/4 && wrapped>0);
    printf("INFO two_way_los_rooms: %d of %d trials with lit cells on an edge of the texture, %d of them with the first "
           "column lit and the last column moved by the blur's end-of-row reads\n",edges,trials,wrapped);
}
static void across_updates_the_next_image_starts_from_the_stamp(void) {
    static chain_fog stamped,model;static chain_masks m1,m2,w;static uint8_t lit[CHAIN_CELLS];int trial,mismatches=0,carried=0;
    for(trial=0;trial<600;++trial) {
        int first=0;int32_t stamped_r;
        random_history(&stamped);model=stamped;random_masks(&m1);random_masks(&m2);(void)random_lit(lit);
        while(!lit[first])++first;
        chain_update(&stamped,&m1);(void)stamp_chain(&stamped,&m1,lit);stamped_r=stamped.r[first];
        chain_update(&stamped,&m2);(void)stamp_chain(&stamped,&m2,lit);
        with_lit_as_white(&w,&m1,lit);chain_update(&model,&w);with_lit_as_white(&w,&m2,lit);chain_update(&model,&w);
        mismatches+=!same_fog(&stamped,&model);
        carried+=stamped.color[4*first+2]==(uint8_t)stamped_r && stamped.color[4*first+3]==255;
    }
    CHECK(!mismatches && carried==600);
}
static void explored_stays_after_an_update_without_the_room(void) {
    static chain_fog stamped,model;static chain_masks m1,m2,w;static uint8_t lit[CHAIN_CELLS];
    int trial,mismatches=0,kept=1;
    for(trial=0;trial<600;++trial) {
        int i;
        random_history(&stamped);model=stamped;random_masks(&m1);random_masks(&m2);(void)random_lit(lit);
        chain_update(&stamped,&m1);(void)stamp_chain(&stamped,&m1,lit);chain_update(&stamped,&m2);
        with_lit_as_white(&w,&m1,lit);chain_update(&model,&w);chain_update(&model,&m2);
        mismatches+=!same_fog(&stamped,&model);
        for(i=0;i<CHAIN_CELLS;++i)if(lit[i])kept&=stamped.g[i]==255 && stamped.g_copy[i]==255 && stamped.color[4*i+1]==255;
    }
    CHECK(!mismatches && kept);
}
static int chebyshev_to_lit(const uint8_t *lit,int i) {
    int x=i%CHAIN_SIZE,z=i/CHAIN_SIZE,best=1<<20,k;
    for(k=0;k<CHAIN_CELLS;++k)if(lit[k]) {
        int dx=abs(k%CHAIN_SIZE-x),dz=abs(k/CHAIN_SIZE-z),d=dx>dz?dx:dz;
        if(d<best)best=d;
    }
    return best;
}
static void the_stamp_writes_only_within_the_blurs_reach(void) {
    static chain_fog before,after;static chain_masks m;static uint8_t lit[CHAIN_CELLS];int trial,outside=0,i;size_t written;
    for(trial=0;trial<300;++trial) {
        int x0=4+below(CHAIN_SIZE-12),z0=below(CHAIN_SIZE-4),xx,zz;
        random_history(&before);random_masks(&m);chain_update(&before,&m);
        memset(lit,0,sizeof(lit));
        for(zz=z0;zz<z0+3;++zz)for(xx=x0;xx<x0+3;++xx)lit[zz*CHAIN_SIZE+xx]=1;
        after=before;(void)stamp_chain(&after,&m,lit);
        for(i=0;i<CHAIN_CELLS;++i) {
            int moved=after.r[i]!=before.r[i] || after.g[i]!=before.g[i] || after.g_copy[i]!=before.g_copy[i] ||
                memcmp(&after.color[4*i],&before.color[4*i],4);
            outside+=moved && chebyshev_to_lit(lit,i)>WL3_ROOM_BLUR_PASSES;
        }
        outside+=memcmp(after.r_copy,before.r_copy,sizeof(before.r_copy))!=0 || memcmp(after.blend_r,before.blend_r,sizeof(before.blend_r))!=0;
        outside+=memcmp(after.blend_g,before.blend_g,sizeof(before.blend_g))!=0;
    }
    CHECK(!outside);
    random_history(&before);random_masks(&m);chain_update(&before,&m);after=before;memset(lit,0,sizeof(lit));
    CHECK(stamp_chain(&after,&m,lit)==0 && same_fog(&after,&before));
    for(i=0;i<CHAIN_CELLS;++i){m.white[i]=(uint8_t)(i%CHAIN_SIZE<12);lit[i]=(uint8_t)(i%CHAIN_SIZE<6);}
    chain_update(&before,&m);after=before;
    CHECK(stamp_chain(&after,&m,lit)==0 && same_fog(&after,&before));
    memset(lit,0,sizeof(lit));lit[CHAIN_SIZE*10+18]=1;memset(&m,0,sizeof(m));chain_update(&before,&m);after=before;
    written=stamp_chain(&after,&m,lit);
    CHECK(written>9 && written<=(size_t)(2*WL3_ROOM_BLUR_PASSES+1)*(2*WL3_ROOM_BLUR_PASSES+1) && after.g[CHAIN_SIZE*10+18]==255);
}
static void the_blur_is_the_games_kernel_at_every_size(void) {
    static uint16_t in[72*72],out[72*72];static int32_t read[72*72],write[72*72];int size,trial,mismatches=0,strays=0;long cells=0;
    for(size=3;size<=72;++size)for(trial=0;trial<20;++trial) {
        int n=size*size,i,last=n-size-1;wl3_room_box b;
        for(i=0;i<n;++i){in[i]=(uint16_t)(below(3)?0:below(256));read[i]=write[i]=in[i];out[i]=0xFFFF;}
        b.x0=below(size);b.x1=b.x0+below(size-b.x0);b.z0=below(size);b.z1=b.z0+below(size-b.z0);
        blur(in,out,size,last,b);
        for(i=0;i<n;++i)blur_job(read,write,size,size-1,last,i);
        for(i=0;i<n;++i) {
            int x=i%size,z=i/size;
            if(x<b.x0 || x>b.x1 || z<b.z0 || z>b.z1){strays+=out[i]!=0xFFFF;continue;}
            ++cells;mismatches+=out[i]!=(uint16_t)write[i];
        }
    }
    CHECK(!mismatches && !strays && cells>100000);
}
static void the_stamp_never_lowers_r_or_g(void) {
    static chain_fog before,after;static chain_masks m;static uint8_t lit[CHAIN_CELLS];int trial,i,lowered=0,raised=0;
    for(trial=0;trial<300;++trial) {
        memset(&before,0,sizeof(before));
        for(i=0;i<CHAIN_CELLS;++i){before.r[i]=below(256);before.g[i]=before.g_copy[i]=below(256);}
        random_masks(&m);(void)random_lit(lit);after=before;(void)stamp_chain(&after,&m,lit);
        for(i=0;i<CHAIN_CELLS;++i){lowered+=after.r[i]<before.r[i] || after.g[i]<before.g[i];raised+=after.r[i]>before.r[i];}
    }
    CHECK(!lowered && raised);
}
static void a_stamp_it_cant_make_safely_writes_nothing(void) {
    static chain_fog before,after;static chain_masks m;static uint8_t mask[CHAIN_CELLS];wl3_room_fog v;wl3_room_scratch s;
    wl3_room_box box={2,2,4,4},outside={20,20,24,24};
    random_history(&before);random_masks(&m);chain_update(&before,&m);after=before;
    memset(mask,WL3_ROOM_CELL_LIT,sizeof(mask));
    v.r=after.r;v.g=after.g;v.g_copy=after.g_copy;v.color=after.color;v.red=m.red;v.white=m.white;v.cached=m.cached;
    v.size=CHAIN_SIZE;v.last_row_start=CHAIN_CELLS-CHAIN_SIZE;s.a=scratch_a;s.b=scratch_b;
    CHECK(wl3_room_stamp(&v,mask,box,s)==0 && same_fog(&after,&before));
    v.last_row_start=CHAIN_CELLS-CHAIN_SIZE-1;
    CHECK(wl3_room_stamp(&v,mask,outside,s)==0 && same_fog(&after,&before));
    v.size=0;CHECK(wl3_room_stamp(&v,mask,box,s)==0 && same_fog(&after,&before));
    v.size=CHAIN_SIZE;CHECK(wl3_room_stamp(&v,mask,box,s)>0);
}
static void test_stamp(void) {
    the_stamp_is_the_chain_with_the_lit_cells_in_sight();across_updates_the_next_image_starts_from_the_stamp();
    explored_stays_after_an_update_without_the_room();the_stamp_writes_only_within_the_blurs_reach();
    the_blur_is_the_games_kernel_at_every_size();the_stamp_never_lowers_r_or_g();
    a_stamp_it_cant_make_safely_writes_nothing();
    printf("PASS two_way_los_rooms stamp against the fog's job chain ported from the image (ResetBuffers, Combine, four "
           "blur passes each with its copy back, RevealMap writing GCopy only where R > G and its copy back, Fill) on a "
           "%d x %d texture: after the chain, the stamp leaves R, G, GCopy and all four colour bytes exactly as the chain "
           "with the lit cells added to its white mask, lit cells on the texture's edges included; across two updates "
           "the next image's B and A start from the stamp; after an update without the room explored stays 255; only "
           "cells within %d of a lit cell move, RCopy and the blend buffers never; nothing lit, lit cells the fog lit "
           "already, a bad last-row index, a box off the texture or no texture write nothing, and over any channels the "
           "stamp never lowers R or G; the blur (a plain 3x3 box "
           "in SSE2 inside the first and last row and column, the game's kernel there) equals the decompiled job over "
           "random boxes at every texture size from 3 to 72\n",CHAIN_SIZE,CHAIN_SIZE,WL3_ROOM_BLUR_PASSES);
}

/* ---- squares, rooms and lit cells (pure) ----------------------------------------------------------------------- */
static void squares_within_the_radius_nearest_first(void) {
    static wl3_room_offset o[WL3_ROOM_MAX_OFFSETS];static short index[WL3_ROOM_SPAN*WL3_ROOM_SPAN];
    int r=WL3_ROOM_RADIUS,dx,dz,in_disc=0,missing=0,order=1,indexed=1;size_t n=wl3_room_offsets(r,o,WL3_COUNT(o)),k;
    double area=3.14159265358979*(double)r*(double)r;
    for(dz=-r;dz<=r;++dz)for(dx=-r;dx<=r;++dx)if(dx*dx+dz*dz<=r*r) {
        int found=0;
        ++in_disc;
        for(k=0;k<n;++k)found+=o[k].dx==dx && o[k].dz==dz;
        missing+=found!=1;
    }
    for(k=1;k<n;++k)order&=o[k-1].dx*o[k-1].dx+o[k-1].dz*o[k-1].dz<=o[k].dx*o[k].dx+o[k].dz*o[k].dz;
    CHECK(n==(size_t)in_disc && !missing && order && o[0].dx==0 && o[0].dz==0);
    CHECK(fabs((double)n-area)<0.02*area);
    CHECK(!wl3_room_offsets(r,o,(size_t)in_disc-1) && wl3_room_offsets(0,o,1)==1 && !wl3_room_offsets(-1,o,4));
    n=wl3_room_offsets(r,o,WL3_COUNT(o));wl3_room_offset_index(o,n,index);
    for(dz=-r;dz<=r;++dz)for(dx=-r;dx<=r;++dx) {
        short at=index[(dz+r)*WL3_ROOM_SPAN+dx+r];
        indexed&=dx*dx+dz*dz<=r*r?at>=0 && o[at].dx==dx && o[at].dz==dz:at==-1;
    }
    CHECK(indexed);
}
static int mob_a,mob_b,mob_c,zone_x,zone_y;
static wl3_room_member mem(const void *mob,const void *zone,uint32_t counter,int cx,int cz) {
    wl3_room_member m;m.mob=mob;m.zone=zone;m.zone_id=zone==&zone_x?70u:71u;m.counter=counter;m.cx=cx;m.cz=cz;
    m.eye.x=(float)cx*WL3_LU_SQUARE_M;m.eye.y=1.0f;m.eye.z=(float)cz*WL3_LU_SQUARE_M;
    return m;
}
static unsigned observe(wl3_rooms *s,const wl3_room_member *m,size_t n,uint64_t now) {
    static const void *const both[2]={&zone_x,&zone_y};size_t ended=0;wl3_room_zone gone[WL3_ROOM_ZONES];
    return wl3_room_observe(s,m,n,both,2,now,WL3_LU_RECHECK_MS,gone,WL3_COUNT(gone),&ended);
}
static void finish(wl3_rooms *s,int i,size_t squares,uint64_t now,const int *lit) {
    size_t k;
    for(k=0;k<squares && s->room[i].pending;++k)wl3_room_advance(s,i,k!=1,lit?lit[k]:1,now,squares);
}
static int restarted_as(const wl3_room *r,wl3_room_trigger t,uint64_t now) {return r->pending && r->trigger==t && r->start_us==now && !r->next;}
static void a_new_member_starts_a_room_and_shows_it_when_it_finishes(void) {
    static wl3_rooms s;wl3_room_member m[2];int a,b,z;
    static const int lit[3]={1,1,0};
    wl3_room_reset(&s);
    m[0]=mem(&mob_a,&zone_x,4,0,0);m[1]=mem(&mob_b,&zone_x,4,5,5);
    CHECK(!observe(&s,m,2,100));
    z=wl3_room_zone_of(&s,&zone_x);
    CHECK(z>=0 && s.zone[z].id==70 && s.zone[z].party_waiting && s.zone[z].party_start_us==100);
    a=wl3_room_next(&s);b=wl3_room_next(&s);
    CHECK(a>=0 && b>=0 && a!=b && wl3_room_next(&s)==a && restarted_as(&s.room[a],WL3_ROOM_START,100) && s.room[a].counter==4);
    CHECK(restarted_as(&s.room[b],WL3_ROOM_START,100));
    wl3_room_advance(&s,a,1,1,150,3);
    CHECK(s.room[a].pending && s.room[a].next==1 && !s.room[a].shown.valid && wl3_room_pending(&s));
    wl3_room_advance(&s,a,0,1,160,3);wl3_room_advance(&s,a,1,0,170,3);
    CHECK(!s.room[a].pending && s.room[a].finished_us==170);
    CHECK(s.zone[z].stats.finished[WL3_ROOM_START]==1 && s.zone[z].stats.max_us[WL3_ROOM_START]==70);
    CHECK(s.room[a].shown.valid && s.room[a].shown.cx==0 && wl3_room_bit(s.room[a].shown.lit,0) && !wl3_room_bit(s.room[a].shown.lit,1));
    CHECK(!wl3_room_bit(s.room[a].shown.node,1) && wl3_room_bit(s.room[a].shown.node,2) && !wl3_room_bit(s.room[a].shown.lit,2));
    CHECK(s.zone[z].stats.squares==2 && s.zone[z].stats.lit==1 && s.zone[z].party_waiting && !s.zone[z].stats.party_us);
    finish(&s,b,3,400,lit);
    CHECK(!s.room[b].pending && s.zone[z].stats.finished[WL3_ROOM_START]==2 && s.zone[z].stats.max_us[WL3_ROOM_START]==300);
    CHECK(!s.zone[z].party_waiting && s.zone[z].stats.party_us==300 && !wl3_room_pending(&s) && wl3_room_next(&s)<0);
    CHECK(s.zone[z].stats.sum_us[WL3_ROOM_START]==70+300);
    wl3_room_advance(&s,a,1,1,500,3);CHECK(s.room[a].next==3 && s.zone[z].stats.finished[WL3_ROOM_START]==2);
}
static int room_index(const wl3_rooms *s,const void *mob) {int i;for(i=0;i<WL3_ROOM_SLOTS;++i)if(s->room[i].mob==mob)return i;return -1;}
static void a_scan_owed_dates_what_it_starts_from_the_first_frame_without_one(void) {
    static wl3_rooms s;wl3_room_member m[3];int a,b,c,x,y;
    wl3_room_reset(&s);
    m[0]=mem(&mob_a,&zone_x,4,0,0);(void)observe(&s,m,1,100);a=room_index(&s,&mob_a);x=wl3_room_zone_of(&s,&zone_x);
    wl3_room_note_unscanned(&s,130,WL3_LU_SLICE_DEAREST);wl3_room_note_unscanned(&s,146,WL3_LU_SLICE_DEAREST);
    CHECK(s.owed && s.owed_since_us==130);
    m[1]=mem(&mob_b,&zone_x,4,5,5);m[2]=mem(&mob_c,&zone_y,1,9,9);(void)observe(&s,m,3,160);
    b=room_index(&s,&mob_b);c=room_index(&s,&mob_c);y=wl3_room_zone_of(&s,&zone_y);
    if(a<0 || b<0 || c<0 || x<0 || y<0){CHECK(!"rooms and fights");return;}
    CHECK(!s.owed && s.room[a].start_us==100 && s.room[b].start_us==130 && s.room[c].start_us==130);
    CHECK(s.zone[x].party_start_us==100 && s.zone[y].party_start_us==130);
    CHECK(s.zone[x].stats.unscanned==2 && !s.zone[y].stats.unscanned);
    wl3_room_note_unscanned(&s,170,WL3_LU_SLICE_LAST);CHECK(s.zone[x].stats.unscanned==3 && s.zone[y].stats.unscanned==1);
    CHECK(s.zone[x].stats.slices==(1u<<WL3_LU_SLICE_DEAREST|1u<<WL3_LU_SLICE_LAST) && s.zone[y].stats.slices==1u<<WL3_LU_SLICE_LAST);
    (void)observe(&s,m,3,180);CHECK(!s.owed && s.room[b].start_us==130);
    finish(&s,b,3,200,NULL);
    CHECK(s.zone[x].stats.max_us[WL3_ROOM_START]==70 && s.zone[x].stats.sum_us[WL3_ROOM_START]==70);
    wl3_room_note_square(&s,a,40);wl3_room_note_square(&s,a,25);wl3_room_note_square(&s,c,7);wl3_room_note_square(&s,-1,99);
    wl3_room_note_scan(&s,90,WL3_LU_SLICE_DEAREST);wl3_room_note_scan(&s,60,WL3_LU_SLICE_DEAREST);
    CHECK(s.zone[x].stats.max_square_us==40 && s.zone[y].stats.max_square_us==7);
    CHECK(s.zone[x].stats.max_scan_us==90 && s.zone[y].stats.max_scan_us==90);
}
static void a_clock_read_earlier_than_the_last_records_nothing_huge(void) {
    static wl3_rooms s;wl3_room_member m[1];int a,x;
    wl3_room_reset(&s);
    m[0]=mem(&mob_a,&zone_x,4,0,0);(void)observe(&s,m,1,130);a=room_index(&s,&mob_a);x=wl3_room_zone_of(&s,&zone_x);
    if(a<0 || x<0){CHECK(!"a room");return;}
    wl3_room_note_square(&s,a,40);wl3_room_note_square(&s,a,(uint64_t)0-5);
    wl3_room_note_scan(&s,90,WL3_LU_SLICE_DEAREST);wl3_room_note_scan(&s,(uint64_t)0-5,WL3_LU_SLICE_DEAREST);
    finish(&s,a,3,120,NULL);
    CHECK(s.zone[x].stats.max_square_us==40 && s.zone[x].stats.max_scan_us==90 && s.zone[x].stats.finished[WL3_ROOM_START]==1);
    CHECK(!s.zone[x].stats.max_us[WL3_ROOM_START] && !s.zone[x].stats.sum_us[WL3_ROOM_START] && !s.zone[x].stats.party_us);
}
static void a_move_restarts_and_keeps_the_shown_squares_until_it_finishes(void) {
    static wl3_rooms s;wl3_room_member m[1];int a,z;
    wl3_room_reset(&s);m[0]=mem(&mob_a,&zone_x,0,0,0);(void)observe(&s,m,1,100);a=wl3_room_next(&s);finish(&s,a,3,110,NULL);
    z=wl3_room_zone_of(&s,&zone_x);
    m[0].cx=1;(void)observe(&s,m,1,120);
    CHECK(restarted_as(&s.room[a],WL3_ROOM_MOVE,120) && s.room[a].work.cx==1 && !s.zone[z].stats.restarts);
    CHECK(s.room[a].shown.valid && s.room[a].shown.cx==0 && wl3_room_bit(s.room[a].shown.lit,0));
    wl3_room_advance(&s,a,1,0,125,3);
    m[0].cz=2;(void)observe(&s,m,1,130);
    CHECK(restarted_as(&s.room[a],WL3_ROOM_MOVE,130) && s.zone[z].stats.restarts==1 && s.room[a].work.cz==2 && s.room[a].shown.cx==0);
    finish(&s,a,3,190,NULL);
    CHECK(s.room[a].shown.cx==1 && s.room[a].shown.cz==2 && s.zone[z].stats.finished[WL3_ROOM_MOVE]==1);
    CHECK(s.zone[z].stats.max_us[WL3_ROOM_MOVE]==60);
    (void)observe(&s,m,1,200);CHECK(!wl3_room_pending(&s) && s.zone[z].stats.restarts==1);
    m[0].cx=2;(void)observe(&s,m,1,210);finish(&s,a,3,220,NULL);
    CHECK(s.zone[z].stats.finished[WL3_ROOM_MOVE]==2 && s.zone[z].stats.max_us[WL3_ROOM_MOVE]==60);
}
static void settling_inside_the_square_restarts_the_room_once(void) {
    static wl3_rooms s;wl3_room_member m[1];int a,z;
    wl3_room_reset(&s);m[0]=mem(&mob_a,&zone_x,0,0,0);(void)observe(&s,m,1,100);a=wl3_room_next(&s);finish(&s,a,3,110,NULL);
    z=wl3_room_zone_of(&s,&zone_x);
    m[0].eye.x+=2*WL3_LU_SETTLE_M;(void)observe(&s,m,1,120);CHECK(!wl3_room_pending(&s));
    (void)observe(&s,m,1,130);
    CHECK(restarted_as(&s.room[a],WL3_ROOM_MOVE,130) && s.room[a].work.cx==0 && s.room[a].shown.valid);
    finish(&s,a,3,140,NULL);(void)observe(&s,m,1,150);
    CHECK(!wl3_room_pending(&s) && s.zone[z].stats.finished[WL3_ROOM_MOVE]==1);
    m[0].eye.z+=WL3_LU_SETTLE_M/2;(void)observe(&s,m,1,160);(void)observe(&s,m,1,170);CHECK(!wl3_room_pending(&s));
    m[0].eye.z+=WL3_LU_STILL_M/2;(void)observe(&s,m,1,180);m[0].eye.z+=WL3_LU_STILL_M/2;(void)observe(&s,m,1,190);
    CHECK(!wl3_room_pending(&s));
    m[0].eye.z+=WL3_LU_SETTLE_M;(void)observe(&s,m,1,200);CHECK(!wl3_room_pending(&s));
    (void)observe(&s,m,1,210);CHECK(restarted_as(&s.room[a],WL3_ROOM_MOVE,210));
}
static void a_counter_move_or_a_merge_restarts_the_room(void) {
    static wl3_rooms s;wl3_room_member m[1];int a,z;
    wl3_room_reset(&s);m[0]=mem(&mob_a,&zone_x,3,0,0);(void)observe(&s,m,1,100);a=wl3_room_next(&s);finish(&s,a,3,110,NULL);
    m[0].counter=4;(void)observe(&s,m,1,120);
    CHECK(restarted_as(&s.room[a],WL3_ROOM_BLOCKERS,120) && s.room[a].counter==4 && s.room[a].shown.valid);
    finish(&s,a,3,150,NULL);z=wl3_room_zone_of(&s,&zone_x);
    CHECK(s.zone[z].stats.finished[WL3_ROOM_BLOCKERS]==1 && s.zone[z].stats.max_us[WL3_ROOM_BLOCKERS]==30);
    m[0]=mem(&mob_a,&zone_y,9,0,0);(void)observe(&s,m,1,160);
    CHECK(restarted_as(&s.room[a],WL3_ROOM_START,160) && s.room[a].zone==&zone_y && s.room[a].counter==9);
    CHECK(s.room[a].shown.valid && wl3_room_zone_of(&s,&zone_y)>=0 && wl3_room_zone_of(&s,&zone_x)>=0);
}
static void a_room_whose_character_isnt_a_member_is_dropped(void) {
    static wl3_rooms s;wl3_room_member m[2];int a,b;
    wl3_room_reset(&s);m[0]=mem(&mob_a,&zone_x,0,0,0);m[1]=mem(&mob_b,&zone_x,0,4,4);(void)observe(&s,m,2,100);
    a=wl3_room_next(&s);b=wl3_room_next(&s);
    (void)observe(&s,m,1,110);
    CHECK(!s.room[b].mob && !s.room[b].pending && !s.room[b].shown.valid && s.room[a].mob && wl3_room_pending(&s));
    (void)observe(&s,m,0,120);
    CHECK(!s.room[a].mob && !wl3_room_pending(&s) && !s.zone[wl3_room_zone_of(&s,&zone_x)].party_waiting);
    m[0].mob=NULL;(void)observe(&s,m,1,130);CHECK(!wl3_room_pending(&s));
}
static void a_fight_no_longer_live_ends_with_its_counts(void) {
    static wl3_rooms s;wl3_room_member m[1];wl3_room_zone gone[WL3_ROOM_ZONES];size_t ended=0;
    static const void *const only_y[1]={&zone_y};int a;
    wl3_room_reset(&s);m[0]=mem(&mob_a,&zone_x,0,0,0);(void)observe(&s,m,1,100);a=wl3_room_next(&s);finish(&s,a,3,110,NULL);
    (void)wl3_room_observe(&s,m,0,only_y,1,120,WL3_LU_RECHECK_MS,gone,WL3_COUNT(gone),&ended);
    CHECK(!s.room[a].mob && ended==1 && gone[0].zone==&zone_x && gone[0].id==70 && gone[0].stats.finished[WL3_ROOM_START]==1);
    CHECK(gone[0].stats.squares==2 && wl3_room_zone_of(&s,&zone_x)<0);
    (void)wl3_room_observe(&s,m,0,only_y,1,130,WL3_LU_RECHECK_MS,gone,0,&ended);CHECK(!ended);
}
static void rechecks_wait_for_nothing_pending_and_go_oldest_first(void) {
    static wl3_rooms s;wl3_room_member m[3];int a,b,c;uint64_t t;
    wl3_room_reset(&s);m[0]=mem(&mob_a,&zone_x,0,0,0);m[1]=mem(&mob_b,&zone_x,0,4,4);(void)observe(&s,m,2,100);
    a=wl3_room_next(&s);b=wl3_room_next(&s);finish(&s,b,3,150,NULL);finish(&s,a,3,200,NULL);
    t=150+WL3_LU_RECHECK_MS;
    (void)observe(&s,m,2,t-1);CHECK(!wl3_room_pending(&s));
    (void)observe(&s,m,2,t);
    CHECK(restarted_as(&s.room[b],WL3_ROOM_RECHECK,t) && !s.room[a].pending && s.room[b].work.cx==4);
    (void)observe(&s,m,2,t+100);CHECK(!s.room[a].pending && s.room[b].start_us==t);
    m[2]=mem(&mob_c,&zone_x,0,9,9);(void)observe(&s,m,3,t+110);c=wl3_room_next(&s);
    CHECK(c!=b && restarted_as(&s.room[c],WL3_ROOM_START,t+110) && wl3_room_next(&s)==c);
    finish(&s,c,3,t+120,NULL);CHECK(wl3_room_next(&s)==b);
    finish(&s,b,3,t+130,NULL);
    CHECK(s.zone[wl3_room_zone_of(&s,&zone_x)].stats.finished[WL3_ROOM_RECHECK]==1);
    (void)observe(&s,m,3,200+WL3_LU_RECHECK_MS);CHECK(restarted_as(&s.room[a],WL3_ROOM_RECHECK,200+WL3_LU_RECHECK_MS));
}
static void rooms_and_fights_past_the_tables_are_left_out(void) {
    static wl3_rooms s;static int mobs[WL3_ROOM_SLOTS+1],zones[WL3_ROOM_ZONES+1];wl3_room_member m[WL3_ROOM_SLOTS+1];
    const void *live[WL3_ROOM_ZONES+1];wl3_room_zone gone[WL3_ROOM_ZONES+1];size_t i,ended;unsigned left_out;int filled=1;
    wl3_room_reset(&s);
    for(i=0;i<WL3_COUNT(m);++i)m[i]=mem(&mobs[i],&zone_x,0,(int)i,0);
    left_out=observe(&s,m,WL3_COUNT(m),5);
    for(i=0;i<WL3_ROOM_SLOTS;++i)filled&=s.room[i].mob==&mobs[i];
    CHECK(left_out==1 && filled);
    wl3_room_reset(&s);
    for(i=0;i<WL3_ROOM_ZONES+1;++i){m[i]=mem(&mobs[i],&zones[i],0,0,0);live[i]=&zones[i];}
    left_out=wl3_room_observe(&s,m,WL3_ROOM_ZONES+1,live,WL3_ROOM_ZONES+1,5,WL3_LU_RECHECK_MS,gone,WL3_COUNT(gone),&ended);
    CHECK(left_out==1 && wl3_room_zone_of(&s,&zones[WL3_ROOM_ZONES])<0 && wl3_room_zone_of(&s,&zones[WL3_ROOM_ZONES-1])>=0);
    wl3_room_advance(&s,-1,1,1,7,3);wl3_room_advance(&s,WL3_ROOM_SLOTS,1,1,7,3);
    wl3_room_advance(&s,0,1,1,7,WL3_ROOM_MAX_OFFSETS+1);wl3_room_advance(&s,0,1,1,7,0);
    CHECK(s.room[0].next==0 && !s.zone[0].stats.squares && wl3_room_zone_of(&s,NULL)<0);
}
static void stamps_and_skips_count_in_the_fights_with_a_shown_room(void) {
    static wl3_rooms s;wl3_room_member m[2];wl3_room_marked mk;int a,x,y;
    wl3_room_reset(&s);memset(&mk,0,sizeof(mk));
    m[0]=mem(&mob_a,&zone_x,0,0,0);m[1]=mem(&mob_b,&zone_y,0,4,4);(void)observe(&s,m,2,100);
    a=wl3_room_next(&s);if(s.room[a].zone!=&zone_x)a=wl3_room_next(&s);
    finish(&s,a,3,110,NULL);x=wl3_room_zone_of(&s,&zone_x);y=wl3_room_zone_of(&s,&zone_y);
    m[0].cx=1;(void)observe(&s,m,2,115);CHECK(s.room[a].pending && s.room[a].shown.valid);
    mk.grey=7;wl3_room_note_stamp(&s,mk,40);mk.grey=3;wl3_room_note_stamp(&s,mk,25);wl3_room_note_skip(&s);
    CHECK(s.zone[x].stats.stamps==2 && s.zone[x].stats.stamp_us_sum==65 && s.zone[x].stats.stamp_us_max==40);
    CHECK(s.zone[x].stats.grey_max==7 && s.zone[x].stats.grey_last==3 && s.zone[x].stats.skipped==1);
    CHECK(!s.zone[y].stats.stamps && !s.zone[y].stats.skipped && !s.zone[y].stats.grey_max && !s.zone[y].stats.stamp_us_sum);
}
#define TEST_CELL_M 0.75f
static wl3_lu_grid test_grid(int size,float origin) {
    wl3_lu_grid g;g.origin_x=g.origin_z=origin;g.factor=1.0f/TEST_CELL_M;g.size=size;g.max=size-1;g.cells=(size_t)size*(size_t)size;
    return g;
}
static void shown(wl3_room *r,const void *mob,int cx,int cz,const size_t *lit,size_t n) {
    size_t k;
    memset(r,0,sizeof(*r));r->mob=mob;r->shown.valid=1;r->shown.cx=cx;r->shown.cz=cz;
    for(k=0;k<n;++k)r->shown.lit[lit[k]/64]|=(uint64_t)1<<(lit[k]%64);
}
static void each_lit_cell_is_marked_once_and_squares_off_the_grid_are_skipped(void) {
    static wl3_rooms s;static wl3_room_offset o[WL3_ROOM_MAX_OFFSETS];static uint8_t mask[40*40];static int32_t r[40*40];
    static short index[WL3_ROOM_SPAN*WL3_ROOM_SPAN];
    size_t n=wl3_room_offsets(WL3_ROOM_RADIUS,o,WL3_COUNT(o)),lit[3],i,cells[64],count,c;wl3_lu_grid g=test_grid(40,0.0f);
    wl3_room_marked m;int footprint_ok=1,x,z;
    wl3_room_offset_index(o,n,index);
    wl3_room_reset(&s);
    lit[0]=(size_t)index[(0+WL3_ROOM_RADIUS)*WL3_ROOM_SPAN+0+WL3_ROOM_RADIUS];
    lit[1]=(size_t)index[(0+WL3_ROOM_RADIUS)*WL3_ROOM_SPAN+1+WL3_ROOM_RADIUS];
    lit[2]=(size_t)index[(0+WL3_ROOM_RADIUS)*WL3_ROOM_SPAN-1+WL3_ROOM_RADIUS];
    shown(&s.room[0],&mob_a,5,5,lit,3);shown(&s.room[1],&mob_b,6,5,lit,2);
    memset(mask,0xAA,sizeof(mask));memset(r,0,sizeof(r));r[wl3_lu_cell(&g,6*WL3_LU_SQUARE_M,5*WL3_LU_SQUARE_M)]=40;
    m=wl3_room_mark(&s,o,n,&g,r,mask);
    CHECK(m.squares==4 && m.grey==3);
    for(x=4;x<=7;++x) {
        count=wl3_lu_footprint(&g,v3_of((float)x*WL3_LU_SQUARE_M,(float)5*WL3_LU_SQUARE_M),0.5f*WL3_LU_SQUARE_M,cells,WL3_COUNT(cells));
        for(c=0;c<count;++c)footprint_ok&=(mask[cells[c]]&WL3_ROOM_CELL_LIT)!=0;
        footprint_ok&=(mask[wl3_lu_cell(&g,(float)x*WL3_LU_SQUARE_M,(float)5*WL3_LU_SQUARE_M)]&WL3_ROOM_CELL_SQUARE)!=0;
    }
    for(i=0,count=0;i<g.cells;++i)count+=(mask[i]&WL3_ROOM_CELL_LIT)!=0;
    CHECK(footprint_ok && m.cells==count && count==9*3 && m.box.x0==7 && m.box.x1==15 && m.box.z0==9 && m.box.z1==11);
    for(z=0;z<40;++z)for(x=0;x<40;++x)if(mask[z*40+x]&WL3_ROOM_CELL_LIT)footprint_ok&=x>=m.box.x0 && x<=m.box.x1 && z>=m.box.z0 && z<=m.box.z1;
    CHECK(footprint_ok);
    shown(&s.room[0],&mob_a,0,5,lit,3);s.room[1].mob=NULL;
    m=wl3_room_mark(&s,o,n,&g,r,mask);
    CHECK(m.squares==2 && m.cells==4*3 && m.box.x0==0 && m.box.x1==3);
    g=test_grid(40,-1.5f);m=wl3_room_mark(&s,o,n,&g,r,mask);CHECK(m.squares==3);
    s.room[0].shown.valid=0;m=wl3_room_mark(&s,o,n,&g,r,mask);
    for(i=0,count=0;i<g.cells;++i)count+=mask[i]!=0;
    CHECK(!m.squares && !m.cells && m.box.x1<m.box.x0 && !count);
    shown(&s.room[0],&mob_a,5,5,lit,1);
    CHECK(wl3_room_square_lit(&s,index,5,5)==1 && wl3_room_square_lit(&s,index,6,5)==0 && wl3_room_square_lit(&s,index,30,5)==0);
    s.room[0].shown.valid=0;CHECK(wl3_room_square_lit(&s,index,5,5)==0);
}
/* The lit cells as the drawn units' footprint gives them, one square at a time. */
static wl3_room_marked mark_by_footprint(const wl3_rooms *s,const wl3_room_offset *o,size_t n,const wl3_lu_grid *g,
                                         const int32_t *r,uint8_t *mask) {
    static size_t cells[4096];wl3_room_marked m;size_t i,k,c,count;
    memset(&m,0,sizeof(m));m.box.x1=m.box.z1=-1;memset(mask,0,g->cells);
    for(i=0;i<WL3_ROOM_SLOTS;++i)for(k=0;k<n;++k) {
        const wl3_room_squares *q=&s->room[i].shown;float x,z;int ix,iz;size_t centre;
        if(!s->room[i].mob || !q->valid || !wl3_room_bit(q->lit,k))continue;
        x=(float)(q->cx+o[k].dx)*WL3_LU_SQUARE_M;z=(float)(q->cz+o[k].dz)*WL3_LU_SQUARE_M;
        ix=wl3_lu_round_to_int((x-g->origin_x)*g->factor);iz=wl3_lu_round_to_int((z-g->origin_z)*g->factor);
        if(ix<0 || ix>g->max || iz<0 || iz>g->max)continue;
        centre=wl3_lu_cell(g,x,z);
        if(!(mask[centre]&WL3_ROOM_CELL_SQUARE)){mask[centre]|=WL3_ROOM_CELL_SQUARE;++m.squares;m.grey+=r[centre]==0;}
        count=wl3_lu_footprint(g,v3_of(x,z),0.5f*WL3_LU_SQUARE_M,cells,WL3_COUNT(cells));
        for(c=0;c<count;++c) {
            int cx=(int)(cells[c]%(size_t)g->size),cz=(int)(cells[c]/(size_t)g->size);
            if(!(mask[cells[c]]&WL3_ROOM_CELL_LIT)){mask[cells[c]]|=WL3_ROOM_CELL_LIT;++m.cells;}
            if(m.box.x1<m.box.x0){m.box.x0=m.box.x1=cx;m.box.z0=m.box.z1=cz;}
            if(cx<m.box.x0)m.box.x0=cx;
            if(cx>m.box.x1)m.box.x1=cx;
            if(cz<m.box.z0)m.box.z0=cz;
            if(cz>m.box.z1)m.box.z1=cz;
        }
    }
    return m;
}
static void the_mark_is_each_lit_squares_footprint(void) {
    static wl3_rooms s;static wl3_room_offset o[WL3_ROOM_MAX_OFFSETS];static uint8_t fast[100*100],slow[100*100];
    static int32_t r[100*100];static int mobs[3];
    size_t n=wl3_room_offsets(WL3_ROOM_RADIUS,o,WL3_COUNT(o)),k;int trial,mismatches=0,i;
    for(trial=0;trial<300;++trial) {
        wl3_lu_grid g;wl3_room_marked a,b;int rooms_n=1+below(3);
        g.size=30+below(71);g.max=g.size-1;g.cells=(size_t)g.size*(size_t)g.size;
        g.factor=1.0f/(0.4f+(float)below(120)/100.0f);g.origin_x=(float)(below(600)-300)/100.0f;g.origin_z=(float)(below(600)-300)/100.0f;
        for(i=0;i<g.size*g.size;++i)r[i]=below(4)?0:255;
        wl3_room_reset(&s);
        for(i=0;i<rooms_n;++i) {
            wl3_room *room=&s.room[below(WL3_ROOM_SLOTS)];
            room->mob=&mobs[i];room->shown.valid=1;room->shown.cx=below(60)-10;room->shown.cz=below(60)-10;
            for(k=0;k<n;++k)if(below(3))room->shown.lit[k/64]|=(uint64_t)1<<(k%64);
        }
        a=wl3_room_mark(&s,o,n,&g,r,fast);b=mark_by_footprint(&s,o,n,&g,r,slow);
        mismatches+=memcmp(fast,slow,g.cells) || a.cells!=b.cells || a.squares!=b.squares || a.grey!=b.grey ||
            memcmp(&a.box,&b.box,sizeof(a.box));
    }
    CHECK(!mismatches);
}
static void test_rooms_pure(void) {
    squares_within_the_radius_nearest_first();a_new_member_starts_a_room_and_shows_it_when_it_finishes();
    a_scan_owed_dates_what_it_starts_from_the_first_frame_without_one();a_clock_read_earlier_than_the_last_records_nothing_huge();
    a_move_restarts_and_keeps_the_shown_squares_until_it_finishes();settling_inside_the_square_restarts_the_room_once();
    a_counter_move_or_a_merge_restarts_the_room();
    a_room_whose_character_isnt_a_member_is_dropped();a_fight_no_longer_live_ends_with_its_counts();
    rechecks_wait_for_nothing_pending_and_go_oldest_first();rooms_and_fights_past_the_tables_are_left_out();
    stamps_and_skips_count_in_the_fights_with_a_shown_room();
    each_lit_cell_is_marked_once_and_squares_off_the_grid_are_skipped();the_mark_is_each_lit_squares_footprint();
    printf("PASS two_way_los_rooms rooms (pure): every square within %d squares once, nearest first, indexed by offset; a "
           "new member's room starts (START) in its fight, takes turns with the others and shows its squares when it "
           "finishes, with its wall time (the longest and the sum per trigger kept), the fight's squares tested and lit and, when the fight's last room finishes, the "
           "party's time; a frame without a scan counts in every fight, and the next scan dates the rooms and party waits "
           "it starts from the first such frame, leaving earlier ones; each fight keeps its dearest square and every "
           "fight the dearest scan; entering another square or settling still more than %.2f m from the eye it started from (MOVE, "
           "once), the fight's counter moving (BLOCKERS) and changing fights (START, in the new fight) start it again, a "
           "restart while pending counted, the shown squares kept until it finishes; a stamp and a skipped stamp count in "
           "the fights with a shown room, one restarting included, with the stamp's mean, longest and grey counts; "
           "a room whose character isn't a member is dropped, a fight no longer live ends with its counts; with nothing "
           "pending the room finished longest ago rechecks once %u us have passed, one at a time, after any other "
           "pending room; rooms and fights past the tables left out; each lit cell under a lit square's footprint marked "
           "once, the box around them, the squares counted once and those the fog left grey, squares whose centre is off "
           "the grid skipped; the same cells, counts and box as the drawn units' footprint square by square over random "
           "grids, cell sizes, origins and rooms partly off the grid\n",WL3_ROOM_RADIUS,(double)WL3_LU_SETTLE_M,
           WL3_LU_RECHECK_MS);
}

/* ---- the shell on fake game objects -------------------------------------------------------------------------- */
typedef struct { uint64_t q[0x600/8]; } object;
static void set_ptr(void *o,unsigned off,const void *p) {memcpy((unsigned char *)o+off,&p,sizeof(p));}
static void set_int(void *o,unsigned off,int v) {memcpy((unsigned char *)o+off,&v,sizeof(v));}
static void set_float(void *o,unsigned off,float v) {memcpy((unsigned char *)o+off,&v,sizeof(v));}
static void set_byte(void *o,unsigned off,unsigned char v) {((unsigned char *)o)[off]=v;}
static void make_alive(void *o,int on) {set_ptr(o,OBJECT_NATIVE,on?o:NULL);}
static void set_v3(void *o,unsigned off,wl3_los_v3 v) {memcpy((unsigned char *)o+off,&v,sizeof(v));}
static wl3_los_v3 get_v3(const void *o,unsigned off) {wl3_los_v3 v;memcpy(&v,(const unsigned char *)o+off,sizeof(v));return v;}
#define TRANSFORM_POSITION 0x20u
#define TRANSFORM_LOCAL 0x30u
#define FLOOR 27.0f
/* Unequal to the imagined unit's, so a leg that takes one eye height for the other fails. */
#define PC_EYE 1.25f
#define GRID 41
typedef struct { unsigned char b[0x20]; } fake_node;
static fake_node nodes[GRID][GRID];
static int node_present[GRID][GRID];
static fake_node *node_at(int x,int z) {return x>=0 && x<GRID && z>=0 && z<GRID && node_present[x][z]?&nodes[x][z]:NULL;}
static int node_x(const void *n) {return n?(int)(((const fake_node *)n-&nodes[0][0])/GRID):-1;}
static void grid(int x0,int z0,int x1,int z1) {
    int x,z;
    memset(node_present,0,sizeof(node_present));
    for(x=x0;x<=x1;++x)for(z=z0;z<=z1;++z){node_present[x][z]=1;set_float(&nodes[x][z],NODE_Y_POS,FLOOR);}
}
enum { KIND_OTHER, KIND_PC, KIND_NPC };
typedef struct { object mob,eye,body,revealer; int kind; } unit;
static unit pcs[MAX_MEMBERS+2],npcs[2];
#define UNITS (WL3_COUNT(pcs)+WL3_COUNT(npcs))
static unit *unit_at(size_t i) {return i<WL3_COUNT(pcs)?&pcs[i]:&npcs[i-WL3_COUNT(pcs)];}
static unit *unit_of(const void *mob) {size_t i;for(i=0;i<UNITS;++i)if(&unit_at(i)->mob==mob)return unit_at(i);return NULL;}
static object zone_obj[2],list_obj[2],items_obj[2],astar_obj,fow_obj,other_fow;
static void *zone_items[MAX_ZONES+2];
static int zone_count,zones_fail,astar_present,fow_present;
static wl3_los_rule zone_rule[2];
static wl3_lu_zone unit_zones[2];
static int zone_index(const void *zone) {int z;for(z=0;z<2;++z)if(zone==&zone_obj[z])return z;return -1;}
wl3_los_rule wl3_los_sight_rule(void *mob) {int z=zone_index(F(void *,mob,MOB_ZONE));return z<0?WL3_LOS_OFF:zone_rule[z];}
static unit *unit_of(const void *mob);
int wl3_los_downed_party(void *mob) {
    unit *u=unit_of(mob);
    return u && wl3_los_downed(F(unsigned char,mob,MOB_STATE)) && u->kind==KIND_PC;
}
static wl3_lu_slice_rule slice_rule_now;
wl3_lu_slice_rule wl3_lu_slice_rule_in_use(void) {return slice_rule_now;}
size_t wl3_lu_zones_read(wl3_lu_zone *out,size_t capacity) {
    size_t i,n=0;
    for(i=0;i<WL3_COUNT(unit_zones) && n<capacity;++i)if(unit_zones[i].zone)out[n++]=unit_zones[i];
    return n;
}
static void relist(void) {
    int z;size_t i;
    for(z=0;z<2;++z) {
        int n=0;
        for(i=0;i<UNITS;++i)if(F(void *,&unit_at(i)->mob,OBJECT_NATIVE) && F(void *,&unit_at(i)->mob,MOB_ZONE)==&zone_obj[z])
            set_ptr(&items_obj[z],0x20+8u*(unsigned)n++,&unit_at(i)->mob);
        set_int(&items_obj[z],0x18,n);set_ptr(&list_obj[z],0x10,&items_obj[z]);set_int(&list_obj[z],0x18,n);
        set_ptr(&zone_obj[z],WL3_LU_ZONE_MOBS,&list_obj[z]);zone_items[z]=&zone_obj[z];
    }
}
static void fight(int z,int in_combat) {make_alive(&zone_obj[z],1);set_byte(&zone_obj[z],WL3_LU_ZONE_IN_COMBAT,(unsigned char)in_combat);}
static void stand(unit *u,int x,int z) {
    set_v3(&u->eye,TRANSFORM_POSITION,v3((float)x*1.5f,FLOOR+PC_EYE,(float)z*1.5f));set_v3(&u->eye,TRANSFORM_LOCAL,v3(0,PC_EYE,0));
    set_v3(&u->body,TRANSFORM_POSITION,v3((float)x*1.5f,FLOOR,(float)z*1.5f));set_ptr(&u->mob,MOB_CURRENT_SQUARE,node_at(x,z));
}
static void enlist(unit *u,int kind,int zone,int x,int z) {
    memset(u,0,sizeof(*u));u->kind=kind;
    make_alive(&u->mob,1);make_alive(&u->eye,1);make_alive(&u->body,1);make_alive(&u->revealer,1);
    set_ptr(&u->mob,TARGET_CENTER,&u->eye);set_byte(&u->mob,MOB_IN_COMBAT,1);set_ptr(&u->mob,MOB_ZONE,&zone_obj[zone]);
    set_ptr(&u->mob,PC_REVEALER,&u->revealer);set_byte(&u->revealer,REVEALER_ACTIVE,1);
    stand(u,x,z);relist();
}

static uint64_t now_us,tick_step=1,ray_cost,scan_cost,now_ms=50000;
static uint64_t (*ray_cost_of)(void);
static int wall_on,peek_column=-1,node_hole_x=-1,hit_range_calls,node_calls;
static float wall_x=5.25f,hit_range_value;
typedef struct { wl3_los_v3 origin,direction;float length; } ray_call;
static ray_call rays[2048];
static size_t ray_count;
typedef struct { void *viewer,*mob,*target,*parent;float height; } peek_call;
static peek_call peeks[256];
static size_t peek_count;
static uint64_t fake_clock_us(void) {return now_us+=tick_step;}
static void *fake_fow(void) {return fow_present?(void *)&fow_obj:NULL;}
static int fake_zones(zone_list *out) {now_us+=scan_cost;if(zones_fail)return 0;out->items=zone_items;out->count=zone_count;return 1;}
static void *fake_astar(void) {return astar_present?(void *)&astar_obj:NULL;}
static int fake_is_pc(void *o) {unit *u=unit_of(o);return u && u->kind==KIND_PC;}
static wl3_los_v3 fake_position(void *t) {return get_v3(t,TRANSFORM_POSITION);}
static float fake_eye_height(void *t) {return get_v3(t,TRANSFORM_LOCAL).y;}
static void *fake_transform(void *mob) {unit *u=unit_of(mob);return u?(void *)&u->body:NULL;}
static void *fake_node_at(void *astar,wl3_los_v3 at) {
    int x=wl3_lu_round_to_int(at.x/1.5f);
    ++node_calls;
    return astar==&astar_obj && x!=node_hole_x?node_at(x,wl3_lu_round_to_int(at.z/1.5f)):NULL;
}
static void *fake_node_by_id(void *astar,int x,int z) {return astar==&astar_obj?node_at(x,z):NULL;}
/* The corner peek opens only towards a unit seen on peek_column, and only for the leg that passes a parent to ignore
 * (the imagined unit seeing the character), so a square there is lit by the reverse leg alone. */
static int fake_square_visible(void *viewer,void *mob,void *target,float height,void *parent) {
    if(peek_count<WL3_COUNT(peeks)){peek_call c;c.viewer=viewer;c.mob=mob;c.target=target;c.parent=parent;c.height=height;peeks[peek_count]=c;}
    ++peek_count;
    return parent && node_x(viewer)==peek_column;
}
static int fake_raycast(wl3_los_v3 o,wl3_los_v3 d,float length) {
    float end=o.x+d.x*length;
    if(ray_count<WL3_COUNT(rays)){ray_call c;c.origin=o;c.direction=d;c.length=length;rays[ray_count]=c;}
    ++ray_count;now_us+=ray_cost_of?ray_cost_of():ray_cost;
    return wall_on && ((o.x<wall_x)!=(end<wall_x));
}
static float fake_hit_range(void *mob) {(void)mob;++hit_range_calls;return hit_range_value;}

/* The fog: 96 x 96 cells of 0.75 m from the origin, so square x's centre is cell 2x. */
#define FOG_SIZE 96
#define FOG_CELLS (FOG_SIZE*FOG_SIZE)
#define FOG_CELL_M 0.75f
static int32_t fog_r[FOG_CELLS],fog_g[FOG_CELLS],fog_g_copy[FOG_CELLS];
static uint8_t fog_color[4*FOG_CELLS],fog_red[FOG_CELLS],fog_white[FOG_CELLS],fog_cached[FOG_CELLS];
static void set_array(object *o,unsigned off,void *p,int n) {set_ptr(o,off,p);set_int(o,off+8,n);}
static void make_fog(object *o) {
    memset(o,0,sizeof(*o));
    set_int(o,FOW_TEXTURE_SIZE,FOG_SIZE);set_int(o,FOW_SIZE_MINUS_ONE,FOG_SIZE-1);set_int(o,FOW_BUFFER_SIZE,FOG_CELLS);
    set_int(o,FOW_LAST_ROW,FOG_CELLS-FOG_SIZE-1);set_float(o,FOW_FACTOR,1.0f/FOG_CELL_M);
    set_array(o,FOW_R,fog_r,FOG_CELLS);set_array(o,FOW_G,fog_g,FOG_CELLS);set_array(o,FOW_G_COPY,fog_g_copy,FOG_CELLS);
    set_array(o,FOW_CACHED,fog_cached,FOG_CELLS);set_array(o,FOW_COLOR,fog_color,FOG_CELLS);
    set_array(o,FOW_RED,fog_red,FOG_CELLS);set_array(o,FOW_WHITE,fog_white,FOG_CELLS);set_byte(o,FOW_NEEDS_DISPOSE,1);
}
static void fill_fog(void) {
    int i;
    for(i=0;i<FOG_CELLS;++i) {
        fog_red[i]=(uint8_t)(i%37==0);fog_white[i]=(uint8_t)(i%53==0);fog_cached[i]=(uint8_t)(i%71==0);
        fog_r[i]=fog_white[i] || fog_red[i]?255:0;fog_g[i]=fog_g_copy[i]=fog_white[i] || fog_cached[i]?255:(i*7)%200;
        fog_color[4*i]=(uint8_t)fog_r[i];fog_color[4*i+1]=(uint8_t)fog_g[i];fog_color[4*i+2]=(uint8_t)(i%5);fog_color[4*i+3]=(uint8_t)(i%7);
    }
}
static int dispose_calls;
static void *dispose_fow;
static const MethodInfo *dispose_method;
static int32_t dispose_saw_r;
static size_t watched_cell;
static void fake_dispose(void *fow,const MethodInfo *m) {++dispose_calls;dispose_fow=fow;dispose_method=m;dispose_saw_r=fog_r[watched_cell];}
void *wl3_rva(DWORD rva) {return rva==DISPOSE_RVA?(void *)fake_dispose:NULL;}

static void setup(void) {
    size_t i;
    memset(pcs,0,sizeof(pcs));memset(npcs,0,sizeof(npcs));memset(zone_obj,0,sizeof(zone_obj));
    zone_count=1;zones_fail=0;astar_present=1;fow_present=1;fight(0,1);fight(1,1);relist();grid(0,0,5,5);
    for(i=0;i<2;++i){zone_rule[i]=WL3_LOS_OR;memset(&unit_zones[i],0,sizeof(unit_zones[i]));unit_zones[i].zone=&zone_obj[i];unit_zones[i].id=900u+(uint32_t)i;}
    rooms_active=1;local=232;logs=0;local_test=0;memset(&config,0,sizeof(config));stamp_switched_off=0;tick_step=1;ray_cost=0;ray_cost_of=NULL;scan_cost=0;slice_rule_now=WL3_LU_SLICE_DEAREST;
    now_us=1000;log_clock=&now_us;log_cost_us=0;wall_on=0;wall_x=5.25f;peek_column=node_hole_x=-1;
    hit_range_calls=node_calls=0;hit_range_value=0.0f;ray_count=peek_count=0;dispose_calls=0;dispose_fow=NULL;dispose_method=NULL;
    make_fog(&fow_obj);fill_fog();
    game.fow=fake_fow;game.zones=fake_zones;game.astar=fake_astar;game.is_pc=fake_is_pc;game.position=fake_position;
    game.eye_height=fake_eye_height;game.transform=fake_transform;game.node=fake_node_at;game.node_by_id=fake_node_by_id;
    game.square_visible=fake_square_visible;game.raycast=fake_raycast;game.hit_range=fake_hit_range;game.clock_us=fake_clock_us;
    wl3_room_reset(&rooms);scene_fow=&fow_obj;skip_logged=0;left_out_lines=0;late_us_owed=0;memset(&totals,0,sizeof(totals));
    offset_count=wl3_room_offsets(WL3_ROOM_RADIUS,offsets,WL3_COUNT(offsets));wl3_room_offset_index(offsets,offset_count,offset_index);
}
static void next_frame(void) {now_ms+=16;now_us+=16000;}
static void frame(void) {follower.tick(&fow_obj,now_ms,WL3_LU_FRAME_BUDGET_US);next_frame();}
static int finish_rooms(int frames) {int i;for(i=0;i<frames;++i){frame();if(!wl3_room_pending(&rooms))return i+1;}return 0;}
static const wl3_room *room_of_unit(const unit *u) {
    size_t i;
    for(i=0;i<WL3_ROOM_SLOTS;++i)if(rooms.room[i].mob==&u->mob)return &rooms.room[i];
    return NULL;
}
static const wl3_room_stats *stats_of(int z) {int k=wl3_room_zone_of(&rooms,&zone_obj[z]);return k>=0?&rooms.zone[k].stats:NULL;}
static int lit_at(const wl3_room *r,int x,int z) {
    size_t k;
    for(k=0;k<offset_count;++k)if(r->shown.cx+offsets[k].dx==x && r->shown.cz+offsets[k].dz==z)return wl3_room_bit(r->shown.lit,k);
    return -1;
}
static int same_ray(const ray_call *c,wl3_los_ray want) {
    return want.cast && !memcmp(&c->origin,&want.origin,sizeof(want.origin)) && !memcmp(&c->direction,&want.direction,sizeof(want.direction)) &&
        c->length==want.length;
}
static int ray_was_cast(wl3_los_ray want) {size_t i;for(i=0;i<ray_count && i<WL3_COUNT(rays);++i)if(same_ray(&rays[i],want))return 1;return 0;}
static wl3_los_v3 square_eye_at(int x,int z) {return v3((float)x*1.5f,FLOOR+WL3_ROOM_EYE_HEIGHT_M,(float)z*1.5f);}
static wl3_los_v3 pc_eye(const unit *u) {return get_v3(&u->eye,TRANSFORM_POSITION);}

static void a_square_is_lit_by_the_or_rule_from_the_games_legs(void) {
    const wl3_room *room;const wl3_room_stats *s;int x,z,frames,lit_ok=1,forward_ok=1,reverse_ok=1;size_t i,forward=0,reverse=0;
    setup();wall_on=1;peek_column=4;
    enlist(&pcs[0],KIND_PC,0,2,2);
    frames=finish_rooms(8);room=room_of_unit(&pcs[0]);s=stats_of(0);
    if(!room || !s || frames<=0){CHECK(room && s && frames>0);return;}
    for(x=0;x<=5;++x)for(z=0;z<=5;++z)lit_ok&=lit_at(room,x,z)==(x<=4);
    CHECK(lit_ok && s->squares==36 && s->lit==30 && s->finished[WL3_ROOM_START]==1 && !hit_range_calls);
    for(x=0;x<=5;++x)for(z=0;z<=5;++z) {
        forward_ok&=ray_was_cast(wl3_los_sight_ray(pc_eye(&pcs[0]),square_eye_at(x,z),0.0f));
        if(x>=4)reverse_ok&=ray_was_cast(wl3_los_sight_ray(square_eye_at(x,z),pc_eye(&pcs[0]),0.0f));
    }
    CHECK(forward_ok && reverse_ok && ray_count==48 && peek_count==24);
    for(i=0;i<peek_count && i<WL3_COUNT(peeks);++i) {
        const peek_call *p=&peeks[i];
        if(!p->parent) {
            ++forward;
            CHECK(p->viewer==node_at(2,2) && p->mob==&pcs[0].mob && node_x(p->target)>=4 && p->height==PC_EYE);
        } else {
            size_t j;int repeated=0;
            ++reverse;
            for(j=0;j<i;++j)repeated|=peeks[j].parent && peeks[j].viewer==p->viewer;
            CHECK(node_x(p->viewer)>=4 && !repeated && p->mob==&pcs[0].mob && p->target==node_at(2,2) && p->parent==&pcs[0].body);
            CHECK(p->height==WL3_ROOM_EYE_HEIGHT_M);
        }
    }
    CHECK(forward==12 && reverse==12 && node_calls==frames && s->party_us>0);
}
static void the_rule_decides_the_legs(void) {
    const wl3_room_stats *s;
    setup();wall_on=1;peek_column=4;zone_rule[0]=WL3_LOS_STRAIGHT;enlist(&pcs[0],KIND_PC,0,2,2);
    CHECK(finish_rooms(8)>0 && (s=stats_of(0))!=NULL && s->lit==24 && !peek_count && ray_count==36);
    setup();wall_on=1;peek_column=4;zone_rule[0]=WL3_LOS_AND;enlist(&pcs[0],KIND_PC,0,2,2);
    CHECK(finish_rooms(8)>0 && (s=stats_of(0))!=NULL && s->lit==24 && peek_count==12 && ray_count==36+24);
    setup();zone_rule[0]=WL3_LOS_OFF;enlist(&pcs[0],KIND_PC,0,2,2);frame();
    CHECK(!room_of_unit(&pcs[0]) && !ray_count && !stats_of(0));
    setup();wall_on=1;wall_x=6.05f;zone_rule[0]=WL3_LOS_AND;enlist(&pcs[0],KIND_PC,0,2,2);
    CHECK(finish_rooms(8)>0 && (s=stats_of(0))!=NULL && s->lit==24 && lit_at(room_of_unit(&pcs[0]),4,2)==0);
    setup();wall_on=1;wall_x=6.05f;enlist(&pcs[0],KIND_PC,0,2,2);
    CHECK(finish_rooms(8)>0 && (s=stats_of(0))!=NULL && s->lit==30 && lit_at(room_of_unit(&pcs[0]),4,2)==1);
}
static void each_room_is_lit_from_its_own_characters_eye(void) {
    const wl3_room *a,*b;
    setup();wall_on=1;
    enlist(&pcs[0],KIND_PC,0,2,2);enlist(&pcs[1],KIND_PC,0,4,2);
    CHECK(finish_rooms(16)>0);
    a=room_of_unit(&pcs[0]);b=room_of_unit(&pcs[1]);
    CHECK(a && b && lit_at(a,2,2)==1 && lit_at(a,4,2)==0 && lit_at(b,2,2)==0 && lit_at(b,4,2)==1);
    setup();
    enlist(&pcs[0],KIND_PC,0,2,2);set_v3(&pcs[0].eye,TRANSFORM_POSITION,v3(2.4f,FLOOR+PC_EYE,2.4f));
    frame();a=room_of_unit(&pcs[0]);
    CHECK(a && a->work.cx==2 && a->work.cz==2);
    set_v3(&pcs[0].eye,TRANSFORM_POSITION,v3(3.75f,FLOOR+PC_EYE,5.25f));frame();
    a=room_of_unit(&pcs[0]);
    CHECK(a && a->work.cx==2 && a->work.cz==4 && a->trigger==WL3_ROOM_MOVE);
}
/* Past WL3_LU_SETTLE_M from the square's centre, halfway to its edge. */
#define REST_M (WL3_LU_SETTLE_M+0.5f*(0.5f*WL3_LU_SQUARE_M-WL3_LU_SETTLE_M))
static void a_character_that_stops_inside_its_square_gets_its_room_again(void) {
    const wl3_room *a=NULL;const wl3_room_stats *s=NULL;
    setup();wall_on=1;enlist(&pcs[0],KIND_PC,0,2,2);
    CHECK(finish_rooms(8)>0 && (a=room_of_unit(&pcs[0]))!=NULL && (s=stats_of(0))!=NULL);
    if(!a || !s)return;
    set_v3(&pcs[0].eye,TRANSFORM_POSITION,v3(3.0f+REST_M,FLOOR+PC_EYE,3.0f));frame();
    CHECK(!a->pending && a->work.cx==2 && a->work.cz==2);
    frame();
    CHECK(a->pending && a->trigger==WL3_ROOM_MOVE && a->work.cx==2 && a->shown.valid);
    CHECK(finish_rooms(8)>0 && s->finished[WL3_ROOM_MOVE]==1);
    frame();frame();CHECK(!a->pending && s->finished[WL3_ROOM_MOVE]==1);
}
static void a_moving_character_is_peeked_at_its_eyes_node_and_one_without_a_square_not_at_all(void) {
    const wl3_room *room;size_t i;int at_eye=1;
    setup();wall_on=1;peek_column=4;
    enlist(&pcs[0],KIND_PC,0,2,2);set_ptr(&pcs[0].mob,MOB_CURRENT_SQUARE,node_at(0,0));set_byte(&pcs[0].mob,MOB_MOVING,1);
    CHECK(finish_rooms(8)>0);
    for(i=0;i<peek_count && i<WL3_COUNT(peeks);++i)if(peeks[i].parent)at_eye&=peeks[i].target==node_at(2,2);
    CHECK(at_eye && peek_count==24);
    setup();wall_on=1;peek_column=4;
    enlist(&pcs[0],KIND_PC,0,2,2);set_ptr(&pcs[0].mob,MOB_CURRENT_SQUARE,NULL);
    CHECK(finish_rooms(8)>0);
    room=room_of_unit(&pcs[0]);
    CHECK(room && lit_at(room,4,3)==0 && stats_of(0)->lit==24 && peek_count==12);
    setup();wall_on=1;peek_column=4;
    enlist(&pcs[0],KIND_PC,0,2,2);set_ptr(&pcs[0].mob,MOB_CURRENT_SQUARE,NULL);set_byte(&pcs[0].mob,MOB_MOVING,1);
    CHECK(finish_rooms(8)>0);
    room=room_of_unit(&pcs[0]);
    CHECK(room && lit_at(room,4,3)==0 && stats_of(0)->lit==24 && peek_count==12);
    setup();wall_on=1;peek_column=4;
    enlist(&pcs[0],KIND_PC,0,2,2);set_int(&pcs[0].mob,MOB_SQUARE_SHAPE,2);hit_range_value=0.5f;
    CHECK(finish_rooms(8)>0);
    CHECK(hit_range_calls>0 && ray_was_cast(wl3_los_sight_ray(square_eye_at(5,2),pc_eye(&pcs[0]),0.5f)));
    setup();astar_present=0;enlist(&pcs[0],KIND_PC,0,2,2);frame();
    CHECK(!ray_count && room_of_unit(&pcs[0]) && wl3_room_pending(&rooms) && !stats_of(0)->squares);
}
static int every_peek_ignores_a_parent(void) {
    size_t i;int all=1;
    for(i=0;i<peek_count && i<WL3_COUNT(peeks);++i)all&=peeks[i].parent!=NULL;
    return all;
}
static const wl3_room_stats *rooms_with_a_wall(int hole,int moving,float hit_range) {
    setup();wall_on=1;peek_column=4;node_hole_x=hole;
    enlist(&pcs[0],KIND_PC,0,2,2);set_byte(&pcs[0].mob,MOB_MOVING,(unsigned char)moving);
    if(hit_range>0.0f){set_int(&pcs[0].mob,MOB_SQUARE_SHAPE,2);hit_range_value=hit_range;}
    CHECK(finish_rooms(8)>0);
    return stats_of(0);
}
static void a_leg_without_a_ray_passes_and_one_without_a_node_fails(void) {
    const wl3_room_stats *s;
    s=rooms_with_a_wall(-1,0,100.0f);
    CHECK(s && s->lit==36 && ray_count==36 && peek_count==12);
    setup();wall_on=1;peek_column=4;
    enlist(&pcs[0],KIND_PC,0,2,2);
    set_v3(&pcs[0].eye,TRANSFORM_POSITION,square_eye_at(2,2));set_v3(&pcs[0].eye,TRANSFORM_LOCAL,v3(0,WL3_ROOM_EYE_HEIGHT_M,0));
    CHECK(finish_rooms(8)>0);
    s=stats_of(0);
    CHECK(s && s->lit==30 && ray_count==47);
    s=rooms_with_a_wall(2,0,0.0f);
    CHECK(s && s->lit==30 && peek_count==12 && every_peek_ignores_a_parent());
    s=rooms_with_a_wall(2,1,0.0f);
    CHECK(s && s->lit==24 && !peek_count);
    s=rooms_with_a_wall(4,0,0.0f);
    CHECK(s && s->lit==30 && peek_count==24);
}
static void party_characters_are_standing_pcs_in_a_live_fight_with_an_active_revealer(void) {
    setup();
    enlist(&pcs[0],KIND_PC,0,1,1);enlist(&pcs[1],KIND_PC,0,2,2);enlist(&pcs[2],KIND_PC,0,3,3);enlist(&pcs[3],KIND_PC,0,4,4);
    enlist(&pcs[4],KIND_PC,0,5,5);enlist(&pcs[5],KIND_PC,0,0,5);
    enlist(&npcs[0],KIND_NPC,0,4,1);enlist(&npcs[1],KIND_PC,1,1,4);
    set_byte(&pcs[1].revealer,REVEALER_ACTIVE,0);make_alive(&pcs[2].revealer,0);set_byte(&pcs[3].mob,MOB_STATE,WL3_LOS_DEAD);
    set_byte(&pcs[4].mob,MOB_STATE,WL3_LOS_UNCONSCIOUS);set_byte(&pcs[5].mob,MOB_STATE,WL3_LOS_INCAPACITATED);
    set_ptr(&npcs[1].mob,MOB_ZONE,&zone_obj[0]);zone_count=2;
    frame();
    CHECK(room_of_unit(&pcs[0]) && !room_of_unit(&pcs[1]) && !room_of_unit(&pcs[2]) && !room_of_unit(&pcs[3]));
    CHECK(!room_of_unit(&pcs[4]) && !room_of_unit(&pcs[5]) && !room_of_unit(&npcs[0]) && !room_of_unit(&npcs[1]));
    set_byte(&pcs[0].mob,MOB_IN_COMBAT,0);frame();CHECK(!room_of_unit(&pcs[0]));
    set_byte(&pcs[0].mob,MOB_IN_COMBAT,1);make_alive(&pcs[0].eye,0);frame();CHECK(!room_of_unit(&pcs[0]));
    make_alive(&pcs[0].eye,1);set_ptr(&zone_obj[0],WL3_LU_ZONE_CAR,&pcs[0].mob);set_int(&list_obj[0],0x18,0);frame();
    CHECK(room_of_unit(&pcs[0]));
    fight(0,0);frame();CHECK(!room_of_unit(&pcs[0]));
}
static void a_downed_characters_room_goes_and_comes_back(void) {
    int z;
    setup();wall_on=1;peek_column=4;enlist(&pcs[0],KIND_PC,0,2,2);enlist(&pcs[1],KIND_PC,0,4,2);
    CHECK(finish_rooms(16)>0 && wl3_lr_square_lit(v3_of(3.0f,3.0f))==1);
    set_byte(&pcs[0].mob,MOB_STATE,WL3_LOS_UNCONSCIOUS);++unit_zones[0].counter;frame();
    CHECK(!room_of_unit(&pcs[0]) && room_of_unit(&pcs[1]) && room_of_unit(&pcs[1])->trigger==WL3_ROOM_BLOCKERS);
    CHECK(room_of_unit(&pcs[1])->shown.valid && wl3_lr_square_lit(v3_of(0.0f,0.0f))==0);
    CHECK(finish_rooms(16)>0 && wl3_lr_square_lit(v3_of(3.0f,3.0f))==0 && wl3_lr_square_lit(v3_of(6.0f,3.0f))==1);
    set_byte(&pcs[0].mob,MOB_STATE,0);++unit_zones[0].counter;frame();
    CHECK(room_of_unit(&pcs[0]) && room_of_unit(&pcs[0])->trigger==WL3_ROOM_START && !room_of_unit(&pcs[0])->shown.valid);
    CHECK(finish_rooms(16)>0 && wl3_lr_square_lit(v3_of(3.0f,3.0f))==1);
    z=wl3_room_zone_of(&rooms,&zone_obj[0]);
    CHECK(z>=0 && rooms.zone[z].stats.finished[WL3_ROOM_START]==3 && rooms.zone[z].stats.finished[WL3_ROOM_BLOCKERS]==2);
}
static void with_no_budget_a_downed_dead_or_departed_characters_room_still_goes(void) {
    int scans;
    setup();enlist(&pcs[0],KIND_PC,0,2,2);enlist(&pcs[1],KIND_PC,0,4,2);enlist(&pcs[2],KIND_PC,0,0,4);
    CHECK(finish_rooms(48)>0 && room_of_unit(&pcs[0]) && room_of_unit(&pcs[1]) && room_of_unit(&pcs[2]));
    set_byte(&pcs[0].mob,MOB_STATE,WL3_LOS_UNCONSCIOUS);set_byte(&pcs[1].mob,MOB_IN_COMBAT,0);
    scans=node_calls;follower.tick(&fow_obj,now_ms,0);
    CHECK(!room_of_unit(&pcs[0]) && !room_of_unit(&pcs[1]) && room_of_unit(&pcs[2]) && node_calls==scans);
    follower.tick(&fow_obj,now_ms,0);CHECK(room_of_unit(&pcs[2]) && room_of_unit(&pcs[2])->shown.valid);
    set_byte(&pcs[2].mob,MOB_STATE,WL3_LOS_DEAD);follower.tick(&fow_obj,now_ms,0);
    CHECK(!room_of_unit(&pcs[2]) && node_calls==scans);
}
static void the_mob_list_is_read_only_when_it_is_whole(void) {
    setup();
    enlist(&pcs[0],KIND_PC,0,1,1);enlist(&pcs[1],KIND_PC,0,2,2);make_alive(&pcs[1].mob,0);
    frame();
    CHECK(room_of_unit(&pcs[0]) && !room_of_unit(&pcs[1]));
    set_int(&list_obj[0],0x18,3);frame();
    CHECK(!room_of_unit(&pcs[0]));
    set_ptr(&zone_obj[0],WL3_LU_ZONE_CAR,&pcs[0].mob);set_ptr(&list_obj[0],0x10,NULL);frame();
    CHECK(room_of_unit(&pcs[0]));
    set_ptr(&zone_obj[0],WL3_LU_ZONE_MOBS,NULL);frame();
    CHECK(room_of_unit(&pcs[0]));
}
static void a_crowd_past_the_tables_is_counted(void) {
    size_t i;int mark;char want[160];
    setup();mark=logs;
    for(i=0;i<WL3_COUNT(pcs);++i)enlist(&pcs[i],KIND_PC,0,(int)(i%6),(int)(i/6));
    frame();
    for(i=0;i<WL3_ROOM_SLOTS;++i)CHECK(rooms.room[i].mob!=NULL);
    snprintf(want,sizeof(want),"%u party characters over the rooms' capacity (%d characters, %d rooms, %d fights)",
        (unsigned)(WL3_COUNT(pcs)-WL3_ROOM_SLOTS),MAX_MEMBERS,WL3_ROOM_SLOTS,WL3_ROOM_ZONES);
    CHECK(logs==mark+1 && strstr(last_log(),want));
    for(i=0;i<2*MAX_LEFT_OUT_LINES;++i)frame();
    CHECK(logs==mark+MAX_LEFT_OUT_LINES);
}
#define QUARTER_US (WL3_LU_PIECE_FLOOR_US/4?WL3_LU_PIECE_FLOOR_US/4:1)
#define THIRD_US (WL3_LU_PIECE_FLOOR_US/3?WL3_LU_PIECE_FLOOR_US/3:1)
static uint64_t squares_in(uint64_t budget) {return budget<WL3_LU_PIECE_FLOOR_US?0:(budget-WL3_LU_PIECE_FLOOR_US)/ray_cost+1;}
static void a_square_and_the_scan_start_only_while_the_floor_fits(void) {
    const uint64_t budget=6*WL3_LU_PIECE_FLOOR_US+WL3_LU_PIECE_FLOOR_US/2;uint64_t done,start;const wl3_room_stats *s;int scans;
    setup();grid(0,0,GRID-1,GRID-1);ray_cost=QUARTER_US;tick_step=0;
    enlist(&pcs[0],KIND_PC,0,20,20);
    start=now_us;follower.tick(&fow_obj,now_ms,budget);s=stats_of(0);
    if(!s){CHECK(s);return;}
    done=squares_in(budget);
    CHECK(s->squares==done && now_us==start+done*ray_cost && wl3_room_pending(&rooms));
    follower.tick(&fow_obj,now_ms,WL3_LU_PIECE_FLOOR_US);done+=1;
    CHECK(s->squares==done);
    scans=node_calls;start=now_us;enlist(&pcs[1],KIND_PC,0,10,10);follower.tick(&fow_obj,now_ms,WL3_LU_PIECE_FLOOR_US-1);
    CHECK(s->squares==done && now_us==start && node_calls==scans && !room_of_unit(&pcs[1]));
    follower.tick(&fow_obj,now_ms,0);
    CHECK(s->squares==done && node_calls==scans);
}
static uint64_t listed_costs[8];
static size_t listed_next;
static uint64_t listed_cost(void) {return listed_next<WL3_COUNT(listed_costs)?listed_costs[listed_next++]:ray_cost;}
static const wl3_room_stats *dear_then_cheap_squares(wl3_lu_slice_rule rule,uint64_t budget) {
    size_t i;
    setup();grid(0,0,GRID-1,GRID-1);tick_step=0;ray_cost=THIRD_US;slice_rule_now=rule;
    enlist(&pcs[0],KIND_PC,0,20,20);
    listed_costs[0]=2*WL3_LU_PIECE_FLOOR_US;for(i=1;i<WL3_COUNT(listed_costs);++i)listed_costs[i]=THIRD_US;
    listed_next=0;ray_cost_of=listed_cost;
    follower.tick(&fow_obj,now_ms,budget);
    return stats_of(0);
}
static void a_cheap_square_after_a_dear_one_is_judged_by_the_dear_one_in_its_tick_only(void) {
    const uint64_t dear=2*WL3_LU_PIECE_FLOOR_US;const wl3_room_stats *s=dear_then_cheap_squares(WL3_LU_SLICE_DEAREST,2*dear+2*THIRD_US);
    if(!s){CHECK(s);return;}
    CHECK(s->squares==4 && s->max_square_us==dear);
    follower.tick(&fow_obj,now_ms,WL3_LU_PIECE_FLOOR_US);
    CHECK(s->squares==5);
}
static void the_scans_cost_is_not_a_squares_prediction(void) {
    const wl3_room_stats *s;
    setup();grid(0,0,GRID-1,GRID-1);tick_step=0;ray_cost=QUARTER_US;scan_cost=2*WL3_LU_PIECE_FLOOR_US;
    enlist(&pcs[0],KIND_PC,0,20,20);
    follower.tick(&fow_obj,now_ms,scan_cost+3*WL3_LU_PIECE_FLOOR_US);s=stats_of(0);
    if(!s){CHECK(s);return;}
    CHECK(s->squares==squares_in(3*WL3_LU_PIECE_FLOOR_US) && s->max_scan_us==scan_cost && s->max_square_us==ray_cost);
}
static void the_rule_before_scans_on_any_budget_and_judges_by_the_last_square(void) {
    const uint64_t dear=2*WL3_LU_PIECE_FLOOR_US;const wl3_room_stats *s;int scans;
    s=dear_then_cheap_squares(WL3_LU_SLICE_LAST,2*dear+2*THIRD_US);
    if(!s){CHECK(s);return;}
    CHECK(s->squares==1+(2*dear+2*THIRD_US-dear)/THIRD_US);
    scans=node_calls;enlist(&pcs[1],KIND_PC,0,10,10);follower.tick(&fow_obj,now_ms,1);
    CHECK(node_calls>scans && room_of_unit(&pcs[1]));
    slice_rule_now=WL3_LU_SLICE_DEAREST;
}
static void a_rooms_time_counts_from_the_first_frame_that_could_not_scan(void) {
    const wl3_room_stats *s;const wl3_room *r;uint64_t first,wall;char want[64];int mark;
    setup();enlist(&pcs[0],KIND_PC,0,2,2);
    if(!finish_rooms(16) || !(s=stats_of(0))){CHECK(!"the first room");return;}
    ++unit_zones[0].counter;
    first=now_us+tick_step;follower.tick(&fow_obj,now_ms,WL3_LU_PIECE_FLOOR_US-1);next_frame();
    follower.tick(&fow_obj,now_ms,0);next_frame();
    CHECK(rooms.owed && rooms.owed_since_us==first && s->unscanned==2 && !room_of_unit(&pcs[0])->pending);
    if(!finish_rooms(16) || !(r=room_of_unit(&pcs[0]))){CHECK(!"the restart");return;}
    wall=r->finished_us-first;
    CHECK(!rooms.owed && s->finished[WL3_ROOM_BLOCKERS]==1 && s->max_us[WL3_ROOM_BLOCKERS]==wall && wall>2*16000);
    CHECK(s->sum_us[WL3_ROOM_BLOCKERS]==wall);
    {wl3_room_stats st;memset(&st,0,sizeof(st));st.finished[WL3_ROOM_MOVE]=4;st.sum_us[WL3_ROOM_MOVE]=100;
     CHECK(mean_us(&st,WL3_ROOM_MOVE)==25 && !mean_us(&st,WL3_ROOM_START));}
    mark=logs;fight(0,0);frame();
    snprintf(want,sizeof(want),"mean_blockers_us=%llu ",(unsigned long long)wall);
    CHECK(logged_since(mark,"two_way_los_rooms fight zone=900 ended:") && strstr(last_log(),want));
    snprintf(want,sizeof(want),"max_blockers_ms=%llu ",(unsigned long long)(wall/1000));CHECK(strstr(last_log(),want)!=NULL);
    CHECK(strstr(last_log(),"unscanned=2 ") && strstr(last_log(),"slice=dearest "));
}
static void a_finished_room_rechecks_after_the_interval_dated_from_an_owed_scan(void) {
    const uint64_t interval=(uint64_t)WL3_LU_RECHECK_MS*1000u;const wl3_room_stats *s;const wl3_room *r;uint64_t done,owed_at;
    int mark;
    setup();tick_step=0;enlist(&pcs[0],KIND_PC,0,2,2);
    if(!finish_rooms(16) || !(s=stats_of(0)) || !(r=room_of_unit(&pcs[0]))){CHECK(!"the first room");return;}
    done=r->finished_us;
    now_us=done+interval-1;follower.tick(&fow_obj,now_ms,WL3_LU_FRAME_BUDGET_US);
    CHECK(!r->pending && !s->finished[WL3_ROOM_RECHECK] && r->finished_us==done);
    owed_at=now_us=done+interval;follower.tick(&fow_obj,now_ms,WL3_LU_PIECE_FLOOR_US-1);
    CHECK(rooms.owed && !r->pending);
    now_us+=16000;follower.tick(&fow_obj,now_ms,WL3_LU_FRAME_BUDGET_US);
    CHECK(s->finished[WL3_ROOM_RECHECK]==1 && r->finished_us==owed_at+16000 && s->sum_us[WL3_ROOM_RECHECK]==16000);
    mark=logs;fight(0,0);frame();
    CHECK(logged_since(mark,"two_way_los_rooms fight zone=900 ended:") && strstr(last_log(),"finished_recheck=1 ") &&
          strstr(last_log(),"mean_recheck_us=16000 "));
}
static void another_fights_log_line_is_not_in_the_scans_time(void) {
    const wl3_room_stats *s;
    setup();zone_count=2;tick_step=0;
    enlist(&pcs[0],KIND_PC,0,10,10);enlist(&pcs[1],KIND_PC,1,30,30);
    frame();
    if(!(s=stats_of(0)) || !stats_of(1)){CHECK(!"two fights");return;}
    log_cost_us=10*WL3_LU_FRAME_BUDGET_US;fight(1,0);frame();
    CHECK(!stats_of(1) && s->max_scan_us<log_cost_us);
}
static void neither_rule_scans_with_no_budget(void) {
    static const wl3_lu_slice_rule both[2]={WL3_LU_SLICE_DEAREST,WL3_LU_SLICE_LAST};size_t k;
    for(k=0;k<2;++k) {
        int scans;
        setup();tick_step=0;slice_rule_now=both[k];enlist(&pcs[0],KIND_PC,0,2,2);
        scans=node_calls;follower.tick(&fow_obj,now_ms,0);
        CHECK(node_calls==scans && !room_of_unit(&pcs[0]) && rooms.owed);
    }
}
static void a_fights_line_names_its_rule_or_mixed(void) {
    int mark;
    setup();slice_rule_now=WL3_LU_SLICE_LAST;enlist(&pcs[0],KIND_PC,0,2,2);(void)finish_rooms(16);
    mark=logs;fight(0,0);frame();
    CHECK(logged_since(mark,"two_way_los_rooms fight zone=900 ended:") && strstr(last_log(),"slice=last "));
    setup();enlist(&pcs[0],KIND_PC,0,2,2);frame();slice_rule_now=WL3_LU_SLICE_LAST;frame();
    mark=logs;fight(0,0);frame();
    CHECK(logged_since(mark,"two_way_los_rooms fight zone=900 ended:") && strstr(last_log(),"slice=mixed "));
}
static struct { uint32_t rng; int records, last_was_record; uint64_t dearest; } sm;
static uint32_t sm_random(void) {sm.rng^=sm.rng<<13;sm.rng^=sm.rng>>17;sm.rng^=sm.rng<<5;return sm.rng;}
static uint64_t sm_square_cost(void) {
    uint64_t bound=sm.dearest>WL3_LU_PIECE_FLOOR_US?sm.dearest:WL3_LU_PIECE_FLOOR_US,cost;
    sm.last_was_record=sm.records && sm_random()%8==0;
    cost=sm.last_was_record?bound+1+sm_random()%WL3_LU_FRAME_BUDGET_US:1+sm_random()%bound;
    if(cost>sm.dearest)sm.dearest=cost;
    return cost;
}
static uint64_t squares_tested(void) {const wl3_room_stats *s=stats_of(0);return s?s->squares:0;}
static int model_ticks(int records,int ticks) {
    int t,crossed=0;
    setup();grid(0,0,GRID-1,GRID-1);tick_step=0;
    enlist(&pcs[0],KIND_PC,0,10,10);enlist(&pcs[1],KIND_PC,0,30,30);
    memset(&sm,0,sizeof(sm));sm.rng=0x9E3779B9u;sm.records=records;ray_cost_of=sm_square_cost;
    for(t=0;t<ticks;++t) {
        uint64_t budget=sm_random()%(WL3_LU_FRAME_BUDGET_US+1),start=now_us,spent,squares=squares_tested();size_t cast=ray_count;
        if(!wl3_room_pending(&rooms))++unit_zones[0].counter;
        sm.dearest=0;sm.last_was_record=0;
        follower.tick(&fow_obj,now_ms,budget);now_ms+=16;
        spent=now_us-start;
        CHECK(ray_count-cast==squares_tested()-squares);
        CHECK(records || spent+WL3_LU_PIECE_FLOOR_US>budget || !wl3_room_pending(&rooms));
        if(spent>budget){++crossed;CHECK(sm.last_was_record);}
    }
    ray_cost_of=NULL;
    return crossed;
}
static void a_tick_passes_its_budget_only_on_a_square_dearer_than_the_floor_and_every_earlier_one(void) {
    CHECK(model_ticks(0,400)==0);
    CHECK(model_ticks(1,400)>0);
}
static void fights_take_turns_and_a_fight_that_ends_tests_no_square(void) {
    const wl3_room *a,*b;size_t cast;int mark;
    setup();grid(0,0,GRID-1,GRID-1);ray_cost=40;zone_count=2;
    enlist(&pcs[0],KIND_PC,0,10,10);enlist(&pcs[1],KIND_PC,1,30,30);
    frame();a=room_of_unit(&pcs[0]);b=room_of_unit(&pcs[1]);
    if(!a || !b){CHECK(a && b);return;}
    CHECK(a->next>0 && b->next>0 && (a->next>b->next?a->next-b->next:b->next-a->next)<=1);
    CHECK(stats_of(0)->squares>0 && stats_of(1)->squares>0);
    cast=ray_count;mark=logs;fight(1,0);frame();
    CHECK(!room_of_unit(&pcs[1]) && !stats_of(1) && logged_since(mark,"two_way_los_rooms fight zone=901 ended:"));
    CHECK(ray_count>cast && room_of_unit(&pcs[0]));
    cast=ray_count;mark=logs;zones_fail=1;frame();CHECK(ray_count==cast && logs==mark && room_of_unit(&pcs[0]));
}
static void a_new_fog_system_starts_the_rooms_empty(void) {
    int mark;uint64_t before;
    setup();enlist(&pcs[0],KIND_PC,0,2,2);CHECK(finish_rooms(8)>0);
    dispose_gate(&fow_obj,NULL);CHECK(totals.stamps==1 && totals.lit_squares>0);
    follower.tick(&fow_obj,now_ms,0);next_frame();CHECK(rooms.owed);
    before=now_us;mark=logs;follower.tick(&other_fow,now_ms,WL3_LU_FRAME_BUDGET_US);
    CHECK(logged_since(mark,"two_way_los_rooms fight zone=900 ended at a scene change:") && scene_fow==&other_fow);
    CHECK(room_of_unit(&pcs[0]) && room_of_unit(&pcs[0])->pending && !room_of_unit(&pcs[0])->shown.valid);
    CHECK(room_of_unit(&pcs[0])->start_us>=before && !rooms.owed);
    CHECK(!totals.stamps && !totals.lit_squares);
    mark=logs;rooms_active=0;follower.tick(&fow_obj,now_ms,WL3_LU_FRAME_BUDGET_US);
    CHECK(scene_fow==&other_fow && logs==mark);
}
static void test_shell(void) {
    a_square_is_lit_by_the_or_rule_from_the_games_legs();the_rule_decides_the_legs();
    a_moving_character_is_peeked_at_its_eyes_node_and_one_without_a_square_not_at_all();
    a_leg_without_a_ray_passes_and_one_without_a_node_fails();each_room_is_lit_from_its_own_characters_eye();
    party_characters_are_standing_pcs_in_a_live_fight_with_an_active_revealer();a_downed_characters_room_goes_and_comes_back();
    a_character_that_stops_inside_its_square_gets_its_room_again();
    with_no_budget_a_downed_dead_or_departed_characters_room_still_goes();
    the_mob_list_is_read_only_when_it_is_whole();a_crowd_past_the_tables_is_counted();
    a_square_and_the_scan_start_only_while_the_floor_fits();
    a_cheap_square_after_a_dear_one_is_judged_by_the_dear_one_in_its_tick_only();the_scans_cost_is_not_a_squares_prediction();
    the_rule_before_scans_on_any_budget_and_judges_by_the_last_square();
    a_rooms_time_counts_from_the_first_frame_that_could_not_scan();neither_rule_scans_with_no_budget();
    a_finished_room_rechecks_after_the_interval_dated_from_an_owed_scan();
    another_fights_log_line_is_not_in_the_scans_time();
    a_fights_line_names_its_rule_or_mixed();
    a_tick_passes_its_budget_only_on_a_square_dearer_than_the_floor_and_every_earlier_one();
    fights_take_turns_and_a_fight_that_ends_tests_no_square();
    a_new_fog_system_starts_the_rooms_empty();
    printf("PASS two_way_los_rooms shell: a square is lit when the fight's rule passes, each leg as IsTargetVisible makes "
           "it for a mob target (the straight ray, then the peek from the viewer's eye node, the imagined unit at %.2f m "
           "and the character at its own eye height, the character's currentSquare or its eye's node while it moves, none "
           "without a square, its transform ignored, its hit range trimmed); straight peeks neither way, and needs both "
           "legs (a square whose reverse ray alone is blocked stays dark under and, lit under or), off has no room; a leg with no ray to cast passes and a peek with no node fails; each room is lit from "
           "its own character's eye, centred on the square nearest it, and computed again once it stops inside its square; "
           "only standing Pcs in a live fight with an active "
           "revealer get rooms (dead, unconscious and incapacitated ones none), read from a whole mob list and the car; a "
           "downed character's room goes, the fight's other rooms restart on its counter and keep their squares meanwhile, "
           "and the room comes back when it gets up; characters past the tables logged at most %d times; the slice starts "
           "a square only while the dearest square of that tick, and at least %u us, fits the budget it is given, the "
           "maximum starting again each tick, and passes the budget only on a square dearer than every earlier one and "
           "the floor (400 model ticks without such a square end within the floor of their budget, or out of work, and "
           "none past it); with less than the floor left the characters aren't scanned "
           "but a room whose character went down, died or left its fight still goes; the rooms and party waits the next "
           "scan starts, a recheck included, are timed from the first frame without one; a finished room rechecks once "
           "%u us have passed and not a microsecond sooner; "
           "fights take turns, an ended fight is logged and tests no square, an unreadable fight list changes nothing; a "
           "new FOWSystem starts the rooms and the stamp totals empty\n",(double)WL3_ROOM_EYE_HEIGHT_M,MAX_LEFT_OUT_LINES,
           WL3_LU_PIECE_FLOOR_US,(unsigned)(WL3_LU_RECHECK_MS*1000u));
}

/* ---- the Dispose gate ----------------------------------------------------------------------------------------- */
typedef struct { int32_t r[FOG_CELLS],g[FOG_CELLS],g_copy[FOG_CELLS]; uint8_t color[4*FOG_CELLS]; } fog_copy;
static void save_fog(fog_copy *c) {
    memcpy(c->r,fog_r,sizeof(fog_r));memcpy(c->g,fog_g,sizeof(fog_g));memcpy(c->g_copy,fog_g_copy,sizeof(fog_g_copy));
    memcpy(c->color,fog_color,sizeof(fog_color));
}
static int fog_is(const fog_copy *c) {
    return !memcmp(c->r,fog_r,sizeof(fog_r)) && !memcmp(c->g,fog_g,sizeof(fog_g)) && !memcmp(c->g_copy,fog_g_copy,sizeof(fog_g_copy)) &&
        !memcmp(c->color,fog_color,sizeof(fog_color));
}
#define GATE_METHOD ((const MethodInfo *)(uintptr_t)0x99)
/* The lit room's squares (0..4 x 0..5) whose centre cell (2x, 2z) the fog leaves dark. */
static size_t grey_expected(void) {
    int x,z;size_t n=0;
    for(x=0;x<=4;++x)for(z=0;z<=5;++z)n+=fog_r[(size_t)(2*z)*FOG_SIZE+(size_t)(2*x)]==0;
    return n;
}
#define MARK_US 100u
#define STAMP_US 1000u
/* Advances with the stamp's work: a read after the mark sees its mask at the watched cell, one after the stamp sees
 * that cell lit, so the time the stamp owes covers both only if it is read after both. */
static uint64_t work_clock_us(void) {
    return ++now_us+(scratch.mask[watched_cell]?MARK_US:0)+(fog_r[watched_cell]?STAMP_US:0);
}
static void lit_room(void) {
    setup();wall_on=1;peek_column=4;enlist(&pcs[0],KIND_PC,0,2,2);(void)finish_rooms(8);
    watched_cell=(size_t)(2*2)*FOG_SIZE+2*2;
}
static void the_gate_stamps_the_fogs_channels_then_disposes(void) {
    static fog_copy before,want;static uint8_t mask[FOG_CELLS];static uint16_t a[FOG_CELLS],b[FOG_CELLS];
    wl3_room_fog f;wl3_lu_grid g;wl3_room_marked m;wl3_room_scratch s;size_t written;
    lit_room();save_fog(&before);
    f.r=want.r;f.g=want.g;f.g_copy=want.g_copy;f.color=want.color;f.red=fog_red;f.white=fog_white;f.cached=fog_cached;
    f.size=FOG_SIZE;f.last_row_start=FOG_CELLS-FOG_SIZE-1;want=before;
    g.origin_x=g.origin_z=0.0f;g.factor=1.0f/FOG_CELL_M;g.size=FOG_SIZE;g.max=FOG_SIZE-1;g.cells=FOG_CELLS;
    m=wl3_room_mark(&rooms,offsets,offset_count,&g,want.r,mask);s.a=a;s.b=b;written=wl3_room_stamp(&f,mask,m.box,s);
    CHECK(m.squares==30 && m.grey==grey_expected() && m.grey<30 && written>0 && !fog_r[watched_cell]);
    memset(scratch.mask,0,scratch.cells);game.clock_us=work_clock_us;dispose_gate(&fow_obj,GATE_METHOD);game.clock_us=fake_clock_us;
    CHECK(fog_is(&want) && dispose_calls==1 && dispose_fow==&fow_obj && dispose_method==GATE_METHOD && dispose_saw_r>0);
    CHECK(late_us_owed==1+MARK_US+STAMP_US && follower.take_late_us()==1+MARK_US+STAMP_US && follower.take_late_us()==0);
    CHECK(totals.stamps==1 && totals.lit_squares==30 && totals.grey_squares==m.grey && stats_of(0)->stamps==1);
    CHECK(stats_of(0)->grey_last==m.grey && stats_of(0)->grey_max==m.grey && stats_of(0)->stamp_us_max==totals.last_us);
    fog_r[watched_cell]=0;fill_fog();dispose_gate(&fow_obj,GATE_METHOD);
    CHECK(fog_is(&want) && dispose_calls==2 && stats_of(0)->stamps==2);
    {
        int x,z;
        for(x=0;x<=4;++x)for(z=0;z<=5;++z)fog_r[(size_t)(2*z)*FOG_SIZE+(size_t)(2*x)]=255;
    }
    dispose_gate(&fow_obj,GATE_METHOD);
    CHECK(stats_of(0)->stamps==3 && !stats_of(0)->grey_last && stats_of(0)->grey_max==m.grey && !totals.grey_squares);
}
typedef enum {
    GUARD_INACTIVE, GUARD_NOT_INSTANCE, GUARD_OTHER_SCENE, GUARD_NOTHING_SHOWN, GUARD_DISPOSED, GUARD_MASKS_GONE, GUARD_SIZE,
    GUARD_BUFFER_SIZE, GUARD_SIZE_LESS_ONE, GUARD_LAST_ROW, GUARD_TOO_BIG, GUARD_ARRAY_NULL, GUARD_ARRAY_LENGTH, GUARD_SCRATCH,
    GUARDS
} guard;
static int guard_counts_a_skip(guard k) {return k>=GUARD_DISPOSED;}
static void break_guard(guard k,int array) {
    static const unsigned arrays[]={FOW_R,FOW_G,FOW_G_COPY,FOW_CACHED,FOW_COLOR,FOW_RED,FOW_WHITE};
    switch(k) {
    case GUARD_INACTIVE:rooms_active=0;break;
    case GUARD_NOT_INSTANCE:fow_present=0;break;
    case GUARD_OTHER_SCENE:scene_fow=&other_fow;break;
    case GUARD_NOTHING_SHOWN:{size_t i;for(i=0;i<WL3_ROOM_SLOTS;++i)rooms.room[i].shown.valid=0;}break;
    case GUARD_DISPOSED:set_byte(&fow_obj,FOW_DISPOSED,1);break;
    case GUARD_MASKS_GONE:set_byte(&fow_obj,FOW_NEEDS_DISPOSE,0);break;
    case GUARD_SIZE:set_int(&fow_obj,FOW_TEXTURE_SIZE,0);break;
    case GUARD_BUFFER_SIZE:set_int(&fow_obj,FOW_BUFFER_SIZE,FOG_CELLS-1);break;
    case GUARD_SIZE_LESS_ONE:set_int(&fow_obj,FOW_SIZE_MINUS_ONE,FOG_SIZE);break;
    case GUARD_LAST_ROW:set_int(&fow_obj,FOW_LAST_ROW,FOG_CELLS-FOG_SIZE);break;
    case GUARD_TOO_BIG:
        set_int(&fow_obj,FOW_TEXTURE_SIZE,MAX_TEXTURE_SIZE+1);set_int(&fow_obj,FOW_SIZE_MINUS_ONE,MAX_TEXTURE_SIZE);
        set_int(&fow_obj,FOW_BUFFER_SIZE,(MAX_TEXTURE_SIZE+1)*(MAX_TEXTURE_SIZE+1));
        set_int(&fow_obj,FOW_LAST_ROW,(MAX_TEXTURE_SIZE+1)*(MAX_TEXTURE_SIZE+1)-(MAX_TEXTURE_SIZE+1)-1);
        break;
    case GUARD_ARRAY_NULL:set_ptr(&fow_obj,arrays[array],NULL);break;
    case GUARD_ARRAY_LENGTH:set_int(&fow_obj,arrays[array]+8,FOG_CELLS-1);break;
    case GUARD_SCRATCH:scratch.cells=FOG_CELLS-1;break;
    case GUARDS:default:break;
    }
}
static void each_guard_leaves_the_fog_alone_and_still_disposes(void) {
    static fog_copy before;guard k;int array,untouched=1,once=1,counted=1,lines_ok=1;
    for(k=GUARD_INACTIVE;k<GUARDS;k=(guard)(k+1))for(array=0;array<(k>=GUARD_ARRAY_NULL && k<=GUARD_ARRAY_LENGTH?7:1);++array) {
        int mark;size_t skipped;
        lit_room();save_fog(&before);break_guard(k,array);mark=logs;skipped=totals.skipped;
        dispose_gate(&fow_obj,GATE_METHOD);
        untouched&=fog_is(&before) && !late_us_owed && !totals.stamps;
        once&=dispose_calls==1 && dispose_fow==&fow_obj && dispose_method==GATE_METHOD;
        counted&=(totals.skipped==skipped+1)==guard_counts_a_skip(k);
        lines_ok&=guard_counts_a_skip(k)?logs==mark+1 && strstr(last_log(),"a fog update's stamp skipped (")!=NULL:logs==mark;
        if(guard_counts_a_skip(k)){mark=logs;dispose_gate(&fow_obj,GATE_METHOD);lines_ok&=logs==mark && totals.skipped==skipped+2;}
        if(k==GUARD_SCRATCH)lines_ok&=stats_of(0)->skipped==2;
        scratch.cells=FOG_CELLS;
    }
    CHECK(untouched && once && counted && lines_ok);
}
static void a_fog_too_large_for_the_buffers_gets_no_rooms(void) {
    static fog_copy before;int mark,scans;char want[200];
    lit_room();save_fog(&before);mark=logs;
    set_int(&fow_obj,FOW_TEXTURE_SIZE,MAX_TEXTURE_SIZE+1);set_int(&fow_obj,FOW_BUFFER_SIZE,(MAX_TEXTURE_SIZE+1)*(MAX_TEXTURE_SIZE+1));
    frame();
    snprintf(want,sizeof(want),"two_way_los_rooms: no stamp buffers for a %d x %d fog (%llu KiB, at most %d x %d); this "
        "scene gets no rooms until a fog that fits",MAX_TEXTURE_SIZE+1,MAX_TEXTURE_SIZE+1,
        (unsigned long long)((size_t)(MAX_TEXTURE_SIZE+1)*(size_t)(MAX_TEXTURE_SIZE+1)*5/1024),MAX_TEXTURE_SIZE,MAX_TEXTURE_SIZE);
    CHECK(logged_since(mark,want) && logged_since(mark,"two_way_los_rooms fight zone=900 ended without stamp buffers:"));
    CHECK(logs==mark+2 && scratch.failed_size==MAX_TEXTURE_SIZE+1 && scratch.cells==0 && !scratch.a && !scratch.mask);
    CHECK(!room_of_unit(&pcs[0]) && wl3_lr_square_lit(v3_of(3.0f,3.0f))==0);
    scans=node_calls;frame();CHECK(logs==mark+2 && !room_of_unit(&pcs[0]) && node_calls==scans);
    dispose_gate(&fow_obj,GATE_METHOD);CHECK(fog_is(&before) && dispose_calls==1 && !totals.skipped && !totals.stamps);
    make_fog(&fow_obj);frame();CHECK(scratch.cells==FOG_CELLS && scratch.a && scratch.b && scratch.mask && room_of_unit(&pcs[0]));
    CHECK(finish_rooms(8)>0);dispose_gate(&fow_obj,GATE_METHOD);CHECK(!fog_is(&before) && totals.stamps==1);
}
static void the_fight_line_gives_each_count(void) {
    int mark;char want[300];size_t grey;wl3_room_stats st;
    lit_room();grey=grey_expected();dispose_gate(&fow_obj,GATE_METHOD);set_byte(&fow_obj,FOW_NEEDS_DISPOSE,0);dispose_gate(&fow_obj,GATE_METHOD);
    set_byte(&fow_obj,FOW_NEEDS_DISPOSE,1);
    stand(&pcs[0],2,3);frame();stand(&pcs[0],3,3);frame();(void)finish_rooms(8);
    if(!stats_of(0)){CHECK(!"the fight");return;}
    st=*stats_of(0);
    CHECK(st.max_us[WL3_ROOM_START] && st.max_us[WL3_ROOM_MOVE] && st.party_us && st.finished[WL3_ROOM_START]==1 &&
          st.finished[WL3_ROOM_MOVE]==1);
    mark=logs;fight(0,0);frame();
    CHECK(logged_since(mark,"two_way_los_rooms fight zone=900 ended: finished_start=1 finished_move=1 finished_blockers=0 "
                            "finished_recheck=0 restarts=1 max_start_ms="));
    snprintf(want,sizeof(want),"stamps=1 stamp_mean_us=%llu stamp_max_us=%llu skipped=1 slice=dearest local=232",
        (unsigned long long)totals.last_us,(unsigned long long)totals.last_us);
    CHECK(strstr(last_log(),want)!=NULL);
    snprintf(want,sizeof(want)," grey_max=%zu grey_last=%zu ",grey,grey);CHECK(strstr(last_log(),want)!=NULL);
    snprintf(want,sizeof(want)," max_start_ms=%llu max_move_ms=%llu max_blockers_ms=0 party_ms=%llu mean_start_us=%llu "
        "mean_move_us=%llu mean_blockers_us=0 mean_recheck_us=0 ",(unsigned long long)(st.max_us[WL3_ROOM_START]/1000),
        (unsigned long long)(st.max_us[WL3_ROOM_MOVE]/1000),(unsigned long long)(st.party_us/1000),
        (unsigned long long)st.sum_us[WL3_ROOM_START],(unsigned long long)st.sum_us[WL3_ROOM_MOVE]);
    CHECK(strstr(last_log(),want)!=NULL && strstr(last_log()," squares="));
    CHECK(strstr(last_log()," max_square_us=") && strstr(last_log()," max_scan_us=") && strstr(last_log()," unscanned=0 "));
}
static uint64_t backward_clock_us(void) {return now_us-=7;}
static void a_stamp_timed_on_a_clock_that_stepped_back_counts_as_zero(void) {
    const wl3_room_stats *s;
    lit_room();
    if(!(s=stats_of(0))){CHECK(!"a lit room");return;}
    (void)take_late_us();
    game.clock_us=backward_clock_us;dispose_gate(&fow_obj,GATE_METHOD);game.clock_us=fake_clock_us;
    CHECK(s->stamps==1 && !s->stamp_us_max && !s->stamp_us_sum && !totals.last_us && !take_late_us());
}
static void the_diagnostics_read_the_rooms(void) {
    wl3_lr_summary s;size_t grey;
    lit_room();grey=grey_expected();dispose_gate(&fow_obj,GATE_METHOD);
    CHECK(wl3_lr_square_lit(v3_of(3.0f,3.0f))==1 && wl3_lr_square_lit(v3_of(7.5f,3.0f))==0 && wl3_lr_square_lit(v3_of(6.4f,2.6f))==1);
    CHECK(wl3_lr_summary_read(&s) && s.rooms==1 && !s.pending && s.lit_squares==30 && s.grey_squares==grey && s.stamps==1);
    CHECK(!s.skipped && s.last_stamp_us==totals.last_us);
    stand(&pcs[0],3,3);frame();CHECK(wl3_lr_summary_read(&s) && s.pending==1);
    rooms_active=0;CHECK(wl3_lr_square_lit(v3_of(3.0f,3.0f))==-1 && !wl3_lr_summary_read(&s) && !s.rooms && !wl3_lr_active());
    CHECK(follower.tick==tick && follower.take_late_us==take_late_us);
}
static void the_local_test_switch_stops_the_stamp_and_starts_it_again(void) {
    static fog_copy before;int mark;
    lit_room();save_fog(&before);
    CHECK(wl3_lr_test_stamp(0)==-1 && wl3_lr_test_stamp(-1)==-1);
    config.debug_hooks=1;CHECK(wl3_lr_test_stamp(0)==-1);
    config.debug_hooks=0;local_test=1;CHECK(wl3_lr_test_stamp(0)==-1);
    dispose_gate(&fow_obj,GATE_METHOD);CHECK(!fog_is(&before) && totals.stamps==1 && dispose_calls==1);
    lit_room();save_fog(&before);local_test=1;config.debug_hooks=1;mark=logs;
    CHECK(wl3_lr_test_stamp(-1)==1 && logs==mark && wl3_lr_test_stamp(0)==0 && wl3_lr_test_stamp(0)==0 && logs==mark+1);
    CHECK(strstr(last_log(),"two_way_los_rooms LOCAL TEST stamp off from the next fog update")!=NULL);
    dispose_gate(&fow_obj,GATE_METHOD);
    CHECK(fog_is(&before) && !totals.stamps && !totals.skipped && dispose_calls==1 && dispose_fow==&fow_obj);
    CHECK(wl3_lr_square_lit(v3_of(3.0f,3.0f))==1 && wl3_lr_test_stamp(-1)==0);
    CHECK(wl3_lr_test_stamp(1)==1 && strstr(last_log(),"stamp on from the next fog update")!=NULL);
    dispose_gate(&fow_obj,GATE_METHOD);CHECK(!fog_is(&before) && totals.stamps==1 && dispose_calls==2);
    rooms_active=0;CHECK(wl3_lr_test_stamp(0)==-1);
}
static void test_gate(void) {
    the_gate_stamps_the_fogs_channels_then_disposes();each_guard_leaves_the_fog_alone_and_still_disposes();
    a_fog_too_large_for_the_buffers_gets_no_rooms();the_fight_line_gives_each_count();the_diagnostics_read_the_rooms();
    a_stamp_timed_on_a_clock_that_stepped_back_counts_as_zero();the_local_test_switch_stops_the_stamp_and_starts_it_again();
    printf("PASS two_way_los_rooms gate: with a room shown, ProcessCompletedJobs' Dispose call marks the shown rooms' lit "
           "cells and stamps _channelR, _channelG, _channelGCopy and the colour buffer from this update's masks before "
           "Dispose runs, once, with the caller's arguments; its time, the mark's and the stamp's, is owed to the drawn "
           "units' tick once; inactive, "
           "another FOWSystem, another scene or nothing shown writes nothing and isn't counted; the buffers disposed, this "
           "update's masks gone, any size, length or array out of step, or no stamp buffers for the fog's size writes "
           "nothing, is counted and logged once per scene; a fog past %d x %d gets no buffers (one line) and no rooms, its "
           "fights ended and its characters not scanned, until a fog that fits; the fight line gives each count, its times "
           "converted to the units it names; a stamp timed on a clock that stepped back counts as zero; "
           "los_matrix's square and summary readers "
           "follow the shown rooms and the last stamp; in local tests only, the stamp switch stops the stamp from the "
           "next fog update (the fog untouched, Dispose still called, nothing counted, the rooms still lit in their "
           "table) and starts it again, each change logged once\n",MAX_TEXTURE_SIZE,MAX_TEXTURE_SIZE);
}

/* ---- informative: the stamp's cost on this PC -------------------------------------------------------------- */
static uint64_t qpc(void) {LARGE_INTEGER t;QueryPerformanceCounter(&t);return (uint64_t)t.QuadPart;}
static void benchmark(void) {
    enum { SIZE=256, CELLS=SIZE*SIZE, RUNS=50 };
    static int32_t r[CELLS],g[CELLS],g_copy[CELLS];static uint16_t a[CELLS],b[CELLS];
    static uint8_t color[4*CELLS],red[CELLS],white[CELLS],cached[CELLS],mask[CELLS];
    static wl3_rooms s;static wl3_room_offset o[WL3_ROOM_MAX_OFFSETS];static const int sides[2]={128,SIZE};
    LARGE_INTEGER frequency;wl3_room_fog f;wl3_room_scratch sc;wl3_room_box box;wl3_lu_grid lounge;wl3_room_marked m;
    int w,run,i;size_t n,k;uint64_t t0,reset,stamp,mark;double us;
    QueryPerformanceFrequency(&frequency);us=1e6/(double)frequency.QuadPart/RUNS;
    for(i=0;i<CELLS;++i){red[i]=(uint8_t)(i%41==0);white[i]=(uint8_t)(i%97==0);cached[i]=0;g[i]=g_copy[i]=i%256;}
    f.r=r;f.g=g;f.g_copy=g_copy;f.color=color;f.red=red;f.white=white;f.cached=cached;f.size=SIZE;f.last_row_start=CELLS-SIZE-1;
    sc.a=a;sc.b=b;
    t0=qpc();for(run=0;run<RUNS;++run)memset(r,0,sizeof(r));reset=qpc()-t0;
    for(w=0;w<2;++w) {
        int x0=(SIZE-sides[w])/2,x1=x0+sides[w]-1;
        memset(mask,0,sizeof(mask));
        for(i=0;i<CELLS;++i)if(i%SIZE>=x0 && i%SIZE<=x1 && i/SIZE>=x0 && i/SIZE<=x1 && (i/3)%2)mask[i]=WL3_ROOM_CELL_LIT;
        box.x0=box.z0=x0;box.x1=box.z1=x1;
        t0=qpc();for(run=0;run<RUNS;++run){memset(r,0,sizeof(r));(void)wl3_room_stamp(&f,mask,box,sc);}stamp=qpc()-t0;
        printf("INFO two_way_los_rooms stamp: a %d x %d lit box on a %d x %d fog, %.1f us per stamp (mean of %d; the reset "
               "of R before each, %.1f us, taken out)\n",sides[w],sides[w],SIZE,SIZE,(double)(stamp-reset)*us,RUNS,
               (double)reset*us);
    }
    n=wl3_room_offsets(WL3_ROOM_RADIUS,o,WL3_COUNT(o));wl3_room_reset(&s);
    for(i=0;i<3;++i) {
        s.room[i].mob=&s.room[i];s.room[i].shown.valid=1;s.room[i].shown.cx=60+i*4;s.room[i].shown.cz=60;
        for(k=0;k<n;++k)if(k%3)s.room[i].shown.lit[k/64]|=(uint64_t)1<<(k%64);
    }
    lounge.origin_x=lounge.origin_z=0.0f;lounge.factor=1.0f/0.72f;lounge.size=SIZE;lounge.max=SIZE-1;lounge.cells=CELLS;
    t0=qpc();for(run=0;run<RUNS;++run)m=wl3_room_mark(&s,o,n,&lounge,r,mask);mark=qpc()-t0;
    t0=qpc();for(run=0;run<RUNS;++run){memset(r,0,sizeof(r));(void)wl3_room_stamp(&f,mask,m.box,sc);}stamp=qpc()-t0;
    printf("INFO two_way_los_rooms mark and stamp: three rooms of %zu squares four squares apart, two thirds lit, at 0.72 m "
           "cells on a %d x %d fog (%zu lit squares, %zu lit cells, a %d x %d box): mark %.1f us, stamp %.1f us per update "
           "(mean of %d, the reset of R taken out)\n",n,SIZE,SIZE,m.squares,m.cells,m.box.x1-m.box.x0+1,m.box.z1-m.box.z0+1,
           (double)mark*us,(double)(stamp-reset)*us,RUNS);
}

/* ---- the patch window and the completion against the image --------------------------------------------------- */
static int read_image(FILE *f,uint32_t rva,unsigned char *out,size_t n) {
    unsigned char header[4096];uint32_t pe,count,optional,i;
    if(_fseeki64(f,0,SEEK_SET) || fread(header,1,sizeof(header),f)!=sizeof(header))return 0;
    pe=*(uint32_t *)(header+0x3c);count=*(uint16_t *)(header+pe+6);optional=*(uint16_t *)(header+pe+20);
    for(i=0;i<count;i++) {
        unsigned char *s=header+pe+24+optional+40*i;uint32_t vsize=*(uint32_t *)(s+8),va=*(uint32_t *)(s+12),rawp=*(uint32_t *)(s+20);
        if(rva>=va && rva+n<=va+vsize)return !_fseeki64(f,(long long)rawp+(rva-va),SEEK_SET) && fread(out,1,n,f)==n;
    }
    return 0;
}
/* The target of the rel32 that ends the `length`-byte instruction at `at`, which starts with `opcode`. */
static int relative_target(FILE *f,uint32_t at,const unsigned char *opcode,size_t opcode_length,size_t length,uint32_t *target) {
    unsigned char bytes[16];int32_t rel;
    if(length>sizeof(bytes) || !read_image(f,at,bytes,length) || memcmp(bytes,opcode,opcode_length))return 0;
    memcpy(&rel,bytes+length-4,sizeof(rel));*target=at+(uint32_t)length+(uint32_t)rel;
    return 1;
}
static void test_sites(const char *path) {
    static const unsigned char call[]={0xe8},jne[]={0x0f,0x85},lea_fill[]={0x48,0x8d,0x8e,0x50,0x02,0x00,0x00},
        load_slot[]={0x48,0x8b,0x05},load_name[]={0x48,0x8d,0x0d};
    static const char name[]="Unity.Jobs.JobHandle::ScheduleBatchedJobsAndComplete(Unity.Jobs.JobHandle&)";
    FILE *f=NULL;unsigned char bytes[64],text[sizeof(name)];const wl3_patch *p=&rooms_patches[0];const wl3_site *s=&p->site;
    uint32_t to=0;size_t i;int call_fixed=0,branch_fixed=0;
    if(!path){printf("SKIP two_way_los_rooms patch window: no GameAssembly.dll given\n");return;}
    if(fopen_s(&f,path,"rb") || !f){printf("FAIL two_way_los_rooms: cannot open %s\n",path);++errors;return;}
    CHECK(WL3_COUNT(rooms_patches)==1 && s->rva==0x17D21EA && s->length==23 && !s->mask && p->kind==WL3_CALL);
    CHECK(p->offset==5 && p->length==5 && s->expected[5]==0xe8 && p->callee==(void *)dispose_gate);
    for(i=0;i<s->fixup_count;++i) {
        call_fixed|=s->fixups[i].offset==6 && s->fixups[i].end==10 && s->fixups[i].kind==WL3_REL32;
        branch_fixed|=s->fixups[i].offset==19 && s->fixups[i].end==23 && s->fixups[i].kind==WL3_REL32;
    }
    CHECK(s->fixup_count==2 && call_fixed && branch_fixed);
    CHECK(read_image(f,s->rva,bytes,s->length) && !memcmp(bytes,s->expected,s->length));
    CHECK(relative_target(f,0x17D21EF,call,1,5,&to) && to==DISPOSE_RVA);
    CHECK(relative_target(f,0x17D212E,jne,2,6,&to) && to==s->rva);
    CHECK(read_image(f,0x17D20B8,bytes,sizeof(lea_fill)) && !memcmp(bytes,lea_fill,sizeof(lea_fill)));
    CHECK(relative_target(f,0x17D20C6,call,1,5,&to) && to==0x23EE760);
    CHECK(relative_target(f,0x23EE795,load_slot,3,7,&to) && to==0x3BF3968);
    CHECK(relative_target(f,0x23EE7A1,load_name,3,7,&to) && to==0x2FDFE10);
    CHECK(relative_target(f,0x230216,load_slot,3,7,&to) && to==0x3BF3968);
    CHECK(relative_target(f,0x230222,load_name,3,7,&to) && to==0x2FDFE10);
    CHECK(read_image(f,0x2FDFE10,text,sizeof(text)) && !memcmp(text,name,sizeof(name)));
    fclose(f);
    printf("PASS two_way_los_rooms patch window: ProcessCompletedJobs' xor edx,edx / mov rcx,rsi / call FOWSystem$$Dispose / "
           "mov rcx,[rsi+78h] / test / je at 0x1817D21EA matches the image byte for byte, its call is to Dispose and the "
           "texture's branch at 0x1817D212E lands on its first byte; before it, 0x1817D20C6 calls 0x1823EE760 with "
           "&_fillBuffersHandle, which loads icall slot 0x183BF3968 named %s, the slot JobHandle$$Complete (0x1802301E0) "
           "loads\n",name);
}

int main(int argc,char **argv) {
    test_stamp();test_rooms_pure();test_shell();test_gate();
    test_sites(argc>1?argv[1]:NULL);
    benchmark();
    if(errors){printf("two_way_los_rooms tests: %d failures of %d checks\n",errors,checks);return 1;}
    printf("PASS two_way_los_rooms: %d checks\n",checks);
    return 0;
}

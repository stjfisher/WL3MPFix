/* t23-2p-load: pure MaxPlayers=2 player-3 retention policy (own_compat2p_logic.c). */
#include "../src/features/own_compat2p.h"
#include <stdio.h>
#include <string.h>
static int failures;
#define CHECK(c) do{if(!(c)){printf("FAIL %s:%d %s\n",__FILE__,__LINE__,#c);++failures;}}while(0)
static int u16(const char *s,uint16_t *out) {int n=0;while(s[n]){out[n]=(uint16_t)(unsigned char)s[n];++n;}return n;}
static wl3_c2p_table t;
/* Owner's save order: Alexandra 1, Nova 232, Ajax 0 (save index = runtime ID). */
static void load_owner_save(void) {
    uint16_t n[64];int len;
    wl3_c2p_reset(&t);
    len=u16("Alexandra",n);CHECK(wl3_c2p_load_slot(&t,0,1,n,len)==1);
    len=u16("Nova",n);CHECK(wl3_c2p_load_slot(&t,1,232,n,len)==0);
    len=u16("Ajax",n);CHECK(wl3_c2p_load_slot(&t,2,0,n,len)==0);
    wl3_c2p_load_done(&t);
}
static int save(int id,int live,const char *name,int single,int *why) {uint16_t n[64];int len=u16(name,n);return wl3_c2p_save_owner(&t,id,live,n,len,single!=0,why);}
int main(void) {
    int why;uint16_t n[80];char out[64];
    load_owner_save();
    CHECK(t.three_player && t.count==2);
    /* Two-player multiplayer: Nova is host-controlled at runtime and written back as 232. */
    CHECK(save(1,0,"Nova",0,&why)==232 && why==WL3_C2P_RESTORED);
    /* Sticky reservation: even if the two-player group moved her to the guest. */
    CHECK(save(1,1,"Nova",0,&why)==232 && why==WL3_C2P_RESTORED);
    /* Guest A's character and the host's keep their live owner in multiplayer (vanilla). */
    CHECK(save(0,1,"Alexandra",0,&why)==1 && why==WL3_C2P_KEEP);
    CHECK(save(0,0,"Alexandra",0,&why)==0 && why==WL3_C2P_KEEP); /* deliberate two-player transfer kept */
    CHECK(save(2,0,"Ajax",0,&why)==0 && why==WL3_C2P_UNKNOWN);
    /* Single player: vanilla rewrote everyone to 0; every remembered owner comes back. */
    CHECK(save(0,0,"Alexandra",1,&why)==1 && why==WL3_C2P_RESTORED);
    CHECK(save(1,0,"Nova",1,&why)==232 && why==WL3_C2P_RESTORED);
    CHECK(save(2,0,"Ajax",1,&why)==0);
    /* A different character that reuses a remembered runtime ID is never given to player 3. */
    CHECK(save(1,0,"Kwon",0,&why)==0 && why==WL3_C2P_NAME_MISMATCH);
    CHECK(save(1,0,"Nov",0,&why)==0 && why==WL3_C2P_NAME_MISMATCH);
    CHECK(save(1,0,"",0,&why)==0 && why==WL3_C2P_NAME_MISMATCH);
    /* Unknown runtime IDs (new recruits) keep their live owner. */
    CHECK(save(7,0,"Nova",0,&why)==0 && why==WL3_C2P_UNKNOWN);
    /* An ordinary two-player save (no 232) leaves no state: vanilla behaviour. */
    {int len;wl3_c2p_reset(&t);len=u16("Alexandra",n);CHECK(wl3_c2p_load_slot(&t,0,1,n,len)==1);len=u16("Ajax",n);CHECK(wl3_c2p_load_slot(&t,1,0,n,len)==0);
     wl3_c2p_load_done(&t);CHECK(!t.three_player && t.count==0);CHECK(save(0,0,"Alexandra",1,&why)==0 && why==WL3_C2P_UNKNOWN);}
    /* Reset (new game / next load) forgets everything. */
    load_owner_save();wl3_c2p_reset(&t);CHECK(save(1,0,"Nova",0,&why)==0 && why==WL3_C2P_UNKNOWN);
    /* A later load replaces the table (runtime IDs are save indices of THAT save). */
    load_owner_save();{int len;wl3_c2p_reset(&t);len=u16("Nova",n);wl3_c2p_load_slot(&t,0,232,n,len);wl3_c2p_load_done(&t);}
    CHECK(save(0,0,"Nova",0,&why)==232);CHECK(save(1,0,"Nova",0,&why)==0 && why==WL3_C2P_UNKNOWN);
    /* Long names are truncated identically on both sides; a different tail beyond the limit still matches. */
    {int i;for(i=0;i<80;++i)n[i]=(uint16_t)('a'+i%26);wl3_c2p_reset(&t);wl3_c2p_load_slot(&t,3,232,n,80);wl3_c2p_load_done(&t);
     CHECK(wl3_c2p_save_owner(&t,3,0,n,80,false,&why)==232 && why==WL3_C2P_RESTORED);
     n[70]='Z';CHECK(wl3_c2p_save_owner(&t,3,0,n,80,false,&why)==232 && why==WL3_C2P_RESTORED);
     CHECK(wl3_c2p_save_owner(&t,3,0,n,63,false,&why)==0 && why==WL3_C2P_NAME_MISMATCH);}
    /* Repeated load of the same slot updates, does not duplicate; capacity is bounded. */
    {int i,len=u16("X",n);wl3_c2p_reset(&t);for(i=0;i<3;++i)wl3_c2p_load_slot(&t,4,232,n,len);CHECK(t.count==1);
     for(i=0;i<WL3_C2P_MAX+10;++i)wl3_c2p_load_slot(&t,100+i,232,n,len);CHECK(t.count==WL3_C2P_MAX);
     CHECK(wl3_c2p_load_slot(&t,-1,232,n,len)==232);CHECK(wl3_c2p_load_slot(NULL,1,232,n,len)==232);}
    /* NULL safety. */
    CHECK(wl3_c2p_save_owner(NULL,1,0,NULL,0,false,&why)==0 && why==WL3_C2P_UNKNOWN);
    /* UTF-8 log helper. */
    {uint16_t s[3]={'N',0xE9,0x4E2D};wl3_c2p_utf8(s,3,out,sizeof(out));CHECK(!strcmp(out,"N\xC3\xA9\xE4\xB8\xAD"));
     wl3_c2p_utf8(s,3,out,3);CHECK(!strcmp(out,"N"));wl3_c2p_utf8(NULL,0,out,sizeof(out));CHECK(out[0]==0);}
    puts(failures?"test_compat2p FAILED":"test_compat2p PASS");
    return failures?1:0;
}

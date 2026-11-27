/* t59: execute the actual campaign/ledger source (mod_options_campaign.c) against deterministic fixtures:
 * save marker writer/reader, book doubling on the server event, script skill points, menu reset, arm adoption. */
#include <windows.h>
static DWORD fixture_tick(void){return 0xF0000000u;}
#define GetTickCount fixture_tick
#include "../src/features/mod_options_campaign.c"
#include <assert.h>
#include <stdio.h>
static unsigned char game_mem[0x100],pc_mem[0x500],pc2_mem[0x500],tm_mem[0x30],sm_mem[0x20],ev_mem[0x40],save_mem[0x20];
static void *roster[2]={pc_mem,pc2_mem};
static int guest_fixture,active_fixture=1,humans_fixture=3,armed_fixture,disarmed,state_fixture=2,base_fixture=3,box,book_calls,book_rank_seen,points_calls,points_seen;
/* fake managed strings: 0x10 length, 0x14 UTF-16 */
static unsigned char name_mem[0x40],sb_text[1<<16],tail_mem[0x40],arg_string[0x2000];static int sb_len;
static void make_string(unsigned char *o,const char *a){int i,n=(int)strlen(a);OF(int,o,0x10)=n;for(i=0;i<n;++i)((uint16_t *)(o+0x14))[i]=(uint16_t)a[i];}
int wl3_feature_active(const wl3_feature *f){(void)f;return 1;}
int wl3_mo_guest(void){return guest_fixture;}
int wl3_mo_lone_armed(void){return armed_fixture;}
void wl3_mo_disarm_lone(void){armed_fixture=0;++disarmed;}
int wl3_mo_human(void *pc){return pc==pc_mem || pc==pc2_mem;}
int wl3_mo_lone_active(int n){return active_fixture && n>=1 && n<=3;}
int wl3_mo_party_humans(void){return humans_fixture;}
void *own_game(void){return game_mem;}
void *own_singleton(const char *ns,const char *name){(void)ns;return !strcmp(name,"TransitionManager")?tm_mem:sm_mem;}
int own_count(void *p){return p==roster?2:0;}
void *own_item(void *p,int i){return p==roster && i>=0 && i<2?roster[i]:NULL;}
void *wl3_ui_get(void *o,const char *f){return o && !strcmp(f,"pcs")?roster:NULL;}
int wl3_ui_read(void *o,const char *f,void *out){*(int *)out=o==game_mem && !strcmp(f,"currentState")?state_fixture:!strcmp(f,"State")?13:0;return 1;}
void *wl3_ui_unbox(void *v){return v;}
Il2CppString *wl3_string_new(const char *s){make_string(arg_string,s);return (Il2CppString *)arg_string;}
void *wl3_ui_invoke(const MethodInfo *m,void *o,void **a){
    (void)o;
    if(m==len_m){box=sb_len;return &box;}
    if(m==tail_m){int at=*(int *)a[0],n=*(int *)a[1],i;OF(int,tail_mem,0x10)=n;for(i=0;i<n;++i)((uint16_t *)(tail_mem+0x14))[i]=((uint16_t *)sb_text)[at+i];return tail_mem;}
    if(m==base_m){box=base_fixture;return &box;}
    if(m==cost_m){int to=*(int *)a[1],from=*(int *)a[2];box=(to-from)*2;return &box;} /* 2 points per rank in this fixture */
    return NULL;
}
int wl3_ui_invoke_checked(const MethodInfo *m,void *o,void **a,void **r){
    (void)o;if(r)*r=NULL;
    if(m==setlen_m){sb_len=*(int *)a[0];return 1;}
    if(m==append_m){unsigned char *s=a[0];int n=OF(int,s,0x10);memcpy(sb_text+sb_len*2,s+0x14,(size_t)n*2);sb_len+=n;return 1;}
    return 0;
}
const MethodInfo *wl3_ui_method_rva(Il2CppClass *c,const char *name,DWORD rva){(void)c;(void)name;(void)rva;return NULL;}
Il2CppClass *wl3_class(const char *ns,const char *name){(void)ns;(void)name;return NULL;}
void wl3_log(const char *fmt,...){(void)fmt;}
void wl3_debug(const char *fmt,...){(void)fmt;}
static void book_fixture(void *self,void *ev,const MethodInfo *m){(void)m;(void)self;++book_calls;book_rank_seen=OF(int,ev,0x30);}
static void points_fixture(void *self,int p,uint64_t d,const MethodInfo *m){(void)self;(void)d;(void)m;++points_calls;points_seen=p;}
static void parse_fixture(void *self,void *str,const MethodInfo *m){(void)self;(void)str;(void)m;}
static void xml_fixture(void *self,void *sb,const MethodInfo *m){(void)self;(void)sb;(void)m;
    const char *body="<save><version>0.91</version><quests></quests></save>";int i,n=(int)strlen(body);for(i=0;i<n;++i)((uint16_t *)sb_text)[i]=(uint16_t)body[i];sb_len=n;}
static void read_back(unsigned char *out){OF(int,out,0x10)=sb_len;memcpy(out+0x14,sb_text,(size_t)sb_len*2);}
static unsigned char loaded[(1<<16)+0x20];
int main(void){
    char key[WL3_MO_KEY_MAX];int i;
    len_m=(const MethodInfo *)1;setlen_m=(const MethodInfo *)2;tail_m=(const MethodInfo *)3;append_m=(const MethodInfo *)4;base_m=(const MethodInfo *)5;cost_m=(const MethodInfo *)6;
    book_original=book_fixture;points_original=points_fixture;parse_original=parse_fixture;xml_original=xml_fixture;
    make_string(name_mem,"Ajax");OF(void *,pc_mem,0x3A8)=name_mem;OF(int,pc_mem,0x438)=-1;OF(int,pc_mem,0x360)=7;
    OF(int,pc2_mem,0x438)=3;OF(int,pc2_mem,0x360)=8;   /* a companion: keyed by companionId */
    OF(int,tm_mem,0x20)=13;
    /* OFF campaign: no marker written (byte-identical saves), books stay native, no ledger. */
    xml_detour(save_mem,(void *)1,NULL);read_back(loaded);assert(sb_len==(int)strlen("<save><version>0.91</version><quests></quests></save>"));
    OF(int,ev_mem,0x28)=7;OF(int,ev_mem,0x2C)=320;OF(int,ev_mem,0x30)=4;OF(bool,ev_mem,0x34)=true;
    book_detour(pc_mem,ev_mem,NULL);assert(book_calls==1 && book_rank_seen==4 && camp.count==0);
    /* Turning it on in a campaign commits it; Off is refused. */
    assert(wl3_mo_campaign_set(1) && camp.lw==WL3_MO_LW_LOCKED && !wl3_mo_campaign_set(0) && camp.lw==WL3_MO_LW_LOCKED);
    /* Book while active: Mechanics 3 -> requested 4 becomes 5 on the native event; ledger += cost(3->5) = 4. */
    assert(pc_key(pc_mem,key));
    OF(int,ev_mem,0x30)=4;book_detour(pc_mem,ev_mem,NULL);assert(book_calls==2 && book_rank_seen==5 && wl3_mo_ledger_get(&camp,key)==4);
    book_detour(pc_mem,ev_mem,NULL);assert(book_calls==3 && book_rank_seen==5 && wl3_mo_ledger_get(&camp,key)==4); /* same event again: not doubled twice */
    OF(int,ev_mem,0x28)=8;OF(int,ev_mem,0x30)=6;book_detour(pc_mem,ev_mem,NULL);assert(book_rank_seen==6 && wl3_mo_ledger_get(&camp,key)==4); /* other PC's event */
    /* Paused (4 in squad): a book stays +1 and is never doubled later, but its value is kept (ledger). */
    humans_fixture=4;OF(int,ev_mem,0x28)=7;OF(int,ev_mem,0x2C)=330;OF(int,ev_mem,0x30)=4;book_detour(pc_mem,ev_mem,NULL);
    assert(book_rank_seen==4 && wl3_mo_ledger_get(&camp,key)==6);humans_fixture=3;
    /* Cap: base 9 + 1 doubled stays 10. Paid purchases (IgnoreCost false) untouched. */
    base_fixture=9;OF(int,ev_mem,0x2C)=310;OF(int,ev_mem,0x30)=10;book_detour(pc_mem,ev_mem,NULL);assert(book_rank_seen==10 && wl3_mo_ledger_get(&camp,key)==8);
    base_fixture=3;OF(bool,ev_mem,0x34)=false;OF(int,ev_mem,0x30)=4;book_detour(pc_mem,ev_mem,NULL);assert(book_rank_seen==4 && wl3_mo_ledger_get(&camp,key)==8);
    /* Script/perk skill points: x2 in the ledger while active, x1 paused, ours (scope) not at all. */
    points_detour(pc2_mem,3,0,NULL);assert(points_calls==1 && points_seen==3 && wl3_mo_ledger_get(&camp,"c3")==6);
    humans_fixture=5;points_detour(pc2_mem,2,0,NULL);assert(wl3_mo_ledger_get(&camp,"c3")==8);humans_fixture=3;
    wl3_mo_campaign_grant_scope(1);points_detour(pc2_mem,5,0,NULL);assert(points_calls==3 && wl3_mo_ledger_get(&camp,"c3")==8);wl3_mo_campaign_grant_scope(0);
    assert(wl3_mo_campaign_extra(pc_mem)==8 && wl3_mo_campaign_extra(pc2_mem)==8);
    /* Save writer: marker inserted right before </save>; reader restores it exactly; guests never write/read. */
    xml_detour(save_mem,(void *)1,NULL);read_back(loaded);
    {wl3_mo_campaign before=camp;memset(&camp,0,sizeof(camp));parse_detour(save_mem,loaded,NULL);assert(camp.lw==WL3_MO_LW_OFF); /* worker: hand-off only */
     next_tick=0;wl3_mo_campaign_tick();
     assert(camp.lw==WL3_MO_LW_LOCKED && camp.count==before.count && wl3_mo_ledger_get(&camp,key)==8 && wl3_mo_ledger_get(&camp,"c3")==8);}
    assert(!memcmp(sb_text+(size_t)(sb_len-7)*2,L"</save>",14));
    {static const char quests[]="<quests></quests><wl3mpOptions>";int found=0,n=(int)strlen(quests),j;
     for(i=0;i+n<=sb_len && !found;++i){for(j=0;j<n && ((uint16_t *)sb_text)[i+j]==(uint16_t)quests[j];++j);found=j==n;}assert(found);}
    /* An older save / rc13 re-save without the element turns the campaign off (no farm: its own data rules). */
    make_string(loaded,"<save><version>0.91</version></save>");parse_detour(save_mem,loaded,NULL);wl3_mo_campaign_tick();assert(camp.lw==WL3_MO_LW_OFF && camp.count==0);
    guest_fixture=1;read_back(loaded);parse_detour(save_mem,loaded,NULL);wl3_mo_campaign_tick();assert(camp.lw==WL3_MO_LW_OFF);guest_fixture=0;
    /* Arm adoption: the first campaign without a marker takes the host's armed setting once, then the arm is cleared. */
    armed_fixture=1;next_tick=0;wl3_mo_campaign_tick();assert(camp.lw==WL3_MO_LW_LOCKED && disarmed==1 && !armed_fixture);
    /* Entering the menu or lobby (Game.currentState 1) clears the campaign state; a save parsed while still in the
     * menu (load from the main menu) is kept. */
    state_fixture=1;next_tick=0;wl3_mo_campaign_tick();assert(camp.lw==WL3_MO_LW_OFF && camp.count==0);
    read_back(loaded);parse_detour(save_mem,loaded,NULL);wl3_mo_campaign_tick();wl3_mo_campaign_tick();assert(camp.lw==WL3_MO_LW_LOCKED);
    state_fixture=2;wl3_mo_campaign_tick();state_fixture=1;wl3_mo_campaign_tick();assert(camp.lw==WL3_MO_LW_OFF);
    assert(!wl3_mo_campaign_in_game() && !wl3_mo_campaign_set(1));
    state_fixture=4;assert(wl3_mo_campaign_in_game()); /* world map counts as in a campaign */
    puts("PASS mod_options actual campaign: off saves unchanged, turning on commits, book doubled once/paused not/cap/paid untouched, script points x2/x1/own skipped, marker write/read round trip, absent marker off, guest ignores, arm adopted once, menu reset");return 0;
}

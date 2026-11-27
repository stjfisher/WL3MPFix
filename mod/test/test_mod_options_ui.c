/* The Mod Options tab's own row and tooltip code (mod_options_ui.c) against fixture session state: which rows
 * exist, which are greyed, what the checkbox shows and the tooltip text. Unity is never reached. */
#include <windows.h>
#include "../src/features/mod_options_ui.c"
#include <stdio.h>
static int checks,errors;
#define CHECK(x) do{++checks;if(!(x)){++errors;printf("FAIL mod_options_ui line %d: %s\n",__LINE__,#x);}}while(0)
static int guest_fixture,players_fixture=3,capable_fixture=1,available_fixture[WL3_MO_COUNT],value_fixture[WL3_MO_COUNT];
static int locked_fixture,campaign_available_fixture=1,in_game_fixture=1,mode_fixture=MOD_MODE,restores,confirms;
int wl3_mo_guest(void){return guest_fixture;}
int wl3_mo_peer_capable(void){return capable_fixture;}
int wl3_mo_available(int i){return i>=0 && i<WL3_MO_COUNT && available_fixture[i];}
int wl3_mo_value(int i){return i>=0 && i<WL3_MO_COUNT && value_fixture[i];}
int wl3_mo_lone_locked(void){return locked_fixture;}
int wl3_mo_lone_armed(void){return 0;}
int wl3_mo_campaign_available(void){return campaign_available_fixture;}
int wl3_mo_campaign_in_game(void){return in_game_fixture;}
int wl3_mo_party_humans(void){return 3;}
int wl3_mo_write(int i,int v){(void)i;(void)v;return 0;}
void wl3_mo_restore_defaults(void){++restores;}
int wl3_mo_respec(void *pc){(void)pc;return 0;}
int wl3_mo_can_respec(void *pc){(void)pc;return 0;}
int wl3_max_players(void){return players_fixture;}
int wl3_feature_active(const wl3_feature *f){(void)f;return 1;}
void wl3_log(const char *fmt,...){(void)fmt;}
void *wl3_ui_get(void *o,const char *f){(void)o;(void)f;return NULL;}
int wl3_ui_read(void *o,const char *f,void *out){(void)o;if(!strcmp(f,"currentMode")){*(int *)out=mode_fixture;return 1;}return 0;}
int wl3_ui_write_value(void *o,const char *f,void *v){(void)o;(void)f;(void)v;return 0;}
int wl3_ui_store(void *o,const char *f,void *v){(void)o;(void)f;(void)v;return 0;}
const MethodInfo *wl3_ui_method(void *o,const char *name,int argc){(void)o;(void)name;(void)argc;return NULL;}
const MethodInfo *wl3_ui_method_rva(Il2CppClass *c,const char *name,DWORD rva){(void)c;(void)name;(void)rva;return NULL;}
void *wl3_ui_call(void *o,const char *name,int argc,void **args){(void)o;(void)name;(void)argc;(void)args;return NULL;}
void *wl3_ui_invoke(const MethodInfo *m,void *o,void **args){(void)m;(void)o;(void)args;return NULL;}
int wl3_ui_invoke_checked(const MethodInfo *m,void *o,void **args,void **result){(void)m;(void)o;(void)args;(void)result;return 0;}
void *wl3_ui_unbox(void *o){(void)o;return NULL;}
void *wl3_ui_clone(void *c,void *parent,const char *name,float dy){(void)c;(void)parent;(void)name;(void)dy;return NULL;}
void wl3_ui_active(void *c,int enabled){(void)c;(void)enabled;}
int wl3_ui_alive(void *o){(void)o;return 0;}
void wl3_ui_utf8(void *s,char *out,size_t size){(void)s;if(size)out[0]=0;}
void *wl3_ui_component(void *g,const char *ns,const char *type){(void)g;(void)ns;(void)type;return NULL;}
void *wl3_ui_components(void *g,const char *ns,const char *type){(void)g;(void)ns;(void)type;return NULL;}
FARPROC wl3_il2cpp_export(const char *name){(void)name;return NULL;}
void *wl3_rva(DWORD rva){(void)rva;return NULL;}
Il2CppClass *wl3_class(const char *ns,const char *name){(void)ns;(void)name;return NULL;}
const MethodInfo *wl3_method(Il2CppClass *c,const char *name,int argc){(void)c;(void)name;(void)argc;return NULL;}
void *wl3_method_pointer(const MethodInfo *m){(void)m;return NULL;}
Il2CppObject *wl3_object_new(Il2CppClass *c){(void)c;return NULL;}
Il2CppString *wl3_string_new(const char *s){(void)s;return NULL;}
Il2CppArray *wl3_array_new(Il2CppClass *c,size_t n){(void)c;(void)n;return NULL;}
int wl3_store_reference(Il2CppObject *o,void **slot,void *v){(void)o;(void)slot;(void)v;return 0;}
uint32_t wl3_gc_handle(Il2CppObject *o,int pinned){(void)o;(void)pinned;return 0;}
Il2CppObject *wl3_gc_target(uint32_t h){(void)h;return NULL;}
void wl3_gc_free(uint32_t h){(void)h;}
static void confirm_original_fixture(void *self,const MethodInfo *m){(void)self;(void)m;++confirms;}

#define TURNS_TIP "In combat, all players take their turns at the same time. Moves happen at once; other actions go one at a " \
    "time. Enemies act once everyone has ended their turn."
#define LOS_TIP "In combat, both sides use one line-of-sight rule: if an enemy can see you, you can see it, and the other way " \
    "round. You see every enemy that can shoot you or that you can shoot, and rooms you can see into are lit. Takes effect " \
    "from the next fight."
#define RECOVER_TIP "After every fight you win, the characters in it get what the Ranger HQ doctor gives: everyone gets up, " \
    "heals to full, and loses injuries and the other effects a doctor cures."
#define SHARED_XP_TIP "Every ranger and companion has the same XP: whenever one gains XP, and when a save loads, everyone " \
    "below the highest is raised to match."
#define TURNS_UNAVAILABLE "\nShared player turns: unavailable in this game version."
#define TURNS_MIXED "\nWith a player on an older version of the mod, or without it, everyone plays normal turns."
#define LOS_MIXED "\nTwo-way line of sight: off this session (a player is on another version of the mod)."
#define BY_HOST "\nSet by the host"
#define OLDER_MENUS "\nA player without this mod version keeps the game's own menus and prices; the host's effects still apply."
#define LONE_LOCKED "\nLone Wolf is on for this campaign: it is permanent and cannot be switched off."
#define LONE_ARMS "\nOutside a campaign this arms Lone Wolf for the next campaign you load or start that does not have it yet."
static void set_session(int guest,int players,int capable){guest_fixture=guest;players_fixture=players;capable_fixture=capable;}
static void host_3p(void){set_session(0,3,1);}
static void host_3p_transport_down(void){set_session(0,3,0);}
static void guest_3p(void){set_session(1,3,1);}
static void host_2p(void){set_session(0,2,1);}
static void host_2p_mixed(void){set_session(0,2,0);}
static void guest_2p(void){set_session(1,2,1);}
static void guest_2p_mixed(void){set_session(1,2,0);}
static void all_features_active(void){int i;for(i=0;i<WL3_MO_COUNT;++i)available_fixture[i]=1;}
static void feature_inactive(int i){available_fixture[i]=0;}
static void lone_wolf_locked(void){locked_fixture=1;in_game_fixture=1;}
static void outside_a_campaign(void){locked_fixture=0;in_game_fixture=0;}
static void in_a_campaign(void){locked_fixture=0;in_game_fixture=1;}
static int tip_is(int i,const char *expected){char text[TOOLTIP_MAX];tooltip_text(i,text,sizeof(text));return !strcmp(text,expected);}
static int tip_is2(int i,const char *a,const char *b){char want[2*TOOLTIP_MAX];_snprintf_s(want,sizeof(want),_TRUNCATE,"%s%s",a,b);return tip_is(i,want);}
static int tip_is3(int i,const char *a,const char *b,const char *c){char want[2*TOOLTIP_MAX];_snprintf_s(want,sizeof(want),_TRUNCATE,"%s%s%s",a,b,c);return tip_is(i,want);}
static int title_is(int i,const char *expected){char text[200];title_of(i,text,sizeof(text));return !strcmp(text,expected);}
static void recover_row(void) {
    const int r=WL3_MO_RECOVER;
    all_features_active();
    CHECK(title_is(r,"Recover after combat"));
    host_3p();CHECK(tip_is(r,RECOVER_TIP) && offered(r) && row_interactable(r));
    host_2p_mixed();CHECK(tip_is(r,RECOVER_TIP) && row_interactable(r));
    host_3p_transport_down();CHECK(tip_is(r,RECOVER_TIP));
    guest_3p();CHECK(tip_is2(r,RECOVER_TIP,BY_HOST) && offered(r) && !row_interactable(r));
    guest_2p_mixed();CHECK(tip_is2(r,RECOVER_TIP,BY_HOST) && !row_interactable(r));
    value_fixture[r]=1;CHECK(shown_value(r));value_fixture[r]=0;CHECK(!shown_value(r));
    feature_inactive(r);host_3p();CHECK(!offered(r));guest_2p();CHECK(!offered(r));
    all_features_active();host_3p();
}
static void shared_xp_row(void) {
    const int x=WL3_MO_SHARED_XP;
    all_features_active();
    CHECK(title_is(x,"Shared XP"));
    host_3p();CHECK(tip_is(x,SHARED_XP_TIP) && offered(x) && row_interactable(x));
    host_2p_mixed();CHECK(tip_is2(x,SHARED_XP_TIP,OLDER_MENUS) && row_interactable(x));
    host_3p_transport_down();CHECK(tip_is2(x,SHARED_XP_TIP,OLDER_MENUS));
    guest_3p();CHECK(tip_is2(x,SHARED_XP_TIP,BY_HOST) && offered(x) && !row_interactable(x));
    guest_2p_mixed();CHECK(tip_is2(x,SHARED_XP_TIP,BY_HOST) && !row_interactable(x));
    value_fixture[x]=1;CHECK(shown_value(x));value_fixture[x]=0;CHECK(!shown_value(x));
    feature_inactive(x);host_3p();CHECK(!offered(x));guest_2p();CHECK(!offered(x));
    all_features_active();host_3p();
}
static int restore_defaults_runs(int tab_mode){int before=restores;mode_fixture=tab_mode;confirm_detour(NULL,NULL);mode_fixture=MOD_MODE;return restores-before;}
/* Every option in every session shape fits the tooltip buffer untruncated. */
static void tooltips_fit(void) {
    int i,g,players,cap,avail,locked,in_game;char text[4*TOOLTIP_MAX];
    for(i=0;i<WL3_MO_COUNT;++i)for(g=0;g<2;++g)for(players=2;players<=3;++players)for(cap=0;cap<2;++cap)
    for(avail=0;avail<2;++avail)for(locked=0;locked<2;++locked)for(in_game=0;in_game<2;++in_game) {
        set_session(g,players,cap);available_fixture[i]=avail;locked_fixture=locked;in_game_fixture=in_game;
        tooltip_text(i,text,sizeof(text));CHECK(strlen(text)<TOOLTIP_MAX);
    }
    all_features_active();in_a_campaign();
}
int main(void) {
    const int turns=WL3_MO_SHARED_TURNS,los=WL3_MO_TWO_WAY_LOS;int i;
    all_features_active();confirm_original=confirm_original_fixture;
    CHECK(title_is(turns,"Shared player turns"));CHECK(title_is(los,"Two-way line of sight"));
    host_3p();
    CHECK(tip_is(turns,TURNS_TIP));CHECK(tip_is(los,LOS_TIP));
    host_2p();
    CHECK(tip_is(turns,TURNS_TIP));CHECK(tip_is(los,LOS_TIP));
    for(i=turns;i<=los;++i) {
        CHECK(offered(i) && row_interactable(i));
        value_fixture[i]=1;CHECK(shown_value(i));value_fixture[i]=0;CHECK(!shown_value(i));
    }
    feature_inactive(turns);value_fixture[turns]=1;
    CHECK(offered(turns) && !row_interactable(turns) && !shown_value(turns));
    CHECK(tip_is2(turns,TURNS_TIP,TURNS_UNAVAILABLE));
    host_2p_mixed();CHECK(tip_is2(turns,TURNS_TIP,TURNS_UNAVAILABLE));
    guest_2p();CHECK(tip_is3(turns,TURNS_TIP,BY_HOST,TURNS_UNAVAILABLE) && !shown_value(turns));
    value_fixture[turns]=0;all_features_active();
    feature_inactive(los);host_3p();CHECK(!offered(los));guest_2p_mixed();CHECK(!offered(los));all_features_active();
    for(i=0;i<turns;++i)CHECK(offered(i));
    host_2p_mixed();
    CHECK(tip_is2(turns,TURNS_TIP,TURNS_MIXED));CHECK(tip_is2(los,LOS_TIP,LOS_MIXED));
    CHECK(row_interactable(turns) && row_interactable(los));
    CHECK(tip_is2(WL3_MO_PARTY,descriptions[WL3_MO_PARTY],OLDER_MENUS));CHECK(tip_is(WL3_MO_SQUAD,descriptions[WL3_MO_SQUAD]));
    guest_2p_mixed();
    CHECK(tip_is3(turns,TURNS_TIP,BY_HOST,TURNS_MIXED));CHECK(tip_is3(los,LOS_TIP,BY_HOST,LOS_MIXED));
    CHECK(!row_interactable(turns) && !row_interactable(los));
    CHECK(tip_is2(WL3_MO_PARTY,descriptions[WL3_MO_PARTY],BY_HOST));
    host_3p_transport_down();
    CHECK(tip_is(turns,TURNS_TIP));CHECK(tip_is(los,LOS_TIP));CHECK(tip_is2(WL3_MO_EXIT,descriptions[WL3_MO_EXIT],OLDER_MENUS));
    host_2p_mixed();lone_wolf_locked();CHECK(tip_is3(WL3_MO_LONE,descriptions[WL3_MO_LONE],OLDER_MENUS,LONE_LOCKED));
    guest_2p();CHECK(tip_is3(WL3_MO_LONE,descriptions[WL3_MO_LONE],BY_HOST,LONE_LOCKED));
    host_3p();outside_a_campaign();CHECK(tip_is2(WL3_MO_LONE,descriptions[WL3_MO_LONE],LONE_ARMS));
    guest_3p();CHECK(tip_is2(WL3_MO_LONE,descriptions[WL3_MO_LONE],BY_HOST));in_a_campaign();
    host_3p();CHECK(restore_defaults_runs(MOD_MODE)==1 && confirms==1);
    CHECK(restore_defaults_runs(0)==0 && confirms==2);
    guest_2p();CHECK(restore_defaults_runs(MOD_MODE)==0 && confirms==3);
    recover_row();
    shared_xp_row();
    tooltips_fit();
    printf("%s mod_options tab rows: approved labels and tooltips, Recover after combat's row (the host's, no session line, off the tab without its feature), Shared XP's row (the host's, the older-version line on the host, off the tab without its feature), unavailable shared turns greyed and unchecked, two-way line of sight not offered without its feature, 2P mixed-version lines for host and guest, existing rows' lines unchanged, every tooltip fits, Restore defaults on the host's Mod Options tab only (%d checks)\n",
        errors?"FAIL":"PASS",checks);
    return errors?1:0;
}

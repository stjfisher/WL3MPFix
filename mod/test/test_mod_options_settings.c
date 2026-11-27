/* Execute the actual ini/session layer. Fixture ini stays next to this agent's test binary. */
#include <windows.h>
static DWORD fixture_tick(void){return 0xF0000000u;}
#define GetTickCount fixture_tick
#include "../src/features/mod_options_settings.c"
#include <assert.h>
#include <stdio.h>
static wchar_t fixture[MAX_PATH];static int local_fixture,multiplayer_fixture,capable_fixture=1,sent;
static int campaign_lw,campaign_in_game,campaign_available=1,campaign_sets;
static unsigned char last_wire[8];static bool boxed;
static wl3_feature turns_feature,los_feature,recover_feature,shared_xp_feature;static int turns_active=1;
#define TURNS_BIT (1u<<WL3_MO_SHARED_TURNS)
#define LOS_BIT (1u<<WL3_MO_TWO_WAY_LOS)
#define RECOVER_BIT (1u<<WL3_MO_RECOVER)
#define SHARED_XP_BIT (1u<<WL3_MO_SHARED_XP)
int wl3_feature_active(const wl3_feature *f){return f==&turns_feature?turns_active:1;}
int wl3_local_faction(void){return local_fixture;}
int wl3_local_path(wchar_t *out,const wchar_t *relative){(void)relative;wcscpy_s(out,MAX_PATH,fixture);return 1;}
void *wl3_ui_unbox(void *o){return o;}
void *wl3_ui_invoke(const MethodInfo *m,void *o,void **args){(void)m;(void)o;(void)args;boxed=multiplayer_fixture!=0;return &boxed;}
Il2CppClass *wl3_class(const char *ns,const char *name){(void)ns;(void)name;return NULL;}
const MethodInfo *wl3_ui_method_rva(Il2CppClass *c,const char *name,DWORD rva){(void)c;(void)name;(void)rva;return (const MethodInfo *)1;}
void wl3_log(const char *fmt,...){(void)fmt;}
int wl3_mo_transport_init(void){return 1;}
void wl3_mo_transport_tick(void){}
int wl3_mo_transport_ready(void){return capable_fixture;}
void wl3_mo_transport_broadcast(const unsigned char *p,size_t n){assert(n==8);memcpy(last_wire,p,n);++sent;}
void wl3_mo_gameplay_tick(void){}
void wl3_mo_ui_tick(void){}
/* Campaign fixture: Lone Wolf state lives in the save, not in the ini. */
int wl3_mo_campaign_lw(void){return campaign_lw;}
int wl3_mo_campaign_in_game(void){return campaign_in_game;}
int wl3_mo_campaign_available(void){return campaign_available;}
int wl3_mo_campaign_set(int on){++campaign_sets;if(on){campaign_lw=2;return 1;}if(campaign_lw==2)return 0;campaign_lw=0;return 1;} /* turning on commits (orchestrator-D-lonewolf-permanent) */
void wl3_mo_campaign_tick(void){}
static int ticks,sent_at_tick;static char order[16];static size_t order_n;
static void note(char c){if(order_n+1<sizeof(order))order[order_n++]=c;}
static void count_tick(void){++ticks;sent_at_tick=sent;note('a');}
static void other_tick(void){note('b');}
static void third_tick(void){note('c');}
static void fourth_tick(void){note('d');}
static void fifth_tick(void){note('e');}
int main(void){
    DWORD n=GetModuleFileNameW(NULL,fixture,MAX_PATH);unsigned bits;unsigned char p[8];
    assert(n && n<MAX_PATH);while(n && fixture[n-1]!=L'\\')--n;fixture[n]=0;
    assert(!wcscat_s(fixture,MAX_PATH,L"t59-settings-fixture.ini"));
    assert(GetFileAttributesW(fixture)==INVALID_FILE_ATTRIBUTES); /* never rewrite an existing file */
    assert(post());
    /* Defaults without an ini: everything off except Party-wide skills (owner: "default it to on") and two-way line
     * of sight (owner: "Host option, on by default"); shared player turns off ("Host option, off by default"). */
    assert(wl3_mo_value(0)==0 && wl3_mo_value(1)==0 && wl3_mo_value(2)==0 && wl3_mo_value(3)==1 && wl3_mo_value(4)==0);
    assert(wl3_mo_value(WL3_MO_SHARED_TURNS)==0 && wl3_mo_value(WL3_MO_TWO_WAY_LOS)==1);
    assert(wl3_mo_value(WL3_MO_RECOVER)==0); /* owner: "Off by default" */
    assert(wl3_mo_value(WL3_MO_SHARED_XP)==0);
    assert(wl3_mo_party_skills()==1);
    /* Availability: an option with no provider always; a provider-gated one only once its feature is provided and
     * active. */
    assert(wl3_mo_available(0) && wl3_mo_available(1) && wl3_mo_available(2) && wl3_mo_available(3) && wl3_mo_available(4));
    assert(!wl3_mo_available(WL3_MO_SHARED_TURNS) && !wl3_mo_available(WL3_MO_TWO_WAY_LOS) && !wl3_mo_available(WL3_MO_RECOVER));
    assert(!wl3_mo_available(WL3_MO_SHARED_XP));
    assert(!wl3_mo_available(WL3_MO_COUNT) && !wl3_mo_available(-1));
    assert(!wl3_mo_write(WL3_MO_RECOVER,1) && wl3_mo_value(WL3_MO_RECOVER)==0);
    assert(!wl3_mo_write(WL3_MO_SHARED_XP,1) && wl3_mo_value(WL3_MO_SHARED_XP)==0);
    assert(!wl3_mo_write(WL3_MO_SHARED_TURNS,1) && wl3_mo_value(WL3_MO_SHARED_TURNS)==0); /* no feature: refused, ini untouched */
    assert(GetFileAttributesW(fixture)==INVALID_FILE_ATTRIBUTES);
    wl3_mo_provide(WL3_MO_EXIT,&turns_feature);turns_active=0;assert(wl3_mo_available(WL3_MO_EXIT));turns_active=1; /* nothing to provide there */
    wl3_mo_provide(WL3_MO_SHARED_TURNS,&turns_feature);wl3_mo_provide(WL3_MO_TWO_WAY_LOS,&los_feature);
    wl3_mo_provide(WL3_MO_RECOVER,&recover_feature);wl3_mo_provide(WL3_MO_SHARED_XP,&shared_xp_feature);
    assert(wl3_mo_available(WL3_MO_SHARED_TURNS) && wl3_mo_available(WL3_MO_TWO_WAY_LOS) && wl3_mo_available(WL3_MO_RECOVER));
    assert(wl3_mo_available(WL3_MO_SHARED_XP));
    turns_active=0;assert(!wl3_mo_available(WL3_MO_SHARED_TURNS) && wl3_mo_available(WL3_MO_TWO_WAY_LOS));turns_active=1; /* rolled back after post-init */
    assert(wl3_mo_write(0,1));assert(wl3_mo_write(1,1));assert(wl3_mo_write(4,1));
    /* Lone Wolf outside a campaign only arms the next campaign (ini), it is not "on". */
    assert(wl3_mo_write(2,1));assert(wl3_mo_lone_armed() && wl3_mo_value(2)==0 && campaign_sets==0);
    assert(host_bits==(1u|2u|4u|8u|16u|LOS_BIT));
    assert(wl3_mo_write(WL3_MO_SHARED_TURNS,1) && wl3_mo_value(WL3_MO_SHARED_TURNS)==1 && host_bits==(1u|2u|4u|8u|16u|TURNS_BIT|LOS_BIT));
    assert(wl3_mo_write(WL3_MO_TWO_WAY_LOS,0) && wl3_mo_value(WL3_MO_TWO_WAY_LOS)==0 && read_ini()==(1u|2u|4u|8u|16u|TURNS_BIT));
    assert(wl3_mo_write(WL3_MO_TWO_WAY_LOS,1) && wl3_mo_value(WL3_MO_TWO_WAY_LOS)==1);
    turns_active=0;assert(wl3_mo_value(WL3_MO_SHARED_TURNS)==1 && !wl3_mo_write(WL3_MO_SHARED_TURNS,0) && read_ini()&TURNS_BIT);turns_active=1;
    assert(wl3_mo_write(WL3_MO_SHARED_TURNS,0) && host_bits==(1u|2u|4u|8u|16u|LOS_BIT));
    {wchar_t v[8];GetPrivateProfileStringW(L"WL3MPFix",L"RecoverAfterCombat",L"absent",v,WL3_COUNT(v),fixture);assert(!wcscmp(v,L"absent"));}
    assert(wl3_mo_write(WL3_MO_RECOVER,1) && wl3_mo_value(WL3_MO_RECOVER)==1 && host_bits==(1u|2u|4u|8u|16u|LOS_BIT|RECOVER_BIT));
    {wchar_t v[8];GetPrivateProfileStringW(L"WL3MPFix",L"RecoverAfterCombat",L"absent",v,WL3_COUNT(v),fixture);assert(!wcscmp(v,L"1"));}
    assert(wl3_mo_write(WL3_MO_RECOVER,0) && wl3_mo_value(WL3_MO_RECOVER)==0 && host_bits==(1u|2u|4u|8u|16u|LOS_BIT));
    {wchar_t v[8];GetPrivateProfileStringW(L"WL3MPFix",L"SharedXp",L"absent",v,WL3_COUNT(v),fixture);assert(!wcscmp(v,L"absent"));}
    assert(wl3_mo_write(WL3_MO_SHARED_XP,1) && wl3_mo_value(WL3_MO_SHARED_XP)==1 && host_bits==(1u|2u|4u|8u|16u|LOS_BIT|SHARED_XP_BIT));
    {wchar_t v[8];GetPrivateProfileStringW(L"WL3MPFix",L"SharedXp",L"absent",v,WL3_COUNT(v),fixture);assert(!wcscmp(v,L"1"));}
    assert(wl3_mo_write(WL3_MO_SHARED_XP,0) && wl3_mo_value(WL3_MO_SHARED_XP)==0 && host_bits==(1u|2u|4u|8u|16u|LOS_BIT));
    /* In a campaign the toggle changes the campaign; a LOCKED campaign refuses Off and stays on. */
    campaign_in_game=1;assert(wl3_mo_value(2)==0 && wl3_mo_write(2,0) && campaign_lw==0);
    assert(wl3_mo_write(2,1) && campaign_lw==2 && wl3_mo_value(2)==1 && wl3_mo_lone_locked());
    assert(!wl3_mo_write(2,0) && campaign_lw==2 && wl3_mo_value(2)==1 && wl3_mo_lone_locked());
    campaign_lw=1;assert(wl3_mo_value(2)==1 && wl3_mo_lone_locked());campaign_lw=2; /* lw=1 read from a save still counts as on and locked */
    wl3_mo_disarm_lone();assert(!wl3_mo_lone_armed() && read_ini()==(1u|2u|8u|16u|LOS_BIT));
    multiplayer_fixture=1;next_state=0;assert(wl3_mo_add_tick_observer(count_tick));wl3_mo_tick();
    assert(sent && wl3_mo_decode(last_wire,8,&bits) && bits==(1u|2u|4u|8u|16u|LOS_BIT|WL3_MO_BIT_LOCKED));
    assert(ticks==1 && sent_at_tick==sent);
    assert(!wl3_mo_add_tick_observer(NULL) && wl3_mo_add_tick_observer(count_tick) && wl3_mo_add_tick_observer(other_tick));
    wl3_mo_tick();assert(ticks==2 && !strcmp(order,"aab"));
    assert(wl3_mo_add_tick_observer(third_tick) && wl3_mo_add_tick_observer(fourth_tick) && !wl3_mo_add_tick_observer(fifth_tick));
    assert(wl3_mo_add_tick_observer(other_tick));
    wl3_mo_tick();assert(ticks==3 && !strcmp(order,"aababcd"));
    /* Guest's own ini is all On; host says squad On / gameplay Off. Guest must see host and cannot persist. */
    local_fixture=232;wl3_mo_encode(p,1);wl3_mo_receive_state(p,8);
    assert(wl3_mo_value(0)==1 && wl3_mo_value(1)==0 && wl3_mo_value(2)==0 && wl3_mo_value(3)==0 && wl3_mo_value(4)==0 && !wl3_mo_lone_locked());
    assert(wl3_mo_value(WL3_MO_SHARED_TURNS)==0 && wl3_mo_value(WL3_MO_TWO_WAY_LOS)==0); /* the host's copy, not the guest's own default */
    assert(!wl3_mo_write(WL3_MO_RECOVER,1) && wl3_mo_value(WL3_MO_RECOVER)==0);
    wl3_mo_encode(p,1u|RECOVER_BIT);wl3_mo_receive_state(p,8);assert(wl3_mo_value(WL3_MO_RECOVER)==1 && wl3_mo_value(0)==1);
    wl3_mo_encode(p,1);wl3_mo_receive_state(p,8);assert(wl3_mo_value(WL3_MO_RECOVER)==0);
    assert(!wl3_mo_write(WL3_MO_SHARED_XP,1) && wl3_mo_value(WL3_MO_SHARED_XP)==0);
    wl3_mo_encode(p,1u|SHARED_XP_BIT);wl3_mo_receive_state(p,8);assert(wl3_mo_value(WL3_MO_SHARED_XP)==1 && wl3_mo_value(WL3_MO_RECOVER)==0);
    wl3_mo_encode(p,1);wl3_mo_receive_state(p,8);assert(wl3_mo_value(WL3_MO_SHARED_XP)==0);
    assert(!wl3_mo_write(1,1));assert(!wl3_mo_write(2,0));assert(!wl3_mo_write(WL3_MO_TWO_WAY_LOS,0));assert(read_ini()==(1u|2u|8u|16u|LOS_BIT));
    wl3_mo_encode(p,TURNS_BIT|LOS_BIT);wl3_mo_receive_state(p,8);assert(wl3_mo_value(WL3_MO_SHARED_TURNS)==1 && wl3_mo_value(WL3_MO_TWO_WAY_LOS)==1);
    wl3_mo_encode(p,4u|WL3_MO_BIT_LOCKED|8u);wl3_mo_receive_state(p,8);assert(wl3_mo_value(2)==1 && wl3_mo_lone_locked() && wl3_mo_party_skills()==1);
    p[2]=1;wl3_mo_receive_state(p,8);assert(remote_bits==(4u|WL3_MO_BIT_LOCKED|8u)); /* mod-options:1 state rejected */
    {unsigned char rc14[8]={'M','O',2,0x02,0,0,0,0};wl3_mo_receive_state(rc14,8);assert(remote_bits==(4u|WL3_MO_BIT_LOCKED|8u));} /* rc14's version 2 state rejected */
    {unsigned char rc15[8]={'M','O',3,0x80,0,0,0,0};wl3_mo_receive_state(rc15,8);assert(remote_bits==(4u|WL3_MO_BIT_LOCKED|8u));} /* rc15's version 3 state (its lock bit) rejected */
    {unsigned char rc22[8]={'M','O',4,0x80,0x01,0,0,0};wl3_mo_receive_state(rc22,8);assert(remote_bits==(4u|WL3_MO_BIT_LOCKED|8u));} /* rc22's version 4 state (its lock bit) rejected */
    wl3_mo_encode(p,TURNS_BIT);p[4]=4;wl3_mo_receive_state(p,8);assert(remote_bits==(4u|WL3_MO_BIT_LOCKED|8u)); /* a bit outside the layout rejected */
    wl3_mo_transport_forget();assert(wl3_mo_value(1)==0 && wl3_mo_value(2)==0 && !wl3_mo_lone_locked());
    /* Host with an incapable 2P guest (owner: 2P must get the QoL options): every host-side option still applies;
     * only the capability query reports the vanilla peer. */
    local_fixture=0;capable_fixture=0;assert(wl3_mo_value(1)==1 && wl3_mo_value(2)==1 && wl3_mo_value(0)==1 && wl3_mo_value(3)==1 && wl3_mo_value(4)==1);
    assert(wl3_mo_value(WL3_MO_TWO_WAY_LOS)==1);
    assert(wl3_mo_write(WL3_MO_RECOVER,1) && wl3_mo_value(WL3_MO_RECOVER)==1); /* host-side: an incapable guest doesn't change it */
    assert(wl3_mo_write(WL3_MO_SHARED_XP,1) && wl3_mo_value(WL3_MO_SHARED_XP)==1);
    assert(wl3_mo_write(WL3_MO_SHARED_XP,0));
    assert(!wl3_mo_peer_capable());capable_fixture=1;assert(wl3_mo_peer_capable());capable_fixture=0;
    /* Main menu/single player always uses local values, even after hosting/joining an incapable peer. */
    multiplayer_fixture=0;assert(wl3_mo_value(1)==1 && wl3_mo_value(2)==1);
    assert(wl3_mo_write(1,0));assert(wl3_mo_value(1)==0 && read_ini()==(1u|8u|16u|LOS_BIT|RECOVER_BIT));
    assert(wl3_mo_write(3,0));assert(wl3_mo_value(3)==0 && wl3_mo_party_skills()==0);
    campaign_available=0;campaign_in_game=0;assert(!wl3_mo_write(2,1)); /* Lone Wolf unavailable without the campaign carrier */
    /* Restore defaults (the tab's confirmation): outside a campaign an armed Lone Wolf is cleared; an unavailable option
     * keeps its ini value. */
    campaign_available=1;assert(wl3_mo_write(2,1) && wl3_mo_write(1,1) && wl3_mo_write(WL3_MO_SHARED_TURNS,1) && wl3_mo_write(WL3_MO_TWO_WAY_LOS,0));
    assert(read_ini()==(1u|2u|4u|16u|TURNS_BIT|RECOVER_BIT));
    turns_active=0;wl3_mo_restore_defaults();assert(read_ini()==((1u<<WL3_MO_PARTY)|TURNS_BIT|LOS_BIT) && !wl3_mo_lone_armed());
    turns_active=1;wl3_mo_restore_defaults();assert(read_ini()==((1u<<WL3_MO_PARTY)|LOS_BIT));
    /* In a loaded campaign Restore leaves its Lone Wolf alone, and an arm left in the ini with it. */
    assert(wl3_mo_write(2,1) && wl3_mo_lone_armed());campaign_in_game=1;campaign_lw=1;
    {int sets=campaign_sets;wl3_mo_restore_defaults();assert(campaign_sets==sets && campaign_lw==1 && read_ini()==((1u<<WL3_MO_LONE)|(1u<<WL3_MO_PARTY)|LOS_BIT));}
    assert(DeleteFileW(fixture));puts("PASS mod_options actual settings: 9 ini keys/defaults (RecoverAfterCombat and SharedXp off), availability by the provider's feature state, unavailable writes refused, restore defaults (an armed Lone Wolf cleared outside a campaign, a campaign's Lone Wolf untouched, unavailable options kept), campaign Lone Wolf (arm, turning on commits, locked refuses off), host sync with lock bit, guest read-only, v1/v2/v3/v4/undefined bits rejected, tick observers in order up to four, incapable 2P keeps host options + peer_capable, single-player local values");return 0;
}

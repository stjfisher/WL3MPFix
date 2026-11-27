/* t51 + t59: main-thread ini and session settings. No PlayerPrefs and no character writes here.
 * Evidence: t43's ini routing; UpdateCache.Update (ECFCF0) is a unique Unity frame callback.
 * The separate mod_options_3p feature owns registry registration; 2P uses public UNET APIs.
 * Lone Wolf is a CAMPAIGN property (mod_options_campaign.c, carried in the save); its ini key LoneWolf only arms
 * the next campaign without a marker (one shot, then cleared). */
#include "own_internal.h"
#include "ui_api.h"
#include "mod_options_api.h"
#include "../core/early.h"
#include <string.h>
static wl3_feature mod_options;
static void (*tick_original)(void *,const MethodInfo *);
static const MethodInfo *multiplayer_m;
static unsigned host_bits,remote_bits;
static int remote_known;
static DWORD next_ini,next_state;
static const wchar_t *const keys[WL3_MO_COUNT]={L"ShowSquadScreenOnLoad",L"FreeRespec",L"LoneWolf",L"PartyWideSkills",L"ExitWithoutGathering",
    L"SharedPlayerTurns",L"TwoWayLineOfSight",L"RecoverAfterCombat",L"SharedXp"};
static const wchar_t *const defaults[WL3_MO_COUNT]={L"0",L"0",L"0",L"1",L"0",L"0",L"1",L"0",L"0"};
static const wl3_feature *providers[WL3_MO_COUNT];
static int path(wchar_t p[MAX_PATH],int write) {
    DWORD n;
    if(wl3_local_path(p,L"WL3MPFix.ini") && (write || GetFileAttributesW(p)!=INVALID_FILE_ATTRIBUTES))return 1;
    n=GetModuleFileNameW(NULL,p,MAX_PATH);if(!n || n>=MAX_PATH)return 0;
    while(n && p[n-1]!=L'\\')--n;p[n]=0;
    return !wcscat_s(p,MAX_PATH,L"WL3MPFix.ini");
}
static unsigned read_ini(void) {
    wchar_t p[MAX_PATH],v[16];unsigned bits=0;int i,have=path(p,0);
    for(i=0;i<WL3_MO_COUNT;++i) {
        wcscpy_s(v,WL3_COUNT(v),defaults[i]);
        if(have)GetPrivateProfileStringW(L"WL3MPFix",keys[i],defaults[i],v,WL3_COUNT(v),p);
        if(!wcscmp(v,L"1"))bits|=1u<<i;
    }
    return bits;
}
static int multiplayer(void) {
    void *v=wl3_ui_unbox(wl3_ui_invoke(multiplayer_m,NULL,NULL));return v && *(bool *)v;
}
int wl3_mo_guest(void) {return wl3_feature_active(&mod_options) && multiplayer() && wl3_local_faction()!=0;}
int wl3_mo_ready(void) {return wl3_feature_active(&mod_options) && (!multiplayer() || wl3_mo_transport_ready());}
int wl3_mo_lone_armed(void) {return wl3_feature_active(&mod_options) && !wl3_mo_guest() && (host_bits&(1u<<WL3_MO_LONE))!=0;}
/* Host/single player bits: ini for the plain options, the loaded campaign for Lone Wolf. */
static unsigned local_bits(void) {
    unsigned b=host_bits&~(1u<<WL3_MO_LONE);int lw=wl3_mo_campaign_lw();
    if(lw>=WL3_MO_LW_ON)b|=(1u<<WL3_MO_LONE)|WL3_MO_BIT_LOCKED; /* turning it on commits the campaign */
    return b;
}
static unsigned bits_now(void) {return wl3_mo_guest()?(remote_known?remote_bits:0):local_bits();}
/* t59 (owner: "Why is two player untouched? This is a useful qol change"): every option applies in 2P too.
 * The host's own effects (free respec/retraining, Lone Wolf grants, book doubling, exits, its own prices) are
 * host-side and replicate through vanilla RPCs/events, so they apply whatever the guest runs. Guests only ever
 * see the host's bits, which only a capable (HELLO/ACK) modded host sends; guest-originated requests still go
 * through the capability-gated transport (wl3_mo_transport_request). This replaces t51-D3's "off with an
 * incapable peer" rule for Free Respec and Lone Wolf. */
int wl3_mo_value(int i) {
    if(i<0 || i>=WL3_MO_COUNT || !wl3_feature_active(&mod_options))return 0;
    return (bits_now()&(1u<<i))!=0;
}
/* Read-only for other features: 1 when every connected peer runs this mod with the same Mod Options wire
 * (2P: every guest acknowledged the HELLO / the host acknowledged ours; 3P: the registry transport; single
 * player: 1). Use it to gate anything that needs mod code on the other machine. */
int wl3_mo_peer_capable(void) {return wl3_mo_ready();}
void wl3_mo_provide(int i,const wl3_feature *feature) {if(wl3_mo_needs_provider(i))providers[i]=feature;}
/* The framework's own state, not a flag set in post-init: a feature it rolls back afterwards reads as unavailable. */
int wl3_mo_available(int i) {
    if(i<0 || i>=WL3_MO_COUNT)return 0;
    return !wl3_mo_needs_provider(i) || (providers[i] && wl3_feature_active(providers[i]));
}
int wl3_mo_lone_locked(void) {return wl3_feature_active(&mod_options) && (bits_now()&WL3_MO_BIT_LOCKED)!=0;}
/* mod_skill (weapon/armor modding) keeps its rc13 party-wide behaviour if this feature is unavailable. */
int wl3_mo_party_skills(void) {return wl3_feature_active(&mod_options)?wl3_mo_value(WL3_MO_PARTY):1;}
static int write_key(int i,int value) {
    wchar_t p[MAX_PATH];
    if(!path(p,1) || !WritePrivateProfileStringW(L"WL3MPFix",keys[i],value?L"1":L"0",p)) {
        wl3_log("mod_options: ini write failed (%lu)",GetLastError());return 0;
    }
    host_bits=read_ini();next_state=0;
    wl3_log("mod_options: option %d=%d saved to WL3MPFix.ini",i,value!=0);return 1;
}
int wl3_mo_write(int i,int value) {
    if(i<0 || i>=WL3_MO_COUNT || !wl3_feature_active(&mod_options) || wl3_mo_guest() || !wl3_mo_available(i))return 0;
    if(i==WL3_MO_LONE) {
        /* In a loaded campaign the toggle changes the campaign (saved with it). Outside one it arms the
         * next campaign that has no Lone Wolf marker yet. LOCKED campaigns refuse Off. */
        if(wl3_mo_campaign_in_game()) {int ok=wl3_mo_campaign_set(value!=0);next_state=0;return ok;}
        if(!wl3_mo_campaign_available())return 0;
    }
    return write_key(i,value);
}
void wl3_mo_restore_defaults(void) {
    int i;
    for(i=0;i<WL3_MO_COUNT;++i)if(i!=WL3_MO_LONE)(void)wl3_mo_write(i,!wcscmp(defaults[i],L"1"));
    if(!wl3_mo_campaign_in_game() && wl3_mo_lone_armed())(void)wl3_mo_write(WL3_MO_LONE,0);
}
/* Called by the campaign module when it adopts the armed value: one shot. */
void wl3_mo_disarm_lone(void) {if(host_bits&(1u<<WL3_MO_LONE))(void)write_key(WL3_MO_LONE,0);}
void wl3_mo_receive_state(const unsigned char *p,size_t n) {
    unsigned b;
    if(wl3_mo_guest() && wl3_mo_decode(p,n,&b)) {remote_bits=b;remote_known=1;}
}
void wl3_mo_transport_forget(void) {remote_bits=0;remote_known=0;}
static void (*tick_observers[WL3_MO_TICK_OBSERVERS])(void);
int wl3_mo_add_tick_observer(void (*observer)(void)) {
    size_t i;
    if(!observer)return 0;
    for(i=0;i<WL3_MO_TICK_OBSERVERS;++i)if(tick_observers[i]==observer)return 1;
    for(i=0;i<WL3_MO_TICK_OBSERVERS;++i)if(!tick_observers[i]){tick_observers[i]=observer;return 1;}
    return 0;
}
void wl3_mo_tick(void) {
    DWORD now=GetTickCount();unsigned char p[8];size_t o;
    if(!wl3_feature_active(&mod_options))return;
    wl3_mo_transport_tick();
    if(!multiplayer())wl3_mo_transport_forget();
    if(!next_ini || (int)(now-next_ini)>=0) {next_ini=now+500;host_bits=read_ini();}
    wl3_mo_campaign_tick();
    if(!wl3_mo_guest() && multiplayer() && (!next_state || (int)(now-next_state)>=0)) {
        unsigned b=0;int i;next_state=now+750;
        for(i=0;i<WL3_MO_COUNT;++i)if(wl3_mo_value(i))b|=1u<<i;
        if((b&(1u<<WL3_MO_LONE)) && wl3_mo_lone_locked())b|=WL3_MO_BIT_LOCKED;
        wl3_mo_encode(p,b);wl3_mo_transport_broadcast(p,sizeof(p));
    }
    wl3_mo_gameplay_tick();
    wl3_mo_ui_tick();
    for(o=0;o<WL3_MO_TICK_OBSERVERS && tick_observers[o];++o)tick_observers[o]();
}
static void tick_detour(void *self,const MethodInfo *m) {tick_original(self,m);wl3_mo_tick();}
static int post(void) {
    multiplayer_m=wl3_ui_method_rva(wl3_class("","NetworkUtils"),"get_IsMultiplayerGame",0x9475C0);
    host_bits=read_ini();
    /* t55 F10: the 2P public-UNET transport is optional; without it 2P sessions show "requires the mod on every player". */
    if(multiplayer_m && !wl3_mo_transport_init())wl3_log("mod_options: 2P capability transport unavailable; 3P and single player unaffected");
    return multiplayer_m!=NULL;
}
static const unsigned char tick_bytes[]={0x48,0x83,0xec,0x48,0x80,0x3d,0xb2,0x36,0xd1,0x02,0x00,0x0f,0x29,0x74,0x24,0x30,0x75,0x12,0x8b,0x0d,0xcc,0x99,0x62,0x02};
static const wl3_fixup tick_fixups[]={{6,11,WL3_RIP32}};
static const wl3_hook hooks[]={{{"UpdateCache$$Update (mod_options)",0xECFCF0,tick_bytes,NULL,sizeof(tick_bytes),tick_fixups,WL3_COUNT(tick_fixups)},11,(void *)tick_detour,&tick_original}};
static const wl3_offset_check offsets[]={
    {"UnityEngine.Networking","NetworkMessage","msgType",0x10},{"UnityEngine.Networking","NetworkMessage","conn",0x18},
    {"UnityEngine.Networking","NetworkMessage","reader",0x20},{"UnityEngine.Networking","NetworkReader","m_buf",0x10},
    {"UnityEngine.Networking","NetBuffer","m_Buffer",0x10},{"UnityEngine.Networking","NetBuffer","m_Pos",0x18},
    {"UnityEngine.Networking","NetworkConnection","connectionId",0x60},{"UnityEngine.Networking","ChannelBuffer","m_IsReliable",0x3C},
    {"UnityEngine.Networking","ChannelBuffer","m_IsBroken",0x3E}
};
static const char *const deps[]={"ui_api","own_runtime"};
static wl3_feature mod_options={"mod_options",0,NULL,0,hooks,WL3_COUNT(hooks),offsets,WL3_COUNT(offsets),post,deps,WL3_COUNT(deps),0,0};
WL3_REGISTER(mod_options);

/* mod_lock (t31-modding): the "someone is modding this item" lock works between the two guests.
 *
 * Vanilla (re/out/t31_modwin.c 1580-1660, t31_modui.c 1104-1190): while a mod window is open,
 * ModEquipmentWindow.UpdateEvent (RVA 0xC80070) publishes the network event
 * GlobalEventInfo_ModdingStatusChanged.Create(slot, isModding, moddingFaction = IsHost ? 0 : 1)
 * (RVA 0x1421140, only caller UpdateEvent +0x164). Every peer's GlobalEventListener.OnModdingStatusChanged
 * (RVA 0xB0E810) ignores the event when `(IsHost ? 0 : 1) == ModdingFaction` (disasm 0x180B0E86C..0x180B0E884:
 * IsHost, sete cl, cmp ecx,[rdi+20h], je return), i.e. "it is my own event"; otherwise it sets
 * localInventory.ModdingItem = Get(slot) (or null), which blocks equipping, modding and interacting with that
 * shared-inventory item (EquipmentAccepter/InventoryEquipmentSlot/InventoryWindow.IsItemEquipBlockedByMultiplayerModding,
 * ItemContextWindow.CanMod/CanInteractWithItem).
 * With two guests both publish 1 and both ignore 1, so guest A and guest B never see each other's lock
 * (player 2 parity gap, docs/3P_DESIGN.md "Third-player parity").
 *
 * Fix (3P only): the event carries the real local faction (0, 1 or 232), and a receiver ignores exactly its own
 * faction. When vanilla's binary test would drop another player's event (a guest receiving guest A's 1), the
 * value is presented to the original handler as 0 for that call and restored afterwards. Host/guest-A pairs
 * behave exactly as before. WL3_REQUIRES_3P: in MaxPlayers=2 nothing changes; the feature name is part of the
 * protocol fingerprint (the event now carries 232 for player 3). */
#include "../core/framework.h"
#include "../game/fields.h"
#include "../game/players.h"
#include "../core/early.h"
#include "mod_skill_api.h"
#include <stdbool.h>

#define ML_FACTION 0x20u /* GlobalEventInfo_ModdingStatusChanged.ModdingFaction */

typedef void *(*ml_create_fn)(int,bool,int,const MethodInfo *);
typedef void (*ml_recv_fn)(void *,void *,const MethodInfo *);
static wl3_feature mod_lock;
static ml_create_fn create_original;
static ml_recv_fn recv_original;
static volatile LONG debug_bypass; /* local-test A/B switch only */
static int enabled(void) {return wl3_feature_active(&mod_lock) && !debug_bypass;}
int wl3_mod_lock_debug_bypass(int bypass) {
    if(!wl3_local_test() || !wl3_settings()->debug_hooks)return -1;
    if(bypass>=0)InterlockedExchange(&debug_bypass,bypass!=0);
    return wl3_feature_active(&mod_lock)?(int)debug_bypass:-2;
}

static void *create_detour(int slot,bool modding,int faction,const MethodInfo *method) {
    int local=wl3_local_faction();
    if(enabled() && wl3_is_player_faction(local))faction=local;
    return create_original(slot,modding,faction,method);
}
static void recv_detour(void *self,void *event,const MethodInfo *method) {
    int local=wl3_local_faction(),from;
    if(!enabled() || !event || !wl3_is_player_faction(local)) {recv_original(self,event,method);return;}
    from=WL3_FIELD(int,event,ML_FACTION);
    if(from==local)return;                       /* own event: vanilla ignores it too */
    if(local!=WL3_FACTION_HOST && from==WL3_FACTION_GUEST_A) {
        /* Vanilla on a guest drops 1 as "mine"; on guest B it is guest A's lock. */
        WL3_FIELD(int,event,ML_FACTION)=WL3_FACTION_HOST;
        recv_original(self,event,method);
        WL3_FIELD(int,event,ML_FACTION)=from;
        return;
    }
    recv_original(self,event,method);
}
static int post(void) {
    wl3_log("mod_lock ready: modding locks carry the real player faction (0/1/232); guests see each other's lock");
    return 1;
}
/* hookgen (--min 14 --expect 22 / default): Create 0x1421140: mov [rsp+8],rbx / mov [rsp+10h],rsi / push rdi /
 * sub rsp,20h (15 stolen) + cmp byte [rip+27C5C72h],0 (verification only). OnModdingStatusChanged 0xB0E810:
 * push rdi / sub rsp,20h / cmp byte [rip+30D2934h],0 (RIP32 fixup, relocated) / mov rdi,rdx (16 stolen). */
static const unsigned char create_bytes[]={0x48,0x89,0x5c,0x24,0x08,0x48,0x89,0x74,0x24,0x10,0x57,0x48,0x83,0xec,0x20,0x80,0x3d,0x72,0x5c,0x7c,0x02,0x00};
static const unsigned char recv_bytes[]={0x40,0x57,0x48,0x83,0xec,0x20,0x80,0x3d,0x34,0x29,0x0d,0x03,0x00,0x48,0x8b,0xfa};
static const wl3_fixup recv_fixups[]={{8,13,WL3_RIP32}};
static const wl3_hook mod_lock_hooks[]={
    {{"GlobalEventInfo_ModdingStatusChanged.Create",0x1421140,create_bytes,NULL,sizeof(create_bytes),NULL,0},15,(void *)create_detour,&create_original},
    {{"GlobalEventListener.OnModdingStatusChanged",0xB0E810,recv_bytes,NULL,sizeof(recv_bytes),recv_fixups,WL3_COUNT(recv_fixups)},16,(void *)recv_detour,&recv_original},
};
static const wl3_offset_check mod_lock_offsets[]={{"","GlobalEventInfo_ModdingStatusChanged","ModdingFaction",ML_FACTION}};
static const char *const deps[]={"identity_api"};
static wl3_feature mod_lock={"mod_lock",WL3_REQUIRES_3P,NULL,0,mod_lock_hooks,WL3_COUNT(mod_lock_hooks),
    mod_lock_offsets,WL3_COUNT(mod_lock_offsets),post,deps,WL3_COUNT(deps),0,0};
WL3_REGISTER(mod_lock);

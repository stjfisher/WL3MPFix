/* t61-loot-doc loot_share: two players can loot two different containers at the same time (owner report 8,
 * field test 8: "Two players can't open loot containers at the same time? (different containers, not the same
 * one) Shows the animation but nothing pops up on one").
 *
 * Evidence (re/out/t61_loot1..7.c, disassembly in agents/t61-loot-doc/REPORT.md):
 *  - Every interaction is decided on the HOST: AIAction_Interact.Update (0xEB4960) calls Interactable.Interact only
 *    when NetworkUtils.IsServer; the PC's interact animation (AIAction_Interact.Activate 0xEB4680) has already
 *    played on every peer by then ("shows the animation").
 *  - M1, vanilla multiplayer gate: InteractableLootable.OnServerExecuteInteraction (0xC61750) refuses the loot when
 *    ANY Game.pcs entry has Pc.lootableAboutToBeLooted (+0x3B8) set (loop 0x180C619A0..0x180C619F8). Pc.TryToLoot
 *    (0x7FF330) sets that field for 1.0 s real time (<TryToLoot>b__171_0 clears it). The refusal is
 *    FailedToInteract on the host only, so a guest sees nothing. Two players whose loots reach the host within 1 s
 *    of each other: one gets no window.
 *  - M2, vanilla area claim: LootWindow.OpenWindowAtLootable (0xA4F220) opens a loot bag together with every
 *    non-busy loot bag within 30 u (FindLootablesInRange 0xA4C440, IsLootableWithinRange sqrMagnitude <= 900) and
 *    publishes GlobalEventInfo_LootableShowUI(looter) for each, which sets InteractableLootable.lootingMob (+0xF0)
 *    on every peer (OnShowUI 0xC61C50). Another player's click on any of those corpses is refused by
 *    OnClientCanInteract (0xC60C50, lootingMob must be null) until the first looter closes the window
 *    (OnCanvasDisable -> NotifyLootablesOfHidingUI 0xA4DD50 -> OnHideUI clears lootingMob).
 *  - No mod feature touches looting (grep of mod/src); vanilla 2P has the same two rules. 3P makes them more
 *    likely (three looters).
 *
 * Fix (two- and three-player sessions; DECISIONS t61-loot-doc-D2..D4, D9):
 *  - The container a player clicked is exclusively theirs until they close the window (vanilla lootingMob rule).
 *  - Corpses that only joined a window as extra tabs (area claim) yield to another player's click: the host lets
 *    the click through (OnClientCanInteract hook), clears the tab claim and tells the tab holder's peer to drop that
 *    tab (0x7EA5, loot_heal_net.c) before vanilla OnServerExecuteInteraction claims it for the clicker.
 *  - The host never lets an area claim (LootableShowUI) overwrite another player's claim; the publisher's peer is
 *    told to drop that tab instead. This replaces what M1 protected (area claims racing a click), so M1 is removed:
 *    WL3_CALL at 0x180C619E7 makes the gate's op_Inequality(pc.lootableAboutToBeLooted, null) read false.
 *  - The tab holder's peer removes the lootable from LootWindow.lootablesInRange (a new compacted array, so its
 *    later close never publishes LootableHideUI for a container someone else now holds) and from the selector
 *    buttons (vanilla SelectNewLootableOrClose for the shown tab, InitPortraitsForLootables + UpdateLootableButtons
 *    for another tab).
 *  - Peer readiness (D9): a guest's window is only ever changed through the drop message, so every rule that needs
 *    it applies only with a ready guest (3P: always; 2P: t51's mod-options capability). With a vanilla 2P guest the
 *    host keeps the 1 s gate, never takes the guest's tabs and never refuses the guest's area claims; it still lets
 *    the guest take the host's own tabs and refuses its own area claims over the guest's (both host-local).
 *  - A container that is Unity-destroyed or has no inventory is refused before any base-game call.
 *    InteractableLootable.OnDestroy (0xC60F90) clears inventory (+0xD8) and the original OnClientCanInteract reads
 *    it (0x180C60E19) before any destroyed test, so it throws; AIAction_Interact.Update (0xEB4960) then retries every
 *    frame on the host until the PC gets a new order, and each throw skips the rest of that frame's mob updates.
 *    The take rule must not run first: clearing lootingMob removes the base game's refusal of a held container.
 * Failure: any byte/offset/method mismatch leaves the feature uninstalled (vanilla). Protocol token loot-claim:1.
 * Feature flags 0 (also MaxPlayers=2); the 3P transport is loot_heal_3p, the 2P one loot_heal_2p. */
#include "../core/framework.h"
#include "../game/fields.h"
#include "loot_heal_net.h"
#include "../game/players.h"
#include "ui_api.h"
#include "loot_logic.h"
#include <stdarg.h>
#include <stdbool.h>
#include <stdio.h>
#include <string.h>

#define LOOTING_MOB 0xF0u        /* InteractableLootable.lootingMob (dump.cs TypeDefIndex 12989) */
#define LOOT_INVENTORY 0xD8u     /* InteractableLootable.inventory */
#define SHOWUI_MOB 0x20u         /* GlobalEventInfo_LootableShowUI.Mob */
#define WIN_ACTIVE 0x130u        /* LootWindow.activeObjects (List<LootableSelectorButton>) */
#define WIN_LOOTABLES 0x158u     /* LootWindow.lootablesInRange (InteractableLootable[]) */
#define WIN_INVENTORY 0x160u     /* LootWindow.lootInventory */
#define PC_PENDING_LOOT 0x3B8u   /* Pc.lootableAboutToBeLooted (the M1 gate's field) */

static wl3_feature loot_share;
typedef bool (*can_fn)(void *,void *,const MethodInfo *);
typedef void (*exec_fn)(void *,void *,int32_t,uint64_t,const MethodInfo *);
typedef void (*showui_fn)(void *,void *,const MethodInfo *);
typedef bool (*neq_fn)(void *,void *,const MethodInfo *);
static can_fn can_original;
static exec_fn exec_original;
static showui_fn showui_original;
static neq_fn object_neq;               /* UnityEngine.Object.op_Inequality 0x25452E0 (vanilla calls it with NULL MethodInfo) */
static wl3_loot_primaries primaries;    /* host: each PC's newest explicit claim */
static wl3_loot_seen logged_dead;
static volatile LONG bypass;            /* local-test A/B switch (loot_debugcmd); 0 = fix active */
static Il2CppClass *window_class,*lootable_class;
static const MethodInfo *find_object_m,*find_all_m,*is_open_m,*lootable_for_m,*button_for_m,*release_m,*update_buttons_m,*select_new_m,*hide_m,*uid_m,*init_portraits_m;
static const MethodInfo *netid_m;
static const void *(*class_type)(Il2CppClass *);
static void *(*type_object)(const void *);
static uintptr_t (*array_length)(void *);
static unsigned logs;

static int on(void) {return wl3_feature_active(&loot_share) && !bypass;}
static int host(void) {return wl3_local_faction()==0;}
static void *holder_of(void *lootable) {return lootable?WL3_FIELD(void *,lootable,LOOTING_MOB):NULL;}
static int alive(void *o) {return o && object_neq && object_neq(o,NULL,NULL);}
static int faction_of(void *mob) {int f;if(!mob)return -1;f=WL3_FIELD(int,mob,WL3_MOB_FACTION);return wl3_is_player_faction(f)?f:-1;}
static uint32_t net_of(void *mob) {void *v=netid_m && alive(mob)?wl3_ui_unbox(wl3_ui_invoke(netid_m,mob,NULL)):NULL;return v?*(uint32_t *)v:0u;}
static void note(const char *fmt,...);
void wl3_loot_share_set_bypass(int on_) {InterlockedExchange(&bypass,on_?1:0);wl3_log("loot_share %s (local-test switch)",on_?"BYPASSED: vanilla rules":"enforced");}
int wl3_loot_share_bypassed(void) {return bypass!=0;}
int wl3_loot_share_is_primary(void *lootable,void *pc) {return wl3_loot_primary_is(&primaries,lootable,pc);}

static void uid_text(void *lootable,char *out,size_t n) {
    void *s=NULL;out[0]=0;
    if(lootable && uid_m && wl3_ui_invoke_checked(uid_m,lootable,NULL,&s) && s)wl3_ui_utf8(s,out,n);
}
static void note(const char *fmt,...) {
    char text[600];va_list ap;
    if(logs>=400)return;++logs;
    va_start(ap,fmt);_vsnprintf_s(text,sizeof(text),_TRUNCATE,fmt,ap);va_end(ap);
    wl3_log("loot_share %s",text);
}
/* The peer of faction f can be told to drop a tab: the host itself, or a guest whose peer runs this feature
 * (3P: always; 2P: t51 capability, see loot_heal_net.c). A vanilla 2P guest's window is never touched. */
static int peer_full(int f) {return f==0 || (f>0 && wl3_lh_peer_ready(f));}
/* The M1 gate would refuse right now (vanilla rule still active because a guest is not ready). */
static int m1_pending(void) {
    void *pcs=wl3_ui_get(wl3_ui_singleton("","Game"),"pcs");int i,n=wl3_ui_count(pcs);
    for(i=0;i<n && i<64;++i){void *pc=wl3_ui_item(pcs,i),*pending=pc?WL3_FIELD(void *,pc,PC_PENDING_LOOT):NULL;if(pending && alive(pending))return 1;}
    return 0;
}
/* The holder's claim may be taken by the clicker: another player's area-tab claim (not their explicit click), on a
 * peer that can be told to drop it, and not while the vanilla 1 s gate would refuse the clicker anyway. */
static int stealable(void *lootable,void *holder,void *clicker) {
    int hf,cf;
    if(!holder || !clicker || holder==clicker || !alive(holder))return 0;
    hf=faction_of(holder);cf=faction_of(clicker);
    if(!wl3_loot_steal_allowed(hf,cf,wl3_loot_primary_is(&primaries,lootable,holder)))return 0;   /* cheap pre-filter */
    {int all=wl3_lh_all_ready();
     return wl3_loot_take_allowed(hf,cf,0,peer_full(hf),all,all?0:m1_pending());}
}

/* ---- claimant side: remove one lootable from the open loot window ---------------------------------------- */
/* The loot window that lists `target_lootable` (host) or the lootable with UniqueId `uid` (client). Searched with
 * Resources.FindObjectsOfTypeAll, not FindObjectOfType + IsOpen: a window opened for the first time defers its show
 * by 0.2 s (LootWindow.DoShow firstSpawn) while OpenWindowAtLootable has already filled lootablesInRange and
 * published the tab claims, so a drop can arrive while the window is still inactive (2P live run 20261017-203358).
 * A closed window has lootablesInRange == null (OnCanvasDisable) and never matches. */
static void *window_listing(void *target_lootable,const char *uid,void **found) {
    void *args[1],*all,*hit=NULL;uint32_t root;uintptr_t k,m,n,i;
    *found=NULL;
    if(!find_all_m || !class_type || !type_object || !window_class)return NULL;
    args[0]=type_object(class_type(window_class));
    all=wl3_ui_invoke(find_all_m,NULL,args);if(!all)return NULL;
    root=wl3_gc_handle(all,0);m=array_length(all);
    for(k=0;k<m && k<16 && !hit;++k) {
        void *w=((void **)((char *)all+32))[k],*arr=w?WL3_FIELD(void *,w,WIN_LOOTABLES):NULL;
        n=arr?array_length(arr):0;
        for(i=0;i<n && i<4096 && !hit;++i){
            void *e=((void **)((char *)arr+32))[i];char text[WL3_LOOT_UID_MAX+1];
            if(!e)continue;
            if(target_lootable){if(e==target_lootable){hit=w;*found=e;}continue;}
            uid_text(e,text,sizeof(text));if(uid && text[0] && !strcmp(text,uid)){hit=w;*found=e;}
        }
    }
    wl3_gc_free(root);
    return hit;
}
static int compact_without(void *window,void *target) {
    void *arr=WL3_FIELD(void *,window,WIN_LOOTABLES),*copy;uintptr_t n,i,k=0;
    if(!arr)return 0;n=array_length(arr);
    if(n==0 || n>4096)return 0;
    copy=wl3_array_new(lootable_class,n-1);if(!copy)return 0;
    for(i=0;i<n;++i){void *e=((void **)((char *)arr+32))[i];if(e==target)continue;if(k>=n-1)return 0;
        wl3_store_reference(copy,&((void **)((char *)copy+32))[k],e);++k;}
    if(k!=n-1)return 0;
    return wl3_store_reference(window,(void **)((char *)window+WIN_LOOTABLES),copy);
}
/* Returns 1 when the lootable was listed and removed. */
static int drop_from_window(void *target_lootable,const char *uid) {
    void *target=NULL,*current=NULL,*buttons,*button=NULL,*args[1];int count;bool yes=true;
    void *window=window_listing(target_lootable,uid,&target);
    if(!window || !target)return 0;
    args[0]=WL3_FIELD(void *,window,WIN_INVENTORY);
    if(args[0])wl3_ui_invoke_checked(lootable_for_m,window,args,&current);
    buttons=WL3_FIELD(void *,window,WIN_ACTIVE);count=buttons?wl3_ui_count(buttons):0;
    if(current==target) {
        /* Vanilla SelectNewLootableOrClose: removes the current tab's button and shows another tab, or hides the
         * window when fewer than two tabs remain. With >=2 it needs the lootable still listed to find the button. */
        if(count>=2) {
            if(!wl3_ui_invoke_checked(select_new_m,window,NULL,NULL)){compact_without(window,target);args[0]=&yes;wl3_ui_invoke_checked(hide_m,window,args,NULL);}
            else compact_without(window,target);
        } else {
            compact_without(window,target);
            if(!wl3_ui_invoke_checked(select_new_m,window,NULL,NULL)){args[0]=&yes;wl3_ui_invoke_checked(hide_m,window,args,NULL);}
        }
        note("tab dropped (current) uid=%s tabs_before=%d",uid?uid:"local",count);
        return 1;
    }
    /* Another tab: rebuild the selector buttons from the compacted list with vanilla InitPortraitsForLootables
     * (ReleaseAllObjects, one button per non-empty lootable, button row shown only for two or more), then restore
     * the current tab's highlight. Fallback: release just that button. */
    if(compact_without(window,target) && wl3_ui_invoke_checked(init_portraits_m,window,NULL,NULL)) {
        wl3_ui_invoke_checked(update_buttons_m,window,NULL,NULL);
        note("tab dropped uid=%s buttons=%d->%d",uid?uid:"local",count,buttons?wl3_ui_count(WL3_FIELD(void *,window,WIN_ACTIVE)):-1);
        return 1;
    }
    args[0]=target;
    if(wl3_ui_invoke_checked(button_for_m,window,args,&button) && button) {
        args[0]=button;
        if(wl3_ui_invoke_checked(release_m,window,args,NULL))wl3_ui_call(buttons,"Remove",1,args);
    }
    compact_without(window,target);
    wl3_ui_invoke_checked(update_buttons_m,window,NULL,NULL);
    note("tab dropped uid=%s button=%s tabs_before=%d (fallback)",uid?uid:"local",button?"removed":"none",count);
    return 1;
}
/* Host: tell the peer of `faction` to drop `lootable` from its loot window. */
static void drop_on(int faction,void *lootable) {
    char uid[WL3_LOOT_UID_MAX+1];unsigned char wire[WL3_LOOT_DROP_HEADER+WL3_LOOT_UID_MAX];size_t n;int sent;
    if(faction==0){drop_from_window(lootable,NULL);return;}
    uid_text(lootable,uid,sizeof(uid));
    n=wl3_loot_drop_encode(faction,uid,wire,sizeof(wire));
    if(!n){note("drop not sent faction=%d uid=%s reason=encode",faction,uid);return;}
    sent=wl3_lh_send_drop(faction,wire,n);
    note("drop sent faction=%d uid=%s ok=%d mode=%d",faction,uid,sent,wl3_lh_mode());
}
/* Client: the transport (loot_heal_net.c) already authenticated the host as the sender. */
static void on_drop(const unsigned char *p,size_t n) {
    int target;char uid[WL3_LOOT_UID_MAX+1];
    if(!wl3_feature_active(&loot_share) || host())return;
    if(!wl3_loot_drop_decode(p,n,&target,uid,sizeof(uid))){note("drop refused reason=malformed bytes=%zu",n);return;}
    if(target!=wl3_local_faction())return;
    if(!drop_from_window(NULL,uid))note("drop ignored uid=%s reason=not-in-open-window",uid);
}

static void note_dead(void *lootable,void *clicker) {
    char uid[WL3_LOOT_UID_MAX+1],looter[16];void *holder=holder_of(lootable);
    uid_text(lootable,uid,sizeof(uid));
    if(holder)_snprintf_s(looter,sizeof(looter),_TRUNCATE,"%d",faction_of(holder));else strcpy_s(looter,sizeof(looter),"none");
    note("refused dead container uid=%s alive=%d inventory=%d clicker=%d net=%u looter=%s local=%d",uid,alive(lootable),
        WL3_FIELD(void *,lootable,LOOT_INVENTORY)!=NULL,faction_of(clicker),net_of(clicker),looter,wl3_local_faction());
}

/* ---- host hooks --------------------------------------------------------------------------------------- */
static bool can_detour(void *self,void *mob,const MethodInfo *m) {
    void *holder;bool r;
    if(on() && self && wl3_loot_guard_refuses(alive(self),WL3_FIELD(void *,self,LOOT_INVENTORY)!=NULL)) {
        if(wl3_loot_seen_first(&logged_dead,self))note_dead(self,mob);
        return false;
    }
    if(!on() || !host() || !self || !(holder=holder_of(self)) || !stealable(self,holder,mob))return can_original(self,mob,m);
    /* Evaluate every other vanilla condition as if the tab claim were absent; the claim itself is cleared in
     * OnServerExecuteInteraction, after the interaction really starts. */
    wl3_store_reference(self,(void **)((char *)self+LOOTING_MOB),NULL);
    r=can_original(self,mob,m);
    wl3_store_reference(self,(void **)((char *)self+LOOTING_MOB),holder);
    return r;
}
static void exec_detour(void *self,void *mob,int32_t type,uint64_t uid,const MethodInfo *m) {
    void *holder=NULL;int stole=0;
    if(on() && host() && self && (holder=holder_of(self))!=NULL && stealable(self,holder,mob)) {
        drop_on(faction_of(holder),self);
        wl3_store_reference(self,(void **)((char *)self+LOOTING_MOB),NULL);
        stole=1;
    }
    exec_original(self,mob,type,uid,m);
    if(wl3_feature_active(&loot_share) && host() && self && mob && holder_of(self)==mob) {
        char text[WL3_LOOT_UID_MAX+1];
        wl3_loot_primary_set(&primaries,self,mob);
        uid_text(self,text,sizeof(text));
        note("claim uid=%s faction=%d%s",text,faction_of(mob),stole?" (taken from another player's tab)":"");
    } else if(stole && wl3_feature_active(&loot_share)) note("tab taken but vanilla refused the loot (faction=%d)",faction_of(mob));
}
static void showui_detour(void *self,void *event,const MethodInfo *m) {
    void *holder,*publisher;
    if(on() && host() && self && event && (holder=holder_of(self))!=NULL && (publisher=WL3_FIELD(void *,event,SHOWUI_MOB))!=NULL &&
       holder!=publisher && alive(holder) && wl3_loot_area_refused(faction_of(holder),faction_of(publisher),peer_full(faction_of(publisher)))) {
        char text[WL3_LOOT_UID_MAX+1];uid_text(self,text,sizeof(text));
        note("area claim refused uid=%s holder=%d publisher=%d",text,faction_of(holder),faction_of(publisher));
        drop_on(faction_of(publisher),self);
        return;
    }
    showui_original(self,event,m);
}
/* M1: the gate loop's op_Inequality(pc.lootableAboutToBeLooted, null) (call 0x180C619E7). */
static bool gate_call(void *pending,void *null_object,const MethodInfo *m) {
    if(on() && wl3_lh_all_ready())return false;
    return object_neq(pending,null_object,m);
}

static const unsigned char can_bytes[]={0x48,0x89,0x5c,0x24,0x08,0x48,0x89,0x74,0x24,0x10,0x57,0x48,0x83,0xec,0x20,0x80,0x3d,0xcb,0x12,0xf8,0x02,0x00,0x48,0x8b};
static const unsigned char exec_bytes[]={0x41,0x56,0x41,0x57,0x48,0x83,0xec,0x38,0x80,0x3d,0xd3,0x07,0xf8,0x02,0x00,0x4c,0x8b,0xf2,0x4c,0x8b,0xf9};
static const unsigned char showui_bytes[]={0x40,0x53,0x48,0x83,0xec,0x20,0x48,0x8b,0xd9,0x48,0x85,0xd2,0x74,0x22,0x48,0x8b,0x52,0x20};
static const unsigned char gate_bytes[]={0xe8,0xf4,0x38,0x8e,0x01,0x84,0xc0,0x75,0x08,0xff,0xc3,0x3b,0xde,0x7c,0xaa,0xeb,0x03,0x45,0x32,0xe4};
static const wl3_fixup gate_fix[]={{1,5,WL3_REL32},{8,9,WL3_REL8},{14,15,WL3_REL8},{16,17,WL3_REL8}};
static const wl3_hook hooks[]={
    {{"InteractableLootable$$OnClientCanInteract",0xC60C50,can_bytes,NULL,sizeof(can_bytes),NULL,0},15,(void *)can_detour,&can_original},
    {{"InteractableLootable$$OnServerExecuteInteraction",0xC61750,exec_bytes,NULL,sizeof(exec_bytes),NULL,0},8,(void *)exec_detour,&exec_original},
    {{"InteractableLootable$$OnShowUI",0xC61C50,showui_bytes,NULL,sizeof(showui_bytes),NULL,0},6,(void *)showui_detour,&showui_original}
};
static const wl3_patch patches[]={
    {{"InteractableLootable.OnServerExecuteInteraction: MP pending-loot gate",0xC619E7,gate_bytes,NULL,sizeof(gate_bytes),gate_fix,WL3_COUNT(gate_fix)},0,5,WL3_CALL,NULL,0,(void *)gate_call}
};
static const wl3_offset_check offsets[]={
    {"","InteractableLootable","lootingMob",LOOTING_MOB},{"","InteractableLootable","inventory",LOOT_INVENTORY},
    {"","Mob","faction",WL3_MOB_FACTION},{"","GlobalEventInfo_LootableShowUI","Mob",SHOWUI_MOB},
    {"InXile.UI.WL3","LootWindow","activeObjects",WIN_ACTIVE},{"InXile.UI.WL3","LootWindow","lootablesInRange",WIN_LOOTABLES},
    {"InXile.UI.WL3","LootWindow","lootInventory",WIN_INVENTORY},{"","Pc","lootableAboutToBeLooted",PC_PENDING_LOOT}
};
static int post(void) {
    object_neq=(neq_fn)wl3_rva(0x25452E0);
    class_type=(const void *(*)(Il2CppClass *))wl3_il2cpp_export("il2cpp_class_get_type");
    type_object=(void *(*)(const void *))wl3_il2cpp_export("il2cpp_type_get_object");
    array_length=(uintptr_t (*)(void *))wl3_il2cpp_export("il2cpp_array_length");
    window_class=wl3_class("InXile.UI.WL3","LootWindow");lootable_class=wl3_class("","InteractableLootable");
    find_object_m=wl3_ui_method_rva(wl3_class("UnityEngine","Object"),"FindObjectOfType",0x2543FB0);
    find_all_m=wl3_ui_method_rva(wl3_class("UnityEngine","Resources"),"FindObjectsOfTypeAll",0x2486C10);
    is_open_m=wl3_ui_method_rva(window_class,"IsOpen",0xA4DCF0);
    lootable_for_m=wl3_ui_method_rva(window_class,"GetLootableForInventory",0xA4CBC0);
    button_for_m=wl3_ui_method_rva(window_class,"GetButtonForLootable",0xA4C7F0);
    release_m=wl3_ui_method_rva(window_class,"ReleaseObject",0xA4F5F0);
    update_buttons_m=wl3_ui_method_rva(window_class,"UpdateLootableButtons",0xA50EA0);
    select_new_m=wl3_ui_method_rva(window_class,"SelectNewLootableOrClose",0xA4FF30);
    init_portraits_m=wl3_ui_method_rva(window_class,"InitPortraitsForLootables",0xA4D5D0);
    hide_m=wl3_method(wl3_class("InXile.UI.WL3","Window"),"Hide",1);
    uid_m=wl3_ui_method_rva(wl3_class("","Interactable"),"get_UniqueId",0xC6B5A0);
    netid_m=wl3_method(wl3_class("UnityEngine.Networking","NetworkBehaviour"),"get_netId",0);
    if(!class_type || !type_object || !array_length || !window_class || !lootable_class || !find_object_m || !find_all_m || !is_open_m || !lootable_for_m ||
       !button_for_m || !release_m || !update_buttons_m || !select_new_m || !hide_m || !uid_m || !init_portraits_m) {
        wl3_log("loot_share post_init FAIL: method lookup (find=%p open=%p for=%p button=%p release=%p update=%p select=%p hide=%p uid=%p)",
            (void *)find_object_m,(void *)is_open_m,(void *)lootable_for_m,(void *)button_for_m,(void *)release_m,(void *)update_buttons_m,
            (void *)select_new_m,(void *)hide_m,(void *)uid_m);
        return 0;
    }
    wl3_loot_primary_clear(&primaries);
    wl3_lh_bind_drop(on_drop);
    return 1;
}
static const char *const deps[]={"ui_api"};
static wl3_feature loot_share={"loot_share",0,patches,WL3_COUNT(patches),hooks,WL3_COUNT(hooks),offsets,WL3_COUNT(offsets),post,deps,WL3_COUNT(deps),0,0};
WL3_REGISTER(loot_share);

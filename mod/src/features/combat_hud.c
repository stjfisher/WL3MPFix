/* combat_hud (t60-combat-hud, field test 8 items 7 and 9). MaxPlayers 2 and 3 (flags 0), no wire change.
 *
 * (1) The turn banner of a spectator (item 7: "'Enemy Turn' displaying during P2 turn in combat. Looks like it stops
 * updating after your char dies").
 *   - The banner players see during a fight is InXile.UI.WL3.CombatTurnStartedElement: it fades in at every turn
 *     start and then stays at the top ("CombatTurnBannerMoveUp"). OnCombatTurnStarted (0xF54210) copies the turn's
 *     faction and hostility into the element (+0x6C, +0x70) and StartNextTurn -> RefreshBannerData (0xF546F0; t10/t20
 *     ui_presentation hook: player names and colours) paints label and background (re/out/t20_banner.c,
 *     t20_cursor.c:1853-2006). The PC/gamepad variant InXile.UI.WL3.CombatTurnBannerElement is repainted by
 *     PopulateData (0xF53A80). Live (run 20261017-175314-667920) only CombatTurnStartedElement was active.
 *   - EventInfo_CombatTurnStarted is published by CombatZone.RpcSelectNextGroup (0x10BC130) only on a peer whose
 *     faction is in factionsInCombat (vanilla's inlined IsLocalPlayerInCombat, re/out/cmb_turn1.c:1586-1730; in 3P
 *     the RPC_LOCAL gate in combat_turnflow.c keeps that rule).
 *   - A player whose characters in the fight are all down can leave the turn order: the WIPE gate (combat_turnflow, in
 *     every player count) removes a faction once its characters in the fight are all Incapacitated. From then on that
 *     peer's banner keeps the last turn it saw. Field test 8 (15:18 fight, host log): Ajax downed at the start of
 *     round 4 and 6, faction 0 removed, the host's banner stayed on the NPC turn ("Enemy Turn") through P2's turns.
 *   - Fix: this feature owns the RpcSelectNextGroup entry hook (moved from combat_aplog, whose group log it still
 *     calls). After the original ran, on a peer whose faction is NOT in the order but whose own selected character
 *     belongs to this fight, it repaints the banners as a participant's OnCombatTurnStarted would: the active
 *     CombatTurnStartedElement gets the turn's faction and hostility and RefreshBannerData (label and colour, no
 *     fade animation); an active CombatTurnBannerElement gets PopulateData(turn, hostility). "hate" is computed the way RpcSelectNextGroup does it for participants: the first NPC
 *     of the zone whose currentFaction is the turn's faction, HatesParty(). No event is published (no script, End Turn
 *     or camera side effects), no game state is written.
 *
 * (2) The combat-end NullReferenceException in the downed marker.
 *   - All three session-8 peers threw NullReferenceException in OverheadDownedIndicator.OnCombatEnded inside
 *     CombatZone.InvokeRpcRpcEndCombat at the end of the 16:09 fight (also sessions 5 and 6).
 *   - Cause, vanilla: OnCombatEnded shares its body with HideNumber (0xB20060): "if (vfxToDisplay) vfx.UpdateCounter".
 *     SetDownedStage(value < 1) (0xB205C0) destroys the downed VFX, sets vfx = null and shows the incapacitated VFX as
 *     vfxToDisplay (re/out/t60_downed.c), so every fight that ends with an incapacitated character's marker throws.
 *   - The throw is the body's last act (the null test at 0xB200C2 jumps to the raise at 0xB200DD). EventManager's
 *     handler loop CustomDelegate.InvokeHandlers<object> (0x13C70C0) catches it, logs it and calls the next handler,
 *     and CombatZone.RpcEndCombat (0x10BB9B0) goes on after the publish (waitingToEndCombat = true, end sound). So the
 *     skip below only keeps the exception out of the log.
 *   - Fix: skip that body exactly when vfxToDisplay is set and vfx is null (wl3_combat_downed_end_skip). Otherwise the
 *     original runs unchanged.
 *
 * (3) End Turn left showing after a fight by a character who was downed at its end (item 9: "end turn still showing in
 * downright after combat"; found by t65 in 2P and single player).
 *   - EndTurnButtonContainerElement.OnCombatEnded (0xB7FD30) updates End Turn's visibility at the end of the frame
 *     (UpdateEndTurnButtonVisibility 0xB818A0), which asks IsInCombat.
 *   - EndTurnButtonContainerElement.IsInCombat (RVA 0xB7F280, 1 alias; its 8 callers are all in that class:
 *     UpdateEndTurnButtonVisibility, ShouldShowEndTurnButton/Keybind, CanEndTurn, IsInCombatAndIsLocalPlayersTurn,
 *     PopulateData, CanToggleGroupMode, OnReloadClicked) returns get_isInCombat() || selectedPc.combatZone != null
 *     (re/out/t60_endturn.c:476). Mob.get_isInCombat (0x836F30) is inCombat && combatZone != null, so the result is
 *     simply "the selected character still holds a combat zone". A character down at the end of a fight gets up still
 *     holding the ended zone, and End Turn stayed visible until another selection (t65: 2P host and SP, >= 30 s).
 *   - Fix (UI only): after the original, a true result is turned false when that zone itself is no longer in combat
 *     (CombatZone.inCombat +0x4A, cleared by RpcEndCombat on every peer before the CombatEnded publish). The stale
 *     field is not touched (gameplay state). During a fight the zone is in combat on every peer, so nothing changes.
 *
 * Failure behaviour: byte or offset mismatch -> the feature stays off (vanilla). Unresolved banner methods -> only (1)
 * is off (logged). Managed calls are exception-checked. */
#include "../core/framework.h"
#include "../core/il2cpp.h"
#include "../game/players.h"
#include "ui_api.h"
#include "combat_endlog_api.h"
#include "combat_phase_api.h"
#include <stdbool.h>
#include <string.h>

#define F(t,p,o) (*(t *)((unsigned char *)(p)+(o)))
#define ZONE_NPCS 0x58u            /* CombatZone.<npcs>k__BackingField */
#define ZONE_FACTIONS 0x98u        /* CombatZone.factionsInCombat */
#define MOB_ZONE 0x88u             /* Mob.combatZone */
#define MOB_FACTION 0x164u         /* Mob.faction */
#define INPUT_SELECTED 0x58u       /* InputManager.currentSelectedPc */
#define DOWNED_VFX_SHOWN 0x40u     /* OverheadDownedIndicator.vfxToDisplay */
#define DOWNED_VFX 0x48u           /* OverheadDownedIndicator.vfx */
#define TEMPLATE_FACTION 0x20u     /* FactionTemplate.faction */
#define ZONE_IN_COMBAT 0x4Au       /* CombatZone.inCombat */
#define STARTED_FACTION 0x6Cu      /* CombatTurnStartedElement.currentFaction */
#define STARTED_HATES 0x70u        /* CombatTurnStartedElement.doesCurrentFactionHateParty */

void wl3_combat_aplog_group(void *zone,int incoming,bool first);
bool wl3_combat_spectator_banner(int local,bool local_in_order,int selected_owner,bool selected_in_zone);
bool wl3_combat_downed_end_skip(bool vfx_to_display,bool vfx);

static wl3_feature combat_hud;
static void (*select_original)(void *,int,bool,const MethodInfo *);
static void (*downed_end_original)(void *,void *,void *);
static bool (*endturn_combat_original)(void *,const MethodInfo *);
bool wl3_combat_endturn_in_combat(bool original,bool selected_has_zone,bool zone_in_combat);
static const MethodInfo *populate_m,*refresh_m,*current_faction_m,*find_all_m,*started_turn_m;
static Il2CppClass *banner_class,*started_class;
static const void *(*class_type)(Il2CppClass *);
static void *(*type_object)(const void *);
static int banner_ready;
static void *last_spectated_zone;
static unsigned skipped_ends;
/* Local-test A/B switches (bit 1 banner, bit 2 combat-end guard, bit 4 End Turn zone check), set only by the
 * debug-only t60 command. */
static volatile LONG bypass;
void wl3_combat_hud_set_bypass(int bit,int on) {
    LONG v,n;
    do {v=bypass;n=on?(v|bit):(v&~bit);} while(InterlockedCompareExchange(&bypass,n,v)!=v);
}
int wl3_combat_hud_bypassed(int bit) {return (bypass&bit)!=0;}

/* Concrete List<Factions> / List<Npc> layouts (_items 0x10, _size 0x18) are checked in post. */
static int list_count(void *list) {
    void *items;int n;
    if(!list)return 0;
    items=F(void *,list,0x10);n=F(int,list,0x18);
    if(!items || n<0 || (size_t)n>F(size_t,items,0x18))return 0;
    return n;
}
static bool faction_in_order(void *zone,int faction) {
    void *list=F(void *,zone,ZONE_FACTIONS);int n=list_count(list);
    for(int i=0;i<n;++i)if(F(int,F(void *,list,0x10),0x20+(size_t)i*4)==faction)return true;
    return false;
}
/* RpcSelectNextGroup's own rule for doesCurrentFactionHateParty (cmb_turn1.c:1680-1700): the first NPC of the zone whose
 * currentFaction is the turn's faction decides, through its virtual HatesParty(). Players never "hate the party". */
static bool turn_hates_party(void *zone,int faction) {
    void *list=F(void *,zone,ZONE_NPCS);int n=list_count(list);
    if(wl3_is_player_faction(faction))return false;
    for(int i=0;i<n && i<512;++i) {
        void *npc=F(void *,F(void *,list,0x10),0x20+(size_t)i*8),*tmpl,*r;
        if(!npc || !wl3_ui_invoke_checked(current_faction_m,npc,NULL,&tmpl) || !tmpl || F(int,tmpl,TEMPLATE_FACTION)!=faction)continue;
        r=wl3_ui_call(npc,"HatesParty",0,NULL);
        return r && *(bool *)wl3_ui_unbox(r);
    }
    return false;
}
static void *all_of(Il2CppClass *klass) {
    void *args[1],*all=NULL;
    args[0]=type_object(class_type(klass));
    if(!args[0] || !wl3_ui_invoke_checked(find_all_m,NULL,args,&all))return NULL;
    return all;
}
static int count_of(void *all) {return all?(int)F(size_t,all,0x18):0;}
static int populate_variant(int faction,bool hate) {
    void *all=all_of(banner_class),*args[2];int done=0;
    for(int i=0;i<count_of(all) && i<4;++i) {
        void *banner=F(void *,all,0x20+(size_t)i*8);
        args[0]=&faction;args[1]=&hate;
        if(banner && wl3_ui_invoke_checked(populate_m,banner,args,NULL))++done;
    }
    return done;
}
static int paint_banners(int faction,bool hate) {
    void *all=all_of(started_class);int done=0;
    /* The visible banner: what OnCombatTurnStarted copies from the event, then its own painter. */
    for(int i=0;i<count_of(all) && i<4;++i) {
        void *banner=F(void *,all,0x20+(size_t)i*8);
        if(!banner)continue;
        F(int,banner,STARTED_FACTION)=faction;F(bool,banner,STARTED_HATES)=hate;
        if(wl3_ui_invoke_checked(refresh_m,banner,NULL,NULL))++done;
    }
    return done+populate_variant(faction,hate);
}
/* OnCombatTurnStarted returns at once unless the event's fight is the selected character's and, with two fights
 * running, the local faction is in that one (re/out/s9i2_ui.c). */
static bool presents_here(void *zone) {
    void *input=wl3_ui_singleton("","InputManager"),*sel=input?F(void *,input,INPUT_SELECTED):NULL,*cm,*r,*args[1];
    int fights=0,local=wl3_local_faction();
    if(!sel || F(void *,sel,MOB_ZONE)!=zone)return false;
    if((cm=wl3_ui_singleton("","CombatManager"))!=NULL)wl3_ui_read(cm,"combatZoneCount",&fights);
    if(fights<2)return true;
    args[0]=&local;
    r=wl3_ui_call(zone,"FactionIsInCombat",1,args);
    return r && *(bool *)wl3_ui_unbox(r);
}
static bool active_self(void *component) {
    void *v=wl3_ui_unbox(wl3_ui_call(wl3_ui_call(component,"get_gameObject",0,NULL),"get_activeSelf",0,NULL));
    return v && *(bool *)v;
}
/* The banner's own turn start: OnCombatTurnStarted with the turn's event. It fades in and moves up; on the local
 * player's own turn it fades out 3 s later, on anyone else's it stays up (<MoveOrFade>d__37), with the turn-start
 * sting. */
static int present_banners(int faction,void *event) {
    void *args[1],*all=all_of(started_class);int done=0;
    args[0]=event;
    for(int i=0;i<count_of(all) && i<4;++i) {
        void *banner=F(void *,all,0x20+(size_t)i*8);
        if(!banner)continue;
        F(int,banner,STARTED_FACTION)=WL3_FACTION_PENDING;
        if(wl3_ui_invoke_checked(started_turn_m,banner,args,NULL) && F(int,banner,STARTED_FACTION)==faction && active_self(banner))++done;
    }
    return done;
}
static void spectator_banner(void *zone,int incoming) {
    int local=wl3_local_faction(),done;bool in_order,hate;void *input,*sel;
    in_order=faction_in_order(zone,local);
    if(in_order)return; /* vanilla published the turn event on this peer */
    input=wl3_ui_singleton("","InputManager");
    sel=input?F(void *,input,INPUT_SELECTED):NULL;
    if(!sel || !wl3_ui_alive(sel))return;
    if(!wl3_combat_spectator_banner(local,in_order,F(int,sel,MOB_FACTION),F(void *,sel,MOB_ZONE)==zone))return;
    hate=turn_hates_party(zone,incoming);
    done=paint_banners(incoming,hate);
    if(zone!=last_spectated_zone) {
        last_spectated_zone=zone;
        wl3_log("combat_hud: this player (faction %d) is out of the turn order of the fight its selected character is in; its turn banner is repainted at every turn change (turn %d, hostile %d, banners %d)",local,incoming,hate,done);
    } else wl3_debug("combat_hud: spectator banner turn=%d hostile=%d banners=%d",incoming,hate,done);
}
static void select_detour(void *zone,int incoming,bool first,const MethodInfo *m) {
    select_original(zone,incoming,first,m);
    wl3_combat_aplog_group(zone,incoming,first);
    wl3_cel_turn_started(zone);
    if(zone && banner_ready && wl3_feature_active(&combat_hud) && !(bypass&1))spectator_banner(zone,incoming);
    if(zone && wl3_feature_active(&combat_hud))wl3_combat_phase_rpc_ran(zone,incoming);
}
/* A member's own turn on its turn banner, a player's turn so not hostile. replay: a part start where no base turn start
 * presents the banner (after the allies acted), so the banner plays the turn start with event; elsewhere the leader's
 * turn start presents it and the repaint gives it the member's faction. */
void wl3_combat_hud_show_turn(void *zone,int faction,bool replay,void *event) {
    int shown;
    if(!zone || !banner_ready || !wl3_feature_active(&combat_hud))return;
    if(replay && started_turn_m && event) {
        if(!presents_here(zone)) wl3_debug("combat_hud: the turn banner declines faction %d's turn start here (the selected character isn't in that fight); repainted",faction);
        else if((shown=present_banners(faction,event))>0) {
            populate_variant(faction,false);
            wl3_debug("combat_hud: the turn banner plays faction %d's turn start (%d banners)",faction,shown);
            return;
        } else wl3_debug("combat_hud: no turn banner took faction %d's turn start; repainted",faction);
    }
    paint_banners(faction,false);
}
/* OnCombatEnded(this, eventInfo, method) and HideNumber(this, method) share this body; every argument register is
 * passed through unchanged. */
static void downed_end_detour(void *self,void *a2,void *a3) {
    if(self && wl3_feature_active(&combat_hud) && !(bypass&2) &&
       wl3_combat_downed_end_skip(F(void *,self,DOWNED_VFX_SHOWN)!=NULL,F(void *,self,DOWNED_VFX)!=NULL)) {
        if(++skipped_ends<=50)wl3_log("combat_hud: combat end: skipped an incapacitated character's downed-marker update (vanilla throws NullReferenceException here, which the event loop logs before the next handler)");
        return;
    }
    downed_end_original(self,a2,a3);
}
/* (3) End Turn visibility: the selected character's zone must still be in combat. */
static bool endturn_combat_detour(void *self,const MethodInfo *m) {
    bool r=endturn_combat_original(self,m);void *input,*sel,*zone;
    if(!r || !wl3_feature_active(&combat_hud) || (bypass&4))return r;
    input=wl3_ui_singleton("","InputManager");sel=input?F(void *,input,INPUT_SELECTED):NULL;
    zone=sel?F(void *,sel,MOB_ZONE):NULL;
    r=wl3_combat_endturn_in_combat(r,zone!=NULL,zone && F(bool,zone,ZONE_IN_COMBAT));
    if(!r)wl3_debug("combat_hud: End Turn hidden: the selected character still holds an ended fight's zone");
    return r;
}
/* Moved verbatim from combat_aplog (t53): hookgen.py 0x10BC130 --expect 32: push rbx; push r12; push r13;
 * sub rsp,50h; cmp byte [rip+...],0; ... 6 stolen, no fixups. */
static const unsigned char select_expected[]={0x40,0x53,0x41,0x54,0x41,0x55,0x48,0x83,0xec,0x50,0x80,0x3d,0x40,0x85,0xb2,0x02,0x00,0x45,0x0f,0xb6,0xe8,0x44,0x8b,0xe2,0x48,0x8b,0xd9,0x75,0x12,0x8b,0x0d,0x85};
/* hookgen.py 0xB20060 --min 5 --expect 24 (2 aliases: OverheadDownedIndicator.HideNumber, .OnCombatEnded):
 * mov [rsp+8],rbx; push rdi; sub rsp,20h; cmp byte [rip+30C11CAh],0; mov rbx,rcx; ... 5 stolen, no fixups. */
static const unsigned char downed_end_expected[]={0x48,0x89,0x5c,0x24,0x08,0x57,0x48,0x83,0xec,0x20,0x80,0x3d,0xca,0x11,0x0c,0x03,0x00,0x48,0x8b,0xd9,0x75,0x12,0x8b,0x0d};
/* hookgen.py 0xB7F280 --min 5 --expect 24 (1 alias): push rbx; sub rsp,20h; cmp byte [rip+306244Bh],0; jne ...;
 * mov ecx,[rip+...]; call ... 6 stolen (push rbx; sub rsp,20h), no fixups. */
static const unsigned char endturn_combat_expected[]={0x40,0x53,0x48,0x83,0xec,0x20,0x80,0x3d,0x4b,0x24,0x06,0x03,0x00,0x75,0x12,0x8b,0x0d,0xff,0x34,0x89,0x02,0xe8,0x56,0x1e};
static const wl3_hook hooks[]={
    {{"combat_hud.select",0x10BC130,select_expected,NULL,sizeof(select_expected),NULL,0},6,(void *)select_detour,&select_original},
    {{"combat_hud.downed_end",0xB20060,downed_end_expected,NULL,sizeof(downed_end_expected),NULL,0},5,(void *)downed_end_detour,&downed_end_original},
    {{"combat_hud.endturn_combat",0xB7F280,endturn_combat_expected,NULL,sizeof(endturn_combat_expected),NULL,0},6,(void *)endturn_combat_detour,&endturn_combat_original}
};
static const wl3_offset_check offsets[]={
    {"","CombatZone","<npcs>k__BackingField",ZONE_NPCS},{"","CombatZone","factionsInCombat",ZONE_FACTIONS},
    {"","Mob","combatZone",MOB_ZONE},{"","Mob","faction",MOB_FACTION},{"","CombatZone","inCombat",ZONE_IN_COMBAT},{"","InputManager","currentSelectedPc",INPUT_SELECTED},
    {"InXile.UI.WL3","OverheadDownedIndicator","vfxToDisplay",DOWNED_VFX_SHOWN},{"InXile.UI.WL3","OverheadDownedIndicator","vfx",DOWNED_VFX},
    {"","FactionTemplate","faction",TEMPLATE_FACTION},
    {"InXile.UI.WL3","CombatTurnStartedElement","currentFaction",STARTED_FACTION},
    {"InXile.UI.WL3","CombatTurnStartedElement","doesCurrentFactionHateParty",STARTED_HATES}
};
static int post(void) {
    Il2CppClass *zone=wl3_class("","CombatZone"),*flist,*nlist;
    const void *(*type)(FieldInfo *)=(const void *(*)(FieldInfo *))wl3_il2cpp_export("il2cpp_field_get_type");
    FieldInfo *(*field)(Il2CppClass *,const char *)=(FieldInfo *(*)(Il2CppClass *,const char *))wl3_il2cpp_export("il2cpp_class_get_field_from_name");
    Il2CppClass *(*from)(const void *)=(Il2CppClass *(*)(const void *))wl3_il2cpp_export("il2cpp_class_from_type");
    if(!zone || !type || !field || !from)return 0;
    flist=from(type(field(zone,"factionsInCombat")));nlist=from(type(field(zone,"<npcs>k__BackingField")));
    if(!flist || wl3_field_offset(flist,"_items")!=0x10 || wl3_field_offset(flist,"_size")!=0x18 ||
       !nlist || wl3_field_offset(nlist,"_items")!=0x10 || wl3_field_offset(nlist,"_size")!=0x18)return 0;
    /* (2) needs nothing else. (1) is optional on top. */
    banner_class=wl3_class("InXile.UI.WL3","CombatTurnBannerElement");
    started_class=wl3_class("InXile.UI.WL3","CombatTurnStartedElement");
    populate_m=wl3_ui_method_rva(banner_class,"PopulateData",0xF53A80);
    refresh_m=wl3_ui_method_rva(started_class,"RefreshBannerData",0xF546F0);
    current_faction_m=wl3_ui_method_rva(wl3_class("","Mob"),"get_currentFaction",0x836DB0);
    find_all_m=wl3_method(wl3_class("UnityEngine","Object"),"FindObjectsOfType",1);
    class_type=(const void *(*)(Il2CppClass *))wl3_il2cpp_export("il2cpp_class_get_type");
    type_object=(void *(*)(const void *))wl3_il2cpp_export("il2cpp_type_get_object");
    started_turn_m=wl3_ui_method_rva(started_class,"OnCombatTurnStarted",0xF54210);
    banner_ready=banner_class && started_class && populate_m && refresh_m && current_faction_m && find_all_m && class_type && type_object;
    if(banner_ready && !started_turn_m)wl3_log("combat_hud: the banner's turn start is unresolved; a member's turn is only repainted");
    if(!banner_ready)
        wl3_log("combat_hud: banner methods unresolved (banner=%p populate=%p started=%p refresh=%p faction=%p find=%p); spectator banner off",
                (void *)banner_class,(void *)populate_m,(void *)started_class,(void *)refresh_m,(void *)current_faction_m,(void *)find_all_m);
    wl3_log("combat_hud ready: spectator turn banner %s; combat-end downed-marker guard on; End Turn requires a fight in progress",banner_ready?"on":"off");
    return 1;
}
static const char *const deps[]={"ui_api"};
static wl3_feature combat_hud={"combat_hud",0,NULL,0,hooks,WL3_COUNT(hooks),offsets,WL3_COUNT(offsets),post,deps,WL3_COUNT(deps),0,0};
WL3_REGISTER(combat_hud);

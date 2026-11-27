/* Mod Option "Leave areas without gathering" (WL3_MO_EXIT), conversation half: the Broadmoor secret hatch,
 * Morningstar at Ranger HQ and the Aspen lift offer their travel response without everyone present.
 * Vanilla gates those responses on two flowchart conditionals, reached only through FlowChart.EvaluateConditional's
 * reflection invoke (no code callers):
 * - Conditionals.AreAllPlayersAndPcsInConversation(FlowChartPlayer) 0xE90E50 -> InXileConditionals 0xAE3300:
 *   LobbyManager2.NumPlayersInGame <= seats of the active conversation, and every living Game.pcs member within
 *   30 m of the owner (GetPcsInvolvedInConversation 0xB43530).
 * - Conditionals.AreAllPlayersPresentInConversation() 0xE90EB0 -> InXileConditionals 0xAE3D80: the seat half only.
 * Scripts.TransitionToScene then checks no distance and the transition moves every PC (as for area exits).
 * Both return true while the host's option is on, no combat zone is active (the exits' own
 * InteractableSceneChange.ShouldCombatBlockTransition test; docs/DECISIONS.md t68-conv-travel-D1) and the evaluated
 * flow's file is on the wl3_mo_travel_conversation list. Every seated peer evaluates response conditionals
 * itself, so every peer installs this and follows the host's value; its meaning is part of the mod-options token in
 * game/protocol.c. The InXileConditionals methods (add-player pull-in, authority transfer, loot, heal) stay vanilla. */
#include "own_internal.h"
#include "mod_options_api.h"
#define TRAVEL_LOG_REPEAT_MS 10000u
static wl3_feature mod_options_convtravel;
static bool (*allpcs_original)(void *,const MethodInfo *);
static bool (*allplayers_original)(const MethodInfo *);
static const MethodInfo *active_m,*combats_m;
static Il2CppClass *combat_holder;
static int logged_file,logged_kind;
static DWORD logged_at;
static int flow_file(void *player) {
    void *flow=player?OF(void *,player,0x28):NULL;
    return flow?OF(int,flow,0x18):0;
}
static int active_combats(void) {
    void *manager=NULL;
    if(!wl3_static_get(combat_holder,"instance",&manager) || !manager)return -1;
    return ((int (*)(void *,const MethodInfo *))wl3_method_pointer(combats_m))(manager,combats_m);
}
static void note(wl3_mo_travel outcome,int file,const char *conditional,int combats) {
    DWORD now=GetTickCount();
    if(outcome==WL3_MO_TRAVEL_OFF || outcome==WL3_MO_TRAVEL_NOT_LISTED)return;
    if((int)outcome==logged_kind && file==logged_file && now-logged_at<TRAVEL_LOG_REPEAT_MS)return;
    logged_kind=(int)outcome;logged_file=file;logged_at=now;
    switch(outcome) {
    case WL3_MO_TRAVEL_ALLOWED:
        wl3_log("mod_options: conversation %d travel offered without gathering the party (Mod Option, %s)",file,conditional);break;
    case WL3_MO_TRAVEL_COMBAT:
        wl3_log("mod_options: conversation %d still waits for everyone: %d active combat(s)",file,combats);break;
    case WL3_MO_TRAVEL_COMBAT_UNKNOWN:
        wl3_log("mod_options: conversation %d still waits for everyone: combat state unknown, vanilla gate kept",file);break;
    case WL3_MO_TRAVEL_OFF:case WL3_MO_TRAVEL_NOT_LISTED:break;
    }
}
static bool decide(int file,const char *conditional) {
    int combats=active_combats();
    wl3_mo_travel outcome=wl3_mo_conv_travel(wl3_mo_value(WL3_MO_EXIT),file,combats);
    note(outcome,file,conditional,combats);
    return outcome==WL3_MO_TRAVEL_ALLOWED;
}
static bool allpcs_detour(void *player,const MethodInfo *m) {
    bool vanilla=allpcs_original(player,m);
    if(vanilla || !wl3_feature_active(&mod_options_convtravel))return vanilla;
    return decide(flow_file(player),"AreAllPlayersAndPcsInConversation");
}
static bool allplayers_detour(const MethodInfo *m) {
    bool vanilla=allplayers_original(m);void *conversation;
    if(vanilla || !wl3_feature_active(&mod_options_convtravel))return vanilla;
    /* The lookup vanilla measures seats with. A remote-only record has no local FlowChartPlayer (+0x28 NULL), so
     * another peer's conversation never matches here. */
    conversation=((void *(*)(void *,const MethodInfo *))wl3_method_pointer(active_m))(NULL,active_m);
    return decide(flow_file(conversation?OF(void *,conversation,0x28):NULL),"AreAllPlayersPresentInConversation");
}
/* mod/tools/hookgen.py --expect 24. One method at each RVA; the cmp byte [rip+X],0 after the 6 stolen bytes of
 * 0xE90E50 is verification context only. */
static const unsigned char allpcs_bytes[]={0x40,0x53,0x48,0x83,0xec,0x20,0x80,0x3d,0x2e,0x23,0xd5,0x02,0x00,0x48,0x8b,0xd9,0x75,0x12,0x8b,0x0d,0x94,0xd9,0x59,0x02};
static const unsigned char allplayers_bytes[]={0x48,0x83,0xec,0x28,0x80,0x3d,0xcf,0x22,0xd5,0x02,0x00,0x75,0x12,0x8b,0x0d,0x6d,0xd9,0x59,0x02,0xe8,0x28,0x02,0x46,0xff};
static const wl3_fixup allplayers_fix[]={{6,11,WL3_RIP32}};
static const wl3_hook hooks[]={
    {{"Conditionals$$AreAllPlayersAndPcsInConversation",0xE90E50,allpcs_bytes,NULL,sizeof(allpcs_bytes),NULL,0},6,(void *)allpcs_detour,&allpcs_original},
    {{"Conditionals$$AreAllPlayersPresentInConversation",0xE90EB0,allplayers_bytes,NULL,sizeof(allplayers_bytes),allplayers_fix,WL3_COUNT(allplayers_fix)},11,(void *)allplayers_detour,&allplayers_original},
};
static const wl3_offset_check offsets[]={
    {"","FlowChartPlayer","<CurrentFlowChart>k__BackingField",0x28},{"","FlowChart","FilenameHash",0x18},
    {"","NetworkFlowChartPlayer","currentPlayer",0x28}
};
static int post(void) {
    Il2CppClass *(*parent)(Il2CppClass *)=(Il2CppClass *(*)(Il2CppClass *))wl3_il2cpp_export("il2cpp_class_get_parent");
    Il2CppClass *combat=wl3_class("","CombatManager");
    active_m=wl3_method(wl3_class("","InXileConditionals"),"GetActiveConversation",1);
    combats_m=wl3_method(combat,"GetNumberOfActiveCombats",0);
    for(combat_holder=combat;combat_holder && wl3_field_offset(combat_holder,"instance")<0;)
        combat_holder=parent?parent(combat_holder):NULL;
    if(!active_m || !combats_m || !combat_holder) {
        wl3_log("mod_options_convtravel: GetActiveConversation, GetNumberOfActiveCombats or the CombatManager instance not found");
        return 0;
    }
    wl3_log("mod_options_convtravel ready: travel conversations follow the host's \"leave areas without gathering\" option (default vanilla)");
    return 1;
}
static const char *const deps[]={"mod_options"};
static wl3_feature mod_options_convtravel={"mod_options_convtravel",0,NULL,0,hooks,WL3_COUNT(hooks),offsets,WL3_COUNT(offsets),post,deps,WL3_COUNT(deps),0,0};
WL3_REGISTER(mod_options_convtravel);

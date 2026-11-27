/* path_preview_guard: the previews that read the selected character's movement path no longer throw when she has none.
 *
 * Base game: each site below reads Mob.lastCombatPath (+0x240) and raises a NullReferenceException when it is null,
 * which it is after a load or the character's entry into a fight until her first path search.
 *   - InXile.UI.WL3.ActionPointDisplayBarElement.UpdatePreviewCost (VA 0x18095DCC0) adds the path's AP to the AP bar's
 *     preview when Mob.IsTargetInRange finds the target out of range: for a canMoveAndUse ability (VA 0x18095E0BC,
 *     after the ability's cost is written) and for a melee weapon's attack on an enemy (VA 0x18095E049, before the
 *     attack's cost is written). The raise also skips the UpdatePipState that each caller runs next, so the bar keeps
 *     its old pips. A self-target ability of range 0 (the MedHypo) finds its own user out of range whenever she stands
 *     off her square's centre, since the preview measures from her square.
 *   - CursorManager.SetCurrentTransform (VA 0x180931C30) adds it to the hover tooltip's attack AP when the target is out
 *     of range: for a melee weapon on a direct-targetable target (VA 0x18093228A), and on a hostile for a melee weapon
 *     or a canMoveAndUse ability (VA 0x180933138).
 *   - CursorManager.SetInteractTooltipText (VA 0x180933F50, VA 0x18093431B) and
 *     InXile.UI.WL3.InteractionPromptElement.GetTameOrHackAbilityInteractionText (VA 0x180AA26D0, VA 0x180AA2901) add it
 *     to a canMoveAndUse tame or hack ability's AP when the NPC is out of range.
 * SetTarget null-checks the path before its own tooltip's sum of the same attack AP and path AP, and before its
 * canMoveAndUse range check. Its move-and-attack draw (VA 0x180BD8F50) doesn't, but it runs only in a fight once
 * Mob.CanMoveAndAttack is true, which takes Mob.FindMeleeAttackPathAp storing a path.
 *
 * Fix: a gate at each path load continues, when the path is null, at the code the base game already reaches without
 * the path, past the AP sum, where a target in range goes; each such branch is checked at load. A preview then keeps
 * its cost without path AP; with a path, the base game's code runs. The AP bar's line is written by the entry hook after
 * the call returns, where the names' managed getters may run. The other gates
 * write theirs from field reads, as the hover tooltips' must: two_way_los_cursor owns SetCurrentTransform's entry hook,
 * and the framework chains no hooks. */
#include "../core/framework.h"
#include "../core/il2cpp.h"
#include "path_preview_guard_logic.h"
#include "combat_gate.h"
#include "ui_api.h"
#include <stdbool.h>
#include <stddef.h>
#include <stdio.h>
#include <string.h>

#define F(t,p,o) (*(t *)((unsigned char *)(p)+(o)))
#define MOB_PATH 0x240u
#define MOB_ABILITY 0x258u
#define PC_NAME 0x3A8u
#define BEHAVIOUR_VIEW 0x28u
#define IDENTITY_NET_ID 0x34u
#define INPUT_SELECTED 0x58u
#define MAX_LINES 20u
#define NAME_BYTES 96u

typedef enum { PPG_BAR_ABILITY, PPG_BAR_MELEE, PPG_TOOLTIP_DIRECT, PPG_TOOLTIP_HOSTILE, PPG_TAME_TOOLTIP, PPG_TAME_PROMPT,
               PPG_SITES } ppg_site;
typedef enum { AT_NONE, AT_RBX, AT_RDI, AT_R14, AT_RSP_B0 } frame_reg;
typedef struct {
    frame_reg mob, target;
    unsigned skip;
    int branch;
    bool rel32;
    unsigned char jcc;
    const char *what;
} site_info;
static const site_info sites[PPG_SITES]={
    [PPG_BAR_ABILITY]={.mob=AT_RBX,.skip=0x16,.branch=-2,.jcc=0x75,.what="AP preview for"},
    [PPG_BAR_MELEE]={.mob=AT_RBX,.skip=0x14,.branch=-2,.jcc=0x75,.what="AP preview for a melee attack on"},
    [PPG_TOOLTIP_DIRECT]={.mob=AT_RDI,.target=AT_RBX,.skip=0x38,.branch=-2,.jcc=0x75,
        .what="hover tooltip AP for a melee attack on"},
    [PPG_TOOLTIP_HOSTILE]={.mob=AT_RDI,.target=AT_RBX,.skip=0x14,.branch=-2,.jcc=0x74,
        .what="hover tooltip AP for a move then attack on"},
    [PPG_TAME_TOOLTIP]={.mob=AT_RDI,.target=AT_RSP_B0,.skip=0xF5,.branch=-6,.rel32=true,.jcc=0x85,
        .what="tame or hack tooltip AP for a move then use on"},
    [PPG_TAME_PROMPT]={.mob=AT_RBX,.target=AT_R14,.skip=0x13,.branch=-2,.jcc=0x75,
        .what="tame or hack prompt AP for a move then use on"},
};

typedef void (*preview_fn)(void *bar,void *target,const MethodInfo *m);
static wl3_feature path_preview_guard;
static preview_fn preview_original;
__declspec(align(4096)) static unsigned char gates[WL3_COMBAT_GATE_PAGE];
static void *gate_original[PPG_SITES];
static uintptr_t skip_to[PPG_SITES];
static Il2CppClass *input_class;
static FieldInfo *input_field;
static int guarded_site=-1;
static unsigned guarded[PPG_SITES];
static wl3_ppg_lines logged[PPG_SITES];

static void preview_detour(void *bar,void *target,const MethodInfo *m);

/* UpdatePreviewCost: mov rax,[rbx+240h] / test rax,rax / je to the raise (VA 0x18095E29F), then the addition. The
 * ability's window ends with the epilogue's first instruction, the melee attack's with the store of its cost. */
static const unsigned char bar_ability_bytes[]={0x48,0x8b,0x83,0x40,0x02,0x00,0x00,0x48,0x85,0xc0,0x0f,0x84,0xd3,0x01,0x00,
    0x00,0x8b,0x40,0x18,0x01,0x47,0x48,0x4c,0x8b,0xbc,0x24,0xa0,0x00,0x00,0x00};
static const unsigned char bar_melee_bytes[]={0x48,0x8b,0x83,0x40,0x02,0x00,0x00,0x48,0x85,0xc0,0x0f,0x84,0x46,0x02,0x00,0x00,
    0x44,0x03,0x70,0x18,0x44,0x89,0x77,0x48};
/* SetCurrentTransform: mov rax,[rdi+240h] / test rax,rax / je to the raise (VA 0x180933721), then the sum into esi
 * (with a second GetActionPointsToAttack through the vtable) or r14d, up to the continuation's xor ecx,ecx. */
static const unsigned char tooltip_direct_bytes[]={0x48,0x8b,0x87,0x40,0x02,0x00,0x00,0x48,0x85,0xc0,0x0f,0x84,0x87,0x14,0x00,
    0x00,0x4c,0x8b,0x17,0x41,0xb0,0x01,0x8b,0x70,0x18,0x45,0x33,0xc9,0x41,0x0f,0xb6,0xd0,0x48,0x8b,0xcf,0x49,0x8b,0x82,0x98,
    0x06,0x00,0x00,0x48,0x89,0x44,0x24,0x20,0x41,0xff,0x92,0x90,0x06,0x00,0x00,0x03,0xf0,0x33,0xc9};
static const unsigned char tooltip_hostile_bytes[]={0x48,0x8b,0x87,0x40,0x02,0x00,0x00,0x48,0x85,0xc0,0x0f,0x84,0xd9,0x05,0x00,
    0x00,0x44,0x03,0x70,0x18,0x33,0xc9};
/* SetInteractTooltipText: mov rax,[rdi+240h] / test rax,rax / je to the raise (VA 0x180934564) / add ebx,[rax+18h] /
 * jmp to the continuation. Its targetNpc, the fifth argument, is at [rsp+0B0h] at the site (four pushes and
 * sub rsp,68h). GetTameOrHackAbilityInteractionText: mov rax,[rbx+240h] / test rax,rax / je to the raise
 * (VA 0x180AA2A4C) / add esi,[rax+18h], then the continuation's mov rax,[rip+...]; targetNpc is in r14. */
static const unsigned char tame_tooltip_bytes[]={0x48,0x8b,0x87,0x40,0x02,0x00,0x00,0x48,0x85,0xc0,0x0f,0x84,0x39,0x02,0x00,
    0x00,0x03,0x58,0x18,0xe9,0xdd,0x00,0x00,0x00};
static const unsigned char tame_prompt_bytes[]={0x48,0x8b,0x83,0x40,0x02,0x00,0x00,0x48,0x85,0xc0,0x0f,0x84,0x3b,0x01,0x00,
    0x00,0x03,0x70,0x18,0x48,0x8b,0x05,0xed,0xbb,0x17,0x03};
/* hookgen.py 0x95DCC0 --min 5 --expect 24 (UpdatePreviewCost): push rbp; push rdi; push r14; lea rbp,[rsp-47h];
 * sub rsp,0B0h; cmp byte [rip+...],0 */
static const unsigned char preview_bytes[]={0x40,0x55,0x57,0x41,0x56,0x48,0x8d,0x6c,0x24,0xb9,0x48,0x81,0xec,0xb0,0x00,0x00,
    0x00,0x80,0x3d,0x86,0xa0,0x22,0x03,0x00};
#define GATE(i) (gates+(i)*WL3_COMBAT_GATE_BYTES)
#define GATE_HOOK(site,name,rva,bytes) [site]={{name,rva,bytes,NULL,sizeof(bytes),NULL,0},7,GATE(site),&gate_original[site]}
static const wl3_hook hooks[PPG_SITES+1]={
    GATE_HOOK(PPG_BAR_ABILITY,"path_preview_guard.bar_ability",0x95E0BC,bar_ability_bytes),
    GATE_HOOK(PPG_BAR_MELEE,"path_preview_guard.bar_melee",0x95E049,bar_melee_bytes),
    GATE_HOOK(PPG_TOOLTIP_DIRECT,"path_preview_guard.tooltip_direct",0x93228A,tooltip_direct_bytes),
    GATE_HOOK(PPG_TOOLTIP_HOSTILE,"path_preview_guard.tooltip_hostile",0x933138,tooltip_hostile_bytes),
    GATE_HOOK(PPG_TAME_TOOLTIP,"path_preview_guard.tame_tooltip",0x93431B,tame_tooltip_bytes),
    GATE_HOOK(PPG_TAME_PROMPT,"path_preview_guard.tame_prompt",0xAA2901,tame_prompt_bytes),
    [PPG_SITES]={{"path_preview_guard.preview",0x95DCC0,preview_bytes,NULL,sizeof(preview_bytes),NULL,0},5,
                 (void *)preview_detour,&preview_original},
};

/* ---- lines ---- */
static void write_line(ppg_site site,const char *user,const char *what,const char *target,bool is_user,wl3_ppg_line line) {
    wl3_log("path_preview_guard: %s, %s %s (%s): no movement path, so no path AP is added instead of throwing (%u so far)%s",
            user,what,target,is_user?"the user":"not the user",guarded[site],
            line==WL3_PPG_WRITE_LAST?"; this preview's later lines are dropped":"");
}
static uint32_t net_id(void *behaviour) {
    void *view=F(void *,behaviour,BEHAVIOUR_VIEW);
    return view?F(uint32_t,view,IDENTITY_NET_ID):0;
}
static void gate_line(ppg_site site,void *user,void *target) {
    char user_name[NAME_BYTES],target_name[24];
    uint32_t target_net=net_id(target);
    wl3_ppg_line line=wl3_ppg_admit(&logged[site],net_id(user),target_net,GetTickCount64(),MAX_LINES);
    if(line==WL3_PPG_QUIET)return;
    wl3_ui_utf8(F(void *,user,PC_NAME),user_name,sizeof(user_name));
    snprintf(target_name,sizeof(target_name),"net %u",target_net);
    write_line(site,user_name[0]?user_name:"?",sites[site].what,target_name,target==user,line);
}

/* ---- gates ---- */
static uintptr_t frame_value(const wl3_combat_frame *r,frame_reg reg) {
    switch(reg) {
    case AT_RBX: return r->rbx;
    case AT_RDI: return r->rdi;
    case AT_R14: return r->r14;
    /* The gate pushes its frame directly below the site's rsp (combat_gate.c). */
    case AT_RSP_B0: return F(uintptr_t,r+1,0xB0);
    case AT_NONE: break;
    }
    return 0;
}
static uintptr_t gate_dispatch(wl3_combat_frame *r,unsigned int id) {
    const site_info *s;
    void *mob;
    if(id>=PPG_SITES)return 0;
    s=&sites[id];
    mob=(void *)frame_value(r,s->mob);
    if(!wl3_feature_active(&path_preview_guard) || wl3_ppg_decide(F(void *,mob,MOB_PATH)!=NULL)==WL3_PPG_ADD_PATH)
        return (uintptr_t)gate_original[id];
    ++guarded[id];
    if(s->target==AT_NONE)guarded_site=(int)id;
    else gate_line((ppg_site)id,mob,(void *)frame_value(r,s->target));
    return skip_to[id];
}

/* ---- the AP bar's entry ---- */
static const char *name_of(void *object,const char *getter,char out[NAME_BYTES]) {
    wl3_ui_utf8(object?wl3_ui_call(object,getter,0,NULL):NULL,out,NAME_BYTES);
    return out[0]?out:"?";
}
static void report(void *target,ppg_site site) {
    char user_name[NAME_BYTES],target_name[NAME_BYTES],ability_name[NAME_BYTES],what[2*NAME_BYTES];
    void *input=NULL,*user;
    wl3_ppg_line line;
    user=wl3_static_read(input_class,input_field,&input) && input?F(void *,input,INPUT_SELECTED):NULL;
    line=wl3_ppg_admit(&logged[site],user?net_id(user):0,target?net_id(target):0,GetTickCount64(),MAX_LINES);
    if(line==WL3_PPG_QUIET)return;
    if(site==PPG_BAR_ABILITY)
        snprintf(what,sizeof(what),"%s %s on",sites[site].what,
                 name_of(user?F(void *,user,MOB_ABILITY):NULL,"get_TemplateName",ability_name));
    else snprintf(what,sizeof(what),"%s",sites[site].what);
    write_line(site,name_of(user,"get_DisplayName",user_name),what,name_of(target,"get_DisplayName",target_name),
               target && target==user,line);
}
static void preview_detour(void *bar,void *target,const MethodInfo *m) {
    int outer,site;
    if(!wl3_feature_active(&path_preview_guard)){preview_original(bar,target,m);return;}
    outer=guarded_site;guarded_site=-1;
    preview_original(bar,target,m);
    site=guarded_site;guarded_site=outer;
    if(site>=0)report(target,(ppg_site)site);
}

/* ---- binding ---- */
static bool continuation_checked(ppg_site site) {
    const site_info *s=&sites[site];
    const wl3_hook *h=&hooks[site];
    const unsigned char *at=(const unsigned char *)wl3_rva(h->site.rva),*relay,*branch,*lands;
    static const unsigned char relay_jump[]={0xff,0x25,0,0,0,0};
    int32_t rel;void *to;
    if(!at || at[0]!=0xe9)return false;
    memcpy(&rel,at+1,4);relay=at+5+rel;
    memcpy(&to,relay+sizeof(relay_jump),sizeof(to));
    if(memcmp(relay,relay_jump,sizeof(relay_jump)) || to!=h->detour)return false;
    branch=at+s->branch;
    if(s->rel32) {
        if(branch[0]!=0x0f || branch[1]!=s->jcc)return false;
        memcpy(&rel,branch+2,4);lands=branch+6+rel;
    } else {
        if(branch[0]!=s->jcc)return false;
        lands=branch+2+(signed char)branch[1];
    }
    if(lands!=at+s->skip)return false;
    skip_to[site]=(uintptr_t)lands;
    return true;
}
static int post(void) {
    input_class=wl3_class("","InputManager");
    input_field=input_class?wl3_static_field(input_class,"instance"):NULL;
    if(!input_field) {
        wl3_log("path_preview_guard post_init FAIL: InputManager.instance not resolved");
        return 0;
    }
    for(int i=0;i<(int)PPG_SITES;++i)
        if(!continuation_checked((ppg_site)i)) {
            wl3_log("path_preview_guard post_init FAIL: %s isn't hooked at RVA 0x%X with the base game's branch at %+d "
                    "to +0x%X",hooks[i].site.name,hooks[i].site.rva,sites[i].branch,sites[i].skip);
            return 0;
        }
    /* The gate sites already jump into this page: install precedes post_init, and no preview can run in between. */
    if(!wl3_combat_gates_make(gates,sizeof(gates),PPG_SITES,gate_dispatch)) {
        wl3_log("path_preview_guard post_init FAIL: gate page");
        return 0;
    }
    wl3_log("path_preview_guard ready: the AP bar's preview, the hover tooltip's AP and the tame or hack texts' AP skip a "
            "missing movement path instead of throwing (%u gates, 1 entry hook)",(unsigned)PPG_SITES);
    return 1;
}
static const wl3_offset_check offsets[]={
    {"","Mob","lastCombatPath",MOB_PATH},{"","Mob","activeAbility",MOB_ABILITY},{"","Pc","displayName",PC_NAME},
    {"","InputManager","currentSelectedPc",INPUT_SELECTED},
    {"UnityEngine.Networking","NetworkBehaviour","m_MyView",BEHAVIOUR_VIEW},
    {"UnityEngine.Networking","NetworkIdentity","m_NetId",IDENTITY_NET_ID},
};
static const char *const deps[]={"ui_api"};
static wl3_feature path_preview_guard={"path_preview_guard",0,NULL,0,hooks,WL3_COUNT(hooks),offsets,WL3_COUNT(offsets),post,
    deps,WL3_COUNT(deps),0,0};
WL3_REGISTER(path_preview_guard);

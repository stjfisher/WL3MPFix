/* mod_skill (t31-modding): weapon and armor modding use the best modder of the WHOLE party.
 *
 * Vanilla (re/out/t31_modwin.c): the only skill gate is the client UI,
 *   InXile.UI.WL3.ModEquipmentWindow.CanApplyMod (RVA 0xC7D240): mod slot <= 6 ->
 *   GetPCWithHighestWeaponsmithingSkill (RVA 0xC7E280, Skill 320) else
 *   GetPCWithHighestArmorsmithingSkill (RVA 0xC7E150, Skill 560); allowed when
 *   pc.GetSkill(skill) (virtual slot 130, Pc.GetSkill 0x7F07C0 = learnedSkills + Stats bonus,
 *   clamped 0..10) >= ItemInstance_Mod.RequiredSkillLevel.
 * Both getters walk Game.localParty (+0x68) only: in single player that is the whole party, in
 * co-op only the local player's PCs. PopulateData (0xC7F850) hands the same PC to the character
 * panel (portrait, name, "Weapon/Armor Modding N"), the mod list (greyscale icons,
 * EquipmentModInventoryPanel.RebuildSlotMaterial 0xB88C80), the slot panel and the info panel.
 * Nothing else calls the two getters (re/xrefs.py: CanApplyMod +0xae/+0x98, PopulateData
 * +0x217/+0x267). The host does not check anything: LocalPlayerPartyInput.CmdModEquippedItem /
 * CmdModInventoryItem (inlined into the InvokeCmd and CallCmd wrappers, re/out/t31_modnet.c) relay straight to
 * Equipment/Inventory.CallRpcModEquipment.
 *
 * Fix 1 (party best): both getters walk Game.localParty and then Game.remoteParty, with vanilla's
 * strictly-greater rule (local PCs win ties). Every peer computes the same value from its own
 * replica of every PC's skills, so no message or save change is needed. Single player:
 * remoteParty is empty, result identical to vanilla.
 *
 * Fix 2 (stale equippedSlot, vanilla): DoApplyModsToActualEquipment (0xC7D7D0) sends
 * CmdModEquippedItem(selectedCharacter.equipment, equipmentInstance.equippedSlot, mod), but the
 * cached ItemInstance_Equipment.equippedSlot can disagree with where the item really is:
 * - the inventory paperdoll preview, Equipment.CopyOverItemsFromEquipmentForPreview (0xCC49B0,
 *   re/out/t31_preview.c), re-equips the SAME item objects on the preview Equipment through
 *   OnClientEquip -> OnClientGetItemSlot, so a lone weapon sitting in slot 2 gets equippedSlot 1;
 * - the weapon swap closure Equipment.<>c__DisplayClass168_0.<OnClientSwapPrimaryAndSecondaryWeapons>b__0
 *   (0xD63D50) moves the weapons in equippedItems unconditionally (0x180D63E85..0x180D63EE6) but
 *   rewrites equippedSlot only when the weapon GameObject exists (op_Inequality at 0x180D63F15 /
 *   0x180D64388 guard the stores at 0x180D63F38 / 0x180D643A2).
 * The RPC (Equipment.InvokeRpcRpcModEquipment 0xCC9930, inlined RpcModEquipment + AttachMod) then
 * targets an empty slot (NullReferenceException on every peer, mod not installed) or another item
 * (mod silently destroyed). Before the original runs we look the item up by reference in
 * selectedCharacter.equipment.equippedItems and correct equippedSlot when it disagrees (logged).
 * Inventory items and correct slots are untouched.
 *
 * t59: fix 1 now follows the host's "Party-wide skills" Mod Option (WL3MPFix.ini PartyWideSkills, default 1,
 * host value on guests); Barter shares the same option in mod_skill_barter.c. Fix 2 stays unconditional.
 *
 * Not WL3_REQUIRES_3P: the owner wants the party-wide gate with MaxPlayers=2 too, and fix 2 is a
 * vanilla defect. No wire format, protocol fingerprint or save data changes. Any resolution or
 * offset mismatch leaves vanilla (whole feature, all-or-nothing). */
#include "../core/framework.h"
#include "../core/il2cpp.h"
#include "../game/fields.h"
#include "../core/early.h"
#include "mod_skill_api.h"
#include "mod_options_api.h"
#include <string.h>

#define MS_GAME_LOCAL_PARTY 0x68u   /* Game.localParty (List<Pc>) */
#define MS_GAME_REMOTE_PARTY 0x70u  /* Game.remoteParty (List<Pc>) */
#define MS_LIST_ITEMS 0x10u         /* List<T>._items */
#define MS_LIST_SIZE 0x18u          /* List<T>._size */
#define MS_ARRAY_LENGTH 0x18u       /* Il2CppArray max_length */
#define MS_ARRAY_DATA 0x20u
#define MS_MOB_EQUIPMENT 0xB8u      /* Mob.equipment */
#define MS_MOB_FACTION 0x164u
#define MS_EQUIP_ITEMS 0xB0u        /* Equipment.equippedItems */
#define MS_ITEM_EQUIPPED 0x60u      /* ItemInstance_Equipment.equipped */
#define MS_ITEM_SLOT 0x64u          /* ItemInstance_Equipment.equippedSlot */
#define MS_WIN_EQUIPMENT 0x138u     /* ModEquipmentWindow.equipmentInstance */
#define MS_WIN_SELECTED 0x148u      /* ModEquipmentWindow.selectedCharacter */
#define MS_PARTY_LIMIT 64

typedef void *(*ms_best_fn)(void *,const MethodInfo *);
typedef void (*ms_apply_fn)(void *,const MethodInfo *);
typedef int (*ms_skill_fn)(void *,int,const MethodInfo *);

static wl3_feature mod_skill;
static ms_best_fn ws_original,am_original;
static ms_apply_fn apply_original;
static const MethodInfo *skill_method,*name_method,*template_name_method;
static const MethodInfo *(*virtual_method)(void *,const MethodInfo *);
static Il2CppObject *(*runtime_invoke)(const MethodInfo *,void *,void **,Il2CppObject **);
static const uint16_t *(*string_chars)(void *);
static int (*string_length)(void *);
static Il2CppClass *game_singleton; /* MonoBehaviourSingleton<Game>, owner of the static `instance` */
static struct {void *pc;int value,local_value;} last_logged[2];
static volatile LONG debug_bypass; /* local-test A/B switch only (wl3_mod_skill_debug_bypass) */

#define F(type,object,offset) WL3_FIELD(type,object,offset)

static void *game_instance(void) {
    void *game=NULL;
    if(!game_singleton || !wl3_static_get(game_singleton,"instance",&game))return NULL;
    return game;
}
static int list_view(void *list,void ***items,int *count) {
    void *array;int n;
    *items=NULL;*count=0;
    if(!list)return 1;                       /* absent list: empty */
    array=F(void *,list,MS_LIST_ITEMS);n=F(int,list,MS_LIST_SIZE);
    if(n<0 || n>MS_PARTY_LIMIT || (n && (!array || (size_t)n>F(size_t,array,MS_ARRAY_LENGTH))))return 0;
    *items=n?(void **)((char *)array+MS_ARRAY_DATA):NULL;*count=n;return 1;
}
static int pc_skill(void *pc,int skill) {
    /* Vanilla: call [klass+0x950] (vtable slot 130). The runtime resolves the same override. */
    const MethodInfo *m=virtual_method(pc,skill_method);
    if(!m)m=skill_method;
    return ((ms_skill_fn)wl3_method_pointer(m))(pc,skill,m);
}
/* Returns 1 with *out (may be NULL for an empty party) or 0 to let vanilla run unchanged. */
static int party_best(int skill,int local_only,void **out,int *value,int *local_value) {
    void *game=game_instance(),**local,**remote,*pcs[2*MS_PARTY_LIMIT];
    int nl,nr,n=0,i,skills[2*MS_PARTY_LIMIT],pick,local_pick;
    *out=NULL;*value=-1;if(local_value)*local_value=-1;
    if(!game || !F(void *,game,MS_GAME_LOCAL_PARTY))return 0;    /* vanilla throws NRE here */
    if(!list_view(F(void *,game,MS_GAME_LOCAL_PARTY),&local,&nl) ||
       !list_view(local_only?NULL:F(void *,game,MS_GAME_REMOTE_PARTY),&remote,&nr))return 0;
    for(i=0;i<nl;++i){if(!local[i])return 0;pcs[n++]=local[i];}  /* vanilla NREs on a null PC */
    for(i=0;i<nr;++i)if(remote[i])pcs[n++]=remote[i];
    for(i=0;i<n;++i)skills[i]=pc_skill(pcs[i],skill);
    pick=wl3_mod_skill_pick(skills,n);local_pick=wl3_mod_skill_pick(skills,nl);
    if(pick>=0){*out=pcs[pick];*value=skills[pick];}
    if(local_value)*local_value=local_pick>=0?skills[local_pick]:-1;
    return 1;
}
static void utf8_of(void *string,char *out,size_t size) {
    int n,i;size_t o=0;const uint16_t *s;
    out[0]=0;if(!string || !string_chars || !string_length || size<2)return;
    s=string_chars(string);n=string_length(string);
    for(i=0;i<n && o+4<size;++i){uint16_t c=s[i];
        if(c<0x80)out[o++]=(char)c;
        else if(c<0x800){out[o++]=(char)(0xc0|(c>>6));out[o++]=(char)(0x80|(c&0x3f));}
        else{out[o++]=(char)(0xe0|(c>>12));out[o++]=(char)(0x80|((c>>6)&0x3f));out[o++]=(char)(0x80|(c&0x3f));}}
    out[o]=0;
}
static void pc_name(void *pc,char *out,size_t size) {
    Il2CppObject *exception=NULL,*text=NULL;const MethodInfo *m;
    out[0]=0;if(!pc || !name_method)return;
    m=virtual_method(pc,name_method);if(m)text=runtime_invoke(m,pc,NULL,&exception);
    if(!exception)utf8_of(text,out,size);
}
static void item_name(void *item,char *out,size_t size) {
    Il2CppObject *exception=NULL,*text=NULL;
    out[0]=0;if(!item || !template_name_method)return;
    text=runtime_invoke(template_name_method,item,NULL,&exception);
    if(!exception)utf8_of(text,out,size);
}
static int enabled(void) {return wl3_feature_active(&mod_skill) && !debug_bypass;}
static void *gate_detour(int which,int skill,ms_best_fn original,void *self,const MethodInfo *method) {
    void *pc;int value,local_value;
    /* t59: the host's "Party-wide skills" Mod Option (default on) gates fix 1; off = vanilla local-party gate. */
    if(!enabled() || !wl3_mo_party_skills() || !party_best(skill,0,&pc,&value,&local_value))return original(self,method);
    if(last_logged[which].pc!=pc || last_logged[which].value!=value || last_logged[which].local_value!=local_value) {
        char name[128];pc_name(pc,name,sizeof(name));
        last_logged[which].pc=pc;last_logged[which].value=value;last_logged[which].local_value=local_value;
        wl3_log("mod_skill %s gate uses %s (faction %d) skill %d; local-player best %d%s",which?"armor":"weapon",
                name[0]?name:"?",pc?F(int,pc,MS_MOB_FACTION):-1,value,local_value,
                value>local_value?" (party-wide modder)":"");
    }
    return pc;
}
static void *ws_detour(void *self,const MethodInfo *method) {return gate_detour(0,WL3_MOD_SKILL_WEAPON,ws_original,self,method);}
static void *am_detour(void *self,const MethodInfo *method) {return gate_detour(1,WL3_MOD_SKILL_ARMOR,am_original,self,method);}

static void apply_detour(void *self,const MethodInfo *method) {
    void *item,*pc,*equipment,*array;
    if(enabled() && self && (item=F(void *,self,MS_WIN_EQUIPMENT))!=NULL &&
       (pc=F(void *,self,MS_WIN_SELECTED))!=NULL && (equipment=F(void *,pc,MS_MOB_EQUIPMENT))!=NULL &&
       (array=F(void *,equipment,MS_EQUIP_ITEMS))!=NULL) {
        size_t n=F(size_t,array,MS_ARRAY_LENGTH),i;int actual=-1,cached=F(int,item,MS_ITEM_SLOT),fixed;
        for(i=1;i<n && i<64;++i)if(((void **)((char *)array+MS_ARRAY_DATA))[i]==item){actual=(int)i;break;}
        fixed=wl3_mod_skill_repair_slot(cached,actual);
        if(fixed!=cached) {
            char who[128],what[160];pc_name(pc,who,sizeof(who));item_name(item,what,sizeof(what));
            wl3_log("mod_skill repaired stale equippedSlot of %s on %s: cached %d, actually in slot %d (equipped=%d); "
                    "vanilla would send RpcModEquipment to the wrong slot",what[0]?what:"?",who[0]?who:"?",cached,fixed,
                    (int)F(unsigned char,item,MS_ITEM_EQUIPPED));
            F(int,item,MS_ITEM_SLOT)=fixed;
        }
    }
    apply_original(self,method);
}

int wl3_mod_skill_active(void) {return enabled();}
int wl3_mod_skill_debug_bypass(int bypass) {
    if(!wl3_local_test() || !wl3_settings()->debug_hooks)return -1;
    if(bypass>=0) {
        InterlockedExchange(&debug_bypass,bypass!=0);memset(last_logged,0,sizeof(last_logged));
        wl3_log("mod_skill LOCAL TEST bypass=%ld (1 = vanilla modding: local-party gate, no equippedSlot repair)",debug_bypass);
    }
    return (int)debug_bypass;
}
int wl3_mod_skill_of(void *pc,int skill) {return pc && skill_method?pc_skill(pc,skill):-1;}
void *wl3_mod_skill_best(int skill,int local_only,int *value) {
    void *pc=NULL;int v=-1;
    if(!skill_method || !party_best(skill,local_only,&pc,&v,NULL)){pc=NULL;v=-1;}
    if(value)*value=v;return pc;
}

static int post(void) {
    Il2CppClass *pc=wl3_class("","Pc"),*game=wl3_class("","Game"),*k;
    Il2CppClass *(*parent)(Il2CppClass *)=(Il2CppClass *(*)(Il2CppClass *))wl3_il2cpp_export("il2cpp_class_get_parent");
    void *(*field)(Il2CppClass *,const char *)=(void *(*)(Il2CppClass *,const char *))wl3_il2cpp_export("il2cpp_class_get_field_from_name");
    const void *(*field_type)(void *)=(const void *(*)(void *))wl3_il2cpp_export("il2cpp_field_get_type");
    Il2CppClass *(*from_type)(const void *)=(Il2CppClass *(*)(const void *))wl3_il2cpp_export("il2cpp_class_from_type");
    Il2CppClass *list;FARPROC p;
#define EXPORT(var,name) {p=wl3_il2cpp_export(name);memcpy(&var,&p,sizeof(var));if(!var){wl3_log("mod_skill: export %s missing; vanilla modding kept",name);return 0;}}
    EXPORT(virtual_method,"il2cpp_object_get_virtual_method");EXPORT(runtime_invoke,"il2cpp_runtime_invoke");
    EXPORT(string_chars,"il2cpp_string_chars");EXPORT(string_length,"il2cpp_string_length");
#undef EXPORT
    if(!pc || !game || !parent || !field || !field_type || !from_type){wl3_log("mod_skill: classes/exports unresolved; vanilla modding kept");return 0;}
    skill_method=wl3_method(pc,"GetSkill",1);
    if(!skill_method || wl3_method_pointer(skill_method)!=wl3_rva(0x7F07C0)) {
        wl3_log("mod_skill: Pc.GetSkill not at RVA 0x7F07C0; vanilla modding kept");skill_method=NULL;return 0;
    }
    name_method=wl3_method(pc,"get_SafeDisplayName",0);     /* diagnostics only */
    template_name_method=wl3_method(wl3_class("","ItemInstance"),"get_TemplateName",0);
    for(k=game;k && !game_singleton;k=parent(k))if(field(k,"instance"))game_singleton=k; /* MonoBehaviourSingleton<Game> */
    list=from_type(field_type(field(game,"localParty")));
    if(!game_singleton || !list || wl3_field_offset(list,"_items")!=(ptrdiff_t)MS_LIST_ITEMS ||
       wl3_field_offset(list,"_size")!=(ptrdiff_t)MS_LIST_SIZE) {
        wl3_log("mod_skill: Game singleton or List<Pc> layout unverified; vanilla modding kept");skill_method=NULL;return 0;
    }
    wl3_log("mod_skill ready: weapon/armor modding gate uses the best modder of the whole party (local PCs win ties); "
            "stale weapon equippedSlot repaired before CmdModEquippedItem");
    return 1;
}

/* mod/tools/hookgen.py (all-exact masks, no relative operands in the stolen bytes; the trailing
 * `cmp byte ptr [rip+X],0` metadata-init check is verification context only and makes each window
 * unique in a strict whole-image scan, the two getters' first 16 bytes being identical):
 * ModEquipmentWindow.GetPCWithHighestWeaponsmithingSkill 0xC7E280 / GetPCWithHighestArmorsmithingSkill
 * 0xC7E150: mov [rsp+10h],rbx / mov [rsp+18h],rbp / push rsi / sub rsp,20h (15 stolen) /
 * cmp byte [rip+2F63D74h|2F63EA5h],0 (--expect 22).
 * ModEquipmentWindow.DoApplyModsToActualEquipment 0xC7D7D0: push rbp,rsi,rdi,r12..r15 /
 * sub rsp,150h (19 stolen) / lea rbp,[rsp+30h] / mov [rbp+78h],-2 / mov [rbp+168h],rbx /
 * mov rbx,rcx / cmp byte [rip+2F647FBh],0 (--expect 49). Each RVA has exactly one method. */
static const unsigned char ws_bytes[]={0x48,0x89,0x5c,0x24,0x10,0x48,0x89,0x6c,0x24,0x18,0x56,0x48,0x83,0xec,0x20,0x80,0x3d,0x74,0x3d,0xf6,0x02,0x00};
static const unsigned char am_bytes[]={0x48,0x89,0x5c,0x24,0x10,0x48,0x89,0x6c,0x24,0x18,0x56,0x48,0x83,0xec,0x20,0x80,0x3d,0xa5,0x3e,0xf6,0x02,0x00};
static const unsigned char apply_bytes[]={0x40,0x55,0x56,0x57,0x41,0x54,0x41,0x55,0x41,0x56,0x41,0x57,0x48,0x81,0xec,0x50,0x01,0x00,0x00,
    0x48,0x8d,0x6c,0x24,0x30,0x48,0xc7,0x45,0x78,0xfe,0xff,0xff,0xff,0x48,0x89,0x9d,0x68,0x01,0x00,0x00,0x48,0x8b,0xd9,
    0x80,0x3d,0xfb,0x47,0xf6,0x02,0x00};
static const wl3_hook mod_skill_hooks[]={
    {{"ModEquipmentWindow.GetPCWithHighestWeaponsmithingSkill",0xC7E280,ws_bytes,NULL,sizeof(ws_bytes),NULL,0},15,(void *)ws_detour,&ws_original},
    {{"ModEquipmentWindow.GetPCWithHighestArmorsmithingSkill",0xC7E150,am_bytes,NULL,sizeof(am_bytes),NULL,0},15,(void *)am_detour,&am_original},
    {{"ModEquipmentWindow.DoApplyModsToActualEquipment",0xC7D7D0,apply_bytes,NULL,sizeof(apply_bytes),NULL,0},19,(void *)apply_detour,&apply_original},
};
static const wl3_offset_check mod_skill_offsets[]={
    {"","Game","localParty",MS_GAME_LOCAL_PARTY},{"","Game","remoteParty",MS_GAME_REMOTE_PARTY},
    {"","Mob","equipment",MS_MOB_EQUIPMENT},{"","Mob","faction",MS_MOB_FACTION},
    {"","Equipment","equippedItems",MS_EQUIP_ITEMS},
    {"","ItemInstance_Equipment","equipped",MS_ITEM_EQUIPPED},{"","ItemInstance_Equipment","equippedSlot",MS_ITEM_SLOT},
    {"InXile.UI.WL3","ModEquipmentWindow","equipmentInstance",MS_WIN_EQUIPMENT},
    {"InXile.UI.WL3","ModEquipmentWindow","selectedCharacter",MS_WIN_SELECTED},
};
/* Flags 0: active with MaxPlayers=2 and 3 (owner request; fix 2 is vanilla). Not mandatory, not in
 * the protocol fingerprint (no wire change). */
static wl3_feature mod_skill={"mod_skill",0,NULL,0,mod_skill_hooks,WL3_COUNT(mod_skill_hooks),
    mod_skill_offsets,WL3_COUNT(mod_skill_offsets),post,NULL,0,0,0};
WL3_REGISTER(mod_skill);

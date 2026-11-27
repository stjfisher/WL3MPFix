/* merchant_equip_guard: the merchant window's paper doll refuses to buy armor, a trinket or an implant that wouldn't
 * end up on the doll it is dropped on: one the combat equip rule wouldn't let the character equip, or one dropped on a
 * doll other than the selected character's. Every player count, single player included (flags 0); each peer guards its
 * own drops, and nothing new goes on the wire.
 *
 * Base game: dropping a merchant's item on a TradeEquipmentSlotButton buys it and equips it in one chain
 * (MerchantWindow.OnItemDroppedOnEquipmentSlot: Trade, then the take from the party inventory, then Equipment.Equip on
 * InputManager.currentSelectedPc's Mob.equipment, VA 0x180CA3A0B). TradeEquipmentSlotButton.CanAcceptDrop
 * (VA 0x1809AEB60) sends a weapon or a usable to InventoryEquipmentSlot.CanAcceptDrop, which asks
 * CombatItemEquipChecker.IsItemEquipBlockedByCombat for the doll's owner, with its error text, and then refuses, with
 * none, a doll that isn't a local player's character, but tests any other equipment with Equipment.IsEquipped and
 * IsSlotValid only. In a fight the purchase goes through, and every peer's Equipment.OnClientEquip empties the slot
 * before Equipment.CanEquip refuses the item (in a fight the rule allows only the two weapon slots, on the side's own
 * turn), so the money is spent and the item ends up nowhere. On another player's character's doll (the window shows one
 * after a portrait click or Next/Previous past the local party) the item is bought and equipped on the selected
 * character instead, and on a doll with no Equipment it is bought into a chain that equips it elsewhere or nowhere.
 *
 * Fix: the branch's Equipment null test lands on its refusal instead of IsSlotValid, and its IsEquipped call
 * (VA 0x1809AECE2) comes here. When the item isn't equipped, the drop is refused as the base test refuses a weapon:
 * with the rule's own error text if the rule blocks the equip for the doll's owner (on the selected character's own
 * doll, that character), and otherwise without a text if the doll isn't the selected character's Mob.equipment. The
 * rule is asked through its entry with the base slot test's arguments, so combat_queue's busy gate and combat_phase's
 * EQUIP gates answer as they do for the same item dropped from the inventory. */
#include "../core/framework.h"
#include "../core/il2cpp.h"
#include "merchant_equip_guard_logic.h"
#include "ui_api.h"
#include <stdbool.h>
#include <stdio.h>

#define F(t,p,o) (*(t *)((unsigned char *)(p)+(o)))
#define ITEM_INSTANCE 0x20u
#define EQUIPMENT_MOB 0x80u
#define MOB_EQUIPMENT 0xB8u
#define INPUT_SELECTED 0x58u
#define IS_EQUIPPED_RVA 0xCCB480u
#define COMBAT_RULE_RVA 0xD65930u
#define NAME_BYTES 96u

typedef bool (*is_equipped_fn)(void *equipment,void *inventory_item,const MethodInfo *m);
typedef bool (*combat_rule_fn)(void *item,void *pc,bool try_use,bool try_unequip,bool show_error,bool allow_usables,
                               const MethodInfo *m);
static wl3_feature merchant_equip_guard;
static combat_rule_fn combat_rule;
static const MethodInfo *combat_rule_m;
static Il2CppClass *input_class;
static FieldInfo *input_field;
static unsigned refused,lines_written;

typedef struct { void *item,*doll,*shown,*selected,*judged; } drop;

static void *selected_pc(void) {
    void *input=NULL;
    return wl3_static_read(input_class,input_field,&input) && input?F(void *,input,INPUT_SELECTED):NULL;
}
static drop read_drop(void *equipment,void *inventory_item) {
    drop d;
    d.item=F(void *,inventory_item,ITEM_INSTANCE);
    d.doll=equipment;
    d.shown=F(void *,equipment,EQUIPMENT_MOB);
    d.selected=selected_pc();
    d.judged=NULL;
    return d;
}
static bool lands_on_doll(const drop *d) {
    return wl3_meg_lands_on_doll(d->selected?F(void *,d->selected,MOB_EQUIPMENT):NULL,d->doll);
}
static bool rule_blocks(const drop *d) {
    return combat_rule(d->item,d->judged,false,false,true,false,combat_rule_m);
}

static const char *name_of(void *object,const char *getter,char out[NAME_BYTES]) {
    wl3_ui_utf8(object?wl3_ui_call(object,getter,0,NULL):NULL,out,NAME_BYTES);
    return out[0]?out:"?";
}
static void report(const drop *d,wl3_meg_verdict why) {
    char selected[NAME_BYTES],item[NAME_BYTES],shown[NAME_BYTES],judged[NAME_BYTES];
    wl3_log_cap_verdict line=wl3_meg_log_admit(lines_written);
    const char *last;
    const int *slot;
    const char *slot_name;
    if(line==WL3_LOG_CAP_DROP)return;
    ++lines_written;
    last=line==WL3_LOG_CAP_WRITE_LAST?"; later refusals aren't logged":"";
    slot=(const int *)wl3_ui_unbox(wl3_ui_call(d->item,"get_EquipmentSlot",0,NULL));
    slot_name=slot?wl3_meg_slot_name(*slot):NULL;
    if(why==WL3_MEG_REFUSE_OTHER_DOLL)
        wl3_log("merchant_equip_guard: %s (slot %d %s) dropped on %s's doll would be equipped on %s, so the merchant slot "
                "refuses the drop and nothing is bought (%u so far)%s",
                name_of(d->item,"get_TemplateName",item),slot?*slot:-1,slot_name?slot_name:"?",
                name_of(d->shown,"get_DisplayName",shown),
                d->selected?name_of(d->selected,"get_DisplayName",selected):"no one (nothing is selected)",refused,last);
    else
        wl3_log("merchant_equip_guard: %s can't equip %s (slot %d %s) now: the combat equip rule refuses it, so the "
                "merchant slot refuses the drop and nothing is bought (%u so far)%s",
                name_of(d->judged,"get_DisplayName",judged),name_of(d->item,"get_TemplateName",item),slot?*slot:-1,
                slot_name?slot_name:"?",refused,last);
}

static bool refuses_drop(void *equipment,void *inventory_item,const MethodInfo *m) {
    bool equipped=((is_equipped_fn)wl3_rva(IS_EQUIPPED_RVA))(equipment,inventory_item,m),lands;
    wl3_meg_verdict verdict;
    drop d;
    if(!wl3_feature_active(&merchant_equip_guard))return equipped;
    d=read_drop(equipment,inventory_item);
    lands=lands_on_doll(&d);
    /* The rule shows its error text, so it isn't asked for an equipped item, which the base game refuses without one. */
    d.judged=lands?d.selected:d.shown;
    verdict=wl3_meg_decide(equipped,lands,!equipped && rule_blocks(&d));
    switch(verdict) {
    case WL3_MEG_PASS:return false;
    case WL3_MEG_REFUSE_EQUIPPED:return true;
    case WL3_MEG_REFUSE_OTHER_DOLL:
    case WL3_MEG_REFUSE_COMBAT:++refused;report(&d,verdict);return true;
    }
    return true;
}

static int post(void) {
    const MethodInfo *equipped_m=wl3_ui_method_rva(wl3_class("","Equipment"),"IsEquipped",IS_EQUIPPED_RVA);
    combat_rule_m=wl3_ui_method_rva(wl3_class("InXile.Inventory","CombatItemEquipChecker"),"IsItemEquipBlockedByCombat",
                                    COMBAT_RULE_RVA);
    input_class=wl3_class("","InputManager");
    input_field=input_class?wl3_static_field(input_class,"instance"):NULL;
    /* refuses_drop calls the fixed IS_EQUIPPED_RVA, which a window the scan finds on another build would still reach:
     * this check is what keeps such a build from calling something else there. */
    if(!equipped_m || !combat_rule_m || !input_field) {
        wl3_log("merchant_equip_guard post_init FAIL: Equipment.IsEquipped(InventoryItem)=%p at RVA 0x%X, "
                "CombatItemEquipChecker.IsItemEquipBlockedByCombat=%p at RVA 0x%X, InputManager.instance=%p; the merchant "
                "slots keep the base game's test",(const void *)equipped_m,IS_EQUIPPED_RVA,(const void *)combat_rule_m,
                COMBAT_RULE_RVA,(void *)input_field);
        return 0;
    }
    combat_rule=(combat_rule_fn)wl3_method_pointer(combat_rule_m);
    wl3_log("merchant_equip_guard ready: the merchant window's armor, trinket and implant slots refuse a drop on a doll "
            "other than the selected character's, or one the combat equip rule blocks");
    return 1;
}

/* TradeEquipmentSlotButton.CanAcceptDrop's other-equipment branch (past the weapon and usable tests), in two windows.
 * VA 0x1809AEC9A..0x1809AECD0: mov rcx,[rip+..] (UnityEngine.Object's class); mov rsi,[rdi+90h] (the slot's
 * Equipment); the class-init test and call; xor r8d,r8d; xor edx,edx; mov rcx,rsi; call UnityEngine.Object.op_Inequality;
 * test al,al; je 0x1809AED08 (IsSlotValid), which the patch points at 0x1809AECEB, the branch's refusal. */
static const unsigned char null_test_expected[]={0x48,0x8b,0x0d,0x27,0xca,0x2d,0x03,0x48,0x8b,0xb7,0x90,0x00,0x00,0x00,0xf6,
    0x81,0x2f,0x01,0x00,0x00,0x02,0x74,0x0e,0x44,0x39,0x81,0xe0,0x00,0x00,0x00,0x75,0x05,0xe8,0x11,0x86,0x8c,0xff,0x45,0x33,
    0xc0,0x33,0xd2,0x48,0x8b,0xce,0xe8,0x14,0x66,0xb9,0x01,0x84,0xc0,0x74,0x38};
static const unsigned char null_test_refuses[]={0x74,0x1b};
/* VA 0x1809AECD0..0x1809AED08: mov rcx,[rdi+90h]; test; je (throw); xor r8d,r8d; mov rdx,rbp (the dragged
 * InventoryItem); call Equipment.IsEquipped; test al,al; je to IsSlotValid; xor al,al (the refusal); epilogue; ret. */
static const unsigned char is_equipped_expected[]={0x48,0x8b,0x8f,0x90,0x00,0x00,0x00,0x48,0x85,0xc9,0x74,0x61,0x45,0x33,0xc0,
    0x48,0x8b,0xd5,0xe8,0x99,0xc7,0x31,0x00,0x84,0xc0,0x74,0x1d,0x32,0xc0,0x48,0x8b,0x6c,0x24,0x38,0x48,0x8b,0x5c,0x24,0x30,
    0x48,0x8b,0x74,0x24,0x40,0x48,0x8b,0x7c,0x24,0x48,0x48,0x83,0xc4,0x20,0x41,0x5e,0xc3};
static const wl3_fixup is_equipped_fixups[]={{19,23,WL3_REL32}};
static const wl3_patch patches[]={
    {{"merchant_equip_guard.null_test",0x9AEC9A,null_test_expected,NULL,sizeof(null_test_expected),NULL,0},52,
     sizeof(null_test_refuses),WL3_BYTES,null_test_refuses,0,NULL},
    {{"merchant_equip_guard.is_equipped_call",0x9AECD0,is_equipped_expected,NULL,sizeof(is_equipped_expected),
      is_equipped_fixups,WL3_COUNT(is_equipped_fixups)},18,5,WL3_CALL,NULL,0,(void *)refuses_drop},
};
static const wl3_offset_check offsets[]={
    {"InXile.Inventory","InventoryItem","instance",ITEM_INSTANCE},{"","Equipment","mob",EQUIPMENT_MOB},
    {"","Mob","equipment",MOB_EQUIPMENT},{"","InputManager","currentSelectedPc",INPUT_SELECTED},
};
static const char *const deps[]={"ui_api"};
static wl3_feature merchant_equip_guard={"merchant_equip_guard",0,patches,WL3_COUNT(patches),NULL,0,offsets,
    WL3_COUNT(offsets),post,deps,WL3_COUNT(deps),0,0};
WL3_REGISTER(merchant_equip_guard);

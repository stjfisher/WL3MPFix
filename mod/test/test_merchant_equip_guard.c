/* merchant_equip_guard: the real redirected call and the patched null test inside a model of
 * TradeEquipmentSlotButton.CanAcceptDrop's other-equipment branch, driven through a model of the base game's buy-to-slot
 * chain to its end state (the party's money, the merchant's stock, the party inventory and each doll's slot): in and out
 * of a fight, on the selected character's doll and on another one, with no selection, for the Kodiak, for a doll with no
 * Equipment and for a doll whose links disagree; a control with the feature off, which loses or misplaces the item as the
 * base game does; the pure rules; the line and its cap; the off path's reads; the load-time resolution and the offset
 * table; and, with the DLL, the windows and the image's code the fix rests on.
 * Usage: test_merchant_equip_guard [GameAssembly.dll] */
#include "../src/features/merchant_equip_guard.c"
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

static int errors,checks;
#define CHECK(x) do { ++checks; if(!(x)) {printf("FAIL merchant_equip_guard line %d: %s\n",__LINE__,#x); ++errors;} } while(0)

/* The game's layout as the image reads it (test_sites checks each against the image). */
#define GAME_ITEM_INSTANCE 0x20u
#define GAME_EQUIPMENT_MOB 0x80u
#define GAME_MOB_EQUIPMENT 0xB8u
#define GAME_INPUT_SELECTED 0x58u
#define BRANCH_RVA 0x9AEC9Au
#define REFUSAL_RVA 0x9AECEBu
#define SLOT_TEST_RVA 0x9AED08u
#define PRICE 250
enum { SLOT_ARMOR_CHEST=3, SLOT_ARMOR_HELMET=28 };
typedef struct { unsigned char b[0x200]; const char *name; bool in_fight; } character;
typedef struct { unsigned char b[0x100]; const char *template_name; int slot; } item;
typedef struct { unsigned char b[0x100]; item *worn[32]; } equipment;
typedef struct { unsigned char b[0x100]; } object;
static character lyra={{0},"Lyra",false},kwon={{0},"Kwon",false},kodiak={{0},"Kodiak",false};
static item helmet={{0},"Armor_Helmet_Ranger_Tier3",SLOT_ARMOR_HELMET},old_helmet={{0},"Armor_Helmet_Ranger_Tier1",SLOT_ARMOR_HELMET};
static equipment lyra_gear,kwon_gear,kodiak_gear;
static object helmet_stock,input;

static int active=1,logs,static_reads;
static char last_line[600];
int wl3_feature_active(const wl3_feature *f) {(void)f;return active;}
void wl3_log(const char *fmt,...) {va_list a;va_start(a,fmt);vsnprintf(last_line,sizeof(last_line),fmt,a);va_end(a);++logs;}
static char equipment_class,checker_class,input_class_object,input_field_object;
static bool input_unreadable,input_null,input_missing;
Il2CppClass *wl3_class(const char *ns,const char *name) {
    if(!*ns && !strcmp(name,"Equipment"))return (Il2CppClass *)&equipment_class;
    if(!strcmp(ns,"InXile.Inventory") && !strcmp(name,"CombatItemEquipChecker"))return (Il2CppClass *)&checker_class;
    if(!*ns && !strcmp(name,"InputManager"))return (Il2CppClass *)&input_class_object;
    return NULL;
}
FieldInfo *wl3_static_field(Il2CppClass *c,const char *name) {
    return !input_missing && c==(Il2CppClass *)&input_class_object && !strcmp(name,"instance")?(FieldInfo *)&input_field_object:NULL;
}
int wl3_static_read(Il2CppClass *c,FieldInfo *f,void *out) {
    ++static_reads;
    if(input_unreadable || c!=(Il2CppClass *)&input_class_object || f!=(FieldInfo *)&input_field_object)return 0;
    *(void **)out=input_null?NULL:&input;
    return 1;
}
static bool is_character(const void *o) {return o==&lyra || o==&kwon || o==&kodiak;}
void *wl3_ui_call(void *o,const char *getter,int argc,void **args) {
    (void)argc;(void)args;
    if(is_character(o) && !strcmp(getter,"get_DisplayName"))return (void *)((character *)o)->name;
    if((o==&helmet || o==&old_helmet) && !strcmp(getter,"get_TemplateName"))return (void *)((item *)o)->template_name;
    if((o==&helmet || o==&old_helmet) && !strcmp(getter,"get_EquipmentSlot"))return &((item *)o)->slot;
    return NULL;
}
void *wl3_ui_unbox(void *o) {return o;}
void wl3_ui_utf8(void *s,char *out,size_t n) {snprintf(out,n,"%s",s?(const char *)s:"");}

static int equipped_calls;
static void *unreadable_gear;
static bool fake_is_equipped(void *gear,void *inventory_item,const MethodInfo *m) {
    item *it;
    (void)m;++equipped_calls;
    if(gear==unreadable_gear)return false;
    it=F(item *,inventory_item,GAME_ITEM_INSTANCE);
    for(int i=0;i<32;++i)if(((equipment *)gear)->worn[i]==it)return true;
    return false;
}
void *wl3_rva(DWORD rva) {return rva==IS_EQUIPPED_RVA?(void *)fake_is_equipped:NULL;}
/* CombatItemEquipChecker.IsItemEquipBlockedByCombat for armor, as reached through its entry: blocked in a fight, where
 * only the weapon slots can pass, or when busy stands in for combat_queue's gate there; not blocked with no PC. */
static struct { int calls;void *item,*pc;bool use,unequip,show,usables;const MethodInfo *m; } asked;
static bool busy;
static int texts;
static bool fake_rule(void *it,void *pc,bool use,bool unequip,bool show,bool usables,const MethodInfo *m) {
    bool blocked=pc && (((character *)pc)->in_fight || busy);
    ++asked.calls;asked.item=it;asked.pc=pc;asked.use=use;asked.unequip=unequip;asked.show=show;asked.usables=usables;asked.m=m;
    if(blocked && show)++texts;
    return blocked;
}

typedef struct {
    int money;
    bool in_stock,in_inventory,old_in_inventory;
    equipment *worn_on;
} shop;
static shop the_shop;
static equipment *gear_of(character *c) {return c==&lyra?&lyra_gear:c==&kwon?&kwon_gear:&kodiak_gear;}
static character *selected(void) {return F(character *,&input,GAME_INPUT_SELECTED);}
static uint32_t null_test_target(void) {
    const wl3_patch *p=&patches[0];
    const unsigned char *je=active?p->bytes:p->site.expected+p->offset;
    return p->site.rva+(uint32_t)p->offset+2u+(uint32_t)(int32_t)(signed char)je[1];
}
static bool other_equipment_branch_accepts(equipment *doll,object *inventory_item,int slot) {
    bool slot_valid=F(item *,inventory_item,GAME_ITEM_INSTANCE)->slot==slot;
    if(!doll)return null_test_target()==REFUSAL_RVA?false:slot_valid;
    if(refuses_drop(doll,inventory_item,NULL))return false;
    return slot_valid;
}
/* MerchantWindow.OnItemDroppedOnEquipmentSlot's chain: Trade moves the money and the item from the merchant to the
 * party, the take removes it from the party inventory, and the equip goes to InputManager.currentSelectedPc's
 * Mob.equipment (none selected: the take's completion throws before the equip), whose apply
 * (Equipment.OnClientEquip) returns the slot's item to the inventory before Equipment.CanEquip refuses in a fight. */
static void buy_to_slot(shop *s,item *it) {
    character *pc=selected();
    equipment *gear;
    s->money-=PRICE;s->in_stock=false;s->in_inventory=true;
    s->in_inventory=false;
    if(!pc)return;
    gear=F(equipment *,pc,GAME_MOB_EQUIPMENT);
    if(gear->worn[it->slot])s->old_in_inventory=true;
    gear->worn[it->slot]=NULL;
    if(pc->in_fight)return;
    gear->worn[it->slot]=it;s->worn_on=gear;
}
static bool drop_on(equipment *doll,int slot) {
    if(!other_equipment_branch_accepts(doll,&helmet_stock,slot))return false;
    buy_to_slot(&the_shop,&helmet);
    return true;
}
static void reset(character *pc) {
    memset(&the_shop,0,sizeof(the_shop));the_shop.money=1000;the_shop.in_stock=true;
    memset(&asked,0,sizeof(asked));
    memset(lyra_gear.worn,0,sizeof(lyra_gear.worn));memset(kwon_gear.worn,0,sizeof(kwon_gear.worn));
    memset(kodiak_gear.worn,0,sizeof(kodiak_gear.worn));
    lyra_gear.worn[SLOT_ARMOR_HELMET]=&old_helmet;
    F(void *,&lyra_gear,GAME_EQUIPMENT_MOB)=&lyra;F(void *,&kwon_gear,GAME_EQUIPMENT_MOB)=&kwon;F(void *,&kodiak_gear,GAME_EQUIPMENT_MOB)=&kodiak;
    F(void *,&lyra,GAME_MOB_EQUIPMENT)=&lyra_gear;F(void *,&kwon,GAME_MOB_EQUIPMENT)=&kwon_gear;F(void *,&kodiak,GAME_MOB_EQUIPMENT)=&kodiak_gear;
    F(void *,&helmet_stock,GAME_ITEM_INSTANCE)=&helmet;F(void *,&input,GAME_INPUT_SELECTED)=pc;
    lyra.in_fight=kwon.in_fight=kodiak.in_fight=false;busy=false;active=1;logs=0;last_line[0]=0;equipped_calls=0;static_reads=0;
    input_unreadable=input_null=false;texts=0;
    combat_rule=fake_rule;combat_rule_m=(const MethodInfo *)(uintptr_t)0x5A;
    input_class=(Il2CppClass *)&input_class_object;input_field=(FieldInfo *)&input_field_object;
}
static bool nothing_bought(void) {return the_shop.money==1000 && the_shop.in_stock && !the_shop.in_inventory && !the_shop.worn_on && !the_shop.old_in_inventory;}
static bool item_lost(void) {return the_shop.money==1000-PRICE && !the_shop.in_stock && !the_shop.in_inventory && !the_shop.worn_on;}
static bool bought_onto(equipment *gear) {return the_shop.money==1000-PRICE && !the_shop.in_stock && the_shop.worn_on==gear && gear->worn[SLOT_ARMOR_HELMET]==&helmet;}
static bool asked_as_the_slot_test_asks(void *pc) {
    return asked.calls==1 && asked.item==&helmet && asked.pc==pc && !asked.use && !asked.unequip && asked.show && !asked.usables &&
           asked.m==combat_rule_m;
}

static void in_a_fight_nothing_is_bought(void) {
    unsigned before=refused;
    reset(&lyra);lyra.in_fight=true;
    CHECK(!drop_on(&lyra_gear,SLOT_ARMOR_HELMET));
    CHECK(nothing_bought() && lyra_gear.worn[SLOT_ARMOR_HELMET]==&old_helmet);
    CHECK(asked_as_the_slot_test_asks(&lyra) && texts==1 && equipped_calls==1 && refused==before+1);
    CHECK(logs==1 && strstr(last_line,"merchant_equip_guard: Lyra can't equip Armor_Helmet_Ranger_Tier3 (slot 28 ArmorHelmet)") &&
          strstr(last_line,"the combat equip rule refuses it") && strstr(last_line,"nothing is bought"));
    printf("PASS merchant_equip_guard in a fight: the helmet drop is refused with the rule's text, nothing is bought, "
           "the slot keeps its helmet, the rule is asked once as the base slot test asks it, and the line names Lyra, the "
           "item, its slot and the reason\n");
}
static void control_loses_the_item(void) {
    unsigned before=refused;
    reset(&lyra);lyra.in_fight=true;active=0;
    CHECK(drop_on(&lyra_gear,SLOT_ARMOR_HELMET));
    CHECK(item_lost() && the_shop.old_in_inventory && !lyra_gear.worn[SLOT_ARMOR_HELMET]);
    CHECK(!asked.calls && equipped_calls==1 && !logs && refused==before);
    printf("PASS merchant_equip_guard control (off): the same drop is bought, the old helmet goes back to the inventory "
           "and the new one ends up nowhere, with the money spent, as in the base game\n");
}
static void out_of_a_fight_it_is_bought_and_worn(void) {
    unsigned before=refused;
    reset(&lyra);
    CHECK(drop_on(&lyra_gear,SLOT_ARMOR_HELMET) && bought_onto(&lyra_gear) && the_shop.old_in_inventory);
    CHECK(asked_as_the_slot_test_asks(&lyra) && !texts && !logs && refused==before);
    reset(&lyra);
    CHECK(!drop_on(&lyra_gear,SLOT_ARMOR_CHEST) && nothing_bought() && !logs);
    reset(&lyra);active=0;
    CHECK(drop_on(&lyra_gear,SLOT_ARMOR_HELMET) && bought_onto(&lyra_gear) && !asked.calls);
    printf("PASS merchant_equip_guard out of a fight: the drop on the selected character's doll is bought and worn, a "
           "drop on another slot is refused by the slot test, as with the feature off, and no line is written\n");
}
static void an_equipped_item_keeps_the_base_refusal(void) {
    unsigned before=refused;
    reset(&lyra);lyra.in_fight=true;lyra_gear.worn[SLOT_ARMOR_HELMET]=&helmet;
    CHECK(!drop_on(&lyra_gear,SLOT_ARMOR_HELMET) && the_shop.money==1000 && the_shop.in_stock);
    CHECK(!asked.calls && !logs && refused==before);
    reset(&lyra);lyra_gear.worn[SLOT_ARMOR_HELMET]=&helmet;active=0;
    CHECK(!drop_on(&lyra_gear,SLOT_ARMOR_HELMET) && the_shop.money==1000 && !asked.calls && equipped_calls==1);
    reset(&lyra);kwon_gear.worn[SLOT_ARMOR_HELMET]=&helmet;
    CHECK(!drop_on(&kwon_gear,SLOT_ARMOR_HELMET) && !asked.calls && !logs && refused==before);
    printf("PASS merchant_equip_guard equipped: an item the doll wears is refused by IsEquipped, without asking the rule "
           "or writing a line, on any doll and with the feature on or off\n");
}
static void another_characters_doll_is_refused(void) {
    unsigned before=refused;
    reset(&lyra);
    CHECK(!drop_on(&kwon_gear,SLOT_ARMOR_HELMET) && nothing_bought() && !kwon_gear.worn[SLOT_ARMOR_HELMET] &&
          lyra_gear.worn[SLOT_ARMOR_HELMET]==&old_helmet);
    CHECK(asked_as_the_slot_test_asks(&kwon) && !texts && refused==before+1 && logs==1 &&
          strstr(last_line,"merchant_equip_guard: Armor_Helmet_Ranger_Tier3 (slot 28 ArmorHelmet) dropped on Kwon's doll would be "
                           "equipped on Lyra, so the merchant slot refuses the drop and nothing is bought"));
    reset(&lyra);lyra.in_fight=true;
    CHECK(!drop_on(&kwon_gear,SLOT_ARMOR_HELMET) && nothing_bought() && asked_as_the_slot_test_asks(&kwon) && !texts &&
          strstr(last_line,"dropped on Kwon's doll"));
    reset(&lyra);kwon.in_fight=true;
    CHECK(!drop_on(&kwon_gear,SLOT_ARMOR_HELMET) && nothing_bought() && !kwon_gear.worn[SLOT_ARMOR_HELMET] &&
          asked_as_the_slot_test_asks(&kwon) && texts==1 && refused==before+3 &&
          strstr(last_line,"merchant_equip_guard: Kwon can't equip Armor_Helmet_Ranger_Tier3 (slot 28 ArmorHelmet) now: the "
                           "combat equip rule refuses it"));
    reset(&lyra);lyra.in_fight=kwon.in_fight=true;
    CHECK(!drop_on(&kwon_gear,SLOT_ARMOR_HELMET) && nothing_bought() && asked_as_the_slot_test_asks(&kwon) && texts==1 &&
          strstr(last_line,"Kwon can't equip"));
    reset(&lyra);active=0;
    CHECK(drop_on(&kwon_gear,SLOT_ARMOR_HELMET) && bought_onto(&lyra_gear) && !kwon_gear.worn[SLOT_ARMOR_HELMET] && !logs);
    printf("PASS merchant_equip_guard another doll: armor dropped on Kwon's doll while Lyra is selected is refused, and "
           "the rule is asked for Kwon as the base slot test asks it for a weapon: with the rule's text when Kwon is in a "
           "fight, else with none, and a line naming both characters; with the feature off it is bought and worn by "
           "Lyra\n");
}
static void with_no_selection_the_drop_is_refused(void) {
    reset(NULL);
    CHECK(!drop_on(&lyra_gear,SLOT_ARMOR_HELMET) && nothing_bought() && asked_as_the_slot_test_asks(&lyra) && !texts &&
          strstr(last_line,"dropped on Lyra's doll would be equipped on no one (nothing is selected)"));
    reset(NULL);lyra.in_fight=true;
    CHECK(!drop_on(&lyra_gear,SLOT_ARMOR_HELMET) && nothing_bought() && asked_as_the_slot_test_asks(&lyra) && texts==1 &&
          strstr(last_line,"Lyra can't equip"));
    reset(&lyra);input_unreadable=true;
    CHECK(!drop_on(&lyra_gear,SLOT_ARMOR_HELMET) && nothing_bought() && strstr(last_line,"no one (nothing is selected)"));
    reset(&lyra);input_null=true;
    CHECK(!drop_on(&lyra_gear,SLOT_ARMOR_HELMET) && nothing_bought() && strstr(last_line,"no one (nothing is selected)"));
    reset(NULL);active=0;
    CHECK(drop_on(&lyra_gear,SLOT_ARMOR_HELMET) && item_lost() && lyra_gear.worn[SLOT_ARMOR_HELMET]==&old_helmet);
    printf("PASS merchant_equip_guard no selection (none selected, InputManager unreadable or null): the drop is refused, "
           "with the rule's text when the doll's owner is in a fight, and nothing is bought; with the feature off it is "
           "bought and lost, as the take's completion throws before the equip\n");
}
static void the_kodiak_is_a_character_like_the_others(void) {
    reset(&kodiak);
    CHECK(drop_on(&kodiak_gear,SLOT_ARMOR_HELMET) && bought_onto(&kodiak_gear) && asked_as_the_slot_test_asks(&kodiak) && !logs);
    reset(&kodiak);kodiak.in_fight=true;
    CHECK(!drop_on(&kodiak_gear,SLOT_ARMOR_HELMET) && nothing_bought() && asked_as_the_slot_test_asks(&kodiak) &&
          strstr(last_line,"Kodiak can't equip"));
    reset(&kodiak);
    CHECK(!drop_on(&lyra_gear,SLOT_ARMOR_HELMET) && nothing_bought() && asked_as_the_slot_test_asks(&lyra) &&
          strstr(last_line,"dropped on Lyra's doll would be equipped on Kodiak"));
    printf("PASS merchant_equip_guard Kodiak: selected, its own doll takes a drop out of a fight and the rule refuses one "
           "in a fight; another doll is refused while it is selected\n");
}
static void the_equipment_the_equip_lands_on_decides(void) {
    reset(&lyra);F(void *,&kwon_gear,GAME_EQUIPMENT_MOB)=&lyra;
    CHECK(!drop_on(&kwon_gear,SLOT_ARMOR_HELMET) && nothing_bought() && !kwon_gear.worn[SLOT_ARMOR_HELMET] &&
          strstr(last_line,"dropped on Lyra's doll would be equipped on Lyra"));
    reset(&lyra);lyra.in_fight=true;F(void *,&lyra_gear,GAME_EQUIPMENT_MOB)=&kwon;
    CHECK(!drop_on(&lyra_gear,SLOT_ARMOR_HELMET) && nothing_bought() && asked_as_the_slot_test_asks(&lyra) && texts==1 &&
          strstr(last_line,"merchant_equip_guard: Lyra can't equip"));
    printf("PASS merchant_equip_guard links: when a doll's character and a character's Equipment disagree, the Equipment "
           "the equip lands on decides: a doll that isn't Lyra's Mob.equipment is refused though it names Lyra, and on "
           "Lyra's own doll the rule is asked for Lyra though the doll names Kwon\n");
}
static void a_doll_that_follows_the_selection_is_never_refused(void) {
    character *each[]={&lyra,&kwon,&kodiak};
    for(int i=0;i<3;++i) {
        reset(each[i]);
        CHECK(drop_on(gear_of(each[i]),SLOT_ARMOR_HELMET) && bought_onto(gear_of(each[i])) && !logs);
    }
    printf("PASS merchant_equip_guard single player: a doll that is the selected character's, as the window keeps it "
           "there, takes the drop for each character\n");
}
static void a_doll_with_no_equipment_is_refused(void) {
    reset(&lyra);
    CHECK(!drop_on(NULL,SLOT_ARMOR_HELMET) && nothing_bought() && !equipped_calls && !asked.calls);
    reset(&lyra);lyra.in_fight=true;
    CHECK(!drop_on(NULL,SLOT_ARMOR_HELMET) && nothing_bought());
    reset(&lyra);active=0;
    CHECK(drop_on(NULL,SLOT_ARMOR_HELMET) && bought_onto(&lyra_gear) && !equipped_calls);
    reset(NULL);active=0;
    CHECK(drop_on(NULL,SLOT_ARMOR_HELMET) && item_lost());
    printf("PASS merchant_equip_guard no Equipment: the null test lands on the branch's refusal, so nothing is bought; "
           "with the feature off the slot test takes it, and the item lands on the selected character or is lost\n");
}
static void the_entry_answer_is_followed(void) {
    reset(&lyra);busy=true;
    CHECK(!drop_on(&lyra_gear,SLOT_ARMOR_HELMET) && nothing_bought() && asked_as_the_slot_test_asks(&lyra) && logs==1);
    printf("PASS merchant_equip_guard entry: the rule entry's answer decides the drop, with no condition of the guard's "
           "own (a no from the stand-in for the queue's busy gate refuses it)\n");
}
static void the_line_is_capped(void) {
    unsigned before=refused,lines=0;
    reset(&lyra);lyra.in_fight=true;lines_written=0;
    for(unsigned i=0;i<WL3_MEG_LOG_LIMIT+10;++i) {
        int seen=logs;
        CHECK(!drop_on(i%2?&kwon_gear:&lyra_gear,SLOT_ARMOR_HELMET));
        if(logs>seen)++lines;
        if(i==WL3_MEG_LOG_LIMIT-1)CHECK(strstr(last_line,"later refusals aren't logged")!=NULL);
    }
    CHECK(lines==WL3_MEG_LOG_LIMIT && refused==before+WL3_MEG_LOG_LIMIT+10 && nothing_bought());
    lines_written=0;
    printf("PASS merchant_equip_guard cap: %u lines over both refusals, the last saying later ones aren't logged; every "
           "refusal still refuses and is counted\n",WL3_MEG_LOG_LIMIT);
}
static void the_off_path_reads_no_field(void) {
    unsigned char *page=VirtualAlloc(NULL,4096,MEM_COMMIT|MEM_RESERVE,PAGE_NOACCESS);
    bool faulted=false,refused_drop=true;
    reset(&lyra);active=0;unreadable_gear=page;
    __try {
        refused_drop=refuses_drop(page,page+0x800,NULL);
    } __except(EXCEPTION_EXECUTE_HANDLER) {
        faulted=true;
    }
    CHECK(page && !faulted && !refused_drop && equipped_calls==1 && !static_reads && !asked.calls && !logs);
    unreadable_gear=NULL;
    if(page)VirtualFree(page,0,MEM_RELEASE);
    printf("PASS merchant_equip_guard off: with the feature off the call returns IsEquipped's answer without reading the "
           "item, the doll or InputManager\n");
}
static void test_rules(void) {
    CHECK(wl3_meg_decide(false,true,false)==WL3_MEG_PASS && wl3_meg_decide(false,true,true)==WL3_MEG_REFUSE_COMBAT);
    CHECK(wl3_meg_decide(false,false,false)==WL3_MEG_REFUSE_OTHER_DOLL && wl3_meg_decide(false,false,true)==WL3_MEG_REFUSE_COMBAT);
    CHECK(wl3_meg_decide(true,true,false)==WL3_MEG_REFUSE_EQUIPPED && wl3_meg_decide(true,true,true)==WL3_MEG_REFUSE_EQUIPPED &&
          wl3_meg_decide(true,false,false)==WL3_MEG_REFUSE_EQUIPPED && wl3_meg_decide(true,false,true)==WL3_MEG_REFUSE_EQUIPPED);
    CHECK(wl3_meg_lands_on_doll(&lyra_gear,&lyra_gear) && !wl3_meg_lands_on_doll(&lyra_gear,&kwon_gear) &&
          !wl3_meg_lands_on_doll(NULL,&lyra_gear) && !wl3_meg_lands_on_doll(NULL,NULL));
    CHECK(!strcmp(wl3_meg_slot_name(3),"ArmorChest") && !strcmp(wl3_meg_slot_name(4),"Trinket") &&
          !strcmp(wl3_meg_slot_name(9),"CyberneticImplant") && !strcmp(wl3_meg_slot_name(26),"ArmorLegs") &&
          !strcmp(wl3_meg_slot_name(27),"ArmorFace") && !strcmp(wl3_meg_slot_name(28),"ArmorHelmet") && !wl3_meg_slot_name(1));
    CHECK(wl3_meg_log_admit(0)==WL3_LOG_CAP_WRITE && wl3_meg_log_admit(WL3_MEG_LOG_LIMIT-1)==WL3_LOG_CAP_WRITE_LAST &&
          wl3_meg_log_admit(WL3_MEG_LOG_LIMIT)==WL3_LOG_CAP_DROP);
    printf("PASS merchant_equip_guard rules: refuse an equipped item, then one the rule blocks, then a drop that wouldn't "
           "land on the doll; only the selected character's own Equipment is the doll's; the six slot names; the line "
           "cap\n");
}

typedef struct { void *code; } fake_method;
static fake_method equipped_method={(void *)fake_is_equipped},rule_method={(void *)fake_rule};
static enum { RESOLVE_ALL, NO_IS_EQUIPPED, NO_RULE, NO_INPUT, RESOLVE_CASES } unresolved;
const MethodInfo *wl3_ui_method_rva(Il2CppClass *c,const char *name,DWORD rva) {
    if(c==(Il2CppClass *)&equipment_class && !strcmp(name,"IsEquipped") && rva==IS_EQUIPPED_RVA && unresolved!=NO_IS_EQUIPPED)
        return (const MethodInfo *)&equipped_method;
    if(c==(Il2CppClass *)&checker_class && !strcmp(name,"IsItemEquipBlockedByCombat") && rva==COMBAT_RULE_RVA && unresolved!=NO_RULE)
        return (const MethodInfo *)&rule_method;
    return NULL;
}
void *wl3_method_pointer(const MethodInfo *m) {return m?((const fake_method *)m)->code:NULL;}
static void test_post(void) {
    static const wl3_offset_check expected[]={
        {"InXile.Inventory","InventoryItem","instance",GAME_ITEM_INSTANCE},{"","Equipment","mob",GAME_EQUIPMENT_MOB},
        {"","Mob","equipment",GAME_MOB_EQUIPMENT},{"","InputManager","currentSelectedPc",GAME_INPUT_SELECTED}};
    combat_rule=NULL;combat_rule_m=NULL;input_field=NULL;unresolved=RESOLVE_ALL;
    CHECK(post() && combat_rule==fake_rule && combat_rule_m==(const MethodInfo *)&rule_method && input_field==(FieldInfo *)&input_field_object &&
          strstr(last_line,"merchant_equip_guard ready"));
    for(unresolved=NO_IS_EQUIPPED;unresolved<RESOLVE_CASES;++unresolved) {
        input_missing=unresolved==NO_INPUT;
        CHECK(!post() && strstr(last_line,"merchant_equip_guard post_init FAIL"));
    }
    unresolved=RESOLVE_ALL;input_missing=false;
    CHECK(merchant_equip_guard.flags==0 && WL3_COUNT(patches)==2 && !merchant_equip_guard.hooks && WL3_COUNT(deps)==1 &&
          !strcmp(deps[0],"ui_api"));
    CHECK(merchant_equip_guard.offsets==offsets && merchant_equip_guard.offset_count==WL3_COUNT(expected) &&
          WL3_COUNT(offsets)==WL3_COUNT(expected));
    for(size_t i=0;i<WL3_COUNT(expected) && i<WL3_COUNT(offsets);++i)
        CHECK(!strcmp(offsets[i].namespaze,expected[i].namespaze) && !strcmp(offsets[i].klass,expected[i].klass) &&
              !strcmp(offsets[i].field,expected[i].field) && offsets[i].expected==expected[i].expected);
    printf("PASS merchant_equip_guard post-init: Equipment.IsEquipped(InventoryItem) and the combat equip rule at their "
           "RVAs and InputManager.instance; any miss fails the feature; flags 0, two patches, ui_api; the offset table "
           "checks every field the redirect reads\n");
}

static int read_image(FILE *f,uint32_t rva,unsigned char *out,size_t n) {
    unsigned char header[4096];uint32_t pe,count,optional,i;
    if(_fseeki64(f,0,SEEK_SET) || fread(header,1,sizeof(header),f)!=sizeof(header))return 0;
    pe=*(uint32_t *)(header+0x3c);count=*(uint16_t *)(header+pe+6);optional=*(uint16_t *)(header+pe+20);
    for(i=0;i<count;i++) {
        unsigned char *s=header+pe+24+optional+40*i;uint32_t vsize=*(uint32_t *)(s+8),va=*(uint32_t *)(s+12),raw=*(uint32_t *)(s+20);
        if(rva>=va && rva+n<=va+vsize)return !_fseeki64(f,(long long)raw+(rva-va),SEEK_SET) && fread(out,1,n,f)==n;
    }
    return 0;
}
static uint32_t rel32_target(uint32_t at,const unsigned char *bytes,size_t opcode) {
    int32_t rel;memcpy(&rel,bytes+opcode+1,4);return at+(uint32_t)opcode+5u+(uint32_t)rel;
}
static uint32_t jcc32_target(uint32_t at,const unsigned char *bytes,size_t opcode) {
    int32_t rel;memcpy(&rel,bytes+opcode+2,4);return at+(uint32_t)opcode+6u+(uint32_t)rel;
}
static uint32_t jcc8_target(uint32_t at,const unsigned char *bytes,size_t opcode) {
    return at+(uint32_t)opcode+2u+(uint32_t)(int32_t)(signed char)bytes[opcode+1];
}
/* TradeEquipmentSlotButton.CanAcceptDrop: mov rbp,rax (the dragged InventoryItem); test; je; mov rdx,[rax+20h] (its
 * item). */
static const unsigned char dragged_item[]={0x48,0x8b,0xe8,0x48,0x85,0xc0,0x0f,0x84,0x24,0x01,0x00,0x00,0x48,0x8b,0x50,0x20};
/* The weapon test's and the usable test's jne to the call into InventoryEquipmentSlot.CanAcceptDrop. */
static const unsigned char weapon_test[]={0x84,0xc9,0x49,0x8b,0xc0,0x48,0x0f,0x45,0xc3,0x48,0x85,0xc0,0x0f,0x85,0xc9,0x00,0x00,0x00};
static const unsigned char usable_test[]={0x84,0xc0,0x4c,0x0f,0x45,0xc3,0x4d,0x85,0xc0,0x0f,0x85,0x90,0x00,0x00,0x00};
static const unsigned char base_call[]={0x45,0x33,0xc9,0x4d,0x8b,0xc6,0x48,0x8b,0xd6,0x48,0x8b,0xcf,0xe8,0x15,0xd8,0x0f,0x00,0xeb,0xb0};
/* IsSlotValid's path: xor edx,edx; mov rcx,rbx; call ItemInstance_Equipment.get_EquipmentSlot. */
static const unsigned char slot_test[]={0x33,0xd2,0x48,0x8b,0xcb,0xe8,0x1e,0xc3,0x33,0x00};
/* InventoryEquipmentSlot.CanAcceptDrop's rule call: GetOwnerPC; [rsp+30h]=0 (the MethodInfo); r9d=0 (tryUnequip);
 * [rsp+28h]=0 (allowUsablesInCombat); r8d=0 (tryUse); rdx=the owner; [rsp+20h]=1 (showErrorMessage); rcx=the item;
 * r14=the owner; call the rule; test al,al; jne to the refusal. */
static const unsigned char base_rule_call[]={0x33,0xd2,0x48,0x8b,0xcf,0xe8,0x19,0x24,0xf5,0xff,0x48,0x89,0x6c,0x24,0x30,0x45,0x33,
    0xc9,0x40,0x88,0x6c,0x24,0x28,0x45,0x33,0xc0,0x48,0x8b,0xd0,0xc6,0x44,0x24,0x20,0x01,0x49,0x8b,0xcc,0x4c,0x8b,0xf0,0xe8,0xd6,
    0x92,0x2b,0x00,0x84,0xc0,0x0f,0x85,0x61,0x01,0x00,0x00};
/* InventoryEquipmentSlot.CanAcceptDrop after the rule: test r14 (the owner); call Pc.IsLocalPlayer; test al,al; je to
 * the same refusal (no message call between). */
static const unsigned char base_local_test[]={0x4d,0x85,0xf6,0x0f,0x84,0x7b,0x01,0x00,0x00,0x33,0xd2,0x49,0x8b,0xce,0xe8,0x6b,0x7d,
    0xd4,0xff,0x84,0xc0,0x0f,0x84,0x46,0x01,0x00,0x00};
/* <OnItemDroppedOnEquipmentSlot>b__1: InputManager.instance; .currentSelectedPc ([rax+58h]); its Mob.equipment
 * ([rax+0B8h]); the slot; the item captured at the drop; jmp Equipment.Equip(ItemInstance_Equipment, slot, bool). */
static const unsigned char landing[]={0x48,0x8b,0x00,0x48,0x85,0xc0,0x74,0x33,0x48,0x8b,0x40,0x58,0x48,0x85,0xc0,0x74,0x2a,0x48,
    0x8b,0x53,0x18,0x48,0x85,0xd2,0x74,0x21,0x48,0x8b,0x88,0xb8,0x00,0x00,0x00,0x48,0x85,0xc9,0x74,0x15,0x44,0x8b,0x43,0x10,0x45,
    0x33,0xc9,0x48,0x8b,0x52,0x20,0x48,0x83,0xc4,0x20,0x5b,0xe9,0x82,0x1f,0x02,0x00};
/* MerchantWindow.OnPCSelected: InputManager.instance; .currentSelectedPc; call UpdateForPCSelected(it, false). */
static const unsigned char follows_selection[]={0x48,0x8b,0x80,0xb8,0x00,0x00,0x00,0x48,0x8b,0x10,0x48,0x85,0xd2,0x74,0x46,0x48,
    0x8b,0x52,0x58,0x45,0x33,0xc9,0x45,0x33,0xc0,0x48,0x8b,0xcb,0xe8,0xf3,0x1d,0x00,0x00};
/* MerchantWindow.UpdateForPCSelected: the doll's Equipment is GetComponent<Equipment>() of the pc (kept in rsi), then
 * partyMemberEquipment ([rbx+0E8h]).SetEquipmentSet(it). */
static const unsigned char doll_component[]={0x48,0x8b,0x15,0x1c,0x84,0x1e,0x03,0xe8,0x1f,0x5d,0x9e,0x00,0x48,0x8b,0xf0,0x48,0x85,
    0xc0,0x0f,0x84,0x67,0x02,0x00,0x00};
static const unsigned char doll_set[]={0x48,0x8b,0x8b,0xe8,0x00,0x00,0x00,0x48,0x85,0xc9,0x0f,0x84,0x03,0x02,0x00,0x00,0x45,0x33,
    0xc0,0x48,0x8b,0xd6,0xe8,0xa4,0xc8,0xf9,0xff};
/* InventoryWindow.PopulateData's doll is the character's Mob.equipment: mov rdx,[rdx+0B8h]; call SetEquipmentSet. */
static const unsigned char inventory_doll[]={0x48,0x8b,0x92,0xb8,0x00,0x00,0x00,0x45,0x33,0xc0,0xe8,0x5f,0x9a,0xf4,0xff};
/* SpawnerUtility.OnClientInitializeSpawnedCar: GameObject.GetComponent<Equipment>()'s MethodInfo; call it; store the
 * result in the car's Mob.equipment ([rdi+0B8h]); the write barrier; test it; Equipment.set_Mob(it, the car). */
static const unsigned char car_equipment[]={0x48,0x8b,0x15,0xe5,0x29,0x0c,0x01,0x48,0x8b,0xcd,0xe8,0xf5,0xf4,0x8c,0xfe,0x48,0x8b,
    0xd0,0x48,0x89,0x87,0xb8,0x00,0x00,0x00,0x48,0x8d,0x8f,0xb8,0x00,0x00,0x00,0xe8,0xaf,0xe0,0x76,0xfd,0x48,0x8b,0x8f,0xb8,0x00,
    0x00,0x00,0x48,0x85,0xc9,0x0f,0x84,0x6c,0x02,0x00,0x00,0x45,0x33,0xc0,0x48,0x8b,0xd7,0xe8,0x64,0x21,0x15,0xfe};
/* Equipment.CacheInventory (this in rbx): mov rdx,[rbx+80h] (Equipment.mob); mov [rsp+30h],rdi; test rdx,rdx; je;
 * mov r8,[rip+..] (Pc_TypeInfo, for its type test of that field). */
static const unsigned char equipment_owner[]={0x48,0x8b,0x93,0x80,0x00,0x00,0x00,0x48,0x89,0x7c,0x24,0x30,0x48,0x85,0xd2,0x0f,0x84,
    0xcd,0x00,0x00,0x00,0x4c,0x8b,0x05,0xa8,0x0e,0xf6,0x02};
static bool image_has(FILE *f,uint32_t rva,const unsigned char *bytes,size_t n) {
    unsigned char got[128];
    return n<=sizeof(got) && read_image(f,rva,got,n) && !memcmp(got,bytes,n);
}
static void test_sites(const char *path) {
    FILE *f=NULL;const wl3_patch *a=&patches[0],*b=&patches[1];
    if(!path){printf("SKIP merchant_equip_guard site: no GameAssembly.dll given\n");return;}
    if(fopen_s(&f,path,"rb") || !f){printf("FAIL merchant_equip_guard: cannot open %s\n",path);++errors;return;}
    CHECK(a->site.rva==BRANCH_RVA && image_has(f,a->site.rva,a->site.expected,a->site.length) && !a->site.mask && !a->site.fixup_count);
    CHECK(b->site.rva==a->site.rva+a->site.length && image_has(f,b->site.rva,b->site.expected,b->site.length) && !b->site.mask);
    CHECK(a->site.rva==0x9AEC8Bu+(uint32_t)sizeof(usable_test) && a->site.expected[7]==0x48 && a->site.expected[10]==0x90);
    CHECK(a->kind==WL3_BYTES && a->length==2 && a->bytes==null_test_refuses && a->site.expected[a->offset]==0x74 &&
          jcc8_target(a->site.rva,a->site.expected,a->offset)==SLOT_TEST_RVA && a->bytes[0]==0x74 &&
          jcc8_target(a->site.rva+(uint32_t)a->offset,a->bytes,0)==REFUSAL_RVA && a->offset+a->length==a->site.length);
    CHECK(rel32_target(a->site.rva,a->site.expected,45)==0x25452E0u && a->site.expected[44]==0xce);
    CHECK(REFUSAL_RVA>=b->site.rva && b->site.expected[REFUSAL_RVA-b->site.rva]==0x32 && b->site.expected[REFUSAL_RVA-b->site.rva+1]==0xc0 &&
          b->site.expected[b->site.length-1]==0xc3 && jcc8_target(b->site.rva,b->site.expected,25)==SLOT_TEST_RVA &&
          REFUSAL_RVA==b->site.rva+27u && image_has(f,SLOT_TEST_RVA,slot_test,sizeof(slot_test)));
    CHECK(b->kind==WL3_CALL && b->length==5 && b->site.expected[b->offset]==0xE8 && rel32_target(b->site.rva,b->site.expected,b->offset)==IS_EQUIPPED_RVA);
    CHECK(b->site.fixup_count==1 && b->site.fixups[0].offset==b->offset+1 && b->site.fixups[0].end==b->offset+5 && b->site.fixups[0].kind==WL3_REL32);
    CHECK(b->site.rva+b->offset==0x9AECE2u && b->site.expected[b->offset-3]==0x48 && b->site.expected[b->offset-2]==0x8b && b->site.expected[b->offset-1]==0xd5);
    CHECK(image_has(f,0x9AEBBBu,dragged_item,sizeof(dragged_item)) && dragged_item[15]==GAME_ITEM_INSTANCE);
    CHECK(image_has(f,0x9AEC4Fu,weapon_test,sizeof(weapon_test)) && jcc32_target(0x9AEC4Fu,weapon_test,12)==0x9AED2Au);
    CHECK(image_has(f,0x9AEC8Bu,usable_test,sizeof(usable_test)) && jcc32_target(0x9AEC8Bu,usable_test,9)==0x9AED2Au);
    CHECK(image_has(f,0x9AED2Au,base_call,sizeof(base_call)) && rel32_target(0x9AED2Au,base_call,12)==0xAAC550u);
    CHECK(image_has(f,0xAAC62Du,base_rule_call,sizeof(base_rule_call)) && rel32_target(0xAAC62Du,base_rule_call,40)==COMBAT_RULE_RVA &&
          rel32_target(0xAAC62Du,base_rule_call,5)==0x9FEA50u && jcc32_target(0xAAC62Du,base_rule_call,47)==0xAAC7C3u);
    CHECK(image_has(f,0xAAC662u,base_local_test,sizeof(base_local_test)) && rel32_target(0xAAC662u,base_local_test,14)==0x7F43E0u &&
          jcc32_target(0xAAC662u,base_local_test,21)==0xAAC7C3u);
    CHECK(image_has(f,0xCA3A03u,landing,sizeof(landing)) && landing[11]==GAME_INPUT_SELECTED && landing[29]==GAME_MOB_EQUIPMENT &&
          rel32_target(0xCA3A03u,landing,54)==0xCC59C0u);
    CHECK(image_has(f,0xA61AACu,follows_selection,sizeof(follows_selection)) && follows_selection[18]==GAME_INPUT_SELECTED &&
          rel32_target(0xA61AACu,follows_selection,28)==0xA638C0u);
    CHECK(image_has(f,0xA639F5u,doll_component,sizeof(doll_component)) && rel32_target(0xA639F5u,doll_component,7)==0x1449720u &&
          image_has(f,0xA63A61u,doll_set,sizeof(doll_set)) && rel32_target(0xA63A61u,doll_set,22)==0xA00320u);
    CHECK(image_has(f,0xAB68B2u,inventory_doll,sizeof(inventory_doll)) && inventory_doll[3]==GAME_MOB_EQUIPMENT &&
          rel32_target(0xAB68B2u,inventory_doll,10)==0xA00320u);
    {
        int32_t method;memcpy(&method,car_equipment+3,4);
        CHECK(image_has(f,0x2B82D7Cu,car_equipment,sizeof(car_equipment)) && 0x2B82D83u+(uint32_t)method==0x3C45768u &&
              rel32_target(0x2B82D7Cu,car_equipment,10)==0x1452280u && car_equipment[21]==GAME_MOB_EQUIPMENT &&
              car_equipment[28]==GAME_MOB_EQUIPMENT && rel32_target(0x2B82D7Cu,car_equipment,59)==0xCD4F20u);
    }
    {
        int32_t type_info;memcpy(&type_info,equipment_owner+24,4);
        CHECK(image_has(f,0xCC1464u,equipment_owner,sizeof(equipment_owner)) && equipment_owner[3]==GAME_EQUIPMENT_MOB &&
              0xCC1480u+(uint32_t)type_info==0x3C22328u);
    }
    CHECK(dragged_item[15]==ITEM_INSTANCE && landing[11]==INPUT_SELECTED && landing[29]==MOB_EQUIPMENT && inventory_doll[3]==MOB_EQUIPMENT &&
          equipment_owner[3]==EQUIPMENT_MOB);
    fclose(f);
    printf("PASS merchant_equip_guard site: both windows match the image, the null test's patched je lands on the "
           "branch's refusal instead of IsSlotValid, and the call goes to Equipment.IsEquipped; the weapon and usable "
           "tests go to InventoryEquipmentSlot.CanAcceptDrop, which asks the rule at RVA 0x%X with the guard's arguments "
           "for the doll's owner, refuses a block, then refuses a non-local owner with no text; the item is "
           "InventoryItem+0x%X and the doll's character Equipment+0x%X; the equip lands on InputManager+0x%X's "
           "Mob.equipment (+0x%X); the window's doll is the character's GetComponent<Equipment>, the inventory window's "
           "its Mob.equipment, and a spawned car's Mob.equipment is set from GetComponent<Equipment>; the window follows "
           "the selection\n",COMBAT_RULE_RVA,GAME_ITEM_INSTANCE,GAME_EQUIPMENT_MOB,GAME_INPUT_SELECTED,GAME_MOB_EQUIPMENT);
}

int main(int argc,char **argv) {
    setvbuf(stdout,NULL,_IONBF,0);
    test_rules();
    in_a_fight_nothing_is_bought();control_loses_the_item();out_of_a_fight_it_is_bought_and_worn();
    an_equipped_item_keeps_the_base_refusal();another_characters_doll_is_refused();with_no_selection_the_drop_is_refused();
    the_kodiak_is_a_character_like_the_others();the_equipment_the_equip_lands_on_decides();
    a_doll_that_follows_the_selection_is_never_refused();
    a_doll_with_no_equipment_is_refused();the_entry_answer_is_followed();the_line_is_capped();the_off_path_reads_no_field();
    test_post();test_sites(argc>1?argv[1]:NULL);
    if(errors){printf("merchant_equip_guard tests: %d failures of %d checks\n",errors,checks);return 1;}
    printf("PASS merchant_equip_guard: %d checks\n",checks);
    return 0;
}

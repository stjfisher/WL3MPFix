/* mod_skill_barter (t59): Barter uses the best value in the WHOLE party, like t31's weapon/armor modding,
 * while the host's "Party-wide skills" option is on (default on; mod_options_settings.c).
 *
 * Evidence (re/out/t59_barter_*.c, disassembly of re/GameAssembly.dll):
 * - Barter (Skill 220) is read for prices only in PlayerPartyTradeParty.CalculatePriceMultipliers
 *   (0x111C820). It walks Game.localParty (+0x68) only, B = Math.Max(0, GetSkill(220)) and writes
 *   sellValueMultiplier (+0x28) = (0.0f+sellBonus/100f+1.0f) + (float)B*0.5f and
 *   buyValueMultiplier (+0x2C) = Mathf.Max((1.0f-buyBonus/100f) - (float)B*0.01f, 0)
 *   (0x18111C88B..0x18111CA2E; constants 100.0f@182F65C5C, 1.0f@182F65C40, 0.01f@182F65C20, 0.5f@182F65C3C).
 *   Every shown price, CanPlayerAfford and the actual Transfer use these two fields of the trade object;
 *   the trading peer computes the amount and the host only checks the source has enough money
 *   (CurrencyOwner.TransferTo 0xD67040 -> GlobalEventInfo_CurrencyOwnerTransferingTo). So when every peer
 *   applies the same whole-party B, the price shown is the price paid, for whoever trades.
 * - ItemTooltipElementController.GetBarterSkillMultiplierForLocalParty(bool) (0xF5E770): cosmetic
 *   "+X%/-X%" text from the same localParty best: f=(float)B*(selling?0.5f:0.01f); f>0 ?
 *   GUIUtils.GetFormattedText_UI(0x868,(int)(f*100f),selling?"+":"-") : "" (0x180F5E8A1..0x180F5E936).
 * - Merchant.UnlockTopShelfItemsIfNeeded (0x1118850, only caller MerchantWindow.PopulateData) unlocks
 *   barter-locked stock when InputManager.currentSelectedPc (+0x58) has GetSkill(220) >= requirement; that is
 *   its only read of the selected PC (re/out/t59_barter_merchant.c:1-85). The unlock is the replicated
 *   GlobalEventInfo_SetMerchantTopShelfItemUnlocked.
 * Hooks:
 * 1. CalculatePriceMultipliers: post-hook. Only when the fields are exactly vanilla's zero-bonus result for the
 *    local best L (no price-modifier provider exists, unverified) and the party best B > L, the fields are
 *    recomputed for B with the same single-precision operations, so all peers get bit-identical floats.
 *    Otherwise vanilla values stay (logged once).
 * 2. Tooltip text: the same formula with B.
 * 3. Top shelf: while the original runs, InputManager.currentSelectedPc is the party's best barterer when that
 *    beats the selected PC; restored in a __finally (vanilla can throw an NRE in this method).
 * Option off, single player with an equal best, or any lookup failure: vanilla. No wire, save or fingerprint change.
 * Flags 0 (also 2P). Depends on mod_skill for the party-best walk (wl3_mod_skill_best). */
#include "own_internal.h"
#include "ui_api.h"
#include "mod_options_api.h"
#include "mod_skill_api.h"
#include <string.h>
#define BARTER 220
static wl3_feature mod_skill_barter;
static void (*prices_original)(void *,const MethodInfo *);
static void *(*tip_original)(void *,bool,const MethodInfo *);
static void (*shelf_original)(void *,const MethodInfo *);
static const MethodInfo *format_m;
static Il2CppClass *input_class;
static int warned_bonus,last_l=-2,last_b=-2;
static int on(void) {return wl3_feature_active(&mod_skill_barter) && wl3_mo_party_skills();}
static int best(int local_only,void **pc) {int v=-1;void *p=wl3_mod_skill_best(BARTER,local_only,&v);if(pc)*pc=p;return v>0?v:0;}
static float sell_for(int b) {volatile float s=(float)b;s=s*0.5f;s=s+1.0f;return s;}
static float buy_for(int b) {volatile float t=(float)b,u=1.0f;t=t*0.01f;u=u-t;return u>0.0f?u:0.0f;}
static void prices_detour(void *self,const MethodInfo *m) {
    int l,b;float s,u;
    prices_original(self,m);
    if(!on() || !self)return;
    l=best(1,NULL);b=best(0,NULL);if(b<=l)return;
    s=OF(float,self,0x28);u=OF(float,self,0x2C);
    {float vs=sell_for(l),vu=buy_for(l);if(memcmp(&s,&vs,4) || memcmp(&u,&vu,4)) {
        if(!warned_bonus){warned_bonus=1;wl3_log("mod_skill_barter: price multipliers are not the plain barter formula (sell %.4f buy %.4f, local barter %d); vanilla prices kept",s,u,l);}
        return;
    }}
    OF(float,self,0x28)=sell_for(b);OF(float,self,0x2C)=buy_for(b);
    if(l!=last_l || b!=last_b){last_l=l;last_b=b;wl3_log("mod_skill_barter: trade prices use party barter %d (local best %d)",b,l);}
}
static void *tip_detour(void *self,bool selling,const MethodInfo *m) {
    void *vanilla=tip_original(self,selling,m),*args[3],*r;int l,b,value,id=0x868;volatile float f;
    if(!on())return vanilla;
    l=best(1,NULL);b=best(0,NULL);if(b<=l || !format_m)return vanilla;
    f=(float)b;f=f*(selling?0.5f:0.01f);if(!(f>0.0f))return vanilla;
    f=f*100.0f;value=(int)f;
    args[0]=&id;args[1]=&value;args[2]=wl3_string_new(selling?"+":"-");
    r=wl3_ui_invoke(format_m,NULL,args);return r?r:vanilla;
}
static void shelf_detour(void *self,const MethodInfo *m) {
    void *input=NULL,*selected=NULL,*pc=NULL;int b,mine=-1;
    if(!on() || !input_class || !wl3_static_get(input_class,"instance",&input) || !input ||
       !(selected=OF(void *,input,0x58)) || (b=best(0,&pc))<=0 || !pc || pc==selected) {shelf_original(self,m);return;}
    mine=wl3_mod_skill_of(selected,BARTER);
    if(mine<0 || b<=mine || !wl3_store_reference(input,(void **)((char *)input+0x58),pc)) {shelf_original(self,m);return;}
    __try {shelf_original(self,m);}
    __finally {
        if(OF(void *,input,0x58)==pc)(void)wl3_store_reference(input,(void **)((char *)input+0x58),selected);
    }
}
static int post(void) {
    Il2CppClass *gui=wl3_class("InXile.UI","GUIUtils"),*k;
    Il2CppClass *(*parent)(Il2CppClass *)=(Il2CppClass *(*)(Il2CppClass *))wl3_il2cpp_export("il2cpp_class_get_parent");
    void *(*field)(Il2CppClass *,const char *)=(void *(*)(Il2CppClass *,const char *))wl3_il2cpp_export("il2cpp_class_get_field_from_name");
    format_m=gui?wl3_ui_method_rva(gui,"GetFormattedText_UI",0xE749F0):NULL;
    for(k=wl3_class("","InputManager");k && parent && field && !input_class;k=parent(k))if(field(k,"instance"))input_class=k; /* MonoBehaviourSingleton<InputManager> */
    if(!format_m || !input_class){wl3_log("mod_skill_barter: GUIUtils/InputManager unresolved; vanilla barter kept");return 0;}
    wl3_log("mod_skill_barter ready: with Party-wide skills on, prices, the barter tooltip and top-shelf unlocks use the party's best Barter");
    return 1;
}
/* mod/tools/hookgen.py --min 5 --expect 24; each RVA has exactly one method (re/allmethods.tsv). */
static const unsigned char prices_bytes[]={0x48,0x89,0x74,0x24,0x20,0x41,0x56,0x48,0x83,0xec,0x30,0x80,0x3d,0xb5,0x82,0xac,0x02,0x00,0x4c,0x8b,0xf1,0x75,0x12,0x8b};
static const unsigned char tip_bytes[]={0x48,0x89,0x5c,0x24,0x10,0x48,0x89,0x6c,0x24,0x18,0x56,0x48,0x83,0xec,0x20,0x80,0x3d,0x82,0x51,0xc8,0x02,0x00,0x0f,0xb6};
static const unsigned char shelf_bytes[]={0x48,0x89,0x5c,0x24,0x10,0x56,0x48,0x83,0xec,0x20,0x80,0x3d,0x7b,0xc2,0xac,0x02,0x00,0x48,0x8b,0xf1,0x75,0x12,0x8b,0x0d};
static const wl3_hook hooks[]={
    {{"InXile.Merchants.PlayerPartyTradeParty$$CalculatePriceMultipliers",0x111C820,prices_bytes,NULL,sizeof(prices_bytes),NULL,0},5,(void *)prices_detour,&prices_original},
    {{"InXile.UI.WL3.Controllers.ItemTooltipElementController$$GetBarterSkillMultiplierForLocalParty",0xF5E770,tip_bytes,NULL,sizeof(tip_bytes),NULL,0},5,(void *)tip_detour,&tip_original},
    {{"InXile.Merchants.Merchant$$UnlockTopShelfItemsIfNeeded",0x1118850,shelf_bytes,NULL,sizeof(shelf_bytes),NULL,0},5,(void *)shelf_detour,&shelf_original},
};
static const wl3_offset_check offsets[]={
    {"InXile.Merchants","PlayerPartyTradeParty","sellValueMultiplier",0x28},{"InXile.Merchants","PlayerPartyTradeParty","buyValueMultiplier",0x2C},
    {"","InputManager","currentSelectedPc",0x58}
};
static const char *const deps[]={"mod_skill","mod_options"};
static wl3_feature mod_skill_barter={"mod_skill_barter",0,NULL,0,hooks,WL3_COUNT(hooks),offsets,WL3_COUNT(offsets),post,deps,WL3_COUNT(deps),0,0};
WL3_REGISTER(mod_skill_barter);

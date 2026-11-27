/* The doctor's raise is the pair at 0x18115B610 / 0x18115B61D in d__299; its heal list is the call at 0x18115B871.
 * HealWithDoctorPcList (0xB48890) answers NULL without LevelInfo.Current, and otherwise starts d__298 on it, which
 * heals the list to full, waits for every heal's callback and then removes every effect
 * StatusEffectInstance.get_RemovedByDoctors marks (re/out/s10heal_more.c:1-75, s10heal_scripts.c:541-728). */
#include "../core/framework.h"
#include "doctor.h"
#include "ui_api.h"
#include <stdbool.h>

static const MethodInfo *set_state_m,*rpc_state_m,*heal_list_m;

int wl3_doctor_bind(void) {
    Il2CppClass *mob=wl3_class("","Mob");
    if(!set_state_m)set_state_m=wl3_ui_method_rva(mob,"SetState",0x831190);
    if(!rpc_state_m)rpc_state_m=wl3_ui_method_rva(mob,"CallRpcSetState",0x813100);
    if(!heal_list_m)heal_list_m=wl3_ui_method_rva(wl3_class("","InXileScripts"),"HealWithDoctorPcList",0xB48890);
    return set_state_m && rpc_state_m && heal_list_m;
}
int wl3_doctor_raise(void *pc) {
    uint8_t alive=0;bool server=false;void *args[2];
    if(!pc || !set_state_m || !rpc_state_m)return 0;
    args[0]=&alive;args[1]=&server;
    if(!wl3_ui_invoke_checked(set_state_m,pc,args,NULL))return 0;
    return wl3_ui_invoke_checked(rpc_state_m,pc,args,NULL);
}
void *wl3_doctor_heal(void *pcs) {
    void *args[1],*coroutine=NULL;
    if(!pcs || !heal_list_m)return NULL;
    args[0]=pcs;
    return wl3_ui_invoke_checked(heal_list_m,NULL,args,&coroutine)?coroutine:NULL;
}

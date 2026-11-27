/* revive_portrait: refreshes a character's portraits the moment it is revived, so the incapacitated skull can't outlive
 * the revive. Flags 0 (1P, 2P and 3P); each peer refreshes its own HUD, no wire change.
 *
 * - PartyPortraitElement shows the skull (incapacitatedIndicator) only for Mob.mobState 3, and changes it only in
 *   OnCanvasEnable or in DoUpdateMobStateIndicators (0xA17240), which HP, PCModified and combat events queue 0.25 s of
 *   game time ahead. Pc.SetState_Alive (0x7FBBA0) publishes no event, and Unity's OnDisable cancels a queued update
 *   for good. So the update is called here, synchronously, at the end of SetState_Alive.
 * - The same update draws a living PC below 1 hp as downed (marker and red tint). A doctor revives a bled-out PC at
 *   hp < 1 and heals it about a second later, so such a PC is refreshed once more when its hp reaches 1: at the end of
 *   Pc.Heal_Client (0x7F0CC0, the RpcHeal receiver), or of a later SetState_Alive from Mob.OnDeserialize, which writes
 *   hp before the state.
 * - Portraits: every active PartyPortraitPanel (Object.FindObjectsOfType), local and remote, plus ui_presentation's
 *   copied panels, which may be hidden. The update only sets properties and child activity, which Unity allows on an
 *   inactive or faded element. It returns early while the crafting window (window type 0x33) is open.
 * - SetState_Alive is protected virtual. Its callers (Mob.SetState, Mob.RpcSetState and its inlined copy in
 *   Mob.InvokeRpcRpcSetState, Mob.OnDeserialize) run on the main thread, like Pc.Heal_Client, so nothing here locks.
 * Failure: a byte or offset mismatch leaves the feature uninstalled (vanilla); unresolved methods fail post_init. */
#include "../core/framework.h"
#include "../game/fields.h"
#include "../game/players.h"
#include "ui_api.h"
#include <intrin.h>
#include <stdarg.h>
#include <stdbool.h>
#include <stdio.h>
#pragma intrinsic(_ReturnAddress)

#define MOB_STATE 0x10Cu
#define TARGETABLE_HP 0x38u
#define CRAFTING_WINDOW 0x33   /* WeirdScienceWindow.GetWindowType */
#define MAX_PANELS 32
#define MAX_PORTRAITS 16

typedef void (*alive_fn)(void *,bool,const MethodInfo *);
typedef void (*heal_client_fn)(void *,void *,int32_t,bool,const MethodInfo *);
static wl3_feature revive_portrait;
static alive_fn alive_original;
static heal_client_fn heal_client_original;
static const MethodInfo *update_m,*is_open_m,*find_all_m,*netid_m;
static Il2CppClass *panel_class,*remote_class;
static const void *(*class_type)(Il2CppClass *);
static void *(*type_object)(const void *);
static Il2CppClass *(*object_class)(void *);
static wl3_ui_revive_pending pending;
static unsigned logs;
enum {LOCAL,REMOTE,COPY};

static void note(const char *fmt,...) {
    char text[480];va_list ap;
    if(logs>=500)return;
    va_start(ap,fmt);_vsnprintf_s(text,sizeof(text),_TRUNCATE,fmt,ap);va_end(ap);
    wl3_log("revive_portrait: %s",text);
    if(++logs==500)wl3_log("revive_portrait: 500 lines logged, further lines suppressed");
}
static bool boxed_bool(void *boxed) {void *v=wl3_ui_unbox(boxed);return v && *(bool *)v;}
static uint32_t netid(void *mob) {
    void *boxed=NULL;
    if(!mob || !wl3_ui_invoke_checked(netid_m,mob,NULL,&boxed))return 0;
    boxed=wl3_ui_unbox(boxed);return boxed?*(uint32_t *)boxed:0u;
}
static void caller_text(void *ret,char *out,size_t size) {
    DWORD rva=wl3_rva_of(ret);
    if(rva)_snprintf_s(out,size,_TRUNCATE,"GA+0x%X",(unsigned)rva);
    else _snprintf_s(out,size,_TRUNCATE,"outside");
}
static int add_panel(void **panels,int *kinds,int n,void *panel,int kind) {
    int i;
    if(!panel || n>=MAX_PANELS || !wl3_ui_alive(panel))return n;
    for(i=0;i<n;i++)if(panels[i]==panel)return n;
    panels[n]=panel;kinds[n]=kind;return n+1;
}
static void refresh(void *pc,wl3_ui_revive_reason reason,int old_state,int new_state,int hp,int waiting,const char *via,void *ret) {
    void *panels[MAX_PANELS],*copies[8],*all=NULL,*args[1],*type;
    int kinds[MAX_PANELS],n=0,i,j,count,copy_count,done[3]={0},hidden=0,unsubscribed=0,stale=0,dead=0,failed=0,window=CRAFTING_WINDOW;
    uint32_t root=0,id=netid(pc);char caller[32];
    copy_count=wl3_ui_copied_panels(copies,(int)WL3_COUNT(copies));
    for(i=0;i<copy_count;i++)n=add_panel(panels,kinds,n,copies[i],COPY);
    args[0]=type=type_object(class_type(panel_class));
    if(type && wl3_ui_invoke_checked(find_all_m,NULL,args,&all) && all)root=wl3_gc_handle(all,0);
    if(root) {
        size_t k,total=*(size_t *)((unsigned char *)all+0x18);
        for(k=0;k<total && k<64;k++) {
            void *p=*(void **)((unsigned char *)all+0x20+k*sizeof(void *));
            n=add_panel(panels,kinds,n,p,p && object_class(p)==remote_class?REMOTE:LOCAL);
        }
    }
    for(i=0;i<n;i++) {
        void *list=wl3_ui_get(panels[i],"activePortraits");
        if(kinds[i]==COPY && !boxed_bool(wl3_ui_call(wl3_ui_call(panels[i],"get_gameObject",0,NULL),"get_activeInHierarchy",0,NULL)))hidden++;
        count=wl3_ui_count(list);
        for(j=0;j<count && j<MAX_PORTRAITS;j++) {
            void *element=wl3_ui_item(list,j),*shown=wl3_ui_get(element,"pc"),*subscriptions;bool subscribed=true;
            if(!shown)continue;
            if(shown!=pc){if(!wl3_ui_alive(shown))dead++;else if(id && netid(shown)==id)stale++;continue;}
            subscriptions=wl3_ui_get(element,"eventSubscriptions");
            if(subscriptions && wl3_ui_read(subscriptions,"amSubscribed",&subscribed) && !subscribed)unsubscribed++;
            if(wl3_ui_invoke_checked(update_m,element,NULL,NULL))done[kinds[i]]++;else failed++;
        }
    }
    if(root)wl3_gc_free(root);
    args[0]=&window;caller_text(ret,caller,sizeof(caller));
    note("%s via %s net=%u owner=%d state=%d->%d hp=%d caller=%s refreshed local=%d remote=%d copy=%d (copies %d, hidden %d) "
         "unsubscribed=%d stale_pc=%d destroyed_pc=%d failed=%d crafting_open=%d waiting_for_hp=%d",
         reason==WL3_UI_REVIVE_REVIVED?"revive":"hp restored",via,id,WL3_FIELD(int,pc,WL3_MOB_FACTION),old_state,new_state,hp,caller,
         done[LOCAL],done[REMOTE],done[COPY],copy_count,hidden,unsubscribed,stale,dead,failed,boxed_bool(wl3_ui_invoke(is_open_m,NULL,args)),waiting);
}
static void after(void *pc,int old_state,const char *via,void *ret) {
    ULONGLONG now=GetTickCount64();
    int new_state=(int)WL3_FIELD(uint8_t,pc,MOB_STATE),hp=WL3_FIELD(int32_t,pc,TARGETABLE_HP),waiting;
    wl3_ui_revive_step step=wl3_ui_revive_refresh(old_state,new_state,hp,wl3_ui_revive_pending_has(&pending,pc,now));
    if(step.wait_for_hp)waiting=wl3_ui_revive_pending_set(&pending,pc,now);
    else {wl3_ui_revive_pending_clear(&pending,pc);waiting=0;}
    if(step.refresh!=WL3_UI_REVIVE_NONE)refresh(pc,step.refresh,old_state,new_state,hp,waiting,via,ret);
}
static void alive_detour(void *pc,bool is_server,const MethodInfo *m) {
    int old_state;
    if(!pc || !wl3_feature_active(&revive_portrait)){alive_original(pc,is_server,m);return;}
    old_state=(int)WL3_FIELD(uint8_t,pc,MOB_STATE);
    alive_original(pc,is_server,m);
    after(pc,old_state,"SetState_Alive",_ReturnAddress());
}
/* Pc.Heal_Client revives a PC in state 1 or 3 itself, through SetState_Alive, which already refreshed it. Passing the
 * state from before the call would refresh it a second time. */
static void heal_client_detour(void *pc,void *healer,int32_t amount,bool print,const MethodInfo *m) {
    heal_client_original(pc,healer,amount,print,m);
    if(pc && wl3_feature_active(&revive_portrait))after(pc,(int)WL3_FIELD(uint8_t,pc,MOB_STATE),"Heal_Client",_ReturnAddress());
}
static int post(void) {
    Il2CppClass *pc=wl3_class("","Pc");
    panel_class=wl3_class("InXile.UI.WL3","PartyPortraitPanel");remote_class=wl3_class("InXile.UI.WL3","RemotePartyPortraitPanel");
    update_m=wl3_ui_method_rva(wl3_class("InXile.UI.WL3","PartyPortraitElement"),"DoUpdateMobStateIndicators",0xA17240);
    is_open_m=wl3_ui_method_rva(wl3_class("InXile.UI.WL3","WindowUtil"),"IsOpen",0xF93810);
    find_all_m=wl3_ui_method_rva(wl3_class("UnityEngine","Object"),"FindObjectsOfType",0x2544090);
    netid_m=wl3_method(wl3_class("UnityEngine.Networking","NetworkBehaviour"),"get_netId",0);
    class_type=(const void *(*)(Il2CppClass *))wl3_il2cpp_export("il2cpp_class_get_type");
    type_object=(void *(*)(const void *))wl3_il2cpp_export("il2cpp_type_get_object");
    object_class=(Il2CppClass *(*)(void *))wl3_il2cpp_export("il2cpp_object_get_class");
    if(!panel_class || !remote_class || !update_m || !is_open_m || !find_all_m || !netid_m || !class_type || !type_object || !object_class ||
       !wl3_ui_method_rva(pc,"SetState_Alive",0x7FBBA0) || !wl3_ui_method_rva(pc,"Heal_Client",0x7F0CC0)) {
        wl3_log("revive_portrait post_init FAIL: method binding");return 0;
    }
    return 1;
}
/* hookgen.py --expect 23, one alias: mov [rsp+8],rbx; push rdi; sub rsp,40h; cmp byte [rip+338B0CEh],0;
 * movzx edi,dl; mov rbx,rcx. 5 stolen, no fixups. */
static const unsigned char alive_bytes[]={0x48,0x89,0x5c,0x24,0x08,0x57,0x48,0x83,0xec,0x40,0x80,0x3d,0xce,0xb0,0x38,0x03,0x00,0x0f,0xb6,0xfa,0x48,0x8b,0xd9};
/* hookgen.py --expect 23, one alias: push rbx; sub rsp,30h; mov rbx,rcx; mov qword [rsp+20h],0;
 * call Mob.Heal_Client. 6 stolen, no fixups. */
static const unsigned char heal_client_bytes[]={0x40,0x53,0x48,0x83,0xec,0x30,0x48,0x8b,0xd9,0x48,0xc7,0x44,0x24,0x20,0x00,0x00,0x00,0x00,0xe8,0xd9,0x26,0x03,0x00};
static const wl3_hook hooks[]={
    {{"Pc.SetState_Alive",0x7FBBA0,alive_bytes,NULL,sizeof(alive_bytes),NULL,0},5,(void *)alive_detour,&alive_original},
    {{"Pc.Heal_Client",0x7F0CC0,heal_client_bytes,NULL,sizeof(heal_client_bytes),NULL,0},6,(void *)heal_client_detour,&heal_client_original}
};
static const wl3_offset_check offsets[]={
    {"","Mob","<mobState>k__BackingField",MOB_STATE},{"","Targetable","hp",TARGETABLE_HP},{"","Mob","faction",WL3_MOB_FACTION}
};
static const char *const deps[]={"ui_api"};
static wl3_feature revive_portrait={"revive_portrait",0,NULL,0,hooks,WL3_COUNT(hooks),offsets,WL3_COUNT(offsets),post,deps,WL3_COUNT(deps),0,0};
WL3_REGISTER(revive_portrait);

#include "../core/il2cpp.h"
#include "../game/players.h"
#include "../game/netmsg.h"
#include "own_api.h"
#include "identity_events.h"
#include <string.h>
#define F(t,o,n) (*(t *)((char *)(o)+(n)))
static wl3_feature identity_rejoin;
static Il2CppClass *lobby_parent,*transition_parent,*server_class,*save_parent,*game_parent;
static const MethodInfo *reenter_method,*snapshot_m,*convert_m,*start_m,*stop_m,*stream_m,*header_m,*transfer_m,*scene_name_m,*level_load_m;
static const MethodInfo *sender_reset_m;
static Il2CppObject *(*invoke)(const MethodInfo *,void *,void **,Il2CppObject **);
static int phase;
static uint32_t candidate_root,work_root,name_root,scene_root;
static ULONGLONG deadline;
static bool busy_owned;
/* Observations are scoped to this exact iterator and sender transaction. A
 * negative IEnumerator state (or finishedTransactions entry) is NOT success. */
static bool conversion_ended,transfer_ended,transfer_success,work_fault;
static int transfer_id=-1;
static wl3_player transfer_peers[3];
static size_t transfer_peer_count;
static int (*owner_checkpoint)(int,uint32_t);
static uint32_t owner_token,owner_sequence;
static ULONGLONG owner_deadline;
void wl3_identity_set_owner_checkpoint(int (*callback)(int,uint32_t)) {owner_checkpoint=callback;}
static bool checkpoint_required(void) {
    wl3_feature *const *p;
    for(p=wl3_registry_begin();p<wl3_registry_end();++p)if(*p && !strcmp((*p)->name,"own_save"))return true;
    return false;
}
static bool owner_action(int action,uint32_t token) {
    if(!token)return false;
    if(action==WL3_REJOIN_OWNER_BEGIN) {
        if(owner_token)return owner_token==token;
        if(!owner_checkpoint && checkpoint_required())return false;
    } else if(owner_token!=token)return false;
    if(owner_checkpoint && !owner_checkpoint(action,token))return false;
    owner_token=action==WL3_REJOIN_OWNER_BEGIN?token:0;
    owner_deadline=GetTickCount64()+200000;
    return true;
}
static bool owner_broadcast(int action,uint32_t token) {
    unsigned char wire[5];int sent;
    wire[0]=(unsigned char)action;memcpy(wire+1,&token,4);
    sent=wl3_netmsg_broadcast_to_clients(0x7ea1,wire,sizeof(wire),NULL);
    return sent>=0 && sent==wl3_player_faction_count()-1;
}
static void owner_receive(void *conn,const unsigned char *data,size_t n) {
    uint32_t token;
    if(!wl3_feature_active(&identity_rejoin) || n!=5 || wl3_netmsg_sender_faction(conn)!=0)return;
    if(data[0]<WL3_REJOIN_OWNER_BEGIN || data[0]>WL3_REJOIN_OWNER_ABORT)return;
    memcpy(&token,data+1,4);
    if(!token || (data[0]!=WL3_REJOIN_OWNER_BEGIN && token!=owner_token))return;
    if(!owner_action(data[0],token)) {
        const MethodInfo *m=wl3_method(wl3_class("UnityEngine.Networking","NetworkConnection"),"Disconnect",0);
        Il2CppObject *ex=NULL;
        wl3_fail_closed("rejoin ownership checkpoint failed; restart required");
        if(conn && m)invoke(m,conn,NULL,&ex); /* Never accept save data without rollback support. */
    }
}
void wl3_identity_rejoin_disconnected(void) {
    wl3_own_creation_resume_finish(false);
    if(owner_token && !owner_action(WL3_REJOIN_OWNER_ABORT,owner_token))
        wl3_fail_closed("rejoin ownership rollback failed on disconnect");
}
static void finish_owner(bool commit) {
    uint32_t token=owner_token;int action=commit?WL3_REJOIN_OWNER_COMMIT:WL3_REJOIN_OWNER_ABORT;
    if(!token)return;
    if(!owner_broadcast(action,token) && commit)wl3_fail_closed("rejoin ownership commit broadcast failed");
    if(!owner_action(action,token))wl3_fail_closed("rejoin ownership checkpoint cleanup failed");
}
static bool (*transfer_step_original)(void *,const MethodInfo *);
static bool (*convert_step_original)(void *,const MethodInfo *);
static bool (*sender_update_original)(void *,const MethodInfo *);
/* UI consumes one read-only tick after the native sender update through this
 * transaction-call wrapper; it does not install an overlapping entry hook. */
void wl3_ui_poll_save_waiting(void);
void wl3_identity_no_save_waiting_poll(void) {}
#pragma comment(linker,"/alternatename:wl3_ui_poll_save_waiting=wl3_identity_no_save_waiting_poll")
static bool sender_update_native(void *self,const MethodInfo *m) {
    return sender_update_original(self,m); /* ui_waiting observes the shared Update entry. */
}
static bool same_peers(void) {
    wl3_player now[3];size_t i,n=wl3_players_snapshot(now,3);
    if(n!=transfer_peer_count || n<2)return false;
    for(i=0;i<n;++i)if(now[i].connection!=transfer_peers[i].connection ||
       now[i].connection_id!=transfer_peers[i].connection_id ||
       strcmp(now[i].reference,transfer_peers[i].reference) ||
       (now[i].faction!=0 && wl3_netmsg_sender_faction((void *)now[i].connection)!=now[i].faction))return false;
    return true;
}
static bool convert_step_detour(void *self,const MethodInfo *m) {
    bool result=false,returned=false,ours=candidate_root && phase==1 && self==wl3_gc_target(work_root);
    __try {result=convert_step_original(self,m);returned=true;}
    __finally {if(ours) {if(!returned)work_fault=true;else if(!result)conversion_ended=true;}}
    return result;
}
static bool transfer_step_detour(void *self,const MethodInfo *m) {
    bool result=false,returned=false,ours=candidate_root && phase==2 && self==wl3_gc_target(work_root);
    __try {result=transfer_step_original(self,m);returned=true;}
    __finally {if(ours) {if(!returned)work_fault=true;else if(!result)transfer_ended=true;}}
    return result;
}
static bool sender_update_detour(void *self,const MethodInfo *m) {
    void *save=NULL,*list,*array,*sender=NULL,*iterator;int n,id;uint32_t root=0;
    bool result=false,returned=false;
    if(!candidate_root || phase!=2 || !(iterator=wl3_gc_target(work_root)) ||
       !wl3_static_get(save_parent,"instance",&save) || !save || F(void *,save,0x80)!=self)
        return sender_update_native(self,m);
    id=F(int,iterator,0x44);
    if(transfer_id<0)transfer_id=id;
    list=F(void *,self,0x30);array=list?F(void *,list,0x10):NULL;n=list?F(int,list,0x18):0;
    if(array && n>0 && (size_t)n<=F(size_t,array,0x18))sender=F(void *,array,0x20);
    if(id<0 || id!=transfer_id || !sender || F(int,sender,0x14)!=id || !same_peers())work_fault=true;
    else root=wl3_gc_handle(sender,0);
    if(!root)work_fault=true;
    __try {result=sender_update_native(self,m);returned=true;}
    __finally {
        if(!returned)work_fault=true;
        if(root) {
            sender=wl3_gc_target(root);
            /* Sender Finished is reached only after validation callbacks. The
             * frozen roster excludes t04's retired-peer quorum shortcut here. */
            if(returned && !work_fault && F(int,sender,0x14)==transfer_id &&
               F(int,sender,0x24)==6 && F(int,sender,0x20)==(int)transfer_peer_count &&
               F(int,sender,0x28)>=(int)transfer_peer_count && same_peers()) {
                transfer_success=true;
                wl3_log("identity_rejoin verified transaction=%d validation quorum=%zu",transfer_id,transfer_peer_count);
            }
            wl3_gc_free(root);
        }
    }
    return result;
}
/* Main-thread integration seam: native SendInProgress clears before our
 * completed-transfer tick begins fade-down, while incoming IDs are already live. */
int wl3_identity_rejoin_is_transferring(void) {
    return wl3_feature_active(&identity_rejoin) && candidate_root && phase>=1;
}
static void (*approve_original)(void *,const MethodInfo *);
static void (*inventory_leave_original)(void *,void *,const MethodInfo *);
void wl3_identity_rounds_tick(void);
static void inventory_leave_detour(void *self,void *event,const MethodInfo *method) {
    void *manager=NULL,*lobby,*local,*player;
    if(!wl3_feature_active(&identity_rejoin)) { inventory_leave_original(self,event,method);return; }
    player=event?F(void *,event,0x10):NULL;
    if(player && !F(bool,player,0x32) &&
       wl3_static_get(lobby_parent,"instance",&manager) && manager) {
        lobby=F(void *,manager,0x18);local=lobby?F(void *,lobby,0x30):NULL;
        if(local && player!=local) {
            wl3_log("identity_rejoin preserved shared party inventory on remote guest departure");return;
        }
    }
    inventory_leave_original(self,event,method);
}
static void approve_detour(void *event,const MethodInfo *method) {
    void *manager=NULL,*lobby,*local,*player;
    approve_original(event,method);
    if(!wl3_feature_active(&identity_rejoin) || !event)return;
    player=F(void *,event,0x10);
    if(!player || F(int,player,0x14)!=0)return;
    if(!wl3_static_get(lobby_parent,"instance",&manager) || !manager)return;
    lobby=F(void *,manager,0x18);local=lobby?F(void *,lobby,0x30):NULL;
    if(!local || !F(bool,local,0x32) || F(int,local,0x10)!=5)return;
    /* Let identity binding finish before any targeted explanation: ordinary
     * registry traffic is deliberately queued until assignment on the guest. */
    if(candidate_root) { wl3_log("identity_rejoin another join is pending; retaining vanilla rejection");return; }
    candidate_root=wl3_gc_handle(player,0);if(!candidate_root)return;
    if(!wl3_rejoin_events_begin(F(void *,player,0x28))) {wl3_gc_free(candidate_root);candidate_root=0;return;}
    conversion_ended=transfer_ended=transfer_success=work_fault=false;transfer_id=-1;
    F(int,player,0x14)=2;phase=0;deadline=GetTickCount64()+180000;
    wl3_log("identity_rejoin pending approval Unknown -> Approved; identity/version and creation-stage checks precede any snapshot");
}
static void clear_work(void) {
    wl3_rejoin_events_finish(false);
    void *save=NULL;
    if(save_parent && wl3_static_get(save_parent,"instance",&save) && save) {
        if(work_root && stop_m) { void *args[1]={wl3_gc_target(work_root)};Il2CppObject *ex=NULL;invoke(stop_m,save,args,&ex); }
        if(phase==2 && busy_owned && sender_reset_m && F(void *,save,0x80)) {
            Il2CppObject *ex=NULL;invoke(sender_reset_m,F(void *,save,0x80),NULL,&ex);
            if(ex)wl3_log("identity_rejoin sender reset raised during abort cleanup");
        }
        if(busy_owned)F(bool,save,0x44)=false;
    }
    busy_owned=false;
    if(work_root)wl3_gc_free(work_root);
    if(name_root)wl3_gc_free(name_root);
    if(scene_root)wl3_gc_free(scene_root);
    work_root=name_root=scene_root=0;
}
static void fail_join(const char *why) {
    void *player=wl3_gc_target(candidate_root),*conn=player?F(void *,player,0x28):NULL;
    const MethodInfo *m=wl3_method(wl3_class("UnityEngine.Networking","NetworkConnection"),"Disconnect",0);
    wl3_log("identity_rejoin failed: %s; phase=%d transaction=%d ended=%d success=%d fault=%d; aborting joining peer",why,phase,transfer_id,transfer_ended,transfer_success,work_fault);
    clear_work();wl3_own_creation_resume_finish(false);finish_owner(false);if(candidate_root)wl3_gc_free(candidate_root);candidate_root=0;phase=0;
    if(conn && m)((void (*)(void *,const MethodInfo *))wl3_method_pointer(m))(conn,m);
}
static bool start_work(void *manager,void *iterator) {
    void *args[1]={iterator};Il2CppObject *exception=NULL;
    if(work_root)wl3_gc_free(work_root);
    work_root=iterator?wl3_gc_handle(iterator,0):0;
    if(!work_root)return false;
    invoke(start_m,manager,args,&exception);return !exception;
}
void wl3_identity_rejoin_tick(void) {
    bool active=false;void *player,*manager=NULL,*transition=NULL,*save=NULL;
    wl3_identity_rounds_tick();
    wl3_own_creation_resume_tick();
    if(owner_token && GetTickCount64()>owner_deadline)wl3_identity_rejoin_disconnected();
    if(!wl3_feature_active(&identity_rejoin) || !candidate_root)return;
    wl3_static_get(server_class,"s_Active",&active);
    player=wl3_gc_target(candidate_root);
    if(!active || !player || F(int,player,0x10)==0) { fail_join("joining reference disconnected or server stopped");return; }
    if(work_fault || !wl3_rejoin_events_healthy()) {fail_join("snapshot/transfer exception, transaction mismatch, event queue failure or lost quorum");return;}
    if(GetTickCount64()>deadline) { fail_join("snapshot/transfer/reentry timeout");return; }
    if(phase==3) {
        if(F(int,player,0x10)==5) {
            if(!wl3_rejoin_events_finish(true)) {fail_join("deferred scene-event replay failed");return;}
            wl3_log("identity_rejoin returning reference reached gameplay after world transfer");wl3_own_creation_resume_finish(true);finish_owner(true);clear_work();wl3_gc_free(candidate_root);candidate_root=0;phase=0;
        }
        return;
    }
    if(F(int,player,0x10)!=3 || wl3_faction_for_connection(F(void *,player,0x28))<0)return;
    if(!wl3_static_get(lobby_parent,"instance",&manager) || !manager)return;
    if(!wl3_static_get(transition_parent,"instance",&transition) || !transition)return;
    if(!wl3_static_get(save_parent,"instance",&save) || !save)return;
    if(phase==0) {
        void *game=NULL,*scene_name;
        void *data=NULL,*info=NULL,*args[5],*iterator;bool mid=true;Il2CppObject *ex=NULL;uint32_t data_root,info_root;
        if(F(bool,save,0x41) || F(bool,save,0x44))return;
        if(!owner_token) {
            ++owner_sequence;if(!owner_sequence)++owner_sequence;
            if(!owner_action(WL3_REJOIN_OWNER_BEGIN,owner_sequence) || !owner_broadcast(WL3_REJOIN_OWNER_BEGIN,owner_sequence)) {
                fail_join("owner-map checkpoint unavailable or could not reach every peer");return;
            }
        }
        {int result=wl3_own_creation_resume_begin(owner_sequence);
         if(!result) {fail_join("creation state capture/broadcast failed");return;}
         if(result<0)return;}
        /* Scene.get_name metadata resolves to a boxed-value adjustor thunk
         * (23C120 reads this+10), not a raw int-handle receiver. Use Game's
         * authoritative string getter and retain it across asynchronous work. */
        if(!wl3_static_get(game_parent,"instance",&game) || !game) { fail_join("game scene context unavailable");return; }
        scene_name=invoke(scene_name_m,game,NULL,&ex);
        scene_root=scene_name?wl3_gc_handle(scene_name,0):0;
        if(ex || !scene_root) { fail_join("game scene name unavailable");return; }
        F(bool,save,0x44)=true;busy_owned=true;
        name_root=wl3_gc_handle((Il2CppObject *)wl3_string_new("WL3MPFix rejoin snapshot"),0);
        if(!name_root) { fail_join("snapshot name allocation failed");return; }
        args[0]=scene_name;args[1]=&mid;args[2]=wl3_gc_target(name_root);args[3]=&data;args[4]=&info;
        invoke(snapshot_m,save,args,&ex);
        if(ex || !data || !info) {
            void (*format)(void *,char *,int)=(void (*)(void *,char *,int))wl3_il2cpp_export("il2cpp_format_exception");
            void (*stack)(void *,char *,int)=(void (*)(void *,char *,int))wl3_il2cpp_export("il2cpp_format_stack_trace");
            char text[1400]={0};
            if(ex && format) { format(ex,text,sizeof(text));wl3_log("identity_rejoin snapshot exception: %s data=%p info=%p",text,data,info); }
            if(ex && stack) { stack(ex,text,sizeof(text));wl3_log("identity_rejoin snapshot stack: %s",text); }
            fail_join("native SaveGameToMemory failed");return;
        }
        if(!wl3_own_creation_resume_snapshot(data)) {fail_join("edited creation snapshot was invalid");return;}
        data_root=wl3_gc_handle(data,0);info_root=wl3_gc_handle(info,0);
        if(!data_root || !info_root) { if(data_root)wl3_gc_free(data_root);if(info_root)wl3_gc_free(info_root);fail_join("snapshot rooting failed");return; }
        args[0]=info;args[1]=data;
        wl3_store_reference(save,(void **)((char *)save+0x90),NULL);
        phase=1;conversion_ended=false;
        iterator=invoke(convert_m,save,args,&ex);
        if(ex || !start_work(save,iterator)) { wl3_gc_free(data_root);wl3_gc_free(info_root);fail_join("native snapshot conversion failed");return; }
        wl3_gc_free(data_root);wl3_gc_free(info_root);phase=1;
        wl3_log("identity_rejoin serializing current mid-map world in memory (no disk save)");return;
    }
    if(work_root && F(int,wl3_gc_target(work_root),0x10)>=0)return;
    if(phase==1) {
        void *format=F(void *,save,0x90),*stream,*header,*iterator,*args[4];int request=-232;Il2CppObject *ex=NULL;uint32_t stream_root;
        if(!conversion_ended || work_fault || !format) { fail_join("native conversion did not complete successfully");return; }
        stream=invoke(stream_m,format,NULL,&ex);args[0]=&stream;
        header=ex?NULL:invoke(header_m,NULL,args,&ex);
        if(ex || !stream || !header) { fail_join("native snapshot header failed");return; }
        stream_root=wl3_gc_handle(stream,0);
        if(!stream_root) { fail_join("snapshot stream rooting failed");return; }
        args[0]=wl3_gc_target(name_root);args[1]=stream;args[2]=header;args[3]=&request;
        transfer_peer_count=wl3_players_snapshot(transfer_peers,3);
        transfer_id=-1;transfer_ended=transfer_success=false;phase=2;
        iterator=invoke(transfer_m,save,args,&ex);
        if(ex || !start_work(save,iterator)) { wl3_gc_free(stream_root);fail_join("native world-transfer start failed");return; }
        wl3_gc_free(stream_root);phase=2;
        wl3_log("identity_rejoin native world transfer started; waiting for all live peers");return;
    }
    if(!transfer_ended || !transfer_success || transfer_id<0 || work_fault || !same_peers()) {
        fail_join("world transfer ended without matching transaction success and validation quorum");return;
    }
    /* A prior disk load leaves To in SaveGameRestore mode. Its Target becomes
     * the scene name after load; reusing it tries to open <scene>.xml and ends
     * the session. The snapshot is already transferred: explicitly enter that
     * level, without starting a new session. t13-integration_transition.c. */
    {
        void *to=F(void *,transition,0x18),*args[3];int start=0;bool fresh=false;
        void *scene_name=wl3_gc_target(scene_root);
        Il2CppObject *ex=NULL;
        /* Preserve vanilla's handling when no transition context is retained. */
        if(to) {
            if(!scene_name) { fail_join("re-entry scene name unavailable");return; }
            args[0]=scene_name;args[1]=&start;args[2]=&fresh;
            invoke(level_load_m,to,args,&ex);
            if(ex) { fail_join("re-entry level setup failed");return; }
            wl3_log("identity_rejoin replaced retained transition with continuing level load");
        }
    }
    phase=3;
    wl3_log("identity_rejoin world transfer completed; invoking native re-entry transition");
    {void *args[1]={NULL};Il2CppObject *ex=NULL;
     invoke(reenter_method,transition,args,&ex);
     if(ex)fail_join("native re-entry invocation raised");}
}
static int post(void) {
    Il2CppClass *(*parent)(Il2CppClass *)=(Il2CppClass *(*)(Il2CppClass *))wl3_il2cpp_export("il2cpp_class_get_parent");
    if(!parent)return 0;
    lobby_parent=parent(wl3_class("InXile.WL3.NetCode.LobbySystems","LobbyManager2"));
    transition_parent=parent(wl3_class("","TransitionManager"));
    save_parent=parent(wl3_class("","SaveLoadManager"));
    game_parent=parent(wl3_class("","Game"));
    server_class=wl3_class("UnityEngine.Networking","NetworkServer");
    reenter_method=wl3_method(wl3_class("","TransitionManager"),"OnServerExitGameplayAndReEnter",1);
    level_load_m=wl3_method(wl3_class("InXile.Transitions","TransitionData"),"SetLevelLoad",3);
    snapshot_m=wl3_method(wl3_class("","SaveLoadManager"),"SaveGameToMemory",5);
    convert_m=wl3_method(wl3_class("","SaveLoadManager"),"ConvertSaveDataToFinalFormat",2);
    stream_m=wl3_method(wl3_class("InXile.SaveLoad.Implementation","PersistableSaveData"),"GetMemoryStream",0);
    header_m=wl3_method(wl3_class("","SaveLoadManager"),"GetHeaderFromLoadedData",1);
    transfer_m=wl3_method(wl3_class("","SaveLoadManager"),"SaveLoadManager_OnServer_SendLoadDataOnAllClients",4);
    sender_reset_m=wl3_method(wl3_class("","SaveDataSenderManager"),"Reset",0);
    /* Invoke the installed entry (including ui_waiting's detour). Only our
     * iterator's call is wrapped, avoiding ownership of their hook site. */
    sender_update_original=(bool (*)(void *,const MethodInfo *))wl3_rva(0xa791e0);
    scene_name_m=wl3_method(wl3_class("","Game"),"get_CurrentSceneName",0);
    invoke=(Il2CppObject *(*)(const MethodInfo *,void *,void **,Il2CppObject **))wl3_il2cpp_export("il2cpp_runtime_invoke");
    { const MethodInfo *(*next)(Il2CppClass *,void **)=(const MethodInfo *(*)(Il2CppClass *,void **))wl3_il2cpp_export("il2cpp_class_get_methods");
      const MethodInfo *m;void *it=NULL;Il2CppClass *c=wl3_class("UnityEngine","MonoBehaviour");
      if(next && c)while((m=next(c,&it))!=NULL) {
          if(wl3_method_pointer(m)==wl3_rva(0x25430f0))start_m=m;
          if(wl3_method_pointer(m)==wl3_rva(0x25434d0))stop_m=m;
      }
    }
    return lobby_parent && transition_parent && server_class && reenter_method && level_load_m && save_parent && game_parent && snapshot_m && convert_m && stream_m && header_m && transfer_m && sender_reset_m && scene_name_m && invoke && start_m && stop_m && wl3_netmsg_register(0x7ea1,owner_receive,WL3_NETMSG_HOST_TO_CLIENT);
}
static const wl3_offset_check offsets[]={
 {"","TransitionManager","<To>k__BackingField",0x18},
 {"","EventInfo_LobbyApprovingNewClientConection","Player",0x10},
 {"","EventInfo_LobbyPlayerExitingGameplay","Player",0x10},
 {"InXile.WL3","PlayerReference","ApprovalType",0x14},{"InXile.WL3","PlayerReference","<ReferenceState>k__BackingField",0x10},
 {"InXile.WL3","PlayerReference","IsServerPlayer",0x32},{"InXile.WL3","PlayerReference","NetworkConnectionToClient",0x28},
 {"InXile.WL3.NetCode.LobbySystems","LobbyManager2","Lobby",0x18},{"InXile.WL3.NetCode.LobbySystems","Lobby","LocalPlayerReference",0x30}
 ,{"","SaveLoadManager","saveInProgress",0x41},{"","SaveLoadManager","<SendInProgress>k__BackingField",0x44},{"","SaveLoadManager","finalFormat",0x90}
 ,{"","SaveLoadManager.<ConvertSaveDataToFinalFormat>d__75","<>1__state",0x10}
 ,{"","SaveLoadManager.<SaveLoadManager_OnServer_SendLoadDataOnAllClients>d__88","<>1__state",0x10}
 ,{"","SaveLoadManager.<SaveLoadManager_OnServer_SendLoadDataOnAllClients>d__88","<transitionId>5__2",0x44}
 ,{"","SaveLoadManager","saveDataSenderManager",0x80}
 ,{"","SaveDataSenderManager","activeSenderPriorityList",0x30}
 ,{"","SaveDataSender","<TransactionId>k__BackingField",0x14}
 ,{"","SaveDataSender","<NumberOfClients>k__BackingField",0x20}
 ,{"","SaveDataSender","currentState",0x24},{"","SaveDataSender","callbacksReceived",0x28}
};
static const char *const deps[]={"identity_assign","netmsg_core","own_runtime","own_creation_resume","identity_events"};
/* d__88.MoveNext only: call SaveDataSenderManager.Update, then test its result.
 * UI owns the shared Update entry; this call wrapper preserves that detour. */
static const unsigned char sender_call_bytes[]={0xe8,0x45,0x40,0x7e,0xff,0x84,0xc0,0x0f,0x84,0xd6,0x00,0x00,0x00};
static const wl3_fixup sender_call_fix[]={{1,5,WL3_REL32},{9,13,WL3_REL32}};
static const wl3_patch patches[]={{{"rejoin transaction Update call",0x1295196,sender_call_bytes,NULL,sizeof(sender_call_bytes),sender_call_fix,WL3_COUNT(sender_call_fix)},0,5,WL3_CALL,NULL,0,(void *)sender_update_detour}};
/* Generated exact hook declarations follow. */
/* 0xf9b7d0 push rbx; sub rsp, 0x20 */
static const unsigned char approve_bytes[]={0x40,0x53,0x48,0x83,0xec,0x20,0x80,0x3d,0x85,0x83,0xc4,0x02,0x00,0x48,0x8b,0xd9};
/* 0x7e63a0 push rbx; sub rsp, 0x20 */
static const unsigned char inventory_leave_bytes[]={0x40,0x53,0x48,0x83,0xec,0x20,0x80,0x3d,0xac,0x08,0x3a,0x03,0x00,0x48,0x8b,0xd9};
/* 0x1293270 push rbx; push rdi; sub rsp, 0x48 */
static const unsigned char convert_step_bytes[]={0x40,0x53,0x57,0x48,0x83,0xec,0x48,0x80,0x3d,0x04,0x27,0x95,0x02,0x00,0x48,0x8b,0xf9};
/* 0x1294b40 push rbx; push rsi; sub rsp, 0x88 */
static const unsigned char transfer_step_bytes[]={0x40,0x53,0x56,0x48,0x81,0xec,0x88,0x00,0x00,0x00,0x80,0x3d,0x3d,0x0e,0x95,0x02,0x00};
static const wl3_hook hooks[]={
{{"approve",0xF9B7D0,approve_bytes,NULL,sizeof(approve_bytes),NULL,0},6,(void *)approve_detour,&approve_original},
{{"inventory_leave",0x7E63A0,inventory_leave_bytes,NULL,sizeof(inventory_leave_bytes),NULL,0},6,(void *)inventory_leave_detour,&inventory_leave_original},
{{"convert_step",0x1293270,convert_step_bytes,NULL,sizeof(convert_step_bytes),NULL,0},7,(void *)convert_step_detour,&convert_step_original},
{{"transfer_step",0x1294B40,transfer_step_bytes,NULL,sizeof(transfer_step_bytes),NULL,0},10,(void *)transfer_step_detour,&transfer_step_original}
};
static wl3_feature identity_rejoin={"identity_rejoin",WL3_REQUIRES_3P|WL3_MANDATORY,patches,WL3_COUNT(patches),hooks,WL3_COUNT(hooks),offsets,WL3_COUNT(offsets),post,deps,WL3_COUNT(deps),0,0};
WL3_REGISTER(identity_rejoin);

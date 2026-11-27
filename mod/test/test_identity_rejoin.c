/* Actual rejoin state machine, with managed endpoints replaced by small fixtures. */
#include "../src/features/identity_rejoin.c"
#include <assert.h>
#include <stdio.h>
#include <string.h>
static unsigned char t_save[256],t_transition[128],t_manager[128],t_player[128],t_iterator[128],t_conn[128];
static void *roots[256];static unsigned next_root=1;
static int reentries,disconnects,stops;
static bool creation_active;
static bool events_healthy=true,events_commit_ok=true;
static int events_committed,events_aborted;
bool wl3_rejoin_events_begin(void *c) {(void)c;return true;}
bool wl3_rejoin_events_healthy(void) {return events_healthy;}
bool wl3_rejoin_events_finish(bool commit) {if(commit)++events_committed;else ++events_aborted;return !commit || events_commit_ok;}
bool wl3_own_creation_active(void) {return creation_active;}
int wl3_own_creation_resume_begin(uint32_t t) {(void)t;return 1;}
bool wl3_own_creation_resume_snapshot(void *d) {(void)d;return true;}
void wl3_own_creation_resume_finish(bool success) {(void)success;}
void wl3_own_creation_resume_tick(void) {}
int wl3_netmsg_send(void *c,uint16_t t,const void *p,size_t n) {(void)c;(void)t;(void)p;(void)n;return 1;}
static unsigned char t_sender[128],t_sender_manager[96],t_list[40],t_array[48];
static int sender_result_state=6,sender_callbacks=3;static bool raise_in_step;
void wl3_log(const char *fmt,...) {(void)fmt;}
static wl3_feature *test_features[]={&identity_rejoin};
wl3_feature *const *wl3_registry_begin(void) {return test_features;}
wl3_feature *const *wl3_registry_end(void) {return test_features+1;}
static uintptr_t retired_connection;
int wl3_netmsg_sender_faction(void *conn) {
    uintptr_t p=(uintptr_t)conn;if(p && p==retired_connection)return -1;
    return p==101?1:p==102?232:0;
}
int wl3_netmsg_broadcast_to_clients(uint16_t t,const void *p,size_t n,void *e) {(void)t;(void)p;(void)n;(void)e;return 2;}
int wl3_netmsg_register(uint16_t t,wl3_netmsg_handler h,unsigned f) {(void)t;(void)h;(void)f;return 1;}
int wl3_player_faction_count(void) {return 3;}
void wl3_fail_closed(const char *why) {(void)why;assert(0);}
void wl3_identity_rounds_tick(void) {}
int wl3_feature_active(const wl3_feature *f) {(void)f;return 1;}
int wl3_faction_for_connection(const void *c) {(void)c;return 232;}
static wl3_player test_peers[3]={{0,0,100,"","_lid1",true},{1,1,101,"","_lid3",true},{232,2,102,"","_lid6",true}};
size_t wl3_players_snapshot(wl3_player *out,size_t n) {assert(n>=3);memcpy(out,test_peers,sizeof(test_peers));return 3;}
static void disconnected(void *s,const MethodInfo *m) {(void)s;(void)m;++disconnects;}
static void reentered(void *s,void *cb,const MethodInfo *m) {(void)s;(void)cb;(void)m;++reentries;}
static void *disconnect_pointer=(void *)disconnected,*reenter_pointer=(void *)reentered;
Il2CppClass *wl3_class(const char *ns,const char *name) {(void)ns;(void)name;return NULL;}
const MethodInfo *wl3_method(Il2CppClass *c,const char *name,int n) {(void)c;(void)n;return !strcmp(name,"Disconnect")?(const MethodInfo *)&disconnect_pointer:NULL;}
void *wl3_method_pointer(const MethodInfo *m) {return m?*(void **)m:NULL;}
FARPROC wl3_il2cpp_export(const char *name) {(void)name;return NULL;}
void *wl3_rva(DWORD rva) {(void)rva;return NULL;}
int wl3_static_get(Il2CppClass *c,const char *name,void *out) {
    (void)name;if(c==server_class)*(bool *)out=true;
    else *(void **)out=c==save_parent?t_save:c==transition_parent?t_transition:t_manager;return 1;
}
uint32_t wl3_gc_handle(Il2CppObject *p,int pin) {(void)pin;assert(next_root<256);roots[next_root]=p;return next_root++;}
Il2CppObject *wl3_gc_target(uint32_t h) {return roots[h];}
void wl3_gc_free(uint32_t h) {assert(roots[h]);roots[h]=NULL;}
int wl3_store_reference(Il2CppObject *owner,void **slot,void *value) {(void)owner;*slot=value;return 1;}
Il2CppString *wl3_string_new(const char *text) {(void)text;return NULL;}
static Il2CppObject *invoke_mock(const MethodInfo *m,void *obj,void **args,Il2CppObject **ex) {
    (void)obj;(void)args;*ex=NULL;if(m==stop_m)++stops;
    if(m==reenter_method)reentered(obj,NULL,m);return NULL;
}
static void setup(void) {
    memset(t_save,0,sizeof(t_save));memset(t_transition,0,sizeof(t_transition));memset(t_iterator,0,sizeof(t_iterator));
    server_class=(Il2CppClass *)1;save_parent=(Il2CppClass *)2;transition_parent=(Il2CppClass *)3;lobby_parent=(Il2CppClass *)4;
    F(int,t_player,0x10)=3;F(void *,t_player,0x28)=t_conn;
    candidate_root=wl3_gc_handle((Il2CppObject *)t_player,0);work_root=wl3_gc_handle((Il2CppObject *)t_iterator,0);
    F(int,t_iterator,0x10)=-1;phase=2;busy_owned=true;F(bool,t_save,0x44)=true;
    deadline=GetTickCount64()+100000;invoke=invoke_mock;stop_m=(const MethodInfo *)1;
    reenter_method=(const MethodInfo *)&reenter_pointer;reentries=disconnects=stops=0;
    conversion_ended=transfer_ended=transfer_success=work_fault=false;transfer_id=-1;
    transfer_peer_count=wl3_players_snapshot(transfer_peers,3);
    F(int,t_iterator,0x44)=73;
    F(void *,t_save,0x80)=t_sender_manager;F(void *,t_sender_manager,0x30)=t_list;
    F(void *,t_list,0x10)=t_array;F(int,t_list,0x18)=1;F(size_t,t_array,0x18)=1;F(void *,t_array,0x20)=t_sender;
    F(int,t_sender,0x14)=73;F(int,t_sender,0x20)=3;F(int,t_sender,0x24)=5;F(int,t_sender,0x28)=0;
}
static bool step_mock(void *s,const MethodInfo *m) {(void)s;(void)m;if(raise_in_step)RaiseException(0xe0424242,0,0,NULL);return false;}
static int checkpoint_actions[4];
static int checkpoint_mock(int action,uint32_t token) {assert(token==99);++checkpoint_actions[action];return 1;}
static bool sender_mock(void *s,const MethodInfo *m) {
    (void)s;(void)m;F(int,t_sender,0x24)=sender_result_state;F(int,t_sender,0x28)=sender_callbacks;
    return false;
}
static void finish_sender(void) {
    sender_update_original=sender_mock;transfer_step_original=step_mock;
    sender_update_detour(t_sender_manager,NULL);transfer_step_detour(t_iterator,NULL);
    wl3_identity_rejoin_tick();
}
int main(void) {
    setup();wl3_identity_rejoin_tick();
    assert(reentries==0 && disconnects==1 && stops==1 && !candidate_root && !work_root && !busy_owned && !F(bool,t_save,0x44));
    puts("PASS R003 terminated iterator without matching transaction/quorum fails join and releases resources");
    setup();sender_result_state=0;finish_sender();assert(!reentries && disconnects==1);
    puts("PASS R003 watchdog/reset with empty sender never becomes success");
    setup();sender_result_state=6;sender_callbacks=2;finish_sender();assert(!reentries && disconnects==1);
    setup();sender_callbacks=3;F(int,t_sender,0x14)=72;finish_sender();assert(!reentries && disconnects==1);
    setup();++test_peers[2].connection;finish_sender();assert(!reentries && disconnects==1);--test_peers[2].connection;
    setup();retired_connection=102;finish_sender();assert(!reentries && disconnects==1);retired_connection=0;
    puts("PASS R003 missing validation, wrong transaction and changed peer cannot satisfy quorum");
    setup();transfer_step_original=step_mock;raise_in_step=true;
    __try {transfer_step_detour(t_iterator,NULL);} __except(EXCEPTION_EXECUTE_HANDLER) { }
    raise_in_step=false;assert(work_fault);wl3_identity_rejoin_tick();assert(!reentries && disconnects==1);
    setup();phase=1;convert_step_original=step_mock;raise_in_step=true;
    __try {convert_step_detour(t_iterator,NULL);} __except(EXCEPTION_EXECUTE_HANDLER) { }
    raise_in_step=false;assert(work_fault);wl3_identity_rejoin_tick();assert(!reentries && disconnects==1);
    puts("PASS R003 asynchronous conversion/transfer exceptions unwind into cleanup");
    setup();finish_sender();assert(reentries==1 && !disconnects && phase==3 && transfer_id==73);clear_work();wl3_gc_free(candidate_root);candidate_root=0;
    puts("PASS R003 exact transaction 73, validation quorum 3/3 and normal completion allow reentry");
    setup();events_healthy=false;wl3_identity_rejoin_tick();assert(disconnects==1 && !candidate_root);events_healthy=true;
    setup();phase=3;F(int,t_player,0x10)=5;events_commit_ok=false;wl3_identity_rejoin_tick();assert(disconnects==1 && !candidate_root);events_commit_ok=true;
    setup();phase=3;F(int,t_player,0x10)=5;wl3_identity_rejoin_tick();assert(!disconnects && !candidate_root && events_committed==2 && events_aborted>0);
    puts("PASS T17 activation queue failure aborts; replay must succeed before rejoin commit");
    {wl3_feature ownership={0};ownership.name="own_save";test_features[0]=&ownership;
     assert(!owner_action(WL3_REJOIN_OWNER_BEGIN,99));test_features[0]=&identity_rejoin;}
    wl3_identity_set_owner_checkpoint(checkpoint_mock);
    assert(owner_action(WL3_REJOIN_OWNER_BEGIN,99));assert(owner_action(WL3_REJOIN_OWNER_BEGIN,99));
    assert(checkpoint_actions[WL3_REJOIN_OWNER_BEGIN]==1 && !owner_action(WL3_REJOIN_OWNER_ABORT,98));
    setup();wl3_identity_rejoin_tick();assert(checkpoint_actions[WL3_REJOIN_OWNER_ABORT]==1 && !owner_token);
    assert(owner_action(WL3_REJOIN_OWNER_BEGIN,99));wl3_identity_rejoin_disconnected();assert(checkpoint_actions[WL3_REJOIN_OWNER_ABORT]==2 && !owner_token);
    assert(owner_action(WL3_REJOIN_OWNER_BEGIN,99));finish_owner(true);assert(checkpoint_actions[WL3_REJOIN_OWNER_COMMIT]==1 && !owner_token);
    puts("PASS R003 missing owner checkpoint refuses before load; abort/disconnect/commit dispatch with exact token");
    return 0;
}

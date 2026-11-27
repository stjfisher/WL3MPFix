#include "../core/il2cpp.h"
#include "../game/players.h"
#include "../game/netmsg.h"
#include "../game/protocol.h"
#include "ui_api.h"
#include "debug_harness_api.h"
#include "own_api.h"
#include <stdio.h>
#include <stdarg.h>
#include <stdlib.h>
#define CONV_LOGIC_EMBED
#include "conv_logic.c"
#define F(t,o,n) (*(t *)((unsigned char *)(o)+(n)))
/* Evidence: dlg_nfcp.c, dlg_conv2.c, t09-conversation_paths.c / radio2.c.
 * All state belongs to a remote conversation ID, never to a shared remote seat. */
static wl3_feature conversations;
typedef struct {
    uint64_t id; uint32_t root,callback_root; conv_seats seats;
    ULONGLONG deadline; bool announced;int invite_choice;
    int invite_wire[3],invite_source[3];uint64_t invite_ticket[3],invite_deadline[3];
    uint64_t generation,serial,term,pending_grant;unsigned pending_invites;bool native_ready;
    /* t18: vanilla-deferred transfer (ConversationWindow.pendingAuthorityTransfer),
     * guest-side release while its transfer request is in flight, and the
     * confirmed-response watchdog (response confirmed but no node move). */
    bool deferred,releasing;int deferred_target;ULONGLONG deferred_since,release_deadline;
    ULONGLONG confirm_tick,confirm_wait,last_resync,last_resync_request;int confirm_node,suggest_node;uint64_t moves,confirm_moves;
    /* Host only: a guest's hand-over to the host waits until the host's local
     * client has applied the relayed node message that preceded it. */
    bool held;int held_source,held_node;unsigned held_frames;uint64_t held_term;ULONGLONG held_since;
    /* A former holder forgets its own moves (NodesTransitionedToLocally) once
     * their echoes are processed, so it follows the next holder's revisits. */
    bool was_holder;ULONGLONG forget_at;
    /* Last node this seat ENTERED (CurrentNodeChanged event). The flow's current
     * node can change silently afterwards (hub links), so hand-over, hold and
     * catch-up compare entered nodes, never the current one. */
    int entered;bool entered_valid;
    /* Watchdog deadline also in LifeCycleManager game time: the response delay is
     * CallAfterGameTimeSeconds, which runs slower than real time at low FPS. */
    bool confirm_game_valid;float confirm_game_deadline;
    /* t28: the last nodes this seat entered (node_detour) and the flow node when
     * the watchdog was armed. A confirm that arrives after its own move (response
     * time 0, or a holder's synchronous move relayed before its confirm) must not
     * arm the watchdog: all 9 field firings of rc6 were exactly that. */
    int recent_node[4];ULONGLONG recent_tick[4];unsigned recent_at;int confirm_current;
    /* t38: a manual invite (the transfer button) in flight. It uses the existing
     * CONV_INVITE/CONV_RESULT exchange with a mod-owned request id and never the
     * script node's AddPlayerToConversationController (see invite_manual). */
    int manual_request,manual_target;ULONGLONG manual_deadline;
    /* t45: the host refused this peer's native join (click on an NPC someone else is
     * talking to); a start message that arrives after the refusal closes it too. */
    ULONGLONG native_refused;
    /* t52: authored script-add context is captured before callbacks can move the
     * node. The host derives ignore-range from its own cached graph. */
    int add_node;bool script_add,pending_script,pending_ignore_range;
    /* Guest node relays apply on the host's LocalClient after server receive. */
    unsigned script_queued;int queued_source[3],queued_request[3],queued_node[3];
    uint64_t queued_term[3],queued_deadline[3];
} conv_record;
/* t45: request id of a host-issued seat for a native join (CONV_INVITE/CONV_RESULT).
 * Never a vanilla requestUid (>0) nor a manual invite id (0xF00000+n): no peer's
 * pending add-player request can match it (conv_reply). */
#define CONV_NATIVE_JOIN (-2)
static conv_record records[128];
static unsigned held_count; /* records with a held hand-over to the host */
/* t28 suggestion avatars (conv_avatar.c, embedded below). avatar_for is the
 * conversation whose suggestions they currently show. */
static uint64_t avatar_for;
static bool avatar_update(void *window,conv_record *r);
static void avatar_hide_all(void);
static void avatar_destroy_all(void);
static void avatar_poll(void);
static int avatar_post(void);
static void avatar_dump(const wl3_harness_writer *out);
static struct {uint64_t id,generation;} retired[256];
static unsigned retired_cursor;
/* t38: one feedback line in the hint panel for about 5 s (why an invite could not
 * happen), the transfer button's label and the key bound to it. */
#define CONV_NOTICE_MS 5000
static char notice_text[320];static ULONGLONG notice_until;static uint64_t notice_for;static int notice_target=-1;
static unsigned manual_serial,last_present;
static const MethodInfo *keybind_text_m,*ui_text_m,*binding_names_m;
static uint32_t label_root;static char label_cache[192];
static char key_name[32],key_logged[32]="?";static ULONGLONG key_name_at;static bool key_failed;
static int radio_hash[3]={-1,-1,-1},radio_caller[3];
static Il2CppClass *window_class,*lifecycle_class;
static uint32_t panel_root,window_root;
static void *panel_cache_target;static char panel_cache[1024];
static const MethodInfo *getpc_m,*text_m,*clone_m,*transform_m,*parent_m,*setparent_m;
static const MethodInfo *position_m,*setposition_m,*fontsize_m,*destroy_m,*getkey_m;
static const MethodInfo *start_radio_m,*ismp_m;
static const MethodInfo *transition_m,*visuals_m,*fixalpha_m,*cleanup_suggest_m,*getnode_m;
static const MethodInfo *reject_m;
static const MethodInfo *join_local_m,*added_event_m;
static const MethodInfo *remove_ended_m;
static const MethodInfo *loaded_conv_m,*loading_m; /* t52, read-only graph/readiness */
static Il2CppClass *script_node_class;
static bool (*class_assignable)(Il2CppClass *,Il2CppClass *);
static Il2CppClass *reject_class;
static Il2CppObject *(*invoke)(const MethodInfo *,void *,void **,Il2CppObject **);
static void *(*unbox)(Il2CppObject *);
static const MethodInfo *(*methods)(Il2CppClass *,void **);
static const char *(*method_name)(const MethodInfo *);
static uint32_t (*argc_of)(const MethodInfo *);
static const void *(*param_type)(const MethodInfo *,uint32_t);
static char *(*type_name)(const void *);
static void (*runtime_free)(void *);
static Il2CppClass *(*object_class)(Il2CppObject *);
static bool (*generic_method)(const MethodInfo *);
static void (*request_original)(void *,int,void *,uint64_t,const MethodInfo *);
static void (*request_receive_original)(void *,void *,const MethodInfo *);
static void (*reply_original)(void *,void *,const MethodInfo *);
static void (*completed_original)(void *,bool,int,const MethodInfo *);
static void (*bark_completed_original)(void *,bool,int,const MethodInfo *);
static void (*count_original)(void *,int,const MethodInfo *);
static void (*start_original)(void *,void *,const MethodInfo *);
static void (*remoteid_original)(void *,uint64_t,const MethodInfo *);
static void (*currentplayer_original)(void *,void *,const MethodInfo *);
static void (*dispose_original)(void *,const MethodInfo *);
static void (*reset_original)(void *,const MethodInfo *);
static void (*suggest_original)(void *,int,bool,const MethodInfo *);
static void (*suggest_receive_original)(void *,void *,const MethodInfo *);
static bool (*give_original)(void *,const MethodInfo *);
static void (*swap_original)(void *,void *,const MethodInfo *);
static int (*faction_original)(void *,bool,void *,const MethodInfo *);
static void (*endlocal_original)(void *,const MethodInfo *);
static void (*node_original)(void *,int,int,const MethodInfo *);
static void (*click_original)(void *,const MethodInfo *);
static bool (*cantransfer_original)(void *,const MethodInfo *);
static void (*updateowner_original)(void *,const MethodInfo *);
static void (*radio_started_original)(void *,void *,const MethodInfo *);
static void (*radio_added_original)(void *,void *,const MethodInfo *);
static void (*radio_ended_original)(void *,void *,const MethodInfo *);
static void (*radio_reset_original)(void *,const MethodInfo *);
static void (*radio_scene_original)(void *,void *,const MethodInfo *);
static void (*radio_changed_original)(void *,void *,const MethodInfo *);
static bool (*adding_original)(void *,const MethodInfo *);
static bool (*waiting_original)(void *,const MethodInfo *);
static bool (*canstart_original)(void *,int,void *,const MethodInfo *);
static bool (*isremote_original)(void *,const MethodInfo *);
static void (*serverstart_original)(void *,void *,const MethodInfo *);
static void (*tick_original)(void *,const MethodInfo *);
static void (*confirm_send_original)(void *,int,float,const MethodInfo *);
static void (*confirm_recv_original)(void *,void *,const MethodInfo *);
static void (*heal_reset_original)(void *,const MethodInfo *); /* t45 */
static const MethodInfo *switch_state_m,*keybind_state_m,*select_object_m; /* t45 */
static __declspec(thread) int requested_faction=-1;
static __declspec(thread) int joining_faction=-1;
static __declspec(thread) uint64_t joining_id;

static Il2CppObject *call(const MethodInfo *m,void *obj,void **args) {
    Il2CppObject *exception=NULL,*result=invoke(m,obj,args,&exception);
    if(exception) { wl3_log("conversations managed call failed: %s",method_name(m));return NULL; }
    return result;
}
static const MethodInfo *typed(const char *ns,const char *cl,const char *name,int argc,const char *first) {
    Il2CppClass *c=wl3_class(ns,cl);const MethodInfo *m,*found=NULL;void *iter=NULL;
    while(c && (m=methods(c,&iter))!=NULL) {
        char *t;bool match;
        if(strcmp(method_name(m),name) || argc_of(m)!=(uint32_t)argc || generic_method(m))continue;
        if(first) { t=type_name(param_type(m,0));match=t && !strcmp(t,first);runtime_free(t);if(!match)continue; }
        if(found)return NULL;found=m;
    }
    return found;
}
/* The node a hand-over or resync names: what this seat last entered. */
static int handover_node(conv_record *r,void *flow) {return r->entered_valid?r->entered:flow?*(int *)((unsigned char *)flow+0x10):-1;}
static int listener_faction(void *go) {
    void *args[1],*pc;Il2CppString *name;
    if(!go)return -1;name=wl3_string_new("Pc");args[0]=name;
    pc=call(getpc_m,go,args);return pc?F(int,pc,0x164):-1;
}
static conv_record *find(uint64_t id,bool create) {
    size_t i;conv_record *free_slot=NULL;
    if(!id)return NULL;
    for(i=0;i<WL3_COUNT(records);++i) {
        if(records[i].id==id)return &records[i];
        if(!records[i].id && !free_slot)free_slot=&records[i];
    }
    if(create && free_slot) { memset(free_slot,0,sizeof(*free_slot));free_slot->id=id;free_slot->invite_choice=-1;conv_init(&free_slot->seats,-1);return free_slot; }
    if(create)wl3_log("conversations: record capacity exhausted; request refused");return NULL;
}
static conv_record *for_net(void *net) { return net?find(F(uint64_t,net,0x78),false):NULL; }
static conv_record *for_flow(void *flow) { return flow?find(F(uint64_t,flow,0x20),false):NULL; }
static void *net_of(conv_record *r) { return r && r->root?wl3_gc_target(r->root):NULL; }
static void *flow_of(conv_record *r) { void *net=net_of(r);return net?F(void *,net,0x28):NULL; }
static bool label_check; /* t38: a record ended; the tick puts the vanilla button text back */
/* t45: set while a refused native join closes its window. The conversation goes on for the
 * others, so its uid must not be retired here: a retired uid ignores every later canonical
 * state, and a second (admitted) click would leave this peer with a stale local record that
 * believes it holds control (live run 20261014-104756-598384). */
static bool release_unretired;
static void release_record(conv_record *r) {
    if(r->id && r->id==avatar_for)avatar_hide_all(); /* its widgets go back to the game's pool */
    if(r->id)label_check=true;
    if(r->held && held_count)--held_count;
    if(r->id && r->generation && !release_unretired) {unsigned at=retired_cursor++%WL3_COUNT(retired);retired[at].id=r->id;retired[at].generation=r->generation;}
    if(r->root)wl3_gc_free(r->root);if(r->callback_root)wl3_gc_free(r->callback_root);memset(r,0,sizeof(*r));
}
static unsigned present(void) {
    wl3_player p[3];size_t i,n=wl3_players_snapshot(p,3);unsigned mask=0;
    for(i=0;i<n;++i)mask|=conv_bit(conv_index(p[i].faction));return mask;
}
/* Main-thread read-only integration bridge for t11 quest-script conditions.
 * Bits 0/1/2 correspond to factions 0/1/232; unknown IDs return zero. */
unsigned wl3_conversation_members(uint64_t id) {
    conv_record *r;if(!wl3_feature_active(&conversations))return 0;
    r=find(id,false);return r?r->seats.members&present():0;
}
static void sync_count(conv_record *r) {
    void *flow=flow_of(r);int count=conv_count(r->seats.members);
    if(flow && F(int,flow,0x18)!=count) {
        count_original(flow,count,NULL);
        wl3_log("conversations state uid=%llu local=%d seats=%u count=%d authority=%d",r->id,wl3_local_faction(),r->seats.members,count,conv_faction(r->seats.authority));
    }
}
static void sync_authority(conv_record *r);
static void clear_ended_hud(void *manager) {
    void *old=manager?F(void *,manager,0x28):NULL;
    if(old && F(bool,old,0x56)) {
        void *args[1]={old};call(remove_ended_m,manager,args);
        wl3_log("conversations removed ended HUD controller before admission");
    }
}
static void prune(conv_record *r) {
    unsigned live=present();int i;
    if(wl3_local_faction()!=0)return;
    for(i=0;i<3;++i)if(!(live&conv_bit(i)))conv_remove(&r->seats,i);
    sync_authority(r);
}
static bool canstart_detour(void *self,int hash,void *listener,const MethodInfo *m) {
    int previous;bool result;
    if(!wl3_feature_active(&conversations))return canstart_original(self,hash,listener,m);
    clear_ended_hud(self);
    previous=requested_faction;requested_faction=joining_id?joining_faction:(listener?F(int,listener,0x164):wl3_local_faction());
    __try { result=canstart_original(self,hash,listener,m); } __finally { requested_faction=previous; }
    return result;
}
static bool isremote_detour(void *self,const MethodInfo *m) {
    conv_record *r;bool remote=isremote_original(self,m);
    if(!remote || !wl3_feature_active(&conversations) || requested_faction<0)return remote;
    r=for_net(self);
    if(r && joining_id==r->id)return false;
    return r && (r->seats.members&conv_bit(conv_index(requested_faction)))!=0;
}
static void serverstart_detour(void *self,void *msg,const MethodInfo *m) {
    /* Joining is local native construction following a registry grant. The old
     * server request has only a self-asserted InitiatorFaction and no provenance. */
    if(wl3_feature_active(&conversations) && msg && F(bool,msg,0x48))return;
    serverstart_original(self,msg,m);
}
static void send_control(conv_record *r,int kind,int value);
static void sync_authority(conv_record *r) {
    /* A guest that has sent a transfer keeps no native input authority until the
     * host answers: a response clicked meanwhile would otherwise be confirmed to
     * every peer and then lose its move when the grant lands (t18 root cause 2). */
    void *net=net_of(r),*flow=flow_of(r);bool desired=r->seats.authority==conv_index(wl3_local_faction()) && !r->releasing;
    sync_count(r);
    if(flow && F(bool,flow,0x14)!=desired) {
        /* Preserve both vanilla authority notifications, but toggle only this seat. */
        if(conv_count(r->seats.members)>1)swap_original(net,NULL,NULL);
        else {
            const MethodInfo *m=wl3_method(wl3_class("","FlowChartPlayer"),"set_HasAuthority",1);
            void *args[1]={&desired};if(m)call(m,flow,args);
        }
    }
}
static void update_panel(void);
static void caption_release(void);
static void *bound_window(conv_record *r);
static void manual_done(conv_record *r,bool ok,int how);
/* Vanilla's add/transfer range: Vector3.Distance(owner, PC) <= 30 world units
 * (meters), InXileConditionals.IsOtherPlayerInRangeOfConversation(30f) AEA240 used by
 * ScriptNodeTransitioner.TransitionToScriptNode 803C50, and ConversationWindow.
 * DoesOtherPlayerHaveCharacterInTransferRange 8E9C30 (re/out/t38_batch1.c, dlg_conv2.c). */
#define CONV_RANGE 30.0f
/* t38: nearest distance between the conversation owner (NetworkFlowChartPlayer.Owner
 * +0x60) and any PC of `seat` in Game.pcs. False when no position is known. */
static bool seat_distance(void *net,int seat,float *nearest,int *party) {
    void *game=wl3_ui_singleton("","Game"),*list,*owner,*transform,*p;int i,n;bool found=false;float xyz[3],best=0.0f;
    if(party)*party=0;
    if(!net || !game)return false;
    owner=F(void *,net,0x60);if(!owner)return false;
    transform=wl3_ui_call(owner,"get_transform",0,NULL);
    p=wl3_ui_unbox(wl3_ui_call(transform,"get_position",0,NULL));if(!p)return false;memcpy(xyz,p,sizeof(xyz));
    list=wl3_ui_get(game,"pcs");n=wl3_ui_count(list);if(party)*party=n;
    for(i=0;i<n && i<32;++i) {
        float other[3],d;void *pc=wl3_ui_item(list,i);
        if(!pc || conv_index(F(int,pc,0x164))!=seat)continue;transform=wl3_ui_call(pc,"get_transform",0,NULL);
        p=wl3_ui_unbox(wl3_ui_call(transform,"get_position",0,NULL));if(!p)continue;memcpy(other,p,sizeof(other));
        d=(xyz[0]-other[0])*(xyz[0]-other[0])+(xyz[1]-other[1])*(xyz[1]-other[1])+(xyz[2]-other[2])*(xyz[2]-other[2]);
        if(!found || d<best)best=d;found=true;
    }
    if(found)*nearest=sqrtf(best);
    return found;
}
/* The cache is also present on an unseated host (no local FlowChartPlayer). Never
 * accept a wire assertion of ShouldIgnoreRangeWhenAddingPlayer.
 * t63 (t56 R1): the node is looked up in the CURRENT file. After a TriggerConversation
 * node the flow runs in another file (TriggerConversationNodeTransitioner 805390 swaps
 * CurrentFlowChart, re/out/t56_trigger.c) and FilenameHash +0x5C (the start file, written
 * once at creation, dlg_conv2.c:359) goes stale. LastFileNameHash +0x44 is written together
 * with LastNodeId +0x40 by CurrentNodeChanged, which FlowChart.MoveToNode 100D810 fires
 * before the node's scripts run (re/out/t63_flow.c), and by the node relay on observers
 * (re/out/t18_nodeflow.c). Vanilla's own join uses +0x44/+0x40 (dlg_nfcp.c:116-127), as
 * does join_existing. The ctor sets it to -1 (t63_flow.c 945BA0): 0/-1 = not yet known,
 * then the start file is the current file. A miss in the current file is final (NULL). */
static void *script_add_node(void *net,int node) {
    void *cache,*chart=NULL,*args[2],*value;int hash;
    if(!net || node<0 || !loaded_conv_m || !getnode_m || !object_class || !class_assignable)return NULL;
    cache=wl3_ui_singleton("","ConversationCache");if(!cache)return NULL;
    hash=F(int,net,0x44);if(!hash || hash==-1)hash=F(int,net,0x5c);
    args[0]=&hash;args[1]=&chart;value=call(loaded_conv_m,cache,args);
    if(!value || !*(bool *)unbox(value) || !chart)return NULL;
    args[0]=&node;value=call(getnode_m,chart,args);
    if(!value || !class_assignable(script_node_class,object_class(value)) || !F(bool,value,0x90))return NULL;
    return value;
}
static bool local_add_ready(void) {
    void *game=wl3_ui_singleton("","Game"),*value;
    if(!game || !loading_m)return false;
    value=call(loading_m,game,NULL);return value && !*(bool *)unbox(value);
}
static bool can_join_policy(void *self,int seat,bool script,bool ignore_range) {
    size_t k;float d=-1.0f;int party=0;
    for(k=0;k<WL3_COUNT(records);++k) {
        void *flow=flow_of(&records[k]),*value;
        if(net_of(&records[k])==self)continue;
        if(seat!=conv_index(wl3_local_faction())) {
            if(records[k].seats.members&conv_bit(seat)) {
                /* t52: a canonical seat includes bark playback, not just a HUD
                 * dialogue. An unseated host cannot know the target's AmBark yet.
                 * Vanilla asks that peer (CanStartLocalConversation, 91B810),
                 * which excludes barks. Offer only; its authenticated ACK follows
                 * the target's actual local busy check. Keep known non-barks busy. */
                if(script && (!flow || F(bool,flow,0x56)))continue;
                if(script && flow) {value=wl3_ui_unbox(wl3_ui_call(flow,"get_AmBark",0,NULL));if(value && *(bool *)value)continue;}
                wl3_log("conversations invite rejected target=%d busy_uid=%llu checked_by=%d",conv_faction(seat),records[k].id,wl3_local_faction());return false;
            }
            continue;
        }
        if(!flow)continue;
        value=wl3_ui_unbox(wl3_ui_call(flow,"get_AmBark",0,NULL));
        if(!F(bool,flow,0x56) && (!value || !*(bool *)value)) {
            wl3_log("conversations invite rejected target=%d busy_uid=%llu checked_by=%d",conv_faction(seat),records[k].id,wl3_local_faction());return false;
        }
    }
    if(!self)return false;
    if(script && seat==conv_index(wl3_local_faction()) && !local_add_ready()) {
        wl3_log("conversations script add skipped uid=%llu target=%d: still loading or game unavailable",F(uint64_t,self,0x78),conv_faction(seat));return false;
    }
    if(ignore_range) {
        wl3_log("conversations script add ignores range uid=%llu target=%d checked_by=%d",F(uint64_t,self,0x78),conv_faction(seat),wl3_local_faction());return true;
    }
    if(seat_distance(self,seat,&d,&party) && d<=CONV_RANGE)return true;
    /* t38: name the target (field log: "local=0" named the checking host, not the guest). */
    wl3_log("conversations invite rejected target=%d outside 30-unit owner range nearest=%.1f checked_by=%d localParty=%d",
            conv_faction(seat),(double)d,wl3_local_faction(),party);
    return false;
}
static bool can_join_seat(void *self,int seat) {return can_join_policy(self,seat,false,false);}
static bool join_existing(void *self,conv_record *r) {
    void *manager=wl3_ui_singleton("","ConversationManager"),*flow,*event;
    int hash=F(int,self,0x44),node=F(int,self,0x40),display=F(int,self,0x58),priority=2,local=conv_index(wl3_local_faction());
    bool no=false,yes=true;uint64_t id=r->id;void *args[11];
    if(!manager)return false;
    clear_ended_hud(manager);
    if(!hash || hash==-1)hash=F(int,self,0x5c);if(node<0)node=0;
    r->seats.members|=conv_bit(local);F(bool,self,0x11)=true;
    args[0]=self;args[1]=&hash;args[2]=&node;args[3]=F(void *,self,0x60);args[4]=&display;
    args[5]=F(void *,self,0x68);args[6]=&no;args[7]=F(void *,self,0x18);args[8]=&yes;args[9]=NULL;args[10]=&priority;
    flow=call(join_local_m,manager,args);
    F(bool,self,0x11)=false;
    if(!flow || !F(void *,self,0x28) || r->id!=id) {
        if(r->id==id)conv_remove(&r->seats,local);return false;
    }
    sync_count(r);r->announced=true;
    args[0]=&yes;args[1]=&no;event=call(added_event_m,NULL,args);
    if(event)wl3_ui_call(event,"PublishAndRelease",0,NULL);
    wl3_log("conversations targeted local join uid=%llu faction=%d count=%d",id,wl3_local_faction(),F(int,flow,0x18));return true;
}
/* t18 recovery helpers used by the embedded protocol (defined below). */
static void catch_up(conv_record *r,int node);
static void rerender(conv_record *r,int node,int reason);
static void request_resync(conv_record *r,int reason);
static void track_holder(conv_record *r);
static void native_join_refused(conv_record *r); /* t45 */
#define CONV_PROTOCOL_EMBED
#include "conv_protocol.c"
/* t45: native joins ("ghosts"). A player who clicks an NPC that another player is talking
 * to reaches InteractableConversation.OnServerExecuteInteraction (C5B260) on the host,
 * which re-starts the ACTIVE conversation for the clicker: AsyncStartConversation(uid=
 * currentUid, startNode=LastNodeId, listener=that PC) -> SendToAll StartConversationMsg
 * (re/out/t45_join1.c). Every peer runs it; the clicker builds a local window
 * (OnClientStartConversation, AmInitiator). start_detour never lets a start change an
 * existing record's membership (R-006), so the clicker had a window but no seat:
 * suggestions refused (not-seated), no control (session 6: three such joins at Doc
 * Parker, 7-28 s each). The host now admits or refuses the join from its own state and
 * seats the player with the existing grant/ACK exchange, exactly as if the holder had
 * invited them: a single-use token that only the joiner's authenticated connection can
 * redeem (host_request CONV_JOIN), and only if that peer really has the conversation
 * (try_invite). The joining faction in the message is the server's own value (the
 * interacting PC's faction, faction_detour); a TryStart could assert another one, but
 * nothing is granted that the host cannot check: presence, not seated elsewhere, a PC of
 * that player within the 30-unit owner range (the invite rule), a live conversation, and
 * the joiner's own ACK. Refused: CONV_RESULT value 0 naming the joiner, which closes its
 * native window (never a seat). */
/* TEST FIXTURE knob (conv_debugcmd conv_join_range, DEBUG_ONLY + local test): a lower limit
 * lets a REAL click be out of range (a click walks the PC to the NPC, ~2-3 units). */
static float native_join_range=CONV_RANGE;
void wl3_conversation_debug_join_range(float meters) {native_join_range=meters>0.0f && meters<=CONV_RANGE?meters:CONV_RANGE;}
static void native_join(conv_record *r,int seat) {
    void *net=net_of(r),*flow=flow_of(r);size_t k;float d=-1.0f;const char *why=NULL;conv_packet p;ULONGLONG now=GetTickCount64();
    if(wl3_local_faction()!=0 || seat<0 || seat>2 || (r->seats.members&conv_bit(seat)))return;
    if(!(present()&conv_bit(seat)))why="not-present";
    else if(!net || !r->seats.members || (flow && F(bool,flow,0x56)))why="conversation-ended";
    else {
        for(k=0;k<WL3_COUNT(records) && !why;++k)
            if(&records[k]!=r && records[k].id && (records[k].seats.members&conv_bit(seat)))why="seated-elsewhere";
        if(!why && r->invite_ticket[seat] && now<=r->invite_deadline[seat]) {
            wl3_log("conversations native join uid=%llu faction=%d: a grant is already outstanding; it seats them",r->id,conv_faction(seat));return;
        }
        if(!why && !seat_distance(net,seat,&d,NULL))why="no-position";
        else if(!why && d>native_join_range)why="out-of-range";
    }
    p=packet(r,CONV_INVITE);p.actor=0;p.target=(uint32_t)seat;p.request=CONV_NATIVE_JOIN;
    if(why) {
        p.op=CONV_RESULT;p.value=0;
        wl3_log("conversations native join refused uid=%llu faction=%d reason=%s nearest=%.1f seats=%u",r->id,conv_faction(seat),why,(double)d,r->seats.members);
        publish(r,&p);return;
    }
    r->invite_ticket[seat]=++next_token;r->invite_source[seat]=0;r->invite_wire[seat]=CONV_NATIVE_JOIN;r->invite_deadline[seat]=now+15000;
    p.token=r->invite_ticket[seat];
    wl3_log("conversations native join admitted uid=%llu faction=%d nearest=%.1f seats=%u: seat offered",r->id,conv_faction(seat),(double)d,r->seats.members);
    publish(r,&p);
}
/* The joiner's side of a refusal: close the native window it got (vanilla local end, no
 * CONV_LEAVE: it was never seated). A refusal that overtakes the start message is kept
 * for 10 s and applied when the window appears (start_detour). */
static void native_join_refused(conv_record *r) {
    int local=conv_index(wl3_local_faction());void *net=net_of(r);
    if(r->seats.members&conv_bit(local))return;
    /* The host is the server: a local end there also fires the server-side end callbacks
     * (InteractableConversation.OnServerOnNetworkConversationCreated registered them), the
     * NPC forgets its conversation and the next click starts a second one (live run
     * 20261014-110114-660466). Its own join can only be refused by a race (or the test
     * range knob): it keeps the window unseated, as before, until the holder ends it. */
    if(local==0) {wl3_log("conversations native join refused uid=%llu: host window kept unseated (a local end on the server would end the NPC's conversation)",r->id);return;}
    r->native_refused=GetTickCount64();
    if(!net || !flow_of(r))return;
    wl3_log("conversations native join refused by the host uid=%llu local=%d: local window closed",r->id,wl3_local_faction());
    {   /* The local end releases the record (set_CurrentPlayer(NULL)); the conversation goes on,
         * so keep tracking it as before the click: a later click then joins as a native join
         * again instead of starting a fresh record that would seat this peer provisionally. */
        conv_record keep=*r,*n;
        r->native_refused=0;release_unretired=true;endlocal_original(net,NULL);release_unretired=false;
        n=find(keep.id,true);
        if(n && !n->generation) {n->generation=keep.generation;n->serial=keep.serial;n->term=keep.term;n->seats=keep.seats;}
    }
}
static void remoteid_detour(void *self,uint64_t id,const MethodInfo *m) {
    conv_record *r;
    if(!wl3_feature_active(&conversations)) { remoteid_original(self,id,m);return; }
    r=for_net(self);if(r && id!=r->id)release_record(r);
    remoteid_original(self,id,m);
    r=find(id,true);if(r && !r->root)r->root=wl3_gc_handle(self,0);
}
static void count_detour(void *self,int value,const MethodInfo *m) {
    conv_record *r;
    if(wl3_feature_active(&conversations) && (r=for_flow(self))!=NULL && r->seats.members)value=conv_count(r->seats.members);
    count_original(self,value,m);
}
static void start_detour(void *self,void *msg,const MethodInfo *m) {
    conv_record *r;int seat;bool joining,existing;void *args[1];Il2CppObject *mp;uint64_t id;
    if(!wl3_feature_active(&conversations) || !msg) { start_original(self,msg,m);return; }
    seat=conv_index(F(int,msg,0x3c));joining=F(bool,msg,0x48);
    if(joining)return; /* No legacy wire join can bypass the host-issued grant. */
    id=F(uint64_t,msg,0x20);r=find(id,true);
    if(!r || seat<0) { wl3_log("conversations: invalid start identity/id");return; }
    existing=r->generation!=0; /* t45: a start for a running conversation is a native join */
    if(!r->generation) {
        if(r->seats.authority<0)r->seats.authority=seat;
        if(!joining) {
            r->seats.members|=conv_bit(seat);args[0]=(char *)msg+0x28;mp=call(ismp_m,NULL,args);
            if(mp && *(bool *)unbox(mp))r->seats.members|=present();
        }
        if(wl3_local_faction()==0 && !r->generation)r->generation=++next_generation;
    }
    start_original(self,msg,m);
    if(r->id!=id)return; /* A synchronous one-line bark can finish while starting. */
    r->native_ready=true;
    if(flow_of(r)) {sync_authority(r);r->announced=true;}
    if(wl3_local_faction()==0) {conv_packet p=packet(r,CONV_SYNC);publish(r,&p);}
    else {conv_packet p=packet(r,CONV_SYNC);submit(&p);}
    try_invite(r);
    wl3_log("conversations start uid=%llu local=%d seats=%u authority=%d joined=%d flow=%p creation=%d starter=%d hash=%d node=%d",r->id,wl3_local_faction(),r->seats.members,conv_faction(r->seats.authority),(int)joining,flow_of(r),(int)wl3_own_creation_active(),conv_faction(seat),F(int,msg,0x28),F(int,msg,0x2c));
    /* t45: an unseated player joined a running conversation natively. The host admits
     * or refuses it; a joiner whose refusal arrived first closes its new window. */
    /* (A bark restarted for the clicker replaces the record: generation 0, no seats.) */
    if(existing && r->generation && r->seats.members && !(r->seats.members&conv_bit(seat))) {
        if(wl3_local_faction()==0)native_join(r,seat);
        else if(seat==conv_index(wl3_local_faction()) && r->native_refused && GetTickCount64()<r->native_refused+10000) {native_join_refused(r);return;}
    }
    update_panel();
}
static int faction_detour(void *self,bool initiator,void *listener,const MethodInfo *m) {
    int faction;
    if(!wl3_feature_active(&conversations))return faction_original(self,initiator,listener,m);
    faction=listener_faction(listener);
    if(wl3_is_player_faction(faction))return faction;
    if(initiator)return wl3_local_faction();
    /* Non-PC remote starts need an explicit owner; never invent the other guest. */
    wl3_log("conversations: non-PC non-initiator has no explicit faction");return -1;
}
static void request_detour(void *self,int request,void *callback,uint64_t complete,const MethodInfo *m) {
    conv_record *r;void *flow,*controller;unsigned targets;int local;
    if(!wl3_feature_active(&conversations)) { request_original(self,request,callback,complete,m);return; }
    r=for_net(self);flow=F(void *,self,0x28);controller=flow?F(void *,flow,0xb8):NULL;
    if(!r || !flow || !controller)return;
    /* VoiceSelector.PlayVoicePreview -> PlayVoiceSetPreview -> DoBark starts
     * a real reaction-bark flow. It must not recruit the other editors. */
    if(wl3_own_creation_active()) {
        void *bark=wl3_ui_unbox(wl3_ui_call(flow,"get_AmBark",0,NULL));
        if(bark && *(bool *)bark) {
            bool success=false;void *args[2]={&success,&request};
            if(callback)wl3_ui_call(callback,"Invoke",2,args);else bark_completed_original(controller,false,request,NULL);
            return;
        }
    }
    prune(r);local=conv_index(wl3_local_faction());targets=present()&~r->seats.members;
    if(request<=0 || request>0xffffff || r->seats.authority!=local || !targets) {
        /* t28 (field test 4 "kicked out" / "auto continued"): complete through the
         * caller's own delegate, exactly what vanilla's ticket callback runs.
         * AddPlayerAsync passes OnRequestCompleted, but AddPlayerAsyncBark passes
         * OnBarkRequestCompleted (15E6C30, disasm 1815E6ACC). Barks are replayed on
         * every peer (OnClientSwitchConversationToBark 944DA0 -> StartConversation ->
         * BarkStringManager.AddBarkForFlowChartPlayerIfNeeded -> AddPlayerAsyncBark),
         * so the old hard-wired OnRequestCompleted published the global
         * EventInfo_AddOtherPlayerToConversationCompleted(FromScriptNode=true) on
         * every non-holder peer. ConversationWindow.HandleAddOtherPlayer...Completed
         * (8EA620) then moved the conversation THAT peer's window was showing to its
         * next node ("Unable to add other player..."), which advanced it or ended it. */
        bool success=!targets;
        wl3_log("conversations add-player request uid=%llu local=%d request=%d completed locally (holder=%d targets=%u callback=%d)",
                r->id,wl3_local_faction(),request,conv_faction(r->seats.authority),targets,callback!=NULL);
        if(callback) {void *args[2]={&success,&request};wl3_ui_call(callback,"Invoke",2,args);}
        else completed_original(controller,success,request,NULL);
        return;
    }
    r->seats.request=request;r->seats.waiting=targets;r->seats.replies=r->seats.successes=0;r->deadline=GetTickCount64()+15000;
    r->add_node=F(int,flow,0x10);r->script_add=script_add_node(self,r->add_node)!=NULL;
    if(r->callback_root)wl3_gc_free(r->callback_root);r->callback_root=callback?wl3_gc_handle(callback,0):0;
    r->pending_invites=targets;dispatch_invites(r);
}
/* Vanilla callbacks contain no transport provenance. In 3P they are inert. */
static void request_receive_detour(void *self,void *msg,const MethodInfo *m) {
    if(!wl3_feature_active(&conversations))request_receive_original(self,msg,m);
}
static void reply_detour(void *self,void *msg,const MethodInfo *m) {
    if(!wl3_feature_active(&conversations))reply_original(self,msg,m);
}
static void completed_detour(void *self,bool success,int request,const MethodInfo *m) {
    completed_original(self,success,request,m);
}
static void bark_completed_detour(void *self,bool success,int request,const MethodInfo *m) {
    bark_completed_original(self,success,request,m);
}
static bool adding_detour(void *self,const MethodInfo *m) {
    conv_record *r;
    if(wl3_feature_active(&conversations) && (r=for_net(F(void *,self,0x18)))!=NULL && r->deadline && GetTickCount64()>=r->deadline) {
        int req=r->seats.request;bool success=r->seats.successes!=0;
        uint32_t handle=r->callback_root;void *callback=handle?wl3_gc_target(handle):NULL;
        r->deadline=0;r->seats.waiting=0;r->callback_root=0;
        if(callback) { void *args[2]={&success,&req};wl3_ui_call(callback,"Invoke",2,args);wl3_gc_free(handle); }
        else completed_original(self,success,req,NULL);
        wl3_log("conversations: add request %d timed out; successes=%u",req,r->seats.successes);
    }
    return adding_original(self,m);
}
static bool waiting_detour(void *self,const MethodInfo *m) {
    void *flow,*controller;
    if(!wl3_feature_active(&conversations))return waiting_original(self,m);
    flow=F(void *,self,0x1b0);controller=flow?F(void *,flow,0xb8):NULL;
    return controller?adding_detour(controller,NULL):false;
}
static void suggest_detour(void *self,int node,bool authority,const MethodInfo *m) {
    conv_record *r;conv_packet p;
    if(!wl3_feature_active(&conversations)) {suggest_original(self,node,authority,m);return;}
    r=for_net(self);if(!r)return;
    p=packet(r,CONV_SUGGEST);p.value=node;p.preview=authority?1u:0u;p.node=F(int,self,0x40);submit(&p);
}
static void suggest_receive_detour(void *self,void *msg,const MethodInfo *m) {
    if(!wl3_feature_active(&conversations))suggest_receive_original(self,msg,m);
}
static bool give_detour(void *self,const MethodInfo *m) {
    conv_record *r;int local,target;
    if(!wl3_feature_active(&conversations))return give_original(self,m);
    r=for_net(self);if(!r)return false;prune(r);local=conv_index(wl3_local_faction());
    if(r->seats.authority!=local || r->releasing)return false;
    target=r->seats.choice;
    if(!(r->seats.members&conv_bit(target)) || target==local)target=conv_next(r->seats.members&~conv_bit(local),local);
    if(target<0)return false;
    {
        void *flow=flow_of(r);conv_packet p=packet(r,CONV_AUTHORITY);
        /* The grant carries the node at which control is handed over, so every
         * peer (especially the new holder) can catch up before acting. */
        p.value=target;p.node=handover_node(r,flow);r->deferred=false;
        wl3_log("conversations authority id=%llu from=%d to=%d node=%d",r->id,conv_faction(local),conv_faction(target),p.node);
        if(local!=0) {r->releasing=true;r->release_deadline=GetTickCount64()+4000;sync_authority(r);}
        submit(&p);
    }
    return true;
}
static void currentplayer_detour(void *self,void *value,const MethodInfo *m) {
    conv_record *r=NULL;uint64_t id=0;
    if(wl3_feature_active(&conversations) && !value) {r=for_net(self);if(r)id=r->id;}
    currentplayer_original(self,value,m);
    /* Both Dispose and OnClientEnd inline their UID removal, but call this
     * shared teardown setter. Retire pending callback roots here as well. */
    if(r && r->id==id)release_record(r);
}
uint64_t wl3_conversation_active_id(void) {
    void *window=NULL,*flow=NULL;
    if(!wl3_feature_active(&conversations))return 0;
    if(wl3_static_get(window_class,"Instance",&window) && window)flow=F(void *,window,0x1b0);
    return flow?F(uint64_t,flow,0x20):0;
}
bool wl3_conversation_authority(uint64_t id,int faction) {
    conv_record *r=find(id,false);int target=conv_index(faction);
    if(!wl3_feature_active(&conversations) || !r || target<0 || target==conv_index(wl3_local_faction()) ||
       !(r->seats.members&present()&conv_bit(target)))return false;
    r->seats.choice=target;return give_detour(net_of(r),NULL);
}
void wl3_conversation_dump(const wl3_harness_writer *out) {
    size_t i;int emitted=0,j;
    out->json("{\"localFaction\":%d,\"activeId\":\"%llu\",\"panelText\":",wl3_local_faction(),wl3_conversation_active_id());
    out->string(panel_cache);out->json(",\"records\":[");
    for(i=0;i<WL3_COUNT(records);++i)if(records[i].id) {
        conv_record *r=&records[i];void *flow=flow_of(r);
        if(emitted++)out->json(",");
        out->json("{\"generation\":\"%llu\",\"revision\":\"%llu\",\"authorityTerm\":\"%llu\",",r->generation,r->serial,r->term);
        out->json("\"id\":\"%llu\",\"mask\":%u,\"authority\":%d,\"localFlow\":%s,\"nativeAuthority\":%s,\"count\":%d,\"node\":%d,\"ended\":%s,\"waiting\":%u,\"replies\":%u,\"suggestions\":[",r->id,r->seats.members,conv_faction(r->seats.authority),flow?"true":"false",flow&&F(bool,flow,0x14)?"true":"false",flow?F(int,flow,0x18):0,flow?F(int,flow,0x10):-1,flow&&F(bool,flow,0x56)?"true":"false",r->seats.waiting,r->seats.replies);
        for(j=0;j<3;++j) {if(j)out->json(",");out->json("{\"faction\":%d,\"hasSuggestion\":%s,\"node\":%d}",conv_faction(j),(r->seats.suggested&conv_bit(j))?"true":"false",r->seats.suggestion[j]);}
        out->json("],\"deferredTransfer\":%s,\"releasing\":%s,\"moves\":%llu,\"watchdogArmed\":%s,\"choice\":%d}",r->deferred?"true":"false",r->releasing?"true":"false",
                  (unsigned long long)r->moves,r->confirm_tick?"true":"false",conv_faction(r->seats.choice));
    }
    out->json("]");avatar_dump(out);out->json("}");
}
static void swap_detour(void *self,void *msg,const MethodInfo *m) {
    if(!wl3_feature_active(&conversations))swap_original(self,msg,m);
    else wl3_log("conversations: refused fieldless legacy authority message");
}
static void endlocal_detour(void *self,const MethodInfo *m) {
    conv_record *r;
    if(wl3_feature_active(&conversations) && (r=for_net(self))!=NULL)send_control(r,CONV_LEAVE,0);
    endlocal_original(self,m);
}
/* t12 exit glue: retire seats before Reset clears this module's record table.
 * Existing CONV_LEAVE control and authority election remain owned here. */
void wl3_conversation_departing(void) {
    size_t i;int seat=conv_index(wl3_local_faction());
    if(!wl3_feature_active(&conversations) || seat<0)return;
    for(i=0;i<WL3_COUNT(records);i++)if(records[i].id && flow_of(&records[i]) &&
        (records[i].seats.members&conv_bit(seat)))endlocal_detour(net_of(&records[i]),NULL);
}
static void node_detour(void *self,int oldnode,int newnode,const MethodInfo *m) {
    conv_record *r=NULL;
    if(wl3_feature_active(&conversations) && (r=for_net(self))!=NULL) {
        void *flow=flow_of(r);
        r->seats.suggested=0;++r->moves;r->confirm_tick=0;r->entered=newnode;r->entered_valid=true;
        r->recent_node[r->recent_at%4]=newnode;r->recent_tick[r->recent_at%4]=GetTickCount64();++r->recent_at;
        /* Info level: one line per node per peer; field timelines and the
         * click-to-node latency measurements depend on it. */
        wl3_log("conversations node uid=%llu local=%d from=%d to=%d holder=%d native=%d",r->id,wl3_local_faction(),oldnode,newnode,
                conv_faction(r->seats.authority),flow?(int)F(bool,flow,0x14):-1);
    }
    node_original(self,oldnode,newnode,m);if(wl3_feature_active(&conversations))update_panel();
}
static void dispose_detour(void *self,const MethodInfo *m) {
    conv_record *r;if(wl3_feature_active(&conversations) && (r=for_net(self))!=NULL)release_record(r);
    dispose_original(self,m);
}
static void clear_panel(void) {
    void *panel=panel_root?wl3_gc_target(panel_root):NULL;
    if(panel) { void *go=wl3_ui_call(panel,"get_gameObject",0,NULL);void *args[1]={go?go:panel};call(destroy_m,NULL,args); }
    if(panel_root)wl3_gc_free(panel_root);if(window_root)wl3_gc_free(window_root);
    panel_root=window_root=0;panel_cache_target=NULL;panel_cache[0]=0;
}
static void reset_detour(void *self,const MethodInfo *m) {
    if(wl3_feature_active(&conversations)) {
        size_t i;for(i=0;i<WL3_COUNT(records);++i)release_record(&records[i]);clear_panel();avatar_destroy_all();
        memset(retired,0,sizeof(retired));retired_cursor=0;
        if(label_root)wl3_gc_free(label_root);label_root=0;label_cache[0]=0;notice_until=0;last_present=0;caption_release();
        for(i=0;i<3;++i)radio_hash[i]=-1;
        native_join_range=CONV_RANGE; /* t45 test knob never outlives a session */
    }
    reset_original(self,m);
}
/* UI uses a cloned owner label, retaining the prefab's font/material. */
static void *ensure_panel(void *window) {
    void *label,*panel,*tr,*parent,*args[2];float xy[2],font=22.0f;bool world=false;int alignment=257;
    if(window_root && wl3_gc_target(window_root)==window)return wl3_gc_target(panel_root);
    clear_panel();label=F(void *,window,0x128);if(!label)return NULL;
    args[0]=label;panel=call(clone_m,NULL,args);if(!panel)return NULL;
    panel_root=wl3_gc_handle(panel,0);window_root=wl3_gc_handle(window,0);
    tr=call(transform_m,panel,NULL);parent=call(transform_m,window,NULL);
    if(tr && parent) {
        args[0]=parent;args[1]=&world;call(setparent_m,tr,args);
        xy[0]=0.05f;xy[1]=0.30f;args[0]=xy;wl3_ui_call(tr,"set_anchorMin",1,args);
        /* t38: 0.215 (was 0.68): the hint and refusal lines wrap in the left margin and never
         * run into the NPC line or the response rows (run 20261013-151507-509762). */
        xy[0]=0.215f;wl3_ui_call(tr,"set_anchorMax",1,args);
        xy[0]=0;xy[1]=0;wl3_ui_call(tr,"set_pivot",1,args);call(setposition_m,tr,args);
        xy[1]=110;wl3_ui_call(tr,"set_sizeDelta",1,args);
    }
    args[0]=&font;call(fontsize_m,panel,args);
    args[0]=&world;wl3_ui_call(panel,"set_enableAutoSizing",1,args);
    {bool wrap=true;args[0]=&wrap;wl3_ui_call(panel,"set_enableWordWrapping",1,args);} /* t38: wraps in its narrow column */
    args[0]=&alignment;wl3_ui_call(panel,"set_alignment",1,args);
    /* t38: presentation only; it must never take a click meant for the button. */
    args[0]=&world;wl3_ui_call(panel,"set_raycastTarget",1,args);return panel;
}
/* The seat a plain click on Transfer hands control to: the Shift-selected seat
 * while it is still seated, otherwise the next seated player after the holder. */
static int transfer_target(conv_record *r,int local) {
    int target=r->seats.choice;
    if(!(r->seats.members&conv_bit(target)) || target==local)target=conv_next(r->seats.members&~conv_bit(local),local);
    return target;
}
/* t38: append to a panel line buffer; never overflows (TMP text, bounded). */
static uintptr_t array_length_of(void *a) {return a?*(uintptr_t *)((char *)a+0x18):0;} /* Il2CppArray.max_length */
static size_t append(char *text,size_t size,size_t used,const char *fmt,...) {
    va_list ap;int n;
    if(used>=size)return used;
    va_start(ap,fmt);n=_vsnprintf_s(text+used,size-used,_TRUNCATE,fmt,ap);va_end(ap);
    return n<0?strlen(text):used+(size_t)n;
}
/* "P2 <name>": the short label plus the display name, TMP tags neutralised. */
static void seat_name(int seat,char *out,size_t size) {
    char display[64];int j,f=conv_faction(seat);
    wl3_ui_utf8(wl3_ui_display_name(f),display,sizeof(display));
    for(j=0;display[j];++j)if(display[j]=='<' || display[j]=='>')display[j]='_';
    _snprintf_s(out,size,_TRUNCATE,"%s %s",wl3_ui_short_label(f),display);
}
/* t38: a name short enough for the button (fixed width): at most 22 bytes, cut at a
 * UTF-8 character boundary, ".." appended when cut. */
static const char *label_name(const char *name,char *out,size_t size) {
    size_t n=strlen(name),cut=22;
    if(n<=cut || size<cut+3) {strcpy_s(out,size,name);return out;}
    while(cut>0 && (((unsigned char)name[cut])&0xC0)==0x80)--cut;
    memcpy(out,name,cut);out[cut]='.';out[cut+1]='.';out[cut+2]=0;return out;
}
/* t38: a short reason in the hint panel for CONV_NOTICE_MS, and an info log line. */
static void notice(conv_record *r,int target,const char *fmt,...) {
    va_list ap;va_start(ap,fmt);_vsnprintf_s(notice_text,sizeof(notice_text),_TRUNCATE,fmt,ap);va_end(ap);
    notice_until=GetTickCount64()+CONV_NOTICE_MS;notice_for=r?r->id:0;notice_target=target;
    wl3_log("conversations notice uid=%llu local=%d target=%d: %s",r?r->id:0,wl3_local_faction(),conv_faction(target),notice_text);
}
/* t38: the transfer button's own label: KeybindDisplayController (+0x180)
 * .SetKeybindingText(0x6a, text) -> ControllerKeybindingDisplay.SetText (D207D0 ->
 * F592A0, re/out/t38_batch1.c). NULL restores the vanilla text GUIUtils.GetText_UI(0x36d)
 * that ConversationWindow.Awake (8E86E0, inlined InitTransferAuthority) wrote, and only
 * on a controller this module changed. A new window instance starts with vanilla text. */
/* t38 (run 20261013-141857-688261): with mouse and keyboard the caption a player sees
 * is the Button's own child TMP_Text ("GIVE CONTROL", prefab text localised by an
 * InXile.UI.Extensions.StringDBTextSource); the KeybindDisplayController label is what a
 * gamepad shows. Both name the action. While the mod drives the caption, the button's
 * StringDBTextSource components are disabled (they re-apply the localised text on
 * enable, language and text-size changes); restoring re-enables them, which writes
 * the vanilla text back, and the saved original text is put back as well. */
#define CAPTIONS 4
static uint32_t caption_window,caption_text[CAPTIONS],caption_original[CAPTIONS],caption_source[CAPTIONS];static int caption_n,caption_sources;
static char caption_label[192]; /* what the caption must read while driven (re-checked on the tick) */
/* The caption's own sizing, restored with the text: while driven it auto-sizes down to fit the
 * button (run 20261013-151507-509762: "Transfer to P2 Player 2" already ran past its box). */
static struct {bool valid,autosize;float size,min,max;} caption_fit[CAPTIONS];
static void caption_release(void) {
    int i;
    for(i=0;i<CAPTIONS;++i) {
        if(caption_text[i])wl3_gc_free(caption_text[i]);if(caption_original[i])wl3_gc_free(caption_original[i]);if(caption_source[i])wl3_gc_free(caption_source[i]);
        caption_text[i]=caption_original[i]=caption_source[i]=0;
    }
    if(caption_window)wl3_gc_free(caption_window);caption_window=0;caption_n=caption_sources=0;caption_label[0]=0;
    memset(caption_fit,0,sizeof(caption_fit));
}
static float caption_float(void *t,const char *getter) {void *v=wl3_ui_unbox(wl3_ui_call(t,getter,0,NULL));return v?*(float *)v:0.0f;}
static void caption_size(void *t,bool autosize,float size,float min,float max) {
    void *args[1];
    args[0]=&min;wl3_ui_call(t,"set_fontSizeMin",1,args);args[0]=&max;wl3_ui_call(t,"set_fontSizeMax",1,args);
    args[0]=&autosize;wl3_ui_call(t,"set_enableAutoSizing",1,args);if(!autosize) {args[0]=&size;wl3_ui_call(t,"set_fontSize",1,args);}
}
static void caption_restore(void) {
    int i;bool yes=true;void *args[1];
    for(i=0;i<caption_sources;++i) {void *s=wl3_gc_target(caption_source[i]);if(wl3_ui_alive(s)) {args[0]=&yes;wl3_ui_call(s,"set_enabled",1,args);}}
    for(i=0;i<caption_n;++i) {
        void *t=wl3_gc_target(caption_text[i]),*o=caption_original[i]?wl3_gc_target(caption_original[i]):NULL;
        if(!wl3_ui_alive(t))continue;
        if(caption_fit[i].valid)caption_size(t,caption_fit[i].autosize,caption_fit[i].size,caption_fit[i].min,caption_fit[i].max);
        if(o) {args[0]=o;call(text_m,t,args);}
    }
    caption_release();
}
/* The keybind display's own label (KeybindDisplayController.keybindDisplays[0].display.label),
 * which is not the mouse caption. */
static void *keybind_label(void *controller) {
    void *list=wl3_ui_get(controller,"keybindDisplays"),*entry=list && wl3_ui_count(list)>0?wl3_ui_item(list,0):NULL,*display=wl3_ui_get(entry,"display");
    return wl3_ui_get(display,"label");
}
static void caption_capture(void *window) {
    void *container=F(void *,window,0x178),*buttons,*button,*go,*texts,*sources,*keyb=keybind_label(F(void *,window,0x180)),*args[1];
    uintptr_t i,n;bool no=false;
    caption_release();caption_window=wl3_gc_handle(window,0);
    buttons=container?wl3_ui_components(container,"UnityEngine.UI","Button"):NULL;
    button=buttons && array_length_of(buttons)?((void **)((char *)buttons+32))[0]:NULL;
    go=button?wl3_ui_call(button,"get_gameObject",0,NULL):NULL;if(!go)return;
    texts=wl3_ui_components(go,"TMPro","TMP_Text");n=texts?array_length_of(texts):0;
    for(i=0;i<n && caption_n<CAPTIONS;++i) {
        void *t=((void **)((char *)texts+32))[i],*s;
        if(!t || t==keyb)continue;
        s=wl3_ui_call(t,"get_text",0,NULL);
        {void *v=wl3_ui_unbox(wl3_ui_call(t,"get_enableAutoSizing",0,NULL));float size=caption_float(t,"get_fontSize");
         if(v && size>=4.0f) {
            caption_fit[caption_n].valid=true;caption_fit[caption_n].autosize=*(bool *)v;caption_fit[caption_n].size=size;
            caption_fit[caption_n].min=caption_float(t,"get_fontSizeMin");caption_fit[caption_n].max=caption_float(t,"get_fontSizeMax");
            caption_size(t,true,size,size*0.55f,size);
         }}
        caption_text[caption_n]=wl3_gc_handle(t,0);caption_original[caption_n]=s?wl3_gc_handle(s,0):0;++caption_n;
    }
    sources=wl3_ui_components(go,"InXile.UI.Extensions","StringDBTextSource");n=sources?array_length_of(sources):0;
    for(i=0;i<n && caption_sources<CAPTIONS;++i) {
        void *s=((void **)((char *)sources+32))[i],*v=s?wl3_ui_unbox(wl3_ui_call(s,"get_enabled",0,NULL)):NULL;
        if(!v || !*(bool *)v)continue;
        args[0]=&no;wl3_ui_call(s,"set_enabled",1,args);caption_source[caption_sources++]=wl3_gc_handle(s,0);
    }
    wl3_log("conversations transfer button caption driven: %d text(s), %d localiser(s) paused",caption_n,caption_sources);
}
/* Writes only when the caption differs (read back each time: nothing else may have changed it). */
static void caption_write(const char *text) {
    int i;char now[192];void *args[1];
    for(i=0;i<caption_n;++i) {
        void *t=wl3_gc_target(caption_text[i]);
        if(!wl3_ui_alive(t))continue;
        wl3_ui_utf8(wl3_ui_call(t,"get_text",0,NULL),now,sizeof(now));
        if(strcmp(now,text)) {args[0]=wl3_string_new(text);call(text_m,t,args);}
    }
}
static void set_button_label(void *window,const char *text) {
    void *controller=window?F(void *,window,0x180):NULL,*args[2];int action=0x6a;
    if(caption_window && wl3_gc_target(caption_window)!=window)caption_release(); /* another window: its own prefab state */
    if(label_root && wl3_gc_target(label_root)!=controller) {wl3_gc_free(label_root);label_root=0;label_cache[0]=0;}
    if(!text) {
        int id=0x36d;void *a[1]={&id};Il2CppObject *vanilla;
        if(caption_window)caption_restore();
        if(!label_root || !keybind_text_m)return;
        vanilla=ui_text_m?call(ui_text_m,NULL,a):NULL;
        if(vanilla) {args[0]=&action;args[1]=vanilla;call(keybind_text_m,controller,args);}
        wl3_gc_free(label_root);label_root=0;label_cache[0]=0;return;
    }
    if(!window)return;
    if(controller && keybind_text_m && !(label_root && !strcmp(label_cache,text))) {
        args[0]=&action;args[1]=wl3_string_new(text);call(keybind_text_m,controller,args);
        if(!label_root)label_root=wl3_gc_handle(controller,0);
        strcpy_s(label_cache,sizeof(label_cache),text);
    }
    if(!caption_window)caption_capture(window);
    strcpy_s(caption_label,sizeof(caption_label),text);caption_write(text);
}
/* t38: the keyboard key bound to the button's action 0x6a (RewiredConsts.Action.Trade;
 * ConversationWindow.OnButtonDown(0x6a) -> OnTransferAuthorityClicked, t38_batch2.c),
 * via GameInput.GetBindingDisplayNames(int, out string, out string) A079C0, as
 * GUIUtils.GetFormattedKeybindText does. Re-read at most every 5 s (rebinding). */
static const char *transfer_key(void) {
    ULONGLONG now=GetTickCount64();int j;
    if(binding_names_m && (!key_name_at || now>=key_name_at+5000)) {
        int action=0x6a;void *primary=NULL,*secondary=NULL,*args[3];
        args[0]=&action;args[1]=&primary;args[2]=&secondary;
        key_name[0]=0;key_name_at=now;
        {Il2CppObject *ex=NULL;invoke(binding_names_m,NULL,args,&ex);if(ex)primary=secondary=NULL;key_failed=ex!=NULL;}
        wl3_ui_utf8(primary,key_name,sizeof(key_name));if(!key_name[0])wl3_ui_utf8(secondary,key_name,sizeof(key_name));
        for(j=0;key_name[j];++j)if(key_name[j]=='<' || key_name[j]=='>')key_name[j]='_';
        if(strcmp(key_name,key_logged)) {
            strcpy_s(key_logged,sizeof(key_logged),key_name);
            wl3_log("conversations transfer button key (action 0x6a) = '%s'%s",key_name,key_failed?" (GetBindingDisplayNames threw)":"");
        }
    }
    return key_name;
}
static void update_panel(void) {
    char names[3][96],colors[3][8],label[192],buttonname[40];
    void *window=NULL,*flow,*panel,*args[1];conv_record *r;int i,local,target,invite=-1;char text[1024];size_t used=0;
    unsigned others,absent;bool holder;
    if(!window_class || !wl3_static_get(window_class,"Instance",&window) || !window) {avatar_hide_all();return;}
    flow=F(void *,window,0x1b0);r=for_flow(flow);
    if(!r) {avatar_hide_all();set_button_label(window,NULL);return;}
    for(i=0;i<3;++i) {
        wl3_ui_color c;int red,green,blue,f=conv_faction(i);
        seat_name(i,names[i],sizeof(names[i]));
        if(!wl3_ui_player_color(f,&c)) { c.r=1;c.g=1;c.b=1; }
        red=(int)(c.r*255);green=(int)(c.g*255);blue=(int)(c.b*255);
        sprintf_s(colors[i],sizeof(colors[i]),"%02X%02X%02X",red&255,green&255,blue&255);
    }
    /* A non-holder's bool remains false when control moves between the two
     * other players; it still needs the new holder's label immediately. */
    if(r->seats.authority>=0 && r->seats.authority<3) {
        char owner[160];sprintf_s(owner,sizeof(owner),"%s HAS CONTROL",names[r->seats.authority]);
        args[0]=wl3_string_new(owner);call(text_m,F(void *,window,0x128),args);
    }
    local=conv_index(wl3_local_faction());target=transfer_target(r,local);text[0]=0;
    holder=r->seats.authority==local;others=r->seats.members&~conv_bit(local);absent=present()&~r->seats.members;
    if(holder && absent) {invite=r->invite_choice;if(!(absent&conv_bit(invite)))invite=conv_next(absent,local);}
    /* t38: the button itself says what a plain click does (click_detour); the panel
     * only explains the modifiers, a pending invite and why an invite failed. */
    label[0]=0;
    if(holder && r->releasing)strcpy_s(label,sizeof(label),"Passing control...");
    else if(holder && others && target>=0)_snprintf_s(label,sizeof(label),_TRUNCATE,"Transfer to %s",label_name(names[target],buttonname,sizeof(buttonname)));
    else if(holder && !others && invite>=0)_snprintf_s(label,sizeof(label),_TRUNCATE,"Invite %s",label_name(names[invite],buttonname,sizeof(buttonname)));
    set_button_label(window,label[0]?label:NULL);
    panel=ensure_panel(window);if(!panel)return;
    if(holder && !r->releasing && label[0]) {
        const char *button=others?"Transfer":"Invite",*key=transfer_key();size_t hints=used;
        if(others && conv_count(others)>1)used=append(text,sizeof(text),used,"Shift-click %s: next player\n",button);
        if(others && invite>=0)used=append(text,sizeof(text),used,"Ctrl-click %s: invite %s%s\n",button,names[invite],
                                            conv_count(absent)>1?"  (Ctrl+Shift-click: next)":"");
        if(!others && conv_count(absent)>1)used=append(text,sizeof(text),used,"Shift-click %s: next player\n",button);
        if(used>hints && key[0])used=append(text,sizeof(text),used,"(%s key: %s)\n",button,key);
    }
    if(r->manual_request && r->manual_target>=0 && r->manual_target<3)
        used=append(text,sizeof(text),used,"Inviting %s...\n",names[r->manual_target]);
    if(notice_until && notice_for==r->id) {
        if(GetTickCount64()>=notice_until || (notice_target>=0 && (r->seats.members&conv_bit(notice_target))))notice_until=0;
        else used=append(text,sizeof(text),used,"<color=#FFB060>%s</color>\n",notice_text);
    }
    /* t28: suggestions are shown as player avatars on the suggested rows; the
     * t09 text lines below remain only as the fallback if avatars are unavailable. */
    if(!avatar_update(window,r))for(i=0;i<3;++i)if((r->seats.suggested&r->seats.members)&conv_bit(i)) {
        int node=r->seats.suggestion[i],option=0,j,n;void *list=F(void *,window,0x1a0),*items=NULL;
        if(list && wl3_field_offset(object_class(list),"_size")==0x18 && wl3_field_offset(object_class(list),"_items")==0x10) {
            n=F(int,list,0x18);items=F(void *,list,0x10);
            if(items && n>=0 && (size_t)n<=F(size_t,items,0x18))for(j=0;j<n;++j) {
                void *widget=F(void *,items,0x20+(size_t)j*8);if(widget && F(int,widget,0x94)==node)option=j+1;
            }
        }
        if(option)used=append(text,sizeof(text),used,"<color=#%s>%s suggests response %d</color>\n",colors[i],names[i],option);
        else used=append(text,sizeof(text),used,"<color=#%s>%s suggests continue</color>\n",colors[i],names[i]);
    }
    /* Update on change only: TMP relayout per network event is wasted work. */
    if(panel!=panel_cache_target || strcmp(text,panel_cache)) {
        args[0]=wl3_string_new(text);call(text_m,panel,args);
        strcpy_s(panel_cache,sizeof(panel_cache),text);panel_cache_target=panel;
    }
}
static void updateowner_detour(void *self,const MethodInfo *m) {
    updateowner_original(self,m);
    if(wl3_feature_active(&conversations))update_panel();
}
static bool cantransfer_detour(void *self,const MethodInfo *m) {
    conv_record *r;
    if(!wl3_feature_active(&conversations))return cantransfer_original(self,m);
    r=for_flow(F(void *,self,0x1b0));if(!r)return false;prune(r);
    return r->seats.authority==conv_index(wl3_local_faction()) && conv_count(present())>1;
}
/* Modifier state for the Transfer control. Both Shift and both Ctrl keys count
 * (field report: Shift-click "doesn't work"; only LeftShift 304 was read). The
 * debug override exists only for the local harness, which cannot hold a real
 * key in an unfocused instance; it is set solely by conv_debugcmd (DEBUG_ONLY). */
#define CONV_SHIFT 1u
#define CONV_CTRL 2u
static unsigned debug_mods,debug_mod_uses;
void wl3_conversation_debug_modifiers(unsigned mods,unsigned uses) {debug_mods=mods;debug_mod_uses=uses;}
static bool key_held(int key) {void *args[1]={&key};Il2CppObject *v=call(getkey_m,NULL,args);return v && *(bool *)unbox(v);}
/* Real Shift/Ctrl key state only (diagnostics; never the test override). */
unsigned wl3_conversation_modifier_state(void) {
    if(!wl3_feature_active(&conversations))return 0;
    return ((key_held(304) || key_held(303))?CONV_SHIFT:0u)|((key_held(306) || key_held(305))?CONV_CTRL:0u);
}
static unsigned modifiers(void) {
    unsigned mods=0;
    if(debug_mod_uses) {--debug_mod_uses;wl3_log("conversations test modifier override mods=%u",debug_mods);return debug_mods;}
    if(key_held(304) || key_held(303))mods|=CONV_SHIFT;  /* LeftShift, RightShift */
    if(key_held(306) || key_held(305))mods|=CONV_CTRL;   /* LeftControl, RightControl */
    return mods;
}
/* ConversationWindow.OnTransferAuthorityClicked (8ECF20) defers a transfer while
 * pendingUpdate (20D), isTransitioningToNode (1D0) or isResponding (1E5) is set,
 * by raising pendingAuthorityTransfer (1E6); OnResponseSubmit/DoContinue/
 * DelayedSuggestMove call it again once the move or preview has gone out
 * (dlg_conv2.c, t18_nodeflow.c 941-949, t18_window.c 817-821). */
static bool window_busy(void *w) {return F(bool,w,0x20d) || F(bool,w,0x1d0) || F(bool,w,0x1e5);}
/* t38 manual invites (the transfer button with nobody else seated, or Ctrl-click).
 *
 * Root cause of "invite doesn't work" (baseline run 20261013-135932-339003, rc10): the
 * old bridge called AddPlayerToConversationController.AddPlayerAsync (15E6B20), whose
 * only vanilla caller is the script add-player node (FlowChartPlayer.AddPlayerAsync <-
 * ScriptNodeTransitioner). Its completion OnRequestCompleted (15E6CF0, dlg_conv2.c 1-44)
 * publishes EventInfo_AddOtherPlayerToConversationCompleted(FromScriptNode=true), and
 * ConversationWindow.HandleAddOtherPlayerToConversationCompleted (8EA620,
 * t28_addplayer.c 304-420) then shows "Other player added..." and MoveToNode(GetNextNode)
 * - from a dialogue node with only responses, EndConversation. Live: A joined and 0.1 s
 * later the conversation ended on every peer (Player.log: OnRequestCompleted ->
 * MoveConversationToNode -> EndConversation).
 *
 * A manual invite therefore never touches that controller. It sends the existing
 * CONV_INVITE (unchanged wire, request = a mod-owned id 0xF00000+n) and completes in
 * manual_done: no script-node event, no node move, and the holder's window is not held
 * in vanilla's "adding player" state (IsAddingPlayer blocks Continue and responses). */
enum { INVITE_OK, INVITE_LEFT, INVITE_SEATED, INVITE_PENDING, INVITE_BUSY, INVITE_FAR, INVITE_NOPOS };
/* Why `target` cannot be invited, worked out from state every peer already has:
 * presence, the canonical seat masks of every conversation (host broadcasts) and the
 * synced PC positions. The host (host_request) and the target (try_invite) repeat the
 * busy and range checks with can_join_seat. */
static int invite_check(conv_record *r,int target,float *distance) {
    void *flow=flow_of(r),*controller=flow?F(void *,flow,0xb8):NULL;size_t k;
    *distance=-1.0f;
    if(!(present()&conv_bit(target)))return INVITE_LEFT;
    if(r->seats.members&conv_bit(target))return INVITE_SEATED;
    if(r->manual_request || r->seats.waiting || (controller && F(int,controller,0x14)!=0))return INVITE_PENDING;
    for(k=0;k<WL3_COUNT(records);++k)
        if(&records[k]!=r && records[k].id && (records[k].seats.members&conv_bit(target)))return INVITE_BUSY;
    if(!seat_distance(net_of(r),target,distance,NULL))return INVITE_NOPOS;
    return *distance<=CONV_RANGE?INVITE_OK:INVITE_FAR;
}
static const char *invite_reason(int why) {
    static const char *const text[]={"ok","left","already-seated","request-pending","in-another-conversation","out-of-range","no-position"};
    return why>=0 && why<(int)WL3_COUNT(text)?text[why]:"?";
}
/* The player-facing sentence for a refusal (shown CONV_NOTICE_MS in the panel). */
static void invite_notice(conv_record *r,int target,int why,float distance) {
    char name[96];seat_name(target,name,sizeof(name));
    switch(why) {
    case INVITE_LEFT: notice(r,target,"Can't invite %s: not in the game",name);break;
    case INVITE_SEATED: notice(r,target,"%s is already in the conversation",name);break;
    case INVITE_PENDING:
        if(r->manual_request && r->manual_target>=0) {char other[96];seat_name(r->manual_target,other,sizeof(other));notice(r,target,"Still waiting for %s to answer",other);}
        else notice(r,target,"Can't invite %s yet: a player is being added",name);
        break;
    case INVITE_BUSY: notice(r,target,"Can't invite %s: in another conversation",name);break;
    case INVITE_FAR: notice(r,target,"Can't invite %s: too far away (%.0f m, max %.0f m)",name,(double)distance,(double)CONV_RANGE);break;
    case INVITE_NOPOS: notice(r,target,"Can't invite %s: none of their characters is near",name);break;
    default: notice(r,target,"Can't invite %s",name);break;
    }
}
/* Send a manual invite to `target`; false (with a notice and an info log line) when it
 * cannot happen. `via` names the input for the log ("click", "debug"). */
static bool invite_manual(conv_record *r,int target,const char *via) {
    int local=conv_index(wl3_local_faction()),why;float distance=-1.0f;
    if(r->seats.authority!=local || r->releasing || !flow_of(r) || !net_of(r)) {
        wl3_log("conversations invite refused uid=%llu local=%d target=%d via=%s reason=not-holder",r->id,wl3_local_faction(),conv_faction(target),via);
        return false;
    }
    if(target<0 || target>2 || target==local) {
        wl3_log("conversations invite refused uid=%llu local=%d target=%d via=%s reason=nobody-to-invite",r->id,wl3_local_faction(),conv_faction(target),via);
        notice(r,-1,"Everyone is already in the conversation");return false;
    }
    why=invite_check(r,target,&distance);
    if(why==INVITE_OK && !r->generation)why=INVITE_PENDING; /* the host has not registered it yet */
    if(why!=INVITE_OK) {
        wl3_log("conversations invite refused uid=%llu local=%d target=%d via=%s reason=%s distance=%.1f",r->id,wl3_local_faction(),
                conv_faction(target),via,invite_reason(why),(double)distance);
        invite_notice(r,target,why,distance);update_panel();return false;
    }
    r->manual_request=(int)(0xF00000u|(++manual_serial&0xFFFFFu)); /* never 0, never a vanilla requestUid in practice */
    r->manual_target=target;r->manual_deadline=GetTickCount64()+15000;
    r->seats.request=r->manual_request;r->seats.waiting=conv_bit(target);r->seats.replies=r->seats.successes=0;r->deadline=0;
    if(r->callback_root) {wl3_gc_free(r->callback_root);r->callback_root=0;}
    notice_until=0;
    wl3_log("conversations invite sent uid=%llu local=%d target=%d via=%s request=%d distance=%.1f",r->id,wl3_local_faction(),conv_faction(target),via,
            r->manual_request,(double)distance);
    r->pending_invites=conv_bit(target);dispatch_invites(r);
    update_panel();
    return true;
}
/* The manual invite finished: the host's CONV_RESULT (callback_result), the 15 s
 * deadline (conv_tick), or a script add replaced it (superseded). */
static void manual_done(conv_record *r,bool ok,int how) {
    int target=r->manual_target,request=r->manual_request,why;float distance=-1.0f;char name[96];
    if(!request)return;
    r->manual_request=0;r->manual_deadline=0;
    if(how!=2 && r->seats.request==request)r->seats.waiting=0;
    seat_name(target,name,sizeof(name));
    if(how==2) {wl3_log("conversations invite superseded uid=%llu local=%d target=%d by a script add",r->id,wl3_local_faction(),conv_faction(target));update_panel();return;}
    if(ok) {
        void *window=bound_window(r);
        wl3_log("conversations invite result uid=%llu local=%d target=%d joined",r->id,wl3_local_faction(),conv_faction(target));
        /* The refresh half of vanilla's completion (FromScriptNode=false: owner label,
         * transfer button, response list); never the script-node half. Only where the
         * window shows this conversation: the event carries no conversation identity. */
        if(window && added_event_m) {bool yes=true,no=false;void *args[2]={&yes,&no};void *event=call(added_event_m,NULL,args);if(event)wl3_ui_call(event,"PublishAndRelease",0,NULL);}
    } else if(how==1) {
        wl3_log("conversations invite result uid=%llu local=%d target=%d timeout",r->id,wl3_local_faction(),conv_faction(target));
        notice(r,target,"%s did not answer the invite",name);
    } else {
        why=invite_check(r,target,&distance);
        wl3_log("conversations invite result uid=%llu local=%d target=%d refused reason=%s distance=%.1f",r->id,wl3_local_faction(),conv_faction(target),
                why==INVITE_OK?"refused-by-host-or-target":invite_reason(why),(double)distance);
        if(why==INVITE_OK || why==INVITE_PENDING)notice(r,target,"%s could not join (busy or too far on their side)",name);
        else invite_notice(r,target,why,distance);
    }
    update_panel();
}
/* Main-thread invite bridge (debug conv_invite). Same path as the button. */
bool wl3_conversation_invite(uint64_t id,int faction) {
    conv_record *r=find(id,false);int target=conv_index(faction);
    if(!wl3_feature_active(&conversations) || !r || target<0)return false;
    return invite_manual(r,target,"debug");
}
static void click_detour(void *self,const MethodInfo *m) {
    conv_record *r;int local,target;unsigned mods,others;
    if(!wl3_feature_active(&conversations)) { click_original(self,m);return; }
    r=for_flow(F(void *,self,0x1b0));
    if(!r) {wl3_log("conversations transfer click ignored: window shows no tracked conversation");return;}
    prune(r);local=conv_index(wl3_local_faction());
    if(r->seats.authority!=local) {
        r->deferred=false;
        wl3_log("conversations transfer click uid=%llu local=%d refused reason=not-holder holder=%d",r->id,wl3_local_faction(),conv_faction(r->seats.authority));
        return;
    }
    if(r->deferred) {
        /* The vanilla re-invocation of a deferred transfer: keep the target that
         * was shown when the player clicked; modifier state is irrelevant now. */
        if(window_busy(self)) {F(bool,self,0x1e6)=true;return;}
        r->deferred=false;target=r->deferred_target;
        if(!(r->seats.members&conv_bit(target)) || target==local)target=transfer_target(r,local);
        wl3_log("conversations deferred transfer released uid=%llu to=%d",r->id,conv_faction(target));
        if(target>=0) {r->seats.choice=target;give_detour(net_of(r),NULL);}
        update_panel();return;
    }
    mods=modifiers();others=r->seats.members&~conv_bit(local);
    if((mods&CONV_CTRL) || !others) {
        unsigned absent=present()&~r->seats.members;int invite=r->invite_choice;
        if(!(absent&conv_bit(invite)))invite=conv_next(absent,local);
        if(mods&CONV_SHIFT) {
            if(invite>=0)r->invite_choice=conv_next(absent,invite);
            wl3_log("conversations transfer click uid=%llu local=%d mods=%u action=next-invite now=%d",r->id,wl3_local_faction(),mods,
                    conv_faction(invite>=0?r->invite_choice:-1));
        } else {
            wl3_log("conversations transfer click uid=%llu local=%d mods=%u action=invite target=%d",r->id,wl3_local_faction(),mods,conv_faction(invite));
            invite_manual(r,invite,"click");
        }
        update_panel();return;
    }
    target=transfer_target(r,local);
    if((mods&CONV_SHIFT) && conv_count(others)>1) {
        r->seats.choice=conv_next(others,target);
        wl3_log("conversations transfer target uid=%llu now=%d",r->id,conv_faction(r->seats.choice));
        update_panel();return;
    }
    wl3_log("conversations transfer click uid=%llu local=%d mods=%u action=transfer target=%d releasing=%d",r->id,wl3_local_faction(),mods,
            conv_faction(target),(int)r->releasing);
    if(target<0 || r->releasing)return;
    if(window_busy(self)) {
        r->deferred=true;r->deferred_target=target;r->deferred_since=GetTickCount64();F(bool,self,0x1e6)=true;
        wl3_log("conversations transfer deferred uid=%llu to=%d pendingUpdate=%d transitioning=%d responding=%d",r->id,conv_faction(target),
                (int)F(bool,self,0x20d),(int)F(bool,self,0x1d0),(int)F(bool,self,0x1e5));
        update_panel();return;
    }
    r->seats.choice=target;give_detour(net_of(r),NULL);update_panel();
}
/* t18 recovery: move a lagging non-holder to the canonical node with the game's
 * own receive path (ConversationWindow.TransitionToNodeIfNotAuthority, 8EDEE0),
 * the same code OnClientConversationNodeIdChanged inlines for a vanilla message. */
static void *bound_window(conv_record *r) {
    void *window=NULL,*flow=flow_of(r);
    if(!flow || !window_class || !wl3_static_get(window_class,"Instance",&window) || !window || F(void *,window,0x1b0)!=flow)return NULL;
    return window;
}
/* t28: the window's active response widgets (List<ConversationPlayerResponseWidget>
 * activePlayerResponses +0x1A0: _items +0x10, _size +0x18; array data at +0x20).
 * The List layout is checked once at runtime, as update_panel does. */
static int list_layout=-1; /* -1 unknown, 0 refused, 1 verified */
static int response_widgets(void *window,void **out,int cap) {
    void *list=window?F(void *,window,0x1a0):NULL,*items;int n,i,k=0;
    if(!list)return 0;
    if(list_layout<0)list_layout=wl3_field_offset(object_class(list),"_size")==0x18 && wl3_field_offset(object_class(list),"_items")==0x10;
    if(!list_layout)return 0;
    n=F(int,list,0x18);items=F(void *,list,0x10);
    if(!items || n<0 || (size_t)n>F(size_t,items,0x18))return 0;
    for(i=0;i<n && k<cap;++i) {void *w=F(void *,items,0x20+(size_t)i*8);if(w)out[k++]=w;}
    return k;
}
/* A displayed response nobody can click any more: PlayHideAnimation (holder) and
 * PlayFeedbackAnimation (other seats) set its CanvasGroup (+0x50) blocksRaycasts to
 * false (t18_widget.c 70/154) and only the next node's fresh widgets restore it. */
static bool widget_unclickable(void *widget) {
    void *cg=F(void *,widget,0x50),*go,*v;
    if(!cg)return false;
    go=wl3_ui_call(widget,"get_gameObject",0,NULL);v=go?wl3_ui_unbox(wl3_ui_call(go,"get_activeInHierarchy",0,NULL)):NULL;
    if(!v || !*(bool *)v)return false;
    v=wl3_ui_unbox(wl3_ui_call(cg,"get_blocksRaycasts",0,NULL));
    return v && !*(bool *)v;
}
/* What a resync can repair on THIS seat, and the only state it may touch: the
 * holder's response is still in flight long after its delay (isResponding +0x1E5
 * is set by OnResponseClicked and cleared only by OnResponseSubmit), or the window
 * shows response widgets that can no longer be clicked. Anything else is healthy. */
static bool window_stuck(void *window,bool holder) {
    void *w[32];int n=response_widgets(window,w,32),i;
    if(holder && F(bool,window,0x1e5))return true;
    for(i=0;i<n;++i)if(widget_unclickable(w[i]))return true;
    return false;
}
static bool response_shown(void *window,int node) {
    void *w[32];int n=response_widgets(window,w,32),i;
    for(i=0;i<n;++i)if(F(int,w[i],0x94)==node)return true;
    return false;
}
/* This seat entered `node` within the last `ms` milliseconds (node_detour). */
static bool entered_recently(conv_record *r,int node,ULONGLONG ms) {
    ULONGLONG now=GetTickCount64();int i;
    for(i=0;i<4;++i)if(r->recent_tick[i] && r->recent_node[i]==node && now-r->recent_tick[i]<=ms)return true;
    return false;
}
#define CONV_AVATAR_EMBED
#include "conv_avatar.c"
static void catch_up(conv_record *r,int node) {
    void *flow=flow_of(r),*net=net_of(r),*window,*args[1];int before;
    if(node<0 || !flow || F(bool,flow,0x14) || F(bool,flow,0x56) || (r->entered_valid && r->entered==node))return;
    before=F(int,flow,0x10);
    /* Every peer runs a node's enter scripts when it moves (FlowChart.DoMoveToNode
     * 1009320 -> ExecuteScripts), so never jump or move backwards blindly. Follow
     * only when this peer already received the holder's message for exactly that
     * node (NetworkFlowChartPlayer.LastNodeId, 0x40) but its window did not apply
     * it - the move vanilla itself would have made. */
    if(!net || F(int,net,0x40)!=node) {
        wl3_log("conversations node disagreement uid=%llu local=%d current=%d canonical=%d last=%d: not moved",r->id,wl3_local_faction(),before,node,net?F(int,net,0x40):-1);
        return;
    }
    window=bound_window(r);
    if(!window || F(bool,window,0x1d0)) {wl3_log("conversations catch-up skipped uid=%llu local=%d node=%d current=%d window=%d",r->id,wl3_local_faction(),node,before,window!=NULL);return;}
    args[0]=&node;call(transition_m,window,args);
    wl3_log("conversations catch-up uid=%llu local=%d from=%d to=%d now=%d",r->id,wl3_local_faction(),before,node,F(int,flow,0x10));
}
static void request_resync(conv_record *r,int reason) {
    void *flow=flow_of(r);int local=conv_index(wl3_local_faction());conv_packet p;ULONGLONG now=GetTickCount64();
    if(!r->generation || !(r->seats.members&conv_bit(local)))return;
    if(reason!=CONV_RESYNC_REPORT && now<r->last_resync_request+2000)return;
    r->last_resync_request=now;p=packet(r,CONV_RESYNC);p.value=reason;
    p.node=(r->seats.authority==local && flow)?handover_node(r,flow):-1;
    wl3_log("conversations resync request uid=%llu local=%d reason=%d node=%d holder=%d",r->id,wl3_local_faction(),reason,p.node,conv_faction(r->seats.authority));
    submit(&p);
}
/* Debug-only bridge (conv_debugcmd conv_resync): the request the watchdog sends,
 * used by tests to force a resync. Nothing player-facing calls it. */
bool wl3_conversation_resync(uint64_t id) {
    conv_record *r=find(id,false);
    if(!wl3_feature_active(&conversations) || !r || !r->generation)return false;
    r->last_resync_request=0;request_resync(r,CONV_RESYNC_MANUAL);return true;
}
/* Re-render the canonical node on this peer without re-entering it: no
 * FlowChart.MoveToNode, so no node script runs again. UpdateVisuals (8EEF70) is
 * the window's own per-node refresh; OnAnimationComplete (8EA020) restores the
 * canvas alphas a hide/feedback animation may have left at zero.
 * t28: only a window that is really stuck (window_stuck) is touched. A healthy
 * window is left exactly as it is, so a resync can never move, continue, close
 * or even redraw a conversation that works; rc6 re-rendered every seat, which
 * snapped the responses a player was reading back to the NPC line. */
static void rerender(conv_record *r,int node,int reason) {
    void *flow=flow_of(r),*window,*conversation,*nodeobj,*args[1];int before,id;
    if(!flow || F(bool,flow,0x56))return;
    before=F(int,flow,0x10);r->deferred=false;r->confirm_tick=0;
    sync_authority(r);catch_up(r,node);
    window=bound_window(r);conversation=window?F(void *,window,0x1b8):NULL;
    if(!conversation || F(bool,window,0x1d0)) {wl3_log("conversations resync no window uid=%llu local=%d",r->id,wl3_local_faction());update_panel();return;}
    if(!window_stuck(window,F(bool,flow,0x14))) {
        wl3_log("conversations resync uid=%llu local=%d canonical=%d before=%d now=%d reason=%d: window healthy, left untouched",
                r->id,wl3_local_faction(),node,before,F(int,flow,0x10),reason);
        update_panel();return;
    }
    id=F(int,flow,0x10);args[0]=&id;nodeobj=call(getnode_m,conversation,args);
    if(!nodeobj) {wl3_log("conversations resync node %d missing uid=%llu",id,r->id);return;}
    F(bool,window,0x1e5)=false;F(bool,window,0x1e6)=false;F(bool,window,0x1d1)=false;
    call(cleanup_suggest_m,window,NULL);args[0]=nodeobj;call(visuals_m,window,args);call(fixalpha_m,window,NULL);
    sync_authority(r);update_panel();
    wl3_log("conversations resync applied uid=%llu local=%d canonical=%d before=%d now=%d holder=%d native=%d reason=%d",r->id,wl3_local_faction(),node,before,
            F(int,flow,0x10),conv_faction(r->seats.authority),(int)F(bool,flow,0x14),reason);
}
/* NetworkFlowChartPlayer.OnClientConversationNodeIdChanged (9445D0) ignores a
 * holder's node message when the node is in NodesTransitionedToLocally (+0x50),
 * the receiver's OWN earlier moves; the list is only cleared when a message is
 * applied. A former holder therefore ignores the next holder's moves through any
 * node it visited itself (hub dialogues) and is left with unclickable widgets.
 * Clear it once this seat stops holding and its own echoes have been processed:
 * a guest when the grant arrives (echoes precede it on channel 0), the host a
 * little later (its echoes come through its local client queue). */
static void forget_own_moves(conv_record *r) {
    void *net=net_of(r),*list=net?F(void *,net,0x50):NULL;
    r->forget_at=0;
    if(!list || r->seats.authority==conv_index(wl3_local_faction()))return;
    wl3_ui_call(list,"Clear",0,NULL);
    wl3_log("conversations former holder forgot its own node moves uid=%llu local=%d",r->id,wl3_local_faction());
}
static void track_holder(conv_record *r) {
    bool holder=r->seats.authority==conv_index(wl3_local_faction());
    if(r->was_holder && !holder) {
        if(wl3_local_faction()==0)r->forget_at=GetTickCount64()+300;
        else forget_own_moves(r);
    }
    r->was_holder=holder;
}
/* LifeCycleManager.gameTimer (+0x1C) of <Instance>k__BackingField: the clock that
 * CallAfterGameTimeSeconds (286F450) schedules the response move on. */
static bool game_timer(float *out) {
    void *inst=NULL;
    if(!lifecycle_class || !wl3_static_get(lifecycle_class,"<Instance>k__BackingField",&inst) || !inst)return false;
    *out=F(float,inst,0x1c);return true;
}
/* t28: `pending` says whether the confirmed response's move is still to come on
 * this seat. Only then is the watchdog armed; otherwise the move already happened
 * (and was observed) before this confirm, and arming would fire 4 s later on a
 * conversation that moved (rc6 field: 9 of 9 firings). */
static void note_confirm(conv_record *r,int node,float seconds,const char *how,bool pending) {
    float now_game;void *flow=flow_of(r);
    if(!(seconds>=0.0f && seconds<=60.0f))seconds=3.0f;
    if(pending) {
        r->confirm_game_valid=game_timer(&now_game);if(r->confirm_game_valid)r->confirm_game_deadline=now_game+seconds+4.0f;
        r->confirm_tick=GetTickCount64();r->confirm_wait=(ULONGLONG)(seconds*1000.0f)+4000;r->confirm_node=node;r->confirm_moves=r->moves;
        r->confirm_current=flow?F(int,flow,0x10):-1;
    }
    wl3_log("conversations response %s uid=%llu local=%d node=%d response_ms=%d holder=%d pending=%d",how,r->id,wl3_local_faction(),node,(int)(seconds*1000.0f),
            conv_faction(r->seats.authority),(int)pending);
}
/* NetworkFlowChartPlayer.CurrentConversation_AuthorityConfirmedNode (943840):
 * the holder's own response click. Its only caller chain is OnResponseClicked
 * (8EC9C0) -> FlowChartPlayer.AuthorityConfirmMoveToNode (1007A70), which runs
 * right AFTER DoResponseAnimation. With a response time of 0 (single seat and the
 * player's "conversation response time" option at 0, as on the field host and B)
 * PlayHideAnimation calls the submit callback synchronously (t18_widget.c 122-127),
 * so OnResponseSubmit has already moved the conversation and cleared isResponding
 * (+0x1E5). isResponding is still set exactly when the move is still pending. */
static void confirm_send_detour(void *self,int node,float seconds,const MethodInfo *m) {
    conv_record *r;
    confirm_send_original(self,node,seconds,m);
    if(wl3_feature_active(&conversations) && (r=for_net(self))!=NULL && flow_of(r)) {
        void *window=bound_window(r);
        note_confirm(r,node,seconds,"sent",window && F(bool,window,0x1e5));
    }
}
/* NetworkFlowChartPlayer.OnAuthorityNodeConfirmed (944480): a seated peer is
 * told which response the holder chose; its widgets now animate and unlink. */
static void confirm_recv_detour(void *self,void *msg,const MethodInfo *m) {
    conv_record *r;void *window;
    confirm_recv_original(self,msg,m);
    /* Arm only where this peer's window shows the conversation: elsewhere the
     * vanilla receiver does not move it either and a resync would not help.
     * t28: and only while the move is still to come here. A holder that moved
     * synchronously sent its node messages before this confirm (one reliable
     * channel), so this seat has just entered the confirmed node; and a confirm
     * for a response this window does not display fades nothing here
     * (AuthorityNodeConfirmed 8E85E0 only animates activePlayerResponses). */
    if(wl3_feature_active(&conversations) && msg && (r=for_net(self))!=NULL && flow_of(r) && !F(bool,flow_of(r),0x14) && (window=bound_window(r))!=NULL) {
        int node=F(int,msg,0x10);
        note_confirm(r,node,F(float,msg,0x14),"received",!entered_recently(r,node,1500) && response_shown(window,node));
    }
}
/* InputManager.Update (BDA7F0), once per gameplay frame: hand-over holds every
 * frame (only while one is pending), everything else at most every 250 ms. No
 * managed call is made here unless a timer of a local conversation is due. */
static ULONGLONG tick_next;
static void conv_tick(void) {
    ULONGLONG now;size_t i;int local;
    if(held_count)for(i=0;i<WL3_COUNT(records);++i)if(records[i].id && records[i].held) {
        ++records[i].held_frames;release_held(&records[i],GetTickCount64());
    }
    now=GetTickCount64();if(now<tick_next)return;tick_next=now+250;
    avatar_poll(); /* t28: raw reads only unless suggestions are displayed */
    avatar_prefetch(now); /* t38: Steam avatar requests for players who joined; idle otherwise */
    /* t38: drop an expired panel notice, and re-label the button when a player joins
     * or leaves (no conversation event announces that). Snapshot reads only. */
    {unsigned mask=present();bool refresh=false;
     if(notice_until && now>=notice_until) {notice_until=0;refresh=true;}
     if(mask!=last_present) {last_present=mask;refresh=true;}
     if(label_check) {label_check=false;refresh=refresh || label_root || caption_window;} /* ended: vanilla text back */
     if(refresh)update_panel();}
    /* t38 (run 20261013-145355-308766): the localiser also re-applies "Give Control"
     * when the button's canvas element is enabled (a guest that just received control),
     * which does not go through its MonoBehaviour enable; the driven caption is re-checked
     * here (one text read while driven, a write only if it changed). */
    if(caption_n && caption_label[0])caption_write(caption_label);
    local=conv_index(wl3_local_faction()); /* managed read: only on the 250 ms scan */
    for(i=0;i<WL3_COUNT(records);++i) {
        conv_record *r=&records[i];void *flow;
        if(local==0 && r->id && r->script_queued)replay_script_invites(r,now);
        /* Nothing pending (the normal case): no handle lookup, no managed call. */
        if(!r->id || !(r->releasing || r->deferred || r->forget_at || r->confirm_tick || r->manual_request) || !(flow=flow_of(r)))continue;
        if(r->manual_request) {
            /* t38: a script add replaced the request, or the target never answered. */
            if(r->seats.request!=r->manual_request)manual_done(r,false,2);
            else if(now>=r->manual_deadline)manual_done(r,false,1);
        }
        if(r->releasing && now>=r->release_deadline) {
            r->releasing=false;wl3_log("conversations transfer reply timeout uid=%llu; local input restored",r->id);sync_authority(r);update_panel();
        }
        if(r->deferred) {
            void *window=bound_window(r);
            if(r->seats.authority!=local)r->deferred=false;
            else if(window && !window_busy(window) && !F(bool,window,0x1e6) && now>r->deferred_since+1000) {
                /* Vanilla cleared pendingAuthorityTransfer without calling back. */
                int target=r->deferred_target;r->deferred=false;
                if(!(r->seats.members&conv_bit(target)) || target==local)target=transfer_target(r,local);
                wl3_log("conversations deferred transfer fallback uid=%llu to=%d",r->id,conv_faction(target));
                if(target>=0) {r->seats.choice=target;give_detour(net_of(r),NULL);update_panel();}
            }
        }
        if(r->forget_at && now>=r->forget_at)forget_own_moves(r);
        if(r->confirm_tick && now>=r->confirm_tick+r->confirm_wait) {
            float g;
            if(r->confirm_game_valid && game_timer(&g) && g<r->confirm_game_deadline)continue; /* slow frames: not yet due */
            r->confirm_tick=0;
            if(!F(bool,flow,0x56) && r->moves==r->confirm_moves) {
                /* t28: exact trigger. No node event, the flow is still on the node it
                 * was on when armed, and this window really shows a stuck response
                 * (still in flight on the holder, or widgets nobody can click). */
                void *window=bound_window(r);
                if(window && F(int,flow,0x10)==r->confirm_current && window_stuck(window,F(bool,flow,0x14))) {
                    wl3_log("conversations watchdog uid=%llu local=%d: response node=%d confirmed but the conversation never moved; requesting resync",r->id,wl3_local_faction(),r->confirm_node);
                    request_resync(r,CONV_RESYNC_STUCK);
                } else wl3_log("conversations watchdog cleared uid=%llu local=%d node=%d now=%d window=%d: no stuck response on screen",
                               r->id,wl3_local_faction(),r->confirm_node,F(int,flow,0x10),window!=NULL);
            }
        }
    }
}
/* Per-frame cost probe for the harness (conv_tick_stats, DEBUG_ONLY): two QPC
 * reads per frame only while a test has switched it on. */
/* Buckets: [0] frames that only checked the timers, [1] frames that ran the
 * 250 ms scan. Per bucket: frames, total ticks, max ticks. */
static volatile LONG tick_probe;static LONGLONG tick_probe_frames[2],tick_probe_total[2],tick_probe_max[2];
void wl3_conversation_tick_probe(int on,long long out[7]) {
    LARGE_INTEGER f;QueryPerformanceFrequency(&f);
    if(out){int k;for(k=0;k<2;++k){out[k*3]=tick_probe_frames[k];out[k*3+1]=tick_probe_total[k];out[k*3+2]=tick_probe_max[k];}out[6]=f.QuadPart;}
    if(on>=0){memset(tick_probe_frames,0,sizeof(tick_probe_frames));memset(tick_probe_total,0,sizeof(tick_probe_total));
        memset(tick_probe_max,0,sizeof(tick_probe_max));InterlockedExchange(&tick_probe,on);}
}
/* t45 (field test 6: "trapped in conversation with HQ Ranger doc while healing"; host,
 * Doc Parker uid ...872, heal node 426 at 18:09:01.6, freed only by a transfer-button
 * invite at 18:09:33.6). Vanilla chain (re/out/t28_heal.c, t28_window1.c, t28_addplayer.c,
 * dlg_conv2.c, t45_heal1.c):
 *  - HealPcsWithDoctorImpl publishes ConversationBlockInputForHealing(1.5+2+1 s);
 *    ConversationWindow.SetInputBlockedForHealing (8ED900) sets inputBlockedForHealing
 *    (+0x1E4) and schedules ResetInputBlockedForHealing (8ED8F0), which ONLY clears it.
 *  - The event is a network broadcast, so it lands after the heal node was drawn: the
 *    "show responses" button (+0x120) stays visible and merely ignores clicks meanwhile.
 *  - Another player clicking the same NPC is a vanilla join: OnClientStartConversation
 *    (920950, known UID with a live local flow) publishes
 *    EventInfo_AddOtherPlayerToConversationCompleted(Success, FromScriptNode=false).
 *    HandleAddOtherPlayerToConversationCompleted (8EA620) then re-sets the buttons:
 *    switchToResponsesButton.SetActive(CanSwitchToPlayerResponses()) - false while the
 *    block is set - and continueButton.SetActive(ShouldShowContinueButton()) - false on a
 *    heal node that leads to a response hub (426 -> 299; Wyman 102 -> 13).
 *  - When the block ends nothing shows the button again: no Continue, no responses, only
 *    the transfer button. Its manual invite (t38 manual_done) publishes the same event
 *    with the flag clear, which is what freed the host.
 * Any node move or refresh during the block (UpdateVisuals) hides the button the same way.
 * Fix: when the block ends, re-run the window's own state updates that read the flag
 * (UpdateSwitchToPlayerResponsesButtonState 8EEF10, UpdateContinueKeybindState 8EE900),
 * plus CheckSelectObject (gamepad focus) when the button came back. Without an event
 * during the block they find the state already right and change nothing. */
static bool button_shown(void *button) {
    void *go=button?wl3_ui_call(button,"get_gameObject",0,NULL):NULL,*v=go?wl3_ui_unbox(wl3_ui_call(go,"get_activeSelf",0,NULL)):NULL;
    return v && *(bool *)v;
}
static void heal_block_ended(void *window) {
    void *current=NULL,*flow,*sw;bool before,after;conv_record *r;
    /* Only the window on screen, showing a live, initialised conversation that is not
     * mid-move (a move ends in UpdateVisuals, which re-sets the buttons itself). */
    if(!window_class || !switch_state_m || !wl3_static_get(window_class,"Instance",&current) || current!=window)return;
    flow=F(void *,window,0x1b0);
    if(!flow || !F(void *,window,0x1b8) || !F(bool,window,0x1c0) || F(bool,flow,0x56) || F(bool,window,0x1d0) || F(bool,window,0x1e4))return;
    /* Both vanilla updates throw on a missing button/container (8EEF10, 8EE900): never call them then. */
    sw=F(void *,window,0x120);if(!sw || !wl3_ui_alive(window))return;
    before=button_shown(sw);
    call(switch_state_m,window,NULL);if(keybind_state_m && F(void *,window,0x118))call(keybind_state_m,window,NULL);
    after=button_shown(sw);
    if(after!=before && select_object_m)call(select_object_m,window,NULL);
    r=for_flow(flow);
    wl3_log("conversations heal input block ended uid=%llu local=%d node=%d native=%d responses_button=%d->%d continue_button=%d%s",
            r?r->id:F(uint64_t,flow,0x20),wl3_local_faction(),F(int,flow,0x10),(int)F(bool,flow,0x14),(int)before,(int)after,
            (int)button_shown(F(void *,window,0x110)),after && !before?" (restored: hidden during the block)":"");
}
static void heal_reset_detour(void *self,const MethodInfo *m) {
    heal_reset_original(self,m);
    if(wl3_feature_active(&conversations) && self)heal_block_ended(self);
}
static void tick_detour(void *self,const MethodInfo *m) {
    tick_original(self,m);
    if(!wl3_feature_active(&conversations))return;
    if(tick_probe) {
        LARGE_INTEGER a,b;ULONGLONG before=tick_next;int k;
        QueryPerformanceCounter(&a);conv_tick();QueryPerformanceCounter(&b);
        k=tick_next!=before;b.QuadPart-=a.QuadPart;tick_probe_total[k]+=b.QuadPart;++tick_probe_frames[k];if(b.QuadPart>tick_probe_max[k])tick_probe_max[k]=b.QuadPart;
    } else conv_tick();
}
static void radio_started_detour(void *self,void *event,const MethodInfo *m) {
    int seat,oldhash,oldcaller;
    if(!wl3_feature_active(&conversations) || !event) { radio_started_original(self,event,m);return; }
    seat=conv_index(listener_faction(F(void *,event,0x20)));
    oldhash=F(int,self,0xa4);oldcaller=F(int,self,0xa8);
    radio_started_original(self,event,m);
    if(seat>=0 && seat!=conv_index(wl3_local_faction()) && F(int,self,0xa4)!=-1) {
        radio_hash[seat]=F(int,self,0xa4);radio_caller[seat]=F(int,self,0xa8);
        F(int,self,0xa4)=oldhash;F(int,self,0xa8)=oldcaller;
    }
}
static void radio_added_detour(void *self,void *event,const MethodInfo *m) {
    size_t i;int seat,local=conv_index(wl3_local_faction());
    if(!wl3_feature_active(&conversations)) { radio_added_original(self,event,m);return; }
    /* The vanilla publisher chooses remoteParty[0], which can notify the wrong
     * guest. Every peer already has RadioCallStarted; match its own joined file. */
    for(i=0;i<WL3_COUNT(records);++i) {
        void *net=net_of(&records[i]);
        if(!net || !flow_of(&records[i]) || !(records[i].seats.members&conv_bit(local)))continue;
        for(seat=0;seat<3;++seat)if(radio_hash[seat]!=-1 && F(int,net,0x5c)==radio_hash[seat]) {
            int hash=radio_hash[seat],caller=radio_caller[seat];void *args[2]={&hash,&caller};
            radio_hash[seat]=-1;F(bool,self,0xa0)=true;call(start_radio_m,self,args);
        }
    }
}
static void radio_ended_detour(void *self,void *event,const MethodInfo *m) {
    if(wl3_feature_active(&conversations) && event) { int i;for(i=0;i<3;++i)if(radio_hash[i]==F(int,event,0x28))radio_hash[i]=-1; }
    radio_ended_original(self,event,m);
}
static void radio_reset_detour(void *self,const MethodInfo *m) {
    if(wl3_feature_active(&conversations)) { int i;for(i=0;i<3;++i)radio_hash[i]=-1; }
    radio_reset_original(self,m);
}
static void radio_scene_detour(void *self,void *event,const MethodInfo *m) {
    if(wl3_feature_active(&conversations)) { int i;for(i=0;i<3;++i)radio_hash[i]=-1; }
    radio_scene_original(self,event,m);
}
static void radio_changed_detour(void *self,void *event,const MethodInfo *m) {
    if(wl3_feature_active(&conversations) && event) {
        int i;for(i=0;i<3;++i)if(radio_hash[i]==F(int,event,0x18))radio_hash[i]=F(int,event,0x1c);
    }
    radio_changed_original(self,event,m);
}

/* Generated immutable guards and metadata checks appended below. */
static const wl3_offset_check offsets[]={
    {"","NetworkFlowChartPlayer","currentPlayer",0x28},
    {"","NetworkFlowChartPlayer","remoteId",0x78},
    {"","NetworkFlowChartPlayer","FilenameHash",0x5c},
    {"","NetworkFlowChartPlayer","Owner",0x60},
    {"","NetworkFlowChartPlayer","Listener",0x68},
    {"","NetworkFlowChartPlayer","LastNodeId",0x40},
    {"","NetworkFlowChartPlayer","LastFileNameHash",0x44},
    {"","NetworkFlowChartPlayer","DisplayMode",0x58},
    {"","NetworkFlowChartPlayer","OncePerConversationCache",0x18},
    {"","NetworkFlowChartPlayer","JoinInProgress",0x11},
    {"","FlowChartPlayer","RemoteId",0x20},
    {"","FlowChartPlayer","numPeopleInConversation",0x18},
    {"","FlowChartPlayer","hasAuthority",0x14},
    {"","FlowChartPlayer","hasEnded",0x56},
    {"","ConversationManager","<ActiveConversationForHUD>k__BackingField",0x28},
    {"","FlowChartPlayer","addPlayerProcess",0xb8},
    {"","Mob","faction",0x164},
    {"","StartConversationMsg","Uid",0x20},
    {"","StartConversationMsg","FilenameHash",0x28},
    {"","StartConversationMsg","InitiatorFaction",0x3c},
    {"","StartConversationMsg","IsJoining",0x48},
    {"","TryStartConversationMsg","Uid",0x10},
    {"","TryStartConversationMsg","InitiatorFaction",0x3c},
    {"","TryStartConversationMsg","IsJoining",0x48},
    {"","TryToAddRemotePlayerMsg","RequestId",0x10},
    {"","TryToAddRemotePlayerMsg","CallbackTicket",0x18},
    {"","TryToAddRemotePlayerResponseMsg","RequestId",0x10},
    {"","TryToAddRemotePlayerResponseMsg","CallbackTicket",0x18},
    {"","TryToAddRemotePlayerResponseMsg","Succeeded",0x28},
    {"","ConversationNodeIdSuggestedMsg","NodeId",0x10},
    {"","ConversationNodeIdSuggestedMsg","FromAuthority",0x14},
    {"","AddPlayerToConversationController","currNetworkFlowChartPlayer",0x18},
    {"","AddPlayerToConversationController","currentRequestId",0x14},
    {"","NetworkFlowChartPlayer.<>c__DisplayClass32_0","msg",0x10},
    {"","NetworkFlowChartPlayer.<>c__DisplayClass32_0","<>4__this",0x18},
    {"InXile.UI.WL3","ConversationWindow","flowChartPlayer",0x1b0},
    {"InXile.UI.WL3","ConversationWindow","ownerLabel",0x128},
    {"InXile.UI.WL3","ConversationWindow","activePlayerResponses",0x1a0},
    {"InXile.UI.WL3","ConversationPlayerResponseWidget","nodeID",0x94},
    {"InXile.WL3.Radio","RadioManager","pendingRadioCallInitiatedByOtherPlayer",0xa4},
    {"InXile.WL3.Radio","RadioManager","pendingRadioCallerInitiatedByOtherPlayer",0xa8},
    {"InXile.WL3.Radio","RadioManager","isInCall",0xa0},
    {"","GlobalEventInfo_RadioCallStarted","listener",0x20},
    {"","GlobalEventInfo_RadioConversationFileChanged","OldFileHash",0x18},
    {"","GlobalEventInfo_RadioConversationFileChanged","NewFileHash",0x1c},
    {"","EventInfo_ConversationEnded","<FileNameHash>k__BackingField",0x28},
    /* t18 */
    {"","FlowChartPlayer","currentNodeID",0x10},
    {"InXile.UI.WL3","ConversationWindow","conversation",0x1b8},
    {"InXile.UI.WL3","ConversationWindow","isTransitioningToNode",0x1d0},
    {"InXile.UI.WL3","ConversationWindow","isShowingPlayerResponses",0x1d1},
    {"InXile.UI.WL3","ConversationWindow","isResponding",0x1e5},
    {"InXile.UI.WL3","ConversationWindow","pendingAuthorityTransfer",0x1e6},
    {"InXile.UI.WL3","ConversationWindow","pendingUpdate",0x20d},
    {"","NetworkFlowChartPlayer","NodesTransitionedToLocally",0x50},
    {"InXile.Threading","LifeCycleManager","gameTimer",0x1c},
    {"","ConversationNodeIdAuthorityConfirmedMsg","NodeId",0x10},
    {"","ConversationNodeIdAuthorityConfirmedMsg","ResponseTime",0x14},
    /* t28 */
    {"InXile.UI.WL3","ConversationPlayerResponseWidget","canvasGroup",0x50},
    {"InXile.UI.WL3","ConversationPlayerResponseWidget","responseLabel",0x20},
    {"InXile.UI.WL3","ConversationWindow","continueButton",0x110},
    {"InXile.UI.WL3","ConversationWindow","continueKeybindContainer",0x118},
    {"InXile.UI.WL3","ConversationWindow","switchToResponsesButton",0x120},
    /* t38 */
    {"InXile.UI.WL3","ConversationWindow","transferAuthorityKeybindDisplayController",0x180},
    /* t45 */
    {"InXile.UI.WL3","ConversationWindow","hasInitialized",0x1c0},
    {"InXile.UI.WL3","ConversationWindow","inputBlockedForHealing",0x1e4},
    {"InXile.WL3.FlowChart.Data","RuntimeScriptNode","IsAddPlayerNode",0x90},
    {"InXile.WL3.FlowChart.Data","RuntimeScriptNode","ShouldIgnoreRangeWhenAddingPlayer",0x91}
};
static int post(void) {
#define API(var,type,name) var=(type)wl3_il2cpp_export(name);if(!var)return 0
    API(invoke,Il2CppObject *(*)(const MethodInfo *,void *,void **,Il2CppObject **),"il2cpp_runtime_invoke");
    API(unbox,void *(*)(Il2CppObject *),"il2cpp_object_unbox");
    API(methods,const MethodInfo *(*)(Il2CppClass *,void **),"il2cpp_class_get_methods");
    API(method_name,const char *(*)(const MethodInfo *),"il2cpp_method_get_name");
    API(argc_of,uint32_t (*)(const MethodInfo *),"il2cpp_method_get_param_count");
    API(param_type,const void *(*)(const MethodInfo *,uint32_t),"il2cpp_method_get_param");
    API(type_name,char *(*)(const void *),"il2cpp_type_get_name");
    API(runtime_free,void (*)(void *),"il2cpp_free");
    API(object_class,Il2CppClass *(*)(Il2CppObject *),"il2cpp_object_get_class");
    API(generic_method,bool (*)(const MethodInfo *),"il2cpp_method_is_generic");
    API(class_assignable,bool (*)(Il2CppClass *,Il2CppClass *),"il2cpp_class_is_assignable_from");
#undef API
#define METHOD(var,ns,cl,name,argc,first) var=typed(ns,cl,name,argc,first);if(!var) { wl3_log("conversations missing method %s.%s",cl,name);return 0; }
    METHOD(getpc_m,"UnityEngine","GameObject","GetComponent",1,"System.String");
    METHOD(text_m,"TMPro","TMP_Text","set_text",1,"System.String");
    METHOD(clone_m,"UnityEngine","Object","Instantiate",1,"UnityEngine.Object");
    METHOD(transform_m,"UnityEngine","Component","get_transform",0,NULL);
    METHOD(parent_m,"UnityEngine","Transform","get_parent",0,NULL);
    METHOD(setparent_m,"UnityEngine","Transform","SetParent",2,"UnityEngine.Transform");
    METHOD(position_m,"UnityEngine","RectTransform","get_anchoredPosition",0,NULL);
    METHOD(setposition_m,"UnityEngine","RectTransform","set_anchoredPosition",1,"UnityEngine.Vector2");
    METHOD(fontsize_m,"TMPro","TMP_Text","set_fontSize",1,"System.Single");
    METHOD(destroy_m,"UnityEngine","Object","Destroy",1,"UnityEngine.Object");
    METHOD(getkey_m,"UnityEngine","Input","GetKey",1,"UnityEngine.KeyCode");
    METHOD(start_radio_m,"InXile.WL3.Radio","RadioManager","StartLocalRadioCall",2,"System.Int32");
    METHOD(ismp_m,"","ConversationManager","IsConversationMP",1,"System.Int32");
    /* t18: recovery/re-render and the modifier/resync keys. */
    METHOD(transition_m,"InXile.UI.WL3","ConversationWindow","TransitionToNodeIfNotAuthority",1,"System.Int32");
    METHOD(visuals_m,"InXile.UI.WL3","ConversationWindow","UpdateVisuals",1,NULL);
    METHOD(fixalpha_m,"InXile.UI.WL3","ConversationWindow","OnAnimationComplete",0,NULL);
    METHOD(cleanup_suggest_m,"InXile.UI.WL3","ConversationWindow","CleanupSuggestMove",0,NULL);
    METHOD(getnode_m,"","FlowChart","GetNode",1,"System.Int32");
    METHOD(loaded_conv_m,"","ConversationCache","TryGetLoadedConversation",2,"System.Int32");
    METHOD(loading_m,"","Game","IsLoading",0,NULL);
    script_node_class=wl3_class("InXile.WL3.FlowChart.Data","RuntimeScriptNode");if(!script_node_class)return 0;
    /* t45: the window's own button-state updates, re-run when a heal input block ends. */
    METHOD(switch_state_m,"InXile.UI.WL3","ConversationWindow","UpdateSwitchToPlayerResponsesButtonState",0,NULL);
    METHOD(keybind_state_m,"InXile.UI.WL3","ConversationWindow","UpdateContinueKeybindState",0,NULL);
#undef METHOD
    /* Gamepad focus only: optional (without it the button is shown, focus unchanged). */
    select_object_m=typed("InXile.UI.WL3","ConversationWindow","CheckSelectObject",0,NULL);
    window_class=wl3_class("InXile.UI.WL3","ConversationWindow");
    lifecycle_class=wl3_class("InXile.Threading","LifeCycleManager");
    reject_class=wl3_class("","NetworkFlowChartPlayer.<>c__DisplayClass32_0");
    reject_m=wl3_method(reject_class,"<OnClientTryToAddRemotePlayer>b__0",1);
    added_event_m=wl3_method(wl3_class("","EventInfo_AddOtherPlayerToConversationCompleted"),"Create",2);
    remove_ended_m=wl3_method(wl3_class("","ConversationManager"),"RemoveActiveConversation",1);
    {void *iter=NULL;const MethodInfo *m;while((m=methods(wl3_class("","ConversationManager"),&iter))!=NULL)if(wl3_method_pointer(m)==wl3_rva(0x9229d0)){join_local_m=m;break;}}
    if(!window_class || !lifecycle_class || !reject_class || !reject_m || !join_local_m || !added_event_m || !remove_ended_m)return 0;
    avatar_post();
    /* t38: the transfer button's label and key (presentation only: if any is missing
     * the label keeps the vanilla text and the hint omits the key). */
    keybind_text_m=typed("InXile.UI.WL3","KeybindDisplayController","SetKeybindingText",2,"System.Int32");
    ui_text_m=typed("InXile.UI","GUIUtils","GetText_UI",1,"System.Int32");
    binding_names_m=typed("InXile.UI.WL3","GameInput","GetBindingDisplayNames",3,"System.Int32");
    if(!keybind_text_m || !ui_text_m)
        wl3_log("conversations transfer button label unavailable (SetKeybindingText/GetText_UI missing); vanilla label kept");
    if(!keybind_text_m || !ui_text_m)keybind_text_m=NULL;
    return wl3_netmsg_register(CONV_REQUEST_TYPE,on_request,WL3_NETMSG_CLIENT_TO_HOST) &&
           wl3_netmsg_register(CONV_STATE_TYPE,on_state,WL3_NETMSG_HOST_TO_CLIENT);
}
/* GENERATED GUARDS */
static const unsigned char request_bytes[]={0x48,0x89,0x5c,0x24,0x10,0x48,0x89,0x6c,0x24,0x18,0x48,0x89,0x74,0x24,0x20,0x41,0x56,0x48,0x83,0xec,0x30,0x80,0x3d,0x78,0x21,0x24,0x03,0x00,0x49,0x8b,0xf1,0x49};
static const unsigned char request_receive_bytes[]={0x40,0x53,0x55,0x56,0x48,0x81,0xec,0x80,0x00,0x00,0x00,0x80,0x3d,0x03,0x29,0x24,0x03,0x00,0x48,0x8b,0xea,0x48,0x8b,0xf1,0x75,0x12,0x8b,0x0d,0x78,0x4f,0xba,0x02};
static const unsigned char reply_bytes[]={0x40,0x53,0x48,0x83,0xec,0x20,0x80,0x3d,0xa9,0x29,0x24,0x03,0x00,0x48,0x8b,0xda,0x75,0x12,0x8b,0x0d,0x00,0x50,0xba,0x02,0xe8,0x53,0xbf,0x9a,0xff,0xc6,0x05,0x92};
static const unsigned char completed_bytes[]={0x48,0x89,0x5c,0x24,0x08,0x57,0x48,0x83,0xec,0x20,0x0f,0xb6,0xfa,0x48,0x8b,0xd9,0x44,0x39,0x41,0x14,0x0f,0x85,0x89,0x00,0x00,0x00,0xc7,0x41,0x14,0x00,0x00,0x00};
static const unsigned char bark_completed_bytes[]={0x48,0x89,0x5c,0x24,0x08,0x48,0x89,0x74,0x24,0x10,0x57,0x48,0x83,0xec,0x20,0x80,0x3d,0x74,0x34,0x60,0x02,0x00,0x41,0x8b,0xf8,0x0f,0xb6,0xf2,0x48,0x8b,0xd9,0x75};
static const unsigned char adding_bytes[]={0x83,0x79,0x14,0x00,0x0f,0x97,0xc0,0xc3,0xcc,0xcc,0xcc,0xcc,0xcc,0xcc,0xcc,0xcc};
static const unsigned char waiting_bytes[]={0x48,0x8b,0x89,0xb0,0x01,0x00,0x00,0x48,0x85,0xc9,0x75,0x03,0x32,0xc0,0xc3,0x33,0xd2,0xe9,0x7a,0xc1,0x71,0x00,0xcc,0xcc,0xcc,0xcc,0xcc,0xcc,0xcc,0xcc,0xcc,0xcc};
static const unsigned char count_bytes[]={0x48,0x89,0x5c,0x24,0x08,0x57,0x48,0x83,0xec,0x20,0x80,0x3d,0x18,0xb2,0xbd,0x02,0x00,0x8b,0xfa,0x48,0x8b,0xd9,0x75,0x12,0x8b,0x0d,0x9a,0x3a,0x4d,0x02,0xe8,0x7d};
static const unsigned char start_bytes[]={0x48,0x89,0x4c,0x24,0x08,0x55,0x53,0x57,0x41,0x54,0x41,0x56,0x48,0x8d,0x6c,0x24,0xc9,0x48,0x81,0xec,0xb0,0x00,0x00,0x00,0x80,0x3d,0x24,0x70,0x26,0x03,0x00,0x48};
static const unsigned char remoteid_bytes[]={0x48,0x89,0x5c,0x24,0x08,0x57,0x48,0x83,0xec,0x20,0x80,0x3d,0xf0,0x19,0x24,0x03,0x00,0x48,0x8b,0xfa,0x48,0x8b,0xd9,0x75,0x12,0x8b,0x0d,0x7d,0x42,0xba,0x02,0xe8};
static const unsigned char currentplayer_bytes[]={0x48,0x89,0x6c,0x24,0x10,0x48,0x89,0x74,0x24,0x18,0x48,0x89,0x7c,0x24,0x20,0x41,0x56,0x48,0x83,0xec,0x20,0x80,0x3d,0x61,0x1d,0x24,0x03,0x00,0x48,0x8b,0xea,0x48};
static const unsigned char dispose_bytes[]={0x40,0x53,0x48,0x83,0xec,0x20,0x45,0x33,0xc0,0x33,0xd2,0x48,0x8b,0xd9,0xe8,0x6d,0x22,0x00,0x00,0x80,0x3d,0xe7,0x3f,0x24,0x03,0x00,0x75,0x12,0x8b,0x0d,0x7a,0x68};
static const unsigned char reset_bytes[]={0x40,0x53,0x48,0x83,0xec,0x20,0x80,0x3d,0xe1,0x55,0x26,0x03,0x00,0x48,0x8b,0xd9,0x75,0x12,0x8b,0x0d,0x8c,0xd8,0xbb,0x02,0xe8,0x43,0xed,0x9c,0xff,0xc6,0x05,0xca};
static const unsigned char suggest_bytes[]={0x48,0x89,0x6c,0x24,0x10,0x48,0x89,0x74,0x24,0x18,0x57,0x48,0x83,0xec,0x20,0x80,0x3d,0x5b,0x41,0x24,0x03,0x00,0x41,0x0f,0xb6,0xf0,0x8b,0xea,0x48,0x8b,0xf9,0x75};
static const unsigned char suggest_receive_bytes[]={0x48,0x89,0x74,0x24,0x10,0x57,0x48,0x83,0xec,0x20,0x80,0x3d,0x41,0x27,0x24,0x03,0x00,0x48,0x8b,0xfa,0x48,0x8b,0xf1,0x75,0x12,0x8b,0x0d,0xe1,0x4d,0xba,0x02,0xe8};
static const unsigned char give_bytes[]={0x40,0x57,0x48,0x83,0xec,0x20,0x80,0x3d,0x11,0x3d,0x24,0x03,0x00,0x48,0x8b,0xf9,0x75,0x12,0x8b,0x0d,0xf0,0x61,0xba,0x02,0xe8,0xb3,0xd2,0x9a,0xff,0xc6,0x05,0xfa};
static const unsigned char swap_bytes[]={0x48,0x83,0xec,0x28,0x48,0x8b,0x49,0x28,0x48,0x85,0xc9,0x74,0x39,0x83,0x79,0x18,0x01,0x7e,0x33,0x80,0x79,0x14,0x00,0x0f,0x94,0xc2,0x45,0x33,0xc0,0xe8,0x8e,0x40};
static const unsigned char faction_bytes[]={0x48,0x89,0x5c,0x24,0x08,0x57,0x48,0x83,0xec,0x20,0x80,0x3d,0x2a,0x9a,0x26,0x03,0x00,0x49,0x8b,0xf8,0x0f,0xb6,0xda,0x75,0x12,0x8b,0x0d,0xd9,0x16,0xbc,0x02,0xe8};
static const unsigned char endlocal_bytes[]={0x48,0x83,0xec,0x38,0x4c,0x8b,0x41,0x68,0x45,0x33,0xc9,0x48,0x8b,0x51,0x60,0x48,0xc7,0x44,0x24,0x28,0x00,0x00,0x00,0x00,0xc7,0x44,0x24,0x20,0xff,0xff,0xff,0xff};
static const unsigned char node_bytes[]={0x48,0x89,0x6c,0x24,0x18,0x56,0x41,0x56,0x41,0x57,0x48,0x83,0xec,0x30,0x80,0x3d,0x5a,0x42,0x24,0x03,0x00,0x41,0x8b,0xe8,0x44,0x8b,0xfa,0x48,0x8b,0xf1,0x75,0x12};
static const unsigned char click_bytes[]={0x40,0x53,0x48,0x81,0xec,0xc0,0x00,0x00,0x00,0x80,0x3d,0x72,0xa8,0x29,0x03,0x00,0x48,0x8b,0xd9,0x75,0x12,0x8b,0x0d,0xad,0x3f,0xbf,0x02,0xe8,0xb0,0x41,0xa0,0xff};
static const unsigned char cantransfer_bytes[]={0x40,0x53,0x48,0x83,0xec,0x20,0x80,0x3d,0x06,0xed,0x29,0x03,0x00,0x48,0x8b,0xd9,0x75,0x12,0x8b,0x0d,0x0c,0x7f,0xbf,0x02,0xe8,0x43,0x86,0xa0,0xff,0xc6,0x05,0xef};
static const unsigned char updateowner_bytes[]={0x40,0x53,0x48,0x83,0xec,0x20,0x80,0x3d,0x2e,0x8d,0x29,0x03,0x00,0x48,0x8b,0xd9,0x75,0x12,0x8b,0x0d,0x18,0x27,0xbf,0x02,0xe8,0x93,0x26,0xa0,0xff,0xc6,0x05,0x17};
static const unsigned char radio_started_bytes[]={0x48,0x89,0x5c,0x24,0x08,0x48,0x89,0x74,0x24,0x10,0x57,0x48,0x83,0xec,0x20,0x80,0x3d,0xdd,0xb0,0xc3,0x02,0x00,0x48,0x8b,0xda,0x48,0x8b,0xf9,0x75,0x12,0x8b,0x0d};
static const unsigned char radio_added_bytes[]={0x40,0x53,0x48,0x83,0xec,0x20,0x80,0x3d,0x84,0xb3,0xc3,0x02,0x00,0x48,0x8b,0xd9,0x75,0x12,0x8b,0x0d,0x70,0x23,0x54,0x02,0xe8,0x33,0x88,0x34,0xff,0xc6,0x05,0x6d};
static const unsigned char radio_ended_bytes[]={0x48,0x89,0x5c,0x24,0x18,0x57,0x48,0x83,0xec,0x30,0x80,0x3d,0x9e,0xb6,0xc3,0x02,0x00,0x48,0x8b,0xda,0x48,0x8b,0xf9,0x75,0x12,0x8b,0x0d,0x61,0x26,0x54,0x02,0xe8};
static const unsigned char radio_reset_bytes[]={0x40,0x53,0x48,0x83,0xec,0x20,0x33,0xd2,0x48,0x8b,0xd9,0xe8,0x00,0x5c,0x83,0xff,0x33,0xd2,0x48,0x8b,0xcb,0x48,0x83,0xc4,0x20,0x5b,0xe9,0x81,0xe6,0xff,0xff,0xcc};
static const unsigned char radio_scene_bytes[]={0xc6,0x81,0xb8,0x00,0x00,0x00,0x01,0xc3,0xcc,0xcc,0xcc,0xcc,0xcc,0xcc,0xcc,0xcc};
static const unsigned char radio_changed_bytes[]={0x40,0x53,0x41,0x56,0x48,0x83,0xec,0x38,0x4c,0x8b,0xf1,0x48,0x8b,0xda,0x33,0xc9,0xe8,0xcb,0xea,0x99,0xff,0x84,0xc0,0x0f,0x85,0xee,0x00,0x00,0x00,0x48,0x89,0x6c};
static const unsigned char canstart_bytes[]={0x48,0x89,0x5c,0x24,0x10,0x48,0x89,0x6c,0x24,0x18,0x57,0x48,0x83,0xec,0x20,0x80,0x3d,0xb4,0xc2,0x26,0x03,0x00,0x49,0x8b,0xd8,0x8b,0xfa,0x48,0x8b,0xe9,0x75,0x12};
static const unsigned char isremote_bytes[]={0x48,0x83,0x79,0x28,0x00,0x0f,0x94,0xc0,0xc3,0xcc,0xcc,0xcc,0xcc,0xcc,0xcc,0xcc,0x48,0x8b,0x41,0x78,0xc3,0xcc,0xcc,0xcc,0xcc,0xcc,0xcc,0xcc,0xcc,0xcc,0xcc,0xcc};
/* t18: hookgen.py output (re/GameAssembly.dll), 1 alias each. */
static const unsigned char tick_bytes[]={0x48,0x89,0x5c,0x24,0x10,0x57,0x48,0x83,0xec,0x60,0x80,0x3d,0x00,0x72,0x00,0x03};
static const unsigned char confirm_send_bytes[]={0x48,0x89,0x74,0x24,0x10,0x57,0x48,0x83,0xec,0x30,0x80,0x3d,0xf2,0x42,0x24,0x03};
static const unsigned char confirm_recv_bytes[]={0x48,0x89,0x74,0x24,0x10,0x57,0x48,0x83,0xec,0x20,0x80,0x3d,0xb3,0x36,0x24,0x03};
static const unsigned char serverstart_bytes[]={0x48,0x89,0x5c,0x24,0x18,0x48,0x89,0x74,0x24,0x20,0x57,0x48,0x83,0xec,0x20,0x80,0x3d,0x5c,0x5d,0x26,0x03,0x00,0x48,0x8b,0xfa,0x48,0x8b,0xd9,0x75,0x12,0x8b,0x0d};
/* t45: mod/tools/hookgen.py 'InXile.UI.WL3.ConversationWindow$$ResetInputBlockedForHealing'
 * (1 alias): mov byte ptr [rcx+0x1e4],0 ; ret ; int3 padding. Stolen 7 (the mov). */
static const unsigned char heal_reset_bytes[]={0xc6,0x81,0xe4,0x01,0x00,0x00,0x00,0xc3,0xcc,0xcc,0xcc,0xcc,0xcc,0xcc,0xcc,0xcc};
static const wl3_hook hooks[]={
{{"conversation request",0x9459A0,request_bytes,NULL,sizeof(request_bytes),NULL,0},5,(void *)request_detour,&request_original},
{{"conversation request_receive",0x945220,request_receive_bytes,NULL,sizeof(request_receive_bytes),NULL,0},11,(void *)request_receive_detour,&request_receive_original},
{{"conversation reply",0x945180,reply_bytes,NULL,sizeof(reply_bytes),NULL,0},6,(void *)reply_detour,&reply_original},
{{"conversation completed",0x15E6CF0,completed_bytes,NULL,sizeof(completed_bytes),NULL,0},5,(void *)completed_detour,&completed_original},
{{"conversation bark_completed",0x15E6C30,bark_completed_bytes,NULL,sizeof(bark_completed_bytes),NULL,0},5,(void *)bark_completed_detour,&bark_completed_original},
{{"conversation adding",0x15E6BE0,adding_bytes,NULL,sizeof(adding_bytes),NULL,0},7,(void *)adding_detour,&adding_original},
{{"conversation waiting",0x8EBCD0,waiting_bytes,NULL,sizeof(waiting_bytes),NULL,0},7,(void *)waiting_detour,&waiting_original},
{{"conversation count",0x1008E50,count_bytes,NULL,sizeof(count_bytes),NULL,0},5,(void *)count_detour,&count_original},
{{"conversation start",0x920950,start_bytes,NULL,sizeof(start_bytes),NULL,0},5,(void *)start_detour,&start_original},
{{"conversation remoteid",0x946130,remoteid_bytes,NULL,sizeof(remoteid_bytes),NULL,0},5,(void *)remoteid_detour,&remoteid_original},
{{"conversation currentplayer",0x945DB0,currentplayer_bytes,NULL,sizeof(currentplayer_bytes),NULL,0},5,(void *)currentplayer_detour,&currentplayer_original},
{{"conversation dispose",0x943B30,dispose_bytes,NULL,sizeof(dispose_bytes),NULL,0},6,(void *)dispose_detour,&dispose_original},
{{"conversation reset",0x922390,reset_bytes,NULL,sizeof(reset_bytes),NULL,0},6,(void *)reset_detour,&reset_original},
{{"conversation suggest",0x9439D0,suggest_bytes,NULL,sizeof(suggest_bytes),NULL,0},5,(void *)suggest_detour,&suggest_original},
{{"conversation suggest_receive",0x9453F0,suggest_receive_bytes,NULL,sizeof(suggest_receive_bytes),NULL,0},5,(void *)suggest_receive_detour,&suggest_receive_original},
{{"conversation give",0x943E20,give_bytes,NULL,sizeof(give_bytes),NULL,0},6,(void *)give_detour,&give_original},
{{"conversation swap",0x944D40,swap_bytes,NULL,sizeof(swap_bytes),NULL,0},8,(void *)swap_detour,&swap_original},
{{"conversation faction",0x91DF50,faction_bytes,NULL,sizeof(faction_bytes),NULL,0},5,(void *)faction_detour,&faction_original},
{{"conversation endlocal",0x943C00,endlocal_bytes,NULL,sizeof(endlocal_bytes),NULL,0},8,(void *)endlocal_detour,&endlocal_original},
{{"conversation node",0x9438D0,node_bytes,NULL,sizeof(node_bytes),NULL,0},5,(void *)node_detour,&node_original},
{{"conversation click",0x8ECF20,click_bytes,NULL,sizeof(click_bytes),NULL,0},9,(void *)click_detour,&click_original},
{{"conversation cantransfer",0x8E8A90,cantransfer_bytes,NULL,sizeof(cantransfer_bytes),NULL,0},6,(void *)cantransfer_detour,&cantransfer_original},
{{"conversation updateowner",0x8EEA40,updateowner_bytes,NULL,sizeof(updateowner_bytes),NULL,0},6,(void *)updateowner_detour,&updateowner_original},
{{"conversation radio_started",0xFA8B40,radio_started_bytes,NULL,sizeof(radio_started_bytes),NULL,0},5,(void *)radio_started_detour,&radio_started_original},
{{"conversation radio_added",0xFA88A0,radio_added_bytes,NULL,sizeof(radio_added_bytes),NULL,0},6,(void *)radio_added_detour,&radio_added_original},
{{"conversation radio_ended",0xFA8580,radio_ended_bytes,NULL,sizeof(radio_ended_bytes),NULL,0},5,(void *)radio_ended_detour,&radio_ended_original},
{{"conversation radio_reset",0xFA8F70,radio_reset_bytes,NULL,sizeof(radio_reset_bytes),NULL,0},6,(void *)radio_reset_detour,&radio_reset_original},
{{"conversation radio_scene",0xFA8D90,radio_scene_bytes,NULL,sizeof(radio_scene_bytes),NULL,0},7,(void *)radio_scene_detour,&radio_scene_original},
{{"conversation radio_changed",0xFA8C70,radio_changed_bytes,NULL,sizeof(radio_changed_bytes),NULL,0},8,(void *)radio_changed_detour,&radio_changed_original},
{{"conversation canstart",0x91B6C0,canstart_bytes,NULL,sizeof(canstart_bytes),NULL,0},5,(void *)canstart_detour,&canstart_original},
{{"conversation isremote",0x945CF0,isremote_bytes,NULL,sizeof(isremote_bytes),NULL,0},5,(void *)isremote_detour,&isremote_original},
{{"conversation serverstart",0x921C20,serverstart_bytes,NULL,sizeof(serverstart_bytes),NULL,0},5,(void *)serverstart_detour,&serverstart_original},
{{"conversation tick",0xBDA7F0,tick_bytes,NULL,sizeof(tick_bytes),NULL,0},5,(void *)tick_detour,&tick_original},
{{"conversation confirm_send",0x943840,confirm_send_bytes,NULL,sizeof(confirm_send_bytes),NULL,0},5,(void *)confirm_send_detour,&confirm_send_original},
{{"conversation confirm_recv",0x944480,confirm_recv_bytes,NULL,sizeof(confirm_recv_bytes),NULL,0},5,(void *)confirm_recv_detour,&confirm_recv_original},
{{"conversation heal_reset",0x8ED8F0,heal_reset_bytes,NULL,sizeof(heal_reset_bytes),NULL,0},7,(void *)heal_reset_detour,&heal_reset_original}
};
static const char *const deps[]={"identity_assign","net_fixes","ui_api","netmsg_core","own_runtime"};
static wl3_feature conversations={"conversations",WL3_REQUIRES_3P|WL3_MANDATORY,NULL,0,hooks,WL3_COUNT(hooks),offsets,WL3_COUNT(offsets),post,deps,WL3_COUNT(deps),0,0};
WL3_REGISTER(conversations);

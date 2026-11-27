/* Embedded in conv_runtime.c after its native admission helpers. All wire fields
 * are fixed-width little-endian (the supported game is Windows x64). No pointers,
 * claimed client faction or managed callback tickets cross this protocol. */
#ifdef CONV_PROTOCOL_EMBED
#define CONV_PROTOCOL_VERSION WL3_CONVERSATION_PROTOCOL_VERSION
#define CONV_REQUEST_TYPE 0x7e60u
#define CONV_STATE_TYPE 0x7e61u
enum { CONV_SYNC=1, CONV_INVITE=2, CONV_RESULT=3 };
typedef struct {
    uint64_t id,generation,serial,token,term;
    uint32_t version,op,actor,target;
    int32_t value,request;
    uint32_t members,authority,suggested,preview;
    int32_t suggestion[3],node;
} conv_packet;
_Static_assert(sizeof(conv_packet)==96,"conversation protocol layout");
static uint64_t next_generation,next_token;
static bool holding_replay;
static bool script_replay;
static void host_request(int source,const conv_packet *p);
static void on_state(void *connection,const unsigned char *bytes,size_t length);
static conv_packet packet(conv_record *r,unsigned op) {
    conv_packet p;memset(&p,0,sizeof(p));p.version=CONV_PROTOCOL_VERSION;
    p.id=r->id;p.generation=r->generation;p.term=r->term;p.op=op;return p;
}
static void submit(conv_packet *p) {
    if(wl3_local_faction()==0)host_request(0,p);
    else if(!wl3_netmsg_send_to_server(CONV_REQUEST_TYPE,p,sizeof(*p)))
        wl3_log("conversations request send failed uid=%llu op=%u",p->id,p->op);
}
static void callback_result(conv_record *r,int request,int target,bool success) {
    uint32_t handle;void *callback,*flow,*controller;bool ok;
    if(!conv_reply(&r->seats,request,target,success))return;
    /* t38: a manual invite completes without the script node's controller (whose
     * completion event moves or ends the inviter's conversation; see invite_manual). */
    if(r->manual_request && request==r->manual_request) {manual_done(r,r->seats.successes!=0,0);return;}
    ok=r->seats.successes!=0;handle=r->callback_root;callback=handle?wl3_gc_target(handle):NULL;
    r->callback_root=0;r->seats.waiting=0;r->deadline=0;
    flow=flow_of(r);controller=flow?F(void *,flow,0xb8):NULL;
    if(callback) {void *args[2]={&ok,&request};wl3_ui_call(callback,"Invoke",2,args);}
    else if(controller)completed_original(controller,ok,request,NULL);
    if(handle)wl3_gc_free(handle);
}
static void try_invite(conv_record *r) {
    void *net=net_of(r);bool ok;conv_packet reply;uint64_t token=r->pending_grant;
    /* A level-loading peer has no safe local join path. Complete unsuccessfully
     * with an explicit diagnostic; never recreate this dialogue after it ends. */
    if(token && r->pending_script && !local_add_ready()) {
        r->pending_grant=0;
        wl3_log("conversations script add skipped uid=%llu target=%d: still loading or game unavailable",r->id,wl3_local_faction());
        reply=packet(r,CONV_JOIN);reply.token=token;reply.value=0;submit(&reply);return;
    }
    if(!token || !r->native_ready || !net)return;
    r->pending_grant=0;ok=flow_of(r)!=NULL;
    if(r->pending_script) {
        ok=can_join_policy(net,conv_index(wl3_local_faction()),true,r->pending_ignore_range);
        if(ok && !flow_of(r))ok=join_existing(net,r);
    } else if(!ok && can_join_seat(net,conv_index(wl3_local_faction())))ok=join_existing(net,r);
    reply=packet(r,CONV_JOIN);reply.token=token;reply.value=ok?1:0;submit(&reply);
}
static void apply_event(conv_record *r,const conv_packet *p) {
    int local=conv_index(wl3_local_faction());void *net=net_of(r);
    /* t18: a grant names the node control was handed over at. A peer whose
     * window missed the holder's node message catches up before it can act. */
    /* The host is excluded: its own local client applies the relayed move later
     * in this frame (a hand-over to the host is held for that, see host_request). */
    if(p->op==CONV_AUTHORITY && wl3_local_faction()!=0)catch_up(r,p->node);
    sync_authority(r);track_holder(r);update_panel();
    if(p->op==CONV_RESYNC) {
        if(p->node>=0)rerender(r,p->node,p->value);
        else if((int)p->target==local && r->seats.authority==local)request_resync(r,CONV_RESYNC_REPORT);
    } else if(p->op==CONV_INVITE && (int)p->target==local) {
        r->pending_script=p->value==1;r->pending_ignore_range=r->pending_script && p->preview==1;
        r->pending_grant=p->token;try_invite(r);
    } else if(p->op==CONV_RESULT && (int)p->actor==local)
        callback_result(r,p->request,(int)p->target,p->value!=0);
    else if(p->op==CONV_SUGGEST && p->preview && net) {
        /* This is a host-authenticated preview, reconstructed locally. The old
         * wire receiver is never used to establish control provenance. */
        Il2CppObject *msg=wl3_object_new(wl3_class("","ConversationNodeIdSuggestedMsg"));
        if(msg) {F(int,msg,0x10)=p->value;F(bool,msg,0x14)=true;suggest_receive_original(net,msg,NULL);}
    }
    /* t45: the host refused this peer's native join (last: it may release the record). */
    if(p->op==CONV_RESULT && p->request==CONV_NATIVE_JOIN && !p->value && (int)p->target==local)native_join_refused(r);
}
/* Suggestions belong to the node they were made at. A host that is not seated
 * never sees its own node-change event, so drop them once LastNodeId moves. */
static void expire_suggestions(conv_record *r) {
    void *net=net_of(r);
    if(net && F(int,net,0x40)!=r->suggest_node) {r->seats.suggested=0;r->suggest_node=F(int,net,0x40);}
}
static void publish(conv_record *r,conv_packet *p) {
    if(wl3_local_faction()==0)expire_suggestions(r);
    p->generation=r->generation;p->serial=++r->serial;p->term=r->term;p->members=r->seats.members;
    p->authority=(uint32_t)r->seats.authority;p->suggested=r->seats.suggested;
    memcpy(p->suggestion,r->seats.suggestion,sizeof(p->suggestion));
    /* Send before local effects: joining the host can synchronously ACK and
     * publish the next revision from inside the native start callback. */
    if(wl3_netmsg_broadcast_to_clients(CONV_STATE_TYPE,p,sizeof(*p),NULL)<conv_count(present()&6u))
        wl3_fail_closed("conversation canonical broadcast failed");
    apply_event(r,p);
}
/* t18: a refused transfer must give the requester its input back at once (it
 * released native authority when it sent), so publish a state refresh naming it. */
static void deny(conv_record *r,int source,const conv_packet *p,const char *reason) {
    wl3_log("conversations denied faction=%d uid=%llu generation=%llu op=%u reason=%s",conv_faction(source),p->id,p->generation,p->op,reason);
    if(p->op==CONV_AUTHORITY && r && r->generation && (r->seats.members&conv_bit(source))) {
        conv_packet out=packet(r,CONV_SYNC);out.actor=(uint32_t)source;out.request=-CONV_AUTHORITY;publish(r,&out);
    }
}
/* t63 (t56 R4): a refused invitation from an authenticated, seated sender completes its
 * add request now instead of after the 15 s deadline (adding_detour), with the outcome
 * that deadline would give for that target. Same CONV_RESULT the authored-node refusal
 * publishes (actor=sender, target, request, value 0). Only for a valid target seat other
 * than the sender and a positive request id: the only replies a holder can be waiting for
 * (conv_reply ignores anything else). Called after the generation/presence/seat checks. */
static void refuse_invite(conv_record *r,int source,const conv_packet *p,const char *reason) {
    int target=(int)p->target;
    deny(r,source,p,reason);
    if(conv_bit(target) && target!=source && p->request>0) {
        conv_packet out=packet(r,CONV_RESULT);out.actor=(uint32_t)source;out.target=(uint32_t)target;out.request=p->request;out.value=0;
        wl3_log("conversations invite refusal answered uid=%llu holder=%d target=%d request=%d",r->id,conv_faction(source),conv_faction(target),p->request);
        publish(r,&out);
    }
}
static void host_request(int source,const conv_packet *p) {
    conv_record *r=find(p->id,false);conv_packet out;unsigned bit=conv_bit(source);int target=(int)p->target;
#define CONV_DENY(reason) do {deny(r,source,p,reason);return;} while(0)
    /* t18: the former single "identity-or-canonical-fields" reason is split. In
     * the field log every generation=0 op=1 denial was a guest's start-time
     * snapshot request for a bark the host had already ended and retired. */
    if(!r || !r->generation)CONV_DENY("unknown-or-ended-uid");
    if(!bit || !(present()&bit))CONV_DENY("sender-not-present");
    if(p->actor || p->serial || p->members || p->authority || p->suggested)CONV_DENY("canonical-fields-set");
    if(p->op==CONV_SYNC) {out=packet(r,CONV_SYNC);publish(r,&out);return;}
    if(p->generation!=r->generation)CONV_DENY("stale-generation");
    out=packet(r,p->op);out.actor=(uint32_t)source;out.target=p->target;out.value=p->value;out.request=p->request;
    if(p->op==CONV_JOIN) {
        if(!p->token || r->invite_ticket[source]!=p->token || GetTickCount64()>r->invite_deadline[source] ||
           (p->value!=0 && p->value!=1))CONV_DENY("invitation-token-or-value");
        out.op=CONV_RESULT;out.actor=(uint32_t)r->invite_source[source];out.target=(uint32_t)source;
        out.request=r->invite_wire[source];r->invite_ticket[source]=0;
        if(p->value)r->seats.members|=bit;
    } else {
        if(!(r->seats.members&bit))CONV_DENY("not-seated");
        if(p->op==CONV_INVITE) {
            bool script=p->value==1,ignore_range=false;void *node=NULL,*net=net_of(r),*flow=flow_of(r);
            if(source!=r->seats.authority || p->term!=r->term || !conv_bit(target) || target==source ||
               !(present()&conv_bit(target)) || p->request<=0) {refuse_invite(r,source,p,"invitation-authority-or-target");return;}
            if(p->value<0 || p->value>1 || p->preview) {refuse_invite(r,source,p,"invitation-policy");return;}
            /* Authenticated holder identifies the add node; only host data can
             * authorize its range exemption, and only at the observed node. */
            if(script) {
                node=script_add_node(net,p->node);
                if(!((flow && F(int,flow,0x10)==p->node) || (net && F(int,net,0x40)==p->node))) {
                    /* Server receive precedes the host's LocalClient node relay
                     * (same ordering as t18's held handover). Wait for observation,
                     * never authorize the exemption from the client claim alone.
                     * t63: also when the lookup failed. After a trigger node the
                     * relay that carries the new file (LastFileNameHash) is the same
                     * one not yet applied, so the replay looks the node up again. */
                    if(source>0 && !script_replay) {
                        if(!(r->script_queued&conv_bit(target))) {
                            r->script_queued|=conv_bit(target);r->queued_source[target]=source;r->queued_request[target]=p->request;
                            r->queued_node[target]=p->node;r->queued_term[target]=p->term;r->queued_deadline[target]=GetTickCount64()+1500;
                            wl3_log("conversations script add awaits host node uid=%llu target=%d node=%d",r->id,conv_faction(target),p->node);
                        }
                        return;
                    }
                    node=NULL;
                }
                if(!node) {
                    out.op=CONV_RESULT;out.value=0;
                    wl3_log("conversations script add refused uid=%llu target=%d node=%d: not the current authored add node",r->id,conv_faction(target),p->node);
                    publish(r,&out);return;
                }
                ignore_range=F(bool,node,0x91);out.preview=ignore_range?1u:0u;out.node=p->node;
            }
            if(r->seats.members&conv_bit(target)) {out.op=CONV_RESULT;out.value=1;}
            else if(!can_join_policy(net,target,script,ignore_range)) {out.op=CONV_RESULT;out.value=0;}
            else {
                r->invite_ticket[target]=++next_token;r->invite_source[target]=source;
                r->invite_wire[target]=p->request;r->invite_deadline[target]=GetTickCount64()+15000;
                out.token=r->invite_ticket[target];
            }
        } else if(p->op==CONV_LEAVE) {
            if(source==r->seats.authority)++r->term;
            conv_remove(&r->seats,source);
        } else if(p->op==CONV_AUTHORITY) {
            if(p->term!=r->term || !(present()&conv_bit(p->value)))CONV_DENY("authority-term-or-target");
            if(source!=r->seats.authority)CONV_DENY("not-authority-holder");
            /* t18: the old holder's node message reached the host's SERVER together
             * with this request, but the host's own (local) client applies the
             * relay later (NetworkIdentity.UNetStaticUpdate: NetworkServer.Update,
             * then NetworkClient.UpdateClients -> LocalClient queue). Granting the
             * host first makes it ignore that move (it would hold authority) and
             * strands it. Every hand-over to a seated host therefore waits at least
             * two frames, and until the host entered the hand-over node (<=1.5 s);
             * a revisit of an already-entered node is covered by the frame wait. */
            if(p->value==0 && !holding_replay) {
                void *hflow=flow_of(r);
                if(hflow && p->node>=0 && !F(bool,hflow,0x56)) {
                    if(r->held)CONV_DENY("grant-already-held");
                    r->held=true;r->held_frames=0;++held_count;r->held_source=source;r->held_since=GetTickCount64();r->held_node=p->node;r->held_term=p->term;
                    wl3_log("conversations grant to host held uid=%llu host_entered=%d handover_node=%d",r->id,handover_node(r,hflow),p->node);
                    return;
                }
            }
            if(!conv_transfer(&r->seats,source,p->value))CONV_DENY("not-authority-holder");
            ++r->term;out.node=p->node; /* the old holder's node at hand-over (catch-up) */
        } else if(p->op==CONV_SUGGEST) {
            void *net=net_of(r);
            if(p->preview>1 || (p->preview && (source!=r->seats.authority || p->term!=r->term)) ||
               !net || p->node!=F(int,net,0x40))CONV_DENY("preview-authority-or-node");
            out.preview=p->preview;expire_suggestions(r);
            if(!p->preview) {r->seats.suggested|=bit;r->seats.suggestion[source]=p->value;}
        } else if(p->op==CONV_RESYNC) {
            /* t18 recovery. The holder is authoritative for the node; any other
             * seat (or the watchdog) only asks the holder to report it. */
            int holder=r->seats.authority;void *hflow=flow_of(r);ULONGLONG now=GetTickCount64();
            if(p->value<CONV_RESYNC_MANUAL || p->value>CONV_RESYNC_REPORT)CONV_DENY("resync-reason");
            if(p->value!=CONV_RESYNC_REPORT && now<r->last_resync+1500)CONV_DENY("resync-rate");
            r->last_resync=now;out.target=(uint32_t)holder;
            if(source==holder && p->node>=0)out.node=p->node;
            else if(holder==0 && hflow)out.node=handover_node(r,hflow);
            else if(p->value==CONV_RESYNC_REPORT)CONV_DENY("resync-report-not-holder");
            else out.node=-1;
        } else CONV_DENY("unknown-operation");
    }
    wl3_log("conversations control uid=%llu generation=%llu op=%u sender=%d target=%u value=%d node=%d seats=%u holder=%d",
            r->id,r->generation,out.op,conv_faction(source),out.target,out.value,out.node,r->seats.members,conv_faction(r->seats.authority));
    publish(r,&out);
#undef CONV_DENY
}
static void replay_script_invites(conv_record *r,ULONGLONG now) {
    int target;void *net=net_of(r),*flow=flow_of(r);
    for(target=0;target<3;++target)if(r->script_queued&conv_bit(target)) {
        int source=r->queued_source[target],node=r->queued_node[target];conv_packet p;
        bool observed=(flow && F(int,flow,0x10)==node) || (net && F(int,net,0x40)==node);
        bool valid=(present()&conv_bit(target)) && (r->seats.members&conv_bit(source)) && r->seats.authority==source && r->term==r->queued_term[target];
        if(!observed && valid && now<r->queued_deadline[target])continue;
        r->script_queued&=~conv_bit(target);p=packet(r,CONV_INVITE);p.target=(uint32_t)target;p.value=1;
        p.node=node;p.request=r->queued_request[target];p.term=r->queued_term[target];
        if(!valid || !observed) {
            p.op=CONV_RESULT;p.actor=(uint32_t)source;p.value=0;
            wl3_log("conversations script add refused uid=%llu target=%d node=%d: host node wait expired or invitation superseded",r->id,conv_faction(target),node);
            publish(r,&p);
        } else {script_replay=true;host_request(source,&p);script_replay=false;}
    }
}
/* Host tick: replay a held hand-over once the host's window applied the relayed
 * node (or after 1.5 s; then follow only a received-but-unapplied node). */
static void release_held(conv_record *r,ULONGLONG now) {
    void *hflow=flow_of(r);conv_packet p=packet(r,CONV_AUTHORITY);
    p.value=0;p.node=r->held_node;p.term=r->held_term;
    if(!hflow || F(bool,hflow,0x56) || (r->held_frames>=2 && handover_node(r,hflow)==p.node) || now>r->held_since+1500) {
        if(hflow && handover_node(r,hflow)!=p.node)catch_up(r,p.node);
        r->held=false;if(held_count)--held_count;
        wl3_log("conversations held grant released uid=%llu host_entered=%d handover_node=%d after %llu ms",r->id,hflow?handover_node(r,hflow):-1,p.node,now-r->held_since);
        holding_replay=true;host_request(r->held_source,&p);holding_replay=false;
    }
}
static void on_request(void *connection,const unsigned char *bytes,size_t length) {
    conv_packet p;int source;
    if(!wl3_feature_active(&conversations) || wl3_local_faction()!=0)return;
    source=conv_index(wl3_netmsg_sender_faction(connection));if(source<=0 || length!=sizeof(p)) {wl3_log("conversations denied faction=%d reason=sender-or-length bytes=%zu",conv_faction(source),length);return;}
    memcpy(&p,bytes,sizeof(p));if(p.version!=CONV_PROTOCOL_VERSION) {wl3_log("conversations denied faction=%d reason=schema",conv_faction(source));return;}
    host_request(source,&p);
}
static void dispatch_invites(conv_record *r) {
    int i;unsigned targets=r->pending_invites;if(!r->generation)return;r->pending_invites=0;
    for(i=0;i<3;i++)if(targets&conv_bit(i)) {
        conv_packet p=packet(r,CONV_INVITE);p.target=(uint32_t)i;p.request=r->seats.request;
        if(r->script_add && r->seats.request!=r->manual_request) {p.value=1;p.node=r->add_node;}
        submit(&p);
    }
}
static void on_state(void *connection,const unsigned char *bytes,size_t length) {
    conv_packet p;conv_record *r;size_t i;
    if(!wl3_feature_active(&conversations))return;
    if(wl3_local_faction()==0 || length!=sizeof(p) ||
       wl3_netmsg_sender_faction(connection)!=0) {wl3_log("conversations denied canonical state reason=sender-or-length bytes=%zu",length);return;}
    memcpy(&p,bytes,sizeof(p));
    if(p.version!=CONV_PROTOCOL_VERSION || !p.id || !p.generation || !p.serial || (p.members&~7u) ||
       (p.suggested&~p.members) || (p.members && !(p.members&conv_bit((int)p.authority)))) {wl3_log("conversations denied canonical state reason=invalid-schema-or-membership");return;}
    for(i=0;i<WL3_COUNT(retired);i++)if(retired[i].id==p.id && p.generation<=retired[i].generation)return;
    r=find(p.id,true);if(!r)return;
    if(r->generation && (p.generation<r->generation || (p.generation==r->generation && p.serial<=r->serial)))return;
    r->generation=p.generation;r->serial=p.serial;r->term=p.term;r->seats.members=p.members;r->seats.authority=(int)p.authority;
    r->seats.suggested=p.suggested;memcpy(r->seats.suggestion,p.suggestion,sizeof(p.suggestion));
    /* t18: our transfer was granted (control moved) or explicitly refused. */
    if(r->releasing && (r->seats.authority!=conv_index(wl3_local_faction()) ||
       (p.op==CONV_SYNC && (int)p.actor==conv_index(wl3_local_faction()) && p.request==-CONV_AUTHORITY)))r->releasing=false;
    apply_event(r,&p);dispatch_invites(r);
}
static void send_control(conv_record *r,int kind,int value) {
    conv_packet p=packet(r,(unsigned)kind);p.value=value;submit(&p);
}
#else
typedef int conv_protocol_embedded_translation_unit;
#endif

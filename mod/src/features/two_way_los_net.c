/* Transport for two_way_los's fight message 0x7EA7 (host -> client, sent with every turn change and re-sent for
 * every live fight each WL3_LOS_RESEND_MS).
 * - Three-player sessions: netmsg.h, feature two_way_los_3p (WL3_REQUIRES_3P); the registry authenticates the host,
 *   and the lobby fingerprint guarantees every guest has the handler.
 * - Two-player sessions: UNET's public message handlers through unet_public.h. wl3_mo_peer_capable() (the
 *   mod-options HELLO/ACK at WL3_MO_VERSION) doesn't prove that a guest has this message's handler: a guest
 *   registers 0x7EA7 on its NetworkClient from two_way_los's frame tick, and a build of the mod without this feature
 *   never does. So once its handler is registered on its current client and the host has ACKed it, a guest sends the
 *   host a proof frame 0x7EA8, and the host sends fight messages only to connections that proved theirs (keyed by
 *   connection and connectionId, forgotten when the connection goes); until every connected guest has, the host's
 *   transport isn't ready and two_way_los keeps the rule off. The host registers the proof's handler only from its
 *   own frame tick, so a proof can arrive before it (a server started outside a level, or a host still loading): the
 *   host answers every proof it accepts with an acknowledgement on 0x7EA7 (wl3_los_encode_ack), and the guest
 *   re-sends its proof with WL3_LOS_PROOF_BACKOFF_* until it is acknowledged, at most WL3_LOS_PROOF_ATTEMPTS times
 *   per client, so a host without the handler logs UNET's unknown-ID error at most that many times per guest client.
 *   Every frame, proof and acknowledgement included, is sent isolated, so a peer without the handler loses only that
 *   frame; a frame the channel can't take isolated is skipped and retried from the next housekeeping tick. A guest
 *   accepts fight messages and acknowledgements only from its own upstream connection after the host's ACK.
 * Missing UNET metadata or a handler collision leaves the 2P transport off. Main thread only. */
#include "../core/framework.h"
#include "../game/netmsg.h"
#include "ui_api.h"
#include "mod_options_api.h"
#include "two_way_los.h"
#include "unet_public.h"
#include <stdbool.h>
#include <string.h>

static wl3_feature two_way_los_3p;
static wl3_los_receive_fn receive_handler;

/* ---- two-player public UNET transport ---------------------------------------------------------------------- */
static void on_frame(void *conn,uint16_t type,wl3_up_from from,const unsigned char *p,size_t n);
static wl3_up_endpoint endpoint={.method_name="WL3_TwoWayLosReceive",.host_types={(uint16_t)WL3_LOS_PROOF_TYPE},.host_count=1,
                                 .guest_types={(uint16_t)WL3_LOS_FIGHT_TYPE},.guest_count=1,.max_payload=64,.receive=on_frame};
static int init_ok,client_registered,logged_sent_id,logged_skipped_id;
static struct { int acked,gave_up; unsigned attempts; uint64_t next_ms; } proving;
static wl3_up_peers proven;
static int owed_ids[WL3_UP_PEERS];

static int send2(void *conn,uint16_t type,const unsigned char *p,size_t n) {
    if(!conn || !n || n>64)return 0;
    return wl3_up_send(conn,type,p,n,1,NULL);
}
static void note_send(int id,int result) {
    if(result>0 && id!=logged_sent_id) {
        logged_sent_id=id;
        wl3_log("two_way_los_net: 2P fight message 0x7EA7 sent isolated to connection %d (flushed, last in its packet)",id);
    } else if(result<0 && id!=logged_skipped_id) {
        logged_skipped_id=id;
        wl3_log("two_way_los_net: 2P fight message to connection %d skipped: channel 0 has queued packets or isn't usable; "
            "retried from the next housekeeping tick",id);
    }
}

/* ---- host: guests that proved their handler -------------------------------------------------------------------- */
static void owe(int id,int owed) {
    int k,free_slot=-1;
    for(k=0;k<WL3_UP_PEERS;++k) {
        if(owed_ids[k]==id){if(!owed)owed_ids[k]=0;return;}
        if(!owed_ids[k] && free_slot<0)free_slot=k;
    }
    if(owed && free_slot>=0)owed_ids[free_slot]=id;
}
static void prove(void *conn) {
    if(wl3_up_peer_index(&proven,conn)>=0 || wl3_up_peer_add(&proven,conn)<=0)return;
    owe(wl3_up_connection_id(conn),1);
    wl3_log("two_way_los_net: 2P guest connection %d proved its fight message handler (0x7EA8)",wl3_up_connection_id(conn));
}
static void forget_departed(void) {
    int dropped[WL3_UP_PEERS],n,k;
    if(!wl3_up_is_host()) {wl3_up_peers_clear(&proven);memset(owed_ids,0,sizeof(owed_ids));return;}
    n=wl3_up_peers_prune(&proven,dropped,WL3_UP_PEERS);
    for(k=0;k<n && k<WL3_UP_PEERS;++k)owe(dropped[k],0);
}
static int unproven(void *conn,void *context) {(void)context;return wl3_up_peer_index(&proven,conn)<0;}
static int every_guest_proven(void) {return wl3_up_each_guest(unproven,NULL)==0;}

/* ---- receive and register ---------------------------------------------------------------------------------------- */
static void acknowledge(void *conn) {
    unsigned char a[WL3_LOS_ACK_SIZE];
    wl3_los_encode_ack(a);
    (void)send2(conn,(uint16_t)WL3_LOS_FIGHT_TYPE,a,sizeof(a));
}
static void on_frame(void *conn,uint16_t type,wl3_up_from from,const unsigned char *p,size_t n) {
    if(wl3_up_is_host()) {
        if(type==(uint16_t)WL3_LOS_PROOF_TYPE && from==WL3_UP_FROM_GUEST && p && wl3_los_decode_proof(p,n)) {
            prove(conn);acknowledge(conn);
        }
        return;
    }
    if(type!=(uint16_t)WL3_LOS_FIGHT_TYPE || from!=WL3_UP_FROM_HOST || !wl3_mo_peer_capable() || !p)return;
    if(!wl3_los_decode_ack(p,n)) {
        if(receive_handler)receive_handler(p,n);
    } else if(!proving.acked) {
        proving.acked=1;wl3_log("two_way_los_net: 2P host acknowledged the proof 0x7EA8 (attempt %u)",proving.attempts);
    }
}
static int note_registration(wl3_up_reg_result r,const char *where) {
    unsigned id=r.on_server?WL3_LOS_PROOF_TYPE:WL3_LOS_FIGHT_TYPE;
    if(r.verdict==WL3_UP_REG_COLLISION)
        wl3_log("two_way_los_net: 2P id 0x%X already owned by another handler on %s; two-way line of sight stays off in 2P",r.collided,where);
    else if(r.verdict==WL3_UP_REG_ADDED)
        wl3_log("two_way_los_net: 2P handler 0x%X registered on %s",id,where);
    return r.verdict==WL3_UP_REG_OK || r.verdict==WL3_UP_REG_ADDED;
}
static void register_client(void) {
    wl3_up_reg_result r=wl3_up_register(&endpoint);
    int was;
    if(r.new_client)client_registered=0;
    was=client_registered;
    client_registered=note_registration(r,"NetworkClient");
    if(client_registered && !was)memset(&proving,0,sizeof(proving));
}
static void prove_to_host(uint64_t now) {
    void *up=wl3_up_upstream();unsigned char p[WL3_LOS_PROOF_SIZE];
    if(proving.acked || !client_registered || !up || !wl3_mo_peer_capable() || now<proving.next_ms)return;
    if(proving.attempts>=WL3_LOS_PROOF_ATTEMPTS) {
        if(!proving.gave_up) {
            proving.gave_up=1;
            wl3_log("two_way_los_net: 2P proof 0x7EA8 unanswered after %u attempts: the host has no handler for it (a build "
                "of the mod without two-way line of sight); two-way line of sight stays off this session",proving.attempts);
        }
        return;
    }
    wl3_los_encode_proof(p);
    if(send2(up,(uint16_t)WL3_LOS_PROOF_TYPE,p,sizeof(p))<=0)return;
    ++proving.attempts;proving.next_ms=now+wl3_los_proof_wait_ms(proving.attempts);
    wl3_log("two_way_los_net: 2P proof 0x7EA8 sent isolated to the host (attempt %u of %u)",proving.attempts,WL3_LOS_PROOF_ATTEMPTS);
}

/* ---- dispatch ------------------------------------------------------------------------------------------------ */
void wl3_los_net_tick(uint64_t now_ms) {
    if(wl3_max_players()>=3 || !init_ok || wl3_up_collided(&endpoint))return;
    forget_departed();
    if(wl3_up_is_host()) {
        client_registered=0;
        (void)note_registration(wl3_up_register(&endpoint),"NetworkServer");
        return;
    }
    register_client();
    prove_to_host(now_ms);
}
wl3_los_net_state wl3_los_net_status(void) {
    if(wl3_max_players()>=3)return wl3_feature_active(&two_way_los_3p)?WL3_LOS_NET_READY:WL3_LOS_NET_3P_INACTIVE;
    if(!init_ok || wl3_up_collided(&endpoint))return WL3_LOS_NET_UNAVAILABLE;
    if(!wl3_up_is_host())return client_registered?WL3_LOS_NET_READY:WL3_LOS_NET_HANDLER_NOT_REGISTERED;
    return every_guest_proven()?WL3_LOS_NET_READY:WL3_LOS_NET_GUEST_UNPROVEN;
}
int wl3_los_net_owed(void) {
    int k;
    if(wl3_max_players()>=3 || !init_ok || wl3_up_collided(&endpoint) || !wl3_up_is_host())return 0;
    for(k=0;k<WL3_UP_PEERS;++k)if(owed_ids[k])return 1;
    return 0;
}
static int send_fight(void *conn,void *context) {
    const wl3_up_bytes *f=context;int r;
    if(wl3_up_peer_index(&proven,conn)<0)return 0;
    r=send2(conn,(uint16_t)WL3_LOS_FIGHT_TYPE,f->p,f->n);
    note_send(wl3_up_connection_id(conn),r);owe(wl3_up_connection_id(conn),r<=0);
    return r>0;
}
void wl3_los_net_broadcast(const unsigned char *p,size_t n) {
    wl3_up_bytes f;
    if(wl3_max_players()>=3) {if(wl3_feature_active(&two_way_los_3p))(void)wl3_netmsg_broadcast_to_clients((uint16_t)WL3_LOS_FIGHT_TYPE,p,n,NULL);return;}
    if(!init_ok || wl3_up_collided(&endpoint) || !wl3_up_is_host() || !wl3_mo_peer_capable())return;
    f.p=p;f.n=n;
    (void)wl3_up_each_guest(send_fight,&f);
}
int wl3_los_net_init(wl3_los_receive_fn receive) {
    receive_handler=receive;
    init_ok=wl3_up_init(&endpoint);
    return init_ok;
}

/* ---- two_way_los_3p -------------------------------------------------------------------------------------------- */
static void receive3(void *conn,const unsigned char *p,size_t n) {
    if(wl3_feature_active(&two_way_los_3p) && wl3_netmsg_sender_faction(conn)==0 && receive_handler)receive_handler(p,n);
}
static int post3(void) {return wl3_netmsg_register((uint16_t)WL3_LOS_FIGHT_TYPE,receive3,WL3_NETMSG_HOST_TO_CLIENT);}
static const char *const deps3[]={"two_way_los","netmsg_core"};
static wl3_feature two_way_los_3p={"two_way_los_3p",WL3_REQUIRES_3P,NULL,0,NULL,0,NULL,0,post3,deps3,WL3_COUNT(deps3),0,0};
WL3_REGISTER(two_way_los_3p);

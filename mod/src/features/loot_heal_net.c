/* t61-loot-doc: transport for loot_share / heal_party messages (see loot_heal_net.h).
 *
 * loot_heal_3p (WL3_REQUIRES_3P): netmsg.h types 0x7EA5 (host -> client, sender authenticated as the host) and
 * 0x7EA6 (client -> host, sender faction from netmsg's authenticated connection map).
 *
 * loot_heal_2p (flags 0, acts only when MaxPlayers=2): the same two types through UNET's public message handlers
 * (unet_public.h):
 *  - capability: t51/t59's existing HELLO/ACK, read through t59's read-only wl3_mo_peer_capable() (host: every
 *    connected guest completed the mod-options HELLO/ACK; guest: the host acknowledged). No new
 *    handshake. A peer without it never receives anything. The frames are plain (not isolated): a drop has no
 *    retry, and an isolated send can be refused while the channel has packets queued.
 *  - handlers: 0x7EA6 on the host's NetworkServer, 0x7EA5 on a guest's NetworkClient, re-checked every LOOT_REGISTER_CHECK_MS from
 *    NetworkIdentity.UNetStaticUpdate (RVA 0x20D9420, UNET's per-frame entry; hook 11 stolen bytes: sub rsp,28h +
 *    cmp byte [rip+X],0). An id already owned by another delegate = collision -> the 2P transport stays off
 *    (callers keep their host-local / vanilla paths), but a later table no other delegate holds still gets the
 *    handler, which drops what arrives: the peer may keep sending plain frames on mod options' capability alone,
 *    and without a handler UNET would drop the rest of each such packet.
 *  - receive: the host accepts 0x7EA6 only from a member guest connection while every guest is ready (sender
 *    faction 1, the only two-player guest faction); a guest accepts 0x7EA5 only from its own upstream connection.
 * Failure: missing metadata leaves the transport off and logs; nothing is hooked in game logic here. */
#include "../core/framework.h"
#include "../game/netmsg.h"
#include "../game/players.h"
#include "ui_api.h"
#include "loot_heal_net.h"
#include "loot_logic.h"
#include "mod_options_api.h"
#include "unet_public.h"
#include <stdbool.h>
#include <string.h>

#define LOOT_REGISTER_CHECK_MS 500u
static wl3_feature loot_heal_3p,loot_heal_2p;
static wl3_lh_drop_fn drop_handler;
static wl3_lh_revive_fn revive_handler;
void wl3_lh_bind_drop(wl3_lh_drop_fn fn) {drop_handler=fn;}
void wl3_lh_bind_revive(wl3_lh_revive_fn fn) {revive_handler=fn;}

/* ---- two-player public UNET transport ---------------------------------------------------------------- */
static void on_frame(void *conn,uint16_t type,wl3_up_from from,const unsigned char *p,size_t n);
static wl3_up_endpoint endpoint={.method_name="WL3_LootHealReceive",.host_types={(uint16_t)WL3_HEAL_REVIVE_TYPE},.host_count=1,
                                 .guest_types={(uint16_t)WL3_LOOT_DROP_TYPE},.guest_count=1,.max_payload=512,.receive=on_frame,
                                 .consumes_after_collision=1};
static int init_ok,server_registered,client_registered;
static DWORD next_check;
static unsigned logs;
typedef void (*static_fn)(const MethodInfo *);
static static_fn tick_original;

static void note(const char *what,int a,int b) {if(logs<200){++logs;wl3_log("loot_heal_net %s (%d, %d)",what,a,b);}}
static int ready2_host(void) {return init_ok && !wl3_up_collided(&endpoint) && server_registered && wl3_up_is_host() && wl3_mo_peer_capable();}
static int ready2_client(void) {return init_ok && !wl3_up_collided(&endpoint) && client_registered && !wl3_up_is_host() && wl3_mo_peer_capable() && wl3_up_upstream();}
static int send2(void *conn,uint16_t type,const unsigned char *p,size_t n) {
    if(!conn || !n || n>512)return 0;
    return wl3_up_send(conn,type,p,n,0,NULL);
}
static void on_frame(void *conn,uint16_t type,wl3_up_from from,const unsigned char *p,size_t n) {
    if(!wl3_feature_active(&loot_heal_2p) || !p)return;
    if(type==WL3_HEAL_REVIVE_TYPE && wl3_up_is_host()) {
        if(from!=WL3_UP_FROM_GUEST || !ready2_host()){note("2P revive request ignored: guest not ready",wl3_up_connection_id(conn),(int)n);return;}
        if(revive_handler)revive_handler(1,p,n);
    } else if(type==WL3_LOOT_DROP_TYPE && !wl3_up_is_host()) {
        if(from!=WL3_UP_FROM_HOST || !ready2_client()){note("2P drop ignored: not from a ready host",0,(int)n);return;}
        if(drop_handler)drop_handler(p,n);
    }
}
static void register2(void) {
    wl3_up_reg_result r=wl3_up_register(&endpoint);
    int ok=r.verdict==WL3_UP_REG_OK || r.verdict==WL3_UP_REG_ADDED;
    if(r.on_server) {
        if(r.verdict==WL3_UP_REG_COLLISION)wl3_log("loot_heal_net: 2P id 0x7EA6 already owned by another handler; 2P transport off (host-local paths only)");
        if(ok && !server_registered)wl3_log("loot_heal_net: 2P handler 0x7EA6 registered on NetworkServer");
        server_registered=ok;client_registered=0;return;
    }
    server_registered=0;
    if(r.new_client)client_registered=0;
    if(r.verdict==WL3_UP_REG_COLLISION)wl3_log("loot_heal_net: 2P id 0x7EA5 already owned by another handler; 2P transport off");
    if(ok && !client_registered)wl3_log("loot_heal_net: 2P handler 0x7EA5 registered on NetworkClient");
    client_registered=ok;
}
static void tick_detour(const MethodInfo *m) {
    DWORD now;
    tick_original(m);
    if(!init_ok || wl3_max_players()>=3 || !wl3_feature_active(&loot_heal_2p))return;
    now=GetTickCount();
    if(next_check && (int)(now-next_check)<0)return;
    next_check=now+LOOT_REGISTER_CHECK_MS;register2();
}

/* ---- dispatch ------------------------------------------------------------------------------------------ */
int wl3_lh_mode(void) {
    if(wl3_max_players()>=3)return wl3_feature_active(&loot_heal_3p)?3:0;
    return wl3_feature_active(&loot_heal_2p) && init_ok && !wl3_up_collided(&endpoint)?2:0;
}
int wl3_lh_peer_ready(int f) {
    switch(wl3_lh_mode()) {
    case 3:return wl3_is_guest_faction(f);
    case 2:return f==1 && ready2_host();
    default:return 0;
    }
}
int wl3_lh_all_ready(void) {
    switch(wl3_lh_mode()) {
    case 3:return 1;
    case 2:return ready2_host();
    default:return 0;
    }
}
int wl3_lh_host_ready(void) {
    switch(wl3_lh_mode()) {
    case 3:return wl3_local_faction()!=0;
    case 2:return ready2_client();
    default:return 0;
    }
}
static int send_drop(void *conn,void *context) {const wl3_up_bytes *f=context;return send2(conn,(uint16_t)WL3_LOOT_DROP_TYPE,f->p,f->n)==1;}
int wl3_lh_send_drop(int target,const unsigned char *p,size_t n) {
    switch(wl3_lh_mode()) {
    case 3:return wl3_netmsg_broadcast_to_clients(WL3_LOOT_DROP_TYPE,p,n,NULL)>0;
    case 2: {
        wl3_up_bytes f;
        if(target!=1 || !ready2_host())return 0;
        f.p=p;f.n=n;
        return wl3_up_each_guest(send_drop,&f)>0;
    }
    default:return 0;
    }
}
int wl3_lh_send_revive(const unsigned char *p,size_t n) {
    switch(wl3_lh_mode()) {
    case 3:return wl3_netmsg_send_to_server(WL3_HEAL_REVIVE_TYPE,p,n);
    case 2:return ready2_client() && send2(wl3_up_upstream(),(uint16_t)WL3_HEAL_REVIVE_TYPE,p,n)==1;
    default:return 0;
    }
}

/* ---- loot_heal_3p ------------------------------------------------------------------------------------------ */
static void drop3(void *conn,const unsigned char *p,size_t n) {
    if(wl3_feature_active(&loot_heal_3p) && wl3_netmsg_sender_faction(conn)==0 && wl3_local_faction()!=0 && drop_handler)drop_handler(p,n);
}
static void revive3(void *conn,const unsigned char *p,size_t n) {
    if(wl3_feature_active(&loot_heal_3p) && wl3_local_faction()==0 && revive_handler)revive_handler(wl3_netmsg_sender_faction(conn),p,n);
}
static int post3(void) {
    return wl3_netmsg_register(WL3_LOOT_DROP_TYPE,drop3,WL3_NETMSG_HOST_TO_CLIENT) &&
           wl3_netmsg_register(WL3_HEAL_REVIVE_TYPE,revive3,WL3_NETMSG_CLIENT_TO_HOST);
}
static const char *const deps3[]={"netmsg_core"};
static wl3_feature loot_heal_3p={"loot_heal_3p",WL3_REQUIRES_3P,NULL,0,NULL,0,NULL,0,post3,deps3,WL3_COUNT(deps3),0,0};
WL3_REGISTER(loot_heal_3p);

/* ---- loot_heal_2p ------------------------------------------------------------------------------------------ */
static int post2(void) {
    if(!wl3_ui_method_rva(wl3_class("UnityEngine.Networking","NetworkIdentity"),"UNetStaticUpdate",0x20D9420) ||
       !wl3_up_init(&endpoint)) {
        wl3_log("loot_heal_2p: UNET metadata missing; two-player loot/doctor messages off (host-local paths still apply)");return 1;
    }
    init_ok=1;
    if(wl3_max_players()<3)wl3_log("loot_heal_2p ready: 0x7EA5/0x7EA6 over public UNET handlers, only with peers that passed the mod-options capability (wl3_mo_peer_capable)");
    return 1;
}
static const unsigned char tick_bytes[]={0x48,0x83,0xec,0x28,0x80,0x3d,0xfd,0x78,0xb1,0x01,0x00,0x75,0x12,0x8b,0x0d,0x2d,0x15,0x41,0x01};
static const wl3_fixup tick_fixups[]={{6,11,WL3_RIP32}};
static const wl3_hook hooks2[]={{{"NetworkIdentity$$UNetStaticUpdate (loot_heal_2p handlers)",0x20D9420,tick_bytes,NULL,sizeof(tick_bytes),tick_fixups,WL3_COUNT(tick_fixups)},11,(void *)tick_detour,&tick_original}};
static const wl3_offset_check offsets2[]={
    {"UnityEngine.Networking","NetworkMessage","msgType",0x10},{"UnityEngine.Networking","NetworkMessage","conn",0x18},
    {"UnityEngine.Networking","NetworkMessage","reader",0x20},{"UnityEngine.Networking","NetworkReader","m_buf",0x10},
    {"UnityEngine.Networking","NetBuffer","m_Buffer",0x10},{"UnityEngine.Networking","NetBuffer","m_Pos",0x18},
    {"UnityEngine.Networking","NetworkConnection","connectionId",0x60}
};
static const char *const deps2[]={"ui_api","mod_options"};
static wl3_feature loot_heal_2p={"loot_heal_2p",0,NULL,0,hooks2,WL3_COUNT(hooks2),offsets2,WL3_COUNT(offsets2),post2,deps2,WL3_COUNT(deps2),0,0};
WL3_REGISTER(loot_heal_2p);

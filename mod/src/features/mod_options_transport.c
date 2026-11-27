/* t51: settings / authenticated respec request routing. 3P uses netmsg.h exclusively.
 * 2P uses UNET's public message handlers through unet_public.h, with ping's capability rule: at most two HELLO
 * packets, each the last frame of its packet; never reply or send state to a vanilla peer. A HELLO and its ACK prove
 * both peers' handlers for all three ids, which each registers together. All retained managed connections are GC
 * rooted. */
#include "own_internal.h"
#include "ui_api.h"
#include "mod_options_api.h"
#include "unet_public.h"
#include "../game/netmsg.h"
#include <string.h>
#define MO_REGISTER_CHECK_MS 500u
#define MO_HELLO_DELAY_MS 500u
#define MO_HELLO_RETRY_MS 1500u
static wl3_feature mod_options_3p;
static void on_frame(void *conn,uint16_t type,wl3_up_from from,const unsigned char *p,size_t n);
static wl3_up_endpoint endpoint={.method_name="WL3_ModOptionsReceive",.host_types={WL3_MO_REQUEST,WL3_MO_STATE,WL3_MO_HELLO},.host_count=3,
                                 .guest_types={WL3_MO_REQUEST,WL3_MO_STATE,WL3_MO_HELLO},.guest_count=3,.max_payload=64,
                                 .receive=on_frame};
static wl3_up_peers peers;
static uint32_t up_root;
static int logged_mismatch_ids[4];
static DWORD next_register,next_hello;
static int attempts,acknowledged,simulated_vanilla,up_id=-1,init_ok,registered;
static int capable(void *conn) {return wl3_up_guest_member(conn) && wl3_up_peer_index(&peers,conn)>=0;}
static void mark(void *conn) {if(!capable(conn))(void)wl3_up_peer_add(&peers,conn);}
static int has_id(void *conn,void *context) {return wl3_up_connection_id(conn)==*(const int *)context;}
static int connected_id(int id) {return wl3_up_each_guest(has_id,&id)>0;}
static int first_mismatch(int id) {
    size_t i,slot=WL3_COUNT(logged_mismatch_ids);
    for(i=0;i<WL3_COUNT(logged_mismatch_ids);++i) {
        if(logged_mismatch_ids[i]==id)return 0;
        if(!logged_mismatch_ids[i] && slot==WL3_COUNT(logged_mismatch_ids))slot=i;
    }
    if(slot==WL3_COUNT(logged_mismatch_ids))return 0;
    logged_mismatch_ids[slot]=id;return 1;
}
static void prune(void) {
    size_t i;
    if(wl3_up_is_host())(void)wl3_up_peers_prune(&peers,NULL,0);
    else wl3_up_peers_clear(&peers);
    for(i=0;i<WL3_COUNT(logged_mismatch_ids);++i)if(logged_mismatch_ids[i] && !connected_id(logged_mismatch_ids[i]))logged_mismatch_ids[i]=0;
}
static int send2(void *conn,uint16_t type,const unsigned char *p,size_t n,int isolate) {
    if(!conn || n>64)return 0;
    return wl3_up_send(conn,type,p,n,isolate,NULL);
}
static void request3(void *conn,const unsigned char *p,size_t n) {
    if(wl3_feature_active(&mod_options_3p))wl3_mo_receive_request(wl3_netmsg_sender_faction(conn),p,n);
}
static void state3(void *conn,const unsigned char *p,size_t n) {
    if(wl3_feature_active(&mod_options_3p) && wl3_netmsg_sender_faction(conn)==0)wl3_mo_receive_state(p,n);
}
static void on_frame(void *conn,uint16_t type,wl3_up_from from,const unsigned char *payload,size_t n) {
    unsigned char p[8];int host=from==WL3_UP_FROM_GUEST;unsigned bits;
    if(simulated_vanilla || from==WL3_UP_FROM_UNKNOWN || !payload)return;
    if(type==WL3_MO_HELLO && wl3_mo_decode(payload,n,&bits) && bits==(host?1u:2u)) {
        if(host) {
            if(!capable(conn))wl3_log("mod_options: 2P guest connection %d proved capability",wl3_up_connection_id(conn));
            mark(conn);wl3_mo_encode(p,2);(void)send2(conn,WL3_MO_HELLO,p,8,0);
        }
        else {if(!acknowledged)wl3_log("mod_options: 2P host acknowledged capability");acknowledged=1;}
    } else if(host && type==WL3_MO_HELLO && n==8 && payload[0]=='M' && payload[1]=='O' && payload[2]!=WL3_MO_VERSION) {
        if(first_mismatch(wl3_up_connection_id(conn)))
            wl3_log("mod_options: 2P guest connection %d sent a version %u HELLO (this build: %d); it stays incapable",wl3_up_connection_id(conn),(unsigned)payload[2],WL3_MO_VERSION);
    } else if(type==WL3_MO_STATE && !host && acknowledged)wl3_mo_receive_state(payload,n);
    else if(type==WL3_MO_REQUEST && host && capable(conn))wl3_mo_receive_request(1,payload,n);
}
static void register2(void) {
    wl3_up_reg verdict=wl3_up_register(&endpoint).verdict;
    if(verdict==WL3_UP_REG_COLLISION)wl3_log("mod_options: 2P handler collision; session options disabled");
    if(verdict!=WL3_UP_REG_NONE)registered=verdict==WL3_UP_REG_OK || verdict==WL3_UP_REG_ADDED;
}
void wl3_mo_transport_tick(void) {
    DWORD now=GetTickCount();void *up;unsigned char p[8];
    if(!init_ok)return; /* t55 F10: 2P transport metadata missing; 3P still uses netmsg.h */
    if(wl3_max_players()<3 && simulated_vanilla)return;
    if(wl3_max_players()<3 && (!next_register || (int)(now-next_register)>=0)) {next_register=now+MO_REGISTER_CHECK_MS;if(!wl3_up_collided(&endpoint))register2();prune();}
    up=wl3_up_upstream();
    if((up_root?wl3_gc_target(up_root):NULL)!=up || (up && wl3_up_connection_id(up)!=up_id)) {
        if(up_root)wl3_gc_free(up_root);up_root=up?wl3_gc_handle(up,0):0;
        up_id=up?wl3_up_connection_id(up):-1;
        attempts=acknowledged=0;next_hello=now+MO_HELLO_DELAY_MS;wl3_mo_transport_forget();
    }
    if(wl3_max_players()>=3)return;
    if(up && registered && !acknowledged && attempts<2 && (int)(now-next_hello)>=0) {
        wl3_mo_encode(p,1);
        {int sent=send2(up,WL3_MO_HELLO,p,8,1);if(sent>=0) {++attempts;next_hello=now+MO_HELLO_RETRY_MS;
            wl3_log("mod_options: isolated 2P HELLO %d/2 connection %d sent=%d",attempts,wl3_up_connection_id(up),sent);}}
    }
}
static int incapable(void *conn,void *context) {(void)context;return !capable(conn);}
int wl3_mo_transport_ready(void) {
    if(wl3_max_players()>=3)return wl3_feature_active(&mod_options_3p);
    if(!init_ok || wl3_up_collided(&endpoint) || simulated_vanilla)return 0;
    if(!wl3_up_is_host())return acknowledged && wl3_up_upstream()!=NULL;
    return wl3_up_each_guest(incapable,NULL)==0;
}
int wl3_mo_test_vanilla(int on) {
    if(wl3_max_players()>=3 || !init_ok)return 0;
    wl3_up_unregister(&endpoint);
    wl3_up_peers_clear(&peers);
    attempts=acknowledged=registered=0;simulated_vanilla=on!=0;next_register=0;wl3_mo_transport_forget();return 1;
}
int wl3_mo_transport_request(const unsigned char *p,size_t n) {
    if(!wl3_mo_transport_ready())return 0;
    if(wl3_max_players()<3 && !init_ok)return 0;
    return wl3_max_players()>=3?wl3_netmsg_send_to_server(WL3_MO_REQUEST,p,n):send2(wl3_up_upstream(),WL3_MO_REQUEST,p,n,0);
}
static int send_state(void *conn,void *context) {
    const wl3_up_bytes *f=context;
    if(capable(conn))(void)send2(conn,WL3_MO_STATE,f->p,f->n,0);
    return 0;
}
void wl3_mo_transport_broadcast(const unsigned char *p,size_t n) {
    wl3_up_bytes f;
    if(wl3_max_players()>=3) {(void)wl3_netmsg_broadcast_to_clients(WL3_MO_STATE,p,n,NULL);return;}
    if(!init_ok)return;
    f.p=p;f.n=n;(void)wl3_up_each_guest(send_state,&f);
}
int wl3_mo_transport_init(void) {
    init_ok=wl3_up_init(&endpoint);
    return init_ok;
}
static int post3(void) {
    return wl3_netmsg_register(WL3_MO_REQUEST,request3,WL3_NETMSG_CLIENT_TO_HOST) &&
           wl3_netmsg_register(WL3_MO_STATE,state3,WL3_NETMSG_HOST_TO_CLIENT);
}
static const char *const deps[]={"mod_options","netmsg_core"};
static wl3_feature mod_options_3p={"mod_options_3p",WL3_REQUIRES_3P,NULL,0,NULL,0,NULL,0,post3,deps,WL3_COUNT(deps),0,0};
WL3_REGISTER(mod_options_3p);

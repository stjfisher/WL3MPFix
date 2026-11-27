#include "netmsg.h"
#include "../core/framework.h"
#include <string.h>

typedef struct {wl3_netmsg_handler handler;unsigned flags;} registration;
static registration table[WL3_NETMSG_LAST-WL3_NETMSG_FIRST+1];
static SRWLOCK table_lock=SRWLOCK_INIT;
static wl3_netmsg_backend backend;
static int sealed,bound;
static DWORD network_thread;
int wl3_netmsg_is_reserved(uint16_t type) {return type>=WL3_NETMSG_FIRST && type<=WL3_NETMSG_LAST;}
int wl3_netmsg_register(uint16_t type,wl3_netmsg_handler fn,unsigned flags) {
    registration *slot;int ok=0;
    if(!wl3_netmsg_is_reserved(type) || !fn || !flags || (flags&~WL3_NETMSG_BOTH)) {
        wl3_log("netmsg registration refused: type=0x%04X flags=%u",type,flags);return 0;
    }
    AcquireSRWLockExclusive(&table_lock);slot=&table[type-WL3_NETMSG_FIRST];
    if(slot->handler==fn && slot->flags==flags)ok=1;
    else if(!sealed && !slot->handler){slot->handler=fn;slot->flags=flags;ok=1;}
    ReleaseSRWLockExclusive(&table_lock);
    if(!ok)wl3_log("netmsg registration refused: collision/late registration type=0x%04X",type);
    return ok;
}
int wl3_netmsg_bind(const wl3_netmsg_backend *b) {
    if(bound || !b || !b->enabled || !b->direction || !b->send_frame || !b->server_connection || !b->broadcast_frame || !b->sender_faction)return 0;
    backend=*b;network_thread=GetCurrentThreadId();bound=1;return 1;
}
static int ready(void) {
    return bound && GetCurrentThreadId()==network_thread && backend.enabled();
}
static registration lookup(uint16_t type) {
    registration result={0};
    AcquireSRWLockExclusive(&table_lock);sealed=1;
    if(wl3_netmsg_is_reserved(type))result=table[type-WL3_NETMSG_FIRST];
    ReleaseSRWLockExclusive(&table_lock);return result;
}
int wl3_netmsg_scan_frames(const unsigned char *p,size_t n) {
    size_t at=0;int special=0;
    if(!p && n)return -1;
    while(at<n) {
        size_t len;uint16_t type;
        if(n-at<4)return -1;
        len=p[at]|((size_t)p[at+1]<<8);type=(uint16_t)(p[at+2]|((unsigned)p[at+3]<<8));
        if(len>n-at-4)return -1;
        if(wl3_netmsg_is_reserved(type))special=1;
        at+=len+4;
    }
    return special;
}
int wl3_netmsg_dispatch_frames(void *conn,const unsigned char *p,size_t n,int channel,
                               wl3_netmsg_forward forward,void *context) {
    size_t at;unsigned packet_direction;int scan=wl3_netmsg_scan_frames(p,n);
    if(scan<0){wl3_log("netmsg dropped malformed framing");return -1;}
    if(!scan)return 0;
    if(!ready()){wl3_log("netmsg dropped control packet: inactive/wrong thread");return 1;}
    /* conn is the original packet's peer (rooted by netmsg_core). Never rebase
     * its role after a callback: vanilla handlers can tear down sessions too. */
    packet_direction=backend.direction(conn);
    if(!packet_direction){wl3_log("netmsg dropped packet: retired/unbound peer");return 1;}
    for(at=0;at<n;) {
        size_t len=p[at]|((size_t)p[at+1]<<8);
        uint16_t type=(uint16_t)(p[at+2]|((unsigned)p[at+3]<<8));
        if(wl3_netmsg_is_reserved(type)) {
            registration r=lookup(type);unsigned direction=packet_direction;
            if(!r.handler)wl3_log("netmsg dropped unknown reserved type=0x%04X",type);
            else if(channel!=0 || len>WL3_NETMSG_MAX_PAYLOAD || !direction || !(direction&r.flags))
                wl3_log("netmsg dropped type=0x%04X direction=%u flags=%u channel=%d bytes=%zu",type,direction,r.flags,channel,len);
            else {
                r.handler(conn,p+at+4,len);
            }
        } else if(!forward || !forward(context,p+at,len+4))return -1;
        /* Shared boundary for BOTH custom dispatch and ordinary forwarding.
         * Compare against the initial role/current-peer identity before any
         * remaining ordinary or custom frame can execute. */
        if(!ready() || backend.direction(conn)!=packet_direction)return 1;
        at+=len+4;
    }
    return 1;
}
static int make_frame(uint16_t type,const void *payload,size_t len,unsigned direction,unsigned char *out) {
    registration r;
    if(!ready() || !wl3_netmsg_is_reserved(type) || len>WL3_NETMSG_MAX_PAYLOAD || (!payload && len))return 0;
    r=lookup(type);
    if(!r.handler || !(r.flags&direction)){wl3_log("netmsg send refused: unregistered/direction type=0x%04X",type);return 0;}
    out[0]=(unsigned char)len;out[1]=(unsigned char)(len>>8);
    out[2]=(unsigned char)type;out[3]=(unsigned char)(type>>8);
    if(len)memcpy(out+4,payload,len);return 1;
}
int wl3_netmsg_send(void *conn,uint16_t type,const void *payload,size_t len) {
    unsigned incoming,outgoing;unsigned char frame[WL3_NETMSG_MAX_PAYLOAD+4];int ok;
    if(!ready() || !conn)return 0;
    incoming=backend.direction(conn);
    outgoing=incoming==WL3_NETMSG_HOST_TO_CLIENT?WL3_NETMSG_CLIENT_TO_HOST:
        incoming==WL3_NETMSG_CLIENT_TO_HOST?WL3_NETMSG_HOST_TO_CLIENT:0;
    if(!outgoing || !make_frame(type,payload,len,outgoing,frame))return 0;
    ok=backend.send_frame(conn,frame,len+4);
    if(!ok)wl3_log("netmsg SendBytes failed type=0x%04X connection=%p",type,conn);
    return ok;
}
int wl3_netmsg_send_to_server(uint16_t type,const void *payload,size_t len) {
    if(!ready())return 0;
    return wl3_netmsg_send(backend.server_connection(),type,payload,len);
}
int wl3_netmsg_broadcast_to_clients(uint16_t type,const void *payload,size_t len,void *except) {
    unsigned char frame[WL3_NETMSG_MAX_PAYLOAD+4];
    if(!make_frame(type,payload,len,WL3_NETMSG_HOST_TO_CLIENT,frame))return -1;
    return backend.broadcast_frame(frame,len+4,except);
}
int wl3_netmsg_sender_faction(void *conn) {
    unsigned direction;
    if(!ready() || !conn)return -1;direction=backend.direction(conn);
    if(direction==WL3_NETMSG_HOST_TO_CLIENT)return 0;
    if(direction==WL3_NETMSG_CLIENT_TO_HOST)return backend.sender_faction(conn);
    return -1;
}
#ifdef WL3_NETMSG_TEST
static void reset_netmsg(void) {
    memset(table,0,sizeof(table));memset(&backend,0,sizeof(backend));bound=0;sealed=0;network_thread=0;
}
#endif

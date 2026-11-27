/* Exercise the production registry/framer with a synchronous fake transport. */
#define WL3_NETMSG_TEST
#include "../src/game/netmsg.c"
#include <stdio.h>
#include <stdarg.h>
static int errors,logs,active=1,host,retired,sends;
static unsigned forced_direction;
static char order[64];static size_t used;
static unsigned char sent[WL3_NETMSG_MAX_PAYLOAD+4];static size_t sent_len;
static int server_token,a_token,b_token,foreign_token;
static void *current_server;
#define REQUIRE(x) do{if(!(x)){printf("FAIL %d: %s\n",__LINE__,#x);++errors;}}while(0)
void wl3_log(const char *fmt,...) {(void)fmt;++logs;}
static int on(void){return active;}
static unsigned peer(void *c) {
    if(retired)return 0;
    if(forced_direction && c==&server_token)return forced_direction;
    if(host && (c==&a_token || c==&b_token))return WL3_NETMSG_CLIENT_TO_HOST;
    return !host && c==current_server?WL3_NETMSG_HOST_TO_CLIENT:0;
}
static int send_mock(void *c,const unsigned char *p,size_t n) {
    REQUIRE(peer(c)!=0);REQUIRE(n<=sizeof(sent));memcpy(sent,p,n);sent_len=n;++sends;return 1;
}
static void *up(void){return host?NULL:current_server;}
static int broad(const unsigned char *p,size_t n,void *except) {
    int result=0;if(!host)return -1;
    if(except!=&a_token)result+=send_mock(&a_token,p,n);
    if(except!=&b_token)result+=send_mock(&b_token,p,n);
    return result;
}
static int faction(void *c){return c==&a_token?1:c==&b_token?232:-1;}
static void handler_a(void *c,const unsigned char *p,size_t n) {
    REQUIRE(c==&server_token || c==&a_token || c==&b_token);REQUIRE(n==1 && p[0]=='A');order[used++]='A';
}
static void handler_b(void *c,const unsigned char *p,size_t n) {
    REQUIRE(peer(c)!=0);REQUIRE(n==1 && p[0]=='B');order[used++]='B';
}
static void change_session(unsigned char op) {
    if(op=='R')forced_direction=WL3_NETMSG_CLIENT_TO_HOST;
    else if(op=='N')current_server=&foreign_token; /* New upstream, same client role. */
    else if(op=='F')active=0;
    else retired=1;
}
static void handler_stop(void *c,const unsigned char *p,size_t n) {
    (void)c;order[used++]='S';change_session(n?p[0]:0);
}
static int forward(void *ctx,const unsigned char *p,size_t n) {
    REQUIRE(ctx==&foreign_token);REQUIRE(n>=4);order[used++]=(char)(p[2]==0x31?'I':'V');
    if(n>4 && (p[4]=='S' || p[4]=='R' || p[4]=='N' || p[4]=='F'))change_session(p[4]);
    return n<=4 || p[4]!='X';
}
static size_t frame(unsigned char *out,uint16_t type,unsigned char payload) {
    out[0]=1;out[1]=0;out[2]=(unsigned char)type;out[3]=(unsigned char)(type>>8);out[4]=payload;return 5;
}
static void setup(void) {
    const wl3_netmsg_backend b={on,peer,send_mock,up,broad,faction};
    reset_netmsg();host=0;active=1;retired=0;sends=0;used=0;logs=0;sent_len=0;memset(order,0,sizeof(order));
    forced_direction=0;current_server=&server_token;
    REQUIRE(wl3_netmsg_bind(&b));REQUIRE(!wl3_netmsg_bind(&b));
    REQUIRE(wl3_netmsg_register(0x7e50,handler_a,WL3_NETMSG_HOST_TO_CLIENT));
    REQUIRE(wl3_netmsg_register(0x7e60,handler_b,WL3_NETMSG_BOTH));
    REQUIRE(wl3_netmsg_register(0x7e90,handler_a,WL3_NETMSG_CLIENT_TO_HOST));
    REQUIRE(wl3_netmsg_register(0x7ea0,handler_stop,WL3_NETMSG_BOTH));
}
static DWORD WINAPI wrong_thread(void *p) {(void)p;return (DWORD)wl3_netmsg_send_to_server(0x7e60,"B",1);}
static void retirement_matrix(void) {
    static const unsigned char changes[]={'S','R','N','F'};
    unsigned char p[32];size_t n,i;
    for(i=0;i<sizeof(changes);i++) {
        int before=errors;
        /* R-010 reviewer shape: ordinary teardown, ordinary tail, custom tail. */
        setup();n=frame(p,22,changes[i]);n+=frame(p+n,23,0);n+=frame(p+n,0x7e60,'B');
        REQUIRE(wl3_netmsg_dispatch_frames(&server_token,p,n,0,forward,&foreign_token)==1);
        REQUIRE(!strcmp(order,"V"));
        printf("R-010 ordinary-first %c: order=%s expected=V\n",changes[i],order);
        /* A successful custom prefix must not exempt a later ordinary teardown. */
        setup();n=frame(p,0x7e60,'B');n+=frame(p+n,22,changes[i]);
        n+=frame(p+n,23,0);n+=frame(p+n,0x7e60,'B');
        REQUIRE(wl3_netmsg_dispatch_frames(&server_token,p,n,0,forward,&foreign_token)==1);
        REQUIRE(!strcmp(order,"BV"));
        printf("R-010 custom-first ordinary-teardown %c: order=%s expected=BV\n",changes[i],order);
        /* Preserve the existing custom-handler retirement/role-change guard. */
        setup();n=frame(p,0x7ea0,changes[i]);n+=frame(p+n,22,0);n+=frame(p+n,0x7e60,'B');
        REQUIRE(wl3_netmsg_dispatch_frames(&server_token,p,n,0,forward,&foreign_token)==1);
        REQUIRE(!strcmp(order,"S"));
        printf("%s R-010 callback boundary %c\n",errors==before?"PASS":"FAIL",changes[i]);
    }
    setup();n=frame(p,22,'X');n+=frame(p+n,0x7e60,'B');
    REQUIRE(wl3_netmsg_dispatch_frames(&server_token,p,n,0,forward,&foreign_token)==-1);
    REQUIRE(!strcmp(order,"V"));
}
int main(void) {
    unsigned char p[64],large[WL3_NETMSG_MAX_PAYLOAD+5]={0};size_t n;HANDLE thread;DWORD result;
    setup();
    REQUIRE(wl3_netmsg_register(0x7e50,handler_a,WL3_NETMSG_HOST_TO_CLIENT));
    REQUIRE(!wl3_netmsg_register(0x7e50,handler_b,WL3_NETMSG_HOST_TO_CLIENT));
    REQUIRE(!wl3_netmsg_register(0x7e50,handler_a,WL3_NETMSG_BOTH));
    REQUIRE(!wl3_netmsg_register(0x7e31,handler_a,1));
    REQUIRE(!wl3_netmsg_register(0x7f00,handler_a,1));
    REQUIRE(!wl3_netmsg_register(0x7e33,NULL,1));
    REQUIRE(!wl3_netmsg_register(0x7e33,handler_a,0));
    REQUIRE(!wl3_netmsg_register(0x7e33,handler_a,4));
    n=0;n+=frame(p+n,22,0);n+=frame(p+n,0x7e50,'A');n+=frame(p+n,0x7eff,0);
    n+=frame(p+n,23,0);n+=frame(p+n,0x7e60,'B');n+=frame(p+n,0x7e31,0);
    REQUIRE(wl3_netmsg_dispatch_frames(&server_token,p,n,0,forward,&foreign_token)==1);
    REQUIRE(!strcmp(order,"VAVBI")); /* Unknown reserved dropped between A and V. */
    REQUIRE(logs>0);REQUIRE(!wl3_netmsg_register(0x7e33,handler_a,1));
    REQUIRE(wl3_netmsg_register(0x7e50,handler_a,1)); /* Identical registration remains harmless. */
    used=0;memset(order,0,sizeof(order));n=frame(p,0x7e90,'A');
    REQUIRE(wl3_netmsg_dispatch_frames(&server_token,p,n,0,forward,&foreign_token)==1 && used==0);
    host=1;
    REQUIRE(wl3_netmsg_dispatch_frames(&a_token,p,n,0,forward,&foreign_token)==1 && used==1);
    REQUIRE(wl3_netmsg_sender_faction(&a_token)==1);REQUIRE(wl3_netmsg_sender_faction(&b_token)==232);
    REQUIRE(wl3_netmsg_sender_faction(&foreign_token)==-1);
    n=frame(p,0x7e50,'A');used=0;
    REQUIRE(wl3_netmsg_dispatch_frames(&a_token,p,n,0,forward,&foreign_token)==1 && used==0);
    host=0;REQUIRE(wl3_netmsg_sender_faction(&server_token)==0);
    REQUIRE(wl3_netmsg_dispatch_frames(&foreign_token,p,n,0,forward,&foreign_token)==1 && used==0);
    REQUIRE(wl3_netmsg_dispatch_frames(&server_token,p,n,1,forward,&foreign_token)==1 && used==0);
    n=frame(p,0x7e33,'A');REQUIRE(wl3_netmsg_dispatch_frames(&server_token,p,n,0,forward,&foreign_token)==1 && used==0);
    n=frame(p,0x7f00,'A');REQUIRE(wl3_netmsg_dispatch_frames(&server_token,p,n,0,forward,&foreign_token)==0 && used==0);
    n=frame(p,0x7e31,'A');REQUIRE(wl3_netmsg_dispatch_frames(&server_token,p,n,0,forward,&foreign_token)==0);
    n=frame(p,0x7e50,'A');REQUIRE(wl3_netmsg_dispatch_frames(&server_token,p,n-1,0,forward,&foreign_token)==-1 && used==0);
    p[n]=0;REQUIRE(wl3_netmsg_dispatch_frames(&server_token,p,n+1,0,forward,&foreign_token)==-1 && used==0);
    REQUIRE(wl3_netmsg_scan_frames(NULL,1)==-1);REQUIRE(wl3_netmsg_scan_frames(NULL,0)==0);
    large[0]=1;large[1]=16;large[2]=0x50;large[3]=0x7e;
    REQUIRE(wl3_netmsg_dispatch_frames(&server_token,large,sizeof(large),0,forward,&foreign_token)==1 && used==0);
    REQUIRE(!wl3_netmsg_send_to_server(0x7e50,"A",1));
    REQUIRE(wl3_netmsg_send_to_server(0x7e60,"B",1));REQUIRE(sent_len==5 && sent[2]==0x60 && sent[4]=='B');
    REQUIRE(!wl3_netmsg_send_to_server(0x7e60,NULL,1));
    REQUIRE(!wl3_netmsg_send_to_server(0x7e60,large,sizeof(large)));
    REQUIRE(!wl3_netmsg_send(&foreign_token,0x7e60,"B",1));
    REQUIRE(wl3_netmsg_broadcast_to_clients(0x7e50,"A",1,NULL)==-1);
    host=1;REQUIRE(wl3_netmsg_send(&a_token,0x7e50,"A",1));
    REQUIRE(!wl3_netmsg_send(&a_token,0x7e90,"A",1));REQUIRE(!wl3_netmsg_send_to_server(0x7e60,"B",1));
    REQUIRE(wl3_netmsg_broadcast_to_clients(0x7e50,"A",1,&a_token)==1);
    REQUIRE(wl3_netmsg_broadcast_to_clients(0x7e50,"A",1,NULL)==2);
    REQUIRE(wl3_netmsg_broadcast_to_clients(0x7e90,"A",1,NULL)==-1);
    active=0;REQUIRE(!wl3_netmsg_send(&a_token,0x7e50,"A",1));REQUIRE(wl3_netmsg_sender_faction(&a_token)==-1);
    setup();thread=CreateThread(NULL,0,wrong_thread,NULL,0,NULL);REQUIRE(thread!=NULL);
    if(thread){WaitForSingleObject(thread,INFINITE);GetExitCodeThread(thread,&result);CloseHandle(thread);REQUIRE(result==0 && sends==0);}
    n=frame(p,0x7ea0,0);n+=frame(p+n,22,0);n+=frame(p+n,0x7e50,'A');
    REQUIRE(wl3_netmsg_dispatch_frames(&server_token,p,n,0,forward,&foreign_token)==1);
    REQUIRE(!strcmp(order,"S"));
    retirement_matrix();
    printf("%s netmsg: registration, directions, authentication, two handlers/mixed order, reserved drops, bounds, sends, thread and reentrant retirement (%d failures)\n",errors?"FAIL":"PASS",errors);
    return errors?1:0;
}

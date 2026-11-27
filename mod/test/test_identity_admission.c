/* Actual detours; negative modes can be run independently against pre-fix code. */
#define main transport_main
#include "test_identity_transport.c"
#undef main
static int starts,hosts;
static void *start_mock(void *self,const MethodInfo *m) {(void)m;++starts;return self;}
static void *host_mock(void *self,const MethodInfo *m) {(void)m;++hosts;return self;}
static void connected_mock(void *self,void *conn,const MethodInfo *m) {(void)self;(void)conn;(void)m;++starts;}
int main(int argc,char **argv) {
    unsigned char manager[512]={0},conn[160]={0};
    void (*disconnect_ptr)(void *,const MethodInfo *)=disconnect_mock;
    char hello[160],fingerprint[9],suffix[64];
    int admission=argc<2 || !strcmp(argv[1],"admission");
    int negotiation=argc<2 || !strcmp(argv[1],"negotiation");
    disconnect_method=(const MethodInfo *)&disconnect_ptr;
    if(admission) {
        start_original=start_mock;host_original=host_mock;test_failed_closed=1;
        assert(start_detour(manager,NULL)==NULL && starts==0);
        assert(host_detour(manager,NULL)==NULL && hosts==0);
        wl3_protocol_suffix(suffix);assert(!strcmp(suffix,"+3p-unavailable"));
        assert(wl3_max_players()==3);test_failed_closed=0;
        puts("PASS R001 real admission detours refuse after sticky failure; no mixed 2P state");
    }
    if(negotiation) {
        pending_peer *p;hosting=true;F(int,conn,0x60)=1;
        /* Legacy peers must never become HELLO-ready. */
        control(conn,(const unsigned char *)"WL3I1 H guest-a",strlen("WL3I1 H guest-a"));
        p=peer(conn,false);assert(!p || !p->hello);assert(test_disconnected);
        reset();wl3_protocol_fingerprint_text(fingerprint);
        sprintf_s(hello,sizeof(hello),"WL3I2 H wrong %s guest-a",fingerprint);
        control(conn,(const unsigned char *)hello,strlen(hello));p=peer(conn,false);assert(!p || !p->hello);
        sprintf_s(hello,sizeof(hello),"WL3I2 H %s 00000000 guest-a",WL3_PROTOCOL_EPOCH);
        control(conn,(const unsigned char *)hello,strlen(hello));p=peer(conn,false);assert(!p || !p->hello);
        sprintf_s(hello,sizeof(hello),"WL3I2 H %s %s guest-a",WL3_PROTOCOL_EPOCH,fingerprint);
        control(conn,(const unsigned char *)hello,strlen(hello));p=peer(conn,false);assert(p && p->hello);
        reset();hosting=false;wl3_players_begin(false);root_replace(&upstream_root,conn);
        {void *input=wl3_array_new(NULL,25);receive_original=receive_mock;
         memcpy((char *)input+32,"_lid3|1.6.9.420+3p|payload",25);deliver(conn,input,25,0,NULL);free(input);}
        /* An incompatible assignment must leave queued traffic untouched. */
        sprintf_s(hello,sizeof(hello),"WL3I2 A %s 00000000 232 _lid6 7",WL3_PROTOCOL_EPOCH);
        control(conn,(const unsigned char *)hello,strlen(hello));assert(wl3_local_faction()==-1 && !test_delivered && deferred_count==1);
        reset();
        wl3_players_begin(false);root_replace(&upstream_root,conn);
        sprintf_s(hello,sizeof(hello),"WL3I2 A %s %s 232 _lid6 7",WL3_PROTOCOL_EPOCH,fingerprint);
        control(conn,(const unsigned char *)hello,strlen(hello));assert(wl3_local_faction()==232 && wl3_local_reference_matches("_lid6"));reset();
        puts("PASS R005 legacy, epoch and capability mismatches rejected before binding/replay");
    }
    {const char *a[]={"b:1","a:2"},*b[]={"a:2","b:1"},*c[]={"a:2","b:2"};
     uint32_t full=wl3_protocol_fingerprint();
     assert(wl3_protocol_hash_tokens(a,2)==wl3_protocol_hash_tokens(b,2));
     assert(wl3_protocol_hash_tokens(a,2)!=wl3_protocol_hash_tokens(c,2));
     test_features[0]=NULL;assert(full!=wl3_protocol_fingerprint());test_features[0]=&identity_assign;}
    test_max_players=2;wl3_protocol_suffix(suffix);assert(!*suffix);
    starts=0;connect_original=connected_mock;connect_detour(manager,conn,NULL);assert(starts==1 && !upstream_root && !waiting_since);
    puts("PASS protocol sorted schemas, version bumps, reduced builds and vanilla 2P suffix");return 0;
}

#include "own_internal.h"
#include "ui_api.h"
#include "../game/netmsg.h"
#include <string.h>
static wl3_feature own_trade;
static uint32_t trade_root;
static struct {int id,faction;} target[WL3_OWN_MAX];
static size_t target_count;
static unsigned accepted;
static wl3_own_ballot ballot;
static uint32_t next_trade;
wl3_own_ballot wl3_own_trade_ballot(void) {return ballot;}
static void (*vote_original)(void *,bool,const MethodInfo *);
static void (*finish_original)(void *,const MethodInfo *);
static void *(*addcreate_original)(int,int,const MethodInfo *),*(*removecreate_original)(int,const MethodInfo *);
static void (*add_original)(void *,void *,const MethodInfo *),(*remove_original)(void *,void *,const MethodInfo *);
static void (*modified_original)(void *,void *,const MethodInfo *);
static int (*participants_original)(void *,const MethodInfo *);
static void trade_emit(void *self);
static bool trade_request(unsigned op,int id,int faction,bool value);
static void trade_refresh(void *self);
static bool trade_open(void *self) {return self && ((bool (*)(void *,const MethodInfo *))wl3_rva(0x2b912e0))(self,NULL);}

static bool finalizing;
static int view_faction=-1;
void wl3_own_trade_view(int f) {view_faction=f;}
static const MethodInfo *changed_event,*netid_method,*ownership_event;
static void (*start_original)(void *,const MethodInfo *);
static void (*move_original)(void *,int,int,const MethodInfo *);
static void (*request_original)(void *,void *,const MethodInfo *);
static void (*transfer_original)(void *,void *,const MethodInfo *);
static void (*accept_original)(void *,void *,const MethodInfo *);
static int (*current_original)(void *,void *,const MethodInfo *);
static void *(*local_original)(void *,const MethodInfo *),*(*remote_original)(void *,const MethodInfo *);
static bool (*valid_original)(void *,const MethodInfo *),(*source_original)(void *,void *,const MethodInfo *);
static void (*ensure_original)(void *,void *,void *,const MethodInfo *);
static void (*send_original)(void *,void *,void *,uint64_t,const MethodInfo *);
static void (*cmd_original)(void *,void *,void *,uint64_t,const MethodInfo *);
static void (*binary_original)(void *,void *,const MethodInfo *);
static void (*registered_original)(void *,void *,const MethodInfo *),(*unregistered_original)(void *,void *,const MethodInfo *);
static bool (*canmove_original)(void *,void *,const MethodInfo *);
static bool active(void) {return wl3_feature_active(&own_trade) && wl3_player_present(232);}
static int participants_detour(void *self,const MethodInfo *m) {
    unsigned p;
    if(!wl3_feature_active(&own_trade))return participants_original(self,m);
    p=own_present();if(!p)return participants_original(self,m); /* standalone/no identity roster */
    return (int)((p&1u)+((p>>1)&1u)+((p>>2)&1u));
}
static int pc_id(void *pc) {return pc?OF(int,pc,0x360):-1;}
static uint32_t net_id(void *pc) {return pc?((uint32_t (*)(void *,const MethodInfo *))wl3_method_pointer(netid_method))(pc,netid_method):0;}
static int owner(void *pc) {size_t i;int id=pc_id(pc);for(i=0;i<target_count;++i)if(target[i].id==id)return target[i].faction;return wl3_own_faction(pc);}
static bool set_owner(void *pc,int f) {size_t i;int id=pc_id(pc);for(i=0;i<target_count && target[i].id!=id;++i){}if(i>=WL3_OWN_MAX)return false;if(i==target_count)++target_count;target[i].id=id;target[i].faction=f;return true;}
static void *find_pc(int id) {void *g=own_game(),*pcs;int i;if(!g)return NULL;pcs=OF(void *,g,0x78);for(i=0;i<own_count(pcs);++i) {void *p=own_item(pcs,i);if(pc_id(p)==id)return p;}return NULL;}
static void notify_changed(void *self) {
    bool ok;void *e;int slot=wl3_own_slot(wl3_local_faction());unsigned bit=slot<0?0:1u<<slot,rem=own_present()&~bit;
    OF(bool,self,0x4d)=(accepted&bit)!=0;OF(bool,self,0x4e)=rem && (accepted&rem)==rem;
    e=own_invoke(changed_event,NULL,NULL,&ok);if(ok)own_publish(e,false);
}
static void reset_accept(void *self) {accepted=0;finalizing=false;OF(bool,self,0x4d)=false;OF(bool,self,0x4e)=false;}
static void registration_refresh(void *s) {
    if(!active() || finalizing || !trade_open(s))return;
    if(wl3_local_faction()==0)trade_refresh(s);
    /* Host registration may precede this client's spawn packet; a previously
     * broadcast complete table then failed the count/ID check. Request it now. */
    else (void)trade_request(0,0,0,false);
}
static void registered_detour(void *s,void *e,const MethodInfo *m) {registered_original(s,e,m);registration_refresh(s);}
static void unregistered_detour(void *s,void *e,const MethodInfo *m) {unregistered_original(s,e,m);registration_refresh(s);}
static bool canmove_detour(void *s,void *p,const MethodInfo *m) {return active()?p&&(wl3_local_faction()==0 || wl3_own_faction(p)==wl3_local_faction()):canmove_original(s,p,m);}
static void *new_list(void *example) {void *p=wl3_object_new(own_class(example));if(!p || !own_call(p,".ctor",0,NULL))return NULL;return p;}
static void *side(void *self,int faction,bool invert) {
    void *list=new_list(OF(void *,self,0x18));int k,i;uint32_t root;
    if(!list)return NULL;root=wl3_gc_handle(list,0);if(!root)return NULL;
    for(k=0;k<2;++k) {void *src=OF(void *,self,k?0x20:0x18);for(i=0;i<own_count(src);++i) {void *p=own_item(src,i),*args[]={p};if(p && ((owner(p)==faction)!=invert))own_call(list,"Add",1,args);}}
    wl3_gc_free(root);return list;
}
static bool ranger(void *pc) {return wl3_own_is_ranger(pc);}
static bool valid(void *self) {
    int k,i,n=0,created=0,cnpcs=0;unsigned has_ranger=0;void *seen[WL3_OWN_MAX];
    for(k=0;k<2;++k) {void *list=OF(void *,self,k?0x20:0x18);for(i=0;i<own_count(list);++i) {
        void *pc=own_item(list,i);int j,slot=wl3_own_slot(owner(pc));
        if(!pc || slot<0 || n>=WL3_OWN_MAX || !(own_present()&(1u<<slot)))return false;
        for(j=0;j<n;++j)if(seen[j]==pc)return false;seen[n++]=pc;
        if(ranger(pc)) {++created;has_ranger|=1u<<slot;}else ++cnpcs;
    }}
    return n<=6 && created<=4 && cnpcs<=4 && wl3_own_quorum(own_present(),has_ranger);
}
static void rebuild(void *self) {
    void *g=own_game(),*pcs,*a=OF(void *,self,0x18),*b=OF(void *,self,0x20);int i;
    if(!g)return;pcs=OF(void *,g,0x78);own_call(a,"Clear",0,NULL);own_call(b,"Clear",0,NULL);
    for(i=0;i<own_count(pcs);++i) {void *pc=own_item(pcs,i),*args[]={pc};if(pc && owner(pc)>=0)own_call(owner(pc)==0?a:b,"Add",1,args);}
}
/* The host serializes edits. Legacy global transfer/accept/finalize events
 * have no revision or authenticated origin and cannot mutate a 3P trade. */
static void start_detour(void *self,const MethodInfo *m) {
    if(!active()) {start_original(self,m);return;}
    if(trade_root)wl3_gc_free(trade_root);trade_root=wl3_gc_handle(self,0);target_count=0;reset_accept(self);
    memset(&ballot,0,sizeof(ballot));
    start_original(self,m);rebuild(self);
    if(wl3_local_faction()==0) {
        if(next_trade==UINT32_MAX) {wl3_fail_closed("ownership trade epoch exhausted");return;}
        ballot.epoch=++next_trade;ballot.revision=1;ballot.present=own_present();trade_emit(self);
    } else (void)trade_request(0,0,0,false);
    notify_changed(self);
}
static void move_detour(void *self,int id,int faction,const MethodInfo *m) {
    if(!active())move_original(self,id,faction,m);
    /* Canonical application uses set_owner/rebuild, never this binary helper. */
}
static void request_detour(void *self,void *pc,const MethodInfo *m) {
    int f;
    if(!active()) {request_original(self,pc,m);return;}
    f=wl3_own_next(owner(pc),own_present());if(f>=0)(void)wl3_own_propose(pc_id(pc),f);
}
static void transfer_detour(void *self,void *e,const MethodInfo *m) {if(!active())transfer_original(self,e,m);}
static void accept_detour(void *self,void *e,const MethodInfo *m) {if(!active())accept_original(self,e,m);}
static void vote_detour(void *self,bool value,const MethodInfo *m) {if(!active())vote_original(self,value,m);else (void)trade_request(2,0,0,value);}
static void finish_detour(void *self,const MethodInfo *m) {if(!active())finish_original(self,m);}
/* Add/remove are proposal edits too: don't leave a membership-change route
 * around revision-bound consent. -1 is staged removal, never a saved owner. */
static void *addcreate_detour(int id,int f,const MethodInfo *m) {
    if(active())(void)trade_request(4,id,f,false);return addcreate_original(id,f,m);
}
static void *removecreate_detour(int id,const MethodInfo *m) {
    if(active())(void)trade_request(3,id,0,false);return removecreate_original(id,m);
}
static void add_detour(void *self,void *e,const MethodInfo *m) {if(!active())add_original(self,e,m);}
static void remove_detour(void *self,void *e,const MethodInfo *m) {if(!active())remove_original(self,e,m);}
static void modified_detour(void *self,void *e,const MethodInfo *m) {
    modified_original(self,e,m);if(active() && !finalizing)trade_refresh(self);
}
static void trade_emit(void *self) {
    uint32_t wire[7+2*WL3_OWN_MAX];void *g=own_game(),*pcs;int i,n;
    if(!g || !ballot.epoch)return;pcs=OF(void *,g,0x78);n=own_count(pcs);if(n<1 || n>WL3_OWN_MAX)return;
    wire[0]=WL3_OWN_CONTROL_VERSION;wire[1]=ballot.epoch;wire[2]=ballot.revision;wire[3]=ballot.present;
    wire[4]=ballot.votes;wire[5]=ballot.closed;wire[6]=(uint32_t)n;
    for(i=0;i<n;++i) {void *pc=own_item(pcs,i);wire[7+2*i]=(uint32_t)pc_id(pc);wire[8+2*i]=(uint32_t)owner(pc);}
    accepted=ballot.votes;notify_changed(self);
    (void)wl3_netmsg_broadcast_to_clients(0x7e51,wire,(7+(size_t)n*2)*4,NULL);
}
static void trade_refresh(void *self) {
    if(wl3_local_faction()!=0 || !trade_open(self) || !ballot.epoch || ballot.closed)return;
    if(!wl3_own_ballot_edit(&ballot)) {wl3_fail_closed("ownership proposal revision exhausted");return;}
    ballot.present=own_present();reset_accept(self);rebuild(self);trade_emit(self);
}
static bool trade_host(int sender,const uint32_t w[7]) {
    void *self=wl3_gc_target(trade_root),*pc;bool changed=false;
    if(!trade_open(self) || wl3_own_slot(sender)<0 || !wl3_player_present(sender)) {wl3_log("own_trade denied faction=%d op=%u reason=inactive-or-absent",sender,w[1]);return false;}
    if(w[1]==0) {trade_emit(self);return true;}
    if(ballot.present!=own_present())trade_refresh(self);
    if(!wl3_own_ballot_match(&ballot,w[2],w[3])) {wl3_log("own_trade denied faction=%d op=%u generation=%u revision=%u reason=stale-or-closed",sender,w[1],w[2],w[3]);trade_emit(self);return false;}
    if(w[1]==1 || w[1]==3 || w[1]==4) {
        int destination=w[1]==3?-1:(int)w[5];
        pc=find_pc((int)w[4]);
        if(pc && wl3_own_can_propose(sender,wl3_own_faction(pc),w[1]==3?sender:destination,ballot.present) && owner(pc)!=destination) {
            if(!wl3_own_ballot_edit(&ballot)) {wl3_fail_closed("ownership proposal revision exhausted");return false;}
            changed=set_owner(pc,destination);rebuild(self);
        }
    } else if(w[1]==2 && w[6]<=1)changed=wl3_own_ballot_vote(&ballot,sender,w[2],w[3],w[6]!=0);
    if(changed && wl3_own_quorum(ballot.present,ballot.votes) && valid(self)) {ballot.closed=1;finalizing=true;}
    trade_emit(self);
    if(!changed)wl3_log("own_trade denied faction=%d op=%u generation=%u revision=%u reason=invalid-or-unauthorized-proposal",sender,w[1],w[2],w[3]);
    if(changed && finalizing) {wl3_log("own_trade canonical finalize id=%u revision=%u",ballot.epoch,ballot.revision);finish_original(self,NULL);}
    return changed;
}
static bool trade_request(unsigned op,int id,int faction,bool value) {
    uint32_t w[7]={WL3_OWN_CONTROL_VERSION,op,ballot.epoch,ballot.revision,(uint32_t)id,(uint32_t)faction,value?1u:0u};
    return wl3_local_faction()==0?trade_host(0,w):wl3_netmsg_send_to_server(0x7e50,w,sizeof(w))!=0;
}
static void trade_receive_request(void *connection,const unsigned char *data,size_t len) {
    uint32_t w[7];int sender;
    if(!active() || wl3_local_faction()!=0)return;
    sender=wl3_netmsg_sender_faction(connection);if(len!=sizeof(w) || (sender!=1 && sender!=232)) {wl3_log("own_trade denied faction=%d reason=sender-or-length bytes=%zu",sender,len);return;}
    memcpy(w,data,len);if(w[0]==WL3_OWN_CONTROL_VERSION)(void)trade_host(sender,w);
    else wl3_log("own_trade denied faction=%d reason=schema",sender);
}
static void trade_receive_state(void *connection,const unsigned char *data,size_t len) {
    uint32_t w[7+2*WL3_OWN_MAX];void *self,*pcs,*g;size_t i,j,n;bool finish;
    if(!active())return;
    if(wl3_local_faction()==0 || wl3_netmsg_sender_faction(connection)!=0 || len<28 || len>sizeof(w)) {wl3_log("own_trade denied canonical state reason=sender-or-length bytes=%zu",len);return;}
    memcpy(w,data,len);n=w[6];
    if(w[0]!=WL3_OWN_CONTROL_VERSION || !w[1] || !w[2] || !n || n>WL3_OWN_MAX || len!=(7+n*2)*4 ||
       !w[3] || (w[3]&~7u) || (w[4]&~w[3]) || w[5]>1 || (w[5] && !wl3_own_quorum(w[3],w[4]))) {wl3_log("own_trade denied canonical state reason=invalid-schema-or-quorum");return;}
    self=wl3_gc_target(trade_root);g=own_game();if(!trade_open(self) || !g)return;pcs=OF(void *,g,0x78);
    if((size_t)own_count(pcs)!=n || (ballot.epoch && (w[1]<ballot.epoch || (w[1]==ballot.epoch && w[2]<ballot.revision))))return;
    if(ballot.closed && w[1]==ballot.epoch)return;
    for(i=0;i<n;++i) {if(!find_pc((int)w[7+2*i]) || (w[8+2*i]!=UINT32_MAX && wl3_own_slot((int)w[8+2*i])<0))return;for(j=0;j<i;++j)if(w[7+2*j]==w[7+2*i])return;}
    target_count=0;for(i=0;i<n;++i)(void)set_owner(find_pc((int)w[7+2*i]),(int)w[8+2*i]);
    ballot.epoch=w[1];ballot.revision=w[2];ballot.present=w[3];ballot.votes=w[4];ballot.closed=w[5];
    accepted=ballot.votes;finish=w[5]!=0;finalizing=finish;rebuild(self);notify_changed(self);
    if(finish)finish_original(self,NULL);
}
static int current_detour(void *s,void *p,const MethodInfo *m) {return active()?owner(p):current_original(s,p,m);}
static void *local_detour(void *s,const MethodInfo *m) {return active()?side(s,wl3_local_faction(),false):local_original(s,m);}
static void *remote_detour(void *s,const MethodInfo *m) {return active()?(view_faction>=0?side(s,view_faction,false):side(s,wl3_local_faction(),true)):remote_original(s,m);}
static bool valid_detour(void *s,const MethodInfo *m) {return active()?valid(s):valid_original(s,m);}
static bool source_detour(void *s,void *pc,const MethodInfo *m) {
    int k,i,f=owner(pc);
    if(!active())return source_original(s,pc,m);
    for(k=0;k<2;++k) {void *l=OF(void *,s,k?0x20:0x18);for(i=0;i<own_count(l);++i) {void *p=own_item(l,i);if(p!=pc && owner(p)==f && ranger(p))return true;}}
    return false;
}
/* t58-squad-screen: the table lists only the characters that stay. A staged removal (owner -1) is still in Game.pcs
 * here: DoSwapCharacters (2B8D5A0) has only queued its removal (DoRemoveCharactersFromParty 2B8C9A0 ->
 * CmdRemoveCnpcFromParty / CmdMovePcToRosterAndDischarge -> Rpc...FromParty -> Game.OnClientUnRegisterPc,
 * re/out/t58_remove.c), on the same reliable channel and before this RPC, so every receiver has unregistered it when
 * the table arrives. Encoding the -1 used to fail, the RPC was dropped without a log, and with it the host's own
 * CallbackCache ticket for OnCharacterSwapComplete (2B8E6D0): the only call that closes the host's squad screen and
 * clears the trade lists (field test 8 item 1: P2 and P3 left, the host stayed). */
static size_t table_entries(void *pcs,wl3_own_entry entries[WL3_OWN_MAX],int *removed,bool *overflow) {
    int i,total=own_count(pcs);size_t n=0;*removed=0;*overflow=false;
    for(i=0;i<total;++i) {
        void *pc=own_item(pcs,i);int f=owner(pc);
        if(pc && f<0) {++*removed;continue;}
        if(n==WL3_OWN_MAX) {*overflow=true;break;}
        entries[n].net_id=net_id(pc);entries[n].faction=f;++n;
        /* t43-squad-load: only an owner this trade changes becomes the intended owner. An absent player's PC that
         * the host merely controls (D8) keeps its saved owner, as the vanilla two-seat path does (t08-D12). */
        if(pc && f!=wl3_own_faction(pc))wl3_own_remember(pc_id(pc),f);
    }
    return n;
}
/* Full table over the original reliable UNET RPC: two UInt32 arrays retain
 * their generated serializer, but the second is a tagged explicit owner map. */
static void broadcast(void *self,void *a,void *b,uint64_t callback,const MethodInfo *m,
                      void (*original)(void *,void *,void *,uint64_t,const MethodInfo *)) {
    void *trade=wl3_gc_target(trade_root),*g=own_game(),*lp=NULL,*local_input=NULL;size_t n;int removed;bool overflow,sent=false;
    wl3_own_entry entries[WL3_OWN_MAX];uint32_t ids[WL3_OWN_MAX],owners[WL3_OWN_MAX+2],ra=0,rb=0;Il2CppArray *aa=NULL,*bb=NULL;
    if(!active()) {original(self,a,b,callback,m);return;}
    wl3_static_get(wl3_class("","LocalPlayer"),"instance",&lp);local_input=wl3_ui_get(lp,"input");
    if(wl3_local_faction()!=0 || self!=local_input || !g || !trade || !finalizing || !valid(trade)) {
        wl3_log("own_trade refused non-authoritative ownership broadcast");return;
    }
    n=table_entries(OF(void *,g,0x78),entries,&removed,&overflow);
    if(!overflow && wl3_own_encode(entries,n,ids,owners) && (aa=wl3_array_new(wl3_class("System","UInt32"),n))!=NULL &&
       (ra=wl3_gc_handle((Il2CppObject *)aa,0))!=0 && (bb=wl3_array_new(wl3_class("System","UInt32"),n+2))!=NULL &&
       (rb=wl3_gc_handle((Il2CppObject *)bb,0))!=0) {
        memcpy((char *)aa+0x20,ids,n*4);memcpy((char *)bb+0x20,owners,(n+2)*4);
        wl3_log("own_trade ownership table sent count=%zu removed=%d",n,removed);
        original(self,aa,bb,callback,m);sent=true;
    }
    if(rb)wl3_gc_free(rb);
    if(ra)wl3_gc_free(ra);
    if(!sent) {
        /* Never drop the RPC: it carries the host's completion callback. Receivers refuse the legacy table
         * (logged); own_save's reconcile then pushes any owner remembered above. */
        wl3_log("own_trade could not build the ownership table (count=%zu removed=%d overflow=%d); sending the native completion only",n,removed,overflow?1:0);
        original(self,a,b,callback,m);
    }
}
static void send_detour(void *s,void *a,void *b,uint64_t c,const MethodInfo *m) {broadcast(s,a,b,c,m,send_original);}
static void cmd_detour(void *s,void *a,void *b,uint64_t c,const MethodInfo *m) {broadcast(s,a,b,c,m,cmd_original);}
static void ensure_detour(void *self,void *a,void *b,const MethodInfo *m) {
    wl3_own_entry entries[WL3_OWN_MAX];void *pcs,*found[WL3_OWN_MAX],*local,*remote,*args[2];size_t n,i;int j,lf=wl3_local_faction();uint32_t lr,rr;bool ok;
    if(!wl3_feature_active(&own_trade)) {ensure_original(self,a,b,m);return;}
    if(!b || OF(size_t,b,0x18)<2 || OF(uint32_t,b,0x20)!=WL3_OWN_MAGIC) {
        if(!active()) {
            int old_id[WL3_OWN_MAX],old_f[WL3_OWN_MAX],count,k;void *before=OF(void *,self,0x78);
            count=own_count(before);if(count>WL3_OWN_MAX) {wl3_log("own_trade legacy party exceeds cap");return;}
            for(k=0;k<count;++k) {void *pc=own_item(before,k);old_id[k]=pc_id(pc);old_f[k]=wl3_own_faction(pc);}
            ensure_original(self,a,b,m);
            for(k=0;k<count;++k) {void *pc=find_pc(old_id[k]);int f=wl3_own_faction(pc);if(pc && f!=old_f[k])wl3_own_remember(old_id[k],f);}
        } else wl3_log("own_trade refused legacy binary ownership table");return;
    }
    if(!a)return;n=OF(size_t,a,0x18);
    if(!wl3_own_decode((uint32_t *)((char *)a+0x20),n,(uint32_t *)((char *)b+0x20),OF(size_t,b,0x18),entries)) {wl3_log("own_trade denied ownership table reason=invalid-table");return;}
    pcs=OF(void *,self,0x78);if(!wl3_is_player_faction(lf))return;
    if((size_t)own_count(pcs)!=n) {wl3_log("own_trade ownership table not applied: table=%zu roster=%d",n,own_count(pcs));return;} /* t58 diagnostic */
    for(i=0;i<n;++i) {found[i]=NULL;for(j=0;j<own_count(pcs);++j) {void *p=own_item(pcs,j);if(net_id(p)==entries[i].net_id)found[i]=p;}
        if(!found[i]) {wl3_log("own_trade ownership table not applied: net=%u is not in the roster",entries[i].net_id);return;}}
    /* A replay is also a no-op for ownership notifications and selection. */
    {bool same=true;size_t expected_local=0;
     for(i=0;i<n && same;++i) {
         void *list=OF(void *,self,entries[i].faction==lf?0x68:0x70);int matches=0;
         if(wl3_own_faction(found[i])!=entries[i].faction) {same=false;break;}
         if(entries[i].faction==lf)++expected_local;
         for(j=0;j<own_count(list);++j)if(own_item(list,j)==found[i])++matches;
         if(matches!=1)same=false;
     }
     if(same && (size_t)own_count(OF(void *,self,0x68))==expected_local && (size_t)own_count(OF(void *,self,0x70))==n-expected_local)return;}
    local=new_list(pcs);if(!local)return;lr=wl3_gc_handle(local,0);if(!lr)return;
    remote=new_list(pcs);if(!remote) {wl3_gc_free(lr);return;}rr=wl3_gc_handle(remote,0);if(!rr) {wl3_gc_free(lr);return;}
    ok=true;for(i=0;i<n && ok;++i) {args[0]=found[i];ok=own_call(entries[i].faction==lf?local:remote,"Add",1,args);}
    if(ok) {
        for(i=0;i<n;++i) {int old=wl3_own_faction(found[i]);args[0]=&entries[i].faction;if(!own_call(found[i],"SetFaction",1,args)) {ok=false;break;}
            if(old!=entries[i].faction)wl3_log("ownership assigned net=%u runtime=%d old=%d new=%d",entries[i].net_id,pc_id(found[i]),old,entries[i].faction);}
        if(ok) {
            wl3_store_reference(self,(void **)((char *)self+0x68),local);wl3_store_reference(self,(void **)((char *)self+0x70),remote);
            for(i=0;i<n;++i) {void *event;args[0]=found[i];event=own_invoke(ownership_event,NULL,args,&ok);if(ok)own_publish(event,false);}
            ((void (*)(void *,bool,const MethodInfo *))wl3_rva(0x9f1ae0))(self,false,NULL);
            {void *input=own_singleton("","InputManager"),*selected=wl3_ui_get(input,"currentSelectedPc");
             if(input && (!selected || wl3_own_faction(selected)!=lf)) {
                 bool no=false;void *selargs[]={own_item(local,0),&no,&no,&no,&no};own_call(input,"SetSelectedPc",5,selargs);
             }}
            wl3_log("own_trade applied complete ownership table count=%zu local=%d remote=%d",n,own_count(local),own_count(remote));
        }
    }
    wl3_gc_free(rr);wl3_gc_free(lr);
}
static void binary_detour(void *s,void *p,const MethodInfo *m) {
    if(!active()) {binary_original(s,p,m);if(wl3_feature_active(&own_trade) && p)wl3_own_remember(pc_id(p),wl3_own_faction(p));}
    else wl3_log("own_trade refused untargeted binary ownership flip; use party management");
}
bool wl3_own_sync_owners(const wl3_own_entry *entries,size_t n) {
    uint32_t ids[WL3_OWN_MAX],owners[WL3_OWN_MAX+2],ar,br;void *lp=NULL,*input,*game;Il2CppArray *a,*b;
    if(!wl3_feature_active(&own_trade) || wl3_local_faction()!=0 || !wl3_own_encode(entries,n,ids,owners))return false;
    wl3_static_get(wl3_class("","LocalPlayer"),"instance",&lp);input=wl3_ui_get(lp,"input");game=own_game();if(!input || !game)return false;
    a=wl3_array_new(wl3_class("System","UInt32"),n);if(!a)return false;ar=wl3_gc_handle((Il2CppObject *)a,0);if(!ar)return false;
    b=wl3_array_new(wl3_class("System","UInt32"),n+2);if(!b) {wl3_gc_free(ar);return false;}br=wl3_gc_handle((Il2CppObject *)b,0);
    if(!br) {wl3_gc_free(ar);return false;}
    memcpy((char *)a+0x20,ids,n*4);memcpy((char *)b+0x20,owners,(n+2)*4);
    ensure_detour(game,a,b,NULL);send_original(input,a,b,0,NULL);
    wl3_gc_free(br);wl3_gc_free(ar);return true;
}
/* Owned UI can request one explicit side without aggregate guest presentation. */
void *wl3_own_trade_side(void *trade,int faction) {return active()?side(trade,faction,false):NULL;}
bool wl3_own_trade_accepted(int faction) {int slot=wl3_own_slot(faction);return slot>=0 && (accepted&(1u<<slot))!=0;}
bool wl3_own_propose(int id,int f) {
    void *trade=wl3_gc_target(trade_root),*pc=find_pc(id);
    return active() && trade_open(trade) && pc && wl3_own_can_propose(wl3_local_faction(),wl3_own_faction(pc),f,own_present()) && trade_request(1,id,f,false);
}
bool wl3_own_accept(bool value) {return active() && trade_open(wl3_gc_target(trade_root)) && trade_request(2,0,0,value);}
static int post(void) {
    changed_event=own_method(wl3_class("","EventInfo_PartyMemberTradeChanged"),"Create",0);
    netid_method=wl3_method(wl3_class("UnityEngine.Networking","NetworkBehaviour"),"get_netId",0);
    ownership_event=wl3_method(wl3_class("","EventInfo_PCOwnershipChanged"),"Create",1);
    return changed_event && netid_method && ownership_event &&
        wl3_netmsg_register(0x7e50,trade_receive_request,WL3_NETMSG_CLIENT_TO_HOST) &&
        wl3_netmsg_register(0x7e51,trade_receive_state,WL3_NETMSG_HOST_TO_CLIENT);
}
static const wl3_offset_check offsets[]={
    {"InXile.Trade","PartyMemberTrade","tradeReadyCount",0x48},
    {"","Pc","runtimeUniqueId",0x360},{"","Pc","companionId",0x438},
    {"","Game","localParty",0x68},{"","Game","remoteParty",0x70},
    {"InXile.Trade","PartyMemberTrade","hostPartyAfterTrade",0x18},{"InXile.Trade","PartyMemberTrade","clientPartyAfterTrade",0x20},
    {"InXile.Trade","PartyMemberTrade","doesLocalAcceptTrade",0x4d},{"InXile.Trade","PartyMemberTrade","doesRemoteAcceptTrade",0x4e}
};
static const char *const deps[]={"own_runtime","ui_api","identity_assign","own_save","netmsg_core"};
static const unsigned char start_bytes[]={0x40,0x53,0x48,0x83,0xec,0x20,0x80,0x3d,0xd3,0x52,0x7,0x1,0x0,0x48,0x8b,0xd9,0x75,0x12,0x8b,0xd,0xd4,0x87,0x97,0x0,0xe8,0xb3,0x3e,0x76,0xfd,0xc6,0x5,0xbc,0x52,0x7,0x1,0x1};
static const unsigned char move_bytes[]={0x48,0x89,0x5c,0x24,0x8,0x48,0x89,0x74,0x24,0x10,0x57,0x48,0x83,0xec,0x20,0x80,0x3d,0x72,0x5c,0x7,0x1,0x0,0x41,0x8b,0xf0,0x8b,0xfa,0x48,0x8b,0xd9,0x75,0x12};
static const unsigned char request_bytes[]={0x40,0x53,0x57,0x48,0x83,0xec,0x38,0x80,0x3d,0x49,0x26,0x7,0x1,0x0,0x48,0x8b,0xda,0x48,0x8b,0xf9,0x75,0x12,0x8b,0xd,0xac,0x28,0x88,0x0,0xe8,0x1f,0x12,0x76,0xfd};
static const unsigned char transfer_bytes[]={0x40,0x53,0x56,0x57,0x48,0x83,0xec,0x20,0x80,0x3d,0xd8,0x32,0x7,0x1,0x0,0x48,0x8b,0xf2,0x48,0x8b,0xd9,0x75,0x12,0x8b,0xd,0x27,0x34,0x88,0x0,0xe8,0x9e,0x1e,0x76,0xfd};
static const unsigned char accept_bytes[]={0x48,0x89,0x5c,0x24,0x10,0x57,0x48,0x83,0xec,0x20,0x80,0x3d,0x59,0x2d,0x7,0x1,0x0,0x48,0x8b,0xfa,0x48,0x8b,0xd9,0x75,0x12,0x8b,0xd,0x11,0x2f,0x88,0x0,0xe8,0x1c,0x19,0x76,0xfd};
static const unsigned char current_bytes[]={0x48,0x89,0x5c,0x24,0x8,0x57,0x48,0x83,0xec,0x20,0x80,0x3d,0xa6,0x4b,0x7,0x1,0x0,0x48,0x8b,0xfa,0x48,0x8b,0xd9,0x75,0x12,0x8b,0xd,0xf1,0x80,0x97,0x0,0xe8,0x5c,0x37,0x76,0xfd};
static const unsigned char local_bytes[]={0x40,0x53,0x48,0x83,0xec,0x20,0x48,0x8b,0xd9,0x33,0xc9,0xe8,0xc0,0x64,0xdb,0xfd,0x84,0xc0,0x74,0xa,0x48,0x8b,0x43,0x18,0x48,0x83,0xc4,0x20,0x5b,0xc3};
static const unsigned char remote_bytes[]={0x40,0x53,0x48,0x83,0xec,0x20,0x48,0x8b,0xd9,0x33,0xc9,0xe8,0x90,0x64,0xdb,0xfd,0x84,0xc0,0x74,0xa,0x48,0x8b,0x43,0x20,0x48,0x83,0xc4,0x20,0x5b,0xc3};
static const unsigned char valid_bytes[]={0x40,0x55,0x48,0x83,0xec,0x40,0x80,0x3d,0x11,0x40,0x7,0x1,0x0,0x48,0x8b,0xe9,0x75,0x12,0x8b,0xd,0x1c,0x40,0x88,0x0,0xe8,0xc3,0x2b,0x76,0xfd,0xc6,0x5,0xfa,0x3f,0x7,0x1,0x1};
static const unsigned char source_bytes[]={0x41,0x56,0x41,0x57,0x48,0x83,0xec,0x28,0x80,0x3d,0x27,0x15,0x7,0x1,0x0,0x4c,0x8b,0xfa,0x4c,0x8b,0xf1,0x75,0x12,0x8b,0xd,0x3f,0x19,0x88,0x0,0xe8,0xfe,0x0,0x76,0xfd};
static const unsigned char ensure_bytes[]={0x48,0x89,0x5c,0x24,0x10,0x48,0x89,0x6c,0x24,0x18,0x56,0x48,0x83,0xec,0x40,0x80,0x3d,0xfe,0x96,0x19,0x3,0x0,0x49,0x8b,0xf0,0x48,0x8b,0xea,0x48,0x8b,0xd9,0x75,0x12};
static const unsigned char send_bytes[]={0x48,0x89,0x6c,0x24,0x10,0x48,0x89,0x74,0x24,0x18,0x48,0x89,0x7c,0x24,0x20,0x41,0x56,0x48,0x83,0xec,0x30,0x80,0x3d,0x61,0x41,0xfb,0x2,0x0,0x49,0x8b,0xf1,0x49,0x8b,0xe8};
static const unsigned char cmd_bytes[]={0x48,0xc7,0x44,0x24,0x28,0x0,0x0,0x0,0x0,0xe9,0x92,0xb3,0xff,0xff,0xcc};
static const unsigned char binary_bytes[]={0x48,0x89,0x5c,0x24,0x10,0x56,0x48,0x83,0xec,0x40,0x80,0x3d,0x95,0x90,0x19,0x3,0x0,0x48,0x8b,0xda,0x48,0x8b,0xf1,0x75,0x12,0x8b,0xd,0x5,0xf6,0xaf,0x2,0xe8,0xfc,0x1e,0x90,0xff};
static const unsigned char registered_bytes[]={0x48,0x89,0x5c,0x24,0x8,0x48,0x89,0x74,0x24,0x10,0x57,0x48,0x83,0xec,0x20,0x80,0x3d,0x85,0x37,0x7,0x1,0x0,0x48,0x8b,0xf2,0x48,0x8b,0xf9,0x75,0x12,0x8b,0xd,0x64,0x38,0x88,0x0};
static const unsigned char unregistered_bytes[]={0x48,0x89,0x5c,0x24,0x8,0x48,0x89,0x74,0x24,0x10,0x57,0x48,0x83,0xec,0x20,0x80,0x3d,0x86,0x35,0x7,0x1,0x0,0x48,0x8b,0xf2,0x48,0x8b,0xf9,0x75,0x12,0x8b,0xd,0x90,0x36,0x88,0x0};
static const unsigned char canmove_bytes[]={0x48,0x89,0x5c,0x24,0x8,0x48,0x89,0x74,0x24,0x10,0x57,0x48,0x83,0xec,0x20,0x80,0x3d,0xeb,0x6d,0x7,0x1,0x0,0x48,0x8b,0xf2,0x48,0x8b,0xd9,0x75,0x12,0x8b,0xd,0x1c,0xa1,0x97,0x0};
static const unsigned char vote_bytes[]={0x40,0x53,0x48,0x83,0xec,0x20,0x80,0x3d,0xf9,0x26,0x7,0x1,0x0,0xf,0xb6,0xda,0x75,0x12,0x8b,0xd,0x80,0x5c,0x97,0x0,0xe8,0xb3,0x12,0x76,0xfd,0xc6,0x5,0xe2,0x26,0x7,0x1,0x1};
static const unsigned char finish_bytes[]={0x40,0x53,0x48,0x83,0xec,0x20,0x33,0xd2,0x48,0x8b,0xd9,0xe8,0x30,0xd,0x0,0x0,0x33,0xd2,0x48,0x8b,0xcb,0x48,0x83,0xc4,0x20,0x5b,0xe9,0x41,0xff,0xff,0xff,0xcc};
static const unsigned char addcreate_bytes[]={0x48,0x89,0x5c,0x24,0x8,0x57,0x48,0x83,0xec,0x20,0x80,0x3d,0xee,0x43,0x7c,0x2,0x0,0x8b,0xda,0x8b,0xf9,0x75,0x12,0x8b,0xd,0x3b,0x3a,0xd,0x2,0xe8,0xce,0xe6,0xec,0xfe};
static const unsigned char removecreate_bytes[]={0x40,0x53,0x48,0x83,0xec,0x20,0x80,0x3d,0xc,0x40,0x7c,0x2,0x0,0x8b,0xd9,0x75,0x12,0x8b,0xd,0x1d,0x38,0xd,0x2,0xe8,0xe4,0xe2,0xec,0xfe,0xc6,0x5,0xf6,0x3f,0x7c,0x2,0x1};
static const unsigned char add_bytes[]={0x40,0x55,0x41,0x55,0x41,0x56,0x41,0x57,0x48,0x83,0xec,0x28,0x80,0x3d,0x75,0x34,0x7,0x1,0x0,0x4c,0x8b,0xf2,0x4c,0x8b,0xe9,0x75,0x12,0x8b,0xd,0xab,0x35,0x88,0x0};
static const unsigned char remove_bytes[]={0x48,0x89,0x6c,0x24,0x20,0x57,0x48,0x83,0xec,0x20,0x80,0x3d,0xe8,0x2e,0x7,0x1,0x0,0x48,0x8b,0xea,0x48,0x8b,0xf9,0x75,0x12,0x8b,0xd,0x59,0x30,0x88,0x0,0xe8,0xac,0x1a,0x76,0xfd};
static const unsigned char modified_bytes[]={0x48,0x89,0x5c,0x24,0x10,0x57,0x48,0x83,0xec,0x20,0x80,0x3d,0x5d,0x38,0x7,0x1,0x0,0x48,0x8b,0xda,0x48,0x8b,0xf9,0x75,0x12,0x8b,0xd,0x1,0x39,0x88,0x0,0xe8,0x1c,0x24,0x76,0xfd};
static const unsigned char participants_bytes[]={0x40,0x53,0x48,0x83,0xec,0x20,0x80,0x3d,0x78,0x45,0x7,0x1,0x0,0x75,0x12,0x8b,0xd,0xe3,0x7b,0x97,0x0,0xe8,0x36,0x31,0x76,0xfd,0xc6,0x5,0x64,0x45,0x7,0x1,0x1};
static const wl3_hook hooks[]={
{{"participants",0x2B8DFA0,participants_bytes,NULL,sizeof(participants_bytes),NULL,0},6,(void *)participants_detour,&participants_original},
{{"addcreate",0x1422A00,addcreate_bytes,NULL,sizeof(addcreate_bytes),NULL,0},5,(void *)addcreate_detour,&addcreate_original},
{{"removecreate",0x1422DF0,removecreate_bytes,NULL,sizeof(removecreate_bytes),NULL,0},6,(void *)removecreate_detour,&removecreate_original},
{{"add",0x2B8F090,add_bytes,NULL,sizeof(add_bytes),NULL,0},6,(void *)add_detour,&add_original},
{{"remove",0x2B8F620,remove_bytes,NULL,sizeof(remove_bytes),NULL,0},5,(void *)remove_detour,&remove_original},
{{"modified",0x2B8ECB0,modified_bytes,NULL,sizeof(modified_bytes),NULL,0},5,(void *)modified_detour,&modified_original},
{{"vote",0x2B8FE20,vote_bytes,NULL,sizeof(vote_bytes),NULL,0},6,(void *)vote_detour,&vote_original},
{{"finish",0x2B8C860,finish_bytes,NULL,sizeof(finish_bytes),NULL,0},6,(void *)finish_detour,&finish_original},
{{"registered",0x2B8ED80,registered_bytes,NULL,sizeof(registered_bytes),NULL,0},5,(void *)registered_detour,&registered_original},
{{"unregistered",0x2B8EF80,unregistered_bytes,NULL,sizeof(unregistered_bytes),NULL,0},5,(void *)unregistered_detour,&unregistered_original},
{{"canmove",0x2B8B700,canmove_bytes,NULL,sizeof(canmove_bytes),NULL,0},5,(void *)canmove_detour,&canmove_original},
{{"start",0x2B8D220,start_bytes,NULL,sizeof(start_bytes),NULL,0},6,(void *)start_detour,&start_original},
{{"move",0x2B8C880,move_bytes,NULL,sizeof(move_bytes),NULL,0},5,(void *)move_detour,&move_original},
{{"request",0x2B8FEB0,request_bytes,NULL,sizeof(request_bytes),NULL,0},7,(void *)request_detour,&request_original},
{{"transfer",0x2B8F230,transfer_bytes,NULL,sizeof(transfer_bytes),NULL,0},8,(void *)transfer_detour,&transfer_original},
{{"accept",0x2B8F7B0,accept_bytes,NULL,sizeof(accept_bytes),NULL,0},5,(void *)accept_detour,&accept_original},
{{"current",0x2B8D970,current_bytes,NULL,sizeof(current_bytes),NULL,0},5,(void *)current_detour,&current_original},
{{"local",0x2B91280,local_bytes,NULL,sizeof(local_bytes),NULL,0},6,(void *)local_detour,&local_original},
{{"remote",0x2B912B0,remote_bytes,NULL,sizeof(remote_bytes),NULL,0},6,(void *)remote_detour,&remote_original},
{{"valid",0x2B8E510,valid_bytes,NULL,sizeof(valid_bytes),NULL,0},6,(void *)valid_detour,&valid_original},
{{"source",0x2B90FD0,source_bytes,NULL,sizeof(source_bytes),NULL,0},8,(void *)source_detour,&source_original},
{{"ensure",0x9EEB60,ensure_bytes,NULL,sizeof(ensure_bytes),NULL,0},5,(void *)ensure_detour,&ensure_original},
{{"send",0xC2DCC0,send_bytes,NULL,sizeof(send_bytes),NULL,0},5,(void *)send_detour,&send_original},
{{"cmd",0xC32920,cmd_bytes,NULL,sizeof(cmd_bytes),NULL,0},9,(void *)cmd_detour,&cmd_original},
{{"binary",0x9EF1D0,binary_bytes,NULL,sizeof(binary_bytes),NULL,0},5,(void *)binary_detour,&binary_original}
};

static wl3_feature own_trade={"own_trade",WL3_REQUIRES_3P|WL3_MANDATORY,NULL,0,hooks,WL3_COUNT(hooks),offsets,WL3_COUNT(offsets),post,deps,WL3_COUNT(deps),0,0};
WL3_REGISTER(own_trade);

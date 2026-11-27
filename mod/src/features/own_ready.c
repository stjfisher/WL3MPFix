#include "own_internal.h"
#include "ui_api.h"
#include "../game/netmsg.h"
#include <string.h>
static wl3_feature own_ready;
typedef struct { uint32_t owner,toggle,label;unsigned ready,confirmed;bool launched;wl3_own_ballot ballot; } ready_state;
static ready_state helper,lobby;
wl3_own_ballot wl3_own_ready_ballot(int lobby_context) {return lobby_context?lobby.ballot:helper.ballot;}
static const MethodInfo *confirm_create,*ready_create,*event_instance,*event_local_publish;
static uint32_t next_round;
static void *(*prepcreate_original)(const MethodInfo *);
static void ready_emit(ready_state *s);
static void ready_paint(ready_state *s);
static bool ready_request(ready_state *s,unsigned op,unsigned value);
static void (*windowtoggle_original)(void *,const MethodInfo *);
static bool (*panel_original)(void *,int,const MethodInfo *);
static void (*close_original)(void *,const MethodInfo *);
static bool ready_open(ready_state *s) {
    void *o=wl3_gc_target(s->owner),*v=o?wl3_ui_unbox(wl3_ui_call(o,"get_isActiveAndEnabled",0,NULL)):NULL;
    return v && *(bool *)v;
}

static void (*henable_original)(void *,const MethodInfo *),(*lenable_original)(void *,const MethodInfo *);
static void (*unready_original)(void *,const MethodInfo *);
static void (*hsend_original)(void *,bool,const MethodInfo *),(*lsend_original)(void *,const MethodInfo *);
static void (*hchange_original)(void *,void *,const MethodInfo *),(*lchange_original)(void *,void *,const MethodInfo *);
static void (*hprepare_original)(void *,void *,const MethodInfo *),(*lprepare_original)(void *,void *,const MethodInfo *);
static void (*hconfirm_original)(void *,void *,const MethodInfo *),(*lconfirm_original)(void *,void *,const MethodInfo *);
static bool (*hall_original)(void *,const MethodInfo *),(*lall_original)(void *,const MethodInfo *);
static bool (*hconfirmed_original)(void *,const MethodInfo *),(*lconfirmed_original)(void *,const MethodInfo *);
static bool (*hother_original)(void *,int,const MethodInfo *),(*lother_original)(void *,int,const MethodInfo *);
static bool (*hisready_original)(void *,const MethodInfo *),(*hremote_original)(void *,const MethodInfo *),(*lremote_original)(void *,const MethodInfo *);
static bool enabled(void) {return wl3_feature_active(&own_ready) && (wl3_player_present(232) || (ready_open(&helper) && helper.ballot.epoch));}
static void root(uint32_t *h,void *o) {if(*h)wl3_gc_free(*h);*h=o?wl3_gc_handle(o,0):0;}
static void *field(void *self,const char *name) {return wl3_ui_get(self,name);}
static void toggle(void *t,bool on) {void *args[]={&on};own_call(t,"SetIsOnWithoutNotify",1,args);}
static bool ison(void *t) {void *v=wl3_ui_unbox(wl3_ui_call(t,"get_isOn",0,NULL));return v && *(bool *)v;}
/* CanGoToPanel inlines the binary clientReadyToggle read. A ready guest A
 * must not disable B's navigation (including the Back button after restore). */
static bool panel_detour(void *self,int panel,const MethodInfo *m) {
    void *allowed;size_t i,n;int slot=wl3_own_slot(wl3_local_faction());
    if(!enabled())return panel_original(self,panel,m);
    if(slot<0 || (helper.ballot.votes&(1u<<slot)))return false;
    allowed=field(self,"allowedPanels");n=allowed?OF(size_t,allowed,0x18):0;
    if(n>32)return false;
    for(i=0;i<n;++i)if(OF(int,allowed,0x20+i*4)==panel)return true;
    return false;
}
static void close_detour(void *self,const MethodInfo *m) {
    void *h,*t;bool before;
    if(!enabled() || wl3_local_faction()!=232) {close_original(self,m);return;}
    h=field(self,"readinessHelper");t=field(h,"clientReadyToggle");
    if(!t) {close_original(self,m);return;}
    /* Only this synchronous legacy read is projected. No vote/event is sent. */
    before=ison(t);toggle(t,(helper.ballot.votes&4u)!=0);
    __try {close_original(self,m);} __finally {toggle(t,before);}
}
static unsigned present(void) {unsigned p=own_present();return p?p:1u;}
static int remote_first(void) {int f=wl3_local_faction();return f==0?1:0;}
static int remote_second(void) {int f=wl3_local_faction();return f==232?1:232;}
static void paint(ready_state *s,void *self,bool ishelper) {
    void *a,*b,*c=wl3_gc_target(s->toggle);int f0=ishelper?0:wl3_local_faction(),f1=ishelper?1:remote_first(),f2=ishelper?232:remote_second();
    a=field(self,ishelper?"hostReadyToggle":"readyToggle");b=field(self,ishelper?"clientReadyToggle":"remoteToggle");
    wl3_ui_active(a,wl3_player_present(f0));wl3_ui_active(b,wl3_player_present(f1));
    toggle(a,(s->ready&(1u<<wl3_own_slot(f0)))!=0);toggle(b,(s->ready&(1u<<wl3_own_slot(f1)))!=0);toggle(c,(s->ready&(1u<<wl3_own_slot(f2)))!=0);
    if(ishelper) {wl3_ui_label(field(self,"hostReadyLabel"),0);wl3_ui_label(field(self,"clientReadyLabel"),1);}
    wl3_ui_label(wl3_gc_target(s->label),f2);
    wl3_ui_active(c,wl3_player_present(f2));wl3_ui_active(wl3_gc_target(s->label),wl3_player_present(f2));
}
static void initialize(ready_state *s,void *self,bool ishelper) {
    void *source,*trans,*par,*copy,*label,*array;bool no=false;void *args[]={&no};
    if(wl3_gc_target(s->owner)!=self) {
        root(&s->owner,self);root(&s->toggle,NULL);root(&s->label,NULL);
        source=field(self,ishelper?"clientReadyToggle":"remoteToggle");
        trans=wl3_ui_call(source,"get_transform",0,NULL);par=wl3_ui_call(trans,"get_parent",0,NULL);
        copy=wl3_ui_clone(source,par,"WL3ThirdPlayerReady",-48.0f);root(&s->toggle,copy);
        own_call(copy,"set_interactable",1,args);
        /* The cloned Toggle already owns its copied text child. Cloning the
         * source label separately parents it under the OLD toggle and overlaps. */
        label=NULL;
        {const void *(*type)(Il2CppClass *)=(const void *(*)(Il2CppClass *))wl3_il2cpp_export("il2cpp_class_get_type");
         void *(*typeobj)(const void *)=(void *(*)(const void *))wl3_il2cpp_export("il2cpp_type_get_object");
         if(type && typeobj && wl3_gc_target(s->toggle)) {
             void *t=typeobj(type(wl3_class("TMPro","TMP_Text")));
             label=((void *(*)(void *,void *,bool,const MethodInfo *))wl3_rva(0x23e8080))(wl3_gc_target(s->toggle),t,true,NULL);
         }}
        root(&s->label,label);

    }
    s->ready=7;s->confirmed=0;s->launched=false;
    array=wl3_array_new(wl3_class("System","Boolean"),3);
    if(array)wl3_ui_store(self,"readyToProceedToGame",array);
    memset(&s->ballot,0,sizeof(s->ballot));
    /* Reopening an existing window must also clear its old local dimmer even
     * when the new canonical round starts with zero votes. */
    ready_paint(s);
    if(wl3_local_faction()==0) {
        if(next_round==UINT32_MAX) {wl3_fail_closed("ownership creation epoch exhausted");return;}
        s->ballot.epoch=++next_round;s->ballot.revision=1;s->ballot.present=present();ready_emit(s);
    } else (void)ready_request(s,0,0);
    paint(s,self,ishelper);
    wl3_log("creation stage=open context=%u faction=%d generation=%u revision=%u",ishelper?0u:1u,wl3_local_faction(),s->ballot.epoch,s->ballot.revision);
}
/* Native ready/confirm payload factions are deliberately never consumed in
 * 3P. Only connection-authenticated C2H requests can supply positive votes. */
static void ready_paint(ready_state *s) {
    void *self=wl3_gc_target(s->owner),*a;int i;bool h=s==&helper;unsigned changed=s->ready^s->ballot.votes;
    if(!self)return;s->ready=s->ballot.votes;s->confirmed=s->ballot.confirmed;
    OF(bool,self,h?0x70:0x121)=s->ballot.preparing!=0;
    if(!h)OF(bool,self,0x120)=s->ballot.preparing!=0;
    a=field(self,"readyToProceedToGame");if(a && OF(size_t,a,0x18)>=3)for(i=0;i<3;++i)OF(bool,a,0x20+i)=(s->confirmed&(1u<<i))!=0;
    paint(s,self,h);
    /* The window/attribute-panel subscribers update the completion dialog,
     * editing dimmer and labels. D62F40 dispatches locally (no transport), then
     * recycles. Only canonical masks generate these presentation events. */
    for(i=0;i<3;++i)if(changed&(1u<<i)) {
        int f=i==2?232:i;bool value=(s->ready&(1u<<i))!=0,ok;void *args[]={&f,&value},*e,*manager;
        e=own_invoke(ready_create,NULL,args,&ok);if(!ok || !e)continue;
        if(!wl3_store_reference(e,(void **)((char *)e+0x10),NULL)) {wl3_fail_closed("ownership ready projection provenance failed");return;}
        manager=own_invoke(event_instance,NULL,NULL,&ok);
        if(ok && manager) {void *publish_args[]={e,NULL};own_invoke(event_local_publish,manager,publish_args,&ok);}
    }
}
static void ready_launch(ready_state *s) {
    void *self=wl3_gc_target(s->owner),*e;int f=0;void *args[]={&f};bool ok;
    if(s->launched || !s->ballot.closed || !wl3_own_quorum(s->ballot.present,s->ballot.confirmed))return;
    s->launched=true;ready_paint(s);e=own_invoke(confirm_create,NULL,args,&ok);
    wl3_log("creation stage=launch context=%u faction=%d generation=%u revision=%u confirmed=%u",s==&helper?0u:1u,wl3_local_faction(),s->ballot.epoch,s->ballot.revision,s->ballot.confirmed);
    if(ok) {if(s==&helper)hconfirm_original(self,e,NULL);else lconfirm_original(self,e,NULL);own_call(e,"Recycle",0,NULL);}
}
static void ready_emit(ready_state *s) {
    uint32_t w[9]={WL3_OWN_CONTROL_VERSION,s==&helper?0u:1u,s->ballot.epoch,s->ballot.revision,s->ballot.present,
                  s->ballot.votes,s->ballot.confirmed,s->ballot.preparing,s->ballot.closed};
    ready_paint(s);(void)wl3_netmsg_broadcast_to_clients(0x7e53,w,sizeof(w),NULL);
}
static bool ready_host(ready_state *s,int sender,const uint32_t w[6]) {
    bool changed=false;unsigned keep;
    if(!ready_open(s) || wl3_own_slot(sender)<0 || !wl3_player_present(sender)) {
        wl3_log("creation denied faction=%d context=%u op=%u generation=%u revision=%u reason=inactive-or-absent",sender,w[1],w[2],w[3],w[4]);return false;
    }
    if(w[2]==0) {ready_emit(s);return true;}
    if(s->ballot.present!=present()) {
        if(!wl3_own_ballot_edit(&s->ballot))return false;s->ballot.present=present();ready_emit(s);
    }
    if(!wl3_own_ballot_match(&s->ballot,w[3],w[4])) {wl3_log("creation denied faction=%d context=%u op=%u generation=%u revision=%u current=%u/%u reason=stale-or-closed",sender,w[1],w[2],w[3],w[4],s->ballot.epoch,s->ballot.revision);ready_emit(s);return false;}
    if(w[2]==1 && w[5]<=1) {
        if(w[5])changed=wl3_own_ballot_vote(&s->ballot,sender,w[3],w[4],true);
        else {keep=s->ballot.votes&~(1u<<wl3_own_slot(sender));changed=wl3_own_ballot_edit(&s->ballot);if(changed)s->ballot.votes=keep;}
    } else if(w[2]==2)changed=wl3_own_ballot_confirm(&s->ballot,sender,w[3],w[4]);
    else if(w[2]==3)changed=wl3_own_ballot_reset(&s->ballot,sender,w[5]);
    else if(w[2]==4 && sender==0 && wl3_own_quorum(s->ballot.present,s->ballot.votes) && !s->ballot.preparing) {s->ballot.preparing=1;changed=true;}
    if(changed && s==&lobby && wl3_own_quorum(s->ballot.present,s->ballot.votes))s->ballot.preparing=1;
    if(changed && s->ballot.preparing) {
        /* Host acknowledgement is local, after the same exact proposal gate. */
        (void)wl3_own_ballot_confirm(&s->ballot,0,s->ballot.epoch,s->ballot.revision);
        if(wl3_own_quorum(s->ballot.present,s->ballot.confirmed))s->ballot.closed=1;
    }
    wl3_log("creation %s faction=%d context=%u op=%u value=%u generation=%u revision=%u ready=%u confirmed=%u preparing=%u closed=%u reason=%s",changed?"accepted":"denied",sender,w[1],w[2],w[5],s->ballot.epoch,s->ballot.revision,s->ballot.votes,s->ballot.confirmed,s->ballot.preparing,s->ballot.closed,changed?"authenticated-current-round":"invalid-operation-or-quorum");
    ready_emit(s);if(s->ballot.closed)ready_launch(s);return changed;
}
static bool ready_request(ready_state *s,unsigned op,unsigned value) {
    uint32_t w[6]={WL3_OWN_CONTROL_VERSION,s==&helper?0u:1u,op,s->ballot.epoch,s->ballot.revision,value};
    return wl3_local_faction()==0?ready_host(s,0,w):wl3_netmsg_send_to_server(0x7e52,w,sizeof(w))!=0;
}
static void ready_receive_request(void *connection,const unsigned char *data,size_t len) {
    uint32_t w[6];int f;
    if(!enabled() || wl3_local_faction()!=0)return;
    f=wl3_netmsg_sender_faction(connection);
    if(len!=sizeof(w) || (f!=1 && f!=232)) {wl3_log("creation denied faction=%d reason=sender-or-length bytes=%zu",f,len);return;}
    memcpy(w,data,len);if(w[0]==WL3_OWN_CONTROL_VERSION && w[1]<=1)(void)ready_host(w[1]?&lobby:&helper,f,w);
    else wl3_log("creation denied faction=%d reason=schema-or-context",f);
}
static void ready_receive_state(void *connection,const unsigned char *data,size_t len) {
    uint32_t w[9];ready_state *s;bool confirm_now;
    if(!enabled())return;
    if(wl3_local_faction()==0 || wl3_netmsg_sender_faction(connection)!=0 || len!=sizeof(w)) {wl3_log("creation denied canonical state reason=sender-or-length bytes=%zu",len);return;}
    memcpy(w,data,len);if(w[0]!=WL3_OWN_CONTROL_VERSION || w[1]>1 || !w[2] || !w[3] || !w[4] ||
        (w[4]&~7u) || (w[5]&~w[4]) || (w[6]&~w[4]) || w[7]>1 || w[8]>1 ||
        (w[7] && !wl3_own_quorum(w[4],w[5])) || (w[8] && (!w[7] || !wl3_own_quorum(w[4],w[6])))) {wl3_log("creation denied canonical state reason=invalid-schema-or-quorum");return;}
    s=w[1]?&lobby:&helper;if(!ready_open(s))return;
    if(s->ballot.epoch && (w[2]<s->ballot.epoch || (w[2]==s->ballot.epoch && w[3]<s->ballot.revision)))return;
    confirm_now=w[7] && !w[8] && (w[2]!=s->ballot.epoch || w[3]!=s->ballot.revision || !s->ballot.preparing);
    s->ballot.epoch=w[2];s->ballot.revision=w[3];s->ballot.present=w[4];s->ballot.votes=w[5];
    s->ballot.confirmed=w[6];s->ballot.preparing=w[7];s->ballot.closed=w[8];ready_paint(s);
    if(confirm_now)(void)ready_request(s,2,0);
}
static void unready_detour(void *self,const MethodInfo *m) {
    if(!enabled())unready_original(self,m);
    else if(wl3_local_faction()==0)(void)ready_request(&helper,3,present()&~1u);
    else (void)ready_request(&helper,1,0); /* guests may withdraw only their own vote */
}
static void *prepcreate_detour(const MethodInfo *m) {
    void *e=prepcreate_original(m);
    if(enabled() && e && !wl3_store_reference(e,(void **)((char *)e+0x10),NULL))wl3_fail_closed("ownership prepare provenance reset failed");
    /* GlobalPublish serializes even the host's local-client echo. Authorize
     * the real host UI producer here, not that later unversioned echo. Remote
     * hydration uses GetNewEventInfo, not this Create factory (h1_producers). */
    if(enabled() && wl3_local_faction()==0) {
        if(ready_open(&helper))(void)ready_request(&helper,4,0);
        else if(ready_open(&lobby))(void)ready_request(&lobby,4,0);
    }
    return e;
}
void wl3_own_creation_reset_ready(void) {
    void *o=wl3_gc_target(helper.owner);
    if(wl3_feature_active(&own_ready) && wl3_local_faction()==0 && o)initialize(&helper,o,true);
}
static void henable_detour(void *s,const MethodInfo *m) {henable_original(s,m);if(enabled())initialize(&helper,s,true);}
static void lenable_detour(void *s,const MethodInfo *m) {if(enabled())wl3_own_creation_prepare(s);lenable_original(s,m);if(enabled())initialize(&lobby,s,false);}
static void hsend_detour(void *s,bool b,const MethodInfo *m) {if(!enabled())hsend_original(s,b,m);else (void)ready_request(&helper,1,b?1u:0u);}
/* A3C320 inlines both the binary toggle read AND the legacy event producer.
 * The original optimistically dims even when the hardened receiver rejects it. */
static void windowtoggle_detour(void *s,const MethodInfo *m) {
    int slot=wl3_own_slot(wl3_local_faction());
    if(!enabled() || !ready_open(&helper)) {windowtoggle_original(s,m);return;}
    if(slot>=0)(void)ready_request(&helper,1,(helper.ballot.votes&(1u<<slot))?0u:1u);
}
static void lsend_detour(void *s,const MethodInfo *m) {if(!enabled())lsend_original(s,m);else (void)ready_request(&lobby,1,ison(field(s,"readyToggle"))?1u:0u);}
static void hchange_detour(void *s,void *e,const MethodInfo *m) {if(!enabled())hchange_original(s,e,m);}
static void lchange_detour(void *s,void *e,const MethodInfo *m) {if(!enabled())lchange_original(s,e,m);}
static void hprepare_detour(void *s,void *e,const MethodInfo *m) {if(!enabled())hprepare_original(s,e,m);}
static void lprepare_detour(void *s,void *e,const MethodInfo *m) {if(!enabled())lprepare_original(s,e,m);}
static void hconfirm_detour(void *s,void *e,const MethodInfo *m) {if(!enabled())hconfirm_original(s,e,m);}
static void lconfirm_detour(void *s,void *e,const MethodInfo *m) {if(!enabled())lconfirm_original(s,e,m);}
static bool hall_detour(void *s,const MethodInfo *m) {return enabled()?wl3_own_quorum(present(),helper.ready):hall_original(s,m);}
static bool lall_detour(void *s,const MethodInfo *m) {return enabled()?wl3_own_quorum(present(),lobby.ready):lall_original(s,m);}
static bool hconfirmed_detour(void *s,const MethodInfo *m) {return enabled()?wl3_own_quorum(present(),helper.confirmed):hconfirmed_original(s,m);}
static bool lconfirmed_detour(void *s,const MethodInfo *m) {return enabled()?wl3_own_quorum(present(),lobby.confirmed):lconfirmed_original(s,m);}
static bool hother_detour(void *s,int f,const MethodInfo *m) {return enabled()?wl3_is_player_faction(f)&&f!=wl3_local_faction():hother_original(s,f,m);}
static bool lother_detour(void *s,int f,const MethodInfo *m) {return enabled()?wl3_is_player_faction(f)&&f!=wl3_local_faction():lother_original(s,f,m);}
static bool hisready_detour(void *s,const MethodInfo *m) {int slot=wl3_own_slot(wl3_local_faction());return enabled()?slot>=0&&(helper.ready&(1u<<slot))!=0:hisready_original(s,m);}
static bool hremote_detour(void *s,const MethodInfo *m) {return enabled()?wl3_own_quorum(present()&~(1u<<wl3_own_slot(wl3_local_faction())),helper.ready):hremote_original(s,m);}
static bool lremote_detour(void *s,const MethodInfo *m) {return enabled()?wl3_own_quorum(present()&~(1u<<wl3_own_slot(wl3_local_faction())),lobby.ready):lremote_original(s,m);}
static int post(void) {
    ready_create=wl3_method(wl3_class("","GlobalEventInfo_CharacterCreationReadinessChanged"),"Create",2);
    event_instance=wl3_method(wl3_class("","EventManager"),"GetInstance",0);
    event_local_publish=wl3_method(wl3_class("","EventManager"),"NetworkPublishAndRelease",2);
    confirm_create=wl3_method(wl3_class("","ServerEventInfo_ConfirmReadyToEnterGameFromCharacterCreation"),"Create",1);
    return ready_create && event_instance && event_local_publish && confirm_create && wl3_netmsg_register(0x7e52,ready_receive_request,WL3_NETMSG_CLIENT_TO_HOST) &&
        wl3_netmsg_register(0x7e53,ready_receive_state,WL3_NETMSG_HOST_TO_CLIENT);
}
static const wl3_offset_check offsets[]={
    {"InXile.UI.WL3","CharacterCreationWindow","allowedPanels",0x1a8},
    {"InXile.UI.WL3","CharacterCreationWindow","readinessHelper",0x130},
    {"InXile.Events.Private","NetworkEventInfoBase","NetworkConnection",0x10},
    {"InXile.UI.WL3","CharacterCreationReadinessHelper","proceedingToGame",0x70},
    {"InXile.UI.WL3","CharacterCreationLobbyWindow","preparingToEnterGame",0x120},
    {"InXile.UI.WL3","CharacterCreationLobbyWindow","proceedingToGame",0x121}
};
static const char *const deps[]={"own_runtime","own_spawn","ui_api","own_creation","netmsg_core"};
static const unsigned char henable_bytes[]={0x40,0x53,0x48,0x83,0xec,0x30,0x80,0x3d,0xf1,0x65,0x15,0x3,0x0,0x48,0x8b,0xd9,0x75,0x12,0x8b,0xd,0x4c,0x4e,0x9e,0x2,0xe8,0x73,0xf1,0x8b,0xff,0xc6,0x5,0xda,0x65,0x15,0x3,0x1};
static const unsigned char lenable_bytes[]={0x40,0x53,0x48,0x83,0xec,0x20,0x80,0x3d,0xfb,0x2e,0x2,0x3,0x0,0x48,0x8b,0xd9,0x75,0x12,0x8b,0xd,0xfc,0x7a,0x85,0x2,0xe8,0x73,0x26,0x73,0xff,0xc6,0x5,0xe4,0x2e,0x2,0x3,0x1};
static const unsigned char hsend_bytes[]={0x40,0x53,0x48,0x83,0xec,0x20,0x80,0x3d,0xa4,0x63,0x15,0x3,0x0,0xf,0xb6,0xda,0x75,0x12,0x8b,0xd,0x5c,0x4c,0x9e,0x2,0xe8,0x23,0xef,0x8b,0xff,0xc6,0x5,0x8d,0x63,0x15,0x3,0x1};
static const unsigned char lsend_bytes[]={0x40,0x53,0x48,0x83,0xec,0x20,0x80,0x3d,0x11,0x2a,0x2,0x3,0x0,0x48,0x8b,0xd9,0x75,0x12,0x8b,0xd,0x80,0x76,0x85,0x2,0xe8,0x83,0x21,0x73,0xff,0xc6,0x5,0xfa,0x29,0x2,0x3,0x1};
static const unsigned char hchange_bytes[]={0x48,0x89,0x5c,0x24,0x8,0x48,0x89,0x6c,0x24,0x10,0x48,0x89,0x74,0x24,0x18,0x57,0x48,0x83,0xec,0x30,0x48,0x8b,0xd9,0x48,0x85,0xd2,0xf,0x84,0xfa,0x0,0x0,0x0};
static const unsigned char lchange_bytes[]={0x48,0x89,0x5c,0x24,0x8,0x57,0x48,0x83,0xec,0x20,0x48,0x8b,0xfa,0x48,0x8b,0xd9,0x48,0x85,0xd2,0xf,0x84,0x1,0x1,0x0,0x0,0x8b,0x52,0x18,0x45,0x33,0xc0,0xe8,0xbc,0xfd,0xff,0xff};
static const unsigned char hprepare_bytes[]={0x40,0x53,0x48,0x83,0xec,0x20,0x80,0x3d,0x57,0x64,0x15,0x3,0x0,0x48,0x8b,0xd9,0x75,0x12,0x8b,0xd,0xf0,0x4c,0x9e,0x2,0xe8,0xd3,0xef,0x8b,0xff,0xc6,0x5,0x40,0x64,0x15,0x3,0x1};
static const unsigned char lprepare_bytes[]={0x40,0x53,0x48,0x83,0xec,0x20,0x80,0x3d,0xc2,0x2a,0x2,0x3,0x0,0x48,0x8b,0xd9,0x75,0x12,0x8b,0xd,0xf0,0x76,0x85,0x2,0xe8,0x33,0x22,0x73,0xff,0xc6,0x5,0xab,0x2a,0x2,0x3,0x1};
static const unsigned char hconfirm_bytes[]={0x40,0x57,0x48,0x83,0xec,0x20,0x48,0x8b,0xf9,0x48,0x85,0xd2,0xf,0x84,0xdf,0x0,0x0,0x0,0x83,0x7a,0x18,0x0,0x48,0x8b,0x41,0x60,0x74,0x19,0x48,0x85,0xc0,0xf,0x84,0xcc,0x0,0x0,0x0};
static const unsigned char lconfirm_bytes[]={0x48,0x89,0x5c,0x24,0x8,0x57,0x48,0x83,0xec,0x20,0x48,0x8b,0xd9,0x48,0x85,0xd2,0xf,0x84,0xe1,0x0,0x0,0x0,0x83,0x7a,0x18,0x0,0x48,0x8b,0x81,0x10,0x1,0x0,0x0};
static const unsigned char hall_bytes[]={0x40,0x53,0x48,0x83,0xec,0x20,0x33,0xd2,0x48,0x8b,0xd9,0xe8,0x20,0x4,0x0,0x0,0x84,0xc0,0x74,0x2e,0x33,0xd2,0x48,0x8b,0xcb,0xe8,0x2,0x6,0x0,0x0,0x84,0xc0};
static const unsigned char lall_bytes[]={0x40,0x53,0x48,0x83,0xec,0x20,0x33,0xd2,0x48,0x8b,0xd9,0xe8,0xf0,0xb,0x0,0x0,0x84,0xc0,0x74,0x1d,0x48,0x8b,0x83,0xf0,0x0,0x0,0x0,0x48,0x85,0xc0,0x74,0x2a};
static const unsigned char hconfirmed_bytes[]={0x40,0x53,0x48,0x83,0xec,0x20,0x33,0xd2,0x48,0x8b,0xd9,0xe8,0xb0,0x0,0x0,0x0,0x84,0xc0,0x75,0x8,0xb0,0x1,0x48,0x83,0xc4,0x20,0x5b,0xc3,0x48,0x8b,0x43,0x60};
static const unsigned char lconfirmed_bytes[]={0x40,0x53,0x48,0x83,0xec,0x20,0x33,0xd2,0x48,0x8b,0xd9,0xe8,0xd0,0x5,0x0,0x0};
static const unsigned char hother_bytes[]={0x40,0x53,0x48,0x83,0xec,0x20,0x8b,0xda,0x33,0xd2,0xe8,0x61,0x0,0x0,0x0,0x84,0xc0,0x74,0x4,0x85,0xdb,0xeb,0x3,0x83,0xfb,0x1,0x74,0x8,0xb0,0x1,0x48,0x83,0xc4,0x20};
static const unsigned char lother_bytes[]={0x40,0x53,0x48,0x83,0xec,0x20,0x80,0x3d,0x84,0x37,0x2,0x3,0x0,0x8b,0xda,0x75,0x12,0x8b,0xd,0xc5,0x82,0x85,0x2,0xe8,0xf4,0x2e,0x73,0xff,0xc6,0x5,0x6e,0x37,0x2,0x3,0x1};
static const unsigned char hisready_bytes[]={0x40,0x53,0x48,0x83,0xec,0x20,0x33,0xd2,0x48,0x8b,0xd9,0xe8,0x30,0x0,0x0,0x0,0x84,0xc0,0x74,0x6,0x48,0x8b,0x43,0x18,0xeb,0x4,0x48,0x8b,0x43,0x20,0x48,0x85,0xc0};
static const unsigned char hremote_bytes[]={0x40,0x53,0x48,0x83,0xec,0x20,0x33,0xd2,0x48,0x8b,0xd9,0xe8,0xa0,0x0,0x0,0x0,0x84,0xc0,0x74,0x6,0x48,0x8b,0x43,0x20,0xeb,0x4,0x48,0x8b,0x43,0x18,0x48,0x85,0xc0};
static const unsigned char lremote_bytes[]={0x48,0x83,0xec,0x28,0x48,0x8b,0x81,0xf0,0x0,0x0,0x0,0x48,0x85,0xc0,0x74,0xc};
static const unsigned char unready_bytes[]={0x48,0x83,0xec,0x28,0x80,0x3d,0x87,0x61,0x15,0x3,0x0,0x75,0x12,0x8b,0xd,0xb9,0x4a,0x9e,0x2,0xe8,0x8,0xed,0x8b,0xff,0xc6,0x5,0x73,0x61,0x15,0x3,0x1,0x48,0x8b,0x5,0xf2,0x5,0x1f,0x3};
static const wl3_fixup unready_fix[]={{6,11,WL3_RIP32}};
static const unsigned char prepcreate_bytes[]={0x48,0x83,0xec,0x28,0x80,0x3d,0xc6,0x27,0x7c,0x2,0x0,0x75,0x12,0x8b,0xd,0x7d,0x28,0xd,0x2,0xe8,0x68,0xca,0xec,0xfe,0xc6,0x5,0xb2,0x27,0x7c,0x2,0x1,0x48,0x8b,0xd,0x5a,0x4e,0x86,0x2};
static const wl3_fixup prepcreate_fix[]={{6,11,WL3_RIP32}};
static const wl3_hook hooks[]={
{{"CharacterCreationWindow.CanGoToPanel",0xA36E00,(const unsigned char[]){0x48,0x89,0x5c,0x24,0x08,0x48,0x89,0x74,0x24,0x10,0x57,0x48,0x83,0xec,0x20,0x48,0x8b,0x99,0x30,0x01,0x00,0x00,0x8b,0xfa},NULL,24,NULL,0},5,(void *)panel_detour,&panel_original},
{{"CharacterCreationWindow.OnCloseClicked",0xA3A2E0,(const unsigned char[]){0x40,0x53,0x57,0x48,0x83,0xec,0x58,0x80,0x3d,0xb4,0xe2,0x14,0x03,0x00,0x48,0x8b,0xd9},NULL,17,NULL,0},7,(void *)close_detour,&close_original},
{{"CharacterCreationWindow.ToggleReadiness",0xA3C320,(const unsigned char[]){0x48,0x89,0x5c,0x24,0x18,0x57,0x48,0x83,0xec,0x20,0x80,0x3d,0x76,0xc2,0x14,0x03},NULL,16,NULL,0},5,(void *)windowtoggle_detour,&windowtoggle_original},
{{"prepcreate",0x1424670,prepcreate_bytes,NULL,sizeof(prepcreate_bytes),prepcreate_fix,WL3_COUNT(prepcreate_fix)},11,(void *)prepcreate_detour,&prepcreate_original},
{{"unready",0xA323D0,unready_bytes,NULL,sizeof(unready_bytes),unready_fix,WL3_COUNT(unready_fix)},11,(void *)unready_detour,&unready_original},
{{"henable",0xA31F60,henable_bytes,NULL,sizeof(henable_bytes),NULL,0},6,(void *)henable_detour,&henable_original},
{{"lenable",0xBBEA60,lenable_bytes,NULL,sizeof(lenable_bytes),NULL,0},6,(void *)lenable_detour,&lenable_original},
{{"hsend",0xA321B0,hsend_bytes,NULL,sizeof(hsend_bytes),NULL,0},6,(void *)hsend_detour,&hsend_original},
{{"lsend",0xBBEF50,lsend_bytes,NULL,sizeof(lsend_bytes),NULL,0},6,(void *)lsend_detour,&lsend_original},
{{"hchange",0xA31C80,hchange_bytes,NULL,sizeof(hchange_bytes),NULL,0},5,(void *)hchange_detour,&hchange_original},
{{"lchange",0xBBE400,lchange_bytes,NULL,sizeof(lchange_bytes),NULL,0},5,(void *)lchange_detour,&lchange_original},
{{"hprepare",0xA32100,hprepare_bytes,NULL,sizeof(hprepare_bytes),NULL,0},6,(void *)hprepare_detour,&hprepare_original},
{{"lprepare",0xBBEEA0,lprepare_bytes,NULL,sizeof(lprepare_bytes),NULL,0},6,(void *)lprepare_detour,&lprepare_original},
{{"hconfirm",0xA31E20,hconfirm_bytes,NULL,sizeof(hconfirm_bytes),NULL,0},6,(void *)hconfirm_detour,&hconfirm_original},
{{"lconfirm",0xBBE5B0,lconfirm_bytes,NULL,sizeof(lconfirm_bytes),NULL,0},5,(void *)lconfirm_detour,&lconfirm_original},
{{"hall",0xA315C0,hall_bytes,NULL,sizeof(hall_bytes),NULL,0},6,(void *)hall_detour,&hall_original},
{{"lall",0xBBD500,lall_bytes,NULL,sizeof(lall_bytes),NULL,0},6,(void *)lall_detour,&lall_original},
{{"hconfirmed",0xA31930,hconfirmed_bytes,NULL,sizeof(hconfirmed_bytes),NULL,0},6,(void *)hconfirmed_detour,&hconfirmed_original},
{{"lconfirmed",0xBBDB20,lconfirmed_bytes,NULL,sizeof(lconfirmed_bytes),NULL,0},6,(void *)lconfirmed_detour,&lconfirmed_original},
{{"hother",0xA31B70,hother_bytes,NULL,sizeof(hother_bytes),NULL,0},6,(void *)hother_detour,&hother_original},
{{"lother",0xBBE1E0,lother_bytes,NULL,sizeof(lother_bytes),NULL,0},6,(void *)lother_detour,&lother_original},
{{"hisready",0xA31BA0,hisready_bytes,NULL,sizeof(hisready_bytes),NULL,0},6,(void *)hisready_detour,&hisready_original},
{{"hremote",0xA31B30,hremote_bytes,NULL,sizeof(hremote_bytes),NULL,0},6,(void *)hremote_detour,&hremote_original},
{{"lremote",0xBBE1B0,lremote_bytes,NULL,sizeof(lremote_bytes),NULL,0},11,(void *)lremote_detour,&lremote_original}
};

static wl3_feature own_ready={"own_ready",WL3_REQUIRES_3P|WL3_MANDATORY,NULL,0,hooks,WL3_COUNT(hooks),offsets,WL3_COUNT(offsets),post,deps,WL3_COUNT(deps),0,0};
WL3_REGISTER(own_ready);

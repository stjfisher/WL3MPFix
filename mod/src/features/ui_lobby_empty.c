#include "ui_api.h"
#include "debug_harness_api.h"

/* Native factory/list/nav evidence: lob_ui.c:68-147 and
 * t10-ui_fix3_empty.c. Retain only GC handles across main-thread callbacks. */
static uint32_t owner_root,source_root,extra_root;
static int last_count=-1,building,failed_build;

static void release(uint32_t *h) {if(*h)wl3_gc_free(*h);*h=0;}
static void *transform(void *go) {return wl3_ui_call(go,"get_transform",0,NULL);}
static int active_self(void *go) {
    void *v=wl3_ui_unbox(wl3_ui_call(go,"get_activeSelf",0,NULL));return v && *(bool *)v;
}
static int set_active(void *go,int enabled) {
    bool value=enabled!=0;void *args[]={&value};
    if(!wl3_ui_alive(go) || active_self(go)==enabled)return 0;
    wl3_ui_call(go,"SetActive",1,args);return 1;
}
static void destroy_extra(void) {
    void *go=wl3_gc_target(extra_root),*args[]={go};
    if(wl3_ui_alive(go)) {
        set_active(go,0); /* unsubscribe EmptyLobbySlot's input-mode listener now */
        wl3_ui_invoke(wl3_method(wl3_class("UnityEngine","Object"),"Destroy",1),NULL,args);
    }
    release(&extra_root);
}
void wl3_ui_lobby_empty_cleanup(void *self) {
    if(self && wl3_gc_target(owner_root)!=self)return;
    destroy_extra();release(&source_root);release(&owner_root);
    last_count=-1;failed_build=0;
}

/* Instantiate the existing empty-slot prefab through the native initializer,
 * avoiding copies of already-generated keybind-display children. It adds a
 * fresh UnityAction bound to this staging instance. Runtime UnityEvent
 * listeners are not reliably serialized by Object.Instantiate alone.
 * Restore both authoritative instance fields even if runtime_invoke reports an
 * exception. The copy never enters the real players list. */
static uint32_t make_extra(void *self,void *source) {
    const char *fields[]={"emptySlotInstance","emptyLobbySlotInstance"};
    uint32_t saved[2]={0},copy_root=0;void *old[2],*copy=NULL,*slot,*button,*args[1];int i;
    for(i=0;i<2;i++) {
        old[i]=wl3_ui_get(self,fields[i]);saved[i]=old[i]?wl3_gc_handle(old[i],0):0;
        if(old[i] && !saved[i])goto done;
    }
    building=1;
    __try {
        if(wl3_ui_store(self,fields[0],NULL) && wl3_ui_store(self,fields[1],NULL)) {
            int ok=wl3_ui_invoke_checked(wl3_ui_method(self,"EmptyPlayerSlotInitCheck",0),self,NULL,NULL);
            copy=wl3_ui_get(self,fields[0]);slot=wl3_ui_get(self,fields[1]);
            button=wl3_ui_get(slot,"inviteButton");
            if(ok && copy && copy!=source && slot && button && wl3_ui_get(button,"m_OnClick"))
                copy_root=wl3_gc_handle(copy,0);
            if(copy && copy!=source && !copy_root) {
                args[0]=copy;set_active(copy,0);
                wl3_ui_invoke(wl3_method(wl3_class("UnityEngine","Object"),"Destroy",1),NULL,args);
            }
        }
    } __finally {
        for(i=0;i<2;i++)wl3_ui_store(self,fields[i],wl3_gc_target(saved[i]));
        building=0;
    }
    if(copy_root) {
        args[0]=wl3_string_new("WL3_SecondEmptyLobbySlot");
        wl3_ui_call(wl3_gc_target(copy_root),"set_name",1,args);
    }
done:
    for(i=0;i<2;i++)release(&saved[i]);
    return copy_root;
}
static void configure_invite(void *go,bool allowed) {
    void *slot=wl3_ui_component(go,"InXile.UI","EmptyLobbySlot"),*button=wl3_ui_get(slot,"inviteButton"),*args[]={&allowed};
    wl3_ui_call(button,"set_interactable",1,args);
    /* OnEnable owns direct-connect visibility. Do not force its hidden button
     * visible. Guests may see the free seat but cannot invite as the host. */
    if(!allowed)wl3_ui_active(wl3_ui_get(slot,"keybindDisplayController"),0);
}
int wl3_ui_lobby_empty_update(void *self) {
    void *source,*extra,*v;int count,free_seats,changed=0;bool allow=false;
    if(building)return 0;
    if(!wl3_ui_lobby_slots_enabled()){wl3_ui_lobby_empty_cleanup(self);return 0;}
    count=wl3_ui_count(wl3_ui_get(self,"players"));
    if(count<1 || count>3){wl3_ui_lobby_empty_cleanup(self);return 0;}
    source=wl3_ui_get(self,"emptySlotInstance");
    if(!wl3_ui_alive(source)){wl3_ui_lobby_empty_cleanup(self);return 0;} /* native callback recreates it */
    if(wl3_gc_target(owner_root)!=self || wl3_gc_target(source_root)!=source) {
        wl3_ui_lobby_empty_cleanup(NULL);
        owner_root=wl3_gc_handle(self,0);source_root=wl3_gc_handle(source,0);
        if(!owner_root || !source_root){wl3_ui_lobby_empty_cleanup(NULL);return 0;}
        changed=1;
    }
    if(count!=last_count){changed=1;failed_build=0;last_count=count;}
    free_seats=wl3_ui_lobby_empty_count(3,count);
    if(free_seats>1 && !wl3_ui_alive(wl3_gc_target(extra_root)) && !failed_build) {
        release(&extra_root);extra_root=make_extra(self,source);changed=1;
        if(!extra_root){failed_build=1;wl3_log("ui empty-slot clone initialization failed; native row retained");}
    }
    if(free_seats<=1 && extra_root){destroy_extra();changed=1;}
    changed|=set_active(source,free_seats>0);
    extra=wl3_gc_target(extra_root);if(extra)changed|=set_active(extra,free_seats>1);
    v=wl3_ui_unbox(wl3_ui_call(self,"ShouldAllowInvite",0,NULL));if(v)allow=*(bool *)v;
    if(free_seats>0)configure_invite(source,allow);
    if(extra)configure_invite(extra,allow);
    if(changed) {
        if(free_seats>0)wl3_ui_call(transform(source),"SetAsLastSibling",0,NULL);
        if(extra)wl3_ui_call(transform(extra),"SetAsLastSibling",0,NULL);
        wl3_ui_call(self,"SetupNavigation",0,NULL);
        wl3_log("ui lobby vacancies members=%d free=%d extra=%d invite=%d",count,free_seats,extra!=NULL,allow);
    }
    return 1; /* always reserve three rows, including the empty seats */
}

/* Work on GC-rooted boxed Navigation values. New managed links are stored
 * through the barrier; Unity's native setter copies the completed value. */
static void insert_after(void *a,void *b) {
    void *nav_a,*nav_b,*next,*nav_next=NULL,*args[1];uint32_t roots[3]={0};int i;
    if(!a || !b || a==b)return;
    nav_a=wl3_ui_call(a,"get_navigation",0,NULL);if(!nav_a || !(roots[0]=wl3_gc_handle(nav_a,0)))return;
    if(wl3_ui_get(nav_a,"m_SelectOnDown")==b)goto done;
    nav_b=wl3_ui_call(a,"get_navigation",0,NULL);if(!nav_b || !(roots[1]=wl3_gc_handle(nav_b,0)))goto done;
    next=wl3_ui_get(nav_b,"m_SelectOnDown");
    if(!wl3_ui_store(nav_a,"m_SelectOnDown",b) || !wl3_ui_store(nav_b,"m_SelectOnUp",a))goto done;
    args[0]=wl3_ui_unbox(nav_a);wl3_ui_call(a,"set_navigation",1,args);
    args[0]=wl3_ui_unbox(nav_b);wl3_ui_call(b,"set_navigation",1,args);
    if(next && next!=a && next!=b) {
        nav_next=wl3_ui_call(next,"get_navigation",0,NULL);
        if(nav_next && (roots[2]=wl3_gc_handle(nav_next,0)) && wl3_ui_get(nav_next,"m_SelectOnUp")==a && wl3_ui_store(nav_next,"m_SelectOnUp",b)) {
            args[0]=wl3_ui_unbox(nav_next);wl3_ui_call(next,"set_navigation",1,args);
        }
    }
done:
    for(i=0;i<3;i++)release(&roots[i]);
}
void wl3_ui_lobby_empty_navigation(void *self) {
    void *original,*copy,*button,*v;int count;
    if(building || !wl3_ui_lobby_slots_enabled() || wl3_gc_target(owner_root)!=self)return;
    count=wl3_ui_count(wl3_ui_get(self,"players"));if(count<1 || count>=3)return;
    v=wl3_ui_unbox(wl3_ui_call(self,"ShouldAllowInvite",0,NULL));if(!v || !*(bool *)v)return;
    original=wl3_gc_target(source_root);if(!active_self(original))return;
    button=wl3_ui_get(wl3_ui_component(original,"InXile.UI","EmptyLobbySlot"),"inviteButton");
    if(!button || !active_self(wl3_ui_call(button,"get_gameObject",0,NULL)))return;
    if(count==1) {
        copy=wl3_gc_target(extra_root);if(!active_self(copy))return;
        insert_after(button,wl3_ui_get(wl3_ui_component(copy,"InXile.UI","EmptyLobbySlot"),"inviteButton"));
    } else {
        /* Native SetupNavigation records only two row controls. With a guest,
         * those are Ready and the options shelf; insert the remaining empty
         * seat after the native last control, preserving its outgoing links. */
        void *local=wl3_ui_call(self,"GetLocalPlayer",0,NULL),*ready,*other,*last,*nav;
        ready=wl3_ui_get(wl3_ui_get(local,"lobbyPlayerVisualization"),"readyButton");
        other=wl3_ui_get(wl3_ui_get(self,"otherPlayerOptions"),"selectable");last=ready;
        if(other){nav=wl3_ui_call(other,"get_navigation",0,NULL);last=wl3_ui_get(nav,"m_SelectOnDown")==ready?ready:other;}
        insert_after(last,button);
    }
}
void wl3_ui_lobby_empty_json(const wl3_harness_writer *w) {
    void *self=wl3_gc_target(owner_root),*source=wl3_gc_target(source_root),*copy=wl3_gc_target(extra_root);
    w->json("{\"members\":%d,\"expectedEmpty\":%d,\"originalActive\":%s,\"cloneActive\":%s,\"cloneExists\":%s}",
        self?wl3_ui_count(wl3_ui_get(self,"players")):0,self?wl3_ui_lobby_empty_count(wl3_max_players(),wl3_ui_count(wl3_ui_get(self,"players"))):0,
        active_self(source)?"true":"false",active_self(copy)?"true":"false",wl3_ui_alive(copy)?"true":"false");
}

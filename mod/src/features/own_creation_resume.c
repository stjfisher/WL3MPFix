/* fix3: creation reload uses the real edited PcData, never starter templates.
 * PcData ctor C0D910 captures stats, perks/background/quirk, customization,
 * voice, equipment (including starting weapon), and remaining point budgets. */
#include "own_internal.h"
#include "ui_api.h"
#include "../game/netmsg.h"
#include <string.h>
static wl3_feature own_creation_resume;
static uint32_t token,snapshot_root;
static unsigned frozen_mask,required_mask;
static bool pending_show,was_creation,failed_capture;
static int panels[3],selections[3]={-1,-1,-1};
static ULONGLONG last_poll,suppress_templates_until,show_after;
static const MethodInfo *show_m,*find_m;
static uint32_t pair_type;
static void root_clear(uint32_t *r) {if(*r)wl3_gc_free(*r);*r=0;}
static void *window(void) {void *w=NULL;wl3_static_get(wl3_class("InXile.UI.WL3","CharacterCreationWindow"),"Instance",&w);return w;}
static void freeze(bool value) {
    void *w=window(),*group=w?wl3_ui_get(w,"canvasGroup"):NULL,*a[1];bool on=!value;
    a[0]=&on;if(group)own_call(group,"set_interactable",1,a);
}
static int capture_local(int *panel,int *selected) {
    void *w=window(),*pc=w?wl3_ui_get(w,"selectedCharacter"):NULL,*p;
    if(!wl3_own_creation_active() || !wl3_ui_alive(pc) || wl3_own_faction(pc)!=wl3_local_faction())return false;
    p=wl3_ui_call(w,"get_CurrentPanel",0,NULL);
    if(!p || !wl3_ui_read(p,"panelType",panel) || *panel<0 || *panel>9)return false;
    *selected=OF(int,pc,0x360);
    /* Flush the CURRENT editor, including appearance changes normally sent on
     * panel exit. Native Sync publishes RequestApplyPCDataToPC synchronously
     * onto reliable channel0 before our frozen ACK on that same connection. */
    if(!own_call(p,"ApplyChangesToCharacter",0,NULL) || !own_call(p,"SyncCharacterDataForMultiplayer",0,NULL))return -1;
    return 1;
}
bool wl3_own_creation_resume_active(void) {
    return wl3_feature_active(&own_creation_resume) && (token || GetTickCount64()<suppress_templates_until);
}
static void wire(unsigned char out[30],unsigned kind,uint32_t id) {
    out[0]=1;out[1]=(unsigned char)kind;memcpy(out+2,&id,4);memcpy(out+6,panels,12);memcpy(out+18,selections,12);
}
static void receive(void *conn,const unsigned char *p,size_t n) {
    int sender,slot,i;uint32_t id;
    if(!wl3_feature_active(&own_creation_resume) || n<2 || p[0]!=1)return;
    sender=wl3_netmsg_sender_faction(conn);slot=wl3_own_slot(sender);
    if(p[1]==6) {
        uint32_t reply;if(n!=6 || wl3_local_faction()!=0 || slot<1)return;
        memcpy(&reply,p+2,4);if(reply && reply==token)failed_capture=true;return;
    }
    if(p[1]==5) {
        int panel,selected;uint32_t reply;
        if(n!=14 || wl3_local_faction()!=0 || slot<1 || !token)return;
        memcpy(&reply,p+2,4);memcpy(&panel,p+6,4);memcpy(&selected,p+10,4);
        if(reply!=token || panel< -1 || panel>9)return;
        if(panel>=0) {
            void *pcs[WL3_OWN_MAX];size_t j,count=wl3_own_pcs(sender,pcs,WL3_OWN_MAX);bool found=false;
            for(j=0;j<count && j<WL3_OWN_MAX;++j)if(OF(int,pcs[j],0x360)==selected)found=true;
            if(!found)return;panels[slot]=panel;selections[slot]=selected;
        }
        frozen_mask|=1u<<slot;return;
    }
    if(p[1]==1) {
        int panel,selected;
        if(n!=10 || wl3_local_faction()!=0 || slot<1 || token || !wl3_own_creation_active())return;
        memcpy(&panel,p+2,4);memcpy(&selected,p+6,4);
        if(panel<0 || panel>9 || selected<0 || selected>1000000)return;
        /* Sender may select only its actual ranger, not another owner's ID. */
        {void *pcs[WL3_OWN_MAX];size_t j,count=wl3_own_pcs(sender,pcs,WL3_OWN_MAX);bool found=false;
         for(j=0;j<count && j<WL3_OWN_MAX;++j)if(OF(int,pcs[j],0x360)==selected)found=true;
         if(!found)return;}
        panels[slot]=panel;selections[slot]=selected;return;
    }
    if(n!=30 || sender!=0 || wl3_local_faction()==0)return;
    memcpy(&id,p+2,4);if(!id)return;
    for(i=0;i<3;++i) {int panel;memcpy(&panel,p+6+i*4,4);if(panel<0 || panel>9)return;}
    if(p[1]==2) {
        int local_slot=wl3_own_slot(wl3_local_faction()),panel=-1,selected=-1;unsigned char ack[14]={1,5};
        if(local_slot<0)return;
        if(token && token!=id)return;
        if(capture_local(&panel,&selected)<0) {
            unsigned char failure[6]={1,6};memcpy(failure+2,&id,4);
            wl3_netmsg_send_to_server(0x7ea3,failure,sizeof(failure));return;
        }
        token=id;pending_show=false;memcpy(panels,p+6,12);memcpy(selections,p+18,12);freeze(true);
        memcpy(ack+2,&id,4);memcpy(ack+6,&panel,4);memcpy(ack+10,&selected,4);
        wl3_netmsg_send_to_server(0x7ea3,ack,sizeof(ack));
        wl3_log("creation_resume begin token=%u local=%d panel=%d",token,wl3_local_faction(),panels[wl3_own_slot(wl3_local_faction())]);
    } else if(id==token && p[1]==3) {memcpy(panels,p+6,12);memcpy(selections,p+18,12);pending_show=true;show_after=GetTickCount64()+500;}
    else if(id==token && p[1]==4) {token=0;pending_show=false;freeze(false);}
}
int wl3_own_creation_resume_begin(uint32_t id) {
    unsigned char p[30];
    if(token==id && token)return failed_capture?0:(frozen_mask&required_mask)==required_mask?1:-1;
    if(!wl3_own_creation_active())return 1;
    if(!wl3_feature_active(&own_creation_resume) || !id || token || wl3_local_faction()!=0)return 0;
    if(capture_local(&panels[0],&selections[0])<0)return 0;
    failed_capture=false;frozen_mask=1;required_mask=own_present();
    token=id;pending_show=false;root_clear(&snapshot_root);freeze(true);wire(p,2,id);
    wl3_log("creation_resume begin token=%u panels=[%d,%d,%d] selected=[%d,%d,%d]",id,panels[0],panels[1],panels[2],selections[0],selections[1],selections[2]);
    return wl3_netmsg_broadcast_to_clients(0x7ea3,p,sizeof(p),NULL)==wl3_player_faction_count()-1?-1:0;
}
bool wl3_own_creation_resume_snapshot(void *data) {
    void *pcs;size_t n,i;
    if(!token)return true;
    pcs=wl3_ui_get(data,"pcs");n=pcs?OF(size_t,pcs,0x18):0;
    if(!n || n>WL3_OWN_MAX)return false;
    for(i=0;i<n;++i) {void *pc=OF(void *,pcs,0x20+i*8);int f;
        if(!pc || !wl3_ui_read(pc,"faction",&f) || !wl3_is_player_faction(f))return false;}
    root_clear(&snapshot_root);snapshot_root=wl3_gc_handle(pcs,0);
    wl3_log("creation_resume captured complete edited PcData count=%zu token=%u",n,token);return snapshot_root!=0;
}
bool wl3_own_creation_resume_seed(void) {
    void *a=wl3_gc_target(snapshot_root),*g=own_game(),*dict=wl3_ui_get(g,"pcData"),*args[2];size_t i,n=a?OF(size_t,a,0x18):0;
    if(!token || !a || !dict || !n || n>WL3_OWN_MAX)return false;
    for(i=0;i<n;++i) {int index=(int)i;void *pc=OF(void *,a,0x20+i*8);args[0]=&index;args[1]=pc;
        if(!own_call(dict,"set_Item",2,args))return false;
        wl3_own_remember(index,OF(int,pc,0x124));}
    return true;
}
void wl3_own_creation_resume_finish(bool success) {
    unsigned char p[30];
    if(!token)return;
    wire(p,success?3:4,token);
    if(wl3_local_faction()==0 && wl3_netmsg_broadcast_to_clients(0x7ea3,p,sizeof(p),NULL)<0)
        wl3_log("creation_resume terminal broadcast failed token=%u",token);
    if(success) {pending_show=true;show_after=GetTickCount64()+500;}
    else {token=0;pending_show=false;root_clear(&snapshot_root);freeze(false);}
}
void wl3_own_creation_resume_tick(void) {
    ULONGLONG now=GetTickCount64();int local=wl3_local_faction(),slot=wl3_own_slot(local);void *w,*pc,*panel,*a[2];
    bool creation;
    if(!wl3_feature_active(&own_creation_resume) || slot<0 || now-last_poll<250)return;
    last_poll=now;creation=wl3_own_creation_active();w=window();
    if(pending_show && now>=show_after) {
        void *g=own_game(),*transition=own_singleton("","TransitionManager"),*box;
        int stage=-1;bool yes=true,ok=false;void *locals[WL3_OWN_MAX];size_t n;
        if(!g || !transition || !wl3_ui_read(transition,"State",&stage) || stage!=13)return;
        box=wl3_ui_unbox(wl3_ui_call(g,"get_state",0,NULL));if(!box || *(int *)box!=2)return;
        n=wl3_own_pcs(local,locals,WL3_OWN_MAX);if(!n || n>WL3_OWN_MAX)return;pc=locals[0];
        {size_t j;for(j=0;j<n;++j)if(OF(int,locals[j],0x360)==selections[slot])pc=locals[j];}
        wl3_ui_write_value(own_singleton("","ConversationManager"),"isInCharacterCreation",&yes);
        /* Hide any pair-selection window without invoking its template choice. */
        {void *args[1]={wl3_gc_target(pair_type)},*found=own_invoke(find_m,NULL,args,&ok);size_t j,count=found?OF(size_t,found,0x18):0;bool no=false;
         args[0]=&no;for(j=0;ok && j<count;++j)own_call(OF(void *,found,0x20+j*8),"Hide",1,args);}
        a[0]=pc;own_invoke(show_m,NULL,a,&ok);if(!ok) {show_after=now+1000;return;}
        w=window();if(!w)return;freeze(false);
        if(local==0)wl3_own_creation_reset_ready();
        a[0]=&panels[slot];own_call(w,"GoToPanel",1,a);
        wl3_log("creation_resume restored token=%u local=%d runtime=%d panel=%d; ready cleared",token,local,OF(int,pc,0x360),panels[slot]);
        token=0;pending_show=false;suppress_templates_until=now+5000;root_clear(&snapshot_root);was_creation=true;return;
    }
    if(token)return;
    if(creation && !was_creation) {memset(panels,0,sizeof(panels));selections[0]=selections[1]=selections[2]=-1;}
    was_creation=creation;if(!creation || !w)return;
    pc=wl3_ui_get(w,"selectedCharacter");panel=wl3_ui_call(w,"get_CurrentPanel",0,NULL);
    if(pc && panel && wl3_own_faction(pc)==local) {
        int type=0;unsigned char p[10]={1,1};
        if(!wl3_ui_read(panel,"panelType",&type) || type<0 || type>9)return;
        panels[slot]=type;selections[slot]=OF(int,pc,0x360);
        if(local!=0) {memcpy(p+2,&type,4);memcpy(p+6,&selections[slot],4);wl3_netmsg_send_to_server(0x7ea3,p,sizeof(p));}
    }
}
static int post(void) {
    const void *(*type)(Il2CppClass *)=(const void *(*)(Il2CppClass *))wl3_il2cpp_export("il2cpp_class_get_type");
    void *(*object)(const void *)=(void *(*)(const void *))wl3_il2cpp_export("il2cpp_type_get_object");
    show_m=wl3_method(wl3_class("InXile.UI.WL3","CharacterCreationWindow"),"ShowForNewGame",1);
    find_m=wl3_method(wl3_class("UnityEngine","Object"),"FindObjectsOfType",1);
    if(type && object)pair_type=wl3_gc_handle(object(type(wl3_class("InXile.UI.WL3","SelectCharacterPairWindow"))),0);
    return show_m && find_m && pair_type && wl3_netmsg_register(0x7ea3,receive,WL3_NETMSG_BOTH);
}
static const wl3_offset_check offsets[]={
 {"InXile.UI.WL3","CharacterCreationWindow","selectedCharacter",0x190},
 {"InXile.UI.WL3","CharacterCreationPanel","panelType",0x18},
 {"InXile.SaveLoad.SaveDatas","PcData","faction",0x124},
 {"","Pc","runtimeUniqueId",0x360}
};
static const char *const deps[]={"own_runtime","ui_api","netmsg_core"};
static wl3_feature own_creation_resume={"own_creation_resume",WL3_REQUIRES_3P|WL3_MANDATORY,NULL,0,NULL,0,offsets,WL3_COUNT(offsets),post,deps,WL3_COUNT(deps),0,0};
WL3_REGISTER(own_creation_resume);

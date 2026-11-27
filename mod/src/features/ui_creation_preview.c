#include "ui_api.h"
#include "debug_harness_api.h"
#include "own_api.h"
#include <string.h>
#include <math.h>
/* Evidence: t10-ui_creation_fix1.c and t10-ui_creation_camera.c. The preview
 * uses the staged PCs themselves, not PreviewCharacterController objects. */
static wl3_feature ui_creation_preview;
static void (*secondary_original)(void *,const MethodInfo *);
static void (*camera_original)(void *,bool,void *,const MethodInfo *);
static void (*destroy_original)(void *,const MethodInfo *);
static void (*ready_original)(void *,void *,const MethodInfo *);
static uint32_t owner,third_name,third_player;
static struct {uint32_t transform;float pos[2],scale[3],size[2];} original_layout[4];
static struct {uint32_t label;bool active;} hidden_roles[2];
static int layout_initialized,ready_initialized;
static float slot_positions[2][2],ready_base[2];
static int enabled(void) {
    return wl3_feature_active(&ui_creation_preview) && (wl3_ui_distinct() ||
        (wl3_own_creation_active() && wl3_ui_count(wl3_ui_get(wl3_ui_singleton("","Game"),"pcs"))==3));
}
static void *tr(void *o) {return wl3_ui_call(o,"get_transform",0,NULL);}
static void *parent(void *o) {return wl3_ui_call(tr(o),"get_parent",0,NULL);}
static void free_root(uint32_t *h) {if(*h)wl3_gc_free(*h);*h=0;}
static void remember_layout(void *component,int index) {
    void *t=tr(component),*v;if(original_layout[index].transform || !t)return;
    v=wl3_ui_unbox(wl3_ui_call(t,"get_anchoredPosition",0,NULL));if(!v)return;memcpy(original_layout[index].pos,v,8);
    v=wl3_ui_unbox(wl3_ui_call(t,"get_localScale",0,NULL));if(!v)return;memcpy(original_layout[index].scale,v,12);
    v=wl3_ui_unbox(wl3_ui_call(t,"get_sizeDelta",0,NULL));if(!v)return;memcpy(original_layout[index].size,v,8);
    original_layout[index].transform=wl3_gc_handle(t,0);
}
static void cleanup(void) {
    int i;void *args[1];
    for(i=0;i<4;i++){void *t=wl3_gc_target(original_layout[i].transform);if(wl3_ui_alive(t)){args[0]=original_layout[i].pos;wl3_ui_call(t,"set_anchoredPosition",1,args);args[0]=original_layout[i].scale;wl3_ui_call(t,"set_localScale",1,args);args[0]=original_layout[i].size;wl3_ui_call(t,"set_sizeDelta",1,args);}free_root(&original_layout[i].transform);}
    for(i=0;i<2;i++){void *label=wl3_gc_target(hidden_roles[i].label);if(wl3_ui_alive(label))wl3_ui_active(label,hidden_roles[i].active);free_root(&hidden_roles[i].label);}
    if(wl3_ui_alive(wl3_gc_target(third_name))){args[0]=wl3_ui_call(wl3_gc_target(third_name),"get_gameObject",0,NULL);wl3_ui_invoke(wl3_method(wl3_class("UnityEngine","Object"),"Destroy",1),NULL,args);}
    free_root(&owner);free_root(&third_name);free_root(&third_player);
    layout_initialized=ready_initialized=0;
}
static void *pc_for(int f) {
    void *pcs=wl3_ui_get(wl3_ui_singleton("","Game"),"pcs");int i,n=wl3_ui_count(pcs);
    for(i=0;i<n;i++){void *pc=wl3_ui_item(pcs,i);int actual=-1;wl3_ui_read(pc,"faction",&actual);if(actual==f)return pc;}return NULL;
}
static void move_between(void *o,void *a,void *b,float fraction,float scale) {
    float first[2],last[2],p[2],s[3]={scale,scale,scale};void *v,*args[1];
    v=wl3_ui_unbox(wl3_ui_call(tr(a),"get_anchoredPosition",0,NULL));if(!v)return;memcpy(first,v,sizeof(first));
    v=wl3_ui_unbox(wl3_ui_call(tr(b),"get_anchoredPosition",0,NULL));if(!v)return;memcpy(last,v,sizeof(last));
    p[0]=first[0]+(last[0]-first[0])*fraction;p[1]=first[1]+(last[1]-first[1])*fraction;
    args[0]=p;wl3_ui_call(tr(o),"set_anchoredPosition",1,args);args[0]=s;wl3_ui_call(tr(o),"set_localScale",1,args);
}
static void third_ready(void *self) {
    void *helper=wl3_ui_get(self,"readinessHelper"),*toggles[3],*t,*arg[1],*array;int i;size_t j,n;
    toggles[0]=wl3_ui_get(helper,"hostReadyToggle");toggles[1]=wl3_ui_get(helper,"clientReadyToggle");t=parent(toggles[1]);
    arg[0]=wl3_string_new("WL3ThirdPlayerReady");toggles[2]=wl3_ui_call(t,"Find",1,arg);
    if(!toggles[2])return;
    remember_layout(toggles[0],2);remember_layout(toggles[1],3);
    if(!ready_initialized){void *v=wl3_ui_unbox(wl3_ui_call(tr(toggles[1]),"get_anchoredPosition",0,NULL));if(!v)return;memcpy(ready_base,v,8);ready_initialized=1;}
    for(i=0;i<3;i++){float pos[2]={ready_base[0]-680.0f+340.0f*i,ready_base[1]},size[2];void *v;arg[0]=pos;wl3_ui_call(tr(toggles[i]),"set_anchoredPosition",1,arg);v=wl3_ui_unbox(wl3_ui_call(tr(toggles[i]),"get_sizeDelta",0,NULL));if(v){memcpy(size,v,8);size[0]=330;arg[0]=size;wl3_ui_call(tr(toggles[i]),"set_sizeDelta",1,arg);}}
    array=wl3_ui_components(wl3_ui_get(self,"readyDisplayGameObject"),"TMPro","TMP_Text");
    if(array){uint32_t root=wl3_gc_handle(array,0);n=*(size_t *)((char *)array+0x18);if(n<=32)for(j=0;j<n;j++){void *label=*(void **)((char *)array+0x20+j*8);char text[64];wl3_ui_utf8(wl3_ui_call(label,"get_text",0,NULL),text,sizeof(text));if(!strcmp(text,"P1") || !strcmp(text,"P2")){int k=text[1]=='1'?0:1;if(!hidden_roles[k].label){void *v=wl3_ui_unbox(wl3_ui_call(wl3_ui_call(label,"get_gameObject",0,NULL),"get_activeSelf",0,NULL));hidden_roles[k].active=v?*(bool *)v:true;hidden_roles[k].label=wl3_gc_handle(label,0);}wl3_ui_active(label,0);}}if(root)wl3_gc_free(root);}
}
static void secondary_detour(void *self,const MethodInfo *m) {
    void *source,*copy,*plates,*first,*second,*args[1],*pc;int i;bool lobby=false;
    secondary_original(self,m);if(!enabled()){if(wl3_gc_target(owner)==self)cleanup();return;}
    {void *v=wl3_ui_unbox(wl3_ui_call(self,"IsOnLobbyPanel",0,NULL));if(v)lobby=*(bool *)v;}
    {void *v=wl3_ui_unbox(wl3_ui_call(self,"ShouldShowBothCharacters",0,NULL));if(!v || !*(bool *)v)lobby=false;}
    if(!lobby && !owner)return;
    if(wl3_gc_target(owner)!=self) {
        cleanup();wl3_ui_set_waiting(WL3_UI_WAIT_READY,7);owner=wl3_gc_handle(self,0);source=wl3_ui_get(self,"secondaryCharacterNameplate");
        copy=wl3_ui_clone(source,parent(source),"WL3ThirdPreviewNameplate",0);if(copy)third_name=wl3_gc_handle(copy,0);
        if(copy){void *array=wl3_ui_components(wl3_ui_call(copy,"get_gameObject",0,NULL),"InXile.UI.WL3","PlayerNameplate");if(array && *(size_t *)((char *)array+0x18)>0)third_player=wl3_gc_handle(*(void **)((char *)array+0x20),0);}
    }
    wl3_ui_active(wl3_gc_target(third_name),lobby);wl3_ui_active(wl3_gc_target(third_player),lobby);
    if(!lobby)return;
    first=wl3_ui_get(self,"primaryCharacterNameplate");second=wl3_ui_get(self,"secondaryCharacterNameplate");
    remember_layout(first,0);remember_layout(second,1);
    /* Keep endpoint slots; put A halfway and B at the former right endpoint.
     * Endpoints are read once so repeat refreshes never shrink the spacing. */
    if(third_name) {
        if(!layout_initialized){void *v=wl3_ui_unbox(wl3_ui_call(tr(first),"get_anchoredPosition",0,NULL));if(v)memcpy(slot_positions[0],v,8);v=wl3_ui_unbox(wl3_ui_call(tr(second),"get_anchoredPosition",0,NULL));if(v)memcpy(slot_positions[1],v,8);layout_initialized=1;}
        args[0]=slot_positions[1];wl3_ui_call(tr(wl3_gc_target(third_name)),"set_anchoredPosition",1,args);
        move_between(second,first,wl3_gc_target(third_name),0.5f,0.66f);
        move_between(first,first,wl3_gc_target(third_name),0,0.66f);
        move_between(wl3_gc_target(third_name),first,wl3_gc_target(third_name),1,0.66f);
    }
    plates=wl3_ui_get(self,"playerNameplates");
    for(i=0;i<3;i++) {
        int f=-1;void *plate=i==0?first:i==1?second:wl3_gc_target(third_name);void *playerplate=NULL;
        /* Native staging positions use Game.pcs indices. After a reload that
         * order need not equal faction order: caption the actor in this slot. */
        pc=wl3_ui_item(wl3_ui_get(wl3_ui_singleton("","Game"),"pcs"),i);
        wl3_ui_read(pc,"faction",&f);wl3_ui_active(plate,pc && wl3_is_player_faction(f));
        if(!pc || !wl3_is_player_faction(f))continue;args[0]=pc;wl3_ui_call(plate,"PopulateData",1,args);
        {bool selected=pc==wl3_ui_get(self,"selectedCharacter");args[0]=&selected;wl3_ui_call(plate,"SetSelected",1,args);}
        {wl3_ui_color c;wl3_ui_player_color(f,&c);args[0]=&c;wl3_ui_call(wl3_ui_get(plate,"label"),"set_color",1,args);}
        if(i==2)playerplate=wl3_gc_target(third_player);else if(plates && *(size_t *)((char *)plates+0x18)>=(size_t)i+1)playerplate=*(void **)((char *)plates+0x20+i*8);
        wl3_ui_label(wl3_ui_get(playerplate,"label"),f);

    }
    third_ready(self);
}
static struct {uint32_t camera;unsigned char lens[44];} camera_lenses[2];
static float overview_zoom=2.0f;
static void restore_lenses(void) {
    int i;for(i=0;i<2;i++)if(camera_lenses[i].camera){void *c=wl3_gc_target(camera_lenses[i].camera);if(wl3_ui_alive(c))wl3_ui_write_value(c,"m_Lens",camera_lenses[i].lens);free_root(&camera_lenses[i].camera);}
}
static void frame_overview(void *manager) {
    const char *fields[]={"characterCreationCamera","duoCharacterCreationCamera"};int i;
    for(i=0;i<2;i++){void *c=wl3_ui_get(manager,fields[i]);unsigned char lens[44];float fov;
        if(!c)continue;
        if(wl3_gc_target(camera_lenses[i].camera)!=c){free_root(&camera_lenses[i].camera);if(!wl3_ui_read(c,"m_Lens",camera_lenses[i].lens))continue;camera_lenses[i].camera=wl3_gc_handle(c,0);}
        memcpy(lens,camera_lenses[i].lens,sizeof(lens));memcpy(&fov,lens,4);
        fov=atanf(tanf(fov*0.00872664626f)*overview_zoom)*114.591559f;memcpy(lens,&fov,4);wl3_ui_write_value(c,"m_Lens",lens);
    }
}
int wl3_ui_creation_zoom(float zoom) {if(zoom<1 || zoom>3 || !enabled())return 0;overview_zoom=zoom;frame_overview(wl3_ui_singleton("","CameraManager"));return 1;}
static void camera_detour(void *self,bool on,void *subjects,const MethodInfo *m) {
    Il2CppArray *array;uint32_t root;void *pc,*transform;int i;
    if(!enabled() || !on || !subjects || *(size_t *)((char *)subjects+0x18)!=2){restore_lenses();camera_original(self,on,subjects,m);return;}
    for(i=0;i<3;i++)if(!pc_for(i==2?232:i)){camera_original(self,on,subjects,m);return;}
    array=wl3_array_new(wl3_class("UnityEngine","Transform"),3);if(!array){camera_original(self,on,subjects,m);return;}
    root=wl3_gc_handle((Il2CppObject *)array,0);if(!root){camera_original(self,on,subjects,m);return;}
    for(i=0;i<3;i++){pc=pc_for(i==2?232:i);transform=tr(pc);wl3_store_reference((Il2CppObject *)array,(void **)((char *)array+0x20+i*8),transform);}
    camera_original(self,on,array,m);frame_overview(self);wl3_gc_free(root);
}
static void ready_detour(void *self,void *event,const MethodInfo *m) {
    wl3_own_ballot b;void *dialog,*args[1],*text;int slot,id;bool local_ready,all;
    if(!enabled()) {ready_original(self,event,m);return;}
    /* A39F70 inlines IsLocalPlayerReady/AreBothPlayersReady and compares the
     * event faction with !isServer. Do not let another guest dim this editor. */
    b=wl3_own_ready_ballot(0);slot=wl3_own_slot(wl3_local_faction());
    local_ready=slot>=0 && (b.votes&(1u<<slot))!=0;
    all=wl3_own_quorum(b.present,b.votes);
    wl3_ui_set_waiting(WL3_UI_WAIT_READY,b.present&~b.votes);
    dialog=wl3_ui_get(self,"completeCharacterCreationMessageWindow");
    if(all && !wl3_ui_alive(dialog))wl3_ui_call(self,"ShowCompleteCharacterCreationMessageWindow",0,NULL);
    else if(!all && wl3_ui_alive(dialog)) {
        bool animate=false;args[0]=&animate;wl3_ui_call(dialog,"Hide",1,args);
        wl3_ui_store(self,"completeCharacterCreationMessageWindow",NULL);
        wl3_ui_active(wl3_ui_get(self,"confirmButton"),true);
    }
    id=local_ready?0x7b7:0xd;args[0]=&id;
    text=wl3_ui_invoke(wl3_method(wl3_class("InXile.UI","GUIUtils"),"GetText_UI",1),NULL,args);
    args[0]=text;wl3_ui_call(wl3_ui_get(self,"readyButtonLabel"),"set_text",1,args);
    args[0]=&local_ready;wl3_ui_call(wl3_ui_get(self,"readyDimmerPanel"),"SetActive",1,args);third_ready(self);
}
static void destroy_detour(void *self,const MethodInfo *m) {if(wl3_gc_target(owner)==self){restore_lenses();cleanup();wl3_ui_set_waiting(WL3_UI_WAIT_READY,0);}destroy_original(self,m);}
static int post(void) {
    int32_t (*value_size)(Il2CppClass *,uint32_t *)=(int32_t (*)(Il2CppClass *,uint32_t *))wl3_il2cpp_export("il2cpp_class_value_size");
    Il2CppClass *lens=wl3_class("Cinemachine","LensSettings");uint32_t alignment=0;
    return value_size && lens && value_size(lens,&alignment)==44 && wl3_field_offset(wl3_class("Cinemachine","CinemachineVirtualCamera"),"m_Lens")==0x78;
}
void wl3_ui_creation_json(const wl3_harness_writer *w) {
    int i;void *self=wl3_gc_target(owner);char name[256];w->json("{\"active\":%s,\"slots\":[",self?"true":"false");
    for(i=0;i<3;i++){void *pc=pc_for(i==2?232:i),*plate=i==0?wl3_ui_get(self,"primaryCharacterNameplate"):i==1?wl3_ui_get(self,"secondaryCharacterNameplate"):wl3_gc_target(third_name),*v;float pos[3]={0};int id=-1;if(i)w->json(",");wl3_ui_read(pc,"runtimeUniqueId",&id);v=wl3_ui_unbox(wl3_ui_call(tr(pc),"get_position",0,NULL));if(v)memcpy(pos,v,12);w->json("{\"faction\":%d,\"runtimeId\":%d,\"position\":[%f,%f,%f],\"label\":",i==2?232:i,id,pos[0],pos[1],pos[2]);wl3_ui_utf8(wl3_ui_call(wl3_ui_get(plate,"label"),"get_text",0,NULL),name,sizeof(name));w->string(name);w->json("}");}w->json("]}");
}
/* GENERATED_HOOKS */
static const unsigned char secondary_bytes[]={0x40,0x53,0x48,0x83,0xec,0x20,0x80,0x3d,0xe1,0xb9,0x14,0x03,0x00,0x48,0x8b,0xd9,0x75,0x12,0x8b,0x0d,0xbc,0xb0,0x9d,0x02,0xe8,0x23,0x45,0x8b,0xff,0xc6,0x05,0xca,0xb9,0x14,0x03,0x01,0x48,0x89,0x74,0x24,0x30};
static const unsigned char camera_bytes[]={0x48,0x89,0x5c,0x24,0x18,0x48,0x89,0x6c,0x24,0x20,0x41,0x56,0x48,0x83,0xec,0x50,0x80,0x3d,0x8d,0xd1,0xbe,0x02,0x00,0x49,0x8b,0xe8,0x44,0x0f,0xb6,0xf2,0x48,0x8b,0xd9,0x75,0x12,0x8b,0x0d,0x9f,0x8d,0x50,0x02};
static const unsigned char destroy_bytes[]={0x40,0x53,0x48,0x83,0xec,0x20,0x80,0x3d,0x86,0xd6,0x14,0x03,0x00,0x48,0x8b,0xd9,0x75,0x12,0x8b,0x0d,0xfc,0xca,0x9d,0x02,0xe8,0xd3,0x61,0x8b,0xff,0xc6,0x05,0x6f,0xd6,0x14,0x03,0x01,0x48,0x8b,0x0d,0x65,0xf0,0x23,0x03};
static const unsigned char ready_bytes[]={0x48,0x89,0x5c,0x24,0x20,0x56,0x48,0x83,0xec,0x20,0x80,0x3d,0x24,0xe6,0x14,0x03,0x00,0x48,0x8b,0xf2,0x48,0x8b,0xd9,0x75,0x12,0x8b,0x0d,0xc5,0xd9,0x9d,0x02,0xe8,0x5c,0x71,0x8b,0xff,0xc6,0x05,0x0a,0xe6,0x14,0x03,0x01};
static const wl3_hook hooks[]={
{{"CharacterCreationWindow.UpdateSecondaryCharacterPreview",0xA3CBB0,secondary_bytes,NULL,sizeof(secondary_bytes),NULL,0},6,(void *)secondary_detour,&secondary_original},
{{"CameraManager.SetCharacterCreationSystemEnabled",0xFF6E10,camera_bytes,NULL,sizeof(camera_bytes),NULL,0},5,(void *)camera_detour,&camera_original},
{{"CharacterCreationWindow.OnDestroy",0xA3AF00,destroy_bytes,NULL,sizeof(destroy_bytes),NULL,0},6,(void *)destroy_detour,&destroy_original},
{{"CharacterCreationWindow.OnCharacterCreationReadinessChanged",0xA39F70,ready_bytes,NULL,sizeof(ready_bytes),NULL,0},5,(void *)ready_detour,&ready_original}};
static const char *const deps[]={"ui_api","own_ready","netmsg_core"};
static wl3_feature ui_creation_preview={"ui_creation_preview",WL3_REQUIRES_3P|WL3_MANDATORY,NULL,0,hooks,WL3_COUNT(hooks),NULL,0,post,deps,WL3_COUNT(deps),0,0};
WL3_REGISTER(ui_creation_preview);

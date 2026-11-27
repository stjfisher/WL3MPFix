#include "ui_api.h"
#include <string.h>
#define F(t,o,n) (*(t *)((char *)(o)+(n)))
/* Inventory selection is cosmetic. Versioned UID envelope carries the sender
 * faction through the vanilla string serializer; no gameplay authority changes.
 * Evidence: t10-ui_inventory.c and t10-ui_profile_wire.c. */
static wl3_feature ui_inventory;
static void *(*create_original)(bool,bool,bool,void *,bool,const MethodInfo *);
static void (*event_original)(void *,void *,const MethodInfo *);
static void (*highlight_original)(void *,bool,const MethodInfo *);
static void (*rebuild_original)(void *,const MethodInfo *);
static void (*destroy_original)(void *,const MethodInfo *);
static char selected_uid[3][256];
static char selected_ref[3][WL3_PLAYER_REFERENCE_SIZE];
static struct {uint32_t slot,overlay[2];} visuals[256];
static int active(void) {return wl3_feature_active(&ui_inventory) && wl3_ui_distinct();}
static int index_of(int f) {return f==0?0:f==1?1:f==232?2:-1;}
static void item_uid(void *slot,char out[256]) {
    void *item=wl3_ui_get(slot,"inventoryItem"),*instance=wl3_ui_get(item,"instance");
    wl3_ui_utf8(wl3_ui_get(instance,"uid"),out,256);
    if(!out[0])wl3_ui_utf8(wl3_ui_get(instance,"UID"),out,256);
}
static void paint(void *slot) {
    char uid[256];int i,k,f,hit[2];void *source,*copy,*par,*args[1];wl3_ui_color c;
    item_uid(slot,uid);
    for(k=0;k<2;k++){
        char reference[WL3_PLAYER_REFERENCE_SIZE];f=wl3_ui_panel_owner(wl3_local_faction(),7,k);i=index_of(f);
        hit[k]=active() && uid[0] && i>=0 && !strcmp(uid,selected_uid[i]);
        if(hit[k]){wl3_ui_utf8(wl3_ui_get(wl3_ui_reference(f),"UniqueId"),reference,sizeof(reference));hit[k]=reference[0] && !strcmp(reference,selected_ref[i]);}
    }
    for(i=0;i<256;i++)if(wl3_gc_target(visuals[i].slot)==slot)break;
    if(i==256 && !hit[0] && !hit[1])return;
    if(i==256){for(i=0;i<256;i++)if(!visuals[i].slot)break;if(i==256)return;visuals[i].slot=wl3_gc_handle(slot,0);if(!visuals[i].slot)return;}
    source=wl3_ui_get(slot,"selectedMPHighlight");
    par=wl3_ui_call(wl3_ui_call(source,"get_transform",0,NULL),"get_parent",0,NULL);
    for(k=0;k<2;k++) {
        if(hit[k] && !visuals[i].overlay[k]) {
            copy=wl3_ui_clone(source,par,"WL3_PlayerItemHighlight",k?2.0f:-2.0f);
            if(copy){
                float scale[3]={0.48f,1,1};void *t=wl3_ui_call(copy,"get_transform",0,NULL),*v;
                visuals[i].overlay[k]=wl3_gc_handle(copy,0);args[0]=scale;wl3_ui_call(t,"set_localScale",1,args);
                v=wl3_ui_unbox(wl3_ui_call(t,"get_anchoredPosition",0,NULL));
                if(v){float pos[2];memcpy(pos,v,sizeof(pos));pos[0]+=k?12.0f:-12.0f;args[0]=pos;wl3_ui_call(t,"set_anchoredPosition",1,args);}
            }
        }
        copy=wl3_gc_target(visuals[i].overlay[k]);if(!copy)continue;
        if(hit[k]){f=wl3_ui_panel_owner(wl3_local_faction(),7,k);if(wl3_ui_player_color(f,&c)){c.a=0.7f;args[0]=&c;wl3_ui_call(copy,"set_color",1,args);}}
        wl3_ui_active(copy,hit[k]);
    }
}
static void highlight_detour(void *self,bool selected,const MethodInfo *m) {
    if(!wl3_feature_active(&ui_inventory)){highlight_original(self,selected,m);return;}
    highlight_original(self,active()?false:selected,m);paint(self);
}
static void *create_detour(bool on,bool host,bool merchant,void *uid,bool options,const MethodInfo *m) {
    char plain[256],wire[280];void *encoded=uid,*result;uint32_t root=0;
    if(active()){wl3_ui_utf8(uid,plain,sizeof(plain));if(wl3_ui_inventory_encode(wl3_local_faction(),plain,wire,sizeof(wire)))encoded=wl3_string_new(wire);}
    if(encoded && encoded!=uid){root=wl3_gc_handle(encoded,0);if(!root)encoded=uid;}
    __try {result=create_original(on,host,merchant,encoded?encoded:uid,options,m);}
    __finally {if(root)wl3_gc_free(root);}
    return result;
}
static void repaint_panel(void *self) {
    void *array=wl3_ui_get(self,"displaySlots");size_t i,n=array?F(size_t,array,0x18):0;uint32_t root;
    if(n>512)return; /* Array header and element stride from dump/il2cpp.h. */
    root=array?wl3_gc_handle(array,0):0;if(!root)return;
    for(i=0;i<n;i++){void *slot=F(void *,array,0x20+i*sizeof(void *));if(slot)highlight_detour(slot,false,NULL);}
    wl3_gc_free(root);
}
static void event_detour(void *self,void *evt,const MethodInfo *m) {
    char wire[280];const char *uid=NULL;int f,i;bool on=false,options=false;
    if(!active()){event_original(self,evt,m);return;}
    wl3_ui_utf8(wl3_ui_get(evt,"UID"),wire,sizeof(wire));f=wl3_ui_inventory_decode(wire,&uid);i=index_of(f);
    if(i<0 || f==wl3_local_faction() || !wl3_player_present(f))return;
    wl3_ui_read(evt,"IsHighlighted",&on);wl3_ui_read(evt,"IsOptions",&options);
    strcpy_s(selected_uid[i],sizeof(selected_uid[i]),(on || options)?uid:"");
    wl3_ui_utf8(wl3_ui_get(wl3_ui_reference(f),"UniqueId"),selected_ref[i],sizeof(selected_ref[i]));
    repaint_panel(self);
}
static void rebuild_detour(void *self,const MethodInfo *m) {rebuild_original(self,m);if(active())repaint_panel(self);}
static void destroy_detour(void *self,const MethodInfo *m) {
    int i,k;for(i=0;i<256;i++)if(wl3_gc_target(visuals[i].slot)==self){
        for(k=0;k<2;k++)if(visuals[i].overlay[k])wl3_gc_free(visuals[i].overlay[k]);
        wl3_gc_free(visuals[i].slot);memset(&visuals[i],0,sizeof(visuals[i]));break;
    }
    destroy_original(self,m);
}
/* GENERATED_HOOKS */
static const unsigned char create_bytes[]={0x48,0x89,0x5c,0x24,0x08,0x48,0x89,0x6c,0x24,0x10,0x48,0x89,0x74,0x24,0x18,0x48,0x89,0x7c,0x24,0x20,0x41,0x56,0x48,0x83,0xec,0x20,0x80,0x3d,0x87,0x83,0x7c,0x02,0x00,0x49,0x8b,0xf9,0x41,0x0f,0xb6,0xf0};
static const unsigned char event_bytes[]={0x40,0x56,0x41,0x56,0x48,0x83,0xec,0x38,0x80,0x3d,0x83,0xd4,0x0b,0x03,0x00,0x4c,0x8b,0xf2};
static const unsigned char highlight_bytes[]={0x48,0x89,0x5c,0x24,0x08,0x48,0x89,0x74,0x24,0x10,0x57,0x48,0x83,0xec,0x30,0x80,0x3d,0x42,0x97,0x0d,0x03,0x00};
static const unsigned char rebuild_bytes[]={0x40,0x53,0x57,0x48,0x83,0xec,0x58,0x80,0x3d,0xa0,0xca,0x0b,0x03,0x00,0x48,0x8b,0xd9};
static const unsigned char destroy_bytes[]={0x48,0x89,0x5c,0x24,0x08,0x57,0x48,0x83,0xec,0x20,0x80,0x3d,0x1f,0xa7,0x0d,0x03,0x00};
static const wl3_hook hooks[]={
{{"GlobalEventInfo_InventoryHighlightMoved.Create",0x141E9D0,create_bytes,NULL,sizeof(create_bytes),NULL,0},5,(void *)create_detour,&create_original},
{{"PCInventoryPanel.OnInventoryHighlightMoved",0xB23DE0,event_bytes,NULL,sizeof(event_bytes),NULL,0},8,(void *)event_detour,&event_original},
{{"InventorySlot.SetSelectedByOtherPlayer",0xAAF2F0,highlight_bytes,NULL,sizeof(highlight_bytes),NULL,0},5,(void *)highlight_detour,&highlight_original},
{{"PCInventoryPanel.RebuildInventoryButtons",0xB247A0,rebuild_bytes,NULL,sizeof(rebuild_bytes),NULL,0},7,(void *)rebuild_detour,&rebuild_original},
{{"InventorySlot.OnDestroy",0xAAE310,destroy_bytes,NULL,sizeof(destroy_bytes),NULL,0},5,(void *)destroy_detour,&destroy_original}};
static const char *const deps[]={"ui_presentation"};
static wl3_feature ui_inventory={"ui_inventory",WL3_REQUIRES_3P|WL3_MANDATORY,NULL,0,hooks,WL3_COUNT(hooks),NULL,0,NULL,deps,WL3_COUNT(deps),0,0};
WL3_REGISTER(ui_inventory);

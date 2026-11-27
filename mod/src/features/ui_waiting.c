#include "ui_api.h"
#include "../game/netmsg.h"
#include "debug_harness_api.h"
#include <string.h>
static wl3_feature ui_waiting;
static unsigned masks[WL3_UI_WAIT_COUNT];
static struct {uint32_t text,original;} emitted[WL3_UI_WAIT_COUNT];
static struct {uint32_t label,original;int context;} bindings[24];
static Il2CppString *(*localize_original)(int,const MethodInfo *);
static void (*text_original)(void *,void *,const MethodInfo *);
static int refreshing;
static uint64_t update_ticks;
static unsigned save_history[32],save_history_count;
void wl3_ui_waiting_json(const wl3_harness_writer *w) {
    unsigned i,n=save_history_count<32?save_history_count:32;
    w->json("{\"updateTicks\":%llu,\"save\":%u,\"history\":[",(unsigned long long)update_ticks,masks[WL3_UI_WAIT_SAVE]);
    for(i=0;i<n;i++)w->json("%s%u",i?",":"",save_history[(save_history_count-n+i)%32]);w->json("]}");
}
static ULONGLONG next_save_broadcast;
static void broadcast_waiting(int c,unsigned mask) {
    unsigned char wire[5]={'U','W',1,(unsigned char)c,(unsigned char)mask};
    if(c!=WL3_UI_WAIT_COMBAT && wl3_local_faction()==0 && wl3_max_players()==3)(void)wl3_netmsg_broadcast_to_clients(0x7E70,wire,sizeof(wire),NULL);
}
static void receive_waiting(void *connection,const unsigned char *wire,size_t len) {
    int c;unsigned mask;
    if(!wl3_feature_active(&ui_waiting) || wl3_netmsg_sender_faction(connection)!=0 || !wl3_ui_wait_decode(wire,len,&c,&mask) ||
       c==WL3_UI_WAIT_COMBAT)return;
    wl3_ui_set_waiting(c,mask);
}
static bool (*save_update_original)(void *,const MethodInfo *);
static bool save_update_detour(void *self,const MethodInfo *m) {
    bool result=save_update_original(self,m);
    ++update_ticks;
    wl3_ui_poll_save_waiting();
    return result;
}
static void (*world_original)(void *,const MethodInfo *);
static void world_detour(void *self,const MethodInfo *m) {
    world_original(self,m);
    if(wl3_feature_active(&ui_waiting) && wl3_ui_distinct())wl3_ui_bind_waiting(WL3_UI_WAIT_TRAVEL,wl3_ui_get(self,"descriptionLabel"));
}
extern unsigned wl3_net_save_waiting_factions(void);
extern void wl3_net_set_waiting_faction_reader(int (*reader)(const void *));
unsigned wl3_ui_no_save_waiting(void) {return 0;}
void wl3_ui_no_waiting_reader(int (*reader)(const void *)) {(void)reader;}
#pragma comment(linker,"/alternatename:wl3_net_save_waiting_factions=wl3_ui_no_save_waiting")
#pragma comment(linker,"/alternatename:wl3_net_set_waiting_faction_reader=wl3_ui_no_waiting_reader")
static int post(void) {wl3_net_set_waiting_faction_reader(wl3_faction_for_connection);return wl3_netmsg_register(0x7E70,receive_waiting,WL3_NETMSG_HOST_TO_CLIENT);}
void wl3_ui_poll_save_waiting(void) {
    if(wl3_feature_active(&ui_waiting) && wl3_local_faction()==0) {
        wl3_ui_set_waiting(WL3_UI_WAIT_SAVE,wl3_net_save_waiting_factions());
        if(GetTickCount64()>=next_save_broadcast){next_save_broadcast=GetTickCount64()+500;broadcast_waiting(WL3_UI_WAIT_SAVE,masks[WL3_UI_WAIT_SAVE]);}
    }
}
static int valid(int c) {return c>=0 && c<WL3_UI_WAIT_COUNT;}
unsigned wl3_ui_get_waiting(int c) {return valid(c)?masks[c]:0;}
Il2CppString *wl3_ui_waiting_text(int c) {
    char names[3][256],out[800];const char *ptrs[3];int i;
    if(!valid(c) || !masks[c])return NULL;
    for(i=0;i<3;i++){wl3_ui_utf8(wl3_ui_display_name(i==2?232:i),names[i],sizeof(names[i]));ptrs[i]=names[i];}
    return wl3_ui_format_waiting(masks[c],ptrs,out,sizeof(out))?wl3_string_new(out):NULL;
}
static void release_binding(int i) {if(bindings[i].label)wl3_gc_free(bindings[i].label);if(bindings[i].original)wl3_gc_free(bindings[i].original);memset(&bindings[i],0,sizeof(bindings[i]));}
static void prune_bindings(void) {int i;for(i=0;i<24;i++)if(bindings[i].label && !wl3_ui_alive(wl3_gc_target(bindings[i].label)))release_binding(i);}
void wl3_ui_unbind_waiting(void *label) {int i;for(i=0;i<24;i++)if(wl3_gc_target(bindings[i].label)==label)release_binding(i);}
static void refresh(int i) {
    void *label=wl3_gc_target(bindings[i].label),*args[1];
    if(!wl3_ui_alive(label)){release_binding(i);return;}
    args[0]=wl3_ui_waiting_text(bindings[i].context);if(!args[0])args[0]=wl3_gc_target(bindings[i].original);
    ++refreshing;wl3_ui_call(label,"set_text",1,args);--refreshing;
}
/* The combat context binds with two players present too: it replaces no base text. */
int wl3_ui_bind_waiting(int c,void *label) {
    int i;if(!valid(c) || !label || !wl3_feature_active(&ui_waiting) || (c!=WL3_UI_WAIT_COMBAT && !wl3_ui_distinct()))return 0;
    prune_bindings();
    wl3_ui_unbind_waiting(label);
    for(i=0;i<24;i++)if(!bindings[i].label){void *original=wl3_ui_call(label,"get_text",0,NULL);bindings[i].label=wl3_gc_handle(label,0);bindings[i].original=original?wl3_gc_handle(original,0):0;bindings[i].context=c;refresh(i);return 1;}return 0;
}
void wl3_ui_set_waiting(int c,unsigned mask) {
    int i;if(!valid(c) || (mask&~7u))return;
    if(masks[c]==mask)return;masks[c]=mask;
    if(c==WL3_UI_WAIT_SAVE)save_history[save_history_count++%32]=mask;
    if(!wl3_feature_active(&ui_waiting))return;
    for(i=0;i<24;i++)if(bindings[i].label && bindings[i].context==c)refresh(i);
    broadcast_waiting(c,mask);
}
static int context_for(int id) {
    switch(id){case 2283:return WL3_UI_WAIT_TRANSITION;case 2659:case 2660:return WL3_UI_WAIT_SAVE;
    case 2497:return WL3_UI_WAIT_READY;case 2270:case 1010:return WL3_UI_WAIT_LOBBY;default:return -1;}
}
static Il2CppString *localize_detour(int id,const MethodInfo *m) {
    Il2CppString *base=localize_original(id,m),*replacement;int c=context_for(id);
    if(!valid(c) || !wl3_feature_active(&ui_waiting) || !wl3_ui_distinct())return base;
    if(id==1010)wl3_ui_set_waiting(c,1); /* WAIT_ON_HOST_LOBBY has an explicit host subject. */
    replacement=wl3_ui_waiting_text(c);if(!replacement)replacement=base;
    if(emitted[c].text)wl3_gc_free(emitted[c].text);if(emitted[c].original)wl3_gc_free(emitted[c].original);
    emitted[c].text=wl3_gc_handle((Il2CppObject *)replacement,0);emitted[c].original=base?wl3_gc_handle((Il2CppObject *)base,0):0;
    return replacement;
}
static void text_detour(void *self,void *value,const MethodInfo *m) {
    int c,i;if(!refreshing && wl3_feature_active(&ui_waiting)) {
        wl3_ui_unbind_waiting(self);
        for(c=0;c<WL3_UI_WAIT_COUNT;c++)if(value && wl3_gc_target(emitted[c].text)==value) {
            prune_bindings();
            for(i=0;i<24;i++)if(!bindings[i].label){void *base=wl3_gc_target(emitted[c].original);bindings[i].context=c;bindings[i].label=wl3_gc_handle(self,0);bindings[i].original=base?wl3_gc_handle(base,0):0;break;}break;
        }
    }
    text_original(self,value,m);
}
/* GENERATED_HOOKS */
static const unsigned char localize_bytes[]={0x40,0x53,0x48,0x83,0xec,0x20,0x80,0x3d,0x65,0xaf,0xd6,0x02,0x00,0x8b,0xd9,0x75,0x12,0x8b,0x0d,0xc9,0xf8,0x66,0x02,0xe8,0xd4,0x90,0x47,0xff,0xc6,0x05,0x4f,0xaf,0xd6,0x02,0x01,0x48,0x8b,0x0d,0x96,0xa8,0xda,0x02};
static const unsigned char text_bytes[]={0x48,0x89,0x5c,0x24,0x08,0x57,0x48,0x83,0xec,0x20,0x80,0xb9,0xc8,0x00,0x00,0x00,0x00,0x48,0x8b,0xfa,0x48,0x8b,0xd9,0x75,0x25,0x48,0x8b,0x89,0xc0,0x00,0x00,0x00,0x48,0x85,0xc9,0x74,0x19,0x48,0x85,0xd2};
static const unsigned char world_bytes[]={0x48,0x89,0x5c,0x24,0x10,0x57,0x48,0x83,0xec,0x20,0x80,0x3d,0xcf,0xdb,0xc4,0x02,0x00,0x48,0x8b,0xd9,0x75,0x12,0x8b,0x0d,0xe8,0x10,0x49,0x02,0xe8,0x5f,0xb2,0x35,0xff,0xc6,0x05,0xb8,0xdb,0xc4,0x02,0x01};
static const unsigned char save_update_bytes[]={0x48,0x89,0x5c,0x24,0x10,0x57,0x48,0x83,0xec,0x20,0x80,0x3d,0x54,0xf6,0x10,0x03,0x00,0x48,0x8b,0xd9,0x75,0x12,0x8b,0x0d,0x54,0xe0,0x99,0x02,0xe8,0xef,0x7e,0x87,0xff,0xc6,0x05,0x3d,0xf6,0x10,0x03,0x01};
static const wl3_hook hooks[]={
{{"SaveDataSenderManager.Update UI observer",0xA791E0,save_update_bytes,NULL,sizeof(save_update_bytes),NULL,0},5,(void *)save_update_detour,&save_update_original},
{{"GUIUtils.GetText_UI",0xE78000,localize_bytes,NULL,sizeof(localize_bytes),NULL,0},6,(void *)localize_detour,&localize_original},
{{"TMP_Text.set_text",0x12377B0,text_bytes,NULL,sizeof(text_bytes),NULL,0},5,(void *)text_detour,&text_original},
{{"WorldMapTransitionWindow.PopulateDisplayData",0xF95E70,world_bytes,NULL,sizeof(world_bytes),NULL,0},5,(void *)world_detour,&world_original}};
static const char *const deps[]={"ui_api","own_ready","netmsg_core","identity_rejoin"};
static wl3_feature ui_waiting={"ui_waiting",WL3_REQUIRES_3P|WL3_MANDATORY,NULL,0,hooks,WL3_COUNT(hooks),NULL,0,post,deps,WL3_COUNT(deps),0,0};
WL3_REGISTER(ui_waiting);

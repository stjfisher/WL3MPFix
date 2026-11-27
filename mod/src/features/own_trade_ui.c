#include "own_internal.h"
#include "ui_api.h"
#include <string.h>
static wl3_feature own_trade_ui;
static uint32_t window_root,panel_root,toggle_root;
static void (*refresh_original)(void *,const MethodInfo *);
static void (*dragstart_original)(void *,void *,const MethodInfo *),(*dragend_original)(void *,void *,const MethodInfo *);
static void (*clicked_original)(void *,void *,const MethodInfo *);
static float dropdown_scale[3];
static bool dropdown_known;
static bool active(void) {return wl3_feature_active(&own_trade_ui)&&wl3_player_faction_count()==3;}
static void *get(void *s,const char *f) {return wl3_ui_get(s,f);}
/* t58-squad-screen (field test 8 item 2). BasePartyWindow<PartyManagementEntry>.ShowDropdown (0xF02D00,
 * re/out/t58_win1.c:317) parents dropdownContainer to the clicked entry with worldPositionStays=false, positions it,
 * then parents it back to the window with worldPositionStays=true. Under our 0.72 squad-panel parent the entry's
 * world scale is 0.72 of the window's, so each click multiplied the menu's local scale by 0.72 (area x0.52) until
 * the Remove/Move/Retrain buttons were too small to hit. The scale is put back after every click; the position
 * (the pivot, kept in world space) is unchanged. Runtime UI only: nothing reaches the save or PlayerPrefs. */
static void dropdown_restore(void *self) {
    void *dc,*args[1];
    if(!dropdown_known || !self || wl3_gc_target(window_root)!=self)return;
    dc=get(self,"dropdownContainer");if(!dc)return;
    args[0]=dropdown_scale;own_call(dc,"set_localScale",1,args);
}
static void clicked_detour(void *self,void *entry,const MethodInfo *m) {
    clicked_original(self,entry,m);
    dropdown_restore(self); /* only the squad screen whose panels we scaled (window_root) */
}
static void restore_entry_scales(void *self) {
    void *prefab=get(self,"entryPrefab"),*t=wl3_ui_call(prefab,"get_transform",0,NULL),*v;
    void *list=get(self,"activeObjects");float scale[3];int i,n=own_count(list);
    if(!t || n<0 || n>16)return;
    v=wl3_ui_unbox(wl3_ui_call(t,"get_localScale",0,NULL));if(!v)return;
    memcpy(scale,v,sizeof(scale));
    /* ReleaseAllObjects reparents with world scale preserved; PopulateData
     * reparents with worldPositionStays=false. Under our .72 parent, each pool
     * reuse would multiply the entry's local scale by .72 again. */
    for(i=0;i<n;++i) {void *entry=own_item(list,i),*args[]={scale};
        t=wl3_ui_call(entry,"get_transform",0,NULL);if(t)own_call(t,"set_localScale",1,args);
    }
}
static void clone_ui(void *self) {
    void *source,*trans,*par,*copy,*args[1];bool no=false;
    if(wl3_gc_target(window_root)==self)return;
    if(window_root)wl3_gc_free(window_root);if(panel_root)wl3_gc_free(panel_root);if(toggle_root)wl3_gc_free(toggle_root);
    window_root=wl3_gc_handle(self,0);panel_root=toggle_root=0;
    /* t58: the menu's own scale, read before any click under the scaled panels. */
    {void *dc=get(self,"dropdownContainer"),*v=dc?wl3_ui_unbox(wl3_ui_call(dc,"get_localScale",0,NULL)):NULL;
     dropdown_known=v!=NULL;if(v)memcpy(dropdown_scale,v,sizeof(dropdown_scale));}
    source=get(self,"remoteSquadPanel");trans=wl3_ui_call(source,"get_transform",0,NULL);par=wl3_ui_call(trans,"get_parent",0,NULL);
    /* Fit three stacked party sections inside the original two-section area. */
    {float scale[3]={0.72f,0.72f,1.0f};void *a[]={scale};own_call(par,"set_localScale",1,a);}
    copy=wl3_ui_clone(source,par,"WL3ThirdPlayerParty",-330.0f);if(copy) {
        panel_root=wl3_gc_handle(copy,0);args[0]=get(source,"requestEntry");own_call(copy,"SetRequestFunction",1,args);
    }
    source=get(self,"remoteReadyToggle");trans=wl3_ui_call(source,"get_transform",0,NULL);par=wl3_ui_call(trans,"get_parent",0,NULL);
    copy=wl3_ui_clone(source,par,"WL3ThirdPlayerTradeAcceptance",-330.0f);if(copy) {toggle_root=wl3_gc_handle(copy,0);args[0]=&no;own_call(copy,"set_interactable",1,args);}
}
static void ready_panel(void *p,void *toggle,int f) {
    bool ready=wl3_own_trade_accepted(f);void *args[]={&ready};
    own_call(p,"SetReady",1,args);own_call(toggle,"SetIsOnWithoutNotify",1,args);wl3_ui_label(get(p,"ownerLabel"),f);
}
static void refresh_detour(void *self,const MethodInfo *m) {
    void *trade,*third,*list,*args[2],*game;int local=wl3_local_faction(),first=local==0?1:0,second=local==232?1:232,total;
    if(!active()) {
        if(wl3_gc_target(window_root)==self) {
            void *t=wl3_ui_call(get(self,"remoteSquadPanel"),"get_transform",0,NULL),*parent=wl3_ui_call(t,"get_parent",0,NULL);float scale[3]={1,1,1};void *a[]={scale};
            wl3_ui_active(wl3_gc_target(panel_root),0);wl3_ui_active(wl3_gc_target(toggle_root),0);own_call(parent,"set_localScale",1,a);
            dropdown_restore(self);
        }
        refresh_original(self,m);return;
    }
    clone_ui(self);third=wl3_gc_target(panel_root);
    {void *t=wl3_ui_call(get(self,"remoteSquadPanel"),"get_transform",0,NULL),*parent=wl3_ui_call(t,"get_parent",0,NULL);float scale[3]={0.72f,0.72f,1};void *a[]={scale};own_call(parent,"set_localScale",1,a);}
    wl3_ui_active(wl3_gc_target(toggle_root),1);
    wl3_own_trade_view(first);refresh_original(self,m);wl3_own_trade_view(-1);
    trade=get(self,"<partyMemberTrade>k__BackingField");game=own_game();if(!third || !trade || !game)return;
    list=wl3_own_trade_side(trade,second);total=own_count(OF(void *,game,0x78));if(!list)return;
    args[0]=list;args[1]=&total;own_call(third,"PopulateData",2,args);wl3_ui_active(third,1);
    wl3_ui_active(get(self,"remoteSquadPanel"),1);
    ready_panel(get(self,"localSquadPanel"),get(self,"localReadyToggle"),local);
    ready_panel(get(self,"remoteSquadPanel"),get(self,"remoteReadyToggle"),first);
    ready_panel(third,wl3_gc_target(toggle_root),second);
    restore_entry_scales(self);
    dropdown_restore(self);
}
/* The vanilla drag/drop API contains a single remote destination. The explicit
 * cycle action remains enabled on each selected character in all three sides. */
static void dragstart_detour(void *s,void *e,const MethodInfo *m) {if(!active())dragstart_original(s,e,m);}
static void dragend_detour(void *s,void *e,const MethodInfo *m) {if(!active())dragend_original(s,e,m);}
static const char *const deps[]={"own_trade","ui_api"};
static const unsigned char refresh_bytes[]={0x48,0x89,0x5c,0x24,0x10,0x57,0x48,0x83,0xec,0x20,0x80,0x3d,0xd5,0xd6,0xa,0x3,0x0,0x48,0x8b,0xd9,0x75,0x12,0x8b,0xd,0x10,0x1a,0x9d,0x2,0xe8,0xcf,0xd4,0x7b,0xff};
static const unsigned char dragstart_bytes[]={0x48,0x89,0x5c,0x24,0x8,0x48,0x89,0x74,0x24,0x10,0x57,0x48,0x83,0xec,0x20,0x80,0x3d,0xa4,0xea,0xa,0x3,0x0,0x48,0x8b,0xf2,0x48,0x8b,0xf9,0x75,0x12,0x8b,0xd,0xa0,0x2b,0x9d,0x2};
static const unsigned char dragend_bytes[]={0x48,0x89,0x5c,0x24,0x8,0x48,0x89,0x6c,0x24,0x10,0x48,0x89,0x74,0x24,0x18,0x57,0x48,0x83,0xec,0x30,0x80,0x3d,0x50,0xed,0xa,0x3,0x0,0x48,0x8b,0xfa,0x48,0x8b,0xe9};
/* PartyManagementWindow.OnEntryClicked 0xB32180 (re/out/t58_pmw1.c:271): push rbx; push rdi; sub rsp,38h = 7 stolen
 * bytes, no relative operand; the rest of the guard is the IL2CPP metadata-init prologue. Its only ShowDropdown call
 * (0xB322E5; the other caller is HireCompanionWindow) is where the menu shrank. */
static const unsigned char clicked_bytes[]={0x40,0x53,0x57,0x48,0x83,0xec,0x38,0x80,0x3d,0x62,0xf1,0x0a,0x03,0x00,0x48,0x8b,0xda,0x48,0x8b,0xf9,0x75,0x12,0x8b,0x0d,0x0c,0x32,0x9d,0x02,0xe8,0x4f,0xef,0x7b,0xff};
static const wl3_hook hooks[]={
{{"refresh",0xB33C00,refresh_bytes,NULL,sizeof(refresh_bytes),NULL,0},5,(void *)refresh_detour,&refresh_original},
{{"PartyManagementWindow.OnEntryClicked (t58 dropdown scale)",0xB32180,clicked_bytes,NULL,sizeof(clicked_bytes),NULL,0},7,(void *)clicked_detour,&clicked_original},
{{"dragstart",0xB32840,dragstart_bytes,NULL,sizeof(dragstart_bytes),NULL,0},5,(void *)dragstart_detour,&dragstart_original},
{{"dragend",0xB32590,dragend_bytes,NULL,sizeof(dragend_bytes),NULL,0},5,(void *)dragend_detour,&dragend_original}
};

static wl3_feature own_trade_ui={"own_trade_ui",WL3_REQUIRES_3P|WL3_MANDATORY,NULL,0,hooks,WL3_COUNT(hooks),NULL,0,NULL,deps,WL3_COUNT(deps),0,0};
WL3_REGISTER(own_trade_ui);

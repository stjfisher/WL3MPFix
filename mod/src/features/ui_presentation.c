#include "ui_api.h"
#include "debug_harness_api.h"
#include <string.h>
#include <stdio.h>
#include <stdlib.h>
#include <limits.h>

/* All hooks in this file are one mandatory transaction. Evidence and full byte
 * guards are generated below and indexed in agents/t10-ui/sites.tsv. */
static wl3_feature ui_presentation;
typedef void (*one_fn)(void *,const MethodInfo *);
typedef void (*two_fn)(void *,void *,const MethodInfo *);
static one_fn populate_original,enable_original,profile_refresh_original;
static two_fn registered_original,circle_original;
static wl3_ui_color *(*health_original)(wl3_ui_color *,void *,const MethodInfo *);
static void (*steam_original)(void *,uint64_t,const MethodInfo *);
static void (*banner_original)(void *,int,bool,const MethodInfo *);
static void *(*marker_original)(void *,void *,void *,void *,bool,wl3_ui_color *,bool,const MethodInfo *);
static void (*map_marker_original)(void *,void *,void *,void *,void *,bool,wl3_ui_color *,bool,const MethodInfo *);
static int creating;
static bool (*selected_original)(void *,const MethodInfo *);
static bool (*nonleader_original)(void *,const MethodInfo *);
static void *(*prefab_original)(void *,const MethodInfo *);
static bool (*npc_turn_original)(void *,const MethodInfo *);
static one_fn panel_destroy_original;
static two_fn chat_send_original,chat_serialize_original;
static __declspec(thread) int chat_owner=-1;
static one_fn world_update_original,world_cleanup_original,map_party_original;
static one_fn nameplate_original;
static void (*cursor_original)(void *,int,const MethodInfo *);
static void *(*legacy_name_original)(bool,const MethodInfo *);
static ULONGLONG next_labels;
static bool (*damage_flash_original)(void *,const MethodInfo *);
static uint32_t world_owner,world_markers[2];
static struct panel_pair {uint32_t original,clone,labels[2];int compact,shown;} **panels;
static int panel_count;
/* Stable allocations: managed callbacks can reenter while the pointer table grows. */
static struct panel_pair *new_pair(void) {
    struct panel_pair *p;struct panel_pair **grown;int i;
    for(i=0;i<panel_count;i++)if(!panels[i])break;
    p=(struct panel_pair *)calloc(1,sizeof(*p));if(!p)return NULL;
    if(i==panel_count){if(panel_count==INT_MAX){free(p);return NULL;}grown=(struct panel_pair **)realloc(panels,((size_t)panel_count+1)*sizeof(*panels));if(!grown){free(p);return NULL;}panels=grown;panel_count++;}
    panels[i]=p;return p;
}
static void forget_pair(struct panel_pair *p) {
    int i;for(i=0;i<panel_count;i++)if(panels[i]==p){panels[i]=NULL;break;}
    if(p->original)wl3_gc_free(p->original);if(p->clone)wl3_gc_free(p->clone);
    for(i=0;i<2;i++)if(p->labels[i])wl3_gc_free(p->labels[i]);free(p);
}
static int enabled(void) {return wl3_feature_active(&ui_presentation) && wl3_ui_distinct();}
static int faction(void *pc) {int f=-1;wl3_ui_read(pc,"faction",&f);return f;}
static int remotes(int out[2]) {unsigned mask=(wl3_player_present(0)?1u:0u)|(wl3_player_present(1)?2u:0u)|(wl3_player_present(232)?4u:0u);int local=wl3_local_faction();out[0]=wl3_ui_panel_owner(local,mask,0);out[1]=wl3_ui_panel_owner(local,mask,1);return out[0]>=0 && out[1]>=0?2:0;}
static void *parent(void *o) {return wl3_ui_call(wl3_ui_call(o,"get_transform",0,NULL),"get_parent",0,NULL);}
/* Hiding a copy runs Unity's OnDisable on its portraits, which cancels their queued indicator update for good. */
static void show_clone(struct panel_pair *p,void *clone,int on,const char *why) {
    static ULONGLONG window;static unsigned lines,dropped;
    int fs[2],state=on?2:1;ULONGLONG now;
    if(!clone)return;
    wl3_ui_active(clone,on);
    if(p->shown==state)return;
    p->shown=state;now=GetTickCount64();
    if(now-window>=60000){if(dropped)wl3_log("ui copied panel: %u show/hide lines suppressed",dropped);window=now;lines=dropped=0;}
    if(++lines>20){++dropped;return;}
    wl3_log("ui copied panel %s (%s): factions=%d present=%d/%d/%d remotes=%d distinct=%d local=%d registry=%d",on?"shown":"hidden",why,
            wl3_player_faction_count(),wl3_player_present(0),wl3_player_present(1),wl3_player_present(232),remotes(fs),wl3_ui_distinct(),wl3_local_faction(),panel_count);
}
static struct panel_pair *pair(void *o,int *which) {
    int i;for(i=0;i<panel_count;i++){
        if(!panels[i])continue;
        if(wl3_gc_target(panels[i]->original)==o){*which=0;return panels[i];}
        if(wl3_gc_target(panels[i]->clone)==o){*which=1;return panels[i];}
    }return NULL;
}
static void remove_copied_portraits(void *clone) {
    const char *containers[]={"activePortraitContainer","inactivePortraitContainer"};int k,i,n;void *t,*v,*child,*go,*args[1];bool off=false;
    for(k=0;k<2;k++){
        t=wl3_ui_get(clone,containers[k]);v=wl3_ui_unbox(wl3_ui_call(t,"get_childCount",0,NULL));n=v?*(int *)v:0;if(n>32)continue;
        for(i=0;i<n;i++){
            args[0]=&i;child=wl3_ui_call(t,"GetChild",1,args);go=wl3_ui_call(child,"get_gameObject",0,NULL);
            if(wl3_ui_component(go,"InXile.UI.WL3","PartyPortraitElement")){
                args[0]=&off;wl3_ui_call(go,"SetActive",1,args);args[0]=go;
                wl3_ui_invoke(wl3_method(wl3_class("UnityEngine","Object"),"Destroy",1),NULL,args);
            }
        }
    }
}
static void nameplate_detour(void *self,const MethodInfo *m) {
    void *t,*label,*args[1];int depth,i,which,fs[2],f=-1;bool host=false;
    nameplate_original(self,m);if(!enabled() || remotes(fs)!=2)return;
    t=wl3_ui_call(self,"get_transform",0,NULL);
    for(depth=0;t && depth<16;depth++,t=wl3_ui_call(t,"get_parent",0,NULL)) {
        for(i=0;i<panel_count;i++)if(panels[i])for(which=0;which<2;which++) {
            void *p=wl3_gc_target(which?panels[i]->clone:panels[i]->original);
            if(p && wl3_ui_call(p,"get_transform",0,NULL)==t){f=fs[which];goto found;}
        }
    }
found:
    if(f<0){wl3_ui_read(self,"isHostPlayer",&host);f=host?0:1;}
    label=wl3_ui_get(self,"label");wl3_ui_label(label,f);
    if(depth<16 && t){args[0]=wl3_string_new(wl3_ui_short_label(f));wl3_ui_call(label,"set_text",1,args);}
}
static void badge_labels(void *panel,int f) {
    const char *namespaces[]={"TMPro","UnityEngine.UI"},*types[]={"TMP_Text","Text"};
    void *go=wl3_ui_call(panel,"get_gameObject",0,NULL),*portraits=wl3_ui_get(panel,"activePortraits");int kind;
    for(kind=0;kind<2;kind++) {
        void *array=wl3_ui_components(go,namespaces[kind],types[kind]);uint32_t root=array?wl3_gc_handle(array,0):0;
        size_t i,total=array?*(size_t *)((char *)array+0x18):0;
        if(root && total<=128)for(i=0;i<total;i++){
            void *label=*(void **)((char *)array+0x20+i*sizeof(void *)),*args[1];char text[128];int j,character_name=0;
            wl3_ui_utf8(wl3_ui_call(label,"get_text",0,NULL),text,sizeof(text));
            if(strcmp(text,"P2") && strcmp(text,"P1") && strcmp(text,"P3"))continue;
            for(j=0;j<wl3_ui_count(portraits);j++)if(wl3_ui_get(wl3_ui_item(portraits,j),"nameLabel")==label)character_name=1;
            if(character_name)continue;
            args[0]=wl3_string_new(wl3_ui_short_label(f));wl3_ui_call(label,"set_text",1,args);
            {wl3_ui_color c;if(wl3_ui_player_color(f,&c)){args[0]=&c;wl3_ui_call(label,"set_color",1,args);}}
        }
        if(root)wl3_gc_free(root);
    }
}
static void fill(void *o,int f,struct panel_pair *p,int which) {
    void *party=wl3_ui_get(wl3_ui_singleton("","Game"),"remoteParty"),*pc,*args[2],*portraits;
    int i,count=0,n=wl3_ui_count(party),prev=wl3_ui_count(wl3_ui_get(o,"activePortraits"));
    if(n>6 || prev>6)return;
    for(i=0;i<n;i++){pc=wl3_ui_item(party,i);if(!wl3_ui_panel_accepts(f,faction(pc)))continue;args[0]=pc;args[1]=&count;wl3_ui_call(o,"AddPCByIndex",2,args);count++;}
    args[0]=&prev;args[1]=&count;wl3_ui_call(o,"ReleaseUnusedPortraitElements",2,args);
    if(!p->compact && !p->labels[which]){
        void *label,*copy,*t;portraits=wl3_ui_get(o,"activePortraits");
        label=count?wl3_ui_get(wl3_ui_item(portraits,0),"nameLabel"):NULL;
        if(!label){void *buddy=wl3_gc_target(which?p->original:p->clone);portraits=wl3_ui_get(buddy,"activePortraits");if(wl3_ui_count(portraits)>0)label=wl3_ui_get(wl3_ui_item(portraits,0),"nameLabel");}
        t=wl3_ui_call(o,"get_transform",0,NULL);
        copy=wl3_ui_clone(label,t,"WL3_PlayerSquadName",36.0f);
        if(copy)p->labels[which]=wl3_gc_handle(copy,0);
    }
    if(p->labels[which]){void *label=wl3_gc_target(p->labels[which]);wl3_ui_label(label,f);wl3_ui_active(label,1);}
    {void *go=wl3_ui_call(o,"get_gameObject",0,NULL),*array=wl3_ui_components(go,"InXile.UI.WL3","PlayerNameplate");
     uint32_t root=array?wl3_gc_handle(array,0):0;size_t k,plate_count=array?*(size_t *)((char *)array+0x18):0;
     if(root && plate_count<=16)for(k=0;k<plate_count;k++){void *plate=*(void **)((char *)array+0x20+k*sizeof(void *));if(plate)nameplate_detour(plate,NULL);}
     if(root)wl3_gc_free(root);}
    badge_labels(o,f);
}
static void populate_detour(void *self,const MethodInfo *m) {
    struct panel_pair *p;int which=0,fs[2],i;
    if(creating)return;
    p=pair(self,&which);
    if(!enabled() || remotes(fs)!=2){
        if(p && which==1){show_clone(p,self,0,"copy repopulated");return;}
        if(p){show_clone(p,wl3_gc_target(p->clone),0,"original repopulated");for(i=0;i<2;i++)wl3_ui_active(wl3_gc_target(p->labels[i]),0);}
        populate_original(self,m);return;
    }
    if(!p){
        void *v;
        p=new_pair();if(!p){wl3_log("ui panel registry allocation failed");populate_original(self,m);return;}
        p->original=wl3_gc_handle(self,0);if(!p->original){forget_pair(p);return;}
        v=wl3_ui_unbox(wl3_ui_call(self,"IsInHUD",0,NULL));p->compact=v && !*(bool *)v;
        creating=1;
        {void *clone=wl3_ui_clone(self,parent(self),"WL3_SecondRemoteParty",p->compact?80.0f:-150.0f);if(clone){
            int id=-1,parent_id=-1;void *args[]={&parent_id};p->clone=wl3_gc_handle(clone,0);
            remove_copied_portraits(clone);
            /* canvasID is public/serialized: a raw clone inherits the source's
             * hierarchy ID. Assign a fresh child ID before any canvas callback. */
            wl3_ui_read(self,"canvasID",&parent_id);wl3_ui_write_value(clone,"canvasID",&id);
            wl3_ui_call(clone,"Init",1,args);
            wl3_ui_invoke(wl3_method(wl3_class("InXile.UI.WL3","PartyPortraitPanel"),"OnCanvasEnable",0),clone,NULL);
        }}
        creating=0;
        if(!p->clone){wl3_log("ui could not clone remote panel");forget_pair(p);populate_original(self,m);return;}
        wl3_log("ui cloned remote panels local=%d owners=%d,%d compact=%d registry=%d",wl3_local_faction(),fs[0],fs[1],p->compact,panel_count);
    }
    fill(self,fs[which],p,which);
    if(!which){void *clone=wl3_gc_target(p->clone);fill(clone,fs[1],p,1);show_clone(p,clone,1,"populated");if(!p->labels[0])fill(self,fs[0],p,0);}
}
static void enable_detour(void *self,const MethodInfo *m) {
    int which=0;struct panel_pair *p=pair(self,&which);
    /* A cloned world-map panel must not replace BaseHUD's primary reference. */
    if(creating)return;
    if(p && which==1){wl3_ui_invoke(wl3_method(wl3_class("InXile.UI.WL3","PartyPortraitPanel"),"OnCanvasEnable",0),self,NULL);populate_detour(self,NULL);return;}
    enable_original(self,m);
}
static void registered_detour(void *self,void *evt,const MethodInfo *m) {
    int which=0,fs[2];struct panel_pair *p;
    if(!enabled()){registered_original(self,evt,m);return;}
    p=pair(self,&which);
    if(!p){populate_detour(self,NULL);return;}
    if(remotes(fs)==2 && faction(wl3_ui_get(evt,"<PC>k__BackingField"))==fs[which])registered_original(self,evt,m);
}
static wl3_ui_color *health_detour(wl3_ui_color *out,void *mob,const MethodInfo *m) {
    if(enabled() && wl3_ui_health_color(faction(mob),out))return out;
    return health_original(out,mob,m);
}
static void circle_detour(void *pc,void *decal,const MethodInfo *m) {
    wl3_ui_color c;void *args[]={decal,&c};
    if(enabled() && wl3_ui_player_color(faction(pc),&c)){wl3_ui_call(pc,"DoColorizeProjectionRenderer",2,args);return;}
    circle_original(pc,decal,m);
}
static void cursor_detour(void *self,int cursor,const MethodInfo *m) {
    wl3_ui_color c;cursor_original(self,cursor,m);
    if(enabled() && cursor==0 && wl3_ui_player_color(faction(wl3_ui_get(self,"targetable")),&c)){
        wl3_ui_write_value(self,"rimColor",&c);wl3_ui_call(self,"SetRimColorForRequiresMP",0,NULL);
    }
}
static bool damage_flash_detour(void *self,const MethodInfo *m) {
    int state=-1;bool result;
    if(!enabled())return damage_flash_original(self,m);
    wl3_ui_read(self,"<>1__state",&state);result=damage_flash_original(self,m);
    if(state==0 && result){
        void *mob=wl3_ui_get(self,"<>4__this"),*hostile=wl3_ui_unbox(wl3_ui_call(mob,"HatesParty",0,NULL));wl3_ui_color c;
        /* The first interpolation uses timePassed=0 (original material). Replace
         * the stored friendly endpoint before the first visible flash frame. */
        if(hostile && !*(bool *)hostile && wl3_ui_player_color(faction(mob),&c)){
            c.r*=75.0f;c.g*=75.0f;c.b*=75.0f;c.a*=75.0f;
            wl3_ui_write_value(self,"<rimColorNew>5__5",&c);
        }
    }
    return result;
}
static void *marker_detour(void *self,void *go,void *sprite,void *name,bool grey,wl3_ui_color *color,bool selectable,const MethodInfo *m) {
    wl3_ui_color c;void *pc;
    if(enabled() && (pc=wl3_ui_component(go,"","Mob"))!=NULL && wl3_ui_player_color(faction(pc),&c))color=&c;
    return marker_original(self,go,sprite,name,grey,color,selectable,m);
}
static void map_marker_detour(void *self,void *go,void *sprite,void *name,void *list,bool grey,wl3_ui_color *color,bool selectable,const MethodInfo *m) {
    wl3_ui_color c;void *pc;
    if(enabled() && (pc=wl3_ui_component(go,"","Mob"))!=NULL && wl3_ui_player_color(faction(pc),&c))color=&c;
    map_marker_original(self,go,sprite,name,list,grey,color,selectable,m);
}
static void steam_detour(void *self,uint64_t id,const MethodInfo *m) {
    void *profile=NULL,*user;uint64_t actual=0;
    steam_original(self,id,m);
    if(!wl3_feature_active(&ui_presentation))return;
    wl3_static_get(wl3_class("InXile.UI.WL3","PlayerProfileHandle"),"RemotePlayerProfile",&profile);
    user=wl3_ui_get(profile,"representedUser");wl3_ui_read(user,"<SteamUserID>k__BackingField",&actual);
    if(actual==id)wl3_ui_capture_profile(id,profile);
}
static void banner_detour(void *self,int f,bool hates,const MethodInfo *m) {
    banner_original(self,f,hates,m);
    if(enabled() && wl3_is_player_faction(f))wl3_ui_label(wl3_ui_get(self,"currentCombatantLabel"),f);
}
static void *legacy_name_detour(bool local,const MethodInfo *m) {
    int fs[2];void *name;
    if(enabled() && remotes(fs)==2){name=wl3_ui_display_name(local?wl3_local_faction():fs[0]);if(name)return name;}
    return legacy_name_original(local,m);
}
/* CombatTurnStartedElement.RefreshBannerData (0xF546F0) also tints backgroundSprite:
 * local -> localPartyHealthBarColor, faction<2 -> remotePartyHealthBarColor, any
 * other faction -> neutral/hostile NPC colour (re/out/t20_cursor.c 1853-2006). With
 * three players that gave host's turn green on the guests, A's own turn blue and
 * B's turn the neutral-NPC colour. t20: paint it with the owner's stable colour. */
static void profile_refresh_detour(void *self,const MethodInfo *m) {
    int f=-1;profile_refresh_original(self,m);if(!enabled())return;wl3_ui_read(self,"currentFaction",&f);
    if(enabled() && wl3_is_player_faction(f)){
        wl3_ui_color c;void *bg=wl3_ui_get(self,"backgroundSprite"),*args[1];
        wl3_ui_label(wl3_ui_get(self,"currentCombatantLabel"),f);
        if(bg && wl3_ui_health_color(f,&c)){args[0]=&c;wl3_ui_call(bg,"set_color",1,args);}
    }
}
/* t20: the other player's combat cursor. CombatPathManager.OnCombatMovementIndicatorChanged
 * (0x10ABCB0) shows CombatMovementIndicator's prefab "multiplayer" parts through
 * ShowMultiplayerIndicator (0x10A7A90). Their identity colour is baked into assets: the
 * visible square is decal M_UIDecal_GridSquareFill_OutlinedGreen (HDR _EmissionColor
 * 19.58,52.20,0.25) and "Square - VFX Grid Destination Green - CenterDetail" has
 * _TintColor = remotePartyColor RGB (live probe testdata/runs/20261009-175008-613329).
 * The event has no sender (Position, Shape, IsShown), but only the player whose combat
 * turn it is can preview a path and the receiver ignores it on its own turn, so the
 * owner is the zone's current player faction. Only green-dominant inputs are re-tinted;
 * blue destination parts stay. Guest A (and any unknown/vanilla case) gets the asset
 * value back, so its cursor looks exactly as in two-player co-op. Shared materials are
 * never modified:
 *  - renderers get a MaterialPropertyBlock;
 *  - instanced-pipeline decals (renderPipeline 0) are drawn by InstancedDecalBatch from
 *    inXileDecal.emissionColorCached (UpdatePropertyBlock 0x10FD900 reads +0x18C). The
 *    batch re-reads its decals only when dirty, and AddDecal (0x10FD1A0) re-caches from
 *    the material and marks it dirty. So a changed decal is re-registered through its
 *    own OnDisable/OnEnable and the cache is then overwritten;
 *  - other decals use the game's own per-decal material property (as selection circles). */
static void (*mp_indicator_original)(void *,int,const MethodInfo *);
static const MethodInfo *mat_has,*mat_get,*block_set,*block_ctor,*decal_set,*get_block,*set_block,*shared_mat,*set_enabled,*active_enabled;
static uint32_t block_root,painted_indicator;
static int painted_owner=-2;
static void target_color(const float *orig,int owner,int hdr,float *out) {
    wl3_ui_color p;
    if(owner<0 || owner==1 || !wl3_ui_player_color(owner,&p)){wl3_ui_indicator_tint(orig,NULL,hdr,out);return;}
    wl3_ui_indicator_tint(orig,&p.r,hdr,out);
}
static int material_color(void *mat,const char *prop,float *out) {
    void *args[1],*v;
    if(!mat)return 0;args[0]=wl3_string_new(prop);
    if(!args[0] || !(v=wl3_ui_unbox(wl3_ui_invoke(mat_has,mat,args))) || !*(bool *)v)return 0;
    v=wl3_ui_unbox(wl3_ui_invoke(mat_get,mat,args));if(!v)return 0;
    memcpy(out,v,4*sizeof(float));return 1;
}
static int paint_decal(void *decal,int owner) {
    float orig[4],cur[4],out[4];int pipeline=-1;bool off=false,on=true;void *args[2],*v;
    v=wl3_ui_unbox(wl3_ui_invoke(active_enabled,decal,NULL));if(!v || !*(bool *)v)return 0; /* re-cached on its next OnEnable */
    if(!material_color(wl3_ui_get(decal,"Material"),"_EmissionColor",orig) || !wl3_ui_indicator_greenish(orig))return 0;
    if(!wl3_ui_read(decal,"renderPipeline",&pipeline))return 0;
    /* Pipeline 0: raw HDR vector (screen-calibrated, ui_logic.c). Otherwise Material.SetColor. */
    target_color(orig,owner,pipeline==0,out);
    if(pipeline!=0){args[0]=wl3_string_new("_EmissionColor");args[1]=out;return args[0] && wl3_ui_invoke_checked(decal_set,decal,args,NULL);}
    if(!wl3_ui_read(decal,"emissionColorCached",cur))return 0;
    if(!memcmp(cur,out,sizeof(cur)))return 1;
    args[0]=&off;if(!wl3_ui_invoke_checked(set_enabled,decal,args,NULL))return 0;
    args[0]=&on;if(!wl3_ui_invoke_checked(set_enabled,decal,args,NULL))return 0;
    return wl3_ui_write_value(decal,"emissionColorCached",out);
}
static int paint_renderer(void *renderer,int owner) {
    static const char *const props[]={"_TintColor","_Color"};
    void *block=wl3_gc_target(block_root),*mat=wl3_ui_invoke(shared_mat,renderer,NULL),*args[2];size_t k;int painted=0;float orig[4],out[4];
    for(k=0;block && mat && k<sizeof(props)/sizeof(props[0]);k++){
        if(!material_color(mat,props[k],orig) || !wl3_ui_indicator_greenish(orig))continue;
        target_color(orig,owner,0,out); /* MaterialPropertyBlock.SetColor takes sRGB like Material.GetColor returns */
        args[0]=block;if(!wl3_ui_invoke_checked(get_block,renderer,args,NULL))continue;
        args[0]=wl3_string_new(props[k]);args[1]=out;if(!args[0] || !wl3_ui_invoke_checked(block_set,block,args,NULL))continue;
        args[0]=block;if(wl3_ui_invoke_checked(set_block,renderer,args,NULL))painted++;
    }
    return painted;
}
static int paint_parts(void *go,int owner,int renderers) {
    void *array;uint32_t root;size_t i,n;int painted=0;
    if(!go)return 0;
    array=wl3_ui_components(go,"Decals","inXileDecal");root=array?wl3_gc_handle(array,0):0;n=array?*(size_t *)((char *)array+0x18):0;
    for(i=0;root && i<n && i<64;i++){void *d=*(void **)((char *)array+0x20+i*sizeof(void *));if(d)painted+=paint_decal(d,owner);}
    if(root)wl3_gc_free(root);
    if(!renderers)return painted;
    array=wl3_ui_components(go,"UnityEngine","Renderer");root=array?wl3_gc_handle(array,0):0;n=array?*(size_t *)((char *)array+0x18):0;
    for(i=0;root && i<n && i<64;i++){void *r=*(void **)((char *)array+0x20+i*sizeof(void *));if(r)painted+=paint_renderer(r,owner);}
    if(root)wl3_gc_free(root);
    return painted;
}
int wl3_ui_paint_indicator(void *go,int owner) {return wl3_feature_active(&ui_presentation) && block_root?paint_parts(go,owner,1):0;}
int wl3_ui_paint_indicator_decals(void *go,int owner) {return wl3_feature_active(&ui_presentation)?paint_parts(go,owner,0):0;}
static int turn_owner(void) {
    void *pc=wl3_ui_get(wl3_ui_singleton("","InputManager"),"currentSelectedPc"),*zone=wl3_ui_get(pc,"combatZone"),*zones;
    int selected=-1,fs[16],i,n;
    if(zone)wl3_ui_read(zone,"currentFaction",&selected);
    zones=wl3_ui_get(wl3_ui_singleton("","CombatManager"),"combatZones");n=wl3_ui_count(zones);if(n>16)n=0;
    for(i=0;i<n;i++){fs[i]=-1;wl3_ui_read(wl3_ui_item(zones,i),"currentFaction",&fs[i]);}
    return wl3_ui_indicator_owner(wl3_local_faction(),selected,fs,n);
}
/* Decals are checked on every show (OnEnable re-caches the asset colour); renderer
 * property blocks persist, so they and the rarely used 5x5 squares only on a change. */
static void paint_indicator(void *self,int owner,int full) {
    void *big=wl3_ui_get(self,"big5x5SquareMultilayer"),*squares=wl3_ui_get(self,"squares5x5Multiplayer");int painted;size_t i,n;
    painted=paint_parts(wl3_ui_get(self,"multiplayer"),owner,full)+paint_parts(wl3_ui_call(big,"get_gameObject",0,NULL),owner,full);
    if(!full)return;
    n=squares?*(size_t *)((char *)squares+0x18):0;
    for(i=0;i<n && i<64;i++)painted+=paint_parts(wl3_ui_call(*(void **)((char *)squares+0x20+i*sizeof(void *)),"get_gameObject",0,NULL),owner,1);
    if(painted_indicator)wl3_gc_free(painted_indicator);
    painted_indicator=wl3_gc_handle(self,0);painted_owner=owner;
    wl3_log("ui movement indicator owner=%d local=%d parts=%d",owner,wl3_local_faction(),painted);
}
static void mp_indicator_detour(void *self,int shape,const MethodInfo *m) {
    int owner,same;
    mp_indicator_original(self,shape,m);
    same=painted_owner!=-2 && wl3_gc_target(painted_indicator)==self;
    if(!enabled()){
        /* Fewer than three present: give the asset look back once, then stay vanilla. */
        if(same){paint_indicator(self,-1,1);painted_owner=-2;}
        return;
    }
    owner=turn_owner();
    if(owner<0){if(!same)return;owner=painted_owner;} /* turn boundary: keep the last owner */
    paint_indicator(self,owner,!same || owner!=painted_owner);
}
static int post(void) {
    void *block;
    mat_has=wl3_ui_method_rva(wl3_class("UnityEngine","Material"),"HasProperty",0x22A51E0);
    mat_get=wl3_ui_method_rva(wl3_class("UnityEngine","Material"),"GetColor",0x22A40E0);
    block_set=wl3_ui_method_rva(wl3_class("UnityEngine","MaterialPropertyBlock"),"SetColor",0x22A2C30);
    block_ctor=wl3_ui_method_rva(wl3_class("UnityEngine","MaterialPropertyBlock"),".ctor",0x22A3480);
    decal_set=wl3_ui_method_rva(wl3_class("Decals","inXileDecal"),"SetMaterialProperty",0x1109EC0);
    get_block=wl3_ui_method_rva(wl3_class("UnityEngine","Renderer"),"GetPropertyBlock",0x2556950);
    set_block=wl3_ui_method_rva(wl3_class("UnityEngine","Renderer"),"SetPropertyBlock",0x2556B10);
    shared_mat=wl3_ui_method_rva(wl3_class("UnityEngine","Renderer"),"get_sharedMaterial",0x25569E0);
    set_enabled=wl3_ui_method_rva(wl3_class("UnityEngine","Behaviour"),"set_enabled",0x23DF740);
    active_enabled=wl3_ui_method_rva(wl3_class("UnityEngine","Behaviour"),"get_isActiveAndEnabled",0x23DF700);
    if(!mat_has || !mat_get || !block_set || !block_ctor || !decal_set || !get_block || !set_block || !shared_mat || !set_enabled || !active_enabled){wl3_log("ui_presentation indicator methods unresolved");return 0;}
    block=wl3_object_new(wl3_class("UnityEngine","MaterialPropertyBlock"));
    if(!block || !wl3_ui_invoke_checked(block_ctor,block,NULL,NULL) || !(block_root=wl3_gc_handle(block,0))){wl3_log("ui_presentation property block unavailable");return 0;}
    return 1;
}
static bool selected_detour(void *self,const MethodInfo *m) {
    bool result=selected_original(self,m);
    if(enabled()) {
        void *manager=wl3_ui_get(self,"<>4__this"),*pc=wl3_ui_get(manager,"otherPlayerSelectedPc");
        int f=faction(pc);
        if(wl3_is_player_faction(f) && f!=wl3_local_faction()) {
            void *old=wl3_ui_selected_pc(f);
            if(old!=pc){wl3_ui_set_selected_pc(f,pc);if(old)wl3_ui_call(old,"RefreshSelectionCircle",0,NULL);wl3_ui_call(pc,"RefreshSelectionCircle",0,NULL);}
        }
    }
    return result;
}
static bool nonleader_detour(void *pc,const MethodInfo *m) {
    void *manager,*old,*selected;uint32_t root;bool result;int f;
    if(!enabled() || (f=faction(pc))==wl3_local_faction() || !wl3_is_player_faction(f))return nonleader_original(pc,m);
    manager=wl3_ui_singleton("","InputManager");if(!manager)return nonleader_original(pc,m);
    old=wl3_ui_get(manager,"otherPlayerSelectedPc");root=old?wl3_gc_handle(old,0):0;
    if(old && !root)return nonleader_original(pc,m);
    selected=wl3_ui_selected_pc(f);wl3_ui_store(manager,"otherPlayerSelectedPc",selected);
    __try {result=nonleader_original(pc,m);}
    __finally {wl3_ui_store(manager,"otherPlayerSelectedPc",wl3_gc_target(root));if(root)wl3_gc_free(root);}
    return result;
}
static void *prefab_detour(void *pc,const MethodInfo *m) {
    void *manager,*old,*selected,*result;uint32_t root;int f;
    if(!enabled() || (f=faction(pc))==wl3_local_faction() || !wl3_is_player_faction(f))return prefab_original(pc,m);
    manager=wl3_ui_singleton("","InputManager");if(!manager)return prefab_original(pc,m);
    old=wl3_ui_get(manager,"otherPlayerSelectedPc");root=old?wl3_gc_handle(old,0):0;
    if(old && !root)return prefab_original(pc,m);
    selected=wl3_ui_selected_pc(f);wl3_ui_store(manager,"otherPlayerSelectedPc",selected);
    __try {result=prefab_original(pc,m);}
    __finally {wl3_ui_store(manager,"otherPlayerSelectedPc",wl3_gc_target(root));if(root)wl3_gc_free(root);}
    return result;
}
static bool npc_turn_detour(void *self,const MethodInfo *m) {
    bool result=npc_turn_original(self,m);int f=-1;
    if(wl3_feature_active(&ui_presentation) && result){
        void *pc=wl3_ui_get(wl3_ui_singleton("","InputManager"),"currentSelectedPc");
        wl3_ui_read(wl3_ui_get(pc,"combatZone"),"currentFaction",&f);
        if(wl3_is_player_faction(f))return false;
    }
    return result;
}
static void panel_destroy_detour(void *self,const MethodInfo *m) {
    int which=0;struct panel_pair *p=pair(self,&which);
    if(p){
        if(which){if(p->clone)wl3_gc_free(p->clone);p->clone=0;}
        else {
            void *go=wl3_ui_call(wl3_gc_target(p->clone),"get_gameObject",0,NULL),*args[]={go};
            if(go)wl3_ui_invoke(wl3_method(wl3_class("UnityEngine","Object"),"Destroy",1),NULL,args);
            forget_pair(p);
        }
    }
    panel_destroy_original(self,m);
}
static void chat_send_detour(void *self,void *message,const MethodInfo *m) {
    int old=chat_owner;if(enabled())chat_owner=wl3_local_faction();
    __try {chat_send_original(self,message,m);}
    __finally {chat_owner=old;}
}
static void chat_serialize_detour(void *self,void *writer,const MethodInfo *m) {
    void *old,*name;uint32_t root;char text[512],tagged[544];
    if(!enabled() || !wl3_is_player_faction(chat_owner)){chat_serialize_original(self,writer,m);return;}
    old=wl3_ui_get(self,"sender");root=old?wl3_gc_handle(old,0):0;if(old && !root){chat_serialize_original(self,writer,m);return;}
    wl3_ui_utf8(old,text,sizeof(text));
    if(!text[0])wl3_ui_utf8(wl3_ui_display_name(chat_owner),text,sizeof(text));
    _snprintf_s(tagged,sizeof(tagged),_TRUNCATE,"[%s] %s",wl3_ui_short_label(chat_owner),text);
    name=wl3_string_new(tagged);if(name)wl3_ui_store(self,"sender",name);
    __try {chat_serialize_original(self,writer,m);}
    __finally {wl3_ui_store(self,"sender",wl3_gc_target(root));if(root)wl3_gc_free(root);}
}
static int in_world(void) {void *v=wl3_ui_unbox(wl3_ui_call(wl3_ui_singleton("","Game"),"IsInWorldMap",0,NULL));return v && *(bool *)v;}
static void offset_marker(void *copy,void *source,float dx) {
    void *t=wl3_ui_call(copy,"get_transform",0,NULL),*st=wl3_ui_call(source,"get_transform",0,NULL);
    void *v=wl3_ui_unbox(wl3_ui_call(st,"get_anchoredPosition",0,NULL)),*args[1];float pos[2];
    if(!v)return;memcpy(pos,v,sizeof(pos));pos[0]+=dx;args[0]=pos;wl3_ui_call(t,"set_anchoredPosition",1,args);
}
static void world_update_detour(void *self,const MethodInfo *m) {
    void *source,*copy,*args[4],*sprite,*linked;int fs[2],i;wl3_ui_color c;
    world_update_original(self,m);
    if(enabled() && GetTickCount64()>=next_labels && remotes(fs)==2){
        int p,k;next_labels=GetTickCount64()+500;
        for(p=0;p<panel_count;p++)if(panels[p])for(k=0;k<2;k++){
            void *label=wl3_gc_target(panels[p]->labels[k]),*panel=wl3_gc_target(k?panels[p]->clone:panels[p]->original);
            if(label)wl3_ui_label(label,fs[k]);if(panel)badge_labels(panel,fs[k]);
        }
    }
    if(!enabled() || !in_world() || remotes(fs)!=2) {
        for(i=0;i<2;i++)if(world_markers[i])wl3_ui_active(wl3_gc_target(world_markers[i]),0);
        return;
    }
    source=wl3_ui_get(self,"worldMapPartyMarker");if(!source)return;
    if(world_owner && wl3_gc_target(world_owner)!=self)return;
    if(!world_owner)world_owner=wl3_gc_handle(self,0);
    sprite=wl3_ui_get(self,"remotePartyMemberSprite");linked=wl3_ui_get(source,"linkedObject");
    for(i=0;i<2;i++) {
        if(!world_markers[i]){copy=wl3_ui_clone(source,parent(source),"WL3_RemoteWorldSquad",0);if(copy)world_markers[i]=wl3_gc_handle(copy,0);}
        copy=wl3_gc_target(world_markers[i]);if(!copy || !wl3_ui_player_color(fs[i],&c))continue;
        args[0]=sprite;args[1]=wl3_ui_display_name(fs[i]);args[2]=linked;args[3]=&c;
        wl3_ui_call(copy,"PopulateData",4,args);offset_marker(copy,source,i?24.0f:-24.0f);wl3_ui_active(copy,1);
    }
}
static void world_cleanup_detour(void *self,const MethodInfo *m) {
    int i;
    if(wl3_gc_target(world_owner)==self) {
        for(i=0;i<2;i++)if(world_markers[i]) {
            void *go=wl3_ui_call(wl3_gc_target(world_markers[i]),"get_gameObject",0,NULL),*args[]={go};
            if(go)wl3_ui_invoke(wl3_method(wl3_class("UnityEngine","Object"),"Destroy",1),NULL,args);
            wl3_gc_free(world_markers[i]);world_markers[i]=0;
        }
        wl3_gc_free(world_owner);world_owner=0;
    }
    world_cleanup_original(self,m);
}
static void map_party_detour(void *self,const MethodInfo *m) {
    int fs[2],i;void *go,*list,*sprite,*objects;wl3_ui_color c;
    map_party_original(self,m);if(!enabled() || !in_world() || remotes(fs)!=2)return;
    go=wl3_ui_call(wl3_ui_singleton("","WorldMapManager"),"GetPlayerMarker",0,NULL);
    if(!go)return;list=wl3_ui_get(self,"characterList");sprite=wl3_ui_get(self,"remotePartyMemberSprite");
    for(i=0;i<2;i++)if(wl3_ui_player_color(fs[i],&c)) {
        void *marker;int n;
        map_marker_original(self,go,sprite,wl3_ui_display_name(fs[i]),list,false,&c,true,NULL);
        objects=wl3_ui_get(self,"activeObjects");n=wl3_ui_count(objects);marker=n?wl3_ui_item(objects,n-1):NULL;
        if(marker)offset_marker(marker,marker,i?24.0f:-24.0f);
    }
}
int wl3_ui_component_owner(void *component) {
    int depth,i,k,fs[2];void *t;
    if(!enabled() || remotes(fs)!=2)return -1;
    t=wl3_ui_call(component,"get_transform",0,NULL);
    for(depth=0;t && depth<16;depth++,t=wl3_ui_call(t,"get_parent",0,NULL))for(i=0;i<panel_count;i++)if(panels[i])for(k=0;k<2;k++){
        void *p=wl3_gc_target(k?panels[i]->clone:panels[i]->original);
        if(p && wl3_ui_call(p,"get_transform",0,NULL)==t)return fs[k];
    }
    return -1;
}
int wl3_ui_copied_panels(void **out,int capacity) {
    int i,n=0;void *clone;
    for(i=0;i<panel_count && n<capacity;i++)if(panels[i] && (clone=wl3_gc_target(panels[i]->clone))!=NULL)out[n++]=clone;
    return n;
}
static void surface_name(void *panel,char *text,size_t size) {
    void *t=wl3_ui_call(panel,"get_transform",0,NULL);int depth;
    text[0]=0;
    for(depth=0;t && depth<24;depth++,t=wl3_ui_call(t,"get_parent",0,NULL)){
        wl3_ui_utf8(wl3_ui_call(t,"get_name",0,NULL),text,size);
        if(strstr(text,"Window") && strstr(text,"(Clone)"))return;
    }
    strcpy_s(text,size,"HUD");
}
void wl3_ui_hud_json(const wl3_harness_writer *w) {
    int i,k,first=1,fs[2];char text[256];w->json("[");
    if(remotes(fs)!=2){w->json("]");return;}
    for(i=0;i<panel_count;i++)if(panels[i])for(k=0;k<2;k++) {
        void *panel=wl3_gc_target(k?panels[i]->clone:panels[i]->original),*list,*go,*array;uint32_t root;int j,n;size_t at,total;
        if(!panel || !wl3_ui_alive(panel))continue;if(!first)w->json(",");first=0;
        list=wl3_ui_get(panel,"activePortraits");n=wl3_ui_count(list);w->json("{\"compact\":%s,\"surface\":",panels[i]->compact?"true":"false");surface_name(panel,text,sizeof(text));w->string(text);w->json(",\"owner\":%d,\"count\":%d,\"pcFactions\":[",fs[k],n);
        for(j=0;j<n && j<6;j++){void *p=wl3_ui_item(list,j),*pc=wl3_ui_get(p,"pc");if(j)w->json(",");w->json("%d",faction(pc));}
        w->json("],\"texts\":[");go=wl3_ui_call(panel,"get_gameObject",0,NULL);array=wl3_ui_components(go,"TMPro","TMP_Text");root=array?wl3_gc_handle(array,0):0;total=array?*(size_t *)((char *)array+0x18):0;
        for(at=0;root && at<total && at<32;at++){
            void *label=*(void **)((char *)array+0x20+at*sizeof(void *));if(at)w->json(",");w->json("{\"object\":");wl3_ui_utf8(wl3_ui_call(label,"get_name",0,NULL),text,sizeof(text));w->string(text);
            w->json(",\"text\":");wl3_ui_utf8(wl3_ui_call(label,"get_text",0,NULL),text,sizeof(text));w->string(text);w->json("}");
        }
        if(root)wl3_gc_free(root);w->json("],\"sprites\":[");array=wl3_ui_components(go,"UnityEngine.UI","Image");root=array?wl3_gc_handle(array,0):0;total=array?*(size_t *)((char *)array+0x18):0;
        for(at=0;root && at<total && at<32;at++){
            void *im=*(void **)((char *)array+0x20+at*sizeof(void *)),*sprite=wl3_ui_call(im,"get_sprite",0,NULL);if(at)w->json(",");
            wl3_ui_utf8(wl3_ui_call(sprite,"get_name",0,NULL),text,sizeof(text));w->string(sprite?text:NULL);
        }
        if(root)wl3_gc_free(root);w->json("]}");
    }
    w->json("]");
}
/* GENERATED_HOOKS */
static const unsigned char populate_bytes[]={0x40,0x56,0x48,0x83,0xec,0x20,0x80,0x3d,0x76,0x6f,0xeb,0x02,0x00,0x48,0x8b,0xf1};
static const unsigned char registered_bytes[]={0x48,0x89,0x5c,0x24,0x08,0x57,0x48,0x83,0xec,0x20,0x80,0x3d,0xe3,0x6f,0xeb,0x02,0x00};
static const unsigned char enable_bytes[]={0x40,0x53,0x48,0x83,0xec,0x20,0x80,0x3d,0x88,0x70,0xeb,0x02,0x00,0x48,0x8b,0xd9};
static const unsigned char health_bytes[]={0x48,0x89,0x5c,0x24,0x10,0x56,0x48,0x83,0xec,0x20,0x80,0x3d,0xa4,0xc0,0xd6,0x02,0x00};
static const unsigned char circle_bytes[]={0x48,0x89,0x5c,0x24,0x08,0x48,0x89,0x74,0x24,0x10,0x57,0x48,0x83,0xec,0x30,0x80,0x3d,0x58,0x95,0x39,0x03,0x00};
static const unsigned char marker_bytes[]={0x48,0x89,0x5c,0x24,0x10,0x48,0x89,0x74,0x24,0x18,0x4c,0x89,0x64,0x24,0x20,0x55,0x41,0x56,0x41,0x57,0x48,0x8b,0xec,0x48,0x83,0xec,0x70,0x80,0x3d,0x22,0x8e,0xf5,0x02,0x00,0x4d,0x8b,0xe1,0x4d,0x8b,0xf8};
static const unsigned char steam_bytes[]={0x40,0x53,0x57,0x41,0x56,0x41,0x57,0x48,0x83,0xec,0x68,0x80,0x3d,0x4a,0x68,0x1f,0x03,0x00};
static const unsigned char banner_bytes[]={0x48,0x89,0x5c,0x24,0x08,0x48,0x89,0x74,0x24,0x10,0x57,0x48,0x83,0xec,0x40,0x80,0x3d,0xb4,0xfd,0xc8,0x02,0x00};
static const unsigned char profile_refresh_bytes[]={0x48,0x89,0x5c,0x24,0x08,0x57,0x48,0x83,0xec,0x40,0x80,0x3d,0x4e,0xf1,0xc8,0x02,0x00};
static const unsigned char damage_flash_bytes[]={0x48,0x89,0x5c,0x24,0x08,0x48,0x89,0x74,0x24,0x10,0x57,0x48,0x81,0xec,0xa0,0x00,0x00,0x00,0x80,0x3d,0xeb,0x98,0x0a,0x03,0x00,0x48,0x8b,0xd9,0x75,0x12,0x8b,0x0d,0xd0,0x10,0x94,0x02,0xe8,0x27,0x1f,0x81,0xff};
static const unsigned char legacy_name_bytes[]={0x40,0x53,0x48,0x83,0xec,0x20,0x80,0x3d,0x60,0xb9,0xd6,0x02,0x00,0x0f,0xb6,0xd9};
static const unsigned char cursor_bytes[]={0x48,0x89,0x5c,0x24,0x08,0x57,0x48,0x83,0xec,0x20,0x80,0x3d,0xff,0x9d,0xc0,0x02,0x00};
static const unsigned char nameplate_bytes[]={0x40,0x57,0x48,0x83,0xec,0x30,0x80,0x3d,0xed,0xed,0x15,0x03,0x00,0x48,0x8b,0xf9};
static const unsigned char world_update_bytes[]={0x40,0x53,0x48,0x83,0xec,0x20,0x80,0x3d,0xc4,0x23,0xf5,0x02,0x00,0x48,0x8b,0xd9};
static const unsigned char world_cleanup_bytes[]={0x48,0x89,0x5c,0x24,0x08,0x57,0x48,0x83,0xec,0x20,0x80,0x3d,0x13,0x58,0xf5,0x02,0x00};
static const unsigned char map_party_bytes[]={0x40,0x56,0x48,0x81,0xec,0x80,0x00,0x00,0x00,0x80,0x3d,0x9c,0xec,0xf4,0x02,0x00};
static const unsigned char chat_send_bytes[]={0x48,0x89,0x6c,0x24,0x10,0x48,0x89,0x74,0x24,0x18,0x57,0x48,0x83,0xec,0x20,0x80,0x3d,0xc7,0xa7,0xd0,0x02,0x00};
static const unsigned char chat_serialize_bytes[]={0x48,0x89,0x5c,0x24,0x08,0x57,0x48,0x83,0xec,0x20,0x48,0x8b,0xda,0x48,0x8b,0xf9,0x48,0x85,0xd2,0x74,0x28,0x48,0x8b,0x51,0x10,0x45,0x33,0xc0,0x48,0x8b,0xcb,0xe8,0xac,0x5a,0xc1,0x01,0x48,0x8b,0x57,0x18};
static const unsigned char map_marker_bytes[]={0x4c,0x89,0x4c,0x24,0x20,0x55,0x41,0x54,0x41,0x55,0x41,0x56,0x41,0x57,0x48,0x8b,0xec,0x48,0x83,0xec,0x70,0x80,0x3d,0x2e,0xfa,0xf4,0x02,0x00,0x4d,0x8b,0xe0,0x4c,0x8b,0xfa,0x4c,0x8b,0xf1,0x75,0x12,0x8b,0x0d,0xcf,0x0b,0x84,0x02};
static const unsigned char selected_bytes[]={0x40,0x55,0x41,0x55,0x48,0x83,0xec,0x38,0x80,0x3d,0x87,0x5f,0xf7,0x02,0x00,0x48,0x8b,0xe9};
static const unsigned char nonleader_bytes[]={0x40,0x53,0x48,0x83,0xec,0x20,0x80,0x3d,0x25,0x9e,0x38,0x03,0x00,0x48,0x8b,0xd9};
static const unsigned char prefab_bytes[]={0x40,0x53,0x48,0x83,0xec,0x20,0x80,0x3d,0x60,0x67,0x39,0x03,0x00,0x48,0x8b,0xd9};
static const unsigned char npc_turn_bytes[]={0x40,0x53,0x48,0x83,0xec,0x20,0x80,0x3d,0x71,0x4f,0xe3,0x02,0x00,0x75,0x12,0x8b,0x0d,0x6f,0x27,0x74,0x02};
static const unsigned char panel_destroy_bytes[]={0x48,0x89,0x5c,0x24,0x08,0x57,0x48,0x83,0xec,0x20,0x80,0x3d,0x62,0xd1,0x16,0x03,0x00};
/* t20: CombatMovementIndicator.ShowMultiplayerIndicator 0x10A7A90 (re/disasm.py): mov [rsp+8],rbx; mov [rsp+10h],rsi;
 * push rdi; sub rsp,20h; mov rdi,rcx; mov ebx,edx; mov rcx,[rcx+28h]. 24 bytes are unique in the image (18 were not). */
static const unsigned char mp_indicator_bytes[]={0x48,0x89,0x5c,0x24,0x08,0x48,0x89,0x74,0x24,0x10,0x57,0x48,0x83,0xec,0x20,0x48,0x8b,0xf9,0x8b,0xda,0x48,0x8b,0x49,0x28};
static const wl3_hook hooks[]={
{{"RemotePartyPortraitPanel.PopulateData",0xD2B830,populate_bytes,NULL,sizeof(populate_bytes),NULL,0},6,(void *)populate_detour,&populate_original},
{{"RemotePartyPortraitPanel.OnPCRegistered",0xD2B7C0,registered_bytes,NULL,sizeof(registered_bytes),NULL,0},5,(void *)registered_detour,&registered_original},
{{"RemotePartyPortraitPanel.OnCanvasEnable",0xD2B720,enable_bytes,NULL,sizeof(enable_bytes),NULL,0},6,(void *)enable_detour,&enable_original},
{{"GUIUtils.GetMobHealthBarColor",0xE76EF0,health_bytes,NULL,sizeof(health_bytes),NULL,0},5,(void *)health_detour,&health_original},
{{"Pc.ColorizeSelectionFXObject",0x7ED730,circle_bytes,NULL,sizeof(circle_bytes),NULL,0},5,(void *)circle_detour,&circle_original},
{{"MiniMapElement.AddMapMarker",0xC89240,marker_bytes,NULL,sizeof(marker_bytes),NULL,0},5,(void *)marker_detour,&marker_original},
{{"SteamManagerInXile.OnPlayerProfileReady",0x9916B0,steam_bytes,NULL,sizeof(steam_bytes),NULL,0},5,(void *)steam_detour,&steam_original},
{{"CombatTurnBannerElement.PopulateData",0xF53A80,banner_bytes,NULL,sizeof(banner_bytes),NULL,0},5,(void *)banner_detour,&banner_original},
{{"CombatTurnStartedElement.RefreshBannerData",0xF546F0,profile_refresh_bytes,NULL,sizeof(profile_refresh_bytes),NULL,0},5,(void *)profile_refresh_detour,&profile_refresh_original},
{{"Mob.DamageMobMaterial.MoveNext",0xADF1A0,damage_flash_bytes,NULL,sizeof(damage_flash_bytes),NULL,0},5,(void *)damage_flash_detour,&damage_flash_original},
{{"GUIUtils.GetPlayerDisplayName",0xE77650,legacy_name_bytes,NULL,sizeof(legacy_name_bytes),NULL,0},6,(void *)legacy_name_detour,&legacy_name_original},
{{"Highlight.SetCursor",0xFDA0B0,cursor_bytes,NULL,sizeof(cursor_bytes),NULL,0},5,(void *)cursor_detour,&cursor_original},
{{"PlayerNameplate.PopulateData",0xA29700,nameplate_bytes,NULL,sizeof(nameplate_bytes),NULL,0},6,(void *)nameplate_detour,&nameplate_original},
{{"MiniMapElement.Update",0xC8FCB0,world_update_bytes,NULL,sizeof(world_update_bytes),NULL,0},6,(void *)world_update_detour,&world_update_original},
{{"MiniMapElement.DoCleanup",0xC8C870,world_cleanup_bytes,NULL,sizeof(world_cleanup_bytes),NULL,0},5,(void *)world_cleanup_detour,&world_cleanup_original},
{{"MiniMapWindow.AddPartyMarkers",0xC93430,map_party_bytes,NULL,sizeof(map_party_bytes),NULL,0},9,(void *)map_party_detour,&map_party_original},
{{"WastelandNetworkManager.OnClient_SendChatMessageToClientsAfterProfanityFilter",0xED8C60,chat_send_bytes,NULL,sizeof(chat_send_bytes),NULL,0},5,(void *)chat_send_detour,&chat_send_original},
{{"WastelandNetworkManager.ChatMessageMsg.Serialize",0xEC6EF0,chat_serialize_bytes,NULL,sizeof(chat_serialize_bytes),NULL,0},5,(void *)chat_serialize_detour,&chat_serialize_original},
{{"MiniMapWindow.AddMapMarker",0xC92690,map_marker_bytes,NULL,sizeof(map_marker_bytes),NULL,0},5,(void *)map_marker_detour,&map_marker_original},
{{"InputManager.HandleNewSelectedPc.MoveNext",0xC6BEC0,selected_bytes,NULL,sizeof(selected_bytes),NULL,0},8,(void *)selected_detour,&selected_original},
{{"Pc.ShouldShowNonLeaderSelectionCircle",0x7FCE70,nonleader_bytes,NULL,sizeof(nonleader_bytes),NULL,0},6,(void *)nonleader_detour,&nonleader_original},
{{"Pc.GetSelectionCirclePrefab",0x7F0530,prefab_bytes,NULL,sizeof(prefab_bytes),NULL,0},6,(void *)prefab_detour,&prefab_original},
{{"TargetableObjectTooltipElement.IsNPCCombatTurn",0xDADE80,npc_turn_bytes,NULL,sizeof(npc_turn_bytes),NULL,0},6,(void *)npc_turn_detour,&npc_turn_original},
{{"PartyPortraitPanel.OnDestroy",0xA1B2E0,panel_destroy_bytes,NULL,sizeof(panel_destroy_bytes),NULL,0},5,(void *)panel_destroy_detour,&panel_destroy_original},
{{"CombatMovementIndicator.ShowMultiplayerIndicator",0x10A7A90,mp_indicator_bytes,NULL,sizeof(mp_indicator_bytes),NULL,0},5,(void *)mp_indicator_detour,&mp_indicator_original}};
static const wl3_offset_check offsets[]={{"InXile.WL3.Steam","WL3SteamUser","<SteamUserID>k__BackingField",0x10}};
static const char *const deps[]={"ui_api","identity_assign"};
static wl3_feature ui_presentation={"ui_presentation",WL3_REQUIRES_3P|WL3_MANDATORY,NULL,0,hooks,WL3_COUNT(hooks),offsets,WL3_COUNT(offsets),post,deps,WL3_COUNT(deps),0,0};
WL3_REGISTER(ui_presentation);

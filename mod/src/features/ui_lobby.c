#include "ui_api.h"
#include <string.h>
/* t03 exports; promised lobby_api.h is absent in this checkout. */
extern int wl3_lobby_kick_player(void *manager,void *player);
extern int wl3_lobby_mute_voice(void *voice,int muted);
extern int wl3_lobby_kick_steam(void *session,uint64_t requested);
static wl3_feature ui_lobby;
static void (*late_original)(void *,const MethodInfo *);
static void (*shelf_original)(void *,void *,const MethodInfo *);
static void (*options_original)(void *,int,const MethodInfo *);
static void (*disable_original)(void *,const MethodInfo *);
static void (*destroy_original)(void *,const MethodInfo *);
static void (*list_original)(void *,const MethodInfo *);
static void (*navigation_original)(void *,const MethodInfo *);
static void (*voice_original)(void *,const MethodInfo *);
static void (*voice_destroy_original)(void *,const MethodInfo *);
static void (*voice_start_original)(void *,const MethodInfo *);
static void (*bar_options_original)(void *,int,const MethodInfo *);
static uint32_t staging_root,shelf_roots[2],voice_root,voice_label_root;
static int shelf_factions[2]={-1,-1},option_target=-1;
static ULONGLONG next_refresh;
static uint32_t list_root;
static float old_list_position[2];
static struct {uint32_t row,image,name,badge,sprite;wl3_ui_color color;int initialized;} avatars[3];
int wl3_ui_lobby_slots_enabled(void) {return wl3_feature_active(&ui_lobby) && wl3_max_players()==3;}
static int active(void) {return wl3_feature_active(&ui_lobby) && wl3_ui_distinct();}
static void free_root(uint32_t *root) {if(*root)wl3_gc_free(*root);*root=0;}
static void destroy_component(void *o) {
    if(!wl3_ui_alive(o))return;
    void *go=wl3_ui_call(o,"get_gameObject",0,NULL),*args[]={go};
    if(go)wl3_ui_invoke(wl3_method(wl3_class("UnityEngine","Object"),"Destroy",1),NULL,args);
}
static void label_plain(void *label,void *text) {void *args[]={text};wl3_ui_call(label,"set_text",1,args);}
static void avatar(void *vis,int f) {
    int i=f==0?0:f==1?1:2;void *texture=wl3_ui_get(wl3_ui_profile(f),"displayImage"),*sprite,*args[1],*v;
    if(avatars[i].initialized && wl3_gc_target(avatars[i].row)==vis && wl3_gc_target(avatars[i].image)==texture)return;
    if(!avatars[i].initialized || wl3_gc_target(avatars[i].row)!=vis) {
        void *label=wl3_ui_get(vis,"nameInput");
        free_root(&avatars[i].row);free_root(&avatars[i].name);free_root(&avatars[i].badge);free_root(&avatars[i].sprite);
        avatars[i].row=wl3_gc_handle(vis,0);
        v=wl3_ui_call(label,"get_text",0,NULL);avatars[i].name=v?wl3_gc_handle(v,0):0;
        v=wl3_ui_call(wl3_ui_get(vis,"clientServerText"),"get_text",0,NULL);avatars[i].badge=v?wl3_gc_handle(v,0):0;
        v=wl3_ui_call(wl3_ui_get(vis,"colorImage"),"get_sprite",0,NULL);avatars[i].sprite=v?wl3_gc_handle(v,0):0;
        v=wl3_ui_unbox(wl3_ui_call(label,"get_color",0,NULL));if(v)memcpy(&avatars[i].color,v,sizeof(avatars[i].color));
    }
    free_root(&avatars[i].image);avatars[i].image=texture?wl3_gc_handle(texture,0):0;avatars[i].initialized=1;
    if(!texture){wl3_ui_call(vis,"ResetPlayerSprite",0,NULL);return;}
    args[0]=texture;sprite=wl3_ui_invoke(wl3_method(wl3_class("InXile.UI.WL3","PortraitManager"),"BuildSpriteFromTexture",1),NULL,args);
    if(sprite){args[0]=sprite;wl3_ui_call(wl3_ui_get(vis,"colorImage"),"set_sprite",1,args);}
}
static void restore_avatars(void) {
    int i;void *args[1];
    for(i=0;i<3;i++)if(avatars[i].initialized){
        void *row=wl3_gc_target(avatars[i].row);
        if(wl3_ui_alive(row)){
            void *label=wl3_ui_get(row,"nameInput");label_plain(label,wl3_gc_target(avatars[i].name));
            args[0]=&avatars[i].color;wl3_ui_call(label,"set_color",1,args);
            label_plain(wl3_ui_get(row,"clientServerText"),wl3_gc_target(avatars[i].badge));
            args[0]=wl3_gc_target(avatars[i].sprite);wl3_ui_call(wl3_ui_get(row,"colorImage"),"set_sprite",1,args);
        }
        free_root(&avatars[i].row);free_root(&avatars[i].image);free_root(&avatars[i].name);free_root(&avatars[i].badge);free_root(&avatars[i].sprite);avatars[i].initialized=0;
    }
}
static void restore_rows(void) {
    void *args[]={old_list_position};
    if(list_root){if(wl3_ui_alive(wl3_gc_target(list_root)))wl3_ui_call(wl3_gc_target(list_root),"set_anchoredPosition",1,args);free_root(&list_root);}
}
static void compact_grid(void *self) {
    void *list=wl3_ui_get(self,"playerList"),*v,*args[1];float pos[2];
    if(list_root || !list)return;
    v=wl3_ui_unbox(wl3_ui_call(list,"get_anchoredPosition",0,NULL));if(!v)return;
    memcpy(old_list_position,v,sizeof(old_list_position));memcpy(pos,old_list_position,sizeof(pos));pos[1]+=160.0f;
    list_root=wl3_gc_handle(list,0);if(!list_root)return;args[0]=pos;wl3_ui_call(list,"set_anchoredPosition",1,args);
    wl3_log("ui lobby list shifted up 160 canvas units to clear Cancel");
}
static void *new_shelf(void *self,void *source,void *par,int local) {
    int title_id=0x5da,table=6;void *title=wl3_object_new(wl3_class("","GUIDatabaseString")),*args[7],*copy;uint32_t root;
    if(!title)return NULL;root=wl3_gc_handle(title,0);if(!root)return NULL;
    args[0]=&title_id;wl3_ui_call(title,".ctor",1,args);
    args[0]=title;args[1]=wl3_ui_get(self,local==0?"hostPlayerOptions":"clientPlayerOptions");args[2]=&table;
    args[3]=wl3_ui_get(source,"OnButtonClicked");args[4]=par;args[5]=NULL;args[6]=NULL;
    /* Factory clones the existing shelf prefab and initializes fresh button
     * lists/delegates. Cloning a populated shelf duplicates its child buttons. */
    copy=wl3_ui_invoke(wl3_method(wl3_class("InXile.UI.WL3","OptionsButtonShelf"),"CreateButtonShelf",7),NULL,args);
    wl3_gc_free(root);return copy;
}
static void cleanup_staging(void *self) {
    wl3_ui_lobby_empty_cleanup(self);
    wl3_ui_set_waiting(WL3_UI_WAIT_LOBBY,0);
    if(wl3_gc_target(staging_root)==self){
        restore_avatars();
        restore_rows();
        destroy_component(wl3_gc_target(shelf_roots[1]));
        free_root(&shelf_roots[0]);free_root(&shelf_roots[1]);free_root(&staging_root);
        shelf_factions[0]=shelf_factions[1]=-1;
    }
}
static int prepare_empty_slots(void *self) {
    if(staging_root && wl3_gc_target(staging_root)!=self)cleanup_staging(wl3_gc_target(staging_root));
    if(!wl3_ui_lobby_empty_update(self))return 0;
    if(!staging_root)staging_root=wl3_gc_handle(self,0);
    compact_grid(self);return 1;
}
static void late_detour(void *self,const MethodInfo *m) {
    void *list,*shelf,*row,*ref,*vis,*name,*parent,*args[2];int i,n,k=0,f,local,slots;
    late_original(self,m);
    slots=prepare_empty_slots(self);
    if(!active()){if(shelf_roots[1] && wl3_ui_alive(wl3_gc_target(shelf_roots[1])))wl3_ui_active(wl3_gc_target(shelf_roots[1]),0);if(!slots)restore_rows();restore_avatars();return;}
    if(GetTickCount64()<next_refresh)return;next_refresh=GetTickCount64()+500;
      local=wl3_local_faction();list=wl3_ui_get(self,"players");n=wl3_ui_count(list);if(n!=3)return;
      if(local==0) {
          unsigned pending=0;
          for(i=0;i<n;i++){bool ready=false;void *p=wl3_ui_get(wl3_ui_item(list,i),"player");int owner=wl3_ui_reference_faction(p);
              if(wl3_ui_read(p,"ReadyToBegin",&ready) && !ready)pending|=owner==0?1u:owner==1?2u:owner==232?4u:0u;}
          wl3_ui_set_waiting(WL3_UI_WAIT_LOBBY,pending);
      }
    compact_grid(self);
    if(!staging_root)staging_root=wl3_gc_handle(self,0);
    shelf=wl3_ui_get(self,"otherPlayerOptions");
    if(shelf_roots[1] && !wl3_ui_alive(wl3_gc_target(shelf_roots[1])))free_root(&shelf_roots[1]);
    if(wl3_gc_target(shelf_roots[0])!=shelf){free_root(&shelf_roots[0]);if(shelf)shelf_roots[0]=wl3_gc_handle(shelf,0);}
    for(i=0;i<n;i++) {
        row=wl3_ui_item(list,i);ref=wl3_ui_get(row,"player");f=wl3_ui_reference_faction(ref);
        if(!wl3_is_player_faction(f))continue;
        vis=wl3_ui_get(row,"lobbyPlayerVisualization");name=wl3_ui_get(vis,"nameInput");
        avatar(vis,f);
        wl3_ui_label(name,f);wl3_ui_store(row,"playerName",wl3_ui_display_name(f));
        label_plain(wl3_ui_get(vis,"clientServerText"),wl3_string_new(wl3_ui_short_label(f)));
        if(f==local || k>=2)continue;
        shelf_factions[k]=f;
        parent=wl3_ui_call(wl3_ui_get(vis,"playerOptionsContainer"),"get_transform",0,NULL);
        if(!parent)continue;
        if(k==1 && !shelf_roots[k] && shelf) {
            void *copy=new_shelf(self,shelf,parent,local);
            if(copy){
                shelf_roots[k]=wl3_gc_handle(copy,0);
                {void *rename[]={wl3_string_new("WL3_SecondPlayerOptions")};wl3_ui_call(copy,"set_name",1,rename);}
                wl3_log("ui created second lobby options owner=%d",f);
            }
        }
        if(shelf_roots[k]) {
            void *copy=wl3_gc_target(shelf_roots[k]);
            args[0]=wl3_ui_get(self,local==0?"hostPlayerOptions":"clientPlayerOptions");args[1]=parent;
            if(wl3_ui_call(wl3_ui_call(copy,"get_transform",0,NULL),"get_parent",0,NULL)!=parent)wl3_ui_call(copy,"UpdateButtonShelf",2,args);
            wl3_ui_active(copy,1);
            {void *voice=wl3_ui_voice(f),*muted=wl3_ui_unbox(wl3_ui_call(voice,"get_IsLocallyMuted",0,NULL));
             if(muted){int button_index=1,string_id=*(bool *)muted?0x885:0x5dc;void *change[]={&button_index,&string_id};wl3_ui_call(copy,"ChangeButtonString",2,change);}}
        }
        k++;
    }
}
static void shelf_detour(void *self,void *button,const MethodInfo *m) {
    int old=option_target,i;
    if(active())for(i=0;i<2;i++)if(wl3_gc_target(shelf_roots[i])==self)option_target=shelf_factions[i];
    __try {shelf_original(self,button,m);}
    __finally {option_target=old;}
}
static void options_detour(void *self,int index,const MethodInfo *m) {
    void *shelf,*button,*args[]={&index};int id=0,f=option_target;
    if(!active()){options_original(self,index,m);return;}
    if(f<0)f=shelf_factions[0];
    if(f<0 || f==wl3_local_faction() || !wl3_player_present(f))return;
    shelf=wl3_ui_get(self,"otherPlayerOptions");button=wl3_ui_call(shelf,"GetButton",1,args);
    wl3_ui_read(button,"m_stringId",&id);
    /* Serialized option IDs are stable across localization; field name is
     * checked through metadata. See lob_ui.c OnPlayerOptionsChanged. */
    if(id==0x5dd) {
        if(wl3_local_faction()==0)(void)wl3_lobby_kick_player(wl3_ui_singleton("InXile.WL3.NetCode.LobbySystems","LobbyManager2"),wl3_ui_reference(f));
    } else if(id==0x5dc || id==0x885) {
        void *voice=wl3_ui_voice(f),*v=wl3_ui_unbox(wl3_ui_call(voice,"get_IsLocallyMuted",0,NULL));
        if(voice && v)(void)wl3_lobby_mute_voice(voice,!*(bool *)v);
    } else if(id==0x5db) {
        void *profile=wl3_ui_profile(f),*old=NULL;uint32_t root;
        Il2CppClass *c=wl3_class("InXile.UI.WL3","PlayerProfileHandle");
        if(!profile || !wl3_ui_get(profile,"representedUser"))return;
        wl3_static_get(c,"RemotePlayerProfile",&old);root=old?wl3_gc_handle(old,0):0;
        if(old && !root)return;
        wl3_static_set(c,"RemotePlayerProfile",&profile);
        __try {options_original(self,index,m);}
        __finally {old=wl3_gc_target(root);wl3_static_set(c,"RemotePlayerProfile",&old);if(root)wl3_gc_free(root);}
    } else wl3_log("ui refused unknown lobby option id=%d target=%d",id,f);
}
static void disable_detour(void *self,const MethodInfo *m) {cleanup_staging(self);disable_original(self,m);}
static void destroy_detour(void *self,const MethodInfo *m) {cleanup_staging(self);destroy_original(self,m);}
static void list_detour(void *self,const MethodInfo *m) {list_original(self,m);prepare_empty_slots(self);}
static void navigation_detour(void *self,const MethodInfo *m) {navigation_original(self,m);wl3_ui_lobby_empty_navigation(self);}
static void voice_detour(void *self,const MethodInfo *m) {
    wl3_player ps[3];size_t i,n;int fs[2],k=0;void *label,*copy,*parent,*args[1];bool show;
    voice_original(self,m);
    if(!active()){if(voice_label_root)wl3_ui_active(wl3_gc_target(voice_label_root),0);return;}
    n=wl3_players_snapshot(ps,3);for(i=0;i<n && k<2;i++)if(ps[i].faction!=wl3_local_faction())fs[k++]=ps[i].faction;
    if(k!=2)return;
    label=wl3_ui_get(self,"remotePlayerNameLabel");
    wl3_ui_label(wl3_ui_get(self,"localPlayerNameLabel"),wl3_local_faction());
    if(!voice_label_root){
        parent=wl3_ui_call(wl3_ui_call(label,"get_transform",0,NULL),"get_parent",0,NULL);
        copy=wl3_ui_clone(label,parent,"WL3_SecondRemoteVoice",-30);
        if(copy){voice_label_root=wl3_gc_handle(copy,0);voice_root=wl3_gc_handle(self,0);}
    }
    wl3_ui_label(label,fs[0]);show=wl3_ui_voice_talking(fs[0])!=0;args[0]=&show;wl3_ui_call(label,"set_enabled",1,args);
    copy=wl3_gc_target(voice_label_root);
    if(copy){wl3_ui_label(copy,fs[1]);wl3_ui_active(copy,1);show=wl3_ui_voice_talking(fs[1])!=0;args[0]=&show;wl3_ui_call(copy,"set_enabled",1,args);if(show)wl3_ui_call(wl3_ui_get(self,"backgroundImage"),"set_enabled",1,args);}
}
static void voice_destroy_detour(void *self,const MethodInfo *m) {
    if(wl3_gc_target(voice_root)==self){destroy_component(wl3_gc_target(voice_label_root));free_root(&voice_label_root);free_root(&voice_root);}
    voice_destroy_original(self,m);
}
static void voice_start_detour(void *self,const MethodInfo *m) {
    bool started=false;
    if(wl3_feature_active(&ui_lobby) && wl3_ui_read(self,"_started",&started) && !started){
        void *name=wl3_ui_local_voice_name(),*args[]={name};char text[128];
        if(name){wl3_ui_call(self,"set_LocalPlayerName",1,args);wl3_ui_utf8(name,text,sizeof(text));wl3_log("ui Dissonance pre-Start identity=%s",text);}
    }
    voice_start_original(self,m);
}
static void bar_options_detour(void *self,int index,const MethodInfo *m) {
    int f,id=0;void *args[]={&index},*button,*voice,*v,*profile,*user,*old=NULL;uint32_t root;
    if(!active()){bar_options_original(self,index,m);return;}
    f=wl3_ui_component_owner(self);
    if(f<0){wl3_player p[3];size_t i,n=wl3_players_snapshot(p,3);for(i=0;i<n;i++)if(p[i].faction!=wl3_local_faction()){f=p[i].faction;break;}}
    if(f<0 || f==wl3_local_faction() || !wl3_player_present(f))return;
    button=wl3_ui_call(wl3_ui_get(self,"playerOptions"),"GetButton",1,args);wl3_ui_read(button,"m_stringId",&id);
    if(id==0x5dc || id==0x885){voice=wl3_ui_voice(f);v=wl3_ui_unbox(wl3_ui_call(voice,"get_IsLocallyMuted",0,NULL));if(v)(void)wl3_lobby_mute_voice(voice,!*(bool *)v);return;}
    profile=wl3_ui_profile(f);user=wl3_ui_get(profile,"representedUser");
    if(id==0x5dd){
        void *ref=wl3_ui_reference(f);int state=0;wl3_ui_read(ref,"<ReferenceState>k__BackingField",&state);
        if(wl3_local_faction()!=0)return;
        if(state>=1 && state<=3)(void)wl3_lobby_kick_player(wl3_ui_singleton("InXile.WL3.NetCode.LobbySystems","LobbyManager2"),ref);
        else {uint64_t steam=0;void *platform=NULL;wl3_ui_read(user,"<SteamUserID>k__BackingField",&steam);
            if(steam && wl3_static_get(wl3_class("InXile.WL3.Platform","PlatformManager"),"platform",&platform))(void)wl3_lobby_kick_steam(wl3_ui_get(platform,"steamSessionManager"),steam);}
        return;
    }
    if(id!=0x5db || !user)return;
    {Il2CppClass *c=wl3_class("InXile.UI.WL3","PlayerProfileHandle");wl3_static_get(c,"RemotePlayerProfile",&old);root=old?wl3_gc_handle(old,0):0;if(old && !root)return;
     wl3_static_set(c,"RemotePlayerProfile",&profile);
     __try {bar_options_original(self,index,m);}
     __finally {old=wl3_gc_target(root);wl3_static_set(c,"RemotePlayerProfile",&old);if(root)wl3_gc_free(root);}}
}
/* GENERATED_HOOKS */
static const unsigned char bar_options_bytes[]={0x48,0x89,0x5c,0x24,0x08,0x48,0x89,0x74,0x24,0x10,0x57,0x48,0x83,0xec,0x20,0x80,0x3d,0xf9,0x0e,0x24,0x03,0x00};
static const unsigned char voice_start_bytes[]={0x48,0x89,0x4c,0x24,0x08,0x55,0x56,0x57,0x41,0x54,0x41,0x55,0x41,0x56,0x41,0x57,0x48,0x81,0xec,0x90,0x00,0x00,0x00,0x48,0x8d,0x6c,0x24,0x50,0x48,0xc7,0x45,0x08,0xfe,0xff,0xff,0xff,0x48,0x89,0x9d,0x88,0x00,0x00,0x00,0x48,0x8b,0xf9,0x80,0x3d,0xa0,0xbe,0x02,0x02,0x00,0x75,0x12,0x8b,0x0d,0xcb,0x34,0x86,0x01,0xe8,0xee,0xf4,0x72,0xfe};
static const unsigned char late_bytes[]={0x80,0xb9,0xf0,0x01,0x00,0x00,0x00,0x74,0x07,0x33,0xd2,0xe9,0x60,0x4f,0x00,0x00};
static const unsigned char shelf_bytes[]={0x48,0x89,0x5c,0x24,0x08,0x57,0x48,0x83,0xec,0x20,0x80,0x3d,0x0b,0x47,0xca,0x02,0x00};
static const unsigned char options_bytes[]={0x48,0x89,0x5c,0x24,0x08,0x57,0x48,0x83,0xec,0x20,0x80,0x3d,0xcb,0xf2,0xc6,0x02,0x00};
static const unsigned char disable_bytes[]={0x40,0x56,0x48,0x83,0xec,0x20,0x80,0x3d,0xd7,0x04,0xc7,0x02,0x00,0x48,0x8b,0xf1};
static const unsigned char voice_bytes[]={0x48,0x89,0x5c,0x24,0x08,0x57,0x48,0x83,0xec,0x20,0x80,0x3d,0x40,0xe4,0x1c,0x03,0x00};
static const unsigned char voice_destroy_bytes[]={0x48,0x89,0x5c,0x24,0x08,0x48,0x89,0x74,0x24,0x10,0x57,0x48,0x83,0xec,0x20,0x80,0x3d,0x86,0xe5,0x1c,0x03,0x00};
static const unsigned char list_bytes[]={0x40,0x53,0x48,0x83,0xec,0x20,0x80,0x3d,0x51,0xf4,0xc6,0x02,0x00,0x48,0x8b,0xd9,0x75,0x12,0x8b,0x0d,0x78,0x47,0x4a,0x02,0xe8,0x53,0xcb,0x37,0xff,0xc6,0x05,0x3a,0xf4,0xc6,0x02,0x01,0x48,0x8b,0x83,0xd0,0x01,0x00,0x00};
static const unsigned char navigation_bytes[]={0x40,0x55,0x53,0x56,0x57,0x48,0x8d,0x6c,0x24,0x88,0x48,0x81,0xec,0x78,0x01,0x00,0x00,0x80,0x3d,0x52,0xd6,0xc6,0x02,0x00,0x48,0x8b,0xd9,0x75,0x12,0x8b,0x0d,0x65,0x2c,0x4a,0x02,0xe8,0x68,0xad,0x37,0xff};
static const unsigned char destroy_bytes[]={0x48,0x89,0x5c,0x24,0x18,0x57,0x48,0x83,0xec,0x20,0x80,0x3d,0xa6,0x08,0xc7,0x02,0x00,0x48,0x8b,0xf9,0x75,0x12,0x8b,0x0d,0xcc,0x5a,0x4a,0x02,0xe8,0xcf,0xdf,0x37,0xff,0xc6,0x05,0x8f,0x08,0xc7,0x02,0x01};
static const unsigned char invite_click_bytes[]={0x83,0x79,0x18,0x01,0x0f,0x8f,0x02,0x02,0x00,0x00,0x80,0x3d,0x6d,0xfc,0xc6,0x02,0x00,0x75,0x12,0x8b,0x0d,0x18,0x51,0x4a,0x02};
static const unsigned char invite_click_new[]={0x02};
static const unsigned char empty_navigation_bytes[]={0x83,0xbd,0xb0,0x00,0x00,0x00,0x02,0x74,0x4c,0x48,0x8b,0x0d,0x92,0x4f,0xd1,0x02,0x48,0x8b,0xb3,0x60,0x01,0x00,0x00,0xf6,0x81,0x2f,0x01,0x00,0x00,0x02};
static const unsigned char empty_navigation_new[]={0x03,0x7d};
static const wl3_patch patches[]={
{{"LobbyPlayerStaging.OnInviteClicked inline capacity",0xF73D73,invite_click_bytes,NULL,sizeof(invite_click_bytes),NULL,0},3,1,WL3_BYTES,invite_click_new,0,NULL},
{{"LobbyPlayerStaging.SetupNavigation empty-seat capacity",0xF76726,empty_navigation_bytes,NULL,sizeof(empty_navigation_bytes),NULL,0},6,2,WL3_BYTES,empty_navigation_new,0,NULL}};
static const wl3_hook hooks[]={
{{"LobbyPlayerStaging.OnPlayerListModified",0xF74580,list_bytes,NULL,sizeof(list_bytes),NULL,0},6,(void *)list_detour,&list_original},
{{"LobbyPlayerStaging.SetupNavigation",0xF76360,navigation_bytes,NULL,sizeof(navigation_bytes),NULL,0},5,(void *)navigation_detour,&navigation_original},
{{"LobbyPlayerStaging.OnDestroy",0xF73100,destroy_bytes,NULL,sizeof(destroy_bytes),NULL,0},5,(void *)destroy_detour,&destroy_original},
{{"NetworkPlayerDisplayBar.OnPlayerOptionsChanged",0x946C40,bar_options_bytes,NULL,sizeof(bar_options_bytes),NULL,0},5,(void *)bar_options_detour,&bar_options_original},
{{"DissonanceComms.Start",0x1BC1BC0,voice_start_bytes,NULL,sizeof(voice_start_bytes),NULL,0},5,(void *)voice_start_detour,&voice_start_original},
{{"LobbyPlayerStaging.LateUpdate",0xF72580,late_bytes,NULL,sizeof(late_bytes),NULL,0},7,(void *)late_detour,&late_original},
{{"OptionsButtonShelf.OnShelfButtonClicked",0xF3F080,shelf_bytes,NULL,sizeof(shelf_bytes),NULL,0},5,(void *)shelf_detour,&shelf_original},
{{"LobbyPlayerStaging.OnPlayerOptionsChanged",0xF746E0,options_bytes,NULL,sizeof(options_bytes),NULL,0},5,(void *)options_detour,&options_original},
{{"LobbyPlayerStaging.OnDisable",0xF734E0,disable_bytes,NULL,sizeof(disable_bytes),NULL,0},6,(void *)disable_detour,&disable_original},
{{"VoiceChatIndicatorsElement.UpdateDissonance",0x9B9C60,voice_bytes,NULL,sizeof(voice_bytes),NULL,0},5,(void *)voice_detour,&voice_original},
{{"VoiceChatIndicatorsElement.OnDestroy",0x9B9B10,voice_destroy_bytes,NULL,sizeof(voice_destroy_bytes),NULL,0},5,(void *)voice_destroy_detour,&voice_destroy_original}};
static int post(void) {
    const MethodInfo *factory=wl3_method(wl3_class("InXile.UI.WL3","LobbyPlayerStaging"),"EmptyPlayerSlotInitCheck",0);
    return factory && wl3_method_pointer(factory)==wl3_rva(0xF70BE0);
}
static const wl3_offset_check offsets[]={
    {"InXile.UI.WL3","LobbyPlayerStaging","emptySlotInstance",0x160},
    {"InXile.UI.WL3","LobbyPlayerStaging","emptyLobbySlotInstance",0x168},
    {"InXile.UI.WL3","LobbyPlayerStaging","EmptySlotPrefab",0x150},
    {"InXile.UI.WL3","LobbyPlayerStaging","playerList",0xE8},
    {"InXile.UI.WL3","LobbyPlayerStaging","players",0x1D0},
    {"InXile.UI","EmptyLobbySlot","inviteButton",0x20},
    /* IL2CPP FieldInfo offsets include the boxed value's 16-byte object header. */
    {"UnityEngine.UI","Navigation","m_SelectOnUp",0x18},
    {"UnityEngine.UI","Navigation","m_SelectOnDown",0x20}
};
static const char *const deps[]={"ui_presentation","lobby_capacity"};
static wl3_feature ui_lobby={"ui_lobby",WL3_REQUIRES_3P|WL3_MANDATORY,patches,WL3_COUNT(patches),hooks,WL3_COUNT(hooks),offsets,WL3_COUNT(offsets),post,deps,WL3_COUNT(deps),0,0};
WL3_REGISTER(ui_lobby);

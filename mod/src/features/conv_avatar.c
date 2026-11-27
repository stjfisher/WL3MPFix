/* Embedded in conv_runtime.c (CONV_AVATAR_EMBED). t28 part 2: a player's suggestion
 * is shown as a small round avatar with a ring in that player's colour at the right
 * end of the suggested response row (or next to Continue for "suggests continue"),
 * replacing the "<player> suggests response N" text lines (t09-D5). One avatar per
 * suggesting seat; several can sit on the same row. Presentation only: no wire
 * change, nothing saved, nothing clickable (raycastTarget off, ignoreLayout on).
 *
 * Avatar source (t38): the player's Steam picture from a per-SteamID pixel cache,
 * filled from the game's own PlayerProfileHandle.displayImage of wl3_ui_profile(faction)
 * (t10; SteamManagerInXile.OnPlayerProfileReady 9916B0) while that texture lives, or
 * fetched from Steam directly (see steam_avatar below). Without a SteamID (direct
 * connect, GOG, the harness's remote players) a disc in the player colour shows the
 * player's initial. */
#ifdef CONV_AVATAR_EMBED
#define AVATAR_TEXTURE 96     /* texture pixels (a 1440p row shows ~50 px) */
#define AVATAR_ROW 1.7f       /* row avatar diameter = 1.7 x the response font size (~0.8 of the row box) */
#define AVATAR_GAP 0.12f      /* gap between stacked avatars, fraction of the diameter */
#define AVATAR_INSET 0.30f    /* from the row's right edge, fraction of the diameter */
#define AVATAR_RING 6         /* ring width in texture pixels (1/16 of the diameter) */
static struct {
    uint32_t go,image,label,texture,source; /* gc roots */
    bool fallback,built,shown;char initial;unsigned rgb;int node; /* row node, -1 = Continue */
    void *placed;int placed_k;uint32_t placed_texture; /* last placement (skip identical re-placements) */
    bool provisional;unsigned char tries; /* placed before the row had a layout height: place again (2 s at most) */
    uint64_t src_id;unsigned src_gen;bool retry; /* t38: SteamID and cache generation drawn; fallback awaiting Steam */
} avatar[3];
static uint32_t avatar_window_root;
static bool avatar_broken;   /* a managed step failed once: fall back to the text lines */
static bool avatar_watch;    /* suggestions are displayed: the tick re-checks the window layout */
static uintptr_t avatar_signature;
static Il2CppClass *texture_class,*byte_class,*go_class;
static const MethodInfo *texture_ctor_m,*load_raw_m,*apply_m,*go_ctor_m;
static void *rawimage_type,*layout_type;
static void *(*array_new)(Il2CppClass *,uintptr_t);
static void *(*type_object_of)(const void *);
static const void *(*class_type_of)(Il2CppClass *);
/* t38 (field test 5: the third player's portrait showed a letter instead of their Steam picture, sporadically).
 *
 * Root cause: ui_api's per-player profile (wl3_ui_capture_profile) is a copy of the
 * game's single static PlayerProfileHandle.RemotePlayerProfile, taken each time
 * SteamManagerInXile.OnPlayerProfileReady (9916B0) refills that static for a remote
 * player. The copy references the runtime Texture2D only through a native GC handle.
 * The next scene load runs Resources.UnloadUnusedAssets ("Unloading N unused Assets"
 * in Player.log), which destroys every runtime texture that no static field or scene
 * object references: all remote pictures except the one the static still holds (the
 * player whose profile was fetched last). Session 5 shows exactly that: join order
 * 232 then 1 -> the host showed 1's picture and 232's initial; after the rejoin (1
 * then 232) the reverse; each guest kept the other guest (fetched last) and lost the
 * host; the local player (static LocalPlayerProfile) never fell back.
 * PlayerProfileHandle.SetProfileInfo (A29CF0) itself destroys nothing (t38_batch1.c).
 *
 * Fix: pixels live in native memory, keyed by SteamID, for the whole game session. A
 * picture comes from that cache, else from the profile texture while it is alive
 * (copied at once), else straight from Steam through the game's Steamworks.NET
 * wrappers: SteamFriends.GetLargeFriendAvatar (24FA160; -1 = still downloading, 0 =
 * unknown/none -> RequestUserInformation(id,false) 24FAAD0, at most every 10 s) and
 * SteamUtils.GetImageSize/GetImageRGBA (rows top-down; stored bottom-up for Unity).
 * A shown fallback disc is retried on the 250 ms tick (1 s, later 5 s apart) and
 * upgraded in place when the picture arrives. Every Steam call is a non-blocking
 * client query on the main thread, like the game's own OnPlayerProfileReady. Without
 * a SteamID (direct connect, GOG) or without the Steam API (the wrappers throw from
 * InteropHelp.TestIfAvailableClient) the initial disc stays, without retries. */
enum { SA_UNKNOWN, SA_LOADING, SA_NONE, SA_READY, SA_UNAVAILABLE };
typedef struct {
    uint64_t id;int state,w,h;unsigned char *px;unsigned gen;
    ULONGLONG next_try,last_request;unsigned tries;const char *via;
} steam_avatar;
static steam_avatar steam_cache[8];
static unsigned steam_gen;
static int steam_api; /* 0 not tried, 1 answered, -1 unavailable (GOG / Steam not initialised) */
static const MethodInfo *large_avatar_m,*request_info_m,*image_size_m,*image_rgba_m,*lobby_count_m,*lobby_member_m;
/* Debug-only (conv_debugcmd conv_avatar; local harness): the next N Steam answers
 * read "still loading", and per-seat SteamIDs for harness players who have none. */
static unsigned debug_loading;static uint64_t debug_ids[3];
static unsigned prefetch_mask,prefetch_seen;static unsigned char prefetch_tries[3];static ULONGLONG prefetch_next;
static steam_avatar *steam_entry(uint64_t id,bool create) {
    size_t i;steam_avatar *slot=NULL,*oldest=NULL;
    if(!id)return NULL;
    for(i=0;i<WL3_COUNT(steam_cache);++i) {
        if(steam_cache[i].id==id)return &steam_cache[i];
        if(!steam_cache[i].id && !slot)slot=&steam_cache[i];
        if(!oldest || steam_cache[i].gen<oldest->gen)oldest=&steam_cache[i];
    }
    if(!create)return NULL;
    if(!slot) {slot=oldest;free(slot->px);}
    memset(slot,0,sizeof(*slot));slot->id=id;return slot;
}
static void steam_retry_later(steam_avatar *e,ULONGLONG now) {
    ++e->tries;e->next_try=now+(e->tries<10?1000u:5000u);
}
/* Bottom-up RGBA32 rows into the cache entry (Unity texture order). */
static bool steam_store(steam_avatar *e,const unsigned char *rgba,int w,int h,bool top_down,const char *via) {
    size_t row=(size_t)w*4,y;unsigned char *px=(unsigned char *)malloc(row*(size_t)h);
    if(!px)return false;
    for(y=0;y<(size_t)h;++y)memcpy(px+y*row,rgba+(top_down?((size_t)h-1-y):y)*row,row);
    free(e->px);e->px=px;e->w=w;e->h=h;e->gen=++steam_gen;e->state=SA_READY;e->via=via;
    wl3_log("conversations steam avatar id=%llu ready %dx%d via=%s after %u tries",e->id,w,h,via,e->tries);
    return true;
}
/* One non-blocking attempt to read the picture from Steam's client cache. */
static int steam_fetch(steam_avatar *e,ULONGLONG now) {
    Il2CppObject *v,*ex=NULL;int handle=0,len;uint32_t w=0,h=0;bool no=false,ok,forced=false;void *args[3],*bytes;
    if(steam_api<0 || !large_avatar_m || !image_size_m || !image_rgba_m)return e->state=SA_UNAVAILABLE;
    if(debug_loading) {
        --debug_loading;handle=-1;forced=true;
        wl3_log("conversations steam avatar id=%llu TEST override: reported as still loading (%u more)",e->id,debug_loading);
    } else {
        args[0]=&e->id;v=invoke(large_avatar_m,NULL,args,&ex);
        if(ex || !v) {
            steam_api=-1;e->state=SA_UNAVAILABLE;
            wl3_log("conversations steam avatars unavailable (SteamFriends threw: no Steam API); initials kept");return e->state;
        }
        steam_api=1;handle=*(int *)unbox(v);
    }
    if(handle==-1 || handle==0) {
        /* -1: Steam is downloading it; 0: Steam does not know this user's picture yet.
         * Ask for the user's information (name and picture), at most every 10 s. */
        if(!forced && request_info_m && (!e->last_request || now>=e->last_request+10000)) {
            args[0]=&e->id;args[1]=&no;ex=NULL;invoke(request_info_m,NULL,args,&ex);e->last_request=now;
        }
        e->state=handle==-1?SA_LOADING:SA_NONE;steam_retry_later(e,now);return e->state;
    }
    args[0]=&handle;args[1]=&w;args[2]=&h;ex=NULL;v=invoke(image_size_m,NULL,args,&ex);
    ok=!ex && v && *(bool *)unbox(v) && w>=8 && h>=8 && w<=1024 && h<=1024;
    if(!ok) {e->state=SA_NONE;steam_retry_later(e,now);return e->state;}
    len=(int)(w*h*4);bytes=array_new(byte_class,(uintptr_t)len);
    if(!bytes) {e->state=SA_NONE;steam_retry_later(e,now);return e->state;}
    args[0]=&handle;args[1]=bytes;args[2]=&len;ex=NULL;v=invoke(image_rgba_m,NULL,args,&ex);
    if(ex || !v || !*(bool *)unbox(v) || !steam_store(e,(const unsigned char *)bytes+0x20,(int)w,(int)h,true,"steam")) {
        e->state=SA_NONE;steam_retry_later(e,now);return e->state;
    }
    return e->state;
}
/* SteamID of a seat on this peer: the host's identity key, the profile's user, or on a
 * guest the Steam lobby (same rule as ui_api's client_steam_id). 0 = none. */
static uint64_t lobby_steam_id(int faction) {
    void *platform=NULL,*session,*profile=NULL,*user,*v,*args[2];uint64_t lobby=0,host=0,own=0,id,target=0;bool joined=false;int i,n,matches=0;
    if(wl3_local_faction()==0 || faction==wl3_local_faction() || !lobby_count_m || !lobby_member_m)return 0;
    if(!wl3_static_get(wl3_class("InXile.WL3.Platform","PlatformManager"),"platform",&platform) || !platform)return 0;
    session=wl3_ui_get(platform,"steamSessionManager");
    wl3_ui_read(session,"isInSession",&joined);wl3_ui_read(session,"lobbyID",&lobby);wl3_ui_read(session,"remoteP2PConnectionPlayerID",&host);
    if(!joined || !lobby || !host)return 0;
    if(faction==0)return host;
    wl3_static_get(wl3_class("InXile.UI.WL3","PlayerProfileHandle"),"LocalPlayerProfile",&profile);
    user=wl3_ui_get(profile,"representedUser");wl3_ui_read(user,"<SteamUserID>k__BackingField",&own);if(!own || own==host)return 0;
    args[0]=&lobby;v=wl3_ui_unbox(wl3_ui_invoke(lobby_count_m,NULL,args));n=v?*(int *)v:0;
    if(n!=3)return 0;
    for(i=0;i<n;i++) {
        args[1]=&i;v=wl3_ui_unbox(wl3_ui_invoke(lobby_member_m,NULL,args));id=v?*(uint64_t *)v:0;
        if(id && id!=host && id!=own) {target=id;matches++;}
    }
    return matches==1?target:0;
}
static uint64_t avatar_steam_id(int faction) {
    int seat=conv_index(faction);wl3_player p[3];size_t i,n;void *profile,*user;uint64_t id=0;
    if(seat<0)return 0;
    if(debug_ids[seat])return debug_ids[seat];
    n=wl3_players_snapshot(p,3);
    for(i=0;i<n;i++)if(p[i].faction==faction && !strncmp(p[i].key,"steam:",6))return _strtoui64(p[i].key+6,NULL,10);
    profile=wl3_ui_profile(faction);user=profile?wl3_ui_get(profile,"representedUser"):NULL;
    if(user && wl3_ui_read(user,"<SteamUserID>k__BackingField",&id) && id)return id;
    return lobby_steam_id(faction);
}
/* Players who join get their pictures requested at once, not at their first
 * suggestion: every present seat, once a second, until ready or 60 tries (10 for a
 * seat whose SteamID is not known yet). Nothing to do: no managed call. */
static void avatar_prefetch(ULONGLONG now) {
    unsigned mask=present();int s;
    if(mask!=prefetch_seen) {
        for(s=0;s<3;++s)if((mask&~prefetch_seen)&conv_bit(s))prefetch_tries[s]=0;
        prefetch_mask=(prefetch_mask|(mask&~prefetch_seen))&mask;prefetch_seen=mask;
    }
    if(!prefetch_mask || now<prefetch_next || avatar_broken)return;
    prefetch_next=now+1000;
    for(s=0;s<3;++s)if(prefetch_mask&conv_bit(s)) {
        uint64_t id=avatar_steam_id(conv_faction(s));steam_avatar *e;
        if(!id) {if(++prefetch_tries[s]>=10)prefetch_mask&=~conv_bit(s);continue;}
        e=steam_entry(id,true);
        if(e && e->state!=SA_READY && e->state!=SA_UNAVAILABLE && now>=e->next_try)steam_fetch(e,now);
        if(!e || e->state==SA_READY || e->state==SA_UNAVAILABLE || ++prefetch_tries[s]>=60)prefetch_mask&=~conv_bit(s);
    }
}
static void avatar_free(uint32_t *h) {if(*h)wl3_gc_free(*h);*h=0;}
static void *avatar_obj(uint32_t h) {return h?wl3_gc_target(h):NULL;}
static void set_active(void *go,bool on) {void *args[1]={&on};if(go)wl3_ui_call(go,"SetActive",1,args);}
/* Hide every avatar (node moved, no suggestion, conversation ended or window gone).
 * They are parented under pooled response widgets, so a hidden avatar can never
 * reappear when the game reuses that widget for another conversation. */
static void avatar_hide_all(void) {
    int i;
    for(i=0;i<3;++i) {
        if(avatar[i].shown) {void *go=avatar_obj(avatar[i].go);if(wl3_ui_alive(go))set_active(go,false);avatar[i].shown=false;}
        avatar[i].placed=NULL;
    }
    avatar_watch=false;avatar_for=0;
}
static void avatar_destroy_all(void) {
    int i;
    for(i=0;i<3;++i) {
        void *go=avatar_obj(avatar[i].go),*tex=avatar_obj(avatar[i].texture),*args[1];
        if(wl3_ui_alive(go)) {args[0]=go;call(destroy_m,NULL,args);}
        if(wl3_ui_alive(tex)) {args[0]=tex;call(destroy_m,NULL,args);}
        avatar_free(&avatar[i].go);avatar_free(&avatar[i].image);avatar_free(&avatar[i].label);
        avatar_free(&avatar[i].texture);avatar_free(&avatar[i].source);memset(&avatar[i],0,sizeof(avatar[i]));
    }
    avatar_free(&avatar_window_root);avatar_watch=false;avatar_signature=0;
}
static int avatar_post(void) {
    void *iter=NULL;const MethodInfo *m;
    array_new=(void *(*)(Il2CppClass *,uintptr_t))wl3_il2cpp_export("il2cpp_array_new");
    type_object_of=(void *(*)(const void *))wl3_il2cpp_export("il2cpp_type_get_object");
    class_type_of=(const void *(*)(Il2CppClass *))wl3_il2cpp_export("il2cpp_class_get_type");
    texture_class=wl3_class("UnityEngine","Texture2D");byte_class=wl3_class("System","Byte");go_class=wl3_class("UnityEngine","GameObject");
    /* Texture2D(int,int,TextureFormat,bool mipChain,bool linear), dump.cs RVA 0x24947B0
     * (the overload SteamManagerInXile uses); LoadRawTextureData(byte[]); Apply(). */
    texture_ctor_m=wl3_ui_method_rva(texture_class,".ctor",0x24947B0);
    /* Exact, non-generic overloads: LoadRawTextureData(byte[]) - the generic
     * LoadRawTextureData<T>(NativeArray<T>) also takes one argument - and Apply(). */
    load_raw_m=typed("UnityEngine","Texture2D","LoadRawTextureData",1,"System.Byte[]");
    while(texture_class && (m=methods(texture_class,&iter))!=NULL)
        if(!strcmp(method_name(m),"Apply") && argc_of(m)==0 && !generic_method(m))apply_m=m;
    go_ctor_m=wl3_method(go_class,".ctor",1);
    /* t38: Steamworks.NET wrappers (dump.cs: GetLargeFriendAvatar 24FA160,
     * RequestUserInformation 24FAAD0, GetImageSize 2505F30, GetImageRGBA 2505EB0). */
    large_avatar_m=typed("Steamworks","SteamFriends","GetLargeFriendAvatar",1,"Steamworks.CSteamID");
    request_info_m=typed("Steamworks","SteamFriends","RequestUserInformation",2,"Steamworks.CSteamID");
    image_size_m=typed("Steamworks","SteamUtils","GetImageSize",3,"System.Int32");
    image_rgba_m=typed("Steamworks","SteamUtils","GetImageRGBA",3,"System.Int32");
    lobby_count_m=wl3_method(wl3_class("Steamworks","SteamMatchmaking"),"GetNumLobbyMembers",1);
    lobby_member_m=wl3_method(wl3_class("Steamworks","SteamMatchmaking"),"GetLobbyMemberByIndex",2);
    if(!large_avatar_m || !image_size_m || !image_rgba_m) {
        steam_api=-1;wl3_log("conversations steam avatar fetch unavailable (Steamworks metadata missing); profile pictures and initials only");
    }
    if(class_type_of && type_object_of) {
        Il2CppClass *raw=wl3_class("UnityEngine.UI","RawImage"),*layout=wl3_class("UnityEngine.UI","LayoutElement");
        rawimage_type=raw?type_object_of(class_type_of(raw)):NULL;layout_type=layout?type_object_of(class_type_of(layout)):NULL;
    }
    if(!array_new || !byte_class || !texture_ctor_m || !load_raw_m || !apply_m || !go_ctor_m || !rawimage_type || !layout_type) {
        wl3_log("conversations suggestion avatars unavailable (texture/ui metadata missing); suggestion text lines kept");
        avatar_broken=true;
    }
    return 1; /* presentation only: never blocks the conversation feature */
}
/* The player's Steam avatar pixels (RGBA32 bottom-up), or NULL. The texture the
 * game built is readable (Apply() keeps it so) - checked, never assumed. */
static void *avatar_source(int faction,int *w,int *h) {
    void *profile=wl3_ui_profile(faction),*tex=profile?wl3_ui_get(profile,"displayImage"):NULL,*v;
    if(!tex || !wl3_ui_alive(tex))return NULL;
    v=wl3_ui_unbox(wl3_ui_call(tex,"get_isReadable",0,NULL));if(!v || !*(bool *)v)return NULL;
    v=wl3_ui_unbox(wl3_ui_call(tex,"get_width",0,NULL));*w=v?*(int *)v:0;
    v=wl3_ui_unbox(wl3_ui_call(tex,"get_height",0,NULL));*h=v?*(int *)v:0;
    if(*w<8 || *h<8 || *w>1024 || *h>1024)return NULL;
    return tex;
}
/* The game's profile texture pixels for `faction` into its cache entry while that
 * texture is still alive (a scene load can unload it later; see steam_avatar). */
static bool avatar_from_profile(steam_avatar *e,int faction) {
    int w=0,h=0;void *source=avatar_source(faction,&w,&h),*pixels;
    if(!source)return false;
    pixels=wl3_ui_call(source,"GetPixels32",0,NULL);
    if(!pixels || *(uintptr_t *)((char *)pixels+0x18)!=(uintptr_t)w*(uintptr_t)h)return false;
    return steam_store(e,(const unsigned char *)pixels+0x20,w,h,false,"profile");
}
static bool avatar_texture(int i,int faction,unsigned rgb) {
    ULONGLONG now=GetTickCount64();uint64_t id=avatar_steam_id(faction);steam_avatar *e=id?steam_entry(id,true):NULL;
    int w=0,h=0;void *source=NULL,*pixels=NULL,*bytes,*tex,*args[5];const unsigned char *src=NULL;
    unsigned char ring[4],fill[4];int format=4;bool no=false;unsigned gen=0;const char *via="none";
    if(e && e->state!=SA_READY && !avatar_from_profile(e,faction) && e->state!=SA_UNAVAILABLE && now>=e->next_try)steam_fetch(e,now);
    if(e && e->state==SA_READY) {src=e->px;w=e->w;h=e->h;gen=e->gen;via=e->via;}
    else if(!e && (source=avatar_source(faction,&w,&h))!=NULL) {
        /* No SteamID but a readable profile picture (not seen in practice): as t28. */
        pixels=wl3_ui_call(source,"GetPixels32",0,NULL);
        if(pixels && *(uintptr_t *)((char *)pixels+0x18)==(uintptr_t)w*(uintptr_t)h) {src=(const unsigned char *)pixels+0x20;via="profile-uncached";}
    }
    if(avatar[i].built && avatar[i].src_id==id && avatar[i].src_gen==gen && (id || avatar_obj(avatar[i].source)==source) &&
       avatar[i].rgb==rgb && wl3_ui_alive(avatar_obj(avatar[i].texture))) {
        avatar[i].retry=e && !src && e->state!=SA_UNAVAILABLE;
        return true;
    }
    if(!src) {w=h=0;}
    ring[0]=(unsigned char)(rgb>>16);ring[1]=(unsigned char)(rgb>>8);ring[2]=(unsigned char)rgb;ring[3]=255;
    /* Fallback disc: the player colour, a little darker than the ring so the
     * white initial stays readable. */
    fill[0]=(unsigned char)(ring[0]*3/4);fill[1]=(unsigned char)(ring[1]*3/4);fill[2]=(unsigned char)(ring[2]*3/4);fill[3]=255;
    bytes=array_new(byte_class,AVATAR_TEXTURE*AVATAR_TEXTURE*4);if(!bytes)return false;
    conv_avatar_render((unsigned char *)bytes+0x20,AVATAR_TEXTURE,src,w,h,ring,fill,AVATAR_RING);
    tex=wl3_object_new(texture_class);if(!tex)return false;
    {int n=AVATAR_TEXTURE;args[0]=&n;args[1]=&n;args[2]=&format;args[3]=&no;args[4]=&no;
     if(!wl3_ui_invoke_checked(texture_ctor_m,tex,args,NULL))return false;}
    args[0]=bytes;if(!wl3_ui_invoke_checked(load_raw_m,tex,args,NULL))return false;
    if(!wl3_ui_invoke_checked(apply_m,tex,NULL,NULL))return false;
    {int bilinear=1,clamp=1;args[0]=&bilinear;wl3_ui_call(tex,"set_filterMode",1,args);args[0]=&clamp;wl3_ui_call(tex,"set_wrapMode",1,args);}
    {void *old=avatar_obj(avatar[i].texture);if(wl3_ui_alive(old)){args[0]=old;call(destroy_m,NULL,args);}}
    avatar_free(&avatar[i].texture);avatar_free(&avatar[i].source);
    avatar[i].texture=wl3_gc_handle(tex,0);avatar[i].source=(!id && source)?wl3_gc_handle(source,0):0;
    avatar[i].src_id=id;avatar[i].src_gen=gen;
    avatar[i].fallback=src==NULL;avatar[i].rgb=rgb;avatar[i].built=true;
    avatar[i].retry=e && !src && e->state!=SA_UNAVAILABLE;
    if(avatar[i].image) {void *img=avatar_obj(avatar[i].image);args[0]=tex;wl3_ui_call(img,"set_texture",1,args);}
    wl3_log("conversations suggestion avatar faction=%d source=%s %dx%d via=%s steamid=%s%llu",faction,src?"steam":"fallback",w,h,via,
            id?"":"none/",(unsigned long long)id);
    return true;
}
static bool avatar_object(int i,void *window) {
    void *go,*img,*layout,*args[2],*name;bool no=false,yes=true;
    if(avatar[i].go && wl3_ui_alive(avatar_obj(avatar[i].go)))return true;
    avatar_free(&avatar[i].go);avatar_free(&avatar[i].image);avatar_free(&avatar[i].label);
    go=wl3_object_new(go_class);if(!go)return false;
    {char n[32];sprintf_s(n,sizeof(n),"WL3SuggestAvatar%d",i);name=wl3_string_new(n);args[0]=name;}
    if(!wl3_ui_invoke_checked(go_ctor_m,go,args,NULL))return false;
    avatar[i].go=wl3_gc_handle(go,0);
    args[0]=rawimage_type;img=wl3_ui_call(go,"AddComponent",1,args);
    args[0]=layout_type;layout=wl3_ui_call(go,"AddComponent",1,args);
    if(!img || !layout)return false;
    avatar[i].image=wl3_gc_handle(img,0);
    args[0]=&yes;wl3_ui_call(layout,"set_ignoreLayout",1,args);
    args[0]=&no;wl3_ui_call(img,"set_raycastTarget",1,args);
    /* Initial for the fallback: a copy of the window's own owner label (font,
     * material), centred on the disc. */
    {void *src=F(void *,window,0x128),*label=NULL,*tr,*parent,*v;
     if(src) {args[0]=src;label=call(clone_m,NULL,args);}
     if(label) {
        float zero[2]={0,0},one[2]={1,1},size=22.0f;int center=514;
        avatar[i].label=wl3_gc_handle(label,0);
        tr=call(transform_m,label,NULL);parent=wl3_ui_call(go,"get_transform",0,NULL);
        args[0]=parent;args[1]=&no;call(setparent_m,tr,args);
        args[0]=zero;wl3_ui_call(tr,"set_anchorMin",1,args);wl3_ui_call(tr,"set_pivot",1,args);
        args[0]=one;wl3_ui_call(tr,"set_anchorMax",1,args);
        args[0]=zero;wl3_ui_call(tr,"set_sizeDelta",1,args);call(setposition_m,tr,args);
        {float pivot[2]={0.5f,0.5f};args[0]=pivot;wl3_ui_call(tr,"set_pivot",1,args);}
        args[0]=&size;call(fontsize_m,label,args);
        args[0]=&no;wl3_ui_call(label,"set_enableAutoSizing",1,args);wl3_ui_call(label,"set_enableWordWrapping",1,args);wl3_ui_call(label,"set_raycastTarget",1,args);
        args[0]=&center;wl3_ui_call(label,"set_alignment",1,args);
        {wl3_ui_color white={1,1,1,1};args[0]=&white;wl3_ui_call(label,"set_color",1,args);}
        v=wl3_ui_call(label,"get_gameObject",0,NULL);set_active(v,true);
     }}
    return true;
}
/* Place avatar i under `target` (a response widget, or the Continue prompt) at
 * stack position k. Right end of a row / left of Continue, growing leftwards. */
static void avatar_place(int i,void *target,int k,bool row,int faction,void *window,int node) {
    void *go=avatar_obj(avatar[i].go),*tr,*parent,*args[2];bool no=false;int layer;
    float anchor[2],pivot[2],pos[2],size[2],d;
    tr=wl3_ui_call(go,"get_transform",0,NULL);parent=wl3_ui_call(target,"get_transform",0,NULL);
    if(!tr || !parent)return;
    args[0]=parent;args[1]=&no;call(setparent_m,tr,args);
    {void *pgo=wl3_ui_call(target,"get_gameObject",0,NULL),*v;
     if(!pgo)pgo=target; /* the Continue keybind container is a GameObject */
     v=wl3_ui_unbox(wl3_ui_call(pgo,"get_layer",0,NULL));
     layer=v?*(int *)v:5;args[0]=&layer;wl3_ui_call(go,"set_layer",1,args);
     if(avatar[i].label){void *lgo=wl3_ui_call(avatar_obj(avatar[i].label),"get_gameObject",0,NULL);wl3_ui_call(lgo,"set_layer",1,args);}}
    /* Size follows the row: the canvas scaler's units differ per window, so a fixed
     * size was ~8 px at 960x540 in the first live test. RectTransform.rect.height of
     * the row (or the Continue button) sets the diameter. */
    {float height=0.0f,font=0.0f;void *rv,*label=row?F(void *,target,0x20):NULL; /* responseLabel */
     /* Measured live at 960x540: 0.7 x the row's own rect (its text line) = 10 px,
      * 0.78 x highlightRectTransform = 40 px over the text; the visible row box is
      * ~24 px. The response font size does not grow with wrapped lines, so a row's
      * avatar is 1.7 x the response font size (~20 px there, 0.8 of the box). */
     if(label) {rv=wl3_ui_unbox(wl3_ui_call(label,"get_fontSize",0,NULL));if(rv)font=*(float *)rv;}
     if(font>=4.0f) {height=font;d=font*AVATAR_ROW;}
     else {
        /* Continue prompt (or a row without a label): measured live, its rect is
         * ~26 px high at 960x540 and 1.4 x that (37 px) was too big; 0.75 x ~ the
         * row avatars' ~20 px. */
        rv=wl3_ui_unbox(wl3_ui_call(parent,"get_rect",0,NULL));height=rv?((float *)rv)[3]:0.0f;d=height*(row?1.4f:0.75f);
     }
     avatar[i].provisional=!(height>=1.0f) && avatar[i].tries<8;
     avatar[i].tries=height>=1.0f?0:(unsigned char)(avatar[i].tries+1);
     if(!(d>=12.0f))d=12.0f;if(d>200.0f)d=200.0f;size[0]=size[1]=d;}
    /* Rows: inside the row box at its right end, growing leftwards. Continue: just
     * left of the prompt's mouse icon (its rect reaches well past the text on the
     * right), growing leftwards too. */
    anchor[0]=row?1.0f:0.0f;anchor[1]=0.5f;pivot[0]=1.0f;pivot[1]=0.5f;
    pos[0]=row?-d*AVATAR_INSET-(float)k*d*(1.0f+AVATAR_GAP):-d*AVATAR_GAP-(float)k*d*(1.0f+AVATAR_GAP);
    pos[1]=0.0f;
    args[0]=anchor;wl3_ui_call(tr,"set_anchorMin",1,args);wl3_ui_call(tr,"set_anchorMax",1,args);
    args[0]=pivot;wl3_ui_call(tr,"set_pivot",1,args);
    args[0]=size;wl3_ui_call(tr,"set_sizeDelta",1,args);
    args[0]=pos;call(setposition_m,tr,args);
    {float one[3]={1,1,1};args[0]=one;wl3_ui_call(tr,"set_localScale",1,args);}
    {void *img=avatar_obj(avatar[i].image),*tex=avatar_obj(avatar[i].texture);args[0]=tex;wl3_ui_call(img,"set_texture",1,args);}
    if(avatar[i].label) {
        void *label=avatar_obj(avatar[i].label),*lgo=wl3_ui_call(label,"get_gameObject",0,NULL);
        if(avatar[i].fallback) {
            char display[64],text[2];float font=d*0.6f;wl3_ui_utf8(wl3_ui_display_name(faction),display,sizeof(display));
            args[0]=&font;call(fontsize_m,label,args);
            text[0]=conv_avatar_initial(display,conv_index(faction)+1);text[1]=0;
            if(avatar[i].initial!=text[0]){args[0]=wl3_string_new(text);call(text_m,label,args);avatar[i].initial=text[0];}
        }
        set_active(lgo,avatar[i].fallback);
    }
    (void)window;avatar[i].node=row?node:-1;
    set_active(go,true);avatar[i].shown=true;
}
static bool go_active(void *go) {void *v=go?wl3_ui_unbox(wl3_ui_call(go,"get_activeInHierarchy",0,NULL)):NULL;return v && *(bool *)v;}
/* "Suggests continue": next to the visible Continue prompt. The keybind container
 * (+0x118, the "[mouse] CONTINUE" label) is what players see; the continue button
 * (+0x110) is a large click area whose right edge can sit off the visible text. */
static void *avatar_continue_target(void *window) {
    void *c=F(void *,window,0x118),*b;
    if(go_active(c))return c;
    b=F(void *,window,0x120);                 /* switchToResponsesButton */
    if(b && go_active(wl3_ui_call(b,"get_gameObject",0,NULL)))return b;
    b=F(void *,window,0x110);                 /* continueButton */
    if(b && go_active(wl3_ui_call(b,"get_gameObject",0,NULL)))return b;
    return NULL;
}
/* Layout signature of what the avatars hang on: response list contents and
 * which view the window shows. Raw reads only (the tick calls this). */
static uintptr_t avatar_layout_signature(void *window) {
    void *list=F(void *,window,0x1a0),*items;uintptr_t sig=(uintptr_t)window;int n;
    sig=sig*31u+(uintptr_t)F(bool,window,0x1d1);
    if(list && list_layout==1) {
        n=F(int,list,0x18);items=F(void *,list,0x10);sig=sig*31u+(uintptr_t)(unsigned)n;
        if(items && n>0 && (size_t)n<=F(size_t,items,0x18))sig=sig*31u+(uintptr_t)F(void *,items,0x20);
    }
    return sig;
}
/* Returns true when avatars represent the suggestions (the caller then omits
 * the text lines); false keeps the t09 text lines as the fallback. */
static bool avatar_update(void *window,conv_record *r) {
    void *w[32];int n,i,j,k[33],cont_k=0;bool any=false;
    if(avatar_broken || !window)return false;
    if(avatar_obj(avatar_window_root)!=window) {
        /* A new window (scene change): objects of the old one are gone with it. */
        if(avatar_window_root)avatar_destroy_all();
        avatar_window_root=wl3_gc_handle(window,0);
    }
    n=response_widgets(window,w,32);memset(k,0,sizeof(k));
    for(i=0;i<3;++i) {
        int faction=conv_faction(i);void *target=NULL;bool row=false;wl3_ui_color c;unsigned rgb;
        if(!r || !((r->seats.suggested&r->seats.members)&conv_bit(i))) {
            if(avatar[i].shown){void *go=avatar_obj(avatar[i].go);if(wl3_ui_alive(go))set_active(go,false);avatar[i].shown=false;}
            avatar[i].placed=NULL;continue;
        }
        for(j=0;j<n;++j)if(F(int,w[j],0x94)==r->seats.suggestion[i]) {
            void *go=wl3_ui_call(w[j],"get_gameObject",0,NULL),*v=go?wl3_ui_unbox(wl3_ui_call(go,"get_activeInHierarchy",0,NULL)):NULL;
            if(v && *(bool *)v){target=w[j];row=true;}
            break;
        }
        if(!target)target=avatar_continue_target(window);
        if(!target) {if(avatar[i].shown){set_active(avatar_obj(avatar[i].go),false);avatar[i].shown=false;}avatar[i].placed=NULL;any=true;continue;}
        if(!wl3_ui_player_color(faction,&c)) {c.r=c.g=c.b=1.0f;}
        rgb=((unsigned)(c.r*255.0f)&255u)<<16|((unsigned)(c.g*255.0f)&255u)<<8|((unsigned)(c.b*255.0f)&255u);
        if(!avatar_object(i,window) || !avatar_texture(i,faction,rgb)) {
            wl3_log("conversations suggestion avatar construction failed faction=%d; text lines restored",faction);
            avatar_destroy_all();avatar_broken=true;return false;
        }
        {int kk=row?k[j]++:cont_k++;
         /* State packets (hover previews included) refresh the panel often; an
          * avatar already shown at the same spot with the same picture stays. */
         if(!(avatar[i].shown && !avatar[i].provisional && avatar[i].placed==target && avatar[i].placed_k==kk && avatar[i].placed_texture==avatar[i].texture &&
              wl3_ui_alive(avatar_obj(avatar[i].go)))) {
            avatar_place(i,target,kk,row,faction,window,r->seats.suggestion[i]);
            avatar[i].placed=target;avatar[i].placed_k=kk;avatar[i].placed_texture=avatar[i].texture;
         }}
        any=true;
    }
    avatar_watch=any;avatar_signature=any?avatar_layout_signature(window):0;avatar_for=any && r?r->id:0;
    return true;
}
/* 250 ms tick: the response widgets are created when the player opens the
 * responses (OnSwitchToPlayerResponsesClicked), which raises no event we hook;
 * re-place the avatars when the window's layout changed. */
static void avatar_poll(void) {
    void *window=NULL;int i;bool again=false;ULONGLONG now;
    if(!avatar_watch || !window_class || !wl3_static_get(window_class,"Instance",&window) || !window)return;
    for(i=0;i<3;++i)again|=avatar[i].shown && avatar[i].provisional;
    /* t38: a shown fallback disc for a player with a SteamID asks Steam again (1 s,
     * after 10 tries 5 s apart) and is redrawn in place once the picture is there. */
    now=GetTickCount64();
    for(i=0;i<3;++i)if(avatar[i].shown && avatar[i].retry) {
        steam_avatar *e=steam_entry(avatar[i].src_id,false);
        if(e && e->state!=SA_READY && e->state!=SA_UNAVAILABLE && now>=e->next_try)steam_fetch(e,now);
        if(e && e->state==SA_READY)again=true;
        if(!e || e->state==SA_UNAVAILABLE)avatar[i].retry=false;
    }
    if(again || avatar_layout_signature(window)!=avatar_signature)update_panel();
}
/* conv_state evidence (DEBUG harness): what each seat's avatar shows and where. */
static void avatar_dump(const wl3_harness_writer *out) {
    int i,k;out->json(",\"avatars\":{\"broken\":%s,\"for\":\"%llu\",\"seats\":[",avatar_broken?"true":"false",(unsigned long long)avatar_for);
    for(i=0;i<3;++i)out->json("%s{\"faction\":%d,\"shown\":%s,\"fallback\":%s,\"initial\":\"%c\",\"node\":%d,\"ring\":\"%06X\",\"steamId\":\"%llu\",\"generation\":%u,\"retry\":%s}",i?",":"",conv_faction(i),
        avatar[i].shown?"true":"false",avatar[i].fallback?"true":"false",avatar[i].initial?avatar[i].initial:'-',avatar[i].node,avatar[i].rgb,
        (unsigned long long)avatar[i].src_id,avatar[i].src_gen,avatar[i].retry?"true":"false");
    out->json("],\"steamApi\":%d,\"cache\":[",steam_api);
    for(i=0,k=0;i<(int)WL3_COUNT(steam_cache);++i)if(steam_cache[i].id)
        out->json("%s{\"id\":\"%llu\",\"state\":%d,\"w\":%d,\"h\":%d,\"generation\":%u,\"tries\":%u,\"via\":\"%s\"}",k?",":"",
                  (unsigned long long)steam_cache[i].id,steam_cache[i].state,steam_cache[i].w,steam_cache[i].h,steam_cache[i].gen,steam_cache[i].tries,
                  steam_cache[i].via?steam_cache[i].via:""),++k;
    out->json("]}");
}
/* Debug-only bridges (conv_debugcmd conv_avatar, local harness). The harness's three
 * instances share one Steam account and their remote players have no SteamID, so the
 * Steam path is proven with explicit IDs and a "still loading" override. */
int wl3_conversation_avatar_fetch(uint64_t id,const unsigned char **px,int *w,int *h,unsigned *tries) {
    steam_avatar *e;
    if(!wl3_feature_active(&conversations) || !id || !(e=steam_entry(id,true)))return -1;
    free(e->px);e->px=NULL;e->w=e->h=0;e->state=SA_UNKNOWN;e->next_try=0;e->via=NULL;
    steam_fetch(e,GetTickCount64());
    *px=e->px;*w=e->w;*h=e->h;if(tries)*tries=e->tries;
    return e->state;
}
void wl3_conversation_avatar_loading(unsigned count) {debug_loading=count;}
bool wl3_conversation_avatar_override(int faction,uint64_t id) {
    int seat=conv_index(faction);if(seat<0)return false;debug_ids[seat]=id;
    wl3_log("conversations steam avatar TEST override seat=%d steamid=%llu",faction,(unsigned long long)id);return true;
}
void wl3_conversation_avatar_flush(void) {
    size_t i;for(i=0;i<WL3_COUNT(steam_cache);++i){free(steam_cache[i].px);memset(&steam_cache[i],0,sizeof(steam_cache[i]));}
    if(steam_api>0)steam_api=0;
}
uint64_t wl3_conversation_avatar_steam_id(int faction) {return wl3_feature_active(&conversations)?avatar_steam_id(faction):0;}
#else
typedef int conv_avatar_embedded_translation_unit;
#endif

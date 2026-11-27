/* t03-lobby: evidence and integration contract in docs/LOBBY.md. */
#include <stdint.h>
#include <stddef.h>
#include <string.h>

/* Pure policy, also compiled directly by test_lobby.c. Explicit invalid targets
 * never fall back to another guest. Zero requests the first non-owner member. */
uint64_t wl3_lobby_choose_guest(const uint64_t *members,size_t count,uint64_t owner,uint64_t requested) {
    size_t i;
    if(!members || !owner || requested==owner)return 0;
    for(i=0;i<count;i++)
        if(members[i] && members[i]!=owner && (!requested || members[i]==requested))return members[i];
    return 0;
}
int wl3_lobby_count_present(void *const *members,size_t count,const void *exclude) {
    size_t i;int result=0;
    for(i=0;i<count;i++)if(members[i] && members[i]!=exclude)++result;
    return result;
}
int wl3_lobby_version_matches(const uint16_t *a,size_t na,const uint16_t *b,size_t nb) {
    return a && b && na && na==nb && memcmp(a,b,na*sizeof(*a))==0;
}

#ifndef WL3_LOBBY_LOGIC_ONLY
#include "../game/fields.h"
#include "../game/protocol.h"
#include <stdio.h>
#include <string.h>

static wl3_feature lobby_capacity;
typedef void (*object_fn)(void *,const MethodInfo *);
typedef void (*pair_fn)(void *,void *,const MethodInfo *);
typedef Il2CppString *(*version_fn)(const MethodInfo *);
typedef int (*count_fn)(void *,const MethodInfo *);
typedef void *(*item_fn)(void *,int,const MethodInfo *);
typedef void *(*connections_fn)(const MethodInfo *);
typedef int32_t (*length_fn)(Il2CppString *);
typedef const wchar_t *(*chars_fn)(Il2CppString *);
typedef uint64_t (*owner_fn)(uint64_t,const MethodInfo *);
typedef int (*members_fn)(uint64_t,const MethodInfo *);
typedef uint64_t (*member_fn)(uint64_t,int,const MethodInfo *);
typedef unsigned char (*data_fn)(uint64_t,Il2CppString *,Il2CppString *,const MethodInfo *);
typedef Il2CppString *(*get_data_fn)(uint64_t,Il2CppString *,const MethodInfo *);
typedef void (*leave_fn)(void *,uint64_t,const MethodInfo *);
static object_fn steam_config_original,pc_config_original,awake_original,kick_original;
static pair_fn disconnect_original,reported_original;
static pair_fn gog_leave_original,kick_player_original;
static leave_fn leave_original;
static version_fn version_original;
static connections_fn connections;
static length_fn string_length;
static chars_fn string_chars;
static owner_fn lobby_owner;
static members_fn lobby_members;
static member_fn lobby_member;
static data_fn lobby_data;
static get_data_fn lobby_get_data;
static const MethodInfo *get_data_m;
static const MethodInfo *connections_m,*owner_m,*members_m,*member_m,*data_m;
static Il2CppClass *profile_class,*steam_user_class,*remote_voice_class;
static const MethodInfo *galaxy_equal_m,*kick_player_m;
typedef unsigned char (*equal_fn)(void *,void *,const MethodInfo *);
static equal_fn galaxy_equal;
static pair_fn kick_player;
static const MethodInfo *server_active_m;
typedef unsigned char (*active_fn)(const MethodInfo *);
static active_fn server_active;

static int live_count(void *collection,const void *exclude) {
    const MethodInfo *cm,*im; count_fn cf; item_fn item;
    void *slots[1024];int n,i;
    if(!collection)return -1;
    cm=wl3_method(*(Il2CppClass **)collection,"get_Count",0);
    im=wl3_method(*(Il2CppClass **)collection,"get_Item",1);
    if(!cm || !im)return -1;
    cf=(count_fn)wl3_method_pointer(cm);item=(item_fn)wl3_method_pointer(im);
    if(!cf || !item)return -1;
    n=cf(collection,cm);
    if(n<0 || n>1024)return -1;
    for(i=0;i<n;i++)slots[i]=item(collection,i,im);
    return wl3_lobby_count_present(slots,(size_t)n,exclude);
}
/* Only this ConnectionStage call is redirected; shared generic getter is intact. */
static int stage_count_detour(void *collection,const MethodInfo *method) {
    int n;
    if(!wl3_feature_active(&lobby_capacity))return ((count_fn)wl3_rva(0x27ADEE0))(collection,method);
    n=live_count(collection,NULL);
    if(n<0){wl3_log("lobby_capacity cannot enumerate connections; rejecting admission");return 4;}
    wl3_log("lobby_capacity admission live connections=%d limit=3",n);
    return n;
}
static Il2CppString *version_detour(const MethodInfo *method) {
    Il2CppString *base=version_original(method),*result;
    char text[1024],suffix[64];int bytes,n;
    if(!wl3_feature_active(&lobby_capacity))return base;
    n=base?string_length(base):0;
    bytes=n>0?WideCharToMultiByte(CP_UTF8,0,string_chars(base),n,text,960,NULL,NULL):0;
    if(bytes<=0){wl3_log("lobby_capacity version read failed; incompatible sentinel");return wl3_string_new("invalid+3p-unavailable");}
    wl3_protocol_suffix(suffix);strcpy_s(text+bytes,sizeof(text)-(size_t)bytes,suffix);
    result=wl3_string_new(text);
    return result;
}
static void measure_capacity(void *manager,const char *where,int raise) {
    int old;
    if(!manager)return;
    old=WL3_FIELD(int,manager,0x6C);
    if(raise && old<3)WL3_FIELD(int,manager,0x6C)=3;
    wl3_log("lobby_capacity %s m_MaxConnections=%d effective=%d",where,old,WL3_FIELD(int,manager,0x6C));
}
static void steam_config_detour(void *self,const MethodInfo *m) {
    if(wl3_feature_active(&lobby_capacity))measure_capacity(WL3_FIELD(void *,self,0x10),"Steam host config",1);
    steam_config_original(self,m);
}
static void pc_config_detour(void *self,const MethodInfo *m) {
    if(wl3_feature_active(&lobby_capacity))measure_capacity(WL3_FIELD(void *,self,0x10),"Direct host config",1);
    pc_config_original(self,m);
}
static void awake_detour(void *self,const MethodInfo *m) {
    if(wl3_feature_active(&lobby_capacity)) {
        Il2CppString *v;char buf[1024];int len;
        measure_capacity(self,"NetworkManager.Awake prefab",0);
        v=version_detour(NULL);
        len=v?WideCharToMultiByte(CP_UTF8,0,string_chars(v),string_length(v),buf,1023,NULL,NULL):0;
        buf[len]=0;wl3_log("lobby_capacity MP version=%s",buf);
    }
    awake_original(self,m);
}
static void leave_detour(void *self,uint64_t remote,const MethodInfo *m) {
    if(wl3_feature_active(&lobby_capacity) && WL3_FIELD(int,self,0xBC)==0 &&
       remote!=WL3_FIELD(uint64_t,self,0x38)) {
        wl3_log("lobby_capacity guest %llu left; cached owner stays connected",(unsigned long long)remote);
        return; /* star topology: client has no transport connection to that guest */
    }
    leave_original(self,remote,m);
    if(wl3_feature_active(&lobby_capacity) && WL3_FIELD(int,self,0xBC)==1) {
        /* Vanilla only clears LK_KICKID when the lobby shrinks to one member.
         * Clear a departing kick target even when the second guest remains. */
        Il2CppString *key=wl3_string_new("LK_KICKID"),*value,*empty;
        uint32_t root;char id[32];wchar_t wide[32];int len;
        if(!key)return;
        root=wl3_gc_handle((Il2CppObject *)key,0);if(!root)return;
        value=lobby_get_data(WL3_FIELD(uint64_t,self,0xA8),key,get_data_m);
        _snprintf_s(id,sizeof(id),_TRUNCATE,"%llu",(unsigned long long)remote);
        len=MultiByteToWideChar(CP_UTF8,0,id,-1,wide,32)-1;
        if(value && len>0 && wl3_lobby_version_matches((const uint16_t *)string_chars(value),
           (size_t)string_length(value),(const uint16_t *)wide,(size_t)len)) {
            empty=wl3_string_new("");key=(Il2CppString *)wl3_gc_target(root);
            if(empty)wl3_log("lobby_capacity cleared departing kick target=%s result=%d",id,
                lobby_data(WL3_FIELD(uint64_t,self,0xA8),key,empty,data_m));
        }
        wl3_gc_free(root);
    }
}
static void gog_leave_detour(void *self,void *remote,const MethodInfo *m) {
    if(wl3_feature_active(&lobby_capacity) && WL3_FIELD(int,self,0xF0)==0 &&
       !galaxy_equal(remote,WL3_FIELD(void *,self,0x20),galaxy_equal_m)) {
        wl3_log("lobby_capacity GOG guest left; cached owner stays connected");return;
    }
    gog_leave_original(self,remote,m);
}
static void disconnect_detour(void *self,void *conn,const MethodInfo *m) {
    if(wl3_feature_active(&lobby_capacity) && live_count(connections(connections_m),conn)>=2) {
        wl3_log("lobby_capacity guest disconnected; preserving host and remaining guest");return;
    }
    disconnect_original(self,conn,m);
}
/* Explicit target API for t10-ui. 0 target selects first non-owner member. */
int wl3_lobby_kick_steam(void *session,uint64_t requested) {
    uint64_t ids[64],owner,lobby,target;int count,i;char id[32];
    Il2CppString *key,*value;uint32_t key_root;
    if(!wl3_feature_active(&lobby_capacity) || !session)return 0;
    if(WL3_FIELD(int,session,0xBC)!=1){wl3_log("lobby_capacity kick refused: not host");return 0;}
    lobby=WL3_FIELD(uint64_t,session,0xA8);owner=lobby_owner(lobby,owner_m);
    count=lobby_members(lobby,members_m);
    if(count<1 || count>64){wl3_log("lobby_capacity kick refused: member count=%d",count);return 0;}
    for(i=0;i<count;i++)ids[i]=lobby_member(lobby,i,member_m);
    target=wl3_lobby_choose_guest(ids,(size_t)count,owner,requested);
    if(!target){wl3_log("lobby_capacity kick refused: absent/owner target=%llu",(unsigned long long)requested);return 0;}
    _snprintf_s(id,sizeof(id),_TRUNCATE,"%llu",(unsigned long long)target);
    key=wl3_string_new("LK_KICKID");if(!key)return 0;
    key_root=wl3_gc_handle((Il2CppObject *)key,0);if(!key_root)return 0;
    value=wl3_string_new(id);key=(Il2CppString *)wl3_gc_target(key_root);
    i=value?lobby_data(lobby,key,value,data_m):0;wl3_gc_free(key_root);
    wl3_log("lobby_capacity kick target=%s SetLobbyData=%d",id,i);return i;
}
void *wl3_lobby_profile_user(void *profile) {
    if(!wl3_feature_active(&lobby_capacity) || !profile || *(Il2CppClass **)profile!=profile_class)return NULL;
    return WL3_FIELD(void *,profile,0x38);
}
/* Explicit RemoteVoicePlayerState; reject local/foreign objects rather than mute
 * whichever player happens to be first in the global voice list. */
int wl3_lobby_mute_voice(void *voice,int muted) {
    const MethodInfo *m;typedef void (*mute_fn)(void *,unsigned char,const MethodInfo *);
    if(!wl3_feature_active(&lobby_capacity) || !voice || *(Il2CppClass **)voice!=remote_voice_class)return 0;
    m=wl3_method(remote_voice_class,"set_IsLocallyMuted",1);if(!m)return 0;
    ((mute_fn)wl3_method_pointer(m))(voice,(unsigned char)(muted!=0),m);return 1;
}
static void kick_detour(void *self,const MethodInfo *m) {
    void *profile=NULL,*user;uint64_t target=0;
    if(!wl3_feature_active(&lobby_capacity)){kick_original(self,m);return;}
    if(wl3_static_get(profile_class,"RemotePlayerProfile",&profile)) {
        user=wl3_lobby_profile_user(profile);
        if(user && *(Il2CppClass **)user==steam_user_class)target=WL3_FIELD(uint64_t,user,0x10);
    }
    (void)wl3_lobby_kick_steam(self,target);
}
/* Direct-connect and per-guest UI target path. Vanilla OnServerKickPlayer is a
 * log-only stub; OnServerKickFromLobby already removes/disconnects one reference. */
int wl3_lobby_kick_player(void *manager,void *player) {
    void *conn;int state;
    if(!wl3_feature_active(&lobby_capacity) || !manager || !player)return 0;
    if(!server_active(server_active_m)){wl3_log("lobby_capacity targeted kick refused: not server");return 0;}
    state=WL3_FIELD(int,player,0x10);
    if(state<1 || state>3){wl3_log("lobby_capacity targeted lobby kick refused: reference state=%d",state);return 0;}
    conn=WL3_FIELD(void *,player,0x20);
    if(!conn || WL3_FIELD(int,conn,0x60)<=0){wl3_log("lobby_capacity targeted kick refused: host/missing connection");return 0;}
    wl3_log("lobby_capacity targeted kick connection=%d",WL3_FIELD(int,conn,0x60));
    kick_player(manager,player,kick_player_m);return 1;
}
static void kick_player_detour(void *self,void *player,const MethodInfo *m) {
    if(!wl3_feature_active(&lobby_capacity)){kick_player_original(self,player,m);return;}
    (void)wl3_lobby_kick_player(self,player);
}
static void reported_detour(void *self,void *player,const MethodInfo *m) {
    Il2CppString *expected,*actual;int mismatch;uint32_t root;
    if(!wl3_feature_active(&lobby_capacity) || !player){reported_original(self,player,m);return;}
    expected=version_detour(NULL);actual=WL3_FIELD(Il2CppString *,player,0x68);
    mismatch=!wl3_lobby_version_matches(actual?(const uint16_t *)string_chars(actual):NULL,
        actual?(size_t)string_length(actual):0,expected?(const uint16_t *)string_chars(expected):NULL,
        expected?(size_t)string_length(expected):0);
    if(!mismatch){reported_original(self,player,m);return;}
    /* Vanilla mismatch disconnects the LOCAL reference. Its approval-rejected
     * branch instead disconnects this player, removes it, and completes yield. */
    root=actual?wl3_gc_handle((Il2CppObject *)actual,0):0;
    if(actual && !root){wl3_log("lobby_capacity cannot root rejected version");return;}
    WL3_FIELD(int,player,0x14)=3;
    wl3_store_reference((Il2CppObject *)player,(void **)((char *)player+0x68),expected);
    wl3_log("lobby_capacity version mismatch: rejecting offending player through approval path");
    reported_original(self,player,m);
    actual=root?(Il2CppString *)wl3_gc_target(root):NULL;
    wl3_store_reference((Il2CppObject *)player,(void **)((char *)player+0x68),actual);
    if(root)wl3_gc_free(root);
}

static int lobby_post(void) {
    Il2CppClass *steam=wl3_class("Steamworks","SteamMatchmaking");
    Il2CppClass *server=wl3_class("UnityEngine.Networking","NetworkServer");
    Il2CppClass *galaxy=wl3_class("Galaxy.Api","GalaxyID");
    Il2CppClass *manager=wl3_class("InXile.WL3.NetCode.LobbySystems","LobbyManager2");
    profile_class=wl3_class("InXile.UI.WL3","PlayerProfileHandle");
    steam_user_class=wl3_class("InXile.WL3.Steam","WL3SteamUser");
    remote_voice_class=wl3_class("Dissonance","RemoteVoicePlayerState");
    string_length=(length_fn)wl3_il2cpp_export("il2cpp_string_length");
    string_chars=(chars_fn)wl3_il2cpp_export("il2cpp_string_chars");
    if(!steam || !server || !galaxy || !manager || !profile_class || !steam_user_class || !remote_voice_class || !string_length || !string_chars)return 0;
    if(!wl3_il2cpp_export("il2cpp_gc_wbarrier_set_field") || !wl3_il2cpp_export("il2cpp_gchandle_new") ||
       !wl3_il2cpp_export("il2cpp_gchandle_get_target") || !wl3_il2cpp_export("il2cpp_gchandle_free"))return 0;
    galaxy_equal_m=wl3_method(galaxy,"op_Equality",2);kick_player_m=wl3_method(manager,"OnServerKickFromLobby",1);
    if(!galaxy_equal_m || !kick_player_m)return 0;
    galaxy_equal=(equal_fn)wl3_method_pointer(galaxy_equal_m);kick_player=(pair_fn)wl3_method_pointer(kick_player_m);
    connections_m=wl3_method(server,"get_connections",0);owner_m=wl3_method(steam,"GetLobbyOwner",1);
    server_active_m=wl3_method(server,"get_active",0);
    members_m=wl3_method(steam,"GetNumLobbyMembers",1);member_m=wl3_method(steam,"GetLobbyMemberByIndex",2);
    data_m=wl3_method(steam,"SetLobbyData",3);
    get_data_m=wl3_method(steam,"GetLobbyData",2);
    if(!connections_m || !owner_m || !members_m || !member_m || !data_m || !get_data_m || !server_active_m)return 0;
    server_active=(active_fn)wl3_method_pointer(server_active_m);
    connections=(connections_fn)wl3_method_pointer(connections_m);lobby_owner=(owner_fn)wl3_method_pointer(owner_m);
    lobby_members=(members_fn)wl3_method_pointer(members_m);lobby_member=(member_fn)wl3_method_pointer(member_m);
    lobby_data=(data_fn)wl3_method_pointer(data_m);
    lobby_get_data=(get_data_fn)wl3_method_pointer(get_data_m);
    wl3_log("lobby_capacity resolved; MP suffix=+3p; runtime prefab measured at NetworkManager.Awake");
    return connections && lobby_owner && lobby_members && lobby_member && lobby_data && lobby_get_data && server_active && galaxy_equal && kick_player;
}

/* GENERATED DECLARATIONS */
static const unsigned char steam_lobby_size_bytes[]={0x45,0x33,0xc0,0x8b,0xcd,0x41,0x8d,0x50,0x02,0x48,0x8b,0x5c,0x24,0x30};
static const unsigned char steam_lobby_size_new[]={0x03};
static const unsigned char gog_lobby_size_bytes[]={0x41,0xb8,0x02,0x00,0x00,0x00,0x41,0x8b,0xd6,0x49,0x8b,0x8a,0x98,0x01,0x00,0x00};
static const unsigned char gog_lobby_size_new[]={0x03};
static const unsigned char server_player_cap_bytes[]={0x83,0xf8,0x02,0x7e,0x1d,0x48,0x85,0xff,0x0f,0x84,0xb5,0x00,0x00,0x00};
static const wl3_fixup server_player_cap_fix[]={{4,5,WL3_REL8},{10,14,WL3_REL32}};
static const unsigned char server_player_cap_new[]={0x03};
static const unsigned char stage_connection_cap_bytes[]={0x83,0xf8,0x02,0x0f,0x8f,0x2c,0x04,0x00,0x00};
static const wl3_fixup stage_connection_cap_fix[]={{5,9,WL3_REL32}};
static const unsigned char stage_connection_cap_new[]={0x03};
static const unsigned char empty_slot_bytes[]={0x83,0xff,0x01,0x0f,0x85,0xb1,0x00,0x00,0x00};
static const wl3_fixup empty_slot_fix[]={{5,9,WL3_REL32}};
static const unsigned char empty_slot_new[]={0x83,0xff,0x03,0x0f,0x8d};
static const unsigned char guest_options_bytes[]={0x83,0xff,0x02,0x48,0x8b,0xcb,0x0f,0x94,0xc2,0x45,0x33,0xc0};
static const unsigned char guest_options_new[]={0x9d};
static const unsigned char invite_slot_bytes[]={0x83,0x79,0x18,0x01,0x48,0x8b,0x5c,0x24,0x30,0x0f,0x9e,0xc0};
static const unsigned char invite_slot_new[]={0x02};
static const unsigned char stage_live_count_bytes[]={0x48,0x8b,0x15,0xc1,0x8c,0xc6,0x02,0x48,0x8b,0xc8,0xe8,0x31,0x23,0x80,0x01};
static const wl3_fixup stage_live_count_fix[]={{3,7,WL3_RIP32},{11,15,WL3_REL32}};
static const unsigned char version_bytes[]={0x33,0xc9,0xe9,0x39,0x78,0x50,0x01};
static const wl3_fixup version_fix[]={{3,7,WL3_REL32}};
static const unsigned char steam_config_bytes[]={0x40,0x56,0x48,0x83,0xec,0x20,0x80,0x3d,0x4d,0xf4,0x5b,0x02,0x00,0x48,0x8b,0xf1};
static const unsigned char pc_config_bytes[]={0x40,0x53,0x48,0x83,0xec,0x20,0x80,0x3d,0x7b,0xfb,0x5b,0x02,0x00,0x48,0x8b,0xd9};
static const unsigned char awake_bytes[]={0x33,0xd2,0xe9,0x69,0x0a,0x00,0x00};
static const wl3_fixup awake_fix[]={{3,7,WL3_REL32}};
static const unsigned char leave_bytes[]={0x40,0x55,0x48,0x83,0xec,0x40,0x48,0x8d,0x6c,0x24,0x20,0x48,0xc7,0x45,0x08,0xfe,0xff,0xff,0xff,0x48,0x89,0x5d,0x30,0x48,0x89,0x7d,0x38,0x48,0x8b,0xda,0x48,0x8b,0xf9,0x80,0x3d,0xdf,0x40,0x0e,0x03,0x00,0x75,0x12,0x8b,0x0d,0xd0,0xd6,0x91,0x02};
static const unsigned char kick_bytes[]={0x40,0x53,0x48,0x83,0xec,0x20,0x80,0x3d,0xe3,0x5b,0x0e,0x03,0x00,0x48,0x8b,0xd9};
static const unsigned char disconnect_bytes[]={0x48,0x89,0x5c,0x24,0x08,0x48,0x89,0x74,0x24,0x10,0x57,0x48,0x83,0xec,0x20,0x80,0x3d,0x3e,0xb4,0xf5,0x02,0x00};
static const unsigned char reported_bytes[]={0x40,0x53,0x55,0x57,0x48,0x83,0xec,0x20,0x80,0x3d,0x20,0xcd,0xc4,0x02,0x00,0x48,0x8b,0xda};
static const unsigned char gog_leave_bytes[]={0x40,0x55,0x48,0x83,0xec,0x40,0x48,0x8d,0x6c,0x24,0x20,0x48,0xc7,0x45,0x08,0xfe,0xff,0xff,0xff,0x48,0x89,0x5d,0x30,0x48,0x89,0x7d,0x38,0x48,0x8b,0xfa,0x48,0x8b,0xd9,0x80,0x3d,0x71,0xa7,0x5b,0x02,0x00,0x75,0x12,0x8b,0x0d,0xbc,0xa2,0xde,0x01};
static const unsigned char kick_player_bytes[]={0x48,0x83,0xec,0x28,0x80,0x3d,0xbc,0x3d,0xc4,0x02,0x00,0x75,0x12,0x8b,0x0d,0xbd,0x84,0x47,0x02};
static const wl3_fixup kick_player_fix[]={{6,11,WL3_RIP32}};
static const wl3_patch patches[]={{{"steam_lobby_size",0xAFAAF5,steam_lobby_size_bytes,NULL,sizeof(steam_lobby_size_bytes),NULL,0},8,1,WL3_BYTES,steam_lobby_size_new,0,NULL},
{{"gog_lobby_size",0x162D13B,gog_lobby_size_bytes,NULL,sizeof(gog_lobby_size_bytes),NULL,0},2,1,WL3_BYTES,gog_lobby_size_new,0,NULL},
{{"server_player_cap",0xED90F5,server_player_cap_bytes,NULL,sizeof(server_player_cap_bytes),server_player_cap_fix,WL3_COUNT(server_player_cap_fix)},2,1,WL3_BYTES,server_player_cap_new,0,NULL},
{{"stage_connection_cap",0xFABBAF,stage_connection_cap_bytes,NULL,sizeof(stage_connection_cap_bytes),stage_connection_cap_fix,WL3_COUNT(stage_connection_cap_fix)},2,1,WL3_BYTES,stage_connection_cap_new,0,NULL},
{{"empty_slot",0xF745D0,empty_slot_bytes,NULL,sizeof(empty_slot_bytes),empty_slot_fix,WL3_COUNT(empty_slot_fix)},0,5,WL3_BYTES,empty_slot_new,0,NULL},
{{"guest_options",0xF746AA,guest_options_bytes,NULL,sizeof(guest_options_bytes),NULL,0},7,1,WL3_BYTES,guest_options_new,0,NULL},
{{"invite_slot",0xF7719D,invite_slot_bytes,NULL,sizeof(invite_slot_bytes),NULL,0},3,1,WL3_BYTES,invite_slot_new,0,NULL},
{{"stage_live_count",0xFABBA0,stage_live_count_bytes,NULL,sizeof(stage_live_count_bytes),stage_live_count_fix,WL3_COUNT(stage_live_count_fix)},10,5,WL3_CALL,NULL,0,(void *)stage_count_detour}};
static const wl3_hook hooks[]={{{"version",0xED5FB0,version_bytes,NULL,sizeof(version_bytes),version_fix,WL3_COUNT(version_fix)},7,(void *)version_detour,&version_original},
{{"steam_config",0x162AFF0,steam_config_bytes,NULL,sizeof(steam_config_bytes),NULL,0},6,(void *)steam_config_detour,&steam_config_original},
{{"pc_config",0x162A8C0,pc_config_bytes,NULL,sizeof(pc_config_bytes),NULL,0},6,(void *)pc_config_detour,&pc_config_original},
{{"awake",0x20E0680,awake_bytes,NULL,sizeof(awake_bytes),awake_fix,WL3_COUNT(awake_fix)},7,(void *)awake_detour,&awake_original},
{{"leave",0xAFCEE0,leave_bytes,NULL,sizeof(leave_bytes),NULL,0},6,(void *)leave_detour,&leave_original},
{{"kick",0xAFB3F0,kick_bytes,NULL,sizeof(kick_bytes),NULL,0},6,(void *)kick_detour,&kick_original},
{{"disconnect",0xC86C10,disconnect_bytes,NULL,sizeof(disconnect_bytes),NULL,0},5,(void *)disconnect_detour,&disconnect_original},
{{"reported",0xF96E00,reported_bytes,NULL,sizeof(reported_bytes),NULL,0},8,(void *)reported_detour,&reported_original},
{{"gog_leave",0x162FC60,gog_leave_bytes,NULL,sizeof(gog_leave_bytes),NULL,0},6,(void *)gog_leave_detour,&gog_leave_original},
{{"kick_player",0xF9FDD0,kick_player_bytes,NULL,sizeof(kick_player_bytes),kick_player_fix,WL3_COUNT(kick_player_fix)},11,(void *)kick_player_detour,&kick_player_original}};
static const wl3_offset_check offsets[]={
 {"UnityEngine.Networking","NetworkManager","m_MaxConnections",0x6C},
 {"InXile.WL3.NetCode.ConnectionConfigs","BaseConnectionConfig","networkManager",0x10},
 {"InXile.WL3.Steam","WL3SteamSessionManager","role",0xBC},
 {"InXile.WL3.Steam","WL3SteamSessionManager","lobbyID",0xA8},
 {"InXile.WL3.Steam","WL3SteamSessionManager","remoteP2PConnectionPlayerID",0x38},
 {"InXile.UI.WL3","PlayerProfileHandle","representedUser",0x38},
 {"InXile.WL3.Steam","WL3SteamUser","<SteamUserID>k__BackingField",0x10},
 {"InXile.WL3","PlayerReference","ApprovalType",0x14},
 {"InXile.WL3","PlayerReference","GameExecutableVersion",0x68},
 {"InXile.WL3","PlayerReference","NetworkConnection",0x20},
 {"InXile.WL3","PlayerReference","<ReferenceState>k__BackingField",0x10},
 {"UnityEngine.Networking","NetworkConnection","connectionId",0x60},
 {"InXile.WL3.GOG","WL3GOGSessionManager","role",0xF0},
 {"InXile.WL3.GOG","WL3GOGSessionManager","remoteP2PConnectionPlayerID",0x20}
};
static wl3_feature lobby_capacity={"lobby_capacity",WL3_REQUIRES_3P|WL3_MANDATORY,
 patches,WL3_COUNT(patches),hooks,WL3_COUNT(hooks),offsets,WL3_COUNT(offsets),lobby_post,NULL,0,0,0};
WL3_REGISTER(lobby_capacity);
#endif

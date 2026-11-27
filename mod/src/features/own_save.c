#include "own_internal.h"
#include "ui_api.h"
#include <string.h>
/* The existing PcData.faction is the persistent intended owner. Live Mob.faction
 * is the controller. No save schema, UGC key or external sidecar is required. */
static wl3_feature own_save;
static struct {int id,faction;} intended[256];
static size_t intended_count;
/* Native checkpoint survives scene reset. Only the identity transaction's
 * matching commit/abort may discard it; no managed roots or allocation. */
static unsigned char owner_backup[sizeof(intended)];
static size_t owner_backup_count;
static uint32_t owner_backup_token;
static const MethodInfo *netid_method;
static struct {uint32_t net_id;int runtime_id;} owner_actors[WL3_OWN_MAX];
static int owner_actor_count;
static uint32_t actor_net_id(void *pc) {
    return pc && netid_method?((uint32_t (*)(void *,const MethodInfo *))wl3_method_pointer(netid_method))(pc,netid_method):0;
}
static int capture_owner_actors(void) {
    void *game=own_game(),*pcs=game?OF(void *,game,0x78):NULL;int i,n=own_count(pcs);
    owner_actor_count=0;if(n<0 || n>WL3_OWN_MAX)return 0;
    for(i=0;i<n;++i) {void *pc=own_item(pcs,i);uint32_t id=actor_net_id(pc);if(!pc || !id)return 0;
        owner_actors[i].net_id=id;owner_actors[i].runtime_id=OF(int,pc,0x360);}
    owner_actor_count=n;return 1;
}
static bool same_owner_actors(void *game) {
    void *pcs=game?OF(void *,game,0x78):NULL;int i,j,n=own_count(pcs);unsigned seen=0;
    if(n<1 || n!=owner_actor_count)return false;
    for(i=0;i<n;++i) {void *pc=own_item(pcs,i);uint32_t id=actor_net_id(pc);
        for(j=0;j<n;++j)if(pc && id==owner_actors[j].net_id && OF(int,pc,0x360)==owner_actors[j].runtime_id)break;
        if(j==n || (seen&(1u<<j)))return false;seen|=1u<<j;
    }return true;
}
static uint64_t owner_hash(const void *map,size_t count) {
    const unsigned char *p=map,*c=(const unsigned char *)&count;size_t i;uint64_t h=UINT64_C(14695981039346656037);
    for(i=0;i<sizeof(intended);++i) {h^=p[i];h*=UINT64_C(1099511628211);}
    for(i=0;i<sizeof(count);++i) {h^=c[i];h*=UINT64_C(1099511628211);}return h;
}
wl3_own_checkpoint_info wl3_own_checkpoint_snapshot(void) {
    wl3_own_checkpoint_info s={owner_backup_token,intended_count,owner_backup_count,owner_hash(intended,intended_count),owner_hash(owner_backup,owner_backup_count)};return s;
}
static int rejoin_checkpoint(int action,uint32_t token) {
    if(!token)return 0;
    if(action==WL3_REJOIN_OWNER_BEGIN) {
        if(owner_backup_token)return owner_backup_token==token;
        if(!capture_owner_actors())return 0;
        memcpy(owner_backup,intended,sizeof(intended));
        owner_backup_count=intended_count;owner_backup_token=token;
        wl3_log("own_save checkpoint begin token=%u count=%zu hash=%016llx",token,intended_count,owner_hash(intended,intended_count));return 1;
    }
    if(owner_backup_token!=token)return 0;
    if(action==WL3_REJOIN_OWNER_ABORT) {
        memcpy(intended,owner_backup,sizeof(intended));intended_count=owner_backup_count;
        wl3_log("own_save checkpoint abort token=%u restored=%zu hash=%016llx",token,intended_count,owner_hash(intended,intended_count));
    } else if(action==WL3_REJOIN_OWNER_COMMIT)wl3_log("own_save checkpoint commit token=%u count=%zu",token,intended_count);
    else return 0;
    owner_backup_token=0;owner_backup_count=0;owner_actor_count=0;
    memset(owner_backup,0,sizeof(owner_backup));memset(owner_actors,0,sizeof(owner_actors));return 1;
}
static const MethodInfo *verify_method;
static void (*load_original)(void *,void *,const MethodInfo *);
static void (*snapshot_original)(void *,void *,const MethodInfo *);
static void (*reset_original)(void *,const MethodInfo *);
static void (*save_original)(void *,void *,bool,const MethodInfo *);
static void (*refresh_original)(void *,bool,const MethodInfo *);
static unsigned save_depth;
static void (*tick_original)(const MethodInfo *);
static ULONGLONG next_tick;
void wl3_exit_set_ownership_reconciler(int (*callback)(void));
void own_no_exit_reconciler(int (*callback)(void)) {(void)callback;}
#pragma comment(linker,"/alternatename:wl3_exit_set_ownership_reconciler=own_no_exit_reconciler")
int wl3_identity_rejoin_is_transferring(void);
int own_no_rejoin_transfer(void) {return 0;}
#pragma comment(linker,"/alternatename:wl3_identity_rejoin_is_transferring=own_no_rejoin_transfer")
void own_no_owner_checkpoint(int (*callback)(int,uint32_t)) {(void)callback;}
#pragma comment(linker,"/alternatename:wl3_identity_set_owner_checkpoint=own_no_owner_checkpoint")
void wl3_own_remember(int id,int f) {
    size_t i;if(id<0 || wl3_own_slot(f)<0)return;
    for(i=0;i<intended_count && intended[i].id!=id;++i){}
    if(i>=WL3_COUNT(intended)) {wl3_log("own_save owner table full; refusing remembered owner");return;}
    if(i==intended_count || intended[i].faction!=f)wl3_log("ownership intended runtime=%d old=%d new=%d",id,i==intended_count?-1:intended[i].faction,f);
    if(i==intended_count)++intended_count;intended[i].id=id;intended[i].faction=f;
}
static int desired(int id,int actual) {size_t i;for(i=0;i<intended_count;++i)if(intended[i].id==id)return intended[i].faction;return actual;}
/* t43-squad-load: read-only view of the same lookup reconcile() uses (game thread). */
int wl3_own_intended_owner(int id,int fallback) {return wl3_feature_active(&own_save)?desired(id,fallback):fallback;}
static int reconcile(void) {
    void *g,*list,*transition,*save;int i,n;wl3_own_entry entries[WL3_OWN_MAX];bool changed=false;unsigned p;ULONGLONG now;
    if(!wl3_feature_active(&own_save) || wl3_local_faction()!=0)return 1;
    /* Staged editors own unsaved, mutable PcData. Never lend their ranger to
     * the host while creation is still active. D8 starts after this stage. */
    if(wl3_own_creation_active())return 1;
    if(wl3_identity_rejoin_is_transferring())return 1;
    now=GetTickCount64();if(now<next_tick)return 1;next_tick=now+500;
    g=own_game();if(!g)return 1;
    /* A received save reindexes intended[] before old live PCs are destroyed.
     * Do not apply that next-scene map to the previous scene's runtime IDs.
     * TransitionState.InGame=13; SendInProgress covers pre-fade transfer. */
    transition=own_singleton("","TransitionManager");save=own_singleton("","SaveLoadManager");
    if(!transition || !save || OF(int,transition,0x20)!=13 || OF(bool,save,0x44))return 1;
    if(((int (*)(void *,const MethodInfo *))wl3_rva(0x7e0610))(g,NULL)!=2)return 1;list=OF(void *,g,0x78);n=own_count(list);if(n<1 || n>WL3_OWN_MAX)return 1;p=own_present();
    for(i=0;i<n;++i) {
        void *pc=own_item(list,i);int actual=wl3_own_faction(pc),id=pc?OF(int,pc,0x360):-1,wanted=desired(id,actual),controller;
        if(!wl3_is_player_faction(actual))return 1;
        wl3_own_remember(id,wanted);controller=wl3_own_controller(wanted,p);if(controller<0)return 1;
        entries[i].net_id=((uint32_t (*)(void *,const MethodInfo *))wl3_method_pointer(netid_method))(pc,netid_method);
        entries[i].faction=controller;if(controller!=actual)changed=true;
    }
    if(changed) {if(!wl3_own_sync_owners(entries,(size_t)n))return 0;wl3_log("own_save reconciled absent/rejoined owner with roster mask=%u",p);}
    return 1;
}
static void tick_detour(const MethodInfo *m) {
    static int last_creation=-1;int now;
    tick_original(m);
    if(wl3_feature_active(&own_save)) {
        now=wl3_own_creation_active()?1:0;
        if(now!=last_creation) {wl3_log("creation stage=%s faction=%d",now?"editing":"outside",wl3_local_faction());last_creation=now;}
    }
    (void)reconcile();
}
static void refresh_detour(void *self,bool revive,const MethodInfo *m) {
    /* Native re-entry can rebuild pcData from OLD live runtime IDs after the
     * transferred array installed NEW indices. Restore the matching map only
     * when every live actor still has its checkpoint network/runtime ID pair.
     * Respawned actors have new network IDs and never take this branch. */
    if(wl3_feature_active(&own_save) && owner_backup_token && same_owner_actors(self)) {
        memcpy(intended,owner_backup,sizeof(intended));intended_count=owner_backup_count;
        wl3_log("own_save checkpoint live dictionary rebuild token=%u count=%zu hash=%016llx",owner_backup_token,intended_count,owner_hash(intended,intended_count));
    }
    refresh_original(self,revive,m);
}
static void load_detour(void *self,void *save,const MethodInfo *m) {
    if(wl3_feature_active(&own_save) && save) {
        void *a=OF(void *,save,0x88);size_t i,n=a?OF(size_t,a,0x18):0;intended_count=0;
        if(n<=WL3_COUNT(intended))for(i=0;i<n;++i) {void *d=OF(void *,a,0x20+i*8);if(d)wl3_own_remember((int)i,OF(int,d,0x124));}
        if(owner_backup_token)wl3_log("own_save checkpoint load token=%u count=%zu hash=%016llx",owner_backup_token,intended_count,owner_hash(intended,intended_count));
    }
    load_original(self,save,m);
}
static void reset_detour(void *s,const MethodInfo *m) {if(wl3_feature_active(&own_save))intended_count=0;reset_original(s,m);}
static void save_detour(void *s,void *scene,bool mid,const MethodInfo *m) {
    if(!wl3_feature_active(&own_save)) {save_original(s,scene,mid,m);return;}
    /* Guard only SaveData's snapshot construction: ordinary network PcData
     * snapshots must continue to describe the current live controller. */
    ++save_depth;
    __try {save_original(s,scene,mid,m);} __finally {--save_depth;}
}
static void snapshot_detour(void *s,void *pc,const MethodInfo *m) {
    snapshot_original(s,pc,m);
    if(wl3_feature_active(&own_save) && save_depth && pc) {
        int actual=OF(int,pc,0x164),f=desired(OF(int,pc,0x360),actual);
        /* Also preserve intent in the short roster-arrival/reclaim window. */
        if(actual==0 && f!=0)OF(int,s,0x124)=f;
    }
}
static void verify_call(void *s,const MethodInfo *m) {
    void *g=own_game(),*dict=g?OF(void *,g,0xb8):NULL,*values;int i,n;
    (void)m;
    if(!wl3_feature_active(&own_save) || !dict) {((void (*)(void *,const MethodInfo *))wl3_method_pointer(verify_method))(s,verify_method);return;}
    /* Capture the intended owner before identity_orphans changes saved B to 0.
     * Dictionary enumeration is metadata-based; no assumed entry strides. */
    /* The actual concrete dictionary layout is already checked by the mandatory
     * identity_orphans dependency; independently verify before every access. */
    if(wl3_field_offset(own_class(dict),"entries")!=0x18 || wl3_field_offset(own_class(dict),"count")!=0x20)return;
    values=OF(void *,dict,0x18);n=OF(int,dict,0x20);
    if(!values || n<0 || (size_t)n>OF(size_t,values,0x18))return;
    for(i=0;i<n;++i) {char *e=(char *)values+0x20+(size_t)i*24;void *d=OF(void *,e,16);int f;
        if(OF(int,e,0)<0 || !d)continue;f=OF(int,d,0x124);
        if(f!=0 || desired(OF(int,e,8),0)==0)wl3_own_remember(OF(int,e,8),f);
    }
    ((void (*)(void *,const MethodInfo *))wl3_method_pointer(verify_method))(s,verify_method);
    for(i=0;i<n;++i) {char *e=(char *)values+0x20+(size_t)i*24;void *d=OF(void *,e,16);int f;
        if(OF(int,e,0)<0 || !d)continue;f=desired(OF(int,e,8),OF(int,d,0x124));
        if(f!=0 && wl3_own_slot(f)>=0)OF(int,d,0x124)=wl3_player_present(f)?f:0;
    }
}
static int post(void) {
    verify_method=wl3_method(wl3_class("InXile.Transitions","ToGameSpawnLocalSquadStage"),"VerifyFactionsForMultiplayerGame",0);
    netid_method=wl3_method(wl3_class("UnityEngine.Networking","NetworkBehaviour"),"get_netId",0);
    if(verify_method && netid_method) {
        wl3_exit_set_ownership_reconciler(reconcile);
        wl3_identity_set_owner_checkpoint(rejoin_checkpoint);
    }
    return verify_method && netid_method;
}
static const unsigned char verify_bytes[]={0xe8,0x73,0x72,0xff,0xff};
static const wl3_fixup verify_fix[]={{1,5,WL3_REL32}};
static const wl3_patch patches[]={{{"remember intended before identity orphan repair",0x2BA1D08,verify_bytes,NULL,sizeof(verify_bytes),verify_fix,1},0,5,WL3_CALL,NULL,0,(void *)verify_call}};
static const wl3_offset_check offsets[]={
    {"","TransitionManager","State",0x20},{"","SaveLoadManager","<SendInProgress>k__BackingField",0x44},
    {"InXile.SaveLoad","SaveData","pcs",0x88},{"InXile.SaveLoad.SaveDatas","PcData","faction",0x124},
    {"","Pc","runtimeUniqueId",0x360},{"","Game","pcData",0xb8}
};
static const char *const deps[]={"own_runtime","identity_orphans"};
static const unsigned char load_bytes[]={0x48,0x89,0x6c,0x24,0x20,0x56,0x48,0x83,0xec,0x20,0x80,0x3d,0x31,0xb4,0x10,0x3,0x0,0x48,0x8b,0xf2,0x75,0x12,0x8b,0xd,0x48,0xae,0x99,0x2,0xe8,0x9f,0x3c,0x87,0xff};
static const unsigned char snapshot_bytes[]={0x48,0x89,0x54,0x24,0x10,0x48,0x89,0x4c,0x24,0x8,0x55,0x56,0x57,0x41,0x54,0x41,0x55,0x41,0x56,0x41,0x57,0x48,0x81,0xec,0x80,0x0,0x0,0x0,0x48,0x8d,0x6c,0x24,0x20,0x48,0xc7,0x45,0x38,0xfe,0xff,0xff,0xff,0x48,0x89,0x9d,0xb0,0x0,0x0,0x0,0x48,0x8b,0xfa,0x48,0x8b,0xf1,0x80,0x3d,0x95,0x42,0xfd,0x2,0x0,0x75,0x12,0x8b,0xd,0x17,0x75,0x80,0x2};
static const unsigned char reset_bytes[]={0x40,0x53,0x48,0x83,0xec,0x20,0x33,0xd2,0x48,0x8b,0xd9,0xe8,0x40,0xc0,0xde,0xff,0x33,0xd2,0x48,0x8b,0xcb,0x48,0x83,0xc4,0x20,0x5b,0xe9,0x21,0x8c,0xff,0xff,0xcc};
static const unsigned char save_bytes[]={0x48,0x89,0x4c,0x24,0x8,0x55,0x56,0x57,0x41,0x54,0x41,0x55,0x41,0x56,0x41,0x57,0x48,0x81,0xec,0x80,0x0,0x0,0x0,0x48,0x8d,0x6c,0x24,0x20,0x48,0xc7,0x45,0x30,0xfe,0xff,0xff,0xff,0x48,0x89,0x9d,0xb0,0x0,0x0,0x0,0x48,0x8b,0xda,0x4c,0x8b,0xe9,0x80,0x3d,0x18,0x4d,0xb1,0x2,0x0,0x75,0x12,0x8b,0xd,0x0,0x79,0x34,0x2};
static const unsigned char tick_bytes[]={0x40,0x53,0x48,0x83,0xec,0x20,0x80,0x3d,0xb,0x1c,0xc7,0x1,0x0,0x75,0x12,0x8b,0xd,0xc3,0x4,0x57,0x1,0xe8,0x56,0x32,0x37,0xfe,0xc6,0x5,0xf7,0x1b,0xc7,0x1,0x1};
static const unsigned char refresh_bytes[]={0x88,0x54,0x24,0x10,0x55,0x41,0x57,0x48,0x83,0xec,0x48,0x80,0x3d,0x6f,0x67,0x19,0x3,0x0,0x48,0x8b,0xe9,0x75,0x12,0x8b,0xd,0xcb,0xd0,0xaf,0x2,0xe8,0xee,0xf5,0x8f,0xff};
static const wl3_hook hooks[]={
{{"refresh",0x9F1AE0,refresh_bytes,NULL,sizeof(refresh_bytes),NULL,0},5,(void *)refresh_detour,&refresh_original},
{{"tick",0x1F7DE80,tick_bytes,NULL,sizeof(tick_bytes),NULL,0},6,(void *)tick_detour,&tick_original},
{{"load",0xA7D430,load_bytes,NULL,sizeof(load_bytes),NULL,0},5,(void *)load_detour,&load_original},
{{"snapshot",0xC0D910,snapshot_bytes,NULL,sizeof(snapshot_bytes),NULL,0},5,(void *)snapshot_detour,&snapshot_original},
{{"reset",0x9F2B30,reset_bytes,NULL,sizeof(reset_bytes),NULL,0},6,(void *)reset_detour,&reset_original},
{{"save",0x10CFA90,save_bytes,NULL,sizeof(save_bytes),NULL,0},5,(void *)save_detour,&save_original}
};

static wl3_feature own_save={"own_save",WL3_REQUIRES_3P|WL3_MANDATORY,patches,WL3_COUNT(patches),hooks,WL3_COUNT(hooks),offsets,WL3_COUNT(offsets),post,deps,WL3_COUNT(deps),0,0};
WL3_REGISTER(own_save);

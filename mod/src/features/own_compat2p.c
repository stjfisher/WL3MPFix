#include "own_internal.h"
#include "own_compat2p.h"
/* t23-2p-load: MaxPlayers=2 keeps player 3's characters of a three-player save.
 *
 * Evidence (re/out/t05-identity_spawn.c, re/out/t23_spawn.c, re/out/t23_load.c,
 * re/out/t08-ownership_save.c):
 * - ToGameSpawnLocalSquadStage.OnServerSpawnLocalParty(faction) RVA 0x2B987B0 spawns only
 *   PcData whose faction equals the joining player's faction (0 host, 1 guest). With the
 *   three-player features off (identity_orphans is REQUIRES_3P) a saved owner of 232 is
 *   never spawned.
 * - SaveData..ctor(scene, midMap) RVA 0x10CFA90, called only from
 *   SaveLoadManager.SaveGameToMemory (call at RVA 0xA7EE39), builds pcs[i] = new
 *   PcData(Game.pcs[i]) from live characters. An unspawned character, its equipment
 *   (PcData.equipment) and its followers/animal companion were therefore lost by the next
 *   save (autosave, quicksave, area transition, Save & Exit).
 *
 * Behaviour (MaxPlayers=2 only, host only; three-player mode passes straight through):
 * - Load (call LoadSavedDataIntoGameSingleton inside SaveLoadManager.LoadData, RVA 0xA7CD6A):
 *   remember every non-host saved owner by save index (= runtime ID), and load every
 *   saved-232 character as host-controlled (0). A save without 232 leaves no state.
 * - New game (OnServerSpawnCharacterCreationLocalParty, RVA 0x2B983B0): forget everything.
 * - Spawn (OnServerSpawnLocalParty, RVA 0x2B987B0): safety net; any 232 still in Game.pcData
 *   is remembered and loaded as host, so it can never be skipped silently.
 * - Save (SaveData..ctor call, RVA 0xA7EE39): write the remembered owner back into the
 *   snapshot only (232 always; remembered 1 in single player), as own_save does in 3P.
 * Nothing is sent on the wire: the host spawns these characters as ordinary host-owned
 * characters, which an unmodded two-player guest understands. */
static wl3_feature own_compat2p;
static wl3_c2p_table table;
static unsigned loads,restores,net_saves;
static void (*load_target)(void *,void *,const MethodInfo *);
static void (*ctor_target)(void *,void *,bool,const MethodInfo *);
static void (*creation_original)(void *,int32_t,const MethodInfo *);
static void (*spawn_original)(void *,int32_t,const MethodInfo *);
static const MethodInfo *is_server;
static bool dict_ok;

static bool active_host(void) {
    if(!wl3_feature_active(&own_compat2p) || wl3_max_players()>=3 || !is_server)return false;
    return ((bool (*)(const MethodInfo *))wl3_method_pointer(is_server))(is_server);
}
static bool single_player(void) {
    void *lobby=own_singleton("InXile.WL3.NetCode.LobbySystems","LobbyManager2");
    return lobby && OF(bool,lobby,0x29);
}
static int string_chars(void *s,const uint16_t **chars) {
    int n;*chars=NULL;if(!s)return 0;
    n=OF(int,s,0x10);if(n<0 || n>4096)return 0;
    *chars=(const uint16_t *)((unsigned char *)s+0x14);return n;
}
static void log_pc(const char *what,int id,void *data,int from,int to) {
    const uint16_t *c;int n=string_chars(data?OF(void *,data,0x30):NULL,&c);char name[128];
    wl3_c2p_utf8(c,n,name,sizeof(name));
    wl3_log("own_compat2p %s runtime=%d name='%s' faction %d -> %d",what,id,name,from,to);
}
/* Record and rewrite one PcData. Returns 1 if it held 232. */
static int take(int id,void *data) {
    const uint16_t *c;int n,f,to;
    if(!data)return 0;
    f=OF(int,data,0x124);n=string_chars(OF(void *,data,0x30),&c);
    to=wl3_c2p_load_slot(&table,id,f,c,n);
    if(to!=f) {OF(int,data,0x124)=to;log_pc("load: player-3 character under host control",id,data,f,to);}
    return f==WL3_C2P_GUEST_B;
}
static void load_call(void *self,void *save,const MethodInfo *m) {
    if(save && active_host()) {
        void *a=OF(void *,save,0x88);size_t i,n=a?OF(size_t,a,0x18):0;int b=0;
        wl3_c2p_reset(&table);
        if(n>256) wl3_log("own_compat2p load: %zu party records exceed 256; not remembering owners",n);
        else for(i=0;i<n;++i)b+=take((int)i,OF(void *,a,0x20+i*8));
        wl3_c2p_load_done(&table);++loads;
        if(b)wl3_log("own_compat2p load: three-player save in MaxPlayers=2; %d player-3 character(s) kept under host control, %d remembered owner(s), single=%d",b,table.count,single_player()?1:0);
    }
    load_target(self,save,m);
}
static void creation_detour(void *self,int32_t faction,const MethodInfo *m) {
    if(active_host() && (table.count || table.three_player)) {wl3_c2p_reset(&table);wl3_log("own_compat2p new game: remembered owners cleared");}
    creation_original(self,faction,m);
}
static void spawn_detour(void *self,int32_t faction,const MethodInfo *m) {
    void *g,*dict,*entries;int i,count,b=0;
    if(active_host() && dict_ok && (g=own_game())!=NULL && (dict=OF(void *,g,0xb8))!=NULL) {
        entries=OF(void *,dict,0x18);count=OF(int,dict,0x20);
        if(entries && count>=0 && (size_t)count<=OF(size_t,entries,0x18))
            for(i=0;i<count;++i) {char *e=(char *)entries+0x20+(size_t)i*24;
                if(OF(int,e,0)>=0 && OF(void *,e,16) && OF(int,OF(void *,e,16),0x124)==WL3_C2P_GUEST_B)b+=take(OF(int,e,8),OF(void *,e,16));}
        if(b)wl3_log("own_compat2p spawn safety net: %d faction-232 record(s) reached spawn; kept under host control",b);
    }
    spawn_original(self,faction,m);
}
static void ctor_call(void *self,void *scene,bool mid,const MethodInfo *m) {
    ctor_target(self,scene,mid,m);
    if(self && active_host() && table.three_player) {
        void *g=own_game(),*live=g?OF(void *,g,0x78):NULL,*a=OF(void *,self,0x88);
        size_t i,n=a?OF(size_t,a,0x18):0;bool single=single_player();
        if(!live || (size_t)own_count(live)!=n) {wl3_log("own_compat2p save: snapshot has %zu records but %d live characters; owners NOT restored",n,own_count(live));return;}
        for(i=0;i<n;++i) {
            void *pc=own_item(live,(int)i),*d=OF(void *,a,0x20+i*8);const uint16_t *c;int len,id,f,to,why;
            if(!pc || !d)continue;
            id=OF(int,pc,0x360);f=OF(int,d,0x124);len=string_chars(OF(void *,d,0x30),&c);
            to=wl3_c2p_save_owner(&table,id,f,c,len,single,&why);
            if(why==WL3_C2P_RESTORED) {OF(int,d,0x124)=to;++restores;log_pc("save: remembered owner restored",id,d,f,to);}
            else if(why==WL3_C2P_NAME_MISMATCH)log_pc("save: runtime ID reused by a different character; owner left as is",id,d,f,f);
        }
        ++net_saves;
    }
}
/* Debug/test view (t23_debugcmd). */
const wl3_c2p_table *wl3_compat2p_table(unsigned *load_count,unsigned *restore_count,unsigned *save_count) {
    if(load_count)*load_count=loads;if(restore_count)*restore_count=restores;if(save_count)*save_count=net_saves;
    return &table;
}
static int post(void) {
    FieldInfo *(*find_field)(Il2CppClass *,const char *)=(FieldInfo *(*)(Il2CppClass *,const char *))wl3_il2cpp_export("il2cpp_class_get_field_from_name");
    const void *(*field_type)(FieldInfo *)=(const void *(*)(FieldInfo *))wl3_il2cpp_export("il2cpp_field_get_type");
    Il2CppClass *(*from_type)(const void *)=(Il2CppClass *(*)(const void *))wl3_il2cpp_export("il2cpp_class_from_type");
    Il2CppClass *(*element_class)(Il2CppClass *)=(Il2CppClass *(*)(Il2CppClass *))wl3_il2cpp_export("il2cpp_class_get_element_class");
    int32_t (*value_size)(Il2CppClass *,uint32_t *)=(int32_t (*)(Il2CppClass *,uint32_t *))wl3_il2cpp_export("il2cpp_class_value_size");
    const MethodInfo *load=wl3_method(wl3_class("","SaveLoadManager"),"LoadSavedDataIntoGameSingleton",1);
    const MethodInfo *ctor=NULL;FieldInfo *field;Il2CppClass *dict,*array,*entry;uint32_t alignment=0;
    {const MethodInfo *(*next)(Il2CppClass *,void **)=(const MethodInfo *(*)(Il2CppClass *,void **))wl3_il2cpp_export("il2cpp_class_get_methods");
     void *it=NULL;const MethodInfo *x;if(next)while((x=next(wl3_class("InXile.SaveLoad","SaveData"),&it))!=NULL)if(wl3_method_pointer(x)==wl3_rva(0x10CFA90))ctor=x;}
    is_server=wl3_method(wl3_class("","NetworkUtils"),"get_IsServer",0);
    if(!load || !ctor || !is_server || wl3_method_pointer(load)!=wl3_rva(0xA7D430) || wl3_method_pointer(is_server)!=wl3_rva(0x947750))return 0;
    load_target=(void (*)(void *,void *,const MethodInfo *))wl3_method_pointer(load);
    ctor_target=(void (*)(void *,void *,bool,const MethodInfo *))wl3_method_pointer(ctor);
    /* Same concrete Dictionary<int,PcData> layout proof as identity_orphans (3P-only). */
    if(find_field && field_type && from_type && element_class && value_size && (field=find_field(wl3_class("","Game"),"pcData"))!=NULL &&
       (dict=from_type(field_type(field)))!=NULL && (field=find_field(dict,"entries"))!=NULL && (array=from_type(field_type(field)))!=NULL &&
       (entry=element_class(array))!=NULL && wl3_field_offset(dict,"entries")==0x18 && wl3_field_offset(dict,"count")==0x20 &&
       value_size(entry,&alignment)==24 && wl3_field_offset(entry,"hashCode")==16 && wl3_field_offset(entry,"key")==24 && wl3_field_offset(entry,"value")==32)dict_ok=true;
    wl3_log("own_compat2p ready (MaxPlayers=%d; acts only when MaxPlayers=2) pcData layout %s",wl3_max_players(),dict_ok?"PASS":"FAIL (spawn safety net off)");
    return 1;
}
static const wl3_offset_check offsets[]={
    {"InXile.SaveLoad","SaveData","pcs",0x88},{"InXile.SaveLoad.SaveDatas","PcData","faction",0x124},
    {"InXile.SaveLoad.SaveDatas","PcData","displayName",0x30},{"","Pc","runtimeUniqueId",0x360},
    {"","Game","pcs",0x78},{"","Game","pcData",0xb8},
    {"InXile.WL3.NetCode.LobbySystems","LobbyManager2","StartASinglePlayerGame",0x29},
    {"System","String","m_stringLength",0x10},{"System","String","m_firstChar",0x14}
};
static const char *const deps[]={"own_runtime"};
/* SaveLoadManager.LoadData RVA 0xA7CD10, from VA 0x180A7CD57:
 *   xor edx,edx; mov rcx,rbx; call SaveData.CorrectCompanionEquipmentData (0x10CD7B0);
 *   xor r8d,r8d; mov rdx,rbx; mov rcx,rdi; call LoadSavedDataIntoGameSingleton (0xA7D430) <- patched (offset 19).
 * The last 14 bytes alone also occur at 0x9A1EC1, so the site starts at the previous call. */
static const unsigned char load_bytes[]={0x33,0xd2,0x48,0x8b,0xcb,0xe8,0x4f,0x0a,0x65,0x00,0x45,0x33,0xc0,0x48,0x8b,0xd3,0x48,0x8b,0xcf,0xe8,0xc1,0x06,0x00,0x00};
static const wl3_fixup load_fix[]={{6,10,WL3_REL32},{20,24,WL3_REL32}};
/* SaveLoadManager.SaveGameToMemory RVA 0xA7EDD0: VA 0x180A7EE39 call SaveData..ctor(string,bool) (0x10CFA90). */
static const unsigned char ctor_bytes[]={0xe8,0x52,0x0c,0x65,0x00};
static const wl3_fixup call_fix[]={{1,5,WL3_REL32}};
static const wl3_patch patches[]={
    {{"compat2p remember owners at load",0xA7CD57,load_bytes,NULL,sizeof(load_bytes),load_fix,WL3_COUNT(load_fix)},19,5,WL3_CALL,NULL,0,(void *)load_call},
    {{"compat2p restore owners in save snapshot",0xA7EE39,ctor_bytes,NULL,sizeof(ctor_bytes),call_fix,1},0,5,WL3_CALL,NULL,0,(void *)ctor_call}
};
/* hookgen: OnServerSpawnCharacterCreationLocalParty 0x2B983B0 mov [rsp+10],rbx (5 stolen). */
static const unsigned char creation_bytes[]={0x48,0x89,0x5c,0x24,0x10,0x48,0x89,0x6c,0x24,0x18,0x48,0x89,0x74,0x24,0x20,0x57,0x48,0x83,0xec,0x30,0x80,0x3d,0xef,0xa1,0x06,0x01,0x00,0x8b,0xea,0x48,0x8b,0xf9};
/* hookgen: OnServerSpawnLocalParty 0x2B987B0 mov [rsp+10],edx; push rbp (5 stolen). */
static const unsigned char spawn_bytes[]={0x89,0x54,0x24,0x10,0x55,0x56,0x57,0x41,0x54,0x41,0x55,0x41,0x56,0x41,0x57,0x48,0x81,0xec,0xd0,0x00,0x00,0x00,0x48,0x8d,0x6c,0x24,0x30,0x48,0xc7,0x45,0x60,0xfe};
static const wl3_hook hooks[]={
    {{"compat2p new game resets owners",0x2B983B0,creation_bytes,NULL,sizeof(creation_bytes),NULL,0},5,(void *)creation_detour,&creation_original},
    {{"compat2p spawn safety net",0x2B987B0,spawn_bytes,NULL,sizeof(spawn_bytes),NULL,0},5,(void *)spawn_detour,&spawn_original}
};
static wl3_feature own_compat2p={"own_compat2p",0,patches,WL3_COUNT(patches),hooks,WL3_COUNT(hooks),offsets,WL3_COUNT(offsets),post,deps,WL3_COUNT(deps),0,0};
WL3_REGISTER(own_compat2p);

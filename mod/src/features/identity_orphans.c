#include "../core/il2cpp.h"
#include "../game/players.h"
#define F(type,obj,off) (*(type *)((unsigned char *)(obj)+(off)))
static wl3_feature identity_orphans;
static const char *const deps[]={"identity_assign"};
static Il2CppClass *game_parent;
static Il2CppClass *(*object_class)(Il2CppObject *);
static Il2CppClass *(*element_class)(Il2CppClass *);
static int32_t (*value_size)(Il2CppClass *,uint32_t *);
static void (*verify_original)(void *,const MethodInfo *);
/* Before server squad spawning, mutate save DATA (not live Mob ownership), so
 * normal SpawnPc_Server, net serialization, RegisterPc and local input all see 0.
 * Single-player already executes ChangeAllPcsToHostFaction, RVA 0x2B96800. */
static void verify_detour(void *self,const MethodInfo *method) {
    void *game=NULL,*dict,*entries;int count,i,changed=0;bool has232=false;
    if(!wl3_feature_active(&identity_orphans)) { verify_original(self,method);return; }
    if(!wl3_static_get(game_parent,"instance",&game) || !game) { verify_original(self,method);return; }
    dict=F(void *,game,0xb8);
    if(!dict) { verify_original(self,method);return; }
    if(wl3_field_offset(object_class(dict),"entries")!=0x18 || wl3_field_offset(object_class(dict),"count")!=0x20) {
        wl3_log("identity_orphans dictionary layout mismatch; cannot safely reassign");return;
    }
    entries=F(void *,dict,0x18);count=F(int,dict,0x20);
    if(entries && count>=0 && (size_t)count<=F(size_t,entries,0x18)) {
        Il2CppClass *entry=element_class(object_class(entries));uint32_t alignment=0;
        if(!entry || value_size(entry,&alignment)!=24 || wl3_field_offset(entry,"hashCode")!=16 || wl3_field_offset(entry,"value")!=32) {
            wl3_log("identity_orphans entry layout mismatch; cannot safely reassign");return;
        }
        for(i=0;i<count;++i) {
            char *e=(char *)entries+0x20+(size_t)i*24;void *data;
            if(F(int,e,0)<0)continue;
            data=F(void *,e,16);if(!data || F(int,data,0x124)!=232)continue;
            has232=true;
            if(wl3_orphan_faction(232)==0) { F(int,data,0x124)=0;++changed; }
        }
    }
    if(changed)wl3_log("identity_orphans reassigned %d saved faction-232 characters to host before spawning",changed);
    /* Vanilla rebalances the whole party if no faction-1 PC exists. That would
     * erase saved B ownership, or undo orphan->host; retain saved ownership here. */
    if(!has232)verify_original(self,method);
}
static const wl3_offset_check offsets[]={
    {"","Game","pcData",0xb8},{"InXile.SaveLoad.SaveDatas","PcData","faction",0x124}
};
static int post(void) {
    FieldInfo *field;Il2CppClass *dict,*array,*entry;uint32_t alignment=0;
    FieldInfo *(*find_field)(Il2CppClass *,const char *)=(FieldInfo *(*)(Il2CppClass *,const char *))wl3_il2cpp_export("il2cpp_class_get_field_from_name");
    const void *(*field_type)(FieldInfo *)=(const void *(*)(FieldInfo *))wl3_il2cpp_export("il2cpp_field_get_type");
    Il2CppClass *(*from_type)(const void *)=(Il2CppClass *(*)(const void *))wl3_il2cpp_export("il2cpp_class_from_type");
    Il2CppClass *(*parent)(Il2CppClass *)=(Il2CppClass *(*)(Il2CppClass *))wl3_il2cpp_export("il2cpp_class_get_parent");
    object_class=(Il2CppClass *(*)(Il2CppObject *))wl3_il2cpp_export("il2cpp_object_get_class");
    element_class=(Il2CppClass *(*)(Il2CppClass *))wl3_il2cpp_export("il2cpp_class_get_element_class");
    value_size=(int32_t (*)(Il2CppClass *,uint32_t *))wl3_il2cpp_export("il2cpp_class_value_size");
    if(parent)game_parent=parent(wl3_class("","Game"));
    if(!game_parent || !object_class || !element_class || !value_size || !find_field || !field_type || !from_type)return 0;
    field=find_field(wl3_class("","Game"),"pcData");if(!field)return 0;
    dict=from_type(field_type(field));if(!dict)return 0;
    field=find_field(dict,"entries");if(!field)return 0;
    array=from_type(field_type(field));if(!array)return 0;
    entry=element_class(array);
    if(!entry || wl3_field_offset(dict,"entries")!=0x18 || wl3_field_offset(dict,"count")!=0x20 || value_size(entry,&alignment)!=24 || wl3_field_offset(entry,"hashCode")!=16 || wl3_field_offset(entry,"value")!=32) {
        wl3_log("identity_orphans concrete saved-party dictionary layout FAIL");return 0;
    }
    wl3_log("identity_orphans concrete saved-party dictionary entries=0x18 count=0x20 stride=24 hashCode=16 value=32 PASS");
    return 1;
}
/* Generated exact hook declarations follow. */
/* 0x2b98f80 push rbp; push rsi; push rdi; push r12 */
static const unsigned char verify_bytes[]={0x40,0x55,0x56,0x57,0x41,0x54,0x41,0x55,0x41,0x56,0x41,0x57,0x48,0x81,0xec,0xa0,0x00,0x00,0x00,0x48,0x8d,0x6c,0x24,0x20,0x48,0xc7,0x45,0x38,0xfe,0xff,0xff,0xff};
static const wl3_hook hooks[]={
{{"verify",0x2B98F80,verify_bytes,NULL,sizeof(verify_bytes),NULL,0},6,(void *)verify_detour,&verify_original}
};
static wl3_feature identity_orphans={"identity_orphans",WL3_REQUIRES_3P|WL3_MANDATORY,NULL,0,hooks,WL3_COUNT(hooks),offsets,WL3_COUNT(offsets),post,deps,WL3_COUNT(deps),0,0};
WL3_REGISTER(identity_orphans);

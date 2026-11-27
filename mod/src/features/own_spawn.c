#include "own_internal.h"
static wl3_feature own_spawn;
static const MethodInfo *saved_method,*creation_method,*data_method,*spawn_method,*positions_method;
/* The coroutine now passes its actual PlayerReference, not !IsServerPlayer.
 * The wrappers convert it to the existing callee's integer argument. */
static int reference_faction(void *reference) {
    int f;
    if(!reference)return -1;
    if(OF(bool,reference,0x32))return 0;
    if(!wl3_feature_active(&own_spawn))return 1;
    f=wl3_faction_for_connection(OF(void *,reference,0x28));
    if(!wl3_is_player_faction(f))wl3_log("own_spawn refusing unbound reference %p",reference);
    return f;
}
static void saved_call(void *self,void *reference,const MethodInfo *method) {
    int f=reference_faction(reference);
    (void)method;
    if(f>=0)((void (*)(void *,int,const MethodInfo *))wl3_method_pointer(saved_method))(self,f,saved_method);
}
static void creation_call(void *self,void *reference,const MethodInfo *method) {
    int f=reference_faction(reference),slot;void *game,*data,*dict,*args[5];bool ok=false;uint64_t callback=0;
    (void)method;
    if(f<0)return;
    if(wl3_own_creation_resume_active()) {
        if(!wl3_own_creation_resume_seed()) {wl3_fail_closed("creation rejoin lost edited PcData; refusing starter overwrite");return;}
        ((void (*)(void *,int,const MethodInfo *))wl3_method_pointer(saved_method))(self,f,saved_method);
        return;
    }
    if(!wl3_feature_active(&own_spawn) || f==0) { ((void (*)(void *,int,const MethodInfo *))wl3_method_pointer(creation_method))(self,f,creation_method);return; }
    slot=(f==232 && !wl3_player_present(1))?1:wl3_own_slot(f);
    /* Vanilla resets the dictionary on every player's call. Initialize once
     * for host, then append guests. B uses slot 2 with both guests, or slot 1
     * when it is the only guest; its faction remains 232 in either case. */
    game=own_game();if(!game)return;dict=OF(void *,game,0xb8);
    data=own_invoke(data_method,self,NULL,&ok);if(!ok || !data || !dict)return;
    args[0]=&slot;args[1]=data;
    if(!own_call(dict,"set_Item",2,args))return;
    own_invoke(positions_method,self,NULL,&ok);if(!ok)return;
    args[0]=data;args[1]=&slot;args[2]=&f;args[3]=&callback;
    own_invoke(spawn_method,game,args,&ok);
    wl3_log("own_spawn guest placeholder slot=%d faction=%d result=%d",slot,f,ok);
}
static int post(void) {
    Il2CppClass *c=wl3_class("InXile.Transitions","ToGameSpawnLocalSquadStage");
    saved_method=wl3_method(c,"OnServerSpawnLocalParty",1);
    creation_method=wl3_method(c,"OnServerSpawnCharacterCreationLocalParty",1);
    data_method=wl3_method(c,"CreateCharacterCreationPCData",0);
    spawn_method=wl3_method(wl3_class("","Game"),"SpawnPc_Server",4);
    positions_method=wl3_method(c,"OnServerSetStartPositions",0);
    return saved_method && creation_method && data_method && spawn_method && positions_method;
}
static const unsigned char pass_bytes[]={0x33,0xd2,0x38,0x51,0x32,0x0f,0x94,0xc2};
static const unsigned char pass_new[]={0x48,0x8b,0xd1,0x90,0x90,0x90,0x90,0x90};
static const unsigned char saved_bytes[]={0xe8,0xfc,0x69,0xff,0xff,0xff,0xc3,0x48,0x83,0xc7,0x8,0x8b,0xcb};
static const unsigned char creation_bytes[]={0xe8,0xed,0x65,0xff,0xff,0xff,0xc3,0x48,0x83,0xc7,0x8,0x8b,0xcb};
static const wl3_fixup call_fix[]={{1,5,WL3_REL32}};
static const wl3_patch patches[]={
    {{"spawn reference argument",0x2BA1D93,pass_bytes,NULL,sizeof(pass_bytes),NULL,0},0,8,WL3_BYTES,pass_new,0,NULL},
    {{"spawn saved faction",0x2BA1DAF,saved_bytes,NULL,sizeof(saved_bytes),call_fix,1},0,5,WL3_CALL,NULL,0,(void *)saved_call},
    {{"spawn creation faction",0x2BA1DBE,creation_bytes,NULL,sizeof(creation_bytes),call_fix,1},0,5,WL3_CALL,NULL,0,(void *)creation_call}
};
static const wl3_offset_check offsets[]={
    {"InXile.WL3","PlayerReference","NetworkConnectionToClient",0x28},
    {"InXile.WL3","PlayerReference","IsServerPlayer",0x32},
    {"","Game","pcData",0xb8}
};
static const char *const deps[]={"identity_assign","identity_orphans","own_runtime"};
static wl3_feature own_spawn={"own_spawn",WL3_REQUIRES_3P|WL3_MANDATORY,patches,WL3_COUNT(patches),NULL,0,offsets,WL3_COUNT(offsets),post,deps,WL3_COUNT(deps),0,0};
WL3_REGISTER(own_spawn);

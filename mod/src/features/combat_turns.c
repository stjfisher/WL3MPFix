#include "../core/il2cpp.h"
#include "../game/players.h"
#include "combat_gate.h"
#include "combat_turns_api.h"
#include <string.h>
#define F(t,p,o) (*(t *)((unsigned char *)(p)+(o)))
extern int wl3_combat_rank(int);
extern bool wl3_combat_bleed(int,int);
extern int wl3_combat_first(const int *,const bool *,size_t,int);
extern size_t wl3_combat_order(const int *,const bool *,size_t,bool,int,int,int *);
static wl3_feature combat_turns;
static Il2CppClass *faction_parent;
static const MethodInfo *hate_method,*capacity_method;
static void (*sort_original)(void *,bool,int,const MethodInfo *);
static void (*merge_original)(void *,int,const MethodInfo *);
static Il2CppClass *(*object_class)(Il2CppObject *);
/* Concrete List<T> layouts are validated at post-init, including _version. */
static int list_count(void *list) {
    void *a;
    int n;
    if(!list)return 0;
    a=F(void *,list,0x10);n=F(int,list,0x18);
    if(!a || n<0 || (size_t)n>F(size_t,a,0x18))return 0;
    return n;
}
static void *pc_at(void *list,int i) {
    return F(void *,F(void *,list,0x10),0x20+(size_t)i*8);
}
static bool contains(void *self,int f) {
    void *l=F(void *,self,0x98);int n=list_count(l);
    for(int i=0;i<n;++i)if(F(int,F(void *,l,0x10),0x20+(size_t)i*4)==f)return true;
    return false;
}
/* Public t10 interface: pass the CombatZone represented by the banner/event.
 * -1 means no player turn (or this feature is disabled). No global cached zone. */
int wl3_combat_current_player_faction(void *zone) {
    int f;
    if(!zone || !wl3_feature_active(&combat_turns))return WL3_FACTION_PENDING;
    f=F(int,zone,0xb4);
    return wl3_is_player_faction(f)?f:WL3_FACTION_PENDING;
}
int wl3_combat_turns_in_force(void) {return wl3_feature_active(&combat_turns);}
static void sort_detour(void *self,bool custom,int joining,const MethodInfo *m) {
    void *l,*fm=NULL,*a;int in[256],out[258],n;bool hostile[256];size_t count;
    if(!wl3_feature_active(&combat_turns)){sort_original(self,custom,joining,m);return;}
    l=F(void *,self,0x98);n=list_count(l);
    if(!l || n>256 || !wl3_static_get(faction_parent,"instance",&fm) || !fm) {
        wl3_log("combat_turns invalid faction order; unchanged");return;
    }
    a=F(void *,l,0x10);
    for(int i=0;i<n;++i) {
        in[i]=F(int,a,0x20+(size_t)i*4);
        hostile[i]=!wl3_is_player_faction(in[i]) &&
            ((bool (*)(void *,int,const MethodInfo *))wl3_method_pointer(hate_method))(fm,in[i],hate_method);
    }
    count=wl3_combat_order(in,hostile,(size_t)n,custom,F(int,self,0xb4),joining,out);
    if(count>F(size_t,a,0x18)) {
        ((void (*)(void *,int,const MethodInfo *))wl3_method_pointer(capacity_method))(l,(int)count,capacity_method);
        a=F(void *,l,0x10);
    }
    if(!a || count>F(size_t,a,0x18)){wl3_log("combat_turns order capacity failure");return;}
    memcpy((char *)a+0x20,out,count*sizeof(int));F(int,l,0x18)=(int)count;
    F(unsigned int,l,0x1c)++;
    wl3_debug("combat_turns sort zone=%p count=%zu first=%d second=%d third=%d custom=%d",self,count,count?out[0]:-1,count>1?out[1]:-1,count>2?out[2]:-1,custom);
}
static void merge_detour(void *self,int joining,const MethodInfo *m) {
    if(!wl3_feature_active(&combat_turns)){merge_original(self,joining,m);return;}
    sort_detour(self,!contains(self,joining),joining,NULL);
}
enum { FIRST,PLAYER,END_HOST,END_GUEST,SKIP_HOST,SKIP_GUEST,COMPLETE,AOE,SCORE,NPC_LEAVE,GATE_COUNT };
__declspec(align(4096)) static unsigned char gates[4096];
static void *gate_original[GATE_COUNT];
static uintptr_t next(DWORD rva) {return (uintptr_t)wl3_rva(rva);}
static uintptr_t dispatch(wl3_combat_frame *r,unsigned int id) {
    void *z=(void *)r->rbx,*pc=(void *)r->rax,*l;int f;
    if(!wl3_feature_active(&combat_turns))return (uintptr_t)gate_original[id];
    switch(id) {
    case FIRST: {
        int owners[256];bool eligible[256];int n;
        f=F(int,z,0xb4);l=F(void *,z,0x60);n=list_count(l);
        if(!F(bool,z,0x48) && n<=256) {
            for(int i=0;i<n;++i) {
                pc=pc_at(l,i);owners[i]=pc?F(int,pc,0x164):WL3_FACTION_PENDING;
                eligible[i]=pc && !F(bool,pc,0x190) && contains(z,owners[i]);
            }
            f=wl3_combat_first(owners,eligible,(size_t)n,f);F(int,z,0xb4)=f;
        }
        F(int,z,0xb0)=f;F(bool,z,0x4c)=true;r->rax=(unsigned int)f;
        return next(wl3_is_player_faction(f)?0x10bdd1e:0x10bddf8);
    }
    case PLAYER:
        f=F(int,z,0xb4);r->rcx=(unsigned int)f;
        wl3_debug("combat_turns server switch zone=%p faction=%d player=%d",z,f,wl3_is_player_faction(f));
        return next(wl3_is_player_faction(f)?0x10bdf44:0x10bded1);
    case END_HOST:case END_GUEST:
        return next(wl3_combat_bleed(F(int,pc,0x164),F(int,z,0xb4))?0x10b3d36:0x10b3d67);
    case SKIP_HOST:case SKIP_GUEST:
        return next(wl3_combat_bleed(F(int,pc,0x164),F(int,z,0xb4))?0x10be4d5:0x10be506);
    case COMPLETE:
        return next(wl3_is_player_faction((int)r->rcx)?0x10b9201:0x10b92a5);
    case AOE:
        f=F(int,(void *)r->rdi,0x164);r->rcx=(unsigned int)f;r->rax=wl3_is_player_faction(f);
        return next(0x1083ea9);
    case SCORE:
        f=F(int,z,0x164);r->rax=(unsigned int)f;
        return next(wl3_is_player_faction(f)?0x1173609:0x117364f);
    case NPC_LEAVE:
        /* rax = the leaving NPC's FactionTemplate (Mob.currentFaction); 0x10BA849 returns, 0x10BAA91 goes on towards
         * CallRpcRemoveFactionFromCombat for the NPC's faction. */
        return next(wl3_is_player_faction(F(int,pc,0x20))?0x10ba849:0x10baa91);
    default:return (uintptr_t)gate_original[id];
    }
}
static int make_gates(void) {return wl3_combat_gates_make(gates,sizeof(gates),GATE_COUNT,dispatch);}
/* GENERATED_HOOKS */
static const unsigned char b_sort[]={0x40,0x53,0x56,0x57,0x41,0x55,0x41,0x57,0x48,0x83,0xec,0x40,0x80,0x3d,0x3b,0x77,0xb2,0x02,0x00};
static const unsigned char b_merge[]={0x48,0x89,0x5c,0x24,0x08,0x48,0x89,0x74,0x24,0x10,0x57,0x48,0x83,0xec,0x20,0x80,0x3d,0x4c,0xba,0xb2,0x02,0x00};
static const unsigned char b_FIRST[]={0x8b,0x83,0xb4,0x00,0x00,0x00,0x89,0x83,0xb0,0x00,0x00,0x00,0xc6,0x43,0x4c,0x01,0x83,0xf8,0x01,0x0f,0x87,0xda,0x00,0x00,0x00,0x48,0x8b,0x43,0x60,0x48,0x85,0xc0};
static const unsigned char b_PLAYER[]={0x8b,0x8b,0xb4,0x00,0x00,0x00,0x39,0x88,0x10,0x01,0x00,0x00,0x0f,0x84,0xd5,0x00,0x00,0x00,0x44,0x38,0x25,0x20,0x68,0xb2,0x02,0x75,0x18,0x8b,0x0d,0x0e,0x8e,0x36,0x02};
static const unsigned char b_END_HOST[]={0x83,0xb8,0x64,0x01,0x00,0x00,0x00,0x74,0x3e,0x33,0xd2,0x48,0x8b,0xcb,0xe8,0x6e,0x4a,0x00,0x00,0x84,0xc0,0x74,0x61,0x48,0x8b,0x8b,0x88,0x00,0x00,0x00,0x48,0x85,0xc9};
static const unsigned char b_END_GUEST[]={0x83,0xb8,0x64,0x01,0x00,0x00,0x01,0x75,0x31,0x48,0x8b,0x8b,0x88,0x00,0x00,0x00,0x48,0x85,0xc9,0x0f,0x84,0x5b,0x02,0x00,0x00,0x4c,0x8b,0x05,0xcb,0xf0,0xb7,0x02};
static const unsigned char b_SKIP_HOST[]={0x44,0x39,0xa0,0x64,0x01,0x00,0x00,0x74,0x3e,0x33,0xd2,0x48,0x8b,0xcb,0xe8,0xcf,0xa2,0xff,0xff,0x84,0xc0,0x74,0x61,0x48,0x8b,0x8b,0x88,0x00,0x00,0x00,0x48,0x85,0xc9};
static const unsigned char b_SKIP_GUEST[]={0x83,0xb8,0x64,0x01,0x00,0x00,0x01,0x75,0x31,0x48,0x8b,0x8b,0x88,0x00,0x00,0x00,0x48,0x85,0xc9,0x0f,0x84,0x27,0x07,0x00,0x00,0x4c,0x8b,0x05,0x2c,0x49,0xb7,0x02};
static const unsigned char b_COMPLETE[]={0x83,0xf9,0x01,0x0f,0x87,0xe4,0x00,0x00,0x00,0x48,0x8b,0x0d,0x58,0xe0,0xb5,0x02,0xf6,0x81,0x2f,0x01,0x00,0x00,0x02,0x74,0x0e,0x83,0xb9,0xe0,0x00,0x00,0x00,0x00};
static const wl3_fixup f_COMPLETE[]={{5,9,WL3_REL32}};
static const unsigned char b_AOE[]={0x8b,0x8f,0x64,0x01,0x00,0x00,0x85,0xc9,0x74,0x09,0x33,0xc0,0x3b,0xce,0x0f,0x94,0xc0,0xeb,0x02,0x8b,0xc6,0x45,0x84,0xff,0x74,0x04,0x84,0xc0,0x74,0x09,0x41,0x84,0xc6};
static const unsigned char b_SCORE[]={0x8b,0x83,0x64,0x01,0x00,0x00,0x85,0xc0,0x74,0x05,0x83,0xf8,0x01,0x75,0x46,0x48,0x8b,0x0d,0x80,0x7a,0xb1,0x02,0xf6,0x81,0x2f,0x01,0x00,0x00,0x02,0x74,0x0e,0x44,0x39,0xb1,0xe0,0x00,0x00,0x00};
/* RemoveMobFromCombat_Server's NPC branch, VA 0x1810BAA88: cmp [rax+20h],ebx (ebx = 0); je 0x1810BA849; then the same
 * test against 1. hookgen.py 0x10BAA88 --min 9 --expect 32. */
static const unsigned char b_NPC_LEAVE[]={0x39,0x58,0x20,0x0f,0x84,0xb8,0xfd,0xff,0xff,0x33,0xd2,0x49,0x8b,0xcf,0xe8,0x15,0xc3,0x77,0xff,0x48,0x85,0xc0,0x0f,0x84,0x60,0x04,0x00,0x00,0x83,0x78,0x20,0x01};
static const wl3_fixup f_NPC_LEAVE[]={{5,9,WL3_REL32}};
static const wl3_hook hooks[]={
    {{"combat.sort",0x10BCF30,b_sort,NULL,sizeof(b_sort),NULL,0},6,(void *)sort_detour,&sort_original},
    {{"combat.merge",0x10B8C20,b_merge,NULL,sizeof(b_merge),NULL,0},5,(void *)merge_detour,&merge_original},
    {{"combat.FIRST",0x10BDD05,b_FIRST,NULL,sizeof(b_FIRST),NULL,0},6,gates+FIRST*WL3_COMBAT_GATE_BYTES,&gate_original[FIRST]},
    {{"combat.PLAYER",0x10BDE5D,b_PLAYER,NULL,sizeof(b_PLAYER),NULL,0},6,gates+PLAYER*WL3_COMBAT_GATE_BYTES,&gate_original[PLAYER]},
    {{"combat.END_HOST",0x10B3CEF,b_END_HOST,NULL,sizeof(b_END_HOST),NULL,0},7,gates+END_HOST*WL3_COMBAT_GATE_BYTES,&gate_original[END_HOST]},
    {{"combat.END_GUEST",0x10B3D2D,b_END_GUEST,NULL,sizeof(b_END_GUEST),NULL,0},7,gates+END_GUEST*WL3_COMBAT_GATE_BYTES,&gate_original[END_GUEST]},
    {{"combat.SKIP_HOST",0x10BE48E,b_SKIP_HOST,NULL,sizeof(b_SKIP_HOST),NULL,0},7,gates+SKIP_HOST*WL3_COMBAT_GATE_BYTES,&gate_original[SKIP_HOST]},
    {{"combat.SKIP_GUEST",0x10BE4CC,b_SKIP_GUEST,NULL,sizeof(b_SKIP_GUEST),NULL,0},7,gates+SKIP_GUEST*WL3_COMBAT_GATE_BYTES,&gate_original[SKIP_GUEST]},
    {{"combat.COMPLETE",0x10B91B8,b_COMPLETE,NULL,sizeof(b_COMPLETE),f_COMPLETE,WL3_COUNT(f_COMPLETE)},9,gates+COMPLETE*WL3_COMBAT_GATE_BYTES,&gate_original[COMPLETE]},
    {{"combat.AOE",0x1083E94,b_AOE,NULL,sizeof(b_AOE),NULL,0},6,gates+AOE*WL3_COMBAT_GATE_BYTES,&gate_original[AOE]},
    {{"combat.SCORE",0x11735FA,b_SCORE,NULL,sizeof(b_SCORE),NULL,0},6,gates+SCORE*WL3_COMBAT_GATE_BYTES,&gate_original[SCORE]},
    {{"combat.NPC_LEAVE",0x10BAA88,b_NPC_LEAVE,NULL,sizeof(b_NPC_LEAVE),f_NPC_LEAVE,WL3_COUNT(f_NPC_LEAVE)},9,gates+NPC_LEAVE*WL3_COMBAT_GATE_BYTES,&gate_original[NPC_LEAVE]}
};
/* END_GENERATED_HOOKS */
/* CheckForEndCombat_Server's Liberty/permadeath ranger-existence exception
 * must inspect all player-owned PCs, not just the host's local squad.
 * cmb_turn1.c:2012-2050; dump.cs Game.pcs=0x78. Read-only list choice. */
static const unsigned char end_party_bytes[]={0x4c,0x8b,0x79,0x68,0x4d,0x85,0xff,0x0f,0x84,0x60,0x01,0,0,0x41,0x8b,0x6f,0x18};
static const wl3_fixup end_party_fixups[]={{9,13,WL3_REL32}};
static const wl3_patch patches[]={
    {{"combat.permadeath_all_party",0x10b1e18,end_party_bytes,NULL,sizeof(end_party_bytes),end_party_fixups,1},3,1,WL3_VALUE,NULL,0x78,NULL}
};
static const wl3_offset_check offsets[]={
    {"","CombatZone","factionsInCombat",0x98},{"","CombatZone","currentFaction",0xb4},
    {"","CombatZone","startingFaction",0xb0},{"","CombatZone","firstRoundStarted",0x4c},
    {"","CombatZone","npcsGoFirstInCombat",0x48},{"","CombatZone","<pcs>k__BackingField",0x60},
    {"","Mob","faction",0x164},{"","Mob","shouldHaveNoAPOnTurnStart",0x190},
    {"","FactionTemplate","faction",0x20},
    {"","Game","localParty",0x68},{"","Game","pcs",0x78}
};
static int post(void) {
    Il2CppClass *z=wl3_class("","CombatZone"),*lc,*pc;
    const MethodInfo *(*methods)(Il2CppClass *,void **)=(const MethodInfo *(*)(Il2CppClass *,void **))wl3_il2cpp_export("il2cpp_class_get_methods");
    Il2CppClass *(*parent)(Il2CppClass *)=(Il2CppClass *(*)(Il2CppClass *))wl3_il2cpp_export("il2cpp_class_get_parent");
    FieldInfo *(*field)(Il2CppClass *,const char *)=(FieldInfo *(*)(Il2CppClass *,const char *))wl3_il2cpp_export("il2cpp_class_get_field_from_name");
    const void *(*type)(FieldInfo *)=(const void *(*)(FieldInfo *))wl3_il2cpp_export("il2cpp_field_get_type");
    Il2CppClass *(*from)(const void *)=(Il2CppClass *(*)(const void *))wl3_il2cpp_export("il2cpp_class_from_type");
    object_class=(Il2CppClass *(*)(Il2CppObject *))wl3_il2cpp_export("il2cpp_object_get_class");
    if(!z || !parent || !field || !type || !from || !object_class || !methods)return 0;
    faction_parent=parent(wl3_class("","FactionManager"));
    /* Factions and Int32 overloads have identical arity/native scalar ABI.
     * SortFactions' CALL at 10BD207 explicitly targets 1004130. */
    {void *it=NULL;const MethodInfo *candidate;
     while((candidate=methods(wl3_class("","FactionManager"),&it))!=NULL)
        if(wl3_method_pointer(candidate)==wl3_rva(0x1004130)){hate_method=candidate;break;}}
    lc=from(type(field(z,"factionsInCombat")));pc=from(type(field(z,"<pcs>k__BackingField")));
    if(!lc || !pc || !faction_parent || !hate_method)return 0;
    capacity_method=wl3_method(lc,"set_Capacity",1);
    if(!capacity_method || wl3_field_offset(lc,"_items")!=0x10 || wl3_field_offset(lc,"_size")!=0x18 ||
       wl3_field_offset(lc,"_version")!=0x1c || wl3_field_offset(pc,"_items")!=0x10 || wl3_field_offset(pc,"_size")!=0x18)return 0;
    return make_gates();
}
static const char *const deps[]={"identity_assign","combat_turnflow"};
static wl3_feature combat_turns={"combat_turns",WL3_REQUIRES_3P|WL3_MANDATORY,patches,WL3_COUNT(patches),hooks,WL3_COUNT(hooks),offsets,WL3_COUNT(offsets),post,deps,WL3_COUNT(deps),0,0};
WL3_REGISTER(combat_turns);

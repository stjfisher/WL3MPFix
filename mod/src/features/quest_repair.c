/* quest_repair (t30-quest-state): OPT-IN one-time repair of the Top Doc state left by field test 4.
 *
 * A field-test campaign (its quicksaves, autosave and "Downtown Colorado Springs" save) holds:
 *   mission_a2001_topdoc (hash 214765561) succeeded via end node 10 (t=2147),
 *   a2001_TopDoc_ParkerOfferedQuest=2, a2001_TopDoc_ParkerGotEnoughAntibiotics=1,
 *   a2001_DocParker_Dead=0 (absent) and a2001_DocParker_OfferingToJoinRangers=0 (absent).
 * The last value can only be set by Doc Parker's node 111 responses (112->116 sets 2, 113->114 and
 * 257->258 set 1). Guest A's conversation was closed at node 111 (quest_convguard.c), so the root node
 * of a2001_docparker_atmedicalcamp skips its post-quest branches 117 (==1) and 123 (==2) and falls
 * through to hub node 30, whose response 31 leads unconditionally to node 137/138: the quest offer.
 * Node 116 (Parker joins the Rangers, a1001_RangerHQ_Medbay_Restored, Home Away From Home Part 2
 * addendum 4) is unreachable from that state.
 *
 * Repair: set a2001_DocParker_OfferingToJoinRangers=1, the value of responses 113/257 ("not now") and
 * of the developers' own debug shortcut (a2001_mrdebug_downtowncospring node 88 sets OfferedQuest=2,
 * GotEnoughAntibiotics=1 and OfferingToJoinRangers=1 together). The root node then routes to node 117,
 * where Parker repeats the Rangers offer (118 accepts -> 116). Nothing else is touched.
 *
 * Opt-in: WL3MPFix.ini [WL3MPFix] RepairTopDocParker=1 (default 0) on the HOST. Without it the state
 * is only reported in WL3MPFix.log. Only the exact state above matches (quest_logic.c), so the repair
 * is idempotent: once applied (or after any vanilla choice at node 111) it never matches again.
 *
 * When: GlobalVariables.LoadData (RVA 0xFCA470, called from SaveLoadManager.LoadData on every peer,
 * re/out/t30_load.c) arms the check on the host. DramaManager.Update (RVA 0x1298D90, server-only body,
 * re/out/t30_drama.c) applies it once the scene is ready, every player has left PendingGameplay
 * (Lobby lists), a local player instance exists and 2 s have passed. The value is written with the
 * game's own GlobalVariables.SetVariable(string,int) (RVA 0xFCABD0, re/out/t30_globals.c), which
 * publishes the vanilla GlobalEventInfo_SetGlobalVariable to every client and is saved with the next
 * save. No mod wire message, no save-file edit, no protocol change; works with 2 or 3 players. */
#include "../core/framework.h"
#include "../core/il2cpp.h"
#include "../core/early.h"
#include "quest_api.h"
#include <stdbool.h>
#include <string.h>

#define QR_F(t,p,o) (*(t *)((unsigned char *)(p)+(o)))
#define QR_DRAMA_IN_SCENE 0x30u   /* DramaManager.inGameScene */
#define QR_MANAGER_LOBBY  0x18u   /* LobbyManager2.Lobby */
#define QR_LOBBY_PENDING  0x20u   /* Lobby.PendingGameplayPlayers */
#define QR_LOBBY_GAMEPLAY 0x28u   /* Lobby.PlayersInGameplay */
#define QR_LIST_SIZE      0x18u   /* List<T>._size */
#define QR_SETTLE_MS      2000u
#define QR_GIVE_UP_MS     180000u

static const char *const QR_OFFERED="a2001_TopDoc_ParkerOfferedQuest";
static const char *const QR_ENOUGH="a2001_TopDoc_ParkerGotEnoughAntibiotics";
static const char *const QR_JOIN="a2001_DocParker_OfferingToJoinRangers";
static const char *const QR_DEAD="a2001_DocParker_Dead";

/* Game access, replaceable by the unit test. get_global returns INT32_MIN when unavailable. */
typedef struct {
    int (*is_server)(void);
    int (*scene_ready)(void *drama_manager);
    int (*players_ready)(void);
    int (*local_player)(void);
    int (*get_global)(const char *name);
    int (*set_global)(const char *name,int value);
    int (*quest_succeeded)(int hash);
} qr_ops;

typedef void (*qr_load_fn)(void *,void *,const MethodInfo *);
typedef void (*qr_update_fn)(void *,const MethodInfo *);

static wl3_feature quest_repair;
static qr_load_fn load_original;
static qr_update_fn update_original;
static qr_ops ops;
static int repair_enabled;           /* RepairTopDocParker, read once at post_init */
static volatile LONG armed;
static ULONGLONG armed_at,ready_since,next_check;
static unsigned checks,repairs,reports;

#define QR_UNKNOWN (-2147483647-1)

/* One evaluation after a load. Returns 2 repaired, 1 reported only, 0 nothing to do, -1 error. */
static int evaluate(void) {
    int offered=ops.get_global(QR_OFFERED),enough=ops.get_global(QR_ENOUGH),join=ops.get_global(QR_JOIN);
    int dead=ops.get_global(QR_DEAD),done=ops.quest_succeeded(WL3_TOPDOC_QUEST_HASH),after;
    ++checks;
    if(offered==QR_UNKNOWN || enough==QR_UNKNOWN || join==QR_UNKNOWN || dead==QR_UNKNOWN || done<0) {
        wl3_log("quest_repair: Top Doc check skipped: globals/quests unreadable (%d %d %d %d %d)",offered,enough,join,dead,done);return -1;
    }
    if(!wl3_topdoc_inconsistent(offered,enough,join,dead,done)) {
        wl3_debug("quest_repair: Top Doc state consistent (OfferedQuest=%d GotEnoughAntibiotics=%d OfferingToJoinRangers=%d Dead=%d succeeded=%d)",offered,enough,join,dead,done);
        return 0;
    }
    if(!repair_enabled) {
        ++reports;
        wl3_log("quest_repair: Top Doc inconsistency in this save: quest succeeded, %s=2, %s=1, %s=0 (Doc Parker's node 111 was never answered), "
                "so Doc Parker offers Top Doc again. NOT changed: RepairTopDocParker=0. To repair once, set RepairTopDocParker=1 in the host's WL3MPFix.ini.",
                QR_OFFERED,QR_ENOUGH,QR_JOIN);
        return 1;
    }
    if(!ops.set_global(QR_JOIN,WL3_TOPDOC_REPAIR_VALUE) || (after=ops.get_global(QR_JOIN))!=WL3_TOPDOC_REPAIR_VALUE) {
        wl3_log("quest_repair: Top Doc repair FAILED: %s could not be set (now %d); nothing else changed",QR_JOIN,ops.get_global(QR_JOIN));
        return -1;
    }
    ++repairs;
    wl3_log("quest_repair: Top Doc REPAIRED (RepairTopDocParker=1): %s 0 -> %d via GlobalVariables.SetVariable (replicated to all players, kept by the next save). "
            "Doc Parker now continues at node 117 (his offer to join the Rangers) instead of offering Top Doc again.",QR_JOIN,after);
    return 2;
}

static void load_detour(void *self,void *data,const MethodInfo *m) {
    load_original(self,data,m);
    if(!wl3_feature_active(&quest_repair) || !ops.is_server())return;
    armed_at=GetTickCount64();ready_since=0;next_check=0;
    InterlockedExchange(&armed,1);
}

static void update_detour(void *self,const MethodInfo *m) {
    ULONGLONG now;
    update_original(self,m);
    if(!InterlockedCompareExchange(&armed,0,0))return;
    if(!wl3_feature_active(&quest_repair) || !self) {InterlockedExchange(&armed,0);return;}
    now=GetTickCount64();if(now<next_check)return;next_check=now+250;
    if(!ops.is_server()) {InterlockedExchange(&armed,0);return;}
    if(!ops.scene_ready(self) || !ops.players_ready() || !ops.local_player()) {
        ready_since=0;
        if(now>armed_at+QR_GIVE_UP_MS) {InterlockedExchange(&armed,0);wl3_log("quest_repair: players did not all reach gameplay within %u s; Top Doc check skipped for this load",QR_GIVE_UP_MS/1000u);}
        return;
    }
    if(!ready_since) {ready_since=now;return;}
    if(now<ready_since+QR_SETTLE_MS)return;
    InterlockedExchange(&armed,0);
    evaluate();
}

/* Harness probe (quest_debugcmd.c). Read-only; main thread. */
void wl3_quest_repair_stats(int *enabled,int *pending,unsigned *checks_out,unsigned *repairs_out,unsigned *reports_out) {
    if(enabled)*enabled=repair_enabled;
    if(pending)*pending=(int)InterlockedCompareExchange(&armed,0,0);
    if(checks_out)*checks_out=checks;
    if(repairs_out)*repairs_out=repairs;
    if(reports_out)*reports_out=reports;
}
int wl3_quest_global(const char *name) {return wl3_feature_active(&quest_repair) && ops.get_global?ops.get_global(name):QR_UNKNOWN;}
int wl3_quest_succeeded(int hash) {return wl3_feature_active(&quest_repair) && ops.quest_succeeded?ops.quest_succeeded(hash):-1;}

#ifndef WL3_QUEST_TEST
static const MethodInfo *server_m,*getvar_m,*setvar_m,*succeeded_m;
static Il2CppClass *globals_class,*quests_class,*lobby_class,*has_class;
static Il2CppClass *(*class_parent)(Il2CppClass *);

static const MethodInfo *method_at(Il2CppClass *klass,const char *name,DWORD rva) {
    const MethodInfo *(*next)(Il2CppClass *,void **)=(const MethodInfo *(*)(Il2CppClass *,void **))wl3_il2cpp_export("il2cpp_class_get_methods");
    const char *(*mname)(const MethodInfo *)=(const char *(*)(const MethodInfo *))wl3_il2cpp_export("il2cpp_method_get_name");
    void *it=NULL;const MethodInfo *m,*found=NULL;
    if(!klass || !next || !mname)return NULL;
    while((m=next(klass,&it))!=NULL)if(wl3_method_pointer(m)==wl3_rva(rva) && !strcmp(mname(m),name))found=m;
    return found;
}
/* MonoBehaviourSingleton<T>.instance lives on the generic base class. */
static void *singleton(Il2CppClass *c) {
    void *p=NULL;
    for(;c;c=class_parent(c))if(wl3_static_get(c,"instance",&p))return p;
    return NULL;
}
static int real_is_server(void) {return ((bool (*)(const MethodInfo *))wl3_method_pointer(server_m))(server_m)?1:0;}
static int real_scene_ready(void *drama) {return QR_F(bool,drama,QR_DRAMA_IN_SCENE)?1:0;}
static int list_size(void *list) {return list?QR_F(int,list,QR_LIST_SIZE):-1;}
static int real_players_ready(void) {
    void *manager=singleton(lobby_class),*lobby=manager?QR_F(void *,manager,QR_MANAGER_LOBBY):NULL;
    if(!lobby)return 0;
    return wl3_quest_players_ready(list_size(QR_F(void *,lobby,QR_LOBBY_PENDING)),list_size(QR_F(void *,lobby,QR_LOBBY_GAMEPLAY)));
}
static int real_local_player(void) {
    bool b=false;
    return wl3_static_get(has_class,"<LocalPlayerInstance>k__BackingField",&b) && b;
}
static int real_get_global(const char *name) {
    void *g=singleton(globals_class);Il2CppString *s=wl3_string_new(name);
    if(!g || !s)return QR_UNKNOWN;
    return ((int (*)(void *,Il2CppString *,const MethodInfo *))wl3_method_pointer(getvar_m))(g,s,getvar_m);
}
static int real_set_global(const char *name,int value) {
    void *g=singleton(globals_class);Il2CppString *s=wl3_string_new(name);
    if(!g || !s)return 0;
    ((void (*)(void *,Il2CppString *,int,const MethodInfo *))wl3_method_pointer(setvar_m))(g,s,value,setvar_m);
    return 1;
}
static int real_quest_succeeded(int hash) {
    void *q=singleton(quests_class);
    if(!q)return -1;
    return ((bool (*)(void *,int,const MethodInfo *))wl3_method_pointer(succeeded_m))(q,hash,succeeded_m)?1:0;
}

/* [WL3MPFix] RepairTopDocParker in the same WL3MPFix.ini the core reads (local-test instance dir first,
 * then next to WL3.exe). Anything but exactly 0/1 keeps the safe default 0. */
static int read_flag(void) {
    wchar_t ini[MAX_PATH],wide[32];char text[32];int value=0;DWORD n;
    if(!wl3_local_path(ini,L"WL3MPFix.ini") || GetFileAttributesW(ini)==INVALID_FILE_ATTRIBUTES) {
        n=GetModuleFileNameW(NULL,ini,MAX_PATH);
        if(!n || n>=MAX_PATH)return 0;
        while(n && ini[n-1]!=L'\\')--n;
        ini[n]=0;
        if(wcscat_s(ini,MAX_PATH,L"WL3MPFix.ini"))return 0;
    }
    GetPrivateProfileStringW(L"WL3MPFix",L"RepairTopDocParker",L"0",wide,32,ini);
    if(!WideCharToMultiByte(CP_UTF8,0,wide,-1,text,sizeof(text),NULL,NULL) || !wl3_quest_parse_flag(text,&value)) {
        wl3_log("quest_repair: invalid RepairTopDocParker value; using 0");return 0;
    }
    return value;
}

static int post(void) {
    class_parent=(Il2CppClass *(*)(Il2CppClass *))wl3_il2cpp_export("il2cpp_class_get_parent");
    globals_class=wl3_class("","GlobalVariables");quests_class=wl3_class("","QuestManager");
    lobby_class=wl3_class("InXile.WL3.NetCode.LobbySystems","LobbyManager2");has_class=wl3_class("","Has");
    server_m=method_at(wl3_class("","NetworkUtils"),"get_IsServer",0x947750);
    getvar_m=method_at(globals_class,"GetVariable",0xFCA250);
    setvar_m=method_at(globals_class,"SetVariable",0xFCABD0);
    succeeded_m=method_at(quests_class,"WasQuestSucceeded",0xD086F0);
    if(!class_parent || !globals_class || !quests_class || !lobby_class || !has_class || !server_m || !getvar_m || !setvar_m || !succeeded_m) {
        wl3_log("quest_repair: metadata check failed (NetworkUtils.get_IsServer 0x947750, GlobalVariables.GetVariable(string) 0xFCA250, "
                "SetVariable(string,int) 0xFCABD0, QuestManager.WasQuestSucceeded 0xD086F0, LobbyManager2, Has)");
        return 0;
    }
    ops.is_server=real_is_server;ops.scene_ready=real_scene_ready;ops.players_ready=real_players_ready;ops.local_player=real_local_player;
    ops.get_global=real_get_global;ops.set_global=real_set_global;ops.quest_succeeded=real_quest_succeeded;
    repair_enabled=read_flag();
    wl3_log("quest_repair ready: RepairTopDocParker=%d (%s)",repair_enabled,repair_enabled?"host repairs the Top Doc state once after a load":"report only");
    return 1;
}

/* hookgen 'GlobalVariables$$LoadData' (1 alias): FCA470 mov [rsp+10h],rsi (5 stolen) / push rdi /
 * sub rsp,40h / cmp byte [rip+2C198E3h],0 / mov rsi,rdx / mov rdi,rcx / jne +12h / mov ecx,[..] / call */
static const unsigned char load_bytes[]={0x48,0x89,0x74,0x24,0x10,0x57,0x48,0x83,0xec,0x40,0x80,0x3d,0xe3,0x98,0xc1,0x02,
    0x00,0x48,0x8b,0xf2,0x48,0x8b,0xf9,0x75,0x12,0x8b,0x0d,0x71,0x21,0x53,0x02,0xe8};
/* hookgen 'DramaManager$$Update' (1 alias): 1298D90 push rbp / sub rsp,20h (6 stolen) /
 * cmp byte [rip+294CDCBh],0 / mov rbp,rcx / jne +12h / mov ecx,[..] / call / mov byte [..] */
static const unsigned char update_bytes[]={0x40,0x55,0x48,0x83,0xec,0x20,0x80,0x3d,0xcb,0xcd,0x94,0x02,0x00,0x48,0x8b,0xe9,
    0x75,0x12,0x8b,0x0d,0x08,0xe4,0x18,0x02,0xe8,0x43,0x83,0x05,0xff,0xc6,0x05,0xb4};
static const wl3_hook hooks[]={
    {{"GlobalVariables$$LoadData (quest_repair arm)",0xFCA470,load_bytes,NULL,sizeof(load_bytes),NULL,0},5,(void *)load_detour,&load_original},
    {{"DramaManager$$Update (quest_repair apply)",0x1298D90,update_bytes,NULL,sizeof(update_bytes),NULL,0},6,(void *)update_detour,&update_original},
};
static const wl3_offset_check offsets[]={
    {"","DramaManager","inGameScene",QR_DRAMA_IN_SCENE},
    {"InXile.WL3.NetCode.LobbySystems","LobbyManager2","Lobby",QR_MANAGER_LOBBY},
    {"InXile.WL3.NetCode.LobbySystems","Lobby","PendingGameplayPlayers",QR_LOBBY_PENDING},
    {"InXile.WL3.NetCode.LobbySystems","Lobby","PlayersInGameplay",QR_LOBBY_GAMEPLAY},
};
/* Flags 0: a save repair, not a three-player feature; with RepairTopDocParker=0 (default) it only reads
 * and logs, so MaxPlayers=2 stays vanilla-equivalent. Not mandatory: a mismatch leaves the game untouched. */
static wl3_feature quest_repair={"quest_repair",0,NULL,0,hooks,WL3_COUNT(hooks),offsets,WL3_COUNT(offsets),post,NULL,0,0,0};
WL3_REGISTER(quest_repair);
#endif

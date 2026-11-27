/* angela_repeat: Angela Deth's first radio call no longer plays a second time (base-game bug, every player count).
 *
 * The call reaches the party two ways. The world-map trigger (TriggerRadioCall.DoOnTrigger, RVA 0xDC33E0) plays the
 * conversation and writes no global. The on-load check inlined in GlobalEventListener.CheckAllCalls (0xB03A80) queues
 * DoRadio_AngelaDethFirstCall (0xB099C0) at priority 1000 while radio_call_ANGELA_DETH_FIRST_CALL is 0 and fame is at
 * level 2 or Unwelcome Guests is complete, and only DoRadio writes that flag. A party that heard the call on the world
 * map hears it again at the first such arrival. EvaluateOnLoadRadioCalls (0xB0AD90) plays only the highest-priority
 * queued call of a load, so the repeat also takes that load's call from whatever else was due.
 *
 * On the host, when the queued call would be a repeat (0_0000_AngelaIntro is 1 and Lords of War, which the call starts,
 * has started, but the flag is 0), the Angela entry is left out of the queue and the flag is set with the game's own
 * InXileScripts.SetGlobalValue once CheckAllCalls returns, where DoRadio would have set it. The global replicates
 * through the game's GlobalEventInfo_SetGlobalVariable; nothing on the mod's wire or in the save format changes. */
#include "../game/fields.h"
#include <stdbool.h>

#define LISTENER_LORDS_OF_WAR 0x30
#define OPERATOR_EQUAL_TO 0
#define ADD_CALL_TO_LIST_RVA 0xB032A0u

static const char FLAG[] = "radio_call_ANGELA_DETH_FIRST_CALL";
static const char INTRO[] = "0_0000_AngelaIntro";

typedef void (*check_all_fn)(void *listener, const MethodInfo *method);
typedef void (*add_call_fn)(void *listener, int priority, void *on_chosen, const MethodInfo *method);
typedef bool (*is_global_fn)(Il2CppString *name, int op, int value, const MethodInfo *method);
typedef void (*set_global_fn)(Il2CppString *name, int value, const MethodInfo *method);
typedef bool (*is_server_fn)(const MethodInfo *method);
typedef int (*filename_hash_fn)(void *quest, const MethodInfo *method);
typedef bool (*quest_started_fn)(int quest_hash, const MethodInfo *method);

static wl3_feature angela_repeat;
static check_all_fn check_all_original;
static add_call_fn add_call_original;
static is_global_fn is_global;
static set_global_fn set_global;
static is_server_fn is_server;
static filename_hash_fn filename_hash;
static quest_started_fn quest_started;
static const MethodInfo *m_is_global, *m_set_global, *m_is_server, *m_filename_hash, *m_quest_started;
static bool flag_write_due; /* main thread only: CheckAllCalls runs in level-script coroutines */

static bool global_equals(const char *name, int value) {
    Il2CppString *s = wl3_string_new(name);
    return s && is_global(s, OPERATOR_EQUAL_TO, value, m_is_global);
}

/* Intro without Lords of War means the call was cut off before node 32 started the quest; vanilla's replay is then the
 * designers' re-offer, which stays. */
static bool is_repeat(void *listener) {
    void *lords;
    if (!is_server(m_is_server) || !global_equals(FLAG, 0) || !global_equals(INTRO, 1) || !listener) return false;
    lords = WL3_FIELD(void *, listener, LISTENER_LORDS_OF_WAR);
    return lords && quest_started(filename_hash(lords, m_filename_hash), m_quest_started);
}

static void add_call_redirect(void *listener, int priority, void *on_chosen, const MethodInfo *method) {
    if (wl3_feature_active(&angela_repeat) && is_repeat(listener)) {
        flag_write_due = true;
        return;
    }
    add_call_original(listener, priority, on_chosen, method);
}

static void write_flag(void) {
    Il2CppString *s = wl3_string_new(FLAG);
    if (s) set_global(s, 1, m_set_global);
    if (global_equals(FLAG, 1))
        wl3_log("angela_repeat: skipped a repeat of Angela Deth's first radio call (%s=1, Lords of War started) and set %s 0 -> 1 "
                "with InXileScripts.SetGlobalValue, as the call would have; the next eligible on-load radio call plays instead",
                INTRO, FLAG);
    else
        wl3_log("angela_repeat: skipped a repeat of Angela Deth's first radio call but FAILED to set %s to 1", FLAG);
}

/* The write waits for the pass to end, where DoRadio would run: the only caller, EvaluateOnLoadRadioCalls (+0x66), sorts
 * and plays the queue next. Writing earlier would let the La Perla check later in the same pass (0x180B0403A) queue
 * Gonzalez's Slavers Bounty call one load sooner than the base game does. */
static void check_all_detour(void *listener, const MethodInfo *method) {
    flag_write_due = false;
    check_all_original(listener, method);
    if (!flag_write_due || !wl3_feature_active(&angela_repeat)) return;
    flag_write_due = false;
    write_flag();
}

static const MethodInfo *method_at(const char *klass, const char *name, int argc, DWORD rva) {
    const MethodInfo *m = wl3_method(wl3_class("", klass), name, argc);
    return m && wl3_method_pointer(m) == wl3_rva(rva) ? m : NULL;
}

static int post(void) {
    const MethodInfo *add_call = method_at("GlobalEventListener", "AddCallToList", 2, ADD_CALL_TO_LIST_RVA);
    /* Set before any check: the redirected call must reach AddCallToList even if this feature's rollback fails. */
    add_call_original = (add_call_fn)wl3_rva(ADD_CALL_TO_LIST_RVA);
    m_is_global = method_at("InXileConditionals", "IsGlobalValue", 3, 0xAE8DB0);
    m_quest_started = method_at("InXileConditionals", "IsQuestStarted", 1, 0xAEB860);
    m_set_global = method_at("InXileScripts", "SetGlobalValue", 2, 0xB546B0);
    m_is_server = method_at("NetworkUtils", "get_IsServer", 0, 0x947750);
    m_filename_hash = method_at("QuestPickerObject", "get_FilenameHash", 0, 0xA653D0);
    if (!add_call || !m_is_global || !m_quest_started || !m_set_global || !m_is_server || !m_filename_hash) {
        wl3_log("angela_repeat: runtime method check FAIL (GlobalEventListener.AddCallToList 0xB032A0, InXileConditionals.IsGlobalValue "
                "0xAE8DB0 / IsQuestStarted(int) 0xAEB860, InXileScripts.SetGlobalValue(string,int) 0xB546B0, NetworkUtils.get_IsServer "
                "0x947750, QuestPickerObject.get_FilenameHash 0xA653D0)");
        return 0;
    }
    is_global = (is_global_fn)wl3_method_pointer(m_is_global);
    quest_started = (quest_started_fn)wl3_method_pointer(m_quest_started);
    set_global = (set_global_fn)wl3_method_pointer(m_set_global);
    is_server = (is_server_fn)wl3_method_pointer(m_is_server);
    filename_hash = (filename_hash_fn)wl3_method_pointer(m_filename_hash);
    wl3_log("angela_repeat ready: the host skips a repeat of Angela Deth's first radio call and sets %s itself", FLAG);
    return 1;
}

/* GlobalEventListener.CheckAllCalls, end of the inlined Angela check (re/disasm.py 0x180B03C0A, 43 bytes):
 *   B03C0A 4c 8b 05 rel32       mov r8,[rip] -> 0x3C1A1F8, Method$GlobalEventListener.DoRadio_AngelaDethFirstCall()
 *   B03C11 45 33 c9 / 48 8b d7 / 48 8b c8 / 48 8b d8
 *   B03C1D e8 rel32             new Action(this, DoRadio_AngelaDethFirstCall) (delegate ctor 0x8E5320)
 *   B03C22 45 33 c9 / 4c 8b c3 / ba e8 03 00 00 / 48 8b cf    rcx=this, edx=1000, r8=action, r9=NULL
 *   B03C30 e8 rel32             call GlobalEventListener.AddCallToList 0xB032A0 -> add_call_redirect */
static const unsigned char queue_expected[] = {
    0x4c,0x8b,0x05,0xe7,0x65,0x11,0x03,0x45,0x33,0xc9,0x48,0x8b,0xd7,0x48,0x8b,0xc8,0x48,0x8b,0xd8,0xe8,0xfe,0x16,
    0xde,0xff,0x45,0x33,0xc9,0x4c,0x8b,0xc3,0xba,0xe8,0x03,0x00,0x00,0x48,0x8b,0xcf,0xe8,0x6b,0xf6,0xff,0xff
};
static const wl3_fixup queue_fixups[] = {{3, 7, WL3_RIP32}, {20, 24, WL3_REL32}, {39, 43, WL3_REL32}};
static const wl3_patch patches[] = {
    {{"GlobalEventListener.CheckAllCalls: queue Angela's first call", 0xB03C0A, queue_expected, NULL, sizeof(queue_expected),
      queue_fixups, WL3_COUNT(queue_fixups)}, 38, 5, WL3_CALL, NULL, 0, (void *)add_call_redirect},
};
/* hookgen 'GlobalEventListener$$CheckAllCalls' --expect 32 (1 alias): B03A80 push rdi / sub rsp,20h (6 stolen) /
 * cmp byte [rip+30DD6F4h],0 / mov rdi,rcx / jne +12h / mov ecx,[..] / call / mov byte [..]. */
static const unsigned char check_all_expected[] = {
    0x40,0x57,0x48,0x83,0xec,0x20,0x80,0x3d,0xf4,0xd6,0x0d,0x03,0x00,0x48,0x8b,0xf9,0x75,0x12,0x8b,0x0d,0xf0,0x61,0x9f,0x02,
    0xe8,0x53,0xd6,0x7e,0xff,0xc6,0x05,0xdd
};
static const wl3_hook hooks[] = {
    {{"GlobalEventListener.CheckAllCalls (angela_repeat flag write)", 0xB03A80, check_all_expected, NULL, sizeof(check_all_expected),
      NULL, 0}, 6, (void *)check_all_detour, &check_all_original},
};
static const wl3_offset_check offsets[] = {
    {"", "GlobalEventListener", "QUEST_LordsOfWar", LISTENER_LORDS_OF_WAR},
};
static wl3_feature angela_repeat = {"angela_repeat", 0, patches, WL3_COUNT(patches), hooks, WL3_COUNT(hooks), offsets,
                                    WL3_COUNT(offsets), post, NULL, 0, 0, 0};
WL3_REGISTER(angela_repeat);

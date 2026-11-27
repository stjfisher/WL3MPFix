/* mob_destroy_finish: an NPC or PC whose Mob teardown throws still runs the rest of its own.
 *
 * Base game: Npc.OnDestroy (VA 0x18094E330) and Pc.OnDestroy (VA 0x1807F5A20; Car and Cnpc inherit it) each call
 * Mob.OnDestroy first (VA 0x18094E359, 0x1807F5A57), with no handler around their steps after it.
 *   - Npc.OnDestroy then runs NpcDetection.OnNpcDestroyed, Npc.UnsubscribeFromNpcEvents (its only caller; it removes the 9
 *     handlers Npc.SubscribeToNpcEvents added from OnPostSpawned), Game.UnregisterNpc and three reference clears.
 *   - Pc.OnDestroy then runs UpdateAnimalCompanionHoverCircle, two Object.Destroys, UnloadVoice, its reference clears, 18
 *     unsubscribes (ConversationStarted and ConversationEnded among them), CancelAfterGameTimeSeconds and
 *     Game.OnClientUnRegisterPc.
 * Mob.OnDestroy throws out of Mob.CleanUpAI when an AI action's Shutdown does at teardown (Npc.HatesParty,
 * AIAction_Attack.Shutdown, Mob.<MoveToGrid_Server>b__396_0 and others), and then none of those steps run: the
 * destroyed character stays subscribed (Npc.ConversationStarted and ConversationEnded call get_gameObject on it at every
 * later conversation event, and each call raises; NpcDetection.OnMobAddedToExistingCombat does the same) and stays in
 * Game's lists (a PC unless Pc.OnNetworkDestroy, which also runs Game.OnClientUnRegisterPc, came first).
 *
 * Fix: each entry hook runs its OnDestroy in a frame, and the call to Mob.OnDestroy goes through il2cpp_runtime_invoke,
 * which returns a managed exception instead of unwinding. The steps after the call run as in the base game, then the
 * hook raises the exception again. A raise keeps the trace of an exception that already has one
 * (Exception::PrepareExceptionForThrow, VA 0x1802BFC40, skips the capture when _stackTrace, +0x38, is set), so Unity logs
 * the first throw's trace, as before. A later step's own throw replaces the caught exception, as it would have without
 * the first. With nothing thrown, the order and effects are the base game's. */
#include "../core/framework.h"
#include "../core/il2cpp.h"
#include "log_cap.h"
#include "mob_destroy_finish_logic.h"
#include "ui_api.h"
#include <stdbool.h>
#include <stdint.h>
#include <string.h>

#define F(t, p, o) (*(t *)((unsigned char *)(p) + (o)))
#define TARGETABLE_UID 0x58u
#define BEHAVIOUR_VIEW 0x28u
#define IDENTITY_NET_ID 0x34u
#define MOB_DESTROY_RVA 0x82A460u
#define EXCEPTION_RAISE_RVA 0x2C04E0u
#define PREPARE_FOR_THROW_RVA 0x2BFC40u
#define NAME_BYTES 96u

typedef void (*destroy_fn)(void *, const MethodInfo *);
typedef Il2CppObject *(*invoke_fn)(const MethodInfo *, void *, void **, Il2CppObject **);
typedef void (*raise_fn)(Il2CppObject *);
typedef Il2CppClass *(*object_class_fn)(Il2CppObject *);
typedef const char *(*class_name_fn)(Il2CppClass *);

typedef struct teardown {
    struct teardown *outer;
    void *mob;
    Il2CppObject *thrown;
    uint32_t handle;
    bool reported;
    wl3_mdf_line line;
    char name[NAME_BYTES], uid[NAME_BYTES];
} teardown;

static wl3_feature mob_destroy_finish;
static destroy_fn npc_destroy_original, pc_destroy_original, mob_destroy_original;
static const MethodInfo *mob_destroy_m, *name_m;
static invoke_fn invoke;
static raise_fn raise_exception;
static object_class_fn object_class;
static class_name_fn class_name;
static __declspec(thread) teardown *current;
static unsigned lines_written;

static bool admit_line(bool *last) {
    wl3_log_cap_verdict verdict = wl3_log_cap_admit(lines_written, WL3_MDF_LOG_LIMIT);
    if (verdict == WL3_LOG_CAP_DROP) return false;
    ++lines_written;
    *last = verdict == WL3_LOG_CAP_WRITE_LAST;
    return true;
}
static void report_caught(teardown *t) {
    char text[512];
    void *boxed = NULL, *view;
    Il2CppClass *klass;
    if (!admit_line(&t->line.last)) return;
    (void)wl3_ui_invoke_quiet(name_m, t->mob, NULL, &boxed);
    wl3_ui_utf8(boxed, t->name, sizeof(t->name));
    wl3_ui_utf8(F(void *, t->mob, TARGETABLE_UID), t->uid, sizeof(t->uid));
    view = F(void *, t->mob, BEHAVIOUR_VIEW);
    klass = object_class(t->thrown);
    t->line.exception = klass ? class_name(klass) : NULL;
    t->line.name = t->name;
    t->line.uid = t->uid;
    t->line.net = view ? F(uint32_t, view, IDENTITY_NET_ID) : 0u;
    t->reported = true;
    (void)wl3_mdf_format_caught(text, sizeof(text), &t->line);
    wl3_log("mob_destroy_finish: %s", text);
}
/* Runs in the __finally while a later step's exception unwinds, so it makes no managed call. */
static void report_replaced(teardown *t) {
    char text[512];
    if (!admit_line(&t->line.last)) return;
    (void)wl3_mdf_format_replaced(text, sizeof(text), &t->line);
    wl3_log("mob_destroy_finish: %s", text);
}

static void mob_destroy_call(void *mob, const MethodInfo *m) {
    teardown *t = current;
    Il2CppObject *thrown = NULL;
    if (wl3_mdf_route_for(wl3_feature_active(&mob_destroy_finish) != 0, t ? t->mob : NULL, mob) == WL3_MDF_DIRECT) {
        mob_destroy_original(mob, m);
        return;
    }
    (void)invoke(mob_destroy_m, mob, NULL, &thrown);
    if (!thrown) return;
    t->thrown = thrown;
    t->handle = wl3_gc_handle(thrown, 0);
    report_caught(t);
}

static void destroy_in_frame(void *mob, const MethodInfo *m, destroy_fn original, wl3_mdf_kind kind) {
    teardown t = {NULL};
    if (!wl3_feature_active(&mob_destroy_finish)) {
        original(mob, m);
        return;
    }
    t.mob = mob;
    t.line.kind = kind;
    t.outer = current;
    current = &t;
    __try {
        original(mob, m);
    } __finally {
        current = t.outer;
        if (AbnormalTermination() && t.reported) report_replaced(&t);
        if (t.handle) wl3_gc_free(t.handle);
    }
    if (t.thrown) raise_exception(t.thrown);
}
static void npc_destroy_detour(void *npc, const MethodInfo *m) { destroy_in_frame(npc, m, npc_destroy_original, WL3_MDF_NPC); }
static void pc_destroy_detour(void *pc, const MethodInfo *m) { destroy_in_frame(pc, m, pc_destroy_original, WL3_MDF_PC); }

/* hookgen.py 0x94E330 --min 5 --expect 24: push rbx; sub rsp,20h; cmp byte [rip+...],0; mov rbx,rcx; jne; mov ecx,[rip+...] */
static const unsigned char npc_destroy_expected[] = {0x40, 0x53, 0x48, 0x83, 0xec, 0x20, 0x80, 0x3d, 0x2f, 0x98, 0x23, 0x03,
                                                     0x00, 0x48, 0x8b, 0xd9, 0x75, 0x12, 0x8b, 0x0d, 0xa4, 0x4e, 0xba, 0x02};
/* hookgen.py 0x7F5A20 --min 5 --expect 27: mov [rsp+8],rbx; mov [rsp+10h],rbp; mov [rsp+18h],rsi; push rdi; sub rsp,30h;
 * cmp byte [rip+...],0 */
static const unsigned char pc_destroy_expected[] = {0x48, 0x89, 0x5c, 0x24, 0x08, 0x48, 0x89, 0x6c, 0x24, 0x10, 0x48, 0x89, 0x74, 0x24,
                                                    0x18, 0x57, 0x48, 0x83, 0xec, 0x30, 0x80, 0x3d, 0x59, 0x12, 0x39, 0x03, 0x00};
static const wl3_hook hooks[] = {
    {{"mob_destroy_finish.npc_destroy", 0x94E330, npc_destroy_expected, NULL, sizeof(npc_destroy_expected), NULL, 0}, 6, (void *)npc_destroy_detour,
     &npc_destroy_original},
    {{"mob_destroy_finish.pc_destroy", 0x7F5A20, pc_destroy_expected, NULL, sizeof(pc_destroy_expected), NULL, 0}, 5, (void *)pc_destroy_detour,
     &pc_destroy_original},
};
/* Npc.OnDestroy: xor edx,edx; mov rcx,rbx; call Mob.OnDestroy; mov rcx,[rbx+548h] (npcDetection); test rcx,rcx; je;
 * xor edx,edx; call NpcDetection.OnNpcDestroyed; xor edx,edx; mov rcx,rbx; call Npc.UnsubscribeFromNpcEvents */
static const unsigned char npc_teardown_bytes[] = {0x33, 0xd2, 0x48, 0x8b, 0xcb, 0xe8, 0x02, 0xc1, 0xed, 0xff, 0x48, 0x8b, 0x8b,
                                                   0x48, 0x05, 0x00, 0x00, 0x48, 0x85, 0xc9, 0x74, 0x07, 0x33, 0xd2, 0xe8, 0x1f,
                                                   0x93, 0x21, 0x00, 0x33, 0xd2, 0x48, 0x8b, 0xcb, 0xe8, 0xe5, 0x46, 0x00, 0x00};
static const wl3_fixup npc_teardown_fixups[] = {{6, 10, WL3_REL32}, {21, 22, WL3_REL8}, {25, 29, WL3_REL32}, {35, 39, WL3_REL32}};
/* Pc.OnDestroy: xor edx,edx; mov rcx,rdi; call Mob.OnDestroy; mov r9b,1; xor ebp,ebp; movzx edx,r9b; mov [rsp+28h],rbp;
 * xor r8d,r8d; mov [rsp+20h],bpl; mov rcx,rdi; call Pc.UpdateAnimalCompanionHoverCircle */
static const unsigned char pc_teardown_bytes[] = {0x33, 0xd2, 0x48, 0x8b, 0xcf, 0xe8, 0x04, 0x4a, 0x03, 0x00, 0x41, 0xb1, 0x01, 0x33,
                                                  0xed, 0x41, 0x0f, 0xb6, 0xd1, 0x48, 0x89, 0x6c, 0x24, 0x28, 0x45, 0x33, 0xc0, 0x40,
                                                  0x88, 0x6c, 0x24, 0x20, 0x48, 0x8b, 0xcf, 0xe8, 0x66, 0x9e, 0x00, 0x00};
static const wl3_fixup pc_teardown_fixups[] = {{6, 10, WL3_REL32}, {36, 40, WL3_REL32}};
static const wl3_patch patches[] = {
    {{"mob_destroy_finish.npc_mob_destroy_call", 0x94E354, npc_teardown_bytes, NULL, sizeof(npc_teardown_bytes), npc_teardown_fixups,
      WL3_COUNT(npc_teardown_fixups)},
     5, 5, WL3_CALL, NULL, 0, (void *)mob_destroy_call},
    {{"mob_destroy_finish.pc_mob_destroy_call", 0x7F5A52, pc_teardown_bytes, NULL, sizeof(pc_teardown_bytes), pc_teardown_fixups,
      WL3_COUNT(pc_teardown_fixups)},
     5, 5, WL3_CALL, NULL, 0, (void *)mob_destroy_call},
};
static const wl3_offset_check offsets[] = {
    {"", "Targetable", "uniqueId", TARGETABLE_UID},
    {"UnityEngine.Networking", "NetworkBehaviour", "m_MyView", BEHAVIOUR_VIEW},
    {"UnityEngine.Networking", "NetworkIdentity", "m_NetId", IDENTITY_NET_ID},
};

/* il2cpp_raise_exception: xor edx,edx; jmp Exception::Raise. Raise: push rbx; sub rsp,20h; mov rbx,rcx; call
 * PrepareExceptionForThrow. PrepareExceptionForThrow: three saves and the frame; cmp qword [rcx+38h],0 (_stackTrace);
 * mov rsi,rdx; mov rbp,rcx; jne past the capture. */
static const unsigned char raise_export[] = {0x33, 0xd2, 0xe9};
static const unsigned char raise_body[] = {0x40, 0x53, 0x48, 0x83, 0xec, 0x20, 0x48, 0x8b, 0xd9, 0xe8};
static const unsigned char prepare_head[] = {0x48, 0x89, 0x6c, 0x24, 0x18, 0x48, 0x89, 0x74, 0x24, 0x20, 0x41, 0x56, 0x48, 0x83, 0xec, 0x20, 0x48,
                                             0x83, 0x79, 0x38, 0x00, 0x48, 0x8b, 0xf2, 0x48, 0x8b, 0xe9, 0x0f, 0x85, 0xdc, 0x00, 0x00, 0x00};
static const unsigned char *rel32_target(const unsigned char *operand) {
    int32_t rel;
    memcpy(&rel, operand, sizeof(rel));
    return operand + sizeof(rel) + rel;
}
static bool raise_keeps_trace(const unsigned char *export, const unsigned char *raise, const unsigned char *prepare) {
    return export && !memcmp(export, raise_export, sizeof(raise_export)) && rel32_target(export + sizeof(raise_export)) == raise &&
           !memcmp(raise, raise_body, sizeof(raise_body)) && rel32_target(raise + sizeof(raise_body)) == prepare &&
           !memcmp(prepare, prepare_head, sizeof(prepare_head));
}

static int post(void) {
    const unsigned char *raise_code = (const unsigned char *)wl3_il2cpp_export("il2cpp_raise_exception");
    mob_destroy_m = wl3_ui_method_rva(wl3_class("", "Mob"), "OnDestroy", MOB_DESTROY_RVA);
    name_m = wl3_method(wl3_class("UnityEngine", "Object"), "get_name", 0);
    invoke = (invoke_fn)wl3_il2cpp_export("il2cpp_runtime_invoke");
    object_class = (object_class_fn)wl3_il2cpp_export("il2cpp_object_get_class");
    class_name = (class_name_fn)wl3_il2cpp_export("il2cpp_class_get_name");
    if (!mob_destroy_m || !name_m || !invoke || !raise_code || !object_class || !class_name) {
        wl3_log("mob_destroy_finish post_init FAIL: Mob.OnDestroy at RVA 0x%X, UnityEngine.Object.get_name or an il2cpp export not resolved",
                MOB_DESTROY_RVA);
        return 0;
    }
    if (!raise_keeps_trace(raise_code, (const unsigned char *)wl3_rva(EXCEPTION_RAISE_RVA), (const unsigned char *)wl3_rva(PREPARE_FOR_THROW_RVA))) {
        wl3_log("mob_destroy_finish post_init FAIL: il2cpp_raise_exception isn't the raise that keeps an exception's trace "
                "(xor edx,edx; jmp to Exception::Raise; its PrepareExceptionForThrow tests _stackTrace first)");
        return 0;
    }
    raise_exception = (raise_fn)(uintptr_t)raise_code;
    mob_destroy_original = (destroy_fn)wl3_method_pointer(mob_destroy_m);
    wl3_log("mob_destroy_finish ready: when an NPC's or a PC's Mob.OnDestroy throws, the rest of its Npc.OnDestroy or Pc.OnDestroy still runs "
            "(its event handlers come off, Game unregisters it), then the exception is raised again");
    return 1;
}
static const char *const deps[] = {"ui_api"};
static wl3_feature mob_destroy_finish = {"mob_destroy_finish", 0, patches, WL3_COUNT(patches), hooks, WL3_COUNT(hooks), offsets, WL3_COUNT(offsets),
                                         post, deps, WL3_COUNT(deps), 0, 0};
WL3_REGISTER(mob_destroy_finish);

/* combat_end_pc_guard: five base-game combat-end handlers no longer throw for a fight with no PC in its list (flags 0, on
 * every peer, as the handlers run wherever the fight's end is published: RpcEndCombat, ForceCombatShutDown).
 *
 * Each reads the ended fight's first PC (EventInfo_CombatEnded.zone.<pcs>k__BackingField[0]) as a conversation or bark
 * target after checking only its own conditions (re/out/t78c3_aoe.c, re/out/t78c4_ends.c). The list is empty for a fight
 * that ended by merging (CombatManager.MergeCombats moves every character of the absorbed fight into the other one before
 * the absorbed fight ends) and for one whose PCs are all down (a downed PC leaves the list), and List.get_Item then throws
 * ArgumentOutOfRangeException. EventManager's handler loop (CustomDelegate.InvokeHandlers<object>, VA 0x1813C70C0)
 * catches it for each handler, logs it (CleanLogger.LogException) and goes on to the next handler, so the throw skipped
 * the rest of its own handler and wrote an exception to the log. At each read, an empty list now jumps to the
 * handler's own return path instead of the throw: what the handler did before the read stands, and what comes after it
 * is skipped, which the throw skipped too. After a merge, the fight it merged into has those combat groups from then on
 * (AddMobToExistingCombat_Server adds a joining NPC's group), so its own end runs the handler with a PC.
 *   - Drama_a5201_OnLoad.Handle_CombatEnded (0x1593250): one read, before Cordite's after-fight bark, the handler's only
 *     effect.
 *   - DramaSSH_b4001_Vici.HandleCombatEnded (0x10D8F30): one read after StopCustomIdle and the proximity bark trigger,
 *     which stand; the conversation after it is skipped.
 *   - Drama_q1001_OnLoad.Handle_CombatEnded (0x1545E90): five reads, each the target of a bark or conversation (the Payaso
 *     slaver's two, the Godfisher slave's after the bisonDead global, Liberty's surrender after SetNpcSurrender, Cordite
 *     leaving the party); the effects before each read stand.
 *   - Drama_q2001_OnLoad.HandleCombatEnded (0x154A000): one read; the radio call and the trigger after it are skipped.
 *   - Drama_q3001_OnLoad.Handle_CombatEnded (0x154B730): five reads, each for a companion bark, after checks only.
 * Each patch replaces `xor ecx,ecx; call ThrowArgumentOutOfRangeException` after the read's `cmp [list+18h],0; ja` with a
 * jmp to the epilogue every return of that handler runs (its callee-saved registers are all saved before the first
 * read), and two nops. EventInfo_CombatEnded.Create's entry logs a fight that ends with no PC in its list. No wire change,
 * not in the protocol fingerprint. A byte mismatch leaves the base game and logs. */
#include "../core/framework.h"
#include "../core/il2cpp.h"
#include <stdbool.h>

#define F(t,p,o) (*(t *)((unsigned char *)(p)+(o)))
#define ZONE_PCS 0x60u     /* CombatZone.<pcs>k__BackingField */
#define LIST_SIZE 0x18u
#define MAX_LINES 50u

static wl3_feature combat_end_pc_guard;
static void *(*create_original)(void *, bool, const MethodInfo *);
static unsigned lines;

static void *create_detour(void *zone, bool won, const MethodInfo *m) {
    void *pcs = zone ? F(void *, zone, ZONE_PCS) : NULL;
    if (zone && (!pcs || F(int, pcs, LIST_SIZE) <= 0) && lines < MAX_LINES && wl3_feature_active(&combat_end_pc_guard)) {
        ++lines;
        wl3_log("combat_end_pc_guard: the fight %p ended with no PC in its list; the combat-end scripts that read its first PC stop "
                "there instead of throwing", zone);
    }
    return create_original(zone, won, m);
}

/* Drama_a5201_OnLoad.Handle_CombatEnded: VA 0x18159334E */
static const unsigned char read0[] = {0x83,0x7f,0x18,0x00,0x77,0x07,0x33,0xc9,0xe8,0x85,0x9e,0xe9,0x00};
static const unsigned char exit0[] = {0xe9,0x84,0x01,0x00,0x00,0x90,0x90};
/* DramaSSH_b4001_Vici.HandleCombatEnded: VA 0x1810D909F */
static const unsigned char read1[] = {0x83,0x7b,0x18,0x00,0x77,0x07,0x33,0xc9,0xe8,0x34,0x41,0x35,0x01};
static const unsigned char exit1[] = {0xe9,0x43,0x00,0x00,0x00,0x90,0x90};
/* Drama_q1001_OnLoad.Handle_CombatEnded: VA 0x181546006 */
static const unsigned char read2[] = {0x44,0x39,0x67,0x18,0x77,0x07,0x33,0xc9,0xe8,0xcd,0x71,0xee,0x00};
static const unsigned char exit2[] = {0xe9,0x7a,0x0a,0x00,0x00,0x90,0x90};
/* Drama_q1001_OnLoad.Handle_CombatEnded: VA 0x181546062 */
static const unsigned char read3[] = {0x44,0x39,0x67,0x18,0x77,0x07,0x33,0xc9,0xe8,0x71,0x71,0xee,0x00};
static const unsigned char exit3[] = {0xe9,0x1e,0x0a,0x00,0x00,0x90,0x90};
/* Drama_q1001_OnLoad.Handle_CombatEnded: VA 0x1815461BB */
static const unsigned char read4[] = {0x44,0x39,0x67,0x18,0x77,0x07,0x33,0xc9,0xe8,0x18,0x70,0xee,0x00};
static const unsigned char exit4[] = {0xe9,0xc5,0x08,0x00,0x00,0x90,0x90};
/* Drama_q1001_OnLoad.Handle_CombatEnded: VA 0x1815467BC */
static const unsigned char read5[] = {0x44,0x39,0x66,0x18,0x77,0x07,0x33,0xc9,0xe8,0x17,0x6a,0xee,0x00};
static const unsigned char exit5[] = {0xe9,0xc4,0x02,0x00,0x00,0x90,0x90};
/* Drama_q1001_OnLoad.Handle_CombatEnded: VA 0x181546A19 */
static const unsigned char read6[] = {0x44,0x39,0x63,0x18,0x77,0x07,0x33,0xc9,0xe8,0xba,0x67,0xee,0x00};
static const unsigned char exit6[] = {0xe9,0x67,0x00,0x00,0x00,0x90,0x90};
/* Drama_q2001_OnLoad.HandleCombatEnded: VA 0x18154A136 */
static const unsigned char read7[] = {0x83,0x7f,0x18,0x00,0x77,0x07,0x33,0xc9,0xe8,0x9d,0x30,0xee,0x00};
static const unsigned char exit7[] = {0xe9,0xa5,0x00,0x00,0x00,0x90,0x90};
/* Drama_q3001_OnLoad.Handle_CombatEnded: VA 0x18154B8D6 */
static const unsigned char read8[] = {0x83,0x7e,0x18,0x00,0x77,0x07,0x33,0xc9,0xe8,0xfd,0x18,0xee,0x00};
static const unsigned char exit8[] = {0xe9,0xbc,0x00,0x00,0x00,0x90,0x90};
/* Drama_q3001_OnLoad.Handle_CombatEnded: VA 0x18154B931 */
static const unsigned char read9[] = {0x83,0x7b,0x18,0x00,0x77,0x07,0x33,0xc9,0xe8,0xa2,0x18,0xee,0x00};
static const unsigned char exit9[] = {0xe9,0x61,0x00,0x00,0x00,0x90,0x90};
/* Drama_q3001_OnLoad.Handle_CombatEnded: VA 0x18154B9CC */
static const unsigned char read10[] = {0x83,0x7e,0x18,0x00,0x77,0x07,0x33,0xc9,0xe8,0x07,0x18,0xee,0x00};
static const unsigned char exit10[] = {0xe9,0xc6,0xff,0xff,0xff,0x90,0x90};
/* Drama_q3001_OnLoad.Handle_CombatEnded: VA 0x18154BA2A */
static const unsigned char read11[] = {0x83,0x7e,0x18,0x00,0x77,0x07,0x33,0xc9,0xe8,0xa9,0x17,0xee,0x00};
static const unsigned char exit11[] = {0xe9,0x68,0xff,0xff,0xff,0x90,0x90};
/* Drama_q3001_OnLoad.Handle_CombatEnded: VA 0x18154BABA */
static const unsigned char read12[] = {0x83,0x7e,0x18,0x00,0x77,0x07,0x33,0xc9,0xe8,0x19,0x17,0xee,0x00};
static const unsigned char exit12[] = {0xe9,0xd8,0xfe,0xff,0xff,0x90,0x90};
static const wl3_fixup fixups[] = {{5, 6, WL3_REL8}, {9, 13, WL3_REL32}};
static const wl3_patch patches[] = {
    {{"combat_end_pc_guard.a5201", 0x159334E, read0, NULL, sizeof(read0), fixups, WL3_COUNT(fixups)}, 6, sizeof(exit0), WL3_BYTES, exit0, 0, NULL},
    {{"combat_end_pc_guard.b4001", 0x10D909F, read1, NULL, sizeof(read1), fixups, WL3_COUNT(fixups)}, 6, sizeof(exit1), WL3_BYTES, exit1, 0, NULL},
    {{"combat_end_pc_guard.q1001.payaso", 0x1546006, read2, NULL, sizeof(read2), fixups, WL3_COUNT(fixups)}, 6, sizeof(exit2), WL3_BYTES, exit2, 0, NULL},
    {{"combat_end_pc_guard.q1001.payaso_bark", 0x1546062, read3, NULL, sizeof(read3), fixups, WL3_COUNT(fixups)}, 6, sizeof(exit3), WL3_BYTES, exit3, 0, NULL},
    {{"combat_end_pc_guard.q1001.godfisher", 0x15461BB, read4, NULL, sizeof(read4), fixups, WL3_COUNT(fixups)}, 6, sizeof(exit4), WL3_BYTES, exit4, 0, NULL},
    {{"combat_end_pc_guard.q1001.liberty", 0x15467BC, read5, NULL, sizeof(read5), fixups, WL3_COUNT(fixups)}, 6, sizeof(exit5), WL3_BYTES, exit5, 0, NULL},
    {{"combat_end_pc_guard.q1001.cordite_leaves", 0x1546A19, read6, NULL, sizeof(read6), fixups, WL3_COUNT(fixups)}, 6, sizeof(exit6), WL3_BYTES, exit6, 0, NULL},
    {{"combat_end_pc_guard.q2001", 0x154A136, read7, NULL, sizeof(read7), fixups, WL3_COUNT(fixups)}, 6, sizeof(exit7), WL3_BYTES, exit7, 0, NULL},
    {{"combat_end_pc_guard.q3001.a", 0x154B8D6, read8, NULL, sizeof(read8), fixups, WL3_COUNT(fixups)}, 6, sizeof(exit8), WL3_BYTES, exit8, 0, NULL},
    {{"combat_end_pc_guard.q3001.b", 0x154B931, read9, NULL, sizeof(read9), fixups, WL3_COUNT(fixups)}, 6, sizeof(exit9), WL3_BYTES, exit9, 0, NULL},
    {{"combat_end_pc_guard.q3001.c", 0x154B9CC, read10, NULL, sizeof(read10), fixups, WL3_COUNT(fixups)}, 6, sizeof(exit10), WL3_BYTES, exit10, 0, NULL},
    {{"combat_end_pc_guard.q3001.d", 0x154BA2A, read11, NULL, sizeof(read11), fixups, WL3_COUNT(fixups)}, 6, sizeof(exit11), WL3_BYTES, exit11, 0, NULL},
    {{"combat_end_pc_guard.q3001.e", 0x154BABA, read12, NULL, sizeof(read12), fixups, WL3_COUNT(fixups)}, 6, sizeof(exit12), WL3_BYTES, exit12, 0, NULL},
};
/* hookgen.py 0xD59480 --min 5 --expect 24 (EventInfo_CombatEnded.Create): mov [rsp+8],rbx; mov [rsp+10h],rsi; push rdi */
static const unsigned char create_expected[] = {0x48, 0x89, 0x5c, 0x24, 0x08, 0x48, 0x89, 0x74, 0x24, 0x10, 0x57, 0x48,
                                                0x83, 0xec, 0x20, 0x80, 0x3d, 0x5f, 0x95, 0xe8, 0x02, 0x00, 0x0f, 0xb6};
static const wl3_hook hooks[] = {
    {{"combat_end_pc_guard.create", 0xD59480, create_expected, NULL, sizeof(create_expected), NULL, 0}, 5, (void *)create_detour, &create_original},
};
static const wl3_offset_check offsets[] = {{"", "CombatZone", "<pcs>k__BackingField", ZONE_PCS}};
static wl3_feature combat_end_pc_guard = {"combat_end_pc_guard", 0, patches, WL3_COUNT(patches), hooks, WL3_COUNT(hooks), offsets,
                                          WL3_COUNT(offsets), NULL, NULL, 0, 0, 0};
WL3_REGISTER(combat_end_pc_guard);

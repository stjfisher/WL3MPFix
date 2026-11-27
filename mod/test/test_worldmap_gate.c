/* t62-worldmap-save: exercise the real worldmap_gate detours against controlled fake managed objects.
 * Covers: original-first, host-alive passthrough, host-dead/guest-alive widening, total wipe, MaxPlayers=2 (232 is not a
 * player), inactive feature, unverifiable list layout, null party list, bounded logging and the multiplayer-only
 * RpcHandleCanMove observer. No native game code is executed. */
#include "../src/features/worldmap_gate.c"
#include <stdio.h>
#include <string.h>

static int errors, logs, active = 1, max_players = 3, vanilla_answer, original_calls, canmove_calls, multiplayer = 1;
static int last_can_move_seen = -1;
#define CHECK(x) do { if (!(x)) { printf("FAIL worldmap_gate line %d: %s\n", __LINE__, #x); ++errors; } } while (0)

int wl3_feature_active(const wl3_feature *f) { CHECK(f == &worldmap_gate); return active; }
void wl3_log(const char *fmt, ...) { (void)fmt; ++logs; }
FARPROC wl3_il2cpp_export(const char *name) { (void)name; return NULL; }
Il2CppClass *wl3_class(const char *ns, const char *name) { (void)ns; (void)name; return NULL; }
const MethodInfo *wl3_method(Il2CppClass *klass, const char *name, int argc) { (void)klass; (void)name; (void)argc; return NULL; }
void *wl3_method_pointer(const MethodInfo *method) { (void)method; return NULL; }
void *wl3_rva(DWORD rva) { (void)rva; return NULL; }
int wl3_max_players(void) { return max_players; }
bool wl3_is_player_faction(int f) { return f == 0 || f == 1 || (f == 232 && max_players >= 3); }
static int local_faction;
int wl3_local_faction(void) { return local_faction; }

static int fake_class_token, bad_layout;
static Il2CppClass *fake_class(void *object) { (void)object; return (Il2CppClass *)&fake_class_token; }
ptrdiff_t wl3_field_offset(Il2CppClass *klass, const char *name) {
    CHECK(klass == (Il2CppClass *)&fake_class_token);
    if (bad_layout) return 0x28;
    return !strcmp(name, "_items") ? 0x10 : !strcmp(name, "_size") ? 0x18 : -1;
}
static bool fake_original(void *game, const MethodInfo *m) { (void)game; (void)m; ++original_calls; return vanilla_answer != 0; }
static void fake_canmove(void *manager, bool can_move, const MethodInfo *m) { (void)manager; (void)m; ++canmove_calls; last_can_move_seen = can_move; }
static bool fake_multiplayer(const MethodInfo *m) { (void)m; return multiplayer != 0; }

static _Alignas(16) unsigned char game[0x100], list[0x40], items[0x20 + 8 * 4], pcs[4][0x200];
static void set_pc(int i, int faction, int state) {
    memset(pcs[i], 0, sizeof(pcs[i]));
    *(int *)(pcs[i] + 0x164) = faction;
    pcs[i][0x10C] = (unsigned char)state;
    *(void **)(items + 0x20 + 8 * i) = pcs[i];
}
static void party(int count) {
    *(void **)(game + 0x78) = list;
    *(void **)(list + 0x10) = items;
    *(int *)(list + 0x18) = count;
    *(size_t *)(items + 0x18) = 4;
}

int main(void) {
    int before;
    alive_original = fake_original; canmove_original = fake_canmove; is_multiplayer = fake_multiplayer; object_class = fake_class;
    /* Campaign at the session-8 stall: Alexandra(1) and Ajax(0) at 0 HP, Nova(232) alive. */
    set_pc(0, 1, 1); set_pc(1, 232, 0); set_pc(2, 0, 1); party(3);

    vanilla_answer = 1; logs = 0;
    CHECK(party_alive(game, NULL) == true); CHECK(original_calls == 1); CHECK(logs == 0);

    vanilla_answer = 0;
    CHECK(party_alive(game, NULL) == true); CHECK(original_calls == 2); CHECK(logs == 1);
    CHECK(party_alive(game, NULL) == true); CHECK(logs == 1); /* same situation: no repeat */

    set_pc(1, 232, 2); /* Nova dies too: total wipe keeps vanilla's block */
    CHECK(party_alive(game, NULL) == false); CHECK(logs == 2);
    CHECK(party_alive(game, NULL) == false); CHECK(logs == 2);

    set_pc(1, 232, 0); max_players = 2; /* two-player session: 232 is not a player faction */
    CHECK(party_alive(game, NULL) == false); CHECK(logs == 2);
    max_players = 3;
    CHECK(party_alive(game, NULL) == true); CHECK(logs == 3);

    set_pc(2, 0, 0); vanilla_answer = 1; /* host revived: vanilla agrees again, logged once */
    CHECK(party_alive(game, NULL) == true); CHECK(logs == 4);
    CHECK(party_alive(game, NULL) == true); CHECK(logs == 4);
    set_pc(2, 0, 1); vanilla_answer = 0;

    active = 0; before = logs;
    CHECK(party_alive(game, NULL) == false); CHECK(logs == before); active = 1;
    local_faction = 232; set_pc(1, 232, 2); before = logs; /* a guest computes the same answer but never logs */
    CHECK(party_alive(game, NULL) == false); CHECK(logs == before);
    set_pc(1, 232, 0); CHECK(party_alive(game, NULL) == true); CHECK(logs == before); local_faction = 0;

    bad_layout = 1; checked_list_class = NULL; before = logs;
    CHECK(party_alive(game, NULL) == false); CHECK(logs == before + 1);
    CHECK(party_alive(game, NULL) == false); CHECK(logs == before + 1); /* scan failure logged once */
    bad_layout = 0;

    *(void **)(game + 0x78) = NULL;
    CHECK(party_alive(game, NULL) == false);
    party(3); *(int *)(list + 0x18) = 5; /* size beyond the array: refuse, keep vanilla */
    CHECK(party_alive(game, NULL) == false);
    party(3);
    *(void **)(items + 0x20 + 8 * 2) = NULL; /* null entry skipped */
    CHECK(party_alive(game, NULL) == true);
    set_pc(2, 0, 1);

    /* Observer: first broadcast true after a scene is silent; multiplayer changes are logged once each. */
    before = logs;
    canmove_detour((void *)1, true, NULL); CHECK(canmove_calls == 1 && last_can_move_seen == 1 && logs == before);
    canmove_detour((void *)1, true, NULL); CHECK(logs == before);
    canmove_detour((void *)1, false, NULL); CHECK(last_can_move_seen == 0 && logs == before + 1);
    canmove_detour((void *)1, false, NULL); CHECK(logs == before + 1);
    canmove_detour((void *)1, true, NULL); CHECK(logs == before + 2);
    multiplayer = 0; /* single player blocks movement for every window shown, by design: silent */
    canmove_detour((void *)2, false, NULL); canmove_detour((void *)2, true, NULL); canmove_detour((void *)2, false, NULL);
    CHECK(logs == before + 2 && canmove_calls == 8);
    active = 0; canmove_detour((void *)2, true, NULL); CHECK(canmove_calls == 9 && logs == before + 2); active = 1;

    CHECK(worldmap_gate.flags == 0);
    _Static_assert(WL3_COUNT(patches) == 3 && WL3_COUNT(hooks) == 1, "worldmap_gate sites");
    CHECK(patches[0].site.rva == 0xD46F00 && patches[1].site.rva == 0xD47040 && patches[2].site.rva == 0xD47705);
    for (before = 0; before < 3; ++before) {
        const wl3_patch *q = &patches[before];
        int32_t rel; memcpy(&rel, q->site.expected + 3, 4);
        CHECK(q->kind == WL3_CALL && q->offset == 2 && q->length == 5 && q->callee == (void *)party_alive);
        CHECK(q->site.expected[2] == 0xe8 && q->site.fixup_count == 1 && q->site.fixups[0].offset == 3);
        CHECK((int64_t)q->site.rva + 7 + rel == 0x9EDBB0); /* every patched call targets Game.IsAnyHostPcAlive */
    }
    CHECK(hooks[0].site.rva == 0xD46470 && hooks[0].stolen == 5 && hooks[0].site.length == 32);
    printf("worldmap_gate: %s (original-first, host-dead widening, wipe/2P/inactive/layout/null cases, bounded logs, MP-only observer)\n", errors ? "FAIL" : "PASS");
    return errors ? 1 : 0;
}

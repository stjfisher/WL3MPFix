/* combat_queue's real hooks, patched calls, tick and verdict handler on fake Unity objects: three players' characters, a
 * guest's car (a Car, which is a Pc) and a character that isn't a Pc, an enemy and an NPC in one fight (and a second
 * fight for merges), a barrel that is a Targetable but not a Mob, their AIBehaviours and action lists, their Equipment
 * and a mod window, the players' input objects and connections, the game's predicates and gates as configurable
 * answers, a fake network, a fake game timer and frame counter. Never runs game code. The phase is a stand-in for
 * combat_phase's view, and combat_phase's deferred End Turn and combat_waiting_label's text are recorded. The first
 * argument is GameAssembly.dll, for the hooks' and patches' bytes. */
#include <windows.h>
static ULONGLONG fake_now = 100000;
#define GetTickCount64() (fake_now)
#include "../src/features/combat_queue.c"
#include <stdio.h>
#include <stdlib.h>

static const char *scenario;
static int checks, failures;
#define CHECK(expr) do { ++checks; if (!(expr)) { printf("FAIL combat_queue_runtime %s: %s (line %d)\n", scenario, #expr, __LINE__); ++failures; } } while (0)

enum { HOST = 0, GUEST_A = 1, GUEST_B = 232, ENEMY = 4, NPC = 6 };

/* ---- fake objects ---- */
typedef enum { K_NONE, K_GO, K_MOB, K_TARGETABLE, K_AIB, K_LIST, K_ITEMS, K_ACTION, K_INPUT, K_CONN, K_GOS, K_READER, K_NETBUF, K_STRING,
               K_BOX, K_TRANSFORM, K_SINGLETON, K_ZONE, K_LIFECYCLE, K_EQUIPMENT, K_WINDOW, K_DELEGATE, K_ABILITY, K_INTERACTABLE } kind;
enum { A_OTHER, A_ATTACK, A_TALK };
typedef struct fobj {
    unsigned char raw[0x400]; /* fields at their offsets */
    kind kind;
    bool alive, pc, car;
    uint32_t net;
    int faction, action_class, attack_reason, reload_ap, attack_ap, ambush_ap, use_reason;
    bool free_to_act, can_move_attack, can_activate, can_interact, out_of_range, npc, free_attack;
    struct fobj *go, *mob, *targetable, *aib, *conn, *transform, *interactable;
    char text[256];
} fobj;
static fobj pool[256];
static int used;
static fobj *obj(kind k) {
    fobj *o;
    if (used >= (int)(sizeof(pool) / sizeof(pool[0]))) {
        puts("FAIL combat_queue_runtime: fake object pool exhausted");
        exit(1);
    }
    o = &pool[used++];
    memset(o, 0, sizeof(*o));
    o->kind = k;
    o->alive = true;
    return o;
}
static bool is_pool(const void *p) { return (const fobj *)p >= pool && (const fobj *)p < pool + sizeof(pool) / sizeof(pool[0]); }
/* Boxed values and strings, read right after they're made. */
static fobj ring[32];
static int ring_next;
static fobj *temp(kind k) {
    fobj *o = &ring[ring_next++ % 32];
    memset(o, 0, sizeof(*o));
    o->kind = k;
    o->alive = true;
    return o;
}
static bool is_ring(const void *p) { return (const fobj *)p >= ring && (const fobj *)p < ring + 32; }
static unsigned char byte_arrays[8][0x20 + WL3_NETMSG_MAX_PAYLOAD];
static int byte_arrays_used;

/* ---- the world ---- */
typedef struct {
    fobj *go, *mob, *aib;
} character;
static fobj *zone, *other_zone, *input_manager, *ftm, *sfx, *ui_manager, *lifecycle, *host_input, *a_input, *b_input, *a_conn, *b_conn, *host_conn,
    *local_player;
static fobj *barrel, *bare;
static character host_pc, host_pc2, a_pc, a_pc2, a_car, a_other, b_pc, enemy, enemy2, npc;
static wl3_phase phase, other_phase;
static bool phase_on, other_on, feature_on, transport_on, no_input_instance, no_instance_field;
static int local, frame;
static bool present[256];
static const wl3_phase_queue_ops *queue_ops;
static uint32_t ret_rva;
static int alive_misuse;

static fobj *list_of(fobj *aib) { return (fobj *)F(void *, aib, AIB_ACTIONS); }
static void list_add(fobj *aib, fobj *action) {
    fobj *list = list_of(aib), *items = (fobj *)F(void *, list, 0x10);
    int n = F(int, list, 0x18);
    F(void *, items, 0x20 + (size_t)n * 8) = action;
    F(int, list, 0x18) = n + 1;
}
static void list_remove(fobj *aib, fobj *action) {
    fobj *list = list_of(aib), *items = (fobj *)F(void *, list, 0x10);
    int n = F(int, list, 0x18);
    for (int i = 0; i < n; ++i)
        if (F(void *, items, 0x20 + (size_t)i * 8) == action) {
            for (int k = i; k + 1 < n; ++k) F(void *, items, 0x20 + (size_t)k * 8) = F(void *, items, 0x20 + (size_t)(k + 1) * 8);
            F(int, list, 0x18) = n - 1;
            return;
        }
}
/* A Mob is its GameObject's Targetable. */
static character make_character(uint32_t net, int faction, bool pc, fobj *in_zone) {
    character c;
    fobj *list = obj(K_LIST), *items = obj(K_ITEMS);
    c.go = obj(K_GO);
    c.mob = obj(K_MOB);
    c.aib = obj(K_AIB);
    c.go->net = c.mob->net = net;
    c.go->mob = c.go->targetable = c.mob;
    c.mob->go = c.go;
    c.mob->pc = pc;
    c.mob->aib = c.aib;
    c.mob->free_to_act = true;
    c.mob->can_interact = true;
    c.mob->transform = obj(K_TRANSFORM);
    snprintf(c.mob->text, sizeof(c.mob->text), "Name %u", net);
    F(bool, c.mob, MOB_IN_COMBAT) = true;
    F(void *, c.mob, MOB_ZONE) = in_zone;
    F(unsigned char, c.mob, MOB_STATE) = 0;
    F(int, c.mob, MOB_AP) = 10;
    F(int, c.mob, MOB_ACTION_STATE) = 2;
    F(int, c.mob, MOB_FACTION) = faction;
    F(void *, c.aib, AIB_MOB) = c.mob;
    F(void *, c.aib, AIB_ACTIONS) = list;
    F(void *, list, 0x10) = items;
    F(size_t, items, 0x18) = 60;
    return c;
}
/* A GameObject with a Targetable that isn't a Mob (a barrel, a destructible door), or with neither. The Targetable's
 * byte where a Mob keeps its state isn't 0, so reading it as a Mob's would call it down. */
static fobj *make_object(uint32_t net, bool targetable, unsigned char x) {
    fobj *go = obj(K_GO);
    go->net = net;
    if (targetable) {
        go->targetable = obj(K_TARGETABLE);
        go->targetable->go = go;
        go->targetable->transform = obj(K_TRANSFORM);
        go->targetable->transform->raw[0] = x;
        F(unsigned char, go->targetable, MOB_STATE) = 0xFF;
    }
    return go;
}
static fobj *action(int which) {
    fobj *a = obj(K_ACTION);
    a->action_class = which;
    return a;
}
static fobj *equipment_of(const character *who) {
    fobj *e = obj(K_EQUIPMENT);
    F(void *, e, EQUIPMENT_MOB) = who->mob;
    return e;
}
static fobj *mod_window_for(const character *who) {
    fobj *w = obj(K_WINDOW);
    F(void *, w, MOD_WINDOW_PC) = who->mob;
    return w;
}
static fobj *wait_for(const struct fobj *pc_mob) {
    fobj *a = action(A_TALK);
    F(const void *, a, WAIT_PC) = pc_mob;
    return a;
}

/* ---- calls into the game: recorded ---- */
enum { H_INV = 0, H_CMD = WL3_CQ_E_COUNT, H_JMP = H_CMD + WL3_CQ_E_HELD, H_ADD = H_JMP + 5, H_CAN_COMMAND, H_CAN_ACTIVATE, H_EQUIP_BLOCKED,
       H_CLIENT_EQUIP, H_SWAP, H_COUNT };
#define INV(e) (H_INV + WL3_CQ_E_##e)
#define CMD(e) (H_CMD + WL3_CQ_E_##e)
static int calls[H_COUNT];
static struct { void *self, *a, *b; unsigned char bytes[WL3_NETMSG_MAX_PAYLOAD]; size_t length; uint64_t values; } last[H_COUNT];
typedef struct { void *mob; char text[256]; } print;
static print prints[16];
static int printed, sounds, disarmed[8], disarms, registers;
typedef struct { void *conn; uint16_t type; wl3_cq_verdict v; bool ok; } frame_sent;
static frame_sent sent[64];
static int sent_count;
static struct { uint16_t type; unsigned flags; wl3_netmsg_handler fn; } registered[2];
static bool throw_replay, method_moved, can_command_throws;
static int replays, throws_left, can_attack_calls, can_command_calls, ambush_ap_calls;
static bool can_attack_args_ok, can_command_ok, attack_ap_args_ok;
static void *can_attack_target;
static bool activate_answer, equip_answer, client_equip_checks, client_equip_throws, inner_blocked, delegate_arg;
static int delegate_calls, errors, end_deferred_calls, end_deferred_dropped, end_deferred_faction, label_updates, mods_applied;
static bool ability_throws;
static char label_shown[256];
/* The ability the host's copy finds (NULL: none), what it was asked, and the interaction tests asked. */
static fobj *ability_answer;
static int ability_calls, item_ability_calls, interact_calls, talk_calls;
static int32_t ability_hash_asked, ability_slot_asked;
static bool ability_from_item_asked;
static void *interact_with;
static unsigned char can_attack_aim[sizeof(v3)];
static char error_text[8][64];
static void *end_deferred_zone, *mods_window;
static const char *(*queued_provider)(void);

static void record_reader(int h, void *obj_, void *reader) {
    const unsigned char *data;
    size_t n;
    last[h].self = obj_;
    last[h].a = reader;
    last[h].length = 0;
    if (reader_bytes(reader, &data, &n)) {
        memcpy(last[h].bytes, data, n);
        last[h].length = n;
    }
}
#define INV_STUB(id, name) static void name##_stub(void *o, void *r, const MethodInfo *m) { (void)m; ++calls[H_INV + id]; record_reader(H_INV + id, o, r); }
INV_STUB(WL3_CQ_E_ATTACK, inv_attack)
INV_STUB(WL3_CQ_E_ABILITY_ATTACK, inv_ability_attack)
INV_STUB(WL3_CQ_E_ABILITY_ATTACK_ITEM, inv_ability_attack_item)
INV_STUB(WL3_CQ_E_AREA_ATTACK, inv_area_attack)
INV_STUB(WL3_CQ_E_ABILITY_AREA, inv_ability_area)
INV_STUB(WL3_CQ_E_ABILITY_AREA_THROW, inv_ability_area_throw)
INV_STUB(WL3_CQ_E_ATTACK_MELEE, inv_attack_melee)
INV_STUB(WL3_CQ_E_ABILITY_MELEE, inv_ability_melee)
INV_STUB(WL3_CQ_E_RELOAD, inv_reload)
INV_STUB(WL3_CQ_E_CROUCH, inv_crouch)
INV_STUB(WL3_CQ_E_UNCROUCH, inv_uncrouch)
INV_STUB(WL3_CQ_E_AMBUSH, inv_ambush)
INV_STUB(WL3_CQ_E_INTERACT, inv_interact)
INV_STUB(WL3_CQ_E_CONVERSATION, inv_conversation)
INV_STUB(WL3_CQ_E_PATH, inv_path)
INV_STUB(WL3_CQ_E_PATH_CAR, inv_path_car)
INV_STUB(WL3_CQ_E_SWAP_WEAPONS, inv_swap_weapons)
INV_STUB(WL3_CQ_E_SWAP_USABLE, inv_swap_usable)
INV_STUB(WL3_CQ_E_EQUIP, inv_equip)
INV_STUB(WL3_CQ_E_EQUIP_ITEMS, inv_equip_items)
INV_STUB(WL3_CQ_E_EQUIP_EXCLUSIVE, inv_equip_exclusive)
INV_STUB(WL3_CQ_E_UNEQUIP, inv_unequip)
INV_STUB(WL3_CQ_E_UNEQUIP_SLOTS, inv_unequip_slots)
INV_STUB(WL3_CQ_E_MOD_EQUIPPED, inv_mod_equipped)
static void note(int h, void *self, void *a, void *b, uint64_t values) {
    ++calls[h];
    last[h].self = self;
    last[h].a = a;
    last[h].b = b;
    last[h].values = values;
}
static uint64_t pack_bools(int n, ...) {
    va_list ap;
    uint64_t v = 0;
    va_start(ap, n);
    for (int i = 0; i < n; ++i) v = v << 1 | (uint64_t)(va_arg(ap, int) & 1);
    va_end(ap);
    return v;
}
static void cmd_attack_stub(void *s, void *mob, void *t, bool a, bool b, bool c, bool d, bool e, int32_t f, bool g, bool h, uint64_t i, const MethodInfo *m) {
    (void)m;
    note(CMD(ATTACK), s, mob, t, (pack_bools(7, a, b, c, d, e, g, h) << 40) ^ ((uint64_t)(uint32_t)f << 8) ^ i);
}
static void cmd_area_attack_stub(void *s, void *mob, const v3 *p, const v3 *q, void *t, bool a, bool b, bool c, bool d, int32_t e, bool f, bool g,
                                 uint64_t h, const MethodInfo *m) {
    (void)m;
    note(CMD(AREA_ATTACK), s, mob, t, (pack_bools(6, a, b, c, d, f, g) << 40) ^ ((uint64_t)(uint32_t)e << 8) ^ h ^ (uint64_t)(p->x * 10) ^ ((uint64_t)(q->z * 10) << 20));
}
static void cmd_attack_melee_stub(void *s, void *mob, void *t, bool a, bool b, bool c, bool d, int32_t e, bool f, bool g, uint64_t h, const MethodInfo *m) {
    (void)m;
    note(CMD(ATTACK_MELEE), s, mob, t, (pack_bools(6, a, b, c, d, f, g) << 40) ^ ((uint64_t)(uint32_t)e << 8) ^ h);
}
static void cmd_ability_attack_stub(void *s, int32_t hash, void *mob, void *t, bool a, const MethodInfo *m) { (void)m; note(CMD(ABILITY_ATTACK), s, mob, t, (uint64_t)(uint32_t)hash << 1 | a); }
static void cmd_ability_attack_item_stub(void *s, int32_t hash, void *mob, void *t, bool a, int32_t item, const MethodInfo *m) {
    (void)m;
    note(CMD(ABILITY_ATTACK_ITEM), s, mob, t, (uint64_t)(uint32_t)hash << 8 ^ (uint64_t)item << 1 ^ a);
}
static void cmd_ability_area_stub(void *s, int32_t hash, void *mob, const v3 *p, const v3 *q, void *t, const MethodInfo *m) {
    (void)m;
    note(CMD(ABILITY_AREA), s, mob, t, (uint64_t)(uint32_t)hash ^ (uint64_t)(p->y * 10) << 32 ^ (uint64_t)(q->x * 10) << 40);
}
static void cmd_ability_area_throw_stub(void *s, int32_t hash, void *mob, const v3 *p, const v3 *q, float angle, void *t, const MethodInfo *m) {
    (void)m;
    (void)q;
    note(CMD(ABILITY_AREA_THROW), s, mob, t, (uint64_t)(uint32_t)hash ^ (uint64_t)(angle * 100) << 32 ^ (uint64_t)(p->z * 10) << 48);
}
static void cmd_ability_melee_stub(void *s, int32_t hash, void *mob, void *t, const MethodInfo *m) { (void)m; note(CMD(ABILITY_MELEE), s, mob, t, (uint32_t)hash); }
static void cmd_interact_stub(void *s, void *mob, void *with, int32_t type, const v3 *at, uint64_t done, const MethodInfo *m) {
    (void)m;
    note(CMD(INTERACT), s, mob, with, (uint64_t)(uint32_t)type << 32 ^ done ^ (uint64_t)(at->x * 10) << 48);
}
static void cmd_conversation_stub(void *s, void *mob, void *with, const MethodInfo *m) { (void)m; note(CMD(CONVERSATION), s, mob, with, 0); }
static void cmd_reload_stub(void *s, void *mob, const MethodInfo *m) { (void)m; note(CMD(RELOAD), s, mob, NULL, 0); }
static void cmd_crouch_stub(void *s, void *mob, const MethodInfo *m) { (void)m; note(CMD(CROUCH), s, mob, NULL, 0); }
static void cmd_uncrouch_stub(void *s, void *mob, const MethodInfo *m) { (void)m; note(CMD(UNCROUCH), s, mob, NULL, 0); }
static void cmd_ambush_stub(void *s, void *mob, const MethodInfo *m) { (void)m; note(CMD(AMBUSH), s, mob, NULL, 0); }
static void jmp_stub0(void *s, void *mob, const MethodInfo *m) { (void)m; note(H_JMP + 0, s, mob, NULL, 0); }
static void jmp_stub1(void *s, void *mob, const MethodInfo *m) { (void)m; note(H_JMP + 1, s, mob, NULL, 0); }
static void jmp_stub2(void *s, void *mob, const MethodInfo *m) { (void)m; note(H_JMP + 2, s, mob, NULL, 0); }
static void jmp_stub3(void *s, void *mob, const MethodInfo *m) { (void)m; note(H_JMP + 3, s, mob, NULL, 0); }
static void jmp_stub4(void *s, void *mob, const MethodInfo *m) { (void)m; note(H_JMP + 4, s, mob, NULL, 0); }
static bool can_command_stub(void *input, void *pc, const MethodInfo *m) {
    (void)m;
    note(H_CAN_COMMAND, input, pc, NULL, 0);
    return pc && is_pool(pc) && ((fobj *)pc)->free_to_act;
}
static bool can_activate_stub(const MethodInfo *m) {
    (void)m;
    note(H_CAN_ACTIVATE, NULL, NULL, NULL, 0);
    return activate_answer;
}
static bool equip_blocked_stub(void *item, void *pc, bool use, bool unequip, bool show, bool usables, const MethodInfo *m) {
    (void)m;
    note(H_EQUIP_BLOCKED, item, pc, NULL, pack_bools(4, use, unequip, show, usables));
    return equip_answer;
}
/* The game's apply: Equipment.CanEquip asks the equip check after the unequip; an exception can leave it. */
static bool client_equip_stub(void *equipment, void *item, int32_t slot, bool refresh, bool overrides, const MethodInfo *m) {
    (void)m;
    note(H_CLIENT_EQUIP, equipment, item, NULL, (uint64_t)(uint32_t)slot ^ pack_bools(2, refresh, overrides) << 32);
    if (client_equip_throws) RaiseException(0xE0000001u, 0, 0, NULL);
    inner_blocked = client_equip_checks && equip_blocked_detour(item, F(void *, equipment, EQUIPMENT_MOB), overrides, false, false, overrides, NULL);
    return !inner_blocked;
}
static void swap_stub(void *equipment, void *done, const MethodInfo *m) {
    (void)m;
    note(H_SWAP, equipment, done, NULL, 0);
}
static void apply_mods_entry(void *window, const MethodInfo *m) {
    (void)m;
    ++mods_applied;
    mods_window = window;
}
/* AddAction appends the action (and deactivates the previous top, which no rule here reads). */
static void add_stub(void *aib, void *a, const MethodInfo *m) {
    (void)m;
    note(H_ADD, aib, a, NULL, 0);
    list_add((fobj *)aib, (fobj *)a);
}
static void install_originals(void) {
    void *const inv[WL3_CQ_E_COUNT] = {
        [WL3_CQ_E_ATTACK] = (void *)inv_attack_stub, [WL3_CQ_E_ABILITY_ATTACK] = (void *)inv_ability_attack_stub,
        [WL3_CQ_E_ABILITY_ATTACK_ITEM] = (void *)inv_ability_attack_item_stub, [WL3_CQ_E_AREA_ATTACK] = (void *)inv_area_attack_stub,
        [WL3_CQ_E_ABILITY_AREA] = (void *)inv_ability_area_stub, [WL3_CQ_E_ABILITY_AREA_THROW] = (void *)inv_ability_area_throw_stub,
        [WL3_CQ_E_ATTACK_MELEE] = (void *)inv_attack_melee_stub, [WL3_CQ_E_ABILITY_MELEE] = (void *)inv_ability_melee_stub,
        [WL3_CQ_E_RELOAD] = (void *)inv_reload_stub, [WL3_CQ_E_CROUCH] = (void *)inv_crouch_stub, [WL3_CQ_E_UNCROUCH] = (void *)inv_uncrouch_stub,
        [WL3_CQ_E_AMBUSH] = (void *)inv_ambush_stub, [WL3_CQ_E_INTERACT] = (void *)inv_interact_stub,
        [WL3_CQ_E_CONVERSATION] = (void *)inv_conversation_stub, [WL3_CQ_E_PATH] = (void *)inv_path_stub, [WL3_CQ_E_PATH_CAR] = (void *)inv_path_car_stub,
        [WL3_CQ_E_SWAP_WEAPONS] = (void *)inv_swap_weapons_stub, [WL3_CQ_E_SWAP_USABLE] = (void *)inv_swap_usable_stub,
        [WL3_CQ_E_EQUIP] = (void *)inv_equip_stub, [WL3_CQ_E_EQUIP_ITEMS] = (void *)inv_equip_items_stub,
        [WL3_CQ_E_EQUIP_EXCLUSIVE] = (void *)inv_equip_exclusive_stub, [WL3_CQ_E_UNEQUIP] = (void *)inv_unequip_stub,
        [WL3_CQ_E_UNEQUIP_SLOTS] = (void *)inv_unequip_slots_stub, [WL3_CQ_E_MOD_EQUIPPED] = (void *)inv_mod_equipped_stub};
    void *const cmd[WL3_CQ_E_HELD] = {
        [WL3_CQ_E_ATTACK] = (void *)cmd_attack_stub, [WL3_CQ_E_ABILITY_ATTACK] = (void *)cmd_ability_attack_stub,
        [WL3_CQ_E_ABILITY_ATTACK_ITEM] = (void *)cmd_ability_attack_item_stub, [WL3_CQ_E_AREA_ATTACK] = (void *)cmd_area_attack_stub,
        [WL3_CQ_E_ABILITY_AREA] = (void *)cmd_ability_area_stub, [WL3_CQ_E_ABILITY_AREA_THROW] = (void *)cmd_ability_area_throw_stub,
        [WL3_CQ_E_ATTACK_MELEE] = (void *)cmd_attack_melee_stub, [WL3_CQ_E_ABILITY_MELEE] = (void *)cmd_ability_melee_stub,
        [WL3_CQ_E_RELOAD] = (void *)cmd_reload_stub, [WL3_CQ_E_CROUCH] = (void *)cmd_crouch_stub, [WL3_CQ_E_UNCROUCH] = (void *)cmd_uncrouch_stub,
        [WL3_CQ_E_AMBUSH] = (void *)cmd_ambush_stub, [WL3_CQ_E_INTERACT] = (void *)cmd_interact_stub,
        [WL3_CQ_E_CONVERSATION] = (void *)cmd_conversation_stub};
    void *const jmp[5] = {(void *)jmp_stub0, (void *)jmp_stub1, (void *)jmp_stub2, (void *)jmp_stub3, (void *)jmp_stub4};
    for (int i = 0; i < WL3_CQ_E_COUNT; ++i) memcpy(queue_hooks[H_INV + i].original_storage, &inv[i], sizeof(void *));
    for (int i = 0; i < WL3_CQ_E_HELD; ++i) memcpy(queue_hooks[H_CMD + i].original_storage, &cmd[i], sizeof(void *));
    for (int i = 0; i < 5; ++i) memcpy(queue_hooks[H_JMP + i].original_storage, &jmp[i], sizeof(void *));
    {
        void *add = (void *)add_stub;
        void *const gates[H_COUNT - H_CAN_COMMAND] = {(void *)can_command_stub, (void *)can_activate_stub, (void *)equip_blocked_stub,
                                                      (void *)client_equip_stub, (void *)swap_stub};
        memcpy(queue_hooks[H_ADD].original_storage, &add, sizeof(void *));
        for (int i = 0; i < H_COUNT - H_CAN_COMMAND; ++i) memcpy(queue_hooks[H_CAN_COMMAND + i].original_storage, &gates[i], sizeof(void *));
    }
}

/* ---- the framework, il2cpp and UI stand-ins ---- */
int wl3_feature_active(const wl3_feature *f) { return (f == &combat_queue && feature_on) || (f == &combat_queue_3p && transport_on); }
static char log_text[65536];
static size_t log_used;
static void append_log(const char *fmt, va_list a) {
    char line[1024];
    vsnprintf(line, sizeof(line), fmt, a);
    if (log_used + strlen(line) + 2 < sizeof(log_text)) log_used += (size_t)snprintf(log_text + log_used, sizeof(log_text) - log_used, "%s\n", line);
}
void wl3_log(const char *fmt, ...) {
    va_list a;
    va_start(a, fmt);
    append_log(fmt, a);
    va_end(a);
}
static char debug_text[16384];
static size_t debug_used;
void wl3_debug(const char *fmt, ...) {
    char line[1024];
    va_list a;
    va_start(a, fmt);
    vsnprintf(line, sizeof(line), fmt, a);
    va_end(a);
    wl3_log("%s", line);
    if (debug_used + strlen(line) + 2 < sizeof(debug_text))
        debug_used += (size_t)snprintf(debug_text + debug_used, sizeof(debug_text) - debug_used, "%s\n", line);
}
static bool logged_at_debug(const char *text) { return strstr(debug_text, text) != NULL; }
static bool logged(const char *text) { return strstr(log_text, text) != NULL; }
static int logged_count(const char *text) {
    int n = 0;
    for (const char *p = log_text; (p = strstr(p, text)) != NULL; p += strlen(text)) ++n;
    return n;
}
int wl3_local_faction(void) { return local; }
bool wl3_player_present(int faction) { return faction >= 0 && faction < 256 && present[faction]; }

enum { FM_NETID = 1, FM_FIND, FM_CONN, FM_CAN_COMMAND, FM_CAN_ATTACK, FM_CAN_MOVE_ATTACK, FM_RELOAD_AP, FM_REASON_TEXT, FM_PRINT, FM_NEGATIVE,
       FM_FRAME, FM_TRANSFORM, FM_POSITION, FM_READER_CTOR, FM_UI_INSTANCE, FM_SHOW_ERROR, FM_TEXT_UI, FM_ABILITY, FM_ITEM_ABILITY,
       FM_CAN_ACTIVATE, FM_USE_REASON, FM_USE_TEXT, FM_CAN_INTERACT, FM_CAN_TALK, FM_ATTACK_AP, FM_PC_ATTACK_AP, FM_AMBUSH_AP, FM_CALLCMD = 32,
       FM_INVOKE = 64,
       FM_END = 100 };
static const MethodInfo *fm(int id) { return (const MethodInfo *)(uintptr_t)(0x10000 + id); }
static int fm_id(const MethodInfo *m) { return (int)((uintptr_t)m - 0x10000); }
static const char *const class_names[] = {"?", "LocalPlayerPartyInput", "Mob", "Pc", "AIAction_Attack", "AIAction_WaitForConversation", "LifeCycleManager",
                                          "Byte", "NetworkReader", "InputManager", "NetworkBehaviour", "ClientScene", "GUIUtils", "FloatingTextManager",
                                          "GUISFXHelper", "Time", "Component", "Transform", "AIBehaviour", "AIAction", "TargetableNonMob",
                                          "MonoBehaviourSingleton`1", "Car", "AbilityInstance", "LocalPlayer"};
enum { C_LPPI = 1, C_MOB, C_PC, C_ATTACK, C_TALK, C_LCM, C_BYTE, C_READER, C_INPUT, C_NB, C_CS, C_GUI, C_FTM, C_SFX, C_TIME, C_COMPONENT, C_TRANSFORM,
       C_AIB, C_ACTION, C_NON_MOB, C_SINGLETON, C_CAR, C_ABILITY, C_LOCAL_PLAYER, C_COUNT };
static Il2CppClass *klass(int id) { return (Il2CppClass *)(uintptr_t)(0x20000 + id); }
Il2CppClass *wl3_class(const char *ns, const char *name) {
    (void)ns;
    for (int i = 1; i < C_COUNT; ++i)
        if (!strcmp(class_names[i], name)) return klass(i);
    return NULL;
}
static uint32_t fake_netid(void *o, const MethodInfo *m) {
    (void)m;
    return o && is_pool(o) ? ((fobj *)o)->net : 0;
}
static int fake_frame(const MethodInfo *m) {
    (void)m;
    return frame;
}
static void fake_reader_ctor(void *reader, void *bytes, const MethodInfo *m) {
    fobj *buffer = obj(K_NETBUF);
    (void)m;
    F(void *, reader, READER_BUFFER) = buffer;
    F(void *, buffer, NETBUF_BYTES) = bytes;
    F(uint32_t, buffer, NETBUF_POS) = 0;
}
void *wl3_method_pointer(const MethodInfo *m) {
    switch (fm_id(m)) {
    case FM_NETID: return (void *)fake_netid;
    case FM_FRAME: return (void *)fake_frame;
    case FM_READER_CTOR: return (void *)fake_reader_ctor;
    }
    return (void *)m;
}
void *wl3_rva(DWORD rva) {
    return rva == 0x1F6CA90 ? (void *)fake_reader_ctor : rva == APPLY_MODS_RVA ? (void *)apply_mods_entry : (void *)(uintptr_t)rva;
}
DWORD wl3_rva_of(const void *address) {
    (void)address;
    return ret_rva;
}
const MethodInfo *wl3_method(Il2CppClass *k, const char *name, int argc) {
    (void)k;
    (void)argc;
    if (!strcmp(name, "get_netId")) return fm(FM_NETID);
    if (!strcmp(name, "get_connectionToClient")) return fm(FM_CONN);
    if (!strcmp(name, "get_transform")) return fm(FM_TRANSFORM);
    if (!strcmp(name, "get_position")) return fm(FM_POSITION);
    return NULL;
}
static const struct { const char *name; DWORD rva; int id; } bound[] = {
    {"FindLocalObject", 0x1D4D980, FM_FIND}, {"CanCommandPC", 0xBC4E00, FM_CAN_COMMAND}, {"CanAttackWithReason", 0x8153E0, FM_CAN_ATTACK},
    {"CanMoveAndAttack", 0x817190, FM_CAN_MOVE_ATTACK}, {"GetActionPointsToReload", 0x81F200, FM_RELOAD_AP},
    {"GetActionPointsToAttack", 0x81F060, FM_ATTACK_AP}, {"GetActionPointsToAmbush", 0x81EFD0, FM_AMBUSH_AP},
    {"GetCanAttackReasonDisplayString", 0xE71E00, FM_REASON_TEXT}, {"Print", 0xE6E960, FM_PRINT}, {"PlayGenericNegativeSound", 0xA057E0, FM_NEGATIVE},
    {"get_frameCount", 0x299A4F0, FM_FRAME}, {"get_Instance", 0x972700, FM_UI_INSTANCE},
    {"ShowErrorMessage", 0x9717D0, FM_SHOW_ERROR}, {"GetText_UI", 0xE78000, FM_TEXT_UI}, {"GetAbility", 0x81EE20, FM_ABILITY},
    {"GetAbility", 0x81EBF0, FM_ITEM_ABILITY}, {"CanActivate", 0xEEB5D0, FM_CAN_ACTIVATE}, {"GetCanUseAbilityReason", 0xEEC710, FM_USE_REASON},
    {"GetCanUseAbilityReasonDisplayString", 0xE71FC0, FM_USE_TEXT}, {"CanMoveAndInteract", 0x8176F0, FM_CAN_INTERACT},
    {"CanMoveAndInteract", 0x817AC0, FM_CAN_TALK}};
/* By name and RVA, as the overloads (GetAbility, CanMoveAndInteract) are told apart. */
const MethodInfo *wl3_ui_method_rva(Il2CppClass *k, const char *name, DWORD rva) {
    bool named = false;
    (void)k;
    for (size_t i = 0; i < sizeof(bound) / sizeof(bound[0]); ++i)
        if (!strcmp(bound[i].name, name)) {
            named = true;
            if (rva == bound[i].rva) return !(method_moved && bound[i].id == FM_CAN_ATTACK) ? fm(bound[i].id) : NULL;
        }
    if (named) return NULL;
    for (int e = 0; e < WL3_CQ_E_HELD; ++e)
        if (!strcmp(wl3_cq_hooked_calls[e].name, name)) return rva == wl3_cq_hooked_calls[e].rva ? fm(FM_CALLCMD + e) : NULL;
    for (int e = 0; e < WL3_CQ_E_COUNT; ++e) {
        char full[80];
        snprintf(full, sizeof(full), "InvokeCmdCmd%s", wl3_cq_schema_of(e)->name);
        if (!strcmp(full, name)) return rva == wl3_cq_entry_named(wl3_cq_schema_of(e)->name)->rva ? fm(FM_INVOKE + e) : NULL;
    }
    return NULL;
}
static Il2CppClass *fake_class_of(Il2CppObject *o) {
    const fobj *f = (const fobj *)o;
    if (!is_pool(o)) return NULL;
    if (f->kind == K_ACTION) return klass(f->action_class == A_ATTACK ? C_ATTACK : f->action_class == A_TALK ? C_TALK : C_ACTION);
    if (f->kind == K_MOB) return klass(f->car ? C_CAR : f->pc ? C_PC : C_MOB);
    if (f->kind == K_TARGETABLE) return klass(C_NON_MOB);
    return klass(C_COUNT);
}
static Il2CppClass *fake_parent(Il2CppClass *k) {
    return k == klass(C_CAR) ? klass(C_PC) : k == klass(C_PC) ? klass(C_MOB) : k == klass(C_INPUT) ? klass(C_SINGLETON) : NULL;
}
static bool fake_assignable(Il2CppClass *k, Il2CppClass *of) {
    for (; of; of = fake_parent(of))
        if (of == k) return true;
    return false;
}
static const char *fake_class_name(Il2CppClass *k) {
    int id = (int)((uintptr_t)k - 0x20000);
    return id > 0 && id < C_COUNT ? class_names[id] : "Other";
}
static const MethodInfo *fake_methods(Il2CppClass *k, void **it) {
    if (k != klass(C_READER) || *it) return NULL;
    *it = (void *)1;
    return fm(FM_READER_CTOR);
}
/* Pc's override of Mob.GetActionPointsToAttack answers 0 for a free attack (re/out/s10ap_cost.c); the base doesn't. */
static const MethodInfo *fake_virtual(Il2CppObject *o, const MethodInfo *m) {
    if (!o || !is_pool(o)) return NULL;
    return m == fm(FM_ATTACK_AP) && ((const fobj *)o)->pc ? fm(FM_PC_ATTACK_AP) : m;
}
FARPROC wl3_il2cpp_export(const char *name) {
    if (!strcmp(name, "il2cpp_object_get_class")) return (FARPROC)fake_class_of;
    if (!strcmp(name, "il2cpp_class_is_assignable_from")) return (FARPROC)fake_assignable;
    if (!strcmp(name, "il2cpp_class_get_name")) return (FARPROC)fake_class_name;
    if (!strcmp(name, "il2cpp_class_get_methods")) return (FARPROC)fake_methods;
    if (!strcmp(name, "il2cpp_object_get_virtual_method")) return (FARPROC)fake_virtual;
    return NULL;
}
ptrdiff_t wl3_field_offset(Il2CppClass *k, const char *field) { return k == klass(C_AIB) && !strcmp(field, "actions") ? AIB_ACTIONS : -1; }
int wl3_static_get(Il2CppClass *k, const char *name, void *out) {
    if (k == klass(C_LOCAL_PLAYER) && !strcmp(name, "instance")) {
        *(void **)out = local_player;
        return 1;
    }
    if (k != klass(C_LCM) || strcmp(name, "<Instance>k__BackingField") || !lifecycle) return 0;
    *(void **)out = lifecycle;
    return 1;
}
void *wl3_ui_get(void *o, const char *field) { return o && o == local_player && !strcmp(field, "input") ? host_input : NULL; }
/* As il2cpp_class_get_field_from_name finds a field in the class or a parent (InputManager's "instance" is declared by
 * MonoBehaviourSingleton<InputManager>); no_instance_field is a build where no class in the chain declares it. */
static int instance_field;
FieldInfo *wl3_static_field(Il2CppClass *k, const char *name) {
    for (; k && !no_instance_field; k = fake_parent(k))
        if (k == klass(C_SINGLETON) && !strcmp(name, "instance")) return (FieldInfo *)&instance_field;
    return NULL;
}
int wl3_static_read(Il2CppClass *k, FieldInfo *field, void *out) {
    if (k != klass(C_INPUT) || field != (FieldInfo *)&instance_field) return 0;
    *(void **)out = no_input_instance ? NULL : input_manager;
    return 1;
}
Il2CppObject *wl3_object_new(Il2CppClass *k) { return k == klass(C_READER) ? (Il2CppObject *)obj(K_READER) : NULL; }
Il2CppString *wl3_string_new(const char *utf8) {
    fobj *s = temp(K_STRING);
    snprintf(s->text, sizeof(s->text), "%s", utf8);
    return (Il2CppString *)s;
}
Il2CppArray *wl3_array_new(Il2CppClass *element, size_t count) {
    unsigned char *a;
    if (element != klass(C_BYTE) || count > WL3_NETMSG_MAX_PAYLOAD) return NULL;
    a = byte_arrays[byte_arrays_used++ % 8];
    memset(a, 0, 0x20);
    *(size_t *)(a + 0x18) = count;
    return (Il2CppArray *)a;
}
/* GC handles: the target stays reachable until freed; a freed handle's target reads NULL. */
static void *handle_target[512];
static bool handle_used[512];
static int handles_live;
uint32_t wl3_gc_handle(Il2CppObject *o, int pinned) {
    (void)pinned;
    for (uint32_t i = 1; i < 512; ++i)
        if (!handle_used[i]) {
            handle_used[i] = true;
            handle_target[i] = o;
            ++handles_live;
            return i;
        }
    return 0;
}
Il2CppObject *wl3_gc_target(uint32_t h) { return h && h < 512 && handle_used[h] ? (Il2CppObject *)handle_target[h] : NULL; }
void wl3_gc_free(uint32_t h) {
    if (h && h < 512 && handle_used[h]) {
        handle_used[h] = false;
        --handles_live;
    }
}
int wl3_ui_alive(void *o) {
    const fobj *f = (const fobj *)o;
    if (!o) return 0;
    if (!is_pool(o) || f->kind == K_CONN || f->kind == K_ACTION || f->kind == K_GOS || f->kind == K_STRING || f->kind == K_READER) {
        ++alive_misuse;
        return 1;
    }
    return f->alive;
}
void *wl3_ui_component(void *go, const char *ns, const char *type) {
    const fobj *g = (const fobj *)go;
    (void)ns;
    if (!go || !is_pool(go) || g->kind != K_GO) return NULL;
    return !strcmp(type, "Mob")            ? g->mob
           : !strcmp(type, "Targetable")   ? g->targetable
           : !strcmp(type, "Interactable") ? g->interactable
           : !strcmp(type, "Npc")          ? (g->mob && g->mob->npc ? g->mob : NULL)
                                           : NULL;
}
void *wl3_ui_unbox(void *o) { return o && is_ring(o) && ((fobj *)o)->kind == K_BOX ? ((fobj *)o)->raw : NULL; }
void wl3_ui_utf8(void *s, char *out, size_t n) { snprintf(out, n, "%s", s && (is_ring(s) || is_pool(s)) ? ((fobj *)s)->text : ""); }
void *wl3_ui_singleton(const char *ns, const char *type) {
    (void)ns;
    if (!strcmp(type, "FloatingTextManager")) return ftm;
    if (!strcmp(type, "GUISFXHelper")) return sfx;
    return NULL;
}
static fobj *box(const void *value, size_t size) {
    fobj *b = temp(K_BOX);
    memcpy(b->raw, value, size);
    return b;
}
static fobj *find_go(uint32_t net) {
    for (int i = 0; i < used; ++i)
        if (pool[i].kind == K_GO && pool[i].net == net && pool[i].alive) return &pool[i];
    return NULL;
}
/* A replay arrives back at the hooked entry, which (replaying) passes it to the original. */
static void replay_callcmd(int e, void *self, void **a) {
    const MethodInfo *m = fm(FM_CALLCMD + e);
    switch (e) {
    case WL3_CQ_E_ATTACK:
        cmd_attack_detour(self, a[0], a[1], *(bool *)a[2], *(bool *)a[3], *(bool *)a[4], *(bool *)a[5], *(bool *)a[6], *(int32_t *)a[7], *(bool *)a[8],
                          *(bool *)a[9], *(uint64_t *)a[10], m);
        break;
    case WL3_CQ_E_AREA_ATTACK:
        cmd_area_attack_detour(self, a[0], (const v3 *)a[1], (const v3 *)a[2], a[3], *(bool *)a[4], *(bool *)a[5], *(bool *)a[6], *(bool *)a[7],
                               *(int32_t *)a[8], *(bool *)a[9], *(bool *)a[10], *(uint64_t *)a[11], m);
        break;
    case WL3_CQ_E_ATTACK_MELEE:
        cmd_attack_melee_detour(self, a[0], a[1], *(bool *)a[2], *(bool *)a[3], *(bool *)a[4], *(bool *)a[5], *(int32_t *)a[6], *(bool *)a[7],
                                *(bool *)a[8], *(uint64_t *)a[9], m);
        break;
    case WL3_CQ_E_ABILITY_ATTACK: cmd_ability_attack_detour(self, *(int32_t *)a[0], a[1], a[2], *(bool *)a[3], m); break;
    case WL3_CQ_E_ABILITY_ATTACK_ITEM: cmd_ability_attack_item_detour(self, *(int32_t *)a[0], a[1], a[2], *(bool *)a[3], *(int32_t *)a[4], m); break;
    case WL3_CQ_E_ABILITY_AREA: cmd_ability_area_detour(self, *(int32_t *)a[0], a[1], (const v3 *)a[2], (const v3 *)a[3], a[4], m); break;
    case WL3_CQ_E_ABILITY_AREA_THROW:
        cmd_ability_area_throw_detour(self, *(int32_t *)a[0], a[1], (const v3 *)a[2], (const v3 *)a[3], *(float *)a[4], a[5], m);
        break;
    case WL3_CQ_E_ABILITY_MELEE: cmd_ability_melee_detour(self, *(int32_t *)a[0], a[1], a[2], m); break;
    case WL3_CQ_E_INTERACT: cmd_interact_detour(self, a[0], a[1], *(int32_t *)a[2], (const v3 *)a[3], *(uint64_t *)a[4], m); break;
    case WL3_CQ_E_CONVERSATION: cmd_conversation_detour(self, a[0], a[1], m); break;
    case WL3_CQ_E_RELOAD: cmd_reload_detour(self, a[0], m); break;
    case WL3_CQ_E_CROUCH: cmd_crouch_detour(self, a[0], m); break;
    case WL3_CQ_E_UNCROUCH: cmd_uncrouch_detour(self, a[0], m); break;
    case WL3_CQ_E_AMBUSH: cmd_ambush_detour(self, a[0], m); break;
    }
}
static void (*const inv_detours[WL3_CQ_E_COUNT])(void *, void *, const MethodInfo *) = {
    inv_attack_detour, inv_ability_attack_detour, inv_ability_attack_item_detour, inv_area_attack_detour, inv_ability_area_detour,
    inv_ability_area_throw_detour, inv_attack_melee_detour, inv_ability_melee_detour, inv_reload_detour, inv_crouch_detour, inv_uncrouch_detour,
    inv_ambush_detour, inv_interact_detour, inv_conversation_detour, inv_path_detour, inv_path_car_detour, inv_swap_weapons_detour,
    inv_swap_usable_detour, inv_equip_detour, inv_equip_items_detour, inv_equip_exclusive_detour, inv_unequip_detour, inv_unequip_slots_detour,
    inv_mod_equipped_detour};
static int thrown(const MethodInfo *m, bool quiet) {
    if (!quiet) wl3_log("ui managed invocation failed method=%p", (const void *)m);
    return 0;
}
static int fake_invoke(const MethodInfo *m, void *o, void **args, void **out, bool quiet) {
    int id = fm_id(m);
    fobj *f = (fobj *)o;
    if (out) *out = NULL;
    switch (id) {
    case FM_FIND: if (out) *out = find_go(*(uint32_t *)args[0]); return 1;
    case FM_CONN: if (out) *out = f->conn; return 1;
    case FM_CAN_COMMAND: {
        fobj *mob = (fobj *)args[0];
        bool answer;
        ++can_command_calls;
        if (o != input_manager || !is_pool(mob) || !mob->pc || !quiet) can_command_ok = false;
        if (can_command_throws) return thrown(m, quiet);
        answer = can_command_detour(o, mob, m);
        if (out) *out = box(&answer, sizeof(bool));
        return 1;
    }
    case FM_UI_INSTANCE: if (out) *out = ui_manager; return 1;
    case FM_SHOW_ERROR:
        if (o == ui_manager && errors < 8) snprintf(error_text[errors++], sizeof(error_text[0]), "%s", ((fobj *)args[0])->text);
        return 1;
    case FM_TEXT_UI: {
        fobj *t = temp(K_STRING);
        snprintf(t->text, sizeof(t->text), "ui text 0x%X", *(int *)args[0]);
        if (out) *out = t;
        return 1;
    }
    case FM_CAN_ATTACK: {
        const fobj *t = (const fobj *)args[0];
        bool *flags[5] = {(bool *)args[3], (bool *)args[4], (bool *)args[5], (bool *)args[6], (bool *)args[7]};
        ++can_attack_calls;
        can_attack_target = args[0];
        memcpy(can_attack_aim, args[1], sizeof(can_attack_aim));
        can_attack_args_ok = t && t->transform && ((const v3 *)args[1])->x == (float)t->transform->raw[0] &&
                             ((const v3 *)args[2])->x == (float)f->transform->raw[0] && *flags[0] && !*flags[1] && *flags[2] && !*flags[3] &&
                             !*flags[4] && args[8] == NULL;
        if (out) *out = box(&f->attack_reason, sizeof(int));
        return 1;
    }
    case FM_CAN_MOVE_ATTACK: if (out) *out = box(&f->can_move_attack, sizeof(bool)); return 1;
    case FM_ABILITY:
    case FM_ITEM_ABILITY:
        if (id == FM_ABILITY) ++ability_calls;
        else {
            ++item_ability_calls;
            ability_from_item_asked = *(bool *)args[1];
            ability_slot_asked = *(int32_t *)args[2];
        }
        ability_hash_asked = *(int32_t *)args[0];
        if (ability_throws) return thrown(m, quiet);
        if (out) *out = ability_answer;
        return 1;
    case FM_CAN_ACTIVATE: if (out) *out = box(&f->can_activate, sizeof(bool)); return 1;
    case FM_USE_REASON: if (out) *out = box(&f->use_reason, sizeof(int)); return 1;
    case FM_USE_TEXT: {
        fobj *s = temp(K_STRING);
        int v = *(int *)args[0];
        if (v != 0 && (v < 9 || v > 12)) snprintf(s->text, sizeof(s->text), "ability reason %d", v);
        if (out) *out = s;
        return 1;
    }
    case FM_CAN_INTERACT:
    case FM_CAN_TALK: {
        bool answer = f->can_interact;
        if (id == FM_CAN_INTERACT) ++interact_calls;
        else ++talk_calls;
        interact_with = args[0];
        *(bool *)args[1] = f->out_of_range;
        if (out) *out = box(&answer, sizeof(bool));
        return 1;
    }
    case FM_RELOAD_AP: if (out) *out = box(&f->reload_ap, sizeof(int)); return 1;
    case FM_ATTACK_AP:
    case FM_PC_ATTACK_AP: {
        int cost = id == FM_PC_ATTACK_AP && f->free_attack ? 0 : f->attack_ap;
        attack_ap_args_ok = args && *(bool *)args[0] && *(bool *)args[1] && args[2] == NULL;
        if (out) *out = box(&cost, sizeof(int));
        return 1;
    }
    case FM_AMBUSH_AP:
        ++ambush_ap_calls;
        if (out) *out = box(&f->ambush_ap, sizeof(int));
        return !args;
    case FM_REASON_TEXT: {
        fobj *s = temp(K_STRING);
        snprintf(s->text, sizeof(s->text), "game reason %d", *(int *)args[0]);
        if (out) *out = s;
        return 1;
    }
    case FM_PRINT:
        if (printed < 16) {
            prints[printed].mob = args[0];
            snprintf(prints[printed].text, sizeof(prints[printed].text), "%s", ((fobj *)args[1])->text);
            ++printed;
        }
        return o == ftm;
    case FM_NEGATIVE: ++sounds; return 1;
    case FM_TRANSFORM: if (out) *out = f->transform; return 1;
    case FM_POSITION: { v3 p = {(float)f->raw[0], 0.0f, 0.0f}; if (out) *out = box(&p, sizeof(p)); return 1; }
    }
    if (id >= FM_CALLCMD && id < FM_CALLCMD + WL3_CQ_E_HELD) {
        ++replays;
        if (throw_replay || (throws_left > 0 && throws_left--)) return thrown(m, quiet);
        replay_callcmd(id - FM_CALLCMD, o, args);
        return 1;
    }
    if (id >= FM_INVOKE && id < FM_INVOKE + WL3_CQ_E_COUNT) {
        ++replays;
        if (throw_replay || (throws_left > 0 && throws_left--)) return thrown(m, quiet);
        inv_detours[id - FM_INVOKE](args[0], args[1], m);
        return 1;
    }
    return 0;
}
int wl3_ui_invoke_checked(const MethodInfo *m, void *o, void **args, void **out) { return fake_invoke(m, o, args, out, false); }
/* A Mob's display name; a delegate's Invoke(bool). */
void *wl3_ui_call(void *o, const char *name, int argc, void **args) {
    fobj *f = (fobj *)o;
    if (!o || !is_pool(o)) return NULL;
    if (!strcmp(name, "get_DisplayName") && argc == 0 && f->kind == K_MOB) {
        fobj *t = temp(K_STRING);
        snprintf(t->text, sizeof(t->text), "%s", f->text);
        return t;
    }
    if (!strcmp(name, "Invoke") && argc == 1 && f->kind == K_DELEGATE) {
        ++delegate_calls;
        delegate_arg = *(bool *)args[0];
    }
    return NULL;
}
int wl3_ui_invoke_quiet(const MethodInfo *m, void *o, void **args, void **out) { return fake_invoke(m, o, args, out, true); }

/* ---- combat_phase, the network, the move guard ---- */
const wl3_phase *wl3_combat_phase_view(void *z, uint32_t *net_id) {
    const wl3_phase *v = z == zone && phase_on ? &phase : z == other_zone && other_on ? &other_phase : NULL;
    if (net_id) *net_id = v ? (z == zone ? 41u : 77u) : 0u;
    return v;
}
void wl3_combat_phase_set_queue(const wl3_phase_queue_ops *o) { queue_ops = o; }
void wl3_combat_phase_end_deferred(void *z, int faction, bool run) {
    if (run) ++end_deferred_calls;
    else ++end_deferred_dropped;
    end_deferred_zone = z;
    end_deferred_faction = faction;
}
void wl3_combat_waiting_label_queued(const char *(*text)(void)) { queued_provider = text; }
/* As combat_waiting_label shows: it asks the provider for the queued text at each show. */
int wl3_combat_waiting_label(int show) {
    const char *text = queued_provider ? queued_provider() : NULL;
    (void)show;
    snprintf(label_shown, sizeof(label_shown), "%s", text ? text : "");
    return 1;
}
int wl3_combat_waiting_label_update(void) {
    ++label_updates;
    return wl3_combat_waiting_label(0);
}
int wl3_netmsg_register(uint16_t type, wl3_netmsg_handler handler, unsigned flags) {
    if (registers < 2) {
        registered[registers].type = type;
        registered[registers].flags = flags;
        registered[registers].fn = handler;
    }
    ++registers;
    return 1;
}
int wl3_netmsg_send(void *connection, uint16_t type, const void *payload, size_t len) {
    if (sent_count < 64) {
        sent[sent_count].conn = connection;
        sent[sent_count].type = type;
        sent[sent_count].ok = wl3_cq_decode((const unsigned char *)payload, len, &sent[sent_count].v);
        ++sent_count;
    }
    return 1;
}
int wl3_netmsg_sender_faction(void *connection) { return connection && is_pool(connection) ? ((fobj *)connection)->faction : -1; }
void wl3_combat_moveguard_disarm(uint32_t net_id) {
    if (disarms < 8) disarmed[disarms] = (int)net_id;
    ++disarms;
}

/* ---- scenario helpers ---- */
static void reset(const char *name, int local_faction) {
    scenario = name;
    used = 0;
    byte_arrays_used = 0;
    memset(handle_used, 0, sizeof(handle_used));
    handles_live = 0;
    memset(fights, 0, sizeof(fights));
    memset(sides, 0, sizeof(sides));
    memset(guest_counts, 0, sizeof(guest_counts));
    memset(&sent_counts, 0, sizeof(sent_counts));
    memset(&blocks, 0, sizeof(blocks));
    memset(&queue_rate, 0, sizeof(queue_rate));
    memset(&hold_rate, 0, sizeof(hold_rate));
    memset(&refuse_rate, 0, sizeof(refuse_rate));
    memset(&wire_rate, 0, sizeof(wire_rate));
    memset(&caller_rate, 0, sizeof(caller_rate));
    replaying = releasing = applying = 0;
    memset(cues, 0, sizeof(cues));
    memset(gate_noted, 0, sizeof(gate_noted));
    label_behind = 0;
    activate_answer = true;
    equip_answer = client_equip_checks = client_equip_throws = inner_blocked = delegate_arg = false;
    delegate_calls = errors = end_deferred_calls = end_deferred_dropped = end_deferred_faction = label_updates = mods_applied = 0;
    ability_calls = item_ability_calls = interact_calls = talk_calls = 0;
    ability_hash_asked = ability_slot_asked = 0;
    ability_from_item_asked = ability_throws = false;
    label_shown[0] = 0;
    interact_with = NULL;
    memset(can_attack_aim, 0, sizeof(can_attack_aim));
    end_deferred_zone = mods_window = NULL;
    queued_provider = NULL;
    game_ms = 0;
    game_seconds = 0;
    timer_read = false;
    memset(calls, 0, sizeof(calls));
    memset(last, 0, sizeof(last));
    printed = sounds = disarms = sent_count = registers = replays = throws_left = can_attack_calls = can_command_calls = ambush_ap_calls = alive_misuse = 0;
    can_command_ok = true;
    can_attack_target = NULL;
    throw_replay = method_moved = no_input_instance = no_instance_field = can_command_throws = false;
    log_used = 0;
    log_text[0] = 0;
    debug_used = 0;
    debug_text[0] = 0;
    local = local_faction;
    frame = 1000;
    feature_on = transport_on = true;
    memset(present, 0, sizeof(present));
    present[HOST] = present[GUEST_A] = present[GUEST_B] = true;
    zone = obj(K_ZONE);
    other_zone = obj(K_ZONE);
    ability_answer = obj(K_ABILITY);
    ability_answer->can_activate = true;
    input_manager = obj(K_SINGLETON);
    ftm = obj(K_SINGLETON);
    sfx = obj(K_SINGLETON);
    ui_manager = obj(K_SINGLETON);
    lifecycle = obj(K_LIFECYCLE);
    host_conn = obj(K_CONN);
    a_conn = obj(K_CONN);
    b_conn = obj(K_CONN);
    host_conn->faction = HOST;
    a_conn->faction = GUEST_A;
    b_conn->faction = GUEST_B;
    host_input = obj(K_INPUT);
    a_input = obj(K_INPUT);
    b_input = obj(K_INPUT);
    host_input->conn = host_conn;
    a_input->conn = a_conn;
    b_input->conn = b_conn;
    host_pc = make_character(11, HOST, true, zone);
    host_pc2 = make_character(12, HOST, true, zone);
    a_pc = make_character(21, GUEST_A, true, zone);
    a_pc2 = make_character(22, GUEST_A, true, zone);
    a_car = make_character(23, GUEST_A, true, zone);
    a_car.mob->car = true;
    a_other = make_character(24, GUEST_A, false, zone);
    b_pc = make_character(31, GUEST_B, true, zone);
    enemy = make_character(91, ENEMY, false, zone);
    enemy2 = make_character(92, ENEMY, false, other_zone);
    npc = make_character(93, NPC, false, zone);
    barrel = make_object(95, true, 5);
    bare = make_object(96, false, 0);
    {
        fobj *list = obj(K_LIST), *items = obj(K_ITEMS);
        fobj *const pcs[] = {host_pc.mob, host_pc2.mob, a_pc.mob, a_pc2.mob, a_car.mob, b_pc.mob};
        F(void *, list, 0x10) = items;
        F(size_t, items, 0x18) = 16;
        for (unsigned i = 0; i < sizeof(pcs) / sizeof(pcs[0]); ++i) F(void *, items, 0x20 + (size_t)i * 8) = pcs[i];
        F(int, list, 0x18) = (int)(sizeof(pcs) / sizeof(pcs[0]));
        F(void *, zone, ZONE_PCS) = list;
    }
    local_player = obj(K_SINGLETON);
    host_pc.mob->transform->raw[0] = 1;
    a_pc.mob->transform->raw[0] = 2;
    b_pc.mob->transform->raw[0] = 3;
    enemy.mob->transform->raw[0] = 9;
    phase = wl3_phase_begin(7, 2, HOST, wl3_phase_bit(HOST) | wl3_phase_bit(GUEST_A) | wl3_phase_bit(GUEST_B), 0, false);
    other_phase = wl3_phase_begin(8, 1, HOST, wl3_phase_bit(HOST) | wl3_phase_bit(GUEST_A), 0, false);
    phase_on = true;
    other_on = false;
    install_originals();
    queue_ops = NULL;
    CHECK(queue_post() == 1 && queue_ops == &ops);
}
static void advance_ms(unsigned ms) { F(float, lifecycle, LCM_GAME_TIMER) += (float)ms / 1000.0f; }
static void tick_now(void) {
    ++frame;
    queue_ops->tick(zone, phase_on ? &phase : NULL, 41);
}
static bool idle_now(void) { return queue_ops->idle(zone); }

/* A guest's command: the writer follows UNET's encodings (net ids < 241, one byte each), after a 3-byte header the reader
 * has already consumed (the command hash and the input object's net id). */
typedef struct { unsigned char b[256]; size_t n; } wire_buf;
static void put(wire_buf *w, unsigned v) { w->b[w->n++] = (unsigned char)v; }
static wire_buf args_for(int entry, uint32_t character, uint32_t target) {
    const wl3_cq_schema *s = wl3_cq_schema_of(entry);
    wire_buf w;
    memset(&w, 0, sizeof(w));
    for (unsigned i = 0; i < s->count; ++i) switch (s->field[i]) {
        case WL3_CQ_F_GAME_OBJECT: put(&w, (int)i == s->character ? character : (int)i == s->target ? target : 0); break;
        case WL3_CQ_F_BOOLEAN: put(&w, 1); break;
        case WL3_CQ_F_INT32:
        case WL3_CQ_F_SINGLE: for (int k = 0; k < 4; ++k) put(&w, (unsigned)(k + 1)); break;
        case WL3_CQ_F_VECTOR3: for (int k = 0; k < 12; ++k) put(&w, (unsigned)(16 * i + k)); break;
        case WL3_CQ_F_PACKED32: put(&w, 200); break;
        case WL3_CQ_F_PACKED64: put(&w, 7); break;
        case WL3_CQ_F_GAME_OBJECTS: put(&w, 1); put(&w, 0); put(&w, (unsigned)target); break;
        }
    return w;
}
static fobj *reader_over(const wire_buf *w) {
    unsigned char *bytes = (unsigned char *)wl3_array_new(klass(C_BYTE), 3 + w->n);
    fobj *reader = obj(K_READER), *buffer = obj(K_NETBUF);
    bytes[0x20] = 0xA1;
    bytes[0x21] = 0xA2;
    bytes[0x22] = 0xA3;
    memcpy(bytes + 0x23, w->b, w->n);
    F(void *, reader, READER_BUFFER) = buffer;
    F(void *, buffer, NETBUF_BYTES) = bytes;
    F(uint32_t, buffer, NETBUF_POS) = 3;
    return reader;
}
/* Returns whether the base game's handler ran. */
static bool guest_sends_at(int entry, fobj *input, const character *who, uint32_t target) {
    wire_buf w = args_for(entry, who->mob->net, target);
    int before = calls[H_INV + entry];
    inv_detours[entry](input, reader_over(&w), fm(FM_INVOKE + entry));
    return calls[H_INV + entry] == before + 1;
}
static bool guest_sends(int entry, fobj *input, const character *who, const character *target) {
    return guest_sends_at(entry, input, who, target ? target->mob->net : 0);
}
static const frame_sent *last_to(const fobj *conn) {
    static const frame_sent none = {0};
    for (int i = sent_count; i-- > 0;)
        if (sent[i].conn == conn) return &sent[i];
    return &none;
}
static int sent_to(const fobj *conn) {
    int n = 0;
    for (int i = 0; i < sent_count; ++i) n += sent[i].conn == conn;
    return n;
}
static bool named_behind(const fobj *conn, uint32_t character) {
    for (int i = 0; i < sent_count; ++i)
        if (sent[i].conn == conn && sent[i].v.kind == WL3_CQ_V_QUEUED && sent[i].v.behind == character) return true;
    return false;
}
/* The host's click on an attack from InputManager.AttackCurrentTarget's call (a host-ui row). Returns whether it ran. */
#define ATTACK_CLICK_RET (0xBC395Du + 5u)
static bool host_clicks_attack_at(const character *who, fobj *target_go) {
    int before = calls[CMD(ATTACK)];
    ret_rva = ATTACK_CLICK_RET;
    cmd_attack_detour(host_input, who->go, target_go, false, false, true, false, false, 3, false, false, 0x55, fm(FM_CALLCMD + WL3_CQ_E_ATTACK));
    return calls[CMD(ATTACK)] == before + 1;
}
static bool host_clicks_attack(const character *who, const character *target) { return host_clicks_attack_at(who, target->go); }
/* The host's own client runs the command's RPC: an action lands on a character's copy, and later leaves. */
static fobj *rpc_adds(const character *who, int action_class) {
    fobj *a = action(action_class);
    add_action_detour(who->aib, a, NULL);
    return a;
}
static void action_ends(const character *who, fobj *a) { list_remove(who->aib, a); }
/* The setup of the scenarios that measure the re-check of what queues behind a running command: A's attack runs at once,
 * after its own re-check on arrival, and its action is listed on the host's copy. The game's predicates are counted from
 * here. */
static fobj *a_attack_running(void) {
    fobj *act;
    guest_sends(WL3_CQ_E_ATTACK, a_input, &a_pc, &enemy);
    act = rpc_adds(&a_pc, A_ATTACK);
    can_attack_calls = ability_calls = item_ability_calls = interact_calls = talk_calls = 0;
    return act;
}
static bool printed_over(const character *who, const char *text) {
    for (int i = 0; i < printed; ++i)
        if (prints[i].mob == who->mob && !strcmp(prints[i].text, text)) return true;
    return false;
}

/* ---- scenarios ---- */
static void sites(const char *path) {
    reset("sites: 49 hooks and 2 patched calls, each at the table's RVA with its stolen bytes", HOST);
    CHECK(WL3_COUNT(queue_hooks) == H_COUNT && H_COUNT == 49 && combat_queue.flags == 0 && combat_queue_3p.flags == WL3_REQUIRES_3P);
    for (int e = 0; e < WL3_CQ_E_COUNT; ++e) {
        const wl3_hook *h = &queue_hooks[H_INV + e];
        const wl3_cq_schema *s = wl3_cq_schema_of(e);
        const wl3_cq_entry *row = wl3_cq_entry_named(s->name);
        wl3_cq_entry_class expected = wl3_cq_entry_held(e)                 ? WL3_CQ_ENTRY_HOLD
                                      : s->change == WL3_CQ_CHANGE_MOVE  ? WL3_CQ_ENTRY_MOVE
                                      : s->change == WL3_CQ_CHANGE_TAKEN ? WL3_CQ_ENTRY_TAKEN
                                      : s->change == WL3_CQ_CHANGE_GRANT ? WL3_CQ_ENTRY_GRANT
                                                                         : WL3_CQ_ENTRY_CHANGE;
        CHECK(row && h->site.rva == row->rva && !h->site.fixup_count && h->stolen >= 5 && h->stolen <= 10);
        CHECK(row && row->klass == expected);
        CHECK(h->detour == (void *)inv_detours[e]);
    }
    for (int e = 0; e < WL3_CQ_E_HELD; ++e) {
        const wl3_hook *h = &queue_hooks[H_CMD + e];
        char call[80];
        snprintf(call, sizeof(call), "CallCmd%s", wl3_cq_schema_of(e)->name);
        CHECK(h->site.rva == wl3_cq_hooked_calls[e].rva && !strcmp(wl3_cq_hooked_calls[e].name, call));
        CHECK(h->stolen == 5 && !h->site.fixup_count);
    }
    {
        static const struct { DWORD site; int target; } jumps[5] = {{0x95ADE4, WL3_CQ_E_AMBUSH}, {0x95A810, WL3_CQ_E_CROUCH},
                                                                   {0x95A872, WL3_CQ_E_UNCROUCH}, {0xB7EC4B, WL3_CQ_E_RELOAD},
                                                                   {0xBA7F4B, WL3_CQ_E_RELOAD}};
        for (int j = 0; j < 5; ++j) {
            const wl3_hook *h = &queue_hooks[H_JMP + j];
            const wl3_cq_row *row = wl3_cq_row_jumping(jumps[j].site);
            CHECK(h->site.rva == jumps[j].site && h->stolen == 5 && h->site.fixup_count == 1 && h->site.fixups[0].kind == WL3_REL32);
            CHECK(row && row->klass == WL3_CQ_ROW_HOST_UI && !strcmp(row->target, wl3_cq_hooked_calls[jumps[j].target].name));
        }
    }
    CHECK(queue_hooks[H_ADD].site.rva == WL3_CQ_ADD_ACTION_RVA && queue_hooks[H_ADD].stolen == 5 && queue_hooks[H_ADD].detour == (void *)add_action_detour);
    {
        static const struct { DWORD rva; size_t stolen; int gate; } gates[H_COUNT - H_CAN_COMMAND] = {
            {0xBC4E00, 5, WL3_CQ_GID_CAN_COMMAND}, {0x95A2A0, 5, WL3_CQ_GID_CAN_ACTIVATE}, {0xD65930, 5, WL3_CQ_GID_EQUIP_BLOCKED},
            {0xCCC770, 6, WL3_CQ_GID_CLIENT_EQUIP}, {0xCD31F0, 5, WL3_CQ_GID_SWAP}};
        void *const detours[H_COUNT - H_CAN_COMMAND] = {(void *)can_command_detour, (void *)can_activate_detour, (void *)equip_blocked_detour,
                                                        (void *)client_equip_detour, (void *)swap_detour};
        for (int i = 0; i < H_COUNT - H_CAN_COMMAND; ++i) {
            const wl3_hook *h = &queue_hooks[H_CAN_COMMAND + i];
            CHECK(h->site.rva == gates[i].rva && h->stolen == gates[i].stolen && h->detour == detours[i] && !h->site.fixup_count);
            CHECK(wl3_cq_gates[gates[i].gate].rva == gates[i].rva && wl3_cq_gates[gates[i].gate].kind == WL3_CQ_HOOKED);
        }
    }
    CHECK(WL3_COUNT(queue_patches) == 2 && combat_queue.patches == queue_patches && combat_queue.patch_count == 2);
    for (size_t i = 0; i < WL3_COUNT(queue_patches); ++i) {
        const wl3_patch *pt = &queue_patches[i];
        CHECK(pt->kind == WL3_CALL && pt->offset == 12 && pt->length == 5 && pt->callee == (void *)apply_mods_call && pt->site.fixup_count == 2);
        CHECK(pt->site.rva + pt->offset == wl3_cq_gates[WL3_CQ_GID_APPLY_MODS].rows[i].rva && pt->site.expected[pt->offset] == 0xe8);
    }
    CHECK(wl3_cq_gates[WL3_CQ_GID_APPLY_MODS].rva == APPLY_MODS_RVA && wl3_cq_gates[WL3_CQ_GID_APPLY_MODS].kind == WL3_CQ_PATCHED_CALLS);
    scenario = "sites: the dependency chain combat_queue_3p -> combat_queue -> combat_phase";
    CHECK(WL3_COUNT(transport_deps) == 2 && !strcmp(transport_deps[0], "combat_queue") && !strcmp(transport_deps[1], "netmsg_core"));
    CHECK(WL3_COUNT(queue_deps) == 2 && !strcmp(queue_deps[0], "combat_phase"));
    scenario = "sites: each window matches GameAssembly.dll at its RVA, once in the executable sections";
    {
        FILE *f = path ? fopen(path, "rb") : NULL;
        static unsigned char image[0x6000000];
        size_t n = f ? fread(image, 1, sizeof(image), f) : 0;
        uint32_t pe;
        uint16_t count, optional;
        if (f) fclose(f);
        CHECK(n > 0x1000 && n < sizeof(image));
        if (n <= 0x1000) return;
        memcpy(&pe, image + 0x3c, 4);
        memcpy(&count, image + pe + 6, 2);
        memcpy(&optional, image + pe + 20, 2);
        for (size_t k = 0; k < WL3_COUNT(queue_hooks) + WL3_COUNT(queue_patches); ++k) {
            const wl3_site *s = k < WL3_COUNT(queue_hooks) ? &queue_hooks[k].site : &queue_patches[k - WL3_COUNT(queue_hooks)].site;
            unsigned matches = 0;
            size_t at = 0;
            for (uint16_t i = 0; i < count; ++i) {
                const unsigned char *sec = image + pe + 24 + optional + 40u * i;
                uint32_t va, vsize, raw_size, raw, flags;
                memcpy(&vsize, sec + 8, 4);
                memcpy(&va, sec + 12, 4);
                memcpy(&raw_size, sec + 16, 4);
                memcpy(&raw, sec + 20, 4);
                memcpy(&flags, sec + 36, 4);
                if (s->rva >= va && s->rva < va + raw_size) at = raw + s->rva - va;
                if (flags & 0x20000000u)
                    for (size_t p = raw; p + s->length <= raw + (raw_size < vsize ? raw_size : vsize); ++p)
                        if (image[p] == s->expected[0] && !memcmp(image + p, s->expected, s->length)) ++matches;
            }
            CHECK(at && !memcmp(image + at, s->expected, s->length) && matches == 1);
        }
    }
}

static void post(void) {
    reset("post: binds the game's methods and registers the queue with combat_phase", HOST);
    CHECK(callcmd_m[WL3_CQ_E_CONVERSATION] == fm(FM_CALLCMD + WL3_CQ_E_CONVERSATION) && invoke_m[WL3_CQ_E_CONVERSATION] == fm(FM_INVOKE + WL3_CQ_E_CONVERSATION));
    CHECK(reader_ctor_m == fm(FM_READER_CTOR) && can_attack_m == fm(FM_CAN_ATTACK) && print_m == fm(FM_PRINT) && logged("combat_queue ready"));
    CHECK(ui_instance_m == fm(FM_UI_INSTANCE) && show_error_m == fm(FM_SHOW_ERROR) && text_ui_m == fm(FM_TEXT_UI));
    CHECK(invoke_m[WL3_CQ_E_MOD_EQUIPPED] == fm(FM_INVOKE + WL3_CQ_E_MOD_EQUIPPED) && invoke_m[WL3_CQ_E_PATH] == fm(FM_INVOKE + WL3_CQ_E_PATH));
    CHECK(queued_provider == queued_text && queue_ops->defer_end == defer_end && local_player_class == klass(C_LOCAL_PLAYER));
    scenario = "post: the InputManager singleton's field is found once, through InputManager's chain";
    CHECK(input_class == klass(C_INPUT) && input_field == (FieldInfo *)&instance_field && can_command_m == fm(FM_CAN_COMMAND));
    scenario = "post: a method elsewhere leaves the feature off";
    method_moved = true;
    queue_ops = NULL;
    CHECK(queue_post() == 0 && queue_ops == NULL && logged("post_init FAIL"));
    method_moved = false;
    scenario = "post: no class in InputManager's chain declaring the singleton leaves the feature off";
    no_instance_field = true;
    log_used = 0;
    log_text[0] = 0;
    CHECK(queue_post() == 0 && queue_ops == NULL && input_field == NULL && logged("post_init FAIL: binding"));
    no_instance_field = false;
    scenario = "post: the transport registers the verdict, host to client";
    CHECK(transport_post() == 1 && registers == 1 && registered[0].type == WL3_CQ_MESSAGE && registered[0].flags == WL3_NETMSG_HOST_TO_CLIENT &&
          registered[0].fn == receive_verdict);
}

/* With no phase every detour calls its original once with its own arguments, and the queue sends and keeps nothing. */
static void off(void) {
    const char *const names[2] = {"off: no phase in the fight", "off: the feature inactive"};
    for (int mode = 0; mode < 2; ++mode) {
        v3 p = {1, 2, 3}, q = {4, 5, 6};
        fobj *gos;
        reset(names[mode], HOST);
        gos = obj(K_GOS);
        phase_on = mode != 0;
        feature_on = mode == 0;
        for (int e = 0; e < WL3_CQ_E_COUNT; ++e) {
            wire_buf w = args_for(e, a_pc.mob->net, enemy.mob->net);
            fobj *r = reader_over(&w);
            byte_arrays_used = 0;
            inv_detours[e](a_input, r, fm(FM_INVOKE + e));
            CHECK(calls[H_INV + e] == 1 && last[H_INV + e].self == a_input && last[H_INV + e].a == r);
        }
        ret_rva = ATTACK_CLICK_RET;
        cmd_attack_detour(host_input, host_pc.go, enemy.go, true, false, true, false, true, 5, false, true, 9, NULL);
        CHECK(calls[CMD(ATTACK)] == 1 && last[CMD(ATTACK)].a == host_pc.go && last[CMD(ATTACK)].b == enemy.go &&
              last[CMD(ATTACK)].values == ((pack_bools(7, 1, 0, 1, 0, 1, 0, 1) << 40) ^ (5ull << 8) ^ 9));
        cmd_area_attack_detour(host_input, host_pc.go, &p, &q, gos, 1, 1, 0, 0, 2, 1, 0, 4, NULL);
        CHECK(calls[CMD(AREA_ATTACK)] == 1 && last[CMD(AREA_ATTACK)].b == gos);
        cmd_attack_melee_detour(host_input, host_pc.go, enemy.go, 0, 1, 0, 1, 6, 0, 1, 3, NULL);
        cmd_ability_attack_detour(host_input, 77, host_pc.go, enemy.go, true, NULL);
        cmd_ability_attack_item_detour(host_input, 78, host_pc.go, enemy.go, false, 4, NULL);
        cmd_ability_area_detour(host_input, 79, host_pc.go, &p, &q, gos, NULL);
        cmd_ability_area_throw_detour(host_input, 80, host_pc.go, &p, &q, 0.5f, gos, NULL);
        cmd_ability_melee_detour(host_input, 81, host_pc.go, enemy.go, NULL);
        cmd_interact_detour(host_input, host_pc.go, enemy.go, 2, &p, 6, NULL);
        cmd_conversation_detour(host_input, host_pc.go, enemy.go, NULL);
        cmd_reload_detour(host_input, host_pc.go, NULL);
        cmd_crouch_detour(host_input, host_pc.go, NULL);
        cmd_uncrouch_detour(host_input, host_pc.go, NULL);
        cmd_ambush_detour(host_input, host_pc.go, NULL);
        CHECK(last[CMD(ABILITY_ATTACK)].values == (77ull << 1 | 1) && last[CMD(ABILITY_ATTACK_ITEM)].values == (78ull << 8 ^ 4ull << 1));
        CHECK(last[CMD(ABILITY_AREA_THROW)].values == (80ull ^ 50ull << 32 ^ 30ull << 48) && last[CMD(INTERACT)].values == (2ull << 32 ^ 6 ^ 10ull << 48));
        jmp_overwatch_detour(host_input, host_pc.go, NULL);
        jmp_crouch_detour(host_input, host_pc.go, NULL);
        jmp_uncrouch_detour(host_input, host_pc.go, NULL);
        jmp_reload_end_turn_detour(host_input, host_pc.go, NULL);
        jmp_reload_hud_detour(host_input, host_pc.go, NULL);
        add_action_detour(host_pc.aib, action(A_ATTACK), NULL);
        add_action_detour(enemy.aib, action(A_ATTACK), NULL);
        {
            fobj *done = obj(K_DELEGATE);
            CHECK(can_command_detour(input_manager, host_pc.mob, NULL) && can_activate_detour(NULL));
            CHECK(!equip_blocked_detour(NULL, host_pc.mob, false, false, true, false, NULL) && errors == 0);
            CHECK(client_equip_detour(equipment_of(&host_pc), NULL, 1, false, false, NULL) && applying == 0);
            swap_detour(equipment_of(&host_pc), done, NULL);
            apply_mods_call(mod_window_for(&host_pc), NULL);
            CHECK(delegate_calls == 0 && mods_applied == 1);
        }
        /* a tail jump runs its target's original (the entry's trampoline), never its own */
        for (int h = 0; h < H_COUNT; ++h) {
            int expected = h == H_ADD ? 2 : h >= H_JMP && h < H_ADD ? 0 : 1;
            if (h == CMD(AMBUSH) || h == CMD(CROUCH) || h == CMD(UNCROUCH)) expected = 2;
            if (h == CMD(RELOAD)) expected = 3;
            CHECK(calls[h] == expected);
        }
        CHECK(sent_count == 0 && printed == 0 && idle_now() && fights[0].zone == 0 && alive_misuse == 0 && can_command_calls == 0);
        CHECK(handles_live == 0);
    }
}

static void guest_runs_at_once(void) {
    fobj *act;
    const frame_sent *v;
    reset("guest runs at once: an idle queue runs A's attack once the host's CanCommandPC says its character is free, and A hears it started with its count", HOST);
    CHECK(guest_sends(WL3_CQ_E_ATTACK, a_input, &a_pc, &enemy));
    v = last_to(a_conn);
    CHECK(sent_to(a_conn) == 1 && v->ok && v->v.kind == WL3_CQ_V_STARTED && v->v.character == 21 && v->v.count == 1 && v->v.zone == 41 && v->v.phase == 7);
    CHECK(!idle_now() && sent_to(b_conn) == 0 && can_command_calls == 1 && can_command_ok && logged("runs now"));
    scenario = "guest runs at once: the RPC's action confirms it; it finishes once the action leaves the list";
    act = rpc_adds(&a_pc, A_ATTACK);
    CHECK(fights[0].q.rec[0].state == WL3_CQ_CONFIRMED && fights[0].q.holds == 0);
    tick_now();
    CHECK(!idle_now());
    action_ends(&a_pc, act);
    tick_now();
    CHECK(idle_now() && logged("finished actions"));
    scenario = "guest runs at once: the next command of A's counts as 2";
    CHECK(guest_sends(WL3_CQ_E_RELOAD, a_input, &a_pc, NULL) && last_to(a_conn)->v.count == 2 && last_to(a_conn)->v.klass == WL3_CQ_RELOAD);
    CHECK(alive_misuse == 0);
}

/* A guest's command that would run at once is re-checked first on the host's copy, as a release re-checks one. */
static void arrival_rechecks(void) {
    unsigned char wire[WL3_CQ_WIRE_SIZE];
    wl3_cq_verdict v;
    reset("arrival: A's attack at the host copy's short AP drops on arrival as no-ap; A hears dropped for its count and nothing runs", HOST);
    F(int, a_pc.mob, MOB_AP) = 5;
    a_pc.mob->attack_ap = 7;
    CHECK(!guest_sends(WL3_CQ_E_ATTACK, a_input, &a_pc, &enemy));
    CHECK(sent_to(a_conn) == 1 && last_to(a_conn)->v.kind == WL3_CQ_V_DROPPED && last_to(a_conn)->v.reason == WL3_CQ_G_NO_AP &&
          last_to(a_conn)->v.count == 1 && last_to(a_conn)->v.character == 21 && last_to(a_conn)->v.ap == 5);
    CHECK(attack_ap_args_ok && can_attack_calls == 0 && idle_now() && fights[0].dropped == 1 && handles_live == 0);
    CHECK(logged("guest attack of net=21 (faction 1, count 1) dropped at its re-check on arrival: no-ap (host AP 5, cost 7)") && !logged("runs now"));
    scenario = "arrival: A's next attack, with the AP for it, runs at once after the game's own test, its AP in the line";
    F(int, a_pc.mob, MOB_AP) = 8;
    a_pc.mob->attack_ap = 4;
    CHECK(guest_sends(WL3_CQ_E_ATTACK, a_input, &a_pc, &enemy) && last_to(a_conn)->v.kind == WL3_CQ_V_STARTED && last_to(a_conn)->v.count == 2);
    CHECK(can_attack_calls == 1 && can_attack_target == enemy.mob && logged("(faction 1, count 2) runs now (host AP 8, cost 4)"));

    reset("arrival: B's free attack runs at the host copy's 0 AP: Pc's override of the cost (asked virtually) answers 0", HOST);
    F(int, b_pc.mob, MOB_AP) = 0;
    b_pc.mob->attack_ap = 7; /* Mob.GetActionPointsToAttack's full cost */
    b_pc.mob->free_attack = true;
    CHECK(guest_sends(WL3_CQ_E_ATTACK, b_input, &b_pc, &enemy) && last_to(b_conn)->v.kind == WL3_CQ_V_STARTED);
    CHECK(logged("runs now (host AP 0, cost 0)"));
    reset("arrival: without the free attack the same attack at 0 AP drops at the full cost", HOST);
    F(int, b_pc.mob, MOB_AP) = 0;
    b_pc.mob->attack_ap = 7;
    CHECK(!guest_sends(WL3_CQ_E_ATTACK, b_input, &b_pc, &enemy) && last_to(b_conn)->v.reason == WL3_CQ_G_NO_AP);
    CHECK(logged("dropped at its re-check on arrival: no-ap (host AP 0, cost 7)"));

    reset("arrival: a crouch below its 2 AP drops as no-ap; at 2 it runs", HOST);
    F(int, a_pc.mob, MOB_AP) = 1;
    CHECK(!guest_sends(WL3_CQ_E_CROUCH, a_input, &a_pc, NULL) && last_to(a_conn)->v.reason == WL3_CQ_G_NO_AP &&
          last_to(a_conn)->v.klass == WL3_CQ_CROUCH);
    CHECK(logged("guest crouch of net=21 (faction 1, count 1) dropped at its re-check on arrival: no-ap (host AP 1, cost 2)"));
    F(int, a_pc.mob, MOB_AP) = 2;
    CHECK(guest_sends(WL3_CQ_E_CROUCH, a_input, &a_pc, NULL) && last_to(a_conn)->v.kind == WL3_CQ_V_STARTED &&
          logged("(faction 1, count 2) runs now (host AP 2, cost 2)"));
    reset("arrival: an uncrouch costs nothing (AIAction_Stand), so it runs at 0 AP", HOST);
    F(int, a_pc.mob, MOB_AP) = 0;
    CHECK(guest_sends(WL3_CQ_E_UNCROUCH, a_input, &a_pc, NULL) && last_to(a_conn)->v.kind == WL3_CQ_V_STARTED &&
          logged("runs now (host AP 0, cost 0)"));
    reset("arrival: an Ambush below Mob.GetActionPointsToAmbush's cost (asked with no arguments) drops as no-ap; at it, it runs", HOST);
    F(int, a_pc.mob, MOB_AP) = 3;
    a_pc.mob->ambush_ap = 4;
    ambush_ap_calls = 0;
    CHECK(!guest_sends(WL3_CQ_E_AMBUSH, a_input, &a_pc, NULL) && last_to(a_conn)->v.reason == WL3_CQ_G_NO_AP &&
          last_to(a_conn)->v.klass == WL3_CQ_AMBUSH && ambush_ap_calls == 1);
    CHECK(logged("guest ambush of net=21 (faction 1, count 1) dropped at its re-check on arrival: no-ap (host AP 3, cost 4)"));
    F(int, a_pc.mob, MOB_AP) = 4;
    CHECK(guest_sends(WL3_CQ_E_AMBUSH, a_input, &a_pc, NULL) && last_to(a_conn)->v.kind == WL3_CQ_V_STARTED &&
          logged("(faction 1, count 2) runs now (host AP 4, cost 4)") && ambush_ap_calls == 2);

    reset("arrival: a reload at 0 AP on the host's copy drops as no-ap", HOST);
    F(int, a_pc.mob, MOB_AP) = 0;
    a_pc.mob->reload_ap = 4;
    CHECK(!guest_sends(WL3_CQ_E_RELOAD, a_input, &a_pc, NULL) && last_to(a_conn)->v.kind == WL3_CQ_V_DROPPED &&
          last_to(a_conn)->v.reason == WL3_CQ_G_NO_AP && last_to(a_conn)->v.klass == WL3_CQ_RELOAD);
    CHECK(logged("dropped at its re-check on arrival: no-ap (host AP 0, cost 4)") && idle_now());

    reset("arrival: the game's own refusal on the host's copy drops it with the game's reason", HOST);
    a_pc.mob->attack_reason = WL3_CQ_G_OUT_OF_SIGHT;
    CHECK(!guest_sends(WL3_CQ_E_ATTACK, a_input, &a_pc, &enemy) && last_to(a_conn)->v.reason == WL3_CQ_G_OUT_OF_SIGHT && can_attack_calls == 1);
    scenario = "arrival: a target that is down on the host's copy drops as gone, before the game's test";
    a_pc.mob->attack_reason = 0;
    can_attack_calls = 0;
    F(unsigned char, enemy.mob, MOB_STATE) = 3;
    CHECK(!guest_sends(WL3_CQ_E_ATTACK, a_input, &a_pc, &enemy) && last_to(a_conn)->v.reason == WL3_CQ_R_GONE && can_attack_calls == 0);

    reset("arrival: the host's own click at short AP isn't re-checked at once: its UI asked the same copy", HOST);
    F(int, host_pc.mob, MOB_AP) = 0;
    host_pc.mob->attack_ap = 7;
    CHECK(host_clicks_attack(&host_pc, &enemy) && can_attack_calls == 0 && !logged("on arrival") && !logged("host AP"));

    reset("arrival: the issuing guest hears the drop as any dropped verdict: its open count answered, the reason logged and shown", GUEST_A);
    ret_rva = ATTACK_CLICK_RET;
    cmd_attack_detour(a_input, a_pc.go, enemy.go, 0, 0, 0, 0, 0, 0, 0, 0, 0, NULL);
    CHECK(wl3_cq_block_open(&blocks, 21) == 1 && !can_command_detour(input_manager, a_pc.mob, NULL));
    memset(&v, 0, sizeof(v));
    v.kind = WL3_CQ_V_DROPPED;
    v.zone = 41;
    v.phase = 7;
    v.character = 21;
    v.count = 1;
    v.klass = WL3_CQ_ATTACK;
    v.reason = WL3_CQ_G_NO_AP;
    v.ap = 5;
    CHECK(wl3_cq_encode(wire, &v));
    receive_verdict(NULL, wire, sizeof(wire));
    CHECK(wl3_cq_block_open(&blocks, 21) == 0 && can_command_detour(input_manager, a_pc.mob, NULL) && sounds == 1);
    CHECK(logged("the host dropped net=21's attack (count 1, answered): no-ap (zone 41, phase 7, host AP 5)") &&
          printed_over(&a_pc, "Action cancelled: game reason 4"));
}

static void queued_and_replayed(void) {
    fobj *act;
    const frame_sent *v;
    wire_buf expected;
    reset("queued: B's attack while A's runs is kept, and B hears it's queued behind A's character", HOST);
    act = a_attack_running();
    CHECK(!guest_sends(WL3_CQ_E_ATTACK, b_input, &b_pc, &enemy));
    v = last_to(b_conn);
    CHECK(v && v->v.kind == WL3_CQ_V_QUEUED && v->v.behind == 21 && v->v.place == 1 && v->v.count == 1 && v->v.character == 31);
    scenario = "queued: the host's click behind it is kept too";
    CHECK(!host_clicks_attack(&host_pc, &enemy));
    CHECK(fights[0].q.count == 3 && sent_to(host_conn) == 0);
    scenario = "queued: no free test while a command runs; nothing starts while A's action is listed";
    tick_now();
    CHECK(calls[INV(ATTACK)] == 1 && replays == 0 && can_command_calls == 1);
    scenario = "queued: once it has left, B's is re-checked with the game's predicate and replayed through its entry, its bytes intact";
    action_ends(&a_pc, act);
    tick_now();
    expected = args_for(WL3_CQ_E_ATTACK, 31, 91);
    CHECK(replays == 1 && calls[INV(ATTACK)] == 2 && last[INV(ATTACK)].self == b_input && fights[0].started == 1);
    CHECK(last[INV(ATTACK)].length == expected.n && !memcmp(last[INV(ATTACK)].bytes, expected.b, expected.n));
    CHECK(can_command_calls == 2 && can_attack_calls == 1 && can_attack_target == enemy.mob && can_attack_args_ok);
    v = last_to(b_conn);
    CHECK(v->v.kind == WL3_CQ_V_STARTED && v->v.count == 1 && logged("released after"));
    scenario = "queued: the host's click starts after B's, replayed through CallCmdAttack with its own arguments";
    act = rpc_adds(&b_pc, A_ATTACK);
    action_ends(&b_pc, act);
    tick_now();
    CHECK(calls[CMD(ATTACK)] == 1 && last[CMD(ATTACK)].self == host_input && last[CMD(ATTACK)].a == host_pc.go && last[CMD(ATTACK)].b == enemy.go &&
          last[CMD(ATTACK)].values == ((pack_bools(7, 0, 0, 1, 0, 0, 0, 0) << 40) ^ (3ull << 8) ^ 0x55));
    CHECK(fights[0].started == 2);
    scenario = "queued: with nothing left the queue is idle and its handles are freed";
    act = rpc_adds(&host_pc, A_ATTACK);
    action_ends(&host_pc, act);
    tick_now();
    CHECK(idle_now() && handles_live == 0 && alive_misuse == 0);
}

static void resend(void) {
    fobj *act;
    reset("resend: a queued guest hears again when its place or what it waits behind changes", HOST);
    act = a_attack_running();
    host_clicks_attack(&host_pc, &enemy);
    guest_sends(WL3_CQ_E_ATTACK, b_input, &b_pc, &enemy);
    CHECK(last_to(b_conn)->v.kind == WL3_CQ_V_QUEUED && last_to(b_conn)->v.place == 2 && last_to(b_conn)->v.behind == 21);
    tick_now();
    CHECK(sent_to(b_conn) == 1);
    action_ends(&a_pc, act);
    tick_now();
    CHECK(sent_to(b_conn) == 2 && last_to(b_conn)->v.kind == WL3_CQ_V_QUEUED && last_to(b_conn)->v.place == 1 && last_to(b_conn)->v.behind == 11);
    tick_now();
    CHECK(sent_to(b_conn) == 2);
}

static void free_test(void) {
    fobj *act;
    reset("free: a guest's command for a character the host's CanCommandPC calls busy is queued (busy); a free one behind it starts first", HOST);
    a_pc.mob->free_to_act = false;
    CHECK(!guest_sends(WL3_CQ_E_ATTACK, a_input, &a_pc, &enemy) && logged("queued (busy)") && can_command_calls == 1 && can_command_ok);
    CHECK(last_to(a_conn)->v.kind == WL3_CQ_V_QUEUED && last_to(a_conn)->v.place == 1 && last_to(a_conn)->v.behind == 0);
    scenario = "free: with a command queued nothing can run at once, so B's isn't asked about";
    CHECK(!guest_sends(WL3_CQ_E_ATTACK, b_input, &b_pc, &enemy) && can_command_calls == 1);
    scenario = "free: the tick passes over A's busy character and starts B's; A hears it now waits behind B's character";
    tick_now();
    CHECK(calls[INV(ATTACK)] == 1 && last[INV(ATTACK)].self == b_input && last_to(b_conn)->v.kind == WL3_CQ_V_STARTED && can_command_calls == 3);
    CHECK(last_to(a_conn)->v.kind == WL3_CQ_V_QUEUED && last_to(a_conn)->v.behind == 31 && last_to(a_conn)->v.place == 1);
    scenario = "free: A's starts once B's is done and its character is free";
    act = rpc_adds(&b_pc, A_ATTACK);
    action_ends(&b_pc, act);
    tick_now();
    CHECK(calls[INV(ATTACK)] == 1);
    a_pc.mob->free_to_act = true;
    tick_now();
    CHECK(calls[INV(ATTACK)] == 2 && last[INV(ATTACK)].self == a_input && last_to(a_conn)->v.kind == WL3_CQ_V_STARTED);

    reset("free: the Kodiak (a Car, which is a Pc) is asked through CanCommandPC: busy, its command is queued (busy)", HOST);
    a_car.mob->free_to_act = false;
    CHECK(!guest_sends(WL3_CQ_E_ATTACK, a_input, &a_car, &enemy) && logged("queued (busy)") && can_command_calls == 1 && can_command_ok);
    scenario = "free: once CanCommandPC says the Kodiak is free its command starts";
    tick_now();
    CHECK(calls[INV(ATTACK)] == 0);
    a_car.mob->free_to_act = true;
    tick_now();
    CHECK(calls[INV(ATTACK)] == 1 && last[INV(ATTACK)].self == a_input && last_to(a_conn)->v.kind == WL3_CQ_V_STARTED && can_command_calls == 3);

    reset("free: a character that isn't a Pc is free by its action state, without CanCommandPC: idle, its command runs now", HOST);
    CHECK(guest_sends(WL3_CQ_E_ATTACK, a_input, &a_other, &enemy) && can_command_calls == 0);
    act = rpc_adds(&a_other, A_ATTACK);
    action_ends(&a_other, act);
    tick_now();
    CHECK(idle_now());
    scenario = "free: one that isn't a Pc and is acting (state 1) is busy, so its command waits until it is idle";
    F(int, a_other.mob, MOB_ACTION_STATE) = 1;
    CHECK(!guest_sends(WL3_CQ_E_RELOAD, a_input, &a_other, NULL) && logged("queued (busy)"));
    tick_now();
    CHECK(calls[INV(RELOAD)] == 0);
    F(int, a_other.mob, MOB_ACTION_STATE) = 2;
    tick_now();
    CHECK(calls[INV(RELOAD)] == 1 && can_command_calls == 0);
    scenario = "free: one that isn't a Pc and is ambushing (state 4) is free";
    act = rpc_adds(&a_other, A_OTHER);
    action_ends(&a_other, act);
    tick_now();
    F(int, a_other.mob, MOB_ACTION_STATE) = WL3_CQ_AMBUSH_STATE;
    CHECK(idle_now() && guest_sends(WL3_CQ_E_ATTACK, a_input, &a_other, &enemy) && can_command_calls == 0);

    reset("free: with no InputManager instance a Pc falls back to its action state", HOST);
    no_input_instance = true;
    a_pc.mob->free_to_act = false;
    F(int, a_pc.mob, MOB_ACTION_STATE) = 1;
    CHECK(!guest_sends(WL3_CQ_E_ATTACK, a_input, &a_pc, &enemy) && logged("queued (busy)") && can_command_calls == 0);
    F(int, a_pc.mob, MOB_ACTION_STATE) = 2;
    tick_now();
    CHECK(calls[INV(ATTACK)] == 1 && can_command_calls == 0);

    reset("free: a down character's command at an idle queue is refused as down, and CanCommandPC isn't asked", HOST);
    F(unsigned char, a_pc.mob, MOB_STATE) = 2;
    CHECK(!guest_sends(WL3_CQ_E_ATTACK, a_input, &a_pc, &enemy) && last_to(a_conn)->v.reason == WL3_CQ_R_DOWN && can_command_calls == 0);

    reset("free: a CanCommandPC that throws counts as not free; the tick still applies every effect, and the record stays queued", HOST);
    act = a_attack_running();
    guest_sends(WL3_CQ_E_ATTACK, a_input, &a_pc2, &enemy);
    guest_sends(WL3_CQ_E_ATTACK, b_input, &b_pc, &enemy);
    can_command_throws = true;
    F(unsigned char, a_pc2.mob, MOB_STATE) = 2;
    action_ends(&a_pc, act);
    tick_now();
    CHECK(logged("finished actions") && logged("dropped while queued: down") && last_to(a_conn)->v.kind == WL3_CQ_V_DROPPED && last_to(a_conn)->v.character == 22);
    CHECK(fights[0].q.count == 1 && fights[0].q.rec[0].character == 31 && fights[0].q.rec[0].state == WL3_CQ_QUEUED && calls[INV(ATTACK)] == 1);
    CHECK(last_to(b_conn)->v.kind == WL3_CQ_V_QUEUED && last_to(b_conn)->v.behind == 0 && last_to(b_conn)->v.place == 1 && can_command_calls == 2);
    CHECK(handles_live == 3);
    scenario = "free: the throw is logged once for the record, naming its character, however many ticks ask";
    tick_now();
    tick_now();
    CHECK(can_command_calls == 4 && logged_count("CanCommandPC threw") == 1 && logged("CanCommandPC threw for net=31's queued attack"));
    CHECK(logged_count("ui managed invocation failed") == 0);
    scenario = "free: once CanCommandPC answers again the record starts";
    can_command_throws = false;
    tick_now();
    CHECK(calls[INV(ATTACK)] == 2 && last[INV(ATTACK)].self == b_input && last_to(b_conn)->v.kind == WL3_CQ_V_STARTED);

    reset("free: a throw at admission is logged with the command's admission, and not again by the ticks while it waits", HOST);
    can_command_throws = true;
    CHECK(!guest_sends(WL3_CQ_E_ATTACK, a_input, &a_pc, &enemy) && logged("attack of net=21 (faction 1, count 1) queued (busy: CanCommandPC threw)"));
    tick_now();
    tick_now();
    CHECK(can_command_calls == 3 && logged_count("CanCommandPC threw") == 1 && logged_count("ui managed invocation failed") == 0);
    can_command_throws = false;
    tick_now();
    CHECK(calls[INV(ATTACK)] == 1 && last_to(a_conn)->v.kind == WL3_CQ_V_STARTED);
}

static void drops(void) {
    fobj *act;
    reset("drops: a queued attack whose target died drops as gone, and the guest hears why", HOST);
    host_clicks_attack(&host_pc, &enemy);
    act = rpc_adds(&host_pc, A_ATTACK);
    guest_sends(WL3_CQ_E_ATTACK, a_input, &a_pc, &enemy);
    F(unsigned char, enemy.mob, MOB_STATE) = 3;
    action_ends(&host_pc, act);
    tick_now();
    CHECK(last_to(a_conn)->v.kind == WL3_CQ_V_DROPPED && last_to(a_conn)->v.reason == WL3_CQ_R_GONE && calls[INV(ATTACK)] == 0);
    CHECK(idle_now() && logged("dropped at its re-check: gone"));

    reset("drops: a guest's target despawned while queued drops as gone", HOST);
    act = a_attack_running();
    guest_sends(WL3_CQ_E_ATTACK, b_input, &b_pc, &enemy);
    enemy.go->alive = false;
    action_ends(&a_pc, act);
    tick_now();
    CHECK(last_to(b_conn)->v.kind == WL3_CQ_V_DROPPED && last_to(b_conn)->v.reason == WL3_CQ_R_GONE && calls[INV(ATTACK)] == 1 && can_attack_calls == 0);

    reset("drops: the host's click whose target GameObject was destroyed while queued drops as gone, shown over its character", HOST);
    act = a_attack_running();
    host_clicks_attack(&host_pc, &enemy);
    enemy.go->alive = false;
    action_ends(&a_pc, act);
    tick_now();
    CHECK(calls[CMD(ATTACK)] == 0 && printed_over(&host_pc, "Action cancelled: target is gone") && can_attack_calls == 0 && idle_now());

    reset("drops: a queued character that goes down drops while queued, beside the running command", HOST);
    act = a_attack_running();
    guest_sends(WL3_CQ_E_ATTACK, b_input, &b_pc, &enemy);
    F(unsigned char, b_pc.mob, MOB_STATE) = 2;
    tick_now();
    CHECK(last_to(b_conn)->v.kind == WL3_CQ_V_DROPPED && last_to(b_conn)->v.reason == WL3_CQ_R_DOWN && logged("dropped while queued: down"));
    CHECK(fights[0].q.count == 1 && wl3_cq_running(&fights[0].q) == 0);

    reset("drops: a queued character a merge moved into another fight drops while queued as gone", HOST);
    act = a_attack_running();
    guest_sends(WL3_CQ_E_ATTACK, b_input, &b_pc, &enemy);
    F(void *, b_pc.mob, MOB_ZONE) = other_zone;
    tick_now();
    CHECK(last_to(b_conn)->v.kind == WL3_CQ_V_DROPPED && last_to(b_conn)->v.reason == WL3_CQ_R_GONE && logged("dropped while queued: gone"));

    reset("drops: when the first queued command fails its re-check the next one starts in the same tick", HOST);
    act = a_attack_running();
    guest_sends(WL3_CQ_E_ATTACK, b_input, &b_pc, &enemy);
    ret_rva = 0xBD4820u + 5u;
    cmd_reload_detour(host_input, host_pc.go, NULL);
    F(unsigned char, enemy.mob, MOB_STATE) = 3;
    action_ends(&a_pc, act);
    tick_now();
    CHECK(last_to(b_conn)->v.reason == WL3_CQ_R_GONE && calls[CMD(RELOAD)] == 1);

    reset("drops: a guest whose input object is gone by its turn loses its command quietly", HOST);
    act = a_attack_running();
    guest_sends(WL3_CQ_E_ATTACK, b_input, &b_pc, &enemy);
    b_input->alive = false;
    action_ends(&a_pc, act);
    {
        int before = sent_to(b_conn);
        tick_now();
        CHECK(sent_to(b_conn) == before && calls[INV(ATTACK)] == 1 && logged("dropped at its re-check: left") && idle_now());
    }

    reset("drops: the game's own refusal at the re-check carries its reason; the host's queued click shows the game's text", HOST);
    act = a_attack_running();
    host_clicks_attack(&host_pc, &enemy);
    host_pc.mob->attack_reason = 3;
    action_ends(&a_pc, act);
    tick_now();
    CHECK(calls[CMD(ATTACK)] == 0 && printed_over(&host_pc, "Action cancelled: game reason 3") && sounds == 1);

    reset("drops: a queued melee attack out of reach still runs when the game says it can walk there", HOST);
    act = a_attack_running();
    guest_sends(WL3_CQ_E_ATTACK_MELEE, b_input, &b_pc, &enemy);
    b_pc.mob->attack_reason = 2;
    b_pc.mob->can_move_attack = true;
    action_ends(&a_pc, act);
    tick_now();
    CHECK(calls[INV(ATTACK_MELEE)] == 1 && last_to(b_conn)->v.kind == WL3_CQ_V_STARTED);

    reset("drops: a queued reload without the AP for it drops as not enough AP, the AP and cost it was judged on in its line", HOST);
    act = a_attack_running();
    guest_sends(WL3_CQ_E_RELOAD, b_input, &b_pc, NULL);
    b_pc.mob->reload_ap = 11;
    action_ends(&a_pc, act);
    tick_now();
    CHECK(calls[INV(RELOAD)] == 0 && last_to(b_conn)->v.kind == WL3_CQ_V_DROPPED && last_to(b_conn)->v.reason == WL3_CQ_G_NO_AP &&
          logged("guest reload of net=31 (faction 232, count 1) dropped at its re-check: no-ap (host AP 10, cost 11)"));
    reset("drops: a queued crouch and Ambush are re-checked against their AP at release too", HOST);
    act = a_attack_running();
    guest_sends(WL3_CQ_E_CROUCH, b_input, &b_pc, NULL);
    F(int, b_pc.mob, MOB_AP) = 1;
    action_ends(&a_pc, act);
    tick_now();
    CHECK(calls[INV(CROUCH)] == 0 && last_to(b_conn)->v.reason == WL3_CQ_G_NO_AP && logged("dropped at its re-check: no-ap (host AP 1, cost 2)"));
    act = a_attack_running();
    guest_sends(WL3_CQ_E_AMBUSH, b_input, &b_pc, NULL);
    b_pc.mob->ambush_ap = 3;
    action_ends(&a_pc, act);
    tick_now();
    CHECK(calls[INV(AMBUSH)] == 0 && last_to(b_conn)->v.reason == WL3_CQ_G_NO_AP && logged("dropped at its re-check: no-ap (host AP 1, cost 3)"));

    reset("drops: a replay that throws drops as could not start, and isn't counted as started", HOST);
    act = a_attack_running();
    guest_sends(WL3_CQ_E_CROUCH, b_input, &b_pc, NULL);
    throw_replay = true;
    action_ends(&a_pc, act);
    tick_now();
    CHECK(replays == 1 && last_to(b_conn)->v.kind == WL3_CQ_V_DROPPED && last_to(b_conn)->v.reason == WL3_CQ_R_REPLAY && idle_now());
    CHECK(logged("dropped when it was run: replay-failed") && fights[0].started == 0 && fights[0].dropped == 1);

    reset("drops: when a replay throws, the next queued command starts in the same tick", HOST);
    act = a_attack_running();
    guest_sends(WL3_CQ_E_CROUCH, b_input, &b_pc, NULL);
    ret_rva = 0xBD4820u + 5u;
    cmd_reload_detour(host_input, host_pc.go, NULL);
    throws_left = 1;
    action_ends(&a_pc, act);
    tick_now();
    CHECK(replays == 2 && last_to(b_conn)->v.reason == WL3_CQ_R_REPLAY && calls[CMD(RELOAD)] == 1 && fights[0].started == 1);

    reset("drops: after a replay throws, no queued guest hears that it waits behind the dropped command's character", HOST);
    act = a_attack_running();
    guest_sends(WL3_CQ_E_CROUCH, b_input, &b_pc, NULL);
    guest_sends(WL3_CQ_E_ATTACK, a_input, &a_pc2, &enemy);
    CHECK(last_to(a_conn)->v.kind == WL3_CQ_V_QUEUED && last_to(a_conn)->v.place == 2);
    throws_left = 1;
    action_ends(&a_pc, act);
    tick_now();
    CHECK(last_to(b_conn)->v.reason == WL3_CQ_R_REPLAY && last_to(a_conn)->v.kind == WL3_CQ_V_STARTED && last_to(a_conn)->v.character == 22);
    CHECK(!named_behind(a_conn, 31));

    reset("drops: a start whose replay throws, put first among its tick's effects, leaves the others applied and only the queued verdicts skipped", HOST);
    act = a_attack_running();
    guest_sends(WL3_CQ_E_CROUCH, b_input, &b_pc, NULL);
    guest_sends(WL3_CQ_E_ATTACK, a_input, &a_pc2, &enemy);
    throws_left = 1;
    action_ends(&a_pc, act);
    ++frame;
    {
        const wl3_cq_facts facts = {&fights[0], queued_reason, observe_running, hold_listed, record_free, record_recheck, member_still_acting};
        static wl3_cq_effects fx;
        wl3_cq_effect first;
        unsigned at = 0;
        wl3_cq_tick(&fights[0].q, &phase, game_ms, frame_now(), &facts, &fx);
        while (at < fx.n && fx.fx[at].kind != WL3_CQ_FX_START) ++at;
        CHECK(at > 0 && at < fx.n && fx.fx[0].kind == WL3_CQ_FX_FINISH && fx.fx[fx.n - 1].kind == WL3_CQ_FX_QUEUED);
        if (at > 0 && at < fx.n) {
            first = fx.fx[0];
            fx.fx[0] = fx.fx[at];
            fx.fx[at] = first;
        }
        CHECK(apply(&fights[0], &fx) && logged("finished actions") && last_to(b_conn)->v.reason == WL3_CQ_R_REPLAY && !named_behind(a_conn, 31));
    }
    tick_now();
    CHECK(last_to(a_conn)->v.kind == WL3_CQ_V_STARTED && last_to(a_conn)->v.character == 22);

    reset("drops: the host's queued interact whose object was destroyed drops as gone", HOST);
    act = a_attack_running();
    {
        v3 at = {1, 2, 3};
        ret_rva = 0xBCF4DFu + 5u;
        cmd_interact_detour(host_input, host_pc.go, barrel, 2, &at, 6, NULL);
    }
    barrel->alive = false;
    action_ends(&a_pc, act);
    tick_now();
    CHECK(calls[CMD(INTERACT)] == 0 && fights[0].q.count == 0 && printed_over(&host_pc, "Action cancelled: target is gone"));

    reset("drops: a member that ends its turn loses its queued commands (turn ended); a guest who left loses its quietly", HOST);
    act = a_attack_running();
    guest_sends(WL3_CQ_E_ATTACK, b_input, &b_pc, &enemy);
    host_clicks_attack(&host_pc, &enemy);
    wl3_phase_mark_ended(&phase, HOST, WL3_PHASE_BY_COMMAND);
    present[GUEST_B] = false;
    {
        int before = sent_to(b_conn);
        tick_now();
        CHECK(sent_to(b_conn) == before && printed_over(&host_pc, "Action cancelled: turn ended") && fights[0].q.count == 1);
        CHECK(logged("dropped while queued: left") && logged("dropped while queued: ended"));
    }
    scenario = "drops: the running command still finishes, and only then is the fight idle";
    CHECK(!idle_now());
    action_ends(&a_pc, act);
    tick_now();
    CHECK(idle_now());

    reset("drops: the phase's end drops what's queued (fight ended) and forgets the fight", HOST);
    guest_sends(WL3_CQ_E_ATTACK, a_input, &a_pc, &enemy);
    rpc_adds(&a_pc, A_ATTACK);
    guest_sends(WL3_CQ_E_ATTACK, b_input, &b_pc, &enemy);
    phase_on = false;
    tick_now();
    CHECK(last_to(b_conn)->v.kind == WL3_CQ_V_DROPPED && last_to(b_conn)->v.reason == WL3_CQ_R_FIGHT_ENDED && fights[0].zone == 0 && handles_live == 0);
    CHECK(logged("zone 41 phase 7: 1 queued") && logged("dropped with the phase: fight-ended"));
}

static void targets(void) {
    fobj *act;
    reset("targets: a guest's queued shot at a barrel (a Targetable that isn't a Mob) is re-checked against the barrel", HOST);
    act = a_attack_running();
    CHECK(!guest_sends_at(WL3_CQ_E_ATTACK, b_input, &b_pc, barrel->net));
    action_ends(&a_pc, act);
    tick_now();
    CHECK(calls[INV(ATTACK)] == 2 && last[INV(ATTACK)].self == b_input && can_attack_calls == 1 && can_attack_target == barrel->targetable && can_attack_args_ok);

    reset("targets: the host's queued shot at a destructible door likewise", HOST);
    act = a_attack_running();
    CHECK(!host_clicks_attack_at(&host_pc, barrel));
    action_ends(&a_pc, act);
    tick_now();
    CHECK(calls[CMD(ATTACK)] == 1 && last[CMD(ATTACK)].b == barrel && can_attack_calls == 1 && can_attack_target == barrel->targetable && can_attack_args_ok);

    reset("targets: the game's refusal of a shot at a barrel carries its reason", HOST);
    act = a_attack_running();
    guest_sends_at(WL3_CQ_E_ATTACK, b_input, &b_pc, barrel->net);
    b_pc.mob->attack_reason = WL3_CQ_G_OUT_OF_SIGHT;
    action_ends(&a_pc, act);
    tick_now();
    CHECK(calls[INV(ATTACK)] == 1 && last_to(b_conn)->v.kind == WL3_CQ_V_DROPPED && last_to(b_conn)->v.reason == WL3_CQ_G_OUT_OF_SIGHT);

    reset("targets: a target with no Targetable left drops as gone", HOST);
    act = a_attack_running();
    host_clicks_attack_at(&host_pc, bare);
    action_ends(&a_pc, act);
    tick_now();
    CHECK(calls[CMD(ATTACK)] == 0 && can_attack_calls == 0 && printed_over(&host_pc, "Action cancelled: target is gone"));
}

static void refusals(void) {
    fobj *act;
    reset("refusals: a second command for a character with one queued or running is refused as busy", HOST);
    act = a_attack_running();
    CHECK(!guest_sends(WL3_CQ_E_RELOAD, a_input, &a_pc, NULL));
    CHECK(last_to(a_conn)->v.kind == WL3_CQ_V_DROPPED && last_to(a_conn)->v.reason == WL3_CQ_R_BUSY && last_to(a_conn)->v.count == 2);
    scenario = "refusals: a move, a weapon swap, an unequip or a fitted mod for it waits beside its command, unanswered";
    {
        int before = sent_to(a_conn);
        CHECK(!guest_sends(WL3_CQ_E_PATH, a_input, &a_pc, NULL) && !guest_sends(WL3_CQ_E_SWAP_WEAPONS, a_input, &a_pc, NULL));
        CHECK(!guest_sends(WL3_CQ_E_UNEQUIP, a_input, &a_pc, NULL) && !guest_sends(WL3_CQ_E_MOD_EQUIPPED, a_input, &a_pc, NULL));
        CHECK(fights[0].q.helds == 4 && sent_to(a_conn) == before && calls[INV(UNEQUIP)] == 0 && calls[INV(PATH)] == 0);
        CHECK(logged("guest EquipmentSwapPrimaryAndSecondaryWeapons of net=21 (faction 1) waits for its command to finish"));
    }
    scenario = "refusals: an equip from the inventory passes beside its command, logged; the game's grants pass without a line";
    {
        int before = sent_to(a_conn);
        CHECK(guest_sends(WL3_CQ_E_EQUIP, a_input, &a_pc, NULL) && sent_to(a_conn) == before &&
              logged("guest EquipmentEquip of net=21 passes beside its command: its item has already left the inventory, so a refusal would lose it"));
        log_used = 0;
        log_text[0] = 0;
        CHECK(guest_sends(WL3_CQ_E_EQUIP_ITEMS, a_input, &a_pc, NULL) && guest_sends(WL3_CQ_E_EQUIP_EXCLUSIVE, a_input, &a_pc, NULL));
        CHECK(!logged("passes beside") && sent_to(a_conn) == before && fights[0].q.helds == 4);
    }
    scenario = "refusals: another character of A's moves and changes equipment";
    CHECK(guest_sends(WL3_CQ_E_PATH, a_input, &a_pc2, NULL) && guest_sends(WL3_CQ_E_UNEQUIP, a_input, &a_pc2, NULL));
    scenario = "refusals: an equip for a character without a command passes without a line";
    log_used = 0;
    log_text[0] = 0;
    CHECK(guest_sends(WL3_CQ_E_EQUIP, a_input, &a_pc2, NULL) && !logged("passes beside"));
    scenario = "refusals: an ended member's move is refused (turn ended); its equipment change is the base game's";
    wl3_phase_mark_ended(&phase, GUEST_B, WL3_PHASE_BY_COMMAND);
    CHECK(!guest_sends(WL3_CQ_E_PATH, b_input, &b_pc, NULL) && last_to(b_conn)->v.kind == WL3_CQ_V_REFUSED && last_to(b_conn)->v.reason == WL3_CQ_R_ENDED &&
          last_to(b_conn)->v.klass == WL3_CQ_V_MOVE && last_to(b_conn)->v.count == 0 && last_to(b_conn)->v.phase == 7);
    CHECK(guest_sends(WL3_CQ_E_SWAP_USABLE, b_input, &b_pc, NULL));
    scenario = "refusals: an ended member's held command is refused as ended";
    CHECK(!guest_sends(WL3_CQ_E_ATTACK, b_input, &b_pc, &enemy) && last_to(b_conn)->v.reason == WL3_CQ_R_ENDED && last_to(b_conn)->v.count == 1);
    scenario = "refusals: the host's second click for its busy character shows \"character is busy\" over it";
    host_clicks_attack(&host_pc, &enemy);
    CHECK(!host_clicks_attack(&host_pc, &enemy) && printed_over(&host_pc, "Action cancelled: character is busy"));
    action_ends(&a_pc, act);
    CHECK(alive_misuse == 0);
}

static void holds(void) {
    fobj *shot, *walk;
    reset("holds: an enemy's attack added during the phase holds the queue; a non-attack doesn't", HOST);
    walk = rpc_adds(&enemy, A_OTHER);
    CHECK(idle_now());
    shot = rpc_adds(&enemy, A_ATTACK);
    CHECK(!idle_now() && fights[0].q.holds == 1 && logged("holds the queue until it ends"));
    CHECK(fights[0].q.hold[0].mob_net_id == 91 && fights[0].q.hold[0].bound_ms == WL3_CQ_TIMEOUT_MS && fights[0].q.hold[0].aib_handle &&
          fights[0].q.hold[0].action_handle);
    scenario = "holds: a guest's command behind it waits";
    CHECK(!guest_sends(WL3_CQ_E_ATTACK, a_input, &a_pc, &enemy) && last_to(a_conn)->v.kind == WL3_CQ_V_QUEUED && last_to(a_conn)->v.behind == 91);
    tick_now();
    CHECK(calls[INV(ATTACK)] == 0);
    scenario = "holds: once the attack has left its list the hold ends and the command starts";
    action_ends(&enemy, shot);
    tick_now();
    CHECK(fights[0].q.holds == 0 && calls[INV(ATTACK)] == 1 && logged("ended (left its list"));
    (void)walk;

    reset("holds: a hold that never leaves its list times out in game time", HOST);
    rpc_adds(&enemy, A_ATTACK);
    tick_now();
    advance_ms(WL3_CQ_TIMEOUT_MS / 2);
    tick_now();
    CHECK(!idle_now());
    advance_ms(WL3_CQ_TIMEOUT_MS / 2 + 100);
    tick_now();
    CHECK(idle_now() && logged("timed out") && handles_live == 0);

    reset("holds: an attack added to the running command's character is its own, not a hold", HOST);
    guest_sends(WL3_CQ_E_ATTACK, a_input, &a_pc, &enemy);
    rpc_adds(&a_pc, A_ATTACK);
    CHECK(fights[0].q.holds == 0 && sides[0].actions == 1);
}

static void conversations(void) {
    fobj *wait;
    reset("conversation: the wait the game adds to the NPC for A's character is A's StartConversation's; it runs past the timeout, up to its bound", HOST);
    CHECK(guest_sends(WL3_CQ_E_CONVERSATION, a_input, &a_pc, &npc));
    rpc_adds(&npc, A_OTHER);
    add_action_detour(npc.aib, wait_for(a_pc.mob), NULL);
    CHECK(fights[0].q.holds == 0 && sides[0].actions == 1 && fights[0].q.rec[0].state == WL3_CQ_CONFIRMED && logged("(inCombat 1) for net=21's running conversation"));
    advance_ms(WL3_CQ_TIMEOUT_MS * 2);
    tick_now();
    CHECK(!idle_now());
    advance_ms(WL3_CQ_CONVERSATION_MS);
    tick_now();
    CHECK(idle_now() && logged("backstop conversation"));

    reset("conversation: an NPC that isn't in the fight still holds A's conversation through its wait, found by A's character", HOST);
    F(bool, npc.mob, MOB_IN_COMBAT) = false;
    F(void *, npc.mob, MOB_ZONE) = NULL;
    CHECK(guest_sends(WL3_CQ_E_CONVERSATION, a_input, &a_pc, &npc));
    wait = wait_for(a_pc.mob);
    add_action_detour(npc.aib, wait, NULL);
    CHECK(fights[0].q.holds == 0 && sides[0].actions == 1 && fights[0].q.rec[0].state == WL3_CQ_CONFIRMED && logged("(inCombat 0) for net=21's running conversation"));
    advance_ms(WL3_CQ_TIMEOUT_MS * 2);
    tick_now();
    CHECK(!idle_now());
    scenario = "conversation: it finishes once its wait leaves the NPC's list";
    action_ends(&npc, wait);
    tick_now();
    CHECK(idle_now() && logged("finished actions"));

    reset("conversation: a wait for another PC's conversation isn't the running one's: it holds, with a conversation's bound", HOST);
    CHECK(guest_sends(WL3_CQ_E_CONVERSATION, a_input, &a_pc, &npc));
    add_action_detour(npc.aib, wait_for(b_pc.mob), NULL);
    CHECK(fights[0].q.holds == 1 && fights[0].q.hold[0].bound_ms == WL3_CQ_CONVERSATION_MS && fights[0].q.hold[0].mob_net_id == 93 && sides[0].actions == 0);
    CHECK(fights[0].q.rec[0].state == WL3_CQ_ARMED);

    reset("conversation: a wait added to an NPC with no conversation running holds the queue, up to a conversation's bound", HOST);
    add_action_detour(npc.aib, wait_for(a_pc.mob), NULL);
    CHECK(fights[0].q.holds == 1 && fights[0].q.hold[0].bound_ms == WL3_CQ_CONVERSATION_MS && fights[0].q.hold[0].mob_net_id == 93);
    advance_ms(WL3_CQ_TIMEOUT_MS * 2);
    tick_now();
    CHECK(!idle_now());
    advance_ms(WL3_CQ_CONVERSATION_MS);
    tick_now();
    CHECK(idle_now() && logged("timed out"));

    reset("conversation: a wait for the character of a running attack holds, and isn't that command's", HOST);
    guest_sends(WL3_CQ_E_ATTACK, a_input, &a_pc, &enemy);
    add_action_detour(npc.aib, wait_for(a_pc.mob), NULL);
    CHECK(fights[0].q.holds == 1 && sides[0].actions == 0);

    reset("conversation: a wait with no conversingWithPc on the running conversation's own character is that conversation's", HOST);
    CHECK(guest_sends(WL3_CQ_E_CONVERSATION, a_input, &a_pc, &npc));
    add_action_detour(a_pc.aib, wait_for(NULL), NULL);
    CHECK(fights[0].q.holds == 0 && sides[0].actions == 1 && fights[0].q.rec[0].state == WL3_CQ_CONFIRMED &&
          logged("AIAction_WaitForConversation added to net=21 (inCombat 1) for net=21's running conversation"));
    scenario = "conversation: one on another party PC (the game's listener wait) holds, with a conversation's bound";
    add_action_detour(a_pc2.aib, wait_for(NULL), NULL);
    CHECK(fights[0].q.holds == 1 && fights[0].q.hold[0].bound_ms == WL3_CQ_CONVERSATION_MS && fights[0].q.hold[0].mob_net_id == 22 && sides[0].actions == 1);

    reset("conversation: a listener's wait on a guest's PC isn't that PC's command: its move runs at once, and its member's End Turn doesn't wait for it", HOST);
    CHECK(guest_sends(WL3_CQ_E_CONVERSATION, b_input, &b_pc, &npc));
    add_action_detour(a_pc2.aib, wait_for(NULL), NULL);
    CHECK(fights[0].q.holds == 1);
    CHECK(guest_sends(WL3_CQ_E_PATH, a_input, &a_pc2, NULL) && calls[INV(PATH)] == 1 && !logged("waits for its command"));
    CHECK(!queue_ops->defer_end(zone, GUEST_A));

    reset("conversation: a wait for a PC outside any fight is nobody's", HOST);
    F(bool, a_pc2.mob, MOB_IN_COMBAT) = false;
    add_action_detour(npc.aib, wait_for(a_pc2.mob), NULL);
    CHECK(fights[0].zone == 0 && idle_now());
}

static void backstops(void) {
    reset("backstops: a command the game didn't start ends after the arming grace, out of the acting state", HOST);
    guest_sends(WL3_CQ_E_ATTACK, a_input, &a_pc, &enemy);
    guest_sends(WL3_CQ_E_ATTACK, b_input, &b_pc, &enemy);
    for (int i = 0; i < WL3_CQ_ARMING_FRAMES - 1; ++i) tick_now();
    CHECK(calls[INV(ATTACK)] == 1 && !logged("backstop"));
    tick_now();
    CHECK(logged("backstop no-action") && calls[INV(ATTACK)] == 2 && last_to(b_conn)->v.kind == WL3_CQ_V_STARTED);
    reset("backstops: in the acting state it waits for its action instead", HOST);
    guest_sends(WL3_CQ_E_ATTACK, a_input, &a_pc, &enemy);
    F(int, a_pc.mob, MOB_ACTION_STATE) = WL3_CQ_ACTING_STATE;
    for (int i = 0; i < WL3_CQ_ARMING_FRAMES * 3; ++i) tick_now();
    CHECK(!idle_now());
    scenario = "backstops: a character that goes down ends its command";
    F(unsigned char, a_pc.mob, MOB_STATE) = 2;
    tick_now();
    CHECK(idle_now() && logged("backstop down"));
}

static void clicks(void) {
    fobj *act;
    v3 impact = {7, 8, 9}, aim = {1, 1, 1};
    fobj *gos;
    reset("clicks: a tail jump names its own row; behind a running command the host's overwatch waits, then replays", HOST);
    act = a_attack_running();
    ret_rva = 0x12345;
    jmp_overwatch_detour(host_input, host_pc.go, NULL);
    CHECK(calls[CMD(AMBUSH)] == 0 && fights[0].q.count == 2 && !logged("unclassified") && !logged("has no row"));
    action_ends(&a_pc, act);
    tick_now();
    CHECK(calls[CMD(AMBUSH)] == 1 && last[CMD(AMBUSH)].a == host_pc.go && last[CMD(AMBUSH)].self == host_input);
    scenario = "clicks: an overwatch is done once its character is ambushing";
    rpc_adds(&host_pc, A_OTHER);
    F(int, host_pc.mob, MOB_ACTION_STATE) = WL3_CQ_AMBUSH_STATE;
    tick_now();
    CHECK(idle_now() && logged("finished ambush"));
    scenario = "clicks: a tail jump whose site the table doesn't know passes, with a line";
    CHECK(row_at_jump(WL3_CQ_E_RELOAD, 0x123u) == NULL && logged("the tail jump at RVA 0x123 into CallCmdReload has no row; it passes"));

    reset("clicks: an area attack's arguments (two points, a target array) survive the queue", HOST);
    gos = obj(K_GOS);
    act = a_attack_running();
    ret_rva = 0xBC1CB1u + 5u;
    cmd_area_attack_detour(host_input, host_pc.go, &impact, &aim, gos, 1, 0, 0, 1, 4, 0, 1, 12, NULL);
    impact.x = 0;
    action_ends(&a_pc, act);
    tick_now();
    CHECK(calls[CMD(AREA_ATTACK)] == 1 && last[CMD(AREA_ATTACK)].b == gos &&
          last[CMD(AREA_ATTACK)].values == ((pack_bools(6, 1, 0, 0, 1, 0, 1) << 40) ^ (4ull << 8) ^ 12 ^ 70 ^ (10ull << 20)));
    CHECK(alive_misuse == 0);

    reset("clicks: a caller the table doesn't know passes, with a line", HOST);
    guest_sends(WL3_CQ_E_ATTACK, a_input, &a_pc, &enemy);
    rpc_adds(&a_pc, A_ATTACK);
    ret_rva = 0x777;
    cmd_reload_detour(host_input, host_pc.go, NULL);
    CHECK(calls[CMD(RELOAD)] == 1 && logged("CallCmdReload called from unclassified RVA 0x777"));
    scenario = "clicks: a host-AI row passes without a line";
    log_used = 0;
    log_text[0] = 0;
    ret_rva = wl3_cq_rows[0].rva + 5;
    for (size_t i = 0; i < wl3_cq_row_count; ++i)
        if (wl3_cq_rows[i].klass == WL3_CQ_ROW_HOST_AI && !wl3_cq_rows[i].jump && !strcmp(wl3_cq_rows[i].target, "CallCmdAmbush")) ret_rva = wl3_cq_rows[i].rva + 5;
    cmd_ambush_detour(host_input, host_pc.go, NULL);
    CHECK(calls[CMD(AMBUSH)] == 1 && !logged("unclassified"));
}

static void decode_failure(void) {
    wire_buf w = args_for(WL3_CQ_E_ATTACK, 21, 91);
    reset("decode failure: a guest command whose character reads but whose rest doesn't runs as in the base game, with a line", HOST);
    w.b[w.n++] = 0;
    inv_attack_detour(a_input, reader_over(&w), NULL);
    CHECK(calls[INV(ATTACK)] == 1 && logged("didn't decode") && fights[0].zone == 0);
    scenario = "decode failure: it still counts, as A counted its send, so the verdict for A's next command names count 2";
    CHECK(guest_sends(WL3_CQ_E_ATTACK, a_input, &a_pc, &enemy) && last_to(a_conn)->v.kind == WL3_CQ_V_STARTED && last_to(a_conn)->v.count == 2);
    reset("decode failure: a message that ends before its character runs as in the base game, with a line", HOST);
    w.n = 0;
    inv_attack_detour(a_input, reader_over(&w), NULL);
    CHECK(calls[INV(ATTACK)] == 1 && logged("names no character") && fights[0].zone == 0);
}

static void guests(void) {
    unsigned char wire[WL3_CQ_WIRE_SIZE];
    wl3_cq_verdict v;
    reset("guests: every held send counts; a click in the phase view opens its count until a verdict for that count", GUEST_A);
    ret_rva = ATTACK_CLICK_RET;
    cmd_attack_detour(a_input, a_pc.go, enemy.go, 0, 0, 0, 0, 0, 0, 0, 0, 0, NULL);
    CHECK(calls[CMD(ATTACK)] == 1 && wl3_cq_block_open(&blocks, 21) == 1);
    ret_rva = 0x1171FB2u + 5u;
    cmd_reload_detour(a_input, a_pc.go, NULL);
    CHECK(calls[CMD(RELOAD)] == 1 && wl3_cq_block_open(&blocks, 21) == 1);
    memset(&v, 0, sizeof(v));
    v.kind = WL3_CQ_V_STARTED;
    v.zone = 41;
    v.phase = 7;
    v.character = 21;
    v.count = 2;
    v.klass = WL3_CQ_RELOAD;
    wl3_cq_encode(wire, &v);
    receive_verdict(NULL, wire, sizeof(wire));
    CHECK(wl3_cq_block_open(&blocks, 21) == 1);
    v.count = 1;
    v.klass = WL3_CQ_ATTACK;
    wl3_cq_encode(wire, &v);
    receive_verdict(NULL, wire, sizeof(wire));
    CHECK(wl3_cq_block_open(&blocks, 21) == 0 && printed == 0);
    scenario = "guests: a dropped verdict shows \"Action cancelled\" over the character with the refusal sound";
    v.kind = WL3_CQ_V_DROPPED;
    v.reason = WL3_CQ_R_GONE;
    wl3_cq_encode(wire, &v);
    receive_verdict(NULL, wire, sizeof(wire));
    CHECK(printed_over(&a_pc, "Action cancelled: target is gone") && sounds == 1 && disarms == 0);
    scenario = "guests: a refused move releases the move guard and shows the cue";
    memset(&v, 0, sizeof(v));
    v.kind = WL3_CQ_V_REFUSED;
    v.zone = 41;
    v.character = 21;
    v.reason = WL3_CQ_R_BUSY;
    v.klass = WL3_CQ_V_MOVE;
    wl3_cq_encode(wire, &v);
    receive_verdict(NULL, wire, sizeof(wire));
    CHECK(disarms == 1 && disarmed[0] == 21 && printed_over(&a_pc, "Action cancelled: character is busy"));
    v.klass = WL3_CQ_V_CHANGE;
    wl3_cq_encode(wire, &v);
    receive_verdict(NULL, wire, sizeof(wire));
    CHECK(disarms == 1 && printed == 3);
    scenario = "guests: a malformed verdict is logged and ignored";
    wire[3] = 9;
    receive_verdict(NULL, wire, sizeof(wire));
    CHECK(printed == 3 && logged("a malformed verdict"));
    scenario = "guests: a click outside a phase counts but opens nothing; the phase's end clears what's open";
    ret_rva = ATTACK_CLICK_RET;
    cmd_attack_detour(a_input, a_pc.go, enemy.go, 0, 0, 0, 0, 0, 0, 0, 0, 0, NULL);
    CHECK(wl3_cq_block_open(&blocks, 21) == 1);
    phase_on = false;
    cmd_attack_detour(a_input, a_pc2.go, enemy.go, 0, 0, 0, 0, 0, 0, 0, 0, 0, NULL);
    CHECK(wl3_cq_block_open(&blocks, 21) == 0 && wl3_cq_block_open(&blocks, 22) == 0 && calls[CMD(ATTACK)] == 3);
    scenario = "guests: the host's tick and the AddAction tracking do nothing on a guest";
    phase_on = true;
    queue_ops->tick(zone, &phase, 41);
    add_action_detour(enemy.aib, action(A_ATTACK), NULL);
    CHECK(fights[0].zone == 0 && calls[H_ADD] == 1);
    scenario = "guests: the guests' entries pass on a guest";
    CHECK(guest_sends(WL3_CQ_E_ATTACK, b_input, &b_pc, &enemy) && sent_count == 0);
    reset("guests: the host ignores a verdict", HOST);
    v.klass = WL3_CQ_V_MOVE;
    CHECK(wl3_cq_encode(wire, &v));
    receive_verdict(NULL, wire, sizeof(wire));
    CHECK(printed == 0 && disarms == 0);
}

static void merges_and_cleanup(void) {
    fobj *act;
    reset("merge: a running command whose character a merge moved holds the surviving fight's queue", HOST);
    act = a_attack_running();
    guest_sends(WL3_CQ_E_ATTACK, b_input, &b_pc, &enemy);
    phase_on = false;
    other_on = true;
    F(void *, a_pc.mob, MOB_ZONE) = other_zone;
    queue_ops->tick(other_zone, &other_phase, 77);
    {
        fight *survivor = fight_find((uintptr_t)other_zone);
        CHECK(survivor && survivor->q.holds == 1 && fight_find((uintptr_t)zone) == NULL && logged("moved here with a merge"));
        CHECK(survivor && survivor->q.hold[0].owner == 21 && survivor->q.hold[0].mob_net_id == 21);
        CHECK(last_to(b_conn)->v.reason == WL3_CQ_R_FIGHT_ENDED && !queue_ops->idle(other_zone));
        action_ends(&a_pc, act);
        queue_ops->tick(other_zone, &other_phase, 77);
        CHECK(queue_ops->idle(other_zone));
    }
    reset("merge: a member's End Turn in the surviving fight waits for its character's carried attack, the host's doesn't, and so after a second merge", HOST);
    act = a_attack_running();
    phase_on = false;
    other_on = true;
    F(void *, a_pc.mob, MOB_ZONE) = other_zone;
    queue_ops->tick(other_zone, &other_phase, 77);
    CHECK(queue_ops->defer_end(other_zone, GUEST_A) && !queue_ops->defer_end(other_zone, HOST));
    queue_ops->tick(other_zone, &other_phase, 77);
    CHECK(end_deferred_calls == 0);
    phase = wl3_phase_begin(9, 1, HOST, wl3_phase_bit(HOST) | wl3_phase_bit(GUEST_A) | wl3_phase_bit(GUEST_B), 0, false);
    phase_on = true;
    other_on = false;
    F(void *, a_pc.mob, MOB_ZONE) = zone;
    tick_now();
    CHECK(end_deferred_dropped == 1 && fight_find((uintptr_t)other_zone) == NULL && queue_ops->defer_end(zone, GUEST_A));
    tick_now();
    CHECK(end_deferred_calls == 0);
    action_ends(&a_pc, act);
    tick_now();
    CHECK(end_deferred_calls == 1 && end_deferred_zone == zone && end_deferred_faction == GUEST_A);
    reset("merge: a running conversation's wait carried into the surviving fight keeps the conversation's bound", HOST);
    guest_sends(WL3_CQ_E_CONVERSATION, a_input, &a_pc, &npc);
    act = wait_for(a_pc.mob);
    add_action_detour(npc.aib, act, NULL);
    phase_on = false;
    other_on = true;
    F(void *, a_pc.mob, MOB_ZONE) = other_zone;
    queue_ops->tick(other_zone, &other_phase, 77);
    {
        fight *survivor = fight_find((uintptr_t)other_zone);
        CHECK(survivor && survivor->q.holds == 1 && survivor->q.hold[0].bound_ms == WL3_CQ_CONVERSATION_MS && logged("moved here with a merge"));
        CHECK(survivor && survivor->q.hold[0].owner == 21 && survivor->q.hold[0].mob_net_id == 93);
        advance_ms(WL3_CQ_TIMEOUT_MS * 2);
        queue_ops->tick(other_zone, &other_phase, 77);
        CHECK(!queue_ops->idle(other_zone));
        action_ends(&npc, act);
        queue_ops->tick(other_zone, &other_phase, 77);
        CHECK(queue_ops->idle(other_zone));
    }
    reset("merge: a held wait for A's character, its NPC in no fight, is carried to the fight a merge moves A's character into", HOST);
    F(bool, npc.mob, MOB_IN_COMBAT) = false;
    F(void *, npc.mob, MOB_ZONE) = NULL;
    act = wait_for(a_pc.mob);
    add_action_detour(npc.aib, act, NULL);
    CHECK(fights[0].q.holds == 1 && fights[0].q.hold[0].bound_ms == WL3_CQ_CONVERSATION_MS);
    phase_on = false;
    other_on = true;
    F(void *, a_pc.mob, MOB_ZONE) = other_zone;
    queue_ops->tick(other_zone, &other_phase, 77);
    {
        fight *survivor = fight_find((uintptr_t)other_zone);
        CHECK(survivor && survivor->q.holds == 1 && survivor->q.hold[0].bound_ms == WL3_CQ_CONVERSATION_MS && fight_find((uintptr_t)zone) == NULL);
        CHECK(survivor && survivor->q.hold[0].owner == 21 && survivor->q.hold[0].mob_net_id == 93);
    }
    reset("merge: an enemy's hold whose mob a merge moved holds the surviving fight's queue", HOST);
    rpc_adds(&enemy, A_ATTACK);
    phase_on = false;
    other_on = true;
    F(void *, enemy.mob, MOB_ZONE) = other_zone;
    queue_ops->tick(other_zone, &other_phase, 77);
    {
        fight *survivor = fight_find((uintptr_t)other_zone);
        CHECK(survivor && survivor->q.holds == 1 && survivor->q.hold[0].mob_net_id == 91 && fight_find((uintptr_t)zone) == NULL);
    }
    reset("merge: a held mod for a character whose running command a merge moved waits in the surviving fight; a held move is refused there as ended for a member that joined it ended", HOST);
    act = a_attack_running();
    CHECK(!guest_sends(WL3_CQ_E_PATH, a_input, &a_pc, NULL) && !guest_sends(WL3_CQ_E_MOD_EQUIPPED, a_input, &a_pc, NULL) && fights[0].q.helds == 2);
    phase_on = false;
    other_on = true;
    other_phase.ended |= wl3_phase_bit(GUEST_A);
    F(void *, a_pc.mob, MOB_ZONE) = other_zone;
    queue_ops->tick(other_zone, &other_phase, 77);
    {
        fight *survivor = fight_find((uintptr_t)other_zone);
        CHECK(survivor && survivor->q.holds == 1 && survivor->q.helds == 1 && survivor->q.held[0].kind == WL3_CQ_CHANGE_MOD && fight_find((uintptr_t)zone) == NULL);
        CHECK(calls[INV(PATH)] == 0 && calls[INV(MOD_EQUIPPED)] == 0 && logged("guest ModEquippedItem of net=21 moved here with a merge"));
        CHECK(last_to(a_conn)->v.kind == WL3_CQ_V_REFUSED && last_to(a_conn)->v.klass == WL3_CQ_V_MOVE && last_to(a_conn)->v.reason == WL3_CQ_R_ENDED &&
              last_to(a_conn)->v.zone == 77);
        tick_now();
        queue_ops->tick(other_zone, &other_phase, 77);
        CHECK(calls[INV(MOD_EQUIPPED)] == 0 && survivor->q.helds == 1 && !queue_ops->idle(other_zone));
        action_ends(&a_pc, act);
        queue_ops->tick(other_zone, &other_phase, 77);
        CHECK(calls[INV(MOD_EQUIPPED)] == 1 && survivor->q.helds == 0 && queue_ops->idle(other_zone) && logged("(its command has finished)"));
        CHECK(handles_live == 0);
    }
    reset("merge: a held mod whose character has no command in the surviving fight runs at once there, its handles freed", HOST);
    act = a_attack_running();
    CHECK(!guest_sends(WL3_CQ_E_MOD_EQUIPPED, a_input, &a_pc, NULL) && fights[0].q.helds == 1);
    action_ends(&a_pc, act);
    phase_on = false;
    other_on = true;
    F(void *, a_pc.mob, MOB_ZONE) = other_zone;
    queue_ops->tick(other_zone, &other_phase, 77);
    {
        fight *survivor = fight_find((uintptr_t)other_zone);
        CHECK(calls[INV(MOD_EQUIPPED)] == 1 && (!survivor || survivor->q.helds == 0) && fight_find((uintptr_t)zone) == NULL && handles_live == 0);
    }
    reset("cleanup: a fight cleaned up forgets its commands and holds and frees their handles", HOST);
    guest_sends(WL3_CQ_E_ATTACK, a_input, &a_pc, &enemy);
    rpc_adds(&a_pc, A_ATTACK);
    guest_sends(WL3_CQ_E_ATTACK, b_input, &b_pc, &enemy);
    rpc_adds(&enemy, A_ATTACK);
    CHECK(handles_live > 0);
    queue_ops->forget(zone);
    CHECK(idle_now() && handles_live == 0 && fights[0].zone == 0);
    reset("cleanup: a held mod is fitted; a held move, swap or unequip is refused as the fight's end, the move as a move", HOST);
    guest_sends(WL3_CQ_E_ATTACK, a_input, &a_pc, &enemy);
    rpc_adds(&a_pc, A_ATTACK);
    guest_sends(WL3_CQ_E_PATH, a_input, &a_pc, NULL);
    guest_sends(WL3_CQ_E_SWAP_WEAPONS, a_input, &a_pc, NULL);
    guest_sends(WL3_CQ_E_MOD_EQUIPPED, a_input, &a_pc, NULL);
    CHECK(fights[0].q.helds == 3 && sent_to(a_conn) == 1);
    queue_ops->forget(zone);
    CHECK(calls[INV(MOD_EQUIPPED)] == 1 && calls[INV(PATH)] == 0 && calls[INV(SWAP_WEAPONS)] == 0 && sent_to(a_conn) == 3);
    CHECK(sent[1].v.kind == WL3_CQ_V_REFUSED && sent[1].v.klass == WL3_CQ_V_MOVE && sent[1].v.reason == WL3_CQ_R_FIGHT_ENDED);
    CHECK(sent[2].v.kind == WL3_CQ_V_REFUSED && sent[2].v.klass == WL3_CQ_V_CHANGE && sent[2].v.reason == WL3_CQ_R_FIGHT_ENDED);
    CHECK(logged("(the fight was cleaned up)") && idle_now() && handles_live == 0 && fights[0].zone == 0);
}


/* ---- held changes, End Turn's wait, the game's Prepare, the issuing peer's gates, the waiting cue ---- */
static void held_changes(void) {
    fobj *act;
    wire_buf expected;
    reset("held changes: A's move for a character whose attack runs waits and runs through its entry, its bytes intact, once the attack has finished", HOST);
    act = a_attack_running();
    CHECK(!guest_sends(WL3_CQ_E_PATH, a_input, &a_pc, NULL) && sent_to(a_conn) == 1 && fights[0].q.helds == 1);
    tick_now();
    CHECK(calls[INV(PATH)] == 0 && !idle_now());
    action_ends(&a_pc, act);
    tick_now();
    expected = args_for(WL3_CQ_E_PATH, 21, 0);
    CHECK(calls[INV(PATH)] == 1 && last[INV(PATH)].self == a_input && last[INV(PATH)].length == expected.n &&
          !memcmp(last[INV(PATH)].bytes, expected.b, expected.n));
    CHECK(fights[0].q.helds == 0 && sent_to(a_conn) == 1 && logged("guest Path of net=21 runs after") && logged("(its command has finished)"));
    CHECK(idle_now() && handles_live == 0 && alive_misuse == 0);

    reset("held changes: a second move for a character whose move waits is refused as busy, as a move; the first runs", HOST);
    act = a_attack_running();
    guest_sends(WL3_CQ_E_PATH, a_input, &a_pc, NULL);
    CHECK(!guest_sends(WL3_CQ_E_PATH, a_input, &a_pc, NULL) && fights[0].q.helds == 1);
    CHECK(last_to(a_conn)->v.kind == WL3_CQ_V_REFUSED && last_to(a_conn)->v.klass == WL3_CQ_V_MOVE && last_to(a_conn)->v.reason == WL3_CQ_R_BUSY);
    action_ends(&a_pc, act);
    tick_now();
    CHECK(calls[INV(PATH)] == 1 && fights[0].q.helds == 0);

    reset("held changes: past the wait a held move, swap or unequip is refused, the move as a move; a held mod is fitted", HOST);
    guest_sends(WL3_CQ_E_ATTACK, a_input, &a_pc, &enemy);
    rpc_adds(&a_pc, A_ATTACK);
    guest_sends(WL3_CQ_E_PATH, a_input, &a_pc, NULL);
    guest_sends(WL3_CQ_E_SWAP_WEAPONS, a_input, &a_pc, NULL);
    guest_sends(WL3_CQ_E_UNEQUIP_SLOTS, a_input, &a_pc, NULL);
    guest_sends(WL3_CQ_E_MOD_EQUIPPED, a_input, &a_pc, NULL);
    advance_ms(WL3_CQ_CHANGE_HOLD_MS / 2);
    tick_now();
    CHECK(fights[0].q.helds == 4 && sent_to(a_conn) == 1);
    advance_ms(WL3_CQ_CHANGE_HOLD_MS / 2 + 1);
    tick_now();
    CHECK(fights[0].q.helds == 0 && sent_to(a_conn) == 4 && calls[INV(PATH)] == 0 && calls[INV(SWAP_WEAPONS)] == 0 && calls[INV(UNEQUIP_SLOTS)] == 0);
    CHECK(sent[1].v.kind == WL3_CQ_V_REFUSED && sent[1].v.klass == WL3_CQ_V_MOVE && sent[1].v.reason == WL3_CQ_R_BUSY && sent[1].v.zone == 41);
    CHECK(sent[2].v.klass == WL3_CQ_V_CHANGE && sent[3].v.klass == WL3_CQ_V_CHANGE && sent[3].v.reason == WL3_CQ_R_BUSY);
    CHECK(calls[INV(MOD_EQUIPPED)] == 1 && logged("guest ModEquippedItem of net=21 runs after") && logged("(its wait ran out)"));
    CHECK(logged("guest Path of net=21 refused after") && !idle_now());

    reset("held changes: a member whose End Turn waits has its move refused as ended", HOST);
    guest_sends(WL3_CQ_E_ATTACK, a_input, &a_pc, &enemy);
    rpc_adds(&a_pc, A_ATTACK);
    CHECK(queue_ops->defer_end(zone, GUEST_A));
    CHECK(!guest_sends(WL3_CQ_E_PATH, a_input, &a_pc2, NULL) && last_to(a_conn)->v.kind == WL3_CQ_V_REFUSED && last_to(a_conn)->v.reason == WL3_CQ_R_ENDED);

    reset("held changes: one whose player left by its release is dropped untold", HOST);
    act = a_attack_running();
    guest_sends(WL3_CQ_E_PATH, a_input, &a_pc, NULL);
    a_input->alive = false;
    action_ends(&a_pc, act);
    tick_now();
    CHECK(calls[INV(PATH)] == 0 && sent_to(a_conn) == 1 && logged("is dropped: its player or character is gone") && handles_live == 0);

    reset("held changes: one whose replay throws is refused as could not start", HOST);
    act = a_attack_running();
    guest_sends(WL3_CQ_E_PATH, a_input, &a_pc, NULL);
    throw_replay = true;
    action_ends(&a_pc, act);
    tick_now();
    CHECK(last_to(a_conn)->v.kind == WL3_CQ_V_REFUSED && last_to(a_conn)->v.klass == WL3_CQ_V_MOVE && last_to(a_conn)->v.reason == WL3_CQ_R_REPLAY);
    CHECK(logged("could not be run") && handles_live == 0);

    reset("refusals: with no room to keep a command's bytes a guest's command is dropped as too many actions queued", HOST);
    guest_sends(WL3_CQ_E_ATTACK, a_input, &a_pc, &enemy);
    rpc_adds(&a_pc, A_ATTACK);
    for (unsigned i = 0; i < SIDES; ++i) sides[i].used = true;
    CHECK(!guest_sends(WL3_CQ_E_ATTACK, b_input, &b_pc, &enemy) && last_to(b_conn)->v.kind == WL3_CQ_V_DROPPED &&
          last_to(b_conn)->v.reason == WL3_CQ_R_FULL && fights[0].q.count == 1);
    memset(sides, 0, sizeof(sides));

    reset("held changes: a held mod whose player has left is still fitted, through the host's own input object", HOST);
    act = a_attack_running();
    guest_sends(WL3_CQ_E_PATH, a_input, &a_pc, NULL);
    CHECK(!guest_sends(WL3_CQ_E_MOD_EQUIPPED, a_input, &a_pc, NULL) && fights[0].q.helds == 2);
    a_conn->faction = 99;
    action_ends(&a_pc, act);
    tick_now();
    CHECK(calls[INV(MOD_EQUIPPED)] == 1 && last[INV(MOD_EQUIPPED)].self == host_input && calls[INV(PATH)] == 0 && fights[0].q.helds == 0);
    CHECK(logged("guest ModEquippedItem of net=21 is fitted through the host's own input: its player has left") &&
          logged("guest Path of net=21 is dropped: its player or character is gone") && handles_live == 0);
    reset("held changes: with no host input object a held mod whose player has left can't be fitted", HOST);
    act = a_attack_running();
    guest_sends(WL3_CQ_E_MOD_EQUIPPED, a_input, &a_pc, NULL);
    a_input->alive = false;
    local_player = NULL;
    action_ends(&a_pc, act);
    tick_now();
    CHECK(calls[INV(MOD_EQUIPPED)] == 0 && logged("guest ModEquippedItem of net=21 is dropped: its player or character is gone") && handles_live == 0);

    reset("held changes: with no room to keep its bytes a move is refused as busy and a mod passes", HOST);
    guest_sends(WL3_CQ_E_ATTACK, a_input, &a_pc, &enemy);
    rpc_adds(&a_pc, A_ATTACK);
    for (unsigned i = 0; i < SIDES; ++i) sides[i].used = true;
    CHECK(!guest_sends(WL3_CQ_E_PATH, a_input, &a_pc, NULL) && last_to(a_conn)->v.kind == WL3_CQ_V_REFUSED && last_to(a_conn)->v.reason == WL3_CQ_R_BUSY);
    CHECK(last_to(a_conn)->v.klass == WL3_CQ_V_MOVE);
    CHECK(!guest_sends(WL3_CQ_E_UNEQUIP, a_input, &a_pc, NULL) && last_to(a_conn)->v.kind == WL3_CQ_V_REFUSED && last_to(a_conn)->v.klass == WL3_CQ_V_CHANGE);
    CHECK(guest_sends(WL3_CQ_E_MOD_EQUIPPED, a_input, &a_pc, NULL) && fights[0].q.helds == 0);
    memset(sides, 0, sizeof(sides));

    reset("held changes: with the phase's end a held move runs, as the base game's", HOST);
    guest_sends(WL3_CQ_E_ATTACK, a_input, &a_pc, &enemy);
    rpc_adds(&a_pc, A_ATTACK);
    guest_sends(WL3_CQ_E_PATH, a_input, &a_pc, NULL);
    phase_on = false;
    tick_now();
    CHECK(calls[INV(PATH)] == 1 && logged("(the phase ended)") && fights[0].zone == 0);
}

static void end_turn_waits(void) {
    fobj *act;
    reset("End Turn: a member with a queued or running command waits, however often it's asked; one with none doesn't", HOST);
    CHECK(!queue_ops->defer_end(zone, GUEST_A));
    act = a_attack_running();
    CHECK(queue_ops->defer_end(zone, GUEST_A) && queue_ops->defer_end(zone, GUEST_A) && !queue_ops->defer_end(zone, GUEST_B));
    CHECK(!queue_ops->defer_end(other_zone, GUEST_A));
    scenario = "End Turn: while it waits the member's next command is refused as ended";
    CHECK(!guest_sends(WL3_CQ_E_RELOAD, a_input, &a_pc2, NULL) && last_to(a_conn)->v.reason == WL3_CQ_R_ENDED);
    scenario = "End Turn: once the attack has finished the tick runs it through combat_phase, once";
    tick_now();
    CHECK(end_deferred_calls == 0);
    action_ends(&a_pc, act);
    tick_now();
    CHECK(end_deferred_calls == 1 && end_deferred_zone == zone && end_deferred_faction == GUEST_A && logged("faction 1's End Turn runs now"));
    tick_now();
    CHECK(end_deferred_calls == 1);

    reset("End Turn: after its member's last command has left, it waits while that character is still acting, then runs", HOST);
    act = a_attack_running();
    queue_ops->defer_end(zone, GUEST_A);
    F(int, a_pc.mob, MOB_ACTION_STATE) = WL3_CQ_ACTING_STATE;
    action_ends(&a_pc, act);
    tick_now();
    CHECK(end_deferred_calls == 0 && fights[0].q.count == 0 && wl3_cq_ending(&fights[0].q, GUEST_A));
    F(int, a_pc.mob, MOB_ACTION_STATE) = 2;
    tick_now();
    CHECK(end_deferred_calls == 1 && logged("faction 1's End Turn runs now: its commands have run") && !logged("still acts"));
    reset("End Turn: a character still acting past the settle bound doesn't hold it, and the line names it", HOST);
    act = a_attack_running();
    queue_ops->defer_end(zone, GUEST_A);
    F(int, a_pc2.mob, MOB_ACTION_STATE) = WL3_CQ_ACTING_STATE;
    action_ends(&a_pc, act);
    tick_now();
    advance_ms(WL3_CQ_SETTLE_MS - 100);
    tick_now();
    CHECK(end_deferred_calls == 0);
    advance_ms(200);
    tick_now();
    {
        char line[96];
        snprintf(line, sizeof(line), "its commands have run, but net=22 still acts after %u ms", WL3_CQ_SETTLE_MS);
        CHECK(end_deferred_calls == 1 && logged(line));
    }
    reset("End Turn: another member's acting character doesn't hold it", HOST);
    act = a_attack_running();
    queue_ops->defer_end(zone, GUEST_A);
    F(int, b_pc.mob, MOB_ACTION_STATE) = WL3_CQ_ACTING_STATE;
    action_ends(&a_pc, act);
    tick_now();
    CHECK(end_deferred_calls == 1);
    reset("End Turn: a down character of its member still in the acting state doesn't hold it", HOST);
    act = a_attack_running();
    queue_ops->defer_end(zone, GUEST_A);
    F(int, a_pc2.mob, MOB_ACTION_STATE) = WL3_CQ_ACTING_STATE;
    F(unsigned char, a_pc2.mob, MOB_STATE) = 1;
    action_ends(&a_pc, act);
    tick_now();
    CHECK(end_deferred_calls == 1 && !logged("still acts"));

    reset("End Turn: a member that ends otherwise while its End Turn waits has the wait dropped, and combat_phase drops its kept end unrun", HOST);
    guest_sends(WL3_CQ_E_ATTACK, a_input, &a_pc, &enemy);
    rpc_adds(&a_pc, A_ATTACK);
    queue_ops->defer_end(zone, GUEST_A);
    wl3_phase_mark_ended(&phase, GUEST_A, WL3_PHASE_BY_DISCONNECT);
    tick_now();
    CHECK(end_deferred_calls == 0 && end_deferred_dropped == 1 && end_deferred_faction == GUEST_A &&
          logged("faction 1's waiting End Turn is dropped: the member has ended otherwise"));

    reset("End Turn: with the phase's end a waiting End Turn is dropped the same way", HOST);
    guest_sends(WL3_CQ_E_ATTACK, a_input, &a_pc, &enemy);
    rpc_adds(&a_pc, A_ATTACK);
    queue_ops->defer_end(zone, GUEST_A);
    phase_on = false;
    tick_now();
    CHECK(end_deferred_calls == 0 && end_deferred_dropped == 1 && end_deferred_zone == zone &&
          logged("faction 1's waiting End Turn is dropped: the phase has ended"));

    reset("End Turn: on a guest nothing waits", GUEST_A);
    CHECK(!queue_ops->defer_end(zone, GUEST_A));
}

/* The game's end-of-turn Prepare (Pc.TryActivatePrepareAbility, not hooked) fires at once as in the base game; its
 * attack lands on the host's copy through the RPC like any other. */
static void prepares(void) {
    fobj *act, *prep;
    reset("prepares: a Prepare's attack added to an ended member's character while another's command runs holds the queue", HOST);
    CHECK(guest_sends(WL3_CQ_E_ATTACK, a_input, &a_pc, &enemy));
    act = rpc_adds(&a_pc, A_ATTACK);
    wl3_phase_mark_ended(&phase, GUEST_B, WL3_PHASE_BY_COMMAND);
    prep = rpc_adds(&b_pc, A_ATTACK);
    CHECK(fights[0].q.holds == 1 && fights[0].q.hold[0].owner == b_pc.mob->net && sides[0].actions == 1);
    scenario = "prepares: a command queued behind both starts only once the Prepare's attack has left too";
    CHECK(!guest_sends(WL3_CQ_E_ATTACK, a_input, &a_pc2, &enemy) && last_to(a_conn)->v.kind == WL3_CQ_V_QUEUED);
    action_ends(&a_pc, act);
    tick_now();
    CHECK(calls[INV(ATTACK)] == 1 && fights[0].q.count == 1 && fights[0].q.rec[0].state == WL3_CQ_QUEUED);
    CHECK(named_behind(a_conn, a_pc.mob->net) && last_to(a_conn)->v.behind == b_pc.mob->net);
    action_ends(&b_pc, prep);
    tick_now();
    CHECK(fights[0].q.holds == 0 && calls[INV(ATTACK)] == 2 && last_to(a_conn)->v.kind == WL3_CQ_V_STARTED);
}

static void verdict_to_guest(wl3_cq_verdict_kind kind, uint32_t character, uint32_t count, uint32_t behind, uint8_t place) {
    unsigned char wire[WL3_CQ_WIRE_SIZE];
    wl3_cq_verdict v;
    memset(&v, 0, sizeof(v));
    v.kind = kind;
    v.zone = 41;
    v.phase = 7;
    v.character = character;
    v.count = count;
    v.klass = WL3_CQ_ATTACK;
    v.behind = behind;
    v.place = place;
    if (kind == WL3_CQ_V_DROPPED) v.reason = WL3_CQ_R_GONE;
    CHECK(wl3_cq_encode(wire, &v));
    receive_verdict(NULL, wire, sizeof(wire));
}
static void guest_clicks(const character *who) {
    ret_rva = ATTACK_CLICK_RET;
    cmd_attack_detour(a_input, who->go, enemy.go, 0, 0, 0, 0, 0, 0, 0, 0, 0, NULL);
}
static void gates_guest(void) {
    fobj *done;
    bool threw = false;
    reset("gates: on a guest a character with a click the host hasn't answered is busy: CanCommandPC says no for it, not for another", GUEST_A);
    guest_clicks(&a_pc);
    CHECK(!can_command_detour(input_manager, a_pc.mob, NULL) && can_command_detour(input_manager, a_pc2.mob, NULL) && calls[H_CAN_COMMAND] == 2);
    CHECK(logged("net=21 is busy (a command of its, or on the host its member's End Turn, waits); InputManager$$CanCommandPC says no for it"));
    scenario = "gates: the action bar's test says no for the selected busy character, End Turn's stays live, an unknown caller's is gated with a line";
    F(void *, input_manager, INPUT_SELECTED_PC) = a_pc.mob;
    ret_rva = 0x95A8A1u + 5u;
    CHECK(!can_activate_detour(NULL));
    ret_rva = 0x95A9A1u + 5u;
    CHECK(can_activate_detour(NULL));
    F(void *, input_manager, INPUT_SELECTED_PC) = a_pc2.mob;
    ret_rva = 0x4242;
    CHECK(can_activate_detour(NULL) && !logged("unclassified RVA 0x4242"));
    F(void *, input_manager, INPUT_SELECTED_PC) = a_pc.mob;
    CHECK(!can_activate_detour(NULL) && logged("CanActivateRightNow called from unclassified RVA 0x4242 says no"));
    activate_answer = false;
    ret_rva = 0x95A9A1u + 5u;
    CHECK(!can_activate_detour(NULL));
    activate_answer = true;
    F(void *, input_manager, INPUT_SELECTED_PC) = a_pc2.mob;
    ret_rva = 0x95A8A1u + 5u;
    CHECK(can_activate_detour(NULL));
    scenario = "gates: the equip check blocks it, with the game's own text where the caller shows one";
    CHECK(equip_blocked_detour(NULL, a_pc.mob, false, false, true, false, NULL) && errors == 1 && !strcmp(error_text[0], "ui text 0x93C"));
    CHECK(equip_blocked_detour(NULL, a_pc.mob, false, true, true, false, NULL) && errors == 2 && !strcmp(error_text[1], "ui text 0x9DB"));
    CHECK(equip_blocked_detour(NULL, a_pc.mob, true, false, false, true, NULL) && errors == 2 && calls[H_EQUIP_BLOCKED] == 0);
    CHECK(!equip_blocked_detour(NULL, a_pc2.mob, false, false, true, false, NULL) && calls[H_EQUIP_BLOCKED] == 1 && errors == 2);
    scenario = "gates: at the equip RPC's apply it answers as the game does, so the item its peer took isn't lost";
    client_equip_checks = true;
    CHECK(client_equip_detour(equipment_of(&a_pc), NULL, 1, false, false, NULL) && !inner_blocked && calls[H_EQUIP_BLOCKED] == 2 && applying == 0);
    scenario = "gates: an exception out of the apply leaves the check gating again";
    client_equip_throws = true;
    __try {
        client_equip_detour(equipment_of(&a_pc), NULL, 1, false, false, NULL);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        threw = true;
    }
    client_equip_throws = false;
    CHECK(threw && applying == 0 && equip_blocked_detour(NULL, a_pc.mob, false, false, false, false, NULL));
    scenario = "gates: the weapon swap answers its callback false and calls nothing";
    done = obj(K_DELEGATE);
    swap_detour(equipment_of(&a_pc), done, NULL);
    CHECK(calls[H_SWAP] == 0 && delegate_calls == 1 && !delegate_arg);
    swap_detour(equipment_of(&a_pc), NULL, NULL);
    swap_detour(equipment_of(&a_pc2), done, NULL);
    CHECK(calls[H_SWAP] == 1 && delegate_calls == 1);
    scenario = "gates: the mod window's apply is cancelled with the cue; another character's goes on to the method's entry";
    apply_mods_call(mod_window_for(&a_pc), NULL);
    CHECK(mods_applied == 0 && printed_over(&a_pc, "Action cancelled: character is busy"));
    {
        fobj *w = mod_window_for(&a_pc2);
        apply_mods_call(w, NULL);
        CHECK(mods_applied == 1 && mods_window == w);
    }
    scenario = "gates: the host's started verdict frees it";
    verdict_to_guest(WL3_CQ_V_STARTED, 21, 1, 0, 0);
    CHECK(can_command_detour(input_manager, a_pc.mob, NULL) && !equip_blocked_detour(NULL, a_pc.mob, false, false, true, false, NULL));
    scenario = "gates: an open count from a fight whose phase has ended here, or for a character now in another fight, doesn't make it busy";
    guest_clicks(&a_pc);
    phase_on = false;
    CHECK(can_command_detour(input_manager, a_pc.mob, NULL));
    phase_on = true;
    other_on = true;
    F(void *, a_pc.mob, MOB_ZONE) = other_zone;
    CHECK(can_command_detour(input_manager, a_pc.mob, NULL));
    F(void *, a_pc.mob, MOB_ZONE) = zone;
    CHECK(!can_command_detour(input_manager, a_pc.mob, NULL));
    scenario = "gates: another player's characters are never busy here";
    CHECK(can_command_detour(input_manager, b_pc.mob, NULL) && can_command_detour(input_manager, host_pc.mob, NULL));
    scenario = "gates: with the feature off nothing is busy";
    feature_on = false;
    CHECK(can_command_detour(input_manager, a_pc.mob, NULL));
}
static void gates_host(void) {
    fobj *act;
    reset("gates: on the host its character with a click queued is busy; a running one is the game's own to judge", HOST);
    act = a_attack_running();
    CHECK(!host_clicks_attack(&host_pc, &enemy));
    CHECK(!can_command_detour(input_manager, host_pc.mob, NULL) && can_command_detour(input_manager, host_pc2.mob, NULL));
    scenario = "gates: a guest's characters aren't gated on the host";
    guest_sends(WL3_CQ_E_ATTACK, a_input, &a_pc2, &enemy);
    CHECK(can_command_detour(input_manager, a_pc2.mob, NULL));
    scenario = "gates: the host's own release asks CanCommandPC through its gate, which passes it";
    action_ends(&a_pc, act);
    tick_now();
    CHECK(calls[CMD(ATTACK)] == 1 && can_command_calls >= 2 && can_command_detour(input_manager, host_pc.mob, NULL));

    reset("gates: on the host, while its End Turn waits, every character of its member is busy (End Turn's button stays live); after it they aren't", HOST);
    CHECK(host_clicks_attack(&host_pc, &enemy));
    act = rpc_adds(&host_pc, A_ATTACK);
    CHECK(can_command_detour(input_manager, host_pc2.mob, NULL) && queue_ops->defer_end(zone, HOST));
    CHECK(!can_command_detour(input_manager, host_pc2.mob, NULL) && !can_command_detour(input_manager, host_pc.mob, NULL));
    F(void *, input_manager, INPUT_SELECTED_PC) = host_pc2.mob;
    ret_rva = 0x95A8A1u + 5u;
    CHECK(!can_activate_detour(NULL));
    ret_rva = 0x95A9A1u + 5u;
    CHECK(can_activate_detour(NULL));
    CHECK(equip_blocked_detour(NULL, host_pc2.mob, false, false, false, false, NULL) && can_command_detour(input_manager, a_pc.mob, NULL));
    action_ends(&host_pc, act);
    tick_now();
    CHECK(end_deferred_calls == 1 && end_deferred_faction == HOST && can_command_detour(input_manager, host_pc2.mob, NULL));
}

/* The re-check at release, for abilities, items, a weapon's area and interactions, with the game's own tests on the host's
 * copy. */
static void rechecks(void) {
    fobj *act, *door = NULL;
    reset("re-check: a queued ability the host's copy no longer has drops as could not start", HOST);
    act = a_attack_running();
    guest_sends(WL3_CQ_E_ABILITY_ATTACK, b_input, &b_pc, &enemy);
    ability_answer = NULL;
    action_ends(&a_pc, act);
    tick_now();
    CHECK(calls[INV(ABILITY_ATTACK)] == 0 && ability_calls == 1 && ability_hash_asked == 200 && last_to(b_conn)->v.kind == WL3_CQ_V_DROPPED &&
          last_to(b_conn)->v.reason == WL3_CQ_R_REPLAY);
    reset("re-check: one it can't activate drops with the game's reason", HOST);
    act = a_attack_running();
    guest_sends(WL3_CQ_E_ABILITY_MELEE, b_input, &b_pc, &enemy);
    ability_answer->can_activate = false;
    ability_answer->use_reason = 2;
    action_ends(&a_pc, act);
    tick_now();
    CHECK(calls[INV(ABILITY_MELEE)] == 0 && last_to(b_conn)->v.kind == WL3_CQ_V_DROPPED && last_to(b_conn)->v.reason == wl3_cq_use_reason(2));
    CHECK(logged("ability-cooldown") && ability_calls == 1);
    reset("re-check: one it can activate runs", HOST);
    act = a_attack_running();
    guest_sends(WL3_CQ_E_ABILITY_AREA, b_input, &b_pc, &enemy);
    action_ends(&a_pc, act);
    tick_now();
    CHECK(calls[INV(ABILITY_AREA)] == 1 && ability_calls == 1 && ability_hash_asked == 200 && can_attack_calls == 0);
    reset("re-check: the host's own queued ability shows the game's text for its reason", HOST);
    act = a_attack_running();
    ret_rva = 0xBC1EADu + 5u;
    cmd_ability_attack_detour(host_input, 4321, host_pc.go, enemy.go, false, NULL);
    ability_answer->can_activate = false;
    ability_answer->use_reason = 1;
    action_ends(&a_pc, act);
    tick_now();
    CHECK(calls[CMD(ABILITY_ATTACK)] == 0 && ability_hash_asked == 4321 && printed_over(&host_pc, "Action cancelled: ability reason 1"));
    reset("re-check: an item's ability is found by its inventory slot; with the item gone it drops as missing its item", HOST);
    act = a_attack_running();
    guest_sends(WL3_CQ_E_ABILITY_ATTACK_ITEM, b_input, &b_pc, &enemy);
    ability_answer = NULL;
    action_ends(&a_pc, act);
    tick_now();
    CHECK(calls[INV(ABILITY_ATTACK_ITEM)] == 0 && item_ability_calls == 1 && ability_calls == 0 && ability_from_item_asked && ability_slot_asked == 200 &&
          ability_hash_asked == 200);
    CHECK(last_to(b_conn)->v.reason == wl3_cq_use_reason(9) && logged("ability-item"));
    reset("re-check: the host's own item ability with its item gone shows \"could not start\": the game has no text for that reason", HOST);
    act = a_attack_running();
    ret_rva = 0x7E75EFu + 5u;
    cmd_ability_attack_item_detour(host_input, 55, host_pc.go, enemy.go, false, 7, NULL);
    ability_answer = NULL;
    action_ends(&a_pc, act);
    tick_now();
    CHECK(calls[CMD(ABILITY_ATTACK_ITEM)] == 0 && printed_over(&host_pc, "Action cancelled: could not start") && sounds == 1);
    reset("re-check: one CanActivate refuses with no reason drops as could not start", HOST);
    act = a_attack_running();
    guest_sends(WL3_CQ_E_ABILITY_ATTACK, b_input, &b_pc, &enemy);
    ability_answer->can_activate = false;
    ability_answer->use_reason = 0;
    action_ends(&a_pc, act);
    tick_now();
    CHECK(calls[INV(ABILITY_ATTACK)] == 0 && last_to(b_conn)->v.kind == WL3_CQ_V_DROPPED && last_to(b_conn)->v.reason == WL3_CQ_R_REPLAY);
    reset("re-check: a GetAbility call that throws can't say no: the command runs", HOST);
    act = a_attack_running();
    guest_sends(WL3_CQ_E_ABILITY_ATTACK, b_input, &b_pc, &enemy);
    ability_throws = true;
    action_ends(&a_pc, act);
    tick_now();
    CHECK(calls[INV(ABILITY_ATTACK)] == 1 && ability_calls == 1);
    reset("re-check: the host's own weapon area attack is asked at its aim", HOST);
    act = a_attack_running();
    {
        v3 impact = {1, 2, 3}, aim = {7, 8, 9};
        ret_rva = 0xBC1CB1u + 5u;
        cmd_area_attack_detour(host_input, host_pc.go, &impact, &aim, obj(K_GOS), 1, 0, 0, 1, 4, 0, 1, 12, NULL);
        action_ends(&a_pc, act);
        tick_now();
        CHECK(can_attack_calls == 1 && can_attack_target == NULL && !memcmp(can_attack_aim, &aim, sizeof(aim)) && calls[CMD(AREA_ATTACK)] == 1);
    }
    reset("re-check: the host's own item ability asks by its slot too", HOST);
    act = a_attack_running();
    ret_rva = 0x7E75EFu + 5u;
    cmd_ability_attack_item_detour(host_input, 55, host_pc.go, enemy.go, false, 7, NULL);
    action_ends(&a_pc, act);
    tick_now();
    CHECK(calls[CMD(ABILITY_ATTACK_ITEM)] == 1 && item_ability_calls == 1 && ability_hash_asked == 55 && ability_slot_asked == 7);
    reset("re-check: a weapon's area attack is asked at its aim with no target; the game's refusal drops it", HOST);
    act = a_attack_running();
    guest_sends(WL3_CQ_E_AREA_ATTACK, b_input, &b_pc, &enemy);
    b_pc.mob->attack_reason = WL3_CQ_G_OUT_OF_RANGE;
    action_ends(&a_pc, act);
    tick_now();
    {
        unsigned char aim[sizeof(v3)];
        for (unsigned k = 0; k < sizeof(aim); ++k) aim[k] = (unsigned char)(0x20 + k);
        CHECK(can_attack_calls == 1 && can_attack_target == NULL && !memcmp(can_attack_aim, aim, sizeof(aim)) && calls[INV(AREA_ATTACK)] == 0);
    }
    CHECK(last_to(b_conn)->v.kind == WL3_CQ_V_DROPPED && last_to(b_conn)->v.reason == WL3_CQ_G_OUT_OF_RANGE);
    reset("re-check: an interaction the character can't reach drops as out of reach, one it can't do in reach as can't interact", HOST);
    door = make_object(97, false, 0);
    door->interactable = obj(K_INTERACTABLE);
    act = a_attack_running();
    guest_sends_at(WL3_CQ_E_INTERACT, b_input, &b_pc, 97);
    b_pc.mob->can_interact = false;
    b_pc.mob->out_of_range = true;
    action_ends(&a_pc, act);
    tick_now();
    CHECK(interact_calls == 1 && interact_with == door->interactable && calls[INV(INTERACT)] == 0 && last_to(b_conn)->v.reason == WL3_CQ_R_OUT_OF_REACH);
    reset("re-check: the host's own interaction it can't do in reach shows the game's own text", HOST);
    door = make_object(97, false, 0);
    door->interactable = obj(K_INTERACTABLE);
    act = a_attack_running();
    {
        v3 at = {1, 2, 3};
        ret_rva = 0xBCF4DFu + 5u;
        cmd_interact_detour(host_input, host_pc.go, door, 2, &at, 6, NULL);
    }
    host_pc.mob->can_interact = false;
    action_ends(&a_pc, act);
    tick_now();
    CHECK(calls[CMD(INTERACT)] == 0 && printed_over(&host_pc, "Action cancelled: ui text 0x12E"));
    reset("re-check: an object with no Interactable is the game's to judge; one the character can reach runs", HOST);
    door = make_object(97, false, 0);
    act = a_attack_running();
    guest_sends_at(WL3_CQ_E_INTERACT, b_input, &b_pc, 97);
    b_pc.mob->can_interact = false;
    action_ends(&a_pc, act);
    tick_now();
    CHECK(interact_calls == 0 && calls[INV(INTERACT)] == 1);
    reset("re-check: a conversation the character can't reach drops as out of reach, asked for the Npc", HOST);
    npc.mob->npc = true;
    act = a_attack_running();
    guest_sends(WL3_CQ_E_CONVERSATION, b_input, &b_pc, &npc);
    b_pc.mob->can_interact = false;
    action_ends(&a_pc, act);
    tick_now();
    CHECK(talk_calls == 1 && interact_with == npc.mob && calls[INV(CONVERSATION)] == 0 && last_to(b_conn)->v.reason == WL3_CQ_R_OUT_OF_REACH);
    b_pc.mob->can_interact = true;
    reset("re-check: a conversation it can reach runs", HOST);
    npc.mob->npc = true;
    act = a_attack_running();
    guest_sends(WL3_CQ_E_CONVERSATION, b_input, &b_pc, &npc);
    action_ends(&a_pc, act);
    tick_now();
    CHECK(talk_calls == 1 && calls[INV(CONVERSATION)] == 1);
    reset("re-check: a guest hears an ability's or an interaction's refusal with the game's own text", GUEST_A);
    cancelled(a_pc.mob, wl3_cq_use_reason(5));
    cancelled(a_pc.mob, WL3_CQ_R_OUT_OF_REACH);
    CHECK(printed_over(&a_pc, "Action cancelled: ability reason 5") && printed_over(&a_pc, "Action cancelled: ui text 0x158") && sounds == 2);
}

static void label(void) {
    fobj *act;
    reset("label: the queue gives combat_waiting_label its text; with nothing queued there is none", HOST);
    CHECK(queued_provider == queued_text && queued_provider() == NULL);
    scenario = "label: the host's click queued behind A's attack: \"Queued behind <A's character>'s action...\", refreshed when it changes";
    act = a_attack_running();
    host_clicks_attack(&host_pc, &enemy);
    tick_now();
    CHECK(queued_provider() && !strcmp(queued_provider(), "Queued behind Name 21's action...") && label_updates == 1);
    tick_now();
    CHECK(label_updates == 1);
    action_ends(&a_pc, act);
    tick_now();
    CHECK(queued_provider() == NULL && label_updates == 2);
    reset("label: a fight that ends with the host's click queued behind A's character, then the next fight's queue behind it, shows the label again", HOST);
    act = a_attack_running();
    host_clicks_attack(&host_pc, &enemy);
    tick_now();
    CHECK(label_updates == 1 && !strcmp(label_shown, "Queued behind Name 21's action..."));
    phase_on = false;
    wl3_combat_waiting_label(0); /* combat_phase_hud's ask at the phase's end, before the queue's tick */
    tick_now();
    CHECK(fights[0].zone == 0 && label_updates == 2 && !label_shown[0]);
    action_ends(&a_pc, act);
    phase = wl3_phase_begin(9, 1, HOST, wl3_phase_bit(HOST) | wl3_phase_bit(GUEST_A) | wl3_phase_bit(GUEST_B), 0, false);
    phase_on = true;
    guest_sends(WL3_CQ_E_ATTACK, a_input, &a_pc, &enemy);
    rpc_adds(&a_pc, A_ATTACK);
    host_clicks_attack(&host_pc, &enemy);
    tick_now();
    CHECK(label_updates == 3 && !strcmp(label_shown, "Queued behind Name 21's action..."));
    reset("label: a fight cleaned up with the host's click queued behind A's character takes the label down, and the next wait behind it shows it again", HOST);
    guest_sends(WL3_CQ_E_ATTACK, a_input, &a_pc, &enemy);
    rpc_adds(&a_pc, A_ATTACK);
    host_clicks_attack(&host_pc, &enemy);
    tick_now();
    CHECK(label_updates == 1 && label_shown[0]);
    queue_ops->forget(zone);
    CHECK(label_updates == 2 && !label_shown[0]);
    guest_sends(WL3_CQ_E_ATTACK, a_input, &a_pc, &enemy);
    rpc_adds(&a_pc, A_ATTACK);
    host_clicks_attack(&host_pc, &enemy);
    tick_now();
    CHECK(label_updates == 3 && !strcmp(label_shown, "Queued behind Name 21's action..."));
    reset("label: a fight retired from another fight's tick takes the label down", HOST);
    guest_sends(WL3_CQ_E_ATTACK, a_input, &a_pc, &enemy);
    rpc_adds(&a_pc, A_ATTACK);
    host_clicks_attack(&host_pc, &enemy);
    tick_now();
    phase_on = false;
    other_on = true;
    queue_ops->tick(other_zone, &other_phase, 77);
    CHECK(fights[0].zone == 0 && label_updates == 2 && !label_shown[0]);
    reset("label: behind an enemy's attack it names the enemy, as the game names it", HOST);
    rpc_adds(&enemy, A_ATTACK);
    host_clicks_attack(&host_pc, &enemy);
    tick_now();
    CHECK(queued_provider() && !strcmp(queued_provider(), "Queued behind Name 91's action..."));
    reset("label: a held conversation's wait names the PC it waits for, not the NPC it's on", HOST);
    add_action_detour(npc.aib, wait_for(a_pc.mob), NULL);
    host_clicks_attack(&host_pc, &enemy);
    tick_now();
    CHECK(queued_provider() && !strcmp(queued_provider(), "Queued behind Name 21's action..."));
    reset("label: on a guest its QUEUED verdicts name what its first queued command waits behind, until a terminal verdict", GUEST_A);
    guest_clicks(&a_pc);
    guest_clicks(&a_pc2);
    verdict_to_guest(WL3_CQ_V_QUEUED, 22, 1, 11, 2);
    verdict_to_guest(WL3_CQ_V_QUEUED, 21, 1, 31, 1);
    CHECK(queued_provider() && !strcmp(queued_provider(), "Queued behind Name 31's action...") && label_updates == 2);
    verdict_to_guest(WL3_CQ_V_STARTED, 21, 1, 0, 0);
    CHECK(queued_provider() && !strcmp(queued_provider(), "Queued behind Name 11's action...") && label_updates == 3);
    verdict_to_guest(WL3_CQ_V_DROPPED, 22, 1, 0, 0);
    CHECK(queued_provider() == NULL && label_updates == 4);
    scenario = "label: a new click whose count a stale cue names (a new input object starts the counts over) shows nothing until its verdict";
    {
        fobj *again = obj(K_INPUT);
        ret_rva = ATTACK_CLICK_RET;
        verdict_to_guest(WL3_CQ_V_QUEUED, 21, 1, 31, 1);
        cmd_attack_detour(again, a_pc.go, enemy.go, 0, 0, 0, 0, 0, 0, 0, 0, 0, NULL);
        CHECK(wl3_cq_block_open(&blocks, 21) == 1 && queued_provider() == NULL);
        verdict_to_guest(WL3_CQ_V_STARTED, 21, 1, 0, 0);
    }
    scenario = "label: a cue whose fight's phase has ended here names nothing";
    guest_clicks(&a_pc);
    verdict_to_guest(WL3_CQ_V_QUEUED, 21, 1, 31, 1);
    CHECK(queued_provider() != NULL);
    phase_on = false;
    CHECK(queued_provider() == NULL);
    reset("label: on a guest a fight cleaned up with a click queued behind a character takes the label down, and the next wait behind that character shows it again", GUEST_A);
    guest_clicks(&a_pc);
    verdict_to_guest(WL3_CQ_V_QUEUED, 21, 1, 31, 1);
    CHECK(label_updates == 1 && !strcmp(label_shown, "Queued behind Name 31's action..."));
    phase_on = false;
    queue_ops->forget(zone);
    CHECK(label_updates == 2 && !label_shown[0]);
    phase_on = true;
    guest_clicks(&a_pc2);
    verdict_to_guest(WL3_CQ_V_QUEUED, 22, 1, 31, 1);
    CHECK(label_updates == 3 && !strcmp(label_shown, "Queued behind Name 31's action..."));
}

static void *observed_mob, *observed_action;
static int observed;
static bool observed_held;
static void observe_attack(void *mob, void *action, bool held) {
    observed_mob = mob;
    observed_action = action;
    observed_held = held;
    ++observed;
}
static void other_observer(void *mob, void *action, bool held) { (void)mob, (void)action, (void)held; }
static void attack_observer(void) {
    fobj *act;
    reset("attack observer: on a guest, each attack added to its copy of a character, and no other action", GUEST_A);
    CHECK(wl3_combat_queue_set_attack_added_observer(observe_attack));
    observed = 0;
    act = rpc_adds(&a_pc, A_ATTACK);
    CHECK(observed == 1 && observed_mob == a_pc.mob && observed_action == act && calls[H_ADD] == 1);
    rpc_adds(&a_pc, A_OTHER);
    rpc_adds(&b_pc, A_TALK);
    CHECK(observed == 1 && calls[H_ADD] == 3);
    CHECK(!observed_held);
    reset("attack observer: on the host, with no phase too, and none of its attacks held", HOST);
    phase_on = false;
    act = rpc_adds(&enemy, A_ATTACK);
    CHECK(observed == 2 && observed_mob == enemy.mob && observed_action == act && !observed_held);
    reset("attack observer: on the host, held for the attack the queue credits to the running command; not for a hold, as the "
          "end-of-turn Prepare's attack is", HOST);
    observed = 0;
    CHECK(guest_sends(WL3_CQ_E_ATTACK, a_input, &a_pc, &enemy));
    act = rpc_adds(&a_pc, A_ATTACK);
    CHECK(observed == 1 && observed_action == act && observed_held);
    act = rpc_adds(&b_pc, A_ATTACK);
    CHECK(observed == 2 && observed_action == act && !observed_held);
    reset("attack observer: on a guest, held while its own send for the character has no terminal verdict", GUEST_A);
    observed = 0;
    guest_clicks(&a_pc);
    rpc_adds(&a_pc, A_ATTACK);
    CHECK(observed == 1 && observed_held);
    rpc_adds(&a_pc2, A_ATTACK);
    CHECK(observed == 2 && !observed_held);
    verdict_to_guest(WL3_CQ_V_STARTED, a_pc.mob->net, 1, 0, 0);
    rpc_adds(&a_pc, A_ATTACK);
    CHECK(observed == 3 && !observed_held);
    reset("attack observer: none while the queue is inactive", HOST);
    feature_on = false;
    observed = 0;
    rpc_adds(&host_pc, A_ATTACK);
    CHECK(observed == 0 && calls[H_ADD] == 1);
    CHECK(wl3_combat_queue_set_attack_added_observer(NULL));
    scenario = "attack observer: one at a time; the same one again or NULL is taken";
    CHECK(wl3_combat_queue_set_attack_added_observer(observe_attack) && wl3_combat_queue_set_attack_added_observer(observe_attack));
    CHECK(!wl3_combat_queue_set_attack_added_observer(other_observer));
    CHECK(wl3_combat_queue_set_attack_added_observer(NULL) && wl3_combat_queue_set_attack_added_observer(other_observer) &&
          wl3_combat_queue_set_attack_added_observer(NULL));
}
static int actions_seen;
static void *action_mob, *action_seen;
static void observe_action(void *mob, void *action) {
    ++actions_seen;
    action_mob = mob;
    action_seen = action;
}
static void other_action_observer(void *mob, void *action) { (void)mob, (void)action; }
static void action_observer(void) {
    fobj *act;
    reset("action observer: every action added to any mob's actions, on a guest and on the host, with or without a phase", GUEST_A);
    CHECK(wl3_combat_queue_set_action_added_observer(observe_action));
    actions_seen = 0;
    act = rpc_adds(&a_pc, A_OTHER);
    CHECK(actions_seen == 1 && action_mob == a_pc.mob && action_seen == act && calls[H_ADD] == 1);
    rpc_adds(&b_pc, A_TALK);
    rpc_adds(&a_pc, A_ATTACK);
    CHECK(actions_seen == 3 && calls[H_ADD] == 3);
    reset("action observer: on the host", HOST);
    phase_on = false;
    act = rpc_adds(&enemy, A_ATTACK);
    CHECK(actions_seen == 4 && action_mob == enemy.mob && action_seen == act);
    reset("action observer: none while the queue is inactive", HOST);
    feature_on = false;
    rpc_adds(&host_pc, A_OTHER);
    CHECK(actions_seen == 4 && calls[H_ADD] == 1);
    scenario = "action observer: one at a time; the same one again or NULL is taken";
    CHECK(wl3_combat_queue_set_action_added_observer(observe_action));
    CHECK(!wl3_combat_queue_set_action_added_observer(other_action_observer));
    CHECK(wl3_combat_queue_set_action_added_observer(NULL) && wl3_combat_queue_set_action_added_observer(other_action_observer) &&
          wl3_combat_queue_set_action_added_observer(NULL));
}
static int interacts_seen;
static void *interact_mob_seen, *interact_with_seen;
static int32_t interact_type_seen;
static bool interact_runs_seen, interact_ran_first;
static void observe_interact(void *mob, void *with, int32_t type, bool runs_now) {
    ++interacts_seen;
    interact_mob_seen = mob;
    interact_with_seen = with;
    interact_type_seen = type;
    interact_runs_seen = runs_now;
    interact_ran_first = calls[CMD(INTERACT)] != 0;
}
static void other_interact_observer(void *mob, void *with, int32_t type, bool runs_now) {
    (void)mob, (void)with, (void)type, (void)runs_now;
}
static void interact_observer(void) {
    v3 at = {1, 2, 3};
    fobj *door, *act;
    reset("interact observer: a guest's click, seen with its objects and type as sent, before it runs", GUEST_A);
    CHECK(wl3_combat_queue_set_interact_observer(observe_interact));
    interacts_seen = 0;
    door = make_object(97, false, 0);
    ret_rva = 0xBCF4DFu + 5u;
    cmd_interact_detour(a_input, a_pc.go, door, 2, &at, 6, NULL);
    CHECK(interacts_seen == 1 && interact_mob_seen == a_pc.go && interact_with_seen == door && interact_type_seen == 2 && interact_runs_seen &&
          !interact_ran_first && calls[CMD(INTERACT)] == 1);
    reset("interact observer: the host's own click held in a phase is seen as not sent; its replay is seen as sent", HOST);
    door = make_object(97, false, 0);
    door->interactable = obj(K_INTERACTABLE);
    act = a_attack_running();
    ret_rva = 0xBCF4DFu + 5u;
    cmd_interact_detour(host_input, host_pc.go, door, 2, &at, 6, NULL);
    CHECK(interacts_seen == 2 && interact_with_seen == door && !interact_runs_seen && calls[CMD(INTERACT)] == 0);
    action_ends(&a_pc, act);
    tick_now();
    CHECK(interacts_seen == 3 && interact_runs_seen && calls[CMD(INTERACT)] == 1);
    reset("interact observer: none while the queue is inactive; the click runs as in the base game", GUEST_A);
    feature_on = false;
    door = make_object(97, false, 0);
    cmd_interact_detour(a_input, a_pc.go, door, 2, &at, 6, NULL);
    CHECK(interacts_seen == 3 && calls[CMD(INTERACT)] == 1);
    scenario = "interact observer: one at a time; the same one again or NULL is taken";
    CHECK(wl3_combat_queue_set_interact_observer(observe_interact));
    CHECK(!wl3_combat_queue_set_interact_observer(other_interact_observer));
    CHECK(wl3_combat_queue_set_interact_observer(NULL) && wl3_combat_queue_set_interact_observer(other_interact_observer) &&
          wl3_combat_queue_set_interact_observer(NULL));
}
static int receipts_seen, receipt_sender_seen;
static void *receipt_mob_seen, *receipt_with_seen;
static bool receipt_runs_seen, receipt_ran_first;
static void observe_receipt(void *mob, void *with, int sender, bool runs_now) {
    ++receipts_seen;
    receipt_mob_seen = mob;
    receipt_with_seen = with;
    receipt_sender_seen = sender;
    receipt_runs_seen = runs_now;
    receipt_ran_first = calls[H_INV + WL3_CQ_E_INTERACT] != 0;
}
static void other_receipt_observer(void *mob, void *with, int sender, bool runs_now) { (void)mob, (void)with, (void)sender, (void)runs_now; }
static void interact_receipt_observer(void) {
    fobj *door, *act;
    reset("receipt observer: a guest's interaction on the host, seen with its objects and sender before it runs", HOST);
    CHECK(wl3_combat_queue_set_interact_receipt_observer(observe_receipt));
    receipts_seen = 0;
    door = make_object(97, false, 0);
    CHECK(guest_sends_at(WL3_CQ_E_INTERACT, a_input, &a_pc, door->net));
    CHECK(receipts_seen == 1 && receipt_mob_seen == a_pc.go && receipt_with_seen == door && receipt_sender_seen == GUEST_A && receipt_runs_seen &&
          !receipt_ran_first);
    reset("receipt observer: one held behind a running command is seen as not run; its replay isn't seen again", HOST);
    door = make_object(97, false, 0);
    door->interactable = obj(K_INTERACTABLE);
    act = a_attack_running();
    CHECK(!guest_sends_at(WL3_CQ_E_INTERACT, b_input, &b_pc, door->net));
    CHECK(receipts_seen == 2 && receipt_mob_seen == b_pc.go && receipt_with_seen == door && receipt_sender_seen == GUEST_B && !receipt_runs_seen);
    action_ends(&a_pc, act);
    tick_now();
    CHECK(calls[H_INV + WL3_CQ_E_INTERACT] == 1 && receipts_seen == 2);
    reset("receipt observer: bytes that name no object are seen with no objects", HOST);
    CHECK(guest_sends_at(WL3_CQ_E_INTERACT, a_input, &a_pc, 0) && receipts_seen == 3 && receipt_mob_seen == a_pc.go && !receipt_with_seen);
    reset("receipt observer: not for the host's own connection", HOST);
    door = make_object(97, false, 0);
    CHECK(guest_sends_at(WL3_CQ_E_INTERACT, host_input, &host_pc, door->net) && receipts_seen == 3);
    reset("receipt observer: not on a guest", GUEST_A);
    door = make_object(97, false, 0);
    CHECK(guest_sends_at(WL3_CQ_E_INTERACT, a_input, &a_pc, door->net) && receipts_seen == 3);
    reset("receipt observer: not while the queue is inactive", HOST);
    feature_on = false;
    door = make_object(97, false, 0);
    CHECK(guest_sends_at(WL3_CQ_E_INTERACT, a_input, &a_pc, door->net) && receipts_seen == 3);
    scenario = "receipt observer: one at a time; the same one again or NULL is taken";
    CHECK(wl3_combat_queue_set_interact_receipt_observer(observe_receipt));
    CHECK(!wl3_combat_queue_set_interact_receipt_observer(other_receipt_observer));
    CHECK(wl3_combat_queue_set_interact_receipt_observer(NULL) && wl3_combat_queue_set_interact_receipt_observer(other_receipt_observer) &&
          wl3_combat_queue_set_interact_receipt_observer(NULL));
}
static void counts_of(void) {
    reset("count_of: on a guest, its own last held send's count; its sent-as-count line is an info line", GUEST_A);
    CHECK(wl3_combat_queue_count_of(a_pc.mob->net, GUEST_A) == 0);
    guest_clicks(&a_pc);
    CHECK(wl3_combat_queue_count_of(a_pc.mob->net, GUEST_A) == 1 && wl3_combat_queue_count_of(a_pc2.mob->net, GUEST_A) == 0);
    CHECK(logged("combat_queue: CallCmdAttack for net=21 sent as count 1; 1 open") && !logged_at_debug("sent as count"));
    guest_clicks(&a_pc);
    CHECK(wl3_combat_queue_count_of(a_pc.mob->net, GUEST_A) == 2 && logged("sent as count 2; 2 open") && !logged_at_debug("sent as count"));
    feature_on = false;
    CHECK(wl3_combat_queue_count_of(a_pc.mob->net, GUEST_A) == 0);
    reset("count_of: on the host, the count of the last arrival for that guest's faction; 0 for the other guest, faction 0 and inactive", HOST);
    CHECK(guest_sends(WL3_CQ_E_ATTACK, a_input, &a_pc, &enemy));
    CHECK(wl3_combat_queue_count_of(a_pc.mob->net, GUEST_A) == 1);
    CHECK(wl3_combat_queue_count_of(a_pc.mob->net, GUEST_B) == 0 && wl3_combat_queue_count_of(a_pc.mob->net, HOST) == 0);
    CHECK(wl3_combat_queue_count_of(0, GUEST_A) == 0);
    feature_on = false;
    CHECK(wl3_combat_queue_count_of(a_pc.mob->net, GUEST_A) == 0);
}
int main(int argc, char **argv) {
    setvbuf(stdout, NULL, _IONBF, 0);
    sites(argc > 1 ? argv[1] : NULL);
    post();
    off();
    guest_runs_at_once();
    arrival_rechecks();
    queued_and_replayed();
    resend();
    free_test();
    drops();
    targets();
    refusals();
    holds();
    conversations();
    backstops();
    clicks();
    decode_failure();
    guests();
    merges_and_cleanup();
    held_changes();
    rechecks();
    end_turn_waits();
    prepares();
    gates_guest();
    gates_host();
    label();
    attack_observer();
    action_observer();
    counts_of();
    interact_observer();
    interact_receipt_observer();
    if (failures) return 1;
    printf("PASS combat_queue_runtime (%d checks): the 49 sites and 2 patched calls at the tables' RVAs, their windows unique in GameAssembly.dll; the "
           "binding (the InputManager singleton's field found once through its chain, or the feature off); with no phase (or the feature off) every detour calls its "
           "original once with its own arguments; a guest's command that would run at once re-checked first on the host's copy (short AP, "
           "a reload at 0, a free attack at 0, the game's reason, a target down; dropped as at a release and heard so on the guest; the host's "
           "own click not re-checked); a guest's command runs at once or is kept and replayed through its entry with its "
           "bytes, a host click through CallCmd* with its arguments (the tail jumps by their own rows); the free test (CanCommandPC "
           "for every Pc, the Kodiak included, asked only when a start can happen, a busy character passed over, one that throws "
           "taken as busy and logged once per command, the action state for a character that isn't a Pc or with no InputManager); the "
           "re-check (a dead or despawned target, a destroyed host target, a barrel, a target with no Targetable, the game's "
           "reason and text, a melee walk, a reload's AP, an ability as the RPC finds it and the action bar's test with the game's reason and "
           "text (or \"could not start\" where the game has none), no reason, a throwing GetAbility, an item's by its slot, a weapon's area at its aim, the host's "
           "too, an interaction's or a conversation's reach), drops while queued (down, moved, an ended member, a guest who left), a "
           "throwing replay (the tick's other effects still applied), the phase's end; refusals (busy, moves and equipment, an ended member) and the equips that pass; "
           "holds, conversation waits found by their PC (or, with none, by the mob they're on) and their bounds, also through a merge; no stale cue after a "
           "throwing replay; the backstops; unclassified callers and jumps; a decode "
           "failure's count; a guest's counts, open counts, cue and move guard; merges (held changes carried, a move refused for a member that joined ended); "
           "a carried change its new fight passes; the cleanup (a held mod fitted, the others refused); held moves and changes (run after "
           "their command with their bytes, refused or fitted past the wait, an ending member's move, a player who left (a mod of theirs fitted "
           "through the host's own input), a throwing "
           "replay, no room, the phase's end); End Turn's wait through combat_phase (once its member's standing characters have settled or at the bound, "
           "once, dropped when the member ends otherwise or the phase ends, combat_phase told and the cause logged); "
           "the game's end-of-turn Prepare (its attack a hold that the next start waits behind); the issuing "
           "peer's gates (CanCommandPC with the host's own release passed, the action bar but End Turn, the equip check with the game's "
           "text and its apply-time answer, the swap's callback, the mod window's apply; the host's characters while its End Turn waits) and the top-centre label's text "
           "(again after a fight's end or a cleanup)\n",
           checks);
    return 0;
}

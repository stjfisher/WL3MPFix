#include "../src/features/combat_refill.c"
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int errors, checks;
#define CHECK(x)                                                                                                                           \
    do {                                                                                                                                   \
        ++checks;                                                                                                                          \
        if (!(x)) {                                                                                                                        \
            printf("FAIL combat_refill line %d: %s\n", __LINE__, #x);                                                                     \
            ++errors;                                                                                                                      \
        }                                                                                                                                  \
    } while (0)

#define GAME_EQUIPMENT_MOB 0x80u
#define GAME_MOB_ZONE 0x88u
#define GAME_MOB_FACTION 0x164u
#define GAME_ZONE_CURRENT 0xB4u
#define GAME_ZONE_ROUND 0xD4u
#define REQUIREMENT_NOT_MET 5
#define LOCKED_SLOT 6
#define OWNERSHIP 7
enum { HOST = 0, GUEST_A = 1, NPCS = 20 };

typedef struct { unsigned char b[0x200]; const char *name; } character;
typedef struct { unsigned char b[0x100]; } zone_copy;
typedef struct { unsigned char b[0x100]; } gear;
typedef struct { unsigned char b[0x40]; const char *template_name; } item;
typedef struct {
    int faction;
    bool runs_the_mod;
    character pc;
    zone_copy zone;
    gear equipment;
    item *slot;
    int in_inventory;
    int answer;
} peer;
static peer host, guest;
static item refill_on_host = {{0}, "Consumable_Grenade_Frag"}, refill_on_guest = {{0}, "Consumable_Grenade_Frag"};
static peer *running;
static bool every_peer_on_wire, in_combat;
static int capability_reads, name_reads, logs, other_reason;
static char last_line[600];

int wl3_feature_active(const wl3_feature *f) { return f == &combat_refill && running && running->runs_the_mod; }
void wl3_log(const char *fmt, ...) {
    va_list a;
    va_start(a, fmt);
    vsnprintf(last_line, sizeof(last_line), fmt, a);
    va_end(a);
    ++logs;
}
int wl3_local_faction(void) { return running ? running->faction : -1; }
int wl3_mo_peer_capable(void) {
    ++capability_reads;
    return every_peer_on_wire;
}
void *wl3_ui_call(void *o, const char *getter, int argc, void **args) {
    (void)argc;
    (void)args;
    ++name_reads;
    if ((o == &host.pc || o == &guest.pc) && !strcmp(getter, "get_DisplayName")) return (void *)((character *)o)->name;
    if ((o == &refill_on_host || o == &refill_on_guest) && !strcmp(getter, "get_TemplateName")) return (void *)((item *)o)->template_name;
    return NULL;
}
void wl3_ui_utf8(void *s, char *out, size_t n) { snprintf(out, n, "%s", s ? (const char *)s : ""); }

/* Equipment.CanEquip(item, overrideUseablesInCombat) for a usable in a usable slot, as the running peer answers it:
 * other_reason stands in for its earlier refusals (requirements, a locked slot, ownership); then in a fight the combat
 * check refuses with CombatCantEquip when it isn't the character's side's turn on that peer, and, with the override
 * unset, also in its turn, as an equip from the inventory isn't a use. */
static struct {
    int calls;
    void *equipment, *item;
    bool override_usables;
    const MethodInfo *m;
} asked;
static int fake_can_equip(void *equipment, void *it, bool override_usables, const MethodInfo *m) {
    peer *p = running;
    ++asked.calls;
    asked.equipment = equipment;
    asked.item = it;
    asked.override_usables = override_usables;
    asked.m = m;
    if (other_reason) return other_reason;
    if (!in_combat) return WL3_RFL_REASON_NONE;
    if (F(int, &p->zone, GAME_ZONE_CURRENT) != F(int, &p->pc, GAME_MOB_FACTION) || !override_usables) return WL3_RFL_REASON_COMBAT;
    return WL3_RFL_REASON_NONE;
}
void *wl3_rva(DWORD rva) { return rva == CAN_EQUIP_RVA ? (void *)fake_can_equip : NULL; }

static void on_client_equip(peer *p, item *it, bool override_usables) {
    running = p;
    p->slot = NULL;
    p->answer = refill_can_equip(&p->equipment, it, override_usables, NULL);
    if (!p->answer) p->slot = it;
}
/* The refill as the base game runs it: the consumable lands (ItemInstance_Usable.OnItemUsed empties the stack), the
 * server's Equipment.OnEquippedItemCountChanged clears the slot on every peer (RpcRemoveItem) and takes one item of the
 * template (RpcTakeTemplateItems runs on every peer), and the take's completion sends the equip that every peer applies
 * (RpcAddItem with overrideUseablesInCombat set). */
static void refill(bool with_guest) {
    host.slot = NULL;
    --host.in_inventory;
    if (with_guest) {
        guest.slot = NULL;
        --guest.in_inventory;
    }
    on_client_equip(&host, &refill_on_host, true);
    if (with_guest) on_client_equip(&guest, &refill_on_guest, true);
}
static void a_fight(peer *p, int character_faction, int current) {
    memset(p->pc.b, 0, sizeof(p->pc.b));
    memset(p->zone.b, 0, sizeof(p->zone.b));
    memset(p->equipment.b, 0, sizeof(p->equipment.b));
    F(void *, &p->equipment, GAME_EQUIPMENT_MOB) = &p->pc;
    F(void *, &p->pc, GAME_MOB_ZONE) = &p->zone;
    F(int, &p->pc, GAME_MOB_FACTION) = character_faction;
    F(int, &p->zone, GAME_ZONE_CURRENT) = current;
    F(int, &p->zone, GAME_ZONE_ROUND) = 3;
    p->slot = NULL;
    p->in_inventory = 2;
    p->answer = -1;
}
static void reset(int current) {
    host.faction = HOST;
    guest.faction = GUEST_A;
    host.pc.name = guest.pc.name = "Lyra";
    a_fight(&host, GUEST_A, current);
    a_fight(&guest, GUEST_A, current);
    host.runs_the_mod = guest.runs_the_mod = true;
    every_peer_on_wire = true;
    in_combat = true;
    other_reason = 0;
    capability_reads = name_reads = logs = 0;
    last_line[0] = 0;
    memset(&asked, 0, sizeof(asked));
    running = NULL;
}
static bool kept_on(const peer *p, const item *it) { return p->slot == it && p->in_inventory == 1 && p->answer == WL3_RFL_REASON_NONE; }
static bool lost_on(const peer *p) { return !p->slot && p->in_inventory == 1; }

static bool line_counts(unsigned count) {
    char so_far[32];
    snprintf(so_far, sizeof(so_far), " (%u so far)", count);
    return strstr(last_line, so_far) != NULL;
}
static void a_turn_that_ended_first_keeps_the_refill(void) {
    unsigned before = landed, refused_before = refused;
    reset(NPCS);
    refill(true);
    CHECK(kept_on(&host, &refill_on_host) && kept_on(&guest, &refill_on_guest));
    CHECK(asked.calls == 2 && asked.override_usables && !asked.m && asked.equipment == &guest.equipment && asked.item == &refill_on_guest);
    CHECK(capability_reads == 2 && landed == before + 2 && refused == refused_before && logs == 2);
    CHECK(strstr(last_line, "combat_refill: Lyra (faction 1) keeps the refill of Consumable_Grenade_Frag, which the turn check refused "
                            "here (current faction 20, round 3, this peer's faction 1)") != NULL);
    CHECK(landed != refused && line_counts(landed));
    printf("PASS combat_refill a turn that ended before the grenade landed: the refill is equipped on the host's copy and the "
           "guest's, one item out of the inventory on each, and each peer writes a line naming the character, the item and "
           "whose turn it is there\n");
}
static void control_loses_the_refill(void) {
    unsigned before = landed;
    reset(NPCS);
    host.runs_the_mod = guest.runs_the_mod = false;
    refill(true);
    CHECK(lost_on(&host) && lost_on(&guest) && host.answer == WL3_RFL_REASON_COMBAT && guest.answer == WL3_RFL_REASON_COMBAT);
    CHECK(asked.calls == 2 && !capability_reads && !name_reads && !logs && landed == before);
    printf("PASS combat_refill control (off): the same refill leaves the inventory and is dropped on both copies, as in "
           "the base game\n");
}
static void the_guests_view_alone_moved_on(void) {
    reset(GUEST_A);
    F(int, &guest.zone, GAME_ZONE_CURRENT) = NPCS;
    refill(true);
    CHECK(kept_on(&host, &refill_on_host) && kept_on(&guest, &refill_on_guest) && capability_reads == 1 && logs == 1);
    reset(GUEST_A);
    F(int, &guest.zone, GAME_ZONE_CURRENT) = NPCS;
    host.runs_the_mod = guest.runs_the_mod = false;
    refill(true);
    CHECK(kept_on(&host, &refill_on_host) && lost_on(&guest));
    printf("PASS combat_refill one peer's turn moved on: with the feature on both peers the copies agree, the refill in the "
           "slot on both; without it the host's copy keeps it and the guest's drops it\n");
}
static void in_its_own_turn_nothing_changes(void) {
    unsigned before = landed;
    reset(GUEST_A);
    refill(true);
    CHECK(kept_on(&host, &refill_on_host) && kept_on(&guest, &refill_on_guest));
    CHECK(asked.calls == 2 && !capability_reads && !name_reads && !logs && landed == before);
    reset(NPCS);
    in_combat = false;
    refill(true);
    CHECK(kept_on(&host, &refill_on_host) && kept_on(&guest, &refill_on_guest) && !capability_reads && !logs);
    printf("PASS combat_refill in the character's own turn, and out of a fight: CanEquip allows the refill, and the call "
           "returns its answer with no session read and no line\n");
}
static void a_players_own_equip_keeps_the_turn_check(void) {
    reset(NPCS);
    on_client_equip(&host, &refill_on_host, false);
    CHECK(!host.slot && host.answer == WL3_RFL_REASON_COMBAT && !capability_reads && !name_reads && !logs);
    reset(GUEST_A);
    on_client_equip(&host, &refill_on_host, false);
    CHECK(!host.slot && host.answer == WL3_RFL_REASON_COMBAT && !capability_reads && !logs);
    printf("PASS combat_refill an equip without the override (a player's own, a grant or a load): CanEquip's refusal "
           "stands in and out of its turn, with no session read and no line\n");
}
static void the_other_refusals_stand(void) {
    static const int reasons[] = {REQUIREMENT_NOT_MET, LOCKED_SLOT, OWNERSHIP};
    for (size_t i = 0; i < WL3_COUNT(reasons); ++i) {
        reset(NPCS);
        other_reason = reasons[i];
        refill(true);
        CHECK(lost_on(&host) && lost_on(&guest) && host.answer == reasons[i] && guest.answer == reasons[i]);
        CHECK(!capability_reads && !name_reads && !logs);
    }
    printf("PASS combat_refill a refill CanEquip refuses for another reason (requirements, a locked slot, ownership): "
           "that answer stands, with no session read and no line\n");
}
static void a_peer_off_the_options_wire(void) {
    unsigned before = refused, landed_before = landed;
    reset(NPCS);
    guest.runs_the_mod = false;
    every_peer_on_wire = false;
    refill(true);
    CHECK(lost_on(&host) && lost_on(&guest) && host.answer == WL3_RFL_REASON_COMBAT && guest.answer == WL3_RFL_REASON_COMBAT);
    CHECK(capability_reads == 1 && refused == before + 1 && landed == landed_before && logs == 1);
    CHECK(strstr(last_line, "combat_refill: Lyra (faction 1) loses the refill of Consumable_Grenade_Frag to the turn check, as in the "
                            "base game: a connected peer isn't on this mod's options wire") != NULL);
    CHECK(landed != refused && line_counts(refused));
    reset(NPCS);
    host.runs_the_mod = false;
    every_peer_on_wire = false;
    refill(true);
    CHECK(lost_on(&host) && lost_on(&guest) && capability_reads == 1 && refused == before + 2 && line_counts(refused));
    reset(NPCS);
    guest.runs_the_mod = false;
    F(int, &guest.zone, GAME_ZONE_CURRENT) = GUEST_A;
    every_peer_on_wire = false;
    refill(true);
    CHECK(lost_on(&host) && kept_on(&guest, &refill_on_guest) && capability_reads == 1 && logs == 1);
    printf("PASS combat_refill a session with a peer off this mod's options wire: the turn check's refusal stands on the "
           "modded peer, as in the base game, with one line there; a peer without the feature drops the refill too once "
           "its turn has moved on, and keeps it while its turn hasn't\n");
}
static void a_peer_on_the_wire_without_the_feature(void) {
    unsigned before = landed;
    reset(NPCS);
    guest.runs_the_mod = false;
    refill(true);
    CHECK(kept_on(&host, &refill_on_host) && lost_on(&guest) && guest.answer == WL3_RFL_REASON_COMBAT);
    CHECK(capability_reads == 1 && landed == before + 1 && logs == 1);
    printf("PASS combat_refill a peer on the options wire whose build lacks the feature: the modded copy keeps the refill "
           "and that peer's copy drops it once its turn has moved on, since the options wire doesn't tell such a build "
           "apart\n");
}
static void a_nameless_character_and_item(void) {
    reset(NPCS);
    host.pc.name = NULL;
    refill_on_host.template_name = NULL;
    refill(false);
    refill_on_host.template_name = "Consumable_Grenade_Frag";
    CHECK(kept_on(&host, &refill_on_host) &&
          strstr(last_line, "combat_refill: ? (faction 1) keeps the refill of ?, which the turn check refused") != NULL);
    printf("PASS combat_refill a character or item whose name doesn't resolve is written as ?\n");
}
static void single_player_and_the_hosts_own_character(void) {
    unsigned before = landed;
    reset(NPCS);
    F(int, &host.pc, GAME_MOB_FACTION) = HOST;
    host.pc.name = "Kwon";
    refill(false);
    CHECK(kept_on(&host, &refill_on_host) && capability_reads == 1 && landed == before + 1 && logs == 1);
    CHECK(strstr(last_line, "combat_refill: Kwon (faction 0) keeps the refill of Consumable_Grenade_Frag") != NULL);
    reset(HOST);
    F(int, &host.pc, GAME_MOB_FACTION) = HOST;
    refill(false);
    CHECK(kept_on(&host, &refill_on_host) && !capability_reads && !logs);
    printf("PASS combat_refill single player, or the host's own character: a refill after the turn ended lands, one in "
           "its turn is untouched\n");
}
static void the_lines_are_capped(void) {
    unsigned before = landed;
    lines = 0;
    for (unsigned i = 0; i < WL3_RFL_LOG_LIMIT + 3; ++i) {
        reset(NPCS);
        refill(false);
        CHECK(kept_on(&host, &refill_on_host));
        if (i == WL3_RFL_LOG_LIMIT - 1) CHECK(logs == 1 && strstr(last_line, "; later refills aren't logged") != NULL);
        if (i >= WL3_RFL_LOG_LIMIT) CHECK(!logs && !name_reads);
    }
    CHECK(lines == WL3_RFL_LOG_LIMIT && landed == before + WL3_RFL_LOG_LIMIT + 3);
    lines = WL3_RFL_LOG_LIMIT - 1;
    for (unsigned i = 0; i < 2; ++i) {
        reset(NPCS);
        every_peer_on_wire = false;
        refill(false);
        CHECK(lost_on(&host));
        if (i == 0)
            CHECK(logs == 1 && strstr(last_line, "loses the refill") != NULL &&
                  strstr(last_line, "; later refills aren't logged") != NULL);
        else
            CHECK(!logs && !name_reads);
    }
    lines = 0;
    printf("PASS combat_refill lines: %u lines, the last one saying so whether a refill lands or its refusal stands, then "
           "none and no name read, with each refill still landed or refused\n",
           WL3_RFL_LOG_LIMIT);
}
static void the_off_path_reads_nothing(void) {
    reset(NPCS);
    host.runs_the_mod = false;
    F(void *, &host.equipment, GAME_EQUIPMENT_MOB) = (void *)(uintptr_t)0x10;
    on_client_equip(&host, &refill_on_host, true);
    CHECK(host.answer == WL3_RFL_REASON_COMBAT && asked.calls == 1 && !capability_reads && !name_reads && !logs);
    printf("PASS combat_refill with the feature inactive the call returns CanEquip's answer and reads no field (an "
           "unreadable Equipment.mob isn't touched)\n");
}

static void test_rules(void) {
    CHECK(wl3_rfl_refused_refill(WL3_RFL_REASON_COMBAT, true));
    CHECK(!wl3_rfl_refused_refill(WL3_RFL_REASON_COMBAT, false) && !wl3_rfl_refused_refill(WL3_RFL_REASON_NONE, true) &&
          !wl3_rfl_refused_refill(REQUIREMENT_NOT_MET, true) && !wl3_rfl_refused_refill(2, true) && !wl3_rfl_refused_refill(4, true));
    CHECK(wl3_rfl_decide(true) == WL3_RFL_LANDS && wl3_rfl_decide(false) == WL3_RFL_STANDS);
    CHECK(wl3_rfl_answer(WL3_RFL_LANDS, WL3_RFL_REASON_COMBAT) == WL3_RFL_REASON_NONE);
    CHECK(wl3_rfl_answer(WL3_RFL_STANDS, WL3_RFL_REASON_COMBAT) == WL3_RFL_REASON_COMBAT);
    CHECK(wl3_rfl_log_admit(0) == WL3_LOG_CAP_WRITE && wl3_rfl_log_admit(WL3_RFL_LOG_LIMIT - 1) == WL3_LOG_CAP_WRITE_LAST &&
          wl3_rfl_log_admit(WL3_RFL_LOG_LIMIT) == WL3_LOG_CAP_DROP);
    printf("PASS combat_refill rules: only a refill CombatCantEquip refused lands, and only while every peer is on this "
           "mod's options wire; every other answer stands; the line cap\n");
}

typedef struct { void *code; } fake_method;
static fake_method can_equip_method = {(void *)fake_can_equip};
static char equipment_class;
static bool unresolved;
Il2CppClass *wl3_class(const char *ns, const char *name) { return !*ns && !strcmp(name, "Equipment") ? (Il2CppClass *)&equipment_class : NULL; }
const MethodInfo *wl3_ui_method_rva(Il2CppClass *c, const char *name, DWORD rva) {
    return !unresolved && c == (Il2CppClass *)&equipment_class && !strcmp(name, "CanEquip") && rva == CAN_EQUIP_RVA
               ? (const MethodInfo *)&can_equip_method
               : NULL;
}
static void test_post(void) {
    static const wl3_offset_check expected[] = {{"", "Equipment", "mob", GAME_EQUIPMENT_MOB},
                                                {"", "Mob", "combatZone", GAME_MOB_ZONE},
                                                {"", "Mob", "faction", GAME_MOB_FACTION},
                                                {"", "CombatZone", "currentFaction", GAME_ZONE_CURRENT},
                                                {"", "CombatZone", "round", GAME_ZONE_ROUND}};
    unresolved = false;
    CHECK(post() && strstr(last_line, "combat_refill ready"));
    unresolved = true;
    CHECK(!post() && strstr(last_line, "combat_refill post_init FAIL"));
    unresolved = false;
    CHECK(combat_refill.flags == 0 && combat_refill.patches == patches && combat_refill.patch_count == 1 && !combat_refill.hooks &&
          !combat_refill.hook_count && combat_refill.post_init == post);
    CHECK(combat_refill.dependency_count == 2 && !strcmp(deps[0], "ui_api") && !strcmp(deps[1], "mod_options"));
    CHECK(combat_refill.offsets == offsets && combat_refill.offset_count == WL3_COUNT(expected) && WL3_COUNT(offsets) == WL3_COUNT(expected));
    for (size_t i = 0; i < WL3_COUNT(expected) && i < WL3_COUNT(offsets); ++i)
        CHECK(!strcmp(offsets[i].namespaze, expected[i].namespaze) && !strcmp(offsets[i].klass, expected[i].klass) &&
              !strcmp(offsets[i].field, expected[i].field) && offsets[i].expected == expected[i].expected);
    printf("PASS combat_refill post-init: Equipment.CanEquip(ItemInstance_Equipment, bool) at its RVA, a miss fails the "
           "feature; flags 0, one patch, ui_api and mod_options; the offset table checks every field the line reads\n");
}

typedef struct {
    uint32_t va, raw, size;
} section;
static section exec_sections[8];
static size_t exec_count;
static unsigned char *image;
static size_t image_size;
static bool load_image(FILE *f) {
    unsigned char *header;
    uint32_t pe, count, optional;
    long long end;
    if (_fseeki64(f, 0, SEEK_END)) return false;
    end = _ftelli64(f);
    if (end <= 0 || _fseeki64(f, 0, SEEK_SET)) return false;
    image_size = (size_t)end;
    image = (unsigned char *)malloc(image_size);
    if (!image || fread(image, 1, image_size, f) != image_size) return false;
    header = image;
    pe = *(uint32_t *)(header + 0x3c);
    count = *(uint16_t *)(header + pe + 6);
    optional = *(uint16_t *)(header + pe + 20);
    for (uint32_t i = 0; i < count && exec_count < WL3_COUNT(exec_sections); i++) {
        unsigned char *s = header + pe + 24 + optional + 40 * i;
        if (*(uint32_t *)(s + 36) & 0x20000000u)
            exec_sections[exec_count++] = (section){*(uint32_t *)(s + 12), *(uint32_t *)(s + 20), *(uint32_t *)(s + 16)};
    }
    return exec_count > 0;
}
static const unsigned char *at(uint32_t rva, size_t n) {
    for (size_t i = 0; i < exec_count; ++i)
        if (rva >= exec_sections[i].va && rva + n <= exec_sections[i].va + exec_sections[i].size &&
            exec_sections[i].raw + (rva - exec_sections[i].va) + n <= image_size)
            return image + exec_sections[i].raw + (rva - exec_sections[i].va);
    return NULL;
}
static bool image_has(uint32_t rva, const unsigned char *bytes, size_t n) {
    const unsigned char *p = at(rva, n);
    return p && !memcmp(p, bytes, n);
}
static uint32_t rel32_target(uint32_t at_rva, const unsigned char *bytes, size_t opcode) {
    int32_t rel;
    memcpy(&rel, bytes + opcode + 1, 4);
    return at_rva + (uint32_t)opcode + 5u + (uint32_t)rel;
}
#define SCAN_TARGETS 6
#define SCAN_SITES 32
static uint32_t found[SCAN_TARGETS][SCAN_SITES];
static size_t found_count[SCAN_TARGETS];
static void scan_calls(const uint32_t targets[SCAN_TARGETS]) {
    memset(found_count, 0, sizeof(found_count));
    for (size_t s = 0; s < exec_count; ++s) {
        const unsigned char *p = image + exec_sections[s].raw;
        size_t n = exec_sections[s].size;
        if (exec_sections[s].raw + n > image_size) n = image_size - exec_sections[s].raw;
        for (size_t i = 0; i + 5 <= n; ++i) {
            uint32_t rva, target;
            if (p[i] != 0xE8 && p[i] != 0xE9) continue;
            rva = exec_sections[s].va + (uint32_t)i;
            target = rel32_target(rva, p + i, 0);
            for (size_t t = 0; t < SCAN_TARGETS; ++t)
                if (target == targets[t] && found_count[t] < SCAN_SITES) found[t][found_count[t]++] = rva;
        }
    }
}
/* A caller's call (or tail jump) and the instruction before it that last sets the override argument (r9 for
 * Equipment.Equip(ItemData, int, bool), CallRpcAddItem and the three-argument OnClientEquip; the fifth argument,
 * [rsp+20h], for the four-argument one), as capstone decodes the image. */
typedef struct {
    uint32_t call, setter;
    unsigned char bytes[5];
    size_t length;
} argument_site;
#define XOR_R9 {0x45, 0x33, 0xc9}, 3
static const argument_site equip_callers[] = {
    {0xA34FDA, 0xA34FA6, XOR_R9}, {0xA3515B, 0xA35127, XOR_R9}, {0xA354E2, 0xA354AE, XOR_R9}, {0xA35635, 0xA35601, XOR_R9},
    {0xA35785, 0xA35751, XOR_R9}, {0xA358D5, 0xA358A1, XOR_R9}, {0xA35B05, 0xA35AD1, XOR_R9}, {0xA35D82, 0xA35D4E, XOR_R9},
    {0xA35ED2, 0xA35E9E, XOR_R9}, {0xA36022, 0xA35FEE, XOR_R9}, {0xA36172, 0xA3613E, XOR_R9}, {0xA36320, 0xA362EC, XOR_R9},
    {0xA3DAF9, 0xA3DAC6, XOR_R9}, {0xAACA37, 0xAACA07, XOR_R9}, {0xAB0C51, 0xAB0C1E, XOR_R9}, {0xAB5F1A, 0xAB5EE7, XOR_R9},
    {0xC32B03, 0xC32AD8, XOR_R9}, {0xCC5A33, 0xCC5A00, XOR_R9}, {0xCC5B04, 0xCC5AC5, XOR_R9},
    {0xCCF2ED, 0xCCF2BA, {0x41, 0xb1, 0x01}, 3}, /* OnConsumableRemovedFromInventory: mov r9b,1 */
    {0xD119EA, 0xD119B6, XOR_R9}, {0xD11C75, 0xD11C42, XOR_R9},
};
static const argument_site rpc_callers[] = {{0xCC599A, 0xCC596B, {0x44, 0x0f, 0xb6, 0xce}, 4}}; /* Equip: movzx r9d,sil */
static const argument_site apply_callers[] = {{0xCC91DC, 0xCC91C7, {0x44, 0x0f, 0xb6, 0xcf}, 4}}; /* the RPC's invoker: the wire's bool */
#define STACK20_ZERO {0xc6, 0x44, 0x24, 0x20, 0x00}, 5
static const argument_site client_equip_callers[] = {
    {0xCC4EC7, 0xCC4EC2, STACK20_ZERO},                    /* DoClientLoadEquip */
    {0xCCCD94, 0xCCCD8A, {0x88, 0x5c, 0x24, 0x20}, 4},    /* OnClientEquip(item, refresh, override): its own override */
    {0xCCD2E3, 0xCCD2D2, STACK20_ZERO}, {0xCCD2FD, 0xCCD2F2, STACK20_ZERO}, /* OnClientLoadData */
    {0xCD1941, 0xCD1939, {0x40, 0x88, 0x6c, 0x24, 0x20}, 5}, /* RpcAddItem: its overrideUseablesInCombat */
};
static const argument_site client_equip_item_callers[] = {
    {0xC627A2, 0xC6278D, XOR_R9}, {0xCC4AA4, 0xCC4A96, XOR_R9}, {0xCC4B13, 0xCC4B05, XOR_R9}, {0xCC942D, 0xCC9424, XOR_R9},
    {0xCC96ED, 0xCC96E4, XOR_R9}, {0xCD1ADE, 0xCD1AD5, XOR_R9}, {0xCD1C2A, 0xCD1C21, XOR_R9}, {0x2B80E0C, 0x2B80DFE, XOR_R9},
};
#define EQUIP_ITEM_DATA_RVA 0xCC5890u
#define CALL_RPC_ADD_ITEM_RVA 0xCC1580u
#define RPC_ADD_ITEM_RVA 0xCD1880u
#define CLIENT_EQUIP_RVA 0xCCC770u
#define CLIENT_EQUIP_ITEM_RVA 0xCCCD50u
#define CONSUMABLE_REMOVED_RVA 0xCCF220u
#define REFILL_COMPLETION_JUMP 0xD64CBBu
static bool found_site(size_t target, uint32_t call) {
    for (size_t i = 0; i < found_count[target]; ++i)
        if (found[target][i] == call) return true;
    return false;
}
static bool callers_are(size_t target, const argument_site *sites, size_t n) {
    if (found_count[target] != n) return false;
    for (size_t i = 0; i < n; ++i)
        if (!found_site(target, sites[i].call) || !image_has(sites[i].setter, sites[i].bytes, sites[i].length)) return false;
    return true;
}
/* Equipment.CanEquip(item, override): movzx r15d,r8b keeps the override; the combat check is called with
 * [rsp+30h]=0 (MethodInfo), r9d=0 (tryUnequip), [rsp+28h]=r15b (allowUsablesInCombat), r8d=r15b (tryUse), rdx=rbp (the
 * Pc), [rsp+20h]=0 (showErrorMessage), rcx=rbx (the item), and its true becomes 3: neg al; sbb eax,eax; and eax,3. */
static const unsigned char keeps_override[] = {0x45, 0x0f, 0xb6, 0xf8};
static const unsigned char combat_check[] = {0x48, 0xc7, 0x44, 0x24, 0x30, 0x00, 0x00, 0x00, 0x00, 0x45, 0x33, 0xc9, 0x44, 0x88, 0x7c, 0x24,
                                             0x28, 0x45, 0x0f, 0xb6, 0xc7, 0x48, 0x8b, 0xd5, 0xc6, 0x44, 0x24, 0x20, 0x00, 0x48, 0x8b, 0xcb,
                                             0xe8, 0x9f, 0x29, 0x0a, 0x00, 0xf6, 0xd8, 0x1b, 0xc0, 0x83, 0xe0, 0x03};
/* Equipment.Equip(ItemData, int, bool): movzx esi,r9b keeps the override for the server branch's CallRpcAddItem. */
static const unsigned char equip_keeps_override[] = {0x41, 0x0f, 0xb6, 0xf1};
/* OnClientEquip's placement after the je: mov r14,[rbx+0B0h] (equippedItems). RpcAddItem: CreateItemInstance, then
 * OnClientEquip(item, slot, false, override), whose answer it doesn't test before its refresh. */
static const unsigned char placement[] = {0x4c, 0x8b, 0xb3, 0xb0, 0x00, 0x00, 0x00};
static const unsigned char apply_ignores_answer[] = {0xe8, 0x2a, 0xae, 0xff, 0xff, 0x48, 0x85, 0xff, 0x0f, 0x84, 0xc0, 0x00, 0x00, 0x00};
/* Equipment.<>c__DisplayClass193_0.<TryRefillConsumable>b__0: jmp OnConsumableRemovedFromInventory. */
static const unsigned char refill_jump[] = {0xe9, 0x60, 0xa5, 0xf6, 0xff};
static void test_sites(const char *path) {
    FILE *f = NULL;
    const wl3_patch *p = &patches[0];
    const uint32_t targets[SCAN_TARGETS] = {EQUIP_ITEM_DATA_RVA, CALL_RPC_ADD_ITEM_RVA, RPC_ADD_ITEM_RVA, CLIENT_EQUIP_RVA,
                                            CLIENT_EQUIP_ITEM_RVA, CONSUMABLE_REMOVED_RVA};
    if (!path) {
        printf("SKIP combat_refill site: no GameAssembly.dll given\n");
        return;
    }
    if (fopen_s(&f, path, "rb") || !f) {
        printf("FAIL combat_refill: cannot open %s\n", path);
        ++errors;
        return;
    }
    CHECK(load_image(f));
    fclose(f);
    if (!image) return;
    CHECK(image_has(p->site.rva, p->site.expected, p->site.length) && !p->site.mask);
    CHECK(p->kind == WL3_CALL && p->length == 5 && p->site.expected[p->offset] == 0xE8 &&
          rel32_target(p->site.rva, p->site.expected, p->offset) == CAN_EQUIP_RVA && p->site.rva + p->offset == 0xCCC8BAu);
    CHECK(p->site.fixup_count == 1 && p->site.fixups[0].offset == p->offset + 1 && p->site.fixups[0].end == p->offset + 5 &&
          p->site.fixups[0].kind == WL3_REL32);
    CHECK(p->site.expected[5] == 0x80 && p->site.expected[p->site.length - 4] == 0x74 &&
          p->site.rva + p->site.length - 2 + p->site.expected[p->site.length - 3] == 0xCCC8DEu && image_has(0xCCC8DEu, placement, sizeof(placement)) &&
          p->site.expected[p->site.length - 2] == 0x32 && p->site.expected[p->site.length - 1] == 0xc0);
    CHECK(image_has(0xCC2D20u, keeps_override, sizeof(keeps_override)) && image_has(0xCC2F6Cu, combat_check, sizeof(combat_check)) &&
          rel32_target(0xCC2F6Cu, combat_check, 32) == 0xD65930u);
    CHECK(image_has(0xCC58ABu, equip_keeps_override, sizeof(equip_keeps_override)) &&
          image_has(0xCD1941u, apply_ignores_answer, sizeof(apply_ignores_answer)) && rel32_target(0xCD1941u, apply_ignores_answer, 0) == CLIENT_EQUIP_RVA);
    CHECK(image_has(REFILL_COMPLETION_JUMP, refill_jump, sizeof(refill_jump)) &&
          rel32_target(REFILL_COMPLETION_JUMP, refill_jump, 0) == CONSUMABLE_REMOVED_RVA);
    scan_calls(targets);
    CHECK(callers_are(0, equip_callers, WL3_COUNT(equip_callers)));
    CHECK(callers_are(1, rpc_callers, WL3_COUNT(rpc_callers)));
    CHECK(callers_are(2, apply_callers, WL3_COUNT(apply_callers)));
    CHECK(callers_are(3, client_equip_callers, WL3_COUNT(client_equip_callers)));
    CHECK(callers_are(4, client_equip_item_callers, WL3_COUNT(client_equip_item_callers)));
    CHECK(found_count[5] == 1 && found[5][0] == REFILL_COMPLETION_JUMP);
    free(image);
    image = NULL;
    printf("PASS combat_refill site: the window matches the image, its call goes to Equipment.CanEquip with OnClientEquip's "
           "override, and a refusal skips the placement; CanEquip passes the override to the combat check as tryUse and "
           "allowUsablesInCombat and answers its refusal with 3; of the %zu callers of Equip(ItemData, int, bool) only "
           "OnConsumableRemovedFromInventory sets the override, and only the refill's completion reaches it, by its tail "
           "jump; Equip hands it to "
           "CallRpcAddItem, its only caller; RpcAddItem's invoker reads it from the wire and RpcAddItem passes it to "
           "OnClientEquip without testing the answer; every other caller of either OnClientEquip passes false\n",
           WL3_COUNT(equip_callers));
}

int main(int argc, char **argv) {
    setvbuf(stdout, NULL, _IONBF, 0);
    test_rules();
    a_turn_that_ended_first_keeps_the_refill();
    control_loses_the_refill();
    the_guests_view_alone_moved_on();
    in_its_own_turn_nothing_changes();
    a_players_own_equip_keeps_the_turn_check();
    the_other_refusals_stand();
    a_peer_off_the_options_wire();
    a_peer_on_the_wire_without_the_feature();
    single_player_and_the_hosts_own_character();
    a_nameless_character_and_item();
    the_lines_are_capped();
    the_off_path_reads_nothing();
    test_post();
    test_sites(argc > 1 ? argv[1] : NULL);
    if (errors) {
        printf("combat_refill tests: %d failures of %d checks\n", errors, checks);
        return 1;
    }
    printf("PASS combat_refill: %d checks\n", checks);
    return 0;
}

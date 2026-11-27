#include "combat_queue_args.h"
#include <string.h>

#define GO WL3_CQ_F_GAME_OBJECT
#define B WL3_CQ_F_BOOLEAN
#define I32 WL3_CQ_F_INT32
#define F32 WL3_CQ_F_SINGLE
#define V3 WL3_CQ_F_VECTOR3
#define P32 WL3_CQ_F_PACKED32
#define P64 WL3_CQ_F_PACKED64
#define GOS WL3_CQ_F_GAME_OBJECTS
#define NONE WL3_CQ_CLASSES
#define MOVE WL3_CQ_CHANGE_MOVE
#define EQUIP WL3_CQ_CHANGE_EQUIPMENT
#define TAKEN WL3_CQ_CHANGE_TAKEN
#define MOD WL3_CQ_CHANGE_MOD
#define GRANT WL3_CQ_CHANGE_GRANT

static const wl3_cq_schema schemas[WL3_CQ_E_COUNT] = {
    {"Attack", WL3_CQ_ATTACK, EQUIP, true, true, false, 11, {GO, GO, B, B, B, B, B, I32, B, B, P64}, 0, 1, -1, -1, -1},
    {"AbilityAttack", WL3_CQ_ATTACK, EQUIP, true, false, false, 4, {P32, GO, GO, B}, 1, 2, 0, -1, -1},
    {"AbilityAttackFromInventory", WL3_CQ_ITEM, EQUIP, true, false, false, 5, {P32, GO, GO, B, P32}, 1, 2, 0, -1, 4},
    {"AreaAttack", WL3_CQ_AREA, EQUIP, true, true, false, 12, {GO, V3, V3, GOS, B, B, B, B, I32, B, B, P64}, 0, -1, -1, 2, -1},
    {"AbilityAreaAttack", WL3_CQ_AREA, EQUIP, true, false, false, 5, {P32, GO, V3, V3, GOS}, 1, -1, 0, -1, -1},
    {"AbilityAreaAttackWithThrow", WL3_CQ_AREA, EQUIP, true, false, false, 6, {P32, GO, V3, V3, F32, GOS}, 1, -1, 0, -1, -1},
    {"AttackMeleePath", WL3_CQ_MELEE_WALK, EQUIP, true, true, true, 10, {GO, GO, B, B, B, B, I32, B, B, P64}, 0, 1, -1, -1, -1},
    {"AbilityAttackMeleePath", WL3_CQ_MELEE_WALK, EQUIP, true, false, false, 3, {P32, GO, GO}, 1, 2, 0, -1, -1},
    {"Reload", WL3_CQ_RELOAD, EQUIP, true, false, false, 1, {GO}, 0, -1, -1, -1, -1},
    {"Crouch", WL3_CQ_CROUCH, EQUIP, true, false, false, 1, {GO}, 0, -1, -1, -1, -1},
    {"Uncrouch", WL3_CQ_CROUCH, EQUIP, true, false, false, 1, {GO}, 0, -1, -1, -1, -1},
    {"Ambush", WL3_CQ_AMBUSH, EQUIP, true, false, false, 1, {GO}, 0, -1, -1, -1, -1},
    {"Interact", WL3_CQ_INTERACT, EQUIP, true, false, false, 5, {GO, GO, I32, V3, P64}, 0, 1, -1, -1, -1},
    {"StartConversation", WL3_CQ_CONVERSATION, EQUIP, true, false, false, 2, {GO, GO}, 0, 1, -1, -1, -1},
    {"Path", NONE, MOVE, true, false, false, 3, {GO, V3, V3}, 0, -1, -1, -1, -1},
    {"PathCar", NONE, MOVE, true, false, false, 4, {GO, V3, V3, GOS}, 0, -1, -1, -1, -1},
    {"EquipmentSwapPrimaryAndSecondaryWeapons", NONE, EQUIP, true, false, false, 2, {GO, P64}, 0, -1, -1, -1, -1},
    {"EquipmentSwapUsableItems", NONE, EQUIP, true, false, false, 4, {GO, I32, I32, P64}, 0, -1, -1, -1, -1},
    {"EquipmentEquip", NONE, TAKEN, false, false, false, 1, {GO}, 0, -1, -1, -1, -1},
    {"EquipmentEquipItems", NONE, GRANT, false, false, false, 1, {GO}, 0, -1, -1, -1, -1},
    {"EquipmentEquipItemsExclusive", NONE, GRANT, false, false, false, 1, {GO}, 0, -1, -1, -1, -1},
    {"EquipmentUnequip", NONE, EQUIP, true, false, false, 3, {GO, I32, P64}, 0, -1, -1, -1, -1},
    {"EquipmentUnequipSlots", NONE, EQUIP, false, false, false, 1, {GO}, 0, -1, -1, -1, -1},
    {"ModEquippedItem", NONE, MOD, false, false, false, 2, {GO, P32}, 0, -1, -1, -1, -1},
};

const char *wl3_cq_field_reader(int field) {
    switch (field) {
    case WL3_CQ_F_GAME_OBJECT: return "ReadGameObject";
    case WL3_CQ_F_BOOLEAN: return "ReadBoolean";
    case WL3_CQ_F_INT32: return "ReadInt32";
    case WL3_CQ_F_SINGLE: return "ReadSingle";
    case WL3_CQ_F_VECTOR3: return "ReadVector3";
    case WL3_CQ_F_PACKED32: return "ReadPackedUInt32";
    case WL3_CQ_F_PACKED64: return "ReadPackedUInt64";
    case WL3_CQ_F_GAME_OBJECTS: return "_ReadArrayGameObject_None";
    }
    return "?";
}
const wl3_cq_schema *wl3_cq_schema_of(int entry) { return entry >= 0 && entry < WL3_CQ_E_COUNT ? &schemas[entry] : NULL; }
bool wl3_cq_entry_held(int entry) { return entry >= 0 && entry < WL3_CQ_E_HELD; }

typedef struct {
    const unsigned char *p;
    size_t n, at;
    bool ok;
} reader;
static const unsigned char *take(reader *r, size_t n) {
    const unsigned char *p;
    if (!r->ok || r->n - r->at < n) {
        r->ok = false;
        return NULL;
    }
    p = r->p + r->at;
    r->at += n;
    return p;
}
static uint64_t packed(reader *r, bool wide) {
    const unsigned char *lead = take(r, 1), *rest;
    size_t more;
    uint64_t v = 0;
    if (!lead) return 0;
    if (*lead < 241) return *lead;
    if (*lead <= 248) more = 1;
    else if (*lead == 249) more = 2;
    else if (*lead == 250) more = 3;
    else more = wide ? (size_t)(*lead - 247) : 4;
    if (!(rest = take(r, more))) return 0;
    if (*lead <= 248) return 240u + 256u * (uint64_t)(*lead - 241) + rest[0];
    if (*lead == 249) return 2288u + 256u * (uint64_t)rest[0] + rest[1];
    for (size_t i = 0; i < more; ++i) v |= (uint64_t)rest[i] << (8 * i);
    return v;
}
static uint32_t field(reader *r, wl3_cq_field f, unsigned *array_count) {
    const unsigned char *p;
    switch (f) {
    case WL3_CQ_F_GAME_OBJECT: return (uint32_t)packed(r, false);
    case WL3_CQ_F_BOOLEAN: take(r, 1); return 0;
    case WL3_CQ_F_INT32:
    case WL3_CQ_F_SINGLE: take(r, 4); return 0;
    case WL3_CQ_F_VECTOR3: take(r, 12); return 0;
    case WL3_CQ_F_PACKED32: return (uint32_t)packed(r, false);
    case WL3_CQ_F_PACKED64: packed(r, true); return 0;
    case WL3_CQ_F_GAME_OBJECTS: {
        int16_t count;
        if (!(p = take(r, 2))) return 0;
        count = (int16_t)(p[0] | p[1] << 8);
        if (count < 0) {
            r->ok = false;
            return 0;
        }
        for (int16_t i = 0; i < count && r->ok; ++i) packed(r, false);
        *array_count = (unsigned)count;
        return 0;
    }
    }
    r->ok = false;
    return 0;
}
static bool decode(const wl3_cq_schema *s, unsigned fields, reader *r, wl3_cq_args *a) {
    for (unsigned i = 0; i < fields && r->ok; ++i) {
        const unsigned char *p;
        uint32_t v;
        if ((int)i == s->aim) {
            if ((p = take(r, sizeof(a->aim))) != NULL) memcpy(a->aim, p, sizeof(a->aim));
            continue;
        }
        v = field(r, s->field[i], &a->array_count);
        if ((int)i == s->character) a->character = v;
        if ((int)i == s->target) a->target = v;
        if ((int)i == s->ability) a->ability = v;
        if ((int)i == s->slot) a->slot = v;
    }
    return r->ok;
}
bool wl3_cq_decode_character(int entry, const unsigned char *in, size_t length, uint32_t *character) {
    const wl3_cq_schema *s = wl3_cq_schema_of(entry);
    reader r = {in, length, 0, true};
    wl3_cq_args a;
    memset(&a, 0, sizeof(a));
    if (!s || (!in && length) || !decode(s, (unsigned)s->character + 1u, &r, &a) || !a.character) return false;
    *character = a.character;
    return true;
}
bool wl3_cq_decode_args(int entry, const unsigned char *in, size_t length, wl3_cq_args *out) {
    const wl3_cq_schema *s = wl3_cq_schema_of(entry);
    reader r = {in, length, 0, true};
    wl3_cq_args a;
    memset(&a, 0, sizeof(a));
    if (!s || (!in && length) || !decode(s, s->count, &r, &a) || (s->full && r.at != length) || !a.character) return false;
    a.used = r.at;
    *out = a;
    return true;
}

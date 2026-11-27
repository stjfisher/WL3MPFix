#pragma once
#include "combat_queue_logic.h"
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* The arguments of a guest's command as its InvokeCmdCmd* entry reads them (UNET's NetworkReader encodings):
 * GameObject = a packed u32 net id (0 for none), Boolean 1 byte, Int32 and Single 4 bytes little-endian, Vector3 three
 * Singles, PackedUInt32 1-5 bytes and PackedUInt64 1-9 bytes by the lead byte, and a GameObject array an Int16 count then
 * that many GameObjects. The host's own CallCmd* takes the same arguments in the same order. */
typedef enum {
    WL3_CQ_F_GAME_OBJECT,
    WL3_CQ_F_BOOLEAN,
    WL3_CQ_F_INT32,
    WL3_CQ_F_SINGLE,
    WL3_CQ_F_VECTOR3,
    WL3_CQ_F_PACKED32,
    WL3_CQ_F_PACKED64,
    WL3_CQ_F_GAME_OBJECTS
} wl3_cq_field;
const char *wl3_cq_field_reader(int field);

/* The 24 hooked entries: the 14 held commands (also the hooked CallCmd* methods, in this order), then the 10 the queue
 * checks (a move or an equipment change). */
typedef enum {
    WL3_CQ_E_ATTACK,
    WL3_CQ_E_ABILITY_ATTACK,
    WL3_CQ_E_ABILITY_ATTACK_ITEM,
    WL3_CQ_E_AREA_ATTACK,
    WL3_CQ_E_ABILITY_AREA,
    WL3_CQ_E_ABILITY_AREA_THROW,
    WL3_CQ_E_ATTACK_MELEE,
    WL3_CQ_E_ABILITY_MELEE,
    WL3_CQ_E_RELOAD,
    WL3_CQ_E_CROUCH,
    WL3_CQ_E_UNCROUCH,
    WL3_CQ_E_AMBUSH,
    WL3_CQ_E_INTERACT,
    WL3_CQ_E_CONVERSATION,
    WL3_CQ_E_HELD,
    WL3_CQ_E_PATH = WL3_CQ_E_HELD,
    WL3_CQ_E_PATH_CAR,
    WL3_CQ_E_SWAP_WEAPONS,
    WL3_CQ_E_SWAP_USABLE,
    WL3_CQ_E_EQUIP,
    WL3_CQ_E_EQUIP_ITEMS,
    WL3_CQ_E_EQUIP_EXCLUSIVE,
    WL3_CQ_E_UNEQUIP,
    WL3_CQ_E_UNEQUIP_SLOTS,
    WL3_CQ_E_MOD_EQUIPPED,
    WL3_CQ_E_COUNT
} wl3_cq_entry_id;

/* full: the whole message is decoded and must end exactly at its last field (required of the held entries, whose bytes
 * are kept and replayed); otherwise only the leading fields the check reads. character, target, ability, aim (a
 * Vector3, a weapon's area aim) and slot (an item's inventory slot): field indexes (-1 none). weapon: re-checked with
 * the game's attack test at release; melee: a walk the game can make still runs. */
#define WL3_CQ_MAX_FIELDS 12
typedef struct {
    const char *name; /* the InvokeCmdCmd* suffix */
    wl3_cq_class klass;
    wl3_cq_change change;
    bool full, weapon, melee;
    unsigned count;
    wl3_cq_field field[WL3_CQ_MAX_FIELDS];
    int character, target, ability, aim, slot;
} wl3_cq_schema;
const wl3_cq_schema *wl3_cq_schema_of(int entry);
bool wl3_cq_entry_held(int entry);

typedef struct {
    uint32_t character, target, ability, slot;
    float aim[3];
    unsigned array_count;
    size_t used;
} wl3_cq_args;
/* The character alone, from the fields up to it: false when the message ends before it or names none. */
bool wl3_cq_decode_character(int entry, const unsigned char *in, size_t length, uint32_t *character);
/* False on a truncated message, a malformed field or (full) trailing bytes. */
bool wl3_cq_decode_args(int entry, const unsigned char *in, size_t length, wl3_cq_args *out);

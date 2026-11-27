#pragma once
/* t23-2p-load: pure policy for loading/saving a three-player save with MaxPlayers=2.
 * No IL2CPP calls; unit-tested by mod/test/test_compat2p.c.
 *
 * A save made by three players stores player 3's characters with PcData.faction 232.
 * Vanilla two-player code spawns only factions 0 and 1, so those characters were never
 * spawned and the next save dropped them (and their equipment). In MaxPlayers=2 the host
 * now loads every saved-232 character under host control (0) and remembers the saved
 * owner per runtime ID. Disk saves write the remembered owner back, exactly like
 * own_save does for an absent player in three-player mode (t08-ownership-D5, D8). */
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define WL3_C2P_MAX 32
#define WL3_C2P_NAME 64
#define WL3_C2P_GUEST_B 232

typedef struct {
    int id;      /* runtime ID = index in SaveData.pcs = Game.pcData key */
    int owner;   /* saved (intended) owner: 1 or 232 */
    int name_len;
    uint16_t name[WL3_C2P_NAME];
} wl3_c2p_entry;

typedef struct {
    wl3_c2p_entry e[WL3_C2P_MAX];
    int count;
    bool three_player; /* the loaded save contained at least one faction-232 character */
} wl3_c2p_table;

/* Reasons returned by wl3_c2p_save_owner. */
enum { WL3_C2P_KEEP = 0, WL3_C2P_RESTORED = 1, WL3_C2P_NAME_MISMATCH = 2, WL3_C2P_UNKNOWN = 3 };

void wl3_c2p_reset(wl3_c2p_table *t);
/* Record one loaded slot. Returns the faction to load it with (232 -> 0, others unchanged).
 * Non-host owners are remembered; names longer than WL3_C2P_NAME are truncated. */
int wl3_c2p_load_slot(wl3_c2p_table *t, int id, int saved_owner, const uint16_t *name, int len);
/* Finish a load: a save without any 232 owner is an ordinary two-player save and leaves
 * no state behind, so vanilla behaviour is unchanged for it. */
void wl3_c2p_load_done(wl3_c2p_table *t);
/* Faction to write into a save snapshot for a live character.
 * - player-3 (232) characters always get 232 back: in two-player mode no seat can hold 232,
 *   so any two-player control is temporary (sticky reservation);
 * - single player additionally restores remembered guest-A (1) owners that vanilla
 *   ChangeAllPcsToHostFaction rewrote to 0, matching own_save in three-player mode;
 * - everything else keeps the live faction (vanilla).
 * The remembered character must still have the same display name (defence against a
 * runtime ID reused by a different character). */
int wl3_c2p_save_owner(const wl3_c2p_table *t, int id, int live_faction, const uint16_t *name, int len,
                       bool single_player, int *reason);
const wl3_c2p_entry *wl3_c2p_find(const wl3_c2p_table *t, int id);
/* UTF-16 (BMP) to UTF-8 for logs; always terminates. */
void wl3_c2p_utf8(const uint16_t *s, int len, char *out, size_t size);

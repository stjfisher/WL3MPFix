#pragma once
/* t61-loot-doc: pure decision logic for loot_share and heal_party (no game calls; unit tested by
 * mod/test/test_loot_heal.c). See loot_share.c / heal_party.c for the evidence and the hooks. */
#include <stddef.h>
#include <stdint.h>

/* ---- loot claims ---------------------------------------------------------------------------------- */
#define WL3_LOOT_DROP_TYPE 0x7EA5u
#define WL3_LOOT_UID_MAX 200u
#define WL3_LOOT_DROP_HEADER 12u
#define WL3_LOOT_PRIMARY_SLOTS 32
/* A claim holder's player faction, the clicking player's faction, and whether the holder's claim on this
 * lootable is that holder's explicit click (primary). Factions are player factions (0/1/232) or -1.
 * Returns 1 when the clicker may take the lootable away from the holder (an area-tab claim of another player). */
int wl3_loot_steal_allowed(int holder_faction,int clicker_faction,int holder_is_primary);
/* LootableShowUI from publisher for a lootable already claimed by holder: 1 = the host refuses to overwrite
 * the claim (another player's claim, primary or tab, is never replaced by an area claim). */
int wl3_loot_showui_refused(int holder_faction,int publisher_faction);
/* t61 follow-up (2P): the full rule with peer readiness. holder_ready: the holder's peer can be told to drop the tab
 * (the host itself, or a guest running this feature: 3P always, 2P t51 capability). all_ready: every guest is ready,
 * so the vanilla 1 s gate is off; otherwise a take is only allowed when that gate would not refuse anyway. */
int wl3_loot_take_allowed(int holder_faction,int clicker_faction,int holder_is_primary,int holder_ready,int all_ready,int gate_pending);
/* Area-claim refusal needs the publisher's peer ready (the host itself, or a ready guest): a vanilla guest's
 * window can only be left as it is, so its claims follow vanilla. */
int wl3_loot_area_refused(int holder_faction,int publisher_faction,int publisher_ready);
typedef struct { const void *lootable,*pc; } wl3_loot_primary;
typedef struct { wl3_loot_primary slot[WL3_LOOT_PRIMARY_SLOTS]; unsigned next; } wl3_loot_primaries;
/* Record pc's newest explicit claim; replaces that pc's previous record. */
void wl3_loot_primary_set(wl3_loot_primaries *t,const void *lootable,const void *pc);
int wl3_loot_primary_is(const wl3_loot_primaries *t,const void *lootable,const void *pc);
void wl3_loot_primary_clear(wl3_loot_primaries *t);
/* Wire: 'L' 'D' 1 0 | i32 target faction | u16 n | u16 0 | n bytes UTF-8 UniqueId. */
size_t wl3_loot_drop_encode(int target_faction,const char *uid,unsigned char *out,size_t capacity);
/* Returns 1 and a NUL-terminated uid (capacity >= WL3_LOOT_UID_MAX+1) when well formed. */
int wl3_loot_drop_decode(const unsigned char *p,size_t n,int *target_faction,char *uid,size_t uid_capacity);

/* ---- destroyed containers ------------------------------------------------------------------------- */
#define WL3_LOOT_SEEN_SLOTS 32
int wl3_loot_guard_refuses(int alive,int has_inventory);
typedef struct { const void *key[WL3_LOOT_SEEN_SLOTS]; unsigned next; } wl3_loot_seen;
int wl3_loot_seen_first(wl3_loot_seen *t,const void *key);

/* ---- doctor heal ---------------------------------------------------------------------------------- */
#define WL3_HEAL_REVIVE_TYPE 0x7EA6u
#define WL3_HEAL_REVIVE_SIZE 8u
#define WL3_HEAL_RATE_COUNT 8
#define WL3_HEAL_RATE_WINDOW_MS 5000u
size_t wl3_heal_revive_encode(uint32_t net_id,unsigned char *out,size_t capacity);
int wl3_heal_revive_decode(const unsigned char *p,size_t n,uint32_t *net_id);
/* Host policy for a guest's revive request: sender must be a guest faction, the PC incapacitated
 * (Mob.MobState 3) and out of combat. Returns 1 to revive. (A "conversation active" condition was dropped:
 * ConversationRegistry.AreAnyConversationsActive is false on the host while a guest holds the conversation.) */
int wl3_heal_revive_allowed(int sender_faction,int mob_state,int in_combat);
/* Sliding-window limiter: at most WL3_HEAL_RATE_COUNT accepted requests per sender slot per window. */
typedef struct { uint32_t stamp[3][WL3_HEAL_RATE_COUNT]; unsigned used[3]; } wl3_heal_rate;
int wl3_heal_rate_accept(wl3_heal_rate *r,int sender_faction,uint32_t now_ms);

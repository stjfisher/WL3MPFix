#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#define WL3_FACTION_HOST 0
#define WL3_FACTION_GUEST_A 1
#define WL3_FACTION_GUEST_B 232
#define WL3_FACTION_PENDING (-1)
#define WL3_PLAYER_KEY_SIZE 80
#define WL3_PLAYER_REFERENCE_SIZE 40
typedef struct {
    int faction, connection_id;
    uintptr_t connection; /* comparison token; never dereferenced by this API */
    char key[WL3_PLAYER_KEY_SIZE], reference[WL3_PLAYER_REFERENCE_SIZE];
    bool present;
} wl3_player;
bool wl3_is_player_faction(int faction);
bool wl3_is_guest_faction(int faction);
int wl3_local_faction(void);
int wl3_player_faction_count(void);
/* Atomic snapshot; returns number copied. Host, guest A, guest B order. */
size_t wl3_players_snapshot(wl3_player *out, size_t capacity);
bool wl3_player_present(int faction);
int wl3_faction_for_connection(const void *connection);
int wl3_faction_for_connection_id(int id);
bool wl3_connection_for_faction(int faction, uintptr_t *connection, int *id);
bool wl3_local_reference_matches(const char *reference);
int wl3_orphan_faction(int saved_faction); /* 232 -> 0 only when B absent */
/* Writer interface for the identity feature. No managed calls while lock held. */
void wl3_players_begin(bool server);
/* Each observer runs on the main thread after every wl3_players_begin: a peer starting to host, joining a host or
 * leaving its session. At most four; false when they are taken. */
bool wl3_players_observe_sessions(void (*observer)(void));
void wl3_players_set_local(int faction, const char *reference);
int wl3_players_assign(const char *key, const char *reference, const void *connection, int id);
void wl3_players_remove(const void *connection);
bool wl3_players_roster(const int factions[3]);
/* Strict two-record persistence. Parsing commits only a fully valid document. */
bool wl3_players_parse(const char *text);
bool wl3_players_format(char *out, size_t size);
bool wl3_players_load(const wchar_t *path);
bool wl3_players_save(const wchar_t *path);
/* DebugHooks=1 only. t06 may extend the config source; returned value is immutable. */
const char *wl3_debug_player_slot(void);
void wl3_players_configure(void);
void wl3_players_set_local_reader(int (*reader)(void)); /* startup, identity_api only */
void wl3_players_set_vanilla_reader(size_t (*reader)(wl3_player *,size_t));
/* Main-thread rejoin owner-map transaction. own_save registers in post_init.
 * BEGIN retains the current runtime-ID map; ABORT restores it; COMMIT discards
 * the backup after successful reentry. False refuses unsafe rejoin. */
#define WL3_REJOIN_OWNER_BEGIN 1
#define WL3_REJOIN_OWNER_COMMIT 2
#define WL3_REJOIN_OWNER_ABORT 3
void wl3_identity_set_owner_checkpoint(int (*callback)(int action,uint32_t token));

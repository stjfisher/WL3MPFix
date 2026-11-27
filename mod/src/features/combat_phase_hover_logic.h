#pragma once
#include "combat_phase_logic.h"

/* Other players' hovered combat squares during a shared player phase (combat_phase_hover.c). The base game's square
 * event, GlobalEventInfo_CombatMovementIndicatorChanged {Position, Shape, IsShown}, has no sender, comes back to its own
 * sender and drives the one CombatPathManager.movementIndicator, which is also the local path's end square. So while a
 * phase runs, a member's square goes out as this message instead: an acting player's to the host, which checks that the
 * sender acts in that phase and relays it with its owner to every other peer, and each peer shows one copy per owner.
 *
 * Wire, both kinds, 32 bytes little endian, netmsg reliable channel 0: 'C' 'H' version kind, u32 zone netId, u32 phase
 * id, u32 seq, u8 owner slot (0 host, 1 guest A, 2 guest B), u8 shape, u8 shown, u8 0, f32 x/y/z. Kind 1 (type 0x7E41,
 * acting guest -> host) names its sender as the owner; kind 2 (0x7E42, host -> guests) names the owner the host checked.
 * seq is the owner's own counter, so a show that arrives after a later one, or a repeat, can't bring a square back. */
#define WL3_HOVER_REQUEST 0x7E41u
#define WL3_HOVER_SHOW 0x7E42u
#define WL3_HOVER_WIRE_SIZE 32u
#define WL3_HOVER_WIRE_VERSION 1u
#define WL3_HOVER_KIND_REQUEST 1u
#define WL3_HOVER_KIND_SHOW 2u
/* CombatAStarZone.SquareShape. CombatMovementIndicator.ShowMultiplayerIndicator (0x10A7A90) turns a remote look on for
 * One (multiplayer) and FiveByFive (the 5x5 holder's multilayer square); for the other two it turns only the local
 * looks off, so the remote look last shown stays on at the new point. A copy keeps its last look for those
 * (WL3_HOVER_PART_KEEP), and one that has shown none yet shows nothing. */
#define WL3_HOVER_SHAPE_ONE 0
#define WL3_HOVER_SHAPE_THREE 1
#define WL3_HOVER_SHAPE_FIVE 2
#define WL3_HOVER_SHAPE_THREE_BY_FIVE 3
#define WL3_HOVER_SHAPES 4
#define WL3_HOVER_PART_KEEP (-2)
#define WL3_HOVER_PART_NONE (-1)
#define WL3_HOVER_PART_ONE 0
#define WL3_HOVER_PART_FIVE 1
#define WL3_HOVER_PARTS 2
int wl3_hover_part_for(int shape);

typedef struct {
    uint32_t zone_id, phase, seq;
    int owner, shape;
    bool shown;
    float pos[3];
} wl3_hover_square;
bool wl3_hover_square_ok(const wl3_hover_square *square);
bool wl3_hover_encode(unsigned char out[WL3_HOVER_WIRE_SIZE], unsigned kind, const wl3_hover_square *square);
bool wl3_hover_decode(const unsigned char *in, size_t length, unsigned kind, wl3_hover_square *square);

/* What a peer does with its own pending square: BASE publishes the base event (not a member of a running phase in the
 * selected character's fight), SEND sends it as this message (acting), DROP discards it (a member that has ended, or
 * the ally stage: every peer hides that owner's copy on its view change). */
typedef enum { WL3_HOVER_ROUTE_BASE, WL3_HOVER_ROUTE_SEND, WL3_HOVER_ROUTE_DROP } wl3_hover_route;
wl3_hover_route wl3_hover_route_for(const wl3_phase *view, int local);

typedef enum {
    WL3_HOVER_ACCEPT,
    WL3_HOVER_NOT_PLAYER,
    WL3_HOVER_FORGED,
    WL3_HOVER_OWN,
    WL3_HOVER_NO_PHASE,
    WL3_HOVER_OTHER_PHASE,
    WL3_HOVER_NOT_ACTING,
    WL3_HOVER_STALE
} wl3_hover_verdict;
const char *wl3_hover_verdict_name(wl3_hover_verdict verdict);
typedef struct { uint32_t zone_id[WL3_PHASE_SLOTS], phase[WL3_PHASE_SLOTS], seq[WL3_PHASE_SLOTS]; } wl3_hover_seen;
/* view: the phase running in the square's fight on this peer, or NULL. An accepted square is recorded with
 * wl3_hover_record once it has been relayed or shown. */
wl3_hover_verdict wl3_hover_host_judge(const wl3_hover_seen *seen, const wl3_phase *view, int sender, const wl3_hover_square *square);
wl3_hover_verdict wl3_hover_peer_judge(const wl3_hover_seen *seen, const wl3_phase *view, int local, const wl3_hover_square *square);
void wl3_hover_record(wl3_hover_seen *seen, const wl3_hover_square *square);
/* A fight that is cleaned up takes its records with it, so a later fight with its net id and phase ids starts afresh. */
void wl3_hover_seen_forget(wl3_hover_seen *seen, uint32_t zone_id);

typedef struct {
    uintptr_t zone[WL3_PHASE_SLOTS];
    uint32_t phase[WL3_PHASE_SLOTS];
    uint64_t shown_at[WL3_PHASE_SLOTS];
    bool shown[WL3_PHASE_SLOTS], has_look[WL3_PHASE_SLOTS];
    int look[WL3_PHASE_SLOTS];
} wl3_hover_copies;
/* An accepted square on its owner's copy at now: the part the copy shows (WL3_HOVER_PART_ONE or _FIVE), or
 * WL3_HOVER_PART_NONE when it shows nothing. */
int wl3_hover_apply(wl3_hover_copies *copies, uintptr_t zone, const wl3_hover_square *square, uint64_t now);
/* After this peer's view of zone's phase changed: the copies to hide (owner slot bits), those whose owner no longer acts
 * in that phase, or all of the fight's when its phase ended. */
unsigned wl3_hover_view_hides(wl3_hover_copies *copies, uintptr_t zone, const wl3_phase *view);
/* The fight is dropped, and zone may be freed after this: its copies hide. */
unsigned wl3_hover_forget(wl3_hover_copies *copies, uintptr_t zone);
void wl3_hover_lost(wl3_hover_copies *copies, int slot);

/* The base game sends a square only when it changes, so the sender repeats its shown square every
 * WL3_HOVER_HEARTBEAT_MS while it acts, and a peer hides a copy whose owner sent nothing for WL3_HOVER_LEASE_MS: the
 * bound on a hide that every trigger missed. Both count game time (LifeCycleManager.gameTimer, the clock the base send
 * repeats on), read when that send runs, so a paused game stops both, and both move in steps of the base send interval:
 * the lease's margin holds while that interval is at most WL3_HOVER_TICK_MAX_MS. */
#define WL3_HOVER_HEARTBEAT_MS 5000u
#define WL3_HOVER_LEASE_MS 15000u
#define WL3_HOVER_TICK_MAX_MS 1000u
unsigned wl3_hover_expired(wl3_hover_copies *copies, uint64_t now);

typedef struct {
    wl3_hover_square last;
    uint64_t sent_at, away_since;
    bool sent, away;
} wl3_hover_sender;
void wl3_hover_sent(wl3_hover_sender *sender, const wl3_hover_square *square, uint64_t now);
/* From here the last square is neither repeated nor hidden again by this player. */
void wl3_hover_withdraw(wl3_hover_sender *sender);
bool wl3_hover_heartbeat_due(const wl3_hover_sender *sender, const wl3_phase *view, uint32_t zone_id, int local, uint64_t now);
/* The last square this player sent still shows in a phase it acts in (last_view: that fight's phase on this peer), while
 * its pending square goes elsewhere (route and zone_id): those copies must be told to hide. */
bool wl3_hover_left_behind(const wl3_hover_sender *sender, const wl3_phase *last_view, int local, wl3_hover_route route, uint32_t zone_id);
/* A pending square whose own IsShown is shown, with the selection's fight (view, zone_id) and the phase of the fight the
 * last sent square showed in (last_view): its route, whether a hide left behind there goes out first, and whether the
 * pending square is that hide itself, which is then dropped (redirected). */
typedef struct { wl3_hover_route route; bool hide_left_behind, redirected; } wl3_hover_action;
wl3_hover_action wl3_hover_pending_action(const wl3_hover_sender *sender, const wl3_phase *view, uint32_t zone_id, int local,
                                          const wl3_phase *last_view, bool shown);
/* At each tick, with the route and fight this player's square would take now: a shown last square whose owner has been
 * elsewhere for longer than the lease is withdrawn, as the receivers have hidden it by then, so the heartbeat can't
 * bring it back on return; a shorter absence keeps it. */
void wl3_hover_track(wl3_hover_sender *sender, wl3_hover_route route, uint32_t zone_id, uint64_t now);
void wl3_hover_sender_forget(wl3_hover_sender *sender, uint32_t zone_id);

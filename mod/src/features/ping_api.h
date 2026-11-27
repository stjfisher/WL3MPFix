#pragma once
/* t32-ping: hooks between the production ping feature (ping.c) and its local-test commands (ping_debugcmd.c).
 * Main thread only. None of these is used by release code paths. */
#include <stddef.h>
#include <stdint.h>

typedef struct {
    unsigned long polls, combos, no_ground, gated, local_rate, requests_sent, request_send_fail;
    unsigned long host_accepted, host_refused[6], shows_received, shows_dropped, shown, sound_ok, sound_fail;
    unsigned long markers, names, minimap, expired, injected, edge_frames;
    unsigned long cursor_hit_frames; int cursor_did_hit; /* CursorManager.didHit seen by the last tick */
    int active;
    /* fix round 1: Alt+right input */
    unsigned long alt_presses, click_decisions[9], releases_swallowed, swallow_expired, local_only;
    int last_decision, swallow_pending, alt_now, debug_alt;
    /* fix round 1: session mode and the MaxPlayers=2 transport */
    int mode, host_capable, hello_attempts, capable_guests, simulate_vanilla;
    unsigned long unet_registrations, unet_received, unet_dropped, unet_skipped_incapable;
    unsigned long hello_sent, hello_deferred, hello_received, hello_acks_sent, hello_acks_received;
} wl3_ping_stats;

/* Queue one synthetic ping for the next tick at screen pixel (sx, sy) of the main camera, bypassing the input
 * handlers (round-1 path; the input path itself is driven with wl3_ping_debug_input/button). Everything after the
 * input read (ground raycast, gate, rate limit, network, display, sound) is the production path. Returns 0 when the
 * feature is inactive. */
int wl3_ping_debug_inject_screen(float sx, float sy);
/* World point -> main-camera screen pixel (x, y, depth). */
int wl3_ping_debug_world_to_screen(const float world[3], float out[3]);
/* Guest only: send `count` raw requests claiming `owner` (no local rate limit). Returns the number SendBytes took. */
int wl3_ping_debug_forge(int owner, const float pos[3], int count);
void wl3_ping_debug_stats(wl3_ping_stats *out);
/* Recent shown pings: up to max entries {owner, id, x, y, z, sound playing id, marker parts, age ms}. */
typedef struct { int owner; uint32_t id; float pos[3]; uint32_t sound; int marker_parts, minimap, name; uint32_t age_ms; } wl3_ping_record;
size_t wl3_ping_debug_recent(wl3_ping_record *out, size_t max);
/* Probe-session knobs: center|ring (GlobalFx field or "none"), sprite (MiniMapElement sprite field), sound (Wwise
 * event id), gain (emission multiplier). Returns 0 for an unknown key or bad value. */
int wl3_ping_debug_set(const char *key, const char *value);
/* Newest active ping's managed objects (borrowed, this callback only): root GameObject, centre and ring parts,
 * minimap widget and edge indicator; kind = "root", "center", "ring", "minimap", "edge". Returns parts visited. */
typedef void (*wl3_ping_part_fn)(const char *kind, void *object, void *context);
int wl3_ping_debug_parts(wl3_ping_part_fn fn, void *context);
/* Probe: spawn one candidate visual ("move" or a GlobalFx field) at a world point for 6 s; returns its GameObject. */
void *wl3_ping_debug_spawn(const char *what, const float pos[3], float scale);
/* Post one Wwise event through the ping's own 2D sound path; returns the Wwise playing id (0 = failed). */
uint32_t wl3_ping_debug_play(uint32_t sound_event);
/* Fix round 1 local-test input: alt -1 = real keys, 0/1 = forced; buttons 1 = the right-button "held" state used by
 * the stale-release guard comes from wl3_ping_debug_button (-1 keeps the current setting). */
void wl3_ping_debug_input(int alt, int buttons);
/* InputManager.OnButtonDown (down=1) / OnButtonUp (down=0) for a Rewired action through the hooked entries, with the
 * InputManager singleton (what InputEventManager.Update does for a real press). Returns 1/0 (handled) or -1. */
int wl3_ping_debug_button(int action, int down);
/* Behave like a peer without the ping feature (MaxPlayers=2 proof): unregister the UNET handlers, never HELLO,
 * leave Alt+right-click to the game. */
void wl3_ping_debug_simulate_vanilla(int on);
/* Right-button state for the stale-release guard when a test dispatches a synthetic press/release itself. */
void wl3_ping_debug_right_held(int held);

#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* ap_trace's rules, with no game calls: the attacks it follows on this peer, a completion's outcome, a command's
 * verdict and the names of the game functions that shut an attack down. */

#define WL3_APT_ATTACKS 32u
typedef struct {
    uintptr_t action;
    uint32_t net, rpc_count, made;
    bool commanded, activated, completed, charged;
} wl3_apt_attack;
typedef struct {
    wl3_apt_attack a[WL3_APT_ATTACKS];
    uint32_t made;
} wl3_apt_book;
wl3_apt_attack *wl3_apt_find(wl3_apt_book *b, uintptr_t action);
/* The attack's entry, a new one when it has none; with the book full the entry made longest ago gives way. */
wl3_apt_attack *wl3_apt_track(wl3_apt_book *b, uintptr_t action, uint32_t net, uint32_t rpc_count);
bool wl3_apt_forget(wl3_apt_book *b, uintptr_t action, wl3_apt_attack *was);

/* An IsComplete call that returned true: AIAction_Attack.IsComplete charges a Pc and clears its free attack, plays a
 * lucky action instead, or, for an attack whose Activate found its target invalid (down, not revivable), returns at
 * once with neither. UNCHARGED: none of the three was seen. */
typedef enum { WL3_APT_CHARGED, WL3_APT_LUCKY, WL3_APT_SKIPPED, WL3_APT_UNCHARGED } wl3_apt_outcome;
wl3_apt_outcome wl3_apt_completion(bool skip_invalid, bool lucky, bool charged);
const char *wl3_apt_outcome_name(wl3_apt_outcome o);

/* An attack command's body on this peer: AIBehaviour_Base.CommandAbilityAttack returns before queuing anything when
 * Mob.IsCurrentlyAttacking holds (outside an item use). */
typedef enum { WL3_APT_QUEUED, WL3_APT_ALREADY_ATTACKING, WL3_APT_NOT_QUEUED } wl3_apt_command;
wl3_apt_command wl3_apt_command_verdict(bool queued, bool attacking_before);
const char *wl3_apt_command_name(wl3_apt_command c);

/* The game functions that shut an attack down (the five callers of AIAction.DoShutdown, which tail-jumps into
 * AIAction_Attack.Shutdown) and the ones above them, by entry RVA, sorted. */
typedef struct {
    uint32_t rva;
    const char *name;
} wl3_apt_frame;
extern const wl3_apt_frame wl3_apt_frames[];
extern const size_t wl3_apt_frame_count;
const char *wl3_apt_frame_name(uint32_t entry_rva);
/* entry_rvas: 0 for a frame outside GameAssembly. */
size_t wl3_apt_frames_text(char *out, size_t size, const uint32_t *entry_rvas, size_t n);

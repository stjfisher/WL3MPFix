#pragma once
/* t43-squad-load: pure policy for skipping the load-time squad (party management) screen.
 * No game calls; shared by squad_load.c and mod/test/test_squad_load.c.
 * Evidence and rationale: agents/t43-squad-load/REPORT.md. */
#include <stddef.h>

/* One live PC as the host sees it when the load transition reaches TransitionState.ManagePartyWindow (18).
 * current  = Mob.faction now.
 * intended = own_save's intended owner (the saved PcData.faction captured before identity_orphans/D8),
 *            or current when unknown.
 * ranger   = native PartyMemberTrade.IsPlayerCreatedCharacter (companion id -1/0). */
typedef struct { int current, intended, ranger; } wl3_sq_pc;

enum wl3_sq_reason {
    WL3_SQ_SKIP = 0,          /* every present player would press Ready on a valid, settled party */
    WL3_SQ_SETTING,           /* host's WL3MPFix.ini ShowSquadScreenOnLoad=1 */
    WL3_SQ_NOT_HOST,          /* only the host decides (the stage is server-only anyway) */
    WL3_SQ_ROSTER,            /* identity roster unknown or the host is not in it */
    WL3_SQ_PARTY_SIZE,        /* 0 or more than 6 PCs */
    WL3_SQ_OWNER,             /* a PC has no player owner (saved or current) */
    WL3_SQ_REDISTRIBUTED,     /* a present player controls a PC whose saved owner is someone else (e.g. the
                                 vanilla 50/50 split of a single-player save): a real decision */
    WL3_SQ_CAPS,              /* more than 4 created rangers or 4 companions */
    WL3_SQ_NO_RANGER,         /* a present player would own no created ranger (new seat, 2P save with 3 players...) */
    WL3_SQ_REASON_COUNT
};

/* show_setting: 1 when the host asked to always see the screen. present: identity bits 1=host, 2=A, 4=B.
 * Returns an enum wl3_sq_reason. *settled (optional) is 1 when every PC is already controlled by its
 * effective owner (no D8 hand-over pending). */
int wl3_sq_decide(int show_setting, int local_faction, unsigned present, const wl3_sq_pc *pcs, size_t count,
                  int *settled);
const char *wl3_sq_reason_text(int reason);
/* Effective controller after D8: the intended owner when present, else the host. -1 for a non-player owner. */
int wl3_sq_effective(int intended, unsigned present);
/* "0" or "1", surrounding blanks ignored. Returns 1 and stores the value on success. */
int wl3_sq_parse_flag(const char *text, int *out);

/* Runtime side (squad_load.c), game thread only. */
typedef struct {
    unsigned decisions, skips, replications;
    int last_reason, last_settled, last_replicated, last_setting, last_count;
    unsigned last_present;
} wl3_sq_stats;
void wl3_squad_load_stats(wl3_sq_stats *out);
/* [WL3MPFix] ShowSquadScreenOnLoad in the WL3MPFix.ini the core reads: 1 = show the screen, 0 = skip (default;
 * also for a missing or invalid value). */
int wl3_squad_load_setting(void);
/* Writes the key (the local-test instance's ini in a harness run). Returns 1 on success. */
int wl3_squad_load_write_setting(int show);
/* squad_load_option.c: the Options element (borrowed; NULL before Options -> Gameplay was opened). */
void *wl3_squad_load_option_element(void);

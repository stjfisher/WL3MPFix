#pragma once
#include "combat_phase_logic.h"
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* The host's command queue in a shared player phase: players' commands other than moves run one at a time, beside
 * everyone's moves and the host's own reactions, turrets and NPCs. Each fight keeps its own queue. A command is a record
 * from the moment the host has it until it has finished on the host's copy of its character: queued, then armed when the
 * host runs its handler, then confirmed once an AI action the handler's RPC adds lands on that copy. A host-AI attack
 * added during the phase (a reaction, a turret's shot) is a hold, which blocks the next start until it ends. A guest's
 * move or equipment change for a character with a command waits beside the queue (held) until that command has
 * finished, and a member's End Turn waits until its commands have run (ending). */

typedef enum {
    WL3_CQ_ATTACK,
    WL3_CQ_AREA,
    WL3_CQ_ITEM,
    WL3_CQ_MELEE_WALK,
    WL3_CQ_RELOAD,
    WL3_CQ_CROUCH,
    WL3_CQ_AMBUSH,
    WL3_CQ_INTERACT,
    WL3_CQ_CONVERSATION,
    WL3_CQ_CLASSES
} wl3_cq_class;
const char *wl3_cq_class_name(int klass);

/* Why a command is dropped or refused: the game's CanAttackReason values, shown with the game's own translated text, then
 * the mod's own. */
enum {
    WL3_CQ_OK = 0,
    WL3_CQ_G_INVALID_TARGET,
    WL3_CQ_G_OUT_OF_RANGE,
    WL3_CQ_G_OUT_OF_SIGHT,
    WL3_CQ_G_NO_AP,
    WL3_CQ_G_OUT_OF_AMMO,
    WL3_CQ_G_JAMMED,
    WL3_CQ_G_AOE_NOT_ALLOWED,
    WL3_CQ_G_CONE_HITS_FRIENDS,
    WL3_CQ_GAME_REASONS = WL3_CQ_G_CONE_HITS_FRIENDS,
    /* The game's CanUseAbilityReason values 1-12 (AbilityInstance.GetCanUseAbilityReason) as WL3_CQ_U_BASE + the value,
     * shown with the game's own text. */
    WL3_CQ_U_BASE = 16,
    WL3_CQ_U_FIRST = WL3_CQ_U_BASE + 1,
    WL3_CQ_U_LAST = WL3_CQ_U_BASE + 12,
    WL3_CQ_R_ENDED = 32,
    WL3_CQ_R_DOWN,
    WL3_CQ_R_GONE,
    WL3_CQ_R_FIGHT_ENDED,
    WL3_CQ_R_FULL,
    WL3_CQ_R_REPLAY,
    WL3_CQ_R_BUSY,
    WL3_CQ_R_LEFT,
    /* Mob.CanMoveAndInteract's refusals as InputManager.Interact shows them: within range, out of range. */
    WL3_CQ_R_CANT_INTERACT,
    WL3_CQ_R_OUT_OF_REACH,
    WL3_CQ_R_LAST = WL3_CQ_R_OUT_OF_REACH
};
bool wl3_cq_reason_valid(int reason);
/* The approved English text of a mod reason; NULL for the reasons the game's own text shows and for a player who left
 * (nobody to tell). */
const char *wl3_cq_reason_text(int reason);
const char *wl3_cq_reason_name(int reason);
/* A CanUseAbilityReason as a reason here (0 for 0 or a value out of range), and back (0 for any other reason). */
int wl3_cq_use_reason(int game);
int wl3_cq_use_reason_game(int reason);
int wl3_cq_reason_ui_text(int reason);

/* The capacities can be set smaller on the compiler's command line, for the exhaustive model's state size. */
#ifndef WL3_CQ_RECORDS
#define WL3_CQ_RECORDS 32u
#endif
#ifndef WL3_CQ_HOLDS
#define WL3_CQ_HOLDS 16u
#endif
/* Frames from the handler to its first added action before an armed record counts as one the game didn't start: the
 * host's own client runs the handler's RPC at its next update or the one after. */
#define WL3_CQ_ARMING_FRAMES 10
#define WL3_CQ_OUT_OF_ACTING_FRAMES 10
#define WL3_CQ_TIMEOUT_MS 15000u
#define WL3_CQ_CONVERSATION_MS 120000u
#define WL3_CQ_ACTING_STATE 3
#define WL3_CQ_AMBUSH_STATE 4
#define WL3_CQ_TURN_END_STATE 0

typedef enum { WL3_CQ_QUEUED, WL3_CQ_ARMED, WL3_CQ_CONFIRMED } wl3_cq_state;
typedef struct {
    uint32_t id, character, issue;
    int faction; /* the commanded character's owner, which decides the member, as End Turn is judged */
    wl3_cq_class klass;
    bool guest, talking;
    wl3_cq_state state;
    uint64_t queued_ms, started_ms, talk_first_ms, talk_last_ms;
    int started_frame;
    int left_acting_frame; /* -1: still acting */
    uint32_t sent_behind;  /* a queued guest record: what its issuer last heard */
    unsigned sent_place;
} wl3_cq_record;
/* owner: the character the action is for (a conversation's wait is its conversingWithPc's), and faction that
 * character's owner; mob_net_id: the mob it's added to. carried: an action of a running command a merge carried in,
 * which is still its owner's command (a change for that character waits, and its member's End Turn waits). Any other
 * hold its owner has (a listener's conversation wait, its end-of-turn Prepare, an action after its record finished) holds
 * only the next start. */
typedef struct {
    uintptr_t action; /* compared only */
    uint32_t mob_net_id, owner;
    uint32_t aib_handle, action_handle; /* the caller's, carried only */
    uint64_t since_ms;
    uint32_t bound_ms;
    int faction;
    bool carried;
} wl3_cq_hold;
typedef enum {
    WL3_CQ_CHANGE_MOVE,
    WL3_CQ_CHANGE_EQUIPMENT,
    WL3_CQ_CHANGE_MOD,
    WL3_CQ_CHANGE_TAKEN,
    WL3_CQ_CHANGE_GRANT,
    WL3_CQ_CHANGE_KINDS
} wl3_cq_change;
typedef struct {
    uint32_t id, character;
    int faction;
    wl3_cq_change kind;
    uint64_t since_ms;
} wl3_cq_held;
#ifndef WL3_CQ_HELD
#define WL3_CQ_HELD 8u
#endif
/* Records, holds and held changes each in arrival order. ending: the members (wl3_phase_bit) whose End Turn waits for
 * their commands; unsettled: those of them whose commands have all left while a character of theirs still acts, since
 * unsettled_since_ms (by member slot). */
typedef struct {
    wl3_cq_record rec[WL3_CQ_RECORDS];
    unsigned count;
    wl3_cq_hold hold[WL3_CQ_HOLDS];
    unsigned holds;
    wl3_cq_held held[WL3_CQ_HELD];
    unsigned helds;
    unsigned ending, unsettled;
    uint64_t unsettled_since_ms[WL3_PHASE_SLOTS];
    uint32_t next_id;
} wl3_cq_queue;

int wl3_cq_find(const wl3_cq_queue *q, uint32_t character);
int wl3_cq_find_id(const wl3_cq_queue *q, uint32_t id);
int wl3_cq_running(const wl3_cq_queue *q);
/* No record, hold or held change: the phase may proceed past its members. */
bool wl3_cq_idle(const wl3_cq_queue *q);
void wl3_cq_remove(wl3_cq_queue *q, unsigned index);
bool wl3_cq_waiting(const wl3_cq_queue *q, uint32_t character);

/* Admission at a guest's command entry or a host click. PASS leaves the command to the base game (no phase in its
 * fight, or its owner isn't a member); RUN means the shell runs it now, its record armed; QUEUE keeps it; REFUSE drops
 * it with the reason. A member that has ended or whose End Turn waits gets "ended", and with no room in the queue or
 * the shell a command gets "too many actions queued". is_free (InputManager.CanCommandPC's answer for the character on
 * the host's copy) is read only when wl3_cq_may_run_now says a command could run now. */
typedef struct {
    wl3_cq_class klass;
    int faction;
    uint32_t character, issue;
    bool guest, standing, is_free;
    bool room; /* the shell can keep the command */
    uint64_t now_ms;
    int frame;
} wl3_cq_submit;
typedef enum { WL3_CQ_PASS, WL3_CQ_RUN, WL3_CQ_QUEUE, WL3_CQ_REFUSE } wl3_cq_admit_kind;
typedef struct {
    wl3_cq_admit_kind kind;
    int reason;
    uint32_t id;
} wl3_cq_admission;
bool wl3_cq_may_run_now(const wl3_cq_queue *q, const wl3_phase *phase);
wl3_cq_admission wl3_cq_admit(wl3_cq_queue *q, const wl3_phase *phase, const wl3_cq_submit *s);
const char *wl3_cq_admit_name(int kind);

/* A guest's move or equipment change for a character in a phase fight. MOD: a mod fitted from the inventory, whose
 * item the issuer's peer takes out of the inventory in a command of its own after this one, so it is never refused;
 * TAKEN: an equip from the inventory, whose item that peer has taken out before sending it; GRANT: items the game
 * gives (a quirk, a specialization, a new look), not from the inventory. A change for a character with a command (a
 * record, or a carried hold it owns: a running command a merge carried in) or with an earlier change still held
 * follows its kind's row. rule: pass at once, or wait up to WL3_CQ_CHANGE_HOLD_MS for that character to have no
 * command, then run, and past the bound refuse or run. ended_refuses: refused for a member that has ended or whose End
 * Turn waits, and, once held, when its member has ended. one_waiting: refused behind a held change of the same kind for
 * the same character. */
typedef enum { WL3_CQ_PASS_AT_ONCE, WL3_CQ_HOLD_THEN_REFUSE, WL3_CQ_HOLD_THEN_RUN } wl3_cq_change_rule;
typedef struct {
    wl3_cq_change_rule rule;
    bool ended_refuses, one_waiting;
} wl3_cq_change_row;
const wl3_cq_change_row *wl3_cq_rule_for(wl3_cq_change kind);
#define WL3_CQ_CHANGE_HOLD_MS 2000u
typedef struct {
    wl3_cq_change kind;
    int faction;
    uint32_t character;
    uint64_t now_ms;
    bool room; /* the shell can keep the change's bytes */
} wl3_cq_change_submit;
typedef enum { WL3_CQ_CHANGE_ADMIT_PASS, WL3_CQ_CHANGE_ADMIT_HOLD, WL3_CQ_CHANGE_ADMIT_REFUSE } wl3_cq_change_admit_kind;
typedef struct {
    wl3_cq_change_admit_kind kind;
    int reason;
    uint32_t id;
} wl3_cq_change_admission;
bool wl3_cq_has_command(const wl3_cq_queue *q, uint32_t character);
/* q may be NULL (a fight with no queue). */
wl3_cq_change_admission wl3_cq_change_admit(wl3_cq_queue *q, const wl3_phase *phase, const wl3_cq_change_submit *s);
int wl3_cq_held_find(const wl3_cq_queue *q, uint32_t character);

/* End Turn for a member with commands (records, or carried holds of its characters) or held changes: true when the
 * member's end waits for them (and an end already waiting stays so); the tick reports it due once they have all left the
 * queue, held changes after the command they waited for, and none of the member's characters still acts on the host's
 * copy (up to WL3_CQ_SETTLE_MS), or cancelled once the member has ended otherwise or the phase has. A player's earlier
 * move or change is applied or refused before the End Turn they sent after it, so their own End Turn doesn't refuse it
 * as "turn ended". */
bool wl3_cq_defer_end(wl3_cq_queue *q, int faction);
bool wl3_cq_ending(const wl3_cq_queue *q, int faction);
/* Pc.EndCombatTurn_Server fires a character's end-of-turn Prepare only when it isn't acting (combatActionState 3);
 * otherwise it sets a flag for the action's completion (Pc.RemoveActionPoints, or combat_prepare at an attack's charge or
 * a lucky completion), which a completion that makes no charge call (an invalid attack, a no-charge action) leaves to
 * the next turn start's net, and the game leaves the acting state an update after the last action has left its list.
 * So a waiting End Turn waits for that too, up to this bound, past which it runs anyway so a stuck state can't hold the
 * phase. */
#define WL3_CQ_SETTLE_MS 2000u

/* A running record's progress on the host's copy: live = its recorded actions still in their action lists; talking =
 * an AIAction_WaitForConversation is among them. */
typedef struct {
    int frame, action_state;
    uint64_t now_ms;
    bool standing, talking;
    unsigned live;
} wl3_cq_obs;
typedef enum {
    WL3_CQ_RUNNING,
    WL3_CQ_DONE_ACTIONS,
    WL3_CQ_DONE_AMBUSH,
    WL3_CQ_DONE_NO_ACTION,
    WL3_CQ_DONE_DOWN,
    WL3_CQ_DONE_STATE,
    WL3_CQ_DONE_TIMEOUT,
    WL3_CQ_DONE_CONVERSATION,
    WL3_CQ_DONE_PHASE_ENDED
} wl3_cq_progress;
/* An action AIBehaviour.AddAction adds on the host's copy: an attack (assignable to AIAction_Attack), a conversation's
 * wait (AIAction_WaitForConversation) or any other. */
typedef enum { WL3_CQ_ADDED_ATTACK, WL3_CQ_ADDED_WAIT, WL3_CQ_ADDED_OTHER } wl3_cq_added_kind;
typedef enum { WL3_CQ_ADD_IGNORE, WL3_CQ_ADD_CREDIT, WL3_CQ_ADD_HOLD } wl3_cq_attribution_kind;
typedef struct {
    wl3_cq_attribution_kind kind;
    int index;
    uint32_t bound_ms;
} wl3_cq_attribution;
/* Whose an added action is. character is the net id of the action's character: for a wait the PC whose conversation it
 * waits for (conversingWithPc, which the game sets on the NPC's wait), or the mob it's added to when that is null (the
 * game's waits for the party PCs listening in); for anything else the mob it's added to. q is that character's fight's
 * queue, or NULL for a fight with no queue yet. */
wl3_cq_attribution wl3_cq_on_added(const wl3_cq_queue *q, uint32_t character, wl3_cq_added_kind kind);
uint32_t wl3_cq_hold_bound(wl3_cq_added_kind kind);
void wl3_cq_added(wl3_cq_record *r);
wl3_cq_progress wl3_cq_observe(wl3_cq_record *r, const wl3_cq_obs *o);
const char *wl3_cq_progress_name(int progress);

/* An action already held keeps its first entry. False when the table is full. */
bool wl3_cq_hold_add(wl3_cq_queue *q, const wl3_cq_hold *h);
int wl3_cq_hold_find(const wl3_cq_queue *q, uintptr_t action);
void wl3_cq_hold_end(wl3_cq_queue *q, unsigned index);
bool wl3_cq_hold_expired(const wl3_cq_hold *h, uint64_t now_ms);

/* The waiting cue: the character whose action runs or holds ahead (0 none), and a queued record's 1-based place among
 * the queued (0 for one that isn't queued). */
uint32_t wl3_cq_behind(const wl3_cq_queue *q);
unsigned wl3_cq_place(const wl3_cq_queue *q, unsigned index);
/* What the member's first queued command waits behind (0 when it has none queued, or nothing runs or holds ahead). So
 * after End Turn the label shows nothing while the member's last command runs, as the owners ruled. */
uint32_t wl3_cq_waits_behind(const wl3_cq_queue *q, int faction);
/* An issuer's queued commands as its verdicts last told it: the cue names what the first in line waits behind. */
typedef struct {
    uint32_t character, behind;
    unsigned place;
} wl3_cq_cue;
uint32_t wl3_cq_cue_behind(const wl3_cq_cue *cues, unsigned n);

/* The tick of a fight whose phase runs. The questions are the shell's, each asked only when the step needs the answer;
 * ctx is passed back. */
typedef struct {
    void *ctx;
    /* A queued record's own reason to drop (its character left the fight or is down, its guest is gone), or 0. */
    int (*queued_reason)(void *ctx, const wl3_cq_record *r);
    /* The running record's facts: standing, action_state, live, talking. */
    void (*observe)(void *ctx, const wl3_cq_record *r, wl3_cq_obs *o);
    bool (*hold_listed)(void *ctx, const wl3_cq_hold *h);
    bool (*is_free)(void *ctx, const wl3_cq_record *r);
    /* The game's own tests that the record about to start can still run as it was issued: 0, or the drop's reason. */
    int (*recheck)(void *ctx, const wl3_cq_record *r);
    /* Whether a character of the member is still in combatActionState 3 on the host's copy (which one in *who). */
    bool (*acting)(void *ctx, int faction, uint32_t *who);
} wl3_cq_facts;
typedef enum {
    WL3_CQ_FX_DROP,
    WL3_CQ_FX_FINISH,
    WL3_CQ_FX_HOLD_END,
    WL3_CQ_FX_CHANGE_RUN,
    WL3_CQ_FX_CHANGE_REFUSE,
    WL3_CQ_FX_END,
    WL3_CQ_FX_START,
    WL3_CQ_FX_QUEUED
} wl3_cq_fx_kind;
typedef enum { WL3_CQ_AT_QUEUED, WL3_CQ_AT_RECHECK, WL3_CQ_AT_RUN, WL3_CQ_AT_PHASE_END, WL3_CQ_AT_ARRIVAL } wl3_cq_drop_stage;
typedef enum { WL3_CQ_HOLD_LEFT, WL3_CQ_HOLD_TIMED_OUT, WL3_CQ_HOLD_PHASE_ENDED } wl3_cq_hold_end_why;
typedef enum { WL3_CQ_CHANGE_FREE, WL3_CQ_CHANGE_TIMED_OUT, WL3_CQ_CHANGE_PHASE_ENDED, WL3_CQ_CHANGE_CLEANED_UP } wl3_cq_change_why;
/* UNSETTLED: at the settle bound, rec.character still acting. */
typedef enum { WL3_CQ_END_DUE, WL3_CQ_END_UNSETTLED, WL3_CQ_END_CANCELLED, WL3_CQ_END_PHASE_ENDED } wl3_cq_end_why;
typedef struct {
    wl3_cq_fx_kind kind;
    wl3_cq_record rec; /* DROP and FINISH: as it left the queue; END: only character, for UNSETTLED */
    wl3_cq_hold hold;  /* HOLD_END */
    wl3_cq_held held;  /* CHANGE_RUN and CHANGE_REFUSE: as it left the table */
    int why;           /* DROP and CHANGE_REFUSE: the reason; FINISH: a wl3_cq_progress; HOLD_END: a wl3_cq_hold_end_why;
                          CHANGE_RUN: a wl3_cq_change_why; END: a wl3_cq_end_why */
    int faction;       /* END */
    wl3_cq_drop_stage at;
    bool notify; /* DROP: its issuer hears why (a guest by verdict, the host by the cue); nobody is told of a guest who left */
} wl3_cq_effect;
#define WL3_CQ_EFFECTS (2u * WL3_CQ_RECORDS + WL3_CQ_HOLDS + WL3_CQ_HELD + WL3_PHASE_SLOTS + 2u)
typedef struct {
    wl3_cq_effect fx[WL3_CQ_EFFECTS];
    unsigned n;
} wl3_cq_effects;
/* In order: queued records the phase (an ended member) or the shell no longer allows drop; the running record finishes
 * once wl3_cq_observe says so; holds whose action left its list or that ran past their bound end; held changes whose
 * character has no command now run, in arrival order, and those past their bound follow their rule (a held move whose
 * member has ended meanwhile is refused); ending members whose commands and held changes have all left the queue and
 * whose characters have settled end, or are cancelled when they ended otherwise; then, in the players' stage with
 * nothing running and no hold, the first queued record in
 * arrival order whose character is free is re-checked, and dropped (the next one is tried) or started; last, each
 * queued guest whose place or what it waits behind changed hears again. */
void wl3_cq_tick(wl3_cq_queue *q, const wl3_phase *phase, uint64_t now_ms, int frame, const wl3_cq_facts *facts, wl3_cq_effects *fx);
/* The started record's handler failed: it drops (could not start), and the shell ticks again for the next one. */
void wl3_cq_run_failed(wl3_cq_queue *q, uint32_t id, wl3_cq_effects *fx);
/* Drops a command wl3_cq_admit let run at once whose re-check failed, as a release's re-check drops it: its issuer hears
 * "dropped" with the reason and its busy state clears. */
void wl3_cq_drop_on_arrival(wl3_cq_queue *q, uint32_t id, int reason, wl3_cq_effects *fx);
/* cost: what the host's copy will charge, negative when unknown (the game's own test then judges the AP). */
int wl3_cq_ap_reason(int cost, int ap);
/* The fight's phase has ended: queued records drop (fight ended), the running record finishes, every hold ends, held
 * changes run (the shell carries one whose character is now in another phase fight there) and each waiting End Turn is
 * cancelled. */
void wl3_cq_retire(wl3_cq_queue *q, wl3_cq_effects *fx);
/* The fight is cleaned up: each held change goes as at its bound, a mod fitted (CLEANED_UP) and the others refused
 * (fight ended). */
void wl3_cq_drop_changes(wl3_cq_queue *q, wl3_cq_effects *fx);

/* Issue counts. Both ends count every held-class command of a character in the order UNET carries them: the guest each
 * send off the server, the host each arrival from that guest's connection, so a verdict names its command by count. A
 * new input object starts the counts over. */
#ifndef WL3_CQ_COUNTED
#define WL3_CQ_COUNTED 64u
#endif
typedef struct {
    uintptr_t connection; /* compared only */
    uint32_t character[WL3_CQ_COUNTED], count[WL3_CQ_COUNTED];
    unsigned n, next;
} wl3_cq_counts;
uint32_t wl3_cq_count(wl3_cq_counts *c, uintptr_t connection, uint32_t character);
uint32_t wl3_cq_count_peek(const wl3_cq_counts *c, uint32_t character);

/* The issuing peer's block: the counts of a character's held clicks made in this peer's phase view of a fight that have
 * no terminal verdict yet. It holds while any is open, up to WL3_CQ_BLOCK_MS from the oldest. */
#ifndef WL3_CQ_OPEN
#define WL3_CQ_OPEN 8u
#endif
#ifndef WL3_CQ_BLOCKS
#define WL3_CQ_BLOCKS 32u
#endif
#define WL3_CQ_BLOCK_MS 30000u
typedef struct {
    uint32_t character, open[WL3_CQ_OPEN];
    uintptr_t fight; /* compared only */
    unsigned n;
    uint64_t since_ms;
} wl3_cq_block;
typedef struct { wl3_cq_block b[WL3_CQ_BLOCKS]; } wl3_cq_blocks;
void wl3_cq_block_add(wl3_cq_blocks *bs, uint32_t character, uintptr_t fight, uint32_t count, uint64_t now_ms);
/* A terminal verdict for that count: true when it was open. */
bool wl3_cq_block_answer(wl3_cq_blocks *bs, uint32_t character, uint32_t count);
bool wl3_cq_blocked(const wl3_cq_blocks *bs, uint32_t character, uint64_t now_ms);
unsigned wl3_cq_block_open(const wl3_cq_blocks *bs, uint32_t character);
/* character 0 clears every block. */
void wl3_cq_block_clear(wl3_cq_blocks *bs, uint32_t character);

/* Host -> the issuing guest, netmsg type 0x7E43, reliable channel 0, 28 bytes: 'C' 'Q', u8 version 2, u8 kind, u32 zone
 * netId, u32 phase id, u32 character netId, u32 issue count (kinds 1-3), u32 behind netId (kind 1, 0 none), u8 reason
 * (kinds 3-4, wl3_cq_reason_valid), u8 class (a wl3_cq_class for kinds 1-3, WL3_CQ_V_MOVE or WL3_CQ_V_CHANGE for
 * kind 4), u8 place (kind 1), u8 the host's AP for the character (logs only). */
#define WL3_CQ_MESSAGE 0x7E43u
#define WL3_CQ_WIRE_VERSION 2u
#define WL3_CQ_WIRE_SIZE 28u
typedef enum { WL3_CQ_V_QUEUED = 1, WL3_CQ_V_STARTED, WL3_CQ_V_DROPPED, WL3_CQ_V_REFUSED } wl3_cq_verdict_kind;
#define WL3_CQ_V_MOVE 0x40u
#define WL3_CQ_V_CHANGE 0x41u
typedef struct {
    wl3_cq_verdict_kind kind;
    uint32_t zone, phase, character, count, behind;
    uint8_t reason, klass, place, ap;
} wl3_cq_verdict;
bool wl3_cq_verdict_ok(const wl3_cq_verdict *v);
const char *wl3_cq_verdict_name(int kind);
bool wl3_cq_encode(unsigned char out[WL3_CQ_WIRE_SIZE], const wl3_cq_verdict *v);
bool wl3_cq_decode(const unsigned char *in, size_t length, wl3_cq_verdict *v);

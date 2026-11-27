#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
/* Recover after combat: which fight ends get the doctor's heal, what each of the fight's characters gets, and the
 * host's line for it. Pure. */
typedef enum { WL3_RAC_RUN, WL3_RAC_NOT_HOST, WL3_RAC_LOST, WL3_RAC_MERGING } wl3_rac_fight;
wl3_rac_fight wl3_rac_fight_verdict(bool host,bool won,bool merging);
const char *wl3_rac_fight_label(wl3_rac_fight verdict);

/* Mob.MobState's values. The game stores a byte, so another value can arrive. */
typedef enum { WL3_RAC_ALIVE, WL3_RAC_DOWNED, WL3_RAC_DEAD, WL3_RAC_INCAPACITATED } wl3_rac_state;
/* One entry of the fight's lists (CombatZone.pcs, downedPcs, incapacitatedPcs) as the host reads it right after
 * CombatZone.EndCombat_Server returned. */
typedef struct {
    const void *pc;
    wl3_rac_state state;
    int hp;
    int faction;
    bool player;
    bool vehicle;
    bool in_party;
    bool other_fight;
} wl3_rac_character;
typedef enum {
    WL3_RAC_RAISE,            /* the doctor's raise, then the heal list */
    WL3_RAC_HEAL,             /* the heal list only */
    WL3_RAC_SKIP_VEHICLE,
    WL3_RAC_SKIP_NOT_PLAYER,
    WL3_RAC_SKIP_GONE,
    WL3_RAC_SKIP_DEAD,
    WL3_RAC_SKIP_OTHER_FIGHT,
    WL3_RAC_SKIP_UNKNOWN_STATE
} wl3_rac_action;
wl3_rac_action wl3_rac_classify(const wl3_rac_character *c);
bool wl3_rac_in_heal_list(wl3_rac_action action);
const char *wl3_rac_action_label(wl3_rac_action action);

#define WL3_RAC_MAX 24
typedef struct {
    size_t count;
    wl3_rac_character who[WL3_RAC_MAX];
    wl3_rac_action action[WL3_RAC_MAX];
    size_t raised, heal_list, skipped;
    size_t dropped;    /* distinct characters past WL3_RAC_MAX, plus the unread entries (a repeat among those counts again) */
} wl3_rac_plan;
/* entries[0..n) in list order; unread is how many more non-empty entries the shell had no room to read. */
void wl3_rac_plan_build(const wl3_rac_character *entries,size_t n,size_t unread,wl3_rac_plan *out);

/* seen[i] is plan->who[i]. */
typedef struct {
    const char *name;
    uint32_t net;
    int cures;         /* effects StatusEffectInstance.get_RemovedByDoctors marks, as the heal started */
    bool raise_failed;
} wl3_rac_seen;
typedef enum { WL3_RAC_HEAL_STARTED, WL3_RAC_HEAL_NOT_STARTED, WL3_RAC_HEAL_NOBODY } wl3_rac_heal_outcome;
/* Truncated to capacity; returns the length written. */
size_t wl3_rac_line(const wl3_rac_plan *plan,const wl3_rac_seen *seen,uint32_t zone_net,wl3_rac_heal_outcome outcome,
                    char *out,size_t capacity);

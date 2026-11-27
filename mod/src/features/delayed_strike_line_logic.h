#pragma once
#include <stdbool.h>
#include <stdint.h>

/* A delayed straight-line strike is an ability whose AbilityTemplate has a delayedAbility and aimingMode StraightLine.
 * Its cast keeps two points: the aim, where the caster aimed, and the impact, where the caster's Linecast to the aim
 * first hits geometry (TargetingStraightLine.GetImpactPoint). The cast's marker and the strike's explosion are drawn at
 * the impact; the strike damages around the aim (AIAction_Attack.Init's delayed branch). */
#define WL3_DSL_STRAIGHT_LINE 1 /* AimingMode.StraightLine */
/* TargetingStraightLine.SetAimPointDirectly reports a player's aim valid only while |impact - aim| is within this on x and
 * on z. */
#define WL3_DSL_TOLERANCE 0.1f

typedef struct { float x, y, z; } wl3_dsl_point;

bool wl3_dsl_delayed_line(int aiming_mode, bool delayed);
bool wl3_dsl_off_aim(wl3_dsl_point aim, wl3_dsl_point impact);

/* The AI's candidate aim (AbilityInstance.CalculateAoeAimPosition's result): calculated is false when the base game
 * already refused it (out of range or under aiMinimumDistance: a zeroed result, targets NULL). */
typedef enum { WL3_DSL_NOT_DELAYED_LINE, WL3_DSL_NOT_CALCULATED, WL3_DSL_CLEAR_LINE, WL3_DSL_REFUSE } wl3_dsl_candidate_verdict;
wl3_dsl_candidate_verdict wl3_dsl_candidate(int aiming_mode, bool delayed, bool calculated, wl3_dsl_point aim, wl3_dsl_point impact);

typedef enum { WL3_DSL_CAST_ON_AIM, WL3_DSL_CAST_NOT_DELAYED_LINE, WL3_DSL_CAST_MOVE_IMPACT } wl3_dsl_cast_verdict;
wl3_dsl_cast_verdict wl3_dsl_cast(int aiming_mode, bool delayed, wl3_dsl_point aim, wl3_dsl_point impact);

/* The AI scores every candidate square it might move to (AIBehaviour_NpcCombat.EvaluatePosition) with the caster's
 * Linecast from where it stands, so one refusal repeats for each square. */
#define WL3_DSL_RECENT 16u
#define WL3_DSL_REPEAT_MS 15000u
typedef struct {
    uintptr_t caster, ability;
    wl3_dsl_point aim, impact;
} wl3_dsl_key;
typedef struct {
    wl3_dsl_key key[WL3_DSL_RECENT];
    uint64_t ms[WL3_DSL_RECENT];
    unsigned next, used;
} wl3_dsl_recent;
bool wl3_dsl_repeat(wl3_dsl_recent *recent, const wl3_dsl_key *key, uint64_t now_ms);

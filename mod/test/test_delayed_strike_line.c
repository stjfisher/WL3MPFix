#include "../src/features/delayed_strike_line_logic.h"
#include <math.h>
#include <stdio.h>
#include <string.h>

static const char *scenario = "";
static int checks, failures;
#define CHECK(expr)                                                                                                       \
    do {                                                                                                                  \
        ++checks;                                                                                                         \
        if (!(expr)) {                                                                                                    \
            printf("FAIL delayed_strike_line %s: %s (line %d)\n", scenario, #expr, __LINE__);                             \
            ++failures;                                                                                                   \
        }                                                                                                                 \
    } while (0)

enum { DIRECT, STRAIGHT_LINE, CONE, ARC, SELF, COMBAT_SQUARE_AIM, MODES }; /* dump.cs AimingMode */
_Static_assert(STRAIGHT_LINE == WL3_DSL_STRAIGHT_LINE, "AimingMode.StraightLine");
static const wl3_dsl_point AIM = {12.0f, 3.0f, -18.0f};
static wl3_dsl_point shifted(float dx, float dy, float dz) { return (wl3_dsl_point){AIM.x + dx, AIM.y + dy, AIM.z + dz}; }
static const float T = WL3_DSL_TOLERANCE;

static void test_delayed_line(void) {
    scenario = "a delayed straight-line strike: StraightLine aiming and a delayed ability, both";
    CHECK(wl3_dsl_delayed_line(STRAIGHT_LINE, true));
    CHECK(!wl3_dsl_delayed_line(STRAIGHT_LINE, false));
    for (int mode = 0; mode < MODES; ++mode)
        if (mode != STRAIGHT_LINE) CHECK(!wl3_dsl_delayed_line(mode, true));
}

static void test_off_aim(void) {
    const wl3_dsl_point origin = {0.0f, 0.0f, 0.0f};
    scenario = "off the aim";
    CHECK(!wl3_dsl_off_aim(AIM, AIM));
    CHECK(!wl3_dsl_off_aim(origin, (wl3_dsl_point){T, 0.0f, 0.0f}) && !wl3_dsl_off_aim(origin, (wl3_dsl_point){0.0f, 0.0f, -T}));
    CHECK(!wl3_dsl_off_aim(origin, (wl3_dsl_point){T, 0.0f, T}));
    CHECK(wl3_dsl_off_aim(AIM, shifted(2 * T, 0.0f, 0.0f)) && wl3_dsl_off_aim(AIM, shifted(-2 * T, 0.0f, 0.0f)));
    CHECK(wl3_dsl_off_aim(AIM, shifted(0.0f, 0.0f, 2 * T)) && wl3_dsl_off_aim(AIM, shifted(0.0f, 0.0f, -2 * T)));
    CHECK(wl3_dsl_off_aim(AIM, shifted(-20.0f, 0.0f, 6.0f)));
    scenario = "only the horizontal axes count, as the player's check";
    CHECK(!wl3_dsl_off_aim(AIM, shifted(0.0f, 4.0f, 0.0f)));
    scenario = "an unordered point is on the aim, as the player's comparison reads it";
    CHECK(!wl3_dsl_off_aim(AIM, (wl3_dsl_point){nanf(""), AIM.y, AIM.z}));
}

static void test_candidate(void) {
    const wl3_dsl_point blocked = shifted(-9.0f, 0.0f, 4.0f), clear = shifted(T / 2, 0.5f, -T / 2);
    scenario = "a delayed straight-line candidate along a blocked line is refused";
    CHECK(wl3_dsl_candidate(STRAIGHT_LINE, true, true, AIM, blocked) == WL3_DSL_REFUSE);
    CHECK(wl3_dsl_candidate(STRAIGHT_LINE, true, true, AIM, shifted(0.0f, 0.0f, 2 * T)) == WL3_DSL_REFUSE);
    scenario = "a clear line, within the player's tolerance, is kept";
    CHECK(wl3_dsl_candidate(STRAIGHT_LINE, true, true, AIM, AIM) == WL3_DSL_CLEAR_LINE);
    CHECK(wl3_dsl_candidate(STRAIGHT_LINE, true, true, AIM, clear) == WL3_DSL_CLEAR_LINE);
    scenario = "a candidate the base game refused stays its refusal";
    CHECK(wl3_dsl_candidate(STRAIGHT_LINE, true, false, AIM, blocked) == WL3_DSL_NOT_CALCULATED);
    scenario = "an ability without a delayed strike keeps the base game's aim";
    CHECK(wl3_dsl_candidate(STRAIGHT_LINE, false, true, AIM, blocked) == WL3_DSL_NOT_DELAYED_LINE);
    CHECK(wl3_dsl_candidate(STRAIGHT_LINE, false, false, AIM, blocked) == WL3_DSL_NOT_DELAYED_LINE);
    scenario = "every other aiming mode keeps the base game's aim";
    for (int mode = 0; mode < MODES; ++mode)
        if (mode != STRAIGHT_LINE) CHECK(wl3_dsl_candidate(mode, true, true, AIM, blocked) == WL3_DSL_NOT_DELAYED_LINE);
    CHECK(wl3_dsl_candidate(-1, true, true, AIM, blocked) == WL3_DSL_NOT_DELAYED_LINE);
}

static void test_cast(void) {
    const wl3_dsl_point blocked = shifted(-9.0f, 0.0f, 4.0f);
    scenario = "a delayed straight-line cast off its aim has its impact moved";
    CHECK(wl3_dsl_cast(STRAIGHT_LINE, true, AIM, blocked) == WL3_DSL_CAST_MOVE_IMPACT);
    CHECK(wl3_dsl_cast(STRAIGHT_LINE, true, AIM, shifted(2 * T, 0.0f, 0.0f)) == WL3_DSL_CAST_MOVE_IMPACT);
    scenario = "a cast on its aim is sent as it is, whatever the ability";
    CHECK(wl3_dsl_cast(STRAIGHT_LINE, true, AIM, AIM) == WL3_DSL_CAST_ON_AIM);
    CHECK(wl3_dsl_cast(STRAIGHT_LINE, true, AIM, shifted(T / 2, 3.0f, T / 2)) == WL3_DSL_CAST_ON_AIM);
    for (int mode = 0; mode < MODES; ++mode) CHECK(wl3_dsl_cast(mode, mode != CONE, AIM, AIM) == WL3_DSL_CAST_ON_AIM);
    scenario = "a non-delayed attack, or another aiming mode, off its aim is sent as it is";
    CHECK(wl3_dsl_cast(STRAIGHT_LINE, false, AIM, blocked) == WL3_DSL_CAST_NOT_DELAYED_LINE);
    for (int mode = 0; mode < MODES; ++mode)
        if (mode != STRAIGHT_LINE) CHECK(wl3_dsl_cast(mode, true, AIM, blocked) == WL3_DSL_CAST_NOT_DELAYED_LINE);
}

static wl3_dsl_key key_of(uintptr_t caster, uintptr_t ability, float aim_x) {
    wl3_dsl_key k;
    memset(&k, 0, sizeof(k));
    k.caster = caster;
    k.ability = ability;
    k.aim = shifted(aim_x, 0.0f, 0.0f);
    k.impact = shifted(-9.0f, 0.0f, 4.0f);
    return k;
}
static void test_repeat(void) {
    wl3_dsl_recent r;
    wl3_dsl_key a = key_of(0x100, 0x200, 0.0f), other_caster = key_of(0x101, 0x200, 0.0f), other_ability = key_of(0x100, 0x201, 0.0f),
                other_aim = key_of(0x100, 0x200, 1.0f), other_impact = a;
    const uint64_t t0 = 1000000;
    other_impact.impact.z += 1.0f;
    memset(&r, 0, sizeof(r));
    scenario = "a refusal logs once per window, for each square the AI scores";
    CHECK(!wl3_dsl_repeat(&r, &a, t0));
    for (int square = 1; square <= 30; ++square) CHECK(wl3_dsl_repeat(&r, &a, t0 + (uint64_t)square));
    CHECK(wl3_dsl_repeat(&r, &a, t0 + WL3_DSL_REPEAT_MS - 1));
    scenario = "another caster, ability, aim or impact is another refusal";
    CHECK(!wl3_dsl_repeat(&r, &other_caster, t0) && !wl3_dsl_repeat(&r, &other_ability, t0));
    CHECK(!wl3_dsl_repeat(&r, &other_aim, t0) && !wl3_dsl_repeat(&r, &other_impact, t0));
    scenario = "after the window the same refusal logs again, and then waits a window";
    CHECK(!wl3_dsl_repeat(&r, &a, t0 + WL3_DSL_REPEAT_MS));
    CHECK(wl3_dsl_repeat(&r, &a, t0 + WL3_DSL_REPEAT_MS + 1));
    CHECK(!wl3_dsl_repeat(&r, &a, t0 + 2 * WL3_DSL_REPEAT_MS));
    scenario = "a full set forgets the oldest refusal first";
    memset(&r, 0, sizeof(r));
    for (unsigned i = 0; i <= WL3_DSL_RECENT; ++i) {
        wl3_dsl_key k = key_of(0x100 + i, 0x200, 0.0f);
        CHECK(!wl3_dsl_repeat(&r, &k, t0));
    }
    {
        wl3_dsl_key first = key_of(0x100, 0x200, 0.0f), newest = key_of(0x100 + WL3_DSL_RECENT, 0x200, 0.0f), third = key_of(0x102, 0x200, 0.0f);
        CHECK(!wl3_dsl_repeat(&r, &first, t0 + 1));
        CHECK(wl3_dsl_repeat(&r, &newest, t0 + 1) && wl3_dsl_repeat(&r, &third, t0 + 1));
        CHECK(r.used == WL3_DSL_RECENT);
    }
}

int main(void) {
    setvbuf(stdout, NULL, _IONBF, 0);
    test_delayed_line();
    test_off_aim();
    test_candidate();
    test_cast();
    test_repeat();
    if (failures) {
        printf("FAIL delayed_strike_line: %d of %d checks\n", failures, checks);
        return 1;
    }
    printf("PASS delayed_strike_line (%d checks): a delayed straight-line strike needs both; off the aim beyond the player's "
           "tolerance on x or z only; a delayed straight-line "
           "candidate off its aim refused, a clear one, one the base game refused, a non-delayed one and every other aiming mode "
           "kept; a delayed straight-line cast off its aim moved, a cast on its aim, a non-delayed one and every other mode sent as "
           "they are; a refusal logged once per window per caster, ability, aim and impact, the oldest forgotten first\n",
           checks);
    return 0;
}

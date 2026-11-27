/* combat_phase_camera: the rules for your camera in a shared phase (combat_phase_camera_logic.c). Each case names one
 * camera move another unit's action would make on one peer and the verdict the owners' ruling gives it. */
#include "../src/features/combat_phase_camera_logic.h"
#include <stdio.h>
#include <string.h>

static int failures, checks;
static const char *scenario;
#define CHECK(expr) do { ++checks; if (!(expr)) { printf("FAIL combat_phase_camera %s: %s (line %d)\n", scenario, #expr, __LINE__); ++failures; } } while (0)

enum { HOST = 0, GUEST_A = 1, GUEST_B = 232, ENEMY = 4 };
static const int players[3] = {HOST, GUEST_A, GUEST_B};
static const wl3_cam_unit nobody = {false, false, 0};
static const wl3_cam_unit host_pc = {true, true, HOST}; /* the host's PC, or the Kodiak (a Car, a Pc, of faction 0) */
static const wl3_cam_unit a_pc = {true, true, GUEST_A};
static const wl3_cam_unit b_pc = {true, true, GUEST_B};
static const wl3_cam_unit enemy = {true, false, ENEMY};
static const wl3_cam_unit a_turret = {true, false, GUEST_A}; /* an NPC of a player's faction */
static const wl3_cam_unit rogue = {true, true, ENEMY};       /* a companion gone rogue keeps its Pc class */
static wl3_cam_unit pc_of(int faction) { return faction == HOST ? host_pc : faction == GUEST_A ? a_pc : b_pc; }

static void owners(void) {
    scenario = "owners: a player's PC is its player's; an NPC of that faction (a turret), a rogue PC and no unit have none";
    CHECK(wl3_cam_owner(host_pc) == HOST && wl3_cam_owner(a_pc) == GUEST_A && wl3_cam_owner(b_pc) == GUEST_B);
    CHECK(wl3_cam_owner(a_turret) == WL3_CAM_NO_OWNER && wl3_cam_owner(enemy) == WL3_CAM_NO_OWNER && wl3_cam_owner(rogue) == WL3_CAM_NO_OWNER);
    CHECK(wl3_cam_owner(nobody) == WL3_CAM_NO_OWNER);
    {
        wl3_cam_unit absent_pc = {false, true, GUEST_A};
        CHECK(wl3_cam_owner(absent_pc) == WL3_CAM_NO_OWNER);
    }
}

typedef struct {
    const char *what;
    bool phase;
    int local;
    wl3_cam_unit unit;
    wl3_cam_verdict verdict;
} follow_case;
static void follows(void) {
    static const follow_case cases[] = {
        {"another player's walker, no phase", false, HOST, {true, true, GUEST_A}, WL3_CAM_BASE},
        {"guest A's walker on the host's peer", true, HOST, {true, true, GUEST_A}, WL3_CAM_REFUSE},
        {"guest A's walker on guest B's peer", true, GUEST_B, {true, true, GUEST_A}, WL3_CAM_REFUSE},
        {"guest A's walker on its own peer", true, GUEST_A, {true, true, GUEST_A}, WL3_CAM_BASE},
        {"the Kodiak on a guest's peer", true, GUEST_A, {true, true, HOST}, WL3_CAM_REFUSE},
        {"the Kodiak on the host's peer", true, HOST, {true, true, HOST}, WL3_CAM_BASE},
        {"guest B's walker on guest A's peer", true, GUEST_A, {true, true, GUEST_B}, WL3_CAM_REFUSE},
        {"an enemy", true, GUEST_A, {true, false, ENEMY}, WL3_CAM_BASE},
        {"guest A's turret on the host's peer", true, HOST, {true, false, GUEST_A}, WL3_CAM_BASE},
        {"a rogue companion", true, HOST, {true, true, ENEMY}, WL3_CAM_BASE},
        {"no unit", true, HOST, {false, false, 0}, WL3_CAM_BASE},
    };
    for (size_t i = 0; i < sizeof(cases) / sizeof(cases[0]); ++i) {
        scenario = cases[i].what;
        CHECK(wl3_cam_follow(cases[i].phase, cases[i].local, cases[i].unit) == cases[i].verdict);
    }
    scenario = "follows: every player's PC is followed on its own peer and refused on each other peer, only in a phase";
    for (int p = 0; p < 3; ++p)
        for (int q = 0; q < 3; ++q) {
            CHECK(wl3_cam_follow(true, players[p], pc_of(players[q])) == (p == q ? WL3_CAM_BASE : WL3_CAM_REFUSE));
            CHECK(wl3_cam_follow(false, players[p], pc_of(players[q])) == WL3_CAM_BASE);
        }
}

static wl3_cam_involved involving(int local, const wl3_cam_unit *units, size_t count) {
    wl3_cam_involved involved = {false, false};
    for (size_t i = 0; i < count; ++i) involved = wl3_cam_involve(involved, local, units[i]);
    return involved;
}
static void involves(void) {
    static const wl3_cam_involved none = {false, false};
    wl3_cam_involved both;
    scenario = "involves: your PC sets yours, another player's PC sets others, every unit nobody owns leaves the answer as it was";
    CHECK(!wl3_cam_involve(none, GUEST_A, enemy).yours && !wl3_cam_involve(none, GUEST_A, enemy).others);
    CHECK(!wl3_cam_involve(none, GUEST_A, a_turret).yours && !wl3_cam_involve(none, GUEST_A, a_turret).others);
    CHECK(!wl3_cam_involve(none, GUEST_A, rogue).others && !wl3_cam_involve(none, GUEST_A, nobody).others);
    CHECK(wl3_cam_involve(none, GUEST_A, a_pc).yours && !wl3_cam_involve(none, GUEST_A, a_pc).others);
    CHECK(!wl3_cam_involve(none, GUEST_A, b_pc).yours && wl3_cam_involve(none, GUEST_A, b_pc).others);
    CHECK(!wl3_cam_involve(none, GUEST_A, host_pc).yours && wl3_cam_involve(none, GUEST_A, host_pc).others);
    scenario = "involves: what one unit set stays set whatever follows";
    both = wl3_cam_involve(wl3_cam_involve(none, HOST, host_pc), HOST, b_pc);
    CHECK(both.yours && both.others);
    both = wl3_cam_involve(wl3_cam_involve(both, HOST, enemy), HOST, nobody);
    CHECK(both.yours && both.others);
}

#define MAX_TARGETS 4
typedef struct {
    const char *what;
    int local;
    wl3_cam_arm arm;
    wl3_cam_unit attacker;
    wl3_cam_unit targets[MAX_TARGETS];
    size_t count;
    wl3_cam_verdict verdict;
} frame_case;
#define A_PC {true, true, GUEST_A}
#define B_PC {true, true, GUEST_B}
#define HOST_PC {true, true, HOST}
#define FOE {true, false, ENEMY}
#define TURRET {true, false, GUEST_A}
#define NOBODY {false, false, 0}
static void frames(void) {
    static const frame_case cases[] = {
        {"guest A's attack on an enemy, on the host", HOST, WL3_CAM_ARM_RULE, A_PC, {FOE}, 1, WL3_CAM_REFUSE},
        {"guest A's attack on an enemy, on guest B", GUEST_B, WL3_CAM_ARM_RULE, A_PC, {FOE}, 1, WL3_CAM_REFUSE},
        {"guest A's attack on an enemy, on guest A", GUEST_A, WL3_CAM_ARM_RULE, A_PC, {FOE}, 1, WL3_CAM_BASE},
        {"the host's attack on an enemy, on guest A", GUEST_A, WL3_CAM_ARM_RULE, HOST_PC, {FOE}, 1, WL3_CAM_REFUSE},
        {"the host's attack on an enemy, on the host", HOST, WL3_CAM_ARM_RULE, HOST_PC, {FOE}, 1, WL3_CAM_BASE},
        {"an enemy's reaction on guest B's walker, on the host", HOST, WL3_CAM_ARM_RULE, FOE, {B_PC}, 1, WL3_CAM_REFUSE},
        {"an enemy's reaction on guest B's walker, on guest A", GUEST_A, WL3_CAM_ARM_RULE, FOE, {B_PC}, 1, WL3_CAM_REFUSE},
        {"an enemy's reaction on guest B's walker, on guest B", GUEST_B, WL3_CAM_ARM_RULE, FOE, {B_PC}, 1, WL3_CAM_BASE},
        {"guest A's attack on the host's PC, on the host", HOST, WL3_CAM_ARM_RULE, A_PC, {HOST_PC}, 1, WL3_CAM_BASE},
        {"guest A's attack on the host's PC, on guest B", GUEST_B, WL3_CAM_ARM_RULE, A_PC, {HOST_PC}, 1, WL3_CAM_REFUSE},
        {"an enemy's attack on an enemy (nobody's)", HOST, WL3_CAM_ARM_RULE, FOE, {FOE}, 1, WL3_CAM_BASE},
        {"guest A's turret's shot at an enemy, on the host", HOST, WL3_CAM_ARM_RULE, TURRET, {FOE}, 1, WL3_CAM_BASE},
        {"guest A's turret's area shot catching guest B's PC and none of the host's, on the host", HOST, WL3_CAM_ARM_RULE, TURRET,
         {FOE, B_PC}, 2, WL3_CAM_BASE},
        {"guest A's turret's area shot catching guest B's PC, on guest A", GUEST_A, WL3_CAM_ARM_RULE, TURRET, {FOE, B_PC}, 2, WL3_CAM_BASE},
        {"guest A's turret's shot under GUESTS, on guest B", GUEST_B, WL3_CAM_ARM_GUESTS, TURRET, {FOE}, 1, WL3_CAM_BASE},
        {"guest A's turret's shot under PACED, on the host", HOST, WL3_CAM_ARM_PACED, TURRET, {FOE, A_PC}, 2, WL3_CAM_BASE},
        {"an enemy's attack with no target unit", HOST, WL3_CAM_ARM_RULE, FOE, {NOBODY}, 1, WL3_CAM_BASE},
        {"the host's grenade catching guest B's PC frames the host's camera", HOST, WL3_CAM_ARM_RULE, HOST_PC, {FOE, B_PC}, 2, WL3_CAM_BASE},
        {"guest A's grenade with the host's PC among the area's units, on the host", HOST, WL3_CAM_ARM_RULE, A_PC, {NOBODY, FOE, HOST_PC}, 3,
         WL3_CAM_BASE},
        {"guest A's grenade with guest B's PC among the area's units, on the host", HOST, WL3_CAM_ARM_RULE, A_PC, {NOBODY, FOE, B_PC}, 3,
         WL3_CAM_REFUSE},
        {"guest A's grenade with guest B's PC among the area's units, on guest B", GUEST_B, WL3_CAM_ARM_RULE, A_PC, {NOBODY, FOE, B_PC}, 3,
         WL3_CAM_BASE},
        {"an enemy's grenade on enemies and guest A's PC, on the host", HOST, WL3_CAM_ARM_RULE, FOE, {FOE, FOE, A_PC}, 3, WL3_CAM_REFUSE},
        {"an attack with no unit in its lists judges by the attacker alone: guest A's", HOST, WL3_CAM_ARM_RULE, A_PC, {NOBODY}, 0, WL3_CAM_REFUSE},
        {"an attack with no unit in its lists judges by the attacker alone: an enemy's", HOST, WL3_CAM_ARM_RULE, FOE, {NOBODY}, 0, WL3_CAM_BASE},
        {"the host frames guests' attacks (GUESTS), on the host", HOST, WL3_CAM_ARM_GUESTS, A_PC, {FOE}, 1, WL3_CAM_BASE},
        {"the host frames guests' attacks (GUESTS), on guest B", GUEST_B, WL3_CAM_ARM_GUESTS, A_PC, {FOE}, 1, WL3_CAM_REFUSE},
        {"the paced arm on the host", HOST, WL3_CAM_ARM_PACED, A_PC, {FOE}, 1, WL3_CAM_REFUSE_PACED},
        {"the paced arm on guest B", GUEST_B, WL3_CAM_ARM_PACED, A_PC, {FOE}, 1, WL3_CAM_REFUSE},
        {"the paced arm on the host, its own attack", HOST, WL3_CAM_ARM_PACED, HOST_PC, {FOE}, 1, WL3_CAM_BASE},
        {"framing never refused (OFF), on the host", HOST, WL3_CAM_ARM_OFF, A_PC, {FOE}, 1, WL3_CAM_BASE},
        {"framing never refused (OFF), on guest B", GUEST_B, WL3_CAM_ARM_OFF, FOE, {A_PC}, 1, WL3_CAM_BASE},
    };
    for (size_t i = 0; i < sizeof(cases) / sizeof(cases[0]); ++i) {
        const frame_case *c = &cases[i];
        scenario = c->what;
        CHECK(wl3_cam_frame(c->local, c->arm, c->attacker, involving(c->local, c->targets, c->count)) == c->verdict);
    }
    scenario = "frames: one of your characters anywhere in the lists frames your camera, whatever else they hold";
    for (int p = 0; p < 3; ++p)
        for (size_t at = 0; at < 3; ++at) {
            wl3_cam_unit list[3] = {enemy, pc_of(players[(p + 1) % 3]), pc_of(players[(p + 2) % 3])};
            list[at] = pc_of(players[p]);
            CHECK(wl3_cam_frame(players[p], WL3_CAM_ARM_RULE, pc_of(players[(p + 1) % 3]), involving(players[p], list, 3)) == WL3_CAM_BASE);
        }
}

typedef struct {
    const char *what;
    wl3_cam_framing_facts facts;
    wl3_cam_framing answer;
} framing_case;
static void framing_finished(void) {
    static const framing_case cases[] = {
        {"the host's window open in a phase in its selected character's fight: done", {HOST, true, true, false, false}, WL3_CAM_FRAMING_DONE},
        {"the host's window open with no phase there: the base game's answer", {HOST, true, false, false, false}, WL3_CAM_FRAMING_BASE},
        {"the host in a phase with no window open: the base game's answer", {HOST, false, true, false, false}, WL3_CAM_FRAMING_BASE},
        {"guest A's window open in a phase: the base game's answer", {GUEST_A, true, true, false, false}, WL3_CAM_FRAMING_BASE},
        {"guest B's window open in a phase: the base game's answer", {GUEST_B, true, true, false, false}, WL3_CAM_FRAMING_BASE},
        {"the paced hold with no window: not done", {HOST, false, true, true, false}, WL3_CAM_FRAMING_HELD},
        {"the paced hold with the host's window open in a phase: done", {HOST, true, true, true, false}, WL3_CAM_FRAMING_DONE},
        {"the paced hold with the window open and no phase: not done", {HOST, true, false, true, false}, WL3_CAM_FRAMING_HELD},
        {"an attack in a phase fight on the host: no wait", {HOST, false, false, false, true}, WL3_CAM_FRAMING_NO_WAIT},
        {"an attack in a phase fight on guest A: no wait", {GUEST_A, false, true, false, true}, WL3_CAM_FRAMING_NO_WAIT},
        {"an attack in a phase fight on guest B: no wait", {GUEST_B, false, false, false, true}, WL3_CAM_FRAMING_NO_WAIT},
        {"an attack in a phase fight with a guest's window open: no wait", {GUEST_A, true, true, false, true}, WL3_CAM_FRAMING_NO_WAIT},
        {"an attack in a phase fight with the host's window open outside its selected character's phase: no wait", {HOST, true, false, false, true},
         WL3_CAM_FRAMING_NO_WAIT},
        {"an attack in a phase fight with the host's window open in its selected character's phase: done, the strike rule first",
         {HOST, true, true, false, true}, WL3_CAM_FRAMING_DONE},
        {"an attack in a phase fight under the paced hold: not done, the hold first", {HOST, false, true, true, true}, WL3_CAM_FRAMING_HELD},
        {"an attack in a phase fight under the paced hold with the window open outside a phase: not done", {HOST, true, false, true, true},
         WL3_CAM_FRAMING_HELD},
        {"an attack under the paced hold with the host's window open in a phase: done", {HOST, true, true, true, true}, WL3_CAM_FRAMING_DONE},
    };
    for (size_t i = 0; i < sizeof(cases) / sizeof(cases[0]); ++i) {
        scenario = cases[i].what;
        CHECK(wl3_cam_framing_finished(cases[i].facts) == cases[i].answer);
    }
    scenario = "framing: an attack in a phase fight changes only the base game's answer, to no wait, on every peer and in every state";
    for (int p = 0; p < 3; ++p)
        for (unsigned bits = 0; bits < 8; ++bits) {
            wl3_cam_framing_facts f = {players[p], (bits & 1) != 0, (bits & 2) != 0, (bits & 4) != 0, false};
            wl3_cam_framing without = wl3_cam_framing_finished(f);
            CHECK(without != WL3_CAM_FRAMING_NO_WAIT);
            f.attack_in_phase = true;
            CHECK(wl3_cam_framing_finished(f) == (without == WL3_CAM_FRAMING_BASE ? WL3_CAM_FRAMING_NO_WAIT : without));
        }
}

static void wait_clock(void) {
    wl3_cam_wait_clock c;
    memset(&c, 0, sizeof(c));
    scenario = "framing-wait clock: nothing before a false answer";
    CHECK(wl3_cam_wait_ms(&c, 100) == 0);
    wl3_cam_wait_sample(&c, false, 100);
    CHECK(wl3_cam_wait_ms(&c, 200) == 0);
    scenario = "framing-wait clock: a run of false answers counts from its first, open or closed";
    wl3_cam_wait_sample(&c, true, 1000);
    CHECK(wl3_cam_wait_ms(&c, 1150) == 150);
    wl3_cam_wait_sample(&c, true, 1200);
    CHECK(wl3_cam_wait_ms(&c, 1200) == 200);
    wl3_cam_wait_sample(&c, false, 1260);
    CHECK(wl3_cam_wait_ms(&c, 1400) == 260);
    wl3_cam_wait_sample(&c, false, 1500);
    CHECK(wl3_cam_wait_ms(&c, 1500) == 260);
    scenario = "framing-wait clock: runs add up, and a reading before the open run's start adds nothing";
    wl3_cam_wait_sample(&c, true, 2000);
    wl3_cam_wait_sample(&c, false, 2040);
    CHECK(wl3_cam_wait_ms(&c, 3000) == 300);
    wl3_cam_wait_sample(&c, true, 4000);
    CHECK(wl3_cam_wait_ms(&c, 3990) == 300 && wl3_cam_wait_ms(&c, 4010) == 310);
    scenario = "framing-wait clock: an answer given in the base game's place (a DONE, HELD or NO_WAIT answer) ends a run, and with none open "
               "adds nothing";
    wl3_cam_wait_close(&c, 4025);
    CHECK(wl3_cam_wait_ms(&c, 9000) == 325);
    wl3_cam_wait_close(&c, 9000);
    CHECK(wl3_cam_wait_ms(&c, 9500) == 325);
    wl3_cam_wait_sample(&c, true, 9600);
    CHECK(wl3_cam_wait_ms(&c, 9700) == 425);
}

typedef struct {
    const char *what;
    wl3_cam_follow_fields camera;
    wl3_cam_follows follows;
} followed_case;
static void followed(void) {
#define EVERY_FIELD .following_mob = true, .following_object = true, .has_mob = true, .has_object = true, .has_center = true
    static const followed_case cases[] = {
        {"Follow: a mob follow", {.state = WL3_CAM_STATE_FOLLOW, .following_mob = true, .has_mob = true}, WL3_CAM_FOLLOWS_MOB},
        {"Follow: the mob first while isFollowingMob, an object left aside", {.state = WL3_CAM_STATE_FOLLOW, EVERY_FIELD}, WL3_CAM_FOLLOWS_MOB},
        {"Follow: isFollowingMob with no mob follows nothing (the game ends it)",
         {.state = WL3_CAM_STATE_FOLLOW, .following_mob = true, .following_object = true, .has_object = true, .has_center = true},
         WL3_CAM_FOLLOWS_NOTHING},
        {"Follow: an object follow", {.state = WL3_CAM_STATE_FOLLOW, .following_object = true, .has_mob = true, .has_object = true, .has_center = true},
         WL3_CAM_FOLLOWS_OBJECT},
        {"Follow: isFollowingObject with no object follows nothing", {.state = WL3_CAM_STATE_FOLLOW, .following_object = true, .has_mob = true},
         WL3_CAM_FOLLOWS_NOTHING},
        {"Follow: neither flag set follows nothing, whatever the fields hold",
         {.state = WL3_CAM_STATE_FOLLOW, .has_mob = true, .has_object = true, .has_center = true}, WL3_CAM_FOLLOWS_NOTHING},
        {"Snap: while centerOnPc is set, the hand-over to pcSubject first", {.state = WL3_CAM_STATE_SNAP, .has_mob = true, .has_object = true, .has_center = true},
         WL3_CAM_FOLLOWS_SUBJECT},
        {"Snap: then followMob", {.state = WL3_CAM_STATE_SNAP, .has_mob = true, .has_object = true}, WL3_CAM_FOLLOWS_MOB},
        {"Snap: then followObj", {.state = WL3_CAM_STATE_SNAP, .has_object = true}, WL3_CAM_FOLLOWS_OBJECT},
        {"Snap: no follow after it, whatever the flags", {.state = WL3_CAM_STATE_SNAP, .following_mob = true, .following_object = true},
         WL3_CAM_FOLLOWS_NOTHING},
        {"CombatFrame follows nothing", {.state = WL3_CAM_STATE_COMBAT_FRAME, EVERY_FIELD}, WL3_CAM_FOLLOWS_NOTHING},
        {"FreeLook follows nothing", {.state = WL3_CAM_STATE_FREE_LOOK, EVERY_FIELD}, WL3_CAM_FOLLOWS_NOTHING},
        {"Transitioning follows nothing", {.state = WL3_CAM_STATE_TRANSITIONING, EVERY_FIELD}, WL3_CAM_FOLLOWS_NOTHING},
    };
#undef EVERY_FIELD
    static const int states[] = {WL3_CAM_STATE_SNAP, WL3_CAM_STATE_FOLLOW, WL3_CAM_STATE_COMBAT_FRAME, WL3_CAM_STATE_FREE_LOOK, WL3_CAM_STATE_TRANSITIONING};
    for (size_t i = 0; i < sizeof(cases) / sizeof(cases[0]); ++i) {
        scenario = cases[i].what;
        CHECK(wl3_cam_followed(cases[i].camera) == cases[i].follows);
    }
    scenario = "the camera states carry CameraManager.CameraState's values (dump.cs: Snap 0 to Transitioning 4)";
    for (int i = 0; i < 5; ++i) CHECK(states[i] == i);
}

static void names(void) {
    scenario = "names: the verdicts and the arms";
    CHECK(!strcmp(wl3_cam_verdict_name(WL3_CAM_BASE), "base") && !strcmp(wl3_cam_verdict_name(WL3_CAM_REFUSE), "refused") &&
          !strcmp(wl3_cam_verdict_name(WL3_CAM_REFUSE_PACED), "refused, paced") && !strcmp(wl3_cam_verdict_name((wl3_cam_verdict)9), "?"));
    CHECK(!strcmp(wl3_cam_arm_name(WL3_CAM_ARM_RULE), "rule") && !strcmp(wl3_cam_arm_name(WL3_CAM_ARM_GUESTS), "guests") &&
          !strcmp(wl3_cam_arm_name(WL3_CAM_ARM_PACED), "paced") && !strcmp(wl3_cam_arm_name(WL3_CAM_ARM_OFF), "off") &&
          !strcmp(wl3_cam_arm_name(WL3_CAM_ARMS), "?"));
}

int main(void) {
    owners();
    follows();
    involves();
    frames();
    framing_finished();
    wait_clock();
    followed();
    names();
    if (failures) return 1;
    printf("PASS combat_phase_camera (%d checks): a player's PC (the Kodiak the host's) is its player's and a turret, a rogue "
           "companion and no unit are nobody's; in a phase another player's walker, frozen walker, noticed character or trigger "
           "walker doesn't move your camera and yours and NPCs' do; an attack frames your camera unless nobody involved is yours "
           "and someone is another player's (your character anywhere in its area lists frames it; a turret's shot frames every "
           "camera); the arms: the host framing guests' attacks, the host's paced hold, never refusing; the host's framing "
           "reported done while its precision-strike window is open in a phase, ahead of the paced hold, and an attack in a phase fight "
           "answered done after both, in place of the base game's answer only; the framing-wait clock, which an answer given "
           "in the base game's place ends; "
           "what the camera follows in Follow and once a snap ends\n",
           checks);
    return 0;
}

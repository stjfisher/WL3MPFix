/* two_way_los: one line-of-sight rule for both directions of every combat visibility test.
 *
 * Mob.IsTargetVisible(target, position, allowCornerCasting) (RVA 0x828E60, re/out/s9i6_los1.c:37-323) is the combat
 * test for every ranged and melee attack check on both sides: AI target choice and positioning, abilities (ai_los_fix
 * calls it too), ambush, the player's attacks, previews and tooltips, the hit chance and the cover lean. Most callers
 * pass an eye-level point (a square plus the shooter's eye offset); Mob.GetBestHitChanceAtPositionAndAdjacentSquares
 * and Mob.GetHighCoverLosAvgPos pass a square's floor point (CombatAStarNode.get_position; calls at 0x18081FAA8 and
 * 0x180821896). It casts a straight ray from `position` to the target's eye (mask 0x8300) and, when that fails and
 * both are in combat, CombatAStarNode.SquareVisible (0x1020A10) from four points around the shooter's square at eye
 * height to the target square's floor. The second leg isn't symmetric, so a unit can be seen but not see back.
 *
 * The entry hook runs the original, then, for a live mob target other than the shooter, the same test the other way
 * under the fight's rule (WL3_LOS_OR: either direction; WL3_LOS_AND: both; WL3_LOS_STRAIGHT: the straight ray only,
 * no reverse; WL3_LOS_SHADOW, local test only: both legs as under or, the forward result returned). When `position`
 * is the shooter's live eye, the reverse leg is the game's own reversed call. For any other point (AI candidate
 * squares, the players' previews, the two floor-level callers) the game's call would test where the shooter stands (it reads the target's eye and square from the live object), so the leg is computed here
 * with the game's own pieces: the same straight ray (wl3_los_sight_ray) from the target's eye to `position`, or to
 * the eye a unit on that square would have when `position` is the square's floor point, then SquareVisible from the
 * target's node at the target's eye height to the node at `position`, with the shooter's transform as the ignored
 * parent, which is what the reversed call passes. Non-mob targets (doors, objects) keep the one-way test, and so does a
 * pair with a downed party unit (unconscious or incapacitated) at every point, the hit chance's step-out and the cover
 * lean included, since a downed unit has no sight in the base game. The game's
 * peek checks only the seen unit's Mob.currentSquare (0x180829361), never the viewer's, so each leg keeps the game's
 * own check and the rule stays symmetric for a unit without a square.
 *
 * Per fight: the host latches the rule when it first needs one for a CombatZone (the Mod Options option and
 * WL3_LOS_CONFIGURED_RULE) and sends it as the fight message 0x7EA7 (two_way_los_net.c) with every turn change from
 * CombatZone.CallRpcSelectNextGroup (0x10B1040, host only, the single exit of SwitchToNextGroup_Server; re/xrefs.py),
 * and for every live fight each WL3_LOS_RESEND_MS, which reaches a guest that joined mid-fight or dropped a send; a
 * two-player guest that has just proved its handler, or whose send was skipped, gets them at the next housekeeping
 * tick. Guests apply only what the host sent for the zone. Either side applies nothing while a connected peer lacks
 * this mod version's options wire (wl3_mo_peer_capable) or, in multiplayer, the fight message transport isn't ready
 * (wl3_los_net_status; on a two-player host, until every guest has proved its handler); that is re-read at most every
 * WL3_LOS_SESSION_REREAD_MS, so a peer joining mid-fight turns it off at once.
 *
 * Mob.TakeDamage_Client (0x832B10, every peer, Pc doesn't override it) observes attacks that land: on the host the
 * fight's counters of NPC attacks by line (both base directions), on every peer a rate-limited line when a local
 * character is attacked by an NPC this peer doesn't draw (Npc.fowRenderer.mIsVisible). FOWSystem.ManagedUpdate
 * (0x17D1A40) is the frame tick for the session line, the end-of-fight counters, the 2P handler registration and
 * proofs, and the host's re-sends. Main thread only. Flags 0: every player count, single player included, and every
 * caller, NPC against NPC too. */
#include "../core/framework.h"
#include "../core/il2cpp.h"
#include "../core/early.h"
#include "../game/players.h"
#include "mod_options_api.h"
#include "ui_api.h"
#include "two_way_los.h"
#include <stdbool.h>
#include <stdio.h>
#include <string.h>

#define F(t,p,o) (*(t *)((unsigned char *)(p)+(o)))
#define TARGET_CENTER 0x40u
#define MOB_SQUARE_SHAPE 0x80u
#define MOB_ZONE 0x88u
#define MOB_FACTION 0x164u
#define MOB_STATE 0x10Cu
#define MOB_CURRENT_SQUARE 0x128u
#define MOB_MOVING 0x2BDu
#define NODE_ID 0x10u
#define NODE_Y_POS 0x18u
#define NPC_RENDERER 0x4F8u
#define RENDERER_VISIBLE 0x3Cu
#define OBJECT_NATIVE 0x10u
#define IDENTITY_NET_ID 0x34u
#define RESULT_RANGED 0x10u
#define RESULT_ATTACKER 0x18u
#define RESULT_FROM_STATUS 0x5Cu
#define TARGET_RESULT_HIT 0x18u

typedef bool (*visible_fn)(void *,void *,wl3_los_v3,bool,const MethodInfo *);
typedef void (*turn_fn)(void *,int,bool,const MethodInfo *);
typedef void (*damage_fn)(void *,void *,void *,const MethodInfo *);
typedef void (*frame_fn)(void *,float,const MethodInfo *);
static wl3_feature two_way_los;
static visible_fn visible_original;
static turn_fn turn_original;
static damage_fn damage_original;
static frame_fn frame_original;

static struct {
    wl3_los_v3 (*position)(void *,const MethodInfo *);
    wl3_los_v3 (*local_position)(void *,const MethodInfo *);
    void *(*transform)(void *,const MethodInfo *);
    bool (*in_combat)(void *,const MethodInfo *);
    void *(*node)(void *,wl3_los_v3,bool,const MethodInfo *);
    wl3_los_v3 (*node_position)(void *,const MethodInfo *);
    bool (*square_visible)(void *,void *,void *,float,void *,const MethodInfo *);
    bool (*raycast)(wl3_los_v3,wl3_los_v3,float,int,const MethodInfo *);
    bool (*is_server)(const MethodInfo *);
    bool (*multiplayer)(const MethodInfo *);
    float (*hit_range)(void *);
    void *(*astar)(void);
    int (*is_mob)(void *),(*is_npc)(void *),(*is_pc)(void *);
    void *(*mob_of)(void *game_object);
    uint32_t (*net_id)(void *zone);
    void *(*zone_of)(uint32_t net_id);
    uint64_t (*now)(void);
} game;

static wl3_los_fights fights;
static wl3_los_session session;
static wl3_los_lines lines,square_lines;
static wl3_los_rule configured_rule=WL3_LOS_CONFIGURED_RULE;
_Static_assert(WL3_LOS_CONFIGURED_RULE!=WL3_LOS_SHADOW,"shadow is selectable only by the local-test los_rule command");
static int session_capable,probing,unavailable_reported;
static uint64_t session_read,next_prune,next_resend;
static volatile LONG test_bypass;
static wl3_los_attack_fn attack_observer;
static const wl3_los_cost_observer *cost_observer;

static int alive(void *o) {return o && F(void *,o,OBJECT_NATIVE)!=NULL;}
static wl3_los_v3 eye_of(void *mob,int *ok) {
    void *t=alive(mob)?F(void *,mob,TARGET_CENTER):NULL;wl3_los_v3 v={0,0,0};
    *ok=alive(t);
    return *ok?game.position(t,NULL):v;
}

/* ---- session and fights ------------------------------------------------------------------------------------- */
static const char *transport_cause(wl3_los_net_state t) {
    switch(t) {
    case WL3_LOS_NET_UNAVAILABLE:
        return "the two-player fight message transport is unavailable (its setup failed, or id 0x7EA7 or 0x7EA8 is "
               "taken by another handler)";
    case WL3_LOS_NET_HANDLER_NOT_REGISTERED:return "this guest's two-player fight message handler isn't registered yet";
    case WL3_LOS_NET_GUEST_UNPROVEN:
        return "a guest's fight message handler hasn't answered (a build of the mod without two-way line of sight, or "
               "the guest is still loading)";
    case WL3_LOS_NET_3P_INACTIVE:return "the three-player fight message (two_way_los_3p) isn't active";
    case WL3_LOS_NET_READY:
    default:return "none";
    }
}
static const char *off_cause(wl3_los_capability c,wl3_los_net_state t) {
    switch(c) {
    case WL3_LOS_PEER_WITHOUT_OPTIONS:
        return "a connected peer hasn't shown this mod version's options wire (another version of the mod, or none)";
    case WL3_LOS_TRANSPORT_NOT_READY:return transport_cause(t);
    case WL3_LOS_CAPABLE:
    default:return "none";
    }
}
static void refresh_session(uint64_t now) {
    wl3_los_net_state t=wl3_los_net_status();
    wl3_los_capability c=wl3_los_capability_of(wl3_mo_peer_capable(),game.multiplayer(NULL),t);
    wl3_los_session_event e;
    session_capable=c==WL3_LOS_CAPABLE;session_read=now;
    e=wl3_los_session_step(&session,session_capable,now);
    if(e==WL3_LOS_SESSION_TURNED_OFF)wl3_log("two_way_los: off this session: %s",off_cause(c,t));
    else if(e==WL3_LOS_SESSION_TURNED_ON)
        wl3_log("two_way_los: on again: every connected peer runs this mod version and the fight message transport is ready");
}
static int capable_cached(void) {
    uint64_t now=game.now();
    if(!session_read || now-session_read>=WL3_LOS_SESSION_REREAD_MS)refresh_session(now);
    return session_capable;
}
static void log_fight_end(const wl3_los_fight *f,const char *why) {
    const wl3_los_counters *c=&f->c;
    wl3_log("two_way_los fight zone=%u %s: rule=%s local=%d calls=%llu forward_failed=%llu opened=%llu closed=%llu "
        "reverse_game=%llu reverse_computed=%llu reverse_unknown=%llu ai_attacks=%llu ai_attacks_reverse_only=%llu "
        "ai_attacks_no_line=%llu undrawn_attacks=%llu square_less_target_calls=%llu square_less_shooter_calls=%llu "
        "downed_calls=%llu",
        f->net_id,why,wl3_los_rule_name(f->rule),wl3_local_faction(),(unsigned long long)c->calls,
        (unsigned long long)c->forward_failed,(unsigned long long)c->opened,(unsigned long long)c->closed,
        (unsigned long long)c->reverse_game,(unsigned long long)c->reverse_computed,(unsigned long long)c->reverse_unknown,
        (unsigned long long)c->ai_attacks,(unsigned long long)c->ai_attacks_reverse_only,(unsigned long long)c->ai_attacks_no_line,
        (unsigned long long)c->undrawn_attacks,(unsigned long long)c->square_less_target_calls,
        (unsigned long long)c->square_less_shooter_calls,(unsigned long long)c->downed_calls);
}
static wl3_los_fight *add_fight(void *zone,uint32_t net_id,wl3_los_rule rule) {
    wl3_los_fight evicted,*f;uint32_t root=wl3_gc_handle((Il2CppObject *)zone,0);
    if(!root)return NULL;
    f=wl3_los_fight_add(&fights,zone,root,net_id,rule,&evicted);
    if(!f){wl3_gc_free(root);return NULL;}
    if(evicted.zone){log_fight_end(&evicted,"evicted");wl3_gc_free(evicted.root);}
    return f;
}
static wl3_los_rule latch_rule(void) {
    return wl3_los_latch(wl3_mo_value(WL3_MO_TWO_WAY_LOS),wl3_mo_available(WL3_MO_TWO_WAY_LOS),configured_rule);
}
/* Single player is assumed to run with NetworkServer.active (get_IsServer), so its host latches too (unverified). */
static int latches(void *zone) {return alive(zone) && game.is_server(NULL);}
static wl3_los_fight *latch(void *zone) {
    wl3_los_rule rule;wl3_los_fight *f;uint32_t net_id;
    if(!latches(zone))return NULL;
    rule=latch_rule();net_id=game.net_id(zone);
    f=add_fight(zone,net_id,rule);
    if(f)wl3_log("two_way_los fight zone=%u: rule %s latched (option %d)",net_id,wl3_los_rule_name(rule),
        wl3_mo_value(WL3_MO_TWO_WAY_LOS));
    return f;
}
static void *zone_of_pair(void *shooter,void *target) {
    void *zone=shooter?F(void *,shooter,MOB_ZONE):NULL;
    if(!zone && target && game.is_mob(target))zone=F(void *,target,MOB_ZONE);
    return zone;
}
static wl3_los_fight *fight_of(void *shooter,void *target) {return wl3_los_fight_find(&fights,zone_of_pair(shooter,target));}
static wl3_los_rule pair_rule(void *shooter,void *target,int latch_new,wl3_los_fight **out) {
    void *zone=zone_of_pair(shooter,target);wl3_los_fight *f=wl3_los_fight_find(&fights,zone);wl3_los_rule rule=WL3_LOS_OFF;
    if(!f && latches(zone)) {
        if(latch_new)f=latch(zone);
        else rule=latch_rule();
    }
    if(f)rule=f->rule;
    *out=f;
    return wl3_los_effective(rule,capable_cached());
}
static void prune(void) {
    size_t i;
    for(i=0;i<WL3_LOS_FIGHTS;++i) {
        wl3_los_fight *f=&fights.f[i];
        if(!f->zone || alive((void *)f->zone))continue;
        log_fight_end(f,"ended");wl3_gc_free(f->root);wl3_los_fight_remove(&fights,f);
    }
}

/* ---- Mob.IsTargetVisible ------------------------------------------------------------------------------------- */
/* At a square's floor point (CombatAStarNode.get_position, which the hit-chance step-out and the cover lean pass),
 * the leg looks at the eye a unit standing there would have: the point plus the shooter's eye offset, the sum the
 * eye-level callers pass (Vector3.op_Addition, re/out/s9i6_los1.c:1071-1083). */
static wl3_los_v3 aim_of(void *shooter,void *node,wl3_los_v3 at) {
    void *eye=F(void *,shooter,TARGET_CENTER);wl3_los_v3 offset;
    if(!node || !alive(eye) || !wl3_los_same_point(at,game.node_position(node,NULL)))return at;
    offset=game.local_position(eye,NULL);
    at.x+=offset.x;at.y+=offset.y;at.z+=offset.z;
    return at;
}
static int square_peek(void *shooter,void *target,void *viewer_node,void *shooter_node) {
    return game.square_visible(viewer_node,target,shooter_node,game.local_position(F(void *,target,TARGET_CENTER),NULL).y,
        game.transform(shooter,NULL),NULL)?1:0;
}
static int peek(void *shooter,void *target,void *astar,void *shooter_node,wl3_los_v3 target_eye) {
    void *viewer_node=game.node(astar,target_eye,false,NULL);
    if(!shooter_node || !viewer_node)return 0;
    return square_peek(shooter,target,viewer_node,shooter_node);
}
static int computed_reverse(void *shooter,void *target,wl3_los_v3 at,wl3_los_v3 target_eye,bool corner) {
    wl3_los_ray ray;void *astar=game.astar(),*shooter_node;
    float trim=F(int,shooter,MOB_SQUARE_SHAPE)?game.hit_range(shooter):0.0f;
    /* The closest square, the way the game sets a unit's currentSquare on a warp or a move (Mob.OnWarpToLocation
     * 0x82B7A0, Mob.StartedMoving 0x8325E0). */
    shooter_node=astar?game.node(astar,at,true,NULL):NULL;
    ray=wl3_los_sight_ray(target_eye,aim_of(shooter,shooter_node,at),trim);
    if(!ray.cast || !game.raycast(ray.origin,ray.direction,ray.length,WL3_LOS_RAY_MASK,NULL))return 1;
    if(!corner || !game.in_combat(target,NULL) || !game.in_combat(shooter,NULL))return 0;
    if(!astar)return -1;
    return peek(shooter,target,astar,shooter_node,target_eye);
}
static int reverse_leg(void *shooter,void *target,wl3_los_v3 at,bool corner,wl3_los_counters *c) {
    int ok,shooter_ok,r;wl3_los_v3 target_eye=eye_of(target,&ok),shooter_eye=eye_of(shooter,&shooter_ok);
    if(!ok) {++c->reverse_unknown;return -1;}
    if(shooter_ok && wl3_los_same_point(at,shooter_eye)) {
        ++c->reverse_game;
        return visible_original(target,shooter,target_eye,corner && game.astar()!=NULL,NULL)?1:0;
    }
    r=computed_reverse(shooter,target,at,target_eye,corner);
    if(r<0)++c->reverse_unknown;else ++c->reverse_computed;
    return r;
}
typedef struct { int target, shooter; } square_less;
static square_less square_less_of(void *shooter,void *target,int target_mob) {
    square_less s;
    s.shooter=alive(shooter) && !F(void *,shooter,MOB_CURRENT_SQUARE) && game.in_combat(shooter,NULL);
    s.target=target_mob && alive(target) && !F(void *,target,MOB_CURRENT_SQUARE) && game.in_combat(target,NULL);
    return s;
}
/* The square the reverse leg peeks to: at the shooter's live eye the game's reversed call takes the shooter's
 * currentSquare, or the node at its eye while it moves (0x180829361..0x1808293EA); at any other point, the computed
 * leg's square at `at`. */
static void *peeked_square(void *shooter,void *astar,wl3_los_v3 at) {
    int ok;wl3_los_v3 eye=eye_of(shooter,&ok);void *square;
    if(!ok || !wl3_los_same_point(at,eye))return game.node(astar,at,true,NULL);
    square=F(void *,shooter,MOB_CURRENT_SQUARE);
    return square && F(bool,shooter,MOB_MOVING)?game.node(astar,eye,false,NULL):square;
}
static int reverse_peek(void *shooter,void *target,wl3_los_v3 at) {
    int ok;wl3_los_v3 target_eye=eye_of(target,&ok);void *astar=game.astar(),*viewer_node,*shooter_node;
    if(!ok || !astar || !game.in_combat(target,NULL) || !game.in_combat(shooter,NULL))return -1;
    viewer_node=game.node(astar,target_eye,false,NULL);shooter_node=peeked_square(shooter,astar,at);
    return viewer_node && shooter_node?square_peek(shooter,target,viewer_node,shooter_node):-1;
}
static void describe(void *mob,char *name,size_t size,wl3_los_v3 *at);
typedef struct { wl3_los_rule rule; bool corner; int forward, reverse, reverse_ran; wl3_los_v3 at; } call_record;
typedef struct { char name[96]; wl3_los_v3 at; long long net_id; int state, square, combat; } unit_line;
/* A destroyed or NULL target is legal here (the game's test returns true for it first), and the Unity calls in
 * describe() and net_id() would fault on it. */
static void unit_line_of(void *mob,int is_mob,unit_line *u) {
    wl3_los_v3 zero={0,0,0};
    u->name[0]=0;u->at=zero;u->net_id=-1;u->state=u->square=u->combat=-1;
    if(!alive(mob))return;
    describe(mob,u->name,sizeof(u->name),&u->at);u->net_id=game.net_id(mob);
    if(!is_mob)return;
    u->state=F(unsigned char,mob,MOB_STATE);u->square=F(void *,mob,MOB_CURRENT_SQUARE)!=NULL;u->combat=game.in_combat(mob,NULL)!=0;
}
static void note_square_less(void *shooter,void *target,int target_mob,const call_record *r,const wl3_los_fight *f) {
    unit_line s,t;
    if(!wl3_los_line_allowed(&square_lines,game.now()))return;
    unit_line_of(shooter,1,&s);unit_line_of(target,target_mob,&t);
    wl3_log("two_way_los null_square: a unit in the fight has no Mob.currentSquare: shooter %s (netId %lld, mobState %d, "
        "square %d, inCombat %d) at (%.2f,%.2f,%.2f) -> target %s (netId %lld, mobState %d, square %d, inCombat %d) at "
        "(%.2f,%.2f,%.2f) rule=%s corner=%d forward=%d reverse=%d reverse_peek=%d zone=%u local=%d dropped=%u",
        s.name,s.net_id,s.state,s.square,s.combat,(double)s.at.x,(double)s.at.y,(double)s.at.z,
        t.name,t.net_id,t.state,t.square,t.combat,(double)t.at.x,(double)t.at.y,(double)t.at.z,wl3_los_rule_name(r->rule),
        r->corner,r->forward,r->reverse,r->reverse_ran?reverse_peek(shooter,target,r->at):-1,f?f->net_id:0u,
        wl3_local_faction(),square_lines.dropped);
}
static int forward_leg(void *shooter,void *target,wl3_los_v3 position,bool corner,const MethodInfo *method) {
    const wl3_los_cost_observer *cost=cost_observer;uint64_t t;int v;
    if(!cost)return visible_original(shooter,target,position,corner,method);
    t=cost->clock();v=visible_original(shooter,target,position,corner,method);
    cost->leg(shooter,target,probing,WL3_LOS_LEG_FORWARD,cost->clock()-t,v);
    return v;
}
static int timed_reverse_leg(void *shooter,void *target,wl3_los_v3 at,bool corner,wl3_los_counters *c) {
    const wl3_los_cost_observer *cost=cost_observer;uint64_t t;int v;
    if(!cost)return reverse_leg(shooter,target,at,corner,c);
    t=cost->clock();v=reverse_leg(shooter,target,at,corner,c);
    cost->leg(shooter,target,probing,WL3_LOS_LEG_REVERSE,cost->clock()-t,v);
    return v;
}
static bool visible_detour(void *shooter,void *target,wl3_los_v3 position,bool corner,const MethodInfo *method) {
    wl3_los_fight *f;wl3_los_counters probe_counts={0},*c;square_less sl={0,0};call_record r;int target_mob=-1,verdict;
    if(!wl3_feature_active(&two_way_los) || !shooter)return visible_original(shooter,target,position,corner,method);
    if(test_bypass)return forward_leg(shooter,target,position,corner,method)!=0;
    r.rule=pair_rule(shooter,target,!probing,&f);r.corner=corner;r.reverse=-1;r.reverse_ran=0;r.at=position;
    c=f && !probing?&f->c:&probe_counts;
    if(f && !probing) {
        target_mob=target && game.is_mob(target);
        sl=square_less_of(shooter,target,target_mob);
        c->square_less_target_calls+=(uint64_t)sl.target;c->square_less_shooter_calls+=(uint64_t)sl.shooter;
    }
    if(r.rule==WL3_LOS_OFF) {
        r.forward=forward_leg(shooter,target,position,corner,method);
        if(sl.target || sl.shooter)note_square_less(shooter,target,target_mob,&r,f);
        return r.forward!=0;
    }
    r.forward=forward_leg(shooter,target,position,(bool)wl3_los_forward_corner(r.rule,corner),method);
    ++c->calls;
    if(!r.forward)++c->forward_failed;
    if(wl3_los_needs_reverse(r.rule,r.forward,1) && alive(target)) {
        if(target_mob<0)target_mob=game.is_mob(target);
        if(wl3_los_reverse_applies(target_mob,target==shooter)) {
            int downed=wl3_los_downed_party(shooter) || wl3_los_downed_party(target);
            if(!downed) {
                r.reverse=timed_reverse_leg(shooter,target,position,corner,c);r.reverse_ran=1;
            } else ++c->downed_calls;
        }
    }
    verdict=wl3_los_verdict(r.rule,r.forward,r.reverse);
    if(verdict && !r.forward)++c->opened;
    if(!verdict && r.forward)++c->closed;
    if(sl.target || sl.shooter)note_square_less(shooter,target,target_mob,&r,f);
    return wl3_los_answer(r.rule,r.forward,verdict)!=0;
}

/* ---- host: the fight message with every turn change and every WL3_LOS_RESEND_MS --------------------------------- */
static void send_fight(const wl3_los_fight *f) {
    unsigned char p[WL3_LOS_MESSAGE_SIZE];
    if(!f->net_id || !wl3_mo_peer_capable())return;
    wl3_los_encode(p,f->net_id,f->rule);
    wl3_los_net_broadcast(p,sizeof(p));
}
static void turn_detour(void *zone,int faction,bool first_turn,const MethodInfo *method) {
    wl3_los_fight *f;
    turn_original(zone,faction,first_turn,method);
    if(!wl3_feature_active(&two_way_los) || !zone || !game.is_server(NULL))return;
    if(cost_observer)cost_observer->turn(zone,faction);
    f=wl3_los_fight_find(&fights,zone);
    if(!f)f=latch(zone);
    if(f)send_fight(f);
}
static void resend_fights(void) {
    size_t i;
    for(i=0;i<WL3_LOS_FIGHTS;++i)if(fights.f[i].zone && alive((void *)fights.f[i].zone))send_fight(&fights.f[i]);
}
static void receive_fight(const unsigned char *p,size_t n) {
    uint32_t net_id;wl3_los_rule rule;void *zone;wl3_los_fight *f;
    if(!wl3_feature_active(&two_way_los) || game.is_server(NULL) || !wl3_los_decode(p,n,&net_id,&rule))return;
    zone=game.zone_of(net_id);
    if(!alive(zone))return;
    f=wl3_los_fight_find(&fights,zone);
    if(!f) {
        if(add_fight(zone,net_id,rule))wl3_log("two_way_los fight zone=%u: rule %s from the host",net_id,wl3_los_rule_name(rule));
    } else if(f->rule!=rule) {
        wl3_log("two_way_los fight zone=%u: the host's rule %s replaces %s",net_id,wl3_los_rule_name(rule),wl3_los_rule_name(f->rule));
        f->rule=rule;
    }
}

/* ---- attacks that land ------------------------------------------------------------------------------------------ */
static int drawn(void *npc) {
    void *renderer=F(void *,npc,NPC_RENDERER);
    return alive(renderer)?F(bool,renderer,RENDERER_VISIBLE)!=0:-1;
}
static void describe(void *mob,char *name,size_t size,wl3_los_v3 *at) {
    void *tr=game.transform(mob,NULL);wl3_los_v3 zero={0,0,0};
    name[0]=0;wl3_ui_utf8(wl3_ui_call(mob,"get_name",0,NULL),name,size);
    *at=tr?game.position(tr,NULL):zero;
}
static void *attacking_npc(void *target,void *result) {
    void *attacker_object=F(void *,result,RESULT_ATTACKER),*attacker;
    if(F(bool,result,RESULT_FROM_STATUS) || !alive(attacker_object))return NULL;
    attacker=game.mob_of(attacker_object);
    return attacker && attacker!=target && game.is_npc(attacker)?attacker:NULL;
}
static void observe_attack(void *target,void *attacker,void *result,void *target_result) {
    wl3_los_fight *f;wl3_los_rule rule;
    wl3_los_v3 attacker_eye,target_eye;int ok_a,ok_t,count,local_hit,forward,reverse;
    f=fight_of(attacker,target);
    rule=f?wl3_los_effective(f->rule,capable_cached()):WL3_LOS_OFF;
    count=f && wl3_los_counts_attacks(rule) && game.is_server(NULL);
    local_hit=game.is_pc(target) && F(int,target,MOB_FACTION)==wl3_local_faction() && drawn(attacker)==0;
    if(!count && !local_hit)return;
    attacker_eye=eye_of(attacker,&ok_a);target_eye=eye_of(target,&ok_t);
    if(!ok_a || !ok_t)return;
    forward=visible_original(attacker,target,attacker_eye,true,NULL);
    reverse=visible_original(target,attacker,target_eye,true,NULL);
    if(count) {
        ++f->c.ai_attacks;
        if(!forward && reverse)++f->c.ai_attacks_reverse_only;
        if(!forward && !reverse)++f->c.ai_attacks_no_line;
    }
    if(!local_hit)return;
    if(f)++f->c.undrawn_attacks;
    if(wl3_los_line_allowed(&lines,game.now())) {
        char an[96],tn[96];wl3_los_v3 ap,tp;
        int forward_straight=visible_original(attacker,target,attacker_eye,false,NULL);
        int reverse_straight=visible_original(target,attacker,target_eye,false,NULL);
        describe(attacker,an,sizeof(an),&ap);describe(target,tn,sizeof(tn),&tp);
        wl3_log("two_way_los attack from an undrawn enemy: %s at (%.2f,%.2f,%.2f) -> local %s at (%.2f,%.2f,%.2f) "
            "hit=%d ranged=%d forward=%d forward_straight=%d reverse=%d reverse_straight=%d rule=%s zone=%u local=%d dropped=%u",
            an,(double)ap.x,(double)ap.y,(double)ap.z,tn,(double)tp.x,(double)tp.y,(double)tp.z,
            target_result?F(bool,target_result,TARGET_RESULT_HIT)!=0:-1,F(bool,result,RESULT_RANGED)!=0,
            forward,forward_straight,reverse,reverse_straight,wl3_los_rule_name(rule),f?f->net_id:0u,wl3_local_faction(),lines.dropped);
    }
}
static void damage_detour(void *target,void *result,void *target_result,const MethodInfo *method) {
    void *attacker;
    damage_original(target,result,target_result,method);
    if(!wl3_feature_active(&two_way_los) || !target || !result || !(attacker=attacking_npc(target,result)))return;
    observe_attack(target,attacker,result,target_result);
    if(attack_observer)attack_observer(attacker,target);
}

/* ---- frame tick ------------------------------------------------------------------------------------------------- */
static void frame_detour(void *fow,float dt,const MethodInfo *method) {
    const wl3_los_cost_observer *cost=cost_observer;uint64_t now,start=0;
    if(cost)start=cost->fog_begin(fow);
    frame_original(fow,dt,method);
    if(cost)cost->fog_end(fow,start);
    if(!wl3_feature_active(&two_way_los))return;
    (void)capable_cached();
    if(!unavailable_reported && !wl3_mo_available(WL3_MO_TWO_WAY_LOS)) {
        unavailable_reported=1;
        wl3_log("two_way_los: the Mod Options option is unavailable (its provider, two_way_los_units, isn't active), so "
            "every fight keeps the base game's one-way test");
    }
    now=game.now();
    if(now>=next_prune) {
        next_prune=now+WL3_LOS_HOUSEKEEPING_MS;
        prune();
        wl3_los_net_tick(now);
        if(game.is_server(NULL) && wl3_los_net_owed())resend_fights();
    }
    if(now>=next_resend && game.is_server(NULL)) {
        next_resend=now+WL3_LOS_RESEND_MS;
        resend_fights();
    }
}

/* ---- diagnostics API ------------------------------------------------------------------------------------------ */
static int local_debug(void) {return wl3_local_test() && wl3_settings()->debug_hooks;}
int wl3_los_active(void) {return wl3_feature_active(&two_way_los);}
int wl3_los_test_bypass(int on) {
    if(!local_debug())return 0;
    if(on>=0) {InterlockedExchange(&test_bypass,on!=0);wl3_log("two_way_los LOCAL TEST bypass=%ld",test_bypass);}
    return (int)test_bypass;
}
int wl3_los_test_rule(int rule) {
    if(!local_debug())return -1;
    if(rule>=WL3_LOS_OFF && rule<=WL3_LOS_RULE_LAST && (wl3_los_rule)rule!=configured_rule) {
        configured_rule=(wl3_los_rule)rule;
        wl3_log("two_way_los LOCAL TEST rule for the next fights=%s",wl3_los_rule_name(configured_rule));
    }
    return (int)configured_rule;
}
int wl3_los_probe(int on) {int was=probing;probing=on!=0;return was;}
int wl3_los_base_visible(void *shooter,void *target,wl3_los_v3 eye,int corner) {
    return wl3_los_active() && shooter?visible_original(shooter,target,eye,corner!=0,NULL)!=0:-1;
}
int wl3_los_reverse_computed(void *shooter,void *target,wl3_los_v3 eye,int corner) {
    int ok;wl3_los_v3 target_eye;
    if(!wl3_los_active() || !shooter || !target || !game.is_mob(target) || target==shooter)return -1;
    target_eye=eye_of(target,&ok);
    return ok?computed_reverse(shooter,target,eye,target_eye,corner!=0):-1;
}
wl3_los_rule wl3_los_rule_for(void *shooter,void *target) {
    wl3_los_fight *f;
    return wl3_los_active()?pair_rule(shooter,target,0,&f):WL3_LOS_OFF;
}
wl3_los_rule wl3_los_sight_rule(void *enemy) {
    wl3_los_rule rule=test_bypass || !enemy?WL3_LOS_OFF:wl3_los_rule_for(enemy,NULL);
    return rule==WL3_LOS_SHADOW?WL3_LOS_OFF:rule;
}
static int probe_visible(void *shooter,void *target,wl3_los_v3 eye) {
    int was=wl3_los_probe(1),visible=0;
    __try { visible=visible_detour(shooter,target,eye,true,NULL)!=0; } __finally { wl3_los_probe(was); }
    return visible;
}
int wl3_los_shares_sight(void *party_unit,void *enemy,wl3_los_v3 party_eye,wl3_los_v3 enemy_eye,wl3_los_rule rule) {
    int first;
    if(rule==WL3_LOS_OFF || !party_unit || !enemy)return 0;
    first=probe_visible(enemy,party_unit,enemy_eye);
    return first || (wl3_los_shares_needs_other(rule,first) && probe_visible(party_unit,enemy,party_eye));
}
void wl3_los_set_attack_observer(wl3_los_attack_fn observer) {attack_observer=observer;}
void wl3_los_set_cost_observer(const wl3_los_cost_observer *observer) {cost_observer=observer;}
int wl3_los_session_capable(void) {return wl3_los_active() && capable_cached();}
static int node_id(void *node,wl3_los_node_id *out) {
    if(!node || !out)return 0;
    out->x=F(int,node,NODE_ID);out->z=F(int,node,NODE_ID+4);out->y=F(float,node,NODE_Y_POS);
    return 1;
}
int wl3_los_unit_square(void *mob,wl3_los_node_id *out) {return wl3_los_active() && alive(mob) && node_id(F(void *,mob,MOB_CURRENT_SQUARE),out);}
int wl3_los_node_at(wl3_los_v3 p,int closest,wl3_los_node_id *out) {
    void *astar=wl3_los_active()?game.astar():NULL;
    return astar && node_id(game.node(astar,p,closest!=0,NULL),out);
}
int wl3_los_unit_moving(void *mob) {return wl3_los_active() && alive(mob)?F(bool,mob,MOB_MOVING)!=0:-1;}
int wl3_los_unit_state(void *mob) {return wl3_los_active() && alive(mob)?(int)F(unsigned char,mob,MOB_STATE):-1;}
int wl3_los_downed_party(void *mob) {
    return mob && wl3_los_downed(F(unsigned char,mob,MOB_STATE)) &&
        (game.is_pc(mob) || wl3_is_player_faction(F(int,mob,MOB_FACTION)));
}
size_t wl3_los_fights_read(wl3_los_fight *out,size_t capacity) {
    size_t i,n=0;
    for(i=0;i<WL3_LOS_FIGHTS && n<capacity;++i)if(fights.f[i].zone)out[n++]=fights.f[i];
    return n;
}

/* mod/tools/hookgen.py <site> --min 5 --expect 24; every window is all exact. */
/* Mob$$IsTargetVisible(Targetable, Vector3, bool): mov [rsp+20h],r9b (5 stolen) / push rbp / push rbx / push r12 /
 * push r13 / push r15 / lea rbp,[rsp-2Fh] / sub rsp,0C0h. One alias. */
static const unsigned char visible_bytes[]={0x44,0x88,0x4c,0x24,0x20,0x55,0x53,0x41,0x54,0x41,0x55,0x41,0x57,0x48,0x8d,0x6c,
    0x24,0xd1,0x48,0x81,0xec,0xc0,0x00,0x00};
/* CombatZone$$CallRpcSelectNextGroup(int, bool): mov [rsp+10h],rbp (5 stolen) / mov [rsp+18h],rsi / push rdi /
 * sub rsp,30h / cmp byte [rip+2B33686h],0 / ... One alias; one caller, SwitchToNextGroup_Server's tail jmp. */
static const unsigned char turn_bytes[]={0x48,0x89,0x6c,0x24,0x10,0x48,0x89,0x74,0x24,0x18,0x57,0x48,0x83,0xec,0x30,0x80,
    0x3d,0x86,0x36,0xb3,0x02,0x00,0x41,0x0f};
/* Mob$$TakeDamage_Client(AttackResult, AttackResult.TargetResult): push rbp / push rbx / push rsi / push r12 (6 stolen) /
 * push r14 / lea rbp,[rsp-37h] / sub rsp,0A0h. One alias. */
static const unsigned char damage_bytes[]={0x40,0x55,0x53,0x56,0x41,0x54,0x41,0x56,0x48,0x8d,0x6c,0x24,0xc9,0x48,0x81,0xec,
    0xa0,0x00,0x00,0x00,0x80,0x3d,0x6e,0x43};
/* FOWSystem$$ManagedUpdate(float): push rbx / sub rsp,20h (6 stolen) / cmp byte [rcx+270h],0 / mov rbx,rcx /
 * mov dword [rcx+280h],0. One alias. */
static const unsigned char frame_bytes[]={0x40,0x53,0x48,0x83,0xec,0x20,0x80,0xb9,0x70,0x02,0x00,0x00,0x00,0x48,0x8b,0xd9,
    0xc7,0x81,0x80,0x02,0x00,0x00,0x00,0x00};
static const wl3_hook hooks[]={
    {{"Mob$$IsTargetVisible (two_way_los)",0x828E60,visible_bytes,NULL,sizeof(visible_bytes),NULL,0},5,(void *)visible_detour,&visible_original},
    {{"CombatZone$$CallRpcSelectNextGroup (two_way_los)",0x10B1040,turn_bytes,NULL,sizeof(turn_bytes),NULL,0},5,(void *)turn_detour,&turn_original},
    {{"Mob$$TakeDamage_Client (two_way_los)",0x832B10,damage_bytes,NULL,sizeof(damage_bytes),NULL,0},6,(void *)damage_detour,&damage_original},
    {{"FOWSystem$$ManagedUpdate (two_way_los)",0x17D1A40,frame_bytes,NULL,sizeof(frame_bytes),NULL,0},6,(void *)frame_detour,&frame_original},
};
#ifndef WL3_LOS_TEST_STUBS
/* ---- game bindings ---------------------------------------------------------------------------------------------- */
static const MethodInfo *(*virtual_of)(void *,const MethodInfo *);
static Il2CppClass *(*class_of)(Il2CppObject *);
static bool (*assignable)(Il2CppClass *,Il2CppClass *);
static void (*static_value)(FieldInfo *,void *);
static FieldInfo *astar_instance;
static Il2CppClass *mob_class,*npc_class,*pc_class;
static const MethodInfo *hit_range_m,*component_m,*identity_m,*find_local_m;
static uint32_t mob_type,zone_type;

static int instance_of(void *o,Il2CppClass *c) {return o && assignable(c,class_of((Il2CppObject *)o));}
static int real_is_mob(void *o) {return instance_of(o,mob_class);}
static int real_is_npc(void *o) {return instance_of(o,npc_class);}
static int real_is_pc(void *o) {return instance_of(o,pc_class);}
static float real_hit_range(void *mob) {
    const MethodInfo *m=virtual_of(mob,hit_range_m);void *code=m?wl3_method_pointer(m):NULL;
    return code?((float (*)(void *,const MethodInfo *))code)(mob,m):0.0f;
}
static void *real_astar(void) {void *p=NULL;static_value(astar_instance,&p);return p;}
static void *component(void *object,uint32_t type) {
    return ((void *(*)(void *,void *,const MethodInfo *))wl3_method_pointer(component_m))(object,wl3_gc_target(type),component_m);
}
static void *real_mob_of(void *object) {return component(object,mob_type);}
static uint32_t real_net_id(void *zone) {
    void *identity=((void *(*)(void *,const MethodInfo *))wl3_method_pointer(identity_m))(zone,identity_m);
    return identity?F(uint32_t,identity,IDENTITY_NET_ID):0;
}
static void *real_zone_of(uint32_t net_id) {
    void *object=((void *(*)(uint32_t,const MethodInfo *))wl3_method_pointer(find_local_m))(net_id,find_local_m);
    return alive(object)?component(object,zone_type):NULL;
}
static uint64_t real_now(void) {return GetTickCount64();}
static void *code_at(const char *ns,const char *cls,const char *name,DWORD rva) {
    const MethodInfo *m=wl3_ui_method_rva(wl3_class(ns,cls),name,rva);
    if(!m)wl3_log("two_way_los: %s.%s not at RVA 0x%X",cls,name,(unsigned)rva);
    return m?wl3_method_pointer(m):NULL;
}
/* NodeId is a value type, whose field offsets IL2CPP may report with the boxed object header included (unverified
 * here), so x may sit at 0 or 0x10; node_id() reads x first and z 4 bytes after it. */
static int node_id_layout(void) {
    Il2CppClass *id=wl3_class("","CombatAStarNode.NodeId");
    ptrdiff_t x=id?wl3_field_offset(id,"x"):-1,z=id?wl3_field_offset(id,"z"):-1;
    int ok=(x==0 || x==0x10) && z-x==4;
    wl3_log("offset CombatAStarNode.NodeId.x=0x%zX .z=0x%zX, z read at id+4 %s",(size_t)x,(size_t)z,ok?"PASS":"FAIL");
    return ok;
}
static int post(void) {
    const void *(*class_type)(Il2CppClass *)=(const void *(*)(Il2CppClass *))wl3_il2cpp_export("il2cpp_class_get_type");
    Il2CppObject *(*type_object)(const void *)=(Il2CppObject *(*)(const void *))wl3_il2cpp_export("il2cpp_type_get_object");
    Il2CppClass *(*parent)(Il2CppClass *)=(Il2CppClass *(*)(Il2CppClass *))wl3_il2cpp_export("il2cpp_class_get_parent");
    FieldInfo *(*field)(Il2CppClass *,const char *)=(FieldInfo *(*)(Il2CppClass *,const char *))wl3_il2cpp_export("il2cpp_class_get_field_from_name");
    Il2CppClass *c,*zone_class=wl3_class("","CombatZone");
    virtual_of=(const MethodInfo *(*)(void *,const MethodInfo *))wl3_il2cpp_export("il2cpp_object_get_virtual_method");
    class_of=(Il2CppClass *(*)(Il2CppObject *))wl3_il2cpp_export("il2cpp_object_get_class");
    assignable=(bool (*)(Il2CppClass *,Il2CppClass *))wl3_il2cpp_export("il2cpp_class_is_assignable_from");
    static_value=(void (*)(FieldInfo *,void *))wl3_il2cpp_export("il2cpp_field_static_get_value");
    mob_class=wl3_class("","Mob");npc_class=wl3_class("","Npc");pc_class=wl3_class("","Pc");
    if(!class_type || !type_object || !parent || !field || !virtual_of || !class_of || !assignable || !static_value ||
       !mob_class || !npc_class || !pc_class || !zone_class) {
        wl3_log("two_way_los: IL2CPP exports or classes missing; the base game's one-way test kept");return 0;
    }
    if(!node_id_layout())return 0;
    for(c=wl3_class("","CombatAStar");c && !astar_instance;c=parent(c))astar_instance=field(c,"instance");
    game.position=(wl3_los_v3 (*)(void *,const MethodInfo *))code_at("UnityEngine","Transform","get_position",0x299EEE0);
    game.local_position=(wl3_los_v3 (*)(void *,const MethodInfo *))code_at("UnityEngine","Transform","get_localPosition",0x299EB10);
    game.transform=(void *(*)(void *,const MethodInfo *))code_at("UnityEngine","Component","get_transform",0x23E83C0);
    game.in_combat=(bool (*)(void *,const MethodInfo *))code_at("","Mob","get_isInCombat",0x836F30);
    game.node=(void *(*)(void *,wl3_los_v3,bool,const MethodInfo *))code_at("","CombatAStar","GetNodeByPosition",0x1033920);
    game.node_position=(wl3_los_v3 (*)(void *,const MethodInfo *))code_at("","CombatAStarNode","get_position",0xFCCBD0);
    game.square_visible=(bool (*)(void *,void *,void *,float,void *,const MethodInfo *))code_at("","CombatAStarNode","SquareVisible",0x1020A10);
    game.raycast=(bool (*)(wl3_los_v3,wl3_los_v3,float,int,const MethodInfo *))code_at("UnityEngine","Physics","Raycast",0x2B16770);
    game.is_server=(bool (*)(const MethodInfo *))code_at("","NetworkUtils","get_IsServer",0x947750);
    game.multiplayer=(bool (*)(const MethodInfo *))code_at("","NetworkUtils","get_IsMultiplayerGame",0x9475C0);
    hit_range_m=wl3_ui_method_rva(wl3_class("","Targetable"),"GetAdditionalHitRange",0x7EF520);
    component_m=wl3_ui_method_rva(wl3_class("UnityEngine","GameObject"),"GetComponent",0x2299B90);
    identity_m=wl3_method(wl3_class("UnityEngine.Networking","NetworkBehaviour"),"get_netIdentity",0);
    find_local_m=wl3_method(wl3_class("UnityEngine.Networking","ClientScene"),"FindLocalObject",1);
    mob_type=wl3_gc_handle(type_object(class_type(mob_class)),0);
    zone_type=wl3_gc_handle(type_object(class_type(zone_class)),0);
    if(!astar_instance || !game.position || !game.local_position || !game.transform || !game.in_combat || !game.node ||
       !game.node_position || !game.square_visible || !game.raycast || !game.is_server || !game.multiplayer || !hit_range_m || !component_m ||
       !identity_m || !find_local_m || !mob_type || !zone_type) {
        wl3_log("two_way_los: game methods unresolved; the base game's one-way test kept");return 0;
    }
    game.hit_range=real_hit_range;game.astar=real_astar;game.is_mob=real_is_mob;game.is_npc=real_is_npc;game.is_pc=real_is_pc;
    game.mob_of=real_mob_of;game.net_id=real_net_id;game.zone_of=real_zone_of;game.now=real_now;
    if(!wl3_los_net_init(receive_fight))
        wl3_log("two_way_los: two-player fight messages unavailable; the rule stays off in two-player sessions");
    wl3_log("two_way_los ready: Mob.IsTargetVisible two-way per fight (rule %s while the host's option is on; fight message 0x%X; "
        "reverse leg at evaluated squares from the target's eye with CombatAStarNode.SquareVisible)",
        wl3_los_rule_name(configured_rule),WL3_LOS_FIGHT_TYPE);
    return 1;
}

static const wl3_offset_check offsets[]={
    {"","Targetable","targetCenter",TARGET_CENTER},{"","Mob","squareShape",MOB_SQUARE_SHAPE},{"","Mob","combatZone",MOB_ZONE},
    {"","Mob","faction",MOB_FACTION},{"","Mob","<mobState>k__BackingField",MOB_STATE},{"","Mob","currentSquare",MOB_CURRENT_SQUARE},
    {"","Mob","moving",MOB_MOVING},{"","CombatAStarNode","id",NODE_ID},{"","CombatAStarNode","yPos",NODE_Y_POS},{"","Npc","fowRenderer",NPC_RENDERER},{"","FOWRenderers","mIsVisible",RENDERER_VISIBLE},
    {"UnityEngine","Object","m_CachedPtr",OBJECT_NATIVE},{"UnityEngine.Networking","NetworkIdentity","m_NetId",IDENTITY_NET_ID},
    {"","AttackResult","ranged",RESULT_RANGED},{"","AttackResult","attacker",RESULT_ATTACKER},
    {"","AttackResult","fromStatusEffect",RESULT_FROM_STATUS},{"","AttackResult.TargetResult","hit",TARGET_RESULT_HIT},
    /* read by the 2P transport (two_way_los_net.c) */
    {"UnityEngine.Networking","NetworkMessage","msgType",0x10},{"UnityEngine.Networking","NetworkMessage","conn",0x18},
    {"UnityEngine.Networking","NetworkMessage","reader",0x20},{"UnityEngine.Networking","NetworkReader","m_buf",0x10},
    {"UnityEngine.Networking","NetBuffer","m_Buffer",0x10},{"UnityEngine.Networking","NetBuffer","m_Pos",0x18},
    {"UnityEngine.Networking","NetworkConnection","connectionId",0x60},{"UnityEngine.Networking","ChannelBuffer","m_IsReliable",0x3C},
    {"UnityEngine.Networking","ChannelBuffer","m_IsBroken",0x3E}
};
static const char *const deps[]={"mod_options","ui_api"};
static wl3_feature two_way_los={"two_way_los",0,NULL,0,hooks,WL3_COUNT(hooks),offsets,WL3_COUNT(offsets),post,deps,WL3_COUNT(deps),0,0};
WL3_REGISTER(two_way_los);
#endif

/* t25-pos-desync: owner-authoritative idle position reconciliation for player characters (three players only).
 *
 * Why (agents/t25-pos-desync/REPORT.md): out of combat every peer simulates each PC's walk independently from a
 * replicated destination (LocalPlayerPartyInput.RpcMove -> AIBehaviour_Base.CommandMove -> NavMeshAgent). The game
 * has no position reconciliation outside combat (Mob/Pc OnSerialize carry no position, re/out/t25_mobser.c; the
 * only RpcWarp/RpcMoveToGrid senders are combat grid entry). In the opening area the ramp into the house near
 * (-33,31,58) makes independent simulations end in different places: live run 20261010-204408-764216 measured
 * 2/3 guest walks and 5/6 host walks (vanilla host->guest replication) leaving some peer's copy 6-49 units away
 * from the owner, i.e. "player stuck in the house" until that player's next command.
 *
 * What: every 250 ms (UpdateCache.LateUpdate, RVA 0xECF9E0) each peer tracks every PC. "Idle" = motionless (< 5 cm)
 * with no active move action for N ticks, or staying within 0.75 u of one spot for >= 12 ticks (3 s) whatever the AI
 * queue says (a downed PC or a stalled/jittering walk keeps a move action that never completes). When a PC the peer OWNS is out of combat and idle for
 * 2 ticks, the owner reports its position (on change > 25 cm, and a 3 s heartbeat) as control message 0x7EA4:
 * guest -> host, host validates that the authenticated sender owns that PC, applies it and relays to the other guest;
 * the host broadcasts its own PCs directly. A receiver whose copy of that PC is out of combat, idle for >= 3 ticks
 * and more than 1.5 units away warps the copy with
 * MobNetworkNavMeshAgent.Warp (local NavMeshAgent.Warp; AI queue untouched) and logs one info line. The owner never
 * corrects its own PCs, so there is no feedback loop. Combat, world map, non-gameplay states and the first 10 s after
 * entering Gameplay (scene-start staging) are excluded.
 *
 * t64-pos-sync (agents/t64-pos-sync/REPORT.md): a report made before a teleport must never undo it. Every scripted
 * teleport of a PC (InXileScripts.TeleportObjectToLocation / TeleportPartyToLocation / InputManager.TeleportPartyTo,
 * doctors, cutscenes, staging) is a GlobalEventInfo_MobWarpToLocation that the host sends to everyone with
 * NetworkServer.SendToAll; each peer applies it in Mob.OnWarpToLocation (RVA 0x82B7A0, re/out/t64_warp1.c), the host
 * through its local client one frame later. A report sent by the owner before its copy was warped used to arrive
 * after the warp at the host and the other guest and was applied (t57 run 20261017-173014-608739: delta 76.98).
 * Fix: Mob.OnWarpToLocation is hooked on every peer. The host counts warps per PC (epoch) and broadcasts a notice
 * after each one (same reliable channel 0, so it follows the warp on every connection); reports carry the sender's
 * epoch (wire version 2, 32 bytes); the host drops guest reports with another epoch, never relays them and answers
 * with the current epoch; a guest drops reports for a PC between its own local warp of that PC and the host notice,
 * and reports with an older epoch. Every local warp also resets that PC's idle tracking.
 * t64 follow-up (2P): the owner asked for this in two-player games too ("Why is two player untouched? This is a useful
 * qol change"). The feature is split like mod_options: `pos_sync` (flags 0) owns the hooks and the logic; in
 * MaxPlayers=3 the WL3_REQUIRES_3P feature `pos_sync_3p` carries 0x7EA4 over netmsg.h; in MaxPlayers=2 the same frames
 * travel over public UNET handlers (pos_sync_2p.c) and only after mod_options' HELLO/ACK proved the other peer modded
 * (mod-options HELLO/ACK, t59's wl3_mo_peer_capable()). With a vanilla peer, single player or no transport, pos_sync tracks nothing and sends nothing.
 * Wire message -> protocol manifest token pos-sync:2.
 */
#include "../game/fields.h"
#include "../game/netmsg.h"
#include "ui_api.h"
#include "pos_sync_api.h"
#include "pos_sync_2p.h"
#include <math.h>
#include <stdbool.h>
#include <string.h>

#define POS_SYNC_TYPE 0x7EA4u
#define POS_WIRE 32u
#define POS_FLAG_NOTICE 1u
#define POS_FLAG_REPLY 2u
int wl3_pos_player_faction(int32_t f);
int wl3_pos_encode(unsigned char out[32], uint32_t net, int32_t owner, uint32_t seq, const float pos[3], uint32_t epoch, unsigned flags);
int wl3_pos_decode(const unsigned char *in, size_t len, uint32_t *net, int32_t *owner, uint32_t *seq, float pos[3], uint32_t *epoch, unsigned *flags);
int wl3_pos_should_report(int still_ticks, float moved_since_report, unsigned ms_since_report, int never_reported);
int wl3_pos_should_correct(int copy_still_ticks, int copy_in_combat, float delta);
int wl3_pos_relay_ok(int sender_faction, int32_t reported_owner, int pc_faction);
int wl3_pos_host_epoch_ok(uint32_t report_epoch, uint32_t host_epoch);
int wl3_pos_nack_due(int never_nacked, unsigned ms_since_nack);
int wl3_pos_client_verdict(uint32_t report_epoch, uint32_t local_epoch, int pending, unsigned ms_since_pending, unsigned ms_since_epoch_change);
int wl3_pos_owner_may_report(int pending, unsigned ms_since_pending);
int wl3_pos_transport_mode(int max_players, int netmsg_feature_active, int unet_peer_ready);

static wl3_feature pos_sync, pos_sync_3p;
typedef struct { float x, y, z; } sync_vec3;
typedef void (*tick_fn)(void *, const MethodInfo *);
typedef void (*warp_event_fn)(void *, void *, const MethodInfo *);
typedef void *(*object_fn)(void *, const MethodInfo *);
typedef sync_vec3 (*position_fn)(void *, const MethodInfo *);
typedef bool (*bool_fn)(void *, const MethodInfo *);
typedef uint32_t (*netid_fn)(void *, const MethodInfo *);
typedef int (*int_fn)(void *, const MethodInfo *);
typedef void (*warp_fn)(void *, sync_vec3, const MethodInfo *);
static tick_fn tick_original;
static warp_event_fn warp_event_original;
static object_fn get_transform;
static position_fn get_position;
static bool_fn get_in_combat, is_dead, is_unconscious, in_world_map;
static netid_fn get_netid;
static int_fn get_state;
static warp_fn warp;
static const MethodInfo *m_transform, *m_position, *m_combat, *m_dead, *m_unconscious, *m_world, *m_netid, *m_state, *m_warp;

typedef struct {
    uint32_t net;
    int still, quiet, loiter, idle, seen, reported_once; /* still: < 5 cm/tick; quiet: still and no move action;
                                                          * loiter: ticks within 0.75 u of anchor (stalled/jittering walk) */
    float last[3], reported[3], anchor[3];
    DWORD report_tick, seen_tick;
    uint32_t seq;
    /* t64 warp epochs: host = authoritative count of warps it applied to this PC; guest = last host notice (or the
     * epoch of an accepted host report). pending (guest) = local warps whose host notice has not arrived yet. */
    uint32_t epoch;
    int pending, nacked_once;
    DWORD epoch_tick, pending_tick, nack_tick;
} pc_track;
static pc_track tracks[16];
static DWORD last_tick, gameplay_since; /* gameplay_since: tick when this peer entered Gameplay (0 = not in it) */
#define POS_SYNC_GRACE_MS 10000u /* scene-start staging moves PCs at slightly different times per peer */
static unsigned corrections_logged, sends_logged, warps_logged, drops_logged;
static unsigned long corrections_total, reports_total, drops_total;

/* Local-test A/B switches (set only through the WL3_DEBUG_ONLY|WL3_LOCAL_ONLY t64_debugcmd): epoch_check 0 restores the
 * rc13 receive/report rules; delay_ms holds this peer's outgoing position reports (simulated network latency). */
static int test_epoch_check = 1;
static unsigned test_delay_ms;
typedef struct { DWORD due; int to_server; unsigned char wire[POS_WIRE]; } delayed_frame;
static delayed_frame delayed[32];
static int delayed_count;

static float dist3(const float a[3], const float b[3]) {
    float dx = a[0] - b[0], dy = a[1] - b[1], dz = a[2] - b[2];
    return sqrtf(dx * dx + dy * dy + dz * dz);
}
static pc_track *track_for(uint32_t net, int create) {
    size_t i, free_slot = WL3_COUNT(tracks), oldest = 0;
    for (i = 0; i < WL3_COUNT(tracks); ++i) {
        if (tracks[i].net == net) return &tracks[i];
        if (!tracks[i].net && free_slot == WL3_COUNT(tracks)) free_slot = i;
        if (tracks[i].seen_tick < tracks[oldest].seen_tick) oldest = i;
    }
    if (!create) return NULL;
    i = free_slot < WL3_COUNT(tracks) ? free_slot : oldest;
    memset(&tracks[i], 0, sizeof(tracks[i]));
    tracks[i].net = net;
    return &tracks[i];
}
static int in_gameplay(void **game_out) {
    void *game = wl3_ui_singleton("", "Game");
    *game_out = game;
    return game && get_state(game, m_state) == 2 && !in_world_map(game, m_world);
}
static int pc_position(void *pc, float out[3]) {
    void *transform = pc ? get_transform(pc, m_transform) : NULL;
    sync_vec3 v;
    if (!transform) return 0;
    v = get_position(transform, m_position);
    out[0] = v.x; out[1] = v.y; out[2] = v.z;
    return isfinite(v.x) && isfinite(v.y) && isfinite(v.z);
}
static int has_move(void *pc) {
    void *ai = wl3_ui_call(pc, "GetActiveAI", 0, NULL), *value;
    if (!ai) return 1; /* unknown AI state: treat as busy, never report or correct */
    value = wl3_ui_unbox(wl3_ui_call(ai, "CurrentlyHasMoveAction", 0, NULL));
    return !value || *(bool *)value;
}
static void *pc_by_net(void *game, uint32_t net) {
    void *pcs = wl3_ui_get(game, "pcs");
    int i, n = pcs ? wl3_ui_count(pcs) : 0;
    for (i = 0; i < n && i < 16; ++i) {
        void *pc = wl3_ui_item(pcs, i);
        if (pc && get_netid(pc, m_netid) == net) return pc;
    }
    return NULL;
}
/* Transport: 3 = netmsg.h (MaxPlayers=3, pos_sync_3p active), 2 = public UNET to a peer that proved the mod
 * (MaxPlayers=2, pos_sync_2p.c), 0 = none (vanilla peer, single player, transport unavailable). */
static int transport(void) {
    int max = wl3_max_players();
    return wl3_pos_transport_mode(max, max >= 3 && wl3_feature_active(&pos_sync_3p), max < 3 && wl3_pos2_ready());
}
static int broadcast(const unsigned char *wire, size_t len, void *except) {
    int mode = transport();
    if (mode == 3) return wl3_netmsg_broadcast_to_clients((uint16_t)POS_SYNC_TYPE, wire, len, except) >= 0;
    return mode == 2 ? wl3_pos2_broadcast(wire, len, except) >= 0 : 0;
}
static int transmit(int to_server, const unsigned char *wire) {
    int mode = transport();
    if (!to_server) return broadcast(wire, POS_WIRE, NULL);
    if (mode == 3) return wl3_netmsg_send_to_server((uint16_t)POS_SYNC_TYPE, wire, POS_WIRE);
    return mode == 2 ? wl3_pos2_send_up(wire, POS_WIRE) : 0;
}
static void flush_delayed(DWORD now, int drop) {
    int i = 0, keep = 0;
    for (; i < delayed_count; ++i) {
        if (!drop && (int)(now - delayed[i].due) >= 0) (void)transmit(delayed[i].to_server, delayed[i].wire);
        else if (!drop) delayed[keep++] = delayed[i];
    }
    delayed_count = keep;
}
static void send_report(uint32_t net, int owner, pc_track *t, const float pos[3]) {
    unsigned char wire[POS_WIRE];
    int ok, queued = 0;
    if (!wl3_pos_encode(wire, net, owner, ++t->seq, pos, t->epoch, 0)) return;
    if (test_delay_ms && delayed_count < (int)WL3_COUNT(delayed)) {
        delayed[delayed_count].due = GetTickCount() + test_delay_ms;
        delayed[delayed_count].to_server = owner != 0;
        memcpy(delayed[delayed_count].wire, wire, POS_WIRE);
        ++delayed_count; ok = 1; queued = 1;
    } else ok = transmit(owner != 0, wire);
    memcpy(t->reported, pos, sizeof(t->reported));
    t->report_tick = GetTickCount(); t->reported_once = 1;
    ++reports_total;
    if (sends_logged < 8 || queued) { if (sends_logged < 8) ++sends_logged; wl3_log("pos_sync report net=%u owner=%d pos=(%.2f,%.2f,%.2f) seq=%u epoch=%u ok=%d%s", net, owner, (double)pos[0], (double)pos[1], (double)pos[2], t->seq, t->epoch, ok, queued ? " (test delay)" : ""); }
    else wl3_debug("pos_sync report net=%u owner=%d pos=(%.2f,%.2f,%.2f) seq=%u epoch=%u ok=%d", net, owner, (double)pos[0], (double)pos[1], (double)pos[2], t->seq, t->epoch, ok);
}
/* Host only: tell guests the current warp epoch of a PC (connection NULL = every guest after a warp, otherwise the
 * one guest whose report carried another epoch). */
static void send_notice(void *connection, uint32_t net, int owner, const pc_track *t, const float pos[3], unsigned flags) {
    unsigned char wire[POS_WIRE];
    if (!wl3_pos_encode(wire, net, owner, 0, pos, t->epoch, flags)) return;
    if (!connection) (void)broadcast(wire, POS_WIRE, NULL);
    else if (transport() == 3) (void)wl3_netmsg_send(connection, (uint16_t)POS_SYNC_TYPE, wire, POS_WIRE);
    else if (transport() == 2) (void)wl3_pos2_send_to(connection, wire, POS_WIRE);
}
static void note_drop(const char *why, uint32_t net, int owner, uint32_t epoch, const pc_track *t, int sender) {
    ++drops_total;
    if (drops_logged < 64) {
        ++drops_logged;
        wl3_log("pos_sync dropped %s report net=%u owner=%d epoch=%u current=%u pending=%d sender=%d local=%d total=%lu",
            why, net, owner, epoch, t->epoch, t->pending, sender, wl3_local_faction(), drops_total);
    } else wl3_debug("pos_sync dropped %s report net=%u epoch=%u current=%u", why, net, epoch, t->epoch);
}
static void apply_report(void *game, void *pc, uint32_t net, int owner, uint32_t epoch, const float target[3]) {
    pc_track *t = track_for(net, 0);
    float now[3], delta;
    bool combat;
    void *agent;
    sync_vec3 v;
    if (!pc || !t || !pc_position(pc, now)) return;
    if (!gameplay_since || GetTickCount() - gameplay_since < POS_SYNC_GRACE_MS || is_dead(pc, m_dead)) return;
    /* t64: the idle counters are from the last 250 ms tick; a copy that moved since then (e.g. a warp in between) is
     * not idle now. */
    if (test_epoch_check && dist3(now, t->last) > 0.25f) return;
    combat = get_in_combat(pc, m_combat);
    delta = dist3(now, target);
    if (!wl3_pos_should_correct(t->idle, combat, delta)) return;
    agent = WL3_FIELD(void *, pc, 0x98); /* Mob.navMeshAgent (MobNetworkNavMeshAgent) */
    if (!agent) return;
    v.x = target[0]; v.y = target[1]; v.z = target[2];
    warp(agent, v, m_warp);
    memcpy(t->last, target, sizeof(t->last));
    memcpy(t->anchor, target, sizeof(t->anchor));
    ++corrections_total;
    if (corrections_logged < 400) {
        ++corrections_logged;
        wl3_log("pos_sync corrected net=%u owner=%d local=%d from=(%.2f,%.2f,%.2f) to=(%.2f,%.2f,%.2f) delta=%.2f idle=%d total=%lu epoch=%u",
            net, owner, wl3_local_faction(), (double)now[0], (double)now[1], (double)now[2], (double)target[0], (double)target[1], (double)target[2],
            (double)delta, t->idle, corrections_total, epoch);
    }
    (void)game;
}
/* sender: authenticated sender faction (3P netmsg identity; 2P: the host's remote connection is the guest, 1, and a
 * guest only accepts its upstream connection, 0). Returns 1 when the payload was a valid v2 frame. */
static int on_report(void *connection, const unsigned char *payload, size_t len, int sender) {
    uint32_t net, seq, epoch;
    int32_t owner;
    unsigned flags;
    float pos[3];
    int local, pc_faction, verdict;
    void *game, *pc;
    pc_track *t;
    DWORD now;
    if (!wl3_feature_active(&pos_sync)) return 0;
    if (!wl3_pos_decode(payload, len, &net, &owner, &seq, pos, &epoch, &flags)) { wl3_debug("pos_sync dropped malformed report len=%zu", len); return 0; }
    if (!in_gameplay(&game)) return 1;
    local = wl3_local_faction();
    pc = pc_by_net(game, net);
    if (!pc) return 1;
    pc_faction = WL3_FIELD(int, pc, WL3_MOB_FACTION);
    t = track_for(net, 1);
    now = GetTickCount();
    if (local == 0) {
        /* host: authenticate, check the warp epoch, apply to its own simulation, relay to the other guest */
        if (flags || !wl3_pos_relay_ok(sender, owner, pc_faction)) {
            wl3_log("pos_sync refused report net=%u owner=%d flags=%u from sender faction %d", net, owner, flags, sender);
            return 1;
        }
        if (test_epoch_check && !wl3_pos_host_epoch_ok(epoch, t->epoch)) {
            note_drop("stale", net, owner, epoch, t, sender);
            if (wl3_pos_nack_due(!t->nacked_once, now - t->nack_tick)) {
                float here[3];
                if (!pc_position(pc, here)) memcpy(here, pos, sizeof(here));
                send_notice(connection, net, pc_faction, t, here, POS_FLAG_NOTICE | POS_FLAG_REPLY);
                t->nack_tick = now; t->nacked_once = 1;
            }
            return 1;
        }
        apply_report(game, pc, net, owner, epoch, pos);
        (void)broadcast(payload, len, connection); /* relay to the other guest (3P); none in 2P */
    } else {
        if (sender != 0 || pc_faction != owner) return 1;
        if (flags & POS_FLAG_NOTICE) {
            /* host notice: the host applied warp number <epoch> (broadcast), or answers a stale report (REPLY) */
            if (t->epoch != epoch) t->epoch_tick = now;
            t->epoch = epoch;
            if (!(flags & POS_FLAG_REPLY) && t->pending > 0) --t->pending;
            wl3_debug("pos_sync notice net=%u owner=%d epoch=%u reply=%d pending=%d", net, owner, epoch, (flags & POS_FLAG_REPLY) ? 1 : 0, t->pending);
            return 1;
        }
        if (owner == local) return 1;
        if (test_epoch_check) {
            verdict = wl3_pos_client_verdict(epoch, t->epoch, t->pending, now - t->pending_tick, now - t->epoch_tick);
            if (verdict) { note_drop(verdict == 1 ? "mid-warp" : "stale", net, owner, epoch, t, sender); return 1; }
            if (t->pending > 0) t->pending = 0; /* timed out: the host never confirmed that warp */
            if (epoch != t->epoch) { t->epoch = epoch; t->epoch_tick = now; } /* host-validated, adopt */
        }
        apply_report(game, pc, net, owner, epoch, pos);
    }
    (void)seq;
    return 1;
}
static void on_report3(void *connection, const unsigned char *payload, size_t len) {
    if (wl3_feature_active(&pos_sync_3p)) (void)on_report(connection, payload, len, wl3_netmsg_sender_faction(connection));
}
/* t64: called after Mob.OnWarpToLocation on every peer, for every mob; only PCs in Game.pcs are tracked. */
static void on_local_warp(void *mob) {
    void *game;
    uint32_t net;
    float pos[3];
    pc_track *t;
    int local, faction;
    DWORD now = GetTickCount();
    if (!mob || !transport() || !in_gameplay(&game) || !(net = get_netid(mob, m_netid)) || !pc_by_net(game, net) || !pc_position(mob, pos)) return;
    local = wl3_local_faction();
    if (!wl3_pos_player_faction(local)) return;
    faction = WL3_FIELD(int, mob, WL3_MOB_FACTION);
    t = track_for(net, 1);
    t->seen_tick = now;
    if (test_epoch_check) {
        /* reset idle tracking at the new spot: nothing is reported or corrected until it is idle again here */
        t->still = t->quiet = t->loiter = t->idle = 0;
        memcpy(t->last, pos, sizeof(t->last));
        memcpy(t->anchor, pos, sizeof(t->anchor));
        t->seen = 1;
    }
    if (local == 0) {
        ++t->epoch; t->epoch_tick = now;
        if (wl3_pos_player_faction(faction)) send_notice(NULL, net, faction, t, pos, POS_FLAG_NOTICE);
    } else {
        ++t->pending; t->pending_tick = now;
    }
    if (warps_logged < 64) {
        ++warps_logged;
        wl3_log("pos_sync warp net=%u owner=%d local=%d pos=(%.2f,%.2f,%.2f) epoch=%u pending=%d%s", net, faction, local,
            (double)pos[0], (double)pos[1], (double)pos[2], t->epoch, t->pending, local == 0 ? " notice sent" : "");
    } else wl3_debug("pos_sync warp net=%u epoch=%u pending=%d", net, t->epoch, t->pending);
}
static void tick(void) {
    void *game, *pcs;
    int i, n, local;
    DWORD now = GetTickCount();
    if (wl3_max_players() < 3) wl3_pos2_tick();
    if (delayed_count) flush_delayed(now, 0);
    if (now - last_tick < 250) return;
    last_tick = now;
    if (!transport() || !in_gameplay(&game)) { memset(tracks, 0, sizeof(tracks)); gameplay_since = 0; flush_delayed(now, 1); return; }
    if (!gameplay_since) gameplay_since = now ? now : 1;
    local = wl3_local_faction();
    if (!wl3_pos_player_faction(local)) return;
    pcs = wl3_ui_get(game, "pcs");
    n = pcs ? wl3_ui_count(pcs) : 0;
    for (i = 0; i < n && i < 16; ++i) {
        void *pc = wl3_ui_item(pcs, i);
        uint32_t net;
        int faction, moving;
        float pos[3];
        pc_track *t;
        if (!pc || !(net = get_netid(pc, m_netid)) || !pc_position(pc, pos)) continue;
        t = track_for(net, 1);
        faction = WL3_FIELD(int, pc, WL3_MOB_FACTION);
        /* Downed PCs and stalled walks keep a move action that never completes (some jitter in place): a PC that
         * stays within 0.75 u of one spot for 12 ticks (3 s) counts as idle whatever its AI queue says. */
        moving = has_move(pc) && !is_unconscious(pc, m_unconscious);
        if (!t->seen || dist3(pos, t->last) > 0.05f) t->still = t->quiet = 0;
        else { ++t->still; t->quiet = moving ? 0 : t->quiet + 1; }
        if (!t->seen || dist3(pos, t->anchor) > 0.75f) { memcpy(t->anchor, pos, sizeof(t->anchor)); t->loiter = 0; }
        else ++t->loiter;
        t->idle = t->loiter >= 12 && t->loiter > t->quiet ? t->loiter : t->quiet;
        memcpy(t->last, pos, sizeof(t->last));
        t->seen = 1; t->seen_tick = now;
        if (faction != local || now - gameplay_since < POS_SYNC_GRACE_MS || get_in_combat(pc, m_combat) || is_dead(pc, m_dead)) continue;
        if (test_epoch_check && !wl3_pos_owner_may_report(t->pending, now - t->pending_tick)) continue;
        if (t->pending > 0) t->pending = 0; /* timed out (or test switch off) */
        if (wl3_pos_should_report(t->idle, t->reported_once ? dist3(pos, t->reported) : 1e9f, now - t->report_tick, !t->reported_once))
            send_report(net, faction, t, pos);
    }
}
int wl3_pos_sync_test(int epoch_check, int delay_ms) {
    if (epoch_check >= 0) test_epoch_check = epoch_check != 0;
    if (delay_ms >= 0) test_delay_ms = delay_ms > 10000 ? 10000u : (unsigned)delay_ms;
    return (test_epoch_check ? 1 : 0) | (int)(test_delay_ms << 1);
}
int wl3_pos_sync_query(uint32_t net, wl3_pos_sync_info *out) {
    const pc_track *t = track_for(net, 0);
    if (!out) return 0;
    memset(out, 0, sizeof(*out));
    if (t) { out->tracked = 1; out->epoch = t->epoch; out->pending = t->pending; out->idle = t->idle; }
    out->corrections = corrections_total; out->drops = drops_total; out->reports = reports_total; out->transport = transport();
    return wl3_feature_active(&pos_sync);
}
static void tick_detour(void *self, const MethodInfo *method) {
    tick_original(self, method);
    if (wl3_feature_active(&pos_sync)) tick();
}
static wl3_pos_sync_warp_observer warp_observer;
void wl3_pos_sync_set_warp_observer(wl3_pos_sync_warp_observer observer) { warp_observer = observer; }
static void warp_event_detour(void *self, void *event_info, const MethodInfo *method) {
    warp_event_original(self, event_info, method);
    if (wl3_feature_active(&pos_sync)) on_local_warp(self);
    if (warp_observer && wl3_feature_active(&pos_sync)) warp_observer(self);
}
/* RVA 0xECF9E0 UpdateCache$$LateUpdate (hookgen; no other callers, Unity message). Stolen 6 bytes:
 * ECF9E0 40 53 push rbx | ECF9E2 48 83 ec 30 sub rsp,0x30 ; verified through ECF9F0 (cmp byte [rip+..],0 ; jne +0x12 ; mov ecx,..) */
static const unsigned char tick_expected[] = {0x40,0x53,0x48,0x83,0xec,0x30,0x80,0x3d,0xc1,0x39,0xd1,0x02,0x00,0x75,0x12,0x8b};
static const unsigned char tick_mask[] = {1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1};
/* t64: RVA 0x82B7A0 Mob$$OnWarpToLocation(GlobalEventInfo_MobWarpToLocation) (virtual slot 72, a GlobalEvent handler;
 * only direct reference: Car$$OnWarpToLocation tail-jumps here at 0xBF38F2). re/out/t64_warp1.c: Warp + rotation +
 * (out of combat) CommandMove to the destination. Stolen 10 bytes, no relative operands:
 * 82B7A0 48 89 5c 24 08 mov [rsp+8],rbx | 82B7A5 57 push rdi | 82B7A6 48 83 ec 70 sub rsp,0x70;
 * guard continues 80 3d 9d b6 35 03 00 cmp byte [rip+0x335b69d],0 | 48 8b fa mov rdi,rdx | 48 8b d9 mov rbx,rcx | 75 jne */
static const unsigned char warp_event_expected[] = {0x48,0x89,0x5c,0x24,0x08,0x57,0x48,0x83,0xec,0x70,0x80,0x3d,0x9d,0xb6,0x35,0x03,0x00,0x48,0x8b,0xfa,0x48,0x8b,0xd9,0x75};
static const wl3_hook hooks[] = {
    {{"UpdateCache$$LateUpdate", 0xECF9E0, tick_expected, tick_mask, sizeof(tick_expected), NULL, 0}, 6, (void *)tick_detour, &tick_original},
    {{"Mob$$OnWarpToLocation", 0x82B7A0, warp_event_expected, NULL, sizeof(warp_event_expected), NULL, 0}, 10, (void *)warp_event_detour, &warp_event_original}
};
static const wl3_offset_check offsets[] = {
    {"", "Mob", "faction", WL3_MOB_FACTION},
    {"", "Mob", "navMeshAgent", 0x98}
};
#define RESOLVE(var, fn_type, method_var, klass, name, argc) \
    do { method_var = wl3_method(klass, name, argc); var = (fn_type)wl3_method_pointer(method_var); if (!var) { wl3_log("pos_sync missing %s", name); return 0; } } while (0)
static int sync_post(void) {
    Il2CppClass *component = wl3_class("UnityEngine", "Component"), *transform = wl3_class("UnityEngine", "Transform");
    Il2CppClass *mob = wl3_class("", "Mob"), *game = wl3_class("", "Game"), *behaviour = wl3_class("UnityEngine.Networking", "NetworkBehaviour");
    Il2CppClass *agent = wl3_class("", "MobNetworkNavMeshAgent");
    const MethodInfo *on_warp;
    if (!component || !transform || !mob || !game || !behaviour || !agent) return 0;
    RESOLVE(get_transform, object_fn, m_transform, component, "get_transform", 0);
    RESOLVE(get_position, position_fn, m_position, transform, "get_position", 0);
    RESOLVE(get_in_combat, bool_fn, m_combat, mob, "get_isInCombat", 0);
    RESOLVE(is_dead, bool_fn, m_dead, mob, "IsDead", 0);
    RESOLVE(is_unconscious, bool_fn, m_unconscious, mob, "IsUnconscious", 0);
    RESOLVE(in_world_map, bool_fn, m_world, game, "IsInWorldMap", 0);
    RESOLVE(get_state, int_fn, m_state, game, "get_state", 0);
    RESOLVE(get_netid, netid_fn, m_netid, behaviour, "get_netId", 0);
    RESOLVE(warp, warp_fn, m_warp, agent, "Warp", 1);
    /* Exact code addresses from dump.cs: Mob.get_isInCombat 0x836F30, IsDead 0x826CA0, IsUnconscious 0x829500,
     * MobNetworkNavMeshAgent.Warp 0x1039BF0 (re/out/t25_warp.c: ResetPath + NavMeshAgent.Warp, local only),
     * Mob.OnWarpToLocation 0x82B7A0 (the hooked method must be the one the metadata names). */
    on_warp = wl3_method(mob, "OnWarpToLocation", 1);
    if (get_in_combat != (bool_fn)wl3_rva(0x836F30) || is_dead != (bool_fn)wl3_rva(0x826CA0) ||
        is_unconscious != (bool_fn)wl3_rva(0x829500) || warp != (warp_fn)wl3_rva(0x1039BF0) ||
        !on_warp || wl3_method_pointer(on_warp) != wl3_rva(0x82B7A0)) {
        wl3_log("pos_sync method address check FAIL"); return 0;
    }
    if (wl3_max_players() < 3 && !wl3_pos2_init(on_report)) {
        wl3_log("pos_sync: 2P public UNET transport unavailable; pos_sync stays off in this MaxPlayers=2 session");
        return 1; /* hooks stay inert: transport() is 0 */
    }
    wl3_log("pos_sync ready: owner-authoritative idle PC position reconciliation (0x7EA4 v2 with warp epochs, 250 ms tick, warp > 1.5 u; %s)",
        wl3_max_players() >= 3 ? "3P netmsg via pos_sync_3p" : "2P public UNET, only after mod_options proves the peer modded");
    return 1;
}
static const char *const deps[] = {"ui_api"};
static wl3_feature pos_sync = {"pos_sync", 0, NULL, 0, hooks, WL3_COUNT(hooks), offsets, WL3_COUNT(offsets), sync_post, deps, WL3_COUNT(deps), 0, 0};
WL3_REGISTER(pos_sync);
/* MaxPlayers=3 transport: 0x7EA4 over netmsg.h (authenticated sender faction, host relay). */
static int sync_post_3p(void) { return wl3_netmsg_register((uint16_t)POS_SYNC_TYPE, on_report3, WL3_NETMSG_BOTH); }
static const char *const deps_3p[] = {"pos_sync", "netmsg_core"};
static wl3_feature pos_sync_3p = {"pos_sync_3p", WL3_REQUIRES_3P, NULL, 0, NULL, 0, NULL, 0, sync_post_3p, deps_3p, WL3_COUNT(deps_3p), 0, 0};
WL3_REGISTER(pos_sync_3p);

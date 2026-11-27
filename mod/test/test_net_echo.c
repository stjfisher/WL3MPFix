/* t25-pos-desync: pure logic of the guest-to-guest RpcMove/RpcClearAI echo fix (net_echo_logic.c). */
#include <stdio.h>
#include <stdint.h>
#include <string.h>
#include "../src/features/net_echo_logic.c"
#include "../src/features/pos_sync_logic.c"
#include "../src/features/move_progress_logic.c"
#include <math.h>
static int failures;
#define CHECK(expr) do { if(!(expr)) { printf("FAIL net_echo %s line %d\n",#expr,__LINE__); ++failures; } } while(0)

/* move_progress: frame-by-frame model of one walk along a line of `length` units with the three vanilla IsComplete
 * rules (1) remaining < 0.05, (2) speed < 0.1, (3) t - seriouslyStuckTimer > 20 && speed^2 < 0.1, and, with fix=1,
 * move_progress's track/hold in front of them exactly as complete_detour orders it. speed_at(x, t) gives the signed
 * speed (negative = moving back). Returns the end time; *where = position reached; *rule = 1/2/3, 0 = timeout. */
typedef float (*speed_fn)(float x, float t);
static float g_dip_at, g_dip_len, g_dip_speed, g_speed;
static float sp_patch(float x, float t) { (void)t; return (x >= g_dip_at && x < g_dip_at + g_dip_len) ? g_dip_speed : g_speed; }
static int g_reached, g_frame;
/* walks to 5 u, then jitters in place: +-0.3 u/s alternating every frame, no net drift at any frame rate */
static float sp_jitter(float x, float t) { (void)t; if (!g_reached && x < 5.0f) return g_speed; g_reached = 1; return (g_frame++ & 1) ? -0.3f : 0.3f; }
/* a queue/jam behind other PCs: g_jam_speed for g_jam_len s starting at t = 6 s (time-based, so every frame rate
 * samples it) */
static float g_jam_len = 0.4f, g_jam_speed = 0.05f;
static float sp_queue(float x, float t) { (void)x; return (t >= 6.0f && t < 6.0f + g_jam_len) ? g_jam_speed : g_speed; }
static float simulate(int fix, float length, speed_fn speed_at, float fps, float *where, int *rule) {
    wl3_move_progress s; float t = 0, timer = 0, x = 0, dt = 1.0f / fps; /* Activate at t=0: seriouslyStuckTimer = 0 */
    memset(&s, 0, sizeof(s));
    while (t < 600) {
        float v = speed_at(x, t), speed = fabsf(v), rem = length - x;
        int moved;
        if (fix) {
            if (wl3_move_progress_track(&s, timer, x, 0.0f, rem, t, &moved)) timer = t;
            if (wl3_move_progress_hold(&s, speed, rem, 0.05f, rem, t)) goto advance;
        }
        if (rem < 0.05f) { *where = x; *rule = 1; return t; }
        if (speed < 0.1f) { *where = x; *rule = 2; return t; }
        if (t - timer > 20.0f && speed * speed < 0.1f) { *where = x; *rule = 3; return t; }
    advance:
        x += v * dt; if (x > length) x = length; t += dt;
    }
    *where = x; *rule = 0; return t;
}
static float walk_patch(int fix, float length, float speed, float dip_at, float dip_len, float dip_speed, float fps, float *where, int *rule) {
    g_speed = speed; g_dip_at = dip_at; g_dip_len = dip_len; g_dip_speed = dip_speed;
    return simulate(fix, length, sp_patch, fps, where, rule);
}

/* UNET WritePackedUInt32 (inverse of ReadPackedUInt32 in re/out/t25_reader.c). */
static size_t pack(uint32_t v, unsigned char *out) {
    if (v <= 240) { out[0] = (unsigned char)v; return 1; }
    if (v <= 2287) { out[0] = (unsigned char)((v - 240) / 256 + 241); out[1] = (unsigned char)((v - 240) % 256); return 2; }
    if (v <= 67823) { out[0] = 249; out[1] = (unsigned char)((v - 2288) / 256); out[2] = (unsigned char)((v - 2288) % 256); return 3; }
    if (v <= 16777215) { out[0] = 250; out[1] = (unsigned char)v; out[2] = (unsigned char)(v >> 8); out[3] = (unsigned char)(v >> 16); return 4; }
    out[0] = 251; out[1] = (unsigned char)v; out[2] = (unsigned char)(v >> 8); out[3] = (unsigned char)(v >> 16); out[4] = (unsigned char)(v >> 24); return 5;
}

/* t64 race model for pos_sync warp epochs (see main). Positions: 0 = before the teleport, 1 = after. Returns the number
 * of snap-backs (a peer that had applied the teleport set back to 0 by a report); *final_ok = every copy ends at 1. */
#define RS_CH 4 /* 0 H->A, 1 H->B, 2 A->H, 3 H->H (host local client) */
typedef struct { unsigned at; int kind, pos, flags; uint32_t epoch; } rs_msg; /* kind 1 warp, 2 notice, 3 report */
typedef struct { rs_msg q[64]; int head, tail; } rs_chan;
typedef struct { int pos, applied, pending; uint32_t epoch; unsigned pending_t, epoch_t; } rs_peer;
static void rs_push(rs_chan *c, unsigned at, int kind, int pos, uint32_t epoch, int flags) {
    rs_msg *m;
    if (c->tail - c->head >= 64) { printf("FAIL net_echo race model queue overflow\n"); ++failures; return; }
    m = &c->q[c->tail++ % 64]; m->at = at; m->kind = kind; m->pos = pos; m->epoch = epoch; m->flags = flags;
}
static int race_sim(int logic, int host_owned, unsigned lag_a, unsigned lag_b, unsigned host_delay, unsigned phase, int *final_ok) {
    static rs_chan ch[RS_CH];
    rs_peer peer[3]; /* 0 host, 1 guest A, 2 guest B */
    unsigned lat[RS_CH], t, t0 = 5000, end = 5000 + 3 * 1500 + 9000, last_report, changed_at = 0, nack_t = 0;
    uint32_t host_epoch = 0;
    int i, snaps = 0, owner = host_owned ? 0 : 1, reported_pos = 0, nacked = 0;
    memset(ch, 0, sizeof(ch)); memset(peer, 0, sizeof(peer));
    lat[0] = lag_a; lat[1] = lag_b; lat[2] = lag_a; lat[3] = host_delay;
    last_report = 2000 + phase - 3000;
    for (t = 2000; t < end; ++t) {
        if (t == t0) { /* host NetworkServer.SendToAll(MobWarpToLocation): remote connections, plus the local client queue */
            rs_push(&ch[0], t + lat[0], 1, 1, 0, 0); rs_push(&ch[1], t + lat[1], 1, 1, 0, 0); rs_push(&ch[3], t + lat[3], 1, 1, 0, 0);
        }
        /* host: server receive (A->H) first, then its local client (H->H) */
        while (ch[2].head < ch[2].tail && ch[2].q[ch[2].head % 64].at <= t) {
            rs_msg m = ch[2].q[ch[2].head++ % 64];
            if (logic && !wl3_pos_host_epoch_ok(m.epoch, host_epoch)) {
                if (wl3_pos_nack_due(!nacked, t - nack_t)) { rs_push(&ch[0], t + lat[0], 2, peer[0].pos, host_epoch, 3); nack_t = t; nacked = 1; }
                continue;
            }
            if (peer[0].applied && m.pos == 0 && peer[0].pos == 1) ++snaps;
            peer[0].pos = m.pos;
            rs_push(&ch[1], t + lat[1], 3, m.pos, m.epoch, 0);
        }
        while (ch[3].head < ch[3].tail && ch[3].q[ch[3].head % 64].at <= t) {
            ch[3].head++;
            peer[0].pos = 1; peer[0].applied = 1; ++host_epoch; /* Mob.OnWarpToLocation hook on the host */
            rs_push(&ch[0], t + lat[0], 2, 1, host_epoch, 1); rs_push(&ch[1], t + lat[1], 2, 1, host_epoch, 1);
            if (owner == 0) changed_at = t;
        }
        for (i = 1; i <= 2; ++i) { /* guests */
            rs_chan *c = &ch[i - 1];
            rs_peer *g = &peer[i];
            while (c->head < c->tail && c->q[c->head % 64].at <= t) {
                rs_msg m = c->q[c->head++ % 64];
                if (m.kind == 1) { g->pos = 1; g->applied = 1; ++g->pending; g->pending_t = t; if (owner == i) changed_at = t; }
                else if (m.kind == 2) { if (g->epoch != m.epoch) g->epoch_t = t; g->epoch = m.epoch; if (!(m.flags & 2) && g->pending > 0) --g->pending; }
                else if (owner != i) {
                    if (logic) {
                        if (wl3_pos_client_verdict(m.epoch, g->epoch, g->pending, t - g->pending_t, t - g->epoch_t)) continue;
                        g->pending = 0;
                        if (m.epoch != g->epoch) { g->epoch = m.epoch; g->epoch_t = t; }
                    }
                    if (g->applied && m.pos == 0 && g->pos == 1) ++snaps;
                    g->pos = m.pos;
                }
            }
        }
        /* owner tick every 250 ms: report on change (500 ms after it, >= 1 s since the last report) or a 3 s heartbeat */
        if ((t - 2000) % 250 == phase % 250) {
            rs_peer *o = &peer[owner];
            int changed = o->pos != reported_pos && t - changed_at >= 500;
            if (changed ? t - last_report >= 1000 : t - last_report >= 3000) {
                if (owner != 0 && logic && !wl3_pos_owner_may_report(o->pending, t - o->pending_t)) continue;
                if (owner != 0) o->pending = 0;
                if (owner == 0) { rs_push(&ch[0], t + lat[0], 3, o->pos, host_epoch, 0); rs_push(&ch[1], t + lat[1], 3, o->pos, host_epoch, 0); }
                else rs_push(&ch[2], t + lat[2], 3, o->pos, o->epoch, 0);
                last_report = t; reported_pos = o->pos;
            }
        }
    }
    *final_ok = peer[0].pos == 1 && peer[1].pos == 1 && peer[2].pos == 1;
    return snaps;
}

int main(void) {
    unsigned char buf[32];
    static const uint32_t ids[] = {0, 1, 129, 240, 241, 2287, 2288, 67823, 67824, 16777215, 16777216, 0xFFFFFFFFu};
    size_t i, n;
    int server, from, local, auth, inst;

    /* Packed length table, every first byte. */
    for (i = 0; i < 256; ++i) {
        int want = i <= 0xF0 ? 1 : i <= 0xF8 ? 2 : i == 0xF9 ? 3 : i == 0xFA ? 4 : 5;
        CHECK(wl3_echo_packed_len((unsigned char)i) == want);
    }
    /* RpcClearAI layout: [header..][packed netId][fromServer][...]; locate the bool for every packed size. */
    for (i = 0; i < sizeof(ids) / sizeof(ids[0]); ++i) {
        memset(buf, 0xEE, sizeof(buf));
        buf[0] = 0x55; buf[1] = 0x66; /* bytes before m_Pos are ignored */
        n = pack(ids[i], buf + 2);
        buf[2 + n] = 0;
        CHECK(wl3_echo_flag_index(buf, 2 + n + 1, 2, 1) == (long)(2 + n));
        buf[2 + n] = 1;
        CHECK(wl3_echo_flag_index(buf, 2 + n + 1, 2, 1) == (long)(2 + n));
        CHECK(wl3_echo_flag_index(buf, 2 + n, 2, 1) == -1); /* truncated before the bool */
        buf[2 + n] = 2;
        CHECK(wl3_echo_flag_index(buf, 2 + n + 1, 2, 1) == -1); /* non-canonical bool: leave alone */
    }
    /* RpcMove layout: the bool is the first argument at m_Pos. */
    buf[0] = 0; CHECK(wl3_echo_flag_index(buf, 1, 0, 0) == 0);
    buf[0] = 1; CHECK(wl3_echo_flag_index(buf, 1, 0, 0) == 0);
    buf[0] = 7; CHECK(wl3_echo_flag_index(buf, 1, 0, 0) == -1);
    CHECK(wl3_echo_flag_index(buf, 1, 1, 0) == -1);
    CHECK(wl3_echo_flag_index(NULL, 4, 0, 0) == -1);

    /* Promotion truth table: only a non-server peer, fromServer=false, foreign input object. */
    for (server = 0; server < 2; ++server) for (from = 0; from < 2; ++from) for (local = 0; local < 2; ++local)
    for (auth = 0; auth < 2; ++auth) for (inst = 0; inst < 2; ++inst) {
        int want = !server && !from && !local && !auth && !inst;
        CHECK(wl3_echo_promote(server, from, local, auth, inst) == want);
    }
    /* Scenario table (vanilla rule: skip when isServer == fromServer; promotion sets fromServer=1). */
    {
        struct { const char *who; int server, from, own, applied_vanilla, applied_fixed; } rows[] = {
            {"host receives host echo", 1, 1, 1, 0, 0},
            {"host receives guest A move", 1, 0, 0, 1, 1},
            {"guest A receives own echo", 0, 0, 1, 0, 0},
            {"guest A receives host move", 0, 1, 0, 1, 1},
            {"guest B receives guest A move", 0, 0, 0, 0, 1}, /* the field-test bug */
            {"guest A receives guest B move", 0, 0, 0, 0, 1},
        };
        for (i = 0; i < sizeof(rows) / sizeof(rows[0]); ++i) {
            int promoted = wl3_echo_promote(rows[i].server, rows[i].from, rows[i].own, 0, 0);
            int effective_from = promoted ? 1 : rows[i].from;
            int vanilla = rows[i].server != rows[i].from;
            int fixed = rows[i].server != effective_from;
            CHECK(vanilla == rows[i].applied_vanilla);
            if (fixed != rows[i].applied_fixed) printf("FAIL net_echo scenario %s\n", rows[i].who), ++failures;
        }
    }
    puts("PASS net_echo packed netId skipping (all 256 lead bytes, 12 ids), canonical bool guard, promotion truth table, 2P/3P scenarios");

    /* pos_sync wire round trip and validation (t64: version 2, 32 bytes, epoch + flags). */
    {
        unsigned char wire[32], bad[32];
        float p[3] = {-19.2f, 32.16f, 68.53f}, q[3];
        uint32_t net, seq, epoch; int32_t owner; unsigned flags;
        CHECK(wl3_pos_encode(wire, 177, 1, 42, p, 9, 0) == 32);
        CHECK(wire[0] == 'P' && wire[1] == 2 && wire[2] == 0 && wire[4] == 177 && wire[8] == 1 && wire[12] == 42 && wire[28] == 9);
        CHECK(wl3_pos_decode(wire, 32, &net, &owner, &seq, q, &epoch, &flags) && net == 177 && owner == 1 && seq == 42 && epoch == 9 && flags == 0 &&
              q[0] == p[0] && q[1] == p[1] && q[2] == p[2]);
        CHECK(wl3_pos_encode(wire, 178, 232, 7, p, 0xFFFFFFFEu, 1) == 32 && wl3_pos_decode(wire, 32, &net, &owner, &seq, q, &epoch, &flags) &&
              owner == 232 && epoch == 0xFFFFFFFEu && flags == 1);
        CHECK(wl3_pos_encode(wire, 178, 0, 0, p, 3, 3) == 32 && wl3_pos_decode(wire, 32, &net, &owner, &seq, q, &epoch, &flags) && flags == 3);
        CHECK(!wl3_pos_encode(wire, 178, 0, 0, p, 3, 4));                      /* unknown flag */
        CHECK(!wl3_pos_decode(wire, 31, &net, &owner, &seq, q, &epoch, &flags));
        CHECK(!wl3_pos_decode(wire, 28, &net, &owner, &seq, q, &epoch, &flags)); /* rc13 length */
        memcpy(bad, wire, 32); bad[1] = 1; CHECK(!wl3_pos_decode(bad, 32, &net, &owner, &seq, q, &epoch, &flags)); /* rc13 version */
        memcpy(bad, wire, 32); bad[2] = 4; CHECK(!wl3_pos_decode(bad, 32, &net, &owner, &seq, q, &epoch, &flags));
        memcpy(bad, wire, 32); bad[3] = 1; CHECK(!wl3_pos_decode(bad, 32, &net, &owner, &seq, q, &epoch, &flags));
        memcpy(bad, wire, 32); bad[0] = 'Q'; CHECK(!wl3_pos_decode(bad, 32, &net, &owner, &seq, q, &epoch, &flags));
        memcpy(bad, wire, 32); bad[8] = 2; CHECK(!wl3_pos_decode(bad, 32, &net, &owner, &seq, q, &epoch, &flags)); /* NPC faction */
        memcpy(bad, wire, 32); bad[4] = bad[5] = bad[6] = bad[7] = 0; CHECK(!wl3_pos_decode(bad, 32, &net, &owner, &seq, q, &epoch, &flags));
        memcpy(bad, wire, 32); bad[16] = 0; bad[17] = 0; bad[18] = 0xC0; bad[19] = 0x7F; CHECK(!wl3_pos_decode(bad, 32, &net, &owner, &seq, q, &epoch, &flags)); /* NaN */
        p[0] = INFINITY; CHECK(!wl3_pos_encode(wire, 1, 0, 1, p, 0, 0)); p[0] = 1;
        CHECK(!wl3_pos_encode(wire, 0, 0, 1, p, 0, 0));
        CHECK(!wl3_pos_encode(wire, 5, 3, 1, p, 0, 0));
    }
    /* Owner report cadence. */
    CHECK(!wl3_pos_should_report(1, 10.0f, 10000u, 1));
    CHECK(wl3_pos_should_report(2, 0.0f, 0u, 1));
    CHECK(!wl3_pos_should_report(2, 0.3f, 100u, 0));   /* rate limit: moved, but < 1 s since last report */
    CHECK(wl3_pos_should_report(2, 0.3f, 1000u, 0));
    CHECK(!wl3_pos_should_report(5, 0.2f, 2999u, 0));
    CHECK(wl3_pos_should_report(5, 0.0f, 3000u, 0));
    /* Receiver correction rule. */
    CHECK(!wl3_pos_should_correct(2, 0, 20.0f));
    CHECK(!wl3_pos_should_correct(3, 1, 20.0f));
    CHECK(!wl3_pos_should_correct(3, 0, 1.5f));
    CHECK(wl3_pos_should_correct(3, 0, 1.51f));
    CHECK(wl3_pos_should_correct(9, 0, 49.0f));
    CHECK(!wl3_pos_should_correct(9, 0, NAN));
    /* Host relay authorisation: only the authenticated owner may report its own PC. */
    CHECK(wl3_pos_relay_ok(1, 1, 1));
    CHECK(wl3_pos_relay_ok(232, 232, 232));
    CHECK(!wl3_pos_relay_ok(232, 1, 1));   /* B reporting A's PC */
    CHECK(!wl3_pos_relay_ok(1, 1, 232));   /* A claiming B's PC */
    CHECK(!wl3_pos_relay_ok(-1, 1, 1));    /* unassigned connection */
    CHECK(!wl3_pos_relay_ok(0, 0, 0));     /* host never reports through a client connection */
    /* t64 epoch rules. */
    CHECK(wl3_pos_host_epoch_ok(4, 4) && !wl3_pos_host_epoch_ok(3, 4) && !wl3_pos_host_epoch_ok(5, 4));
    CHECK(wl3_pos_nack_due(1, 0) && !wl3_pos_nack_due(0, 999) && wl3_pos_nack_due(0, 1000));
    CHECK(wl3_pos_client_verdict(4, 4, 0, 0, 0) == WL3_POS_ACCEPT);
    CHECK(wl3_pos_client_verdict(5, 4, 0, 0, 0) == WL3_POS_ACCEPT);          /* missed notice: host-validated, adopt */
    CHECK(wl3_pos_client_verdict(4, 4, 1, 3999, 0) == WL3_POS_DROP_PENDING); /* between local warp and host notice */
    CHECK(wl3_pos_client_verdict(5, 4, 1, 10, 0) == WL3_POS_DROP_PENDING);
    CHECK(wl3_pos_client_verdict(4, 4, 1, 4000, 0) == WL3_POS_ACCEPT);       /* notice never came: 4 s cap */
    CHECK(wl3_pos_client_verdict(3, 4, 0, 0, 9999) == WL3_POS_DROP_STALE);
    CHECK(wl3_pos_client_verdict(3, 4, 0, 0, 10000) == WL3_POS_ACCEPT);      /* diverged counters cannot block for ever */
    CHECK(!wl3_pos_owner_may_report(1, 3999) && wl3_pos_owner_may_report(1, 4000) && wl3_pos_owner_may_report(0, 0));
    /* t64 follow-up: transport gate. 2P sends only to a peer that proved the mod; a vanilla 2P peer gets nothing. */
    CHECK(wl3_pos_transport_mode(3, 1, 0) == 3 && wl3_pos_transport_mode(3, 0, 1) == 0);
    CHECK(wl3_pos_transport_mode(2, 0, 1) == 2 && wl3_pos_transport_mode(2, 1, 0) == 0 && wl3_pos_transport_mode(2, 0, 0) == 0);
    CHECK(wl3_pos_transport_mode(1, 1, 1) == 0 && wl3_pos_transport_mode(0, 0, 1) == 0);
    puts("PASS pos_sync wire v2 encode/decode/validation, report cadence, correction threshold, relay authorisation, epoch rules, transport gate");
    /* t64 race model: host H, guest A, guest B; FIFO reliable channels with fixed latency; host applies its own
     * broadcast one frame later and processes server receive first (t18 ordering); owner reports at 250 ms ticks
     * (change after 500 ms idle, 3 s heartbeat); receivers apply every accepted report (worst case: always idle). */
    {
        static const unsigned lat[] = {0, 1, 7, 33, 120, 400, 1500}, hdelay[] = {1, 16, 33};
        unsigned li, lj, di, phase, snaps_on = 0, wrong_on = 0, snaps_off = 0, cases = 0;
        int host_owned;
        for (host_owned = 0; host_owned < 2; ++host_owned)
            for (li = 0; li < sizeof(lat) / sizeof(lat[0]); ++li)
                for (lj = 0; lj < sizeof(lat) / sizeof(lat[0]); ++lj)
                    for (di = 0; di < sizeof(hdelay) / sizeof(hdelay[0]); ++di)
                        for (phase = 0; phase < 3000; phase += 23) {
                            int final_ok;
                            snaps_on += (unsigned)race_sim(1, host_owned, lat[li], lat[lj], hdelay[di], phase, &final_ok);
                            wrong_on += !final_ok;
                            snaps_off += (unsigned)race_sim(0, host_owned, lat[li], lat[lj], hdelay[di], phase, &final_ok);
                            ++cases;
                        }
        CHECK(snaps_on == 0 && wrong_on == 0);
        CHECK(snaps_off > 0);
        {   /* the t57 shape: local instances (1 ms), A's heartbeat lands just before the warp reaches A */
            int ok_on, ok_off, worst_off = 0;
            for (phase = 2900; phase < 3000; ++phase) {
                CHECK(race_sim(1, 0, 1, 1, 16, phase, &ok_on) == 0 && ok_on);
                worst_off += race_sim(0, 0, 1, 1, 16, phase, &ok_off);
            }
            CHECK(worst_off > 0);
        }
        printf("PASS pos_sync race model: %u cases, epoch rules 0 snap-backs / 0 wrong final positions; rc13 rules %u snap-backs\n", cases, snaps_off);
    }
    /* move_progress step rule. */
    {
        wl3_move_progress st; memset(&st, 0, sizeof(st));
        CHECK(!wl3_move_progress_step(&st, 5.0f, 30.0f, 5.1f) && st.valid && st.best == 30.0f && st.stamp == 5.0f); /* first sight */
        CHECK(!wl3_move_progress_step(&st, 5.0f, 29.6f, 6.0f));                       /* < 0.5 u better: no reset */
        CHECK(wl3_move_progress_step(&st, 5.0f, 29.5f, 6.2f) && st.stamp == 6.2f && st.best == 29.5f);
        CHECK(!wl3_move_progress_step(&st, 5.0f, 10.0f, 7.0f) && st.stamp == 5.0f);   /* timer 5.0 != stamp 6.2: new activation */
        CHECK(!wl3_move_progress_step(&st, 5.0f, 31.0f, 8.0f));                       /* moving away is not progress */
        CHECK(!wl3_move_progress_step(&st, 5.0f, NAN, 8.0f) && !wl3_move_progress_step(&st, -1.0f, 1.0f, 8.0f));
        CHECK(!wl3_move_progress_step(&st, 5.0f, 1.0f, INFINITY) && !wl3_move_progress_step(NULL, 5.0f, 1.0f, 8.0f));
        CHECK(wl3_move_progress_applies(1, 0, 0, 1, 1, 0));
        CHECK(!wl3_move_progress_applies(0, 0, 0, 1, 1, 0) && !wl3_move_progress_applies(1, 1, 0, 1, 1, 0));
        CHECK(!wl3_move_progress_applies(1, 0, 1, 1, 1, 0) && !wl3_move_progress_applies(1, 0, 0, 0, 1, 0));
        CHECK(!wl3_move_progress_applies(1, 0, 0, 1, 0, 0) && !wl3_move_progress_applies(1, 0, 0, 1, 1, 1));
    }
    /* move_progress rule (2) hold: anchor and window. */
    {
        wl3_move_progress st; int moved;
        memset(&st, 0, sizeof(st));
        CHECK(!wl3_move_progress_track(&st, 1.0f, 0.0f, 0.0f, 10.0f, 1.0f, &moved) && !moved && st.settled_since == 1.0f);
        CHECK(!wl3_move_progress_track(&st, 1.0f, 0.2f, 0.0f, 9.8f, 1.2f, &moved) && !moved && st.settled_since == 1.0f); /* < 0.25 u */
        CHECK(wl3_move_progress_track(&st, 1.0f, 0.5f, 0.0f, 9.5f, 1.4f, &moved) && moved && st.settled_since == 1.4f);  /* moved + progress */
        CHECK(wl3_move_progress_hold(&st, 0.05f, 9.5f, 0.05f, 9.5f, 1.4f + WL3_MOVE_STOP_WINDOW - 0.1f)); /* at rest for less than the window: hold */
        CHECK(!wl3_move_progress_hold(&st, 0.05f, 9.5f, 0.05f, 9.5f, 1.4f + WL3_MOVE_STOP_WINDOW)); /* a full window at rest: vanilla rule (2) may stop it */
        CHECK(!wl3_move_progress_hold(&st, 0.10f, 9.5f, 0.05f, 9.5f, 2.0f));     /* not under rule (2)'s speed */
        CHECK(!wl3_move_progress_hold(&st, 0.05f, 0.04f, 0.05f, 9.5f, 2.0f));    /* within closeEnough: rule (1) must fire */
        CHECK(wl3_move_progress_hold(&st, 0.05f, INFINITY, 0.05f, 9.5f, 2.0f));  /* long path: remainingDistance is inf */
        CHECK(!wl3_move_progress_hold(&st, NAN, 9.5f, 0.05f, 9.5f, 2.0f) && !wl3_move_progress_hold(NULL, 0.0f, 9.5f, 0.05f, 9.5f, 2.0f));
        CHECK(!wl3_move_progress_hold(&st, 0.05f, 1.9f, 0.05f, 1.9f, 2.0f) && wl3_move_progress_hold(&st, 0.05f, 1.9f, 0.05f, 2.0f, 2.0f)); /* near the destination: vanilla */
        CHECK(!wl3_move_progress_hold(&st, 0.05f, 9.5f, 0.05f, NAN, 2.0f));
        {   /* last progress (stamp 1.4) more than 20 s ago: never held, even if it moved recently */
            wl3_move_progress old = st; old.settled_since = 21.0f;
            CHECK(wl3_move_progress_hold(&old, 0.05f, 9.5f, 0.05f, 9.5f, 21.3f) && !wl3_move_progress_hold(&old, 0.05f, 9.5f, 0.05f, 9.5f, 21.5f));
        }
        CHECK(!wl3_move_progress_track(&st, 7.0f, 3.0f, 0.0f, 9.0f, 7.5f, &moved) && st.settled_since == 7.5f); /* new activation resets the anchor */
    }
    /* move_progress walk model at 10-144 fps: vanilla vs fixed end points. */
    {
        float where, t; int fps_i, rule; const float fps_list[] = {10, 15, 30, 60, 144};
        for (fps_i = 0; fps_i < 5; ++fps_i) {
            float fps = fps_list[fps_i];
            /* live ramp case: walk 1.5 u/s, 0.1 u at 0.2 u/s, 32 u in (reached after 21 s) */
            t = walk_patch(0, 60.0f, 1.5f, 32.0f, 0.1f, 0.2f, fps, &where, &rule);
            CHECK(rule == 3 && where > 31.9f && where < 32.2f && t > 20.0f);
            walk_patch(1, 60.0f, 1.5f, 32.0f, 0.1f, 0.2f, fps, &where, &rule);
            CHECK(rule == 1 && where > 59.9f);
            walk_patch(0, 25.0f, 1.5f, 10.0f, 0.1f, 0.2f, fps, &where, &rule);  /* slow patch before 20 s: vanilla arrives */
            CHECK(rule == 1);
            /* three-PC queue: 0.05 u/s for 0.4 s */
            g_speed = 1.5f;
            simulate(0, 30.0f, sp_queue, fps, &where, &rule);
            CHECK(rule == 2 && where > 8.9f && where < 9.2f);
            simulate(1, 30.0f, sp_queue, fps, &where, &rule);
            CHECK(rule == 1 && where > 29.9f);
            /* three-PC jam: standing still for 2 s (live 20261011-034828-268595), then the way clears */
            g_jam_len = 2.0f; g_jam_speed = 0.0f;
            simulate(0, 30.0f, sp_queue, fps, &where, &rule);
            CHECK(rule == 2 && where < 9.2f);
            simulate(1, 30.0f, sp_queue, fps, &where, &rule);
            CHECK(rule == 1 && where > 29.9f);
            g_jam_len = 0.4f; g_jam_speed = 0.05f;
            /* blocked solid at 5 u: still stops, at most one window later than vanilla */
            t = walk_patch(0, 60.0f, 1.5f, 5.0f, 100.0f, 0.0f, fps, &where, &rule);
            CHECK(rule == 2 && where < 5.2f);
            {
                float t_fix = walk_patch(1, 60.0f, 1.5f, 5.0f, 100.0f, 0.0f, fps, &where, &rule);
                CHECK(rule == 2 && where < 5.2f && t_fix >= t && t_fix <= t + WL3_MOVE_STOP_WINDOW + 2.0f / fps);
            }
            /* blocked 1 u before the destination (PCs crowding one point): the fix stops on the same frame as vanilla */
            t = walk_patch(0, 10.0f, 1.5f, 9.0f, 100.0f, 0.0f, fps, &where, &rule);
            {
                float t_fix = walk_patch(1, 10.0f, 1.5f, 9.0f, 100.0f, 0.0f, fps, &where, &rule);
                CHECK(rule == 2 && t_fix == t);
            }
            /* crawling at 0.2 u/s from 5 u on: vanilla rule (3) gives up at 20 s, the fix lets real progress arrive */
            walk_patch(0, 12.0f, 1.5f, 5.0f, 100.0f, 0.2f, fps, &where, &rule);
            CHECK(rule == 3 && where < 12.0f);
            walk_patch(1, 12.0f, 1.5f, 5.0f, 100.0f, 0.2f, fps, &where, &rule);
            CHECK(rule == 1);
            /* jitter in place at 5 u (+-0.3 u/s, no progress): still ends by rule (3) about 20 s after the last progress */
            g_speed = 1.5f; g_reached = 0; g_frame = 0;
            t = simulate(1, 60.0f, sp_jitter, fps, &where, &rule);
            CHECK(rule == 3 && t > 20.0f && t < 25.0f + 2.0f / fps);
            /* long sprint without slow frames: unaffected */
            walk_patch(1, 300.0f, 6.0f, 1000.0f, 0.0f, 0.0f, fps, &where, &rule);
            CHECK(rule == 1 && where > 299.9f);
        }
    }
    /* Frame-rate dependence: a 0.02 u slow spot (0.05 u/s) is sampled by some frame rates and stepped over by
     * others, so vanilla copies of the same walk end in different places; with the fix every frame rate arrives. */
    {
        const float fps_list[] = {10, 15, 30, 60, 144}; int k, rule, vanilla_stops = 0, vanilla_arrivals = 0, fix_arrivals = 0; float where;
        for (k = 0; k < 5; ++k) {
            walk_patch(0, 30.0f, 1.5f, 10.0f, 0.02f, 0.05f, fps_list[k], &where, &rule);
            if (rule == 2) ++vanilla_stops; else if (rule == 1) ++vanilla_arrivals;
            walk_patch(1, 30.0f, 1.5f, 10.0f, 0.02f, 0.05f, fps_list[k], &where, &rule);
            if (rule == 1) ++fix_arrivals;
        }
        CHECK(vanilla_stops > 0 && vanilla_arrivals > 0 && fix_arrivals == 5);
    }
    puts("PASS move_progress step/track/hold rules, scope gate, walk model at 10-144 fps (slow patch after 20 s, 3-PC queue and 2 s jam, blocked mid-path and at the destination, crawl, jitter, sprint)");
    printf("net_echo tests: %d failures\n", failures);
    return failures ? 1 : 0;
}

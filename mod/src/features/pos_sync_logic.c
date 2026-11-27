/* t25-pos-desync pure logic for owner-authoritative idle position reconciliation (pos_sync.c, test_net_echo.c).
 * t64-pos-sync: wire version 2 adds a per-PC warp epoch so that a report made before a teleport can never undo it.
 * Wire: type 0x7EA4, 32 bytes little endian:
 *   u8 'P', u8 version(2), u16 flags, u32 PC netId, i32 owner faction, u32 sequence, f32 x, f32 y, f32 z, u32 epoch
 *   flags 0: idle position report (owner -> host -> other guests, or host -> guests for host PCs)
 *   flags 1 (WL3_POS_FLAG_NOTICE): host -> guests "the host applied warp number <epoch> to this PC" (x/y/z = host's
 *           position after the warp, informational only)
 *   flags 3 (NOTICE | REPLY): host -> one guest, the current epoch in answer to a report that carried another one */
#include <math.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#define WL3_POS_WIRE_LEN 32
#define WL3_POS_VERSION 2
#define WL3_POS_FLAG_NOTICE 1u
#define WL3_POS_FLAG_REPLY 2u /* only with NOTICE: the answer to one stale report (does not confirm a warp) */
#define WL3_POS_PENDING_MAX_MS 4000u  /* a local warp whose host notice never arrives stops blocking reports after 4 s */
#define WL3_POS_STALE_WINDOW_MS 10000u /* a guest only refuses lower epochs for 10 s after its epoch last changed */
#define WL3_POS_NACK_MS 1000u          /* host answers stale reports for one PC at most once per second */
enum { WL3_POS_ACCEPT = 0, WL3_POS_DROP_PENDING = 1, WL3_POS_DROP_STALE = 2 };

static int pos_flags_ok(unsigned flags) { return flags == 0 || flags == WL3_POS_FLAG_NOTICE || flags == (WL3_POS_FLAG_NOTICE | WL3_POS_FLAG_REPLY); }

static void put32(unsigned char *p, uint32_t v) { p[0] = (unsigned char)v; p[1] = (unsigned char)(v >> 8); p[2] = (unsigned char)(v >> 16); p[3] = (unsigned char)(v >> 24); }
static uint32_t get32(const unsigned char *p) { return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24; }

int wl3_pos_player_faction(int32_t f) { return f == 0 || f == 1 || f == 232; }

static int sane(float v) { return isfinite(v) && v > -100000.0f && v < 100000.0f; }

int wl3_pos_encode(unsigned char out[WL3_POS_WIRE_LEN], uint32_t net, int32_t owner, uint32_t seq, const float pos[3], uint32_t epoch, unsigned flags) {
    uint32_t bits[3];
    if (!out || !pos || !net || !wl3_pos_player_faction(owner) || !pos_flags_ok(flags) || !sane(pos[0]) || !sane(pos[1]) || !sane(pos[2])) return 0;
    memcpy(bits, pos, sizeof(bits));
    out[0] = 'P'; out[1] = WL3_POS_VERSION; out[2] = (unsigned char)flags; out[3] = 0;
    put32(out + 4, net); put32(out + 8, (uint32_t)owner); put32(out + 12, seq);
    put32(out + 16, bits[0]); put32(out + 20, bits[1]); put32(out + 24, bits[2]); put32(out + 28, epoch);
    return WL3_POS_WIRE_LEN;
}

int wl3_pos_decode(const unsigned char *in, size_t len, uint32_t *net, int32_t *owner, uint32_t *seq, float pos[3], uint32_t *epoch, unsigned *flags) {
    uint32_t bits[3];
    if (!in || len != WL3_POS_WIRE_LEN || in[0] != 'P' || in[1] != WL3_POS_VERSION || !pos_flags_ok(in[2]) || in[3]) return 0;
    *flags = in[2];
    *net = get32(in + 4); *owner = (int32_t)get32(in + 8); *seq = get32(in + 12);
    bits[0] = get32(in + 16); bits[1] = get32(in + 20); bits[2] = get32(in + 24); *epoch = get32(in + 28);
    memcpy(pos, bits, sizeof(bits));
    return *net && wl3_pos_player_faction(*owner) && sane(pos[0]) && sane(pos[1]) && sane(pos[2]);
}

/* Owner side, evaluated every tick (250 ms) for each PC the local player owns and that is out of combat.
 * still_ticks: consecutive idle ticks (see pos_sync.c). Report after 2 idle ticks when the PC moved more than 25 cm
 * since the last report (at most once per second), plus a heartbeat every 3 s so a receiver whose copy was still
 * walking when a report arrived converges on the next one. */
int wl3_pos_should_report(int still_ticks, float moved_since_report, unsigned ms_since_report, int never_reported) {
    if (still_ticks < 2) return 0;
    return never_reported || (moved_since_report > 0.25f && ms_since_report >= 1000u) || ms_since_report >= 3000u;
}

/* Receiver side: correct a remote copy only when it is out of combat, has no queued move for >= 3 ticks and is more
 * than 1.5 units from the owner's reported idle position. The correction is NavMeshAgent.Warp, which leaves the AI
 * queue (e.g. a pending interaction) intact. */
int wl3_pos_should_correct(int copy_still_ticks, int copy_in_combat, float delta) {
    return copy_still_ticks >= 3 && !copy_in_combat && isfinite(delta) && delta > 1.5f;
}

/* Host relay authorisation: a guest may only report its own PCs (sender faction from the authenticated transport). */
int wl3_pos_relay_ok(int sender_faction, int32_t reported_owner, int pc_faction) {
    return (sender_faction == 1 || sender_faction == 232) && sender_faction == reported_owner && pc_faction == reported_owner;
}

/* t64: warp epochs. Every MobWarpToLocation reaches every peer through the host's NetworkServer.SendToAll, and the
 * host applies it in Mob.OnWarpToLocation, where it increments its epoch for that PC and broadcasts a notice on the
 * same reliable channel 0, i.e. after the warp on every connection. A guest learns epochs only from host notices.
 *
 * Host, guest report for a guest PC: accept only the host's current epoch. Anything else was made before the
 * reporter saw the latest warp (or the reporter missed a notice); the host drops it, does not relay it, and answers
 * the reporter with the current epoch (rate-limited), so a mismatch heals itself on the next report. */
int wl3_pos_host_epoch_ok(uint32_t report_epoch, uint32_t host_epoch) { return report_epoch == host_epoch; }
int wl3_pos_nack_due(int never_nacked, unsigned ms_since_nack) { return never_nacked || ms_since_nack >= WL3_POS_NACK_MS; }

/* Guest receiver (host PCs from the host, the other guest's PCs relayed by the host). pending = warps this peer applied
 * locally to that PC whose host notice has not arrived yet: everything the host sent between the warp and its notice
 * (a host report made in the frame before the host applied the warp, or a relay the host accepted in that frame) can
 * predate the warp, so it is dropped. A report carrying a lower epoch than the last notice is stale too; that check is
 * bounded in time so that counters which diverged (host table reset) cannot block reconciliation for ever. */
int wl3_pos_client_verdict(uint32_t report_epoch, uint32_t local_epoch, int pending, unsigned ms_since_pending, unsigned ms_since_epoch_change) {
    if (pending > 0 && ms_since_pending < WL3_POS_PENDING_MAX_MS) return WL3_POS_DROP_PENDING;
    if (report_epoch < local_epoch && ms_since_epoch_change < WL3_POS_STALE_WINDOW_MS) return WL3_POS_DROP_STALE;
    return WL3_POS_ACCEPT;
}

/* Owner: do not report a PC while a local warp of it awaits the host notice (the report would carry the old epoch
 * and the host would drop it anyway). */
int wl3_pos_owner_may_report(int pending, unsigned ms_since_pending) {
    return !(pending > 0 && ms_since_pending < WL3_POS_PENDING_MAX_MS);
}

/* t64 follow-up: which transport carries 0x7EA4. MaxPlayers=3: netmsg.h when pos_sync_3p is active. MaxPlayers=2:
 * public UNET, only when the remote peer proved the mod (mod_options HELLO/ACK) and our handler is registered.
 * 0 = pos_sync tracks nothing and sends nothing. */
int wl3_pos_transport_mode(int max_players, int netmsg_feature_active, int unet_peer_ready) {
    if (max_players >= 3) return netmsg_feature_active ? 3 : 0;
    return max_players == 2 && unet_peer_ready ? 2 : 0;
}

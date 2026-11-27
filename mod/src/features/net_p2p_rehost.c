/* t19-lobby-rehost: a P2P server must survive stale traffic from a previous session.
 *
 * Root cause (agents/t19-lobby-rehost/REPORT.md, re/out/t19_p2pserver.c, t19_teardown*.c):
 * a host StopHost runs WastelandNetworkManager.OnStopHost -> NetworkServer.Reset ->
 * P2PSteamTransport.Shutdown -> ServerStop (state=OFFLINE). It never sends DISCONNECT or
 * calls CloseP2PSessionWithUser for any remote, and NetworkServer.Shutdown then finds no
 * instance, so no remote is even marked DISCONNECTING. Every guest that is still sending
 * after that point (KEEP_ALIVE every 5 s, DISCONNECT, UNET data) leaves packets queued
 * in Steam. The next StartHost reuses the transport's Server; Listen creates a fresh
 * SteamConnectionMap and runs the async-void InternalReceiveLoop synchronously.
 *
 * Its KEEP_ALIVE (0x5A) branch does `FindBySteamID(sender)` and then dereferences the
 * result without a null check (`je` straight to the IL2CPP NullReferenceException raiser).
 * A stale KEEP_ALIVE from any former guest therefore throws, the async-void loop dies,
 * and every later CONNECT (0x3C) is never answered: guests log "Timed out while
 * connecting" until the host process restarts. CONNECT duplicates, unknown DISCONNECTs and
 * unknown data are already handled gracefully by the same vanilla loops.
 *
 * Fix: retarget only that `je` to the dispatcher's existing "ignore this packet, read the
 * next one" label, which is the very target of the `jne` for unknown message types at
 * offset 2 of the same verified window. Known peers are unchanged. GOG's identical
 * Server.InternalReceiveLoop gets the identical retarget. No wire format or protocol
 * semantics change; a host-local robustness fix of a proven vanilla defect. */
#include <stddef.h>
#include <stdint.h>

/* Pure decoder shared with test_net_rehost.c: absolute target of a rel32 jump/jcc whose
 * displacement starts at `operand` and whose instruction ends at `end`. */
uint64_t wl3_rehost_rel32_target(const unsigned char *site,uint64_t site_va,size_t operand,size_t end) {
    int32_t d=(int32_t)((uint32_t)site[operand]|((uint32_t)site[operand+1]<<8)|
                        ((uint32_t)site[operand+2]<<16)|((uint32_t)site[operand+3]<<24));
    return site_va+end+(uint64_t)(int64_t)d;
}
/* Displacement that makes the jcc ending at `end` reach `target`. */
uint32_t wl3_rehost_rel32_for(uint64_t site_va,size_t end,uint64_t target) {
    return (uint32_t)(int32_t)(int64_t)(target-(site_va+end));
}

/* Server.<InternalReceiveLoop>d__26.MoveNext body, VA 0x1810D518F..0x1810D51DB:
 *   +00 cmp al,5Ah                  ; KEEP_ALIVE?
 *   +02 jne 1810D4F20               ; unknown type -> ignore, read next packet
 *   +08 mov rcx,[r15+50h]           ; steamConnectionMap
 *   +0C test rcx,rcx / +0F je 1810D56A5 (NRE)
 *   +15 xor r8d,r8d / +18 mov rdx,[rbp+8] / +1C call SteamConnectionMap.FindBySteamID
 *   +21 test rax,rax
 *   +24 je 1810D56A0                ; <-- unknown sender: IL2CPP NullReferenceException
 *   +2A mov rcx,[rax+28h] ... call KeepAliveManager.OnMessageReceived; jmp 1810D4F20 */
const unsigned char wl3_rehost_steam_site[]={
    0x3c,0x5a,0x0f,0x85,0x89,0xfd,0xff,0xff,0x49,0x8b,0x4f,0x50,0x48,0x85,0xc9,0x0f,
    0x84,0x01,0x05,0x00,0x00,0x45,0x33,0xc0,0x48,0x8b,0x55,0x08,0xe8,0x80,0xe2,0xff,
    0xff,0x48,0x85,0xc0,0x0f,0x84,0xe7,0x04,0x00,0x00,0x48,0x8b,0x48,0x28,0x48,0x85,
    0xc9,0x0f,0x84,0xd5,0x04,0x00,0x00,0x4c,0x8b,0x05,0xd3,0x67,0xb3,0x02,0x48,0x8b,
    0x55,0x08,0xe8,0x3a,0xd5,0x2c,0x00,0xe9,0x45,0xfd,0xff,0xff};
/* InXile.P2P.P2PGOG.Server.<InternalReceiveLoop>d__25.MoveNext body, VA 0x1810D4B03:
 * identical shape (FindByGalaxyID at +1C, NRE label 1810D4DF7, ignore label 1810D4900). */
const unsigned char wl3_rehost_gog_site[]={
    0x3c,0x5a,0x0f,0x85,0xf5,0xfd,0xff,0xff,0x48,0x8b,0x4e,0x40,0x48,0x85,0xc9,0x0f,
    0x84,0xe4,0x02,0x00,0x00,0x45,0x33,0xc0,0x48,0x8b,0x55,0x00,0xe8,0x2c,0x8d,0x03,
    0x00,0x48,0x85,0xc0,0x0f,0x84,0xca,0x02,0x00,0x00,0x48,0x8b,0x48,0x20,0x48,0x85,
    0xc9,0x0f,0x84,0xb8,0x02,0x00,0x00,0x4c,0x8b,0x05,0xb7,0x70,0xb3,0x02,0x48,0x8b,
    0x55,0x00,0xe8,0xc6,0xdb,0x2c,0x00,0xe9,0xb1,0xfd,0xff,0xff};
const size_t wl3_rehost_site_length=sizeof(wl3_rehost_steam_site);
#define REHOST_STEAM_RVA 0x10D518Fu
#define REHOST_GOG_RVA 0x10D4B03u
#define REHOST_JE_OPERAND 38u /* rel32 of the `je` at +0x24 */
#define REHOST_JE_END 42u
#define REHOST_IGNORE_OPERAND 4u /* rel32 of the `jne` at +0x02: the ignore label */
#define REHOST_IGNORE_END 8u
/* new = ignore label - (site + 42): Steam 1810D4F20-1810D51B9, GOG 1810D4900-1810D4B2D. */
#define REHOST_STEAM_NEW 0xFFFFFD67u
#define REHOST_GOG_NEW 0xFFFFFDD3u

#ifndef WL3_REHOST_LOGIC_ONLY
#include "../core/framework.h"
static const wl3_fixup rehost_fixups[]={
    {4,8,WL3_REL32},{17,21,WL3_REL32},{29,33,WL3_REL32},{38,42,WL3_REL32},
    {51,55,WL3_REL32},{58,62,WL3_RIP32},{67,71,WL3_REL32},{72,76,WL3_REL32}};
static const wl3_patch rehost_patches[]={
    {{"P2PSteam.Server.InternalReceiveLoop: ignore KEEP_ALIVE from unknown peer",REHOST_STEAM_RVA,
      wl3_rehost_steam_site,NULL,sizeof(wl3_rehost_steam_site),rehost_fixups,WL3_COUNT(rehost_fixups)},
     REHOST_JE_OPERAND,4,WL3_VALUE,NULL,REHOST_STEAM_NEW,NULL},
    {{"P2PGOG.Server.InternalReceiveLoop: ignore KEEP_ALIVE from unknown peer",REHOST_GOG_RVA,
      wl3_rehost_gog_site,NULL,sizeof(wl3_rehost_gog_site),rehost_fixups,WL3_COUNT(rehost_fixups)},
     REHOST_JE_OPERAND,4,WL3_VALUE,NULL,REHOST_GOG_NEW,NULL}};
/* Not WL3_REQUIRES_3P: the defect is vanilla and host-local; MaxPlayers=2 hosts hit it
 * too (t19-lobby-rehost-D1). Not mandatory: a mismatch leaves vanilla bytes and logs. */
static wl3_feature net_p2p_rehost={"net_p2p_rehost",0,rehost_patches,WL3_COUNT(rehost_patches),
    NULL,0,NULL,0,NULL,NULL,0,0,0};
WL3_REGISTER(net_p2p_rehost);
int wl3_net_p2p_rehost_active(void) {return wl3_feature_active(&net_p2p_rehost);}
#endif

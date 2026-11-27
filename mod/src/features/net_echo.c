/* t25-pos-desync: guest-to-guest replication of free movement and AI clears (third-player parity).
 *
 * Root cause (agents/t25-pos-desync/REPORT.md). A guest's out-of-combat move goes
 *   LocalPlayerPartyInput.CommandMove (local apply) -> CmdSendMove -> server CallRpcMove(fromServer=false)
 * and every peer runs the UNET invoker LocalPlayerPartyInput.InvokeRpcRpcMove (RVA 0xC4B1B0). The C++
 * compiler INLINED RpcMove's body there, including the vanilla echo filter
 *   if (isServer == fromServer) return;          cmp al,r14b @ 0x180C4B40F (re/out/t25_reader.c)
 * so the OTHER guest (isServer=false, fromServer=false) drops it exactly like the issuing guest drops its own
 * echo. The same holds for InvokeRpcRpcClearAI (RVA 0xC4A610, cmp al,bpl @ 0x180C4A785). The standalone
 * RpcMove 0xC4F420 / RpcClearAI 0xC4F050 have no callers (re/xrefs.py), so net_fixes' hooks there never run
 * (zero 'net_echo' lines in any harness log). Live proof: run 20261010-202454-679764, B received A's
 * RpcMove (input net 130, unetLocal=0 auth=0 server=0) and A's PC did not move on B.
 *
 * Fix: hook both invokers at entry. On a non-server peer, when the RPC's input object is not this peer's own
 * (UNET isLocalPlayer/hasAuthority false and not LocalPlayer.instance.input) and the serialized fromServer
 * byte is 0, rewrite that byte of THIS message's private reader buffer to 1 before the original deserializes
 * it. The inlined filter then applies the command, exactly as the host already does for guest commands.
 * Host behaviour and own-echo suppression are unchanged. Three-player only (absent with MaxPlayers=2, where a
 * guest never receives another guest's input). Wire format and protocol fingerprint unchanged.
 * Failure: byte mismatch/offset/method failure disables only this feature (logged); never touches 2P.
 */
#include "../game/fields.h"
#include "net_echo_api.h"
#include <stdbool.h>

int wl3_echo_packed_len(unsigned char first);
long wl3_echo_flag_index(const unsigned char *data, size_t length, size_t pos, int skip_packed_object);
int wl3_echo_promote(int server, int from_server, int unet_local, int authority, int own_instance);

static wl3_feature net_echo;
typedef void (*invoke_fn)(Il2CppObject *, Il2CppObject *, const MethodInfo *);
typedef bool (*bool_fn)(Il2CppObject *, const MethodInfo *);
typedef uint32_t (*netid_fn)(Il2CppObject *, const MethodInfo *);
static invoke_fn move_original, clear_original;
static bool_fn get_server, get_local, get_authority;
static netid_fn get_netid;
static const MethodInfo *server_method, *local_method, *authority_method, *netid_method;
static Il2CppClass *local_player_class;
/* First-application info lines (release-safe, bounded): one per remote input object and RPC kind. */
static uint32_t announced[16];
static unsigned announced_count;
static unsigned long promoted_total;

/* dump/il2cpp.h: NetworkReader_Fields.m_buf 0x10; NetBuffer_Fields.m_Buffer 0x10, m_Pos 0x18;
 * Il2CppArray max_length 0x18, elements 0x20; LocalPlayer.input 0x30. Checked in offsets[] below. */
static void promote(Il2CppObject *input, Il2CppObject *reader, int skip_object, const char *what) {
    Il2CppObject *buffer, *array, *instance = NULL, *own_input = NULL;
    unsigned char *data;
    size_t length, pos;
    long at;
    int server, local, authority;
    if (!input || !reader) return;
    server = get_server(input, server_method);
    if (server) return; /* host: vanilla rule already applies guest commands and skips its own echo */
    local = get_local(input, local_method);
    authority = get_authority(input, authority_method);
    if (wl3_static_get(local_player_class, "instance", &instance) && instance) own_input = WL3_FIELD(Il2CppObject *, instance, 0x30);
    buffer = WL3_FIELD(Il2CppObject *, reader, 0x10);
    array = buffer ? WL3_FIELD(Il2CppObject *, buffer, 0x10) : NULL;
    if (!array) return;
    length = WL3_FIELD(size_t, array, 0x18);
    pos = WL3_FIELD(uint32_t, buffer, 0x18);
    data = (unsigned char *)array + 0x20;
    at = wl3_echo_flag_index(data, length, pos, skip_object);
    if (at < 0) {
        wl3_debug("net_echo %s: fromServer byte not located (pos=%zu len=%zu); left unchanged", what, pos, length);
        return;
    }
    if (!wl3_echo_promote(server, data[at] != 0, local, authority, own_input == input)) return;
    data[at] = 1;
    ++promoted_total;
    {
        uint32_t id = get_netid(input, netid_method), key = (id << 1) | (skip_object ? 1u : 0u);
        unsigned i;
        for (i = 0; i < announced_count && announced[i] != key; ++i) {}
        if (i == announced_count && announced_count < WL3_COUNT(announced)) {
            announced[announced_count++] = key;
            wl3_log("net_echo applying another guest's %s (party input net=%u) on this guest; total=%lu", what, id, promoted_total);
        } else {
            wl3_debug("net_echo applying another guest's %s (party input net=%u) total=%lu", what, id, promoted_total);
        }
    }
}
static wl3_net_echo_observer observer;
void wl3_net_echo_set_observer(wl3_net_echo_observer o) { observer = o; }
static void move_detour(Il2CppObject *obj, Il2CppObject *reader, const MethodInfo *method) {
    if (observer && wl3_feature_active(&net_echo)) observer(obj, reader, WL3_NET_ECHO_MOVE);
    if (wl3_feature_active(&net_echo)) promote(obj, reader, 0, "RpcMove");
    move_original(obj, reader, method);
}
static void clear_detour(Il2CppObject *obj, Il2CppObject *reader, const MethodInfo *method) {
    if (observer && wl3_feature_active(&net_echo)) observer(obj, reader, WL3_NET_ECHO_CLEAR_AI);
    if (wl3_feature_active(&net_echo)) promote(obj, reader, 1, "RpcClearAI");
    clear_original(obj, reader, method);
}

/* RVA 0xC4B1B0 LocalPlayerPartyInput$$InvokeRpcRpcMove (hookgen)
 * C4B1B0 40 53 push rbx | C4B1B2 57 push rdi | C4B1B3 48 81 ec d8 00 00 00 sub rsp,0xd8
 * C4B1BA 80 3d 60 6c f9 02 00 cmp byte ptr [rip+0x2f96c60],0 */
static const unsigned char move_expected[] = {0x40,0x53,0x57,0x48,0x81,0xec,0xd8,0x00,0x00,0x00,0x80,0x3d,0x60,0x6c,0xf9,0x02,0x00};
static const unsigned char move_mask[] = {1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1};
static const wl3_fixup move_fixups[] = {{12, 17, WL3_RIP32}};
/* RVA 0xC4A610 LocalPlayerPartyInput$$InvokeRpcRpcClearAI (hookgen)
 * C4A610 48 89 5c 24 18 mov [rsp+0x18],rbx | C4A615 57 push rdi | C4A616 48 83 ec 20 sub rsp,0x20
 * C4A61A 80 3d 02 78 f9 02 00 cmp byte ptr [rip+0x2f97802],0 */
static const unsigned char clear_expected[] = {0x48,0x89,0x5c,0x24,0x18,0x57,0x48,0x83,0xec,0x20,0x80,0x3d,0x02,0x78,0xf9,0x02,0x00};
static const unsigned char clear_mask[] = {1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1};
static const wl3_fixup clear_fixups[] = {{12, 17, WL3_RIP32}};
static const wl3_hook hooks[] = {
    {{"LocalPlayerPartyInput$$InvokeRpcRpcMove", 0xC4B1B0, move_expected, move_mask, sizeof(move_expected), move_fixups, WL3_COUNT(move_fixups)},
     17, (void *)move_detour, &move_original},
    {{"LocalPlayerPartyInput$$InvokeRpcRpcClearAI", 0xC4A610, clear_expected, clear_mask, sizeof(clear_expected), clear_fixups, WL3_COUNT(clear_fixups)},
     17, (void *)clear_detour, &clear_original}
};
static const wl3_offset_check offsets[] = {
    {"UnityEngine.Networking", "NetworkReader", "m_buf", 0x10},
    {"UnityEngine.Networking", "NetBuffer", "m_Buffer", 0x10},
    {"UnityEngine.Networking", "NetBuffer", "m_Pos", 0x18},
    {"", "LocalPlayer", "input", 0x30}
};
static int echo_post(void) {
    Il2CppClass *behaviour = wl3_class("UnityEngine.Networking", "NetworkBehaviour");
    local_player_class = wl3_class("", "LocalPlayer");
    if (!behaviour || !local_player_class) return 0;
    server_method = wl3_method(behaviour, "get_isServer", 0);
    local_method = wl3_method(behaviour, "get_isLocalPlayer", 0);
    authority_method = wl3_method(behaviour, "get_hasAuthority", 0);
    netid_method = wl3_method(behaviour, "get_netId", 0);
    get_server = (bool_fn)wl3_method_pointer(server_method);
    get_local = (bool_fn)wl3_method_pointer(local_method);
    get_authority = (bool_fn)wl3_method_pointer(authority_method);
    get_netid = (netid_fn)wl3_method_pointer(netid_method);
    if (!get_server || !get_local || !get_authority || !get_netid) return 0;
    wl3_log("net_echo ready: guest-to-guest RpcMove/RpcClearAI replication via inlined invokers 0xC4B1B0/0xC4A610");
    return 1;
}
static wl3_feature net_echo = {"net_echo", WL3_REQUIRES_3P, NULL, 0, hooks, WL3_COUNT(hooks), offsets, WL3_COUNT(offsets), echo_post, NULL, 0, 0, 0};
WL3_REGISTER(net_echo);

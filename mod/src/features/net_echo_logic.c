/* t25-pos-desync pure logic shared by net_echo.c and test/test_net_echo.c (no game types). */
#include <stddef.h>
#include <stdint.h>

/* UNET NetworkReader.ReadPackedUInt32 length from its first byte. Evidence: re/out/t25_reader.c
 * (ReadPackedUInt32 @ 0x1F6BF30): b0<=0xF0 -> 1 byte, 0xF1..0xF8 -> 2, 0xF9 -> 3, 0xFA -> 4, >=0xFB -> 5. */
int wl3_echo_packed_len(unsigned char first) {
    if (first <= 0xF0) return 1;
    if (first <= 0xF8) return 2;
    if (first == 0xF9) return 3;
    if (first == 0xFA) return 4;
    return 5;
}

/* Index of the serialized 'fromServer' bool in a received RPC payload, or -1 when it cannot be located
 * safely. pos is NetBuffer.m_Pos at invoker entry. RpcMove: the bool is the first argument. RpcClearAI:
 * it follows the packed netId of the mob GameObject (skip_packed_object=1). ReadBoolean is 'byte==1',
 * so only the canonical encodings 0/1 are accepted. */
long wl3_echo_flag_index(const unsigned char *data, size_t length, size_t pos, int skip_packed_object) {
    size_t at = pos;
    if (!data || pos >= length) return -1;
    if (skip_packed_object) {
        at += (size_t)wl3_echo_packed_len(data[pos]);
        if (at >= length) return -1;
    }
    if (data[at] > 1) return -1;
    return (long)at;
}

/* Vanilla inlined rule on every peer: skip when isServer == fromServer. On the host that skips exactly
 * its own echo; on a two-player guest it skips exactly its own echo; on a three-player guest it ALSO skips
 * the other guest's command (fromServer=false on both). Promote (rewrite fromServer to true) only on a
 * non-server peer, for a fromServer=false RPC carried by an input object that is not this peer's own
 * (not UNET local player, no authority, not LocalPlayer.instance.input). */
int wl3_echo_promote(int server, int from_server, int unet_local, int authority, int own_instance) {
    return !server && !from_server && !unet_local && !authority && !own_instance;
}

/* Pure decision logic shared by the feature and the native regression test. */
#include <stdint.h>
#include <stddef.h>
#include <limits.h>

int wl3_net_ack_slot(const uintptr_t *slots, size_t count, uintptr_t sender) {
    size_t i;
    int dense=0;
    if (!sender) return -1;
    for (i=0;i<count;i++) if (slots[i]) {
        if (slots[i]==sender) return dense;
        if (dense==INT_MAX) return -1;
        ++dense;
    }
    return -1;
}
int wl3_net_echo_skip(int server,int from_server,int local,int authority) {
    return from_server ? !!server : (!server && (local || authority));
}
uint64_t wl3_net_ticket_next(int server,uint64_t prefix,uint64_t *sequence) {
    const uint64_t top=UINT64_C(0x8000000000000000);
    if (!sequence) return 0;
    if (!prefix || prefix>UINT64_C(0x7fffffffffff) || *sequence>=65535) return 0;
    return (server ? top:0) | (prefix<<16) | ++*sequence;
}
int wl3_net_phase_count(const unsigned char *received,const unsigned char *retired,size_t n) {
    size_t i;
    int count=0;
    for (i=0;i<n;i++) if (received[i] || retired[i]) {
        if(count==INT_MAX) return count;
        ++count;
    }
    return count;
}

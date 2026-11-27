#include "protocol.h"
#include "../core/framework.h"
#include <string.h>
#include <stdlib.h>
#include <stdio.h>
/* Alphabetical for human review. The hash routine also sorts, so object/link
 * order cannot change the negotiated value. Include native-carrier semantics. */
static const char *const schemas[]={
    "callback-tickets:1", "combat-aim-pose:1", "combat-hover:1", "combat-move-sync:2", "combat-queue:2", "combat-turns:2", "conversation-carrier:4", "creation-control:5", "creation-resume:3", "creation-voice:1", "doctor-party:1", "door-state:1", "exit-flags:2",
    "identity:2", "inventory-highlight:1", "lobby-departure:1", "loot-claim:1",
    "mod-options:6", "netmsg-framing:2", "owner-checkpoint:2", "owner-control:2", "owner-table:1", "party-participants:1",
    "ping:1", "player-factions:1", "pos-sync:2", "ranger-classification:1", "rejoin-transaction:7", "round-sync:1", "rpc-echo:2", "save-owner-semantics:4",
    "save-quorum:1", "script-seats:1", "two-way-los:1", "waiting:2"
};
static int compare(const void *a,const void *b) {return strcmp(*(const char *const *)a,*(const char *const *)b);}
uint32_t wl3_protocol_hash_tokens(const char *const *tokens,size_t count) {
    const char *sorted[256];size_t i;uint32_t hash=UINT32_C(2166136261);
    if(!tokens || count>WL3_COUNT(sorted))return 0;
    for(i=0;i<count;++i) {if(!tokens[i])return 0;sorted[i]=tokens[i];}
    qsort((void *)sorted,count,sizeof(sorted[0]),compare);
    for(i=0;i<count;++i) {
        const unsigned char *s=(const unsigned char *)sorted[i];
        do {hash^=*s;hash*=UINT32_C(16777619);}while(*s++);
    }
    return hash;
}
uint32_t wl3_protocol_fingerprint(void) {
    const char *tokens[256];size_t n=0,i;wl3_feature *const *p;
    for(i=0;i<WL3_COUNT(schemas);++i)tokens[n++]=schemas[i];
    for(p=wl3_registry_begin();p<wl3_registry_end();++p)if(*p &&
       ((*p)->flags&WL3_REQUIRES_3P) && !((*p)->flags&(WL3_DEBUG_ONLY|WL3_LOCAL_ONLY))) {
        if(n==WL3_COUNT(tokens)) {wl3_fail_closed("protocol feature inventory overflow");return 0;}
        tokens[n++]=(*p)->name;
    }
    return wl3_protocol_hash_tokens(tokens,n);
}
void wl3_protocol_fingerprint_text(char out[9]) {sprintf_s(out,9,"%08x",(unsigned)wl3_protocol_fingerprint());}
int wl3_protocol_matches(const char *epoch,const char *fingerprint) {
    char ours[9];wl3_protocol_fingerprint_text(ours);
    return !wl3_failed_closed() && epoch && fingerprint && !strcmp(epoch,WL3_PROTOCOL_EPOCH) && !strcmp(fingerprint,ours);
}
void wl3_protocol_suffix(char out[64]) {
    char fingerprint[9];out[0]=0;if(wl3_max_players()<3)return;
    wl3_protocol_fingerprint_text(fingerprint);
    if(wl3_failed_closed())strcpy_s(out,64,"+3p-unavailable");
    else sprintf_s(out,64,"+3p-%s-%s",WL3_PROTOCOL_EPOCH,fingerprint);
}

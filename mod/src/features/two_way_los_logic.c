/* Two-way line of sight: the pure rules behind the IsTargetVisible hook, the per-fight latch and the fight message. */
#include "two_way_los.h"
#include <math.h>
#include <string.h>

static const char *const rule_names[]={"off","or","and","straight","shadow"};
const char *wl3_los_rule_name(wl3_los_rule rule) {
    return rule>=WL3_LOS_OFF && rule<=WL3_LOS_RULE_LAST?rule_names[rule]:"invalid";
}
int wl3_los_rule_parse(const char *text,wl3_los_rule *out) {
    int i;
    if(!text || !out)return 0;
    for(i=WL3_LOS_OFF;i<=WL3_LOS_RULE_LAST;++i)if(!strcmp(text,rule_names[i])) {*out=(wl3_los_rule)i;return 1;}
    return 0;
}
int wl3_los_forward_corner(wl3_los_rule rule,int caller_corner) {return caller_corner && rule!=WL3_LOS_STRAIGHT;}
int wl3_los_reverse_applies(int target_is_mob,int self_target) {return target_is_mob && !self_target;}
int wl3_los_downed(int mob_state) {return mob_state==WL3_LOS_UNCONSCIOUS || mob_state==WL3_LOS_INCAPACITATED;}
int wl3_los_needs_reverse(wl3_los_rule rule,int forward,int applies) {
    if(!applies)return 0;
    switch(rule) {
    case WL3_LOS_OR:
    case WL3_LOS_SHADOW:return !forward;
    case WL3_LOS_AND:return forward;
    case WL3_LOS_OFF:
    case WL3_LOS_STRAIGHT:
    default:return 0;
    }
}
int wl3_los_verdict(wl3_los_rule rule,int forward,int reverse) {
    forward=forward!=0;
    if(reverse<0)return forward;
    switch(rule) {
    case WL3_LOS_OR:
    case WL3_LOS_SHADOW:return forward || reverse;
    case WL3_LOS_AND:return forward && reverse;
    case WL3_LOS_OFF:
    case WL3_LOS_STRAIGHT:
    default:return forward;
    }
}
int wl3_los_shares_needs_other(wl3_los_rule rule,int first) {return rule==WL3_LOS_STRAIGHT && !first;}
int wl3_los_answer(wl3_los_rule rule,int forward,int verdict) {return (rule==WL3_LOS_SHADOW?forward:verdict)!=0;}
int wl3_los_counts_attacks(wl3_los_rule rule) {return rule!=WL3_LOS_OFF && rule!=WL3_LOS_SHADOW;}

/* Same operations and order as the game's Vector3 calls in Mob.IsTargetVisible (op_Subtraction, Magnitude,
 * op_Division, op_Multiply by 0.2f): a reverse ray that differs by rounding could flip a ray that grazes an edge. */
wl3_los_ray wl3_los_sight_ray(wl3_los_v3 eye,wl3_los_v3 target_eye,float target_hit_range) {
    wl3_los_ray r;wl3_los_v3 d;float distance;
    memset(&r,0,sizeof(r));
    d.x=target_eye.x-eye.x;d.y=target_eye.y-eye.y;d.z=target_eye.z-eye.z;
    distance=sqrtf(d.x*d.x+d.y*d.y+d.z*d.z);
    if(!(distance>0.0f))return r;
    r.direction.x=d.x/distance;r.direction.y=d.y/distance;r.direction.z=d.z/distance;
    distance-=target_hit_range;
    if(!(distance>0.0f))return r;
    r.origin.x=eye.x-r.direction.x*0.2f;r.origin.y=eye.y-r.direction.y*0.2f;r.origin.z=eye.z-r.direction.z*0.2f;
    r.length=distance+0.2f;r.cast=1;
    return r;
}
int wl3_los_same_point(wl3_los_v3 a,wl3_los_v3 b) {return a.x==b.x && a.y==b.y && a.z==b.z;}

wl3_los_rule wl3_los_latch(int option_on,int option_available,wl3_los_rule configured) {
    if(!option_on || !option_available || configured<WL3_LOS_OFF || configured>WL3_LOS_RULE_LAST)return WL3_LOS_OFF;
    return configured;
}
wl3_los_rule wl3_los_effective(wl3_los_rule fight_rule,int session_capable) {
    return session_capable && fight_rule>WL3_LOS_OFF && fight_rule<=WL3_LOS_RULE_LAST?fight_rule:WL3_LOS_OFF;
}

wl3_los_capability wl3_los_capability_of(int peers_capable,int multiplayer,wl3_los_net_state transport) {
    if(!peers_capable)return WL3_LOS_PEER_WITHOUT_OPTIONS;
    return multiplayer && transport!=WL3_LOS_NET_READY?WL3_LOS_TRANSPORT_NOT_READY:WL3_LOS_CAPABLE;
}
wl3_los_session_event wl3_los_session_step(wl3_los_session *s,int capable,uint64_t now_ms) {
    if(!s)return WL3_LOS_SESSION_SAME;
    if(capable) {
        s->waiting=0;
        if(s->reported_off) {s->reported_off=0;return WL3_LOS_SESSION_TURNED_ON;}
        return WL3_LOS_SESSION_SAME;
    }
    if(s->reported_off)return WL3_LOS_SESSION_SAME;
    if(!s->waiting) {s->waiting=1;s->since=now_ms;return WL3_LOS_SESSION_SAME;}
    if(now_ms-s->since<WL3_LOS_MIXED_REPORT_MS)return WL3_LOS_SESSION_SAME;
    s->reported_off=1;s->waiting=0;
    return WL3_LOS_SESSION_TURNED_OFF;
}

void wl3_los_encode(unsigned char out[WL3_LOS_MESSAGE_SIZE],uint32_t zone,wl3_los_rule rule) {
    out[0]='L';out[1]='S';out[2]=1;out[3]=(unsigned char)rule;
    out[4]=(unsigned char)zone;out[5]=(unsigned char)(zone>>8);out[6]=(unsigned char)(zone>>16);out[7]=(unsigned char)(zone>>24);
}
int wl3_los_decode(const unsigned char *p,size_t n,uint32_t *zone,wl3_los_rule *rule) {
    uint32_t id;
    if(!p || n!=WL3_LOS_MESSAGE_SIZE || p[0]!='L' || p[1]!='S' || p[2]!=1 || p[3]>WL3_LOS_RULE_LAST)return 0;
    id=(uint32_t)p[4]|(uint32_t)p[5]<<8|(uint32_t)p[6]<<16|(uint32_t)p[7]<<24;
    if(!id)return 0;
    if(zone)*zone=id;
    if(rule)*rule=(wl3_los_rule)p[3];
    return 1;
}

void wl3_los_encode_proof(unsigned char out[WL3_LOS_PROOF_SIZE]) {out[0]='L';out[1]='P';out[2]=1;out[3]=0;}
int wl3_los_decode_proof(const unsigned char *p,size_t n) {
    return p && n==WL3_LOS_PROOF_SIZE && p[0]=='L' && p[1]=='P' && p[2]==1 && p[3]==0;
}
void wl3_los_encode_ack(unsigned char out[WL3_LOS_ACK_SIZE]) {out[0]='L';out[1]='K';out[2]=1;out[3]=0;}
int wl3_los_decode_ack(const unsigned char *p,size_t n) {
    return p && n==WL3_LOS_ACK_SIZE && p[0]=='L' && p[1]=='K' && p[2]==1 && p[3]==0;
}
uint64_t wl3_los_proof_wait_ms(unsigned attempts_made) {
    uint64_t wait=WL3_LOS_PROOF_BACKOFF_FIRST_MS;unsigned i;
    for(i=1;i<attempts_made && wait<WL3_LOS_PROOF_BACKOFF_CAP_MS;++i)wait*=2;
    return wait<WL3_LOS_PROOF_BACKOFF_CAP_MS?wait:WL3_LOS_PROOF_BACKOFF_CAP_MS;
}

void wl3_los_tally_add(wl3_los_tally *t,wl3_los_pair_legs l) {
    if(!t)return;
    ++t->pairs;
    t->sight+=l.forward==1 || l.reverse==1;
    t->one_way+=l.forward!=l.reverse;
    t->one_way_straight+=l.forward_straight!=l.reverse_straight;
    t->sight_both+=l.forward==1 && l.reverse==1;
    t->sight_straight+=l.forward_straight==1 || l.reverse_straight==1;
    t->corner_only_directions+=(l.forward==1 && l.forward_straight==0)+(l.reverse==1 && l.reverse_straight==0);
}

wl3_los_fight *wl3_los_fight_find(wl3_los_fights *t,const void *zone) {
    size_t i;
    if(!t || !zone)return NULL;
    for(i=0;i<WL3_LOS_FIGHTS;++i)if(t->f[i].zone==zone)return &t->f[i];
    return NULL;
}
wl3_los_fight *wl3_los_fight_add(wl3_los_fights *t,const void *zone,uint32_t root,uint32_t net_id,wl3_los_rule rule,
                                 wl3_los_fight *evicted) {
    size_t i,slot=WL3_LOS_FIGHTS;
    if(evicted)memset(evicted,0,sizeof(*evicted));
    if(!t || !zone || wl3_los_fight_find(t,zone))return NULL;
    for(i=0;i<WL3_LOS_FIGHTS && slot==WL3_LOS_FIGHTS;++i)if(!t->f[i].zone)slot=i;
    if(slot==WL3_LOS_FIGHTS) {
        slot=0;
        for(i=1;i<WL3_LOS_FIGHTS;++i)if(t->f[i].order<t->f[slot].order)slot=i;
        if(evicted)*evicted=t->f[slot];
    }
    memset(&t->f[slot],0,sizeof(t->f[slot]));
    t->f[slot].zone=zone;t->f[slot].root=root;t->f[slot].net_id=net_id;t->f[slot].rule=rule;t->f[slot].order=++t->next_order;
    return &t->f[slot];
}
void wl3_los_fight_remove(wl3_los_fights *t,wl3_los_fight *f) {
    if(t && f>=t->f && f<t->f+WL3_LOS_FIGHTS)memset(f,0,sizeof(*f));
}

int wl3_los_line_allowed(wl3_los_lines *l,uint64_t now_ms) {
    if(!l)return 0;
    if(l->written>=WL3_LOS_LINE_TOTAL || (l->written && now_ms-l->last<WL3_LOS_LINE_GAP_MS)) {++l->dropped;return 0;}
    l->last=now_ms;++l->written;
    return 1;
}

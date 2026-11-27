#include "combat_endlog_logic.h"
#include <stddef.h>
#include <string.h>

wl3_cel_npc *wl3_cel_npc_find(wl3_cel_npcs *npcs,uint32_t net) {
    if(!npcs || !net)return NULL;
    for(unsigned i=0;i<WL3_CEL_NPCS;++i)if(npcs->slot[i].net==net)return &npcs->slot[i];
    return NULL;
}
wl3_cel_npc *wl3_cel_npc_touch(wl3_cel_npcs *npcs,uint32_t net) {
    wl3_cel_npc *npc=wl3_cel_npc_find(npcs,net);
    if(npc)npc->touched=++npcs->clock;
    return npc;
}
static wl3_cel_npc *claim(wl3_cel_npcs *npcs,uint32_t net) {
    wl3_cel_npc *npc=wl3_cel_npc_touch(npcs,net);
    if(npc || !npcs || !net)return npc;
    npc=&npcs->slot[0];
    for(unsigned i=1;i<WL3_CEL_NPCS;++i)if(npcs->slot[i].touched<npc->touched)npc=&npcs->slot[i];
    npc->net=net;npc->start_frame=WL3_CEL_NONE;npc->start_queued=false;npc->end_frame=WL3_CEL_NONE;npc->turns=0;
    npc->touched=++npcs->clock;
    return npc;
}
void wl3_cel_started(wl3_cel_npcs *npcs,uint32_t net,int frame,bool queued) {
    wl3_cel_npc *npc=claim(npcs,net);
    if(!npc)return;
    npc->start_frame=frame;npc->start_queued=queued;npc->end_frame=WL3_CEL_NONE;npc->turns=0;
}
void wl3_cel_ended(wl3_cel_npcs *npcs,uint32_t net,int frame) {
    wl3_cel_npc *npc=claim(npcs,net);
    if(npc)npc->end_frame=frame;
}

void wl3_cel_ends_reset(wl3_cel_ends *ends) {
    if(!ends)return;
    for(unsigned i=0;i<WL3_CEL_ZONES;++i){ends->zone[i]=NULL;ends->frame[i]=WL3_CEL_NONE;}
    ends->next=0;ends->last=WL3_CEL_NONE;
}
void wl3_cel_zone_ended(wl3_cel_ends *ends,const void *zone,int frame) {
    unsigned i;
    if(!ends)return;
    ends->last=frame;
    if(!zone)return;
    for(i=0;i<WL3_CEL_ZONES && ends->zone[i]!=zone;++i){}
    if(i==WL3_CEL_ZONES){i=ends->next;ends->next=(ends->next+1u)%WL3_CEL_ZONES;ends->zone[i]=zone;}
    ends->frame[i]=frame;
}
int wl3_cel_end_frame(const wl3_cel_ends *ends,const void *zone) {
    if(!ends)return WL3_CEL_NONE;
    if(!zone)return ends->last;
    for(unsigned i=0;i<WL3_CEL_ZONES;++i)if(ends->zone[i]==zone)return ends->frame[i];
    return WL3_CEL_NONE;
}
int wl3_cel_since(int then,int now) {return then<0?WL3_CEL_NONE:now-then;}

wl3_cel_dead *wl3_cel_dead_find(wl3_cel_deads *deads,uint32_t net) {
    if(!deads || !net)return NULL;
    for(unsigned i=0;i<WL3_CEL_DEAD_RECORDS;++i)if(deads->slot[i].net==net)return &deads->slot[i];
    return NULL;
}
static void start_over(wl3_cel_dead *dead,uint32_t zone) {
    uint32_t net=dead->net;unsigned touched=dead->touched;
    memset(dead,0,sizeof(*dead));
    dead->net=net;dead->touched=touched;dead->zone_net=zone;dead->died_frame=WL3_CEL_NONE;
}
static wl3_cel_dead *claim_dead(wl3_cel_deads *deads,uint32_t net,uint32_t zone) {
    wl3_cel_dead *dead=wl3_cel_dead_find(deads,net);
    if(!dead) {
        if(!deads || !net)return NULL;
        dead=&deads->slot[0];
        for(unsigned i=1;i<WL3_CEL_DEAD_RECORDS;++i)if(deads->slot[i].touched<dead->touched)dead=&deads->slot[i];
        dead->net=net;
        start_over(dead,zone);
    }
    dead->touched=++deads->clock;
    return dead;
}
void wl3_cel_died(wl3_cel_deads *deads,uint32_t net,uint32_t zone,uint64_t ms,int frame) {
    wl3_cel_dead *dead=claim_dead(deads,net,zone);
    if(!dead)return;
    start_over(dead,zone);
    dead->died=true;dead->died_ms=ms;dead->died_frame=frame;
    dead->waiting=true;dead->wait_from=ms;
}
wl3_cel_dead *wl3_cel_removed(wl3_cel_deads *deads,uint32_t net,uint32_t zone) {
    wl3_cel_dead *dead=claim_dead(deads,net,zone);
    if(dead)dead->removed=true;
    return dead;
}
int wl3_cel_turns_since_death(const wl3_cel_dead *dead) {
    return dead && dead->died?(int)dead->turns:WL3_CEL_NONE;
}
wl3_cel_listed wl3_cel_listed_dead(wl3_cel_deads *deads,uint32_t net,uint32_t zone,uint64_t ms,wl3_cel_dead **record) {
    wl3_cel_dead *dead=claim_dead(deads,net,zone);
    if(record)*record=dead;
    if(!dead)return WL3_CEL_LISTED_COUNTED;
    /* A fight net id of 0 (no combatZone here at the death, or its get_netId unread) is unknown, not another fight. */
    if(!dead->zone_net)dead->zone_net=zone;
    else if(zone && dead->zone_net!=zone)start_over(dead,zone);
    if(dead->died)++dead->turns;
    if(!dead->removed) {
        if(!dead->waiting){dead->waiting=true;dead->wait_from=ms;}
        if(ms<dead->wait_from+WL3_CEL_REMOVAL_WAIT_MS)return WL3_CEL_LISTED_WAIT;
    }
    if(!dead->listed++)return WL3_CEL_LISTED_FIRST;
    return (dead->listed&(dead->listed-1u))?WL3_CEL_LISTED_COUNTED:WL3_CEL_LISTED_AGAIN;
}

wl3_cel_turn wl3_cel_turn_kind(bool guarded,int round,const wl3_cel_npc *npc) {
    if(guarded)return WL3_CEL_TURN_GUARDED;
    if(npc && npc->turns==0 && npc->start_frame!=WL3_CEL_NONE && (npc->start_queued || round>1))return WL3_CEL_TURN_JOINER;
    return WL3_CEL_TURN_PLAIN;
}

unsigned wl3_cel_budget(wl3_cel_line kind) {
    static const unsigned budget[WL3_CEL_LINE_KINDS]={200u,50u,50u,50u};
    return kind<WL3_CEL_LINE_KINDS?budget[kind]:0u;
}
bool wl3_cel_admit(unsigned written[WL3_CEL_LINE_KINDS],wl3_cel_line kind) {
    if(!written || kind>=WL3_CEL_LINE_KINDS || written[kind]>=wl3_cel_budget(kind))return false;
    ++written[kind];
    return true;
}

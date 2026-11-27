#pragma once
#include <stdbool.h>
#include <stdint.h>

/* Frames are this peer's Time.frameCount; WL3_CEL_NONE means not seen. */
#define WL3_CEL_NONE (-1)

typedef struct {
    uint32_t net;
    int start_frame;
    bool start_queued; /* FinishedSpawned was false then, so the base game queued the start */
    int end_frame;
    int turns;
    unsigned touched;
} wl3_cel_npc;
#define WL3_CEL_NPCS 128u
typedef struct {
    wl3_cel_npc slot[WL3_CEL_NPCS];
    unsigned clock;
} wl3_cel_npcs;
/* Lookups only: no record is claimed, so an NPC this peer never saw start or end evicts none. */
wl3_cel_npc *wl3_cel_npc_find(wl3_cel_npcs *npcs,uint32_t net);
wl3_cel_npc *wl3_cel_npc_touch(wl3_cel_npcs *npcs,uint32_t net);
void wl3_cel_started(wl3_cel_npcs *npcs,uint32_t net,int frame,bool queued);
void wl3_cel_ended(wl3_cel_npcs *npcs,uint32_t net,int frame);

#define WL3_CEL_ZONES 8u
typedef struct {
    const void *zone[WL3_CEL_ZONES];
    int frame[WL3_CEL_ZONES];
    unsigned next;
    int last;
} wl3_cel_ends;
void wl3_cel_ends_reset(wl3_cel_ends *ends);
void wl3_cel_zone_ended(wl3_cel_ends *ends,const void *zone,int frame);
int wl3_cel_end_frame(const wl3_cel_ends *ends,const void *zone);
int wl3_cel_since(int then,int now);

/* ms is this peer's monotonic clock. */
typedef struct {
    uint32_t net;
    uint32_t zone_net;
    bool died;
    uint64_t died_ms;
    int died_frame;
    bool removed;
    bool waiting;
    uint64_t wait_from;
    unsigned turns;
    unsigned listed;
    unsigned touched;
} wl3_cel_dead;
#define WL3_CEL_DEAD_RECORDS 64u
typedef struct {
    wl3_cel_dead slot[WL3_CEL_DEAD_RECORDS];
    unsigned clock;
} wl3_cel_deads;
wl3_cel_dead *wl3_cel_dead_find(wl3_cel_deads *deads,uint32_t net);
void wl3_cel_died(wl3_cel_deads *deads,uint32_t net,uint32_t zone,uint64_t ms,int frame);
wl3_cel_dead *wl3_cel_removed(wl3_cel_deads *deads,uint32_t net,uint32_t zone);
/* Its fight's turn starts that found it dead in the list since its death here; WL3_CEL_NONE without a death here. */
int wl3_cel_turns_since_death(const wl3_cel_dead *dead);

/* The wait for a removal that may still be on its way. The host queues RemoveFromCombat_Server 0.01 s of real time
 * after the death (Mob.SetState_Dead), though the removal has been seen to reach the host's own client and each
 * guest in the same frame as its RpcDie (0-2 ms), and the host sets the NPC dead before its own client runs RpcDie,
 * so a turn start can find it dead and listed first. */
#define WL3_CEL_REMOVAL_WAIT_MS 2000u
typedef enum { WL3_CEL_LISTED_WAIT, WL3_CEL_LISTED_FIRST, WL3_CEL_LISTED_AGAIN, WL3_CEL_LISTED_COUNTED } wl3_cel_listed;
wl3_cel_listed wl3_cel_listed_dead(wl3_cel_deads *deads,uint32_t net,uint32_t zone,uint64_t ms,wl3_cel_dead **record);

typedef enum { WL3_CEL_TURN_PLAIN, WL3_CEL_TURN_GUARDED, WL3_CEL_TURN_JOINER } wl3_cel_turn;
/* A client's turn start: a host never reaches the zone store. */
wl3_cel_turn wl3_cel_turn_kind(bool guarded,int round,const wl3_cel_npc *npc);

typedef enum { WL3_CEL_LINE_END, WL3_CEL_LINE_GUARD, WL3_CEL_LINE_JOINER, WL3_CEL_LINE_LATE, WL3_CEL_LINE_KINDS } wl3_cel_line;
bool wl3_cel_admit(unsigned written[WL3_CEL_LINE_KINDS],wl3_cel_line kind);
unsigned wl3_cel_budget(wl3_cel_line kind);

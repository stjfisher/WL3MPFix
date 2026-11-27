#pragma once
#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>
bool wl3_own_creation_resume_active(void);
int wl3_own_creation_resume_begin(uint32_t token); /* 1 ready, -1 waiting for frozen editor ACKs, 0 failed */
bool wl3_own_creation_resume_snapshot(void *save_data);
bool wl3_own_creation_resume_seed(void);
void wl3_own_creation_resume_finish(bool success);
void wl3_own_creation_resume_tick(void);
void wl3_own_creation_reset_ready(void);
/* Game thread only; borrowed Pc pointers, valid only for the current call.
 * Returns total matches, copies at most capacity. Never combines guest owners. */
size_t wl3_own_pcs(int faction, void **out, size_t capacity);
int wl3_own_faction(void *pc);
bool wl3_own_is_ranger(void *pc); /* Native virtual companion classification, not cached Pc.companionId. */
bool wl3_own_creation_active(void); /* Native ConversationManager creation-stage flag. */
/* Pure ownership wire codec. Arrays: netIds[N], [magic,version,owner[N]]. */
#define WL3_OWN_MAX 6
#define WL3_OWN_MAGIC 0x574c334fu
typedef struct { uint32_t net_id; int faction; } wl3_own_entry;
int wl3_own_slot(int faction);
int wl3_own_next(int faction, unsigned present);
bool wl3_own_decode(const uint32_t *ids,size_t n,const uint32_t *owners,size_t m,wl3_own_entry out[WL3_OWN_MAX]);
bool wl3_own_encode(const wl3_own_entry *entries,size_t n,uint32_t ids[WL3_OWN_MAX],uint32_t owners[WL3_OWN_MAX+2]);
bool wl3_own_quorum(unsigned present,unsigned ready);
void *wl3_own_trade_side(void *trade,int faction);
bool wl3_own_trade_accepted(int faction);
void wl3_own_trade_view(int faction); /* scoped UI projection; -1 restores aggregate */
void wl3_own_remember(int runtime_id,int intended_faction);
int wl3_own_intended_owner(int runtime_id,int fallback); /* own_save's intended owner, fallback when unknown/inactive */
void wl3_own_creation_prepare(void *window);
int wl3_own_controller(int intended_faction,unsigned present);
bool wl3_own_sync_owners(const wl3_own_entry *entries,size_t count);
bool wl3_own_propose(int runtime_id,int faction);
bool wl3_own_accept(bool value);
bool wl3_own_parse_int(const char *text,int *out);
/* h1 control schema 2. Epochs are issued by the host; the transport supplies
 * sender. No request has a serialized sender identity. */
#define WL3_OWN_CONTROL_VERSION 2u
typedef struct {
    uint32_t epoch,revision,present,votes,confirmed,preparing,closed;
} wl3_own_ballot;
bool wl3_own_ballot_match(const wl3_own_ballot *s,uint32_t epoch,uint32_t revision);
bool wl3_own_ballot_edit(wl3_own_ballot *s);
bool wl3_own_ballot_vote(wl3_own_ballot *s,int sender,uint32_t epoch,uint32_t revision,bool yes);
bool wl3_own_ballot_confirm(wl3_own_ballot *s,int sender,uint32_t epoch,uint32_t revision);
bool wl3_own_ballot_reset(wl3_own_ballot *s,int sender,unsigned mask);
bool wl3_own_can_propose(int sender,int controller,int destination,unsigned present);
wl3_own_ballot wl3_own_trade_ballot(void);
wl3_own_ballot wl3_own_ready_ballot(int lobby_context);
typedef struct {uint32_t token;size_t count,backup_count;uint64_t map_hash,backup_hash;} wl3_own_checkpoint_info;
wl3_own_checkpoint_info wl3_own_checkpoint_snapshot(void);

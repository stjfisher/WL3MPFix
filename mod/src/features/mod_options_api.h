#pragma once
#include <stddef.h>
#include <stdint.h>
/* t51 + t59. Option order is the menu order and the wire bit order. Adding an option moves the lock bit, which
 * changes the wire layout: bump WL3_MO_VERSION and the mod-options token in game/protocol.c with it. */
enum { WL3_MO_SQUAD, WL3_MO_RESPEC, WL3_MO_LONE, WL3_MO_PARTY, WL3_MO_EXIT, WL3_MO_SHARED_TURNS, WL3_MO_TWO_WAY_LOS,
       WL3_MO_RECOVER, WL3_MO_SHARED_XP, WL3_MO_COUNT };
#define WL3_MO_BIT_LOCKED (1u<<WL3_MO_COUNT)   /* host state only: Lone Wolf is permanent in the loaded campaign */
#define WL3_MO_BITS_MASK ((WL3_MO_BIT_LOCKED<<1)-1u)
/* 0x7ED1/0x7ED2 wire byte, and so the 2P capability test: a peer on another version fails the HELLO/ACK in either
 * role. */
#define WL3_MO_VERSION 5
#define WL3_MO_REQUEST 0x7ED0u
#define WL3_MO_STATE 0x7ED1u
#define WL3_MO_HELLO 0x7ED2u
/* Campaign Lone Wolf state, carried in the save (mod_options_campaign.c). */
enum { WL3_MO_LW_OFF, WL3_MO_LW_ON, WL3_MO_LW_LOCKED };
#define WL3_MO_LEDGER_MAX 32
#define WL3_MO_KEY_MAX 24
typedef struct { char key[WL3_MO_KEY_MAX]; int extra; } wl3_mo_entry;
typedef struct { int lw; int count; wl3_mo_entry e[WL3_MO_LEDGER_MAX]; } wl3_mo_campaign;

/* Pure policies (mod_options_logic.c). Negative/implausible inputs fail without a mutation. */
int wl3_mo_grant(int enabled,int party_count,int earned,int unspent,int spent);
/* t59: floor = 2*native earned budget + extra, extra = ledger of non-level skill value. */
int wl3_mo_grant2(int enabled,int party_count,int earned,int extra,int unspent,int spent);
/* Book/booth free rank under Lone Wolf: active doubles the increase, capped at the native 10. */
int wl3_mo_book_rank(int base,int requested,int active);
/* "Leave areas without gathering": conversations whose travel response waits behind an all-present conditional,
 * by FlowChart.FilenameHash. active_combats < 0: the count could not be read. */
int wl3_mo_travel_conversation(int file_hash);
typedef enum {
    WL3_MO_TRAVEL_OFF,
    WL3_MO_TRAVEL_NOT_LISTED,
    WL3_MO_TRAVEL_COMBAT_UNKNOWN,
    WL3_MO_TRAVEL_COMBAT,
    WL3_MO_TRAVEL_ALLOWED
} wl3_mo_travel;
wl3_mo_travel wl3_mo_conv_travel(int exit_on,int file_hash,int active_combats);
int wl3_mo_may_respec(int enabled,int sender,int owner,int combat,int pending);
int wl3_mo_skill_id(int id);
int wl3_mo_decode(const unsigned char *p,size_t n,unsigned *bits);
void wl3_mo_encode(unsigned char out[8],unsigned bits);
/* The Mod Options tab: an option's row (available: wl3_mo_available), and the session line it adds under the
 * row's description (NULL for none). two_player is MaxPlayers=2, not two players in a 3P game: the 3P lobby
 * fingerprint keeps other versions out. */
typedef enum { WL3_MO_ROW_OFFERED, WL3_MO_ROW_UNAVAILABLE, WL3_MO_ROW_NOT_OFFERED } wl3_mo_row;
typedef struct { int guest; int two_player; int peers_capable; } wl3_mo_session;
wl3_mo_row wl3_mo_tab_row(int option,int available);
const char *wl3_mo_tab_line(int option,int available,wl3_mo_session session);
int wl3_mo_needs_provider(int option);
/* Campaign marker <wl3mpOptions>..</wl3mpOptions> (ASCII); key "c<companionId>" or "n<fnv64 of UTF-16 name>". */
int wl3_mo_key(int companion_id,const uint16_t *name,int length,char out[WL3_MO_KEY_MAX]);
int wl3_mo_ledger_get(const wl3_mo_campaign *c,const char *key);
int wl3_mo_ledger_add(wl3_mo_campaign *c,const char *key,int delta);
size_t wl3_mo_campaign_format(const wl3_mo_campaign *c,char *out,size_t capacity);
/* Parses the element found in UTF-16 text (searching only the final `window` code units). 1 = found and valid. */
int wl3_mo_campaign_parse(const uint16_t *text,size_t length,size_t window,wl3_mo_campaign *out);

/* Runtime, main thread only. Guest values are session scoped, never written to ini. wl3_mo_value is the host's
 * setting at the moment of the call (a guest's copy follows the host's state message); it doesn't fold in
 * wl3_mo_available or wl3_mo_peer_capable. */
int wl3_mo_value(int option);
int wl3_mo_write(int option,int value);
/* Restore defaults: every option to its default, except that an unavailable one keeps its ini value. Lone Wolf:
 * outside a campaign its arm (LoneWolf=1) is cleared; in a loaded campaign nothing changes, as the setting is the
 * campaign's. */
void wl3_mo_restore_defaults(void);
int wl3_mo_guest(void);
int wl3_mo_ready(void);
int wl3_mo_peer_capable(void); /* read-only: every connected peer has this mod's options wire, WL3_MO_VERSION (2P HELLO/ACK, 3P registry, SP 1) */
/* An option for which wl3_mo_needs_provider is 1 is available while the feature that implements it is active;
 * that feature calls wl3_mo_provide from its post-init. Other options are always available. */
struct wl3_feature;
void wl3_mo_provide(int option,const struct wl3_feature *feature);
int wl3_mo_available(int option);
int wl3_mo_lone_locked(void);   /* effective: host campaign LOCKED, or the host's locked bit on a guest */
int wl3_mo_lone_armed(void);    /* host ini LoneWolf=1: adopt for the next campaign without a marker */
void wl3_mo_disarm_lone(void);  /* one-shot arm consumed (writes LoneWolf=0) */
void wl3_mo_receive_state(const unsigned char *p,size_t n);
void wl3_mo_receive_request(int sender,const unsigned char *p,size_t n);
void wl3_mo_tick(void);
/* Called at the end of each wl3_mo_tick (UpdateCache.Update, once a frame, while mod_options is active), in the order
 * added, for a feature with no frame hook of its own. One slot per feature; 0: NULL, or every slot holds another
 * observer. Adding an observer again keeps its slot. */
#define WL3_MO_TICK_OBSERVERS 4
int wl3_mo_add_tick_observer(void (*observer)(void));
void wl3_mo_gameplay_tick(void);
void wl3_mo_ui_tick(void);
int wl3_mo_respec(void *pc);
int wl3_mo_can_respec(void *pc);
int wl3_mo_budget(void *pc,int *spent,int *earned); /* read-only acceptance totals */
int wl3_mo_party_humans(void);  /* rangers + companions in Game.pcs (Lone Wolf counts these), -1 unknown */
int wl3_mo_in_play(void);
void *wl3_mo_element(int option);
void *wl3_mo_tab(void);
int wl3_mo_mode(void); /* read-only native category selection for acceptance */
void *wl3_mo_respec_button(void);
/* Campaign state (host only; guests always see OFF here and use the host's bits). */
int wl3_mo_campaign_available(void);
int wl3_mo_campaign_lw(void);
int wl3_mo_campaign_in_game(void);
int wl3_mo_campaign_set(int on);       /* menu toggle in a campaign; refuses to switch a LOCKED campaign off */
void wl3_mo_campaign_activate(void);   /* first time Lone Wolf is in effect: ON -> LOCKED */
int wl3_mo_campaign_extra(void *pc);   /* ledger value for this PC, 0 when unknown */
void wl3_mo_campaign_tick(void);
int wl3_mo_lone_active(int party_count); /* Lone Wolf grants/doubling apply now (host) */
int wl3_mo_human(void *pc);            /* ranger or companion (player faction, not the Kodiak) */
void wl3_mo_campaign_grant_scope(int on); /* our own Lone Wolf CallRpcGiveSkillPoints is not free value */
/* Party-wide skills (mod_skill.c) query this; 1 = use the whole party. */
int wl3_mo_party_skills(void);
/* 2P uses public UNET handlers with a bounded HELLO; 3P uses netmsg.h. */
int wl3_mo_transport_init(void);
void wl3_mo_transport_tick(void);
int wl3_mo_transport_ready(void);
int wl3_mo_transport_request(const unsigned char *p,size_t n);
void wl3_mo_transport_broadcast(const unsigned char *p,size_t n);
void wl3_mo_transport_forget(void);
int wl3_mo_test_vanilla(int on); /* local harness caller only; ignored outside MaxPlayers=2 */

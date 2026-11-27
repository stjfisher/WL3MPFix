#pragma once
#include "../core/il2cpp.h"
#include "../game/players.h"

typedef struct { float r,g,b,a; } wl3_ui_color;
/* Main-thread APIs. Returned managed objects are borrowed for this callback;
 * callers retaining them must own a wl3_gc_handle. Invalid faction => NULL. */
const char *wl3_ui_short_label(int faction);
Il2CppString *wl3_ui_display_name(int faction);
void *wl3_ui_profile(int faction);
int wl3_ui_player_color(int faction,wl3_ui_color *out);
int wl3_ui_health_color(int faction,wl3_ui_color *out);
int wl3_ui_distinct(void); /* Only when three players are actually present. */
int wl3_ui_panel_owner(int local,unsigned present_mask,int panel_index);
int wl3_ui_panel_accepts(int owner,int character_owner);
/* Combat movement-indicator colour policy (pure, ui_logic.c). */
int wl3_ui_indicator_greenish(const float colour[4]);
void wl3_ui_indicator_tint(const float asset[4],const float *player_rgb_or_null,int hdr,float out[4]);
int wl3_ui_indicator_owner(int local,int selected_zone_faction,const int *zone_factions,int count);
/* Tints the green-dominant parts of a movement-indicator copy under go in owner's colour (ui_presentation; with it off
 * nothing is painted and the copy keeps the asset's look). A renderer keeps the colour; a decal takes its asset colour
 * back on each OnEnable, so wl3_ui_paint_indicator_decals repaints only the decals after each later show. Returns the
 * parts painted. */
int wl3_ui_paint_indicator(void *go,int owner);
int wl3_ui_paint_indicator_decals(void *go,int owner);
int wl3_ui_inventory_encode(int faction,const char *uid,char *out,size_t capacity);
int wl3_ui_inventory_decode(const char *wire,const char **uid);
/* Revive portrait refresh policy (pure, ui_logic.c). hp is read after the transition; pending means an earlier
 * refresh of this PC is still waiting for hp >= 1. */
typedef enum { WL3_UI_REVIVE_NONE, WL3_UI_REVIVE_REVIVED, WL3_UI_REVIVE_HP_RESTORED } wl3_ui_revive_reason;
typedef struct { wl3_ui_revive_reason refresh; int wait_for_hp; } wl3_ui_revive_step;
wl3_ui_revive_step wl3_ui_revive_refresh(int old_state,int new_state,int hp,int pending);
/* The PCs still waiting for hp >= 1, keyed by address and compared only (a reused address costs one harmless extra
 * refresh). Zero-initialised is empty; setting a waiting PC again extends its deadline. */
#define WL3_UI_REVIVE_SLOTS 16
#define WL3_UI_REVIVE_WAIT_MS 30000u
typedef struct { const void *pc[WL3_UI_REVIVE_SLOTS]; uint64_t until[WL3_UI_REVIVE_SLOTS]; } wl3_ui_revive_pending;
int wl3_ui_revive_pending_has(const wl3_ui_revive_pending *table,const void *pc,uint64_t now_ms);
int wl3_ui_revive_pending_set(wl3_ui_revive_pending *table,const void *pc,uint64_t now_ms); /* 0: table full */
void wl3_ui_revive_pending_clear(wl3_ui_revive_pending *table,const void *pc);
int wl3_ui_reference_faction(void *reference);
int wl3_ui_component_owner(void *component); /* remote HUD ancestor owner, or -1 */
int wl3_ui_copied_panels(void **out,int capacity); /* the copied remote panels, hidden ones included; borrowed */
void *wl3_ui_selected_pc(int faction);
void wl3_ui_set_selected_pc(int faction,void *pc);

/* Shared UI implementation utilities: metadata-resolved, exception checked. */
void *wl3_ui_get(void *object,const char *field);
int wl3_ui_read(void *object,const char *field,void *out);
int wl3_ui_write_value(void *object,const char *field,void *value); /* scalar/value types only */
int wl3_ui_store(void *object,const char *field,void *value);
void *wl3_ui_singleton(const char *ns,const char *type);
const MethodInfo *wl3_ui_method(void *object,const char *name,int argc);
/* Exact overload: declared method of klass with this name whose code is at rva (dump.cs). */
const MethodInfo *wl3_ui_method_rva(Il2CppClass *klass,const char *name,DWORD rva);
void *wl3_ui_call(void *object,const char *name,int argc,void **args);
void *wl3_ui_invoke(const MethodInfo *method,void *object,void **args);
int wl3_ui_invoke_checked(const MethodInfo *method,void *object,void **args,void **result);
int wl3_ui_invoke_quiet(const MethodInfo *method,void *object,void **args,void **result); /* no line for an exception: the caller logs */
void *wl3_ui_unbox(void *object);
void *wl3_ui_item(void *list,int index);
int wl3_ui_count(void *list);
void *wl3_ui_clone(void *component,void *parent,const char *name,float dy);
void wl3_ui_active(void *component,int enabled);
int wl3_ui_alive(void *unity_object);
void wl3_ui_label(void *label,int faction);
void wl3_ui_utf8(void *string,char *out,size_t size);
void wl3_ui_capture_profile(uint64_t steam_id,void *profile);
void *wl3_ui_component(void *game_object,const char *ns,const char *type);
void *wl3_ui_components(void *game_object,const char *ns,const char *type); /* includes inactive children; borrowed array */
void *wl3_ui_reference(int faction);
void *wl3_ui_voice(int faction);
int wl3_ui_voice_talking(int faction);
Il2CppString *wl3_ui_local_voice_name(void); /* call only before Dissonance Start */

/* Waiting presentation only: never completes/cancels a gameplay operation.
 * Main thread, dense mask bits 1=host,2=A,4=B. Set before showing the prompt,
 * update after every acknowledgement/retirement, clear on every terminal path.
 * Unknown identities: clear rather than manufacture a mask from player count.
 * COMBAT (who is still acting in a shared player phase) is set by each peer from the phase of its own fight, so the
 * host doesn't send it and a guest ignores it on the wire. */
enum wl3_ui_wait_context { WL3_UI_WAIT_TRANSITION, WL3_UI_WAIT_TRAVEL,
    WL3_UI_WAIT_SAVE, WL3_UI_WAIT_READY, WL3_UI_WAIT_LOBBY, WL3_UI_WAIT_COMBAT, WL3_UI_WAIT_COUNT };
void wl3_ui_set_waiting(int context,unsigned faction_mask);
unsigned wl3_ui_get_waiting(int context);
Il2CppString *wl3_ui_waiting_text(int context); /* borrowed; NULL for empty/unknown */
int wl3_ui_bind_waiting(int context,void *tmp_label); /* retain+refresh existing label */
void wl3_ui_unbind_waiting(void *tmp_label); /* before reusing a producer's label */
void wl3_ui_poll_save_waiting(void); /* main-thread native sender-update observer */
int wl3_ui_format_waiting(unsigned mask,const char *const names[3],char *out,size_t size);
int wl3_ui_wait_decode(const unsigned char *wire,size_t len,int *context,unsigned *mask);
/* Lobby vacancy presentation; count excludes placeholders. Zero rows denotes
 * initialization/teardown, not an established lobby. Main-thread helpers. */
int wl3_ui_lobby_empty_count(int max_players,int player_count);
int wl3_ui_lobby_slots_enabled(void);
int wl3_ui_lobby_empty_update(void *staging);
void wl3_ui_lobby_empty_navigation(void *staging);
void wl3_ui_lobby_empty_cleanup(void *staging);

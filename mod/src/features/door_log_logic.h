#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* Return addresses (call site + 5) of InteractableToggle's five calls to EventInfo_InteractableToggle.Create (re/xrefs.py). */
#define WL3_DL_RET_TOGGLE 0xCE1450u     /* OnClientExecuteToggleInteraction: active = !active */
#define WL3_DL_RET_ACTIVATE 0xCE10F4u   /* OnClientActivate: active = true */
#define WL3_DL_RET_DEACTIVATE 0xCE116Fu /* OnClientDeactivate: active = false */
#define WL3_DL_RET_UNLOCK 0xCE1839u     /* OnClientUnlock: active = !deactivateOnUnlock */
#define WL3_DL_RET_PUBLISH 0xCE1956u    /* PublishToggleEvent: writes nothing */
typedef enum { WL3_DL_BY_TOGGLE, WL3_DL_BY_ACTIVATE, WL3_DL_BY_DEACTIVATE, WL3_DL_BY_UNLOCK, WL3_DL_BY_PUBLISH, WL3_DL_BY_OTHER } wl3_dl_path;
wl3_dl_path wl3_dl_path_of(uint32_t return_rva);

#define WL3_DL_DOORS 512u
typedef struct {
    uint64_t key;
    uint32_t changes, touched;
    bool open, used;
} wl3_dl_door;
typedef struct {
    wl3_dl_door door[WL3_DL_DOORS];
    uint32_t clock;
} wl3_dl_book;
/* These UniqueIds key as WL3_DL_NO_KEY, which gets no book entry (doors with one would share it): an empty or missing
 * id; Guid.Empty's string, which Interactable.get_UniqueId returns for a door with no id of its own
 * (InstanceID.EmptyGuidString); and one that fills WL3_DL_ID_SIZE, since wl3_ui_utf8 may have cut it short. */
#define WL3_DL_NO_KEY 0u
#define WL3_DL_EMPTY_GUID "00000000-0000-0000-0000-000000000000"
#define WL3_DL_ID_SIZE 160u
uint64_t wl3_dl_key(const char *unique_id);
void wl3_dl_scene_start(wl3_dl_book *book, uint64_t key, bool open);
typedef struct {
    bool known, was_open, changed, counted;
    uint32_t changes;
} wl3_dl_step;
typedef enum { WL3_DL_EARLIER_FROM_BOOK, WL3_DL_EARLIER_CLOSED, WL3_DL_EARLIER_OPEN } wl3_dl_earlier;
/* A door the book lacks takes the entry touched longest ago. */
wl3_dl_step wl3_dl_observe(wl3_dl_book *book, uint64_t key, bool open, wl3_dl_earlier earlier);
bool wl3_dl_change_wants_line(wl3_dl_book *book, uint64_t key, bool open, wl3_dl_path path, wl3_dl_step *step);

typedef enum { WL3_DL_APPLIED, WL3_DL_REFUSED_BUT_APPLIED, WL3_DL_CHANGED_BACK, WL3_DL_NOT_APPLIED, WL3_DL_REFUSED } wl3_dl_outcome;
/* StartInteractionImpl with okToInteract set toggles the door only when InteractWithModifiers lets it on this PC; with it
 * clear nothing changes (with a character it runs FailedToInteract, which writes nothing). moved: a Create inside it
 * reported a state other than the one before (a listener can write the door back inside the same call). */
wl3_dl_outcome wl3_dl_outcome_of(bool ok, bool before_open, bool after_open, bool moved);

typedef struct {
    bool has_mob, open, destroyed, held, done, object_active;
} wl3_dl_door_facts;
/* The first of the host's refusal tests that the door's state on this PC fails. With a character: Interactable.Interact
 * asks InteractableDoor.OnClientCanInteract (open, destroyed, currentMobObj set), then OnServerTryToInteract asks
 * GameObject.activeInHierarchy and amDoneInteraction; with none, OnServerTryToInteract asks destroyed and
 * activeInHierarchy. */
const char *wl3_dl_refusal(const wl3_dl_door_facts *f);

typedef struct {
    const char *id;
    float at[3];
    bool has_at;
} wl3_dl_where;
typedef struct {
    const char *name;
    uint32_t net;
    int faction;
    bool present;
} wl3_dl_who;
#define WL3_DL_CONNECTIONS 8u
typedef struct {
    int id[WL3_DL_CONNECTIONS], faction[WL3_DL_CONNECTIONS];
    size_t count;
    bool readable, more;
} wl3_dl_guests;
typedef struct {
    wl3_dl_where door;
    wl3_dl_who by;
    uint64_t uid;
    int type;
    wl3_dl_outcome outcome;
    bool before_open, after_open, host;
    wl3_dl_step step;
    const char *refusal, *holder;
    const wl3_dl_guests *guests;
    int local;
} wl3_dl_interaction;
size_t wl3_dl_format_interaction(char *out, size_t size, const wl3_dl_interaction *i);
typedef struct {
    wl3_dl_where door;
    uint64_t uid;
    bool before_open, now_open;
    wl3_dl_step step;
    int local;
} wl3_dl_thrown;
size_t wl3_dl_format_thrown(char *out, size_t size, const wl3_dl_thrown *t);
typedef struct {
    wl3_dl_where door;
    wl3_dl_path path;
    uint32_t caller;
    bool destroyed, open, host;
    wl3_dl_step step;
    const wl3_dl_guests *guests;
    int local;
} wl3_dl_change;
size_t wl3_dl_format_change(char *out, size_t size, const wl3_dl_change *c);
size_t wl3_dl_format_scene_start(char *out, size_t size, const wl3_dl_where *door, int local);
typedef struct {
    wl3_dl_where door;
    wl3_dl_who by;
    bool open, host, runs_now;
    int type, local;
} wl3_dl_request;
size_t wl3_dl_format_request(char *out, size_t size, const wl3_dl_request *r);
typedef struct {
    wl3_dl_where door;
    wl3_dl_who by;
    bool open, runs_now;
    int sender, local;
} wl3_dl_receipt;
size_t wl3_dl_format_receipt(char *out, size_t size, const wl3_dl_receipt *r);

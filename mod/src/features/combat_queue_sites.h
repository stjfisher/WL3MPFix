#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* Every path into a LocalPlayerPartyInput command in GameAssembly.dll 1.6.9, with the class that says what the queue
 * does with it: each call or tail jump into a CallCmd* method (a call is looked up by its return address, a jump is
 * hooked at the site), each InvokeCmdCmd* entry (the guests' commands on the host), the calls into Cmd* bodies from
 * outside those two doors, and the other senders of NetworkBehaviour.SendCommandInternal. The build-time scan
 * (mod/tools/verify_command_sites.py) checks the binary against these tables, so a path nobody classified fails the
 * build. */
typedef enum {
    WL3_CQ_ROW_HOST_UI,
    WL3_CQ_ROW_HOST_AI,
    WL3_CQ_ROW_SCRIPT,
    WL3_CQ_ROW_MOVE,
    WL3_CQ_ROW_FACING,
    WL3_CQ_ROW_EQUIPMENT,
    WL3_CQ_ROW_INVENTORY,
    WL3_CQ_ROW_END_TURN,
    WL3_CQ_ROW_CLIENT_ONLY,
    WL3_CQ_ROW_CONVERSATION_JOIN,
    WL3_CQ_ROW_OUT_OF_COMBAT,
    WL3_CQ_ROW_KINDS
} wl3_cq_row_class;
typedef struct {
    uint32_t rva;
    bool jump;
    const char *target, *caller;
    wl3_cq_row_class klass;
} wl3_cq_row;
extern const wl3_cq_row wl3_cq_rows[];
extern const size_t wl3_cq_row_count;
const char *wl3_cq_row_class_name(int klass);
/* The call row into target (a CallCmd* name) that returns to ret_rva, or NULL. */
const wl3_cq_row *wl3_cq_row_returning(const char *target, uint32_t ret_rva);
/* The jump row at site_rva, or NULL. */
const wl3_cq_row *wl3_cq_row_jumping(uint32_t site_rva);

/* HOLD: queued; MOVE and CHANGE: checked against the queue (a move also against the member's end); TAKEN: an equip from
 * the inventory, passed and logged; GRANT: items the game gives, passed; reads = the entry's NetworkReader calls in
 * order, which the decoders follow. */
typedef enum {
    WL3_CQ_ENTRY_HOLD,
    WL3_CQ_ENTRY_MOVE,
    WL3_CQ_ENTRY_CHANGE,
    WL3_CQ_ENTRY_TAKEN,
    WL3_CQ_ENTRY_GRANT,
    WL3_CQ_ENTRY_PASS,
    WL3_CQ_ENTRY_END_TURN
} wl3_cq_entry_class;
typedef struct {
    const char *name;
    uint32_t rva;
    wl3_cq_entry_class klass;
    const char *reads, *why;
} wl3_cq_entry;
extern const wl3_cq_entry wl3_cq_entries[];
extern const size_t wl3_cq_entry_count;
const char *wl3_cq_entry_class_name(int klass);
const wl3_cq_entry *wl3_cq_entry_named(const char *name);

/* The CallCmd* methods the queue hooks, in the order of the held commands (wl3_cq_entry_id), and the tracking site. */
typedef struct {
    const char *name;
    uint32_t rva;
} wl3_cq_method;
extern const wl3_cq_method wl3_cq_hooked_calls[];
extern const size_t wl3_cq_hooked_call_count;
#define WL3_CQ_ADD_ACTION_RVA 0xEBE010u

/* The methods combat_queue hooks or whose calls it patches beside the command doors, each with every call or tail jump
 * into it in GameAssembly.dll 1.6.9, classified; the build-time scan checks the binary against them. UI: a player's UI
 * test or action, which says no while its character is busy on this peer; END_TURN: the End Turn button's test, which
 * passes; THROUGH: a listed method whose own callers are classified in its table; APPLY: an equip's apply on every peer
 * (an RPC's, a load's, a loot or preview copy's), under which the equip check answers as the game does; PATCHED: a call
 * combat_queue redirects (WL3_CALL). */
typedef enum {
    WL3_CQ_GATE_UI,
    WL3_CQ_GATE_END_TURN,
    WL3_CQ_GATE_THROUGH,
    WL3_CQ_GATE_APPLY,
    WL3_CQ_GATE_PATCHED,
    WL3_CQ_GATE_CLASSES
} wl3_cq_gate_class;
typedef struct {
    uint32_t rva;
    bool jump;
    const char *caller;
    wl3_cq_gate_class klass;
} wl3_cq_gate_row;
/* HOOKED: its entry is hooked, so every path in reaches the detour; PATCHED_CALLS: only the listed calls are redirected,
 * so the scan also requires that no delegate can be built to it; SCANNED: not hooked, its callers listed for a gate
 * that one of them reaches. */
typedef enum { WL3_CQ_HOOKED, WL3_CQ_PATCHED_CALLS, WL3_CQ_SCANNED } wl3_cq_gate_kind;
typedef struct {
    const char *method;
    uint32_t rva;
    wl3_cq_gate_kind kind;
    const wl3_cq_gate_row *rows;
    size_t count;
} wl3_cq_gate;
enum {
    WL3_CQ_GID_CAN_COMMAND,
    WL3_CQ_GID_CAN_ACTIVATE,
    WL3_CQ_GID_EQUIP_BLOCKED,
    WL3_CQ_GID_CAN_EQUIP,
    WL3_CQ_GID_CAN_EQUIP_ITEM,
    WL3_CQ_GID_CLIENT_EQUIP,
    WL3_CQ_GID_CLIENT_EQUIP_ITEM,
    WL3_CQ_GID_SWAP,
    WL3_CQ_GID_APPLY_MODS,
    WL3_CQ_GATES
};
extern const wl3_cq_gate wl3_cq_gates[WL3_CQ_GATES];
const char *wl3_cq_gate_class_name(int klass);
const char *wl3_cq_gate_kind_name(int kind);
const wl3_cq_gate_row *wl3_cq_gate_returning(int gate, uint32_t ret_rva);

typedef struct { const char *caller, *body; } wl3_cq_exception;
extern const wl3_cq_exception wl3_cq_body_exceptions[];
extern const size_t wl3_cq_body_exception_count;
extern const char *const wl3_cq_other_senders[];
extern const size_t wl3_cq_other_sender_count;

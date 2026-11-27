#pragma once
#include "log_cap.h"
#include <stdbool.h>
#include <stdint.h>

typedef enum { WL3_PREPARE_KEEP, WL3_PREPARE_FIRE, WL3_PREPARE_NOTHING_LEFT } wl3_prepare_charge_action;
wl3_prepare_charge_action wl3_prepare_at_attack_charge(bool server, bool pending, int ap_left);
bool wl3_prepare_net_clears(bool server, bool pending);
bool wl3_prepare_lucky_completion(uint32_t lucky_call_return_rva);

typedef enum { WL3_LATE_NO_CHARGE, WL3_LATE_ATTACK, WL3_LATE_PATH, WL3_LATE_COMPUTED } wl3_late_kind;
typedef struct {
    wl3_late_kind kind;
    bool lucky;
    int charge;     /* for WL3_LATE_COMPUTED not known before it */
    bool started;   /* an attack whose first shot's effects have played */
    bool ends_turn;
} wl3_late_action;
typedef enum { WL3_LATE_LEAVE, WL3_LATE_CANCEL, WL3_LATE_CANCEL_AT_CHARGE, WL3_LATE_UNCOVERED } wl3_late_verdict;
wl3_late_verdict wl3_prepare_late_verdict(const wl3_late_action *action);

#define WL3_PREPARE_LOG_LIMIT 200u

typedef struct { uintptr_t pc, action, zone; } wl3_prepare_entry;
#define WL3_PREPARE_SLOTS 16u
typedef struct { wl3_prepare_entry entry[WL3_PREPARE_SLOTS]; unsigned next; } wl3_prepare_book;
/* False when the book already holds the character and action (its fight is updated); a full book overwrites its oldest
 * slot. */
bool wl3_prepare_book_add(wl3_prepare_book *book, wl3_prepare_entry entry);
bool wl3_prepare_book_has(const wl3_prepare_book *book, uintptr_t pc);
/* Removes the entry whose character, action and fight are key's. */
bool wl3_prepare_book_take(wl3_prepare_book *book, wl3_prepare_entry key);
void wl3_prepare_book_drop(wl3_prepare_book *book, uintptr_t pc);

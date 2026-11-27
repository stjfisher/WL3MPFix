/* combat_equip_wait: the pure rules (a press kept per fight while an equip is in flight; the chain's steps, each with
 * its own bound; the wait for the fight's actions; a moved-on turn), and the real detours driven through models of the
 * base game's equip chains on the issuing peer: a guest's equip from the inventory and its purchase onto the merchant
 * window's paper doll, the host's refill of a used-up consumable, and single player's and the host's in the same shape,
 * each with End Turn pressed at once, to the order in which the End Turn and the equip's apply leave or reach this peer;
 * a control with the feature off, where the End Turn goes out first; a guest's Auto End Turn at Zero AP, which waits for
 * the host's AP push for each of the player's characters (combat_move_sync's own rules drive the push), with rc19's kill
 * as its case; the load-time checks;
 * the line cap; and, with the DLL, the site windows and the image's code the hold rests on.
 * Usage: test_combat_equip_wait [GameAssembly.dll] [--json] */
#include "../src/features/combat_equip_wait.c"
#include "../src/features/combat_move_sync_logic.h"
#include "../src/features/combat_turnlog_logic.h"
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

static int errors, checks;
#define CHECK(x) do { ++checks; if (!(x)) { printf("FAIL combat_equip_wait line %d: %s\n", __LINE__, #x); ++errors; } } while (0)

/* ---- the game's objects, laid out as the offsets say (checked against the image in test_sites) ------------------ */
#define BASE 0x180000000ull
#define GAME_OBJECT_NATIVE 0x10u       /* UnityEngine.Object.m_CachedPtr */
#define GAME_TARGETABLE_HP 0x38u       /* Targetable.hp */
#define GAME_MOB_IN_COMBAT 0x84u       /* Mob.inCombat */
#define GAME_MOB_ZONE 0x88u            /* Mob.combatZone */
#define GAME_MOB_STATE 0x10Cu          /* Mob.<mobState>k__BackingField */
#define GAME_MOB_AP 0x110u             /* Mob.actionPoints */
#define GAME_MOB_ACTION_STATE 0x120u   /* Mob.combatActionState */
#define GAME_MOB_FACTION 0x164u        /* Mob.faction */
#define GAME_PC_NEXT_ATTACK_FREE 0x454u /* Pc.nextAttackFree */
#define GAME_ZONE_IN_COMBAT 0x4Au      /* CombatZone.inCombat */
#define GAME_ZONE_CURRENT 0xB4u        /* CombatZone.currentFaction */
#define GAME_ZONE_ROUND 0xD4u          /* CombatZone.round */
#define GAME_EQUIPMENT_MOB 0x80u       /* Equipment.mob */
#define GAME_LOCAL_PARTY 0x68u         /* Game.localParty */
#define GAME_ITEM_INSTANCE 0x20u       /* InventoryItem.instance (RefContainable<ItemInstance>) */
#define GAME_ITEM_UID 0x20u            /* ItemInstance.uid */
#define GAME_DELEGATE_METHOD_PTR 0x10u /* System.Delegate.method_ptr */
#define GAME_DELEGATE_TARGET 0x20u     /* System.Delegate.m_target */
#define GAME_REFILL_EQUIPMENT 0x10u    /* Equipment.<>c__DisplayClass193_0.<>4__this */
#define GAME_TRADE_CLOSURE_ITEM 0x20u  /* MerchantWindow.<>c__DisplayClass82_0.inventoryItem */
#define DOING_ACTION 3                 /* Mob.CombatActionState.DoingAction */
#define FINISHED 4                     /* Mob.CombatActionState.Finished */
#define HOST 0
#define GUEST 1
#define OTHER_PLAYER 232
#define EXTRA (WL3_EQW_PRESSES + 1)
typedef struct { unsigned char b[0x40]; } object;
typedef struct { unsigned char b[0x480]; } mob;
typedef struct { unsigned char b[0x100]; } zone;
static object input, callbacks, window_obj, trade_obj, party, merchant, take_inventory, template_obj, other_template;
static object instance_a, instance_b, item_a, item_b, closure, refill_closure;
static object cb_drop, cb_dclick, cb_menu_stack, cb_merchant_b1, cb_portrait, cb_usable_slot, cb_refill;
static object go_lyra, go_kwon, go_car, go_extra[EXTRA];
static mob equip_lyra, equip_kwon, equip_other;
static mob mob_lyra, mob_kwon, mob_car, mob_other, mob_extra[EXTRA];
static zone zone_obj, zone_other, zone_extra[EXTRA];
static mob game_obj;
static object party_list;
static unsigned char party_items[0x20 + 8 * 4];
static int native;
static const char *template_name_of(void *o) { return o == &template_obj ? "Consumable_Grenade_Frag" : o == &other_template ? "Consumable_Stim" : NULL; }

static void make_delegate(object *d, uint32_t rva) { memset(d, 0, sizeof(*d)); F(void *, d, GAME_DELEGATE_METHOD_PTR) = (void *)(uintptr_t)(BASE + rva); }
static void make_item(object *item, object *instance, const char *uid) {
    memset(instance, 0, sizeof(*instance));
    memset(item, 0, sizeof(*item));
    F(const char *, instance, GAME_ITEM_UID) = uid;
    F(object *, item, GAME_ITEM_INSTANCE) = instance;
}
static void make_zone(zone *z, int round, int current) {
    memset(z, 0, sizeof(*z));
    F(void *, z, GAME_OBJECT_NATIVE) = &native;
    F(bool, z, GAME_ZONE_IN_COMBAT) = true;
    F(int, z, GAME_ZONE_ROUND) = round;
    F(int, z, GAME_ZONE_CURRENT) = current;
}
static void make_mob(mob *m, zone *z, int faction) {
    memset(m, 0, sizeof(*m));
    F(void *, m, GAME_OBJECT_NATIVE) = &native;
    F(bool, m, GAME_MOB_IN_COMBAT) = z != NULL;
    F(void *, m, GAME_MOB_ZONE) = z;
    F(int, m, GAME_MOB_FACTION) = faction;
    F(int, m, GAME_MOB_ACTION_STATE) = FINISHED;
    F(int, m, GAME_TARGETABLE_HP) = 30;
}
static void make_equipment(mob *e, mob *m) { memset(e, 0, sizeof(*e)); F(mob *, e, GAME_EQUIPMENT_MOB) = m; }
static void make_world(int local) {
    make_item(&item_a, &instance_a, "uid-rifle-7");
    make_item(&item_b, &instance_b, "uid-pistol-2");
    make_delegate(&cb_drop, 0xAACC30u);         /* InventoryEquipmentSlot.OnAsyncTakeDrop */
    make_delegate(&cb_dclick, 0xAB5D60u);       /* InventoryWindow.OnItemRemovedFromInventory */
    make_delegate(&cb_menu_stack, 0xD11A70u);   /* ItemContextWindow.OnItemRemovedFromInventoryForEquip(List) */
    make_delegate(&cb_merchant_b1, 0xCA39B0u);  /* MerchantWindow.<>c__DisplayClass85_1.<OnItemDroppedOnEquipmentSlot>b__1 */
    make_delegate(&cb_portrait, 0xA2A400u);     /* PortraitDragDropAccepter.OnAsyncTakeDrop: a give, not an equip */
    make_delegate(&cb_usable_slot, 0xAB0550u);  /* InventoryUsableSlot.OnAsyncTakeDrop */
    make_delegate(&cb_refill, 0xD64CA0u);       /* Equipment.<>c__DisplayClass193_0.<TryRefillConsumable>b__0 */
    F(object *, &cb_refill, GAME_DELEGATE_TARGET) = &refill_closure;
    make_zone(&zone_obj, 3, local);
    make_zone(&zone_other, 1, local);
    make_mob(&mob_lyra, &zone_obj, local);
    make_mob(&mob_kwon, &zone_obj, local);
    make_mob(&mob_car, &zone_other, local);
    make_mob(&mob_other, &zone_obj, local == OTHER_PLAYER ? GUEST : OTHER_PLAYER);
    for (unsigned i = 0; i < EXTRA; ++i) {
        make_zone(&zone_extra[i], 1, local);
        make_mob(&mob_extra[i], &zone_extra[i], local);
    }
    make_equipment(&equip_lyra, &mob_lyra);
    make_equipment(&equip_kwon, &mob_kwon);
    make_equipment(&equip_other, &mob_other);
    memset(&refill_closure, 0, sizeof(refill_closure));
    F(mob *, &refill_closure, GAME_REFILL_EQUIPMENT) = &equip_lyra;
    memset(&game_obj, 0, sizeof(game_obj));
    memset(&party_list, 0, sizeof(party_list));
    memset(party_items, 0, sizeof(party_items));
    F(object *, &game_obj, GAME_LOCAL_PARTY) = &party_list;
    F(void *, &party_list, 0x10) = party_items;
    F(int, &party_list, 0x18) = 2;
    F(size_t, party_items, 0x18) = 4;
    F(mob *, party_items, 0x20) = &mob_lyra;
    F(mob *, party_items, 0x28) = &mob_kwon;
    F(object *, &closure, GAME_TRADE_CLOSURE_ITEM) = &item_a;
}
static void set_acting(mob *m, bool doing) { F(int, m, GAME_MOB_ACTION_STATE) = doing ? DOING_ACTION : FINISHED; }

/* ---- framework and runtime stubs ------------------------------------------------------------------------------- */
static int active = 1, local_faction = GUEST, phase_acting = -1, managed_calls, faction_reads;
static uint64_t clock_now = 100000;
static uint64_t test_clock(void) { return clock_now; }
static char output[65536];
void wl3_log(const char *fmt, ...) {
    char line[1024];
    va_list a;
    size_t used = strlen(output), n;
    va_start(a, fmt);
    vsnprintf(line, sizeof(line), fmt, a);
    va_end(a);
    n = strlen(line);
    if (used + n + 2 < sizeof(output)) { memcpy(output + used, line, n); output[used + n] = '\n'; output[used + n + 1] = 0; }
}
void wl3_debug(const char *fmt, ...) { (void)fmt; }
int wl3_feature_active(const wl3_feature *f) { (void)f; return active; }
void wl3_ui_utf8(void *s, char *out, size_t n) { snprintf(out, n, "%s", s ? (const char *)s : ""); }
void *wl3_ui_component(void *o, const char *ns, const char *type) {
    ++managed_calls;
    if (*ns || strcmp(type, "Mob")) return NULL;
    for (unsigned i = 0; i < EXTRA; ++i)
        if (o == &go_extra[i]) return &mob_extra[i];
    return o == &go_lyra ? (void *)&mob_lyra : o == &go_kwon ? (void *)&mob_kwon : o == &go_car ? (void *)&mob_car : NULL;
}
DWORD wl3_rva_of(const void *p) { uintptr_t a = (uintptr_t)p; return a >= BASE && a < BASE + 0x4000000u ? (DWORD)(a - BASE) : 0; }
int wl3_local_faction(void) { ++faction_reads; return local_faction; }
int wl3_combat_phase_acting(void *z, int faction) { (void)z; (void)faction; return phase_acting; }
static wl3_combat_phase_switch_fn switch_observer;
void wl3_combat_phase_set_switch_observer(wl3_combat_phase_switch_fn observer) { switch_observer = observer; }
static wl3_combat_turnlog_end_call_gate gate;
void wl3_combat_turnlog_set_end_call_gate(wl3_combat_turnlog_end_call_gate g) { gate = g; }

/* ---- combat_move_sync's AP push on this guest, through its own rules (combat_move_sync_logic.c) ----------------- */
#define FIGHT_ID 1289u
typedef struct {
    mob *m;
    uint32_t net;
    wl3_ms_record r;
} pushed_copy;
static pushed_copy copies[2];
static pushed_copy *copy_of(const void *m) {
    for (unsigned i = 0; i < WL3_COUNT(copies); ++i)
        if (copies[i].m && (const void *)copies[i].m == m) return &copies[i];
    return NULL;
}
bool wl3_move_sync_ap_pushes_here(void) { return local_faction != HOST; }
bool wl3_move_sync_ap_answer(void *m, wl3_ms_ap_answer *out) {
    pushed_copy *c = copy_of(m);
    memset(out, 0, sizeof(*out));
    if (!wl3_move_sync_ap_pushes_here() || !c) return false;
    out->net = c->net;
    out->count = c->r.count;
    out->taken = c->r.ap_taken_count;
    return true;
}
uint32_t wl3_move_sync_ap_taken(uint32_t net) {
    for (unsigned i = 0; i < WL3_COUNT(copies); ++i)
        if (net && copies[i].net == net) return copies[i].r.ap_taken_count;
    return 0u;
}
/* From now on the host's push decides m's AP here; its count and its last push taken are both count. */
static pushed_copy *pushes_decide(mob *m, uint32_t net, uint32_t count) {
    pushed_copy *c = copies[0].m ? &copies[1] : &copies[0];
    memset(c, 0, sizeof(*c));
    c->m = m;
    c->net = net;
    c->r.count = c->r.ap_taken_count = count;
    return c;
}
/* A counted RPC for the character runs here; the AP its body changes is the scenario's. */
static void counted_rpc_for(pushed_copy *c) {
    wl3_ms_count_facts f;
    memset(&f, 0, sizeof(f));
    f.now_ms = clock_now;
    (void)wl3_ms_on_counted(&c->r, WL3_MS_RPC_COMMAND, WL3_MS_CLASS_OTHER, &f);
}
static void push_arrives_for(pushed_copy *c, uint32_t count, int ap) {
    wl3_ms_wire w;
    memset(&w, 0, sizeof(w));
    w.kind = WL3_MS_KIND_AP;
    w.zone_id = FIGHT_ID;
    w.character = c->net;
    w.count = count;
    w.ap = (int16_t)ap;
    (void)wl3_ms_ap_on_arrival(&c->r, &w, clock_now);
}
static void auto_end_turn(object *go);
/* The copy's settled update: a push at its count is taken and its AP set; a lowering to 0 runs Auto End Turn, as
 * Pc.RemoveActionPoints does. */
static bool copy_of_settles(pushed_copy *c, object *go) {
    wl3_ms_ap_peer_facts f;
    wl3_ms_ap_peer_outcome o;
    int before;
    f.count = c->r.count;
    f.zone_id = FIGHT_ID;
    f.settled = true;
    f.in_fight = true;
    o = wl3_ms_ap_guest_step(&c->r, &f);
    if (o.verdict != WL3_MS_AP_PEER_APPLY) return false;
    before = F(int, c->m, GAME_MOB_AP);
    F(int, c->m, GAME_MOB_AP) = o.was.w.ap;
    if (o.was.w.ap == 0 && before > 0) auto_end_turn(go);
    return true;
}
static void counted_rpc(void) { counted_rpc_for(&copies[0]); }
static void push_arrives(uint32_t count, int ap) { push_arrives_for(&copies[0], count, ap); }
static bool copy_settles(object *go) { return copy_of_settles(&copies[0], go); }

/* The most handles the shell holds at once: eight per press slot (a press's four, a later press's three and the
 * character an Auto End Turn awaits), a sent press's eight while a new press takes its slot during the send, and the
 * four a press takes before it finds every slot used. */
#define HANDLES (8 * (WL3_EQW_PRESSES + 1) + 4)
static void *handle_object[HANDLES + 1];
static int handles_live, handles_refused;
uint32_t wl3_gc_handle(Il2CppObject *o, int pinned) {
    (void)pinned;
    if (handles_refused) return 0;
    for (uint32_t h = 1; h <= HANDLES; ++h)
        if (!handle_object[h]) { handle_object[h] = o; ++handles_live; return h; }
    return 0;
}
Il2CppObject *wl3_gc_target(uint32_t h) { return h && h <= HANDLES ? handle_object[h] : NULL; }
void wl3_gc_free(uint32_t h) { if (h && h <= HANDLES && handle_object[h]) { handle_object[h] = NULL; --handles_live; } }

/* ---- what this peer sends and receives, in order ----------------------------------------------------------------- */
typedef enum { EV_TAKE, EV_EQUIP, EV_END_TURN, EV_APPLY, EV_TRADE, EV_TRANSFER } event_kind;
static struct { event_kind kind; const char *what; void *who; } events[128];
static int event_count;
static void note(event_kind kind, const char *what, void *who) {
    if (event_count < 128) { events[event_count].kind = kind; events[event_count].what = what; events[event_count].who = who; ++event_count; }
}
static bool logged(const char *fmt, ...) {
    char want[512];
    va_list a;
    va_start(a, fmt);
    vsnprintf(want, sizeof(want), fmt, a);
    va_end(a);
    return strstr(output, want) != NULL;
}
static int count_of(event_kind kind) {
    int n = 0;
    for (int i = 0; i < event_count; ++i) n += events[i].kind == kind;
    return n;
}
static int index_of(event_kind kind, int nth) {
    for (int i = 0; i < event_count; ++i)
        if (events[i].kind == kind && nth-- == 0) return i;
    return -1;
}
static bool ended_for(void *who) {
    for (int i = 0; i < event_count; ++i)
        if (events[i].kind == EV_END_TURN && events[i].who == who) return true;
    return false;
}

/* Inventory.AsyncTake's originals: the take's command leaves (or, on the host, TakeItem_Server runs). */
static void take_sent(void *inventory, void *what, void *callback, const MethodInfo *m) {
    (void)inventory; (void)callback; (void)m;
    note(EV_TAKE, NULL, what);
}
static void take_count_sent(void *inventory, void *item_template, int32_t count, void *callback, const MethodInfo *m) {
    (void)inventory; (void)count; (void)callback; (void)m;
    note(EV_TAKE, NULL, item_template);
}
/* Equipment.Equip(ItemData, int, bool)'s original: a client's CmdEquipmentEquip leaves, or the server's RpcAddItem. */
static void equip_left(void *equipment_obj, wl3_eqw_item_data data, int32_t slot, bool override_usables, const MethodInfo *m) {
    (void)slot; (void)override_usables; (void)m;
    note(EV_EQUIP, (const char *)data.uid, equipment_obj);
}
/* Equipment.RpcAddItem's original: the apply on this peer's copy. */
static void apply_ran(void *equipment_obj, wl3_eqw_item_data data, int32_t slot, bool override_usables, const MethodInfo *m) {
    (void)slot; (void)override_usables; (void)m;
    note(EV_APPLY, data.uid ? (const char *)data.uid : (const char *)data.template_name, equipment_obj);
}
static void trade_done_ran(void *c, bool success, const MethodInfo *m) { (void)c; (void)success; (void)m; }
static int unet_frames;
static void (*during_unet)(void);
/* UNetStaticUpdate: NetworkServer.Update, then NetworkClient.UpdateClients, which runs what arrived this frame. */
static void unet_update(void *c, const MethodInfo *m) {
    (void)c; (void)m;
    ++unet_frames;
    if (during_unet) { during_unet(); during_unet = NULL; }
}

/* LocalPlayerPartyInput.CallCmdEndCombatTurn through combat_turnlog's hook (test_combat_turnlog): the gate is asked,
 * and the command leaves unless it keeps the call. */
#define END_CALL_M ((const MethodInfo *)(uintptr_t)0x71)
#define NAME_M ((const MethodInfo *)(uintptr_t)0x72)
static void end_call(void *in, void *go, bool automatic) {
    if (gate && gate(in, go, automatic)) return;
    note(EV_END_TURN, NULL, go);
}
static void call_end_turn(void *in, void *go) { end_call(in, go, false); }
static int invoke_fails;
/* What the host's CmdEndCombatTurn does inside the release's call, once. */
static void (*during_send)(void);
int wl3_ui_invoke_checked(const MethodInfo *m, void *o, void **args, void **result) {
    ++managed_calls;
    if (m == NAME_M) { if (result) *result = (void *)template_name_of(o); return template_name_of(o) != NULL; }
    if (m == END_CALL_M && !invoke_fails) {
        void (*inside)(void) = during_send;
        during_send = NULL;
        call_end_turn(o, args[0]);
        if (inside) inside();
        return 1;
    }
    return 0;
}

/* MerchantWindow.Trade and PlayerToMerchantMoneyBasedTrade.Transfer, through the redirected calls: Trade asks
 * CanTransfer and, when it allows the trade, calls Transfer, which reports a synchronous failure from inside. */
static bool can_transfer = true, transfer_fails_at_once;
static void fake_transfer(void *trade, void *from, void *to, void *item, int32_t count, void *on_done, const MethodInfo *m) {
    (void)trade; (void)from; (void)to; (void)count; (void)on_done; (void)m;
    note(EV_TRANSFER, NULL, item);
    if (transfer_fails_at_once) trade_done_detour(&closure, false, NULL);
}
static void fake_trade(void *w, void *item, void *to, void *from, int32_t count, void *on_success, const MethodInfo *m) {
    (void)w; (void)on_success;
    note(EV_TRADE, NULL, item);
    if (can_transfer) trade_transfer(&trade_obj, from, to, item, count, NULL, m);
}
void *wl3_rva(DWORD rva) {
    if (rva == WL3_EQW_TRADE_RVA) return (void *)fake_trade;
    if (rva == WL3_EQW_TRANSFER_RVA) return (void *)fake_transfer;
    return NULL;
}

static Il2CppClass *const LPPI = (Il2CppClass *)(uintptr_t)0x81, *const UOBJECT = (Il2CppClass *)(uintptr_t)0x82,
                          *const ITEM_DATA = (Il2CppClass *)(uintptr_t)0x83, *const GAME = (Il2CppClass *)(uintptr_t)0x84;
static FieldInfo *const GAME_INSTANCE = (FieldInfo *)(uintptr_t)0x91;
static bool no_end_call, no_get_name, no_game_field, no_party_layout, no_game;
static ptrdiff_t item_data_name = 0x10, item_data_uid = 0x28;
Il2CppClass *wl3_class(const char *ns, const char *name) {
    if (!*ns && !strcmp(name, "LocalPlayerPartyInput")) return LPPI;
    if (!*ns && !strcmp(name, "Game")) return GAME;
    if (!strcmp(ns, "UnityEngine") && !strcmp(name, "Object")) return UOBJECT;
    if (!strcmp(ns, "InXile.SaveLoad.SaveDatas") && !strcmp(name, "ItemData")) return ITEM_DATA;
    return NULL;
}
const MethodInfo *wl3_ui_method_rva(Il2CppClass *c, const char *name, DWORD rva) {
    if (c == LPPI && !strcmp(name, "CallCmdEndCombatTurn") && rva == 0xC1DE30u && !no_end_call) return END_CALL_M;
    if (c == UOBJECT && !strcmp(name, "get_name") && rva == 0x2545130u && !no_get_name) return NAME_M;
    return NULL;
}
ptrdiff_t wl3_field_offset(Il2CppClass *c, const char *name) {
    if (c != ITEM_DATA) return -1;
    return !strcmp(name, "templateName") ? item_data_name : !strcmp(name, "uid") ? item_data_uid : -1;
}
FieldInfo *wl3_static_field(Il2CppClass *c, const char *name) { return c == GAME && !strcmp(name, "instance") && !no_game_field ? GAME_INSTANCE : NULL; }
int wl3_static_read(Il2CppClass *c, FieldInfo *f, void *out) {
    if (c != GAME || f != GAME_INSTANCE || no_game) return 0;
    *(void **)out = &game_obj;
    return 1;
}
int wl3_list_field_layout_ok(Il2CppClass *owner, const char *field) { return owner == GAME && !strcmp(field, "localParty") && !no_party_layout; }

/* ---- the peer's actions, as the base game makes them ------------------------------------------------------------- */
static void reset_as(int local) {
    for (unsigned i = 0; i < WL3_EQW_PRESSES; ++i) forget_kept(i);
    memset(&book, 0, sizeof(book));
    memset(handle_object, 0, sizeof(handle_object));
    handles_live = handles_refused = 0;
    event_count = unet_frames = managed_calls = 0;
    output[0] = 0;
    lines = 0;
    memset(&routine_rate, 0, sizeof(routine_rate));
    resend_automatic = false;
    active = 1;
    local_faction = local;
    phase_acting = -1;
    can_transfer = true;
    transfer_fails_at_once = false;
    invoke_fails = 0;
    drop_item = NULL;
    clock_now = 100000;
    clock_override = test_clock;
    take_item_original = take_instance_original = take_template_original = take_sent;
    take_count_original = take_count_sent;
    equip_original = equip_left;
    add_item_original = apply_ran;
    trade_done_original = trade_done_ran;
    tick_original = unet_update;
    during_unet = NULL;
    during_send = NULL;
    faction_reads = 0;
    end_call_m = END_CALL_M;
    name_m = NAME_M;
    game_class = GAME;
    game_field = GAME_INSTANCE;
    no_game = false;
    gate = keep_end_call;
    switch_observer = note_turn_switch;
    memset(copies, 0, sizeof(copies));
    make_world(local);
}
static void reset(void) { reset_as(GUEST); }
/* NetworkCallbacks.LateUpdate, once a frame. */
static void frames(int n, uint64_t ms_each) {
    for (int i = 0; i < n; ++i) { clock_now += ms_each; tick_detour(&callbacks, NULL); }
}
static wl3_eqw_item_data item_data(const char *uid, const char *template_name) {
    wl3_eqw_item_data d;
    memset(&d, 0, sizeof(d));
    d.uid = (void *)uid;
    d.template_name = (void *)template_name;
    d.slot = 1;
    return d;
}
/* A drag from the inventory onto an equipment slot: the slot's TakeDrop hands its OnAsyncTakeDrop to the take. */
static void drag_to_slot(object *item) { take_item_detour(&take_inventory, item, &cb_drop, NULL); }
/* The take's answer: its completion calls Equipment.Equip(ItemData, slot, false) for the character it equips. */
static void take_answers(mob *equipment, const char *uid, const char *template_name) {
    equip_detour(equipment, item_data(uid, template_name), 1, false, NULL);
}
/* Equipment.RpcAddItem for the item, as InvokeRpcRpcAddItem passes its ItemData. */
static void equip_rpc(mob *equipment, const char *uid, const char *template_name) {
    add_item_detour(equipment, item_data(uid, template_name), 1, false, NULL);
}
static void press_end_turn(object *go) { call_end_turn(&input, go); }
/* Pc.CheckForAutoSwitchOrEndTurn's call (Auto End Turn at Zero AP), once this copy's charge has left the player out of AP. */
static void auto_end_turn(object *go) { end_call(&input, go, true); }
/* The merchant window's drop on the paper doll: OnItemDroppedOnEquipmentSlot calls Trade (redirected); on success the
 * purchase's own take hands <OnItemDroppedOnEquipmentSlot>b__1 to the party inventory's AsyncTake. */
static void drop_on_doll(object *item) { drop_trade(&window_obj, item, &party, &merchant, 1, NULL, NULL); }
static void purchase_succeeds(object *item) { take_item_detour(&take_inventory, item, &cb_merchant_b1, NULL); }
static bool end_turn_after_apply(void) {
    int end = index_of(EV_END_TURN, 0), apply = index_of(EV_APPLY, 0);
    return end >= 0 && apply >= 0 && end > apply && count_of(EV_END_TURN) == 1;
}
static void turn_switches_to(zone *z, int faction) {
    F(int, z, GAME_ZONE_CURRENT) = faction;
    switch_observer(z);
}

/* ---- the pure rules ------------------------------------------------------------------------------------------- */
static void test_rules(void) {
    wl3_eqw_book b;
    const wl3_eqw_start *drop = &wl3_eqw_completions[0], *usable = &wl3_eqw_completions[1], *doll_take = &wl3_eqw_completions[6];
    wl3_eqw_key rifle = wl3_eqw_key_make(WL3_EQW_BY_UID, "uid-rifle-7"), pistol = wl3_eqw_key_make(WL3_EQW_BY_UID, "uid-pistol-2");
    wl3_eqw_key grenades = wl3_eqw_key_make(WL3_EQW_BY_TEMPLATE, "Consumable_Grenade_Frag"), none = wl3_eqw_key_make(WL3_EQW_BY_UID, "");
    wl3_eqw_key g5 = wl3_eqw_key_make(WL3_EQW_BY_UID, "uid-g5");
    const uintptr_t fight_a = 0xA0, fight_b = 0xB0;
    const uint64_t t = 20000, step = WL3_EQW_BOUND_MS;
    wl3_eqw_settled s;
    wl3_eqw_stalled st;
    int i;
    memset(&b, 0, sizeof(b));
    /* the gate only answers; the hold keeps */
    CHECK(wl3_eqw_gate(&b, 1000, true, fight_a, false) == WL3_EQW_SEND);
    CHECK(wl3_eqw_open(&b, &rifle, drop, 1000) == WL3_EQW_OPENED && wl3_eqw_in_flight(&b, 1000) == 1);
    CHECK(wl3_eqw_open(&b, &none, drop, 1000) == WL3_EQW_NO_ITEM);
    CHECK(wl3_eqw_gate(&b, 1010, false, fight_a, false) == WL3_EQW_SEND);
    CHECK(wl3_eqw_gate(&b, 1010, true, fight_a, false) == WL3_EQW_KEEP && !wl3_eqw_holding(&b));
    CHECK(wl3_eqw_hold(&b, 1010, fight_a, false) == 0 && wl3_eqw_holding(&b));
    CHECK(wl3_eqw_gate(&b, 1020, true, fight_a, false) == WL3_EQW_ALREADY && wl3_eqw_gate(&b, 1020, true, fight_b, false) == WL3_EQW_KEEP);
    /* the equip continues the chain by its exact uid; an RPC closes only a chain whose equip has left, by that uid */
    CHECK(wl3_eqw_applied(&b, "uid-rifle-7", "Weapon_Rifle", 1030) < 0);
    CHECK(wl3_eqw_equip_sent(&b, "uid-pistol-2", "Weapon_Pistol", 1030) < 0);
    CHECK(wl3_eqw_equip_sent(&b, "uid-rifle-7", "Weapon_Rifle", 1030) == 0 && b.chain[0].step == WL3_EQW_EQUIPPING);
    CHECK(wl3_eqw_applied(&b, "uid-rifle-8", "Weapon_Rifle", 1040) < 0 && wl3_eqw_in_flight(&b, 1040) == 1);
    CHECK(wl3_eqw_settle(&b, 0, 1040, true, false, false, true).verdict == WL3_EQW_WAIT);
    CHECK(wl3_eqw_applied(&b, "uid-rifle-7", "Weapon_Rifle", 1050) == 0 && wl3_eqw_in_flight(&b, 1050) == 0);
    s = wl3_eqw_settle(&b, 0, 1060, true, false, false, true);
    CHECK(s.verdict == WL3_EQW_RELEASE && s.held_for_ms == 50 && !wl3_eqw_holding(&b));
    CHECK(wl3_eqw_settle(&b, 0, 1070, true, false, false, true).verdict == WL3_EQW_IDLE);
    /* a template chain takes its equip's uid, and only that uid's RPC closes it; before its equip, none does */
    CHECK(wl3_eqw_open(&b, &grenades, usable, 2000) == WL3_EQW_OPENED);
    CHECK(wl3_eqw_applied(&b, "uid-g9", "Consumable_Grenade_Frag", 2001) < 0);
    CHECK(wl3_eqw_equip_sent(&b, "uid-g1", "Consumable_Grenade_Frag", 2002) >= 0);
    CHECK(wl3_eqw_applied(&b, "uid-g9", "Consumable_Grenade_Frag", 2003) < 0 && wl3_eqw_in_flight(&b, 2003) == 1);
    CHECK(wl3_eqw_applied(&b, "uid-g1", "Consumable_Grenade_Frag", 2004) >= 0 && wl3_eqw_in_flight(&b, 2004) == 0);
    /* an equip of the uid a uid chain names continues that chain, not an older template chain of its template */
    CHECK(wl3_eqw_open(&b, &grenades, usable, 3000) == WL3_EQW_OPENED && wl3_eqw_open(&b, &g5, drop, 3001) == WL3_EQW_OPENED);
    i = wl3_eqw_equip_sent(&b, "uid-g5", "Consumable_Grenade_Frag", 3002);
    CHECK(i >= 0 && b.chain[i].start == drop);
    i = wl3_eqw_equip_sent(&b, "uid-g6", "Consumable_Grenade_Frag", 3003);
    CHECK(i >= 0 && b.chain[i].start == usable && !strcmp(b.chain[i].key.text, "uid-g6") && wl3_eqw_in_flight(&b, 3003) == 2);
    CHECK(wl3_eqw_applied(&b, "uid-g6", "", 3004) >= 0 && wl3_eqw_applied(&b, "uid-g5", "", 3004) >= 0 && wl3_eqw_in_flight(&b, 3004) == 0);
    /* an equip without a uid keeps the template, which its RPC then matches */
    CHECK(wl3_eqw_open(&b, &grenades, usable, 4000) == WL3_EQW_OPENED && wl3_eqw_equip_sent(&b, "", "Consumable_Grenade_Frag", 4001) >= 0);
    CHECK(wl3_eqw_applied(&b, "", "Consumable_Stim", 4002) < 0 && wl3_eqw_applied(&b, "", "Consumable_Grenade_Frag", 4002) >= 0);
    /* a failed purchase closes its taking chain; the purchase's own take continues it */
    CHECK(wl3_eqw_open(&b, &rifle, &wl3_eqw_purchase, 5000) == WL3_EQW_OPENED && wl3_eqw_close(&b, &rifle, 5001) >= 0);
    CHECK(wl3_eqw_close(&b, &rifle, 5002) < 0 && wl3_eqw_in_flight(&b, 5002) == 0);
    /* each step has its own bound: a chain whose every step answers within it holds for longer than one bound in all */
    memset(&b, 0, sizeof(b));
    CHECK(wl3_eqw_open(&b, &rifle, &wl3_eqw_purchase, 10000) == WL3_EQW_OPENED);
    CHECK(wl3_eqw_in_flight(&b, 10000 + step - 1) == 1 && wl3_eqw_in_flight(&b, 10000 + step) == 0);
    CHECK(wl3_eqw_open(&b, &rifle, doll_take, 10000 + step - 1) == WL3_EQW_JOINED && b.chain[0].start == &wl3_eqw_purchase);
    CHECK(wl3_eqw_equip_sent(&b, "uid-rifle-7", "Weapon_Rifle", 10000 + 2 * step - 2) == 0);
    CHECK(wl3_eqw_in_flight(&b, 10000 + 3 * step - 3) == 1 && wl3_eqw_in_flight(&b, 10000 + 3 * step - 2) == 0);
    /* a chain past its bound gives its slot to a new one, and can't be continued or closed */
    CHECK(wl3_eqw_equip_sent(&b, "uid-rifle-7", "Weapon_Rifle", 10000 + 3 * step) < 0);
    CHECK(wl3_eqw_open(&b, &pistol, drop, 10000 + 3 * step) == WL3_EQW_OPENED && b.chain[0].start == drop);
    /* a step that doesn't answer stops holding; it's named only when it ran out while a press was kept */
    memset(&b, 0, sizeof(b));
    CHECK(wl3_eqw_open(&b, &pistol, drop, t) == WL3_EQW_OPENED && wl3_eqw_expire(&b, t + step).count == 0);
    CHECK(wl3_eqw_open(&b, &grenades, usable, t) == WL3_EQW_OPENED && wl3_eqw_open(&b, &rifle, drop, t + step / 2) == WL3_EQW_OPENED);
    CHECK(wl3_eqw_hold(&b, t + step + 1, fight_a, false) == 0);
    st = wl3_eqw_expire(&b, t + step + 1);
    CHECK(st.count == 0 && wl3_eqw_in_flight(&b, t + step + 1) == 1);
    CHECK(wl3_eqw_expire(&b, t + step / 2 + step - 1).count == 0);
    st = wl3_eqw_expire(&b, t + step / 2 + step);
    CHECK(st.count == 1 && st.chain[0].start == drop && !strcmp(st.chain[0].key.text, "uid-rifle-7"));
    CHECK(wl3_eqw_settle(&b, 0, t + step / 2 + step, true, false, false, true).verdict == WL3_EQW_RELEASE);
    /* one that runs out at the very moment of the press is not named either */
    memset(&b, 0, sizeof(b));
    CHECK(wl3_eqw_open(&b, &grenades, usable, t) == WL3_EQW_OPENED && wl3_eqw_open(&b, &rifle, drop, t + 1) == WL3_EQW_OPENED);
    CHECK(wl3_eqw_hold(&b, t + step, fight_a, false) == 0 && wl3_eqw_expire(&b, t + step).count == 0);
    /* once the equips have applied the press waits for its fight's actions, at most the acting bound; a new chain
     * restarts that wait */
    memset(&b, 0, sizeof(b));
    CHECK(wl3_eqw_open(&b, &rifle, drop, 30000) == WL3_EQW_OPENED && wl3_eqw_hold(&b, 30001, fight_a, false) == 0);
    CHECK(wl3_eqw_equip_sent(&b, "uid-rifle-7", "", 30005) >= 0 && wl3_eqw_applied(&b, "uid-rifle-7", "", 30010) >= 0);
    s = wl3_eqw_settle(&b, 0, 30020, true, false, true, true);
    CHECK(s.verdict == WL3_EQW_WAIT_ACTING && s.actions_wait_began);
    s = wl3_eqw_settle(&b, 0, 30030, true, false, true, true);
    CHECK(s.verdict == WL3_EQW_WAIT_ACTING && !s.actions_wait_began);
    CHECK(wl3_eqw_open(&b, &pistol, drop, 30040) == WL3_EQW_OPENED && wl3_eqw_settle(&b, 0, 30040, true, false, true, true).verdict == WL3_EQW_WAIT);
    CHECK(wl3_eqw_close(&b, &pistol, 30050) >= 0);
    s = wl3_eqw_settle(&b, 0, 30060, true, false, true, true);
    CHECK(s.verdict == WL3_EQW_WAIT_ACTING && s.actions_wait_began);
    CHECK(wl3_eqw_settle(&b, 0, 30060 + WL3_EQW_ACTING_BOUND_MS - 1, true, false, true, true).verdict == WL3_EQW_WAIT_ACTING);
    s = wl3_eqw_settle(&b, 0, 30060 + WL3_EQW_ACTING_BOUND_MS, true, false, true, true);
    CHECK(s.verdict == WL3_EQW_RELEASE_ACTING && !wl3_eqw_holding(&b));
    CHECK(wl3_eqw_hold(&b, 40000, fight_a, false) == 0 && wl3_eqw_settle(&b, 0, 40001, true, false, true, true).verdict == WL3_EQW_WAIT_ACTING);
    CHECK(wl3_eqw_settle(&b, 0, 40002, true, false, false, true).verdict == WL3_EQW_RELEASE);
    /* the turn moved on: the kept press is dropped, whatever is in flight */
    CHECK(wl3_eqw_open(&b, &rifle, drop, 50000) == WL3_EQW_OPENED && wl3_eqw_hold(&b, 50001, fight_a, false) == 0);
    s = wl3_eqw_settle(&b, 0, 50002, false, false, false, true);
    CHECK(s.verdict == WL3_EQW_DROP && !wl3_eqw_holding(&b) && wl3_eqw_in_flight(&b, 50002) == 1);
    /* one press per fight: the table fills, a press for yet another fight goes out, and with nothing in flight a press
     * for a fight without a kept one goes out while the others stay kept */
    for (unsigned k = 0; k < WL3_EQW_PRESSES; ++k)
        CHECK(wl3_eqw_gate(&b, 50003, true, 0x100 + k, false) == WL3_EQW_KEEP && wl3_eqw_hold(&b, 50003, 0x100 + k, false) == (int)k);
    CHECK(wl3_eqw_gate(&b, 50004, true, 0x200, false) == WL3_EQW_NO_ROOM && wl3_eqw_gate(&b, 50004, true, 0x101, false) == WL3_EQW_ALREADY);
    CHECK(wl3_eqw_hold(&b, 50004, 0x200, false) < 0);
    CHECK(wl3_eqw_close(&b, &rifle, 50005) >= 0 && wl3_eqw_gate(&b, 50005, true, 0x200, false) == WL3_EQW_SEND);
    CHECK(wl3_eqw_settle(&b, WL3_EQW_PRESSES, 50006, true, false, false, true).verdict == WL3_EQW_IDLE);
    /* the chain table fills */
    memset(&b, 0, sizeof(b));
    for (unsigned k = 0; k < WL3_EQW_CHAINS; ++k) {
        char uid[16];
        wl3_eqw_key key;
        snprintf(uid, sizeof(uid), "u%u", k);
        key = wl3_eqw_key_make(WL3_EQW_BY_UID, uid);
        CHECK(wl3_eqw_open(&b, &key, drop, 60000) == WL3_EQW_OPENED);
    }
    CHECK(wl3_eqw_open(&b, &pistol, drop, 60000) == WL3_EQW_FULL);
    /* long text is cut the same way at both ends */
    memset(&b, 0, sizeof(b));
    {
        char long_name[200];
        wl3_eqw_key k;
        memset(long_name, 'a', sizeof(long_name) - 1);
        long_name[sizeof(long_name) - 1] = 0;
        k = wl3_eqw_key_make(WL3_EQW_BY_TEMPLATE, long_name);
        CHECK(strlen(k.text) == WL3_EQW_KEY_TEXT - 1);
        CHECK(wl3_eqw_open(&b, &k, usable, 400) == WL3_EQW_OPENED && wl3_eqw_equip_sent(&b, "", long_name, 401) >= 0);
        CHECK(wl3_eqw_applied(&b, "", long_name, 402) >= 0);
    }
    /* only the purchase's own take joins a chain, its transfer's; two takes of one consumable are two chains */
    memset(&b, 0, sizeof(b));
    CHECK(wl3_eqw_open(&b, &grenades, usable, 70000) == WL3_EQW_OPENED && wl3_eqw_open(&b, &grenades, usable, 70001) == WL3_EQW_OPENED);
    CHECK(wl3_eqw_open(&b, &rifle, drop, 70002) == WL3_EQW_OPENED && wl3_eqw_open(&b, &rifle, doll_take, 70003) == WL3_EQW_OPENED);
    CHECK(wl3_eqw_in_flight(&b, 70003) == 4 && doll_take->continues == &wl3_eqw_purchase && !drop->continues);
    CHECK(wl3_eqw_equip_sent(&b, "uid-g1", "Consumable_Grenade_Frag", 70004) == 0 && wl3_eqw_equip_sent(&b, "uid-g2", "Consumable_Grenade_Frag", 70005) == 1);
    /* the oldest chain is the oldest in flight */
    memset(&b, 0, sizeof(b));
    CHECK(!wl3_eqw_oldest(&b, 80000) && wl3_eqw_open(&b, &pistol, drop, 80000) == WL3_EQW_OPENED);
    CHECK(wl3_eqw_open(&b, &rifle, usable, 80000 + step / 2) == WL3_EQW_OPENED && wl3_eqw_oldest(&b, 80000 + step / 2) == &b.chain[0]);
    CHECK(wl3_eqw_oldest(&b, 80000 + step) == &b.chain[1]);
    /* the requester matters only while a chain is in flight or a press is kept; otherwise every press goes out */
    memset(&b, 0, sizeof(b));
    CHECK(!wl3_eqw_needs_requester(&b, 90000) && wl3_eqw_gate(&b, 90000, true, fight_a, false) == WL3_EQW_SEND);
    CHECK(wl3_eqw_hold(&b, 90000, fight_a, false) == 0 && wl3_eqw_needs_requester(&b, 90001) && wl3_eqw_kept_for(&b, fight_a) == 0);
    CHECK(wl3_eqw_kept_for(&b, fight_b) < 0 && wl3_eqw_gate(&b, 90001, true, fight_a, false) == WL3_EQW_ALREADY);
    CHECK(wl3_eqw_gate(&b, 90001, true, fight_b, false) == WL3_EQW_SEND);
    memset(&b, 0, sizeof(b));
    CHECK(wl3_eqw_open(&b, &rifle, drop, 90002) == WL3_EQW_OPENED && wl3_eqw_needs_requester(&b, 90002));
    CHECK(!wl3_eqw_needs_requester(&b, 90002 + step));
    /* a kept press that can't go hands over to a later press for its fight whose character still can */
    CHECK(wl3_eqw_hold(&b, 90003, fight_a, false) == 0);
    s = wl3_eqw_settle(&b, 0, 90004, false, true, false, true);
    CHECK(s.verdict == WL3_EQW_HAND_OVER && !wl3_eqw_holding(&b));
    CHECK(wl3_eqw_completion_of(0xAACC30u) == &wl3_eqw_completions[0] && !wl3_eqw_completion_of(0xA2A400u) && !wl3_eqw_completion_of(0));
    CHECK(wl3_eqw_completion_count == 12 && wl3_eqw_completion_of(0xD64CA0u)->source == WL3_EQW_REFILL);
    CHECK(!strcmp(wl3_eqw_purchase.label, doll_take->label) && wl3_eqw_purchase.rva == WL3_EQW_TRANSFER_RVA);
    printf("PASS combat_equip_wait rules: a press waits only while an equip is in flight and only in a fight, one per fight; "
           "an equip continues its chain by its exact uid and only that uid's RPC ends it; each step may take %u ms; then the "
           "press waits for its fight's actions, at most %u ms; a moved-on turn drops it\n",
           WL3_EQW_BOUND_MS, WL3_EQW_ACTING_BOUND_MS);
}

/* ---- the chains, end to end on the issuing peer --------------------------------------------------------------- */
static void a_guest_equip_from_the_inventory_lands_before_its_end_turn(void) {
    reset();
    drag_to_slot(&item_a);
    press_end_turn(&go_lyra);
    frames(5, 16);
    CHECK(count_of(EV_END_TURN) == 0 && count_of(EV_TAKE) == 1);
    take_answers(&equip_lyra, "uid-rifle-7", "Weapon_Rifle");
    frames(5, 16);
    CHECK(count_of(EV_END_TURN) == 0 && count_of(EV_EQUIP) == 1);
    equip_rpc(&equip_lyra, "uid-rifle-7", "Weapon_Rifle");
    CHECK(count_of(EV_END_TURN) == 0);
    frames(1, 16);
    CHECK(end_turn_after_apply() && events[index_of(EV_END_TURN, 0)].who == &go_lyra);
    frames(10, 16);
    CHECK(count_of(EV_END_TURN) == 1 && handles_live == 0 && unet_frames == 21);
    CHECK(logged("End Turn kept while 1 equips are in flight; the oldest is a drop on an inventory equipment slot (uid uid-rifle-7)"));
    CHECK(logged("the kept End Turn went out %d ms after it was pressed", 11 * 16));
    printf("PASS combat_equip_wait inventory equip: End Turn pressed during the take leaves only after the equip's RPC "
           "has run here, once, with the character it was pressed with\n");
}
static void rifle_rpc_arrives(void) { equip_rpc(&equip_lyra, "uid-rifle-7", "Weapon_Rifle"); }
static void the_press_goes_out_in_the_frame_its_equip_applied(void) {
    reset();
    drag_to_slot(&item_a);
    press_end_turn(&go_lyra);
    take_answers(&equip_lyra, "uid-rifle-7", "Weapon_Rifle");
    during_unet = rifle_rpc_arrives;
    frames(1, 16);
    CHECK(end_turn_after_apply() && unet_frames == 1);
    printf("PASS combat_equip_wait frame: the kept presses settle after UNET's update, so the press goes out in the frame "
           "its equip's RPC ran\n");
}
static void control_end_turn_goes_first(void) {
    reset();
    active = 0;
    drag_to_slot(&item_a);
    press_end_turn(&go_lyra);
    frames(3, 16);
    take_answers(&equip_lyra, "uid-rifle-7", "Weapon_Rifle");
    equip_rpc(&equip_lyra, "uid-rifle-7", "Weapon_Rifle");
    frames(3, 16);
    CHECK(count_of(EV_END_TURN) == 1 && index_of(EV_END_TURN, 0) < index_of(EV_APPLY, 0) && !end_turn_after_apply());
    CHECK(output[0] == 0 && handles_live == 0);
    printf("PASS combat_equip_wait control: with the feature off End Turn leaves at the press, before the equip "
           "applies, as in the base game, where the host then refuses the apply and the item is lost\n");
}
static void a_purchase_onto_the_doll_lands_before_its_end_turn(void) {
    reset();
    drop_on_doll(&item_a);
    CHECK(count_of(EV_TRADE) == 1 && count_of(EV_TRANSFER) == 1 && drop_item == NULL);
    press_end_turn(&go_lyra);
    frames(1, WL3_EQW_BOUND_MS - WL3_EQW_BOUND_MS / 8);
    purchase_succeeds(&item_a);
    frames(1, WL3_EQW_BOUND_MS - WL3_EQW_BOUND_MS / 8);
    take_answers(&equip_lyra, "uid-rifle-7", "Weapon_Rifle");
    frames(1, WL3_EQW_BOUND_MS - WL3_EQW_BOUND_MS / 8);
    CHECK(count_of(EV_END_TURN) == 0 && output[0] && !strstr(output, "without its next step"));
    equip_rpc(&equip_lyra, "uid-rifle-7", "Weapon_Rifle");
    frames(1, 16);
    CHECK(end_turn_after_apply());
    CHECK(logged("the oldest is a purchase onto the merchant window's paper doll (uid uid-rifle-7)"));
    printf("PASS combat_equip_wait purchase: End Turn pressed during the purchase's transfer leaves only after the bought "
           "weapon's equip has run here, though its three round trips took almost %u ms each\n", WL3_EQW_BOUND_MS);
}
static void a_failed_purchase_holds_nothing(void) {
    reset();
    drop_on_doll(&item_a);
    trade_done_detour(&closure, false, NULL);
    press_end_turn(&go_lyra);
    CHECK(count_of(EV_END_TURN) == 1 && output[0] == 0);
    reset();
    transfer_fails_at_once = true;
    drop_on_doll(&item_a);
    press_end_turn(&go_lyra);
    CHECK(count_of(EV_END_TURN) == 1);
    reset();
    can_transfer = false;
    drop_on_doll(&item_a);
    press_end_turn(&go_lyra);
    CHECK(count_of(EV_TRANSFER) == 0 && count_of(EV_END_TURN) == 1);
    reset();
    drop_on_doll(&item_a);
    trade_done_detour(&closure, true, NULL);
    press_end_turn(&go_lyra);
    CHECK(count_of(EV_END_TURN) == 0);
    printf("PASS combat_equip_wait failed purchase: a trade the merchant refuses, or one another player bought first "
           "(also when Transfer says so at once), keeps no End Turn; a successful one still does\n");
}
static void other_trades_and_takes_hold_nothing(void) {
    reset();
    trade_transfer(&trade_obj, &party, &merchant, &item_a, 1, NULL, NULL);
    take_item_detour(&take_inventory, &item_b, &cb_portrait, NULL);
    take_item_detour(&take_inventory, &item_b, NULL, NULL);
    press_end_turn(&go_lyra);
    CHECK(count_of(EV_END_TURN) == 1 && count_of(EV_TAKE) == 2 && count_of(EV_TRANSFER) == 1 && output[0] == 0);
    printf("PASS combat_equip_wait other trades: a purchase to the inventory and a take whose completion doesn't equip "
           "(a drop on a portrait) leave End Turn as it was\n");
}
static void every_take_overload_and_key(void) {
    reset();
    take_count_detour(&take_inventory, &template_obj, 3, &cb_usable_slot, NULL);
    take_instance_detour(&take_inventory, &instance_b, &cb_menu_stack, NULL);
    take_template_detour(&take_inventory, &other_template, &cb_dclick, NULL);
    press_end_turn(&go_kwon);
    CHECK(wl3_eqw_in_flight(&book, clock_now) == 3 && count_of(EV_END_TURN) == 0);
    take_answers(&equip_kwon, "uid-grenade-stack", "Consumable_Grenade_Frag");
    take_answers(&equip_kwon, "uid-pistol-2", "Weapon_Pistol");
    take_answers(&equip_kwon, "uid-stim", "Consumable_Stim");
    equip_rpc(&equip_kwon, "uid-grenade-stack", "Consumable_Grenade_Frag");
    equip_rpc(&equip_kwon, "uid-pistol-2", "Weapon_Pistol");
    frames(1, 16);
    CHECK(count_of(EV_END_TURN) == 0);
    equip_rpc(&equip_kwon, "uid-stim", "Consumable_Stim");
    frames(1, 16);
    CHECK(end_turn_after_apply() && count_of(EV_APPLY) == 3 && index_of(EV_END_TURN, 0) > index_of(EV_APPLY, 2));
    reset();
    take_template_detour(&take_inventory, &callbacks, &cb_dclick, NULL);
    press_end_turn(&go_kwon);
    CHECK(count_of(EV_END_TURN) == 1 && strstr(output, "names no item (no template)"));
    printf("PASS combat_equip_wait keys: each AsyncTake overload opens a chain, keyed by the item's uid or the template's "
           "name until its equip names the uid, that only its own equip's RPC closes; a template without a name opens none, "
           "with a line\n");
}
static void someone_elses_equip_ends_nothing(void) {
    reset();
    take_count_detour(&take_inventory, &template_obj, 1, &cb_usable_slot, NULL);
    press_end_turn(&go_lyra);
    equip_rpc(&equip_lyra, "uid-grenade-9", "Consumable_Grenade_Frag");
    equip_rpc(&equip_other, "uid-grenade-3", "Consumable_Grenade_Frag");
    take_answers(&equip_other, "uid-grenade-3", "Consumable_Grenade_Frag");
    frames(2, 16);
    CHECK(count_of(EV_END_TURN) == 0 && wl3_eqw_in_flight(&book, clock_now) == 1 && book.chain[0].step == WL3_EQW_TAKING);
    take_answers(&equip_lyra, "uid-grenade-1", "Consumable_Grenade_Frag");
    equip_rpc(&equip_lyra, "uid-grenade-9", "Consumable_Grenade_Frag");
    equip_rpc(&equip_other, "uid-grenade-1", "Consumable_Grenade_Frag");
    frames(2, 16);
    CHECK(count_of(EV_END_TURN) == 0 && wl3_eqw_in_flight(&book, clock_now) == 1);
    equip_rpc(&equip_lyra, "uid-grenade-1", "Consumable_Grenade_Frag");
    frames(1, 16);
    CHECK(count_of(EV_END_TURN) == 1 && index_of(EV_END_TURN, 0) == event_count - 1);
    printf("PASS combat_equip_wait someone else's equip: another player's equip or RPC of the same consumable, and an RPC "
           "for another grenade of the player's own (the host's refill), neither continue nor end the player's chain\n");
}
static void the_hosts_refill_of_its_own_character(void) {
    reset_as(HOST);
    take_count_detour(&take_inventory, &template_obj, 1, &cb_refill, NULL);
    press_end_turn(&go_lyra);
    frames(2, 16);
    CHECK(count_of(EV_END_TURN) == 0 && logged("the oldest is the host's refill of a used-up consumable (template Consumable_Grenade_Frag)"));
    take_answers(&equip_lyra, "uid-grenade-4", "Consumable_Grenade_Frag");
    equip_rpc(&equip_lyra, "uid-grenade-4", "Consumable_Grenade_Frag");
    frames(1, 16);
    CHECK(end_turn_after_apply());
    reset_as(HOST);
    F(mob *, &refill_closure, GAME_REFILL_EQUIPMENT) = &equip_other;
    take_count_detour(&take_inventory, &template_obj, 1, &cb_refill, NULL);
    press_end_turn(&go_lyra);
    CHECK(count_of(EV_END_TURN) == 1 && count_of(EV_TAKE) == 1 && wl3_eqw_in_flight(&book, clock_now) == 0);
    reset_as(HOST);
    F(mob *, &refill_closure, GAME_REFILL_EQUIPMENT) = NULL;
    take_count_detour(&take_inventory, &template_obj, 1, &cb_refill, NULL);
    CHECK(wl3_eqw_in_flight(&book, clock_now) == 0);
    printf("PASS combat_equip_wait refill: the host's refill of one of its own characters' consumables holds the host's "
           "End Turn until it has applied; a refill for another player's character holds nothing\n");
}
static void the_bound_counts_each_step(void) {
    reset();
    drag_to_slot(&item_a);
    clock_now += WL3_EQW_BOUND_MS / 4;
    press_end_turn(&go_lyra);
    frames(1, WL3_EQW_BOUND_MS - WL3_EQW_BOUND_MS / 4 - 1);
    CHECK(count_of(EV_END_TURN) == 0);
    frames(1, 1);
    CHECK(count_of(EV_END_TURN) == 1 && handles_live == 0);
    CHECK(logged("a drop on an inventory equipment slot (uid uid-rifle-7) went %u ms without its next step here; End Turn no "
                 "longer waits for it\n", WL3_EQW_BOUND_MS));
    CHECK(logged("the kept End Turn went out %u ms after it was pressed", WL3_EQW_BOUND_MS - WL3_EQW_BOUND_MS / 4));
    take_answers(&equip_lyra, "uid-rifle-7", "Weapon_Rifle");
    equip_rpc(&equip_lyra, "uid-rifle-7", "Weapon_Rifle");
    frames(2, 16);
    CHECK(count_of(EV_END_TURN) == 1);
    /* one step runs out while another chain is in flight: the press stays kept, and the line says so */
    reset();
    drag_to_slot(&item_a);
    clock_now += WL3_EQW_BOUND_MS / 2;
    take_item_detour(&take_inventory, &item_b, &cb_dclick, NULL);
    press_end_turn(&go_lyra);
    frames(1, WL3_EQW_BOUND_MS - WL3_EQW_BOUND_MS / 2);
    CHECK(count_of(EV_END_TURN) == 0 && wl3_eqw_holding(&book));
    CHECK(logged("(uid uid-rifle-7) went %u ms without its next step here; End Turn no longer waits for it, and still waits for 1 "
                 "other equips", WL3_EQW_BOUND_MS) && !strstr(output, "went out"));
    take_answers(&equip_lyra, "uid-pistol-2", "Weapon_Pistol");
    equip_rpc(&equip_lyra, "uid-pistol-2", "Weapon_Pistol");
    frames(1, 16);
    CHECK(end_turn_after_apply());
    /* a step runs out in the frame the turn moves on: it's named, and the press is dropped, not sent */
    reset();
    drag_to_slot(&item_a);
    press_end_turn(&go_lyra);
    F(int, &zone_obj, GAME_ZONE_CURRENT) = OTHER_PLAYER;
    frames(1, WL3_EQW_BOUND_MS);
    CHECK(count_of(EV_END_TURN) == 0 && logged("without its next step here; End Turn no longer waits for it\n") &&
          logged("a kept End Turn was dropped after %u ms", WL3_EQW_BOUND_MS) && !strstr(output, "went out"));
    printf("PASS combat_equip_wait bound: a step that doesn't answer stops holding End Turn %u ms after the chain's last "
           "step, with one line naming it and what the press does then (goes out, still waits for others, or is dropped); "
           "its late apply sends nothing more\n", WL3_EQW_BOUND_MS);
}
static void presses_for_two_fights_each_wait(void) {
    for (int order = 0; order < 2; ++order) {
        reset();
        drag_to_slot(&item_a);
        press_end_turn(order ? &go_car : &go_lyra);
        press_end_turn(order ? &go_lyra : &go_car);
        frames(2, 16);
        CHECK(count_of(EV_END_TURN) == 0 && book.kept[0].used && book.kept[1].used);
        take_answers(&equip_lyra, "uid-rifle-7", "Weapon_Rifle");
        equip_rpc(&equip_lyra, "uid-rifle-7", "Weapon_Rifle");
        frames(1, 16);
        CHECK(count_of(EV_END_TURN) == 2 && ended_for(&go_lyra) && ended_for(&go_car) && index_of(EV_END_TURN, 0) > index_of(EV_APPLY, 0));
        CHECK(handles_live == 0);
    }
    /* a second press for the same fight adds nothing */
    reset();
    drag_to_slot(&item_a);
    press_end_turn(&go_lyra);
    press_end_turn(&go_kwon);
    press_end_turn(&go_lyra);
    take_answers(&equip_lyra, "uid-rifle-7", "Weapon_Rifle");
    equip_rpc(&equip_lyra, "uid-rifle-7", "Weapon_Rifle");
    frames(3, 16);
    CHECK(count_of(EV_END_TURN) == 1 && events[index_of(EV_END_TURN, 0)].who == &go_lyra && handles_live == 0);
    /* with nothing in flight, the Kodiak's end in another fight goes at once while Lyra's press waits for her action */
    reset();
    drag_to_slot(&item_a);
    press_end_turn(&go_lyra);
    set_acting(&mob_lyra, true);
    take_answers(&equip_lyra, "uid-rifle-7", "Weapon_Rifle");
    equip_rpc(&equip_lyra, "uid-rifle-7", "Weapon_Rifle");
    frames(1, 16);
    press_end_turn(&go_car);
    CHECK(count_of(EV_END_TURN) == 1 && ended_for(&go_car) && wl3_eqw_holding(&book));
    set_acting(&mob_lyra, false);
    frames(1, 16);
    CHECK(count_of(EV_END_TURN) == 2 && ended_for(&go_lyra));
    /* every press slot taken: a press for yet another fight goes out, with a line */
    reset();
    drag_to_slot(&item_a);
    for (unsigned i = 0; i < WL3_EQW_PRESSES; ++i) press_end_turn(&go_extra[i]);
    CHECK(count_of(EV_END_TURN) == 0);
    press_end_turn(&go_extra[WL3_EQW_PRESSES]);
    CHECK(count_of(EV_END_TURN) == 1 && ended_for(&go_extra[WL3_EQW_PRESSES]) &&
          logged("%u End Turn presses are kept already; this one, for another fight, goes out now", WL3_EQW_PRESSES));
    take_answers(&equip_lyra, "uid-rifle-7", "Weapon_Rifle");
    equip_rpc(&equip_lyra, "uid-rifle-7", "Weapon_Rifle");
    frames(1, 16);
    CHECK(count_of(EV_END_TURN) == (int)WL3_EQW_PRESSES + 1 && handles_live == 0);
    printf("PASS combat_equip_wait fights: a press for another fight (the Kodiak's end, Auto End Turn there) gets its own "
           "decision in either order, and a second press only adds nothing for the fight it is kept for; past %u kept "
           "presses one goes out\n", WL3_EQW_PRESSES);
}
static void two_takes_of_one_consumable_are_followed_apart(void) {
    reset();
    take_count_detour(&take_inventory, &template_obj, 1, &cb_usable_slot, NULL);
    take_count_detour(&take_inventory, &template_obj, 1, &cb_usable_slot, NULL);
    press_end_turn(&go_lyra);
    take_answers(&equip_lyra, "uid-grenade-1", "Consumable_Grenade_Frag");
    take_answers(&equip_kwon, "uid-grenade-2", "Consumable_Grenade_Frag");
    equip_rpc(&equip_lyra, "uid-grenade-1", "Consumable_Grenade_Frag");
    frames(2, 16);
    CHECK(count_of(EV_END_TURN) == 0 && wl3_eqw_in_flight(&book, clock_now) == 1);
    equip_rpc(&equip_kwon, "uid-grenade-2", "Consumable_Grenade_Frag");
    frames(1, 16);
    CHECK(count_of(EV_END_TURN) == 1 && index_of(EV_END_TURN, 0) > index_of(EV_APPLY, 1));
    printf("PASS combat_equip_wait two takes: two drops of one consumable in flight together are two chains, each ended "
           "only by its own equip's RPC\n");
}
static void kodiak_ends_while_the_release_runs(void) {
    drag_to_slot(&item_b);
    press_end_turn(&go_car);
}
static void a_press_kept_inside_the_release_call(void) {
    reset_as(HOST);
    drag_to_slot(&item_a);
    press_end_turn(&go_lyra);
    take_answers(&equip_lyra, "uid-rifle-7", "Weapon_Rifle");
    equip_rpc(&equip_lyra, "uid-rifle-7", "Weapon_Rifle");
    during_send = kodiak_ends_while_the_release_runs;
    frames(1, 16);
    CHECK(count_of(EV_END_TURN) == 1 && ended_for(&go_lyra) && wl3_eqw_holding(&book) && handles_live == 4);
    CHECK(book.kept[0].used && wl3_gc_target(kept[0].go) == (Il2CppObject *)&go_car);
    take_answers(&equip_lyra, "uid-pistol-2", "Weapon_Pistol");
    equip_rpc(&equip_lyra, "uid-pistol-2", "Weapon_Pistol");
    frames(1, 16);
    CHECK(count_of(EV_END_TURN) == 2 && ended_for(&go_car) && handles_live == 0);
    printf("PASS combat_equip_wait release call: a press kept while the host's release call runs keeps its own slot and "
           "handles, and goes out after its own equip; the released press's handles are freed\n");
}
static void the_kept_line_names_a_chain_in_flight(void) {
    reset();
    take_count_detour(&take_inventory, &template_obj, 1, &cb_usable_slot, NULL);
    take_item_detour(&take_inventory, &item_b, &cb_dclick, NULL);
    clock_now += WL3_EQW_BOUND_MS + 16;
    drag_to_slot(&item_a);
    press_end_turn(&go_lyra);
    CHECK(logged("End Turn kept while 1 equips are in flight; the oldest is a drop on an inventory equipment slot (uid uid-rifle-7)") &&
          !strstr(output, "uid uid-pistol-2"));
    printf("PASS combat_equip_wait kept line: the line names the oldest chain still in flight, not one that ran out with "
           "nothing kept\n");
}
static void a_repeat_press_is_handed_over(void) {
    /* Lyra's press is kept, Kwon's for the same fight adds nothing; Lyra leaves the fight's turn, and Kwon's press then
     * gets its own decision */
    reset();
    drag_to_slot(&item_a);
    press_end_turn(&go_lyra);
    press_end_turn(&go_kwon);
    F(zone *, &mob_lyra, GAME_MOB_ZONE) = &zone_other;
    take_answers(&equip_lyra, "uid-rifle-7", "Weapon_Rifle");
    equip_rpc(&equip_lyra, "uid-rifle-7", "Weapon_Rifle");
    frames(1, 16);
    CHECK(count_of(EV_END_TURN) == 1 && ended_for(&go_kwon) && handles_live == 0 &&
          logged("a kept End Turn's character left its fight's turn after 16 ms; the later press there goes through its own decision"));
    /* while a chain is still in flight, the later press is kept in its turn */
    reset();
    drag_to_slot(&item_a);
    press_end_turn(&go_lyra);
    press_end_turn(&go_kwon);
    F(zone *, &mob_lyra, GAME_MOB_ZONE) = &zone_other;
    frames(1, 16);
    CHECK(count_of(EV_END_TURN) == 0 && wl3_eqw_holding(&book) && wl3_gc_target(kept[0].go) == (Il2CppObject *)&go_kwon);
    take_answers(&equip_lyra, "uid-rifle-7", "Weapon_Rifle");
    equip_rpc(&equip_lyra, "uid-rifle-7", "Weapon_Rifle");
    frames(1, 16);
    CHECK(count_of(EV_END_TURN) == 1 && ended_for(&go_kwon) && handles_live == 0);
    /* with the fight's turn over, or the later character gone too, nothing goes out; a released press takes the later
     * one's handles with it */
    reset();
    drag_to_slot(&item_a);
    press_end_turn(&go_lyra);
    press_end_turn(&go_kwon);
    F(int, &zone_obj, GAME_ZONE_CURRENT) = OTHER_PLAYER;
    frames(1, 16);
    CHECK(count_of(EV_END_TURN) == 0 && handles_live == 0 && logged("a kept End Turn was dropped after 16 ms"));
    reset();
    drag_to_slot(&item_a);
    press_end_turn(&go_lyra);
    press_end_turn(&go_kwon);
    F(zone *, &mob_lyra, GAME_MOB_ZONE) = &zone_other;
    F(void *, &mob_kwon, GAME_OBJECT_NATIVE) = NULL;
    frames(1, 16);
    CHECK(count_of(EV_END_TURN) == 0 && handles_live == 0);
    reset();
    drag_to_slot(&item_a);
    press_end_turn(&go_lyra);
    press_end_turn(&go_kwon);
    press_end_turn(&go_lyra);
    take_answers(&equip_lyra, "uid-rifle-7", "Weapon_Rifle");
    equip_rpc(&equip_lyra, "uid-rifle-7", "Weapon_Rifle");
    frames(2, 16);
    CHECK(count_of(EV_END_TURN) == 1 && ended_for(&go_lyra) && handles_live == 0);
    /* the kept press's own character pressing again doesn't take the later press's place */
    reset();
    drag_to_slot(&item_a);
    press_end_turn(&go_lyra);
    press_end_turn(&go_kwon);
    press_end_turn(&go_lyra);
    F(zone *, &mob_lyra, GAME_MOB_ZONE) = &zone_other;
    take_answers(&equip_lyra, "uid-rifle-7", "Weapon_Rifle");
    equip_rpc(&equip_lyra, "uid-rifle-7", "Weapon_Rifle");
    frames(1, 16);
    CHECK(count_of(EV_END_TURN) == 1 && ended_for(&go_kwon) && handles_live == 0);
    /* a later press replaces the one before it, whose handles go */
    reset();
    drag_to_slot(&item_a);
    F(zone *, &mob_extra[0], GAME_MOB_ZONE) = &zone_obj;
    press_end_turn(&go_lyra);
    press_end_turn(&go_kwon);
    CHECK(handles_live == 7);
    press_end_turn(&go_extra[0]);
    CHECK(handles_live == 7);
    F(zone *, &mob_lyra, GAME_MOB_ZONE) = &zone_other;
    take_answers(&equip_lyra, "uid-rifle-7", "Weapon_Rifle");
    equip_rpc(&equip_lyra, "uid-rifle-7", "Weapon_Rifle");
    frames(1, 16);
    CHECK(count_of(EV_END_TURN) == 1 && ended_for(&go_extra[0]) && handles_live == 0);
    printf("PASS combat_equip_wait handed over: a press swallowed as a repeat gets its own decision when the kept press "
           "can't go but its own character still can, the latest such press standing for the ones before it; otherwise "
           "it goes with the kept press\n");
}
static void the_release_waits_for_the_fights_actions(void) {
    reset();
    drag_to_slot(&item_a);
    press_end_turn(&go_lyra);
    set_acting(&mob_lyra, true);
    take_answers(&equip_lyra, "uid-rifle-7", "Weapon_Rifle");
    equip_rpc(&equip_lyra, "uid-rifle-7", "Weapon_Rifle");
    frames(5, 16);
    CHECK(count_of(EV_END_TURN) == 0 &&
          logged("the equips have applied; the kept End Turn waits for its fight's actions to finish (at most %u ms)", WL3_EQW_ACTING_BOUND_MS));
    press_end_turn(&go_lyra);
    press_end_turn(&go_kwon);
    frames(1, 16);
    CHECK(count_of(EV_END_TURN) == 0);
    set_acting(&mob_lyra, false);
    frames(1, 16);
    CHECK(count_of(EV_END_TURN) == 1 && events[index_of(EV_END_TURN, 0)].who == &go_lyra &&
          logged("the kept End Turn went out %d ms after it was pressed\n", 7 * 16));
    frames(2, 16);
    CHECK(count_of(EV_END_TURN) == 1 && handles_live == 0);
    /* a character acting in another fight, one not of this peer's party, one gone and one out of combat don't hold it */
    reset();
    drag_to_slot(&item_a);
    press_end_turn(&go_lyra);
    F(zone *, &mob_kwon, GAME_MOB_ZONE) = &zone_other;
    set_acting(&mob_kwon, true);
    set_acting(&mob_other, true);
    F(int, &party_list, 0x18) = 4;
    F(mob *, party_items, 0x30) = &mob_extra[0];
    F(mob *, party_items, 0x38) = &mob_extra[1];
    F(zone *, &mob_extra[0], GAME_MOB_ZONE) = &zone_obj;
    F(zone *, &mob_extra[1], GAME_MOB_ZONE) = &zone_obj;
    set_acting(&mob_extra[0], true);
    set_acting(&mob_extra[1], true);
    F(void *, &mob_extra[0], GAME_OBJECT_NATIVE) = NULL;
    F(bool, &mob_extra[1], GAME_MOB_IN_COMBAT) = false;
    take_answers(&equip_lyra, "uid-rifle-7", "Weapon_Rifle");
    equip_rpc(&equip_lyra, "uid-rifle-7", "Weapon_Rifle");
    frames(1, 16);
    CHECK(count_of(EV_END_TURN) == 1);
    /* an action that never finishes holds it at most the acting bound */
    reset();
    drag_to_slot(&item_a);
    press_end_turn(&go_lyra);
    set_acting(&mob_kwon, true);
    take_answers(&equip_lyra, "uid-rifle-7", "Weapon_Rifle");
    equip_rpc(&equip_lyra, "uid-rifle-7", "Weapon_Rifle");
    frames(1, 16);
    frames(1, WL3_EQW_ACTING_BOUND_MS - 1);
    CHECK(count_of(EV_END_TURN) == 0);
    frames(1, 1);
    CHECK(count_of(EV_END_TURN) == 1 &&
          logged("went out %u ms after it was pressed, while its fight's actions ran on past the %u ms bound", 16u + WL3_EQW_ACTING_BOUND_MS,
                 WL3_EQW_ACTING_BOUND_MS));
    printf("PASS combat_equip_wait actions: once the equips have applied the kept End Turn waits until no character of "
           "this peer's party in its fight is acting, as the HUD's End Turn does, at most %u ms; another press for that fight "
           "meanwhile (Auto End Turn after the action) adds nothing\n", WL3_EQW_ACTING_BOUND_MS);
}
static void a_press_with_nothing_in_flight_or_outside_a_fight(void) {
    reset();
    press_end_turn(&go_lyra);
    CHECK(count_of(EV_END_TURN) == 1 && handles_live == 0 && output[0] == 0 && managed_calls == 0);
    drag_to_slot(&item_a);
    F(bool, &zone_obj, GAME_ZONE_IN_COMBAT) = false;
    press_end_turn(&go_lyra);
    CHECK(count_of(EV_END_TURN) == 2);
    F(bool, &zone_obj, GAME_ZONE_IN_COMBAT) = true;
    F(void *, &mob_lyra, GAME_MOB_ZONE) = NULL;
    press_end_turn(&go_lyra);
    CHECK(count_of(EV_END_TURN) == 3);
    call_end_turn(&input, NULL);
    CHECK(count_of(EV_END_TURN) == 4 && handles_live == 0);
    printf("PASS combat_equip_wait no wait: with no equip in flight (read without a managed call), or with the requester "
           "outside a fight, End Turn leaves at the press as before\n");
}
static void a_turn_that_moved_on_drops_the_press(void) {
    static const char *const why[] = {"its fight's turn is another faction's", "this player isn't acting in its fight's shared turn",
                                      "its fight's turn switched", "its fight ended", "its character left the fight",
                                      "its character or its fight is gone", "its character or its fight is gone"};
    for (int c = 0; c < 7; ++c) {
        reset();
        drag_to_slot(&item_a);
        press_end_turn(&go_lyra);
        frames(2, 16);
        switch (c) {
        case 0: F(int, &zone_obj, GAME_ZONE_CURRENT) = OTHER_PLAYER; break;
        case 1: phase_acting = 0; break;
        case 2: turn_switches_to(&zone_obj, GUEST); break;
        case 3: F(bool, &zone_obj, GAME_ZONE_IN_COMBAT) = false; break;
        case 4: F(zone *, &mob_lyra, GAME_MOB_ZONE) = &zone_other; break;
        case 5: F(void *, &mob_lyra, GAME_OBJECT_NATIVE) = NULL; break;
        default: F(void *, &zone_obj, GAME_OBJECT_NATIVE) = NULL; break;
        }
        frames(1, 16);
        take_answers(&equip_lyra, "uid-rifle-7", "Weapon_Rifle");
        equip_rpc(&equip_lyra, "uid-rifle-7", "Weapon_Rifle");
        frames(3, 16);
        CHECK(count_of(EV_END_TURN) == 0 && handles_live == 0 && logged("a kept End Turn was dropped after 48 ms: %s\n", why[c]));
    }
    /* in a shared phase the phase says whose turn it is, whatever currentFaction says */
    reset();
    drag_to_slot(&item_a);
    press_end_turn(&go_lyra);
    phase_acting = 1;
    F(int, &zone_obj, GAME_ZONE_CURRENT) = OTHER_PLAYER;
    take_answers(&equip_lyra, "uid-rifle-7", "Weapon_Rifle");
    equip_rpc(&equip_lyra, "uid-rifle-7", "Weapon_Rifle");
    frames(1, 16);
    CHECK(end_turn_after_apply());
    printf("PASS combat_equip_wait moved on: a kept press is dropped, not sent into a later turn, when the local player's "
           "turn (or its phase part) or the character's fight changes, the fight ends or its turn switches (even back to "
           "the player) while it waits, or the character or the fight is gone, with a line saying which\n");
}
typedef enum { ROUND_WITH_THE_WRAP, ROUND_NEVER, ROUND_LATER } round_rule;
static const struct { int local, other; round_rule round; } peers[] = {
    {HOST, GUEST, ROUND_WITH_THE_WRAP},
    {GUEST, HOST, ROUND_NEVER},
    {OTHER_PLAYER, HOST, ROUND_LATER},
};
static size_t peer_now;
static void round_moves_on(void) { ++F(int, &zone_obj, GAME_ZONE_ROUND); }
static void the_order_wraps_as_the_equip_applies(void) {
    equip_rpc(&equip_lyra, "uid-rifle-7", "Weapon_Rifle");
    turn_switches_to(&zone_obj, peers[peer_now].other);
    turn_switches_to(&zone_obj, peers[peer_now].local);
    if (peers[peer_now].round == ROUND_WITH_THE_WRAP) round_moves_on();
}
static void a_later_turn_of_the_same_player_gets_no_kept_press(void) {
    for (peer_now = 0; peer_now < WL3_COUNT(peers); ++peer_now) {
        const int local = peers[peer_now].local, other = peers[peer_now].other;
        /* the turn moves to another faction: dropped */
        reset_as(local);
        drag_to_slot(&item_a);
        press_end_turn(&go_lyra);
        frames(2, 16);
        turn_switches_to(&zone_obj, other);
        frames(1, 16);
        take_answers(&equip_lyra, "uid-rifle-7", "Weapon_Rifle");
        equip_rpc(&equip_lyra, "uid-rifle-7", "Weapon_Rifle");
        frames(2, 16);
        CHECK(count_of(EV_END_TURN) == 0 && handles_live == 0 && logged("a kept End Turn was dropped after 48 ms: its fight's turn switched"));
        /* the order wraps back to the player in the frame the equip applies: dropped, not sent into the new turn */
        reset_as(local);
        drag_to_slot(&item_a);
        press_end_turn(&go_lyra);
        take_answers(&equip_lyra, "uid-rifle-7", "Weapon_Rifle");
        frames(2, 16);
        during_unet = the_order_wraps_as_the_equip_applies;
        frames(1, 16);
        if (peers[peer_now].round == ROUND_LATER) round_moves_on();
        frames(2, 16);
        CHECK(count_of(EV_APPLY) == 1 && count_of(EV_END_TURN) == 0 && handles_live == 0 &&
              logged("a kept End Turn was dropped after 48 ms: its fight's turn switched"));
        /* the same in a shared phase, the player acting in the next phase too */
        reset_as(local);
        phase_acting = 1;
        drag_to_slot(&item_a);
        press_end_turn(&go_lyra);
        take_answers(&equip_lyra, "uid-rifle-7", "Weapon_Rifle");
        during_unet = the_order_wraps_as_the_equip_applies;
        frames(1, 16);
        CHECK(count_of(EV_APPLY) == 1 && count_of(EV_END_TURN) == 0 && handles_live == 0);
        /* the press's character left the fight and a later press's is still there, but the turn switched: both dropped */
        reset_as(local);
        drag_to_slot(&item_a);
        press_end_turn(&go_lyra);
        press_end_turn(&go_kwon);
        F(zone *, &mob_lyra, GAME_MOB_ZONE) = &zone_other;
        take_answers(&equip_lyra, "uid-rifle-7", "Weapon_Rifle");
        during_unet = the_order_wraps_as_the_equip_applies;
        frames(1, 16);
        CHECK(count_of(EV_END_TURN) == 0 && handles_live == 0 &&
              logged("a kept End Turn was dropped after 16 ms: its character left the fight; the later press's: its fight's "
                     "turn switched\n"));
    }
    printf("PASS combat_equip_wait later turn: on the host, a 2P guest (whose round stays 0) and a 3P guest (whose round "
           "is a late mirror), a turn switch in the press's fight drops the kept press, also when the order wraps back to "
           "the player (shared phase or not) in the frame its equip applies, and then a later press's hand-over doesn't "
           "happen either\n");
}
static void the_press_keeps_its_turn_until_its_fight_switches(void) {
    /* a 3P guest's round mirror lands while the press is kept, with no turn switch: the press goes out */
    reset_as(OTHER_PLAYER);
    drag_to_slot(&item_a);
    press_end_turn(&go_lyra);
    frames(2, 16);
    round_moves_on();
    frames(1, 16);
    take_answers(&equip_lyra, "uid-rifle-7", "Weapon_Rifle");
    equip_rpc(&equip_lyra, "uid-rifle-7", "Weapon_Rifle");
    frames(1, 16);
    CHECK(end_turn_after_apply() && !strstr(output, "dropped"));
    /* the same in a shared phase */
    reset_as(OTHER_PLAYER);
    phase_acting = 1;
    F(int, &zone_obj, GAME_ZONE_CURRENT) = HOST;
    drag_to_slot(&item_a);
    press_end_turn(&go_lyra);
    frames(2, 16);
    round_moves_on();
    take_answers(&equip_lyra, "uid-rifle-7", "Weapon_Rifle");
    equip_rpc(&equip_lyra, "uid-rifle-7", "Weapon_Rifle");
    frames(1, 16);
    CHECK(end_turn_after_apply());
    /* the same while a later press for the fight waits to take over: it goes out */
    reset_as(OTHER_PLAYER);
    drag_to_slot(&item_a);
    press_end_turn(&go_lyra);
    press_end_turn(&go_kwon);
    F(zone *, &mob_lyra, GAME_MOB_ZONE) = &zone_other;
    round_moves_on();
    take_answers(&equip_lyra, "uid-rifle-7", "Weapon_Rifle");
    equip_rpc(&equip_lyra, "uid-rifle-7", "Weapon_Rifle");
    frames(1, 16);
    CHECK(count_of(EV_END_TURN) == 1 && ended_for(&go_kwon) && !strstr(output, "dropped"));
    /* a switch in another fight, or one before the press, isn't the press's */
    reset();
    turn_switches_to(&zone_obj, GUEST);
    drag_to_slot(&item_a);
    press_end_turn(&go_lyra);
    press_end_turn(&go_car);
    turn_switches_to(&zone_other, OTHER_PLAYER);
    take_answers(&equip_lyra, "uid-rifle-7", "Weapon_Rifle");
    equip_rpc(&equip_lyra, "uid-rifle-7", "Weapon_Rifle");
    frames(1, 16);
    CHECK(count_of(EV_END_TURN) == 1 && ended_for(&go_lyra) && handles_live == 0 && logged("dropped after 16 ms: its fight's turn switched"));
    printf("PASS combat_equip_wait same turn: a kept press goes out while its fight hasn't switched turns, whatever the "
           "round (a 3P guest's mirror landing during the hold), in a shared phase too, and so does a later press taking "
           "over; a switch in another fight drops only that fight's press, and one before the press doesn't count\n");
}
static object items[WL3_EQW_CHAINS], instances[WL3_EQW_CHAINS];
static char uids[WL3_EQW_CHAINS][16];
static void failures_of_the_shell_send_at_once_or_say_so(void) {
    reset();
    drag_to_slot(&item_a);
    handles_refused = 1;
    press_end_turn(&go_lyra);
    CHECK(count_of(EV_END_TURN) == 1 && !wl3_eqw_holding(&book) && strstr(output, "no GC handle to keep the End Turn press"));
    reset();
    drag_to_slot(&item_a);
    press_end_turn(&go_lyra);
    invoke_fails = 1;
    take_answers(&equip_lyra, "uid-rifle-7", "Weapon_Rifle");
    equip_rpc(&equip_lyra, "uid-rifle-7", "Weapon_Rifle");
    frames(1, 16);
    CHECK(count_of(EV_END_TURN) == 0 && handles_live == 0 && strstr(output, "sending the kept End Turn failed"));
    reset();
    for (unsigned i = 0; i < WL3_EQW_CHAINS; ++i) {
        snprintf(uids[i], sizeof(uids[i]), "u%u", i);
        make_item(&items[i], &instances[i], uids[i]);
        drag_to_slot(&items[i]);
    }
    drag_to_slot(&item_a);
    CHECK(logged("%u equips already in flight; End Turn won't wait for a drop on an inventory equipment slot (uid uid-rifle-7)", WL3_EQW_CHAINS));
    output[0] = 0;
    clock_now += WL3_EQW_BOUND_MS;
    drag_to_slot(&item_a);
    press_end_turn(&go_lyra);
    CHECK(output[0] && !strstr(output, "already in flight") && count_of(EV_END_TURN) == 0 && wl3_eqw_holding(&book));
    reset();
    game_class = NULL;
    drag_to_slot(&item_a);
    press_end_turn(&go_lyra);
    set_acting(&mob_lyra, true);
    no_game = true;
    take_answers(&equip_lyra, "uid-rifle-7", "Weapon_Rifle");
    equip_rpc(&equip_lyra, "uid-rifle-7", "Weapon_Rifle");
    frames(1, 16);
    CHECK(count_of(EV_END_TURN) == 1);
    printf("PASS combat_equip_wait failures: no handle sends the press at once, a failed send is said, a full table names "
           "the equip it can't follow until its chains run out, and an unreadable party waits for no action\n");
}
static void the_off_path_reads_nothing(void) {
    reset();
    active = 0;
    take_item_detour(&take_inventory, NULL, &cb_drop, NULL);
    take_count_detour(&take_inventory, NULL, 1, &cb_usable_slot, NULL);
    trade_done_detour(NULL, false, NULL);
    take_answers(NULL, NULL, NULL);
    equip_rpc(NULL, NULL, NULL);
    drop_on_doll(&item_a);
    tick_detour(&callbacks, NULL);
    CHECK(count_of(EV_TAKE) == 2 && count_of(EV_EQUIP) == 1 && count_of(EV_APPLY) == 1 && count_of(EV_TRANSFER) == 1 && unet_frames == 1);
    CHECK(wl3_eqw_in_flight(&book, clock_now) == 0 && !wl3_eqw_holding(&book) && output[0] == 0 && !keep_end_call(&input, &go_lyra, false) &&
          !keep_end_call(&input, &go_lyra, true));
    CHECK(managed_calls == 0);
    printf("PASS combat_equip_wait off: every detour runs its original once and keeps nothing\n");
}
static void a_kept_press_makes_no_managed_call_each_frame(void) {
    reset();
    drag_to_slot(&item_a);
    press_end_turn(&go_lyra);
    managed_calls = faction_reads = 0;
    frames((int)(WL3_EQW_BOUND_MS / 2 / 16), 16);
    CHECK(managed_calls == 0 && faction_reads == 0);
    set_acting(&mob_lyra, true);
    take_answers(&equip_lyra, "uid-rifle-7", "Weapon_Rifle");
    equip_rpc(&equip_lyra, "uid-rifle-7", "Weapon_Rifle");
    managed_calls = faction_reads = 0;
    frames((int)(WL3_EQW_ACTING_BOUND_MS / 2 / 16), 16);
    CHECK(managed_calls == 0 && faction_reads == 0 && count_of(EV_END_TURN) == 0);
    set_acting(&mob_lyra, false);
    frames(1, 16);
    CHECK(managed_calls == 1 && count_of(EV_END_TURN) == 1);
    printf("PASS combat_equip_wait frames: while a press is kept each frame makes no managed call and no by-name lookup of the "
           "local faction; the one managed call is "
           "the release\n");
}
static void the_lines_are_capped(void) {
    reset();
    for (unsigned i = 0; i < WL3_EQW_LOG_LIMIT + 5; ++i) {
        drag_to_slot(&item_a);
        press_end_turn(&go_lyra);
        take_answers(&equip_lyra, "uid-rifle-7", "Weapon_Rifle");
        equip_rpc(&equip_lyra, "uid-rifle-7", "Weapon_Rifle");
        frames(1, 16);
    }
    CHECK(lines == WL3_EQW_LOG_LIMIT && logged("%u lines written, the limit; later lines are dropped", WL3_EQW_LOG_LIMIT));
    printf("PASS combat_equip_wait lines: at most %u lines per session, the last saying so\n", WL3_EQW_LOG_LIMIT);
}

/* ---- Auto End Turn and the host's AP: the pure rules ------------------------------------------------------------ */
static void test_answer_rules(void) {
    wl3_eqw_book b;
    wl3_eqw_answer a;
    wl3_eqw_awaited w, later, was;
    const wl3_eqw_start *drop = &wl3_eqw_completions[0];
    wl3_eqw_key rifle = wl3_eqw_key_make(WL3_EQW_BY_UID, "uid-rifle-7");
    const uintptr_t fight_a = 0xA0, fight_b = 0xB0;
    const uint64_t t = 100000, bound = WL3_EQW_ANSWER_BOUND_MS;
    const wl3_eqw_ap_state lyra = {1272, 227, 226}, lyra_answered = {1272, 227, 227}, lyra_ahead = {1272, 227, 228},
                           lyra_later = {1272, 228, 227};
    const wl3_eqw_ap_state both[2] = {{1272, 227, 226}, {1273, 41, 40}}, kwon_due[2] = {{1272, 227, 227}, {1273, 41, 40}};
    const uint32_t none[2] = {226, 40}, lyra_in[2] = {227, 40}, kwon_in[2] = {226, 41}, all_in[2] = {227, 41}, beyond[2] = {228, 42};
    wl3_eqw_ap_state many[WL3_EQW_AWAITED + 1];
    /* which characters an Auto End Turn awaits */
    w = wl3_eqw_awaits(true, true, &lyra, 1, t);
    CHECK(w.on && w.n == 1 && w.due[0].net == 1272 && w.due[0].count == 227 && w.since_ms == t);
    CHECK(!wl3_eqw_awaits(false, true, &lyra, 1, t).on && !wl3_eqw_awaits(true, false, &lyra, 1, t).on &&
          !wl3_eqw_awaits(true, true, NULL, 1, t).on && !wl3_eqw_awaits(true, true, &lyra, 0, t).on);
    CHECK(!wl3_eqw_awaits(true, true, &lyra_answered, 1, t).on && !wl3_eqw_awaits(true, true, &lyra_ahead, 1, t).on);
    w = wl3_eqw_awaits(true, true, both, 2, t);
    CHECK(w.on && w.n == 2 && w.due[0].net == 1272 && w.due[1].net == 1273 && w.due[1].count == 41);
    w = wl3_eqw_awaits(true, true, kwon_due, 2, t);
    CHECK(w.on && w.n == 1 && w.due[0].net == 1273 && w.due[0].count == 41);
    for (unsigned i = 0; i < WL3_COUNT(many); ++i) many[i] = (wl3_eqw_ap_state){2000u + i, 10, 9};
    w = wl3_eqw_awaits(true, true, many, WL3_COUNT(many), t);
    CHECK(w.n == WL3_EQW_AWAITED && w.due[WL3_EQW_AWAITED - 1].net == 2000u + WL3_EQW_AWAITED - 1);
    /* an awaiting press is kept with nothing in flight; any other press there replaces it, a later awaiting one retargets
     * it */
    memset(&b, 0, sizeof(b));
    w = wl3_eqw_awaits(true, true, &lyra, 1, t);
    CHECK(wl3_eqw_gate(&b, t, true, fight_a, false) == WL3_EQW_SEND && wl3_eqw_gate(&b, t, false, fight_a, true) == WL3_EQW_SEND);
    CHECK(wl3_eqw_gate(&b, t, true, fight_a, true) == WL3_EQW_KEEP && wl3_eqw_hold(&b, t, fight_a, true) == 0);
    CHECK(b.kept[0].automatic && !b.kept[0].equip_seen);
    wl3_eqw_await(&b, 0, &w);
    CHECK(b.kept[0].awaited.on && b.kept[0].awaited.n == 1 && b.kept[0].awaited.due[0].count == 227 && b.kept[0].awaited.since_ms == t);
    CHECK(wl3_eqw_gate(&b, t + 1, true, fight_a, true) == WL3_EQW_AWAIT_LATER && wl3_eqw_gate(&b, t + 1, true, fight_a, false) == WL3_EQW_REPLACE);
    CHECK(wl3_eqw_gate(&b, t + 1, true, fight_b, false) == WL3_EQW_SEND && wl3_eqw_gate(&b, t + 1, true, fight_b, true) == WL3_EQW_KEEP);
    later = wl3_eqw_awaits(true, true, &lyra_later, 1, t + 5);
    wl3_eqw_await(&b, 0, &later);
    CHECK(b.kept[0].awaited.due[0].count == 228 && b.kept[0].awaited.since_ms == t + 5);
    was = wl3_eqw_drop(&b, 0);
    CHECK(was.on && was.due[0].count == 228 && !wl3_eqw_holding(&b) && wl3_eqw_gate(&b, t + 6, true, fight_a, false) == WL3_EQW_SEND);
    /* answered but still kept (an equip in flight): a later Auto End Turn awaits its own answer, a pressed End Turn merges and
     * makes the kept press a pressed one */
    CHECK(wl3_eqw_open(&b, &rifle, drop, t + 7) == WL3_EQW_OPENED && wl3_eqw_hold(&b, t + 7, fight_a, true) == 0 && b.kept[0].equip_seen);
    wl3_eqw_await(&b, 0, &w);
    CHECK(wl3_eqw_answer_step(&b, 0, t + 8, true, all_in, true).verdict == WL3_EQW_ANSWERED);
    CHECK(wl3_eqw_gate(&b, t + 9, true, fight_a, true) == WL3_EQW_AWAIT_LATER && wl3_eqw_gate(&b, t + 9, true, fight_a, false) == WL3_EQW_ALREADY);
    wl3_eqw_pressed_again(&b, 0, true);
    CHECK(b.kept[0].automatic);
    wl3_eqw_pressed_again(&b, 0, false);
    CHECK(!b.kept[0].automatic && wl3_eqw_gate(&b, t + 9, true, fight_a, true) == WL3_EQW_ALREADY);
    memset(&b, 0, sizeof(b));
    CHECK(wl3_eqw_open(&b, &rifle, drop, t) == WL3_EQW_OPENED && wl3_eqw_hold(&b, t, fight_a, false) == 0 &&
          wl3_eqw_gate(&b, t + 1, true, fight_a, true) == WL3_EQW_ALREADY);
    memset(&b, 0, sizeof(b));
    for (unsigned k = 0; k < WL3_EQW_PRESSES; ++k) CHECK(wl3_eqw_hold(&b, t, 0x100 + k, false) == (int)k);
    CHECK(wl3_eqw_gate(&b, t, true, 0x200, true) == WL3_EQW_NO_ROOM);
    /* the answer: every awaited character's push taken at its count or later; until then the press waits */
    memset(&b, 0, sizeof(b));
    w = wl3_eqw_awaits(true, true, both, 2, t);
    CHECK(wl3_eqw_hold(&b, t, fight_a, true) == 0);
    wl3_eqw_await(&b, 0, &w);
    CHECK(wl3_eqw_answer_step(&b, 0, t + 10, true, none, true).verdict == WL3_EQW_AWAITING &&
          wl3_eqw_answer_step(&b, 0, t + 10, true, lyra_in, true).verdict == WL3_EQW_AWAITING &&
          wl3_eqw_answer_step(&b, 0, t + 10, true, kwon_in, true).verdict == WL3_EQW_AWAITING);
    CHECK(wl3_eqw_settle(&b, 0, t + 10, true, false, false, true).verdict == WL3_EQW_WAIT && b.kept[0].used);
    a = wl3_eqw_answer_step(&b, 0, t + 70, true, all_in, true);
    CHECK(a.verdict == WL3_EQW_ANSWERED && a.waited_ms == 70 && a.awaited.n == 2 && a.awaited.due[1].net == 1273 && !b.kept[0].awaited.on &&
          b.kept[0].used);
    CHECK(wl3_eqw_answer_step(&b, 0, t + 71, true, all_in, true).verdict == WL3_EQW_NOT_AWAITING);
    CHECK(wl3_eqw_settle(&b, 0, t + 71, true, false, false, true).verdict == WL3_EQW_RELEASE && !wl3_eqw_holding(&b));
    CHECK(wl3_eqw_hold(&b, t, fight_a, true) == 0);
    wl3_eqw_await(&b, 0, &w);
    a = wl3_eqw_answer_step(&b, 0, t + 70, true, beyond, false);
    CHECK(a.verdict == WL3_EQW_ANSWERED_HAS_AP && !wl3_eqw_holding(&b) && wl3_eqw_settle(&b, 0, t + 71, true, false, false, true).verdict == WL3_EQW_IDLE);
    /* after the answer the press is any kept press: an equip still in flight holds it */
    CHECK(wl3_eqw_open(&b, &rifle, drop, t) == WL3_EQW_OPENED && wl3_eqw_hold(&b, t, fight_a, true) == 0);
    wl3_eqw_await(&b, 0, &w);
    CHECK(wl3_eqw_answer_step(&b, 0, t + 5, true, all_in, true).verdict == WL3_EQW_ANSWERED &&
          wl3_eqw_settle(&b, 0, t + 5, true, false, false, true).verdict == WL3_EQW_WAIT);
    CHECK(wl3_eqw_close(&b, &rifle, t + 6) >= 0 && wl3_eqw_settle(&b, 0, t + 7, true, false, false, true).verdict == WL3_EQW_RELEASE);
    /* the bound: the press goes if the player is still out of AP here, else it is dropped */
    CHECK(wl3_eqw_hold(&b, t, fight_a, true) == 0);
    wl3_eqw_await(&b, 0, &w);
    CHECK(wl3_eqw_answer_step(&b, 0, t + bound - 1, true, lyra_in, true).verdict == WL3_EQW_AWAITING);
    a = wl3_eqw_answer_step(&b, 0, t + bound, true, lyra_in, true);
    CHECK(a.verdict == WL3_EQW_UNANSWERED && a.waited_ms == bound &&
          wl3_eqw_settle(&b, 0, t + bound, true, false, false, true).verdict == WL3_EQW_RELEASE);
    CHECK(wl3_eqw_hold(&b, t, fight_a, true) == 0);
    wl3_eqw_await(&b, 0, &w);
    CHECK(wl3_eqw_answer_step(&b, 0, t + bound, true, none, false).verdict == WL3_EQW_UNANSWERED_HAS_AP && !wl3_eqw_holding(&b));
    /* a turn that moved on is the settle's to drop, answer or not; a press that awaits nothing has no answer step */
    CHECK(wl3_eqw_hold(&b, t, fight_a, true) == 0);
    wl3_eqw_await(&b, 0, &w);
    CHECK(wl3_eqw_answer_step(&b, 0, t + 1, false, all_in, false).verdict == WL3_EQW_NOT_AWAITING && b.kept[0].awaited.on);
    CHECK(wl3_eqw_answer_step(&b, 0, t + 1, true, NULL, true).verdict == WL3_EQW_NOT_AWAITING && b.kept[0].awaited.on);
    CHECK(wl3_eqw_settle(&b, 0, t + 1, false, false, false, true).verdict == WL3_EQW_DROP && !wl3_eqw_holding(&b));
    CHECK(wl3_eqw_hold(&b, t, fight_a, false) == 0 && wl3_eqw_answer_step(&b, 0, t + bound, true, none, true).verdict == WL3_EQW_NOT_AWAITING);
    CHECK(wl3_eqw_answer_step(&b, WL3_EQW_PRESSES, t, true, none, true).verdict == WL3_EQW_NOT_AWAITING);
    /* the release of an Auto End Turn: no wait for actions unless an equip was in flight while it was kept, and dropped if
     * the player has AP; a pressed End Turn merged into it, or kept on its own, goes whatever the AP */
    memset(&b, 0, sizeof(b));
    CHECK(wl3_eqw_hold(&b, t, fight_a, true) == 0 && wl3_eqw_settle(&b, 0, t + 1, true, false, true, true).verdict == WL3_EQW_RELEASE);
    CHECK(wl3_eqw_hold(&b, t, fight_a, true) == 0 && wl3_eqw_settle(&b, 0, t + 1, true, false, false, false).verdict == WL3_EQW_DROP_HAS_AP &&
          !wl3_eqw_holding(&b));
    CHECK(wl3_eqw_hold(&b, t, fight_a, true) == 0);
    wl3_eqw_pressed_again(&b, 0, false);
    CHECK(wl3_eqw_settle(&b, 0, t + 1, true, false, false, false).verdict == WL3_EQW_RELEASE);
    CHECK(wl3_eqw_hold(&b, t, fight_a, false) == 0 && wl3_eqw_settle(&b, 0, t + 1, true, false, false, false).verdict == WL3_EQW_RELEASE);
    CHECK(wl3_eqw_open(&b, &rifle, drop, t) == WL3_EQW_OPENED && wl3_eqw_hold(&b, t, fight_a, true) == 0 && wl3_eqw_close(&b, &rifle, t + 1) >= 0);
    CHECK(wl3_eqw_settle(&b, 0, t + 2, true, false, true, true).verdict == WL3_EQW_WAIT_ACTING);
    memset(&b, 0, sizeof(b));
    CHECK(wl3_eqw_hold(&b, t, fight_a, true) == 0 && !b.kept[0].equip_seen && wl3_eqw_open(&b, &rifle, drop, t + 1) == WL3_EQW_OPENED);
    CHECK(wl3_eqw_settle(&b, 0, t + 2, true, false, true, true).verdict == WL3_EQW_WAIT && b.kept[0].equip_seen);
    CHECK(wl3_eqw_close(&b, &rifle, t + 3) >= 0 && wl3_eqw_settle(&b, 0, t + 4, true, false, true, true).verdict == WL3_EQW_WAIT_ACTING);
    printf("PASS combat_equip_wait Auto End Turn rules: only Auto End Turn awaits the host's AP, in this player's running part, "
           "for each character whose last push taken is older than its count; it is kept with nothing in flight, replaced by "
           "any other press for its fight and retargeted by a later Auto End Turn, also once answered; it goes once every "
           "awaited push is taken and the player is out of AP, is dropped if the player has AP, and after %u ms goes or is "
           "dropped by this copy's AP; it waits for actions only after an equip, and a moved-on turn drops it\n",
           WL3_EQW_ANSWER_BOUND_MS);
}

/* ---- Auto End Turn and the host's AP: the real gate, settle and release ---------------------------------------- */
/* A guest in a phase fight: the host's AP push decides lyra's AP, the last one taken at that count. */
static void guest_in_phase_at(uint32_t count) {
    reset();
    phase_acting = 1;
    pushes_decide(&mob_lyra, 1272, count);
}
/* rc19, guest A: net=1272's free attack (Draw!) at 0 AP kills its target; the host's copy adds 3 AP for the kill inside
 * the attack's completion, and its Mob.RpcAddActionPoints comes after this copy's charge has run Auto End Turn. */
static void the_kills_ap_arrives_after_auto_end_turn(void) {
    guest_in_phase_at(226);
    counted_rpc(); /* NetworkAI.RpcCommandAttack, rpc count 227 */
    auto_end_turn(&go_lyra);
    frames(3, 16);
    CHECK(count_of(EV_END_TURN) == 0 && wl3_eqw_holding(&book));
    counted_rpc(); /* Mob.RpcAddActionPoints, rpc count 228, whose body adds the kill's AP to this copy */
    F(int, &mob_lyra, GAME_MOB_AP) += 3;
    push_arrives(227, 3);
    CHECK(!copy_settles(&go_lyra));
    frames(1, 16);
    CHECK(count_of(EV_END_TURN) == 0 && wl3_eqw_holding(&book));
    push_arrives(228, 3);
    CHECK(copy_settles(&go_lyra));
    frames(2, 16);
    CHECK(count_of(EV_END_TURN) == 0 && !wl3_eqw_holding(&book) && handles_live == 0);
    CHECK(logged("combat_equip_wait: Auto End Turn for net=1272 was dropped once the host's AP push came, 80 ms after it was pressed "
                 "(net=1272 at rpc count 227 (taken 228)): AP 3, and this player has AP left"));
    press_end_turn(&go_lyra);
    frames(2, 16);
    CHECK(count_of(EV_END_TURN) == 1);
    printf("PASS combat_equip_wait kill's AP: Auto End Turn at 0 AP on a guest waits for the host's AP; the push at the "
           "attack's count waits behind the kill's RPC, the next one carries the kill's 3 AP and no End Turn goes; a later "
           "End Turn press goes as usual\n");
}
static void with_no_ap_for_the_kill_one_end_goes(void) {
    guest_in_phase_at(226);
    counted_rpc();
    auto_end_turn(&go_lyra);
    frames(2, 16);
    push_arrives(227, 0);
    CHECK(copy_settles(&go_lyra) && count_of(EV_END_TURN) == 0);
    frames(1, 16);
    CHECK(count_of(EV_END_TURN) == 1 && events[index_of(EV_END_TURN, 0)].who == &go_lyra && !wl3_eqw_holding(&book) && handles_live == 0);
    CHECK(logged("combat_equip_wait: Auto End Turn for net=1272 went out 48 ms after it was pressed: the host's AP push came after 48 ms "
                 "(net=1272 at rpc count 227 (taken 227)), AP 0, and this player is out of AP") &&
          lines == 0);
    frames(10, 16);
    CHECK(count_of(EV_END_TURN) == 1);
    /* the negative control: the same call not marked as Auto End Turn's goes out at once, before the host's AP */
    guest_in_phase_at(226);
    counted_rpc();
    end_call(&input, &go_lyra, false);
    CHECK(count_of(EV_END_TURN) == 1 && !wl3_eqw_holding(&book));
    printf("PASS combat_equip_wait no kill: with the host's AP 0 for the attack, the held Auto End Turn goes once, in the "
           "frame after the push, on the rate-limited log; unmarked, the same call goes at once (the unfixed order)\n");
}
static void the_host_and_single_player_and_other_guests_are_unchanged(void) {
    reset_as(HOST);
    phase_acting = 1;
    pushes_decide(&mob_lyra, 1272, 226);
    counted_rpc();
    auto_end_turn(&go_lyra);
    CHECK(count_of(EV_END_TURN) == 1 && !wl3_eqw_holding(&book) && managed_calls == 0);
    reset_as(HOST);
    auto_end_turn(&go_lyra);
    CHECK(count_of(EV_END_TURN) == 1 && !wl3_eqw_holding(&book) && managed_calls == 0);
    reset();
    auto_end_turn(&go_lyra);
    CHECK(count_of(EV_END_TURN) == 1);
    guest_in_phase_at(229);
    phase_acting = 0;
    counted_rpc();
    auto_end_turn(&go_lyra);
    CHECK(count_of(EV_END_TURN) == 1);
    guest_in_phase_at(227);
    auto_end_turn(&go_lyra);
    CHECK(count_of(EV_END_TURN) == 1 && !wl3_eqw_holding(&book) && handles_live == 0);
    printf("PASS combat_equip_wait unchanged: the host's own Auto End Turn and single player's go at once with no managed "
           "call; a guest's outside a phase fight, one after this player's part has ended (the end-of-turn Prepare's "
           "charge) and one whose AP the host already answered at its count all go at once\n");
}
static void an_end_turn_press_while_auto_end_turn_waits_goes_at_once(void) {
    guest_in_phase_at(226);
    counted_rpc();
    auto_end_turn(&go_lyra);
    frames(2, 16);
    press_end_turn(&go_lyra);
    CHECK(count_of(EV_END_TURN) == 1 && !wl3_eqw_holding(&book) && handles_live == 0);
    CHECK(logged("combat_equip_wait: the held Auto End Turn for net=1272 (awaiting the host's AP push for net=1272 at rpc count 227) was "
                 "dropped after 32 ms: another End Turn press for its fight replaces it"));
    push_arrives(227, 0);
    CHECK(copy_settles(&go_lyra));
    frames(5, 16);
    CHECK(count_of(EV_END_TURN) == 1);
    /* an equip in flight keeps the press, as it keeps any press, and it goes once, after the equip */
    guest_in_phase_at(226);
    drag_to_slot(&item_a);
    counted_rpc();
    auto_end_turn(&go_lyra);
    press_end_turn(&go_lyra);
    CHECK(count_of(EV_END_TURN) == 0 && wl3_eqw_holding(&book) && !book.kept[wl3_eqw_kept_for(&book, (uintptr_t)&zone_obj)].awaited.on);
    take_answers(&equip_lyra, "uid-rifle-7", "Weapon_Rifle");
    equip_rpc(&equip_lyra, "uid-rifle-7", "Weapon_Rifle");
    frames(1, 16);
    CHECK(end_turn_after_apply() && handles_live == 0);
    printf("PASS combat_equip_wait press while waiting: an End Turn press replaces the held Auto End Turn and goes as it "
           "would have (at once, or after an equip in flight), and the host gets one End Turn\n");
}
static void the_pushs_own_lowering_ends_the_turn_once(void) {
    guest_in_phase_at(226);
    F(int, &mob_lyra, GAME_MOB_AP) = 2; /* this copy skipped the attack's charge */
    counted_rpc();
    push_arrives(227, 0);
    CHECK(copy_settles(&go_lyra) && count_of(EV_END_TURN) == 1 && !wl3_eqw_holding(&book));
    /* with one held at that count: the copy's AP rose here, the host's push lowers it to 0, and one End Turn goes */
    guest_in_phase_at(226);
    counted_rpc();
    auto_end_turn(&go_lyra);
    counted_rpc();
    F(int, &mob_lyra, GAME_MOB_AP) = 3;
    push_arrives(228, 0);
    CHECK(copy_settles(&go_lyra) && count_of(EV_END_TURN) == 1 && !wl3_eqw_holding(&book) && handles_live == 0);
    CHECK(logged("the held Auto End Turn for net=1272 (awaiting the host's AP push for net=1272 at rpc count 227) was dropped after 0 ms: "
                 "another End Turn press for its fight replaces it"));
    frames(5, 16);
    CHECK(count_of(EV_END_TURN) == 1);
    printf("PASS combat_equip_wait push's own charge: Auto End Turn run by the AP push's lowering to 0 finds the AP answered and "
           "goes at once, in place of one held for that character\n");
}
static void without_an_answer_auto_end_turn_goes_or_is_dropped_at_the_bound(void) {
    guest_in_phase_at(226);
    counted_rpc();
    auto_end_turn(&go_lyra);
    frames(1, WL3_EQW_ANSWER_BOUND_MS - 1);
    CHECK(count_of(EV_END_TURN) == 0 && wl3_eqw_holding(&book));
    frames(1, 1);
    CHECK(count_of(EV_END_TURN) == 1 && !wl3_eqw_holding(&book) && handles_live == 0);
    CHECK(logged("combat_equip_wait: Auto End Turn for net=1272 went out at the %u ms bound, %u ms after it was pressed: no AP push came "
                 "for net=1272 at rpc count 227 (taken 226); AP 0 here, and this player is out of AP",
                 WL3_EQW_ANSWER_BOUND_MS, WL3_EQW_ANSWER_BOUND_MS) &&
          lines == 1);
    guest_in_phase_at(226);
    counted_rpc();
    auto_end_turn(&go_lyra);
    counted_rpc();
    F(int, &mob_lyra, GAME_MOB_AP) = 3;
    frames(1, WL3_EQW_ANSWER_BOUND_MS);
    CHECK(count_of(EV_END_TURN) == 0 && !wl3_eqw_holding(&book) && handles_live == 0);
    CHECK(logged("combat_equip_wait: Auto End Turn for net=1272 was dropped at the bound, with no AP push, %u ms after it was pressed "
                 "(net=1272 at rpc count 227 (taken 226)): AP 3, and this player has AP left",
                 WL3_EQW_ANSWER_BOUND_MS));
    printf("PASS combat_equip_wait bound: with no push at the count, Auto End Turn goes %u ms after it, if the player is out "
           "of AP here, and is dropped if this copy has AP\n",
           WL3_EQW_ANSWER_BOUND_MS);
}
static void a_moved_on_turn_drops_the_waiting_auto_end_turn(void) {
    const char *why[] = {"this player isn't acting in its fight's shared turn", "its fight ended", "its fight's turn switched",
                         "its character or its fight is gone"};
    for (unsigned i = 0; i < 4; ++i) {
        guest_in_phase_at(226);
        counted_rpc();
        auto_end_turn(&go_lyra);
        if (i == 0) phase_acting = 0;
        if (i == 1) F(bool, &zone_obj, GAME_ZONE_IN_COMBAT) = false;
        if (i == 2) turn_switches_to(&zone_obj, GUEST);
        if (i == 3) F(void *, &zone_obj, GAME_OBJECT_NATIVE) = NULL;
        frames(1, 16);
        CHECK(!wl3_eqw_holding(&book) && handles_live == 0 && logged("a kept End Turn was dropped after 16 ms: %s", why[i]));
        push_arrives(227, 0);
        (void)copy_settles(&go_lyra);
        frames(3, 16);
        CHECK(count_of(EV_END_TURN) == 0);
    }
    printf("PASS combat_equip_wait moved-on turn: a held Auto End Turn is dropped, not sent, when this player's part ends, "
           "its fight ends or switches turns, or its fight is gone, and a later push sends nothing\n");
}
static void a_later_auto_end_turn_awaits_the_later_count(void) {
    guest_in_phase_at(226);
    counted_rpc();
    auto_end_turn(&go_lyra);
    counted_rpc();
    auto_end_turn(&go_lyra);
    CHECK(book.kept[0].awaited.on && book.kept[0].awaited.n == 1 && book.kept[0].awaited.due[0].count == 228);
    push_arrives(227, 0);
    CHECK(!copy_settles(&go_lyra));
    frames(1, 16);
    CHECK(count_of(EV_END_TURN) == 0);
    push_arrives(228, 0);
    CHECK(copy_settles(&go_lyra));
    frames(1, 16);
    CHECK(count_of(EV_END_TURN) == 1 && !wl3_eqw_holding(&book) && handles_live == 0);
    printf("PASS combat_equip_wait later Auto End Turn: a second one for the fight adds no End Turn and moves the wait to its "
           "own count\n");
}
/* rc19's net=1508 shape on two of the player's characters: this copy charged kwon's walk to 0 while the host's kwon still
 * walks with 1 AP, and lyra's attack then runs Auto End Turn. */
static void another_characters_walk_holds_the_end_until_its_push(void) {
    for (int ap = 1; ap >= 0; --ap) {
        pushed_copy *kwon;
        guest_in_phase_at(226);
        kwon = pushes_decide(&mob_kwon, 1273, 40);
        counted_rpc_for(kwon); /* LocalPlayerPartyInput.RpcMove, rpc count 41 */
        counted_rpc();
        auto_end_turn(&go_lyra);
        CHECK(wl3_eqw_holding(&book) && book.kept[0].awaited.n == 2 && book.kept[0].awaited.due[0].net == 1272 &&
              book.kept[0].awaited.due[1].net == 1273 && book.kept[0].awaited.due[1].count == 41);
        push_arrives(227, 0);
        CHECK(copy_settles(&go_lyra));
        frames(3, 16);
        CHECK(count_of(EV_END_TURN) == 0 && wl3_eqw_holding(&book));
        push_arrives_for(kwon, 41, ap);
        CHECK(copy_of_settles(kwon, &go_kwon));
        frames(1, 16);
        CHECK(!wl3_eqw_holding(&book) && handles_live == 0);
        if (ap)
            CHECK(count_of(EV_END_TURN) == 0 &&
                  logged("combat_equip_wait: Auto End Turn for net=1272 was dropped once the host's AP push came, 64 ms after it was "
                         "pressed (net=1272 at rpc count 227 (taken 227), net=1273 at rpc count 41 (taken 41)): AP 0, and this player "
                         "has AP left"));
        else
            CHECK(count_of(EV_END_TURN) == 1 && ended_for(&go_lyra) &&
                  logged("the host's AP push came after 64 ms (net=1272 at rpc count 227 (taken 227), net=1273 at rpc count 41 (taken "
                         "41)), AP 0, and this player is out of AP"));
    }
    printf("PASS combat_equip_wait two characters: an Auto End Turn also awaits the push for the player's other character "
           "whose last push taken is older than its count; with that push's AP 1 it is dropped, with AP 0 it goes once\n");
}
static void a_later_auto_end_turn_into_an_answered_kept_press_waits(void) {
    for (int ap = 2; ap >= 0; ap -= 2) {
        guest_in_phase_at(226);
        drag_to_slot(&item_a);
        counted_rpc();
        auto_end_turn(&go_lyra);
        push_arrives(227, 0);
        CHECK(copy_settles(&go_lyra));
        frames(1, 16);
        CHECK(wl3_eqw_holding(&book) && !book.kept[0].awaited.on && count_of(EV_END_TURN) == 0);
        counted_rpc(); /* a free attack at 0 AP, rpc count 228 */
        auto_end_turn(&go_lyra);
        CHECK(book.kept[0].awaited.on && book.kept[0].awaited.due[0].count == 228);
        take_answers(&equip_lyra, "uid-rifle-7", "Weapon_Rifle");
        equip_rpc(&equip_lyra, "uid-rifle-7", "Weapon_Rifle");
        frames(2, 16);
        CHECK(count_of(EV_END_TURN) == 0 && wl3_eqw_holding(&book));
        push_arrives(228, ap);
        CHECK(copy_settles(&go_lyra));
        frames(1, 16);
        CHECK(count_of(EV_END_TURN) == (ap ? 0 : 1) && !wl3_eqw_holding(&book) && handles_live == 0);
    }
    /* answered and kept for the equip, then a push after the answer gives AP: dropped at the release */
    guest_in_phase_at(226);
    drag_to_slot(&item_a);
    counted_rpc();
    auto_end_turn(&go_lyra);
    push_arrives(227, 0);
    CHECK(copy_settles(&go_lyra));
    frames(1, 16);
    counted_rpc(); /* Mob.RpcAddActionPoints, rpc count 228 */
    push_arrives(228, 2);
    CHECK(copy_settles(&go_lyra));
    take_answers(&equip_lyra, "uid-rifle-7", "Weapon_Rifle");
    equip_rpc(&equip_lyra, "uid-rifle-7", "Weapon_Rifle");
    frames(1, 16);
    CHECK(count_of(EV_END_TURN) == 0 && !wl3_eqw_holding(&book) && handles_live == 0);
    CHECK(logged("combat_equip_wait: Auto End Turn for net=1272 was dropped at its release, 32 ms after it was pressed: AP 2, and this "
                 "player has AP left"));
    /* the same with an End Turn pressed into it: the press goes after the equip, whatever the AP */
    guest_in_phase_at(226);
    drag_to_slot(&item_a);
    counted_rpc();
    auto_end_turn(&go_lyra);
    push_arrives(227, 0);
    CHECK(copy_settles(&go_lyra));
    frames(1, 16);
    press_end_turn(&go_lyra);
    counted_rpc();
    push_arrives(228, 2);
    CHECK(copy_settles(&go_lyra));
    take_answers(&equip_lyra, "uid-rifle-7", "Weapon_Rifle");
    equip_rpc(&equip_lyra, "uid-rifle-7", "Weapon_Rifle");
    frames(1, 16);
    CHECK(end_turn_after_apply() && !wl3_eqw_holding(&book) && handles_live == 0);
    CHECK(logged("combat_equip_wait: the kept End Turn went out 32 ms after it was pressed") && !logged("this player is out of AP"));
    /* kept only for the equip, every push already taken: its release names the character */
    guest_in_phase_at(227);
    drag_to_slot(&item_a);
    auto_end_turn(&go_lyra);
    CHECK(wl3_eqw_holding(&book) && book.kept[0].automatic && !book.kept[0].awaited.on);
    counted_rpc();
    push_arrives(228, 2);
    CHECK(copy_settles(&go_lyra));
    take_answers(&equip_lyra, "uid-rifle-7", "Weapon_Rifle");
    equip_rpc(&equip_lyra, "uid-rifle-7", "Weapon_Rifle");
    frames(1, 16);
    CHECK(count_of(EV_END_TURN) == 0 && !wl3_eqw_holding(&book) && handles_live == 0);
    CHECK(logged("combat_equip_wait: Auto End Turn for net=1272 was dropped at its release, 16 ms after it was pressed: AP 2, and this "
                 "player has AP left"));
    printf("PASS combat_equip_wait answered and kept: a later Auto End Turn into a kept one whose answer came waits for its "
           "own push (AP 2: dropped, AP 0: one End Turn); AP from a push after the answer drops it at its release; an End "
           "Turn pressed into it goes after the equip with the pressed press's line; one kept only for an equip names its "
           "character when it is dropped\n");
}
static void a_handed_over_auto_end_turn_keeps_waiting(void) {
    pushed_copy *kwon;
    int slot;
    guest_in_phase_at(226);
    kwon = pushes_decide(&mob_kwon, 1273, 40);
    counted_rpc();
    auto_end_turn(&go_lyra);
    counted_rpc_for(kwon);
    auto_end_turn(&go_kwon);
    CHECK(book.kept[0].awaited.n == 2 && book.kept[0].awaited.due[0].net == 1273 && book.kept[0].awaited.due[1].net == 1272);
    F(void *, &mob_lyra, GAME_MOB_ZONE) = &zone_other;
    frames(1, 16);
    slot = wl3_eqw_kept_for(&book, (uintptr_t)&zone_obj);
    CHECK(count_of(EV_END_TURN) == 0 && slot >= 0 && book.kept[slot].automatic && book.kept[slot].awaited.on &&
          book.kept[slot].awaited.n == 1 && book.kept[slot].awaited.due[0].net == 1273);
    CHECK(logged("combat_equip_wait: a kept End Turn's character left its fight's turn after 16 ms; the later press there goes through its "
                 "own decision as Auto End Turn"));
    frames(2, 16);
    CHECK(count_of(EV_END_TURN) == 0);
    push_arrives_for(kwon, 41, 0);
    CHECK(copy_of_settles(kwon, &go_kwon));
    frames(1, 16);
    CHECK(count_of(EV_END_TURN) == 1 && ended_for(&go_kwon) && !wl3_eqw_holding(&book) && handles_live == 0);
    /* a pressed End Turn kept for an equip, with kwon's Auto End Turn merged into it */
    guest_in_phase_at(226);
    kwon = pushes_decide(&mob_kwon, 1273, 40);
    drag_to_slot(&item_a);
    press_end_turn(&go_lyra);
    counted_rpc_for(kwon);
    auto_end_turn(&go_kwon);
    CHECK(wl3_eqw_holding(&book) && !book.kept[0].automatic && !book.kept[0].awaited.on);
    F(void *, &mob_lyra, GAME_MOB_ZONE) = &zone_other;
    frames(1, 16);
    CHECK(count_of(EV_END_TURN) == 0 && logged("the later press there goes through its own decision") && !logged("as Auto End Turn"));
    take_answers(&equip_lyra, "uid-rifle-7", "Weapon_Rifle");
    equip_rpc(&equip_lyra, "uid-rifle-7", "Weapon_Rifle");
    frames(1, 16);
    CHECK(count_of(EV_END_TURN) == 1 && ended_for(&go_kwon) && !wl3_eqw_holding(&book) && handles_live == 0);
    printf("PASS combat_equip_wait hand-over: when the held Auto End Turn's character leaves the fight, the later Auto End "
           "Turn for it is handed over and still waits for its own push, then goes once; a pressed End Turn with an Auto End "
           "Turn merged into it is handed over as a pressed one and goes after the equip without that push\n");
}
/* No shared phase here: an Auto End Turn kept for an equip is a pressed one, and goes whatever the AP. */
static void outside_a_running_part_an_auto_end_turn_is_kept_as_a_press(void) {
    reset();
    pushes_decide(&mob_lyra, 1272, 226);
    counted_rpc();
    drag_to_slot(&item_a);
    auto_end_turn(&go_lyra);
    CHECK(wl3_eqw_holding(&book) && !book.kept[0].automatic && !book.kept[0].awaited.on);
    F(int, &mob_lyra, GAME_MOB_AP) = 2;
    take_answers(&equip_lyra, "uid-rifle-7", "Weapon_Rifle");
    equip_rpc(&equip_lyra, "uid-rifle-7", "Weapon_Rifle");
    frames(1, 16);
    CHECK(end_turn_after_apply() && !wl3_eqw_holding(&book) && handles_live == 0 && !logged("this player has AP left"));
    printf("PASS combat_equip_wait outside a running part: a guest's Auto End Turn kept for an equip is kept as a pressed End "
           "Turn and goes after the equip with AP 2\n");
}
static void an_unreadable_party_drops_the_end_with_its_own_line(void) {
    guest_in_phase_at(226);
    counted_rpc();
    no_game = true;
    auto_end_turn(&go_lyra);
    CHECK(wl3_eqw_holding(&book) && book.kept[0].awaited.n == 1 && book.kept[0].awaited.due[0].net == 1272);
    frames(1, 16);
    push_arrives(227, 0);
    CHECK(copy_settles(&go_lyra));
    frames(1, 16);
    CHECK(count_of(EV_END_TURN) == 0 && !wl3_eqw_holding(&book) && handles_live == 0);
    CHECK(logged("combat_equip_wait: Auto End Turn for net=1272 was dropped once the host's AP push came, 32 ms after it was pressed: this "
                 "player's characters couldn't be read (Game.instance or Game.localParty), so whether they have AP is unknown"));
    printf("PASS combat_equip_wait unreadable party: with no Game instance the requester alone is awaited, and once its push "
           "comes the end is dropped with its own line\n");
}
static void the_answer_at_the_count_with_ap_drops_the_end(void) {
    guest_in_phase_at(226);
    counted_rpc();
    auto_end_turn(&go_lyra);
    push_arrives(227, 2);
    CHECK(copy_settles(&go_lyra));
    frames(1, 16);
    CHECK(count_of(EV_END_TURN) == 0 && !wl3_eqw_holding(&book) && handles_live == 0);
    CHECK(logged("combat_equip_wait: Auto End Turn for net=1272 was dropped once the host's AP push came, 16 ms after it was pressed "
                 "(net=1272 at rpc count 227 (taken 227)): AP 2, and this player has AP left"));
    printf("PASS combat_equip_wait answer with AP: the push at exactly the awaited count raising AP to 2 drops the end\n");
}
static void an_answered_auto_end_turn_waits_for_actions_only_after_an_equip(void) {
    guest_in_phase_at(226);
    counted_rpc();
    auto_end_turn(&go_lyra);
    set_acting(&mob_kwon, true);
    push_arrives(227, 0);
    CHECK(copy_settles(&go_lyra));
    frames(1, 16);
    CHECK(count_of(EV_END_TURN) == 1 && !wl3_eqw_holding(&book) && handles_live == 0 && !logged("the equips have applied"));
    for (int late = 0; late < 2; ++late) {
        guest_in_phase_at(226);
        if (!late) drag_to_slot(&item_a);
        counted_rpc();
        auto_end_turn(&go_lyra);
        set_acting(&mob_kwon, true);
        if (late) {
            drag_to_slot(&item_a);
            push_arrives(227, 0);
            CHECK(copy_settles(&go_lyra));
            frames(1, 16);
        }
        take_answers(&equip_lyra, "uid-rifle-7", "Weapon_Rifle");
        equip_rpc(&equip_lyra, "uid-rifle-7", "Weapon_Rifle");
        if (!late) {
            push_arrives(227, 0);
            CHECK(copy_settles(&go_lyra));
        }
        frames(1, 16);
        CHECK(count_of(EV_END_TURN) == 0 && logged("the equips have applied; the kept End Turn waits for its fight's actions to finish"));
        set_acting(&mob_kwon, false);
        frames(1, 16);
        CHECK(end_turn_after_apply() && !wl3_eqw_holding(&book) && handles_live == 0);
    }
    printf("PASS combat_equip_wait actions: an answered Auto End Turn goes while another of the player's characters acts, as "
           "the base game's does; after an equip in flight, at its hold or later, it waits for the fight's actions\n");
}
static void every_character_of_the_player_decides(void) {
    struct { int ap; bool free_attack; unsigned char state; int hp; bool in_combat, live_zone, drops; } kwon[] = {
        {4, false, 0, 30, true, true, true}, {0, true, 0, 30, true, true, true}, {4, false, 1, 30, true, true, false},
        {4, false, 0, 0, true, true, false}, {4, false, 0, 30, false, true, false}, {4, false, 0, 30, true, false, false},
    };
    for (unsigned i = 0; i < WL3_COUNT(kwon); ++i) {
        guest_in_phase_at(226);
        F(void *, &mob_kwon, GAME_MOB_ZONE) = &zone_other;
        F(int, &mob_kwon, GAME_MOB_AP) = kwon[i].ap;
        F(bool, &mob_kwon, GAME_PC_NEXT_ATTACK_FREE) = kwon[i].free_attack;
        F(unsigned char, &mob_kwon, GAME_MOB_STATE) = kwon[i].state;
        F(int, &mob_kwon, GAME_TARGETABLE_HP) = kwon[i].hp;
        F(bool, &mob_kwon, GAME_MOB_IN_COMBAT) = kwon[i].in_combat;
        if (!kwon[i].live_zone) F(void *, &zone_other, GAME_OBJECT_NATIVE) = NULL;
        counted_rpc();
        auto_end_turn(&go_lyra);
        push_arrives(227, 0);
        CHECK(copy_settles(&go_lyra));
        frames(1, 16);
        CHECK(count_of(EV_END_TURN) == (kwon[i].drops ? 0 : 1) && !wl3_eqw_holding(&book) && handles_live == 0);
        CHECK(logged(kwon[i].drops ? "16 ms after it was pressed (net=1272 at rpc count 227 (taken 227)): AP 0, and this player has AP left"
                                   : "(net=1272 at rpc count 227 (taken 227)), AP 0, and this player is out of AP"));
    }
    printf("PASS combat_equip_wait out of AP: the answer is judged as Auto End Turn's own test judges, on every character of "
           "the player: one in combat, standing, with HP and with AP or a free attack keeps the turn going\n");
}
static void routine_answers_leave_the_capped_lines(void) {
    bool settled = true;
    guest_in_phase_at(226);
    for (unsigned i = 0; i < WL3_EQW_LOG_LIMIT + 5; ++i) {
        counted_rpc();
        auto_end_turn(&go_lyra);
        push_arrives(copies[0].r.count, 0);
        settled = copy_settles(&go_lyra) && settled;
        frames(1, 16);
    }
    CHECK(settled && lines == 0 && !wl3_eqw_holding(&book) && handles_live == 0 &&
          logged("routine Auto End Turn lines were dropped by their rate limit"));
    counted_rpc();
    auto_end_turn(&go_lyra);
    frames(1, WL3_EQW_ANSWER_BOUND_MS);
    CHECK(lines == 1 && logged("went out at the %u ms bound", WL3_EQW_ANSWER_BOUND_MS));
    printf("PASS combat_equip_wait routine lines: %u answered Auto End Turns write on their own rate limit and leave the capped "
           "log to the outcomes\n",
           WL3_EQW_LOG_LIMIT + 5);
}
static void a_waiting_auto_end_turn_makes_no_managed_call_each_frame(void) {
    pushed_copy *kwon;
    guest_in_phase_at(226);
    kwon = pushes_decide(&mob_kwon, 1273, 40);
    counted_rpc_for(kwon);
    counted_rpc();
    auto_end_turn(&go_lyra);
    managed_calls = faction_reads = 0;
    frames(40, 16);
    CHECK(managed_calls == 0 && faction_reads == 0 && count_of(EV_END_TURN) == 0);
    push_arrives(227, 0);
    CHECK(copy_settles(&go_lyra));
    push_arrives_for(kwon, 41, 0);
    CHECK(copy_of_settles(kwon, &go_kwon));
    frames(1, 16);
    CHECK(managed_calls == 1 && count_of(EV_END_TURN) == 1);
    printf("PASS combat_equip_wait Auto End Turn frames: while it waits for two characters' pushes each frame makes no "
           "managed call; the one managed call is the release\n");
}

/* The hooked methods, by the names re/allmethods.tsv gives them. */
static const struct { uint32_t rva; const char *method; } hooked[] = {
    {WL3_EQW_TAKE_ITEM_RVA, "InXile.Inventory.Inventory$$AsyncTake"},
    {WL3_EQW_TAKE_INSTANCE_RVA, "InXile.Inventory.Inventory$$AsyncTake"},
    {WL3_EQW_TAKE_TEMPLATE_RVA, "InXile.Inventory.Inventory$$AsyncTake"},
    {WL3_EQW_TAKE_COUNT_RVA, "InXile.Inventory.Inventory$$AsyncTake"},
    {WL3_EQW_EQUIP_RVA, "Equipment$$Equip"},
    {WL3_EQW_ADD_ITEM_RVA, "Equipment$$RpcAddItem"},
    {WL3_EQW_TRADE_DONE_RVA, "InXile.UI.WL3.MerchantWindow.<>c__DisplayClass82_0$$<Trade>b__0"},
    {WL3_EQW_TICK_RVA, "UnityEngine.Networking.NetworkCallbacks$$LateUpdate"},
};
/* ---- load time ------------------------------------------------------------------------------------------------ */
static void test_post(void) {
    reset();
    gate = NULL;
    switch_observer = NULL;
    CHECK(post() == 1 && gate == keep_end_call && switch_observer == note_turn_switch && end_call_m == END_CALL_M &&
          name_m == NAME_M && game_field == GAME_INSTANCE && strstr(output, "combat_equip_wait ready"));
    item_data_name = 0;
    item_data_uid = 0x18;
    gate = NULL;
    CHECK(post() == 1 && gate == keep_end_call);
    item_data_uid = 0x20;
    gate = NULL;
    switch_observer = NULL;
    output[0] = 0;
    CHECK(post() == 0 && gate == NULL && !switch_observer && strstr(output, "post_init FAIL") &&
          strstr(output, "ItemData.uid not where expected"));
    item_data_name = 0x10;
    item_data_uid = 0x28;
    no_end_call = true;
    CHECK(post() == 0 && gate == NULL);
    no_end_call = false;
    no_get_name = true;
    CHECK(post() == 0 && gate == NULL);
    no_get_name = false;
    no_game_field = true;
    output[0] = 0;
    CHECK(post() == 0 && gate == NULL && strstr(output, "Game.instance not found"));
    no_game_field = false;
    no_party_layout = true;
    output[0] = 0;
    CHECK(post() == 0 && gate == NULL && strstr(output, "Game.localParty not a List"));
    no_party_layout = false;
    CHECK(combat_equip_wait.flags == 0 && combat_equip_wait.hook_count == WL3_COUNT(hooked) && combat_equip_wait.patch_count == 2);
    for (size_t i = 0; i < WL3_COUNT(hooks); ++i) CHECK(hooks[i].site.rva == hooked[i].rva);
    {
        const wl3_offset_check expected[] = {{"UnityEngine", "Object", "m_CachedPtr", GAME_OBJECT_NATIVE},
                                             {"", "Targetable", "hp", GAME_TARGETABLE_HP},
                                             {"", "Mob", "inCombat", GAME_MOB_IN_COMBAT},
                                             {"", "Mob", "combatZone", GAME_MOB_ZONE},
                                             {"", "Mob", "<mobState>k__BackingField", GAME_MOB_STATE},
                                             {"", "Mob", "actionPoints", GAME_MOB_AP},
                                             {"", "Mob", "combatActionState", GAME_MOB_ACTION_STATE},
                                             {"", "Mob", "faction", GAME_MOB_FACTION},
                                             {"", "Pc", "nextAttackFree", GAME_PC_NEXT_ATTACK_FREE},
                                             {"", "CombatZone", "inCombat", GAME_ZONE_IN_COMBAT},
                                             {"", "CombatZone", "currentFaction", GAME_ZONE_CURRENT},
                                             {"", "Equipment", "mob", GAME_EQUIPMENT_MOB},
                                             {"", "Game", "localParty", GAME_LOCAL_PARTY},
                                             {"InXile.Inventory", "InventoryItem", "instance", GAME_ITEM_INSTANCE},
                                             {"", "ItemInstance", "uid", GAME_ITEM_UID},
                                             {"System", "Delegate", "method_ptr", GAME_DELEGATE_METHOD_PTR},
                                             {"System", "Delegate", "m_target", GAME_DELEGATE_TARGET},
                                             {"", "Equipment.<>c__DisplayClass193_0", "<>4__this", GAME_REFILL_EQUIPMENT},
                                             {"InXile.UI.WL3", "MerchantWindow.<>c__DisplayClass82_0", "inventoryItem", GAME_TRADE_CLOSURE_ITEM}};
        size_t count = WL3_COUNT(offsets);
        CHECK(count == WL3_COUNT(expected));
        for (size_t i = 0; i < count && i < WL3_COUNT(expected); ++i)
            CHECK(!strcmp(offsets[i].namespaze, expected[i].namespaze) && !strcmp(offsets[i].klass, expected[i].klass) &&
                  !strcmp(offsets[i].field, expected[i].field) && offsets[i].expected == expected[i].expected);
    }
    CHECK(combat_equip_wait.dependency_count == 2 && !strcmp(deps[0], "ui_api") && !strcmp(deps[1], "combat_turnlog"));
    for (size_t i = 0; i < WL3_COUNT(patches); ++i) CHECK(patches[i].kind == WL3_CALL && patches[i].length == 5);
    CHECK(patches[0].callee == (void *)drop_trade && patches[1].callee == (void *)trade_transfer);
    printf("PASS combat_equip_wait post-init: CallCmdEndCombatTurn, Object.get_name, ItemData's uid (boxed or not), "
           "Game.instance and Game.localParty must resolve, and only then are the gate and the turn switch observer set; "
           "flags 0 (every player count), "
           "%zu hooks, two call redirects, ui_api and combat_turnlog\n", WL3_COUNT(hooked));
}

/* ---- the image ------------------------------------------------------------------------------------------------ */
static int read_image(FILE *f, uint32_t rva, unsigned char *out, size_t n) {
    unsigned char header[4096];
    uint32_t pe, count, optional, i;
    if (_fseeki64(f, 0, SEEK_SET) || fread(header, 1, sizeof(header), f) != sizeof(header)) return 0;
    pe = *(uint32_t *)(header + 0x3c);
    count = *(uint16_t *)(header + pe + 6);
    optional = *(uint16_t *)(header + pe + 20);
    for (i = 0; i < count; i++) {
        unsigned char *s = header + pe + 24 + optional + 40 * i;
        uint32_t vsize = *(uint32_t *)(s + 8), va = *(uint32_t *)(s + 12), raw = *(uint32_t *)(s + 20);
        if (rva >= va && rva + n <= va + vsize) return !_fseeki64(f, (long long)raw + (rva - va), SEEK_SET) && fread(out, 1, n, f) == n;
    }
    return 0;
}
static bool image_has(FILE *f, uint32_t rva, const unsigned char *bytes, size_t n) {
    unsigned char got[128];
    return n <= sizeof(got) && read_image(f, rva, got, n) && !memcmp(got, bytes, n);
}
static uint32_t rel32_target(uint32_t at, const unsigned char *bytes, size_t opcode) {
    int32_t rel;
    memcpy(&rel, bytes + opcode + 1, 4);
    return at + (uint32_t)opcode + 5u + (uint32_t)rel;
}
static uint32_t u32_at(const unsigned char *bytes, size_t at) {
    uint32_t v;
    memcpy(&v, bytes + at, 4);
    return v;
}
/* <Trade>b__0: movzx edi,dl (success); ... test dil,dil; je to the other-player message; and, for success, the
 * closure's inventoryItem: mov rdx,[rbx+20h]. */
static const unsigned char trade_done_success[] = {0x0f, 0xb6, 0xfa, 0x48, 0x8b, 0xd9};
static const unsigned char trade_done_branch[] = {0x40, 0x84, 0xff, 0x74, 0x79};
static const unsigned char trade_done_item[] = {0x48, 0x8b, 0x53, 0x20};
/* <OnItemDroppedOnEquipmentSlot>b__0 hands b__1 to IInventory slot 12, AsyncTake(InventoryItem, Action<InventoryItem>):
 * mov r8,[rip+...] (b__1's usage) ... mov r8d,0Ch. */
static const unsigned char b0_slot[] = {0x41, 0xb8, 0x0c, 0x00, 0x00, 0x00};
/* Trade's closure: mov r15d,[rdi+28h] (count); mov r14,[rdi+20h] (inventoryItem, Transfer's item). */
static const unsigned char trade_closure_reads[] = {0x44, 0x8b, 0x7f, 0x28, 0x4c, 0x8b, 0x77, 0x20};
/* LocalPcsHavePendingCombatActionsInZone: mov rdi,[rbx+88h] (combatZone); cmp dword [rbx+120h],3 (DoingAction). */
static const unsigned char hud_wait_zone[] = {0x48, 0x8b, 0xbb, 0x88, 0x00, 0x00, 0x00};
static const unsigned char hud_wait_state[] = {0x83, 0xbb, 0x20, 0x01, 0x00, 0x00, 0x03};
/* Mob.get_isInCombat: cmp byte [rbx+84h],0. */
static const unsigned char in_combat_read[] = {0x80, 0xbb, 0x84, 0x00, 0x00, 0x00, 0x00};
/* CombatZone.IsLocalPlayersTurn: mov ecx,[rbx+0B4h] (currentFaction); cmp [rax+110h],ecx (the manager's faction). */
static const unsigned char local_turn_test[] = {0x8b, 0x8b, 0xb4, 0x00, 0x00, 0x00, 0x39, 0x88, 0x10, 0x01, 0x00, 0x00};
/* The refill's completion: mov rax,[rcx+10h] (the closure's Equipment). */
static const unsigned char refill_equipment_read[] = {0x48, 0x8b, 0x41, 0x10};
/* Pc.AreAllLocalCharactersOutOfAP's test of each local character, 0x7E93BB: cmp [rax+38h],0 (hp); jle next; cmp
 * [rax+110h],0 (actionPoints); jg in-combat test; cmp byte [rax+454h],0 (nextAttackFree); je next; xor edx,edx; mov rcx,rbx;
 * call Mob.get_isInCombat; test al,al; je next; cmp byte [rbx+10Ch],0 (mobState); je "not out of AP". */
static const unsigned char out_of_ap_test[] = {0x83, 0x78, 0x38, 0x00, 0x7e, 0x2d, 0x83, 0xb8, 0x10, 0x01, 0x00, 0x00, 0x00, 0x7f, 0x09, 0x80,
                                               0xb8, 0x54, 0x04, 0x00, 0x00, 0x00, 0x74, 0x1b, 0x33, 0xd2, 0x48, 0x8b, 0xcb, 0xe8, 0x53, 0xdb,
                                               0x04, 0x00, 0x84, 0xc0, 0x74, 0x0d, 0x80, 0xbb, 0x0c, 0x01, 0x00, 0x00, 0x00, 0x0f, 0x84};
static const struct { uint32_t at; unsigned char opcode; uint32_t target; const char *what; } branches[] = {
    {0xCA3A39u, 0xE9, 0xCC59C0u, "the purchase's completion jumps to Equip(ItemInstance)"},
    {0xCC5A33u, 0xE8, WL3_EQW_EQUIP_RVA, "Equip(ItemInstance) calls Equip(ItemData, int, bool)"},
    {0xCC5961u, 0xE8, 0xC1E6B0u, "whose client calls CallCmdEquipmentEquip"},
    {0xCC599Au, 0xE8, 0xCC1580u, "and whose server calls CallRpcAddItem"},
    {0xCC91DCu, 0xE8, WL3_EQW_ADD_ITEM_RVA, "RpcAddItem's invoker calls the hooked body"},
    {0xC1DFE2u, 0xE9, 0xC328B0u, "CallCmdEndCombatTurn's server branch tail-jumps into CmdEndCombatTurn"},
    {0xCD3B31u, 0xE8, WL3_EQW_TAKE_COUNT_RVA, "TryRefillConsumable takes with AsyncTake(ItemTemplate, int)"},
    {0xD64CBBu, 0xE9, 0xCCF220u, "the refill's completion jumps to OnConsumableRemovedFromInventory"},
    {0xCCF2EDu, 0xE8, WL3_EQW_EQUIP_RVA, "which calls Equip(ItemData, int, bool)"},
    {0x1D61123u, 0xE9, 0x20D9420u, "NetworkCallbacks.LateUpdate tail-jumps into UNetStaticUpdate"},
    {0x20D945Fu, 0xE8, 0x1F7DE80u, "which calls NetworkServer.Update"},
    {0x20D9484u, 0xE8, 0x1D665E0u, "and then NetworkClient.UpdateClients"},
    {0x7EC5DDu, 0xE8, 0x7E92D0u, "Pc.CheckForAutoSwitchOrEndTurn asks Pc.AreAllLocalCharactersOutOfAP"},
    {0x7EC8AFu, 0xE8, WL3_EQW_END_CALL_RVA, "and calls CallCmdEndCombatTurn for Auto End Turn at Zero AP"},
    {0x7E93D8u, 0xE8, 0x836F30u, "AreAllLocalCharactersOutOfAP's in-combat test is Mob.get_isInCombat"},
};
static void test_sites(const char *path) {
    FILE *f = NULL;
    unsigned char got[8];
    if (!path) { printf("SKIP combat_equip_wait site: no GameAssembly.dll given\n"); return; }
    if (fopen_s(&f, path, "rb") || !f) { printf("FAIL combat_equip_wait: cannot open %s\n", path); ++errors; return; }
    for (size_t i = 0; i < WL3_COUNT(hooks); ++i)
        CHECK(!hooks[i].site.mask && image_has(f, hooks[i].site.rva, hooks[i].site.expected, hooks[i].site.length) &&
              hooks[i].stolen <= hooks[i].site.length);
    CHECK(hooks[7].site.fixup_count == 1 && hooks[7].site.fixups[0].offset == 6 && hooks[7].site.fixups[0].end == 11 && hooks[7].stolen == 11);
    for (size_t i = 0; i < WL3_COUNT(patches); ++i) {
        const wl3_patch *p = &patches[i];
        CHECK(image_has(f, p->site.rva, p->site.expected, p->site.length) && p->site.expected[p->offset] == 0xE8 &&
              p->site.fixup_count == 1 && p->site.fixups[0].offset == p->offset + 1 && p->site.fixups[0].end == p->offset + 5);
    }
    CHECK(patches[0].site.rva + patches[0].offset == WL3_EQW_DROP_TRADE_CALL &&
          rel32_target(patches[0].site.rva, patches[0].site.expected, patches[0].offset) == WL3_EQW_TRADE_RVA);
    CHECK(patches[1].site.rva + patches[1].offset == WL3_EQW_TRADE_TRANSFER_CALL &&
          rel32_target(patches[1].site.rva, patches[1].site.expected, patches[1].offset) == WL3_EQW_TRANSFER_RVA);
    /* the drop's Trade gets the dropped item in rdx (mov rdx,rbp), Trade's Transfer gets it in r9 (mov r9,r14, the
     * closure's inventoryItem) */
    CHECK(patches[0].site.expected[20] == 0x48 && patches[0].site.expected[21] == 0x8b && patches[0].site.expected[22] == 0xd5);
    CHECK(patches[1].site.expected[2] == 0x4d && patches[1].site.expected[3] == 0x8b && patches[1].site.expected[4] == 0xce);
    CHECK(image_has(f, 0xA63464u, trade_closure_reads, sizeof(trade_closure_reads)) && trade_closure_reads[7] == GAME_TRADE_CLOSURE_ITEM);
    CHECK(image_has(f, 0xCA3761u, trade_done_success, sizeof(trade_done_success)) &&
          image_has(f, 0xCA377Bu, trade_done_branch, sizeof(trade_done_branch)) && 0xCA377Bu + 5u + 0x79u == 0xCA37F9u &&
          image_has(f, 0xCA37CCu, trade_done_item, sizeof(trade_done_item)) && trade_done_item[3] == GAME_TRADE_CLOSURE_ITEM);
    CHECK(image_has(f, 0xCA3957u, b0_slot, sizeof(b0_slot)));
    CHECK(image_has(f, 0xB7F692u, hud_wait_zone, sizeof(hud_wait_zone)) && u32_at(hud_wait_zone, 3) == GAME_MOB_ZONE);
    CHECK(image_has(f, 0xB7F6CDu, hud_wait_state, sizeof(hud_wait_state)) && u32_at(hud_wait_state, 2) == GAME_MOB_ACTION_STATE &&
          hud_wait_state[6] == DOING_ACTION && hud_wait_state[6] == ACTION_DOING);
    CHECK(image_has(f, 0x836F54u, in_combat_read, sizeof(in_combat_read)) && u32_at(in_combat_read, 2) == GAME_MOB_IN_COMBAT);
    CHECK(image_has(f, 0x10B868Eu, local_turn_test, sizeof(local_turn_test)) && u32_at(local_turn_test, 2) == GAME_ZONE_CURRENT);
    CHECK(image_has(f, 0xD64CA4u, refill_equipment_read, sizeof(refill_equipment_read)) && refill_equipment_read[3] == GAME_REFILL_EQUIPMENT);
    CHECK(image_has(f, 0x7E93BBu, out_of_ap_test, sizeof(out_of_ap_test)) && out_of_ap_test[2] == GAME_TARGETABLE_HP &&
          u32_at(out_of_ap_test, 8) == GAME_MOB_AP && u32_at(out_of_ap_test, 17) == GAME_PC_NEXT_ATTACK_FREE &&
          u32_at(out_of_ap_test, 40) == GAME_MOB_STATE && 0x7E93D8u - 0x7E93BBu == 29u && WL3_TURNLOG_RET_AUTO == 0x7EC8AFu + 5u);
    for (size_t i = 0; i < WL3_COUNT(branches); ++i) {
        bool ok = read_image(f, branches[i].at, got, 5) && got[0] == branches[i].opcode && rel32_target(branches[i].at, got, 0) == branches[i].target;
        ++checks;
        if (!ok) { printf("FAIL combat_equip_wait site: %s (0x%X)\n", branches[i].what, branches[i].at); ++errors; }
    }
    fclose(f);
    printf("PASS combat_equip_wait site: the %zu entry windows and both call windows match the image; the drop's call goes "
           "to Trade with the dropped item and Trade's to Transfer with it; <Trade>b__0 branches on success and reads the "
           "closure's item at +0x%X; the purchase's take is IInventory slot 12; the field reads match the HUD End Turn's "
           "wait, Mob.get_isInCombat, IsLocalPlayersTurn, the refill's completion and Auto End Turn's out-of-AP test; and %zu "
           "calls hold: ",
           WL3_COUNT(hooks), TRADE_CLOSURE_ITEM, WL3_COUNT(branches));
    for (size_t i = 0; i < WL3_COUNT(branches); ++i) printf("%s%s", i ? "; " : "", branches[i].what);
    printf("\n");
}

/* The completion table and the sites for verify_equip_wait_sites.py. */
static void print_json(void) {
    printf("{\"completions\":[");
    for (size_t i = 0; i < wl3_eqw_completion_count; ++i)
        printf("%s{\"rva\":%u,\"method\":\"%s\"}", i ? "," : "", wl3_eqw_completions[i].rva, wl3_eqw_completions[i].method);
    printf("],\"equip\":%u,\"hooks\":[", WL3_EQW_EQUIP_RVA);
    for (size_t i = 0; i < WL3_COUNT(hooked); ++i) printf("%s{\"rva\":%u,\"method\":\"%s\"}", i ? "," : "", hooked[i].rva, hooked[i].method);
    printf("],\"calls\":[{\"rva\":%u,\"target\":%u},{\"rva\":%u,\"target\":%u}]}\n", WL3_EQW_DROP_TRADE_CALL, WL3_EQW_TRADE_RVA,
           WL3_EQW_TRADE_TRANSFER_CALL, WL3_EQW_TRANSFER_RVA);
}

int main(int argc, char **argv) {
    const char *dll = NULL;
    setvbuf(stdout, NULL, _IONBF, 0);
    for (int i = 1; i < argc; ++i) {
        if (!strcmp(argv[i], "--json")) { print_json(); return 0; }
        dll = argv[i];
    }
    test_rules();
    a_guest_equip_from_the_inventory_lands_before_its_end_turn();
    the_press_goes_out_in_the_frame_its_equip_applied();
    control_end_turn_goes_first();
    a_purchase_onto_the_doll_lands_before_its_end_turn();
    a_failed_purchase_holds_nothing();
    other_trades_and_takes_hold_nothing();
    every_take_overload_and_key();
    someone_elses_equip_ends_nothing();
    the_hosts_refill_of_its_own_character();
    the_bound_counts_each_step();
    presses_for_two_fights_each_wait();
    the_release_waits_for_the_fights_actions();
    a_press_with_nothing_in_flight_or_outside_a_fight();
    a_turn_that_moved_on_drops_the_press();
    a_later_turn_of_the_same_player_gets_no_kept_press();
    the_press_keeps_its_turn_until_its_fight_switches();
    failures_of_the_shell_send_at_once_or_say_so();
    the_off_path_reads_nothing();
    a_kept_press_makes_no_managed_call_each_frame();
    two_takes_of_one_consumable_are_followed_apart();
    a_press_kept_inside_the_release_call();
    the_kept_line_names_a_chain_in_flight();
    a_repeat_press_is_handed_over();
    the_lines_are_capped();
    test_answer_rules();
    the_kills_ap_arrives_after_auto_end_turn();
    with_no_ap_for_the_kill_one_end_goes();
    the_host_and_single_player_and_other_guests_are_unchanged();
    an_end_turn_press_while_auto_end_turn_waits_goes_at_once();
    the_pushs_own_lowering_ends_the_turn_once();
    without_an_answer_auto_end_turn_goes_or_is_dropped_at_the_bound();
    a_moved_on_turn_drops_the_waiting_auto_end_turn();
    a_later_auto_end_turn_awaits_the_later_count();
    another_characters_walk_holds_the_end_until_its_push();
    a_later_auto_end_turn_into_an_answered_kept_press_waits();
    a_handed_over_auto_end_turn_keeps_waiting();
    outside_a_running_part_an_auto_end_turn_is_kept_as_a_press();
    an_unreadable_party_drops_the_end_with_its_own_line();
    the_answer_at_the_count_with_ap_drops_the_end();
    an_answered_auto_end_turn_waits_for_actions_only_after_an_equip();
    every_character_of_the_player_decides();
    routine_answers_leave_the_capped_lines();
    a_waiting_auto_end_turn_makes_no_managed_call_each_frame();
    test_post();
    test_sites(dll);
    if (errors) { printf("combat_equip_wait tests: %d failures of %d checks\n", errors, checks); return 1; }
    printf("PASS combat_equip_wait: %d checks\n", checks);
    return 0;
}

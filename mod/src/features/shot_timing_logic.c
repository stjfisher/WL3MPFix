#include "shot_timing_logic.h"
#include "anim_crouch_api.h"
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

wl3_shot_outcome wl3_shot_after_activate(bool complete) { return complete ? WL3_SHOT_MATCHED_AT_START : WL3_SHOT_OPEN; }
wl3_shot_outcome wl3_shot_after_check(bool complete_before, bool complete_after, bool delay_exiting_after) {
    if (complete_before || !complete_after) return WL3_SHOT_OPEN;
    return delay_exiting_after ? WL3_SHOT_MATCHED : WL3_SHOT_TIMED_OUT;
}

const char *wl3_shot_cover_kind_name(wl3_shot_cover_kind kind) {
    switch (kind) {
    case WL3_SHOT_ENTER_COVER_READY: return "EnterCoverReady";
    case WL3_SHOT_EXIT_COVER_READY: return "ExitCoverReady";
    }
    return "?";
}
const char *wl3_shot_outcome_name(wl3_shot_outcome outcome) {
    switch (outcome) {
    case WL3_SHOT_OPEN: return "open";
    case WL3_SHOT_MATCHED_AT_START: return "matched-at-start";
    case WL3_SHOT_MATCHED: return "matched";
    case WL3_SHOT_TIMED_OUT: return "timed-out";
    }
    return "?";
}
const char *wl3_shot_aim_state_name(int state) {
    static const char *const names[] = {"None", "LowCover", "HighRight", "HighLeft", "HighBack"};
    return state >= 0 && state < (int)(sizeof(names) / sizeof(names[0])) ? names[state] : NULL;
}
const char *wl3_shot_cover_name(int type) {
    static const char *const names[] = {"Short", "Tall", "Stealth", "Destroyed", "None"};
    return type >= 0 && type < (int)(sizeof(names) / sizeof(names[0])) ? names[type] : NULL;
}
const char *wl3_shot_cull_name(int mode) {
    static const char *const names[] = {"AlwaysAnimate", "CullUpdateTransforms", "CullCompletely"};
    return mode >= 0 && mode < (int)(sizeof(names) / sizeof(names[0])) ? names[mode] : NULL;
}
const char *wl3_shot_action_state_name(int state) {
    static const char *const names[] = {"NotStarted", "Started", "Thinking", "DoingAction", "Finished"};
    return state >= 0 && state < (int)(sizeof(names) / sizeof(names[0])) ? names[state] : NULL;
}
const char *wl3_shot_param_name(wl3_shot_param param) {
    switch (param) {
    case WL3_SHOT_PARAM_COVER_READY: return "coverReady";
    case WL3_SHOT_PARAM_COVER_BACK_READY: return "coverBackReady";
    case WL3_SHOT_PARAM_HIGH_COVER: return "highCover";
    case WL3_SHOT_PARAM_CROUCH: return "crouch";
    case WL3_SHOT_PARAM_COMBAT_CROUCH: return "combatCrouch";
    case WL3_SHOT_PARAM_RELOAD: return "reload";
    case WL3_SHOT_PARAMS: break;
    }
    return "?";
}

/* ---- the animator probe ---- */
void wl3_shot_anim_unread(wl3_shot_anim *a) {
    memset(a, 0, sizeof(*a));
    a->layer_count = -1;
    for (unsigned p = 0; p < WL3_SHOT_PARAMS; ++p) a->param[p] = -1;
    a->code_high_cover = a->code_crouch = a->code_is_crouched = -1;
}
static unsigned layers_read(const wl3_shot_anim *a) {
    return a->layer_count <= 0 ? 0 : (unsigned)a->layer_count < WL3_SHOT_LAYERS ? (unsigned)a->layer_count : WL3_SHOT_LAYERS;
}
wl3_shot_frozen wl3_shot_frozen_of(const wl3_shot_anim *start, const wl3_shot_anim *end, bool waited) {
    unsigned n;
    bool unknown = false;
    if (!waited || !start || !end || start->layer_count < 0 || end->layer_count < 0) return WL3_SHOT_FROZEN_UNKNOWN;
    if (start->layer_count != end->layer_count) return WL3_SHOT_FROZEN_NO;
    if ((n = layers_read(start)) == 0) return WL3_SHOT_FROZEN_UNKNOWN;
    for (unsigned i = 0; i < n; ++i) {
        const wl3_shot_layer *s = &start->layer[i], *e = &end->layer[i];
        if (!s->known || !e->known) unknown = true;
        else if (s->short_name_hash != e->short_name_hash || s->normalized_time != e->normalized_time) return WL3_SHOT_FROZEN_NO;
    }
    return unknown ? WL3_SHOT_FROZEN_UNKNOWN : WL3_SHOT_FROZEN_YES;
}

/* ---- cover-ready starts ---- */
static wl3_shot_cover_start *cover_of(wl3_shot_covers *t, uintptr_t action) {
    for (unsigned i = 0; i < WL3_SHOT_COVERS; ++i)
        if (t->s[i].action == action) return &t->s[i];
    return NULL;
}
void wl3_shot_cover_forget_mob(wl3_shot_covers *t, uintptr_t mob) {
    if (!mob) return;
    for (unsigned i = 0; i < WL3_SHOT_COVERS; ++i)
        if (t->s[i].action && t->s[i].mob == mob) memset(&t->s[i], 0, sizeof(t->s[i]));
}
void wl3_shot_cover_began(wl3_shot_covers *t, const wl3_shot_cover_start *start) {
    wl3_shot_cover_start *s;
    if (!start || !start->action) return;
    for (unsigned i = 0; i < WL3_SHOT_COVERS; ++i)
        if (t->s[i].action && t->s[i].action != start->action && start->mob && t->s[i].mob == start->mob) memset(&t->s[i], 0, sizeof(t->s[i]));
    if ((s = cover_of(t, start->action)) == NULL && (s = cover_of(t, 0)) == NULL) {
        s = &t->s[t->next];
        t->next = (t->next + 1) % WL3_SHOT_COVERS;
    }
    *s = *start;
}
bool wl3_shot_cover_entered(wl3_shot_covers *t, uintptr_t mob, uint64_t now_ms, uint64_t *began_ms) {
    for (unsigned i = 0; mob && i < WL3_SHOT_COVERS; ++i) {
        wl3_shot_cover_start *s = &t->s[i];
        if (!s->action || s->mob != mob || now_ms - s->began_ms > WL3_SHOT_STEP_OPEN_MS) continue;
        ++s->enters;
        if (began_ms) *began_ms = s->began_ms;
        return true;
    }
    return false;
}
void wl3_shot_cover_forget(wl3_shot_covers *t, uintptr_t action) {
    wl3_shot_cover_start *s = action ? cover_of(t, action) : NULL;
    if (s) memset(s, 0, sizeof(*s));
}
bool wl3_shot_cover_take(wl3_shot_covers *t, uintptr_t action, wl3_shot_cover_start *out) {
    wl3_shot_cover_start *s = action ? cover_of(t, action) : NULL;
    if (!s) return false;
    *out = *s;
    memset(s, 0, sizeof(*s));
    return true;
}

/* ---- attacks ---- */
static void restart(wl3_shot_attack *a, uintptr_t mob, uint32_t net, uintptr_t action) {
    memset(a, 0, sizeof(*a));
    a->mob = mob;
    a->net = net;
    a->action = action;
}
static wl3_shot_attack *attack_of(wl3_shot_attacks *t, uintptr_t mob, uint32_t net) {
    for (unsigned i = 0; i < WL3_SHOT_MOBS; ++i)
        if (t->a[i].mob == mob && t->a[i].net == net) return &t->a[i];
    return NULL;
}
static wl3_shot_attack *attack_for(wl3_shot_attacks *t, uintptr_t mob, uint32_t net) {
    wl3_shot_attack *a = attack_of(t, mob, net);
    if (a) return a;
    for (unsigned i = 0; i < WL3_SHOT_MOBS && !a; ++i)
        if (t->a[i].mob == mob || !t->a[i].mob) a = &t->a[i];
    if (!a) {
        a = &t->a[t->next];
        t->next = (t->next + 1) % WL3_SHOT_MOBS;
    }
    restart(a, mob, net, 0);
    return a;
}
void wl3_shot_attack_added(wl3_shot_attacks *t, uintptr_t mob, uint32_t net, uintptr_t action, bool held, bool uncommanded, uint64_t now_ms) {
    wl3_shot_attack *a;
    if (!mob) return;
    a = attack_for(t, mob, net);
    restart(a, mob, net, action);
    a->added = true;
    a->added_ms = now_ms;
    a->held = held;
    a->uncommanded = uncommanded;
}
static void start(wl3_shot_attack *a, bool uncommanded, uint64_t now_ms, wl3_shot_wait_clock wait) {
    a->began = true;
    a->began_ms = now_ms;
    a->uncommanded = uncommanded;
    a->wait_at_start = wait;
}
static void take_step(wl3_shot_attack *to, const wl3_shot_attack *from) {
    to->stepped = from->stepped;
    to->step_timed = from->step_timed;
    to->step = from->step;
    to->step_ms = from->step_ms;
    to->stepped_at_ms = from->stepped_at_ms;
}
void wl3_shot_attack_began(wl3_shot_attacks *t, uintptr_t mob, uint32_t net, uintptr_t action, bool again, bool uncommanded, uint64_t now_ms,
                           wl3_shot_wait_clock wait) {
    wl3_shot_attack *a, before;
    if (!mob) return;
    a = attack_for(t, mob, net);
    if (again && a->began && a->action == action) return;
    if (!(a->added && !a->began && a->action == action)) {
        before = *a;
        restart(a, mob, net, action);
        if (before.stepped && (!before.fired || before.stepped_at_ms > before.fired_ms)) take_step(a, &before);
    }
    start(a, uncommanded, now_ms, wait);
}
void wl3_shot_attack_framing_skipped(wl3_shot_attacks *t, uintptr_t mob, uint32_t net, uintptr_t action) {
    wl3_shot_attack *a = mob && action ? attack_of(t, mob, net) : NULL;
    if (a && a->action == action) a->framing_skipped = true;
}
void wl3_shot_attack_stepped(wl3_shot_attacks *t, uintptr_t mob, uint32_t net, wl3_shot_outcome outcome, bool timed, uint64_t ms, uint64_t now_ms) {
    wl3_shot_attack *a;
    if (!mob) return;
    a = attack_for(t, mob, net);
    a->stepped = true;
    a->step = outcome;
    a->step_timed = timed;
    a->step_ms = ms;
    a->stepped_at_ms = now_ms;
}
static uint64_t since(bool seen, uint64_t then_ms, uint64_t now_ms) { return seen && now_ms >= then_ms ? now_ms - then_ms : 0; }
static wl3_shot_event event_of(const wl3_shot_attack *a, unsigned number, uint64_t now_ms) {
    wl3_shot_event e;
    memset(&e, 0, sizeof(e));
    e.number = number;
    e.added = a->added;
    e.began = a->began;
    e.fired = a->fired;
    e.held = a->held;
    e.uncommanded = a->uncommanded;
    e.framing_skipped = a->framing_skipped;
    e.since_added_ms = since(a->added, a->added_ms, now_ms);
    e.since_began_ms = since(a->began, a->began_ms, now_ms);
    e.since_fired_ms = since(a->fired, a->fired_ms, now_ms);
    e.stepped = a->stepped;
    e.step_timed = a->step_timed;
    e.step = a->step;
    e.step_ms = a->step_ms;
    return e;
}
wl3_shot_event wl3_shot_fired(wl3_shot_attacks *t, uintptr_t mob, uint32_t net, uint64_t now_ms, wl3_shot_wait_clock wait) {
    wl3_shot_event e;
    wl3_shot_attack *a;
    memset(&e, 0, sizeof(e));
    if (!mob) return e;
    a = attack_for(t, mob, net);
    ++a->shots;
    a->fired = true;
    a->fired_ms = now_ms;
    e = event_of(a, a->shots, now_ms);
    if (a->began && a->wait_at_start.known && wait.known && wait.ms >= a->wait_at_start.ms) {
        e.waited = true;
        e.framing_wait_ms = wait.ms - a->wait_at_start.ms;
    }
    return e;
}
wl3_shot_event wl3_shot_bullet(wl3_shot_attacks *t, uintptr_t mob, uint32_t net, uint64_t now_ms) {
    wl3_shot_event e;
    wl3_shot_attack *a;
    memset(&e, 0, sizeof(e));
    if (!mob) return e;
    a = attack_for(t, mob, net);
    return event_of(a, ++a->bullets, now_ms);
}
bool wl3_shot_fire_at_info(wl3_shot_event e) { return e.number == 1; }
bool wl3_shot_bullet_at_info(wl3_shot_event e) { return e.number == 1 || !e.fired || e.since_fired_ms > WL3_SHOT_LATE_BULLET_MS; }

/* ---- lines ---- */
static const char *named_or_number(const char *name, int value, char *buffer, size_t size) {
    if (name) return name;
    snprintf(buffer, size, "%d", value);
    return buffer;
}
static const char *ms_text(bool known, uint64_t ms, char *buffer, size_t size) {
    if (!known) return "?";
    snprintf(buffer, size, "%llu", (unsigned long long)ms);
    return buffer;
}
static const char *dropped_text(unsigned dropped, char *buffer, size_t size) {
    if (!dropped) return "";
    snprintf(buffer, size, " dropped=%u", dropped);
    return buffer;
}
static const char *aim_text(int state, char *buffer, size_t size) {
    return state < 0 ? "?" : named_or_number(wl3_shot_aim_state_name(state), state, buffer, size);
}
static const char *int_text(int value, char *buffer, size_t size) {
    if (value < 0) return "?";
    snprintf(buffer, size, "%d", value);
    return buffer;
}
static const char *float_text(wl3_shot_float f, const char *format, char *buffer, size_t size) {
    if (!f.known) return "?";
    snprintf(buffer, size, format, (double)f.value);
    return buffer;
}
static const char *layer_text(const wl3_shot_anim *a, unsigned i, char *buffer, size_t size) {
    const wl3_shot_layer *l = &a->layer[i];
    if (i >= layers_read(a) || !l->known) return "?";
    snprintf(buffer, size, "%d@%.3f%s", (int)l->short_name_hash, (double)l->normalized_time, l->transition ? "~" : "");
    return buffer;
}
static const char *frozen_text(wl3_shot_frozen f) {
    switch (f) {
    case WL3_SHOT_FROZEN_YES: return "1";
    case WL3_SHOT_FROZEN_NO: return "0";
    case WL3_SHOT_FROZEN_UNKNOWN: break;
    }
    return "?";
}
typedef struct {
    char *out;
    size_t size, used;
} line_text;
static void put(line_text *t, const char *format, ...) {
    va_list a;
    int n;
    size_t room = t->used < t->size ? t->size - t->used : 0;
    va_start(a, format);
    n = vsnprintf(room ? t->out + t->used : NULL, room, format, a);
    va_end(a);
    if (n > 0) t->used += (size_t)n;
}
static void put_pair(line_text *t, const char *key, const char *start, const char *end) { put(t, " %s=%s->%s", key, start, end); }
static void put_probe(line_text *t, const wl3_shot_cover_line *l) {
    char a[32], b[32];
    wl3_shot_anim none;
    const wl3_shot_cover_start *s = l->start;
    const wl3_shot_anim *from, *to;
    unsigned layers;
    bool waited = l->timed && (l->outcome == WL3_SHOT_MATCHED || l->outcome == WL3_SHOT_TIMED_OUT);
    wl3_shot_anim_unread(&none);
    from = s ? &s->anim : &none;
    to = l->end ? l->end : &none;
    if (s && s->visible >= 0 && s->renderers >= 0) snprintf(b, sizeof(b), "%d/%d", s->visible, s->renderers);
    put(t, " aimReadyStart=%s readyEnters=", aim_text(s ? s->aim_start : -1, a, sizeof(a)));
    if (s && s->counted) put(t, "%u", s->enters);
    else put(t, "?");
    put(t, " frozen=%s cull=%s visible=%s", frozen_text(wl3_shot_frozen_of(s ? &s->anim : NULL, l->end, waited)),
        !s || s->cull < 0 ? "?" : named_or_number(wl3_shot_cull_name(s->cull), s->cull, a, sizeof(a)), s && s->visible >= 0 && s->renderers >= 0 ? b : "?");
    put_pair(t, "layers", int_text(from->layer_count, a, sizeof(a)), int_text(to->layer_count, b, sizeof(b)));
    layers = layers_read(from) > layers_read(to) ? layers_read(from) : layers_read(to);
    for (unsigned i = 0; i < layers; ++i) {
        char key[8];
        snprintf(key, sizeof(key), "L%u", i);
        put_pair(t, key, layer_text(from, i, a, sizeof(a)), layer_text(to, i, b, sizeof(b)));
    }
    for (unsigned p = 0; p < WL3_SHOT_PARAMS; ++p) {
        char key[32];
        snprintf(key, sizeof(key), "param.%s", wl3_shot_param_name((wl3_shot_param)p));
        put_pair(t, key, int_text(from->param[p], a, sizeof(a)), int_text(to->param[p], b, sizeof(b)));
    }
    put_pair(t, "param.coverDirection", float_text(from->param_cover_direction, "%.2f", a, sizeof(a)),
             float_text(to->param_cover_direction, "%.2f", b, sizeof(b)));
    put_pair(t, "code.highCover", int_text(from->code_high_cover, a, sizeof(a)), int_text(to->code_high_cover, b, sizeof(b)));
    put_pair(t, "code.crouch", int_text(from->code_crouch, a, sizeof(a)), int_text(to->code_crouch, b, sizeof(b)));
    put_pair(t, "code.coverDirection", float_text(from->code_cover_direction, "%.2f", a, sizeof(a)),
             float_text(to->code_cover_direction, "%.2f", b, sizeof(b)));
    put_pair(t, "code.isCrouched", int_text(from->code_is_crouched, a, sizeof(a)), int_text(to->code_is_crouched, b, sizeof(b)));
}
int wl3_shot_format_cover(char *out, size_t size, const wl3_shot_cover_line *l) {
    char ms[24], cover[16], expected[16], aim[16], dropped[24];
    line_text t = {out, size, 0};
    if (out && size) out[0] = 0;
    put(&t, "shot_timing cover net=%u owner=%d local=%d action=%s outcome=%s ms=%s cover=%s expected=%s aimReady=%s%s", l->net, l->owner, l->local,
        wl3_shot_cover_kind_name(l->kind), wl3_shot_outcome_name(l->outcome), ms_text(l->timed, l->ms, ms, sizeof(ms)),
        named_or_number(wl3_shot_cover_name(l->cover), l->cover, cover, sizeof(cover)),
        named_or_number(wl3_shot_aim_state_name(l->expected), l->expected, expected, sizeof(expected)), aim_text(l->aim, aim, sizeof(aim)),
        dropped_text(l->dropped, dropped, sizeof(dropped)));
    put_probe(&t, l);
    return (int)t.used;
}
static void put_pose(line_text *t, const wl3_shot_fire_line *l) {
    char a[32];
    wl3_shot_anim none;
    const wl3_shot_anim *pose;
    wl3_shot_anim_unread(&none);
    pose = l->pose ? l->pose : &none;
    put(t, " aimReady=%s", aim_text(l->aim, a, sizeof(a)));
    put(t, " cover=%s", l->cover < 0 ? "?" : named_or_number(wl3_shot_cover_name(l->cover), l->cover, a, sizeof(a)));
    put(t, " inCover=%s", int_text(l->in_cover, a, sizeof(a)));
    put(t, " code.highCover=%s", int_text(pose->code_high_cover, a, sizeof(a)));
    put(t, " layers=%s", int_text(pose->layer_count, a, sizeof(a)));
    for (unsigned i = 0; i < layers_read(pose); ++i) put(t, " L%u=%s", i, layer_text(pose, i, a, sizeof(a)));
    put(t, " param.combatCrouch=%s", int_text(pose->param[WL3_SHOT_PARAM_COMBAT_CROUCH], a, sizeof(a)));
    put(t, " code.isCrouched=%s", int_text(pose->code_is_crouched, a, sizeof(a)));
}
int wl3_shot_format_fire(char *out, size_t size, const wl3_shot_fire_line *l) {
    char ms[24], added[24], wait[24], count[24], dropped[24], step[24], facing[24], aim[24];
    const char *skipped = !l->event.waited ? "?" : l->event.framing_skipped ? "1" : "0";
    line_text t = {out, size, 0};
    if (out && size) out[0] = 0;
    if (l->count && l->event.held && !l->event.uncommanded) snprintf(count, sizeof(count), " count=%u", l->count);
    else count[0] = 0;
    put(&t, "shot_timing fire net=%u owner=%d local=%d shot=%u ms=%s addedMs=%s framingWaitMs=%s framingSkipped=%s%s%s", l->net, l->owner, l->local,
        l->event.number, ms_text(l->event.began, l->event.since_began_ms, ms, sizeof(ms)), ms_text(l->event.added, l->event.since_added_ms, added, sizeof(added)),
        ms_text(l->event.waited, l->event.framing_wait_ms, wait, sizeof(wait)), skipped, count, dropped_text(l->dropped, dropped, sizeof(dropped)));
    put(&t, " step=%s stepMs=%s facing=%s aimParam=%s", l->event.stepped ? wl3_shot_outcome_name(l->event.step) : "none",
        ms_text(l->event.stepped && l->event.step_timed, l->event.step_ms, step, sizeof(step)), float_text(l->facing, "%.1f", facing, sizeof(facing)),
        float_text(l->aim_param, "%.2f", aim, sizeof(aim)));
    put_pose(&t, l);
    return (int)t.used;
}
int wl3_shot_format_bullet(char *out, size_t size, const wl3_shot_fire_line *l) {
    char attack[24], added[24], fire[24], dropped[24];
    return snprintf(out, size, "shot_timing bullet net=%u owner=%d local=%d bullet=%u attackMs=%s addedMs=%s fireMs=%s%s", l->net, l->owner, l->local,
                    l->event.number, ms_text(l->event.began, l->event.since_began_ms, attack, sizeof(attack)),
                    ms_text(l->event.added, l->event.since_added_ms, added, sizeof(added)),
                    l->event.fired ? ms_text(true, l->event.since_fired_ms, fire, sizeof(fire)) : "none",
                    dropped_text(l->dropped, dropped, sizeof(dropped)));
}
int wl3_shot_format_ready(char *out, size_t size, const wl3_shot_ready_line *l) {
    char state[16], layer[16], before[16], after[16], step[24], dropped[24];
    return snprintf(out, size, "shot_timing aimready net=%u owner=%d local=%d state=%s layer=%s hash=%d aimReady=%s->%s stepMs=%s%s", l->net, l->owner,
                    l->local, aim_text(l->state, state, sizeof(state)), int_text(l->layer, layer, sizeof(layer)), (int)l->hash,
                    aim_text(l->before, before, sizeof(before)), aim_text(l->after, after, sizeof(after)),
                    l->stepped ? ms_text(true, l->step_ms, step, sizeof(step)) : "none", dropped_text(l->dropped, dropped, sizeof(dropped)));
}

/* ---- the look-at RPC ---- */
wl3_shot_look_verdict wl3_shot_look_verdict_of(int blocked, int state) {
    if (blocked == 0) return WL3_SHOT_LOOK_RUNS;
    if (state < 0) return WL3_SHOT_LOOK_UNKNOWN;
    if (state != WL3_SHOT_DOING_ACTION) return WL3_SHOT_LOOK_RUNS;
    return blocked > 0 ? WL3_SHOT_LOOK_IGNORED : WL3_SHOT_LOOK_UNKNOWN;
}
#define LOOK_BLOCKED_AT 14u
int wl3_shot_look_blocked(const unsigned char *bytes, size_t length, size_t pos) {
    if (!bytes || pos > length || length - pos <= LOOK_BLOCKED_AT) return -1;
    return bytes[pos + LOOK_BLOCKED_AT] == 1;
}
static const char *look_verdict_text(wl3_shot_look_verdict v) {
    switch (v) {
    case WL3_SHOT_LOOK_RUNS: return "0";
    case WL3_SHOT_LOOK_IGNORED: return "1";
    case WL3_SHOT_LOOK_UNKNOWN: break;
    }
    return "?";
}
int wl3_shot_format_look(char *out, size_t size, const wl3_shot_look_line *l) {
    char state[16], blocked[8], aim[16], dropped[24];
    return snprintf(out, size, "shot_timing look net=%u owner=%d local=%d count=%u state=%s blocked=%s ignored=%s aimReady=%s%s", l->net, l->owner,
                    l->local, l->count, l->state < 0 ? "?" : named_or_number(wl3_shot_action_state_name(l->state), l->state, state, sizeof(state)),
                    int_text(l->blocked, blocked, sizeof(blocked)), look_verdict_text(wl3_shot_look_verdict_of(l->blocked, l->state)),
                    aim_text(l->aim, aim, sizeof(aim)), dropped_text(l->dropped, dropped, sizeof(dropped)));
}

/* ---- line limits ---- */
static void refill(wl3_shot_limiter *l, const wl3_shot_budget *b, uint64_t now_ms) {
    uint64_t gained;
    if (!l->primed) {
        l->primed = true;
        l->tokens = b->burst;
        l->stamp = now_ms;
        return;
    }
    if (now_ms < l->stamp) {
        l->stamp = now_ms;
        return;
    }
    if ((gained = (now_ms - l->stamp) / b->refill_ms) == 0) return;
    if (gained >= b->burst - l->tokens) {
        l->tokens = b->burst;
        l->stamp = now_ms;
        return;
    }
    l->tokens += (unsigned)gained;
    l->stamp += gained * b->refill_ms;
}
wl3_log_cap_verdict wl3_shot_limit_take(wl3_shot_limiter *l, const wl3_shot_budget *b, uint64_t now_ms, unsigned *dropped) {
    wl3_log_cap_verdict verdict;
    refill(l, b, now_ms);
    verdict = wl3_log_cap_admit(l->written, b->total);
    if (verdict == WL3_LOG_CAP_DROP || !l->tokens) {
        ++l->suppressed;
        return WL3_LOG_CAP_DROP;
    }
    --l->tokens;
    ++l->written;
    *dropped = l->suppressed;
    l->suppressed = 0;
    return verdict;
}

/* ---- the crouch probe ---- */
const char *wl3_shot_crouch_target_name(wl3_shot_crouch_target target) {
    switch (target) {
    case WL3_SHOT_AT_SET_CROUCHED: return "SetCrouched";
    case WL3_SHOT_AT_SET_UNCROUCHED: return "SetUncrouched";
    case WL3_SHOT_AT_CROUCH: return "Crouch";
    case WL3_SHOT_AT_UNCROUCH: return "Uncrouch";
    case WL3_SHOT_AT_CONTROLLER: return "SetAnimationController";
    case WL3_SHOT_CROUCH_TARGETS: break;
    }
    return "?";
}
#define ADJUST_TO_COVER_CALL 0x810D31u
const uint32_t wl3_shot_crouch_target_rva[WL3_SHOT_CROUCH_TARGETS] = {0x82FC50u, 0x831230u, 0xAB9D80u, 0xAC0720u, 0xABDE00u};
const wl3_shot_crouch_row wl3_shot_crouch_rows[] = {
    {0x7F85B1u, WL3_SHOT_AT_SET_CROUCHED, "Pc.OnStartClient"},
    {0xEB32A1u, WL3_SHOT_AT_SET_CROUCHED, "AIAction_Crouch.Activate"},
    {ADJUST_TO_COVER_CALL, WL3_SHOT_AT_SET_UNCROUCHED, "Mob.AdjustToCover"},
    {0x830912u, WL3_SHOT_AT_SET_UNCROUCHED, "Mob.SetState_Dead"},
    {0xEACE00u, WL3_SHOT_AT_SET_UNCROUCHED, "AIAction_Attack.Activate"},
    {0xEB47B8u, WL3_SHOT_AT_SET_UNCROUCHED, "AIAction_Interact.Activate"},
    {0xEB5F8Fu, WL3_SHOT_AT_SET_UNCROUCHED, "AIAction_Move.Update"},
    {0xEB762Eu, WL3_SHOT_AT_SET_UNCROUCHED, "AIAction_Path.Activate"},
    {0xEB9284u, WL3_SHOT_AT_SET_UNCROUCHED, "AIAction_PushedToPosition.Activate"},
    {0xEBB30Eu, WL3_SHOT_AT_SET_UNCROUCHED, "AIAction_Stand.Activate"},
    {0x82FD2Au, WL3_SHOT_AT_CROUCH, "Mob.SetCrouched"},
    {0x8312ECu, WL3_SHOT_AT_UNCROUCH, "Mob.SetUncrouched"},
    {0x94CC16u, WL3_SHOT_AT_CONTROLLER, "Npc.InvokeRpcRpcOverrideAnimationController"},
    {0x95061Du, WL3_SHOT_AT_CONTROLLER, "Npc.RpcOverrideAnimationController"},
    {0xABD0FFu, WL3_SHOT_AT_CONTROLLER, "MobAnimManager.OnLoadAnimatorController"},
    {0xABD9AAu, WL3_SHOT_AT_CONTROLLER, "MobAnimManager.ResetAnimationControllerToDefault"},
    {0xABE530u, WL3_SHOT_AT_CONTROLLER, "MobAnimManager.SetAnimationController(weapon)+0xA0"},
    {0xABE5EAu, WL3_SHOT_AT_CONTROLLER, "MobAnimManager.SetAnimationController(weapon)+0x15A"},
    {0xABF472u, WL3_SHOT_AT_CONTROLLER, "MobAnimManager.SetAnimationController(weapon)+0xFE2"},
    {0xAC00A8u, WL3_SHOT_AT_CONTROLLER, "MobAnimManager.Start"},
    {0xE996EEu, WL3_SHOT_AT_CONTROLLER, "Conversation.ApplyLoadedAnimatorController"},
    {0xEA7940u, WL3_SHOT_AT_CONTROLLER, "Conversation.WaitForEquipmentThenSetController"},
    {0x1085D90u, WL3_SHOT_AT_CONTROLLER, "ApplyOverrideControllerToFollower.Handle_LocalSceneChangingPreFade"},
    {0x1085F95u, WL3_SHOT_AT_CONTROLLER, "ApplyOverrideControllerToPc.Handle_GlobalVariableChanged"},
};
const size_t wl3_shot_crouch_row_count = sizeof(wl3_shot_crouch_rows) / sizeof(wl3_shot_crouch_rows[0]);
static const wl3_shot_crouch_row *crouch_row(wl3_shot_crouch_target target, uint32_t ret_rva) {
    for (size_t i = 0; i < wl3_shot_crouch_row_count; ++i)
        if (wl3_shot_crouch_rows[i].target == target && wl3_shot_crouch_rows[i].site + 5u == ret_rva) return &wl3_shot_crouch_rows[i];
    return NULL;
}
const char *wl3_shot_crouch_caller(wl3_shot_crouch_target target, uint32_t ret_rva) {
    const wl3_shot_crouch_row *r = crouch_row(target, ret_rva);
    if (r) return r->in;
    return wl3_through_action_invoke(ret_rva) ? "delegate" : NULL;
}
bool wl3_shot_from_adjust_to_cover(uint32_t ret_rva) { return ret_rva == ADJUST_TO_COVER_CALL + 5u; }
int wl3_shot_set_early(wl3_shot_crouch_target call, int is_crouched_before) {
    if (is_crouched_before < 0) return -1;
    return (call == WL3_SHOT_AT_SET_CROUCHED) == (is_crouched_before != 0);
}
bool wl3_shot_bool_disagrees(wl3_shot_crouch_target call, int is_crouched) {
    return is_crouched >= 0 && (call == WL3_SHOT_AT_CROUCH) != (is_crouched != 0);
}
bool wl3_shot_bool_missed(wl3_shot_crouch_target call, int combat_crouch_after) {
    return combat_crouch_after >= 0 && (call == WL3_SHOT_AT_CROUCH) != (combat_crouch_after != 0);
}
bool wl3_shot_crouch_mismatch(const wl3_shot_anim *start) {
    return start && start->param[WL3_SHOT_PARAM_COMBAT_CROUCH] == 1 && start->code_is_crouched == 0;
}

static wl3_shot_crouch_mob *crouch_mob_for(wl3_shot_crouch_mobs *t, uintptr_t mob, uint32_t net) {
    wl3_shot_crouch_mob *m = NULL;
    for (unsigned i = 0; i < WL3_SHOT_CROUCH_MOBS; ++i)
        if (t->m[i].mob == mob && t->m[i].net == net) return &t->m[i];
    for (unsigned i = 0; i < WL3_SHOT_CROUCH_MOBS && !m; ++i)
        if (t->m[i].mob == mob || !t->m[i].mob) m = &t->m[i];
    if (!m) {
        m = &t->m[t->next];
        t->next = (t->next + 1) % WL3_SHOT_CROUCH_MOBS;
    }
    memset(m, 0, sizeof(*m));
    m->mob = mob;
    m->net = net;
    return m;
}
static bool stale(const wl3_shot_crouch_mob *m, uint64_t now_ms) { return now_ms < m->scheduled_ms || now_ms - m->scheduled_ms > WL3_SHOT_DEFERRED_STALE_MS; }
void wl3_shot_crouch_scheduled(wl3_shot_crouch_mobs *t, uintptr_t mob, uint32_t net, uint64_t now_ms) {
    wl3_shot_crouch_mob *m;
    if (!mob) return;
    m = crouch_mob_for(t, mob, net);
    if (stale(m, now_ms)) m->pending = 0;
    ++m->pending;
    m->scheduled_ms = now_ms;
    m->scheduled_by_known = false;
}
void wl3_shot_crouch_controller_ended(wl3_shot_crouch_mobs *t, uintptr_t mob, uint32_t net, uint32_t caller_rva, bool uncrouched_inside) {
    wl3_shot_crouch_mob *m;
    if (!mob) return;
    m = crouch_mob_for(t, mob, net);
    m->scheduled_by_known = true;
    m->scheduled_by_rva = caller_rva;
    m->scheduled_uncrouched = uncrouched_inside;
}
void wl3_shot_crouch_uncrouched(wl3_shot_crouch_mobs *t, uintptr_t mob, uint32_t net, uint32_t caller_rva, uint64_t now_ms) {
    wl3_shot_crouch_mob *m;
    if (!mob) return;
    m = crouch_mob_for(t, mob, net);
    m->uncrouched = true;
    m->uncroucher_rva = caller_rva;
    m->uncrouched_ms = now_ms;
}
static wl3_shot_crouch_take take_schedule(wl3_shot_crouch_mob *m, wl3_shot_crouch_target write, uint32_t ret_rva, uint64_t now_ms) {
    wl3_shot_crouch_take take;
    memset(&take, 0, sizeof(take));
    if (write == WL3_SHOT_AT_CROUCH && m->pending && !crouch_row(write, ret_rva)) {
        if (stale(m, now_ms)) {
            m->pending = 0;
        } else {
            take.took = true;
            take.ago_ms = now_ms - m->scheduled_ms;
            take.by_known = m->scheduled_by_known;
            take.by_rva = m->scheduled_by_rva;
            take.uncrouched_inside = m->scheduled_uncrouched;
            --m->pending;
        }
    }
    return take;
}
wl3_shot_crouch_take wl3_shot_crouch_skipped(wl3_shot_crouch_mobs *t, uintptr_t mob, uint32_t net, uint32_t ret_rva, uint64_t now_ms) {
    wl3_shot_crouch_take none;
    if (mob) return take_schedule(crouch_mob_for(t, mob, net), WL3_SHOT_AT_CROUCH, ret_rva, now_ms);
    memset(&none, 0, sizeof(none));
    return none;
}
wl3_shot_crouch_take wl3_shot_crouch_wrote(wl3_shot_crouch_mobs *t, uintptr_t mob, uint32_t net, wl3_shot_crouch_target write, uint32_t ret_rva,
                                           uint64_t now_ms) {
    wl3_shot_crouch_take take;
    wl3_shot_crouch_mob *m;
    memset(&take, 0, sizeof(take));
    if (!mob) return take;
    m = crouch_mob_for(t, mob, net);
    take = take_schedule(m, write, ret_rva, now_ms);
    m->wrote = true;
    m->write = write;
    m->writer_rva = ret_rva;
    m->wrote_ms = now_ms;
    m->write_took = take;
    return take;
}
const wl3_shot_crouch_mob *wl3_shot_crouch_mob_of(const wl3_shot_crouch_mobs *t, uintptr_t mob, uint32_t net) {
    for (unsigned i = 0; mob && i < WL3_SHOT_CROUCH_MOBS; ++i)
        if (t->m[i].mob == mob && t->m[i].net == net) return &t->m[i];
    return NULL;
}

static const char *caller_text(wl3_shot_crouch_target target, uint32_t ret_rva, char *buffer, size_t size) {
    const char *name = wl3_shot_crouch_caller(target, ret_rva);
    if (name) return name;
    snprintf(buffer, size, "0x%X", (unsigned)ret_rva);
    return buffer;
}
static void put_flip(line_text *t, const char *key, wl3_shot_flip f) {
    char a[16], b[16];
    put_pair(t, key, int_text(f.before, a, sizeof(a)), int_text(f.after, b, sizeof(b)));
}
static void put_one(line_text *t, const char *key, int value) {
    char a[16];
    put(t, " %s=%s", key, int_text(value, a, sizeof(a)));
}
static void put_head(line_text *t, const char *kind, uint32_t net, int owner, int local) {
    if (t->out && t->size) t->out[0] = 0;
    put(t, "shot_timing %s net=%u owner=%d local=%d", kind, net, owner, local);
}
static void put_dropped(line_text *t, unsigned dropped) {
    if (dropped) put(t, " dropped=%u", dropped);
}
static void put_since(line_text *t, const char *key, bool seen, uint64_t then_ms, uint64_t now_ms) {
    char ms[24];
    put(t, " %s=%s", key, !seen ? "none" : ms_text(now_ms >= then_ms, now_ms - then_ms, ms, sizeof(ms)));
}
static void put_take(line_text *t, const wl3_shot_crouch_take *k) {
    char caller[16];
    if (!k || !k->took) put(t, " scheduledBy=none uncrouchedInside=none");
    else if (!k->by_known) put(t, " scheduledBy=? uncrouchedInside=?");
    else put(t, " scheduledBy=%s uncrouchedInside=%d", caller_text(WL3_SHOT_AT_CONTROLLER, k->by_rva, caller, sizeof(caller)), k->uncrouched_inside);
}
static void put_last_uncrouch(line_text *t, const wl3_shot_crouch_mob *m, uint64_t now_ms) {
    char caller[16];
    bool seen = m && m->uncrouched;
    put(t, " lastUncrouch=%s", seen ? caller_text(WL3_SHOT_AT_SET_UNCROUCHED, m->uncroucher_rva, caller, sizeof(caller)) : "none");
    put_since(t, "lastUncrouchMs", seen, seen ? m->uncrouched_ms : 0, now_ms);
}
int wl3_shot_format_crouch(char *out, size_t size, const wl3_shot_crouch_line *l) {
    char caller[16];
    line_text t = {out, size, 0};
    put_head(&t, "crouch", l->net, l->owner, l->local);
    put(&t, " call=%s caller=%s", wl3_shot_crouch_target_name(l->call), caller_text(l->call, l->caller_rva, caller, sizeof(caller)));
    put_one(&t, "inCombat", l->in_combat);
    put_one(&t, "early", wl3_shot_set_early(l->call, l->is_crouched.before));
    put_flip(&t, "isCrouched", l->is_crouched);
    put_flip(&t, "param.combatCrouch", l->combat_crouch);
    put_flip(&t, "param.crouch", l->crouch);
    if (l->call == WL3_SHOT_AT_SET_UNCROUCHED) {
        put(&t, " chain=");
        if (!l->chain_count) put(&t, "?");
        for (unsigned i = 0; i < l->chain_count && i < WL3_SHOT_CHAIN_FRAMES; ++i) put(&t, "%s0x%X", i ? "<" : "", (unsigned)l->chain[i]);
    }
    put_dropped(&t, l->dropped);
    return (int)t.used;
}
int wl3_shot_format_bool(char *out, size_t size, const wl3_shot_bool_line *l) {
    char caller[16], ago[24];
    line_text t = {out, size, 0};
    put_head(&t, "crouchbool", l->net, l->owner, l->local);
    put(&t, " call=%s caller=%s scheduledMs=%s", wl3_shot_crouch_target_name(l->call), caller_text(l->call, l->caller_rva, caller, sizeof(caller)),
        l->take.took ? ms_text(true, l->take.ago_ms, ago, sizeof(ago)) : "none");
    put_take(&t, &l->take);
    put_last_uncrouch(&t, l->last, l->now_ms);
    put_one(&t, "inCombat", l->in_combat);
    put_one(&t, "isCrouched", l->is_crouched);
    put_flip(&t, "param.combatCrouch", l->combat_crouch);
    put_flip(&t, "param.crouch", l->crouch);
    put_dropped(&t, l->dropped);
    put(&t, " skipped=%d", l->skipped);
    return (int)t.used;
}
int wl3_shot_format_controller(char *out, size_t size, const wl3_shot_controller_line *l) {
    char caller[16], cover[16];
    line_text t = {out, size, 0};
    put_head(&t, "controller", l->net, l->owner, l->local);
    put(&t, " caller=%s conversation=%d", caller_text(WL3_SHOT_AT_CONTROLLER, l->caller_rva, caller, sizeof(caller)), l->conversation);
    put_flip(&t, "inCombat", l->in_combat);
    put_flip(&t, "zone", l->zone);
    put_flip(&t, "square", l->square);
    put_flip(&t, "isCrouched", l->is_crouched);
    put_flip(&t, "param.combatCrouch", l->combat_crouch);
    put_flip(&t, "param.crouch", l->crouch);
    put(&t, " deferredCrouch=%d uncrouchedInside=%d adjusted=%d", l->scheduled, l->uncrouched, l->adjusted);
    put(&t, " cover=%s", l->cover < 0 ? "?" : named_or_number(wl3_shot_cover_name(l->cover), l->cover, cover, sizeof(cover)));
    put_one(&t, "inCover", l->in_cover);
    put_dropped(&t, l->dropped);
    return (int)t.used;
}
int wl3_shot_format_crouch_rpc(char *out, size_t size, const wl3_shot_crouch_rpc_line *l) {
    char state[16];
    line_text t = {out, size, 0};
    put_head(&t, "crouchrpc", l->net, l->owner, l->local);
    put(&t, " rpc=%s count=%u", l->crouch ? "RpcCommandCrouch" : "RpcCommandUncrouch", l->count);
    put_one(&t, "inCombat", l->in_combat);
    put_one(&t, "isCrouched", l->is_crouched);
    put_one(&t, "param.combatCrouch", l->combat_crouch);
    put_one(&t, "param.crouch", l->crouch_param);
    put(&t, " state=%s", l->state < 0 ? "?" : named_or_number(wl3_shot_action_state_name(l->state), l->state, state, sizeof(state)));
    put_dropped(&t, l->dropped);
    return (int)t.used;
}
int wl3_shot_format_mismatch(char *out, size_t size, const wl3_shot_mismatch_line *l) {
    char cover[16], layer[32], caller[16];
    wl3_shot_anim none;
    const wl3_shot_anim *a = l->start;
    const wl3_shot_crouch_mob *w = l->last && l->last->wrote ? l->last : NULL;
    line_text t = {out, size, 0};
    wl3_shot_anim_unread(&none);
    if (!a) a = &none;
    put_head(&t, "crouchmismatch", l->net, l->owner, l->local);
    put(&t, " action=%s cover=%s", wl3_shot_cover_kind_name(l->kind), l->cover < 0 ? "?" : named_or_number(wl3_shot_cover_name(l->cover), l->cover, cover, sizeof(cover)));
    put_one(&t, "param.combatCrouch", a->param[WL3_SHOT_PARAM_COMBAT_CROUCH]);
    put_one(&t, "code.isCrouched", a->code_is_crouched);
    put_one(&t, "param.crouch", a->param[WL3_SHOT_PARAM_CROUCH]);
    put(&t, " L0=%s", layer_text(a, 0, layer, sizeof(layer)));
    put(&t, " lastWrite=%s lastWriter=%s", w ? wl3_shot_crouch_target_name(w->write) : "none",
        w ? caller_text(w->write, w->writer_rva, caller, sizeof(caller)) : "none");
    put_since(&t, "lastWriteMs", w != NULL, w ? w->wrote_ms : 0, l->now_ms);
    put_take(&t, w ? &w->write_took : NULL);
    put_last_uncrouch(&t, l->last, l->now_ms);
    put_dropped(&t, l->dropped);
    return (int)t.used;
}

#include "mob_destroy_finish_logic.h"
#include <stdio.h>

wl3_mdf_route wl3_mdf_route_for(bool active, const void *frame_mob, const void *mob) {
    return active && mob && frame_mob == mob ? WL3_MDF_CAUGHT : WL3_MDF_DIRECT;
}

typedef struct {
    const char *who, *owner, *steps;
} kind_text;
static kind_text text_of(wl3_mdf_kind kind) {
    kind_text t = {"?", "?", "?"};
    switch (kind) {
    case WL3_MDF_NPC:
        t.who = "NPC";
        t.owner = "Npc.OnDestroy";
        t.steps = "NpcDetection.OnNpcDestroyed, UnsubscribeFromNpcEvents, Game.UnregisterNpc";
        break;
    case WL3_MDF_PC:
        t.who = "PC";
        t.owner = "Pc.OnDestroy";
        t.steps = "its event unsubscribes, Game.OnClientUnRegisterPc";
        break;
    }
    return t;
}
static const char *or_unknown(const char *s) { return s && *s ? s : "?"; }
static size_t ended(char *out, size_t cap, int n) {
    if (n < 0) {
        out[0] = 0;
        return 0;
    }
    return (size_t)n < cap ? (size_t)n : cap - 1;
}
static const char *dropped(const wl3_mdf_line *l) { return l->last ? "; later lines like this are dropped" : ""; }

size_t wl3_mdf_format_caught(char *out, size_t cap, const wl3_mdf_line *l) {
    kind_text t = text_of(l->kind);
    if (!out || !cap) return 0;
    return ended(out, cap,
                 snprintf(out, cap, "%s \"%s\" (uid %s, net %u): Mob.OnDestroy threw a %s; %s's own steps after it run next (%s), and the exception is raised "
                          "again once they return%s",
                          t.who, or_unknown(l->name), or_unknown(l->uid), l->net, or_unknown(l->exception), t.owner, t.steps, dropped(l)));
}
size_t wl3_mdf_format_replaced(char *out, size_t cap, const wl3_mdf_line *l) {
    kind_text t = text_of(l->kind);
    if (!out || !cap) return 0;
    return ended(out, cap,
                 snprintf(out, cap, "%s \"%s\" (uid %s, net %u): a later step of %s threw too, so the %s from Mob.OnDestroy isn't raised again; the later "
                          "step's exception goes on instead%s",
                          t.who, or_unknown(l->name), or_unknown(l->uid), l->net, t.owner, or_unknown(l->exception), dropped(l)));
}

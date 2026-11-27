/* combat_waiting_label: in a shared player phase, a player that has ended sees who still acts on a label of its own at
 * the top centre (3P only), and a player with a command waiting in the host's queue sees what it waits behind there
 * instead (combat_queue's text, "Queued behind <name>'s action...").
 *
 * The label is a copy of the turn banner's label (CombatTurnStartedElement.currentCombatantLabel), in its text style,
 * with ui_waiting's combat text ("Waiting for <names>..."). It is a sibling of the banner, not a child, so the banner's
 * CanvasGroup (faded after an own turn, set to 0 by OnCanvasEnable after a HUD re-show) doesn't hide it;
 * CanvasGroup.ignoreParentGroups has no setter in this build. The banner's own label is disabled while it shows, so the
 * two texts don't overlap. The copy is made inactive and shown only once ui_waiting has bound it, so a refused bind
 * leaves nothing on screen. Its place and size are the banner label's when an own turn's MoveOrFade is about to fade
 * (the banner rests at the top then, passed on by combat_banner); a label needed before any such step takes the banner
 * label's place at that moment and is moved at the next one. Both are read only while the banner's label is drawn:
 * while the waiting label shows, that label is disabled and its rect isn't the one it is drawn with, so the label
 * keeps its place until a step finds the banner's label drawn again. A show that fails is tried again at the next
 * view change of the wait, banner presentation or HUD re-show
 * (OnCanvasEnable, also when a full-screen window closes). Without combat_banner the label still works, placed where
 * the banner label is when first needed.
 *
 * A byte or offset mismatch leaves no label and logs. */
#include "../core/framework.h"
#include "../core/il2cpp.h"
#include "ui_api.h"
#include <stdbool.h>
#include <stdio.h>
#include <string.h>

#define F(t,p,o) (*(t *)((unsigned char *)(p)+(o)))
#define BANNER_LABEL 0x30u /* CombatTurnStartedElement.currentCombatantLabel */
#define MAX_LINES 20u

static wl3_feature combat_waiting_label;
static void (*canvas_original)(void *, const MethodInfo *);
static Il2CppClass *banner_class;
static const MethodInfo *find_all_m;
static const void *(*class_type)(Il2CppClass *);
static void *(*type_object)(const void *);
static unsigned lines, kept_lines;

static struct {
    uint32_t label, source;
    bool wanted, queued, showing, placed;
    float position[3], size[2];
} wait;
static const char *(*queued_text)(void);
static char queued_shown[256];

static bool drawn(void *behaviour) {
    void *v = wl3_ui_unbox(wl3_ui_call(behaviour, "get_isActiveAndEnabled", 0, NULL));
    return v && *(bool *)v;
}
static bool note_place(void *banner) {
    void *source = banner ? F(void *, banner, BANNER_LABEL) : NULL, *t, *v;
    float rect[4];
    if (!source) return false;
    if (!drawn(source)) {
        if (kept_lines < MAX_LINES) {
            ++kept_lines;
            wl3_debug("combat_waiting_label: the banner's label isn't drawn, so the waiting label keeps its place");
        }
        return false;
    }
    if (!(t = wl3_ui_call(source, "get_transform", 0, NULL)) || !(v = wl3_ui_unbox(wl3_ui_call(t, "get_position", 0, NULL)))) return false;
    memcpy(wait.position, v, sizeof(wait.position));
    if ((v = wl3_ui_unbox(wl3_ui_call(t, "get_rect", 0, NULL))) != NULL) {
        memcpy(rect, v, sizeof(rect));
        wait.size[0] = rect[2];
        wait.size[1] = rect[3];
    }
    wait.placed = true;
    return true;
}
static void place(void *label) {
    void *t = label ? wl3_ui_call(label, "get_transform", 0, NULL) : NULL, *args[1];
    float middle[2] = {0.5f, 0.5f}, one[3] = {1.0f, 1.0f, 1.0f};
    if (!t || !wait.placed) return;
    args[0] = middle;
    wl3_ui_call(t, "set_anchorMin", 1, args);
    wl3_ui_call(t, "set_anchorMax", 1, args);
    args[0] = wait.size;
    wl3_ui_call(t, "set_sizeDelta", 1, args);
    args[0] = one;
    wl3_ui_call(t, "set_localScale", 1, args);
    args[0] = wait.position;
    wl3_ui_call(t, "set_position", 1, args);
}
static void *first_banner(void) {
    void *args[1], *all = NULL;
    args[0] = banner_class && class_type && type_object ? type_object(class_type(banner_class)) : NULL;
    if (!args[0] || !wl3_ui_invoke_checked(find_all_m, NULL, args, &all) || !all || F(size_t, all, 0x18) == 0) return NULL;
    return F(void *, all, 0x20);
}
static void set_enabled(void *behaviour, bool on) {
    void *args[1];
    args[0] = &on;
    if (behaviour && wl3_ui_alive(behaviour)) wl3_ui_call(behaviour, "set_enabled", 1, args);
}
static void hide(void) {
    void *label = wl3_gc_target(wait.label);
    if (label && wl3_ui_alive(label)) {
        wl3_ui_unbind_waiting(label);
        wl3_ui_active(label, 0);
    }
    if (wait.showing) set_enabled(wl3_gc_target(wait.source), true);
    wait.showing = false;
}
/* The queued text replaces ui_waiting's on the label, which ui_waiting then no longer refreshes. */
static bool show_queued(void *label, const char *text) {
    void *args[1];
    if (wait.showing && !strcmp(queued_shown, text)) return true;
    wl3_ui_unbind_waiting(label);
    if (!(args[0] = wl3_string_new(text))) return false;
    wl3_ui_call(label, "set_text", 1, args);
    snprintf(queued_shown, sizeof(queued_shown), "%s", text);
    return true;
}
static void release(void) {
    hide();
    if (wait.label) wl3_gc_free(wait.label);
    if (wait.source) wl3_gc_free(wait.source);
    wait.label = wait.source = 0;
}
static void *label_for(void *banner) {
    void *source = F(void *, banner, BANNER_LABEL), *label = wl3_gc_target(wait.label), *parent;
    if (label && wl3_ui_alive(label) && wl3_gc_target(wait.source) == source) return label;
    release();
    if (!source || !wl3_ui_alive(source)) return NULL;
    parent = wl3_ui_call(wl3_ui_call(banner, "get_transform", 0, NULL), "get_parent", 0, NULL);
    if (!parent || !(label = wl3_ui_clone(source, parent, "WL3WaitingLabel", 0.0f))) return NULL;
    wl3_ui_active(label, 0);
    set_enabled(label, true); /* a copy of a source disabled here comes out disabled */
    wait.label = wl3_gc_handle(label, 0);
    wait.source = wl3_gc_handle(source, 0);
    if (!wait.placed) note_place(banner);
    place(label);
    return label;
}
static int not_shown(const char *why) {
    hide();
    if (lines < MAX_LINES) {
        ++lines;
        wl3_debug("combat_waiting_label: no waiting label (%s); tried again at the next change", why);
    }
    return 0;
}
/* show: the local player has ended while its fight's phase runs; called again at each change while that holds. The queued
 * text, while there is one, shows in either case. */
int wl3_combat_waiting_label(int show) {
    void *banner, *label;
    const char *queued;
    if (!wl3_feature_active(&combat_waiting_label)) return 0;
    wait.wanted = show != 0;
    queued = queued_text ? queued_text() : NULL;
    wait.queued = queued != NULL;
    if (!show && !queued) {
        if (!wait.showing) return 0;
        hide();
        return 1;
    }
    if (!(banner = first_banner())) { /* FindObjectsOfType skips an inactive banner, and a label up doesn't need it */
        label = wl3_gc_target(wait.label);
        if (!wait.showing || !label || !wl3_ui_alive(label)) return not_shown("no turn banner to place it at");
    } else if (!(label = label_for(banner))) return not_shown("no label to copy");
    if (queued) {
        if (!show_queued(label, queued)) return not_shown("the queued text couldn't be made");
    } else {
        queued_shown[0] = 0;
        if (!wl3_ui_bind_waiting(WL3_UI_WAIT_COMBAT, label)) return not_shown("ui_waiting refused the text");
    }
    wl3_ui_active(label, 1);
    set_enabled(wl3_gc_target(wait.source), false);
    wait.showing = true;
    return 1;
}
/* text: the local player's queued text, or NULL; asked at each show. */
void wl3_combat_waiting_label_queued(const char *(*text)(void)) { queued_text = text; }
int wl3_combat_waiting_label_update(void) { return wl3_combat_waiting_label(wait.wanted); }
/* Call at a MoveOrFade's first step, and with at_rest at its step that fades an own turn. */
void wl3_combat_waiting_label_banner(void *banner, bool at_rest) {
    void *label;
    if (!banner || !wl3_feature_active(&combat_waiting_label)) return;
    if (at_rest && note_place(banner) && (label = wl3_gc_target(wait.label)) != NULL && wl3_ui_alive(label)) place(label);
    if ((wait.wanted || wait.queued) && !wait.showing) wl3_combat_waiting_label(wait.wanted);
}
static void canvas_detour(void *banner, const MethodInfo *m) {
    canvas_original(banner, m);
    if ((wait.wanted || wait.queued) && wl3_feature_active(&combat_waiting_label)) wl3_combat_waiting_label(wait.wanted);
}

/* hookgen.py 0xF54110 --min 5 --expect 32 (OnCanvasEnable): push rbx; sub rsp,20h; mov rbx,rcx; mov rcx,[rcx+40h] */
static const unsigned char canvas_expected[] = {0x40, 0x53, 0x48, 0x83, 0xec, 0x20, 0x48, 0x8b, 0xd9, 0x48, 0x8b, 0x49, 0x40, 0x48, 0x85, 0xc9,
                                                0x74, 0x2a, 0x45, 0x33, 0xc0, 0x0f, 0x57, 0xc9, 0xe8, 0x33, 0xc1, 0xbf, 0x01, 0x48, 0x8b, 0x4b};
static const wl3_hook hooks[] = {
    {{"combat_waiting_label.canvas_enable", 0xF54110, canvas_expected, NULL, sizeof(canvas_expected), NULL, 0}, 6, (void *)canvas_detour, &canvas_original},
};
static const wl3_offset_check offsets[] = {{"InXile.UI.WL3", "CombatTurnStartedElement", "currentCombatantLabel", BANNER_LABEL}};
static int post(void) {
    banner_class = wl3_class("InXile.UI.WL3", "CombatTurnStartedElement");
    find_all_m = wl3_method(wl3_class("UnityEngine", "Object"), "FindObjectsOfType", 1);
    class_type = (const void *(*)(Il2CppClass *))wl3_il2cpp_export("il2cpp_class_get_type");
    type_object = (void *(*)(const void *))wl3_il2cpp_export("il2cpp_type_get_object");
    if (!banner_class || !find_all_m || !class_type || !type_object) {
        wl3_log("combat_waiting_label: the banner class is unresolved; no waiting label");
        return 0;
    }
    wl3_log("combat_waiting_label ready: a player that has ended in a shared player phase sees who still acts on a label of its own");
    return 1;
}
static const char *const deps[] = {"ui_waiting", "ui_api"};
static wl3_feature combat_waiting_label = {"combat_waiting_label", WL3_REQUIRES_3P, NULL, 0, hooks, WL3_COUNT(hooks), offsets, WL3_COUNT(offsets), post, deps,
                                           WL3_COUNT(deps), 0, 0};
WL3_REGISTER(combat_waiting_label);

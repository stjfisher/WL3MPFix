#include "car_path_probe.h"
#include "../core/il2cpp.h"
#include "ui_api.h"
#include <string.h>

#define F(t, p, o) (*(t *)((unsigned char *)(p) + (o)))
#define ASTAR_CLOSED 0x28u
#define ASTAR_PASSABLE 0x30u
#define ASTAR_LAST_CLOSED 0x40u
#define ASTAR_LOCATIONS 0x48u
#define ASTAR_SIZES 0x50u
#define MOB_SQUARE_SHAPE 0x80u
#define MOB_STATE 0x10Cu
#define MOB_CURRENT_SQUARE 0x128u
#define MOB_PATH_THROUGH 0x194u
#define NODE_ID 0x10u
#define GAME_PCS 0x78u
#define GAME_CAR 0x90u
#define ASTAR_DOORS 0x20u
#define ASTAR_TARGETABLE_DOORS 0x28u
#define LEVEL_COVER 0x80u
#define LEVEL_GRID_BLOCKERS 0xA0u
#define GRID_CACHED_NODES 0x20u
#define COVER_CACHED_NODES 0x128u
#define LIST_ITEMS 0x10u
#define LIST_SIZE 0x18u
#define ARRAY_LENGTH 0x18u
#define ARRAY_ITEMS 0x20u
#define MAX_DOWNED 64
#define MAX_BLOCKERS 256
#define MAX_ARRAY 100000

static bool bound;
static const MethodInfo *netid_m, *by_position_m, *by_id_m, *square_m, *blocks_grid_m, *destroyed_m, *door_closed_m, *game_object_m, *active_m;
static Il2CppClass *level_class, *has_class, *npc_class;
static Il2CppClass *(*class_of)(Il2CppObject *);
static bool (*assignable)(Il2CppClass *, Il2CppClass *);
static const wl3_offset_check probe_offsets[] = {
    {"", "CombatAStarZone", "closed", ASTAR_CLOSED},
    {"", "CombatAStarZone", "closedButCanMoveThrough", ASTAR_PASSABLE},
    {"", "CombatAStarZone", "lastClosedGeneratedMob", ASTAR_LAST_CLOSED},
    {"", "CombatAStarZone", "mobLocations", ASTAR_LOCATIONS},
    {"", "CombatAStarZone", "maxSquareSizes", ASTAR_SIZES},
    {"", "Mob", "squareShape", MOB_SQUARE_SHAPE},
    {"", "Mob", "<mobState>k__BackingField", MOB_STATE},
    {"", "Mob", "currentSquare", MOB_CURRENT_SQUARE},
    {"", "Mob", "shouldPathThroughMobsAndDestructables", MOB_PATH_THROUGH},
    {"", "CombatAStarNode", "id", NODE_ID},
    {"", "Game", "pcs", GAME_PCS},
    {"", "Game", "car", GAME_CAR},
    {"", "CombatAStar", "doors", ASTAR_DOORS},
    {"", "CombatAStar", "targetableDoors", ASTAR_TARGETABLE_DOORS},
    {"", "LevelInfo", "destructableCover", LEVEL_COVER},
    {"", "LevelInfo", "gridBlockers", LEVEL_GRID_BLOCKERS},
    {"", "GridBlocker", "cachedNodes", GRID_CACHED_NODES},
    {"", "DestructableCover", "cachedNodes", COVER_CACHED_NODES},
};

int wl3_cpg_probe_bind(void) {
    Il2CppClass *astar, *mob;
    if (bound) return 1;
    astar = wl3_class("", "CombatAStar");
    mob = wl3_class("", "Mob");
    level_class = wl3_class("", "LevelInfo");
    has_class = wl3_class("", "Has");
    npc_class = wl3_class("", "Npc");
    class_of = (Il2CppClass * (*)(Il2CppObject *)) wl3_il2cpp_export("il2cpp_object_get_class");
    assignable = (bool (*)(Il2CppClass *, Il2CppClass *))wl3_il2cpp_export("il2cpp_class_is_assignable_from");
    netid_m = wl3_method(wl3_class("UnityEngine.Networking", "NetworkBehaviour"), "get_netId", 0);
    by_position_m = wl3_ui_method_rva(astar, "GetNodeByPosition", 0x1033920);
    by_id_m = wl3_ui_method_rva(astar, "GetNodeById", 0x1033870);
    square_m = wl3_ui_method_rva(mob, "GetCurrentSquare", 0x820E50);
    blocks_grid_m = wl3_ui_method_rva(wl3_class("", "DestructableCover"), "BlocksGrid", 0x10F5A30);
    destroyed_m = wl3_ui_method_rva(wl3_class("", "TargetableNonMob"), "IsDestroyed", 0x997D00);
    door_closed_m = wl3_ui_method_rva(wl3_class("", "InteractableDoor"), "IsClosed", 0xC5CB00);
    game_object_m = wl3_method(wl3_class("UnityEngine", "Component"), "get_gameObject", 0);
    active_m = wl3_method(wl3_class("UnityEngine", "GameObject"), "get_activeInHierarchy", 0);
    bound = level_class && has_class && npc_class && class_of && assignable && netid_m && by_position_m && by_id_m && square_m && blocks_grid_m && destroyed_m &&
            door_closed_m && game_object_m && active_m && wl3_check_offsets(probe_offsets, WL3_COUNT(probe_offsets));
    return bound;
}

static void *invoke(const MethodInfo *m, void *self, void **args) {
    void *out = NULL;
    return m && self && wl3_ui_invoke_quiet(m, self, args, &out) ? out : NULL;
}
static bool yes(void *boxed) {
    bool *p = wl3_ui_unbox(boxed);
    return p && *p;
}
wl3_cpg_ref wl3_cpg_probe_ref(void *mob) {
    wl3_cpg_ref r = {WL3_CPG_REF_NONE, 0};
    uint32_t *net;
    if (!mob) return r;
    net = wl3_ui_unbox(invoke(netid_m, mob, NULL));
    r.kind = net && *net ? WL3_CPG_REF_NET : WL3_CPG_REF_GONE;
    r.net = net ? *net : 0;
    return r;
}
void *wl3_cpg_probe_node_at(const float pos[3]) {
    bool closest = true;
    float p[3];
    void *args[2] = {p, &closest};
    if (!bound || !pos) return NULL;
    memcpy(p, pos, sizeof(p));
    return invoke(by_position_m, wl3_ui_singleton("", "CombatAStar"), args);
}
static void *node_by_id(void *astar, int x, int z) {
    void *args[2] = {&x, &z};
    return invoke(by_id_m, astar, args);
}
static bool active(void *component) { return yes(invoke(active_m, invoke(game_object_m, component, NULL), NULL)); }
static bool is_npc(void *mob) {
    Il2CppClass *c = class_of((Il2CppObject *)mob);
    return c && assignable(npc_class, c);
}

static int array_length(void *a) {
    uintptr_t n = a ? F(uintptr_t, a, ARRAY_LENGTH) : 0;
    return n > MAX_ARRAY ? 0 : (int)n;
}
static void *array_item(void *a, int i) { return F(void *, a, ARRAY_ITEMS + (size_t)i * sizeof(void *)); }
static bool array_has(void *a, const void *item) {
    for (int i = 0, n = array_length(a); i < n; ++i)
        if (array_item(a, i) == item) return true;
    return false;
}
static int list_length(void *list) {
    int n = list ? F(int, list, LIST_SIZE) : 0, cap = list ? array_length(F(void *, list, LIST_ITEMS)) : 0;
    return n < 0 ? 0 : n > cap ? cap : n;
}
static void *list_item(void *list, int i) { return array_item(F(void *, list, LIST_ITEMS), i); }

typedef struct {
    void *dict;
    const MethodInfo *has, *get;
} lookup;
static lookup lookup_of(void *dict) {
    lookup l = {dict, NULL, NULL};
    if (dict) {
        l.has = wl3_ui_method(dict, "ContainsKey", 1);
        l.get = wl3_ui_method(dict, "get_Item", 1);
    }
    return l;
}
typedef enum { FOUND_NO, FOUND_YES, FOUND_UNREAD } found;
static found find(const lookup *l, void *key, void **value) {
    void *args[1] = {key}, *has;
    if (value) *value = NULL;
    if (!l->dict || !l->has || !(has = invoke(l->has, l->dict, args))) return FOUND_UNREAD;
    if (!yes(has)) return FOUND_NO;
    if (value && !(l->get && wl3_ui_invoke_quiet(l->get, l->dict, args, value))) return FOUND_UNREAD;
    return FOUND_YES;
}

typedef struct {
    void *square;
    wl3_cpg_ref ref;
} downed_pc;
typedef struct {
    void *astar;
    lookup closed, passable, sizes, located, doors, targetable_doors;
    bool path_through, level_read, cut;
    downed_pc downed[MAX_DOWNED];
    int downed_count;
    void *covers[MAX_BLOCKERS], *grids[MAX_BLOCKERS];
    int cover_count, grid_count;
} probe_ctx;

static void *square_of(void *mob) {
    bool queued = true;
    void *args[1] = {&queued}, *square = invoke(square_m, mob, args);
    return square ? square : F(void *, mob, MOB_CURRENT_SQUARE);
}
static void read_party(probe_ctx *c, void *builder) {
    void *game = wl3_ui_singleton("", "Game"), *pcs = game ? F(void *, game, GAME_PCS) : NULL, *pc;
    bool has_car = false;
    if (!wl3_static_get(has_class, "<Car>k__BackingField", &has_car)) has_car = false;
    c->path_through = builder && wl3_cpg_path_through(has_car, game && builder == F(void *, game, GAME_CAR), is_npc(builder), F(bool, builder, MOB_PATH_THROUGH));
    for (int i = 0, n = list_length(pcs); i < n; ++i)
        if ((pc = list_item(pcs, i)) != NULL && F(unsigned char, pc, MOB_STATE) == WL3_CPG_STATE_UNCONSCIOUS) {
            if (c->downed_count == MAX_DOWNED) {
                c->cut = true;
                break;
            }
            c->downed[c->downed_count].square = square_of(pc);
            c->downed[c->downed_count++].ref = wl3_cpg_probe_ref(pc);
        }
}
static void keep_nodes(probe_ctx *c, void **list, int *count, void *nodes) {
    if (!nodes) return;
    if (*count == MAX_BLOCKERS) {
        c->cut = true;
        return;
    }
    list[(*count)++] = nodes;
}
static void read_level(probe_ctx *c) {
    void *level = NULL, *items, *o;
    c->level_read = true;
    if (!wl3_static_get(level_class, "Current", &level) || !level) return;
    items = F(void *, level, LEVEL_COVER);
    for (int i = 0, n = array_length(items); i < n; ++i)
        if ((o = array_item(items, i)) && active(o) && !yes(invoke(destroyed_m, o, NULL)) && yes(invoke(blocks_grid_m, o, NULL)))
            keep_nodes(c, c->covers, &c->cover_count, F(void *, o, COVER_CACHED_NODES));
    items = F(void *, level, LEVEL_GRID_BLOCKERS);
    for (int i = 0, n = array_length(items); i < n; ++i)
        if ((o = array_item(items, i)) && active(o)) keep_nodes(c, c->grids, &c->grid_count, F(void *, o, GRID_CACHED_NODES));
}
static bool in_any(void *const *arrays, int count, const void *node) {
    for (int i = 0; i < count; ++i)
        if (array_has(arrays[i], node)) return true;
    return false;
}

static wl3_cpg_cell_state closed_state(probe_ctx *c, void *node) {
    void *value;
    switch (find(&c->closed, node, &value)) {
    case FOUND_NO: return WL3_CPG_CELL_OPEN;
    case FOUND_YES: return yes(value) ? WL3_CPG_CELL_OCCUPIED : WL3_CPG_CELL_BLOCKED;
    case FOUND_UNREAD: break;
    }
    return WL3_CPG_CELL_UNREAD;
}
static void facts_at(probe_ctx *c, void *node, wl3_cpg_cell_state state, wl3_cpg_facts *f) {
    void *mob, *door;
    memset(f, 0, sizeof(*f));
    if (state == WL3_CPG_CELL_OCCUPIED) {
        switch (find(&c->located, node, &mob)) {
        case FOUND_YES:
            if (!mob) break;
            f->located = true;
            f->located_mob = wl3_cpg_probe_ref(mob);
            f->located_shape = F(int, mob, MOB_SQUARE_SHAPE);
            break;
        case FOUND_UNREAD: f->located_unread = true; break;
        case FOUND_NO: break;
        }
    }
    if (state == WL3_CPG_CELL_BLOCKED) {
        if (!c->level_read) read_level(c);
        f->cover = in_any(c->covers, c->cover_count, node);
        f->grid_blocker = in_any(c->grids, c->grid_count, node);
        f->closed_door = find(&c->doors, node, &door) == FOUND_YES && door && active(door) && yes(invoke(door_closed_m, door, NULL));
        f->targetable_door =
            find(&c->targetable_doors, node, &door) == FOUND_YES && door && active(door) && !yes(invoke(destroyed_m, door, NULL));
    }
}
static void read_cell(probe_ctx *c, void *node, wl3_cpg_cell *cell) {
    void *size;
    wl3_cpg_facts f;
    memset(cell, 0, sizeof(*cell));
    memset(&f, 0, sizeof(f));
    if (!node) {
        cell->state = WL3_CPG_CELL_NO_NODE;
        cell->cause = wl3_cpg_explain(cell->state, &f, c->path_through);
        return;
    }
    cell->state = closed_state(c, node);
    if (find(&c->sizes, node, &size) == FOUND_YES && wl3_ui_unbox(size)) {
        cell->size_known = true;
        cell->size = *(int *)wl3_ui_unbox(size);
    }
    cell->passable = find(&c->passable, node, NULL) == FOUND_YES;
    for (int i = 0; i < c->downed_count && !cell->downed; ++i)
        if (c->downed[i].square == node) {
            cell->downed = true;
            cell->downed_pc = c->downed[i].ref;
        }
    facts_at(c, node, cell->state, &f);
    cell->cause = wl3_cpg_explain(cell->state, &f, c->path_through);
}

void wl3_cpg_probe(void *zone, void *node, int shape, const wl3_cpg_built *built, wl3_cpg_footprint *out) {
    static probe_ctx c;
    int r = wl3_cpg_radius(shape);
    memset(out, 0, sizeof(*out));
    out->radius = r;
    out->size_needed = wl3_cpg_size_needed(shape);
    if (!node) return;
    out->found = true;
    out->x = F(int, node, NODE_ID);
    out->z = F(int, node, NODE_ID + 4);
    memset(&c, 0, sizeof(c));
    if (bound && zone) {
        c.astar = wl3_ui_singleton("", "CombatAStar");
        c.closed = lookup_of(F(void *, zone, ASTAR_CLOSED));
        c.passable = lookup_of(F(void *, zone, ASTAR_PASSABLE));
        c.sizes = lookup_of(F(void *, zone, ASTAR_SIZES));
        c.located = lookup_of(F(void *, zone, ASTAR_LOCATIONS));
        c.doors = lookup_of(c.astar ? F(void *, c.astar, ASTAR_DOORS) : NULL);
        c.targetable_doors = lookup_of(c.astar ? F(void *, c.astar, ASTAR_TARGETABLE_DOORS) : NULL);
        read_party(&c, built && built->known ? built->mob : F(void *, zone, ASTAR_LAST_CLOSED));
    }
    for (int dz = -r; dz <= r; ++dz)
        for (int dx = -r; dx <= r; ++dx) {
            wl3_cpg_cell *cell = &out->cell[dz + r][dx + r];
            if (!bound || !zone) {
                wl3_cpg_facts none;
                memset(&none, 0, sizeof(none));
                cell->state = WL3_CPG_CELL_UNREAD;
                cell->cause = wl3_cpg_explain(cell->state, &none, false);
                continue;
            }
            read_cell(&c, dx || dz ? node_by_id(c.astar, out->x + dx, out->z + dz) : node, cell);
        }
    out->cut = c.cut;
}

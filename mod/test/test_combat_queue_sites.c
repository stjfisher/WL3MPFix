/* combat_queue's site tables (the command paths and the gates) and the decoders' schemas against them. With --json it
 * prints the tables for the build-time scan (mod/tools/verify_command_sites.py), which checks them against the binary. */
#include "../src/features/combat_queue_sites.h"
#include "../src/features/combat_queue_args.h"
#include <stdio.h>
#include <string.h>

static int failures, checks;
#define CHECK(expr) do { ++checks; if (!(expr)) { printf("FAIL combat_queue_sites %s (line %d)\n", #expr, __LINE__); ++failures; } } while (0)

static void string(const char *s) {
    putchar('"');
    for (; *s; ++s) {
        if (*s == '"' || *s == '\\') putchar('\\');
        putchar(*s);
    }
    putchar('"');
}
static void json(void) {
    printf("{\"rows\":[");
    for (size_t i = 0; i < wl3_cq_row_count; ++i) {
        const wl3_cq_row *r = &wl3_cq_rows[i];
        printf("%s{\"rva\":%u,\"kind\":\"%s\",\"target\":", i ? "," : "", r->rva, r->jump ? "jmp" : "call");
        string(r->target);
        printf(",\"caller\":");
        string(r->caller);
        printf(",\"class\":\"%s\"}", wl3_cq_row_class_name(r->klass));
    }
    printf("],\"entries\":[");
    for (size_t i = 0; i < wl3_cq_entry_count; ++i) {
        const wl3_cq_entry *e = &wl3_cq_entries[i];
        printf("%s{\"name\":", i ? "," : "");
        string(e->name);
        printf(",\"rva\":%u,\"class\":\"%s\",\"reads\":", e->rva, wl3_cq_entry_class_name(e->klass));
        string(e->reads);
        printf("}");
    }
    printf("],\"exceptions\":[");
    for (size_t i = 0; i < wl3_cq_body_exception_count; ++i) {
        printf("%s{\"caller\":", i ? "," : "");
        string(wl3_cq_body_exceptions[i].caller);
        printf(",\"body\":");
        string(wl3_cq_body_exceptions[i].body);
        printf("}");
    }
    printf("],\"senders\":[");
    for (size_t i = 0; i < wl3_cq_other_sender_count; ++i) {
        if (i) putchar(',');
        string(wl3_cq_other_senders[i]);
    }
    printf("],\"hooked_calls\":[");
    for (size_t i = 0; i < wl3_cq_hooked_call_count; ++i) {
        printf("%s{\"name\":", i ? "," : "");
        string(wl3_cq_hooked_calls[i].name);
        printf(",\"rva\":%u}", wl3_cq_hooked_calls[i].rva);
    }
    printf("],\"gates\":[");
    for (int g = 0; g < WL3_CQ_GATES; ++g) {
        const wl3_cq_gate *gate = &wl3_cq_gates[g];
        printf("%s{\"method\":", g ? "," : "");
        string(gate->method);
        printf(",\"rva\":%u,\"kind\":\"%s\",\"rows\":[", gate->rva, wl3_cq_gate_kind_name(gate->kind));
        for (size_t i = 0; i < gate->count; ++i) {
            const wl3_cq_gate_row *r = &gate->rows[i];
            printf("%s{\"rva\":%u,\"kind\":\"%s\",\"caller\":", i ? "," : "", r->rva, r->jump ? "jmp" : "call");
            string(r->caller);
            printf(",\"class\":\"%s\"}", wl3_cq_gate_class_name(r->klass));
        }
        printf("]}");
    }
    printf("],\"add_action\":%u}\n", WL3_CQ_ADD_ACTION_RVA);
}

static void rows(void) {
    size_t per[WL3_CQ_ROW_KINDS] = {0}, jumps = 0;
    for (size_t i = 0; i < wl3_cq_row_count; ++i) {
        const wl3_cq_row *r = &wl3_cq_rows[i];
        if (i) CHECK(wl3_cq_rows[i - 1].rva < r->rva);
        CHECK(r->klass >= 0 && r->klass < WL3_CQ_ROW_KINDS && !strncmp(r->target, "CallCmd", 7) && r->caller && strstr(r->caller, "$$"));
        ++per[r->klass];
        if (r->jump) {
            ++jumps;
            CHECK(wl3_cq_row_jumping(r->rva) == r && !wl3_cq_row_returning(r->target, r->rva + 5));
        } else {
            CHECK(wl3_cq_row_returning(r->target, r->rva + 5) == r && !wl3_cq_row_jumping(r->rva));
            CHECK(!wl3_cq_row_returning(r->target, r->rva + 4) && !wl3_cq_row_returning("CallCmdNone", r->rva + 5));
        }
    }
    /* GameAssembly.dll 1.6.9 has 207 sites, 27 the players' clicks (5 of them tail jumps) */
    CHECK(wl3_cq_row_count == 207 && per[WL3_CQ_ROW_HOST_UI] == 27 && per[WL3_CQ_ROW_HOST_AI] == 38 && per[WL3_CQ_ROW_SCRIPT] == 41);
    CHECK(per[WL3_CQ_ROW_OUT_OF_COMBAT] == 52 && per[WL3_CQ_ROW_INVENTORY] == 18 && per[WL3_CQ_ROW_EQUIPMENT] == 10 && per[WL3_CQ_ROW_MOVE] == 8);
    CHECK(per[WL3_CQ_ROW_FACING] == 5 && per[WL3_CQ_ROW_END_TURN] == 5 && per[WL3_CQ_ROW_CLIENT_ONLY] == 2 && per[WL3_CQ_ROW_CONVERSATION_JOIN] == 1);
    {
        size_t ui_jumps = 0;
        for (size_t i = 0; i < wl3_cq_row_count; ++i) ui_jumps += wl3_cq_rows[i].jump && wl3_cq_rows[i].klass == WL3_CQ_ROW_HOST_UI;
        CHECK(ui_jumps == 5 && jumps >= ui_jumps);
    }
    CHECK(wl3_cq_row_jumping(0) == NULL && wl3_cq_row_returning("CallCmdAttack", 0) == NULL);
    for (size_t i = 0; i < wl3_cq_row_count; ++i)
        if (wl3_cq_rows[i].klass == WL3_CQ_ROW_HOST_UI) {
            bool hooked = false;
            for (size_t k = 0; k < wl3_cq_hooked_call_count; ++k) hooked |= !strcmp(wl3_cq_hooked_calls[k].name, wl3_cq_rows[i].target);
            CHECK(hooked);
        }
    CHECK(!strcmp(wl3_cq_row_class_name(WL3_CQ_ROW_HOST_UI), "host-ui") && !strcmp(wl3_cq_row_class_name(WL3_CQ_ROW_KINDS), "?"));
}

static void entries(void) {
    size_t per[WL3_CQ_ENTRY_END_TURN + 1] = {0};
    for (size_t i = 0; i < wl3_cq_entry_count; ++i) {
        const wl3_cq_entry *e = &wl3_cq_entries[i];
        if (i) CHECK(strcmp(wl3_cq_entries[i - 1].name, e->name) < 0);
        CHECK(e->klass >= WL3_CQ_ENTRY_HOLD && e->klass <= WL3_CQ_ENTRY_END_TURN && e->why && *e->why);
        CHECK((e->klass <= WL3_CQ_ENTRY_GRANT) == (*e->reads != 0));
        CHECK(wl3_cq_entry_named(e->name) == e);
        ++per[e->klass];
    }
    CHECK(wl3_cq_entry_count == 131 && per[WL3_CQ_ENTRY_HOLD] == 14 && per[WL3_CQ_ENTRY_MOVE] == 2 && per[WL3_CQ_ENTRY_CHANGE] == 5 &&
          per[WL3_CQ_ENTRY_TAKEN] == 1 && per[WL3_CQ_ENTRY_GRANT] == 2);
    CHECK(per[WL3_CQ_ENTRY_END_TURN] == 1 && per[WL3_CQ_ENTRY_PASS] == 106 && !wl3_cq_entry_named("None"));
    CHECK(!strcmp(wl3_cq_entry_class_name(WL3_CQ_ENTRY_PASS), "pass") && !strcmp(wl3_cq_entry_class_name(WL3_CQ_ENTRY_TAKEN), "taken") &&
          !strcmp(wl3_cq_entry_class_name(WL3_CQ_ENTRY_GRANT), "grant") && !strcmp(wl3_cq_entry_class_name(9), "?"));
}

/* Each decoder follows its entry's reader calls: the whole list for a full schema, a prefix of it otherwise; and the
 * schema's class and kind agree with the entry's. */
static void schemas(void) {
    for (int id = 0; id < WL3_CQ_E_COUNT; ++id) {
        const wl3_cq_schema *s = wl3_cq_schema_of(id);
        const wl3_cq_entry *e = wl3_cq_entry_named(s->name);
        char reads[512];
        size_t used = 0;
        reads[0] = 0;
        CHECK(e != NULL);
        if (!e) continue;
        for (unsigned f = 0; f < s->count; ++f)
            used += (size_t)snprintf(reads + used, sizeof(reads) - used, "%s%s", f ? " " : "", wl3_cq_field_reader(s->field[f]));
        if (s->full) CHECK(!strcmp(reads, e->reads));
        else CHECK(!strncmp(reads, e->reads, used) && (e->reads[used] == ' ') && strlen(e->reads) > used);
        CHECK(wl3_cq_entry_held(id) == (e->klass == WL3_CQ_ENTRY_HOLD));
        if (!wl3_cq_entry_held(id)) {
            CHECK((s->change == WL3_CQ_CHANGE_MOVE) == (e->klass == WL3_CQ_ENTRY_MOVE));
            CHECK((s->change == WL3_CQ_CHANGE_TAKEN) == (e->klass == WL3_CQ_ENTRY_TAKEN));
            CHECK((s->change == WL3_CQ_CHANGE_GRANT) == (e->klass == WL3_CQ_ENTRY_GRANT));
        } else {
            char call[80];
            snprintf(call, sizeof(call), "CallCmd%s", s->name);
            CHECK(!strcmp(wl3_cq_hooked_calls[id].name, call));
        }
        CHECK(wl3_cq_entry_held(id) ? s->klass < WL3_CQ_CLASSES : s->klass == WL3_CQ_CLASSES);
        CHECK(!s->melee || s->weapon);
        CHECK(!s->weapon || (s->ability < 0 && (((s->klass == WL3_CQ_ATTACK || s->klass == WL3_CQ_MELEE_WALK) && s->target >= 0) ||
                                                (s->klass == WL3_CQ_AREA && s->aim >= 0))));
        CHECK(s->aim < 0 || (s->weapon && s->field[s->aim] == WL3_CQ_F_VECTOR3));
        CHECK(s->slot < 0 || (s->klass == WL3_CQ_ITEM && s->ability >= 0 && s->field[s->slot] == WL3_CQ_F_PACKED32));
        CHECK(s->klass != WL3_CQ_ITEM || s->slot >= 0);
        CHECK(s->character >= 0 && (unsigned)s->character < s->count && s->field[s->character] == WL3_CQ_F_GAME_OBJECT);
        CHECK(s->target < 0 || s->field[s->target] == WL3_CQ_F_GAME_OBJECT);
        CHECK(s->ability < 0 || s->field[s->ability] == WL3_CQ_F_PACKED32);
    }
    CHECK(wl3_cq_schema_of(-1) == NULL && wl3_cq_schema_of(WL3_CQ_E_COUNT) == NULL);
    for (size_t i = 0; i < wl3_cq_entry_count; ++i)
        if (wl3_cq_entries[i].klass <= WL3_CQ_ENTRY_GRANT) {
            bool found = false;
            for (int id = 0; id < WL3_CQ_E_COUNT; ++id) found |= !strcmp(wl3_cq_schema_of(id)->name, wl3_cq_entries[i].name);
            CHECK(found);
        }
}

/* Each gate's rows sorted and found by their return address (a call) or not at all (a jump), End Turn's the action
 * bar's one passing row, the equip check reached under an equip's apply only through Equipment.OnClientEquip, whose own
 * callers are the apply rows, the patched calls only where combat_queue patches them. */
static size_t rows_of(int gate, wl3_cq_gate_class klass) {
    size_t n = 0;
    for (size_t i = 0; i < wl3_cq_gates[gate].count; ++i) n += wl3_cq_gates[gate].rows[i].klass == klass;
    return n;
}
static void gates(void) {
    for (int g = 0; g < WL3_CQ_GATES; ++g) {
        const wl3_cq_gate *gate = &wl3_cq_gates[g];
        CHECK(gate->method && strstr(gate->method, "$$") && gate->rva && gate->count > 0);
        for (size_t i = 0; i < gate->count; ++i) {
            const wl3_cq_gate_row *r = &gate->rows[i];
            if (i) CHECK(gate->rows[i - 1].rva < r->rva);
            CHECK(r->klass >= 0 && r->klass < WL3_CQ_GATE_CLASSES && strcmp(wl3_cq_gate_class_name(r->klass), "?") && strstr(r->caller, "$$"));
            CHECK(r->jump ? wl3_cq_gate_returning(g, r->rva + 5) == NULL : wl3_cq_gate_returning(g, r->rva + 5) == r);
            CHECK(!wl3_cq_gate_returning(g, r->rva + 4) && (r->klass == WL3_CQ_GATE_PATCHED) == (gate->kind == WL3_CQ_PATCHED_CALLS));
            if (r->klass == WL3_CQ_GATE_THROUGH) {
                bool listed = false;
                for (int k = 0; k < WL3_CQ_GATES; ++k) listed |= k != g && !strcmp(wl3_cq_gates[k].method, r->caller);
                CHECK(listed);
            }
        }
    }
    CHECK(wl3_cq_gates[WL3_CQ_GID_CAN_COMMAND].count == 3 && wl3_cq_gates[WL3_CQ_GID_CAN_ACTIVATE].count == 11 &&
          wl3_cq_gates[WL3_CQ_GID_EQUIP_BLOCKED].count == 15 && wl3_cq_gates[WL3_CQ_GID_CAN_EQUIP].count == 6);
    CHECK(wl3_cq_gates[WL3_CQ_GID_CAN_EQUIP_ITEM].count == 1 && wl3_cq_gates[WL3_CQ_GID_SWAP].count == 3 &&
          wl3_cq_gates[WL3_CQ_GID_APPLY_MODS].count == 2);
    CHECK(wl3_cq_gates[WL3_CQ_GID_CLIENT_EQUIP].kind == WL3_CQ_HOOKED && wl3_cq_gates[WL3_CQ_GID_CLIENT_EQUIP].rva == 0xCCC770 &&
          wl3_cq_gates[WL3_CQ_GID_CLIENT_EQUIP_ITEM].kind == WL3_CQ_SCANNED);
    CHECK(rows_of(WL3_CQ_GID_CAN_ACTIVATE, WL3_CQ_GATE_END_TURN) == 1 && wl3_cq_gate_returning(WL3_CQ_GID_CAN_ACTIVATE, 0x95A9A6)->klass == WL3_CQ_GATE_END_TURN);
    CHECK(rows_of(WL3_CQ_GID_EQUIP_BLOCKED, WL3_CQ_GATE_THROUGH) == 1 && rows_of(WL3_CQ_GID_CAN_EQUIP, WL3_CQ_GATE_THROUGH) == 2);
    CHECK(rows_of(WL3_CQ_GID_CLIENT_EQUIP, WL3_CQ_GATE_THROUGH) == 1 && rows_of(WL3_CQ_GID_CLIENT_EQUIP, WL3_CQ_GATE_APPLY) + 1 == wl3_cq_gates[WL3_CQ_GID_CLIENT_EQUIP].count &&
          rows_of(WL3_CQ_GID_CLIENT_EQUIP_ITEM, WL3_CQ_GATE_APPLY) == wl3_cq_gates[WL3_CQ_GID_CLIENT_EQUIP_ITEM].count);
    for (int g = 0; g < WL3_CQ_GATES; ++g)
        if (g != WL3_CQ_GID_CLIENT_EQUIP && g != WL3_CQ_GID_CLIENT_EQUIP_ITEM) CHECK(rows_of(g, WL3_CQ_GATE_APPLY) == 0);
    CHECK(rows_of(WL3_CQ_GID_APPLY_MODS, WL3_CQ_GATE_PATCHED) == 2);
    CHECK(wl3_cq_gate_returning(-1, 0) == NULL && wl3_cq_gate_returning(WL3_CQ_GATES, 0) == NULL && !strcmp(wl3_cq_gate_class_name(WL3_CQ_GATE_CLASSES), "?"));
    CHECK(!strcmp(wl3_cq_gate_kind_name(WL3_CQ_HOOKED), "hooked") && !strcmp(wl3_cq_gate_kind_name(9), "?"));
}

int main(int argc, char **argv) {
    setvbuf(stdout, NULL, _IONBF, 0);
    if (argc == 2 && !strcmp(argv[1], "--json")) {
        json();
        return 0;
    }
    rows();
    entries();
    schemas();
    gates();
    CHECK(wl3_cq_hooked_call_count == 14 && wl3_cq_body_exception_count == 4 && wl3_cq_other_sender_count == 24);
    if (failures) return 1;
    printf("PASS combat_queue_sites (%d checks): %zu calls and jumps into CallCmd* sorted and classified (27 the players' clicks, "
           "5 of them tail jumps, each into a hooked method), calls found by their return address and jumps at their site; "
           "%zu InvokeCmdCmd* entries classified; each of the 24 decoders follows its entry's reader calls; the %d gates' callers "
           "sorted and classified (End Turn's the one passing row, the equip check's apply-time path only through OnClientEquip, whose callers are each an apply)\n",
           checks, wl3_cq_row_count, wl3_cq_entry_count, WL3_CQ_GATES);
    return 0;
}

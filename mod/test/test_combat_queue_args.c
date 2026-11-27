/* combat_queue's decoders of guests' commands (combat_queue_args.c), fed by a writer that follows UNET's NetworkWriter
 * encodings: each of the 24 entry schemas, the character alone, every packed lead byte, truncation and trailing bytes.
 * The schemas themselves are checked against the entries' reader calls by test_combat_queue_sites and the build's binary
 * scan. */
#include "../src/features/combat_queue_args.h"
#include <stdio.h>
#include <string.h>

static int failures, checks;
static const char *scenario;
#define CHECK(expr) do { ++checks; if (!(expr)) { printf("FAIL combat_queue_args %s: %s (line %d)\n", scenario, #expr, __LINE__); ++failures; } } while (0)

typedef struct { unsigned char b[1024]; size_t n; } writer;
static void byte(writer *w, unsigned v) { w->b[w->n++] = (unsigned char)v; }
static void le(writer *w, uint64_t v, unsigned bytes) {
    for (unsigned i = 0; i < bytes; ++i) byte(w, (unsigned)(v >> (8 * i)) & 0xFFu);
}
/* NetworkWriter.WritePackedUInt32 / WritePackedUInt64 */
static void packed(writer *w, uint64_t v, bool wide) {
    if (v <= 240) byte(w, (unsigned)v);
    else if (v <= 2287) {
        byte(w, (unsigned)((v - 240) / 256 + 241));
        byte(w, (unsigned)((v - 240) % 256));
    } else if (v <= 67823) {
        byte(w, 249);
        byte(w, (unsigned)((v - 2288) / 256));
        byte(w, (unsigned)((v - 2288) % 256));
    } else if (v <= 16777215) {
        byte(w, 250);
        le(w, v, 3);
    } else if (!wide || v <= 0xFFFFFFFFull) {
        byte(w, 251);
        le(w, v, 4);
    } else {
        unsigned bytes = v <= 0xFFFFFFFFFFull ? 5 : v <= 0xFFFFFFFFFFFFull ? 6 : v <= 0xFFFFFFFFFFFFFFull ? 7 : 8;
        byte(w, 247 + bytes);
        le(w, v, bytes);
    }
}
/* One message for a schema: character, target and ability where the schema has them, `objects` GameObjects in an array
 * field, big for every other packed field, and each Vector3 told apart by its x. */
static writer message(const wl3_cq_schema *s, uint32_t character, uint32_t target, uint32_t ability, unsigned objects, uint64_t big) {
    writer w;
    memset(&w, 0, sizeof(w));
    for (unsigned i = 0; i < s->count; ++i) {
        int at = (int)i;
        switch (s->field[i]) {
        case WL3_CQ_F_GAME_OBJECT: packed(&w, at == s->character ? character : at == s->target ? target : 77u, false); break;
        case WL3_CQ_F_BOOLEAN: byte(&w, 1); break;
        case WL3_CQ_F_INT32:
        case WL3_CQ_F_SINGLE: le(&w, 0x3F800000u, 4); break;
        case WL3_CQ_F_VECTOR3: le(&w, 0x3F800000u + i, 4); le(&w, 0, 4); le(&w, 0xBF800000u, 4); break;
        case WL3_CQ_F_PACKED32: packed(&w, at == s->ability ? ability : (uint32_t)big, false); break;
        case WL3_CQ_F_PACKED64: packed(&w, big, true); break;
        case WL3_CQ_F_GAME_OBJECTS:
            le(&w, objects, 2);
            for (unsigned k = 0; k < objects; ++k) packed(&w, 1000u + k * 977u, false);
            break;
        }
    }
    return w;
}
static bool has(const wl3_cq_schema *s, wl3_cq_field f) {
    for (unsigned i = 0; i < s->count; ++i)
        if (s->field[i] == f) return true;
    return false;
}

static void every_schema(void) {
    for (int id = 0; id < WL3_CQ_E_COUNT; ++id) {
        const wl3_cq_schema *s = wl3_cq_schema_of(id);
        writer w = message(s, 3001, 3002, 12345678, 3, 99);
        wl3_cq_args a;
        scenario = s->name;
        memset(&a, 0, sizeof(a));
        CHECK(wl3_cq_decode_args(id, w.b, w.n, &a));
        CHECK(a.character == 3001 && a.used == w.n);
        CHECK(a.target == (s->target >= 0 ? 3002u : 0u) && a.ability == (s->ability >= 0 ? 12345678u : 0u));
        CHECK(a.array_count == (has(s, WL3_CQ_F_GAME_OBJECTS) ? 3u : 0u) && a.slot == (s->slot >= 0 ? 99u : 0u));
        {
            uint32_t x;
            memcpy(&x, &a.aim[0], sizeof(x));
            CHECK(s->aim < 0 ? x == 0 && a.aim[2] == 0.0f : x == 0x3F800000u + (uint32_t)s->aim && a.aim[1] == 0.0f && a.aim[2] == -1.0f);
        }
        /* every shorter message fails; a byte more fails only when the whole message is checked */
        for (size_t cut = 0; cut < w.n; ++cut) CHECK(!wl3_cq_decode_args(id, w.b, cut, &a));
        w.b[w.n++] = 0;
        CHECK(wl3_cq_decode_args(id, w.b, w.n, &a) == !s->full);
        scenario = "the character alone: read from the fields up to it, whatever follows";
        {
            writer whole = message(s, 3001, 3002, 12345678, 3, 99), upto = message(s, 3001, 3002, 12345678, 3, 99);
            uint32_t character = 0;
            size_t end = 0;
            for (size_t cut = 0; cut <= whole.n && !end; ++cut)
                if (wl3_cq_decode_character(id, whole.b, cut, &character)) end = cut;
            CHECK(end > 0 && character == 3001 && wl3_cq_decode_character(id, w.b, w.n, &character) && character == 3001);
            CHECK((end < whole.n) == ((unsigned)s->character + 1u < s->count));
            upto.n = end;
            CHECK(wl3_cq_decode_character(id, upto.b, upto.n, &character) && !wl3_cq_decode_args(id, upto.b, upto.n, &a) == (end < whole.n));
        }
        scenario = "a message without its character (net id 0) doesn't decode";
        w = message(s, 0, 3002, 1, 0, 0);
        CHECK(!wl3_cq_decode_args(id, w.b, w.n, &a));
        {
            uint32_t character = 7;
            CHECK(!wl3_cq_decode_character(id, w.b, w.n, &character) && character == 7);
        }
    }
}

static void lead_bytes(void) {
    static const uint64_t values32[] = {0, 1, 240, 241, 2287, 2288, 67823, 67824, 16777215, 16777216, 0xFFFFFFFFu};
    static const uint64_t values64[] = {0, 240, 2287, 67823, 16777215, 0xFFFFFFFFull, 0x100000000ull, 0xFFFFFFFFFFull, 0x10000000000ull,
                                        0xFFFFFFFFFFFFull, 0x1000000000000ull, 0xFFFFFFFFFFFFFFull, 0x100000000000000ull, UINT64_MAX};
    const wl3_cq_schema *attack = wl3_cq_schema_of(WL3_CQ_E_ATTACK), *ability = wl3_cq_schema_of(WL3_CQ_E_ABILITY_ATTACK);
    wl3_cq_args a;
    scenario = "lead bytes: a net id or an ability hash of every packed length decodes to its value";
    for (size_t i = 0; i < sizeof(values32) / sizeof(values32[0]); ++i) {
        uint32_t v = (uint32_t)values32[i];
        writer w = message(attack, v ? v : 1, v, 0, 0, 0);
        CHECK(wl3_cq_decode_args(WL3_CQ_E_ATTACK, w.b, w.n, &a) && a.character == (v ? v : 1) && a.target == v && a.used == w.n);
        w = message(ability, 5, 6, v, 0, 0);
        CHECK(wl3_cq_decode_args(WL3_CQ_E_ABILITY_ATTACK, w.b, w.n, &a) && a.ability == v && a.used == w.n);
    }
    scenario = "lead bytes: an onComplete ticket of every packed length is skipped exactly";
    for (size_t i = 0; i < sizeof(values64) / sizeof(values64[0]); ++i) {
        writer w = message(attack, 5, 6, 0, 0, values64[i]);
        CHECK(wl3_cq_decode_args(WL3_CQ_E_ATTACK, w.b, w.n, &a) && a.used == w.n && a.target == 6);
    }
    scenario = "lead bytes: a u32 lead byte above 251 still reads four more bytes";
    {
        writer w;
        memset(&w, 0, sizeof(w));
        byte(&w, 255);
        le(&w, 0x01020304u, 4);
        CHECK(wl3_cq_decode_args(WL3_CQ_E_RELOAD, w.b, w.n, &a) && a.character == 0x01020304u && a.used == 5);
    }
}

static void arrays(void) {
    const wl3_cq_schema *area = wl3_cq_schema_of(WL3_CQ_E_AREA_ATTACK);
    wl3_cq_args a;
    writer w;
    scenario = "arrays: an empty target list and a long one";
    w = message(area, 9, 0, 0, 0, 1);
    CHECK(wl3_cq_decode_args(WL3_CQ_E_AREA_ATTACK, w.b, w.n, &a) && a.array_count == 0 && a.used == w.n);
    w = message(area, 9, 0, 0, 40, 1);
    CHECK(wl3_cq_decode_args(WL3_CQ_E_AREA_ATTACK, w.b, w.n, &a) && a.array_count == 40 && a.used == w.n);
    scenario = "arrays: a negative count doesn't decode, though the fields after it are all there";
    w = message(area, 9, 0, 0, 0, 1);
    CHECK(w.b[25] == 0 && w.b[26] == 0 && wl3_cq_decode_args(WL3_CQ_E_AREA_ATTACK, w.b, w.n, &a));
    w.b[25] = 0xFF;
    w.b[26] = 0xFF;
    CHECK(!wl3_cq_decode_args(WL3_CQ_E_AREA_ATTACK, w.b, w.n, &a));
    scenario = "arrays: a count longer than its elements doesn't decode";
    memset(&w, 0, sizeof(w));
    packed(&w, 9, false);
    for (int k = 0; k < 24; ++k) byte(&w, 0);
    le(&w, 5, 2);
    packed(&w, 1, false);
    CHECK(!wl3_cq_decode_args(WL3_CQ_E_AREA_ATTACK, w.b, w.n, &a));
}

static void bad_calls(void) {
    wl3_cq_args a;
    unsigned char one = 5;
    scenario = "bad calls: no entry, no bytes";
    CHECK(!wl3_cq_decode_args(-1, &one, 1, &a) && !wl3_cq_decode_args(WL3_CQ_E_COUNT, &one, 1, &a));
    CHECK(!wl3_cq_decode_args(WL3_CQ_E_RELOAD, NULL, 0, &a) && !wl3_cq_decode_args(WL3_CQ_E_RELOAD, NULL, 1, &a));
    CHECK(wl3_cq_decode_args(WL3_CQ_E_RELOAD, &one, 1, &a) && a.character == 5);
    {
        uint32_t character = 0;
        CHECK(!wl3_cq_decode_character(-1, &one, 1, &character) && !wl3_cq_decode_character(WL3_CQ_E_RELOAD, NULL, 1, &character));
        CHECK(!wl3_cq_decode_character(WL3_CQ_E_RELOAD, &one, 0, &character) && wl3_cq_decode_character(WL3_CQ_E_RELOAD, &one, 1, &character) && character == 5);
    }
    scenario = "bad calls: the reader names";
    CHECK(!strcmp(wl3_cq_field_reader(WL3_CQ_F_GAME_OBJECTS), "_ReadArrayGameObject_None") && !strcmp(wl3_cq_field_reader(99), "?"));
}

int main(void) {
    setvbuf(stdout, NULL, _IONBF, 0);
    every_schema();
    lead_bytes();
    arrays();
    bad_calls();
    if (failures) return 1;
    printf("PASS combat_queue_args (%d checks): the 24 entries' messages decode to their character, target, ability hash, "
           "a weapon area's aim, an item's slot and array count, consuming every byte; every shorter message fails, a trailing byte fails where the whole message is "
           "kept; the character alone from the fields up to it; packed values of every lead byte; target arrays (empty, long, "
           "negative, short)\n",
           checks);
    return 0;
}

#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* The return addresses of Npc.TakeDamage_Server's two calls of Npc.StoreAPSpentOutOfCombat (re/xrefs.py). */
#define WL3_OOC_RET_START 0x9527F6u
#define WL3_OOC_RET_JOIN 0x9528E7u
const char *wl3_ooc_caller_name(uint32_t return_rva);

typedef struct {
    const char *name;
    uint32_t net;
    int faction;
    uint32_t npc_net;
    int would_store;
    int kept;
    uint32_t caller_rva; /* 0 outside the GameAssembly image */
    unsigned count;
    bool last;
} wl3_ooc_line;
size_t wl3_ooc_format(char *out, size_t cap, const wl3_ooc_line *line);

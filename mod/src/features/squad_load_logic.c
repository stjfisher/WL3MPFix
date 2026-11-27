/* t43-squad-load pure policy (no game calls). Declarations and rationale: squad_load_api.h. */
#include "squad_load_api.h"
#include <string.h>

static int sq_slot(int faction) { return faction == 0 ? 0 : faction == 1 ? 1 : faction == 232 ? 2 : -1; }

int wl3_sq_effective(int intended, unsigned present) {
    int slot = sq_slot(intended);
    if (slot < 0) return -1;
    return (present & (1u << slot)) ? intended : 0;
}

/* Mirrors the checks an unchanged "everyone pressed Ready" must pass:
 * - own_trade valid() (3 seats): <= 6 PCs, <= 4 created rangers, <= 4 companions, every present seat owns a ranger;
 * - vanilla PartyMemberTrade.IsTradeValid (2 seats): host and client party each have a created ranger, neither
 *   party exceeds 5 in multiplayer (implied: <= 6 PCs and the other present party holds at least one).
 * Evaluated on the owners the party will have once D8 settles (absent owner -> host), because that is the state
 * the players would accept: the screen opens 5 s after the stage, after own_save's 500 ms reconcile. */
int wl3_sq_decide(int show_setting, int local_faction, unsigned present, const wl3_sq_pc *pcs, size_t count,
                  int *settled) {
    size_t i;
    unsigned has_ranger = 0;
    int created = 0, companions = 0, all_settled = 1;
    if (settled) *settled = 0;
    if (show_setting) return WL3_SQ_SETTING;
    if (local_faction != 0) return WL3_SQ_NOT_HOST;
    if (!(present & 1u) || (present & ~7u)) return WL3_SQ_ROSTER;
    if (!pcs || count < 1 || count > 6) return WL3_SQ_PARTY_SIZE;
    for (i = 0; i < count; ++i) {
        int current = pcs[i].current, effective = wl3_sq_effective(pcs[i].intended, present);
        int current_slot = sq_slot(current);
        if (effective < 0 || current_slot < 0) return WL3_SQ_OWNER;
        if (current != effective) {
            /* An absent player's PC still waiting for the D8 hand-over to the host is expected. A present
             * player holding someone else's saved PC is a redistribution the players should see. */
            if (present & (1u << current_slot)) return WL3_SQ_REDISTRIBUTED;
            all_settled = 0;
        }
        if (pcs[i].ranger) { ++created; has_ranger |= 1u << sq_slot(effective); }
        else ++companions;
    }
    if (created > 4 || companions > 4) return WL3_SQ_CAPS;
    if ((has_ranger & present) != present) return WL3_SQ_NO_RANGER;
    if (settled) *settled = all_settled;
    return WL3_SQ_SKIP;
}

const char *wl3_sq_reason_text(int reason) {
    static const char *const text[WL3_SQ_REASON_COUNT] = {
        "skipped: party is valid as saved, same result as everyone pressing Ready",
        "ShowSquadScreenOnLoad=1 (host setting)",
        "not the host",
        "player roster unknown",
        "party size outside 1..6",
        "a character has no player owner",
        "a present player controls another player's saved character (redistributed at load)",
        "more than 4 created rangers or 4 companions",
        "a present player would have no created ranger",
    };
    return reason >= 0 && reason < WL3_SQ_REASON_COUNT ? text[reason] : "unknown";
}

int wl3_sq_parse_flag(const char *text, int *out) {
    size_t n;
    if (!text || !out) return 0;
    while (*text == ' ' || *text == '\t') ++text;
    n = strlen(text);
    while (n && (text[n - 1] == ' ' || text[n - 1] == '\t' || text[n - 1] == '\r' || text[n - 1] == '\n')) --n;
    if (n != 1 || (text[0] != '0' && text[0] != '1')) return 0;
    *out = text[0] - '0';
    return 1;
}

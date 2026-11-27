/* t30-quest-state pure policies (no game calls). Declarations and rationale: quest_api.h. */
#include "quest_api.h"
#include <string.h>

int wl3_topdoc_inconsistent(int offered_quest, int got_enough_antibiotics, int offering_to_join,
                            int parker_dead, int quest_succeeded) {
    return offered_quest == 2 && got_enough_antibiotics == 1 && offering_to_join == 0 &&
           parker_dead != 1 && quest_succeeded == 1;
}

int wl3_quest_parse_flag(const char *text, int *out) {
    if (!text || !out) return 0;
    if (!strcmp(text, "0")) { *out = 0; return 1; }
    if (!strcmp(text, "1")) { *out = 1; return 1; }
    return 0;
}

int wl3_quest_players_ready(int pending_gameplay, int in_gameplay) {
    return pending_gameplay == 0 && in_gameplay > 0;
}

#include "free_attack_swap_logic.h"

wl3_fas_verdict wl3_fas_after_swap(bool pc, bool accepted, bool free_attack) {
    if (!pc) return WL3_FAS_NOT_PC;
    if (!accepted) return WL3_FAS_REFUSED;
    return free_attack ? WL3_FAS_CLEAR : WL3_FAS_NO_FREE_ATTACK;
}
const char *wl3_fas_verdict_name(wl3_fas_verdict v) {
    switch (v) {
    case WL3_FAS_NOT_PC: return "not a Pc";
    case WL3_FAS_REFUSED: return "refused";
    case WL3_FAS_NO_FREE_ATTACK: return "accepted, none left to clear";
    case WL3_FAS_CLEAR: return "accepted, free attack cleared";
    }
    return "?";
}

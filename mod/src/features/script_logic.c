#include "../game/players.h"
/* D7 role mapping. NPCs and the unassigned -1 identity are never clients. */
int wl3_script_role(int faction) {
    if(faction==WL3_FACTION_HOST)return 1;
    return wl3_is_guest_faction(faction)?2:0;
}
int wl3_script_first_guest(unsigned present) {
    return (present&2)?WL3_FACTION_GUEST_A:(present&4)?WL3_FACTION_GUEST_B:WL3_FACTION_PENDING;
}
bool wl3_script_other(int owner,int local) {
    return wl3_is_player_faction(local) && wl3_is_player_faction(owner) && owner!=local;
}
bool wl3_script_group(int owner,int group,int wanted_owner,int wanted_group) {
    return wl3_is_player_faction(owner) && owner==wanted_owner && group==wanted_group;
}
bool wl3_script_sacrifice(bool living,bool companion,int living_rangers) {
    return living && (companion || living_rangers>1);
}

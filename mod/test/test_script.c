#include <assert.h>
#include <stdio.h>
#include "../src/game/players.h"
static int max_players=3;
bool wl3_is_player_faction(int f) {return f==0 || f==1 || (max_players==3 && f==232);}
bool wl3_is_guest_faction(int f) {return f!=0 && wl3_is_player_faction(f);}
#include "../src/features/script_logic.c"
int main(void) {
    int f,l,owners[]={0,1,232};unsigned mask;
    assert(wl3_script_role(0)==1);
    assert(wl3_script_role(1)==2 && wl3_script_role(232)==2);
    for(f=-2;f<260;f++)if(f!=0 && f!=1 && f!=232)assert(wl3_script_role(f)==0);
    for(mask=0;mask<8;mask++) {
        int selected=wl3_script_first_guest(mask);
        assert(selected==((mask&2)?1:(mask&4)?232:-1));
    }
    for(l=0;l<3;l++)for(f=0;f<3;f++)assert(wl3_script_other(owners[f],owners[l])==(f!=l));
    assert(!wl3_script_other(88,0) && !wl3_script_other(232,-1));
    assert(wl3_script_group(232,5,232,5));
    assert(!wl3_script_group(1,5,232,5)); /* same movement group, distinct owners */
    assert(!wl3_script_group(232,4,232,5));
    assert(!wl3_script_sacrifice(true,false,1)); /* B's last ranger cannot use A's survivor */
    assert(wl3_script_sacrifice(true,false,2));
    assert(wl3_script_sacrifice(true,true,0));
    assert(!wl3_script_sacrifice(false,true,6));
    max_players=2;
    assert(wl3_script_role(232)==0 && !wl3_script_other(232,0));
    assert(wl3_script_role(1)==2 && wl3_script_other(1,0));
    puts("PASS script semantic roles, guest priority, local-relative peers, squad isolation, ritual survival and 2P gating");
    return 0;
}

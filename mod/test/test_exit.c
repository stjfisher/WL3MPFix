#include <stdio.h>
#define WL3_EXIT_LOGIC_ONLY
#include "../src/features/exit_session.c"
static int errors;
#define CHECK(x) do {if(!(x)){printf("FAIL exit line %d: %s\n",__LINE__,#x);++errors;}}while(0)
int main(void) {
    int f,mask,slot,req[3]={-1,-1,-1},type[3]={0},where[3]={0},tx[3]={-1,-1,-1};
    const int factions[]={0,1,232};
    for(f=-1;f<256;f++)for(mask=0;mask<8;mask++)
        CHECK(wl3_exit_contains(mask,f)==((f==0 && (mask&1)) || (f==1 && (mask&2)) || (f==232 && (mask&4))));
    CHECK(!wl3_exit_contains(-1,0));CHECK(!wl3_exit_contains(8,232));
    CHECK(!wl3_exit_contains(10,1));CHECK(wl3_exit_index(3)==-1);
    puts("PASS exit flags: exhaustive factions -1..255, masks 0..7; invalid bits fail closed");
    for(f=0;f<3;f++) {
        slot=wl3_exit_index(wl3_exit_bit(factions[f]));
        CHECK(slot==f);
        CHECK(wl3_exit_update(1<<f,42,1,f==2,&req[slot],&type[slot],&where[slot],&tx[slot]));
        tx[slot]=100+f;
    }
    CHECK(wl3_exit_update(4,43,2,0,&req[2],&type[2],&where[2],&tx[2]));
    CHECK(req[0]==42 && req[1]==42 && req[2]==43);
    CHECK(type[0]==1 && type[1]==1 && type[2]==2 && tx[2]==-1 && tx[1]==101);
    CHECK(wl3_exit_update(2,-1,3,0,&req[1],&type[1],&where[1],&tx[1]));
    CHECK(type[1]==3 && type[2]==2 && req[2]==43 && tx[0]==100);
    CHECK(wl3_exit_update(2,1,1,1,&req[1],&type[1],&where[1],&tx[1]));
    CHECK(req[1]==1 && type[1]==1 && where[1]==1 && req[2]==43);
    CHECK(!wl3_exit_update(3,88,1,0,&req[0],&type[0],&where[0],&tx[0]));
    CHECK(!wl3_exit_update(1,88,1,2,&req[0],&type[0],&where[0],&tx[0]));
    CHECK(req[0]==42 && tx[0]==100);
    puts("PASS exit leave bookkeeping: equal request IDs stay distinct; cancellation/disconnect/rejoin replace one slot");
    return errors?1:0;
}

#define WL3_LOBBY_LOGIC_ONLY
#include "../src/features/lobby_capacity.c"
#include "../src/features/lobby_membership.c"
#include <stdio.h>
#define CHECK(x) do {if(!(x)){printf("FAIL line %d: %s\n",__LINE__,#x);return 1;}} while(0)
int main(void) {
    char departure[40];
    CHECK(wl3_lobby_decode_departure((const unsigned char *)"L3D1_lid10",10,departure));
    CHECK(!strcmp(departure,"_lid10"));
    CHECK(!wl3_lobby_decode_departure((const unsigned char *)"L3D1_lid",8,departure));
    CHECK(!wl3_lobby_decode_departure((const unsigned char *)"X3D1_lid1",9,departure));
    CHECK(!wl3_lobby_decode_departure((const unsigned char *)"L3D1_lid1x",10,departure));
    CHECK(!wl3_lobby_decode_departure((const unsigned char *)"L3D1_lid1\0",10,departure));
    uint64_t ids[]={22,11,33},holes[]={0,11,0,33};
    int a,b,c;void *connections[]={&a,NULL,&b,&c,NULL};
    const uint16_t vanilla[]={49,46,54},modded[]={49,46,54,43,51,112},other[]={49,46,55,43,51,112};
    CHECK(wl3_lobby_choose_guest(ids,3,11,0)==22);
    CHECK(wl3_lobby_choose_guest(ids,3,11,33)==33);
    CHECK(wl3_lobby_choose_guest(ids,3,11,11)==0);
    CHECK(wl3_lobby_choose_guest(ids,3,11,44)==0);
    CHECK(wl3_lobby_choose_guest(ids,3,0,22)==0);
    CHECK(wl3_lobby_choose_guest(holes,4,11,0)==33);
    CHECK(wl3_lobby_choose_guest(NULL,0,11,0)==0);
    CHECK(wl3_lobby_count_present(connections,5,NULL)==3);
    CHECK(wl3_lobby_count_present(connections,5,&b)==2);
    connections[2]=NULL;
    CHECK(wl3_lobby_count_present(connections,5,NULL)==2);
    connections[4]=&b;
    CHECK(wl3_lobby_count_present(connections,5,NULL)==3);
    CHECK(wl3_lobby_count_present(NULL,0,NULL)==0);
    CHECK(wl3_lobby_version_matches(modded,6,modded,6));
    CHECK(!wl3_lobby_version_matches(vanilla,3,modded,6));
    CHECK(!wl3_lobby_version_matches(modded,6,other,6));
    CHECK(!wl3_lobby_version_matches(NULL,0,modded,6));
    CHECK(!wl3_lobby_version_matches(vanilla,0,vanilla,0));
    puts("PASS lobby explicit kick target: owner/absent rejected, stable fallback, holes");
    puts("PASS lobby live connections: host+2, drop/rejoin holes, departing exclusion");
    puts("PASS lobby version gate: equal, vanilla, different build, null and empty");
    puts("PASS lobby departure protocol: exact IDs and malformed payloads (framing moved to test_netmsg)");
    return 0;
}

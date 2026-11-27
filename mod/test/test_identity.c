#include "../src/game/players.h"
#include "../src/core/framework.h"
#include <stdio.h>
#include <string.h>
#include <assert.h>
static int limit=3;
int wl3_max_players(void) { return limit; }
const wl3_config *wl3_settings(void) { static wl3_config cfg={3,0,1,0};return &cfg; }
int wl3_local_test(void) { return 0; }
int wl3_local_slot(void) { return -1; }
int wl3_local_path(wchar_t *out,const wchar_t *relative) { (void)out;(void)relative;return 0; }
static void *a=(void *)(uintptr_t)100,*b=(void *)(uintptr_t)200,*c=(void *)(uintptr_t)300;
static int session_calls,session_faction=-2,others;
static void on_session(void) { ++session_calls;session_faction=wl3_local_faction(); }
static void other_b(void) { others+=1; }
static void other_c(void) { others+=2; }
static void other_d(void) { others+=4; }
static void other_e(void) { others+=8; }
int main(void) {
    char saved[256],check[256];wl3_player p[3];uintptr_t conn;int id;
    assert(wl3_is_player_faction(232) && wl3_is_player_faction(0) && wl3_is_player_faction(1));
    assert(!wl3_is_player_faction(88) && !wl3_is_player_faction(-1) && !wl3_is_player_faction(231));
    limit=2;assert(!wl3_is_player_faction(232) && !wl3_is_guest_faction(232));limit=3;
    wl3_players_begin(true);assert(wl3_local_faction()==0 && wl3_player_faction_count()==1);
    assert(wl3_orphan_faction(232)==0 && wl3_orphan_faction(1)==1);
    assert(wl3_players_assign("steam:11","_lid2",a,1)==1);
    assert(wl3_players_assign("steam:22","_lid3",b,2)==232);
    assert(wl3_orphan_faction(232)==232);
    assert(wl3_players_assign("steam:33","_lid4",c,3)==-1);
    assert(wl3_players_assign("steam:11","_lid4",c,3)==-1);
    assert(wl3_faction_for_connection(a)==1 && wl3_faction_for_connection_id(2)==232);
    assert(wl3_connection_for_faction(232,&conn,&id) && conn==(uintptr_t)b && id==2);
    assert(wl3_players_snapshot(p,3)==3 && p[2].faction==232);
    assert(wl3_players_format(saved,sizeof(saved)));
    wl3_players_remove(a);wl3_players_remove(b);
    assert(wl3_players_assign("steam:22","_lid5",c,3)==232);
    assert(wl3_players_assign("steam:11","_lid6",b,4)==1);
    puts("PASS identity reconnects in opposite order preserve factions; duplicates/capacity rejected");
    wl3_players_begin(true);assert(wl3_players_parse(saved));
    assert(wl3_players_assign("steam:22","_lid7",a,1)==232);
    wl3_players_begin(true);
    assert(!wl3_players_parse("WL3PLAYERS1\n1=steam:11\n232=steam:11\n"));
    assert(!wl3_players_parse("WL3PLAYERS1\n1=x\n1=y\n"));
    assert(!wl3_players_parse("WL3PLAYERS1\n1=x\n232=bad/key\n"));
    assert(!wl3_players_parse("WL3PLAYERS1\n1=x\n232=y"));
    assert(wl3_players_format(check,sizeof(check)) && !strcmp(saved,check));
    assert(wl3_players_save(L"identity-test.players.ini"));
    assert(wl3_players_parse("WL3PLAYERS1\n1=\n232=\n"));
    assert(wl3_players_load(L"identity-test.players.ini"));
    assert(wl3_players_format(check,sizeof(check)) && !strcmp(saved,check));
    DeleteFileW(L"identity-test.players.ini");
    puts("PASS identity persistence round-trip, strict atomic parsing and file replacement");
    wl3_players_set_local(232,"_lid9");assert(wl3_local_reference_matches("_lid9") && !wl3_local_reference_matches("_lid8"));
    wl3_players_begin(false);assert(wl3_local_faction()==-1 && !wl3_local_reference_matches("_lid9"));
    { int roster[3]={0,-1,232};assert(wl3_players_roster(roster) && wl3_player_faction_count()==2); }
    assert(wl3_orphan_faction(232)==232);
    { int roster[3]={0,1,-1};assert(wl3_players_roster(roster) && wl3_orphan_faction(232)==0); }
    puts("PASS identity local-reference gate, present roster and absent-232 reassignment decision");
    assert(wl3_players_observe_sessions(on_session) && wl3_players_observe_sessions(on_session));
    wl3_players_begin(true);assert(session_calls==1 && session_faction==0);
    wl3_players_begin(false);assert(session_calls==2 && session_faction==-1);
    assert(wl3_players_observe_sessions(other_b) && wl3_players_observe_sessions(other_c) && wl3_players_observe_sessions(other_d));
    assert(!wl3_players_observe_sessions(other_e));
    wl3_players_begin(true);assert(session_calls==3 && others==7);
    puts("PASS identity session observers: each runs once after every begin, with the new session's local faction; one slot per observer, four at most");
    return 0;
}

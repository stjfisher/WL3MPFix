#include "../src/features/mod_options_api.h"
#include "../src/game/protocol.c"
#include <ctype.h>
#include <stdio.h>
#include <string.h>
static int checks,errors;
#define CHECK(x) do{++checks;if(!(x)){++errors;printf("FAIL mod_options line %d: %s\n",__LINE__,#x);}}while(0)
wl3_feature *const *wl3_registry_begin(void) {return NULL;}
wl3_feature *const *wl3_registry_end(void) {return NULL;}
void wl3_fail_closed(const char *reason) {(void)reason;}
int wl3_failed_closed(void) {return 0;}
int wl3_max_players(void) {return 3;}
/* FlowChart.FilenameHash of an ASCII file name: ConversationManager.ProcessConversationPath lowercases it, then
 * System.String.GetHashCode (disassembly 0x1F3C8A0) runs two h*33^c lanes from 5381 and returns h1 + h2*0x5D588B65. */
static int file_hash(const char *name) {
    uint32_t h1=5381,h2=5381;size_t i,n=strlen(name);
    for(i=0;i<n;i+=2) {
        h1=(h1*33u)^(uint32_t)tolower((unsigned char)name[i]);
        if(i+1<n)h2=(h2*33u)^(uint32_t)tolower((unsigned char)name[i+1]);
    }
    return (int)(h1+h2*0x5D588B65u);
}
static unsigned bit(int option) {return 1u<<option;}
static int round_trips(unsigned bits) {unsigned char w[8];unsigned out=0;wl3_mo_encode(w,bits);return wl3_mo_decode(w,8,&out) && out==bits;}
/* Version 5 of 0x7ED1/0x7ED2: the state bits travel little endian in bytes 3-4. The documented bit positions, each
 * option alone and all together, and refusal of an older peer's frame and of anything outside the layout. */
static void wire_v5(void) {
    static const unsigned char rc22[8]={'M','O',4,0x80,0x01,0,0,0},rc15[8]={'M','O',3,0x7F,0,0,0,0},rc14[8]={'M','O',2,0x1F,0,0,0,0},
        rc13[8]={'M','O',1,0x07,0,0,0,0};
    unsigned char w[8];unsigned out;int i,k;
    wl3_mo_encode(w,0);CHECK(w[0]=='M' && w[1]=='O' && w[2]==5);
    wl3_mo_encode(w,bit(WL3_MO_SHARED_TURNS));CHECK(w[3]==0x20 && !w[4]);
    wl3_mo_encode(w,bit(WL3_MO_TWO_WAY_LOS));CHECK(w[3]==0x40 && !w[4]);
    wl3_mo_encode(w,bit(WL3_MO_RECOVER));CHECK(w[3]==0x80 && !w[4]);
    wl3_mo_encode(w,bit(WL3_MO_SHARED_XP));CHECK(!w[3] && w[4]==0x01);
    wl3_mo_encode(w,WL3_MO_BIT_LOCKED);CHECK(!w[3] && w[4]==0x02);
    for(i=0;i<WL3_MO_COUNT;++i)CHECK(round_trips(bit(i)) && !(bit(i)&WL3_MO_BIT_LOCKED));
    CHECK(round_trips(bit(WL3_MO_SHARED_TURNS)|bit(WL3_MO_TWO_WAY_LOS)));
    CHECK(round_trips(WL3_MO_BITS_MASK));CHECK(round_trips(bit(WL3_MO_SHARED_XP)|bit(WL3_MO_LONE)|WL3_MO_BIT_LOCKED));
    CHECK(!wl3_mo_decode(rc22,8,&out));CHECK(!wl3_mo_decode(rc15,8,&out));CHECK(!wl3_mo_decode(rc14,8,&out));
    CHECK(!wl3_mo_decode(rc13,8,&out));
    for(i=2;i<8;++i){wl3_mo_encode(w,bit(WL3_MO_SHARED_XP));w[4]|=(unsigned char)(1u<<i);CHECK(!wl3_mo_decode(w,8,&out));}
    for(k=5;k<8;++k)for(i=0;i<8;++i){wl3_mo_encode(w,bit(WL3_MO_SHARED_XP));w[k]=(unsigned char)(1u<<i);CHECK(!wl3_mo_decode(w,8,&out));}
}
/* A version bump without the token's would let builds whose state frames differ share a three-player lobby. */
static void token_follows_version(void) {
    char want[24];size_t i,found=0,others=0;
    sprintf_s(want,sizeof(want),"mod-options:%d",WL3_MO_VERSION+1);
    for(i=0;i<WL3_COUNT(schemas);++i){if(!strcmp(schemas[i],want))++found;else if(!strncmp(schemas[i],"mod-options:",12))++others;}
    CHECK(found==1 && !others);
}
static wl3_mo_session session(int guest,int two_player,int peers_capable) {
    wl3_mo_session s;s.guest=guest;s.two_player=two_player;s.peers_capable=peers_capable;return s;
}
static int line_is(const char *line,const char *expected) {return expected?line && !strcmp(line,expected):!line;}
#define TURNS_UNAVAILABLE "Shared player turns: unavailable in this game version."
#define TURNS_MIXED "With a player on an older version of the mod, or without it, everyone plays normal turns."
#define LOS_MIXED "Two-way line of sight: off this session (a player is on another version of the mod)."
#define OLDER_MENUS "A player without this mod version keeps the game's own menus and prices; the host's effects still apply."
static void tab_rows(void) {
    int g,two,cap,i;
    /* Rows: only the options with a feature of their own depend on it; shared player turns stays as a greyed row. */
    for(i=WL3_MO_SQUAD;i<=WL3_MO_EXIT;++i)CHECK(wl3_mo_tab_row(i,1)==WL3_MO_ROW_OFFERED && wl3_mo_tab_row(i,0)==WL3_MO_ROW_OFFERED);
    CHECK(wl3_mo_tab_row(WL3_MO_SHARED_TURNS,1)==WL3_MO_ROW_OFFERED && wl3_mo_tab_row(WL3_MO_SHARED_TURNS,0)==WL3_MO_ROW_UNAVAILABLE);
    CHECK(wl3_mo_tab_row(WL3_MO_TWO_WAY_LOS,1)==WL3_MO_ROW_OFFERED && wl3_mo_tab_row(WL3_MO_TWO_WAY_LOS,0)==WL3_MO_ROW_NOT_OFFERED);
    CHECK(wl3_mo_tab_row(WL3_MO_RECOVER,1)==WL3_MO_ROW_OFFERED && wl3_mo_tab_row(WL3_MO_RECOVER,0)==WL3_MO_ROW_NOT_OFFERED);
    CHECK(wl3_mo_tab_row(WL3_MO_SHARED_XP,1)==WL3_MO_ROW_OFFERED && wl3_mo_tab_row(WL3_MO_SHARED_XP,0)==WL3_MO_ROW_NOT_OFFERED);
    CHECK(wl3_mo_tab_row(WL3_MO_COUNT,1)==WL3_MO_ROW_NOT_OFFERED && wl3_mo_tab_row(-1,1)==WL3_MO_ROW_NOT_OFFERED);
    for(i=0;i<WL3_MO_COUNT;++i)
        CHECK(wl3_mo_needs_provider(i)==(i==WL3_MO_SHARED_TURNS || i==WL3_MO_TWO_WAY_LOS || i==WL3_MO_RECOVER || i==WL3_MO_SHARED_XP));
    CHECK(!wl3_mo_needs_provider(-1) && !wl3_mo_needs_provider(WL3_MO_COUNT));
    /* Lines, in every session shape: guest or host, MaxPlayers=2 or 3, peers capable or not. */
    for(g=0;g<2;++g)for(two=0;two<2;++two)for(cap=0;cap<2;++cap) {
        wl3_mo_session s=session(g,two,cap);int mixed=two && !cap;
        CHECK(line_is(wl3_mo_tab_line(WL3_MO_SHARED_TURNS,1,s),mixed?TURNS_MIXED:NULL));
        CHECK(line_is(wl3_mo_tab_line(WL3_MO_TWO_WAY_LOS,1,s),mixed?LOS_MIXED:NULL));
        CHECK(line_is(wl3_mo_tab_line(WL3_MO_SHARED_TURNS,0,s),TURNS_UNAVAILABLE));
        CHECK(line_is(wl3_mo_tab_line(WL3_MO_TWO_WAY_LOS,0,s),NULL));
        CHECK(line_is(wl3_mo_tab_line(WL3_MO_RECOVER,1,s),NULL) && line_is(wl3_mo_tab_line(WL3_MO_RECOVER,0,s),NULL));
        /* Shared XP is the host's, carried by the game's own messages: the older-version rule of the first options. */
        CHECK(line_is(wl3_mo_tab_line(WL3_MO_SHARED_XP,1,s),!g && !cap?OLDER_MENUS:NULL));
        CHECK(line_is(wl3_mo_tab_line(WL3_MO_SHARED_XP,0,s),NULL));
        /* The existing rows keep their rule: the older-version line for the host whenever a peer isn't capable. */
        CHECK(line_is(wl3_mo_tab_line(WL3_MO_SQUAD,1,s),NULL));
        for(i=WL3_MO_RESPEC;i<=WL3_MO_EXIT;++i)CHECK(line_is(wl3_mo_tab_line(i,1,s),!g && !cap?OLDER_MENUS:NULL));
        CHECK(line_is(wl3_mo_tab_line(WL3_MO_COUNT,1,s),NULL) && line_is(wl3_mo_tab_line(-1,1,s),NULL));
    }
}
int main(void) {
    unsigned char wire[8],bad[9];unsigned bits=99;int i,bonus,total=37;
    CHECK(wl3_mo_skill_id(320));CHECK(wl3_mo_skill_id(570));CHECK(!wl3_mo_skill_id(1));CHECK(!wl3_mo_skill_id(130));
    for(i=0;i<8;++i){wl3_mo_encode(wire,(unsigned)i);CHECK(wl3_mo_decode(wire,8,&bits) && bits==(unsigned)i);}
    for(i=0;i<8;++i)if(i!=3){wl3_mo_encode(bad,7);bad[i]=255;CHECK(!wl3_mo_decode(bad,8,&bits));} /* byte 3 is all option bits */
    CHECK(!wl3_mo_decode(wire,7,&bits));CHECK(!wl3_mo_decode(wire,9,&bits));CHECK(!wl3_mo_decode(NULL,8,&bits));
    /* Retroactive earned budget, including mixed spent/unspent distribution. */
    bonus=wl3_mo_grant(1,3,37,7,30);CHECK(bonus==37);total+=bonus;CHECK(total==74);
    /* Reload and arbitrary redistribution preserve the budget and grant nothing twice. */
    for(i=0;i<=total;++i)CHECK(wl3_mo_grant(1,3,37,total-i,i)==0);
    CHECK(wl3_mo_grant(1,3,40,44,30)==6); /* one native +3 level-up -> another +3 bonus */
    CHECK(wl3_mo_grant(1,3,40,47,30)==3);
    CHECK(wl3_mo_grant(0,3,40,47,30)==0);CHECK(wl3_mo_grant(1,4,40,47,30)==0);
    CHECK(wl3_mo_grant(1,3,37,80,0)==0); /* books/script gifts/existing bonus never removed */
    CHECK(wl3_mo_grant(1,0,37,0,0)==0);CHECK(wl3_mo_grant(1,3,37,-1,0)==0);
    CHECK(wl3_mo_grant(1,3,37,0,-1)==0);CHECK(wl3_mo_grant(1,3,100000,0,0)==0);
    /* Repeated on/off, squad changes, respec and spend cycles cannot inflate this floor. */
    total=37;
    for(i=0;i<100;++i){total+=wl3_mo_grant(i%2,3,37,total,0);CHECK(total<=74);CHECK(wl3_mo_grant(1,6,37,total,0)==0);}
    CHECK(total==74);
    CHECK(wl3_mo_may_respec(1,0,0,0,0));CHECK(wl3_mo_may_respec(1,1,1,0,0));CHECK(wl3_mo_may_respec(1,232,232,0,0));
    CHECK(!wl3_mo_may_respec(1,0,232,0,0));CHECK(!wl3_mo_may_respec(1,232,1,0,0));
    CHECK(!wl3_mo_may_respec(0,0,0,0,0));CHECK(!wl3_mo_may_respec(1,0,0,1,0));CHECK(!wl3_mo_may_respec(1,0,0,0,1));
    CHECK(!wl3_mo_may_respec(1,2,2,0,0));
    /* t59: floor 2E + free-skill ledger. */
    CHECK(wl3_mo_grant2(1,3,37,0,7,30)==37);CHECK(wl3_mo_grant2(1,3,37,6,74,6)==0);CHECK(wl3_mo_grant2(1,3,37,6,74,0)==6);
    CHECK(wl3_mo_grant2(1,4,37,6,0,0)==0);CHECK(wl3_mo_grant2(1,3,37,-1,0,0)==0);CHECK(wl3_mo_grant2(1,3,37,10001,0,0)==0);
    /* "book, then level-up": total 2E, book rank worth 3 (ledger +3), then native +3 level-up -> bonus still +3. */
    {int e=37,x=0,t=74;t+=3;x+=3;CHECK(wl3_mo_grant2(1,3,e,x,t-30,30)==0);e+=3;t+=3;CHECK(wl3_mo_grant2(1,3,e,x,t-30,30)==3);
     CHECK(wl3_mo_grant(1,3,e,t-30,30)==0); /* rc13 floor: the book had eaten the level-up bonus */}
    /* Book doubling: increase doubled, capped at 10; not active = native; never lowers. */
    CHECK(wl3_mo_book_rank(3,4,1)==5);CHECK(wl3_mo_book_rank(3,4,0)==4);CHECK(wl3_mo_book_rank(9,10,1)==10);CHECK(wl3_mo_book_rank(8,9,1)==10);
    CHECK(wl3_mo_book_rank(0,1,1)==2);CHECK(wl3_mo_book_rank(5,5,1)==5);CHECK(wl3_mo_book_rank(5,3,1)==3);CHECK(wl3_mo_book_rank(2,12,1)==10);
    wire_v5();
    token_follows_version();
    tab_rows();
    /* Campaign marker: keys, ledger, format, parse round trip and rejection. */
    {wl3_mo_campaign c,d;char key[WL3_MO_KEY_MAX],key2[WL3_MO_KEY_MAX],text[2048];static uint16_t wide[8192];size_t n,k,pre;
     static const uint16_t ajax[]={'A','j','a','x'},ajay[]={'A','j','a','y'};
     memset(&c,0,sizeof(c));CHECK(wl3_mo_key(3,NULL,0,key) && !strcmp(key,"c3"));
     CHECK(wl3_mo_key(-1,ajax,4,key) && key[0]=='n' && strlen(key)==17);CHECK(wl3_mo_key(-1,ajay,4,key2) && strcmp(key,key2));
     CHECK(!wl3_mo_key(-1,NULL,0,key2));
     CHECK(wl3_mo_ledger_add(&c,key,6) && wl3_mo_ledger_get(&c,key)==6);CHECK(wl3_mo_ledger_add(&c,key,-10) && wl3_mo_ledger_get(&c,key)==0);
     CHECK(wl3_mo_ledger_add(&c,"c3",4) && wl3_mo_ledger_add(&c,key,2) && c.count==2);CHECK(!wl3_mo_ledger_add(&c,"x1",1));CHECK(!wl3_mo_ledger_add(&c,"c3x",1));
     for(i=0;i<40;++i){char k2[8];sprintf_s(k2,sizeof(k2),"c%d",100+i);(void)wl3_mo_ledger_add(&c,k2,i<30?1:0);}
     CHECK(c.count==WL3_MO_LEDGER_MAX);CHECK(!wl3_mo_ledger_add(&c,"c999",1)); /* full of non-zero entries */
     memset(&c,0,sizeof(c));c.lw=WL3_MO_LW_LOCKED;CHECK(wl3_mo_ledger_add(&c,"c3",4) && wl3_mo_ledger_add(&c,key,2));
     n=wl3_mo_campaign_format(&c,text,sizeof(text));CHECK(n>0 && !strncmp(text,"<wl3mpOptions>v=1;lw=2;",23) && strstr(text,"</wl3mpOptions>"));
     pre=5000;for(k=0;k<pre;++k)wide[k]='q';for(k=0;k<n;++k)wide[pre+k]=(uint16_t)text[k];memcpy(wide+pre+n,L"</save>",14);
     CHECK(wl3_mo_campaign_parse(wide,pre+n+7,16384,&d) && d.lw==2 && wl3_mo_ledger_get(&d,"c3")==4 && wl3_mo_ledger_get(&d,key)==2);
     CHECK(!wl3_mo_campaign_parse(wide,pre+n+7,(size_t)n-5,&d)); /* outside the search window */
     CHECK(!wl3_mo_campaign_parse(wide,pre,16384,&d) && d.lw==0 && d.count==0); /* absent -> off */
     wide[pre+21]='9';CHECK(!wl3_mo_campaign_parse(wide,pre+n+7,16384,&d)); /* lw=9 rejected */wide[pre+21]='2';
     CHECK(wl3_mo_campaign_parse(wide,pre+n+7,16384,&d));
     wide[pre+16]=0x263A;CHECK(!wl3_mo_campaign_parse(wide,pre+n+7,16384,&d)); /* non-ASCII rejected */
     c.lw=WL3_MO_LW_OFF;c.count=0;n=wl3_mo_campaign_format(&c,text,sizeof(text));CHECK(n && !strcmp(text,"<wl3mpOptions>v=1;lw=0;</wl3mpOptions>"));
     CHECK(!wl3_mo_campaign_format(&c,text,16));}
    /* Conversation travel, by file name. The reference hash first reproduces a FilenameHash seen in field logs. */
    CHECK(file_hash("0000_angeladeth_radio_firstcall")==1495033267);
    {static const char *const travel[]={"a5001_secrethatchtobunker","a1001_morningstar","c2001_LiftComputer"};
     static const char *const other[]={"a1001_warroom_secalertcomputer","b3001_doortoreagancore","c2101_liftcomputertop","q1001_libertydoor"};
     for(i=0;i<3;++i) {
         int h=file_hash(travel[i]);
         CHECK(wl3_mo_conv_travel(1,h,0)==WL3_MO_TRAVEL_ALLOWED);
         CHECK(wl3_mo_conv_travel(0,h,0)==WL3_MO_TRAVEL_OFF);CHECK(wl3_mo_conv_travel(0,h,-1)==WL3_MO_TRAVEL_OFF);
         CHECK(wl3_mo_conv_travel(1,h,1)==WL3_MO_TRAVEL_COMBAT);CHECK(wl3_mo_conv_travel(1,h,2)==WL3_MO_TRAVEL_COMBAT);
         CHECK(wl3_mo_conv_travel(1,h,-1)==WL3_MO_TRAVEL_COMBAT_UNKNOWN);
     }
     for(i=0;i<4;++i) {
         int h=file_hash(other[i]);
         CHECK(wl3_mo_conv_travel(1,h,0)==WL3_MO_TRAVEL_NOT_LISTED);CHECK(wl3_mo_conv_travel(1,h,1)==WL3_MO_TRAVEL_NOT_LISTED);
         CHECK(wl3_mo_conv_travel(1,h,-1)==WL3_MO_TRAVEL_NOT_LISTED);CHECK(wl3_mo_conv_travel(0,h,0)==WL3_MO_TRAVEL_OFF);
     }
     CHECK(wl3_mo_conv_travel(1,0,0)==WL3_MO_TRAVEL_NOT_LISTED);} /* no local flow */
    printf("%s mod_options policy (%d checks)\n",errors?"FAIL":"PASS",checks);return errors?1:0;
}

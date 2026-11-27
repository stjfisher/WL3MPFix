#include <stdio.h>
#include <stdint.h>
#include <limits.h>
#include "../src/features/net_logic.c"
static int failures;
#define CHECK(expr) do { if(!(expr)) { printf("FAIL net %s line %d\n",#expr,__LINE__); ++failures; } } while(0)
int main(void) {
    uintptr_t slots[]={10,0,20,30,0};
    uintptr_t replacement[]={10,0,21,30,0};
    unsigned char got[]={1,0,0},retired[]={0,1,0};
    uint64_t s,t,a,b;
    int server,from,owner;
    CHECK(wl3_net_ack_slot(slots,5,10)==0);
    CHECK(wl3_net_ack_slot(slots,5,20)==1);
    CHECK(wl3_net_ack_slot(slots,5,30)==2);
    CHECK(wl3_net_ack_slot(slots,5,0)==-1);
    CHECK(wl3_net_ack_slot(slots,5,99)==-1);
    CHECK(wl3_net_ack_slot(replacement,5,20)==-1);
    CHECK(wl3_net_ack_slot(NULL,0,10)==-1);
    CHECK(wl3_net_phase_count(got,retired,3)==2);
    got[1]=1; CHECK(wl3_net_phase_count(got,retired,3)==2);
    got[2]=1; CHECK(wl3_net_phase_count(got,retired,3)==3);
    puts("PASS net ack dense slots, holes, stale identity and disconnect quorum");
    for(server=0;server<2;server++) for(from=0;from<2;from++) for(owner=0;owner<2;owner++) {
        int expected=from ? server : (!server && owner);
        CHECK(wl3_net_echo_skip(server,from,owner,0)==expected);
        CHECK(wl3_net_echo_skip(server,from,0,owner)==expected);
    }
    /* One guest: host handles client commands, client skips its commands; host commands reverse. */
    CHECK(wl3_net_echo_skip(1,1,1,1)==1);
    CHECK(wl3_net_echo_skip(0,1,0,0)==0);
    CHECK(wl3_net_echo_skip(1,0,0,0)==0);
    CHECK(wl3_net_echo_skip(0,0,1,1)==1);
    CHECK(wl3_net_echo_skip(0,0,0,0)==0);
    puts("PASS net echo truth table and vanilla one-guest equivalence");
    s=0; a=wl3_net_ticket_next(0,1,&s); CHECK(a==UINT64_C(0x10001));
    CHECK(wl3_net_ticket_next(0,1,&s)==a+1);
    t=0; b=wl3_net_ticket_next(0,2,&t); CHECK(a!=b);
    s=65534; CHECK(wl3_net_ticket_next(0,UINT64_C(0x7fffffffffff),&s)==UINT64_C(0x7fffffffffffffff));
    CHECK(wl3_net_ticket_next(0,1,&s)==0 && s==65535);
    s=0; CHECK(wl3_net_ticket_next(0,0,&s)==0 && s==0);
    CHECK(wl3_net_ticket_next(0,UINT64_C(0x800000000000),&s)==0 && s==0);
    CHECK(wl3_net_ticket_next(1,1,&s)==UINT64_C(0x8000000000010001));
    s=65534; CHECK(wl3_net_ticket_next(1,UINT64_C(0x7fffffffffff),&s)==UINT64_MAX);
    CHECK(wl3_net_ticket_next(1,1,&s)==0 && s==65535);
    /* Highest guest range cannot cross host bit; all values, not only endpoints. */
    s=0;
    for(t=1;t<=65535;t++) {
        a=wl3_net_ticket_next(0,UINT64_C(0x7fffffffffff),&s);
        CHECK(a!=0 && !(a>>63) && (a&65535)==t);
    }
    CHECK(wl3_net_ticket_next(0,1,NULL)==0);
    puts("PASS net UInt64 ticket partition, all 65535 counter values, invalid prefixes and overflow refusal");
    printf("net tests: %d failures\n",failures);
    return failures ? 1:0;
}

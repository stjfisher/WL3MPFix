#include "own_api.h"
#include <string.h>
#include <limits.h>
bool wl3_own_ballot_match(const wl3_own_ballot *s,uint32_t epoch,uint32_t revision) {
    return s && epoch && revision && s->epoch==epoch && s->revision==revision && !s->closed;
}
bool wl3_own_ballot_edit(wl3_own_ballot *s) {
    if(!s || !s->epoch || s->closed || s->revision==UINT32_MAX)return false;
    ++s->revision;s->votes=0;s->confirmed=0;s->preparing=0;return true;
}
bool wl3_own_ballot_vote(wl3_own_ballot *s,int sender,uint32_t epoch,uint32_t revision,bool yes) {
    int slot=wl3_own_slot(sender);unsigned bit=slot<0?0:1u<<slot;
    if(!wl3_own_ballot_match(s,epoch,revision) || !(s->present&bit) || s->preparing)return false;
    if(yes)s->votes|=bit;else s->votes&=~bit;return true;
}
bool wl3_own_ballot_confirm(wl3_own_ballot *s,int sender,uint32_t epoch,uint32_t revision) {
    int slot=wl3_own_slot(sender);unsigned bit=slot<0?0:1u<<slot;
    if(!wl3_own_ballot_match(s,epoch,revision) || !s->preparing || !(s->present&bit) || !wl3_own_quorum(s->present,s->votes))return false;
    s->confirmed|=bit;return true;
}
bool wl3_own_ballot_reset(wl3_own_ballot *s,int sender,unsigned mask) {
    unsigned keep;if(!s || sender!=0 || !mask || (mask&~s->present))return false;
    keep=s->votes&~mask;if(!wl3_own_ballot_edit(s))return false;s->votes=keep;return true;
}
bool wl3_own_can_propose(int sender,int controller,int destination,unsigned present) {
    int a=wl3_own_slot(sender),b=wl3_own_slot(destination);
    return a>=0 && b>=0 && (present&(1u<<a)) && (present&(1u<<b)) && (sender==0 || sender==controller);
}
bool wl3_own_parse_int(const char *s,int *out) {
    unsigned n=0;if(!s || !*s || !out)return false;
    for(;*s;++s) {unsigned d=(unsigned)(*s-'0');if(d>9 || n>((unsigned)INT_MAX-d)/10)return false;n=n*10+d;}
    *out=(int)n;return true;
}
int wl3_own_slot(int f) { return f==0?0:f==1?1:f==232?2:-1; }
int wl3_own_controller(int f,unsigned present) {int s=wl3_own_slot(f);return s<0?-1:(present&(1u<<s))?f:0;}
int wl3_own_next(int faction,unsigned present) {
    static const int factions[]={0,1,232};int slot=wl3_own_slot(faction),i;
    if(slot<0 || (present&~7u))return -1;
    for(i=1;i<3;++i)if(present&(1u<<((slot+i)%3)))return factions[(slot+i)%3];
    return -1;
}
bool wl3_own_quorum(unsigned present,unsigned ready) {
    return present && !(present&~7u) && (present&ready)==present;
}
bool wl3_own_decode(const uint32_t *ids,size_t n,const uint32_t *owners,size_t m,wl3_own_entry out[WL3_OWN_MAX]) {
    wl3_own_entry staged[WL3_OWN_MAX];size_t i,j;
    if(!ids || !owners || !out || n>WL3_OWN_MAX || !n || m!=n+2 || owners[0]!=WL3_OWN_MAGIC || owners[1]!=1)return false;
    for(i=0;i<n;++i) {
        if(!ids[i] || wl3_own_slot((int)owners[i+2])<0)return false;
        for(j=0;j<i;++j)if(ids[i]==ids[j])return false;
        staged[i].net_id=ids[i];staged[i].faction=(int)owners[i+2];
    }
    memcpy(out,staged,n*sizeof(*out));return true;
}
bool wl3_own_encode(const wl3_own_entry *entries,size_t n,uint32_t ids[WL3_OWN_MAX],uint32_t owners[WL3_OWN_MAX+2]) {
    uint32_t a[WL3_OWN_MAX],b[WL3_OWN_MAX+2];wl3_own_entry check[WL3_OWN_MAX];size_t i;
    if(!entries || !ids || !owners || !n || n>WL3_OWN_MAX)return false;
    b[0]=WL3_OWN_MAGIC;b[1]=1;
    for(i=0;i<n;++i) { a[i]=entries[i].net_id;b[i+2]=(uint32_t)entries[i].faction; }
    if(!wl3_own_decode(a,n,b,n+2,check))return false;
    memcpy(ids,a,n*sizeof(*ids));memcpy(owners,b,(n+2)*sizeof(*owners));return true;
}

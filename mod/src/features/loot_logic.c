/* t61-loot-doc: pure policy for loot_share.c and heal_party.c. No game calls; unit tested by
 * mod/test/test_loot_heal.c. Linked into version.dll as an ordinary translation unit (no feature record). */
#include "loot_logic.h"
#include <string.h>

static int player(int f) {return f==0 || f==1 || f==232;}
static int slot_of(int f) {return f==0?0:f==1?1:f==232?2:-1;}

int wl3_loot_steal_allowed(int holder,int clicker,int holder_is_primary) {
    return player(holder) && player(clicker) && holder!=clicker && !holder_is_primary;
}
int wl3_loot_showui_refused(int holder,int publisher) {
    return player(holder) && player(publisher) && holder!=publisher;
}
int wl3_loot_take_allowed(int holder,int clicker,int primary,int holder_ready,int all_ready,int gate_pending) {
    if(!wl3_loot_steal_allowed(holder,clicker,primary) || !(holder==0 || holder_ready))return 0;
    return all_ready || !gate_pending;
}
int wl3_loot_area_refused(int holder,int publisher,int publisher_ready) {
    return wl3_loot_showui_refused(holder,publisher) && (publisher==0 || publisher_ready);
}
void wl3_loot_primary_set(wl3_loot_primaries *t,const void *lootable,const void *pc) {
    unsigned i;
    if(!t || !lootable || !pc)return;
    for(i=0;i<WL3_LOOT_PRIMARY_SLOTS;++i)if(t->slot[i].pc==pc){t->slot[i].lootable=lootable;return;}
    for(i=0;i<WL3_LOOT_PRIMARY_SLOTS;++i)if(!t->slot[i].pc){t->slot[i].pc=pc;t->slot[i].lootable=lootable;return;}
    i=t->next++%WL3_LOOT_PRIMARY_SLOTS;t->slot[i].pc=pc;t->slot[i].lootable=lootable;
}
int wl3_loot_primary_is(const wl3_loot_primaries *t,const void *lootable,const void *pc) {
    unsigned i;
    if(!t || !lootable || !pc)return 0;
    for(i=0;i<WL3_LOOT_PRIMARY_SLOTS;++i)if(t->slot[i].pc==pc)return t->slot[i].lootable==lootable;
    return 0;
}
void wl3_loot_primary_clear(wl3_loot_primaries *t) {if(t)memset(t,0,sizeof(*t));}
size_t wl3_loot_drop_encode(int target,const char *uid,unsigned char *out,size_t cap) {
    size_t n=uid?strlen(uid):0;uint32_t t=(uint32_t)target;
    if(!uid || !out || !n || n>WL3_LOOT_UID_MAX || cap<WL3_LOOT_DROP_HEADER+n || !player(target))return 0;
    out[0]='L';out[1]='D';out[2]=1;out[3]=0;
    out[4]=(unsigned char)t;out[5]=(unsigned char)(t>>8);out[6]=(unsigned char)(t>>16);out[7]=(unsigned char)(t>>24);
    out[8]=(unsigned char)n;out[9]=(unsigned char)(n>>8);out[10]=0;out[11]=0;
    memcpy(out+WL3_LOOT_DROP_HEADER,uid,n);
    return WL3_LOOT_DROP_HEADER+n;
}
int wl3_loot_drop_decode(const unsigned char *p,size_t n,int *target,char *uid,size_t cap) {
    size_t len;int t;size_t i;
    if(!p || !target || !uid || cap<WL3_LOOT_UID_MAX+1 || n<WL3_LOOT_DROP_HEADER+1)return 0;
    if(p[0]!='L' || p[1]!='D' || p[2]!=1 || p[3]!=0 || p[10] || p[11])return 0;
    t=(int)((uint32_t)p[4]|(uint32_t)p[5]<<8|(uint32_t)p[6]<<16|(uint32_t)p[7]<<24);
    len=(size_t)p[8]|(size_t)p[9]<<8;
    if(!player(t) || !len || len>WL3_LOOT_UID_MAX || n!=WL3_LOOT_DROP_HEADER+len)return 0;
    for(i=0;i<len;++i)if(!p[WL3_LOOT_DROP_HEADER+i])return 0;
    memcpy(uid,p+WL3_LOOT_DROP_HEADER,len);uid[len]=0;*target=t;
    return 1;
}
int wl3_loot_guard_refuses(int alive,int has_inventory) {return !alive || !has_inventory;}
int wl3_loot_seen_first(wl3_loot_seen *t,const void *key) {
    unsigned i;
    if(!t || !key)return 0;
    for(i=0;i<WL3_LOOT_SEEN_SLOTS;++i)if(t->key[i]==key)return 0;
    t->key[t->next++%WL3_LOOT_SEEN_SLOTS]=key;
    return 1;
}
size_t wl3_heal_revive_encode(uint32_t id,unsigned char *out,size_t cap) {
    if(!out || cap<WL3_HEAL_REVIVE_SIZE || !id)return 0;
    out[0]='D';out[1]='R';out[2]=1;out[3]=0;
    out[4]=(unsigned char)id;out[5]=(unsigned char)(id>>8);out[6]=(unsigned char)(id>>16);out[7]=(unsigned char)(id>>24);
    return WL3_HEAL_REVIVE_SIZE;
}
int wl3_heal_revive_decode(const unsigned char *p,size_t n,uint32_t *id) {
    uint32_t v;
    if(!p || !id || n!=WL3_HEAL_REVIVE_SIZE || p[0]!='D' || p[1]!='R' || p[2]!=1 || p[3]!=0)return 0;
    v=(uint32_t)p[4]|(uint32_t)p[5]<<8|(uint32_t)p[6]<<16|(uint32_t)p[7]<<24;
    if(!v)return 0;*id=v;return 1;
}
int wl3_heal_revive_allowed(int sender,int mob_state,int in_combat) {
    return (sender==1 || sender==232) && mob_state==3 && !in_combat;
}
int wl3_heal_rate_accept(wl3_heal_rate *r,int sender,uint32_t now) {
    int s=slot_of(sender);unsigned i,kept=0;
    if(!r || s<0)return 0;
    for(i=0;i<r->used[s];++i)if(now-r->stamp[s][i]<WL3_HEAL_RATE_WINDOW_MS)r->stamp[s][kept++]=r->stamp[s][i];
    r->used[s]=kept;
    if(kept>=WL3_HEAL_RATE_COUNT)return 0;
    r->stamp[s][r->used[s]++]=now;
    return 1;
}

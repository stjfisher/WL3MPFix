#include "own_compat2p.h"
#include <string.h>
/* Pure policy (see own_compat2p.h). t23-2p-load. */
void wl3_c2p_reset(wl3_c2p_table *t) { if(t)memset(t,0,sizeof(*t)); }
const wl3_c2p_entry *wl3_c2p_find(const wl3_c2p_table *t,int id) {
    int i;if(!t)return NULL;
    for(i=0;i<t->count;++i)if(t->e[i].id==id)return &t->e[i];
    return NULL;
}
int wl3_c2p_load_slot(wl3_c2p_table *t,int id,int saved_owner,const uint16_t *name,int len) {
    int i;wl3_c2p_entry *e=NULL;
    if(!t || id<0)return saved_owner;
    if(saved_owner==WL3_C2P_GUEST_B)t->three_player=true;
    if(saved_owner==1 || saved_owner==WL3_C2P_GUEST_B) {
        for(i=0;i<t->count;++i)if(t->e[i].id==id)e=&t->e[i];
        if(!e && t->count<WL3_C2P_MAX)e=&t->e[t->count++];
        if(e) {
            if(len<0 || !name)len=0;
            if(len>WL3_C2P_NAME)len=WL3_C2P_NAME;
            e->id=id;e->owner=saved_owner;e->name_len=len;
            memset(e->name,0,sizeof(e->name));if(len)memcpy(e->name,name,(size_t)len*sizeof(uint16_t));
        }
    }
    return saved_owner==WL3_C2P_GUEST_B?0:saved_owner;
}
void wl3_c2p_load_done(wl3_c2p_table *t) { if(t && !t->three_player)wl3_c2p_reset(t); }
static bool same_name(const wl3_c2p_entry *e,const uint16_t *name,int len) {
    if(len<0 || (len && !name))return false;
    if(len>WL3_C2P_NAME)len=WL3_C2P_NAME; /* both sides truncated identically */
    return e->name_len==len && (!len || !memcmp(e->name,name,(size_t)len*sizeof(uint16_t)));
}
int wl3_c2p_save_owner(const wl3_c2p_table *t,int id,int live,const uint16_t *name,int len,bool single,int *reason) {
    const wl3_c2p_entry *e;int r=WL3_C2P_KEEP,out=live;
    if(!t || !t->three_player || !(e=wl3_c2p_find(t,id)))r=WL3_C2P_UNKNOWN;
    else if(!same_name(e,name,len))r=WL3_C2P_NAME_MISMATCH;
    else if(e->owner==WL3_C2P_GUEST_B && live!=WL3_C2P_GUEST_B) {out=WL3_C2P_GUEST_B;r=WL3_C2P_RESTORED;}
    else if(e->owner==1 && single && live==0) {out=1;r=WL3_C2P_RESTORED;}
    if(reason)*reason=r;
    return out;
}
void wl3_c2p_utf8(const uint16_t *s,int len,char *out,size_t size) {
    size_t n=0;int i;
    if(!out || !size)return;
    for(i=0;s && i<len;++i) {
        unsigned c=s[i];
        if(c<0x80) {if(n+1>=size)break;out[n++]=(char)c;}
        else if(c<0x800) {if(n+2>=size)break;out[n++]=(char)(0xC0|(c>>6));out[n++]=(char)(0x80|(c&0x3F));}
        else {if(n+3>=size)break;out[n++]=(char)(0xE0|(c>>12));out[n++]=(char)(0x80|((c>>6)&0x3F));out[n++]=(char)(0x80|(c&0x3F));}
    }
    out[n]=0;
}

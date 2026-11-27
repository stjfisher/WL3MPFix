#include "combat_gate.h"
#include <windows.h>
#include <string.h>

static void emit(unsigned char **p,const unsigned char *s,size_t n){memcpy(*p,s,n);*p+=n;}
int wl3_combat_gates_make(unsigned char *page,size_t size,unsigned int count,wl3_combat_gate_dispatch dispatch) {
    DWORD old;uintptr_t fn=(uintptr_t)dispatch;
    static const unsigned char head[]={0x6a,0,0x9c,0x50,0x51,0x52,0x53,0x55,0x56,0x57,0x41,0x50,0x41,0x51,0x41,0x52,0x41,0x53,0x41,0x54,0x41,0x55,0x41,0x56,0x41,0x57,0x48,0x89,0xe3,0x48,0x83,0xe4,0xf0,0x48,0x81,0xec,0x80,0,0,0};
    static const unsigned char tail[]={0x48,0x89,0xdc,0x41,0x5f,0x41,0x5e,0x41,0x5d,0x41,0x5c,0x41,0x5b,0x41,0x5a,0x41,0x59,0x41,0x58,0x5f,0x5e,0x5d,0x5b,0x5a,0x59,0x58,0x9d,0xc3};
    if(((uintptr_t)page%WL3_COMBAT_GATE_PAGE) || !size || size%WL3_COMBAT_GATE_PAGE || count>size/WL3_COMBAT_GATE_BYTES)return 0;
    for(unsigned int id=0;id<count;++id) {
        unsigned char *p=page+id*WL3_COMBAT_GATE_BYTES;
        emit(&p,head,sizeof(head));
        for(unsigned char k=0;k<6;++k) {unsigned char s[]={0xf3,0x0f,0x7f,(unsigned char)(0x44+8*k),0x24,(unsigned char)(32+16*k)};emit(&p,s,sizeof(s));}
        { const unsigned char s[]={0x48,0x89,0xd9,0xba};emit(&p,s,sizeof(s));emit(&p,(unsigned char *)&id,4); }
        *p++=0x48;*p++=0xb8;emit(&p,(unsigned char *)&fn,8);*p++=0xff;*p++=0xd0;
        { const unsigned char s[]={0x48,0x89,0x83,0x80,0,0,0};emit(&p,s,sizeof(s)); }
        for(unsigned char k=0;k<6;++k) {unsigned char s[]={0xf3,0x0f,0x6f,(unsigned char)(0x44+8*k),0x24,(unsigned char)(32+16*k)};emit(&p,s,sizeof(s));}
        emit(&p,tail,sizeof(tail));
        if(p>page+(id+1)*WL3_COMBAT_GATE_BYTES)return 0;
    }
    if(!VirtualProtect(page,size,PAGE_EXECUTE_READ,&old))return 0;
    return FlushInstructionCache(GetCurrentProcess(),page,size)!=0;
}

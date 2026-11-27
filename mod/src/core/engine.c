#include "framework.h"
#include <string.h>
#include <limits.h>

static int rel32(unsigned char *out, uintptr_t from, uintptr_t to) {
    int64_t d=(int64_t)to-(int64_t)from; int32_t v;
    if(d<INT32_MIN||d>INT32_MAX) return 0;
    v=(int32_t)d; memcpy(out,&v,4); return 1;
}
static void absolute_jump(unsigned char *p, void *dest) {
    static const unsigned char op[]={0xff,0x25,0,0,0,0};
    memcpy(p,op,6); memcpy(p+6,&dest,8);
}
void *wl3_alloc_near(const void *target,size_t size) {
    SYSTEM_INFO si; uintptr_t center=(uintptr_t)target, step, aligned; GetSystemInfo(&si);
    step=si.dwAllocationGranularity; aligned=center&~(step-1);
    for(uintptr_t d=step; d<0x7fff0000; d+=step) {
        for(int side=0;side<2;side++) {
            uintptr_t a=side ? aligned+d : (aligned>d ? aligned-d : 0);
            MEMORY_BASIC_INFORMATION mbi;
            if(a<(uintptr_t)si.lpMinimumApplicationAddress||a>(uintptr_t)si.lpMaximumApplicationAddress) continue;
            if(VirtualQuery((void *)a,&mbi,sizeof(mbi)) && mbi.State==MEM_FREE && mbi.RegionSize>=size) {
                void *p=VirtualAlloc((void *)a,size,MEM_RESERVE|MEM_COMMIT,PAGE_READWRITE);
                if(p) return p;
            }
        }
    }
    return NULL;
}
static int descriptor_valid(const wl3_site *s,wl3_log_fn log) {
    if(!s->expected||!s->length||s->length>WL3_MAX_BYTES || (s->fixup_count&&!s->fixups)) return 0;
    unsigned char explained[WL3_MAX_BYTES]={0};
    for(size_t i=0;i<s->fixup_count;i++) {
        const wl3_fixup *f=s->fixups+i; unsigned w=f->kind==WL3_REL8?1:4;
        if((unsigned)f->kind>WL3_REL8||f->offset+w>f->end||f->end>s->length) {log("FAIL %s invalid/unsupported relocation",s->name);return 0;}
        if(f->kind==WL3_REL32) {
            unsigned o=f->offset;
            if(!o || !((s->expected[o-1]==0xe8)||(s->expected[o-1]==0xe9)||(o>=2&&s->expected[o-2]==0x0f&&(s->expected[o-1]&0xf0)==0x80)) || f->end!=o+4) return 0;
        }
        if(f->kind==WL3_REL8) {
            unsigned o=f->offset;
            if(!o || !(s->expected[o-1]==0xeb || (s->expected[o-1]&0xf0)==0x70) || f->end!=o+1) return 0;
        }
        for(unsigned j=f->offset;j<f->offset+w;j++) {if(explained[j]) return 0; explained[j]=1;}
    }
    if(s->mask) for(size_t i=0;i<s->length;i++) if(!s->mask[i]&&!explained[i]) {log("FAIL %s unexplained mask byte %zu",s->name,i);return 0;}
    return 1;
}
static int matches(const unsigned char *at,const wl3_site *s,const unsigned char *changed,size_t off,size_t len) {
    for(size_t i=0;i<s->length;i++) {
        if(changed && i>=off&&i<off+len) {if(at[i]!=changed[i-off]) return 0;}
        else if((!s->mask||s->mask[i])&&at[i]!=s->expected[i]) return 0;
    }
    return 1;
}
static int locate(HMODULE module,const wl3_site *s,const unsigned char *after,size_t off,size_t len,int strict,wl3_plan *p,wl3_log_fn log) {
    unsigned char *base=(unsigned char *)module; IMAGE_DOS_HEADER *dos=(IMAGE_DOS_HEADER *)base;
    if(!descriptor_valid(s,log)||!base||dos->e_magic!=IMAGE_DOS_SIGNATURE) return 0;
    IMAGE_NT_HEADERS64 *nt=(IMAGE_NT_HEADERS64 *)(base+dos->e_lfanew);
    if(nt->Signature!=IMAGE_NT_SIGNATURE) return 0;
#ifndef WL3_TEST_FORCE_SCAN
    if(!strict && s->rva && (size_t)s->rva+s->length<=nt->OptionalHeader.SizeOfImage) {
        unsigned char *at=base+s->rva;
        if(matches(at,s,NULL,0,0)) {p->match=at;p->match_count=1;return 1;}
        if(after&&matches(at,s,after,off,len)) {p->match=at;p->already=1;p->match_count=1;return 1;}
    }
#else
    (void)strict;
#endif
    IMAGE_SECTION_HEADER *sec=IMAGE_FIRST_SECTION(nt); int count=0;
    for(unsigned r=0;r<nt->FileHeader.NumberOfSections;r++,sec++) {
        if(!(sec->Characteristics&IMAGE_SCN_MEM_EXECUTE)||sec->Misc.VirtualSize<s->length) continue;
        if((size_t)sec->VirtualAddress+sec->Misc.VirtualSize>nt->OptionalHeader.SizeOfImage) return 0;
        unsigned char *end=base+sec->VirtualAddress+sec->Misc.VirtualSize-s->length;
        for(unsigned char *at=base+sec->VirtualAddress;at<=end;at++) {
            /* Common first byte fast rejection; supports patches replacing it. */
            if((!s->mask||s->mask[0]) && at[0]!=s->expected[0] && !(after&&off==0&&at[0]==after[0])) continue;
            int original=matches(at,s,NULL,0,0);
            if(original || (after&&matches(at,s,after,off,len))) {p->match=at;p->already=!original;if(++count>1) break;}
        }
        if(count>1) break;
    }
    p->match_count=count;
    if(count!=1) {log("FAIL %s: signature matches=%d (need exactly 1)",s->name,count);return 0;}
    return 1;
}
static int seal(wl3_plan *p) {
    DWORD old;
    if(!VirtualProtect(p->allocation,4096,PAGE_EXECUTE_READ,&old)) return 0;
    return FlushInstructionCache(GetCurrentProcess(),p->allocation,4096)!=0;
}
int wl3_build_hook_at(unsigned char *target,const wl3_hook *h,wl3_plan *p,wl3_log_fn log) {
    memset(p,0,sizeof(*p)); p->site=&h->site;p->match=target;p->target=target;p->length=h->stolen;
    if(!descriptor_valid(&h->site,log)||h->stolen<5||h->stolen>h->site.length||!h->detour||!h->original_storage||!matches(target,&h->site,NULL,0,0)) {log("FAIL %s invalid declaration/byte mismatch",h->site.name);return 0;}
    p->allocation=wl3_alloc_near(target,4096);
    if(!p->allocation) {log("FAIL %s near allocation",h->site.name);return 0;}
    unsigned char *relay=(unsigned char *)p->allocation,*tramp=relay+32;
    const wl3_fixup *last_call=NULL;
    p->trampoline=tramp; p->original_storage=h->original_storage;
    memcpy(p->before,target,h->stolen);memcpy(tramp,target,h->stolen);
    for(size_t i=0;i<h->site.fixup_count;i++) {
        const wl3_fixup *f=h->site.fixups+i;
        if(f->kind==WL3_REL32&&f->end==h->stolen&&target[f->offset-1]==0xe8) last_call=f;
    }
    for(size_t i=0;i<h->site.fixup_count;i++) {
        const wl3_fixup *f=h->site.fixups+i;
        if(f->offset>=h->stolen) continue;
        if(f->end>h->stolen) goto fail;
        if(f==last_call) continue; /* the absolute push/jump below replaces it and needs no rel32 range */
        int32_t d=0;
        if(f->kind==WL3_REL8) {int8_t b;memcpy(&b,target+f->offset,1);d=b;} else memcpy(&d,target+f->offset,4);
        uintptr_t dest=(uintptr_t)(target+f->end)+(intptr_t)d;
        int inside=dest>=(uintptr_t)target&&dest<(uintptr_t)(target+h->stolen);
        if(f->kind==WL3_RIP32 && inside) goto fail; /* embedded code/data cannot safely be overwritten */
        if(f->kind==WL3_REL8 && !inside) goto fail;
        if(f->kind!=WL3_RIP32&&inside) dest=(uintptr_t)tramp+(dest-(uintptr_t)target);
        if(f->kind==WL3_REL8) { /* internal targets retain relative position */ }
        else if(!rel32(tramp+f->offset,(uintptr_t)(tramp+f->end),dest)) goto fail;
    }
    if(last_call) {
        /* The trampoline has no unwind data, so a stolen last call must return into the game function, whose .pdata
           describes the frame an exception unwinds through: push qword [rip+6]; jmp qword [rip+8], then the return
           address and the callee. */
        static const unsigned char push_jump[]={0xff,0x35,6,0,0,0,0xff,0x25,8,0,0,0};
        unsigned char *at=tramp+last_call->offset-1,*ret=target+h->stolen,*callee;int32_t d;
        memcpy(&d,target+last_call->offset,4);callee=target+last_call->end+d;
        if(callee>=target&&callee<target+h->stolen) goto fail;
        memcpy(at,push_jump,sizeof(push_jump));memcpy(at+12,&ret,8);memcpy(at+20,&callee,8);
    }
    else absolute_jump(tramp+h->stolen,target+h->stolen);
    absolute_jump(relay,h->detour);
    memset(p->after,0x90,h->stolen);p->after[0]=0xe9;
    if(!rel32(p->after+1,(uintptr_t)(target+5),(uintptr_t)relay)||!seal(p)) goto fail;
    return 1;
fail:
    log("FAIL %s unrelocatable/range/protection",h->site.name);wl3_plan_discard(p);return 0;
}
int wl3_prepare_hook(HMODULE m,const wl3_hook *h,int strict,wl3_plan *p,wl3_log_fn log) {
    wl3_plan found={0};
    if(!locate(m,&h->site,NULL,0,0,strict,&found,log)) return 0;
    return wl3_build_hook_at(found.match,h,p,log);
}
int wl3_prepare_patch(HMODULE m,const wl3_patch *d,int strict,wl3_plan *p,wl3_log_fn log) {
    memset(p,0,sizeof(*p));p->site=&d->site;p->length=d->length;
    if(!d->length||d->length>WL3_MAX_BYTES||d->offset>d->site.length||d->length>d->site.length-d->offset) return 0;
    switch(d->kind) {
    case WL3_BYTES: if(!d->bytes) return 0; memcpy(p->after,d->bytes,d->length);break;
    case WL3_NOP: memset(p->after,0x90,d->length);break;
    case WL3_VALUE: if(d->length!=1&&d->length!=2&&d->length!=4&&d->length!=8) return 0;memcpy(p->after,&d->value,d->length);break;
    case WL3_CALL: if(d->length!=5||!d->callee||d->site.expected[d->offset]!=0xe8) return 0;break;
    default:return 0;
    }
    if(!locate(m,&d->site,d->kind==WL3_CALL?NULL:p->after,d->offset,d->length,strict,p,log)) return 0;
    p->target=p->match+d->offset;memcpy(p->before,p->target,d->length);
    if(d->kind==WL3_CALL) {
        p->allocation=wl3_alloc_near(p->target,4096);if(!p->allocation) return 0;
        absolute_jump(p->allocation,d->callee);p->after[0]=0xe8;
        if(!rel32(p->after+1,(uintptr_t)(p->target+5),(uintptr_t)p->allocation)||!seal(p)) {wl3_plan_discard(p);return 0;}
    }
    return 1;
}
int wl3_plans_overlap(const wl3_plan *a,const wl3_plan *b) {
    /* Include verification windows: one patch must not invalidate another's evidence. */
    return (uintptr_t)a->match<(uintptr_t)b->match+b->site->length && (uintptr_t)b->match<(uintptr_t)a->match+a->site->length;
}
int wl3_commit(wl3_plan *p,size_t n,wl3_log_fn log) {
    size_t i;
    /* Preflight all protections and exact snapshot bytes before any write. */
    for(i=0;i<n;i++) {
        if(memcmp(p[i].target,p[i].before,p[i].length)) break;
        if(!VirtualProtect(p[i].target,p[i].length,PAGE_EXECUTE_READWRITE,&p[i].protection)) break;
    }
    if(i<n) {
        while(i) {DWORD ignored;--i;VirtualProtect(p[i].target,p[i].length,p[i].protection,&ignored);}
        log("FAIL transaction changed bytes/protection: nothing written");return 0;
    }
    for(i=0;i<n;i++) if(p[i].original_storage) memcpy(p[i].original_storage,&p[i].trampoline,sizeof(void *));
    MemoryBarrier();
    for(i=0;i<n;i++) { if(!p[i].already) memcpy(p[i].target,p[i].after,p[i].length);p[i].applied=1; }
    int ok=1;
    for(i=n;i>0;) {DWORD ignored;--i;
        if(!FlushInstructionCache(GetCurrentProcess(),p[i].target,p[i].length)) ok=0;
        if(!VirtualProtect(p[i].target,p[i].length,p[i].protection,&ignored)) ok=0;
    }
    if(!ok) {log("FAIL transaction cache/protection; restoring snapshots");for(i=0;i<n;i++) wl3_restore(p+i,log);return 0;}
    return 1;
}
int wl3_restore(wl3_plan *p,wl3_log_fn log) {
    if(!p->applied||p->already) return 1;
    DWORD old,ignored;
    if(memcmp(p->target,p->after,p->length)||!VirtualProtect(p->target,p->length,PAGE_EXECUTE_READWRITE,&old)) {log("FAIL rollback %s: bytes/protection",p->site->name);return 0;}
    memcpy(p->target,p->before,p->length);
    int ok=FlushInstructionCache(GetCurrentProcess(),p->target,p->length)!=0;
    if(!VirtualProtect(p->target,p->length,old,&ignored)) ok=0;
    p->applied=0;return ok;
}
void wl3_plan_discard(wl3_plan *p) {if(p->allocation&&!p->applied) {VirtualFree(p->allocation,0,MEM_RELEASE);p->allocation=NULL;p->trampoline=NULL;}}

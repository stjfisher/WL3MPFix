#include "../src/core/framework.h"
#include <stdio.h>
#include <stdarg.h>
#include <string.h>
static int failures,calls;
static int (*original)(int);
static int detour(int x) {++calls;return original(x)+100;}
static void logfn(const char *fmt,...) {va_list ap;va_start(ap,fmt);vprintf(fmt,ap);puts("");va_end(ap);}
static void check(int ok,const char *name) {printf("%s %s\n",ok?"PASS":"FAIL",name);if(!ok)++failures;}
static void displacement(unsigned char *p,int32_t d) {memcpy(p,&d,4);}
static void run_case(const char *name,const unsigned char *bytes,size_t len,size_t stolen,const wl3_fixup *fix,size_t nf,int want) {
    unsigned char *mem=VirtualAlloc(NULL,4096,MEM_RESERVE|MEM_COMMIT,PAGE_EXECUTE_READWRITE);
    memcpy(mem,bytes,len);FlushInstructionCache(GetCurrentProcess(),mem,len);
    wl3_hook h={{name,0,bytes,NULL,len,fix,nf},stolen,(void *)detour,&original};wl3_plan p;
    int good=wl3_build_hook_at(mem,&h,&p,logfn);check(good,name);
    if(good) {
        check(((int (*)(int))mem)(0)==want,"baseline synthetic function");
        check(wl3_commit(&p,1,logfn),"install synthetic hook");
        calls=0;check(((int (*)(int))mem)(0)==want+100&&calls==1,"detour and relocated original execute");
        check(original(0)==want,"direct typed trampoline call");
        check(wl3_restore(&p,logfn)&&((int (*)(int))mem)(0)==want,"restore original bytes");
        wl3_plan_discard(&p);
    }
    VirtualFree(mem,0,MEM_RELEASE);
}

static int (*prefix_original)(int,int);
static int prefix_detour(int x,int y) {++calls;return prefix_original(x,y)+100;}
/* combat_turnstart.recursion's shape, in its own bytes: the stolen call takes its arguments from the two instructions
   before it, so a trampoline whose push/jump went over them would call the callee with the detour's registers. The
   callee answers 17 only when it got rcx from rbx and a zeroed edx. */
static void prefix_then_call_case(void) {
    unsigned char code[64],*mem;wl3_plan p;
    static const wl3_fixup call_last={6,10,WL3_REL32};
    wl3_hook h={{"prefix then call rel32",0,code,NULL,sizeof(code),&call_last,1},10,(void *)prefix_detour,&prefix_original};
    memset(code,0x90,sizeof(code));
    code[0]=0x33;code[1]=0xd2;                                             /* xor edx,edx */
    code[2]=0x48;code[3]=0x8b;code[4]=0xcb;                                /* mov rcx,rbx */
    code[5]=0xe8;displacement(code+6,22);                                  /* call code+32 */
    code[10]=0xc3;                                                         /* ret */
    code[32]=0x33;code[33]=0xc0;                                           /* xor eax,eax */
    code[34]=0x85;code[35]=0xd2;code[36]=0x75;code[37]=0x0a;               /* test edx,edx; jnz code+48 */
    code[38]=0x48;code[39]=0x3b;code[40]=0xcb;code[41]=0x75;code[42]=0x05; /* cmp rcx,rbx; jnz code+48 */
    code[43]=0xb8;displacement(code+44,17);                                /* mov eax,17 */
    code[48]=0xc3;                                                         /* ret */
    mem=VirtualAlloc(NULL,4096,MEM_RESERVE|MEM_COMMIT,PAGE_EXECUTE_READWRITE);
    memcpy(mem,code,sizeof(code));FlushInstructionCache(GetCurrentProcess(),mem,sizeof(code));
    int good=wl3_build_hook_at(mem,&h,&p,logfn);check(good,"prefix then call rel32");
    if(good) {
        check(((int (*)(int,int))mem)(0,0xff)==17,"baseline prefix then call");
        check(wl3_commit(&p,1,logfn),"install prefix hook");
        calls=0;check(((int (*)(int,int))mem)(0,0xff)==117&&calls==1,"detour and relocated prefix execute");
        check(prefix_original(0,0xff)==17,"the trampoline runs both instructions before the stolen call");
        check(wl3_restore(&p,logfn)&&((int (*)(int,int))mem)(0,0xff)==17,"restore prefix bytes");
        wl3_plan_discard(&p);
    }
    VirtualFree(mem,0,MEM_RELEASE);
}
/* A stolen last call into the stolen window: the push/jump takes those bytes, so there would be nothing to call. */
static void call_into_window_case(void) {
    unsigned char code[64],*mem;wl3_plan p;
    static const wl3_fixup call_last={7,11,WL3_REL32};
    wl3_hook h={{"call into the stolen window",0,code,NULL,sizeof(code),&call_last,1},11,(void *)detour,&original};
    memset(code,0x90,sizeof(code));
    code[0]=0xb8;displacement(code+1,42);code[5]=0xc3;                     /* mov eax,42; ret */
    code[6]=0xe8;displacement(code+7,-11);                                 /* call code+0 */
    code[11]=0xc3;                                                         /* ret */
    mem=VirtualAlloc(NULL,4096,MEM_RESERVE|MEM_COMMIT,PAGE_EXECUTE_READWRITE);
    memcpy(mem,code,sizeof(code));
    int built=wl3_build_hook_at(mem,&h,&p,logfn);
    check(!built&&!memcmp(mem,code,sizeof(code)),"refuse a stolen call into the stolen window without writing");
    if(built) wl3_plan_discard(&p);
    VirtualFree(mem,0,MEM_RELEASE);
}

static int call_replacement(void) {return 99;}
static void patch_helpers(void) {
    unsigned char *mem=VirtualAlloc(NULL,0x4000,MEM_COMMIT|MEM_RESERVE,PAGE_EXECUTE_READWRITE);
    IMAGE_DOS_HEADER *dos=(IMAGE_DOS_HEADER *)mem;dos->e_magic=IMAGE_DOS_SIGNATURE;dos->e_lfanew=0x80;
    IMAGE_NT_HEADERS64 *nt=(IMAGE_NT_HEADERS64 *)(mem+0x80);nt->Signature=IMAGE_NT_SIGNATURE;
    nt->FileHeader.NumberOfSections=1;nt->FileHeader.SizeOfOptionalHeader=sizeof(nt->OptionalHeader);nt->OptionalHeader.SizeOfImage=0x4000;
    IMAGE_SECTION_HEADER *sec=IMAGE_FIRST_SECTION(nt);sec->VirtualAddress=0x1000;sec->Misc.VirtualSize=0x1000;sec->Characteristics=IMAGE_SCN_MEM_EXECUTE;
    static const unsigned char imm[]={0xb8,2,0,0,0,0xc3};
    memcpy(mem+0x1000,imm,sizeof(imm));
    wl3_patch d={{"immediate",0x1000,imm,NULL,sizeof(imm),NULL,0},1,4,WL3_VALUE,NULL,3,NULL};wl3_plan p,q;
    int ok=wl3_prepare_patch((HMODULE)mem,&d,0,&p,logfn)&&wl3_commit(&p,1,logfn);
    check(ok&&((int (*)(void))(mem+0x1000))()==3,"verified instruction immediate helper");
    check(wl3_prepare_patch((HMODULE)mem,&d,0,&q,logfn)&&q.already,"already-patched immediate detection");
    check(wl3_restore(&p,logfn),"restore immediate");
    memcpy(mem+0x1040,imm,sizeof(imm));
    check(!wl3_prepare_patch((HMODULE)mem,&d,1,&q,logfn),"unique scan rejects duplicate signatures");
    memset(mem+0x1040,0,sizeof(imm));d.site.rva=0x1050;
    check(wl3_prepare_patch((HMODULE)mem,&d,0,&q,logfn)&&q.target==mem+0x1001,"bad RVA falls back to unique scan");
    static const unsigned char sequence[]={0xb8,3,0,0,0,0x83,0xc0,1,0xc3};
    memcpy(mem+0x1100,sequence,sizeof(sequence));
    d=(wl3_patch){{"NOP sequence",0x1100,sequence,NULL,sizeof(sequence),NULL,0},5,3,WL3_NOP,NULL,0,NULL};
    ok=wl3_prepare_patch((HMODULE)mem,&d,0,&p,logfn)&&wl3_commit(&p,1,logfn);
    check(ok&&((int (*)(void))(mem+0x1100))()==3,"verified NOP sequence helper");wl3_restore(&p,logfn);
    static const unsigned char replacement[]={0x83,0xc0,2};d.kind=WL3_BYTES;d.bytes=replacement;
    ok=wl3_prepare_patch((HMODULE)mem,&d,0,&p,logfn)&&wl3_commit(&p,1,logfn);
    check(ok&&((int (*)(void))(mem+0x1100))()==5,"verified replacement sequence helper");wl3_restore(&p,logfn);
    unsigned char caller[]={0x48,0x83,0xec,0x28,0xe8,0,0,0,0,0x48,0x83,0xc4,0x28,0xc3};
    displacement(caller+5,0x80-9);memcpy(mem+0x1200,caller,sizeof(caller));
    unsigned char callee[]={0xb8,5,0,0,0,0xc3};memcpy(mem+0x1280,callee,sizeof(callee));
    wl3_fixup callfix={5,9,WL3_REL32};
    d=(wl3_patch){{"call-site redirect",0x1200,caller,NULL,sizeof(caller),&callfix,1},4,5,WL3_CALL,NULL,0,(void *)call_replacement};
    check(((int (*)(void))(mem+0x1200))()==5,"baseline call site");
    ok=wl3_prepare_patch((HMODULE)mem,&d,0,&p,logfn)&&wl3_commit(&p,1,logfn);
    check(ok&&((int (*)(void))(mem+0x1200))()==99,"call rel32 redirect through near absolute relay");
    check(wl3_restore(&p,logfn)&&((int (*)(void))(mem+0x1200))()==5,"call-site rollback");wl3_plan_discard(&p);
    VirtualFree(mem,0,MEM_RELEASE);
}
int main(void) {
    patch_helpers();
    unsigned char code[96];memset(code,0x90,sizeof(code));
    code[0]=0x8b;code[1]=5;displacement(code+2,58);code[6]=0xc3;displacement(code+64,42);
    wl3_fixup ripload={2,6,WL3_RIP32};run_case("RIP-relative load",code,sizeof(code),6,&ripload,1,42);
    memset(code,0x90,sizeof(code));code[0]=0x80;code[1]=0x3d;displacement(code+2,57);code[6]=7;
    code[7]=0xb8;displacement(code+8,0);code[12]=0x0f;code[13]=0x94;code[14]=0xc0;code[15]=0xc3;code[64]=7;
    wl3_fixup ripcmp={2,7,WL3_RIP32};run_case("RIP-relative compare",code,sizeof(code),7,&ripcmp,1,1);
    memset(code,0x90,sizeof(code));code[0]=0xe8;displacement(code+1,27);code[5]=0x83;code[6]=0xc0;code[7]=2;code[8]=0xc3;
    code[32]=0xb8;displacement(code+33,40);code[37]=0xc3;
    wl3_fixup branch={1,5,WL3_REL32};run_case("call rel32",code,sizeof(code),5,&branch,1,42);
    run_case("call rel32 before the last stolen instruction",code,sizeof(code),8,&branch,1,42);
    code[0]=0xe9;run_case("jmp rel32",code,sizeof(code),5,&branch,1,40);
    prefix_then_call_case();
    call_into_window_case();
    memset(code,0x90,sizeof(code));code[0]=0x83;code[1]=0xf9;code[2]=0;code[3]=0x0f;code[4]=0x84;displacement(code+5,23);
    code[9]=0xb8;displacement(code+10,10);code[14]=0xc3;code[32]=0xb8;displacement(code+33,42);code[37]=0xc3;
    wl3_fixup jcc={5,9,WL3_REL32};run_case("jcc rel32",code,sizeof(code),9,&jcc,1,42);
    memset(code,0x90,sizeof(code));code[0]=0xeb;code[1]=0;code[2]=0xb8;displacement(code+3,42);code[7]=0xc3;
    wl3_fixup rel8={1,2,WL3_REL8};run_case("internal rel8",code,sizeof(code),7,&rel8,1,42);
    unsigned char *mem=VirtualAlloc(NULL,4096,MEM_RESERVE|MEM_COMMIT,PAGE_EXECUTE_READWRITE);wl3_plan p,q;
    memcpy(mem,code,sizeof(code));code[1]=30;mem[1]=30;
    wl3_hook h={{"external rel8",0,code,NULL,sizeof(code),&rel8,1},7,(void *)detour,&original};
    check(!wl3_build_hook_at(mem,&h,&p,logfn),"refuse external rel8 without writing");
    code[0]=0x90;check(!wl3_build_hook_at(mem,&h,&p,logfn),"refuse byte mismatch");code[0]=0xeb;
    wl3_fixup bad={1,2,WL3_UNSUPPORTED};h.site.fixups=&bad;
    check(!wl3_build_hook_at(mem,&h,&p,logfn),"refuse unsupported relocation manifest");
    unsigned char mask[96];memset(mask,1,sizeof(mask));mask[10]=0;h.site.mask=mask;h.site.fixups=&rel8;
    check(!wl3_build_hook_at(mem,&h,&p,logfn),"refuse unexplained wildcard");
    memset(&p,0,sizeof(p));memset(&q,0,sizeof(q));p.match=mem;q.match=mem+4;p.site=&h.site;q.site=&h.site;
    check(wl3_plans_overlap(&p,&q),"overlap conflict including signature windows");q.match=mem+128;check(!wl3_plans_overlap(&p,&q),"disjoint sites accepted");
    wl3_plan tx[2]={0};
    for(int i=0;i<2;i++) {tx[i].target=mem+i*128;tx[i].length=1;tx[i].before[0]=tx[i].target[0];tx[i].after[0]=0xcc;}
    unsigned char before=mem[0];mem[128]^=1;
    check(!wl3_commit(tx,2,logfn)&&mem[0]==before,"transaction second-site mismatch writes nothing");
    VirtualFree(mem,0,MEM_RELEASE);
    printf("%s (%d failures)\n",failures?"FAILED":"all hook tests passed",failures);return failures?1:0;
}

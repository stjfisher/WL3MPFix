/* Each scenario runs in its own process, matching one-shot startup ownership. */
#include "../src/core/il2cpp.h"
#include <stdio.h>
#include <string.h>
#include <stdarg.h>
/* Isolate registry state transitions from a running managed runtime. */
static int offsets_ok=1;
/* Registry policy fixture uses synthetic executable memory, not a PE-backed game module.
   Real supported/changed-image admission is exercised by test_image_gate. */
static int image_ok=1;
int wl3_image_supported(HMODULE m,wl3_log_fn log) {(void)m;(void)log;return image_ok;}
void wl3_il2cpp_bind(HMODULE m) {(void)m;}
Il2CppThread *wl3_thread_attach(void) {return (Il2CppThread *)(uintptr_t)1;}
static int offset_checks;
int wl3_check_offsets(const wl3_offset_check *c,size_t n) {(void)c;offset_checks+=n>0;return offsets_ok;}
static int fail_post(void) {return 0;}
static const unsigned char a[]={0xb8,2,0,0,0,0xc3},b[]={0xb8,4,0,0,0,0xc3};
static const wl3_patch pa[]={{{"first",0x1000,a,NULL,sizeof(a),NULL,0},1,4,WL3_VALUE,NULL,3,NULL}};
static const wl3_patch pb[]={{{"second",0x1100,b,NULL,sizeof(b),NULL,0},1,4,WL3_VALUE,NULL,5,NULL}};
static const wl3_patch atomic[]={
    {{"atomic first",0x1000,a,NULL,sizeof(a),NULL,0},1,4,WL3_VALUE,NULL,3,NULL},
    {{"atomic second",0x1100,b,NULL,sizeof(b),NULL,0},1,4,WL3_VALUE,NULL,5,NULL}
};
static wl3_feature first={"first",0,pa,1,NULL,0,NULL,0,NULL,NULL,0,0,0};
static const char *const depends[]={"first"};
static wl3_feature second={"second",0,pb,1,NULL,0,NULL,0,NULL,depends,1,0,0};
WL3_REGISTER(first);WL3_REGISTER(second);
/* postorder: first, registered first, depends on second, which has an offset check and a post_init. A dependent's
   post_init runs after its dependency's has passed, and before any feature is active. */
static const char *const after[]={"second"};
static const wl3_offset_check second_offsets[]={{"","Mob","faction",0x164}};
static int post_order,dependency_passed_inactive;
static int dependency_post(void) {post_order=post_order*10+2;return 1;}
static int dependent_post(void) {post_order=post_order*10+1;dependency_passed_inactive=second.state==3&&!wl3_feature_active(&second);return 1;}
static int logged,logged_feature_names;static char last_line[512];
static void logfn(const char *fmt,...) {
    va_list ap;va_start(ap,fmt);vsnprintf(last_line,sizeof(last_line),fmt,ap);va_end(ap);puts(last_line);
    logged++;if(strstr(last_line,first.name)||strstr(last_line,second.name))logged_feature_names++;
}
int main(int argc,char **argv) {
    if(argc!=2)return 2;
    unsigned char *mem=VirtualAlloc(NULL,0x4000,MEM_COMMIT|MEM_RESERVE,PAGE_EXECUTE_READWRITE);
    IMAGE_DOS_HEADER *dos=(IMAGE_DOS_HEADER *)mem;dos->e_magic=IMAGE_DOS_SIGNATURE;dos->e_lfanew=0x80;
    IMAGE_NT_HEADERS64 *nt=(IMAGE_NT_HEADERS64 *)(mem+0x80);nt->Signature=IMAGE_NT_SIGNATURE;
    nt->FileHeader.NumberOfSections=1;nt->FileHeader.SizeOfOptionalHeader=sizeof(nt->OptionalHeader);nt->OptionalHeader.SizeOfImage=0x4000;
    IMAGE_SECTION_HEADER *sec=IMAGE_FIRST_SECTION(nt);sec->VirtualAddress=0x1000;sec->Misc.VirtualSize=0x1000;sec->Characteristics=IMAGE_SCN_MEM_EXECUTE;
    memcpy(mem+0x1000,a,sizeof(a));memcpy(mem+0x1100,b,sizeof(b));
    int expected=0;
    if(!strcmp(argv[1],"atomic")) {first.patches=atomic;first.patch_count=2;mem[0x1100]=0xcc;}
    else if(!strcmp(argv[1],"overlap")) {second.patches=pa;}
    else if(!strcmp(argv[1],"fallback")) {first.flags=WL3_REQUIRES_3P;second.flags=WL3_REQUIRES_3P|WL3_MANDATORY;mem[0x1100]=0xcc;}
    else if(!strcmp(argv[1],"gating")) {first.flags=WL3_DEBUG_ONLY;}
    else if(!strcmp(argv[1],"postfail")) {first.flags=WL3_REQUIRES_3P|WL3_MANDATORY;first.post_init=fail_post;second.flags=WL3_REQUIRES_3P;}
    else if(!strcmp(argv[1],"offsetfail")) {first.flags=WL3_REQUIRES_3P|WL3_MANDATORY;offsets_ok=0;second.flags=WL3_REQUIRES_3P;}
    else if(!strcmp(argv[1],"cycle")) {first.dependencies=depends;first.dependency_count=1;}
    else if(!strcmp(argv[1],"preexisting")) {first.flags=WL3_REQUIRES_3P|WL3_MANDATORY;mem[0x1001]=3;}
    else if(!strcmp(argv[1],"dependency")) {expected=1;}
    else if(!strcmp(argv[1],"unsupported")) {image_ok=0;}
    else if(!strcmp(argv[1],"postorder")) {
        first.dependencies=after;first.dependency_count=1;first.post_init=dependent_post;
        second.dependencies=NULL;second.dependency_count=0;second.offsets=second_offsets;second.offset_count=1;second.post_init=dependency_post;
    }
    else return 2;
    int result=wl3_features_install((HMODULE)mem,0,0,logfn),ok;
    if(!strcmp(argv[1],"postorder")) {
        ok=result&&first.state==2&&second.state==2&&!wl3_feature_active(&first)&&!wl3_feature_active(&second);
        wl3_features_post_init();
        ok=ok&&post_order==21&&dependency_passed_inactive&&offset_checks==1&&first.state==3&&second.state==3&&
           wl3_feature_active(&first)&&wl3_feature_active(&second)&&mem[0x1001]==3&&mem[0x1101]==5;
    }
    else if(!strcmp(argv[1],"postfail")||!strcmp(argv[1],"offsetfail")) {
        ok=result&&!wl3_feature_active(&first)&&!wl3_feature_active(&second);
        wl3_features_post_init();wl3_features_post_init();
        ok=ok&&wl3_max_players()==2&&mem[0x1001]==2&&mem[0x1101]==4&&first.state<0&&second.state<0;
    }
    else if(!strcmp(argv[1],"unsupported")) {
        /* Two flags-0 features that apply on a supported image ("dependency"). */
        ok=!result&&first.state==-2&&second.state==-2&&mem[0x1001]==2&&mem[0x1101]==4&&wl3_max_players()==2&&
           logged==1&&!logged_feature_names&&strstr(last_line,"all 2 features refused; the game runs without the mod");
        wl3_features_post_init();
        ok=ok&&!wl3_feature_active(&first)&&!wl3_feature_active(&second)&&mem[0x1001]==2&&mem[0x1101]==4;
    }
    else if(!strcmp(argv[1],"preexisting"))ok=!result&&first.state<0&&wl3_max_players()==2&&mem[0x1001]==3;
    else if(expected)ok=result&&first.state==2&&second.state==2&&mem[0x1001]==3&&mem[0x1101]==5;
    else if(!strcmp(argv[1],"overlap"))ok=!result&&mem[0x1001]==3&&second.state<0;
    else if(!strcmp(argv[1],"fallback"))ok=!result&&wl3_max_players()==2&&mem[0x1001]==2&&!wl3_feature_active(&first);
    else ok=!result&&mem[0x1001]==2&&second.state<0;
    printf("%s registry scenario %s\n",ok?"PASS":"FAIL",argv[1]);return ok?0:1;
}

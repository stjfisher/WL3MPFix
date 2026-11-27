#include "../src/core/framework.h"
#include <stdio.h>
#include <stdarg.h>
#include <string.h>
static void logfn(const char *fmt,...) {va_list ap;va_start(ap,fmt);vprintf(fmt,ap);puts("");va_end(ap);}
static void hex(const unsigned char *p,size_t n) {putchar('"');for(size_t i=0;i<n;i++)printf("%02x",p[i]);putchar('"');}
static void json_string(const char *s) {
    putchar('"');
    for(;*s;s++) {unsigned char c=(unsigned char)*s;if(c=='"'||c=='\\')printf("\\%c",c);else if(c<0x20)printf("\\u%04x",c);else putchar(c);}
    putchar('"');
}
/* The one test of what a public build may link. It checks flags and names, not file names, so a feature fails even
 * when mod/public_exclude.txt's globs miss its file. */
static int public_allowed(const wl3_feature *f) {
    return !(f->flags&(WL3_DEBUG_ONLY|WL3_LOCAL_ONLY))&&strncmp(f->name,"autoupdate",10)&&strncmp(f->name,"logstream",9);
}
static void manifest(void) {
    int comma=0;puts("[");
    for(wl3_feature *const *p=wl3_registry_begin();p<wl3_registry_end();p++) if(*p) {
        const wl3_feature *f=*p;
        for(size_t j=0;j<f->hook_count+f->patch_count;j++) {
            const wl3_hook *h=j<f->hook_count?f->hooks+j:NULL;
            const wl3_site *s=h?&h->site:&f->patches[j-f->hook_count].site;
            if(comma)puts(",");comma=1;
            printf("{\"feature\":");json_string(f->name);printf(",\"public\":%s",public_allowed(f)?"true":"false");
            printf(",\"rva\":%lu,\"stolen\":%zu,\"expected\":",s->rva,h?h->stolen:0);hex(s->expected,s->length);
            printf(",\"mask\":");if(s->mask)hex(s->mask,s->length);else printf("null");
            printf(",\"fixups\":[");
            for(size_t k=0;k<s->fixup_count;k++) {if(k)putchar(',');printf("[%u,%u,%u]",s->fixups[k].offset,s->fixups[k].end,(unsigned)s->fixups[k].kind);}
            printf("]}");
        }
    }puts("\n]");
}
static void features(void) {
    int comma=0;puts("[");
    for(wl3_feature *const *p=wl3_registry_begin();p<wl3_registry_end();p++) if(*p) {
        const wl3_feature *f=*p;
        if(comma)puts(",");comma=1;
        printf("{\"feature\":");json_string(f->name);
        printf(",\"flags\":%u,\"sites\":%zu,\"public\":%s}",f->flags,f->hook_count+f->patch_count,public_allowed(f)?"true":"false");
    }puts("\n]");
}
static int public_registry(void) {
    size_t linked=0,refused=0;
    for(wl3_feature *const *p=wl3_registry_begin();p<wl3_registry_end();p++) if(*p) {
        const wl3_feature *f=*p;++linked;
        if(!public_allowed(f)) {printf("FAIL public registry: %s (flags 0x%X) is linked\n",f->name,f->flags);++refused;}
    }
    printf("%s public registry: %zu features linked, %zu of them DEBUG_ONLY, LOCAL_ONLY, autoupdate* or logstream*\n",
           refused?"FAIL":"PASS",linked,refused);
    return refused?1:0;
}
static wl3_feature *feature(const char *name) {
    for(wl3_feature *const *p=wl3_registry_begin();p<wl3_registry_end();p++) if(*p&&!strcmp((*p)->name,name)) return *p;
    return NULL;
}
static int depends_on(const wl3_feature *f,const char *name) {
    for(size_t i=0;f&&i<f->dependency_count;i++) if(!strcmp(f->dependencies[i],name)) return 1;
    return 0;
}
static int turnflow_fails(HMODULE m) {
    wl3_feature *flow=feature("combat_turnflow"),*turns=feature("combat_turns"),*ally=feature("combat_allyturn");
    wl3_feature *const *begin=wl3_registry_begin(),*const *end=wl3_registry_end();
    const wl3_site *site;unsigned char *target,closure[512]={0};size_t n=(size_t)(end-begin),lost=0,kept=0;DWORD old;int ok,changed;
    if(!flow||!turns||!ally||n>sizeof(closure)||!flow->hook_count){puts("FAIL registry dependencies: features not found");return 1;}
    ok=depends_on(turns,"combat_turnflow")&&depends_on(ally,"combat_turnflow");
    site=&flow->hooks[0].site;target=(unsigned char *)m+site->rva;
    if(!VirtualProtect(target,1,PAGE_EXECUTE_READWRITE,&old)){puts("FAIL registry dependencies: protect");return 1;}
    *target^=0xff;VirtualProtect(target,1,old,&old);
    if(wl3_features_install(m,1,1,logfn))ok=0;
    for(size_t i=0;i<n;i++) closure[i]=begin[i]==flow;
    do {changed=0;
        for(size_t i=0;i<n;i++) if(begin[i]&&!closure[i])
            for(size_t j=0;j<n;j++) if(closure[j]&&depends_on(begin[i],begin[j]->name)) {closure[i]=1;changed=1;break;}
    }while(changed);
    for(size_t i=0;i<n;i++) if(begin[i]) {
        int disabled=begin[i]->state<0;
        if(closure[i]){lost++;if(!disabled){printf("FAIL %s still applies without combat_turnflow\n",begin[i]->name);ok=0;}}
        else{kept++;if(begin[i]->state!=2){printf("FAIL %s lost though it doesn't depend on combat_turnflow\n",begin[i]->name);ok=0;}}
    }
    if(!(turns->state<0&&ally->state<0))ok=0;
    printf("%s registry dependencies: combat_turns and combat_allyturn depend on combat_turnflow; offline install with %s mismatched: %zu features are off (combat_turnflow and everything depending on it) and the other %zu apply\n",
           ok?"PASS":"FAIL",site->name,lost,kept);
    return ok?0:1;
}
/* The registry skips a feature by its config flags ("skipped: config flags") but fails a feature whose dependency was
 * skipped ("failed: missing/failed dependency"), so a dependent must carry each such flag of its dependencies. */
static int dependency_flags(void) {
    const unsigned config=WL3_REQUIRES_3P|WL3_DEBUG_ONLY|WL3_LOCAL_ONLY;
    size_t features=0,edges=0;int ok=1;
    for(wl3_feature *const *p=wl3_registry_begin();p<wl3_registry_end();p++) if(*p) {
        const wl3_feature *f=*p;++features;
        for(size_t i=0;i<f->dependency_count;i++) {
            const wl3_feature *d=feature(f->dependencies[i]);unsigned missing;
            if(!d)continue;
            ++edges;missing=d->flags&config&~f->flags;
            if(missing){printf("FAIL %s depends on %s but lacks its flags 0x%X\n",f->name,d->name,missing);ok=0;}
        }
    }
    printf("%s registry config flags: every dependency's REQUIRES_3P, DEBUG_ONLY and LOCAL_ONLY flags are its dependents' too (%zu features, %zu dependencies), so a session that skips a feature by its flags skips what depends on it\n",
           ok?"PASS":"FAIL",features,edges);
    return ok?0:1;
}
int main(int argc,char **argv) {
    if(argc==2&&!strcmp(argv[1],"--manifest")){manifest();return 0;}
    if(argc==2&&!strcmp(argv[1],"--features")){features();return 0;}
    if(argc==2&&!strcmp(argv[1],"--dependency-flags"))return dependency_flags();
    if(argc==2&&!strcmp(argv[1],"--public-registry"))return public_registry();
    if(argc!=2&&!(argc==3&&!strcmp(argv[2],"--turnflow-fails"))){puts("usage: test_verify <GameAssembly.dll> [--turnflow-fails] | --manifest | --features | --dependency-flags | --public-registry");return 2;}
    HMODULE m=LoadLibraryExA(argv[1],NULL,DONT_RESOLVE_DLL_REFERENCES);
    if(!m){printf("FAIL map DLL error=%lu\n",GetLastError());return 1;}
    if(argc==3)return turnflow_fails(m);
    puts("Strict offline verification: all registered features, unique scans, relocation builds, overlaps, transactional apply");
    int ok=wl3_features_install(m,1,1,logfn);
    if(!wl3_features_verify_applied(logfn))ok=0;
    puts(ok?"PASS all features; second verify idempotent":"FAIL feature verification");
    /* No IL2CPP entrypoints or post_init calls in a DONT_RESOLVE image. */
    return ok?0:1;
}

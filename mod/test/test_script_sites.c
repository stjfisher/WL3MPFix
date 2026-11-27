/* Validate the actual registered script transaction independently of an
 * unfinished parallel feature's dependency failure. No managed calls. */
#include "../src/core/framework.h"
#include <stdio.h>
#include <stdarg.h>
#include <string.h>
static wl3_plan plans[64];
static void output(const char *fmt,...) {va_list a;va_start(a,fmt);vprintf(fmt,a);va_end(a);puts("");}
int main(int argc,char **argv) {
    HMODULE image;wl3_feature *feature=NULL;size_t i,j;int ok=1;
    if(argc!=2)return 2;
    image=LoadLibraryExA(argv[1],NULL,DONT_RESOLVE_DLL_REFERENCES);if(!image)return 2;
    for(wl3_feature *const *p=wl3_registry_begin();p<wl3_registry_end();p++)
        if(*p && !strcmp((*p)->name,"script_semantics"))feature=*p;
    if(!feature || feature->hook_count>WL3_COUNT(plans) || feature->patch_count)return 2;
    for(i=0;i<feature->hook_count;i++) {
        if(!wl3_prepare_hook(image,&feature->hooks[i],1,&plans[i],output)){ok=0;break;}
        for(j=0;j<i;j++)if(wl3_plans_overlap(&plans[i],&plans[j]))ok=0;
    }
    if(ok)ok=wl3_commit(plans,feature->hook_count,output);
    if(ok)for(i=0;i<feature->hook_count;i++)if(memcmp(plans[i].target,plans[i].after,plans[i].length))ok=0;
    for(i=0;i<feature->hook_count;i++)if(plans[i].applied && !wl3_restore(&plans[i],output))ok=0;
    for(i=0;i<feature->hook_count;i++)if(plans[i].target && memcmp(plans[i].target,plans[i].before,plans[i].length))ok=0;
    printf("%s script actual %zu-site transaction: unique signatures, relocations, nonoverlap, apply and exact restore\n",ok?"PASS":"FAIL",feature->hook_count);
    return ok?0:1;
}

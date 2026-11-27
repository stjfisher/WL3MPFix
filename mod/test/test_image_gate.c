#include "../src/core/framework.h"
#include <stdio.h>
#include <stdarg.h>
#include <string.h>
extern const wl3_patch wl3_ammo_patch;
static const unsigned char probe[]={0x48,0x89,0x5c,0x24,8,0x57,0x48,0x83,0xec,0x20,0x80,0x3d,0xa9,0x8f,0xd0,2,0};
/* Offline-only fixture, never executed: tests registry admission of a 3P write. */
static const wl3_patch fixture_patch={ {"R002 unchanged local signature",0xEDA470,probe,NULL,sizeof(probe),NULL,0},0,5,WL3_NOP,NULL,0,NULL };
static wl3_feature fixture={"R002 fixture",WL3_REQUIRES_3P,&fixture_patch,1,NULL,0,NULL,0,NULL,NULL,0,0,0};
WL3_REGISTER(fixture);
static void logfn(const char *fmt,...) {va_list ap;va_start(ap,fmt);vprintf(fmt,ap);puts("");va_end(ap);}
int main(int argc,char **argv) {
    if(argc!=3)return 2;
    HMODULE m=LoadLibraryExA(argv[1],NULL,DONT_RESOLVE_DLL_REFERENCES);if(!m)return 3;
    int supported=!strcmp(argv[2],"supported"),strict=!strcmp(argv[2],"mismatch-strict");
    int result=wl3_features_install(m,strict,strict,logfn);
    unsigned char *base=(unsigned char *)m;
    int ok=supported?(result&&fixture.state==2&&base[0xEDA470]==0x90):(!result&&fixture.state==-2&&base[0xEDA470]==probe[0]&&wl3_max_players()==2);
    size_t installed=0;
    for(wl3_feature *const *p=wl3_registry_begin();p<wl3_registry_end();p++) if(*p&&(*p)->state!=-2)installed++;
    /* The ammo fix (flags 0) writes 0x44 over the original 0x45 at its patch offset. */
    ok=ok&&(supported?base[0xEB0155]==0x44:(base[0xEB0155]==0x45&&!installed));
    printf("%s image admission %s; 3P-state=%d ammo=%02x features-not-refused=%zu\n",ok?"PASS":"FAIL",argv[2],fixture.state,base[0xEB0155],installed);
    return ok?0:1;
}

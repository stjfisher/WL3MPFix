/* Real parser regression. Runner writes the INI only next to this isolated test executable. */
#include "../src/core/framework.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifndef WL3_PUBLIC
#define WL3_PUBLIC 0
#endif
static int log_has(const char *text) {
    wchar_t path[MAX_PATH];FILE *f=NULL;char line[512];int found=0;
    DWORD n=GetModuleFileNameW(NULL,path,MAX_PATH);
    while(n&&path[n-1]!=L'\\')--n;
    path[n]=0;wcscat_s(path,MAX_PATH,L"WL3MPFix.log");
    if(_wfopen_s(&f,path,L"rt")||!f)return 0;
    while(!found&&fgets(line,sizeof(line),f))found=strstr(line,text)!=NULL;
    fclose(f);return found;
}
int main(int argc,char **argv) {
    if(argc!=6)return 2;
    wl3_log_init();wl3_config_load();const wl3_config *c=wl3_settings();
    int ok=wl3_max_players()==atoi(argv[1])&&c->debug_hooks==atoi(argv[2])&&c->log_level==atoi(argv[3])&&c->verbose==atoi(argv[4]);
    if(!strcmp(argv[5],"valid-all")) {
        ok=ok&&log_has("Config MaxPlayers=")&&log_has("Unknown config key: DebugHooks (ignored)")==WL3_PUBLIC&&log_has("Unknown config key: VerboseFeatureLog (ignored)")==WL3_PUBLIC;
    }
    printf("%s config %s: MaxPlayers=%d DebugHooks=%d LogLevel=%d Verbose=%d\n",ok?"PASS":"FAIL",argv[5],wl3_max_players(),c->debug_hooks,c->log_level,c->verbose);
    return ok?0:1;
}

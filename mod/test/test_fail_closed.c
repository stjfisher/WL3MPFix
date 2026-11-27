#include "../src/core/framework.h"
#include <stdio.h>
#include <string.h>
static DWORD WINAPI worker(LPVOID unused) {
    (void)unused;
    for(int i=0;i<1000;i++) {wl3_fail_closed("concurrent runtime regression");if(!wl3_failed_closed())return 1;}
    return 0;
}
int main(void) {
    wl3_feature active={0};active.flags=WL3_REQUIRES_3P;active.active=1;
    wl3_log_init();int ok=!wl3_failed_closed()&&wl3_max_players()==3;
    HANDLE threads[32];unsigned count=0;
    for(;count<WL3_COUNT(threads);count++) {threads[count]=CreateThread(NULL,0,worker,NULL,0,NULL);if(!threads[count]){ok=0;break;}}
    if(count)WaitForMultipleObjects(count,threads,TRUE,INFINITE);
    for(unsigned i=0;i<count;i++){DWORD code=1;GetExitCodeThread(threads[i],&code);if(code)ok=0;CloseHandle(threads[i]);}
    wl3_fail_closed(NULL);wl3_fail_closed("different subsequent reason");
    ok=ok&&wl3_failed_closed()&&wl3_max_players()==3&&wl3_feature_active(&active);
    wchar_t path[MAX_PATH];DWORD n=GetModuleFileNameW(NULL,path,MAX_PATH);while(n&&path[n-1]!=L'\\')--n;path[n]=0;wcscat_s(path,MAX_PATH,L"WL3MPFix.log");
    FILE *file=NULL;_wfopen_s(&file,path,L"rt");char line[2048];int logs=0;
    if(file){while(fgets(line,sizeof(line),file))if(strstr(line,"THREE-PLAYER FAILED CLOSED")&&strstr(line,"restart required"))++logs;fclose(file);}else ok=0;
    ok=ok&&logs==1;
    printf("%s fail-closed: 32 concurrent callers, sticky flag, one loud log, MaxPlayers/active mode preserved (logs=%d)\n",ok?"PASS":"FAIL",logs);
    return ok?0:1;
}

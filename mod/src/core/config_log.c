#include "framework.h"
#include "early.h"
#include <stdio.h>
#include <stdarg.h>
#include <string.h>
static SRWLOCK lock = SRWLOCK_INIT;
static wchar_t path[MAX_PATH];
static wl3_config cfg = {3,0,1,0};
static volatile LONG effective = 3;
static volatile LONG failed_closed;
static void adjacent(wchar_t *out, const wchar_t *name) {
    DWORD n = GetModuleFileNameW(NULL,out,MAX_PATH);
    while(n && out[n-1] != L'\\') --n;
    out[n] = 0; wcscat_s(out,MAX_PATH,name);
}
/* The previous session's log is kept as WL3MPFix-prev.log: a player who restarts after a problem must not erase it. */
void wl3_log_init(void) {
    wchar_t prev[MAX_PATH];
    if(!wl3_local_path(path,L"WL3MPFix.log"))adjacent(path,L"WL3MPFix.log");
    if(!wl3_local_path(prev,L"WL3MPFix-prev.log"))adjacent(prev,L"WL3MPFix-prev.log");
    if(!MoveFileExW(path,prev,MOVEFILE_REPLACE_EXISTING))DeleteFileW(path);
}
/* A second copy of the mod that stays off (proxy.c) writes to the running copy's log without starting a new one. */
void wl3_log_attach(void) {
    if(!wl3_local_path(path,L"WL3MPFix.log"))adjacent(path,L"WL3MPFix.log");
}
static void emit(const char *fmt, va_list ap) {
    char msg[WL3_LOG_MESSAGE_CHARS + 1], line[1700]; SYSTEMTIME t; DWORD written;
    _vsnprintf_s(msg,sizeof(msg),_TRUNCATE,fmt,ap); GetLocalTime(&t);
    int n = _snprintf_s(line,sizeof(line),_TRUNCATE,"%02u:%02u:%02u.%03u %s\r\n",t.wHour,t.wMinute,t.wSecond,t.wMilliseconds,msg);
    if(n<0) n=(int)strlen(line);
    AcquireSRWLockExclusive(&lock);
    HANDLE f=CreateFileW(path,FILE_APPEND_DATA,FILE_SHARE_READ,NULL,OPEN_ALWAYS,FILE_ATTRIBUTE_NORMAL,NULL);
    if(f!=INVALID_HANDLE_VALUE) { WriteFile(f,line,(DWORD)n,&written,NULL); CloseHandle(f); }
    ReleaseSRWLockExclusive(&lock);
}
void wl3_log(const char *fmt, ...) { va_list ap; va_start(ap,fmt); emit(fmt,ap); va_end(ap); }
int wl3_debug_enabled(void) { return cfg.log_level>=2 || cfg.verbose; }
void wl3_debug(const char *fmt, ...) { if(wl3_debug_enabled()) { va_list ap; va_start(ap,fmt); emit(fmt,ap); va_end(ap); } }
/* Strict small INI parser. Invalid recognized values or syntax reset the entire file. */
void wl3_config_load(void) {
    wchar_t ini[MAX_PATH]; FILE *f=NULL; char line[512]; int bad=0;
    wl3_config parsed={3,0,1,0}; adjacent(ini,L"WL3MPFix.ini");
    wchar_t local_ini[MAX_PATH];if(wl3_local_path(local_ini,L"WL3MPFix.ini")&&GetFileAttributesW(local_ini)!=INVALID_FILE_ATTRIBUTES)wcscpy_s(ini,MAX_PATH,local_ini);
    _wfopen_s(&f,ini,L"rt");
    if(!f) { wl3_log("Config missing/unreadable: defaults MaxPlayers=3 DebugHooks=0 LogLevel=info VerboseFeatureLog=0"); return; }
    while(fgets(line,sizeof(line),f)) {
        char key[128],val[128],extra; char *p=line;
        while(*p==' ' || *p=='\t') ++p;
        if(*p=='#'||*p==';'||*p=='\n'||*p=='\r'||!*p) continue;
        if(*p=='[') { if(!strchr(p,']')) bad=1; continue; }
        if(sscanf_s(p," %127[^= \t] = %127s %c",key,(unsigned)sizeof(key),val,(unsigned)sizeof(val),&extra,1)!=2) {bad=1;continue;}
        if(!strcmp(key,"MaxPlayers")) { if(!strcmp(val,"2")) parsed.max_players=2; else if(!strcmp(val,"3")) parsed.max_players=3; else bad=1; }
#if !WL3_PUBLIC
        else if(!strcmp(key,"DebugHooks") || !strcmp(key,"VerboseFeatureLog")) {
            if(strcmp(val,"0")&&strcmp(val,"1")) bad=1;
            else if(!strcmp(key,"DebugHooks")) parsed.debug_hooks=val[0]-'0'; else parsed.verbose=val[0]-'0';
        }
#endif
        else if(!strcmp(key,"LogLevel")) {
            if(!strcmp(val,"debug")) parsed.log_level=2;
            else if(!strcmp(val,"info")) parsed.log_level=1;
            else if(!strcmp(val,"error")) parsed.log_level=0; else bad=1;
        } else { wl3_log("Unknown config key: %s (ignored)",key); }
    }
    fclose(f);
    if(bad) wl3_log("Config invalid: using all defaults"); else cfg=parsed;
    InterlockedExchange(&effective,cfg.max_players);
    wl3_log("Config MaxPlayers=%d DebugHooks=%d LogLevel=%d VerboseFeatureLog=%d",cfg.max_players,cfg.debug_hooks,cfg.log_level,cfg.verbose);
}
const wl3_config *wl3_settings(void) { return &cfg; }
int wl3_max_players(void) { return (int)InterlockedCompareExchange(&effective,0,0); }
void wl3_fallback(const char *why) { InterlockedExchange(&effective,2); wl3_log("!!! THREE-PLAYER DISABLED: effective MaxPlayers=2: %s",why); }
void wl3_fail_closed(const char *reason) {
    if(InterlockedCompareExchange(&failed_closed,1,0)==0)
        wl3_log("!!! THREE-PLAYER FAILED CLOSED: host/join refused for this process; restart required: %s",reason?reason:"unspecified failure");
}
int wl3_failed_closed(void) { return InterlockedCompareExchange(&failed_closed,0,0)!=0; }
int wl3_feature_active(const wl3_feature *f) {
    return InterlockedCompareExchange((volatile LONG *)&f->active,0,0)!=0 && (!(f->flags&WL3_REQUIRES_3P)||wl3_max_players()>=3);
}

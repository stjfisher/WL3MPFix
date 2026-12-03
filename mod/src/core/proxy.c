/* version.dll and winhttp.dll forwarding plus synchronous UnityPlayer GetProcAddress init gate. */
#include "framework.h"
#include "il2cpp.h"
#include "early.h"
#include <psapi.h>
#include <stdio.h>
#include <string.h>
#include <wchar.h>
static int (*real_init)(const char *);
static int (*real_init_utf16)(const wchar_t *);
static HMODULE game_module;
static INIT_ONCE startup_once=INIT_ONCE_STATIC_INIT;
#if WL3_PUBLIC
static void check_local_ready(void) {}
#else
static void check_local_ready(void) {
    if(!wl3_local_test())return;
    for(wl3_feature *const *p=wl3_registry_begin();p<wl3_registry_end();p++)
        if(*p&&!strcmp((*p)->name,"debug_harness")&&wl3_feature_active(*p))return;
    wl3_log("Local harness/isolation failed; aborting before scenes");ExitProcess(86);
}
#endif
static BOOL CALLBACK startup(PINIT_ONCE once,PVOID param,PVOID *context) {
    (void)once;(void)param;(void)context;
    wl3_config_load();
    wl3_log("GameAssembly.dll init gate at %p: installing before il2cpp_init",(void *)game_module);
    wl3_features_install(game_module,0,0,wl3_log);
    return TRUE;
}
static int gated_init(const char *name) {
    InitOnceExecuteOnce(&startup_once,startup,NULL,NULL);
    int result=real_init(name);
    wl3_log("il2cpp_init returned %d",result);
    if(result)wl3_features_post_init();else wl3_fallback("il2cpp_init failed");
    check_local_ready();
    return result;
}
static int gated_init_utf16(const wchar_t *name) {
    InitOnceExecuteOnce(&startup_once,startup,NULL,NULL);
    int result=real_init_utf16(name); if(result)wl3_features_post_init();else wl3_fallback("il2cpp_init_utf16 failed");
    check_local_ready();
    return result;
}
static FARPROC WINAPI gated_getproc(HMODULE module,LPCSTR name) {
    FARPROC result=GetProcAddress(module,name);
    if((uintptr_t)name>0xffff && result) {
        /* t06: DXGI loads after managed init on this player. Guard its delay imports
           before Unity can use the factory export, not at the first rendered frame. */
        if(wl3_local_test()) {
            int ready=wl3_early_finish_input();
            if(!ready){wl3_log("DEBUG_ONLY DXGI input guard failed: %s",wl3_early_input_error());TerminateProcess(GetCurrentProcess(),88);return NULL;}
            if(ready==1&&(!strcmp(name,"CreateDXGIFactory")||!strcmp(name,"CreateDXGIFactory1")||!strcmp(name,"CreateDXGIFactory2")))wl3_log("DEBUG_ONLY DXGI input guard ready before %s",name);
        }
        if(!strcmp(name,"il2cpp_init")) {
            game_module=module;real_init=(int (*)(const char *))result;return (FARPROC)gated_init;
        }
        if(!strcmp(name,"il2cpp_init_utf16")) {
            game_module=module;real_init_utf16=(int (*)(const wchar_t *))result;return (FARPROC)gated_init_utf16;
        }
    }
    return result;
}
/* Only replace UnityPlayer's resolved import, never arbitrary executable bytes. The loader
   has snapped imports before dependency initializers run. Exact expected pointer + CAS.
   If it is unavailable/conflicted, fail closed: no late, racing code patch fallback. */
static int install_gate(void) {
    unsigned char *b=(unsigned char *)GetModuleHandleW(L"UnityPlayer.dll");if(!b)return 0;
    IMAGE_NT_HEADERS64 *nt=(IMAGE_NT_HEADERS64 *)(b+((IMAGE_DOS_HEADER *)b)->e_lfanew);
    DWORD rva=nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT].VirtualAddress;if(!rva)return 0;
    IMAGE_IMPORT_DESCRIPTOR *d=(IMAGE_IMPORT_DESCRIPTOR *)(b+rva);
    for(;d->Name;d++) {
        if(!d->OriginalFirstThunk)continue;
        IMAGE_THUNK_DATA64 *names=(IMAGE_THUNK_DATA64 *)(b+d->OriginalFirstThunk),*iat=(IMAGE_THUNK_DATA64 *)(b+d->FirstThunk);
        for(;names->u1.AddressOfData;names++,iat++) {
            if(IMAGE_SNAP_BY_ORDINAL64(names->u1.Ordinal))continue;
            IMAGE_IMPORT_BY_NAME *n=(IMAGE_IMPORT_BY_NAME *)(b+names->u1.AddressOfData);
            if(strcmp((char *)n->Name,"GetProcAddress"))continue;
            void *expected=(void *)GetProcAddress;
            if((void *)iat->u1.Function!=expected) {wl3_log("init gate conflict: GetProcAddress IAT mismatch");return 0;}
            DWORD old,ignored;if(!VirtualProtect(&iat->u1.Function,sizeof(void *),PAGE_READWRITE,&old))return 0;
            void *was=InterlockedCompareExchangePointer((void *volatile *)&iat->u1.Function,(void *)gated_getproc,expected);
            int restored=VirtualProtect(&iat->u1.Function,sizeof(void *),old,&ignored)!=0;
            wl3_log("init gate IAT CAS observed=%p expected=%p replacement=%p protection_restored=%d",was,expected,(void *)gated_getproc,restored);
            if(was!=expected)return 0;
            if(!restored) {InterlockedCompareExchangePointer((void *volatile *)&iat->u1.Function,expected,(void *)gated_getproc);return 0;}
            wl3_log("UnityPlayer GetProcAddress init gate installed");return 1;
        }
    }return 0;
}
/* The mod ships as winhttp.dll (2.0.1) and still works as version.dll. Windows 11 (seen on build 26300.9457) gives
   any exe named WL3.exe a compatibility shim whose AcGenral.dll loads System32\version.dll before UnityPlayer.dll's
   imports are bound, so a version.dll beside WL3.exe is never opened (GitHub issue 1). UnityPlayer.dll imports
   WINHTTP.dll too, and no shim loads that. The DLL exports every function of both system DLLs (src/version.def), so
   the same file works under either name, and each export goes to its own System32 DLL. */
typedef struct { const wchar_t *file; HMODULE module; INIT_ONCE once; } real_dll;
static real_dll real_version = {L"\\version.dll", NULL, INIT_ONCE_STATIC_INIT};
static real_dll real_winhttp = {L"\\winhttp.dll", NULL, INIT_ONCE_STATIC_INIT};

static BOOL CALLBACK load_real(PINIT_ONCE once, PVOID param, PVOID *ctx)
{
    (void)once; (void)ctx;
    real_dll *dll = (real_dll *)param;
    wchar_t path[MAX_PATH];
    UINT len = GetSystemDirectoryW(path, MAX_PATH);
    if (len == 0 || len > MAX_PATH - 20) return FALSE;
    wcscat_s(path, MAX_PATH, dll->file);
    dll->module = LoadLibraryW(path);
    return dll->module != NULL;
}

static FARPROC real_proc(real_dll *dll, const char *name)
{
    InitOnceExecuteOnce(&dll->once, load_real, dll, NULL);
    return dll->module ? GetProcAddress(dll->module, name) : NULL;
}

// Every version.dll export takes at most 8 integer/pointer arguments, so one pass-through shape
// covers them all on x64.
typedef INT_PTR (WINAPI *passthrough_fn)(INT_PTR, INT_PTR, INT_PTR, INT_PTR, INT_PTR, INT_PTR, INT_PTR, INT_PTR);

#define FORWARD(name)                                                                              \
    INT_PTR WINAPI Proxy_##name(INT_PTR a, INT_PTR b, INT_PTR c, INT_PTR d, INT_PTR e, INT_PTR f,  \
                                INT_PTR g, INT_PTR h)                                              \
    {                                                                                              \
        static passthrough_fn fn;                                                                  \
        if (!fn) fn = (passthrough_fn)real_proc(&real_version, #name);                             \
        if (!fn) { SetLastError(ERROR_PROC_NOT_FOUND); return 0; }                                 \
        return fn(a, b, c, d, e, f, g, h);                                                         \
    }

// winhttp.dll's exports take integer, pointer and handle arguments only, at most 10 (WinHttpQueryHeadersEx), and
// return a BOOL, DWORD, HINTERNET or pointer, so a 12-argument pass-through covers them all on x64. One that the
// running Windows lacks (the 22 that Windows 11 added) fails with ERROR_PROC_NOT_FOUND, as a missing import would.
typedef INT_PTR (WINAPI *passthrough12_fn)(INT_PTR, INT_PTR, INT_PTR, INT_PTR, INT_PTR, INT_PTR, INT_PTR, INT_PTR,
                                           INT_PTR, INT_PTR, INT_PTR, INT_PTR);

#define FORWARD_WINHTTP(name)                                                                      \
    INT_PTR WINAPI Proxy_##name(INT_PTR a, INT_PTR b, INT_PTR c, INT_PTR d, INT_PTR e, INT_PTR f,  \
                                INT_PTR g, INT_PTR h, INT_PTR i, INT_PTR j, INT_PTR k, INT_PTR l)  \
    {                                                                                              \
        static passthrough12_fn fn;                                                                \
        if (!fn) fn = (passthrough12_fn)real_proc(&real_winhttp, #name);                           \
        if (!fn) { SetLastError(ERROR_PROC_NOT_FOUND); return 0; }                                 \
        return fn(a, b, c, d, e, f, g, h, i, j, k, l);                                             \
    }

FORWARD(GetFileVersionInfoA)
FORWARD(GetFileVersionInfoByHandle)
FORWARD(GetFileVersionInfoExA)
FORWARD(GetFileVersionInfoExW)
FORWARD(GetFileVersionInfoSizeA)
FORWARD(GetFileVersionInfoSizeExA)
FORWARD(GetFileVersionInfoSizeExW)
FORWARD(GetFileVersionInfoSizeW)
FORWARD(GetFileVersionInfoW)
FORWARD(VerFindFileA)
FORWARD(VerFindFileW)
FORWARD(VerInstallFileA)
FORWARD(VerInstallFileW)
FORWARD(VerQueryValueA)
FORWARD(VerQueryValueW)

FORWARD_WINHTTP(DllCanUnloadNow)
FORWARD_WINHTTP(DllGetClassObject)
FORWARD_WINHTTP(Private1)
FORWARD_WINHTTP(SvchostPushServiceGlobals)
FORWARD_WINHTTP(WinHttpAddRequestHeaders)
FORWARD_WINHTTP(WinHttpAddRequestHeadersEx)
FORWARD_WINHTTP(WinHttpAutoProxySvcMain)
FORWARD_WINHTTP(WinHttpCheckPlatform)
FORWARD_WINHTTP(WinHttpCloseHandle)
FORWARD_WINHTTP(WinHttpConnect)
FORWARD_WINHTTP(WinHttpConnectionDeletePolicyEntries)
FORWARD_WINHTTP(WinHttpConnectionDeletePolicyEntriesByAppSid)
FORWARD_WINHTTP(WinHttpConnectionDeleteProxyInfo)
FORWARD_WINHTTP(WinHttpConnectionFreeNameList)
FORWARD_WINHTTP(WinHttpConnectionFreeProxyInfo)
FORWARD_WINHTTP(WinHttpConnectionFreeProxyList)
FORWARD_WINHTTP(WinHttpConnectionGetNameList)
FORWARD_WINHTTP(WinHttpConnectionGetProxyInfo)
FORWARD_WINHTTP(WinHttpConnectionGetProxyList)
FORWARD_WINHTTP(WinHttpConnectionOnlyConvert)
FORWARD_WINHTTP(WinHttpConnectionOnlyReceive)
FORWARD_WINHTTP(WinHttpConnectionOnlySend)
FORWARD_WINHTTP(WinHttpConnectionSetPolicyEntries)
FORWARD_WINHTTP(WinHttpConnectionSetProxyInfo)
FORWARD_WINHTTP(WinHttpConnectionUpdateIfIndexTable)
FORWARD_WINHTTP(WinHttpCrackUrl)
FORWARD_WINHTTP(WinHttpCreateProxyList)
FORWARD_WINHTTP(WinHttpCreateProxyManager)
FORWARD_WINHTTP(WinHttpCreateProxyResolver)
FORWARD_WINHTTP(WinHttpCreateProxyResult)
FORWARD_WINHTTP(WinHttpCreateUiCompatibleProxyString)
FORWARD_WINHTTP(WinHttpCreateUrl)
FORWARD_WINHTTP(WinHttpDetectAutoProxyConfigUrl)
FORWARD_WINHTTP(WinHttpFreeProxyResult)
FORWARD_WINHTTP(WinHttpFreeProxyResultEx)
FORWARD_WINHTTP(WinHttpFreeProxySettings)
FORWARD_WINHTTP(WinHttpFreeProxySettingsEx)
FORWARD_WINHTTP(WinHttpFreeQueryConnectionGroupResult)
FORWARD_WINHTTP(WinHttpGetDefaultProxyConfiguration)
FORWARD_WINHTTP(WinHttpGetIEProxyConfigForCurrentUser)
FORWARD_WINHTTP(WinHttpGetProxyForUrl)
FORWARD_WINHTTP(WinHttpGetProxyForUrlEx)
FORWARD_WINHTTP(WinHttpGetProxyForUrlEx2)
FORWARD_WINHTTP(WinHttpGetProxyForUrlHvsi)
FORWARD_WINHTTP(WinHttpGetProxyResult)
FORWARD_WINHTTP(WinHttpGetProxyResultEx)
FORWARD_WINHTTP(WinHttpGetProxySettingsEx)
FORWARD_WINHTTP(WinHttpGetProxySettingsResultEx)
FORWARD_WINHTTP(WinHttpGetProxySettingsVersion)
FORWARD_WINHTTP(WinHttpGetTunnelSocket)
FORWARD_WINHTTP(WinHttpOpen)
FORWARD_WINHTTP(WinHttpOpenRequest)
FORWARD_WINHTTP(WinHttpPacJsWorkerMain)
FORWARD_WINHTTP(WinHttpProbeConnectivity)
FORWARD_WINHTTP(WinHttpProtocolCompleteUpgrade)
FORWARD_WINHTTP(WinHttpProtocolReceive)
FORWARD_WINHTTP(WinHttpProtocolSend)
FORWARD_WINHTTP(WinHttpQueryAuthSchemes)
FORWARD_WINHTTP(WinHttpQueryConnectionGroup)
FORWARD_WINHTTP(WinHttpQueryDataAvailable)
FORWARD_WINHTTP(WinHttpQueryHeaders)
FORWARD_WINHTTP(WinHttpQueryHeadersEx)
FORWARD_WINHTTP(WinHttpQueryOption)
FORWARD_WINHTTP(WinHttpReadData)
FORWARD_WINHTTP(WinHttpReadDataEx)
FORWARD_WINHTTP(WinHttpReadProxySettings)
FORWARD_WINHTTP(WinHttpReadProxySettingsHvsi)
FORWARD_WINHTTP(WinHttpReceiveResponse)
FORWARD_WINHTTP(WinHttpRefreshProxySettings)
FORWARD_WINHTTP(WinHttpRegisterProxyChangeNotification)
FORWARD_WINHTTP(WinHttpResetAutoProxy)
FORWARD_WINHTTP(WinHttpResolverGetProxyForUrl)
FORWARD_WINHTTP(WinHttpSaveProxyCredentials)
FORWARD_WINHTTP(WinHttpSendRequest)
FORWARD_WINHTTP(WinHttpSetCredentials)
FORWARD_WINHTTP(WinHttpSetDefaultProxyConfiguration)
FORWARD_WINHTTP(WinHttpSetOption)
FORWARD_WINHTTP(WinHttpSetProxySettingsPerUser)
FORWARD_WINHTTP(WinHttpSetSecureLegacyServersAppCompat)
FORWARD_WINHTTP(WinHttpSetStatusCallback)
FORWARD_WINHTTP(WinHttpSetTimeouts)
FORWARD_WINHTTP(WinHttpTimeFromSystemTime)
FORWARD_WINHTTP(WinHttpTimeToSystemTime)
FORWARD_WINHTTP(WinHttpUnregisterProxyChangeNotification)
FORWARD_WINHTTP(WinHttpWebSocketClose)
FORWARD_WINHTTP(WinHttpWebSocketCompleteUpgrade)
FORWARD_WINHTTP(WinHttpWebSocketQueryCloseStatus)
FORWARD_WINHTTP(WinHttpWebSocketReceive)
FORWARD_WINHTTP(WinHttpWebSocketSend)
FORWARD_WINHTTP(WinHttpWebSocketShutdown)
FORWARD_WINHTTP(WinHttpWriteData)
FORWARD_WINHTTP(WinHttpWriteProxySettings)


/* t37-autoupdate: the self-update's start-up step (features/autoupdate.c): counts the starts of a freshly installed
   update and rolls a failing one back. 0 = it just restored the previous version.dll: no features this launch.
   Builds without autoupdate.c (WL3_FEATURES subsets) link the default below. */
int wl3_autoupdate_boot(void);
int wl3_autoupdate_boot_none(void) {return 1;}
#pragma comment(linker,"/alternatename:wl3_autoupdate_boot=wl3_autoupdate_boot_none")

/* Only one copy of the mod may start in a process. Players updating from 2.0.0 may leave its version.dll beside the
   new winhttp.dll, and Windows 10 loads both (UnityPlayer.dll imports VERSION.dll first, so the old copy starts
   first). A copy started from 2.0.1 on holds the per-process event below; an older copy is found by its log line in a
   version.dll or winhttp.dll loaded from this DLL's own folder. The copy that finds another one only passes calls
   through, and adds a line to the running copy's log saying which file to delete. */
static const char copy_marker[]="WL3MPFix %s loaded pid=";
static int image_has_marker(HMODULE m) {
    unsigned char *b=(unsigned char *)m;
    IMAGE_NT_HEADERS64 *nt=(IMAGE_NT_HEADERS64 *)(b+((IMAGE_DOS_HEADER *)b)->e_lfanew);
    IMAGE_SECTION_HEADER *s=IMAGE_FIRST_SECTION(nt);
    size_t n=sizeof(copy_marker)-1;
    for(WORD i=0;i<nt->FileHeader.NumberOfSections;i++,s++) {
        if(!(s->Characteristics&IMAGE_SCN_MEM_READ)||(s->Characteristics&IMAGE_SCN_MEM_DISCARDABLE)||s->Misc.VirtualSize<n)continue;
        const unsigned char *p=b+s->VirtualAddress,*end=p+s->Misc.VirtualSize-n;
        for(;p<=end;p++)if(*p=='W'&&!memcmp(p,copy_marker,n))return 1;
    }
    return 0;
}
static const wchar_t *file_part(const wchar_t *path) {
    const wchar_t *slash=wcsrchr(path,L'\\');
    return slash?slash+1:path;
}
/* 1 = another copy is already running in this process; its file name goes to other. */
static int other_copy_running(HINSTANCE self,wchar_t *other,size_t cap) {
    wchar_t event_name[64],mine[MAX_PATH],theirs[MAX_PATH];
    swprintf_s(event_name,64,L"Local\\WL3MPFix-active-%lu",GetCurrentProcessId());
    HANDLE e=OpenEventW(SYNCHRONIZE,FALSE,event_name);
    if(e) {CloseHandle(e);wcscpy_s(other,cap,L"another copy of WL3MPFix");return 1;}
    DWORD n=GetModuleFileNameW(self,mine,MAX_PATH);
    if(!n||n>=MAX_PATH)return 0;
    size_t dir=(size_t)(file_part(mine)-mine);
    HMODULE mods[1024];DWORD needed=0;
    if(K32EnumProcessModules(GetCurrentProcess(),mods,sizeof(mods),&needed)) {
        DWORD count=needed/sizeof(HMODULE);if(count>1024)count=1024;
        for(DWORD i=0;i<count;i++) {
            if(mods[i]==(HMODULE)self)continue;
            DWORD m=GetModuleFileNameW(mods[i],theirs,MAX_PATH);
            if(!m||m>=MAX_PATH||(size_t)(file_part(theirs)-theirs)!=dir||_wcsnicmp(theirs,mine,dir))continue;
            const wchar_t *name=file_part(theirs);
            if(_wcsicmp(name,L"version.dll")&&_wcsicmp(name,L"winhttp.dll"))continue;
            if(image_has_marker(mods[i])) {wcscpy_s(other,cap,name);return 1;}
        }
    }
    /* Kept open for the life of the process: it marks this copy as the one running. */
    CreateEventW(NULL,TRUE,FALSE,event_name);
    return 0;
}

BOOL WINAPI DllMain(HINSTANCE inst,DWORD reason,LPVOID reserved) {
    (void)reserved;
    if(reason==DLL_PROCESS_ATTACH) {
        DisableThreadLibraryCalls(inst);
        /* UnityCrashHandler also loads this proxy from the game folder. It must not reset the game log. */
        if(!GetModuleHandleW(L"UnityPlayer.dll"))return TRUE;
        wchar_t self[MAX_PATH]=L"",other[MAX_PATH]=L"";
        GetModuleFileNameW(inst,self,MAX_PATH);
        if(other_copy_running(inst,other,MAX_PATH)) {
            wl3_log_attach();
            wl3_log("WL3MPFix %s in %ls is not starting: %ls is already running the mod in this game. Delete the older "
                    "file so only one copy is left (from 2.0.1 on, the mod is winhttp.dll).",WL3_VERSION,file_part(self),other);
            return TRUE;
        }
        if(!wl3_early_init()){
            OutputDebugStringW(L"WL3 local harness: invalid arguments, directory, Unity hash/fingerprint or early patch failure; startup refused");
            if(wl3_local_test()&&wl3_local_dir()[0]&&GetFileAttributesW(wl3_local_dir())!=INVALID_FILE_ATTRIBUTES){wl3_log_init();wl3_log("DEBUG_ONLY early startup refused: arguments/directory/Unity SHA256/fingerprint/protection mismatch; no managed startup");}
            return FALSE;
        }
        wl3_log_init();wl3_log("WL3MPFix %s loaded pid=%lu as %ls",WL3_VERSION,GetCurrentProcessId(),file_part(self));
        if(wl3_local_test())wl3_log("DEBUG_ONLY early Unity SHA256 + 0x53E0F1 fingerprint PASS; 0x53E119 patched synchronously in DllMain; slot=%d",wl3_local_slot());
        if(!wl3_autoupdate_boot()){wl3_log("autoupdate: no init gate and no features this launch (plain version.dll proxy)");return TRUE;}
        if(!install_gate()) {wl3_fallback("UnityPlayer init gate unavailable; no features installed");if(wl3_local_test())return FALSE;}
    }
    return TRUE;
}




/* version.dll forwarding plus synchronous UnityPlayer GetProcAddress init gate. */
#include "framework.h"
#include "il2cpp.h"
#include "early.h"
#include <string.h>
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
static HMODULE real_version;
static INIT_ONCE real_version_once = INIT_ONCE_STATIC_INIT;

static BOOL CALLBACK load_real_version(PINIT_ONCE once, PVOID param, PVOID *ctx)
{
    (void)once; (void)param; (void)ctx;
    wchar_t path[MAX_PATH];
    UINT len = GetSystemDirectoryW(path, MAX_PATH);
    if (len == 0 || len > MAX_PATH - 20) return FALSE;
    wcscat_s(path, MAX_PATH, L"\\version.dll");
    real_version = LoadLibraryW(path);
    return real_version != NULL;
}

static FARPROC real_proc(const char *name)
{
    InitOnceExecuteOnce(&real_version_once, load_real_version, NULL, NULL);
    return real_version ? GetProcAddress(real_version, name) : NULL;
}

// Every version.dll export takes at most 8 integer/pointer arguments, so one pass-through shape
// covers them all on x64.
typedef INT_PTR (WINAPI *passthrough_fn)(INT_PTR, INT_PTR, INT_PTR, INT_PTR, INT_PTR, INT_PTR, INT_PTR, INT_PTR);

#define FORWARD(name)                                                                              \
    INT_PTR WINAPI Proxy_##name(INT_PTR a, INT_PTR b, INT_PTR c, INT_PTR d, INT_PTR e, INT_PTR f,  \
                                INT_PTR g, INT_PTR h)                                              \
    {                                                                                              \
        static passthrough_fn fn;                                                                  \
        if (!fn) fn = (passthrough_fn)real_proc(#name);                                            \
        if (!fn) { SetLastError(ERROR_PROC_NOT_FOUND); return 0; }                                 \
        return fn(a, b, c, d, e, f, g, h);                                                         \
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


/* t37-autoupdate: the self-update's start-up step (features/autoupdate.c): counts the starts of a freshly installed
   update and rolls a failing one back. 0 = it just restored the previous version.dll: no features this launch.
   Builds without autoupdate.c (WL3_FEATURES subsets) link the default below. */
int wl3_autoupdate_boot(void);
int wl3_autoupdate_boot_none(void) {return 1;}
#pragma comment(linker,"/alternatename:wl3_autoupdate_boot=wl3_autoupdate_boot_none")

BOOL WINAPI DllMain(HINSTANCE inst,DWORD reason,LPVOID reserved) {
    (void)reserved;
    if(reason==DLL_PROCESS_ATTACH) {
        DisableThreadLibraryCalls(inst);
        /* UnityCrashHandler also loads this proxy from the game folder. It must not reset the game log. */
        if(!GetModuleHandleW(L"UnityPlayer.dll"))return TRUE;
        if(!wl3_early_init()){
            OutputDebugStringW(L"WL3 local harness: invalid arguments, directory, Unity hash/fingerprint or early patch failure; startup refused");
            if(wl3_local_test()&&wl3_local_dir()[0]&&GetFileAttributesW(wl3_local_dir())!=INVALID_FILE_ATTRIBUTES){wl3_log_init();wl3_log("DEBUG_ONLY early startup refused: arguments/directory/Unity SHA256/fingerprint/protection mismatch; no managed startup");}
            return FALSE;
        }
        wl3_log_init();wl3_log("WL3MPFix %s loaded pid=%lu",WL3_VERSION,GetCurrentProcessId());
        if(wl3_local_test())wl3_log("DEBUG_ONLY early Unity SHA256 + 0x53E0F1 fingerprint PASS; 0x53E119 patched synchronously in DllMain; slot=%d",wl3_local_slot());
        if(!wl3_autoupdate_boot()){wl3_log("autoupdate: no init gate and no features this launch (plain version.dll proxy)");return TRUE;}
        if(!install_gate()) {wl3_fallback("UnityPlayer init gate unavailable; no features installed");if(wl3_local_test())return FALSE;}
    }
    return TRUE;
}




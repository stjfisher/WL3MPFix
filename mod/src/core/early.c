/* t06: kernel32-only synchronous DEBUG_ONLY startup, before Unity's native gate. */
#include "early.h"
#include <stdint.h>
#include <string.h>
#include <wchar.h>
static wl3_local_options local;
int wl3_split_args(wchar_t *text,wchar_t **args,int capacity) {
    wchar_t *r=text,*w=text; int n=0;
    while(*r) {
        while(*r==L' '||*r==L'\t'||*r==L'\r'||*r==L'\n')r++;
        if(!*r)break;
        if(n==capacity)return -1;
        args[n++]=w; int quoted=0;
        while(*r&&(quoted||(*r!=L' '&&*r!=L'\t'&&*r!=L'\r'&&*r!=L'\n'))) {
            unsigned slashes=0;
            while(*r==L'\\'){slashes++;r++;}
            if(*r==L'"') {
                for(unsigned i=0;i<slashes/2;i++)*w++=L'\\';
                if(slashes&1)*w++=*r++;else {quoted=!quoted;r++;}
            } else {
                while(slashes--)*w++=L'\\';
                if(*r&&(quoted||(*r!=L' '&&*r!=L'\t'&&*r!=L'\r'&&*r!=L'\n')))*w++=*r++;
                else break;
            }
        }
        if(quoted)return -1;
        if(*r)r++;
        *w++=0;
    }
    return n;
}
#if WL3_PUBLIC
int wl3_parse_local(const wchar_t *command,wl3_local_options *out) {
    (void)command;memset(out,0,sizeof(*out));out->slot=-1;return 1;
}
int wl3_local_test(void){return 0;}
int wl3_local_slot(void){return -1;}
const wchar_t *wl3_local_dir(void){return L"";}
int wl3_local_path(wchar_t *out,const wchar_t *relative){(void)out;(void)relative;return 0;}
#else
int wl3_parse_local(const wchar_t *command,wl3_local_options *out) {
    wchar_t buf[32768],*args[256]; int slot_seen=0,dir_seen=0;
    memset(out,0,sizeof(*out));out->slot=-1;
    if(wcslen(command)>=32768)return 0;
    wcscpy_s(buf,32768,command);int n=wl3_split_args(buf,args,256);
    if(n<0)return 0;
    for(int i=1;i<n;i++)if(!wcscmp(args[i],L"--wl3-local-test"))out->enabled=1;
    if(!out->enabled)return 1;
    for(int i=1;i<n;i++) {
        if(!wcscmp(args[i],L"--wl3-slot")) {
            if(slot_seen++||++i==n)return 0;
            if(!wcscmp(args[i],L"host"))out->slot=0;
            else if(!wcscmp(args[i],L"guest-a"))out->slot=1;
            else if(!wcscmp(args[i],L"guest-b"))out->slot=2;else return 0;
        } else if(!wcscmp(args[i],L"--wl3-dir")) {
            if(dir_seen++||++i==n||wcslen(args[i])>=MAX_PATH-40)return 0;
            /* Require a local absolute drive path, no UNC/device/relative directory. */
            if(!((args[i][0]>=L'A'&&args[i][0]<=L'Z')||(args[i][0]>=L'a'&&args[i][0]<=L'z'))||args[i][1]!=L':'||args[i][2]!=L'\\')return 0;
            wcscpy_s(out->dir,MAX_PATH,args[i]);
        }
    }
    if(!slot_seen)return 0;
    if(!dir_seen)swprintf_s(out->dir,MAX_PATH,L"C:\\WL3MPFix\\testdata\\%s",out->slot==0?L"host":out->slot==1?L"guest-a":L"guest-b");
    size_t len=wcslen(out->dir);while(len>3&&out->dir[len-1]==L'\\')out->dir[--len]=0;
    return 1;
}
int wl3_local_test(void){return local.enabled;}
int wl3_local_slot(void){return local.enabled?local.slot:-1;}
const wchar_t *wl3_local_dir(void){return local.dir;}
int wl3_local_path(wchar_t *out,const wchar_t *relative) {
    return local.enabled&&swprintf_s(out,MAX_PATH,L"%s\\%s",local.dir,relative)>0;
}
#endif
/* SHA-256, FIPS 180-4 compression; no provider/DLL loading under loader lock. */
static uint32_t rr(uint32_t x,unsigned n){return (x>>n)|(x<<(32-n));}
static void block(uint32_t h[8],const unsigned char p[64]) {
    static const uint32_t k[64]={
        0x428a2f98,0x71374491,0xb5c0fbcf,0xe9b5dba5,0x3956c25b,0x59f111f1,0x923f82a4,0xab1c5ed5,
        0xd807aa98,0x12835b01,0x243185be,0x550c7dc3,0x72be5d74,0x80deb1fe,0x9bdc06a7,0xc19bf174,
        0xe49b69c1,0xefbe4786,0x0fc19dc6,0x240ca1cc,0x2de92c6f,0x4a7484aa,0x5cb0a9dc,0x76f988da,
        0x983e5152,0xa831c66d,0xb00327c8,0xbf597fc7,0xc6e00bf3,0xd5a79147,0x06ca6351,0x14292967,
        0x27b70a85,0x2e1b2138,0x4d2c6dfc,0x53380d13,0x650a7354,0x766a0abb,0x81c2c92e,0x92722c85,
        0xa2bfe8a1,0xa81a664b,0xc24b8b70,0xc76c51a3,0xd192e819,0xd6990624,0xf40e3585,0x106aa070,
        0x19a4c116,0x1e376c08,0x2748774c,0x34b0bcb5,0x391c0cb3,0x4ed8aa4a,0x5b9cca4f,0x682e6ff3,
        0x748f82ee,0x78a5636f,0x84c87814,0x8cc70208,0x90befffa,0xa4506ceb,0xbef9a3f7,0xc67178f2};
    uint32_t w[64],a=h[0],b=h[1],c=h[2],d=h[3],e=h[4],f=h[5],g=h[6],z=h[7];
    for(int i=0;i<16;i++)w[i]=((uint32_t)p[i*4]<<24)|((uint32_t)p[i*4+1]<<16)|((uint32_t)p[i*4+2]<<8)|p[i*4+3];
    for(int i=16;i<64;i++){uint32_t x=w[i-15],y=w[i-2];w[i]=w[i-16]+(rr(x,7)^rr(x,18)^(x>>3))+w[i-7]+(rr(y,17)^rr(y,19)^(y>>10));}
    for(int i=0;i<64;i++) {uint32_t t=z+(rr(e,6)^rr(e,11)^rr(e,25))+((e&f)^(~e&g))+k[i]+w[i];uint32_t u=(rr(a,2)^rr(a,13)^rr(a,22))+((a&b)^(a&c)^(b&c));z=g;g=f;f=e;e=d+t;d=c;c=b;b=a;a=t+u;}
    h[0]+=a;h[1]+=b;h[2]+=c;h[3]+=d;h[4]+=e;h[5]+=f;h[6]+=g;h[7]+=z;
}
int wl3_sha256_file(const wchar_t *path,unsigned char digest[32]) {
    HANDLE f=CreateFileW(path,GENERIC_READ,FILE_SHARE_READ,NULL,OPEN_EXISTING,FILE_ATTRIBUTE_NORMAL,NULL);
    if(f==INVALID_HANDLE_VALUE)return 0;
    LARGE_INTEGER size;if(!GetFileSizeEx(f,&size)||size.QuadPart<0||size.QuadPart>0x7fffffff){CloseHandle(f);return 0;}
    HANDLE map=size.QuadPart?CreateFileMappingW(f,NULL,PAGE_READONLY,0,0,NULL):NULL;
    const unsigned char *p=map?MapViewOfFile(map,FILE_MAP_READ,0,0,0):NULL;
    if(size.QuadPart&&!p){if(map)CloseHandle(map);CloseHandle(f);return 0;}
    uint32_t h[8]={0x6a09e667,0xbb67ae85,0x3c6ef372,0xa54ff53a,0x510e527f,0x9b05688c,0x1f83d9ab,0x5be0cd19};
    size_t len=(size_t)size.QuadPart,full=len&~(size_t)63;
    for(size_t i=0;i<full;i+=64)block(h,p+i);
    unsigned char tail[128]={0};size_t remain=len-full;
    if(remain)memcpy(tail,p+full,remain);tail[remain]=0x80;
    size_t end=remain<56?64:128;uint64_t bits=(uint64_t)len*8;
    for(unsigned i=0;i<8;i++)tail[end-1-i]=(unsigned char)(bits>>(i*8));
    block(h,tail);if(end==128)block(h,tail+64);
    for(unsigned i=0;i<32;i++)digest[i]=(unsigned char)(h[i/4]>>(24-(i%4)*8));
    if(p)UnmapViewOfFile(p);if(map)CloseHandle(map);CloseHandle(f);return 1;
}
/* Input isolation only changes Unity's imports, never USER32 or other processes. */
static BOOL (WINAPI *real_clip_cursor)(const RECT *);
static BOOL (WINAPI *real_show_window)(HWND,int);
static DWORD (WINAPI *window_process)(HWND,LPDWORD);
static HWND (WINAPI *get_ancestor)(HWND,UINT);
static BOOL (WINAPI *real_set_window_pos)(HWND,HWND,int,int,int,int,UINT);
static HWND (WINAPI *real_set_focus)(HWND);
static HWND (WINAPI *get_focus)(void);
static HWND (WINAPI *get_foreground)(void);
static volatile LONG input_installed,clip_calls,clip_failures,warp_calls,foreground_calls,show_remaps;
static volatile LONG clip_rect_requests,clip_probe_requests;
static volatile LONG position_remaps,dxgi_installed;
static volatile LONG focus_calls,focus_blocked;
static SRWLOCK dxgi_lock=SRWLOCK_INIT;
static void **clip_import;
static const char *input_error="not attempted";
const char *wl3_early_input_error(void){return input_error;}
static int input_fail(const char *message){input_error=message;return 0;}
int wl3_nonactivating_show(int command) {
    switch(command) {
    case SW_SHOWNORMAL:case SW_RESTORE:case SW_SHOWDEFAULT:return SW_SHOWNOACTIVATE;
    case SW_SHOW:case SW_SHOWMAXIMIZED:return SW_SHOWNA;
    default:return command; /* hide/minimize/already non-activating remain unchanged */
    }
}
static BOOL WINAPI no_clip(const RECT *rect) {
    InterlockedIncrement(&clip_calls);if(rect)InterlockedIncrement(&clip_rect_requests);
    if(!real_clip_cursor(NULL))InterlockedIncrement(&clip_failures);
    return TRUE;
}
static BOOL WINAPI no_warp(int x,int y) {(void)x;(void)y;InterlockedIncrement(&warp_calls);return TRUE;}
static BOOL WINAPI no_foreground(HWND window) {(void)window;InterlockedIncrement(&foreground_calls);return TRUE;}
int wl3_block_inactive_focus(DWORD target,DWORD foreground,DWORD own){return own&&target==own&&foreground!=own;}
static HWND WINAPI focus_without_foreground(HWND window) {
    DWORD target=0,foreground=0;InterlockedIncrement(&focus_calls);
    if(window)window_process(window,&target);
    HWND fg=get_foreground();if(fg)window_process(fg,&foreground);
    if(wl3_block_inactive_focus(target,foreground,GetCurrentProcessId())) {InterlockedIncrement(&focus_blocked);return get_focus();}
    return real_set_focus(window);
}
UINT wl3_nonactivating_position(UINT flags){return flags|SWP_NOACTIVATE;}
static BOOL WINAPI position_without_activation(HWND window,HWND after,int x,int y,int width,int height,UINT flags) {
    DWORD pid=0;window_process(window,&pid);
    if(pid==GetCurrentProcessId()&&get_ancestor(window,GA_ROOT)==window) {
        UINT mapped=wl3_nonactivating_position(flags);if(mapped!=flags)InterlockedIncrement(&position_remaps);flags=mapped;
    }
    return real_set_window_pos(window,after,x,y,width,height,flags);
}
static BOOL WINAPI show_without_activation(HWND window,int command) {
    DWORD pid=0;window_process(window,&pid);
    if(pid==GetCurrentProcessId()&&get_ancestor(window,GA_ROOT)==window) {
        int mapped=wl3_nonactivating_show(command);if(mapped!=command)InterlockedIncrement(&show_remaps);command=mapped;
    }
    return real_show_window(window,command);
}
void wl3_early_input_stats(wl3_input_stats *out) {
    out->installed=InterlockedCompareExchange(&input_installed,0,0);
    out->clip_calls=InterlockedCompareExchange(&clip_calls,0,0);
    out->clip_release_failures=InterlockedCompareExchange(&clip_failures,0,0);
    out->warp_calls=InterlockedCompareExchange(&warp_calls,0,0);
    out->foreground_calls=InterlockedCompareExchange(&foreground_calls,0,0);
    out->show_remaps=InterlockedCompareExchange(&show_remaps,0,0);
    out->clip_rect_requests=InterlockedCompareExchange(&clip_rect_requests,0,0);
    out->clip_probe_requests=InterlockedCompareExchange(&clip_probe_requests,0,0);
    out->position_remaps=InterlockedCompareExchange(&position_remaps,0,0);
    out->dxgi_installed=InterlockedCompareExchange(&dxgi_installed,0,0);
    out->focus_calls=InterlockedCompareExchange(&focus_calls,0,0);
    out->focus_blocked=InterlockedCompareExchange(&focus_blocked,0,0);
}
int wl3_early_probe_clip(void) {
    if(!local.enabled||!input_installed||!clip_import)return 0;
    void *target=*(void *volatile *)clip_import;if(target!=(void *)no_clip)return 0;
    /* This cannot call the real confining API: refuse if the target ceased to be ours.
       Copy the checked pointer to close the check/use race against a foreign IAT edit. */
    BOOL (WINAPI *fn)(const RECT *);memcpy(&fn,&target,sizeof(fn));RECT rect={0,0,1,1};
    InterlockedIncrement(&clip_probe_requests);return fn(&rect)!=FALSE;
}
static int range_ok(size_t size,size_t at,size_t length){return at<=size&&length<=size-at;}
static int import_string(const unsigned char *b,size_t size,DWORD rva) {return rva<size&&memchr(b+rva,0,size-rva)!=NULL;}
static int swap_slots(void ***slots,const wl3_iat_redirect *entries,size_t count) {
    DWORD old[16]={0};size_t changed=0;
    /* Startup-only: before the relevant Unity/DXGI window operations execute. */
    for(size_t i=0;i<count;i++) {
        DWORD ignored;
        if(!VirtualProtect(slots[i],sizeof(void *),PAGE_READWRITE,&old[i]))goto rollback;
        void *was=InterlockedCompareExchangePointer((void *volatile *)slots[i],entries[i].replacement,entries[i].expected);
        if(was==entries[i].expected)changed=i+1;
        int restored=VirtualProtect(slots[i],sizeof(void *),old[i],&ignored)!=0;
        if(was!=entries[i].expected||!restored)goto rollback;
    }
    return 1;
rollback:
    while(changed) {
        size_t i=--changed;DWORD ignored;
        if(VirtualProtect(slots[i],sizeof(void *),PAGE_READWRITE,&ignored)) {
            InterlockedCompareExchangePointer((void *volatile *)slots[i],entries[i].expected,entries[i].replacement);
            VirtualProtect(slots[i],sizeof(void *),old[i],&ignored);
        }
    }
    return 0; /* Caller aborts local startup, even if protection restoration failed. */
}
static int redirect_iat(HMODULE image,const char *dll,const wl3_iat_redirect *entries,size_t count,int enabled,int delay) {
    void **slots[16]={0};
    if(!enabled)return 1; /* Strict no-flag bypass, including no memory reads. */
    if(!image||!dll||!entries||!count||count>16)return 0;
    unsigned char *b=(unsigned char *)image;IMAGE_DOS_HEADER *dos=(IMAGE_DOS_HEADER *)b;
    if(dos->e_magic!=IMAGE_DOS_SIGNATURE||dos->e_lfanew<0||dos->e_lfanew>4096-(LONG)sizeof(IMAGE_NT_HEADERS64))return 0;
    IMAGE_NT_HEADERS64 *nt=(IMAGE_NT_HEADERS64 *)(b+dos->e_lfanew);
    if(nt->Signature!=IMAGE_NT_SIGNATURE||nt->OptionalHeader.Magic!=IMAGE_NT_OPTIONAL_HDR64_MAGIC)return 0;
    size_t size=nt->OptionalHeader.SizeOfImage;
    IMAGE_DATA_DIRECTORY dir=nt->OptionalHeader.DataDirectory[delay?IMAGE_DIRECTORY_ENTRY_DELAY_IMPORT:IMAGE_DIRECTORY_ENTRY_IMPORT];
    size_t stride=delay?32:sizeof(IMAGE_IMPORT_DESCRIPTOR);
    if(!dir.VirtualAddress||!range_ok(size,dir.VirtualAddress,dir.Size)||dir.Size<stride)return 0;
    for(size_t i=0;i<count;i++) {
        if(!entries[i].name||!entries[i].expected||!entries[i].replacement)return 0;
        for(size_t j=0;j<i;j++)if(!strcmp(entries[i].name,entries[j].name))return 0;
    }
    int ended=0;
    for(size_t pos=0;pos+stride<=dir.Size;pos+=stride) {
        DWORD *d=(DWORD *)(b+dir.VirtualAddress+pos);
        DWORD name=delay?d[1]:d[3],names=delay?d[4]:d[0],iat=delay?d[3]:d[4];
        if(!name){ended=1;break;}
        if(delay&&d[0]!=1)return 0; /* Only RVA-based delay descriptors. */
        if(!import_string(b,size,name))return 0;
        if(_stricmp((const char *)(b+name),dll))continue;
        if(!names||!iat)return 0;
        for(size_t j=0;;j++) {
            size_t nr=(size_t)names+j*8,ir=(size_t)iat+j*8;
            if(!range_ok(size,nr,8)||!range_ok(size,ir,8)||(ir&7))return 0;
            ULONGLONG symbol=((IMAGE_THUNK_DATA64 *)(b+nr))->u1.AddressOfData;if(!symbol)break;
            if(IMAGE_SNAP_BY_ORDINAL64(symbol))continue;
            if(symbol>MAXDWORD-2||!import_string(b,size,(DWORD)symbol+2))return 0;
            const char *fn=(const char *)(b+(size_t)symbol+2);
            for(size_t i=0;i<count;i++)if(!strcmp(fn,entries[i].name)) {
                if(slots[i])return 0;slots[i]=(void **)(b+ir);
            }
        }
    }
    if(!ended)return 0;
    /* An interlocked compare/exchange is a write even on a failed comparison;
       preflight must use an aligned read while the IAT page is still read-only. */
    for(size_t i=0;i<count;i++)if(!slots[i]||*(void *volatile *)slots[i]!=entries[i].expected)return 0;
    return swap_slots(slots,entries,count);
}
int wl3_early_redirect_iat(HMODULE image,const char *dll,const wl3_iat_redirect *entries,size_t count,int enabled) {return redirect_iat(image,dll,entries,count,enabled,0);}
int wl3_early_redirect_delay_iat(HMODULE image,const char *dll,const wl3_iat_redirect *entries,size_t count,int enabled) {return redirect_iat(image,dll,entries,count,enabled,1);}
/* DXGI ResizeTarget uses a delay-imported SetWindowPos(flags=6) which activates
   the window independently of Unity's IAT. Install on the Unity thread before
   scene startup, never while running arbitrary renderer/window operations. */
int wl3_early_finish_input(void) {
    if(!local.enabled)return 1;
    if(dxgi_installed)return 1;
    HMODULE dxgi=GetModuleHandleW(L"dxgi.dll"),user=GetModuleHandleW(L"USER32.dll");
    if(!user||!input_installed)return input_fail("USER32 or early input guard missing");
    if(!dxgi){input_error="waiting for DXGI load/export lookup";return 2;}
    wchar_t path[MAX_PATH];unsigned char digest[32];
    static const unsigned char expected_hash[]={0xd3,0x37,0x65,0x79,0x3e,0x32,0xef,0xf6,0x5f,0x91,0x03,0xef,0xe2,0x41,0x91,0x84,0xab,0x0b,0x62,0x89,0xe6,0x9e,0x69,0xce,0x85,0xaa,0x75,0x68,0xf6,0x78,0xc3,0xb5};
    DWORD n=GetModuleFileNameW(dxgi,path,MAX_PATH);
    if(!n||n==MAX_PATH||!wl3_sha256_file(path,digest)||memcmp(digest,expected_hash,32))return input_fail("DXGI file SHA256 mismatch/unreadable");
    unsigned char *base=(unsigned char *)dxgi;
    static const unsigned char pos_thunk[]={0x48,0x8d,0x05,0x4b,0x3b,0x0b,0,0xe9,0x36,0xfe,0xff,0xff};
    static const unsigned char fg_thunk[]={0x48,0x8d,0x05,0x89,0x3a,0x0b,0,0xe9,0xdc,0xfd,0xff,0xff};
    if(memcmp(base+0x2785e,pos_thunk,sizeof(pos_thunk))||memcmp(base+0x278b8,fg_thunk,sizeof(fg_thunk)))return input_fail("DXGI delay thunk fingerprint mismatch");
    void *real_pos=(void *)GetProcAddress(user,"SetWindowPos");
    void *real_fg=(void *)GetProcAddress(user,"SetForegroundWindow");if(!real_pos||!real_fg)return input_fail("USER32 exports unavailable");
    /* All loader/file APIs occur before this short memory-only critical section.
       A concurrent GetProcAddress caller never waits on a holder that needs the loader lock. */
    AcquireSRWLockExclusive(&dxgi_lock);
    if(dxgi_installed){ReleaseSRWLockExclusive(&dxgi_lock);return 1;}
    void *pos=*(void *volatile *)(base+0xdb3b0),*fg=*(void *volatile *)(base+0xdb348);
    if((pos!=real_pos&&pos!=base+0x2785e)||(fg!=real_fg&&fg!=base+0x278b8)){ReleaseSRWLockExclusive(&dxgi_lock);return input_fail("DXGI delay pointer conflict");}
    memcpy(&real_set_window_pos,&real_pos,sizeof(real_pos));
    const wl3_iat_redirect entries[]={
        {"SetWindowPos",pos,(void *)position_without_activation},
        {"SetForegroundWindow",fg,(void *)no_foreground}
    };
    if(!wl3_early_redirect_delay_iat(dxgi,"ext-ms-win-ntuser-window-l1-1-0.dll",entries,2,1)){ReleaseSRWLockExclusive(&dxgi_lock);return input_fail("DXGI delay import verification/transaction failed");}
    input_error="ready";InterlockedExchange(&dxgi_installed,1);ReleaseSRWLockExclusive(&dxgi_lock);return 1;
}
static int install_input_redirects(HMODULE unity) {
    HMODULE user=GetModuleHandleW(L"USER32.dll");if(!user)return 0;
    real_clip_cursor=(BOOL (WINAPI *)(const RECT *))GetProcAddress(user,"ClipCursor");
    real_show_window=(BOOL (WINAPI *)(HWND,int))GetProcAddress(user,"ShowWindow");
    window_process=(DWORD (WINAPI *)(HWND,LPDWORD))GetProcAddress(user,"GetWindowThreadProcessId");
    get_ancestor=(HWND (WINAPI *)(HWND,UINT))GetProcAddress(user,"GetAncestor");
    real_set_focus=(HWND (WINAPI *)(HWND))GetProcAddress(user,"SetFocus");
    get_focus=(HWND (WINAPI *)(void))GetProcAddress(user,"GetFocus");
    get_foreground=(HWND (WINAPI *)(void))GetProcAddress(user,"GetForegroundWindow");
    if(!window_process||!get_ancestor||!get_focus||!get_foreground)return 0;
    const wl3_iat_redirect entries[]={
        {"ClipCursor",(void *)real_clip_cursor,(void *)no_clip},
        {"SetCursorPos",(void *)GetProcAddress(user,"SetCursorPos"),(void *)no_warp},
        {"SetForegroundWindow",(void *)GetProcAddress(user,"SetForegroundWindow"),(void *)no_foreground},
        {"ShowWindow",(void *)real_show_window,(void *)show_without_activation},
        {"SetFocus",(void *)real_set_focus,(void *)focus_without_foreground}
    };
    if(!wl3_early_redirect_iat(unity,"USER32.dll",entries,5,local.enabled))return 0;
    /* Exact import RVA independently audited in the required SHA256 Unity build. */
    clip_import=(void **)((unsigned char *)unity+0x141FC38);
    if(*clip_import!=(void *)no_clip)return 0;
    InterlockedExchange(&input_installed,1);return 1;
}
/* t26-harness-lowres: local-test PlayerPrefs name guard. This UnityPlayer build (SHA256 below) writes
   PlayerPrefs immediately to the registry with ADVAPI32 RegSetValueExA (IAT RVA 0x141F058; callers 0x53D0A6,
   0x53FBD3 SetFloat, 0x53FC85 SetInt, 0x540666 SetString, 0x5414F4) and deletes with RegDeleteValueA
   (IAT 0x141F068; 0x53B71A/0x53B73B). Startup copies -screen-width/-height/-fullscreen into "Screenmanager *"
   (0x541172..0x5412C6) and every native resolution change re-saves them (0x53D830). A test instance drops
   writes/deletes of display, quality and Unity session-counter names and reports success (t26 semantics,
   kept by t41 on top of the sandbox below, so the seeded owner display/quality values stay as they are). */
static volatile LONG prefs_installed,prefs_blocked,prefs_passed;
static SRWLOCK prefs_lock=SRWLOCK_INIT;
static char prefs_names[2][32][64];static size_t prefs_name_count[2];
static size_t prefs_base_length(const char *name) { /* strip Unity's "_h<decimal hash>" suffix */
    size_t n=strlen(name),end=n;
    while(end&&name[end-1]>='0'&&name[end-1]<='9')end--;
    return end<n&&end>=2&&name[end-1]=='h'&&name[end-2]=='_'?end-2:n;
}
int wl3_prefs_guarded(const char *name) {
    static const char *const prefixes[]={"Screenmanager ","QUALITY_"};
    static const char *const exact[]={"UnitySelectMonitor","UnityGraphicsQuality","ResolutionWidth","ResolutionHeight",
        "RefreshRate","FullScreenMode","VSync","TextureQuality","ShadowQuality","VisualEffectsQuality","LightingQuality",
        "ViewDistance","unity.player_session_count","unity.player_sessionid"};
    if(!name)return 0;
    for(size_t i=0;i<sizeof(prefixes)/sizeof(*prefixes);i++)if(!strncmp(name,prefixes[i],strlen(prefixes[i])))return 1;
    size_t len=prefs_base_length(name);
    for(size_t i=0;i<sizeof(exact)/sizeof(*exact);i++)if(strlen(exact[i])==len&&!strncmp(name,exact[i],len))return 1;
    return 0;
}
static void prefs_note(int passed,const char *name) {
    size_t len=name?prefs_base_length(name):6,i;if(len>63)len=63;
    if(!name)name="(null)";
    AcquireSRWLockExclusive(&prefs_lock);
    for(i=0;i<prefs_name_count[passed];i++)if(!strncmp(prefs_names[passed][i],name,len)&&!prefs_names[passed][i][len])break;
    if(i==prefs_name_count[passed]&&i<32){memcpy(prefs_names[passed][i],name,len);prefs_names[passed][i][len]=0;prefs_name_count[passed]++;}
    ReleaseSRWLockExclusive(&prefs_lock);
}
void wl3_early_prefs_stats(wl3_prefs_stats *out) {
    out->installed=InterlockedCompareExchange(&prefs_installed,0,0);
    out->blocked=InterlockedCompareExchange(&prefs_blocked,0,0);
    out->passed=InterlockedCompareExchange(&prefs_passed,0,0);
}
int wl3_early_prefs_name(int passed,size_t index,char *out,size_t capacity) {
    int found=0;if(!out||!capacity)return 0;out[0]=0;passed=passed!=0;
    AcquireSRWLockShared(&prefs_lock);
    if(index<prefs_name_count[passed]){strncpy_s(out,capacity,prefs_names[passed][index],_TRUNCATE);found=1;}
    ReleaseSRWLockShared(&prefs_lock);return found;
}
/* t41-harness-isolation: local-test PlayerPrefs SANDBOX. Every key UnityPlayer opens, creates or deletes by a path
   that resolves to the owner's PlayerPrefs key (HKCU\Software\InxileEntertainment\Wasteland 3, or its
   Software\AppDataLow\Software\... form) is redirected to HKCU\Software\WL3MPFix-LocalTest\PlayerPrefs\<slot>.
   Evidence (agents/t41-harness-isolation/REPORT.md section 3, UnityPlayer SHA256 f7007c98...): UnityPlayer's
   registry imports are exactly ADVAPI32 RegSetValueExA 0x141F058, RegQueryValueExA 0x141F060, RegDeleteValueA
   0x141F068, RegCreateKeyW 0x141F070, RegSetValueExW 0x141F098, RegQueryValueExW 0x141F0A0, RegOpenKeyExW 0x141F0A8,
   RegCreateKeyExW 0x141F0B0, RegCloseKey 0x141F0B8 and SHLWAPI SHDeleteKeyW 0x141F9B0 (no delay imports, no enum, no
   A-variant open). The PlayerPrefs key handle (ctor 0x539F80, path builder 0x53B800 = "Software\" or
   "Software\AppDataLow\Software\" + company + "\" + product) opens HKCU with RegCreateKeyW (0x53A071, writers) or
   RegOpenKeyExW KEY_READ (0x53A08C, readers); every RegSetValueExA/RegQueryValueExA/RegDeleteValueA call site
   uses such a handle (ctor callers 0x53B6F0, 0x53B9AB, 0x53BAD6, 0x53C403, 0x53CAA0, 0x53D056, 0x53FB6B, 0x53FC26,
   0x5405F7, 0x541497). DeleteAll opens the company key (RegOpenKeyExW 0x53B685, DELETE) and calls
   SHDeleteKeyW(h, product) (0x53B697, the only SHDeleteKeyW site). Other sites: Unity DeviceId (0x50AB99..0x50AC7E,
   HKCU\Software\Unity Technologies) and a read-only KEY_QUERY_VALUE string reader (0x5161A0).
   Rules: open/create of an owner path -> the sandbox path (handle tracked); A-variant value set/query/delete accept
   ONLY tracked sandbox handles (all their call sites are PlayerPrefs) and refuse anything else; RegSetValueExW refuses
   a handle whose kernel name is the owner key; SHDeleteKeyW deletes the sandbox when its target is the owner key and
   refuses every other target. RegQueryValueExW (DeviceId, read-only reader) stays untouched: it can only read.
   All nine slots are installed in DllMain, all-or-nothing, or local startup is refused. */
typedef LONG (WINAPI *reg_set_a_fn)(HKEY,LPCSTR,DWORD,DWORD,const BYTE *,DWORD);
typedef LONG (WINAPI *reg_query_a_fn)(HKEY,LPCSTR,LPDWORD,LPDWORD,LPBYTE,LPDWORD);
typedef LONG (WINAPI *reg_delete_a_fn)(HKEY,LPCSTR);
typedef LONG (WINAPI *reg_create_w_fn)(HKEY,LPCWSTR,PHKEY);
typedef LONG (WINAPI *reg_set_w_fn)(HKEY,LPCWSTR,DWORD,DWORD,const BYTE *,DWORD);
typedef LONG (WINAPI *reg_open_w_fn)(HKEY,LPCWSTR,DWORD,REGSAM,PHKEY);
typedef LONG (WINAPI *reg_create_ex_w_fn)(HKEY,LPCWSTR,DWORD,LPWSTR,DWORD,REGSAM,const LPSECURITY_ATTRIBUTES,PHKEY,LPDWORD);
typedef LONG (WINAPI *reg_close_fn)(HKEY);
typedef LONG (WINAPI *sh_delete_w_fn)(HKEY,LPCWSTR);
typedef LONG (NTAPI *nt_query_key_fn)(HANDLE,int,PVOID,ULONG,PULONG);
static reg_set_a_fn real_reg_set;static reg_query_a_fn real_reg_query;static reg_delete_a_fn real_reg_delete;
static reg_create_w_fn real_reg_create;static reg_set_w_fn real_reg_set_w;static reg_open_w_fn real_reg_open;
static reg_create_ex_w_fn real_reg_create_ex;static reg_close_fn real_reg_close;static sh_delete_w_fn real_sh_delete;
static nt_query_key_fn nt_query_key;
static wchar_t prefs_sandbox[96];
#define PREFS_PATH 1024
#define PREFS_TRACK 128
#define PREFS_COUNT(a) (sizeof(a)/sizeof((a)[0]))
static HKEY prefs_tracked[PREFS_TRACK];static LONG prefs_tracked_count;static SRWLOCK prefs_handles=SRWLOCK_INIT;
static volatile LONG sb_installed,sb_redirects,sb_open_failures,sb_overflow,sb_writes,sb_reads,sb_refused_writes,
    sb_refused_reads,sb_deletes,sb_refused_deletes,sb_owner_refusals,sb_peak;
static wchar_t prefs_fold(wchar_t c){return c>=L'a'&&c<=L'z'?(wchar_t)(c-(L'a'-L'A')):c;}
size_t wl3_prefs_owner_prefix(const wchar_t *rel) {
    static const wchar_t *const forms[]={L"Software\\InxileEntertainment\\Wasteland 3",
        L"Software\\AppDataLow\\Software\\InxileEntertainment\\Wasteland 3"};
    if(!rel)return 0;
    for(size_t f=0;f<PREFS_COUNT(forms);f++) {
        size_t i=0;
        while(forms[f][i]&&prefs_fold(rel[i])==prefs_fold(forms[f][i]))i++;
        if(!forms[f][i]&&(!rel[i]||rel[i]==L'\\'))return i; /* the owner key itself or a subkey of it */
    }
    return 0;
}
int wl3_prefs_sandbox_map(const wchar_t *rel,const wchar_t *sandbox,wchar_t *out,size_t capacity) {
    size_t n,a,b;
    if(!rel||!sandbox||!out||!capacity)return -1;
    while(*rel==L'\\')rel++;
    n=wl3_prefs_owner_prefix(rel);if(!n)return 0;
    a=wcslen(sandbox);b=wcslen(rel+n);if(!a||a+b+1>capacity)return -1;
    memcpy(out,sandbox,a*sizeof(wchar_t));memcpy(out+a,rel+n,(b+1)*sizeof(wchar_t));return 1;
}
int wl3_prefs_kernel_relative(const wchar_t *name,size_t length,wchar_t *out,size_t capacity) {
    static const wchar_t root[]=L"\\REGISTRY\\USER\\";size_t r=PREFS_COUNT(root)-1,i;
    if(!name||!out||!capacity||length<=r)return 0;
    for(i=0;i<r;i++)if(prefs_fold(name[i])!=prefs_fold(root[i]))return 0;
    for(i=r;i<length&&name[i]&&name[i]!=L'\\';i++){}
    if(i==r)return 0;                 /* empty hive name */
    if(i<length&&name[i]==L'\\')i++;  /* past the hive (SID) component */
    if(length-i+1>capacity)return 0;
    memcpy(out,name+i,(length-i)*sizeof(wchar_t));out[length-i]=0;return 1;
}
/* (key, subkey) -> path relative to a user hive. 0 = another hive, unknown or unresolvable. Unity's PlayerPrefs
   always passes HKEY_CURRENT_USER; other handles are resolved through their kernel name (NtQueryKey). */
static int key_relative(HKEY key,LPCWSTR sub,wchar_t *out,size_t capacity) {
    size_t n=0;out[0]=0;
    if(key==HKEY_CURRENT_USER) {}
    else if((ULONG_PTR)key>=(ULONG_PTR)HKEY_CLASSES_ROOT&&(ULONG_PTR)key<=(ULONG_PTR)HKEY_CLASSES_ROOT+0x0F)return 0;
    else {
        struct {ULONG length;wchar_t name[PREFS_PATH];} info;ULONG got=0;
        if(!key||!nt_query_key||nt_query_key((HANDLE)key,3 /* KeyNameInformation */,&info,sizeof(info),&got)<0)return 0;
        if(info.length>sizeof(info.name)||!wl3_prefs_kernel_relative(info.name,info.length/sizeof(wchar_t),out,capacity))return 0;
        n=wcslen(out);
    }
    if(sub&&sub[0]) {
        size_t s=wcslen(sub);
        if(n+(n?1:0)+s+1>capacity)return 0;
        if(n)out[n++]=L'\\';
        memcpy(out+n,sub,(s+1)*sizeof(wchar_t));
    }
    return 1;
}
static int is_tracked(HKEY key) {
    int found=0;AcquireSRWLockShared(&prefs_handles);
    for(LONG i=0;i<prefs_tracked_count;i++)if(prefs_tracked[i]==key){found=1;break;}
    ReleaseSRWLockShared(&prefs_handles);return found;
}
static int track(HKEY key) {
    int ok=0;AcquireSRWLockExclusive(&prefs_handles);
    if(prefs_tracked_count<PREFS_TRACK) {
        prefs_tracked[prefs_tracked_count++]=key;ok=1;
        if(prefs_tracked_count>sb_peak)InterlockedExchange(&sb_peak,prefs_tracked_count);
    }
    ReleaseSRWLockExclusive(&prefs_handles);return ok;
}
static void untrack(HKEY key) {
    AcquireSRWLockExclusive(&prefs_handles);
    for(LONG i=0;i<prefs_tracked_count;i++)if(prefs_tracked[i]==key){prefs_tracked[i]=prefs_tracked[--prefs_tracked_count];break;}
    ReleaseSRWLockExclusive(&prefs_handles);
}
/* 1 = owner path mapped into out, 0 = pass through, -1 = refuse (overflow). */
static int sandbox_target(HKEY key,LPCWSTR sub,wchar_t *out) {
    wchar_t rel[PREFS_PATH];
    if(!key_relative(key,sub,rel,PREFS_PATH))return 0;
    return wl3_prefs_sandbox_map(rel,prefs_sandbox,out,PREFS_PATH);
}
static LONG redirected(LONG rc,PHKEY result) {
    InterlockedIncrement(&sb_redirects);
    if(rc!=ERROR_SUCCESS){InterlockedIncrement(&sb_open_failures);return rc;}
    if(!result||!*result)return rc;
    if(!track(*result)){InterlockedIncrement(&sb_overflow);real_reg_close(*result);*result=NULL;return ERROR_NOT_ENOUGH_MEMORY;}
    return rc;
}
static LONG WINAPI sb_open(HKEY key,LPCWSTR sub,DWORD options,REGSAM sam,PHKEY result) {
    wchar_t mapped[PREFS_PATH];int m=sandbox_target(key,sub,mapped);
    if(!m)return real_reg_open(key,sub,options,sam,result);
    if(m<0){InterlockedIncrement(&sb_open_failures);return ERROR_ACCESS_DENIED;}
    return redirected(real_reg_open(HKEY_CURRENT_USER,mapped,options,sam,result),result);
}
static LONG WINAPI sb_create(HKEY key,LPCWSTR sub,PHKEY result) {
    wchar_t mapped[PREFS_PATH];int m=sandbox_target(key,sub,mapped);
    if(!m)return real_reg_create(key,sub,result);
    if(m<0){InterlockedIncrement(&sb_open_failures);return ERROR_ACCESS_DENIED;}
    return redirected(real_reg_create(HKEY_CURRENT_USER,mapped,result),result);
}
static LONG WINAPI sb_create_ex(HKEY key,LPCWSTR sub,DWORD reserved,LPWSTR cls,DWORD options,REGSAM sam,
                                const LPSECURITY_ATTRIBUTES sa,PHKEY result,LPDWORD disposition) {
    wchar_t mapped[PREFS_PATH];int m=sandbox_target(key,sub,mapped);
    if(!m)return real_reg_create_ex(key,sub,reserved,cls,options,sam,sa,result,disposition);
    if(m<0){InterlockedIncrement(&sb_open_failures);return ERROR_ACCESS_DENIED;}
    return redirected(real_reg_create_ex(HKEY_CURRENT_USER,mapped,reserved,cls,options,sam,sa,result,disposition),result);
}
static LONG WINAPI sb_close(HKEY key) {untrack(key);return real_reg_close(key);}
static LONG WINAPI sb_query_a(HKEY key,LPCSTR name,LPDWORD reserved,LPDWORD type,LPBYTE data,LPDWORD size) {
    if(!is_tracked(key)){InterlockedIncrement(&sb_refused_reads);return ERROR_ACCESS_DENIED;}
    InterlockedIncrement(&sb_reads);return real_reg_query(key,name,reserved,type,data,size);
}
static LONG WINAPI sb_set_a(HKEY key,LPCSTR name,DWORD reserved,DWORD type,const BYTE *data,DWORD size) {
    if(!is_tracked(key)){InterlockedIncrement(&sb_refused_writes);return ERROR_ACCESS_DENIED;}
    if(wl3_prefs_guarded(name)){InterlockedIncrement(&prefs_blocked);prefs_note(0,name);return ERROR_SUCCESS;}
    InterlockedIncrement(&prefs_passed);InterlockedIncrement(&sb_writes);prefs_note(1,name);
    return real_reg_set(key,name,reserved,type,data,size);
}
static LONG WINAPI sb_delete_a(HKEY key,LPCSTR name) {
    if(!is_tracked(key)){InterlockedIncrement(&sb_refused_writes);return ERROR_ACCESS_DENIED;}
    if(wl3_prefs_guarded(name)){InterlockedIncrement(&prefs_blocked);prefs_note(0,name);return ERROR_SUCCESS;}
    InterlockedIncrement(&prefs_passed);InterlockedIncrement(&sb_writes);prefs_note(1,name);return real_reg_delete(key,name);
}
static LONG WINAPI sb_set_w(HKEY key,LPCWSTR name,DWORD reserved,DWORD type,const BYTE *data,DWORD size) {
    wchar_t rel[PREFS_PATH];const wchar_t *r=rel;
    if(!is_tracked(key)&&key_relative(key,NULL,rel,PREFS_PATH)) {
        while(*r==L'\\')r++;
        if(wl3_prefs_owner_prefix(r)){InterlockedIncrement(&sb_owner_refusals);return ERROR_ACCESS_DENIED;}
    }
    return real_reg_set_w(key,name,reserved,type,data,size);
}
static LONG WINAPI sb_sh_delete(HKEY key,LPCWSTR sub) {
    wchar_t mapped[PREFS_PATH];
    if(sandbox_target(key,sub,mapped)!=1){InterlockedIncrement(&sb_refused_deletes);return ERROR_ACCESS_DENIED;}
    InterlockedIncrement(&sb_deletes);return real_sh_delete(HKEY_CURRENT_USER,mapped);
}
void wl3_early_prefs_sandbox_stats(wl3_prefs_sandbox_stats *out) {
    out->installed=InterlockedCompareExchange(&sb_installed,0,0);
    out->redirects=InterlockedCompareExchange(&sb_redirects,0,0);
    out->open_failures=InterlockedCompareExchange(&sb_open_failures,0,0);
    out->track_overflow=InterlockedCompareExchange(&sb_overflow,0,0);
    out->writes=InterlockedCompareExchange(&sb_writes,0,0);
    out->reads=InterlockedCompareExchange(&sb_reads,0,0);
    out->refused_writes=InterlockedCompareExchange(&sb_refused_writes,0,0);
    out->refused_reads=InterlockedCompareExchange(&sb_refused_reads,0,0);
    out->deletes=InterlockedCompareExchange(&sb_deletes,0,0);
    out->refused_deletes=InterlockedCompareExchange(&sb_refused_deletes,0,0);
    out->owner_refusals=InterlockedCompareExchange(&sb_owner_refusals,0,0);
    out->tracked_peak=InterlockedCompareExchange(&sb_peak,0,0);
    AcquireSRWLockShared(&prefs_handles);out->tracked_now=prefs_tracked_count;ReleaseSRWLockShared(&prefs_handles);
}
const wchar_t *wl3_early_prefs_sandbox_key(void){return sb_installed?prefs_sandbox:L"";}
/* Undo already swapped slots (CAS back, only where the slot still holds our replacement). */
static void prefs_rollback(unsigned char *b,const DWORD *rvas,void *const *replacement,void *const *original,size_t count) {
    for(size_t i=0;i<count;i++) {
        void **slot=(void **)(b+rvas[i]);DWORD old,ignored;
        if(VirtualProtect(slot,sizeof(void *),PAGE_READWRITE,&old)) {
            InterlockedCompareExchangePointer((void *volatile *)slot,original[i],replacement[i]);
            VirtualProtect(slot,sizeof(void *),old,&ignored);
        }
    }
}
static int install_prefs_sandbox(HMODULE unity) {
    static const wchar_t *const slots[]={L"host",L"guest-a",L"guest-b"};
    static const char *const names[]={"RegSetValueExA","RegQueryValueExA","RegDeleteValueA","RegCreateKeyW","RegSetValueExW",
        "RegOpenKeyExW","RegCreateKeyExW","RegCloseKey","SHDeleteKeyW"};
    /* Exact import RVAs audited in the required SHA256 Unity build (same order as names; the last is SHLWAPI). */
    static const DWORD rvas[]={0x141F058,0x141F060,0x141F068,0x141F070,0x141F098,0x141F0A8,0x141F0B0,0x141F0B8,0x141F9B0};
    void *const replacement[]={(void *)sb_set_a,(void *)sb_query_a,(void *)sb_delete_a,(void *)sb_create,(void *)sb_set_w,
        (void *)sb_open,(void *)sb_create_ex,(void *)sb_close,(void *)sb_sh_delete};
    void *original[9];unsigned char *b=(unsigned char *)unity;wl3_iat_redirect adv[8],sh[1];
    HMODULE advapi=GetModuleHandleW(L"ADVAPI32.dll"),shl=GetModuleHandleW(L"SHLWAPI.dll"),ntdll=GetModuleHandleW(L"ntdll.dll");
    if(!advapi||!shl||!ntdll||local.slot<0||local.slot>2)return 0;
    if(wcscpy_s(prefs_sandbox,PREFS_COUNT(prefs_sandbox),WL3_PREFS_SANDBOX_ROOT L"\\")||
       wcscat_s(prefs_sandbox,PREFS_COUNT(prefs_sandbox),slots[local.slot]))return 0;
    for(size_t i=0;i<9;i++)if(!(original[i]=(void *)GetProcAddress(i==8?shl:advapi,names[i])))return 0;
    { FARPROC q=GetProcAddress(ntdll,"NtQueryKey");if(!q)return 0;memcpy(&nt_query_key,&q,sizeof(q)); }
    memcpy(&real_reg_set,&original[0],sizeof(void *));memcpy(&real_reg_query,&original[1],sizeof(void *));
    memcpy(&real_reg_delete,&original[2],sizeof(void *));memcpy(&real_reg_create,&original[3],sizeof(void *));
    memcpy(&real_reg_set_w,&original[4],sizeof(void *));memcpy(&real_reg_open,&original[5],sizeof(void *));
    memcpy(&real_reg_create_ex,&original[6],sizeof(void *));memcpy(&real_reg_close,&original[7],sizeof(void *));
    memcpy(&real_sh_delete,&original[8],sizeof(void *));
    for(size_t i=0;i<8;i++){adv[i].name=names[i];adv[i].expected=original[i];adv[i].replacement=replacement[i];}
    sh[0].name=names[8];sh[0].expected=original[8];sh[0].replacement=replacement[8];
    if(!wl3_early_redirect_iat(unity,"SHLWAPI.dll",sh,1,local.enabled))return 0;
    if(!wl3_early_redirect_iat(unity,"ADVAPI32.dll",adv,8,local.enabled)){prefs_rollback(b,rvas+8,replacement+8,original+8,1);return 0;}
    for(size_t i=0;i<9;i++)if(*(void *volatile *)(b+rvas[i])!=replacement[i]){prefs_rollback(b,rvas,replacement,original,9);return 0;}
    InterlockedExchange(&sb_installed,1);InterlockedExchange(&prefs_installed,1);return 1;
}
int wl3_early_init(void) {
    if(!wl3_parse_local(GetCommandLineW(),&local))return 0;
    if(!local.enabled)return 1;
    unsigned char *base=(unsigned char *)GetModuleHandleW(L"UnityPlayer.dll");
    if(!base)return 0;
    static const unsigned char hash[32]={0xf7,0x00,0x7c,0x98,0xe9,0x5e,0x35,0x6e,0xb4,0xad,0x5f,0xe4,0x89,0xfe,0x57,0xe7,0xa2,0x77,0x37,0x3a,0x0f,0x07,0x44,0x58,0xb9,0x41,0x6b,0xc2,0x2a,0xc7,0x51,0x19};
    static const unsigned char before[]={0x84,0xc0,0x75,0x14,0x48,0x8d,0x0d,0x74,0x09,0xf6,0x00,0xe8,0xdf,0xbb,0x05,0x00,0x84,0xc0,0x75,0x04,0x32,0xdb,0xeb,0x04,0x41,0x0f,0xb6,0xdf,0x48,0x8d,0x4c,0x24,0x58,0xe8,0x39,0x9e,0xb4,0xff,0x84,0xdb,0x0f,0x84,0x99,0x01,0x00,0x00};
    static const unsigned char after[]={0xe9,0x9a,0x01,0x00,0x00,0x90};
    wchar_t path[MAX_PATH];unsigned char digest[32];
    DWORD n=GetModuleFileNameW((HMODULE)base,path,MAX_PATH);
    if(!n||n==MAX_PATH||!wl3_sha256_file(path,digest)||memcmp(hash,digest,32))return 0;
    IMAGE_NT_HEADERS64 *nt=(IMAGE_NT_HEADERS64 *)(base+((IMAGE_DOS_HEADER *)base)->e_lfanew);
    if(nt->OptionalHeader.SizeOfImage<0x53E11F||memcmp(base+0x53E0F1,before,sizeof(before)))return 0;
    /* Driver precreates directory; refuse an absent location instead of leaking logs/saves. */
    DWORD attr=GetFileAttributesW(local.dir);if(attr==INVALID_FILE_ATTRIBUTES||!(attr&FILE_ATTRIBUTE_DIRECTORY))return 0;
    if(!install_input_redirects((HMODULE)base))return 0;
    if(!install_prefs_sandbox((HMODULE)base))return 0; /* t26/t41: PlayerPrefs only in the per-slot sandbox key */
    DWORD old,ignored;if(!VirtualProtect(base+0x53E119,6,PAGE_EXECUTE_READWRITE,&old))return 0;
    memcpy(base+0x53E119,after,6);
    int ok=FlushInstructionCache(GetCurrentProcess(),base+0x53E119,6)!=0;
    if(!VirtualProtect(base+0x53E119,6,old,&ignored))ok=0;
    return ok;
}

#include "../src/core/early.h"
#include <stdio.h>
#include <string.h>
#define CHECK(x) do{if(!(x)){printf("FAIL input line %d: %s\n",__LINE__,#x);return 1;}}while(0)
static int original(void){return 17;}
static int replacement(void){return 29;}
static void make_image(unsigned char *b) {
    memset(b,0,8192);IMAGE_DOS_HEADER *dos=(IMAGE_DOS_HEADER *)b;dos->e_magic=IMAGE_DOS_SIGNATURE;dos->e_lfanew=128;
    IMAGE_NT_HEADERS64 *nt=(IMAGE_NT_HEADERS64 *)(b+128);nt->Signature=IMAGE_NT_SIGNATURE;nt->OptionalHeader.Magic=IMAGE_NT_OPTIONAL_HDR64_MAGIC;
    nt->OptionalHeader.SizeOfImage=8192;nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT].VirtualAddress=512;nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT].Size=40;
    IMAGE_IMPORT_DESCRIPTOR *d=(IMAGE_IMPORT_DESCRIPTOR *)(b+512);d->Name=600;d->OriginalFirstThunk=768;d->FirstThunk=4096;
    strcpy_s((char *)b+600,32,"USER32.dll");const char *names[]={"ClipCursor","SetCursorPos","SetForegroundWindow","ShowWindow","CreateWindowExW","SetFocus","SetCapture","SetWindowPos"};
    for(size_t i=0;i<8;i++){size_t at=1024+i*64;strcpy_s((char *)b+at+2,62,names[i]);((IMAGE_THUNK_DATA64 *)(b+768))[i].u1.AddressOfData=at;((void **)(b+4096))[i]=(void *)original;}
}
int main(void) {
    CHECK(wl3_early_redirect_iat((HMODULE)1,NULL,NULL,99,0)); /* disabled means NO READ */
    CHECK(!wl3_early_probe_clip()); /* disabled probe cannot touch desktop APIs */
    CHECK(wl3_early_redirect_delay_iat((HMODULE)1,NULL,NULL,99,0));
    CHECK(wl3_early_finish_input()); /* disabled late stage performs no module work */
    CHECK(wl3_block_inactive_focus(7,8,7));
    CHECK(!wl3_block_inactive_focus(7,7,7));
    CHECK(!wl3_block_inactive_focus(0,8,7));
    CHECK(!wl3_block_inactive_focus(8,9,7));
    CHECK(wl3_nonactivating_position(6)==(6|SWP_NOACTIVATE));
    CHECK(wl3_nonactivating_position(SWP_NOACTIVATE|SWP_NOSIZE)==(SWP_NOACTIVATE|SWP_NOSIZE));
    CHECK(wl3_nonactivating_show(SW_SHOWNORMAL)==SW_SHOWNOACTIVATE);
    CHECK(wl3_nonactivating_show(SW_SHOW)==SW_SHOWNA);
    CHECK(wl3_nonactivating_show(SW_SHOWMAXIMIZED)==SW_SHOWNA);
    CHECK(wl3_nonactivating_show(SW_RESTORE)==SW_SHOWNOACTIVATE);
    CHECK(wl3_nonactivating_show(SW_SHOWDEFAULT)==SW_SHOWNOACTIVATE);
    int unchanged[]={SW_HIDE,SW_SHOWMINIMIZED,SW_MINIMIZE,SW_SHOWMINNOACTIVE,SW_FORCEMINIMIZE,SW_SHOWNOACTIVATE,SW_SHOWNA,123};
    for(size_t i=0;i<sizeof(unchanged)/sizeof(*unchanged);i++)CHECK(wl3_nonactivating_show(unchanged[i])==unchanged[i]);
    unsigned char *b=VirtualAlloc(NULL,8192,MEM_COMMIT|MEM_RESERVE,PAGE_READWRITE);CHECK(b);make_image(b);
    wl3_iat_redirect entries[]={
        {"ClipCursor",(void *)original,(void *)replacement},{"SetCursorPos",(void *)original,(void *)replacement},
        {"SetForegroundWindow",(void *)original,(void *)replacement},{"ShowWindow",(void *)original,(void *)replacement},{"SetFocus",(void *)original,(void *)replacement}};
    unsigned char before[8192];memcpy(before,b,8192);
    CHECK(wl3_early_redirect_iat((HMODULE)b,"USER32.dll",entries,5,0)&&!memcmp(before,b,8192));
    ((void **)(b+4096))[5]=(void *)replacement;memcpy(before,b,8192);
    CHECK(!wl3_early_redirect_iat((HMODULE)b,"USER32.dll",entries,5,1)&&!memcmp(before,b,8192)); /* last mismatch => none written */
    make_image(b);entries[4].name="Absent";memcpy(before,b,8192);
    CHECK(!wl3_early_redirect_iat((HMODULE)b,"USER32.dll",entries,5,1)&&!memcmp(before,b,8192));entries[4].name="SetFocus";
    DWORD old;CHECK(VirtualProtect(b+4096,4096,PAGE_READONLY,&old));
    CHECK(wl3_early_redirect_iat((HMODULE)b,"user32.DLL",entries,5,1));
    for(int i=0;i<4;i++)CHECK(((void **)(b+4096))[i]==(void *)replacement);
    CHECK(((void **)(b+4096))[5]==(void *)replacement);
    CHECK(((void **)(b+4096))[4]==(void *)original&&((void **)(b+4096))[6]==(void *)original&&((void **)(b+4096))[7]==(void *)original);
    int (*fn)(void);memcpy(&fn,b+4096,sizeof(fn));CHECK(fn()==29);
    MEMORY_BASIC_INFORMATION info;CHECK(VirtualQuery(b+4096,&info,sizeof(info))&&info.Protect==PAGE_READONLY);
    memcpy(before,b,8192);CHECK(!wl3_early_redirect_iat((HMODULE)b,"USER32.dll",entries,5,1)&&!memcmp(before,b,8192));
    CHECK(VirtualProtect(b+4096,4096,PAGE_READWRITE,&old));make_image(b);
    IMAGE_NT_HEADERS64 *nt=(IMAGE_NT_HEADERS64 *)(b+128);
    nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_DELAY_IMPORT].VirtualAddress=512;
    nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_DELAY_IMPORT].Size=64;
    memset(b+512,0,64);DWORD *d=(DWORD *)(b+512);d[0]=1;d[1]=600;d[3]=4096;d[4]=768;
    wl3_iat_redirect delayed[]={{"SetForegroundWindow",(void *)original,(void *)replacement},{"SetWindowPos",b+6144,(void *)replacement}};
    ((void **)(b+4096))[7]=b+6144; /* exact unresolved thunk address, no call to thunk */
    memcpy(before,b,8192);delayed[1].expected=(void *)original;
    CHECK(!wl3_early_redirect_delay_iat((HMODULE)b,"USER32.dll",delayed,2,1)&&!memcmp(before,b,8192));
    delayed[1].expected=b+6144;
    CHECK(VirtualProtect(b+4096,4096,PAGE_READONLY,&old));
    CHECK(wl3_early_redirect_delay_iat((HMODULE)b,"USER32.dll",delayed,2,1));
    CHECK(((void **)(b+4096))[2]==(void *)replacement&&((void **)(b+4096))[7]==(void *)replacement);
    CHECK(((void **)(b+4096))[5]==(void *)original&&((void **)(b+4096))[6]==(void *)original);
    CHECK(VirtualQuery(b+4096,&info,sizeof(info))&&info.Protect==PAGE_READONLY);
    VirtualFree(b,0,MEM_RELEASE);puts("PASS harness input: disabled no-read/no-write, ordinary and delay IAT transactions/refusal, resolved/unresolved pointers, protection restore, SetFocus ownership policy, SetCapture unchanged, show and DXGI position policy");return 0;
}

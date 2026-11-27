#include "../src/core/early.h"
#include <stdio.h>
#include <string.h>
#include <wchar.h>
#if !WL3_PUBLIC
#define WL3_LOWRES_LOGIC_ONLY /* t26: pure LowRes/LowQuality/LowResFps parsers only */
#include "../src/features/debug_lowres.c"
#define WL3_ISOLATION_LOGIC_ONLY /* t41: KeyboardInput parser only */
#include "../src/features/debug_isolation.c"
#endif
#define CHECK(x) do {if(!(x)){printf("FAIL line %d: %s\n",__LINE__,#x);return 1;}}while(0)
static int t26_lowres(void) {
#if !WL3_PUBLIC
    int w=-1,h=-1,v=-1;
    CHECK(wl3_lowres_parse_size("960x540",&w,&h)&&w==960&&h==540);
    CHECK(wl3_lowres_parse_size("off",&w,&h)&&w==0&&h==0);
    CHECK(wl3_lowres_parse_size("320x200",&w,&h)&&wl3_lowres_parse_size("7680x4320",&w,&h)&&w==7680);
    const char *bad[]={"","x","960x","x540","960X540","0960x540","-960x540","960x540 ","960 x540","319x540","960x199","7681x540","960x4321","99999x540","960x540x2","Off",NULL};
    for(int i=0;bad[i];i++){w=h=7;CHECK(!wl3_lowres_parse_size(bad[i],&w,&h)&&w==7&&h==7);}
    CHECK(!wl3_lowres_parse_size(NULL,&w,&h));
    CHECK(wl3_lowres_parse_flag("1",&v)&&v==1&&wl3_lowres_parse_flag("0",&v)&&v==0);
    CHECK(!wl3_lowres_parse_flag("2",&v)&&!wl3_lowres_parse_flag("",&v)&&!wl3_lowres_parse_flag("true",&v)&&!wl3_lowres_parse_flag("01",&v));
    CHECK(wl3_lowres_parse_fps("0",&v)&&v==0&&wl3_lowres_parse_fps("30",&v)&&v==30&&wl3_lowres_parse_fps("240",&v)&&v==240);
    CHECK(!wl3_lowres_parse_fps("9",&v)&&!wl3_lowres_parse_fps("241",&v)&&!wl3_lowres_parse_fps("030",&v)&&!wl3_lowres_parse_fps("-1",&v)&&!wl3_lowres_parse_fps("",&v));
#endif
    /* PlayerPrefs guard: exact Unity value names observed in the owner's key (read-only audit). */
    const char *blocked[]={"Screenmanager Resolution Width_h182942802","Screenmanager Resolution Height_h2627697771",
        "Screenmanager Fullscreen mode_h3630240806","Screenmanager Resolution Use Native_h1405027254","Screenmanager Stereo 3D_h1665754519",
        "Screenmanager Resolution Width Default_h680557497","UnitySelectMonitor_h17969598","UnityGraphicsQuality_h1669003810",
        "ResolutionWidth_h1003235053","ResolutionHeight_h1843629172","FullScreenMode_h3447030425","RefreshRate_h347358938","VSync_h223806132",
        "QUALITY_Setting_h1966395713","QUALITY_RenderingPixelLights_h4182871032","QUALITY_PostProcessScreenSpaceReflectionsEnabled_h1660451645",
        "TextureQuality_h3924607479","ShadowQuality_h2692908302","VisualEffectsQuality_h3591159800","LightingQuality_h2109203158",
        "ViewDistance_h2201945291","unity.player_session_count_h922449978","unity.player_sessionid_h1351336811","VSync","ResolutionWidth",NULL};
    for(int i=0;blocked[i];i++)CHECK(wl3_prefs_guarded(blocked[i]));
    const char *passed[]={"Difficulty_h3179608694","MasterVolume_h2602803985","Brightness_h2298333740","BuildResetter_h2347115685",
        "ResolutionWidthX_h1","VSyncs_h1","XVSync_h1","Screenmanager","screenmanager Resolution Width_h1","quality_Setting_h1",
        "DisclaimerShown_h3680275691","ResolutionWidth_x1","VSync_h","_h123","",NULL};
    for(int i=0;passed[i];i++)CHECK(!wl3_prefs_guarded(passed[i]));
    CHECK(!wl3_prefs_guarded(NULL));
    wl3_prefs_stats g;wl3_early_prefs_stats(&g);CHECK(!g.installed&&!g.blocked&&!g.passed); /* never installed without the flag */
    char name[64];CHECK(!wl3_early_prefs_name(0,0,name,sizeof(name))&&!name[0]);
    return 0;
}
/* t41: PlayerPrefs sandbox path rules and the KeyboardInput parser. */
static int t41_sandbox(void) {
    const wchar_t *sb=L"Software\\WL3MPFix-LocalTest\\PlayerPrefs\\host";wchar_t out[256];
    CHECK(wl3_prefs_owner_prefix(L"Software\\InxileEntertainment\\Wasteland 3")==40);
    CHECK(wl3_prefs_owner_prefix(L"SOFTWARE\\inxileentertainment\\WASTELAND 3")==40);
    CHECK(wl3_prefs_owner_prefix(L"Software\\InxileEntertainment\\Wasteland 3\\sub")==40);
    CHECK(wl3_prefs_owner_prefix(L"Software\\AppDataLow\\Software\\InxileEntertainment\\Wasteland 3")==60);
    const wchar_t *other[]={L"Software\\InxileEntertainment",L"Software\\InxileEntertainment\\",L"Software\\InxileEntertainment\\Wasteland 3 (x)",
        L"Software\\InxileEntertainment\\Wasteland 32",L"Software\\Unity Technologies",L"Software",L"",
        L"Software\\WL3MPFix-LocalTest\\PlayerPrefs\\host",L"Software\\InxileEntertainment\\Wasteland",NULL};
    for(int i=0;other[i];i++)CHECK(!wl3_prefs_owner_prefix(other[i]));
    CHECK(!wl3_prefs_owner_prefix(NULL));
    CHECK(wl3_prefs_sandbox_map(L"Software\\InxileEntertainment\\Wasteland 3",sb,out,256)==1&&!wcscmp(out,sb));
    CHECK(wl3_prefs_sandbox_map(L"\\software\\InxileEntertainment\\wasteland 3\\a\\b",sb,out,256)==1&&!wcscmp(out,L"Software\\WL3MPFix-LocalTest\\PlayerPrefs\\host\\a\\b"));
    CHECK(wl3_prefs_sandbox_map(L"Software\\AppDataLow\\Software\\InxileEntertainment\\Wasteland 3",sb,out,256)==1&&!wcscmp(out,sb));
    CHECK(wl3_prefs_sandbox_map(L"Software\\InxileEntertainment",sb,out,256)==0);
    CHECK(wl3_prefs_sandbox_map(L"Software\\Unity Technologies",sb,out,256)==0);
    CHECK(wl3_prefs_sandbox_map(L"Software\\InxileEntertainment\\Wasteland 3",sb,out,10)==-1); /* overflow refused */
    CHECK(wl3_prefs_sandbox_map(L"Software\\InxileEntertainment\\Wasteland 3",L"",out,256)==-1);
    CHECK(wl3_prefs_sandbox_map(NULL,sb,out,256)==-1);
    const wchar_t *k=L"\\REGISTRY\\USER\\S-1-5-21-1-2-3-1001\\Software\\InxileEntertainment";
    CHECK(wl3_prefs_kernel_relative(k,wcslen(k),out,256)&&!wcscmp(out,L"Software\\InxileEntertainment"));
    k=L"\\registry\\user\\S-1-5-21-1-2-3-1001";CHECK(wl3_prefs_kernel_relative(k,wcslen(k),out,256)&&!out[0]);
    k=L"\\REGISTRY\\MACHINE\\SOFTWARE\\InxileEntertainment\\Wasteland 3";CHECK(!wl3_prefs_kernel_relative(k,wcslen(k),out,256));
    k=L"\\REGISTRY\\USER\\";CHECK(!wl3_prefs_kernel_relative(k,wcslen(k),out,256));
    k=L"\\REGISTRY\\USER\\S-1\\Software\\InxileEntertainment\\Wasteland 3";CHECK(!wl3_prefs_kernel_relative(k,wcslen(k),out,8));
    CHECK(wl3_prefs_kernel_relative(k,wcslen(k),out,256)&&wl3_prefs_owner_prefix(out)==40);
    wl3_prefs_sandbox_stats g;wl3_early_prefs_sandbox_stats(&g);CHECK(!g.installed&&!g.redirects&&!g.writes&&!g.tracked_now);
    CHECK(!wcscmp(wl3_early_prefs_sandbox_key(),L"")); /* never installed without the flag */
#if !WL3_PUBLIC
    int v=-1;
    CHECK(wl3_isolation_parse_keyboard("0",&v)&&v==0&&wl3_isolation_parse_keyboard("1",&v)&&v==1);
    CHECK(!wl3_isolation_parse_keyboard("",&v)&&!wl3_isolation_parse_keyboard("on",&v)&&!wl3_isolation_parse_keyboard("01",&v)&&!wl3_isolation_parse_keyboard(NULL,&v));
#endif
    return 0;
}
static int early_init_child(void) {
#if WL3_PUBLIC
    int ok=wl3_early_init()==1&&!wl3_local_test();
#else
    int ok=wl3_early_init()==0;
#endif
    printf("%s child: wl3_early_init with --wl3-local-test --wl3-slot host and an unclosed quote on the command line\n",ok?"PASS":"FAIL");
    return ok?0:1;
}
static int child_passes(void) {
    wchar_t self[MAX_PATH],command[MAX_PATH+64];STARTUPINFOW si={sizeof(si)};PROCESS_INFORMATION pi;DWORD code=1;
    if(!GetModuleFileNameW(NULL,self,MAX_PATH))return 0;
    swprintf_s(command,MAX_PATH+64,L"\"%s\" --wl3-local-test --wl3-slot host \"unclosed",self);
    if(!CreateProcessW(self,command,NULL,NULL,FALSE,0,NULL,NULL,&si,&pi))return 0;
    if(WaitForSingleObject(pi.hProcess,30000)!=WAIT_OBJECT_0)TerminateProcess(pi.hProcess,1);
    GetExitCodeProcess(pi.hProcess,&code);CloseHandle(pi.hThread);CloseHandle(pi.hProcess);
    return code==0;
}
int main(int argc,char **argv) {
    if(argc>1&&!strcmp(argv[1],"--wl3-local-test"))return early_init_child();
    if(t26_lowres())return 1;
    if(t41_sandbox())return 1;
    wl3_local_options o;wchar_t text[256],*a[8];
    CHECK(wl3_parse_local(L"WL3.exe",&o)&&!o.enabled&&o.slot==-1);
    CHECK(child_passes());
#if WL3_PUBLIC
    CHECK(wl3_parse_local(L"WL3.exe --wl3-local-test --wl3-slot guest-b --wl3-dir \"C:\\test data\\host\"",&o)&&!o.enabled&&o.slot==-1&&!o.dir[0]);
    CHECK(wl3_parse_local(L"WL3.exe --wl3-local-test --wl3-slot host \"unclosed",&o)&&!o.enabled);
#else
    CHECK(!wl3_parse_local(L"WL3.exe --wl3-local-test --wl3-slot host \"unclosed",&o));
    CHECK(wl3_parse_local(L"WL3.exe --wl3-local-test --wl3-slot guest-b",&o)&&o.slot==2);
    CHECK(!wcscmp(o.dir,L"C:\\WL3MPFix\\testdata\\guest-b"));
    CHECK(wl3_parse_local(L"\"C:\\Some Game\\WL3.exe\" --wl3-dir \"C:\\test data\\host\" --wl3-slot host --wl3-local-test",&o));
    CHECK(o.slot==0&&!wcscmp(o.dir,L"C:\\test data\\host"));
    CHECK(!wl3_parse_local(L"WL3.exe --wl3-local-test",&o));
    CHECK(!wl3_parse_local(L"WL3.exe --wl3-local-test --wl3-slot nope",&o));
    CHECK(!wl3_parse_local(L"WL3.exe --wl3-local-test --wl3-slot host --wl3-dir relative",&o));
    CHECK(!wl3_parse_local(L"WL3.exe --wl3-local-test --wl3-slot host --wl3-slot guest-a",&o));
    CHECK(!wl3_parse_local(L"WL3.exe --wl3-local-test --wl3-slot host --wl3-dir",&o));
#endif
    wcscpy_s(text,256,L"ui_set_text \"Canvas/My Input\" \"two words \\\"quoted\\\"\"");
    CHECK(wl3_split_args(text,a,8)==3&&!wcscmp(a[2],L"two words \"quoted\""));
    wcscpy_s(text,256,L"log \"\"");CHECK(wl3_split_args(text,a,8)==2&&!a[1][0]);
    wcscpy_s(text,256,L"log \"unclosed");CHECK(wl3_split_args(text,a,8)==-1);
    wcscpy_s(text,256,L"a b c");CHECK(wl3_split_args(text,a,2)==-1);
    wcscpy_s(text,256,L"path C:\\folder\\ next");CHECK(wl3_split_args(text,a,8)==3&&!wcscmp(a[1],L"C:\\folder\\")&&!wcscmp(a[2],L"next"));
    wcscpy_s(text,256,L"path \"C:\\two words\\\\\" next");CHECK(wl3_split_args(text,a,8)==3&&!wcscmp(a[1],L"C:\\two words\\"));
    wchar_t path[MAX_PATH];GetModuleFileNameW(NULL,path,MAX_PATH);wcscat_s(path,MAX_PATH,L".sha-test");
    HANDLE f=CreateFileW(path,GENERIC_WRITE,0,NULL,CREATE_NEW,FILE_ATTRIBUTE_NORMAL,NULL);CHECK(f!=INVALID_HANDLE_VALUE);
    DWORD n;WriteFile(f,"abc",3,&n,NULL);CloseHandle(f);unsigned char h[32];int ok=wl3_sha256_file(path,h);DeleteFileW(path);
    static const unsigned char abc[]={0xba,0x78,0x16,0xbf,0x8f,0x01,0xcf,0xea,0x41,0x41,0x40,0xde,0x5d,0xae,0x22,0x23,0xb0,0x03,0x61,0xa3,0x96,0x17,0x7a,0x9c,0xb4,0x10,0xff,0x61,0xf2,0x00,0x15,0xad};
    CHECK(ok&&!memcmp(h,abc,32));
#if WL3_PUBLIC
    puts("PASS public build: local-test arguments ignored, startup not refused; command parser, SHA256 known vector, PlayerPrefs guard names, t41 sandbox path rules");return 0;
#else
    puts("PASS harness argument/command parser, SHA256 known vector, t26 lowres parsers, PlayerPrefs guard names, t41 sandbox path rules and KeyboardInput parser");return 0;
#endif
}

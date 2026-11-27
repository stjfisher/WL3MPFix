#include "../src/features/own_ready.c"
#define wl3_ui_get fixture_get
#define wl3_ui_call fixture_ui_call
#define own_call fixture_call
#include "test_own_runtime_stubs.h"
#undef wl3_ui_get
#undef wl3_ui_call
#undef own_call
static unsigned char allowed[72],window_fixture[512],helper_fixture[128];
static bool client_toggle,expected_toggle,raise_close;
static int close_calls,panel_calls;
void *wl3_ui_get(void *o,const char *n) {
    if(o==window_fixture && !strcmp(n,"allowedPanels"))return allowed;
    if(o==window_fixture && !strcmp(n,"readinessHelper"))return helper_fixture;
    if(o==helper_fixture && !strcmp(n,"clientReadyToggle"))return &client_toggle;
    return fixture_get(o,n);
}
void *wl3_ui_call(void *o,const char *n,int c,void **a) {if(o==&client_toggle && !strcmp(n,"get_isOn"))return &client_toggle;return fixture_ui_call(o,n,c,a);}
bool own_call(void *o,const char *n,int c,void **a) {if(o==&client_toggle && !strcmp(n,"SetIsOnWithoutNotify")) {client_toggle=*(bool *)a[0];return true;}return fixture_call(o,n,c,a);}
static bool old_panel(void *o,int p,const MethodInfo *m) {(void)o;(void)p;(void)m;++panel_calls;return false;}
static void old_close(void *o,const MethodInfo *m) {(void)o;(void)m;++close_calls;assert(client_toggle==expected_toggle);if(raise_close)RaiseException(0xe0424242,0,0,NULL);}
int main(void) {
    test_setup();panel_original=old_panel;close_original=old_close;
    OF(size_t,allowed,0x18)=3;OF(int,allowed,0x20)=0;OF(int,allowed,0x24)=4;OF(int,allowed,0x28)=8;
    helper.ballot=(wl3_own_ballot){50,1,7,2,0,0,0};test_local=232;client_toggle=true;
    assert(panel_detour(window_fixture,0,NULL) && panel_detour(window_fixture,8,NULL));assert(!panel_detour(window_fixture,9,NULL));
    expected_toggle=false;close_detour(window_fixture,NULL);assert(client_toggle && close_calls==1 && helper.ballot.votes==2);
    raise_close=true;__try {close_detour(window_fixture,NULL);} __except(EXCEPTION_EXECUTE_HANDLER) {}assert(client_toggle);raise_close=false;
    helper.ballot.votes=4;test_local=1;assert(panel_detour(window_fixture,0,NULL));test_local=232;assert(!panel_detour(window_fixture,0,NULL));
    test_active=0;assert(!panel_detour(window_fixture,0,NULL) && panel_calls==1);
    puts("PASS actual creation navigation: A ready never blocks B; B ready never blocks A; scoped Back projection restores on exception; 2P forwards");return 0;
}

#include <assert.h>
#include <stdarg.h>
#define CONV_LEGACY_TEST
#include "../src/features/conv_runtime.c"
static bool creation_active,preview_bark;
bool wl3_own_creation_active(void) {return creation_active;}
static int active=1,local,received,completed,completed_req,swapped,forwarded;
static bool completed_ok;
static void *roots[256];
static int sent[3],sent_count;
static unsigned char netmem[160],flowmem[208],controller[64],message[64];
static bool have_manager,join_success;
static bool graph_enabled,game_loading;static unsigned char fake_chart[64],fake_script_node[160];static int authored_node=133;
/* t63: a hash-aware ConversationCache. 0 = serve fake_chart for any hash (the t52 fixtures).
 * Otherwise cache_add_hash resolves to fake_chart (node authored_node is the add node) and
 * cache_other_hash to fake_other_chart (node authored_node is an ordinary node); anything
 * else is not cached. last_cache_hash records the hash each lookup asked for. */
static int cache_add_hash,cache_other_hash,last_cache_hash,join_hash=1234;static unsigned char fake_other_chart[64];
static conv_packet last_state;static int broadcasts,closed;
static unsigned char pcs[3][432];static float position[3],far_position[3]={100.0f,0.0f,0.0f};static bool b_far;
static unsigned char fake_container[64],fake_button[64],fake_caption[64],fake_source[64],arr_buttons[48],arr_texts[48],arr_sources[48];
static char caption_textbuf[256]="Give Control";static bool source_enabled=true;static int source_toggles;
void wl3_fail_closed(const char *reason) {(void)reason;++closed;}
int wl3_netmsg_register(uint16_t t,wl3_netmsg_handler h,unsigned f) {(void)t;(void)h;(void)f;return 1;}
int wl3_netmsg_sender_faction(void *c) {return c==(void *)1?0:c==(void *)2?1:c==(void *)3?232:-1;}
int wl3_netmsg_broadcast_to_clients(uint16_t t,const void *p,size_t n,void *e) {
    (void)e;assert(t==CONV_STATE_TYPE && n==sizeof(last_state));memcpy(&last_state,p,n);++broadcasts;return 2;
}
int wl3_netmsg_send_to_server(uint16_t t,const void *p,size_t n) {
    int save=local;assert(t==CONV_REQUEST_TYPE);local=0;on_request((void *)(uintptr_t)(save+1),p,n);local=save;return 1;
}
/* t38: the last log lines, so tests can check what a player-facing refusal logs. */
static char logs[32][512];static unsigned log_at;
void wl3_log(const char *fmt,...) {va_list ap;va_start(ap,fmt);_vsnprintf_s(logs[log_at++%32],512,_TRUNCATE,fmt,ap);va_end(ap);}
static bool logged(const char *needle) {unsigned i;for(i=0;i<32;++i)if(strstr(logs[i],needle))return true;return false;}
static void logs_clear(void) {memset(logs,0,sizeof(logs));}
int wl3_feature_active(const wl3_feature *f) {(void)f;return active;}
int wl3_local_faction(void) {return conv_faction(local);}
bool wl3_is_player_faction(int f) {return conv_index(f)>=0;}
static unsigned present_mask=7; /* t38: who is in the game */
size_t wl3_players_snapshot(wl3_player *out,size_t cap) {
    size_t i,n=0;for(i=0;i<3 && n<cap;++i)if(present_mask&(1u<<i)){memset(&out[n],0,sizeof(out[n]));out[n].faction=conv_faction((int)i);out[n].present=true;++n;}return n;
}
uint32_t wl3_gc_handle(Il2CppObject *obj,int pin) {unsigned i;(void)pin;for(i=1;i<256;++i)if(!roots[i]) {roots[i]=obj;return i;}return 0;}
Il2CppObject *wl3_gc_target(uint32_t h) {return h<256?roots[h]:NULL;}
void wl3_gc_free(uint32_t h) {if(h<256)roots[h]=NULL;}
Il2CppClass *wl3_class(const char *ns,const char *name) {(void)ns;(void)name;return NULL;}
const MethodInfo *wl3_method(Il2CppClass *c,const char *n,int a) {(void)c;(void)n;(void)a;return NULL;}
Il2CppObject *wl3_object_new(Il2CppClass *c) {(void)c;return NULL;}
/* t38: strings are plain char copies (the fake invoke reads the button label). */
static char strings[16][256];static unsigned string_at;
Il2CppString *wl3_string_new(const char *s) {char *d=strings[string_at++%16];strcpy_s(d,256,s?s:"");return (Il2CppString *)d;}
FARPROC wl3_il2cpp_export(const char *n) {(void)n;return NULL;}
ptrdiff_t wl3_field_offset(Il2CppClass *c,const char *n) {(void)c;(void)n;return -1;}
static void *test_window; /* t18: ConversationWindow.Instance once window_class is set */
static unsigned char test_lifecycle[64]; /* t18: LifeCycleManager instance, gameTimer at +0x1C */
int wl3_static_get(Il2CppClass *c,const char *n,void *out) {
    if(c && c==lifecycle_class && !strcmp(n,"<Instance>k__BackingField")) {*(void **)out=test_lifecycle;return 1;}
    if(c && c==window_class && test_window && !strcmp(n,"Instance")) {*(void **)out=test_window;return 1;}
    *(void **)out=NULL;return 0;
}
int wl3_store_reference(Il2CppObject *o,void **p,void *v) {(void)o;*p=v;return 1;}
void *wl3_ui_singleton(const char *ns,const char *t) {(void)ns;if(!strcmp(t,"Game"))return pcs;if(!strcmp(t,"ConversationCache"))return graph_enabled?fake_chart:NULL;return have_manager && !strcmp(t,"ConversationManager")?controller:NULL;}
static int list_clears;
/* t28 fakes: delegate Invoke (Action<bool,int>), widget active state and
 * CanvasGroup.blocksRaycasts. */
static int invokes,invoke_req;static bool invoke_ok,widget_active=true,widget_raycast=true;static void *invoked;
/* t45 fakes: the window's "show responses" and Continue buttons (GameObject.activeSelf). */
static unsigned char fake_switch[16],fake_continue[16];static bool switch_shown,continue_shown;static void *alive_window;
void *wl3_ui_call(void *o,const char *n,int a,void **args) {
    (void)a;if(!strcmp(n,"Clear"))++list_clears;if(!strcmp(n,"get_AmBark"))return &preview_bark;if(!strcmp(n,"get_transform"))return o;if(!strcmp(n,"get_position"))return (o==pcs[2] && b_far)?far_position:position;
    if(!strcmp(n,"Invoke")) {++invokes;invoked=o;invoke_ok=*(bool *)args[0];invoke_req=*(int *)args[1];return NULL;}
    if(!strcmp(n,"get_gameObject"))return o;
    if(!strcmp(n,"get_text"))return o==fake_caption?_strdup(caption_textbuf):NULL; /* immutable like a managed string (leaked: test) */
    if(!strcmp(n,"set_enabled")) {if(o==fake_source){source_enabled=*(bool *)args[0];++source_toggles;}return NULL;}
    if(!strcmp(n,"get_enabled"))return o==fake_source?&source_enabled:NULL;
    if(!strcmp(n,"get_activeInHierarchy"))return &widget_active;
    if(!strcmp(n,"get_activeSelf"))return o==fake_switch?&switch_shown:o==fake_continue?&continue_shown:NULL;
    if(!strcmp(n,"get_blocksRaycasts"))return &widget_raycast;
    return NULL;
}
void *wl3_ui_unbox(void *o) {return o;}
/* t38: the transfer button's container -> Button -> caption TMP_Text + StringDBTextSource. */
void *wl3_ui_components(void *o,const char *ns,const char *t) {
    (void)ns;
    if(o==fake_container && !strcmp(t,"Button")) {F(uintptr_t,arr_buttons,0x18)=1;F(void *,arr_buttons,0x20)=fake_button;return arr_buttons;}
    if(o==fake_button && !strcmp(t,"TMP_Text")) {F(uintptr_t,arr_texts,0x18)=1;F(void *,arr_texts,0x20)=fake_caption;return arr_texts;}
    if(o==fake_button && !strcmp(t,"StringDBTextSource")) {F(uintptr_t,arr_sources,0x18)=1;F(void *,arr_sources,0x20)=fake_source;return arr_sources;}
    return NULL;
}
void *wl3_ui_get(void *o,const char *n) {(void)o;return !strcmp(n,"pcs")?pcs:NULL;}
int wl3_ui_count(void *o) {return o==pcs?3:0;}
void *wl3_ui_item(void *o,int i) {return o==pcs && i>=0 && i<3?pcs[i]:NULL;}
void wl3_ui_utf8(void *s,char *out,size_t n) {if(n)out[0]=0;if(s && n)strcpy_s(out,n,(const char *)s);} /* test strings are char copies */
Il2CppString *wl3_ui_display_name(int f) {(void)f;return NULL;}
const char *wl3_ui_short_label(int f) {return f==0?"P1":f==1?"P2":f==232?"P3":"";}
/* t28 avatar glue: no managed UI in the offline tests (avatar construction fails
 * closed and the text lines remain; the pixels are tested in test_conv.c). */
void *wl3_ui_profile(int f) {(void)f;return NULL;}
const MethodInfo *wl3_ui_method_rva(Il2CppClass *c,const char *n,DWORD rva) {(void)c;(void)n;(void)rva;return NULL;}
int wl3_ui_alive(void *o) {return o==fake_caption || o==fake_source || (o && o==alive_window);}
int wl3_ui_player_color(int f,wl3_ui_color *c) {(void)f;memset(c,0,sizeof(*c));return 1;}
static void fake_count(void *self,int value,const MethodInfo *m) {(void)m;F(int,self,0x18)=value;}
static void fake_request(void *self,int request,void *cb,uint64_t end,const MethodInfo *m) {
    unsigned char msg[48]={0};(void)cb;(void)end;(void)m;assert(sent_count<3);sent[sent_count++]=request;
    F(int,msg,0x10)=request;request_receive_detour(self,msg,NULL);
}
static void fake_receive(void *self,void *msg,const MethodInfo *m) {(void)self;(void)msg;(void)m;++received;}
static void fake_complete(void *self,bool ok,int req,const MethodInfo *m) {
    (void)m;++completed;completed_req=req;completed_ok=ok;F(int,self,0x14)=0;
}
static void fake_reply(void *self,void *msg,const MethodInfo *m) {
    (void)self;(void)m;completed_detour(controller,F(bool,msg,0x28),F(int,msg,0x10),NULL);
}
static void fake_swap(void *self,void *msg,const MethodInfo *m) {
    void *flow=F(void *,self,0x28);(void)msg;(void)m;F(bool,flow,0x14)=!F(bool,flow,0x14);++swapped;
}
static void fake_suggest(void *self,int wire,bool auth,const MethodInfo *m) {
    unsigned char msg[32]={0};(void)m;F(int,msg,0x10)=wire;F(bool,msg,0x14)=auth;suggest_receive_detour(self,msg,NULL);
}
static void fake_reset(void *self,const MethodInfo *m) {(void)self;(void)m;++forwarded;}
static void fake_currentplayer(void *self,void *flow,const MethodInfo *m) {(void)m;F(void *,self,0x28)=flow;}
static unsigned char othernet[160],listenerpc[432],joinmsg[96];
static bool admission_result;
static bool fake_isremote(void *self,const MethodInfo *m){(void)m;return F(void *,self,0x28)==NULL;}
static bool fake_canstart(void *self,int hash,void *listener,const MethodInfo *m) {
    (void)self;(void)hash;(void)listener;(void)m;
    return !isremote_detour(netmem,NULL) && !isremote_detour(othernet,NULL);
}
static void fake_serverstart(void *self,void *msg,const MethodInfo *m) {
    (void)msg;(void)m;admission_result=canstart_detour(self,12,listenerpc,NULL);
}
/* t18 fakes: Input.GetKey/GetKeyDown state, TransitionToNodeIfNotAuthority,
 * FlowChart.GetNode and UpdateVisuals. */
static bool held[512];static int transitions,last_transition,visual_calls;static unsigned char fake_node[32];
static void *fake_unbox(Il2CppObject *o) {return o;}
/* t38 fakes: the transfer button's KeybindDisplayController.SetKeybindingText,
 * GUIUtils.GetText_UI(0x36d), and the Steamworks wrappers (8x8 picture, top row 10). */
static unsigned char keybind_controller[64];static const char *last_label;static int label_writes;
static int steam_handle,steam_requests;static bool steam_throw;
static void *fake_array_new(Il2CppClass *c,uintptr_t n) {static unsigned char mem[1024];(void)c;assert(n+32<=sizeof(mem));memset(mem,0,sizeof(mem));return mem;}
static Il2CppObject *fake_invoke(const MethodInfo *m,void *self,void **args,Il2CppObject **error) {
    (void)self;*error=NULL;
    if(m && m==loading_m)return (Il2CppObject *)&game_loading;
    if(m && m==loaded_conv_m) {
        static bool yes=true,no=false;int h=*(int *)args[0];last_cache_hash=h;
        if(!cache_add_hash) {*(void **)args[1]=fake_chart;return (Il2CppObject *)&yes;}
        *(void **)args[1]=h==cache_add_hash?fake_chart:h==cache_other_hash?fake_other_chart:NULL;
        return (Il2CppObject *)(*(void **)args[1]?&yes:&no);
    }
    if(m && m==keybind_text_m) {assert(self==keybind_controller && *(int *)args[0]==0x6a);last_label=(const char *)args[1];++label_writes;return NULL;}
    if(m && m==ui_text_m) {assert(*(int *)args[0]==0x36d);return (Il2CppObject *)"VANILLA";}
    if(m && m==text_m) {if(self==fake_caption)strcpy_s(caption_textbuf,sizeof(caption_textbuf),(const char *)args[0]);return NULL;}
    if(m && m==large_avatar_m) {static int h;if(steam_throw){*error=(Il2CppObject *)1;return NULL;}h=steam_handle;return (Il2CppObject *)&h;}
    if(m && m==request_info_m) {static bool t=true;++steam_requests;return (Il2CppObject *)&t;}
    if(m && m==image_size_m) {static bool t=true;*(uint32_t *)args[1]=8;*(uint32_t *)args[2]=8;return (Il2CppObject *)&t;}
    if(m && m==image_rgba_m) {static bool t=true;unsigned char *b=(unsigned char *)args[1]+0x20;int i;assert(*(int *)args[2]==256);for(i=0;i<256;i++)b[i]=(unsigned char)(i<32?10:20);return (Il2CppObject *)&t;}
    if(m && m==getkey_m) {static bool v;int k=*(int *)args[0];v=k>=0 && k<512 && held[k];return (Il2CppObject *)&v;}
    if(m && m==transition_m) {++transitions;last_transition=*(int *)args[0];F(int,F(void *,self,0x1b0),0x10)=last_transition;return NULL;}
    if(m && m==getnode_m)return (Il2CppObject *)(self==fake_chart && *(int *)args[0]==authored_node?fake_script_node:fake_node);
    if(m && m==visuals_m) {++visual_calls;return NULL;}
    if(m==remove_ended_m) {F(void *,self,0x28)=NULL;return NULL;}
    if(m==join_local_m && join_success) {
        assert(!F(void *,self,0x28));
        assert(*(int *)args[1]==join_hash && *(int *)args[2]==(F(int,args[0],0x40)<0?0:F(int,args[0],0x40)) && !*(bool *)args[6] && *(bool *)args[8]);
        F(void *,args[0],0x28)=flowmem;F(uint64_t,flowmem,0x20)=F(uint64_t,args[0],0x78);F(bool,flowmem,0x14)=false;F(bool,flowmem,0x56)=false;
        return (Il2CppObject *)flowmem;
    }
    return NULL;
}
/* t18-conversation regressions. One process plays every role (local switches),
 * so a guest's view of a host publish is replayed with the serial rewound. */
static unsigned char windowmem[0x220];
/* t28: activePlayerResponses (+0x1A0) holding one response widget (nodeID +0x94,
 * CanvasGroup +0x50). The fake CanvasGroup answers widget_raycast. */
static unsigned char listmem[0x20],itemsmem[0x40],widgetmem[0xc0];
static void fake_widgets(int node) {
    memset(listmem,0,sizeof(listmem));memset(itemsmem,0,sizeof(itemsmem));memset(widgetmem,0,sizeof(widgetmem));
    F(void *,listmem,0x10)=itemsmem;F(int,listmem,0x18)=1;F(size_t,itemsmem,0x18)=4;F(void *,itemsmem,0x20)=widgetmem;
    F(void *,widgetmem,0x50)=widgetmem;F(int,widgetmem,0x94)=node;F(void *,windowmem,0x1a0)=listmem;list_layout=1;
}
static void fake_node_changed(void *self,int a,int b,const MethodInfo *m) {(void)self;(void)a;(void)b;(void)m;}
static void fake_confirm_send(void *self,int node,float s,const MethodInfo *m) {(void)self;(void)node;(void)s;(void)m;}
static void fake_confirm_recv(void *self,void *msg,const MethodInfo *m) {(void)self;(void)msg;(void)m;}
/* t28-conversation2 regressions: the watchdog arms only while the confirmed move is
 * still to come, fires only on a window that is really stuck, and a non-holder's
 * add-player request completes through the caller's own delegate. */
static void t28_watchdog_tests(conv_record *r) {
    unsigned char msg[0x20]={0};int before;
    confirm_send_original=fake_confirm_send;confirm_recv_original=fake_confirm_recv;r->last_resync=0;r->last_resync_request=0;
    /* (1) rc6 field case: response time 0, OnResponseSubmit already moved the
     * conversation and cleared isResponding before the confirm: not armed. */
    local=1;r->seats.authority=1;r->seats.members=7;F(bool,flowmem,0x14)=true;F(bool,windowmem,0x1e5)=false;r->confirm_tick=0;
    confirm_send_detour(netmem,5,0.0f,NULL);assert(!r->confirm_tick);
    /* (2) a delayed response (isResponding still set): armed. */
    F(bool,windowmem,0x1e5)=true;confirm_send_detour(netmem,5,1.0f,NULL);assert(r->confirm_tick && r->confirm_node==5);
    /* (3) armed, but nothing stuck on screen at the deadline: cleared, no resync. */
    F(bool,windowmem,0x1e5)=false;widget_raycast=true;r->confirm_tick-=20000;before=(int)r->serial;tick_next=0;
    conv_tick();assert(!r->confirm_tick && (int)r->serial==before);
    /* (4) the response is really lost (still in flight long after its delay): resync. */
    local=1;r->seats.authority=1;F(bool,flowmem,0x14)=true;F(bool,windowmem,0x1e5)=true;
    confirm_send_detour(netmem,5,1.0f,NULL);r->confirm_tick-=20000;tick_next=0;
    conv_tick();assert(!r->confirm_tick && last_state.op==CONV_RESYNC && (int)r->serial>before);
    /* (5) a silent node change since arming (link -> hub, no event) means it moved. */
    local=1;r->seats.authority=1;F(bool,flowmem,0x14)=true;F(bool,windowmem,0x1e5)=true;r->last_resync_request=0;r->last_resync=0;
    confirm_send_detour(netmem,5,1.0f,NULL);F(int,flowmem,0x10)=F(int,flowmem,0x10)+1;r->confirm_tick-=20000;tick_next=0;before=(int)r->serial;
    conv_tick();assert(!r->confirm_tick && (int)r->serial==before);
    /* Receivers. (6) The holder moved synchronously: its node messages came first,
     * so this seat entered the confirmed node just before the confirm: not armed. */
    local=1;r->seats.authority=2;F(bool,flowmem,0x14)=false;F(bool,windowmem,0x1e5)=false;F(int,msg,0x10)=61;F(float,msg,0x14)=1.0f;
    node_detour(netmem,40,61,NULL);r->confirm_tick=0;confirm_recv_detour(netmem,msg,NULL);assert(!r->confirm_tick);
    /* (7) a response this window does not display fades nothing here: not armed. */
    memset(r->recent_tick,0,sizeof(r->recent_tick));F(int,msg,0x10)=99;confirm_recv_detour(netmem,msg,NULL);assert(!r->confirm_tick);
    /* (8) the displayed response, its move still to come: armed. */
    F(int,msg,0x10)=61;confirm_recv_detour(netmem,msg,NULL);assert(r->confirm_tick && r->confirm_node==61);r->confirm_tick=0;
    /* (9) Field kick / auto-continue: a bark replayed on a peer that does not hold it
     * completes its add-player request through the delegate the caller passed
     * (AddPlayerAsyncBark -> OnBarkRequestCompleted), never through the hard-wired
     * OnRequestCompleted whose global event advanced this peer's own window. */
    { int done=completed;invokes=0;local=0;r->seats.authority=2;r->seats.members=4;
      request_detour(netmem,9,listmem,0,NULL);
      assert(invokes==1 && invoked==listmem && invoke_req==9 && !invoke_ok && completed==done);
      request_detour(netmem,10,NULL,0,NULL);assert(invokes==1 && completed==done+1); /* no delegate: old fallback */
    }
    r->seats.members=7;
    puts("PASS t28 watchdog arms only for a pending move (holder isResponding, receiver entered/shown), fires only on a stuck window, non-holder add-player completes via caller delegate");
}
static void guest_apply(conv_record *r,int seat) {
    conv_packet p=last_state;int save=local;local=seat;r->serial=p.serial-1;on_state((void *)1,(const unsigned char *)&p,sizeof(p));local=save;
}
static void t18_tests(void) {
    conv_record *r;int before;
    invoke=fake_invoke;unbox=fake_unbox;window_class=(Il2CppClass *)(uintptr_t)0x10;test_window=windowmem;
    getkey_m=(const MethodInfo *)(uintptr_t)0x11;transition_m=(const MethodInfo *)(uintptr_t)0x13;
    getnode_m=(const MethodInfo *)(uintptr_t)0x14;visuals_m=(const MethodInfo *)(uintptr_t)0x15;fixalpha_m=(const MethodInfo *)(uintptr_t)0x16;
    cleanup_suggest_m=(const MethodInfo *)(uintptr_t)0x17;
    memset(flowmem,0,sizeof(flowmem));memset(netmem,0,sizeof(netmem));memset(windowmem,0,sizeof(windowmem));
    F(uint64_t,netmem,0x78)=77;F(void *,netmem,0x28)=flowmem;F(uint64_t,flowmem,0x20)=77;F(void *,flowmem,0xb8)=controller;
    F(int,flowmem,0x18)=3;F(int,flowmem,0x10)=40;F(int,netmem,0x40)=40;F(void *,windowmem,0x1b0)=flowmem;F(void *,windowmem,0x1b8)=fake_node;
    fake_widgets(61);
    r=find(77,true);r->root=wl3_gc_handle((Il2CppObject *)netmem,0);conv_init(&r->seats,2);r->seats.members=7;r->generation=300;
    swap_original=fake_swap;node_original=fake_node_changed;local=2;F(bool,flowmem,0x14)=true;

    /* Root cause 1 (owner's scenario): B clicks a response (isResponding) and then
     * Transfer. Vanilla OnTransferAuthorityClicked defers; so must we. */
    F(bool,windowmem,0x1e5)=true;click_detour(windowmem,NULL);
    assert(r->deferred && F(bool,windowmem,0x1e6) && r->seats.authority==2 && F(bool,flowmem,0x14));
    F(bool,windowmem,0x1e6)=false;click_detour(windowmem,NULL); /* still responding: re-deferred */
    assert(r->deferred && F(bool,windowmem,0x1e6) && r->seats.authority==2);
    F(bool,windowmem,0x1e5)=false;F(bool,windowmem,0x20d)=true;click_detour(windowmem,NULL); /* hover preview pending */
    assert(r->deferred && r->seats.authority==2);
    /* The move went out (vanilla tail re-invokes OnTransferAuthorityClicked). */
    F(bool,windowmem,0x20d)=false;F(int,flowmem,0x10)=41;F(int,netmem,0x40)=41;held[304]=true; /* modifiers are ignored now */
    click_detour(windowmem,NULL);held[304]=false;
    assert(!r->deferred && r->held && r->releasing && r->seats.authority==2); /* hand-over to the host is held */
    r->held_frames=2;release_held(r,GetTickCount64());
    assert(!r->held && r->seats.authority==0 && last_state.op==CONV_AUTHORITY && last_state.node==41 && r->releasing);
    assert(!F(bool,flowmem,0x14)); /* root cause 2: the sender holds no native input while the grant is in flight */
    guest_apply(r,2);assert(!r->releasing && !F(bool,flowmem,0x14));

    /* Pass-then-click: a guest that sent a transfer cannot respond meanwhile, and a
     * refused transfer gives its input back at once (host refusal publishes a SYNC). */
    conv_init(&r->seats,1);r->seats.members=7;r->term=5;local=1;F(bool,flowmem,0x14)=true;
    { conv_packet p=packet(r,CONV_AUTHORITY);p.value=2;p.term=4;   /* stale term -> refused */
      r->releasing=true;sync_authority(r);assert(!F(bool,flowmem,0x14));
      local=0;host_request(1,&p);local=1;
      assert(last_state.op==CONV_SYNC && last_state.actor==1 && last_state.request==-CONV_AUTHORITY);
      guest_apply(r,1);assert(!r->releasing && F(bool,flowmem,0x14) && r->seats.authority==1);
    }

    /* Shift: Left and Right Shift both cycle among the OTHER seated players and never
     * transfer; with one other seat Shift-click is an ordinary transfer. */
    r->seats.choice=-1;before=r->seats.authority;held[303]=true;click_detour(windowmem,NULL);held[303]=false;
    assert(r->seats.authority==before && r->seats.choice==0);  /* next after the shown target 232 */
    held[304]=true;click_detour(windowmem,NULL);held[304]=false;assert(r->seats.choice==2 && r->seats.authority==1);
    wl3_conversation_debug_modifiers(CONV_SHIFT,1);click_detour(windowmem,NULL);assert(r->seats.choice==0 && !debug_mod_uses);
    click_detour(windowmem,NULL);if(r->held)release_held(r,GetTickCount64()+5000);
    assert(r->seats.authority==0 && last_state.value==0); /* plain click -> displayed target */
    guest_apply(r,1);
    conv_init(&r->seats,1);r->seats.members=3;r->term=7;local=1;F(bool,flowmem,0x14)=true;r->releasing=false;held[304]=true;
    click_detour(windowmem,NULL);held[304]=false;if(r->held)release_held(r,GetTickCount64()+5000);
    assert(r->seats.authority==0); /* 2 seats: Shift adds nothing, transfers */
    guest_apply(r,1);

    /* Grant catch-up: the new holder follows the hand-over node only when it already
     * saw that node's message (LastNodeId) and its window did not apply it. */
    conv_init(&r->seats,0);r->seats.members=7;r->term=9;local=2;F(bool,flowmem,0x14)=false;F(int,flowmem,0x10)=50;F(int,netmem,0x40)=51;transitions=0;
    { conv_packet p=packet(r,CONV_AUTHORITY);p.value=2;p.node=51;local=0;host_request(0,&p);
      assert(last_state.node==51 && r->seats.authority==2);
      guest_apply(r,2);assert(transitions==1 && last_transition==51 && F(int,flowmem,0x10)==51 && F(bool,flowmem,0x14));
      conv_init(&r->seats,2);r->seats.members=7;local=1;F(bool,flowmem,0x14)=false;F(int,flowmem,0x10)=60;F(int,netmem,0x40)=60;
      p=packet(r,CONV_AUTHORITY);p.value=1;p.node=55;local=0;host_request(2,&p); /* stale node: not followed */
      guest_apply(r,1);assert(transitions==1 && F(int,flowmem,0x10)==60 && F(bool,flowmem,0x14));
      /* Hub link: the seat ENTERED 67 and its flow silently fell back to hub 36. The
       * hand-over node 67 is not re-entered (no script re-run). */
      conv_init(&r->seats,1);r->seats.members=7;local=2;F(bool,flowmem,0x14)=false;r->entered=67;r->entered_valid=true;
      F(int,flowmem,0x10)=36;F(int,netmem,0x40)=67;
      p=packet(r,CONV_AUTHORITY);p.value=2;p.node=67;local=0;host_request(1,&p);
      guest_apply(r,2);assert(transitions==1 && F(int,flowmem,0x10)==36 && F(bool,flowmem,0x14));
      r->entered_valid=false;
    }

    /* Resync: a non-holder asks; a guest holder is queried (node -1) and reports its
     * node; every seat re-renders it without re-entering it (UpdateVisuals only). */
    conv_init(&r->seats,2);r->seats.members=7;local=1;F(bool,flowmem,0x14)=false;F(int,flowmem,0x10)=60;visual_calls=0;transitions=0;
    r->last_resync=0;r->last_resync_request=0;
    { conv_packet p=packet(r,CONV_RESYNC);p.value=CONV_RESYNC_MANUAL;p.node=-1;local=0;host_request(1,&p);
      assert(last_state.op==CONV_RESYNC && last_state.node==-1 && last_state.target==2);
      p=packet(r,CONV_RESYNC);p.value=CONV_RESYNC_REPORT;p.node=60;host_request(1,&p);assert(last_state.node==-1); /* only the holder reports */
      p.value=CONV_RESYNC_MANUAL;host_request(1,&p);assert(last_state.node==-1); /* rate limited */
      p.value=CONV_RESYNC_REPORT;p.node=62;host_request(2,&p);assert(last_state.op==CONV_RESYNC && last_state.node==62);
      /* A seat that never received node 62 is not moved (never jump/backwards).
       * t28: a healthy window is left untouched (no redraw, flags kept)... */
      F(int,flowmem,0x10)=60;F(int,netmem,0x40)=60;transitions=0;visual_calls=0;F(bool,windowmem,0x1e5)=true;F(bool,windowmem,0x1d1)=true;
      widget_raycast=true;guest_apply(r,1);
      assert(transitions==0 && visual_calls==0 && F(bool,windowmem,0x1e5) && F(bool,windowmem,0x1d1));
      /* ...and only a window that shows unclickable (faded) responses is re-rendered. */
      widget_raycast=false;guest_apply(r,1);
      assert(transitions==0 && F(int,flowmem,0x10)==60 && visual_calls==1 && !F(bool,windowmem,0x1e5) && !F(bool,windowmem,0x1d1));
      /* One that received it but whose window did not apply it follows. */
      F(int,netmem,0x40)=62;visual_calls=0;guest_apply(r,1);assert(transitions==1 && last_transition==62 && visual_calls==1);
      widget_raycast=true;
      p.value=9;r->last_resync=0;host_request(2,&p);assert(last_state.node==62 && last_state.value==CONV_RESYNC_REPORT); /* bad reason refused */
    }

    /* Hand-over to the host waits for the relayed node message (host-local ordering). */
    conv_init(&r->seats,2);r->seats.members=7;r->term=20;local=0;F(bool,flowmem,0x14)=false;F(int,flowmem,0x10)=79;F(int,netmem,0x40)=79;
    { conv_packet p=packet(r,CONV_AUTHORITY);p.value=0;p.node=80;host_request(2,&p);
      assert(r->held && r->seats.authority==2);
      release_held(r,GetTickCount64());assert(r->held && r->seats.authority==2); /* not yet applied */
      F(int,flowmem,0x10)=80;F(int,netmem,0x40)=80;release_held(r,GetTickCount64());
      assert(r->held && r->seats.authority==2); /* entered, but the relay frame has not passed */
      r->held_frames=2;release_held(r,GetTickCount64());
      assert(!r->held && r->seats.authority==0 && last_state.op==CONV_AUTHORITY && last_state.node==80 && !held_count);
      /* Revisit of a node the host already entered: still held for the relay frames. */
      conv_init(&r->seats,2);r->seats.members=7;r->entered=80;r->entered_valid=true;
      p=packet(r,CONV_AUTHORITY);p.value=0;p.node=80;host_request(2,&p);assert(r->held && held_count==1);
      tick_next=0;conv_tick();assert(r->held);conv_tick();assert(!r->held && r->seats.authority==0 && !held_count);
      r->entered_valid=false;
      conv_init(&r->seats,2);r->seats.members=7;F(bool,flowmem,0x14)=false;F(int,flowmem,0x10)=81;F(int,netmem,0x40)=82;transitions=0;
      p=packet(r,CONV_AUTHORITY);p.value=0;p.node=82;host_request(2,&p);assert(r->held);
      release_held(r,GetTickCount64()+2000); /* timeout: follows the received-but-unapplied node */
      assert(!r->held && transitions==1 && last_transition==82 && r->seats.authority==0);
    }

    /* A former holder forgets its own node moves after the hand-over: a guest at once
     * (its echoes precede the grant), the host 300 ms later (local client queue). */
    { static unsigned char nodes_list[64];conv_packet p;F(void *,netmem,0x50)=nodes_list;
      conv_init(&r->seats,1);r->seats.members=7;r->term=40;r->was_holder=true;list_clears=0;local=1;
      p=packet(r,CONV_AUTHORITY);p.value=0;p.node=F(int,flowmem,0x10);local=0;host_request(1,&p); /* host apply: host was not holder */
      assert(list_clears==0);guest_apply(r,1);assert(list_clears==1 && !r->was_holder);
      conv_init(&r->seats,0);r->seats.members=7;r->term=41;r->was_holder=true;local=0;F(bool,flowmem,0x14)=true;
      p=packet(r,CONV_AUTHORITY);p.value=2;p.node=F(int,flowmem,0x10);host_request(0,&p);
      assert(list_clears==1 && r->forget_at);
      r->forget_at=GetTickCount64()-1;tick_next=0;conv_tick();assert(list_clears==2 && !r->forget_at);
      F(void *,netmem,0x50)=NULL;
    }

    /* Watchdog: a confirmed response that never moved the conversation requests a resync. */
    local=1;F(bool,flowmem,0x14)=false;F(bool,flowmem,0x56)=false;r->last_resync=0;r->last_resync_request=0;widget_raycast=false;
    note_confirm(r,61,3.0f,"received",true);r->confirm_tick-=20000;before=(int)r->serial;tick_next=0;
    conv_tick();assert(!r->confirm_tick && last_state.op==CONV_RESYNC && last_state.value==CONV_RESYNC_STUCK && (int)r->serial>before);
    note_confirm(r,61,3.0f,"received",true);node_detour(netmem,60,61,NULL);assert(!r->confirm_tick); /* moved: disarmed */
    /* Game time (LifeCycleManager.gameTimer, the clock of the response delay) gates it
     * too: at low FPS game time lags real time and the move is legitimately late. */
    lifecycle_class=(Il2CppClass *)(uintptr_t)0x20;F(float,test_lifecycle,0x1c)=100.0f;r->last_resync=0;r->last_resync_request=0;
    note_confirm(r,62,3.0f,"received",true);assert(r->confirm_game_valid && r->confirm_game_deadline==107.0f);
    r->confirm_tick-=20000;before=(int)r->serial;F(float,test_lifecycle,0x1c)=104.0f;tick_next=0;conv_tick();
    assert(r->confirm_tick && (int)r->serial==before); /* real time passed, game time not: no resync */
    F(float,test_lifecycle,0x1c)=107.5f;tick_next=0;conv_tick();
    assert(!r->confirm_tick && last_state.op==CONV_RESYNC && (int)r->serial>before);
    lifecycle_class=NULL;widget_raycast=true;
    t28_watchdog_tests(r);

    /* Suggestions expire with the host's LastNodeId even when the host is not seated. */
    r->seats.suggested=2;r->seats.suggestion[1]=5;r->suggest_node=F(int,netmem,0x40);F(int,netmem,0x40)=70;
    { conv_packet p=packet(r,CONV_SYNC);local=0;publish(r,&p);assert(!r->seats.suggested && !last_state.suggested);}

    /* Field denial classification: unknown/retired UID gets its own reason. */
    { conv_packet p;memset(&p,0,sizeof(p));p.version=CONV_PROTOCOL_VERSION;p.id=12345;p.op=CONV_SYNC;int n=broadcasts;local=0;host_request(1,&p);assert(broadcasts==n);}

    release_record(r);test_window=NULL;window_class=NULL;local=0;
    puts("PASS t18 deferred transfer (isResponding/pendingUpdate), in-flight release and refusal sync, Left/Right Shift cycling, grant catch-up (entered node, hub link), host-target hold, former-holder list reset, resync query/report/re-render, watchdog, suggestion expiry, denial reasons");
}
/* t38-conv-ux regressions: the transfer button label, manual invites that never end
 * or move the conversation, refusal reasons, the target-named range log line, and
 * the Steam avatar cache/fetch/retry. One process plays every role (local switches). */
static void t38_tests(void) {
    conv_record *r,*other;int before,done,inv;
    {size_t i;for(i=0;i<WL3_COUNT(records);++i)if(records[i].id)release_record(&records[i]);}
    invoke=fake_invoke;unbox=fake_unbox;window_class=(Il2CppClass *)(uintptr_t)0x10;test_window=windowmem;
    keybind_text_m=(const MethodInfo *)(uintptr_t)0x30;ui_text_m=(const MethodInfo *)(uintptr_t)0x31;getkey_m=(const MethodInfo *)(uintptr_t)0x11;
    memset(flowmem,0,sizeof(flowmem));memset(netmem,0,sizeof(netmem));memset(windowmem,0,sizeof(windowmem));memset(controller,0,sizeof(controller));
    F(uint64_t,netmem,0x78)=88;F(void *,netmem,0x28)=flowmem;F(void *,netmem,0x60)=netmem;F(uint64_t,flowmem,0x20)=88;F(void *,flowmem,0xb8)=controller;
    F(void *,controller,0x18)=netmem;F(int,flowmem,0x18)=1;F(int,flowmem,0x10)=2;F(int,netmem,0x40)=2;F(void *,windowmem,0x1b0)=flowmem;
    F(void *,windowmem,0x180)=keybind_controller;F(void *,windowmem,0x178)=fake_container;text_m=(const MethodInfo *)(uintptr_t)0x32;
    {int i;for(i=0;i<3;i++)F(int,pcs[i],0x164)=conv_faction(i);}
    r=find(88,true);r->root=wl3_gc_handle((Il2CppObject *)netmem,0);conv_init(&r->seats,0);r->generation=500;r->term=1;r->invite_choice=-1;
    local=0;F(bool,flowmem,0x14)=true;present_mask=7;b_far=false;label_writes=0;last_label=NULL;

    /* (1) Holder alone: the button itself says "Invite P2 ..." (vanilla said "Give Control"). */
    update_panel();assert(last_label && !strncmp(last_label,"Invite P2",9) && label_writes==1);
    /* the caption a mouse player sees follows, with its localiser paused */
    assert(!strncmp(caption_textbuf,"Invite P2",9) && !source_enabled && source_toggles==1);
    update_panel();assert(label_writes==1); /* unchanged text: no relayout */
    /* (2) Shift-click picks the other absent player; the label follows. */
    wl3_conversation_debug_modifiers(CONV_SHIFT,1);click_detour(windowmem,NULL);assert(!strncmp(last_label,"Invite P3",9) && !r->manual_request);
    /* (3) Out of range (B 100 m away): nothing is sent, the conversation is untouched,
     * the panel shows why for 5 s and the log names the target and the reason. */
    b_far=true;before=broadcasts;logs_clear();
    click_detour(windowmem,NULL);
    assert(broadcasts==before && !r->manual_request && r->seats.members==1 && notice_until && notice_for==88);
    assert(logged("invite refused uid=88 local=0 target=232 via=click reason=out-of-range distance=100.0"));
    assert(strstr(notice_text,"too far away (100 m, max 30 m)"));
    /* (4) In range: A is invited by the plain click; A's join completes it without the
     * controller's OnRequestCompleted (completed unchanged) and without any delegate. */
    wl3_conversation_debug_modifiers(CONV_SHIFT,1);click_detour(windowmem,NULL);assert(!strncmp(last_label,"Invite P2",9));
    done=completed;inv=invokes;before=broadcasts;logs_clear();
    click_detour(windowmem,NULL);
    assert(r->manual_request>=0xF00000 && r->manual_target==1 && r->seats.waiting==2 && broadcasts==before+1);
    assert(last_state.op==CONV_INVITE && last_state.target==1 && last_state.token && r->invite_ticket[1]==last_state.token);
    assert(logged("invite sent uid=88 local=0 target=1 via=click"));
    { conv_packet p=packet(r,CONV_JOIN);p.token=r->invite_ticket[1];p.value=1;
      on_request((void *)2,(const unsigned char *)&p,sizeof(p)); }
    assert(r->seats.members==3 && !r->manual_request && !r->seats.waiting && completed==done && invokes==inv);
    assert(logged("invite result uid=88 local=0 target=1 joined"));
    assert(F(int,flowmem,0x10)==2); /* the node did not move */
    update_panel();assert(!strncmp(last_label,"Transfer to P2",14));
    /* (5) Ctrl-click invites B from transfer mode; a second invite while it is pending
     * is refused (PENDING) and B is busy in another conversation for a third. */
    b_far=false;wl3_conversation_debug_modifiers(CONV_CTRL,1);click_detour(windowmem,NULL);
    assert(r->manual_request && r->manual_target==2 && r->seats.waiting==4);
    logs_clear();assert(!wl3_conversation_invite(88,232) && logged("reason=request-pending"));
    /* (6) The target never answers: after 15 s the panel says so. */
    r->manual_deadline=GetTickCount64()-1;tick_next=0;notice_until=0;conv_tick();
    assert(!r->manual_request && !r->seats.waiting && notice_until && strstr(notice_text,"did not answer the invite"));
    /* (7) Busy elsewhere (B seated in conversation 89): refused on the inviter side. */
    other=find(89,true);conv_init(&other->seats,2);other->generation=501;
    logs_clear();assert(!wl3_conversation_invite(88,232) && logged("reason=in-another-conversation") && strstr(notice_text,"in another conversation"));
    release_record(other);
    /* (8) B left the game. */
    present_mask=3;logs_clear();assert(!wl3_conversation_invite(88,232) && logged("reason=left"));present_mask=7;
    /* (9) Script add-player (request_detour) replaces a pending manual invite: dropped
     * quietly (no notice), and the script's own request goes on. */
    assert(wl3_conversation_invite(88,232) && r->manual_request);notice_until=0;
    request_detour(netmem,12,NULL,0,NULL);assert(r->seats.request==12);
    tick_next=0;conv_tick();assert(!r->manual_request && !notice_until && r->seats.request==12);
    r->seats.waiting=0;
    /* (10) The host's range check names the target it refused (field: "local=0"). */
    b_far=true;logs_clear();assert(!can_join_seat(netmem,2));
    assert(logged("invite rejected target=232 outside 30-unit owner range nearest=100.0 checked_by=0"));
    b_far=false;assert(can_join_seat(netmem,2));
    /* (11) A host refusal (value 0) on a manual invite says why from the inviter's side. */
    b_far=false;assert(wl3_conversation_invite(88,232));b_far=true;
    { conv_packet p=packet(r,CONV_RESULT);p.actor=0;p.target=2;p.request=r->manual_request;p.value=0;publish(r,&p); }
    assert(!r->manual_request && strstr(notice_text,"too far away"));b_far=false;
    /* (12) No longer the holder: the vanilla label comes back (GetText_UI(0x36d)). */
    r->seats.authority=1;update_panel();assert(!strcmp(last_label,"VANILLA"));
    assert(!strcmp(caption_textbuf,"Give Control") && source_enabled && source_toggles==2); /* localiser back, original text back */
    before=label_writes;update_panel();assert(label_writes==before); /* restored once */
    r->seats.authority=0;r->releasing=true;update_panel();assert(!strcmp(last_label,"Passing control..."));r->releasing=false;
    release_record(r);tick_next=0;conv_tick();assert(!strcmp(last_label,"VANILLA")); /* ended: the tick restores vanilla */
    reset_detour(NULL,NULL);
    puts("PASS t38 transfer button label (invite/transfer/passing/vanilla restore), manual invite without the script-node completion (node kept), Shift/Ctrl choice, refusal reasons (range/pending/busy/left/timeout/host), superseded by script add, target-named range log");

    /* Steam avatar cache: Steam rows are top-down and stored bottom-up; "loading" and
     * "unknown" retry with backoff and ask for the user's information at most every 10 s;
     * a throwing wrapper (no Steam API) stops all fetching quietly. */
    { steam_avatar *e;ULONGLONG now=GetTickCount64();
      array_new=fake_array_new;byte_class=(Il2CppClass *)(uintptr_t)0x40;
      large_avatar_m=(const MethodInfo *)(uintptr_t)0x41;request_info_m=(const MethodInfo *)(uintptr_t)0x42;
      image_size_m=(const MethodInfo *)(uintptr_t)0x43;image_rgba_m=(const MethodInfo *)(uintptr_t)0x44;
      steam_api=0;steam_requests=0;steam_handle=-1;
      e=steam_entry(76561198000000001ull,true);assert(e && e->state==SA_UNKNOWN);
      assert(steam_fetch(e,now)==SA_LOADING && steam_requests==1 && e->next_try==now+1000);
      assert(steam_fetch(e,now+1000)==SA_LOADING && steam_requests==1); /* request rate limit */
      steam_handle=0;assert(steam_fetch(e,now+11000)==SA_NONE && steam_requests==2);
      debug_loading=1;steam_handle=7;assert(steam_fetch(e,now+12000)==SA_LOADING && steam_requests==2 && !debug_loading);
      assert(steam_fetch(e,now+13000)==SA_READY && e->w==8 && e->h==8 && e->px && e->gen);
      /* row 0 of the Steam image (top) is the last row bottom-up */
      assert(e->px[(7*8+0)*4]==10 && e->px[(0*8+0)*4]==20);
      before=(int)e->gen;e=steam_entry(76561198000000002ull,true);steam_throw=true;
      assert(steam_fetch(e,now)==SA_UNAVAILABLE && steam_api==-1);
      steam_throw=false;assert(steam_fetch(e,now+60000)==SA_UNAVAILABLE); /* stays off: no further calls */
      assert(steam_entry(76561198000000001ull,false)->gen==(unsigned)before);
      wl3_conversation_avatar_flush();assert(!steam_entry(76561198000000001ull,false) && steam_api==-1);
      steam_api=0;large_avatar_m=request_info_m=image_size_m=image_rgba_m=NULL;array_new=NULL;byte_class=NULL;
    }
    puts("PASS t38 steam avatar cache: top-down rows stored bottom-up, loading/unknown retry with backoff, RequestUserInformation rate limit, test loading override, no Steam API stays quiet");
    keybind_text_m=ui_text_m=text_m=NULL;test_window=NULL;window_class=NULL;local=0;
}
/* t45-conv-heal regressions: ResetInputBlockedForHealing (8ED8F0) re-runs the window's
 * own button-state updates. Field (session 6, host, Doc Parker uid ...872): another
 * player's join during the 4.5 s heal block hid "show responses"; the block ended with
 * no way forward but the transfer button. */
static int switch_updates,keybind_updates,select_calls;static bool switch_vanilla;
static void fake_heal_reset(void *self,const MethodInfo *m) {(void)m;F(bool,self,0x1e4)=false;}
static Il2CppObject *t45_invoke(const MethodInfo *m,void *self,void **args,Il2CppObject **error) {
    if(m && m==switch_state_m) {assert(self==windowmem);++switch_updates;switch_shown=switch_vanilla;*error=NULL;return NULL;}
    if(m && m==keybind_state_m) {assert(self==windowmem);++keybind_updates;*error=NULL;return NULL;}
    if(m && m==select_object_m) {assert(self==windowmem);++select_calls;*error=NULL;return NULL;}
    return fake_invoke(m,self,args,error);
}
static void t45_reset(void) {
    switch_updates=keybind_updates=select_calls=0;
    F(bool,windowmem,0x1e4)=true;F(bool,windowmem,0x1c0)=true;F(bool,windowmem,0x1d0)=false;F(bool,flowmem,0x56)=false;
}
static void t45_tests(void) {
    conv_record *r;size_t k;const wl3_hook *h=NULL;
    {size_t i;for(i=0;i<WL3_COUNT(records);++i)if(records[i].id)release_record(&records[i]);}
    invoke=t45_invoke;unbox=fake_unbox;window_class=(Il2CppClass *)(uintptr_t)0x10;test_window=windowmem;alive_window=windowmem;
    switch_state_m=(const MethodInfo *)(uintptr_t)0x50;keybind_state_m=(const MethodInfo *)(uintptr_t)0x51;select_object_m=(const MethodInfo *)(uintptr_t)0x52;
    heal_reset_original=fake_heal_reset;active=1;local=0;
    memset(flowmem,0,sizeof(flowmem));memset(netmem,0,sizeof(netmem));memset(windowmem,0,sizeof(windowmem));
    F(uint64_t,netmem,0x78)=872;F(void *,netmem,0x28)=flowmem;F(uint64_t,flowmem,0x20)=872;F(int,flowmem,0x10)=426;F(bool,flowmem,0x14)=true;
    F(void *,windowmem,0x1b0)=flowmem;F(void *,windowmem,0x1b8)=fake_node;F(void *,windowmem,0x120)=fake_switch;F(void *,windowmem,0x110)=fake_continue;
    F(void *,windowmem,0x118)=fake_continue; /* continueKeybindContainer (any live object) */
    r=find(872,true);r->root=wl3_gc_handle((Il2CppObject *)netmem,0);conv_init(&r->seats,0);r->generation=65;

    /* (1) Field case: the join's refresh ran during the block and hid "show responses";
     * Continue is hidden too (heal node 426 leads to hub 299). The block ends: the button
     * is shown again by the window's own update, gamepad focus re-checked, logged. */
    t45_reset();switch_shown=false;continue_shown=false;switch_vanilla=true;logs_clear();
    heal_reset_detour(windowmem,NULL);
    assert(!F(bool,windowmem,0x1e4) && switch_updates==1 && keybind_updates==1 && select_calls==1 && switch_shown);
    assert(logged("heal input block ended uid=872 local=0 node=426 native=1 responses_button=0->1 continue_button=0 (restored"));
    /* (2) An ordinary heal (nothing happened during the block): the same update finds the
     * button already shown and changes nothing; no focus change, no "restored". */
    t45_reset();switch_shown=true;logs_clear();heal_reset_detour(windowmem,NULL);
    assert(switch_updates==1 && keybind_updates==1 && select_calls==0 && switch_shown);
    assert(logged("responses_button=1->1") && !logged("restored"));
    /* (3) A move in progress ends in UpdateVisuals itself: untouched. */
    t45_reset();switch_shown=false;F(bool,windowmem,0x1d0)=true;heal_reset_detour(windowmem,NULL);
    assert(!F(bool,windowmem,0x1e4) && !switch_updates && !keybind_updates && !select_calls && !switch_shown);
    /* (4) The conversation ended meanwhile, (5) the window is not initialised, (6) the
     * flow is gone, (7) another window instance, (8) a destroyed window: untouched. */
    t45_reset();F(bool,flowmem,0x56)=true;heal_reset_detour(windowmem,NULL);assert(!switch_updates);
    t45_reset();F(bool,windowmem,0x1c0)=false;heal_reset_detour(windowmem,NULL);assert(!switch_updates);
    t45_reset();F(void *,windowmem,0x1b0)=NULL;heal_reset_detour(windowmem,NULL);assert(!switch_updates);F(void *,windowmem,0x1b0)=flowmem;
    t45_reset();test_window=NULL;heal_reset_detour(windowmem,NULL);assert(!switch_updates && !F(bool,windowmem,0x1e4));test_window=windowmem;
    t45_reset();alive_window=NULL;heal_reset_detour(windowmem,NULL);assert(!switch_updates);alive_window=windowmem;
    /* (8b) no "show responses" button (vanilla would throw): untouched; no keybind
     * container: the switch button is still restored, the keybind update skipped. */
    t45_reset();F(void *,windowmem,0x120)=NULL;heal_reset_detour(windowmem,NULL);assert(!switch_updates && !keybind_updates);F(void *,windowmem,0x120)=fake_switch;
    t45_reset();switch_shown=false;F(void *,windowmem,0x118)=NULL;heal_reset_detour(windowmem,NULL);
    assert(switch_updates==1 && !keybind_updates && switch_shown);F(void *,windowmem,0x118)=fake_continue;
    /* (9) Feature inactive (explicit MaxPlayers=2 never installs the hook; a runtime
     * fail-closed leaves it): only the vanilla flag reset. */
    t45_reset();active=0;switch_shown=false;heal_reset_detour(windowmem,NULL);
    assert(!F(bool,windowmem,0x1e4) && !switch_updates && !switch_shown);active=1;
    /* (10) The hook declaration: exact 16-byte guard from hookgen.py, 7 stolen bytes (the
     * mov), part of the 3P-only conversations feature. */
    for(k=0;k<WL3_COUNT(hooks);++k)if(hooks[k].site.rva==0x8ED8F0)h=&hooks[k];
    { static const unsigned char expect[]={0xc6,0x81,0xe4,0x01,0x00,0x00,0x00,0xc3,0xcc,0xcc,0xcc,0xcc,0xcc,0xcc,0xcc,0xcc};
      assert(h && h->stolen==7 && h->site.length==sizeof(expect) && !memcmp(h->site.expected,expect,sizeof(expect)) && !h->site.mask);
      assert(h->detour==(void *)heal_reset_detour && h->original_storage==(void *)&heal_reset_original); }
    assert((conversations.flags&WL3_REQUIRES_3P) && hooks[WL3_COUNT(hooks)-1].site.rva==0x8ED8F0);
    release_record(r);switch_state_m=keybind_state_m=select_object_m=NULL;test_window=NULL;window_class=NULL;alive_window=NULL;invoke=fake_invoke;
    puts("PASS t45 heal input block end re-shows the hidden 'show responses' button (field Doc Parker join during heal), idempotent on an ordinary heal, untouched while moving/ended/uninitialised/other or destroyed window/inactive, exact 8ED8F0 guard");
}
/* t45 native joins: a click on an NPC that another player is talking to (a start message
 * for a running conversation). The host admits it from its own state with a CONV_INVITE
 * seat offer that only the joiner's ACK redeems, or refuses it and the joiner's window closes. */
static int endlocals;
static void fake_start(void *self,void *msg,const MethodInfo *m) {(void)self;(void)msg;(void)m;}
static void fake_endlocal(void *self,const MethodInfo *m) {
    /* the real local end reaches set_CurrentPlayer(NULL) -> currentplayer_detour -> release_record */
    conv_record *r=for_net(self);(void)m;++endlocals;if(r)release_record(r);
}
static unsigned char startmsg[0x60];
static void start_msg(uint64_t id,int faction) {
    memset(startmsg,0,sizeof(startmsg));F(uint64_t,startmsg,0x20)=id;F(int,startmsg,0x28)=895688537;F(int,startmsg,0x2c)=426;F(int,startmsg,0x3c)=faction;
}
static void t45_join_tests(void) {
    conv_record *r,*other;uint64_t token;int before,inv=invokes,done=completed;
    {size_t i;for(i=0;i<WL3_COUNT(records);++i)if(records[i].id)release_record(&records[i]);}
    invoke=fake_invoke;unbox=fake_unbox;start_original=fake_start;endlocal_original=fake_endlocal;window_class=NULL;test_window=NULL;
    present_mask=7;b_far=false;local=0;endlocals=0;
    memset(flowmem,0,sizeof(flowmem));memset(netmem,0,sizeof(netmem));
    {int i;for(i=0;i<3;i++)F(int,pcs[i],0x164)=conv_faction(i);}
    F(uint64_t,netmem,0x78)=874;F(void *,netmem,0x28)=NULL;F(void *,netmem,0x60)=netmem; /* host only tracks A's conversation */
    r=find(874,true);r->root=wl3_gc_handle((Il2CppObject *)netmem,0);conv_init(&r->seats,1);r->generation=66;r->term=1;r->native_ready=true;

    /* (1) Session 6, 18:09:51: B clicks Doc Parker while A talks to him (start for a
     * running uid, starter 232, not seated). In range: the host offers B a seat. */
    logs_clear();before=broadcasts;start_msg(874,232);start_detour(NULL,startmsg,NULL);
    assert(last_state.op==CONV_INVITE && last_state.target==2 && last_state.actor==0 && last_state.request==CONV_NATIVE_JOIN && last_state.token);
    assert(r->invite_ticket[2]==last_state.token && r->invite_source[2]==0 && r->seats.members==2 && broadcasts==before+2);
    assert(logged("native join admitted uid=874 faction=232"));token=last_state.token;
    /* B's ACK (its connection) seats B; no add-player callback runs anywhere. */
    { conv_packet p=packet(r,CONV_JOIN);p.token=token;p.value=1;on_request((void *)3,(const unsigned char *)&p,sizeof(p)); }
    assert(r->seats.members==6 && last_state.op==CONV_RESULT && last_state.target==2 && last_state.value==1 && last_state.request==CONV_NATIVE_JOIN);
    assert(invokes==inv && completed==done && !r->invite_ticket[2]);
    /* (2) Another player's token, or A's connection redeeming B's offer, seats nobody. */
    { conv_packet p;r->seats.members=2;start_msg(874,232);start_detour(NULL,startmsg,NULL);token=r->invite_ticket[2];
      p=packet(r,CONV_JOIN);p.token=token;p.value=1;on_request((void *)2,(const unsigned char *)&p,sizeof(p));assert(r->seats.members==2);
      p.token=token+99;on_request((void *)3,(const unsigned char *)&p,sizeof(p));assert(r->seats.members==2);
      /* a second click while the offer is outstanding issues nothing new */
      before=broadcasts;start_msg(874,232);start_detour(NULL,startmsg,NULL);assert(r->invite_ticket[2]==token && last_state.op==CONV_SYNC);
      r->invite_ticket[2]=0; }
    /* (3) Out of range (B 100 m from the owner): refused, B's seat stays empty. */
    b_far=true;logs_clear();start_msg(874,232);start_detour(NULL,startmsg,NULL);
    assert(last_state.op==CONV_RESULT && last_state.value==0 && last_state.target==2 && last_state.request==CONV_NATIVE_JOIN && r->seats.members==2 && !r->invite_ticket[2]);
    assert(logged("native join refused uid=874 faction=232 reason=out-of-range nearest=100.0"));b_far=false;
    /* (3b) TEST FIXTURE range knob (conv_join_range): 2 units > 1 unit is out of range; back to 30 admits. */
    { float save[3];memcpy(save,far_position,sizeof(save));far_position[0]=2.0f;b_far=true;
      wl3_conversation_debug_join_range(1.0f);logs_clear();start_msg(874,232);start_detour(NULL,startmsg,NULL);
      assert(last_state.op==CONV_RESULT && !last_state.value && logged("reason=out-of-range nearest=2.0"));
      wl3_conversation_debug_join_range(99.0f);assert(native_join_range==CONV_RANGE); /* clamped to the invite rule */
      start_msg(874,232);start_detour(NULL,startmsg,NULL);assert(last_state.op==CONV_INVITE && r->invite_ticket[2]);
      r->invite_ticket[2]=0;memcpy(far_position,save,sizeof(save));b_far=false; }
    /* (4) Seated in another conversation: refused. */
    other=find(875,true);conv_init(&other->seats,2);other->generation=67;logs_clear();start_msg(874,232);start_detour(NULL,startmsg,NULL);
    assert(last_state.op==CONV_RESULT && !last_state.value && logged("reason=seated-elsewhere"));release_record(other);
    /* (5) Not in the game: refused. */
    present_mask=3;logs_clear();start_msg(874,232);start_detour(NULL,startmsg,NULL);assert(logged("reason=not-present") && r->seats.members==2);present_mask=7;
    /* (6) Already seated, or a brand-new conversation: ordinary starts, nothing offered. */
    logs_clear();start_msg(874,1);start_detour(NULL,startmsg,NULL);assert(!logged("native join") && last_state.op==CONV_SYNC);
    { conv_record *n;logs_clear();start_msg(876,1);start_detour(NULL,startmsg,NULL);n=find(876,false);
      assert(n && n->generation && n->seats.members==2 && !logged("native join"));release_record(n); }
    /* (7) The host joins a guest's conversation (session 6, 17:58:25 into ...852): the
     * offer goes to itself, its own try_invite ACKs at once (it has the window). */
    F(void *,netmem,0x28)=flowmem;F(uint64_t,flowmem,0x20)=874;F(bool,flowmem,0x56)=false;
    logs_clear();start_msg(874,0);start_detour(NULL,startmsg,NULL);
    assert(r->seats.members==3 && last_state.op==CONV_RESULT && last_state.target==0 && last_state.value==1 && logged("native join admitted uid=874 faction=0"));
    /* ... and an ended conversation is refused (the host closes its own window). */
    r->seats.members=2;F(bool,flowmem,0x56)=true;logs_clear();start_msg(874,0);start_detour(NULL,startmsg,NULL);
    /* the host is the server: its window is kept (a local end there would end the NPC's conversation) */
    assert(logged("reason=conversation-ended") && logged("host window kept unseated") && endlocals==0 && find(874,false)==r && r->seats.members==2);
    F(bool,flowmem,0x56)=false;r->serial=500;

    /* Joiner side (B). (8) Refusal after the window appeared: the local window closes
     * (vanilla local end, no CONV_LEAVE). (9) Refusal that overtakes the start message:
     * remembered, the window is closed as soon as it appears. (10) A seated player is
     * never closed by a stale refusal. */
    endlocals=0;local=2;F(bool,flowmem,0x14)=false;
    { conv_packet p=packet(r,CONV_RESULT);p.actor=0;p.target=2;p.value=0;p.request=CONV_NATIVE_JOIN;p.serial=r->serial+1;p.members=r->seats.members;p.authority=(uint32_t)r->seats.authority;
      on_state((void *)1,(const unsigned char *)&p,sizeof(p));assert(endlocals==1);
      /* not retired, still tracked (generation, seats) without a seat for B: a later click is a native join again */
      { size_t i;for(i=0;i<WL3_COUNT(retired);++i)assert(retired[i].id!=874); }
      r=find(874,false);assert(r && r->generation==66 && r->seats.members==2 && r->seats.authority==1 && !r->root);
      p.serial=r->serial+1;on_state((void *)1,(const unsigned char *)&p,sizeof(p));assert(endlocals==1); /* no window: nothing to close */
      r->native_refused=0;r->root=wl3_gc_handle((Il2CppObject *)netmem,0);r->native_ready=true;
      F(void *,netmem,0x28)=NULL;p.serial=r->serial+1;on_state((void *)1,(const unsigned char *)&p,sizeof(p));assert(endlocals==1 && r->native_refused);
      F(void *,netmem,0x28)=flowmem;start_msg(874,232);start_detour(NULL,startmsg,NULL);assert(endlocals==2);
      r->seats.members=6;r->native_refused=GetTickCount64();p.members=6;p.serial=r->serial+1;on_state((void *)1,(const unsigned char *)&p,sizeof(p));assert(endlocals==2); }
    release_record(r);local=0;start_original=NULL;endlocal_original=NULL;
    puts("PASS t45 native join (click on an NPC someone else is talking to): host offers a seat in range and only the joiner's own ACK redeems it; refused out of range/seated elsewhere/absent/ended, joiner window closed; host self-join; ordinary starts untouched");
}
/* t52: actual packet/detour tests of the field's bark overlap and authored range
 * policy. A single process plays host and recipient; canonical packets are
 * delivered explicitly so receipt and ACK (not offer) are tested separately. */
static Il2CppClass *t52_object_class(Il2CppObject *o) {return o==(Il2CppObject *)fake_script_node?script_node_class:NULL;}
static bool t52_assignable(Il2CppClass *a,Il2CppClass *b) {return a && a==b;}
static conv_record *t52_setup(bool ignore) {
    conv_record *r;int i;
    {size_t k;for(k=0;k<WL3_COUNT(records);++k)if(records[k].id)release_record(&records[k]);}
    memset(retired,0,sizeof(retired));retired_cursor=0; /* independent synthetic sessions */
    graph_enabled=true;game_loading=false;preview_bark=false;present_mask=7;b_far=false;local=0;active=1;
    have_manager=true;join_success=true;F(void *,controller,0x28)=NULL;
    invoke=fake_invoke;unbox=fake_unbox;object_class=t52_object_class;class_assignable=t52_assignable;
    script_node_class=(Il2CppClass *)(uintptr_t)0x60;
    loaded_conv_m=(const MethodInfo *)(uintptr_t)0x61;loading_m=(const MethodInfo *)(uintptr_t)0x62;getnode_m=(const MethodInfo *)(uintptr_t)0x63;
    join_local_m=(const MethodInfo *)(uintptr_t)0x64;remove_ended_m=(const MethodInfo *)(uintptr_t)0x65;
    memset(fake_script_node,0,sizeof(fake_script_node));F(bool,fake_script_node,0x90)=true;F(bool,fake_script_node,0x91)=ignore;
    memset(netmem,0,sizeof(netmem));memset(flowmem,0,sizeof(flowmem));memset(othernet,0,sizeof(othernet));
    F(uint64_t,netmem,0x78)=6035;F(void *,netmem,0x28)=flowmem;F(void *,netmem,0x60)=netmem;
    F(int,netmem,0x5c)=1234;F(int,netmem,0x44)=1234;F(int,netmem,0x40)=authored_node;
    F(uint64_t,flowmem,0x20)=6035;F(int,flowmem,0x10)=authored_node;F(bool,flowmem,0x14)=true;F(void *,flowmem,0xb8)=controller;
    for(i=0;i<3;++i)F(int,pcs[i],0x164)=conv_faction(i);
    r=find(6035,true);r->root=wl3_gc_handle((Il2CppObject *)netmem,0);conv_init(&r->seats,0);r->generation=219;r->native_ready=true;
    logs_clear();return r;
}
static void t52_receive(conv_record *r,int target,conv_packet p) {
    assert(p.op==CONV_INVITE && (int)p.target==target && p.token);
    F(void *,netmem,0x28)=NULL;r->serial=p.serial-1;local=target;
    on_state((void *)1,(const unsigned char *)&p,sizeof(p));local=0;
}
static void t52_tests(void) {
    conv_record *r,*other;conv_packet p;int done,inv,before;static unsigned char barkflow[208];
    /* Exact shape of Charley133: host sees a canonical P3 seat in hostess6034,
     * but no local hostess flow. Vanilla local admission allows that bark. */
    r=t52_setup(false);other=find(6034,true);other->root=wl3_gc_handle((Il2CppObject *)othernet,0);conv_init(&other->seats,2);other->generation=218;
    done=completed;inv=invokes;request_detour(netmem,1,NULL,0,NULL);p=last_state;
    assert(r->script_add && p.op==CONV_INVITE && p.target==2 && p.value==1 && !p.preview && r->seats.members==1);
    F(void *,othernet,0x28)=barkflow;preview_bark=true;t52_receive(r,2,p);
    assert(r->seats.members==5 && !r->invite_ticket[2] && completed==done && invokes==inv);
    {conv_packet ack=packet(r,CONV_JOIN);ack.token=r->invite_ticket[1];ack.value=1;on_request((void *)2,(const unsigned char *)&ack,sizeof(ack));}
    assert(r->seats.members==7 && completed==done+1 && completed_ok); /* one callback after both target ACKs */
    /* Real busy target: unknown on host -> offer, target non-bark -> negative
     * ACK, preserves that target's old conversation and canonical membership. */
    r=t52_setup(true);other=find(6034,true);other->root=wl3_gc_handle((Il2CppObject *)othernet,0);conv_init(&other->seats,2);other->generation=218;
    request_detour(netmem,2,NULL,0,NULL);p=last_state;F(void *,othernet,0x28)=barkflow;t52_receive(r,2,p);
    assert(r->seats.members==1 && other->seats.members==4 && F(void *,othernet,0x28)==barkflow && last_state.op==CONV_RESULT && !last_state.value);
    assert(logged("busy_uid=6034 checked_by=232"));
    /* Known non-bark is still refused on the host, including ignore-range. */
    r=t52_setup(true);other=find(6034,true);other->root=wl3_gc_handle((Il2CppObject *)othernet,0);F(void *,othernet,0x28)=barkflow;conv_init(&other->seats,2);
    request_detour(netmem,3,NULL,0,NULL);assert(last_state.op==CONV_RESULT && !last_state.value && !r->invite_ticket[2]);
    /* Normal script add remains range-limited, for P3 on host and recipient. */
    r=t52_setup(false);b_far=true;request_detour(netmem,4,NULL,0,NULL);
    assert(last_state.op==CONV_RESULT && !last_state.value && !r->invite_ticket[2] && r->seats.members==1);
    b_far=false;request_detour(netmem,5,NULL,0,NULL);p=last_state;b_far=true;t52_receive(r,2,p);
    assert(!last_state.value && r->seats.members==1); /* target moved outside 30 after offer */
    /* Authored ignore-range: host and target both admit far P3. */
    r=t52_setup(true);b_far=true;request_detour(netmem,6,NULL,0,NULL);p=last_state;
    assert(p.op==CONV_INVITE && p.value==1 && p.preview==1 && p.node==authored_node);t52_receive(r,2,p);
    assert(r->seats.members==5 && logged("script add ignores range uid=6035 target=232 checked_by=0") && logged("checked_by=232"));
    /* P2 has identical policy (same far position temporarily assigned to it). */
    r=t52_setup(true);F(int,pcs[2],0x164)=1;F(int,pcs[1],0x164)=-1;b_far=true;
    p=packet(r,CONV_INVITE);p.target=1;p.request=8;p.value=1;p.node=authored_node;host_request(0,&p);p=last_state;t52_receive(r,1,p);
    assert(r->seats.members==3);
    /* Loading is an explicit negative ACK, even if native
     * construction has not completed, so no late window is pulled into the level. */
    r=t52_setup(true);request_detour(netmem,9,NULL,0,NULL);p=last_state;game_loading=true;r->native_ready=false;t52_receive(r,2,p);
    assert(r->seats.members==1 && !r->pending_grant && !last_state.value && logged("still loading or game unavailable"));
    r=t52_setup(true);request_detour(netmem,10,NULL,0,NULL);p=last_state;F(int,pcs[2],0x164)=-1;t52_receive(r,2,p);
    assert(r->seats.members==5 && last_state.value); /* vanilla ignore-range does not require a local PC */
    /* A guest holder uses its current observed network node on an unseated host;
     * forged flags, non-script/stale nodes, unknown policy and nonholders fail. */
    r=t52_setup(true);F(void *,netmem,0x28)=NULL;conv_init(&r->seats,1);p=packet(r,CONV_INVITE);p.target=2;p.request=11;p.value=1;p.node=authored_node;
    on_request((void *)2,(const unsigned char *)&p,sizeof(p));assert(r->invite_ticket[2] && last_state.preview==1);
    /* forged preview: refused; t63 (R4) the holder gets its negative result at once */
    r->invite_ticket[2]=0;p.preview=1;before=broadcasts;on_request((void *)2,(const unsigned char *)&p,sizeof(p));
    assert(!r->invite_ticket[2] && broadcasts==before+1 && last_state.op==CONV_RESULT && last_state.actor==1 && last_state.target==2 && last_state.request==11 && !last_state.value);p.preview=0;
    /* a node the host never observed: t63 queues it like an unobserved add node (the host's
     * lookup may still name the old file); never granted, refused when the wait expires */
    p.node++;before=broadcasts;on_request((void *)2,(const unsigned char *)&p,sizeof(p));assert(!r->invite_ticket[2] && r->script_queued==4 && broadcasts==before);
    r->queued_deadline[2]=0;replay_script_invites(r,GetTickCount64());
    assert(!r->script_queued && !r->invite_ticket[2] && broadcasts==before+1 && last_state.op==CONV_RESULT && !last_state.value);p.node--;
    /* the observed node is not an add node: refused at once */
    F(bool,fake_script_node,0x90)=false;before=broadcasts;on_request((void *)2,(const unsigned char *)&p,sizeof(p));
    assert(!r->invite_ticket[2] && broadcasts==before+1 && last_state.op==CONV_RESULT && !last_state.value);F(bool,fake_script_node,0x90)=true;
    p.value=2;before=broadcasts;on_request((void *)2,(const unsigned char *)&p,sizeof(p));
    assert(!r->invite_ticket[2] && broadcasts==before+1 && last_state.op==CONV_RESULT && !last_state.value);p.value=1; /* R4 */
    before=broadcasts;on_request((void *)3,(const unsigned char *)&p,sizeof(p));assert(broadcasts==before); /* unseated sender: no answer */
    /* Real server/LocalClient ordering: the guest's native node relay is queued
     * before its script request but not observed locally until server receive ends. */
    r=t52_setup(true);F(void *,netmem,0x28)=NULL;F(int,netmem,0x40)=0;conv_init(&r->seats,1);
    p=packet(r,CONV_INVITE);p.target=2;p.request=13;p.value=1;p.node=authored_node;before=broadcasts;
    on_request((void *)2,(const unsigned char *)&p,sizeof(p));assert(r->script_queued==4 && !r->invite_ticket[2] && broadcasts==before);
    replay_script_invites(r,GetTickCount64());assert(r->script_queued==4 && broadcasts==before);
    F(int,netmem,0x40)=authored_node;replay_script_invites(r,GetTickCount64());assert(!r->script_queued && r->invite_ticket[2] && last_state.preview==1);
    /* A node never observed, or a holder term changed meanwhile, yields a bounded
     * negative result rather than a late grant or a client-asserted exemption. */
    r=t52_setup(true);F(void *,netmem,0x28)=NULL;F(int,netmem,0x40)=0;conv_init(&r->seats,1);
    p=packet(r,CONV_INVITE);p.target=2;p.request=14;p.value=1;p.node=authored_node;on_request((void *)2,(const unsigned char *)&p,sizeof(p));
    r->queued_deadline[2]=0;replay_script_invites(r,GetTickCount64());assert(!r->script_queued && !r->invite_ticket[2] && last_state.op==CONV_RESULT && !last_state.value);
    on_request((void *)2,(const unsigned char *)&p,sizeof(p));assert(r->script_queued==4);r->term++;
    replay_script_invites(r,GetTickCount64());assert(!r->script_queued && !r->invite_ticket[2] && !last_state.value);
    /* Manual/native policies still refuse canonical busy and range; 2P skips
     * the entire feature and forwards the untouched native request. */
    r=t52_setup(true);b_far=true;assert(!can_join_seat(netmem,2));
    active=0;before=sent_count;sent_count=0;request_detour(netmem,12,NULL,0,NULL);assert(sent_count==1 && sent[0]==12);sent_count=before;active=1;
    reset_detour(NULL,NULL);graph_enabled=false;game_loading=false;b_far=false;preview_bark=false;
    loaded_conv_m=loading_m=NULL;object_class=NULL;class_assignable=NULL;script_node_class=NULL;
    puts("PASS t52 script autopull: hostess bark overlap, actual busy refusal, per-target authored ignore-range (loaded observer needs no PC), ordinary range on host and recipient, P2/P3 ACK/quorum, unseated host with guest holder, loading skip, forged/stale policy rejection, host LocalClient node wait/replay/expiry/superseded term, manual range retained, inactive 2P forwarding");
}
/* t63-conv-trigger (t56 R1/R4/R5): the conversation STARTED in file 1234 (FilenameHash
 * +0x5C) and a TriggerConversation node moved it into file 5678 (LastFileNameHash +0x44,
 * written with LastNodeId by CurrentNodeChanged / the node relay). The add node lives in
 * the current file; the start file's node with the same number is an ordinary node. */
static void t63_tests(void) {
    conv_record *r;conv_packet p;int before,done;
    /* (1) Host holder after a trigger: the authored ignore-range add node is found in the
     * current file, so far P3 is pulled in (rc13 looked in the start file, found an ordinary
     * node and fell back to the 30-unit rule). */
    r=t52_setup(true);cache_add_hash=5678;cache_other_hash=1234;F(int,netmem,0x5c)=1234;F(int,netmem,0x44)=5678;b_far=true;
    request_detour(netmem,31,NULL,0,NULL);p=last_state;
    assert(r->script_add && r->add_node==authored_node && last_cache_hash==5678);
    assert(p.op==CONV_INVITE && p.target==2 && p.value==1 && p.preview==1 && p.node==authored_node && r->invite_ticket[2]);
    join_hash=5678;t52_receive(r,2,p); /* the target's native join uses the current file too (join_existing) */
    assert(r->seats.members==5 && logged("script add ignores range uid=6035 target=232 checked_by=232"));
    /* (2) Guest holder (P2) after a trigger, host seated and observing the add node: same. */
    r=t52_setup(true);cache_add_hash=5678;cache_other_hash=1234;F(int,netmem,0x5c)=1234;F(int,netmem,0x44)=5678;b_far=true;
    conv_init(&r->seats,1);local=1;request_detour(netmem,32,NULL,0,NULL);local=0;
    assert(r->script_add && last_state.op==CONV_INVITE && last_state.target==2 && last_state.value==1 && last_state.preview==1 && last_state.node==authored_node);
    /* (3) Reverse: the START file has an add node with that number, the current file does
     * not. Never a script add (no wrong-graph exemption): ordinary 30-unit policy. */
    r=t52_setup(true);cache_add_hash=1234;cache_other_hash=5678;F(int,netmem,0x5c)=1234;F(int,netmem,0x44)=5678;b_far=true;
    request_detour(netmem,33,NULL,0,NULL);
    assert(!r->script_add && last_cache_hash==5678 && last_state.op==CONV_RESULT && last_state.target==2 && !last_state.value && !r->invite_ticket[2]);
    assert(logged("invite rejected target=232 outside 30-unit owner range nearest=100.0"));
    /* (4) Current file unknown yet (ctor value -1, or 0): the start file is the current file. */
    r=t52_setup(true);cache_add_hash=1234;cache_other_hash=5678;F(int,netmem,0x5c)=1234;F(int,netmem,0x44)=-1;b_far=true;
    request_detour(netmem,34,NULL,0,NULL);assert(r->script_add && last_cache_hash==1234 && last_state.op==CONV_INVITE && last_state.preview==1);
    r=t52_setup(true);cache_add_hash=1234;cache_other_hash=5678;F(int,netmem,0x5c)=1234;F(int,netmem,0x44)=0;b_far=true;
    request_detour(netmem,35,NULL,0,NULL);assert(r->script_add && last_cache_hash==1234);
    /* (5) Neither file yields the add node (the current file is not cached here): fall back
     * exactly as before, ordinary policy; the start file is not consulted. */
    r=t52_setup(true);cache_add_hash=1234;cache_other_hash=-7;F(int,netmem,0x5c)=1234;F(int,netmem,0x44)=5678;b_far=true;
    request_detour(netmem,36,NULL,0,NULL);
    assert(!r->script_add && last_cache_hash==5678 && last_state.op==CONV_RESULT && !last_state.value && !r->invite_ticket[2]);
    /* (6) Guest holder, trigger and add node in one network batch, unseated host: the host's
     * LastFileNameHash/LastNodeId still name the old file (its LocalClient applies A's relay
     * after server receive). The invite waits instead of being refused, then is granted
     * from the host's own lookup once the relay is applied. */
    r=t52_setup(true);cache_add_hash=5678;cache_other_hash=1234;F(void *,netmem,0x28)=NULL;F(int,netmem,0x5c)=1234;F(int,netmem,0x44)=1234;F(int,netmem,0x40)=12;
    conv_init(&r->seats,1);p=packet(r,CONV_INVITE);p.target=2;p.request=37;p.value=1;p.node=authored_node;before=broadcasts;
    on_request((void *)2,(const unsigned char *)&p,sizeof(p));
    assert(r->script_queued==4 && !r->invite_ticket[2] && broadcasts==before && logged("script add awaits host node uid=6035 target=232 node=133"));
    replay_script_invites(r,GetTickCount64());assert(r->script_queued==4 && broadcasts==before); /* not applied yet */
    F(int,netmem,0x44)=5678;F(int,netmem,0x40)=authored_node;replay_script_invites(r,GetTickCount64());
    assert(!r->script_queued && r->invite_ticket[2] && last_state.op==CONV_INVITE && last_state.preview==1 && last_state.node==authored_node && last_cache_hash==5678);
    /* ... and if the relay never arrives, a bounded refusal, never a grant. */
    r=t52_setup(true);cache_add_hash=5678;cache_other_hash=1234;F(void *,netmem,0x28)=NULL;F(int,netmem,0x5c)=1234;F(int,netmem,0x44)=1234;F(int,netmem,0x40)=12;
    conv_init(&r->seats,1);p=packet(r,CONV_INVITE);p.target=2;p.request=38;p.value=1;p.node=authored_node;
    on_request((void *)2,(const unsigned char *)&p,sizeof(p));assert(r->script_queued==4);
    r->queued_deadline[2]=0;before=broadcasts;replay_script_invites(r,GetTickCount64());
    assert(!r->script_queued && !r->invite_ticket[2] && broadcasts==before+1 && last_state.op==CONV_RESULT && last_state.actor==1 && !last_state.value);
    /* (7) R4: the target left between the holder's dispatch and host receive. The host
     * refuses (invitation-authority-or-target) and now answers the holder, whose add
     * request completes at once (rc13: only after the 15 s deadline). */
    r=t52_setup(false);conv_init(&r->seats,1);r->seats.members=3;
    r->seats.request=39;r->seats.waiting=4;r->deadline=GetTickCount64()+15000;
    present_mask=3;done=completed;before=broadcasts;
    p=packet(r,CONV_INVITE);p.target=2;p.request=39;on_request((void *)2,(const unsigned char *)&p,sizeof(p));
    assert(broadcasts==before+1 && last_state.op==CONV_RESULT && last_state.actor==1 && last_state.target==2 && last_state.request==39 && !last_state.value);
    assert(logged("reason=invitation-authority-or-target") && logged("invite refusal answered uid=6035 holder=1 target=232 request=39"));
    p=last_state;local=1;r->serial=p.serial-1;on_state((void *)1,(const unsigned char *)&p,sizeof(p));local=0;
    assert(completed==done+1 && !completed_ok && !r->seats.waiting && !r->deadline);
    present_mask=7;
    /* a stale-term invite from a former holder is answered too */
    before=broadcasts;p=packet(r,CONV_INVITE);p.target=2;p.request=40;p.term=r->term+1;on_request((void *)2,(const unsigned char *)&p,sizeof(p));
    assert(broadcasts==before+1 && last_state.op==CONV_RESULT && last_state.request==40 && !last_state.value);
    /* nothing a holder could be waiting for: self, invalid seat, non-positive request */
    before=broadcasts;p=packet(r,CONV_INVITE);p.target=1;p.request=41;on_request((void *)2,(const unsigned char *)&p,sizeof(p));assert(broadcasts==before);
    p.target=5;on_request((void *)2,(const unsigned char *)&p,sizeof(p));assert(broadcasts==before);
    p.target=2;p.request=0;on_request((void *)2,(const unsigned char *)&p,sizeof(p));assert(broadcasts==before);
    reset_detour(NULL,NULL);graph_enabled=false;game_loading=false;b_far=false;preview_bark=false;cache_add_hash=cache_other_hash=0;join_hash=1234;
    loaded_conv_m=loading_m=NULL;object_class=NULL;class_assignable=NULL;script_node_class=NULL;
    puts("PASS t63 cross-file add node (start file != current file after a trigger): current-file lookup for host and guest holders, no start-file exemption, unset current hash uses the start file, uncached current file falls back to ordinary policy, same-batch guest relay waits then grants, bounded expiry; R4 refused invites answered at once (left target, stale term), never for self/invalid/zero request");
}
int main(void) {
    conv_record *r;int wire;
    count_original=fake_count;request_original=fake_request;request_receive_original=fake_receive;
    completed_original=fake_complete;bark_completed_original=fake_complete;reply_original=fake_reply;
    swap_original=fake_swap;suggest_original=fake_suggest;reset_original=fake_reset;
    F(uint64_t,netmem,0x78)=42;F(void *,netmem,0x28)=flowmem;F(uint64_t,flowmem,0x20)=42;
    F(void *,flowmem,0xb8)=controller;F(void *,controller,0x18)=netmem;F(int,controller,0x14)=7;
    F(bool,flowmem,0x14)=true;r=find(42,true);r->root=wl3_gc_handle((Il2CppObject *)netmem,0);conv_init(&r->seats,0);
    /* R-006: this callback has no authenticated transport identity. Every legacy
     * carrier must be inert, even when it claims a present/current-holder seat. */
    { int failures=0,k;const int ops[]={CONV_JOIN,CONV_LEAVE,CONV_AUTHORITY,CONV_SUGGEST};
      for(k=0;k<4;k++) {
        conv_init(&r->seats,0);r->seats.members=k==0?1:7;
        assert(conv_pack(ops[k],k==0?1:0,k==2?2:123,&wire));F(int,message,0x10)=wire;
        suggest_receive_detour(netmem,message,NULL);
        if(r->seats.members!=(k==0?1u:7u) || r->seats.authority!=0 || r->seats.suggested) {
          printf("R-006 FAIL legacy opcode %d changed canonical state\n",ops[k]);failures++;
        }
      }
      if(failures)return 1;
      conv_init(&r->seats,0);
    }
    F(int,message,0x10)=conv_request(7,0,1);F(bool,message,0x28)=true;
    request_receive_detour(netmem,message,NULL);reply_detour(netmem,message,NULL);
    assert(!received && !completed && r->seats.members==1);
    r->generation=100;r->term=1;F(void *,netmem,0x60)=netmem;
    {int i;for(i=0;i<3;i++)F(int,pcs[i],0x164)=conv_faction(i);}
    request_detour(netmem,7,NULL,0,NULL);assert(broadcasts==2 && !sent_count);
    { conv_packet p=packet(r,CONV_JOIN);uint64_t token=r->invite_ticket[1];
      /* B cannot use A's observed invitation token; unknown connection cannot act. */
      p.token=token;p.value=1;on_request((void *)3,(const unsigned char *)&p,sizeof(p));assert(r->seats.members==1);
      p.generation--;on_request((void *)2,(const unsigned char *)&p,sizeof(p));assert(r->seats.members==1);p.generation++;
      p.token=0;on_request((void *)2,(const unsigned char *)&p,sizeof(p));assert(r->seats.members==1);p.token=token;
      {uint64_t deadline=r->invite_deadline[1];r->invite_deadline[1]=0;
       on_request((void *)2,(const unsigned char *)&p,sizeof(p));assert(r->seats.members==1);r->invite_deadline[1]=deadline;}
      on_request((void *)99,(const unsigned char *)&p,sizeof(p));assert(r->seats.members==1);
      on_request((void *)2,(const unsigned char *)&p,sizeof(p));assert(r->seats.members==3 && !completed);
      on_request((void *)2,(const unsigned char *)&p,sizeof(p));assert(!completed); /* duplicate ACK */
      p.token=r->invite_ticket[2];on_request((void *)3,(const unsigned char *)&p,sizeof(p));
      assert(completed==1 && completed_req==7 && completed_ok && r->seats.members==7);
    }
    count_detour(flowmem,2,NULL);assert(F(int,flowmem,0x18)==3);
    { conv_packet p=packet(r,CONV_AUTHORITY);conv_seats before=r->seats;
      p.value=2;on_request((void *)3,(const unsigned char *)&p,sizeof(p));assert(!memcmp(&before,&r->seats,sizeof(before)));
      p.actor=1;on_request((void *)3,(const unsigned char *)&p,sizeof(p));assert(!memcmp(&before,&r->seats,sizeof(before)));
      p.actor=0;p.generation--;on_request((void *)2,(const unsigned char *)&p,sizeof(p));assert(!memcmp(&before,&r->seats,sizeof(before)));
      p=packet(r,CONV_LEAVE);p.target=1;on_request((void *)3,(const unsigned char *)&p,sizeof(p));
      assert(r->seats.members==3); /* target ignored: B can only leave B */
      r->seats.members=7;
    }
    local=1;suggest_detour(netmem,101,false,NULL);local=2;suggest_detour(netmem,102,false,NULL);
    assert(r->seats.suggested==6 && r->seats.suggestion[1]==101 && r->seats.suggestion[2]==102);
    local=0;r->seats.choice=2;assert(give_detour(netmem,NULL));assert(r->seats.authority==2);
    assert(!give_detour(netmem,NULL));
    local=2;assert(!wl3_conversation_authority(42,232));r->seats.choice=1;assert(give_detour(netmem,NULL));assert(r->seats.authority==1);
    {conv_packet p=packet(r,CONV_AUTHORITY);p.value=0;p.term--;local=0;
     on_request((void *)2,(const unsigned char *)&p,sizeof(p));assert(r->seats.authority==1);
     p.term=r->term;on_request((void *)2,(const unsigned char *)&p,sizeof(p));
     assert(r->held && r->seats.authority==1);r->held_frames=2;release_held(r,GetTickCount64()); /* t18: hand-over to a seated host waits for its local relay */
     assert(r->seats.authority==0);
     p=packet(r,CONV_SUGGEST);p.preview=1;p.value=99;p.node=F(int,netmem,0x40);
     on_request((void *)3,(const unsigned char *)&p,sizeof(p));assert(r->seats.suggestion[2]==102);
     p.preview=0;p.node++;on_request((void *)3,(const unsigned char *)&p,sizeof(p));assert(r->seats.suggestion[2]==102);
     p.version++;on_request((void *)3,(const unsigned char *)&p,sizeof(p));assert(r->seats.suggestion[2]==102);
    }
    {conv_packet p=last_state;uint64_t serial=r->serial;local=1;p.members=1;p.authority=0;p.suggested=0;p.serial++;
     on_state((void *)3,(const unsigned char *)&p,sizeof(p));assert(r->seats.members==7); /* forged H2C */
     on_state((void *)1,(const unsigned char *)&p,sizeof(p)-1);assert(r->seats.members==7);
     on_state((void *)1,(const unsigned char *)&p,sizeof(p));assert(r->seats.members==1);
     p.serial=serial;p.members=7;on_state((void *)1,(const unsigned char *)&p,sizeof(p));assert(r->seats.members==1);
     p.serial+=100;p.generation--;on_state((void *)1,(const unsigned char *)&p,sizeof(p));assert(r->seats.members==1);
     local=0;
    }
    assert(!closed && wl3_conversation_members(42)==1 && wl3_conversation_members(99)==0);
    {conv_packet p=last_state;release_record(r);local=1;
     on_state((void *)1,(const unsigned char *)&p,sizeof(p));assert(!find(42,false));
     r=find(42,true);r->generation=p.generation+1;r->root=wl3_gc_handle((Il2CppObject *)netmem,0);conv_init(&r->seats,0);
     local=0;p=packet(r,CONV_LEAVE);p.generation--;host_request(0,&p);assert(r->seats.members==1);
    }
    reset_detour(NULL,NULL);assert(!find(42,false));assert(!roots[1] && forwarded==1);
    r=find(43,true);r->root=wl3_gc_handle((Il2CppObject *)netmem,0);r->callback_root=wl3_gc_handle((Il2CppObject *)controller,0);
    F(uint64_t,netmem,0x78)=43;currentplayer_original=fake_currentplayer;currentplayer_detour(netmem,NULL,NULL);
    assert(!find(43,false) && !roots[1] && !roots[2]); /* inline native Dispose path */
    isremote_original=fake_isremote;canstart_original=fake_canstart;serverstart_original=fake_serverstart;
    F(uint64_t,netmem,0x78)=42;F(uint64_t,othernet,0x78)=43;F(int,listenerpc,0x164)=232;
    r=find(42,true);r->root=wl3_gc_handle((Il2CppObject *)netmem,0);conv_init(&r->seats,2);
    assert(!canstart_detour(NULL,12,listenerpc,NULL)); /* B's existing remote conversation */
    F(uint64_t,joinmsg,0x10)=42;F(int,joinmsg,0x3c)=1;F(bool,joinmsg,0x48)=true;
    admission_result=false;serverstart_detour(NULL,joinmsg,NULL);assert(!admission_result);
    /* Legacy IsJoining cannot borrow another faction or bypass invitations. */
    F(uint64_t,joinmsg,0x20)=42;start_detour(NULL,joinmsg,NULL);assert(r->seats.members==4);
    r=find(43,true);r->root=wl3_gc_handle((Il2CppObject *)othernet,0);conv_init(&r->seats,1);
    serverstart_detour(NULL,joinmsg,NULL);assert(!admission_result); /* A busy elsewhere */
    assert(!joining_id && joining_faction==-1 && requested_faction==-1);
    release_record(find(42,false));release_record(find(43,false));
    local=1;have_manager=true;invoke=fake_invoke;join_local_m=(const MethodInfo *)(uintptr_t)1;remove_ended_m=(const MethodInfo *)(uintptr_t)2;join_success=true;
    F(uint64_t,netmem,0x78)=44;F(void *,netmem,0x28)=NULL;F(int,netmem,0x44)=0;F(int,netmem,0x5c)=1234;F(int,netmem,0x40)=-1;
    r=find(44,true);r->root=wl3_gc_handle((Il2CppObject *)netmem,0);conv_init(&r->seats,2);
    F(void *,controller,0x28)=flowmem;F(bool,flowmem,0x56)=true;
    join_existing(netmem,r);assert(r->seats.members==6 && F(int,flowmem,0x18)==2 && !F(bool,netmem,0x11));
    F(void *,netmem,0x28)=NULL;conv_init(&r->seats,2);join_success=false;
    join_existing(netmem,r);assert(r->seats.members==4 && !F(bool,netmem,0x11));release_record(r);have_manager=false;
    active=0;count_detour(flowmem,17,NULL);assert(F(int,flowmem,0x18)==17);
    {conv_packet p=last_state;int n=broadcasts;on_request((void *)2,(const unsigned char *)&p,sizeof(p));assert(broadcasts==n);}
    request_receive_detour(NULL,NULL,NULL);assert(received==1);
    active=1;creation_active=preview_bark=true;local=0;
    F(uint64_t,netmem,0x78)=99;F(void *,netmem,0x28)=flowmem;F(void *,flowmem,0xb8)=controller;
    r=find(99,true);r->root=wl3_gc_handle((Il2CppObject *)netmem,0);conv_init(&r->seats,0);
    {int before=broadcasts,done=completed;request_detour(netmem,17,NULL,0,NULL);
     assert(broadcasts==before && completed==done+1 && !completed_ok && !r->seats.waiting && r->seats.members==1);}
    release_record(r);creation_active=preview_bark=false;
    puts("PASS creation voice bark completes invitation locally without recruiting other editors");
    t18_tests();
    t38_tests();
    t45_tests();
    t45_join_tests();
    t52_tests();
    t63_tests();
    puts("PASS R-006 authenticated generations, invitation ACK ownership, holder terms, legacy rejection; conversation real detours: targeted delivery, duplicate replies, quorum, count normalization, distinct suggestions, authority and cleanup");
    return 0;
}

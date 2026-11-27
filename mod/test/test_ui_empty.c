/* Exercise the actual vacancy reconciler with synthetic Unity objects. The
 * fake native factory binds independent events just like F70BE0; production
 * code must preserve that binding, authoritative fields and GC lifetimes. */
#include <assert.h>
#include <string.h>
#include <stdio.h>
#include "../src/features/ui_lobby_empty.c"

typedef struct object O;
struct object {
    int kind,alive,count,host,direct,clicks;
    bool active,interactable;
    O *go,*slot,*button,*key,*event,*target,*players,*empty,*empty_slot,*prefab,*parent,*up,*down,*local,*vis,*other;
};
static O pool[1024];static int used,limit=3,factory_calls,factory_fail,destroys,stores,order;
static void *roots[128];static bool boxed_boolean;
static O *obj(int kind) {O *o=&pool[used++];assert(used<1024);memset(o,0,sizeof(*o));o->kind=kind;o->alive=1;return o;}
static O *make_row(O *self) {
    O *go=obj(2),*slot=obj(3),*button=obj(4),*event=obj(5),*key=obj(6),*bg=obj(2),*kg=obj(2);
    go->slot=slot;slot->go=go;slot->button=button;slot->key=key;button->go=bg;key->go=kg;
    button->event=event;event->target=self;button->interactable=true;bg->active=kg->active=!self->direct;
    return go;
}
static O *staging(int host,int direct) {
    O *s=obj(1);s->host=host;s->direct=direct;s->players=obj(7);s->players->count=1;
    s->prefab=obj(2);s->empty=make_row(s);s->empty_slot=s->empty->slot;
    s->up=obj(4);s->down=obj(4);s->empty_slot->button->up=s->up;s->empty_slot->button->down=s->down;s->down->up=s->empty_slot->button;
    s->local=obj(9);s->local->vis=obj(10);s->local->vis->button=s->up;s->other=obj(11);s->other->button=obj(4);
    return s;
}
int wl3_ui_lobby_slots_enabled(void) {return limit==3;}
int wl3_max_players(void) {return limit;}
int wl3_ui_alive(void *p) {return p && ((O *)p)->alive;}
uint32_t wl3_gc_handle(Il2CppObject *p,int pinned) {unsigned i;(void)pinned;if(!p)return 0;for(i=1;i<128;i++)if(!roots[i]){roots[i]=p;return i;}assert(0);return 0;}
void *wl3_ui_unbox(void *p) {return p;}
Il2CppObject *wl3_gc_target(uint32_t h) {assert(h<128);return roots[h];}
void wl3_gc_free(uint32_t h) {assert(h && roots[h]);roots[h]=NULL;}
static int root_count(void) {int n=0;unsigned i;for(i=1;i<128;i++)n+=roots[i]!=NULL;return n;}
void wl3_log(const char *fmt,...) {(void)fmt;}
Il2CppClass *wl3_class(const char *ns,const char *name) {(void)ns;(void)name;return (Il2CppClass *)1;}
const MethodInfo *wl3_method(Il2CppClass *c,const char *name,int argc) {(void)c;(void)argc;assert(!strcmp(name,"Destroy"));return (const MethodInfo *)1;}
const MethodInfo *wl3_ui_method(void *o,const char *name,int argc) {(void)o;(void)argc;assert(!strcmp(name,"EmptyPlayerSlotInitCheck"));return (const MethodInfo *)2;}
int wl3_ui_invoke_checked(const MethodInfo *m,void *o,void **args,void **out) {(void)args;assert(m==(const MethodInfo *)2);if(out)*out=NULL;wl3_ui_call(o,"EmptyPlayerSlotInitCheck",0,NULL);return !factory_fail;}
Il2CppString *wl3_string_new(const char *s) {return (Il2CppString *)s;}
void *wl3_ui_get(void *p,const char *field) {
    O *o=p;if(!o)return NULL;
    if(!strcmp(field,"players"))return o->players;
    if(!strcmp(field,"emptySlotInstance"))return o->empty;
    if(!strcmp(field,"emptyLobbySlotInstance"))return o->empty_slot;
    if(!strcmp(field,"EmptySlotPrefab"))return o->prefab;
    if(!strcmp(field,"inviteButton"))return o->button;
    if(!strcmp(field,"keybindDisplayController"))return o->key;
    if(!strcmp(field,"m_OnClick"))return o->event;
    if(!strcmp(field,"m_SelectOnUp"))return o->up;
    if(!strcmp(field,"m_SelectOnDown"))return o->down;
    if(!strcmp(field,"lobbyPlayerVisualization"))return o->vis;
    if(!strcmp(field,"readyButton") || !strcmp(field,"selectable"))return o->button;
    if(!strcmp(field,"otherPlayerOptions"))return o->other;
    assert(0);return NULL;
}
int wl3_ui_store(void *p,const char *field,void *value) {
    O *o=p;stores++;
    if(!strcmp(field,"emptySlotInstance"))o->empty=value;
    else if(!strcmp(field,"emptyLobbySlotInstance"))o->empty_slot=value;
    else if(!strcmp(field,"EmptySlotPrefab"))o->prefab=value;
    else if(!strcmp(field,"m_SelectOnUp"))o->up=value;
    else if(!strcmp(field,"m_SelectOnDown"))o->down=value;
    else assert(0);
    return 1;
}
void *wl3_ui_component(void *p,const char *ns,const char *name) {(void)ns;assert(!strcmp(name,"EmptyLobbySlot"));return p?((O *)p)->slot:NULL;}
int wl3_ui_count(void *p) {return p?((O *)p)->count:0;}
void wl3_ui_active(void *p,int value) {if(p)((O *)p)->go->active=value!=0;}
void *wl3_ui_invoke(const MethodInfo *m,void *self,void **args) {O *go=args[0];(void)m;(void)self;assert(go && go->alive);go->alive=0;destroys++;return NULL;}
void *wl3_ui_call(void *p,const char *name,int argc,void **args) {
    O *o=p;(void)argc;if(!o)return NULL;
    if(!strcmp(name,"get_activeSelf")){boxed_boolean=o->alive && o->active;return &boxed_boolean;}
    if(!strcmp(name,"SetActive")){o->active=*(bool *)args[0];return NULL;}
    if(!strcmp(name,"get_gameObject"))return o->go;
    if(!strcmp(name,"get_transform"))return o;
    if(!strcmp(name,"set_name"))return NULL;
    if(!strcmp(name,"SetAsLastSibling")){o->count=++order;return NULL;}
    if(!strcmp(name,"set_interactable")){o->interactable=*(bool *)args[0];return NULL;}
    if(!strcmp(name,"ShouldAllowInvite")){boxed_boolean=o->host && o->players->count<3;return &boxed_boolean;}
    if(!strcmp(name,"GetLocalPlayer"))return o->local;
    if(!strcmp(name,"EmptyPlayerSlotInitCheck")){
        factory_calls++;assert(!o->empty && !o->empty_slot && o->prefab && !o->prefab->slot);
        o->empty=make_row(o);o->empty_slot=o->empty->slot;
        if(factory_fail==1)o->empty_slot->button=NULL;
        return NULL;
    }
    if(!strcmp(name,"SetupNavigation")){
        O *a=o->players->count==1?o->empty_slot->button:o->other->button;
        o->up->down=a;a->up=o->up;a->down=o->down;o->down->up=a;
        wl3_ui_lobby_empty_navigation(o);return NULL;
    }
    if(!strcmp(name,"get_navigation")){O *n=obj(8);n->up=o->up;n->down=o->down;return n;}
    if(!strcmp(name,"set_navigation")){O *n=args[0];o->up=n->up;o->down=n->down;return NULL;}
    assert(0);return NULL;
}
static void click(O *button) {assert(button->interactable && button->event && button->event->target);button->event->target->clicks++;}
int main(void) {
    O *s=staging(1,0),*original=s->empty,*component=s->empty_slot,*prefab=s->prefab,*copy;int i,before;
    const int counts[]={1,2,3,2,1};const int expected[]={2,1,0,1,2};
    for(i=0;i<5;i++) {
        s->players->count=counts[i];s->empty->active=counts[i]<3;
        wl3_ui_call(s,"SetupNavigation",0,NULL);
        assert(wl3_ui_lobby_empty_update(s)==1);copy=(O *)wl3_gc_target(extra_root);
        assert((int)original->active+(copy && copy->active)==expected[i]);
        assert(s->empty==original && s->empty_slot==component && s->prefab==prefab);
        assert(s->players->count==counts[i]);
        if(copy) {
            assert(copy->slot->button->event!=original->slot->button->event);
            assert(copy->slot->button->event->target==s);assert(copy->count>original->count);
            assert(original->slot->button->down==copy->slot->button);
            assert(copy->slot->button->up==original->slot->button && s->down->up==copy->slot->button);
            click(copy->slot->button);
        }
        if(counts[i]==2){assert(s->other->button->down==original->slot->button);assert(original->slot->button->up==s->other->button && original->slot->button->down==s->down && s->down->up==original->slot->button);}
        if(expected[i])click(original->slot->button);
    }
    assert(factory_calls==2 && s->clicks==6 && stores>12);
    before=factory_calls;for(i=0;i<10;i++)wl3_ui_lobby_empty_update(s);assert(factory_calls==before);
    copy=(O *)wl3_gc_target(extra_root);s->empty=make_row(s);s->empty_slot=s->empty->slot;
    assert(wl3_ui_lobby_empty_update(s));assert(!copy->alive && wl3_gc_target(source_root)==(Il2CppObject *)s->empty);
    s->players->count=0;assert(!wl3_ui_lobby_empty_update(s));assert(root_count()==0);
    s->players->count=1;assert(wl3_ui_lobby_empty_update(s));
    /* New native source/owner must not retain old clones or callback targets. */
    copy=(O *)wl3_gc_target(extra_root);s=staging(1,0);wl3_ui_lobby_empty_update(s);assert(!copy->alive);
    copy=(O *)wl3_gc_target(extra_root);s->empty->alive=0;assert(!wl3_ui_lobby_empty_update(s));assert(!copy->alive && root_count()==0);
    wl3_ui_lobby_empty_cleanup(s);assert(root_count()==0);
    s=staging(0,0);s->players->count=2;assert(wl3_ui_lobby_empty_update(s));assert(s->empty->active && !s->empty_slot->button->interactable && !s->empty_slot->key->go->active);wl3_ui_lobby_empty_cleanup(s);
    s=staging(1,1);assert(wl3_ui_lobby_empty_update(s));copy=(O *)wl3_gc_target(extra_root);assert(copy && !copy->slot->button->go->active);wl3_ui_lobby_empty_cleanup(s);
    s=staging(1,0);limit=2;before=factory_calls;assert(!wl3_ui_lobby_empty_update(s));assert(factory_calls==before && !s->empty->active && root_count()==0);
    limit=3;factory_fail=1;original=s->empty;component=s->empty_slot;prefab=s->prefab;before=destroys;
    assert(wl3_ui_lobby_empty_update(s));assert(!extra_root && s->empty==original && s->empty_slot==component && s->prefab==prefab && destroys==before+1);
    before=factory_calls;wl3_ui_lobby_empty_update(s);assert(factory_calls==before);wl3_ui_lobby_empty_cleanup(s);assert(root_count()==0);
    factory_fail=2;before=destroys;assert(wl3_ui_lobby_empty_update(s));assert(!extra_root && destroys==before+1 && s->empty==original && s->empty_slot==component && s->prefab==prefab);wl3_ui_lobby_empty_cleanup(s);assert(root_count()==0);
    assert(wl3_ui_lobby_empty_count(2,1)==1 && wl3_ui_lobby_empty_count(3,0)==0 && wl3_ui_lobby_empty_count(3,-1)==0 && wl3_ui_lobby_empty_count(3,4)==0);
    puts("PASS actual empty-slot reconciler: 2/1/0/1/2 rows, independent invite callbacks, navigation, owner replacement, direct-connect/guest policy, MaxPlayers=2 untouched, failed-clone restoration, zero leaked roots");
    return 0;
}

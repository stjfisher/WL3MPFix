/* t51 native Options category and character-sheet Respec button.
 * Every feature's install and post-init finish at il2cpp_init, before any OptionsWindow exists, so the row set
 * wl3_mo_tab_row picks when the tab is built is final for the session. The Lone Wolf title carries a smaller
 * "subtext" with its campaign state (TextMeshPro rich text <size=75%>), the row is greyed and
 * locked once Lone Wolf is permanent, and "Restore defaults" goes through the native confirmation
 * (OnConfirmResetToDefault 0xB1E130, re/out/t51_ui.c:600-704, re/out/t59_reset.c) and never changes a campaign's
 * Lone Wolf.
 * Evidence: t51_ui.c, t51_book.c, t43_optwin.c / t43_panel.c / t43_style.c.
 * Runtime objects only. Existing Gameplay fields/factories are never changed.
 * Clone owns a fresh editor, native scroll/navigation, dictionary mode 5, category arrays.
 * Exact-byte hooks install atomically. Missing runtime UI pieces roll the clone back. */
#include "own_internal.h"
#include "ui_api.h"
#include "mod_options_api.h"
#include <string.h>
#include <stdio.h>
#define MOD_MODE 5
#define TOOLTIP_MAX 900
static wl3_feature mod_options_ui;
static void (*panel_awake_original)(void *,const MethodInfo *);
static void *cloning_source;
static void (*window_show_original)(void *,const MethodInfo *),(*panel_refresh_original)(void *,const MethodInfo *);
static void *(*panel_title_original)(void *,const MethodInfo *);
static bool (*panel_select_original)(void *,const MethodInfo *);
static void (*changed_original)(void *,bool,const MethodInfo *),(*next_original)(void *,const MethodInfo *),(*previous_original)(void *,const MethodInfo *);
static void (*reset_original)(void *,const MethodInfo *),(*populate_original)(void *,void *,bool,const MethodInfo *);
static void (*confirm_original)(void *,const MethodInfo *);
static const MethodInfo *create_m,*title_ctor_m,*action_ctor_m,*noop_m,*destroy_m,*scroll_m,*relink_m,*set_mode_m;
static Il2CppClass *action_class,*title_class,*int_class,*selectable_class,*animated_class,*button_event_class,*unity_action_class,*animation_action_class;
static const MethodInfo *button_event_ctor_m,*unity_action_ctor_m,*add_listener_m,*animation_action_ctor_m;
static const MethodInfo *event_current_m,*window_active_m;
static unsigned char tab_method[0x50],respec_method[0x50];
static struct {uint32_t window,panel,tab,category,highlight,tooltip,element[WL3_MO_COUNT];} option;
static struct {uint32_t window,button;bool bind_pending,shown;} sheets[4];
static bool syncing,constructing;
static DWORD next_ui;
static uint32_t pending_window;
/* The Shared player turns, Two-way line of sight, Recover after combat and Shared XP titles and descriptions are the
 * owner-approved wording; change none of it without asking. */
static const char *const titles[WL3_MO_COUNT]={"Show squad screen when loading (co-op host)","Free Respec","Lone Wolf",
    "Party-wide skills (Weapon/Armor Modding, Barter)","Leave areas without gathering the party",
    "Shared player turns","Two-way line of sight","Recover after combat","Shared XP"};
static const char *const descriptions[WL3_MO_COUNT]={
    "Show the squad screen when the co-op host loads a save. Three-player mode only.",
    "Respec owned rangers and companions from their character sheet outside combat, and make the Ranger HQ retraining free "
    "(no cost, and the next retraining does not get dearer). Followers that need a skill may leave, as with native retraining.",
    "With 3 or fewer rangers and companions in the squad, skill points are doubled: twice the level/Intelligence budget, and skill "
    "books and quest skill points received while it is active count double. Permanent for this campaign once turned on. While the squad "
    "has more than 3 characters it pauses (nothing new is doubled, points already given are kept) and it tops everyone up again at 3 or fewer.",
    "Weapon Modding, Armor Modding and Barter use the best value in the whole party, whoever's character has it.",
    "Leave an area through an exit without gathering the party near it (vanilla needs everyone within about 30 m). "
    "The travel options at the Broadmoor secret hatch, Morningstar at Ranger HQ and the Aspen lift stop waiting for "
    "everyone too. Combat still blocks both, a conversation still blocks an exit, and everyone travels together.",
    "In combat, all players take their turns at the same time. Moves happen at once; other actions go one at a time. "
    "Enemies act once everyone has ended their turn.",
    "In combat, both sides use one line-of-sight rule: if an enemy can see you, you can see it, and the other way round. "
    "You see every enemy that can shoot you or that you can shoot, and rooms you can see into are lit. Takes effect from the next fight.",
    "After every fight you win, the characters in it get what the Ranger HQ doctor gives: everyone gets up, heals to full, "
    "and loses injuries and the other effects a doctor cures.",
    "Every ranger and companion has the same XP: whenever one gains XP, and when a save loads, everyone below the highest "
    "is raised to match."
};
/* Lone Wolf row: title plus a smaller campaign-state subtext (orchestrator-D-lonewolf-permanent wording). */
static void lone_title(char *out,size_t size) {
    int count=wl3_mo_party_humans(),on=wl3_mo_value(WL3_MO_LONE)||wl3_mo_lone_locked();
    if(!wl3_mo_guest() && !wl3_mo_campaign_available())_snprintf_s(out,size,_TRUNCATE,"Lone Wolf <size=70%%>(unavailable)</size>");
    else if(!wl3_mo_guest() && !wl3_mo_campaign_in_game())_snprintf_s(out,size,_TRUNCATE,"Lone Wolf <size=70%%>(for the next campaign you load or start; permanent once on)</size>");
    else if(on && count>3)_snprintf_s(out,size,_TRUNCATE,"Lone Wolf <size=70%%>(paused: %d characters in the squad)</size>",count);
    else if(on)_snprintf_s(out,size,_TRUNCATE,"Lone Wolf <size=70%%>(active, permanent)</size>");
    else _snprintf_s(out,size,_TRUNCATE,"Lone Wolf <size=70%%>(permanent once on; pauses above 3 characters, keeps points)</size>");
}
static void title_of(int i,char *out,size_t size) {if(i==WL3_MO_LONE)lone_title(out,size);else _snprintf_s(out,size,_TRUNCATE,"%s",titles[i]);}
static wl3_mo_row row_of(int i) {return wl3_mo_tab_row(i,wl3_mo_available(i));}
static int offered(int i) {return row_of(i)!=WL3_MO_ROW_NOT_OFFERED;}
/* Checkbox state shown for a row: Lone Wolf outside a campaign shows the host's armed ini value; an unavailable
 * option shows off, since greyed and on is how the tab shows a permanent Lone Wolf. */
static int shown_value(int i) {
    if(row_of(i)==WL3_MO_ROW_UNAVAILABLE)return 0;
    if(i==WL3_MO_LONE && !wl3_mo_guest() && !wl3_mo_campaign_in_game())return wl3_mo_lone_armed();
    return wl3_mo_value(i)!=0;
}
static int row_interactable(int i) {
    if(wl3_mo_guest() || row_of(i)!=WL3_MO_ROW_OFFERED)return 0;
    if(i==WL3_MO_LONE) {
        if(!wl3_mo_campaign_available())return 0;
        if(!wl3_mo_campaign_in_game())return 1;          /* arming the next campaign */
        return !wl3_mo_lone_locked();  /* permanent: greyed and locked on */
    }
    return 1;
}
static void tooltip_text(int i,char *out,size_t size) {
    int guest=wl3_mo_guest();wl3_mo_session s;const char *line;
    s.guest=guest;s.two_player=wl3_max_players()<3;s.peers_capable=wl3_mo_peer_capable();line=wl3_mo_tab_line(i,wl3_mo_available(i),s);
    _snprintf_s(out,size,_TRUNCATE,"%s%s%s%s%s",descriptions[i],guest?"\nSet by the host":"",line?"\n":"",line?line:"",
        i==WL3_MO_LONE && wl3_mo_lone_locked()?"\nLone Wolf is on for this campaign: it is permanent and cannot be switched off.":
        i==WL3_MO_LONE && !guest && wl3_mo_campaign_available() && !wl3_mo_campaign_in_game()?"\nOutside a campaign this arms Lone Wolf for the next campaign you load or start that does not have it yet.":"");
}
static void *target(uint32_t h) {return h?wl3_gc_target(h):NULL;}
static void root(uint32_t *h,void *o) {if(*h)wl3_gc_free(*h);*h=o?wl3_gc_handle(o,0):0;}
static void *go(void *c) {return c?wl3_ui_call(c,"get_gameObject",0,NULL):NULL;}
static void *tr(void *c) {return c?wl3_ui_call(c,"get_transform",0,NULL):NULL;}
static int visible(void *c) {void *v=c?wl3_ui_unbox(wl3_ui_call(go(c),"get_activeInHierarchy",0,NULL)):NULL;return v && *(bool *)v;}
static int window_visible(void *c) {void *v=c?wl3_ui_unbox(wl3_ui_invoke(window_active_m,c,NULL)):NULL;return v && *(bool *)v;}
static void destroy(void *o) {void *a[1]={o};if(o)wl3_ui_invoke(destroy_m,NULL,a);}
static int is_panel(void *o) {return o && o==target(option.panel);}
void *wl3_mo_element(int i) {return i>=0 && i<WL3_MO_COUNT?target(option.element[i]):NULL;}
void *wl3_mo_tab(void) {return target(option.tab);}
int wl3_mo_mode(void) {int mode=-1;wl3_ui_read(target(option.window),"currentMode",&mode);return mode;}
void *wl3_mo_respec_button(void) {
    size_t i;void *b,*v;
    for(i=0;i<WL3_COUNT(sheets);++i)if(window_visible(target(sheets[i].window)) && wl3_ui_alive(b=target(sheets[i].button))) {
        v=wl3_ui_unbox(wl3_ui_call(go(b),"get_activeInHierarchy",0,NULL));if(v && *(bool *)v)return b;
    }
    return NULL;
}
static void retire_sources(void *component) {
    void *styles=wl3_ui_components(go(component),"InXile.UI.WL3","TextMeshProStyleApplier");
    uint32_t sh=styles?wl3_gc_handle(styles,0):0;size_t i,n=styles?OF(size_t,styles,0x18):0;
    /* A cloned applier can retain its source's runtime cache, outside the cloned hierarchy.
     * Clear only the cloned cache; retain the native font/color/selection styling. */
    if(sh && n<64)for(i=0;i<n;++i)wl3_ui_store(OF(void *,target(sh),0x20+i*8),"cachedTextSource",NULL);
    if(sh)wl3_gc_free(sh);
    {void *sources=wl3_ui_components(go(component),"InXile.UI.Extensions","StringDBTextSource");uint32_t h=sources?wl3_gc_handle(sources,0):0;n=sources?OF(size_t,sources,0x18):0;
    if(h && n<64)for(i=0;i<n;++i) {void *s=OF(void *,target(h),0x20+i*8);if(s){wl3_ui_store(s,"text",NULL);destroy(s);}}
    if(h)wl3_gc_free(h);}
}
static void label(void *l,const char *text) {void *a[1]={wl3_string_new(text)};if(l)wl3_ui_call(l,"set_text",1,a);}
static void all_labels(void *c,const char *text) {
    static const char *const ns[]={"TMPro","UnityEngine.UI"},*const types[]={"TextMeshProUGUI","Text"};size_t k;
    retire_sources(c);
    for(k=0;k<2;++k) {
        void *labels=wl3_ui_components(go(c),ns[k],types[k]);uint32_t h=labels?wl3_gc_handle(labels,0):0;size_t i,n=labels?OF(size_t,labels,0x18):0;
        if(h && n<16)for(i=0;i<n;++i)label(OF(void *,target(h),0x20+i*8),text);
        if(h)wl3_gc_free(h);
    }
}
/* Replace the entire UnityEvent, including serialized persistent calls, before adding our callback.
 * UnityAction's verified shared constructor installs m_target with the managed write barrier. */
static int bind_button(void *button,void *owner,unsigned char method[0x50]) {
    void *e=wl3_object_new(button_event_class),*a=wl3_object_new(unity_action_class),*args[1];uint32_t er,ar;int ok=0;
    if(!e || !a)return 0;er=wl3_gc_handle(e,0);ar=wl3_gc_handle(a,0);
    if(er && ar && wl3_ui_invoke_checked(button_event_ctor_m,e,NULL,NULL)) {
        ((void (*)(void *,void *,const MethodInfo *,const MethodInfo *))wl3_method_pointer(unity_action_ctor_m))(a,owner,(const MethodInfo *)method,unity_action_ctor_m);
        args[0]=a;
        ok=wl3_ui_invoke_checked(add_listener_m,e,args,NULL) && wl3_ui_store(button,"m_OnClick",e);
    }
    if(er)wl3_gc_free(er);if(ar)wl3_gc_free(ar);return ok;
}
static void show_tab(void *window,const MethodInfo *m) {int current=-1,mode=MOD_MODE;bool force=false;void *a[2]={&mode,&force};(void)m;
    if(wl3_ui_read(window,"currentMode",&current) && current!=MOD_MODE)wl3_ui_invoke(set_mode_m,window,a);}
static int bind_category(void *category,void *window) {
    void *action=wl3_object_new(animation_action_class);uint32_t h;int ok;
    if(!action)return 0;h=wl3_gc_handle(action,0);if(!h)return 0;
    /* Runtime delegate fields survive Unity.Instantiate. The donor's animation callback
     * selects Gameplay after the fresh Button event selected mode5 (3P reopening proof).
     * CallClickCallback A82CC0 uses this Action; give it our same idempotent native-mode callback. */
    ((void (*)(void *,void *,const MethodInfo *,const MethodInfo *))wl3_method_pointer(animation_action_ctor_m))(action,window,(const MethodInfo *)tab_method,animation_action_ctor_m);
    ok=wl3_ui_store(category,"clickAnimationCompleteCallback",action);wl3_gc_free(h);return ok;
}
static void respec_click(void *window,const MethodInfo *m) {
    void *pc=wl3_ui_get(window,"selectedCharacter");(void)m;
    if(wl3_mo_respec(pc))wl3_log("mod_options: Respec clicked from character sheet");
}
static void clear_option(void) {
    int i;root(&option.window,NULL);root(&option.panel,NULL);root(&option.tab,NULL);root(&option.category,NULL);root(&option.highlight,NULL);root(&option.tooltip,NULL);
    for(i=0;i<WL3_MO_COUNT;++i)root(&option.element[i],NULL);
}
static void sync(void) {
    int i,selected=0,depth;bool want,interactable;void *e,*args[1],*es,*selection,*cursor,*tip;char text[TOOLTIP_MAX],title[200];
    /* t55 F6: a destroyed OptionsWindow must not make every retained call throw. */
    if(option.window && !wl3_ui_alive(target(option.window))){clear_option();return;}
    if(option.highlight && !wl3_ui_alive(target(option.highlight)))root(&option.highlight,NULL);
    if(option.category && !wl3_ui_alive(target(option.category)))root(&option.category,NULL);
    /* G's read-only probe: the native opening animation left the copied category CanvasGroup
     * at alpha=0. The window's serialized fade targets contain only its original five tabs.
     * The cloned group must be visible beneath the native window's own fading hierarchy. */
    if(window_visible(target(option.window)) && target(option.category) && !constructing) {
        float alpha=1.0f;void *group=wl3_ui_component(go(target(option.category)),"UnityEngine","CanvasGroup");
        args[0]=&alpha;if(group)wl3_ui_call(group,"set_alpha",1,args);
    }
    if(target(option.highlight) && !constructing) {bool on=false;int mode=-1;wl3_ui_read(target(option.window),"currentMode",&mode);on=mode==MOD_MODE;args[0]=&on;wl3_ui_call(target(option.highlight),"set_enabled",1,args);}
    if(!window_visible(target(option.window)) || !visible(target(option.panel)) || constructing)return;
    es=wl3_ui_invoke(event_current_m,NULL,NULL);selection=es?wl3_ui_call(es,"get_currentSelectedGameObject",0,NULL):NULL;
    for(i=0;i<WL3_MO_COUNT;++i)for(cursor=tr(selection),depth=0;cursor && depth<24;++depth) {
        if(go(cursor)==go(target(option.element[i]))){selected=i;break;}
        cursor=wl3_ui_call(cursor,"get_parent",0,NULL);
    }
    syncing=true;
    __try {
        for(i=0;i<WL3_MO_COUNT;++i)if((e=target(option.element[i]))!=NULL && wl3_ui_alive(e)) {
            title_of(i,title,sizeof(title));label(wl3_ui_get(e,"titleLabel"),title);
            want=shown_value(i)!=0;args[0]=&want;wl3_ui_call(e,"set_isOn",1,args);
            interactable=row_interactable(i)!=0;args[0]=&interactable;wl3_ui_call(e,"set_Interactable",1,args);
            {void *selectables=wl3_ui_components(go(e),"UnityEngine.UI","Selectable");uint32_t h=selectables?wl3_gc_handle(selectables,0):0;
             size_t k,n=selectables?OF(size_t,selectables,0x18):0;float alpha=interactable?1.0f:0.55f;
             if(h && n<32)for(k=0;k<n;++k){void *s=OF(void *,target(h),0x20+k*8);args[0]=&interactable;wl3_ui_call(s,"set_interactable",1,args);}
             if(h)wl3_gc_free(h);args[0]=&alpha;wl3_ui_call(wl3_ui_get(e,"titleLabel"),"set_alpha",1,args);}
        }
        /* Native tooltip font, width, padding and CanvasGroup; no extra labels inside checkbox rows. */
        tip=target(option.tooltip);
        if(tip) {float alpha=1.0f;bool yes=true;
            tooltip_text(selected,text,sizeof(text));
            label(wl3_ui_get(tip,"textDisplay"),text);wl3_ui_write_value(tip,"needShow",&yes);
            args[0]=&alpha;wl3_ui_call(wl3_ui_get(tip,"canvasGroup"),"set_alpha",1,args);wl3_ui_active(tip,1);
        }
    } __finally {syncing=false;}
}
static void *make_checkbox(void *panel,int i,void *container) {
    void *title=wl3_object_new(title_class),*action=wl3_object_new(action_class),*values=wl3_array_new(int_class,2),*e=NULL,*args[6];
    uint32_t roots[3]={0};int id=0x61;bool initial=shown_value(i)!=0,no=false;size_t j;
    if(!title || !action || !values)return NULL;
    roots[0]=wl3_gc_handle(title,0);roots[1]=wl3_gc_handle(action,0);roots[2]=wl3_gc_handle(values,0);
    if(!roots[0] || !roots[1] || !roots[2])goto done;
    args[0]=&id;if(!wl3_ui_invoke_checked(title_ctor_m,title,args,NULL))goto done;
    ((void (*)(void *,void *,const MethodInfo *,const MethodInfo *))wl3_method_pointer(action_ctor_m))(action,panel,noop_m,action_ctor_m);
    OF(int,values,0x20)=0x372;OF(int,values,0x24)=0x371;
    args[0]=title;args[1]=&initial;args[2]=action;args[3]=values;args[4]=container;args[5]=&no;
    if(!wl3_ui_invoke_checked(create_m,NULL,args,&e))e=NULL;
    if(e) {static const char *const names[WL3_MO_COUNT]={"WL3ModSquadLoad","WL3ModFreeRespec","WL3ModLoneWolf","WL3ModPartySkills","WL3ModExitRange",
            "WL3ModSharedTurns","WL3ModTwoWayLineOfSight","WL3ModRecoverAfterCombat","WL3ModSharedXp"};
        char text[200];void *a[1]={wl3_string_new(names[i])};
        root(&option.element[i],e);wl3_ui_call(e,"set_name",1,a);retire_sources(e);title_of(i,text,sizeof(text));label(wl3_ui_get(e,"titleLabel"),text);}
done: for(j=0;j<3;++j)if(roots[j])wl3_gc_free(roots[j]);return e;
}
static uint32_t extended_array(void *old,Il2CppClass *cls,void *last) {
    void *a;size_t i,n=old?OF(size_t,old,0x18):0;uint32_t h;
    if(n!=5)return 0;a=wl3_array_new(cls,6);if(!a)return 0;h=wl3_gc_handle(a,0);if(!h)return 0;
    for(i=0;i<n;++i)if(!wl3_store_reference(a,(void **)((char *)a+0x20+i*8),OF(void *,old,0x20+i*8))){wl3_gc_free(h);return 0;}
    if(!wl3_store_reference(a,(void **)((char *)a+0x48),last)){wl3_gc_free(h);return 0;}
    return h;
}
static void add_tab(void *window) {
    void *source=wl3_ui_get(window,"gamePanel"),*p=NULL,*b=NULL,*category=NULL,*editor,*group,*child,*a[2],*buttons,*donor,*anim,*parent,*dict,*list,*e,*highlight;
    int i,mode=MOD_MODE,children=0;bool dictionary_added=false,list_added=false,arrays_changed=false;float dy=-250;
    uint32_t old_buttons=0,old_animated=0,new_buttons=0,new_animated=0;
    if(target(option.window)==window && wl3_ui_alive(target(option.panel))) {
        /* BasicButtonWrapper.OnDisable BAA4A0 / AnimatedTextButton.OnDisable A83510 clear
         * runtime Button listeners when the window closes. Rebind on EVERY native show. */
        if(!bind_button(target(option.tab),window,tab_method) || !bind_category(target(option.category),window))
            wl3_log("mod_options: category rebind failed; no setting changed");
        return;
    }
    if(wl3_ui_alive(target(option.panel)))return;
    clear_option();root(&option.window,window);constructing=true;
    __try {
        buttons=wl3_ui_get(window,"categoryButtons");dict=wl3_ui_get(window,"optionsPanelDictionary");list=wl3_ui_get(window,"optionsPanelList");
        if(!source || !buttons || OF(size_t,buttons,0x18)!=5 || !dict || !list)goto failed;
        old_buttons=wl3_gc_handle(buttons,0);old_animated=wl3_gc_handle(wl3_ui_get(window,"categoryAnimatedTextButtons"),0);
        if(!old_buttons || !old_animated || OF(size_t,target(old_animated),0x18)!=5)goto failed; /* t55 F11 */
        donor=OF(void *,buttons,0x20);if(!donor)goto failed;
        parent=wl3_ui_call(tr(source),"get_parent",0,NULL);cloning_source=source;p=wl3_ui_clone(source,parent,"WL3ModOptionsPanel",0);
        if(!p)goto failed;root(&option.panel,p);
        /* Instantiate may defer Awake until activation under the canvas. Let native Awake finish
         * BEFORE deleting the copied/native factory contents (live smoke C). */
        wl3_ui_active(p,1);cloning_source=NULL;
        editor=wl3_ui_get(p,"editorContainer");group=wl3_ui_get(p,"generalOptionsContainer");if(!editor || !group)goto failed;
        {void *v=wl3_ui_unbox(wl3_ui_call(editor,"get_childCount",0,NULL));if(!v)goto failed;children=*(int *)v;}
        if(children<0 || children>128)goto failed;
        wl3_log("mod_options: initialized cloned editor with %d direct children; replacing them",children);
        for(i=children-1;i>=0;--i){a[0]=&i;child=wl3_ui_call(editor,"GetChild",1,a);if(go(child)!=go(group))destroy(go(child));}
        {void *v=wl3_ui_unbox(wl3_ui_call(group,"get_childCount",0,NULL));if(!v)goto failed;children=*(int *)v;}
        for(i=children-1;i>=0;--i){a[0]=&i;child=wl3_ui_call(group,"GetChild",1,a);
            if(wl3_ui_component(go(child),"InXile.UI.WL3","BaseOptionsElement"))destroy(go(child));}
        all_labels(group,"Mod Options");
        for(i=0;i<WL3_MO_COUNT;++i)if(offered(i)) {e=make_checkbox(p,i,group);if(!e)goto failed;}
        root(&option.tooltip,wl3_ui_get(p,"display"));if(!target(option.tooltip))goto failed;
        /* GetFirstSelectable is a folded field accessor (B1AD60). Both element subclasses share BaseOptionsElement
         * selectable+38; point its field at our first native checkbox instead of hooking that shared accessor. */
        if(!wl3_ui_store(p,"languageDropdown",target(option.element[0])))goto failed;
        wl3_ui_active(p,1);wl3_ui_invoke(scroll_m,p,NULL);a[0]=editor;wl3_ui_invoke(relink_m,p,a);wl3_ui_active(p,0);
        /* BasicButtonWrapper owns its Button (+18); clone the complete native animated category,
         * so this also works when the Selectable is a child rather than on the wrapper's GameObject. */
        donor=OF(void *,target(old_animated),0x20);if(!donor)goto failed;
        parent=wl3_ui_call(tr(donor),"get_parent",0,NULL);
        {void *v=wl3_ui_unbox(wl3_ui_call(tr(donor),"get_anchoredPosition",0,NULL));float first[2]={0,0};
         if(v)memcpy(first,v,sizeof(first));v=wl3_ui_unbox(wl3_ui_call(tr(OF(void *,target(old_animated),0x28)),"get_anchoredPosition",0,NULL));
         if(v && ((float *)v)[1]!=first[1])dy=5.0f*(((float *)v)[1]-first[1]);}
        category=wl3_ui_clone(donor,parent,"WL3ModOptionsTab",dy);if(!category)goto failed;root(&option.category,category);
        anim=category;b=wl3_ui_get(anim,"button");if(!b)goto failed;root(&option.tab,b);
        all_labels(category,"Mod Options");if(!bind_button(b,window,tab_method) || !bind_category(category,window))goto failed;
        highlight=wl3_ui_get(window,"gameHighlightSprite");
        if(highlight && go(highlight)==go(donor))root(&option.highlight,wl3_ui_component(go(category),"UnityEngine.UI","Image"));
        if(highlight && !target(option.highlight)) {void *images=wl3_ui_components(go(category),"UnityEngine.UI","Image");
            /* Highlight is the cloned Image with the source highlight's name. */
            char want[80],name[80];size_t j,n=images?OF(size_t,images,0x18):0;wl3_ui_utf8(wl3_ui_call(highlight,"get_name",0,NULL),want,sizeof(want));
            for(j=0;j<n && j<32;++j){void *image=OF(void *,images,0x20+j*8);wl3_ui_utf8(wl3_ui_call(image,"get_name",0,NULL),name,sizeof(name));if(!strcmp(want,name)){root(&option.highlight,image);break;}}
        }
        a[0]=&mode;a[1]=p;if(!wl3_ui_invoke_checked(wl3_ui_method(dict,"Add",2),dict,a,NULL))goto failed;dictionary_added=true;
        a[0]=p;if(!wl3_ui_invoke_checked(wl3_ui_method(list,"Add",1),list,a,NULL))goto failed;list_added=true;
        new_buttons=extended_array(target(old_buttons),selectable_class,b);new_animated=extended_array(target(old_animated),animated_class,anim);
        if(!new_buttons || !new_animated)goto failed;
        arrays_changed=true;
        if(!wl3_ui_store(window,"categoryButtons",target(new_buttons)) || !wl3_ui_store(window,"categoryAnimatedTextButtons",target(new_animated)))goto failed;
        wl3_ui_active(category,1);wl3_ui_active(b,1);all_labels(category,"Mod Options");
        a[0]=wl3_string_new("Mod Options");wl3_ui_call(category,"SetText",1,a); /* native BasicButtonWrapper BAA630, legacy or TMP */
        wl3_ui_call(category,"ResetCategorySelected",0,NULL);
        {void *labels=wl3_ui_components(go(category),"TMPro","TextMeshProUGUI");size_t k,n=labels?OF(size_t,labels,0x18):0;bool yes=true;float alpha=1.0f;
         for(k=0;k<n && k<16;++k){void *l=OF(void *,labels,0x20+k*8);wl3_ui_active(l,1);a[0]=&yes;wl3_ui_call(l,"set_enabled",1,a);a[0]=&alpha;wl3_ui_call(l,"set_alpha",1,a);}}
        wl3_log("mod_options: native tab highlight mapped=%d",target(option.highlight)!=NULL);
        wl3_ui_call(window,"RelinkCategoryButtons",0,NULL);
        wl3_log("mod_options: native Mod Options category created; Gameplay contains no mod entries");goto done;
failed:
        if(arrays_changed){wl3_ui_store(window,"categoryButtons",target(old_buttons));wl3_ui_store(window,"categoryAnimatedTextButtons",target(old_animated));}
        if(dictionary_added){a[0]=&mode;wl3_ui_call(dict,"Remove",1,a);}
        if(list_added){a[0]=p;wl3_ui_call(list,"Remove",1,a);}
        destroy(go(category));destroy(go(p));clear_option();wl3_log("mod_options: native category construction failed; cloned UI rolled back");
done:
        if(old_buttons)wl3_gc_free(old_buttons);if(old_animated)wl3_gc_free(old_animated);
        if(new_buttons)wl3_gc_free(new_buttons);if(new_animated)wl3_gc_free(new_animated);
    } __finally {cloning_source=NULL;constructing=false;}
    sync();
}
static void window_show_detour(void *self,const MethodInfo *m) {
    window_show_original(self,m);
    /* DoShow can run inside an animation event: Unity rejects DestroyImmediate there.
     * Build on the next ordinary UpdateCache tick instead (live smoke D Player.log). */
    if(wl3_feature_active(&mod_options_ui)){root(&pending_window,self);next_ui=0;}
}
static void panel_awake_detour(void *self,const MethodInfo *m) {
    /* Only our clone omits the vanilla preference factories. This also covers Awake during
     * Object.Instantiate, before the returned clone can be GC-rooted/tracked. */
    if(wl3_feature_active(&mod_options_ui) && (is_panel(self) || (cloning_source && self!=cloning_source)))return;
    panel_awake_original(self,m);
}
static void panel_refresh_detour(void *self,const MethodInfo *m) {if(wl3_feature_active(&mod_options_ui) && is_panel(self)){sync();return;}panel_refresh_original(self,m);}
static void *panel_title_detour(void *self,const MethodInfo *m) {return wl3_feature_active(&mod_options_ui) && is_panel(self)?wl3_string_new("Mod Options"):panel_title_original(self,m);}
static bool panel_select_detour(void *self,const MethodInfo *m) {
    void *e,*s;if(!wl3_feature_active(&mod_options_ui) || !is_panel(self))return panel_select_original(self,m);
    e=target(option.element[0]);s=wl3_ui_get(e,"selectable");if(!s)return false;wl3_ui_call(s,"Select",0,NULL);return true;
}
static void changed_detour(void *self,bool value,const MethodInfo *m) {
    int i;changed_original(self,value,m);if(!wl3_feature_active(&mod_options_ui) || syncing || constructing)return;
    for(i=0;i<WL3_MO_COUNT;++i)if(self==target(option.element[i])){
        if(!row_interactable(i) || !wl3_mo_write(i,value))wl3_log("mod_options: option %d change to %d refused (read-only, locked or unavailable)",i,value!=0);
        sync();return;}
}
static void next_detour(void *self,const MethodInfo *m) {
    int mode=-1;if(wl3_feature_active(&mod_options_ui) && target(option.window)==self && wl3_ui_read(self,"currentMode",&mode) && mode==4){show_tab(self,m);return;}next_original(self,m);
}
static void previous_detour(void *self,const MethodInfo *m) {
    int mode=-1;if(wl3_feature_active(&mod_options_ui) && target(option.window)==self && wl3_ui_read(self,"currentMode",&mode) && mode==0){show_tab(self,m);return;}previous_original(self,m);
}
static void reset_detour(void *self,const MethodInfo *m) {
    int mode=-1;if(wl3_feature_active(&mod_options_ui) && target(option.window)==self && wl3_ui_read(self,"currentMode",&mode) && mode==MOD_MODE) {
        /* t55 F5: guests change nothing; the host gets the native "restore defaults?" confirmation. */
        if(wl3_mo_guest()){sync();return;}
    }
    reset_original(self,m);
}
/* Native confirmation accepted. Mode 5 has no native case (t51_ui.c:600-704 switch 0..4/-1); apply the mod
 * defaults first, then the native tail refreshes the panel. */
static void confirm_detour(void *self,const MethodInfo *m) {
    int mode=-1;
    if(wl3_feature_active(&mod_options_ui) && target(option.window)==self && wl3_ui_read(self,"currentMode",&mode) && mode==MOD_MODE && !wl3_mo_guest()) {
        wl3_mo_restore_defaults();
        wl3_log("mod_options: Mod Options restored to defaults (Lone Wolf campaign state unchanged)");sync();
    }
    confirm_original(self,m);
}
static void populate_detour(void *self,void *pc,bool opening,const MethodInfo *m) {
    size_t i;
    populate_original(self,pc,opening,m);if(!wl3_feature_active(&mod_options_ui))return;
    for(i=0;i<WL3_COUNT(sheets);++i)if(target(sheets[i].window)==self)break;
    if(i==WL3_COUNT(sheets)) {
        for(i=0;i<WL3_COUNT(sheets);++i)if(!wl3_ui_alive(target(sheets[i].window)))break;if(i==WL3_COUNT(sheets))return;
        root(&sheets[i].button,NULL);root(&sheets[i].window,self);
    }
    sheets[i].bind_pending=true;next_ui=0; /* Create/retire sources outside the animation callback. */
}
void wl3_mo_ui_tick(void) {
    DWORD now=GetTickCount();size_t i;void *w,*b,*pc;bool show,enabled;void *a[1];
    if(!wl3_feature_active(&mod_options_ui) || (next_ui && (int)(now-next_ui)<0))return;next_ui=now+200;
    if(pending_window) {
        w=target(pending_window);if(wl3_ui_alive(w) && window_visible(w))add_tab(w);root(&pending_window,NULL);
    }
    sync();
    for(i=0;i<WL3_COUNT(sheets);++i)if(wl3_ui_alive(w=target(sheets[i].window))) {
        if(!window_visible(w)){sheets[i].shown=false;continue;}
        b=target(sheets[i].button);
        if(!wl3_ui_alive(b)) {
            void *source=wl3_ui_get(w,"removeFromPartyButton"),*parent=source?wl3_ui_call(tr(source),"get_parent",0,NULL):NULL;
            if(!source || !parent)continue;b=wl3_ui_clone(source,parent,"WL3FreeRespec",0);if(!b)continue;
            root(&sheets[i].button,b);all_labels(b,"Respec");
            if(!bind_button(b,w,respec_method)){destroy(go(b));root(&sheets[i].button,NULL);continue;}
        }
        pc=wl3_ui_get(w,"selectedCharacter");show=wl3_ui_alive(pc) && wl3_mo_can_respec(pc);
        if(show && (sheets[i].bind_pending || !sheets[i].shown)) {
            if(!bind_button(b,w,respec_method)){wl3_ui_active(b,0);sheets[i].shown=false;continue;}
            sheets[i].bind_pending=false;
        }
        sheets[i].shown=show;enabled=show;wl3_ui_active(b,show);a[0]=&enabled;wl3_ui_call(b,"set_interactable",1,a);
    }
}
static const MethodInfo *exact(const char *ns,const char *cls,const char *name,DWORD rva) {return wl3_ui_method_rva(wl3_class(ns,cls),name,rva);}
static int post(void) {
    const void *(*param)(const MethodInfo *,uint32_t)=(const void *(*)(const MethodInfo *,uint32_t))wl3_il2cpp_export("il2cpp_method_get_param");
    Il2CppClass *(*from_type)(const void *)=(Il2CppClass *(*)(const void *))wl3_il2cpp_export("il2cpp_class_from_type");
    const MethodInfo *donor;
    event_current_m=wl3_method(wl3_class("UnityEngine.EventSystems","EventSystem"),"get_current",0);
    window_active_m=exact("InXile.UI.WL3","Window","get_Active",0x9C91C0);
    create_m=exact("InXile.UI.WL3","OptionsCheckboxElement","CreateCheckbox",0xF3FB10);
    noop_m=exact("InXile.UI.WL3","OptionsGameplayPanel","OnDifficultSkillChecksChanged",0x7DEB80);
    title_class=wl3_class("","GUIDatabaseString");title_ctor_m=wl3_method(title_class,".ctor",1);
    action_class=param && from_type && create_m?from_type(param(create_m,2)):NULL;action_ctor_m=action_class?wl3_method(action_class,".ctor",2):NULL;
    unity_action_class=wl3_class("UnityEngine.Events","UnityAction");unity_action_ctor_m=unity_action_class?wl3_method(unity_action_class,".ctor",2):NULL;
    animation_action_class=wl3_class("System","Action");animation_action_ctor_m=animation_action_class?wl3_method(animation_action_class,".ctor",2):NULL;
    button_event_class=wl3_class("UnityEngine.UI","Button/ButtonClickedEvent");
    /* Nested metadata names vary; take Button.onClick's concrete return type through a temporary object-free field type. */
    if(!button_event_class) {
        const void *(*ret)(const MethodInfo *)=(const void *(*)(const MethodInfo *))wl3_il2cpp_export("il2cpp_method_get_return_type");
        const MethodInfo *get=wl3_method(wl3_class("UnityEngine.UI","Button"),"get_onClick",0);
        if(ret && from_type && get)button_event_class=from_type(ret(get));
    }
    button_event_ctor_m=button_event_class?wl3_method(button_event_class,".ctor",0):NULL;
    add_listener_m=wl3_method(wl3_class("UnityEngine.Events","UnityEvent"),"AddListener",1);
    int_class=wl3_class("System","Int32");selectable_class=wl3_class("UnityEngine.UI","Selectable");animated_class=wl3_class("InXile.UI.WL3","AnimatedTextButton");
    destroy_m=wl3_method(wl3_class("UnityEngine","Object"),"DestroyImmediate",1);
    scroll_m=exact("InXile.UI.WL3","OptionsBasePanel","InitScrollToOnSelects",0xF3DC80);
    relink_m=exact("InXile.UI.WL3","OptionsBasePanel","RelinkChildren",0xF3DDB0);
    set_mode_m=exact("InXile.UI.WL3","OptionsWindow","SetCurrentMode",0xB1F5C0);
    donor=exact("InXile.UI.WL3","OptionsWindow","ShowGamePanel",0xB1FA90);
    if(!donor || !create_m || !noop_m || !title_ctor_m || !action_ctor_m || !unity_action_ctor_m || !animation_action_ctor_m || !button_event_ctor_m || !add_listener_m ||
       !int_class || !selectable_class || !animated_class || !destroy_m || !scroll_m || !relink_m || !set_mode_m || !event_current_m || !window_active_m)return 0;
    if(wl3_method_pointer(action_ctor_m)!=wl3_rva(0x8E5320) || wl3_method_pointer(unity_action_ctor_m)!=wl3_rva(0x8E5320) || wl3_method_pointer(animation_action_ctor_m)!=wl3_rva(0x8E5320) || memcmp(wl3_rva(0x7DEB80),"\xC2\x00\x00",3))return 0;
    memcpy(tab_method,donor,sizeof(tab_method));OF(void *,tab_method,0)=(void *)show_tab;
    donor=wl3_method(wl3_class("InXile.UI.WL3","CharacterInfoWindow"),"OnDerivedStatsClicked",0);if(!donor)return 0;
    memcpy(respec_method,donor,sizeof(respec_method));OF(void *,respec_method,0)=(void *)respec_click;
    return 1;
}

/* Generated by hookgen; one alias at every target. Full guards in agents/t51-mod-options/hooks.txt. */
static const unsigned char panel_awake_expected[]={0x40,0x53,0x55,0x41,0x54,0x48,0x81,0xEC,0x80,0,0,0,0x80,0x3D,0xB2,0x06,0xCA,0x02,0,0x48,0x8B,0xE9,0x75,0x12};
static const unsigned char window_show_expected[] = {0x48,0x89,0x5c,0x24,0x08,0x48,0x89,0x74,0x24,0x10,0x57,0x48,0x83,0xec,0x20,0x33,0xd2,0x48,0x8b,0xd9,0xe8,0xd7,0xa4,0xea};
static const unsigned char window_show_mask[] = {1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1};

static const unsigned char panel_refresh_expected[] = {0x40,0x53,0x57,0x48,0x83,0xec,0x28,0x80,0x3d,0xe8,0xd9,0xc9,0x02,0x00,0x48,0x8b,0xd9,0x75,0x12,0x8b,0x0d,0x4b,0x5c,0x5b};
static const unsigned char panel_refresh_mask[] = {1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1};

static const unsigned char panel_title_expected[] = {0x48,0x83,0xec,0x28,0x80,0x3d,0x39,0xec,0xc9,0x02,0x00,0x75,0x12,0x8b,0x0d,0x71,0x6a,0x5b,0x02,0xe8,0x58,0xc5,0x3a,0xff};
static const unsigned char panel_title_mask[] = {1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1};
static const wl3_fixup panel_title_fixups[] = {
    {6, 11, WL3_RIP32},
};

static const unsigned char panel_select_expected[] = {0x40,0x53,0x48,0x83,0xec,0x20,0x80,0x3d,0x38,0xd0,0xc9,0x02,0x00,0x48,0x8b,0xd9,0x75,0x12,0x8b,0x0d,0xa0,0x52,0x5b,0x02};
static const unsigned char panel_select_mask[] = {1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1};

static const unsigned char changed_expected[] = {0x48,0x83,0xec,0x28,0x48,0x8b,0x49,0x50,0x48,0x85,0xc9,0x74,0x0f,0x0f,0xb6,0xd2,0x45,0x33,0xc0,0x48,0x83,0xc4,0x28,0xe9};
static const unsigned char changed_mask[] = {1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1};

static const unsigned char next_expected[] = {0x48,0x89,0x5c,0x24,0x08,0x48,0x89,0x6c,0x24,0x10,0x48,0x89,0x74,0x24,0x18,0x57,0x48,0x83,0xec,0x20,0x8b,0xb9,0xd4,0x01};
static const unsigned char next_mask[] = {1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1};

static const unsigned char previous_expected[] = {0x48,0x89,0x5c,0x24,0x08,0x48,0x89,0x74,0x24,0x10,0x57,0x48,0x83,0xec,0x20,0x8b,0x99,0xd4,0x01,0x00,0x00,0x48,0x8b,0xf9};
static const unsigned char previous_mask[] = {1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1};

static const unsigned char reset_expected[] = {0x48,0x89,0x5c,0x24,0x08,0x48,0x89,0x6c,0x24,0x10,0x48,0x89,0x74,0x24,0x18,0x48,0x89,0x7c,0x24,0x20,0x41,0x54,0x41,0x56,0x41,0x57,0x48,0x83,0xec,0x50,0x80,0x3d,0x24,0x29,0x0c,0x03,0x00,0x48,0x8b,0xf9,0x75,0x12,0x8b,0x0d,0x44,0xe4,0x9d,0x02};
static const unsigned char reset_mask[] = {1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1};

/* mod/tools/hookgen.py 0xB1E130 --min 5 --expect 24; one method at this RVA. */
static const unsigned char confirm_expected[]={0x48,0x89,0x5c,0x24,0x10,0x57,0x48,0x83,0xec,0x30,0x80,0x3d,0xe9,0x30,0x0c,0x03,0x00,0x48,0x8b,0xd9,0x75,0x12,0x8b,0x0d};

static const unsigned char populate_expected[] = {0x48,0x89,0x5c,0x24,0x08,0x48,0x89,0x6c,0x24,0x10,0x48,0x89,0x74,0x24,0x18,0x57,0x48,0x83,0xec,0x30,0x80,0x3d,0xff,0x8f};
static const unsigned char populate_mask[] = {1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1};

static const wl3_hook hooks[]={
{
    {"InXile.UI.WL3.OptionsGameplayPanel$$Awake (mod clone only)",0xF43100,panel_awake_expected,NULL,sizeof(panel_awake_expected),NULL,0},
    5,(void *)panel_awake_detour,&panel_awake_original},
{
    {"InXile.UI.WL3.OptionsWindow$$DoShow", 0xB1CE50, window_show_expected, window_show_mask, sizeof(window_show_expected), NULL, 0},
    5, (void *)window_show_detour, &window_show_original},
{
    {"InXile.UI.WL3.OptionsGameplayPanel$$Refresh", 0xF45DD0, panel_refresh_expected, panel_refresh_mask, sizeof(panel_refresh_expected), NULL, 0},
    7, (void *)panel_refresh_detour, &panel_refresh_original},
{
    {"InXile.UI.WL3.OptionsGameplayPanel$$GetTitleString", 0xF44B80, panel_title_expected, panel_title_mask, sizeof(panel_title_expected), panel_title_fixups, WL3_COUNT(panel_title_fixups)},
    11, (void *)panel_title_detour, &panel_title_original},
{
    {"InXile.UI.WL3.OptionsGameplayPanel$$TrySelectFirstObject", 0xF467A0, panel_select_expected, panel_select_mask, sizeof(panel_select_expected), NULL, 0},
    6, (void *)panel_select_detour, &panel_select_original},
{
    {"InXile.UI.WL3.OptionsCheckboxElement$$OnValueChanged", 0xF3FF50, changed_expected, changed_mask, sizeof(changed_expected), NULL, 0},
    8, (void *)changed_detour, &changed_original},
{
    {"InXile.UI.WL3.OptionsWindow$$GoToNextPanel", 0xB1CF50, next_expected, next_mask, sizeof(next_expected), NULL, 0},
    5, (void *)next_detour, &next_original},
{
    {"InXile.UI.WL3.OptionsWindow$$GoToPreviousPanel", 0xB1D020, previous_expected, previous_mask, sizeof(previous_expected), NULL, 0},
    5, (void *)previous_detour, &previous_original},
{
    {"InXile.UI.WL3.OptionsWindow$$OnResetToDefaultClicked", 0xB1E8E0, reset_expected, reset_mask, sizeof(reset_expected), NULL, 0},
    5, (void *)reset_detour, &reset_original},
{
    {"InXile.UI.WL3.CharacterInfoWindow$$PopulateData", 0xA3F5C0, populate_expected, populate_mask, sizeof(populate_expected), NULL, 0},
    5, (void *)populate_detour, &populate_original},
{
    {"InXile.UI.WL3.OptionsWindow$$OnConfirmResetToDefault", 0xB1E130, confirm_expected, NULL, sizeof(confirm_expected), NULL, 0},
    5, (void *)confirm_detour, &confirm_original}
};
static const wl3_offset_check offsets[]={
 {"InXile.UI.WL3","OptionsWindow","currentMode",0x1D4},{"InXile.UI.WL3","OptionsWindow","categoryButtons",0x1A8},
 {"InXile.UI.WL3","OptionsWindow","categoryAnimatedTextButtons",0x1B0},{"InXile.UI.WL3","OptionsWindow","optionsPanelList",0x1D8},
 {"InXile.UI.WL3","OptionsWindow","optionsPanelDictionary",0x1E0},{"InXile.UI.WL3","OptionsGameplayPanel","languageDropdown",0x80},
 {"InXile.UI.WL3","BaseOptionsElement","selectable",0x38},{"InXile.UI.Extensions","StringDBTextSource","text",0x20},
 {"InXile.UI.WL3","AnimatedTextButton","clickAnimationCompleteCallback",0x48}
 ,{"InXile.UI.WL3","BasicButtonWrapper","button",0x18}
 ,{"InXile.UI.WL3","TextMeshProStyleApplier","cachedTextSource",0x30}
 ,{"InXile.UI.WL3","OptionsBasePanel","editorContainer",0x18},{"InXile.UI.WL3","OptionsBasePanel","display",0x50}
 ,{"InXile.UI.WL3","OptionsGameplayPanel","generalOptionsContainer",0x60}
 ,{"OptionsTooltip","TooltipDisplay","textDisplay",0x18},{"OptionsTooltip","TooltipDisplay","canvasGroup",0x20},{"OptionsTooltip","TooltipDisplay","needShow",0x28}
};
static const char *const deps[]={"mod_options","mod_options_gameplay"};
static wl3_feature mod_options_ui={"mod_options_ui",0,NULL,0,hooks,WL3_COUNT(hooks),offsets,WL3_COUNT(offsets),post,deps,WL3_COUNT(deps),0,0};
WL3_REGISTER(mod_options_ui);

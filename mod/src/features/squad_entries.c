/* squad_entries (t58-squad-screen): the squad screen's character entries stay clickable after the screen was closed
 * while another window covered it. Vanilla defect, local UI only, active for every player count (no wire, no save,
 * not in the protocol fingerprint).
 *
 * Evidence (re/out/t58_pmw1.c, t58_win1.c, t58_select.c, t08-ownership_h2_party_layout.c):
 *  - PartyManagementWindow.OnWindowObscured 0xB33370 calls SetEntriesEnabled(false) 0xB34180 (Selectable.interactable
 *    = false on every active entry); OnMadeTopWindow 0xB32A70 calls SetEntriesEnabled(true). These are its only callers.
 *  - A trade that completes while the HQ retrain confirmation (RetrainConfirmationWindow) covers the screen hides it
 *    anyway (PartyMemberTrade.OnCharacterSwapComplete 0x2B8E6D0 / DoSwapCharacters client branch: Hide when
 *    activeInHierarchy). OnDisable returns the disabled entries to the pool (ReleaseAllObjects).
 *  - The next opening registers the window first (Window.DoShow -> WindowStack.RegisterWindow -> OnMadeTopWindow, with
 *    no entries yet) and only then populates it. GetOrCreateObject 0xB30880 hands out pooled entries and copies the
 *    first active entry's interactable state to the others, so every entry stays non-clickable.
 *  - A click then still opens the right-click menu (PartyManagementEntry.OnPointerClick ignores interactable) but no
 *    longer selects the entry, and Remove/Move/Retrain act on lastEntrySelected: PopulateData's automatic first entry.
 *    Live (t58 fix run): "Remove" on Lucia removed Selene.
 * Fix: after GetOrCreateObject, an entry handed out while the window is the top window is made interactable, which is
 * what OnMadeTopWindow would have done had the entries existed. While the window is covered, the native state stays. */
#include "../core/framework.h"
#include "../core/il2cpp.h"
#include <stdbool.h>
#define OF(type,obj,off) (*(type *)((unsigned char *)(obj)+(off)))
static wl3_feature squad_entries;
static void *(*create_original)(void *,const MethodInfo *);
static const MethodInfo *top_m,*get_m,*set_m;
static unsigned fixed_count;
static DWORD last_log;
static void *create_detour(void *self,const MethodInfo *m) {
    void *entry=create_original(self,m),*selectable;bool yes=true;
    if(!entry || !self || !wl3_feature_active(&squad_entries))return entry;
    selectable=OF(void *,entry,0x30);
    if(!selectable || !((bool (*)(void *,const MethodInfo *))wl3_method_pointer(top_m))(self,top_m))return entry;
    if(((bool (*)(void *,const MethodInfo *))wl3_method_pointer(get_m))(selectable,get_m))return entry;
    ((void (*)(void *,bool,const MethodInfo *))wl3_method_pointer(set_m))(selectable,yes,set_m);
    ++fixed_count;
    if(GetTickCount()-last_log>5000) {
        last_log=GetTickCount();
        wl3_log("squad_entries: re-enabled squad-screen entries left unclickable by a close under another window (total %u)",fixed_count);
    }
    return entry;
}
static int post(void) {
    Il2CppClass *window=wl3_class("InXile.UI.WL3","Window"),*selectable=wl3_class("UnityEngine.UI","Selectable");
    top_m=wl3_method(window,"IsTopMenu",0);get_m=wl3_method(selectable,"get_interactable",0);set_m=wl3_method(selectable,"set_interactable",1);
    return top_m && get_m && set_m && wl3_method_pointer(top_m) && wl3_method_pointer(get_m) && wl3_method_pointer(set_m);
}
/* push rbx; push rsi; sub rsp,28h = 7 stolen bytes, no relative operand; then the IL2CPP metadata-init guard. */
static const unsigned char create_bytes[]={0x40,0x53,0x56,0x48,0x83,0xec,0x28,0x80,0x3d,0x7e,0x0a,0x0b,0x03,0x00,0x48,0x8b,0xf1,0x75,0x12,0x8b,0x0d,0x67,0x49,0x9d,0x02,0xe8,0x52,0x08,0x7c,0xff};
static const wl3_hook hooks[]={
    {{"PartyManagementWindow.GetOrCreateObject (squad_entries)",0xB30880,create_bytes,NULL,sizeof(create_bytes),NULL,0},7,(void *)create_detour,&create_original}
};
static const wl3_offset_check offsets[]={{"InXile.UI.WL3","PartyManagementEntry","selectable",0x30}};
static wl3_feature squad_entries={"squad_entries",0,NULL,0,hooks,WL3_COUNT(hooks),offsets,WL3_COUNT(offsets),post,NULL,0,0,0};
WL3_REGISTER(squad_entries);

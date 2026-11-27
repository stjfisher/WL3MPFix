/* t48b-save-dedupe: vanilla InteractableModifierData xml ctor (RVA C027F0)
 * stores its entire input as customXml (+18). ToXml (C02630, also inlined in
 * InteractableData.ToXml C01960) prepends mod/perceived to customXml, growing
 * unvisited levels once per load/save. XmlParser.ParseInt D53320 / ParseBool
 * D52E20 read the FIRST occurrence. Subclasses read locked/trapped/powered/
 * alarmed from customXml; base LoadModifierData C65230 copies perceived.
 * Evidence: re/out/t48_moddata2.c, t48_moddata.c, t48_xmlparser.c.
 * After vanilla parses type/perceived, retain only the subclass text, exactly
 * like the live-modifier ctor C02720. Vanilla ToXml then writes ONE header.
 * Flags 0: SP/2P/3P, no protocol/fingerprint or save schema change.
 */
#include <stdint.h>
#include <stddef.h>
#include <string.h>

static int sd_match(const uint16_t *s,size_t n,size_t at,const char *text) {
    size_t i,len=strlen(text);
    if(at>n || len>n-at)return 0;
    for(i=0;i<len;++i)if(s[at+i]!=(unsigned char)text[i])return 0;
    return 1;
}
static int sd_bool(const uint16_t *s,size_t n,size_t *at,const char *tag) {
    char open[32],close[32];size_t len=strlen(tag),p=*at;
    if(len>25)return 0;
    open[0]='<';memcpy(open+1,tag,len);memcpy(open+1+len,">",2);
    close[0]='<';close[1]='/';memcpy(close+2,tag,len);memcpy(close+2+len,">",2);
    if(!sd_match(s,n,p,open))return 0;
    p+=len+2;
    if(sd_match(s,n,p,"True"))p+=4;
    else if(sd_match(s,n,p,"False"))p+=5;
    else return 0;
    if(!sd_match(s,n,p,close))return 0;
    *at=p+len+3;return 1;
}

/* Returns the removable UTF-16 prefix length, or zero to leave unchanged.
 * Strictly recognizes vanilla's numeric header (types 1..14), identical repeat
 * groups, and the audited subclass tails. Unknown/legacy/malformed text stays
 * untouched. No input writes, allocations, dependence on NUL termination, or
 * locale-sensitive text matching. All offsets remain within the supplied length.
 */
size_t wl3_save_dedupe_prefix(const uint16_t *s,size_t n,int type,int perceived) {
    static const char *const tags[]={"locked","trapped","powered","alarmed"};
    size_t p=5,first,head,i;int value=0,digits=0;unsigned seen=0;
    if(!s || !sd_match(s,n,0,"<mod>"))return 0;
    while(p<n && s[p]>='0' && s[p]<='9') {
        if(++digits>2)return 0;
        value=value*10+s[p++]-'0';
    }
    if(!digits || value<1 || value>14 || value!=type || !sd_match(s,n,p,"</mod>"))return 0;
    p+=6;
    if(sd_match(s,n,p,"<perceived>")) {
        int actual=sd_match(s,n,p,"<perceived>True</perceived>");
        if(actual!=!!perceived || !sd_bool(s,n,&p,"perceived"))return 0;
    } else if(perceived)return 0;
    first=p;
    while(sd_match(s,n,p,"<mod>")) {
        if(first>n-p || memcmp(s,s+p,first*sizeof(*s)))return 0;
        p+=first;
    }
    head=p;
    while(p<n) {
        for(i=0;i<sizeof(tags)/sizeof(tags[0]);++i) {
            size_t next=p;
            if(!(seen&(1u<<i)) && sd_bool(s,n,&next,tags[i])) {
                seen|=1u<<i;p=next;break;
            }
        }
        if(i==sizeof(tags)/sizeof(tags[0]))return 0;
    }
    return head;
}

#ifndef WL3_SAVE_DEDUPE_LOGIC_ONLY
#include "../core/framework.h"
#include "../core/il2cpp.h"

typedef void (*sd_ctor_fn)(void *,Il2CppString *,const MethodInfo *);
static sd_ctor_fn ctor_original;
static wl3_feature save_dedupe;
static Il2CppString *(*string_new_utf16)(const uint16_t *,int32_t);
static const uint16_t *(*string_chars)(Il2CppString *);
static int32_t (*string_length)(Il2CppString *);
static volatile LONG warning_count;

static void sd_warn(const char *why) {
    LONG count;
    do {count=InterlockedCompareExchange(&warning_count,0,0);if(count>=8)return;}
    while(InterlockedCompareExchange(&warning_count,count+1,count)!=count);
    wl3_log("save_dedupe: record unchanged (%s)%s",why,count==7?"; further warnings suppressed":"");
}
static void ctor_detour(void *self,Il2CppString *xml,const MethodInfo *method) {
    Il2CppString *old,*replacement;const uint16_t *chars;int32_t length;size_t prefix;
    ctor_original(self,xml,method);
    if(!wl3_feature_active(&save_dedupe) || !self)return;
    old=*(Il2CppString **)((char *)self+0x18);
    if(!old){sd_warn("null customXml");return;}
    length=string_length(old);chars=string_chars(old);
    if(length<0 || !chars){sd_warn("invalid string");return;}
    prefix=wl3_save_dedupe_prefix(chars,(size_t)length,*(int *)((char *)self+0x10),
                                *(unsigned char *)((char *)self+0x14));
    if(!prefix){sd_warn("unexpected header or subclass format");return;}
    replacement=string_new_utf16(chars+prefix,length-(int32_t)prefix);
    if(!replacement){sd_warn("string allocation failed");return;}
    if(!wl3_store_reference((Il2CppObject *)self,(void **)((char *)self+0x18),replacement))
        sd_warn("write barrier unavailable");
}
static int post(void) {
    string_new_utf16=(Il2CppString *(*)(const uint16_t *,int32_t))wl3_il2cpp_export("il2cpp_string_new_utf16");
    string_chars=(const uint16_t *(*)(Il2CppString *))wl3_il2cpp_export("il2cpp_string_chars");
    string_length=(int32_t (*)(Il2CppString *))wl3_il2cpp_export("il2cpp_string_length");
    if(!string_new_utf16 || !string_chars || !string_length || !wl3_il2cpp_export("il2cpp_gc_wbarrier_set_field"))return 0;
    wl3_log("save_dedupe ready: vanilla modifier headers normalized on load (all player counts)");return 1;
}
/* Independently verified against re/GameAssembly.dll, 2026-10-14:
 * C027F0 mov [rsp+8],rbx (5); push rdi (1); sub rsp,20h (4);
 * C027FA cmp byte [rip+2FDF3CBh],0. Only the first 6 bytes are stolen;
 * the full supplied exact 16-byte signature is guarded. No relocated operands.
 */
static const unsigned char ctor_bytes[]={0x48,0x89,0x5c,0x24,0x08,0x57,0x48,0x83,
    0xec,0x20,0x80,0x3d,0xcb,0xf3,0xfd,0x02};
static const wl3_hook hooks[]={
    {{"InteractableModifierData..ctor(string)",0xC027F0,ctor_bytes,NULL,sizeof(ctor_bytes),NULL,0},
      6,(void *)ctor_detour,&ctor_original}
};
static const wl3_offset_check offsets[]={
    {"InXile.SaveLoad.SaveDatas","InteractableModifierData","type",0x10},
    {"InXile.SaveLoad.SaveDatas","InteractableModifierData","perceived",0x14},
    {"InXile.SaveLoad.SaveDatas","InteractableModifierData","customXml",0x18}
};
static wl3_feature save_dedupe={"save_dedupe",0,NULL,0,hooks,WL3_COUNT(hooks),
    offsets,WL3_COUNT(offsets),post,NULL,0,0,0};
WL3_REGISTER(save_dedupe);
#endif

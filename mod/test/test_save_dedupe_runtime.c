/* Exercise the actual detour around a controlled vanilla constructor, including
 * ordering, parsed-field preservation, write-barrier use, fail-closed records,
 * inactive feature and bounded diagnostics. No native game code is executed. */
#include "../src/features/save_dedupe.c"
#include <stdio.h>
#include <stdarg.h>
typedef struct {int length;uint16_t text[4096];} test_string;
typedef struct {void *klass,*monitor;int type;unsigned char perceived,pad[3];Il2CppString *custom;} test_record;
_Static_assert(offsetof(test_record,custom)==0x18,"record layout");
static test_string input,output;
static int active=1,alloc_fail,store_fail,calls,stores,logs,errors;
static int parsed_type=8,parsed_perceived=1;
#define CHECK(x) do {if(!(x)){printf("FAIL save_dedupe_runtime line %d: %s\n",__LINE__,#x);++errors;}}while(0)
int wl3_feature_active(const wl3_feature *f){CHECK(f==&save_dedupe);return active;}
void wl3_log(const char *fmt,...){(void)fmt;++logs;}
FARPROC wl3_il2cpp_export(const char *name){(void)name;return NULL;}
int wl3_store_reference(Il2CppObject *owner,void **slot,void *value) {
    CHECK(slot==(void **)((char *)owner+0x18));++stores;
    if(store_fail)return 0;
    *slot=value;return 1;
}
static int32_t length_of(Il2CppString *s){return ((test_string *)s)->length;}
static const uint16_t *chars_of(Il2CppString *s){return ((test_string *)s)->text;}
static Il2CppString *make_string(const uint16_t *s,int32_t n) {
    CHECK(calls>0);CHECK(n>=0 && n<4096);
    if(alloc_fail)return NULL;
    output.length=n;memcpy(output.text,s,(size_t)n*sizeof(*s));return (Il2CppString *)&output;
}
static void original(void *self,Il2CppString *xml,const MethodInfo *m) {
    test_record *r=self;(void)m;++calls;
    r->type=parsed_type;r->perceived=(unsigned char)parsed_perceived;r->custom=xml;
}
static void load_input(const char *s){size_t i,n=strlen(s);input.length=(int)n;for(i=0;i<n;++i)input.text[i]=(unsigned char)s[i];}
static int equals(test_string *s,const char *text) {
    size_t i,n=strlen(text);if(s->length!=(int)n)return 0;
    for(i=0;i<n;++i)if(s->text[i]!=(unsigned char)text[i])return 0;
    return 1;
}
int main(void) {
    test_record r={0};int k;
    const char *grown="<mod>8</mod><perceived>True</perceived><mod>8</mod><perceived>True</perceived><locked>False</locked>";
    ctor_original=original;string_length=length_of;string_chars=chars_of;string_new_utf16=make_string;
    load_input(grown);ctor_detour(&r,(Il2CppString *)&input,NULL);
    CHECK(calls==1 && stores==1 && logs==0);CHECK(r.type==8 && r.perceived==1);
    CHECK(r.custom==(Il2CppString *)&output);CHECK(equals(&output,"<locked>False</locked>"));CHECK(equals(&input,grown));
    active=0;ctor_detour(&r,(Il2CppString *)&input,NULL);
    CHECK(calls==2 && stores==1 && logs==0 && r.custom==(Il2CppString *)&input);active=1;
    alloc_fail=1;ctor_detour(&r,(Il2CppString *)&input,NULL);
    CHECK(stores==1 && logs==1 && r.custom==(Il2CppString *)&input);alloc_fail=0;
    store_fail=1;ctor_detour(&r,(Il2CppString *)&input,NULL);
    CHECK(stores==2 && logs==2 && r.custom==(Il2CppString *)&input);store_fail=0;
    parsed_type=6;parsed_perceived=0;load_input("<mod>6</mod>");ctor_detour(&r,(Il2CppString *)&input,NULL);
    CHECK(output.length==0 && r.type==6 && r.perceived==0 && r.custom==(Il2CppString *)&output);
    warning_count=0;logs=0;load_input("<mod>6</mod><unknown>state</unknown>");
    for(k=0;k<40;++k){ctor_detour(&r,(Il2CppString *)&input,NULL);CHECK(r.custom==(Il2CppString *)&input);}
    CHECK(logs==8 && warning_count==8);
    CHECK(save_dedupe.flags==0 && hooks[0].site.rva==0xC027F0 && hooks[0].site.length==16 && hooks[0].stolen==6);
    printf("save_dedupe_runtime: %s (original-first, fields unchanged, GC store, allocation/store/format failure, 8-warning cap)\n",errors?"FAIL":"PASS");
    return errors?1:0;
}

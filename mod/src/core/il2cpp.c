#include "il2cpp.h"
#include <string.h>
static HMODULE module;
void wl3_il2cpp_bind(HMODULE m) {module=m;}
FARPROC wl3_il2cpp_export(const char *name) {
    FARPROC p=module?GetProcAddress(module,name):NULL;
    if(!p) wl3_log("IL2CPP export unavailable: %s",name);
    return p;
}
void *wl3_rva(DWORD rva) {
    if(!module) return NULL;
    unsigned char *b=(unsigned char *)module;
    IMAGE_NT_HEADERS64 *nt=(IMAGE_NT_HEADERS64 *)(b+((IMAGE_DOS_HEADER *)b)->e_lfanew);
    return rva<nt->OptionalHeader.SizeOfImage?b+rva:NULL;
}
DWORD wl3_rva_of(const void *address) {
    if(!module || (const unsigned char *)address<(const unsigned char *)module) return 0;
    unsigned char *b=(unsigned char *)module;
    IMAGE_NT_HEADERS64 *nt=(IMAGE_NT_HEADERS64 *)(b+((IMAGE_DOS_HEADER *)b)->e_lfanew);
    uintptr_t delta=(uintptr_t)address-(uintptr_t)b;
    return delta<nt->OptionalHeader.SizeOfImage?(DWORD)delta:0;
}
/* Local resolutions avoid partially initialized shared caches; GetProcAddress is thread-safe. */
#define API(ret,name,args) typedef ret (*name##_fn) args; name##_fn name=(name##_fn)wl3_il2cpp_export("il2cpp_" #name)
Il2CppThread *wl3_thread_attach(void) {
    API(void *,domain_get,(void)); API(Il2CppThread *,thread_current,(void)); API(Il2CppThread *,thread_attach,(void *));
    if(!domain_get||!thread_current||!thread_attach) return NULL;
    Il2CppThread *t=thread_current();if(t) return t;
    void *d=domain_get();return d?thread_attach(d):NULL;
}
void wl3_thread_detach(Il2CppThread *t) {API(void,thread_detach,(Il2CppThread *));if(t&&thread_detach)thread_detach(t);}
Il2CppClass *wl3_class(const char *ns,const char *name) {
    API(void *,domain_get,(void));API(const void **,domain_get_assemblies,(void *,size_t *));
    API(const void *,assembly_get_image,(const void *));API(Il2CppClass *,class_from_name,(const void *,const char *,const char *));
    API(Il2CppClass *,class_get_nested_types,(Il2CppClass *,void **));API(const char *,class_get_name,(Il2CppClass *));
    if(!domain_get||!domain_get_assemblies||!assembly_get_image||!class_from_name||!class_get_nested_types||!class_get_name) return NULL;
    char path[512]; if(strcpy_s(path,sizeof(path),name)) return NULL;
    char *part=path,*next=strpbrk(part,"./");if(next)*next++=0;
    void *domain=domain_get();if(!domain) return NULL;
    size_t n=0;const void **as=domain_get_assemblies(domain,&n);Il2CppClass *c=NULL;
    for(size_t i=0;i<n&&!c;i++) c=class_from_name(assembly_get_image(as[i]),ns,part);
    while(c&&next) {
        part=next;next=strpbrk(part,"./");if(next)*next++=0;
        void *it=NULL;Il2CppClass *child;Il2CppClass *found=NULL;
        while((child=class_get_nested_types(c,&it))!=NULL) if(!strcmp(class_get_name(child),part)) {found=child;break;}
        c=found;
    }
    if(!c) wl3_log("IL2CPP class not found: %s.%s",ns,name);
    return c;
}
const MethodInfo *wl3_method_quiet(Il2CppClass *c,const char *name,int argc) {
    API(const MethodInfo *,class_get_methods,(Il2CppClass *,void **));API(const char *,method_get_name,(const MethodInfo *));
    API(uint32_t,method_get_param_count,(const MethodInfo *));
    if(!c||!class_get_methods||!method_get_name||!method_get_param_count) return NULL;
    const MethodInfo *m,*found=NULL;void *it=NULL;
    while((m=class_get_methods(c,&it))!=NULL) if(!strcmp(method_get_name(m),name)&&(argc<0||(int)method_get_param_count(m)==argc)) {
        if(found) {wl3_log("IL2CPP ambiguous method %s/%d; use full signature or metadata usage",name,argc);return NULL;} found=m;
    }
    return found;
}
const MethodInfo *wl3_method(Il2CppClass *c,const char *name,int argc) {
    const MethodInfo *m=wl3_method_quiet(c,name,argc);
    if(!m)wl3_log("IL2CPP method not found: %s/%d",name,argc);
    return m;
}
void *wl3_method_pointer(const MethodInfo *m) {void *p=NULL;if(m)memcpy(&p,m,sizeof(p));return p;} /* dump/il2cpp.h:116 */
size_t wl3_method_count(Il2CppClass *c) {API(const MethodInfo *,class_get_methods,(Il2CppClass *,void **));size_t n=0;void *it=NULL;if(c&&class_get_methods)while(class_get_methods(c,&it))++n;return n;}
static FieldInfo *field(Il2CppClass *c,const char *name) {
    API(FieldInfo *,class_get_field_from_name,(Il2CppClass *,const char *));
    FieldInfo *f=c&&class_get_field_from_name?class_get_field_from_name(c,name):NULL;
    if(!f)wl3_log("IL2CPP field not found: %s",name);return f;
}
ptrdiff_t wl3_field_offset(Il2CppClass *c,const char *name) {API(size_t,field_get_offset,(FieldInfo *));FieldInfo *f=field(c,name);return f&&field_get_offset?(ptrdiff_t)field_get_offset(f):-1;}
int wl3_list_field_layout_ok(Il2CppClass *owner,const char *name) {
    API(const void *,field_get_type,(FieldInfo *));API(Il2CppClass *,class_from_type,(const void *));
    FieldInfo *f=field(owner,name);
    Il2CppClass *list=f&&field_get_type&&class_from_type?class_from_type(field_get_type(f)):NULL;
    return list&&wl3_field_offset(list,"_items")==0x10&&wl3_field_offset(list,"_size")==0x18;
}
static int init_class(Il2CppClass *c) {API(void,runtime_class_init,(Il2CppClass *));if(!c||!runtime_class_init)return 0;runtime_class_init(c);return 1;}
FieldInfo *wl3_static_field(Il2CppClass *c,const char *name) {return field(c,name);}
int wl3_static_read(Il2CppClass *c,FieldInfo *f,void *out) {API(void,field_static_get_value,(FieldInfo *,void *));if(!f||!out||!field_static_get_value||!init_class(c))return 0;field_static_get_value(f,out);return 1;}
int wl3_static_get(Il2CppClass *c,const char *name,void *out) {return wl3_static_read(c,field(c,name),out);}
int wl3_static_set(Il2CppClass *c,const char *name,void *v) {API(void,field_static_set_value,(FieldInfo *,void *));FieldInfo *f=field(c,name);if(!f||!v||!field_static_set_value||!init_class(c))return 0;field_static_set_value(f,v);return 1;}
Il2CppObject *wl3_object_new(Il2CppClass *c) {API(Il2CppObject *,object_new,(Il2CppClass *));return c&&object_new?object_new(c):NULL;}
Il2CppString *wl3_string_new(const char *s) {API(Il2CppString *,string_new,(const char *));return s&&string_new?string_new(s):NULL;}
Il2CppArray *wl3_array_new(Il2CppClass *c,size_t n) {API(Il2CppArray *,array_new,(Il2CppClass *,size_t));return c&&array_new?array_new(c,n):NULL;}
int wl3_check_offsets(const wl3_offset_check *checks,size_t n) {
    int ok=1;
    for(size_t i=0;i<n;i++) {const wl3_offset_check *c=checks+i;ptrdiff_t got=wl3_field_offset(wl3_class(c->namespaze,c->klass),c->field);
        int pass=got>=0&&(size_t)got==c->expected;
        wl3_log("offset %s.%s expected=0x%zX actual=0x%zX %s",c->klass,c->field,c->expected,(size_t)got,pass?"PASS":"FAIL");if(!pass)ok=0;
    }return ok;
}
int wl3_store_reference(Il2CppObject *owner,void **slot,void *value) {API(void,gc_wbarrier_set_field,(Il2CppObject *,void **,void *));if(!owner||!slot||!gc_wbarrier_set_field)return 0;gc_wbarrier_set_field(owner,slot,value);return 1;}
uint32_t wl3_gc_handle(Il2CppObject *o,int pinned) {API(uint32_t,gchandle_new,(Il2CppObject *,unsigned char));return o&&gchandle_new?gchandle_new(o,(unsigned char)(pinned!=0)):0;}
Il2CppObject *wl3_gc_target(uint32_t h) {API(Il2CppObject *,gchandle_get_target,(uint32_t));return gchandle_get_target?gchandle_get_target(h):NULL;}
void wl3_gc_free(uint32_t h) {API(void,gchandle_free,(uint32_t));if(h&&gchandle_free)gchandle_free(h);}

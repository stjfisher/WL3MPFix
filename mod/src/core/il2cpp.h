#pragma once
#include "framework.h"
typedef struct Il2CppClass Il2CppClass;
typedef struct MethodInfo MethodInfo;
typedef struct FieldInfo FieldInfo;
typedef struct Il2CppObject Il2CppObject;
typedef struct Il2CppString Il2CppString;
typedef struct Il2CppArray Il2CppArray;
typedef struct Il2CppThread Il2CppThread;
void wl3_il2cpp_bind(HMODULE module);
FARPROC wl3_il2cpp_export(const char *name);
void *wl3_rva(DWORD rva);
DWORD wl3_rva_of(const void *address); /* 0 outside the GameAssembly image */
Il2CppThread *wl3_thread_attach(void);
void wl3_thread_detach(Il2CppThread *thread);
Il2CppClass *wl3_class(const char *namespaze,const char *name); /* Outer.Inner or Outer/Inner */
const MethodInfo *wl3_method(Il2CppClass *klass,const char *name,int argc);
/* Declared-method probe for inheritance walks; ambiguity still logs. */
const MethodInfo *wl3_method_quiet(Il2CppClass *klass,const char *name,int argc);
void *wl3_method_pointer(const MethodInfo *method);
size_t wl3_method_count(Il2CppClass *klass);
ptrdiff_t wl3_field_offset(Il2CppClass *klass,const char *name);
int wl3_list_field_layout_ok(Il2CppClass *owner,const char *field);
int wl3_static_get(Il2CppClass *klass,const char *name,void *out);
/* For a static read on every frame: the field is looked up once (in the class or a parent), and a miss logs once. */
FieldInfo *wl3_static_field(Il2CppClass *klass,const char *name);
int wl3_static_read(Il2CppClass *klass,FieldInfo *field,void *out);
int wl3_static_set(Il2CppClass *klass,const char *name,void *value);
Il2CppObject *wl3_object_new(Il2CppClass *klass);
Il2CppString *wl3_string_new(const char *utf8);
Il2CppArray *wl3_array_new(Il2CppClass *element,size_t count);
int wl3_check_offsets(const wl3_offset_check *checks,size_t count);
int wl3_store_reference(Il2CppObject *owner,void **slot,void *value);
uint32_t wl3_gc_handle(Il2CppObject *object,int pinned);
Il2CppObject *wl3_gc_target(uint32_t handle);
void wl3_gc_free(uint32_t handle);

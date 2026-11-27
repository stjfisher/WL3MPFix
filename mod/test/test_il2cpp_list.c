/* core/il2cpp.c wl3_list_field_layout_ok, with this test's own image bound as the GameAssembly module and its exports
 * standing in for IL2CPP's. */
#include "../src/core/il2cpp.h"
#include <stdio.h>
#include <string.h>

static int errors,checks;
#define CHECK(x) do{++checks;if(!(x)){printf("FAIL il2cpp_list line %d: %s\n",__LINE__,#x);++errors;}}while(0)
void wl3_log(const char *fmt,...){(void)fmt;}

static char owner_class,list_class,actions_field,actions_type,items_field,size_field;
static size_t items_at,size_at;
static int typed=1;
__declspec(dllexport) FieldInfo *il2cpp_class_get_field_from_name(Il2CppClass *c,const char *name) {
    if(c==(Il2CppClass *)&owner_class && !strcmp(name,"actions"))return (FieldInfo *)&actions_field;
    if(c==(Il2CppClass *)&list_class && !strcmp(name,"_items"))return (FieldInfo *)&items_field;
    if(c==(Il2CppClass *)&list_class && !strcmp(name,"_size"))return (FieldInfo *)&size_field;
    return NULL;
}
__declspec(dllexport) const void *il2cpp_field_get_type(FieldInfo *f) {return f==(FieldInfo *)&actions_field?&actions_type:NULL;}
__declspec(dllexport) Il2CppClass *il2cpp_class_from_type(const void *t) {return typed && t==&actions_type?(Il2CppClass *)&list_class:NULL;}
__declspec(dllexport) size_t il2cpp_field_get_offset(FieldInfo *f) {
    return f==(FieldInfo *)&items_field?items_at:f==(FieldInfo *)&size_field?size_at:0x40;
}

int main(void) {
    Il2CppClass *owner=(Il2CppClass *)&owner_class;
    wl3_il2cpp_bind(GetModuleHandleW(NULL));
    items_at=0x10;size_at=0x18;
    CHECK(wl3_list_field_layout_ok(owner,"actions"));
    items_at=0x18;CHECK(!wl3_list_field_layout_ok(owner,"actions"));
    items_at=0x10;size_at=0x20;CHECK(!wl3_list_field_layout_ok(owner,"actions"));
    size_at=0x18;
    CHECK(!wl3_list_field_layout_ok(owner,"other") && !wl3_list_field_layout_ok(NULL,"actions"));
    typed=0;CHECK(!wl3_list_field_layout_ok(owner,"actions"));
    typed=1;wl3_il2cpp_bind(NULL);CHECK(!wl3_list_field_layout_ok(owner,"actions"));
    if(errors){printf("il2cpp_list tests: %d failures of %d checks\n",errors,checks);return 1;}
    printf("PASS il2cpp_list: a List<T> field passes with _items at 0x10 and _size at 0x18, and fails with either moved, "
           "with no such field, no list type or no IL2CPP exports (%d checks)\n",checks);
    return 0;
}

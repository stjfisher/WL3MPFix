/* core/il2cpp.c wl3_rva_of, with this test's own loaded image bound as the GameAssembly module. */
#include "../src/core/il2cpp.h"
#include <stdio.h>

static int errors;
#define CHECK(x) do{if(!(x)){printf("FAIL il2cpp_rva line %d: %s\n",__LINE__,#x);++errors;}}while(0)
void wl3_log(const char *fmt,...){(void)fmt;}

static const void *at(const unsigned char *base,intptr_t offset){return (const void *)((uintptr_t)base+(uintptr_t)offset);}

int main(void) {
    HMODULE self=GetModuleHandleW(NULL);
    const unsigned char *base=(const unsigned char *)self;
    const IMAGE_NT_HEADERS64 *nt=(const IMAGE_NT_HEADERS64 *)(base+((const IMAGE_DOS_HEADER *)base)->e_lfanew);
    DWORD size=nt->OptionalHeader.SizeOfImage;
    void *outside=VirtualAlloc(NULL,4096,MEM_RESERVE|MEM_COMMIT,PAGE_READWRITE);
    const void *code=(const void *)main;
    DWORD code_rva=(DWORD)((uintptr_t)code-(uintptr_t)base);

    CHECK(wl3_rva_of(code)==0);
    wl3_il2cpp_bind(self);
    CHECK(code_rva && wl3_rva_of(code)==code_rva && wl3_rva(wl3_rva_of(code))==code);
    CHECK(wl3_rva_of(at(base,1))==1);
    CHECK(wl3_rva_of(at(base,0))==0);
    CHECK(wl3_rva_of(at(base,-1))==0);
    CHECK(wl3_rva_of(at(base,(intptr_t)size-1))==size-1);
    CHECK(wl3_rva_of(at(base,(intptr_t)size))==0);
    CHECK(outside && wl3_rva_of(outside)==0);
    CHECK(wl3_rva_of(NULL)==0);
    wl3_il2cpp_bind(NULL);
    CHECK(wl3_rva_of(code)==0);
    printf("%s il2cpp wl3_rva_of (inside the image, both bounds, outside it, NULL, no module bound)\n",errors?"FAIL":"PASS");
    return errors?1:0;
}

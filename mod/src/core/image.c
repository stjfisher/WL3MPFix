#include "image.h"
#include <bcrypt.h>
#include <string.h>
#pragma comment(lib,"bcrypt.lib")
static const unsigned char supported_sha256[32]={
    0xce,0x25,0x8a,0xad,0x55,0xd1,0x8d,0xea,0x27,0x17,0xf9,0x4e,0x2b,0xba,0x13,0x15,
    0xf8,0x7d,0xce,0x67,0x77,0x1d,0x74,0x8e,0xb1,0xed,0xcf,0xf5,0x87,0xda,0x6e,0x03
};
static int hash_file(const wchar_t *path,unsigned char digest[32]) {
    HANDLE file=INVALID_HANDLE_VALUE,map=NULL;const unsigned char *bytes=NULL;
    BCRYPT_ALG_HANDLE algorithm=NULL;BCRYPT_HASH_HANDLE hash=NULL;int ok=0;
    LARGE_INTEGER size;
    /* Deny writers/deletion throughout measurement; never write or run module code. */
    file=CreateFileW(path,GENERIC_READ,FILE_SHARE_READ,NULL,OPEN_EXISTING,FILE_FLAG_SEQUENTIAL_SCAN,NULL);
    if(file==INVALID_HANDLE_VALUE||!GetFileSizeEx(file,&size)||size.QuadPart<=0)goto done;
    map=CreateFileMappingW(file,NULL,PAGE_READONLY,0,0,NULL);if(!map)goto done;
    bytes=MapViewOfFile(map,FILE_MAP_READ,0,0,0);if(!bytes)goto done;
    if(BCryptOpenAlgorithmProvider(&algorithm,BCRYPT_SHA256_ALGORITHM,NULL,0)<0)goto done;
    if(BCryptCreateHash(algorithm,&hash,NULL,0,NULL,0,0)<0)goto done;
    for(ULONGLONG offset=0;offset<(ULONGLONG)size.QuadPart;) {
        ULONGLONG remain=(ULONGLONG)size.QuadPart-offset;
        ULONG length=(ULONG)(remain>1024*1024?1024*1024:remain);
        if(BCryptHashData(hash,(PUCHAR)(bytes+(size_t)offset),length,0)<0)goto done;
        offset+=length;
    }
    ok=BCryptFinishHash(hash,digest,32,0)>=0;
done:
    if(hash)BCryptDestroyHash(hash);
    if(algorithm)BCryptCloseAlgorithmProvider(algorithm,0);
    if(bytes)UnmapViewOfFile(bytes);
    if(map)CloseHandle(map);
    if(file!=INVALID_HANDLE_VALUE)CloseHandle(file);
    return ok;
}
int wl3_image_supported(HMODULE module,wl3_log_fn log) {
    wchar_t path[MAX_PATH];unsigned char digest[32];char hex[65];
    static const char digits[]="0123456789ABCDEF";
    LARGE_INTEGER begin,end,frequency;QueryPerformanceFrequency(&frequency);QueryPerformanceCounter(&begin);
    DWORD n=module?GetModuleFileNameW(module,path,MAX_PATH):0;
    int hashed=n&&n<MAX_PATH&&hash_file(path,digest);
    QueryPerformanceCounter(&end);
    double ms=1000.0*(double)(end.QuadPart-begin.QuadPart)/(double)frequency.QuadPart;
    if(!hashed) {log("GameAssembly image gate FAIL: cannot hash module file (%.3f ms)",ms);return 0;}
    for(unsigned i=0;i<32;i++){hex[i*2]=digits[digest[i]>>4];hex[i*2+1]=digits[digest[i]&15];}hex[64]=0;
    int ok=!memcmp(digest,supported_sha256,32);
    log("GameAssembly image gate %s: SHA256=%s (%.3f ms)%s",ok?"PASS":"FAIL",hex,ms,ok?"":"; unsupported image");
    return ok;
}

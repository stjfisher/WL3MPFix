// Checks that bin\version.dll forwards to the real system version.dll.
//   test_proxy.exe <path to proxy version.dll>
#include <windows.h>
#include <stdio.h>
#include <string.h>

typedef DWORD (WINAPI *size_fn)(LPCWSTR, LPDWORD);
typedef BOOL (WINAPI *info_fn)(LPCWSTR, DWORD, DWORD, LPVOID);
typedef BOOL (WINAPI *query_fn)(LPCVOID, LPCWSTR, LPVOID *, PUINT);
typedef DWORD (WINAPI *lang_fn)(DWORD, LPWSTR, DWORD);

static int query(HMODULE m, const wchar_t *file, char *out, size_t outlen)
{
    size_fn size = (size_fn)GetProcAddress(m, "GetFileVersionInfoSizeW");
    info_fn info = (info_fn)GetProcAddress(m, "GetFileVersionInfoW");
    query_fn q = (query_fn)GetProcAddress(m, "VerQueryValueW");
    lang_fn lang = (lang_fn)GetProcAddress(m, "VerLanguageNameW");
    if (!size || !info || !q || !lang) return 0;
    DWORD h, n = size(file, &h);
    if (!n) return 0;
    void *buf = malloc(n);
    if (!info(file, 0, n, buf)) return 0;
    VS_FIXEDFILEINFO *ffi; UINT len;
    if (!q(buf, L"\\", (void **)&ffi, &len)) return 0;
    wchar_t ln[64];
    lang(0x409, ln, 64);
    snprintf(out, outlen, "%u.%u.%u.%u size=%lu lang=%ls", HIWORD(ffi->dwFileVersionMS), LOWORD(ffi->dwFileVersionMS),
             HIWORD(ffi->dwFileVersionLS), LOWORD(ffi->dwFileVersionLS), n, ln);
    free(buf);
    return 1;
}

int main(int argc, char **argv)
{
    if (argc < 2) return 2;
    HMODULE proxy = LoadLibraryA(argv[1]);
    wchar_t sys[MAX_PATH];
    GetSystemDirectoryW(sys, MAX_PATH);
    wcscat_s(sys, MAX_PATH, L"\\version.dll");
    HMODULE real = LoadLibraryW(sys);
    if (!proxy || !real || proxy == real) { printf("FAIL  load (proxy=%p real=%p)\n", proxy, real); return 1; }
    char a[256] = "", b[256] = "";
    int ok_a = query(proxy, L"C:\\Windows\\System32\\kernel32.dll", a, sizeof(a));
    int ok_b = query(real, L"C:\\Windows\\System32\\kernel32.dll", b, sizeof(b));
    printf("proxy: %s\nreal:  %s\n", a, b);
    int ok = ok_a && ok_b && strcmp(a, b) == 0;
    printf("%s  proxy results match system version.dll\n", ok ? "PASS" : "FAIL");
    return ok ? 0 : 1;
}

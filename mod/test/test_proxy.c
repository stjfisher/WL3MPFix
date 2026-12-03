// Checks that bin\version.dll forwards to the real system version.dll and, loaded under the name winhttp.dll (as
// the release ships it), to the real system winhttp.dll, and that it exports every function this Windows's
// version.dll and winhttp.dll export.
//   test_proxy.exe <path to proxy version.dll>
#include <windows.h>
#include <winhttp.h>
#include <stdio.h>
#include <string.h>
#include <wchar.h>

typedef DWORD (WINAPI *size_fn)(LPCWSTR, LPDWORD);
typedef BOOL (WINAPI *info_fn)(LPCWSTR, DWORD, DWORD, LPVOID);
typedef BOOL (WINAPI *query_fn)(LPCVOID, LPCWSTR, LPVOID *, PUINT);
typedef DWORD (WINAPI *lang_fn)(DWORD, LPWSTR, DWORD);
typedef BOOL (WINAPI *time_fn)(const SYSTEMTIME *, LPWSTR);
typedef BOOL (WINAPI *crack_fn)(LPCWSTR, DWORD, DWORD, LPURL_COMPONENTS);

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

// A few winhttp.dll calls with fixed answers: a date string, and the parts of a URL.
static int http_query(HMODULE m, char *out, size_t outlen)
{
    time_fn from_time = (time_fn)GetProcAddress(m, "WinHttpTimeFromSystemTime");
    crack_fn crack = (crack_fn)GetProcAddress(m, "WinHttpCrackUrl");
    if (!from_time || !crack) return 0;
    SYSTEMTIME st = {2026, 12, 3, 2, 21, 4, 5, 0};
    wchar_t when[WINHTTP_TIME_FORMAT_BUFSIZE / sizeof(wchar_t)] = L"";
    if (!from_time(&st, when)) return 0;
    wchar_t host[64] = L"", path[128] = L"";
    URL_COMPONENTS uc = {0};
    uc.dwStructSize = sizeof(uc);
    uc.lpszHostName = host; uc.dwHostNameLength = 64;
    uc.lpszUrlPath = path; uc.dwUrlPathLength = 128;
    if (!crack(L"https://example.com:8443/a/b?c=d", 0, 0, &uc)) return 0;
    snprintf(out, outlen, "time=%ls host=%ls port=%u path=%ls scheme=%d", when, host, uc.nPort, path, uc.nScheme);
    return 1;
}

// 1 when every name the real DLL exports can be found in the proxy too.
static int exports_all(HMODULE proxy, HMODULE real, const char *label)
{
    unsigned char *b = (unsigned char *)real;
    IMAGE_NT_HEADERS64 *nt = (IMAGE_NT_HEADERS64 *)(b + ((IMAGE_DOS_HEADER *)b)->e_lfanew);
    IMAGE_DATA_DIRECTORY dir = nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_EXPORT];
    IMAGE_EXPORT_DIRECTORY *ed = (IMAGE_EXPORT_DIRECTORY *)(b + dir.VirtualAddress);
    DWORD *names = (DWORD *)(b + ed->AddressOfNames);
    int missing = 0;
    for (DWORD i = 0; i < ed->NumberOfNames; i++) {
        const char *name = (const char *)(b + names[i]);
        if (!GetProcAddress(proxy, name)) { printf("  %s export missing from the proxy: %s\n", label, name); missing++; }
    }
    printf("%s  proxy exports all %lu %s exports\n", missing ? "FAIL" : "PASS", ed->NumberOfNames, label);
    return !missing;
}

int main(int argc, char **argv)
{
    if (argc < 2) return 2;
    HMODULE proxy = LoadLibraryA(argv[1]);
    wchar_t sys[MAX_PATH], sys_http[MAX_PATH];
    GetSystemDirectoryW(sys, MAX_PATH);
    wcscpy_s(sys_http, MAX_PATH, sys);
    wcscat_s(sys, MAX_PATH, L"\\version.dll");
    wcscat_s(sys_http, MAX_PATH, L"\\winhttp.dll");
    HMODULE real = LoadLibraryW(sys);
    if (!proxy || !real || proxy == real) { printf("FAIL  load (proxy=%p real=%p)\n", proxy, real); return 1; }
    char a[256] = "", b[256] = "";
    int ok_a = query(proxy, L"C:\\Windows\\System32\\kernel32.dll", a, sizeof(a));
    int ok_b = query(real, L"C:\\Windows\\System32\\kernel32.dll", b, sizeof(b));
    printf("proxy: %s\nreal:  %s\n", a, b);
    int ok = ok_a && ok_b && strcmp(a, b) == 0;
    printf("%s  proxy results match system version.dll\n", ok ? "PASS" : "FAIL");

    // The release ships the same file as winhttp.dll: load a copy under that name.
    wchar_t tmp[MAX_PATH], copy[MAX_PATH], src[MAX_PATH];
    GetTempPathW(MAX_PATH, tmp);
    swprintf_s(copy, MAX_PATH, L"%lswl3_test_proxy_%lu", tmp, GetCurrentProcessId());
    CreateDirectoryW(copy, NULL);
    wcscat_s(copy, MAX_PATH, L"\\winhttp.dll");
    MultiByteToWideChar(CP_ACP, 0, argv[1], -1, src, MAX_PATH);
    HMODULE proxy_http = CopyFileW(src, copy, FALSE) ? LoadLibraryW(copy) : NULL;
    HMODULE real_http = LoadLibraryW(sys_http);
    if (!proxy_http || !real_http || proxy_http == real_http) {
        printf("FAIL  load as winhttp.dll (proxy=%p real=%p)\n", proxy_http, real_http);
        return 1;
    }
    char c[256] = "", d[256] = "";
    int ok_c = http_query(proxy_http, c, sizeof(c));
    int ok_d = http_query(real_http, d, sizeof(d));
    printf("proxy as winhttp.dll: %s\nreal winhttp.dll:     %s\n", c, d);
    int ok_http = ok_c && ok_d && strcmp(c, d) == 0;
    printf("%s  proxy results match system winhttp.dll\n", ok_http ? "PASS" : "FAIL");
    int ok_v = query(proxy_http, L"C:\\Windows\\System32\\kernel32.dll", c, sizeof(c)) && strcmp(c, b) == 0;
    printf("%s  proxy loaded as winhttp.dll still forwards version.dll's calls\n", ok_v ? "PASS" : "FAIL");
    int ok_ev = exports_all(proxy, real, "version.dll");
    int ok_eh = exports_all(proxy, real_http, "winhttp.dll");
    FreeLibrary(proxy_http);
    DeleteFileW(copy);
    *wcsrchr(copy, L'\\') = 0;
    RemoveDirectoryW(copy);
    return ok && ok_http && ok_v && ok_ev && ok_eh ? 0 : 1;
}

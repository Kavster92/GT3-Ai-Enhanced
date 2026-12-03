/* ksuser.dll proxy: forwards the Kernel Streaming user API to the system copy and
 * starts GT3 Adaptive AI inside gt3pc.exe. Delete this file to uninstall. */
#include <windows.h>

void gt3ai_install(void);

static HMODULE real;
static FARPROC get(const char *name)
{
    if (!real) {
        char p[MAX_PATH];
        UINT n = GetSystemDirectoryA(p, MAX_PATH);   /* SysWOW64 for this 32-bit process */
        lstrcpyA(p + n, "\\ksuser.dll");
        real = LoadLibraryA(p);
    }
    return real ? GetProcAddress(real, name) : NULL;
}

typedef DWORD (WINAPI *f3)(HANDLE, PVOID, PHANDLE);
typedef DWORD (WINAPI *f4)(HANDLE, PVOID, ACCESS_MASK, PHANDLE);
#define FAIL ERROR_PROC_NOT_FOUND

#define S3(name) __declspec(dllexport) DWORD WINAPI name(HANDLE a, PVOID b, PHANDLE c) \
    { f3 f = (f3)get(#name); return f ? f(a, b, c) : FAIL; }
#define S4(name) __declspec(dllexport) DWORD WINAPI name(HANDLE a, PVOID b, ACCESS_MASK c, PHANDLE d) \
    { f4 f = (f4)get(#name); return f ? f(a, b, c, d) : FAIL; }

S3(KsCreateAllocator)  S3(KsCreateAllocator2)
S3(KsCreateClock)      S3(KsCreateClock2)
S4(KsCreatePin)        S4(KsCreatePin2)
S4(KsCreateTopologyNode) S4(KsCreateTopologyNode2)

BOOL WINAPI DllMain(HINSTANCE h, DWORD reason, LPVOID r)
{
    (void)r;
    if (reason == DLL_PROCESS_ATTACH) {
        DisableThreadLibraryCalls(h);
        gt3ai_install();   /* runs before the game's entry point: no game threads yet */
    }
    return TRUE;
}

// A stand-in for winmm.dll. The game loads it by itself when it lies next to FarCry5.exe, because the game's
// video player (bink2w64.dll) needs a winmm.dll and Windows looks in the game's folder first.
// Every call goes on to the real winmm.dll in the Windows folder. Beside that, this starts
// FarCry5Trainer\FarCry5Trainer.dll. No file of the game is replaced.
#include <windows.h>
#include <tlhelp32.h>
#include <cstdarg>
#include <cstdio>
#include <cwchar>
#include <string>

struct Forward {
    void* target;  // first the code that looks the function up, then the real function
    const char* name;
};

static INT_PTR Missing() { return 0; }

// Called by the assembly below the first time that a function is used.
extern "C" __attribute__((used)) void* ProxyResolve(Forward* f) {
    static HMODULE real;
    HMODULE dll = real;
    if (!dll) {
        wchar_t path[MAX_PATH + 16];
        UINT n = GetSystemDirectoryW(path, MAX_PATH);
        if (n && n < MAX_PATH) {
            wcscat(path, L"\\winmm.dll");
            real = dll = LoadLibraryW(path);
        }
    }
    void* target = dll ? reinterpret_cast<void*>(GetProcAddress(dll, f->name ? f->name : MAKEINTRESOURCEA(2))) : nullptr;
    if (!target) target = reinterpret_cast<void*>(&Missing);
    InterlockedExchangePointer(&f->target, target);
    return target;
}

// Keeps the arguments of the call while ProxyResolve runs, then continues in the real function.
__asm__(
    ".text\n"
    "proxy_lookup:\n"
    "  pushq %rcx\n  pushq %rdx\n  pushq %r8\n  pushq %r9\n"
    "  subq $0x68, %rsp\n"
    "  movups %xmm0, 0x20(%rsp)\n  movups %xmm1, 0x30(%rsp)\n  movups %xmm2, 0x40(%rsp)\n  movups %xmm3, 0x50(%rsp)\n"
    "  movq %rax, %rcx\n"
    "  call ProxyResolve\n"
    "  movups 0x20(%rsp), %xmm0\n  movups 0x30(%rsp), %xmm1\n  movups 0x40(%rsp), %xmm2\n  movups 0x50(%rsp), %xmm3\n"
    "  addq $0x68, %rsp\n"
    "  popq %r9\n  popq %r8\n  popq %rdx\n  popq %rcx\n"
    "  jmp *%rax\n");

#define STUB(id, name)                                                  \
    __asm__(".text\n.globl fwd_" id "\n"                                \
            "fwd_" id ": jmp *entry_" id "(%rip)\n"                     \
            "first_" id ": leaq entry_" id "(%rip), %rax\n"             \
            "  jmp proxy_lookup\n"                                      \
            ".data\n.balign 8\n"                                        \
            "entry_" id ": .quad first_" id ", " name "\n.text\n");
#define FORWARD(f) __asm__(".data\nname_" #f ": .asciz \"" #f "\"\n.text\n"); STUB(#f, "name_" #f)
#include "proxy_exports.inc"
STUB("Ordinal2", "0")  // the one function that has a number and no name

static std::wstring g_folder;

static void Log(const char* format, ...) {
    FILE* f = _wfopen((g_folder + L"proxy.log").c_str(), L"a");
    if (!f) return;
    SYSTEMTIME t;
    GetLocalTime(&t);
    fprintf(f, "%02d:%02d:%02d  ", t.wHour, t.wMinute, t.wSecond);
    va_list args;
    va_start(args, format);
    vfprintf(f, format, args);
    va_end(args);
    fputc('\n', f);
    fclose(f);
}

static bool AntiCheatRuns() {
    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snap == INVALID_HANDLE_VALUE) return true;  // cannot tell, so rather not
    PROCESSENTRY32W e = {};
    e.dwSize = sizeof(e);
    bool found = false;
    for (BOOL ok = Process32FirstW(snap, &e); ok && !found; ok = Process32NextW(snap, &e))
        found = !_wcsnicmp(e.szExeFile, L"EasyAntiCheat", 13);
    CloseHandle(snap);
    return found || GetModuleHandleW(L"EasyAntiCheat_x64.dll") || GetModuleHandleW(L"EasyAntiCheat.dll");
}

static DWORD WINAPI Start(LPVOID) {
    DeleteFileW((g_folder + L"proxy.log").c_str());
    // The same moment as in the loader: as soon as the game has DirectX 11.
    for (int i = 0; !GetModuleHandleW(L"d3d11.dll"); i++) {
        if (i == 60000) { Log("The game never loaded DirectX 11"); return 0; }
        Sleep(5);
    }
    // Single-player only: this does not work around anti-cheat, it stays out.
    if (AntiCheatRuns()) { Log("Easy Anti-Cheat is running, so the trainer was not loaded"); return 0; }
    if (LoadLibraryW((g_folder + L"FarCry5Trainer.dll").c_str())) Log("Loaded the trainer");
    else Log("Could not load FarCry5Trainer.dll (error %lu)", GetLastError());
    return 0;
}

BOOL WINAPI DllMain(HINSTANCE self, DWORD reason, LPVOID) {
    if (reason != DLL_PROCESS_ATTACH) return TRUE;
    DisableThreadLibraryCalls(self);
    // Other programs in this folder, such as the Arcade editor, only get the real winmm.dll.
    wchar_t path[MAX_PATH];
    DWORD n = GetModuleFileNameW(nullptr, path, MAX_PATH);
    const wchar_t* exe = n && n < MAX_PATH ? wcsrchr(path, L'\\') : nullptr;
    if (!exe || _wcsicmp(exe + 1, L"FarCry5.exe")) return TRUE;
    n = GetModuleFileNameW(self, path, MAX_PATH);
    if (!n || n >= MAX_PATH) return TRUE;
    g_folder = path;
    g_folder.resize(g_folder.find_last_of(L'\\') + 1);
    g_folder += L"FarCry5Trainer\\";
    if (HANDLE thread = CreateThread(nullptr, 0, Start, nullptr, 0, nullptr)) CloseHandle(thread);
    return TRUE;  // the game must start even if the trainer does not
}

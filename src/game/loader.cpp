// Waits for the game, then loads FarCry5Trainer.dll into it.
// Usage: FarCry5Loader.exe [process name]
#include <windows.h>
#include <shellapi.h>
#include <tlhelp32.h>
#include <cstdio>
#include <cwchar>
#include <string>

static DWORD FindProcess(const wchar_t* name) {
    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snap == INVALID_HANDLE_VALUE) return 0;
    PROCESSENTRY32W e = {};
    e.dwSize = sizeof(e);
    DWORD pid = 0;
    for (BOOL ok = Process32FirstW(snap, &e); ok && !pid; ok = Process32NextW(snap, &e))
        if (!_wcsicmp(e.szExeFile, name)) pid = e.th32ProcessID;
    CloseHandle(snap);
    return pid;
}

static bool HasModule(DWORD pid, const wchar_t* prefix) {
    HANDLE snap;
    int tries = 0;
    do snap = CreateToolhelp32Snapshot(TH32CS_SNAPMODULE, pid);
    while (snap == INVALID_HANDLE_VALUE && GetLastError() == ERROR_BAD_LENGTH && ++tries < 20);
    if (snap == INVALID_HANDLE_VALUE) return false;
    MODULEENTRY32W e = {};
    e.dwSize = sizeof(e);
    bool found = false;
    for (BOOL ok = Module32FirstW(snap, &e); ok && !found; ok = Module32NextW(snap, &e))
        found = !_wcsnicmp(e.szModule, prefix, wcslen(prefix));
    CloseHandle(snap);
    return found;
}

static double AgeInSeconds(DWORD pid) {
    HANDLE process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
    if (!process) return 0;
    FILETIME created, exited, kernel, user, now;
    double age = 0;
    if (GetProcessTimes(process, &created, &exited, &kernel, &user)) {
        GetSystemTimeAsFileTime(&now);
        auto value = [](FILETIME t) { return ULARGE_INTEGER{{t.dwLowDateTime, t.dwHighDateTime}}.QuadPart; };
        age = double(LONGLONG(value(now) - value(created))) / 1e7;
    }
    CloseHandle(process);
    return age;
}

static int Finish(int code) {
    if (code) {
        printf("\nPress Enter to close.");
        getchar();
    }
    return code;
}

static int Fail(const char* what) {
    printf("%s (error %lu)\n", what, GetLastError());
    return Finish(1);
}

constexpr int kRestarted = -1;

static bool IsRunning(DWORD pid, const wchar_t* game) { return FindProcess(game) == pid; }

// A failure while the game is closing only means that it has to be tried again.
static int Error(const char* what, DWORD pid, const wchar_t* game) {
    DWORD error = GetLastError();
    if (!IsRunning(pid, game)) return kRestarted;
    printf("%s (error %lu)\n", what, error);
    return 1;
}

// Waits for the game and loads the trainer as soon as DirectX 11 is there. Returns the exit code, or kRestarted.
static int Attach(const wchar_t* game, const std::wstring& dll) {
    printf("Waiting for %ls. Start the game now.\n", game);
    DWORD pid = 0;
    int deniedTries = 0;
    while (!pid) {
        DWORD candidate = FindProcess(game);
        if (candidate && HasModule(candidate, L"d3d11.dll")) pid = candidate;
        else {
            HANDLE h = candidate ? OpenProcess(PROCESS_QUERY_INFORMATION | PROCESS_VM_READ, FALSE, candidate) : nullptr;
            bool denied = candidate && !h && GetLastError() == ERROR_ACCESS_DENIED;
            if (h) CloseHandle(h);
            deniedTries = denied ? deniedTries + 1 : 0;
            if (deniedTries > 250) {  // about 5 seconds
                printf("Windows does not let me look at the game. If it runs as administrator, run this loader the same way.\n");
                return 1;
            }
            Sleep(candidate ? 20 : 100);
        }
    }
    printf("Found the game, loading the trainer. This takes about 10 seconds.\n");

    // Single-player only: this loader does not work around anti-cheat, it stops.
    if (FindProcess(L"EasyAntiCheat.exe") || FindProcess(L"EasyAntiCheat_EOS.exe") || HasModule(pid, L"EasyAntiCheat")) {
        printf("Easy Anti-Cheat is running, so nothing was loaded.\n");
        return 2;
    }
    HANDLE process = OpenProcess(PROCESS_CREATE_THREAD | PROCESS_QUERY_INFORMATION | PROCESS_VM_OPERATION |
                                 PROCESS_VM_WRITE | PROCESS_VM_READ, FALSE, pid);
    if (!process) return Error("Could not open the game. If it runs as administrator, run this loader the same way", pid, game);

    SIZE_T bytes = (dll.size() + 1) * sizeof(wchar_t);
    void* remote = VirtualAllocEx(process, nullptr, bytes, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    if (!remote || !WriteProcessMemory(process, remote, dll.c_str(), bytes, nullptr))
        return Error("Could not write to the game", pid, game);
    auto load = reinterpret_cast<LPTHREAD_START_ROUTINE>(
        reinterpret_cast<void*>(GetProcAddress(GetModuleHandleW(L"kernel32.dll"), "LoadLibraryW")));
    HANDLE thread = CreateRemoteThread(process, nullptr, 0, load, remote, 0, nullptr);
    if (!thread) return Error("Could not start the trainer in the game", pid, game);
    bool finished = WaitForSingleObject(thread, 15000) == WAIT_OBJECT_0;
    if (finished) VirtualFreeEx(process, remote, 0, MEM_RELEASE);
    CloseHandle(thread);
    CloseHandle(process);

    if (!IsRunning(pid, game)) return kRestarted;
    if (!HasModule(pid, L"FarCry5Trainer.dll")) {
        printf("The game did not accept the DLL. An antivirus may have blocked it.\n");
        return 4;
    }
    // Ubisoft Connect can replace the first process with a second one.
    for (int i = 0; i < 20; i++) {
        if (!IsRunning(pid, game)) return kRestarted;
        Sleep(500);
    }
    printf("Loaded. Press Insert in the game to show or hide the menu. End switches everything off.\n");
    Sleep(4000);
    return 0;
}

int main() {
    setvbuf(stdout, nullptr, _IONBF, 0);
    int argc = 0;
    wchar_t** argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    const wchar_t* game = argv && argc > 1 ? argv[1] : L"FarCry5.exe";

    wchar_t self[MAX_PATH];
    DWORD n = GetModuleFileNameW(nullptr, self, MAX_PATH);
    if (!n || n >= MAX_PATH) return Fail("Could not find my own folder");
    std::wstring dll(self);
    dll.resize(dll.find_last_of(L'\\') + 1);
    dll += L"FarCry5Trainer.dll";
    if (GetFileAttributesW(dll.c_str()) == INVALID_FILE_ATTRIBUTES)
        return Fail("FarCry5Trainer.dll must be in the same folder as this loader");

    // The trainer can only recolor shaders that it sees being created, so it has to be there from the start.
    DWORD running = FindProcess(game);
    if (running && HasModule(running, L"FarCry5Trainer.dll")) {
        printf("The trainer is already loaded. Press Insert in the game.\n");
        return Finish(3);
    }
    if (running && AgeInSeconds(running) > 15) {
        printf("%ls is already running.\nClose it completely. I will wait here, and then you can start it again.\n\n", game);
        while (FindProcess(game)) Sleep(500);
    }

    for (;;) {
        int result = Attach(game, dll);
        if (result != kRestarted) return Finish(result);
        printf("The game closed or restarted itself. Trying again.\n\n");
    }
}

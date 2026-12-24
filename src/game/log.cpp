#include "log.h"
#include <cstdarg>
#include <cstdio>
#include <cwchar>
#include <string>

#include <psapi.h>

static wchar_t g_path[MAX_PATH];

void LogInit(HMODULE self) {
    DWORD n = GetModuleFileNameW(self, g_path, MAX_PATH);
    wchar_t* dot = (n > 0 && n < MAX_PATH) ? wcsrchr(g_path, L'.') : nullptr;
    if (!dot || (dot - g_path) + 5 > MAX_PATH) { g_path[0] = 0; return; }
    wcscpy(dot, L".log");
    std::wstring previous(g_path);
    previous.insert(previous.size() - 4, L".previous");
    MoveFileExW(g_path, previous.c_str(), MOVEFILE_REPLACE_EXISTING);  // keeps the log of a crashed run
    if (FILE* f = _wfopen(g_path, L"w")) fclose(f);
}

void Log(const char* fmt, ...) {
    if (!g_path[0]) return;
    FILE* f = _wfopen(g_path, L"a");
    if (!f) return;
    SYSTEMTIME t;
    GetLocalTime(&t);
    fprintf(f, "%02d:%02d:%02d.%03d  ", t.wHour, t.wMinute, t.wSecond, t.wMilliseconds);
    va_list args;
    va_start(args, fmt);
    vfprintf(f, fmt, args);
    va_end(args);
    fputc('\n', f);
    fclose(f);
}

// Runs in a broken process, so it uses no heap and takes no loader lock.
static int Describe(char* out, size_t size, const char* label, DWORD64 address) {
    MEMORY_BASIC_INFORMATION m = {};
    wchar_t file[MAX_PATH] = L"";
    void* p = reinterpret_cast<void*>(address);
    if (VirtualQuery(p, &m, sizeof(m)) && m.Type == MEM_IMAGE) GetMappedFileNameW(GetCurrentProcess(), p, file, MAX_PATH);
    const wchar_t* name = wcsrchr(file, L'\\');
    int n = snprintf(out, size, "  %s %p  %ls+0x%llX\r\n", label, p, name ? name + 1 : L"(no module)",
                     static_cast<unsigned long long>(address - reinterpret_cast<DWORD64>(m.AllocationBase)));
    return n < 0 ? 0 : n < int(size) ? n : int(size) - 1;
}

static LONG CALLBACK OnException(EXCEPTION_POINTERS* e) {
    DWORD code = e->ExceptionRecord->ExceptionCode;
    if (code != EXCEPTION_ACCESS_VIOLATION && code != EXCEPTION_ILLEGAL_INSTRUCTION) return EXCEPTION_CONTINUE_SEARCH;
    static volatile LONG count, busy;
    static DWORD64 seen[64];
    DWORD64 rip = e->ContextRecord->Rip;
    if (InterlockedExchange(&busy, 1)) return EXCEPTION_CONTINUE_SEARCH;
    bool known = count >= 64;
    for (LONG i = 0; i < count && !known; i++) known = seen[i] == rip;
    if (!known) {
        seen[count] = rip;
        count = count + 1;
        char text[2048];
        SYSTEMTIME t;
        GetLocalTime(&t);
        int n = snprintf(text, sizeof(text), "%02d:%02d:%02d.%03d  Exception 0x%08lX on thread %lu, address %p\r\n", t.wHour,
                         t.wMinute, t.wSecond, t.wMilliseconds, code, GetCurrentThreadId(),
                         e->ExceptionRecord->NumberParameters > 1 ? reinterpret_cast<void*>(e->ExceptionRecord->ExceptionInformation[1]) : nullptr);
        n += Describe(text + n, sizeof(text) - n, "at  ", rip);
        // Values on the stack that point into code are probably the callers.
        const DWORD64* stack = reinterpret_cast<const DWORD64*>(e->ContextRecord->Rsp);
        MEMORY_BASIC_INFORMATION s = {}, m;
        if (VirtualQuery(stack, &s, sizeof(s)) && s.State == MEM_COMMIT && !(s.Protect & (PAGE_GUARD | PAGE_NOACCESS))) {
            const DWORD64* end = reinterpret_cast<const DWORD64*>(static_cast<char*>(s.BaseAddress) + s.RegionSize);
            constexpr DWORD kCode = PAGE_EXECUTE | PAGE_EXECUTE_READ | PAGE_EXECUTE_READWRITE | PAGE_EXECUTE_WRITECOPY;
            for (int i = 0, found = 0; i < 256 && stack + i < end && found < 10 && n < 1700; i++)
                if (stack[i] > 0x10000 && VirtualQuery(reinterpret_cast<void*>(stack[i]), &m, sizeof(m)) && (m.Protect & kCode)) {
                    n += Describe(text + n, sizeof(text) - n, "from", stack[i]);
                    found++;
                }
        }
        HANDLE f = CreateFileW(g_path, FILE_APPEND_DATA, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_ALWAYS, 0, nullptr);
        if (f != INVALID_HANDLE_VALUE) {
            DWORD written;
            WriteFile(f, text, DWORD(n), &written, nullptr);
            CloseHandle(f);
        }
    }
    InterlockedExchange(&busy, 0);
    return EXCEPTION_CONTINUE_SEARCH;
}

void LogCrashes() { AddVectoredExceptionHandler(0, OnException); }

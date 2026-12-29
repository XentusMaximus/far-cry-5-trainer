#include "log.h"
#include <cstdarg>
#include <cstdio>
#include <cwchar>
#include <string>

#include <psapi.h>
#include <tlhelp32.h>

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
    // The last one is how the C library and Windows end a program with a broken heap.
    if (code != EXCEPTION_ACCESS_VIOLATION && code != EXCEPTION_ILLEGAL_INSTRUCTION && code != EXCEPTION_INT_DIVIDE_BY_ZERO &&
        code != EXCEPTION_STACK_OVERFLOW && code != EXCEPTION_IN_PAGE_ERROR && code != 0xC0000374 && code != 0xC0000409) return EXCEPTION_CONTINUE_SEARCH;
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

static volatile LONG64 g_drawn;
void LogDrawn() { InterlockedExchange64(&g_drawn, LONG64(GetTickCount64())); }

void LogWhenStuck() {
    static LONG64 noted;
    static int count;
    const LONG64 drawn = InterlockedCompareExchange64(&g_drawn, 0, 0);
    if (!drawn || drawn == noted || count >= 3 || LONG64(GetTickCount64()) - drawn < 8000) return;
    noted = drawn;
    count++;
    Log("Stuck: nothing was drawn for 8 seconds");
    HMODULE self = nullptr;
    GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, reinterpret_cast<LPCWSTR>(&LogWhenStuck), &self);
    HANDLE all = CreateToolhelp32Snapshot(TH32CS_SNAPTHREAD, 0);
    if (all == INVALID_HANDLE_VALUE) return;
    THREADENTRY32 entry = {};
    entry.dwSize = sizeof(entry);
    int threads = 0;
    for (BOOL more = Thread32First(all, &entry); more && threads < 12; more = Thread32Next(all, &entry)) {
        if (entry.th32OwnerProcessID != GetCurrentProcessId() || entry.th32ThreadID == GetCurrentThreadId()) continue;
        HANDLE thread = OpenThread(THREAD_SUSPEND_RESUME | THREAD_GET_CONTEXT | THREAD_QUERY_INFORMATION, FALSE, entry.th32ThreadID);
        if (!thread) continue;
        CONTEXT context = {};
        context.ContextFlags = CONTEXT_CONTROL;
        DWORD64 stack[384] = {};
        bool read = false;
        // Nothing that takes a lock may be used while the thread stands still.
        if (SuspendThread(thread) != DWORD(-1)) {
            if (GetThreadContext(thread, &context)) {
                for (int i = 0; i < 384; i += 32) {
                    SIZE_T got = 0;
                    if (!ReadProcessMemory(GetCurrentProcess(), reinterpret_cast<void*>(context.Rsp + DWORD64(i) * 8), stack + i, 32 * 8, &got)) break;
                    read = true;
                }
            }
            ResumeThread(thread);
        }
        CloseHandle(thread);
        auto isModule = [](DWORD64 at, HMODULE module, DWORD protect) {
            MEMORY_BASIC_INFORMATION m = {};
            return at > 0x10000 && VirtualQuery(reinterpret_cast<void*>(at), &m, sizeof(m)) && (m.Protect & protect) && (!module || m.AllocationBase == module);
        };
        constexpr DWORD kCode = PAGE_EXECUTE | PAGE_EXECUTE_READ | PAGE_EXECUTE_READWRITE | PAGE_EXECUTE_WRITECOPY;
        bool ours = read && isModule(context.Rip, self, kCode);
        for (int i = 0; i < 384 && read && !ours; i++) ours = isModule(stack[i], self, kCode);
        if (!ours) continue;
        threads++;
        char text[2048];
        int n = Describe(text, sizeof(text), "at  ", context.Rip);
        for (int i = 0, found = 0; i < 384 && found < 12 && n < 1700; i++) {
            if (!isModule(stack[i], nullptr, kCode)) continue;
            n += Describe(text + n, sizeof(text) - size_t(n), "from", stack[i]);
            found++;
        }
        Log("Thread %lu\n%s", entry.th32ThreadID, text);
    }
    CloseHandle(all);
}

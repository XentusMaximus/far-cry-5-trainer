#include "input.h"
#include "imgui.h"
#include "game/log.h"

#include <cstdio>
#include <vector>

// Defined in imgui_impl_win32.cpp.
ImGuiKey ImGui_ImplWin32_KeyEventToImGuiKey(WPARAM wParam, LPARAM lParam);

namespace input {
namespace {

struct Event {
    enum Kind { Button, Wheel, Key, Text } kind;
    int code;    // button, ImGuiKey or UTF-16 unit
    bool down;
    float wheel;
};

// Asks the hook thread to install or remove the hooks.
constexpr UINT kUpdate = WM_APP;

DWORD g_threadId;
volatile LONG g_refused;
HWND volatile g_target;  // window to capture for, or null
volatile LONG g_menuKey = VK_INSERT;
volatile LONG g_typing;   // a text box is active
volatile LONG g_waiting;  // for the key of a hotkey
volatile LONG g_waited;   // the key that was pressed then

SRWLOCK g_lock = SRWLOCK_INIT;  // guards the members below
std::vector<Event> g_events;
float g_x, g_y;          // our own cursor, in client pixels
int g_width, g_height;

// Only used on the hook thread. A release is blocked only if its press was, so nothing sticks in the game.
bool g_blockedKey[256];
bool g_blockedButton[5];

void Push(const Event& e) {
    AcquireSRWLockExclusive(&g_lock);
    if (g_events.size() < 1024) g_events.push_back(e);
    ReleaseSRWLockExclusive(&g_lock);
}

bool Active() { HWND target = g_target; return target && GetForegroundWindow() == target; }

// The first one counts, until it is taken.
void NoteKey(int vk) { InterlockedCompareExchange(&g_waited, vk, 0); }

LRESULT CALLBACK MouseHook(int code, WPARAM msg, LPARAM lp) {
    if (code != HC_ACTION) return CallNextHookEx(nullptr, code, msg, lp);
    const MSLLHOOKSTRUCT& m = *reinterpret_cast<const MSLLHOOKSTRUCT*>(lp);
    bool active = Active();

    int button = -1;
    bool down = false;
    switch (msg) {
    case WM_LBUTTONDOWN: down = true; [[fallthrough]];
    case WM_LBUTTONUP: button = 0; break;
    case WM_RBUTTONDOWN: down = true; [[fallthrough]];
    case WM_RBUTTONUP: button = 1; break;
    case WM_MBUTTONDOWN: down = true; [[fallthrough]];
    case WM_MBUTTONUP: button = 2; break;
    case WM_XBUTTONDOWN: down = true; [[fallthrough]];
    case WM_XBUTTONUP: button = HIWORD(m.mouseData) == XBUTTON1 ? 3 : 4; break;
    }
    if (button >= 0) {
        static const int kCodes[] = {VK_LBUTTON, VK_RBUTTON, VK_MBUTTON, VK_XBUTTON1, VK_XBUTTON2};
        if (down && active && g_waiting) {
            g_blockedButton[button] = true;
            NoteKey(kCodes[button]);
            return 1;
        }
        if (down && active && kCodes[button] != g_menuKey) {
            g_blockedButton[button] = true;
            Push({Event::Button, button, true, 0});
            return 1;
        }
        if (!down && g_blockedButton[button]) {
            g_blockedButton[button] = false;
            Push({Event::Button, button, false, 0});
            PostThreadMessageW(g_threadId, kUpdate, 0, 0);
            return 1;
        }
        return CallNextHookEx(nullptr, code, msg, lp);
    }
    if (!active) return CallNextHookEx(nullptr, code, msg, lp);

    if (msg == WM_MOUSEMOVE) {
        // The real cursor stays where the game keeps it, so each event is that position plus the movement.
        POINT now;
        if (GetCursorPos(&now)) {
            AcquireSRWLockExclusive(&g_lock);
            g_x += float(m.pt.x - now.x);
            g_y += float(m.pt.y - now.y);
            g_x = g_x < 0 ? 0 : g_x > float(g_width - 1) ? float(g_width - 1) : g_x;
            g_y = g_y < 0 ? 0 : g_y > float(g_height - 1) ? float(g_height - 1) : g_y;
            ReleaseSRWLockExclusive(&g_lock);
        }
    } else if (msg == WM_MOUSEWHEEL) {
        Push({Event::Wheel, 0, false, float(short(HIWORD(m.mouseData))) / WHEEL_DELTA});
    }
    return 1;
}

bool PassToWindows(const KBDLLHOOKSTRUCT& k) {
    if (int(k.vkCode) == g_menuKey) return !(g_typing && ForTyping(k.vkCode));
    switch (k.vkCode) {
    case kOffKey:
    case VK_SHIFT: case VK_LSHIFT: case VK_RSHIFT:
    case VK_CONTROL: case VK_LCONTROL: case VK_RCONTROL:
    case VK_MENU: case VK_LMENU: case VK_RMENU:
    case VK_LWIN: case VK_RWIN: case VK_SNAPSHOT: case VK_CAPITAL: case VK_NUMLOCK:
    case VK_VOLUME_MUTE: case VK_VOLUME_DOWN: case VK_VOLUME_UP:
        return true;
    }
    // Alt+Tab, Alt+F4, Ctrl+Esc, Windows key shortcuts
    auto held = [](int vk) { return (GetAsyncKeyState(vk) & 0x8000) != 0; };
    return (k.flags & LLKHF_ALTDOWN) || held(VK_LWIN) || held(VK_RWIN) || (k.vkCode == VK_ESCAPE && held(VK_CONTROL));
}

// What this key types on the person's keyboard layout, with the Shift and AltGr that are held now.
void TypeKey(BYTE vk, UINT scan) {
    auto held = [](int key) { return (GetAsyncKeyState(key) & 0x8000) != 0; };
    BYTE state[256] = {};
    if (held(VK_SHIFT)) state[VK_SHIFT] = 0x80;
    if (held(VK_CONTROL)) state[VK_CONTROL] = 0x80;
    if (held(VK_MENU)) state[VK_MENU] = 0x80;
    if (GetKeyState(VK_CAPITAL) & 1) state[VK_CAPITAL] = 1;
    HKL layout = GetKeyboardLayout(GetWindowThreadProcessId(g_target, nullptr));
    WCHAR text[8];
    int n = ToUnicodeEx(vk, scan, state, text, 8, 1 << 2, layout);  // bit 2: leave dead keys alone
    for (int i = 0; i < n; i++) if (text[i] >= 32) Push({Event::Text, text[i], true, 0});
}

LRESULT CALLBACK KeyHook(int code, WPARAM msg, LPARAM lp) {
    if (code != HC_ACTION) return CallNextHookEx(nullptr, code, msg, lp);
    const KBDLLHOOKSTRUCT& k = *reinterpret_cast<const KBDLLHOOKSTRUCT*>(lp);
    BYTE vk = BYTE(k.vkCode);
    LPARAM keyFlags = LPARAM(k.scanCode) << 16 | ((k.flags & LLKHF_EXTENDED) ? LPARAM(KF_EXTENDED) << 16 : 0);
    ImGuiKey key = ImGui_ImplWin32_KeyEventToImGuiKey(vk, keyFlags);

    if (k.flags & LLKHF_UP) {
        if (!g_blockedKey[vk]) return CallNextHookEx(nullptr, code, msg, lp);
        g_blockedKey[vk] = false;
        PostThreadMessageW(g_threadId, kUpdate, 0, 0);
        if (key != ImGuiKey_None) Push({Event::Key, key, false, 0});
        return 1;
    }
    // Held since it was chosen as the hotkey: this is not a new press of it.
    if (g_blockedKey[vk] && vk == g_menuKey) return 1;
    if (Active() && g_waiting && vk != VK_LWIN && vk != VK_RWIN && !(k.flags & LLKHF_ALTDOWN)) {
        g_blockedKey[vk] = true;
        NoteKey(vk);
        return 1;
    }
    if (!Active() || PassToWindows(k)) return CallNextHookEx(nullptr, code, msg, lp);

    g_blockedKey[vk] = true;
    if (key != ImGuiKey_None) Push({Event::Key, key, true, 0});
    TypeKey(vk, k.scanCode);
    return 1;
}

// In the game typing never arrived through the key hook, probably because the game uses DirectInput in this same process.
// So keys are read directly too. A key that the hook blocks never shows up here, so nothing is typed twice.
bool g_keysStart;  // the menu just opened: keys that are down now were not meant for it
void PollKeys() {
    static bool was[256];
    static ULONGLONG repeat[256];
    const bool active = Active(), start = g_keysStart;
    const ULONGLONG now = GetTickCount64();
    g_keysStart = false;
    for (int vk = VK_BACK; vk < 255; vk++) {
        switch (vk) {
        case kOffKey: case VK_LWIN: case VK_RWIN: case VK_SNAPSHOT: case VK_CAPITAL: case VK_NUMLOCK:
        case VK_SHIFT: case VK_CONTROL: case VK_MENU:
            continue;
        }
        if (vk >= VK_LSHIFT && vk <= VK_RMENU) continue;
        if (vk == g_menuKey && !(g_typing && ForTyping(vk))) { was[vk] = true; continue; }
        const SHORT state = GetAsyncKeyState(vk);
        const bool down = active && (state & 0x8000);
        if (start) { was[vk] = down; repeat[vk] = ~0ull; continue; }
        const bool pressed = active && !was[vk] && (down || (state & 1));  // bit 0: a press between two frames
        const UINT scan = MapVirtualKeyW(vk, MAPVK_VK_TO_VSC_EX);
        const LPARAM flags = LPARAM(scan & 0xFF) << 16 | (scan & 0xFF00 ? LPARAM(KF_EXTENDED) << 16 : 0);
        const ImGuiKey key = pressed || was[vk] != down ? ImGui_ImplWin32_KeyEventToImGuiKey(vk, flags) : ImGuiKey_None;
        if (pressed) {
            static bool told = false;
            if (!told) Log("Input: keys are read directly");
            told = true;
            if (key != ImGuiKey_None) Push({Event::Key, key, true, 0});
            repeat[vk] = now + 450;
        }
        if (pressed || (down && now >= repeat[vk])) {
            if (!pressed) repeat[vk] = now + 40;
            TypeKey(BYTE(vk), scan & 0xFF);
        }
        if (!down && (pressed || was[vk]) && key != ImGuiKey_None) Push({Event::Key, key, false, 0});
        was[vk] = down;
    }
}

// The same for a hotkey that is being set, with every key and button.
void PollWaiting() {
    static bool was[256];
    static bool waited;
    const bool active = Active(), start = !waited;
    waited = g_waiting != 0;
    if (!waited) return;
    for (int vk = 1; vk < 255; vk++) {
        if (vk == VK_CANCEL || vk == VK_SHIFT || vk == VK_CONTROL || vk == VK_MENU || vk == VK_LWIN || vk == VK_RWIN) continue;
        const SHORT state = GetAsyncKeyState(vk);
        const bool down = (state & 0x8000) != 0;
        if (!start && active && !was[vk] && (down || (state & 1))) NoteKey(vk);
        was[vk] = down;
    }
}

DWORD WINAPI Thread(LPVOID) {
    // Hook positions are in physical pixels, so GetCursorPos has to answer in those too.
    using SetContext = DPI_AWARENESS_CONTEXT(WINAPI*)(DPI_AWARENESS_CONTEXT);
    auto setContext = reinterpret_cast<SetContext>(
        reinterpret_cast<void*>(GetProcAddress(GetModuleHandleW(L"user32.dll"), "SetThreadDpiAwarenessContext")));
    if (setContext) setContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE);

    HMODULE self = nullptr;
    GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                       reinterpret_cast<LPCWSTR>(&MouseHook), &self);
    HHOOK mouse = nullptr, keys = nullptr;
    MSG m;
    while (GetMessageW(&m, nullptr, 0, 0) > 0) {
        if (m.message != kUpdate) { DispatchMessageW(&m); continue; }
        if (g_target && !mouse) {
            mouse = SetWindowsHookExW(WH_MOUSE_LL, MouseHook, self, 0);
            keys = SetWindowsHookExW(WH_KEYBOARD_LL, KeyHook, self, 0);
            if (!mouse || !keys) {
                Log("Input hooks failed: error %lu", GetLastError());
                InterlockedExchange(&g_refused, 1);
            }
        }
        // After the menu closes, stay only until every blocked key and button is up again.
        bool held = false;
        for (bool b : g_blockedKey) held |= b;
        for (bool b : g_blockedButton) held |= b;
        if (!g_target && !held) {
            if (mouse) UnhookWindowsHookEx(mouse);
            if (keys) UnhookWindowsHookEx(keys);
            mouse = keys = nullptr;
        }
    }
    return 0;
}

}  // namespace

bool Start() {
    HANDLE thread = CreateThread(nullptr, 0, Thread, nullptr, 0, &g_threadId);
    if (!thread) return false;
    CloseHandle(thread);
    return true;
}

void Capture(HWND hwnd) {
    RECT r = {};
    GetClientRect(hwnd, &r);
    AcquireSRWLockExclusive(&g_lock);
    g_events.clear();
    g_width = r.right;
    g_height = r.bottom;
    g_x = g_width / 2.0f;
    g_y = g_height / 2.0f;
    ReleaseSRWLockExclusive(&g_lock);
    g_target = hwnd;
    g_keysStart = true;
    PostThreadMessageW(g_threadId, kUpdate, 0, 0);
}

void Release() {
    g_target = nullptr;
    WaitForKey(false);
    g_typing = 0;
    PostThreadMessageW(g_threadId, kUpdate, 0, 0);
}

bool Working() { return !g_refused; }

void SetMenuKey(int vk) { InterlockedExchange(&g_menuKey, vk); }

bool ForTyping(int vk) {
    return vk > VK_XBUTTON2 && vk != VK_INSERT && vk != VK_PAUSE && vk != VK_SCROLL && !(vk >= VK_F1 && vk <= VK_F24);
}

void WaitForKey(bool wait) {
    InterlockedExchange(&g_waited, 0);
    InterlockedExchange(&g_waiting, wait);
}
bool WaitsForKey() { return g_waiting != 0; }
int TakeKey() { return int(InterlockedExchange(&g_waited, 0)); }

void KeyName(int vk, char* out, int size) {
    static const struct { int vk; const char* name; } kNames[] = {
        {VK_LBUTTON, "Left click"}, {VK_RBUTTON, "Right click"}, {VK_MBUTTON, "Middle click"}, {VK_XBUTTON1, "Mouse 4"}, {VK_XBUTTON2, "Mouse 5"},
        {VK_BACK, "Backspace"}, {VK_TAB, "Tab"}, {VK_RETURN, "Enter"}, {VK_PAUSE, "Pause"}, {VK_CAPITAL, "Caps Lock"}, {VK_ESCAPE, "Escape"},
        {VK_SPACE, "Space"}, {VK_PRIOR, "Page Up"}, {VK_NEXT, "Page Down"}, {VK_END, "End"}, {VK_HOME, "Home"}, {VK_LEFT, "Left"}, {VK_UP, "Up"},
        {VK_RIGHT, "Right"}, {VK_DOWN, "Down"}, {VK_SNAPSHOT, "Print Screen"}, {VK_INSERT, "Insert"}, {VK_DELETE, "Delete"}, {VK_APPS, "Menu key"},
        {VK_MULTIPLY, "Num *"}, {VK_ADD, "Num +"}, {VK_SUBTRACT, "Num -"}, {VK_DECIMAL, "Num ."}, {VK_DIVIDE, "Num /"}, {VK_NUMLOCK, "Num Lock"},
        {VK_SCROLL, "Scroll Lock"}, {VK_LSHIFT, "Left Shift"}, {VK_RSHIFT, "Right Shift"}, {VK_LCONTROL, "Left Ctrl"}, {VK_RCONTROL, "Right Ctrl"},
        {VK_LMENU, "Left Alt"}, {VK_RMENU, "Right Alt"}};
    for (const auto& n : kNames) if (n.vk == vk) { snprintf(out, size, "%s", n.name); return; }
    if (vk >= VK_F1 && vk <= VK_F24) { snprintf(out, size, "F%d", vk - VK_F1 + 1); return; }
    if (vk >= VK_NUMPAD0 && vk <= VK_NUMPAD9) { snprintf(out, size, "Num %d", vk - VK_NUMPAD0); return; }
    // What is printed on the key in the person's keyboard layout. The highest bit marks a dead key.
    HWND window = g_target;
    HKL layout = GetKeyboardLayout(window ? GetWindowThreadProcessId(window, nullptr) : 0);
    WCHAR text[2] = {WCHAR(MapVirtualKeyExW(vk, MAPVK_VK_TO_CHAR, layout) & 0x7FFF), 0};
    if (text[0] <= 32 || !WideCharToMultiByte(CP_UTF8, 0, text, -1, out, size, nullptr, nullptr)) snprintf(out, size, "Key %d", vk);
}

void Feed() {
    PollWaiting();
    if (g_waiting) g_keysStart = true;  // what is pressed now is only for the hotkey
    PollKeys();
    std::vector<Event> events;
    float x, y;
    RECT r = {};
    GetClientRect(g_target, &r);
    AcquireSRWLockExclusive(&g_lock);
    events.swap(g_events);
    if (r.right > 0 && r.bottom > 0) { g_width = r.right; g_height = r.bottom; }
    x = g_x;
    y = g_y;
    ReleaseSRWLockExclusive(&g_lock);

    ImGuiIO& io = ImGui::GetIO();
    InterlockedExchange(&g_typing, io.WantTextInput);
    io.AddMousePosEvent(x, y);
    io.AddKeyEvent(ImGuiMod_Shift, (GetAsyncKeyState(VK_SHIFT) & 0x8000) != 0);
    io.AddKeyEvent(ImGuiMod_Ctrl, (GetAsyncKeyState(VK_CONTROL) & 0x8000) != 0);
    io.AddKeyEvent(ImGuiMod_Alt, (GetAsyncKeyState(VK_MENU) & 0x8000) != 0);
    for (const Event& e : events) {
        switch (e.kind) {
        case Event::Button: io.AddMouseButtonEvent(e.code, e.down); break;
        case Event::Wheel: io.AddMouseWheelEvent(0, e.wheel); break;
        case Event::Key: io.AddKeyEvent(ImGuiKey(e.code), e.down); break;
        case Event::Text: io.AddInputCharacterUTF16(ImWchar16(e.code)); break;
        }
    }
}

}  // namespace input

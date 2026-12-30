// Internal trainer: hooks the swap chain's Present and draws an ImGui window there.
#include <windows.h>
#include <d3d11.h>
#include <dxgi1_2.h>
#include <initializer_list>

#include "MinHook.h"
#include "game/avatar.h"
#include "game/capture.h"
#include "game/fade.h"
#include "cheats/aim.h"
#include "cheats/camo.h"
#include "cheats/cheats.h"
#include "cheats/clock.h"
#include "cheats/moves.h"
#include "cheats/map.h"
#include "cheats/noclip.h"
#include "cheats/spawner.h"
#include "cheats/travel.h"
#include "game/entities.h"
#include "backends/imgui_impl_dx11.h"
#include "backends/imgui_impl_win32.h"
#include "imgui.h"
#include "imgui_internal.h"
#include "menu/configs.h"
#include "cheats/penetration.h"
#include "menu/crosshair.h"
#include "menu/hitmarker.h"
#include "menu/tracermark.h"
#include "menu/input.h"
#include "game/log.h"
#include "game/textures.h"
#include "game/sky.h"
#include "menu/hitsound.h"
#include "menu/account.h"
#include "menu/menu.h"
#include "game/shaders.h"
#include "cheats/visuals.h"
#include "cheats/damage.h"
#include "cheats/reticle.h"
#include "cheats/view.h"
#include "game/bound.h"
#include "game/perf.h"
#include "menu/custom.h"
#include "menu/widgets.h"

extern IMGUI_IMPL_API LRESULT ImGui_ImplWin32_WndProcHandler(HWND, UINT, WPARAM, LPARAM);

namespace {

using PresentFn = HRESULT(STDMETHODCALLTYPE*)(IDXGISwapChain*, UINT, UINT);
using Present1Fn = HRESULT(STDMETHODCALLTYPE*)(IDXGISwapChain1*, UINT, UINT, const DXGI_PRESENT_PARAMETERS*);

HMODULE g_self;
PresentFn g_present;
Present1Fn g_present1;
decltype(&SetCursorPos) g_setCursorPos;
decltype(&ClipCursor) g_clipCursor;
decltype(&GetRawInputData) g_getRawInputData;
decltype(&GetRawInputBuffer) g_getRawInputBuffer;

// Present and the window procedure can run on different threads and both use ImGui.
CRITICAL_SECTION g_lock;
struct Lock {
    Lock() { EnterCriticalSection(&g_lock); }
    ~Lock() { LeaveCriticalSection(&g_lock); }
};

volatile LONG g_open;
DWORD g_presentDepth;  // TLS slot: Present may call Present1 internally

HWND g_hwnd;
ID3D11Device* g_device;
void* volatile g_gamePSSetShader;  // from the game's own context, hooked by the main thread
void* volatile g_gameCSSetShader;
void* volatile g_gamePSSetViews;
ID3D11DeviceContext* g_context;
bool g_failed;

bool g_haveClip;  // the cursor clip the game wants, put back when the menu closes
RECT g_clip;

// ---------------------------------------------------------------- input

constexpr wchar_t kProcProperty[] = L"FarCry5TrainerWndProc";

// The original procedure is kept on the window itself, so ours can stay in place for good. An
// overlay may have wrapped it since, and taking it out would leave the overlay with a dead pointer.
LRESULT CallGame(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    WNDPROC game = WNDPROC(GetPropW(hwnd, kProcProperty));
    if (msg == WM_NCDESTROY) RemovePropW(hwnd, kProcProperty);
    if (IsWindowUnicode(hwnd)) return game ? CallWindowProcW(game, hwnd, msg, wp, lp) : DefWindowProcW(hwnd, msg, wp, lp);
    return game ? CallWindowProcA(game, hwnd, msg, wp, lp) : DefWindowProcA(hwnd, msg, wp, lp);
}

LRESULT CALLBACK HookedWndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    if (g_open && hwnd == g_hwnd) {
        bool mouseButton = (msg >= WM_LBUTTONDOWN && msg <= WM_MBUTTONDBLCLK) ||
                           (msg >= WM_XBUTTONDOWN && msg <= WM_XBUTTONDBLCLK);
        bool captured = (msg >= WM_MOUSEFIRST && msg <= WM_MOUSELAST) || (msg >= WM_KEYFIRST && msg <= WM_KEYLAST);
        // Captured input comes from input::Feed. Without it, buttons are polled, see PollInput.
        if (msg != WM_SETCURSOR && !(input::Working() ? captured : mouseButton)) {
            Lock lock;
            if (ImGui::GetCurrentContext()) ImGui_ImplWin32_WndProcHandler(hwnd, msg, wp, lp);
        }
        switch (msg) {
        case WM_SETCURSOR:
            if (LOWORD(lp) == HTCLIENT) { SetCursor(nullptr); return TRUE; }
            break;
        case WM_KEYDOWN: case WM_CHAR:
        case WM_MOUSEMOVE: case WM_MOUSEWHEEL: case WM_MOUSEHWHEEL:
        case WM_LBUTTONDOWN: case WM_LBUTTONDBLCLK:
        case WM_RBUTTONDOWN: case WM_RBUTTONDBLCLK:
        case WM_MBUTTONDOWN: case WM_MBUTTONDBLCLK:
        case WM_XBUTTONDOWN: case WM_XBUTTONDBLCLK:
            return 0;  // releases still go to the game, so that no key stays stuck
        }
    }
    return CallGame(hwnd, msg, wp, lp);
}

// Removes movement and presses from raw input but keeps releases.
void NeutraliseRawInput(RAWINPUT* in) {
    if (in->header.dwType == RIM_TYPEMOUSE) {
        in->data.mouse.usFlags = MOUSE_MOVE_RELATIVE;
        in->data.mouse.lLastX = in->data.mouse.lLastY = 0;
        in->data.mouse.usButtonFlags &= RI_MOUSE_LEFT_BUTTON_UP | RI_MOUSE_RIGHT_BUTTON_UP |
                                        RI_MOUSE_MIDDLE_BUTTON_UP | RI_MOUSE_BUTTON_4_UP | RI_MOUSE_BUTTON_5_UP;
        in->data.mouse.usButtonData = 0;
    } else if (in->header.dwType == RIM_TYPEKEYBOARD) {
        in->data.keyboard.Flags |= RI_KEY_BREAK;
        in->data.keyboard.Message = WM_KEYUP;
    }
}

UINT WINAPI HookedGetRawInputData(HRAWINPUT h, UINT cmd, LPVOID data, PUINT size, UINT header) {
    UINT r = g_getRawInputData(h, cmd, data, size, header);
    if (g_open && cmd == RID_INPUT && data && r != UINT(-1) && r > 0) NeutraliseRawInput(static_cast<RAWINPUT*>(data));
    return r;
}

UINT WINAPI HookedGetRawInputBuffer(PRAWINPUT data, PUINT size, UINT header) {
    UINT count = g_getRawInputBuffer(data, size, header);
    if (g_open && data && count != UINT(-1)) {
        BYTE* p = reinterpret_cast<BYTE*>(data);
        for (UINT i = 0; i < count; i++) {
            RAWINPUT* in = reinterpret_cast<RAWINPUT*>(p);
            p += (in->header.dwSize + 7) & ~7u;
            NeutraliseRawInput(in);
        }
    }
    return count;
}

BOOL WINAPI HookedSetCursorPos(int x, int y) {
    return g_open ? TRUE : g_setCursorPos(x, y);
}

BOOL WINAPI HookedClipCursor(const RECT* rect) {
    Lock lock;
    g_haveClip = rect != nullptr;
    if (rect) g_clip = *rect;
    return g_clipCursor(g_open ? nullptr : rect);
}

void SetOpen(bool open) {
    if (open) {
        g_haveClip = GetClipCursor(&g_clip) != FALSE;
        InterlockedExchange(&g_open, 1);
        g_clipCursor(nullptr);
        input::Capture(g_hwnd);
    } else {
        input::Release();
        InterlockedExchange(&g_open, 0);
        if (g_haveClip) g_clipCursor(&g_clip);
    }
    ImGui::GetIO().MouseDrawCursor = open;
    ImGui::GetIO().ClearInputKeys();
    ImGui::ClearActiveID();  // otherwise a text box stays active and End is taken as typing
}

// The mouse and hotkeys are polled because a game can turn off the normal window messages.
void PollInput() {
    static bool menuWas = false, offWas = false;
    bool focused = GetForegroundWindow() == g_hwnd;
    auto down = [&](int vk) { return focused && (GetAsyncKeyState(vk) & 0x8000) != 0; };

    const int menuKey = cheats::MenuKey();
    input::SetMenuKey(menuKey);
    bool menu = down(menuKey), off = down(input::kOffKey);
    const bool typing = g_open && ImGui::GetIO().WantTextInput;
    // The key that was just chosen as a hotkey can still be down.
    static bool waited = false;
    const bool waits = input::WaitsForKey();
    if (waits || waited) menuWas = menu, offWas = off;
    if (menu && !menuWas && !(typing && input::ForTyping(menuKey))) {
        shaders::SetSuspended(false);
        visuals::SetSuspended(false);
        cheats::SetSuspended(false);
        crosshair::SetSuspended(false);
        hitmarker::SetSuspended(false);
        hitsound::SetSuspended(false);
        textures::SetSuspended(false);
        sky::SetSuspended(false);
        avatar::SetSuspended(false);
        SetOpen(!g_open);
    }
    // Every other hotkey, once for each press.
    static const struct { float cheats::Settings::*key; void (*pressed)(); } kHotkeys[] = {
        {&cheats::Settings::thirdKey, cheats::ToggleThird}, {&cheats::Settings::hudKey, cheats::ToggleHud}, {&cheats::Settings::crosshairKey, crosshair::Toggle},
        {&cheats::Settings::noclipKey, cheats::ToggleNoclip},
        {&cheats::Settings::markerKey, [] { entities::TravelTo(entities::kToMarker); }}, {&cheats::Settings::lookKey, [] { entities::TravelTo(entities::kToCrosshair); }}, {&cheats::Settings::spawnKey, entities::SpawnNext}};
    static bool hotkeyWas[sizeof(kHotkeys) / sizeof(kHotkeys[0])];
    for (size_t i = 0; i < sizeof(kHotkeys) / sizeof(kHotkeys[0]); i++) {
        const int vk = int(cheats::settings.*kHotkeys[i].key);
        const bool now = vk > 0 && down(vk);
        if (now && !hotkeyWas[i] && !typing && !waits && !waited && vk != menuKey) kHotkeys[i].pressed();
        hotkeyWas[i] = now;
    }
    int aimKey = int(cheats::settings.aimKey);
    entities::AllowJumps(!g_open, down(VK_SPACE));
    entities::SteerNoclip(focused && !g_open, down(VK_CONTROL), down(VK_SHIFT), int(down('D')) - int(down('A')));
    entities::WatchSights(crosshair::Shown());
    entities::WatchWalls(crosshair::ShowsWalls());
    entities::SetReticle(crosshair::Shown() || crosshair::ShowsWalls() || hitmarker::Wanted(), crosshair::HidesGamesOwn());
    entities::WatchHits(hitmarker::Wanted() || hitsound::Wanted());
    hitsound::Poll();
    entities::AllowShooting(focused && !g_open);
    entities::HoldAim(focused && !g_open && (aimKey <= 0 || down(aimKey)));
    if (off && !offWas && !typing) {
        // The DLL and its hooks stay: another overlay may have hooked on top of them.
        if (g_open) SetOpen(false);
        shaders::SetPink(0);
        shaders::SetSuspended(true);
        visuals::SetSuspended(true);
        cheats::SetSuspended(true);
        crosshair::SetSuspended(true);
        hitmarker::SetSuspended(true);
        hitsound::SetSuspended(true);
        textures::SetSuspended(true);
        sky::SetSuspended(true);
        avatar::SetSuspended(true);
        Log("Switched off with End");
    }
    waited = waits;
    menuWas = menu;
    offWas = off;

    if (!g_open || input::Working()) return;
    ImGuiIO& io = ImGui::GetIO();
    POINT p;
    if (focused && GetCursorPos(&p) && ScreenToClient(g_hwnd, &p)) io.AddMousePosEvent(float(p.x), float(p.y));
    bool swapped = GetSystemMetrics(SM_SWAPBUTTON) != 0;
    io.AddMouseButtonEvent(0, down(swapped ? VK_RBUTTON : VK_LBUTTON));
    io.AddMouseButtonEvent(1, down(swapped ? VK_LBUTTON : VK_RBUTTON));
    io.AddMouseButtonEvent(2, down(VK_MBUTTON));
}

// ---------------------------------------------------------------- rendering

void ShutdownUi() {
    if (!ImGui::GetCurrentContext()) return;
    if (g_open) SetOpen(false);
    shaders::SetPink(0);
    shaders::Reset();
    visuals::Reset();
    textures::Reset();
    account::Reset();
    sky::Reset();
    avatar::Reset();
    ImGui_ImplDX11_Shutdown();
    ImGui_ImplWin32_Shutdown();
    ImGui::DestroyContext();
    g_context->Release();
    g_device->Release();
    g_context = nullptr;
    g_device = nullptr;
}

bool InitUi(IDXGISwapChain* chain, HWND hwnd) {
    if (FAILED(chain->GetDevice(IID_PPV_ARGS(&g_device)))) {
        Log("The swap chain has no D3D11 device. Is the game running in DirectX 11 mode?");
        g_failed = true;
        return false;
    }
    g_device->GetImmediateContext(&g_context);
    g_hwnd = hwnd;

    shaders::SetWindow(hwnd);
    ImGui::CreateContext();
    ImGuiIO& io = ImGui::GetIO();
    io.IniFilename = nullptr;
    io.ConfigFlags |= ImGuiConfigFlags_NoMouseCursorChange;
    ui::Setup(ImGui_ImplWin32_GetDpiScaleForHwnd(hwnd));
    ImGui_ImplWin32_Init(hwnd);
    ImGui_ImplDX11_Init(g_device, g_context);

    if (!GetPropW(hwnd, kProcProperty)) {
        bool wide = IsWindowUnicode(hwnd) != FALSE;
        LONG_PTR game = wide ? GetWindowLongPtrW(hwnd, GWLP_WNDPROC) : GetWindowLongPtrA(hwnd, GWLP_WNDPROC);
        SetPropW(hwnd, kProcProperty, HANDLE(game));
        if (wide) SetWindowLongPtrW(hwnd, GWLP_WNDPROC, LONG_PTR(HookedWndProc));
        else SetWindowLongPtrA(hwnd, GWLP_WNDPROC, LONG_PTR(HookedWndProc));
    }

    void** table = *reinterpret_cast<void***>(g_context);
    g_gamePSSetShader = table[9];
    g_gameCSSetShader = table[69];
    g_gamePSSetViews = table[8];
    Log("ImGui is ready on window %p", static_cast<void*>(hwnd));
    return true;
}

void Render(IDXGISwapChain* chain) {
    Lock lock;
    if (g_failed) return;

    DXGI_SWAP_CHAIN_DESC desc;
    if (FAILED(chain->GetDesc(&desc)) || !desc.OutputWindow || !IsWindowVisible(desc.OutputWindow)) return;

    if (ImGui::GetCurrentContext() && !IsWindow(g_hwnd)) ShutdownUi();  // the game recreated its window
    if (!ImGui::GetCurrentContext()) {
        if (!InitUi(chain, desc.OutputWindow)) return;
    } else {
        if (desc.OutputWindow != g_hwnd) {
            // The first window can be a splash screen, so follow the one in front.
            if (GetForegroundWindow() == desc.OutputWindow) {
                ShutdownUi();
            }
            return;
        }
        ID3D11Device* device = nullptr;
        if (FAILED(chain->GetDevice(IID_PPV_ARGS(&device)))) return;
        bool same = device == g_device;
        device->Release();
        if (!same) {  // the game recreated its device
            ShutdownUi();
            return;
        }
    }

    bound::wanted = cheats::settings.faster;
    perf::Frame(g_device, g_context, visuals::LastFrame().parts, cheats::settings.faster);
    perf::Scope cost(perf::kPresent);
    PollInput();
    shaders::Frame(g_device, g_context);
    capture::Frame(g_device, g_context);
    textures::Frame(g_device, g_context);
    sky::Frame(g_device, g_context);
    avatar::Frame(g_device, g_context);
    visuals::Frame(chain, g_device, g_context);
    bool watermark = cheats::ShowsWatermark();
    if (!g_open && !watermark && !crosshair::Shown() && !crosshair::ShowsWalls() && !hitmarker::Wanted()) return;

    // Made per frame, so we never hold the back buffer when the game resizes it.
    ID3D11Texture2D* buffer = nullptr;
    ID3D11RenderTargetView* target = nullptr;
    if (FAILED(chain->GetBuffer(0, IID_PPV_ARGS(&buffer)))) return;
    HRESULT hr = g_device->CreateRenderTargetView(buffer, nullptr, &target);
    buffer->Release();
    if (FAILED(hr)) return;

    ImGui_ImplDX11_NewFrame();
    ImGui_ImplWin32_NewFrame();
    if (g_open && input::Working()) input::Feed();
    ui::UseTheme(int(cheats::settings.theme), cheats::settings.bright);
    ui::FollowLight(int(cheats::settings.light), entities::GameHour());
    ImGui::NewFrame();
    crosshair::Draw();
    hitmarker::Draw();
    if (watermark || g_open) account::Frame(g_device, g_context);
    if (watermark) DrawWatermark();
    if (g_open) DrawMenu();
    ImGui::Render();

    ID3D11RenderTargetView* oldTargets[D3D11_SIMULTANEOUS_RENDER_TARGET_COUNT] = {};
    ID3D11DepthStencilView* oldDepth = nullptr;
    g_context->OMGetRenderTargets(D3D11_SIMULTANEOUS_RENDER_TARGET_COUNT, oldTargets, &oldDepth);
    g_context->OMSetRenderTargets(1, &target, nullptr);
    ImGui_ImplDX11_RenderDrawData(ImGui::GetDrawData());
    g_context->OMSetRenderTargets(D3D11_SIMULTANEOUS_RENDER_TARGET_COUNT, oldTargets, oldDepth);
    for (auto* t : oldTargets) if (t) t->Release();
    if (oldDepth) oldDepth->Release();
    target->Release();
}

struct PresentScope {
    ULONG_PTR depth = ULONG_PTR(TlsGetValue(g_presentDepth));
    PresentScope() { TlsSetValue(g_presentDepth, LPVOID(depth + 1)); }
    ~PresentScope() { TlsSetValue(g_presentDepth, LPVOID(depth)); }
};

// Capture programs (OBS, Discord) and overlays patch the start of Present after us, so they copy the
// picture before HookedPresent draws the menu. The game finds Present through the swap chain's table of
// methods, so with our function in the table we draw first, and the capture sees the finished picture.
PresentFn g_tablePresent;  // what the table held before
Present1Fn g_tablePresent1;

HRESULT STDMETHODCALLTYPE FirstPresent(IDXGISwapChain* chain, UINT sync, UINT flags) {
    PresentScope scope;
    if (scope.depth == 0 && !(flags & DXGI_PRESENT_TEST)) LogDrawn(), Render(chain);
    return g_tablePresent(chain, sync, flags);
}

HRESULT STDMETHODCALLTYPE FirstPresent1(IDXGISwapChain1* chain, UINT sync, UINT flags, const DXGI_PRESENT_PARAMETERS* params) {
    PresentScope scope;
    if (scope.depth == 0 && !(flags & DXGI_PRESENT_TEST)) LogDrawn(), Render(chain);
    return g_tablePresent1(chain, sync, flags, params);
}

template <class Fn> bool SwapInTable(void** slot, Fn detour, Fn& before) {
    DWORD old;
    if (!VirtualProtect(slot, sizeof(void*), PAGE_READWRITE, &old)) return false;
    before = reinterpret_cast<Fn>(*slot);
    InterlockedExchangePointer(slot, reinterpret_cast<void*>(detour));
    VirtualProtect(slot, sizeof(void*), old, &old);
    return true;
}

// Called from the patched Present. Coming here without passing the table first means that it isn't
// ours yet, or that another program put its own function there; that one is left alone.
void DrawBeforeCaptures(IDXGISwapChain* chain) {
    static LONG tried;
    if (InterlockedExchange(&tried, 1)) return;
    bool ok = SwapInTable(*reinterpret_cast<void***>(chain) + 8, &FirstPresent, g_tablePresent);
    IDXGISwapChain1* newer = nullptr;
    if (ok && SUCCEEDED(chain->QueryInterface(IID_PPV_ARGS(&newer)))) {
        if (g_present1) SwapInTable(*reinterpret_cast<void***>(newer) + 22, &FirstPresent1, g_tablePresent1);
        newer->Release();
    }
    Log(ok ? "The menu is drawn before captures" : "The menu can't be drawn before captures");
}

HRESULT STDMETHODCALLTYPE HookedPresent(IDXGISwapChain* chain, UINT sync, UINT flags) {
    PresentScope scope;
    if (scope.depth == 0 && !(flags & DXGI_PRESENT_TEST)) LogDrawn(), Render(chain), DrawBeforeCaptures(chain);
    return g_present(chain, sync, flags);
}

HRESULT STDMETHODCALLTYPE HookedPresent1(IDXGISwapChain1* chain, UINT sync, UINT flags, const DXGI_PRESENT_PARAMETERS* params) {
    PresentScope scope;
    if (scope.depth == 0 && !(flags & DXGI_PRESENT_TEST)) LogDrawn(), Render(chain), DrawBeforeCaptures(chain);
    return g_present1(chain, sync, flags, params);
}

// ---------------------------------------------------------------- shader hooks

using CreatePSFn = HRESULT(STDMETHODCALLTYPE*)(ID3D11Device*, const void*, SIZE_T, ID3D11ClassLinkage*, ID3D11PixelShader**);
using CreateCSFn = HRESULT(STDMETHODCALLTYPE*)(ID3D11Device*, const void*, SIZE_T, ID3D11ClassLinkage*, ID3D11ComputeShader**);
using PSSetFn = void(STDMETHODCALLTYPE*)(ID3D11DeviceContext*, ID3D11PixelShader*, ID3D11ClassInstance* const*, UINT);
using CSSetFn = void(STDMETHODCALLTYPE*)(ID3D11DeviceContext*, ID3D11ComputeShader*, ID3D11ClassInstance* const*, UINT);
CreatePSFn g_createPS;
using CreateSRVFn = HRESULT(STDMETHODCALLTYPE*)(ID3D11Device*, ID3D11Resource*, const D3D11_SHADER_RESOURCE_VIEW_DESC*, ID3D11ShaderResourceView**);
using SetViewsFn = void(STDMETHODCALLTYPE*)(ID3D11DeviceContext*, UINT, UINT, ID3D11ShaderResourceView* const*);
CreateSRVFn g_createSRV;
using CreateVSFn = HRESULT(STDMETHODCALLTYPE*)(ID3D11Device*, const void*, SIZE_T, ID3D11ClassLinkage*, ID3D11VertexShader**);
CreateCSFn g_createCS;
CreateVSFn g_createVS;

// Work done inside Present is ours or an overlay's, not the game's.
bool InPresent() { return TlsGetValue(g_presentDepth) != nullptr; }

HRESULT STDMETHODCALLTYPE HookedCreatePS(ID3D11Device* device, const void* code, SIZE_T size, ID3D11ClassLinkage* linkage, ID3D11PixelShader** out) {
    HRESULT hr = g_createPS(device, code, size, linkage, out);
    if (SUCCEEDED(hr) && out && !linkage && !InPresent()) {
        shaders::OnCreatePixel(*out, code, size);
        visuals::OnCreatePixel(*out);
        sky::OnCreatePixel(*out, code, size);
    }
    return hr;
}

HRESULT STDMETHODCALLTYPE HookedCreateCS(ID3D11Device* device, const void* code, SIZE_T size, ID3D11ClassLinkage* linkage, ID3D11ComputeShader** out) {
    HRESULT hr = g_createCS(device, code, size, linkage, out);
    if (SUCCEEDED(hr) && out && !linkage && !InPresent()) {
        shaders::OnCreateCompute(*out, code, size);
        visuals::OnCreateCompute(*out, code, size);
        sky::OnCreateCompute(*out, code, size);
    }
    return hr;
}

HRESULT STDMETHODCALLTYPE HookedCreateVS(ID3D11Device* device, const void* code, SIZE_T size, ID3D11ClassLinkage* linkage, ID3D11VertexShader** out) {
    HRESULT hr = g_createVS(device, code, size, linkage, out);
    if (SUCCEEDED(hr) && out && !InPresent()) {
        visuals::OnCreateVertex(*out, code, size);
        avatar::OnCreateVertex(*out, code, size);
    }
    return hr;
}

HRESULT STDMETHODCALLTYPE HookedCreateSRV(ID3D11Device* device, ID3D11Resource* resource, const D3D11_SHADER_RESOURCE_VIEW_DESC* desc, ID3D11ShaderResourceView** out) {
    HRESULT hr = g_createSRV(device, resource, desc, out);
    if (SUCCEEDED(hr) && out && *out && !InPresent()) textures::OnView(*out);
    return hr;
}

// Immediate and deferred contexts can use different functions, so each one gets its own slot.
constexpr int kSlots = 4;
void* g_psTarget[kSlots];
void* g_csTarget[kSlots];
PSSetFn g_psSet[kSlots];
CSSetFn g_csSet[kSlots];
void* g_viewsTarget[kSlots];
SetViewsFn g_setViews[kSlots];

template <int N>
void STDMETHODCALLTYPE HookedPSSet(ID3D11DeviceContext* context, ID3D11PixelShader* shader, ID3D11ClassInstance* const* classes, UINT count) {
    if (InPresent()) {
        g_psSet[N](context, shader, classes, count);
        return bound::SetPixel(context, shader);
    }
    shaders::OnSet(shader, count == 0, [&](ID3D11PixelShader* use, ID3D11Buffer* constants) {
        g_psSet[N](context, use, classes, count);
        bound::SetPixel(context, use);
        if (constants) context->PSSetConstantBuffers(kLookSlot, 1, &constants);
    });
}

// These only note what is set, see bound.
template <int Index, int Slot, typename Result, typename... Args>
struct NoteHook {
    static inline void* target;
    static inline Result(STDMETHODCALLTYPE* original)(ID3D11DeviceContext*, Args...);
    static Result STDMETHODCALLTYPE Detour(ID3D11DeviceContext* context, Args... args) {
        struct Note {
            ID3D11DeviceContext* context;
            ~Note() { Index == 33 || Index == 34 ? bound::SetTargets(context) : bound::Forget(context); }
        } note = {context};
        return original(context, args...);
    }
};
template <int Slot>
struct VertexHook {
    static inline void* target;
    static inline void(STDMETHODCALLTYPE* original)(ID3D11DeviceContext*, ID3D11VertexShader*, ID3D11ClassInstance* const*, UINT);
    static void STDMETHODCALLTYPE Detour(ID3D11DeviceContext* context, ID3D11VertexShader* shader, ID3D11ClassInstance* const* classes, UINT count) {
        original(context, shader, classes, count);
        bound::SetVertex(context, shader);
    }
};
template <typename H>
bool HookNote(void* target) {
    if (H::target || !target) return H::target != nullptr;
    H::target = target;
    MH_STATUS s = MH_CreateHook(target, reinterpret_cast<void*>(&H::Detour), reinterpret_cast<void**>(&H::original));
    if (s == MH_OK) s = MH_EnableHook(target);
    return s == MH_OK || s == MH_ERROR_ALREADY_CREATED;  // the same function for both kinds of contexts
}
template <int Slot>
bool HookNotes(void** t) {
    if (!t[12]) return true;  // there is no such context
    using View = ID3D11RenderTargetView* const*;
    bool ok = HookNote<VertexHook<Slot>>(t[11]);
    ok = HookNote<NoteHook<33, Slot, void, UINT, View, ID3D11DepthStencilView*>>(t[33]) && ok;
    ok = HookNote<NoteHook<34, Slot, void, UINT, View, ID3D11DepthStencilView*, UINT, UINT, ID3D11UnorderedAccessView* const*, const UINT*>>(t[34]) && ok;
    ok = HookNote<NoteHook<58, Slot, void, ID3D11CommandList*, BOOL>>(t[58]) && ok;
    ok = HookNote<NoteHook<110, Slot, void>>(t[110]) && ok;
    return HookNote<NoteHook<114, Slot, HRESULT, BOOL, ID3D11CommandList**>>(t[114]) && ok;
}

template <int N>
void STDMETHODCALLTYPE HookedCSSet(ID3D11DeviceContext* context, ID3D11ComputeShader* shader, ID3D11ClassInstance* const* classes, UINT count) {
    if (InPresent()) return g_csSet[N](context, shader, classes, count);
    shaders::OnSet(shader, count == 0, [&](ID3D11ComputeShader* use, ID3D11Buffer* constants) {
        g_csSet[N](context, use, classes, count);
        if (constants) context->CSSetConstantBuffers(kLookSlot, 1, &constants);
    });
}

template <int N>
void STDMETHODCALLTYPE HookedSetViews(ID3D11DeviceContext* context, UINT start, UINT count, ID3D11ShaderResourceView* const* views) {
    if (InPresent()) return g_setViews[N](context, start, count, views);
    textures::OnBind(count, views, [&](ID3D11ShaderResourceView* const* use) { g_setViews[N](context, start, count, use); });
}

using ClearDepthFn = void(STDMETHODCALLTYPE*)(ID3D11DeviceContext*, ID3D11DepthStencilView*, UINT, FLOAT, UINT8);
void* g_clearTarget[kSlots];
ClearDepthFn g_clearDepth[kSlots];
template <int N>
void STDMETHODCALLTYPE HookedClearDepth(ID3D11DeviceContext* context, ID3D11DepthStencilView* view, UINT flags, FLOAT depth, UINT8 stencil) {
    if (avatar::Active() && view && !InPresent()) avatar::OnClear(view);
    g_clearDepth[N](context, view, flags, depth, stencil);
}
constexpr ClearDepthFn kClearDetour[kSlots] = {HookedClearDepth<0>, HookedClearDepth<1>, HookedClearDepth<2>, HookedClearDepth<3>};

constexpr SetViewsFn kViewsDetour[kSlots] = {HookedSetViews<0>, HookedSetViews<1>, HookedSetViews<2>, HookedSetViews<3>};
constexpr PSSetFn kPSDetour[kSlots] = {HookedPSSet<0>, HookedPSSet<1>, HookedPSSet<2>, HookedPSSet<3>};
constexpr CSSetFn kCSDetour[kSlots] = {HookedCSSet<0>, HookedCSSet<1>, HookedCSSet<2>, HookedCSSet<3>};

template <typename Fn>
void HookSet(const char* name, void* target, void* (&targets)[kSlots], Fn (&originals)[kSlots], const Fn (&detours)[kSlots]) {
    if (!target) return;
    for (int i = 0; i < kSlots; i++) {
        if (targets[i] == target) return;
        if (targets[i]) continue;
        targets[i] = target;
        MH_STATUS s = MH_CreateHook(target, reinterpret_cast<void*>(detours[i]), reinterpret_cast<void**>(&originals[i]));
        if (s == MH_OK) s = MH_EnableHook(target);
        Log("Hook %s %d: %s", name, i, MH_StatusToString(s));
        return;
    }
}

// ---------------------------------------------------------------- draw hooks

// One hook per context method and slot. Index is the method's place in the context's table.
template <int Index, int Slot, typename... Args>
struct DrawHook {
    static inline void* target;
    static inline void(STDMETHODCALLTYPE* original)(ID3D11DeviceContext*, Args...);

    static void STDMETHODCALLTYPE Detour(ID3D11DeviceContext* context, Args... args) {
        constexpr bool kDispatch = Index == 41 || Index == 42;
        if (kDispatch && visuals::WantsDispatches() && !InPresent()) visuals::BeforeDispatch(context);
        if (!capture::Recording() || InPresent()) {
            if (!kDispatch) {
                if (InPresent() || !(sky::Active() || visuals::WantsDraws() || avatar::Active() || visuals::WaitsForHud())) return original(context, args...);
                bound::Draw draw(context);
                if (sky::Active() && sky::Hides(draw.Thing())) return;
                original(context, args...);
                perf::Scope cost(perf::kDraws);
                if (visuals::WantsDraws()) {
                    visuals::ModelDraw again(context, draw);  // the same model once more, into our own layer
                    if (again) original(context, args...);
                    if (again && again.Wires()) original(context, args...);
                }
                PresentScope ours;
                if (avatar::Active()) avatar::AfterDraw(context, draw);
                if (visuals::WaitsForHud()) visuals::AfterDraw(context, draw);
                return;
            }
            original(context, args...);
            if (kDispatch && sky::Active() && !InPresent()) {
                PresentScope ours;  // our shader is no business of the other hooks
                sky::Repaint again(context);
                if (again) original(context, args...);
            }
            return;
        }
        capture::Probe probe = kDispatch ? capture::BeforeDispatch(context) : capture::BeforeDraw(context, First(args...));
        original(context, args...);
        capture::AfterDraw(context, probe);
    }

    // The vertex or index count of a direct draw. Instanced and indirect draws count as 0.
    template <typename... Rest>
    static int First(UINT count, Rest...) { return Index == 12 || Index == 13 ? int(count) : 0; }
    template <typename... Rest>
    static int First(ID3D11Buffer*, Rest...) { return 0; }
    static int First() { return 0; }

    static void Install(void** table) {
        if (target || !table[Index]) return;
        target = table[Index];
        MH_STATUS s = MH_CreateHook(target, reinterpret_cast<void*>(&Detour), reinterpret_cast<void**>(&original));
        if (s == MH_OK) s = MH_EnableHook(target);
        if (s != MH_OK && s != MH_ERROR_ALREADY_CREATED) Log("Hook for context method %d failed: %s", Index, MH_StatusToString(s));
    }
};

template <int Slot>
void HookDraws(void** table) {
    DrawHook<12, Slot, UINT, UINT, INT>::Install(table);               // DrawIndexed
    DrawHook<13, Slot, UINT, UINT>::Install(table);                    // Draw
    DrawHook<20, Slot, UINT, UINT, UINT, INT, UINT>::Install(table);   // DrawIndexedInstanced
    DrawHook<21, Slot, UINT, UINT, UINT, UINT>::Install(table);        // DrawInstanced
    DrawHook<38, Slot>::Install(table);                                // DrawAuto
    DrawHook<39, Slot, ID3D11Buffer*, UINT>::Install(table);           // DrawIndexedInstancedIndirect
    DrawHook<40, Slot, ID3D11Buffer*, UINT>::Install(table);           // DrawInstancedIndirect
    DrawHook<41, Slot, UINT, UINT, UINT>::Install(table);              // Dispatch
    DrawHook<42, Slot, ID3D11Buffer*, UINT>::Install(table);           // DispatchIndirect
}

// ---------------------------------------------------------------- setup

struct Targets {
    void *present, *present1, *createVS, *createPS, *createCS, *createSRV, *psSet[2], *csSet[2];
    void* context[2][115];  // copies of the context tables, empty when there is no such context
};

// Throwaway objects share their method tables with the game's ones.
bool FindTargets(Targets& t) {
    auto create = reinterpret_cast<PFN_D3D11_CREATE_DEVICE_AND_SWAP_CHAIN>(
        GetProcAddress(GetModuleHandleW(L"d3d11.dll"), "D3D11CreateDeviceAndSwapChain"));
    if (!create) return false;

    HWND hwnd = CreateWindowExW(0, L"STATIC", L"", WS_OVERLAPPED, 0, 0, 64, 64, nullptr, nullptr, nullptr, nullptr);
    if (!hwnd) return false;
    DXGI_SWAP_CHAIN_DESC desc = {};
    desc.BufferCount = 1;
    desc.BufferDesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    desc.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    desc.OutputWindow = hwnd;
    desc.SampleDesc.Count = 1;
    desc.Windowed = TRUE;

    IDXGISwapChain* chain = nullptr;
    ID3D11Device* device = nullptr;
    HRESULT hr = E_FAIL;
    for (D3D_DRIVER_TYPE type : {D3D_DRIVER_TYPE_HARDWARE, D3D_DRIVER_TYPE_WARP}) {
        hr = create(nullptr, type, nullptr, 0, nullptr, 0, D3D11_SDK_VERSION, &desc, &chain, &device, nullptr, nullptr);
        if (SUCCEEDED(hr)) break;
    }
    if (SUCCEEDED(hr)) {
        t.present = (*reinterpret_cast<void***>(chain))[8];
        IDXGISwapChain1* chain1 = nullptr;
        if (SUCCEEDED(chain->QueryInterface(IID_PPV_ARGS(&chain1)))) {
            t.present1 = (*reinterpret_cast<void***>(chain1))[22];
            chain1->Release();
        }
        void** deviceTable = *reinterpret_cast<void***>(device);
        t.createSRV = deviceTable[7];
        t.createVS = deviceTable[12];
        t.createPS = deviceTable[15];
        t.createCS = deviceTable[18];
        ID3D11DeviceContext* contexts[2] = {};
        device->GetImmediateContext(&contexts[0]);
        device->CreateDeferredContext(0, &contexts[1]);
        for (int i = 0; i < 2; i++) {
            if (!contexts[i]) continue;
            void** table = *reinterpret_cast<void***>(contexts[i]);
            t.psSet[i] = table[9];
            t.csSet[i] = table[69];
            memcpy(t.context[i], table, sizeof(t.context[i]));
            contexts[i]->Release();
        }
        chain->Release();
        device->Release();
    } else {
        Log("Could not create the helper swap chain: 0x%08lX", static_cast<unsigned long>(hr));
    }
    DestroyWindow(hwnd);
    return SUCCEEDED(hr);
}

template <typename T>
bool Hook(const char* name, void* target, T* detour, T** original) {
    MH_STATUS s = target ? MH_CreateHook(target, reinterpret_cast<void*>(detour), reinterpret_cast<void**>(original))
                         : MH_ERROR_FUNCTION_NOT_FOUND;
    if (s != MH_OK) Log("Hook %s failed: %s", name, MH_StatusToString(s));
    return s == MH_OK;
}

bool Install() {
    for (int i = 0; !(GetModuleHandleW(L"d3d11.dll") && GetModuleHandleW(L"dxgi.dll")); i++) {
        if (i == 1200) { Log("The game did not load DirectX 11 within 2 minutes"); return false; }
        Sleep(100);
    }
    Targets t = {};
    if (!FindTargets(t)) return false;
    if (MH_Initialize() != MH_OK) { Log("MinHook did not start"); return false; }

    HMODULE user32 = GetModuleHandleW(L"user32.dll");
    auto address = [&](const char* name) { return reinterpret_cast<void*>(GetProcAddress(user32, name)); };
    bool ok = Hook("Present", t.present, &HookedPresent, &g_present) &&
              Hook("SetCursorPos", address("SetCursorPos"), &HookedSetCursorPos, &g_setCursorPos) &&
              Hook("ClipCursor", address("ClipCursor"), &HookedClipCursor, &g_clipCursor) &&
              Hook("GetRawInputData", address("GetRawInputData"), &HookedGetRawInputData, &g_getRawInputData) &&
              Hook("GetRawInputBuffer", address("GetRawInputBuffer"), &HookedGetRawInputBuffer, &g_getRawInputBuffer);
    if (t.present1) Hook("Present1", t.present1, &HookedPresent1, &g_present1);  // optional
    Hook("CreateShaderResourceView", t.createSRV, &HookedCreateSRV, &g_createSRV);
    Hook("CreateVertexShader", t.createVS, &HookedCreateVS, &g_createVS);
    Hook("CreatePixelShader", t.createPS, &HookedCreatePS, &g_createPS);
    Hook("CreateComputeShader", t.createCS, &HookedCreateCS, &g_createCS);
    if (!ok || MH_EnableHook(MH_ALL_HOOKS) != MH_OK) {
        MH_Uninitialize();
        Log("The hooks could not be installed");
        return false;
    }
    for (int i = 0; i < 2; i++) {
        HookSet("PSSetShader", t.psSet[i], g_psTarget, g_psSet, kPSDetour);
        HookSet("CSSetShader", t.csSet[i], g_csTarget, g_csSet, kCSDetour);
        HookSet("PSSetShaderResources", t.context[i][8], g_viewsTarget, g_setViews, kViewsDetour);
        HookSet("ClearDepthStencilView", t.context[i][53], g_clearTarget, g_clearDepth, kClearDetour);
    }
    const bool noted = HookNotes<0>(t.context[0]), alsoNoted = HookNotes<1>(t.context[1]);
    if (!noted || !alsoNoted) bound::Distrust();
    HookDraws<0>(t.context[0]);
    HookDraws<1>(t.context[1]);
    Log("Hooks installed");
    return true;
}

DWORD WINAPI Main(LPVOID) {
    LogInit(g_self);
    Log("Trainer loaded");
    LogCrashes();
    shaders::Load(g_self);
    capture::Load(g_self);
    camo::Load(g_self);
    visuals::Load(g_self);
    crosshair::Load(g_self);
    hitmarker::Load(g_self);
    tracermark::Load(g_self);
    custom::Load(g_self);
    hitsound::Load(g_self);
    textures::Load(g_self);
    sky::Load(g_self);
    avatar::Load(g_self);
    fade::Load(g_self);
    entities::SetMapFile(g_self);
    cheats::Load(g_self);
    configs::Load(g_self);
    if (!Install()) return 0;
    if (!input::Start()) Log("The input thread did not start");
    // Of its own, because the loop below can be stuck as well.
    if (HANDLE watch = CreateThread(nullptr, 0, [](LPVOID) -> DWORD { for (;; Sleep(500)) LogWhenStuck(); }, nullptr, 0, nullptr)) CloseHandle(watch);
    for (;;) {
        HookSet("game PSSetShader", g_gamePSSetShader, g_psTarget, g_psSet, kPSDetour);
        HookSet("game CSSetShader", g_gameCSSetShader, g_csTarget, g_csSet, kCSDetour);
        HookSet("game PSSetShaderResources", g_gamePSSetViews, g_viewsTarget, g_setViews, kViewsDetour);
        entities::Poll();
        Sleep(50);
    }
}

}  // namespace

BOOL WINAPI DllMain(HINSTANCE self, DWORD reason, LPVOID) {
    if (reason == DLL_PROCESS_ATTACH) {
        // The loader and the winmm.dll in the game's folder can both be in use. The first one wins.
        wchar_t once[64];
        swprintf(once, 64, L"Local\\FarCry5Trainer-%lu", GetCurrentProcessId());
        if (!CreateMutexW(nullptr, FALSE, once) || GetLastError() == ERROR_ALREADY_EXISTS) return FALSE;
        g_self = self;
        InitializeCriticalSection(&g_lock);
        g_presentDepth = TlsAlloc();
        if (g_presentDepth == TLS_OUT_OF_INDEXES) return FALSE;
        HANDLE thread = CreateThread(nullptr, 0, Main, nullptr, 0, nullptr);
        if (!thread) return FALSE;
        CloseHandle(thread);
    }
    return TRUE;
}

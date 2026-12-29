#include "account.h"

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <utility>
#include <vector>

#include "game/log.h"

namespace account {
namespace {

using TextFn = const char* (*)();
using GetPictureFn = int (*)(const char* account, int size, void** pixels, void* request);
using DropPictureFn = int (*)(void* pixels);
using ReadyFn = int (*)(void* request);
using ResultFn = int (*)(void* request, int* result);

constexpr UINT kSide = 128;       // the library's size number 1, which the game asks for too
constexpr int kSize = 1, kTries = 5;
constexpr ULONGLONG kNameAgain = 2000, kPictureAgain = 30000, kTooLong = 60000;

TextFn g_nameOf, g_accountOf;
GetPictureFn g_getPicture;
DropPictureFn g_dropPicture;
ReadyFn g_ready;
ResultFn g_result;

char g_name[64];
std::vector<uint8_t> g_pixels;    // kept for a new device
ID3D11ShaderResourceView* g_view;
bool g_tried;                     // to make the view

// The library writes here when it is done, so these have to stay where they are.
uint8_t g_request[64];
void* g_answer;
bool g_waits;
int g_tries;
ULONGLONG g_nameAsked, g_asked;

template <typename Fn>
bool Find(HMODULE library, const char* name, Fn& out) {
    out = reinterpret_cast<Fn>(reinterpret_cast<void*>(GetProcAddress(library, name)));
    return out != nullptr;
}

bool FindLibrary() {
    static bool found;
    if (found) return true;
    const HMODULE library = GetModuleHandleW(L"uplay_r1_loader64.dll");
    if (!library || !Find(library, "UPLAY_USER_GetNameUtf8", g_nameOf)) return false;
    if (!(Find(library, "UPLAY_USER_GetAccountIdUtf8", g_accountOf) && Find(library, "UPLAY_AVATAR_Get", g_getPicture) &&
          Find(library, "UPLAY_AVATAR_Release", g_dropPicture) && Find(library, "UPLAY_HasOverlappedOperationCompleted", g_ready) &&
          Find(library, "UPLAY_GetOverlappedOperationResult", g_result))) g_tries = kTries;
    return found = true;
}

void AskPicture(ULONGLONG now) {
    if (g_tries >= kTries || (g_asked && now - g_asked < kPictureAgain)) return;
    const char* own = g_accountOf();
    if (!own || !own[0]) return;
    static char id[128];
    snprintf(id, sizeof(id), "%s", own);
    g_asked = now;
    g_tries++;
    std::fill(std::begin(g_request), std::end(g_request), uint8_t(0));
    g_answer = nullptr;
    g_waits = (g_getPicture(id, kSize, &g_answer, g_request) & 0xff) != 0;
    if (!g_waits) Log("Account: Ubisoft Connect gives no picture");
}

void TakePicture(ULONGLONG now) {
    if (!(g_ready(g_request) & 0xff)) {
        if (now - g_asked < kTooLong) return;
        g_waits = false;
        g_tries = kTries;  // the library may still write to the request, so it is not used again
        Log("Account: the picture did not come");
        return;
    }
    g_waits = false;
    int result = -1;
    g_result(g_request, &result);
    if (result == 0 && g_answer) {
        const uint8_t* from = static_cast<const uint8_t*>(g_answer);
        g_pixels.assign(from, from + kSide * kSide * 4);
        for (size_t i = 0; i < g_pixels.size(); i += 4) {
            std::swap(g_pixels[i], g_pixels[i + 2]);  // blue comes first
            g_pixels[i + 3] = 255;
        }
        g_tried = false;
    }
    Log("Account: the picture is %s (%d)", g_pixels.empty() ? "missing" : "there", result);
    if (g_answer) g_dropPicture(g_answer);
    g_answer = nullptr;
}

void MakeView(ID3D11Device* device, ID3D11DeviceContext* context) {
    g_tried = true;
    D3D11_TEXTURE2D_DESC desc = {};
    desc.Width = desc.Height = kSide;
    desc.MipLevels = 0;
    desc.ArraySize = desc.SampleDesc.Count = 1;
    desc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    desc.BindFlags = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_RENDER_TARGET;
    desc.MiscFlags = D3D11_RESOURCE_MISC_GENERATE_MIPS;  // it is drawn much smaller
    ID3D11Texture2D* texture = nullptr;
    if (FAILED(device->CreateTexture2D(&desc, nullptr, &texture))) return;
    context->UpdateSubresource(texture, 0, nullptr, g_pixels.data(), kSide * 4, 0);
    if (SUCCEEDED(device->CreateShaderResourceView(texture, nullptr, &g_view))) context->GenerateMips(g_view);
    texture->Release();
}

}  // namespace

void Frame(ID3D11Device* device, ID3D11DeviceContext* context) {
    const ULONGLONG now = GetTickCount64();
    if (!g_name[0] && (!g_nameAsked || now - g_nameAsked > kNameAgain)) {
        g_nameAsked = now;
        if (!FindLibrary()) return;
        if (const char* own = g_nameOf()) snprintf(g_name, sizeof(g_name), "%s", own);
    }
    if (!g_name[0]) return;  // not signed in yet
    if (g_waits) TakePicture(now);
    else if (g_pixels.empty()) AskPicture(now);
    if (!g_view && !g_tried && !g_pixels.empty()) MakeView(device, context);
}

void Reset() {
    if (g_view) g_view->Release();
    g_view = nullptr;
    g_tried = false;
}

const char* Name() { return g_name; }
ID3D11ShaderResourceView* Picture() { return g_view; }

}  // namespace account

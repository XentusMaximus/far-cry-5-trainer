#include "sky.h"

#include "dxbc.h"
#include "log.h"
#include "picture.h"
#include "shaders.h"

#include <d3dcompiler.h>
#include <shellapi.h>
#include <wincodec.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <map>

namespace sky {
namespace {

constexpr UINT kLargest = 8192;
// Slots that the game's shader does not use.
constexpr UINT kPictureSlot = 20, kSamplerSlot = 10, kHowSlot = 12;

template <typename T>
void Drop(T*& p) { if (p) p->Release(); p = nullptr; }

SRWLOCK g_lock = SRWLOCK_INIT;  // guards what the game's threads use, down to the empty line
struct Shared { Shared() { AcquireSRWLockShared(&g_lock); } ~Shared() { ReleaseSRWLockShared(&g_lock); } };
struct Exclusive { Exclusive() { AcquireSRWLockExclusive(&g_lock); } ~Exclusive() { ReleaseSRWLockExclusive(&g_lock); } };
struct Painter { SkySlots slots; ID3D11ComputeShader* ours = nullptr; bool failed = false; };
std::map<uint64_t, Painter> g_painters;       // by the game's shader
std::map<uint64_t, SkyThing> g_things;
ID3D11ShaderResourceView* g_view;
ID3D11SamplerState* g_sampler;
ID3D11Buffer* g_how;

volatile LONG g_active, g_hideSun, g_hideClouds;
bool g_suspended;
UINT g_width;
bool g_half;
std::wstring g_file, g_folder;
float g_moved;       // degrees that the sky has rotated by itself
LONGLONG g_movedAt;  // time of the last step

SRWLOCK g_fileLock = SRWLOCK_INIT;  // guards these
struct FileLock { FileLock() { AcquireSRWLockExclusive(&g_fileLock); } ~FileLock() { ReleaseSRWLockExclusive(&g_fileLock); } };
std::string g_wanted, g_told;
std::vector<std::string> g_images;
picture::Pixels g_fresh;
bool g_freshHdr, g_again;  // g_again: the picture is needed once more, for a new device

// The buffers and the calculation of the direction are the game's own, see the reverse engineering notes.
constexpr char kShader[] = R"(
cbuffer Viewport : register(VIEWPORT) { float4 V[57]; };
cbuffer Atmosphere : register(ATMOSPHERE) { float4 A[5]; };
cbuffer Bruneton : register(BRUNETON) { float4 S[26]; };
cbuffer How : register(b12) { float turn, brightness, daylight, across, dome, leanSin, leanCos; };
StructuredBuffer<float4> Exposure : register(EXPOSURE);
Texture3D<float4> Scattering : register(SCATTERING);
Texture2D<float> Depth : register(DEPTH);
Texture2D<float> Mirror : register(MIRRORALPHA);
Texture2D<float4> Picture : register(t20);
SamplerState Around : register(s10);
RWTexture2D<float4> Scene : register(SCENE);
RWTexture2D<float4> Mirrored : register(MIRRORED);

float3 Direction(float2 at) {
    float4 p = float4(at.x * A[4].z * 2 - 1, 1 - at.y * A[4].w * 2, 0, 1);
    float3 to = float3(dot(p, A[0]), dot(p, A[1]), dot(p, A[2])) / dot(p, A[3]) - V[43].xyz;
    return normalize(to);
}
// How bright the game's own sky is some way up, at a right angle to the sun or the moon.
float3 Light(float height, float3 color) {
    float up = 0.6 * 6360.195;
    float3 at = float3(max(atan(3.65587 * max(height, -0.34202)) * 0.909091 + 0.814732, 0) * 0.484375 + 0.015625,
                       (sqrt(up * up + 764319.94) - up) * 0.001047 + 0.015625, 0.5);
    float3 v = Scattering.SampleLevel(Around, at, 0).rgb;
    v *= v; v *= v; v *= v;
    return v * 0.059683 * color;
}
[numthreads(8, 8, 1)]
void CS(uint3 id : SV_DispatchThreadID) {
    if (Depth.Load(int3(id.xy, 0)) > 0) return;
    float2 at = id.xy;
    float3 dir = Direction(at);
    float3 look = float3(dir.x, dir.y * leanCos + dir.z * leanSin, dir.z * leanCos - dir.y * leanSin);
    float down = acos(clamp(look.z, -1, 1)) / 3.14159265;
    float2 uv = float2(atan2(look.x, look.y) / 6.2831853 + 0.5 + turn, dome > 0 ? min(down * 2, 0.999) : down);
    // Texels per pixel, so that a large picture does not flicker.
    float texels = length(Direction(at + float2(1, 0)) - dir) * across / 6.2831853;
    float3 c = Picture.SampleLevel(Around, uv, max(0, log2(texels))).rgb;
    float exposure = Exposure[0].x;
    float level = 10;
    if (daylight > 0) level = 2.5 * dot(Light(S[16].z, S[17].rgb) + Light(S[14].z, S[15].rgb), float3(0.2126, 0.7152, 0.0722)) * exposure;
    c = clamp(c * level * brightness, 0.000061, 8192);
    float4 to = float4(c * V[56].y, dot(c, float3(0.2126, 0.7152, 0.0722)));
    Scene[id.xy] = to;
    // The half-size picture for reflections on water.
    if (!(id.x & 1) && !(id.y & 1)) {
        float3 m = to.rgb / (1 + 0.25 * dot(to.rgb, float3(0.3, 0.59, 0.11)));
        Mirrored[id.xy / 2] = float4(sqrt(saturate(m * 0.25)), Mirror.Load(int3(id.xy / 2, 0)));
    }
})";

ID3D11ComputeShader* Compile(ID3D11Device* device, const SkySlots& s) {
    char slots[9][8];
    const int numbers[9] = {s.viewport, s.atmosphere, s.bruneton, s.exposure, s.scattering, s.depth, s.mirrorAlpha, s.scene, s.mirrored};
    const char* const names[9] = {"VIEWPORT", "ATMOSPHERE", "BRUNETON", "EXPOSURE", "SCATTERING", "DEPTH", "MIRRORALPHA", "SCENE", "MIRRORED"};
    D3D_SHADER_MACRO macros[10] = {};
    for (int i = 0; i < 9; i++) {
        snprintf(slots[i], sizeof(slots[i]), "%c%d", i < 3 ? 'b' : i < 7 ? 't' : 'u', numbers[i]);
        macros[i] = {names[i], slots[i]};
    }
    ID3DBlob *code = nullptr, *errors = nullptr;
    ID3D11ComputeShader* out = nullptr;
    if (FAILED(D3DCompile(kShader, sizeof(kShader) - 1, nullptr, macros, nullptr, "CS", "cs_5_0", 0, 0, &code, &errors)) ||
        FAILED(device->CreateComputeShader(code->GetBufferPointer(), code->GetBufferSize(), nullptr, &out)))
        Log("Sky: the shader did not compile: %s", errors ? static_cast<const char*>(errors->GetBufferPointer()) : "?");
    Drop(code);
    Drop(errors);
    return out;
}

ID3D11ShaderResourceView* Upload(ID3D11Device* device, ID3D11DeviceContext* context, const picture::Pixels& p, bool hdr) {
    D3D11_TEXTURE2D_DESC d = {};
    d.Width = p.width;
    d.Height = p.height;
    d.ArraySize = d.SampleDesc.Count = 1;
    d.Format = hdr ? DXGI_FORMAT_R11G11B10_FLOAT : DXGI_FORMAT_R8G8B8A8_UNORM_SRGB;
    d.BindFlags = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_RENDER_TARGET;
    d.MiscFlags = D3D11_RESOURCE_MISC_GENERATE_MIPS;
    ID3D11Texture2D* texture = nullptr;
    ID3D11ShaderResourceView* view = nullptr;
    if (SUCCEEDED(device->CreateTexture2D(&d, nullptr, &texture)) && SUCCEEDED(device->CreateShaderResourceView(texture, nullptr, &view))) {
        context->UpdateSubresource(texture, 0, nullptr, p.rgba.data(), p.width * 4, 0);
        context->GenerateMips(view);
    }
    Drop(texture);
    return view;
}

bool EndsWith(const std::wstring& name, const wchar_t* end) {
    const size_t n = wcslen(end);
    return name.size() > n && !_wcsicmp(&name[name.size() - n], end);
}
bool IsPicture(const std::wstring& name) {
    for (const wchar_t* e : {L".png", L".jpg", L".jpeg", L".bmp", L".webp", L".tif", L".tiff", L".hdr", L".exr"}) if (EndsWith(name, e)) return true;
    return false;
}

// Lists the folder, and reads the chosen picture whenever it has changed.
DWORD WINAPI Reader(LPVOID) {
    IWICImagingFactory* factory = nullptr;
    if (FAILED(CoInitializeEx(nullptr, COINIT_MULTITHREADED)) ||
        FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&factory)))) {
        Log("Sky: Windows can't read pictures here");
        return 0;
    }
    std::string had;
    uint64_t written = 0;
    for (;; Sleep(300)) {
        std::string wanted;
        bool again;
        {
            FileLock lock;
            wanted = g_wanted;
            again = g_again;
            g_again = false;
        }
        std::vector<std::string> names;
        uint64_t now = 0;
        WIN32_FIND_DATAW found;
        HANDLE find = FindFirstFileW((g_folder + L"\\*").c_str(), &found);
        if (find != INVALID_HANDLE_VALUE) {
            do {
                if (found.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY || !IsPicture(found.cFileName)) continue;
                names.push_back(picture::Narrow(found.cFileName));
                if (names.back() == wanted) now = (uint64_t(found.ftLastWriteTime.dwHighDateTime) << 32 | found.ftLastWriteTime.dwLowDateTime) ^ found.nFileSizeLow;
            } while (FindNextFileW(find, &found));
            FindClose(find);
        }
        { FileLock lock; g_images = names; }
        if (wanted == had && now == written && !again) continue;
        had = wanted;
        written = now;
        std::string told;
        picture::Pixels p;
        bool hdr = false;
        if (now) {
            const std::wstring path = g_folder + L"\\" + picture::Wide(wanted);
            const bool exr = EndsWith(path, L".exr");
            hdr = exr || EndsWith(path, L".hdr");
            { FileLock lock; g_told = "Reading the picture..."; }
            if (!(exr ? picture::ReadExr(path, kLargest, p) : hdr ? picture::ReadHdr(path, kLargest, p) : picture::Read(factory, path, kLargest, p))) {
                p = {};
                told = hdr ? "IceWare can't read this file." : "Windows can't read this file as a picture.";
                written = 0;  // it may still be written, so it is tried again
            } else {
                const std::string size = std::to_string(p.width) + " x " + std::to_string(p.height);
                if (!hdr && picture::CrossToPanorama(p)) told = size + ", six sides of a cube.";
                else if (p.width >= p.height * 3) told = size + ", a panorama of the upper half.";
                else if (p.width >= p.height * 19 / 10 && p.width <= p.height * 21 / 10) told = size + ", a full panorama.";
                else told = size + ". This is not a panorama (twice as wide as high), so it will look stretched.";
            }
        } else if (!wanted.empty()) {
            told = "This file is not in the sky folder.";
        }
        FileLock lock;
        if (g_told != told) Log("Sky: %s: %s", wanted.c_str(), told.c_str());
        g_told = told;
        if (!p.rgba.empty() && wanted == g_wanted) {
            g_fresh = std::move(p);
            g_freshHdr = hdr;
        }
    }
}

// Lets the sky rotate by the time since the last frame, however many frames there are.
void Move() {
    LARGE_INTEGER now, second;
    QueryPerformanceCounter(&now);
    QueryPerformanceFrequency(&second);
    const double passed = std::min(double(now.QuadPart - g_movedAt) / double(second.QuadPart), 0.25);  // no leap after loading
    g_movedAt = now.QuadPart;
    g_moved = settings.rotates ? std::fmod(g_moved + float(passed) * settings.speed, 360.0f) : 0;
}

}  // namespace

Settings settings;

// ---------------------------------------------------------------- hooks

void OnCreateCompute(ID3D11ComputeShader* shader, const void* code, SIZE_T size) {
    SkySlots slots;
    if (!FindSkyPass(code, size, slots)) return;
    const uint64_t hash = shaders::HashOf(shader);
    Exclusive lock;
    if (g_painters.count(hash)) return;
    g_painters[hash].slots = slots;
    Log("Sky: the game paints it with cs %016llx", static_cast<unsigned long long>(hash));
}

void OnCreatePixel(ID3D11PixelShader* shader, const void* code, SIZE_T size) {
    const SkyThing thing = FindSkyThing(code, size);
    if (thing == SkyThing::kNone) return;
    const uint64_t hash = shaders::HashOf(shader);
    Exclusive lock;
    g_things[hash] = thing;
}

bool Active() { return g_active != 0; }

bool Hides(ID3D11DeviceContext* context) {
    if (!g_active || !(g_hideSun || g_hideClouds)) return false;
    ID3D11PixelShader* shader = nullptr;
    context->PSGetShader(&shader, nullptr, nullptr);
    if (!shader) return false;
    const uint64_t hash = shaders::HashOf(shader);
    shader->Release();
    Shared lock;
    const auto it = g_things.find(hash);
    return it != g_things.end() && (it->second == SkyThing::kClouds ? g_hideClouds : g_hideSun);
}

Repaint::Repaint(ID3D11DeviceContext* context) : m_context(context) {
    ID3D11ComputeShader* shader = nullptr;
    context->CSGetShader(&shader, nullptr, nullptr);
    if (!shader) return;
    const uint64_t hash = shaders::HashOf(shader);
    {
        Shared lock;
        const auto it = g_painters.find(hash);
        if (it == g_painters.end() || !it->second.ours || !g_view) { shader->Release(); return; }
        m_shader = shader;
        m_ours = it->second.ours;
        m_ours->AddRef();
        context->CSGetShaderResources(kPictureSlot, 1, &m_view);
        context->CSGetSamplers(kSamplerSlot, 1, &m_sampler);
        context->CSGetConstantBuffers(kHowSlot, 1, &m_constants);
        context->CSSetShaderResources(kPictureSlot, 1, &g_view);
        context->CSSetSamplers(kSamplerSlot, 1, &g_sampler);
        context->CSSetConstantBuffers(kHowSlot, 1, &g_how);
    }
    context->CSSetShader(m_ours, nullptr, 0);
}

Repaint::~Repaint() {
    if (!m_ours) return;
    m_context->CSSetShader(m_shader, nullptr, 0);
    m_context->CSSetShaderResources(kPictureSlot, 1, &m_view);
    m_context->CSSetSamplers(kSamplerSlot, 1, &m_sampler);
    m_context->CSSetConstantBuffers(kHowSlot, 1, &m_constants);
    Drop(m_shader);
    Drop(m_ours);
    Drop(m_view);
    Drop(m_sampler);
    Drop(m_constants);
}

// ---------------------------------------------------------------- once per frame

void Frame(ID3D11Device* device, ID3D11DeviceContext* context) {
    const bool wanted = settings.on && !g_suspended && !settings.file.empty();
    {
        FileLock lock;
        g_wanted = settings.on ? settings.file : std::string();
    }
    if (!wanted) {
        InterlockedExchange(&g_active, 0);
        return;
    }
    if (!g_how) {
        D3D11_BUFFER_DESC b = {32, D3D11_USAGE_DEFAULT, D3D11_BIND_CONSTANT_BUFFER, 0, 0, 0};
        D3D11_SAMPLER_DESC s = {};
        s.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR;
        s.AddressU = D3D11_TEXTURE_ADDRESS_WRAP;
        s.AddressV = s.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP;
        s.MaxLOD = D3D11_FLOAT32_MAX;
        ID3D11Buffer* how = nullptr;
        ID3D11SamplerState* sampler = nullptr;
        if (FAILED(device->CreateBuffer(&b, nullptr, &how)) || FAILED(device->CreateSamplerState(&s, &sampler))) { Drop(how); return; }
        Exclusive lock;
        g_how = how;
        g_sampler = sampler;
    }
    picture::Pixels fresh;
    bool hdr;
    {
        FileLock lock;
        fresh = std::move(g_fresh);
        g_fresh = {};
        hdr = g_freshHdr;
    }
    if (!fresh.rgba.empty()) {
        ID3D11ShaderResourceView *view = Upload(device, context, fresh, hdr), *old;
        if (!view) Log("Sky: the graphics card has no room for the picture");
        {
            Exclusive lock;
            old = g_view;
            g_view = view;
        }
        Drop(old);
        g_width = fresh.width;
        g_half = fresh.width >= fresh.height * 3;
    }
    std::vector<std::pair<uint64_t, SkySlots>> missing;
    {
        Shared lock;
        for (auto& p : g_painters) if (!p.second.ours && !p.second.failed) missing.emplace_back(p.first, p.second.slots);
    }
    for (auto& m : missing) {
        ID3D11ComputeShader* ours = Compile(device, m.second);
        Exclusive lock;
        g_painters[m.first].ours = ours;
        g_painters[m.first].failed = !ours;
    }
    Move();
    const float moved = settings.way % 2 ? -g_moved : g_moved;
    const float turn = settings.turn + (settings.way < 2 ? moved : 0);
    const float lean = (settings.tilt + (settings.way < 2 ? 0 : moved)) * 3.14159265f / 180;
    const float how[8] = {-turn / 360, settings.brightness, settings.daylight ? 1.0f : 0, float(g_width), g_half ? 1.0f : 0, std::sin(lean), std::cos(lean), 0};
    context->UpdateSubresource(g_how, 0, nullptr, how, 0, 0);
    InterlockedExchange(&g_hideSun, !settings.sun);
    InterlockedExchange(&g_hideClouds, !settings.clouds);
    InterlockedExchange(&g_active, g_view != nullptr);
}

void Reset() {
    InterlockedExchange(&g_active, 0);
    {
        Exclusive lock;
        for (auto& p : g_painters) { Drop(p.second.ours); p.second.failed = false; }
        Drop(g_view);
        Drop(g_sampler);
        Drop(g_how);
    }
    FileLock lock;
    g_again = true;
}

void SetSuspended(bool suspended) {
    g_suspended = suspended;
    if (suspended) InterlockedExchange(&g_active, 0);
}

// ---------------------------------------------------------------- menu and files

std::vector<std::string> Images() { FileLock lock; return g_images; }
std::string Told() { FileLock lock; return g_told; }

void OpenFolder() {
    // On a thread of its own, as this can take a moment and the game would stand still.
    auto open = [](void*) -> DWORD {
        ShellExecuteW(nullptr, L"open", g_folder.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
        return 0;
    };
    if (HANDLE thread = CreateThread(nullptr, 0, open, nullptr, 0, nullptr)) CloseHandle(thread);
}

void Save() {
    FILE* f = g_file.empty() ? nullptr : _wfopen(g_file.c_str(), L"w");
    if (!f) { Log("Could not write sky.ini"); return; }
    const Settings& s = settings;
    fprintf(f, "on %d\ndaylight %d\nsun %d\nclouds %d\nturn %.1f\ntilt %.1f\nrotates %d\nway %d\nspeed %.2f\nbrightness %.3f\nfile %s\n",
            s.on, s.daylight, s.sun, s.clouds, s.turn, s.tilt, s.rotates, s.way, s.speed, s.brightness, s.file.c_str());
    fclose(f);
}

void Load(HMODULE self) {
    wchar_t path[MAX_PATH];
    const DWORD n = GetModuleFileNameW(self, path, MAX_PATH);
    if (!n || n >= MAX_PATH) return;
    g_folder = path;
    g_folder.resize(g_folder.find_last_of(L'\\') + 1);
    g_file = g_folder + L"sky.ini";
    g_folder += L"sky";
    CreateDirectoryW(g_folder.c_str(), nullptr);
    if (FILE* f = _wfopen(g_file.c_str(), L"r")) {
        char line[900];
        while (fgets(line, sizeof(line), f)) {
            line[strcspn(line, "\r\n")] = 0;
            int on;
            float v;
            Settings& s = settings;
            if (sscanf(line, "on %d", &on) == 1) s.on = on != 0;
            if (sscanf(line, "daylight %d", &on) == 1) s.daylight = on != 0;
            if (sscanf(line, "sun %d", &on) == 1) s.sun = on != 0;
            if (sscanf(line, "clouds %d", &on) == 1) s.clouds = on != 0;
            if (sscanf(line, "turn %f", &v) == 1 && v >= 0 && v <= 360) s.turn = v;
            if (sscanf(line, "tilt %f", &v) == 1 && v >= -180 && v <= 180) s.tilt = v;
            if (sscanf(line, "rotates %d", &on) == 1) s.rotates = on != 0;
            if (sscanf(line, "way %d", &on) == 1 && on >= 0 && on <= 3) s.way = on;
            if (sscanf(line, "speed %f", &v) == 1 && v >= 0.1f && v <= 90) s.speed = v;
            if (sscanf(line, "brightness %f", &v) == 1 && v >= 0 && v <= 10) s.brightness = v;
            // Only a name, so that nothing outside of the folder is read.
            if (!strncmp(line, "file ", 5) && line[5] && !strpbrk(line + 5, "\\/:")) s.file = line + 5;
        }
        fclose(f);
    }
    if (HANDLE thread = CreateThread(nullptr, 0, Reader, nullptr, 0, nullptr)) CloseHandle(thread);
}

}  // namespace sky

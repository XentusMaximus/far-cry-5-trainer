#include "textures.h"

#include "capture.h"
#include "log.h"
#include "picture.h"

#include <d3dcompiler.h>
#include <shellapi.h>
#include <wincodec.h>

#include <algorithm>
#include <atomic>
#include <cstdio>
#include <cstring>
#include <map>
#include <memory>
#include <unordered_map>

namespace textures {
namespace {

constexpr UINT kSmall = 32;          // the mip for the checksum is the first one that is no larger than this
using picture::Narrow;
using picture::Wide;

constexpr UINT kLargestPicture = 4096, kLargestPlain = 2048, kPreview = 128;
constexpr int kLookAgain = 60;       // frames. The game may fill a texture only after making it
constexpr int kChecksPerFrame = 48;

template <typename T>
void Drop(T*& p) { if (p) p->Release(); p = nullptr; }

SRWLOCK g_lock = SRWLOCK_INIT;  // guards what the game's threads use: g_applied, Replacement::view, g_pending
struct Shared { Shared() { AcquireSRWLockShared(&g_lock); } ~Shared() { ReleaseSRWLockShared(&g_lock); } };
struct Exclusive { Exclusive() { AcquireSRWLockExclusive(&g_lock); } ~Exclusive() { ReleaseSRWLockExclusive(&g_lock); } };

// Our picture for one texture. The game can look at the same texture with and without sRGB, so there are two of them.
struct Replacement {
    ID3D11ShaderResourceView* view = nullptr;
    ID3D11ShaderResourceView* original = nullptr;  // only kept while the picture needs the game's alpha
    uint64_t hash = 0;
    bool srgb = false;
    int version = -1;  // of the file that it was made from
    UINT width = 0;    // of the original that the alpha came from
};
std::map<std::pair<uint64_t, bool>, std::unique_ptr<Replacement>> g_replacements;
std::unordered_map<void*, Replacement*> g_applied;  // by the game's view
// Almost no view is replaced, and the game sets very many. A bit that is not set here saves looking.
std::atomic<uint32_t> g_marks[2048];
volatile LONG g_active, g_wanted;  // there is something to show; there are rules, so new textures have to be checked

struct Check {
    ID3D11ShaderResourceView* view = nullptr;
    ID3D11Texture2D* copy = nullptr;
    UINT width = 0, height = 0;  // of the copied mip
    int due = 0;
    bool again = false;
};
std::vector<Check> g_pending;   // from the game's threads
std::vector<Check> g_checks;    // from here on only used in Frame
int g_frame;

struct Choice { std::string file; UINT width, height; bool seen; };
std::map<uint64_t, Choice> g_rules;
bool g_on = true, g_suspended;
std::wstring g_file, g_folder;

// ---- pictures, read by a thread of ours

using picture::Pixels;
struct Picture {
    Pixels fresh;       // not on the graphics card yet
    int version = 0;    // counts up whenever the file has changed
    bool failed = false;
    bool alpha = false;
    int shown = -1;     // the version of the textures below
    ID3D11ShaderResourceView *plain = nullptr, *srgb = nullptr;
};
struct Export { std::wstring path; std::string name; Pixels pixels; };
SRWLOCK g_fileLock = SRWLOCK_INIT;  // guards these
struct FileLock { FileLock() { AcquireSRWLockExclusive(&g_fileLock); } ~FileLock() { ReleaseSRWLockExclusive(&g_fileLock); } };
std::map<std::string, Picture> g_pictures;  // those that a rule uses
std::vector<std::string> g_images;
std::vector<Export> g_exports;
std::string g_told;

// ---- drawing

ID3D11Device* g_device;
ID3D11DeviceContext* g_deferred;
ID3D11VertexShader* g_vs;
ID3D11PixelShader* g_ps;
ID3D11SamplerState* g_sampler;
ID3D11Buffer* g_how;
ID3D11RasterizerState* g_raster;
bool g_failed;

struct Kept { Found found; ID3D11ShaderResourceView* view; };
std::vector<Clicked> g_clicked;
bool g_looking;
std::vector<Kept> g_kept;
std::vector<Found> g_picks;
uint64_t g_saveHash;

constexpr char kShader[] = R"(
Texture2D picture : register(t0);
Texture2D original : register(t1);
SamplerState smooth : register(s0);
cbuffer How : register(b0) { float alphaFrom, solid, grey, pad; };
void VS(uint i : SV_VertexID, out float4 p : SV_Position, out float2 uv : TEXCOORD) {
    uv = float2(i == 1 ? 2 : 0, i == 2 ? 2 : 0);
    p = float4(uv.x * 2 - 1, 1 - uv.y * 2, 0, 1);
}
float4 PS(float4 p : SV_Position, float2 uv : TEXCOORD) : SV_Target {
    float4 c = picture.Sample(smooth, uv);
    if (grey > 0) c.rgb = c.r;
    if (alphaFrom > 0) c.a = original.Sample(smooth, uv).a;
    if (solid > 0) c.a = 1;
    return c;
})";

struct Kind { UINT block, bytes; bool srgb, grey; };
// The formats that textures of things have. Everything else, such as light values, is left alone.
bool KindOf(DXGI_FORMAT format, Kind& kind) {
    switch (format) {
    case DXGI_FORMAT_R8G8B8A8_UNORM: case DXGI_FORMAT_B8G8R8A8_UNORM: case DXGI_FORMAT_B8G8R8X8_UNORM: kind = {1, 4, false, false}; return true;
    case DXGI_FORMAT_R8G8B8A8_UNORM_SRGB: case DXGI_FORMAT_B8G8R8A8_UNORM_SRGB: case DXGI_FORMAT_B8G8R8X8_UNORM_SRGB: kind = {1, 4, true, false}; return true;
    case DXGI_FORMAT_R8_UNORM: kind = {1, 1, false, true}; return true;
    case DXGI_FORMAT_R8G8_UNORM: kind = {1, 2, false, false}; return true;
    case DXGI_FORMAT_BC1_UNORM: kind = {4, 8, false, false}; return true;
    case DXGI_FORMAT_BC1_UNORM_SRGB: kind = {4, 8, true, false}; return true;
    case DXGI_FORMAT_BC2_UNORM: case DXGI_FORMAT_BC3_UNORM: case DXGI_FORMAT_BC7_UNORM: kind = {4, 16, false, false}; return true;
    case DXGI_FORMAT_BC2_UNORM_SRGB: case DXGI_FORMAT_BC3_UNORM_SRGB: case DXGI_FORMAT_BC7_UNORM_SRGB: kind = {4, 16, true, false}; return true;
    case DXGI_FORMAT_BC4_UNORM: kind = {4, 8, false, true}; return true;
    case DXGI_FORMAT_BC5_UNORM: kind = {4, 16, false, false}; return true;
    default: return false;
    }
}

// The texture behind a view, if it is one that can be replaced. The caller releases it.
ID3D11Texture2D* TextureOf(ID3D11ShaderResourceView* view, D3D11_TEXTURE2D_DESC& desc, Kind& kind) {
    D3D11_SHADER_RESOURCE_VIEW_DESC v;
    view->GetDesc(&v);
    if (v.ViewDimension != D3D11_SRV_DIMENSION_TEXTURE2D || !KindOf(v.Format, kind)) return nullptr;
    ID3D11Resource* resource = nullptr;
    view->GetResource(&resource);
    ID3D11Texture2D* texture = static_cast<ID3D11Texture2D*>(resource);
    texture->GetDesc(&desc);
    const UINT drawn = D3D11_BIND_RENDER_TARGET | D3D11_BIND_UNORDERED_ACCESS | D3D11_BIND_DEPTH_STENCIL;
    const UINT longest = std::max(desc.Width, desc.Height);
    if (desc.ArraySize == 1 && desc.SampleDesc.Count == 1 && !(desc.BindFlags & drawn) && desc.Usage != D3D11_USAGE_DYNAMIC &&
        longest >= 16 && (desc.MipLevels > 1 || longest <= kLargestPlain)) return texture;
    texture->Release();
    return nullptr;
}

// Copies the mip for the checksum to where it can be read.
bool StartCheck(ID3D11DeviceContext* context, Check& c) {
    D3D11_TEXTURE2D_DESC desc;
    Kind kind;
    ID3D11Texture2D* texture = TextureOf(c.view, desc, kind);
    if (!texture) return false;
    UINT mip = 0;
    while (mip + 1 < desc.MipLevels && (std::max(desc.Width, desc.Height) >> mip) > kSmall) mip++;
    c.width = std::max(1u, desc.Width >> mip);
    c.height = std::max(1u, desc.Height >> mip);
    D3D11_TEXTURE2D_DESC copy = {};
    copy.Width = (c.width + kind.block - 1) / kind.block * kind.block;
    copy.Height = (c.height + kind.block - 1) / kind.block * kind.block;
    copy.MipLevels = copy.ArraySize = copy.SampleDesc.Count = 1;
    copy.Format = desc.Format;
    copy.Usage = D3D11_USAGE_STAGING;
    copy.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    const bool ok = SUCCEEDED(g_device->CreateTexture2D(&copy, nullptr, &c.copy));
    if (ok) context->CopySubresourceRegion(c.copy, 0, 0, 0, 0, texture, mip, nullptr);
    texture->Release();
    return ok;
}

// False when it is not ready. The hash is 0 for a texture of one plain color: many share those, so they can't be told apart.
bool FinishCheck(ID3D11DeviceContext* context, const Check& c, bool wait, uint64_t& hash) {
    D3D11_MAPPED_SUBRESOURCE m;
    const HRESULT hr = context->Map(c.copy, 0, D3D11_MAP_READ, wait ? 0 : UINT(D3D11_MAP_FLAG_DO_NOT_WAIT), &m);
    if (hr == DXGI_ERROR_WAS_STILL_DRAWING) return false;
    hash = 0;
    if (FAILED(hr)) return true;
    D3D11_SHADER_RESOURCE_VIEW_DESC v;
    c.view->GetDesc(&v);
    Kind kind = {1, 4, false, false};
    KindOf(v.Format, kind);
    const UINT across = (c.width + kind.block - 1) / kind.block, down = (c.height + kind.block - 1) / kind.block;
    const uint8_t* first = static_cast<const uint8_t*>(m.pData);
    uint64_t h = 14695981039346656037ull;
    auto add = [&](uint8_t byte) { h = (h ^ byte) * 1099511628211ull; };
    bool plain = true;
    for (UINT y = 0; y < down; y++) {
        const uint8_t* row = first + size_t(y) * m.RowPitch;
        for (UINT x = 0; x < across; x++) plain = plain && !memcmp(row + x * kind.bytes, first, kind.bytes);
        for (UINT i = 0; i < across * kind.bytes; i++) add(row[i]);
    }
    context->Unmap(c.copy, 0);
    for (UINT n : {c.width, c.height, kind.block, kind.bytes}) add(uint8_t(n));
    if (!plain) hash = h ? h : 1;
    return true;
}

uint32_t MarkOf(const void* view) {
    const uint64_t n = (uint64_t(uintptr_t(view)) >> 4) * 0x9E3779B97F4A7C15ull;
    return uint32_t(n >> 48);
}
bool Marked(const void* view) {
    const uint32_t mark = MarkOf(view);
    return g_marks[mark >> 5].load(std::memory_order_relaxed) >> (mark & 31) & 1;
}

// ---------------------------------------------------------------- drawing

bool Init(ID3D11Device* device) {
    if (g_device) return !g_failed;
    g_device = device;
    device->AddRef();
    auto compile = [](const char* entry, const char* model) {
        ID3DBlob *code = nullptr, *errors = nullptr;
        if (FAILED(D3DCompile(kShader, sizeof(kShader) - 1, nullptr, nullptr, nullptr, entry, model, 0, 0, &code, &errors)))
            Log("Textures: the shader did not compile: %s", errors ? static_cast<const char*>(errors->GetBufferPointer()) : "?");
        Drop(errors);
        return code;
    };
    ID3DBlob *vs = compile("VS", "vs_5_0"), *ps = compile("PS", "ps_5_0");
    D3D11_SAMPLER_DESC sampler = {};
    sampler.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR;
    sampler.AddressU = sampler.AddressV = sampler.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP;
    sampler.MaxLOD = D3D11_FLOAT32_MAX;
    D3D11_BUFFER_DESC how = {16, D3D11_USAGE_DEFAULT, D3D11_BIND_CONSTANT_BUFFER, 0, 0, 0};
    D3D11_RASTERIZER_DESC raster = {};
    raster.FillMode = D3D11_FILL_SOLID;
    raster.CullMode = D3D11_CULL_NONE;
    const bool ok = vs && ps && SUCCEEDED(device->CreateVertexShader(vs->GetBufferPointer(), vs->GetBufferSize(), nullptr, &g_vs)) &&
                    SUCCEEDED(device->CreatePixelShader(ps->GetBufferPointer(), ps->GetBufferSize(), nullptr, &g_ps)) &&
                    SUCCEEDED(device->CreateSamplerState(&sampler, &g_sampler)) && SUCCEEDED(device->CreateBuffer(&how, nullptr, &g_how)) &&
                    SUCCEEDED(device->CreateRasterizerState(&raster, &g_raster)) && SUCCEEDED(device->CreateDeferredContext(0, &g_deferred));
    Drop(vs);
    Drop(ps);
    if (!ok) Log("Textures: the graphics card could not be set up for this, so textures stay as they are");
    g_failed = !ok;
    return ok;
}

struct Draw {
    ID3D11ShaderResourceView *picture = nullptr, *original = nullptr;
    UINT width = 0, height = 0;
    bool mips = false, srgb = false, plainView = false;  // plainView: the result is looked at without sRGB
    bool solid = false, grey = false;
};
// Draws a picture into a new texture of ours. A command list keeps the state of the game's context as it was.
ID3D11ShaderResourceView* Make(ID3D11DeviceContext* context, const Draw& d) {
    D3D11_TEXTURE2D_DESC desc = {};
    desc.Width = d.width;
    desc.Height = d.height;
    desc.MipLevels = d.mips ? 0 : 1;
    desc.ArraySize = desc.SampleDesc.Count = 1;
    desc.Format = DXGI_FORMAT_R8G8B8A8_TYPELESS;
    desc.BindFlags = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE;
    desc.MiscFlags = d.mips ? D3D11_RESOURCE_MISC_GENERATE_MIPS : 0;
    const DXGI_FORMAT format = d.srgb ? DXGI_FORMAT_R8G8B8A8_UNORM_SRGB : DXGI_FORMAT_R8G8B8A8_UNORM;
    D3D11_RENDER_TARGET_VIEW_DESC target = {};
    target.Format = format;
    target.ViewDimension = D3D11_RTV_DIMENSION_TEXTURE2D;
    D3D11_SHADER_RESOURCE_VIEW_DESC view = {};
    view.Format = d.plainView ? DXGI_FORMAT_R8G8B8A8_UNORM : format;
    view.ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D;
    view.Texture2D.MipLevels = UINT(-1);
    ID3D11Texture2D* texture = nullptr;
    ID3D11RenderTargetView* rtv = nullptr;
    ID3D11ShaderResourceView* out = nullptr;
    bool ok = SUCCEEDED(g_device->CreateTexture2D(&desc, nullptr, &texture)) && SUCCEEDED(g_device->CreateRenderTargetView(texture, &target, &rtv)) &&
              SUCCEEDED(g_device->CreateShaderResourceView(texture, &view, &out));
    if (ok) {
        const float how[4] = {d.original ? 1.0f : 0, d.solid ? 1.0f : 0, d.grey ? 1.0f : 0, 0};
        const D3D11_VIEWPORT port = {0, 0, float(d.width), float(d.height), 0, 1};
        ID3D11ShaderResourceView* const views[2] = {d.picture, d.original};
        ID3D11DeviceContext* c = g_deferred;
        c->ClearState();
        c->UpdateSubresource(g_how, 0, nullptr, how, 0, 0);
        c->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        c->VSSetShader(g_vs, nullptr, 0);
        c->PSSetShader(g_ps, nullptr, 0);
        c->PSSetShaderResources(0, 2, views);
        c->PSSetSamplers(0, 1, &g_sampler);
        c->PSSetConstantBuffers(0, 1, &g_how);
        c->RSSetState(g_raster);
        c->RSSetViewports(1, &port);
        c->OMSetRenderTargets(1, &rtv, nullptr);
        c->Draw(3, 0);
        c->OMSetRenderTargets(0, nullptr, nullptr);
        if (d.mips) c->GenerateMips(out);
        ID3D11CommandList* list = nullptr;
        ok = SUCCEEDED(c->FinishCommandList(FALSE, &list));
        if (ok) context->ExecuteCommandList(list, TRUE);
        Drop(list);
    }
    if (!ok) Drop(out);
    Drop(rtv);
    Drop(texture);
    return out;
}

bool Upload(Picture& p) {  // needs the lock of the files
    const Pixels& x = p.fresh;
    D3D11_TEXTURE2D_DESC desc = {};
    desc.Width = x.width;
    desc.Height = x.height;
    desc.MipLevels = desc.ArraySize = desc.SampleDesc.Count = 1;
    desc.Format = DXGI_FORMAT_R8G8B8A8_TYPELESS;
    desc.Usage = D3D11_USAGE_IMMUTABLE;
    desc.BindFlags = D3D11_BIND_SHADER_RESOURCE;
    const D3D11_SUBRESOURCE_DATA data = {x.rgba.data(), x.width * 4, 0};
    ID3D11Texture2D* texture = nullptr;
    Drop(p.plain);
    Drop(p.srgb);
    D3D11_SHADER_RESOURCE_VIEW_DESC view = {};
    view.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    view.ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D;
    view.Texture2D.MipLevels = 1;
    bool ok = SUCCEEDED(g_device->CreateTexture2D(&desc, &data, &texture)) && SUCCEEDED(g_device->CreateShaderResourceView(texture, &view, &p.plain));
    view.Format = DXGI_FORMAT_R8G8B8A8_UNORM_SRGB;
    ok = ok && SUCCEEDED(g_device->CreateShaderResourceView(texture, &view, &p.srgb));
    Drop(texture);
    p.alpha = x.alpha;
    p.fresh = {};
    p.shown = p.version;
    if (!ok) { Drop(p.plain); Drop(p.srgb); p.failed = true; }
    return ok;
}

// Brings our picture for a texture up to date with its rule and the file.
void Renew(ID3D11DeviceContext* context, Replacement& r) {
    const auto rule = g_rules.find(r.hash);
    ID3D11ShaderResourceView *made = nullptr, *old = nullptr;
    int version = -1;
    if (rule != g_rules.end()) {
        FileLock lock;
        const auto it = g_pictures.find(rule->second.file);
        if (it == g_pictures.end()) return;  // the thread has not come to it yet
        Picture& p = it->second;
        if (p.shown != p.version && !p.fresh.rgba.empty()) Upload(p);
        if (!p.plain) return;
        version = p.shown;
        if (version == r.version && r.view) return;
        D3D11_TEXTURE2D_DESC desc = {};
        ID3D11Resource* resource = nullptr;
        p.plain->GetResource(&resource);
        static_cast<ID3D11Texture2D*>(resource)->GetDesc(&desc);
        resource->Release();
        Draw d;
        d.picture = r.srgb ? p.srgb : p.plain;
        d.original = p.alpha ? nullptr : r.original;
        d.width = desc.Width;
        d.height = desc.Height;
        d.mips = true;
        d.srgb = r.srgb;
        made = Make(context, d);
        if (!made) { version = r.version = p.shown; return; }
    } else if (!r.view) {
        return;
    }
    {
        Exclusive lock;
        old = r.view;
        r.view = made;
        r.version = version;
    }
    Drop(old);
}

void Apply(ID3D11ShaderResourceView* view, uint64_t hash) {
    D3D11_TEXTURE2D_DESC desc;
    Kind kind;
    ID3D11Texture2D* texture = TextureOf(view, desc, kind);
    if (!texture) return;
    texture->Release();
    auto& slot = g_replacements[{hash, kind.srgb}];
    if (!slot) {
        slot = std::make_unique<Replacement>();
        slot->hash = hash;
        slot->srgb = kind.srgb;
    }
    if (desc.Width > slot->width) {  // a sharper copy for the alpha
        view->AddRef();
        Drop(slot->original);
        slot->original = view;
        slot->width = desc.Width;
        slot->version = -1;
    }
    const auto rule = g_rules.find(hash);
    if (rule != g_rules.end() && !rule->second.seen) {
        rule->second.seen = true;
        Log("Textures: %016llx is now %s", static_cast<unsigned long long>(hash), rule->second.file.c_str());
    }
    Exclusive lock;
    g_applied[view] = slot.get();
    const uint32_t mark = MarkOf(view);
    g_marks[mark >> 5].fetch_or(1u << (mark & 31), std::memory_order_relaxed);
}

void UpdateActive() {
    InterlockedExchange(&g_wanted, !g_rules.empty());
    InterlockedExchange(&g_active, g_on && !g_suspended && !g_rules.empty() && !g_failed);
}

// ---------------------------------------------------------------- files

bool IsPicture(const std::wstring& name) {
    const size_t dot = name.find_last_of(L'.');
    if (dot == std::wstring::npos) return false;
    for (const wchar_t* e : {L".png", L".jpg", L".jpeg", L".bmp", L".dds", L".webp", L".tif", L".tiff", L".gif"}) if (!_wcsicmp(&name[dot], e)) return true;
    return false;
}

bool Write(IWICImagingFactory* factory, const Export& e) {
    IWICStream* stream = nullptr;
    IWICBitmapEncoder* encoder = nullptr;
    IWICBitmapFrameEncode* frame = nullptr;
    const Pixels& p = e.pixels;
    WICPixelFormatGUID format = GUID_WICPixelFormat32bppBGRA;
    std::vector<uint8_t> bgra = p.rgba;
    for (size_t i = 0; i + 3 < bgra.size(); i += 4) std::swap(bgra[i], bgra[i + 2]);
    const bool ok = SUCCEEDED(factory->CreateStream(&stream)) && SUCCEEDED(stream->InitializeFromFilename(e.path.c_str(), GENERIC_WRITE)) &&
                    SUCCEEDED(factory->CreateEncoder(GUID_ContainerFormatPng, nullptr, &encoder)) &&
                    SUCCEEDED(encoder->Initialize(stream, WICBitmapEncoderNoCache)) && SUCCEEDED(encoder->CreateNewFrame(&frame, nullptr)) &&
                    SUCCEEDED(frame->Initialize(nullptr)) && SUCCEEDED(frame->SetSize(p.width, p.height)) &&
                    SUCCEEDED(frame->SetPixelFormat(&format)) && format == GUID_WICPixelFormat32bppBGRA &&
                    SUCCEEDED(frame->WritePixels(p.height, p.width * 4, UINT(bgra.size()), bgra.data())) &&
                    SUCCEEDED(frame->Commit()) && SUCCEEDED(encoder->Commit());
    Drop(frame);
    Drop(encoder);
    Drop(stream);
    return ok;
}

// Lists the folder, and reads the pictures that are in use whenever they have changed.
DWORD WINAPI Reader(LPVOID) {
    IWICImagingFactory* factory = nullptr;
    if (FAILED(CoInitializeEx(nullptr, COINIT_MULTITHREADED)) ||
        FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&factory)))) {
        Log("Textures: Windows can't read pictures here");
        return 0;
    }
    std::map<std::string, uint64_t> read;  // when the file that was read had been written
    for (;; Sleep(300)) {
        std::map<std::string, uint64_t> there;
        std::vector<std::string> names;
        WIN32_FIND_DATAW found;
        HANDLE find = FindFirstFileW((g_folder + L"\\*").c_str(), &found);
        if (find != INVALID_HANDLE_VALUE) {
            do {
                if (found.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY || !IsPicture(found.cFileName)) continue;
                const std::string name = Narrow(found.cFileName);
                names.push_back(name);
                there[name] = (uint64_t(found.ftLastWriteTime.dwHighDateTime) << 32 | found.ftLastWriteTime.dwLowDateTime) ^ found.nFileSizeLow;
            } while (FindNextFileW(find, &found));
            FindClose(find);
        }
        std::vector<std::pair<std::string, bool>> wanted;  // with whether it was read for this device
        std::vector<Export> exports;
        {
            FileLock lock;
            g_images = names;
            for (const auto& p : g_pictures) wanted.emplace_back(p.first, p.second.version > 0);
            exports.swap(g_exports);
        }
        for (const auto& want : wanted) {
            const std::string& name = want.first;
            const auto file = there.find(name);
            if (file == there.end()) {
                FileLock lock;
                if (read.erase(name) || !g_pictures[name].plain) g_pictures[name].failed = true;
                continue;
            }
            const auto before = read.find(name);
            if (want.second && before != read.end() && before->second == file->second) continue;
            Pixels pixels;
            const bool ok = picture::Read(factory, g_folder + L"\\" + Wide(name), kLargestPicture, pixels);
            FileLock lock;
            Picture& p = g_pictures[name];
            // It may still be written, so it is tried again. That is only said once.
            if (!ok && !p.failed) Log("Textures: %s could not be read as a picture", name.c_str());
            p.failed = !ok;
            if (!ok) continue;
            read[name] = file->second;
            p.fresh = std::move(pixels);
            p.version++;
        }
        for (const Export& e : exports) {
            const bool ok = Write(factory, e);
            FileLock lock;
            g_told = ok ? "Saved as originals\\" + e.name + "." : "Windows did not let IceWare write the file.";
        }
    }
}

void Save() {
    FILE* f = g_file.empty() ? nullptr : _wfopen(g_file.c_str(), L"w");
    if (!f) { Log("Could not write textures.ini"); return; }
    fprintf(f, "on %d\n", g_on);
    for (const auto& r : g_rules)
        fprintf(f, "texture %016llx %u %u %s\n", static_cast<unsigned long long>(r.first), r.second.width, r.second.height, r.second.file.c_str());
    fclose(f);
}

// ---------------------------------------------------------------- picks

void ForgetPicks() {
    for (Kept& k : g_kept) { Drop(k.found.small); Drop(k.view); }
    g_kept.clear();
    g_picks.clear();
}

void LookAtPicks(ID3D11DeviceContext* context) {
    ForgetPicks();
    std::vector<Clicked> views;
    views.swap(g_clicked);
    for (const Clicked& clicked : views) {
        ID3D11ShaderResourceView* view = clicked.view;
        Check c;
        c.view = view;
        uint64_t hash = 0;
        D3D11_TEXTURE2D_DESC desc = {};
        Kind kind = {};
        ID3D11Texture2D* texture = g_kept.size() < 24 && !g_failed ? TextureOf(view, desc, kind) : nullptr;
        if (texture) {
            texture->Release();
            if (StartCheck(context, c)) FinishCheck(context, c, true, hash);
            Drop(c.copy);
        }
        const bool known = std::any_of(g_kept.begin(), g_kept.end(), [&](const Kept& k) { return k.found.hash == hash; });
        if (!hash || known) { view->Release(); continue; }
        Draw d;
        d.picture = view;
        const UINT longest = std::max(desc.Width, desc.Height);
        d.width = std::max(1u, desc.Width * kPreview / longest);
        d.height = std::max(1u, desc.Height * kPreview / longest);
        d.srgb = kind.srgb;
        d.plainView = d.solid = true;
        d.grey = kind.grey;
        g_kept.push_back({{hash, Make(context, d), desc.Width, desc.Height, kind.srgb, clicked.name}, view});
        if (g_rules.count(hash)) Apply(view, hash);
    }
    std::stable_sort(g_kept.begin(), g_kept.end(), [](const Kept& a, const Kept& b) { return a.found.color > b.found.color; });
    for (const Kept& k : g_kept) g_picks.push_back(k.found);
    g_looking = false;
    Log("Textures: %d of %d textures of the clicked surface can be replaced", int(g_picks.size()), int(views.size()));
}

void ReadOriginal(ID3D11DeviceContext* context, uint64_t hash) {
    const auto it = std::find_if(g_kept.begin(), g_kept.end(), [&](const Kept& k) { return k.found.hash == hash; });
    if (it == g_kept.end()) return;
    Kind kind = {};
    D3D11_SHADER_RESOURCE_VIEW_DESC v;
    it->view->GetDesc(&v);
    KindOf(v.Format, kind);
    Draw d;
    d.picture = it->view;
    d.width = it->found.width;
    d.height = it->found.height;
    d.srgb = kind.srgb;
    d.grey = kind.grey;
    ID3D11ShaderResourceView* made = Make(context, d);
    ID3D11Texture2D* copy = nullptr;
    ID3D11Resource* resource = nullptr;
    Export e;
    if (made) {
        made->GetResource(&resource);
        D3D11_TEXTURE2D_DESC desc;
        static_cast<ID3D11Texture2D*>(resource)->GetDesc(&desc);
        desc.Usage = D3D11_USAGE_STAGING;
        desc.BindFlags = desc.MiscFlags = 0;
        desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
        D3D11_MAPPED_SUBRESOURCE m;
        if (SUCCEEDED(g_device->CreateTexture2D(&desc, nullptr, &copy))) {
            context->CopyResource(copy, resource);
            if (SUCCEEDED(context->Map(copy, 0, D3D11_MAP_READ, 0, &m))) {
                e.pixels.width = d.width;
                e.pixels.height = d.height;
                e.pixels.rgba.resize(size_t(d.width) * d.height * 4);
                for (UINT y = 0; y < d.height; y++)
                    memcpy(&e.pixels.rgba[size_t(y) * d.width * 4], static_cast<uint8_t*>(m.pData) + size_t(y) * m.RowPitch, size_t(d.width) * 4);
                context->Unmap(copy, 0);
            }
        }
    }
    Drop(copy);
    Drop(resource);
    Drop(made);
    char name[32];
    snprintf(name, sizeof(name), "%016llx.png", static_cast<unsigned long long>(hash));
    e.name = name;
    e.path = g_folder + L"\\originals\\" + Wide(e.name);
    FileLock lock;
    if (e.pixels.rgba.empty()) g_told = "The graphics card did not hand out this texture.";
    else {
        CreateDirectoryW((g_folder + L"\\originals").c_str(), nullptr);
        g_told = "Saving...";
        g_exports.push_back(std::move(e));
    }
}

}  // namespace

// ---------------------------------------------------------------- for the hooks

void OnView(ID3D11ShaderResourceView* view) {
    // The new view can sit where a replaced one was before.
    if (Marked(view)) {
        Exclusive lock;
        g_applied.erase(view);
    }
    if (!g_wanted) return;
    D3D11_TEXTURE2D_DESC desc;
    Kind kind;
    ID3D11Texture2D* texture = TextureOf(view, desc, kind);
    if (!texture) return;
    texture->Release();
    Check c;
    c.view = view;
    Exclusive lock;
    if (g_pending.size() >= 20000) return;  // nothing is drawn for some reason
    view->AddRef();
    g_pending.push_back(c);
}

bool BeginBind(UINT count, ID3D11ShaderResourceView* const* views, ID3D11ShaderResourceView** use) {
    if (!g_active || !views || count > kMostViews || capture::Recording()) return false;  // a pick shows the game's own ones
    bool any = false;
    for (UINT i = 0; i < count && !any; i++) any = views[i] && Marked(views[i]);
    if (!any) return false;
    AcquireSRWLockShared(&g_lock);
    any = false;
    for (UINT i = 0; i < count; i++) {
        use[i] = views[i];
        if (!views[i]) continue;
        const auto it = g_applied.find(views[i]);
        if (it != g_applied.end() && it->second->view) use[i] = it->second->view, any = true;
    }
    if (!any) ReleaseSRWLockShared(&g_lock);
    return any;
}
void EndBind() { ReleaseSRWLockShared(&g_lock); }

// ---------------------------------------------------------------- once per frame

void Frame(ID3D11Device* device, ID3D11DeviceContext* context) {
    if (!g_wanted && !g_looking && !g_saveHash && g_replacements.empty()) return;
    if (!Init(device)) {
        UpdateActive();
        g_looking = false;
        g_saveHash = 0;
        for (Clicked& c : g_clicked) Drop(c.view);
        g_clicked.clear();
        std::vector<Check> pending;
        { Exclusive lock; pending.swap(g_pending); }
        for (Check& c : pending) Drop(c.view);
        return;
    }
    g_frame++;
    if (g_looking) LookAtPicks(context);
    if (g_saveHash) ReadOriginal(context, g_saveHash);
    g_saveHash = 0;

    std::vector<Check> pending;
    { Exclusive lock; pending.swap(g_pending); }
    for (Check& c : pending) {
        c.due = g_frame + 1;
        g_checks.push_back(c);
    }
    int started = 0;
    size_t kept = 0;
    for (Check& c : g_checks) {
        bool done = g_rules.empty();
        if (!done && !c.copy && g_frame >= c.due && started < kChecksPerFrame) {
            started++;
            done = !StartCheck(context, c);
            c.due = g_frame + 3;
        } else if (!done && c.copy && g_frame >= c.due) {
            uint64_t hash;
            if (FinishCheck(context, c, false, hash)) {
                Drop(c.copy);
                const bool ours = hash && g_rules.count(hash);
                if (ours) Apply(c.view, hash);
                done = ours || c.again;
                c.again = true;
                c.due = g_frame + kLookAgain;
            }
        }
        if (done) { Drop(c.copy); Drop(c.view); }
        else g_checks[kept++] = c;
    }
    g_checks.resize(kept);
    for (auto& r : g_replacements) Renew(context, *r.second);
}

void Reset() {
    ForgetPicks();
    for (Clicked& c : g_clicked) Drop(c.view);
    g_clicked.clear();
    g_looking = false;
    std::vector<Check> pending;
    std::vector<ID3D11ShaderResourceView*> old;
    {
        Exclusive lock;
        pending.swap(g_pending);
        g_applied.clear();
        for (auto& r : g_replacements) { old.push_back(r.second->view); old.push_back(r.second->original); }
        g_replacements.clear();
    }
    for (auto*& view : old) Drop(view);
    for (auto* list : {&pending, &g_checks}) {
        for (Check& c : *list) { Drop(c.copy); Drop(c.view); }
        list->clear();
    }
    {
        FileLock lock;
        for (auto& p : g_pictures) { Drop(p.second.plain); Drop(p.second.srgb); }
        g_pictures.clear();
        // Read again for the next device. The thread sees that they are new by their version.
        for (const auto& r : g_rules) g_pictures[r.second.file];
    }
    Drop(g_deferred); Drop(g_vs); Drop(g_ps); Drop(g_sampler); Drop(g_how); Drop(g_raster); Drop(g_device);
    g_failed = false;
}

void SetSuspended(bool suspended) {
    g_suspended = suspended;
    UpdateActive();
}

// ---------------------------------------------------------------- for the menu

void Picked(std::vector<Clicked> views) {
    for (Clicked& c : g_clicked) Drop(c.view);
    g_clicked = std::move(views);
    g_looking = true;
    FileLock lock;
    g_told.clear();
}
bool Looking() { return g_looking; }
const std::vector<Found>& Picks() { return g_picks; }

std::vector<Rule> Rules() {
    std::vector<Rule> out;
    FileLock lock;
    for (const auto& r : g_rules) {
        const auto p = g_pictures.find(r.second.file);
        out.push_back({r.first, r.second.width, r.second.height, r.second.file, p == g_pictures.end() || !p->second.failed, r.second.seen});
    }
    return out;
}
std::vector<std::string> Images() { FileLock lock; return g_images; }
std::string ImageOf(uint64_t hash) {
    const auto it = g_rules.find(hash);
    return it == g_rules.end() ? std::string() : it->second.file;
}

void SetImage(uint64_t hash, UINT width, UINT height, const std::string& file) {
    if (file.empty()) g_rules.erase(hash);
    else {
        g_rules[hash] = {file, width, height, false};
        FileLock lock;
        g_pictures[file];
    }
    for (bool srgb : {false, true}) {
        const auto it = g_replacements.find({hash, srgb});
        if (it != g_replacements.end()) it->second->version = -1;
    }
    for (const Kept& k : g_kept) if (k.found.hash == hash && !file.empty()) Apply(k.view, hash);
    UpdateActive();
    Save();
}

void SaveOriginal(uint64_t hash) { g_saveHash = hash; }
std::string Told() { FileLock lock; return g_told; }
bool On() { return g_on; }
void SetOn(bool on) {
    g_on = on;
    UpdateActive();
    Save();
}
void OpenFolder() {
    // On a thread of its own, as this can take a moment and the game would stand still.
    auto open = [](void*) -> DWORD {
        ShellExecuteW(nullptr, L"open", g_folder.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
        return 0;
    };
    if (HANDLE thread = CreateThread(nullptr, 0, open, nullptr, 0, nullptr)) CloseHandle(thread);
}

void Load(HMODULE self) {
    wchar_t path[MAX_PATH];
    const DWORD n = GetModuleFileNameW(self, path, MAX_PATH);
    if (!n || n >= MAX_PATH) return;
    g_folder = path;
    g_folder.resize(g_folder.find_last_of(L'\\') + 1);
    g_file = g_folder + L"textures.ini";
    g_folder += L"textures";
    CreateDirectoryW(g_folder.c_str(), nullptr);
    if (FILE* f = _wfopen(g_file.c_str(), L"r")) {
        char line[600];
        while (fgets(line, sizeof(line), f)) {
            unsigned long long hash;
            unsigned width, height;
            int on, at = 0;
            line[strcspn(line, "\r\n")] = 0;
            if (sscanf(line, "on %d", &on) == 1) g_on = on != 0;
            // Only a name, so that nothing outside of the folder is read.
            if (sscanf(line, "texture %llx %u %u %n", &hash, &width, &height, &at) < 3 || !at || !line[at] || strpbrk(line + at, "\\/:")) continue;
            g_rules[hash] = {line + at, width, height, false};
            g_pictures[line + at];
        }
        fclose(f);
    }
    UpdateActive();
    if (HANDLE thread = CreateThread(nullptr, 0, Reader, nullptr, 0, nullptr)) CloseHandle(thread);
}

}  // namespace textures

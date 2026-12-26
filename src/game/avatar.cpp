#include "avatar.h"

#include <d3d11_1.h>
#include <d3dcompiler.h>
#include <shellapi.h>
#include <wincodec.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <map>
#include <memory>
#include <unordered_map>

#include "cheats/body.h"
#include "cheats/visuals.h"
#include "dxbc.h"
#include "log.h"
#include "model.h"
#include "pose.h"

namespace avatar {

Settings settings;

namespace {

constexpr int kFrames = entities::kKeptBodies;
constexpr int kHeader = 2;  // rows for each frame: the camera with 1 when it is one, and the place of the body

template <typename T>
void Drop(T*& p) { if (p) p->Release(); p = nullptr; }

// Offsets in the game's CViewport, in rows. A place in the picture is the dot product of each row with a point.
const char kShader[] = R"(
cbuffer View : register(b0) { float4 view[56]; };
cbuffer Look : register(b1) { float4 color; float smoothness, cutoff; int joints; float textured; };
cbuffer Beside : register(b2) { float gunsCamera; };
StructuredBuffer<float4> frames : register(t0);
Texture2D picture : register(t1);
SamplerState around : register(s0);

struct In {
    float3 at : POSITION; float3 normal : NORMAL; float2 uv : TEXCOORD0;
    uint4 bones : BLENDINDICES; float4 weights : BLENDWEIGHT;
};
struct Out {
    float4 at : SV_Position; float3 normal : NORMAL; float2 uv : TEXCOORD0; float3 place : TEXCOORD1; float3 before : TEXCOORD2; nointerpolation float2 larger : TEXCOORD3;
};

float3 Moved(int frame, In v, out float3 normal) {
    float3x4 m = 0;
    [unroll] for (int i = 0; i < 4; i++) {
        int row = FRAMES * 2 + (frame * joints + v.bones[i]) * 3;
        m += v.weights[i] * float3x4(frames[row], frames[row + 1], frames[row + 2]);
    }
    normal = mul((float3x3)m, v.normal);
    return mul(m, float4(v.at, 1));
}
// The hands have their own view in first person. This is how much larger it is than the one that is set. The camera
// of the gun already has it.
float Hands(int row, int frame) {
    float own = frames[frame * 2 + 1].w;
    return own > 0 && gunsCamera == 0 ? own * length(view[row + 3].xyz) / max(length(view[row].xyz), 1e-6) : 1;
}
float4 Seen(int row, float3 p) { return float4(dot(view[row].xyz, p), dot(view[row + 1].xyz, p), dot(view[row + 2].xyz, p), dot(view[row + 3].xyz, p)) + float4(view[row].w, view[row + 1].w, view[row + 2].w, view[row + 3].w); }

Out VS(In v) {
    // The picture is some frames behind the game. Its camera tells which frame it shows.
    int now = 0;
    float best = 0.3;
    [unroll] for (int i = 0; i < FRAMES; i++) {
        float3 d = frames[i * 2].xyz - view[43].xyz;
        float far = dot(d, d);
        if (frames[i * 2].w > 0 && far < best * 0.98 - 1e-8) { best = far; now = i; }
    }
    int last = now + 1 < FRAMES && frames[now * 2 + 2].w > 0 ? now + 1 : now;
    Out o;
    float3 unused;
    o.place = Moved(now, v, o.normal) + (frames[now * 2 + 1].xyz - view[43].xyz);
    o.before = Moved(last, v, unused) + (frames[last * 2 + 1].xyz - view[44].xyz);
    o.at = Seen(20, o.place);
    o.larger = float2(Hands(20, now), Hands(24, last));
    o.at.xy *= o.larger.x;
    o.uv = v.uv;
    return o;
}

void Hole(float2 uv) { if (cutoff > 0) clip(picture.Sample(around, uv).a * color.a - cutoff); }
void DepthPS(Out i) { Hole(i.uv); }

float2 Pack(float2 v) {
    float2 a = abs(v);
    return sign(v) * (a < 0.2 ? sqrt(sqrt(a)) : a * 0.414075 + 0.585925) * 0.5 + 0.498039;
}

void PS(Out i, out float4 o0 : SV_Target0, out float4 o1 : SV_Target1, out float4 o2 : SV_Target2) {
    float4 c = color;
    if (textured > 0) c *= picture.Sample(around, i.uv);
    if (cutoff > 0) clip(c.a - cutoff);
    // The game keeps the square root of each color, as brightness and two differences that take turns.
    float3 s = saturate(c.rgb);
    uint2 p = uint2(i.at.xy);
    bool odd = (p.x & 1) == (p.y & 1);
    float dither = 0.2 + 0.2 * ((p.x & 1) * 2 + (p.y & 1));
    float3 n = normalize(i.normal), face = cross(ddx(i.place), ddy(i.place));
    if (dot(face, i.place) > 0) face = -face;
    if (dot(n, face) < 0) n = -n;
    o0 = float4(dot(s, float3(0.25, 0.5, 0.25)), dot(s, odd ? float3(0.5, 0, -0.5) : float3(-0.25, 0.5, -0.25)) + 0.498039, smoothness, (floor(15 + dither) * 16 + 8) / 255);
    o1 = float4(n * 0.498039 + 0.498039, 1);
    float4 q = Seen(24, i.before);
    float2 m = q.xy * i.larger.y / q.w * float2(0.5, -0.5) - ((i.at.xy - view[51].xy) * view[40].zw - 0.5);
    o2 = float4(Pack(clamp(m * 10, -1, 1)), floor(0.27 * 15 + dither) / 255, 0);
}
)";

// The same model alone, for the menu.
const char kSampleShader[] = R"(
cbuffer Seen : register(b0) { float4 sight[4]; float4 right, up, back; };
cbuffer Look : register(b1) { float4 color; float smoothness, cutoff; int joints; float textured; };
StructuredBuffer<float4> bones : register(t0);
Texture2D picture : register(t1);
SamplerState around : register(s0);
struct In {
    float3 at : POSITION; float3 normal : NORMAL; float2 uv : TEXCOORD0;
    uint4 bones : BLENDINDICES; float4 weights : BLENDWEIGHT;
};
struct Out { float4 at : SV_Position; float3 normal : NORMAL; float2 uv : TEXCOORD0; };
Out VS(In v) {
    float3x4 m = 0;
    [unroll] for (int i = 0; i < 4; i++) {
        int row = v.bones[i] * 3;
        m += v.weights[i] * float3x4(bones[row], bones[row + 1], bones[row + 2]);
    }
    float4 p = float4(mul(m, float4(v.at, 1)), 1);
    float3 n = mul((float3x3)m, v.normal);
    Out o;
    o.at = float4(dot(sight[0], p), dot(sight[1], p), dot(sight[2], p), dot(sight[3], p));
    o.normal = float3(dot(right.xyz, n), dot(up.xyz, n), dot(back.xyz, n));
    o.uv = v.uv;
    return o;
}
float4 PS(Out i, bool front : SV_IsFrontFace) : SV_Target {
    float4 c = color;
    if (textured > 0) c *= picture.Sample(around, i.uv);
    if (cutoff > 0) clip(c.a - cutoff);
    float3 n = normalize(i.normal);
    if (n.z < 0) n = -n;
    float light = 0.5 + 0.6 * saturate(dot(n, normalize(float3(-0.45, 0.6, 0.7))));
    float edge = pow(1 - saturate(n.z), 4) * 0.16;
    return float4(saturate(c.rgb * light + edge * float3(0.6, 0.85, 1)), 1);
}
)";

// ---------------------------------------------------------------- reading, on a thread of its own

struct Loaded {
    std::string file;
    model::Model model;
    std::vector<std::vector<picture::Pixels>> mips;  // of each picture, from large to small
    bool good = false;
};

std::wstring g_folder, g_file;
SRWLOCK g_fileLock = SRWLOCK_INIT;  // for what the reader and the menu share
std::vector<std::string> g_files;
std::string g_told, g_wanted;
std::shared_ptr<Loaded> g_read;     // finished, not on the graphics card yet
volatile LONG g_suspended, g_again;  // again: read it once more, as what was made of it is gone

struct FileLock {
    FileLock() { AcquireSRWLockExclusive(&g_fileLock); }
    ~FileLock() { ReleaseSRWLockExclusive(&g_fileLock); }
};

void Find(const std::wstring& inside, int depth, std::vector<std::string>& out) {
    WIN32_FIND_DATAW data;
    HANDLE h = FindFirstFileW((g_folder + L"\\" + inside + L"*").c_str(), &data);
    if (h == INVALID_HANDLE_VALUE) return;
    do {
        const std::wstring name = data.cFileName;
        if (name[0] == L'.' || out.size() > 500) continue;
        if (data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) { if (depth < 3) Find(inside + name + L"\\", depth + 1, out); }
        else if (model::Knows(name)) out.push_back(picture::Narrow(inside + name));
    } while (FindNextFileW(h, &data));
    FindClose(h);
}

// Every second pixel and line, each one the average of four.
picture::Pixels Half(const picture::Pixels& p) {
    picture::Pixels out;
    out.width = std::max(1u, p.width / 2);
    out.height = std::max(1u, p.height / 2);
    out.rgba.resize(size_t(out.width) * out.height * 4);
    for (UINT y = 0; y < out.height; y++)
        for (UINT x = 0; x < out.width; x++) {
            const UINT x0 = std::min(x * 2, p.width - 1), x1 = std::min(x * 2 + 1, p.width - 1), y0 = std::min(y * 2, p.height - 1), y1 = std::min(y * 2 + 1, p.height - 1);
            for (UINT c = 0; c < 4; c++) {
                auto at = [&](UINT px, UINT py) { return int(p.rgba[(size_t(py) * p.width + px) * 4 + c]); };
                out.rgba[(size_t(y) * out.width + x) * 4 + c] = uint8_t((at(x0, y0) + at(x1, y0) + at(x0, y1) + at(x1, y1) + 2) / 4);
            }
        }
    return out;
}

FILETIME ChangedAt(const std::string& file) {
    WIN32_FILE_ATTRIBUTE_DATA data = {};
    GetFileAttributesExW((g_folder + L"\\" + picture::Wide(file)).c_str(), GetFileExInfoStandard, &data);
    return data.ftLastWriteTime;
}

// Changes when a file is put beside the model, as it can be one of its textures.
uint64_t BesideOf(const std::string& file) {
    const std::wstring path = g_folder + L"\\" + picture::Wide(file), dir = path.substr(0, path.find_last_of(L'\\') + 1);
    uint64_t sum = 0;
    for (const std::wstring& at : {dir, dir + L"textures\\"}) {
        WIN32_FIND_DATAW data;
        HANDLE h = FindFirstFileW((at + L"*").c_str(), &data);
        if (h == INVALID_HANDLE_VALUE) continue;
        do {
            const std::wstring name = data.cFileName;
            if (data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY || model::Knows(name) || (name.size() > 6 && !name.compare(name.size() - 6, 6, L".bones"))) continue;
            uint64_t one = uint64_t(data.ftLastWriteTime.dwHighDateTime) << 32 | data.ftLastWriteTime.dwLowDateTime;
            one = one * 31 + data.nFileSizeLow;
            for (wchar_t c : name) one = one * 1099511628211u + c;
            sum += one;
        } while (FindNextFileW(h, &data));
        FindClose(h);
    }
    return sum;
}

DWORD WINAPI Reader(void*) {
    CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    IWICImagingFactory* factory = nullptr;
    if (FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&factory)))) Log("Model: Windows can't read pictures, error with WIC");
    std::string have;
    FILETIME changed = {};
    uint64_t beside = 0, besideNow = 0;
    for (ULONGLONG listed = 0;; Sleep(200)) {
        bool look = false;
        if (GetTickCount64() - listed > 1000) {
            listed = GetTickCount64();
            look = true;
            std::vector<std::string> files;
            Find(L"", 0, files);
            std::sort(files.begin(), files.end());
            FileLock lock;
            g_files = files;
        }
        std::string wanted;
        { FileLock lock; wanted = g_wanted; }
        if (InterlockedExchange(&g_again, 0)) have.clear();
        if (wanted.empty() || !factory) { have.clear(); continue; }
        const FILETIME now = ChangedAt(wanted);
        if (look || wanted != have) besideNow = BesideOf(wanted);
        if (wanted == have && !CompareFileTime(&now, &changed) && besideNow == beside) continue;
        beside = besideNow;
        have = wanted;
        changed = now;
        { FileLock lock; g_told = "Reading the model..."; }
        auto loaded = std::make_shared<Loaded>();
        loaded->file = wanted;
        std::string told;
        const DWORD start = GetTickCount();
        loaded->good = model::Read(factory, g_folder + L"\\" + picture::Wide(wanted), loaded->model, told);
        const model::Model& m = loaded->model;
        if (loaded->good) {
            for (const picture::Pixels& p : m.pictures) {
                loaded->mips.push_back({p});
                auto& mips = loaded->mips.back();
                while (mips.back().width > 1 || mips.back().height > 1) mips.push_back(Half(mips.back()));
            }
            int fingers = 0;
            for (int b = model::kLeftFingers; b < model::kBones; b++) fingers += m.bones[size_t(b)] >= 0;
            char text[200];
            snprintf(text, sizeof(text), "%zu triangles, %zu bones, %zu textures.", m.indices.size() / 3, m.nodes.size(), m.pictures.size());
            Log("Model: read in %lu ms, %s %d bones of fingers. %s", GetTickCount() - start, text, fingers, told.c_str());
            told = text + (told.empty() ? "" : "\n" + told);
            loaded->model.pictures.clear();
        } else {
            Log("Model: it can't be used. %s", told.c_str());
        }
        FileLock lock;
        g_told = told;
        g_read = loaded;
    }
}

// ---------------------------------------------------------------- on the graphics card

struct Look { float color[4]; float smoothness, cutoff; int joints; float textured; };
struct Drawn {  // a part with its material
    UINT first, count, arms, armsCount;  // arms: the same without everything that hangs on other bones
    ID3D11Buffer* look;
    ID3D11ShaderResourceView* view;  // not owned
    bool holes;
};

SRWLOCK g_lock = SRWLOCK_INIT;  // for everything here. Held while ours is drawn, so nothing goes away meanwhile
ID3D11Device* g_device;         // not owned
ID3D11VertexShader* g_vertex;
ID3D11PixelShader *g_pixel, *g_depthPixel;
ID3D11InputLayout* g_layout;
ID3D11SamplerState* g_sampler;
ID3D11BlendState* g_blend;
ID3D11Buffer *g_vertices, *g_indices;
std::vector<ID3D11ShaderResourceView*> g_pictures;
std::vector<Drawn> g_parts;
std::vector<std::pair<UINT, UINT>> g_arms;  // of each part of the model
std::shared_ptr<Loaded> g_model;
float g_brightness = -1;
bool g_failed;

struct Kept { uint64_t id = 0; entities::Vector eye, place, hand, elbow; float view = 0; std::vector<float> rows; };
Kept g_kept[kFrames];
uint64_t g_newest;
ID3D11ShaderResourceView* g_frames;
bool g_haveFrames, g_onlyArms;

// The gun in the player's hands is drawn with a camera of its own, and its field of view changes while the player runs
// or aims. The arms only stay with the gun when they are drawn with the same camera. To tell this gun from those of
// other people, the places of all weapons are read back from the graphics card. A weapon is known by what it is made
// of, and by how many of the same kind came before it in the frame.
struct WeaponKey {
    void *vertices, *indices, *shader;
    int number;
    bool operator==(const WeaponKey& o) const { return vertices == o.vertices && indices == o.indices && shader == o.shader && number == o.number; }
};
struct Gauge {
    ID3D11Buffer *view = nullptr, *world = nullptr;  // copies that can be read
    UINT viewStart = 0, worldStart = 0;              // in bytes
    bool waiting = false;                            // for the graphics card
    LONG frame = 0;
    WeaponKey key = {};
};
Gauge g_gauges[48];
std::vector<WeaponKey> g_weapons;  // of this frame
WeaponKey g_gun;                   // the player's
LONG g_gunSeen;                    // the last frame in which it was there
ID3D11Buffer* g_beside[2];         // for the shader: whether the camera is the gun's

struct Depth { D3D11_DEPTH_STENCIL_DESC desc; ID3D11DepthStencilState* state; };
struct Raster { D3D11_RASTERIZER_DESC desc; ID3D11RasterizerState* state; };
std::vector<Depth> g_depths;
std::vector<Raster> g_rasters;

SRWLOCK g_slotLock = SRWLOCK_INIT;
std::unordered_map<void*, int> g_slots;  // where vertex shaders of the game have the camera
struct Place { int slot; unsigned offset; };
std::unordered_map<void*, Place> g_places;  // and the place of the model

volatile LONG g_active, g_frame = 100, g_mainDone, g_lastMain;
volatile LONG g_size, g_nextSize;       // of the main picture: the largest one that is prepared for lighting

// The passes that only make depth, by what they draw into. One that is made anew in every frame gets our model.
struct Pass { LONG last = 0; int streak = 0; };
struct Clears { LONG frame = 0; int count = 0; };
std::map<std::array<uint64_t, 4>, Pass> g_passes;  // guarded by g_passLock
std::unordered_map<void*, Clears> g_clears;
SRWLOCK g_passLock = SRWLOCK_INIT;

struct Sample {
    Wish wish;
    bool wanted = false, failed = false;
    ID3D11DeviceContext* own = nullptr;  // records what is drawn, so that nothing of the game's state is touched
    ID3D11VertexShader* vs = nullptr;
    ID3D11PixelShader* ps = nullptr;
    ID3D11Texture2D *texture = nullptr, *depth = nullptr;
    ID3D11RenderTargetView* target = nullptr;
    ID3D11DepthStencilView* deep = nullptr;
    ID3D11ShaderResourceView *view = nullptr, *bones = nullptr;
    ID3D11Buffer *camera = nullptr, *rows = nullptr;
    ID3D11RasterizerState* raster = nullptr;
    size_t joints = 0;
};
Sample g_sample;

bool Failed(const char* what) {
    if (!g_failed) Log("Model: %s failed, so it is off until the next start", what);
    g_failed = true;
    return false;
}

bool MakeShaders() {
    if (g_vertex) return true;
    const std::string frames = std::to_string(kFrames);
    const D3D_SHADER_MACRO macros[] = {{"FRAMES", frames.c_str()}, {nullptr, nullptr}};
    ID3DBlob *code[3] = {}, *errors = nullptr;
    const char* const names[3] = {"VS", "PS", "DepthPS"};
    for (int i = 0; i < 3; i++) {
        if (SUCCEEDED(D3DCompile(kShader, sizeof(kShader) - 1, nullptr, macros, nullptr, names[i], i ? "ps_5_0" : "vs_5_0", D3DCOMPILE_OPTIMIZATION_LEVEL1, 0, &code[i], &errors))) { Drop(errors); continue; }
        Log("Model: %s", errors ? static_cast<const char*>(errors->GetBufferPointer()) : "no compiler");
        Drop(errors);
        return Failed("compiling the shaders");
    }
    const D3D11_INPUT_ELEMENT_DESC in[] = {
        {"POSITION", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 0, D3D11_INPUT_PER_VERTEX_DATA, 0}, {"NORMAL", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 12, D3D11_INPUT_PER_VERTEX_DATA, 0},
        {"TEXCOORD", 0, DXGI_FORMAT_R32G32_FLOAT, 0, 24, D3D11_INPUT_PER_VERTEX_DATA, 0}, {"BLENDINDICES", 0, DXGI_FORMAT_R16G16B16A16_UINT, 0, 32, D3D11_INPUT_PER_VERTEX_DATA, 0},
        {"BLENDWEIGHT", 0, DXGI_FORMAT_R8G8B8A8_UNORM, 0, 40, D3D11_INPUT_PER_VERTEX_DATA, 0}};
    static_assert(sizeof(model::Vertex) == 44, "as in the layout");
    D3D11_SAMPLER_DESC sampler = {};
    sampler.Filter = D3D11_FILTER_ANISOTROPIC;
    sampler.MaxAnisotropy = 8;
    sampler.AddressU = sampler.AddressV = sampler.AddressW = D3D11_TEXTURE_ADDRESS_WRAP;
    sampler.MaxLOD = D3D11_FLOAT32_MAX;
    D3D11_BLEND_DESC blend = {};
    for (auto& t : blend.RenderTarget) t.RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_ALL;
    const bool ok = SUCCEEDED(g_device->CreateVertexShader(code[0]->GetBufferPointer(), code[0]->GetBufferSize(), nullptr, &g_vertex)) &&
                    SUCCEEDED(g_device->CreatePixelShader(code[1]->GetBufferPointer(), code[1]->GetBufferSize(), nullptr, &g_pixel)) &&
                    SUCCEEDED(g_device->CreatePixelShader(code[2]->GetBufferPointer(), code[2]->GetBufferSize(), nullptr, &g_depthPixel)) &&
                    SUCCEEDED(g_device->CreateInputLayout(in, 5, code[0]->GetBufferPointer(), code[0]->GetBufferSize(), &g_layout)) &&
                    SUCCEEDED(g_device->CreateSamplerState(&sampler, &g_sampler)) && SUCCEEDED(g_device->CreateBlendState(&blend, &g_blend));
    if (ok) visuals::OnCreateVertex(g_vertex, code[0]->GetBufferPointer(), code[0]->GetBufferSize());  // so that chams work on it
    for (ID3DBlob*& c : code) Drop(c);
    return ok || Failed("making the shaders");
}

ID3D11Buffer* MakeBuffer(const void* data, size_t bytes, UINT bind) {
    D3D11_BUFFER_DESC desc = {UINT(bytes), D3D11_USAGE_IMMUTABLE, bind, 0, 0, 0};
    const D3D11_SUBRESOURCE_DATA from = {data, 0, 0};
    ID3D11Buffer* out = nullptr;
    g_device->CreateBuffer(&desc, &from, &out);
    return out;
}

void DropModel() {
    InterlockedExchange(&g_active, 0);
    Drop(g_vertices);
    Drop(g_indices);
    for (auto*& p : g_pictures) Drop(p);
    g_pictures.clear();
    for (Drawn& d : g_parts) Drop(d.look);
    g_parts.clear();
    Drop(g_frames);
    g_haveFrames = false;
    g_newest = 0;
    for (Kept& k : g_kept) k = {};
    g_model.reset();
}

// All triangles, and after them the ones of the arms once more, for first person.
std::vector<uint32_t> WithArms(const model::Model& m) {
    std::vector<bool> arm(m.nodes.size());
    for (size_t i = 0; i < m.nodes.size(); i++) {
        const model::Node& n = m.nodes[i];
        arm[i] = n.bone == model::kLeftArm || n.bone == model::kRightArm || (n.parent >= 0 && arm[size_t(n.parent)]);
    }
    auto isArm = [&](uint32_t index) {
        const model::Vertex& v = m.vertices[index];
        int sum = 0;
        for (int i = 0; i < 4; i++) if (arm[size_t(m.joints[v.joints[i]].node)]) sum += v.weights[i];
        return sum > 128;
    };
    std::vector<uint32_t> out = m.indices;
    g_arms.clear();
    for (const model::Part& p : m.parts) {
        const UINT first = UINT(out.size());
        for (uint32_t i = p.first; i + 2 < p.first + p.count; i += 3)
            if (isArm(m.indices[i]) && isArm(m.indices[i + 1]) && isArm(m.indices[i + 2])) out.insert(out.end(), {m.indices[i], m.indices[i + 1], m.indices[i + 2]});
        g_arms.push_back({first, UINT(out.size()) - first});
    }
    return out;
}

bool MakeLooks() {
    const model::Model& m = g_model->model;
    for (Drawn& d : g_parts) Drop(d.look);
    g_parts.clear();
    g_brightness = settings.brightness;
    const float bright = std::sqrt(g_brightness);  // colors are square roots in the game's buffer
    for (const model::Part& p : m.parts) {
        const model::Material material = p.material >= 0 && size_t(p.material) < m.materials.size() ? m.materials[size_t(p.material)] : model::Material{};
        const auto& arms = g_arms[size_t(&p - m.parts.data())];
        Drawn d = {p.first, p.count, arms.first, arms.second, nullptr, nullptr, false};
        if (material.picture >= 0 && size_t(material.picture) < g_pictures.size()) d.view = g_pictures[size_t(material.picture)];
        d.holes = d.view && material.cutoff > 0;
        Look look = {{material.color[0] * bright, material.color[1] * bright, material.color[2] * bright, material.color[3]},
                     material.smoothness, d.holes ? material.cutoff : 0, int(m.joints.size()), d.view ? 1.0f : 0.0f};
        d.look = MakeBuffer(&look, sizeof(look), D3D11_BIND_CONSTANT_BUFFER);
        if (!d.look) return false;
        g_parts.push_back(d);
    }
    return true;
}

void Take(const std::shared_ptr<Loaded>& loaded) {
    DropModel();
    if (!loaded->good || !MakeShaders()) return;
    g_model = loaded;
    const model::Model& m = loaded->model;
    for (int i = 0; i < 2; i++) {
        const float beside[4] = {float(i)};
        if (!g_beside[i]) g_beside[i] = MakeBuffer(beside, sizeof(beside), D3D11_BIND_CONSTANT_BUFFER);
    }
    g_vertices = MakeBuffer(m.vertices.data(), m.vertices.size() * sizeof(model::Vertex), D3D11_BIND_VERTEX_BUFFER);
    const std::vector<uint32_t> indices = WithArms(m);
    g_indices = MakeBuffer(indices.data(), indices.size() * 4, D3D11_BIND_INDEX_BUFFER);
    for (const auto& mips : loaded->mips) {
        D3D11_TEXTURE2D_DESC desc = {mips[0].width, mips[0].height, UINT(mips.size()), 1, DXGI_FORMAT_R8G8B8A8_UNORM, {1, 0}, D3D11_USAGE_IMMUTABLE, D3D11_BIND_SHADER_RESOURCE, 0, 0};
        std::vector<D3D11_SUBRESOURCE_DATA> data;
        for (const auto& mip : mips) data.push_back({mip.rgba.data(), mip.width * 4, 0});
        ID3D11Texture2D* texture = nullptr;
        ID3D11ShaderResourceView* view = nullptr;
        if (SUCCEEDED(g_device->CreateTexture2D(&desc, data.data(), &texture))) g_device->CreateShaderResourceView(texture, nullptr, &view);
        Drop(texture);
        g_pictures.push_back(view);
    }
    loaded->mips.clear();
    if (g_vertices && g_indices && MakeLooks()) return;
    Log("Model: there is not enough memory on the graphics card");
    DropModel();
    FileLock lock;
    g_told = "The graphics card has no room for this model.";
}

void DropSamplePicture() {
    Drop(g_sample.view);
    Drop(g_sample.target);
    Drop(g_sample.texture);
    Drop(g_sample.deep);
    Drop(g_sample.depth);
}

void DropSample() {
    DropSamplePicture();
    Drop(g_sample.own);
    Drop(g_sample.vs);
    Drop(g_sample.ps);
    Drop(g_sample.bones);
    Drop(g_sample.rows);
    Drop(g_sample.camera);
    Drop(g_sample.raster);
    g_sample.joints = 0;
    g_sample.failed = false;
}

bool MakeSample(UINT width, UINT height, size_t joints) {
    Sample& s = g_sample;
    if (!s.vs) {
        ID3DBlob *code[2] = {}, *errors = nullptr;
        const char* const names[2] = {"VS", "PS"};
        bool ok = true;
        for (int i = 0; i < 2 && ok; i++) {
            ok = SUCCEEDED(D3DCompile(kSampleShader, sizeof(kSampleShader) - 1, nullptr, nullptr, nullptr, names[i], i ? "ps_5_0" : "vs_5_0", D3DCOMPILE_OPTIMIZATION_LEVEL1, 0, &code[i], &errors));
            if (!ok) Log("Model: the preview: %s", errors ? static_cast<const char*>(errors->GetBufferPointer()) : "no compiler");
            Drop(errors);
        }
        D3D11_RASTERIZER_DESC raster = {D3D11_FILL_SOLID, D3D11_CULL_NONE, FALSE, 0, 0, 0, TRUE, FALSE, FALSE, FALSE};
        D3D11_BUFFER_DESC camera = {7 * 16, D3D11_USAGE_DYNAMIC, D3D11_BIND_CONSTANT_BUFFER, D3D11_CPU_ACCESS_WRITE, 0, 0};
        ok = ok && SUCCEEDED(g_device->CreateDeferredContext(0, &s.own)) && SUCCEEDED(g_device->CreateRasterizerState(&raster, &s.raster)) && SUCCEEDED(g_device->CreateBuffer(&camera, nullptr, &s.camera)) &&
             SUCCEEDED(g_device->CreatePixelShader(code[1]->GetBufferPointer(), code[1]->GetBufferSize(), nullptr, &s.ps)) &&
             SUCCEEDED(g_device->CreateVertexShader(code[0]->GetBufferPointer(), code[0]->GetBufferSize(), nullptr, &s.vs));
        for (ID3DBlob*& c : code) Drop(c);
        if (!ok) return false;
    }
    D3D11_TEXTURE2D_DESC now = {};
    if (s.texture) s.texture->GetDesc(&now);
    if (now.Width != width || now.Height != height) {
        DropSamplePicture();
        D3D11_TEXTURE2D_DESC desc = {width, height, 1, 1, DXGI_FORMAT_R8G8B8A8_UNORM, {1, 0}, D3D11_USAGE_DEFAULT, D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE, 0, 0};
        if (FAILED(g_device->CreateTexture2D(&desc, nullptr, &s.texture)) || FAILED(g_device->CreateRenderTargetView(s.texture, nullptr, &s.target)) || FAILED(g_device->CreateShaderResourceView(s.texture, nullptr, &s.view))) return false;
        desc.Format = DXGI_FORMAT_D32_FLOAT;
        desc.BindFlags = D3D11_BIND_DEPTH_STENCIL;
        if (FAILED(g_device->CreateTexture2D(&desc, nullptr, &s.depth)) || FAILED(g_device->CreateDepthStencilView(s.depth, nullptr, &s.deep))) return false;
    }
    if (s.joints != joints) {
        Drop(s.bones);
        Drop(s.rows);
        s.joints = 0;
        D3D11_BUFFER_DESC desc = {UINT(joints * 48), D3D11_USAGE_DYNAMIC, D3D11_BIND_SHADER_RESOURCE, D3D11_CPU_ACCESS_WRITE, D3D11_RESOURCE_MISC_BUFFER_STRUCTURED, 16};
        if (FAILED(g_device->CreateBuffer(&desc, nullptr, &s.rows)) || FAILED(g_device->CreateShaderResourceView(s.rows, nullptr, &s.bones))) return false;
        s.joints = joints;
    }
    return true;
}

bool PlayersBody(entities::Body& out) {
    static entities::Body bodies[entities::kKeptBodies];
    if (!entities::CurrentBodies(bodies) || bodies[0].arms) return false;
    out = bodies[0];
    return true;
}

// Under g_lock, once for each frame in which the menu shows it.
bool DrawSample(ID3D11DeviceContext* context) {
    Sample& s = g_sample;
    const model::Model& m = g_model->model;
    // Twice as large as shown, which smooths the edges.
    const UINT width = s.wish.width * 2, height = s.wish.height * 2;
    if (!MakeSample(width, height, m.joints.size())) return false;
    std::vector<model::Affine> nodes;
    static entities::Body body;
    int pose = s.wish.pose;
    if (pose == Pose::kGame && !PlayersBody(body)) pose = Pose::kWalking;
    if (pose == Pose::kGame) pose::Move(m, body, {1, 0, settings.hands, settings.curl}, nodes);
    else if (pose == Pose::kWalking) pose::Walk(m, float(GetTickCount64() % 1200000) / 1200, nodes);
    else for (const model::Node& n : m.nodes) nodes.push_back(n.rest);

    // All of it fits into the picture. In the middle of it is the middle of the body.
    auto rest = [&](int bone) { return m.nodes[size_t(m.bones[size_t(bone)])].rest.at; };
    // In the game it has the size of the player, and stands on its soles at 0.
    const bool played = pose == Pose::kGame;
    const float top = played ? 1.98f : std::max(rest(model::kHead).z, 0.5f) * 1.2f, bottom = played ? 0 : -m.sole;
    float wide = 0.62f;
    if (pose == Pose::kResting)
        for (int b = 0; b < model::kBones; b++) if (m.bones[size_t(b)] >= 0) wide = std::max(wide, std::fabs(rest(b).x) + 0.12f);
    const float aspect = float(width) / float(height), half = std::max((top - bottom) * 0.56f, wide / aspect) / s.wish.zoom;
    const float away = 4.5f, fy = away / half, fx = fy / aspect, near_ = 0.2f, far_ = 20;
    using model::Vector;
    const float cy = std::cos(s.wish.yaw), sy = std::sin(s.wish.yaw), cp = std::cos(s.wish.pitch), sp = std::sin(s.wish.pitch);
    const Vector back = {sy * cp, cy * cp, sp}, right = {-cy, sy, 0}, up = Cross(back, right);
    const Vector hips = played ? body.bones[model::kHips].at : Vector{0, 0, 0};
    const Vector middle = Vector{hips.x, hips.y, (top + bottom) / 2} + right * s.wish.x + Vector{0, 0, s.wish.z};
    const float r = Dot(right, middle), u = Dot(up, middle), b = Dot(back, middle), deep = far_ / (far_ - near_);
    const float camera[7][4] = {{right.x * fx, right.y * fx, right.z * fx, -r * fx}, {up.x * fy, up.y * fy, up.z * fy, -u * fy},
                                {-back.x * deep, -back.y * deep, -back.z * deep, (away + b - near_) * deep}, {-back.x, -back.y, -back.z, away + b},
                                {right.x, right.y, right.z, 0}, {up.x, up.y, up.z, 0}, {back.x, back.y, back.z, 0}};
    ID3D11DeviceContext* c = s.own;
    D3D11_MAPPED_SUBRESOURCE to;
    if (FAILED(c->Map(s.camera, 0, D3D11_MAP_WRITE_DISCARD, 0, &to))) return false;
    memcpy(to.pData, camera, sizeof(camera));
    c->Unmap(s.camera, 0);
    if (FAILED(c->Map(s.rows, 0, D3D11_MAP_WRITE_DISCARD, 0, &to))) return false;
    for (size_t j = 0; j < m.joints.size(); j++) {
        const model::Affine a = nodes[size_t(m.joints[j].node)] * m.joints[j].into;
        const float rows[12] = {a.x.x, a.y.x, a.z.x, a.at.x, a.x.y, a.y.y, a.z.y, a.at.y, a.x.z, a.y.z, a.z.z, a.at.z};
        memcpy(static_cast<char*>(to.pData) + j * 48, rows, sizeof(rows));
    }
    c->Unmap(s.rows, 0);
    const float ground[4] = {8 / 255.f, 14 / 255.f, 23 / 255.f, 1};
    c->ClearRenderTargetView(s.target, ground);
    c->ClearDepthStencilView(s.deep, D3D11_CLEAR_DEPTH, 1, 0);
    const D3D11_VIEWPORT port = {0, 0, float(width), float(height), 0, 1};
    const UINT stride = sizeof(model::Vertex), zero = 0;
    c->OMSetRenderTargets(1, &s.target, s.deep);
    c->RSSetViewports(1, &port);
    c->RSSetState(s.raster);
    c->IASetInputLayout(g_layout);
    c->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    c->IASetVertexBuffers(0, 1, &g_vertices, &stride, &zero);
    c->IASetIndexBuffer(g_indices, DXGI_FORMAT_R32_UINT, 0);
    c->VSSetShader(s.vs, nullptr, 0);
    c->PSSetShader(s.ps, nullptr, 0);
    c->VSSetConstantBuffers(0, 1, &s.camera);
    c->VSSetShaderResources(0, 1, &s.bones);
    c->PSSetSamplers(0, 1, &g_sampler);
    for (const Drawn& d : g_parts) {
        c->PSSetConstantBuffers(1, 1, &d.look);
        c->PSSetShaderResources(1, 1, &d.view);
        c->DrawIndexed(d.count, d.first, 0);
    }
    ID3D11CommandList* list = nullptr;
    if (FAILED(c->FinishCommandList(FALSE, &list))) return false;
    context->ExecuteCommandList(list, TRUE);
    list->Release();
    return true;
}

// The bones of the last frames, for the vertex shader. Made when the game has moved the body since. Under g_lock.
bool HaveFrames() {
    const uint64_t newest = entities::NewestBody();
    if (!newest) { g_haveFrames = false; return false; }
    if (newest == g_newest) return g_haveFrames;
    static entities::Body bodies[entities::kKeptBodies];
    const int count = entities::CurrentBodies(bodies);
    if (!count) return false;
    g_onlyArms = bodies[0].arms;
    const model::Model& m = g_model->model;
    const size_t joints = m.joints.size();
    const pose::Fit fit = {settings.size, settings.height, settings.hands, settings.curl};
    Kept now[kFrames];
    std::vector<model::Affine> nodes;
    for (int i = 0; i < count && i < kFrames; i++) {
        for (Kept& k : g_kept) if (k.id == bodies[i].id && k.id) { std::swap(now[i], k); break; }
        if (now[i].id) continue;
        const entities::Body& b = bodies[i];
        pose::Move(m, b, fit, nodes);
        now[i].id = b.id;
        now[i].eye = b.eye;
        now[i].place = {b.place[3][0], b.place[3][1], b.place[3][2]};
        now[i].view = b.handsView;
        now[i].rows.resize(joints * 12);
        const model::Affine place = {{b.place[0][0], b.place[0][1], b.place[0][2]}, {b.place[1][0], b.place[1][1], b.place[1][2]}, {b.place[2][0], b.place[2][1], b.place[2][2]}, {}};
        auto where = [&](int bone) {
            const int node = m.bones[size_t(bone)];
            if (node < 0) return now[i].place;
            const model::Vector v = (place * nodes[size_t(node)]).at;
            return entities::Vector{v.x + now[i].place.x, v.y + now[i].place.y, v.z + now[i].place.z};
        };
        now[i].hand = where(model::kRightArm + 2);
        now[i].elbow = where(model::kRightArm + 1);
        for (size_t j = 0; j < joints; j++) {
            const model::Affine a = place * nodes[size_t(m.joints[j].node)] * m.joints[j].into;
            const float rows[12] = {a.x.x, a.y.x, a.z.x, a.at.x, a.x.y, a.y.y, a.z.y, a.at.y, a.x.z, a.y.z, a.z.z, a.at.z};
            memcpy(&now[i].rows[j * 12], rows, sizeof(rows));
        }
    }
    static std::vector<float> all;
    all.assign(size_t(kFrames) * (kHeader * 4 + joints * 12), 0);
    for (int i = 0; i < kFrames; i++) {
        std::swap(g_kept[i], now[i]);
        const Kept& k = g_kept[i];
        if (!k.id) continue;
        const float header[8] = {k.eye.x, k.eye.y, k.eye.z, 1, k.place.x, k.place.y, k.place.z, k.view};
        memcpy(&all[size_t(i) * 8], header, sizeof(header));
        memcpy(&all[size_t(kFrames) * 8 + size_t(i) * joints * 12], k.rows.data(), joints * 48);
    }
    g_newest = newest;
    Drop(g_frames);
    D3D11_BUFFER_DESC desc = {UINT(all.size() * 4), D3D11_USAGE_IMMUTABLE, D3D11_BIND_SHADER_RESOURCE, 0, D3D11_RESOURCE_MISC_BUFFER_STRUCTURED, 16};
    const D3D11_SUBRESOURCE_DATA from = {all.data(), 0, 0};
    ID3D11Buffer* buffer = nullptr;
    if (SUCCEEDED(g_device->CreateBuffer(&desc, &from, &buffer))) g_device->CreateShaderResourceView(buffer, nullptr, &g_frames);
    Drop(buffer);
    g_haveFrames = g_frames != nullptr;
    return g_haveFrames;
}

// The state of the game with other depth or both sides of each triangle. Under g_lock.
ID3D11DepthStencilState* MainDepth(D3D11_DEPTH_STENCIL_DESC desc) {
    desc.DepthEnable = TRUE;
    desc.DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ALL;
    desc.DepthFunc = D3D11_COMPARISON_GREATER_EQUAL;
    for (const Depth& d : g_depths) if (!memcmp(&d.desc, &desc, sizeof(desc))) return d.state;
    if (g_depths.size() > 64) return nullptr;
    ID3D11DepthStencilState* state = nullptr;
    g_device->CreateDepthStencilState(&desc, &state);
    g_depths.push_back({desc, state});
    return state;
}
ID3D11RasterizerState* BothSides(ID3D11RasterizerState* games) {
    D3D11_RASTERIZER_DESC desc = {D3D11_FILL_SOLID, D3D11_CULL_BACK, FALSE, 0, 0, 0, TRUE, FALSE, FALSE, FALSE};
    if (games) games->GetDesc(&desc);
    desc.CullMode = D3D11_CULL_NONE;
    desc.FillMode = D3D11_FILL_SOLID;
    for (const Raster& r : g_rasters) if (!memcmp(&r.desc, &desc, sizeof(desc))) return r.state;
    if (g_rasters.size() > 64) return nullptr;
    ID3D11RasterizerState* state = nullptr;
    g_device->CreateRasterizerState(&desc, &state);
    g_rasters.push_back({desc, state});
    return state;
}

// Constant buffers can be parts of a larger one, which only the newer calls keep.
struct Constants { ID3D11Buffer* buffer = nullptr; UINT first = 0, count = 4096; };
struct Context {
    ID3D11DeviceContext* plain;
    ID3D11DeviceContext1* newer = nullptr;
    explicit Context(ID3D11DeviceContext* c) : plain(c) { if (FAILED(c->QueryInterface(IID_PPV_ARGS(&newer)))) newer = nullptr; }
    ~Context() { Drop(newer); }
    Constants Vertex(UINT slot) { Constants c; if (newer) newer->VSGetConstantBuffers1(slot, 1, &c.buffer, &c.first, &c.count); else plain->VSGetConstantBuffers(slot, 1, &c.buffer); return c; }
    Constants Pixel(UINT slot) { Constants c; if (newer) newer->PSGetConstantBuffers1(slot, 1, &c.buffer, &c.first, &c.count); else plain->PSGetConstantBuffers(slot, 1, &c.buffer); return c; }
    static bool IsPart(const Constants& c) { return c.buffer && c.count && (c.first || c.count < 4096); }
    void SetVertex(UINT slot, const Constants& c) { if (newer && IsPart(c)) newer->VSSetConstantBuffers1(slot, 1, &c.buffer, &c.first, &c.count); else plain->VSSetConstantBuffers(slot, 1, &c.buffer); }
    void SetPixel(UINT slot, const Constants& c) { if (newer && IsPart(c)) newer->PSSetConstantBuffers1(slot, 1, &c.buffer, &c.first, &c.count); else plain->PSSetConstantBuffers(slot, 1, &c.buffer); }
};

// Keeps what the game has set, and sets it again at the end.
struct Saved {
    Context c;
    ID3D11InputLayout* layout = nullptr;
    D3D11_PRIMITIVE_TOPOLOGY topology = D3D11_PRIMITIVE_TOPOLOGY_UNDEFINED;
    ID3D11Buffer *vertices = nullptr, *indices = nullptr;
    UINT stride = 0, start = 0, indexStart = 0, ref = 0, mask = 0, counts[5] = {};
    DXGI_FORMAT format = DXGI_FORMAT_UNKNOWN;
    ID3D11ClassInstance* classes[5][16] = {};
    ID3D11VertexShader* vs = nullptr;
    ID3D11HullShader* hs = nullptr;
    ID3D11DomainShader* ds = nullptr;
    ID3D11GeometryShader* gs = nullptr;
    ID3D11PixelShader* ps = nullptr;
    Constants vertex[3], pixel[3];
    ID3D11ShaderResourceView *vertexView = nullptr, *pixelViews[2] = {};
    ID3D11SamplerState* sampler = nullptr;
    ID3D11RasterizerState* raster = nullptr;
    ID3D11BlendState* blend = nullptr;
    ID3D11DepthStencilState* depth = nullptr;
    ID3D11Predicate* predicate = nullptr;
    BOOL value = FALSE;
    float factor[4] = {};

    explicit Saved(ID3D11DeviceContext* p) : c(p) {
        for (UINT& n : counts) n = 16;
        p->IAGetInputLayout(&layout);
        p->IAGetPrimitiveTopology(&topology);
        p->IAGetVertexBuffers(0, 1, &vertices, &stride, &start);
        p->IAGetIndexBuffer(&indices, &format, &indexStart);
        p->VSGetShader(&vs, classes[0], &counts[0]);
        p->HSGetShader(&hs, classes[1], &counts[1]);
        p->DSGetShader(&ds, classes[2], &counts[2]);
        p->GSGetShader(&gs, classes[3], &counts[3]);
        p->PSGetShader(&ps, classes[4], &counts[4]);
        for (UINT i = 0; i < 3; i++) { vertex[i] = c.Vertex(i); pixel[i] = c.Pixel(i); }
        p->VSGetShaderResources(0, 1, &vertexView);
        p->PSGetShaderResources(0, 2, pixelViews);
        p->PSGetSamplers(0, 1, &sampler);
        p->RSGetState(&raster);
        p->OMGetBlendState(&blend, factor, &mask);
        p->OMGetDepthStencilState(&depth, &ref);
        p->GetPredication(&predicate, &value);
    }
    ~Saved() {
        ID3D11DeviceContext* p = c.plain;
        p->IASetInputLayout(layout);
        p->IASetPrimitiveTopology(topology);
        p->IASetVertexBuffers(0, 1, &vertices, &stride, &start);
        p->IASetIndexBuffer(indices, format, indexStart);
        p->VSSetShader(vs, classes[0], counts[0]);
        p->HSSetShader(hs, classes[1], counts[1]);
        p->DSSetShader(ds, classes[2], counts[2]);
        p->GSSetShader(gs, classes[3], counts[3]);
        p->PSSetShader(ps, classes[4], counts[4]);
        for (UINT i = 0; i < 3; i++) { c.SetVertex(i, vertex[i]); c.SetPixel(i, pixel[i]); Drop(vertex[i].buffer); Drop(pixel[i].buffer); }
        p->VSSetShaderResources(0, 1, &vertexView);
        p->PSSetShaderResources(0, 2, pixelViews);
        p->PSSetSamplers(0, 1, &sampler);
        p->RSSetState(raster);
        p->OMSetBlendState(blend, factor, mask);
        p->OMSetDepthStencilState(depth, ref);
        p->SetPredication(predicate, value);
        for (auto& stage : classes) for (auto*& i : stage) Drop(i);
        Drop(layout); Drop(vertices); Drop(indices); Drop(vs); Drop(hs); Drop(ds); Drop(gs); Drop(ps);
        Drop(vertexView); Drop(pixelViews[0]); Drop(pixelViews[1]); Drop(sampler); Drop(raster); Drop(blend); Drop(depth); Drop(predicate);
    }
};

// Draws the model with the camera of the draw before. main: into the lighting's buffers, otherwise only its depth.
// gun: the draw before was the gun in the player's hands, whose camera fits the arms as it is.
bool DrawModel(ID3D11DeviceContext* context, int slot, bool main, bool gun) {
    AcquireSRWLockExclusive(&g_lock);
    bool done = false;
    if (g_model && g_vertices && !g_failed && HaveFrames() && (main || !g_onlyArms)) {  // the arms alone have no shadow
        Saved saved(context);
        Constants camera = saved.c.Vertex(UINT(slot));
        ID3D11RasterizerState* raster = BothSides(saved.raster);
        D3D11_DEPTH_STENCIL_DESC desc = {FALSE, D3D11_DEPTH_WRITE_MASK_ALL, D3D11_COMPARISON_LESS, FALSE, 0xFF, 0xFF, {D3D11_STENCIL_OP_KEEP, D3D11_STENCIL_OP_KEEP, D3D11_STENCIL_OP_KEEP, D3D11_COMPARISON_ALWAYS}, {D3D11_STENCIL_OP_KEEP, D3D11_STENCIL_OP_KEEP, D3D11_STENCIL_OP_KEEP, D3D11_COMPARISON_ALWAYS}};
        if (saved.depth) saved.depth->GetDesc(&desc);
        ID3D11DepthStencilState* depth = main ? MainDepth(desc) : saved.depth;
        if (camera.buffer && raster && depth) {
            done = true;
            const UINT stride = sizeof(model::Vertex), start = 0;
            context->IASetInputLayout(g_layout);
            context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
            context->IASetVertexBuffers(0, 1, &g_vertices, &stride, &start);
            context->IASetIndexBuffer(g_indices, DXGI_FORMAT_R32_UINT, 0);
            context->VSSetShader(g_vertex, nullptr, 0);
            context->HSSetShader(nullptr, nullptr, 0);
            context->DSSetShader(nullptr, nullptr, 0);
            context->GSSetShader(nullptr, nullptr, 0);
            saved.c.SetVertex(0, camera);
            saved.c.SetPixel(0, camera);
            context->VSSetConstantBuffers(2, 1, &g_beside[gun]);
            context->PSSetConstantBuffers(2, 1, &g_beside[gun]);
            context->VSSetShaderResources(0, 1, &g_frames);
            context->PSSetSamplers(0, 1, &g_sampler);
            context->RSSetState(raster);
            context->OMSetDepthStencilState(depth, saved.ref);
            context->SetPredication(nullptr, FALSE);
            if (main) {
                context->OMSetBlendState(g_blend, nullptr, ~0u);
                context->PSSetShader(g_pixel, nullptr, 0);
            }
            for (const Drawn& d : g_parts) {
                const UINT first = g_onlyArms ? d.arms : d.first, count = g_onlyArms ? d.armsCount : d.count;
                if (!count) continue;
                context->VSSetConstantBuffers(1, 1, &d.look);
                context->PSSetConstantBuffers(1, 1, &d.look);
                context->PSSetShaderResources(1, 1, &d.view);
                if (!main) context->PSSetShader(d.holes ? g_depthPixel : nullptr, nullptr, 0);
                context->DrawIndexed(count, first, 0);
                if (!main || !visuals::WantsDraws()) continue;
                visuals::ModelDraw again(context);  // the chams of the player's own body
                if (again) context->DrawIndexed(count, first, 0);
                if (again && again.Wires()) context->DrawIndexed(count, first, 0);
            }
        }
        Drop(camera.buffer);
    }
    ReleaseSRWLockExclusive(&g_lock);
    return done;
}

// The size when these are the buffers for lighting, whose second target holds normals.
LONG LightingSize(ID3D11RenderTargetView* normals) {
    D3D11_RENDER_TARGET_VIEW_DESC desc;
    normals->GetDesc(&desc);
    if (desc.Format != DXGI_FORMAT_R10G10B10A2_UNORM || desc.ViewDimension != D3D11_RTV_DIMENSION_TEXTURE2D) return 0;
    ID3D11Resource* resource = nullptr;
    ID3D11Texture2D* texture = nullptr;
    LONG size = 0;
    normals->GetResource(&resource);
    if (SUCCEEDED(resource->QueryInterface(IID_PPV_ARGS(&texture)))) {
        D3D11_TEXTURE2D_DESC td;
        texture->GetDesc(&td);
        if (td.SampleDesc.Count == 1 && td.Width < 32768 && td.Height < 65536) size = LONG(td.Width << 16 | td.Height);
    }
    Drop(texture);
    Drop(resource);
    return size;
}

bool Larger(LONG a, LONG b) { return uint64_t(UINT(a) >> 16) * (a & 0xFFFF) > uint64_t(UINT(b) >> 16) * (b & 0xFFFF); }

int SlotOf(void* shader) {
    AcquireSRWLockShared(&g_slotLock);
    auto it = g_slots.find(shader);
    const int slot = it == g_slots.end() ? -1 : it->second;
    ReleaseSRWLockShared(&g_slotLock);
    return slot;
}

// Copies a buffer to where it can be read. The copy is made again when the size is another.
bool CopyOut(ID3D11DeviceContext* context, const Constants& from, ID3D11Buffer*& to) {
    D3D11_BUFFER_DESC desc, have = {};
    from.buffer->GetDesc(&desc);
    if (to) to->GetDesc(&have);
    if (!to || have.ByteWidth != desc.ByteWidth) {
        Drop(to);
        if (desc.ByteWidth > 4 << 20) return false;
        desc = {desc.ByteWidth, D3D11_USAGE_STAGING, 0, D3D11_CPU_ACCESS_READ, 0, 0};
        if (FAILED(g_device->CreateBuffer(&desc, nullptr, &to))) return false;
    }
    context->CopyResource(to, from.buffer);
    return true;
}

// Whether this is the gun in the player's hands. Also takes its place, for the next frames.
bool IsGun(ID3D11DeviceContext* context, ID3D11VertexShader* vs, ID3D11PixelShader* ps, int slot) {
    AcquireSRWLockShared(&g_slotLock);
    auto it = g_places.find(vs);
    const Place place = it == g_places.end() ? Place{-1, 0} : it->second;
    ReleaseSRWLockShared(&g_slotLock);
    if (place.slot < 0) return false;
    ID3D11Buffer *vertices = nullptr, *indices = nullptr;
    UINT stride, start;
    DXGI_FORMAT format;
    context->IAGetVertexBuffers(0, 1, &vertices, &stride, &start);
    context->IAGetIndexBuffer(&indices, &format, &start);
    WeaponKey key = {vertices, indices, ps, 0};  // only compared
    Drop(vertices);
    Drop(indices);

    AcquireSRWLockExclusive(&g_lock);
    for (const WeaponKey& w : g_weapons) key.number += w.vertices == key.vertices && w.indices == key.indices && w.shader == key.shader;
    g_weapons.push_back(key);
    for (Gauge& g : g_gauges) {
        if (g_weapons.size() > 12 || g_failed || !g_device) break;
        if (g.waiting) continue;
        Context c(context);
        Constants view = c.Vertex(UINT(slot)), world = c.Vertex(UINT(place.slot));
        if (view.buffer && world.buffer && CopyOut(context, view, g.view) && CopyOut(context, world, g.world)) {
            g.viewStart = view.first * 16 + 20 * 16;
            g.worldStart = world.first * 16 + place.offset;
            g.frame = g_frame;
            g.key = key;
            g.waiting = true;
        }
        Drop(view.buffer);
        Drop(world.buffer);
        break;
    }
    const bool is = g_gunSeen && key == g_gun;
    ReleaseSRWLockExclusive(&g_lock);
    return is;
}

bool ReadBack(ID3D11DeviceContext* context, ID3D11Buffer* from, UINT start, void* to, UINT size, bool& waits) {
    D3D11_MAPPED_SUBRESOURCE at;
    D3D11_BUFFER_DESC desc;
    from->GetDesc(&desc);
    const HRESULT hr = context->Map(from, 0, D3D11_MAP_READ, D3D11_MAP_FLAG_DO_NOT_WAIT, &at);
    waits = hr == DXGI_ERROR_WAS_STILL_DRAWING;
    if (FAILED(hr)) return false;
    const bool fits = start + size <= desc.ByteWidth;
    if (fits) memcpy(to, static_cast<const char*>(at.pData) + start, size);
    context->Unmap(from, 0);
    return fits;
}

// Reads what arrived. The gun is the weapon that is nearest to the camera. Under g_lock.
void ReadGauges(ID3D11DeviceContext* context) {
    LONG newest = 0;
    float best = 1.2f;
    for (Gauge& g : g_gauges) {
        if (!g.waiting || g_frame - g.frame < 2) continue;
        float view[24][4], world[3][4];  // the camera's rows from 20 to 43
        bool waits = false;
        const bool good = ReadBack(context, g.view, g.viewStart, view, sizeof(view), waits) && ReadBack(context, g.world, g.worldStart, world, sizeof(world), waits);
        if (waits && g_frame - g.frame < 30) continue;
        g.waiting = false;
        if (!good || g.frame < newest) continue;
        const float x = world[0][3] - view[23][0], y = world[1][3] - view[23][1], z = world[2][3] - view[23][2], away = std::sqrt(x * x + y * y + z * z);
        if (g.frame > newest) best = 1.2f;
        if (!(away < best)) continue;
        newest = g.frame;
        best = away;
        const bool other = !(g.key == g_gun);
        g_gun = g.key;
        g_gunSeen = g_frame;
        static int told;
        if (other && told < 12) {
            told++;
            // Right, up and ahead of the camera, in meters.
            auto seen = [&](float px, float py, float pz) {
                char text[64];
                float at[3];
                const int rows[3] = {0, 1, 3};
                for (int i = 0; i < 3; i++) {
                    const float* v = view[rows[i]];
                    at[i] = (v[0] * (px - view[23][0]) + v[1] * (py - view[23][1]) + v[2] * (pz - view[23][2])) / std::sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]);
                }
                snprintf(text, sizeof(text), "%.2f %.2f %.2f", at[0], at[1], at[2]);
                return std::string(text);
            };
            auto size = [&](int r) { return std::sqrt(view[r][0] * view[r][0] + view[r][1] * view[r][1] + view[r][2] * view[r][2]); };
            const Kept& k = g_kept[0];
            Log("Model: the gun is at %s seen from its camera, the right hand at %s, the elbow at %s. The camera has a view of %.3f and starts at %.3f m, the hands' is %.3f",
                seen(world[0][3], world[1][3], world[2][3]).c_str(), seen(k.hand.x, k.hand.y, k.hand.z).c_str(), seen(k.elbow.x, k.elbow.y, k.elbow.z).c_str(),
                size(0) / size(3), view[2][3], k.view);
        }
    }
}

bool GunIsThere() {
    AcquireSRWLockShared(&g_lock);
    const bool is = g_gunSeen && g_frame - g_gunSeen < 4;
    ReleaseSRWLockShared(&g_lock);
    return is;
}

// Whether this pass for depth should get the model now. Only the first time in a frame.
bool IsTime(ID3D11DeviceContext* context, ID3D11DepthStencilView* depth, void* camera) {
    D3D11_VIEWPORT v[D3D11_VIEWPORT_AND_SCISSORRECT_OBJECT_COUNT_PER_PIPELINE] = {};
    UINT count = D3D11_VIEWPORT_AND_SCISSORRECT_OBJECT_COUNT_PER_PIPELINE;
    context->RSGetViewports(&count, v);
    if (!count) return false;
    uint64_t corner = 0, size = 0;
    memcpy(&corner, &v[0].TopLeftX, 8);
    memcpy(&size, &v[0].Width, 8);
    const LONG frame = g_frame;
    AcquireSRWLockExclusive(&g_passLock);
    const Clears& clears = g_clears[depth];
    const uint64_t round = clears.frame == frame ? uint64_t(clears.count) : 0;
    Pass& p = g_passes[{uint64_t(uintptr_t(depth)), corner, size, uint64_t(uintptr_t(camera)) << 8 ^ round}];
    const bool first = p.last != frame;
    if (first) {
        p.streak = p.last && frame - p.last <= 3 ? p.streak + 1 : 0;
        p.last = frame;
    }
    const bool often = p.streak >= 3;  // one that is made only now and then would keep an old shadow
    ReleaseSRWLockExclusive(&g_passLock);
    return first && often;
}

}  // namespace

void OnCreateVertex(ID3D11VertexShader* shader, const void* code, SIZE_T size) {
    const int slot = FindCamera(code, size);
    Place place = {-1, 0};
    place.slot = FindPlace(code, size, place.offset);
    AcquireSRWLockExclusive(&g_slotLock);
    if (place.slot >= 0) g_places[shader] = place;
    else g_places.erase(shader);
    if (slot >= 0) g_slots[shader] = slot;
    else g_slots.erase(shader);
    ReleaseSRWLockExclusive(&g_slotLock);
}

bool Active() { return g_active != 0; }

void OnClear(ID3D11DepthStencilView* depth) {
    const LONG frame = g_frame;
    AcquireSRWLockExclusive(&g_passLock);
    Clears& c = g_clears[depth];
    if (c.frame != frame) c = {frame, 0};
    c.count++;
    ReleaseSRWLockExclusive(&g_passLock);
}

void AfterDraw(ID3D11DeviceContext* context) {
    ID3D11PixelShader* ps = nullptr;
    context->PSGetShader(&ps, nullptr, nullptr);
    const bool main = ps != nullptr, weapon = main && g_onlyArms && visuals::IsWeapon(ps);
    void* const shader = ps;
    Drop(ps);
    if (main && g_mainDone && !weapon) return;
    ID3D11VertexShader* vs = nullptr;
    context->VSGetShader(&vs, nullptr, nullptr);
    if (!vs) return;
    const int slot = SlotOf(vs);
    if (slot < 0) { Drop(vs); return; }

    ID3D11RenderTargetView* targets[3] = {};
    ID3D11DepthStencilView* depth = nullptr;
    context->OMGetRenderTargets(3, targets, &depth);
    bool right = false;
    if (depth && main && targets[0] && targets[1] && targets[2]) {
        if (const LONG size = LightingSize(targets[1])) {
            LONG most = g_nextSize;
            if (Larger(size, most)) InterlockedExchange(&g_nextSize, size);
            right = size == g_size;
        }
    } else if (depth && !main && !targets[0]) {
        ID3D11DepthStencilState* state = nullptr;
        ID3D11Buffer* camera = nullptr;
        UINT ref;
        context->OMGetDepthStencilState(&state, &ref);
        D3D11_DEPTH_STENCIL_DESC desc = {};
        if (state) state->GetDesc(&desc);
        Drop(state);
        if (desc.DepthEnable && desc.DepthWriteMask == D3D11_DEPTH_WRITE_MASK_ALL && desc.DepthFunc != D3D11_COMPARISON_EQUAL) {
            context->VSGetConstantBuffers(UINT(slot), 1, &camera);
            right = camera && IsTime(context, depth, camera);
            Drop(camera);
        }
    }
    for (auto*& t : targets) Drop(t);
    Drop(depth);
    const bool held = right && weapon && IsGun(context, vs, static_cast<ID3D11PixelShader*>(shader), slot);
    Drop(vs);
    if (!right || (main && g_mainDone)) return;
    if (main && g_onlyArms && !held && GunIsThere()) return;  // the arms come together with it
    if (main && InterlockedExchange(&g_mainDone, 1)) return;  // another thread was first
    if (!DrawModel(context, slot, main, held)) return;
    static volatile LONG logged[2];
    if (main) InterlockedExchange(&g_lastMain, LONG(GetTickCount()));
    if (!InterlockedExchange(&logged[main], 1)) Log(main ? "Model: drawn for the first time" : "Model: it has a shadow");
}

void Frame(ID3D11Device* device, ID3D11DeviceContext* context) {
    const bool on = settings.on && !g_suspended && !settings.file.empty();
    const bool shown = g_sample.wanted && !settings.file.empty();
    g_sample.wanted = false;
    std::shared_ptr<Loaded> read;
    {
        FileLock lock;
        g_wanted = on || shown ? settings.file : "";
        if (g_read) { read = g_read; g_read.reset(); }
    }
    AcquireSRWLockExclusive(&g_lock);
    g_device = device;
    if (read && !g_failed) Take(read);
    ReadGauges(context);
    g_weapons.clear();
    if (g_model && (!(on || shown) || g_model->file != settings.file)) DropModel();
    if (g_model && g_brightness != settings.brightness && !MakeLooks()) DropModel();
    if (g_model && shown && !g_sample.failed && !DrawSample(context)) {
        Log("Model: the preview can't be drawn");
        DropSample();
        g_sample.failed = true;
    }
    if (!g_model || !shown) DropSamplePicture();
    const bool have = g_model && on;
    // Other settings count for the next frame of the game, so what was worked out for the last ones can stay.
    ReleaseSRWLockExclusive(&g_lock);

    InterlockedExchange(&g_active, have);
    entities::SetBody(have, have && GetTickCount() - DWORD(g_lastMain) < 1000, settings.arms);  // the game's own stays until ours is there
    if (g_nextSize) InterlockedExchange(&g_size, g_nextSize);
    InterlockedExchange(&g_nextSize, 0);
    InterlockedExchange(&g_mainDone, 0);
    const LONG frame = InterlockedIncrement(&g_frame);
    if (frame % 512) return;
    AcquireSRWLockExclusive(&g_passLock);
    for (auto it = g_passes.begin(); it != g_passes.end();) it = frame - it->second.last > 512 ? g_passes.erase(it) : std::next(it);
    for (auto it = g_clears.begin(); it != g_clears.end();) it = frame - it->second.frame > 512 ? g_clears.erase(it) : std::next(it);
    ReleaseSRWLockExclusive(&g_passLock);
}

void Reset() {
    entities::SetBody(false, false, false);
    AcquireSRWLockExclusive(&g_lock);
    DropModel();
    DropSample();
    for (Gauge& g : g_gauges) { Drop(g.view); Drop(g.world); g.waiting = false; }
    g_gunSeen = 0;
    for (ID3D11Buffer*& b : g_beside) Drop(b);
    Drop(g_vertex);
    Drop(g_pixel);
    Drop(g_depthPixel);
    Drop(g_layout);
    Drop(g_sampler);
    Drop(g_blend);
    for (Depth& d : g_depths) Drop(d.state);
    for (Raster& r : g_rasters) Drop(r.state);
    g_depths.clear();
    g_rasters.clear();
    ReleaseSRWLockExclusive(&g_lock);
    InterlockedExchange(&g_again, 1);  // for the next window
}

void SetSuspended(bool suspended) { InterlockedExchange(&g_suspended, suspended); }

std::vector<std::string> Files() { FileLock lock; return g_files; }
std::string Told() { FileLock lock; return g_told; }

void WantPreview(const Wish& wish) {
    g_sample.wish = wish;
    g_sample.wanted = wish.width > 0 && wish.height > 0 && wish.width < 2000 && wish.height < 2000 && wish.zoom > 0;
}
ID3D11ShaderResourceView* Preview() { return g_sample.view; }
bool GamePose() {
    static entities::Body body;
    return PlayersBody(body);
}

bool HasMarks(rigger::Marks& marks, rigger::Outline& outline) {
    AcquireSRWLockShared(&g_lock);
    const bool has = g_model && g_model->model.rig;
    if (has) { marks = g_model->model.rig->marks; outline = g_model->model.rig->outline; }
    ReleaseSRWLockShared(&g_lock);
    return has;
}

void SetMarks(const rigger::Marks& marks) {
    if (settings.file.empty()) return;
    if (!rigger::WriteMarks(model::MarksOf(g_folder + L"\\" + picture::Wide(settings.file)), marks)) Log("Could not write the places of the model's bones");
    InterlockedExchange(&g_again, 1);
}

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
    if (!f) { Log("Could not write model.ini"); return; }
    const Settings& s = settings;
    fprintf(f, "on %d\nsize %.2f\nheight %.2f\narms %d\nhands %d\ncurl %d\nbrightness %.2f\nfile %s\n", s.on, s.size, s.height, s.arms, s.hands, s.curl, s.brightness, s.file.c_str());
    fclose(f);
}

void Load(HMODULE self) {
    wchar_t path[MAX_PATH];
    const DWORD n = GetModuleFileNameW(self, path, MAX_PATH);
    if (!n || n >= MAX_PATH) return;
    g_folder = path;
    g_folder.resize(g_folder.find_last_of(L'\\') + 1);
    g_file = g_folder + L"model.ini";
    g_folder += L"models";
    CreateDirectoryW(g_folder.c_str(), nullptr);
    if (FILE* f = _wfopen(g_file.c_str(), L"r")) {
        char line[1800];
        while (fgets(line, sizeof(line), f)) {
            line[strcspn(line, "\r\n")] = 0;
            int on;
            float v;
            Settings& s = settings;
            if (sscanf(line, "on %d", &on) == 1) s.on = on != 0;
            if (sscanf(line, "arms %d", &on) == 1) s.arms = on != 0;
            if (sscanf(line, "hands %d", &on) == 1) s.hands = on != 0;
            if (sscanf(line, "curl %d", &on) == 1) s.curl = on != 0;
            if (sscanf(line, "size %f", &v) == 1 && v >= 0.3f && v <= 3) s.size = v;
            if (sscanf(line, "height %f", &v) == 1 && v >= -1 && v <= 1) s.height = v;
            if (sscanf(line, "brightness %f", &v) == 1 && v >= 0.1f && v <= 3) s.brightness = v;
            // Only inside of the folder.
            if (!strncmp(line, "file ", 5) && line[5] && line[5] != '\\' && !strpbrk(line + 5, "/:") && !strstr(line, "..")) s.file = line + 5;
        }
        fclose(f);
    }
    if (HANDLE thread = CreateThread(nullptr, 0, Reader, nullptr, 0, nullptr)) CloseHandle(thread);
}

}  // namespace avatar

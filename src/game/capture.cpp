#include "capture.h"
#include "log.h"
#include "shaders.h"
#include "textures.h"
#include "cheats/visuals.h"

#include <d3d11_1.h>
#include <algorithm>
#include <cstdio>
#include <map>

namespace capture {
namespace {

constexpr int kPoolWidth = 1024, kPoolHeight = 64;  // before and after sit side by side
constexpr int kMaxViews = 4;

// One staging texture that collects single pixels of one format. Slot 0 stays black.
struct Pool {
    ID3D11Texture2D* texture = nullptr;
    DXGI_FORMAT format;
    int used = 0;
    std::vector<uint8_t> bytes;  // after reading back
};

struct Pixel {
    ID3D11Texture2D* source = nullptr;
    UINT subresource = 0, x = 0, y = 0;
    int pool = -1, slot = 0;
    UINT width = 0, height = 0;
    DXGI_FORMAT format = DXGI_FORMAT_UNKNOWN;
};

struct Record {
    uint64_t hash = 0;
    bool compute = false, depthTest = false, blend = false;
    D3D11_BLEND srcBlend = D3D11_BLEND_ONE, destBlend = D3D11_BLEND_ZERO;
    int vertices = 0, frame = 0;
    int views = 0;
    Pixel view[kMaxViews];
    bool changed = false;
    std::vector<ID3D11ShaderResourceView*> textures;  // by slot, only in a pick of textures
};

struct Constant {
    uint64_t hash;
    int slot;
    UINT first, count, bytes;  // first and count are in 16-byte constants
    ID3D11Buffer* staging;
};

enum class State { Idle, Armed, Pixels, WaitPixels, Details, WaitDetails };

SRWLOCK g_lock = SRWLOCK_INIT;
struct Lock { Lock() { AcquireSRWLockExclusive(&g_lock); } ~Lock() { ReleaseSRWLockExclusive(&g_lock); } };

volatile LONG g_recording;  // 1 while copying pixels, 2 while copying constants
State g_state = State::Idle;
int g_frames;
float g_u, g_v;
UINT g_screenWidth, g_screenHeight;
ID3D11Device* g_device;  // only valid while recording
std::vector<Pool> g_pools;
std::vector<Record> g_records;
std::vector<Hit> g_hits;
std::vector<uint64_t> g_wanted;       // shaders whose details are still missing
std::vector<Constant> g_constants;
std::string g_details;
bool g_done, g_textures;
int g_saved = -1;
std::wstring g_folder;

template <typename T>
void Drop(T*& p) { if (p) p->Release(); p = nullptr; }

int BytesPerPixel(DXGI_FORMAT f) {
    if (f >= 1 && f <= 4) return 16;
    if (f >= 5 && f <= 8) return 12;
    if (f >= 9 && f <= 18) return 8;
    if ((f >= 23 && f <= 43) || f == 67) return 4;
    if (f >= 48 && f <= 59) return 2;
    if (f >= 60 && f <= 65) return 1;
    if (f == 87 || f == 88 || (f >= 90 && f <= 93)) return 4;
    return 0;
}

// Accepts screen-shaped textures only, so shadow maps and lookup tables are left out.
bool Locate(ID3D11Resource* resource, UINT mip, UINT slice, Pixel& p) {
    D3D11_RESOURCE_DIMENSION dim;
    resource->GetType(&dim);
    if (dim != D3D11_RESOURCE_DIMENSION_TEXTURE2D) return false;
    ID3D11Texture2D* texture = static_cast<ID3D11Texture2D*>(resource);
    D3D11_TEXTURE2D_DESC d;
    texture->GetDesc(&d);
    UINT w = std::max(1u, d.Width >> mip), h = std::max(1u, d.Height >> mip);
    if (d.SampleDesc.Count != 1 || !BytesPerPixel(d.Format) || w * 4 < g_screenWidth) return false;
    float shape = float(w) * float(g_screenHeight) / (float(h) * float(g_screenWidth));
    if (shape < 0.97f || shape > 1.03f) return false;
    p.source = texture;
    p.subresource = mip + slice * d.MipLevels;
    p.width = w;
    p.height = h;
    p.format = d.Format;
    p.x = std::min(w - 1, UINT(g_u * float(w)));
    p.y = std::min(h - 1, UINT(g_v * float(h)));
    return true;
}

bool Reserve(Pixel& p) {  // needs the lock
    for (size_t i = 0; i < g_pools.size(); i++)
        if (g_pools[i].format == p.format && g_pools[i].used < kPoolWidth / 2 * kPoolHeight) {
            p.pool = int(i);
            p.slot = g_pools[i].used++;
            return true;
        }
    if (g_pools.size() >= 64) return false;
    D3D11_TEXTURE2D_DESC d = {};
    d.Width = kPoolWidth;
    d.Height = kPoolHeight;
    d.MipLevels = d.ArraySize = d.SampleDesc.Count = 1;
    d.Format = p.format;
    d.Usage = D3D11_USAGE_STAGING;
    d.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    Pool pool;
    pool.format = p.format;
    std::vector<uint8_t> black(size_t(kPoolWidth) * kPoolHeight * BytesPerPixel(p.format));
    D3D11_SUBRESOURCE_DATA init = {black.data(), UINT(kPoolWidth * BytesPerPixel(p.format)), 0};
    if (FAILED(g_device->CreateTexture2D(&d, &init, &pool.texture))) return false;
    pool.used = 2;
    p.pool = int(g_pools.size());
    p.slot = 1;
    g_pools.push_back(pool);
    return true;
}

void Copy(ID3D11DeviceContext* context, const Pixel& p, ID3D11Texture2D* pool, int side) {
    D3D11_BOX box = {p.x, p.y, 0, p.x + 1, p.y + 1, 1};
    UINT x = UINT(p.slot % (kPoolWidth / 2)) * 2 + UINT(side), y = UINT(p.slot / (kPoolWidth / 2));
    context->CopySubresourceRegion(pool, 0, x, y, 0, p.source, p.subresource, &box);
}

// In a still picture a pass writes the value that is already there. Blanking the pixel first makes it show.
void Blank(ID3D11DeviceContext* context, const Pixel& p, ID3D11Texture2D* pool) {
    D3D11_BOX box = {0, 0, 0, 1, 1, 1};
    context->CopySubresourceRegion(p.source, p.subresource, p.x, p.y, 0, pool, 0, &box);
}

bool WholeScreen(const Record& r) { return !r.compute && !r.depthTest && r.vertices > 0 && r.vertices <= 6; }

// Notes textures and copies constants for a shader that changed the pixel.
void Details(ID3D11DeviceContext* context, uint64_t hash, bool compute) {
    {
        Lock lock;
        auto it = std::find(g_wanted.begin(), g_wanted.end(), hash);
        if (it == g_wanted.end()) return;
        g_wanted.erase(it);
    }
    std::string text;
    char line[256];
    snprintf(line, sizeof(line), "\n%s %016llx\n", compute ? "cs" : "ps", static_cast<unsigned long long>(hash));
    text += line;
    ID3D11VertexShader* vertex = nullptr;
    if (!compute) context->VSGetShader(&vertex, nullptr, nullptr);
    if (vertex) {
        text += "  " + shaders::GameNameOf(hash) + ", its vertex shader reads " + visuals::VertexNames(vertex) + "\n";
        vertex->Release();
    }

    ID3D11ShaderResourceView* views[32] = {};
    compute ? context->CSGetShaderResources(0, 32, views) : context->PSGetShaderResources(0, 32, views);
    for (int i = 0; i < 32; i++) {
        if (!views[i]) continue;
        D3D11_SHADER_RESOURCE_VIEW_DESC v;
        views[i]->GetDesc(&v);
        ID3D11Resource* r = nullptr;
        views[i]->GetResource(&r);
        D3D11_RESOURCE_DIMENSION dim;
        r->GetType(&dim);
        D3D11_TEXTURE2D_DESC d = {};
        if (dim == D3D11_RESOURCE_DIMENSION_TEXTURE2D) static_cast<ID3D11Texture2D*>(r)->GetDesc(&d);
        snprintf(line, sizeof(line), "  t%d: view %d, format %d, %ux%u, %u slices, %u mips, resource %p\n", i, int(v.ViewDimension),
                 int(v.Format), d.Width, d.Height, d.ArraySize, d.MipLevels, static_cast<void*>(r));
        text += line;
        r->Release();
        views[i]->Release();
    }

    ID3D11Buffer* buffers[14] = {};
    UINT first[14] = {}, count[14] = {};
    ID3D11DeviceContext1* context1 = nullptr;
    if (SUCCEEDED(context->QueryInterface(IID_PPV_ARGS(&context1)))) {
        compute ? context1->CSGetConstantBuffers1(0, 14, buffers, first, count) : context1->PSGetConstantBuffers1(0, 14, buffers, first, count);
        context1->Release();
    } else {
        compute ? context->CSGetConstantBuffers(0, 14, buffers) : context->PSGetConstantBuffers(0, 14, buffers);
    }
    for (int i = 0; i < 14; i++) {
        if (!buffers[i]) continue;
        D3D11_BUFFER_DESC d;
        buffers[i]->GetDesc(&d);
        Constant c = {hash, i, first[i], count[i], d.ByteWidth, nullptr};
        D3D11_BUFFER_DESC s = {};
        s.ByteWidth = d.ByteWidth;
        s.Usage = D3D11_USAGE_STAGING;
        s.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
        if (SUCCEEDED(g_device->CreateBuffer(&s, nullptr, &c.staging))) {
            context->CopyResource(c.staging, buffers[i]);
            snprintf(line, sizeof(line), "  b%d: %u bytes, from constant %u, %u constants\n", i, d.ByteWidth, first[i], count[i]);
            text += line;
            Lock lock;
            g_constants.push_back(c);
        }
        buffers[i]->Release();
    }
    Lock lock;
    g_details += text;
}

// ---------------------------------------------------------------- results

void ReadPixels(ID3D11DeviceContext* context) {
    for (Pool& p : g_pools) {
        int bpp = BytesPerPixel(p.format);
        D3D11_MAPPED_SUBRESOURCE m;
        if (SUCCEEDED(context->Map(p.texture, 0, D3D11_MAP_READ, 0, &m))) {
            p.bytes.resize(size_t(kPoolWidth) * kPoolHeight * bpp);
            for (int y = 0; y < kPoolHeight; y++)
                memcpy(&p.bytes[size_t(y) * kPoolWidth * bpp], static_cast<uint8_t*>(m.pData) + size_t(y) * m.RowPitch, size_t(kPoolWidth) * bpp);
            context->Unmap(p.texture, 0);
        }
        Drop(p.texture);
    }
}

const uint8_t* Value(const Pixel& p, int side) {
    const Pool& pool = g_pools[p.pool];
    int x = p.slot % (kPoolWidth / 2) * 2 + side, y = p.slot / (kPoolWidth / 2);
    return pool.bytes.empty() ? nullptr : &pool.bytes[(size_t(y) * kPoolWidth + x) * BytesPerPixel(p.format)];
}

void Analyze() {
    g_hits.clear();
    for (Record& r : g_records) {
        for (int i = 0; i < r.views; i++) {
            const uint8_t *a = Value(r.view[i], 0), *b = Value(r.view[i], 1);
            if (a && b && memcmp(a, b, BytesPerPixel(r.view[i].format))) r.changed = true;
        }
        if (!r.changed) continue;
        auto it = std::find_if(g_hits.begin(), g_hits.end(), [&](const Hit& h) { return h.hash == r.hash; });
        bool whole = WholeScreen(r);
        if (it == g_hits.end()) g_hits.push_back({r.hash, r.compute, whole, r.blend, 1});
        else it->draws++;
    }
    g_wanted.clear();
    for (const Hit& h : g_hits) g_wanted.push_back(h.hash);
}

// Hands over the textures of the surface that is seen in the end, and after them those of what was drawn around it.
void GiveTextures() {
    int last = -1;
    std::vector<int> order;
    for (int i = 0; i < int(g_records.size()); i++) {
        if (!g_records[i].changed || g_records[i].textures.empty()) continue;
        order.push_back(i);
        if (!g_records[i].blend) last = i;
    }
    std::stable_sort(order.begin(), order.end(), [&](int a, int b) {
        auto rank = [&](int i) { return i == last ? 0 : i > last ? i : 1000000 - i; };  // then what lies on it, then what it hides
        return rank(a) < rank(b);
    });
    std::vector<textures::Clicked> found;
    for (int i : order) {
        auto& views = g_records[i].textures;
        for (const auto& t : shaders::TexturesOf(g_records[i].hash)) {
            if (t.first >= views.size() || !views[t.first]) continue;
            if (std::any_of(found.begin(), found.end(), [&](const textures::Clicked& c) { return c.view == views[t.first]; })) continue;
            views[t.first]->AddRef();
            found.push_back({views[t.first], t.second});
        }
    }
    Log("Pick of textures: %d draws recorded, %d solid ones changed the pixel", int(g_records.size()), int(order.size()));
    for (Record& r : g_records) for (auto*& view : r.textures) Drop(view);
    textures::Picked(std::move(found));
}

void Write(ID3D11DeviceContext* context) {
    g_saved = -1;
    if (g_folder.empty()) return;
    std::wstring dir;
    int number = 1;
    for (; number < 1000; number++) {
        dir = g_folder + L"pick" + std::to_wstring(number);
        if (CreateDirectoryW(dir.c_str(), nullptr)) break;
        if (GetLastError() != ERROR_ALREADY_EXISTS) { Log("Could not create a folder for the pick"); return; }
    }
    FILE* f = _wfopen((dir + L"\\draws.txt").c_str(), L"w");
    if (!f) return;
    fprintf(f, "Picked %.4f %.4f on a %ux%u screen. * marks draws that changed the pixel.\n", g_u, g_v, g_screenWidth, g_screenHeight);
    for (const Record& r : g_records) {
        fprintf(f, "%c frame %d %s %016llx verts %d depth %d blend %d (%d,%d)", r.changed ? '*' : ' ', r.frame, r.compute ? "cs" : "ps",
                static_cast<unsigned long long>(r.hash), r.vertices, r.depthTest, r.blend, int(r.srcBlend), int(r.destBlend));
        for (int i = 0; i < r.views; i++) {
            const Pixel& p = r.view[i];
            fprintf(f, " | %p %ux%u format %d", static_cast<void*>(p.source), p.width, p.height, int(p.format));
            if (!r.changed) continue;
            for (int side = 0; side < 2; side++) {
                fputs(side ? " -> " : " ", f);
                const uint8_t* v = Value(p, side);
                for (int b = 0; v && b < BytesPerPixel(p.format); b++) fprintf(f, "%02x", v[b]);
            }
        }
        fputc('\n', f);
    }
    fputs(g_details.c_str(), f);
    fclose(f);

    for (Constant& c : g_constants) {
        D3D11_MAPPED_SUBRESOURCE m;
        if (SUCCEEDED(context->Map(c.staging, 0, D3D11_MAP_READ, 0, &m))) {
            wchar_t name[64];
            swprintf(name, 64, L"\\%016llx_b%d.bin", static_cast<unsigned long long>(c.hash), c.slot);
            // Only the part that the shader sees, in case the game keeps many blocks in one buffer.
            UINT from = std::min(c.first * 16, c.bytes);
            UINT size = c.count ? std::min(c.count * 16, c.bytes - from) : c.bytes - from;
            if (FILE* b = _wfopen((dir + name).c_str(), L"wb")) {
                fwrite(static_cast<uint8_t*>(m.pData) + from, 1, size, b);
                fclose(b);
            }
            context->Unmap(c.staging, 0);
        }
        Drop(c.staging);
    }
    shaders::Dump();
    g_saved = number;
    Log("Pick %d: %d draws recorded, %d shaders changed the pixel", number, int(g_records.size()), int(g_hits.size()));
}

}  // namespace

void Load(HMODULE self) {
    wchar_t path[MAX_PATH];
    DWORD n = GetModuleFileNameW(self, path, MAX_PATH);
    if (!n || n >= MAX_PATH) return;
    g_folder = path;
    g_folder.resize(g_folder.find_last_of(L'\\') + 1);
}

void Start(float u, float v) {
    if (Busy()) return;
    g_u = u;
    g_v = v;
    g_done = g_textures = false;
    g_state = State::Armed;
}

void StartTextures(float u, float v) {
    if (Busy()) return;
    Start(u, v);
    g_textures = true;
}

bool Busy() { return g_state != State::Idle; }
bool Done() { return g_done; }
const std::vector<Hit>& Hits() { return g_hits; }
int Saved() { return g_saved; }

void SetNote(const char* note) {
    if (g_saved < 1) return;
    std::wstring path = g_folder + L"pick" + std::to_wstring(g_saved) + L"\\note.txt";
    if (FILE* f = _wfopen(path.c_str(), L"w")) {
        fprintf(f, "%s\n", note);
        fclose(f);
    }
}
bool Recording() { return g_recording != 0; }

void Frame(ID3D11Device* device, ID3D11DeviceContext* context) {
    if (g_state == State::Idle) return;
    Lock lock;
    g_frames++;
    auto next = [](State s, LONG recording) {
        g_state = s;
        g_frames = 0;
        InterlockedExchange(&g_recording, recording);
    };
    // Command lists can be recorded a frame before they run, so two frames are recorded and then a few are waited for.
    switch (g_state) {
    case State::Armed: {
        RECT r = {};
        GetClientRect(shaders::Window(), &r);
        g_screenWidth = UINT(std::max(1L, r.right));
        g_screenHeight = UINT(std::max(1L, r.bottom));
        g_device = device;
        g_records.clear();
        g_pools.clear();
        g_constants.clear();
        g_details.clear();
        next(State::Pixels, 1);
        break;
    }
    case State::Pixels: if (g_frames >= 2) next(State::WaitPixels, 0); break;
    case State::WaitPixels:
        if (g_frames < 4) break;
        ReadPixels(context);
        Analyze();
        if (g_textures) {
            GiveTextures();
            g_records.clear();
            g_pools.clear();
            next(State::Idle, 0);
            break;
        }
        next(State::Details, 2);
        break;
    case State::Details: if (g_frames >= 2) next(State::WaitDetails, 0); break;
    case State::WaitDetails:
        if (g_frames < 4) break;
        Write(context);
        g_records.clear();
        g_pools.clear();
        g_constants.clear();
        g_done = true;
        next(State::Idle, 0);
        break;
    case State::Idle: break;
    }
}

namespace {

Probe Begin(ID3D11DeviceContext* context, Record& r) {
    Probe probe;
    ID3D11Texture2D* pools[kMaxViews];
    {
        Lock lock;
        if (g_recording != 1 || g_records.size() >= 60000) return probe;
        int kept = 0;
        for (int i = 0; i < r.views; i++) if (Reserve(r.view[i])) r.view[kept++] = r.view[i];
        r.views = kept;
        if (!kept) return probe;
        for (int i = 0; i < kept; i++) (pools[i] = g_pools[r.view[i].pool].texture)->AddRef();
        r.frame = g_frames;
        probe.record = int(g_records.size());
        g_records.push_back(r);
    }
    for (int i = 0; i < r.views; i++) {
        if (r.compute || (WholeScreen(r) && !r.blend)) Blank(context, r.view[i], pools[i]);
        Copy(context, r.view[i], pools[i], 0);
        pools[i]->Release();
    }
    return probe;
}

}  // namespace

Probe BeforeDraw(ID3D11DeviceContext* context, int vertices) {
    Probe probe;
    ID3D11PixelShader* shader = nullptr;
    context->PSGetShader(&shader, nullptr, nullptr);
    if (!shader) return probe;
    Record r;
    r.hash = shaders::HashOf(shader);
    shader->Release();
    if (!r.hash) return probe;
    if (g_recording == 2) {
        Details(context, r.hash, false);
        return probe;
    }

    ID3D11RenderTargetView* target = nullptr;
    ID3D11DepthStencilView* depth = nullptr;
    context->OMGetRenderTargets(1, &target, &depth);
    if (target) {
        D3D11_RENDER_TARGET_VIEW_DESC v;
        target->GetDesc(&v);
        ID3D11Resource* resource = nullptr;
        target->GetResource(&resource);
        bool ok = false;
        if (v.ViewDimension == D3D11_RTV_DIMENSION_TEXTURE2D) ok = Locate(resource, v.Texture2D.MipSlice, 0, r.view[0]);
        if (v.ViewDimension == D3D11_RTV_DIMENSION_TEXTURE2DARRAY)
            ok = Locate(resource, v.Texture2DArray.MipSlice, v.Texture2DArray.FirstArraySlice, r.view[0]);
        if (ok) {
            r.views = 1;
            r.vertices = vertices;
            ID3D11DepthStencilState* ds = nullptr;
            UINT ref;
            context->OMGetDepthStencilState(&ds, &ref);
            D3D11_DEPTH_STENCIL_DESC dd = {TRUE, D3D11_DEPTH_WRITE_MASK_ALL, D3D11_COMPARISON_LESS, FALSE, 0, 0, {}, {}};
            if (ds) { ds->GetDesc(&dd); ds->Release(); }
            r.depthTest = depth && dd.DepthEnable && dd.DepthFunc != D3D11_COMPARISON_ALWAYS;
            ID3D11BlendState* bs = nullptr;
            float factor[4];
            UINT mask;
            context->OMGetBlendState(&bs, factor, &mask);
            if (bs) {
                D3D11_BLEND_DESC bd;
                bs->GetDesc(&bd);
                bs->Release();
                r.blend = bd.RenderTarget[0].BlendEnable != FALSE;
                r.srcBlend = bd.RenderTarget[0].SrcBlend;
                r.destBlend = bd.RenderTarget[0].DestBlend;
            }
            if (g_textures && r.depthTest) {
                r.textures.resize(32);
                context->PSGetShaderResources(0, 32, r.textures.data());
            }
            probe = Begin(context, r);
            if (probe.record < 0) for (auto*& view : r.textures) Drop(view);
        }
        resource->Release();  // the context still holds the target
        target->Release();
    }
    if (depth) depth->Release();
    return probe;
}

Probe BeforeDispatch(ID3D11DeviceContext* context) {
    Probe probe;
    ID3D11ComputeShader* shader = nullptr;
    context->CSGetShader(&shader, nullptr, nullptr);
    if (!shader) return probe;
    Record r;
    r.compute = true;
    r.hash = shaders::HashOf(shader);
    shader->Release();
    if (!r.hash) return probe;
    if (g_recording == 2) {
        Details(context, r.hash, true);
        return probe;
    }
    ID3D11UnorderedAccessView* views[8] = {};
    context->CSGetUnorderedAccessViews(0, 8, views);
    ID3D11Resource* resources[8] = {};
    for (int i = 0; i < 8; i++) {
        if (!views[i]) continue;
        D3D11_UNORDERED_ACCESS_VIEW_DESC v;
        views[i]->GetDesc(&v);
        views[i]->GetResource(&resources[i]);
        if (v.ViewDimension == D3D11_UAV_DIMENSION_TEXTURE2D && r.views < kMaxViews &&
            Locate(resources[i], v.Texture2D.MipSlice, 0, r.view[r.views])) r.views++;
    }
    if (r.views) probe = Begin(context, r);
    for (int i = 0; i < 8; i++) {
        Drop(resources[i]);
        Drop(views[i]);
    }
    return probe;
}

void AfterDraw(ID3D11DeviceContext* context, const Probe& probe) {
    if (probe.record < 0) return;
    Record r;
    ID3D11Texture2D* pools[kMaxViews];
    {
        Lock lock;
        if (size_t(probe.record) >= g_records.size()) return;
        r = g_records[probe.record];
        for (int i = 0; i < r.views; i++) {
            pools[i] = g_pools[r.view[i].pool].texture;
            if (pools[i]) pools[i]->AddRef();
        }
    }
    for (int i = 0; i < r.views; i++) {
        if (!pools[i]) continue;
        Copy(context, r.view[i], pools[i], 1);
        pools[i]->Release();
    }
}

}  // namespace capture

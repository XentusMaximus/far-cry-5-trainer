#include "shaders.h"
#include "fade.h"
#include "log.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <map>
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

namespace shaders {

Group groups[kGroups] = {
    {"Sunlight", "Sun"}, {"Sky", "Sky"}, {"Light from the sky", "Ambient"}, {"Lamps and firelight", "Lamps"},
    {"Moon", "Moon"},
    {"Sun", "SunItself"}, {"Clouds", "Clouds"}, {"Fire", "Fire"}, {"Smoke", "Smoke"},
    {"Leaves", "Leaves"}, {"Grass", "Grass"}, {"Other", "Other"}};

namespace {

constexpr int kNone = -1, kPink = kGroups, kSunDisc = kGroups + 1, kLooks = kGroups + 2;
// The sun is thousands of times brighter than the screen can show, so any color would turn out white.
constexpr float kDiscScale = 1 / 300.0f;
constexpr int kNoCopy = -2;  // for Entry::copyLook

struct Entry {
    uint64_t hash = 0;
    std::vector<uint8_t> code;
    bool compute = false;
    bool usable = true;          // false once recoloring its output turned out to be impossible
    uint32_t lights = 0;         // the Light values it uses, as bits
    std::string gameName;
    SunPart sun = SunPart::kNone;
    int group = kNone, byName = kNone;  // where it belongs now, and without a choice of the person
    volatile LONG lastFrame = -1000;
    ID3D11DeviceChild* copy = nullptr;
    int copyLook = kNoCopy;      // which group (or pink, or the disc of the sun) the copy's output follows, or kNone for only its lights
};

SRWLOCK g_lock = SRWLOCK_INIT;  // guards the maps and Entry::copy
struct Shared { Shared() { AcquireSRWLockShared(&g_lock); } ~Shared() { ReleaseSRWLockShared(&g_lock); } };
struct Exclusive { Exclusive() { AcquireSRWLockExclusive(&g_lock); } ~Exclusive() { ReleaseSRWLockExclusive(&g_lock); } };

std::vector<std::unique_ptr<Entry>> g_entries;
std::unordered_map<uint64_t, Entry*> g_byHash;
std::unordered_map<void*, Entry*> g_byPointer;
std::unordered_map<uint64_t, int> g_saved;  // hash -> group, or kNone if it was taken out
std::map<uint64_t, std::string> g_labels;

volatile LONG g_frame;
volatile LONG g_unknown;  // in the current frame
ID3D11Buffer* g_constants;  // what the copies read, see dxbc.h
float g_sent[kLooks * 2][4];
Stats g_stats;
std::wstring g_folder;

bool g_suspended;
uint64_t g_pink;
HWND g_window;
std::unordered_map<void*, uint64_t> g_copies;  // recolored copy -> hash of the original

uint64_t Hash(const uint8_t* p, size_t n) {
    uint64_t h = 14695981039346656037ull;
    for (size_t i = 0; i < n; i++) h = (h ^ p[i]) * 1099511628211ull;
    return h;
}

// Into the group that was chosen for it, or else the one that follows from its name.
void Sort(Entry* e) {
    auto saved = g_saved.find(e->hash);
    e->group = e->compute || saved == g_saved.end() ? e->byName : saved->second;
}

void Register(void* shader, const void* code, SIZE_T size, bool compute) {
    if (!shader || !code || !size) return;
    const uint8_t* p = static_cast<const uint8_t*>(code);
    uint64_t hash = Hash(p, size);
    {
        Shared lock;
        auto known = g_byHash.find(hash);
        if (known != g_byHash.end() && g_byPointer.count(shader) && g_byPointer[shader] == known->second) return;
    }
    uint32_t lights = FindLights(code, size);
    std::string gameName = GameName(code, size);
    SunPart sun = compute ? SunPart::kNone : FindSun(code, size);
    // Trees far away are pictures: the nearer ones from ImpostorData, the farthest from one big AlbedoAtlas.
    const bool leaves = gameName == "Biome_Leaf" || gameName == "ImpostorData" || HasTexture(code, size, "AlbedoAtlas");
    const bool grass = gameName == "Grass" || gameName == "Biome_Clutter" || HasTexture(code, size, "BaseColorAtlas");
    Exclusive lock;
    Entry*& e = g_byHash[hash];
    if (!e) {
        g_entries.push_back(std::make_unique<Entry>());
        e = g_entries.back().get();
        e->hash = hash;
        e->code.assign(p, p + size);
        e->compute = compute;
        e->lights = lights;
        e->gameName = gameName;
        e->sun = sun;
        if (compute) e->byName = kNone;
        else if (sun != SunPart::kNone) e->byName = kSunItself;
        else if (gameName == "Cloud" || gameName == "CloudDome") e->byName = kClouds;
        else if (leaves) e->byName = kLeaves;
        else if (grass) e->byName = kGrass;
        Sort(e);
    }
    g_byPointer[shader] = e;
}

// Fills the two rows of a group: replace, then multiply - 1.
void LookOf(int look, float (*rows)[4]) {
    memset(rows, 0, 2 * sizeof(*rows));
    if (look == kPink) {
        rows[0][0] = rows[0][2] = 3;
        for (int i = 0; i < 3; i++) rows[1][i] = -1;
        return;
    }
    const Group& g = groups[look == kSunDisc ? int(kSunItself) : look];
    if (!g.enabled) return;
    const float scale = look == kSunDisc ? kDiscScale : 1;
    const float* color = fade::Now(g.color);
    for (int i = 0; i < 3; i++) {
        rows[0][i] = std::pow(color[i], 2.2f) * g.strength * g.brightness * scale;  // the scene is lit in linear color
        rows[1][i] = (1 - g.strength) * g.brightness - 1;
    }
}

std::wstring File(const wchar_t* name) { return g_folder + name; }

void LoadLabels() {
    FILE* f = _wfopen(File(L"labels.txt").c_str(), L"r");
    if (!f) return;
    char line[256], text[128];
    unsigned long long hash;
    while (fgets(line, sizeof(line), f))
        if (sscanf(line, "%*2s_%llx \"%127[^\"]\"", &hash, text) == 2) g_labels[hash] = text;
    fclose(f);
}

void SaveLabels() {
    FILE* f = _wfopen(File(L"labels.txt").c_str(), L"w");
    if (!f) { Log("Could not write labels.txt"); return; }
    for (auto& l : g_labels) {
        auto it = g_byHash.find(l.first);
        const Entry* e = it == g_byHash.end() ? nullptr : it->second;
        fprintf(f, "%s_%016llx \"%s\"", e && e->compute ? "cs" : "ps", static_cast<unsigned long long>(l.first), l.second.c_str());
        if (e) fprintf(f, " game name: %s, group: %s", e->gameName.c_str(), e->group == kNone ? "none" : groups[e->group].key);
        fputc('\n', f);
    }
    fclose(f);
}

// One line of the settings or of a config. Shaders go into saved.
void ReadLine(const char* line, std::unordered_map<uint64_t, int>& saved) {
    char name[32];
    int on;
    unsigned long long hash;
    float v[5];
    auto find = [&] {
        for (int i = 0; i < kGroups; i++) if (!strcmp(groups[i].key, name)) return i;
        return kNone;
    };
    if (sscanf(line, "group %31s %d %f %f %f %f %f", name, &on, &v[0], &v[1], &v[2], &v[3], &v[4]) == 7) {
        int i = find();
        if (i == kNone) return;
        for (float x : v) if (!std::isfinite(x)) return;
        auto in = [](float x, float high) { return x < 0 ? 0 : x > high ? high : x; };
        Group& g = groups[i];
        g.enabled = on != 0;
        for (int c = 0; c < 3; c++) g.color[c] = in(v[c], 1);
        g.strength = in(v[3], 1);
        g.brightness = in(v[4], 10);
    } else if (sscanf(line, "shader %31s %llx", name, &hash) == 2) {
        int i = find();
        if (i >= kLights || !strcmp(name, "None")) saved[hash] = i;
    }
}

}  // namespace

std::string Write() {
    std::string text;
    char line[160];
    for (const Group& g : groups) {
        snprintf(line, sizeof(line), "group %s %d %f %f %f %f %f\n", g.key, g.enabled, g.color[0], g.color[1], g.color[2], g.strength, g.brightness);
        text += line;
    }
    Shared lock;
    for (auto& s : g_saved) {
        snprintf(line, sizeof(line), "shader %s %016llx\n", s.second == kNone ? "None" : groups[s.second].key, static_cast<unsigned long long>(s.first));
        text += line;
    }
    return text;
}

void Read(const std::string& text) {
    std::unordered_map<uint64_t, int> saved;
    for (size_t at = 0; at < text.size();) {
        size_t end = std::min(text.find('\n', at), text.size());
        ReadLine(text.substr(at, end - at).c_str(), saved);
        at = end + 1;
    }
    Exclusive lock;
    g_saved = std::move(saved);
    for (auto& e : g_entries) Sort(e.get());
}

// ---------------------------------------------------------------- settings file

void Load(HMODULE self) {
    for (Group& g : groups) fade::Add((std::string("light.") + g.key).c_str(), g.color);
    wchar_t path[MAX_PATH];
    DWORD n = GetModuleFileNameW(self, path, MAX_PATH);
    if (!n || n >= MAX_PATH) return;
    g_folder = path;
    g_folder.resize(g_folder.find_last_of(L'\\') + 1);

    LoadLabels();
    FILE* f = _wfopen(File(L"FarCry5Trainer.ini").c_str(), L"r");
    if (!f) return;
    char line[256];
    int version = 1;
    while (fgets(line, sizeof(line), f)) {
        if (sscanf(line, "version %d", &version) == 1) continue;
        // Before version 2, "Sky" and "Sun" were groups of shaders. What people added as the sky were
        // clouds, and the sun is now found by name, so that group's shaders are dropped.
        if (version < 2 && (!strncmp(line, "group Sun", 9) || !strncmp(line, "shader Sun", 10))) continue;
        // The moon and leaves once had to be added to a group by hand. Now they have their own, found by name.
        if (version < 3 && strstr(line, "25bb06d67271a538")) continue;
        if (version < 4 && strstr(line, "5062f510ecf17eff")) continue;
        std::string now = line;
        for (const char* old : {"group Sky", "shader Sky"})
            if (version < 2 && !now.compare(0, strlen(old), old)) now.replace(strlen(old) - 3, 3, "Clouds");
        ReadLine(now.c_str(), g_saved);
    }
    fclose(f);
}

void Save() {
    if (g_folder.empty()) return;
    FILE* f = _wfopen(File(L"FarCry5Trainer.ini").c_str(), L"w");
    if (!f) { Log("Could not write FarCry5Trainer.ini"); return; }
    fprintf(f, "version 4\n%s", Write().c_str());
    fclose(f);
}

// ---------------------------------------------------------------- hooks

void OnCreatePixel(ID3D11PixelShader* shader, const void* code, SIZE_T size) { Register(shader, code, size, false); }
void OnCreateCompute(ID3D11ComputeShader* shader, const void* code, SIZE_T size) { Register(shader, code, size, true); }

ID3D11DeviceChild* BeginSet(ID3D11DeviceChild* shader, bool plain, ID3D11Buffer** constants) {
    AcquireSRWLockShared(&g_lock);
    if (!shader) return shader;
    auto it = g_byPointer.find(shader);
    if (it == g_byPointer.end()) {
        InterlockedIncrement(&g_unknown);
        return shader;
    }
    Entry* e = it->second;
    e->lastFrame = g_frame;
    if (!e->copy || !plain) return shader;
    *constants = g_constants;
    return e->copy;
}

void EndSet() { ReleaseSRWLockShared(&g_lock); }

// ---------------------------------------------------------------- per frame

void SendConstants(ID3D11Device* device, ID3D11DeviceContext* context) {
    float rows[kLooks * 2][4];
    for (int i = 0; i < kLooks; i++) LookOf(i, rows + i * 2);
    if (!g_constants) {
        D3D11_BUFFER_DESC d = {sizeof(rows), D3D11_USAGE_DEFAULT, D3D11_BIND_CONSTANT_BUFFER, 0, 0, 0};
        D3D11_SUBRESOURCE_DATA data = {rows, 0, 0};
        ID3D11Buffer* made = nullptr;
        if (FAILED(device->CreateBuffer(&d, &data, &made))) return;
        Exclusive lock;
        g_constants = made;
    } else if (memcmp(rows, g_sent, sizeof(rows))) {
        context->UpdateSubresource(g_constants, 0, nullptr, rows, 0, 0);
    }
    memcpy(g_sent, rows, sizeof(rows));
}

void Frame(ID3D11Device* device, ID3D11DeviceContext* context) {
    SendConstants(device, context);
    struct Job { Entry* e; int look; ID3D11DeviceChild* copy; bool usable; };
    std::vector<Job> jobs;
    {
        Shared lock;
        uint32_t lights = 0;  // the ones that are switched on
        for (int i = 0; i < kLights; i++) if (groups[i].enabled) lights |= 1u << i;
        for (Group& g : groups) g.count = 0;
        g_stats = {};
        g_stats.unknown = int(InterlockedExchange(&g_unknown, 0));
        for (auto& p : g_entries) {
            Entry* e = p.get();
            for (int i = 0; i < kLights; i++) groups[i].count += e->lights >> i & 1;
            if (e->group != kNone) groups[e->group].count++;
            if (!e->compute) {
                g_stats.created++;
                if (e->lastFrame == g_frame) {
                    g_stats.seen++;
                    if (e->usable) g_stats.usable++;
                }
            }
            int look = e->group != kNone && groups[e->group].enabled ? e->group : kNone;
            if (look == kSunItself && e->sun == SunPart::kDisc) look = kSunDisc;
            if (g_pink == e->hash) look = kPink;
            if (!e->usable) look = kNone;
            if (look == kNone && !(e->lights & lights)) look = kNoCopy;
            if (g_suspended || !g_constants) look = kNoCopy;
            if (look != e->copyLook) jobs.push_back({e, look, nullptr, e->usable});
        }
    }
    for (Job& j : jobs) {
        if (j.look == kNoCopy) continue;
        const std::vector<uint8_t>& original = j.e->code;
        // The caller marks this thread, so the hook does not record our own copies.
        auto make = [&](int output) {
            std::vector<uint8_t> code = PatchShader(original.data(), original.size(), output, kLooks);
            if (code.empty()) return false;
            HRESULT hr;
            if (j.e->compute) {
                ID3D11ComputeShader* s = nullptr;
                hr = device->CreateComputeShader(code.data(), code.size(), nullptr, &s);
                j.copy = s;
            } else {
                ID3D11PixelShader* s = nullptr;
                hr = device->CreatePixelShader(code.data(), code.size(), nullptr, &s);
                j.copy = s;
            }
            if (FAILED(hr)) {
                j.copy = nullptr;
                Log("Windows refused the copy of shader %016llx: 0x%08lX", static_cast<unsigned long long>(j.e->hash), static_cast<unsigned long>(hr));
            }
            return SUCCEEDED(hr);
        };
        if (j.look != kNone && !make(j.look)) {
            j.usable = false;
            j.look = kNone;
        }
        if (j.look == kNone && j.e->lights && !make(kNone)) j.e->lights = 0;
    }
    if (!jobs.empty()) {
        Exclusive lock;
        for (Job& j : jobs) {
            if (j.e->copy) g_copies.erase(j.e->copy);
            std::swap(j.e->copy, j.copy);
            if (j.e->copy) g_copies[j.e->copy] = j.e->hash;
            j.e->usable = j.usable;
            j.e->copyLook = j.e->copy ? j.look : kNoCopy;
        }
    }
    for (Job& j : jobs) if (j.copy) j.copy->Release();
    InterlockedIncrement(&g_frame);
}

void SetSuspended(bool suspended) { g_suspended = suspended; }

void Reset() {
    Exclusive lock;
    g_copies.clear();
    for (auto& e : g_entries) {
        if (e->copy) e->copy->Release();
        e->copy = nullptr;
        e->copyLook = kNoCopy;
    }
    if (g_constants) g_constants->Release();
    g_constants = nullptr;
}

void ClearGroup(int group) {
    Exclusive lock;
    for (auto& s : g_saved) if (s.second == group) s.second = kNone;
    for (auto& e : g_entries) {
        if (e->group != group) continue;
        e->group = kNone;
        g_saved[e->hash] = kNone;
    }
}

Stats LastFrame() { return g_stats; }

// ---------------------------------------------------------------- picking

void SetPink(uint64_t hash) { g_pink = hash; }
uint64_t Pink() { return g_pink; }
void SetWindow(HWND hwnd) { g_window = hwnd; }
HWND Window() { return g_window; }

void Assign(uint64_t hash, int group) {
    Exclusive lock;
    auto it = g_byHash.find(hash);
    if (it == g_byHash.end()) return;
    it->second->group = group;
    g_saved[hash] = group;
    if (g_labels.count(hash)) SaveLabels();
}

std::string Label(uint64_t hash) {
    Shared lock;
    auto it = g_labels.find(hash);
    return it == g_labels.end() ? "" : it->second;
}

void SetLabel(uint64_t hash, const char* label) {
    std::string text;
    for (const char* p = label; *p; p++) if (*p != '"' && uint8_t(*p) >= 32) text += *p;
    Exclusive lock;
    if (text.empty()) g_labels.erase(hash);
    else g_labels[hash] = text;
    SaveLabels();
}

std::string GameNameOf(uint64_t hash) {
    Shared lock;
    auto it = g_byHash.find(hash);
    return it == g_byHash.end() ? "" : it->second->gameName;
}

std::vector<std::pair<uint32_t, std::string>> TexturesOf(uint64_t hash) {
    Shared lock;
    auto it = g_byHash.find(hash);
    if (it == g_byHash.end()) return {};
    return TextureNames(it->second->code.data(), it->second->code.size());
}

int GroupOf(uint64_t hash) {
    Shared lock;
    auto it = g_byHash.find(hash);
    return it == g_byHash.end() ? kNone : it->second->group;
}

bool Usable(uint64_t hash) {
    Shared lock;
    auto it = g_byHash.find(hash);
    return it != g_byHash.end() && it->second->usable && !it->second->compute;
}

uint64_t HashOf(void* shader) {
    Shared lock;
    auto it = g_byPointer.find(shader);
    if (it != g_byPointer.end()) return it->second->hash;
    auto copy = g_copies.find(shader);
    return copy == g_copies.end() ? 0 : copy->second;
}

int Dump() {
    std::wstring dir = g_folder + L"shaders";
    if (g_folder.empty() || (!CreateDirectoryW(dir.c_str(), nullptr) && GetLastError() != ERROR_ALREADY_EXISTS)) return -1;
    Shared lock;
    int written = 0;
    for (auto& e : g_entries) {
        if (g_frame - e->lastFrame >= 30) continue;
        wchar_t name[64];
        swprintf(name, 64, L"\\%ls_%016llx.dxbc", e->compute ? L"cs" : L"ps", static_cast<unsigned long long>(e->hash));
        if (GetFileAttributesW((dir + name).c_str()) != INVALID_FILE_ATTRIBUTES) continue;  // saved before
        FILE* f = _wfopen((dir + name).c_str(), L"wb");
        if (!f) return -1;
        bool ok = fwrite(e->code.data(), 1, e->code.size(), f) == e->code.size();
        fclose(f);
        if (!ok) return -1;
        written++;
    }
    return written;
}

}  // namespace shaders

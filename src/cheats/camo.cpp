#include "cheats/camo.h"

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#include "game/log.h"

namespace camo {
namespace {

using Bytes = std::vector<uint8_t>;

// Black Ops 3 keeps the larger sizes of its images in packs, under a number for each size. The numbers are from
// the game's own list of images, for the ones that the material mtl_t7_camo_summertime_cherry_fizz uses.
const wchar_t kPack[] = L"\\zone\\base_patch_tu23.xpak";
struct Image {
    const char* name;
    DXGI_FORMAT format;
    UINT width, sizes;
    uint64_t keys[4];  // the largest first, each half as wide as the one before
};
const Image kImage[kImages] = {
    {"i_mtl_p7_zm_sha_crystal_c", DXGI_FORMAT_BC7_UNORM_SRGB, 256, 3, {0x4bfafbe514eea302, 0x2ddcebef48639188, 0x01d10461db014cec}},
    {"i_t7_camo_rainbow_opal_c", DXGI_FORMAT_BC3_UNORM_SRGB, 1024, 4, {0x61256da60811da1e, 0x5192caa4dc4fa7fc, 0x2048ecf30b7ea9fb, 0x1c1dc69ee22d88ac}},
    {"i_t7_camo_pap_dlc4_01_e3", DXGI_FORMAT_BC3_UNORM_SRGB, 1024, 4, {0x632da27759a0bc03, 0x5b1c8e46eab6ff6e, 0x3e693a69a4fa6877, 0x0eeb1953ab2a77d9}}};

std::wstring g_folder;  // of the trainer
ID3D11ShaderResourceView* g_views[kImages];
std::wstring g_pack;  // empty when there is none
bool g_looked;

struct File {
    FILE* f;
    explicit File(const std::wstring& path) : f(_wfopen(path.c_str(), L"rb")) {}
    ~File() { if (f) fclose(f); }
    File(const File&) = delete;
    File& operator=(const File&) = delete;
    bool Read(uint64_t at, void* out, size_t size) { return !_fseeki64(f, int64_t(at), SEEK_SET) && fread(out, 1, size, f) == size; }
};

std::wstring Wide(const std::string& s) {
    std::wstring out(size_t(MultiByteToWideChar(CP_UTF8, 0, s.data(), int(s.size()), nullptr, 0)), 0);
    MultiByteToWideChar(CP_UTF8, 0, s.data(), int(s.size()), &out[0], int(out.size()));
    return out;
}

// The text of a small file, empty when there is none.
std::string Text(const std::wstring& path) {
    File file(path);
    if (!file.f) return {};
    std::string text(1 << 20, 0);
    text.resize(fread(&text[0], 1, text.size(), file.f));
    return text;
}

// Where Black Ops 3 may be: the folder named in blackops3.txt, then the game folders of Steam.
std::vector<std::wstring> Places() {
    std::vector<std::wstring> places;
    std::string own = Text(g_folder + L"\\blackops3.txt");
    if (!own.compare(0, 3, "\xEF\xBB\xBF")) own.erase(0, 3);
    own = own.substr(0, own.find_first_of("\r\n"));
    while (!own.empty() && strchr("\" \\/", own.back())) own.pop_back();
    while (!own.empty() && strchr("\" ", own.front())) own.erase(0, 1);
    if (!own.empty()) places.push_back(Wide(own));

    const wchar_t kGame[] = L"\\steamapps\\common\\Call of Duty Black Ops III";
    wchar_t steam[MAX_PATH] = {};
    DWORD size = sizeof(steam) - sizeof(wchar_t);
    if (RegGetValueW(HKEY_CURRENT_USER, L"Software\\Valve\\Steam", L"SteamPath", RRF_RT_REG_SZ, nullptr, steam, &size)) return places;
    places.push_back(std::wstring(steam) + kGame);
    // Every other folder is a line like "path" "F:\\SteamLibrary".
    std::string list = Text(std::wstring(steam) + L"\\steamapps\\libraryfolders.vdf");
    for (size_t at = 0; (at = list.find("\"path\"", at)) != std::string::npos;) {
        size_t from = list.find('"', at + 6), to = from == std::string::npos ? from : list.find('"', from + 1);
        if (to == std::string::npos) break;
        std::string path;
        for (size_t i = from + 1; i < to; i++) {
            path += list[i];
            if (list[i] == '\\' && list[i + 1] == '\\') i++;
        }
        places.push_back(Wide(path) + kGame);
        at = to;
    }
    return places;
}

// Adds what a block of LZ4 holds. False when the block is damaged.
bool Unpack(const uint8_t* in, size_t size, Bytes& out, size_t most) {
    const uint8_t* end = in + size;
    const size_t start = out.size();
    auto length = [&](size_t& n) {
        if (n != 15) return true;
        for (uint8_t more = 255; more == 255; n += more) {
            if (in == end) return false;
            more = *in++;
        }
        return true;
    };
    while (in < end) {
        const uint8_t token = *in++;
        size_t plain = token >> 4, copy = token & 15;
        if (!length(plain) || plain > size_t(end - in) || out.size() + plain > most) return false;
        out.insert(out.end(), in, in + plain);
        in += plain;
        if (in == end) return true;  // the last one has nothing to copy
        if (end - in < 2) return false;
        const size_t back = in[0] | in[1] << 8;
        in += 2;
        if (!length(copy) || !back || back > out.size() - start || out.size() + copy + 4 > most) return false;
        for (copy += 4; copy; copy--) out.push_back(out[out.size() - back]);
    }
    return true;
}

// An entry of the pack: groups of up to 30 pieces. Each group begins with how many there are, a place, and for each
// piece its size and in the upper 8 bits how it is packed. Groups start at multiples of 128.
bool Entry(const Bytes& raw, Bytes& out, size_t most) {
    constexpr size_t kHead = 128;
    for (size_t at = 0; at + kHead <= raw.size(); at = (at + 127) & ~size_t(127)) {
        uint32_t head[32];
        memcpy(head, &raw[at], kHead);
        if (head[0] > 30) return false;
        at += kHead;
        for (uint32_t i = 0; i < head[0]; i++) {
            const size_t size = head[2 + i] & 0xFFFFFF;
            const uint32_t how = head[2 + i] >> 24;
            if (size > raw.size() - at) return false;
            if (how == 3) {
                if (!Unpack(&raw[at], size, out, most)) return false;
            } else if (how == 0) {
                if (out.size() + size > most) return false;
                out.insert(out.end(), raw.begin() + ptrdiff_t(at), raw.begin() + ptrdiff_t(at + size));
            }  // the rest is only there to fill up
            at += size;
        }
    }
    return true;
}

// The images in all their sizes, one after the other. Without out it only checks that they are there.
bool ReadPack(File& pack, std::vector<Bytes>* out) {
    struct { uint32_t magic; uint16_t unknown, version; uint64_t one, size, count, data, dataSize, keys, keysAt, keysSize; } head;
    static_assert(sizeof(head) == 72, "layout of the pack");
    struct Key { uint64_t key, at, size; };
    if (!pack.Read(0, &head, sizeof(head)) || head.magic != 0x4950414B || !head.keys || head.keys > 1000000) return false;
    std::vector<Key> keys(size_t(head.keys));
    if (!pack.Read(head.keysAt, keys.data(), keys.size() * sizeof(Key))) return false;
    for (const Image& image : kImage)
        for (UINT i = 0; i < image.sizes; i++) {
            const Key* found = nullptr;
            for (const Key& k : keys) if (k.key == image.keys[i]) found = &k;
            const size_t side = image.width >> i, most = 2 * side * side;  // the smallest one is followed by all that are smaller still
            if (!found || found->size > 2 * most + 4096) return false;
            if (!out) continue;
            Bytes raw(size_t(found->size)), texels;
            texels.reserve(most);
            if (!pack.Read(head.data + found->at, raw.data(), raw.size()) || !Entry(raw, texels, most) || texels.size() < side * side) {
                Log("Camo: %s, %u wide, can't be read", image.name, UINT(side));
                return false;
            }
            out->push_back(std::move(texels));
        }
    return true;
}

bool Make(ID3D11Device* device, const std::vector<Bytes>& texels) {
    size_t next = 0;
    for (int n = 0; n < kImages; n++) {
        const Image& image = kImage[n];
        D3D11_SUBRESOURCE_DATA data[4] = {};
        for (UINT i = 0; i < image.sizes; i++) data[i] = {texels[next++].data(), (image.width >> i) * 4, 0};
        D3D11_TEXTURE2D_DESC td = {image.width, image.width, image.sizes, 1, image.format, {1, 0}, D3D11_USAGE_IMMUTABLE, D3D11_BIND_SHADER_RESOURCE, 0, 0};
        ID3D11Texture2D* texture = nullptr;
        if (FAILED(device->CreateTexture2D(&td, data, &texture))) return false;
        HRESULT hr = device->CreateShaderResourceView(texture, nullptr, &g_views[n]);
        texture->Release();
        if (FAILED(hr)) return false;
    }
    return true;
}

}  // namespace

void Load(HMODULE self) {
    wchar_t path[MAX_PATH] = {};
    GetModuleFileNameW(self, path, MAX_PATH);
    g_folder = path;
    g_folder.resize(g_folder.find_last_of(L"\\/") + 1);
    if (!g_folder.empty()) g_folder.pop_back();
}

bool Available() {
    if (!g_looked) {
        g_looked = true;
        for (const std::wstring& place : Places()) {
            File pack(place + kPack);
            if (!pack.f) continue;
            if (ReadPack(pack, nullptr)) {
                g_pack = place + kPack;
                Log("Camo: found %ls", g_pack.c_str());
                break;
            }
            Log("Camo: %ls does not have the images", place.c_str());
        }
        if (g_pack.empty()) Log("Camo: Black Ops 3 was not found, so there is no Cherry Fizz");
    }
    return !g_pack.empty();
}

ID3D11ShaderResourceView* const* Images(ID3D11Device* device) {
    if (!Available()) return nullptr;
    if (g_views[0]) return g_views;
    File pack(g_pack);
    std::vector<Bytes> texels;
    if (pack.f && ReadPack(pack, &texels) && Make(device, texels)) {
        Log("Camo: images read");
        return g_views;
    }
    Log("Camo: the images can't be used");
    Reset();
    g_pack.clear();
    return nullptr;
}

void Reset() {
    for (auto*& v : g_views) { if (v) v->Release(); v = nullptr; }
}

}  // namespace camo

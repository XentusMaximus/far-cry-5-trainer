// The game's archives: a .fat with 20 bytes for each file, and a .dat with what is in them.
#include "archive.h"
#include "log.h"

#include <windows.h>

#include <cstdio>
#include <cstring>

namespace archive {

namespace {

constexpr uint32_t kMagic = 0x46415432, kVersion = 10, kPacked = 2;
constexpr size_t kHead = 24, kMostFiles = 4000000, kMostSize = 64 << 20;
struct Entry { uint32_t high, low, size, place, packed; };  // the hash of the name in two halves
static_assert(sizeof(Entry) == 20, "as in the file");

struct File {
    FILE* f;
    explicit File(const std::wstring& name) : f(_wfopen(name.c_str(), L"rb")) {}
    ~File() { if (f) fclose(f); }
    bool At(uint64_t place, void* to, size_t size) { return f && !_fseeki64(f, int64_t(place), SEEK_SET) && fread(to, 1, size, f) == size; }
};

bool Find(const std::wstring& name, uint64_t hash, Entry& found) {
    File fat(name + L".fat");
    uint32_t head[kHead / 4];
    if (!fat.At(0, head, sizeof(head)) || head[0] != kMagic || head[1] != kVersion || head[5] > kMostFiles) return false;
    std::vector<Entry> part(4096);
    for (uint32_t left = head[5]; left;) {
        const size_t count = left < part.size() ? left : part.size();
        if (fread(part.data(), sizeof(Entry), count, fat.f) != count) return false;
        for (size_t i = 0; i < count; i++)
            if (part[i].high == uint32_t(hash >> 32) && part[i].low == uint32_t(hash)) { found = part[i]; return true; }
        left -= uint32_t(count);
    }
    return false;
}

}  // namespace

uint64_t NameHash(const char* path) {
    uint64_t hash = 0;
    for (; *path; path++) {
        const char c = *path >= 'A' && *path <= 'Z' ? char(*path + 32) : *path == '/' ? '\\' : *path;
        hash ^= uint8_t(c);
        for (int i = 0; i < 8; i++) hash = hash >> 1 ^ (hash & 1 ? 0xD800000000000000 : 0);
    }
    return hash;
}

bool Unpack(const uint8_t* from, size_t size, uint8_t* to, size_t room) {
    const uint8_t* const end = from + size;
    size_t done = 0;
    auto length = [&](size_t& n) {
        if (n != 15) return true;
        for (uint8_t more = 255; more == 255; n += more) {
            if (from == end) return false;
            more = *from++;
        }
        return true;
    };
    while (from < end) {
        const uint8_t token = *from++;
        size_t plain = token >> 4, copied = token & 15;
        if (!length(plain) || plain > size_t(end - from) || plain > room - done) return false;
        memcpy(to + done, from, plain);
        from += plain;
        done += plain;
        if (from == end) break;  // the last one has nothing to copy
        if (end - from < 2) return false;
        const size_t back = from[0] | from[1] << 8;
        from += 2;
        if (!length(copied)) return false;
        copied += 4;
        if (!back || back > done || copied > room - done) return false;
        for (; copied; copied--, done++) to[done] = to[done - back];
    }
    return done == room;
}

std::wstring Folder() {
    wchar_t path[MAX_PATH];
    HMODULE game = GetModuleHandleW(L"FC_m64.dll");
    const DWORD n = GetModuleFileNameW(game, path, MAX_PATH);
    if (!n || n >= MAX_PATH) return L"";
    std::wstring folder(path, n);
    folder.resize(folder.find_last_of(L'\\') + 1);
    return folder + L"..\\data_final\\pc\\";
}

bool Read(const std::wstring& folder, const std::vector<std::wstring>& archives, const char* path, std::vector<uint8_t>& out) {
    const uint64_t hash = NameHash(path);
    for (const std::wstring& name : archives) {
        Entry e;
        if (!Find(folder + name, hash, e)) continue;
        const size_t size = e.size >> 2, packed = e.packed & 0x1fffffff;
        const uint64_t place = uint64_t(e.place) << 3 | e.packed >> 29;
        const uint32_t kind = e.size & 3;
        if (!size || size > kMostSize || packed > kMostSize || (kind && kind != kPacked)) {
            Log("Archive: %s is stored in a way that is not known", path);
            continue;
        }
        File dat(folder + name + L".dat");
        out.resize(size);
        if (!kind) {
            if (dat.At(place, out.data(), size)) return true;
        } else {
            std::vector<uint8_t> raw(packed);
            if (dat.At(place, raw.data(), packed) && Unpack(raw.data(), packed, out.data(), size)) return true;
        }
        Log("Archive: %s could not be read", path);
    }
    out.clear();
    return false;
}

}  // namespace archive

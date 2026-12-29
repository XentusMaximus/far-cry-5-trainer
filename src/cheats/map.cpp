// The whole map without its fog. The game keeps one bit for each place, also in the save game, so the old ones are kept in a file.
#include "internal.h"
#include "map.h"

#include <cstdio>
#include <string>
#include <vector>

namespace entities {

volatile LONG g_mapOn;

namespace {

volatile LONG g_mapWorks = 1, g_mapWas;  // was: uncovered by us, and not put back yet
std::wstring g_mapFile;
constexpr size_t kFogWords = kFogSize / 8;
constexpr ULONGLONG kLooksAtMap = 500;

std::vector<uint64_t> ReadMapFile() {
    std::vector<uint64_t> bits(kFogWords);
    FILE* f = g_mapFile.empty() ? nullptr : _wfopen(g_mapFile.c_str(), L"rb");
    if (!f) return {};
    const bool whole = fread(bits.data(), 1, kFogSize, f) == size_t(kFogSize);
    fclose(f);
    return whole ? bits : std::vector<uint64_t>();
}

bool WriteMapFile(const std::vector<uint64_t>& bits) {
    FILE* f = g_mapFile.empty() ? nullptr : _wfopen(g_mapFile.c_str(), L"wb");
    if (!f) return false;
    const bool whole = fwrite(bits.data(), 1, kFogSize, f) == size_t(kFogSize);
    return fclose(f) == 0 && whole;
}

}  // namespace

void FollowMap() {
    static ULONGLONG last;
    if ((!g_mapOn && !g_mapWas) || !g_mapWorks) return;
    const ULONGLONG now = GetTickCount64();
    if (now - last < kLooksAtMap) return;
    last = now;
    auto change = [&] {
        Object* fog = At<Object*>(g_game.base, kFogOfWar);
        if (!fog) return;
        std::vector<uint64_t> bits(kFogWords);
        memcpy(bits.data(), fog + kFogBits, kFogSize);
        const bool all = std::all_of(bits.begin(), bits.end(), [](uint64_t b) { return b == ~0ull; });
        if (g_mapOn) {
            InterlockedExchange(&g_mapWas, 1);
            if (all) return;
            // Without the copy there would be no way back.
            if (!WriteMapFile(bits)) {
                if (InterlockedExchange(&g_mapWorks, 0)) Log("Map: the old map could not be kept in map-before.bin, so it stays covered");
                return;
            }
            memset(fog + kFogBits, 0xff, kFogSize);
            Log("Map: uncovered. The one from before is in map-before.bin");
            return;
        }
        InterlockedExchange(&g_mapWas, 0);
        const std::vector<uint64_t> before = ReadMapFile();
        if (!all || before.empty()) return;  // another save game, or nothing to go back to
        memcpy(fog + kFogBits, before.data(), kFogSize);
        Log("Map: covered again");
    };
    if (!Guarded(change) && InterlockedExchange(&g_mapWorks, 0)) Log("Map: it is not where it was expected, so it stays as it is");
}

void SetMapFile(HMODULE self) {
    wchar_t path[MAX_PATH];
    const DWORD n = GetModuleFileNameW(self, path, MAX_PATH);
    if (!n || n >= MAX_PATH) return;
    g_mapFile = path;
    g_mapFile.resize(g_mapFile.find_last_of(L'\\') + 1);
    g_mapFile += L"map-before.bin";
}
void SetMapRevealed(bool on) { InterlockedExchange(&g_mapOn, on); }
bool MapWorks() { return g_mapWorks != 0; }

}  // namespace entities

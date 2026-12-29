// Tests the reader of the archives and of the spawner's list with made-up files.
// objects_test <list.fcb> prints what is in the game's own list.
#include "game/archive.h"
#include "game/objects.h"

#include <cstdio>
#include <cstring>
#include <map>

static int g_bad;
#define CHECK(x) do { bool good_ = (x); printf("%s  %s\n", good_ ? "ok  " : "FAIL", #x); g_bad += !good_; } while (0)
using Bytes = std::vector<uint8_t>;

static void Add32(Bytes& b, uint32_t v) { for (int i = 0; i < 4; i++) b.push_back(uint8_t(v >> i * 8)); }
static void AddText(Bytes& b, const char* t) { b.push_back(uint8_t(strlen(t) + 1)); b.insert(b.end(), t, t + strlen(t) + 1); }

static Bytes MakeList() {
    Bytes b;
    Add32(b, 0x4643626e); b.resize(16);
    b.push_back(3); Add32(b, 0xc64a68f7); b.push_back(0);
    size_t type = 0;
    const char* names[] = {"vehicles:land:truck:truck.veh_truck_4cab.cult", "vehicles:_archives:old", "vehicles:air:Plane"};
    for (int i = 0; i < 3; i++) {
        b.push_back(0); Add32(b, 0x63243e40); b.push_back(3);
        Add32(b, 0x1ba57278); b.push_back(8); Add32(b, 100 + i); Add32(b, 7);
        Add32(b, 0x15193718);
        if (!i) type = b.size(), AddText(b, "GroundVehicle");
        else { const uint32_t back = uint32_t(b.size() - type); b.push_back(0xfe); Add32(b, back); }  // as in the first one
        Add32(b, 0x6ea390db); AddText(b, names[i]);
    }
    return b;
}

static void WriteFile(const std::wstring& name, const Bytes& b) { FILE* f = _wfopen(name.c_str(), L"wb"); fwrite(b.data(), 1, b.size(), f); fclose(f); }

int main(int argc, char** argv) {
    std::vector<objects::Object> list;
    if (argc > 1) {
        Bytes b;
        if (FILE* f = fopen(argv[1], "rb")) { fseek(f, 0, SEEK_END); b.resize(size_t(ftell(f))); rewind(f); b.resize(fread(b.data(), 1, b.size(), f)); fclose(f); }
        if (!objects::Parse(b, list)) { printf("not a list\n"); return 1; }
        for (auto& o : list) printf("%s | %s | %s | %llu\n", objects::kKindNames[o.kind], o.name.c_str(), o.path.c_str(), static_cast<unsigned long long>(o.id));
        return 0;
    }
    const Bytes b = MakeList();
    CHECK(objects::Parse(b, list) && list.size() == 2);
    CHECK(list[0].path == "vehicles:air:Plane" && list[0].id == (7ull << 32 | 102) && list[0].kind == objects::kVehicles && list[1].name == "Truck 4cab cult");
    bool fine = true;
    for (size_t n = 0; n < b.size(); n++) fine = fine && !objects::Parse(Bytes(b.begin(), b.begin() + n), list);
    CHECK(fine);  // a file that ends too early
    for (size_t n = 16; n < b.size(); n++) for (int v : {0, 0xfe, 0xff}) { Bytes c = b; c[n] = uint8_t(v); objects::Parse(c, list); }

    using objects::KindOf;
    CHECK(KindOf("PickupPremiumCurrencyStatic", "a:silverbar") == objects::kAll && KindOf("PickupItemStatic", "a:uni042_key") == objects::kAll && KindOf("PickupItemStatic", "a:medkit") == objects::kItems);
    CHECK(KindOf("PawnPlayer", "a:b") == objects::kAll && KindOf("PawnMercWolfskin", "a:b") == objects::kPeople && KindOf("AnimalTrapObject", "a:b") == objects::kProps);

    const uint8_t packed[] = {0x35, 'a', 'b', 'c', 3, 0, 0x10, 'x'};  // "abc", 9 bytes from 3 back, "x"
    uint8_t out[14] = {};
    CHECK(archive::Unpack(packed, sizeof(packed), out, 13) && !memcmp(out, "abcabcabcabcx", 13) && !archive::Unpack(packed, sizeof(packed), out, 12) && !archive::Unpack(packed, 5, out, 13));
    CHECK(archive::NameHash("A/B") == archive::NameHash("a\\b") && archive::NameHash("a") != archive::NameHash("b"));
    Bytes fat, dat(16), got;
    dat.insert(dat.end(), packed, packed + sizeof(packed));
    const uint64_t hash = archive::NameHash("some\\file.bin");
    Add32(fat, 0x46415432); Add32(fat, 10); fat.resize(20); Add32(fat, 1);
    Add32(fat, uint32_t(hash >> 32)); Add32(fat, uint32_t(hash)); Add32(fat, 13 << 2 | 2); Add32(fat, 16 >> 3); Add32(fat, sizeof(packed));
    WriteFile(L"objects_test.fat", fat); WriteFile(L"objects_test.dat", dat);
    CHECK(archive::Read(L"", {L"none", L"objects_test"}, "some\\file.bin", got) && got.size() == 13 && !memcmp(got.data(), "abcabcabcabcx", 13));
    CHECK(!archive::Read(L"", {L"none", L"objects_test"}, "other", got) && got.empty());
    remove("objects_test.fat"); remove("objects_test.dat");
    printf(g_bad ? "%d failed\n" : "all ok\n", g_bad);
    return g_bad != 0;
}

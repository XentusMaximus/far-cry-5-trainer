// The list of what can be spawned, from generated\worlds\fc5_main\entitylibrary.fcb.
#include "objects.h"
#include "archive.h"
#include "log.h"

#include <windows.h>

#include <algorithm>
#include <atomic>
#include <cstring>

namespace objects {

const char* const kKindNames[kKinds] = {"Everything", "Vehicles", "People", "Animals", "Weapons", "Items and ammo", "Props", "Nature", "Lights and effects"};

namespace {

constexpr char kFile[] = "generated\\worlds\\fc5_main\\entitylibrary.fcb";
constexpr uint32_t kMagic = 0x4643626e;  // "nbCF"
constexpr uint32_t kId = 0x1ba57278, kPath = 0x6ea390db, kType = 0x15193718;
constexpr size_t kStart = 16;

std::atomic<int> g_state{kNotRead};
std::vector<Object> g_list;  // not changed once the state is kReady

struct Reader {
    const std::vector<uint8_t>& d;
    size_t at;
    bool ok = true;

    bool Has(size_t n) { return ok = ok && at <= d.size() && n <= d.size() - at; }
    uint32_t U32() {
        uint32_t v = 0;
        if (Has(4)) memcpy(&v, &d[at], 4), at += 4;
        return v;
    }
    // A small number is one byte. 0xFF: four bytes follow. 0xFE: the same as so many bytes earlier in the file, which is then in back.
    uint32_t Count(size_t* back) {
        *back = 0;
        const size_t from = at;
        if (!Has(1)) return 0;
        const uint8_t first = d[at++];
        if (first < 0xfe) return first;
        const uint32_t v = U32();
        if (first == 0xff) return v;
        if (!v || v > from) ok = false;
        else *back = from - v;
        return 0;
    }
    // Takes the value of a field to out.
    void Value(std::string& out) {
        size_t back, unused, after = 0;
        uint32_t size = Count(&back);
        if (ok && back) {
            after = at;
            at = back;
            size = Count(&unused);
            if (unused) ok = false;
        }
        if (Has(size)) out.assign(reinterpret_cast<const char*>(d.data()) + at, size), at += size;
        if (after) at = after;
    }
};

bool HasAny(const std::string& text, std::initializer_list<const char*> parts) {
    for (const char* p : parts) if (text.find(p) != std::string::npos) return true;
    return false;
}

bool Starts(const std::string& text, const char* with) { return !text.compare(0, strlen(with), with); }
bool Ends(const std::string& text, const char* with) {
    const size_t n = strlen(with);
    return text.size() >= n && !text.compare(text.size() - n, n, with);
}

DWORD WINAPI ReadList(void*) {
    std::vector<uint8_t> file;
    std::vector<Object> list;
    // The archives that belong to the campaign, the newest one first.
    const bool ok = archive::Read(archive::Folder(), {L"patch", L"worlds\\farcry5", L"worlds\\installpkg"}, kFile, file) && Parse(file, list) && !list.empty();
    if (ok) g_list.swap(list);
    Log(ok ? "Spawner: %d things to spawn" : "Spawner: the game's list was not found (%d)", ok ? int(g_list.size()) : int(file.size()));
    g_state = ok ? kReady : kFailed;
    return 0;
}

}  // namespace

std::string NameOf(const std::string& path) {
    std::string last = path.substr(path.find_last_of(":/") + 1), out;
    std::vector<std::string> words;
    std::string word;
    // Each part after a dot says the ones before it once more, so a word only counts once. Numbers can come back.
    for (size_t i = 0; i <= last.size(); i++) {
        const char c = i < last.size() ? last[i] : '.';
        if (c != '.' && c != '_' && c != ' ' && c != '-') { word += c; continue; }
        static const struct { const char *shortly, *full; } kLong[] = {{"rk", "rock"}, {"tr", "tree"}, {"bs", "bush"}, {"sa", "sapling"}, {"dl", "decal"}, {"lrg", "large"}, {"bkp", "piece"}, {"antlers", "with antlers"}};
        static const char* const kLeftOut[] = {"veh", "npc", "base", "wpn", "gp", "bio", "att", "prst", "playgo", "notposedriven", "nosystemicuse"};
        for (const auto& l : kLong) if (word == l.shortly) word = l.full;
        bool skip = word.empty();
        for (const char* l : kLeftOut) if (word == l) skip = true;
        if (!skip && !(word[0] >= '0' && word[0] <= '9' && word.size() < 3)) skip = std::find(words.begin(), words.end(), word) != words.end();
        if (!skip) words.push_back(word);
        word.clear();
    }
    for (const std::string& w : words) out += (out.empty() ? "" : " ") + w;
    if (out.empty()) out = last;
    if (!out.empty() && out[0] >= 'a' && out[0] <= 'z') out[0] -= 32;
    return out;
}

Kind KindOf(const std::string& type, const std::string& path) {
    const std::string last = path.substr(path.find_last_of(":/") + 1);
    // Leftovers of older games, of the other campaigns and of the game's makers.
    if (HasAny(path, {"_archives", "_fc3", "_fc4", "/fc3", "zzz", "dlc", "ige_", "testdata", "debug", "prototyping", "placeholder", "donotuse", "do_not_", "donot", "delete", "_cut_"})) return kAll;
    // Things of missions, what is collected, and what is sold for real money. These could change how far somebody is.
    if (HasAny(last, {"special_key", "collectible", "intel_", "keycard", "silverbar", "silversbar", "missionitem", "questgiver", "premium", "_ulc", ".ulc", "ubiclub", "e3_"})) return kAll;
    if (type == "WingsuitVehicle") return kAll;
    // "uni042_..." belongs to the mission with that number.
    for (size_t i = last.find("uni"); i != std::string::npos; i = last.find("uni", i + 1)) if (i + 3 < last.size() && last[i + 3] >= '0' && last[i + 3] <= '9') return kAll;
    if (Ends(type, "Vehicle")) return kVehicles;
    if (type == "PawnMercWolfskin" || type == "PawnCorpseWolfskin") return kPeople;
    if (Starts(type, "Animal") && Ends(type, "Wolfskin")) return kAnimals;
    if (type == "PickupWeapon" || type == "PickupGadget" || type == "WeaponMount" || type == "IED") return kWeapons;
    if (type == "PickupItemStatic" || type == "PickupMultipleAmmo" || type == "PickupAmmo" || type == "PickupAmmoPileStatic" || type == "PickupArmor" || type == "LootContainer") return kItems;
    for (const char* t : {"OmniLight", "SpotLight", "NewParticlesEffect"}) if (type == t) return kLights;
    if (type == "Realtree") return kNature;
    for (const char* t : {"StaticObject", "PhysicsObject", "AnimatedObject", "OmniAnimatedObject", "HingedDoor", "Ladder", "StaticToDynamicObject", "OmniObject", "LiquidPropaneTank", "Toy", "AnimalTrapObject",
                          "VisualObject", "VisualScalableObject"})
        if (type == t) return Starts(path, "biomes") ? kNature : kProps;
    return kAll;
}

bool Parse(const std::vector<uint8_t>& file, std::vector<Object>& out) {
    out.clear();
    Reader r{file, 0};
    if (r.U32() != kMagic) return false;
    r.at = kStart;
    size_t back;
    const uint32_t count = r.Count(&back);
    r.U32();  // the type of the whole
    if (!r.ok || back || r.Count(&back) || back || count > 1000000) return false;
    for (uint32_t i = 0; i < count; i++) {
        const uint32_t inside = r.Count(&back);
        r.U32();
        const uint32_t fields = r.ok && !back && !inside ? r.Count(&back) : 0;
        if (!r.ok || back || inside) return false;
        std::string id, type, path, value;
        for (uint32_t k = 0; k < fields && r.ok; k++) {
            const uint32_t name = r.U32();
            r.Value(value);
            if (name == kId) id = value;
            else if (name == kPath) path = value.c_str();  // up to the 0 at its end
            else if (name == kType) type = value.c_str();
        }
        if (!r.ok) return false;
        const Kind kind = KindOf(type, path);
        if (id.size() != 8 || kind == kAll) continue;
        Object o;
        memcpy(&o.id, id.data(), 8);
        o.kind = kind;
        o.name = NameOf(path);
        o.path = path;
        o.find = o.name + " " + path;
        for (char& c : o.find) c = c >= 'A' && c <= 'Z' ? char(c + 32) : c == '_' ? ' ' : c;
        out.push_back(std::move(o));
    }
    std::sort(out.begin(), out.end(), [](const Object& a, const Object& b) { return a.name != b.name ? a.name < b.name : a.path < b.path; });
    return true;
}

State Load() {
    int none = kNotRead;
    if (g_state.compare_exchange_strong(none, kReading)) {
        HANDLE thread = CreateThread(nullptr, 0, ReadList, nullptr, 0, nullptr);
        if (thread) CloseHandle(thread);
        else g_state = kFailed;
    }
    return State(g_state.load());
}

const std::vector<Object>& List() { return g_list; }

}  // namespace objects

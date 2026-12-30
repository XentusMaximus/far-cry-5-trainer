// Runs the files that read and change the game against the game's own FC_m64.dll, which is loaded without being started,
// with a person and a player built by hand in memory.
// Usage: entities_test.exe path\to\FC_m64.dll
// All in one, so that the tests reach what the files keep to themselves.
#include <functional>

#include "../src/game/memory.cpp"
#include "../src/game/entities.cpp"
#include "../src/game/hidden.cpp"
#include "../src/game/names.cpp"
#include "../src/cheats/aim.cpp"
#include "../src/cheats/aura.cpp"
#include "../src/cheats/blur.cpp"
#include "../src/cheats/burning.cpp"
#include "../src/cheats/penetration.cpp"
#include "../src/cheats/dummy.cpp"
#include "../src/cheats/clock.cpp"
#include "../src/cheats/vehicle.cpp"
#include "../src/cheats/noclip.cpp"
#include "../src/cheats/gravity.cpp"
#include "../src/cheats/wingsuit.cpp"
#include "../src/cheats/travel.cpp"
#include "../src/cheats/spawner.cpp"
#include "../src/cheats/mappick.cpp"
#include "../src/cheats/map.cpp"
#include "../src/cheats/weather.cpp"
#include "../src/cheats/bob.cpp"
#include "../src/cheats/hands.cpp"
#include "../src/cheats/classics.cpp"
#include "../src/cheats/damage.cpp"
#include "../src/cheats/kills.cpp"
#include "../src/cheats/body.cpp"
#include "../src/cheats/hud.cpp"
#include "../src/cheats/hudcolors.cpp"
#include "fake_body.h"
#include "../src/cheats/reticle.cpp"
#include "../src/cheats/grip.cpp"
#include "../src/cheats/moves.cpp"
#include "../src/cheats/projectiles.cpp"
#include "../src/cheats/flight.cpp"
#include "../src/cheats/melee.cpp"
#include "../src/cheats/spin.cpp"
#include "../src/cheats/throws.cpp"
#include "../src/cheats/tracers.cpp"
#include "../src/cheats/view.cpp"
#include "../src/cheats/weapons.cpp"
#include <algorithm>
#include <cstdio>
using namespace entities;

namespace bound { std::atomic<bool> wanted{true}; }  // "Faster drawing"
static int g_keptThings;
namespace perf { void Kept(int things) { g_keptThings += things; } }

static int g_bad;
#define CHECK(x) do { bool good_ = (x); printf("%s  %s\n", good_ ? "ok  " : "FAIL", #x); g_bad += !good_; } while (0)

template <typename T> static void Put(void* object, size_t offset, T value) { memcpy(static_cast<uint8_t*>(object) + offset, &value, sizeof(T)); }
static uint8_t* New(size_t size) { return static_cast<uint8_t*>(VirtualAlloc(nullptr, size, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE)); }

static uint8_t *g_graphicType, *g_countersType, *g_agentType, *g_skeletonNow, *g_animalAgentType;
static uint8_t* GraphicType(uint8_t*) { return g_graphicType; }
static uint8_t* CountersType(uint8_t*) { return g_countersType; }
static uint8_t* AgentType(uint8_t*) { return g_agentType; }
static uint8_t* AnimalAgentType(uint8_t*) { return g_animalAgentType; }
static uint8_t* Skeleton(uint8_t*) { return g_skeletonNow; }

struct Fake {
    uint8_t *pawn = New(0x4000), *handle = New(64), *entity = New(0x200), *health = New(64), *agent = New(0x1000), *graphic = New(0x1000);
    Fake(uint64_t id, float x) {
        Put(pawn, 8, handle); Put(handle, 0, id); Put(handle, 8, LONG(1)); Put(handle, 0x10, entity); Put(entity, 8, id);
        Put(entity, 0x60, x); Put(entity, 0x64, 20.0f); Put(entity, 0x68, 30.0f);
        void** list = reinterpret_cast<void**>(New(64));
        uint8_t* counters = New(1024);
        auto table = [](void* type) { void** t = reinterpret_cast<void**>(New(1024)); t[1] = type; return t; };
        void** g = table(reinterpret_cast<void*>(&GraphicType));
        g[kSkeletonIndex] = reinterpret_cast<void*>(&Skeleton);
        Put(graphic, 0, g); Put(counters, 0, table(reinterpret_cast<void*>(&CountersType))); Put(agent, 0, table(reinterpret_cast<void*>(&AgentType)));
        list[2] = graphic; list[3] = counters; list[4] = agent;
        Put(entity, 0xA8, list); Put(entity, 0xB4, 5u);
        Put(counters, 0x48, health); Put(health, 0x18, 75.0f); Put(health, 0x1C, 100.0f);
        const float m[4][4] = {{0, 1, 0, 0}, {-1, 0, 0, 0}, {0, 0, 1, 0}, {x, 20, 30, 1}};  // turned by 90 degrees
        memcpy(graphic + 0x2A0, m, sizeof(m));
    }
};

// A job with two inputs, one output and a count, as the game packs it. Calls the game's own readers on it.
static uint8_t* g_out;
static void AllHidden(uint8_t*) { g_out[0] = g_out[1] = g_out[2] = 1; }
static void TestFarHidden(uint8_t* base) {
    uint8_t *job = New(256), *args = job + 0x50, *context = New(64);
    Box* boxes = reinterpret_cast<Box*>(New(256));
    g_out = New(16);
    boxes[0] = {{12, 19, 30}, {14, 21, 32}};    // around the enemy
    boxes[1] = {{12, 19, 40}, {14, 21, 42}};    // above
    boxes[2] = {{50, 50, 30}, {60, 60, 32}};    // far away
    // Two kinds of inputs come before the outputs; how the game splits them does not matter for the sums.
    Put(args, 0, uint32_t(2 | 0 << 5 | 0 << 10 | 1 << 15 | 1 << 20));
    Put(args, 8, context); Put(args, 16, boxes); Put(args, 24, g_out); Put(args, 32, uint64_t(3));
    uint8_t* list = args;
    auto input = reinterpret_cast<uint8_t* (*)(uint8_t**, unsigned)>(base + 0x2f12f0);
    auto output = reinterpret_cast<uint8_t* (*)(uint8_t**, unsigned)>(base + 0x2f1320);
    auto number = reinterpret_cast<uint64_t (*)(uint8_t**, unsigned)>(base + 0x2f1350);
    CHECK(input(&list, 1) == reinterpret_cast<uint8_t*>(boxes) && output(&list, 0) == g_out && number(&list, 0) == 3);

    void** pointer = reinterpret_cast<void**>(base + kFarTestPointer);
    HookHiddenTest();
    CHECK(!g_farTried);  // the game has not filled it in yet
    DWORD old;
    VirtualProtect(pointer, 8, PAGE_READWRITE, &old);
    *pointer = base + kFarTest.at;
    HookHiddenTest();
    CHECK(*pointer == reinterpret_cast<void*>(&FarTest) && g_farTest == reinterpret_cast<JobFn>(base + kFarTest.at));
    g_farTest = &AllHidden;
    FarTest(job);
    CHECK(g_out[0] == 1 && g_out[1] == 1 && g_out[2] == 1);
    Person at13 = {}; at13.position[0] = 13; at13.position[1] = 20; at13.position[2] = 30;
    KeepDrawn({PlaceOf(at13)});
    FarTest(job);
    CHECK(g_out[0] == 0 && g_out[1] == 1 && g_out[2] == 1);
}

// The other job, with the game's own code: everything on the screen counts as behind something.
static void TestHidden(uint8_t* base) {
    uint8_t *job = New(256), *args = job + 0x50, *item = New(0x200), *things = New(0x1000), *boxes = New(0x1000), *buffer = New(0x40000);
    uint32_t *found = reinterpret_cast<uint32_t*>(New(64)), *numbers = reinterpret_cast<uint32_t*>(New(256)), *one = reinterpret_cast<uint32_t*>(New(64));
    *one = 1;
    // Its matrix puts everything near the middle of the screen, at half the depth.
    Put(buffer, 0, 0.001f); Put(buffer, 0x14, 0.001f); Put(buffer, 0x38, 0.5f); Put(buffer, 0x3C, 1.0f);
    auto thing = [](uint8_t* list, int i, float x, float y, float z, float half, uint32_t number, float farthest = 1000) {
        uint8_t* t = list + i * 0x40;
        const float at[3] = {x, y, z};
        for (int k = 0; k < 3; k++) { Put(t, k * 4, at[k]); Put(t, 0x10 + k * 4, at[k] - half); Put(t, 0x1C + k * 4, at[k] + half); Put(t, 0x30 + k * 4, at[k]); }
        Put(t, 0xC, half); Put(t, 0x28, farthest); Put(t, 0x2C, number);
    };
    const uint32_t precise = 0x40000000, box = 0x80000000;
    thing(things, 0, 13, 20, 31, 1, 100 | precise);             // the enemy, as a ball
    thing(things, 1, 13, 20, 31, 1, 101 | precise | box);       // and as a box
    thing(things, 2, 50, 50, 31, 1, 102 | precise);             // somebody else
    thing(things, 3, 13, 20, 31, 1, 103 | precise, 1);          // of the enemy, that the game only draws up close
    thing(things, 4, 13, 20, 31, 60, 104 | precise | box);      // a house around the enemy
    thing(things, 5, 50, 50, 31, 1, 105);                       // the game never tests this one
    thing(things, 6, 13, 20, 31, 1, 106);                       // nor this one of the enemy
    thing(boxes, 0, 13, 20, 31, 1, 200);
    thing(boxes, 1, 50, 50, 31, 1, 201);
    static float planes[4] = {1, 0, 0, 1000}, volume[4] = {1, 0, 0, -1000};  // everything is inside of both
    static uint32_t planeCount = 1;
    Put(item, 0x00, planes); Put(item, 0x08, uint32_t(1)); Put(item, 0x18, 1.0f);
    Put(item, 0x20, things); Put(item, 0x28, boxes); Put(item, 0x30, uint32_t(7)); Put(item, 0x34, uint32_t(2)); Put(item, 0x38, 1.0f);
    Put(item, 0x48, volume); Put(item, 0x50, &planeCount); Put(item, 0x59, uint8_t(1)); Put(item, 0x5C, ~0u);
    Put(item, 0x68, buffer); Put(item, 0x7C, 1.0f); Put(item, 0x88, found); Put(item, 0x90, numbers);
    Put(args, 0, uint32_t(2)); Put(args, 8, one); Put(args, 16, item);
    auto result = [&] { std::vector<uint32_t> all(numbers, numbers + *found); std::sort(all.begin(), all.end()); return all; };
    using Numbers = std::vector<uint32_t>;

    void** pointer = reinterpret_cast<void**>(base + kHiddenTestPointer);
    HookHiddenTest();
    CHECK(!g_keepTried);
    DWORD old;
    VirtualProtect(pointer, 8, PAGE_READWRITE, &old);
    *pointer = base + kHiddenTest.at;
    HookHiddenTest();
    CHECK(*pointer == reinterpret_cast<void*>(&HiddenTest) && g_hiddenTest == reinterpret_cast<JobFn>(base + kHiddenTest.at));
    Person at13 = {}; at13.position[0] = 13; at13.position[1] = 20; at13.position[2] = 30;
    for (int kind = 0; kind < 2; kind++) {  // the game has two versions of the test
        Put(item, 0x58, uint8_t(kind));
        KeepDrawn({});
        Put(item, 0x64, uint8_t(0));
        HiddenTest(job);
        CHECK((result() == Numbers{100, 101, 102, 104, 105, 106, 200, 201}));
        for (int k = 0; k < 3; k++) Put(item, 0x70 + 4 * k, 1e6f);  // the game leaves out what looks small
        HiddenTest(job);
        const bool sizes = result().size() < 8;
        KeepDrawn({PlaceOf(at13)});
        HiddenTest(job);
        for (uint32_t n : {100, 101, 103, 200}) { const auto all = result(); CHECK(std::find(all.begin(), all.end(), n) != all.end()); }
        printf("small things are left out by version %d of the test: %d\n", kind, sizes);
        for (int k = 0; k < 3; k++) Put(item, 0x70 + 4 * k, 0.0f);
        KeepDrawn({});
        Put(item, 0x64, uint8_t(1));
        HiddenTest(job);
        CHECK((result() == Numbers{105, 106}));
        KeepDrawn({PlaceOf(at13)});
        HiddenTest(job);
        CHECK((result() == Numbers{100, 101, 103, 105, 106, 200}));
        // The game also has volumes that hide what is inside of them.
        Put(item, 0x64, uint8_t(0)); Put(item, 0x3C, uint32_t(1));
        HiddenTest(job);
        CHECK((result() == Numbers{100, 101, 103, 105, 106, 200}));
        KeepDrawn({});
        HiddenTest(job);
        CHECK((result() == Numbers{105, 106}));
        KeepDrawn({PlaceOf(at13)});
        Put(item, 0x64, uint8_t(1)); Put(item, 0x3C, uint32_t(0));
        if (kind) continue;                 // this version leaves the edge of the view to the game's other tests
        planes[3] = -1000;                  // now everything is outside of the view
        HiddenTest(job);
        printf("outside of the view: %u\n", *found);
        CHECK((result().empty() || result() == Numbers{200}));
        planes[3] = 1000;
    }
    Put(args, 16, uint64_t(0x10));          // a broken list ends this feature and not the game
    g_hiddenTest = [](uint8_t*) {};
    HiddenTest(job);
    CHECK(true);
    KeepDrawn({});

    // The game's own switches for hiding: on while there are people to keep, and then back.
    uint8_t* settings = New(0x1000);
    Put(settings, kNoOcclusion, 1);
    Put(base, kDrawSettings, settings);
    const LONG state = g_state;
    InterlockedExchange(&g_state, LONG(State::kRunning));
    KeepDrawn({PlaceOf(at13)});
    CHECK(At<int>(settings, kNoVolumes) == 1 && At<int>(settings, kNoOcclusion) == 1);
    SetWanted(false);
    CHECK(At<int>(settings, kNoVolumes) == 0 && At<int>(settings, kNoOcclusion) == 1);
    SetWanted(true);
    KeepDrawn({PlaceOf(at13)});
    CHECK(At<int>(settings, kNoVolumes) == 1);
    KeepDrawn({});
    CHECK(At<int>(settings, kNoVolumes) == 0);
    // With "Faster drawing" what is behind something else stays left out. Switching it off shows all of it at once.
    CHECK(g_keptThings > 0);
    Put(settings, kNoOcclusion, 0);
    KeepDrawn({PlaceOf(at13)});
    CHECK(At<int>(settings, kNoVolumes) == 1 && At<int>(settings, kNoOcclusion) == 0);
    bound::wanted = false;
    KeepDrawn({PlaceOf(at13)});
    CHECK(At<int>(settings, kNoVolumes) == 1 && At<int>(settings, kNoOcclusion) == 1);
    bound::wanted = true;
    KeepDrawn({PlaceOf(at13)});
    CHECK(At<int>(settings, kNoOcclusion) == 0);
    KeepDrawn({});
    CHECK(At<int>(settings, kNoVolumes) == 0 && At<int>(settings, kNoOcclusion) == 0);
    bound::wanted = false;  // the rest is about both switches
    // The screen can have its own, and the game can set them back or load others.
    uint8_t *screens = New(0x100), *screen = New(0x100), *own = New(0x1000), *other = New(0x1000);
    Put(base, kScreens, screens); Put(screens, kMainScreen, screen); Put(screen, kScreenSettings, own);
    CHECK(reinterpret_cast<uint8_t* (*)(uint8_t*)>(base + 0x1819180)(screens) == screen);
    KeepDrawn({PlaceOf(at13)});
    CHECK(At<int>(settings, kNoVolumes) == 1 && At<int>(own, kNoVolumes) == 1 && At<int>(own, kNoOcclusion) == 1);
    Put(own, kNoVolumes, 0);
    KeepDrawn({PlaceOf(at13)});
    CHECK(At<int>(own, kNoVolumes) == 1);
    Put(screen, kScreenSettings, other);
    KeepDrawn({PlaceOf(at13)});
    CHECK(At<int>(other, kNoVolumes) == 1);
    KeepDrawn({});
    CHECK(At<int>(settings, kNoVolumes) == 0 && At<int>(other, kNoVolumes) == 0 && At<int>(other, kNoOcclusion) == 0);
    bound::wanted = true;
    Put(base, kScreens, uint64_t(0));
    InterlockedExchange(&g_state, state);
}

// A shot, flame and thrown item of the player, with the game's own code for using up a clip.
static uint8_t *g_base, *g_values, *g_fire;
static int g_removed;
static struct { int infinite; float recoil, roll, offset, spread, angle; } g_seen;
static void UseClip(uint8_t* weapon) { reinterpret_cast<int (*)(uint8_t*, int)>(g_base + 0x1e38b90)(weapon, 1); }
static void TestShoot(uint8_t* weapon, uint8_t*) {
    g_seen = {g_values[0x1DC0], At<float>(g_values, 0x224), At<float>(g_values, 0x228), At<float>(g_values, 0x254), At<float>(weapon, 0x408), At<float>(g_fire, 0x4AC)};
    UseClip(weapon);
}
static void TestFlame(uint8_t* strategy, float) { UseClip(At<uint8_t*>(strategy, 0x50)); }
static int TestRemove(uint8_t*, uint64_t, int amount, int) { g_removed += amount; return amount; }

static void TestCheats(uint8_t* base, Fake& player, Fake& enemy) {
    uint8_t *game = New(256), *world = New(256), *rules = New(256);
    Put(base, kGamePointer, game); Put(game, kWorldInGame, world); Put(world, kRulesInWorld, rules);
    auto reader = reinterpret_cast<uint32_t (*)(uint8_t*)>(base + kGodModeReader.at);
    SetCheats({true, true, true, true});
    UpdateGodMode();
    CHECK(reader(rules) == 1);
    SetCheats({});
    UpdateGodMode();
    CHECK(reader(rules) == 0);
    Put(rules, kGodMode, 2u);  // set by the game itself
    SetCheats({true}); UpdateGodMode(); SetCheats({}); UpdateGodMode();
    CHECK(reader(rules) == 2);

    InstallWeapons();
    CHECK(g_weaponsWork);
    CHECK(Is({0x44390e0, 0}, kShootIndex) == false && At<void*>(base + 0x44390e0, kShootIndex * 8) == reinterpret_cast<void*>(kShootDetours[0]));
    g_base = base; g_shoot[0] = &TestShoot; g_flame = &TestFlame; g_removeItem = &TestRemove;
    uint8_t *weapon = New(0x1000), *resource = New(0x3000), *strategy = New(0x1000), *nobody = New(64), *inventory = New(0x500);
    g_values = resource + 0x18; g_fire = New(0x1000);
    Put(weapon, 0x108, resource); Put(weapon, 0x1E0, strategy); Put(weapon, 0x70, nobody); Put(weapon, 0x408, 3.0f);
    Put(strategy, 0, base + kBulletStrategyTable); Put(strategy, 0xC0, g_fire); Put(strategy, 0x50, weapon);
    g_values[0x330] = 1; Put(g_values, 0x328, 30); Put(weapon, kClip, 30);
    for (int at : {0x21C, 0x220, 0x224, 0x228, 0x22C, 0x234, 0x254}) Put(g_values, at, 2.0f);
    for (int at : {0x4A0, 0x4A4, 0x4A8, 0x4AC}) Put(g_fire, at, 4.0f);
    uint8_t before[0x3000], fireBefore[0x1000];
    memcpy(before, resource, sizeof(before)); memcpy(fireBefore, g_fire, sizeof(fireBefore));
    auto same = [&] { return !memcmp(before, resource, sizeof(before)) && !memcmp(fireBefore, g_fire, sizeof(fireBefore)) && At<float>(weapon, 0x408) == 3; };

    Shoot<0>(weapon, player.pawn);
    CHECK(At<int>(weapon, kClip) == 29 && g_seen.recoil == 2 && g_seen.spread == 3);  // all off
    SetCheats({false, true, true, true});
    Shoot<0>(weapon, player.pawn);
    CHECK(g_seen.infinite == 1 && g_seen.recoil == 0 && g_seen.roll == 0 && g_seen.offset == 0 && g_seen.spread == 0 && g_seen.angle == 0);
    CHECK(same() && At<int>(weapon, kClip) == 29);
    Shoot<0>(weapon, enemy.pawn);
    CHECK(g_seen.infinite == 0 && g_seen.recoil == 2 && g_seen.angle == 4 && same() && At<int>(weapon, kClip) == 28);
    SetCheats({false, false, false, true});
    Shoot<0>(weapon, player.pawn);
    CHECK(g_seen.infinite == 0 && g_seen.recoil == 0 && g_seen.spread == 3 && g_seen.angle == 4 && same() && At<int>(weapon, kClip) == 27);

    SetCheats({false, true});
    Flame(strategy, 0);
    CHECK(At<int>(weapon, kClip) == 26);  // not the player's
    uint8_t* owned = New(64);
    Object* real = g_player; g_player = owned; Put(weapon, 0x70, owned);
    Flame(strategy, 0);
    CHECK(At<int>(weapon, kClip) == 26);
    Put(inventory, 8, owned);
    CHECK(RemoveItem(inventory, 5, 1, kUsedByWeapon) == 1 && g_removed == 0);
    CHECK(RemoveItem(inventory, 5, 1, 0) == 1 && g_removed == 1);
    // Thrown things: found with the game's own lookup in an inventory with a grenade (7) and a medkit (9).
    Cheats c;
    c.throwables = true;
    SetCheats(c);
    g_removed = 0;
    static uint8_t *s_grenade = New(64), *s_medkit = New(64);
    Put(s_grenade, 8, base + kThrowables[0]); Put(s_medkit, 8, base + 0x447ca98);
    CHECK(g_findItem == reinterpret_cast<FindItemFn>(base + kFindItem.at));
    g_findItem = [](uint8_t*, uint64_t item) -> uint8_t* { return item == 7 ? s_grenade : item == 9 ? s_medkit : nullptr; };
    CHECK(RemoveItem(inventory, 7, 1, 0) == 1 && RemoveItem(inventory, 7, 1, 7) == 1 && g_removed == 0);
    CHECK(RemoveItem(inventory, 9, 1, 0) == 1 && RemoveItem(inventory, 8, 1, 0) == 1 && g_removed == 2);
    CHECK(RemoveItem(inventory, 7, 3, 0) == 3 && RemoveItem(inventory, 7, 1, 12) == 1 && g_removed == 6);  // not thrown
    // The pouch that grenades are counted in (20), found with the game's own code for a thrown item, and bullets (21).
    static uint8_t *s_pouch = New(256), *s_bullets = New(256);
    for (uint8_t* a : {s_pouch, s_bullets}) { Put(a, 8, base + kAmmoItem); Put(a, kPieces, 3); }
    uint8_t *thrown = New(256), *descriptor = New(256), *data = New(256), *use = New(256), *entries[3] = {New(64), New(64), New(64)};
    Put(thrown, 8, base + kThrowables[0]); Put(thrown, kItemDescriptor, descriptor);
    Put(descriptor, 0, base + kDescriptorTable); Put(descriptor, kDescriptorData, data); Put(descriptor, 0x30, 7);
    Put(data, 0, base + 0x447ba90); Put(data, 0x78, use); Put(use, kPouchOfUse, uint64_t(20));
    Put(entries[0], 0, entries[1]); Put(entries[0], 8, entries[2]);
    Put(entries[0], kTreeObject, s_bullets); Put(entries[1], kTreeObject, s_pouch); Put(entries[2], kTreeObject, thrown);
    Put(inventory, kItemTree + 0x10, entries[0]);
    g_findItem = [](uint8_t*, uint64_t item) -> uint8_t* { return item == 20 ? s_pouch : item == 21 ? s_bullets : nullptr; };
    static uint8_t* s_held;
    auto realHeld = g_heldWeapon;
    g_heldWeapon = [](uint8_t**, int) -> uint8_t* { return s_held; };
    g_removed = 0;
    CHECK(RemoveItem(inventory, 20, 1, 0) == 1 && RemoveItem(inventory, 20, 2, 14) == 2 && g_removed == 0);
    CHECK(RemoveItem(inventory, 21, 1, 0) == 1 && g_removed == 1);
    CHECK(RemoveItem(inventory, 21, 1, kThrownAway) == 1 && g_removed == 1);  // what the game does for dynamite and knives
    SetCheats({}); CHECK(RemoveItem(inventory, 21, 1, kThrownAway) == 1 && g_removed == 2); g_removed = 1; SetCheats(c);
    CHECK(RemoveItem(inventory, 20, 5, 0) == 3 && g_removed == 1);  // only three are there
    CHECK(RemoveItem(inventory, 20, 1, 18) == 1 && g_removed == 2);  // sold
    s_held = weapon; Put(g_values, kWeaponAmmoItem, uint64_t(21));
    CHECK(RemoveItem(inventory, 21, 1, 0) == 1 && g_removed == 3);  // a gun
    Put(strategy, 0, base + kThrowStrategyTable);
    CHECK(RemoveItem(inventory, 21, 1, 0) == 1 && g_removed == 3);
    Put(strategy, 0, base + kBulletStrategyTable); Put(g_values, kWeaponAmmoItem, uint64_t(0));
    g_heldWeapon = realHeld;
    // Rapid fire: the game's own function, called directly as the player's state does, gives the new rate.
    auto rate = [&] { return reinterpret_cast<float (*)(uint8_t*)>(base + 0x1d96c60)(weapon); };
    Put(weapon, 0, base + kFireRates[0].table); Put(weapon, kOwnRate, 600.0f);
    CHECK(rate() == 600);
    c = {}; c.fireSpeed = 3;
    SetCheats(c);
    SpeedUp(weapon);
    CHECK(rate() == 1800);
    SpeedUp(weapon);
    CHECK(rate() == 1800);
    c.fireSpeed = 5;
    SetCheats(c); SpeedUp(weapon);
    CHECK(rate() == 3000);
    SlowDown();
    CHECK(rate() == 600 && At<float>(weapon, kOwnRate) == 600);
    SpeedUp(weapon);
    Put(weapon, kOwnRate, 700.0f);  // the game puts it back when the weapon is put away
    SlowDown();
    CHECK(rate() == 700);
    SpeedUp(weapon);
    CHECK(rate() == 3000);
    SlowDown();
    Put(weapon, 0x70, nobody);
    SpeedUp(weapon);
    CHECK(rate() == 700);
    Put(weapon, 0, uint64_t(0));
    memcpy(before, resource, sizeof(before));
    // Heat, added by the game's own function.
    c = {}; c.noHeat = true;
    uint8_t* heat = New(256);
    heat[kGetsHot] = 1;
    static int s_cooled;
    g_coolDown = [](uint8_t* h) { s_cooled++; Put(h, 0, 0.0f); h[0xC] = 0; };
    Put(weapon, kHeat, 0.4f);
    SetCheats({}); Shoot<0>(weapon, player.pawn);
    CHECK(At<float>(weapon, kHeat) == 0.4f);
    SetCheats(c); Shoot<0>(weapon, player.pawn);
    CHECK(At<float>(weapon, kHeat) == 0.4f);  // a weapon without heat is not touched
    Put(weapon, kHeatValues, heat);
    Shoot<0>(weapon, enemy.pawn);
    CHECK(At<float>(weapon, kHeat) == 0.4f);
    g_player = real;
    Shoot<0>(weapon, player.pawn);
    CHECK(At<float>(weapon, kHeat) == 0 && !s_cooled);
    Put(weapon, kHeat, 1.0f); weapon[kTooHot] = 1;
    Shoot<0>(weapon, player.pawn);
    CHECK(At<float>(weapon, kHeat) == 0 && s_cooled == 1 && !weapon[kTooHot] && g_weaponsWork);
    g_removed = 1;
    SetCheats({false, true});
    CHECK(RemoveItem(inventory, 5, 1, kUsedByWeapon) == 1 && g_removed == 2);

    Put(weapon, 0x108, uint64_t(0x1234));  // a broken weapon must only end this feature
    Put(weapon, kClip, 0);
    SetCheats({false, true, true, true});
    g_shoot[0] = [](uint8_t*, uint8_t*) { g_removed = 99; };
    Shoot<0>(weapon, player.pawn);
    CHECK(!g_weaponsWork && g_removed == 99);
    SetCheats({});
}

static uint8_t *g_bagType, *g_abilitiesType, *g_speedState;
static int g_dollars, g_roomLeft, g_took;
static void TestMoves(uint8_t* base, Fake& player, uint8_t* enemyPawn) {
    UpdateMoves(player.pawn);  // nothing before it is installed
    InstallMoves();
    CHECK(MovesWork() && g_movesReady);
    using AllowsFn = bool (*)(uint8_t* bonuses, int stat);
    auto allows = [&](uint8_t* pawn) { return reinterpret_cast<AllowsFn>(base + 0x143d400)(pawn + 0x18, kFireInSprint); };

    // Firing in a sprint, with the game's own lists: one place for values is free, and one belongs to stat 40.
    uint8_t *stats = New(256), *values = New(256), *sources[2] = {New(64), New(64)};
    int16_t* numbers = reinterpret_cast<int16_t*>(New(1024));
    int16_t* unused = reinterpret_cast<int16_t*>(New(64));
    for (int i = 0; i < 300; i++) numbers[i] = -1;
    numbers[40] = 1; unused[0] = 0;
    Put(stats, 8, numbers); Put(stats, 16, 300u); Put(stats, 20, 300u);
    Put(stats, 0x18, unused); Put(stats, 0x20, 8u); Put(stats, 0x24, 1u);
    Put(stats, 0x28, values); Put(stats, 0x30, 2u); Put(stats, 0x34, 2u);
    for (int i = 0; i < 2; i++) { Put(values, i * 40, sources[i]); Put(values, i * 40 + 8, 8u); }
    Put(values, 40 + 0x14, 0.5f);
    uint8_t* realStats = At<uint8_t*>(player.pawn, kPawnStats);
    Put(player.pawn, kPawnStats, stats);
    CHECK(!allows(player.pawn));
    SetMoves(false, true, false); UpdateMoves(player.pawn);
    CHECK(allows(player.pawn) && numbers[kFireInSprint] == 0 && At<uint32_t>(values, 12) == 1);
    UpdateMoves(player.pawn); CHECK(At<uint32_t>(values, 12) == 1);  // only one source
    reinterpret_cast<void (*)(uint8_t*, int)>(base + 0x1419530)(stats, kFireInSprint);  // perks changed: worked out again
    CHECK(!allows(player.pawn)); UpdateMoves(player.pawn); CHECK(allows(player.pawn));
    SetMoves(false, false, false); UpdateMoves(player.pawn);
    CHECK(!allows(player.pawn) && numbers[kFireInSprint] == -1 && At<uint32_t>(stats, 0x24) == 1 && unused[0] == 0);
    CHECK(numbers[40] == 1 && At<float>(values, 40 + 0x14) == 0.5f);
    SetMoves(false, true, false); UpdateMoves(player.pawn); CHECK(allows(player.pawn));  // and on again
    SetMoves(false, false, false); UpdateMoves(player.pawn); CHECK(!allows(player.pawn));
    Put(player.pawn, kPawnStats, realStats);

    // The game's own question whether a sprint is possible, in two states: one on the ground that says yes, and shooting.
    CHECK(At<void*>(base + kShootAllows.table, kAllowsIndex * 8) == reinterpret_cast<void*>(&ShootAllows));
    static const int s_bases[] = {0, 0x40};
    static void* s_ground[] = {nullptr, reinterpret_cast<void*>(+[](uint8_t*, int) { return int(kYes); }), reinterpret_cast<void*>(+[](uint8_t*, int kind) { return kind == 2 ? 0 : 1; })};
    uint8_t *list = New(0x400), *states = New(256), *ground = New(256), *shoot = New(256);
    for (uint8_t* state : {ground, shoot}) Put(state, 0x20, s_bases);
    Put(ground, 0x60, s_ground);
    Put(shoot, 0x60, base + kShootAllows.table); Put(shoot, 0x68, player.pawn);
    Put(list, 0x188 - 0xa8, ground + 0x20); Put(list, 0x1b8 + 0x188 - 0xa8, shoot + 0x20);
    Put(states, 0x30, list); Put(states, 0x38, 2u); Put(states, 0x3c, 2u);
    auto may = [&](int action) { return reinterpret_cast<bool (*)(uint8_t*, int)>(base + 0xeefc60)(states, action); };
    CHECK(!may(kToSprint) && !may(0x12) && may(0x43));
    SetMoves(false, true, false); CHECK(may(kToSprint) && !may(0x12) && may(0x43));
    Put(shoot, 0x68, enemyPawn); CHECK(!may(kToSprint));  // somebody else's
    Put(shoot, 0x68, player.pawn);
    SetMoves(false, false, false); CHECK(!may(kToSprint));

    // Whether the weapon is up, with the game's own code: not in the pose of a sprint on the ground.
    uint8_t *locomotion = New(0x400), *walker = New(256);
    Put(locomotion, 0, base + kWeaponUp.table); Put(locomotion, 0x10, walker); Put(walker, 0x70, states);
    auto up = [&] { return reinterpret_cast<bool (*)(uint8_t*)>(At<void*>(At<uint8_t*>(locomotion, 0), kWeaponUpIndex * 8))(locomotion); };
    CHECK(up()); Put(locomotion, kSprintPose, 1.0f); CHECK(!up());
    SetMoves(false, true, false); CHECK(up()); SetMoves(false, false, false); CHECK(!up());

    // The game's reader of the trigger, with a weapon that is not made for sprinting and one that fires when let go.
    for (int i = 0; i < 2; i++) CHECK(At<void*>(base + kUsableInSprint[i].table, kUsableIndex * 8) == (i ? reinterpret_cast<void*>(&Usable<1>) : reinterpret_cast<void*>(&Usable<0>)));
    uint8_t *weapon = New(0x1000), *shared = New(0x3000);
    Put(weapon, 0, base + kUsableInSprint[0].table); Put(weapon, 0x108, shared);
    auto usable = [&] { return reinterpret_cast<bool (*)(uint8_t*)>(At<void*>(At<uint8_t*>(weapon, 0), kUsableIndex * 8))(weapon); };
    SetMoves(false, true, false); CHECK(!usable());  // everybody else gets the weapon's own answer
    shared[0x1bf4] = 1; CHECK(usable());
    SetMoves(false, false, false);

    // Bunnyhop. The wish is made and asked for with the game's own functions.
    static bool s_air, s_can = true;
    uint8_t *motion = New(0x600), *body = New(64), *input = New(0x300), *wishes = New(256);
    void** table = reinterpret_cast<void**>(New(0x400));
    static uint8_t *s_motion, *s_input;
    s_motion = motion; s_input = input;
    table[kInAirIndex] = reinterpret_cast<void*>(+[](uint8_t*) { return s_air; });
    Put(body, 0, table); Put(motion, kMotionBody, body); Put(input, kInputPawn, player.pawn);
    CHECK(g_inputOf(player.pawn) == At<uint8_t*>(player.pawn, kPawnState) + 0xBF0);
    g_motionOf = [](uint8_t*, int) { return s_motion; }; g_inputOf = [](uint8_t*) { return s_input; }; g_canJump = [](uint8_t*) { return s_can; };
    uint8_t before[16]; memcpy(before, player.pawn + 0x88, 16);
    auto clear = [&] { Put(player.pawn, 0x88, wishes); Put(player.pawn, 0x90, 8u); Put(player.pawn, 0x94, 0u); };
    auto wants = [&] { bool w = reinterpret_cast<bool (*)(uint8_t*, int)>(base + 0xf01e70)(player.pawn, kWishToJump); clear(); return w; };
    clear(); SetMoves(true, false, false); AllowJumps(true, true);
    UpdateMoves(player.pawn); CHECK(!wants());                 // no jump yet
    s_air = true; UpdateMoves(player.pawn); CHECK(!wants());
    s_air = false; UpdateMoves(player.pawn); CHECK(At<int>(wishes, 0) == kWishToJump && At<float>(wishes, 8) == kJumpWishTime && wants());
    UpdateMoves(player.pawn); CHECK(wants());                  // until the game does it
    s_can = false; UpdateMoves(player.pawn); CHECK(!wants()); s_can = true;
    AllowJumps(true, false); UpdateMoves(player.pawn); CHECK(!wants());
    AllowJumps(true, true); UpdateMoves(player.pawn); CHECK(!wants());  // let go in between
    s_air = true; UpdateMoves(player.pawn); s_air = false; Sleep(kLandingTime + 50); UpdateMoves(player.pawn); CHECK(!wants());
    s_air = true; UpdateMoves(player.pawn); s_air = false; SetMoves(false, false, false); UpdateMoves(player.pawn); CHECK(!wants());

    // The same with a button that the game has bound to jumping, such as on a controller.
    AllowJumps(true, false);
    CHECK(g_inputDevices && g_buttonValue && !JumpHeld());  // without a player in the game's list
    static float s_values[8]; static int s_level;
    uint8_t *players = New(64), *playerList = New(64), *one = New(64), *owner = New(0x2000), *bindings = New(0x400), *realPlayers = At<uint8_t*>(base, kPlayers);
    DWORD old; VirtualProtect(base + kPlayers, 8, PAGE_READWRITE, &old);
    Put(base, kPlayers, players); Put(players, kPlayersList, playerList); Put(playerList, 0, one); Put(one, 8, owner);
    Put(owner, kPlayerInputs + kBindings, bindings); Put(owner, kPlayerInputs + kBindings + kListCount, 0x80000002u);
    for (int i = 0; i < 2; i++) {  // the first is for something else, the second for that and for jumping
        uint8_t *binding = bindings + i * kBindingSize, *actions = New(128), *buttons = New(32);
        Put(actions, 0, 0x1234u); Put(actions, kActionSize, kJumpAction); Put(buttons, 0, i * 2 + 1); Put(buttons, 4, i * 2 + 2);
        Put(binding, kBindingLevel, i + 5); Put(binding, kBindingButtons, buttons); Put(binding, kBindingButtons + kListCount, 2u);
        Put(binding, kBindingActions, actions); Put(binding, kBindingActions + kListCount, i + 1u); binding[kBindingOn] = 1;
    }
    auto devices = g_inputDevices; auto value = g_buttonValue;
    g_inputDevices = [] { return s_input; };
    g_buttonValue = [](uint8_t*, int level, uint32_t button, bool) { s_level = level; return s_values[button]; };
    s_values[1] = s_values[2] = s_values[4] = 1;
    CHECK(!JumpHeld()); Put(players, kPlayersCount, 1u); CHECK(JumpHeld() && s_level == 6);
    s_values[4] = 0; CHECK(!JumpHeld()); s_values[3] = 1; CHECK(JumpHeld());
    bindings[kBindingSize + kBindingOn] = 0; CHECK(!JumpHeld()); bindings[kBindingSize + kBindingOn] = 1;
    AllowJumps(false, true); CHECK(!JumpHeld()); AllowJumps(true, false);
    SetMoves(true, false, false); s_air = true; UpdateMoves(player.pawn); s_air = false; UpdateMoves(player.pawn); CHECK(wants());
    s_values[3] = 0; UpdateMoves(player.pawn); CHECK(!wants());
    Put(owner, kPlayerInputs + kBindings, uint64_t(0x1234)); CHECK(!JumpHeld()); AllowJumps(true, true); CHECK(JumpHeld());  // broken: only Space is left
    g_inputDevices = devices; g_buttonValue = value; Put(base, kPlayers, realPlayers); SetMoves(false, false, false);

    // Being knocked down: the entry for that state among the others, with the game's own answer and one of ours.
    uint8_t *entries = New(64), *other = New(0x60), *stun = New(0x60);
    uint8_t* realEntries = At<uint8_t*>(base, kStateEntries);
    uint32_t realCount = At<uint32_t>(base, kStateEntries + kListCount);
    Put(other, 0, base + 0x44c3210); Put(other, kStateMustEnter, base + kMustStun.at);
    Put(stun, 0, base + kStunEntry); Put(stun, kStateMustEnter, base + kMustStun.at);
    Put(entries, 0, other); Put(entries, 8, stun);
    Put(base, kStateEntries, entries); Put(base, kStateEntries + kListCount, 2u);
    UpdateMoves(player.pawn); CHECK(At<uint8_t*>(stun, kStateMustEnter) == base + kMustStun.at);  // not asked for yet
    SetMoves(false, false, true); UpdateMoves(player.pawn); UpdateMoves(player.pawn);
    CHECK(At<void*>(stun, kStateMustEnter) == reinterpret_cast<void*>(&MustStun) && At<uint8_t*>(other, kStateMustEnter) == base + kMustStun.at);
    CHECK(reinterpret_cast<uint8_t*>(g_mustStun) == base + kMustStun.at && MovesWork());
    static int s_asked;
    auto gamesAnswer = g_mustStun;
    CHECK(!gamesAnswer(player.pawn, nullptr));  // without the wish the game's own answer is no
    g_mustStun = [](uint8_t*, uint8_t*) { s_asked++; return true; };
    clear(); g_wish(player.pawn, kWishToStun, 0); CHECK(g_wants(player.pawn, kWishToStun));
    CHECK(!MustStun(player.pawn, nullptr) && !s_asked);
    CHECK(MustStun(enemyPawn, nullptr) && s_asked == 1);  // everybody else falls
    SetMoves(false, false, false); CHECK(MustStun(player.pawn, nullptr) && s_asked == 2);
    clear(); g_mustStun = gamesAnswer;

    // Landing: the strength that the state is told, and the damage that is still done.
    CHECK(At<void*>(base + kLanded.table, 0) == reinterpret_cast<void*>(&Landed) && reinterpret_cast<uint8_t*>(g_landed) == base + kLanded.function);
    static int s_told, s_hurts; static float s_amount;
    static uint8_t* s_limits;
    uint8_t *air = New(256), *how = New(64); s_limits = New(64);
    Put(air, kLandedBases, s_bases); Put(air, kLandedPawn + s_bases[1], player.pawn);
    for (int i = 0; i < 3; i++) Put(s_limits, kFallDamage + i * 4, 10.0f * (i + 1));
    auto gamesLanded = g_landed; auto gamesHurts = g_fallHurts; auto gamesLimits = g_fallLimits; auto gamesPerks = g_withPerks;
    g_landed = [](uint8_t*, uint8_t* told) { s_told = At<int>(told, kLandedHow); };
    g_fallHurts = [](uint8_t*, bool deadly, float amount) { s_hurts += deadly ? 100 : 1; s_amount = amount; };
    g_fallLimits = [](uint8_t*) { return s_limits; };
    g_withPerks = [](uint8_t*, int, float value, bool) { return value / 2; };
    VirtualProtect(base + kDecidesDamage, 1, PAGE_READWRITE, &old);
    uint8_t realDecides = base[kDecidesDamage]; base[kDecidesDamage] = 1;
    uint8_t *realGame = At<uint8_t*>(base, kGamePointer), *game = New(0x100), *world = New(0x100), *rules = New(0x100);
    VirtualProtect(base + kGamePointer, 8, PAGE_READWRITE, &old);
    Put(base, kGamePointer, game); Put(game, kWorldInGame, world); Put(world, kRulesInWorld, rules);
    auto land = [&](int strength) { Put(how, kLandedHow, strength); s_hurts = 0; s_amount = 0; Landed(air, how); CHECK(At<int>(how, kLandedHow) == strength); return s_told; };
    SetMoves(false, false, false); CHECK(land(3) == 3 && !s_hurts);
    SetMoves(false, false, true);
    CHECK(land(0) == 0 && !s_hurts); CHECK(land(1) == 0 && s_hurts == 1 && s_amount == 5); CHECK(land(3) == 0 && s_hurts == 1 && s_amount == 15);
    CHECK(land(4) == 4 && land(5) == 5 && !s_hurts);  // deadly
    Put(rules, kGodMode, 1u); CHECK(land(2) == 0 && !s_hurts); CHECK(land(4) == 0 && land(5) == 0 && !s_hurts);
    Put(air, kLandedPawn + s_bases[1], enemyPawn); CHECK(land(3) == 3 && !s_hurts); Put(air, kLandedPawn + s_bases[1], player.pawn);
    Put(rules, kGodMode, 0u); base[kDecidesDamage] = 0; CHECK(land(2) == 0 && !s_hurts);
    base[kDecidesDamage] = realDecides; Put(base, kGamePointer, realGame);
    g_landed = gamesLanded; g_fallHurts = gamesHurts; g_fallLimits = gamesLimits; g_withPerks = gamesPerks;

    // A long fall, asked with the game's own answers.
    uint8_t* falling = New(0x200) + 0x100;
    Put(falling, kFallBases, s_bases); Put(falling, kFallPawn + s_bases[1], player.pawn);
    auto falls = [&](int index, int what) { return reinterpret_cast<int (*)(uint8_t*, int)>(At<void*>(base + kFallAllows.table, index * 8))(falling, what); };
    falling[-0xf] = 1;
    SetMoves(false, false, false); CHECK(falls(kAllowsIndex, 1) == kNo && falls(kAllowsIndex, 9) == kNo && falls(kAllowsIndex, 0x43) == kNoOpinion && !(falls(kKeepsIndex, kWeaponInHand) & 0xff));
    SetMoves(false, false, true); CHECK(falls(kAllowsIndex, 1) == kYes && falls(kAllowsIndex, 9) == kYes && falls(kAllowsIndex, 0x17) == kNo && falls(kAllowsIndex, 8) == kYes);
    CHECK((falls(kKeepsIndex, kWeaponInHand) & 0xff) == 1);
    Put(falling, kFallPawn + s_bases[1], enemyPawn); CHECK(falls(kAllowsIndex, 1) == kNo && !(falls(kKeepsIndex, kWeaponInHand) & 0xff));
    SetMoves(false, false, false);
    Put(base, kStateEntries, realEntries); Put(base, kStateEntries + kListCount, realCount);
    memcpy(player.pawn + 0x88, before, 16); AllowJumps(true, false);
    CHECK(MovesWork());
}

static float g_change;
static int g_clipShown;
static double g_clipAt[2];
static bool ClipThere(uint8_t*) { return true; }
static void ClipShow(uint8_t*, bool shown) { g_clipShown = shown; }
static void ClipMove(uint8_t*, double x, double y) { g_clipAt[0] = x; g_clipAt[1] = y; }
static void ClipNothing(uint8_t*, double) {}

static void TestReticle(uint8_t* base) {
    InstallReticle();
    CHECK(ReticleWorks() && At<void*>(base + kReticleUpdate.table, kReticleUpdateIndex * 8) == reinterpret_cast<void*>(&ReticleUpdate) &&
          At<void*>(base + kShowReticle.table, kShowReticleIndex * 8) == reinterpret_cast<void*>(&ShowReticle));
    CHECK(reinterpret_cast<uint8_t*>(g_showReticle) == base + kShowReticle.function);
    g_reticleUpdate = [](uint8_t*, float) {};
    uint8_t *logic = New(0x1000), *element = New(0x1000), *clip = New(64), *other = New(64);
    void** table = reinterpret_cast<void**>(New(1024));
    table[kClipIsThere] = reinterpret_cast<void*>(&ClipThere);
    table[kClipShow] = reinterpret_cast<void*>(&ClipShow);
    table[6] = reinterpret_cast<void*>(&ClipMove);
    table[21] = reinterpret_cast<void*>(&ClipNothing);
    void** silent = reinterpret_cast<void**>(New(1024));
    memcpy(silent, table, 1024);
    silent[kClipShow] = silent[6] = reinterpret_cast<void*>(&ClipNothing);
    Put(clip, 0, table); Put(other, 0, silent);
    Put(element, kReticleClip, clip); Put(element, 0xB8, other); Put(element, 0xC0, other);
    Put(element, 0xA0, 960.0f); Put(element, 0xA4, 540.0f);
    Put(element, kElementState, 2); Put(element, kElementShown, uint8_t(1));
    Put(logic, kReticleElement, element); Put(logic, kReticleAt, 0.02f); Put(logic, kReticleAt + 4, 0.125f);
    void* game = At<void*>(base, kGamePointer);
    Put(base, kGamePointer, uint64_t(0));

    g_clipShown = 1;
    SetReticle(true, true);
    ReticleUpdate(logic, 0);
    CHECK(g_clipShown == 0);
    ShowReticle(element, true);  // the game's own method shows it, and then it is hidden again
    CHECK(g_clipShown == 0);
    SetReticle(false, false);
    ReticleUpdate(logic, 0);
    CHECK(g_clipShown == 1);
    ShowReticle(element, false);
    CHECK(g_clipShown == 0);
    ShowReticle(element, true);
    CHECK(g_clipShown == 1);
    Put(element, kElementShown, uint8_t(0));  // the game hides it itself, so it must not come back
    ShowReticle(element, false);
    SetReticle(true, true);
    ReticleUpdate(logic, 0);
    SetReticle(true, false);
    ReticleUpdate(logic, 0);
    CHECK(g_clipShown == 0);

    // The same place as the game's own code works out, on screens of all shapes.
    auto place = reinterpret_cast<void (*)(uint8_t*, const float*, const float*)>(base + 0x2465f70);
    uint8_t *made = New(0x100), *holder = New(0x100), *extra = New(0x200);
    Put(made, kReticleHolder, holder); Put(holder, kReticleExtra, extra);
    Put(base, 0x4f73c70, 1);  // the size of the screen is known
    for (int with = 0; with < 2; with++) {
        const float further[2] = {0.0f, with ? 0.75f : 0.0f};
        Put(extra, kReticleExtraPlace, further[0]); Put(extra, kReticleExtraPlace + 4, further[1]);
        Put(base, kGamePointer, made);
        ReticleUpdate(logic, 0);
        for (auto size : {std::pair<int, int>{1920, 1080}, {2560, 1440}, {3440, 1440}, {1920, 1200}, {1280, 1024}}) {
            Put(base, 0x4f73c68, size.first); Put(base, 0x4f73c6c, size.second);
            const float at[2] = {0.02f, 0.125f};
            place(element, at, further);
            float scale = std::fmin(size.first / 1920.0f, size.second / 1080.0f);
            ReticlePlace ours = PlaceOfReticle(float(size.first), float(size.second));
            CHECK(std::fabs(ours.right - (g_clipAt[0] - 960) * scale) < 0.05f && std::fabs(ours.down - (g_clipAt[1] - 540) * scale) < 0.05f && ours.down > 30);
        }
    }
    KeepReticle(0, 0, 0, false);  // the crosshair itself is right, and not the weapon
    CHECK(PlaceOfReticle(1920, 1080).down > 60);
    KeepReticle(NAN, 5, 0, true);
    CHECK(PlaceOfReticle(1920, 1080).down > 60);
    Put(logic, kReticleElement, uint64_t(0x1234));
    ReticleUpdate(logic, 0);
    CHECK(!ReticleWorks());
    Put(base, kGamePointer, game);
    SetReticle(false, false);
}

// The depth of field, mixed by the game's own function from two layers.
static void TestBlur(uint8_t* base) {
    uint8_t *holder = New(64), *look = New(0x2000), *layers = New(0x400), *effects = New(0x400), *mix = New(0x100), *settings[3] = {New(64), New(64), New(64)};
    void *worldWas = At<void*>(base, kWorldLook); const uint32_t placeWas = At<uint32_t>(base, kBlurPlace);
    for (int i = 0; i < 3; i++) { Put(settings[i], 0, base + kBlurTable); Put(settings[i], kBlurOn, uint8_t(1)); Put(settings[i], 0xC, 5.0f); }
    Put(base, kWorldLook, holder); Put(holder, 0x10, look); Put(base, kBlurPlace, 7u);
    Put(look, kLookLayers, layers); Put(look, kLookLayers + 0xC, 2);
    for (int i = 0; i < 2; i++) { Put(layers, size_t(i * kLayerSize + kLayerBlur), settings[i]); Put(layers, size_t(i * kLayerSize + kLayerBlur + 0xBC), 0.5f); }
    Put(look, kLookScriptBlur, settings[2]);
    Put(look, kLookEffects, effects); Put(effects, 7 * 8, mix + 8);
    Put(base, 0x4ebcc68 + 0x18, 1);  // the class is already known, so that the game does not add it to its list here
    auto mixed = [&] { reinterpret_cast<void (*)(uint8_t*, uint8_t*)>(base + kMixBlur.at)(look, mix); return int(mix[0x10]); };
    CHECK(mixed() == 1 && At<float>(mix, 0x18) == 5);
    FollowBlur();
    CHECK(mix[0x10] == 1 && mixed() == 1);  // nothing is asked for
    SetBlurOff(true);
    FollowBlur();
    CHECK(mix[0x10] == 0 && !settings[0][kBlurOn] && !settings[1][kBlurOn] && !settings[2][kBlurOn] && mixed() == 0 && BlurWorks());
    settings[1][kBlurOn] = 1;  // the game brings another one
    FollowBlur();
    CHECK(mixed() == 0);
    Put(settings[2], 0, uint64_t(0));  // one is gone
    SetBlurOff(false);
    FollowBlur();
    CHECK(settings[0][kBlurOn] == 1 && settings[1][kBlurOn] == 1 && !settings[2][kBlurOn] && mixed() == 1);
    Put(look, kLookLayers, uint64_t(0x1234)); SetBlurOff(true);
    FollowBlur();
    CHECK(!BlurWorks());
    SetBlurOff(false); InterlockedExchange(&g_blurWorks, 1);
    Put(base, kWorldLook, worldWas); Put(base, kBlurPlace, placeWas);
}

// The glow of burning things, on a made-up copy of what is drawn.
static void TestBurning(uint8_t*) {
    uint8_t* world = New(0x400);
    auto glow = [&] { return At<float>(world, kBurnGlow); };
    auto red = [&] { return At<float>(world, kBurnColor); };
    Put(world, kBurnGlow, 3.0f); Put(world, kBurnColor, 0.5f);
    g_burnOn = 0; FollowBurning(); CHECK(!g_worldForDrawing);
    CHECK(Resolve(kWorldForDrawing, g_worldForDrawing));
    CHECK(g_worldForDrawing() == nullptr);  // before a world is there
    static uint8_t* there; there = world;
    g_worldForDrawing = [] { return static_cast<Object*>(there); };
    Burning b; b.on = true; b.steps = 2;
    SetBurning(b); FollowBurning(); FollowBurning();
    CHECK(BurningWorks() && glow() == 5 && red() == 0.5f);
    Put(world, kBurnGlow, 1.0f); FollowBurning(); CHECK(glow() == 3);  // the game wrote another one
    b.steps = -1; b.recolor = true; b.color[0] = 0.25f; SetBurning(b); FollowBurning(); CHECK(glow() == 0 && red() == 0.25f);
    b.recolor = false; SetBurning(b); FollowBurning(); CHECK(glow() == 0 && red() == 0.5f);
    b.on = false; SetBurning(b); FollowBurning(); FollowBurning(); CHECK(glow() == 1 && red() == 0.5f);
    Put(world, kBurnMiddle, 0.02f); Put(world, kBurnEdge, 0.1f);
    b.on = true; b.width = 5; SetBurning(b); FollowBurning(); FollowBurning();
    CHECK(std::fabs(At<float>(world, kBurnMiddle) - 0.1f) < 1e-5f && std::fabs(At<float>(world, kBurnEdge) - 0.5f) < 1e-5f);
    b.width = 1; SetBurning(b); FollowBurning(); CHECK(At<float>(world, kBurnMiddle) == 0.02f && At<float>(world, kBurnEdge) == 0.1f);
    b.on = false; SetBurning(b); FollowBurning();
    there = nullptr; b.on = true; SetBurning(b); FollowBurning(); CHECK(BurningWorks());
    there = world; Put(world, kBurnGlow, 1e9f); FollowBurning(); CHECK(!BurningWorks() && glow() == 1e9f);
    SetBurning(Burning()); InterlockedExchange(&g_burnWorks, 1); g_worldForDrawing = nullptr;
    g_keptGlow = {}; for (Kept& k : g_keptColor) k = {}; for (Kept& k : g_keptWidth) k = {};
}

// The clock, with the game's own function for the time on a made-up look of the world.
static void TestClock(uint8_t* base) {
    uint8_t *holder = New(64), *look = New(0x4000);
    void* worldWas = At<void*>(base, kWorldLook);
    Put(base, kWorldLook, holder); Put(holder, 0x10, look);
    Put(look, kTime, 36000.0f); Put(look, kTimeSpeed, 12.0f);
    auto time = [&] { return At<float>(look, kTime); };
    auto speed = [&] { return At<float>(look, kTimeSpeed); };
    FollowClock();
    CHECK(ClockWorks() && GameHour() == 10 && time() == 36000 && speed() == 12 && reinterpret_cast<uint8_t*>(g_setTime) == base + kSetTime.at);
    SetTimeFn own = g_setTime;
    static int jumps; static float to;
    g_setTime = [](Object*, bool atOnce, float s) { jumps += atOnce; to = s; };
    SetClock(kClockHold, 22.5f, 1); FollowClock();
    CHECK(jumps == 1 && to == 81000 && time() == 81000 && GameHour() == 22.5f);
    Put(look, kTime, 81000.5f); FollowClock();
    CHECK(jumps == 1 && time() == 81000);
    SetClock(kClockHold, 24, 1); FollowClock(); CHECK(time() < 86400);
    Put(look, kTime, 5.0f); FollowClock(); CHECK(jumps == 2 && time() == 86399);  // over midnight it is a small step
    SetClock(kClockFast, 0, 10); FollowClock(); FollowClock();
    CHECK(speed() == 120 && time() == 86399);
    Put(look, kTimeSpeed, 5.0f); FollowClock(); CHECK(speed() == 50);  // the game chose another speed
    SetClock(kClockOff, 0, 10); FollowClock(); FollowClock(); CHECK(speed() == 5);
    jumps = 0; JumpClock(6.5f); FollowClock(); FollowClock();
    CHECK(jumps == 1 && time() == 23400 && speed() == 5);  // once, and it runs on
    Put(look, kTime, 23410.0f); FollowClock(); CHECK(time() == 23410);
    SetClock(kClockReal, 0, 1); FollowClock();
    SYSTEMTIME t; GetLocalTime(&t);
    CHECK(std::fabs(time() - float(t.wHour * 3600 + t.wMinute * 60 + t.wSecond)) < 40);
    look[kOtherTime] = 1; Put(look, kTime + 8, 100.0f); Put(look, kTime, 7.0f);
    SetClock(kClockHold, 1, 1); FollowClock(); CHECK(At<float>(look, kTime + 8) == 3600 && time() == 7);
    look[kOtherTime] = 0;
    // The game's own function does nothing while its clock is not in use, and writes the time when it is.
    own(look, true, 1000); CHECK(time() == 7);
    look[0xF20] = 1;
    auto set = [&] { own(look, true, 1000); };
    printf("the game's own function ran to its end: %d\n", Guarded(set));
    CHECK(time() == 1000);
    Put(look, kTime, -5.0f); FollowClock(); CHECK(!ClockWorks());
    SetClock(kClockOff, 12, 1); InterlockedExchange(&g_clockWorks, 1);
    Put(base, kWorldLook, worldWas);
}

static std::vector<uint64_t> g_dummyRemoved;
static float g_spawned[6];
static uint64_t g_spawnedKind;
static void TestDummy(uint8_t* base, Fake& player) {
    Fake enemy(13, 10);
    CHECK(FindDummyFunctions() && reinterpret_cast<uint8_t*>(g_spawnKind) == base + kSpawnKind.at && reinterpret_cast<uint8_t*>(g_removeEntity) == base + kRemoveEntity.at);
    g_spawnKind = [](uint64_t* id, uint64_t kind, float x, float y, float z, float a, float b, float c) {
        g_spawnedKind = kind; float all[] = {x, y, z, a, b, c}; memcpy(g_spawned, all, sizeof(all)); *id = 700; return id;
    };
    g_kindOf = [](const uint64_t* id) { return *id + 5000; };
    g_removeEntity = [](const uint64_t* id) { g_dummyRemoved.push_back(*id); };
    static uint64_t s_kept; g_keepLoaded = [](const uint64_t* id) { s_kept = *id; };
    auto was = g_people; g_people.clear();
    Object *playerWas = g_player, *world = At<Object*>(base, kPhysicsWorld); g_player = player.handle; Put(base, kPhysicsWorld, uint64_t(0));
    auto damage = g_damage; auto sightWas = g_sight; const LONG failed = InterlockedExchange(&g_oneHitFailed, 0);
    auto run = [&](ULONGLONG waited) { if (g_dummyAsked) g_dummyAsked = GetTickCount64() - waited; g_sight = {{0, 0, 0}, {0, 0.8f, 0.6f}, player.pawn, GetTickCount64()}; FollowDummy(player.pawn); return CurrentDummy().state; };
    CHECK(run(0) == kNoDummy && !DummyComes());
    SpawnDummy(12); CHECK(run(100) == kDummyComes && run(2000) == kNobodyToCopy && !DummyComes());
    auto add = [](uint64_t id, float away, int relation) { auto& e = g_people[id]; e.time = GetTickCount64(); e.person.id = id; e.person.kind = kHuman; e.person.relation = decltype(e.person.relation)(relation); e.person.distance = away; };
    add(10, 5, kFriendly); add(11, 30, kHostile); add(12, 20, kHostile);
    SpawnDummy(12); CHECK(run(100) == kDummyComes && run(400) == kDummyStands && g_spawnedKind == 5012 && DummyKind() == 5012 && s_kept == 700);
    CHECK(std::fabs(g_spawned[0] - g_playerPosition[0]) < 0.01f && std::fabs(g_spawned[1] - g_playerPosition[1] - 12) < 0.01f && std::fabs(g_spawned[2] - g_playerPosition[2]) < 0.1f);
    CHECK(std::fabs(std::fabs(g_spawned[5]) - 180) < 0.01f);  // turned around to the player
    // It is held after a moment, stays alive and heals.
    CHECK(!HoldsDummy(enemy.pawn) && !IsDummysHandle(enemy.handle));
    Put(enemy.entity, 8, uint64_t(700)); CHECK(IsDummysHandle(enemy.handle) && !HoldsDummy(enemy.pawn));
    g_dummyMade = g_dummyMade - 2000; CHECK(HoldsDummy(enemy.pawn) && At<float>(enemy.health, 0x18) == 75);  // not a counter as expected
    // The parts of the body are pointers to counters, and stay that.
    uint8_t *counters = Component(enemy.entity, g_game.countersClass()), *part = New(64), *other = New(64);
    Put(enemy.health, 0, base + kCounterTable); Put(part, 0, base + kCounterTable); Put(part, 0x18, 40.0f); Put(part, 0x1C, 50.0f); Put(other, 0x18, 40.0f);
    Put(counters, 0x228, part); Put(counters, 0x230, other);
    std::vector<uint8_t> before(counters, counters + 1024);
    HoldsDummy(enemy.pawn); CHECK(At<float>(enemy.health, 0x18) == kHealth && At<float>(enemy.health, 0x1C) == kMostHealth && At<float>(part, 0x18) == 40);
    CHECK(!memcmp(before.data(), counters, 1024));
    Put(counters, 0, base + kAiCounters); before.assign(counters, counters + 1024);  // now their class is the one with parts
    HoldsDummy(enemy.pawn); CHECK(At<float>(part, 0x18) == kHealth && At<float>(part, 0x1C) == kMostHealth && At<float>(other, 0x18) == 40);
    CHECK(!memcmp(before.data(), counters, 1024));
    Person seen = {}; seen.id = 700; ShowDummyHealth(seen); CHECK(seen.health == 100 && seen.maxHealth == 100);
    g_damage = [](uint8_t*, uint8_t*, uint8_t** victim, const float*, uint8_t**, float) { *victim = nullptr; return -500.0f; };
    uint8_t* hit = New(0x200);
    auto by = [&](uint8_t* from, uint8_t* victim) { Put(hit, kDamageFrom, from); return Damage(nullptr, hit, &victim, nullptr, nullptr, 0); };
    CHECK(by(player.handle, enemy.handle) == -500 && by(enemy.handle, player.handle) == 0 && by(nullptr, enemy.handle) == 0);
    CHECK(CurrentDummy().hits == 1 && CurrentDummy().last == 500);
    ShowDummyHealth(seen); CHECK(seen.health == 1);
    HoldsDummy(enemy.pawn); ShowDummyHealth(seen); CHECK(seen.health == 100);  // used up, so full again
    HurtDummy(-30, true); HoldsDummy(enemy.pawn); ShowDummyHealth(seen); CHECK(seen.health == 70 && HurtDummy(-1e6f, true) == -10000);
    HurtDummy(0, true); HoldsDummy(enemy.pawn); HurtDummy(-30, true); g_dummyHit = g_dummyHit - 3100; HoldsDummy(enemy.pawn); ShowDummyHealth(seen); CHECK(seen.health == 100);
    // Again takes the old one away, and so does despawning. The kind is known without anybody around.
    g_people.clear(); SpawnDummy(20); CHECK(run(400) == kDummyStands && g_dummyRemoved == std::vector<uint64_t>{700} && CurrentDummy().hits == 0 && g_spawnedKind == 5012);
    g_dummySeen = g_dummySeen - 4000; CHECK(CurrentDummy().state == kDummyAway);
    RemoveDummy(); CHECK(run(0) == kNoDummy && g_dummyRemoved.size() == 2 && !g_dummyOn && !IsDummysHandle(enemy.handle));
    g_spawnKind = [](uint64_t* id, uint64_t, float, float, float, float, float, float) { *id = ~0ull; return id; };
    SpawnDummy(20); CHECK(run(400) == kDummyFailed && !DummyKind());
    g_dummyOn = 0;
    Put(base, kPhysicsWorld, world); g_player = playerWas; g_damage = damage; g_people = was; g_sight = sightWas; g_oneHitFailed = failed;
}

static std::vector<uint64_t> g_taken;
static void TestSpawner(uint8_t* base, Fake& player) {
    Object* world = At<Object*>(base, kPhysicsWorld); Put(base, kPhysicsWorld, uint64_t(0));
    auto sightWas = g_sight;
    auto run = [&](ULONGLONG waited, bool sees = true) {
        if (g_spawnAsked) g_spawnAsked = GetTickCount64() - waited;
        g_sight = {{100, 200, 50}, {0, 1, 0}, sees ? player.pawn : nullptr, GetTickCount64()};
        FollowSpawner(player.pawn);
        return std::string(SpawnNote());
    };
    CHECK(run(0).empty() && !g_spawnerOn);
    SpawnNext(); CHECK(g_spawnerOn && run(100).empty() && run(400) == "Choose something first.");
    CHECK(reinterpret_cast<uint8_t*>(g_makeEntity) == base + kSpawnKind.at && reinterpret_cast<uint8_t*>(g_takeEntity) == base + kRemoveEntity.at && reinterpret_cast<uint8_t*>(g_holdEntity) == base + kKeepLoaded.at);
    static uint64_t s_next = 900, s_held;
    g_makeEntity = [](uint64_t* id, uint64_t kind, float x, float y, float z, float a, float b, float c) {
        g_spawnedKind = kind; float all[] = {x, y, z, a, b, c}; memcpy(g_spawned, all, sizeof(all)); *id = s_next++; return id;
    };
    g_takeEntity = [](const uint64_t* id) { g_taken.push_back(*id); }; g_holdEntity = [](const uint64_t* id) { s_held = *id; };
    SetPlace({20, 3, 90}); SetNextSpawn(77, "Truck", false);
    SpawnNext(); CHECK(run(400) == "Done." && g_spawnedKind == 77 && s_held == 900 && SpawnedNames() == std::vector<std::string>{"Truck"} && !g_spawnAsked);
    CHECK(std::fabs(g_spawned[0] - 100) < 0.01f && std::fabs(g_spawned[1] - 220) < 0.01f && std::fabs(g_spawned[2] - 53.02f) < 0.1f && std::fabs(std::fabs(g_spawned[5]) - 270) < 0.01f);
    CHECK(run(400) == "Done." && SpawnedNames().size() == 1);  // only once
    SetNextSpawn(78, "Bear", true); SpawnNext(); run(400); SetNextSpawn(79, "Barrel", false); SpawnNext(); run(400);
    CHECK((SpawnedNames() == std::vector<std::string>{"Truck", "Bear", "Barrel"}));
    SpawnNext(); CHECK(run(2000, false).empty() && run(5100, false) == "Where you look is not known right now." && SpawnedNames().size() == 3);
    TakeSpawned(kTakeLast); CHECK(run(0) == "Removed." && g_taken == std::vector<uint64_t>{902} && SpawnedNames().size() == 2 && !g_spawnAsked);
    TakeSpawned(kTakeLooked); CHECK(run(100).empty() && run(400) == "Removed." && g_taken.size() == 2 && g_taken[1] == 900 && SpawnedNames().size() == 1);
    g_spawnedNow[0].at = {100, 100, 50};  // behind the player
    TakeSpawned(kTakeLooked); CHECK(run(400) == "That is none of yours." && g_taken.size() == 2);
    TakeSpawned(kTakeAll); CHECK(run(0) == "Removed." && g_taken.size() == 3 && SpawnedNames().empty());
    g_spawnedNow.resize(kMostSpawned); SpawnNext(); CHECK(run(400)[0] == '1' && SpawnedNames().size() == kMostSpawned); g_spawnedNow.clear();
    g_makeEntity = [](uint64_t* id, uint64_t, float, float, float, float, float, float) { *id = ~0ull; return id; };
    SpawnNext(); CHECK(run(400) == "The game did not make it. Try another one." && SpawnedNames().empty());
    g_makeEntity = [](uint64_t* id, uint64_t, float, float, float, float, float, float) { *reinterpret_cast<volatile int*>(8) = 1; return id; };
    SpawnNext(); CHECK(run(400)[0] == 'T' && !g_spawnerWorks); SpawnNext(); CHECK(!g_spawnAsked);
    InterlockedExchange(&g_spawnerWorks, 1); g_spawnerOn = 0; g_sight = sightWas; Put(base, kPhysicsWorld, world);
}

static std::vector<uint64_t> g_killed;
static uint64_t g_killer;
static void TestAura(uint8_t* base, Fake& player, Fake&) {
    KillFn own; CHECK(Resolve(kKill, own) && reinterpret_cast<uint8_t*>(own) == base + kKill.at);
    g_kill = [](const uint64_t* id, uint64_t by) { g_killed.push_back(*id); g_killer = by; };
    g_player = player.handle;
    auto was = g_people; g_people.clear();
    auto add = [](uint64_t id, float away, int kind, int relation) {
        auto& e = g_people[id]; e.time = GetTickCount64(); e.person.id = id; e.person.kind = decltype(e.person.kind)(kind); e.person.relation = decltype(e.person.relation)(relation);
        for (int i = 0; i < 3; i++) e.person.position[i] = g_playerPosition[i] + (i ? 0 : away);
    };
    add(100, 5, kHuman, kHostile); add(101, 30, kHuman, kHostile); add(102, 5, kHuman, kFriendly); add(103, 5, kHuman, kNeutral);
    add(104, 6, kAnimal, kHostile); add(105, 5, kVehicle, kHostile); add(106, 5, kAnimal, kNeutral); add(107, 5, kHuman, kAllied);
    auto run = [&] { g_killed.clear(); Sleep(130); for (auto& p : g_people) p.second.time = GetTickCount64(); FollowAura(); return g_killed; };
    CHECK(run().empty());
    Aim aimWas = CurrentAim(), aim; aim.enemies = true; aim.friendlies = aim.animals = false; SetAim(aim); SetAura(true, 25); CHECK(run() == std::vector<uint64_t>{100} && g_killer == At<uint64_t>(player.entity, 8));
    CHECK(run().empty());  // not again at once
    aim.animals = true; SetAim(aim); { auto k = run(); std::sort(k.begin(), k.end()); CHECK((k == std::vector<uint64_t>{104, 106})); }
    SetAura(true, 40); CHECK(run() == std::vector<uint64_t>{101} && AuraKills() == 4);
    aim.enemies = false; aim.friendlies = true; aim.animals = false; SetAim(aim);
    { auto k = run(); std::sort(k.begin(), k.end()); CHECK((k == std::vector<uint64_t>{102, 107})); }  // but nobody neutral
    aim.friendlies = false; SetAim(aim); for (auto& t : g_tried) t.second.last -= 1100;
    CHECK(run().empty()); aim.enemies = true; SetAim(aim); g_tried.clear(); g_people.erase(100); g_people.erase(101);
    for (int i = 0; i < 6; i++) add(200 + i, 10.0f - i, kHuman, kHostile);
    CHECK((run() == std::vector<uint64_t>{205, 204, 203, 202})); CHECK((run() == std::vector<uint64_t>{201, 200}));
    for (int i = 0; i < 8; i++) { for (auto& t : g_tried) t.second.last -= 1100; run(); }
    CHECK(g_tried[200].times == kMostTries && g_killed.empty());  // somebody who can't die is left alone
    g_kill = [](const uint64_t*, uint64_t) { *reinterpret_cast<volatile int*>(8) = 1; };
    add(300, 1, kHuman, kHostile); run(); CHECK(!AuraWorks());
    // The circle: the game's own function says that there is no terrain, so it is flat. Then a slope, a cave and the air.
    std::vector<float> ring;
    auto away = [&](size_t i) { float d = 0; for (int k = 0; k < 3; k++) { float x = ring[i * 3 + k] - (k == 2 ? 0.15f : 0) - g_playerPosition[k]; d += x * x; } return std::sqrt(d); };
    InterlockedExchange(&g_auraWorks, 1); g_playerTime = GetTickCount64();
    SetAura(true, 25); DrawRing();
    CHECK(reinterpret_cast<uint8_t*>(g_heightAt) == base + kTerrainHeight.at && AuraRing(ring) && ring.size() == 101 * 3 && std::fabs(ring[2] - g_playerPosition[2] - 0.15f) < 0.001f);
    HeightFn heightWas = g_heightAt; void* terrainWas = At<void*>(base, kTerrain); static float ground; ground = g_playerPosition[2]; static float middle; middle = g_playerPosition[0];
    Put(base, kTerrain, New(16));
    g_heightAt = [](void*, float x, float) { return ground + (x - middle) * 0.5f; };
    DrawRing(); AuraRing(ring);
    float least = 1e9f, most = 0; for (size_t i = 0; i < ring.size() / 3; i++) least = std::min(least, away(i)), most = std::max(most, away(i));
    printf("circle on a slope: %.2f to %.2f m\n", least, most);
    CHECK(least > 24.5f && most < 25.5f && ring[2] > g_playerPosition[2] + 9);
    for (float off : {10.0f, -30.0f}) { ground = g_playerPosition[2] + off; DrawRing(); AuraRing(ring); CHECK(std::fabs(ring[2] - g_playerPosition[2] - 0.15f) < 0.001f); }
    g_heightAt = [](void*, float, float) { return *reinterpret_cast<volatile float*>(8); }; DrawRing(); CHECK(!g_heightAt); DrawRing(); CHECK(AuraRing(ring));
    g_heightAt = heightWas; Put(base, kTerrain, terrainWas);
    SetAura(false, 25); CHECK(!AuraRing(ring)); SetAim(aimWas); InterlockedExchange(&g_auraWorks, 1); g_kill = nullptr;
    g_people = was;
}

static void TestToughVehicle(uint8_t* base, Fake& player) {
    VehicleOfFn own; CHECK(Resolve(kVehicleOf, own) && reinterpret_cast<uint8_t*>(own) == base + kVehicleOf.at);
    static uint64_t in; in = ~0ull;
    g_vehicleOf = [](const uint64_t*, uint64_t* out) { *out = in; return out; };
    Fake cars[2] = {{50, 1}, {51, 2}};
    for (Fake& c : cars) c.pawn[kCanBreak] = 1;
    auto run = [&] { FollowOwnVehicle(player.pawn); if (WatchesVehicles()) for (Fake& c : cars) ToughenVehicle(c.pawn); return cars[0].pawn[kCanBreak] * 10 + cars[1].pawn[kCanBreak]; };
    CHECK(run() == 11 && !WatchesVehicles());
    in = 50; CHECK(run() == 11 && InVehicle());
    Person car = {}; car.kind = kVehicle; car.id = 50; CHECK(SitsIn(car)); car.id = 51; CHECK(!SitsIn(car)); car.id = 50; car.kind = kHuman; CHECK(!SitsIn(car));
    // The player's own place stays behind, and the vehicle drives on.
    float at[3], was[3]; AfterPlayer(player.pawn);
    Put(cars[0].entity, 0x60, 900.0f); run(); AfterPlayer(player.pawn); CHECK(PlayerPosition(at) && at[0] == 900 && at[1] == 20);
    in = ~0ull; run(); AfterPlayer(player.pawn); CHECK(PlayerPosition(was) && was[0] == At<float>(player.entity, 0x60));
    in = 50; SetToughVehicle(true); CHECK(run() == 1 && InVehicle() && run() == 1);
    in = 51; CHECK(run() == 10);  // changed over
    in = ~0ull; CHECK(run() == 11 && !InVehicle());
    in = 50; run(); SetToughVehicle(false); CHECK(run() == 11);
    cars[0].pawn[kCanBreak] = 0; SetToughVehicle(true); run(); in = ~0ull; run(); CHECK(cars[0].pawn[kCanBreak] == 0);  // the game's own
    in = 50; Put(cars[0].pawn, 8, uint64_t(0x1234)); run(); CHECK(!ToughVehicleWorks());
    SetToughVehicle(false); InterlockedExchange(&g_toughWorks, 1); g_vehicleOf = nullptr;
}

static int g_colored, g_locks;
static void TestHudColors(uint8_t* base) {
    InstallHudColors();
    CHECK(HudColorsWork() && g_elementUpdate == reinterpret_cast<UpdateFn>(base + kElementUpdate) && g_hudWeaponUpdate == reinterpret_cast<UpdateFn>(base + kHudWeaponUpdate.function));
    for (const HudPlace& p : kHudElements) CHECK(At<void*>(base + p.table, kHudUpdateIndex * 8) == reinterpret_cast<void*>(&ElementUpdate));
    g_elementUpdate = g_hudWeaponUpdate = [](uint8_t*, float, uint64_t, uint64_t) {};
    // Clips with their color at +0x40, kept in steps like the game does.
    using There = bool (*)(uint8_t*); using Colors = void (*)(uint8_t*, ColorTransform*);
    There there, wasThere; Colors get, set, was;
    CHECK(Swap(Method{kClipSetColor.table, 0}, kClipIsThere, there = [](uint8_t*) { return true; }, wasThere));
    CHECK(Swap(kClipGetColor, kClipGetColorIndex, get = [](uint8_t* clip, ColorTransform* c) { memcpy(c, clip + 0x40, sizeof(*c)); }, was));
    const Colors wasGet = was;
    CHECK(Swap(kClipSetColor, kClipSetColorIndex, set = [](uint8_t* clip, ColorTransform* c) {
        ColorTransform k = *c;
        for (float& x : k.times) x = float(int(x * 256)) / 256;
        for (float& x : k.add) x = float(int(x * 255)) / 255;
        memcpy(clip + 0x40, &k, sizeof(k)); g_colored++;
    }, was));
    const ColorTransform plain = {{0, 0, 0, 0}, {1, 1, 1, 1}};
    auto clip = [&](ColorTransform c) { uint8_t* o = New(0x100); Put(o, 0, base + kClipSetColor.table); Put(o, 0x40, c); return o; };
    auto times = [](uint8_t* o, float r, float g, float b, float a) {
        const auto c = At<ColorTransform>(o, 0x40);
        return std::fabs(c.times[0] - r) < .01f && std::fabs(c.times[1] - g) < .01f && std::fabs(c.times[2] - b) < .01f && std::fabs(c.times[3] - a) < .01f;
    };
    uint8_t *compass = New(0x400), *ammo = New(0x800), *a = clip(plain), *b = clip({{0.2f, 0, 0, 0}, {1, 0.5f, 1, 0.25f}});
    Put(compass, 0, base + 0x44e8e68); Put(compass, kElementState, 1); Put(compass, 0x98, a);
    Put(ammo, 8, ammo); Put(ammo, 0x268, b);
    float colors[kHudParts][3];
    for (auto& c : colors) for (float& x : c) x = 1;
    colors[kHudCompass][0] = 0.5f; colors[kHudAmmo][1] = 0.5f; colors[kHudAmmo][2] = 0;
    auto frame = [&] { g_colored = 0; ElementUpdate(compass, 0.01f, 0, 0); HudWeaponUpdate(ammo, 0.01f, 0, 0); return g_colored; };
    CHECK(frame() == 0);
    SetHudColors(true, colors);
    const LONG state = InterlockedExchange(&g_state, LONG(State::kRunning));
    CHECK(frame() == 1 && times(a, 1, 1, 1, 1) && times(b, 1, .25f, 0, .25f));  // the compass is not ready yet
    Put(compass, kElementState, 2);
    CHECK(frame() == 1 && times(a, .5f, 1, 1, 1));
    CHECK(frame() == 0);                                          // nothing to do
    Put(b, 0x40 + 28, 0.75f); CHECK(frame() == 0 && times(b, 1, .25f, 0, .75f));      // the game fades it
    Put(b, 0x40, ColorTransform{{0, 0, 0, 0}, {.5f, 1, 1, 1}}); CHECK(frame() == 1 && times(b, .5f, .5f, 0, 1));  // the game colors it
    for (int i = 0; i < 200; i++) { colors[kHudCompass][0] = 0.5f + 0.002f * i; if (i == 100) colors[kHudCompass][1] = 0.7f; SetHudColors(true, colors); frame(); }  // like a rainbow
    CHECK(times(a, .898f, .7f, 1, 1));
    uint8_t* fresh = clip(plain); Put(compass, 0x98, fresh); CHECK(frame() == 1 && times(fresh, .898f, .7f, 1, 1));  // the game loaded it again
    SetHudColors(false, colors);
    CHECK(frame() == 2 && times(fresh, 1, 1, 1, 1) && times(b, .5f, 1, 1, 1) && frame() == 0 && g_tints.empty());
    // The game may update its displays on several threads, with the colors going on and off.
    {
        struct Work { uint8_t* items[40]; } work[4];
        for (Work& w : work) for (auto& e : w.items) { e = New(0x400); Put(e, 0, base + 0x44e8e68); Put(e, kElementState, 2); Put(e, 0x98, clip(plain)); }
        static volatile LONG running; running = 4;
        for (Work& w : work) CloseHandle(CreateThread(nullptr, 0, [](LPVOID p) -> DWORD {
            for (const ULONGLONG end = GetTickCount64() + 1500; GetTickCount64() < end;) for (auto* e : static_cast<Work*>(p)->items) ElementUpdate(e, 0.01f, 0, 0);
            InterlockedDecrement(&running); return 0;
        }, &w, 0, nullptr));
        for (int i = 0; running && i < 20000; i++) { SetHudColors(i & 1, colors); Sleep(1); }
        CHECK(running == 0 && HudColorsWork());
        SetHudColors(false, colors);
        for (Work& w : work) for (auto* e : w.items) ElementUpdate(e, 0.01f, 0, 0);
        bool plainAgain = true;
        for (Work& w : work) for (auto* e : w.items) plainAgain = plainAgain && times(At<uint8_t*>(e, 0x98), 1, 1, 1, 1);
        CHECK(plainAgain && g_tints.empty());
    }
    // Whole screens, with the game's own functions for their colors: the HUD, which holds the compass, and a menu.
    g_lockMovie = [](uint8_t*) { g_locks++; }; g_unlockMovie = [](uint8_t*) { g_locks--; };
    g_layoutRender = [](uint8_t*) {};
    struct Screen { uint8_t *layout, *holder, *root; } screens[2];
    auto plain_piece = [&](uint8_t* piece, uint8_t* core) {
        for (int i = 0; i < 4; i++) Put(piece, 0x5C + size_t(i) * 4, int16_t(256));
        Put(piece, 0xA0, core + kCoreCamera); Put(piece, kPiecePlace, kNowhere);
    };
    for (Screen& m : screens) {
        m = {New(0x100), New(0x100), New(0x200)};
        uint8_t *movie = New(64), *file = New(0x300), *plays = New(0x100), *player = New(64), *core = New(0x2000);
        Put(m.layout, kLayoutState, kLayoutReady); Put(m.layout, kLayoutHolder, m.holder); Put(m.layout, kLayoutMovie, movie); Put(movie, 8, file);
        Put(file, kFileLock, New(64)); Put(file, kFilePlays, plays); Put(file, kFileLoaded, uint8_t(1)); Put(plays, 8, player); Put(player, 8, core);
        Put(core, kCoreLevel + kLevelRoot, m.root); Put(m.root, kClipLevel, core + kCoreLevel); Put(m.root, kClipAbove, core + kCoreStage);
        Put(core, kCoreFrame + 4, 25600); Put(core, kCoreFrame + 12, 14400);  // 1280 x 720 in twentieths, drawn at 1920 x 1080
        Put(core, kCoreCamera, 4915); Put(core, kCoreCamera + 12, 4915);
        plain_piece(m.root, core);
    }
    auto piece_is = [&](uint8_t* piece, int r, int g, int b, int o) {
        const int16_t* c = reinterpret_cast<const int16_t*>(piece + 0x5C);
        return c[0] == o && c[2] == r && c[4] == g && c[6] == b && !c[1] && !c[3] && !c[5] && !c[7] && g_locks == 0;
    };
    auto movie = [&](int i, int r, int g, int b, int o) { return piece_is(screens[i].root, r, g, b, o); };
    auto draw = [&] { for (Screen& m : screens) LayoutRender(m.layout); };
    for (auto& c : colors) for (float& x : c) x = 1;
    Put(compass, kElementMovie, screens[0].holder);
    const float rest[3] = {.5f, 1, 0}, menus[3] = {.25f, .5f, 1}, needle[3] = {1, .5f, .5f};
    memcpy(colors[kHudRest], rest, 12); memcpy(colors[kHudMenus], menus, 12); memcpy(colors[kHudCompass], needle, 12);
    draw(); CHECK(movie(0, 256, 256, 256, 256) && movie(1, 256, 256, 256, 256));
    SetHudColors(true, colors); frame(); draw(); frame();
    CHECK(movie(0, 128, 256, 5, 256) && movie(1, 64, 128, 256, 256) && times(fresh, 2, .5f, 25.6f, 1));  // together it is the compass's own color
    draw(); CHECK(movie(0, 128, 256, 5, 256));
    for (auto& c : colors) memcpy(c, menus, 12);  // one color for all
    SetHudColors(true, colors); frame(); draw(); frame();
    CHECK(movie(0, 64, 128, 256, 256) && movie(1, 64, 128, 256, 256) && times(fresh, 1, 1, 1, 1));
    CHECK(times(b, .5f * .25f, .5f, 1, 1));  // nothing colors the movie of the ammo as a whole, so the ammo gets all of the color
    CHECK((At<uint8_t>(screens[0].root, kPieceFlags) & 1) == 1);
    SetHudColors(false, colors); frame(); draw(); frame();
    CHECK(movie(0, 256, 256, 256, 256) && movie(1, 256, 256, 256, 256) && g_movieTints.empty() && HudColorsWork());
    // A menu with a picture that fills the screen: that one stays as it is, and what is beside it gets the color.
    uint8_t* core = At<uint8_t*>(screens[1].root, kClipLevel) - kCoreLevel;
    auto put_in = [&](uint8_t* above, int kind, int left, int right, int top, int bottom) {
        uint8_t *piece = New(0x200), *what = New(0x100);
        plain_piece(piece, core); Put(piece, kClipAbove, above); Put(piece, kPieceWhat, what); Put(what, kWhatKind, uint8_t(kind));
        const int place[4] = {left, right, top, bottom}; memcpy(piece + kPiecePlace, place, sizeof(place));
        Put(piece, kPieceNext, At<uint8_t*>(above, kPieceInside)); Put(above, kPieceInside, piece);
        return piece;
    };
    uint8_t* map = put_in(screens[1].root, 6, kNowhere, kNowhere, kNowhere, kNowhere);
    uint8_t* picture = put_in(map, kKindShape, -10, 1930, -10, 1090); uint8_t* icon = put_in(map, kKindShape, 100, 140, 100, 140);
    uint8_t* card = put_in(screens[1].root, 6, kNowhere, kNowhere, kNowhere, kNowhere); uint8_t* title = put_in(card, kKindInput, 0, 1920, 0, 1080);
    uint8_t* mask = put_in(card, kKindShape, 0, 1920, 0, 1080); Put(mask, kPieceMask, uint16_t(5));
    SetHudColors(true, colors);
    for (int i = 0; i < 3; i++) draw();
    CHECK(movie(1, 256, 256, 256, 256) && piece_is(map, 256, 256, 256, 256) && piece_is(picture, 256, 256, 256, 256));
    CHECK(piece_is(icon, 64, 128, 256, 256) && piece_is(card, 64, 128, 256, 256) && piece_is(title, 256, 256, 256, 256) && piece_is(mask, 256, 256, 256, 256));
    CHECK(movie(0, 64, 128, 256, 256) && At<int>(icon, kPieceColor) == 1);
    Put(icon, 0x60, int16_t(128)); Put(icon, 0x64, int16_t(256)); draw(); CHECK(piece_is(icon, 32, 128, 256, 256));  // the game changed it: half of its red
    Put(picture, kPiecePlace + 4, 500); draw();  // the picture became small, so the whole menu can have the color again
    CHECK(movie(1, 64, 128, 256, 256) && piece_is(icon, 128, 256, 256, 256) && piece_is(card, 256, 256, 256, 256));
    Put(picture, kPiecePlace, kNowhere); draw(); CHECK(movie(1, 256, 256, 256, 256) && piece_is(icon, 32, 128, 256, 256) && piece_is(card, 64, 128, 256, 256));
    Put(map, kPieceInside, picture); Put(picture, kPieceNext, uint64_t(0)); draw(); CHECK(piece_is(picture, 256, 256, 256, 256) && g_movieTints[core + kCoreLevel].pieces.size() == 1);  // the icon is gone
    SetHudColors(false, colors); draw(); CHECK(piece_is(card, 256, 256, 256, 256) && movie(0, 256, 256, 256, 256) && g_movieTints.empty() && HudColorsWork());
    colors[kHudCompass][0] = 1; SetHudColors(true, colors); Put(compass, 0x98, uint64_t(0x1234)); frame(); CHECK(!HudColorsWork());
    SetHudColors(false, colors); InterlockedExchange(&g_state, state);
    Swap(Method{kClipSetColor.table, 0}, kClipIsThere, wasThere, there); Swap(kClipGetColor, kClipGetColorIndex, wasGet, get); Swap(kClipSetColor, kClipSetColorIndex, was, set);
}

static int g_cleared, g_rendered;
static void TestHud(uint8_t* base) {
    InstallHud();
    CHECK(HudWorks() && At<void*>(base + kLayoutRender.table, kLayoutRenderIndex * 8) == reinterpret_cast<void*>(&LayoutRender));
    CHECK(reinterpret_cast<uint8_t*>(g_showMovie) == base + kShowMovie.at && reinterpret_cast<uint8_t*>(g_hideMovie) == base + kHideMovie.at);
    g_layoutRender = [](uint8_t*) { g_rendered++; };
    // The game's own functions hide the movies. They also tell the movie's player, which is not there here, so they stop early.
    g_hideMovie = [](uint8_t* movie) { movie[0x28] = 1; };
    g_showMovie = [](uint8_t* movie) { movie[0x28] = 0; };
    uint8_t *service = New(0x200), *entry = New(0x100), *player = New(0x400), *movies[2] = {New(0x40), New(0x40)};
    Put(service, 0, base + 0x44f37f0);  // CFCXHudService
    Put(service, kHudPlayers, entry); Put(service, kHudPlayers + 12, 1);
    Put(entry, 8, player);
    for (int i = 0; i < 2; i++) { Put(player, size_t(kHudMovies[i]), movies[i]); Put(movies[i], 8, movies[i]); }
    Put(base, kHudService, service);
    // A clip as the game makes it, asked by the game's own function whether it is there.
    uint8_t *logic = New(0x1000), *element = New(0x100), *clip = New(64), *handle = New(64), *node = New(64), *file = New(64), *plays = New(64);
    Put(logic, kReticleElement, element); Put(element, kElementState, 2); Put(element, kReticleClip, clip);
    Put(clip, kClipHandle, handle); Put(handle, 0, node); Put(node, kNodeFile, file); Put(node, 0x38, node); Put(file, kFilePlayer, plays);
    CHECK(reinterpret_cast<bool (*)(uint8_t*)>(base + 0x33cc4f0)(handle));
    void** picture = reinterpret_cast<void**>(New(0x200));
    picture[kPictureClear] = reinterpret_cast<void*>(static_cast<void (*)(uint8_t*)>([](uint8_t*) { g_cleared++; }));
    uint8_t *layouts[2] = {New(0x100), New(0x100)}, *drawn = New(64);
    Put(drawn, 0, picture);
    for (int i = 0; i < 2; i++) {
        uint8_t* movie = New(64);
        Put(movie, 8, i ? movie : plays);  // the second is a menu
        Put(layouts[i], kLayoutMovie, movie); Put(layouts[i], kLayoutPicture, drawn);
    }
    auto check = [&](int moviesHidden, int cleared, int rendered) {
        FollowHud(logic);
        g_cleared = g_rendered = 0;
        for (auto* l : layouts) LayoutRender(l);
        CHECK(movies[0][0x28] + movies[1][0x28] == moviesHidden && g_cleared == cleared && g_rendered == rendered);
    };
    check(0, 0, 2);
    SetHudHidden(true);
    check(2, 1, 1);
    movies[0][0x28] = 0;  // the game shows it again
    check(2, 1, 1);
    SetHudHidden(false);
    check(0, 0, 2);
    SetHudHidden(true);
    check(2, 1, 1);
    Put(player, kHudReasons, kHudGameHides);  // the game hides it meanwhile, so it must not come back
    SetHudHidden(false);
    check(2, 0, 2);
    // The game's own way to hide all sets that reason.
    Put(player, kHudReasons, uint64_t(0));
    uint8_t* test = New(0x100);
    void* was = At<void*>(base, 0x4f99508);
    Put(base, 0x4f99508, test);
    reinterpret_cast<void (*)(uint8_t*, bool)>(base + 0x2472600)(player, false);
    CHECK(At<uint64_t>(player, kHudReasons) == kHudGameHides);
    Put(base, 0x4f99508, was);
    SetHudHidden(true);
    Put(element, kReticleClip, uint64_t(0x1234));
    FollowHud(logic);
    CHECK(!HudWorks());
    SetHudHidden(false);
    Put(base, kHudService, uint64_t(0));
}

static void TestDamage(uint8_t* base, Fake& player, Fake& enemy) {
    const LONG state = g_state, wanted = g_wanted;
    g_state = LONG(State::kRunning); g_wanted = 0;
    SetOneHit(false); WatchHits(true);
    Poll();  // the hitmarker alone has to be enough to install it
    WatchHits(false);
    g_state = state; g_wanted = wanted;
    CHECK(OneHitWorks() && At<void*>(base + kDamage.table, kDamageIndex * 8) == reinterpret_cast<void*>(&Damage));
    CHECK(reinterpret_cast<uint8_t*>(g_damage) == base + kDamage.function);
    g_damage = [](uint8_t*, uint8_t*, uint8_t** victim, const float*, uint8_t**, float) { *victim = nullptr; return g_change; };  // takes the reference
    uint8_t* hit = New(0x200);
    auto by = [&](uint8_t* from, uint8_t* victim) { Put(hit, kDamageFrom, from); return Damage(nullptr, hit, &victim, nullptr, nullptr, 0); };
    Person p = {};
    p.id = At<uint64_t>(enemy.entity, 8); p.kind = kHuman; p.relation = kHostile;
    g_people[p.id] = {}; Person& known = g_people[p.id].person; known = p;
    g_change = -12;
    SetOneHit(false); CHECK(by(player.handle, enemy.handle) == -12);
    CHECK(SinceHit() > 1e8f);
    WatchHits(true);  // alone, without one hit kill
    CHECK(by(enemy.handle, player.handle) == -12 && by(enemy.handle, enemy.handle) == -12 && by(player.handle, player.handle) == -12 && SinceHit() > 1e8f);
    g_change = 0; by(player.handle, enemy.handle); CHECK(SinceHit() > 1e8f); g_change = -12;
    CHECK(by(player.handle, enemy.handle) == -12 && SinceHit() < 1);
    CHECK(HitCount(false) == 1 && HitCount(true) == 0);
    for (int r : {kFriendly, kAllied, kNeutral, kUnknown}) { known.relation = r; by(player.handle, enemy.handle); }
    CHECK(HitCount(false) == 1 && HitCount(true) == 4);
    known.relation = kSuspicious; by(player.handle, enemy.handle); known.relation = kHostile; by(player.handle, enemy.handle);
    CHECK(HitCount(false) == 3 && HitCount(true) == 4);
    WatchHits(false); g_lastHit = 0; CHECK(by(player.handle, enemy.handle) == -12 && SinceHit() > 1e8f);
    SetOneHit(true); CHECK(by(player.handle, enemy.handle) == kDeadly);
    CHECK(by(enemy.handle, player.handle) == -12 && by(enemy.handle, enemy.handle) == -12 && by(player.handle, player.handle) == -12);
    CHECK(by(nullptr, enemy.handle) == -12 && by(player.handle, nullptr) == -12);
    g_change = 0; CHECK(by(player.handle, enemy.handle) == 0); g_change = 5; CHECK(by(player.handle, enemy.handle) == 5); g_change = -12;
    for (int r : {kFriendly, kAllied}) { known.relation = r; CHECK(by(player.handle, enemy.handle) == -12); }
    for (int r : {kUnknown, kSuspicious, kNeutral}) { known.relation = r; CHECK(by(player.handle, enemy.handle) == kDeadly); }
    known.kind = kAnimal; CHECK(by(player.handle, enemy.handle) == kDeadly);
    known.kind = kVehicle; known.skeleton = true;  // away from the player, then around them
    for (int away : {50, 0}) {
        for (int c = 0; c < 8; c++) for (int i = 0; i < 3; i++) known.joints[c][i] = g_playerPosition[i] + (c >> i & 1 ? 2.0f : -2.0f) + (i ? 0 : away);
        CHECK(by(player.handle, enemy.handle) == (away ? kDeadly : -12));
    }
    g_people.erase(p.id); CHECK(by(player.handle, enemy.handle) == -12);
    CHECK(by(player.handle, reinterpret_cast<uint8_t*>(0x1234)) == -12 && !OneHitWorks());  // broken: the game's own damage
    InterlockedExchange(&g_oneHitFailed, 0); SetOneHit(false);
    // Kills: only what the player does, once for each, at once or by what a hit leaves behind.
    g_people[p.id].person = p;
    std::vector<Kill> kills;
    const float full = At<float>(enemy.health, 0x18);
    Put(enemy.graphic, 0, At<void*>(player.graphic, 0));  // was broken by an earlier test
    auto settle = [&] { for (int i = 0; i < 4; i++) FollowKills(player.pawn); Kills(kills); return kills.size(); };
    WatchKills(true, 30);
    Put(enemy.health, 0x18, 20.0f); g_change = -12;
    by(player.handle, enemy.handle); CHECK(settle() == 0);
    g_change = -25; by(enemy.handle, enemy.handle); CHECK(settle() == 0);
    by(player.handle, enemy.handle); by(player.handle, enemy.handle); CHECK(settle() == 1 && kills[0].enemy && kills[0].ago < 1 && kills[0].at[0] == At<float>(enemy.entity, 0x60));
    CHECK(std::fabs(kills[0].away[0] * kills[0].away[0] + kills[0].away[1] * kills[0].away[1] - 1) < 1e-3f);
    Put(enemy.health, 0x18, 0.0f); by(player.handle, enemy.handle); NoteDead(p.id, nullptr); CHECK(settle() == 1);  // dead already
    g_hurt.clear(); Put(enemy.health, 0x18, 20.0f); g_change = -5; by(player.handle, enemy.handle); const Vector burnt = {1, 2, 3}; NoteDead(p.id, &burnt); CHECK(settle() == 2 && kills[1].at[0] == 1);  // burned
    g_hurt.clear(); by(player.handle, enemy.handle); g_hurt[p.id].time -= kBleeds + 100; NoteDead(p.id, nullptr); CHECK(settle() == 2);
    NoteDead(12345, nullptr); CHECK(settle() == 2);  // somebody else's
    // A hit to the head takes more than it says, and nobody updates the dead.
    g_hurt.clear(); const LONG held = At<LONG>(enemy.handle, 8); g_change = -5; by(player.handle, enemy.handle);
    CHECK(settle() == 2 && At<LONG>(enemy.handle, 8) == held + 1); Put(enemy.health, 0x18, 0.0f); CHECK(settle() == 3 && settle() == 3 && At<LONG>(enemy.handle, 8) == held);
    Put(enemy.health, 0x18, 20.0f); g_hurt.clear(); by(player.handle, enemy.handle); g_hurt[p.id].time -= kBleeds + 100; settle(); CHECK(At<LONG>(enemy.handle, 8) == held);
    // The kill-aura knows no handle: who is not updated any more is dead.
    g_hurt.clear(); g_people[p.id].time = GetTickCount64() + 60000; NoteHurt(p.id, nullptr, 1); g_hurt[p.id].time -= 600; CHECK(settle() == 3);
    g_people[p.id].time = 0; CHECK(settle() == 4);
    WatchKills(true, 0); Sleep(20); CHECK(settle() == 0);
    WatchKills(false, 1); g_hurt.clear(); g_change = -100; by(player.handle, enemy.handle); CHECK(settle() == 0);
    CHECK(OneHitWorks()); WatchKills(true, 1); Put(enemy.graphic, 0, uint64_t(0x1234)); by(player.handle, enemy.handle); CHECK(OneHitWorks() && settle() == 0);
    WatchKills(false, 1); Put(enemy.health, 0x18, full); g_people.erase(p.id);
}

static void TestClassics(uint8_t* base, Fake& player, Fake& enemy) {
    InstallClassics();
    CHECK(ClassicsWork() && g_classicsReady);
    CHECK(At<void*>(base + kSpeed[0].table, kSpeedIndex * 8) == reinterpret_cast<void*>(&UpdateSpeed<0>) && At<void*>(base + kSpeed[1].table, kSpeedIndex * 8) == reinterpret_cast<void*>(&UpdateSpeed<1>) && At<void*>(base + kActivity.table, kActivityIndex * 8) == reinterpret_cast<void*>(&Activity));
    CHECK(!strcmp(At<char*>(g_playerCountersClass(), 0), "CFCXCountersComponentPlayer") && !strcmp(At<char*>(g_abilitiesClass(), 0), "CFCXPlayerAbilitiesComponent"));
    auto done = [&] { SetClassics({}); UpdateClassics(player.pawn); };

    // Speed: the game's result, made larger. Stamina and oxygen are full before the game looks at them.
    uint8_t *counters = New(0x1000), *stamina = New(64), *oxygen = New(64), *mask = New(64), *state = New(0x1000);
    uint8_t* realState = At<uint8_t*>(player.pawn, kPawnState);
    g_speedState = state;
    Put(player.pawn, kPawnState, state);
    Put(counters, 0, base + kSpeed[1].table); Put(counters, 8, player.handle);
    Put(counters, kStamina, stamina); Put(counters, kOxygen, oxygen); Put(counters, kOxygenMask, mask);
    for (uint8_t* a : {stamina, oxygen, mask}) { Put(a, kAttributeValue, 3.0f); Put(a, kAttributeMost, 100.0f); }
    // The game finds it in the player's list of components, as the class for more players that is made from the usual one.
    uint8_t *listBefore = At<uint8_t*>(player.entity, 0xA8), *withNeeds = New(64);
    memcpy(withNeeds, listBefore, 40); Put(withNeeds, 24, counters);
    Put(player.entity, 0xA8, withNeeds);
    CHECK(Component(player.entity, g_playerCountersClass()) == counters);
    g_updateSpeed[0] = g_updateSpeed[1] = [](uint8_t*) { Put(g_speedState, 0x94, 1.0f); Put(g_speedState, 0xDB0, 6.0f); Put(g_speedState, 0xDB4, 7.0f); };
    Classics c;
    c.stamina = true; c.speed = 2;
    SetClassics(c);
    UpdateClassics(player.pawn);
    UpdateSpeed<1>(counters); UpdateSpeed<1>(counters);  // not twice as large each time
    CHECK(At<float>(state, 0x94) == 2 && At<float>(state, 0xDB0) == 12 && At<float>(state, 0xDB4) == 14);
    CHECK(At<float>(stamina, kAttributeValue) == 100 && At<float>(oxygen, kAttributeValue) == 3);
    c = {}; c.oxygen = true;
    SetClassics(c); UpdateSpeed<0>(counters); UpdateClassics(player.pawn);
    CHECK(At<float>(state, 0x94) == 1 && At<float>(oxygen, kAttributeValue) == 100 && At<float>(mask, kAttributeValue) == 100);
    // The jump: the game's own functions set it (a script's height, then none) and read it.
    auto setJump = reinterpret_cast<void (*)(uint8_t*, float)>(base + 0x1be13a0);
    auto jumpHeight = [&] { return reinterpret_cast<float (*)(uint8_t*)>(base + 0x1bac7e0)(player.pawn); };
    Put(state, kJumpUsual, 1.5f); setJump(player.pawn, 0);
    CHECK(jumpHeight() == 1.5f);
    c = {}; c.jump = 4; SetClassics(c); UpdateClassics(player.pawn); UpdateClassics(player.pawn);
    CHECK(jumpHeight() == 6);  // not higher each time
    setJump(player.pawn, 2); UpdateClassics(player.pawn);
    CHECK(jumpHeight() == 8);
    SetClassics({}); UpdateClassics(player.pawn);
    CHECK(jumpHeight() == 2);
    setJump(player.pawn, 0); UpdateClassics(player.pawn);
    CHECK(jumpHeight() == 1.5f);
    c = {}; c.speed = 3; SetClassics(c); Put(counters, 8, enemy.handle); UpdateSpeed<1>(counters);
    CHECK(At<float>(state, 0x94) == 1);  // another player's
    done(); Put(player.entity, 0xA8, listBefore);
    // The places are the ones that the game's own small functions give for this pawn.
    CHECK(reinterpret_cast<uint8_t* (*)(uint8_t*)>(base + 0x1ba2650)(player.pawn) + 0x84 == state + kSpeeds[0]);
    CHECK(reinterpret_cast<uint8_t* (*)(uint8_t*)>(base + 0x1bac780)(player.pawn) + 0x1C0 == state + kSpeeds[1]);

    // Stealth, next to god mode.
    uint8_t *game = New(256), *world = New(256), *rules = New(256);
    Put(base, kGamePointer, game); Put(game, kWorldInGame, world); Put(world, kRulesInWorld, rules);
    c = {}; c.stealth = true; SetClassics(c); UpdateClassics(player.pawn);
    CHECK(At<int>(rules, kPlayerIgnored) == 1 && At<int>(rules, kGodMode) == 0);
    done(); CHECK(At<int>(rules, kPlayerIgnored) == 0);

    // Slow motion, with the game's own function for scripts.
    uint8_t* clock = New(256);
    void* realClock = At<void*>(base, kClock);
    Put(base, kClock, clock);
    auto scale = [&] { return At<double>(clock, kTimeScale); };
    Put(clock, kTimeScale, 1.0);
    c = {}; c.time = 0.4f; SetClassics(c); UpdateClassics(player.pawn);
    CHECK(std::fabs(scale() - 0.4) < 1e-6);
    c.time = 0.5f; SetClassics(c); UpdateClassics(player.pawn);
    CHECK(scale() == 0.5);
    Put(clock, kTimeScale, 0.1);  // the game's own
    UpdateClassics(player.pawn); CHECK(scale() == 0.1);
    Put(clock, kTimeScale, 1.0); UpdateClassics(player.pawn); CHECK(scale() == 0.5);
    UpdateTime(true); CHECK(scale() == 1);
    UpdateClassics(player.pawn); done(); CHECK(scale() == 1);
    Put(base, kClock, realClock);

    // Enemies' weapons, both kinds of shot.
    static int s_shots;
    g_shoot[0] = [](uint8_t*, uint8_t*) { s_shots++; };
    g_flame = [](uint8_t*, float) { s_shots++; };
    uint8_t *weapon = New(0x1000), *flames = New(256);
    Put(flames, 0x50, weapon); Put(weapon, 0x70, enemy.handle);
    Entry& e = g_people[2];
    e.person.id = 2; e.person.kind = kHuman; e.person.relation = kHostile;
    Shoot<0>(weapon, enemy.pawn); Flame(flames, 0); CHECK(s_shots == 2);
    c = {}; c.jam = true; SetClassics(c);
    Shoot<0>(weapon, enemy.pawn); Flame(flames, 0); CHECK(s_shots == 2);
    Shoot<0>(weapon, player.pawn); CHECK(s_shots == 3);
    e.person.relation = kFriendly; Shoot<0>(weapon, enemy.pawn); CHECK(s_shots == 4);
    done();

    // Fishing: the game's table is in the middle of the object.
    uint8_t *fishing = New(0x1000), *inner = fishing + 0x600;
    Put(inner, -4, 0x600 - kFishingBase);
    Put(fishing, kLineHealth, 0.3f); Put(fishing, kLineBreaks, 0.2f);
    g_fishing = [](uint8_t*, float) {};
    Fishing(inner, 0.1f); CHECK(At<float>(fishing, kLineHealth) == 0.3f);
    c = {}; c.line = true; SetClassics(c); Fishing(inner, 0.1f);
    CHECK(At<float>(fishing, kLineHealth) == 1 && At<float>(fishing, kLineBreaks) == 0);

    // Countdowns, changed by the game's own functions.
    uint8_t *activity = New(256), *all = New(64), *objective = New(256), *timers = New(256), *nodes[3] = {New(64), New(64), New(64)}, *named[3] = {New(256), New(256), New(256)};
    void* list[] = {objective};
    Put(activity, kActivityState, kActivityRuns); Put(activity, kObjectives, all);
    Put(all, 8, list); Put(all, 0x14, 1u);
    objective[kObjectiveTimer] = 1; Put(objective, kObjectiveTimer + kTimerLimit, 60.0f); Put(objective, kObjectiveTimer + 0x20, 10.0f);
    objective[kObjectiveTimer] = 2;  // stands still, so that the clock is not asked
    void* realTimers = At<void*>(base, kNamedTimers);
    Put(base, kNamedTimers, timers); Put(timers, kTimerTree, nodes[0]); Put(nodes[0], 0, nodes[1]); Put(nodes[0], 8, nodes[2]);
    for (int i = 0; i < 3; i++) { Put(nodes[i], kTreeObject, named[i]); Put(named[i], kTimerSeconds, 20.0f); Put(named[i], kTimerFlags, i); }  // stopped, runs, counts up
    g_activity = [](uint8_t*, float) { return false; };
    CHECK(!Activity(activity, 0.1f));
    AddTime(30); UpdateClassics(player.pawn);
    CHECK(At<float>(named[0], kTimerSeconds) == 20 && At<float>(named[1], kTimerSeconds) == 50 && At<float>(named[2], kTimerSeconds) == 20);
    CHECK(Activity(activity, 0.1f) && At<float>(objective, kObjectiveTimer + kTimerLimit) == 90);
    CHECK(!Activity(activity, 0.1f) && At<float>(objective, kObjectiveTimer + kTimerLimit) == 90);  // only once
    UpdateClassics(player.pawn); CHECK(At<float>(named[1], kTimerSeconds) == 50);
    AddTime(30); UpdateClassics(player.pawn); Activity(activity, 0.1f);
    CHECK(At<float>(objective, kObjectiveTimer + kTimerLimit) == 120);
    Put(base, kNamedTimers, realTimers);

    // The bag. Its methods are replaced in a copy of the table, except what the test is about.
    g_bagType = g_bagClass(); g_abilitiesType = g_abilitiesClass();
    uint8_t *bag = New(0x1000), *abilities = New(0x1000), *special = New(0x3000);
    void* realSpecial = At<void*>(base, kSpecialItems);
    Put(base, kSpecialItems, special); Put(special, kMoneyItem, uint64_t(77));
    Put(bag, 0, base + kInventoryTable); Put(bag, 8, player.handle);
    Put(abilities, 0, base + kAbilitiesTable); Put(abilities, 8, player.handle);
    uint8_t *realList = At<uint8_t*>(player.entity, 0xA8), *components = New(64);
    memcpy(components, realList, 40); Put(components, 40, bag); Put(components, 48, abilities);
    Put(player.entity, 0xA8, components); Put(player.entity, 0xB4, 7u);
    CHECK(Component(player.entity, g_bagClass()) == bag && Component(player.entity, g_abilitiesClass()) == abilities);  // asks the game's own tables
    void* before;
    Swap(kQuantity, kQuantityIndex, reinterpret_cast<void*>(static_cast<int (*)(uint8_t*, uint64_t)>([](uint8_t*, uint64_t item) { return item == 77 ? g_dollars : 0; })), before);
    void *beforeSet, *beforeRoom;
    Swap(kSetQuantity, kSetQuantityIndex, reinterpret_cast<void*>(static_cast<void (*)(uint8_t*, uint64_t, int)>([](uint8_t*, uint64_t item, int n) { if (item == 77) g_dollars = n; })), beforeSet);
    Swap(kRoom, kRoomIndex, reinterpret_cast<void*>(static_cast<int (*)(uint8_t*, uint64_t)>([](uint8_t*, uint64_t) { return g_roomLeft; })), beforeRoom);
    g_dollars = 120;
    c = {}; c.money = c.perks = true; Put(abilities, kPerkPoints, 2);
    SetClassics(c); UpdateClassics(player.pawn);
    CHECK(g_dollars == kFullPurse && At<int>(abilities, kPerkPoints) == kEnoughPerks);
    // What was spent comes back, also when it was only a little. The purse is looked at twice a second.
    g_dollars -= 100; Put(abilities, kPerkPoints, kEnoughPerks - 3); Sleep(520); UpdateClassics(player.pawn);
    CHECK(g_dollars == kFullPurse && At<int>(abilities, kPerkPoints) == kEnoughPerks);
    done(); g_dollars = 5; UpdateClassics(player.pawn); CHECK(g_dollars == 5);

    // Crafting, with the game's own check of the ingredients.
    uint8_t *recipe = New(256), *needs = New(64);
    Put(recipe, 0x90, needs); Put(recipe, 0x9C, 1u); Put(needs, 0, uint64_t(5)); Put(needs, 0x10, 2);
    g_roomLeft = 1;
    CHECK(!CanCraft(bag, recipe));
    c = {}; c.crafting = true; SetClassics(c);
    CHECK(CanCraft(bag, recipe) && !CanCraft(bag, nullptr));
    g_roomLeft = 0; CHECK(!CanCraft(bag, recipe));
    g_removeItem = [](uint8_t*, uint64_t, int amount, int) { g_took += amount; return amount; };
    CHECK(RemoveItem(bag, 5, 2, kCrafted) == 2 && g_took == 0 && RemoveItem(bag, 5, 2, kSold) == 2 && g_took == 2);
    c = {}; c.components = true; SetClassics(c);
    CHECK(RemoveItem(bag, 5, 2, kCrafted) == 2 && g_took == 2 && !CanCraft(bag, recipe));

    // Homeopathics: one that works, whose time is run down by the game's own update.
    static uint8_t* s_potion;
    s_potion = New(256);
    uint8_t* entry = New(64);
    Put(s_potion, 8, base + kPotionItem); Put(s_potion, kPieces, 3);
    s_potion[kPotionActive] = 1; Put(s_potion, kPotionSeconds, 50.0f);
    Put(entry, kTreeObject, s_potion); Put(bag, kItemTree + 0x10, entry);
    auto run = [&](float seconds) { reinterpret_cast<void (*)(uint8_t*, float)>(base + 0x1f69180)(s_potion, seconds); };
    c = {}; c.buffs = true; SetClassics(c);
    UpdateClassics(player.pawn); run(5); CHECK(At<float>(s_potion, kPotionSeconds) == 45);
    UpdateClassics(player.pawn); CHECK(At<float>(s_potion, kPotionSeconds) == 50);
    // Off: what it worked longer is taken back.
    done(); CHECK(At<float>(s_potion, kPotionSeconds) == 45 && g_potionsHeld.size() == 1);
    run(5); UpdateClassics(player.pawn); CHECK(At<float>(s_potion, kPotionSeconds) == 40 && g_potionsHeld.empty());
    SetClassics(c); UpdateClassics(player.pawn);
    for (int i = 0; i < 10; i++) { run(5); UpdateClassics(player.pawn); }
    CHECK(At<float>(s_potion, kPotionSeconds) == 40);
    done(); CHECK(At<float>(s_potion, kPotionSeconds) > 0 && At<float>(s_potion, kPotionSeconds) < 0.01f);  // the game's next update ends it
    // Taken again while it is held: only what came after that counts.
    Put(s_potion, kPotionSeconds, 50.0f); SetClassics(c); UpdateClassics(player.pawn); run(30); UpdateClassics(player.pawn);
    Put(s_potion, kPotionSeconds, 60.0f); UpdateClassics(player.pawn); run(5); UpdateClassics(player.pawn);
    CHECK(At<float>(s_potion, kPotionSeconds) == 60);
    done(); CHECK(At<float>(s_potion, kPotionSeconds) == 55);
    auto realFind = g_findItem;
    g_findItem = [](uint8_t*, uint64_t item) -> uint8_t* { return item == 9 ? s_potion : nullptr; };
    c = {}; c.potions = true; SetClassics(c); UpdateClassics(player.pawn);
    g_took = 0;
    CHECK(RemoveItem(bag, 9, 1, 3) == 1 && g_took == 0 && RemoveItem(bag, 8, 1, 3) == 1 && g_took == 1);
    Put(s_potion, kPieces, 2); UpdateClassics(player.pawn); CHECK(At<int>(s_potion, kPieces) == 3);  // used in another way
    RemoveItem(bag, 9, 1, kSold); Put(s_potion, kPieces, 2); UpdateClassics(player.pawn); CHECK(At<int>(s_potion, kPieces) == 2);
    done();
    g_findItem = realFind;

    // The shop, with the game's own map of states.
    uint8_t *shop = New(256), *things = New(256), *entries = New(256), *thing[5];
    void* realShop = At<void*>(base, kShop);
    uint8_t states[0x18];
    memcpy(states, base + kShopStates, sizeof(states));
    Put(base, kShop, shop); Put(shop, kShopList, uint64_t(1)); Put(shop, kShopList + 8, things); Put(things, 0x20, entries); Put(things, 0x2C, 5u);
    uint8_t* sorted = New(256);
    for (int i = 0; i < 5; i++) {
        thing[i] = New(0x400);
        Put(entries, i * 16, uint64_t(i + 100)); Put(entries, i * 16 + 8, thing[i]); Put(thing[i], 0x20, uint64_t(i + 100));
        Put(sorted, i * 16, uint64_t(i + 100));
    }
    sorted[4 * 16 + 8] = 3;
    thing[0][0x221] = 1; thing[1][0x2F0] = 1; thing[1][0x3C1] = 1; thing[3][0x248] = 1; thing[3][0x3C8] = 1; Put(thing[3], 0x3C4, 2u); thing[4][0x220] = 1;
    Put(base, kShopStates + 8, sorted); Put(base, kShopStates + 0x14, 5u);
    c = {}; c.shop = true; SetClassics(c); UpdateClassics(player.pawn);
    CHECK(sorted[8] == 1 && sorted[24] == 0 && sorted[40] == 0 && sorted[56] == 0 && sorted[72] == 3);
    done(); CHECK(sorted[8] == 0 && sorted[72] == 3);
    memcpy(base + kShopStates, states, sizeof(states)); Put(base, kShop, realShop);

    // Something broken ends only that part.
    Put(base, kShop, uint64_t(0x1234));
    c = {}; c.shop = c.stealth = true; SetClassics(c); Sleep(1); g_partFailed[kShopPart] = 0;
    for (int i = 0; i < 2; i++) { UpdateClassics(player.pawn); Sleep(3100 * (1 - i)); }
    CHECK(!ClassicsWork() && g_partFailed[kShopPart] && !g_partFailed[kStealthPart] && At<int>(rules, kPlayerIgnored) == 1);
    done();
    Put(base, kShop, realShop); Put(base, kSpecialItems, realSpecial);
    Swap(kQuantity, kQuantityIndex, before, before); Swap(kSetQuantity, kSetQuantityIndex, beforeSet, beforeSet); Swap(kRoom, kRoomIndex, beforeRoom, beforeRoom);
    Put(player.entity, 0xA8, realList); Put(player.entity, 0xB4, 5u); Put(player.pawn, kPawnState, realState);
    g_people.erase(2);
}

// The camera's update and the player's way to hold a weapon, with made-up results of the game's own part.
static uint8_t *g_render, *g_holdList, *g_held, *g_animationType;
static float g_fovNow, g_handsNow;
static bool g_works;
static uint8_t* AnimationType(uint8_t*) { return g_animationType; }
static void TestCamera(uint8_t* camera, float, uint64_t, uint64_t) {
    if (g_works) { Put(camera, kOwnFov, g_fovNow); Put(camera, kOwnNearFov, g_handsNow); }
    if (g_works) for (int i = 0; i < 2; i++) { Put(g_render, 0x14 + 4 * i, g_fovNow); Put(g_render, 0x1C + 4 * i, g_handsNow); }
}
static void TestHold(uint8_t*, float, uint64_t, uint64_t) {
    uint32_t count = At<uint32_t>(g_holdList, 0xC);
    uint8_t* added = At<uint8_t*>(g_holdList, 0) + count * 0x30;
    Put(added, 0x10, 0.01f); Put(added, 0x14, 0.02f); Put(added, 0x18, 0.03f); Put(added, 0x20, -1);
    if (g_works) Put(g_holdList, 0xC, count + 1);
}

static uint8_t* g_state3;
static bool g_wall;
static Vector g_eyeNow = {10, 20, 3};
static void TestThirdCamera(uint8_t*, float, uint64_t, uint64_t) { if (g_works) Put(g_render, kEye, g_eyeNow); }

static void TestThird(uint8_t* base) {
    CHECK(g_thirdWorks);
    // The game's own function that writes how a camera is turned: turned by nothing, then a quarter to the left.
    auto turn = reinterpret_cast<void (*)(uint8_t*, const float*)>(base + 0x37de50);
    DWORD old;
    VirtualProtect(base + 0x410a288, 32, PAGE_READWRITE, &old);  // the DLL is loaded here without what it imports
    Put(base, 0x410a288, static_cast<float (*)(float)>(&sinf));
    Put(base, 0x410a2a0, static_cast<float (*)(float)>(&cosf));
    g_render = New(0x1000);
    auto axis = [&](int at, float x, float y, float z) {
        Vector v = At<Vector>(g_render, at);
        bool ok = std::fabs(v.x - x) < 0.001f && std::fabs(v.y - y) < 0.001f && std::fabs(v.z - z) < 0.001f;
        if (!ok) printf("  axis %x is %.2f %.2f %.2f\n", at, v.x, v.y, v.z);
        return ok;
    };
    const float ahead[3] = {0, 0, 0}, left[3] = {0, 0, 3.14159265f / 2};
    turn(g_render + 8, ahead);
    CHECK(axis(kRight, 1, 0, 0) && axis(kForward, 0, 1, 0) && axis(kUp, 0, 0, 1));
    turn(g_render + 8, left);
    CHECK(axis(kRight, 0, 1, 0) && axis(kForward, -1, 0, 0) && axis(kUp, 0, 0, 1));
    turn(g_render + 8, ahead);
    // The real filter for the ray, made and dropped, must fit in what it is given.
    alignas(16) uint8_t filter[128];
    memset(filter, 0x5A, sizeof(filter));
    void* made = g_makeFilter(filter, kCameraRays, 0);
    int used = 0;
    for (int i = 0; i < 128; i++) if (filter[i] != 0x5A) used = i + 1;
    printf("filter of %d bytes\n", used);
    CHECK(made == filter && used <= 64);
    g_dropFilter(filter);
    Hits none = {};
    g_dropHits(&none);

    uint8_t *camera = New(0x1000), *pawn = New(0x4000);
    g_state3 = New(0x1000);
    Put(pawn, kPawnState, g_state3);
    Put(g_state3, kArmsShown, uint8_t(1));
    static uint8_t* s_pawn;
    s_pawn = pawn;
    Put(camera, kCameraActive, uint8_t(1));
    g_camera = &TestThirdCamera;
    g_renderCamera = [](uint8_t*) { return g_render; };
    g_pawnOf = [](uint8_t*) { return s_pawn; };
    g_showArms = [](uint8_t* p, bool arms) { CHECK(p == s_pawn); Put(g_state3, kArmsShown, uint8_t(arms)); };
    g_physicsOf = [](uint8_t*, int) -> uint8_t* { return nullptr; };
    g_castRay = [](uint8_t*, const Vector* from, const Vector* along, Hits* hits, void*, uint8_t*, int kind) {
        CHECK(kind == kCameraTest);
        if (!g_wall || along->y > -1) return;
        hits->first = New(0x60);
        Vector far_ = {from->x, from->y - 2.4f, from->z}, close = {from->x, from->y - 1.2f, from->z};
        Put(hits->first, 0, far_); Put(hits->first, 0x30, close);
        hits->space = hits->count = 2;
    };
    g_dropHits = [](void*) {};
    uint8_t* world = At<uint8_t*>(base, kPhysicsWorld);
    VirtualProtect(base + kPhysicsWorld, 8, PAGE_READWRITE, &old);
    Put(base, kPhysicsWorld, New(64));
    auto at = [&](float x, float y, float z) {
        Vector v = At<Vector>(g_render, kEye);
        bool ok = std::fabs(v.x - x) < 0.001f && std::fabs(v.y - y) < 0.001f && std::fabs(v.z - z) < 0.001f;
        if (!ok) printf("  eye is %.2f %.2f %.2f\n", v.x, v.y, v.z);
        return ok;
    };
    View view;
    SetView(view);
    g_works = true;
    CameraUpdate(camera, 0, 0, 0);
    CHECK(at(10, 20, 3) && At<uint8_t>(g_state3, kArmsShown) == 1);
    view.third = true;
    view.back = 3; view.right = 0.5f; view.up = 0.25f;
    SetView(view);
    Put(camera, kCameraActive, uint8_t(0));  // another camera is in use
    CameraUpdate(camera, 0, 0, 0);
    CHECK(at(10, 20, 3) && At<uint8_t>(g_state3, kArmsShown) == 1);
    Put(camera, kCameraActive, uint8_t(1));
    CameraUpdate(camera, 0, 0, 0);
    CHECK(at(10.5f, 17, 3.25f) && At<uint8_t>(g_state3, kArmsShown) == 0);
    g_works = false;
    CameraUpdate(camera, 0, 0, 0);
    CHECK(at(10.5f, 17, 3.25f));  // not moved twice
    g_works = g_wall = true;
    CameraUpdate(camera, 0, 0, 0);
    CHECK(at(10.5f, 19, 3.25f));  // in front of the nearer wall
    Put(g_state3, kArmsShown, uint8_t(1));  // the game showed the arms again by itself
    CameraUpdate(camera, 0, 0, 0);
    CHECK(At<uint8_t>(g_state3, kArmsShown) == 0);
    view.third = false;
    SetView(view);
    CameraUpdate(camera, 0, 0, 0);
    CHECK(at(10, 20, 3) && At<uint8_t>(g_state3, kArmsShown) == 1);
    Put(g_state3, kArmsShown, uint8_t(0));  // now the game wants the body
    CameraUpdate(camera, 0, 0, 0);
    CHECK(At<uint8_t>(g_state3, kArmsShown) == 0);
    view.third = true;
    SetView(view);
    Put(pawn, kPawnState, uint64_t(0x1234));  // a broken object must only end this feature
    CameraUpdate(camera, 0, 0, 0);
    CHECK(!g_thirdWorks && g_viewWorks);
    Put(base, kPhysicsWorld, world);
}

// Bullets: a made-up weapon whose list of bullets is moved like the game moves it.
static uint8_t *g_list, *g_hits;
static bool g_first, g_gone;
static void TestBullets(uint8_t* strategy, float, uint64_t phase, uint64_t) {
    if (phase != 2) return;
    for (int i = 0; i < 2; i++) for (int a = 0; a < 3; a++) Put(g_list + i * 0x80, 0x10 + 4 * a, At<float>(g_list + i * 0x80, 0x10 + 4 * a) + At<float>(g_list + i * 0x80, 0x1C + 4 * a));
    if (!g_gone) return;
    memmove(g_list, g_list + 0x80, 0x80);  // the first one has hit something
    Put(strategy, kFlying + 0xC, 1u);
}

static void TestTracers(uint8_t* base, Fake& player, Fake& enemy) {
    InstallTracers();
    CHECK(g_tracersWork);
    for (int i = 0; i < kBulletClasses; i++) CHECK(At<void*>(base + kBullets[i].table, kBulletIndex * 8) == reinterpret_cast<void*>(kBulletDetours[i]));
    // The game's own lookup of a ray's result: no result in an empty list.
    uint8_t *world = New(0x1000), *rays = New(0x4000), *ray = New(0x618);
    Put(world, 0x118, rays); Put(rays, 0x1C00, ray); Put(rays, 0x1C0C, 1u); Put(ray, 0, 77);
    auto lookup = reinterpret_cast<RayResultFn>(base + 0x73ac50);
    CHECK(lookup(rays, 78) == nullptr && lookup(rays, 77) == ray + 8 && lookup(rays, 77) == ray + 8);
    DWORD old;
    uint8_t* real = At<uint8_t*>(base, kPhysicsWorld);
    VirtualProtect(base + kPhysicsWorld, 8, PAGE_READWRITE, &old);
    Put(base, kPhysicsWorld, world);
    g_hits = New(64);
    g_rayResult = [](uint8_t*, int id) -> uint8_t* { return id == 7 ? g_hits : nullptr; };
    for (UpdateFn& f : g_bullets) f = &TestBullets;

    uint8_t *strategy = New(0x1000), *weapon = New(0x1000);
    g_list = New(0x1000);
    Put(strategy, 0, base + kBullets[0].table); Put(strategy, kStrategyWeapon, weapon); Put(strategy, kFlying, g_list); Put(strategy, kFlying + 0xC, 2u);
    Put(strategy, 0xD4, -1); Put(strategy, 0xC8, 3);
    Put(weapon, 8, enemy.handle); Put(weapon, kWeaponOwner, player.handle);
    auto bullet = [&](int i, Vector at, Vector step) {
        uint8_t* b = g_list + i * 0x80;
        Put(b, 0, i ? -1 : 7); Put(b, 4, at); Put(b, 0x10, at); Put(b, 0x1C, step); Put(b, 0x28, step); Put(b, 0x40, i); Put(b, 0x48, 5);
    };
    bullet(0, {13, 21, 31}, {0, 10, 0}); bullet(1, {13, 21, 31}, {1, 10, 0});
    std::vector<Shot> shots;
    BulletUpdate<0>(strategy, 0, 1, 0);
    Shots(shots);
    CHECK(shots.empty() && g_flights.empty());  // nothing is switched on
    SetTracers(true, false, 0.2f);
    BulletUpdate<0>(strategy, 0, 1, 0);
    BulletUpdate<0>(strategy, 0, 1, 0);
    CHECK(g_flights.size() == 2);  // each only once
    Vector muzzle = {};
    CHECK(Muzzle(strategy, false, muzzle));
    printf("muzzle at %.2f %.2f %.2f\n", muzzle.x, muzzle.y, muzzle.z);
    BulletUpdate<0>(strategy, 0, 2, 0);
    BulletUpdate<0>(strategy, 0, 2, 0);
    Shots(shots);
    auto last = [&](size_t i) { Vector v; memcpy(&v, shots[i].points[shots[i].count - 1].data(), sizeof(v)); return v; };
    auto own = [&](size_t i) { const Shot& w = g_flights[i].shot; Vector v; memcpy(&v, w.points[w.count - 1].data(), sizeof(v)); return v; };  // without the muzzle
    CHECK(shots.size() == 2 && shots[0].mine && shots[0].ended == 0 && own(0).y == 41 && own(1).x == 15 && Length(last(0), own(0)) < Length(muzzle, {13, 21, 31}));
    CHECK(!memcmp(shots[0].points[0].data(), &muzzle, sizeof(muzzle)));
    CHECK(shots[0].count == 2 && shots[1].count == 2);  // no bend, although the muzzle is beside the bullet's way
    // It hits two things on its next step and is gone: it ends at the nearer one.
    uint8_t* found = New(0x100);
    Put(found, 0, Vector{13, 47, 31}); Put(found, 0x30, Vector{13, 44, 31});
    Put(g_hits, 0, found); Put(g_hits, 0xC, 2u);
    g_gone = true;
    BulletUpdate<0>(strategy, 0, 2, 0);
    Shots(shots);
    CHECK(shots.size() == 2 && last(0).y == 44 && shots[0].ended > 0 && own(1).y == 51 && shots[1].ended == 0);
    Sleep(300);
    g_gone = false;
    BulletUpdate<0>(strategy, 0, 2, 0);
    Shots(shots);
    CHECK(shots.size() == 1 && shots[0].ended == 0);
    Sleep(800);  // the weapon is not updated any more
    Shots(shots);
    CHECK(shots.empty() && g_flights.empty());
    // Hitmarkers. Bodies: 1 has the enemy, 2 a thing without health, 3 the player, others are the world.
    static uint8_t* bodies[4];
    uint8_t *prop = New(0x200), *propHandle = New(0x100);
    Put(propHandle, 0x10, prop);
    void* handles[] = {enemy.handle, propHandle, player.handle};
    for (int i = 1; i < 4; i++) { bodies[i] = New(0x100); Put(bodies[i], 8, handles[i - 1]); }
    uint8_t* empty = New(0x1000);
    CHECK(g_bodyOf(empty, 5) == nullptr);  // the game's own lookup, in a world without bodies
    g_bodyOf = [](uint8_t*, int id) -> uint8_t* { return id > 0 && id < 4 ? bodies[id] : nullptr; };
    static uint8_t* health;
    health = At<uint8_t*>(Component(At<uint8_t*>(enemy.handle, 0x10), g_game.countersClass()), 0x48);
    float healthy = At<float>(health, 0x18);
    static bool g_hurts;
    auto shoot = [&](std::vector<std::pair<int, float>> hits, bool stops, bool hurts) {
        SetTracers(true, false, 5);
        g_flights.clear();
        bullet(0, {13, 21, 31}, {0, 10, 0});
        Put(strategy, kFlying + 0xC, 1u);
        Put(health, 0x18, healthy);
        for (size_t i = 0; i < hits.size(); i++) { Put(found, i * 0x30, Vector{13, 21 + hits[i].second, 31}); Put(found, i * 0x30 + 0x18, hits[i].first); }
        Put(g_hits, 0xC, uint32_t(hits.size()));
        g_hurts = hurts;
        static bool stop; stop = stops;
        g_bullets[0] = [](uint8_t* s, float, uint64_t phase, uint64_t) {
            if (phase != 2) return;
            if (g_hurts) Put(health, 0x18, At<float>(health, 0x18) - 1);
            if (stop) Put(s, kFlying + 0xC, 0u); else Put(g_list, 0x14, At<float>(g_list, 0x14) + 10);
        };
        BulletUpdate<0>(strategy, 0, 1, 0);
        BulletUpdate<0>(strategy, 0, 2, 0);
        Shots(shots);
        Put(health, 0x18, healthy);
        return shots.size() == 1 && shots[0].struck;
    };
    CHECK(shoot({{1, 6}}, true, false) && shots[0].mark[1] == 27 && last(0).y == 27);   // at the end of the line
    CHECK(shoot({{0, 9}, {1, 6}}, true, false) && last(0).y == 27);                     // a wall behind
    CHECK(!shoot({{0, 4}, {1, 6}}, true, false) && last(0).y == 25);                    // stopped by a wall in front
    CHECK(shoot({{0, 4}, {1, 6}}, true, true) && last(0).y == 27);                      // the wall let it through
    CHECK(shoot({{2, 5.9f}, {1, 6}}, true, false) && !shoot({{2, 3}, {1, 6}}, true, false));  // a helmet, a crate
    CHECK(!shoot({{0, 6}}, true, false) && !shoot({{2, 6}}, true, false) && !shoot({{3, 6}}, true, false) && !shoot({}, false, false));
    CHECK(shoot({{1, 6}}, false, false) && shots[0].ended == 0 && std::fabs(shots[0].mark[1] - 27) < 1);  // went through
    CHECK(g_strikesWork);
    // Walls, with what they cost. The bullet has 250, and each number of a material takes ten times as much.
    static uint8_t* materials[8];
    for (int i = 0; i < 8; i++) { materials[i] = New(0x100); Put(materials[i], kResistance, i * 10); }
    auto materialWas = g_materialOf; g_materialOf = [](uint8_t n) { return materials[n & 7]; };
    static void* kinds[4]; kinds[kBodyKindIndex] = reinterpret_cast<void*>(+[](Object*) { return 1; });
    for (int i = 1; i < 4; i++) Put(bodies[i], 0, kinds);
    Put(strategy, kEnergyCost, 1.0f);
    auto walls = [&](std::vector<int> costs, std::vector<std::pair<int, float>> hits, bool stops, float energy = 25) {
        for (size_t i = 0; i < hits.size(); i++) { Put(found, i * 0x30 + kHitMaterial, uint8_t(costs[i])); Put(found, i * 0x30 + kHitNormal, Vector{0, -1, 0}); }
        Put(g_list, kBulletEnergy, energy); Put(g_list, kBulletLastBody, -1);
        return shoot(hits, stops, false);
    };
    CHECK(!walls({1, 1, 3}, {{10, 2}, {11, 4}, {12, 7}}, true) && last(0).y == 28 && shots[0].holes.size() == 2 && shots[0].ended > 0);  // the third one stops it
    CHECK(std::fabs(shots[0].holes[0][1] - 23) < 0.01f && std::fabs(shots[0].holes[1][1] - 25) < 0.01f && shots[0].holes[0][4] == -1);
    CHECK(!walls({1, 1, 3}, {{12, 7}, {11, 4}, {10, 2}}, true) && last(0).y == 23);  // as the nearest one costs the most
    CHECK(!walls({2, 2, 2}, {{10, 2}, {10, 4}, {11, 7}}, true) && last(0).y == 28 && shots[0].holes.size() == 2);  // its back is free
    CHECK(walls({1, 1, 3}, {{10, 2}, {1, 5}, {11, 8}}, true) && std::fabs(shots[0].mark[1] - 26) < 1 && last(0).y == 29);  // through somebody, up to the wall behind them
    CHECK(!walls({1, 1}, {{10, 2}, {11, 4}}, false) && shots[0].holes.size() == 2 && shots[0].ended == 0);
    CHECK(!walls({1, 1}, {{10, 2}, {11, 4}}, true) && own(0).y == 31 && shots[0].holes.size() == 2);  // its time was over
    CHECK(!walls({1}, {{10, 2}}, true, 0) && last(0).y == 23 && shots[0].holes.empty());  // nothing is known: the first one
    CHECK(g_costsWork);
    g_materialOf = [](uint8_t) { return reinterpret_cast<uint8_t*>(0x1234); };  // built differently: they end at the first one again
    CHECK(!walls({1, 1}, {{10, 2}, {11, 4}}, true) && last(0).y == 23 && !g_costsWork && g_tracersWork); g_costsWork = 1;
    Put(strategy, kEnergyCost, 0.0f); Put(g_list, kBulletEnergy, 0.0f); g_materialOf = materialWas;
    Put(bodies[1], 8, uint64_t(0x1234));  // a body that is built differently only ends the hitmarkers
    CHECK(!shoot({{1, 6}}, true, false) && !g_strikesWork && g_tracersWork && shots.size() == 1);
    g_bullets[0] = &TestBullets;
    g_flights.clear();
    SetTracers(true, false, 0.2f);
    bullet(0, {13, 21, 31}, {0, 10, 0});
    // Somebody else's, and a curved way that is longer than what is kept.
    Put(weapon, kWeaponOwner, enemy.handle);
    Put(strategy, kFlying + 0xC, 1u);
    BulletUpdate<0>(strategy, 0, 1, 0);
    CHECK(g_flights.empty());
    SetTracers(true, true, 5);
    BulletUpdate<0>(strategy, 0, 1, 0);
    for (int i = 0; i < 40; i++) { Put(g_list, 0x24, -0.3f * i); BulletUpdate<0>(strategy, 0, 2, 0); }
    Shots(shots);
    CHECK(shots.size() == 1 && !shots[0].mine && shots[0].count > 10 && shots[0].count <= Shot::kMost);
    // A bullet that drops, for four seconds: the line follows it closely, and what is drawn once stays there.
    auto beside = [](const Shot& s, const Vector& p) {
        float best = 1e9f;
        for (int i = 0; i + 1 < s.count; i++) {
            Vector a, b;
            memcpy(&a, s.points[i].data(), 12); memcpy(&b, s.points[i + 1].data(), 12);
            Vector d = {b.x - a.x, b.y - a.y, b.z - a.z};
            float t = ((p.x - a.x) * d.x + (p.y - a.y) * d.y + (p.z - a.z) * d.z) / (d.x * d.x + d.y * d.y + d.z * d.z);
            t = std::min(std::max(t, 0.0f), 1.0f);
            best = std::min(best, Length(p, {a.x + d.x * t, a.y + d.y * t, a.z + d.z * t}));
        }
        return best;
    };
    Flight drop = {};
    drop.aside = {0.5f, 0, -0.7f};
    std::vector<Vector> way;
    Shot shown = {};
    float off = 0, shift = 0;
    int most = 0;
    for (int i = 0; i <= 240; i++) {
        float t = i / 60.0f;
        way.push_back({0, 300 * t, 100 + 5 * t - 4.9f * t * t});
        AddPoint(drop, way.back());
        Shot now = FromMuzzle(drop);
        for (int k = 0; k + 1 < shown.count; k++) { Vector v; memcpy(&v, shown.points[k].data(), 12); shift = std::max(shift, beside(now, v)); }
        if (i && beside(now, {0.5f, 0, 99.3f}) > 0.001f) shift = 99;
        shown = now;
        most = std::max(most, now.count);
    }
    for (const Vector& v : way) off = std::max(off, beside(drop.shot, v));
    printf("curve of %d points, at most %.3f m beside the bullet, drawn parts moved by %.3f m\n", most, off, shift);
    CHECK(most > 15 && most < Shot::kMost && off < 0.15f && shift < 0.15f);
    // A corkscrew for 20 seconds: nothing is left out, however long it gets.
    {
        Flight spiral = {};
        std::vector<Vector> turns;
        for (int i = 0; i < 2000; i++) { turns.push_back({2 * std::sin(i * 0.4f), i * 0.5f, 100 + 2 * std::cos(i * 0.4f)}); AddPoint(spiral, turns.back()); }
        float worst = 0;
        for (int i = 0; i < 2000; i += 50) worst = std::max(worst, beside(spiral.shot, turns[i]));
        printf("a corkscrew of %d points, %.3f m beside\n", spiral.shot.count, worst);
        CHECK(spiral.shot.count > 1900 && int(spiral.shot.points.size()) == spiral.shot.count && worst < 0.02f && FromMuzzle(spiral).count == spiral.shot.count);
    }
    // A straight shot with a hit is one straight line from the muzzle to the hit.
    Flight straight = {};
    straight.aside = {1, 0, -0.5f};
    for (int i = 0; i < 6; i++) AddPoint(straight, {0, 10.0f * i, 0});
    straight.hit = true;
    Shot line = FromMuzzle(straight);
    CHECK(line.count == 2 && line.points[0][0] == 1 && line.points[0][2] == -0.5f && line.points[1][0] == 0 && line.points[1][1] == 50);
    // The player's muzzle is moved to where the weapon is on the screen.
    g_eye = {{muzzle.x - 1, muzzle.y, muzzle.z + 1}, {0, 1, 0}, {0, 0, 1}, {1, 0, 0}, 1.5f, GetTickCount64()};
    g_armsShown = 1;
    Vector moved;
    CHECK(Muzzle(strategy, true, moved) && std::fabs(moved.x - muzzle.x - 0.5f) < 0.001f && std::fabs(moved.z - muzzle.z + 0.5f) < 0.001f);
    // A broken list must only end this feature.
    Put(strategy, kFlying, uint64_t(0x1234));
    BulletUpdate<0>(strategy, 0, 1, 0);
    CHECK(!g_tracersWork && g_state == LONG(State::kRunning));
    SetTracers(false, false, 1);
    Put(base, kPhysicsWorld, real);
}

// The pattern on the gun: whichever frame the gun belongs to, a point on it must stay the same point.
static void TestGrip() {
    auto turned = [](float yaw, float pitch, Vector at, float larger) {
        Vector ahead = {-std::sin(yaw) * std::cos(pitch), std::cos(yaw) * std::cos(pitch), std::sin(pitch)}, right = {std::cos(yaw), std::sin(yaw), 0};
        return Pose{at, right, Cross(right, ahead), ahead, larger};
    };
    auto point = [](const Pose& p, Vector v) { return p.at + p.right * v.x + p.up * v.y + p.ahead * v.z; };
    Grip grip;
    SetGrip(false);
    CHECK(!CurrentGrip(grip));
    SetGrip(true);
    for (int late = 0; late < 2; late++) {
        g_known = 0;
        g_calm = {};
        std::vector<Pose> cameras, guns;
        float worst = 0, slid = 0;
        bool known = true;
        for (int n = 0; n < 400; n++) {
            float t = n / 60.0f;
            cameras.push_back(turned(std::sin(t * 2.1f) + 0.4f * std::sin(t * 7), 0.3f * std::sin(t * 3.3f), {1000 + 3 * std::sin(t), 2000 + t, 50}, 1.3f));
            // The gun swings in front of the camera, like in a reload.
            float swing = 0.3f * std::sin(t * 1.7f);
            Pose hand = turned(swing, -swing, {0.15f + 0.1f * swing, 0.4f, -0.17f}, 1);
            const Pose& c = cameras.back();
            auto way = [&](Vector v) { return c.right * v.x + c.ahead * v.y + c.up * v.z; };
            guns.push_back({c.at + way(hand.at), way(hand.right), way(hand.up), way(hand.ahead), 1});
            Keep({c, guns[late ? std::max(n - 1, 0) : n]});
            if (n < 120) continue;
            known = known && CurrentGrip(grip);
            for (int i = 0; i < Grip::kFrames; i++) {
                const Pose& was = cameras[n - i];
                if (grip.rows[i][0][3] != 1 || grip.rows[i][0][0] != was.at.x) known = false;
                Vector mark = {0.02f, 0.03f, 0.2f}, from = point(guns[n - i], mark) - was.at;
                // As it is drawn: the hands with their own field of view.
                const float seen[4] = {Dot(from, was.right) * 1.3f, Dot(from, was.up) * 1.3f, Dot(from, was.ahead), 1}, expected[3] = {mark.x, mark.y, mark.z};
                for (int a = 0; a < 3; a++) {
                    float got = 0;
                    for (int k = 0; k < 4; k++) got += grip.rows[i][2 + a][k] * seen[k];
                    float& off = late && !i ? slid : worst;
                    off = std::max(off, std::fabs(got - expected[a]));
                }
            }
        }
        printf("grip %d: a point on the gun moves by %.5f m, in the newest frame by %.4f m\n", late, worst, slid);
        CHECK(known && g_calm.late == late && worst < 0.001f && slid < 0.01f);
    }
    // Something that stays where it is while the player looks around is not the gun in the hands.
    g_known = 0;
    g_calm = {};
    for (int n = 0; n < 200; n++) Keep({turned(n * 0.03f, 0, {0, 0, 1}, 1), turned(0, 0, {0, 0.5f, 1}, 1)});
    CHECK(g_calm.lost && !CurrentGrip(grip) && !grip.rows[0][0][3]);
    g_calm = {};
    CHECK(CurrentGrip(grip));
    Sleep(300);
    CHECK(!CurrentGrip(grip));  // the hands are empty
    g_calm = {};
    g_known = 0;

    // The same through the camera, with an object as the game builds it.
    uint8_t *camera = New(0x1000), *pawn = New(0x4000), *state = New(0x1000), *render = New(0x1000), *weapon = New(0x1000);
    Fake gun(13, 10);
    static uint8_t *s_pawn, *s_render, *s_weapon;
    s_pawn = pawn; s_render = render; s_weapon = weapon;
    auto pawnOf = g_pawnOf; auto renderCamera = g_renderCamera; auto held = g_heldWeapon;
    g_pawnOf = [](uint8_t*) { return s_pawn; }; g_renderCamera = [](uint8_t*) { return s_render; };
    g_heldWeapon = [](uint8_t** h, int) { InterlockedDecrement(reinterpret_cast<volatile LONG*>(*h + 8)); return s_weapon; };
    uint8_t* owner = New(64);
    Put(camera, kCameraActive, uint8_t(1)); Put(pawn, 8, owner); Put(pawn, kPawnState, state); Put(state, kArmsShown, uint8_t(1));
    Put(render, kEye, Vector{10.5f, 19.9f, 30.2f}); Put(render, kForward, Vector{0, 1, 0}); Put(render, kUp, Vector{0, 0, 1}); Put(render, kRight, Vector{1, 0, 0});
    Put(weapon, 8, gun.handle);
    FollowGrip(camera);
    CHECK(CurrentGrip(grip) && std::fabs(grip.rows[0][2][3] + 0.1f) < 0.001f && std::fabs(grip.rows[0][3][3] - 0.2f) < 0.001f && std::fabs(grip.rows[0][4][3] + 0.5f) < 0.001f);
    CHECK(At<LONG>(owner, 8) == 0);
    Put(state, kArmsShown, uint8_t(0));
    g_known = 0;
    FollowGrip(camera);
    CHECK(!CurrentGrip(grip));  // third person
    Put(state, kArmsShown, uint8_t(1));
    Put(weapon, 8, uint64_t(0x1234));
    auto follow = [&] { FollowGrip(camera); };
    CHECK(!Guarded(follow));
    g_pawnOf = pawnOf; g_renderCamera = renderCamera; g_heldWeapon = held;
    SetGrip(false);
}

static void TestView(uint8_t* base, Fake& player) {
    InstallView();
    CHECK(g_viewWorks && At<void*>(base + kCamera.table, kCameraIndex * 8) == reinterpret_cast<void*>(&CameraUpdate) &&
          At<void*>(base + kHold.table, kHoldIndex * 8) == reinterpret_cast<void*>(&Hold));
    constexpr float kDeg = 3.14159265f / 180;
    uint8_t* camera = New(0x1000);
    g_render = New(0x1000);
    auto fov = [&](int at) { return At<float>(g_render, at) / kDeg; };
    auto near_ = [](float a, float b) { return std::fabs(a - b) < 0.01f; };
    Put(camera, 0x5C, 75 * kDeg); Put(camera, 0x60, 55 * kDeg); Put(camera, 0xD0, uint8_t(1));
    g_camera = &TestCamera; g_renderCamera = [](uint8_t*) { return g_render; };
    g_fovNow = 75 * kDeg; g_handsNow = 55 * kDeg; g_works = true;
    CameraUpdate(camera, 0, 0, 0);
    CHECK(near_(fov(0x14), 75) && near_(fov(0x1C), 55));  // nothing is switched on
    SetView({true, 100});
    CameraUpdate(camera, 0, 0, 0);
    CHECK(near_(fov(0x14), 100) && near_(fov(0x18), 100) && near_(fov(0x1C), 55) && near_(GamesView().degrees, 75) && near_(GamesView().handsDegrees, 55));
    g_works = false;
    for (int i = 0; i < 3; i++) CameraUpdate(camera, 0, 0, 0);
    CHECK(near_(fov(0x14), 100));  // not changed twice when the game does not work it out again
    g_works = true;
    g_fovNow = 40 * kDeg;  // zoomed in
    CameraUpdate(camera, 0, 0, 0);
    CHECK(near_(std::tan(fov(0x14) * kDeg / 2) / std::tan(40 * kDeg / 2), std::tan(50 * kDeg) / std::tan(37.5f * kDeg)));
    SetView({false, 90, true, 70});
    CameraUpdate(camera, 0, 0, 0);
    CHECK(near_(fov(0x14), 40) && near_(fov(0x1C), 70) && near_(fov(0x20), 70));
    Put(camera, 0xD0, uint8_t(0));
    g_fovNow = g_handsNow = 75 * kDeg;
    SetView({true, 100});
    CameraUpdate(camera, 0, 0, 0);
    CHECK(near_(fov(0x14), 100) && near_(fov(0x1C), 100));

    {   // What is near the eye is drawn too, but only while the arms are shown, and the game's own value comes back.
        uint8_t *pawn = New(0x3000), *state = New(0x2000);
        auto before = g_pawnOf;
        static uint8_t* shown; shown = pawn;
        g_pawnOf = [](uint8_t*) { return shown; };
        Put(pawn, kPawnState, state); Put(state, kArmsShown, uint8_t(1)); Put(camera, kCameraActive, uint8_t(1));
        Put(g_render, kStart, 0.1f);
        auto start = [&](bool closer) { View v; v.closer = closer; SetView(v); CameraUpdate(camera, 0, 0, 0); return At<float>(g_render, kStart); };
        CHECK(start(false) == 0.1f && start(true) == 0.03f && start(true) == 0.03f && start(false) == 0.1f);
        start(true); Put(state, kArmsShown, uint8_t(0));
        CHECK(start(true) == 0.1f);
        g_pawnOf = before; Put(camera, kCameraActive, uint8_t(0));
        SetView({true, 100});
    }

    // Two render cameras in turns, like in the game. The slider goes over the game's own value and must not stay there.
    uint8_t* both[2] = {g_render, New(0x1000)};
    Put(camera, 0xD0, uint8_t(1));
    g_handsNow = 55 * kDeg;
    for (float wanted : {65.0f, 74.0f, 75.0f, 75.0f, 76.0f, 90.0f, 120.0f, 75.0f, 65.0f}) {
        SetView({true, wanted, true, wanted - 20});
        for (int i = 0; i < 6; i++) {
            g_render = both[i % 2];
            CameraUpdate(camera, 0, 0, 0);
            CHECK(near_(fov(0x14), wanted) && near_(fov(0x18), wanted) && near_(fov(0x1C), wanted - 20));
        }
        // Copied from one to the other without being worked out again: not changed twice.
        g_works = false;
        memcpy(both[0] + 0x14, both[1] + 0x14, 16);
        g_render = both[0];
        CameraUpdate(camera, 0, 0, 0);
        CHECK(near_(fov(0x14), wanted) && near_(fov(0x1C), wanted - 20));
        g_works = true;
    }

    // The game's own option multiplies the world's field of view and stops at 120. The slider means what is drawn.
    for (uint8_t* r : both) { Put(r, kFovScale, 1.6f); Put(r, kFovScaled, uint8_t(1)); Put(r, kFovScaled + 1, uint8_t(1)); }
    // What the game's own projection makes of it.
    std::function<float(uint8_t*, bool)> project;
    if (!memcmp(base + 0x43f460, "\x48\x8b\xc4\x48\x89\x58\x18", 7) && !memcmp(base + 0x43f594, "\xf3\x0f\x11\xb3\x34\x02", 6)) {
        // The library is loaded without its imports. The projection needs two of them.
        auto import = [&](uint32_t jump, float (*function)(float)) {
            uint8_t* at = base + jump;
            CHECK(at[0] == 0xff && at[1] == 0x25);
            uint8_t* slot = at + 6 + At<int32_t>(at, 2);
            DWORD old;
            CHECK(VirtualProtect(slot, 8, PAGE_READWRITE, &old));
            memcpy(slot, &function, 8);
        };
        import(0x4035382, [](float x) { return std::tan(x); });
        import(0x4035364, [](float x) { return std::atan(x); });
        project = [&](uint8_t* render, bool hands) {
            alignas(16) static uint8_t out[0x2000];
            static const float screen[2] = {1920, 1080};
            memset(out, 0, sizeof(out));
            Put(render, 8 + 0x5c, 0.1f); Put(render, 8 + 0x60, 1000.0f);
            reinterpret_cast<void (*)(uint8_t*, uint8_t*, const float*, float, void*)>(base + 0x43f460)(render + 8, out, screen, 1, nullptr);
            CHECK(At<float>(out, hands ? 0x434 : 0x430) == 0);
            return At<float>(out, hands ? 0x238 : 0x234) / kDeg;
        };
        CHECK(near_(project(both[0], false), 104));  // 65 times 1.6
    } else printf("the game's projection is not tested here\n");
    for (float wanted : {60.0f, 75.0f, 76.0f, 100.0f, 119.0f, 120.0f, 121.0f, 150.0f, 130.0f, 90.0f, 170.0f, 60.0f, 140.0f}) {
        SetView({true, wanted});
        for (int i = 0; i < 4; i++) {
            g_render = both[i % 2];
            CameraUpdate(camera, 0, 0, 0);
            CHECK(near_(DrawnFov(g_render) / kDeg, wanted) && (wanted > 120) == !g_render[kFovScaled]);  // above it without the game's limit
            if (project) CHECK(near_(project(g_render, false), wanted) && near_(project(g_render, true), 55));
            CHECK(near_(fov(0x1C), 55) && near_(GamesView().degrees, 120));
        }
    }
    // The weapon alone above the limit, and both.
    for (float world : {0.0f, 90.0f, 150.0f}) {
        SetView({world > 0, world, true, 135});
        for (int i = 0; i < 4; i++) {
            g_render = both[i % 2];
            CameraUpdate(camera, 0, 0, 0);
            if (project) CHECK(near_(project(g_render, false), world > 0 ? world : 120) && near_(project(g_render, true), 135));
        }
    }
    SetView({true, 140});
    for (uint8_t* r : both) { g_render = r; CameraUpdate(camera, 0, 0, 0); }
    // Copied while the limit is off, then switched off: the game's own way comes back in both.
    memcpy(both[0], both[1], 0x100);
    g_render = both[0];
    g_works = false;
    CameraUpdate(camera, 0, 0, 0);
    CHECK(near_(DrawnFov(g_render) / kDeg, 140));
    g_works = true;
    SetView({});
    for (int i = 0; i < 20; i++) { g_render = both[i % 2]; CameraUpdate(camera, 0, 0, 0); }
    CHECK(!g_unlocked);
    for (uint8_t* r : both) CHECK(r[kFovScaled] == 1 && near_(At<float>(r, 0x18) / kDeg, 75) && near_(DrawnFov(r) / kDeg, 120) && near_(At<float>(r, 0x14) / kDeg, 75));
    for (uint8_t* r : both) { Put(r, kFovScaled, uint8_t(0)); Put(r, kFovScaled + 1, uint8_t(0)); }

    SetView({});
    TestThird(base);
    SetView({});

    // The player's animation, found through a component of the real class.
    g_animationType = g_animationClass();
    printf("class %s, depth %u\n", At<char*>(g_animationType, 0), At<uint32_t>(g_animationType, 8));
    uint8_t *component = New(256), *animation = New(256), *skeleton = New(0x1000), *entries = New(4096);
    void** table = reinterpret_cast<void**>(New(1024));
    table[1] = reinterpret_cast<void*>(&AnimationType);
    Put(component, 0, table); Put(component, 0x18, animation); Put(animation, 0x30, skeleton);
    At<void**>(player.entity, 0xA8)[1] = component;
    g_holdList = skeleton + kShifts;
    Put(g_holdList, 0, entries);
    g_held = New(0x1000);
    g_hold = &TestHold;
    g_heldWeapon = [](uint8_t** handle, int) { InterlockedDecrement(reinterpret_cast<volatile LONG*>(*handle + 8)); return g_held; };
    LONG references = At<LONG>(player.handle, 8);
    auto shift = [&](int entry, int axis) { return At<float>(entries, entry * 0x30 + 0x10 + 4 * axis); };
    SetView({false, 90, true, 70, {0.1f, 0.2f, -0.1f}});
    Hold(player.pawn, 0, 0, 0);
    CHECK(near_(shift(0, 0) * 100, 11) && near_(shift(0, 1) * 100, 22) && near_(shift(0, 2) * 100, -7));
    Put(g_held, kAimed, 0.5f);
    Hold(player.pawn, 0, 0, 0);
    Put(g_held, kAimed, 1.0f);
    Hold(player.pawn, 0, 0, 0);
    CHECK(near_(shift(0, 0) * 100, 11) && near_(shift(1, 0) * 100, 6) && near_(shift(2, 0) * 100, 1) && At<LONG>(player.handle, 8) == references);

    // Whether the player looks through the sights.
    CHECK(Sights() == 0);  // not watched
    WatchSights(true);
    SetView({});
    Hold(player.pawn, 0, 0, 0);
    CHECK(Sights() == 1 && At<LONG>(player.handle, 8) == references);
    Put(g_held, kWeaponReticle + 4, 0.1f);
    SetReticle(true, false);
    Hold(player.pawn, 0, 0, 0);
    CHECK(std::fabs(PlaceOfReticle(1920, 1080).down - 54) < 0.01f);  // the weapon knows it too
    SetReticle(false, false);
    uint8_t *before = At<uint8_t*>(player.pawn, kPawnState), *pose = New(0x1000);
    Put(player.pawn, kPawnState, pose);
    Hold(player.pawn, 0, 0, 0);
    CHECK(Sights() == 0);  // third person
    Put(pose, kArmsShown, uint8_t(1));
    Put(g_held, kAimed, 0.25f);
    Hold(player.pawn, 0, 0, 0);
    CHECK(Sights() == 0.25f);
    Sleep(300);
    CHECK(Sights() == 0);  // no longer updated, as in a vehicle
    uint8_t* held = g_held;
    g_held = reinterpret_cast<uint8_t*>(0x1234);
    Hold(player.pawn, 0, 0, 0);
    CHECK(!SightsWork() && g_viewWorks && Sights() == 0);
    g_held = held;
    Put(player.pawn, kPawnState, before);
    WatchSights(false);
    SetView({false, 90, true, 70, {0.1f, 0.2f, -0.1f}});
    Put(g_holdList, 0xC, uint32_t(3));
    g_works = false;
    Hold(player.pawn, 0, 0, 0);
    CHECK(near_(shift(2, 0) * 100, 1) && g_viewWorks);  // empty hands
    g_works = true;
    Put(component, 0x18, uint64_t(0x1234));  // a broken object must only end this feature
    Hold(player.pawn, 0, 0, 0);
    CHECK(!g_viewWorks && At<uint32_t>(g_holdList, 0xC) == 4);
    At<void**>(player.entity, 0xA8)[1] = nullptr;
    SetView({});
}

static uint64_t g_phase;
static void TestUpdate(uint8_t*, float, uint64_t phase, uint64_t) { g_phase = phase; }

// The same fake with the parts of an animal, and then of a vehicle.
static void TestAnimalAndVehicle(uint8_t* base, Fake& player, uint8_t* poses) {
    g_animalAgentType = g_game.animalAgentClass();
    printf("class %s, depth %u\n", At<char*>(g_animalAgentType, 0), At<uint32_t>(g_animalAgentType, 8));
    Fake wolf(7, 15);
    uint8_t* agent = New(0x6000);
    void** table = reinterpret_cast<void**>(New(1024));
    table[1] = reinterpret_cast<void*>(&AnimalAgentType);
    Put(agent, 0, table);
    At<void**>(wolf.entity, 0xA8)[4] = agent;
    uint8_t* relations = agent + kAnimalRelations.offset;
    Put(relations, 0, base + kAnimalRelations.table);
    void** entry = reinterpret_cast<void**>(New(64));
    entry[0] = player.handle;
    Put(relations, 0x214, 1u); Put(relations, 0x1c0 + 0 * 16, entry); Put(relations, 0x1c8 + 0 * 16 + 4, 1u);
    const float box[6] = {-0.5f, -1, 0, 0.5f, 1, 1};  // before it is turned by 90 degrees
    memcpy(wolf.graphic + kGraphicBox, box, sizeof(box));
    // Bones on a line from -0.9 to 0.9 along the body, and one far off that must be left out.
    for (int i = 0; i < kJoints; i++) { Put(poses + i * 32, 0x10, 0.0f); Put(poses + i * 32, 0x14, i == 7 ? 3.0f : -0.9f + 1.8f * i / (kJoints - 1)); Put(poses + i * 32, 0x18, 0.5f); }
    g_original[3] = &TestUpdate;
    Update<3>(wolf.pawn, 0.1f, 5, 0);
    std::vector<Person> all;
    Snapshot(all);
    Person* p = nullptr;
    for (Person& q : all) if (q.id == 7) p = &q;
    CHECK(p && p->kind == kAnimal && p->relation == kHostile && p->health == 75 && p->skeleton && p->distance == 5);
    CHECK(g_phase == 5);
    if (!p) return;
    Place place = PlaceOf(*p);
    int points = 0;
    for (auto& j : p->joints) points += j[3] != 0;
    printf("animal from %.2f %.2f %.2f to %.2f %.2f %.2f, %d points\n", place.low[0], place.low[1], place.low[2], place.high[0], place.high[1], place.high[2], points);
    CHECK(points == kJoints - 1 && std::fabs(place.low[0] - 14.1f) < .01f && std::fabs(place.high[0] - 15.9f) < .01f && std::fabs(place.high[1] - 20) < .01f);

    const float car[6] = {-2.4f, -1, 0, 2.4f, 1, 1.7f};
    memcpy(wolf.graphic + kGraphicBox, car, sizeof(car));
    auto vehicle = [&] { AfterAi(wolf.pawn, kVehicle); Snapshot(all); p = nullptr; for (Person& q : all) if (q.id == 7) p = &q; };
    vehicle();
    CHECK(p && p->kind == kVehicle && p->relation == kUnknown);
    if (!p) return;
    place = PlaceOf(*p);
    CHECK(std::fabs(place.low[0] - 14) < .01f && std::fabs(place.high[1] - 22.4f) < .01f && std::fabs(place.high[2] - 31.7f) < .01f);
    const float in[3] = {15.5f, 21, 30.5f}, out[3] = {18, 20, 30}, near_[3] = {16.3f, 20, 30};
    CHECK(Inside(*p, in, 0) && !Inside(*p, out, 0.5f) && Inside(*p, near_, 0.5f) && !Inside(*p, near_, 0));
    const float world[6] = {14, 17.6f, 30, 16, 22.4f, 31.7f};  // in case the box is one in the world
    memcpy(wolf.graphic + kGraphicBox, world, sizeof(world));
    vehicle();
    Place again = PlaceOf(*p);
    CHECK(std::fabs(again.low[0] - 14) < .01f && std::fabs(again.high[1] - 22.4f) < .01f);
    Put(wolf.graphic, kGraphicBox, NAN);
    vehicle();
    CHECK(p && p->skeleton && std::fabs(PlaceOf(*p).high[0] - 16.6f) < .01f);
    Put(wolf.health, 0x18, 0.0f);
    vehicle();
    CHECK(!p && g_state == LONG(State::kRunning));
}

// Aim: the game's own functions for the look angles, on a pawn that stands on something turned, and bullets.
static uint8_t *g_look, *g_aimPawn;
static bool g_covered;
static void AimCamera(uint8_t*, float, uint64_t, uint64_t) {  // what the camera shows follows from the look angles
    Vector angles;
    g_getLook(g_look, &angles);
    reinterpret_cast<void (*)(uint8_t*, const float*)>(g_game.base + 0x37de50)(g_render + 8, &angles.x);
    Put(g_render, kEye, Vector{10, 20, 31});
}
static uint8_t* g_rigid;
static Vector g_flies, g_placed;
static int g_faced;
static void TestAim(uint8_t* base, Fake& player, Fake& enemy) {
    DWORD old;
    VirtualProtect(base + 0x410a288, 0x80, PAGE_READWRITE, &old);  // the DLL is loaded here without what it imports
    Put(base, 0x410a288, static_cast<float (*)(float)>(&sinf)); Put(base, 0x410a2a0, static_cast<float (*)(float)>(&cosf));
    Put(base, 0x410a2f8, static_cast<float (*)(float)>(&asinf)); Put(base, 0x410a2c0, static_cast<float (*)(float, float)>(&atan2f));
    Put(base, 0x410a298, static_cast<float (*)(float, float)>(&fmodf));
    InterlockedExchange(&g_viewWorks, 1); InterlockedExchange(&g_thirdWorks, 1); InterlockedExchange(&g_tracersWork, 1);
    InterlockedExchange(&g_state, LONG(State::kRunning));  // stopped by the test before
    InstallAim();
    CHECK(g_aimReady && AimWorks());
    const float c = std::cos(0.5f), s = std::sin(0.5f);
    const float turned[3][4] = {{c, s, 0, 0}, {-s, c, 0, 0}, {0, 0, 1, 0}};
    memcpy(player.entity + 0x30, turned, sizeof(turned));
    g_look = New(0x400);
    uint8_t* owner = New(64);
    Put(g_look, 8, owner); Put(owner, 8, player.handle);
    g_render = New(0x1000);
    g_aimPawn = player.pawn;
    uint8_t* camera = New(0x1000);
    Put(camera, kCameraActive, uint8_t(1));
    g_camera = &AimCamera;
    g_renderCamera = [](uint8_t*) { return g_render; };
    g_pawnOf = [](uint8_t*) { return g_aimPawn; };
    g_lookOf = [](uint8_t*) { return g_look; };
    g_physicsOf = [](uint8_t*, int) -> uint8_t* { return nullptr; };
    g_castRay = [](uint8_t*, const Vector* from, const Vector* along, Hits* hits, void*, uint8_t*, int) {
        if (!g_covered) return;
        hits->first = New(0x60);
        Put(hits->first, 0, *from + *along * 0.5f);
        hits->space = hits->count = 1;
    };
    g_dropHits = [](void*) {};
    g_bodyOf = [](uint8_t*, int) -> uint8_t* { return nullptr; };
    uint8_t* real = At<uint8_t*>(base, kPhysicsWorld);
    VirtualProtect(base + kPhysicsWorld, 8, PAGE_READWRITE, &old);
    Put(base, kPhysicsWorld, New(0x1000));
    SetView({});
    // Two hostile people and a friend, who is nearest to the middle of the view.
    auto person = [&](uint64_t id, Vector head, int relation, float speed = 0) {
        Person p = {};
        p.id = id; p.relation = relation; p.health = p.maxHealth = 100;
        auto put = [&](int j, float down) { p.joints[j][0] = head.x; p.joints[j][1] = head.y; p.joints[j][2] = head.z - down; p.joints[j][3] = 1; };
        put(kHead, 0); put(kNeck, 0.1f); put(kSpine2, 0.4f);
        Entry e = {};
        e.person = p; e.time = GetTickCount64(); e.velocity[0] = speed;
        AcquireSRWLockExclusive(&g_lock);
        g_people[id] = e;
        ReleaseSRWLockExclusive(&g_lock);
    };
    auto fill = [&] {
        g_people.clear();
        person(11, {10, 60, 31}, kFriendly); person(12, {4, 60, 36}, kHostile); person(13, {30, 60, 31}, kHostile);
    };
    auto off = [&](Vector to) { return std::acos(std::min(1.0f, Dot(Unit(to - Vector{10, 20, 31}), At<Vector>(g_render, kForward)))) * 57.29578f; };
    auto look = [&](Vector angles) { Vector local; uint8_t* h = player.handle; g_localLook(&local, &h, &angles); g_setLook(g_look, &local); };
    auto frame = [&](int times = 1) { for (int i = 0; i < times; i++) CameraUpdate(camera, 0, 0, 0); };
    const Vector head = {4, 60, 36.08f};
    Aim aim;
    aim.mode = kSnapAim;
    aim.degrees = 20;
    SetAim(aim);
    fill();
    look({0, 0, 0});
    frame();
    Vector angles;
    g_getLook(g_look, &angles);
    printf("looks at %.4f %.4f %.4f, %.2f degrees off\n", angles.x, angles.y, angles.z, off(head));
    CHECK(HasTarget() && g_target.id == 12 && std::fabs(angles.z) < 0.001f);  // picked, but the key is not held
    HoldAim(true);
    frame(2);
    printf("%.4f degrees off after the turn\n", off(head));
    CHECK(off(head) < 0.05f);
    frame(5);
    CHECK(off(head) < 0.05f);  // stays there
    look({0, 0, 0});
    aim.smooth = 0.3f;
    SetAim(aim);
    frame();
    float start = off(head), last = start;
    bool closer = true;
    for (int i = 0; i < 12; i++) { Sleep(15); frame(); closer = closer && off(head) <= last + 0.01f; last = off(head); }
    printf("smooth: from %.2f to %.2f degrees\n", start, last);
    CHECK(closer && last < start * 0.6f && last > 0.01f);
    aim.smooth = 0;
    g_covered = true;
    SetAim(aim);
    look({0, 0, 0});
    fill();
    frame(2);
    CHECK(!HasTarget() && off({10, 60, 31}) < 0.05f);  // behind something
    aim.visible = false;
    SetAim(aim);
    frame(2);
    CHECK(HasTarget() && off(head) < 0.05f);
    aim.degrees = 5;
    SetAim(aim);
    look({0, 0, 0});
    Sleep(320);
    fill();
    frame(2);
    CHECK(!HasTarget());  // too far from the middle
    // Each kind of target has its own switch.
    {
        Aim who = aim;
        auto picks = [&](bool enemies, bool friendlies, bool animals, int relation, Kind kind) {
            who.degrees = 20; who.enemies = enemies; who.friendlies = friendlies; who.animals = animals;
            g_people.clear(); g_target = {};
            person(21, {10, 60, 31}, relation);
            g_people[21].person.kind = kind;
            SetAim(who);
            frame();
            return HasTarget();
        };
        look({0, 0, 0});
        HoldAim(false);
        for (int relation = kUnknown; relation <= kAllied; relation++) {
            bool friendly = relation == kFriendly || relation == kAllied;
            CHECK(picks(true, false, false, relation, kHuman) == (relation == kHostile));
            CHECK(picks(false, true, false, relation, kHuman) == friendly);
            CHECK(!picks(false, false, true, relation, kHuman) && !picks(false, false, false, relation, kHuman));
            CHECK(picks(false, false, true, relation, kAnimal) && !picks(true, true, false, relation, kAnimal));
            CHECK(!picks(true, true, true, relation, kVehicle));
        }
        HoldAim(true);
    }
    // Autowall: walls that a bullet gets through, by the sum that the game does for its bullets.
    {
        CHECK(g_wallsWork && g_materialOf && g_vehicleClass);
        struct Wall { float far_; int body; uint8_t part, material; };
        static std::vector<Wall> s_walls;
        static uint8_t *s_wood = New(0x100), *s_steel = New(0x100), *s_solid = New(64), *s_ground = New(64), *s_friend = New(64), *s_car = New(64);
        static void* s_kinds[2][3];
        s_kinds[0][2] = reinterpret_cast<void*>(+[](Object*) { return 1; });
        s_kinds[1][2] = reinterpret_cast<void*>(+[](Object*) { return kStopsAll; });
        for (uint8_t* body : {s_solid, s_friend, s_car}) Put(body, 0, &s_kinds[0][0]);
        Put(s_ground, 0, &s_kinds[1][0]);
        Fake buddy(21, 5), car(31, 5);
        Put(s_friend, 8, buddy.handle); Put(s_car, 8, car.handle);
        Put(s_wood, kResistance, 30); Put(s_steel, kResistance, 500);
        auto ray = g_castRay; auto bodyOf = g_bodyOf; auto material = g_materialOf; auto vehicle = g_vehicleClass; auto filter = g_makeFilter;
        static uint32_t s_mask;
        g_makeFilter = [](void* f, uint32_t what, int) { s_mask = what; return f; };
        g_dropFilter = [](void*) {};
        g_castRay = [](uint8_t*, const Vector* from, const Vector* along, Hits* hits, void*, uint8_t*, int kind) {
            CHECK((kind == kAllHits && s_mask == kBulletRays) || (kind == kCameraTest && s_mask == kCameraRays));
            hits->first = New(0x1000);
            hits->space = hits->count = uint32_t(s_walls.size());
            for (size_t i = 0; i < s_walls.size(); i++) {
                Object* h = hits->first + i * kHitSize;
                Put(h, 0, *from + Unit(*along) * s_walls[i].far_);
                Put(h, kHitBody, s_walls[i].body); Put(h, kHitPart, s_walls[i].part); Put(h, kHitMaterial, s_walls[i].material);
            }
        };
        g_bodyOf = [](uint8_t*, int id) -> uint8_t* { return id == 9 ? s_ground : id == 7 ? s_friend : id == 6 ? s_car : s_solid; };
        g_materialOf = [](uint8_t n) -> uint8_t* { return n == 1 ? s_wood : n == 2 ? s_steel : nullptr; };
        g_vehicleClass = []() -> uint8_t* { return nullptr; };
        uint8_t *gun = New(0x1000), *strategy = New(0x1000);
        Put(gun, kWeaponStrategy, strategy); Put(gun, 8, enemy.handle);
        Put(strategy, 0, base + kBulletStrategyTable); Put(strategy, kShotDamage, 100.0f); Put(strategy, kEnergyCost, 1.0f);
        uint8_t shown = At<uint8_t>(enemy.entity, kEntityShown);
        Put(enemy.entity, kEntityShown, uint8_t(0x80));
        g_people.clear();
        person(21, {10, 40, 31}, kFriendly); person(22, {10, 60, 31}, kHostile);
        Aim wall = aim;
        wall.enemies = true; wall.friendlies = false; wall.animals = false;
        auto left = [&](std::vector<Wall> walls) { s_walls = walls; return DamageLeft(player.pawn, gun, {10, 20, 31}, {10, 60, 31}, 22, wall); };
        auto near_ = [](float a, float b) { return std::fabs(a - b) < 0.001f; };
        CHECK(near_(left({}), 1));
        CHECK(near_(left({{10, 1, 0, 1}}), 0.7f));
        CHECK(near_(left({{20, 2, 0, 1}, {10, 1, 0, 1}, {10.2f, 1, 3, 1}}), 0.4f));  // in any order, and the same thing only once
        CHECK(left({{10, 1, 0, 2}}) == 0 && left({{10, 1, 0, 5}}) == 0 && left({{10, 9, 0, 1}}) == 0);  // steel, no material, the ground
        CHECK(near_(left({{39.9f, 1, 0, 2}}), 1) && near_(left({{45, 1, 0, 2}}), 1));  // at the target and behind it
        CHECK(left({{10, 7, 0, 1}}) == 0);  // never through a friend
        wall.friendlies = true;
        CHECK(near_(left({{10, 7, 0, 1}}), 0.7f));
        wall.friendlies = false;
        Put(strategy, kEnergyCost, 0.5f);
        CHECK(near_(left({{10, 1, 0, 1}}), 0.85f));
        Put(strategy, kEnergyCost, 1.0f);
        // Another part of a vehicle costs again. Here everything with counters passes for a vehicle.
        g_vehicleClass = []() -> uint8_t* { return g_game.countersClass(); };
        CHECK(near_(left({{10, 6, 0, 1}, {11, 6, 1, 1}, {11.5f, 6, 1, 1}}), 0.4f));
        Put(strategy, kShotDamage, 0.0f);
        CHECK(left({}) == 0);  // not a weapon as expected
        Put(strategy, kShotDamage, 100.0f);
        // What the crosshair shows. Looking ahead goes on behind people, and a wall in front of nobody counts too.
        auto ahead = [&](std::vector<Wall> walls) {
            s_walls = walls;
            Sleep(60);
            g_sight = {{10, 20, 31}, {0, 1, 0}, player.pawn, GetTickCount64()};
            LookAtWall();
            return CurrentWall();
        };
        g_inHands = gun; g_handsTime = GetTickCount64() + 100000;
        CHECK(ahead({{10, 1, 0, 1}}).state == kNoWall);  // not asked for
        WatchWalls(true);
        CHECK(ahead({}).state == kNoWall && ahead({{10, 7, 0, 1}}).state == kNoWall);  // nothing, or somebody in plain sight
        WallAhead w = ahead({{10, 1, 0, 1}, {60, 9, 0, 1}});  // wood, and the ground far behind
        CHECK(w.state == kGoesThrough && near_(w.damage, 70) && near_(w.part, 0.7f) && !w.person && w.walls == 1);
        w = ahead({{10, 1, 0, 1}, {12, 2, 0, 1}, {14, 3, 0, 1}, {16, 4, 0, 1}, {60, 9, 0, 1}});  // the fourth stops it
        CHECK(w.state == kGoesThrough && near_(w.damage, 10) && !w.person && w.walls == 3);
        w = ahead({{10, 1, 0, 1}, {12, 2, 0, 1}, {20, 7, 0, 1}, {60, 9, 0, 1}});  // two walls, and somebody behind them
        CHECK(w.state == kGoesThrough && near_(w.damage, 40) && w.person && w.walls == 2);
        {   // Something that is gone does not end it: a pause, and then it goes on. The aimbot is not touched.
            auto cast = g_castRay;
            g_castRay = [](uint8_t*, const Vector*, const Vector*, Hits*, void*, uint8_t*, int) { *reinterpret_cast<volatile int*>(8) = 1; };
            const LONG works = g_aimWorks; Sleep(310);
            CHECK(ahead({{10, 1, 0, 1}}).state == kNoWall && g_aimWorks == works);
            g_castRay = cast;
            CHECK(ahead({{10, 1, 0, 1}}).state == kNoWall); Sleep(1550); CHECK(ahead({{10, 1, 0, 1}}).state == kGoesThrough);
            g_handsTime = GetTickCount64() - 300; CHECK(ahead({{10, 1, 0, 1}}).state == kNoWall && !InHands());  // a weapon from before loading
            g_handsTime = GetTickCount64() + 100000;
        }
        CHECK(ahead({{10, 1, 0, 2}}).state == kIsStopped && ahead({{10, 9, 0, 1}}).state == kIsStopped);
        CHECK(ahead({{10, 1, 0, 1}, {12, 2, 0, 2}, {20, 7, 0, 1}}).state == kIsStopped);  // the second wall is steel
        WatchWalls(false);
        CHECK(CurrentWall().state == kNoWall);
        g_inHands = nullptr;
        // The same for picking a target.
        auto picks = [&](bool on, float least, std::vector<Wall> walls) {
            s_walls = walls;
            wall.wall = on; wall.left = least; wall.visible = true; wall.degrees = 20;
            g_target = {};
            g_people.clear();
            person(22, {10, 60, 31}, kHostile);
            g_inHands = gun; g_handsTime = GetTickCount64() + 100000;
            SetAim(wall);
            PickTarget(player.pawn, {10, 20, 31}, {0, 1, 0}, CurrentAim());
            return g_target.id == 22 && g_target.clear;
        };
        CHECK(!picks(false, 0.2f, {{10, 1, 0, 1}}) && picks(true, 0.2f, {{10, 1, 0, 1}}) && !picks(true, 0.8f, {{10, 1, 0, 1}}) && !picks(true, 0.2f, {{10, 1, 0, 2}}));
        Put(enemy.entity, kEntityShown, uint8_t(0));  // no gun in the hands
        CHECK(!picks(true, 0.2f, {{10, 1, 0, 1}}));
        Put(enemy.entity, kEntityShown, shown);
        g_inHands = nullptr;
        g_castRay = ray; g_bodyOf = bodyOf; g_materialOf = material; g_vehicleClass = vehicle; g_makeFilter = filter;
        SetAim(aim);
    }
    // Behind the seam where the angle around jumps from 180 to -180 degrees.
    aim.degrees = 20;
    SetAim(aim);
    g_people.clear();
    person(14, {9, -20, 28}, kHostile);
    look({0, 0, -3.1f});
    frame(2);
    CHECK(off({9, -20, 28.08f}) < 0.05f);
    // Leading and falling: the bullet, flown step by step like in the game, meets the target.
    {
        const float speed[3] = {4, 0, 0};
        Vector from = {0, 0, 0}, at = {0, 150, 0}, to = Lead(from, at, speed, {300, -9.8f, 50}), v = Unit(to) * 300, p = from;
        float t = 0, flown = 0, best = 1e9f;
        for (; t < 1; t += 0.001f) {
            if (flown > 50) v.z -= 0.0098f;
            p = p + v * 0.001f; flown += 0.3f;
            best = std::min(best, Length(p, {4 * t, 150, 0}));
        }
        printf("passes %.3f m beside a moving target\n", best);
        CHECK(best < 0.2f);
    }

    // Bullets.
    static uint8_t* list;
    list = New(0x1000);
    uint8_t *strategy = New(0x1000), *weapon = New(0x1000), *values = New(0x1000);
    Put(strategy, 0, base + kBullets[0].table); Put(strategy, kStrategyWeapon, weapon); Put(strategy, kStrategyValues, values); Put(strategy, kFlying, list);
    Put(strategy, 0xD4, -1); Put(strategy, 0xC8, 3);
    Put(weapon, 8, enemy.handle); Put(weapon, kWeaponOwner, player.handle);
    Put(values, kGravity, -9.8f); Put(weapon, kWeaponGravity, 1.0f);
    g_bullets[0] = [](uint8_t*, float, uint64_t, uint64_t) {};
    const Vector eye = {10, 20, 31};
    auto fire = [&](int pellets) {
        Put(strategy, kFlying + 0xC, uint32_t(pellets));
        for (int i = 0; i < pellets; i++) {
            Vector way = Unit({pellets > 1 ? 0.02f * (i - 1) : 0, 1, 0});
            uint8_t* b = list + i * 0x80;
            Put(b, 0, -1); Put(b, 4, eye); Put(b, 0x10, eye); Put(b, 0x1C, way * 8); Put(b, 0x28, way); Put(b, 0x34, way * 500); Put(b, 0x40, i); Put(b, 0x48, 9); Put(b, 0x54, 0.0f);
        }
        BulletUpdate<0>(strategy, 0, 1, 0);
    };
    auto got = [&](int i, int at) { return At<Vector>(list + i * 0x80, at); };
    aim.mode = kSilentAim;
    SetAim(aim);
    SetTracers(false, false, 1);
    look({0, 0, 0});
    Sleep(320);
    fill();
    frame();
    CHECK(HasTarget() && off({10, 60, 31}) < 0.05f);  // the view stays
    fire(1);
    float distance = Length(head, eye), beside = Length(eye + got(0, 0x28) * distance, head);
    printf("silent: %.3f m beside the head, step %.2f, speed %.1f\n", beside, Length({}, got(0, 0x1C)), Length({}, got(0, 0x34)));
    CHECK(beside < 0.1f && got(0, 0x28).z > Unit(head - eye).z);  // a little above, as it falls
    CHECK(std::fabs(Length({}, got(0, 0x1C)) - 8) < 0.01f && std::fabs(Length({}, got(0, 0x34)) - 500) < 0.1f && !memcmp(list + 0x10, &eye, sizeof(eye)));
    fire(3);
    CHECK(Length(eye + got(1, 0x28) * distance, head) < 0.1f && std::fabs(Length(got(0, 0x28), got(2, 0x28)) - 0.04f) < 0.001f);  // the spread is kept
    Put(weapon, kWeaponOwner, enemy.handle);
    fire(1);
    CHECK(got(0, 0x28).y == 1);  // somebody else's
    Put(weapon, kWeaponOwner, player.handle);
    aim.mode = kSnapAim;
    SetAim(aim);
    fire(1);
    CHECK(got(0, 0x28).y == 1);
    aim.mode = kNoAim;
    aim.magic = true;
    aim.visible = true;  // which magic bullets do not need
    SetAim(aim);
    SetTracers(true, false, 1);
    g_flights.clear();
    frame();
    fire(1);
    CHECK(std::fabs(Length(got(0, 0x10), head) - 0.35f) < 0.001f && Dot(Unit(head - got(0, 0x10)), got(0, 0x28)) > 0.9999f && At<float>(list, 0x54) > 0.01f);
    CHECK(g_flights.size() == 1 && g_flights[0].shot.points[0][1] == 20);  // the line still starts at the player
    Vector before = got(0, 0x10);
    BulletUpdate<0>(strategy, 0, 1, 0);
    CHECK(Length(before, got(0, 0x10)) == 0 && g_flights.size() == 1);  // only once
    SetAim({});
    fire(1);
    CHECK(got(0, 0x28).y == 1 && Length(got(0, 0x10), eye) == 0);

    // Bullets that arrive at once, moved like in the game's phase 1.
    {
        static bool s_ray, s_falls; static float s_step;
        UpdateFn plain = g_bullets[0];
        g_bullets[0] = [](uint8_t*, float seconds, uint64_t phase, uint64_t) {
            if (phase != 1) return;
            float t = std::min(At<float>(list, kBulletLife) - At<float>(list, kBulletAge), seconds);
            Vector v = At<Vector>(list, kBulletVelocity), step = s_falls ? v * t : At<Vector>(list, kBulletStep);  // the step stays until it falls
            s_step = Length(step, {});
            Put(list, 0, s_ray ? 3 : -1);
            if (s_ray) { Put(list, 0x1C, step); Put(list, kBulletAge, At<float>(list, kBulletAge) + t); }
        };
        auto shot = [&](bool ray) {
            s_ray = ray;
            Put(strategy, kFlying + 0xC, 1u);
            Put(list, 0, -1); Put(list, 0x10, eye); Put(list, 0x1C, Vector{0, 5, 0}); Put(list, 0x28, Vector{0, 1, 0}); Put(list, kBulletVelocity, Vector{0, 500, 0});
            Put(list, 0x40, 0); Put(list, kBulletAge, 0.0f); Put(list, kBulletLife, 0.8f); Put(list, kBulletFlown, 0.0f);
            BulletUpdate<0>(strategy, 0.01f, 1, 0);
        };
        auto same = [&] { return Length(got(0, kBulletVelocity), {0, 500, 0}) < 0.01f; };
        Put(values, kFliesSlowly, uint8_t(1));
        shot(true); CHECK(std::fabs(s_step - 5) < 0.01f);  // off
        SetHitscan(true);
        s_falls = true; shot(true); CHECK(std::fabs(s_step - 400) < 0.1f && same()); s_falls = false;
        shot(true); CHECK(std::fabs(s_step - 400) < 0.1f && same() && std::fabs(got(0, kBulletStep).y - 400) < 0.1f && At<float>(list, kBulletLife) <= At<float>(list, kBulletAge));
        shot(false); CHECK(same() && got(0, kBulletStep).y == 5 && At<float>(list, kBulletLife) == 0.8f && At<float>(list, kBulletAge) == 0);  // no ray, so again next time
        Put(weapon, kWeaponOwner, enemy.handle); shot(true); CHECK(std::fabs(s_step - 5) < 0.01f); Put(weapon, kWeaponOwner, player.handle);
        Put(values, kFliesSlowly, uint8_t(0)); shot(true); CHECK(std::fabs(s_step - 5) < 0.01f); Put(values, kFliesSlowly, uint8_t(1));
        Aim a; a.mode = kSilentAim; a.degrees = 20; a.visible = false; SetAim(a); look({0, 0, 0}); fill(); frame();
        shot(true); CHECK(HasTarget() && Length(Unit(got(0, kBulletVelocity)), Unit(head - eye)) < 0.0001f && s_step > 399);  // straight at the target
        SetHitscan(false); SetAim({}); Put(values, kFliesSlowly, uint8_t(0));
        g_bullets[0] = plain;
        CHECK(HitscanWorks() && AimWorks());
    }

    // Bullets on another way, with both phases of the game's update rebuilt and a wall at y = 60.
    {
        static uint8_t *hits, *wall; static bool s_wall, s_noRay; static float s_cost; static int s_struck;
        hits = New(0x40); wall = New(0x200); s_wall = s_noRay = false;
        Put(hits, 0, wall);
        UpdateFn plain = g_bullets[0];
        auto realResult = g_rayResult;
        auto realBody = g_bodyOf;
        g_rayResult = [](uint8_t*, int id) -> uint8_t* { return id == 3 ? hits : nullptr; };
        auto realMaterial = g_materialOf; g_materialOf = [](uint8_t) -> Object* { return nullptr; };
        g_bodyOf = [](uint8_t*, int) -> uint8_t* { return nullptr; };
        g_bullets[0] = [](uint8_t* strategy, float seconds, uint64_t phase, uint64_t) {
            if (!(At<uint32_t>(strategy, kFlying + 0xC) & 0x7fffffff)) return;
            uint8_t* values = At<uint8_t*>(strategy, kStrategyValues);
            bool slow = At<uint8_t>(values, kFliesSlowly) != 0;
            if (phase == 1) {
                Put(list, 0, s_noRay ? -1 : 3);
                if (s_noRay) return;
                float t = std::min(At<float>(list, kBulletLife) - At<float>(list, kBulletAge), seconds);
                if (slow && At<float>(list, kBulletFlown) >= At<float>(values, kFallsFrom)) {
                    Vector v = At<Vector>(list, kBulletVelocity);
                    Put(list, kBulletStep, v * t);
                    v.z += At<float>(values, kGravity) * t;
                    Put(list, kBulletVelocity, v);
                }
                Put(list, kBulletAge, At<float>(list, kBulletAge) + t);
                Vector at = At<Vector>(list, 0x10), step = At<Vector>(list, kBulletStep);
                Put(hits, 0xC, 0u);
                if (s_wall && at.y < 60 && at.y + step.y >= 60) {
                    Put(hits, 0xC, 2u);  // the nearer one is the second
                    Put(wall, 0, at + step * 1.5f); Put(wall, kHitNormal, Vector{1, 0, 0}); Put(wall, kHitBody, -1);
                    Put(wall, kHitSize, at + step * ((60 - at.y) / step.y)); Put(wall, kHitSize + kHitNormal, Vector{0, -1, 0}); Put(wall, kHitSize + kHitBody, -1);
                }
                return;
            }
            if (At<int>(list, 0) == -1) return;
            float energy = At<float>(list, kBulletEnergy);
            uint32_t count = At<uint32_t>(hits, 0xC);
            for (uint32_t i = 0; i < count && energy > 0; i++) { energy -= s_cost * At<float>(strategy, kEnergyCost); s_struck++; }
            Put(list, kBulletEnergy, energy);
            if (At<float>(list, kBulletLife) > At<float>(list, kBulletAge) && energy > 0) {
                Vector step = At<Vector>(list, kBulletStep);
                Put(list, 0x10, At<Vector>(list, 0x10) + step);
                Put(list, kBulletFlown, At<float>(list, kBulletFlown) + Length(step, {}));
            } else Put(strategy, kFlying + 0xC, 0u);
        };
        uint32_t mark = 1000;
        std::vector<Vector> way;
        auto fly = [&](const Ballistics& b, float time, bool slow = true, float life = 0.8f) {
            SetBallistics(b);
            s_struck = 0;
            Put(values, kFliesSlowly, uint8_t(slow)); Put(strategy, kEnergyCost, 1.0f);
            Put(strategy, kFlying + 0xC, 1u); Put(list, 0, -1); Put(list, 0x10, eye); Put(list, 0x28, Vector{0, 1, 0});
            Put(list, 0x1C, slow ? Vector{0, 5, 0} : Vector{0, 240, 0}); Put(list, kBulletVelocity, slow ? Vector{0, 500, 0} : Vector{});
            Put(list, 0x40, 0); Put(list, 0x48, mark++); Put(list, kBulletAge, 0.0f); Put(list, kBulletLife, slow ? life : 0.0f); Put(list, kBulletFlown, 0.0f); Put(list, kBulletEnergy, 100.0f);
            way = {eye};
            for (float t = 0; t < time - 0.005f && At<uint32_t>(strategy, kFlying + 0xC); t += 0.01f) {
                BulletUpdate<0>(strategy, 0.01f, 1, 0);
                BulletUpdate<0>(strategy, 0.01f, 2, 0);
                way.push_back(got(0, 0x10));
            }
            return way.back();
        };
        auto lives = [&] { return At<uint32_t>(strategy, kFlying + 0xC) == 1; };
        auto close = [&](Vector a, Vector b, float most) { if (Length(a, b) <= most) return true; printf("%.2f %.2f %.2f instead of %.2f %.2f %.2f\n", a.x, a.y, a.z, b.x, b.y, b.z); return false; };
        const Ballistics none;
        Ballistics b; b.bullets = true;
        CHECK(close(fly(none, 0.5f), {10, 270, 31 - 0.5f * 9.8f * 0.25f}, 0.1f));  // as the game does it
        CHECK(close(fly(b, 0.5f), {10, 270, 31 - 0.5f * 9.8f * 0.25f}, 0.1f));     // nothing chosen
        b.speed = 0.1f; CHECK(close(fly(b, 0.5f), {10, 45, 31 - 1.225f}, 0.02f) && lives());
        fly(b, 7.9f); CHECK(lives()); fly(b, 8.2f); CHECK(!lives());               // the same range
        b.range = 0.5f; fly(b, 4.2f); CHECK(!lives()); b.range = 1;
        s_noRay = true; fly(b, 0.2f); CHECK(At<float>(list, kBulletAge) == 0 && std::fabs(Length(got(0, kBulletVelocity), {}) - 50) < 0.01f); s_noRay = false;
        BulletUpdate<0>(strategy, 0.01f, 1, 0); BulletUpdate<0>(strategy, 0.01f, 2, 0); CHECK(std::fabs(got(0, 0x10).y - 20.5f) < 0.001f);
        b.gravity = -2; CHECK(close(fly(b, 0.5f), {10, 45, 31 + 2.45f}, 0.02f));
        b.gravity = 1; b.falls = kFallsLater; b.straight = 15; CHECK(close(fly(b, 0.5f), {10, 45, 31 - 0.5f * 9.8f * 0.04f}, 0.06f));
        Put(weapon, kWeaponFallsFrom, 1.0f); Put(values, kFallsFrom, 1000.0f); CHECK(close(fly(none, 0.1f), {10, 70, 31}, 0.01f));
        b.falls = kFallsAtOnce; CHECK(close(fly(b, 0.5f), {10, 45, 31 - 1.225f}, 0.02f)); b.falls = kFallsAsUsual; CHECK(close(fly(b, 0.5f), {10, 45, 31}, 0.01f));
        Put(values, kFallsFrom, 0.0f);
        // A gun whose bullets arrive at once: 240 m at 300 m/s take 0.8 s.
        b.speed = 1; b.gravity = 0; CHECK(close(fly(b, 0.5f, false), {10, 170, 31}, 0.05f) && lives()); fly(b, 0.9f, false); CHECK(!lives());
        CHECK(!Ballistics().On() && close(fly(none, 0.01f, false), eye, 0.01f) && !lives());
        // Patterns stay around the middle and are as wide as chosen.
        b.speed = 0.2f; b.size = 2; b.length = 10;
        for (int path : {int(kSpiralWay), int(kWaveWay), int(kZigzagWay), int(kDrunkWay)}) {
            b.path = path; fly(b, 1);
            float right = 0, up = 0, middle = 0;
            for (Vector v : way) { right = std::max(right, std::fabs(v.x - 10)); up = std::max(up, std::fabs(v.z - 31)); middle += (v.x - 10) / way.size(); }
            printf("path %d: %.2f m to the side, %.2f m up, middle %.2f, %.1f m far\n", path, right, up, middle, way.back().y - 20);
            CHECK(right > 1 && right < 2.3f && std::fabs(middle) < 0.5f && std::fabs(way.back().y - 120) < 0.1f && (path == kSpiralWay || path == kDrunkWay ? up > 0.8f && up < 2.3f : up < 0.01f));
        }
        // Homing, guided, boomerang.
        auto nearest = [&](Vector to) { float best = 1e9f; for (Vector v : way) best = std::min(best, Length(v, to)); return best; };
        g_people.clear(); person(12, {14, 60, 33}, kHostile); person(11, {9, 60, 31}, kFriendly);
        look({0, 0, 0}); frame();
        b.path = kHomingWay; b.speed = 0.1f; b.radius = 10; fly(b, 1); CHECK(nearest({14, 60, 33.08f}) < 0.5f);
        look({0, 0, 0.4f}); frame(); Vector to = At<Vector>(g_render, kForward);
        b.path = kGuidedWay; fly(b, 1); CHECK(Length(Unit(way.back() - eye), to) < 0.05f);
        // Straight to the point under the crosshair, however near it is, and also from another place than the eye.
        auto realRay = g_castRay;
        static Vector s_spot; static uint32_t s_mask;
        auto realFilter = g_makeFilter;
        g_makeFilter = [](void*, uint32_t mask, int) -> void* { s_mask = mask; return nullptr; };
        g_castRay = [](uint8_t*, const Vector* from, const Vector* along, Hits* h, void*, uint8_t*, int) {
            if (s_mask != kBulletRays) return;
            h->first = New(0x60); Put(h->first, 0, s_spot = *from + *along * (15.0f / Length(*along, {}))); h->space = h->count = 1;
        };
        g_people.clear(); look({0.2f, 0, 0.5f}); frame(); b.radius = 60; fly(b, 0.6f);
        CHECK(nearest(s_spot) < 0.3f); printf("guided: %.2f m from the point\n", nearest(s_spot));
        // Somebody beside the line, and with magic bullet on. The wall is behind.
        g_castRay = realRay; g_makeFilter = realFilter;
        look({0, 0, 0}); person(12, {10.3f, 50, 31}, kNeutral); Aim magic; magic.magic = true; magic.animals = true; SetAim(magic); frame(); fly(b, 1);
        printf("guided: %.2f m from somebody\n", nearest({10.3f, 50, 31.08f})); CHECK(nearest({10.3f, 50, 31.08f}) < 0.3f && Length(way[1], eye) < 1);
        SetAim({}); g_people.clear(); frame();
        b.radius = 10; b.path = kBoomerangWay; b.back = 20; b.speed = 0.1f; fly(b, 2.5f); printf("the boomerang flew for %d updates\n", int(way.size()));
        CHECK(!lives() && Length(way[way.size() - 2], At<Vector>(g_render, kEye)) < 2.5f && nearest({10, 40, 31}) < 0.5f);
        // Bounces: from a wall that would have stopped it. What only slows it costs it as much as usual.
        b = {}; b.bullets = true; b.bounces = 1; b.gravity = 0; b.speed = 0.5f; s_wall = true; s_cost = kMostCost;
        CHECK(close(fly(b, 0.3f), {10, 60 - 35, 31}, 2.6f) && lives() && s_struck == 1 && std::fabs(At<float>(list, kBulletEnergy) - 100) < 0.01f && At<float>(strategy, kEnergyCost) == 1);
        b.bounces = 0; fly(b, 0.3f); CHECK(!lives());
        b.bounces = 1; s_cost = 30; fly(b, 0.3f); CHECK(lives() && way.back().y > 90 && std::fabs(At<float>(list, kBulletEnergy) - 70) < 0.1f);
        s_cost = kMostCost; b.bounces = 0; b.through = true; CHECK(fly(b, 0.3f).y > 90 && lives() && s_struck == 2 && At<float>(strategy, kEnergyCost) == 1);
        // Somebody else's are only slower, and the switch for bullets that arrive at once comes first.
        s_wall = false; b.others = 0.5f; b.speed = 3; Put(weapon, kWeaponOwner, enemy.handle); CHECK(std::fabs(fly(b, 0.2f).y - 70) < 0.05f);
        Put(weapon, kWeaponOwner, player.handle); SetHitscan(true); fly(b, 0.02f); CHECK(Length(got(0, kBulletVelocity), {}) > 499 && !lives()); SetHitscan(false);
        // The aimbot knows the new way.
        Aim a; a.mode = kSilentAim; a.degrees = 60; a.visible = false; SetAim(a); look({0, 0, 0}); g_people.clear(); g_target = {}; person(12, {4, 60, 36}, kHostile); frame();
        b = {}; b.bullets = true; b.speed = 0.1f; b.gravity = 2; fly(b, 1); CHECK(nearest(head) < 0.4f);
        fly(b, 2, false); CHECK(nearest(head) < 0.4f);
        SetAim({}); SetBallistics({}); g_people.clear();
        CHECK(g_bendWorks && BallisticsWork());
        // Something that is not a list only ends this.
        b.bounces = 2; s_wall = true; Put(hits, 0, uint64_t(0x1234)); fly(b, 1); CHECK(!g_tracersWork && !BallisticsWork() && At<float>(strategy, kEnergyCost) == 1 && g_state == LONG(State::kRunning)); g_bendWorks = 1; g_tracersWork = 1; g_aimWorks = 1;
        SetBallistics({}); Put(values, kFliesSlowly, uint8_t(0)); Put(strategy, kEnergyCost, 0.0f);
        g_bullets[0] = plain; g_rayResult = realResult; g_bodyOf = realBody; g_materialOf = realMaterial;
    }

    // Arrows and rockets. The game's own code for angles, and a made-up body.
    {
        CHECK(g_steerReady && g_flyerHooked[0] && g_flyerHooked[1] && g_flyerHooked[2] && g_flyerHooked[3]);
        uint8_t *body = New(0x200), *entity = New(0x200), *handle = New(64), *flyer = New(0x1000);
        void** methods = reinterpret_cast<void**>(New(0x400));
        methods[kGetVelocityIndex] = reinterpret_cast<void*>(+[](uint8_t*, Vector* out) { *out = g_flies; return out; });
        methods[kSetVelocityIndex] = reinterpret_cast<void*>(+[](uint8_t*, const Vector* v) { g_flies = *v; });
        g_rigid = New(0x200); Put(g_rigid, 0, methods); Put(g_rigid, kRigidBody, body);
        g_rigidOf = [](uint8_t*) { return g_rigid; };
        g_place = [](uint8_t* e, const Vector* v, int) { g_placed = *v; Put(e, 0x60, *v); };
        g_turn = [](uint8_t*, const Vector* angles) { g_placed = *angles; };
        g_faceArrow = [](uint8_t*) { g_faced++; };
        for (UpdateFn& f : g_flyers) f = [](uint8_t*, float, uint64_t, uint64_t) {};
        Put(handle, 0x10, entity); Put(flyer, 8, handle);
        uint64_t next = 700;
        uint8_t* values = New(0x200);
        auto shoot = [&](FlyerKind kind, float speed, float gravity) {
            memset(flyer + 0x10, 0, 0xff0);
            Put(handle, 0, next++); Put(entity, 0x60, eye); Put(body, kBodyGravity, gravity);
            g_flies = {0, speed, 0};
            uint64_t me = At<uint64_t>(player.handle, 0);
            if (kind == kArrow) { Put(flyer, kArrowFlags, uint8_t(1)); Put(flyer, kArrowState, 2); Put(flyer, kArrowOwner, me); Put(flyer, kArrowValues, values); }
            else { Put(flyer, kFlyerFlags, uint8_t(1)); Put(flyer, kSimpleOwner, me); }
            if (kind == kRocket) { Put(flyer, kRocketState, 1); Put(flyer, kRocketOwner, player.handle); }
        };
        auto update = [&](FlyerKind kind) { (kind == kArrow ? FlyerUpdate<2> : kind == kRocket ? FlyerUpdate<3> : FlyerUpdate<0>)(flyer, 0.01f, 1, 0); };
        // How near it comes to somebody who is at a place and moves.
        auto nearest = [&](Vector at, float gravity, float speed) {
            float best = 1e9f;
            for (float t = 0; t < 6; t += 0.002f) best = std::min(best, Length(eye + g_flies * t + Vector{0, 0, 0.5f * gravity * t * t}, at + Vector{speed * t, 0, 0}));
            return best;
        };
        Aim a; a.mode = kSilentAim; a.degrees = 60; a.visible = false; SetAim(a);
        look({0, 0, 0}); g_people.clear(); g_target = {}; person(12, {4, 60, 36}, kHostile, 3); frame();
        CHECK(HasTarget());
        for (FlyerKind kind : {kArrow, kSimple}) {
            for (float speed : {45.0f, 90.0f}) {
                shoot(kind, speed, -9.8f); g_faced = 0; update(kind);
                float near_ = nearest(head, -9.8f, 3);
                printf("projectile %d at %.0f m/s passes %.3f m beside\n", int(kind), speed, near_);
                CHECK(near_ < 0.25f && std::fabs(Length(g_flies, {}) - speed) < 0.01f && g_faced == (kind == kArrow));
                Vector v = g_flies = {0, speed, 0}; update(kind); CHECK(Length(v, g_flies) == 0);  // only once
            }
        }
        // First straight ahead, then falling, after a distance or a time.
        for (bool byDistance : {true, false}) {
            shoot(kArrow, 100, 0); Put(flyer, kArrowState, 1);
            Put(values, kArrowByDistance, uint8_t(byDistance)); Put(flyer, kArrowStraight, 12.0f); Put(values, kArrowTime, 0.24f); Put(flyer, kArrowDrawn, 0.5f); Put(values, kArrowFalls, -20.0f);
            update(kArrow);
            float best = 1e9f;
            Vector p = eye, v = g_flies;
            for (float t = 0; t < 2; t += 0.0005f) {
                if (byDistance ? Length(p, eye) > 12 : t > 0.12f) v.z -= 20 * 0.0005f;
                p = p + v * 0.0005f;
                best = std::min(best, Length(p, head + Vector{3 * t, 0, 0}));
            }
            printf("an arrow of two parts passes %.3f m beside\n", best);
            CHECK(best < 0.15f);
        }
        shoot(kSimple, 45, -1); Put(body, kBodyGravity - 8, Vector{-1, -1, -1}); Put(At<uint8_t*>(base, kPhysicsWorld), kWorldGravity + 8, -9.8f); update(kSimple);
        CHECK(nearest(head, -9.8f, 3) < 0.25f); Put(body, kBodyGravity - 8, Vector{0, 0, 0});
        // Tracers.
        {
            std::vector<Shot> shots;
            SetTracers(true, false, 0.3f); g_flights.clear(); CHECK(g_flyerHooked[2]);
            shoot(kArrow, 45, 0); update(kArrow); CHECK(g_flights.size() == 1);
            Put(flyer, kArrowAge, 1.0f); Put(entity, 0x60, eye + Vector{0, 10, 0}); update(kArrow); Put(entity, 0x60, eye + Vector{0, 20, -1}); update(kArrow);
            Shots(shots); CHECK(shots.size() == 1 && shots[0].count == 3 && shots[0].mine && shots[0].ended == 0);
            Put(flyer, kArrowFlags, uint8_t(1 | kArrowSticks)); update(kArrow); update(kArrow);
            Shots(shots); CHECK(shots.size() == 1 && shots[0].ended > 0 && g_flights.size() == 1);
            Sleep(400); Shots(shots); CHECK(shots.empty());
            shoot(kArrow, 45, 0); Put(flyer, kArrowOwner, uint64_t(2)); update(kArrow); CHECK(g_flights.empty());  // somebody else's
            SetTracers(false, true, 0.3f); shoot(kRocket, 45, 0); Put(flyer, kRocketOwner, enemy.handle); update(kRocket); CHECK(g_flights.size() == 1 && !g_flights[0].shot.mine);
            SetTracers(false, false, 1); g_flights.clear(); CHECK(g_traceFlyersWork);
            person(12, {4, 60, 36}, kHostile, 3); frame();
        }
        shoot(kArrow, 45, -9.8f); Put(flyer, kArrowOwner, uint64_t(2)); update(kArrow); CHECK(g_flies.y == 45);        // somebody else's
        shoot(kArrow, 45, -9.8f); Put(flyer, kArrowAge, 2.0f); update(kArrow); CHECK(g_flies.y == 45);                 // shot before
        shoot(kArrow, 45, -9.8f); Put(flyer, kArrowFlags, uint8_t(0)); update(kArrow); CHECK(g_flies.y == 45);         // still on the bow
        Put(flyer, kArrowFlags, uint8_t(1)); update(kArrow); CHECK(g_flies.y != 45);
        shoot(kArrow, 10, -9.8f); update(kArrow); CHECK(Length(Unit(g_flies), Unit(head - eye)) < 0.2f);               // out of reach
        // A rocket is turned again and again, and not any more once it has gone by.
        shoot(kRocket, 40, 0); update(kRocket); CHECK(nearest(head, 0, 3) < 0.1f && std::fabs(Length(g_flies, {}) - 40) < 0.01f);
        g_flies = {0, 80, 0}; Put(flyer, kRocketState, 3); update(kRocket); CHECK(nearest(head, 0, 3) < 0.1f);
        Put(entity, 0x60, Vector{4, 80, 36}); g_flies = {0, 80, 0}; update(kRocket); CHECK(g_flies.y == 80);
        Put(entity, 0x60, eye); update(kRocket); CHECK(g_flies.y == 80);
        // Snap only corrects a little, and needs the key.
        a.mode = kSnapAim; SetAim(a); HoldAim(false); look({0, 0, 0}); frame();
        shoot(kArrow, 90, -9.8f); g_flies = Unit(head - eye) * 90; Vector v = g_flies; update(kArrow); CHECK(Length(v, g_flies) == 0);
        HoldAim(true); shoot(kArrow, 90, -9.8f); g_flies = v; update(kArrow); CHECK(nearest(head, -9.8f, 3) < 0.25f);
        shoot(kArrow, 90, -9.8f); g_flies = {90, 0, 0}; update(kArrow); CHECK(g_flies.x == 90);
        HoldAim(false);
        a.mode = kNoAim; a.magic = true; SetAim(a); frame();
        shoot(kArrow, 45, -9.8f); update(kArrow);
        CHECK(std::fabs(Length(At<Vector>(entity, 0x60), head) - 1) < 0.01f && Dot(Unit(g_flies), Unit(head - eye)) > 0.999f);
        SetAim({}); shoot(kArrow, 45, -9.8f); update(kArrow); CHECK(g_flies.y == 45);
        // Changed ways. The body moves by its velocity and its own gravity between the updates.
        {
            auto fly = [&](const Ballistics& b, FlyerKind kind, float time) {
                SetBallistics(b);
                int age = kind == kArrow ? kArrowAge : kind == kRocket ? kRocketAge : kSimpleAge;
                static int s_age; s_age = age;
                for (UpdateFn& f : g_flyers) f = [](uint8_t* self, float seconds, uint64_t, uint64_t) { Put(self, s_age, At<float>(self, s_age) + seconds); };
                for (float t = 0; t < time - 0.005f; t += 0.01f) {
                    update(kind);
                    Put(entity, 0x60, At<Vector>(entity, 0x60) + g_flies * 0.01f);
                    g_flies.z += At<float>(body, kBodyGravity) * 0.01f;
                }
                return At<Vector>(entity, 0x60);
            };
            Ballistics b; b.arrows = true; b.speed = 2;
            shoot(kArrow, 45, -9.8f); CHECK(Length(fly(b, kArrow, 0.5f), eye + Vector{0, 45, -1.225f}) < 0.1f && At<float>(body, kBodyGravity) == 0);
            g_flies = {0, -5, 0}; update(kArrow); CHECK(std::fabs(At<float>(body, kBodyGravity) + 9.8f) < 0.01f && g_flies.y == -5); update(kArrow); CHECK(g_flies.y == -5);  // it has hit something
            shoot(kRocket, 40, 0); CHECK(Length(fly(b, kRocket, 0.5f), eye + Vector{0, 40, 0}) < 0.1f);
            b.speed = 1; b.gravity = 2; shoot(kRocket, 40, 0); Vector low = fly(b, kRocket, 0.5f); CHECK(low.z < eye.z - 1 && low.z > eye.z - 1.4f);
            b.gravity = 0; b.path = kSpiralWay; b.length = 10; shoot(kSimple, 45, -9.8f); Vector end = fly(b, kSimple, 0.5f); CHECK(std::fabs(end.y - eye.y - 22.5f) < 0.1f && Length(end, {eye.x, end.y, eye.z}) < 1.2f);
            b.path = kStraightWay; b.speed = 0.5f; b.arrows = false; b.others = 0.5f;
            shoot(kArrow, 45, 0); Put(flyer, kArrowOwner, uint64_t(2)); CHECK(Length(fly(b, kArrow, 0.5f), eye + Vector{0, 11.25f, 0}) < 0.1f);
            shoot(kArrow, 45, 0); CHECK(Length(fly(b, kArrow, 0.5f), eye + Vector{0, 22.5f, 0}) < 0.1f);  // the player's own as usual
            // The aimbot with a changed arrow and rocket.
            a.mode = kSilentAim; a.magic = false; SetAim(a); b.arrows = true; b.speed = 0.7f; b.gravity = 1.5f;
            g_people.clear(); g_target = {}; person(12, {4, 60, 36}, kHostile); look({0, 0, 0}); frame();
            for (FlyerKind kind : {kArrow, kRocket}) {
                shoot(kind, 60, kind == kArrow ? -9.8f : 0); Vector at = eye; float best = 1e9f;
                for (int i = 0; i < 150; i++) { person(12, {4, 60, 36}, kHostile); at = fly(b, kind, 0.01f); best = std::min(best, Length(at, head)); }
                printf("a changed projectile of kind %d passes %.2f m beside\n", int(kind), best); CHECK(best < 0.7f);
            }
            // Guided to somebody who walks past, with the aimbot on, at a high speed that the game does not allow in full.
            b = {}; b.arrows = true; b.path = kGuidedWay; b.speed = 5; b.radius = 60;
            shoot(kArrow, 70, -10); Vector at = eye; float best = 1e9f;
            for (int i = 0; i < 60; i++) {
                Vector there = {8 + 0.03f * i, 60, 33};
                person(12, there, kNeutral, 3); Vector to = Unit(there - eye); look({std::asin(to.z), 0, std::atan2(-to.x, to.y)}); frame();
                Vector last = at;
                at = fly(b, kArrow, 0.01f);
                float speed = Length(g_flies, {}); if (speed > 200) g_flies = g_flies * (200 / speed);
                Vector step = at - last; float part = std::min(std::max(Dot(there - last, step) / std::max(Dot(step, step), 1e-6f), 0.0f), 1.0f);
                best = std::min(best, Length(last + step * part, there));
            }
            printf("guided: an arrow passes %.2f m beside somebody who walks\n", best); CHECK(best < 0.3f);
            SetAim({}); SetBallistics({}); g_courses.clear();
            for (UpdateFn& f : g_flyers) f = [](uint8_t*, float, uint64_t, uint64_t) {};
            CHECK(g_bendWorks);
        }
        CHECK(g_steerWorks);
        a.mode = kSilentAim; a.magic = false; SetAim(a);
        g_rigidOf = [](uint8_t*) { return reinterpret_cast<uint8_t*>(0x1234); };
        shoot(kArrow, 45, -9.8f); update(kArrow); CHECK(!g_steerWorks && AimWorks());  // ends alone
        SetAim({}); g_people.clear();
    }

    // In a sprint a shot goes to the target, and without one to where the player looks.
    {
        uint8_t *state = New(0x1000), *realState = At<uint8_t*>(player.pawn, kPawnState);
        Put(player.pawn, kPawnState, state); Put(state, kSprints, uint8_t(0x80));
        auto beside = [&] { return Length(eye + got(0, 0x28) * distance, head); };
        look({0.1f, 0, 0.3f}); fill(); frame(2);
        Vector forward = At<Vector>(g_render, kForward);
        fire(1); CHECK(got(0, 0x28).y == 1);  // the switch is off
        SetMoves(false, true, false); frame();
        fire(1); CHECK(Length(got(0, 0x28), forward) < 0.001f && Length(got(0, 0x10), eye) == 0);  // no aimbot
        Aim a; a.mode = kSilentAim; a.degrees = 60; SetAim(a); g_covered = false; g_target = {};
        look({0, 0, 0}); fill(); frame();
        CHECK(HasTarget()); fire(1); CHECK(beside() < 0.1f);
        fire(3); CHECK(Length(eye + got(1, 0x28) * distance, head) < 0.1f);
        g_covered = true; Sleep(320); fill(); frame(); CHECK(!HasTarget());
        look({0.1f, 0, 0.3f}); frame(); forward = At<Vector>(g_render, kForward);
        fire(1); CHECK(Length(got(0, 0x28), forward) < 0.001f);  // nobody to be seen
        Put(state, kSprints, uint8_t(0)); fire(1); CHECK(got(0, 0x28).y == 1);  // not in a sprint: the game's own way
        SetMoves(false, false, false);

        // Autoshoot.
        static int s_wishes; static uint8_t* s_held;
        WishFn wish = g_wish; auto held = g_heldWeapon;
        CHECK(reinterpret_cast<uint8_t*>(wish) == base + kWish.at);
        g_wish = [](uint8_t*, int wish, float) { s_wishes += wish == kWishToShoot; };
        g_heldWeapon = [](uint8_t** handle, int) { InterlockedDecrement(reinterpret_cast<volatile LONG*>(*handle + 8)); return s_held; };
        s_held = weapon;
        uint8_t *place = New(64), *body = New(0x200);
        Put(weapon, 8, place); Put(place, 0x10, body); Put(body, kEntityShown, uint8_t(0x80)); Put(weapon, kWeaponStrategy, strategy);
        auto shoots = [&] { s_wishes = 0; fill(); frame(3); NoteHands(player.pawn); Autoshoot(player.pawn); return s_wishes == 1; };
        g_covered = false; look({0, 0, 0});
        AllowShooting(true); CHECK(!shoots());  // off
        a.shoot = true; SetAim(a); CHECK(shoots());
        AllowShooting(false); CHECK(!shoots()); AllowShooting(true);
        Put(state, kTrigger, uint8_t(1)); CHECK(!shoots()); Put(state, kTrigger, uint8_t(0));
        Put(body, kEntityShown, uint8_t(0)); CHECK(!shoots()); Put(body, kEntityShown, uint8_t(0x80));
        Put(strategy, 0, base + 0x443ec98); CHECK(!shoots()); Put(strategy, 0, base + kBulletStrategyTable);  // a bat
        s_held = nullptr; CHECK(!shoots()); s_held = weapon;
        a.visible = false; SetAim(a); g_covered = true; CHECK(!shoots() && HasTarget());  // a target, but behind cover
        a.magic = true; SetAim(a); CHECK(shoots()); a.magic = false; g_covered = false;
        a.enemies = false; SetAim(a); Sleep(320); CHECK(!shoots()); a.enemies = true;
        a.mode = kSnapAim; SetAim(a); HoldAim(false); look({0, 0, 0}); CHECK(!shoots());
        HoldAim(true); CHECK(shoots());                            // turned to it
        a.smooth = 2; SetAim(a); look({0, 0, 0}); CHECK(!shoots());  // still on the way
        g_wish = wish; g_heldWeapon = held; g_covered = true;
        AllowShooting(false); SetAim({});
        Put(weapon, 8, enemy.handle);
        Put(player.pawn, kPawnState, realState);
    }
    // Broken objects only end the aim assistance.
    aim.mode = kSnapAim;
    SetAim(aim);
    g_lookOf = [](uint8_t*) { return reinterpret_cast<uint8_t*>(0x1234); };
    fill();
    frame();
    CHECK(!g_aimWorks && AimWorks() && g_viewWorks && g_tracersWork && g_state == LONG(State::kRunning));  // once is only a pause
    ResumeAim(); CHECK(!g_aimWorks);
    for (int i = 2; i <= kAimFailures; i++) {
        g_aimFailed -= kAimPause + 1; ResumeAim(); CHECK(g_aimWorks && AimWorks());
        AimFailed("the test");
    }
    g_aimFailed -= kAimPause + 1; ResumeAim(); CHECK(!g_aimWorks && !AimWorks());  // too often
    g_aimFailures = 0;
    SetAim({});
    HoldAim(false);
    g_people.clear();
    Put(base, kPhysicsWorld, real);
}

// The head goes up and down. The entries go through the game's own code for a pose: its search for the bones,
// its list, and the step that turns bones with it.
static void TestPitch(uint8_t* base, Fake& player, uint8_t* state, uint8_t* camera, const View& view) {
    InterlockedExchange(&g_pitchWorks, 1);
    CHECK(g_addShift == reinterpret_cast<AddShiftFn>(base + kAddShift.at));
    // A chain, each bone 0.2 m above the one before: hips, spine 1 to 3, neck, head, camera. Then a leg on the hips.
    const int chain[] = {kHips, kSpine, kSpine1, kSpine2, kNeck, kHead};
    constexpr int kCount = 8;
    uint32_t names[kCount];
    for (int i = 0; i < 6; i++) names[i] = kBones[chain[i]];
    names[6] = 0xCAFE; names[7] = kBones[kLeftUpLeg];
    uint8_t *bones = New(0x400), *local = New(0x400), *model = New(0x400), *flags = New(64), *rig = New(64), *rigBones = New(0x400), *map = New(64);
    const int parents[] = {-1, 0, 1, 2, 3, 4, 5, 0}, behind[] = {7, 5, 4, 3, 2, 1, 0, 0};
    for (int i = 0; i < kCount; i++) {
        Put(bones, i * 0x30 + 0x24, int16_t(parents[i])); Put(bones, i * 0x30 + 0x28, uint16_t(behind[i]));
        int r = kCount - 1 - i;  // the rig has them in another order
        Put(rigBones, r * 0x30 + 0x28, names[i]); Put(map, r * 4, i);
    }
    Put(rig, 0, rigBones); Put(rig, 0xC, uint32_t(kCount));
    auto rest = [&] {
        for (int i = 0; i < kCount; i++) {
            Put(local, i * 32 + 12, 1.0f); for (int k = 0; k < 3; k++) Put(local, i * 32 + 4 * k, 0.0f);
            Put(local, i * 32 + 28, 1.0f);  // the size
            Put(local, i * 32 + 16 + 8, i == 0 ? 1.0f : i == 7 ? -0.2f : 0.2f);
            flags[i] = 8;  // the place in the body is still to be worked out
        }
    };
    uint8_t *old = g_skeletonNow, *skeleton = New(0x1000);
    g_skeletonNow = skeleton;
    struct Pair { uint32_t name; int index; } pairs[kCount];
    for (int i = 0; i < kCount; i++) pairs[i] = {names[i], i};
    std::sort(pairs, pairs + kCount, [](const Pair& a, const Pair& b) { return a.name < b.name; });
    uint8_t* sorted = New(256);
    memcpy(sorted, pairs, sizeof(pairs));
    Put(skeleton, kPoseBones, bones); Put(skeleton, 0x2C, uint32_t(kCount)); Put(skeleton, kPoseNames, sorted); Put(skeleton, kPoseNames + 0xC, uint32_t(kCount));

    // The animation of the player, of the real class.
    uint8_t *component = New(256), *animation = New(0x200), *lists = New(0x1000), *holder = New(64), *entries = New(0x1000);
    static uint8_t* s_type;
    s_type = reinterpret_cast<ClassFn>(base + kAnimationClass.at)();
    g_animationClass = reinterpret_cast<ClassFn>(base + kAnimationClass.at);
    void** table = reinterpret_cast<void**>(New(1024));
    table[1] = reinterpret_cast<void*>(static_cast<uint8_t* (*)(uint8_t*)>([](uint8_t*) { return s_type; }));
    void** methods = reinterpret_cast<void**>(New(1024));
    methods[0x150 / 8] = reinterpret_cast<void*>(static_cast<int (*)(uint8_t*, int)>([](uint8_t*, int) { return 0; }));
    methods[0x158 / 8] = methods[0x150 / 8];
    Put(component, 0, table); Put(component, 0x18, animation); Put(animation, 0, methods); Put(animation, 0x30, lists);
    Put(animation, 0x128, holder); Put(holder, 0x40, rig);
    Put(lists, kShifts, entries); Put(lists, kShifts + 8, uint32_t(0x1000 / kShiftSize));
    uint8_t* list = At<uint8_t*>(player.entity, 0xA8);
    void* before1 = At<void*>(list, 8);
    Put(list, 8, component);
    CHECK(g_rigOf(component) == rig && g_rigBone(rig, kBones[kHead]) == 2);

    // The game's step of a pose: 11 = turn the bones in list number 0.
    uint8_t *step = New(64), *context = New(256), *object = New(256), *links = New(64), *counts = New(64), *pose = New(256);
    Put(step, 0x30, 11); Put(context, 0x40, lists); Put(object, 0x28, links); Put(links, 8, map); Put(links, 0x18, counts); Put(counts, 0xC, uint32_t(kCount));
    Put(pose, 0x30, bones); Put(pose, 0x38, local); Put(pose, 0x40, model); Put(pose, 0x48, flags); Put(pose, 0x54, 1.0f);
    auto run = [&](float (&up)[kCount][3], float (&at)[kCount][3]) {
        rest();
        uint8_t** place = reinterpret_cast<uint8_t**>(New(64));
        *place = pose;
        reinterpret_cast<void (*)(void*, uint8_t*, uint8_t*, uint8_t*, uint8_t**)>(base + 0x85a000)(nullptr, step, context, object, place);
        for (int i = 0; i < kCount; i++) {
            const float* t = reinterpret_cast<const float*>(reinterpret_cast<uint8_t* (*)(uint8_t*, int)>(base + 0x7dfd10)(pose + 0x30, i));
            float x = t[0], y = t[1], z = t[2], w = t[3];
            // Where the bone's forward (y) points.
            up[i][0] = 2 * (x * y - w * z); up[i][1] = 1 - 2 * (x * x + z * z); up[i][2] = 2 * (y * z + w * x);
            memcpy(at[i], t + 4, 12);
        }
    };
    float to[kCount][3], at[kCount][3];
    auto angle = [&](int i) { return std::atan2(to[i][2], to[i][1]) * 57.29578f; };
    auto frame = [&] { Put(lists, kShifts + 0xC, 0u); SpinBody(camera, view); Hold(player.pawn, 0, 0, 0); };
    // No camera bob: the head's bone turns the camera and swings. The game's camera is made up here, but it puts
    // the turns together with the game's own code.
    {
        InstallBob();
        CHECK(g_bobReady && g_bobWorks);
        Put(skeleton, 0x98, bones); Put(skeleton, 0xA0, local); Put(skeleton, 0xA8, model); Put(skeleton, 0xB0, flags); Put(skeleton, 0xBC, 1.0f);
        Put(state, kLookBone, 5);
        static uint8_t *s_state, *s_model, *s_entity, *s_base;
        static Vector s_look, s_forward;
        static float s_height, s_roll;
        s_state = state; s_model = skeleton; s_entity = player.entity; s_base = base;
        auto lookOf = g_lookOf; auto getLook = g_getLook; auto cameraWas = g_camera; auto pawnOf = g_pawnOf;
        static uint8_t* s_pawnNow;
        s_pawnNow = player.pawn;
        g_pawnOf = [](uint8_t*) { return s_pawnNow; };
        g_lookOf = [](uint8_t*) { return s_model; };
        g_getLook = [](uint8_t*, Vector* out) { *out = s_look; return out; };
        g_camera = [](uint8_t* c, float, uint64_t, uint64_t) {
            alignas(16) float bone[4], added[4];
            Vector turn = At<Vector>(s_state, kAddedTurn);
            g_boneTurn(s_model, 5, bone);
            reinterpret_cast<float* (*)(const Vector*, float*)>(s_base + 0x2548b0)(&turn, added);
            Vector f = Around(bone, Around(added, {0, 1, 0})), rightNow = Around(bone, Around(added, {1, 0, 0}));
            s_forward = At<Vector>(s_entity, 0x30) * f.x + At<Vector>(s_entity, 0x40) * f.y + At<Vector>(s_entity, 0x50) * f.z;
            s_roll = rightNow.z;
            s_height = At<float>(c, kEyeHeight);
        };
        const float unit[3][3] = {{1, 0, 0}, {0, 1, 0}, {0, 0, 1}};
        uint8_t rows[48]; memcpy(rows, player.entity + 0x30, 48);
        for (int i = 0; i < 3; i++) memcpy(player.entity + 0x30 + 16 * i, unit[i], 12);
        float heightWas = At<float>(camera, kEyeHeight);
        Vector addedWas = At<Vector>(state, kAddedTurn);
        SetSpin({});
        float swing[2][3] = {}, most = 0;
        for (int on = 0; on < 2; on++) {
            Cheats c;
            c.noBob = on != 0;
            SetCheats(c);
            float low[3] = {9, 9, 9}, high[3] = {-9, -9, -9};
            Vector before = {};
            for (int i = 0; i < 900; i++) {
                float t = i / 60.0f, step = 6.2831853f * 2 * t;
                rest();
                // The bone uses the look of the frame before, and the player looks up slowly.
                float pitch = s_look.x + 0.02f * std::sin(step), roll = 0.015f * std::sin(step / 2);
                s_look = {0.3f * std::sin(t / 3), 0, 0};
                float q[4] = {std::sin(pitch / 2) * std::cos(roll / 2), std::cos(pitch / 2) * std::sin(roll / 2), std::sin(pitch / 2) * std::sin(roll / 2), std::cos(pitch / 2) * std::cos(roll / 2)};
                memcpy(local + 5 * 32, q, 16);
                Vector added = {0.01f * std::sin(step + 1), 0, 0};
                Put(state, kAddedTurn, added);
                Put(camera, kEyeHeight, 1.6f + 0.02f * std::sin(step));
                CameraUpdate(camera, 1 / 60.0f, 0, 0);
                before = At<Vector>(state, kAddedTurn);
                most = std::max(most, std::fabs(before.x - added.x) + std::fabs(before.y) + std::fabs(before.z));
                if (i < 480) continue;
                const float v[3] = {std::asin(s_forward.z) - s_look.x, s_roll, s_height};
                for (int k = 0; k < 3; k++) { low[k] = std::min(low[k], v[k]); high[k] = std::max(high[k], v[k]); }
            }
            for (int k = 0; k < 3; k++) swing[on][k] = high[k] - low[k];
        }
        printf("camera bob: pitch %.2f -> %.2f degrees, roll %.2f -> %.2f, height %.1f -> %.1f mm\n", swing[0][0] * 57.3f, swing[1][0] * 57.3f, swing[0][1] * 57.3f, swing[1][1] * 57.3f,
               swing[0][2] * 1000, swing[1][2] * 1000);
        CHECK(most == 0 && g_bobWorks);
        for (int k = 0; k < 3; k++) CHECK(swing[1][k] < swing[0][k] * 0.3f);
        // No camera sway: breathing turns the bone slowly while the player stands. Walking is not touched.
        Put(state, kAddedTurn, Vector{}); Put(camera, kEyeHeight, 1.6f);
        Vector stood = At<Vector>(player.entity, 0x60);
        float sway[3] = {};
        for (int way = 0; way < 3; way++) {  // off, standing, walking
            Cheats c;
            c.noSway = way != 0;
            SetCheats(c);
            float low = 9, high = -9;
            for (int i = 0; i < 1500; i++) {
                float pitch = 0.01f * std::sin(6.2831853f * i / 60.0f / 4);
                rest();
                s_look = {};
                float q[4] = {std::sin(pitch / 2), 0, 0, std::cos(pitch / 2)};
                memcpy(local + 5 * 32, q, 16);
                if (way == 2) Put(player.entity, 0x60, Vector{stood.x + i * 0.05f, stood.y, stood.z});
                CameraUpdate(camera, 1 / 60.0f, 0, 0);
                if (i < 900) continue;
                low = std::min(low, std::asin(s_forward.z)); high = std::max(high, std::asin(s_forward.z));
            }
            sway[way] = (high - low) * 57.3f;
        }
        Put(player.entity, 0x60, stood);
        printf("camera sway: %.3f degrees, held %.3f, walking %.3f\n", sway[0], sway[1], sway[2]);
        CHECK(sway[1] < sway[0] * 0.12f && std::fabs(sway[2] - sway[0]) < 0.01f && g_bobWorks);
        CHECK(At<void*>(base + kSway.table, kSwayIndex * 8) == reinterpret_cast<void*>(&SwayUpdate));
        SwayFn swayWas = g_sway;
        g_sway = [](uint8_t* o, uint8_t*, float) { for (int i = 0; i < 8; i++) Put(o, 0xC + 4 * i, 1.0f + i); };
        uint8_t* one = New(256);
        SetCheats({});
        SwayUpdate(one, nullptr, 0.1f);
        CHECK(At<float>(one, 0x10) == 2 && At<float>(one, 0x24) == 7);
        Cheats c;
        c.noSway = true;
        SetCheats(c);
        SwayUpdate(one, nullptr, 0.1f);
        for (int i = 0; i < 6; i++) CHECK(At<float>(one, 0x10 + 4 * i) == 0);
        CHECK(At<float>(one, 0xC) == 1 && At<float>(one, 0x28) == 8);  // the switch and the numbers beside it stay
        g_sway = swayWas;
        SetCheats({});
        Put(state, kAddedTurn, addedWas); Put(camera, kEyeHeight, heightWas);
        memcpy(player.entity + 0x30, rows, 48);
        g_lookOf = lookOf; g_getLook = getLook; g_camera = cameraWas; g_pawnOf = pawnOf;
    }
    // No weapon sway: the hands' bone breathes. The turn goes through the game's own step of the pose, a frame late or two.
    {
        InstallHands();
        CHECK(g_handsReady && g_handsWork);
        Put(skeleton, 0x98, bones); Put(skeleton, 0xA0, local); Put(skeleton, 0xA8, model); Put(skeleton, 0xB0, flags); Put(skeleton, 0xBC, 1.0f);
        uint8_t armsWas = At<uint8_t>(state, kArmsShown);
        Put(state, kArmsShown, uint8_t(1));
        auto lookOf = g_lookOf; auto getLook = g_getLook; auto hold = g_hold; auto heldWeapon = g_heldWeapon; auto boneIndex = g_game.boneIndex; auto rigBone = g_rigBone;
        static uint8_t* s_any;
        static Vector s_look2;
        s_any = skeleton; s_look2 = {};
        g_lookOf = [](uint8_t*) { return s_any; };
        g_getLook = [](uint8_t*, Vector* out) { *out = s_look2; return out; };
        g_hold = [](uint8_t*, float, uint64_t, uint64_t) {};
        g_heldWeapon = [](uint8_t** handle, int) { InterlockedDecrement(reinterpret_cast<volatile LONG*>(*handle + 8)); return static_cast<uint8_t*>(nullptr); };
        g_game.boneIndex = [](uint8_t*, const uint32_t*) { return 5; };
        g_rigBone = [](uint8_t*, uint32_t) { return int16_t(kCount - 1 - 5); };
        for (int late = 0; late < 2; late++) {
            g_still.Reset();
            uint8_t* waiting = New(0x1000);
            uint32_t waits = 0;
            float swing[4][2] = {}, fastest = 0, fastestGame = 0;
            const char* names2[4] = {"off", "held", "moved", "held again"};
            Vector last = {};
            float lastTurn = 0, sharpest = 0;
            for (int i = 0; i < 3600; i++) {
                int part = i / 900;
                Cheats c;
                c.stillHands = part != 0;
                if (i % 900 == 0) SetCheats(c);
                // Looking around in the third part.
                s_look2 = {part == 2 ? 0.02f * (i - 1800) : 0, 0, 0};
                Put(lists, kShifts + 0xC, 0u);
                Hold(player.pawn, 1 / 60.0f, 0, 0);
                if (late) {  // the pose uses the list of the frame before
                    uint32_t count = CountOf(lists + kShifts);
                    uint8_t copy[0x300];
                    memcpy(copy, entries, sizeof(copy)); memcpy(entries, waiting, sizeof(copy)); memcpy(waiting, copy, sizeof(copy));
                    Put(lists, kShifts + 0xC, waits); waits = count;
                }
                rest();
                float s = std::sin(6.2831853f * i / 60 / 4), a = 1.0f + 0.015f * s;  // the bone has a turn of its own
                float q[4] = {0, std::sin(a / 2), 0, std::cos(a / 2)};
                memcpy(local + 5 * 32, q, 16);
                Put(local, 5 * 32 + 16, 0.006f * s); Put(local, 5 * 32 + 16 + 8, 0.2f + 0.004f * std::cos(6.2831853f * i / 60 / 3));
                static uint8_t* one;
                one = pose;
                reinterpret_cast<void (*)(void*, uint8_t*, uint8_t*, uint8_t*, uint8_t**)>(base + 0x85a000)(nullptr, step, context, object, &one);
                const float* t = reinterpret_cast<const float*>(reinterpret_cast<uint8_t* (*)(uint8_t*, int)>(base + 0x7dfd10)(pose + 0x30, 5));
                Vector at5 = {t[4], t[5], t[6]};
                float turn = 2 * std::atan2(t[1], t[3]);
                if (i) {
                    Vector d = at5 - last;
                    float speed = std::sqrt(Dot(d, d)) * 60;
                    (part ? fastest : fastestGame) = std::max(part ? fastest : fastestGame, speed);
                    if (part) sharpest = std::max(sharpest, std::fabs(turn - lastTurn) * 60);
                }
                last = at5; lastTurn = turn;
                static Vector low, high; static float lowTurn, highTurn;
                if (i % 900 == 500) { low = high = at5; lowTurn = highTurn = turn; }
                low = {std::min(low.x, at5.x), 0, std::min(low.z, at5.z)}; high = {std::max(high.x, at5.x), 0, std::max(high.z, at5.z)};
                lowTurn = std::min(lowTurn, turn); highTurn = std::max(highTurn, turn);
                if (i % 900 == 899) { swing[part][0] = (high.x - low.x + high.z - low.z) * 1000; swing[part][1] = (highTurn - lowTurn) * 57.3f; }
            }
            for (int k = 0; k < 4; k++) printf("hands %d, %s: %.2f mm, %.2f degrees\n", late, names2[k], swing[k][0], swing[k][1]);
            printf("hands fastest: the game %.1f mm/s, ours %.1f mm/s, %.2f degrees/s\n", fastestGame * 1000, fastest * 1000, sharpest * 57.3f);
            for (int k : {1, 3}) CHECK(swing[k][0] < swing[0][0] * 0.2f && swing[k][1] < swing[0][1] * 0.2f);
            CHECK(std::fabs(swing[2][0] - swing[0][0]) < 0.5f && fastest < fastestGame * 3);
        }
        // While aiming the gun hangs on the view, so it also stays there when the player looks up and down. The pose is one or
        // two frames older than the view, and there is a slow way from the hip to the eye at first.
        for (int late = 1; late < 3; late++) {
            StillHands still;
            float low[2] = {9, 9}, high[2] = {-9, -9}, fastest = 0, before = 0;
            HandsAt added[1];
            for (int i = 0; i < 1200; i++) {
                auto pitchAt = [](int f) { return f < 600 ? 0.1f : 0.1f + 0.4f * std::sin((f - 600) / 60.0f); };
                float s = std::sin(6.2831853f * i / 60 / 4), pitch = pitchAt(i);
                // What was drawn: the pose of the frame before, with the pitch it had then.
                float p = pitchAt(i - late);
                Quat up = {std::sin(p / 2), 0, 0, std::cos(p / 2)}, own = {0.006f * s, 0, 0, 1};
                own = Between(own, own, 0);
                Vector at = Around(&up.x, Vector{0.004f * s, 0.4f, -0.08f + 0.003f * s}) + Vector{0, 0, 1.6f};
                HandsAt seen = {Times(added[0].turn, Times(up, own)), at + added[0].at};
                Quat back = Back(up);
                Vector inView = Around(&back.x, seen.at - Vector{0, 0, 1.6f});
                for (int k = 0; k < 2; k++) if (i > (k ? 700 : 300) && (k || i < 600)) { low[k] = std::min(low[k], inView.z); high[k] = std::max(high[k], inView.z); }
                if (i > 1 && (i < 600 || i > 700)) fastest = std::max(fastest, std::fabs(inView.z - before) * 60);
                before = inView.z;
                added[0] = still.Next(seen, pitch, {0, 0, 1.6f}, i < 600 ? StillHands::kAiming : StillHands::kAimingAndTurning, 1 / 60.0f);
            }
            printf("aiming, pose %d old: still %.2f mm, turning %.2f mm of 6, fastest %.1f mm/s, found %d\n", late, (high[0] - low[0]) * 1000, (high[1] - low[1]) * 1000, fastest * 1000, still.Age());
            CHECK(high[0] - low[0] < 0.0012f && high[1] - low[1] < 0.003f && fastest < 0.02f && still.Age() == late);
        }
        // Shots: single ones and a burst, each with a kick that dies away. What we add must not work against the kick, and must
        // not jump; afterwards the gun is at rest in the same place.
        for (int from = 0; from < 2; from++) {
            StillHands still;
            HandsAt added;
            const int shots[] = {600, 720, 900, 906, 912, 918, 924, 930};
            float quick = 0, during = 0, place = 0, low = 9, high = -9;
            for (int i = 0; i < 1500; i++) {
                float s = std::sin(6.2831853f * i / 60 / 4), kick = 0;
                int since = 9999;
                for (int f : shots) if (i >= f) { since = i - f; float t = since / 60.0f; kick += 0.02f * std::min(t / 0.03f, 1.0f) * std::exp(-t / 0.09f); }
                Vector game = {0.004f * s, 0.4f - kick, 1.5f + 0.003f * s + kick * 0.3f};
                HandsAt seen = {Times(added.turn, Quat{0.006f * s, 0, 0, 1}), game + added.at};
                if (i == 590) place = seen.at.x;
                if (i > 1300) low = std::min(low, seen.at.x), high = std::max(high, seen.at.x);
                auto how = since < 24 ? StillHands::kShooting : from ? StillHands::kAiming : StillHands::kHip;
                HandsAt next = still.Next(seen, 0, {0, 0, 1.6f}, how, 1 / 60.0f);
                Vector d = next.at - added.at;
                float speed = std::sqrt(Dot(d, d)) * 60;
                if (i > 595) quick = std::max(quick, speed);
                if (since > 8 && since < 24) during = std::max(during, speed);
                added = next;
            }
            printf("shots %d: ours at most %.1f mm/s, while shooting %.2f mm/s, afterwards %.2f mm of 8, %.2f mm from before\n", from, quick * 1000, during * 1000, (high - low) * 1000, (high - place) * 1000);
            CHECK(quick < 0.03f && during < 0.001f && high - low < 0.0012f && std::fabs(high - place) < 0.003f);
        }
        CHECK(g_handsWork);
        SetCheats({});
        for (int i = 0; i < 120; i++) { Put(lists, kShifts + 0xC, 0u); Hold(player.pawn, 1 / 60.0f, 0, 0); }
        CHECK(!g_still.Adds() && CountOf(lists + kShifts) == 0);
        Put(state, kArmsShown, armsWas);
        g_lookOf = lookOf; g_getLook = getLook; g_hold = hold; g_heldWeapon = heldWeapon; g_game.boneIndex = boneIndex; g_rigBone = rigBone;
    }
    Spin spin;
    spin.pitch.angle = 60;
    SetSpin(spin); CHECK(!spin.On());  // off is off, whatever the angle
    spin.pitch.mode = kSpinStatic;
    SetSpin(spin);
    Put(state, kLookBone, 7);  // the camera's bone is on the leg, so it needs nothing
    frame();
    CHECK(CountOf(lists + kShifts) == 5 && g_pitchWorks);
    run(to, at);
    printf("pitch: hips %.1f, spine %.1f %.1f %.1f, neck %.1f, head %.1f, on the head %.1f; head at %.2f %.2f %.2f\n", angle(0), angle(1), angle(2), angle(3), angle(4), angle(5), angle(6),
           at[5][0], at[5][1], at[5][2]);
    CHECK(std::fabs(angle(0)) < .1f && std::fabs(angle(1) - 12) < .1f && std::fabs(angle(3) - 36) < .1f && std::fabs(angle(5) - 60) < .1f && std::fabs(angle(6) - 60) < .1f && std::fabs(angle(7)) < .1f);
    printf("spine at %.2f %.2f %.2f\n", at[1][0], at[1][1], at[1][2]);
    CHECK(std::fabs(at[5][0]) < .001f && at[5][1] < -0.2f && at[5][2] > 1.6f && at[5][2] < 2 && std::fabs(at[1][2] - 1.2f) < .001f);  // bent back, still attached
    Put(state, kLookBone, 6);  // the camera's bone hangs on the head
    frame();
    run(to, at);
    CHECK(CountOf(lists + kShifts) == 6 && std::fabs(angle(5) - 60) < .1f && std::fabs(angle(6)) < .1f);
    Put(state, kLookBone, 3);  // or is part of the back
    spin.pitch.angle = -89;
    SetSpin(spin); frame(); run(to, at);
    CHECK(std::fabs(angle(3)) < .1f && at[5][1] > 0);
    Put(state, kLookBone, 7);
    frame(); run(to, at);
    CHECK(std::fabs(angle(5) + 89) < .1f && at[5][1] > 0.2f);  // down, bent forward
    // Never further than 89 degrees, whatever the mode.
    float low = 0, high = 0;
    for (int mode : {int(kSpinAround), int(kSpinJitter), int(kSpinRandom)}) {
        spin.pitch = {mode, 40, 4, 178};
        SetSpin(spin);
        low = 1000; high = -1000;
        for (int i = 0; i < (mode == kSpinRandom ? 200 : 60); i++) { SpinBody(camera, view); Sleep(5); low = std::min(low, g_turned.pitch * 57.29578f); high = std::max(high, g_turned.pitch * 57.29578f); }
        printf("pitch mode %d: from %.0f to %.0f degrees\n", mode, low, high);
        CHECK(low >= -89.1f && high <= 89.1f && high - low > 20);
    }
    // Off, or in first person: no entries.
    SetSpin({}); frame();
    CHECK(CountOf(lists + kShifts) == 0);
    spin.pitch = {kSpinStatic, 30};
    SetSpin(spin); Put(state, kArmsShown, uint8_t(1)); frame(); Put(state, kArmsShown, uint8_t(0));
    CHECK(CountOf(lists + kShifts) == 0);
    // A broken skeleton only ends the pitch.
    Put(holder, 0x40, uint64_t(0x1234));
    frame();
    CHECK(!g_pitchWorks && g_spinWorks);
    Put(state, kLookBone, 0);
    Put(list, 8, before1);
    g_skeletonNow = old;
    spin = {}; spin.yaw.mode = kSpinBackwards;
    SetSpin(spin); SpinBody(camera, view);
}

// The drawn body turns, and nothing else does.
static struct { uint8_t* graphic; float m[4][4]; uint8_t changed, flags; int count; } g_sent[2];
static int g_movedCalls;
// The player's body for a model of the person: its bones through the game's own functions, the pose they began with
// from each place where it may be, and what is hidden.
static std::vector<std::pair<uint8_t*, bool>> g_shown;
static uint8_t* g_bodyRig;
static void TestBody(uint8_t* base, Fake& player, uint8_t* state, uint8_t* camera, const View& view) {
    InstallBody();
    CHECK(BodyWorks() && g_bodyWorks && g_showModel == reinterpret_cast<void (*)(uint8_t*, bool)>(base + kShowModel.at));
    g_showModel = [](uint8_t* drawn, bool shown) { g_shown.push_back({drawn, shown}); };
    constexpr int kCount = model::kBones;
    uint8_t *old = g_skeletonNow, *skeleton = New(0x1000), *bones = New(0x2000), *place = New(0x2000), *flags = New(256), *sorted = New(0x1000), *render = New(0x1000), *rig = New(64), *rigBones = New(0x2000);
    const auto rigOf = g_rigOf; const auto animation = g_animationClass; const auto renderCamera = g_renderCamera;
    static uint8_t* s_render;
    s_render = render; g_bodyRig = rig;
    g_renderCamera = [](uint8_t*) { return s_render; };
    g_rigOf = [](uint8_t*) { return g_bodyRig; };
    g_animationClass = [] { return g_countersType; };
    Put(render, kEye, Vector{9, 17, 32});
    static const char* const kText[] = {"Hips", "Spine", "Spine1", "Spine2", "Neck", "Head", "LeftShoulder", "LeftArm", "LeftForeArm", "LeftHand", "LeftUpLeg", "LeftLeg", "LeftFoot", "LeftToeBase",
                                        "RightShoulder", "RightArm", "RightForeArm", "RightHand", "RightUpLeg", "RightLeg", "RightFoot", "RightToeBase"};
    static const char* const kFinger[] = {"Thumb", "Index", "Middle", "Ring", "Pinky"};
    std::vector<std::pair<uint32_t, int>> pairs;
    for (int i = 0; i < kCount; i++) {
        const int f = i - model::kLeftFingers;
        const std::string name = f < 0 ? kText[i] : std::string(f < 15 ? "Left" : "Right") + "Hand" + kFinger[f % 15 / 3] + char('1' + f % 3);
        pairs.push_back({NameOf(name.c_str()), i});
        Put(rigBones, (kCount - 1 - i) * 0x30 + kRigName, pairs[size_t(i)].first);
    }
    CHECK(pairs[0].first == kBones[kHips] && pairs[model::kRightFoot].first == kBones[kRightFoot]);
    std::sort(pairs.begin(), pairs.end());
    memcpy(sorted, pairs.data(), pairs.size() * 8);
    g_skeletonNow = skeleton;
    Put(skeleton, kPoseBones, bones); Put(skeleton, 0x2C, uint32_t(kCount)); Put(skeleton, kPoseNames, sorted); Put(skeleton, kPoseNames + 0xC, uint32_t(kCount));
    Put(skeleton, 0xA8, place); Put(skeleton, 0xB0, flags); Put(skeleton, 0xBC, 1.0f);
    const Body fake = FakeBody(.4f, true, true);
    for (int i = 0; i < kCount; i++) { Put(place, size_t(i) * 32, fake.bones[i].turn); Put(place, size_t(i) * 32 + 16, fake.bones[i].at); }
    uint8_t *models = New(64), *one = New(0x200), *two = New(0x200), *drawn = New(64);
    Put(one, kModelDrawn, drawn); Put(two, kModelDrawn, drawn + 16); one[kModelFlags] = 1; two[kModelFlags] = 9;
    Put(models, 0, one); Put(models, 16, two);
    Put(player.graphic, kModels, models); Put(player.graphic, kModels + 0xC, 0x80000003u);
    Put(state, kArmsShown, uint8_t(0));
    static Body all[kKeptBodies];

    // Where the pose may be: in the rig or the skeleton, each bone relative to the one before or not. Also with another way up.
    for (int way = 0; way < 6; way++) {
        const bool chained = way % 2 == 0, inRig = way < 2 || way >= 4, lies = way >= 4;
        if (!inRig) { skeleton = New(0x1000); memcpy(skeleton, g_skeletonNow, 0x1000); g_skeletonNow = skeleton; }
        Put(rig, 0, inRig ? rigBones : nullptr); Put(rig, 0xC, inRig ? uint32_t(kCount) : 0u);
        const Turn lie = lies ? fake::Times(fake::Around({1, 0, 0}, -1.5708f), fake::Around({0, 0, 1}, 3.1416f)) : Turn{0, 0, 0, 1};
        for (int i = 0; i < kCount; i++) {
            const int parent = model::kParentOf(i);
            uint8_t* entry = inRig ? rigBones + (kCount - 1 - i) * 0x30 : bones + i * 0x30;
            const auto& r = fake.rest.bones[i];
            Turn turn = fake::Times(lie, r.turn);
            Vector at = fake::Turned(lie, r.at);
            if (chained && parent >= 0) {
                const Turn p = fake::Times(lie, fake.rest.bones[parent].turn), back = {-p.x, -p.y, -p.z, p.w};
                turn = fake::Times(back, turn);
                at = fake::Turned(back, at - fake::Turned(lie, fake.rest.bones[parent].at));
            }
            Put(entry, 0, turn); Put(entry, 0x10, at);
            Put(entry, inRig ? size_t(kRigParent) : size_t(kPoseParent), int16_t(parent < 0 ? -1 : inRig ? kCount - 1 - parent : parent));
        }
        g_skeletonNow = New(0x1000); memcpy(g_skeletonNow, skeleton, 0x1000); skeleton = g_skeletonNow;  // another one, so that it looks again
        SetBody(true, false, true);
        FollowBody(camera, view);
        CHECK(CurrentBodies(all) >= 1 && NewestBody() == all[0].id && all[0].rest.known);
        float worst = 0;
        for (int i = 0; i < kCount; i++) {
            const Vector a = all[0].bones[i].at - fake.bones[i].at, b = all[0].rest.bones[i].at - all[0].rest.bones[0].at - (fake.rest.bones[i].at - fake.rest.bones[0].at);
            const Turn &q = all[0].rest.bones[i].turn, &r = fake.rest.bones[i].turn;
            worst = std::max(worst, std::max(std::sqrt(Dot(a, a)), std::sqrt(Dot(b, b))) + 1 - std::fabs(q.x * r.x + q.y * r.y + q.z * r.z + q.w * r.w));
        }
        printf("rest pose %d differs by %.4f\n", way, worst);
        CHECK(worst < .06f);
    }
    CHECK(all[0].eye.y == 17 && all[0].bones[model::kRightFingers + 14].known);
    // A pose that does not fit the body is not used.
    Put(rigBones, (kCount - 1 - model::kLeftArm) * 0x30 + 0x10, Vector{3, 0, 0});
    for (int i = 0; i < kCount; i++) Put(bones, i * 0x30, Turn{});
    g_skeletonNow = New(0x1000); memcpy(g_skeletonNow, skeleton, 0x1000);
    FollowBody(camera, view); CurrentBodies(all);
    CHECK(!all[0].rest.known && all[0].bones[0].known);

    // It is hidden only when that is wanted, and in third person. Afterwards everything is as the game wants it.
    CHECK(g_shown.empty());
    SetBody(true, true, false); FollowBody(camera, view);
    CHECK(g_shown.size() == 2 && !g_shown[0].second && !g_shown[1].second && g_shown[0].first == drawn);
    g_shown.clear(); Put(state, kArmsShown, uint8_t(1)); FollowBody(camera, view); Put(state, kArmsShown, uint8_t(0));
    CHECK(g_shown.size() == 2 && g_shown[0].second && !g_shown[1].second);
    FollowBody(camera, view); g_shown.clear(); SetBody(false, false, false);
    CHECK(g_followBody == 2);
    FollowBody(camera, view);
    CHECK(g_shown.size() == 2 && g_shown[0].second && g_followBody == 0);

    // First person: the arms are followed even without legs, only when that is wanted, and not when the game shows none.
    View first = view; first.third = false;
    Put(state, kArmsShown, uint8_t(1)); g_shown.clear();
    SetBody(true, true, false); FollowBody(camera, first);
    CHECK(g_shown.empty());
    for (auto& p : pairs) if (p.second == model::kLeftUpLeg || p.second == model::kRightFoot) p.first ^= 1;
    memcpy(sorted, pairs.data(), pairs.size() * 8);
    camera[kHasNearFov] = 1; Put(render, kNearFov, 1.0f);
    SetBody(true, true, true); FollowBody(camera, first);
    CHECK(g_shown.size() == 2 && CurrentBodies(all) == 1 && all[0].arms && !all[0].bones[model::kLeftUpLeg].known && std::fabs(all[0].handsView - 1 / std::tan(.5f)) < 1e-4f);
    one[kModelFlags] = 9; const uint64_t before = NewestBody(); FollowBody(camera, first);
    CHECK(NewestBody() == before);
    one[kModelFlags] = 1; camera[kHasNearFov] = 0; Put(state, kArmsShown, uint8_t(0));
    for (auto& p : pairs) if (p.second == model::kLeftUpLeg || p.second == model::kRightFoot) p.first ^= 1;
    memcpy(sorted, pairs.data(), pairs.size() * 8);
    FollowBody(camera, view);
    CHECK(CurrentBodies(all) == 1 && !all[0].arms);

    // The spinbot turns the model like the body that the game draws.
    SetBody(true, false, false);
    Spin spin; spin.yaw.mode = kSpinStatic; spin.yaw.angle = 90; spin.tilt.mode = kSpinStatic; spin.tilt.angle = 40;
    SetSpin(spin); SpinBody(camera, view); FollowBody(camera, view); CurrentBodies(all);
    float off = 0;
    for (auto& s : g_sent) if (s.graphic == player.graphic) for (int i = 0; i < 4; i++) for (int k = 0; k < 3; k++) off = std::max(off, std::fabs(s.m[i][k] - all[0].place[i][k]));
    CHECK(off < .001f && std::fabs(all[0].place[2][2] - std::cos(40 * .0174533f)) < .001f);
    SetSpin({}); SpinBody(camera, view); FollowBody(camera, view); CurrentBodies(all);
    CHECK(!memcmp(all[0].place, player.graphic + kGraphicMatrix, 48));

    // A broken body only ends this.
    SetBody(true, true, false); FollowBody(camera, view);
    Put(player.graphic, kModels, reinterpret_cast<uint8_t*>(16)); FollowBody(camera, view);
    CHECK(!BodyWorks() && g_state == LONG(State::kRunning));
    Put(player.graphic, kModels, nullptr); Put(player.graphic, kModels + 0xC, 0u);
    SetBody(false, false, false); InterlockedExchange(&g_followBody, 0);
    g_skeletonNow = old; g_rigOf = rigOf; g_animationClass = animation; g_renderCamera = renderCamera;
}

static uint8_t* g_spinWeapon;
static void TestSpin(uint8_t* base, Fake& player) {
    InterlockedExchange(&g_state, LONG(State::kRunning));
    InterlockedExchange(&g_thirdWorks, 1); InterlockedExchange(&g_viewWorks, 1);
    InstallSpin();
    CHECK(g_spinWorks && g_spinReady && At<void*>(base + kMoved.table, kMovedIndex * 8) == reinterpret_cast<void*>(&Moved));
    CHECK(g_sendGraphic == reinterpret_cast<MovedFn>(base + kSendGraphic.at));
    // The game's own sender must take a graphic without parts, and then clear the bit.
    uint8_t* empty = New(0x1000);
    empty[kGraphicChanged] = 1;
    g_sendGraphic(empty);
    CHECK(!(empty[kGraphicChanged] & 3));

    Fake gun(9, 10.5f);  // half a meter to the right of the player, and turned like them
    uint8_t *camera = New(0x1000), *state = New(0x1000), *weapon = New(0x1000);
    static uint8_t* s_pawn;
    s_pawn = player.pawn; g_spinWeapon = weapon;
    Put(weapon, 8, gun.handle); Put(camera, kCameraActive, uint8_t(1)); Put(player.pawn, kPawnState, state);
    Put(player.graphic, 8, player.handle); Put(gun.graphic, 8, gun.handle);
    Put(gun.graphic, 0, base + kMoved.table);  // the game's own class
    const float rows[3][4] = {{0, 1, 0, 0}, {-1, 0, 0, 0}, {0, 0, 1, 0}};  // looks to -x
    for (uint8_t* e : {player.entity, gun.entity}) memcpy(e + 0x30, rows, sizeof(rows));
    g_pawnOf = [](uint8_t*) { return s_pawn; };
    g_heldWeapon = [](uint8_t** handle, int) { InterlockedDecrement(reinterpret_cast<volatile LONG*>(*handle + 8)); return g_spinWeapon; };
    g_moved = [](uint8_t*) { g_movedCalls++; };
    g_sendGraphic = [](uint8_t* graphic) {
        for (auto& s : g_sent) if (!s.graphic || s.graphic == graphic) {
            s.graphic = graphic; s.count++; s.changed = graphic[kGraphicChanged]; s.flags = graphic[kGraphicFlags];
            memcpy(s.m, graphic + kGraphicMatrix, sizeof(s.m));
            break;
        }
        graphic[kGraphicChanged] &= 0xFC;
    };
    uint8_t* its[] = {player.pawn, player.entity, player.graphic, gun.entity, gun.graphic, player.handle, camera, state};
    const size_t sizes[] = {0x4000, 0x200, 0x1000, 0x200, 0x1000, 64, 0x1000, 0x1000};
    std::vector<std::vector<uint8_t>> before;
    for (int i = 0; i < 8; i++) before.emplace_back(its[i], its[i] + sizes[i]);
    g_hold = [](uint8_t*, float, uint64_t, uint64_t) {};
    auto same = [&] {
        Hold(player.pawn, 0, 0, 0);  // the next pose gives everything back
        for (int i = 0; i < 8; i++) if (memcmp(before[i].data(), its[i], sizes[i])) { printf("  object %d has changed\n", i); return false; }
        return true;
    };
    auto near_ = [](const float* a, float x, float y, float z) {
        bool ok = std::fabs(a[0] - x) < .002f && std::fabs(a[1] - y) < .002f && std::fabs(a[2] - z) < .002f;
        if (!ok) printf("  is %.3f %.3f %.3f\n", a[0], a[1], a[2]);
        return ok;
    };
    // The list of handlers as the game fills it, read by the game's own search.
    uint8_t* list = New(0x100);
    DWORD old;
    VirtualProtect(base + kGraphicHandlers, 32, PAGE_READWRITE, &old);
    Put(base, kGraphicHandlers + 8, list); Put(base, kGraphicHandlers + 0x14, 3u);
    const uint32_t functions[] = {0xc59660, kMoveHandler, 0xc5a9d0};
    for (uint32_t i = 0; i < 3; i++) { Put(list, i * 0x20, 100 + i); Put(list, i * 0x20 + 8, base + functions[i]); }
    uint32_t id = 101;
    CHECK(reinterpret_cast<int (*)(uint8_t*, uint32_t*)>(base + 0x3bc770)(base + kGraphicHandlers, &id) == 1);
    View view; view.third = true;
    Spin spin;
    SetSpin(spin); SpinBody(camera, view);
    CHECK(!g_sent[0].count && same());  // off
    spin.yaw.mode = kSpinBackwards;
    SetSpin(spin); SpinBody(camera, View{});
    CHECK(!g_sent[0].count);  // not in third person
    Put(state, kArmsShown, uint8_t(1)); SpinBody(camera, view); Put(state, kArmsShown, uint8_t(0));
    CHECK(!g_sent[0].count);  // the game shows the arms
    SpinBody(camera, view);
    CHECK(g_sent[0].graphic == player.graphic && g_sent[0].count == 1 && (g_sent[0].changed & 1) && g_sent[1].graphic == gun.graphic && g_sent[1].count == 1);
    CHECK(near_(g_sent[0].m[0], 0, -1, 0) && near_(g_sent[0].m[1], 1, 0, 0) && near_(g_sent[0].m[2], 0, 0, 1) && near_(g_sent[0].m[3], 10, 20, 30));
    CHECK(near_(g_sent[1].m[1], 1, 0, 0) && near_(g_sent[1].m[3], 9.5f, 20, 30));  // on the other side of the player
    CHECK(same());
    // When the game moves the body itself, or something else.
    uint8_t* others = New(0x1000);
    Moved(player.graphic); Moved(others);
    CHECK(g_movedCalls == 2 && g_sent[0].count == 2 && g_sent[1].count == 1 && same());
    // The event that tells of attached objects being placed: the weapon, and a holster hanging on it.
    uint8_t* handlers = At<uint8_t*>(base, kGraphicHandlers + 8);
    bool swapped = false;
    for (int i = 0; i < 3; i++) swapped = swapped || At<void*>(handlers, i * 0x20 + 8) == reinterpret_cast<void*>(&MoveEvent);
    CHECK(swapped && At<uint8_t*>(handlers, 8) == base + 0xc59660 && g_moveEvent == reinterpret_cast<HandlerFn>(base + kMoveHandler));
    static int s_events;
    g_moveEvent = [](uint8_t*, uint8_t*, uint64_t, uint64_t) -> uint64_t { s_events++; return 1; };
    CHECK(MoveEvent(gun.graphic, nullptr, 0, 0) == 1 && s_events == 1 && g_sent[1].count == 2 && near_(g_sent[1].m[3], 9.5f, 20, 30));
    Fake holster(11, 10.25f), stranger(12, 10.25f);
    Put(holster.graphic, 8, holster.handle); Put(holster.graphic, 0, base + kMoved.table); Put(stranger.graphic, 8, stranger.handle);
    auto hang = [&](Fake& child, Fake& parent) {
        uint8_t* link = New(0x200);
        Put(link, kParent, parent.handle); Put(child.entity, kParentLink, link); child.entity[kObjectFlags] = kHasParent;
    };
    CHECK(!IsAttached(gun.graphic, player.entity) && !IsAttached(player.graphic, player.entity));
    hang(holster, gun); hang(gun, player);
    before[3].assign(gun.entity, gun.entity + 0x200);
    CHECK(IsAttached(gun.graphic, player.entity) && IsAttached(holster.graphic, player.entity) && !IsAttached(stranger.graphic, player.entity));
    auto kept = g_sent[1]; g_sent[1] = {};
    MoveEvent(stranger.graphic, nullptr, 0, 0);
    CHECK(!g_sent[1].count);
    MoveEvent(holster.graphic, nullptr, 0, 0);
    CHECK(g_sent[1].count == 1 && near_(g_sent[1].m[3], 9.75f, 20, 30));
    // It stays turned, for when the game sends it once more, and a second time does not turn it further.
    CHECK(std::fabs(At<float>(holster.graphic, kGraphicMatrix + 0x30) - 9.75f) < .001f);
    SpinBody(camera, view); MoveEvent(holster.graphic, nullptr, 0, 0);
    CHECK(near_(g_sent[1].m[3], 9.75f, 20, 30));
    holster.graphic[kGraphicFlags] |= 4;
    Hold(player.pawn, 0, 0, 0);
    CHECK(At<float>(holster.graphic, kGraphicMatrix + 0x30) == 10.25f && holster.graphic[kGraphicFlags] == 4);
    // Placed anew by the game, or gone: left alone.
    MoveEvent(holster.graphic, nullptr, 0, 0);
    Put(holster.graphic, kGraphicMatrix + 0x30, 10.75f);
    Hold(player.pawn, 0, 0, 0);
    CHECK(At<float>(holster.graphic, kGraphicMatrix + 0x30) == 10.75f);
    MoveEvent(holster.graphic, nullptr, 0, 0);
    VirtualFree(holster.graphic, 0, MEM_RELEASE);
    Hold(player.pawn, 0, 0, 0);
    CHECK(g_spinWorks);
    g_sent[1] = kept;
    // The place from the object plus a shift, which the game uses to smooth steps.
    player.graphic[kGraphicFlags] = 2 | 8; Put(player.graphic, kGraphicShift + 8, 0.25f);
    SpinBody(camera, view);
    CHECK(near_(g_sent[0].m[3], 10, 20, 30.25f) && g_sent[0].flags == 8 && player.graphic[kGraphicFlags] == 10);
    player.graphic[kGraphicFlags] = 0; Put(player.graphic, kGraphicShift + 8, 0.0f);
    CHECK(same());
    // The skeleton of the ESP goes along.
    InterlockedExchange(&g_wanted, 1);
    InterlockedExchange(&g_spinOn, 0);
    AfterPlayer(player.pawn);
    float straight[3];
    memcpy(straight, g_self.person.joints[kHead], sizeof(straight));
    InterlockedExchange(&g_spinOn, 1);
    AfterPlayer(player.pawn);
    CHECK(std::fabs(straight[0] - 10) + std::fabs(straight[1] - 20) > 0.1f);
    CHECK(near_(g_self.person.joints[kHead], 20 - straight[0], 40 - straight[1], straight[2]));
    // Leaning: up goes to where the body looks.
    spin.yaw.mode = kSpinStatic; spin.tilt.mode = kSpinStatic; spin.tilt.angle = 90;
    SetSpin(spin); SpinBody(camera, view);
    CHECK(near_(g_sent[0].m[2], -1, 0, 0) && near_(g_sent[0].m[3], 10, 20, 30) && near_(g_sent[1].m[3], 10.5f, 20, 30) == false);
    // Around the middle: a head at 1.8 m ends 0.9 m ahead, and feet 0.9 m behind, both at 0.9 m.
    spin.middle = true;
    SetSpin(spin); SpinBody(camera, view);
    CHECK(near_(g_sent[0].m[3], 10.9f, 20, 30.9f) && near_(g_sent[0].m[2], -1, 0, 0));
    // Yaw and pitch together: tilted forward, then faced to the back.
    spin.middle = false; spin.yaw.angle = 180;
    SetSpin(spin); SpinBody(camera, view);
    CHECK(near_(g_sent[0].m[2], 1, 0, 0) && near_(g_sent[0].m[1], 0, 0, -1));
    spin.tilt.angle = 0; spin.yaw.angle = 90;
    SetSpin(spin); SpinBody(camera, view);
    CHECK(near_(g_sent[0].m[1], 0, -1, 0));  // a quarter to the left of -x
    spin.yaw.angle = 0; spin.tilt.mode = kSpinAround; spin.tilt.speed = 3;
    SetSpin(spin); SpinBody(camera, view); Sleep(30); SpinBody(camera, view);
    CHECK(near_(g_sent[0].m[0], 0, 1, 0) && near_(g_sent[0].m[3], 10, 20, 30));  // the axis stays
    spin.tilt = {};
    spin.yaw.mode = kSpinAround; spin.yaw.speed = 2;
    SetSpin(spin);
    double start = Seconds(); int turned = 0; float last = 0;
    SpinBody(camera, view); last = std::atan2(g_sent[0].m[1][1], g_sent[0].m[1][0]);
    double sum = 0;
    bool flat = true;
    while (Seconds() - start < 0.5) {
        Sleep(5); SpinBody(camera, view); turned++;
        float now = std::atan2(g_sent[0].m[1][1], g_sent[0].m[1][0]), d = now - last;
        if (d < -3.14159265f) d += 6.2831853f;
        if (d > 3.14159265f) d -= 6.2831853f;
        sum += d; last = now;
        flat = flat && std::fabs(g_sent[0].m[2][2] - 1) < 0.001f;
    }
    printf("spun %.2f turns in half a second, %d frames\n", sum / 6.2831853, turned);
    CHECK(flat && std::fabs(sum / 6.2831853 - 1) < 0.1 && same());
    for (int mode : {int(kSpinJitter), int(kSpinRandom)}) {
        spin.yaw.mode = mode; SetSpin(spin);
        std::vector<float> seen;
        for (int i = 0; i < 40; i++) {
            SpinBody(camera, view); Sleep(5);
            float a = std::atan2(g_sent[0].m[1][1], g_sent[0].m[1][0]) * 57.29578f;
            bool known = false;
            for (float s : seen) known = known || std::fabs(s - a) < 0.1f;
            if (!known) seen.push_back(a);
        }
        printf("mode %d has %d angles, first %.1f\n", mode, int(seen.size()), seen[0]);
        CHECK(mode == kSpinJitter ? seen.size() == 2 && std::fabs(std::fabs(seen[0]) - 150) < .1f && std::fabs(seen[0] + seen[1]) < .1f : seen.size() >= 2);
    }
    TestPitch(base, player, state, camera, view);
    // Off again: sent once as it is, then left alone.
    int count = g_sent[0].count;
    SetSpin({}); SpinBody(camera, view); SpinBody(camera, view); Moved(player.graphic);
    CHECK(g_sent[0].count == count + 1 && near_(g_sent[0].m[1], -1, 0, 0) && near_(g_sent[1].m[3], 10.5f, 20, 30) && same());
    // Without a weapon, and with one that is somewhere else.
    spin = {}; spin.yaw.mode = kSpinBackwards; SetSpin(spin); g_spinWeapon = nullptr; count = g_sent[1].count;
    SpinBody(camera, view);
    Put(gun.graphic, kGraphicMatrix + 0x30, 100.0f); g_spinWeapon = weapon;
    SpinBody(camera, view);
    CHECK(g_sent[1].count == count && g_spinWorks);
    Put(gun.graphic, kGraphicMatrix + 0x30, 10.5f);
    TestBody(base, player, state, camera, view);
    SetSpin(spin); SpinBody(camera, view);
    // A fault while it is sent: the numbers are still put back, and only this feature ends.
    g_sendGraphic = [](uint8_t*) { *reinterpret_cast<volatile int*>(uintptr_t(0x1234)) = 1; };
    player.graphic[kGraphicChanged] = 0; gun.graphic[kGraphicChanged] = 0;
    SpinBody(camera, view);
    CHECK(!g_spinWorks && !SpinWorks() && g_state == LONG(State::kRunning) && !memcmp(player.graphic + kGraphicMatrix, before[2].data() + kGraphicMatrix, 64));
    Moved(player.graphic);
    CHECK(At<LONG>(player.handle, 8) == At<LONG>(before[5].data(), 8));
    SetSpin({});
}

// A rifle in somebody's hands, found with the game's own code for inventories. Only the translation is made up.
static int g_translated;
static GameText* Translated(GameText* out, int id) {
    static uint8_t* text = New(128);
    g_translated++;
    strcpy(reinterpret_cast<char*>(text + kTextStart), id == 77 ? "AR-C" : "A very long name with an \xc3\xa4 at 39 \xc3\xa4\xc3\xa4\xc3\xa4");
    out->text = text;
    return out;
}
static void TestNames(uint8_t* base, Fake& enemy) {
    InstallNames();
    CHECK(g_namesWork && g_translate == reinterpret_cast<TranslateFn>(base + kTranslate.at));
    g_translate = &Translated;
    if (!At<void*>(base, kTexts)) Put(base, kTexts, base);
    uint8_t *inventory = New(0x600), *node = New(64), *item = New(256), *descriptor = New(256), *data = New(256);
    auto name = [&] { Person p = {}; ReadWeapon(enemy.pawn, p); return std::string(p.weapon); };
    CHECK(name().empty() && g_namesWork);  // no inventory
    Put(inventory, 0, base + kInventoryTable); Put(inventory, 8, enemy.handle); Put(inventory, 0x4b0, uint8_t(1));
    Put(enemy.entity + 0, 0xB4, 6u); Put(At<uint8_t*>(enemy.entity, 0xA8), 5 * 8, inventory);
    CHECK(name().empty() && g_namesWork);  // nothing in the hands
    Put(inventory, kHeldItems, uint64_t(5));
    CHECK(name().empty() && g_namesWork);  // not in the inventory
    Put(inventory, 0x198 + 0x10, node); Put(node, 0x20, uint64_t(5)); Put(node, 0x28, item);
    Put(item, 8, base + 0x447d2d0); Put(item, 0x18, 2);  // a CInventoryItemWeapon that is used twice
    Put(item, kItemDescriptor, descriptor); Put(descriptor, 0, base + kDescriptorTable); Put(descriptor, kDescriptorData, data); Put(data, kDisplayName, 77);
    CHECK(name() == "AR-C" && name() == "AR-C" && g_translated == 1);
    Put(data, kDisplayName, 78);
    std::string name78 = name();
    CHECK(name78.size() == 38 && name78 == name() && At<int>(item, 0x18) == 2);  // cut without half a letter
    Put(descriptor, kDescriptorData, uint64_t(16));
    CHECK(name().empty() && !g_namesWork && g_state == LONG(State::kRunning));  // a bad address only ends the names
    g_namesWork = 0;
}

static uint8_t *g_throwStrategy, *g_throwGadget;
static bool g_wallAhead, g_leaves;
static uint32_t g_mask;
static uint8_t g_body[16];
static void TestThrows(uint8_t* base, Fake& player, Fake& enemy) {
    InstallThrows();
    CHECK(g_throwsReady && ThrowsWork());
    for (int i = 0; i < 2; i++) CHECK(At<void*>(base + kFlyers[i].table, kFlyerIndex * 8) == reinterpret_cast<void*>(kFlyerDetours[i]));
    // The game's own curve, without a ground to stop at.
    auto curve = reinterpret_cast<void (*)(const Vector*, const Vector*, int, float, void*, float*, uint8_t)>(base + 0x1a52d40);
    struct { Vector* first; uint32_t space, count; } list = {};
    list.first = reinterpret_cast<Vector*>(New(4096)); list.space = 300;
    Launch l = {{10, 20, 31}, {3, 12, 7}};
    float took = 0;
    auto run = [&] { curve(&l.from, &l.speed, 21, 1.0f, &list, &took, 0); };
    bool ran = Guarded(run);
    uint32_t count = list.count & 0x7fffffff;
    printf("the game's curve: %d, %u points, %.3f s\n", ran, count, took);
    CHECK(ran && count > 2);
    float worst = 0;
    for (uint32_t i = 0; ran && i < count; i++) worst = std::max(worst, Length(list.first[i], After(l, (i + 1) / 21.0f)));  // it leaves the start out
    printf("mine is off by %.4f m\n", worst);
    CHECK(worst < 0.02f);

    // A throw from the hand: aimed, let go, flying, landed.
    g_makeFilter = [](void*, uint32_t mask, int) -> void* { g_mask = mask; return nullptr; };
    g_dropFilter = g_dropHits = [](void*) {};
    g_physicsOf = [](uint8_t*, int) -> uint8_t* { return nullptr; };
    g_bodyOf = [](uint8_t*, int body) -> uint8_t* { return body == 5 ? g_body : nullptr; };
    static uint8_t* hit = New(0x60);
    uint8_t* world = At<uint8_t*>(base, kPhysicsWorld);
    Put(base, kPhysicsWorld, New(0x1000));
    g_castRay = [](uint8_t*, const Vector* from, const Vector* along, Hits* hits, void*, uint8_t*, int) {  // ground at a height of 30
        if (g_leaves && g_mask & 4 && from->y < 26 && from->y + along->y >= 26) {  // leaves, or a vehicle, in layer 3
            Put(hit, 0, *from + *along * ((26 - from->y) / along->y)); Put(hit, kHitNormal, Vector{0, -1, 0}); Put(hit, kHitBody, 5);
            *hits = {hit, 1, 1};
            return;
        }
        Put(hit, kHitBody, -1);
        if (from->z + along->z >= 30 || !g_wallAhead) return;
        Put(hit, 0, *from + *along * ((from->z - 30) / -along->z)); Put(hit, kHitNormal, Vector{0, 0, 1});
        *hits = {hit, 1, 1};
    };
    uint8_t *handle = New(64), *entity = New(0x200), *flyer = New(0x400);
    Put(handle, 0, uint64_t(99)); Put(handle, 8, LONG(5)); Put(handle, 0x10, entity); Put(flyer, 8, handle);
    Put(entity, 0x60, Vector{10, 20, 31}); uint8_t *link = New(0x200);
    Put(entity, kObjectFlags, kHasParent); Put(entity, kParentLink, link); Put(link, kParent, player.handle);
    g_throwStrategy = New(0x400); g_throwGadget = New(0x100);
    Put(g_throwGadget, kGadgetStrategy, g_throwStrategy); Put(g_throwStrategy, 0, base + kThrowUse);
    Put(g_throwStrategy, kThrowHeld, handle); Put(g_throwStrategy, kThrowAiming, uint8_t(1));
    g_heldGadget = [](uint8_t** h, int) -> uint8_t* { InterlockedDecrement(reinterpret_cast<volatile LONG*>(*h + 8)); return g_throwGadget; };
    g_aimThrow = [](uint8_t* s, uint8_t*, bool) { Put(s, kThrowFrom, Vector{10, 20, 31}); Put(s, kThrowSpeed, Vector{3, 12, 7}); };
    uint8_t* table = At<uint8_t*>(player.pawn, 0);
    Put(player.pawn, 0, base + kHold.table);
    LONG counted = At<LONG>(player.handle, 8);
    CHECK(g_terrainHeight(nullptr, 10, 20) == -1);  // the game's own, without a terrain
    g_wallAhead = true;
    {   // the enemy is not in the way
        AcquireSRWLockExclusive(&g_lock);
        g_people.clear();
        ReleaseSRWLockExclusive(&g_lock);
    }
    ThrowPath path;
    std::vector<Shot> throws;
    FollowThrows(player.pawn);
    CHECK(!PredictThrow(path) && g_thrown.empty());  // off
    SetThrows(true, true, false, 0.2f);
    FollowThrows(player.pawn);
    CHECK(PredictThrow(path) && path.lands && !path.somebody && path.normal[2] == 1);
    CHECK(At<LONG>(player.handle, 8) == counted);
    size_t n = path.points.size();
    if (n >= 6) printf("lands at %.2f %.2f %.2f after %.2f s\n", path.points[n - 3], path.points[n - 2], path.points[n - 1], g_inHand.lands);
    CHECK(n >= 6 && std::fabs(path.points[n - 1] - 30) < .001f && std::fabs(path.points[n - 2] - (20 + 12 * 1.5587f)) < .1f);
    // Leaves do not stop it, but a vehicle in the same layer does.
    g_leaves = true;
    FollowThrows(player.pawn);
    CHECK(PredictThrow(path) && path.lands && std::fabs(path.points[path.points.size() - 1] - 30) < .001f);
    uint8_t *car = New(64);
    Put(car, 0, uint64_t(60)); Put(car, 0x10, New(0x200)); Put(g_body, 8, car);
    Person vehicle = {};
    vehicle.kind = kVehicle; vehicle.id = 60;
    AcquireSRWLockExclusive(&g_lock);
    g_people[60] = {}; g_people[60].person = vehicle; g_people[60].time = GetTickCount64();
    ReleaseSRWLockExclusive(&g_lock);
    FollowThrows(player.pawn);
    CHECK(PredictThrow(path) && path.lands && std::fabs(path.points[path.points.size() - 2] - 26) < .001f && path.normal[1] == -1);
    AcquireSRWLockExclusive(&g_lock);
    g_people.erase(60);
    ReleaseSRWLockExclusive(&g_lock);
    g_leaves = false;
    // The rays miss the ground, but the terrain is there: a slope.
    g_wallAhead = false;
    Put(base, kTerrain, New(16));
    g_terrainHeight = [](void*, float, float y) { return 28 + (y - 20) * 0.1f; };
    FollowThrows(player.pawn);
    CHECK(PredictThrow(path) && path.lands);
    n = path.points.size();
    printf("on the slope at %.2f %.2f %.2f, normal %.2f %.2f %.2f, %s\n", path.points[n - 3], path.points[n - 2], path.points[n - 1], path.normal[0], path.normal[1], path.normal[2], g_inHand.stop);
    CHECK(std::fabs(path.points[n - 1] - (28 + (path.points[n - 2] - 20) * 0.1f)) < 0.01f && path.normal[1] < -0.09f && path.normal[2] > 0.99f);
    Put(base, kTerrain, static_cast<uint8_t*>(nullptr));
    g_wallAhead = true;
    // Somebody in the way.
    Person p = {};
    p.kind = kHuman; p.position[0] = 11.5f; p.position[1] = 26; p.position[2] = 32;
    AcquireSRWLockExclusive(&g_lock);
    g_people[50] = {}; g_people[50].person = p; g_people[50].time = GetTickCount64();
    ReleaseSRWLockExclusive(&g_lock);
    FollowThrows(player.pawn);
    CHECK(PredictThrow(path) && path.somebody && path.points[path.points.size() - 2] < 26.5f);
    AcquireSRWLockExclusive(&g_lock);
    g_people.erase(50);
    ReleaseSRWLockExclusive(&g_lock);
    FollowThrows(player.pawn);
    Throws(throws);
    CHECK(throws.empty() && g_thrown.size() == 1);
    // Let go.
    // The strategy goes on naming it for a while.
    Put(g_throwStrategy, kThrowAiming, uint8_t(0)); Put(entity, kObjectFlags, uint8_t(0));
    for (UpdateFn& f : g_flyers) f = [](uint8_t*, float, uint64_t, uint64_t) {};
    double start = Seconds();
    for (double t = 0; t < 0.6; t = Seconds() - start) {
        Put(entity, 0x60, After(l, float(t)));
        FlyerUpdate<0>(flyer, 0, 1, 0);
        FollowThrows(player.pawn);
        if (t > 0.3) Put(g_throwStrategy, kThrowHeld, base + kNoHandle);
        Sleep(10);
    }
    CHECK(!PredictThrow(path));
    Throws(throws);
    CHECK(g_thrown.size() == 1 && g_thrown[0].mine && g_thrown[0].known && g_thrown[0].table == kFlyers[0].table);
    if (g_thrown.size() == 1) printf("the throw was off by %.2f m, %d points\n", g_thrown[0].off, g_thrown[0].way.shot.count);
    CHECK(throws.size() == 1 && throws[0].count > 5 && throws[0].mine && throws[0].ended == 0 && g_thrown[0].off < 0.6f);
    for (int i = 0; i < 50; i++) { FollowThrows(player.pawn); Sleep(10); }  // it lies still
    Throws(throws);
    CHECK(throws.size() == 1 && throws[0].ended > 0 && g_thrown[0].state == Thrown::kOver);
    Sleep(250);
    Throws(throws);
    CHECK(throws.empty());
    Put(handle, 0x10, static_cast<uint8_t*>(nullptr));
    FollowThrows(player.pawn);
    CHECK(g_thrown.empty());
    // Somebody else's from far away, which is only shown when that is wanted. It explodes in the air.
    Put(handle, 0, uint64_t(100)); Put(handle, 0x10, entity);
    for (int i = 0; i < 6; i++) {
        Put(entity, 0x60, Vector{100, 100 + 0.3f * i, 40});
        FlyerUpdate<1>(flyer, 0, 1, 0);
        FollowThrows(player.pawn);
        Sleep(15);
    }
    Throws(throws);
    CHECK(throws.empty() && g_thrown.size() == 1 && !g_thrown[0].mine);
    SetThrows(false, false, true, 0.2f);
    Throws(throws);
    CHECK(throws.size() == 1 && !throws[0].mine);
    Put(handle, 0x10, static_cast<uint8_t*>(nullptr));
    FollowThrows(player.pawn);
    CHECK(g_thrown.size() == 1 && g_thrown[0].state == Thrown::kOver);
    // Throws on another way, and to the target.
    {
        InstallFlight();
        CHECK(g_throwsBend);
        static uint8_t* moves; static Vector speed;
        moves = New(64);
        static void* methods[80];
        methods[kGetVelocityIndex] = reinterpret_cast<void*>(+[](uint8_t*, Vector* out) { *out = speed; return out; });
        methods[kSetVelocityIndex] = reinterpret_cast<void*>(+[](uint8_t*, const Vector* v) { speed = *v; });
        Put(moves, 0, &methods[0]);
        g_thingOf = [](uint8_t**) { return moves; };
        g_place = [](uint8_t* e, const Vector* v, int) { Put(e, 0x60, *v); };
        const Vector hand = {10, 20, 31}, target = {13, 45, 32};
        uint64_t id = 200;
        std::vector<Vector> way;
        auto person = [&] {
            Person p = {};
            p.id = 12; p.relation = kHostile; p.health = p.maxHealth = 100;
            for (int j : {int(kHead), int(kNeck), int(kSpine2)}) { p.joints[j][0] = target.x; p.joints[j][1] = target.y; p.joints[j][2] = target.z; p.joints[j][3] = 1; }
            AcquireSRWLockExclusive(&g_lock);
            g_people[12] = {}; g_people[12].person = p; g_people[12].time = GetTickCount64(); g_target = {}; g_target.id = 12; g_target.time = GetTickCount64();
            ReleaseSRWLockExclusive(&g_lock);
        };
        auto toss = [&](Vector v, float time, bool held = true) {
            Put(handle, 0, id++); Put(handle, 0x10, entity); Put(entity, 0x60, hand);
            Put(entity, kObjectFlags, kHasParent); Put(g_throwStrategy, kThrowHeld, held ? handle : base + kNoHandle);
            BendThrows(player.pawn);
            Put(entity, kObjectFlags, uint8_t(0)); Put(g_throwStrategy, kThrowAiming, uint8_t(0));
            speed = v; way = {hand};
            for (float t = 0; t < time - 0.005f; t += 0.01f) {
                BendThrows(player.pawn);
                Vector at = At<Vector>(entity, 0x60) + speed * 0.01f; at.z -= 0.5f * kThrowGravity * 0.0001f;
                speed.z -= kThrowGravity * 0.01f;
                Put(entity, 0x60, at); way.push_back(at);
            }
            return way.back();
        };
        auto nearest = [&](Vector to) { float best = 1e9f; for (Vector v : way) best = std::min(best, Length(v, to)); return best; };
        Launch l = {hand, {3, 12, 7}};
        CHECK(Length(toss(l.speed, 0.5f), After(l, 0.5f)) < 0.05f);  // off
        Ballistics b; b.throws = true; b.speed = 2; b.gravity = 0; SetBallistics(b);
        Vector end = toss(l.speed, 0.5f), hoped = hand + l.speed * 1.0f;
        printf("a throw at twice the speed without falling ends %.2f m beside\n", Length(end, hoped)); CHECK(Length(end, hoped) < 0.3f);
        // The prediction goes the same way.
        SetThrows(true, false, false, 1); InterlockedExchange(&g_pathWorks, 1); g_wallAhead = false; Put(g_throwStrategy, kThrowAiming, uint8_t(1)); Put(entity, 0x60, hand); Put(entity, kObjectFlags, kHasParent); Put(g_throwStrategy, kThrowHeld, handle);
        ThrowPath line; FollowThrows(player.pawn); CHECK(PredictThrow(line) && line.points.size() > 60);
        if (line.points.size() > 60) { Vector p = {line.points[57], line.points[58], line.points[59]}; CHECK(std::fabs(Dot(Unit(p - hand), Unit(l.speed)) - 1) < 0.0001f); }
        SetThrows(false, false, false, 1);
        // To the target, also when the throw is too weak for it, and with another way.
        SetBallistics({});
        Aim a; a.mode = kSilentAim; a.visible = false; a.degrees = 90; SetAim(a); LONG works = InterlockedExchange(&g_aimWorks, 1);
        person(); toss({0, 20, 3}, 2); printf("a throw passes %.2f m beside the target\n", nearest(target)); CHECK(nearest(target) < 0.3f);
        person(); toss({0, 9, 3}, 2); printf("a weak one %.2f m\n", nearest(target)); CHECK(nearest(target) < 0.3f);
        b.speed = 1.5f; b.gravity = 0.5f; SetBallistics(b); person(); toss({0, 20, 3}, 2); printf("a changed one %.2f m\n", nearest(target)); CHECK(nearest(target) < 0.5f);
        // Somebody who walks one way and then the other while it is in the air.
        SetBallistics({}); person(); g_people[12].velocity[0] = 3; toss({0, 20, 3}, 0.01f);
        {
            float best = 1e9f, x = target.x;
            for (int i = 0; i < 150; i++) {
                float walks = i < 50 ? 3.0f : -4.0f;
                x += walks * 0.01f; person(); g_people[12].velocity[0] = walks; for (auto& j : g_people[12].person.joints) j[0] = x;
                BendThrows(player.pawn);
                Vector at = At<Vector>(entity, 0x60) + speed * 0.01f; at.z -= 0.5f * kThrowGravity * 0.0001f; speed.z -= kThrowGravity * 0.01f;
                Put(entity, 0x60, at); best = std::min(best, Length(at, {x, target.y, target.z}));
            }
            printf("a throw at somebody who turns around %.2f m\n", best); CHECK(best < 0.35f);
        }
        a.magic = true; SetAim(a); person(); toss({0, 20, 3}, 0.1f); CHECK(way.size() > 1 && Length(way[1], target) < 1.3f);
        a.magic = false; a.mode = kSnapAim; SetAim(a); HoldAim(false); person(); toss({0, 20, 3}, 0.02f); CHECK(speed.x == 0);
        // Only what was in the hand, and not what is put down.
        a.mode = kSilentAim; SetAim(a); std::fill(std::begin(g_candidates), std::end(g_candidates), Candidate{}); person(); toss({0, 20, 3}, 0.02f, false); CHECK(speed.x == 0);
        person(); toss({0, 2, 0}, 0.02f); CHECK(speed.x == 0);
        // A weapon that is thrown out of the hands: a CWeaponThrowStrategy names what flies.
        static uint8_t* club;
        club = New(0x1000);
        uint8_t *thrower = New(0x1000), *shown = New(0x200), *clubHandle = New(64);
        Put(thrower, 0, base + kThrowStrategyTable); Put(club, kWeaponStrategy, thrower); Put(club, 8, clubHandle); Put(clubHandle, 0x10, shown); Put(shown, kEntityShown, uint8_t(0x80));
        Put(clubHandle, 0, uint64_t(77)); Put(thrower, kThrownByWeapon, handle);
        auto realHeld = g_heldWeapon;
        g_heldWeapon = [](uint8_t** h, int) { InterlockedDecrement(reinterpret_cast<volatile LONG*>(*h + 8)); return club; };
        person(); toss({0, 20, 3}, 2, false); printf("a thrown club %.2f m\n", nearest(target)); CHECK(nearest(target) < 0.3f);
        // The weapon itself flies, and then is no longer in the hands.
        Put(thrower, kThrownByWeapon, base + kNoHandle); Put(clubHandle, 0, uint64_t(0)); Put(club, 8, handle); Put(entity, kEntityShown, uint8_t(0x80));
        person(); toss({0, 20, 3}, 0.02f, false); CHECK(speed.x == 0);  // still held
        Put(entity, 0x60, hand); BendThrows(player.pawn); g_heldWeapon = [](uint8_t** h, int) -> uint8_t* { InterlockedDecrement(reinterpret_cast<volatile LONG*>(*h + 8)); return nullptr; };
        speed = {0, 20, 3}; Put(entity, 0x60, hand + Vector{0, 1.5f, 0}); BendThrows(player.pawn); CHECK(speed.x > 0.5f);
        g_heldWeapon = [](uint8_t** h, int) -> uint8_t* { InterlockedDecrement(reinterpret_cast<volatile LONG*>(*h + 8)); return nullptr; };
        // A melee weapon as the game does it: only the method that lets go of it knows. Twice in a row with the same one.
        CHECK(At<void*>(base + kThrowStrategyTable, kWeaponThrowIndex * 8) == reinterpret_cast<void*>(&WeaponThrow));
        g_weaponThrow = [](uint8_t* strategy, uint8_t*) { uint8_t* h = At<uint8_t*>(strategy, kThrownByWeapon); Put(At<uint8_t*>(h, 0x10), kObjectFlags, uint8_t(0)); speed = {0, 20, 3}; Put(strategy, kThrownByWeapon, g_game.base + kNoHandle); };
        Put(g_throwStrategy, kThrowHeld, base + kNoHandle); Put(handle, 0, id++);
        for (uint8_t* who : {player.pawn, enemy.pawn, player.pawn}) {
            Put(entity, 0x60, hand); Put(thrower, kThrownByWeapon, handle); person();
            WeaponThrow(thrower, who);
            float best = 1e9f;
            for (int i = 0; i < 200; i++) {
                BendThrows(player.pawn);
                Vector at = At<Vector>(entity, 0x60) + speed * 0.01f; at.z -= 0.5f * kThrowGravity * 0.0001f; speed.z -= kThrowGravity * 0.01f;
                Put(entity, 0x60, at); best = std::min(best, Length(at, target));
            }
            printf("a thrown bat passes %.2f m beside\n", best);
            CHECK(who == player.pawn ? best < 0.3f : best > 1);  // somebody else's is left alone
        }
        // As the game seems to do it: an arrow that has no body of an arrow. It moves a moment after its launch.
        {
            CHECK(At<void*>(base + kRigidPush.table, kSetVelocityIndex * 8) == reinterpret_cast<void*>(&Push));
            uint8_t* arrow = New(0x1000);
            auto realRigid = g_rigidOf;
            bool ready = g_steerReady;
            g_steerReady = true; g_rigidOf = [](uint8_t*) -> uint8_t* { return nullptr; };
            for (UpdateFn& f : g_flyers) f = [](uint8_t* self, float seconds, uint64_t, uint64_t) { Put(self, kArrowAge, At<float>(self, kArrowAge) + seconds); };
            for (bool mine : {true, false}) {
                Put(handle, 0, id++); Put(entity, 0x60, hand); Put(arrow, 8, handle); Put(arrow, kArrowFlags, uint8_t(1)); Put(arrow, kArrowAge, 0.0f);
                Put(arrow, kArrowOwner, mine ? At<uint64_t>(player.handle, 0) : uint64_t(2)); person(); speed = {0, 0, 0};
                float best = 1e9f;
                for (int i = 0; i < 200; i++) {
                    if (i == 2) speed = {0, 20, 3};
                    FlyerUpdate<2>(arrow, 0.01f, 1, 0); BendThrows(player.pawn);
                    Vector at = At<Vector>(entity, 0x60) + speed * 0.01f; at.z -= 0.5f * kThrowGravity * 0.0001f; speed.z -= kThrowGravity * 0.01f;
                    Put(entity, 0x60, at); best = std::min(best, Length(at, target));
                }
                printf("a thrown shovel passes %.2f m beside\n", best);
                CHECK(mine ? best < 0.3f : best > 1);
            }
            g_steerReady = ready; g_rigidOf = realRigid;
        }
        g_heldWeapon = realHeld;
        CHECK(g_bendThrowsWork && g_throwing.size() <= 1);
        // A bad address only ends this.
        g_thingOf = [](uint8_t**) { return reinterpret_cast<uint8_t*>(uintptr_t(0x1234)); };
        person(); toss({0, 20, 3}, 0.02f); CHECK(!g_bendThrowsWork && !BallisticsWork() && g_state == LONG(State::kRunning));
        SetAim({}); InterlockedExchange(&g_aimWorks, works); g_people.clear(); g_target = {};
        SetThrows(false, false, true, 0.2f);
    }
    {   // The prediction for a melee weapon, with the game's own curve, and with the rest of its functions imitated.
        CHECK(g_meleeReady);
        Put(g_throwStrategy, kThrowAiming, uint8_t(0)); Put(g_throwStrategy, kThrowHeld, base + kNoHandle);
        static uint8_t *weapon = New(0x2000), *arrow; arrow = New(0x1000);
        static Vector walking; walking = {};
        uint8_t *strategy = New(0x1000), *values = New(0x1000), *flight = New(0x400), *curve = New(0x40), *hand = New(64), *body = New(0x200);
        Put(curve, 0, 0.0f); Put(curve, 4, 0.5f); Put(curve, 0x20, 1.0f); Put(curve, 0x24, 1.0f);
        Put(flight, kLaunchCurve + 8, curve); Put(flight, kLaunchCurve + 0x10, uint64_t(2) << 32 | 2); Put(flight, kLaunchSpeed, 20.0f); Put(flight, kLaunchFalls, -12.0f);
        Put(arrow, kArrowValues, flight); Put(arrow, kArrowDrawn, 1.0f); Put(arrow, kArrowPower, 1.0f);
        Put(hand, 0, uint64_t(77)); Put(hand, 0x10, body); Put(body, 0xC8, body);
        Put(weapon, 8, hand); Put(weapon, kWeaponStrategy, strategy); Put(weapon, kAimed, 1.0f);
        Put(strategy, 0, base + kShootsThings); Put(strategy, kLoadedThing, handle); Put(strategy, kShootsValues, values);
        Put(values, kKeepsAhead, 0.5f);
        auto realHeld = g_heldWeapon; auto realRigid = g_rigidOf; auto realThing = g_thingOf;
        g_heldWeapon = [](uint8_t** h, int) -> uint8_t* { InterlockedDecrement(reinterpret_cast<volatile LONG*>(*h + 8)); return weapon; };
        g_rigidOf = [](uint8_t*) -> uint8_t* { return nullptr; };
        g_arrowOf = [](uint8_t**) { return arrow; };
        g_skeletonOf = [](uint8_t* c, uint8_t*) { return c; };
        g_joint = [](uint8_t*, int, float* m) { m[12] = 10; m[13] = 20; m[14] = 31; };
        g_playerLook = [](uint8_t*, uint8_t*, Vector* eye, Vector* look) { *eye = {10, 20, 31.5f}; *look = {0, 1, 0}; };
        g_shiftShot = [](uint8_t*, uint8_t*, Vector* from, Vector*, float*, float*) { from->z += 1; };
        g_meetLook = [](uint8_t*, uint8_t*, Vector*, Vector* along, Vector*, Vector*) { *along = {0, 0.8f, 0.6f}; };
        static uint8_t* mover = New(0x40); static void* methods[64];
        methods[kGetVelocityIndex] = reinterpret_cast<void*>(+[](uint8_t*, Vector* out) { *out = walking; return out; });
        Put(mover, 0, methods); g_thingOf = [](uint8_t**) { return mover; };
        InterlockedExchange(&g_pathWorks, 1); SetThrows(true, false, false, 1); g_wallAhead = false;
        g_people.clear();
        Launch l; uint8_t* held = nullptr;
        CHECK(MeleeLaunch(player.pawn, held, l) && held == handle && Length(l.from, {10, 20, 32}) < 1e-3f && Length(l.speed, {0, 16, 12}) < 1e-3f && std::fabs(l.falls - 12) < 1e-3f);
        Put(arrow, kArrowDrawn, 0.0f); CHECK(MeleeLaunch(player.pawn, held, l) && std::fabs(Length(l.speed, {}) - 10) < 1e-3f); Put(arrow, kArrowDrawn, 1.0f);
        walking = {5, 4, 3}; CHECK(MeleeLaunch(player.pawn, held, l) && Length(l.speed, {0, 18, 13.5f}) < 1e-3f); walking = {};
        // It falls faster after a time, or after a distance.
        Put(flight, kArrowFalls, -20.0f); Put(flight, kArrowTime, 1e6f);
        Put(flight, kLaunchFalls, 0.0f); Put(flight, kArrowTime, 0.5f); CHECK(MeleeLaunch(player.pawn, held, l) && l.straight == 0.5f && Length(After(l, 0.5f), {10, 28, 38}) < 1e-3f && Length(After(l, 1), {10, 36, 41.5f}) < 1e-3f);
        Put(flight, kArrowByDistance, uint8_t(1)); Put(arrow, kArrowStraight, 5.0f); CHECK(MeleeLaunch(player.pawn, held, l) && std::fabs(l.straight - 0.25f) < 0.01f);
        Put(flight, kArrowByDistance, uint8_t(0)); Put(flight, kArrowTime, 1e6f); Put(flight, kLaunchFalls, -12.0f);
        // The air slows it down, as in the steps of the game's physics.
        {
            Launch d = {{1, 2, 3}, {0, 30, 10}, 0, 0.1f, 10, 0.5f};
            Vector at = d.from, v = d.speed;
            for (int i = 0; i < 15000; i++) { v.z -= (i < 1000 ? 0 : 10) * 0.0001f; v = v * (1 - 0.5f * 0.0001f); at = at + v * 0.0001f; }
            CHECK(Length(After(d, 1.5f), at) < 0.02f);
            d.damping = 1.1e-4f; Launch none = d; none.damping = 0; CHECK(Length(After(d, 1.5f), After(none, 1.5f)) < 0.02f);
        }
        // The game's own objects for it: read in the hand, or learned in the air when the body is only made then.
        {
            float damping = -1;
            CHECK(!DampingOf(handle, damping) && damping == -1);
            uint8_t *thing = New(0x400), *solid = New(0x100), *state = New(0x100), *havok = New(0x300);
            static uint8_t* moves; moves = thing;
            static void* table[64]; memcpy(table, base + kRigidPush.table, sizeof(table));
            Put(thing, 0, base + kRigidPush.table); Put(thing, kThingBody, solid); Put(solid, 0, base + 0x41cb0d8); Put(solid, kBodyState, state);
            Put(state, 0, base + kStateTable); Put(state, kStateHavok, havok); Put(havok, 0, base + kHavokBodyTable);
            auto set = [&](float value) { uint32_t bits; memcpy(&bits, &value, 4); Put(havok, kHavokDamping, uint16_t(bits >> 16)); };
            set(0.14f);
            auto imitated = g_thingOf;
            g_thingOf = [](uint8_t**) { return moves; };
            CHECK(DampingOf(handle, damping) && std::fabs(damping - 0.14f) < 0.001f);
            Put(solid, 0, base + 0x41cc600); damping = -1; CHECK(!DampingOf(handle, damping)); Put(solid, kBodyStateOther, state); CHECK(DampingOf(handle, damping) && damping > 0.1f);
            set(-1); CHECK(!DampingOf(handle, damping)); set(0.25f);
            Put(solid, 0, base + 0x41cda90); CHECK(!DampingOf(handle, damping)); Put(solid, 0, base + 0x41cb0d8);
            g_thingOf = imitated; CHECK(MeleeLaunch(player.pawn, held, l) && l.damping == 0);
            g_thingOf = [](uint8_t**) { return moves; };
            Put(At<uint8_t*>(handle, 0x10), kObjectFlags, uint8_t(0));
            CHECK(!LearnDamping(handle, At<uint64_t>(handle, 0)) && g_learned.size() == 1);
            CHECK(!LearnDamping(handle, 1));
            g_thingOf = imitated; CHECK(MeleeLaunch(player.pawn, held, l) && l.damping == 0.25f);
            g_learned.clear();
        }
        // It follows the curve down to a floor.
        g_wallAhead = true; Put(base, kPhysicsWorld, New(0x1000)); FollowThrows(player.pawn);
        ThrowPath line; CHECK(PredictThrow(line) && line.lands && std::fabs(line.points.back() - 30) < 0.01f);
        float along = line.points[line.points.size() - 2] - 20, t = along / 16;
        printf("a melee throw lands after %.2f s and %.1f m\n", t, along); CHECK(std::fabs(32 + 12 * t - 6 * t * t - 30) < 0.1f);
        // Not from the hip, not for a real arrow, not when it is off.
        Put(weapon, kAimed, 0.0f); FollowThrows(player.pawn); CHECK(!PredictThrow(line)); Put(weapon, kAimed, 1.0f);
        g_rigidOf = [](uint8_t* a) { return a; }; FollowThrows(player.pawn); CHECK(!PredictThrow(line)); g_rigidOf = [](uint8_t*) -> uint8_t* { return nullptr; };
        FollowThrows(player.pawn); CHECK(PredictThrow(line));
        // A bad address ends only this, not the prediction for the others.
        Put(strategy, kShootsValues, reinterpret_cast<uint8_t*>(uintptr_t(0x1234))); FollowThrows(player.pawn); CHECK(!PredictThrow(line) && g_pathWorks);
        g_heldWeapon = realHeld; g_rigidOf = realRigid; g_thingOf = realThing;
    }
    // A strategy that is not what it seems only ends the prediction.
    Put(g_throwGadget, kGadgetStrategy, reinterpret_cast<uint8_t*>(uintptr_t(0x1234)));
    FollowThrows(player.pawn);
    CHECK(!g_pathWorks && g_throwsWork);
    SetThrows(false, false, false, 1);
    g_thrown.clear();
    Put(base, kPhysicsWorld, world);
    Put(player.pawn, 0, table);
}

// NoClip, gravity, teleports, the map, the weather, the effects on the screen and the wingsuit, all on made-up objects. The game's functions are looked up.
static Object *t_motion, *t_input, *t_skyTold;
static int t_solid = -1, t_pulls, t_jumps, t_starts, t_stops, t_told[8];
static uint8_t t_job[0x78];
static Object* t_mark;
static Vector t_at, t_rigidSet;
static float t_least;
static void TestTravel(uint8_t* base, Fake& player, Fake& enemy) {
    Object* pawn = player.pawn;
    auto global = [&](uint32_t at, void* p) { Put(base, at, p); };
    g_ownVehicle = 0;
    // --- NoClip
    CHECK(FindNoclipFunctions());
    const auto motionOf = g_motionOf; const auto inputOf = g_inputOf; const auto place = g_place;
    g_motionOf = [](Object*, int) { return t_motion; };
    g_inputOf = [](Object*) { return t_input; };
    g_place = [](Object* e, const Vector* v, int) { t_at = *v; Put(e, 0x60, *v); };
    CHECK(Resolve(kLookOf, g_lookOf) && Resolve(kGetLook, g_getLook) && Resolve(kLocalLook, g_localLook) && Resolve(kSetLook, g_setLook) && Resolve(kTurnEntity, g_turn));
    const auto lookOf = g_lookOf; const auto getLook = g_getLook; const auto localLook = g_localLook; const auto setLook = g_setLook; const auto turn = g_turn;
    // The look is kept relative to the body, as in the game.
    static Vector t_look, t_body; t_look = {0.2f, 0, 3.0f}; t_body = {0, 0, 0};
    g_lookOf = [](Object* p) { return p; };
    g_getLook = [](Object*, Vector* out) { *out = {t_look.x, 0, t_look.z + t_body.z}; return out; };
    g_turn = [](Object*, const Vector* to) { t_body = *to; };
    g_localLook = [](Vector* out, Object**, const Vector* v) { *out = {v->x, 0, v->z - t_body.z}; return out; };
    g_setLook = [](Object*, const Vector* v) { t_look = *v; };
    uint8_t* motion = t_motion = New(0x1000); uint8_t* input = t_input = New(0x400);
    void** table = reinterpret_cast<void**>(New(0x400));
    memcpy(table, base + kSolidMethod.table, 0x300);
    Put(motion, 0, table); Put(motion, kIsSolid, uint8_t(1));
    uint8_t* state = At<uint8_t*>(pawn, kPawnState) ? At<uint8_t*>(pawn, kPawnState) : New(0x2000);
    Put(pawn, kPawnState, state); Put(state, kStateSpeed, Vector{1, 2, 3});
    Put(input, kInputPawn, pawn); Put(input, kForwardKey, 1.0f);
    auto see = [&](Vector forward) { g_sight = {}; g_sight.pawn = pawn; g_sight.time = GetTickCount64(); g_sight.from = {0, 0, 50}; g_sight.forward = forward; };
    Put(player.entity, 0x60, Vector{100, 200, 50});
    table[kSolidIndex] = reinterpret_cast<void*>(+[](Object*, bool) { t_solid = 9; });
    SetNoclip(true, 20); SteerNoclip(true, false, false, 0); see({0, 1, 0});
    FollowNoclip(pawn); CHECK(t_solid == -1 && FliesNow());  // another method is not called
    SetNoclip(false, 20); FollowNoclip(pawn); CHECK(!FliesNow());
    Sleep(30); SetNoclip(true, 20); FollowNoclip(pawn); Sleep(50); see({0, 1, 0}); FollowNoclip(pawn);
    CHECK(t_at.x == 100 && t_at.y > 200.8f && t_at.y < 202.1f && t_at.z == 50 && At<Vector>(state, kStateSpeed).z == 0);
    float y = t_at.y; SteerNoclip(false, false, false, 1); Sleep(20); see({0, 1, 0}); FollowNoclip(pawn); CHECK(t_at.y == y && t_at.x == 100);  // the menu is open
    Put(input, kForwardKey, 0.0f); SteerNoclip(true, true, true, 1); Sleep(20); see({0, 1, 0}); FollowNoclip(pawn); CHECK(t_at.x > 100.5f && t_at.z < 49.5f);
    Put(player.entity, 0x60, Vector{900, 900, 9}); SteerNoclip(true, false, false, 0); FollowNoclip(pawn); CHECK(t_at.x == 900);  // the game moved the player
    CHECK(t_body.z == 3 && t_look.z == 0 && t_look.x == 0.2f);  // the body faces where the view does
    t_look.z = 0.5f; FollowNoclip(pawn); CHECK(t_body.z == 3.5f && t_look.z == 0);
    SetNoclip(false, 20); FollowNoclip(pawn); CHECK(!FliesNow() && g_softLanding == 1);
    g_lookOf = lookOf; g_getLook = getLook; g_localLook = localLook; g_setLook = setLook; g_turn = turn;
    // --- gravity
    uint8_t *body = New(0x600), *numbers = New(0x400);
    Put(motion, kMotionBody, body); Put(body, kBodyNumbers, numbers); Put(numbers, kBodyPull, Vector{0, 0, -20});
    void** told = reinterpret_cast<void**>(New(0x200)); told[0x158 / 8] = reinterpret_cast<void*>(+[](Object*) { t_pulls++; }); Put(numbers, 0, told);
    CHECK(Is(kBodyGravityMethod, kBodyGravityIndex));
    Put(body, 0, base + kBodyGravityMethod.table);
    g_motionOf = [](Object*, int) { return t_motion; };
    uint8_t *physics = New(0x200), *holder = New(0x100), *world = New(0x100);
    Object* realPhysics = At<Object*>(base, kPhysicsWorld);
    global(kPhysicsWorld, physics); Put(physics, kWorldHolder, holder); Put(holder, kHavokWorld, world); Put(world, 0, base + kHavokWorldTable); Put(world, kHavokPull, Vector{0, 0, -9.81f});
    SetGravity(0.5f, 1, 0.25f); FollowGravity(pawn, true); FollowGravity(pawn, true);
    CHECK(GravityWorks() && std::fabs(At<Vector>(numbers, kBodyPull).z + 10) < 1e-4f && std::fabs(At<Vector>(world, kHavokPull).z + 2.4525f) < 1e-4f);
    CHECK(std::fabs(ThrowGravity() - kThrowGravity / 4) < 1e-4f && PlayersGravity() == 0.5f);
    Put(numbers, kBodyPull, Vector{0, 0, -30}); FollowGravity(pawn, true); CHECK(At<Vector>(numbers, kBodyPull).z == -15);  // the game chose another one
    SetGravity(1, 1, 1); FollowGravity(pawn, true); CHECK(At<Vector>(numbers, kBodyPull).z == -30 && At<Vector>(world, kHavokPull).z == -9.81f && ThrowGravity() == kThrowGravity && !ChangedPeople());
    Put(world, 0, uint64_t(5)); SetGravity(1, 1, 2); FollowGravity(pawn, true); CHECK(!GravityWorks() && At<Vector>(world, kHavokPull).z == -9.81f); g_pullWorks = 1; SetGravity(1, 1, 1); g_thingsNow = 1;
    // --- teleports
    CHECK(FindTravelFunctions());
    { uint8_t job[kTravelSize + 0x80]; memset(job, 0xEE, sizeof(job)); job[kTravelText] = 0; memset(job + 0x68, 0, 8); g_travelDefaults(job);
      CHECK(job[kTravelSize] == 0xEE && job[kTravelFindsGround] <= 1); }  // the game's own defaults stay inside
    const auto defaults = g_travelDefaults; const auto travel = g_travel; const auto terrain = g_terrainAt; const auto number = g_playerNumber; const auto mark = g_playersMarker; const auto outpostClass = g_outpostClass;
    g_place = [](Object* e, const Vector* v, int) { t_at = *v; Put(e, 0x60, *v); };
    g_travel = [](uint8_t* job) { memcpy(t_job, job, sizeof(t_job)); t_jumps++; };
    g_playerNumber = [](int* out, Object**) { *out = 0; return out; };
    g_playersMarker = [](int) { return t_mark; };
    const auto allocator = g_textAllocator; g_textAllocator = [](uint8_t*) -> uint8_t { return 3; };  // needs more of the game than there is here
    g_terrainAt = nullptr;
    t_mark = New(64);
    see({0, 1, 0}); TravelTo(kToMarker); FollowTravel(pawn); CHECK(t_jumps == 0 && strstr(TravelNote(), "no marker"));
    Put(t_mark, kMarkState, 1); Put(t_mark, kMarkAt, Vector{3000, 4000, 0}); Put(player.entity, 0x60, Vector{100, 200, 50});
    TravelTo(kToMarker); FollowTravel(pawn); FollowTravel(pawn);
    CHECK(t_jumps == 1 && At<uint64_t>(t_job, 0) == At<uint64_t>(player.entity, 8) && At<Vector>(t_job, kTravelTo).x == 3000 && t_job[kTravelLoads] == 1 && t_job[kTravelFindsGround] == 1 && At<uint64_t>(t_job, 0x18) == ~0ull);
    CHECK(g_softLanding == 1 && g_arrival.until); g_arrival = {};
    // Markers, objectives and outposts
    uint8_t *manager = New(0x400), *open = New(0x400); void** places = reinterpret_cast<void**>(New(64)); void** outposts = reinterpret_cast<void**>(New(64));
    Object *realManager = At<Object*>(base, kMarkers), *realOpen = At<Object*>(base, kOpenWorld);
    global(kMarkers, manager); global(kOpenWorld, open); Put(manager, kMarkerPlaces, places); Put(manager, kMarkerPlaceCount, uint64_t(4));
    auto marker = [&](uint64_t id, Vector at) { uint8_t *entry = New(64), *m = New(0x400); Put(m, kMarkerAt, at); Put(entry, 0, places[id % 4]); Put(entry, 8, id); Put(entry, 0x10, m); places[id % 4] = entry; };
    marker(5, {110, 260, 51}); marker(9, {5000, 0, 40}); marker(13, {600, 200, 45}); marker(17, {1, 1, 1});
    auto node = [&](uint64_t id, void* left, void* right) { uint8_t* n = New(64); Put(n, 0, left); Put(n, 8, right); Put(n, kTreeKey, id); return n; };
    Put(manager, kObjectiveTree + kTreeRoot, node(9, node(5, nullptr, nullptr), node(99, nullptr, nullptr)));
    static uint8_t* type = New(64); Put(type, 8, 1u);
    g_outpostClass = []() -> decltype(outpostClass()) { return reinterpret_cast<decltype(outpostClass())>(g_countersType); };  // the counters stand in
    for (int i = 0; i < 3; i++) {
        Fake* f = new Fake(200 + i, 50); outposts[i] = f->handle; Object* c = Component(f->entity, g_countersType); CHECK(c);
        Put(c, kOutpostState, i == 1 ? 2 : kOutpostHostile); Put(c, kOutpostMarker, uint64_t(i ? 77 : 13));
    }
    Put(open, kOutposts, outposts); Put(open, kOutposts + kListCount, 0x80000003u);
    CHECK(Outposts().empty()); Put(player.entity, 0x60, Vector{100, 200, 50}); FollowTravel(pawn);
    std::vector<Goal> o = Outposts(), g = Objectives();
    CHECK(o.size() == 2 && o[0].id == 202 && o[0].at[0] == 50 && o[1].id == 200 && o[1].distance == 500 && GoalsKnown());
    CHECK(g.size() == 2 && g[0].id == 5 && g[1].id == 9);
    TravelTo(kToGoal, 5); FollowTravel(pawn); CHECK(t_jumps == 1 && t_at.x == 110 && std::fabs(t_at.z - 51.3f) < 1e-4f);  // near: at once
    TravelTo(kToGoal, 200); FollowTravel(pawn); CHECK(t_jumps == 2 && At<Vector>(t_job, kTravelTo).x == 600 && t_job[kTravelFindsGround] == 0);
    TravelTo(kToGoal, 12345); FollowTravel(pawn); CHECK(t_jumps == 2);
    Put(t_mark, kMarkOn, uint64_t(9)); TravelTo(kToMarker); FollowTravel(pawn); CHECK(t_jumps == 3 && At<Vector>(t_job, kTravelTo).x == 5000 && !g_arrival.until);
    // Below the ground after the jump
    g_terrainAt = [](void*, float, float) { return 80.0f; }; Object* realTerrain = At<Object*>(base, kTerrain); global(kTerrain, New(64));
    g_arrival = {{100, 200, 0}, GetTickCount64() + 5000, GetTickCount64() - 1000}; Put(player.entity, 0x60, Vector{105, 200, 20}); FollowTravel(pawn); CHECK(t_at.z == 80.5f); g_arrival = {};
    global(kTerrain, realTerrain); g_terrainAt = nullptr;
    // Where the player looks
    const auto ray = g_castRay; const auto filter = g_makeFilter; const auto physicsOf = g_physicsOf; const auto dropHits = g_dropHits; const auto dropFilter = g_dropFilter;
    g_physicsOf = [](Object*, int) -> decltype(physicsOf(nullptr, 0)) { return nullptr; };
    g_makeFilter = [](void* f, unsigned, int) -> void* { return f; };
    g_dropHits = [](void*) {}; g_dropFilter = [](void*) {};
    static uint8_t* hit = New(kHitSize * 2); Put(hit, 0, Vector{0, 90, 50}); Put(hit, kHitSize, Vector{0, 30, 50});
    g_castRay = [](uint8_t*, const Vector*, const Vector*, Hits* h, void*, uint8_t*, int) { h->first = hit; h->count = 2; };
    Put(player.entity, 0x60, Vector{5, 5, 50}); see({0, 1, 0}); TravelTo(kToCrosshair); FollowTravel(pawn); CHECK(t_jumps == 3 && std::fabs(t_at.y - 29.4f) < 0.01f && t_at.x == 0);
    g_castRay = [](uint8_t*, const Vector*, const Vector*, Hits* h, void*, uint8_t*, int) { h->count = 0; };
    TravelTo(kToCrosshair); FollowTravel(pawn); CHECK(strstr(TravelNote(), "nothing within"));
    g_castRay = ray; g_makeFilter = filter; g_physicsOf = physicsOf; g_dropHits = dropHits; g_dropFilter = dropFilter;
    // Fast travel
    Object* realStep = At<Object*>(base, kMapStep.table); global(kMapStep.table, base + kMapStep.function);  // the game fills this in when it starts
    uint8_t* pause = New(0x400); Object* realPause = At<Object*>(base, kPauseService); global(kPauseService, pause);
    AllowFastTravel(true); FollowTravel(pawn); CHECK(pause[0x16C] == 1 && pause[0x16D] == 1 && pause[0x16B] == 0 && pause[0x16E] == 0); 
    // A place on the map
    CHECK(g_mapPickWorks && At<void*>(base, kMapStep.table) == reinterpret_cast<void*>(&MapStep));
    static uint8_t *page, *buttons; static int t_steps, t_shown, t_set, t_left; page = New(0x1400); buttons = New(kButtonSize * 3); static uint8_t *busy; busy = New(64);
    Object *realStore = At<Object*>(base, kStore), *realTexts = At<Object*>(base, kGameTexts); global(kStore, New(64)); global(kGameTexts, New(64));
    for (int at : kMapBusy) Put(page, at, busy);
    g_mapStep = [](Object*, int) -> uint64_t { t_steps++; return 7; };
    g_mapCursor = [](Object*, Vector* out) { *out = {3000, 3100, 60}; return out; };
    g_storeLocks = g_storeFrees = g_storeWrites = g_storeWritten = [](Object*, Object*) {};
    g_storeReads = [](Object*, Object* v) -> uint8_t* { return v; };
    g_storeFinds = [](Object*, const void*) -> Object* { return busy; };
    g_storeTells = [](Object*, const void*, void*) {};
    g_questionStarts = g_questionEnds = [](uint8_t*) {};
    g_gameText = [](Object*, void* out, int, const void*, bool) { return out; };
    static uint8_t* t_base; t_base = base;
    g_mapButtons = [](Object*, uint8_t* q, const uint8_t*) {
        Put(buttons, kButtonCall, t_base + kMapByAir.at); Put(buttons, kButtonSize + kButtonCall, t_base + kMapByLand.at); Put(buttons, 2 * kButtonSize + kButtonCall, uint64_t(77));
        Put(q, kButtons, buttons); Put(q, kButtons + kListCount, 0x80000003u);
    };
    g_setQuestion = [](uint8_t*, const uint8_t*) { t_set++; };
    g_showQuestion = [](Object* at, const uint8_t* on) { CHECK(at == page + kMapQuestion); t_shown = *on; };
    g_leaveMap = [](Object*, int) { t_left++; };
    CHECK(MapStep(page, 0) == 7 && t_set == 0 && MapIsOpen());
    page[kMapPressed] = 1; Put(page, kMapHovered, page); MapStep(page, 0); CHECK(t_set == 0 && page[kMapPressed] == 1);  // a settlement stays the game's
    Put(page, kMapHovered, nullptr); busy[0] = 1; MapStep(page, 0); CHECK(t_set == 0); busy[0] = 0;
    MapStep(page, 3); CHECK(t_set == 0);  // not a frame
    MapStep(page, 0); CHECK(t_set == 1 && t_shown == 1 && page[kMapPressed] == 0 && At<uint64_t>(buttons, 2 * kButtonSize + kButtonCall) == 77);
    MapStep(page, 0); CHECK(t_set == 1 && t_left == 0);
    const int jumps = t_jumps;
    At<void (*)(Object*)>(buttons, kButtonSize + kButtonCall)(page); CHECK(t_shown == 0); MapStep(page, 0); CHECK(t_left == 1);
    FollowTravel(pawn); CHECK(t_jumps == jumps);  // the map is still open
    Sleep(330); FollowTravel(pawn); CHECK(t_jumps == jumps + 1 && At<Vector>(t_job, kTravelTo).x == 3000 && t_job[kTravelFindsGround] == 1); g_arrival = {};
    page[kMapPressed] = 1; MapStep(page, 0); At<void (*)(Object*)>(buttons, kButtonCall)(page); MapStep(page, 0); Sleep(330); FollowTravel(pawn);
    CHECK(t_jumps == jumps + 2 && At<Vector>(t_job, kTravelTo).z == 310 && t_job[kTravelFindsGround] == 0);  // by air
    AllowFastTravel(false); page[kMapPressed] = 1; MapStep(page, 0); CHECK(t_set == 2 && page[kMapPressed] == 1);
    global(kStore, realStore); global(kGameTexts, realTexts); global(kMapStep.table, realStep);
    g_travelWhere = kNoTravel;
    AllowFastTravel(false);
    pause[0x16C] = 0; FollowTravel(pawn); CHECK(pause[0x16C] == 0); global(kPauseService, realPause);
    CHECK(TravelWorks()); Put(open, kOutposts, uint64_t(0x1234)); g_goalsRead = 0; Outposts(); FollowTravel(pawn); CHECK(!TravelWorks() && g_state != -1); g_travelWorks = 1;
    global(kMarkers, realManager); global(kOpenWorld, realOpen);
    g_travelDefaults = defaults; g_textAllocator = allocator; g_travel = travel; g_terrainAt = terrain; g_playerNumber = number; g_playersMarker = mark; g_outpostClass = outpostClass; InterlockedExchange(&g_travelOn, 0);
    // --- the map
    SetMapFile(GetModuleHandleA(nullptr)); g_mapFile += std::to_wstring(__rdtsc()); DeleteFileW(g_mapFile.c_str());
    uint8_t* fog = New(kFogBits + kFogSize + 16); Object* realFog = At<Object*>(base, kFogOfWar); global(kFogOfWar, fog);
    fog[kFogBits + 77] = 0x5A;
    SetMapRevealed(true); FollowMap(); CHECK(MapWorks() && fog[kFogBits] == 0xFF && fog[kFogBits + kFogSize - 1] == 0xFF && fog[kFogBits + kFogSize] == 0 && fog[kFogBits - 1] == 0);
    Sleep(520); FollowMap(); SetMapRevealed(false); Sleep(520); FollowMap(); CHECK(fog[kFogBits] == 0 && fog[kFogBits + 77] == 0x5A);
    memset(fog + kFogBits, 0xFF, kFogSize); SetMapRevealed(true); Sleep(520); FollowMap(); CHECK(ReadMapFile()[9] == 0x5A0000000000ull);  // the copy is not replaced by an uncovered one
    SetMapRevealed(false); g_mapWas = 0; DeleteFileW(g_mapFile.c_str()); global(kFogOfWar, realFog);
    // --- weather
    uint8_t *look = New(0x2000), *lookHolder = New(64); Object* realLook = At<Object*>(base, kWorldLook); global(kWorldLook, lookHolder); Put(lookHolder, 0x10, look);
    SetWeather(kStormyWeather, 0.7f); void** sky = reinterpret_cast<void**>(New(128));
    sky[kSkyStarts] = reinterpret_cast<void*>(+[](Object*, float s) { t_told[6] += s == 4; }); sky[kSkyStops] = reinterpret_cast<void*>(+[](Object*, float s) { t_told[7] += s == 4; });
    Put(look, kStormSky, sky); FollowStorm();  // the game's own functions, on the made-up object
    CHECK(WeatherWorks() && g_startStorm && g_stopStorm && std::fabs(At<float>(look, kStorm) - 0.7f) < 1e-4f && At<float>(look, kStormTo) == 1 && t_told[6] == 1);
    SetWeather(kClearWeather, 0); FollowStorm(); CHECK(WeatherWorks() && At<float>(look, kStormTo) == 0 && t_told[7] == 1);
    SetWeather(kGamesWeather, 0); FollowStorm(); CHECK(t_told[7] == 1 && g_stormSet == 0);
    Put(look, kStorm, 55.0f); SetWeather(kStormyWeather, 1); Sleep(1); FollowStorm(); CHECK(!WeatherWorks()); g_weatherWorks = 1; SetWeather(0, 0); g_stormSet = 0; global(kWorldLook, realLook);
    // --- effects on the screen
    InstallEffects(); CHECK(EffectsWork() && At<void*>(base + kEffectsStep.table, kEffectsStepIndex * 8) == reinterpret_cast<void*>(&EffectsStep));
    const auto step = g_effectsStep; g_effectsStep = [](Object*, float) {};
    uint8_t *effects = New(kEffectSize * kEffectCount), *shown = New(256), *group = New(256), *clip = New(0x400), *other = New(0x400);
    uint8_t *post = New(0x400), *entry = New(64); Put(post, kEffectPlayers, entry); Put(post, kEffectPlayers + kListCount, 0x80000001u); Put(entry, 8, effects);
    Put(effects + 3 * kEffectSize, kEffectShown, shown); Put(group, kPartAbove, shown); Put(clip, kPartAbove, group); EffectsStep(post, 0.01f);
    auto burn = [&](uint8_t* c) {  // the game's own function for burned colors, which multiplies with the weight
        Put(c, kClipWeight, 0.5f); Put(c, 0xC0, 0.8f);
        reinterpret_cast<WeighFn>(At<void*>(base + kClipWeigh[1].table, kClipWeighIndex * 8))(c, nullptr, 0);
        return At<float>(c, 0xC0);
    };
    CHECK(burn(clip) == 0.4f && burn(other) == 0.4f);
    SetEffectsOff(true); CHECK(burn(clip) == 0 && burn(clip) == 0 && burn(other) == 0.4f);  // again with a new weight, and one of a cutscene
    static int started, stopped; const ClipFn start = g_startLight[0], stop = g_stopLight[0];
    g_startLight[0] = [](Object*, Object*) { started++; }; g_stopLight[0] = [](Object*, Object*) { stopped++; };
    auto call = [&](const Method& m, int index, uint8_t* c) { reinterpret_cast<ClipFn>(At<void*>(base + m.table, index * 8))(c, nullptr); };
    call(kLightStart[0], kLightStartIndex, clip); CHECK(started == 0); SetEffectsOff(false);
    call(kLightStop[0], kLightStopIndex, clip); CHECK(stopped == 0);
    call(kLightStart[0], kLightStartIndex, clip); SetEffectsOff(true); call(kLightStop[0], kLightStopIndex, clip); CHECK(started == 1 && stopped == 1);  // was running when it was switched on
    call(kLightStart[0], kLightStartIndex, other); call(kLightStop[0], kLightStopIndex, other); CHECK(started == 2 && stopped == 2);
    Put(entry, 8, uint64_t(0x1234)); CHECK(burn(clip) == 0.4f); SetEffectsOff(false); CHECK(burn(clip) == 0.4f);
    g_startLight[0] = start; g_stopLight[0] = stop; g_effectsStep = step; g_effects = nullptr;
    // --- the wingsuit
    InstallWings(); CHECK(WingsWork() && At<void*>(base + kWingStep.table, kWingStepIndex * 8) == reinterpret_cast<void*>(&WingStep));
    const auto wing = g_wingStep; static uint8_t* rigid; rigid = New(0x400); static uint8_t* flight; flight = New(0x800); uint8_t* time = New(64); Put(time, 8, 0.1f);
    void** moves = reinterpret_cast<void**>(New(0x100)); moves[kSetRigidSpeedIndex] = reinterpret_cast<void*>(+[](Object* m, const float* v) { t_rigidSet = {v[0], v[1], v[2]}; memcpy(m + kRigidSpeed - kRigidMotion, v, 12); });
    Put(rigid, kRigidMotion, moves); Put(flight, kWingBody, rigid);
    const Vector where = At<Vector>(player.entity, 0x60); AcquireSRWLockExclusive(&g_lock); memcpy(&g_playerPosition, &where, 12); g_playerTime = GetTickCount64(); ReleaseSRWLockExclusive(&g_lock); Put(rigid, kRigidPlace, where);
    uint8_t* set = flight + kWingSettings; Put(set, kWingMost, 40.0f); Put(set, kWingPitch, 0.8f); Put(set, kWingSink, -5.0f); Put(set, kWingRollTurn, 2.0f); Put(set, kWingPitchBack, 3.0f);
    Put(flight, kWingState, kWingFlies); Put(flight, kWingSpeed, 10.0f);
    g_wingStep = [](Object* b, Object*, uint64_t, uint64_t) { t_least = At<float>(b, kWingSpeed); Put(rigid, kRigidSpeed, Vector{0, 20, -1}); };
    Wings w; w.on = true; w.most = 54.54f; w.cruise = 30; w.turn = 2; SetWings(w);
    WingStep(flight, time, 0, 0);
    CHECK(At<float>(set, kWingRollTurn) == 4 && At<float>(set, kWingPitchBack) == 0 && set[kWingPitchUp] == 1 && std::fabs(At<float>(set, kWingMost) - 27.27f) < 0.1f && At<float>(set, kWingSink) == 0);
    CHECK(t_least > 10.5f && t_least < 11 && std::fabs(t_rigidSet.y - 40) < 0.1f && std::fabs(WingSpeed() - 40.05f) < 0.2f);
    WingStep(flight, time, 0, 0); CHECK(At<float>(set, kWingRollTurn) == 4);  // not twice
    SetWings({}); WingStep(flight, time, 0, 0); CHECK(At<float>(set, kWingRollTurn) == 2 && At<float>(set, kWingMost) == 40 && At<float>(set, kWingSink) == -5);
    SetWings(w); Put(rigid, kRigidPlace, Vector{9999, 0, 0}); t_rigidSet = {}; WingStep(flight, time, 0, 0); CHECK(t_rigidSet.y == 0 && WingsWork());  // somebody else's
    SetWings({}); g_wingStep = wing;
    global(kPhysicsWorld, realPhysics); g_motionOf = motionOf; g_inputOf = inputOf; g_place = place; g_sight = {}; InterlockedExchange(&g_softLanding, 0);
}

int main(int argc, char** argv) {
    setvbuf(stdout, nullptr, _IONBF, 0);
    uint8_t* base = argc > 1 ? reinterpret_cast<uint8_t*>(LoadLibraryExA(argv[1], nullptr, DONT_RESOLVE_DLL_REFERENCES)) : nullptr;
    if (!base) { printf("could not load the game's file, error %lu\n", GetLastError()); return 1; }
    StartGuard();
    CHECK(Bind(base));
    g_graphicType = g_game.graphicClass(); g_countersType = g_game.countersClass(); g_agentType = g_game.agentClass();
    for (uint8_t* t : {g_graphicType, g_countersType, g_agentType}) printf("class %s, depth %u\n", At<char*>(t, 0), At<uint32_t>(t, 8));
    CHECK(Install());
    void** slot = reinterpret_cast<void**>(base + kUpdates[0].method.table) + kUpdates[0].index;
    CHECK(*slot == reinterpret_cast<void*>(kDetours[0]));
    for (int i = 0; i < kUpdateCount; i++) CHECK(At<void*>(base + kUpdates[i].method.table, kUpdates[i].index * 8) == reinterpret_cast<void*>(kDetours[i]));

    // The skeleton: sorted name -> index pairs, then a flag and a 32 byte transform for each bone.
    uint8_t* skeleton = New(0x1000);
    g_skeletonNow = skeleton;
    struct Pair { uint32_t name; int index; }* names = reinterpret_cast<Pair*>(New(4096));
    for (int i = 0; i < kJoints; i++) names[i] = {kBones[i], i};
    for (int i = 0; i < kJoints; i++) for (int k = i + 1; k < kJoints; k++) if (names[k].name < names[i].name) std::swap(names[i], names[k]);
    Put(skeleton, 0xD8, names); Put(skeleton, 0xE4, uint32_t(kJoints)); Put(skeleton, 0x2C, uint32_t(kJoints));
    for (uint32_t i = 0; i < uint32_t(kJoints); i++) {
        uint32_t name = kBones[i];
        CHECK(g_game.boneIndex(skeleton, &name) == int(i));
    }
    uint32_t unknown = 12345;
    CHECK(g_game.boneIndex(skeleton, &unknown) == -1);

    Fake player(1, 10), enemy(2, 13);
    // Relations: the player is in the enemy's list for "neutral".
    uint8_t* relations = enemy.agent + 0x298;
    Put(relations, 0, base + kPersonRelations.table);
    void** entry = reinterpret_cast<void**>(New(64));
    entry[0] = player.handle;
    Put(relations, 0x214, 1u); Put(relations, 0x1c0 + 2 * 16, entry); Put(relations, 0x1c8 + 2 * 16 + 4, 1u);
    Object* p = player.handle;
    CHECK(g_game.relationship(relations, &p) == kNeutral);

    g_wanted = 1; g_state = LONG(State::kRunning);
    AfterPlayer(player.pawn);
    CHECK(g_player == player.handle && At<LONG>(player.handle, 8) == 2);
    Put(skeleton, 0xE4, 0u);  // no bones yet
    AfterAi(enemy.pawn, kHuman);
    std::vector<Person> people;
    Snapshot(people);
    CHECK(people.size() == 1 && people[0].id == 2 && people[0].health == 75 && people[0].maxHealth == 100);
    CHECK(people.size() == 1 && people[0].relation == kNeutral && people[0].distance == 3 && !people[0].skeleton);
    CHECK(At<LONG>(player.handle, 8) == 2);

    Put(skeleton, 0xE4, uint32_t(kJoints));
    // Bit 8 of a flag would mean that the game still has to work the transform out.
    uint8_t *flags = New(4096), *poses = New(4096);
    for (int i = 0; i < kJoints; i++) {
        Put(poses + i * 32, 0x10, 0.5f); Put(poses + i * 32, 0x14, 0.0f); Put(poses + i * 32, 0x18, 0.1f * i);
    }
    Put(skeleton, 0xA8, poses); Put(skeleton, 0xB0, flags);
    AfterAi(enemy.pawn, kHuman);
    Snapshot(people);
    CHECK(g_state == LONG(State::kRunning));
    CHECK(people.size() == 1 && people[0].skeleton);
    if (people.size() == 1) printf("head at %.2f %.2f %.2f\n", people[0].joints[kHead][0], people[0].joints[kHead][1], people[0].joints[kHead][2]);
    CHECK(people.size() == 1 && std::fabs(people[0].joints[kHead][0] - 13) < .001f && std::fabs(people[0].joints[kHead][1] - 20.5f) < .001f &&
          std::fabs(people[0].joints[kHead][2] - 30.5f) < .001f);

    // The game's own function wakes a model that was off the screen, but only while people are to be kept drawn.
    CHECK(At<int>(enemy.graphic, kGraphicAwake) == 0);
    enemy.graphic[0x10] = 2 << 2;  // already in the game's list of what is updated, which is not there in this test
    KeepDrawn({PlaceOf(people[0])});
    AfterAi(enemy.pawn, kHuman);
    CHECK(At<int>(enemy.graphic, kGraphicAwake) == 60 && (enemy.graphic[kGraphicChanged] & kPlaceChanged) && (enemy.graphic[0x112] & 4));
    Put(enemy.graphic, kGraphicAwake, 5);
    AfterAi(enemy.pawn, kHuman);
    CHECK(At<int>(enemy.graphic, kGraphicAwake) == 60);
    KeepDrawn({});
    Put(enemy.graphic, kGraphicAwake, 5);
    AfterAi(enemy.pawn, kHuman);
    CHECK(At<int>(enemy.graphic, kGraphicAwake) == 5 && g_state == LONG(State::kRunning));

    TestNames(base, enemy);
    TestFarHidden(base);
    TestHidden(base);
    TestAnimalAndVehicle(base, player, poses);
    TestCheats(base, player, enemy);
    TestTracers(base, player, enemy);
    TestView(base, player);
    TestGrip();
    // The player's own body is only there while the game does not show the arms.
    uint8_t* state = New(0x1000);
    Put(player.pawn, kPawnState, state);
    InterlockedExchange(&g_wanted, 1);
    for (int arms = 1; arms >= 0; arms--) {
        Put(state, kArmsShown, uint8_t(arms));
        AfterPlayer(player.pawn);
        std::vector<Person> all;
        Snapshot(all);
        int found = 0;
        for (const Person& p : all) found += p.self && p.id == 1;
        CHECK(FirstPerson() == (arms == 1) && found == 1 - arms);
    }
    Put(state, kArmsShown, uint8_t(1));
    AfterPlayer(player.pawn);

    Put(enemy.health, 0x18, 0.0f);
    AfterAi(enemy.pawn, kHuman);
    Snapshot(people);
    CHECK(people.empty());

    Put(enemy.health, 0x18, 50.0f);
    Put(enemy.graphic, 0, uint64_t(0x1234));  // a broken object must only end this feature
    AfterAi(enemy.pawn, kHuman);
    CHECK(g_state == LONG(State::kStopped));
    TestAim(base, player, enemy);
    TestSpin(base, player);
    TestThrows(base, player, enemy);
    TestDamage(base, player, enemy);
    TestReticle(base);
    TestHudColors(base);
    TestHud(base);
    TestBlur(base);
    TestClock(base);
    TestBurning(base);
    TestAura(base, player, enemy);
    TestDummy(base, player);
    TestSpawner(base, player);
    TestToughVehicle(base, player);
    TestClassics(base, player, enemy);
    TestMoves(base, player, enemy.pawn);
    TestTravel(base, player, enemy);
    printf(g_bad ? "%d FAILED\n" : "all ok\n", g_bad);
    return g_bad;
}

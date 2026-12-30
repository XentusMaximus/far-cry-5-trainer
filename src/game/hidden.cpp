// Keeps people behind walls drawn, which the game would leave out. Its own settings can switch that off for
// everything. Two of its jobs decide about single objects: one for all objects of a view, and one for the boxes of
// far away stand-ins. They are corrected too, for what the settings do not reach.
#include "internal.h"
#include "bound.h"
#include "perf.h"
#include "cheats/internal.h"

#include <algorithm>
#include <cmath>
#include <cstddef>

namespace entities {

using JobFn = void (*)(Object* job);

JobFn g_hiddenTest, g_farTest;
bool g_keepTried, g_farTried;
SRWLOCK g_keepLock = SRWLOCK_INIT;
std::vector<Place> g_keep;
ULONGLONG g_keepTime;
volatile LONG g_kept, g_keeping;

struct Box { float low[3], high[3]; };

// For the far away stand-ins. The job's inputs and outputs are one list; the number before it says how many of each kind there are.
void MarkAsSeen(Object* job) {
    Object* args = job + 0x50;
    uint32_t counts = At<uint32_t>(args, 0);
    uint32_t before = (counts & 31) + (counts >> 5 & 31) + (counts >> 10 & 31);
    const Box* boxes = At<const Box*>(args, 8 + 8);
    uint8_t* hidden = At<uint8_t*>(args, 8 + 8 * before);
    uint32_t count = At<uint32_t>(args, 8 + 8 * (before + (counts >> 15 & 31)));
    if (!boxes || !hidden || count > 100000) return;
    for (uint32_t i = 0; i < count; i++) {
        if (!hidden[i]) continue;
        const Box& b = boxes[i];
        for (const Place& p : g_keep)
            if (b.low[0] < p.high[0] && b.high[0] > p.low[0] && b.low[1] < p.high[1] && b.high[1] > p.low[1] && b.low[2] < p.high[2] &&
                b.high[2] > p.low[2]) {
                hidden[i] = 0;
                break;
            }
    }
}

// What the job for all objects works on: one for each part of the scene in each view. Only what is used here.
struct Item {
    uint8_t view[0x20];       // its planes, the camera and how far things are drawn
    const Object* lists[2];   // 0x20: things with a ball around them and maybe a box, and things with only a box
    uint32_t counts[2];       // 0x30
    uint8_t more[4];
    uint32_t volumes;         // 0x3C: how many volumes hide everything that is wholly inside of them
    uint8_t others[0x24];
    bool leavesOut;           // 0x64: whether things behind others are left out
    uint8_t buffer[0x0B];
    float smallest[3];        // 0x70: what looks smaller is left out, for three kinds of things
    uint8_t rest[0xC];
    uint32_t* found;          // 0x88: how many are to be drawn, and their numbers
    uint32_t* numbers;
};
static_assert(sizeof(Item) == 0x98 && offsetof(Item, volumes) == 0x3C && offsetof(Item, leavesOut) == 0x64 && offsetof(Item, smallest) == 0x70 && offsetof(Item, found) == 0x88, "layout of the game");
constexpr int kThing = 0x40, kThingBox = 0x10, kThingFarthest = 0x28, kThingFlags = 0x2C;  // a ball or nothing, a box, and the number with flags above
constexpr uint32_t kHasBox = 0x80000000;

// The person that something is at, or -1. What is much larger, such as a house, is not a part of them.
int PersonAt(const std::vector<Place>& people, const Object* thing, bool ball) {
    Box b;
    if (ball && !(At<uint32_t>(thing, kThingFlags) & kHasBox)) {
        const float radius = At<float>(thing, 0xC);
        for (int i = 0; i < 3; i++) b.low[i] = At<float>(thing, i * 4) - radius, b.high[i] = At<float>(thing, i * 4) + radius;
    } else {
        b = At<Box>(thing, kThingBox);
    }
    for (size_t k = 0; k < people.size(); k++) {
        const Place& p = people[k];
        bool at = true;
        for (int i = 0; i < 3 && at; i++) {
            const float most = 4 * (p.high[i] - p.low[i]) + 4;
            at = b.low[i] < p.high[i] && b.high[i] > p.low[i] && b.high[i] - b.low[i] < most;
        }
        if (at) return int(k);
    }
    return -1;
}

// Asks the game's own test again, but only about the people and without leaving out what is behind something,
// small or far away. So what is outside of the view is still not drawn.
void AddPeople(Item& item) {
    thread_local std::vector<Object> things[2];
    thread_local std::vector<uint32_t> numbers;
    Item again = item;
    uint32_t count = 0;
    for (int kind = 0; kind < 2; kind++) {
        things[kind].clear();
        for (uint32_t i = 0; i < item.counts[kind]; i++) {
            const Object* thing = item.lists[kind] + size_t(i) * kThing;
            if (PersonAt(g_keep, thing, kind == 0) < 0) continue;
            things[kind].insert(things[kind].end(), thing, thing + kThing);
            const float everywhere = 1e9f;  // small things are otherwise left out far away
            memcpy(&things[kind][things[kind].size() - kThing + kThingFarthest], &everywhere, sizeof(everywhere));
        }
        again.lists[kind] = things[kind].data();
        again.counts[kind] = uint32_t(things[kind].size() / kThing);
        count += again.counts[kind];
    }
    if (!count) return;
    numbers.resize(count);
    uint32_t found = 0, one = 1;
    again.leavesOut = false;
    again.volumes = 0;
    for (float& size : again.smallest) size = -1;
    again.found = &found;
    again.numbers = numbers.data();
    struct { uint8_t head[0x50]; uint64_t counts; uint32_t* items; Item* item; } job = {{}, 2, &one, &again};
    g_hiddenTest(reinterpret_cast<Object*>(&job));

    const uint32_t before = *item.found, most = item.counts[0] + item.counts[1];
    uint32_t now = before;
    for (uint32_t i = 0; i < found && now < most; i++)
        if (std::find(item.numbers, item.numbers + before, numbers[i]) == item.numbers + before) item.numbers[now++] = numbers[i];
    *item.found = now;
    perf::Kept(int(now - before));
    if (now > before && !InterlockedExchange(&g_kept, 1)) Log("Visuals: the game now also draws people behind walls, first %u parts", now - before);
}

// Does something about the finished job while there are people to keep.
template <typename Work>
void Correct(Object* job, Work work) {
    if (!g_wanted) return;
    AcquireSRWLockShared(&g_keepLock);
    if (!g_keep.empty() && GetTickCount64() - g_keepTime < 500) {
        auto call = [&] { work(job); };
        if (!Guarded(call)) {
            static volatile LONG logged;
            if (!InterlockedExchange(&logged, 1)) Log("Visuals: a hidden test has another layout than expected");
        }
    }
    ReleaseSRWLockShared(&g_keepLock);
}

// The first input says how many items follow as the other inputs.
void AddToAll(Object* job) {
    Object* args = job + 0x50;
    const uint32_t count = *At<uint32_t*>(args, 8);
    for (uint32_t i = 0; i < count && i < 31; i++) {
        Item* item = At<Item*>(args, 16 + 8 * i);
        if (uint64_t(item->counts[0]) + item->counts[1] > 1000000) continue;
        AddPeople(*item);
    }
}

void HiddenTest(Object* job) {
    g_hiddenTest(job);
    Correct(job, AddToAll);
}

void FarTest(Object* job) {
    g_farTest(job);
    Correct(job, MarkAsSeen);
}

// The game fills in its pointers when it first runs the jobs, so this is tried until then.
void HookJob(const char* name, uint32_t at, const Function& start, const Function& body, JobFn ours, JobFn& original, bool& tried) {
    if (tried) return;
    void** pointer = reinterpret_cast<void**>(g_game.base + at);
    void* now = *pointer;
    if (!now) return;
    tried = true;
    JobFn expected = nullptr, code = nullptr;
    auto matches = [](const Function& f, JobFn& out) {
        out = reinterpret_cast<JobFn>(g_game.base + f.at);
        return Begins(f);
    };
    if (!matches(start, expected) || !matches(body, code) || now != reinterpret_cast<void*>(expected)) {
        Log("Visuals: the hidden test for %s is not what was expected, so people fully behind walls may have no chams", name);
        return;
    }
    original = expected;
    InterlockedExchangePointer(pointer, reinterpret_cast<void*>(ours));
    Log("Visuals: hooked the hidden test for %s", name);
}

void HookHiddenTest() {
    HookJob("objects", kHiddenTestPointer, kHiddenTest, kHiddenTestBody, &HiddenTest, g_hiddenTest, g_keepTried);
    HookJob("stand-ins", kFarTestPointer, kFarTest, kFarTestBody, &FarTest, g_farTest, g_farTried);
}

// Switches the game's own hiding off and later back to what it was. There are settings for the screen and general
// ones, which are often the same. The game may load others at any time, so this looks at them again in every frame.
void SwitchHiding(bool off) {
    struct Changed { Object* settings; int before[2]; };
    static Changed changed[2];
    static bool failed, logged;
    if (failed || Status() != State::kRunning) return;
    auto change = [&] {
        Object* found[2] = {At<Object*>(g_game.base, kDrawSettings), nullptr};
        Object* screens = At<Object*>(g_game.base, kScreens);
        Object* screen = screens ? At<Object*>(screens, kMainScreen) : nullptr;
        if (screen) found[1] = At<Object*>(screen, kScreenSettings);
        if (found[1] == found[0] || (found[0] && found[1] && At<uint64_t>(found[0], 0) != At<uint64_t>(found[1], 0))) found[1] = nullptr;
        for (int k = 0; k < 2; k++) {
            Changed& c = changed[k];
            if (c.settings != found[k]) c.settings = nullptr;  // the old ones may be gone
            if (!found[k] || (!off && !c.settings)) continue;
            int* values[2] = {reinterpret_cast<int*>(found[k] + kNoVolumes), reinterpret_cast<int*>(found[k] + kNoOcclusion)};
            if (!c.settings) {
                for (int* v : values) failed = failed || (*v != 0 && *v != 1);
                for (const Function& f : kReadsSettings) failed = failed || !Begins(f);
                if (failed) return;
                c = {found[k], {*values[0], *values[1]}};
                if (!logged || k) Log("Visuals: switched off the game's hiding in the %s settings, was %d %d", k ? "screen's own" : "general", c.before[0], c.before[1]);
                logged = true;
            }
            // The volumes can hide whole areas, whose things never come to the test. What is behind something else is
            // still left out, only the people are added again. Without that, the game draws all of it.
            for (int i = 0; i < 2; i++) *values[i] = off && !(i == 1 && g_hiddenTest && bound::wanted) ? 1 : c.before[i];
            if (!off) c.settings = nullptr;
        }
    };
    if (!Guarded(change)) failed = true;
    if (failed) Log("Visuals: the game's settings for hiding are not what was expected");
}

// The model of somebody who was not on the screen for a second stays where it was last, which can be far from where
// they are now, and in an old pose. So the game is told that they are needed, as it does itself when they come into view.
void KeepAwake(Object* entity, Object* graphic) {
    static JobFn wake;
    static volatile LONG tried, failed;
    if (!g_keeping || failed || (At<uint32_t>(entity, kObjectFlags) >> 15 & 1)) return;  // the last: switched off
    if (!InterlockedExchange(&tried, 1)) {
        JobFn found;
        if (!Resolve(kWakeGraphic, found)) {
            InterlockedExchange(&failed, 1);
            Log("Visuals: the game's function to keep models up to date is not what was expected");
            return;
        }
        wake = found;
        Log("Visuals: keeping the models of people up to date who are not on the screen");
    }
    auto call = [&] { if (wake) wake(graphic); };
    if (!Guarded(call) && !InterlockedExchange(&failed, 1)) Log("Visuals: keeping a model up to date failed, so it is not done any more");
}

void KeepDrawn(const std::vector<Place>& places) {
    SwitchHiding(!places.empty());
    InterlockedExchange(&g_keeping, !places.empty());
    AcquireSRWLockExclusive(&g_keepLock);
    g_keep = places;
    g_keepTime = GetTickCount64();
    ReleaseSRWLockExclusive(&g_keepLock);
}

}  // namespace entities

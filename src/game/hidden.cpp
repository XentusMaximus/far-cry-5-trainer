// Keeps people behind walls drawn, which the game would leave out.
#include "internal.h"

#include <algorithm>
#include <cmath>

namespace entities {

using JobFn = void (*)(Object* job);

JobFn g_hiddenTest;
bool g_keepTried;
SRWLOCK g_keepLock = SRWLOCK_INIT;
std::vector<Place> g_keep;
ULONGLONG g_keepTime;
volatile LONG g_kept;

struct Box { float low[3], high[3]; };

// The job's inputs and outputs are one list; the number before it says how many of each kind there are.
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
                if (!InterlockedExchange(&g_kept, 1)) Log("Visuals: the game now also draws people behind walls");
                break;
            }
    }
}

void HiddenTest(Object* job) {
    g_hiddenTest(job);
    if (!g_wanted) return;
    AcquireSRWLockShared(&g_keepLock);
    if (!g_keep.empty() && GetTickCount64() - g_keepTime < 500) {
        auto mark = [&] { MarkAsSeen(job); };
        if (!Guarded(mark)) {
            static volatile LONG logged;
            if (!InterlockedExchange(&logged, 1)) Log("Visuals: the hidden test has another layout than expected");
        }
    }
    ReleaseSRWLockShared(&g_keepLock);
}

// The game fills in its pointer when it first runs the job, so this is tried until then.
void HookHiddenTest() {
    if (g_keepTried) return;
    void** pointer = reinterpret_cast<void**>(g_game.base + kHiddenTestPointer);
    void* now = *pointer;
    if (!now) return;
    g_keepTried = true;
    JobFn expected = nullptr, body = nullptr;
    auto matches = [](const Function& f, JobFn& out) {
        out = reinterpret_cast<JobFn>(g_game.base + f.at);
        return !memcmp(g_game.base + f.at, f.start, sizeof(f.start));
    };
    if (!matches(kHiddenTest, expected) || !matches(kHiddenTestBody, body) || now != reinterpret_cast<void*>(expected)) {
        Log("Visuals: the hidden test is not what was expected, so people fully behind walls get a simple body");
        return;
    }
    g_hiddenTest = expected;
    InterlockedExchangePointer(pointer, reinterpret_cast<void*>(&HiddenTest));
    Log("Visuals: hooked the hidden test");
}

void KeepDrawn(const std::vector<Place>& places) {
    AcquireSRWLockExclusive(&g_keepLock);
    g_keep = places;
    g_keepTime = GetTickCount64();
    ReleaseSRWLockExclusive(&g_keepLock);
}

}  // namespace entities

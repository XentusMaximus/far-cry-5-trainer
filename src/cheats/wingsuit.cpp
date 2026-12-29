// The wingsuit without an end. Each flight has a body with its own copy of the settings, which are changed there, before each step.
#include "internal.h"
#include "vehicle.h"
#include "wingsuit.h"

#include <atomic>

namespace entities {

volatile LONG g_wingsOn, g_wingsWork = 1;

namespace {

using WingStepFn = void (*)(Object* body, Object* step, uint64_t a, uint64_t b);
WingStepFn g_wingStep;
SRWLOCK g_wingLock = SRWLOCK_INIT;
Wings g_wings;              // guarded by g_wingLock
std::atomic<float> g_wingSpeed{-1};
std::atomic<ULONGLONG> g_wingTime{0};
// Only used in the step of the physics.
Object* g_wingBody;
uint8_t g_wingUsual[kWingSettingsSize];  // what the game gave this flight
ULONGLONG g_wingSeen;

float Usual(int at) { return At<float>(g_wingUsual, at); }

// The player's one. Some of the enemies have a wingsuit too.
bool IsPlayersWing(Object* body) {
    Object* rigid = At<Object*>(body, kWingBody);
    float player[3];
    if (!rigid || !(VehiclePosition(player) || PlayerPosition(player))) return false;
    return Length(At<Vector>(rigid, kRigidPlace), {player[0], player[1], player[2]}) < 15;
}

void WingStep(Object* body, Object* step, uint64_t a, uint64_t b) {
    float faster = 1;
    Vector before = {};
    auto change = [&] {
        AcquireSRWLockShared(&g_wingLock);
        const Wings w = g_wings;
        ReleaseSRWLockShared(&g_wingLock);
        const ULONGLONG now = GetTickCount64();
        const bool known = body == g_wingBody && now - g_wingSeen < 1000;
        if (!w.on && !known) return;
        if (!known) {
            if (!IsPlayersWing(body)) return;
            memcpy(g_wingUsual, body + kWingSettings, sizeof(g_wingUsual));
            // Numbers that a wingsuit can't have.
            if (!(Usual(kWingMost) > 1 && Usual(kWingMost) < 500 && Usual(kWingPitch) > 0 && Usual(kWingPitch) < 3.2f && std::fabs(Usual(kWingSink)) < 100)) {
                if (InterlockedExchange(&g_wingsWork, 0)) Log("Wingsuit: its settings are not where they were expected, so it is off until the next start");
                return;
            }
            g_wingBody = body;
            Log("Wingsuit: open, usually at most %.1f m/s, sinking %.1f, %.0f degrees", Usual(kWingMost), Usual(kWingSink), Usual(kWingPitch) * 57.3f);
        }
        g_wingSeen = now;
        if (!w.on) {
            memcpy(body + kWingSettings, g_wingUsual, sizeof(g_wingUsual));
            g_wingBody = nullptr;
            return;
        }
        // The function itself stops at a speed along the ground. What is beyond it is added afterwards.
        const float inside = kWingCap - 0.5f;
        faster = std::max(w.most / inside, 1.0f);
        const float passed = At<float>(step, 8);
        auto set = [&](int at, float v) { memcpy(body + kWingSettings + at, &v, sizeof(v)); };
        set(kWingMost, w.most / faster);
        set(kWingSink, -w.sink / faster);
        set(kWingLowSink, -w.sink / faster);
        set(kWingDive, Usual(kWingDive) * w.dive / faster);
        set(kWingPitch, w.steep / 57.29578f);
        set(kWingRollTurn, Usual(kWingRollTurn) * w.turn);
        set(kWingTurnAcc, Usual(kWingTurnAcc) * w.turn);
        body[kWingSettings + kWingPitchUp] = w.climbs;
        set(kWingPitchBack, w.climbs ? 0 : Usual(kWingPitchBack));
        float speed = At<float>(body, kWingSpeed);
        const float least = std::min(w.cruise, w.most) / faster;
        if (At<int>(body, kWingState) == kWingFlies && speed < least && passed > 0 && passed < 1) {
            speed = std::min(least, std::max(speed, 0.0f) + 15 / faster * passed);  // not at once when it opens
            memcpy(body + kWingSpeed, &speed, sizeof(speed));
        }
    };
    if (g_wingsWork && !Guarded(change)) {
        faster = 1;
        if (InterlockedExchange(&g_wingsWork, 0)) Log("Wingsuit: it is not built as expected, so it is off until the next start");
    }
    g_wingStep(body, step, a, b);
    if (body != g_wingBody || !g_wingsWork) return;
    auto after = [&] {
        Object* rigid = At<Object*>(body, kWingBody);
        alignas(16) float set[4] = {};
        memcpy(set, rigid + kRigidSpeed, 12);
        for (int i = 0; i < 3; i++) set[i] *= faster;
        const Vector v = {set[0], set[1], set[2]};
        if (!(Dot(v, v) < 1e6f)) return;
        if (faster > 1) {
            Object* motion = rigid + kRigidMotion;
            At<void (*)(Object*, const float*)>(At<Object*>(motion, 0), kSetRigidSpeedIndex * 8)(motion, set);
        }
        g_wingSpeed = std::sqrt(Dot(v, v));
        g_wingTime = GetTickCount64();
    };
    if (!Guarded(after) && InterlockedExchange(&g_wingsWork, 0)) Log("Wingsuit: its speed is not where it was expected, so it is off until the next start");
}

}  // namespace

void InstallWings() {
    if (Is(kWingStep, kWingStepIndex) && Swap(kWingStep, kWingStepIndex, &WingStep, g_wingStep)) return;
    InterlockedExchange(&g_wingsWork, 0);
    Log("Wingsuit: the game's function for it was not found");
}

void SetWings(const Wings& wings) {
    AcquireSRWLockExclusive(&g_wingLock);
    g_wings = wings;
    ReleaseSRWLockExclusive(&g_wingLock);
    InterlockedExchange(&g_wingsOn, wings.on);
}
bool WingsWork() { return g_wingsWork != 0; }
float WingSpeed() { return GetTickCount64() - g_wingTime < 500 ? g_wingSpeed.load() : -1; }

}  // namespace entities

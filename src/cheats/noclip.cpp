// NoClip: the player leaves the world of physics and is put a bit further along the view in each frame.
#include "internal.h"
#include "vehicle.h"
#include "noclip.h"

#include <atomic>

namespace entities {

volatile LONG g_noclip, g_noclipWorks = 1, g_softLanding;

namespace {

using SolidFn = void (*)(Object* motion, bool on);
std::atomic<float> g_noclipSpeed{20};
std::atomic<int> g_noclipSide{0};
volatile LONG g_noclipKeys, g_noclipDown, g_noclipFast;
// Only used in the update of the player.
Object* g_floats;       // the pawn, while it does
Vector g_noclipAt;
double g_noclipTime;
bool g_tookPhysics;
ULONGLONG g_landsSince;

void NoclipFails(const char* what) {
    if (InterlockedExchange(&g_noclipWorks, 0)) Log("NoClip: %s, so it is off until the next start", what);
}

// The body turns with the view. Without that the view stops at some angle to the body, because the body is out of the world of physics.
void TurnBody(Object* pawn, Object* handle, Object* entity) {
    static int works = -1;
    if (works < 0) works = (g_lookOf && g_getLook && g_localLook && g_setLook && g_turn) ||
                           (Resolve(kLookOf, g_lookOf) && Resolve(kGetLook, g_getLook) && Resolve(kLocalLook, g_localLook) && Resolve(kSetLook, g_setLook) && Resolve(kTurnEntity, g_turn));
    Object* look = works ? g_lookOf(pawn) : nullptr;
    if (!look) return;
    Vector angles, local, after;
    g_getLook(look, &angles);
    if (!(std::fabs(angles.x) < 7 && std::fabs(angles.z) < 7)) return;
    const Vector body = {0, 0, angles.z};
    g_turn(entity, &body);
    // The view is kept relative to the body.
    g_localLook(&local, &handle, &angles);
    g_setLook(look, &local);
    g_getLook(look, &after);
    if (std::fabs(std::remainder(after.z - angles.z, 6.2831853f)) < 0.02f && std::fabs(after.x - angles.x) < 0.02f) return;
    works = 0;
    Log("NoClip: the view moved from %.2f %.2f to %.2f %.2f with the body, so the body stays as it is", angles.x, angles.z, after.x, after.z);
}

bool FindNoclipFunctions() {
    static int found = -1;
    if (found < 0) found = Resolve(kMotionOf, g_motionOf) && Resolve(kInputOf, g_inputOf) && Resolve(kPlaceEntity, g_place) && Is(kSolidMethod, kSolidIndex);
    return found > 0;
}

void MakeSolid(Object* pawn, bool on) {
    Object* motion = g_motionOf(pawn, 0);
    if (!motion || (At<uint8_t>(motion, kIsSolid) != 0) == on) return;
    // Another kind of body has another method there.
    const SolidFn solid = At<SolidFn>(At<Object*>(motion, 0), kSolidIndex * 8);
    if (reinterpret_cast<uint8_t*>(solid) != g_game.base + kSolidMethod.function) return;
    if (!on) g_tookPhysics = true;
    else if (!g_tookPhysics) return;
    solid(motion, on);
    if (on) g_tookPhysics = false;
}

void StandStill(Object* pawn) {
    const Vector none = {0, 0, 0};
    if (Object* state = At<Object*>(pawn, kPawnState)) memcpy(state + kStateSpeed, &none, sizeof(none));
}

Vector NoclipWay(Object* pawn, const Sight& sight) {
    if (!g_noclipKeys) return {0, 0, 0};
    Object* input = g_inputOf(pawn);
    float along = 0, side = 0;
    if (input && At<Object*>(input, kInputPawn) == pawn) {
        along = At<float>(input, kForwardKey);
        side = At<float>(input, kSidewaysKey);
    }
    auto fits = [](float v) { return v >= -1.01f && v <= 1.01f ? v : 0.0f; };
    along = fits(along);
    side = fits(side);
    if (const int key = g_noclipSide) side = float(key);  // which side is positive is only sure for the keys
    const Vector right = Unit(Cross(sight.forward, {0, 0, 1}));
    Vector way = sight.forward * along + right * side;
    if (JumpHeld()) way.z += 1;
    if (g_noclipDown) way.z -= 1;
    return Dot(way, way) > 1 ? Unit(way) : way;
}

}  // namespace

void SoftLanding() {
    g_landsSince = 0;
    InterlockedExchange(&g_softLanding, 1);
}

// After the player was in the air without having fallen, the next landing does not hurt. On the ground that is over after a moment.
static void WatchLanding(Object* pawn) {
    if (!g_softLanding || g_floats) return;
    const ULONGLONG now = GetTickCount64();
    if (IsInAir(pawn)) g_landsSince = 0;
    else if (!g_landsSince) g_landsSince = now;
    else if (now - g_landsSince > 1500) InterlockedExchange(&g_softLanding, 0);
}

bool FliesNow() { return g_floats != nullptr; }

void FollowNoclip(Object* pawn) {
    if (!g_noclip && !g_floats && !g_softLanding) return;
    if (!g_noclipWorks) return;
    if (!FindNoclipFunctions()) return NoclipFails("the game's functions for it were not found");
    auto fly = [&] {
        Object* handle = At<Object*>(pawn, 8);
        Object* entity = handle ? At<Object*>(handle, 0x10) : nullptr;
        if (!entity) return;
        if (g_floats && g_floats != pawn) g_floats = nullptr, g_tookPhysics = false;  // another player since then, such as after a load
        const bool wanted = g_noclip && !InVehicle();
        if (!wanted) {
            if (g_floats) {
                StandStill(pawn);
                MakeSolid(pawn, true);
                g_floats = nullptr;
                SoftLanding();
                Log("NoClip: ends at %.1f %.1f %.1f", g_noclipAt.x, g_noclipAt.y, g_noclipAt.z);
            }
            WatchLanding(pawn);
            return;
        }
        const Vector now = At<Vector>(entity, 0x60);
        const double time = Seconds();
        if (!g_floats) {
            g_floats = pawn;
            g_noclipAt = now;
            g_noclipTime = time;
            Log("NoClip: starts at %.1f %.1f %.1f", now.x, now.y, now.z);
        } else if (Length(now, g_noclipAt) > 5) {
            g_noclipAt = now;  // the game has put the player elsewhere
        }
        const float passed = float(std::min(std::max(time - g_noclipTime, 0.0), 0.1));
        g_noclipTime = time;
        const Sight sight = CurrentSight();
        if (sight.pawn == pawn) g_noclipAt = g_noclipAt + NoclipWay(pawn, sight) * (g_noclipSpeed * (g_noclipFast ? 4 : 1) * passed);
        MakeSolid(pawn, false);
        StandStill(pawn);
        g_place(entity, &g_noclipAt, 0);
        TurnBody(pawn, handle, entity);
    };
    if (!Guarded(fly)) {
        g_floats = nullptr;
        NoclipFails("the player is not built as expected");
    }
}

// A jump to another place while flying.
void MoveNoclip(const Vector& to) { if (g_floats) g_noclipAt = to; }

void SetNoclip(bool on, float speed) {
    g_noclipSpeed = speed;
    InterlockedExchange(&g_noclip, on);
}
void SteerNoclip(bool allowed, bool down, bool fast, int side) {
    InterlockedExchange(&g_noclipKeys, allowed);
    InterlockedExchange(&g_noclipDown, down);
    InterlockedExchange(&g_noclipFast, fast);
    g_noclipSide = side;
}
bool NoclipWorks() { return g_noclipWorks != 0; }

}  // namespace entities

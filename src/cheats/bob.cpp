// No camera bob while walking, and no sway while standing still.
#include "internal.h"

#include <algorithm>
#include <cmath>

namespace entities {

volatile LONG g_noBob, g_noSway;

using BoneTurnFn = bool (*)(Object* skeleton, int index, float* out);

BoneTurnFn g_boneTurn;
volatile LONG g_bobReady, g_bobWorks = 1;

// Only used by the camera's update: the turn of the camera's bone against where the player looks, the turn that
// is added to it (both in radians), and the height of the eye in meters.
Steady g_steadyBone(0.06f, 0.12f), g_steadyAdded(0.06f, 0.12f), g_steadyHeight(0.05f, 0.09f);

Vector Around(const float* q, const Vector& v) {
    Vector u = {q[0], q[1], q[2]}, t = Cross(u, v) * 2;
    return v + t * q[3] + Cross(u, t);
}

// The sway that the game adds itself. What it adds to the pose is taken away before the bones are turned.
using SwayFn = void (*)(Object* sway, Object* pawn, float seconds);
SwayFn g_sway;
volatile LONG g_swayKind = -1;

void SwayUpdate(Object* sway, Object* pawn, float seconds) {
    g_sway(sway, pawn, seconds);
    if (!g_noSway || g_state != LONG(State::kRunning)) return;
    InterlockedExchange(&g_swayKind, At<LONG>(sway, kSwayKind));
    memset(sway + kSwayOut, 0, 6 * sizeof(float));
}

Rest g_rest;  // only used by the camera's update

void ForgetBob() { g_steadyBone.Reset(); g_steadyAdded.Reset(); g_steadyHeight.Reset(); }

// The steps turn the bone that the camera follows. The turn against it is added before the game works out the
// camera, so that everything that asks for the camera gets the same. The hands keep moving.
void HoldCameraStill(Object* camera, float seconds, BobChanges& changes) {
    if (!camera[kCameraActive]) return ForgetBob();
    Object* pawn = g_pawnOf(camera);
    Object* handle = pawn ? At<Object*>(pawn, 8) : nullptr;
    Object* entity = handle ? At<Object*>(handle, 0x10) : nullptr;
    Object* state = pawn ? At<Object*>(pawn, kPawnState) : nullptr;
    Object* graphic = entity ? Component(entity, g_game.graphicClass()) : nullptr;
    Object* skeleton = graphic ? reinterpret_cast<SkeletonFn>(At<void*>(At<void*>(graphic, 0), kSkeletonIndex * 8))(graphic) : nullptr;
    Object* look = state ? g_lookOf(pawn) : nullptr;
    alignas(16) float q[4];
    if (!skeleton || !look || !g_boneTurn(skeleton, At<int>(state, kLookBone), q)) return ForgetBob();

    Vector angles = {};
    g_getLook(look, &angles);
    static Vector looks[Steady::kAges];
    for (int i = Steady::kAges - 1; i > 0; i--) looks[i] = looks[i - 1];
    looks[0] = angles;
    Vector axes[3];
    for (int i = 0; i < 3; i++) {
        Vector v = Around(q, {i == 0 ? 1.0f : 0, i == 1 ? 1.0f : 0, i == 2 ? 1.0f : 0});
        axes[i] = At<Vector>(entity, 0x30) * v.x + At<Vector>(entity, 0x40) * v.y + At<Vector>(entity, 0x50) * v.z;
    }
    Steady::Vec off[Steady::kAges];
    for (int i = 0; i < Steady::kAges; i++) {
        float pitch = looks[i].x, yaw = looks[i].z;
        Vector right = {std::cos(yaw), std::sin(yaw), 0}, ahead = {-std::sin(yaw) * std::cos(pitch), std::cos(yaw) * std::cos(pitch), std::sin(pitch)};
        // How the bone is turned against the look, around right, forward and up.
        off[i] = {-Dot(ahead, axes[2]), Dot(right, axes[2]), Dot(ahead, axes[0])};
        if (Dot(ahead, axes[1]) < 0.5f) return ForgetBob();  // something else moves the camera now
    }
    g_rest.Next(At<Vector>(entity, 0x60), angles, seconds);
    bool sway = g_noSway && g_rest.Stands(), hold = g_noBob || sway, calm = sway && g_rest.Looks();
    Steady::Vec turn = g_steadyBone.Next(off, seconds, hold, calm, !g_noBob);
    // Shots also turn the camera this way, which is recoil and stays.
    bool shooting = GetTickCount() - DWORD(g_lastShot) < 400;
    Steady::Vec added = At<Steady::Vec>(state, kAddedTurn), more = g_steadyAdded.Next({added, added, added}, seconds, hold && !shooting, calm);
    Steady::Vec height = {At<float>(camera, kEyeHeight), 0, 0}, up = g_steadyHeight.Next({height, height, height}, seconds, hold, calm, !g_noBob);
    changes.Add(changes.added, state + kAddedTurn, {turn.x + more.x, turn.y + more.y, turn.z + more.z}, 3);
    changes.Add(changes.height, camera + kEyeHeight, up, 1);
    static int frames;
    if (frames < 6000 && ++frames % 600 == 0)
        Log("View: the camera's bone swings by %.2f degrees (%d frames old), the added turn by %.2f, the height by %.1f mm", g_steadyBone.Swing() * 57.29578f, g_steadyBone.Frames(),
            g_steadyAdded.Swing() * 57.29578f, g_steadyHeight.Swing() * 1000);
}

void WatchSway(Object* camera) {
    static Vector turn[2], shift[2];  // smallest and largest
    static int frames, lines;
    if (lines >= 10) return;
    auto read = [&] {
        if (!camera[kCameraActive]) return;
        if (!g_rest.Stands() || !g_rest.Looks()) { frames = 0; return; }
        Vector t = At<Vector>(camera, kExtraTurn), s = At<Vector>(camera, kExtraShift);
        auto low = [](Vector& a, const Vector& b) { a = {std::min(a.x, b.x), std::min(a.y, b.y), std::min(a.z, b.z)}; };
        auto high = [](Vector& a, const Vector& b) { a = {std::max(a.x, b.x), std::max(a.y, b.y), std::max(a.z, b.z)}; };
        if (!frames++) { turn[0] = turn[1] = t; shift[0] = shift[1] = s; }
        low(turn[0], t); high(turn[1], t); low(shift[0], s); high(shift[1], s);
        if (frames < 400) return;
        frames = 0; lines++;
        Vector a = (turn[1] - turn[0]) * 57.29578f, b = (shift[1] - shift[0]) * 1000;
        Log("View: standing still, kind %ld: the bone swings by %.3f degrees, the camera is turned by %.3f %.3f %.3f more and moved by %.1f %.1f %.1f mm", g_swayKind,
            g_steadyBone.Swing() * 57.29578f, a.x, a.y, a.z, b.x, b.y, b.z);
    };
    Guarded(read);
}

void InstallBob() {
    bool ok = g_viewWorks && g_thirdWorks && Resolve(kLookOf, g_lookOf) && Resolve(kGetLook, g_getLook) && Resolve(kBoneTurn, g_boneTurn);
    if (!ok) InterlockedExchange(&g_bobWorks, 0);
    Log(ok ? "View: ready for no bob" : "View: the game's code for bones is not what was expected, so bob is left alone");
    bool own = Is(kSway, kSwayIndex) && Swap(kSway, kSwayIndex, &SwayUpdate, g_sway);
    Log(own ? "View: ready for no sway" : "View: the game's sway is not where it was expected, only the camera's bone is held");
    InterlockedExchange(&g_bobReady, ok);
}

}  // namespace entities

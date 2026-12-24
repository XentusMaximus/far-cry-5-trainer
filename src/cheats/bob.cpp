// No camera bob.
#include "internal.h"

#include <algorithm>
#include <cmath>

namespace entities {

volatile LONG g_noBob;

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
    Steady::Vec turn = g_steadyBone.Next(off, seconds);
    // Shots also turn the camera this way, which is recoil and stays.
    bool shooting = GetTickCount() - DWORD(g_lastShot) < 400;
    Steady::Vec added = At<Steady::Vec>(state, kAddedTurn), more = g_steadyAdded.Next({added, added, added}, seconds, !shooting);
    Steady::Vec height = {At<float>(camera, kEyeHeight), 0, 0}, up = g_steadyHeight.Next({height, height, height}, seconds);
    changes.Add(changes.added, state + kAddedTurn, {turn.x + more.x, turn.y + more.y, turn.z + more.z}, 3);
    changes.Add(changes.height, camera + kEyeHeight, up, 1);
    static int frames;
    if (frames < 6000 && ++frames % 600 == 0)
        Log("View: the camera's bone swings by %.2f degrees (%d frames old), the added turn by %.2f, the height by %.1f mm", g_steadyBone.Swing() * 57.29578f, g_steadyBone.Frames(),
            g_steadyAdded.Swing() * 57.29578f, g_steadyHeight.Swing() * 1000);
}

void InstallBob() {
    bool ok = g_viewWorks && g_thirdWorks && Resolve(kLookOf, g_lookOf) && Resolve(kGetLook, g_getLook) && Resolve(kBoneTurn, g_boneTurn);
    if (!ok) InterlockedExchange(&g_bobWorks, 0);
    Log(ok ? "View: ready for no bob" : "View: the game's code for bones is not what was expected, so bob is left alone");
    InterlockedExchange(&g_bobReady, ok);
}

}  // namespace entities

// Follows the gun in the player's hands, for patterns that are painted on it.
#include "internal.h"

#include <algorithm>
#include <cmath>

namespace entities {

volatile LONG g_gripOn, g_gripWorks = 1;

namespace {

struct Pose { Vector at, right, up, ahead; float larger; };  // larger: how much larger the hands are drawn than the world
struct Frame { Pose camera, gun; };
struct Placed { float rows[3][4]; };

// All guarded by g_lock.
Frame g_frames[Grip::kFrames + 1];  // the newest first
int g_known;
ULONGLONG g_gripTime;
// Whether the gun's place belongs to the camera of the same frame or to the one before is not known. The gun moves
// little in front of the camera, so the right pair is the one that stays calmer while the player looks around.
// The sums of the squares, so that the gun's own movement counts the same in both.
struct { float moved[2], camera; int late; bool lost; } g_calm;

Placed Seen(const Pose& camera, const Pose& gun) {
    Placed p;
    const Vector axes[3] = {gun.right, gun.up, gun.ahead}, from = camera.at - gun.at;
    for (int i = 0; i < 3; i++) {
        p.rows[i][0] = Dot(camera.right, axes[i]) / camera.larger;
        p.rows[i][1] = Dot(camera.up, axes[i]) / camera.larger;
        p.rows[i][2] = Dot(camera.ahead, axes[i]);
        p.rows[i][3] = Dot(from, axes[i]);
    }
    return p;
}

float Apart(const Vector& a, const Vector& b) { Vector d = a - b; return std::sqrt(Dot(d, d)); }
// How far a pose moved, where a turn counts as much as it moves something at arm's length.
float Apart(const Pose& a, const Pose& b) { return Apart(a.at, b.at) + 0.5f * (Apart(a.ahead, b.ahead) + Apart(a.up, b.up)); }

float Apart(const Placed& a, const Placed& b) {
    float place = 0, turn = 0;
    for (int i = 0; i < 3; i++) {
        place += (a.rows[i][3] - b.rows[i][3]) * (a.rows[i][3] - b.rows[i][3]);
        for (int k = 0; k < 3; k++) turn += (a.rows[i][k] - b.rows[i][k]) * (a.rows[i][k] - b.rows[i][k]);
    }
    return std::sqrt(place) + 0.5f * std::sqrt(turn);
}

void Compare() {
    const Frame* f = g_frames;
    float camera = Apart(f[0].camera, f[1].camera);
    if (g_known < 3 || camera < 0.002f || camera > 1) return;
    const float moved[2] = {Apart(Seen(f[0].camera, f[0].gun), Seen(f[1].camera, f[1].gun)),
                            Apart(Seen(f[1].camera, f[0].gun), Seen(f[2].camera, f[1].gun))};
    auto& c = g_calm;
    c.camera = c.camera * 0.99f + camera * camera;
    for (int i = 0; i < 2; i++) c.moved[i] = c.moved[i] * 0.99f + moved[i] * moved[i];
    if (c.camera < 0.002f) return;
    if (c.moved[!c.late] < 0.9f * c.moved[c.late]) c.late = !c.late;
    float best = c.moved[c.late];
    bool lost = best > (c.lost ? 0.16f : 0.5f) * c.camera;  // it does not go with the camera, so it is not what is drawn
    static int logged;
    if (lost != c.lost && logged++ < 6) Log("Grip: the gun %s the camera, it moved by %.3f and %.3f, the camera by %.3f", lost ? "does not follow" : "follows", std::sqrt(c.moved[0]), std::sqrt(c.moved[1]), std::sqrt(c.camera));
    c.lost = lost;
    static bool told;
    if (!told && c.camera > 0.05f) {
        told = true;
        Log("Grip: the gun belongs to the camera of %s frame, it moved by %.3f and %.3f, the camera by %.3f", c.late ? "the last" : "the same", std::sqrt(c.moved[0]), std::sqrt(c.moved[1]), std::sqrt(c.camera));
    }
}

void Keep(const Frame& now) {
    AcquireSRWLockExclusive(&g_lock);
    if (GetTickCount64() - g_gripTime > 250) g_known = 0;
    g_gripTime = GetTickCount64();
    if (!g_known || memcmp(&now, g_frames, sizeof(now))) {
        for (int i = Grip::kFrames; i > 0; i--) g_frames[i] = g_frames[i - 1];
        g_frames[0] = now;
        g_known = std::min(g_known + 1, Grip::kFrames + 1);
        Compare();
    }
    ReleaseSRWLockExclusive(&g_lock);
}

}  // namespace

void FollowGrip(Object* camera) {
    if (!camera[kCameraActive]) return;
    Object* pawn = g_pawnOf(camera);
    Object* render = g_renderCamera(camera);
    Object* state = pawn ? At<Object*>(pawn, kPawnState) : nullptr;
    if (!render || !state || !At<uint8_t>(state, kArmsShown)) return;
    Object* weapon = HeldWeapon(pawn);
    Object* handle = weapon ? At<Object*>(weapon, 8) : nullptr;
    Object* entity = handle ? At<Object*>(handle, 0x10) : nullptr;
    Object* graphic = entity ? Component(entity, g_game.graphicClass()) : nullptr;
    if (!graphic) return;

    Frame now = {};
    float world = At<float>(render, kFov), hands = At<float>(render, kNearFov);
    bool own = camera[kHasNearFov] && world > 0.05f && world < 3.1f && hands > 0.05f && hands < 3.1f;
    now.camera = {At<Vector>(render, kEye), At<Vector>(render, kRight), At<Vector>(render, kUp), At<Vector>(render, kForward),
                  own ? std::tan(world / 2) / std::tan(hands / 2) : 1};
    // The rows of the matrix are the gun's right, ahead and up.
    auto row = [&](int i) { return At<Vector>(graphic, kGraphicMatrix + 16 * i); };
    now.gun = {row(3), Unit(row(0)), Unit(row(2)), Unit(row(1)), 1};
    if (graphic[kGraphicFlags] & kPlaceOfObject) now.gun.at = At<Vector>(entity, 0x60) + At<Vector>(graphic, kGraphicShift);
    float away = Apart(now.camera.at, now.gun.at);
    static volatile LONG logged;
    if (!InterlockedExchange(&logged, 1)) {
        Placed p = Seen(now.camera, now.gun);
        Log("Grip: the gun is %.2f m from the eye, its ahead is %.2f %.2f %.2f seen from the camera", away, p.rows[2][0], p.rows[2][1], p.rows[2][2]);
    }
    if (!(away < 3) || Dot(now.gun.ahead, now.gun.ahead) < 0.5f || Dot(now.gun.up, now.gun.up) < 0.5f) return;
    Keep(now);
}

void SetGrip(bool wanted) { InterlockedExchange(&g_gripOn, wanted); }

bool CurrentGrip(Grip& out) {
    out = {};
    if (!g_gripOn || !g_gripWorks) return false;
    AcquireSRWLockShared(&g_lock);
    bool good = g_known && !g_calm.lost && GetTickCount64() - g_gripTime < 250;
    for (int i = 0; good && i < Grip::kFrames && i < g_known; i++) {
        const Pose& c = g_frames[i].camera;
        // Of the newest frame the gun may not be known yet, then the last known one is close enough.
        Placed p = !g_calm.late ? Seen(c, g_frames[i].gun) : i ? Seen(c, g_frames[i - 1].gun) : g_known > 1 ? Seen(g_frames[1].camera, g_frames[0].gun) : Seen(c, g_frames[0].gun);
        const float camera[2][4] = {{c.at.x, c.at.y, c.at.z, 1}, {c.ahead.x, c.ahead.y, c.ahead.z, 0}};
        memcpy(out.rows[i], camera, sizeof(camera));
        memcpy(out.rows[i][2], p.rows, sizeof(p.rows));
    }
    ReleaseSRWLockShared(&g_lock);
    return good;
}

}  // namespace entities

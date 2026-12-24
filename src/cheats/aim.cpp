// Aim assistance: picks a target, and turns the view or the bullets to it.
#include "internal.h"

#include <algorithm>
#include <cmath>

namespace entities {

volatile LONG g_aimOn, g_aimReady, g_aimWorks = 1;  // ready: the functions are known
volatile LONG g_aimHeld;

using LocalLookFn = Vector* (*)(Vector* out, Object** handle, const Vector* angles);
using SetLookFn = void (*)(Object* look, const Vector* angles);

LookOfFn g_lookOf;
GetLookFn g_getLook;
LocalLookFn g_localLook;
SetLookFn g_setLook;
Aim g_aim;  // guarded by g_lock, like the next two

struct Target { uint64_t id; ULONGLONG time; };

Target g_target;

struct Flying { float speed, gravity, from; };

Flying g_flying;  // of the player's last bullet. speed 0: not known, or it hits at once

Aim CurrentAim() {
    AcquireSRWLockShared(&g_lock);
    Aim a = g_aim;
    ReleaseSRWLockShared(&g_lock);
    return a;
}

void AimFailed(const char* what) {
    if (InterlockedExchange(&g_aimWorks, 0)) Log("Aim: %s is not built as expected, so there is no aim assistance until the next start", what);
}

// The part of the body to aim at. forward is only used to find the nearest part.
bool PartOf(const Person& p, int part, const Vector& from, const Vector& forward, Vector& out) {
    auto joint = [&](int j) { return Vector{p.joints[j][0], p.joints[j][1], p.joints[j][2]}; };
    if (p.kind == kAnimal) {  // its bones have no names here, so the middle of them
        Vector sum = {0, 0, 0};
        int count = 0;
        for (int j = 0; j < kJoints; j++) if (p.joints[j][3]) { sum = sum + joint(j); count++; }
        if (!count) return false;
        out = sum * (1.0f / count);
        return true;
    }
    auto at = [&](int which, Vector& v) {
        int j = which == kAimHead ? kHead : which == kAimNeck ? kNeck : kSpine2;
        if (!p.joints[j][3]) return false;
        v = joint(j);
        // The bone is where the head sits on the neck, and its middle is a little further up.
        if (which == kAimHead && p.joints[kNeck][3]) v = v + Unit(v - joint(kNeck)) * 0.08f;
        return true;
    };
    if (part != kAimNearest) return at(part, out);
    float best = -2;
    for (int which : {kAimHead, kAimNeck, kAimChest}) {
        Vector v;
        if (!at(which, v)) continue;
        float d = Dot(Unit(v - from), forward);
        if (d > best) { best = d; out = v; }
    }
    return best > -2;
}

// Where to aim to hit a moving target with a bullet that takes time and falls.
Vector Lead(const Vector& from, const Vector& point, const float* velocity, const Flying& f) {
    if (!(f.speed > 1)) return point;
    Vector v = {velocity[0], velocity[1], velocity[2]}, to = point;
    for (int i = 0; i < 2; i++) {
        float time = std::sqrt(Dot(to - from, to - from)) / f.speed;
        to = point + v * std::min(time, 3.0f);
    }
    float fall = std::max(0.0f, std::sqrt(Dot(to - from, to - from)) - f.from) / f.speed;
    to.z -= 0.5f * f.gravity * fall * fall;  // gravity is negative
    return to;
}

bool IsWanted(const Person& p, const Aim& aim) {
    if (p.kind == kAnimal) return aim.animals;
    if (p.kind != kHuman) return false;
    return p.relation == kHostile ? aim.enemies : (p.relation == kFriendly || p.relation == kAllied) && aim.friendlies;
}

// Whether nothing is between. What belongs to somebody and is close to the target is the target, or what they hold.
bool CanSee(Object* pawn, const Vector& from, const Vector& to) {
    Object* world = At<Object*>(g_game.base, kPhysicsWorld);
    if (!world) return true;
    Object* physics = g_physicsOf(pawn, 0);
    alignas(16) uint8_t filter[128] = {};
    Hits hits = {};
    Vector along = to - from;
    void* made = g_makeFilter(filter, kCameraRays, 0);
    g_castRay(world, &from, &along, &hits, made, physics ? g_bodiesOf(physics) : nullptr, kCameraTest);
    float length = std::sqrt(Dot(along, along));
    bool free = true;
    uint32_t count = hits.count & 0x7fffffff;
    for (uint32_t i = 0; i < count && i < 64; i++) {
        Vector way = At<Vector>(hits.first, i * 0x30) - from;
        float left = length - std::sqrt(Dot(way, way));
        if (left < 0.3f) continue;
        Object* body = left < 1.2f ? g_bodyOf(world, At<int>(hits.first, i * 0x30 + 0x18)) : nullptr;
        Object* handle = body ? At<Object*>(body, 8) : nullptr;
        if (!handle || !At<Object*>(handle, 0x10)) free = false;
    }
    g_dropHits(&hits);
    g_dropFilter(filter);
    return free;
}

// Picks who is nearest to the middle of the view. A target that was picked before is kept while it fits.
void PickTarget(Object* pawn, const Vector& from, const Vector& forward, const Aim& aim) {
    struct Choice { uint64_t id; float off; Vector point; } choices[6];
    int count = 0;
    ULONGLONG now = GetTickCount64();
    float widest = aim.degrees / 57.29578f;
    AcquireSRWLockShared(&g_lock);
    uint64_t kept = g_target.id && now - g_target.time < 300 ? g_target.id : 0;
    for (const auto& e : g_people) {
        const Person& p = e.second.person;
        Vector point;
        if (now - e.second.time > 300 || !IsWanted(p, aim) || !PartOf(p, aim.part, from, forward, point)) continue;
        Vector to = point - from;
        float far_ = std::sqrt(Dot(to, to));
        if (far_ > aim.distance || far_ < 0.1f) continue;
        float off = std::acos(std::min(std::max(Dot(to, forward) / far_, -1.0f), 1.0f));
        if (off > widest) continue;
        if (p.id == kept) off = -1;
        int at = count;
        while (at > 0 && choices[at - 1].off > off) at--;
        if (at >= 6) continue;
        count = std::min(count + 1, 6);
        for (int i = count - 1; i > at; i--) choices[i] = choices[i - 1];
        choices[at] = {p.id, off, point};
    }
    ReleaseSRWLockShared(&g_lock);
    uint64_t id = 0;
    for (int i = 0; i < count && !id; i++)
        if (!aim.visible || aim.magic || CanSee(pawn, from, choices[i].point)) id = choices[i].id;
    AcquireSRWLockExclusive(&g_lock);
    g_target = {id, now};
    for (auto it = g_people.begin(); it != g_people.end();) it = now - it->second.time > 2000 ? g_people.erase(it) : std::next(it);
    ReleaseSRWLockExclusive(&g_lock);
}

// Where the target is now, and where to aim to hit it.
bool TargetPoint(const Vector& from, const Vector& forward, const Aim& aim, const Flying* flying, Vector& at, Vector& lead) {
    AcquireSRWLockShared(&g_lock);
    auto e = g_target.id && GetTickCount64() - g_target.time < 300 ? g_people.find(g_target.id) : g_people.end();
    bool found = e != g_people.end() && PartOf(e->second.person, aim.part, from, forward, at);
    if (found) lead = Lead(from, at, e->second.velocity, flying ? *flying : g_flying);
    ReleaseSRWLockShared(&g_lock);
    return found;
}

float Wrapped(float angle) { return std::remainder(angle, 6.2831853f); }

void TurnView(Object* pawn, const Vector& from, const Vector& forward, const Aim& aim) {
    static double last, turned;
    static Vector before;
    double now = Seconds();
    if (now - turned < 0.1 && !memcmp(&before, &forward, sizeof(forward))) return;  // the last turn does not show yet
    float seconds = std::min(float(now - last), 0.1f);
    last = now;
    Vector at, lead;
    if (!g_aimHeld || !TargetPoint(from, forward, aim, nullptr, at, lead)) return;
    Vector way = Unit(lead - from);
    // The view can differ a little from the angles, because of recoil and how the weapon sways. So the angles
    // are changed by how far the view is off.
    float up = std::asin(way.z) - std::asin(std::min(std::max(forward.z, -1.0f), 1.0f));
    float around = Wrapped(std::atan2(-way.x, way.y) - std::atan2(-forward.x, forward.y));
    float part = aim.smooth > 0.001f ? 1 - std::exp(-seconds * 3 / aim.smooth) : 1;
    Object* look = g_lookOf(pawn);
    if (!look) return;
    Vector angles = {}, local = {};
    g_getLook(look, &angles);
    if (!(std::fabs(angles.x) < 7 && std::fabs(angles.z) < 7)) return;
    angles.x = std::min(std::max(Wrapped(angles.x) + up * part, -1.45f), 1.45f);
    angles.z = Wrapped(angles.z + around * part);
    Object* handle = At<Object*>(pawn, 8);
    g_localLook(&local, &handle, &angles);
    g_setLook(look, &local);
    if (std::fabs(up) + std::fabs(around) > 0.0001f) turned = now;
    before = forward;
    static volatile LONG logged;
    if (!InterlockedExchange(&logged, 1)) Log("Aim: first turn of the view, by %.1f and %.1f degrees", up * part * 57.29578f, around * part * 57.29578f);
}

// After the game's own work on the camera, and before third person moves it.
void AimView(Object* camera) {
    if (!camera[kCameraActive]) return;
    Object *render = g_renderCamera(camera), *pawn = g_pawnOf(camera);
    if (!render || !pawn) return;
    Vector from = At<Vector>(render, kEye), forward = At<Vector>(render, kForward);
    if (g_behind.render == render && !memcmp(&g_behind.eye, &from, sizeof(from))) return;  // not worked out again since it was moved
    if (std::fabs(Dot(forward, forward) - 1) > 0.02f) return;
    Aim aim = CurrentAim();
    PickTarget(pawn, from, forward, aim);
    if (aim.mode == kSnapAim) TurnView(pawn, from, forward, aim);
}

// Turns the bullets that the player has just fired to the target, before the game asks what is in their way.
// The pellets of one shot keep their places next to each other.
void AimBullets(Object* strategy, Object* weapon, Bullet* bullets, int count) {
    Aim aim = CurrentAim();
    Object *first = At<Object*>(strategy, kFlying), *values = At<Object*>(strategy, kStrategyValues);
    bool done[kMostBullets] = {};
    for (int i = 0; i < count; i++) {
        if (done[i] || At<float>(first + i * kBulletSize, kBulletFlown) > 0.01f) continue;
        Vector middle = {0, 0, 0}, from = bullets[i].at;
        for (int k = i; k < count; k++)
            if (bullets[k].mark == bullets[i].mark && bullets[k].flown <= 0.01f) middle = middle + Unit(bullets[k].way);
        middle = Unit(middle);
        Vector velocity = At<Vector>(first + i * kBulletSize, kBulletVelocity);
        Flying f = {std::sqrt(Dot(velocity, velocity)), 0, 0};
        if (values) {
            f.gravity = At<float>(values, kGravity) * At<float>(weapon, kWeaponGravity);
            f.from = At<float>(values, kFallsFrom) * At<float>(weapon, kWeaponFallsFrom);
        }
        if (!(f.gravity > -200 && f.gravity <= 0) || !(f.from >= 0)) f.gravity = f.from = 0;
        AcquireSRWLockExclusive(&g_lock);
        g_flying = f;
        ReleaseSRWLockExclusive(&g_lock);
        Vector at, lead;
        if (Dot(middle, middle) < 0.5f || !(aim.magic || aim.mode == kSilentAim) || !TargetPoint(from, middle, aim, &f, at, lead)) return;
        Vector way = Unit((aim.magic ? at : lead) - from);
        // The rotation from the middle of the shot to the target.
        Vector axis = Cross(middle, way);
        float cosine = Dot(middle, way);
        if (cosine < -0.99f) return;
        auto turned = [&](const Vector& v) { return v * cosine + Cross(axis, v) + axis * (Dot(axis, v) / (1 + cosine)); };
        for (int k = i; k < count; k++) {
            if (bullets[k].mark != bullets[i].mark || bullets[k].flown > 0.01f) continue;
            done[k] = true;
            Object* b = first + k * kBulletSize;
            Bullet& mine = bullets[k];
            mine.way = turned(mine.way);
            mine.step = turned(mine.step);
            velocity = turned(At<Vector>(b, kBulletVelocity));
            memcpy(b + 0x1C, &mine.step, sizeof(Vector));
            memcpy(b + 0x28, &mine.way, sizeof(Vector));
            memcpy(b + kBulletVelocity, &velocity, sizeof(Vector));
            if (!aim.magic) continue;
            // The game puts a bullet that has not flown yet back to the eye, so this one has flown a little.
            Vector start = at - way * std::min(0.35f, 0.5f * Length(at, from));
            float flown = 0.02f;
            memcpy(b + 0x10, &start, sizeof(start));
            memcpy(b + kBulletFlown, &flown, sizeof(flown));
        }
        static volatile LONG logged;
        if (!InterlockedExchange(&logged, 1))
            Log("Aim: first bullet turned by %.1f degrees, %.0f m, speed %.0f m/s, gravity %.1f after %.0f m", std::acos(std::min(cosine, 1.0f)) * 57.29578f,
                Length(at, from), f.speed, f.gravity, f.from);
    }
}

void InstallAim() {
    bool ok = g_viewWorks && g_thirdWorks && g_tracersWork && Resolve(kLookOf, g_lookOf) && Resolve(kGetLook, g_getLook) &&
              Resolve(kLocalLook, g_localLook) && Resolve(kSetLook, g_setLook) && Resolve(kBodyOf, g_bodyOf);
    if (!ok) InterlockedExchange(&g_aimWorks, 0);
    Log(ok ? "Aim: ready" : "Aim: the game's code is not what was expected");
    InterlockedExchange(&g_aimReady, ok);
}

void SetAim(const Aim& aim) {
    AcquireSRWLockExclusive(&g_lock);
    g_aim = aim;
    ReleaseSRWLockExclusive(&g_lock);
    InterlockedExchange(&g_aimOn, aim.On());
}

void HoldAim(bool held) { InterlockedExchange(&g_aimHeld, held); }
bool AimWorks() { return g_aimWorks && g_viewWorks && g_tracersWork; }

bool HasTarget() {
    AcquireSRWLockShared(&g_lock);
    bool has = g_aimOn && g_target.id && GetTickCount64() - g_target.time < 300;
    ReleaseSRWLockShared(&g_lock);
    return has;
}

}  // namespace entities

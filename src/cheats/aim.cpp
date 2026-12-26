// Aim assistance: picks a target, and turns the view or the bullets to it.
#include "internal.h"

#include <algorithm>
#include <cmath>

namespace entities {

volatile LONG g_aimOn, g_aimReady, g_aimWorks = 1;  // ready: the functions are known
volatile LONG g_aimHeld, g_mayShoot;

using LocalLookFn = Vector* (*)(Vector* out, Object** handle, const Vector* angles);
using SetLookFn = void (*)(Object* look, const Vector* angles);

LookOfFn g_lookOf;
GetLookFn g_getLook;
LocalLookFn g_localLook;
SetLookFn g_setLook;
Aim g_aim;  // guarded by g_lock, like the next three

struct Target { uint64_t id; ULONGLONG time; bool clear; };  // clear: nothing is in the way

Target g_target;

Sight g_sight;

// How the player's last weapons shoot, the newest first, and the weapon in their hands.
struct Shoots { Object* weapon; Flying flying; ULONGLONG time; };

Shoots g_shoots[8];
Object* g_inHands;

Aim CurrentAim() {
    AcquireSRWLockShared(&g_lock);
    Aim a = g_aim;
    ReleaseSRWLockShared(&g_lock);
    return a;
}

void RememberFlying(Object* weapon, const Flying& flying) {
    AcquireSRWLockExclusive(&g_lock);
    if (!weapon) weapon = g_inHands;
    int i = 0;
    while (i < 7 && g_shoots[i].weapon != weapon) i++;
    for (; i > 0; i--) g_shoots[i] = g_shoots[i - 1];
    g_shoots[0] = {weapon, flying, GetTickCount64()};
    ReleaseSRWLockExclusive(&g_lock);
}

// Of the next shot. What was fired just now counts most, as a mounted weapon may not be the one in the hands.
Flying NextFlying() {
    AcquireSRWLockShared(&g_lock);
    Flying f = {};
    if (!g_inHands || GetTickCount64() - g_shoots[0].time < 1000) f = g_shoots[0].flying;
    else for (const Shoots& s : g_shoots) if (s.weapon == g_inHands) { f = s.flying; break; }
    ReleaseSRWLockShared(&g_lock);
    return f;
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

// Where to aim to hit a moving target with something that takes time and falls.
Vector Lead(const Vector& from, const Vector& point, const float* velocity, const Flying& f) {
    if (!(f.speed > 1)) return point;
    Vector v = {velocity[0], velocity[1], velocity[2]};
    float time = Length(point, from) / f.speed;
    for (int i = 0; i < 12; i++) {
        Vector to = point + v * std::min(time, 3.0f);
        float fall = std::max(0.0f, time - f.from / f.speed);
        to.z -= 0.5f * f.early * time * time + 0.5f * (f.gravity - f.early) * fall * fall;  // both are negative
        time = Length(to, from) / f.speed;
        if (!(time < 10)) return point;  // too far for it
        if (i == 11) return to;
    }
    return point;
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
    bool clear = false;
    for (int i = 0; i < count && !id; i++) {
        clear = aim.magic || ((aim.visible || aim.shoot) && CanSee(pawn, from, choices[i].point));
        if (clear || !aim.visible) id = choices[i].id;
    }
    AcquireSRWLockExclusive(&g_lock);
    g_target = {id, now, clear};
    for (auto it = g_people.begin(); it != g_people.end();) it = now - it->second.time > 2000 ? g_people.erase(it) : std::next(it);
    ReleaseSRWLockExclusive(&g_lock);
}

uint64_t CurrentTarget() {
    AcquireSRWLockShared(&g_lock);
    uint64_t id = GetTickCount64() - g_target.time < 300 ? g_target.id : 0;
    ReleaseSRWLockShared(&g_lock);
    return id;
}

bool PointOn(uint64_t target, const Vector& from, const Vector& forward, const Aim& aim, const Flying& flying, Vector& at, Vector& lead) {
    AcquireSRWLockShared(&g_lock);
    auto e = target ? g_people.find(target) : g_people.end();
    bool found = e != g_people.end() && GetTickCount64() - e->second.time < 600 && PartOf(e->second.person, aim.part, from, forward, at);
    if (found) lead = Lead(from, at, e->second.velocity, flying);
    ReleaseSRWLockShared(&g_lock);
    return found;
}

// The same for the target now, and without flying for the next shot.
bool TargetPoint(const Vector& from, const Vector& forward, const Aim& aim, const Flying* flying, Vector& at, Vector& lead) {
    return PointOn(CurrentTarget(), from, forward, aim, flying ? *flying : NextFlying(), at, lead);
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
    AcquireSRWLockExclusive(&g_lock);
    g_sight = {from, forward, pawn, GetTickCount64()};
    ReleaseSRWLockExclusive(&g_lock);
    LookFar(pawn, from, forward);
    if (!g_aimOn) return;
    Aim aim = CurrentAim();
    PickTarget(pawn, from, forward, aim);
    if (aim.mode == kSnapAim) TurnView(pawn, from, forward, aim);
}

Sight CurrentSight() {
    AcquireSRWLockShared(&g_lock);
    Sight s = g_sight;
    ReleaseSRWLockShared(&g_lock);
    if (GetTickCount64() - s.time > 300) s.pawn = nullptr;
    return s;
}

bool IsGun(Object* weapon) {
    Object* strategy = At<Object*>(weapon, kWeaponStrategy);
    if (!strategy || At<uint8_t*>(strategy, 0) != g_game.base + kBulletStrategyTable) return false;
    Object* entity = At<Object*>(At<Object*>(weapon, 8), 0x10);
    return entity && At<uint8_t>(entity, kEntityShown) & 0x80;  // not in the holster
}

Object* InHands() {
    AcquireSRWLockShared(&g_lock);
    Object* held = g_inHands;
    ReleaseSRWLockShared(&g_lock);
    return held;
}

void NoteHands(Object* pawn) {
    if (!g_heldWeapon || !g_aimWorks || !(g_aimOn || g_traceMine || g_bendOn)) return;
    Object* held = nullptr;
    auto hands = [&] { held = HeldWeapon(pawn); };
    if (!Guarded(hands)) { held = nullptr; AimFailed("the weapon in the player's hands"); }
    AcquireSRWLockExclusive(&g_lock);
    g_inHands = held;
    ReleaseSRWLockExclusive(&g_lock);
}

// Tells the pawn the wish that the trigger gives. The game decides whether and how fast the weapon fires. With guns that
// need a pull for each shot it takes the wish back after one, and the next frame gives it again.
void Autoshoot(Object* pawn) {
    if (!g_aimOn || !g_aimReady || !g_aimWorks || !g_heldWeapon) return;
    if (!g_mayShoot || !g_wish) return;
    Object* held = InHands();
    Aim aim = CurrentAim();
    Sight sight = CurrentSight();
    if (!aim.shoot || sight.pawn != pawn) return;
    AcquireSRWLockShared(&g_lock);
    bool clear = g_target.clear;
    ReleaseSRWLockShared(&g_lock);
    Vector at, lead;
    if (!clear || !TargetPoint(sight.from, sight.forward, aim, nullptr, at, lead)) return;
    if (aim.mode == kSnapAim && !aim.magic) {  // the bullet goes where the player looks, so that has to be on the target
        if (!g_aimHeld) return;
        Vector way = lead - sight.from;
        Vector beside = Cross(sight.forward, way);
        if (Dot(way, sight.forward) <= 0 || Dot(beside, beside) > kOnTarget * kOnTarget) return;
    }
    auto shoot = [&] {
        Object *state = At<Object*>(pawn, kPawnState), *weapon = held;
        if (!state || At<uint8_t>(state, kTrigger) || !weapon || !IsGun(weapon)) return;  // the player's own finger comes first
        g_wish(pawn, kWishToShoot, kShootWishTime);
        static volatile LONG logged;
        if (!InterlockedExchange(&logged, 1)) Log("Aim: first shot by itself, at a target %.0f m away", Length(at, sight.from));
    };
    if (!Guarded(shoot)) AimFailed("the weapon in the player's hands");
}

// Turns the bullets that the player has just fired to the target, before the game asks what is in their way.
// In a sprint, shots without a target are kept on where the player looks. The game already does so, seen in its log.
// The pellets of one shot keep their places next to each other.
void AimBullets(Object* strategy, Object* weapon, Bullet* bullets, int count) {
    Aim aim = CurrentAim();
    Object *first = At<Object*>(strategy, kFlying), *values = At<Object*>(strategy, kStrategyValues);
    bool done[kMostBullets] = {};
    Sight sight = CurrentSight();
    Object* state = g_sprintFire && sight.pawn ? At<Object*>(sight.pawn, kPawnState) : nullptr;
    bool sprints = state && At<uint8_t>(state, kSprints) & 0x80;
    bool guided = IsGuided(&Ballistics::bullets) && !(g_hitscan && g_hitscanWorks);
    bool turns = !guided && (aim.magic || aim.mode == kSilentAim || (sprints && aim.mode == kSnapAim && g_aimHeld));
    for (int i = 0; i < count; i++) {
        if (done[i] || At<float>(first + i * kBulletSize, kBulletFlown) > 0.01f) continue;
        Vector middle = {0, 0, 0}, from = bullets[i].at;
        for (int k = i; k < count; k++)
            if (bullets[k].mark == bullets[i].mark && bullets[k].flown <= 0.01f) middle = middle + Unit(bullets[k].way);
        middle = Unit(middle);
        Vector velocity = At<Vector>(first + i * kBulletSize, kBulletVelocity);
        Flying f = {std::sqrt(Dot(velocity, velocity)), 0, 0, 0};
        if (values) {
            f.gravity = At<float>(values, kGravity) * At<float>(weapon, kWeaponGravity);
            f.from = At<float>(values, kFallsFrom) * At<float>(weapon, kWeaponFallsFrom);
        }
        if (!(f.gravity > -200 && f.gravity <= 0) || !(f.from >= 0)) f.gravity = f.from = 0;
        f = ArrivesAtOnce(strategy) ? Flying{} : OfBullet(strategy, f);
        RememberFlying(weapon, f);
        Vector at, lead;
        if (Dot(middle, middle) < 0.5f) return;
        bool found = turns && TargetPoint(from, sprints ? sight.forward : middle, aim, &f, at, lead);
        if (!found && !sprints) return;
        Vector way = found ? Unit((aim.magic ? at : lead) - from) : sight.forward;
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
            if (!found || !aim.magic) continue;
            // The game puts a bullet that has not flown yet back to the eye, so this one has flown a little.
            Vector start = at - way * std::min(0.35f, 0.5f * Length(at, from));
            float flown = 0.02f;
            memcpy(b + 0x10, &start, sizeof(start));
            memcpy(b + kBulletFlown, &flown, sizeof(flown));
        }
        static volatile LONG logged, sprinted;
        if (sprints && InterlockedIncrement(&sprinted) <= 8)
            Log("Aim: shot in a sprint turned by %.1f degrees to %s", std::acos(std::min(cosine, 1.0f)) * 57.29578f, found ? "the target" : "where the player looks");
        if (found && !InterlockedExchange(&logged, 1))
            Log("Aim: first bullet turned by %.1f degrees, %.0f m, speed %.0f m/s, gravity %.1f after %.0f m", std::acos(std::min(cosine, 1.0f)) * 57.29578f,
                Length(at, from), f.speed, f.gravity, f.from);
    }
}

void InstallAim() {
    bool ok = g_viewWorks && g_thirdWorks && g_tracersWork && Resolve(kLookOf, g_lookOf) && Resolve(kGetLook, g_getLook) &&
              Resolve(kLocalLook, g_localLook) && Resolve(kSetLook, g_setLook) && Resolve(kBodyOf, g_bodyOf);
    if (!Resolve(kWish, g_wish)) {
        g_wish = nullptr;
        Log("Aim: the trigger was not found, so there is no autoshoot");
    }
    if (!ok) InterlockedExchange(&g_aimWorks, 0);
    Log(ok ? "Aim: ready" : "Aim: the game's code is not what was expected");
    if (ok) InstallFlyers(true);
    InterlockedExchange(&g_aimReady, ok);
}

void SetAim(const Aim& aim) {
    AcquireSRWLockExclusive(&g_lock);
    g_aim = aim;
    ReleaseSRWLockExclusive(&g_lock);
    InterlockedExchange(&g_aimOn, aim.On());
}

void AllowShooting(bool allowed) { InterlockedExchange(&g_mayShoot, allowed); }
void HoldAim(bool held) { InterlockedExchange(&g_aimHeld, held); }
bool AimWorks() { return g_aimWorks && g_viewWorks && g_tracersWork; }

bool HasTarget() {
    AcquireSRWLockShared(&g_lock);
    bool has = g_aimOn && g_target.id && GetTickCount64() - g_target.time < 300;
    ReleaseSRWLockShared(&g_lock);
    return has;
}

}  // namespace entities

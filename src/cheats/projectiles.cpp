// What flies from a weapon: bullets that arrive at once, and arrows, rockets and the like that go to the target.
#include "internal.h"

#include <algorithm>
#include <cmath>

namespace entities {

// ---------------------------------------------------------------- bullets that arrive at once

volatile LONG g_hitscan, g_hitscanWorks = 1;

// The game drops a bullet when its life is over. Until it begins to fall it moves by the same step in each update, and after
// that by its speed times the time that passed. So a new bullet gets a step and a speed that take it through its whole range
// now, and a life that ends with this update. The hit itself stays the game's.
void HurryBullets(Object* strategy, int count, float seconds, Hurry* hurries) {
    Object *first = At<Object*>(strategy, kFlying), *values = At<Object*>(strategy, kStrategyValues);
    if (!values || !At<uint8_t>(values, kFliesSlowly) || !(seconds > 1e-5f)) return;
    for (int i = 0; i < count; i++) {
        Object* b = first + i * kBulletSize;
        if (At<float>(b, kBulletFlown) > 0.03f) continue;
        Hurry h = {true, At<Vector>(b, kBulletStep), At<Vector>(b, kBulletVelocity), At<float>(b, kBulletLife)};
        float age = At<float>(b, kBulletAge), left = h.life - age, speed = std::sqrt(Dot(h.velocity, h.velocity));
        if (!(left > seconds && left < 1000 && speed > 1 && speed < 100000)) continue;
        Vector fast = h.velocity * (left / seconds), step = h.velocity * left;
        memcpy(b + kBulletStep, &step, sizeof(step));
        float life = age + seconds;
        memcpy(b + kBulletVelocity, &fast, sizeof(fast));
        memcpy(b + kBulletLife, &life, sizeof(life));
        hurries[i] = h;
        static volatile LONG logged;
        if (!InterlockedExchange(&logged, 1)) Log("Hitscan: first bullet, %.0f m/s for %.0f m, now at once", speed, speed * left);
    }
}

// The speed also decides how hard a hit pushes, so it goes back. Without a ray the bullet waits for the next update.
void CalmBullets(Object* strategy, int count, const Hurry* hurries) {
    Object* first = At<Object*>(strategy, kFlying);
    int now = int(At<uint32_t>(strategy, kFlying + 0xC) & 0x7fffffff);
    for (int i = 0; first && i < count && i < now; i++) {
        if (!hurries[i].on) continue;
        Object* b = first + i * kBulletSize;
        memcpy(b + kBulletVelocity, &hurries[i].velocity, sizeof(Vector));
        if (At<int>(b, 0) != -1) continue;
        memcpy(b + kBulletStep, &hurries[i].step, sizeof(Vector));
        memcpy(b + kBulletLife, &hurries[i].life, sizeof(float));
    }
}

void HitscanFailed() {
    if (InterlockedExchange(&g_hitscanWorks, 0)) Log("Hitscan: a bullet is not built as expected, so bullets keep their speed until the next start");
}

bool ArrivesAtOnce(Object* strategy) {
    if (!g_hitscan || !g_hitscanWorks) return false;
    Object* values = At<Object*>(strategy, kStrategyValues);
    return values && At<uint8_t>(values, kFliesSlowly);
}

void SetHitscan(bool on) { InterlockedExchange(&g_hitscan, on); }
bool HitscanWorks() { return g_hitscanWorks && g_tracersWork; }

// ---------------------------------------------------------------- things that fly by themselves

UpdateFn g_flyers[kFlyerClasses];
bool g_flyerHooked[kFlyerClasses];
volatile LONG g_steerWorks = 1, g_traceFlyersWork = 1;
bool g_steerReady;

PlaceFn g_place;
TurnFn g_turn;
AnglesOfFn g_anglesOf;
RigidOfFn g_rigidOf;
FaceFn g_faceArrow;

// Something the player has shot that was looked at already.
struct Steered {
    uint64_t id, target;
    bool over;               // nothing more to do for it
    // To see in the log whether it flies as thought.
    Vector from, speed;
    Flying flying;
    double started;
};

SRWLOCK g_steerLock = SRWLOCK_INIT;  // guards the next two
Steered g_steered[16];
int g_nextSteered;

Vector VelocityOf(Object* rigid) {
    Vector v = {};
    At<Vector* (*)(Object*, Vector*)>(At<Object*>(rigid, 0), kGetVelocityIndex * 8)(rigid, &v);
    return v;
}

void SetVelocity(Object* rigid, const Vector& v) {
    Vector copy = v;
    At<void (*)(Object*, const Vector*)>(At<Object*>(rigid, 0), kSetVelocityIndex * 8)(rigid, &copy);
}

// How it falls from now on.
Flying FlyingOf(Object* self, FlyerKind kind, Object* body, float speed) {
    Vector g = At<Vector>(body, kBodyGravity - 8);
    Object* world = At<Object*>(g_game.base, kPhysicsWorld);
    if (g.x == -1 && g.y == -1 && g.z == -1) g.z = world ? At<float>(world, kWorldGravity + 8) : 0;
    Flying f = {speed, g.z, 0, g.z};
    if (kind == kArrow && At<int>(self, kArrowState) == 1) {
        Object* values = At<Object*>(self, kArrowValues);
        f.gravity = At<float>(values, kArrowFalls) + At<float>(self, kArrowAddedGravity);
        f.from = At<uint8_t>(values, kArrowByDistance) ? At<float>(self, kArrowStraight) : At<float>(values, kArrowTime) * At<float>(self, kArrowDrawn) * speed;
    }
    if (kind == kRocket && At<int>(self, kRocketState) > 2) f.gravity = f.early = 0;  // its engine holds it up
    static volatile LONG lines;
    if (kind != kRocket && InterlockedIncrement(&lines) <= 6) Log("Aim: it flies at %.0f m/s, gravity %.2f, and %.2f after %.1f m", speed, f.early, f.gravity, f.from);
    if (!(f.gravity > -200 && f.gravity <= 0)) f.gravity = 0;
    if (!(f.early > -200 && f.early <= 0)) f.early = 0;
    if (!(f.from >= 0)) f.from = 0;
    return f;
}

bool HasLaunched(Object* self, FlyerKind kind) { return At<uint8_t>(self, kind == kArrow ? kArrowFlags : kFlyerFlags) & 1; }
bool Sticks(Object* self, FlyerKind kind) { return kind == kArrow && At<uint8_t>(self, kArrowFlags) & kArrowSticks; }
bool IsFresh(Object* self, FlyerKind kind) { return At<float>(self, kind == kArrow ? kArrowAge : kind == kRocket ? kRocketAge : kSimpleAge) < 0.15f; }

bool IsPlayersShot(Object* self, FlyerKind kind) {
    if (kind == kRocket) return IsPlayersHandle(At<Object*>(self, kRocketOwner));
    AcquireSRWLockShared(&g_lock);
    Object* player = g_player;
    ReleaseSRWLockShared(&g_lock);
    return player && At<uint64_t>(self, kind == kArrow ? kArrowOwner : kSimpleOwner) == At<uint64_t>(player, 0);
}

bool IsSteered(uint64_t id) {
    AcquireSRWLockShared(&g_steerLock);
    bool known = std::any_of(std::begin(g_steered), std::end(g_steered), [&](const Steered& s) { return s.id == id; });
    ReleaseSRWLockShared(&g_steerLock);
    return known;
}

void Steer(Object* self, FlyerKind kind) {
    static const char* const kNames[] = {"thing", "thing", "arrow", "rocket"};
    Object* handle = At<Object*>(self, 8);
    Object* entity = handle ? At<Object*>(handle, 0x10) : nullptr;
    if (!entity) return;
    uint64_t id = At<uint64_t>(handle, 0);
    bool launched = HasLaunched(self, kind) && !Sticks(self, kind);
    AcquireSRWLockExclusive(&g_steerLock);
    Steered known = {};
    int slot = -1;
    for (int i = 0; i < 16; i++) if (g_steered[i].id == id) { slot = i; known = g_steered[i]; }
    if (slot >= 0 && !launched) { g_steered[slot] = {}; slot = -1; }  // it can be shot again
    ReleaseSRWLockExclusive(&g_steerLock);
    if (!launched) return;
    double now = Seconds();
    if (slot >= 0 && known.over) {
        if (known.started && now - known.started > 0.4) {
            float t = float(now - known.started);
            float fall = std::max(0.0f, t - known.flying.from / known.flying.speed);
            Vector at = At<Vector>(entity, 0x60), hoped = known.from + known.speed * t;
            hoped.z += 0.5f * known.flying.early * t * t + 0.5f * (known.flying.gravity - known.flying.early) * fall * fall;
            AcquireSRWLockExclusive(&g_steerLock);
            if (g_steered[slot].id == id) g_steered[slot].started = 0;
            ReleaseSRWLockExclusive(&g_steerLock);
            static volatile LONG lines;
            if (InterlockedIncrement(&lines) <= 20) Log("Aim: %s after %.2f s and %.1f m is %.2f m beside the way that was expected", kNames[kind], t, Length(at, known.from), Length(at, hoped));
        }
        return;
    }
    if (slot < 0 && !IsFresh(self, kind)) return;  // in the air before
    if (!IsPlayersShot(self, kind) || IsGuided(&Ballistics::arrows)) return;
    Object* rigid = g_rigidOf(self);
    Object* body = rigid ? At<Object*>(rigid, kRigidBody) : nullptr;
    if (!body) {
        static volatile LONG logged;
        if (!InterlockedExchange(&logged, 1)) Log("Aim: a kind of %s without the usual body, so it is not aimed", kNames[kind]);
        return;
    }
    Vector velocity = VelocityOf(rigid), from = At<Vector>(entity, 0x60);
    float speed = std::sqrt(Dot(velocity, velocity));
    if (!(speed > 1 && speed < 5000)) return;  // it does not move yet
    Flying f = OfFlyer(kind, FlyingOf(self, kind, body, speed));
    if (slot < 0) RememberFlying(nullptr, f);

    Aim aim = CurrentAim();
    Vector way = velocity * (1 / speed), at, lead;
    uint64_t target = slot >= 0 ? known.target : CurrentTarget();
    bool found = (aim.magic || aim.mode == kSilentAim || (aim.mode == kSnapAim && (slot >= 0 || g_aimHeld))) && target && PointOn(target, from, way, aim, f, at, lead);
    float cosine = found ? Dot(way, Unit(lead - from)) : 1;
    // With snap the player looks to the target already, and only what the speed changes is left. Not when the view is still on its way.
    if (slot < 0 && aim.mode == kSnapAim && !aim.magic && cosine < 0.98f) found = false;
    // It has gone by, or is there.
    if (slot >= 0 && found && (cosine < 0.2f || Length(at, from) < 1.5f)) found = false;
    Steered s = known;
    if (slot < 0) s = {id, target, false, {}, {}, f, 0};
    s.over = !found || kind != kRocket || aim.magic;
    if (found) {
        if (aim.magic) {
            Vector to = Unit(at - from), start = at - to * std::min(1.0f, 0.5f * Length(at, from));
            g_place(entity, &start, 0);
            from = start;
            way = to;
        } else way = Unit(lead - from);
        velocity = way * speed;
        SetVelocity(rigid, velocity);
        if (kind == kArrow) g_faceArrow(self);
        else {
            Vector angles = {};
            g_anglesOf(&angles, &way);
            g_turn(entity, &angles);
        }
    }
    if (kind != kRocket && !aim.magic && !g_bendOn) { s.from = from; s.speed = velocity; s.flying = f; s.started = now; }
    AcquireSRWLockExclusive(&g_steerLock);
    if (slot < 0) { slot = g_nextSteered; g_nextSteered = (g_nextSteered + 1) % 16; }
    g_steered[slot] = s;
    ReleaseSRWLockExclusive(&g_steerLock);
    static volatile LONG lines;
    if (known.id != id && InterlockedIncrement(&lines) <= 20)
        Log("Aim: %s of the player, %.0f m/s, gravity %.1f after %.0f m, %s by %.1f degrees, %.0f m", kNames[kind], speed, f.gravity, f.from, found ? "turned to the target" : "no target, turned",
            std::acos(std::min(std::max(cosine, -1.0f), 1.0f)) * 57.29578f, found ? Length(at, from) : 0);
}

// The way it takes, for the tracers. It starts at the player's hand or eye, and is drawn from the muzzle.
void Trace(Object* self, FlyerKind kind) {
    if (!HasLaunched(self, kind)) return;
    Object* handle = At<Object*>(self, 8);
    Object* entity = handle ? At<Object*>(handle, 0x10) : nullptr;
    if (!entity) return;
    Vector at = At<Vector>(entity, 0x60), aside = {};
    bool isNew = IsFresh(self, kind), mine = isNew && IsPlayersShot(self, kind);
    if (isNew && !(mine ? g_traceMine : g_traceOthers)) return;
    if (mine) {
        Object* weapon = InHands();
        auto look = [&] {
            Object* strategy = weapon ? At<Object*>(weapon, kWeaponStrategy) : nullptr;
            Vector muzzle;
            if (strategy && Muzzle(strategy, true, muzzle) && Length(muzzle, at) < 4) aside = muzzle - at;
        };
        if (!Guarded(look)) aside = {};
    }
    FollowShot(self, At<uint64_t>(handle, 0), isNew, mine, at, aside, Sticks(self, kind));
    static volatile LONG logged[4];
    if (isNew && !InterlockedExchange(&logged[kind], 1)) Log("Tracers: first projectile of kind %d, %s, from %.1f %.1f %.1f", int(kind), mine ? "the player's" : "somebody's", at.x, at.y, at.z);
}

bool IsNewRocket(Object* self) {
    float age = 0;
    auto look = [&] { age = At<float>(self, kRocketAge); };
    return Guarded(look) && age <= 0;
}

// Arrows do not look at the phase, the others only do something in phase 1.
template <int N>
void FlyerUpdate(Object* self, float seconds, uint64_t phase, uint64_t unused) {
    constexpr FlyerKind kKind = kFlyerKinds[N];
    FlyerBend bend = {};
    if (g_state == LONG(State::kRunning)) {
        if (kFlyerKinds[N] == kPlain || (kFlyerKinds[N] == kSimple && !HasLaunched(self, kSimple))) FollowFlyer(self, kFlyers[N].table);
        if (kFlyerKinds[N] != kPlain && (g_traceMine || g_traceOthers) && g_traceFlyersWork) {
            auto trace = [&] { Trace(self, kFlyerKinds[N]); };
            if (!Guarded(trace) && InterlockedExchange(&g_traceFlyersWork, 0)) Log("Tracers: a projectile is not built as expected, so they have no tracers until the next start");
        }
        bool bends = kKind != kPlain && (uint32_t(phase) == 1 || kKind == kArrow) && g_bendOn && g_bendWorks && g_steerReady;
        auto prepare = [&] { BendFlyer(self, kKind, bend); };
        // A rocket in the air first gets back its own velocity, so that it can be turned. A new one is turned first.
        bool early = bends && kKind == kRocket && !IsNewRocket(self);
        if (early && !Guarded(prepare)) BendFailed("what flies");
        if (kFlyerKinds[N] != kPlain && (uint32_t(phase) == 1 || kFlyerKinds[N] == kArrow) && g_aimOn && g_aimReady && g_aimWorks && g_steerReady && g_steerWorks) {
            auto steer = [&] { Steer(self, kFlyerKinds[N]); };
            if (!Guarded(steer) && InterlockedExchange(&g_steerWorks, 0))
                Log("Aim: what flies is not built as expected, so arrows and rockets are not aimed until the next start");
        }
        if (bends && !early && !Guarded(prepare)) BendFailed("what flies");
    }
    g_flyers[N](self, seconds, phase, unused);
    auto change = [&] { BentFlyer(self, kKind, bend, seconds); };
    if (bend.on && !Guarded(change)) BendFailed("what flies");
    if (kKind == kArrow && g_state == LONG(State::kRunning)) NoticeThrow(self);
}

constexpr UpdateFn kFlyerDetours[kFlyerClasses] = {FlyerUpdate<0>, FlyerUpdate<1>, FlyerUpdate<2>, FlyerUpdate<3>};

// Both the tracers of throws and the aim assistance need these. The update of each class is swapped only once.
bool InstallFlyers(bool steer) {
    static bool done;
    if (!done) {
        done = true;
        for (int i = 0; i < kFlyerClasses; i++) g_flyerHooked[i] = Is(kFlyers[i], kFlyerIndex) && Swap(kFlyers[i], kFlyerIndex, kFlyerDetours[i], g_flyers[i]);
    }
    if (!steer) return g_flyerHooked[0] && g_flyerHooked[1];
    bool ok = Resolve(kPlaceEntity, g_place) && Resolve(kTurnEntity, g_turn) && Resolve(kAnglesOf, g_anglesOf) && Resolve(kRigidOf, g_rigidOf) && Resolve(kFaceArrow, g_faceArrow);
    g_steerReady = ok;
    ok = ok && g_flyerHooked[0] && g_flyerHooked[2] && g_flyerHooked[3];
    Log(ok ? "Aim: arrows and rockets are ready" : "Aim: the game's code for arrows and rockets is not what was expected");
    return ok;
}

}  // namespace entities

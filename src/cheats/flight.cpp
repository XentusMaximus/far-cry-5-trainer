// How projectiles fly: speed, falling, homing, patterns and bounces, and throws that go to the target.
#include "internal.h"

#include <algorithm>
#include <cmath>
#include <unordered_map>

namespace entities {

volatile LONG g_bendOn, g_bendWorks = 1, g_bendThrowsWork = 1;

constexpr float kUsualSpeed = 300;     // meters per second, for bullets that the game lets arrive at once
constexpr float kLongestFlight = 15;   // seconds. A slower bullet is not kept for longer than this, or than its own time
constexpr float kFarthestPrey = 150;   // meters
constexpr float kFarthestLook = 600;   // meters, of what a guided one goes to
constexpr float kPreyCone = 0.5f;      // cosine of how far beside its way something may be

SRWLOCK g_bendLock = SRWLOCK_INIT;  // guards the next ones
Ballistics g_ballistics;
struct CourseOfBullet { Course now, before; float age; };  // before: at the last update, in case the game asks for no ray
std::unordered_map<uint64_t, CourseOfBullet> g_courses;    // also of things that fly by themselves, with the number of their handle

double g_swept;

Ballistics CurrentBallistics() {
    AcquireSRWLockShared(&g_bendLock);
    Ballistics b = g_ballistics;
    ReleaseSRWLockShared(&g_bendLock);
    return b;
}

void BendFailed(const char* what) {
    if (InterlockedExchange(&g_bendWorks, 0)) Log("Projectiles: %s is not built as expected, so they fly as usual until the next start", what);
}

// ---------------------------------------------------------------- the way

Flying Changed(Flying f, const Ballistics& b, bool engine) {
    f.speed *= b.speed;
    if (engine) {  // a rocket does not fall by itself, so more than the usual is what the world pulls
        f.early = 0;
        f.gravity = b.gravity > 1 ? -kThrowGravity * (b.gravity - 1) : b.gravity < 0 ? -kThrowGravity * b.gravity : 0;
    } else {
        if (!f.gravity && (b.falls || b.gravity != 1)) f.gravity = -kThrowGravity;  // some guns have none, as their bullets arrive at once
        f.gravity *= b.gravity;
        f.early *= b.gravity;
    }
    if (b.falls == kFallsAtOnce) { f.from = 0; f.early = f.gravity; }
    if (b.falls == kFallsLater) { f.from = b.straight; f.early = 0; }
    return f;
}

// The switch for that wins over everything here.
bool AllAtOnce() { return g_hitscan && g_hitscanWorks; }

bool GoesThroughAll() {
    Ballistics b = CurrentBallistics();
    return g_bendWorks && b.bullets && b.through && !AllAtOnce();
}

Flying OfBullet(Object* strategy, const Flying& usual) {
    Ballistics b = CurrentBallistics();
    if (!g_bendWorks || !b.bullets || !b.Bends() || AllAtOnce()) return usual;
    Flying f = usual;
    Object* values = At<Object*>(strategy, kStrategyValues);
    if (!values || !At<uint8_t>(values, kFliesSlowly)) f.speed = kUsualSpeed;
    return Changed(f, b, false);
}

Flying OfFlyer(FlyerKind kind, const Flying& usual) {
    Ballistics b = CurrentBallistics();
    return g_bendWorks && b.arrows && b.Changes() && kind != kPlain ? Changed(usual, b, kind == kRocket) : usual;
}

Course StartCourse(const Vector& at, const Vector& velocity, const Flying& flying, uint64_t id) {
    Course c = {};
    c.at = at;
    c.v = velocity;
    c.flying = flying;
    c.seed = float(id * 2654435761u % 1000) * 0.0063f;
    c.seen = Seconds();
    Vector way = Unit(velocity);
    c.right = std::fabs(way.z) > 0.99f ? Vector{1, 0, 0} : Unit(Cross(way, {0, 0, 1}));
    c.up = Cross(c.right, way);
    return c;
}

// To the side and up, after some meters. It starts at the middle.
void Offset(const Ballistics& b, float seed, float along, float& right, float& up) {
    float turn = 6.2831853f * along / std::max(b.length, 1.0f), size = b.size * std::min(1.0f, along / std::max(b.length, 1.0f));
    right = up = 0;
    switch (b.path) {
    case kSpiralWay: right = std::sin(turn); up = std::cos(turn); break;
    case kWaveWay: right = std::sin(turn); break;
    case kZigzagWay: right = std::asin(std::min(std::max(std::sin(turn), -1.0f), 1.0f)) * 0.63662f; break;
    case kDrunkWay:
        right = 0.6f * std::sin(turn * 0.83f + seed) + 0.5f * std::sin(turn * 1.71f + seed * 2.3f);
        up = 0.6f * std::sin(turn * 0.97f + seed * 3.1f) + 0.5f * std::sin(turn * 1.43f + seed * 1.7f);
        break;
    }
    right *= size;
    up *= size;
}

Vector TurnedTo(const Vector& v, const Vector& to, float most) {
    float speed = std::sqrt(Dot(v, v));
    Vector way = Unit(v), goal = Unit(to), side = goal - way * Dot(goal, way);
    if (Dot(goal, goal) < 0.5f || speed < 0.01f) return v;
    float angle = std::acos(std::min(std::max(Dot(goal, way), -1.0f), 1.0f));
    if (angle <= most) return goal * speed;
    if (Dot(side, side) < 1e-8f) side = std::fabs(way.z) > 0.9f ? Vector{1, 0, 0} : Cross(way, {0, 0, 1});  // right behind it
    return (way * std::cos(most) + Unit(side) * std::sin(most)) * speed;
}

// Who is nearest to its way. The Aim page says who counts.
uint64_t FindPrey(const Vector& from, const Vector& way, const Aim& aim) {
    uint64_t best = 0;
    float most = kPreyCone;
    ULONGLONG now = GetTickCount64();
    AcquireSRWLockShared(&g_lock);
    for (const auto& e : g_people) {
        Vector point;
        if (now - e.second.time > 300 || !IsWanted(e.second.person, aim) || !PartOf(e.second.person, aim.part, from, way, point)) continue;
        Vector to = point - from;
        float distance = std::sqrt(Dot(to, to)), cosine = Dot(Unit(to), way);
        if (distance < kFarthestPrey && cosine > most) { most = cosine; best = e.first; }
    }
    ReleaseSRWLockShared(&g_lock);
    return best;
}

// Where the player looks: the first thing on the line through the middle of the view that would stop a bullet, or somebody
// beside that line who is only just missed. Worked out in each frame.
struct Looked { Vector place, speed; ULONGLONG time; };

SRWLOCK g_lookedLock = SRWLOCK_INIT;  // guards the next one. No other lock is taken while it is held
Looked g_looked;
std::vector<uint64_t> g_thrownNow;    // guarded by g_bendLock: throws that are changed

bool IsGuided(bool Ballistics::*what) {
    Ballistics b = CurrentBallistics();
    return b.path == kGuidedWay && b.*what && g_bendWorks;
}

void LookFar(Object* pawn, const Vector& from, const Vector& forward) {
    if (!g_bendOn || !g_bendWorks || CurrentBallistics().path != kGuidedWay) return;
    Object* world = At<Object*>(g_game.base, kPhysicsWorld);
    Object* player = At<Object*>(pawn, 8);
    float nearest = kFarthestLook;
    const char* what = "nothing";
    if (world) {
        Object* physics = g_physicsOf(pawn, 0);
        alignas(16) uint8_t filter[128] = {};
        Hits hits = {};
        Vector along = forward * kFarthestLook;
        void* made = g_makeFilter(filter, kBulletRays, 0);
        g_castRay(world, &from, &along, &hits, made, physics ? g_bodiesOf(physics) : nullptr, kAllHits);
        uint32_t count = hits.first ? hits.count & 0x7fffffff : 0;
        for (uint32_t i = 0; i < count && i < 256; i++) {
            float d = Length(from, At<Vector>(hits.first, i * kHitSize));
            if (d >= nearest) continue;
            Object* body = g_bodyOf(world, At<int>(hits.first, i * kHitSize + kHitBody));
            Object* handle = body ? At<Object*>(body, 8) : nullptr;
            Object* entity = handle ? At<Object*>(handle, 0x10) : nullptr;
            if (handle && (handle == player || (entity && ParentOf(entity) == player))) continue;
            if (handle) {  // what is being guided is often right in the middle of the view
                uint64_t id = At<uint64_t>(handle, 0);
                AcquireSRWLockShared(&g_bendLock);
                bool own = g_courses.count(id) || std::count(g_thrownNow.begin(), g_thrownNow.end(), id);
                ReleaseSRWLockShared(&g_bendLock);
                if (own) continue;
            }
            nearest = d;
            what = "something solid";
        }
        g_dropHits(&hits);
        g_dropFilter(filter);
    }
    Looked looked = {from + forward * nearest, {}, GetTickCount64()};
    bool open = nearest >= kFarthestLook;
    float best = 1;
    AcquireSRWLockShared(&g_lock);
    for (const auto& e : g_people) {
        const Person& p = e.second.person;
        if (p.kind == kVehicle || looked.time - e.second.time > 300) continue;
        for (const float* j : p.joints) {
            if (!j[3]) continue;
            Vector joint = {j[0], j[1], j[2]};
            float depth = Dot(joint - from, forward), beside = Length(joint, from + forward * depth);
            float allowed = std::max(0.35f, depth * 0.02f);  // birds are small
            if (depth < 1 || depth > nearest + 0.5f || beside / allowed >= best) continue;
            best = beside / allowed;
            looked.place = joint;
            looked.speed = {e.second.velocity[0], e.second.velocity[1], e.second.velocity[2]};
            open = false;
            what = p.kind == kAnimal ? "an animal" : "a person";
        }
    }
    ReleaseSRWLockShared(&g_lock);
    if (open) looked.place = from;  // see GuidedTo
    AcquireSRWLockExclusive(&g_lookedLock);
    g_looked = looked;
    ReleaseSRWLockExclusive(&g_lookedLock);
    static const char* before;
    static int lines;
    if (what != before && lines < 30) {
        lines++;
        Log("Projectiles: looking at %s, %.1f m away", what, open ? 0 : Length(looked.place, from));
    }
    before = what;
}

// The place that a guided one at a place turns to.
bool GuidedTo(const Vector& at, float speed, Vector& goal) {
    Sight sight = CurrentSight();
    if (!sight.pawn) return false;
    AcquireSRWLockShared(&g_lookedLock);
    Looked looked = g_looked;
    ReleaseSRWLockShared(&g_lookedLock);
    if (GetTickCount64() - looked.time > 300 || Length(looked.place, sight.from) < 0.01f) {  // the sky, so it stays on the line
        goal = sight.from + sight.forward * (std::max(Dot(at - sight.from, sight.forward), 0.0f) + std::max(4.0f, speed * 0.05f));
        return true;
    }
    goal = looked.place + looked.speed * std::min(Length(looked.place, at) / std::max(speed, 1.0f), 2.0f);
    return true;
}

// What it turns to now, if anything.
bool GoalOf(Course& c, const Ballistics& b, Vector& goal) {
    if (b.path == kGuidedWay) {
        return GuidedTo(c.at, std::sqrt(Dot(c.v, c.v)), goal);
    }
    if (b.path == kBoomerangWay) {
        if (c.along < b.back) return false;
        Sight sight = CurrentSight();
        if (!sight.pawn) return false;
        goal = sight.from;
        if (Length(goal, c.at) < 1.5f) c.over = true;
        return !c.over;
    }
    if (b.path != kHomingWay) return false;
    Aim aim = CurrentAim();
    Vector way = Unit(c.v), lead;
    if (!c.prey || !PointOn(c.prey, c.at, way, aim, {}, goal, lead)) c.prey = FindPrey(c.at, way, aim);
    return c.prey && PointOn(c.prey, c.at, way, aim, {}, goal, lead);
}

// The velocity for the next moment, from which place at. Everything but the pattern stays in the course.
Vector Advance(Course& c, const Ballistics& b, const Vector& at, float seconds) {
    c.at = at;
    float speed = std::sqrt(Dot(c.v, c.v)), step = speed * seconds;
    Vector goal;
    bool turns = GoalOf(c, b, goal);
    if (turns) {
        // A turn as wide as chosen, but never so wide that it goes around the goal.
        Vector to = goal - at;
        float distance = std::sqrt(Dot(to, to)), cosine = Dot(Unit(to), Unit(c.v)), sine = cosine > 0 ? std::sqrt(std::max(1 - cosine * cosine, 0.0f)) : 1;
        float radius = std::max(b.radius, 0.5f);
        if (b.path != kBoomerangWay && sine > 0.001f) radius = std::min(radius, 0.45f * distance / sine);
        c.v = TurnedTo(c.v, to, step / std::max(radius, 0.01f));
    }
    Vector out = c.v;
    if (!turns) {
        float pull = (c.along >= c.flying.from ? c.flying.gravity : c.flying.early) * seconds;
        out.z += pull * 0.5f;
        c.v.z += pull;
    }
    if (b.path >= kSpiralWay && b.path <= kDrunkWay && seconds > 1e-5f) {
        float right, up, nextRight, nextUp;
        Offset(b, c.seed, c.along, right, up);
        Offset(b, c.seed, c.along + step, nextRight, nextUp);
        // So that it does not leave the middle for good where the pattern begins beside it.
        out = out + (c.right * (nextRight - right) + c.up * (nextUp - up)) * (1 / seconds);
    }
    c.along += step;
    return out;
}

// Call with g_bendLock held.
void Sweep() {
    double now = Seconds();
    if (now - g_swept < 1) return;
    if (now - g_swept > 2.5) for (auto& c : g_courses) c.second.now.seen = now;  // the game was paused
    g_swept = now;
    for (auto it = g_courses.begin(); it != g_courses.end();) it = now - it->second.now.seen > 3 ? g_courses.erase(it) : std::next(it);
}

// ---------------------------------------------------------------- bullets

uint64_t KeyOf(Object* strategy, Object* bullet) {
    uint64_t shot = uint64_t(At<uint32_t>(bullet, 0x48)) << 16 | (At<uint32_t>(bullet, 0x40) & 0xffff);
    return (shot * 0x9e3779b97f4a7c15u) ^ reinterpret_cast<uint64_t>(strategy) ^ uint64_t(1) << 63;
}

// Lets the game drop a bullet in its next update. It needs a little time and way for that, as it asks for one more ray.
void EndBullet(Object* bullet, const Vector& way) {
    float life = At<float>(bullet, kBulletAge) + 0.0005f;
    Vector step = Unit(way) * 0.01f, velocity = Unit(way) * 20;
    memcpy(bullet + kBulletLife, &life, sizeof(life));
    memcpy(bullet + kBulletStep, &step, sizeof(step));
    memcpy(bullet + kBulletVelocity, &velocity, sizeof(velocity));
}

int BulletsOf(Object* strategy) {
    uint32_t count = At<uint32_t>(strategy, kFlying + 0xC) & 0x7fffffff;
    return At<Object*>(strategy, kFlying) && count <= 4096 ? int(count) : 0;
}

// Before phase 1, which moves a bullet by its step, or by velocity x time once it falls. Both get the same value here.
void BendBullets(Object* strategy, float seconds, bool mine) {
    Ballistics b = CurrentBallistics();
    if (mine ? !(b.bullets && b.Bends()) || AllAtOnce() : b.others == 1) return;
    Object *first = At<Object*>(strategy, kFlying), *values = At<Object*>(strategy, kStrategyValues), *weapon = At<Object*>(strategy, kStrategyWeapon);
    if (!values || !weapon || !(seconds > 1e-5f && seconds < 1)) return;
    bool slow = At<uint8_t>(values, kFliesSlowly) != 0;
    int count = BulletsOf(strategy);
    AcquireSRWLockExclusive(&g_bendLock);
    Sweep();
    auto bend = [&] {
        for (int i = 0; i < count; i++) {
            Object* bullet = first + i * kBulletSize;
            uint64_t key = KeyOf(strategy, bullet);
            auto known = g_courses.find(key);
            Vector at = At<Vector>(bullet, 0x10);
            float age = At<float>(bullet, kBulletAge);
            if (known != g_courses.end() && age < known->second.age) { g_courses.erase(known); known = g_courses.end(); }  // another shot
            if (known == g_courses.end()) {
                if (At<float>(bullet, kBulletFlown) > 0.03f || g_courses.size() > 4000) continue;  // in the air before
                Vector step = At<Vector>(bullet, kBulletStep), velocity = slow ? At<Vector>(bullet, kBulletVelocity) : Unit(step) * kUsualSpeed;
                float usual = std::sqrt(Dot(velocity, velocity)), life = slow ? At<float>(bullet, kBulletLife) : Length(step, {}) / kUsualSpeed;
                if (!(usual > 1 && usual < 100000 && life > 0 && life < 1000)) continue;
                Flying f = {usual, At<float>(values, kGravity) * At<float>(weapon, kWeaponGravity), At<float>(values, kFallsFrom) * At<float>(weapon, kWeaponFallsFrom), 0};
                if (!(f.gravity > -200 && f.gravity <= 0) || !(f.from >= 0)) f.gravity = f.from = 0;
                float times = mine ? b.speed : b.others;
                Course c = StartCourse(at, velocity * times, mine ? Changed(f, b, false) : f, key);
                c.others = !mine;
                c.bounces = mine ? b.bounces : 0;
                life = std::min(life * (mine ? b.range : 1) / times, std::max(life, kLongestFlight));
                memcpy(bullet + kBulletLife, &life, sizeof(life));
                known = g_courses.emplace(key, CourseOfBullet{c, c, -1}).first;
                static volatile LONG lines;
                if (InterlockedIncrement(&lines) <= 6)
                    Log("Projectiles: %s bullet, %s, %.0f m/s, gravity %.1f after %.0f m, for %.2f s; usually %.0f m/s", mine ? "the player's" : "somebody's", slow ? "slow" : "at once", usual * times,
                        c.flying.gravity, c.flying.from, life, usual);
            }
            CourseOfBullet& course = known->second;
            course.now.seen = Seconds();
            if (course.age == age) course.now = course.before;  // the game could not ask for its ray
            course.before = course.now;
            course.age = age;
            float time = std::min(seconds, At<float>(bullet, kBulletLife) - age);
            if (time <= 1e-5f) continue;
            static const Ballistics kPlainWay;
            Vector way = Advance(course.now, course.now.others ? kPlainWay : b, at, time), step = way * time;
            if (course.now.over) {  // it is back, or was stopped
                EndBullet(bullet, way);
                continue;
            }
            memcpy(bullet + kBulletStep, &step, sizeof(step));
            if (slow) memcpy(bullet + kBulletVelocity, &way, sizeof(way));
        }
    };
    bool fine = Guarded(bend);
    ReleaseSRWLockExclusive(&g_bendLock);
    if (!fine) BendFailed("a bullet");
}

// Phase 2 takes energy from a bullet for everything it hits, and drops it without any left. That is so much for each kind of
// thing, times a number of the weapon. With 0 there it goes through everything. For bounces the number is made very small, so
// that the bullet stays, and what it has lost tells whether it would have been stopped.
void HoldBullets(Object* strategy, BulletHold& hold) {
    Ballistics b = CurrentBallistics();
    if (!b.bullets || !(b.through || b.bounces) || AllAtOnce()) return;
    float cost = At<float>(strategy, kEnergyCost);
    if (!(cost >= 0 && cost < 1e6f)) return;
    Object* first = At<Object*>(strategy, kFlying);
    Object* world = At<Object*>(g_game.base, kPhysicsWorld);
    int count = BulletsOf(strategy);
    if (b.through) {
        float none = 0;
        hold.on = true;
        hold.cost = cost;
        memcpy(strategy + kEnergyCost, &none, sizeof(none));
        return;
    }
    if (!world || !cost) return;
    float least = 1e9f;
    for (int i = 0; i < count; i++) {
        float energy = At<float>(first + i * kBulletSize, kBulletEnergy);
        if (energy > 0) least = std::min(least, energy);
    }
    if (least > 1e8f) return;
    hold.on = true;
    hold.cost = cost;
    hold.part = std::min(1.0f, 0.25f * least / (kMostCost * cost));
    AcquireSRWLockShared(&g_bendLock);
    auto look = [&] {
        for (int i = 0; i < count && hold.count < kMostBullets; i++) {
            Object* bullet = first + i * kBulletSize;
            Object* hits = At<int>(bullet, 0) != -1 ? RayResult(world, At<int>(bullet, 0)) : nullptr;
            Object* list = hits ? At<Object*>(hits, 0) : nullptr;
            uint32_t known = list ? At<uint32_t>(hits, 0xC) : 0, found = known & 0x7fffffff;
            if (!found || found > 256) continue;
            Vector at = At<Vector>(bullet, 0x10);
            uint32_t nearest = 0;
            for (uint32_t k = 1; k < found; k++)
                if (Length(at, At<Vector>(list, k * kHitSize)) < Length(at, At<Vector>(list, nearest * kHitSize))) nearest = k;
            uint8_t swap[kHitSize];
            if (nearest) {
                memcpy(swap, list, kHitSize);
                memcpy(list, list + nearest * kHitSize, kHitSize);
                memcpy(list + nearest * kHitSize, swap, kHitSize);
            }
            Object* body = g_bodyOf(world, At<int>(list, kHitBody));
            Object* handle = body ? At<Object*>(body, 8) : nullptr;
            Object* entity = handle ? At<Object*>(handle, 0x10) : nullptr;
            Object* counters = entity ? Component(entity, g_game.countersClass()) : nullptr;
            Object* health = counters ? At<Object*>(counters, 0x48) : nullptr;
            // One hit at a time, as the others may be behind what it bounces off.
            uint32_t one = (known & 0x80000000) | 1;
            memcpy(hits + 0xC, &one, sizeof(one));
            hold.hits[hold.count++] = {KeyOf(strategy, bullet), At<float>(bullet, kBulletEnergy), At<Vector>(list, 0), At<Vector>(list, kHitNormal), hits, list, known, health && At<float>(health, 0x18) > 0};
        }
    };
    bool fine = Guarded(look);
    ReleaseSRWLockShared(&g_bendLock);
    float small = cost * hold.part;
    if (fine) memcpy(strategy + kEnergyCost, &small, sizeof(small));
    else { hold = {}; BendFailed("what a bullet has hit"); }
}

void ReleaseBullets(Object* strategy, const BulletHold& hold) {
    memcpy(strategy + kEnergyCost, &hold.cost, sizeof(hold.cost));
    if (!hold.count) return;
    Object *first = At<Object*>(strategy, kFlying), *world = At<Object*>(g_game.base, kPhysicsWorld);
    int count = BulletsOf(strategy);
    AcquireSRWLockExclusive(&g_bendLock);
    auto release = [&] {
        for (int i = 0; i < count; i++) {
            Object* bullet = first + i * kBulletSize;
            uint64_t key = KeyOf(strategy, bullet);
            const BulletHold::Hit* hit = std::find_if(hold.hits, hold.hits + hold.count, [&](const BulletHold::Hit& h) { return h.key == key; });
            if (hit == hold.hits + hold.count) continue;
            if (world && RayResult(world, At<int>(bullet, 0)) == hit->result && At<Object*>(hit->result, 0) == hit->list) memcpy(hit->result + 0xC, &hit->known, sizeof(hit->known));
            float lost = (hit->energy - At<float>(bullet, kBulletEnergy)) / hold.part, left = hit->energy - lost;
            bool stopped = left <= 0.001f * hit->energy;
            if (stopped) left = hit->energy;
            memcpy(bullet + kBulletEnergy, &left, sizeof(left));
            auto known = g_courses.find(key);
            Vector way = Unit(At<Vector>(bullet, kBulletStep)), place = hit->place + way * 0.05f;
            if (stopped && (known == g_courses.end() || hit->living || known->second.now.bounces <= 0)) {
                if (known != g_courses.end()) known->second.now.over = true;
                EndBullet(bullet, way);
            } else if (stopped) {
                Course& c = known->second.now;
                Vector n = hit->normal;
                if (std::fabs(Dot(n, n) - 1) > 0.1f) n = way * -1;
                if (Dot(n, way) > 0) n = n * -1;
                // A pattern can come in from another side than the way as a whole goes.
                Vector v = Dot(c.v, n) < 0 ? c.v : way * std::sqrt(Dot(c.v, c.v));
                Course next = StartCourse(place, v - n * (2 * Dot(v, n)), c.flying, key + c.bounces);
                next.along = c.along;
                next.bounces = c.bounces - 1;
                c = next;
                place = hit->place + n * 0.03f;
                static volatile LONG lines;
                if (InterlockedIncrement(&lines) <= 6) Log("Projectiles: a bullet bounces at %.1f %.1f %.1f, %d more", place.x, place.y, place.z, c.bounces);
            }
            memcpy(bullet + 0x10, &place, sizeof(place));
        }
    };
    bool fine = Guarded(release);
    ReleaseSRWLockExclusive(&g_bendLock);
    if (!fine) BendFailed("what a bullet has hit");
}

// ---------------------------------------------------------------- arrows, rockets and simple projectiles

// The game may have a highest speed. That is not a collision, and the rest goes on with what is left.
void Slowed(Course& c, const Vector& velocity) {
    float now = Length(velocity, {}), set = Length(c.set, {});
    if (!(now > 20 && now < set * 0.95f && now > set * 0.2f && Dot(Unit(velocity), Unit(c.set)) > 0.995f)) return;
    c.set = velocity;
    c.v = Unit(c.v) * now;
    static volatile LONG lines;
    if (InterlockedIncrement(&lines) <= 10) Log("Projectiles: the game slowed one from %.0f to %.0f m/s", set, now);
}

void LogEnd(const Course& c, const Vector& at, const Ballistics& b) {
    static volatile LONG lines;
    Vector goal;
    if (c.others || b.path != kGuidedWay || !GuidedTo(at, 1000, goal) || InterlockedIncrement(&lines) > 20) return;
    Log("Projectiles: a guided one has hit something after %.1f m, %.2f m from where the player looks", c.along, Length(at, goal));
}

// Before the game's own update. A rocket gets back what the game made of its velocity, and the change comes after the update.
void BendFlyer(Object* self, FlyerKind kind, FlyerBend& f) {
    Object* handle = At<Object*>(self, 8);
    Object* entity = handle ? At<Object*>(handle, 0x10) : nullptr;
    if (!entity) return;
    uint64_t id = At<uint64_t>(handle, 0);
    Ballistics b = CurrentBallistics();
    AcquireSRWLockShared(&g_bendLock);
    auto found = g_courses.find(id);
    bool known = found != g_courses.end();
    Course c = known ? found->second.now : Course{};
    float before = known ? found->second.age : -1;
    ReleaseSRWLockShared(&g_bendLock);
    if (!HasLaunched(self, kind) || Sticks(self, kind)) {
        if (!known) return;
        AcquireSRWLockExclusive(&g_bendLock);
        g_courses.erase(id);
        ReleaseSRWLockExclusive(&g_bendLock);
        return;
    }
    if (c.over || (!known && !IsFresh(self, kind))) return;
    Object* rigid = g_rigidOf(self);
    Object* body = rigid ? At<Object*>(rigid, kRigidBody) : nullptr;
    if (!body) return;
    Vector at = At<Vector>(entity, 0x60), velocity = VelocityOf(rigid);
    float age = At<float>(self, kind == kArrow ? kArrowAge : kind == kRocket ? kRocketAge : kSimpleAge);
    if (!known) {
        bool mine = IsPlayersShot(self, kind);
        if (mine ? !(b.arrows && b.Changes()) : b.others == 1) return;
        float speed = std::sqrt(Dot(velocity, velocity)), times = mine ? b.speed : b.others;
        if (!(speed > 1 && speed < 5000)) return;
        Flying flying = FlyingOf(self, kind, body, speed);
        c = StartCourse(at, velocity * times, mine ? OfFlyer(kind, flying) : flying, id);
        c.others = !mine;
        c.game = velocity;
        c.usual = flying.gravity ? flying.gravity : -ThrowGravity();
        static volatile LONG lines;
        if (InterlockedIncrement(&lines) <= 10)
            Log("Projectiles: %s projectile of kind %d, %.0f m/s, gravity %.1f after %.0f m; usually %.0f m/s", mine ? "the player's" : "somebody's", int(kind), speed * times, c.flying.gravity, c.flying.from, speed);
    } else {
        Slowed(c, velocity);
        Vector change = velocity - c.set;
        if (Length(velocity, c.set) > 3 + 0.35f * Length(c.set, {})) {  // it has hit something
            c.over = true;
            LogEnd(c, at, b);
        }
        else if (kind == kRocket) {
            c.game = c.game + change;
            SetVelocity(rigid, c.game);
        }
    }
    f = {true, !known, c, rigid, entity, id, before < 0 ? 0.0f : age - before, age};
}

void BentFlyer(Object* self, FlyerKind kind, FlyerBend& f, float seconds) {
    static const Ballistics kPlainWay;
    Course& c = f.course;
    Ballistics b = c.others ? kPlainWay : CurrentBallistics();
    float time = f.passed > 1e-5f && f.passed < 0.2f ? f.passed : f.isNew ? seconds : 0;
    if (!c.over && time > 1e-5f && time < 0.2f) {
        Vector at = At<Vector>(f.entity, 0x60), out;
        if (kind == kRocket) {  // it goes where its engine takes it
            c.game = VelocityOf(f.rigid);
            float times = c.others ? CurrentBallistics().others : b.speed, usual = std::sqrt(Dot(c.game, c.game));
            c.v = c.game * times;
            out = Advance(c, b, at, time);
            c.game = Unit(c.v) * usual;
        } else out = Advance(c, b, at, time);
        c.set = out;
        SetVelocity(f.rigid, out);
        if (kind == kArrow) g_faceArrow(self);
        else if (b.path || kind == kRocket) {
            Vector angles = {}, way = Unit(out);
            g_anglesOf(&angles, &way);
            g_turn(f.entity, &angles);
        }
    } else if (!c.over) SetVelocity(f.rigid, c.set);
    // Its own gravity would come on top. When it has hit something it falls as usual.
    Object* body = At<Object*>(f.rigid, kRigidBody);
    Vector gravity = {0, 0, c.over ? c.usual : 0};
    if (body && kind != kRocket) memcpy(body + kBodyGravity - 8, &gravity, sizeof(gravity));
    c.seen = Seconds();
    AcquireSRWLockExclusive(&g_bendLock);
    Sweep();
    g_courses[f.id] = {c, c, f.age};
    ReleaseSRWLockExclusive(&g_bendLock);
}

// ---------------------------------------------------------------- throws

ThingOfFn g_thingOf;
bool g_throwsBend;

// What is or was in the player's hands and may be thrown. Only used in the update of the player, like the next one.
struct Candidate { Object* handle; uint64_t id; double seen, last; Vector at; bool weapon, done; };
struct Throw { Object* handle; uint64_t id; Course course; double last; bool bends; uint64_t target; float left; };  // target: who it is led to, in that many seconds
Candidate g_candidates[16];
std::vector<Throw> g_throwing;

// Melee weapons are thrown by a strategy of their own, which nothing in the weapon in the hands points to. So its method tells.
struct LetGo { Object* handle; uint64_t id; };
using WeaponThrowFn = void (*)(Object* strategy, Object* pawn);
WeaponThrowFn g_weaponThrow;
SRWLOCK g_letGoLock = SRWLOCK_INIT;  // guards the next one
std::vector<LetGo> g_letGoNow;       // what the player has thrown that way since the last update

void Notice(const LetGo& thrown) {
    AcquireSRWLockExclusive(&g_letGoLock);
    if (g_letGoNow.size() < 16) g_letGoNow.push_back(thrown);
    ReleaseSRWLockExclusive(&g_letGoLock);
}

void ThrowsFailed(const char* what) {
    if (InterlockedExchange(&g_bendThrowsWork, 0)) Log("Throws: %s is not built as expected, so throws are not changed or aimed until the next start", what);
}

void NoticeThrow(Object* self) {
    if (!(g_aimOn || g_bendOn) || !g_bendThrowsWork || !g_throwsBend || !g_steerReady) return;
    static uint64_t last[8];
    static int next;
    auto look = [&] {
        if (!HasLaunched(self, kArrow) || Sticks(self, kArrow) || !IsFresh(self, kArrow) || !IsPlayersShot(self, kArrow)) return;
        Object* handle = At<Object*>(self, 8);
        if (!handle || !At<Object*>(handle, 0x10) || g_rigidOf(self)) return;  // a real arrow, which Steer and BendFlyer do
        uint64_t id = At<uint64_t>(handle, 0);
        if (std::count(std::begin(last), std::end(last), id)) return;
        Object* same = handle;
        Object* thing = g_thingOf(&same);
        if (!thing || !(Length(VelocityOf(thing), {}) > 6)) return;  // not moving yet
        last[next++ % 8] = id;
        Notice({handle, id});
        static volatile LONG lines;
        if (InterlockedIncrement(&lines) <= 10) Log("Throws: the player threw a melee weapon that flies like an arrow, %.0f m/s", Length(VelocityOf(thing), {}));
    };
    if (!Guarded(look)) ThrowsFailed("a thrown weapon");
}

// Only for the log: who pushes things near the player.
using PushFn = void (*)(Object* self, const Vector* velocity);
PushFn g_push;
void Push(Object* self, const Vector* velocity) {
    static volatile LONG lines;
    float player[3];
    uint8_t* caller = static_cast<uint8_t*>(__builtin_return_address(0));
    auto look = [&] {
        float speed = Length(*velocity, {});
        Object* handle = At<Object*>(self, 8);
        Object* entity = handle ? At<Object*>(handle, 0x10) : nullptr;
        if (!entity || !(speed > 6) || Length(At<Vector>(entity, 0x60), {player[0], player[1], player[2]}) > 4) return;
        if (InterlockedIncrement(&lines) <= 20)
            Log("Throws: something near the player gets %.0f m/s from %llx", speed, static_cast<unsigned long long>(caller - g_game.base));
    };
    if ((g_aimOn || g_bendOn) && lines < 20 && g_state == LONG(State::kRunning) && PlayerPosition(player)) Guarded(look);
    g_push(self, velocity);
}

void WeaponThrow(Object* strategy, Object* pawn) {
    LetGo thrown = {};
    auto look = [&] {
        Object* handle = At<Object*>(strategy, kThrownByWeapon);
        if (pawn && handle && handle != g_game.base + kNoHandle && At<Object*>(handle, 0x10) && IsPlayersHandle(At<Object*>(pawn, 8))) thrown = {handle, At<uint64_t>(handle, 0)};
    };
    bool wanted = g_state == LONG(State::kRunning) && g_bendThrowsWork && (g_aimOn || g_bendOn);
    if (wanted && !Guarded(look)) {
        thrown = {};
        ThrowsFailed("a thrown weapon");
    }
    g_weaponThrow(strategy, pawn);
    if (!thrown.handle) return;
    Notice(thrown);
    static volatile LONG lines;
    if (InterlockedIncrement(&lines) <= 10) Log("Throws: the player threw a melee weapon");
}

Flying OfThrow(float speed) {
    Ballistics b = CurrentBallistics();
    Flying f = {speed, -ThrowGravity(), 0, -ThrowGravity()};
    return b.throws && b.Changes() && g_bendWorks ? Changed(f, b, false) : f;
}

// A throw takes so long that people walk away from where it goes, so it is thrown harder at somebody far away.
constexpr float kLongestThrow = 1.1f;  // seconds
float FlightTime(float distance, float speed) { return std::min(std::max(distance / std::max(speed, 1.0f), 0.05f), kLongestThrow); }

// The velocity that takes something to where the target will be after a time. Also its place now.
bool IntoTarget(uint64_t target, const Vector& from, float time, float gravity, Vector& at, Vector& velocity) {
    Aim aim = CurrentAim();
    float speed[3] = {};
    AcquireSRWLockShared(&g_lock);
    auto e = g_people.find(target);
    bool found = e != g_people.end() && GetTickCount64() - e->second.time < 600 && PartOf(e->second.person, aim.part, from, {0, 1, 0}, at);
    if (found) memcpy(speed, e->second.velocity, sizeof(speed));
    ReleaseSRWLockShared(&g_lock);
    if (!found) return false;
    velocity = (at + Vector{speed[0], speed[1], speed[2]} * time - from) * (1 / time);
    velocity.z -= 0.5f * gravity * time;
    return true;
}

// Turns a throw to the aimbot's target.
bool AimThrown(const Vector& from, Vector& velocity, Flying& flying, Vector* start) {
    Aim aim = CurrentAim();
    if (IsGuided(&Ballistics::throws)) return false;  // the player does it
    if (!g_aimOn || !g_aimWorks || !(aim.magic || aim.mode == kSilentAim || (aim.mode == kSnapAim && g_aimHeld))) return false;
    uint64_t target = CurrentTarget();
    Vector way = Unit(velocity), at, lead;
    if (!target || !PointOn(target, from, way, aim, flying, at, lead)) return false;
    float usual = flying.speed;
    if (!aim.magic) {
        float time = FlightTime(Length(at, from), usual);
        if (!IntoTarget(target, from, time, flying.gravity, at, lead)) return false;
        flying.speed = Length(lead, {});
        lead = from + lead;
    }
    Vector to = Unit((aim.magic ? at : lead) - from);
    if (aim.mode == kSnapAim && !aim.magic && Dot(to, way) < 0.85f) { flying.speed = usual; return false; }  // the view is not there yet
    if (aim.magic && start) *start = at - to * std::min(1.0f, 0.5f * Length(at, from));
    velocity = to * flying.speed;
    return true;
}

bool PlanThrow(uint64_t id, const Vector& from, const Vector& velocity, Course& c) {
    Ballistics b = CurrentBallistics();
    if (!g_throwsBend || !g_bendThrowsWork) return false;
    Flying f = OfThrow(std::sqrt(Dot(velocity, velocity)));
    Vector v = Unit(velocity) * f.speed;
    bool aimed = AimThrown(from, v, f, nullptr), bends = b.throws && b.Changes();
    if (!aimed && !bends) return false;
    c = StartCourse(from, v, f, id);
    c.plain = !bends;
    return true;
}

Vector Planned(Course& c, const Vector& at, float seconds) {
    static const Ballistics kPlainWay;
    return at + Advance(c, c.plain ? kPlainWay : CurrentBallistics(), at, seconds) * seconds;
}

void Offer(Object* handle, bool weapon, double now) {
    if (!handle || handle == g_game.base + kNoHandle || !At<Object*>(handle, 0x10)) return;
    uint64_t id = At<uint64_t>(handle, 0);
    Candidate* oldest = g_candidates;
    for (Candidate& c : g_candidates) {
        if (c.handle == handle && c.id == id) { c.seen = now; return; }
        if (c.seen < oldest->seen) oldest = &c;
    }
    *oldest = {handle, id, now, 0, {}, weapon, false};
}

// For the log: whether a melee weapon that is left alone takes the way that was predicted.
struct Watched { Object* handle; uint64_t id; Launch launch; double started; int looks; };

void BendThrows(Object* pawn) {
    static Watched watched;
    if (!g_throwsBend || !g_bendThrowsWork || !g_throwsReady) return;
    Ballistics b = CurrentBallistics();
    bool bends = b.throws && b.Changes() && g_bendWorks;
    if (!bends && !g_aimOn && g_throwing.empty()) return;
    auto work = [&] {
        double now = Seconds();
        Object* self = At<Object*>(pawn, 8);
        Vector player = At<Vector>(At<Object*>(self, 0x10), 0x60);
        Object* strategy = At<uint8_t*>(pawn, 0) == g_game.base + kHold.table ? ThrowStrategy(pawn) : nullptr;
        if (strategy) Offer(At<Object*>(strategy, kThrowHeld), false, now);
        Object* weapon = g_heldWeapon ? HeldWeapon(pawn) : nullptr;
        Object* fires = weapon ? At<Object*>(weapon, kWeaponStrategy) : nullptr;
        if (fires) {
            uint32_t table = uint32_t(At<uint8_t*>(fires, 0) - g_game.base);
            static uint32_t logged[8];
            static int kinds;
            if (kinds < 8 && std::find(logged, logged + kinds, table) == logged + kinds) {
                logged[kinds++] = table;
                Log("Throws: a weapon in the hands with the strategy %x", table);
            }
            if (table == kThrowStrategyTable) Offer(At<Object*>(fires, kThrownByWeapon), false, now);
            if (std::none_of(std::begin(kBullets), std::end(kBullets), [&](const Method& m) { return m.table == table; })) Offer(At<Object*>(weapon, 8), true, now);
        }
        if (weapon && !fires) {
            Offer(At<Object*>(weapon, 8), true, now);
            static volatile LONG logged;
            if (!InterlockedExchange(&logged, 1)) Log("Throws: a weapon in the hands without a strategy");
        }
        std::vector<LetGo> letGo;
        AcquireSRWLockExclusive(&g_letGoLock);
        letGo.swap(g_letGoNow);
        ReleaseSRWLockExclusive(&g_letGoLock);
        for (const LetGo& l : letGo) {
            if (!EntityOf(l.handle, l.id)) continue;
            Offer(l.handle, false, now);
            for (Candidate& c : g_candidates) if (c.handle == l.handle && c.id == l.id) c.done = c.weapon = false;  // it may have been thrown before
        }
        for (Candidate& c : g_candidates) {
            if (!c.handle || now - c.seen > 2) { c = {}; continue; }
            Object* entity = EntityOf(c.handle, c.id);
            if (!entity) { c = {}; continue; }
            bool hangs = ParentOf(entity) != nullptr;
            if (hangs) { c.done = false; continue; }
            if (c.done || (c.weapon && c.seen == now)) continue;  // a weapon in the hands moves with the player
            Object* handle = c.handle;
            Object* thing = g_thingOf(&handle);
            if (!thing) continue;
            Vector at = At<Vector>(entity, 0x60), velocity = VelocityOf(thing);
            float speed = std::sqrt(Dot(velocity, velocity));
            if (!(speed > 6 && speed < 1000) || Length(at, player) > 20 || (c.weapon && Length(at, player) < 1)) continue;
            c.done = true;
            AcquireSRWLockShared(&g_bendLock);
            bool known = g_courses.count(c.id) != 0;
            ReleaseSRWLockShared(&g_bendLock);
            if (known || IsSteered(c.id)) continue;  // its own update did it
            if (now - g_meleeTime < 0.5) {
                static volatile LONG compared;
                if (InterlockedIncrement(&compared) <= 20)
                    Log("Throws: a melee weapon left with %.1f m/s, predicted %.1f; %.1f degrees and %.2f m off", speed, Length(g_meleeLaunch.speed, {}),
                        std::acos(std::min(std::max(Dot(Unit(velocity), Unit(g_meleeLaunch.speed)), -1.0f), 1.0f)) * 57.29578f, Length(at, g_meleeLaunch.from));
                watched = {c.handle, c.id, g_meleeLaunch, now, 0};
                g_meleeTime = -1;
            }
            Flying f = OfThrow(speed);
            Vector v = Unit(velocity) * f.speed, start = at;
            bool aimed = AimThrown(at, v, f, &start);
            static volatile LONG lines;
            if (InterlockedIncrement(&lines) <= 20)
                Log("Throws: %s thrown with %.0f m/s, now %.0f m/s, %s, turned by %.1f degrees", c.weapon ? "a weapon was" : "something was", speed, f.speed, aimed ? "to the target" : "no target",
                    std::acos(std::min(std::max(Dot(Unit(v), Unit(velocity)), -1.0f), 1.0f)) * 57.29578f);
            if (!aimed && !bends) continue;
            if (watched.id == c.id) watched = {};  // it does not take its own way
            Aim aim = CurrentAim();
            // On the usual way it is led all the way, on the others only sent off to the target.
            uint64_t target = aimed && !aim.magic && b.path == kStraightWay && f.early == f.gravity ? CurrentTarget() : 0;
            Vector place, needed;
            float time = target && PointOn(target, at, Unit(v), aim, {}, place, needed) ? FlightTime(Length(place, at), OfThrow(speed).speed) : 0;
            if (start.x != at.x || start.y != at.y || start.z != at.z) g_place(entity, &start, 0);
            Course course = StartCourse(start, v, f, c.id);
            course.plain = !bends;
            course.set = v;
            SetVelocity(thing, v);
            if ((bends || time) && g_throwing.size() < 32) g_throwing.push_back({c.handle, c.id, course, now, bends, time ? target : 0, time});
        }
        if (Object* flies = EntityOf(watched.handle, watched.id)) {
            static int lines;
            float age = float(now - watched.started);
            if (watched.looks < 12 && age > 0.2f * watched.looks && lines++ < 60) {
                Vector at = At<Vector>(flies, 0x60), hoped = After(watched.launch, age);
                Log("Throws: the melee weapon after %.2f s: %.2f m flown, %.2f m high, predicted %.2f and %.2f, %.2f m off", age, Length(at, watched.launch.from), at.z - watched.launch.from.z,
                    Length(hoped, watched.launch.from), hoped.z - watched.launch.from.z, Length(at, hoped));
                watched.looks++;
            }
        } else watched = {};
        size_t kept = 0;
        for (size_t i = 0; i < g_throwing.size(); i++) {
            Throw t = g_throwing[i];
            Object* entity = EntityOf(t.handle, t.id);
            if (!entity || ParentOf(entity) || !(t.target ? g_aimOn != 0 : bends)) continue;
            Object* handle = t.handle;
            Object* thing = g_thingOf(&handle);
            if (!thing) continue;
            Vector at = At<Vector>(entity, 0x60), velocity = VelocityOf(thing);
            Slowed(t.course, velocity);
            // Slow motion and a paused game: what it has moved tells how much time went by.
            float speed = Length(t.course.set, {}), passed = speed > 0.1f ? Length(at, t.course.at) / speed : 0;
            if (passed < 1e-4f) {
                if (now - t.last < 10) g_throwing[kept++] = t;
                continue;
            }
            t.last = now;
            passed = std::min(passed, 0.1f);
            Vector hoped = t.course.set + Vector{0, 0, -ThrowGravity() * passed};
            Vector place = {}, out;
            if (Length(velocity, hoped) > 3 + 0.3f * speed) {  // it has hit something
                static volatile LONG lines;
                if (t.target && InterlockedIncrement(&lines) <= 20 && IntoTarget(t.target, at, 1, 0, place, out))
                    Log("Throws: it has hit something %.2f m from the target, %.2f s before it should have been there", Length(place, at), t.left);
                continue;
            }
            if (t.target) {
                t.left -= passed;
                t.course.at = at;
                if (t.left < 0.02f || !IntoTarget(t.target, at, t.left, t.course.flying.gravity, place, out)) continue;
            } else out = Advance(t.course, b, at, passed);
            if (t.course.over) continue;
            t.course.set = out + Vector{0, 0, ThrowGravity() * passed * 0.5f};  // the game's own gravity until the next time
            SetVelocity(thing, t.course.set);
            g_throwing[kept++] = t;
        }
        g_throwing.resize(kept);
        AcquireSRWLockExclusive(&g_bendLock);
        g_thrownNow.clear();
        for (const Throw& t : g_throwing) g_thrownNow.push_back(t.id);
        ReleaseSRWLockExclusive(&g_bendLock);
    };
    if (Guarded(work)) return;
    g_throwing.clear();
    std::fill(std::begin(g_candidates), std::end(g_candidates), Candidate{});
    if (InterlockedExchange(&g_bendThrowsWork, 0)) Log("Throws: what the player throws is not built as expected, so throws are not changed or aimed until the next start");
}

void InstallFlight() {
    g_throwsBend = Resolve(kThingOf, g_thingOf) && Resolve(kPlaceEntity, g_place);
    if (!Is(kWeaponThrow, kWeaponThrowIndex) || !Swap(kWeaponThrow, kWeaponThrowIndex, &WeaponThrow, g_weaponThrow)) Log("Throws: the game's code for thrown melee weapons is not what was expected");
    if (Is(kRigidPush, kSetVelocityIndex)) Swap(kRigidPush, kSetVelocityIndex, &Push, g_push);
    Log(g_throwsBend ? "Projectiles: ready" : "Projectiles: the game's code for throws is not what was expected");
}

void SetBallistics(const Ballistics& b) {
    AcquireSRWLockExclusive(&g_bendLock);
    g_ballistics = b;
    ReleaseSRWLockExclusive(&g_bendLock);
    InterlockedExchange(&g_bendOn, b.On());
}

bool BallisticsWork() { return g_bendWorks && g_bendThrowsWork && g_tracersWork; }

}  // namespace entities

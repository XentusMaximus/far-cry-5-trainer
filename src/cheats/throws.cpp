// Things that are thrown: the way they will take while the player aims, and the way they took.
#include "internal.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace entities {

volatile LONG g_predictThrows, g_traceThrows, g_traceOthersThrows, g_throwsWork = 1, g_pathWorks = 1;

using AimThrowFn = void (*)(Object* strategy, Object* pawn, bool look);
using TerrainHeightFn = float (*)(void* unused, float x, float y);

HeldWeaponFn g_heldGadget;
AimThrowFn g_aimThrow;
TerrainHeightFn g_terrainHeight;
bool g_throwsReady;
Launch g_meleeLaunch;
double g_meleeTime = -1;
struct { Object* handle; uint64_t id; } g_meleeHeld;  // what that one was

// Something that flies, or may do so soon.
struct Thrown {
    Way way;
    Object* handle;
    uint64_t id;             // the handle may be used for something else later
    uint32_t table;          // of its class, or 0 when the player's hand was where it was found
    bool mine;
    enum { kResting, kFlying, kOver } state;
    Vector last;
    double time;             // of last, in seconds
    double started, moving;  // when the throw began, and when it was last seen moving
    ULONGLONG ended;
    Launch launch;           // what was predicted for it
    bool known;              // whether it was
    float off;               // meters between the prediction and the real way, until it should have landed
    double lands;            // seconds from the start to there
    bool free;               // it was seen without hanging on anything
    double released;         // when it left the player's hand
    int looks;               // since it left the player's hand, for the log
};

constexpr size_t kMostThrown = 256;
constexpr float kStep = 0.04f;        // seconds between two points
constexpr int kMostSteps = 200;
constexpr float kFast = 3;            // meters per second. Slower than that it was dropped or put down
constexpr float kSlow = 0.4f;

SRWLOCK g_thrownLock = SRWLOCK_INIT;  // guards the next ones
std::vector<Thrown> g_thrown;
float g_keepThrows = 3;
ThrowPath g_path;
ULONGLONG g_pathTime;

// What the player holds to throw it. Only used in the update of the player.
struct InHand { Object* handle; uint64_t id; Launch launch; bool aimed; double lands; const char* stop; };
InHand g_inHand;
uint64_t g_letGo;  // the last thing that has left the hand

Vector After(const Launch& l, float t) {
    float first = std::min(t, l.straight), then = t - first;
    if (l.damping < 1e-4f) return l.from + l.speed * t + Vector{0, 0, -0.5f * l.falls * first * first - l.falls * first * then - 0.5f * l.later * then * then};
    Vector at = l.from, speed = l.speed;
    auto fly = [&](float time, float falls) {
        const double d = l.damping, left = std::exp(-d * time), way = (1 - left) / d;  // as doubles, for a very small damping
        at = at + speed * float(way) + Vector{0, 0, float(-falls * (time - way) / d)};
        speed = speed * float(left) + Vector{0, 0, float(-falls * way)};
    };
    fly(first, l.falls);
    fly(then, l.later);
    return at;
}

Object* EntityOf(Object* handle, uint64_t id) {
    if (!handle || At<uint64_t>(handle, 0) != id) return nullptr;
    return At<Object*>(handle, 0x10);
}

// The handle of what an entity hangs on, or nullptr.
Object* ParentOf(Object* entity) {
    Object* link = At<uint8_t>(entity, kObjectFlags) & kHasParent ? At<Object*>(entity, kParentLink) : nullptr;
    Object* parent = link ? At<Object*>(link, kParent) : nullptr;
    return parent && parent != g_game.base + kNoHandle && At<Object*>(parent, 0x10) ? parent : nullptr;
}

// What a way can end at, besides the terrain and people.
struct Nearby {
    Object *world, *ignored;  // ignored: the player's own bodies
    Object *player, *held;    // held: what is about to be thrown, which is not in its own way
    std::vector<uint64_t> vehicles;
};

// The nearest thing on a piece of the way that is in one of the layers of a mask.
bool FindWall(const Nearby& around, uint32_t mask, bool onlyVehicles, const Vector& from, const Vector& to, Vector& place, Vector& normal) {
    alignas(16) uint8_t filter[128] = {};
    Hits hits = {};
    Vector along = to - from;
    void* made = g_makeFilter(filter, mask, 0);
    g_castRay(around.world, &from, &along, &hits, made, around.ignored, kAllHits);
    float nearest = 1e9f;
    uint32_t count = hits.first ? hits.count & 0x7fffffff : 0;
    for (uint32_t i = 0; i < count && i < 256; i++) {
        Vector at = At<Vector>(hits.first, i * kHitSize);
        float d = Length(from, at);
        if (d >= nearest) continue;
        Object* body = g_bodyOf(around.world, At<int>(hits.first, i * kHitSize + kHitBody));
        Object* handle = body ? At<Object*>(body, 8) : nullptr;
        Object* entity = handle ? At<Object*>(handle, 0x10) : nullptr;
        if (handle && (handle == around.held || handle == around.player || (entity && ParentOf(entity) == around.player))) continue;
        if (onlyVehicles && !(entity && std::count(around.vehicles.begin(), around.vehicles.end(), At<uint64_t>(handle, 0)))) continue;
        nearest = d;
        place = at;
        normal = At<Vector>(hits.first, i * kHitSize + kHitNormal);
    }
    g_dropHits(&hits);
    g_dropFilter(filter);
    float size = Dot(normal, normal);
    if (!(size > 0.9f && size < 1.1f)) normal = {0, 0, 1};
    return nearest < 1e9f;
}

// Leaves and the like do not stop a throw. They are in none of the layers that the game's own line looks at.
// Vehicles are looked for by themselves, in case they are not either.
bool FindSolid(const Nearby& around, const Vector& from, const Vector& to, Vector& place, Vector& normal, const char*& what) {
    bool found = FindWall(around, kThrowRays, false, from, to, place, normal);
    if (found) what = "something solid";
    Vector end = found ? place : to;
    if (!around.vehicles.empty() && FindWall(around, kCameraRays, true, from, end, place, normal)) {
        found = true;
        what = "a vehicle";
    }
    return found;
}

// For the log: after how many seconds the way meets something in each layer.
void LogLayers(const Nearby& around, const Launch& launch) {
    static volatile LONG lines;
    if (!around.world || InterlockedIncrement(&lines) > 20) return;
    char text[300] = "";
    int used = 0;
    for (int bit = 0; bit < kLayerBits; bit++) {
        Vector at = launch.from;
        for (int i = 1; i <= 75; i++) {
            Vector next = After(launch, i * kStep), place, normal = {};
            if (FindWall(around, 1u << bit, false, at, next, place, normal)) {
                used += snprintf(text + used, sizeof(text) - used, " %d: %.2f s;", bit + 1, i * kStep);
                break;
            }
            at = next;
        }
    }
    Log("Throws: layers on the way:%s", used ? text : " none");
}

// Whether a piece of the way touches somebody, who are taken as upright poles.
bool FindSomebody(const std::vector<Person>& people, const Vector& from, const Vector& to, Vector& place) {
    float nearest = 2;
    Vector way = to - from;
    for (const Person& p : people) {
        float height = p.kind == kHuman ? 1.8f : 1.0f, radius = p.kind == kHuman ? 0.35f : 0.5f;
        float x = p.position[0] - from.x, y = p.position[1] - from.y, flat = way.x * way.x + way.y * way.y;
        float t = flat > 1e-6f ? std::min(std::max((x * way.x + y * way.y) / flat, 0.0f), 1.0f) : 0;
        Vector at = from + way * t;
        float dx = p.position[0] - at.x, dy = p.position[1] - at.y;
        if (dx * dx + dy * dy > radius * radius || at.z < p.position[2] || at.z > p.position[2] + height || t >= nearest) continue;
        nearest = t;
        place = at;
    }
    return nearest < 2;
}

Nearby LookAround(Object* pawn, Object* held) {
    Nearby a = {At<Object*>(g_game.base, kPhysicsWorld), nullptr, At<Object*>(pawn, 8), held, {}};
    Object* physics = a.world ? g_physicsOf(pawn, 0) : nullptr;
    a.ignored = physics ? g_bodiesOf(physics) : nullptr;
    ULONGLONG now = GetTickCount64();
    AcquireSRWLockShared(&g_lock);
    for (const auto& e : g_people)
        if (e.second.person.kind == kVehicle && now - e.second.time < 500) a.vehicles.push_back(e.second.person.id);
    ReleaseSRWLockShared(&g_lock);
    return a;
}

void WorkOutPath(Object* pawn, Object* handle, const Launch& launch, ThrowPath& out, double& lands, const char*& stop) {
    Nearby around = LookAround(pawn, handle);
    static std::vector<Person> people;
    people.clear();
    AcquireSRWLockShared(&g_lock);
    ULONGLONG now = GetTickCount64();
    for (const auto& e : g_people)
        if (e.second.person.kind != kVehicle && now - e.second.time < 500) people.push_back(e.second.person);
    ReleaseSRWLockShared(&g_lock);
    auto add = [&](const Vector& p) { out.points.insert(out.points.end(), {p.x, p.y, p.z}); };
    Vector at = launch.from;
    add(at);
    auto ground = [&](const Vector& p) { return At<Object*>(g_game.base, kTerrain) ? g_terrainHeight(nullptr, p.x, p.y) : -1; };
    bool above = at.z > ground(at) - 0.3f;  // not in a cave, which is below the terrain
    stop = "nothing";
    Course course;
    bool planned = PlanThrow(At<uint64_t>(handle, 0), launch.from, launch.speed, course);
    for (int i = 1; i <= kMostSteps; i++) {
        Vector next = planned ? Planned(course, at, kStep) : After(launch, i * kStep), place = next, normal = {0, 0, 1};
        out.lands = around.world && FindSolid(around, at, next, place, normal, stop);
        if (above && place.z < ground(place)) {
            Vector high = at, low = place;
            for (int k = 0; k < 10; k++) {
                Vector middle = (high + low) * 0.5f;
                (middle.z < ground(middle) ? low : high) = middle;
            }
            place = high;
            normal = Unit({ground({place.x - 0.2f, place.y, 0}) - ground({place.x + 0.2f, place.y, 0}),
                           ground({place.x, place.y - 0.2f, 0}) - ground({place.x, place.y + 0.2f, 0}), 0.4f});
            out.lands = true;
            stop = "the terrain";
        }
        if (FindSomebody(people, at, place, place)) {
            out.lands = out.somebody = true;
            stop = "somebody";
        }
        add(place);
        lands = i * kStep;
        if (out.lands) {
            memcpy(out.normal, &normal, sizeof(normal));
            return;
        }
        at = next;
    }
}

bool Sensible(const Launch& l) {
    float speed = Dot(l.speed, l.speed), at = Dot(l.from, l.from);
    return speed > 1 && speed < 250 * 250 && at < 1e10f;  // false for numbers that are none, too
}

// What the player's hand holds for a throw. The trajectory that the game can draw asks for hand 2, the throw for hand 0.
Object* ThrowStrategy(Object* pawn) {
    Object* handle = At<Object*>(pawn, 8);
    for (int hand : {2, 0}) {
        Object* given = handle;
        if (!given) return nullptr;
        if (given != g_game.base + kNoHandle) InterlockedIncrement(reinterpret_cast<volatile LONG*>(given + 8));  // the call gives it back
        Object* gadget = g_heldGadget(&given, hand);
        Object* strategy = gadget ? At<Object*>(gadget, kGadgetStrategy) : nullptr;
        if (strategy && At<uint8_t*>(strategy, 0) == g_game.base + kThrowUse) return strategy;
    }
    return nullptr;
}

// Call with g_thrownLock held.
Thrown* Find(Object* handle, uint64_t id) {
    for (Thrown& t : g_thrown) if (t.handle == handle && t.id == id) return &t;
    return nullptr;
}

void Follow(Object* handle, uint64_t id, uint32_t table) {
    AcquireSRWLockExclusive(&g_thrownLock);
    Thrown* known = Find(handle, id);
    if (known && table) known->table = table;
    if (!known && g_thrown.size() < kMostThrown) {
        Thrown t = {};
        t.handle = handle;
        t.id = id;
        t.table = table;
        g_thrown.push_back(t);
    }
    ReleaseSRWLockExclusive(&g_thrownLock);
}

void LogThrow(const Thrown& t, const char* how) {
    static volatile LONG lines;
    if (InterlockedIncrement(&lines) > 40) return;
    const float* end = t.way.shot.points[t.way.shot.count - 1].data();
    Vector hoped = After(t.launch, float(t.lands));
    Log("Throws: %s, class %x, %s after %.2f s and %.1f m at %.1f %.1f %.1f; predicted %.2f s to %.1f %.1f %.1f, off by %.2f m until then", t.mine ? "the player's" : "somebody's",
        t.table, how, t.moving - t.started, t.way.flown, end[0], end[1], end[2], t.known ? t.lands : 0, hoped.x, hoped.y, hoped.z, t.off);
}

// Looks where a thing is now. Call with g_thrownLock held, inside Guarded.
void Move(Thrown& t, double now, const Vector& player) {
    if (t.state == Thrown::kOver) return;
    Object* entity = EntityOf(t.handle, t.id);
    auto over = [&](const char* how) {
        t.state = Thrown::kOver;
        t.ended = GetTickCount64();
        LogThrow(t, how);
    };
    if (!entity) {
        if (t.state == Thrown::kFlying) over("gone");
        return;
    }
    Vector at = At<Vector>(entity, 0x60);
    Object* parent = ParentOf(entity);
    if (t.known && t.looks++ < 60 && (t.looks < 4 || t.looks % 10 == 0)) {
        static volatile LONG lines;
        if (InterlockedIncrement(&lines) < 60)
            Log("Throws: look %d at %.2f %.2f %.2f, %.2f m from the player, flags %x, parent %s", t.looks, at.x, at.y, at.z, Length(at, player),
                At<uint32_t>(entity, kObjectFlags), parent ? IsPlayersHandle(parent) ? "the player" : "something" : "none");
    }
    if (!parent) t.free = true;
    else if (t.free && t.state == Thrown::kFlying) return over("attached");  // it sticks to something
    else if (!t.known || (t.state == Thrown::kResting && Length(at, player) < 2.5f)) {  // in a hand
        t.last = at;
        t.time = now;
        return;
    }
    double passed = now - t.time;
    if (!t.time || passed > 0.5) {  // the first look, or the game was paused
        t.last = at;
        t.time = now;
        if (t.state == Thrown::kFlying) t.moving = now;
        return;
    }
    if (passed < 0.002) return;
    float step = Length(at, t.last), speed = float(step / passed);
    if (step > 50) {  // moved to another place by the game
        if (t.state == Thrown::kFlying) over("moved away");
        t.last = at;
        t.time = now;
        return;
    }
    // What is only put away stays near the player, who may run.
    if (t.state == Thrown::kResting && speed > kFast && !(t.known && Length(at, player) < 2)) {
        t.state = Thrown::kFlying;
        t.started = t.known && t.released ? t.released : t.time;
        t.mine = t.mine || Length(t.last, player) < 2.5f;
        t.way = {};
        t.way.shot.mine = t.mine;
        AddPoint(t.way, t.known && Length(t.launch.from, t.last) < 2 ? t.launch.from : t.last);
    }
    if (t.state == Thrown::kFlying) {
        AddPoint(t.way, at);
        double age = now - t.started;
        if (t.known && age < t.lands) t.off = std::max(t.off, Length(After(t.launch, float(age)), at));
        if (speed > kSlow) t.moving = now;
        if (now - t.moving > 0.4) over("at rest");
    }
    t.last = at;
    t.time = now;
}

void FollowThrows(Object* pawn) {
    if (!g_throwsReady || !g_throwsWork || !(g_predictThrows || g_traceThrows || g_traceOthersThrows)) return;
    ThrowPath path = {};
    bool aimed = false;
    auto hand = [&] {
        if (At<uint8_t*>(pawn, 0) != g_game.base + kHold.table) return;
        Object* strategy = ThrowStrategy(pawn);
        Object* held = strategy ? At<Object*>(strategy, kThrowHeld) : nullptr;
        uint64_t id = held && held != g_game.base + kNoHandle ? At<uint64_t>(held, 0) : 0;
        Object* entity = id ? EntityOf(held, id) : nullptr;
        bool aiming = strategy && At<uint8_t>(strategy, kThrowAiming);
        // The strategy may still name it after the throw.
        bool letGo = entity && id == g_inHand.id && g_inHand.aimed && !aiming && !ParentOf(entity);
        if (g_inHand.id && (!entity || id != g_inHand.id || letGo)) {  // it has left the hand
            g_letGo = g_inHand.id;
            static volatile LONG lines;
            if (InterlockedIncrement(&lines) < 40)
                Log("Throws: let go, %s, %s; the way ends after %.2f s at %s", g_inHand.aimed ? "aimed" : "not aimed", !entity ? "the hand is empty" : letGo ? "still named" : "the next one is there",
                    g_inHand.lands, g_inHand.stop ? g_inHand.stop : "nothing");
            if (g_inHand.aimed) LogLayers(LookAround(pawn, g_inHand.handle), g_inHand.launch);
            AcquireSRWLockExclusive(&g_thrownLock);
            if (Thrown* t = Find(g_inHand.handle, g_inHand.id)) {
                t->mine = true;
                t->known = g_inHand.aimed;
                t->released = t->time;
                t->launch = g_inHand.launch;
                t->lands = g_inHand.lands;
            }
            ReleaseSRWLockExclusive(&g_thrownLock);
            g_inHand = {};
        }
        if (!entity || (id == g_letGo && !aiming)) return;
        if (id != g_inHand.id) {
            g_inHand = {held, id, {}, false, 0, nullptr};
            Follow(held, id, 0);
        }
        if (!aiming) return;
        g_aimThrow(strategy, pawn, true);
        Launch launch = {At<Vector>(strategy, kThrowFrom), At<Vector>(strategy, kThrowSpeed)};
        if (!Sensible(launch)) return;
        if (!DampingOf(held, launch.damping)) launch.damping = 0;
        double lands = 0;
        aimed = true;
        WorkOutPath(pawn, held, launch, path, lands, g_inHand.stop);
        g_inHand.launch = launch;
        g_inHand.aimed = true;
        g_inHand.lands = lands;
        static volatile LONG logged;
        if (!InterlockedExchange(&logged, 1))
            Log("Throws: aiming from %.1f %.1f %.1f at %.1f m/s, damping %.3f, ends at %s after %.2f s", launch.from.x, launch.from.y, launch.from.z, std::sqrt(Dot(launch.speed, launch.speed)),
                launch.damping, g_inHand.stop, lands);
    };
    if (g_pathWorks && !Guarded(hand)) {
        aimed = false;
        g_inHand = {};
        InterlockedExchange(&g_pathWorks, 0);
        Log("Throws: what the player throws is not built as expected, so there is no prediction until the next start");
    }
    static bool meleeWorks = true;
    auto melee = [&] {
        Launch launch;
        Object* held = nullptr;
        double lands = 0;
        const char* stop = nullptr;
        if (At<uint8_t*>(pawn, 0) != g_game.base + kHold.table || !MeleeLaunch(pawn, held, launch) || !Sensible(launch)) return;
        WorkOutPath(pawn, held, launch, path, lands, stop);
        aimed = true;
        g_meleeLaunch = launch;
        g_meleeTime = Seconds();
        g_meleeHeld = {held, At<uint64_t>(held, 0)};
    };
    if (g_predictThrows && !aimed && meleeWorks && g_pathWorks && !Guarded(melee)) {
        aimed = meleeWorks = false;
        Log("Throws: a melee weapon is not built as expected, so there is no prediction for them until the next start");
    }
    auto learn = [&] { if (g_meleeHeld.handle && !aimed && !LearnDamping(g_meleeHeld.handle, g_meleeHeld.id)) g_meleeHeld = {}; };
    if (g_predictThrows && meleeWorks && !Guarded(learn)) g_meleeHeld = {};
    double now = Seconds();
    Vector player = {};
    auto place = [&] { player = At<Vector>(At<Object*>(At<Object*>(pawn, 8), 0x10), 0x60); };
    Guarded(place);
    player.z += 1;
    AcquireSRWLockExclusive(&g_thrownLock);
    if (aimed) {
        g_path = std::move(path);
        g_pathTime = GetTickCount64();
    } else g_pathTime = 0;
    size_t kept = 0;
    ULONGLONG ticks = GetTickCount64();
    for (size_t i = 0; i < g_thrown.size(); i++) {
        Thrown& t = g_thrown[i];
        bool there = false;
        auto move = [&] {
            Object* entity = t.id == g_inHand.id && t.handle == g_inHand.handle ? EntityOf(t.handle, t.id) : nullptr;
            if (entity) {  // still in the player's hand
                t.last = At<Vector>(entity, 0x60);
                t.time = now;
            } else Move(t, now, player);
            there = EntityOf(t.handle, t.id) != nullptr;
        };
        if (!Guarded(move)) there = false;  // its memory is gone
        if (!there && t.state == Thrown::kFlying) {
            t.state = Thrown::kOver;
            t.ended = ticks;
        }
        // What lies around after its throw is kept in the list, so that it does not count as new.
        if (!there && !(t.state == Thrown::kOver && float(ticks - t.ended) / 1000 < g_keepThrows)) continue;
        if (kept != i) g_thrown[kept] = t;
        kept++;
    }
    g_thrown.resize(kept);
    ReleaseSRWLockExclusive(&g_thrownLock);
}

// Finds what others throw, and what the player throws without aiming first.
void FollowFlyer(Object* self, uint32_t table) {
    if (!g_throwsReady || !g_throwsWork || !(g_traceThrows || g_traceOthersThrows)) return;
    Object* handle = nullptr;
    uint64_t id = 0;
    auto look = [&] {
        handle = At<Object*>(self, 8);
        if (handle && At<Object*>(handle, 0x10)) id = At<uint64_t>(handle, 0);
    };
    if (!Guarded(look)) {
        if (InterlockedExchange(&g_throwsWork, 0)) Log("Throws: what flies is not built as expected, so throws have no tracers until the next start");
    } else if (id) Follow(handle, id, table);
}

void InstallThrows() {
    bool path = Resolve(kHeldGadget, g_heldGadget) && Resolve(kAimThrow, g_aimThrow) && Resolve(kCastRay, g_castRay) && Resolve(kMakeFilter, g_makeFilter) &&
                Resolve(kDropFilter, g_dropFilter) && Resolve(kDropHits, g_dropHits) && Resolve(kPhysicsOf, g_physicsOf) && Resolve(kBodiesOf, g_bodiesOf) &&
                Resolve(kBodyOf, g_bodyOf) && Resolve(kTerrainHeight, g_terrainHeight);
    if (!path) InterlockedExchange(&g_pathWorks, 0);
    InstallMelee();
    bool ok = InstallFlyers(false);
    if (!ok) InterlockedExchange(&g_throwsWork, 0);
    g_throwsReady = ok;
    Log(ok && path ? "Throws: ready" : "Throws: the game's code for throwing is not what was expected");
}

bool ThrowsWork() { return g_throwsWork && g_pathWorks; }

void SetThrows(bool predict, bool mine, bool others, float keep) {
    InterlockedExchange(&g_predictThrows, predict);
    InterlockedExchange(&g_traceThrows, mine);
    InterlockedExchange(&g_traceOthersThrows, others);
    AcquireSRWLockExclusive(&g_thrownLock);
    g_keepThrows = keep;
    ReleaseSRWLockExclusive(&g_thrownLock);
}

bool PredictThrow(ThrowPath& out) {
    if (!g_predictThrows) return false;
    AcquireSRWLockShared(&g_thrownLock);
    bool now = g_pathTime && GetTickCount64() - g_pathTime < 200;
    if (now) out = g_path;
    ReleaseSRWLockShared(&g_thrownLock);
    return now;
}

void Throws(std::vector<Shot>& out) {
    out.clear();
    ULONGLONG now = GetTickCount64();
    AcquireSRWLockShared(&g_thrownLock);
    for (const Thrown& t : g_thrown) {
        if (t.state == Thrown::kResting || t.way.shot.count < 2 || !(t.mine ? g_traceThrows : g_traceOthersThrows)) continue;
        Shot s = t.way.shot;
        s.ended = t.state == Thrown::kOver ? std::max(0.001f, float(now - t.ended) / 1000) : 0;
        if (s.ended <= g_keepThrows) out.push_back(s);
    }
    ReleaseSRWLockShared(&g_thrownLock);
}

}  // namespace entities

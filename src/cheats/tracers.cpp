// Follows the bullets in the air, for tracers and hitmarkers.
#include "internal.h"

#include <algorithm>
#include <cmath>

namespace entities {

volatile LONG g_traceMine, g_traceOthers, g_tracersWork = 1;
volatile LONG g_strikesWork = 1, g_costsWork = 1;  // the last: whether it can be told what a bullet gets through
BodyOfFn g_bodyOf;

// A surface in the way of a bullet. Those of all bullets of one update are in one list.
struct Hole { Vector at, normal; float far_; int bullet; };
struct Holes { int count = 0; Hole list[128]; };
struct Passed { Vector at, normal, way; float flown; };  // one that it went through, with how far it had come

struct Flight : Way {       // the bullet's own way, which starts at the eye and not at the muzzle
    Vector aside;           // from there to the muzzle
    bool hit;               // ended at something
    Object* strategy;
    Vector way;
    int index;
    uint32_t mark;
    ULONGLONG seen, ended;
    float struckAt;         // meters from the start to shot.mark
    std::vector<Passed> passed;
};

constexpr size_t kMostFlights = 512;

using RayResultFn = Object* (*)(Object* world, int ray);

RayResultFn g_rayResult;
UpdateFn g_bullets[kBulletClasses];
SRWLOCK g_flightLock = SRWLOCK_INIT;  // guards the next two
std::vector<Flight> g_flights;
float g_keepShots = 3;

Object* RayResult(Object* world, int ray) { return g_rayResult(world, ray); }

float Length(const Vector& a, const Vector& b) {
    float x = a.x - b.x, y = a.y - b.y, z = a.z - b.z;
    return std::sqrt(x * x + y * y + z * z);
}

bool Same(const Flight& f, Object* strategy, const Bullet& b) {
    return f.strategy == strategy && !f.ended && f.index == b.index && f.mark == b.mark && !memcmp(&f.way, &b.way, sizeof(b.way));
}

int ReadBullets(Object* strategy, Bullet* out) {
    Object* first = At<Object*>(strategy, kFlying);
    uint32_t count = At<uint32_t>(strategy, kFlying + 0xC) & 0x7fffffff;
    if (!first || count > 4096) return 0;
    count = std::min(count, uint32_t(kMostBullets));
    for (uint32_t i = 0; i < count; i++) {
        Object* b = first + i * kBulletSize;
        out[i] = {At<int>(b, 0), At<Vector>(b, 0x10), At<Vector>(b, 0x1C), At<Vector>(b, 0x28), At<int>(b, 0x40), At<uint32_t>(b, 0x48), At<float>(b, 0x54), {}, false, false, false, {}, nullptr, 0, At<float>(b, kBulletEnergy), At<int>(b, kBulletLastBody), false, false};
    }
    return int(count);
}

// Where a bullet ends in this step, with the same sum as the game: each thing takes something of its energy, see FollowBullet in
// aim.cpp. A step can be the whole way, so there can be many walls in it. When the sum can't be done, it is the nearest hit.
// cost: what the weapon's bullets lose, times the material. owner: who has fired.
void FindEnd(Bullet& b, int index, float cost, Object* owner, Holes& holes) {
    b.end = {b.at.x + b.step.x, b.at.y + b.step.y, b.at.z + b.step.z};
    Object* world = At<Object*>(g_game.base, kPhysicsWorld);
    Object* hits = b.ray != -1 && world ? g_rayResult(world, b.ray) : nullptr;
    Object* first = hits ? At<Object*>(hits, 0) : nullptr;
    uint32_t count = first ? At<uint32_t>(hits, 0xC) & 0x7fffffff : 0;
    const float whole = Length(b.at, b.end) + 0.01f;
    struct Found { float far_; uint32_t hit; } found[256];
    int all = 0;
    for (uint32_t i = 0; i < count && i < 256; i++) {
        const float d = Length(b.at, At<Vector>(first, i * kHitSize));
        if (d < whole) found[all++] = {d, i};
    }
    if (!all) return;
    std::sort(found, found + all, [](const Found& a, const Found& b) { return a.far_ < b.far_; });
    b.hit = true;
    b.known = b.energy > 0 && b.energy < 1e7f && cost >= 0 && cost < 1e6f && g_costsWork && g_bodyOf;
    if (!b.known) { b.stops = true; b.end = At<Vector>(first, found[0].hit * kHitSize); return; }
    float energy = b.energy, before = -1;
    int last = b.last, part = 0;
    for (int i = 0; i < all; i++) {
        Object* hit = first + found[i].hit * kHitSize;
        const int number = At<int>(hit, kHitBody), its = At<uint8_t>(hit, kHitPart);
        Object* body = g_bodyOf(world, number);
        Object* handle = body ? At<Object*>(body, 8) : nullptr;
        Object* entity = handle ? At<Object*>(handle, 0x10) : nullptr;
        if (entity && handle == owner) continue;
        const bool again = number == last && !(its != part && entity && g_vehicleClass && Component(entity, g_vehicleClass()));
        last = number;
        part = its;
        float takes = kUsualCost;
        if (Object* material = g_materialOf(At<uint8_t>(hit, kHitMaterial))) {
            using KindFn = int (*)(Object*);
            const bool wall = body && At<KindFn*>(body, 0)[kBodyKindIndex](body) == kStopsAll;
            takes = wall ? kMostCost : again ? 0 : float(At<int>(material, kResistance));
        }
        energy -= takes * cost;
        const Vector at = At<Vector>(hit, 0);
        if (energy <= 0 && !b.stops) { b.stops = true; b.end = at; }
        // Things can have several surfaces at nearly the same place.
        if (found[i].far_ - before > 0.03f && holes.count < int(std::size(holes.list))) holes.list[holes.count++] = {at, At<Vector>(hit, kHitNormal), found[i].far_, index};
        before = found[i].far_;
    }
}

// Looks for people, animals and whatever else has health among what the ray has hit. The ray also goes on
// behind a wall, so this remembers if something else was in front. Things that belong to somebody, such as
// a helmet, do not count as that when they are close to them. owner: who has fired.
void FindStrike(Bullet& b, Object* owner) {
    Object* world = At<Object*>(g_game.base, kPhysicsWorld);
    Object* hits = b.ray != -1 && world ? g_rayResult(world, b.ray) : nullptr;
    Object* first = hits ? At<Object*>(hits, 0) : nullptr;
    uint32_t count = first ? At<uint32_t>(hits, 0xC) & 0x7fffffff : 0;
    float nearest = Length({}, b.step) + 0.01f, wall = 1e9f, thing = 1e9f;
    for (uint32_t i = 0; i < count && i < 256; i++) {
        Vector at = At<Vector>(first, i * kHitSize);
        float d = Length(b.at, at);
        Object* body = g_bodyOf(world, At<int>(first, i * kHitSize + kHitBody));
        Object* handle = body ? At<Object*>(body, 8) : nullptr;
        Object* entity = handle ? At<Object*>(handle, 0x10) : nullptr;
        if (!entity) { wall = std::min(wall, d); continue; }
        if (handle == owner || IsPlayersHandle(handle)) continue;
        Object* counters = Component(entity, g_game.countersClass());
        Object* health = counters ? At<Object*>(counters, 0x48) : nullptr;
        if (!health || !(At<float>(health, 0x18) > 0) || !(At<float>(health, 0x1C) > 0)) { thing = std::min(thing, d); continue; }
        if (d >= nearest) continue;
        nearest = d;
        b.living = true;
        b.place = at;
        b.health = health;
        b.healthy = At<float>(health, 0x18);
    }
    b.first = b.living && wall > nearest - 0.01f && thing > nearest - 0.3f;
}

// Where the muzzle is on the screen, or false. The weapon in the player's hands is drawn with a field of
// view of its own, so its place in the world has to be moved to match the picture.
bool Muzzle(Object* strategy, bool mine, Vector& out) {
    Object** methods = At<Object**>(strategy, 0);
    if (methods[kMuzzleBoneIndex] != g_game.base + kMuzzleBone || methods[kMuzzleIndex] != g_game.base + kMuzzle) return false;
    if (reinterpret_cast<int (*)(Object*)>(methods[kMuzzleBoneIndex])(strategy) < 0) return false;
    alignas(16) float m[4][4] = {};
    reinterpret_cast<void* (*)(Object*, float*)>(methods[kMuzzleIndex])(strategy, m[0]);
    out = {m[3][0], m[3][1], m[3][2]};
    Turned turned;
    Left left;
    if (mine && IsTurned(turned) && !(turned.weapon && IsLeft(turned.weapon, left))) {  // else it is turned already
        float middle[3];
        memcpy(middle, turned.entity + 0x60, sizeof(middle));
        TurnAround(turned, middle, &out.x);
    }
    if (!mine || !g_armsShown) return true;
    AcquireSRWLockShared(&g_lock);
    Eye eye = g_eye;
    ReleaseSRWLockShared(&g_lock);
    if (GetTickCount64() - eye.time > 200) return true;
    Vector to = {out.x - eye.at.x, out.y - eye.at.y, out.z - eye.at.z};
    auto dot = [&](const Vector& v) { return to.x * v.x + to.y * v.y + to.z * v.z; };
    float right = dot(eye.right) * (eye.hands - 1), up = dot(eye.up) * (eye.hands - 1);
    out = {out.x + eye.right.x * right + eye.up.x * up, out.y + eye.right.y * right + eye.up.y * up, out.z + eye.right.z * right + eye.up.z * up};
    return true;
}

// The way is kept as pieces. The last piece grows with the bullet as long as that stays on the line on
// which the piece was begun. When it has dropped below it, the piece is left as it is and a new one starts.
void AddPoint(Way& f, const Vector& p) {
    Shot& s = f.shot;
    auto at = [&](int i) { Vector v; memcpy(&v, s.points[i].data(), sizeof(v)); return v; };
    float step = s.count ? Length(at(s.count - 1), p) : 0;
    if (s.count && !(step > 0.001f)) return;
    f.flown += step;
    if (s.count >= 2) {
        Vector a = at(s.count - 2), to = {p.x - a.x, p.y - a.y, p.z - a.z};
        float along = to.x * f.heading.x + to.y * f.heading.y + to.z * f.heading.z;
        Vector line = {a.x + f.heading.x * along, a.y + f.heading.y * along, a.z + f.heading.z * along};
        if (Length(line, p) < 0.01f + 0.0001f * f.flown) {
            s.points[s.count - 1] = {p.x, p.y, p.z};
            return;
        }
    }
    if (s.count == Shot::kMost) {  // a very long way: every second point is enough
        int left = 0;
        for (int i = 0; i < s.count; i += 2) s.points[left++] = s.points[i];
        if (s.count % 2 == 0) s.points[left++] = s.points[s.count - 1];
        s.points.resize(left);
        s.count = left;
    }
    if (s.count) {
        Vector a = at(s.count - 1);
        f.heading = {(p.x - a.x) / step, (p.y - a.y) / step, (p.z - a.z) / step};
    }
    s.points.push_back({p.x, p.y, p.z});
    s.count++;
}

// The way as it is shown, which starts at the muzzle and joins the bullet's own way softly, far out.
// That does not depend on how far the bullet has come, so what is drawn once stays where it is. For a hit
// closer than that the two ways meet at the hit, in a straight line when the bullet flew in one.
constexpr float kJoin = 300;

Shot FromMuzzle(const Flight& f) {
    Shot s = f.shot;
    std::vector<float> along(s.points.size());
    auto at = [&](int i) { Vector v; memcpy(&v, f.shot.points[i].data(), sizeof(v)); return v; };
    for (int i = 1; i < s.count; i++) along[i] = along[i - 1] + Length(at(i - 1), at(i));
    if (!s.count) return s;
    float whole = along[s.count - 1];
    auto aside = [&](float at) { return f.hit && whole < kJoin ? std::max(0.0f, 1 - at / whole) : std::max(0.0f, 1 - at / kJoin) * std::max(0.0f, 1 - at / kJoin); };
    if (s.struck && whole > 0) {
        float part = aside(f.struckAt);
        s.mark[0] += f.aside.x * part;
        s.mark[1] += f.aside.y * part;
        s.mark[2] += f.aside.z * part;
    }
    // Where the shown way meets the surface, which is not where the bullet's own way does.
    s.holes.clear();
    for (const Passed& p : f.passed) {
        const Vector moved = f.aside * (whole > 0 ? aside(p.flown) : 0);
        const float into = Dot(p.way, p.normal), off = std::fabs(into) > 0.2f ? -Dot(moved, p.normal) / into : 0;
        const Vector at = p.at + moved + p.way * std::min(std::max(off, -2.0f), 2.0f);
        s.holes.push_back({at.x, at.y, at.z, p.normal.x, p.normal.y, p.normal.z});
    }
    for (int i = 0; i < s.count && whole > 0; i++) {
        float part = aside(along[i]);
        s.points[i][0] += f.aside.x * part;
        s.points[i][1] += f.aside.y * part;
        s.points[i][2] += f.aside.z * part;
    }
    return s;
}

// Remembers the bullets that have been fired since the last time.
void FindNewBullets(Object* strategy, bool mine, const Bullet* bullets, int count) {
    bool isNew[kMostBullets], any = false;
    AcquireSRWLockShared(&g_flightLock);
    for (int i = 0; i < count; i++) {
        isNew[i] = std::none_of(g_flights.begin(), g_flights.end(), [&](const Flight& f) { return Same(f, strategy, bullets[i]); });
        any = any || isNew[i];
    }
    ReleaseSRWLockShared(&g_flightLock);
    if (!any) return;
    Vector muzzle;
    bool known = false;
    auto look = [&] { known = Muzzle(strategy, mine, muzzle); };
    if (!Guarded(look)) known = false;
    ULONGLONG now = GetTickCount64();
    AcquireSRWLockExclusive(&g_flightLock);
    for (int i = 0; i < count; i++) {
        if (!isNew[i]) continue;
        const Bullet& b = bullets[i];
        if (g_flights.size() >= kMostFlights) g_flights.erase(g_flights.begin());
        Flight f = {{}, {}, false, strategy, b.way, b.index, b.mark, now, 0, 0};
        f.shot.mine = mine;
        if (known && b.flown < 0.01f && Length(muzzle, b.at) < 8) f.aside = {muzzle.x - b.at.x, muzzle.y - b.at.y, muzzle.z - b.at.z};
        AddPoint(f, b.at);
        g_flights.push_back(f);
    }
    ReleaseSRWLockExclusive(&g_flightLock);
    static volatile LONG logged[2];
    if (!InterlockedExchange(&logged[mine], 1))
        Log("Tracers: %s first bullet from %.1f %.1f %.1f, muzzle %s, %.2f m from there", mine ? "the player's" : "somebody's", bullets[0].at.x, bullets[0].at.y,
            bullets[0].at.z, known ? "known" : "not known", known ? Length(muzzle, bullets[0].at) : 0.0f);
}

// held: the trainer stops them itself, at the first thing (see HoldBullets).
void MoveBullets(Object* strategy, const Bullet* before, int count, const Bullet* after, int left, const bool* hurt, const Holes& holes, bool held) {
    ULONGLONG now = GetTickCount64();
    AcquireSRWLockExclusive(&g_flightLock);
    for (int i = 0; i < count; i++) {
        auto f = std::find_if(g_flights.begin(), g_flights.end(), [&](const Flight& f) { return Same(f, strategy, before[i]); });
        if (f == g_flights.end()) continue;
        const Bullet* still = std::find_if(after, after + left, [&](const Bullet& b) { return Same(*f, strategy, b); });
        f->seen = now;
        bool gone = still == after + left;
        // A bullet that flies on went through everything. One that is gone was stopped by the first thing,
        // unless the one behind that has lost health.
        const Bullet& b = before[i];
        const float ends = Length(b.at, b.end), at = b.living ? Length(b.at, b.place) : 0;
        bool struck = b.living && (!gone || b.first || hurt[i] || (b.known && at < ends + 0.01f));
        const Vector end = struck && (!b.known || at > ends) ? b.place : b.end;
        float came = gone ? Length(b.at, end) - 0.001f : Length(b.at, still->at);
        if (!gone && held && b.stops) came = std::min(came, ends - 0.001f);
        const Vector way = Length({}, b.step) > 0 ? b.step * (1 / Length({}, b.step)) : b.way;
        for (int k = 0; k < holes.count; k++) {
            const Hole& h = holes.list[k];
            if (h.bullet != i || h.far_ > came || f->passed.size() >= 64) continue;
            const float size = Length({}, h.normal);
            f->passed.push_back({h.at, size > 0.5f && size < 1.5f ? h.normal * (1 / size) : way * -1, way, f->flown + h.far_});
        }
        static volatile LONG lines;
        if (b.stops && b.known && !gone && !held && came > ends + 1 && InterlockedIncrement(&lines) <= 10)
            Log("Tracers: a bullet flew on after %.1f m, where the sum had stopped it", ends);
        if (struck && !f->shot.struck) {
            f->shot.struck = true;
            memcpy(f->shot.mark, &b.place, sizeof(b.place));
            const Shot& s = f->shot;
            f->struckAt = f->flown + Length({s.points[s.count - 1][0], s.points[s.count - 1][1], s.points[s.count - 1][2]}, b.place);
            static volatile LONG logged;
            if (!InterlockedExchange(&logged, 1)) Log("Tracers: first hit on something with health %.0f at %.1f %.1f %.1f", b.healthy, b.place.x, b.place.y, b.place.z);
        }
        if (gone) {
            AddPoint(*f, end);
            f->hit = b.stops || struck;
            f->ended = now;
        } else if (Length(still->at, before[i].at) > 0.001f) {
            AddPoint(*f, still->at);
        }
    }
    ReleaseSRWLockExclusive(&g_flightLock);
}

void TracersFailed() {
    if (InterlockedExchange(&g_tracersWork, 0)) Log("Tracers: a bullet is not built as expected, so there are no tracers until the next start");
}

void StrikesFailed(Bullet* bullets, int count) {
    for (int i = 0; i < count; i++) bullets[i].living = false;
    if (InterlockedExchange(&g_strikesWork, 0)) Log("Tracers: what a bullet has hit is not built as expected, so there are no hitmarkers until the next start");
}

template <int N>
void BulletUpdate(Object* strategy, float seconds, uint64_t phase, uint64_t unused) {
    Object* owner = nullptr;
    int now = int(uint32_t(phase)), count = 0, left = 0;
    bool trace = g_traceMine || g_traceOthers;
    bool wanted = (trace || AimRuns() || g_hitscan || g_bendOn) && g_tracersWork && g_state == LONG(State::kRunning) && (now == 1 || now == 2), mine = false;
    Bullet before[kMostBullets], after[kMostBullets];
    Hurry hurries[kMostBullets] = {};
    int hurried = 0;
    BulletHold hold;
    hold.on = false;
    hold.count = 0;
    Holes holes;
    if (wanted) {
        auto look = [&] {
            count = ReadBullets(strategy, before);
            if (!count) return;
            Object* weapon = At<Object*>(strategy, kStrategyWeapon);
            mine = weapon && IsPlayersHandle(At<Object*>(weapon, kWeaponOwner));
            if (!weapon) { count = 0; return; }
            owner = At<Object*>(weapon, kWeaponOwner);
        };
        if (!Guarded(look)) { TracersFailed(); count = 0; }
        auto ends = [&] {
            holes.count = 0;
            const float cost = mine && GoesThroughAll() ? 0 : At<float>(strategy, kEnergyCost);
            for (int i = 0; i < count; i++) {
                before[i].hit = before[i].stops = false;
                FindEnd(before[i], i, cost, owner, holes);
            }
        };
        if (count && now == 2 && !Guarded(ends)) {
            if (InterlockedExchange(&g_costsWork, 0)) Log("Tracers: what a bullet goes through could not be read, so tracers end at the first thing until the next start");
            if (!Guarded(ends)) { TracersFailed(); count = 0; }
        }
        auto aim = [&] { AimBullets(strategy, At<Object*>(strategy, kStrategyWeapon), before, count); };
        if (count && mine && now == 1 && AimRuns() && g_aimReady && g_aimWorks && !Guarded(aim)) AimFailed("a bullet");
        auto hurry = [&] { HurryBullets(strategy, count, seconds, hurries); };
        if (count && mine && now == 1 && g_hitscan && g_hitscanWorks) {
            hurried = count;
            if (!Guarded(hurry)) HitscanFailed();
        }
        if (count && now == 1 && g_bendOn && g_bendWorks) BendBullets(strategy, seconds, mine);
        auto catch_ = [&] { HoldBullets(strategy, hold); };
        if (count && mine && now == 2 && g_bendOn && g_bendWorks && !Guarded(catch_)) { hold.count = 0; BendFailed("what a bullet has hit"); }
        if (!(mine ? g_traceMine : g_traceOthers)) count = 0;
        auto strikes = [&] { for (int i = 0; i < count; i++) if (before[i].hit) FindStrike(before[i], owner); };
        if (count && now == 2 && g_strikesWork && !Guarded(strikes)) StrikesFailed(before, count);
        if (count && now == 1) FindNewBullets(strategy, mine, before, count);
    }
    g_bullets[N](strategy, seconds, phase, unused);
    auto calm = [&] { CalmBullets(strategy, hurried, hurries); };
    if (hurried && !Guarded(calm)) HitscanFailed();
    if (hold.on) ReleaseBullets(strategy, hold);
    if (!count || now != 2) return;
    auto look = [&] { left = ReadBullets(strategy, after); };
    if (!Guarded(look)) return TracersFailed();
    bool hurt[kMostBullets] = {};
    auto compare = [&] { for (int i = 0; i < count; i++) hurt[i] = before[i].living && At<float>(before[i].health, 0x18) < before[i].healthy; };
    if (!Guarded(compare)) memset(hurt, 0, sizeof(hurt));  // it is gone
    MoveBullets(strategy, before, count, after, left, hurt, holes, hold.count > 0);
}

constexpr UpdateFn kBulletDetours[kBulletClasses] = {BulletUpdate<0>, BulletUpdate<1>, BulletUpdate<2>, BulletUpdate<3>, BulletUpdate<4>};

void FollowShot(Object* self, uint64_t id, bool isNew, bool mine, const Vector& at, const Vector& aside, bool sticks) {
    ULONGLONG now = GetTickCount64();
    AcquireSRWLockExclusive(&g_flightLock);
    auto f = std::find_if(g_flights.begin(), g_flights.end(), [&](const Flight& f) { return f.strategy == self && !f.ended && f.mark == uint32_t(id) && f.index == int(id >> 32); });
    if (f != g_flights.end()) {
        const float* last = f->shot.points[f->shot.count - 1].data();
        if (Length(at, {last[0], last[1], last[2]}) > 0.01f) f->seen = now;  // else it lies somewhere, and ends by itself
        AddPoint(*f, at);
        if (sticks) { f->hit = true; f->ended = now; }
    } else if (isNew && !sticks) {
        if (g_flights.size() >= kMostFlights) g_flights.erase(g_flights.begin());
        Flight n = {{}, aside, false, self, {}, int(id >> 32), uint32_t(id), now, 0, 0};
        n.shot.mine = mine;
        AddPoint(n, at);
        g_flights.push_back(n);
    }
    ReleaseSRWLockExclusive(&g_flightLock);
}

void InstallTracers() {
    InstallFlyers(false);
    bool ok = Resolve(kRayResult, g_rayResult);
    for (const Method& m : kBullets) ok = ok && Is(m, kBulletIndex);
    for (int i = 0; i < kBulletClasses; i++) ok = ok && Swap(kBullets[i], kBulletIndex, kBulletDetours[i], g_bullets[i]);
    if (!ok) InterlockedExchange(&g_tracersWork, 0);
    if (!Resolve(kBodyOf, g_bodyOf)) StrikesFailed(nullptr, 0);
    if (!Resolve(kMaterialOf, g_materialOf) || !Resolve(kVehicleClass, g_vehicleClass)) { InterlockedExchange(&g_costsWork, 0); Log("Tracers: what walls cost was not found, so they end at the first one"); }
    Log(ok ? "Tracers: ready" : "Tracers: the game's code for bullets is not what was expected");
}

bool TracersWork() { return g_tracersWork != 0; }

void SetTracers(bool mine, bool others, float keep) {
    InterlockedExchange(&g_traceMine, mine);
    InterlockedExchange(&g_traceOthers, others);
    AcquireSRWLockExclusive(&g_flightLock);
    g_keepShots = keep;
    ReleaseSRWLockExclusive(&g_flightLock);
}

void Shots(std::vector<Shot>& out) {
    out.clear();
    ULONGLONG now = GetTickCount64();
    AcquireSRWLockExclusive(&g_flightLock);
    for (auto it = g_flights.begin(); it != g_flights.end();) {
        if (!it->ended && now - it->seen > 500) it->ended = it->seen;  // the weapon is gone, or the game is paused
        it->shot.ended = it->ended ? std::max(0.001f, float(now - it->ended) / 1000) : 0;
        if (it->shot.ended > g_keepShots) { it = g_flights.erase(it); continue; }
        if (it->shot.count > 1 && (it->shot.mine ? g_traceMine : g_traceOthers)) out.push_back(FromMuzzle(*it));
        ++it;
    }
    ReleaseSRWLockExclusive(&g_flightLock);
}

}  // namespace entities

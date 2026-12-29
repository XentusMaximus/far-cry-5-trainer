// Gravity. People have their own each, and vehicles, bodies and loose things share that of the game's physics.
#include "internal.h"
#include "gravity.h"

#include <atomic>

namespace entities {

volatile LONG g_pullOn, g_pullWorks = 1;  // on: something is not as usual

namespace {

using SetPullFn = void (*)(Object* body, const Vector* pull);
struct Pull { Vector game, ours; };
std::atomic<float> g_ownPull{1}, g_peoplesPull{1}, g_thingsPull{1}, g_thingsNow{1};
SRWLOCK g_pullLock = SRWLOCK_INIT;
std::unordered_map<Object*, Pull> g_pulls;  // those that were changed, guarded by g_pullLock
Pull g_worldPull;
Object* g_pulledWorld;

bool Same(const Vector& a, const Vector& b) { return a.x == b.x && a.y == b.y && a.z == b.z; }

void PullFails(const char* what) {
    if (InterlockedExchange(&g_pullWorks, 0)) Log("Gravity: %s, so it is off until the next start", what);
}

void PullPerson(Object* pawn, float times) {
    Object* motion = g_motionOf(pawn, 0);
    Object* body = motion ? At<Object*>(motion, kMotionBody) : nullptr;
    if (!body || At<uint8_t*>(body, 0) != g_game.base + kBodyGravityMethod.table) return;
    Object* numbers = At<Object*>(body, kBodyNumbers);
    if (!numbers) return;
    const Vector now = At<Vector>(numbers, kBodyPull);
    Vector to = now;
    AcquireSRWLockExclusive(&g_pullLock);
    const auto it = g_pulls.find(body);
    const bool ours = it != g_pulls.end() && Same(it->second.ours, now);
    const Vector game = ours ? it->second.game : now;  // the game can choose another one, and a new body can be at an old place
    if (times == 1) {
        to = game;
        if (it != g_pulls.end()) g_pulls.erase(it);
    } else {
        if (g_pulls.size() > 2000) g_pulls.clear();
        to = game * times;
        g_pulls[body] = {game, to};
    }
    ReleaseSRWLockExclusive(&g_pullLock);
    if (Same(to, now)) return;
    At<SetPullFn>(At<Object*>(body, 0), kBodyGravityIndex * 8)(body, &to);
    static volatile LONG logged;
    if (InterlockedIncrement(&logged) <= 3) Log("Gravity: somebody had %.2f and has %.2f now", now.z, to.z);
}

void PullThings(float times) {
    Object* physics = At<Object*>(g_game.base, kPhysicsWorld);
    Object* holder = physics ? At<Object*>(physics, kWorldHolder) : nullptr;
    Object* world = holder ? At<Object*>(holder, kHavokWorld) : nullptr;
    if (!world) { g_thingsNow = 1; return; }
    if (At<uint8_t*>(world, 0) != g_game.base + kHavokWorldTable) return PullFails("the world of the physics is not where it was expected");
    const Vector now = At<Vector>(world, kHavokPull);
    if (g_pulledWorld != world || !Same(now, g_worldPull.ours)) {
        if (!(std::fabs(now.z) < 200 && std::fabs(now.x) < 200 && std::fabs(now.y) < 200)) return PullFails("the gravity of the physics is not where it was expected");
        g_worldPull.game = now;
    }
    const Vector to = g_worldPull.game * times;
    g_worldPull.ours = to;
    g_pulledWorld = world;
    g_thingsNow = times;
    if (Same(to, now)) return;
    memcpy(world + kHavokPull, &to, sizeof(to));
    static volatile LONG logged;
    if (InterlockedIncrement(&logged) <= 3) Log("Gravity: things had %.2f and have %.2f now", now.z, to.z);
}

bool ChangedPeople() {
    AcquireSRWLockShared(&g_pullLock);
    const bool some = !g_pulls.empty();
    ReleaseSRWLockShared(&g_pullLock);
    return some;
}

}  // namespace

float ThrowGravity() { return kThrowGravity * g_thingsNow; }
float PlayersGravity() { return g_pullWorks ? g_ownPull.load() : 1; }

// After the update of the player, and of each other person or animal.
void FollowGravity(Object* pawn, bool player) {
    if (!g_pullWorks || (!g_pullOn && !ChangedPeople() && g_thingsNow == 1)) return;
    static const bool found = (g_motionOf || Resolve(kMotionOf, g_motionOf)) && Is(kBodyGravityMethod, kBodyGravityIndex);
    if (!found) return PullFails("the game's functions for it were not found");
    auto pull = [&] {
        PullPerson(pawn, player ? g_ownPull : g_peoplesPull);
        if (player) PullThings(g_thingsPull);
    };
    if (!Guarded(pull)) PullFails("somebody is not built as expected");
}

void SetGravity(float player, float people, float things) {
    g_ownPull = player;
    g_peoplesPull = people;
    g_thingsPull = things;
    InterlockedExchange(&g_pullOn, player != 1 || people != 1 || things != 1);
}
bool GravityWorks() { return g_pullWorks != 0; }

}  // namespace entities

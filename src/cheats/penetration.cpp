// Tells whether a bullet would get through what the player looks at, with the same sum as the autowall.
#include "internal.h"
#include "penetration.h"

namespace entities {

volatile LONG g_wallsWatched;

namespace {

constexpr float kLooksAhead = 200;  // meters
constexpr double kLooksEvery = 0.05;
WallAhead g_aheadNow;        // guarded by g_lock, like the next one
ULONGLONG g_aheadTime;

}  // namespace

namespace {

void Look(const Sight& sight) {
    WallAhead ahead;
    Object* weapon = InHands();
    if (g_wallsWork && weapon && IsGun(weapon)) {
        BulletWay way;
        bool met = false;
        const float full = FollowBullet(sight.pawn, weapon, sight.from, sight.from + sight.forward * kLooksAhead, way, [&](uint64_t id) {
            AcquireSRWLockShared(&g_lock);
            auto other = g_people.find(id);
            met = other != g_people.end() && (other->second.person.kind == kHuman || other->second.person.kind == kAnimal);
            ReleaseSRWLockShared(&g_lock);
            return met ? kEndsHere : kGoesOn;
        });
        if (full > 0 && way.things) {
            const float left = GoesThroughAll() ? full : met ? way.left : way.passed ? way.behind : 0;
            ahead.state = left > 0 ? kGoesThrough : kIsStopped;
            ahead.damage = left > 0 ? left : 0;
            ahead.part = ahead.damage / full;
            ahead.person = met;
            ahead.walls = left > 0 ? GoesThroughAll() ? way.things : way.passed : 0;
            static volatile LONG lines;
            static int before = kNoWall;
            if (ahead.state != before && InterlockedIncrement(&lines) <= 30)
                Log("Penetration: %s, %d walls, %.0f of %.0f damage left %s", left > 0 ? "goes through" : "stopped", way.things, ahead.damage, full, met ? "for somebody behind them" : "behind the last one it gets through");
            before = ahead.state;
        }
    }
    AcquireSRWLockExclusive(&g_lock);
    g_aheadNow = ahead;
    g_aheadTime = GetTickCount64();
    ReleaseSRWLockExclusive(&g_lock);
}

}  // namespace

// Apart from the aimbot, so that neither stops the other when something can't be read.
void LookAtWall() {
    static double last;
    static ULONGLONG paused;
    const double now = Seconds();
    if (!g_wallsWatched || !g_aimReady || (now - last < kLooksEvery && now >= last)) return;
    last = now;
    const Sight sight = CurrentSight();
    if (!sight.pawn || GetTickCount64() < paused) return;
    auto look = [&] { Look(sight); };
    if (Guarded(look)) return;
    paused = GetTickCount64() + 1500;
    static volatile LONG logged;
    if (InterlockedIncrement(&logged) <= 10) Log("Penetration: what is ahead could not be read, trying again in a moment");
}

void WatchWalls(bool wanted) { InterlockedExchange(&g_wallsWatched, wanted); }

WallAhead CurrentWall() {
    AcquireSRWLockShared(&g_lock);
    WallAhead ahead = g_aheadNow;
    const bool old = GetTickCount64() - g_aheadTime > 300;
    ReleaseSRWLockShared(&g_lock);
    return old || !g_wallsWatched ? WallAhead() : ahead;
}

}  // namespace entities

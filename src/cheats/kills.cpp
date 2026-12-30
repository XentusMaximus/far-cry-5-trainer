// Notices what the player kills, for the kill effects.
#include "internal.h"
#include "dummy.h"
#include "kills.h"

#include <algorithm>
#include <atomic>
#include <cmath>

namespace entities {

volatile LONG g_killsOn;

namespace {

constexpr ULONGLONG kBleeds = 5000;  // who dies so long after a hit of the player's, as in a fire, is a kill
constexpr size_t kMostKills = 24;
struct Hurt { ULONGLONG time; bool enemy, dead; Vector at; Object* handle; };  // handle: with a reference of ours, or null
struct Noted { Kill kill; ULONGLONG time; bool placed; };

SRWLOCK g_killLock = SRWLOCK_INIT;  // guards these. Nothing else is locked inside of it
std::unordered_map<uint64_t, Hurt> g_hurt;
std::vector<Noted> g_kills;
uint32_t g_killNumber;
std::atomic<float> g_keepKills{1};
volatile LONG g_tryKill;

void AddKill(const Vector& at, bool enemy) {
    Noted n = {};
    n.kill = {{at.x, at.y, at.z}, {0, 0}, {0, 1}, enemy, 0, ++g_killNumber};
    n.time = GetTickCount64();
    if (g_kills.size() >= kMostKills) g_kills.erase(g_kills.begin());
    g_kills.push_back(n);
}

struct Known { bool enemy, updated; Vector at; };  // updated: by the game in the last moments, which it only does while they live
Known AboutThem(uint64_t id) {
    Known k = {};
    AcquireSRWLockShared(&g_lock);
    const auto it = g_people.find(id);
    if (it != g_people.end()) {
        const Person& p = it->second.person;
        k = {p.relation == kHostile || p.relation == kSuspicious, GetTickCount64() < it->second.time + 400, {p.position[0], p.position[1], p.position[2]}};
    }
    ReleaseSRWLockShared(&g_lock);
    return k;
}

// Our reference is given back, or the handle is simply left behind when it was the last one. It is tiny.
void GiveBack(Hurt& h) {
    if (h.handle) InterlockedDecrement(reinterpret_cast<volatile LONG*>(h.handle + 8));
    h.handle = nullptr;
}

// The damage is only known before armor and hits to the head are counted, and the game stops updating who is dead. So
// everybody who was hurt is looked at for a while.
void WatchHurt() {
    struct One { uint64_t id; Object* handle; ULONGLONG time; };
    static std::vector<One> all;  // only used by the player's update
    all.clear();
    const ULONGLONG now = GetTickCount64();
    AcquireSRWLockExclusive(&g_killLock);
    for (auto it = g_hurt.begin(); it != g_hurt.end();) {
        Hurt& h = it->second;
        if (h.dead || now > h.time + kBleeds) GiveBack(h);
        if (now > h.time + 60000) { it = g_hurt.erase(it); continue; }
        if (!h.dead && now <= h.time + kBleeds) all.push_back({it->first, h.handle, h.time});
        ++it;
    }
    ReleaseSRWLockExclusive(&g_killLock);
    for (const One& one : all) {  // only this function gives the references back
        bool dead = false, placed = false;
        float health = -1;
        Vector at = {};
        if (one.handle) {
            auto look = [&] {
                Object* entity = At<Object*>(one.handle, 0x10);
                if (!entity) { dead = true; return; }  // gone, as things that blow up
                at = At<Vector>(entity, 0x60);
                placed = true;
                Object* counters = Component(entity, g_game.countersClass());
                Object* counter = counters ? At<Object*>(counters, 0x48) : nullptr;
                if (counter) health = At<float>(counter, 0x18), dead = !(health > 0);
            };
            if (!Guarded(look)) dead = false;
        } else if (now > one.time + 500) {
            dead = !AboutThem(one.id).updated;
        }
        if (dead) NoteDead(one.id, placed ? &at : nullptr);
    }
}

}  // namespace

// The player hurts somebody, or anything else with health. left: what they have after it, as far as that is known. handle:
// theirs, or null.
void NoteHurt(uint64_t id, Object* handle, float left) {
    if (!g_killsOn || IsDummy(id)) return;
    const Known known = AboutThem(id);
    Vector at = known.at;
    if (handle) {
        auto place = [&] { if (Object* entity = At<Object*>(handle, 0x10)) at = At<Vector>(entity, 0x60); };
        if (!Guarded(place)) return;
    }
    const ULONGLONG now = GetTickCount64();
    AcquireSRWLockExclusive(&g_killLock);
    Hurt& h = g_hurt[id];
    if (!h.dead) {
        if (!h.handle && handle) InterlockedIncrement(reinterpret_cast<volatile LONG*>(handle + 8)), h.handle = handle;
        h.time = now;
        h.enemy |= known.enemy;
        h.dead = !(left > 0);
        h.at = at;
        if (h.dead) AddKill(at, h.enemy);
    }
    ReleaseSRWLockExclusive(&g_killLock);
}

// Somebody has no health left. at: null for where they were hurt.
void NoteDead(uint64_t id, const Vector* at) {
    if (!g_killsOn) return;
    AcquireSRWLockExclusive(&g_killLock);
    const auto it = g_hurt.find(id);
    if (it != g_hurt.end() && !it->second.dead && GetTickCount64() - it->second.time < kBleeds) {
        it->second.dead = true;
        AddKill(at ? *at : it->second.at, it->second.enemy);
    }
    ReleaseSRWLockExclusive(&g_killLock);
}

// In the update of the player: finds the ground below new ones, and which way it falls.
void FollowKills(Object* pawn) {
    if (!g_killsOn) return;
    WatchHurt();
    Vector player;
    AcquireSRWLockShared(&g_lock);
    player = {g_playerPosition[0], g_playerPosition[1], g_playerPosition[2]};
    ReleaseSRWLockShared(&g_lock);
    const Sight sight = CurrentSight();
    if (g_tryKill && sight.pawn == pawn) {
        const float flat = std::sqrt(sight.forward.x * sight.forward.x + sight.forward.y * sight.forward.y);
        if (flat > 0.01f && InterlockedExchange(&g_tryKill, 0)) {
            AcquireSRWLockExclusive(&g_killLock);
            AddKill(player + Vector{sight.forward.x, sight.forward.y, 0} * (7 / flat), true);
            ReleaseSRWLockExclusive(&g_killLock);
        }
    }
    Noted n = {};
    AcquireSRWLockShared(&g_killLock);
    for (const Noted& k : g_kills) if (!k.placed) { n = k; break; }  // one in each frame
    ReleaseSRWLockShared(&g_killLock);
    if (!n.kill.number) return;
    const Vector at = {n.kill.at[0], n.kill.at[1], n.kill.at[2]};
    const auto look = [&] {
        const float z = GroundBelow(pawn, at);
        const float x = GroundBelow(pawn, {at.x + 0.7f, at.y, z}) - GroundBelow(pawn, {at.x - 0.7f, at.y, z});
        const float y = GroundBelow(pawn, {at.x, at.y + 0.7f, z}) - GroundBelow(pawn, {at.x, at.y - 0.7f, z});
        n.kill.at[2] = z;
        if (std::fabs(x) < 1.4f && std::fabs(y) < 1.4f) n.kill.slope[0] = x / 1.4f, n.kill.slope[1] = y / 1.4f;  // else there is an edge
    };
    if (!Guarded(look)) n.kill.at[2] = at.z;
    const float dx = at.x - player.x, dy = at.y - player.y, away = std::sqrt(dx * dx + dy * dy);
    if (away > 0.1f) n.kill.away[0] = dx / away, n.kill.away[1] = dy / away;
    AcquireSRWLockExclusive(&g_killLock);
    for (Noted& k : g_kills) if (k.kill.number == n.kill.number) k.kill = n.kill, k.placed = true;
    ReleaseSRWLockExclusive(&g_killLock);
    static volatile LONG logged;
    if (InterlockedIncrement(&logged) <= 10) Log("Kills: %s at %.1f %.1f %.1f, %.0f m away", n.kill.enemy ? "an enemy" : "somebody", n.kill.at[0], n.kill.at[1], n.kill.at[2], away);
}

void WatchKills(bool wanted, float keep) {
    g_keepKills = keep;
    InterlockedExchange(&g_killsOn, wanted);
}

void Kills(std::vector<Kill>& out) {
    out.clear();
    const ULONGLONG now = GetTickCount64();
    AcquireSRWLockExclusive(&g_killLock);
    g_kills.erase(std::remove_if(g_kills.begin(), g_kills.end(), [&](const Noted& n) { return now > n.time + ULONGLONG(g_keepKills * 1000); }), g_kills.end());
    for (const Noted& n : g_kills) {
        if (!n.placed) continue;
        out.push_back(n.kill);
        out.back().ago = float(now - n.time) / 1000;
    }
    ReleaseSRWLockExclusive(&g_killLock);
}

void TryKill() { InterlockedExchange(&g_tryKill, 1); }

}  // namespace entities

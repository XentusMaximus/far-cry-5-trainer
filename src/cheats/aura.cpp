// Kill-aura. It uses what the game's scripts kill somebody with, and names the player as the one who did it.
#include "internal.h"
#include "aura.h"
#include "vehicle.h"

#include <algorithm>
#include <atomic>
#include <vector>

namespace entities {

volatile LONG g_auraOn, g_auraWorks = 1;

namespace {

using KillFn = void (*)(const uint64_t* victim, uint64_t killer);
KillFn g_kill;
std::atomic<float> g_auraRange{25};
volatile LONG g_auraKills;

// Some can't die, such as people of the story. They are left alone after a few times. Only used in the update of the player.
struct Tried { int times; ULONGLONG last; };
std::unordered_map<uint64_t, Tried> g_tried;
constexpr int kMostTries = 3, kAtOnce = 4;

using HeightFn = float (*)(void* unused, float x, float y);  // of the terrain
HeightFn g_heightAt;
SRWLOCK g_ringLock = SRWLOCK_INIT;
std::vector<float> g_ring;
ULONGLONG g_ringTime;

// The range is a ball around the player, so on a slope or from high up the line is closer.
void DrawRing() {
    static bool looked;
    if (!looked && !Resolve(kTerrainHeight, g_heightAt)) g_heightAt = nullptr, Log("Kill-aura: the terrain's height was not found, so the circle is flat");
    looked = true;
    float at[3];
    if (!PlayerPosition(at)) return;
    const float range = g_auraRange;
    const int count = std::min(std::max(int(range * 4), 64), 360);
    std::vector<float> points(size_t(count + 1) * 3);
    auto follow = [&] {
        const bool terrain = g_heightAt && At<Object*>(g_game.base, kTerrain);
        // Flat in a cave or a bunker, which are below the terrain, and in the air.
        const float below = terrain ? g_heightAt(nullptr, at[0], at[1]) : -1;
        const bool flat = below <= -1 || at[2] < below - 3 || at[2] > below + range * 0.8f;
        for (int i = 0; i <= count; i++) {
            const float angle = 6.2831853f * float(i % count) / float(count), x = std::cos(angle), y = std::sin(angle);
            float away = range, z = at[2];
            for (int k = 0; k < 5 && !flat; k++) {
                const float ground = g_heightAt(nullptr, at[0] + x * away, at[1] + y * away);
                z = ground > -1 ? ground : at[2];
                const float up = z - at[2];
                away = (away + std::sqrt(std::max(range * range - up * up, 0.0f))) / 2;
            }
            float* p = &points[size_t(i) * 3];
            p[0] = at[0] + x * away;
            p[1] = at[1] + y * away;
            p[2] = z + 0.15f;
        }
    };
    if (!Guarded(follow)) {
        g_heightAt = nullptr;
        Log("Kill-aura: the terrain's height could not be read, so the circle is flat");
        return;
    }
    AcquireSRWLockExclusive(&g_ringLock);
    g_ring.swap(points);
    g_ringTime = GetTickCount64();
    ReleaseSRWLockExclusive(&g_ringLock);
}

}  // namespace

bool AuraRing(std::vector<float>& points) {
    if (!g_auraOn || !g_auraWorks) return false;
    AcquireSRWLockShared(&g_ringLock);
    const bool now = GetTickCount64() - g_ringTime < 300;
    if (now) points = g_ring;
    ReleaseSRWLockShared(&g_ringLock);
    return now;
}

void FollowAura() {
    if (!g_auraOn || !g_auraWorks) return;
    DrawRing();
    static ULONGLONG last;
    const ULONGLONG now = GetTickCount64();
    if (now - last < 100) return;
    last = now;
    if (!g_kill && !Resolve(kKill, g_kill)) {
        InterlockedExchange(&g_auraWorks, 0);
        Log("Kill-aura: the game's function for it was not found, so it does nothing");
        return;
    }
    static ULONGLONG noted;
    const bool note = now - noted > 5000;
    int all = 0, enemies = 0;
    float nearest = 1e9f, at[3];
    struct Near { float distance; uint64_t id; };
    std::vector<Near> found;
    uint64_t player = 0;
    const Aim aim = CurrentAim();  // its targets, also while the aimbot is off
    AcquireSRWLockShared(&g_lock);
    Object* entity = g_player ? At<Object*>(g_player, 0x10) : nullptr;
    if (entity) player = At<uint64_t>(entity, 8);
    const float range = g_auraRange;
    memcpy(at, g_playerPosition, sizeof(at));
    for (const auto& it : g_people) {
        const Person& p = it.second.person;
        if (now > it.second.time + 1000) continue;  // the times can also be a little later than now
        all++;
        enemies += IsWanted(p, aim);
        if (p.self || IsDummy(p.id) || !IsWanted(p, aim)) continue;
        float far2 = 0, head = 0;  // who sits in a vehicle may have a place that stays behind, but not their bones
        for (int i = 0; i < 3; i++) {
            far2 += (p.position[i] - at[i]) * (p.position[i] - at[i]);
            head += (p.joints[kHead][i] - at[i]) * (p.joints[kHead][i] - at[i]);
        }
        if (p.skeleton && p.joints[kHead][3]) far2 = std::min(far2, head);
        nearest = std::min(nearest, far2);
        if (far2 <= range * range) found.push_back({far2, p.id});
    }
    ReleaseSRWLockShared(&g_lock);
    static int notes;
    if (note && notes < 60) {
        noted = now;
        notes++;
        Log("Kill-aura: at %.0f %.0f %.0f, vehicle %d, %d around, %d of them targets, the nearest %.0f m away, range %.0f", at[0], at[1], at[2], InVehicle(), all, enemies,
            nearest < 1e9f ? std::sqrt(nearest) : -1.0f, range);
    }
    if (!player) return;
    std::sort(found.begin(), found.end(), [](const Near& a, const Near& b) { return a.distance < b.distance; });
    if (g_tried.size() > 1000) g_tried.clear();
    int killed = 0;
    for (const Near& n : found) {
        Tried& t = g_tried[n.id];
        if (t.times && now - t.last > 60000) t.times = 0;
        if (t.times >= kMostTries || (t.times && now - t.last < 1000)) continue;
        if (killed++ == kAtOnce) break;
        t.last = now;
        if (!t.times++) InterlockedIncrement(&g_auraKills);
        // Without g_lock, as the game comes back to our own functions.
        NoteHurt(n.id, nullptr, 1);  // whether it worked is seen when they are dead
        auto kill = [&] { g_kill(&n.id, player); };
        if (!Guarded(kill)) {
            InterlockedExchange(&g_auraWorks, 0);
            Log("Kill-aura: the game's function for it failed, so it is off until the next start");
            return;
        }
        static volatile LONG logged;
        if (InterlockedIncrement(&logged) <= 5) Log("Kill-aura: killed somebody %.0f m away", std::sqrt(n.distance));
    }
}

void SetAura(bool on, float range) {
    g_auraRange = range;
    InterlockedExchange(&g_auraOn, on);
}
bool AuraWorks() { return g_auraWorks != 0; }
int AuraKills() { return g_auraKills; }

}  // namespace entities

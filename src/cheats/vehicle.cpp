// Indestructible vehicle. Each vehicle has a switch that says whether it can be damaged, which the game itself uses for some.
#include "internal.h"
#include "vehicle.h"

#include <algorithm>
#include <atomic>
#include <vector>

namespace entities {

volatile LONG g_tough, g_toughWorks = 1;

namespace {

using VehicleOfFn = uint64_t* (*)(const uint64_t* person, uint64_t* out);  // all ones: none
VehicleOfFn g_vehicleOf;
std::atomic<uint64_t> g_ownVehicle{0};
SRWLOCK g_toughLock = SRWLOCK_INIT;
std::vector<uint64_t> g_toughened;  // those that can't be damaged only because of us

void Fail(const char* why) {
    if (InterlockedExchange(&g_toughWorks, 0)) Log("Vehicle: %s, so vehicles stay as they are", why);
}

}  // namespace

// Where the player's vehicle was last, and when. Guarded by g_toughLock.
static float g_vehicleAt[3];
static ULONGLONG g_vehicleTime;

bool VehiclePosition(float (&at)[3]) {
    if (!g_ownVehicle) return false;
    AcquireSRWLockShared(&g_toughLock);
    memcpy(at, g_vehicleAt, sizeof(at));
    const bool known = GetTickCount64() - g_vehicleTime < 1000;
    ReleaseSRWLockShared(&g_toughLock);
    return known;
}

// In the update of the player: which vehicle it is.
void FollowOwnVehicle(Object* pawn) {
    if (!g_toughWorks) { g_ownVehicle = 0; return; }
    if (!g_vehicleOf && !Resolve(kVehicleOf, g_vehicleOf)) return Fail("what tells the vehicle of a person was not found");
    uint64_t vehicle = ~0ull;
    auto look = [&] {
        Object* handle = At<Object*>(pawn, 8);
        Object* entity = handle ? At<Object*>(handle, 0x10) : nullptr;
        if (!entity) return;
        const uint64_t id = At<uint64_t>(entity, 8);
        g_vehicleOf(&id, &vehicle);
    };
    if (!Guarded(look)) return Fail("the player's vehicle could not be read");
    vehicle = vehicle == ~0ull ? 0 : vehicle;
    if (g_ownVehicle.exchange(vehicle) == vehicle) return;
    AcquireSRWLockExclusive(&g_toughLock);
    g_vehicleTime = 0;  // that was the place of the one before
    ReleaseSRWLockExclusive(&g_toughLock);
}

// Before the update of each vehicle.
void ToughenVehicle(Object* self) {
    auto change = [&] {
        Object* handle = At<Object*>(self, 8);
        Object* entity = handle ? At<Object*>(handle, 0x10) : nullptr;
        if (!entity) return;
        const uint64_t id = At<uint64_t>(entity, 8);
        const bool players = id == g_ownVehicle, own = g_tough && players;
        uint8_t& canBreak = self[kCanBreak];
        float at[3];
        memcpy(at, entity + 0x60, sizeof(at));
        AcquireSRWLockExclusive(&g_toughLock);
        if (players) {
            memcpy(g_vehicleAt, at, sizeof(at));
            g_vehicleTime = GetTickCount64();
        }
        const auto it = std::find(g_toughened.begin(), g_toughened.end(), id);
        if (own && canBreak == 1) {
            canBreak = 0;
            if (it == g_toughened.end()) {
                g_toughened.push_back(id);
                static volatile LONG logged;
                if (InterlockedIncrement(&logged) <= 5) Log("Vehicle: the player's can't be damaged now");
            }
        } else if (!own && it != g_toughened.end()) {
            canBreak = 1;
            g_toughened.erase(it);
        }
        ReleaseSRWLockExclusive(&g_toughLock);
    };
    if (!Guarded(change)) Fail("a vehicle is not built as expected");
}

bool WatchesVehicles() {
    if (g_ownVehicle) return g_toughWorks != 0;
    AcquireSRWLockShared(&g_toughLock);
    const bool some = !g_toughened.empty();
    ReleaseSRWLockShared(&g_toughLock);
    return some;
}

void SetToughVehicle(bool on) { InterlockedExchange(&g_tough, on); }
bool ToughVehicleWorks() { return g_toughWorks != 0; }
bool InVehicle() { return g_ownVehicle != 0; }

bool SitsIn(const Person& vehicle) {
    if (vehicle.kind != kVehicle) return false;
    if (g_toughWorks) return vehicle.id == g_ownVehicle;
    float player[3];  // the next best thing
    return PlayerPosition(player) && Inside(vehicle, player, 0.5f);
}

}  // namespace entities

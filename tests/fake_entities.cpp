// Stands in for the files that read and change the game (INGAME in CMakeLists.txt): three people, an animal and a vehicle that stand still in front of the
// test camera. The stand-in for the game (dx11_app) puts a wall in front of the second one.
#include "cheats/aim.h"
#include "cheats/aura.h"
#include "cheats/dummy.h"
#include "cheats/burning.h"
#include "cheats/penetration.h"
#include "cheats/clock.h"
#include "cheats/vehicle.h"
#include "cheats/gravity.h"
#include "cheats/map.h"
#include "cheats/noclip.h"
#include "cheats/spawner.h"
#include "cheats/travel.h"
#include "cheats/weather.h"
#include "cheats/wingsuit.h"
#include "cheats/body.h"
#include "fake_body.h"
#include "cheats/classics.h"
#include "cheats/damage.h"
#include "cheats/kills.h"
#include "cheats/flight.h"
#include "cheats/grip.h"
#include "cheats/hud.h"
#include "cheats/moves.h"
#include "cheats/projectiles.h"
#include "cheats/reticle.h"
#include "cheats/spin.h"
#include "cheats/throws.h"
#include "cheats/tracers.h"
#include "cheats/view.h"
#include "cheats/weapons.h"
#include "game/entities.h"
#include <windows.h>
#include <cmath>
#include <cstring>

namespace entities {

static bool g_wanted;
void SetWanted(bool wanted) { g_wanted = wanted; }
void Poll() {}
void KeepDrawn(const std::vector<Place>&) {}
void SetCheats(const Cheats& c) { if (c.god || c.ammo || c.noSpread || c.noRecoil || c.noHeat || c.throwables || c.noBob || c.noSway || c.stillHands || c.fireSpeed != 1) g_wanted = true; }
void SetClassics(const Classics& c) { if (c.stamina || c.money || c.time != 1 || c.speed != 1) g_wanted = true; }
void AddTime(int) {}
void SetMoves(bool, bool, bool) {}
void AllowJumps(bool, bool) {}
void SetOneHit(bool) {}
static bool g_watchHits;
void WatchHits(bool wanted) { g_watchHits = wanted; }
float SinceHit() { return g_watchHits ? float(GetTickCount64() % 2000) / 1000 : 1e9f; }
long HitCount(bool others) { return others ? 0 : long(GetTickCount64() / 2000); }
bool OneHitWorks() { return true; }
static bool g_killsWanted;
void WatchKills(bool wanted, float) { g_killsWanted = wanted; }
void TryKill() {}
void Kills(std::vector<Kill>& out) {  // every 6 seconds one in front of the camera, or as old as the file kill-age says
    out.clear();
    if (!g_killsWanted) return;
    float ago = float(GetTickCount64() % 6000) / 1000;
    uint32_t number = uint32_t(GetTickCount64() / 6000) + 1;
    if (FILE* f = fopen("kill-age", "r")) {
        if (fscanf(f, "%f", &ago) == 1) number = 3;
        fclose(f);
    }
    out.push_back({{996.2f, 2006, 50}, {0, 0}, {-0.2f, 0.98f}, true, ago, number});
}
void SetHitscan(bool) {}
void SetBallistics(const Ballistics& b) { if (b.On()) g_wanted = true; }
bool BallisticsWork() { return true; }
bool HitscanWorks() { return true; }
bool MovesWork() { return true; }
bool ClassicsWork() { return true; }
static bool g_third;
void SetView(const View& v) { g_third = v.third; }
bool ThirdWorks() { return true; }
bool FirstPerson() { return !g_third; }
GameView GamesView() { return {75, 55}; }
void SetReticle(bool, bool) {}
void SetHudHidden(bool) {}
bool HudWorks() { return true; }
void SetHudColors(bool, const float (*)[3]) {}
bool HudColorsWork() { return true; }
static float g_fakeHour = 14.25f;
void SetClock(int mode, float hour, float) { if (mode == kClockHold) g_fakeHour = hour; }
void JumpClock(float hour) { g_fakeHour = hour; }
bool ClockWorks() { return true; }
void SetBurning(const Burning&) {}
bool BurningWorks() { return true; }
float GameHour() { return g_fakeHour; }
static bool g_ringOn; static float g_ringRange;
void SetAura(bool on, float range) { g_ringOn = on; g_ringRange = range; }
bool AuraRing(std::vector<float>& points) {  // around the camera, 1.5 m below it
    points.clear();
    for (int i = 0; i <= 96; i++) { float a = 6.2831853f * i / 96; points.insert(points.end(), {1000 + std::cos(a) * g_ringRange, 2000 + std::sin(a) * g_ringRange, 50.0f}); }
    return g_ringOn;
}
bool AuraWorks() { return true; }
int AuraKills() { return 7; }
static Dummy g_fakeDummy;
void SpawnDummy(float) { g_fakeDummy.state = kDummyStands; g_fakeDummy.hits = 3; g_fakeDummy.last = 42; g_fakeDummy.sum = 131; }
void RemoveDummy() { g_fakeDummy = {}; }
Dummy CurrentDummy() { return g_fakeDummy; }
void SetDummyKind(uint64_t) {}
uint64_t DummyKind() { return 0; }
void SetToughVehicle(bool) {}
void SetNoclip(bool, float) {}
void SteerNoclip(bool, bool, bool, int) {}
bool NoclipWorks() { return true; }
void SetGravity(float, float, float) {}
bool GravityWorks() { return true; }
void SetWings(const Wings&) {}
bool WingsWork() { return true; }
float WingSpeed() { return -1; }
void TravelTo(Travel, uint64_t) {}
const char* TravelNote() { return ""; }
std::vector<Goal> Outposts() { return {{1, {1300, 2100, 50}, 316}, {2, {200, 2900, 50}, 1204}, {3, {1000, -500, 50}, 2500}}; }
std::vector<Goal> Objectives() { return {{7, {1000, 2480, 50}, 480}}; }
bool GoalsKnown() { return true; }
void AllowFastTravel(bool) {}
bool TravelWorks() { return true; }
void SetMapFile(HMODULE) {}
void SetMapRevealed(bool) {}
bool MapWorks() { return true; }
void SetWeather(int, float) {}
bool WeatherWorks() { return true; }
void SetEffectsOff(bool) {}
bool EffectsWork() { return true; }
bool ToughVehicleWorks() { return true; }
bool InVehicle() { return false; }
bool SitsIn(const Person&) { return false; }
bool BlurWorks() { return true; }
void SetBlurOff(bool) {}
bool ReticleWorks() { return true; }
ReticlePlace PlaceOfReticle(float, float height) { return {0, height * 0.05f}; }
static bool g_watch;
void WatchSights(bool wanted) { g_watch = wanted; }
float Sights() { return g_watch && GetAsyncKeyState(VK_RBUTTON) < 0 ? 1.0f : 0.0f; }
bool SightsWork() { return true; }
bool ViewWorks() { return true; }
bool WeaponsWork() { return true; }
void SetAim(const Aim&) {}
void SetSpin(const Spin&) {}
bool SpinWorks() { return true; }
// The player stands to the left in front of the camera and moves a little. In first person the camera is in the head. What the bones began with is known every other time.
static bool g_bodyFollowed, g_armsToo;
void SetBody(bool follow, bool, bool arms) { g_bodyFollowed = follow; g_armsToo = arms; }
bool BodyWorks() { return true; }
uint64_t NewestBody() { return g_bodyFollowed && (g_third || g_armsToo) ? GetTickCount64() / 16 : 0; }
int CurrentBodies(Body (&out)[kKeptBodies]) {
    const uint64_t id = NewestBody();
    for (int i = 0; id && i < kKeptBodies; i++) {
        const double t = double(id - i) * .016;
        out[i] = FakeBody(float(std::sin(t)), GetTickCount64() / 4000 % 2 == 0);
        out[i].id = id - i;
        out[i].eye = {1000, 2000, 51.5f};
        const float a = float(std::fmod(t, 6.2831853)), c = std::cos(a), s = std::sin(a);
        const float place[4][4] = {{c, s, 0, 0}, {-s, c, 0, 0}, {0, 0, 1, 0}, {999.4f, 2002.5f, 50.2f, 1}};
        memcpy(out[i].place, place, sizeof(place));
        if (g_third) continue;
        const float inside[4][4] = {{1, 0, 0, 0}, {0, 1, 0, 0}, {0, 0, 1, 0}, {1000, 1999.95f, 49.95f, 1}};
        memcpy(out[i].place, inside, sizeof(inside));
        out[i].arms = true;
        out[i].handsView = 1 / std::tan(.5f);
    }
    return id ? kKeptBodies : 0;
}
void HoldAim(bool) {}
void AllowShooting(bool) {}
bool AimWorks() { return true; }
bool WallsWork() { return true; }
void WatchWalls(bool) {}
WallAhead CurrentWall() {  // for a second each: nothing, through, stopped
    const int now = int(GetTickCount64() / 1000 % 3);
    WallAhead w; w.state = now; w.damage = now == kGoesThrough ? 34.0f : 0; w.part = w.damage / 60;
    return w;
}
bool HasTarget() { return GetTickCount64() % 2000 < 1000; }
static bool g_mine, g_others;
static float g_keep;
void SetTracers(bool mine, bool others, float keep) { g_mine = mine; g_others = others; g_keep = keep; }
bool TracersWork() { return true; }
void Shots(std::vector<Shot>& out) {
    out.clear();
    // Every 4 seconds: one of the player's to the side of the wall, a falling one, one behind the wall towards the camera.
    float age = float(GetTickCount64() % 4000) / 1000;
    if (age > g_keep) return;
    if (g_mine) out.push_back({{{1000.15f, 2000.6f, 51.4f}, {1002, 2012, 51.8f}}, 2, true, age, true, {1002, 2012, 51.8f}, {{1000.8f, 2004.6f, 51.54f, 0, -1, 0}, {1001.2f, 2007.2f, 51.63f, 0.6f, -0.8f, 0}}});
    if (g_mine) out.push_back({{{1000.15f, 2000.6f, 51.4f}, {999, 2008, 52.6f}, {998, 2016, 52.4f}, {997, 2024, 51}}, 4, true, age, false, {}});
    if (g_others) out.push_back({{{1001.5f, 2020, 51.5f}, {998, 1998, 51}}, 2, false, age, false, {}});
}
static bool g_predict, g_throws, g_othersThrows;
void SetThrows(bool predict, bool mine, bool others, float) { g_predict = predict; g_throws = mine; g_othersThrows = others; }
bool ThrowsWork() { return true; }
static void Curve(float x, float y, float side, float ahead, float up, int count, float (*out)[3]) {
    for (int i = 0; i < count; i++) {
        float t = i * 0.05f;
        out[i][0] = x + side * t; out[i][1] = y + ahead * t; out[i][2] = 51.4f + up * t - 4.9f * t * t;
    }
}
// The gun of dx11_app, which is held in two ways in turn.
volatile LONG g_grip;
void SetGrip(bool wanted) { g_grip = wanted; }
bool CurrentGrip(Grip& out) {
    out = {};
    if (!g_grip) return false;
    bool other = GetTickCount64() / 3000 % 2;
    const float a = other ? .5f : 0, c = std::cos(a), s = std::sin(a);
    const float from[3] = {-(.15f - (other ? .1f : 0)), -.85f, 51.5f - 51.33f - (other ? .08f : 0)};  // right, ahead, up
    const float rows[5][4] = {{1000, 2000, 51.5f, 1}, {0, 1, 0, 0}, {c, 0, s, c * from[0] + s * from[1]}, {0, 1, 0, from[2]}, {-s, 0, c, -s * from[0] + c * from[1]}};
    memcpy(out.rows[0], rows, sizeof(rows));
    return true;
}
bool PredictThrow(ThrowPath& out) {
    if (!g_predict) return false;
    out = {std::vector<float>(28 * 3), true, GetTickCount64() % 4000 > 2000, {0, 0, 1}};
    Curve(1000.3f, 2000.6f, -0.4f, 5.5f, 5.6f, 28, reinterpret_cast<float (*)[3]>(out.points.data()));
    return true;
}
void Throws(std::vector<Shot>& out) {
    out.clear();
    Shot s = {};
    s.count = 30;
    s.points.resize(30);
    Curve(1000.3f, 2000.6f, 1.0f, 7, 6, 30, reinterpret_cast<float (*)[3]>(s.points.data()));
    s.mine = true;
    if (g_throws) out.push_back(s);
    Curve(996, 2016, 3, -7, 6, 30, reinterpret_cast<float (*)[3]>(s.points.data()));
    s.mine = false;
    if (g_othersThrows) out.push_back(s);
}
Place PlaceOf(const Person&) { return {}; }
bool Inside(const Person&, const float (&)[3], float) { return false; }
bool PlayerPosition(float (&)[3]) { return false; }
State Status() { return g_wanted || g_mine || g_others || g_predict || g_throws || g_othersThrows ? State::kRunning : State::kOff; }

void Snapshot(std::vector<Person>& out) {
    // Side, up; facing the camera with the arms a little out.
    static const float kPose[kJoints][2] = {
        {0, 1.0f}, {0, 1.1f}, {0, 1.25f}, {0, 1.4f}, {0, 1.55f}, {0, 1.65f},
        {.08f, 1.45f}, {.2f, 1.42f}, {.4f, 1.2f}, {.55f, 1.0f}, {-.08f, 1.45f}, {-.2f, 1.42f}, {-.4f, 1.2f}, {-.55f, 1.0f},
        {.1f, .95f}, {.13f, .5f}, {.15f, .1f}, {-.1f, .95f}, {-.13f, .5f}, {-.15f, .1f}};
    out.clear();
    for (int i = 0; i < (g_third ? 5 : 4); i++) {
        Person p = {};
        p.id = i + 1;
        p.self = i == 4;
        // Right, ahead. The fourth is behind the camera, the last is the player.
        const float at[5][2] = {{-2, 6}, {0, 8}, {2.5f, 10}, {0, -5}, {-0.6f, 2.5f}};
        p.position[0] = 1000 + at[i][0];
        p.position[1] = 2000 + at[i][1];
        p.position[2] = 50;
        for (int j = 0; j < kJoints; j++) {
            p.joints[j][0] = p.position[0] + kPose[j][0];
            p.joints[j][1] = p.position[1];
            p.joints[j][2] = p.position[2] + kPose[j][1];
            p.joints[j][3] = 1;
        }
        p.skeleton = true;
        p.maxHealth = 200;
        p.health = i == 0 ? 200.0f : i == 1 ? 100.0f : 40.0f;
        p.relation = i == 2 ? kNeutral : kHostile;
        p.distance = at[i][1];
        strcpy(p.weapon, i == 0 ? "AR-C" : i == 1 ? "Schrotflinte M\xc3\xbcller" : "");
        out.push_back(p);
    }
    // The animal is a row of balls and the vehicle a box, the same as in dx11_app.
    Person a = {};
    a.id = 5; a.kind = kAnimal; a.relation = kFriendly; a.skeleton = true; a.distance = 7;
    a.position[0] = 1001.3f; a.position[1] = 2007; a.position[2] = 50;
    for (int j = 0; j < 6; j++) {
        const float at[4] = {1001 + .15f * j, 2007, 50.6f, 1};
        memcpy(a.joints[j], at, sizeof(at));
    }
    out.push_back(a);
    Person v = {};
    v.id = 6; v.kind = kVehicle; v.relation = kUnknown; v.skeleton = true; v.distance = 14; v.health = 60; v.maxHealth = 100;
    v.position[0] = 996; v.position[1] = 2014; v.position[2] = 50;
    for (int j = 0; j < 8; j++) {
        const float at[4] = {j & 1 ? 998.0f : 994.0f, j & 2 ? 2015.0f : 2013.0f, j & 4 ? 51.6f : 50.0f, 1};
        memcpy(v.joints[j], at, sizeof(at));
    }
    out.push_back(v);
}

}  // namespace entities

// The spawner only remembers names here.
namespace entities {
static std::vector<std::string> g_fakeSpawned;
static std::string g_fakeNext;
void SetPlace(const SpawnPlace&) {}
void SetNextSpawn(uint64_t, const char* name, bool) { g_fakeNext = name; }
void SpawnNext() { if (!g_fakeNext.empty()) g_fakeSpawned.push_back(g_fakeNext); }
void TakeSpawned(Take which) { if (which == kTakeAll) g_fakeSpawned.clear(); else if (!g_fakeSpawned.empty()) g_fakeSpawned.pop_back(); }
std::vector<std::string> SpawnedNames() { return g_fakeSpawned; }
const char* SpawnNote() { return g_fakeSpawned.empty() ? "" : "Done."; }
}  // namespace entities

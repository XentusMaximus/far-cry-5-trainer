#pragma once
#include <algorithm>
#include <cmath>
#include <functional>

#include "game/internal.h"
#include "aim.h"
#include "body.h"
#include "classics.h"
#include "flight.h"
#include "grip.h"
#include "hud.h"
#include "moves.h"
#include "projectiles.h"
#include "spin.h"
#include "steady.h"
#include "throws.h"
#include "tracers.h"
#include "view.h"
#include "weapons.h"

// What the cheats share with each other. Everybody else uses the header of each one.
namespace entities {

// ---------------------------------------------------------------- view.cpp

using RenderCameraFn = Object* (*)(Object* camera);
using HeldWeaponFn = Object* (*)(Object** handle, int hand);

extern RenderCameraFn g_renderCamera;
extern ClassFn g_animationClass;
extern HeldWeaponFn g_heldWeapon;
extern volatile LONG g_watchSights, g_sightsWork;
extern volatile LONG g_viewWorks;

View CurrentView();

struct Hits { Object* first; uint32_t space, count; };
using PawnOfFn = Object* (*)(Object* camera);
using CastRayFn = void (*)(Object* world, const Vector* from, const Vector* along, Hits* hits, void* filter, Object* ignored, int kind);
using MakeFilterFn = void* (*)(void* filter, uint32_t what, int unused);
using DropFn = void (*)(void* object);
using PhysicsOfFn = Object* (*)(Object* pawn, int unused);

extern PawnOfFn g_pawnOf;
extern CastRayFn g_castRay;
extern MakeFilterFn g_makeFilter;
extern DropFn g_dropFilter, g_dropHits;
extern PhysicsOfFn g_physicsOf;
extern ClassOfFn g_bodiesOf;
extern volatile LONG g_thirdWorks;

struct Behind { Object* render; Vector eye; };
extern Behind g_behind;  // where the camera was moved to

// Where the player looks from, for the start of the tracers.
struct Eye { Vector at, forward, up, right; float hands; ULONGLONG time; };  // hands: how much larger the weapon is drawn than the world

extern Eye g_eye;  // guarded by g_lock
float DrawnFov(Object* render);  // of the world, across the picture, in radians

Object* ShiftsOf(Object* pawn);
uint32_t CountOf(Object* list);
Object* HeldWeapon(Object* pawn);
void InstallView();

// ---------------------------------------------------------------- clock.cpp, aura.cpp, vehicle.cpp, burning.cpp

extern volatile LONG g_clockMode, g_auraOn, g_tough, g_burnOn;

void FollowClock();                      // these four in the update of the player
void FollowAura();
void FollowBurning();
void FollowOwnVehicle(Object* pawn);
bool VehiclePosition(float (&at)[3]);    // of the one the player sits in
bool WatchesVehicles();                  // whether ToughenVehicle has something to do, which also notes the place
void ToughenVehicle(Object* self);

// ---------------------------------------------------------------- noclip.cpp, gravity.cpp, wingsuit.cpp, travel.cpp, map.cpp, weather.cpp

extern volatile LONG g_noclip, g_softLanding, g_pullOn, g_wingsOn, g_travelOn, g_mapOn, g_storm, g_noEffects;

void FollowNoclip(Object* pawn);  // these in the update of the player, the first after all that moves them
void FollowGravity(Object* pawn, bool player);  // and of others
void FollowTravel(Object* pawn);
void FollowMap();
void FollowStorm();
bool FliesNow();
void MoveNoclip(const Vector& to);
void SoftLanding();
void InstallMapPick();   // travelling to any place on the map
bool MapIsOpen();
bool PicksOnMap();
void TravelToMapPlace(const Vector& at, bool above);         // the next landing does not hurt
float ThrowGravity();       // of thrown things
float PlayersGravity();     // how many times the usual
void InstallWings();
void InstallEffects();

// ---------------------------------------------------------------- dummy.cpp

extern volatile LONG g_dummyOn;          // there is one, or one is asked for
void FollowDummy(Object* pawn);          // in the update of the player
bool DummyComes();
bool HoldsDummy(Object* self);
bool IsDummy(uint64_t id);
bool IsDummysHandle(Object* handle);
float HurtDummy(float change, bool byPlayer);
void ShowDummyHealth(Person& p);
float GroundBelow(Object* pawn, const Vector& at);  // the height of what is below a place

// ---------------------------------------------------------------- spawner.cpp

extern volatile LONG g_spawnerOn;        // something was asked for
void FollowSpawner(Object* pawn);        // in the update of the player

// ---------------------------------------------------------------- throws.cpp

extern volatile LONG g_predictThrows, g_traceThrows, g_traceOthersThrows;

void InstallThrows();
void FollowThrows(Object* pawn);  // after each update of the player
void FollowFlyer(Object* self, uint32_t table);
extern bool g_throwsReady;
Object* ThrowStrategy(Object* pawn);  // what the player's hand holds for a throw, or nullptr
Object* EntityOf(Object* handle, uint64_t id);
Object* ParentOf(Object* entity);

// Where a throw starts, how fast, and its gravity. A melee weapon has another one after some seconds, as arrows do.
// The air takes a share of the speed: damping 0.1 is a tenth of it in each second.
struct Launch { Vector from, speed; float falls = ThrowGravity(), straight = 1e9f, later = kThrowGravity, damping = 0; };
Vector After(const Launch& l, float t);  // where it is after a time
extern Launch g_meleeLaunch;  // the last one that was predicted for a melee weapon, and when, in seconds. Only used in the update of the player
extern double g_meleeTime;
bool DampingOf(Object* handle, float& damping);  // of a thing's rigid body. False when it has none
bool LearnDamping(Object* handle, uint64_t id);  // of the melee weapon that was predicted last. False once there is nothing more to learn

// ---------------------------------------------------------------- melee.cpp

void InstallMelee();
bool MeleeLaunch(Object* pawn, Object*& held, Launch& out);  // how the melee weapon that the player aims would fly now

// ---------------------------------------------------------------- tracers.cpp

extern volatile LONG g_traceMine, g_traceOthers, g_tracersWork;

using BodyOfFn = Object* (*)(Object* world, int body);

extern BodyOfFn g_bodyOf;

struct Bullet {  // the parts of the game's own that are used
    int ray;                // which ray was asked for, or -1
    Vector at, step, way;   // where it is, how far it goes in this update, the direction it was fired in
    int index;              // within one shot, for shotguns
    uint32_t mark;
    float flown;
    Vector end;             // where this step ends, at the first thing that the ray hit
    bool hit;
    // The nearest thing with health that the ray reached.
    bool living, first;     // whether there is one, and whether nothing was in front of it
    Vector place;
    Object* health;         // where the game keeps its health, and how much that was
    float healthy;
    float energy;           // what is left of its damage
    int last;               // the body it hit before
    bool known, stops;      // whether it is known what it gets through, and whether it ends at end
};

constexpr int kMostBullets = 64;       // of one weapon that are followed at the same time

// A way that grows point by point.
struct Way {
    Shot shot;
    Vector heading;         // the direction from the last point but one, when its piece was begun
    float flown;            // meters up to the last point
};

float Length(const Vector& a, const Vector& b);
void AddPoint(Way& way, const Vector& p);
void InstallTracers();
// The same for something that flies by itself, after each update of it. aside: from there to the muzzle, for the first time.
void FollowShot(Object* self, uint64_t id, bool isNew, bool mine, const Vector& at, const Vector& aside, bool sticks);
bool Muzzle(Object* strategy, bool mine, Vector& out);
Object* RayResult(Object* world, int ray);

// ---------------------------------------------------------------- aim.cpp

extern volatile LONG g_sprintFire;  // from moves.cpp
using WishFn = void (*)(Object* pawn, int wish, float seconds);
extern WishFn g_wish;

extern volatile LONG g_aimOn, g_aimHeld, g_aimReady, g_aimWorks;  // held: the key for turning the view. ready: the functions are known

using LookOfFn = Object* (*)(Object* pawn);
using GetLookFn = Vector* (*)(Object* look, Vector* out);

using LocalLookFn = Vector* (*)(Vector* out, Object** handle, const Vector* angles);
using SetLookFn = void (*)(Object* look, const Vector* angles);

extern LookOfFn g_lookOf;
extern GetLookFn g_getLook;
extern LocalLookFn g_localLook;
extern SetLookFn g_setLook;

extern volatile LONG g_bendOn;  // from flight.cpp
inline bool AimRuns() { return g_aimOn || g_sprintFire || g_bendOn; }  // shots in a sprint are aimed here too, also without a target

void AimFailed(const char* what);
Object* InHands();           // the player's weapon, or nullptr
void NoteHands(Object* pawn);  // before Autoshoot
void Autoshoot(Object* pawn);  // after each update of the player
void AimView(Object* camera);
void AimBullets(Object* strategy, Object* weapon, Bullet* bullets, int count);
void InstallAim();

struct Flying { float speed, gravity, from, early; };  // gravity is negative, and starts after that many meters. early: the one before. speed 0: it hits at once

Aim CurrentAim();
uint64_t CurrentTarget();  // or 0
// Where somebody is now, and where to aim to hit them.
bool PointOn(uint64_t target, const Vector& from, const Vector& forward, const Aim& aim, const Flying& flying, Vector& at, Vector& lead);
bool IsWanted(const Person& p, const Aim& aim);
bool PartOf(const Person& p, int part, const Vector& from, const Vector& forward, Vector& out);

// How the player looked in the last frame, with the pawn that this was for, or nullptr when that is long ago.
// What a bullet loses at a thing, see the constants in addresses.h.
using MaterialOfFn = Object* (*)(uint8_t number);
extern MaterialOfFn g_materialOf;
extern ClassFn g_vehicleClass;
struct Sight { Vector from, forward; Object* pawn; ULONGLONG time; };

// A bullet's way through things: the damage left at the end, and behind the last thing that it gets
// through, with how many those are. all: nothing was left out.
struct BulletWay { float left = 0, behind = 0; int things = 0, passed = 0; bool all = true; };
enum Meets { kGoesOn, kEndsHere, kNotThrough };
float FollowBullet(Object* pawn, Object* weapon, const Vector& from, const Vector& to, BulletWay& way, const std::function<Meets(uint64_t)>& meets);
extern volatile LONG g_wallsWork;     // the autowall's functions are known
extern volatile LONG g_wallsWatched;  // penetration.cpp: the crosshair wants to know what is ahead
bool IsGun(Object* weapon);
void LookAtWall();

Sight CurrentSight();
void RememberFlying(Object* weapon, const Flying& flying);  // how the player's weapon shoots. Without a weapon it is the held one

// ---------------------------------------------------------------- projectiles.cpp

extern volatile LONG g_hitscan, g_hitscanWorks;

struct Hurry { bool on; Vector step, velocity; float life; };  // what a bullet had before

void HurryBullets(Object* strategy, int count, float seconds, Hurry* hurries);
void CalmBullets(Object* strategy, int count, const Hurry* hurries);
void HitscanFailed();
bool ArrivesAtOnce(Object* strategy);
bool InstallFlyers(bool steer);

using PlaceFn = void (*)(Object* entity, const Vector* place, int unused);
using TurnFn = void (*)(Object* entity, const Vector* angles);
using AnglesOfFn = void (*)(Vector* angles, const Vector* way);
using RigidOfFn = Object* (*)(Object* self);
using FaceFn = void (*)(Object* arrow);

extern PlaceFn g_place;
extern TurnFn g_turn;
extern AnglesOfFn g_anglesOf;
extern bool g_steerReady;
extern RigidOfFn g_rigidOf;
using ThingOfFn = Object* (*)(Object** handle);
extern ThingOfFn g_thingOf;  // from flight.cpp: what moves an entity, or nullptr
extern FaceFn g_faceArrow;

Vector VelocityOf(Object* rigid);
void SetVelocity(Object* rigid, const Vector& v);
Flying FlyingOf(Object* self, FlyerKind kind, Object* body, float speed);
bool HasLaunched(Object* self, FlyerKind kind);
bool Sticks(Object* self, FlyerKind kind);
bool IsFresh(Object* self, FlyerKind kind);
bool IsPlayersShot(Object* self, FlyerKind kind);
bool IsSteered(uint64_t id);

// ---------------------------------------------------------------- flight.cpp

extern volatile LONG g_bendWorks, g_bendThrowsWork;

// The way of one projectile that is changed.
struct Course {
    Vector v;              // its velocity without the pattern
    Vector right, up, at;
    Flying flying;
    float along;           // meters
    float seed;
    uint64_t prey;         // who a homing one goes to
    int bounces;           // left
    bool over, others, plain;  // plain: it only got another start
    Vector set, game;      // the velocity it was given last, and what the game had made of a rocket's
    float usual;           // the gravity once it has hit something
    double seen;
};
struct FlyerBend { bool on, isNew; Course course; Object *rigid, *entity; uint64_t id; float passed, age; };
struct BulletHold {
    struct Hit { uint64_t key; float energy; Vector place, normal; Object *result, *list; uint32_t known; bool living; };
    bool on;
    float cost, part;
    int count;
    Hit hits[kMostBullets];
};

bool GoesThroughAll();  // whether the player's bullets are set to go through everything
Flying OfBullet(Object* strategy, const Flying& usual);  // how the player's shot flies with the changes
Flying OfFlyer(FlyerKind kind, const Flying& usual);
void BendBullets(Object* strategy, float seconds, bool mine);    // before phase 1
void HoldBullets(Object* strategy, BulletHold& hold);            // before and after phase 2
void ReleaseBullets(Object* strategy, const BulletHold& hold);
void BendFailed(const char* what);
void BendFlyer(Object* self, FlyerKind kind, FlyerBend& f);      // before and after its own update
void BentFlyer(Object* self, FlyerKind kind, FlyerBend& f, float seconds);
bool PlanThrow(uint64_t id, const Vector& from, const Vector& velocity, Course& c);  // for the prediction. false: as usual
Vector Planned(Course& c, const Vector& at, float seconds);
bool IsGuided(bool Ballistics::*what);  // then the aimbot leaves them to the player
void LookFar(Object* pawn, const Vector& from, const Vector& forward);  // in each frame, for what follows the view
void NoticeThrow(Object* self);  // after the update of an arrow: a thrown melee weapon is one too, with a body like that of a grenade
void BendThrows(Object* pawn);  // after each update of the player
void InstallFlight();

// ---------------------------------------------------------------- bob.cpp

extern volatile LONG g_noBob, g_noSway;
extern volatile LONG g_bobReady, g_bobWorks;

// The game's numbers that were changed for one update of the camera.
struct BobChanges {
    struct { Object* at; float before[3]; } added = {}, height = {};
    void Add(decltype(added)& c, Object* at, const Steady::Vec& v, int count) {
        memcpy(c.before, at, 4 * count);
        const float add[3] = {v.x, v.y, v.z};
        float now[3];
        for (int i = 0; i < count; i++) now[i] = c.before[i] + add[i];
        memcpy(at, now, 4 * count);
        c.at = at;
    }
    void PutBack() {
        if (added.at) memcpy(added.at, added.before, 12);
        if (height.at) memcpy(height.at, height.before, 4);
    }
};

void HoldCameraStill(Object* camera, float seconds, BobChanges& changes);
void WatchSway(Object* camera);  // for the log: what still moves the camera of a player who stands still
void InstallBob();

// Whether the player has stood and looked at the same place for a moment.
struct Rest {
    Vector place, look;
    float stood = 0, looked = 0;
    void Next(const Vector& p, const Vector& l, float seconds) {
        Vector a = p - place, b = l - look;
        stood += seconds; looked += seconds;
        if (!(Dot(a, a) < 0.04f * 0.04f)) { place = p; stood = 0; }
        if (!(Dot(b, b) < 0.01f * 0.01f)) { look = l; looked = 0; }
    }
    bool Stands() const { return stood > 0.4f; }
    bool Looks() const { return looked > 0.3f; }
};

// ---------------------------------------------------------------- hands.cpp

extern volatile LONG g_stillHands;
extern volatile float g_eyeHeight;  // of the player's camera above the ground
Vector Around(const float* q, const Vector& v);  // v turned by a quaternion
void StillTheHands(Object* pawn, float seconds);  // after the game has worked out how the player holds the weapon
void InstallHands();

// ---------------------------------------------------------------- spin.cpp

// The player's body as it is drawn while it spins, see SpinBody.
extern volatile LONG g_spinOn;
extern volatile LONG g_spinReady, g_spinWorks;

struct Turned {
    Object *entity, *body, *weapon;  // the player, and the graphics that are turned with them
    float turn[3][3], height;       // height: of the point it turns around, above the feet
    float pitch;                    // of the back and head, in radians, up above 0
    ULONGLONG time;
};

using AddShiftFn = void (*)(Object* component, const void* entry);
extern AddShiftFn g_addShift;
// An entry of the list of the animation that turns and shifts bones.
struct alignas(16) BoneTurn {
    float turn[4], shift[4];
    int handle;
    int16_t bone;
    uint8_t inBody, unused[9];
};

static_assert(sizeof(BoneTurn) == kShiftSize, "as in the game");
using RigOfFn = Object* (*)(Object* component);
using RigBoneFn = int16_t (*)(Object* rig, uint32_t name);
extern RigOfFn g_rigOf;
extern RigBoneFn g_rigBone;

bool IsTurned(Turned& out);
void TurnBy(const float (&turn)[3][3], float* v);
void TurnAround(const Turned& t, const float* feet, float* point);

// Attached things stay turned until the player's next pose, as the game sends them again when their own pose
// is done. What they had before is kept here.
struct Left { Object* graphic; float before[4][4], drawn[4][4]; uint8_t flags; };

bool IsLeft(Object* graphic, Left& out);
void PutBackLeft();
void SpinBody(Object* camera, const View& view);
void BendWhenTurned(Object* pawn);
void InstallSpin();

// ---------------------------------------------------------------- body.cpp

extern volatile LONG g_followBody, g_bodyWorks;
void FollowBody(Object* camera, const View& view);  // after SpinBody
void InstallBody();                                 // after InstallSpin

// ---------------------------------------------------------------- grip.cpp

extern volatile LONG g_gripOn, g_gripWorks;
void FollowGrip(Object* camera);  // after the camera of each frame

// ---------------------------------------------------------------- blur.cpp

extern volatile LONG g_blurOff, g_blurWorks;
void FollowBlur();  // after the camera of each frame

// ---------------------------------------------------------------- hud.cpp

extern volatile LONG g_hideHud, g_colorHud;

using ReticleUpdateFn = void (*)(Object* logic, float seconds);
extern ReticleUpdateFn g_reticleUpdate;  // the game's own, once ours is in its place

void InstallHudColors();
void TintLayout(Object* layout);  // before it is drawn
bool HookLayouts();
void InstallHud();  // after InstallReticle
void FollowHud(Object* logic);

// ---------------------------------------------------------------- reticle.cpp

extern volatile LONG g_followReticle, g_hideReticle;
void KeepReticle(float right, float down, float further, bool sure);  // sure: from the crosshair itself
void InstallReticle();

// ---------------------------------------------------------------- damage.cpp

extern volatile LONG g_oneHit, g_watchHits;
void InstallDamage();

// ---------------------------------------------------------------- kills.cpp

extern volatile LONG g_killsOn;
void NoteHurt(uint64_t id, Object* handle, float left);
void NoteDead(uint64_t id, const Vector* at);
void FollowKills(Object* pawn);  // in the update of the player

// ---------------------------------------------------------------- weapons.cpp

extern volatile LONG g_god, g_ammo, g_noSpread, g_noRecoil, g_noHeat, g_throwables, g_weaponsWork;
extern volatile LONG g_fireSpeed;  // in percent
extern volatile LONG g_lastShot;   // when the player last fired, from GetTickCount

void UpdateGodMode();
void KeepFast(Object* pawn);
void InstallWeapons();

using FindItemFn = Object* (*)(Object* inventory, uint64_t item);
extern FindItemFn g_findItem;

// ---------------------------------------------------------------- classics.cpp

extern volatile LONG g_jam, g_addTime, g_anyClassic;

bool Jammed(Object* handle);  // whether somebody's weapon should not fire
bool StaysInBag(Object* inventory, uint64_t item, int reason);
void UpdateClassics(Object* pawn);
void PollClassics();
void InstallClassics();

// ---------------------------------------------------------------- moves.cpp

extern volatile LONG g_anyMove;

using PartOfPawnFn = Object* (*)(Object* pawn);
using MotionOfFn = Object* (*)(Object* pawn, int unused);
extern PartOfPawnFn g_inputOf;
extern MotionOfFn g_motionOf;
bool IsInAir(Object* pawn);
bool JumpHeld();

void UpdateMoves(Object* pawn);  // after each update of the player
void InstallMoves();

}  // namespace entities

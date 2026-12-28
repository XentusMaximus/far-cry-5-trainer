// Bats, shovels and pipes that are thrown. The game shoots them like arrows from a weapon, so where they start and how
// fast is worked out here with the same functions that it asks when it lets one go, only without their spread.
#include "internal.h"

#include <cmath>
#include <map>

namespace entities {

using ArrowOfFn = Object* (*)(Object** handle);
using CurveFn = float (*)(Object* curve, float x);
using SkeletonOfFn = Object* (*)(Object* components, Object* places);
using JointFn = void (*)(Object* skeleton, int joint, float* matrix);
using PlayerLookFn = void (*)(Object* strategy, Object* pawn, Vector* eye, Vector* look);
using ShiftShotFn = void (*)(Object* strategy, Object* pawn, Vector* from, Vector* along, float* power, float* range);
using MeetLookFn = void (*)(Object* strategy, Object* pawn, Vector* from, Vector* along, Vector* eye, Vector* look);

ArrowOfFn g_arrowOf;
CurveFn g_curve;
SkeletonOfFn g_skeletonOf;
JointFn g_joint;
PlayerLookFn g_playerLook;
ShiftShotFn g_shiftShot;
MeetLookFn g_meetLook;
bool g_meleeReady;

// The damping of weapons whose body is only made when they fly, by the values of their kind. Only used in the update of the player.
std::map<Object*, float> g_learned;
Object* g_meleeKind;  // the values of the one that was predicted last

bool DampingOf(Object* handle, float& damping) {
    Object* same = handle;
    Object* thing = g_thingOf ? g_thingOf(&same) : nullptr;
    if (!thing || At<uint8_t*>(thing, 0) != g_game.base + kRigidPush.table) return false;
    Object* body = At<Object*>(thing, kThingBody);
    if (!body) return false;
    uint8_t* gives = At<uint8_t*>(At<Object*>(body, 0), kBodySpeedIndex * 8);
    int place = gives == g_game.base + kBodySpeed ? kBodyState : gives == g_game.base + kBodySpeedOther ? kBodyStateOther : 0;
    Object* state = place ? At<Object*>(body, place) : nullptr;
    if (!state || At<uint8_t*>(state, 0) != g_game.base + kStateTable) return false;
    Object* havok = At<Object*>(state, kStateHavok);
    if (!havok || At<uint8_t*>(havok, 0) != g_game.base + kHavokBodyTable) return false;
    uint32_t bits = uint32_t(At<uint16_t>(havok, kHavokDamping)) << 16;
    float value;
    memcpy(&value, &bits, sizeof(value));
    if (!(value >= 0 && value < 20)) return false;
    damping = value;
    return true;
}

bool LearnDamping(Object* handle, uint64_t id) {
    Object* entity = EntityOf(handle, id);
    if (!g_meleeKind || !entity) return false;
    float damping = 0;
    if (ParentOf(entity) || !DampingOf(handle, damping)) return true;  // not yet
    if (g_learned.size() > 200) g_learned.clear();
    auto known = g_learned.find(g_meleeKind);
    static volatile LONG lines;
    if ((known == g_learned.end() || known->second != damping) && InterlockedIncrement(&lines) <= 20) Log("Throws: a melee weapon in the air has a damping of %.3f", damping);
    g_learned[g_meleeKind] = damping;
    return false;
}

// The melee weapon that the player is about to throw, as the arrow that the game makes of it, or nullptr.
Object* MeleeInHand(Object* weapon) {
    Object* strategy = weapon && At<float>(weapon, kAimed) > 0 ? At<Object*>(weapon, kWeaponStrategy) : nullptr;
    if (!strategy || At<uint8_t*>(strategy, 0) != g_game.base + kShootsThings) return nullptr;
    Object* handle = At<Object*>(strategy, kLoadedThing);
    if (!handle || handle == g_game.base + kNoHandle || !At<Object*>(handle, 0x10)) return nullptr;
    Object* arrow = g_arrowOf(&handle);
    return arrow && At<Object*>(arrow, kArrowValues) && !g_rigidOf(arrow) ? arrow : nullptr;  // real arrows and rockets have another body
}

bool MeleeLaunch(Object* pawn, Object*& held, Launch& out) {
    Object* weapon = g_meleeReady && g_heldWeapon ? HeldWeapon(pawn) : nullptr;
    Object* arrow = MeleeInHand(weapon);
    if (!arrow) return false;
    Object *strategy = At<Object*>(weapon, kWeaponStrategy), *values = At<Object*>(strategy, kShootsValues), *flight = At<Object*>(arrow, kArrowValues);
    Object* entity = At<Object*>(At<Object*>(weapon, 8), 0x10);
    Object* components = entity ? At<Object*>(entity, 0xC8) : nullptr;
    Object* skeleton = components ? g_skeletonOf(components, entity + 0xA8) : nullptr;
    if (!values || !skeleton) return false;
    alignas(16) float joint[16] = {};
    g_joint(skeleton, At<int>(strategy, kShootsJoint), joint);
    Vector from = {joint[12], joint[13], joint[14]}, eye = {}, look = {};
    g_playerLook(strategy, pawn, &eye, &look);
    Vector along = look;
    float power = 1, range = 0;
    g_shiftShot(strategy, pawn, &from, &along, &power, &range);
    g_meetLook(strategy, pawn, &from, &along, &eye, &look);
    along = Unit(along);

    float speed = At<float>(flight, kLaunchSpeed) * g_curve(flight + kLaunchCurve, At<float>(arrow, kArrowDrawn)) * (range ? power : At<float>(arrow, kArrowPower));
    // A part of the player's own movement is added, with a share for each direction.
    Object* self = At<Object*>(pawn, 8);
    Object* moves = g_thingOf ? g_thingOf(&self) : nullptr;
    Vector walk = moves ? VelocityOf(moves) : Vector{};
    Vector right = Unit({along.y, -along.x, 0}), up = Cross(right, along);
    Vector kept = right * (Dot(walk, right) * At<float>(values, kKeepsRight)) + along * (Dot(walk, along) * At<float>(values, kKeepsAhead)) +
                  up * (Dot(walk, up) * At<float>(values, kKeepsUp));
    // At first it flies almost straight. After a distance or a time it falls.
    auto gravity = [&](int place, float usual) {
        float falls = -(At<float>(flight, place) + At<float>(arrow, kArrowAddedGravity));
        return falls >= 0 && falls < 100 ? falls : usual;
    };
    held = At<Object*>(strategy, kLoadedThing);
    float damping = 0;
    bool inHand = DampingOf(held, damping);
    auto known = g_learned.find(flight);
    if (known != g_learned.end()) damping = known->second;  // seen in the air
    g_meleeKind = flight;
    out = {from, along * speed + kept, gravity(kLaunchFalls, 0), 0, gravity(kArrowFalls, kThrowGravity), damping};
    bool byDistance = At<uint8_t>(flight, kArrowByDistance) != 0;
    float straight = byDistance ? At<float>(arrow, kArrowStraight) : At<float>(flight, kArrowTime) * At<float>(arrow, kArrowDrawn);
    if (byDistance) {
        Launch first = {from, out.speed, out.falls, 1e9f, 0, damping};
        while (out.straight < 10 && Length(After(first, out.straight), from) < straight) out.straight += 0.005f;
    } else if (straight > 0) out.straight = straight;
    static volatile LONG logged;
    if (!InterlockedExchange(&logged, 1))
        Log("Throws: a melee weapon would fly with %.1f m/s, falling with %.1f, and with %.1f after %.2f s (%s %.2f), from %.2f m beside the eye, the player's %.1f m/s add %.1f, damping %.3f%s", speed, out.falls,
            out.later, out.straight, byDistance ? "distance" : "time", straight, Length(from, eye), Length(walk, {}), Length(kept, {}), damping, inHand ? "" : ", not known in the hand");
    return true;
}

void InstallMelee() {
    g_meleeReady = Resolve(kArrowOf, g_arrowOf) && Resolve(kCurve, g_curve) && Resolve(kSkeletonOf, g_skeletonOf) && Resolve(kJoint, g_joint) &&
                   Resolve(kPlayerLook, g_playerLook) && Resolve(kShiftShot, g_shiftShot) && Resolve(kMeetLook, g_meetLook) && Resolve(kRigidOf, g_rigidOf);
    if (!g_meleeReady) Log("Throws: the game's code for thrown melee weapons is not what was expected, so they have no prediction");
}

}  // namespace entities

// The player's own body: where its bones are, for a model of the person, and hiding what the game draws.
#include "internal.h"

#include <algorithm>
#include <cmath>
#include <vector>

namespace entities {

volatile LONG g_followBody, g_bodyWorks;  // follow: 1 on, 2 once more to put everything back
volatile LONG g_bodyFailed;

namespace {

using BonePlaceFn = Object* (*)(Object* pose, int bone);
using ShowModelFn = void (*)(Object* drawn, bool shown);

BonePlaceFn g_bonePlace;
ShowModelFn g_showModel;
volatile LONG g_hideWanted, g_armsWanted;
Body g_bodies[kKeptBodies];  // guarded by g_bodyLock
int g_keptBodies;
ULONGLONG g_bodyTime;
SRWLOCK g_bodyLock = SRWLOCK_INIT;

uint32_t NameOf(const char* text) {
    uint32_t crc = ~0u;
    for (; *text; text++) {
        crc ^= uint8_t(*text);
        for (int i = 0; i < 8; i++) crc = crc >> 1 ^ (crc & 1 ? 0xEDB88320u : 0);
    }
    return ~crc;
}

// The names that a bone may have in the game, as it stores them.
const std::vector<uint32_t> (&Names())[model::kBones] {
    static std::vector<uint32_t> names[model::kBones];
    if (!names[0].empty()) return names;
    static const char* const back[] = {"Hips", "Spine", "Spine1", "Spine2", "Neck", "Head"};
    static const char* const limbs[] = {"Shoulder", "Arm", "ForeArm", "Hand", "UpLeg", "Leg", "Foot"};
    static const char* const toes[] = {"ToeBase", "Toe", "Toes", "ToesBase", "FootMiddle1", "FootIndex1", "Toe0", "Ball"};
    static const char* const fingers[] = {"Thumb", "Index", "Middle", "Ring", "Pinky"};
    for (int side = 0; side < 2; side++) {
        const std::string front = side ? "Right" : "Left";
        const int at = model::kLeft + side * model::kSide;
        for (int i = 0; i < 7; i++) names[at + i].push_back(NameOf((front + limbs[i]).c_str()));
        for (const char* toe : toes) names[at + 7].push_back(NameOf((front + toe).c_str()));
        for (int f = 0; f < 5; f++)
            for (int i = 0; i < 3; i++)
                for (const char* middle : {"Hand", "InHand", "", "Finger", "Hand_"})
                    for (const char* number : {"", "0", "_", "_0"})
                        names[model::kLeftFingers + side * 15 + f * 3 + i].push_back(NameOf((front + middle + fingers[f] + number + char('1' + i)).c_str()));
    }
    for (int i = 5; i >= 0; i--) names[i].push_back(NameOf(back[i]));
    return names;
}

Vector operator%(const Turn& q, const Vector& v) {  // turns v
    const Vector a = {q.x, q.y, q.z}, t = Cross(a, v) * 2;
    return v + t * q.w + Cross(a, t);
}
Turn operator*(const Turn& a, const Turn& b) {
    return {a.w * b.x + a.x * b.w + a.y * b.z - a.z * b.y, a.w * b.y - a.x * b.z + a.y * b.w + a.z * b.x,
            a.w * b.z + a.x * b.y - a.y * b.x + a.z * b.w, a.w * b.w - a.x * b.x - a.y * b.y - a.z * b.z};
}
bool IsTurn(const Turn& q) { const float l = q.x * q.x + q.y * q.y + q.z * q.z + q.w * q.w; return l > 0.98f && l < 1.02f; }
bool IsNear(const Vector& v) { return Dot(v, v) < 100; }  // false for numbers that are none

// ---------------------------------------------------------------- the pose that the bones began with

// It is not known for sure where the game keeps that pose, so everything that may be one is compared with the body:
// between two bones that hang on each other, the way from the first to the second never changes as seen from the first.
bool Fits(const Body& body, Body::Rest& rest) {
    auto away = [&](const Vector& v) { return std::sqrt(Dot(v, v)); };
    for (int side = 0; side < 2; side++)
        for (int i : {1, 2, 4, 5}) {
            const int a = model::kLeft + side * model::kSide + i, b = a + 1;
            const Body::Bone &ra = rest.bones[a], &rb = rest.bones[b], &na = body.bones[a], &nb = body.bones[b];
            if (body.arms && i > 2 && !nb.known) continue;
            if (!ra.known || !rb.known || !na.known || !nb.known) return false;
            auto seen = [](const Body::Bone& from, const Body::Bone& to) { return Turn{-from.turn.x, -from.turn.y, -from.turn.z, from.turn.w} % (to.at - from.at); };
            const Vector before = seen(ra, rb), now = seen(na, nb);
            if (!(away(now) > 0.05f && away(before - now) < 0.12f * away(now))) return false;
        }
    if (!rest.bones[model::kLeftFoot].known || !rest.bones[model::kRightUpLeg].known || !rest.bones[model::kHead].known) return false;
    // Turn it upright and to the front, in case it is kept in another space than the body.
    const Vector feet = (rest.bones[model::kLeftFoot].at + rest.bones[model::kRightFoot].at) * 0.5f;
    const Vector up = Unit(rest.bones[model::kHead].at - feet);
    Vector right = rest.bones[model::kRightUpLeg].at - rest.bones[model::kLeftUpLeg].at;
    right = Unit(right - up * Dot(right, up));
    if (!(Dot(up, up) > 0.5f && Dot(right, right) > 0.5f)) return false;
    if (up.z > 0.95f && right.x > 0.95f) return true;
    const Vector ahead = Cross(up, right);
    // The rows of the matrix are right, ahead and up. As a quaternion:
    const float m[3][3] = {{right.x, right.y, right.z}, {ahead.x, ahead.y, ahead.z}, {up.x, up.y, up.z}};
    Turn t;
    const float sum = m[0][0] + m[1][1] + m[2][2];
    if (sum > 0) {
        const float s = std::sqrt(sum + 1) * 2;
        t = {(m[2][1] - m[1][2]) / s, (m[0][2] - m[2][0]) / s, (m[1][0] - m[0][1]) / s, s / 4};
    } else {
        const int i = m[0][0] > m[1][1] && m[0][0] > m[2][2] ? 0 : m[1][1] > m[2][2] ? 1 : 2, j = (i + 1) % 3, k = (i + 2) % 3;
        const float s = std::sqrt(1 + m[i][i] - m[j][j] - m[k][k]) * 2;
        float v[4];
        v[i] = s / 4; v[j] = (m[j][i] + m[i][j]) / s; v[k] = (m[k][i] + m[i][k]) / s; v[3] = (m[k][j] - m[j][k]) / s;
        t = {v[0], v[1], v[2], v[3]};
    }
    for (Body::Bone& b : rest.bones) { b.at = t % (b.at - feet); b.turn = t * b.turn; }
    return true;
}

struct List { Object* bones; int count, parent; const char* name; };

// The bones of a list in the space of its body. chained: each one is kept relative to its parent.
bool ReadRest(const List& list, bool chained, const int (&index)[model::kBones], Body::Rest& out) {
    out = {};
    for (int b = 0; b < model::kBones; b++) {
        if (index[b] < 0 || index[b] >= list.count) continue;
        Body::Bone& bone = out.bones[b];
        int at = index[b];
        for (int depth = 0; at >= 0 && at < list.count && depth < 64; depth++) {
            const Object* entry = list.bones + at * kBoneSize;
            const Turn turn = At<Turn>(entry, 0);
            const Vector place = At<Vector>(entry, 0x10);
            if (!IsTurn(turn) || !IsNear(place)) return false;
            if (!depth) bone = {true, turn, place};
            else { bone.turn = turn * bone.turn; bone.at = turn % bone.at + place; }
            if (!chained) break;
            at = At<int16_t>(entry, list.parent);
        }
    }
    return true;
}

Body::Rest g_rest;
Object* g_restOf;  // the skeleton that it belongs to

void FindRest(Object* component, Object* skeleton, uint32_t count, const int (&index)[model::kBones], const Body& body) {
    static int tries;
    static Object* tried;
    if (tried != skeleton) { tried = skeleton; tries = 0; g_rest = {}; }
    if (g_rest.known || tries >= 600) return;  // a pose in the middle of a change may not fit
    tries++;
    Object* rig = component ? g_rigOf(component) : nullptr;
    int inRig[model::kBones];
    std::fill(std::begin(inRig), std::end(inRig), -1);
    List lists[2] = {{nullptr, 0, kRigParent, "rig"}, {At<Object*>(skeleton, kPoseBones), int(count), kPoseParent, "skeleton"}};
    if (rig) {
        lists[0].bones = At<Object*>(rig, 0);
        lists[0].count = int(At<uint32_t>(rig, 0xC) & 0x7fffffff);
        for (int b = 0; b < model::kBones; b++)
            for (uint32_t name : Names()[b]) if (inRig[b] < 0) inRig[b] = g_rigBone(rig, name);
    }
    for (int i = 0; i < 4; i++) {
        const List& list = lists[i / 2];
        Body::Rest rest;
        if (!list.bones || list.count < 10 || list.count > 2048 || !ReadRest(list, i % 2 == 0, i < 2 ? inRig : index, rest) || !Fits(body, rest)) continue;
        rest.known = true;
        g_rest = rest;
        Log("Model: the usual pose of the game's body comes from its %s, %s, after %d tries", list.name, i % 2 ? "in the body" : "bone by bone", tries);
        return;
    }
    if (tries != 600 || !rig || lists[0].count > 2048) return;
    Log("Model: the usual pose of the game's body was not found, so the model only follows the places of the bones");
    for (int i = 0; i < 3 && i < lists[0].count; i++) {
        const float* f = reinterpret_cast<const float*>(lists[0].bones + (i + 1) * kBoneSize);
        Log("Model: bone %d is %.3f %.3f %.3f %.3f, %.3f %.3f %.3f %.3f", i + 1, f[0], f[1], f[2], f[3], f[4], f[5], f[6], f[7]);
    }
}

// Which bones there are, so that names that are not known yet can be found out later.
void TellBones(Object* component, const int (&index)[model::kBones], uint32_t count) {
    static volatile LONG told;
    if (InterlockedExchange(&told, 1)) return;
    int fingers = 0;
    for (int b = model::kLeftFingers; b < model::kBones; b++) fingers += index[b] >= 0;
    Log("Model: the game's body has %u bones, %d of the fingers and %d toes are known", count, fingers, (index[model::kLeftToe] >= 0) + (index[model::kRightToe] >= 0));
    Object* rig = component ? g_rigOf(component) : nullptr;
    if (!rig || fingers == 30) return;
    const int bones = std::min(int(At<uint32_t>(rig, 0xC) & 0x7fffffff), 240);
    char line[200];
    int used = 0;
    for (int i = 0; i < bones; i++) {
        const Object* entry = At<Object*>(rig, 0) + i * kBoneSize;
        used += snprintf(line + used, sizeof(line) - size_t(used), " %d:%08x<%d", i, At<uint32_t>(entry, kRigName), At<int16_t>(entry, kRigParent));
        if (used > 160 || i == bones - 1) { Log("Model: bones%s", line); used = 0; }
    }
}

// ---------------------------------------------------------------- each frame

struct Hidden { Object* graphic; bool any; };
Hidden g_hidden;  // only used by the thread of the camera

// Shows or hides all models of the body, the way that the game does it. Shown means as the game wants it.
void Show(Object* graphic, bool shown) {
    Object* models = At<Object*>(graphic, kModels);
    const uint32_t count = At<uint32_t>(graphic, kModels + 0xC) & 0x7fffffff;
    for (uint32_t i = 0; models && i < count && i < 256; i++) {
        Object* one = At<Object*>(models, i * 8);
        Object* drawn = one ? At<Object*>(one, kModelDrawn) : nullptr;
        if (!drawn) continue;
        const uint8_t flags = At<uint8_t>(one, kModelFlags);
        g_showModel(drawn, shown && (flags & 1) && !(flags & 8));
    }
}

// Whether the game wants to show anything of it. It leaves out the arms behind some scopes, for example.
bool Shows(Object* graphic) {
    Object* models = At<Object*>(graphic, kModels);
    const uint32_t count = At<uint32_t>(graphic, kModels + 0xC) & 0x7fffffff;
    for (uint32_t i = 0; models && i < count && i < 256; i++) {
        Object* one = At<Object*>(models, i * 8);
        if (one && At<Object*>(one, kModelDrawn) && (At<uint8_t>(one, kModelFlags) & 9) == 1) return true;
    }
    return false;
}

bool ReadBody(Object* pawn, Object* camera, Object* entity, Object* graphic, bool arms, Body& out) {
    Object* skeleton = reinterpret_cast<SkeletonFn>(At<void*>(At<void*>(graphic, 0), kSkeletonIndex * 8))(graphic);
    Object* render = g_renderCamera(camera);
    if (!skeleton || !render) return false;
    const uint32_t count = At<uint32_t>(skeleton, 0x2C) & 0x7fffffff;
    if (!count || count > 2048) return false;
    int index[model::kBones];
    for (int b = 0; b < model::kBones; b++) {
        index[b] = -1;
        out.bones[b].known = false;
        for (const uint32_t& name : Names()[b]) if (index[b] < 0) index[b] = g_game.boneIndex(skeleton, &name);
        if (index[b] < 0 || uint32_t(index[b]) >= count) { index[b] = -1; continue; }
        Object* place = g_bonePlace(skeleton + kPoseBones, index[b]);
        if (!place) return false;
        out.bones[b] = {true, At<Turn>(place, 0), At<Vector>(place, 0x10)};
        if (!IsTurn(out.bones[b].turn) || !IsNear(out.bones[b].at)) return false;
    }
    for (int b : {7, 8, 9, 15, 16, 17}) if (index[b] < 0) return false;
    for (int b : {0, 5, 10, 11, 12, 18, 19, 20}) if (index[b] < 0 && !arms) return false;
    out.arms = arms;
    const float hands = At<float>(render, kNearFov);
    out.handsView = arms && camera[kHasNearFov] && hands > 0.05f && hands < 3.1f ? 1 / std::tan(hands / 2) : 0;

    // Where the body is drawn, with the turn of the spinbot.
    float m[4][4];
    memcpy(m, graphic + kGraphicMatrix, sizeof(m));
    if (graphic[kGraphicFlags] & kPlaceOfObject)
        for (int i = 0; i < 3; i++) m[3][i] = At<float>(entity, 0x60 + 4 * i) + At<float>(graphic, kGraphicShift + 4 * i);
    Turned turned;
    if (IsTurned(turned) && turned.body == graphic) {
        float middle[3];
        memcpy(middle, entity + 0x60, sizeof(middle));
        for (int i = 0; i < 3; i++) TurnBy(turned.turn, m[i]);
        TurnAround(turned, middle, m[3]);
    }
    memcpy(out.place, m, sizeof(m));
    out.eye = At<Vector>(render, kEye);
    Object* handle = At<Object*>(pawn, 8);
    Object* component = handle ? Component(entity, g_animationClass()) : nullptr;
    TellBones(component, index, count);
    FindRest(component, skeleton, count, index, out);
    out.rest = g_rest;
    static volatile LONG told;
    if (arms && !InterlockedExchange(&told, 1)) {
        const Vector& at = out.bones[model::kRightHand].at;
        const Vector hand = {m[3][0] + m[0][0] * at.x + m[1][0] * at.y + m[2][0] * at.z, m[3][1] + m[0][1] * at.x + m[1][1] * at.y + m[2][1] * at.z, m[3][2] + m[0][2] * at.x + m[1][2] * at.y + m[2][2] * at.z};
        Log("Model: in first person the right hand is %.2f m from the eye, the legs are %s, the view of the hands is %.2f", std::sqrt(Dot(hand - out.eye, hand - out.eye)), index[10] < 0 ? "not there" : "there", out.handsView);
    }
    return true;
}

}  // namespace

void FollowBody(Object* camera, const View& view) {
    static Body now;
    bool whole = false, read = false;
    auto look = [&] {
        Object* pawn = camera[kCameraActive] ? g_pawnOf(camera) : nullptr;
        Object* handle = pawn ? At<Object*>(pawn, 8) : nullptr;
        Object* entity = handle ? At<Object*>(handle, 0x10) : nullptr;
        Object* graphic = entity ? Component(entity, g_game.graphicClass()) : nullptr;
        Object* state = pawn ? At<Object*>(pawn, kPawnState) : nullptr;
        const bool arms = state && At<uint8_t>(state, kArmsShown);
        whole = graphic && state && g_thirdWorks && g_followBody == 1 && (arms ? !view.third && g_armsWanted : view.third) && Shows(graphic);
        if (whole) read = ReadBody(pawn, camera, entity, graphic, arms, now);
        const bool hide = whole && read && g_hideWanted;
        if (hide) {
            Show(graphic, false);
            if (!g_hidden.any) Log("Model: the game's own body is hidden, it has %u models", At<uint32_t>(graphic, kModels + 0xC) & 0x7fffffff);
            g_hidden = {graphic, true};
        } else if (g_hidden.any) {
            if (g_hidden.graphic == graphic) Show(graphic, true);
            g_hidden = {};
        }
    };
    if (!Guarded(look)) {
        InterlockedExchange(&g_bodyWorks, 0);
        InterlockedExchange(&g_bodyFailed, 1);
        g_hidden = {};
        Log("Model: the player's body is not built as expected, so it stays the game's own until the next start");
        return;
    }
    if (g_followBody == 2) InterlockedCompareExchange(&g_followBody, 0, 2);  // that was the last time, to put everything back
    if (!read) return;
    static uint64_t frame;
    now.id = ++frame;
    AcquireSRWLockExclusive(&g_bodyLock);
    if (GetTickCount64() - g_bodyTime > 250 || g_bodies[0].arms != now.arms) g_keptBodies = 0;
    g_keptBodies = std::min(g_keptBodies + 1, kKeptBodies);
    for (int i = g_keptBodies - 1; i > 0; i--) g_bodies[i] = g_bodies[i - 1];
    g_bodies[0] = now;
    g_bodyTime = GetTickCount64();
    ReleaseSRWLockExclusive(&g_bodyLock);
}

void SetBody(bool follow, bool hide, bool arms) {
    InterlockedExchange(&g_armsWanted, arms);
    InterlockedExchange(&g_hideWanted, hide);
    if (follow) InterlockedExchange(&g_followBody, 1);
    else InterlockedCompareExchange(&g_followBody, 2, 1);
}

int CurrentBodies(Body (&out)[kKeptBodies]) {
    AcquireSRWLockShared(&g_bodyLock);
    const int count = GetTickCount64() - g_bodyTime < 250 ? g_keptBodies : 0;
    for (int i = 0; i < count; i++) out[i] = g_bodies[i];
    ReleaseSRWLockShared(&g_bodyLock);
    return count;
}

uint64_t NewestBody() {
    AcquireSRWLockShared(&g_bodyLock);
    const uint64_t id = g_keptBodies && GetTickCount64() - g_bodyTime < 250 ? g_bodies[0].id : 0;
    ReleaseSRWLockShared(&g_bodyLock);
    return id;
}

bool BodyWorks() { return !g_bodyFailed; }

void InstallBody() {
    const bool ok = g_viewWorks && g_thirdWorks && g_rigOf && g_rigBone && Resolve(kBonePlace, g_bonePlace) && Resolve(kShowModel, g_showModel);
    Log(ok ? "Model: ready" : "Model: the game's code is not what was expected, so the body stays the game's own");
    InterlockedExchange(&g_bodyWorks, ok);
    InterlockedExchange(&g_bodyFailed, !ok);
}

}  // namespace entities

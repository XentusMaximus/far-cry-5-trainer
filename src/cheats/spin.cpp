// The spinbot: turns the player's drawn body, and bends the back and head.
#include "internal.h"

#include <algorithm>
#include <cmath>

namespace entities {

// The player's body as it is drawn while it spins, see SpinBody.
volatile LONG g_spinOn;
volatile LONG g_spinReady, g_spinWorks = 1;
Spin g_spin;  // guarded by g_lock, like the next one
Turned g_turned;

void SpinFailed() {
    if (InterlockedExchange(&g_spinWorks, 0)) Log("Spin: the player's body is not built as expected, so it is left alone until the next start");
}

// Whether the body is drawn turned now, and how.
bool IsTurned(Turned& out) {
    if (!g_spinOn || !g_spinWorks) return false;
    AcquireSRWLockShared(&g_lock);
    out = g_turned;
    ReleaseSRWLockShared(&g_lock);
    return out.body && GetTickCount64() - out.time < 250;
}

void TurnBy(const float (&turn)[3][3], float* v) {
    const float a[3] = {v[0], v[1], v[2]};
    for (int i = 0; i < 3; i++) v[i] = a[0] * turn[0][i] + a[1] * turn[1][i] + a[2] * turn[2][i];
}

void TurnAround(const Turned& t, const float* feet, float* point) {
    const float middle[3] = {feet[0], feet[1], feet[2] + t.height};
    for (int i = 0; i < 3; i++) point[i] -= middle[i];
    TurnBy(t.turn, point);
    for (int i = 0; i < 3; i++) point[i] += middle[i];
}

using MovedFn = void (*)(Object* graphic);

MovedFn g_moved, g_sendGraphic;
Left g_left[32];
SRWLOCK g_leftLock = SRWLOCK_INIT;  // only for the list, never held while the game's data is used

void SetFlag(Object* graphic, uint8_t flags) {
    graphic[kGraphicFlags] = uint8_t((graphic[kGraphicFlags] & ~kPlaceOfObject) | (flags & kPlaceOfObject));
}

// Whether the graphic still has the turned place that was left in it, and what it had before.
bool IsLeft(Object* graphic, Left& out) {
    bool found = false;
    AcquireSRWLockShared(&g_leftLock);
    for (const Left& l : g_left) if (l.graphic == graphic) { out = l; found = true; }
    ReleaseSRWLockShared(&g_leftLock);
    return found && !memcmp(graphic + kGraphicMatrix, out.drawn, sizeof(out.drawn));
}

// False when there is no room.
bool Leave(const Left& left) {
    Left* place = nullptr;
    AcquireSRWLockExclusive(&g_leftLock);
    for (Left& l : g_left) if (l.graphic == left.graphic || (!l.graphic && !place)) { place = &l; if (l.graphic) break; }
    if (place) *place = left;
    ReleaseSRWLockExclusive(&g_leftLock);
    return place != nullptr;
}

// Gives back the game's own numbers. One that is gone by now, or was placed anew, is not touched.
void PutBackLeft() {
    static Left all[32];
    AcquireSRWLockExclusive(&g_leftLock);
    memcpy(all, g_left, sizeof(all));
    memset(g_left, 0, sizeof(g_left));
    ReleaseSRWLockExclusive(&g_leftLock);
    for (const Left& l : all) {
        if (!l.graphic) continue;
        auto put = [&] {
            if (At<uint8_t*>(l.graphic, 0) != g_game.base + kMoved.table || memcmp(l.graphic + kGraphicMatrix, l.drawn, sizeof(l.drawn))) return;
            memcpy(l.graphic + kGraphicMatrix, l.before, sizeof(l.before));
            SetFlag(l.graphic, l.flags);
        };
        Guarded(put);
    }
}

// What happens to the weapon, for the log.
struct { volatile LONG events, left, sentByGame; } g_seenWeapon;

// Gives the renderer a turned place. The game's own numbers are put back, at once or before the next pose,
// because bones and other things of the game are worked out from them.
void SendTurned(Object* graphic, const Turned& t, bool leave = false) {
    static SRWLOCK locks[16];  // zeros are SRWLOCK_INIT. The game places different objects at the same time
    SRWLOCK& lock = locks[(uintptr_t(graphic) >> 6 ^ uintptr_t(graphic) >> 12) & 15];
    if (!TryAcquireSRWLockExclusive(&lock)) return;  // the next frame does it. Waiting here could block the game
    float before[4][4];
    uint8_t flags = 0;
    bool changed = false, kept = false;
    auto send = [&] {
        Object* handle = At<Object*>(graphic, 8);
        Object* entity = handle ? At<Object*>(handle, 0x10) : nullptr;
        if (!entity) return;
        memcpy(before, graphic + kGraphicMatrix, sizeof(before));
        flags = graphic[kGraphicFlags];
        Left last;
        if (graphic != t.body && IsLeft(graphic, last)) {
            memcpy(before, last.before, sizeof(before));
            flags = last.flags;
        }
        float m[4][4], middle[3];
        memcpy(m, before, sizeof(m));
        if (flags & kPlaceOfObject)
            for (int i = 0; i < 3; i++) m[3][i] = At<float>(entity, 0x60 + 4 * i) + At<float>(graphic, kGraphicShift + 4 * i);
        memcpy(middle, t.entity + 0x60, sizeof(middle));
        for (int i = 0; i < 3; i++) {
            if (!(std::fabs(m[3][i] - middle[i]) < 5)) return;  // not with the player
            TurnBy(t.turn, m[i]);
        }
        TurnAround(t, middle, m[3]);
        changed = true;
        memcpy(graphic + kGraphicMatrix, m, sizeof(m));
        graphic[kGraphicFlags] &= uint8_t(~kPlaceOfObject);
        graphic[kGraphicChanged] |= kPlaceChanged;
        g_sendGraphic(graphic);
        if (!leave || At<uint8_t*>(graphic, 0) != g_game.base + kMoved.table) return;
        Left left;
        left.graphic = graphic;
        left.flags = flags;
        memcpy(left.before, before, sizeof(before));
        memcpy(left.drawn, m, sizeof(m));
        kept = Leave(left);
    };
    bool good = Guarded(send);
    auto putBack = [&] {
        memcpy(graphic + kGraphicMatrix, before, sizeof(before));
        SetFlag(graphic, flags);
    };
    if (changed && !(good && kept)) good = Guarded(putBack) && good;
    ReleaseSRWLockExclusive(&lock);
    if (!good) SpinFailed();
}

// Whether the graphic's object hangs on the player, directly or on something else that does.
bool IsAttached(Object* graphic, const Object* player) {
    Object* handle = At<Object*>(graphic, 8);
    Object* entity = handle ? At<Object*>(handle, 0x10) : nullptr;
    for (int i = 0; entity && i < 8 && At<uint8_t>(entity, kObjectFlags) & kHasParent; i++) {
        Object* link = At<Object*>(entity, kParentLink);
        Object* parent = link ? At<Object*>(link, kParent) : nullptr;
        entity = parent ? At<Object*>(parent, 0x10) : nullptr;
        if (entity == player) return true;
    }
    return false;
}

void AfterMove(Object* graphic) {
    Turned t;
    if (g_state != LONG(State::kRunning) || !IsTurned(t) || IsGuarded()) return;
    bool with = graphic == t.body || graphic == t.weapon;
    auto look = [&] { with = IsAttached(graphic, t.entity); };
    if (!with && !Guarded(look)) return SpinFailed();
    if (!with) return;
    static volatile LONG logged;
    if (graphic != t.body && !InterlockedExchange(&logged, 1)) Log("Spin: something attached to the body turns with it");
    if (graphic == t.weapon) InterlockedIncrement(&g_seenWeapon.events);
    SendTurned(graphic, t, graphic != t.body);
}

void Moved(Object* graphic) {
    g_moved(graphic);
    AfterMove(graphic);
}

using HandlerFn = uint64_t (*)(Object* graphic, Object* event, uint64_t, uint64_t);

HandlerFn g_moveEvent;

uint64_t MoveEvent(Object* graphic, Object* event, uint64_t c, uint64_t d) {
    uint64_t result = g_moveEvent(graphic, event, c, d);
    AfterMove(graphic);
    return result;
}

// Changes the pointer in the class's list, which the game fills before it has the first graphic.
bool HookMoveEvent() {
    Object* list = At<Object*>(g_game.base, kGraphicHandlers + 8);
    uint32_t count = At<uint32_t>(g_game.base, kGraphicHandlers + 0x14) & 0x7fffffff;
    for (uint32_t i = 0; list && i < count && i < 256; i++) {
        uint8_t* place = list + i * 0x20 + 8;
        if (At<uint8_t*>(place, 0) != g_game.base + kMoveHandler) continue;
        g_moveEvent = reinterpret_cast<HandlerFn>(g_game.base + kMoveHandler);
        InterlockedExchangePointer(reinterpret_cast<void**>(place), reinterpret_cast<void*>(&MoveEvent));
        return true;
    }
    return false;
}

// The angle for this moment, in radians.
float AngleNow(const Turning& t, double now, uint32_t seed) {
    constexpr float kPi = 3.14159265f;
    if (t.mode == kNoSpin) return 0;
    float angle = t.angle * kPi / 180;
    if (t.mode == kSpinAround) angle += float(std::fmod(now * t.speed, 1.0)) * 2 * kPi;
    else if (t.mode == kSpinBackwards) angle += kPi;
    else if (t.mode == kSpinJitter) angle += (int64_t(now * 15) & 1 ? 0.5f : -0.5f) * t.width * kPi / 180;
    else if (t.mode == kSpinRandom) {
        uint32_t n = (uint32_t(int64_t(now * 8)) + seed) * 2654435761u;
        angle += float((n ^ n >> 15) * 2246822519u >> 16) / 65536 * 2 * kPi;
    }
    return angle;
}

float PitchNow(const Turning& t) {
    constexpr float kPi = 3.14159265f, kMost = Spin::kMostPitch * kPi / 180;
    Turning steady = t;
    double now = Seconds();
    float angle;
    if (t.mode == kSpinAround) {  // up and down
        steady.mode = kSpinStatic;
        angle = AngleNow(steady, now, 0) + std::sin(float(std::fmod(now * t.speed, 1.0)) * 2 * kPi) * t.width * kPi / 360;
    } else if (t.mode == kSpinRandom) {
        steady.angle = 0;
        angle = (AngleNow(steady, now, 4711) / kPi - 1) * kMost + t.angle * kPi / 180;
    } else {
        angle = AngleNow(t, now, 0);
    }
    return std::min(std::max(angle, -kMost), kMost);
}

// First tilt, around the axis to the player's right, then yaw.
void WorkOutTurn(const Spin& spin, const Vector& right, float (&turn)[3][3]) {
    double now = Seconds();
    float around = AngleNow(spin.yaw, now, 0), forward = AngleNow(spin.tilt, now, 77777);
    // Up goes forward, which is a turn to the negative side around that axis.
    float c = std::cos(forward), s = -std::sin(forward), ca = std::cos(around), sa = std::sin(around);
    const float r[3] = {right.x, right.y, right.z};
    const float cross[3][3] = {{0, r[2], -r[1]}, {-r[2], 0, r[0]}, {r[1], -r[0], 0}};
    for (int i = 0; i < 3; i++) {
        float row[3];
        for (int k = 0; k < 3; k++) row[k] = (i == k ? c : 0) + s * cross[i][k] + (1 - c) * r[i] * r[k];
        turn[i][0] = row[0] * ca - row[1] * sa;
        turn[i][1] = row[0] * sa + row[1] * ca;
        turn[i][2] = row[2];
    }
}

// Once per frame, after the camera, also when the player stands still.
void SpinBody(Object* camera, const View& view) {
    static bool hooked;
    static bool ours;  // whether something is drawn turned because of us
    Turned t = {};
    AcquireSRWLockShared(&g_lock);
    Spin spin = g_spin;
    ReleaseSRWLockShared(&g_lock);
    bool wanted = false;
    auto find = [&] {
        Object* pawn = camera[kCameraActive] ? g_pawnOf(camera) : nullptr;
        Object* handle = pawn ? At<Object*>(pawn, 8) : nullptr;
        t.entity = handle ? At<Object*>(handle, 0x10) : nullptr;
        t.body = t.entity ? Component(t.entity, g_game.graphicClass()) : nullptr;
        if (!t.body) return;
        Object* state = At<Object*>(pawn, kPawnState);
        wanted = spin.On() && view.third && g_thirdWorks && state && !At<uint8_t>(state, kArmsShown);
        if (!wanted && !ours) return;
        if (handle != g_game.base + kNoHandle) InterlockedIncrement(reinterpret_cast<volatile LONG*>(handle + 8));  // the call gives it back
        if (Object* weapon = g_heldWeapon(&handle, 0)) {
            Object* its = At<Object*>(weapon, 8);
            Object* entity = its ? At<Object*>(its, 0x10) : nullptr;
            if (entity) t.weapon = Component(entity, g_game.graphicClass());
        }
        float right[3];
        memcpy(right, t.entity + 0x30, sizeof(right));
        float size = std::sqrt(right[0] * right[0] + right[1] * right[1] + right[2] * right[2]);
        if (!(size > 0.1f && size < 10)) { wanted = false; return; }
        WorkOutTurn(wanted ? spin : Spin{}, {right[0] / size, right[1] / size, right[2] / size}, t.turn);
        t.height = wanted && spin.middle ? 0.9f : 0;
        t.pitch = wanted ? PitchNow(spin.pitch) : 0;
        t.time = GetTickCount64();
        if (wanted && !hooked) {
            hooked = true;
            if (!HookMoveEvent()) Log("Spin: the game's list of handlers is not what was expected, so attached things may not turn");
        }
    };
    if (!Guarded(find)) return SpinFailed();
    if (!t.body || !(wanted || ours) || !t.time) return;
    // Kept first, so that what the game sends itself from now on is turned in the same way.
    Turned keep = wanted ? t : Turned{};
    AcquireSRWLockExclusive(&g_lock);
    g_turned = keep;
    ReleaseSRWLockExclusive(&g_lock);
    if (!wanted) PutBackLeft();
    SendTurned(t.body, t);  // turned by nothing when it has just ended
    static int frames;
    auto look = [&] {
        Left last;
        if (IsLeft(t.weapon, last)) InterlockedIncrement(&g_seenWeapon.left);
        if (t.weapon[kGraphicChanged] & 3) InterlockedIncrement(&g_seenWeapon.sentByGame);
    };
    if (wanted && t.weapon && frames < 300) {
        frames++;
        Guarded(look);
        if (frames == 300) {
            auto tell = [&] {
                Object* its = At<Object*>(At<Object*>(t.weapon, 8), 0x10);
                Log("Spin: in 300 frames the weapon was placed %ld times, still turned %ld times, waiting to be sent %ld times; %s, flags %02x %02x %02x, %u parts, at %.2f %.2f %.2f from the player",
                    g_seenWeapon.events, g_seenWeapon.left, g_seenWeapon.sentByGame, IsAttached(t.weapon, t.entity) ? "attached" : "not attached",
                    t.weapon[0x110], t.weapon[0x111], t.weapon[0x112], At<uint32_t>(t.weapon, 0xCC) & 0x7fffffff, At<float>(its, 0x60) - At<float>(t.entity, 0x60),
                    At<float>(its, 0x64) - At<float>(t.entity, 0x64), At<float>(its, 0x68) - At<float>(t.entity, 0x68));
            };
            Guarded(tell);
        }
    }
    if (t.weapon) SendTurned(t.weapon, t, wanted);
    if (wanted != ours) {
        auto own = [](Object* graphic) { return graphic && At<uint8_t*>(graphic, 0) == g_game.base + kMoved.table; };
        Log(wanted ? "Spin: on, the body is %s, the weapon %s" : "Spin: off", own(t.body) ? "as expected" : "of another class",
            own(t.weapon) ? "as expected" : t.weapon ? "of another class" : "not there");
    }
    ours = wanted;
}

using AddShiftFn = void (*)(Object* component, const void* entry);
using RigOfFn = Object* (*)(Object* component);
using RigBoneFn = int16_t (*)(Object* rig, uint32_t name);

AddShiftFn g_addShift;
RigOfFn g_rigOf;
RigBoneFn g_rigBone;
volatile LONG g_pitchWorks = 1;

struct alignas(16) BoneTurn {
    float turn[4], shift[4];
    int handle;
    int16_t bone;
    uint8_t inBody, unused[9];
};

static_assert(sizeof(BoneTurn) == kShiftSize, "as in the game");

// Bends the player's back, neck and head for the next pose, a fifth of the angle in each. The camera takes
// over the turn of one bone, so that one is turned back when it hangs on them.
void BendPlayer(Object* pawn, const Turned& t) {
    Object* handle = At<Object*>(pawn, 8);
    Object* entity = handle ? At<Object*>(handle, 0x10) : nullptr;
    if (!entity || entity != t.entity) return;
    Object* component = Component(entity, g_animationClass());
    Object* list = ShiftsOf(pawn);
    if (!component || !list || CountOf(list) > 64) return;
    Object* rig = g_rigOf(component);
    Object* skeleton = reinterpret_cast<SkeletonFn>(At<void*>(At<void*>(t.body, 0), kSkeletonIndex * 8))(t.body);
    if (!rig || !skeleton) return;
    auto add = [&](int16_t bone, float angle) {
        BoneTurn b = {};
        b.turn[0] = std::sin(angle / 2);
        b.turn[3] = std::cos(angle / 2);
        b.handle = -1;
        b.bone = bone;
        b.inBody = 1;
        g_addShift(component, &b);
    };
    Object* bones = At<Object*>(skeleton, kPoseBones);
    uint32_t count = At<uint32_t>(skeleton, 0x2C) & 0x7fffffff;
    int look = At<int>(At<Object*>(pawn, kPawnState), kLookBone), found = 0;
    bool known = bones && look >= 0 && uint32_t(look) < count;
    float turned = 0;
    for (int j : {kSpine, kSpine1, kSpine2, kNeck, kHead}) {
        int16_t bone = g_rigBone(rig, kBones[j]);
        if (bone < 0) continue;
        add(bone, t.pitch / 5);
        found++;
        int here = g_game.boneIndex(skeleton, &kBones[j]);
        if (known && here >= 0 && uint32_t(here) < count && look >= here && look <= here + At<uint16_t>(bones, here * kBoneSize + kBonesBehind)) turned += t.pitch / 5;
    }
    uint32_t name = 0;
    if (turned != 0) {
        Object* names = At<Object*>(skeleton, kPoseNames);
        uint32_t named = At<uint32_t>(skeleton, kPoseNames + 0xC) & 0x7fffffff;
        for (uint32_t i = 0; names && i < named && i < 1024; i++) if (At<int>(names, i * 8 + 4) == look) name = At<uint32_t>(names, i * 8);
        int16_t bone = name ? g_rigBone(rig, name) : int16_t(-1);
        if (bone >= 0) add(bone, -turned);
    }
    static volatile LONG logged;
    if (!InterlockedExchange(&logged, 1))
        Log("Spin: bends %d bones by %.0f degrees, the camera's bone is %d (%08x) and %s", found, t.pitch * 57.29578f, look, name, turned != 0 ? "hangs on them" : "does not hang on them");
}

// The head and back of the spinbot, once per pose.
void BendWhenTurned(Object* pawn) {
    Turned t;
    if (!g_spinReady || !g_pitchWorks || g_state != LONG(State::kRunning) || !IsTurned(t) || t.pitch == 0) return;
    auto bend = [&] { BendPlayer(pawn, t); };
    if (Guarded(bend)) return;
    InterlockedExchange(&g_pitchWorks, 0);
    Log("Spin: the player's skeleton is not built as expected, so pitch is off until the next start");
}

void InstallSpin() {
    bool ok = g_viewWorks && g_thirdWorks && Resolve(kSendGraphic, g_sendGraphic) && Is(kMoved, kMovedIndex) && Swap(kMoved, kMovedIndex, &Moved, g_moved);
    if (!ok) InterlockedExchange(&g_spinWorks, 0);
    bool pitch = Resolve(kAddShift, g_addShift) && Resolve(kRigOf, g_rigOf) && Resolve(kRigBone, g_rigBone);
    if (!pitch) InterlockedExchange(&g_pitchWorks, 0);
    if (ok && !pitch) Log("Spin: the game's code for bones is not what was expected, so there is no pitch");
    Log(ok ? "Spin: ready" : "Spin: the game's code is not what was expected");
    InterlockedExchange(&g_spinReady, ok);
}

void SetSpin(const Spin& spin) {
    AcquireSRWLockExclusive(&g_lock);
    g_spin = spin;
    ReleaseSRWLockExclusive(&g_lock);
    InterlockedExchange(&g_spinOn, spin.On());
}

bool SpinWorks() { return g_spinWorks && g_viewWorks && g_thirdWorks; }

}  // namespace entities

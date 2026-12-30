// No weapon sway: the arms and the gun stay where they are while the player stands still or aims. Everything here is faded, so
// that they come to rest and go on moving without a jump.
#include "internal.h"

#include <algorithm>
#include <cmath>

namespace entities {

volatile LONG g_stillHands;
volatile float g_eyeHeight = 1.6f;
volatile LONG g_handsReady, g_handsWork = 1;

constexpr uint32_t kHandsBone = 0x3602da6b;  // "Attachment": the arms and the gun hang on it

using HandsPlaceFn = Object* (*)(Object* pose, int bone);
HandsPlaceFn g_handsPlace;

struct Quat { float x = 0, y = 0, z = 0, w = 1; };
Quat Times(const Quat& a, const Quat& b) {  // b first, then a
    return {a.w * b.x + a.x * b.w + a.y * b.z - a.z * b.y, a.w * b.y - a.x * b.z + a.y * b.w + a.z * b.x,
            a.w * b.z + a.x * b.y - a.y * b.x + a.z * b.w, a.w * b.w - a.x * b.x - a.y * b.y - a.z * b.z};
}
Quat Back(const Quat& q) { return {-q.x, -q.y, -q.z, q.w}; }
// A part of the way from a to b, for turns that are near to each other.
Quat Between(const Quat& a, Quat b, float part) {
    if (a.x * b.x + a.y * b.y + a.z * b.z + a.w * b.w < 0) b = {-b.x, -b.y, -b.z, -b.w};
    Quat q = {a.x + (b.x - a.x) * part, a.y + (b.y - a.y) * part, a.z + (b.z - a.z) * part, a.w + (b.w - a.w) * part};
    float l = std::sqrt(q.x * q.x + q.y * q.y + q.z * q.z + q.w * q.w);
    return l > 0.001f ? Quat{q.x / l, q.y / l, q.z / l, q.w / l} : a;
}
float AngleOf(const Quat& q) { return 2 * std::asin(std::min(std::sqrt(q.x * q.x + q.y * q.y + q.z * q.z), 1.0f)); }

struct HandsAt { Quat turn; Vector at = {0, 0, 0}; };

// Follows the hands as the player sees them, and works out what holds them still.
class StillHands {
public:
    static constexpr int kAges = 3;
    enum How { kNot, kHip, kAiming, kAimingAndTurning, kShooting };
    // seen: where the hands were drawn last in the body, with what Next returned before. pitch: how far the player looks up.
    // eye: what the view turns around, in the body.
    const HandsAt& Next(const HandsAt& seen, float pitch, const Vector& eye, How how, float seconds) {
        for (int i = kAges - 1; i > 0; i--) m_pitch[i] = m_known ? m_pitch[i - 1] : pitch;
        m_pitch[0] = pitch;
        // Without what was added, which is where the game wants them.
        HandsAt body = {Times(Back(m_added.turn), seen.turn), seen.at - m_added.at};
        // Seen from the eye. The pose is some frames older than the view, and the smoothest is right.
        for (int i = 0; i < kAges; i++) {
            Quat view = Up(m_pitch[i]);
            HandsAt now = {Times(Back(view), body.turn), Turn(Back(view), body.at - eye)};
            if (m_known) {
                Vector d = now.at - m_ones[i].at;
                m_rough[i] += (std::sqrt(Dot(d, d)) - m_rough[i]) * 0.05f;
            }
            m_before[i] = m_known ? m_ones[i] : now;
            m_ones[i] = now;
        }
        m_known = true;
        int age = m_age;
        for (int i = 0; i < kAges; i++) if (m_rough[i] < m_rough[m_age] * 0.8f) age = i;
        if (age != m_age) {  // the same distance from the middle as before, so that nothing jumps
            m_middle.at = m_middle.at + (m_ones[age].at - m_ones[m_age].at);
            m_middle.turn = Times(Times(m_ones[age].turn, Back(m_ones[m_age].turn)), m_middle.turn);
            m_age = age;
        }
        const HandsAt &now = m_ones[m_age], &last = m_before[m_age];
        Vector step = now.at - last.at, off = now.at - m_middle.at;
        float turned = AngleOf(Times(now.turn, Back(last.turn))), away = AngleOf(Times(now.turn, Back(m_middle.turn)));
        // Slow and small is sway. Everything else, like reloading, is a movement that has to be seen.
        bool small = Dot(step, step) < 0.15f * 0.15f * seconds * seconds && turned < 0.6f * seconds && Dot(off, off) < 0.04f * 0.04f && away < 0.09f;
        m_calm = how != kNot && how != kShooting && small ? m_calm + seconds : 0;
        bool hold = m_calm > (how == kHip ? 0.2f : 0.1f);
        // A shot moves the gun by itself. What was added stays as it is meanwhile, so the recoil and the way back look like the
        // game's. After that the gun is held in the same place as before.
        if (how == kNot) m_frozen = false;
        else if (how == kShooting && m_held > 0) m_frozen = true, m_wait = 0;
        else if (m_frozen && (m_wait += seconds) > 1) m_frozen = false;  // still moving, so it is more than the recoil
        if (hold) {
            if (m_frozen) m_frozen = false, m_let = m_rest, m_blend = 0;
            // The middle is where they are held. It starts where they are and follows them, slower and slower, so they come
            // to rest softly.
            if (m_held == 0) {
                m_middle = {Times(m_rest.turn, now.turn), now.at + m_rest.at};
                m_follow = 0.1f;
            }
            m_held += seconds;
            m_follow = std::min(m_follow + seconds * (how == kHip ? 2 : 3), how == kAimingAndTurning ? 3.0f : 15.0f);
            float part = 1 - std::exp(-seconds / m_follow);
            m_middle = {Between(m_middle.turn, now.turn, part), m_middle.at + (now.at - m_middle.at) * part};
            m_rest = {Times(m_middle.turn, Back(now.turn)), m_middle.at - now.at};
            if (m_blend < 0.6f) {
                m_blend += seconds;
                float to = std::min(m_blend / 0.6f, 1.0f);
                to = to * to * (3 - 2 * to);
                m_rest = {Between(m_let.turn, m_rest.turn, to), m_let.at + (m_rest.at - m_let.at) * to};
            } else {
                m_let = m_rest;
            }
            m_since = 0;
        } else if (!m_frozen) {
            // What was added last goes away, whatever the hands do now.
            if (m_held > 0) m_let = m_rest;
            m_held = 0;
            m_blend = 1;
            m_since += seconds;
            float left = std::max(1 - m_since / 0.35f, 0.0f);
            left = left * left * (3 - 2 * left);
            m_rest = {Between({}, m_let.turn, left), m_let.at * left};
            m_middle = {Times(m_rest.turn, now.turn), now.at + m_rest.at};
        }
        Quat view = Up(pitch), turn = Times(Times(view, m_rest.turn), Back(view));
        Vector back = Turn(view, m_rest.at);
        // Smoothed a little, which also keeps it calm when the pose is a frame older than expected.
        float soon = 1 - std::exp(-seconds / 0.035f);
        m_added = {Between(m_added.turn, turn, soon), m_added.at + (back - m_added.at) * soon};
        if (hold) m_most = std::max(m_most * (1 - seconds * 0.1f), std::sqrt(Dot(m_added.at, m_added.at)));
        return m_added;
    }
    bool Adds() const { return m_held > 0 || m_since < 0.35f || Dot(m_added.at, m_added.at) > 1e-10f || AngleOf(m_added.turn) > 1e-5f; }
    float Held() const { return m_held; }  // seconds
    float Most() const { return m_most; }  // meters
    int Age() const { return m_age; }
    void Reset() { *this = StillHands(); }

private:
    static Quat Up(float pitch) { return {std::sin(pitch / 2), 0, 0, std::cos(pitch / 2)}; }
    static Vector Turn(const Quat& q, const Vector& v) { return Around(&q.x, v); }

    HandsAt m_middle, m_ones[kAges], m_before[kAges], m_added;
    HandsAt m_rest, m_let;  // what holds them now, and when it was let go
    float m_pitch[kAges] = {}, m_rough[kAges] = {};
    int m_age = 0;
    bool m_known = false;
    bool m_frozen = false;  // the gun fires
    float m_calm = 0, m_held = 0, m_since = 1, m_follow = 0.1f, m_most = 0, m_wait = 0, m_blend = 1;
};

StillHands g_still;  // only used by the player's update
Rest g_handsRest;

void HoldHands(Object* pawn, float seconds) {
    if (!(seconds > 0)) return;  // paused
    if (seconds > 0.1f) return g_still.Reset();
    Object* handle = At<Object*>(pawn, 8);
    Object* entity = handle ? At<Object*>(handle, 0x10) : nullptr;
    Object* state = At<Object*>(pawn, kPawnState);
    Object* component = entity ? Component(entity, g_animationClass()) : nullptr;
    Object* graphic = entity ? Component(entity, g_game.graphicClass()) : nullptr;
    Object* list = component ? ShiftsOf(pawn) : nullptr;
    Object* look = g_lookOf(pawn);
    if (!state || !graphic || !list || !look || !At<uint8_t>(state, kArmsShown) || CountOf(list) > 64) return g_still.Reset();
    Object* skeleton = reinterpret_cast<SkeletonFn>(At<void*>(At<void*>(graphic, 0), kSkeletonIndex * 8))(graphic);
    Object* rig = g_rigOf(component);
    if (!skeleton || !rig) return g_still.Reset();
    int index = g_game.boneIndex(skeleton, &kHandsBone);
    int16_t bone = g_rigBone(rig, kHandsBone);
    Object* place = index >= 0 && uint32_t(index) < (At<uint32_t>(skeleton, 0x2C) & 0x7fffffff) && bone >= 0 ? g_handsPlace(skeleton + kPoseBones, index) : nullptr;
    if (!place) {
        static volatile LONG logged;
        if (!InterlockedExchange(&logged, 1)) Log("Hands: the bone they hang on was not found (%d, %d)", index, bone);
        return g_still.Reset();
    }
    HandsAt seen = {At<Quat>(place, 0), At<Vector>(place, 0x10)};
    float length = seen.turn.x * seen.turn.x + seen.turn.y * seen.turn.y + seen.turn.z * seen.turn.z + seen.turn.w * seen.turn.w;
    if (!(length > 0.98f && length < 1.02f) || !(Dot(seen.at, seen.at) < 100)) return g_still.Reset();

    Vector angles = {};
    g_getLook(look, &angles);
    g_handsRest.Next(At<Vector>(entity, 0x60), angles, seconds);
    Object* weapon = HeldWeapon(pawn);
    float aimed = weapon ? At<float>(weapon, kAimed) : 0;
    const DWORD sinceShot = GetTickCount() - DWORD(g_lastShot);
    const bool shot = sinceShot < 400, turns = !g_handsRest.Looks();
    StillHands::How how = StillHands::kNot;
    if (!g_stillHands) {
    } else if (aimed > 0.999f) {  // on the way there and back the gun has to move. Walking is bob, which has its own switch
        if (g_handsRest.Stands() || g_noBob) how = shot ? StillHands::kShooting : turns ? StillHands::kAimingAndTurning : StillHands::kAiming;
    } else if (!(aimed > 0) && g_handsRest.Stands()) {
        if (shot || (turns && sinceShot < 1500)) how = StillHands::kShooting;  // the recoil turns the view too
        else if (!turns) how = StillHands::kHip;
    }
    const HandsAt& add = g_still.Next(seen, angles.x, {0, 0, g_eyeHeight}, how, seconds);
    if (g_still.Adds()) {
        BoneTurn b = {};
        memcpy(b.turn, &add.turn, 16);
        memcpy(b.shift, &add.at, 12);
        b.handle = -1;
        b.bone = bone;
        b.inBody = 1;
        g_addShift(component, &b);
    }
    static float held;
    static int lines;
    held = g_still.Held() > 1 ? held + seconds : 0;
    if (held > 3 && lines < 20) {
        held = 0; lines++;
        Log("Hands: held still while %s, %.1f mm of sway taken away, the pose is %d frames old", how >= StillHands::kAiming ? "aiming" : "standing", g_still.Most() * 1000, g_still.Age());
    }
}

void StillTheHands(Object* pawn, float seconds) {
    if (!g_handsReady || !g_handsWork || g_state != LONG(State::kRunning)) return;
    if (!g_stillHands && !g_still.Adds()) return;  // when switched off, what is left still fades out
    auto hold = [&] { HoldHands(pawn, seconds); };
    if (Guarded(hold)) return;
    InterlockedExchange(&g_handsWork, 0);
    Log("Hands: the player's skeleton is not built as expected, so they sway until the next start");
}

void InstallHands() {
    bool ok = g_viewWorks && Resolve(kAddShift, g_addShift) && Resolve(kRigOf, g_rigOf) && Resolve(kRigBone, g_rigBone) && Resolve(kBonePlace, g_handsPlace) &&
              Resolve(kLookOf, g_lookOf) && Resolve(kGetLook, g_getLook);
    Log(ok ? "Hands: ready" : "Hands: the game's code for bones is not what was expected, so they sway");
    InterlockedExchange(&g_handsReady, ok);
}

}  // namespace entities

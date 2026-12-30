// The camera and the hands: field of view, the weapon's place and third person.
#include "internal.h"

#include <algorithm>
#include <cmath>

namespace entities {

UpdateFn g_camera, g_hold;
RenderCameraFn g_renderCamera;
ClassFn g_animationClass;
HeldWeaponFn g_heldWeapon;
View g_view;  // guarded by g_lock, like the next one
GameView g_gameView;
volatile LONG g_viewWorks = 1;
volatile LONG g_watchSights, g_sightsWork = 1;
float g_sights;           // guarded by g_lock, like the next one
ULONGLONG g_sightsTime;

View CurrentView() {
    AcquireSRWLockShared(&g_lock);
    View v = g_view;
    ReleaseSRWLockShared(&g_lock);
    return v;
}

void ViewFailed(const char* what) {
    if (InterlockedExchange(&g_viewWorks, 0)) Log("View: %s is not built as expected, so the view is left alone", what);
}

bool SensibleFov(float radians) { return radians > 0.05f && radians < 3.1f; }

// The same change of size for every zoom, so that looking through sights still magnifies.
float ScaleFov(float radians, float base, float wanted) {
    return 2 * std::atan(std::tan(radians / 2) * std::tan(wanted / 2) / std::tan(base / 2));
}

constexpr float kRadian = 57.29578f, kWidest = 120 / kRadian;  // the game draws nothing wider by itself

// For more than that, for the world or the weapon, the trainer hands over finished values: then the game does not work
// on them, and that is where it stops at 120. A second value of 0 means that the height follows from the width. The
// render cameras take turns and are copied, so the game's own way is switched on again in each of them for some updates.
int g_unlocked;  // how many more updates may find it switched off by the trainer; only used in the camera's update

float FovScale(Object* render) {
    float scale = At<float>(render, kFovScale);
    return render[kFovScaled] && render[kFovScaled + 1] && scale > 0.2f && scale < 5 ? scale : 1;
}

void LockFov(Object* camera) {
    Object* render = g_renderCamera(camera);
    if (!render) return;
    g_unlocked--;
    render[kFovScaled] = 1;
    for (int at : {kFov, kNearFov}) if (At<float>(render, at + 4) == 0) memcpy(render + at + 4, render + at, 4);
}

// What the game would do with a finished value: on screens wider than 16:9 one sees more to the sides.
float FinishFov(float radians) {
    float height = float(GetSystemMetrics(SM_CYSCREEN)), shape = height > 0 ? GetSystemMetrics(SM_CXSCREEN) / height * 9 / 16 : 1;
    return shape > 1.001f ? 2 * std::atan(std::tan(radians / 2) * shape) : radians;
}

float DrawnFov(Object* render) {
    float world = At<float>(render, kFov), scale = FovScale(render);
    return scale == 1 ? world : std::min(world * scale, kWidest);
}

void ChangeFov(Object* camera, const View& view) {
    Object* render = g_renderCamera(camera);
    if (!render) return;
    float base = At<float>(camera, kBaseFov), nearBase = At<float>(camera, kBaseNearFov);
    float world = At<float>(render, kFov), hands = At<float>(render, kNearFov);
    if (!SensibleFov(base) || !SensibleFov(world)) return;
    bool separate = camera[kHasNearFov] && SensibleFov(nearBase) && SensibleFov(hands);
    if (!separate) { nearBase = base; hands = world; }
    if (g_unlocked) LockFov(camera);  // to see what the game would do
    const bool wide = render[kFovScaled] && ((view.fov && view.degrees / kRadian > kWidest) || (view.hands && view.handsDegrees / kRadian > kWidest));
    float scale = FovScale(render), baseDrawn = std::min(base * scale, kWidest);
    AcquireSRWLockExclusive(&g_lock);
    g_gameView = {baseDrawn * kRadian, nearBase * kRadian};
    ReleaseSRWLockExclusive(&g_lock);
    static volatile LONG logged;
    if (!InterlockedExchange(&logged, 1))
        Log("View: the game's field of view is %.1f, now %.1f, times %.2f from its options, of the weapon %.1f, now %.1f", base * kRadian, world * kRadian, scale,
            nearBase * kRadian, hands * kRadian);

    // The game has two render cameras in turns, and copies one to the other when it does not work them out again.
    // So a value that the trainer wrote into any of them is left alone. But when it is also the camera's own, the
    // game did write it: the wanted field of view can be the same as the game's, and must not lock the slider there.
    static struct { Object* render; float world, hands; } written[8];
    static int next;
    int slot = -1;
    bool oursWorld = false, oursHands = false;
    for (int i = 0; i < 8; i++) {
        if (written[i].render == render) slot = i;
        oursWorld |= world == written[i].world;
        oursHands |= hands == written[i].hands;
    }
    if (slot < 0) { slot = next; next = (next + 1) % 8; written[slot] = {render, 0, 0}; }
    auto& last = written[slot];
    float forced = At<float>(camera, kForcedFov), own = forced > 0 ? forced : At<float>(camera, kOwnFov);
    float ownHands = forced > 0 ? forced : At<float>(camera, kOwnNearFov);
    bool freshWorld = !oursWorld || world == own, freshHands = separate ? !oursHands || hands == ownHands : freshWorld;
    if ((view.fov || wide) && freshWorld) {
        // The slider means what is seen, whatever the game's options say.
        float drawn = std::min(world * scale, kWidest);
        if (view.fov) drawn = ScaleFov(drawn, baseDrawn, view.degrees / kRadian);
        last.world = wide ? FinishFov(drawn) : drawn / scale;
        for (int i = 0; i < 2; i++) memcpy(render + kFov + 4 * i, &last.world, 4);
    }
    // Without a field of view of its own the weapon follows the world's.
    const bool follows = !view.hands && view.fov && !camera[kHasNearFov], changes = view.hands || follows;
    if ((changes || wide) && freshHands) {
        last.hands = changes ? ScaleFov(hands, nearBase, (follows ? view.degrees : view.handsDegrees) / kRadian) : hands;
        if (wide) last.hands = FinishFov(last.hands);
        for (int i = 0; i < 2; i++) memcpy(render + kNearFov + 4 * i, &last.hands, 4);
    }
    if (wide) {
        const float none = 0;
        memcpy(render + kFov + 4, &none, 4);
        memcpy(render + kNearFov + 4, &none, 4);
        render[kFovScaled] = 0;
        if (!g_unlocked) Log("View: past the game's limit, with %.1f degrees and %.1f for the weapon", At<float>(render, kFov) * kRadian, At<float>(render, kNearFov) * kRadian);
        g_unlocked = 16;
    }
}

// The game draws nothing that is nearer than this. In a wide view the back of the gun is, and then the hand behind it
// can be seen. The value stays in the render camera, and the game copies it to its second one, so it is put back there too.
void ChangeStart(Object* camera, bool wanted) {
    constexpr float kCloser = 0.03f;
    static float own;
    if (!camera[kCameraActive]) return;
    Object* pawn = g_pawnOf ? g_pawnOf(camera) : nullptr;
    Object* state = pawn ? At<Object*>(pawn, kPawnState) : nullptr;
    Object* render = g_renderCamera(camera);
    if (!render) return;
    const float now = At<float>(render, kStart);
    if (wanted && state && At<uint8_t>(state, kArmsShown)) {
        if (!(now > kCloser * 1.01f && now < 0.5f)) return;
        own = now;
        memcpy(render + kStart, &kCloser, 4);
        static volatile LONG logged;
        if (!InterlockedExchange(&logged, 1)) Log("View: things are now drawn from %.2f m on, it was %.2f m", kCloser, now);
    } else if (own > 0 && now == kCloser) {
        memcpy(render + kStart, &own, 4);
    }
}

using ShowArmsFn = void (*)(Object* pawn, bool arms);

PawnOfFn g_pawnOf;
ShowArmsFn g_showArms;
CastRayFn g_castRay;
MakeFilterFn g_makeFilter;
DropFn g_dropFilter, g_dropHits;
PhysicsOfFn g_physicsOf;
ClassOfFn g_bodiesOf;
volatile LONG g_thirdWorks = 1;

// How much of the way from one point to another is free, from 0 to 1.
float FreeWay(Object* pawn, const Vector& from, const Vector& along) {
    Object* world = At<Object*>(g_game.base, kPhysicsWorld);
    if (!world) return 1;
    Object* physics = g_physicsOf(pawn, 0);
    alignas(16) uint8_t filter[128] = {};
    Hits hits = {};
    void* made = g_makeFilter(filter, kCameraRays, 0);
    g_castRay(world, &from, &along, &hits, made, physics ? g_bodiesOf(physics) : nullptr, kCameraTest);
    float length = std::sqrt(along.x * along.x + along.y * along.y + along.z * along.z), nearest = length;
    uint32_t count = hits.count & 0x7fffffff;
    for (uint32_t i = 0; i < count && i < 64; i++) {
        Vector at = At<Vector>(hits.first, i * 0x30);
        float d = std::sqrt((at.x - from.x) * (at.x - from.x) + (at.y - from.y) * (at.y - from.y) + (at.z - from.z) * (at.z - from.z));
        nearest = std::min(nearest, std::max(d - 0.2f, 0.0f));  // a little in front of the wall
    }
    g_dropHits(&hits);
    g_dropFilter(filter);
    return length > 0 ? nearest / length : 1;
}

Behind g_behind;  // where the camera was moved to

void ThirdPerson(Object* camera, const View& view) {
    static bool ours;  // whether the body is shown because of us
    if (!view.third && !ours) return;
    if (!camera[kCameraActive]) return;  // another camera is in use, which the game takes care of
    Object* pawn = g_pawnOf(camera);
    Object* state = pawn ? At<Object*>(pawn, kPawnState) : nullptr;
    if (!state) return;
    bool arms = At<uint8_t>(state, kArmsShown) != 0;
    if (arms == view.third) {
        g_showArms(pawn, !view.third);
        Log(view.third ? "View: third person" : "View: first person");
    }
    ours = view.third;
    if (!view.third) return;

    Object* render = g_renderCamera(camera);
    if (!render) return;
    auto& written = g_behind;
    Vector eye = At<Vector>(render, kEye), f = At<Vector>(render, kForward), u = At<Vector>(render, kUp), r = At<Vector>(render, kRight);
    if (written.render == render && !memcmp(&eye, &written.eye, sizeof(eye))) return;  // not worked out again since the last time
    float size = f.x * f.x + f.y * f.y + f.z * f.z;
    if (!(size > 0.98f && size < 1.02f)) return;
    // First to the side and up, then back, so that the middle of the picture stays next to the head.
    auto go = [&](Vector way) {
        float free = FreeWay(pawn, eye, way);
        eye = {eye.x + way.x * free, eye.y + way.y * free, eye.z + way.z * free};
    };
    if (view.right != 0 || view.up != 0)
        go({r.x * view.right + u.x * view.up, r.y * view.right + u.y * view.up, r.z * view.right + u.z * view.up});
    go({-f.x * view.back, -f.y * view.back, -f.z * view.back});
    memcpy(render + kEye, &eye, sizeof(eye));
    written = {render, eye};
}

Eye g_eye;  // guarded by g_lock

void KeepEye(Object* camera) {
    if (!camera[kCameraActive]) return;
    Object* render = g_renderCamera(camera);
    if (!render) return;
    float world = DrawnFov(render), hands = At<float>(render, kNearFov);
    bool own = camera[kHasNearFov] && SensibleFov(world) && SensibleFov(hands);
    Eye eye = {At<Vector>(render, kEye), At<Vector>(render, kForward), At<Vector>(render, kUp), At<Vector>(render, kRight),
               own ? std::tan(world / 2) / std::tan(hands / 2) : 1, GetTickCount64()};
    AcquireSRWLockExclusive(&g_lock);
    g_eye = eye;
    ReleaseSRWLockExclusive(&g_lock);
}

void CameraUpdate(Object* camera, float seconds, uint64_t phase, uint64_t unused) {
    BobChanges bob;
    auto height = [&] { if (camera[kCameraActive]) g_eyeHeight = At<float>(camera, kEyeHeight); };
    if (g_stillHands) Guarded(height);
    if ((g_noBob || g_noSway) && g_bobReady && g_bobWorks && g_viewWorks && g_state == LONG(State::kRunning)) {
        auto still = [&] { HoldCameraStill(camera, seconds, bob); };
        if (!Guarded(still)) {
            InterlockedExchange(&g_bobWorks, 0);
            Log("View: the camera is not built as expected, so its bob is left alone until the next start");
        }
    }
    g_camera(camera, seconds, phase, unused);
    auto putBack = [&] { bob.PutBack(); };
    if (bob.added.at) Guarded(putBack);
    if (g_noSway && g_bobReady && g_bobWorks) WatchSway(camera);
    if (g_state != LONG(State::kRunning) || !g_viewWorks) return;
    View view = CurrentView();
    if (view.fov || view.hands || g_unlocked) {
        auto change = [&] { ChangeFov(camera, view); };
        if (!Guarded(change)) return ViewFailed("the camera");
    }
    static int closer;  // a few times more after it was switched off, for both render cameras
    if (view.closer || closer) {
        auto start = [&] { ChangeStart(camera, view.closer); };
        if (!Guarded(start)) return ViewFailed("the camera");
        closer = view.closer ? 100 : closer - 1;
    }
    FollowBlur();
    auto aim = [&] { AimView(camera); };
    if ((AimRuns() || g_wallsWatched || DummyComes() || g_noclip || g_travelOn) && g_aimReady && g_aimWorks && !Guarded(aim)) AimFailed("the way the player looks");
    LookAtWall();
    auto third = [&] { ThirdPerson(camera, view); };
    if (g_thirdWorks && !Guarded(third)) {
        InterlockedExchange(&g_thirdWorks, 0);
        Log("View: third person did not work as expected, so it is off until the next start");
    }
    if (g_spinReady && g_spinWorks) SpinBody(camera, view);
    if (g_followBody && g_bodyWorks) FollowBody(camera, view);
    if (g_traceMine) {
        auto keep = [&] { KeepEye(camera); };
        if (!Guarded(keep)) ViewFailed("the camera");
    }
    auto grip = [&] { FollowGrip(camera); };
    if (g_gripOn && g_gripWorks && g_thirdWorks && !Guarded(grip)) {
        InterlockedExchange(&g_gripWorks, 0);
        Log("Grip: the gun is not built as expected, so patterns stay with the camera until the next start");
    }
}

// The list of the animation that the shift of the hands is added to.
Object* ShiftsOf(Object* pawn) {
    Object* handle = At<Object*>(pawn, 8);
    Object* entity = handle ? At<Object*>(handle, 0x10) : nullptr;
    Object* component = entity ? Component(entity, g_animationClass()) : nullptr;
    Object* animation = component ? At<Object*>(component, 0x18) : nullptr;
    Object* skeleton = animation ? At<Object*>(animation, 0x30) : nullptr;
    return skeleton ? skeleton + kShifts : nullptr;
}

uint32_t CountOf(Object* list) { return At<uint32_t>(list, 0xC) & 0x7fffffff; }

// The weapon in the player's hands, or nullptr.
Object* HeldWeapon(Object* pawn) {
    Object* handle = At<Object*>(pawn, 8);
    if (!handle) return nullptr;
    if (handle != g_game.base + kNoHandle) InterlockedIncrement(reinterpret_cast<volatile LONG*>(handle + 8));  // the call gives it back
    return g_heldWeapon(&handle, 0);
}

void FollowSights(Object* pawn) {
    Object* state = At<Object*>(pawn, kPawnState);
    Object* weapon = HeldWeapon(pawn);
    if (weapon && g_followReticle) KeepReticle(At<float>(weapon, kWeaponReticle), At<float>(weapon, kWeaponReticle + 4), 0, false);
    float aimed = weapon && (!state || At<uint8_t>(state, kArmsShown)) ? At<float>(weapon, kAimed) : 0;
    aimed = aimed > 0 ? std::min(aimed, 1.0f) : 0;
    AcquireSRWLockExclusive(&g_lock);
    g_sights = aimed;
    g_sightsTime = GetTickCount64();
    ReleaseSRWLockExclusive(&g_lock);
    static volatile LONG logged;
    if (aimed == 1 && !InterlockedExchange(&logged, 1)) Log("View: the player looks through the sights");
}

void Hold(Object* pawn, float seconds, uint64_t phase, uint64_t unused) {
    if (g_spinReady) PutBackLeft();  // the new pose is worked out after this
    View view = CurrentView();
    bool wanted = view.hands && (view.shift[0] || view.shift[1] || view.shift[2]) && g_state == LONG(State::kRunning) && g_viewWorks;
    uint32_t before = 0;
    auto look = [&] { if (Object* list = ShiftsOf(pawn)) before = CountOf(list); };
    if (wanted && !Guarded(look)) {
        ViewFailed("the animation");
        wanted = false;
    }
    g_hold(pawn, seconds, phase, unused);
    KeepFast(pawn);
    auto sights = [&] { FollowSights(pawn); };
    if (g_watchSights && g_sightsWork && g_state == LONG(State::kRunning) && !Guarded(sights)) {
        InterlockedExchange(&g_sightsWork, 0);
        Log("View: the weapon is not built as expected, so the crosshair stays while aiming");
    }
    // After the trainer's own shift below, which is added to the last entry of the list.
    struct Bend {
        Object* pawn;
        float seconds;
        ~Bend() { StillTheHands(pawn, seconds); BendWhenTurned(pawn); }
    } bendAtTheEnd{pawn, seconds};
    if (!wanted) return;
    auto change = [&] {
        Object* list = ShiftsOf(pawn);
        uint32_t count = list ? CountOf(list) : 0;
        if (count <= before || count > 1000) return;  // nothing in the hands
        Object* added = At<Object*>(list, 0) + (count - 1) * kShiftSize;
        if (At<int>(added, 0x20) != -1) return;
        Object* weapon = HeldWeapon(pawn);
        float hip = weapon ? 1 - std::min(std::max(At<float>(weapon, kAimed), 0.0f), 1.0f) : 1;
        for (int i = 0; i < 3; i++) {
            float at = At<float>(added, 0x10 + 4 * i) + view.shift[i] * hip;
            memcpy(added + 0x10 + 4 * i, &at, 4);
        }
        static volatile LONG logged;
        if (!InterlockedExchange(&logged, 1)) Log("View: moved the weapon, %.2f aimed", 1 - hip);
    };
    if (!Guarded(change)) ViewFailed("the way a weapon is held");
}

void InstallView() {
    bool ok = Resolve(kRenderCamera, g_renderCamera) && Resolve(kAnimationClass, g_animationClass) && Resolve(kHeldWeapon, g_heldWeapon) &&
              Is(kCamera, kCameraIndex) && Is(kHold, kHoldIndex) && Swap(kCamera, kCameraIndex, &CameraUpdate, g_camera) &&
              Swap(kHold, kHoldIndex, &Hold, g_hold);
    if (!ok) InterlockedExchange(&g_viewWorks, 0);
    bool third = ok && Resolve(kPawnOf, g_pawnOf) && Resolve(kShowArms, g_showArms) && Resolve(kCastRay, g_castRay) && Resolve(kMakeFilter, g_makeFilter) &&
                 Resolve(kDropFilter, g_dropFilter) && Resolve(kDropHits, g_dropHits) && Resolve(kPhysicsOf, g_physicsOf) && Resolve(kBodiesOf, g_bodiesOf);
    if (!third) InterlockedExchange(&g_thirdWorks, 0);
    if (ok && !third) Log("View: the game's code for third person is not what was expected");
    Log(ok ? "View: ready" : "View: the game's camera code is not what was expected");
}

void SetView(const View& view) {
    AcquireSRWLockExclusive(&g_lock);
    g_view = view;
    ReleaseSRWLockExclusive(&g_lock);
}

void WatchSights(bool wanted) { InterlockedExchange(&g_watchSights, wanted); }
bool SightsWork() { return g_viewWorks && g_sightsWork; }
float Sights() {
    AcquireSRWLockShared(&g_lock);
    float aimed = g_watchSights && g_sightsWork && GetTickCount64() - g_sightsTime < 250 ? g_sights : 0;
    ReleaseSRWLockShared(&g_lock);
    return aimed;
}

bool ViewWorks() { return g_viewWorks != 0; }
bool ThirdWorks() { return g_viewWorks && g_thirdWorks; }

GameView GamesView() {
    AcquireSRWLockShared(&g_lock);
    GameView v = g_gameView;
    ReleaseSRWLockShared(&g_lock);
    return v;
}

}  // namespace entities

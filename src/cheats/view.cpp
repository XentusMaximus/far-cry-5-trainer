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

void ChangeFov(Object* camera, const View& view) {
    Object* render = g_renderCamera(camera);
    if (!render) return;
    float base = At<float>(camera, kBaseFov), nearBase = At<float>(camera, kBaseNearFov);
    float world = At<float>(render, kFov), hands = At<float>(render, kNearFov);
    if (!SensibleFov(base) || !SensibleFov(world)) return;
    if (!camera[kHasNearFov] || !SensibleFov(nearBase) || !SensibleFov(hands)) { nearBase = base; hands = world; }
    constexpr float kRadian = 57.29578f;
    AcquireSRWLockExclusive(&g_lock);
    g_gameView = {base * kRadian, nearBase * kRadian};
    ReleaseSRWLockExclusive(&g_lock);
    static volatile LONG logged;
    if (!InterlockedExchange(&logged, 1))
        Log("View: the game's field of view is %.1f, now %.1f, of the weapon %.1f, now %.1f", base * kRadian, world * kRadian, nearBase * kRadian, hands * kRadian);

    // What is still there from the last time was not worked out again, so it is not changed twice.
    static struct { Object* render; float world, hands; } written[8];
    static int next;
    int slot = -1;
    for (int i = 0; i < 8; i++) if (written[i].render == render) slot = i;
    if (slot < 0) { slot = next; next = (next + 1) % 8; written[slot] = {render, 0, 0}; }
    auto& last = written[slot];
    if (view.fov && world != last.world) {
        last.world = ScaleFov(world, base, view.degrees / kRadian);
        for (int i = 0; i < 2; i++) memcpy(render + kFov + 4 * i, &last.world, 4);
    }
    // Without a field of view of its own the weapon follows the world's.
    bool follows = !view.hands && view.fov && !camera[kHasNearFov];
    if ((view.hands || follows) && At<float>(render, kNearFov) != last.hands) {
        last.hands = ScaleFov(hands, nearBase, (follows ? view.degrees : view.handsDegrees) / kRadian);
        for (int i = 0; i < 2; i++) memcpy(render + kNearFov + 4 * i, &last.hands, 4);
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
    float world = At<float>(render, kFov), hands = At<float>(render, kNearFov);
    bool own = camera[kHasNearFov] && SensibleFov(world) && SensibleFov(hands);
    Eye eye = {At<Vector>(render, kEye), At<Vector>(render, kForward), At<Vector>(render, kUp), At<Vector>(render, kRight),
               own ? std::tan(world / 2) / std::tan(hands / 2) : 1, GetTickCount64()};
    AcquireSRWLockExclusive(&g_lock);
    g_eye = eye;
    ReleaseSRWLockExclusive(&g_lock);
}

void CameraUpdate(Object* camera, float seconds, uint64_t phase, uint64_t unused) {
    BobChanges bob;
    if (g_noBob && g_bobReady && g_bobWorks && g_viewWorks && g_state == LONG(State::kRunning)) {
        auto still = [&] { HoldCameraStill(camera, seconds, bob); };
        if (!Guarded(still)) {
            InterlockedExchange(&g_bobWorks, 0);
            Log("View: the camera is not built as expected, so its bob is left alone until the next start");
        }
    }
    g_camera(camera, seconds, phase, unused);
    auto putBack = [&] { bob.PutBack(); };
    if (bob.added.at) Guarded(putBack);
    if (g_state != LONG(State::kRunning) || !g_viewWorks) return;
    View view = CurrentView();
    if (view.fov || view.hands) {
        auto change = [&] { ChangeFov(camera, view); };
        if (!Guarded(change)) return ViewFailed("the camera");
    }
    auto aim = [&] { AimView(camera); };
    if (AimRuns() && g_aimReady && g_aimWorks && !Guarded(aim)) AimFailed("the way the player looks");
    auto third = [&] { ThirdPerson(camera, view); };
    if (g_thirdWorks && !Guarded(third)) {
        InterlockedExchange(&g_thirdWorks, 0);
        Log("View: third person did not work as expected, so it is off until the next start");
    }
    if (g_spinReady && g_spinWorks) SpinBody(camera, view);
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
        ~Bend() { BendWhenTurned(pawn); }
    } bendAtTheEnd{pawn};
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

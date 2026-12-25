// The game's own crosshair: where it is, and hiding it.
#include "internal.h"
#include "reticle.h"

#include <cmath>

namespace entities {

using ReticleUpdateFn = void (*)(Object* logic, float seconds);
using ShowReticleFn = void (*)(Object* element, bool shown);
using ClipShowFn = void (*)(Object* clip, bool shown);
using ClipIsThereFn = bool (*)(Object* clip);

volatile LONG g_followReticle, g_hideReticle, g_reticleWorks = 1;
ReticleUpdateFn g_reticleUpdate;
ShowReticleFn g_showReticle;
float g_reticle[3];          // guarded by g_lock, like the next one: right and down in halves of the screen, and how much
                             // further down in 1080ths of a picture of 16:9
ULONGLONG g_reticleTime;     // when the crosshair itself said so
Object* g_reticleElement;    // what is hidden now. Only used by the thread of the game's menus and displays
bool g_reticleHidden;

bool HidesReticle() { return g_hideReticle && g_state == LONG(State::kRunning); }

void KeepReticle(float right, float down, float further, bool sure) {
    if (!(std::fabs(right) < 1 && std::fabs(down) < 1 && std::fabs(further) < 540)) return;
    ULONGLONG now = GetTickCount64();
    AcquireSRWLockExclusive(&g_lock);
    bool keep = sure || now - g_reticleTime > 1000;
    if (keep) {
        const float place[3] = {right, down, further};
        memcpy(g_reticle, place, sizeof(place));
        if (sure) g_reticleTime = now;
    }
    ReleaseSRWLockExclusive(&g_lock);
    static volatile LONG logged;
    if (keep && !InterlockedExchange(&logged, 1))
        Log("Reticle: the game's crosshair is %.4f right and %.4f down from the middle, in halves of the screen%s", right, down, sure ? "" : ", says the weapon");
}

// The game adds this below the middle when an object of the game holds something other than 0.
float FurtherDown(float down) {
    Object* game = At<Object*>(g_game.base, kGamePointer);
    Object* holder = game ? At<Object*>(game, kReticleHolder) : nullptr;
    Object* extra = holder ? At<Object*>(holder, kReticleExtra) : nullptr;
    if (!extra || !(down > 0)) return 0;
    float x = At<float>(extra, kReticleExtraPlace), y = At<float>(extra, kReticleExtraPlace + 4);
    return x == 0 && y == 0 ? 0 : (1 - y) * 540 * down;
}

// Only the crosshair itself. What shows that a launcher locks on is drawn by other parts.
void ShowClip(Object* element, bool shown) {
    Object* clip = At<Object*>(element, kReticleClip);
    if (!clip) return;
    void** table = At<void**>(clip, 0);
    if (reinterpret_cast<ClipIsThereFn>(table[kClipIsThere])(clip)) reinterpret_cast<ClipShowFn>(table[kClipShow])(clip, shown);
}

void ReticleFailed() {
    if (InterlockedExchange(&g_reticleWorks, 0)) Log("Reticle: the game's crosshair is not built as expected, so it is left alone until the next start");
}

void FollowReticle(Object* logic) {
    if (g_followReticle) {
        float right = At<float>(logic, kReticleAt), down = At<float>(logic, kReticleAt + 4);
        KeepReticle(right, down, FurtherDown(down), true);
    }
    Object* element = At<Object*>(logic, kReticleElement);
    if (!element || At<int>(element, kElementState) != kElementReady) return;
    bool hide = HidesReticle();
    if (hide == g_reticleHidden && (!hide || element == g_reticleElement)) return;
    g_reticleHidden = hide;
    g_reticleElement = element;
    if (At<uint8_t>(element, kElementShown)) ShowClip(element, !hide);
}

void ReticleUpdate(Object* logic, float seconds) {
    g_reticleUpdate(logic, seconds);
    auto follow = [&] { FollowReticle(logic); };
    if (g_reticleWorks && !Guarded(follow)) ReticleFailed();
}

void ShowReticle(Object* element, bool shown) {
    g_showReticle(element, shown);
    if (!shown || !g_reticleWorks || !HidesReticle()) return;
    auto hide = [&] { ShowClip(element, false); };
    if (!Guarded(hide)) ReticleFailed();
}

void InstallReticle() {
    bool ok = Is(kReticleUpdate, kReticleUpdateIndex) && Is(kShowReticle, kShowReticleIndex) &&
              Swap(kShowReticle, kShowReticleIndex, &ShowReticle, g_showReticle) && Swap(kReticleUpdate, kReticleUpdateIndex, &ReticleUpdate, g_reticleUpdate);
    if (ok) return;
    InterlockedExchange(&g_reticleWorks, 0);
    Log("Reticle: the game's crosshair was not found, so it stays");
}

void SetReticle(bool follow, bool hide) {
    InterlockedExchange(&g_followReticle, follow);
    InterlockedExchange(&g_hideReticle, hide);
}

bool ReticleWorks() { return g_reticleWorks != 0; }

ReticlePlace PlaceOfReticle(float width, float height) {
    AcquireSRWLockShared(&g_lock);
    float right = g_reticle[0], down = g_reticle[1], further = g_reticle[2];
    ReleaseSRWLockShared(&g_lock);
    // The game's displays are made for 1920 x 1080 and fill the smaller side of the screen.
    float scale = std::fmin(width / 1920, height / 1080);
    return {right * width / 2, down * height / 2 + further * scale};
}

}  // namespace entities

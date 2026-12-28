// The glow of burning things. The game keeps what the renderer needs to know about the world twice: one is written by the
// update while the other is drawn. The settings for fire in it are only written when a world is loaded, so ours stay.
#include "internal.h"
#include "burning.h"

#include <cmath>

namespace entities {

volatile LONG g_burnOn, g_burnWorks = 1;

namespace {

SRWLOCK g_burnLock = SRWLOCK_INIT;
Burning g_burning;  // guarded by g_burnLock
using WorldForDrawingFn = Object* (*)();
WorldForDrawingFn g_worldForDrawing;

// A number of the game, and what was written instead of it. Only used in the update of the player.
struct Kept {
    float own = 0, written = 0;
    bool ours = false;
    void Write(float& at, float value) {
        if (!ours || at != written) own = at;  // the game has written another one
        at = written = value;
        ours = true;
    }
    float Own(float at) const { return ours && at == written ? own : at; }
    void GiveBack(float& at) {
        if (ours && at == written) at = own;
        ours = false;
    }
};
Kept g_keptGlow, g_keptColor[3], g_keptWidth[2];

}  // namespace

void FollowBurning() {
    const bool on = g_burnOn != 0;
    if (!g_burnWorks || (!on && !g_keptGlow.ours && !g_keptColor[0].ours)) return;
    if (!g_worldForDrawing && !Resolve(kWorldForDrawing, g_worldForDrawing)) {
        g_worldForDrawing = nullptr;
        InterlockedExchange(&g_burnWorks, 0);
        Log("Burning: the game's function was not found, so the glow stays as it is");
        return;
    }
    AcquireSRWLockShared(&g_burnLock);
    const Burning b = g_burning;
    ReleaseSRWLockShared(&g_burnLock);
    bool known = true;
    auto follow = [&] {
        Object* world = g_worldForDrawing();
        if (!world) return;
        float& glow = *reinterpret_cast<float*>(world + kBurnGlow);
        float* color = reinterpret_cast<float*>(world + kBurnColor);
        const float own = g_keptGlow.Own(glow);
        known = std::fabs(own) <= 100;  // also false when it is not a number
        for (int i = 0; i < 3; i++) known = known && std::fabs(color[i]) <= 1000;
        float* width[2] = {reinterpret_cast<float*>(world + kBurnMiddle), reinterpret_cast<float*>(world + kBurnEdge)};
        for (int i = 0; i < 2; i++) known = known && std::fabs(*width[i]) <= 1000;
        if (!known) return;
        static volatile LONG logged;
        if (!InterlockedExchange(&logged, 1)) Log("Burning: the game's glow is %.2f, its color %.3f %.3f %.3f, its width %.3f and %.3f", own, color[0], color[1], color[2], *width[0], *width[1]);
        if (on) g_keptGlow.Write(glow, own + b.steps); else g_keptGlow.GiveBack(glow);
        for (int i = 0; i < 2; i++) {
            if (on && b.width != 1) g_keptWidth[i].Write(*width[i], g_keptWidth[i].Own(*width[i]) * b.width); else g_keptWidth[i].GiveBack(*width[i]);
        }
        for (int i = 0; i < 3; i++) {
            if (on && b.recolor) g_keptColor[i].Write(color[i], b.color[i]); else g_keptColor[i].GiveBack(color[i]);
        }
    };
    if (Guarded(follow) && known) return;
    InterlockedExchange(&g_burnWorks, 0);
    Log("Burning: the settings for fire are not where they were expected, so they stay as they are");
}

void SetBurning(const Burning& burning) {
    AcquireSRWLockExclusive(&g_burnLock);
    g_burning = burning;
    ReleaseSRWLockExclusive(&g_burnLock);
    InterlockedExchange(&g_burnOn, burning.on);
}
bool BurningWorks() { return g_burnWorks != 0; }

}  // namespace entities

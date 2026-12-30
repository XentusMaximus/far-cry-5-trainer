// A storm, or none at all, for as long as it is wanted.
#include "internal.h"
#include "weather.h"

#include <unordered_set>
#include <atomic>
#include <vector>

namespace entities {

volatile LONG g_storm, g_weatherWorks = 1;

namespace {

using StartStormFn = void (*)(Object* look, float strength, float seconds, float to);
using StopStormFn = void (*)(Object* look, float seconds, bool forAll);
using SkyFn = void (*)(Object* sky, float seconds);
StartStormFn g_startStorm;
StopStormFn g_stopStorm;
std::atomic<float> g_stormStrength{1};
constexpr float kStormChange = 4;  // seconds
constexpr ULONGLONG kLooksAtSky = 1000;
LONG g_stormSet;       // what was asked of the game last. Only used in the update of the player
float g_stormSetTo;

}  // namespace

void FollowStorm() {
    static ULONGLONG last;
    const LONG storm = g_storm;
    if ((!storm && !g_stormSet) || !g_weatherWorks) return;
    const ULONGLONG now = GetTickCount64();
    if (now - last < kLooksAtSky && storm == g_stormSet) return;
    static const bool found = Resolve(kStartStorm, g_startStorm) && Resolve(kStopStorm, g_stopStorm);
    bool known = found;
    auto follow = [&] {
        Object* holder = At<Object*>(g_game.base, kWorldLook);
        Object* look = holder ? At<Object*>(holder, 0x10) : nullptr;
        if (!look) return;
        last = now;
        const float strength = At<float>(look, kStorm), to = At<float>(look, kStormTo), value = At<float>(look, kStormNow);
        if (!(strength >= 0 && strength <= 1.01f && to >= 0 && to <= 1.01f && value >= -0.01f && value <= 1.01f)) { known = false; return; }
        Object* sky = look + kStormSky;
        const auto tell = [&](int method) { At<SkyFn>(At<Object*>(sky, 0), method * 8)(sky, kStormChange); };
        if (storm == kStormyWeather) {
            const float wanted = g_stormStrength;
            if (g_stormSet == storm && g_stormSetTo == wanted && std::fabs(strength - wanted) < 0.01f && to > 0.99f) return;
            const bool starts = g_stormSet != storm || to < 0.99f;
            g_startStorm(look, wanted, kStormChange, 1);
            if (starts) tell(kSkyStarts);
            g_stormSetTo = wanted;
        } else {
            // Clear, or back to the game: a storm of ours ends, and for clear also one of the game.
            const bool ours = g_stormSet == kStormyWeather;
            if (ours || (storm == kClearWeather && (strength > 0.01f || to > 0.01f))) {
                g_stopStorm(look, kStormChange, false);
                tell(kSkyStops);
            }
        }
        if (g_stormSet != storm) Log("Weather: was %.2f towards %.2f, now %s", strength, to, storm == kStormyWeather ? "a storm" : storm ? "clear" : "the game's");
        g_stormSet = storm;
    };
    if (known && Guarded(follow) && known) return;
    if (InterlockedExchange(&g_weatherWorks, 0)) Log("Weather: the storm is not where it was expected, so the weather stays as it is");
}

void SetWeather(int storm, float strength) {
    g_stormStrength = strength;
    InterlockedExchange(&g_storm, storm);
}
bool WeatherWorks() { return g_weatherWorks != 0; }

// ---------------------------------------------------------------- the effects on the screen

volatile LONG g_noEffects, g_effectsWork = 1;

namespace {

using EffectsStepFn = void (*)(Object* manager, float seconds);
EffectsStepFn g_effectsStep;
Object* volatile g_effects;  // the manager of all effects

// What an effect does to the picture: blur, burned colors, a mask, split colors, distortion. Right before each is drawn, the game
// multiplies it with the weight of its effect, and hiding means that this weight is 0. The effect itself has to stay as it is:
// the game sets the strength of some, like being drugged, again and again.
using WeighFn = void (*)(Object* clip, Object* players, uint32_t player);
constexpr int kClipKinds = 5;
WeighFn g_weigh[kClipKinds];
// Brightness and glow have no such weight. They are not started at all, and then must not be stopped either.
using ClipFn = void (*)(Object* clip, Object* players);
constexpr int kLightKinds = 2;
ClipFn g_startLight[kLightKinds], g_stopLight[kLightKinds];
SRWLOCK g_clipLock = SRWLOCK_INIT;
std::unordered_set<Object*> g_unstarted;

// The effect that the clip belongs to is one of the manager's, not a part of a cutscene.
bool OnScreen(Object* clip) {
    bool found = false;
    auto look = [&] {
        Object* manager = g_effects;
        if (!manager) return;
        Object* top = clip;
        for (int i = 0; i < 16 && At<Object*>(top, kPartAbove); i++) top = At<Object*>(top, kPartAbove);
        Object* player = At<Object*>(manager, kEffectPlayers);
        const uint32_t count = At<uint32_t>(manager, kEffectPlayers + kListCount) & 0x7fffffff;
        for (uint32_t i = 0; player && i < count && i < 16; i++, player += kEffectPlayerSize) {
            Object* effect = At<Object*>(player, 8);
            for (int k = 0; effect && k < kEffectCount; k++, effect += kEffectSize) found |= At<Object*>(effect, kEffectShown) == top;
        }
    };
    return Guarded(look) && found;
}

bool OffScreen(Object* clip, int kind) {
    if (!g_noEffects) return false;
    const bool hidden = OnScreen(clip);
    static volatile LONG logged[2][kClipKinds + kLightKinds];
    static const char* const names[] = {"blur", "burned colors", "a color mask", "split colors", "distortion", "brightness", "glow"};
    if (!InterlockedExchange(&logged[hidden][kind], 1)) Log("Effects: %s %s", names[kind], hidden ? "is hidden" : "stays, because it is not one of the player's effects");
    return hidden;
}

template <int kKind>
void Weigh(Object* clip, Object* players, uint32_t player) {
    if (OffScreen(clip, kKind)) memset(clip + kClipWeight, 0, 4);  // the game copies it from the effect again in every frame
    g_weigh[kKind](clip, players, player);
}

template <int kKind>
void StartLight(Object* clip, Object* players) {
    const bool hidden = OffScreen(clip, kClipKinds + kKind);
    AcquireSRWLockExclusive(&g_clipLock);
    if (hidden) g_unstarted.insert(clip); else g_unstarted.erase(clip);
    ReleaseSRWLockExclusive(&g_clipLock);
    if (!hidden) g_startLight[kKind](clip, players);
}

template <int kKind>
void StopLight(Object* clip, Object* players) {
    AcquireSRWLockExclusive(&g_clipLock);
    const bool skipped = g_unstarted.erase(clip) != 0;
    ReleaseSRWLockExclusive(&g_clipLock);
    if (!skipped) g_stopLight[kKind](clip, players);
}

void EffectsStep(Object* manager, float seconds) {
    g_effects = manager;
    g_effectsStep(manager, seconds);
}

}  // namespace

void InstallEffects() {
    static const WeighFn weigh[] = {&Weigh<0>, &Weigh<1>, &Weigh<2>, &Weigh<3>, &Weigh<4>};
    static const ClipFn start[] = {&StartLight<0>, &StartLight<1>}, stop[] = {&StopLight<0>, &StopLight<1>};
    bool ok = Is(kEffectsStep, kEffectsStepIndex);
    for (const Method& m : kClipWeigh) ok = ok && Is(m, kClipWeighIndex);
    for (int i = 0; i < kLightKinds; i++) ok = ok && Is(kLightStart[i], kLightStartIndex) && Is(kLightStop[i], kLightStopIndex);
    for (int i = 0; ok && i < kClipKinds; i++) ok = Swap(kClipWeigh[i], kClipWeighIndex, weigh[i], g_weigh[i]);
    // The end comes first, so that a start is never skipped without it.
    for (int i = 0; ok && i < kLightKinds; i++) ok = Swap(kLightStop[i], kLightStopIndex, stop[i], g_stopLight[i]) && Swap(kLightStart[i], kLightStartIndex, start[i], g_startLight[i]);
    if (ok && Swap(kEffectsStep, kEffectsStepIndex, &EffectsStep, g_effectsStep)) return;
    InterlockedExchange(&g_effectsWork, 0);
    Log("Effects: the game's functions for them were not found");
}

void SetEffectsOff(bool off) { InterlockedExchange(&g_noEffects, off); }
bool EffectsWork() { return g_effectsWork != 0; }

}  // namespace entities

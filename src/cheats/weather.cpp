// A storm, or none at all, for as long as it is wanted.
#include "internal.h"
#include "weather.h"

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

template <typename Call>
void EachEffect(Object* manager, Call call) {
    Object* player = At<Object*>(manager, kEffectPlayers);
    const uint32_t count = At<uint32_t>(manager, kEffectPlayers + kListCount) & 0x7fffffff;
    for (uint32_t i = 0; player && i < count && i < 16; i++, player += kEffectPlayerSize) {
        Object* effect = At<Object*>(player, 8);
        for (int k = 0; effect && k < kEffectCount; k++, effect += kEffectSize) call(effect);
    }
}

// The effects start and end as usual, but what they show has no weight. The game writes the weight only while an effect fades, so
// the last one is kept for the moment when this is switched off.
void EffectsStep(Object* manager, float seconds) {
    static std::unordered_map<Object*, float> weights;
    g_effectsStep(manager, seconds);
    if (!g_effectsWork || (!g_noEffects && weights.empty())) return;
    const bool off = g_noEffects;
    std::unordered_map<Object*, float> now;
    auto weigh = [&] {
        EachEffect(manager, [&](Object* effect) {
            Object* shown = At<Object*>(effect, kEffectShown);
            if (!shown) return;
            const float weight = At<float>(shown, kShownStrength);
            const auto kept = weights.find(shown);
            if (!off) {
                if (kept != weights.end() && weight == 0) memcpy(shown + kShownStrength, &kept->second, 4);
            } else if (weight != 0) {
                now[shown] = weight;
                memset(shown + kShownStrength, 0, 4);
            } else if (kept != weights.end()) {
                now[shown] = kept->second;
            }
        });
    };
    const bool done = Guarded(weigh);
    if (off && !now.empty() && weights.empty()) {
        static volatile LONG logged;
        if (InterlockedIncrement(&logged) <= 5) Log("Effects: %d on the screen, now without weight", int(now.size()));
    }
    weights.swap(now);
    if (!done && InterlockedExchange(&g_effectsWork, 0)) Log("Effects: they are not built as expected, so they stay as they are");
}

}  // namespace

void InstallEffects() {
    if (Is(kEffectsStep, kEffectsStepIndex) && Swap(kEffectsStep, kEffectsStepIndex, &EffectsStep, g_effectsStep)) return;
    InterlockedExchange(&g_effectsWork, 0);
    Log("Effects: the game's function for them was not found");
}

void SetEffectsOff(bool off) { InterlockedExchange(&g_noEffects, off); }
bool EffectsWork() { return g_effectsWork != 0; }

}  // namespace entities

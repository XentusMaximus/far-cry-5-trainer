// The game's depth of field. The surroundings, the weapon and scripts each bring settings for it, and the game mixes those
// that are active in every frame. The mix is only drawn when one of them is switched on, so all of them are switched off.
#include "internal.h"
#include "blur.h"

#include <algorithm>
#include <vector>

namespace entities {

volatile LONG g_blurOff, g_blurWorks = 1;

namespace {

std::vector<Object*> g_blurs;  // settings that are only off because of us. Only used by the thread of the camera
bool g_blurChecked;

bool IsBlur(Object* settings) { return settings && At<Object*>(settings, 0) == g_game.base + kBlurTable; }

bool SwitchOff(Object* settings) {
    if (!IsBlur(settings)) return false;
    if (At<uint8_t>(settings, kBlurOn) != 1) return true;
    settings[kBlurOn] = 0;
    if (std::find(g_blurs.begin(), g_blurs.end(), settings) == g_blurs.end()) {
        if (g_blurs.size() >= 256) g_blurs.erase(g_blurs.begin());
        g_blurs.push_back(settings);
    }
    return true;
}

void SwitchAllOff() {
    Object* holder = At<Object*>(g_game.base, kWorldLook);
    Object* look = holder ? At<Object*>(holder, 0x10) : nullptr;
    if (!look) return;
    Object* layers = At<Object*>(look, kLookLayers);
    const uint32_t count = At<uint32_t>(look, kLookLayers + 0xC) & 0x7fffffff;
    int found = 0;
    for (uint32_t i = 0; layers && i < count && i < 256; i++) found += SwitchOff(At<Object*>(layers, i * kLayerSize + kLayerBlur));
    found += SwitchOff(At<Object*>(look, kLookScriptBlur));

    // The mix itself, for what does not come from one of these.
    Object* effects = At<Object*>(look, kLookEffects);
    const uint32_t place = At<uint32_t>(g_game.base, kBlurPlace);
    Object* mix = effects && place && place < 64 ? At<Object*>(effects, place * 8) : nullptr;
    if (mix && At<uint8_t>(mix, kMixOn) == 1) mix[kMixOn] = 0;

    static volatile LONG logged;
    if (found && !InterlockedExchange(&logged, 1)) Log("Blur: %d settings for the depth of field are off, %u layers, the mix is %s", found, count, mix ? "there" : "missing");
}

}  // namespace

void FollowBlur() {
    const bool off = g_blurOff != 0;
    if (!g_blurWorks || (!off && g_blurs.empty())) return;
    if (!g_blurChecked) {
        void* update;
        if (!Resolve(kMixBlur, update)) {
            InterlockedExchange(&g_blurWorks, 0);
            Log("Blur: the depth of field was not found, so it stays");
            return;
        }
        g_blurChecked = true;
    }
    if (off) {
        auto all = [&] { SwitchAllOff(); };
        if (Guarded(all)) return;
        InterlockedExchange(&g_blurWorks, 0);
        Log("Blur: the depth of field is not built as expected, so it is left alone until the next start");
    }
    for (Object* settings : g_blurs) {  // some of them may be gone by now
        auto on = [&] { if (IsBlur(settings) && !settings[kBlurOn]) settings[kBlurOn] = 1; };
        Guarded(on);
    }
    g_blurs.clear();
}

void SetBlurOff(bool off) { InterlockedExchange(&g_blurOff, off); }
bool BlurWorks() { return g_blurWorks != 0; }

}  // namespace entities

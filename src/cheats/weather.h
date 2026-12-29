#pragma once

namespace entities {

enum Storm { kGamesWeather, kClearWeather, kStormyWeather };
void SetWeather(int storm, float strength);  // 0 to 1, for the stormy one
bool WeatherWorks();
void SetEffectsOff(bool off);                // blur, colors and the like of drugs, hits and so on
bool EffectsWork();

}  // namespace entities

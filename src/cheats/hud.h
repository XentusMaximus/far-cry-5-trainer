#pragma once

namespace entities {

// Hides everything the game draws over the world while playing. Its menus stay.
void SetHudHidden(bool hidden);
bool HudWorks();  // false when the game's HUD was not found. The log says so

}  // namespace entities

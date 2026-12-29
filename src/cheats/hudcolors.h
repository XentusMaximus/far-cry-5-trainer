#pragma once

namespace entities {

// Own colors for the parts of the game's HUD, and for its menus. A part that is white in the game gets the color, others are mixed with it.
enum HudPart { kHudCrosshair, kHudCompass, kHudHealth, kHudAmmo, kHudMissions, kHudPickups, kHudPrompts, kHudCompanions, kHudWheel, kHudRest, kHudMenus, kHudParts };  // kHudRest: everything else on the screen while playing

void SetHudColors(bool on, const float (*colors)[3]);  // kHudParts of them. Once per frame
bool HudColorsWork();  // false when the parts were not found. The log says so

}  // namespace entities

#pragma once

namespace entities {

// Bullets of the player that arrive at once, however slow the weapon's own are. Like SetClassics this also counts as wanted.
void SetHitscan(bool on);
bool HitscanWorks();

}  // namespace entities

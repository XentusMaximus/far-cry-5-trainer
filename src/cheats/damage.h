#pragma once

namespace entities {

// Whatever the player hits dies at once. Counts as wanted, like SetClassics.
void SetOneHit(bool on);
bool OneHitWorks();  // false when the game's damage was not found. The log says so

}  // namespace entities

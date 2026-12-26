#pragma once

namespace entities {

// Whatever the player hits dies at once. Counts as wanted, like SetClassics.
void SetOneHit(bool on);
bool OneHitWorks();  // false when, for WatchHits too, the game's damage was not found. The log says so

// Remembers when the player has hurt somebody, or anything else with health: with bullets, arrows, explosions or fists.
void WatchHits(bool wanted);
long HitCount(bool others);  // of enemies, or of all others: neutral people, friends, animals and vehicles
float SinceHit();  // seconds, a large number before the first

}  // namespace entities

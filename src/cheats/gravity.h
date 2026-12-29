#pragma once

namespace entities {

// How many times as strong as usual. 1 leaves it to the game, 0 is none.
void SetGravity(float player, float people, float things);
bool GravityWorks();

}  // namespace entities

#pragma once

namespace entities {

// Jumping again and again while the jump key is held, firing without an end to the sprint, and staying on the feet.
// Like SetClassics these also count as wanted.
void SetMoves(bool hop, bool fireInSprint, bool noRagdoll);
void AllowJumps(bool allowed, bool space);  // whether the game gets the player's buttons, and whether Space is down
bool MovesWork();          // false when one of them did not find what it needs. The log says which

}  // namespace entities

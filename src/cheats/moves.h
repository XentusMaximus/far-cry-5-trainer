#pragma once

namespace entities {

// Jumping again and again while the jump key is held, and firing without an end to the sprint.
// Like SetClassics these also count as wanted.
void SetMoves(bool hop, bool fireInSprint);
void HoldJump(bool held);  // whether the jump key is down and the game gets it
bool MovesWork();          // false when one of them did not find what it needs. The log says which

}  // namespace entities

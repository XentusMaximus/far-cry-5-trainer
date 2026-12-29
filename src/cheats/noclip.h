#pragma once

namespace entities {

void SetNoclip(bool on, float speed);         // meters per second
void SteerNoclip(bool allowed, bool down, bool fast, int side);  // the keys. side: -1 left, 1 right. The rest is asked from the game
bool NoclipWorks();

}  // namespace entities

#pragma once
#include <vector>

// Kills everybody around the player who is a target of the aimbot.
namespace entities {

void SetAura(bool on, float range);  // in meters
// The line around the player on the ground where the range ends, three numbers for each point. False when there is none.
bool AuraRing(std::vector<float>& points);
bool AuraWorks();
int AuraKills();  // since the start

}  // namespace entities

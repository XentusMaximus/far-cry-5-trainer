#pragma once
#include <cstdint>
#include <vector>

namespace entities {

// Who the player has just killed: people, animals and vehicles, with whatever weapon.
struct Kill {
    float at[3];      // on the ground
    float slope[2];   // how much the ground rises along x and y, per meter
    float away[2];    // the direction from the player to them, flat
    bool enemy;
    float ago;        // seconds
    uint32_t number;  // another one for each
};
void WatchKills(bool wanted, float keep);  // keep: seconds that they are remembered
void Kills(std::vector<Kill>& out);        // the oldest first
void TryKill();                            // makes one up, some meters in front of the player

}  // namespace entities

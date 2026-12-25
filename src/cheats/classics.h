#pragma once

namespace entities {

// The usual cheats of a trainer that are not about weapons. They also count as wanted, like SetWanted.
struct Classics {
    bool stamina = false, oxygen = false, buffs = false, stealth = false;  // buffs: homeopathics do not run out while they work
    bool jam = false, line = false;                                        // jam: enemies can't shoot. line: for fishing
    bool money = false, perks = false, components = false, potions = false, crafting = false, shop = false;
    float speed = 1, time = 1;  // how many times as fast the player walks and runs, and the whole game goes
    float jump = 1;             // how many times as high the player jumps
};
void SetClassics(const Classics& classics);
void AddTime(int seconds);  // to every countdown that runs now
bool ClassicsWork();        // false when one of them did not find what it needs. The log says which

}  // namespace entities

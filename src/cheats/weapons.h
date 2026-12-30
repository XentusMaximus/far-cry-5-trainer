#pragma once

namespace entities {

// Changes for the player only. They also count as wanted, like SetWanted.
struct Cheats { bool god = false, ammo = false, noSpread = false, noRecoil = false;
    bool noHeat = false, throwables = false, noBob = false, noSway = false, stillHands = false;  // throwables: they are not used up. noBob: the camera's
    float fireSpeed = 1;  // how many times as fast weapons fire
};
void SetCheats(const Cheats& cheats);
bool WeaponsWork();  // false when the game's weapon code is not what was expected

}  // namespace entities

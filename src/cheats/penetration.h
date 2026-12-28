#pragma once

namespace entities {

// What a bullet of the weapon in the player's hands does to what is under the crosshair.
enum WallState { kNoWall, kGoesThrough, kIsStopped };
struct WallAhead {
    int state = kNoWall;
    float damage = 0, part = 0;  // what is left of a bullet's damage, and which part of it, from 0 to 1
    int walls = 0;               // how many it gets through
    bool person = false;         // up to somebody behind them. Otherwise up to where the bullet is stopped
};
void WatchWalls(bool wanted);
WallAhead CurrentWall();

}  // namespace entities

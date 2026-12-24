#pragma once
#include <vector>

namespace entities {

// Bullets, in the order in which they were fired. Each has points along its way: the muzzle, where it was
// after each update of the game when it does not fly straight, and where it is or ended.
struct Shot {
    static constexpr int kMost = 64;
    float points[kMost][3];
    int count;
    bool mine;    // fired by the player
    float ended;  // seconds since it hit something or was gone, 0 while it flies
    bool struck;  // it hit something with health, first at mark. Never the player
    float mark[3];
};
void SetTracers(bool mine, bool others, float keep);  // keep: seconds after its end that a shot is remembered
void Shots(std::vector<Shot>& out);
bool TracersWork();

}  // namespace entities

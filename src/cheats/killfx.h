#pragma once
#include <vector>

#include "kills.h"

// What is drawn where the player has killed somebody.
namespace killfx {

struct Settings {
    bool lightning = false, blood = false;
    bool enemiesOnly = false;
    float boltColor[3] = {0.45f, 0.7f, 1.0f}, bloodColor[3] = {0.45f, 0.01f, 0.01f};
    float boltSize = 1, boltTime = 1.0f;      // thickness, seconds
    float bloodAmount = 1, bloodTime = 12;    // seconds that it stays on the ground
    bool Any() const { return lightning || blood; }
    float Longest() const;  // seconds
};

// Adds the rows for the tracers' shader in visuals.cpp, 16 numbers for each piece.
void Add(std::vector<float>& rows, const std::vector<entities::Kill>& kills, const Settings& s, const float* boltColor, const float* bloodColor);

}  // namespace killfx

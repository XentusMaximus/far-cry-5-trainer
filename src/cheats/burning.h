#pragma once

// How things look that burn: the glow that eats its way through trees, grass and houses. Not the flames above it.
namespace entities {

struct Burning {
    bool on = false;
    float steps = 0;        // added to the brightness of the game. Each step is twice as bright, or half
    float width = 1;        // times the width of the game's glowing line
    bool recolor = false;
    float color[3] = {1, 1, 1};
};
void SetBurning(const Burning& burning);
bool BurningWorks();

}  // namespace entities

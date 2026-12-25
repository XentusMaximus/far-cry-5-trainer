#pragma once

namespace entities {

// The place of the game's own crosshair, which it calls the reticle. The game does not aim at the middle of the
// screen, so a crosshair has to be where the game's would be. hide takes the game's own away meanwhile.
void SetReticle(bool follow, bool hide);
struct ReticlePlace { float right, down; };                  // from the middle of the screen, in pixels
ReticlePlace PlaceOfReticle(float width, float height);  // of the screen. The last known place, or the middle at first
bool ReticleWorks();                                    // false when the game's crosshair was not found. The log says so

}  // namespace entities

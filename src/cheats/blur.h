#pragma once

namespace entities {

// Turns off the game's depth of field: the blur of what is not in focus, such as the weapon or the distance.
void SetBlurOff(bool off);
bool BlurWorks();  // false when the game's settings for it were not found. The log says so

}  // namespace entities

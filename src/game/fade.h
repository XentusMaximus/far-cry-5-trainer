#pragma once
#include <windows.h>

#include <string>
#include <vector>

// Colors that run through the rainbow by themselves. The chosen color is not touched, so it is back when
// the fade is switched off. A color is known by the address of its three numbers, which must stay the same.
namespace fade {

struct Fade {
    bool on = false;
    float seconds = 6;  // for one round
};

void Add(const char* key, float* rgb);  // makes it possible for this color; key is its name in fades.ini
void Load(HMODULE self);                      // after all colors were added
void Save();

struct Color { std::string key; float* rgb; Fade* fade; };
std::vector<Color> All();  // every color that was added, in the order of the keys

Fade* Of(const float* rgb);          // null when it was not added
const float* Now(const float* rgb);  // the color to show at this moment: its own, or one of the rainbow

}  // namespace fade

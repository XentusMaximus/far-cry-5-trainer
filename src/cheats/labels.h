#pragma once
#include "visuals.h"
#include "game/entities.h"

#include <unordered_map>
#include <vector>

// What stands around somebody's box: the health bar, and lines of text. This works out where each piece
// goes. Where the box itself is on the screen is only known to the graphics card, so every place is a
// point of the box (0 to 1, from the top left) plus a number of pixels.
namespace labels {

struct Quad {
    float points[4], pixels[4];  // left, top, right, bottom
    float texels[4];             // in the font's picture, or -1 for a plain color
    float color[4];
    float person[4];             // the number of the person, the rest is unused
};

// The letters of one size, drawn once into a picture. Red is the letter, green the dark edge around it.
struct Font {
    struct Glyph { int x, y, width; };
    int size = 0, line = 0, edge = 1;  // pixels: of the letters, from one line to the next, and of the dark edge
    unsigned width = 0, height = 0;
    std::vector<unsigned char> pixels;
    std::unordered_map<wchar_t, Glyph> glyphs;
};
bool MakeFont(int size, int edge, Font& font);

// The room of one element.
struct Room { int element; float points[4], pixels[4]; };

// Adds the pieces for a person. unit is how large a pixel of a height of 1080 is. rooms may be null.
void Add(const visuals::Style& style, const entities::Person& p, int person, const Font& font, float unit, std::vector<Quad>& quads, std::vector<Room>* rooms);

}  // namespace labels

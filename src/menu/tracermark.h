#pragma once
#include <windows.h>

#include <vector>

#include "drawing.h"

// The mark at the end of a tracer, where a bullet has hit somebody. It stays at its place in the world. It has the shapes
// of the crosshair and an X, or a drawing. Not the hitmarker over the crosshair, which is in hitmarker.h.
namespace tracermark {

enum Shape { kX, kCross, kTee, kRing, kDot, kDrawing, kShapes };

// Sizes are in pixels, at a height of the screen of 1080.
struct Settings {
    bool on = true;
    int shape = kX;
    float length = 6, gap = 4, thickness = 2, outline = 0;
    bool dot = false;
    float dotRadius = 2;
    float color[3] = {1, 1, 1}, opacity = 1;
    bool glow = true;           // not for a drawing
    bool turns = false;
    float speed = 90;           // degrees per second, clockwise
    float square = 1;           // of the drawing
    bool ownTime = false;       // else it goes away together with the tracer
    float show = 1, fade = 1;   // seconds after the hit
    Drawing drawing;
};
extern Settings settings;

// The shape as rectangles and rings, in pixels of the screen from its middle, which is at a corner between four pixels.
struct Piece {
    float x, y;            // its middle
    float wide, high;      // half of its size. For a ring its radius and half of its thickness. A dot is a ring with the radius 0
    float cosine, sine;    // how it is turned
    bool ring;
};
const std::vector<Piece>& Pieces(float height);  // of the screen. Stays until the next call
float Outline(float height);                     // pixels that each piece grows by for the black behind it
float Glow(float height);                        // how far it shines, 0 without a glow

void Load(HMODULE self);  // after visuals::Load, which may have the settings of an older version, and before fade::Load
void Save();
void Preview();
bool Canvas();  // to draw on. True when something was changed
void Reset();   // the look, but not the drawing

}  // namespace tracermark

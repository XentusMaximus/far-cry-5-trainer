#pragma once
#include <windows.h>

#include "drawing.h"

// A mark over the crosshair that flashes when the player has hurt somebody. One draws it in the menu.
// Not the crosses at the ends of the tracers, which are in visuals.h.
namespace hitmarker {

struct Settings {
    bool on = false;
    float color[3] = {1, 1, 1}, opacity = 1;
    float square = 1, outline = 1;     // pixels of the screen
    float show = 0.12f, fade = 0.25f;  // seconds after the hit: at full strength, and then until it is gone
    Drawing drawing;                   // an X at first
    Settings();
};
extern Settings settings;

void Load(HMODULE self);  // before fade::Load
void Save();
void SetSuspended(bool suspended);
bool Wanted();

void Draw();  // in the picture of the game, behind the menu, once per frame
void Preview();
bool Canvas();
void DrawCross();  // the drawing becomes the X again

}  // namespace hitmarker

#pragma once
#include <windows.h>

#include "drawing.h"

// A crosshair of one's own in the place of the game's: a few shapes, or a drawing. Made after the crosshair editor
// that the owner of this project wrote for BioShock Infinite.
namespace crosshair {

enum Shape { kCross, kTee, kRing, kDot, kDrawing, kShapes };

enum GamesOwn { kAuto, kKeep, kHide, kGamesOwn };  // the game's crosshair. kAuto hides it while this one is on

// Sizes are in pixels of the screen.
struct Settings {
    bool on = false;
    int gamesOwn = kAuto;
    int shape = kCross;
    float length = 8, gap = 5, thickness = 2, outline = 1;
    bool dot = true;
    float dotRadius = 2;
    float right = 0, down = 0;  // from the place of the game's crosshair
    float color[3] = {0.37f, 1.0f, 0.81f}, opacity = 1;
    bool hides = true;          // while the player looks through the sights
    bool turns = false;
    float speed = 90;           // degrees per second, clockwise
    float square = 2;           // of the drawing
    Drawing drawing;
    bool walls = false, damage = true;  // shows whether a bullet gets through what is under it, also without a crosshair
    float through[3] = {0.30f, 1.0f, 0.35f}, stopped[3] = {1.0f, 0.27f, 0.27f};
};
extern Settings settings;

void Load(HMODULE self);  // before fade::Load
void Save();
void SetSuspended(bool suspended);
bool Shown();
bool HidesGamesOwn();
bool ShowsWalls();
void Toggle();  // for the key

void Draw();     // in the picture of the game, behind the menu. Once per frame, also when it only shows in the menu
void Preview();  // the same in the menu
bool Canvas();   // to draw on: the left button draws, the right one erases. True when something was changed
void Reset();    // the look, but not the drawing

}  // namespace crosshair

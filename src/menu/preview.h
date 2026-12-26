#pragma once
#include "imgui.h"

// The little window beside the menu that shows a figure with everything that is switched on for its group.
// What stands around its box can be dragged to another place, onto the figure and off it again.
namespace preview {

// walls: whether it can be put behind a wall. menu: where the menu's window is, and its size.
// Returns true when something was changed.
bool Draw(int group, bool walls, ImVec2 menu, ImVec2 size);

// The same with the person's own model: drag to turn it, wheel to come closer, right button to move it.
void DrawModel(ImVec2 menu, ImVec2 size);

}  // namespace preview

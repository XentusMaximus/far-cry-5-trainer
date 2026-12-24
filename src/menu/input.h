#pragma once
#include <windows.h>

// Takes the mouse and keyboard away from the game while the menu is open. Low-level hooks see
// every movement and key before the game does, so the game cannot move or read our cursor.
namespace input {

bool Working();            // false if Windows refused the hooks
bool Start();              // starts the hook thread
void Capture(HWND hwnd);   // starts blocking for this window
void Release();
void Feed();               // passes what was captured to ImGui; call just before ImGui::NewFrame

}  // namespace input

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


// The key that shows and hides the menu goes on to Windows, where it is polled.
constexpr int kOffKey = VK_END;
void SetMenuKey(int vk);
bool ForTyping(int vk);  // while a text box is active, whether this key belongs to it
// Setting a hotkey: the next key or mouse button that is pressed goes to TakeKey instead of the menu.
void WaitForKey(bool wait);
bool WaitsForKey();
int TakeKey();           // 0 as long as nothing was pressed
void KeyName(int vk, char* out, int size);

}  // namespace input

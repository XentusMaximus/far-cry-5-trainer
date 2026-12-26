#pragma once
#include "imgui.h"

// The look of the menu: colors, fonts and the few controls that all pages are made of.
// A control fills the width of its card, with the name on the left and the value on the right.
namespace ui {

void Setup(float scale);  // after ImGui::CreateContext
float Px(float size);     // a size in pixels, scaled for the screen

enum Icon { kSun, kDrop, kTarget, kPerson, kBox, kShield, kEye, kHand, kBullet, kCross, kSpin, kBag, kPlus, kStrokes, kFile, kPicture, kDome };

void Logo(const char* name, const char* below);
void Watermark(const char* name, const char* const* parts, int count);  // at the top right of the screen, behind the menu
void Title(const char* text);    // of a page
void Heading(const char* text);  // a small grey title in the sidebar
bool NavItem(const char* name, Icon icon, bool selected);

void BeginCards();  // two columns of cards
void NextColumn();
void EndCards();
void BeginCard(const char* title);
void EndCard();

bool Switch(const char* name, bool* on);
bool Slider(const char* name, float* value, float low, float high, const char* format, bool logarithmic = false);
bool Color(const char* name, float* rgb);  // with a rainbow fade if the color was added to fade.h
extern bool fadesChanged;  // a fade was changed, so they have to be saved
void DraggedColor();  // once per frame, after everything: the color that is being dragged, at the mouse
bool Choice(const char* name, int* value, const char* const* names, int count);
bool Tabs(const char* const* names, const bool* marked, int count, int* value);  // the full width, a dot on the marked ones
bool KeyButton(const char* name, const char* key, bool waits);  // a button with the key of a hotkey
bool Button(const char* name, bool primary = false, float width = 0);
void Hint(const char* format, ...) IM_FMTARGS(1);

}  // namespace ui

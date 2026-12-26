#pragma once
#include "imgui.h"

// The look of the menu: colors, fonts and the few controls that all pages are made of.
// A control fills the width of its card, with the name on the left and the value on the right.
namespace ui {

void Setup(float scale);  // after ImGui::CreateContext
float Px(float size);     // a size in pixels, scaled for the screen

// Themes. Every control draws itself in both, so the pages don't have to know which one is on.
enum Theme { kOriginal, kGamesense, kThemes };
extern const char* const kThemeNames[kThemes];
void UseTheme(int theme);  // before ImGui::NewFrame
bool Gamesense();
struct Palette {
    ImU32 accent, text, muted, track, line;
    ImU32 field, fieldHovered, lit;  // a button, and one that is switched on
    ImU32 picture, shape, grid;      // behind previews and drawings, and what is on it
    ImU32 floating;                  // a label at the mouse
};
extern Palette palette;
float Round(float size);  // like Px, for corners: 0 in a theme with square ones
ImFont* Bold();

enum Icon { kSun, kDrop, kTarget, kPerson, kBox, kShield, kEye, kHand, kBullet, kCross, kSpin, kBag, kPlus, kStrokes, kFile, kPicture, kDome };

void Logo(const char* name, const char* below);
void Watermark(const char* name, const char* const* parts, int count);  // at the top right of the screen, behind the menu
void Title(const char* text);    // of a page
void Heading(const char* text);  // a small grey title in the sidebar
bool NavItem(const char* name, Icon icon, bool selected);

// Only for Gamesense, see gamesense.cpp.
enum Group { kAimGroup, kVisualsGroup, kWorldGroup, kPlayerGroup, kModelGroup, kConfigsGroup, kGroupCount };
void WindowBack();   // the border, the pattern and the colored line of the current window. Nothing in Original
bool GroupItem(Group group, bool selected);  // a large icon in the sidebar
void GamesenseWatermark(ImDrawList* d, const char* name, const char* const* parts, int count);
void KeepWidth(float right);  // of the contents of the current window, with or without a scrollbar
void SidebarNote(const char* text);  // small, at its lower end
bool PageTab(const char* name, bool selected);  // above a page, one after the other
void Outlined(ImDrawList* d, ImFont* font, float size, ImVec2 at, ImU32 color, const char* text);  // text with a black edge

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
bool BeginList(const char* id, const char* shown);  // a dropdown with ListItems. Call EndList only when this is true
bool ListItem(const char* name, bool selected);     // true when it was clicked and is not the selected one
void EndList();
bool Button(const char* name, bool primary = false, float width = 0);
void Hint(const char* format, ...) IM_FMTARGS(1);

}  // namespace ui

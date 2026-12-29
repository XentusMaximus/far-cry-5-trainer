#pragma once
#include "imgui.h"

struct ID3D11ShaderResourceView;

// The look of the menu: colors, fonts and the few controls that all pages are made of.
// A control fills the width of its card, with the name on the left and the value on the right.
namespace ui {

void Setup(float scale);  // after ImGui::CreateContext
float Px(float size);     // a size in pixels, scaled for the screen

// Themes. Every control draws itself in both, so the pages don't have to know which one is on.
enum Theme { kOriginal, kGamesense, kStandard, kClaudeWare, kThemes };  // Standard looks like most ImGui windows
extern const char* const kThemeNames[kThemes];
void UseTheme(int theme, bool bright = false);  // before ImGui::NewFrame. Bright is for Original
enum { kFonts = 7 };
extern const char* const kFontNames[kFonts];  // for the theme ImGui, see custom.h
int CurrentTheme();
bool Bright();  // dark text on a light window
bool Original();
bool Gamesense();
bool Standard();
bool ClaudeWare();
struct Palette {
    ImU32 accent, text, muted, track, line;
    ImU32 field, fieldHovered, lit;  // a button, and one that is switched on
    ImU32 picture, shape, grid;      // behind previews and drawings, and what is on it
    ImU32 floating;                  // a label at the mouse
    ImU32 lines, dusk;               // between the squares of a drawing, and the dark side of a preview
};
extern Palette palette;
float Round(float size);  // like Px, for corners: 0 in a theme with square ones
ImFont* Bold();
ImFont* Serif();  // for the titles of ClaudeWare

enum Icon { kSun, kDrop, kTarget, kPerson, kBox, kShield, kEye, kHand, kBullet, kCross, kSpin, kBag, kPlus, kStrokes, kFile, kPicture, kDome, kClock, kSearch, kClose };

// The window of Original: a sidebar at the left and a bar at the top.
void Logo(const char* name);
void OriginalBack(float side, float top);
void SidebarFoot(const char* name, const char* label, const char* value, ID3D11ShaderResourceView* picture);  // a round picture and two lines, at its lower end
bool BarButton(const char* name, bool disk);
void BarNote(const char* text, float right = 0);  // at the right end of the bar, or that far before it
void Watermark(const char* name, const char* const* parts, int count, ID3D11ShaderResourceView* picture = nullptr);  // at the top right of the screen, behind the menu
void Title(const char* text);    // of a page
void Heading(const char* text);  // a small grey title in the sidebar
bool NavItem(const char* name, Icon icon, bool selected);

// The window of the other two themes, see gamesense.cpp and standard.cpp. Their pages are in groups.
enum Group { kAimGroup, kVisualsGroup, kWorldGroup, kPlayerGroup, kModelGroup, kConfigsGroup, kGroupCount };
extern const char* const kGroupNames[kGroupCount];
void WindowBack(const char* title);  // the frame of the current window. Nothing in Original
void GamesenseBack();
void StandardBack(const char* title);
float TitleHeight();                 // what is above the contents of a window in Standard
bool GroupItem(Group group, bool selected);  // a large icon in the sidebar
void GamesenseWatermark(ImDrawList* d, const char* name, const char* const* parts, int count);
void KeepWidth(float right);  // of the contents of the current window, with or without a scrollbar
void SidebarNote(const char* text);  // small, at its lower end
bool PageTab(const char* name, bool selected);  // above a page, one after the other
bool GroupTab(Group group, bool selected);
void TabsNote(const char* text, float before = 0);  // small, at the end of the tabs
bool PageButton(const char* name, bool selected, float width);
void StandardWatermark(ImDrawList* d, const char* name, const char* const* parts, int count);
void Outlined(ImDrawList* d, ImFont* font, float size, ImVec2 at, ImU32 color, const char* text);  // text with a black edge

// The search, see search.h.
void DrawIcon(ImDrawList* d, Icon icon, ImVec2 middle, ImU32 color);
bool IconButton(const char* id, Icon icon);  // a square of 24
bool ResultRow(const char* name, const char* place, Icon icon, bool selected);
void Sentence(const char* title, char* out, size_t size);  // "SPEED AND DROP" as "Speed and drop"
void Point(const char* card, const char* row, const char* under);  // scrolls to a row and lights it up. Without that row to the one it is under, or to its card
void PointDone();  // once per frame, after the page

// The window of ClaudeWare, see claudeware.cpp. It is light or dark.
enum Light { kGameLight, kAlwaysPaper, kAlwaysInk };
void FollowLight(int choice, float hour);  // once per frame. The hour of the game, or below 0
bool IsPaper();
void ClaudeWareStyle();
void DrawSun(ImDrawList* d, ImVec2 middle, float round, float rays, ImU32 color);
void DrawSky(ImDrawList* d, ImVec2 middle, float round, ImU32 back);
bool Wordmark(const char* name, const char* below);
void PageHead(const char* name, const char* about);
void TextGroup(const char* name);
bool TextItem(const char* name, bool selected);
bool LinkText(const char* name);
void ClaudeWareWatermark(ImDrawList* d, const char* name, const char* const* parts, int count);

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
void Tip(const char* text);  // at the mouse, when the last control is hovered
void Hint(const char* format, ...) IM_FMTARGS(1);

}  // namespace ui

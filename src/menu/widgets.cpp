#define IMGUI_DEFINE_MATH_OPERATORS
#include "widgets.h"
#include "custom.h"
#include "imgui_internal.h"
#include "game/fade.h"
#include "../../third_party/instrument-sans/instrument_sans.h"
#include "../../third_party/newsreader/newsreader.h"
#include "../../third_party/outfit/outfit.h"

#include <windows.h>
#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <cwchar>
#include <initializer_list>
#include <map>

namespace ui {
namespace {

constexpr Palette kPalettes[kThemes] = {
    {IM_COL32(0, 168, 255, 255), IM_COL32(236, 242, 250, 255), IM_COL32(104, 120, 140, 255), IM_COL32(5, 9, 18, 255), IM_COL32(9, 26, 45, 255),
     IM_COL32(5, 20, 37, 255), IM_COL32(8, 31, 54, 255), IM_COL32(3, 62, 106, 255),
     IM_COL32(4, 11, 21, 255), IM_COL32(58, 74, 96, 255), IM_COL32(18, 44, 70, 255), IM_COL32(5, 12, 23, 240), IM_COL32(108, 141, 165, 50), IM_COL32(6, 23, 41, 255)},
    {IM_COL32(23, 225, 82, 255), IM_COL32(205, 205, 205, 255), IM_COL32(135, 135, 135, 255), IM_COL32(60, 60, 60, 255), IM_COL32(40, 40, 40, 255),
     IM_COL32(33, 33, 33, 255), IM_COL32(43, 43, 43, 255), IM_COL32(24, 92, 44, 255),
     IM_COL32(16, 16, 16, 255), IM_COL32(74, 74, 74, 255), IM_COL32(48, 48, 48, 255), IM_COL32(20, 20, 20, 240), IM_COL32(140, 140, 140, 40), IM_COL32(24, 24, 24, 255)},
    {IM_COL32(0, 99, 200, 255), IM_COL32(232, 232, 232, 255), IM_COL32(150, 150, 150, 255), IM_COL32(23, 23, 23, 255), IM_COL32(26, 26, 26, 255),
     IM_COL32(24, 24, 24, 255), IM_COL32(36, 36, 36, 255), IM_COL32(0, 80, 162, 255),
     IM_COL32(10, 10, 10, 255), IM_COL32(74, 74, 74, 255), IM_COL32(45, 45, 45, 255), IM_COL32(15, 15, 15, 240), IM_COL32(140, 140, 140, 40), IM_COL32(24, 24, 24, 255)},
    {}};  // ClaudeWare has two, in claudeware.cpp

constexpr Palette kBright = {IM_COL32(28, 126, 240, 255), IM_COL32(34, 45, 66, 255), IM_COL32(118, 131, 153, 255), IM_COL32(210, 219, 232, 255), IM_COL32(219, 226, 238, 255),
                             IM_COL32(236, 241, 249, 255), IM_COL32(223, 232, 245, 255), IM_COL32(190, 217, 251, 255),
                             IM_COL32(24, 32, 46, 255), IM_COL32(112, 128, 152, 255), IM_COL32(66, 82, 108, 255), IM_COL32(24, 32, 46, 240), IM_COL32(150, 170, 200, 45), IM_COL32(44, 58, 82, 255)};
bool g_bright;                               // the light mode of Original
custom::Look g_look;                         // what the style of Standard was made from
ImFont* g_choices[kFonts];                   // for Standard
float g_scale = 1, g_base = 1;               // with and without the size that Standard is set to
int g_theme = -1;
ImFont *g_regular, *g_bold;
ImFont *g_fonts[kThemes], *g_bolds[kThemes];
ImFont* g_serif;
ImFont* g_heavy;  // for the name of the menu
bool g_button;    // the last thing in the card was a button, which needs room below it
bool g_card;      // between BeginCard and EndCard, in Original
bool g_lined;     // Original has a thin line between the rows of a card, so not above the first one
bool g_inCard;  // Gamesense keeps room for the checkboxes at the left of a card

ImU32 Mix(ImU32 a, ImU32 b, float t) {
    return ImGui::ColorConvertFloat4ToU32(ImLerp(ImGui::ColorConvertU32ToFloat4(a), ImGui::ColorConvertU32ToFloat4(b), t));
}

// Moves a stored number towards its goal, for soft changes.
float Ease(ImGuiID id, float goal) {
    float* value = ImGui::GetStateStorage()->GetFloatRef(id, goal);
    *value += (goal - *value) * ImMin(1.0f, ImGui::GetIO().DeltaTime * 14);
    if (std::fabs(goal - *value) < 0.004f) *value = goal;
    return *value;
}

// A soft light around a knob.
void Glow(ImDrawList* d, ImVec2 at, float r, float strength) {
    for (int i = 6; strength > 0 && i > 0; i--) d->AddCircleFilled(at, r + Px(1.2f) * float(i), ImGui::GetColorU32(IM_COL32(0, 150, 255, 255), 0.045f * strength));
}

// The row that a search found.
struct {
    char card[64], row[64], under[64];
    double start = -10;
    int frames;
    bool inCard, seen, seenBefore;  // this frame, and in the one before
    bool found;
} g_point;

bool Same(const char* name, const char* wanted) {
    const size_t n = size_t(ImGui::FindRenderedTextEnd(name) - name);
    return n && n == strlen(wanted) && !strncmp(name, wanted, n);
}

// Lights it up for a moment, and scrolls to it at first.
void Show(ImRect box, bool whole) {
    const float age = float(ImGui::GetTime() - g_point.start);
    if (age < 0.3f || g_point.frames < 6) ImGui::ScrollToRect(ImGui::GetCurrentWindow(), box, ImGuiScrollFlags_KeepVisibleCenterY);
    const float light = ImSaturate((2.2f - age) / 0.8f) * (0.75f + 0.25f * std::cos(age * 9));
    ImDrawList* d = ImGui::GetWindowDrawList();
    if (!whole && !ClaudeWare()) box.Expand(ImVec2(Px(4), -1));
    if (!whole) d->AddRectFilled(box.Min, box.Max, ImGui::GetColorU32(palette.accent, 0.22f * light), Round(5));
    if (whole || !ClaudeWare()) d->AddRect(box.Min, box.Max, ImGui::GetColorU32(palette.accent, 0.9f * light), Round(whole ? 8 : 5), 0, Px(1.5f));
}

void PointAt(const char* name, const ImRect& box) {
    if (!g_point.inCard || g_point.seen) return;
    if (Same(name, g_point.row)) g_point.seen = true;
    else if (g_point.seenBefore || !Same(name, g_point.under)) return;
    g_point.found = true;
    Show(box, false);
}

void PointCard(const char* title) { g_point.inCard = ImGui::GetTime() - g_point.start < 2.2 && Same(title, g_point.card); }

bool Inline() { return Original() || ClaudeWare(); }  // names and values are in one line
float RowHigh() { return ClaudeWare() ? 34.0f : 38.0f; }
ImU32 Pick(ImU32 dark, ImU32 bright) { return g_bright ? bright : dark; }  // for Original


ImU32 Quiet() { return ClaudeWare() ? Mix(palette.muted, palette.text, 0.6f) : Pick(IM_COL32(160, 174, 192, 255), IM_COL32(74, 88, 112, 255)); }

// Room for one line of a card, with the name already drawn. The value goes to the right of it.
struct Row {
    ImRect box;
    ImGuiID id;
    float middle;
    Row(const char* name, float height = 32, float line = 16, float indent = 0, bool label = false) {
        ImGuiWindow* w = ImGui::GetCurrentWindow();
        id = w->GetID(name);
        ImVec2 at = w->DC.CursorPos;
        box = ImRect(at, at + ImVec2(ImGui::GetContentRegionAvail().x, Px(height)));
        middle = at.y + Px(line);
        PointAt(name, box);
        box.Min.x += indent;
        if (Inline()) {
            if (g_lined && Original()) w->DrawList->AddLine(at, ImVec2(box.Max.x, at.y), palette.line);
            g_lined = true;
            g_button = false;
        }
        Text(name, label && Standard() ? palette.muted : Inline() ? Quiet() : palette.text);
    }
    void Text(const char* name, ImU32 color) const {
        const char* end = ImGui::FindRenderedTextEnd(name);
        ImGui::GetWindowDrawList()->AddText(ImVec2(box.Min.x, middle - ImGui::GetFontSize() / 2), color, name, end);
    }
};

// The controls of Gamesense: a box with a black edge and a soft light from above.
void Shaded(ImDrawList* d, ImVec2 low, ImVec2 high, ImU32 top, ImU32 bottom) {
    d->AddRectFilled(low - ImVec2(1, 1), high + ImVec2(1, 1), IM_COL32(12, 12, 12, 255));
    d->AddRectFilledMultiColor(low, high, top, top, bottom, bottom);
}

// Room for a checkbox outside of the cards of Gamesense, which have their own.
float Gutter() { return Gamesense() && !g_inCard ? Px(20) : 0; }

// How wide a slider or dropdown is, when its name is above it.
float FieldWidth(const ImRect& box) { return Standard() ? ImMin(box.GetWidth(), Px(custom::look.field)) : std::floor(ImMin(box.GetWidth() - Px(g_inCard ? 26 : 12), Px(240))); }

bool HasName(const char* name) { return ImGui::FindRenderedTextEnd(name) != name; }

// While a color is dragged, resting on a page or a tab for a moment opens it, so that a color can get
// from one page to another.
constexpr ImGuiButtonFlags kOpensOnDrag = ImGuiButtonFlags_PressedOnClickRelease | ImGuiButtonFlags_PressedOnDragDropHold;

ImFont* LoadFont(const wchar_t* file, float spacing = 0, bool merge = false) {
    wchar_t dir[MAX_PATH];
    UINT n = GetWindowsDirectoryW(dir, MAX_PATH);
    if (!n || n > MAX_PATH - 40) return nullptr;
    wcscat(dir, L"\\Fonts\\");
    wcscat(dir, file);
    if (GetFileAttributesW(dir) == INVALID_FILE_ATTRIBUTES) return nullptr;
    char path[MAX_PATH * 3];
    if (!WideCharToMultiByte(CP_UTF8, 0, dir, -1, path, sizeof(path), nullptr, nullptr)) return nullptr;
    ImFontConfig config;
    config.GlyphExtraAdvanceX = spacing;
    config.MergeMode = merge;  // into the font before it
    config.PixelSnapH = spacing != 0;
    return ImGui::GetIO().Fonts->AddFontFromFileTTF(path, 0, &config);
}

void SetColors(std::initializer_list<ImGuiCol> which, ImU32 color) {
    for (ImGuiCol c : which) ImGui::GetStyle().Colors[c] = ImGui::ColorConvertU32ToFloat4(color);
}

void OriginalStyle();
void GamesenseStyle();
void StandardStyle();
}  // namespace
static void StandardColors();
namespace {

}  // namespace

// "SPEED AND DROP" as "Speed and drop".
void Sentence(const char* title, char* out, size_t size) {
    static const char* const kept[] = {"ESP", "HUD", "FPS"};
    const char* end = ImGui::FindRenderedTextEnd(title);
    size_t n = ImMin(size_t(end - title), size - 1);
    memcpy(out, title, n);
    out[n] = 0;
    for (size_t i = 1; i < n; i++) out[i] = char(ImToUpper(out[i]) == out[i] ? tolower(out[i]) : out[i]);
    if (!strcmp(out, "Noclip")) out[2] = 'C';
    for (const char* word : kept)
        for (size_t i = 0, k = strlen(word); i + k <= n; i++)
            if (!strncmp(title + i, word, k) && (!i || title[i - 1] == ' ') && (i + k == n || title[i + k] == ' ')) memcpy(out + i, word, k);
}

void DrawIcon(ImDrawList* d, Icon icon, ImVec2 c, ImU32 color) {
    float u = Px(1), line = Px(1.5f);
    switch (icon) {
    case kSun:
        d->AddCircle(c, 3.5f * u, color, 0, line);
        for (int i = 0; i < 8; i++) {
            ImVec2 way(std::cos(i * IM_PI / 4), std::sin(i * IM_PI / 4));
            d->AddLine(c + way * (5.5f * u), c + way * (7.5f * u), color, line);
        }
        break;
    case kClock:
        d->AddCircle(c, 6.5f * u, color, 0, line);
        d->PathLineTo(c + ImVec2(0, -4 * u));
        d->PathLineTo(c);
        d->PathLineTo(c + ImVec2(3 * u, 1.5f * u));
        d->PathStroke(color, 0, line);
        break;
    case kSearch:
        d->AddCircle(c - ImVec2(1.5f * u, 1.5f * u), 5 * u, color, 0, 1.2f * line);
        d->AddLine(c + ImVec2(2.2f * u, 2.2f * u), c + ImVec2(7 * u, 7 * u), color, 1.2f * line);
        break;
    case kClose:
        for (float k : {-1.0f, 1.0f}) d->AddLine(c + ImVec2(-5 * u, -5 * k * u), c + ImVec2(5 * u, 5 * k * u), color, line);
        break;
    case kDrop:
        d->PathArcTo(c + ImVec2(0, 2 * u), 4.5f * u, -0.45f, IM_PI + 0.45f);
        d->PathLineTo(c + ImVec2(0, -7 * u));
        d->PathStroke(color, ImDrawFlags_Closed, line);
        break;
    case kTarget:
        d->AddCircle(c, 5 * u, color, 0, line);
        for (int i = 0; i < 4; i++) {
            ImVec2 way(i == 0 ? 1.0f : i == 1 ? -1.0f : 0.0f, i == 2 ? 1.0f : i == 3 ? -1.0f : 0.0f);
            d->AddLine(c + way * (3 * u), c + way * (7.5f * u), color, line);
        }
        break;
    case kCross:  // corners around a point
        for (int i = 0; i < 4; i++) d->PathArcTo(c, 6.5f * u, IM_PI * (0.5f * i + 0.1f), IM_PI * (0.5f * i + 0.4f)), d->PathStroke(color, 0, line);
        d->AddCircleFilled(c, 1.8f * u, color);
        break;
    case kPlus:  // a crosshair with a gap
        for (int i = 0; i < 4; i++) {
            ImVec2 way(i == 0 ? 1.0f : i == 1 ? -1.0f : 0.0f, i == 2 ? 1.0f : i == 3 ? -1.0f : 0.0f);
            d->AddLine(c + way * (3 * u), c + way * (7.5f * u), color, line);
        }
        d->AddCircleFilled(c, 1.2f * u, color);
        break;
    case kStrokes:  // a hitmarker
        for (int i = 0; i < 4; i++) {
            ImVec2 way(i & 1 ? 0.71f : -0.71f, i & 2 ? 0.71f : -0.71f);
            d->AddLine(c + way * (3 * u), c + way * (8 * u), color, line);
        }
        break;
    case kFile:  // a sheet with a folded corner
        for (ImVec2 p : {ImVec2(-5, -7), ImVec2(1, -7), ImVec2(5, -3), ImVec2(5, 7), ImVec2(-5, 7)}) d->PathLineTo(c + p * u);
        d->PathStroke(color, ImDrawFlags_Closed, line);
        for (float y : {0.5f, 3.5f}) d->AddLine(c + ImVec2(-2.2f * u, y * u), c + ImVec2(2.2f * u, y * u), color, line);
        break;
    case kDome:  // the sky over the horizon
        d->AddLine(c + ImVec2(-8 * u, 4 * u), c + ImVec2(8 * u, 4 * u), color, line);
        d->PathArcTo(c + ImVec2(0, 4 * u), 6.5f * u, -IM_PI, 0);
        d->PathStroke(color, 0, line);
        d->AddCircleFilled(c + ImVec2(1.5f * u, 0), 1.3f * u, color);
        break;
    case kPicture:  // a landscape in a frame
        d->AddRect(c - ImVec2(7 * u, 6 * u), c + ImVec2(7 * u, 6 * u), color, 1.5f * u, 0, line);
        for (ImVec2 p : {ImVec2(-6.5f, 4), ImVec2(-2, -1), ImVec2(1, 2.5f), ImVec2(3, 0.5f), ImVec2(6.5f, 4)}) d->PathLineTo(c + p * u);
        d->PathStroke(color, 0, line);
        d->AddCircleFilled(c + ImVec2(3 * u, -2.5f * u), 1.3f * u, color);
        break;
    case kPerson:
        d->AddCircle(c - ImVec2(0, 3.5f * u), 3 * u, color, 0, line);
        d->PathArcTo(c + ImVec2(0, 7 * u), 6 * u, -IM_PI, 0);
        d->PathStroke(color, ImDrawFlags_Closed, line);
        break;
    case kShield: {
        const ImVec2 edge[7] = {c + ImVec2(0, -7 * u), c + ImVec2(6 * u, -4.5f * u), c + ImVec2(5.5f * u, 1.5f * u), c + ImVec2(0, 7 * u),
                                c + ImVec2(-5.5f * u, 1.5f * u), c + ImVec2(-6 * u, -4.5f * u), c + ImVec2(0, -7 * u)};
        d->AddPolyline(edge, 7, color, 0, line);
        break;
    }
    case kEye:
        d->PathArcTo(c + ImVec2(0, 5 * u), 9 * u, -IM_PI * 0.813f, -IM_PI * 0.187f);
        d->PathStroke(color, 0, line);  // one line each, as a closed one has long spikes in its corners
        d->PathArcTo(c - ImVec2(0, 5 * u), 9 * u, IM_PI * 0.187f, IM_PI * 0.813f);
        d->PathStroke(color, 0, line);
        d->AddCircle(c, 2.3f * u, color, 0, line);
        break;
    case kBullet:  // with three lines behind it
        d->PathLineTo(c + ImVec2(1 * u, -3 * u));
        d->PathLineTo(c + ImVec2(4 * u, -3 * u));
        d->PathBezierCubicCurveTo(c + ImVec2(6.5f * u, -2.5f * u), c + ImVec2(8 * u, -1 * u), c + ImVec2(8 * u, 0));
        d->PathBezierCubicCurveTo(c + ImVec2(8 * u, 1 * u), c + ImVec2(6.5f * u, 2.5f * u), c + ImVec2(4 * u, 3 * u));
        d->PathLineTo(c + ImVec2(1 * u, 3 * u));
        d->PathStroke(color, ImDrawFlags_Closed, line);
        for (int i = -1; i < 2; i++) d->AddLine(c + ImVec2(-1.5f * u, i * 3 * u), c + ImVec2((i ? -5.5f : -8) * u, i * 3 * u), color, line);
        break;
    case kBag:
        d->AddRect(c + ImVec2(-6 * u, -2.5f * u), c + ImVec2(6 * u, 6.5f * u), color, 2 * u, 0, line);
        d->PathArcTo(c + ImVec2(0, -2.5f * u), 3.2f * u, -IM_PI, 0);
        d->PathStroke(color, 0, line);
        break;
    case kSpin:  // two arrows that go around
        for (int i = 0; i < 2; i++) {
            float side = i ? -1.0f : 1.0f, start = i * IM_PI + 0.35f;
            d->PathArcTo(c, 6.5f * u, start, start + IM_PI * 0.78f);
            d->PathStroke(color, 0, line);
            ImVec2 tip = c + ImVec2(ImCos(start) * 6.5f * u, ImSin(start) * 6.5f * u);
            d->AddLine(tip, tip + ImVec2(-3.2f * side * u, 0.6f * side * u), color, line);
            d->AddLine(tip, tip + ImVec2(1.2f * side * u, 3.2f * side * u), color, line);
        }
        d->AddCircleFilled(c, 1.6f * u, color);
        break;
    case kHand: {  // a rifle
        const ImVec2 gun[8] = {c + ImVec2(8 * u, -2.5f * u), c + ImVec2(-4 * u, -2.5f * u), c + ImVec2(-8 * u, -0.5f * u), c + ImVec2(-8 * u, 3 * u),
                               c + ImVec2(-2.5f * u, 0.8f * u), c + ImVec2(-3.2f * u, 4.5f * u), c + ImVec2(-0.8f * u, 4.5f * u), c + ImVec2(0.2f * u, 0.8f * u)};
        d->AddPolyline(gun, 8, color, 0, line);
        d->AddLine(gun[7], c + ImVec2(4 * u, 0.8f * u), color, line);
        d->AddLine(c + ImVec2(4 * u, 0.8f * u), c + ImVec2(4 * u, -2.5f * u), color, line);
        break;
    }
    case kBox:
        for (int i = 0; i < 4; i++) {
            float x = i & 1 ? 1.0f : -1.0f, y = i & 2 ? 1.0f : -1.0f;
            const ImVec2 corner[3] = {c + ImVec2(x * 6 * u, y * 2.5f * u), c + ImVec2(x * 6 * u, y * 6 * u), c + ImVec2(x * 2.5f * u, y * 6 * u)};
            d->AddPolyline(corner, 3, color, 0, line);
        }
        break;
    }
}

const char* const kFontNames[kFonts] = {"Outfit", "Segoe UI", "Verdana", "Tahoma", "Consolas", "Instrument Sans", "Newsreader"};
const char* const kThemeNames[kThemes] = {"Original", "Gamesense", "ImGui", "ClaudeWare"};
Palette palette = kPalettes[kOriginal];

int CurrentTheme() { return g_theme; }
bool Original() { return g_theme == kOriginal; }
bool Gamesense() { return g_theme == kGamesense; }
bool Standard() { return g_theme == kStandard; }
bool ClaudeWare() { return g_theme == kClaudeWare; }
float Round(float size) { return Gamesense() ? 0 : Px(Standard() ? size * custom::look.corners / 5 : size); }
bool Bright() { return Original() ? g_bright : ClaudeWare() && IsPaper(); }
ImFont* Bold() { return g_bold; }
ImFont* Serif() { return g_serif; }

float Px(float size) { return std::floor(size * g_scale + 0.5f); }

void Setup(float scale) {
    g_scale = g_base = scale;
    g_theme = -1;
    ImFont* regular = LoadFont(L"segoeui.ttf");  // comes with Windows
    if (!regular) regular = ImGui::GetIO().Fonts->AddFontDefault();
    ImFont* bold = LoadFont(L"segoeuib.ttf");
    g_fonts[kOriginal] = regular;
    g_bolds[kOriginal] = bold ? bold : regular;
    g_heavy = LoadFont(L"seguibl.ttf");
    if (!g_heavy) g_heavy = g_bolds[kOriginal];
    const float spacing = std::floor(scale + 0.5f);
    ImFont *small = LoadFont(L"verdana.ttf", spacing), *smallBold = LoadFont(L"verdanab.ttf", spacing);
    g_fonts[kGamesense] = small ? small : regular;
    g_bolds[kGamesense] = smallBold ? smallBold : g_bolds[kOriginal];
    // Part of the DLL. Letters that it does not have come from the font of Windows.
    ImFontConfig config;
    config.FontDataOwnedByAtlas = false;
    ImFont* round = ImGui::GetIO().Fonts->AddFontFromMemoryTTF(const_cast<unsigned char*>(kOutfit), sizeof(kOutfit), 0, &config);
    LoadFont(L"segoeui.ttf", 0, true);
    g_fonts[kStandard] = g_bolds[kStandard] = round ? round : regular;
    ImFont** const built[] = {&g_fonts[kClaudeWare], &g_bolds[kClaudeWare], &g_serif};
    const unsigned char* const data[] = {kInstrument, kInstrumentBold, kNewsreader};
    const int sizes[] = {sizeof(kInstrument), sizeof(kInstrumentBold), sizeof(kNewsreader)};
    for (int i = 0; i < 3; i++) {
        ImFont* font = ImGui::GetIO().Fonts->AddFontFromMemoryTTF(const_cast<unsigned char*>(data[i]), sizes[i], 0, &config);
        LoadFont(i == 1 ? L"segoeuib.ttf" : L"segoeui.ttf", 0, true);
        *built[i] = font ? font : regular;
    }
    ImFont* const fonts[kFonts] = {g_fonts[kStandard], regular, LoadFont(L"verdana.ttf"), LoadFont(L"tahoma.ttf"), LoadFont(L"consola.ttf"), g_fonts[kClaudeWare], g_serif};
    for (int i = 0; i < kFonts; i++) g_choices[i] = fonts[i] ? fonts[i] : regular;
    UseTheme(kOriginal);
}

// The colors can be in a fade, so this is done for every frame.
static void StandardColors() {
    ImU32 now[custom::kParts];
    for (int i = 0; i < custom::kParts; i++) {
        const float* c = fade::Now(custom::look.colors[i]);
        now[i] = ImGui::ColorConvertFloat4ToU32(ImVec4(c[0], c[1], c[2], 1));
    }
    const ImU32 back = now[custom::kBackground], text = now[custom::kText], accent = now[custom::kAccent], knob = now[custom::kKnobs];
    palette = {accent, text, now[custom::kGreyText], Mix(back, text, 0.04f), now[custom::kEdges], now[custom::kControls], now[custom::kHovered], Mix(accent, back, 0.2f),
               Mix(back, IM_COL32_BLACK, 0.35f), Mix(back, text, 0.3f), Mix(back, text, 0.15f), now[custom::kLists], ImGui::GetColorU32(text, 0.16f), Mix(back, text, 0.04f)};
    auto clear = [](ImU32 color) { return (color & ~IM_COL32_A_MASK) | (ImU32(custom::look.opacity * 255 + 0.5f) << IM_COL32_A_SHIFT); };
    SetColors({ImGuiCol_Text}, text);
    SetColors({ImGuiCol_TextDisabled}, palette.muted);
    SetColors({ImGuiCol_WindowBg}, clear(back));
    SetColors({ImGuiCol_ChildBg, ImGuiCol_ScrollbarBg, ImGuiCol_NavCursor}, 0);
    SetColors({ImGuiCol_PopupBg}, now[custom::kLists]);
    SetColors({ImGuiCol_Border, ImGuiCol_Separator}, palette.line);
    SetColors({ImGuiCol_FrameBg, ImGuiCol_Button}, palette.field);
    SetColors({ImGuiCol_FrameBgHovered, ImGuiCol_ButtonHovered}, palette.fieldHovered);
    SetColors({ImGuiCol_FrameBgActive, ImGuiCol_ButtonActive}, Mix(palette.fieldHovered, text, 0.05f));
    SetColors({ImGuiCol_Header, ImGuiCol_CheckMark}, accent);
    SetColors({ImGuiCol_HeaderHovered, ImGuiCol_HeaderActive}, Mix(accent, IM_COL32_WHITE, 0.1f));
    SetColors({ImGuiCol_SliderGrab, ImGuiCol_ScrollbarGrab}, knob);
    SetColors({ImGuiCol_SliderGrabActive, ImGuiCol_ScrollbarGrabHovered, ImGuiCol_ScrollbarGrabActive}, Mix(knob, text, 0.16f));
    SetColors({ImGuiCol_TextSelectedBg}, ImGui::GetColorU32(accent, 0.45f));
}

static bool SameSizes(const custom::Look& a, const custom::Look& b) {
    return a.font == b.font && a.text == b.text && a.scale == b.scale && a.corners == b.corners && a.edge == b.edge && a.gap == b.gap;
}

void UseTheme(int theme, bool bright) {
    if (theme < 0 || theme >= kThemes) theme = kOriginal;
    bright = bright && theme == kOriginal;
    // Not while a slider is held, as it would move away from the mouse.
    const bool changed = theme == kStandard && !SameSizes(g_look, custom::look) && !ImGui::IsMouseDown(0);
    if (theme == g_theme && bright == g_bright && !changed) {
        if (theme == kStandard) StandardColors();
        return;
    }
    g_theme = theme;
    g_bright = bright;
    g_look = custom::look;
    g_scale = theme == kStandard ? g_base * g_look.scale : g_base;
    if (theme == kStandard) g_fonts[theme] = g_bolds[theme] = g_choices[ImClamp(int(g_look.font), 0, kFonts - 1)];
    palette = bright ? kBright : kPalettes[theme];
    g_regular = g_fonts[theme];
    g_bold = g_bolds[theme];
    ImGui::GetIO().FontDefault = g_regular;
    ImGui::GetStyle() = ImGuiStyle();  // as sizes are multiplied by the scale below
    if (theme == kGamesense) GamesenseStyle();
    else if (theme == kStandard) StandardStyle();
    else if (theme == kClaudeWare) ClaudeWareStyle();
    else OriginalStyle();
}

namespace {

void OriginalStyle() {
    ImGui::StyleColorsDark();
    ImGuiStyle& s = ImGui::GetStyle();
    s.FontSizeBase = 16;
    s.WindowPadding = ImVec2(0, 0);
    s.WindowRounding = 10;
    s.WindowBorderSize = 1;
    s.ChildRounding = 8;
    s.PopupRounding = 6;
    s.PopupBorderSize = 1;
    s.FrameRounding = 5;
    s.GrabRounding = 5;
    s.FramePadding = ImVec2(9, 5);
    s.ItemSpacing = ImVec2(8, 6);
    s.ScrollbarSize = 8;
    s.ScrollbarRounding = 4;
    s.ScaleAllSizes(g_scale);
    s.FontScaleDpi = g_scale;

    SetColors({ImGuiCol_Text}, palette.text);
    SetColors({ImGuiCol_TextDisabled}, palette.muted);
    SetColors({ImGuiCol_WindowBg}, Pick(IM_COL32(8, 9, 15, 252), IM_COL32(242, 245, 250, 253)));
    SetColors({ImGuiCol_ChildBg}, Pick(IM_COL32(3, 16, 32, 255), IM_COL32(253, 254, 255, 255)));
    SetColors({ImGuiCol_PopupBg}, Pick(IM_COL32(4, 16, 31, 254), IM_COL32(253, 254, 255, 254)));
    SetColors({ImGuiCol_Border, ImGuiCol_Separator}, palette.line);
    SetColors({ImGuiCol_FrameBg, ImGuiCol_Button}, palette.field);
    SetColors({ImGuiCol_FrameBgHovered, ImGuiCol_ButtonHovered}, palette.fieldHovered);
    SetColors({ImGuiCol_FrameBgActive, ImGuiCol_ButtonActive}, Pick(IM_COL32(10, 40, 68, 255), IM_COL32(208, 222, 242, 255)));
    SetColors({ImGuiCol_Header}, Pick(IM_COL32(4, 44, 77, 255), IM_COL32(205, 226, 252, 255)));
    SetColors({ImGuiCol_HeaderHovered, ImGuiCol_HeaderActive}, Pick(IM_COL32(6, 54, 93, 255), IM_COL32(190, 217, 251, 255)));
    SetColors({ImGuiCol_ScrollbarBg}, 0);
    SetColors({ImGuiCol_ScrollbarGrab}, Pick(IM_COL32(14, 42, 70, 255), IM_COL32(196, 208, 226, 255)));
    SetColors({ImGuiCol_CheckMark, ImGuiCol_SliderGrab, ImGuiCol_SliderGrabActive}, palette.accent);
    SetColors({ImGuiCol_TextSelectedBg}, IM_COL32(0, 164, 236, 90));
    SetColors({ImGuiCol_NavCursor}, 0);
}

void GamesenseStyle() {
    ImGui::StyleColorsDark();
    ImGuiStyle& s = ImGui::GetStyle();
    s.FontSizeBase = 14;
    s.WindowPadding = ImVec2(0, 0);
    s.WindowBorderSize = 0;
    s.ChildBorderSize = 0;
    s.PopupBorderSize = 1;
    s.FrameBorderSize = 1;
    s.FramePadding = ImVec2(9, 4);
    s.ItemSpacing = ImVec2(8, 5);
    s.ScrollbarSize = 6;
    s.ScrollbarPadding = 0;
    s.ScaleAllSizes(g_scale);
    s.FontScaleDpi = g_scale;

    SetColors({ImGuiCol_Text}, palette.text);
    SetColors({ImGuiCol_TextDisabled}, palette.muted);
    SetColors({ImGuiCol_WindowBg}, IM_COL32(17, 17, 17, 255));
    SetColors({ImGuiCol_ChildBg}, 0);
    SetColors({ImGuiCol_PopupBg}, IM_COL32(28, 28, 28, 255));
    SetColors({ImGuiCol_Border, ImGuiCol_Separator}, IM_COL32(48, 48, 48, 255));
    SetColors({ImGuiCol_FrameBg, ImGuiCol_Button, ImGuiCol_Header}, palette.field);
    SetColors({ImGuiCol_FrameBgHovered, ImGuiCol_ButtonHovered, ImGuiCol_HeaderHovered}, palette.fieldHovered);
    SetColors({ImGuiCol_FrameBgActive, ImGuiCol_ButtonActive, ImGuiCol_HeaderActive}, IM_COL32(28, 28, 28, 255));
    SetColors({ImGuiCol_ScrollbarBg}, IM_COL32(40, 40, 40, 255));
    SetColors({ImGuiCol_ScrollbarGrab}, IM_COL32(65, 65, 65, 255));
    SetColors({ImGuiCol_ScrollbarGrabHovered, ImGuiCol_ScrollbarGrabActive}, IM_COL32(85, 85, 85, 255));
    SetColors({ImGuiCol_CheckMark, ImGuiCol_SliderGrab, ImGuiCol_SliderGrabActive}, palette.accent);
    SetColors({ImGuiCol_TextSelectedBg}, IM_COL32(23, 225, 82, 90));
    SetColors({ImGuiCol_NavCursor}, 0);
}

void StandardStyle() {
    ImGui::StyleColorsDark();
    ImGuiStyle& s = ImGui::GetStyle();
    s.FontSizeBase = g_look.text;
    s.WindowPadding = ImVec2(0, 0);
    s.WindowRounding = g_look.corners * 1.2f;
    s.WindowBorderSize = std::round(g_look.edge);
    s.ChildBorderSize = 0;
    s.PopupRounding = s.FrameRounding = s.GrabRounding = g_look.corners;
    s.GrabMinSize = 9;
    s.FramePadding = ImVec2(6, 3);
    s.ItemSpacing = ImVec2(6, 5);
    s.ScrollbarSize = 8;
    s.ScrollbarRounding = 4;
    const float border = s.WindowBorderSize;
    s.ScaleAllSizes(g_scale);
    s.WindowBorderSize = border;
    s.FontScaleDpi = g_scale;

    StandardColors();
}

}  // namespace

// ---------------------------------------------------------------- sidebar

void Logo(const char* name) {
    ImDrawList* d = ImGui::GetWindowDrawList();
    const ImVec2 at = ImGui::GetCursorScreenPos();
    char text[32];
    size_t n = 0;
    for (; name[n] && n < sizeof(text) - 1; n++) text[n] = char(toupper(name[n]));
    text[n] = 0;
    const float size = Px(30), wide = g_heavy->CalcTextSizeA(size, FLT_MAX, 0, text).x, x = std::floor(at.x + (ImGui::GetContentRegionAvail().x - wide) / 2);
    d->AddText(g_heavy, size, ImVec2(x - Px(1), at.y + Px(1)), ImGui::GetColorU32(palette.accent, 0.75f), text);  // a blue edge
    d->AddText(g_heavy, size, ImVec2(x, at.y), Pick(IM_COL32_WHITE, IM_COL32(18, 32, 58, 255)), text);
    ImGui::Dummy(ImVec2(0, Px(42)));
}

void OriginalBack(float side, float top) {
    ImDrawList* d = ImGui::GetWindowDrawList();
    const ImVec2 at = ImGui::GetWindowPos(), end = at + ImGui::GetWindowSize();
    const float round = Px(10), low = end.y - round;
    // Lighter blue at the top of the sidebar, which fades towards its lower end. The corners are round, the rest between them is not.
    const ImU32 above = Pick(IM_COL32(3, 21, 40, 255), IM_COL32(221, 233, 250, 255)), below = Pick(IM_COL32(2, 11, 22, 255), IM_COL32(234, 240, 249, 255));
    d->AddRectFilled(at, ImVec2(at.x + side, at.y + round), above, round, ImDrawFlags_RoundCornersTopLeft);
    d->AddRectFilledMultiColor(ImVec2(at.x, at.y + round), ImVec2(at.x + side, low), above, above, below, below);
    d->AddRectFilled(ImVec2(at.x, low), ImVec2(at.x + side, end.y), below, round, ImDrawFlags_RoundCornersBottomLeft);
    d->AddLine(ImVec2(at.x + side, at.y), ImVec2(at.x + side, end.y), palette.line);
    d->AddLine(ImVec2(at.x + side, at.y + top), ImVec2(end.x, at.y + top), palette.line);
}

// A snowflake in a circle.
static void Badge(ImDrawList* d, ImVec2 c, float round) {
    d->AddCircleFilled(c, round, Pick(IM_COL32(4, 40, 70, 255), IM_COL32(214, 230, 251, 255)));
    const float one = round / 18, line = std::max(1.5f * one, 1.2f);
    for (int i = 0; i < 6; i++) {
        const float a = float(i) * IM_PI / 3 + IM_PI / 2;
        const ImVec2 way(std::cos(a), std::sin(a)), across(-way.y, way.x), fork = c + way * (7 * one);
        d->AddLine(c, c + way * (11 * one), palette.accent, line);
        for (float k : {-1.0f, 1.0f}) d->AddLine(fork, fork + (way + across * k) * (3 * one), palette.accent, line);
    }
}

// The player's picture, or the snowflake without one.
static void Face(ImDrawList* d, ImVec2 c, float round, ID3D11ShaderResourceView* picture) {
    if (!picture) return Badge(d, c, round);
    const ImVec2 corner(round, round);
    d->AddImageRounded(reinterpret_cast<ImTextureID>(picture), c - corner, c + corner, ImVec2(0, 0), ImVec2(1, 1), IM_COL32_WHITE, round);
    d->AddCircle(c, round, ImGui::GetColorU32(palette.accent, 0.8f), 32, Px(1));
}

void SidebarFoot(const char* name, const char* label, const char* value, ID3D11ShaderResourceView* picture) {
    ImDrawList* d = ImGui::GetWindowDrawList();
    const ImVec2 at = ImGui::GetCursorScreenPos(), c = at + ImVec2(Px(20), Px(20));
    Face(d, c, Px(18), picture);
    const float x = at.x + Px(48), size = ImGui::GetFontSize();
    d->AddText(ImVec2(x, c.y - size - Px(1)), palette.text, name);
    d->AddText(ImVec2(x, c.y + Px(1)), palette.muted, label);
    d->AddText(ImVec2(x + ImGui::CalcTextSize(label).x + Px(4), c.y + Px(1)), palette.accent, value);
    ImGui::Dummy(ImVec2(Px(40), Px(40)));
}

bool BarButton(const char* name, bool disk) {
    const ImVec2 at = ImGui::GetCursorScreenPos(), text = ImGui::CalcTextSize(name, nullptr, true), size(text.x + Px(disk ? 56 : 28), Px(34));
    const bool clicked = ImGui::InvisibleButton(name, size), hovered = ImGui::IsItemHovered();
    ImDrawList* d = ImGui::GetWindowDrawList();
    d->AddRectFilled(at, at + size, hovered ? palette.field : Pick(IM_COL32(5, 10, 19, 255), IM_COL32(253, 254, 255, 255)), Px(5));
    d->AddRect(at, at + size, palette.line, Px(5));
    if (disk) {
        const ImVec2 c = ImFloor(at + ImVec2(Px(23), size.y / 2));
        const float u = Px(1), line = Px(1.5f);
        for (ImVec2 p : {ImVec2(-6, -6), ImVec2(3, -6), ImVec2(6, -3), ImVec2(6, 6), ImVec2(-6, 6)}) d->PathLineTo(c + p * u);
        d->PathStroke(palette.text, ImDrawFlags_Closed, line);
        d->AddRect(c + ImVec2(-3 * u, 1 * u), c + ImVec2(3 * u, 6 * u), palette.text, 0, 0, line);
        d->AddLine(c + ImVec2(-3 * u, -3 * u), c + ImVec2(1.5f * u, -3 * u), palette.text, line);
    }
    d->AddText(ImFloor(at + ImVec2(size.x - text.x - Px(14), (size.y - text.y) / 2)), palette.text, name, ImGui::FindRenderedTextEnd(name));
    return clicked;
}

void BarNote(const char* text, float right) {
    const ImVec2 at = ImGui::GetCursorScreenPos(), size = ImGui::CalcTextSize(text);
    ImGui::GetWindowDrawList()->AddText(ImFloor(at + ImVec2(ImGui::GetContentRegionAvail().x - size.x - right, (Px(34) - size.y) / 2)), palette.muted, text);
    ImGui::Dummy(ImVec2(0, 0));
}

// Bars, a pulse, a clock and a person.
static void WatermarkIcon(ImDrawList* d, int which, ImVec2 c, float size) {
    const ImU32 color = palette.accent;
    const float h = size / 2, line = Px(1.6f);
    if (which == 0) {
        for (int i = 0; i < 4; i++) {
            const float x = c.x - h + size * (i + 0.12f) / 4, tall = size * (0.3f + 0.18f * i);
            d->AddRectFilled(ImVec2(x, c.y + h * 0.8f - tall), ImVec2(x + size * 0.17f, c.y + h * 0.8f), color, Px(1));
        }
    } else if (which == 1) {
        const ImVec2 points[] = {c + ImVec2(-h, 0), c + ImVec2(-h * 0.45f, 0), c + ImVec2(-h * 0.1f, h * 0.75f), c + ImVec2(h * 0.3f, -h * 0.8f), c + ImVec2(h * 0.6f, 0), c + ImVec2(h, 0)};
        d->AddPolyline(points, 6, color, 0, line);
    } else if (which == 2) {
        d->AddCircle(c, h * 0.88f, color, 24, line);
        const ImVec2 hands[] = {c + ImVec2(0, -h * 0.52f), c, c + ImVec2(h * 0.4f, h * 0.2f)};
        d->AddPolyline(hands, 3, color, 0, line);
    } else {
        d->AddCircleFilled(c + ImVec2(0, -h * 0.42f), h * 0.44f, color, 20);
        d->PathArcTo(c + ImVec2(0, h * 0.88f), h * 0.82f, IM_PI, IM_PI * 2, 20);
        d->PathFillConvex(color);
    }
}

void Watermark(const char* name, const char* const* parts, int count, ID3D11ShaderResourceView* picture) {
    ImDrawList* d = ImGui::GetBackgroundDrawList();
    if (Gamesense()) return GamesenseWatermark(d, name, parts, count);
    if (Standard()) return StandardWatermark(d, name, parts, count);
    if (ClaudeWare()) return ClaudeWareWatermark(d, name, parts, count);
    // Letters of the name, then each part with a small picture before it, and a round badge at the end.
    const float size = Px(15), logo = Px(19), gap = Px(14), pad = Px(10), icon = Px(15), after = Px(6), height = Px(32), badge = Px(11);
    const float first = g_heavy->CalcTextSizeA(logo, FLT_MAX, 0, name).x;
    float width = pad + first + gap + badge * 2 + Px(6);
    for (int i = 0; i < count; i++) width += icon + after + g_bold->CalcTextSizeA(size, FLT_MAX, 0, parts[i]).x + gap;
    width = std::ceil(width);
    const ImVec2 at(std::floor(ImGui::GetIO().DisplaySize.x - width - Px(16)), Px(16)), end = at + ImVec2(width, height);
    d->AddRectFilled(at, end, Pick(IM_COL32(4, 17, 32, 235), IM_COL32(236, 242, 251, 240)), Px(6));
    d->AddRect(at, end, Pick(IM_COL32(60, 130, 190, 60), IM_COL32(120, 160, 215, 110)), Px(6));
    float x = at.x + pad;
    const float middle = at.y + height / 2, y = std::floor(middle - size / 2);
    const float top = std::floor(middle - logo / 2);
    d->AddText(g_heavy, logo, ImVec2(x - Px(1), top + Px(1)), ImGui::GetColorU32(palette.accent, 0.75f), name);
    d->AddText(g_heavy, logo, ImVec2(x, top), Pick(IM_COL32_WHITE, IM_COL32(18, 32, 58, 255)), name);
    x += first + gap;
    for (int i = 0; i < count; i++) {
        WatermarkIcon(d, i, ImVec2(x + icon / 2, middle), icon);
        x += icon + after;
        d->AddText(g_bold, size, ImVec2(x, y), Pick(IM_COL32(214, 226, 240, 255), IM_COL32(52, 68, 98, 255)), parts[i]);
        x += g_bold->CalcTextSizeA(size, FLT_MAX, 0, parts[i]).x + gap;
    }
    Face(d, ImVec2(x + badge, middle), badge, picture);
}

void WindowBack(const char* title) {
    if (Gamesense()) GamesenseBack();
    if (Standard()) StandardBack(title);
}

void Title(const char* text) {
    if (Standard()) return;  // it is in the bar at the top
    if (ClaudeWare()) {
        ImGui::PushFont(g_serif, 20);
        ImGui::TextUnformatted(text);
        ImGui::PopFont();
        ImGui::Dummy(ImVec2(0, Px(2)));
        return;
    }
    if (Original()) {
        ImGui::PushFont(g_bold, 16);
        ImGui::TextUnformatted(text);
        ImGui::PopFont();
        ImGui::Dummy(ImVec2(0, Px(2)));
        return;
    }
    if (Gamesense()) {
        ImGui::PushFont(g_bold, 0);
        ImGui::TextUnformatted(text);
        ImGui::PopFont();
        return;
    }
}

void Heading(const char* text) {
    ImGui::Dummy(ImVec2(0, Px(6)));
    ImGui::SetCursorPosX(ImGui::GetCursorPosX() + Px(8));
    ImGui::PushFont(nullptr, 13);
    ImGui::TextDisabled("%s", text);
    ImGui::PopFont();
}

bool NavItem(const char* name, Icon icon, bool selected) {
    ImVec2 at = ImGui::GetCursorScreenPos(), size(ImGui::GetContentRegionAvail().x, Px(29));
    bool clicked = ImGui::InvisibleButton(name, size, kOpensOnDrag);
    float on = Ease(ImGui::GetItemID(), selected ? 1.0f : ImGui::IsItemHovered() ? 0.4f : 0.0f);
    ImDrawList* d = ImGui::GetWindowDrawList();
    d->AddRectFilled(at, at + size, ImGui::GetColorU32(Pick(IM_COL32(4, 52, 92, 255), IM_COL32(190, 217, 251, 255)), on), Px(6));
    DrawIcon(d, icon, at + ImVec2(Px(20), size.y / 2), palette.accent);
    d->AddText(at + ImVec2(Px(40), (size.y - ImGui::GetFontSize()) / 2), Mix(Quiet(), Pick(IM_COL32_WHITE, IM_COL32(18, 32, 58, 255)), selected ? 1.0f : 0.55f + on), name);
    return clicked;
}

// ---------------------------------------------------------------- search

bool IconButton(const char* id, Icon icon) {
    const ImVec2 at = ImGui::GetCursorScreenPos(), size(Px(24), Px(24));
    const bool clicked = ImGui::InvisibleButton(id, size);
    DrawIcon(ImGui::GetWindowDrawList(), icon, at + size * 0.5f, ImGui::IsItemHovered() ? palette.accent : palette.text);
    return clicked;
}

bool ResultRow(const char* name, const char* place, Icon icon, bool selected) {
    const ImVec2 at = ImGui::GetCursorScreenPos(), size(ImGui::GetContentRegionAvail().x, Px(Inline() ? 36 : 28));
    const bool clicked = ImGui::InvisibleButton("row", size);
    ImDrawList* d = ImGui::GetWindowDrawList();
    d->AddRectFilled(at, at + size, selected ? (Original() ? Pick(IM_COL32(4, 52, 92, 255), IM_COL32(190, 217, 251, 255)) : palette.fieldHovered) : ClaudeWare() ? 0 : palette.field, Round(6));
    if (selected && !Original()) d->AddRectFilled(at, at + ImVec2(Px(2), size.y), palette.accent);
    DrawIcon(d, icon, ImFloor(at + ImVec2(Px(20), size.y / 2)), palette.accent);
    const float y = std::floor(at.y + (size.y - ImGui::GetFontSize()) / 2);
    d->AddText(ImVec2(at.x + Px(40), y), palette.text, name);
    d->AddText(ImVec2(std::floor(at.x + size.x - Px(12) - ImGui::CalcTextSize(place).x), y), palette.muted, place);
    return clicked;
}

void Point(const char* card, const char* row, const char* under) {
    snprintf(g_point.card, sizeof(g_point.card), "%s", card);
    snprintf(g_point.row, sizeof(g_point.row), "%s", row ? row : under ? under : "Enabled");
    snprintf(g_point.under, sizeof(g_point.under), "%s", under ? under : "");
    g_point.start = ImGui::GetTime();
    g_point.frames = 0;
    g_point.inCard = g_point.seen = g_point.seenBefore = g_point.found = false;
}

void PointDone() {
    g_point.frames++;
    g_point.seenBefore = g_point.seen;
    g_point.inCard = g_point.seen = g_point.found = false;
}

// ---------------------------------------------------------------- cards

static float g_columnWidth;

// Gamesense fits the cards of a column into the page: the last one is as long as there is room, and the
// longest ones scroll when there is not enough. This goes by the heights of the frame before.
struct Column {
    ImVector<float> needs, seen;
    float room, longest, extra;
};
static Column* g_column;
static float g_room;
static int g_columnIndex;

static float CardGap() { return Px(10); }

static void StartColumn() {
    static std::map<ImGuiID, Column> columns;
    g_column = &columns[ImGui::GetID(g_columnIndex++)];
    Column& c = *g_column;
    c.needs.swap(c.seen);
    c.seen.resize(0);
    const float room = g_room - CardGap() * ImMax(c.needs.Size - 1, 0);
    float all = 0;
    for (float h : c.needs) all += h;
    c.extra = ImMax(0.0f, room - all);
    c.longest = FLT_MAX;
    if (all <= room) return;
    // Shares what the shorter cards leave between the longer ones.
    ImVector<float> sorted = c.needs;
    std::sort(sorted.begin(), sorted.end());
    float left = room;
    for (int i = 0; i < sorted.Size; i++) {
        c.longest = left / float(sorted.Size - i);
        if (sorted[i] > c.longest) break;
        left -= sorted[i];
    }
    c.longest = std::floor(ImMax(c.longest, Px(130)));  // below that the page scrolls instead
}

void BeginCards() {
    if (ClaudeWare() && ImGui::GetCursorPosY() > 0) ImGui::Dummy(ImVec2(0, Px(4)));  // below tabs
    g_columnWidth = std::floor((ImGui::GetContentRegionAvail().x - Px(ClaudeWare() ? 36 : 14)) / 2);
    if (Gamesense()) {
        g_columnWidth = std::floor((ImGui::GetContentRegionAvail().x - Px(20)) / 2);
        g_room = ImGui::GetContentRegionAvail().y;
        g_columnIndex = 0;
        StartColumn();
    }
    ImGui::BeginGroup();
}

void NextColumn() {
    ImGui::EndGroup();
    ImGui::SameLine(0, Px(Gamesense() ? 20 : ClaudeWare() ? 36 : 14));
    if (Gamesense()) StartColumn();
    ImGui::BeginGroup();
}

void EndCards() {
    ImGui::EndGroup();
    g_columnWidth = 0;
    g_column = nullptr;
}

// A box with its title in the upper edge.
static ImVec2 g_cardAt, g_cardSize;
static float* g_cardNeeds;

static void BeginBox(const char* title) {
    char text[64];
    Sentence(title, text, sizeof(text));
    g_cardAt = ImGui::GetCursorScreenPos();
    g_cardNeeds = ImGui::GetStateStorage()->GetFloatRef(ImGui::GetID(title), Px(130));
    float high = *g_cardNeeds;
    if (g_column) {
        const int i = g_column->seen.Size;
        high = ImMin(high, g_column->longest);
        if (i == g_column->needs.Size - 1) high += g_column->extra;
    }
    g_cardSize = ImVec2(g_columnWidth > 0 ? g_columnWidth : ImGui::GetContentRegionAvail().x, std::floor(high));
    ImDrawList* d = ImGui::GetWindowDrawList();
    ImGui::PushFont(g_bold, 0);
    const ImVec2 size = ImGui::CalcTextSize(text), low = g_cardAt + ImVec2(0, std::floor(size.y / 2)), end = g_cardAt + g_cardSize;
    const float from = low.x + Px(14), to = from + size.x + Px(4);
    d->AddRectFilled(low, end, IM_COL32(23, 23, 23, 255));
    for (int i = 0; i < 2; i++) {  // a black edge with a grey one inside
        const ImVec2 a = low + ImVec2(float(i), float(i)), b = end - ImVec2(float(i), float(i));
        const ImU32 color = i ? IM_COL32(40, 40, 40, 255) : IM_COL32(10, 10, 10, 255);
        d->AddRectFilled(a, ImVec2(from - Px(4), a.y + 1), color);
        d->AddRectFilled(ImVec2(to, a.y), ImVec2(b.x, a.y + 1), color);
        d->AddRectFilled(ImVec2(a.x, b.y - 1), b, color);
        d->AddRectFilled(a, ImVec2(a.x + 1, b.y), color);
        d->AddRectFilled(ImVec2(b.x - 1, a.y), b, color);
    }
    Outlined(d, g_bold, ImGui::GetFontSize(), ImVec2(from, g_cardAt.y), palette.text, text);
    ImGui::PopFont();

    const float top = low.y - g_cardAt.y + Px(8);
    ImGui::SetCursorScreenPos(ImVec2(g_cardAt.x + 2, g_cardAt.y + top));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(Px(40), Px(8)));
    ImGui::BeginChild(title, ImVec2(g_cardSize.x - 4, g_cardSize.y - top - 2), ImGuiChildFlags_AlwaysUseWindowPadding);
    ImGui::PopStyleVar();
    KeepWidth(Px(18));  // the left padding has the checkboxes, so there is less at the right
    g_inCard = true;
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(Px(8), Px(3)));
}

static void EndBox() {
    ImGui::PopStyleVar();
    g_inCard = false;
    const float top = ImGui::GetWindowPos().y - g_cardAt.y;
    *g_cardNeeds = std::ceil(ImGui::GetCursorPosY() + top + Px(9));
    if (ImGui::GetScrollY() < ImGui::GetScrollMaxY() - 1) {  // there is more below
        const ImVec2 at = ImGui::GetWindowPos() + ImVec2(ImGui::GetWindowWidth() - Px(16), ImGui::GetWindowHeight() - Px(8));
        ImGui::GetWindowDrawList()->AddTriangleFilled(at - ImVec2(Px(3), 0), at + ImVec2(Px(3), 0), at + ImVec2(0, Px(3)), palette.text);
    }
    ImGui::EndChild();
    if (g_column) g_column->seen.push_back(*g_cardNeeds);
    ImGui::SetCursorScreenPos(g_cardAt);
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(ImGui::GetStyle().ItemSpacing.x, CardGap()));
    ImGui::Dummy(g_cardSize);
    ImGui::PopStyleVar();
}

void BeginCard(const char* title) {
    PointCard(title);
    if (Gamesense()) return BeginBox(title);
    if (Standard()) {  // a line with the title in its middle
        char text[64];
        Sentence(title, text, sizeof(text));
        ImGui::BeginChild(title, ImVec2(g_columnWidth, 0), ImGuiChildFlags_AutoResizeY, ImGuiWindowFlags_NoScrollbar);
        const ImVec2 at = ImGui::GetCursorScreenPos(), size = ImGui::CalcTextSize(text);
        const float room = ImGui::GetContentRegionAvail().x, left = std::floor((room - size.x) / 2), y = at.y + std::floor(size.y / 2);
        ImDrawList* d = ImGui::GetWindowDrawList();
        const ImU32 line = ImGui::GetColorU32(ImGui::ColorConvertFloat4ToU32(ImVec4(fade::Now(custom::look.colors[custom::kLines])[0], fade::Now(custom::look.colors[custom::kLines])[1], fade::Now(custom::look.colors[custom::kLines])[2], 1)), 0.65f);
        d->AddRectFilled(ImVec2(at.x, y), ImVec2(at.x + left - Px(9), y + Px(2)), line);
        d->AddRectFilled(ImVec2(at.x + left + size.x + Px(9), y), ImVec2(at.x + room, y + Px(2)), line);
        d->AddText(ImVec2(at.x + left, at.y), palette.text, text);
        ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(Px(6), Px(custom::look.gap)));
        ImGui::Dummy(ImVec2(0, size.y + Px(2)));
        return;
    }
    if (ClaudeWare()) {  // no box, only a title and a line below it
        char text[64];
        Sentence(title, text, sizeof(text));
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
        ImGui::BeginChild(title, ImVec2(g_columnWidth, 0), ImGuiChildFlags_AutoResizeY, ImGuiWindowFlags_NoScrollbar);
        ImGui::PopStyleVar();
        const ImVec2 at = ImGui::GetCursorScreenPos();
        const float room = ImGui::GetContentRegionAvail().x;
        ImGui::GetWindowDrawList()->AddText(g_serif, Px(21), at, palette.text, text);
        ImGui::GetWindowDrawList()->AddRectFilled(ImVec2(at.x, at.y + Px(27)), ImVec2(at.x + room, at.y + Px(27) + 1), palette.line);
        ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(Px(8), 0));
        ImGui::Dummy(ImVec2(0, Px(32)));
        g_lined = g_button = false;
        g_card = true;
        return;
    }
    // The title is above the card.
    const char* end = ImGui::FindRenderedTextEnd(title);
    ImGui::PushFont(g_bold, 13);
    ImGui::SetCursorPosX(ImGui::GetCursorPosX() + Px(14));
    ImGui::PushStyleColor(ImGuiCol_Text, Pick(IM_COL32(74, 90, 110, 255), IM_COL32(128, 142, 165, 255)));
    ImGui::TextUnformatted(title, end);
    ImGui::PopStyleColor();
    ImGui::PopFont();
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(Px(15), Px(4)));
    ImGui::BeginChild(title, ImVec2(g_columnWidth, 0), ImGuiChildFlags_AutoResizeY | ImGuiChildFlags_Borders | ImGuiChildFlags_AlwaysUseWindowPadding,
                      ImGuiWindowFlags_NoScrollbar);
    ImGui::PopStyleVar();
    g_lined = g_button = false;
    g_card = true;
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(Px(8), Px(0)));
}

void EndCard() {
    if (g_point.inCard && !g_point.found) Show(ImGui::GetCurrentWindow()->Rect(), true);
    g_point.inCard = false;
    if (Gamesense()) return EndBox();
    if (Inline() && g_button) ImGui::Dummy(ImVec2(0, Px(5)));
    ImGui::PopStyleVar();
    ImGui::EndChild();
    ImGui::Dummy(ImVec2(0, Px(ClaudeWare() ? 12 : Original() ? 6 : 4)));
    g_lined = g_button = g_card = false;
}

// ---------------------------------------------------------------- controls

bool Switch(const char* name, bool* on) {
    if (Standard()) {
        Row row(name, 19, 10, Px(23));
        row.box.Min.x -= Px(23);
        const ImVec2 at(row.box.Min.x, row.middle - Px(8)), end = at + ImVec2(Px(16), Px(16));
        const bool clicked = ImGui::InvisibleButton(name, row.box.GetSize());
        if (clicked) *on = !*on;
        ImDrawList* d = ImGui::GetWindowDrawList();
        d->AddRectFilled(at, end, ImGui::GetColorU32(ImGui::IsItemHovered() ? palette.fieldHovered : palette.field), Round(5));
        if (*on) {
            for (ImVec2 p : {ImVec2(3.5f, 8.5f), ImVec2(6.5f, 11.5f), ImVec2(12.5f, 5)}) d->PathLineTo(at + p * (Px(100) / 100));
            d->PathStroke(ImGui::GetColorU32(palette.accent), 0, Px(2));
        }
        return clicked;
    }
    if (Gamesense()) {
        Row row(name, 19, 9, Gutter());
        row.box.Min.x -= Px(20);
        ImGui::SetCursorScreenPos(row.box.Min);
        bool clicked = ImGui::InvisibleButton(name, row.box.GetSize());
        if (clicked) *on = !*on;
        const ImVec2 low(row.box.Min.x, row.middle - Px(4)), high = low + ImVec2(Px(8), Px(8));
        const bool hovered = ImGui::IsItemHovered();
        if (*on) Shaded(ImGui::GetWindowDrawList(), low, high, ImGui::GetColorU32(IM_COL32(40, 238, 100, 255)), ImGui::GetColorU32(IM_COL32(28, 190, 70, 255)));
        else Shaded(ImGui::GetWindowDrawList(), low, high, hovered ? IM_COL32(92, 92, 92, 255) : IM_COL32(76, 76, 76, 255), hovered ? IM_COL32(70, 70, 70, 255) : IM_COL32(52, 52, 52, 255));
        return clicked;
    }
    Row row(name, RowHigh(), RowHigh() / 2);
    bool clicked = ImGui::InvisibleButton(name, row.box.GetSize());
    if (clicked) *on = !*on;
    float t = Ease(row.id, *on ? 1.0f : 0.0f);
    ImDrawList* d = ImGui::GetWindowDrawList();
    row.Text(name, Mix(Quiet(), palette.text, t));
    if (ClaudeWare()) {  // an empty ring, and the sun when it is on
        const ImVec2 c(row.box.Max.x - Px(10), row.middle);
        const bool hovered = ImGui::IsItemHovered();
        if (t < 1) d->AddCircle(c, Px(6.5f), Mix(hovered ? palette.text : palette.muted, palette.field, t), 24, Px(1.4f));
        if (t > 0) DrawSun(d, c, Px(10) * (0.4f + 0.6f * t), t, ImGui::GetColorU32(palette.accent, t));
        return clicked;
    }
    const float w = Px(34), h = Px(18), r = Px(8);
    const ImVec2 at(row.box.Max.x - w, row.middle - h / 2), knob = at + ImVec2(h / 2 + (w - h) * t, h / 2);
    d->AddRectFilled(at, at + ImVec2(w, h), Mix(palette.track, Pick(IM_COL32(3, 28, 50, 255), IM_COL32(168, 206, 252, 255)), t), h / 2);
    Glow(d, knob, r, t);
    d->AddCircleFilled(knob, r, Mix(ImGui::IsItemHovered() ? Pick(IM_COL32(172, 180, 190, 255), IM_COL32(140, 154, 178, 255)) : Pick(IM_COL32(136, 143, 153, 255), IM_COL32(253, 254, 255, 255)), palette.accent, t));
    return clicked;
}

bool Slider(const char* name, float* value, float low, float high, const char* format, bool logarithmic) {
    const bool plain = Gamesense(), standard = Standard(), named = HasName(name);
    // Original has all of it in one line, unless the name is too long for that.
    const float all = ImGui::GetContentRegionAvail().x, from = std::floor(ImMax(all * 0.46f, ImGui::CalcTextSize(name, nullptr, true).x + Px(14))), to = all - Px(66);
    const bool two = to - from < Px(76);
    Row row(name, standard ? (named ? 38 : 21) : !plain ? (two ? 48 : RowHigh()) : named ? 32 : 18, plain || standard ? 8 : two ? 16 : RowHigh() / 2, Gutter(), true);
    ImGui::ItemSize(row.box);
    if (!ImGui::ItemAdd(row.box, row.id)) return false;
    ImGuiContext& g = *ImGui::GetCurrentContext();
    ImRect touch(ImVec2(row.box.Min.x, row.box.Min.y + Px(24)), row.box.Max);
    if (!two) touch = ImRect(ImVec2(row.box.Min.x + from, row.middle - Px(10)), ImVec2(row.box.Min.x + to, row.middle + Px(10)));
    if (plain) touch = ImRect(ImVec2(row.box.Min.x, row.box.Max.y - Px(16)), ImVec2(row.box.Min.x + FieldWidth(row.box), row.box.Max.y - Px(2)));
    if (standard) touch = ImRect(ImVec2(row.box.Min.x, row.box.Max.y - Px(21)), ImVec2(row.box.Min.x + FieldWidth(row.box), row.box.Max.y - Px(1)));
    bool hovered = ImGui::ItemHoverable(touch, row.id, g.LastItemData.ItemFlags);
    if (hovered && ImGui::IsMouseClicked(0, ImGuiInputFlags_None, row.id)) {
        ImGui::SetKeyOwner(ImGuiKey_MouseLeft, row.id);
        ImGui::SetActiveID(row.id, ImGui::GetCurrentWindow());
        ImGui::FocusWindow(ImGui::GetCurrentWindow());
    }
    ImRect grab;
    bool changed = ImGui::SliderBehavior(touch, row.id, ImGuiDataType_Float, value, &low, &high, format,
                                         logarithmic ? ImGuiSliderFlags_Logarithmic : 0, &grab);

    ImDrawList* d = ImGui::GetWindowDrawList();
    if (plain) {
        // The signs at the ends change the last digit that is shown.
        const float step = std::pow(10.0f, -float(ImParseFormatPrecision(format, 0)));
        for (int side = -1; side < 2; side += 2) {
            const float x = side < 0 ? touch.Min.x - Px(6) : touch.Max.x + Px(6), middle = touch.GetCenter().y, u = Px(2);
            const ImRect sign(ImVec2(x - Px(5), touch.Min.y), ImVec2(x + Px(5), touch.Max.y));
            const ImGuiID id = row.id + ImGuiID(side);
            const bool over = ImGui::ItemHoverable(sign, id, g.LastItemData.ItemFlags);
            if (over && ImGui::IsMouseClicked(0, ImGuiInputFlags_Repeat, ImGuiKeyOwner_Any)) {
                *value = ImClamp(std::round(*value / step + float(side)) * step, low, high);
                changed = true;
            }
            const ImU32 color = ImGui::GetColorU32(over ? palette.text : palette.muted);
            d->AddRectFilled(ImVec2(x - u, middle), ImVec2(x + u + 1, middle + 1), color);
            if (side > 0) d->AddRectFilled(ImVec2(x, middle - u), ImVec2(x + 1, middle + u + 1), color);
        }
    }
    if (changed) ImGui::MarkItemEdited(row.id);

    char text[32];
    snprintf(text, sizeof(text), format, *value);
    if (standard) {
        const bool active = g.ActiveId == row.id;
        d->AddRectFilled(touch.Min, touch.Max, ImGui::GetColorU32(active ? ImGuiCol_FrameBgActive : hovered ? ImGuiCol_FrameBgHovered : ImGuiCol_FrameBg), Round(5));
        d->AddRectFilled(grab.Min, grab.Max, ImGui::GetColorU32(active ? ImGuiCol_SliderGrabActive : ImGuiCol_SliderGrab), Round(5));
        d->AddText(ImFloor(touch.GetCenter() - ImGui::CalcTextSize(text) * 0.5f), ImGui::GetColorU32(ImGuiCol_Text), text);
        return changed;
    }
    if (plain) {
        const float room = touch.GetWidth() - grab.GetWidth();
        const float t = room > 0 ? ImSaturate((grab.Min.x - touch.Min.x) / room) : 0, y = touch.GetCenter().y;
        const ImVec2 low_(touch.Min.x, y - Px(3)), high_(touch.Max.x, y + Px(3));
        const float x = std::floor(ImLerp(low_.x, high_.x, t));
        Shaded(d, low_, high_, IM_COL32(52, 52, 52, 255), IM_COL32(70, 70, 70, 255));
        if (x > low_.x) d->AddRectFilledMultiColor(low_, ImVec2(x, high_.y), IM_COL32(23, 237, 90, 255), IM_COL32(23, 237, 90, 255), IM_COL32(28, 196, 70, 255), IM_COL32(28, 196, 70, 255));
        const float size = Px(13), wide = g_bold->CalcTextSizeA(size, FLT_MAX, 0, text).x;
        Outlined(d, g_bold, size, ImFloor(ImVec2(ImMax(x - wide / 2, low_.x), y - Px(4))), IM_COL32(235, 235, 235, 255), text);
        return changed;
    }
    ImVec2 size = ImGui::CalcTextSize(text);
    d->AddText(ImVec2(row.box.Max.x - size.x, row.middle - size.y / 2), Quiet(), text);
    // The knob moves from one end to the other, although the grab of ImGui stops earlier.
    float room = touch.GetWidth() - grab.GetWidth();
    float t = room > 0 ? ImSaturate((grab.Min.x - touch.Min.x) / room) : 0, r = Px(6);
    float y = two ? touch.Min.y + Px(9) : row.middle, left = touch.Min.x + r, right = touch.Max.x - r, x = ImLerp(left, right, t);
    d->AddRectFilled(ImVec2(touch.Min.x, y - Px(2)), ImVec2(touch.Max.x, y + Px(2)), ClaudeWare() ? palette.track : Pick(IM_COL32(8, 26, 46, 255), palette.track), Px(2));
    d->AddRectFilled(ImVec2(touch.Min.x, y - Px(2)), ImVec2(x, y + Px(2)), ClaudeWare() ? palette.accent : Pick(IM_COL32(0, 116, 184, 255), IM_COL32(110, 172, 248, 255)), Px(2));
    if (ClaudeWare()) d->AddCircleFilled(ImVec2(x, y), r + Px(2), ImGui::GetColorU32(ImGuiCol_WindowBg));
    d->AddCircleFilled(ImVec2(x, y), hovered || g.ActiveId == row.id ? r + Px(1) : r, ClaudeWare() ? palette.accent : Pick(IM_COL32(38, 138, 255, 255), palette.accent));
    return changed;
}

bool fadesChanged;
static const float* g_dragged;  // the color that was dragged last

static ImU32 Shown(const float* rgb) {
    const float* now = fade::Now(rgb);
    return ImGui::ColorConvertFloat4ToU32(ImVec4(now[0], now[1], now[2], 1));
}

bool Color(const char* name, float* rgb) {
    fade::Fade* fades = fade::Of(rgb);
    const bool plain = Gamesense(), standard = Standard(), inCard = g_inCard;
    Row row(name, plain || standard ? 19 : RowHigh(), plain ? 9 : standard ? 10 : RowHigh() / 2, standard ? Px(23) : Gutter());
    if (standard) row.box.Min.x -= Px(23);
    ImGui::PushID(name);
    float w = Px(plain ? 18 : standard ? 16 : 32), h = Px(plain ? 9 : standard ? 16 : 18);
    ImVec2 at(standard ? row.box.Min.x : row.box.Max.x - w, row.middle - h / 2);
    bool clicked = ImGui::InvisibleButton("row", row.box.GetSize());
    bool changed = false;
    // Any color can be dragged onto any other. The format is ImGui's own, so its picker understands it too.
    static ImGuiID dragged;
    ImGuiID id = ImGui::GetItemID();
    if (ImGui::IsItemActivated()) dragged = 0;
    if (ImGui::BeginDragDropSource(ImGuiDragDropFlags_SourceNoPreviewTooltip)) {
        ImGui::SetDragDropPayload(IMGUI_PAYLOAD_TYPE_COLOR_3F, rgb, 3 * sizeof(float), ImGuiCond_Once);
        dragged = id;
        g_dragged = rgb;
        ImGui::EndDragDropSource();
    }
    if (dragged == id) clicked = false;  // let go on itself
    bool target = false;
    if (dragged != id && ImGui::BeginDragDropTarget()) {
        if (const ImGuiPayload* p = ImGui::AcceptDragDropPayload(IMGUI_PAYLOAD_TYPE_COLOR_3F, ImGuiDragDropFlags_AcceptBeforeDelivery | ImGuiDragDropFlags_AcceptNoDrawDefaultRect)) {
            target = true;
            if (p->IsDelivery()) {
                memcpy(rgb, p->Data, 3 * sizeof(float));
                const fade::Fade* from = fade::Of(g_dragged);
                if (fades && from) {
                    *fades = *from;
                    fadesChanged = true;
                }
                changed = true;
            }
        }
        ImGui::EndDragDropTarget();
    }
    ImDrawList* d = ImGui::GetWindowDrawList();
    if (plain) Shaded(d, at, at + ImVec2(w, h), Shown(rgb), Mix(Shown(rgb), IM_COL32_BLACK, 0.3f));
    else d->AddRectFilled(at, at + ImVec2(w, h), Shown(rgb), Round(5));
    if (!plain || ImGui::IsItemHovered()) d->AddRect(at, at + ImVec2(w, h), ImGui::IsItemHovered() ? palette.accent : ClaudeWare() || Standard() || g_bright ? ImGui::GetColorU32(palette.text, 0.25f) : IM_COL32(255, 255, 255, 40), Round(5));
    if (target) d->AddRect(at - ImVec2(Px(3), Px(3)), at + ImVec2(w + Px(3), h + Px(3)), palette.text, Round(7), 0, Px(1.5f));
    if (clicked) ImGui::OpenPopup("picker");
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(Px(10), Px(10)));
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(Px(8), Px(6)));
    if (ImGui::BeginPopup("picker")) {
        g_inCard = false;
        bool rainbow = fades && fades->on;
        ImGui::BeginDisabled(rainbow);  // the rainbow is shown instead of the chosen color
        ImGui::SetNextItemWidth(Px(210));
        changed = ImGui::ColorPicker3("##color", rgb, ImGuiColorEditFlags_NoSidePreview | ImGuiColorEditFlags_NoLabel | ImGuiColorEditFlags_DisplayRGB |
                                                          ImGuiColorEditFlags_DisplayHex);
        ImGui::EndDisabled();
        if (fades) {
            fadesChanged |= Switch("Rainbow fade", &fades->on);
            fadesChanged |= Slider("One round", &fades->seconds, 1, 60, "%.1f s", true);
        }
        g_inCard = inCard;
        ImGui::EndPopup();
    }
    ImGui::PopStyleVar(2);
    ImGui::PopID();
    return changed;
}

void DraggedColor() {
    const ImGuiPayload* p = ImGui::GetDragDropPayload();
    if (!p || !g_dragged || !p->IsDataType(IMGUI_PAYLOAD_TYPE_COLOR_3F)) return;
    ImVec2 at = ImGui::GetIO().MousePos + ImVec2(Px(12), Px(10)), size(Px(32), Px(18));
    ImDrawList* d = ImGui::GetForegroundDrawList();
    d->AddRectFilled(at, at + size, Shown(g_dragged), Round(5));
    d->AddRect(at, at + size, IM_COL32_WHITE, Round(5), 0, Px(1.5f));
}

// Rows have room above their names, and other things get it here when they are the first ones.
static void FirstOfCard() {
    ImGui::SetCursorPosY(ImGui::GetCursorPosY() + Px(6));
    g_lined = true;
}

bool BeginList(const char* id, const char* shown) {
    if (g_card && !g_lined) FirstOfCard();
    if (Gamesense()) {
        const float wide = ImGui::CalcItemWidth(), high = ImGui::GetFrameHeight();
        const ImVec2 at = ImGui::GetCursorScreenPos();
        const bool hovered = ImGui::IsMouseHoveringRect(at, at + ImVec2(wide, high)) && ImGui::IsWindowHovered();
        ImDrawList* d = ImGui::GetWindowDrawList();
        Shaded(d, at + ImVec2(1, 1), at + ImVec2(wide - 1, high - 1), hovered ? IM_COL32(41, 41, 41, 255) : IM_COL32(31, 31, 31, 255), hovered ? IM_COL32(45, 45, 45, 255) : IM_COL32(36, 36, 36, 255));
        const ImVec2 tip = at + ImVec2(wide - Px(11), std::floor(high / 2) + Px(2));
        ImGui::SetNextWindowSizeConstraints(ImVec2(wide, 0), ImVec2(FLT_MAX, FLT_MAX));
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(Px(9), Px(6)));
        ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(Px(8), Px(7)));
        ImGui::PushStyleVar(ImGuiStyleVar_FrameBorderSize, 0);
        for (ImGuiCol c : {ImGuiCol_FrameBg, ImGuiCol_FrameBgHovered}) ImGui::PushStyleColor(c, 0);
        ImGui::PushStyleColor(ImGuiCol_Text, IM_COL32(152, 152, 152, 255));
        const bool open = ImGui::BeginCombo(id, shown, ImGuiComboFlags_NoArrowButton | ImGuiComboFlags_HeightLarge);
        ImGui::PopStyleColor(3);
        ImGui::PopStyleVar();
        if (!open) ImGui::PopStyleVar(2);
        d->AddTriangleFilled(tip - ImVec2(Px(3), Px(3)), tip + ImVec2(Px(3), -Px(3)), tip, IM_COL32(152, 152, 152, 255));
        return open;
    }
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(Px(9), Px(8)));
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(Px(8), Px(8)));
    if (Standard()) ImGui::PushStyleColor(ImGuiCol_Header, palette.accent);
    const ImVec2 corner = ImGui::GetCursorScreenPos() + ImVec2(ImMin(ImGui::CalcItemWidth(), ImGui::GetContentRegionAvail().x), std::floor(ImGui::GetFrameHeight() / 2));
    if (Inline()) ImGui::SetNextItemWidth(corner.x - ImGui::GetCursorScreenPos().x);
    ImDrawList* d = ImGui::GetWindowDrawList();
    const bool open = ImGui::BeginCombo(id, shown, ImGuiComboFlags_HeightLarge | (Inline() ? ImGuiComboFlags_NoArrowButton : 0));
    if (Inline()) {
        for (ImVec2 p : {ImVec2(-19, -2), ImVec2(-15, 2), ImVec2(-11, -2)}) d->PathLineTo(corner + p * (Px(100) / 100));
        d->PathStroke(Quiet(), 0, Px(1.5f));
    }
    if (Standard()) ImGui::PopStyleColor();
    if (!open) ImGui::PopStyleVar(2);
    return open;
}

bool ListItem(const char* name, bool selected) {
    if (!Gamesense()) return ImGui::Selectable(name, selected) && !selected;
    ImGui::PushStyleColor(ImGuiCol_Header, 0);
    ImGui::PushStyleColor(ImGuiCol_Text, selected ? palette.accent : palette.text);
    ImGui::PushFont(selected ? g_bold : nullptr, 0);
    const bool clicked = ImGui::Selectable(name, selected);
    ImGui::PopFont();
    ImGui::PopStyleColor(2);
    return clicked && !selected;
}

void EndList() {
    ImGui::EndCombo();
    ImGui::PopStyleVar(2);
}

bool Choice(const char* name, int* value, const char* const* names, int count) {
    const bool plain = Gamesense() || Standard();
    const float above = plain && HasName(name) ? (Standard() ? 16 : 18) : 1;
    Row row(name, plain ? above + (Standard() ? 23 : 26) : RowHigh(), plain ? 8 : RowHigh() / 2, 0, true);
    ImGui::PushID(name);
    float w = plain ? FieldWidth(row.box) : std::floor(row.box.GetWidth() * 0.52f);
    ImVec2 next = ImGui::GetCursorScreenPos();
    if (plain) ImGui::SetCursorScreenPos(row.box.Min + ImVec2(0, Px(above)));
    else ImGui::SetCursorScreenPos(ImVec2(row.box.Max.x - w, row.middle - ImGui::GetFrameHeight() / 2));
    ImGui::SetNextItemWidth(w);
    bool changed = false;
    if (BeginList("##value", names[*value])) {
        for (int i = 0; i < count; i++) {
            if (ListItem(names[i], i == *value)) {
                *value = i;
                changed = true;
            }
        }
        EndList();
    }
    ImGui::SetCursorScreenPos(next);
    ImGui::Dummy(row.box.GetSize());
    ImGui::PopID();
    return changed;
}

bool Tabs(const char* const* names, const bool* marked, int count, int* value) {
    ImVec2 at = ImGui::GetCursorScreenPos(), size(ImGui::GetContentRegionAvail().x, Px(Gamesense() ? 24 : Standard() ? 21 : ClaudeWare() ? 30 : 32));
    ImDrawList* d = ImGui::GetWindowDrawList();
    if (Gamesense()) Shaded(d, at + ImVec2(1, 1), at + size - ImVec2(1, 1), IM_COL32(31, 31, 31, 255), IM_COL32(36, 36, 36, 255));
    else if (ClaudeWare()) d->AddRectFilled(at + ImVec2(0, size.y - 1), at + size, palette.line);
    else d->AddRectFilled(at, at + size, ImGui::GetColorU32(ImGuiCol_FrameBg), Round(6));
    bool changed = false;
    for (int i = 0; i < count; i++) {
        ImVec2 low(at.x + std::floor(size.x * i / count), at.y), high(at.x + std::floor(size.x * (i + 1) / count), at.y + size.y);
        ImGui::SetCursorScreenPos(low);
        if (ImGui::InvisibleButton(names[i], high - low, kOpensOnDrag) && *value != i) {
            *value = i;
            changed = true;
        }
        bool selected = *value == i;
        if (selected && Gamesense()) {
            Shaded(d, low + ImVec2(1, 1), high - ImVec2(1, 1), IM_COL32(48, 48, 48, 255), IM_COL32(42, 42, 42, 255));
            d->AddRectFilled(ImVec2(low.x + 1, high.y - 1 - Px(1)), high - ImVec2(1, 1), palette.accent);
        } else if (selected && ClaudeWare()) {
            d->AddRectFilled(ImVec2(low.x, high.y - Px(2)), high, palette.accent);
        } else if (selected) d->AddRectFilled(low, high, Standard() ? palette.accent : Pick(IM_COL32(4, 72, 124, 255), palette.accent), Round(6));
        ImVec2 text = ImGui::CalcTextSize(names[i]);
        float dot = marked[i] ? Px(11) : 0, x = std::floor((low.x + high.x - text.x - dot) / 2);
        if (marked[i]) d->AddCircleFilled(ImVec2(x + Px(3), (low.y + high.y) / 2), Px(2.5f), selected && !Gamesense() && !ClaudeWare() ? IM_COL32_WHITE : ImGui::GetColorU32(palette.accent));
        d->AddText(ImVec2(x + dot, std::floor((low.y + high.y - text.y) / 2)), selected ? (ClaudeWare() || Standard() ? palette.text : IM_COL32_WHITE) : ImGui::GetColorU32(ImGui::IsItemHovered() ? palette.text : palette.muted), names[i]);
    }
    ImGui::SetCursorScreenPos(at);
    ImGui::Dummy(size + ImVec2(0, ClaudeWare() ? Px(6) : Original() ? Px(4) : 0));
    return changed;
}

bool KeyButton(const char* name, const char* key, bool waits) {
    if (Standard()) {  // the key, and its name at the right
        char label[64];
        snprintf(label, sizeof(label), "%s###%s", waits ? "Press a key..." : key, name);
        const bool clicked = Button(label, waits, Px(110));
        PointAt(name, ImRect(ImGui::GetItemRectMin(), ImGui::GetItemRectMax()));
        ImGui::SameLine(0, Px(7));
        ImGui::AlignTextToFramePadding();
        ImGui::TextUnformatted(name, ImGui::FindRenderedTextEnd(name));
        return clicked;
    }
    if (Gamesense()) {  // a small [KEY] at the right
        Row row(name, 19, 9, Gutter());
        const bool clicked = ImGui::InvisibleButton(name, row.box.GetSize());
        char label[64];
        snprintf(label, sizeof(label), "[%s]", waits ? "press a key" : key);
        const float size = Px(11), wide = g_regular->CalcTextSizeA(size, FLT_MAX, 0, label).x;
        ImGui::GetWindowDrawList()->AddText(g_regular, size, ImFloor(ImVec2(row.box.Max.x - wide, row.middle - size / 2)),
                                            waits ? palette.accent : ImGui::GetColorU32(ImGui::IsItemHovered() ? palette.text : palette.muted), label);
        return clicked;
    }
    Row row(name, RowHigh(), RowHigh() / 2);
    ImGui::PushID(name);
    float w = std::floor(row.box.GetWidth() * 0.52f);
    ImVec2 next = ImGui::GetCursorScreenPos();
    ImGui::SetCursorScreenPos(ImVec2(row.box.Max.x - w, row.middle - ImGui::GetFrameHeight() / 2));
    char label[64];
    snprintf(label, sizeof(label), "%s###key", waits ? "Press a key..." : key);
    bool clicked = Button(label, waits, w);
    ImGui::SetCursorScreenPos(next);
    ImGui::Dummy(row.box.GetSize());
    ImGui::PopID();
    return clicked;
}

static bool PlainButton(const char* name, bool primary, float width) {
    if (Gamesense()) {
        ImGui::PushFont(g_bold, 13);
        const ImVec2 text = ImGui::CalcTextSize(name, nullptr, true), at = ImGui::GetCursorScreenPos();
        const ImVec2 size(width > 0 ? width : ImMin(text.x + Px(24), ImMax(ImGui::GetContentRegionAvail().x, text.x + Px(8))), Px(24));
        const bool clicked = ImGui::InvisibleButton(name, size), hovered = ImGui::IsItemHovered();
        const int light = ImGui::IsItemActive() ? 24 : hovered ? 44 : 35;
        ImDrawList* d = ImGui::GetWindowDrawList();
        d->AddRectFilled(at, at + size, IM_COL32(12, 12, 12, 255));
        d->AddRectFilled(at + ImVec2(1, 1), at + size - ImVec2(1, 1), IM_COL32(50, 50, 50, 255));
        const ImU32 top = IM_COL32(light, light, light, 255), bottom = IM_COL32(light - 6, light - 6, light - 6, 255);
        d->AddRectFilledMultiColor(at + ImVec2(2, 2), at + size - ImVec2(2, 2), top, top, bottom, bottom);
        d->AddText(ImFloor(at + (size - text) * 0.5f), ImGui::GetColorU32(primary ? palette.accent : palette.text), name, ImGui::FindRenderedTextEnd(name));
        ImGui::PopFont();
        return clicked;
    }
    if (primary) {
        const bool standard = Standard();
        ImGui::PushStyleColor(ImGuiCol_Button, standard ? palette.accent : Pick(IM_COL32(3, 78, 134, 255), palette.accent));
        ImGui::PushStyleColor(ImGuiCol_ButtonHovered, standard ? Mix(palette.accent, IM_COL32_WHITE, 0.1f) : Pick(IM_COL32(4, 98, 166, 255), IM_COL32(58, 146, 248, 255)));
        ImGui::PushStyleColor(ImGuiCol_ButtonActive, standard ? Mix(palette.accent, IM_COL32_BLACK, 0.15f) : Pick(IM_COL32(3, 66, 114, 255), IM_COL32(20, 108, 214, 255)));
    }
    if (primary && ClaudeWare()) {
        ImGui::PopStyleColor(3);
        const ImU32 clay[] = {IM_COL32(190, 84, 48, 255), IM_COL32(204, 98, 60, 255), IM_COL32(168, 72, 40, 255)};
        for (int i = 0; i < 3; i++) ImGui::PushStyleColor(ImGuiCol_Button + i, clay[i]);
        ImGui::PushStyleColor(ImGuiCol_Text, IM_COL32(255, 250, 242, 255));
    }
    const bool white = primary && Original();
    if (white) ImGui::PushStyleColor(ImGuiCol_Text, Pick(palette.text, IM_COL32_WHITE));
    const bool room = g_card;  // rows have no gaps, so the buttons bring theirs
    if (room) ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(Px(8), Px(5)));
    if (room && !g_lined) FirstOfCard();
    bool clicked = ImGui::Button(name, ImVec2(width, 0));
    if (room) ImGui::PopStyleVar();
    g_button = true;
    if (primary) ImGui::PopStyleColor(ClaudeWare() || white ? 4 : 3);
    return clicked;
}

bool Button(const char* name, bool primary, float width) {
    const bool clicked = PlainButton(name, primary, width);
    PointAt(name, ImRect(ImGui::GetItemRectMin(), ImGui::GetItemRectMax()));
    return clicked;
}

void Tip(const char* text) {
    if (!ImGui::IsItemHovered()) return;
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(Px(10), Px(7)));
    ImGui::SetTooltip("%s", text);
    ImGui::PopStyleVar();
}

void Hint(const char* format, ...) {
    va_list args;
    va_start(args, format);
    if (Inline()) ImGui::Dummy(ImVec2(0, Px(3))), g_lined = true, g_button = false;
    ImGui::PushStyleColor(ImGuiCol_Text, palette.muted);
    ImGui::PushFont(nullptr, Gamesense() ? 12.0f : Standard() ? 13.5f : 14.0f);
    ImGui::PushTextWrapPos(0);
    ImGui::TextV(format, args);
    ImGui::PopTextWrapPos();
    if (Inline()) ImGui::Dummy(ImVec2(0, Px(7)));
    ImGui::PopFont();
    ImGui::PopStyleColor();
    va_end(args);
}

}  // namespace ui

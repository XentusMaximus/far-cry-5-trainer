#define IMGUI_DEFINE_MATH_OPERATORS
#include "widgets.h"
#include "imgui_internal.h"

#include <cmath>
#include <initializer_list>

// What only the theme ClaudeWare has. It looks like a page of a book: paper while the sun is up in the
// game, ink at night. Its sign is the sun, or the moon, and every switch that is on is a small sun.
namespace ui {
namespace {

float g_day;  // 1 is paper, 0 is ink
bool g_followed;

const Palette kInk = {IM_COL32(224, 126, 88, 255), IM_COL32(238, 232, 219, 255), IM_COL32(150, 142, 127, 255), IM_COL32(66, 62, 55, 255), IM_COL32(54, 51, 46, 255),
                      IM_COL32(43, 40, 36, 255), IM_COL32(56, 52, 47, 255), IM_COL32(94, 55, 39, 255),
                      IM_COL32(22, 21, 19, 255), IM_COL32(120, 112, 98, 255), IM_COL32(68, 63, 55, 255), IM_COL32(22, 21, 19, 245), IM_COL32(150, 142, 127, 45), IM_COL32(38, 34, 30, 255)};
const Palette kPaper = {IM_COL32(190, 84, 48, 255), IM_COL32(45, 41, 36, 255), IM_COL32(122, 113, 99, 255), IM_COL32(207, 198, 181, 255), IM_COL32(218, 210, 194, 255),
                        IM_COL32(231, 224, 210, 255), IM_COL32(221, 212, 195, 255), IM_COL32(238, 199, 178, 255),
                        IM_COL32(38, 35, 31, 255), IM_COL32(150, 140, 122, 255), IM_COL32(84, 77, 67, 255), IM_COL32(38, 35, 31, 245), IM_COL32(170, 160, 142, 45), IM_COL32(60, 54, 47, 255)};
const ImU32 kInkBack = IM_COL32(31, 29, 26, 253), kPaperBack = IM_COL32(244, 239, 229, 253);

ImU32 Between(ImU32 ink, ImU32 paper) {
    return ImGui::ColorConvertFloat4ToU32(ImLerp(ImGui::ColorConvertU32ToFloat4(ink), ImGui::ColorConvertU32ToFloat4(paper), g_day));
}

void Colors() {
    ImU32* now = &palette.accent;
    const ImU32 *ink = &kInk.accent, *paper = &kPaper.accent;
    for (size_t i = 0; i < sizeof(Palette) / sizeof(ImU32); i++) now[i] = Between(ink[i], paper[i]);
    auto set = [](std::initializer_list<ImGuiCol> which, ImU32 color) { for (ImGuiCol c : which) ImGui::GetStyle().Colors[c] = ImGui::ColorConvertU32ToFloat4(color); };
    const ImU32 clear = 0, lit = ImGui::GetColorU32(palette.accent, 0.35f);
    set({ImGuiCol_Text}, palette.text);
    set({ImGuiCol_TextDisabled}, palette.muted);
    set({ImGuiCol_WindowBg}, Between(kInkBack, kPaperBack));
    set({ImGuiCol_PopupBg}, Between(IM_COL32(38, 36, 32, 254), IM_COL32(250, 247, 240, 254)));
    set({ImGuiCol_ChildBg, ImGuiCol_ScrollbarBg, ImGuiCol_NavCursor}, clear);
    set({ImGuiCol_Border, ImGuiCol_Separator}, palette.line);
    set({ImGuiCol_FrameBg, ImGuiCol_Button}, palette.field);
    set({ImGuiCol_FrameBgHovered, ImGuiCol_ButtonHovered, ImGuiCol_HeaderHovered, ImGuiCol_HeaderActive}, palette.fieldHovered);
    set({ImGuiCol_FrameBgActive, ImGuiCol_ButtonActive, ImGuiCol_ScrollbarGrab}, palette.track);
    set({ImGuiCol_Header}, palette.lit);
    set({ImGuiCol_ScrollbarGrabHovered, ImGuiCol_ScrollbarGrabActive}, palette.muted);
    set({ImGuiCol_CheckMark, ImGuiCol_SliderGrab, ImGuiCol_SliderGrabActive}, palette.accent);
    set({ImGuiCol_TextSelectedBg}, lit);
}

}  // namespace

void ClaudeWareStyle() {
    ImGui::StyleColorsDark();
    ImGuiStyle& s = ImGui::GetStyle();
    s.FontSizeBase = 16;
    s.WindowPadding = ImVec2(0, 0);
    s.WindowRounding = 14;
    s.WindowBorderSize = 1;
    s.ChildBorderSize = 0;
    s.PopupRounding = 8;
    s.PopupBorderSize = 1;
    s.FrameRounding = 7;
    s.GrabRounding = 7;
    s.FramePadding = ImVec2(10, 4);
    s.ItemSpacing = ImVec2(8, 6);
    s.ScrollbarSize = 7;
    s.ScrollbarRounding = 4;
    s.ScaleAllSizes(Px(100) / 100);
    s.FontScaleDpi = Px(100) / 100;
    Colors();
}

void FollowLight(int choice, float hour) {
    const float goal = choice == kAlwaysPaper || (choice == kGameLight && hour >= 6 && hour < 20) ? 1.0f : 0.0f;
    const float step = g_followed ? ImGui::GetIO().DeltaTime * 2 : 1;
    g_followed = true;
    if (g_day == goal) return;
    g_day = goal > g_day ? ImMin(goal, g_day + step) : ImMax(goal, g_day - step);
    if (ClaudeWare()) Colors();
}
bool IsPaper() { return g_day > 0.5f; }

void DrawSun(ImDrawList* d, ImVec2 c, float round, float rays, ImU32 color) {
    d->AddCircleFilled(c, round * 0.55f, color, 32);
    for (int i = 0; rays > 0.02f && i < 8; i++) {
        const float a = float(i) * IM_PI / 4 + IM_PI / 8;
        const ImVec2 way(std::cos(a), std::sin(a));
        d->AddLine(c + way * (round * 0.76f), c + way * (round * (0.76f + 0.26f * rays)), color, ImMax(round * 0.17f, 1.0f));
    }
}

// The sun, or the moon in ink, with a soft turn from one to the other.
void DrawSky(ImDrawList* d, ImVec2 c, float round, ImU32 back) {
    if (g_day > 0) DrawSun(d, c, round, g_day, palette.accent);
    if (g_day >= 1) return;
    const float r = round * ImLerp(0.8f, 0.55f, g_day);
    d->AddCircleFilled(c, r, palette.accent, 40);
    d->AddCircleFilled(c + ImVec2(r, -r) * (0.42f + 1.2f * g_day), r * 0.9f, back, 40);
}

bool Wordmark(const char* name, const char* below) {
    ImDrawList* d = ImGui::GetWindowDrawList();
    const ImVec2 at = ImGui::GetCursorScreenPos(), size(ImGui::GetContentRegionAvail().x, Px(48));
    const bool clicked = ImGui::InvisibleButton("wordmark", size);
    DrawSky(d, at + ImVec2(Px(16), Px(20)), Px(ImGui::IsItemHovered() ? 17 : 16), ImGui::GetColorU32(ImGuiCol_WindowBg) | IM_COL32_A_MASK);
    d->AddText(Serif(), Px(27), at + ImVec2(Px(40), Px(1)), palette.text, name);
    d->AddText(ImGui::GetFont(), Px(13), at + ImVec2(Px(41), Px(30)), palette.muted, below);
    return clicked;
}

void PageHead(const char* name, const char* about) {
    ImDrawList* d = ImGui::GetWindowDrawList();
    const ImVec2 at = ImGui::GetCursorScreenPos();
    d->AddText(Serif(), Px(34), at - ImVec2(Px(1), Px(4)), palette.text, name);
    d->AddText(at + ImVec2(0, Px(35)), palette.muted, about);
}

bool TextItem(const char* name, bool selected) {
    const ImVec2 at = ImGui::GetCursorScreenPos(), size(ImGui::GetContentRegionAvail().x, Px(25));
    const bool clicked = ImGui::InvisibleButton(name, size, ImGuiButtonFlags_PressedOnClickRelease | ImGuiButtonFlags_PressedOnDragDropHold);
    ImDrawList* d = ImGui::GetWindowDrawList();
    float* y = ImGui::GetStateStorage()->GetFloatRef(ImGui::GetID("sun"), -1);
    if (selected) {  // the sun glides to the page
        const float goal = at.y - ImGui::GetWindowPos().y + size.y / 2;
        *y = *y < 0 || std::fabs(goal - *y) < 0.5f ? goal : *y + (goal - *y) * ImMin(1.0f, ImGui::GetIO().DeltaTime * 16);
        DrawSun(d, ImVec2(at.x + Px(16), ImGui::GetWindowPos().y + *y), Px(7.5f), 1, palette.accent);
    }
    const ImU32 color = selected || ImGui::IsItemHovered() ? palette.text : ImGui::GetColorU32(ImLerp(ImGui::ColorConvertU32ToFloat4(palette.muted), ImGui::ColorConvertU32ToFloat4(palette.text), 0.45f));
    d->AddText(selected ? Bold() : ImGui::GetFont(), ImGui::GetFontSize(), ImFloor(at + ImVec2(Px(40), (size.y - ImGui::GetFontSize()) / 2)), color, name);
    return clicked;
}

void TextGroup(const char* name) {
    ImGui::Dummy(ImVec2(0, Px(13)));
    ImGui::GetWindowDrawList()->AddText(Serif(), Px(16), ImGui::GetCursorScreenPos() + ImVec2(Px(40), 0), palette.accent, name);
    ImGui::Dummy(ImVec2(0, Px(20)));
}

bool LinkText(const char* name) {
    const ImVec2 at = ImGui::GetCursorScreenPos(), size = ImGui::CalcTextSize(name);
    const bool clicked = ImGui::InvisibleButton(name, size), hovered = ImGui::IsItemHovered();
    ImDrawList* d = ImGui::GetWindowDrawList();
    d->AddText(at, hovered ? palette.accent : palette.text, name);
    if (hovered) d->AddLine(at + ImVec2(0, size.y), at + size, palette.accent), ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
    return clicked;
}

void ClaudeWareWatermark(ImDrawList* d, const char* name, const char* const* parts, int count) {
    ImFont* font = ImGui::GetIO().FontDefault;
    const float size = Px(15), title = Px(19), pad = Px(12), gap = Px(16), height = Px(34);
    const float first = Px(26) + Serif()->CalcTextSizeA(title, FLT_MAX, 0, name).x;
    float width = pad * 2 + first;
    for (int i = 0; i < count; i++) width += gap + font->CalcTextSizeA(size, FLT_MAX, 0, parts[i]).x;
    width = std::ceil(width);
    const ImVec2 at(std::floor(ImGui::GetIO().DisplaySize.x - width - Px(16)), Px(16)), end = at + ImVec2(width, height);
    const ImU32 back = ImGui::GetColorU32(ImGuiCol_WindowBg) | IM_COL32_A_MASK;
    d->AddRectFilled(at, end, back, Px(10));
    d->AddRect(at, end, palette.line, Px(10));
    DrawSky(d, at + ImVec2(pad + Px(9), height / 2), Px(10), back);
    d->AddText(Serif(), title, ImFloor(ImVec2(at.x + pad + Px(26), at.y + (height - title) / 2)), palette.text, name);
    float x = at.x + pad + first;
    for (int i = 0; i < count; i++) {
        x += gap;
        d->AddText(font, size, ImFloor(ImVec2(x, at.y + (height - size) / 2)), palette.muted, parts[i]);
        x += font->CalcTextSizeA(size, FLT_MAX, 0, parts[i]).x;
    }
}

}  // namespace ui

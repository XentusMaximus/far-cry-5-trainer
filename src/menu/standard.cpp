#define IMGUI_DEFINE_MATH_OPERATORS
#include "widgets.h"
#include "custom.h"
#include "game/fade.h"
#include "imgui_internal.h"

#include <cmath>
#include <cstring>

// What only the theme "ImGui" has: the bar with the title, the tabs of the groups and the buttons of the
// pages. Its controls are in widgets.cpp.
namespace ui {

// A color of the title bar.
static ImU32 Shown(custom::Part part) {
    const float* c = fade::Now(custom::look.colors[part]);
    return ImGui::ColorConvertFloat4ToU32(ImVec4(c[0], c[1], c[2], 1));
}

float TitleHeight() { return Px(20); }

void StandardBack(const char* title) {
    ImDrawList* d = ImGui::GetWindowDrawList();
    const ImVec2 at = ImGui::GetWindowPos(), size(ImGui::GetWindowWidth(), TitleHeight());
    d->AddRectFilled(at, at + size, Shown(custom::kTitleBar), ImGui::GetStyle().WindowRounding, ImDrawFlags_RoundCornersTop);
    d->AddText(ImFloor(at + (size - ImGui::CalcTextSize(title)) * 0.5f), Shown(custom::kTitleText), title);
}

bool GroupTab(Group group, bool selected) {
    if (group > 0) ImGui::SameLine(0, Px(3));
    const char* name = kGroupNames[group];
    const ImVec2 at = ImGui::GetCursorScreenPos(), text = ImGui::CalcTextSize(name), size(text.x + Px(14), Px(20));
    const bool clicked = ImGui::InvisibleButton(name, size, ImGuiButtonFlags_PressedOnClickRelease | ImGuiButtonFlags_PressedOnDragDropHold);
    const bool hovered = ImGui::IsItemHovered();
    ImDrawList* d = ImGui::GetWindowDrawList();
    if (selected || hovered) d->AddRectFilled(at, at + size, selected ? palette.fieldHovered : palette.field, Round(5), ImDrawFlags_RoundCornersTop);
    d->AddText(ImFloor(at + (size - text) * 0.5f), palette.text, name);
    return clicked;
}

void TabsNote(const char* text, float before) {
    ImDrawList* d = ImGui::GetWindowDrawList();
    const ImVec2 at = ImGui::GetWindowPos();
    const float right = at.x + ImGui::GetWindowWidth();
    d->AddRectFilled(ImVec2(at.x, at.y + Px(20)), ImVec2(right, at.y + Px(20) + 1), ImGui::GetColorU32(ImGuiCol_Border));
    ImGui::PushFont(nullptr, 13);
    d->AddText(ImFloor(ImVec2(right - before - ImGui::CalcTextSize(text).x, at.y + Px(3))), palette.muted, text);
    ImGui::PopFont();
}

bool PageButton(const char* name, bool selected, float width) {
    const ImVec2 at = ImGui::GetCursorScreenPos(), size(width, Px(20));
    const bool clicked = ImGui::InvisibleButton(name, size, ImGuiButtonFlags_PressedOnClickRelease | ImGuiButtonFlags_PressedOnDragDropHold);
    ImDrawList* d = ImGui::GetWindowDrawList();
    d->AddRectFilled(at, at + size, selected ? palette.accent : ImGui::IsItemHovered() ? palette.fieldHovered : palette.field, Round(5));
    d->AddText(ImFloor(at + (size - ImGui::CalcTextSize(name)) * 0.5f), palette.text, name);
    return clicked && !selected;
}

void StandardWatermark(ImDrawList* d, const char* name, const char* const* parts, int count) {
    ImFont* font = Bold();
    const float size = Px(15), pad = Px(9), height = Px(22);
    const float first = std::ceil(font->CalcTextSizeA(size, FLT_MAX, 0, name).x) + pad * 2;
    float width = first + pad;
    for (int i = 0; i < count; i++) width += std::ceil(font->CalcTextSizeA(size, FLT_MAX, 0, parts[i]).x) + pad;
    const ImVec2 at(std::floor(ImGui::GetIO().DisplaySize.x - width - Px(16)), Px(16)), end = at + ImVec2(width, height);
    d->AddRectFilled(at, end, Shown(custom::kTitleBar), Round(6));  // like the bar with the title
    const float y = std::floor(at.y + (height - size) / 2);
    d->AddText(font, size, ImVec2(at.x + pad, y), Shown(custom::kTitleText), name);
    float x = at.x + first + pad;
    for (int i = 0; i < count; i++) {
        d->AddText(font, size, ImVec2(x, y), Shown(custom::kTitleText), parts[i]);
        x += std::ceil(font->CalcTextSizeA(size, FLT_MAX, 0, parts[i]).x) + pad;
    }
}

}  // namespace ui

#include "drawing.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>

#include "widgets.h"

bool Drawing::Read(const char* text) {
    if (strlen(text) != cells.size() || strspn(text, "01") != cells.size()) return false;
    cells = text;
    return true;
}

void Drawing::Paint(ImDrawList& list, ImVec2 center, float square, float border, ImU32 color) const {
    const float from = -kSide * square / 2;
    for (int y = 0; y < kSide; y++)
        for (int x = 0; x < kSide; x++) {
            if (!Filled(x, y)) continue;
            const int start = x;
            while (x + 1 < kSide && Filled(x + 1, y)) x++;
            list.AddRectFilled(ImVec2(center.x + from + start * square - border, center.y + from + y * square - border),
                               ImVec2(center.x + from + (x + 1) * square + border, center.y + from + (y + 1) * square + border), color);
        }
}

// Fills all squares between the last one and this one, so that fast movements leave no holes.
bool Drawing::Stroke(int x, int y, char value) {
    if (m_lastX < 0) m_lastX = x, m_lastY = y;
    const int dx = x - m_lastX, dy = y - m_lastY, steps = std::max({1, std::abs(dx), std::abs(dy)});
    bool changed = false;
    for (int i = 0; i <= steps; i++) {
        const long column = m_lastX + std::lround(double(dx * i) / steps), row = m_lastY + std::lround(double(dy * i) / steps);
        char& square = cells[size_t(row * kSide + column)];
        changed |= square != value;
        square = value;
    }
    m_lastX = x;
    m_lastY = y;
    return changed;
}

bool Drawing::Canvas(ImU32 color) {
    const float square = std::max(ImGui::GetContentRegionAvail().x / kSide, 1.0f), size = square * kSide;
    const ImVec2 at = ImGui::GetCursorScreenPos(), end(at.x + size, at.y + size), mouse = ImGui::GetIO().MousePos;
    ImGui::InvisibleButton("##canvas", ImVec2(size, size), ImGuiButtonFlags_MouseButtonLeft | ImGuiButtonFlags_MouseButtonRight);
    const bool erases = ImGui::IsMouseDown(ImGuiMouseButton_Right);
    if (ImGui::IsItemActivated()) {
        m_undo = cells;
        m_lastX = -1;
    }
    bool changed = false;
    if (ImGui::IsItemActive() && (erases || ImGui::IsMouseDown(ImGuiMouseButton_Left)) && mouse.x >= at.x && mouse.y >= at.y && mouse.x < end.x && mouse.y < end.y)
        changed = Stroke(std::min(int((mouse.x - at.x) / square), kSide - 1), std::min(int((mouse.y - at.y) / square), kSide - 1), erases ? '0' : '1');
    else
        m_lastX = -1;

    ImDrawList& list = *ImGui::GetWindowDrawList();
    list.AddRectFilled(at, end, ui::palette.field);
    const int middle = kSide / 2;
    for (int y = 0; y < kSide; y++)
        for (int x = 0; x < kSide; x++) {
            const ImVec2 from(at.x + square * float(x), at.y + square * float(y)), to(from.x + square, from.y + square);
            if (Filled(x, y)) list.AddRectFilled(from, to, color);
            else if (x == middle || y == middle) list.AddRectFilled(from, to, ui::palette.grid);
        }
    const ImU32 line = ui::Gamesense() ? IM_COL32(140, 140, 140, 40) : IM_COL32(108, 141, 165, 50);
    for (int i = 0; i <= kSide; i++) {
        const float off = float(i) * square;
        list.AddLine(ImVec2(at.x + off, at.y), ImVec2(at.x + off, end.y), line);
        list.AddLine(ImVec2(at.x, at.y + off), ImVec2(end.x, at.y + off), line);
    }
    const ImVec2 center(at.x + middle * square, at.y + middle * square);
    list.AddRect(center, ImVec2(center.x + square, center.y + square), IM_COL32(255, 197, 95, 255));
    return changed;
}

void Drawing::Replace(const std::string& with) {
    if (cells == with) return;
    m_undo = cells;
    cells = with;
}

ImVec2 BeginPreview() {
    const ImVec2 at = ImGui::GetCursorScreenPos(), size(ImGui::GetContentRegionAvail().x, ui::Px(130)), end(at.x + size.x, at.y + size.y);
    ImDrawList& list = *ImGui::GetWindowDrawList();
    const ImU32 dark = ui::Gamesense() ? IM_COL32(24, 24, 24, 255) : IM_COL32(15, 28, 43, 255), light = IM_COL32(208, 191, 152, 255);
    list.PushClipRect(at, end, true);
    list.AddRectFilledMultiColor(at, end, dark, light, light, dark);
    ImGui::Dummy(size);
    return ImVec2(std::floor(at.x + size.x / 2), std::floor(at.y + size.y / 2));
}
void EndPreview() { ImGui::GetWindowDrawList()->PopClipRect(); }

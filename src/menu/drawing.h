#pragma once
#include <string>

#include "imgui.h"

// A picture of a few squares that one draws in the menu, for the crosshair and the hitmarker.
class Drawing {
public:
    static constexpr int kSide = 31;  // squares in a row

    std::string cells = std::string(kSide * kSide, '0');  // '1' is filled

    bool Read(const char* text);  // from a file. False when it is not a drawing
    void Paint(ImDrawList& list, ImVec2 center, float square, float border, ImU32 color) const;  // border: each square is larger by this
    // Calls run(first, past, y) for each unbroken line of filled squares, past being the one after its last.
    template <typename Run>
    void EachRow(Run run) const {
        for (int y = 0; y < kSide; y++)
            for (int x = 0; x < kSide; x++) {
                const int first = x;
                while (x < kSide && Filled(x, y)) x++;
                if (x > first) run(first, x, y);
            }
    }
    bool Canvas(ImU32 color);     // to draw on: the left button draws, the right one erases. True when something was changed
    bool CanUndo() const { return !m_undo.empty(); }
    void Undo() { if (CanUndo()) cells.swap(m_undo); }  // takes the last change back, and brings it back the next time
    void Replace(const std::string& with);
    void Clear() { Replace(std::string(kSide * kSide, '0')); }

private:
    bool Filled(int x, int y) const { return cells[size_t(y * kSide + x)] == '1'; }
    bool Stroke(int x, int y, char value);

    std::string m_undo;             // the squares before the last change
    int m_lastX = -1, m_lastY = 0;  // where the line that is being drawn has got to
};

// A field of the menu that is dark on one side and light on the other, because what is shown in it has to be seen on both.
// Returns its middle. Call EndPreview after drawing into the list of the window.
ImVec2 BeginPreview();
void EndPreview();

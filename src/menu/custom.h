#pragma once
#include <windows.h>

// How the user wants the theme "ImGui" to look.
namespace custom {

enum Part { kTitleBar, kTitleText, kAccent, kLines, kBackground, kText, kGreyText, kControls, kHovered, kKnobs, kLists, kEdges, kParts };
extern const char* const kPartNames[kParts];

struct Look {
    float colors[kParts][3] = {{0, 0.388f, 0.784f}, {1, 1, 1}, {0, 0.388f, 0.784f}, {0, 0.388f, 0.784f}, {0.059f, 0.059f, 0.059f}, {0.91f, 0.91f, 0.91f},
                               {0.588f, 0.588f, 0.588f}, {0.094f, 0.094f, 0.094f}, {0.141f, 0.141f, 0.141f}, {0.29f, 0.29f, 0.29f}, {0.078f, 0.078f, 0.078f}, {0.149f, 0.149f, 0.149f}};
    float font = 0;  // see ui::kFontNames
    float text = 15, scale = 1, opacity = 1, corners = 5, edge = 1, gap = 3, field = 230, width = 780, height = 780;
};
extern Look look;

void Load(HMODULE self);
void Save();
void Reset();

}  // namespace custom

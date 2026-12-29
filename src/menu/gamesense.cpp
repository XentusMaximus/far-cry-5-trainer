#define IMGUI_DEFINE_MATH_OPERATORS
#include "widgets.h"
#include "imgui_internal.h"

#include <cmath>
#include <cstring>
#include <initializer_list>

// What only the theme "Gamesense" has: the window with its pattern and colored line, the sidebar with
// large icons, and the tabs of the pages. Its controls are in widgets.cpp.
namespace ui {
namespace {

constexpr int kTile = 128;    // pixels of the pattern, a multiple of its 4
constexpr float kBorder = 6;  // pixels around the window

// The pattern is painted into the texture of the fonts once, so that a window needs only a few pictures.
bool Pattern(ImFontAtlasRect* where) {
    static ImFontAtlasRectId id = ImFontAtlasRectId_Invalid;
    static ImGuiContext* made;
    ImFontAtlas* atlas = ImGui::GetIO().Fonts;
    if (made == ImGui::GetCurrentContext() && atlas->GetCustomRect(id, where)) return true;
    made = ImGui::GetCurrentContext();
    id = atlas->AddCustomRect(kTile, kTile, where);
    if (id == ImFontAtlasRectId_Invalid) return false;
    ImTextureData* texture = atlas->TexData;
    for (int y = 0; y < kTile; y++)
        for (int x = 0; x < kTile; x++) {
            const bool dark = (x % 4 == 0 && y % 4 != 3) || (x % 4 == 2 && y % 4 != 1);
            const unsigned char shade = dark ? 12 : 20;
            auto* pixel = static_cast<unsigned char*>(texture->GetPixelsAt(where->x + x, where->y + y));
            if (texture->BytesPerPixel == 4) pixel[0] = pixel[1] = pixel[2] = shade, pixel[3] = 255;
            else pixel[0] = 0;
        }
    ImFontAtlasTextureBlockQueueUpload(atlas, texture, where->x, where->y, kTile, kTile);
    return true;
}

void DrawPattern(ImDrawList* d, ImVec2 low, ImVec2 high) {
    d->AddRectFilled(low, high, IM_COL32(17, 17, 17, 255));
    ImFontAtlasRect r;
    if (!Pattern(&r)) return;
    const ImTextureRef texture = ImGui::GetIO().Fonts->TexRef;
    for (float y = low.y; y < high.y; y += kTile)
        for (float x = low.x; x < high.x; x += kTile) {
            const ImVec2 size(ImMin(float(kTile), high.x - x), ImMin(float(kTile), high.y - y));
            d->AddImage(texture, ImVec2(x, y), ImVec2(x, y) + size, r.uv0, r.uv0 + (r.uv1 - r.uv0) * (size / float(kTile)));
        }
}

void DrawBorder(ImDrawList* d, ImVec2 low, ImVec2 high) {
    const int shades[] = {12, 60, 40, 40, 40, 60};
    for (int i = 0; i < 6; i++) d->AddRectFilled(low + ImVec2(float(i), float(i)), high - ImVec2(float(i), float(i)), IM_COL32(shades[i], shades[i], shades[i], 255));
}

// The line from blue over pink to yellow, which moves to the right.
void DrawRainbow(ImDrawList* d, ImVec2 low, float right) {
    static const ImVec4 colors[] = {ImVec4(59, 175, 222, 0), ImVec4(202, 70, 205, 0), ImVec4(201, 227, 58, 0)};
    const float moved = float(std::fmod(ImGui::GetTime() / 6, 1.0));  // one round in 6 seconds
    auto shade = [&](float t, int alpha) {
        // The window shows two thirds of a round.
        const float at = (t * 2 / 3 - moved + 1) * 3, part = at - std::floor(at);
        const ImVec4 c = ImLerp(colors[int(at) % 3], colors[(int(at) + 1) % 3], part);
        return IM_COL32(int(c.x), int(c.y), int(c.z), alpha);
    };
    const int pieces = 24;
    for (int i = 0; i < 2; i++) {
        const int a = i ? 90 : 230;
        const float y = low.y + Px(1) * float(i);
        for (int k = 0; k < pieces; k++) {
            const float t = float(k) / pieces, u = float(k + 1) / pieces, from = std::floor(ImLerp(low.x, right, t)), to = std::floor(ImLerp(low.x, right, u));
            const ImU32 left = shade(t, a), end = shade(u, a);
            d->AddRectFilledMultiColor(ImVec2(from, y), ImVec2(to, y + Px(1)), left, end, end, left);
        }
    }
}

void Gear(ImDrawList* d, ImVec2 c, float size, float turn, ImU32 color, ImU32 back) {
    const int teeth = 8;
    for (int i = 0; i < teeth; i++) {
        const float a = turn + float(i) * 2 * IM_PI / teeth;
        const ImVec2 out(std::cos(a), std::sin(a)), side(-out.y, out.x);
        const ImVec2 p = c + out * size * 0.7f, q = c + out * size;
        d->AddQuadFilled(p + side * size * 0.24f, q + side * size * 0.15f, q - side * size * 0.15f, p - side * size * 0.24f, color);
    }
    d->AddCircleFilled(c, size * 0.78f, color);
    d->AddCircleFilled(c, size * 0.36f, back);
}

// About 40 pixels wide.
void DrawGroup(ImDrawList* d, Group group, ImVec2 c, ImU32 color, ImU32 back) {
    const float u = Px(100) / 100, line = 2 * u;
    auto at = [&](float x, float y) { return c + ImVec2(x * u, y * u); };
    switch (group) {
    case kAimGroup:  // a scope
        d->AddCircle(c, 17 * u, color, 48, line);
        for (int i = 0; i < 4; i++) {
            const ImVec2 way(i == 0 ? 1.0f : i == 1 ? -1.0f : 0.0f, i == 2 ? 1.0f : i == 3 ? -1.0f : 0.0f);
            d->AddLine(c + way * (12 * u), c + way * (22 * u), color, line);
        }
        d->AddLine(at(-4, 0), at(4, 0), color, line);
        d->AddLine(at(0, -4), at(0, 4), color, line);
        break;
    case kVisualsGroup:  // a sun, half of it filled
        d->AddCircle(c, 10.5f * u, color, 40, 3 * u);
        d->PathArcTo(c, 10.5f * u, IM_PI / 2, IM_PI * 1.5f, 24);
        d->PathFillConvex(color);
        for (int i = 0; i < 12; i++) {
            const ImVec2 way(std::cos(float(i) * IM_PI / 6), std::sin(float(i) * IM_PI / 6));
            d->AddLine(c + way * (16 * u), c + way * (21 * u), color, 2.5f * u);
        }
        break;
    case kWorldGroup:  // a globe
        d->AddCircle(c, 18 * u, color, 48, line);
        d->AddEllipse(c, ImVec2(8 * u, 18 * u), color, 0, 36, line);
        d->AddLine(at(0, -18), at(0, 18), color, line);
        d->AddLine(at(-18, 0), at(18, 0), color, line);
        for (float y : {-9.0f, 9.0f}) d->AddLine(at(-15.5f, y), at(15.5f, y), color, line);
        break;
    case kPlayerGroup:  // three gears
        Gear(d, at(-8, -7), 13 * u, 0.2f, color, back);
        Gear(d, at(12, 4), 10 * u, 0, color, back);
        Gear(d, at(-3, 15), 8.5f * u, 0.1f, color, back);
        break;
    case kModelGroup:  // a person
        d->AddCircleFilled(at(0, -11), 8 * u, color, 32);
        d->PathArcTo(at(0, 17), 16 * u, -IM_PI, 0, 32);
        d->PathFillConvex(color);
        d->AddRectFilled(at(-16, 16.5f), at(16, 19), color);
        break;
    default:  // a floppy disk
        for (ImVec2 p : {ImVec2(-18, -18), ImVec2(13, -18), ImVec2(18, -13), ImVec2(18, 18), ImVec2(-18, 18)}) d->PathLineTo(at(p.x, p.y));
        d->PathFillConvex(color);
        d->AddRectFilled(at(-10, -15), at(10, -5), back);
        d->AddRectFilled(at(4, -13.5f), at(8, -6.5f), color);
        d->AddRectFilled(at(-13, 1), at(13, 18), back);
        for (float y : {5.0f, 9.5f, 14.0f}) d->AddRectFilled(at(-10, y), at(10, y + 1.5f), color);
        break;
    }
}

}  // namespace

const char* const kGroupNames[kGroupCount] = {"Aim", "Visuals", "World", "Player", "Model", "Configs"};

void Outlined(ImDrawList* d, ImFont* font, float size, ImVec2 at, ImU32 color, const char* text) {
    for (ImVec2 off : {ImVec2(-1, 0), ImVec2(1, 0), ImVec2(0, -1), ImVec2(0, 1)}) d->AddText(font, size, at + off, IM_COL32(0, 0, 0, 200), text);
    d->AddText(font, size, at, color, text);
}

void GamesenseBack() {
    ImDrawList* d = ImGui::GetWindowDrawList();
    const ImVec2 low = ImGui::GetWindowPos(), high = low + ImGui::GetWindowSize(), edge(kBorder, kBorder);
    DrawBorder(d, low, high);
    DrawPattern(d, low + edge, high - edge);
    DrawRainbow(d, low + edge + ImVec2(1, 1), high.x - kBorder - 1);
}

// Without this, a picture that is as wide as its card changes its height with the scrollbar, which then
// comes and goes with every frame.
void KeepWidth(float right) {
    ImGuiWindow* w = ImGui::GetCurrentWindow();
    w->WorkRect.Max.x = w->ContentRegionRect.Max.x = w->Pos.x + w->Size.x - right;
}

// A cell of the sidebar. The selected one is open to the page: it shows the pattern and has no edge there.
static void Cell(ImDrawList* d, ImVec2 low, ImVec2 high) {
    d->AddRectFilled(low, high, IM_COL32(12, 12, 12, 255));
    d->AddRectFilled(ImVec2(high.x - 2, low.y), ImVec2(high.x - 1, high.y), IM_COL32(0, 0, 0, 255));
    d->AddRectFilled(ImVec2(high.x - 1, low.y), high, IM_COL32(40, 40, 40, 255));
}

bool GroupItem(Group group, bool selected) {
    ImDrawList* d = ImGui::GetWindowDrawList();
    if (group == 0) {  // a small piece above the first one
        const ImVec2 at = ImGui::GetCursorScreenPos(), size(ImGui::GetContentRegionAvail().x, Px(10));
        Cell(d, at, at + size);
        ImGui::Dummy(size);
    }
    const ImVec2 at = ImGui::GetCursorScreenPos(), size(ImGui::GetContentRegionAvail().x, Px(76)), end = at + size;
    const bool clicked = ImGui::InvisibleButton(kGroupNames[group], size, ImGuiButtonFlags_PressedOnClickRelease | ImGuiButtonFlags_PressedOnDragDropHold);
    if (selected) {
        for (float y : {at.y, end.y - 1}) d->AddRectFilled(ImVec2(at.x, y), ImVec2(end.x, y + 1), IM_COL32(40, 40, 40, 255));
        d->AddRectFilled(at, ImVec2(end.x - 1, at.y + 1), IM_COL32(40, 40, 40, 255));
    } else {
        Cell(d, at, end);
    }
    const int light = selected ? 235 : ImGui::IsItemHovered() ? 150 : 98;
    DrawGroup(d, group, ImFloor(at + size * 0.5f), IM_COL32(light, light, light, 255), selected ? IM_COL32(16, 16, 16, 255) : IM_COL32(12, 12, 12, 255));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(Px(7), Px(5)));
    ImGui::SetItemTooltip("%s", kGroupNames[group]);
    ImGui::PopStyleVar();
    return clicked;
}

void SidebarNote(const char* text) {
    const ImVec2 at = ImGui::GetCursorScreenPos(), end = ImGui::GetWindowPos() + ImGui::GetWindowSize();
    Cell(ImGui::GetWindowDrawList(), at, end);
    ImGui::PushFont(nullptr, 11);
    float y = end.y - Px(12) - ImGui::GetFontSize() * 2;
    for (const char* line = text; *line && y > at.y;) {
        const char* stop = ImStrchrRange(line, line + strlen(line), '\n');
        if (!stop) stop = line + strlen(line);
        ImGui::GetWindowDrawList()->AddText(ImFloor(ImVec2((at.x + end.x - ImGui::CalcTextSize(line, stop).x) / 2, y)), IM_COL32(98, 98, 98, 255), line, stop);
        y += ImGui::GetFontSize() + Px(2);
        line = *stop ? stop + 1 : stop;
    }
    ImGui::PopFont();
}

bool PageTab(const char* name, bool selected) {
    if (ImGui::GetCursorPosX() > 0) ImGui::SameLine(0, Px(18));
    ImGui::PushFont(selected ? Bold() : nullptr, 0);
    const ImVec2 at = ImGui::GetCursorScreenPos(), text = ImGui::CalcTextSize(name), size(text.x, Px(22));
    const bool clicked = ImGui::InvisibleButton(name, size, ImGuiButtonFlags_PressedOnClickRelease | ImGuiButtonFlags_PressedOnDragDropHold);
    ImDrawList* d = ImGui::GetWindowDrawList();
    Outlined(d, ImGui::GetFont(), ImGui::GetFontSize(), ImFloor(at + ImVec2(0, Px(2))), selected ? palette.text : ImGui::IsItemHovered() ? palette.text : palette.muted, name);
    if (selected) d->AddRectFilled(at + ImVec2(0, size.y - Px(3)), at + ImVec2(size.x - 1, size.y - Px(2)), palette.accent);
    ImGui::PopFont();
    ImGui::SameLine(0, 0);
    return clicked && !selected;
}

void GamesenseWatermark(ImDrawList* d, const char* name, const char* const* parts, int count) {
    // The second half of the name has the accent color.
    ImFont *font = ImGui::GetIO().FontDefault, *bold = Bold();
    const float size = Px(14), pad = Px(8), gap = Px(8);
    const char *end = name + strlen(name), *half = name + 1;
    while (half < end && !(*half >= 'A' && *half <= 'Z')) half++;
    const float first = bold->CalcTextSizeA(size, FLT_MAX, 0, name, half).x;
    float width = first + bold->CalcTextSizeA(size, FLT_MAX, 0, half, end).x + (pad + kBorder) * 2;
    for (int i = 0; i < count; i++) width += gap * 2 + font->CalcTextSizeA(size, FLT_MAX, 0, parts[i]).x;
    width = std::ceil(width);
    const ImVec2 low(ImGui::GetIO().DisplaySize.x - width - Px(16), Px(16)), high = low + ImVec2(width, kBorder * 2 + Px(24)), edge(kBorder, kBorder);
    DrawBorder(d, low, high);
    DrawPattern(d, low + edge, high - edge);
    DrawRainbow(d, low + edge, high.x - kBorder);
    float x = low.x + kBorder + pad, y = std::floor((low.y + high.y - size) / 2);
    d->AddText(bold, size, ImVec2(x, y), palette.text, name, half);
    d->AddText(bold, size, ImVec2(x + first, y), palette.accent, half, end);
    x += first + bold->CalcTextSizeA(size, FLT_MAX, 0, half, end).x;
    for (int i = 0; i < count; i++) {
        d->AddRectFilled(ImVec2(std::floor(x + gap), y + Px(2)), ImVec2(std::floor(x + gap) + 1, y + size - Px(1)), IM_COL32(80, 80, 80, 255));
        x += gap * 2;
        d->AddText(font, size, ImFloor(ImVec2(x, y)), palette.text, parts[i]);
        x += font->CalcTextSizeA(size, FLT_MAX, 0, parts[i]).x;
    }
}

}  // namespace ui

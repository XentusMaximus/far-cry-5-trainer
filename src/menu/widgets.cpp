#define IMGUI_DEFINE_MATH_OPERATORS
#include "widgets.h"
#include "imgui_internal.h"
#include "game/fade.h"

#include <windows.h>
#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <cwchar>
#include <initializer_list>

namespace ui {
namespace {

constexpr ImU32 kAccent = IM_COL32(0, 164, 236, 255);
constexpr ImU32 kText = IM_COL32(222, 230, 240, 255);
constexpr ImU32 kMuted = IM_COL32(116, 132, 152, 255);
constexpr ImU32 kTrack = IM_COL32(24, 36, 52, 255);
constexpr ImU32 kLine = IM_COL32(22, 34, 50, 255);

float g_scale = 1;
ImFont* g_bold;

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

// Room for one line of a card, with the name already drawn. The value goes to the right of it.
struct Row {
    ImRect box;
    ImGuiID id;
    float middle;
    Row(const char* name, float height = 32) {
        ImGuiWindow* w = ImGui::GetCurrentWindow();
        id = w->GetID(name);
        ImVec2 at = w->DC.CursorPos;
        box = ImRect(at, at + ImVec2(ImGui::GetContentRegionAvail().x, Px(height)));
        middle = at.y + Px(16);
        Text(name, kText);
    }
    void Text(const char* name, ImU32 color) const {
        const char* end = ImGui::FindRenderedTextEnd(name);
        ImGui::GetWindowDrawList()->AddText(ImVec2(box.Min.x, middle - ImGui::GetFontSize() / 2), color, name, end);
    }
};

// While a color is dragged, resting on a page or a tab for a moment opens it, so that a color can get
// from one page to another.
constexpr ImGuiButtonFlags kOpensOnDrag = ImGuiButtonFlags_PressedOnClickRelease | ImGuiButtonFlags_PressedOnDragDropHold;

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

ImFont* LoadFont(const wchar_t* file) {
    wchar_t dir[MAX_PATH];
    UINT n = GetWindowsDirectoryW(dir, MAX_PATH);
    if (!n || n > MAX_PATH - 40) return nullptr;
    wcscat(dir, L"\\Fonts\\");
    wcscat(dir, file);
    if (GetFileAttributesW(dir) == INVALID_FILE_ATTRIBUTES) return nullptr;
    char path[MAX_PATH * 3];
    if (!WideCharToMultiByte(CP_UTF8, 0, dir, -1, path, sizeof(path), nullptr, nullptr)) return nullptr;
    return ImGui::GetIO().Fonts->AddFontFromFileTTF(path);
}

}  // namespace

float Px(float size) { return std::floor(size * g_scale + 0.5f); }

void Setup(float scale) {
    g_scale = scale;
    ImFont* regular = LoadFont(L"segoeui.ttf");  // comes with Windows
    if (!regular) regular = ImGui::GetIO().Fonts->AddFontDefault();
    g_bold = LoadFont(L"segoeuib.ttf");
    if (!g_bold) g_bold = regular;
    ImGui::GetIO().FontDefault = regular;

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
    s.ScaleAllSizes(scale);
    s.FontScaleDpi = scale;

    auto set = [&](std::initializer_list<ImGuiCol> which, ImU32 color) {
        for (ImGuiCol c : which) s.Colors[c] = ImGui::ColorConvertU32ToFloat4(color);
    };
    set({ImGuiCol_Text}, kText);
    set({ImGuiCol_TextDisabled}, kMuted);
    set({ImGuiCol_WindowBg}, IM_COL32(8, 13, 21, 250));
    set({ImGuiCol_ChildBg}, IM_COL32(12, 19, 30, 255));
    set({ImGuiCol_PopupBg}, IM_COL32(13, 21, 33, 252));
    set({ImGuiCol_Border, ImGuiCol_Separator}, kLine);
    set({ImGuiCol_FrameBg, ImGuiCol_Button}, IM_COL32(18, 28, 42, 255));
    set({ImGuiCol_FrameBgHovered, ImGuiCol_ButtonHovered}, IM_COL32(25, 39, 58, 255));
    set({ImGuiCol_FrameBgActive, ImGuiCol_ButtonActive}, IM_COL32(30, 48, 71, 255));
    set({ImGuiCol_Header}, IM_COL32(18, 40, 60, 255));
    set({ImGuiCol_HeaderHovered, ImGuiCol_HeaderActive}, IM_COL32(24, 50, 74, 255));
    set({ImGuiCol_ScrollbarBg}, 0);
    set({ImGuiCol_ScrollbarGrab}, IM_COL32(32, 48, 68, 255));
    set({ImGuiCol_CheckMark, ImGuiCol_SliderGrab, ImGuiCol_SliderGrabActive}, kAccent);
    set({ImGuiCol_TextSelectedBg}, IM_COL32(0, 164, 236, 90));
    set({ImGuiCol_NavCursor}, 0);
}

// ---------------------------------------------------------------- sidebar

void Logo(const char* name, const char* below) {
    ImGui::SetCursorPosX(ImGui::GetCursorPosX() + Px(8));
    ImGui::BeginGroup();
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(0, 0));
    ImGui::PushFont(g_bold, 22);
    ImGui::TextUnformatted(name);
    ImGui::PopFont();
    ImGui::PushStyleColor(ImGuiCol_Text, kAccent);
    ImGui::PushFont(nullptr, 14);
    ImGui::TextUnformatted(below);
    ImGui::PopFont();
    ImGui::PopStyleColor();
    ImGui::PopStyleVar();
    ImGui::EndGroup();
    ImGui::Dummy(ImVec2(0, Px(4)));
}

void Watermark(const char* name, const char* const* parts, int count) {
    ImDrawList* d = ImGui::GetBackgroundDrawList();
    const float size = Px(15), gap = Px(9), pad = Px(12), height = Px(30);
    ImFont* font = ImGui::GetFont();
    float width = pad * 2 + g_bold->CalcTextSizeA(size, FLT_MAX, 0, name).x;
    for (int i = 0; i < count; i++) width += gap * 2 + font->CalcTextSizeA(size, FLT_MAX, 0, parts[i]).x;
    width = std::ceil(width);
    ImVec2 at(ImGui::GetIO().DisplaySize.x - width - Px(16), Px(16));
    d->AddRectFilled(at, at + ImVec2(width, height), IM_COL32(10, 17, 27, 225), Px(6));
    d->AddRect(at, at + ImVec2(width, height), IM_COL32(255, 255, 255, 24), Px(6));
    d->AddRectFilled(at + ImVec2(Px(6), 0), at + ImVec2(width - Px(6), Px(2)), kAccent);
    float x = at.x + pad, y = std::floor(at.y + (height - size) / 2);
    d->AddText(g_bold, size, ImVec2(x, y), IM_COL32_WHITE, name);
    x += g_bold->CalcTextSizeA(size, FLT_MAX, 0, name).x;
    for (int i = 0; i < count; i++) {
        d->AddLine(ImVec2(x + gap, at.y + Px(9)), ImVec2(x + gap, at.y + height - Px(8)), IM_COL32(255, 255, 255, 48));
        x += gap * 2;
        d->AddText(font, size, ImVec2(x, y), IM_COL32(205, 216, 230, 255), parts[i]);
        x += font->CalcTextSizeA(size, FLT_MAX, 0, parts[i]).x;
    }
}

void Title(const char* text) {
    ImGui::PushFont(g_bold, 20);
    ImGui::TextUnformatted(text);
    ImGui::PopFont();
    ImGui::Dummy(ImVec2(0, Px(4)));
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
    d->AddRectFilled(at, at + size, IM_COL32(0, 120, 190, int(70 * on)), Px(6));
    DrawIcon(d, icon, at + ImVec2(Px(20), size.y / 2), Mix(kMuted, kAccent, selected ? 1.0f : on));
    d->AddText(at + ImVec2(Px(40), (size.y - ImGui::GetFontSize()) / 2), Mix(kMuted, kText, selected ? 1.0f : 0.5f + on), name);
    return clicked;
}

// ---------------------------------------------------------------- cards

static float g_columnWidth;

void BeginCards() {
    g_columnWidth = std::floor((ImGui::GetContentRegionAvail().x - Px(14)) / 2);
    ImGui::BeginGroup();
}

void NextColumn() {
    ImGui::EndGroup();
    ImGui::SameLine(0, Px(14));
    ImGui::BeginGroup();
}

void EndCards() {
    ImGui::EndGroup();
    g_columnWidth = 0;
}

void BeginCard(const char* title) {
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(Px(14), Px(12)));
    ImGui::BeginChild(title, ImVec2(g_columnWidth, 0), ImGuiChildFlags_AutoResizeY | ImGuiChildFlags_Borders | ImGuiChildFlags_AlwaysUseWindowPadding,
                      ImGuiWindowFlags_NoScrollbar);
    ImGui::PopStyleVar();
    const char* end = ImGui::FindRenderedTextEnd(title);
    ImGui::PushFont(g_bold, 14);
    ImGui::PushStyleColor(ImGuiCol_Text, kMuted);
    ImGui::TextUnformatted(title, end);
    ImGui::PopStyleColor();
    ImGui::PopFont();
    ImVec2 at = ImGui::GetCursorScreenPos();
    ImGui::GetWindowDrawList()->AddLine(at, at + ImVec2(ImGui::GetContentRegionAvail().x, 0), kLine);
    ImGui::Dummy(ImVec2(0, Px(1)));
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(Px(8), Px(2)));
}

void EndCard() {
    ImGui::PopStyleVar();
    ImGui::EndChild();
    ImGui::Dummy(ImVec2(0, Px(4)));
}

// ---------------------------------------------------------------- controls

bool Switch(const char* name, bool* on) {
    Row row(name);
    bool clicked = ImGui::InvisibleButton(name, row.box.GetSize());
    if (clicked) *on = !*on;
    float t = Ease(row.id, *on ? 1.0f : 0.0f);
    ImDrawList* d = ImGui::GetWindowDrawList();
    float w = Px(32), h = Px(18);
    ImVec2 at(row.box.Max.x - w, row.middle - h / 2);
    ImU32 off = ImGui::IsItemHovered() ? IM_COL32(32, 47, 67, 255) : kTrack;
    d->AddRectFilled(at, at + ImVec2(w, h), Mix(off, IM_COL32(0, 92, 142, 255), t), h / 2);
    d->AddCircleFilled(at + ImVec2(h / 2 + (w - h) * t, h / 2), h / 2 - Px(3), Mix(IM_COL32(112, 128, 148, 255), kAccent, t));
    return clicked;
}

bool Slider(const char* name, float* value, float low, float high, const char* format, bool logarithmic) {
    Row row(name, 44);
    ImGui::ItemSize(row.box);
    if (!ImGui::ItemAdd(row.box, row.id)) return false;
    ImGuiContext& g = *ImGui::GetCurrentContext();
    ImRect touch(ImVec2(row.box.Min.x, row.box.Min.y + Px(24)), row.box.Max);
    bool hovered = ImGui::ItemHoverable(touch, row.id, g.LastItemData.ItemFlags);
    if (hovered && ImGui::IsMouseClicked(0, ImGuiInputFlags_None, row.id)) {
        ImGui::SetKeyOwner(ImGuiKey_MouseLeft, row.id);
        ImGui::SetActiveID(row.id, ImGui::GetCurrentWindow());
        ImGui::FocusWindow(ImGui::GetCurrentWindow());
    }
    ImRect grab;
    bool changed = ImGui::SliderBehavior(touch, row.id, ImGuiDataType_Float, value, &low, &high, format,
                                         logarithmic ? ImGuiSliderFlags_Logarithmic : 0, &grab);
    if (changed) ImGui::MarkItemEdited(row.id);

    ImDrawList* d = ImGui::GetWindowDrawList();
    char text[32];
    snprintf(text, sizeof(text), format, *value);
    ImVec2 size = ImGui::CalcTextSize(text);
    d->AddText(ImVec2(row.box.Max.x - size.x, row.middle - size.y / 2), kMuted, text);
    // The knob moves from one end to the other, although the grab of ImGui stops earlier.
    float room = touch.GetWidth() - grab.GetWidth();
    float t = room > 0 ? ImSaturate((grab.Min.x - touch.Min.x) / room) : 0, r = Px(6);
    float y = touch.Min.y + Px(9), left = touch.Min.x + r, right = touch.Max.x - r, x = ImLerp(left, right, t);
    d->AddRectFilled(ImVec2(touch.Min.x, y - Px(2)), ImVec2(touch.Max.x, y + Px(2)), kTrack, Px(2));
    d->AddRectFilled(ImVec2(touch.Min.x, y - Px(2)), ImVec2(x, y + Px(2)), kAccent, Px(2));
    d->AddCircleFilled(ImVec2(x, y), hovered || g.ActiveId == row.id ? r + Px(1) : r, kAccent);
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
    Row row(name);
    ImGui::PushID(name);
    float w = Px(32), h = Px(18);
    ImVec2 at(row.box.Max.x - w, row.middle - h / 2);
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
    d->AddRectFilled(at, at + ImVec2(w, h), Shown(rgb), Px(5));
    d->AddRect(at, at + ImVec2(w, h), ImGui::IsItemHovered() ? kAccent : IM_COL32(255, 255, 255, 40), Px(5));
    if (target) d->AddRect(at - ImVec2(Px(3), Px(3)), at + ImVec2(w + Px(3), h + Px(3)), kText, Px(7), 0, Px(1.5f));
    if (clicked) ImGui::OpenPopup("picker");
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(Px(10), Px(10)));
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(Px(8), Px(6)));
    if (ImGui::BeginPopup("picker")) {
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
    d->AddRectFilled(at, at + size, Shown(g_dragged), Px(5));
    d->AddRect(at, at + size, IM_COL32_WHITE, Px(5), 0, Px(1.5f));
}

bool Choice(const char* name, int* value, const char* const* names, int count) {
    Row row(name);
    ImGui::PushID(name);
    float w = std::floor(row.box.GetWidth() * 0.52f);
    ImVec2 next = ImGui::GetCursorScreenPos();
    ImGui::SetCursorScreenPos(ImVec2(row.box.Max.x - w, row.middle - ImGui::GetFrameHeight() / 2));
    ImGui::SetNextItemWidth(w);
    bool changed = false;
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(Px(9), Px(8)));
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(Px(8), Px(8)));
    if (ImGui::BeginCombo("##value", names[*value])) {
        for (int i = 0; i < count; i++) {
            if (ImGui::Selectable(names[i], i == *value) && i != *value) {
                *value = i;
                changed = true;
            }
        }
        ImGui::EndCombo();
    }
    ImGui::PopStyleVar(2);
    ImGui::SetCursorScreenPos(next);
    ImGui::Dummy(row.box.GetSize());
    ImGui::PopID();
    return changed;
}

bool Tabs(const char* const* names, const bool* marked, int count, int* value) {
    ImVec2 at = ImGui::GetCursorScreenPos(), size(ImGui::GetContentRegionAvail().x, Px(32));
    ImDrawList* d = ImGui::GetWindowDrawList();
    d->AddRectFilled(at, at + size, ImGui::GetColorU32(ImGuiCol_FrameBg), Px(6));
    bool changed = false;
    for (int i = 0; i < count; i++) {
        ImVec2 low(at.x + std::floor(size.x * i / count), at.y), high(at.x + std::floor(size.x * (i + 1) / count), at.y + size.y);
        ImGui::SetCursorScreenPos(low);
        if (ImGui::InvisibleButton(names[i], high - low, kOpensOnDrag) && *value != i) {
            *value = i;
            changed = true;
        }
        bool selected = *value == i;
        if (selected) d->AddRectFilled(low, high, IM_COL32(0, 122, 184, 255), Px(6));
        ImVec2 text = ImGui::CalcTextSize(names[i]);
        float dot = marked[i] ? Px(11) : 0, x = std::floor((low.x + high.x - text.x - dot) / 2);
        if (marked[i]) d->AddCircleFilled(ImVec2(x + Px(3), (low.y + high.y) / 2), Px(2.5f), selected ? IM_COL32_WHITE : ImGui::GetColorU32(kAccent));
        d->AddText(ImVec2(x + dot, std::floor((low.y + high.y - text.y) / 2)), selected ? IM_COL32_WHITE : ImGui::GetColorU32(ImGui::IsItemHovered() ? kText : kMuted), names[i]);
    }
    ImGui::SetCursorScreenPos(at);
    ImGui::Dummy(size);
    return changed;
}

bool KeyButton(const char* name, const char* key, bool waits) {
    Row row(name);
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

bool Button(const char* name, bool primary, float width) {
    if (primary) {
        ImGui::PushStyleColor(ImGuiCol_Button, IM_COL32(0, 122, 184, 255));
        ImGui::PushStyleColor(ImGuiCol_ButtonHovered, IM_COL32(0, 142, 210, 255));
        ImGui::PushStyleColor(ImGuiCol_ButtonActive, IM_COL32(0, 106, 160, 255));
    }
    bool clicked = ImGui::Button(name, ImVec2(width, 0));
    if (primary) ImGui::PopStyleColor(3);
    return clicked;
}

void Hint(const char* format, ...) {
    va_list args;
    va_start(args, format);
    ImGui::PushStyleColor(ImGuiCol_Text, kMuted);
    ImGui::PushFont(nullptr, 14);
    ImGui::PushTextWrapPos(0);
    ImGui::TextV(format, args);
    ImGui::PopTextWrapPos();
    ImGui::PopFont();
    ImGui::PopStyleColor();
    va_end(args);
}

}  // namespace ui

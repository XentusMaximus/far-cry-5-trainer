#define IMGUI_DEFINE_MATH_OPERATORS
#include "preview.h"
#include "cheats/visuals.h"
#include "game/avatar.h"
#include "widgets.h"
#include "imgui_internal.h"

#include <algorithm>
#include <cmath>

namespace preview {
namespace {

using ui::Px;
using namespace visuals;

const char* const kNames[kElements] = {"Health bar", "Health", "Weapon", "Distance"};
const ImVec2 kNoPlace(-1e6f, -1e6f);

int g_pressed = -1;  // the button that is held down, which may still become a click or a drag
int g_dragged = -1;  // the element that follows the mouse

bool Fits(int element, int group) { return element != kWeaponName || group < kAnimals; }

// How far a point is from the box, on one of its sides.
float Away(int side, const ImRect& box, ImVec2 p) {
    return side == kLeft ? box.Min.x - p.x : side == kRight ? p.x - box.Max.x : side == kTop ? box.Min.y - p.y : p.y - box.Max.y;
}

int SideAt(const ImRect& box, ImVec2 p) {
    ImVec2 half = box.GetSize() * 0.5f, from = p - box.GetCenter();
    float x = from.x / std::max(half.x, 1.0f), y = from.y / std::max(half.y, 1.0f);
    return std::fabs(x) > std::fabs(y) ? (x < 0 ? kLeft : kRight) : (y < 0 ? kTop : kBottom);
}

// Puts an element where the mouse is: on the side of the box that it is at, between the others there.
bool Put(Style& style, int element, const ImRect& box, const ImRect* rooms, ImVec2 mouse) {
    int side = SideAt(box, mouse), others[kElements], count = 0, place = 0;
    for (int e = 0; e < kElements; e++)
        if (e != element && style.spots[e].side == side) others[count++] = e;
    std::stable_sort(others, others + count, [&](int a, int b) { return style.spots[a].order < style.spots[b].order; });
    for (int i = 0; i < count; i++) {
        int e = others[i];
        if (!style.spots[e].on || rooms[e].IsInverted()) continue;
        // Lines of text beside the box are below each other, all else is one after the other away from it.
        bool lines = (side == kLeft || side == kRight) && e != kHealthBar && element != kHealthBar;
        bool before = lines ? rooms[e].GetCenter().y < mouse.y : Away(side, box, rooms[e].GetCenter()) < Away(side, box, mouse);
        if (before) place = i + 1;
    }
    Spot before = style.spots[element];
    int order = 0;
    for (int i = 0; i <= count; i++) {
        if (i == place) style.spots[element] = {true, side, order++};
        if (i < count) style.spots[others[i]].order = order++;
    }
    const Spot& now = style.spots[element];
    return !before.on || before.side != now.side || before.order != now.order;
}

// A label that is lit while its element is on.
void Chip(ImDrawList* d, const ImRect& r, const char* name, bool on, bool hovered) {
    d->AddRectFilled(r.Min, r.Max, on ? ImGui::GetColorU32(ui::palette.lit, hovered ? 1.0f : 0.824f) : hovered ? ui::palette.fieldHovered : ui::palette.field, ui::Round(5));
    ImVec2 size = ImGui::CalcTextSize(name);
    d->AddText(ImFloor(r.GetCenter() - size * 0.5f), on ? (ui::ClaudeWare() ? ui::palette.text : IM_COL32(232, 242, 250, 255)) : ui::palette.muted, name);
}

// A window beside the menu. End it also when this returns false.
bool Begin(const char* name, ImVec2 menu, ImVec2 size) {
    ImVec2 screen = ImGui::GetIO().DisplaySize, window(Px(300), std::min(Px(590), screen.y));
    // To the right of the menu, or to the left when there is more room.
    float right = menu.x + size.x + Px(10), left = menu.x - Px(10) - window.x;
    float x = right + window.x <= screen.x || screen.x - right >= menu.x ? right : left;
    x = std::max(0.0f, std::min(x, screen.x - window.x));
    ImGui::SetNextWindowPos(ImVec2(x, std::max(0.0f, std::min(menu.y, screen.y - window.y))));
    ImGui::SetNextWindowSize(window);
    const ImVec2 padding = ui::Gamesense() ? ImVec2(Px(20), Px(18)) : ui::Standard() ? ImVec2(Px(8), ui::TitleHeight() + Px(8)) : ImVec2(Px(12), Px(10));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, padding);
    bool open = ImGui::Begin(name, nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings |
                                                                     ImGuiWindowFlags_NoFocusOnAppearing | ImGuiWindowFlags_NoScrollWithMouse);
    ImGui::PopStyleVar();
    if (open) ui::WindowBack(name);
    return open;
}

}  // namespace

bool Draw(int group, bool walls, ImVec2 menu, ImVec2 size) {
    static bool occluded = false;
    bool changed = false;
    const bool elements = group < kGroups;
    if (!Begin("Interactive ESP preview", menu, size)) {
        ImGui::End();
        return false;
    }
    ImDrawList* d = ImGui::GetWindowDrawList();
    ui::Title(elements ? "Interactive ESP preview" : "Preview");

    const int rows = elements ? 2 : 0;  // of buttons
    const float footer = (elements ? rows * Px(28) + (rows - 1) * Px(6) + Px(28) : 0) + (walls ? Px(36) : 0);
    ImVec2 room = ImGui::GetContentRegionAvail();
    ImRect picture(ImGui::GetCursorScreenPos(), ImGui::GetCursorScreenPos() + ImVec2(std::floor(room.x), std::floor(room.y - footer)));
    WantPreview(UINT(picture.GetWidth()), UINT(picture.GetHeight()), Px(100) / 100, group, walls && occluded);
    if (ID3D11ShaderResourceView* view = Preview())
        d->AddImageRounded(ImTextureRef(ImTextureID(reinterpret_cast<uintptr_t>(view))), picture.Min, picture.Max, ImVec2(0, 0), ImVec2(1, 1), IM_COL32_WHITE, ui::Round(6));
    d->AddRect(picture.Min, picture.Max, ImGui::GetColorU32(ImGuiCol_Border), ui::Round(6));

    if (elements) {
        Style& style = settings.groups[group];
        const PreviewPlaces& places = PlacesInPreview();
        auto at = [&](const float (&v)[4]) { return ImRect(ImLerp(picture.Min, picture.Max, ImVec2(v[0], v[1])), ImLerp(picture.Min, picture.Max, ImVec2(v[2], v[3]))); };
        const ImRect box = at(places.box);
        ImRect rooms[kElements];
        for (int e = 0; e < kElements; e++) rooms[e] = places.shown[e] ? at(places.elements[e]) : ImRect(-kNoPlace, kNoPlace);
        const ImVec2 mouse = ImGui::GetIO().MousePos;
        const bool ready = box.GetWidth() > 1;

        if (g_dragged < 0)
            for (int e = 0; e < kElements && ready; e++) {
                if (!style.spots[e].on || !places.shown[e]) continue;
                ImRect grab = rooms[e];
                grab.Expand(ImVec2(std::max(Px(3), (Px(12) - grab.GetWidth()) / 2), std::max(Px(1), (Px(12) - grab.GetHeight()) / 2)));
                ImGui::PushID(e);
                ImGui::SetCursorScreenPos(grab.Min);
                ImGui::InvisibleButton("element", grab.GetSize());
                ImGui::PopID();
                if (ImGui::IsItemActivated()) g_dragged = e;
                if (!ImGui::IsItemHovered()) continue;
                d->AddRect(grab.Min, grab.Max, ui::palette.accent, ui::Round(3));
                ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
            }

        // The elements as buttons: a click switches one on or off, and each can be dragged onto the figure.
        const float half = std::floor((picture.GetWidth() - Px(6)) / 2);
        for (int e = 0, n = 0; e < kElements; e++) {
            if (!Fits(e, group)) continue;
            ImVec2 corner(picture.Min.x + (n % 2) * (half + Px(6)), picture.Max.y + Px(8) + (n / 2) * Px(34));
            n++;
            ImGui::PushID(100 + e);
            ImGui::SetCursorScreenPos(corner);
            ImGui::InvisibleButton("switch", ImVec2(half, Px(28)));
            ImGui::PopID();
            Chip(d, ImRect(corner, corner + ImVec2(half, Px(28))), kNames[e], style.spots[e].on, ImGui::IsItemHovered());
            if (ImGui::IsItemActivated()) g_pressed = e;
            if (g_pressed == e && ImGui::IsItemDeactivated()) {
                style.spots[e].on = !style.spots[e].on;
                changed = true;
            }
        }
        ImVec2 below(picture.Min.x, picture.Max.y + Px(8) + rows * Px(34));
        d->AddText(ImGui::GetFont(), Px(13), below - ImVec2(0, Px(2)), ui::palette.muted, ui::CurrentTheme() != ui::kOriginal ? "Drag to place, drop off to remove." : "Click to switch, drag to place, drop off to remove.");

        if (g_pressed >= 0 && ImGui::IsMouseDragging(ImGuiMouseButton_Left, Px(5))) {
            g_dragged = g_pressed;
            g_pressed = -1;
        }
        if (g_dragged >= 0 && !Fits(g_dragged, group)) g_dragged = -1;
        if (g_dragged >= 0) {
            const bool inside = picture.Contains(mouse);
            if (ready && ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
                if (inside && ImGui::IsMouseDragging(ImGuiMouseButton_Left, Px(3))) Put(style, g_dragged, box, rooms, mouse);
                if (!inside) style.spots[g_dragged].on = false;
            }
            // The four places to drop it, with the one that it is at.
            const ImRect zones[kSides] = {{ImVec2(picture.Min.x, box.Min.y), ImVec2(box.Min.x, box.Max.y)}, {ImVec2(box.Max.x, box.Min.y), ImVec2(picture.Max.x, box.Max.y)},
                                          {ImVec2(box.Min.x, picture.Min.y), ImVec2(box.Max.x, box.Min.y)}, {ImVec2(box.Min.x, box.Max.y), ImVec2(box.Max.x, picture.Max.y)}};
            for (int side = 0; side < kSides && ready; side++) {
                ImRect zone = zones[side];
                zone.Expand(-Px(4));
                if (zone.IsInverted()) continue;
                bool here = inside && style.spots[g_dragged].side == side;
                d->AddRectFilled(zone.Min, zone.Max, here ? ImGui::GetColorU32(ui::palette.accent, 0.157f) : IM_COL32(255, 255, 255, 8), ui::Round(4));
                d->AddRect(zone.Min, zone.Max, here ? ImGui::GetColorU32(ui::palette.accent, 0.667f) : IM_COL32(255, 255, 255, 34), ui::Round(4));
            }
            ImDrawList* front = ImGui::GetForegroundDrawList();
            const char* name = inside ? kNames[g_dragged] : "Remove";
            ImVec2 text = ImGui::CalcTextSize(name), corner = ImFloor(mouse + ImVec2(Px(14), Px(12)));
            front->AddRectFilled(corner, corner + text + ImVec2(Px(16), Px(8)), ui::palette.floating, ui::Round(5));
            front->AddRect(corner, corner + text + ImVec2(Px(16), Px(8)), inside ? ui::palette.accent : IM_COL32(220, 80, 80, 255), ui::Round(5));
            front->AddText(corner + ImVec2(Px(8), Px(4)), IM_COL32_WHITE, name);
        }
    }
    if (!ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
        changed |= g_dragged >= 0;
        g_dragged = g_pressed = -1;
    }
    if (walls) {
        ImGui::SetCursorScreenPos(ImVec2(picture.Min.x, picture.Max.y + footer - Px(32)));
        ui::Switch("Occluded", &occluded);
    }
    ImGui::End();
    return changed;
}

void DrawModel(ImVec2 menu, ImVec2 size) {
    static avatar::Wish wish;
    if (!Begin("Model preview", menu, size)) {
        ImGui::End();
        return;
    }
    ImDrawList* d = ImGui::GetWindowDrawList();
    ui::Title("Model preview");
    const ImVec2 room = ImGui::GetContentRegionAvail();
    const float footer = Px(ui::Original() || ui::ClaudeWare() ? 92 : 78);
    const ImRect picture(ImGui::GetCursorScreenPos(), ImGui::GetCursorScreenPos() + ImVec2(std::floor(room.x), std::floor(room.y - footer)));
    ImGui::InvisibleButton("model", picture.GetSize(), ImGuiButtonFlags_MouseButtonLeft | ImGuiButtonFlags_MouseButtonRight);
    const ImGuiIO& io = ImGui::GetIO();
    const float meters = 2.1f / wish.zoom / picture.GetHeight();  // for each pixel, about
    if (ImGui::IsItemActive() && ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
        wish.yaw = std::remainder(wish.yaw + io.MouseDelta.x * 0.01f / (Px(100) / 100), 6.2831853f);
        wish.pitch = ImClamp(wish.pitch + io.MouseDelta.y * 0.01f / (Px(100) / 100), -1.4f, 1.4f);
    } else if (ImGui::IsItemActive() && ImGui::IsMouseDown(ImGuiMouseButton_Right)) {
        wish.x = ImClamp(wish.x - io.MouseDelta.x * meters, -1.0f, 1.0f);
        wish.z = ImClamp(wish.z + io.MouseDelta.y * meters, -1.2f, 1.2f);
    }
    if (ImGui::IsItemHovered()) {
        if (io.MouseWheel != 0) wish.zoom = ImClamp(wish.zoom * std::pow(1.15f, io.MouseWheel), 0.5f, 8.0f);
        if (ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left)) {
            wish.yaw = wish.pitch = wish.x = wish.z = 0;
            wish.zoom = 1;
        }
    }
    wish.width = UINT(picture.GetWidth());
    wish.height = UINT(picture.GetHeight());
    avatar::WantPreview(wish);
    d->AddRectFilled(picture.Min, picture.Max, ui::palette.picture, ui::Round(6));
    if (ID3D11ShaderResourceView* view = avatar::Preview())
        d->AddImageRounded(ImTextureRef(ImTextureID(reinterpret_cast<uintptr_t>(view))), picture.Min, picture.Max, ImVec2(0, 0), ImVec2(1, 1), IM_COL32_WHITE, ui::Round(6));
    else {
        const char* text = avatar::settings.file.empty() ? "No model chosen" : "No picture yet";
        d->AddText(ImFloor(picture.GetCenter() - ImGui::CalcTextSize(text) * 0.5f), ui::palette.muted, text);
    }
    d->AddRect(picture.Min, picture.Max, ImGui::GetColorU32(ImGuiCol_Border), ui::Round(6));
    ImGui::SetCursorScreenPos(ImVec2(picture.Min.x, picture.Max.y + Px(8)));
    static const char* const poses[] = {"Walking", "At rest", "As in the game"};
    ui::Choice("Pose", &wish.pose, poses, 3);
    const bool missing = wish.pose == avatar::Pose::kGame && !avatar::GamePose();
    ui::Hint("%s", missing ? "Only while you play in third person with the model on." : "Drag to turn, right button to move, wheel to zoom. Double click: back to the front.");
    ImGui::End();
}

}  // namespace preview

#include "crosshair.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>

#include "cheats/penetration.h"
#include "cheats/reticle.h"
#include "cheats/view.h"
#include "game/fade.h"
#include "game/log.h"
#include "imgui.h"

namespace crosshair {

Settings settings;

namespace {

std::wstring g_file;
bool g_suspended;
double g_angle;

const struct { const char* key; bool Settings::*value; } kSwitches[] = {{"on", &Settings::on}, {"dot", &Settings::dot}, {"hides", &Settings::hides}, {"turns", &Settings::turns}, {"walls", &Settings::walls}, {"walls.damage", &Settings::damage}};
const struct { const char* key; float (Settings::*value)[3]; } kColors[] = {{"color", &Settings::color}, {"walls.through", &Settings::through}, {"walls.stopped", &Settings::stopped}};
const struct { const char* key; float Settings::*value; float low, high; } kNumbers[] = {
    {"length", &Settings::length, 1, 32}, {"gap", &Settings::gap, 0, 24}, {"thickness", &Settings::thickness, 1, 10}, {"outline", &Settings::outline, 0, 4},
    {"dot.radius", &Settings::dotRadius, 1, 12}, {"right", &Settings::right, -200, 200}, {"down", &Settings::down, -200, 200},
    {"opacity", &Settings::opacity, 0.1f, 1}, {"speed", &Settings::speed, -360, 360}, {"square", &Settings::square, 1, 4}};

ImU32 Color(float alpha, float* color = settings.color) {
    const float* c = fade::Now(color);
    return ImGui::ColorConvertFloat4ToU32(ImVec4(c[0], c[1], c[2], alpha));
}

void DrawAt(ImDrawList& list, ImVec2 center, float strength, float* look = settings.color) {
    const Settings& s = settings;
    const float opacity = s.opacity * strength;
    const int first = list.VtxBuffer.Size;
    const float thickness = std::round(s.thickness), half = thickness / 2, gap = std::round(s.gap), end = gap + std::round(s.length);
    auto layer = [&](float border, ImU32 color) {
        auto bar = [&](float left, float top, float right, float bottom) {
            list.AddRectFilled(ImVec2(center.x + left - border, center.y + top - border), ImVec2(center.x + right + border, center.y + bottom + border), color);
        };
        if (s.shape == kDrawing) {
            s.drawing.Paint(list, center, std::round(s.square), border, color);
            return;
        }
        if (s.shape == kCross || s.shape == kTee) {
            bar(-end, -half, -gap, half);
            bar(gap, -half, end, half);
            bar(-half, gap, half, end);
            if (s.shape == kCross) bar(-half, -end, half, -gap);
        } else if (s.shape == kRing) {
            if (gap <= border) list.AddCircleFilled(center, gap + thickness + border, color);
            else list.AddCircle(center, gap + half, color, 0, thickness + 2 * border);
        }
        if (s.shape == kDot || s.dot) list.AddCircleFilled(center, std::round(s.dotRadius) + border, color);
    };
    const float outline = std::round(s.outline);
    if (outline > 0) layer(outline, IM_COL32(0, 0, 0, int(opacity * 255)));
    layer(0, Color(opacity, look));

    if (!s.turns || s.shape == kRing || s.shape == kDot) return;
    const float cosine = float(std::cos(g_angle * 3.14159265358979 / 180)), sine = float(std::sin(g_angle * 3.14159265358979 / 180));
    for (int i = first; i < list.VtxBuffer.Size; i++) {
        ImVec2& p = list.VtxBuffer[i].pos;
        const float x = p.x - center.x, y = p.y - center.y;
        p = ImVec2(center.x + x * cosine - y * sine, center.y + x * sine + y * cosine);
    }
}

// What the bullet does, next to the crosshair. Stays while aiming, when the crosshair itself is gone.
void DrawWall(ImDrawList& list, ImVec2 center, const entities::WallAhead& wall, float* look, bool dot) {
    const ImU32 color = Color(1, look), black = IM_COL32(0, 0, 0, 230);
    if (dot) {
        list.AddCircleFilled(center, 4, black);
        list.AddCircleFilled(center, 3, color);
    }
    if (!settings.damage) return;
    char text[64];
    if (wall.state == entities::kIsStopped) snprintf(text, sizeof(text), "no damage");
    else snprintf(text, sizeof(text), "%.0f damage (%.0f%%), %d %s", wall.damage, wall.part * 100, wall.walls, wall.walls == 1 ? "wall" : "walls");
    const float size = std::max(14.0f, std::round(ImGui::GetIO().DisplaySize.y / 72));
    ImFont* font = ImGui::GetFont();
    const ImVec2 wide = font->CalcTextSizeA(size, FLT_MAX, 0, text);
    const ImVec2 at(std::round(center.x - wide.x / 2), std::round(center.y + size * 2));
    for (int x = -1; x <= 1; x++) for (int y = -1; y <= 1; y++) if (x || y) list.AddText(font, size, ImVec2(at.x + x, at.y + y), black, text);
    list.AddText(font, size, at, color, text);
}

}  // namespace

void Load(HMODULE self) {
    fade::Add("crosshair.color", settings.color);
    fade::Add("crosshair.through", settings.through);
    fade::Add("crosshair.stopped", settings.stopped);
    wchar_t path[MAX_PATH];
    DWORD n = GetModuleFileNameW(self, path, MAX_PATH);
    if (!n || n >= MAX_PATH) return;
    g_file = path;
    g_file.resize(g_file.find_last_of(L'\\') + 1);
    g_file += L"crosshair.ini";
    FILE* f = _wfopen(g_file.c_str(), L"r");
    if (!f) return;
    char line[Drawing::kSide * Drawing::kSide + 64], key[32], text[Drawing::kSide * Drawing::kSide + 2];
    while (fgets(line, sizeof(line), f)) {
        if (sscanf(line, "%31s %962s", key, text) != 2) continue;
        static_assert(Drawing::kSide * Drawing::kSide + 1 == 962, "the length in the line above");
        if (!strcmp(key, "drawing")) {
            settings.drawing.Read(text);
            continue;
        }
        float v[3];
        const int count = sscanf(line, "%*s %f %f %f", &v[0], &v[1], &v[2]);
        if (count < 1) continue;
        for (auto& k : kSwitches) if (!strcmp(key, k.key)) settings.*k.value = v[0] != 0;
        for (auto& k : kNumbers) if (!strcmp(key, k.key) && v[0] >= k.low && v[0] <= k.high) settings.*k.value = v[0];
        if (!strcmp(key, "shape") && v[0] >= 0 && v[0] < kShapes) settings.shape = int(v[0]);
        if (!strcmp(key, "game") && v[0] >= 0 && v[0] < kGamesOwn) settings.gamesOwn = int(v[0]);
        for (auto& k : kColors) if (!strcmp(key, k.key) && count == 3) for (int i = 0; i < 3; i++) (settings.*k.value)[i] = std::min(std::max(v[i], 0.0f), 1.0f);
    }
    fclose(f);
}

void Save() {
    if (g_file.empty()) return;
    FILE* f = _wfopen(g_file.c_str(), L"w");
    if (!f) { Log("Could not write crosshair.ini"); return; }
    const Settings& s = settings;
    for (auto& k : kSwitches) fprintf(f, "%s %d\n", k.key, s.*k.value);
    for (auto& k : kNumbers) fprintf(f, "%s %.2f\n", k.key, s.*k.value);
    for (auto& k : kColors) fprintf(f, "%s %.3f %.3f %.3f\n", k.key, (s.*k.value)[0], (s.*k.value)[1], (s.*k.value)[2]);
    fprintf(f, "game %d\nshape %d\ndrawing %s\n", s.gamesOwn, s.shape, s.drawing.cells.c_str());
    fclose(f);
}

void SetSuspended(bool suspended) { g_suspended = suspended; }
bool Shown() { return settings.on && !g_suspended; }
bool ShowsWalls() { return settings.walls && !g_suspended; }
bool HidesGamesOwn() { return !g_suspended && (settings.gamesOwn == kHide || (settings.gamesOwn == kAuto && settings.on)); }
void Toggle() {
    settings.on = !settings.on;
    Save();
}

void Draw() {
    const ImGuiIO& io = ImGui::GetIO();
    if (settings.turns) g_angle = std::fmod(g_angle + double(std::min(io.DeltaTime, 1.0f)) * std::round(settings.speed), 360.0);
    else g_angle = 0;
    // Gone when the sights are halfway up.
    const float strength = settings.hides ? 1 - std::min(entities::Sights() * 2, 1.0f) : 1;
    const entities::ReticlePlace place = entities::PlaceOfReticle(io.DisplaySize.x, io.DisplaySize.y);
    const ImVec2 at(io.DisplaySize.x / 2 + std::round(place.right) + std::round(settings.right), io.DisplaySize.y / 2 + std::round(place.down) + std::round(settings.down));
    const entities::WallAhead wall = ShowsWalls() ? entities::CurrentWall() : entities::WallAhead();
    float* look = wall.state == entities::kGoesThrough ? settings.through : wall.state == entities::kIsStopped ? settings.stopped : settings.color;
    if (Shown() && strength > 0) DrawAt(*ImGui::GetBackgroundDrawList(), at, strength, look);
    if (wall.state != entities::kNoWall) DrawWall(*ImGui::GetBackgroundDrawList(), at, wall, look, !settings.on);
}

void Preview() {
    DrawAt(*ImGui::GetWindowDrawList(), BeginPreview(), 1);
    EndPreview();
}

bool Canvas() { return settings.drawing.Canvas(Color(1)); }

void Reset() {
    const Settings now = settings;
    settings = Settings();
    settings.on = now.on;
    settings.shape = now.shape;
    settings.drawing = now.drawing;
    settings.walls = now.walls;
}

}  // namespace crosshair

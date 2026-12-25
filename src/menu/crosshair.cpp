#include "crosshair.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>

#include "cheats/reticle.h"
#include "cheats/view.h"
#include "game/fade.h"
#include "game/log.h"
#include "imgui.h"
#include "widgets.h"

namespace crosshair {

Settings settings;

namespace {

std::wstring g_file;
bool g_suspended;
double g_angle;
std::string g_undo;            // the drawing before the last change
int g_lastX = -1, g_lastY = 0;  // where the line that is being drawn has got to

const struct { const char* key; bool Settings::*value; } kSwitches[] = {{"on", &Settings::on}, {"dot", &Settings::dot}, {"hides", &Settings::hides}, {"turns", &Settings::turns}};
const struct { const char* key; float Settings::*value; float low, high; } kNumbers[] = {
    {"length", &Settings::length, 1, 32}, {"gap", &Settings::gap, 0, 24}, {"thickness", &Settings::thickness, 1, 10}, {"outline", &Settings::outline, 0, 4},
    {"dot.radius", &Settings::dotRadius, 1, 12}, {"right", &Settings::right, -200, 200}, {"down", &Settings::down, -200, 200},
    {"opacity", &Settings::opacity, 0.1f, 1}, {"speed", &Settings::speed, -360, 360}, {"square", &Settings::square, 1, 4}};

bool Filled(int x, int y) { return settings.drawing[size_t(y * kSide + x)] == '1'; }
ImU32 Color(float alpha) {
    const float* c = fade::Now(settings.color);
    return ImGui::ColorConvertFloat4ToU32(ImVec4(c[0], c[1], c[2], alpha));
}

void DrawAt(ImDrawList& list, ImVec2 center, float strength) {
    const Settings& s = settings;
    const float opacity = s.opacity * strength;
    const int first = list.VtxBuffer.Size;
    const float thickness = std::round(s.thickness), half = thickness / 2, gap = std::round(s.gap), end = gap + std::round(s.length);
    auto layer = [&](float border, ImU32 color) {
        auto bar = [&](float left, float top, float right, float bottom) {
            list.AddRectFilled(ImVec2(center.x + left - border, center.y + top - border), ImVec2(center.x + right + border, center.y + bottom + border), color);
        };
        if (s.shape == kDrawing) {
            const float square = std::round(s.square), from = -kSide * square / 2;
            for (int y = 0; y < kSide; y++)
                for (int x = 0; x < kSide; x++) {
                    if (!Filled(x, y)) continue;
                    const int start = x;
                    while (x + 1 < kSide && Filled(x + 1, y)) x++;
                    bar(from + start * square, from + y * square, from + (x + 1) * square, from + (y + 1) * square);
                }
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
    layer(0, Color(opacity));

    if (!s.turns || s.shape == kRing || s.shape == kDot) return;
    const float cosine = float(std::cos(g_angle * 3.14159265358979 / 180)), sine = float(std::sin(g_angle * 3.14159265358979 / 180));
    for (int i = first; i < list.VtxBuffer.Size; i++) {
        ImVec2& p = list.VtxBuffer[i].pos;
        const float x = p.x - center.x, y = p.y - center.y;
        p = ImVec2(center.x + x * cosine - y * sine, center.y + x * sine + y * cosine);
    }
}

// Fills all squares between the last one and this one, so that fast movements leave no holes.
bool Stroke(int x, int y, char value) {
    if (g_lastX < 0) g_lastX = x, g_lastY = y;
    const int dx = x - g_lastX, dy = y - g_lastY, steps = std::max({1, std::abs(dx), std::abs(dy)});
    bool changed = false;
    for (int i = 0; i <= steps; i++) {
        const long column = g_lastX + std::lround(double(dx * i) / steps), row = g_lastY + std::lround(double(dy * i) / steps);
        char& square = settings.drawing[size_t(row * kSide + column)];
        changed |= square != value;
        square = value;
    }
    g_lastX = x;
    g_lastY = y;
    return changed;
}

}  // namespace

void Load(HMODULE self) {
    fade::Add("crosshair.color", settings.color);
    wchar_t path[MAX_PATH];
    DWORD n = GetModuleFileNameW(self, path, MAX_PATH);
    if (!n || n >= MAX_PATH) return;
    g_file = path;
    g_file.resize(g_file.find_last_of(L'\\') + 1);
    g_file += L"crosshair.ini";
    FILE* f = _wfopen(g_file.c_str(), L"r");
    if (!f) return;
    char line[kSide * kSide + 64], key[32], text[kSide * kSide + 2];
    while (fgets(line, sizeof(line), f)) {
        if (sscanf(line, "%31s %962s", key, text) != 2) continue;
        static_assert(kSide * kSide + 1 == 962, "the length in the line above");
        if (!strcmp(key, "drawing")) {
            if (strlen(text) == size_t(kSide * kSide) && strspn(text, "01") == strlen(text)) settings.drawing = text;
            continue;
        }
        float v[3];
        const int count = sscanf(line, "%*s %f %f %f", &v[0], &v[1], &v[2]);
        if (count < 1) continue;
        for (auto& k : kSwitches) if (!strcmp(key, k.key)) settings.*k.value = v[0] != 0;
        for (auto& k : kNumbers) if (!strcmp(key, k.key) && v[0] >= k.low && v[0] <= k.high) settings.*k.value = v[0];
        if (!strcmp(key, "shape") && v[0] >= 0 && v[0] < kShapes) settings.shape = int(v[0]);
        if (!strcmp(key, "color") && count == 3) for (int i = 0; i < 3; i++) settings.color[i] = std::min(std::max(v[i], 0.0f), 1.0f);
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
    fprintf(f, "shape %d\ncolor %.3f %.3f %.3f\ndrawing %s\n", s.shape, s.color[0], s.color[1], s.color[2], s.drawing.c_str());
    fclose(f);
}

void SetSuspended(bool suspended) { g_suspended = suspended; }
bool Shown() { return settings.on && !g_suspended; }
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
    if (Shown() && strength > 0) DrawAt(*ImGui::GetBackgroundDrawList(), at, strength);
}

void Preview() {
    const ImVec2 at = ImGui::GetCursorScreenPos(), size(ImGui::GetContentRegionAvail().x, ui::Px(130));
    const ImVec2 end(at.x + size.x, at.y + size.y);
    ImDrawList& list = *ImGui::GetWindowDrawList();
    const ImU32 dark = IM_COL32(15, 28, 43, 255), light = IM_COL32(208, 191, 152, 255);  // it has to be seen on both
    list.PushClipRect(at, end, true);
    list.AddRectFilledMultiColor(at, end, dark, light, light, dark);
    DrawAt(list, ImVec2(std::floor(at.x + size.x / 2), std::floor(at.y + size.y / 2)), 1);
    list.PopClipRect();
    ImGui::Dummy(size);
}

bool Canvas() {
    const float square = std::max(ImGui::GetContentRegionAvail().x / kSide, 1.0f), size = square * kSide;
    const ImVec2 at = ImGui::GetCursorScreenPos(), end(at.x + size, at.y + size), mouse = ImGui::GetIO().MousePos;
    ImGui::InvisibleButton("##canvas", ImVec2(size, size), ImGuiButtonFlags_MouseButtonLeft | ImGuiButtonFlags_MouseButtonRight);
    const bool erases = ImGui::IsMouseDown(ImGuiMouseButton_Right);
    if (ImGui::IsItemActivated()) {
        g_undo = settings.drawing;
        g_lastX = -1;
    }
    bool changed = false;
    if (ImGui::IsItemActive() && (erases || ImGui::IsMouseDown(ImGuiMouseButton_Left)) && mouse.x >= at.x && mouse.y >= at.y && mouse.x < end.x && mouse.y < end.y)
        changed = Stroke(std::min(int((mouse.x - at.x) / square), kSide - 1), std::min(int((mouse.y - at.y) / square), kSide - 1), erases ? '0' : '1');
    else
        g_lastX = -1;

    ImDrawList& list = *ImGui::GetWindowDrawList();
    list.AddRectFilled(at, end, IM_COL32(18, 28, 42, 255));
    const ImU32 color = Color(1);
    const int middle = kSide / 2;
    for (int y = 0; y < kSide; y++)
        for (int x = 0; x < kSide; x++) {
            const ImVec2 from(at.x + square * float(x), at.y + square * float(y)), to(from.x + square, from.y + square);
            if (Filled(x, y)) list.AddRectFilled(from, to, color);
            else if (x == middle || y == middle) list.AddRectFilled(from, to, IM_COL32(32, 50, 70, 255));
        }
    for (int i = 0; i <= kSide; i++) {
        const float off = float(i) * square;
        list.AddLine(ImVec2(at.x + off, at.y), ImVec2(at.x + off, end.y), IM_COL32(108, 141, 165, 50));
        list.AddLine(ImVec2(at.x, at.y + off), ImVec2(end.x, at.y + off), IM_COL32(108, 141, 165, 50));
    }
    const ImVec2 center(at.x + middle * square, at.y + middle * square);
    list.AddRect(center, ImVec2(center.x + square, center.y + square), IM_COL32(255, 197, 95, 255));
    return changed;
}

bool CanUndo() { return !g_undo.empty(); }
void Undo() { if (CanUndo()) settings.drawing.swap(g_undo); }
void Clear() {
    if (settings.drawing.find('1') == std::string::npos) return;
    g_undo = settings.drawing;
    settings.drawing.assign(size_t(kSide * kSide), '0');
}
void Reset() {
    const Settings now = settings;
    settings = Settings();
    settings.on = now.on;
    settings.shape = now.shape;
    settings.drawing = now.drawing;
}

}  // namespace crosshair

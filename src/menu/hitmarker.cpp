#include "hitmarker.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>

#include "cheats/damage.h"
#include "cheats/reticle.h"
#include "game/fade.h"
#include "game/log.h"

namespace hitmarker {
namespace {

std::wstring g_file;
bool g_suspended;

const struct { const char* key; float Settings::*value; float low, high; } kNumbers[] = {
    {"opacity", &Settings::opacity, 0.1f, 1}, {"square", &Settings::square, 1, 4}, {"outline", &Settings::outline, 0, 4},
    {"show", &Settings::show, 0, 2}, {"fade", &Settings::fade, 0, 2}};

// Four strokes that leave the middle free.
std::string Cross() {
    constexpr int kSide = Drawing::kSide, kMiddle = kSide / 2;
    std::string cells(kSide * kSide, '0');
    for (int away = 4; away <= 11; away++)
        for (int x : {-1, 1}) for (int y : {-1, 1})
            for (int wide = 0; wide < 2; wide++) cells[size_t((kMiddle + y * away) * kSide + kMiddle + x * (away + wide))] = '1';
    return cells;
}

ImU32 Color(float alpha) {
    const float* c = fade::Now(settings.color);
    return ImGui::ColorConvertFloat4ToU32(ImVec4(c[0], c[1], c[2], alpha));
}

void DrawAt(ImDrawList& list, ImVec2 center, float strength) {
    const float opacity = settings.opacity * strength, square = std::round(settings.square), outline = std::round(settings.outline);
    // The outline would shine through while it fades, but that is too short to be seen.
    if (outline > 0) settings.drawing.Paint(list, center, square, outline, IM_COL32(0, 0, 0, int(opacity * 255)));
    settings.drawing.Paint(list, center, square, 0, Color(opacity));
}

}  // namespace

Settings::Settings() { drawing.cells = Cross(); }
Settings settings;

void Load(HMODULE self) {
    fade::Add("hitmarker.color", settings.color);
    wchar_t path[MAX_PATH];
    DWORD n = GetModuleFileNameW(self, path, MAX_PATH);
    if (!n || n >= MAX_PATH) return;
    g_file = path;
    g_file.resize(g_file.find_last_of(L'\\') + 1);
    g_file += L"hitmarker.ini";
    FILE* f = _wfopen(g_file.c_str(), L"r");
    if (!f) return;
    char line[Drawing::kSide * Drawing::kSide + 64], key[32], text[Drawing::kSide * Drawing::kSide + 2];
    while (fgets(line, sizeof(line), f)) {
        if (sscanf(line, "%31s %962s", key, text) != 2) continue;
        static_assert(sizeof(text) == 963, "the length in the line above");
        if (!strcmp(key, "drawing")) { settings.drawing.Read(text); continue; }
        float v[3];
        const int count = sscanf(line, "%*s %f %f %f", &v[0], &v[1], &v[2]);
        if (count < 1) continue;
        if (!strcmp(key, "on")) settings.on = v[0] != 0;
        for (auto& k : kNumbers) if (!strcmp(key, k.key) && v[0] >= k.low && v[0] <= k.high) settings.*k.value = v[0];
        if (!strcmp(key, "color") && count == 3) for (int i = 0; i < 3; i++) settings.color[i] = std::min(std::max(v[i], 0.0f), 1.0f);
    }
    fclose(f);
}

void Save() {
    if (g_file.empty()) return;
    FILE* f = _wfopen(g_file.c_str(), L"w");
    if (!f) { Log("Could not write hitmarker.ini"); return; }
    const Settings& s = settings;
    fprintf(f, "on %d\n", s.on);
    for (auto& k : kNumbers) fprintf(f, "%s %.2f\n", k.key, s.*k.value);
    fprintf(f, "color %.3f %.3f %.3f\ndrawing %s\n", s.color[0], s.color[1], s.color[2], s.drawing.cells.c_str());
    fclose(f);
}

void SetSuspended(bool suspended) { g_suspended = suspended; }
bool Wanted() { return settings.on && !g_suspended; }

void Draw() {
    if (!Wanted()) return;
    const float since = entities::SinceHit();
    const float strength = since <= settings.show ? 1 : 1 - (since - settings.show) / std::max(settings.fade, 0.001f);
    if (!(strength > 0)) return;
    const ImGuiIO& io = ImGui::GetIO();
    const entities::ReticlePlace place = entities::PlaceOfReticle(io.DisplaySize.x, io.DisplaySize.y);
    DrawAt(*ImGui::GetBackgroundDrawList(), ImVec2(io.DisplaySize.x / 2 + std::round(place.right), io.DisplaySize.y / 2 + std::round(place.down)), strength);
}

void Preview() {
    DrawAt(*ImGui::GetWindowDrawList(), BeginPreview(), 1);
    EndPreview();
}

bool Canvas() { return settings.drawing.Canvas(Color(1)); }
void DrawCross() { settings.drawing.Replace(Cross()); }

}  // namespace hitmarker

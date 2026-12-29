#include "custom.h"
#include "game/fade.h"
#include "game/log.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <string>

namespace custom {

const char* const kPartNames[kParts] = {"Title bar", "Title text", "Accent", "Lines", "Background", "Text", "Grey text", "Controls", "Controls, hovered", "Slider knobs", "Lists and popups", "Edges"};
Look look;

namespace {

std::wstring g_file;
const char* const kKeys[kParts] = {"titlebar", "titletext", "accent", "lines", "background", "text", "greytext", "controls", "hovered", "knobs", "lists", "edges"};
const struct { const char* key; float Look::*value; float low, high; } kNumbers[] = {
    {"font", &Look::font, 0, 6}, {"textsize", &Look::text, 12, 18}, {"scale", &Look::scale, 0.7f, 1.6f}, {"opacity", &Look::opacity, 0.3f, 1}, {"corners", &Look::corners, 0, 10},
    {"edge", &Look::edge, 0, 4}, {"gap", &Look::gap, 0, 14}, {"field", &Look::field, 120, 400}, {"width", &Look::width, 600, 1400}, {"height", &Look::height, 400, 1200}};

}  // namespace

void Load(HMODULE self) {
    for (int i = 0; i < kParts; i++) fade::Add((std::string("menu.") + kKeys[i]).c_str(), look.colors[i]);
    wchar_t path[MAX_PATH];
    DWORD n = GetModuleFileNameW(self, path, MAX_PATH);
    if (!n || n >= MAX_PATH) return;
    g_file = path;
    g_file.resize(g_file.find_last_of(L'\\') + 1);
    g_file += L"imgui-theme.ini";
    FILE* f = _wfopen(g_file.c_str(), L"r");
    if (!f) return;
    char line[160], key[32];
    while (fgets(line, sizeof(line), f)) {
        float v[3];
        const int count = sscanf(line, "%31s %f %f %f", key, &v[0], &v[1], &v[2]) - 1;
        if (count < 1) continue;
        for (auto& k : kNumbers) if (count == 1 && !strcmp(key, k.key) && v[0] >= k.low && v[0] <= k.high) look.*k.value = v[0];
        for (int part = 0; count == 3 && part < kParts; part++)
            if (!strcmp(key, kKeys[part]))
                for (int i = 0; i < 3; i++) if (std::isfinite(v[i])) look.colors[part][i] = std::min(std::max(v[i], 0.0f), 1.0f);
    }
    fclose(f);
}

void Save() {
    if (g_file.empty()) return;
    FILE* f = _wfopen(g_file.c_str(), L"w");
    if (!f) { Log("Could not write imgui-theme.ini"); return; }
    for (auto& k : kNumbers) fprintf(f, "%s %.3f\n", k.key, look.*k.value);
    for (int i = 0; i < kParts; i++) fprintf(f, "%s %.3f %.3f %.3f\n", kKeys[i], look.colors[i][0], look.colors[i][1], look.colors[i][2]);
    fclose(f);
}

void Reset() {
    look = Look();  // the colors stay where they are, as fade.h knows them by their address
    for (auto& color : look.colors) if (fade::Fade* f = fade::Of(color)) *f = fade::Fade();
}

}  // namespace custom

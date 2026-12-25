#include "fade.h"
#include "log.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>
#include <unordered_map>

namespace fade {
namespace {

struct Entry {
    std::string key;
    Fade fade;
    float shown[3] = {};
};
std::unordered_map<float*, Entry> g_colors;  // only grows before the hooks are there
std::wstring g_file;

}  // namespace

void Add(const char* key, float* rgb) { g_colors[rgb].key = key; }

std::vector<Color> All() {
    std::vector<Color> all;
    for (auto& c : g_colors) all.push_back({c.second.key, c.first, &c.second.fade});
    std::sort(all.begin(), all.end(), [](const Color& a, const Color& b) { return a.key < b.key; });
    return all;
}

Fade* Of(const float* rgb) {
    auto it = g_colors.find(const_cast<float*>(rgb));
    return it == g_colors.end() ? nullptr : &it->second.fade;
}

const float* Now(const float* rgb) {
    auto it = g_colors.find(const_cast<float*>(rgb));
    if (it == g_colors.end() || !it->second.fade.on) return rgb;
    Entry& e = it->second;
    // One clock for all, so colors with the same speed always match.
    double rounds = double(GetTickCount64()) / 1000 / e.fade.seconds;
    float hue = float(rounds - std::floor(rounds)) * 6;
    const float middle[3] = {3, 2, 4};  // red, green and blue are full or gone within one step of these hues
    for (int i = 0; i < 3; i++) {
        float away = std::fabs(hue - middle[i]);
        e.shown[i] = std::min(std::max(i ? 2 - away : away - 1, 0.0f), 1.0f);
    }
    return e.shown;
}

void Load(HMODULE self) {
    wchar_t path[MAX_PATH];
    DWORD n = GetModuleFileNameW(self, path, MAX_PATH);
    if (!n || n >= MAX_PATH) return;
    g_file = path;
    g_file.resize(g_file.find_last_of(L'\\') + 1);
    g_file += L"fades.ini";
    FILE* f = _wfopen(g_file.c_str(), L"r");
    if (!f) return;
    char line[128], key[64];
    int on;
    float seconds;
    while (fgets(line, sizeof(line), f)) {
        if (sscanf(line, "%63s %d %f", key, &on, &seconds) != 3) continue;
        for (auto& c : g_colors) {
            if (c.second.key != key) continue;
            c.second.fade.on = on != 0;
            if (seconds >= 1 && seconds <= 60) c.second.fade.seconds = seconds;
        }
    }
    fclose(f);
}

void Save() {
    if (g_file.empty()) return;
    FILE* f = _wfopen(g_file.c_str(), L"w");
    if (!f) { Log("Could not write fades.ini"); return; }
    for (auto& c : g_colors) fprintf(f, "%s %d %f\n", c.second.key.c_str(), c.second.fade.on, c.second.fade.seconds);
    fclose(f);
}

}  // namespace fade

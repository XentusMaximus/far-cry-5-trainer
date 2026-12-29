#include "tracermark.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>

#include "cheats/visuals.h"
#include "game/fade.h"
#include "game/log.h"
#include "hitmarker.h"

namespace tracermark {

Settings settings;

namespace {

std::wstring g_file;

const struct { const char* key; bool Settings::*value; } kSwitches[] = {
    {"on", &Settings::on}, {"dot", &Settings::dot}, {"glow", &Settings::glow}, {"turns", &Settings::turns}, {"own.time", &Settings::ownTime}};
const struct { const char* key; float Settings::*value; float low, high; } kNumbers[] = {
    {"length", &Settings::length, 1, 40}, {"gap", &Settings::gap, 0, 24}, {"thickness", &Settings::thickness, 0.5f, 10}, {"outline", &Settings::outline, 0, 4},
    {"dot.radius", &Settings::dotRadius, 1, 12}, {"opacity", &Settings::opacity, 0.1f, 1}, {"speed", &Settings::speed, -360, 360},
    {"square", &Settings::square, 1, 4}, {"show", &Settings::show, 0, 10}, {"fade", &Settings::fade, 0, 10}};

ImU32 Color(float alpha) {
    const float* c = fade::Now(settings.color);
    return ImGui::ColorConvertFloat4ToU32(ImVec4(c[0], c[1], c[2], alpha));
}

void Paint(ImDrawList& list, ImVec2 center, const Piece& p, float border, ImU32 color) {
    const ImVec2 middle(center.x + p.x, center.y + p.y);
    if (p.ring) {
        const float inner = p.wide - p.high - border, outer = p.wide + p.high + border;
        if (inner <= 0) list.AddCircleFilled(middle, outer, color);
        else list.AddCircle(middle, p.wide, color, 0, outer - inner);
        return;
    }
    const float wide = p.wide + border, high = p.high + border;
    if (p.sine == 0) {
        list.AddRectFilled(ImVec2(middle.x - wide, middle.y - high), ImVec2(middle.x + wide, middle.y + high), color);
        return;
    }
    auto corner = [&](float x, float y) { return ImVec2(middle.x + x * p.cosine - y * p.sine, middle.y + x * p.sine + y * p.cosine); };
    list.AddQuadFilled(corner(-wide, -high), corner(wide, -high), corner(wide, high), corner(-wide, high), color);
}

}  // namespace

const std::vector<Piece>& Pieces(float height) {
    static std::vector<Piece> pieces;
    pieces.clear();
    const Settings& s = settings;
    const float scale = height > 0 ? height / 1080 : 1;
    const bool turned = s.turns && s.shape != kRing && s.shape != kDot;
    const double degrees = (s.shape == kX ? 45 : 0) + (turned ? std::fmod(double(GetTickCount64() % 3600000) / 1000 * std::round(s.speed), 360.0) : 0);
    const float cosine = degrees == 0 ? 1 : float(std::cos(degrees * 3.14159265358979 / 180)), sine = degrees == 0 ? 0 : float(std::sin(degrees * 3.14159265358979 / 180));
    auto add = [&](float left, float top, float right, float bottom) {
        const float x = (left + right) / 2, y = (top + bottom) / 2;
        pieces.push_back({x * cosine - y * sine, x * sine + y * cosine, (right - left) / 2, (bottom - top) / 2, cosine, sine, false});
    };
    if (s.shape == kDrawing) {
        const float square = std::max(std::round(std::round(s.square) * scale), 1.0f), from = std::floor(-Drawing::kSide * square / 2);
        s.drawing.EachRow([&](int first, int past, int y) { add(from + float(first) * square, from + float(y) * square, from + float(past) * square, from + float(y + 1) * square); });
        return pieces;
    }
    // Straight lines end between pixels, so that they are sharp.
    auto size = [&](float value) { return degrees == 0 ? std::round(value * scale) : value * scale; };
    const float thickness = std::max(size(s.thickness), degrees == 0 ? 1.0f : 0.5f), gap = size(s.gap), end = gap + std::max(size(s.length), 1.0f);
    const float before = degrees == 0 ? std::floor(thickness / 2) : thickness / 2, after = thickness - before;
    if (s.shape == kX || s.shape == kCross || s.shape == kTee) {
        add(-end, -before, -gap, after);
        add(gap, -before, end, after);
        add(-before, gap, after, end);
        if (s.shape != kTee) add(-before, -end, after, -gap);
    } else if (s.shape == kRing) {
        pieces.push_back({0, 0, gap + thickness / 2, thickness / 2, 1, 0, true});
    }
    if (s.shape == kDot || s.dot) pieces.push_back({0, 0, 0, std::max(s.dotRadius * scale, 0.5f), 1, 0, true});
    return pieces;
}

float Outline(float height) { return settings.outline < 0.5f ? 0 : std::max(std::round(std::round(settings.outline) * height / 1080), 1.0f); }
float Glow(float height) { return settings.glow && settings.shape != kDrawing ? settings.thickness * 3 * height / 1080 : 0; }

void Load(HMODULE self) {
    fade::Add("tracers.marks", settings.color);
    settings.drawing = hitmarker::Settings().drawing;  // an X to begin with
    wchar_t path[MAX_PATH];
    DWORD n = GetModuleFileNameW(self, path, MAX_PATH);
    if (!n || n >= MAX_PATH) return;
    g_file = path;
    g_file.resize(g_file.find_last_of(L'\\') + 1);
    g_file += L"tracer-mark.ini";
    FILE* f = _wfopen(g_file.c_str(), L"r");
    if (!f) {
        const visuals::OldMark& old = visuals::oldMark;
        if (!old.known) return;
        settings.on = old.on;
        settings.gap = std::min(old.size * 0.4f, 24.0f);
        settings.length = old.size * 0.6f;
        settings.thickness = std::min(std::max(old.width, 0.5f), 10.0f);
        memcpy(settings.color, old.color, sizeof(settings.color));
        Save();
        return;
    }
    char line[Drawing::kSide * Drawing::kSide + 64], key[32], text[Drawing::kSide * Drawing::kSide + 2];
    while (fgets(line, sizeof(line), f)) {
        if (sscanf(line, "%31s %962s", key, text) != 2) continue;
        static_assert(sizeof(text) == 963, "the length in the line above");
        if (!strcmp(key, "drawing")) { settings.drawing.Read(text); continue; }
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
    if (!f) { Log("Could not write tracer-mark.ini"); return; }
    const Settings& s = settings;
    for (auto& k : kSwitches) fprintf(f, "%s %d\n", k.key, s.*k.value);
    for (auto& k : kNumbers) fprintf(f, "%s %.2f\n", k.key, s.*k.value);
    fprintf(f, "shape %d\ncolor %.3f %.3f %.3f\ndrawing %s\n", s.shape, s.color[0], s.color[1], s.color[2], s.drawing.cells.c_str());
    fclose(f);
}

void Preview() {
    const ImVec2 center = BeginPreview();
    ImDrawList& list = *ImGui::GetWindowDrawList();
    const float height = ImGui::GetIO().DisplaySize.y, outline = Outline(height), glow = Glow(height);
    const std::vector<Piece>& pieces = Pieces(height);
    if (outline > 0) for (const Piece& p : pieces) Paint(list, center, p, outline, IM_COL32(0, 0, 0, int(settings.opacity * 255)));
    constexpr int kSteps = 6;
    for (int i = 0; glow > 0 && i < kSteps; i++) for (const Piece& p : pieces) Paint(list, center, p, glow * float(kSteps - i) / kSteps * 0.7f, Color(settings.opacity * 0.05f));
    for (const Piece& p : pieces) Paint(list, center, p, 0, Color(settings.opacity));
    EndPreview();
}

bool Canvas() { return settings.drawing.Canvas(Color(1)); }

void Reset() {
    const Settings now = settings;
    settings = Settings();
    settings.on = now.on;
    settings.shape = now.shape;
    settings.drawing = now.drawing;
}

}  // namespace tracermark

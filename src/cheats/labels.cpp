#include "labels.h"
#include "game/fade.h"

#include <windows.h>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <string>

namespace labels {

using visuals::Spot;

// ---------------------------------------------------------------- letters

bool MakeFont(int size, int edge, Font& font) {
    font = {};
    HDC dc = CreateCompatibleDC(nullptr);
    if (!dc) return false;
    HFONT letters = CreateFontW(-size, 0, 0, 0, FW_SEMIBOLD, FALSE, FALSE, FALSE, DEFAULT_CHARSET, OUT_TT_PRECIS, CLIP_DEFAULT_PRECIS, ANTIALIASED_QUALITY,
                                DEFAULT_PITCH | FF_SWISS, L"Segoe UI");
    HGDIOBJ oldFont = SelectObject(dc, letters);
    TEXTMETRICW metrics = {};
    GetTextMetricsW(dc, &metrics);
    const int pad = edge + 1, cell = metrics.tmHeight + 2 * pad, width = size > 40 ? 2048 : 1024;

    std::vector<wchar_t> wanted;
    auto range = [&](int from, int to) { for (int c = from; c <= to; c++) wanted.push_back(wchar_t(c)); };
    range(0x20, 0x7E);
    range(0xA0, 0x17F);   // western and central Europe
    range(0x400, 0x45F);  // Cyrillic
    range(0x2010, 0x2019);
    std::vector<WORD> known(wanted.size());
    GetGlyphIndicesW(dc, wanted.data(), int(wanted.size()), known.data(), GGI_MARK_NONEXISTING_GLYPHS);
    int x = 0, y = 0;
    for (size_t i = 0; i < wanted.size(); i++) {
        SIZE room = {};
        if (known[i] == 0xFFFF || !GetTextExtentPoint32W(dc, &wanted[i], 1, &room)) continue;
        if (x + room.cx + 2 * pad > width) { x = 0; y += cell; }
        font.glyphs[wanted[i]] = {x + pad, y + pad, int(room.cx)};
        x += room.cx + 2 * pad;
    }
    const int height = y + cell;

    BITMAPINFO info = {};
    info.bmiHeader.biSize = sizeof(info.bmiHeader);
    info.bmiHeader.biWidth = width;
    info.bmiHeader.biHeight = -height;  // from the top
    info.bmiHeader.biPlanes = 1;
    info.bmiHeader.biBitCount = 32;
    void* bits = nullptr;
    HBITMAP picture = CreateDIBSection(dc, &info, DIB_RGB_COLORS, &bits, nullptr, 0);
    bool ok = picture && bits && !font.glyphs.empty();
    if (ok) {
        HGDIOBJ oldPicture = SelectObject(dc, picture);
        memset(bits, 0, size_t(width) * height * 4);
        SetBkMode(dc, TRANSPARENT);
        SetTextColor(dc, RGB(255, 255, 255));
        for (const auto& g : font.glyphs) TextOutW(dc, g.second.x, g.second.y, &g.first, 1);
        GdiFlush();
        const auto* from = static_cast<const unsigned char*>(bits);
        auto covered = [&](int px, int py) { return px < 0 || py < 0 || px >= width || py >= height ? 0 : int(from[(py * width + px) * 4 + 1]); };
        font.pixels.resize(size_t(width) * height * 2);
        for (int py = 0; py < height; py++)
            for (int px = 0; px < width; px++) {
                int around = 0;
                for (int dy = -edge; dy <= edge; dy++)
                    for (int dx = -edge; dx <= edge; dx++) around = std::max(around, covered(px + dx, py + dy));
                font.pixels[(py * width + px) * 2] = static_cast<unsigned char>(covered(px, py));
                font.pixels[(py * width + px) * 2 + 1] = static_cast<unsigned char>(around);
            }
        SelectObject(dc, oldPicture);
        font.size = size;
        font.edge = edge;
        font.line = metrics.tmHeight - metrics.tmInternalLeading / 2;
        font.width = unsigned(width);
        font.height = unsigned(height);
    }
    if (picture) DeleteObject(picture);
    SelectObject(dc, oldFont);
    DeleteObject(letters);
    DeleteDC(dc);
    return ok;
}

// ---------------------------------------------------------------- places

static std::wstring TextOf(int element, const entities::Person& p) {
    wchar_t text[64] = L"";
    if (element == visuals::kHealthNumber && p.maxHealth > 0) swprintf(text, 64, L"%d", int(std::ceil(p.health)));
    if (element == visuals::kDistance && p.distance > 0) swprintf(text, 64, L"%d m", int(p.distance + 0.5f));
    if (element == visuals::kWeaponName) MultiByteToWideChar(CP_UTF8, 0, p.weapon, -1, text, 64);
    return text;
}

static const Font::Glyph* Find(const Font& font, wchar_t c) {
    auto it = font.glyphs.find(c);
    if (it == font.glyphs.end()) it = font.glyphs.find(L'?');
    return it == font.glyphs.end() ? nullptr : &it->second;
}

static float WidthOf(const Font& font, const std::wstring& text) {
    int width = 0;
    for (wchar_t c : text) if (const Font::Glyph* g = Find(font, c)) width += g->width;
    return float(width);
}

void Add(const visuals::Style& style, const entities::Person& p, int person, const Font& font, float unit, std::vector<Quad>& quads, std::vector<Room>* rooms) {
    using namespace visuals;
    const float thick = std::max(1.0f, std::round(unit * style.barWidth)), gap = std::max(3.0f, std::round(unit * 3)), edge = float(font.edge);
    const float health = p.maxHealth > 0 ? std::min(std::max(p.health / p.maxHealth, 0.0f), 1.0f) : 0;
    const float* rgb = fade::Now(style.text);

    auto add = [&](const float (&points)[4], const float (&pixels)[4], const float (&texels)[4], const float (&color)[4]) {
        Quad q;
        memcpy(q.points, points, 16);
        memcpy(q.pixels, pixels, 16);
        memcpy(q.texels, texels, 16);
        memcpy(q.color, color, 16);
        q.person[0] = float(person);
        q.person[1] = q.person[2] = q.person[3] = 0;
        quads.push_back(q);
    };
    auto room = [&](int element, const float (&points)[4], const float (&pixels)[4]) {
        if (!rooms) return;
        Room r;
        r.element = element;
        memcpy(r.points, points, 16);
        memcpy(r.pixels, pixels, 16);
        rooms->push_back(r);
    };
    // The top left corner of the text is at these pixels from the point x, y of the box.
    auto write = [&](int element, const std::wstring& text, float width, float x, float y, float left, float top) {
        const float points[4] = {x, y, x, y}, all[4] = {left, top, left + width, top + float(font.line)};
        room(element, points, all);
        for (wchar_t c : text) {
            const Font::Glyph* g = Find(font, c);
            if (!g) continue;
            if (c != L' ') {
                const float pixels[4] = {left - edge, top - edge, left + float(g->width) + edge, top + float(font.line) + edge};
                const float texels[4] = {float(g->x) - edge, float(g->y) - edge, float(g->x + g->width) + edge, float(g->y + font.line) + edge};
                const float color[4] = {rgb[0], rgb[1], rgb[2], 1};
                add(points, pixels, texels, color);
            }
            left += float(g->width);
        }
    };
    const float none[4] = {-1, -1, -1, -1}, dark[4] = {0, 0, 0, 0.7f}, full[4] = {std::min(2 - 2 * health, 1.0f), std::min(2 * health, 1.0f), 0.1f, 1};

    for (int side = 0; side < kSides; side++) {
        int here[kElements], count = 0;
        for (int e = 0; e < kElements; e++) {
            if (!style.spots[e].on || style.spots[e].side != side) continue;
            if (e == kHealthBar ? p.maxHealth <= 0 : TextOf(e, p).empty()) continue;
            here[count++] = e;
        }
        std::stable_sort(here, here + count, [&](int a, int b) { return style.spots[a].order < style.spots[b].order; });
        const bool upright = side == kLeft || side == kRight;  // columns beside the box, or rows above and below it
        float away = gap;  // how far from the box the next one starts
        for (int i = 0; i < count; i++) {
            if (here[i] == kHealthBar) {
                float from = side == kLeft || side == kTop ? -away - thick : away, to = from + thick;
                float edgeAt = side == kRight || side == kBottom ? 1.0f : 0.0f;
                if (upright) {
                    const float points[4] = {edgeAt, 0, edgeAt, 1}, pixels[4] = {from, 0, to, 0}, back[4] = {from - 1, -1, to + 1, 1};
                    const float left[4] = {edgeAt, 1 - health, edgeAt, 1};
                    room(kHealthBar, points, pixels);
                    add(points, back, none, dark);
                    add(left, pixels, none, full);
                } else {
                    const float points[4] = {0, edgeAt, 1, edgeAt}, pixels[4] = {0, from, 0, to}, back[4] = {-1, from - 1, 1, to + 1};
                    const float left[4] = {0, edgeAt, health, edgeAt};
                    room(kHealthBar, points, pixels);
                    add(points, back, none, dark);
                    add(left, pixels, none, full);
                }
                away += thick + gap;
            } else if (upright) {
                // Texts that follow each other are lines of one column, from the top of the box down.
                float widest = 0, top = -1;
                for (; i < count && here[i] != kHealthBar; i++) {
                    std::wstring text = TextOf(here[i], p);
                    float width = WidthOf(font, text);
                    write(here[i], text, width, side == kLeft ? 0.0f : 1.0f, 0, side == kLeft ? -away - width : away, top);
                    widest = std::max(widest, width);
                    top += float(font.line);
                }
                i--;
                away += widest + gap;
            } else {
                std::wstring text = TextOf(here[i], p);
                float width = WidthOf(font, text);
                write(here[i], text, width, 0.5f, side == kTop ? 0.0f : 1.0f, -std::floor(width / 2), side == kTop ? -away - float(font.line) : away - 1);
                away += float(font.line);
            }
        }
    }
}

}  // namespace labels

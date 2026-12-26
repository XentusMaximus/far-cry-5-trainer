#include "dxbc.h"
#include <algorithm>
#include <cstring>

// The token layout follows d3d11TokenizedProgramFormat.hpp from the Windows SDK.

namespace {

enum : uint32_t {
    kAdd = 0, kCall = 4, kCallc = 5, kDp3 = 16, kLabel = 44, kMad = 50, kCustomData = 53, kMov = 54, kMul = 56,
    kSqrt = 75,
    kRet = 62, kRetc = 63, kDclConstantBuffer = 89, kDclIndexRange = 91, kDclOutput = 101, kDclTemps = 104,
    kDclGlobalFlags = 106, kInterfaceCall = 120, kLoadStructured = 167, kStoreStructured = 168,
};
enum : uint32_t { kTemp = 0, kOutput = 2, kImm32 = 4, kImm64 = 5, kResource = 7, kConstant = 8, kUav = 30 };

constexpr uint32_t FourCC(const char (&s)[5]) {
    return uint32_t(uint8_t(s[0])) | uint32_t(uint8_t(s[1])) << 8 | uint32_t(uint8_t(s[2])) << 16 | uint32_t(uint8_t(s[3])) << 24;
}

uint32_t Read(const uint8_t* p) { uint32_t v; memcpy(&v, p, 4); return v; }

bool IsDeclaration(uint32_t op) { return (op >= 88 && op <= 106) || (op >= 143 && op <= 162) || op == 206; }

uint32_t Op(uint32_t opcode, uint32_t dwords) { return opcode | dwords << 24; }
uint32_t Dest(uint32_t type, uint32_t mask) { return 2 | mask << 4 | type << 12 | 1u << 20; }
uint32_t Source(uint32_t swizzle) { return 2 | 1u << 2 | swizzle << 4 | kTemp << 12 | 1u << 20; }
uint32_t Constant(uint32_t swizzle) { return 2 | 1u << 2 | swizzle << 4 | kConstant << 12 | 2u << 20; }
constexpr uint32_t kXyzw = 0xE4, kXxxx = 0x00;
constexpr uint32_t kImm4 = 0x4002;
constexpr uint32_t kSaturate = 1u << 13;  // on an instruction: keeps the result between 0 and 1

uint32_t Bits(float f) { uint32_t v; memcpy(&v, &f, 4); return v; }

uint32_t TypeOf(uint32_t token) { return token >> 12 & 0xFF; }
// Whether the operand is a register with plain numbers as its index.
bool Plain(uint32_t token, uint32_t type, uint32_t dims) {
    return TypeOf(token) == type && (token >> 20 & 3) == dims && !(token >> 22 & 0x3F) && !(token >> 31);
}
// The component that a source operand reads for component c.
int Reads(uint32_t token, int c) {
    if ((token & 3) == 1) return 0;
    uint32_t mode = token >> 2 & 3;
    return mode == 1 ? int(token >> (4 + 2 * c) & 3) : mode == 2 ? int(token >> 4 & 3) : c;
}

// ---------------------------------------------------------------- the container and its names

struct Chunk { uint32_t tag; const uint8_t* data; size_t size; };

bool Chunks(const void* code, size_t size, std::vector<Chunk>& out) {
    const uint8_t* p = static_cast<const uint8_t*>(code);
    if (size < 32 || Read(p) != FourCC("DXBC") || Read(p + 24) != size) return false;
    uint32_t count = Read(p + 28);
    if (count > 64 || 32 + size_t(count) * 4 > size) return false;
    for (uint32_t i = 0; i < count; i++) {
        size_t at = Read(p + 32 + i * 4);
        if (at > size || size - at < 8) return false;
        size_t bytes = Read(p + at + 4);
        if (bytes > size - at - 8) return false;
        out.push_back({Read(p + at), p + at + 8, bytes});
    }
    return true;
}

// The names that the compiler left in the shader (the RDEF chunk).
struct Names {
    struct Binding { std::string name; uint32_t type, slot; };
    struct Variable { std::string buffer, name; uint32_t offset; };
    std::vector<Binding> bindings;
    std::vector<Variable> variables;  // only those the shader uses

    explicit Names(const Chunk& c) {
        auto text = [&](uint32_t at) {
            std::string s;
            while (at < c.size && c.data[at] && s.size() < 128) s += char(c.data[at++]);
            return s;
        };
        auto fits = [&](uint32_t at, uint32_t count, uint32_t each) {
            return at <= c.size && count <= 4096 && size_t(count) * each <= c.size - at;
        };
        if (c.size < 28) return;
        uint32_t buffers = Read(c.data), bufferAt = Read(c.data + 4), binds = Read(c.data + 8), bindAt = Read(c.data + 12);
        uint32_t each = (Read(c.data + 16) >> 8 & 0xFF) >= 5 ? 40 : 24;
        if (!fits(bufferAt, buffers, 24) || !fits(bindAt, binds, 32)) return;
        for (uint32_t i = 0; i < binds; i++) {
            const uint8_t* b = c.data + bindAt + i * 32;
            bindings.push_back({text(Read(b)), Read(b + 4), Read(b + 20)});
        }
        for (uint32_t i = 0; i < buffers; i++) {
            const uint8_t* b = c.data + bufferAt + i * 24;
            uint32_t count = Read(b + 4), at = Read(b + 8);
            if (Read(b + 20) != 0 || !fits(at, count, each)) continue;  // type 0 is a constant buffer
            for (uint32_t v = 0; v < count; v++) {
                const uint8_t* e = c.data + at + v * each;
                if (Read(e + 12) & 2) variables.push_back({text(Read(b)), text(Read(e)), Read(e + 4)});
            }
        }
    }
    int Slot(const char* name, uint32_t type) const {
        for (const Binding& b : bindings) if (b.type == type && b.name == name) return int(b.slot);
        return -1;
    }
};
enum : uint32_t { kBindConstants = 0, kBindTexture = 2, kBindStructured = 5, kBindRwStructured = 6 };

// ---------------------------------------------------------------- where the lights are

struct Sites {
    struct Vector { int slot; uint32_t row; int first; int group; };  // first: component that holds red
    std::vector<Vector> vectors;  // changed as soon as the shader reads them
    int tintSlot = -1;            // a factor: the product is changed instead, so the sky can take any color
    uint32_t tintRow = 0;
    int lampSlot = -1;            // structured buffer with one entry per lamp or fire
    int ambientSlot = -1;         // writes the light that comes from the whole sky

    explicit Sites(const Names& n) {
        static const struct { const char *buffer, *name; int group; } kColors[] = {
            {"CTileLightingParameterProvider", "SunColor", kSun},         // solid things
            {"CTileLightingBlendedParameterProvider", "SunColor", kSun},  // see-through things, water and fog
            {"CSunShadowProvider", "SunColor", kSun},                     // clouds
            {"CEnvMapReLightingParameterProvider", "LightColor", kSun},   // reflections
            {"CCelestialBodyShaderParameterProvider", "SunRadiance", kSun},  // the sun itself
            {"CCelestialBodyShaderParameterProvider", "MoonSunShineRadiance", kMoon},    // the lit side of the moon
            {"CCelestialBodyShaderParameterProvider", "MoonEarthShineRadiance", kMoon},  // its dark side
        };
        for (const Names::Variable& v : n.variables) {
            int slot = n.Slot(v.buffer.c_str(), kBindConstants);
            if (slot < 0) continue;
            for (auto& s : kColors)
                if (v.buffer == s.buffer && v.name == s.name && v.offset % 16 <= 4)
                    vectors.push_back({slot, v.offset / 16, int(v.offset % 16 / 4), s.group});
            if (v.buffer == "CBrunetonSkyParameterProvider" && v.name == "TintAndMultiply" && v.offset % 16 == 0) {
                tintSlot = slot;
                tintRow = v.offset / 16;
            }
        }
        ambientSlot = n.Slot("g_SkyParamBuffer", kBindRwStructured);
        // The shader that copies the list must not change it, or the lamps would be changed twice.
        if (n.Slot("LightsLightingDataOut", kBindRwStructured) < 0) lampSlot = n.Slot("LightsLightingData", kBindStructured);
    }
};
constexpr uint32_t kLampColor = 16;  // byte offset of the color in a LightsLightingData entry

// ---------------------------------------------------------------- rewriting

struct Rewriter {
    const uint32_t* t;
    size_t end;
    const Sites& sites;
    bool output;          // move output 0 to a stand-in register
    uint32_t colorTemp;   // the stand-in
    uint32_t vectorTemp;  // first of the registers that hold sites.vectors
    uint32_t tintToken = 0;

    // Copies one operand to `out` and redirects it where needed.
    bool Operand(size_t& i, size_t limit, std::vector<uint32_t>& out) {
        if (i >= limit) return false;
        uint32_t token = t[i++];
        uint32_t type = TypeOf(token), dims = token >> 20 & 3, comps = token & 3;
        size_t at = out.size();
        out.push_back(token);
        for (uint32_t ext = token; ext >> 31;) {
            if (i >= limit) return false;
            out.push_back(ext = t[i++]);
        }
        if (type == kImm64) return false;
        if (type == kImm32) {
            for (int n = comps == 2 ? 4 : 1; n; n--) {
                if (i >= limit) return false;
                out.push_back(t[i++]);
            }
            return true;
        }
        if (type == kConstant && dims == 2 && !(token >> 22 & 0x3F)) {
            if (limit - i < 2) return false;
            uint32_t slot = t[i], row = t[i + 1];
            if (int(slot) == sites.tintSlot && row == sites.tintRow) tintToken = token;
            for (size_t v = 0; v < sites.vectors.size(); v++) {
                if (int(slot) != sites.vectors[v].slot || row != sites.vectors[v].row) continue;
                out[at] = (token & ~(0xFFu << 12 | 3u << 20)) | kTemp << 12 | 1u << 20;
                out.push_back(vectorTemp + uint32_t(v));
                i += 2;
                return true;
            }
        }
        for (uint32_t d = 0; d < dims; d++) {
            uint32_t rep = token >> (22 + 3 * d) & 7;
            if (rep > 4) return false;
            if (output && type == kOutput && (rep != 0 || dims != 1)) return false;
            uint32_t words = rep == 0 || rep == 3 ? 1 : rep == 1 || rep == 4 ? 2 : 0;
            for (; words; words--) {
                if (i >= limit) return false;
                if (output && type == kOutput && t[i] == 0) {
                    out[at] = (token & ~(0xFFu << 12)) | kTemp << 12;
                    out.push_back(colorTemp);
                    i++;
                } else {
                    out.push_back(t[i++]);
                }
            }
            if (rep >= 2 && !Operand(i, limit, out)) return false;
        }
        return true;
    }
};

bool FirstOutputIsFloat(const Chunk& c) {
    if (c.size < 8) return false;
    uint32_t count = Read(c.data);
    for (uint32_t i = 0; i < count && 8 + (i + 1) * 24 <= c.size; i++) {
        const uint8_t* e = c.data + 8 + i * 24;
        if (Read(e + 16) == 0) return Read(e + 12) == 3;  // register 0, float32
    }
    return false;
}

// The parts of a structured load or store with a fixed byte offset.
struct Structured { uint32_t dest, destIndex, offset, buffer, slot; size_t source; };

bool ParseLoad(const uint32_t* t, size_t i, size_t len, Structured& s) {
    size_t j = i + 1, end = i + len;
    for (uint32_t ext = t[i]; ext >> 31;) { if (j >= end) return false; ext = t[j++]; }
    if (end - j < 8 || !Plain(t[j], kTemp, 1)) return false;
    s.dest = t[j]; s.destIndex = t[j + 1];
    // Read from the back: the address in the middle can have any length.
    if (!Plain(t[end - 2], kResource, 1) || t[end - 4] != (1u | kImm32 << 12)) return false;
    s.buffer = t[end - 2]; s.slot = t[end - 1]; s.offset = t[end - 3];
    return true;
}

// store_structured u<slot>.x, address, l(offset), r<n>.<component>
bool ParseStore(const uint32_t* t, size_t i, size_t len, Structured& s) {
    size_t end = i + len;
    if (len < 9 || t[i] >> 31 || !Plain(t[i + 1], kUav, 1) || (t[i + 1] >> 4 & 15) != 1) return false;
    if (!Plain(t[end - 2], kTemp, 1) || (t[end - 2] >> 2 & 3) != 2 || t[end - 4] != (1u | kImm32 << 12)) return false;
    s.slot = t[i + 2]; s.offset = t[end - 3]; s.source = end - 2;
    return true;
}

// Solid things do not write red, green and blue. They write the brightness, and one of two color differences that
// alternate from pixel to pixel, both made from the square root of the color. This finds the first step of that,
// dp3 r.x, l(0.25, 0.5, 0.25, 0), color, and gives the register and components that hold the square roots.
bool EncodesColor(const uint32_t* t, size_t i, size_t len, uint32_t& reg, int (&at)[3]) {
    if (t[i] != Op(kDp3, 10) || len != 10 || !Plain(t[i + 1], kTemp, 1) || t[i + 3] != kImm4) return false;
    if (t[i + 4] != Bits(0.25f) || t[i + 5] != Bits(0.5f) || t[i + 6] != Bits(0.25f) || !Plain(t[i + 8], kTemp, 1)) return false;
    reg = t[i + 9];
    for (int c = 0; c < 3; c++) at[c] = Reads(t[i + 8], c);
    return at[0] != at[1] && at[0] != at[2] && at[1] != at[2];
}

bool Rewrite(const uint32_t* t, size_t count, const Sites& sites, int outputGroup, int groups, std::vector<uint32_t>& out,
             uint32_t& found) {
    if (count < 2 || t[1] > count || t[1] < 2) return false;
    const uint32_t program = t[0] >> 16;  // 0 is a pixel shader, 5 a compute shader
    if ((program != 0 && program != 5) || (outputGroup >= 0 && program != 0)) return false;
    size_t end = t[1];
    found = 0;

    auto length = [&](size_t i) -> size_t {
        if ((t[i] & 0x7FF) == kCustomData) return i + 1 < end ? t[i + 1] : 0;
        return t[i] >> 24 & 0x7F;
    };

    uint32_t temps = 0, mask = 0, encodedReg = 0;
    int encodedAt[3];
    bool encoded = false;  // the output is not a plain color, see EncodesColor
    for (size_t i = 2; i < end;) {
        uint32_t op = t[i] & 0x7FF;
        size_t len = length(i);
        if (!len || i + len > end) return false;
        if (op == kCall || op == kCallc || op == kLabel || op == kInterfaceCall) return false;
        if (op == kDclTemps && len == 2) temps = t[i + 1];
        if (op == kDclConstantBuffer && len == 4 && t[i + 2] == kLookSlot) return false;
        if (outputGroup >= 0) {
            encoded |= EncodesColor(t, i, len, encodedReg, encodedAt);
            if (op == kDclIndexRange && TypeOf(t[i + 1]) == kOutput) return false;
            if (op == kDclOutput && len == 3 && TypeOf(t[i + 1]) == kOutput && t[i + 2] == 0) mask |= t[i + 1] >> 4 & 15;
        }
        i += len;
    }
    if (outputGroup >= 0 && (mask & 7) != 7) return false;

    // Our own registers come after the shader's.
    const uint32_t color = temps, copy = temps + 1, work = temps + 2, bright = temps + 3, vectors = temps + 4;
    const uint32_t triples = vectors + uint32_t(sites.vectors.size());
    const uint32_t total = triples + (sites.ambientSlot >= 0 ? 18 : 0);
    if (total > 4096) return false;
    Rewriter rw{t, end, sites, outputGroup >= 0 && !encoded, color, vectors};

    // Changes the color in register `reg`, whose red, green and blue are in components at[0..2].
    auto recolor = [&](uint32_t reg, const int (&at)[3], int group) {
        uint32_t write = 0, rows = 0;
        for (int i = 0; i < 3; i++) { write |= 1u << at[i]; rows |= uint32_t(i) << (2 * at[i]); }
        uint32_t rgb = uint32_t(at[0] | at[1] << 2 | at[2] << 4 | at[2] << 6), g = uint32_t(group) * 2;
        out.insert(out.end(), {Op(kDp3, 10), Dest(kTemp, 1), bright, Source(rgb), reg,
                               kImm4, Bits(0.2126f), Bits(0.7152f), Bits(0.0722f), 0});
        out.insert(out.end(), {Op(kMul, 8), Dest(kTemp, write), work, Source(kXxxx), bright, Constant(rows), kLookSlot, g});
        out.insert(out.end(), {Op(kMad, 10), Dest(kTemp, write), work, Source(kXyzw), reg, Constant(rows), kLookSlot, g + 1,
                               Source(kXyzw), work});
        out.insert(out.end(), {Op(kAdd, 7), Dest(kTemp, write), reg, Source(kXyzw), reg, Source(kXyzw), work});
    };
    const int kRgb[3] = {0, 1, 2};
    auto finish = [&] {
        out.insert(out.end(), {Op(kMov, 5), Dest(kTemp, 15), copy, Source(kXyzw), color});
        recolor(copy, kRgb, outputGroup);
        out.insert(out.end(), {Op(kMov, 5), Dest(kOutput, mask), 0, Source(kXyzw), copy});
    };

    out.assign(t, t + 2);
    bool body = false, declared = false, tempsDeclared = false;
    size_t runEnd = 0;                    // stores before this were already looked at
    std::vector<uint32_t> replaced;       // for a run of stores: offset / 4 -> register and component, or ~0
    for (size_t i = 2; i < end;) {
        uint32_t op = t[i] & 0x7FF;
        size_t len = length(i);
        if (!declared && op != kDclGlobalFlags) {
            declared = true;
            out.insert(out.end(), {Op(kDclConstantBuffer, 4), Constant(kXyzw), kLookSlot, uint32_t(groups) * 2});
        }
        if (op == kDclTemps) {
            out.insert(out.end(), {Op(kDclTemps, 2), total});
            tempsDeclared = true;
            i += len;
            continue;
        }
        if (op == kCustomData || IsDeclaration(op)) {
            out.insert(out.end(), t + i, t + i + len);
            i += len;
            continue;
        }
        if (!body) {
            body = true;
            if (!tempsDeclared) out.insert(out.end(), {Op(kDclTemps, 2), total});
            for (size_t v = 0; v < sites.vectors.size(); v++) {
                const Sites::Vector& s = sites.vectors[v];
                uint32_t reg = vectors + uint32_t(v);
                out.insert(out.end(), {Op(kMov, 6), Dest(kTemp, 15), reg, Constant(kXyzw), uint32_t(s.slot), s.row});
                const int at[3] = {s.first, s.first + 1, s.first + 2};
                recolor(reg, at, s.group);
                found |= 1u << s.group;
            }
        }
        // Harmless before a conditional return: a later return writes the output again.
        if (rw.output && (op == kRet || op == kRetc)) finish();
        if (encoded && EncodesColor(t, i, len, encodedReg, encodedAt)) {
            const uint32_t reg = encodedReg, rgb = Dest(kTemp, 1u << encodedAt[0] | 1u << encodedAt[1] | 1u << encodedAt[2]);
            out.insert(out.end(), {Op(kMul, 7), rgb, reg, Source(kXyzw), reg, Source(kXyzw), reg});
            recolor(reg, encodedAt, outputGroup);
            out.insert(out.end(), {Op(kMov, 5) | kSaturate, rgb, reg, Source(kXyzw), reg});
            out.insert(out.end(), {Op(kSqrt, 5), rgb, reg, Source(kXyzw), reg});
        }

        // The sky's light is written value by value: nine numbers for red, then green, then blue, twice.
        Structured s;
        if (op == kStoreStructured && sites.ambientSlot >= 0 && i >= runEnd) {
            std::vector<uint32_t> source(64, ~0u);
            replaced.assign(64, ~0u);
            size_t j = i;
            for (; j < end && (t[j] & 0x7FF) == kStoreStructured && ParseStore(t, j, length(j), s); j += length(j))
                if (int(s.slot) == sites.ambientSlot && s.offset < 256) source[s.offset / 4] = uint32_t(s.source);
            runEnd = std::max(j, i + len);
            for (uint32_t k = 0; k < 18; k++) {
                uint32_t red = k < 9 ? k : 36 + k - 9, reg = triples + k;
                uint32_t from[3] = {source[red], source[red + 9], source[red + 18]};
                if (from[0] == ~0u || from[1] == ~0u || from[2] == ~0u) continue;
                for (uint32_t c = 0; c < 3; c++) {
                    out.insert(out.end(), {Op(kMov, 5), Dest(kTemp, 1u << c), reg, t[from[c]], t[from[c] + 1]});
                    replaced[red + 9 * c] = reg << 2 | c;
                }
                recolor(reg, kRgb, kAmbient);
                found |= 1u << kAmbient;
            }
        }

        size_t at = out.size(), j = i;
        uint32_t token = t[j++];
        out.push_back(token);
        for (uint32_t ext = token; ext >> 31;) {
            if (j >= i + len) return false;
            out.push_back(ext = t[j++]);
        }
        uint32_t dest = j < i + len ? t[j] : 0, destIndex = j + 1 < i + len ? t[j + 1] : 0;
        rw.tintToken = 0;
        while (j < i + len) if (!rw.Operand(j, i + len, out)) return false;
        out[at] = (token & ~(0x7Fu << 24)) | uint32_t(out.size() - at) << 24;

        if (op == kStoreStructured && i < runEnd && sites.ambientSlot >= 0 && ParseStore(t, i, len, s) &&
            int(s.slot) == sites.ambientSlot && s.offset < 256 && replaced[s.offset / 4] != ~0u) {
            uint32_t r = replaced[s.offset / 4];
            out[out.size() - 2] = 2 | 2u << 2 | (r & 3) << 4 | kTemp << 12 | 1u << 20;  // one component
            out[out.size() - 1] = r >> 2;
        }

        int channels[3] = {-1, -1, -1}, group = -1;
        if (op == kMul && rw.tintToken && Plain(dest, kTemp, 1)) {
            group = kSky;
            for (int c = 0; c < 4; c++)
                if (dest >> (4 + c) & 1) { int from = Reads(rw.tintToken, c); if (from < 3) channels[from] = c; }
        } else if (op == kLoadStructured && sites.lampSlot >= 0 && ParseLoad(t, i, len, s) && int(s.slot) == sites.lampSlot) {
            group = kLamps;
            dest = s.dest;
            destIndex = s.destIndex;
            for (int c = 0; c < 4; c++) {
                int from = int(s.offset) + 4 * Reads(s.buffer, c) - int(kLampColor);
                if ((dest >> (4 + c) & 1) && from >= 0 && from < 12) channels[from / 4] = c;
            }
        }
        if (group >= 0 && channels[0] >= 0 && channels[1] >= 0 && channels[2] >= 0) {
            recolor(destIndex, channels, group);
            found |= 1u << group;
        }
        i += len;
    }
    if (!body) return false;
    out[1] = uint32_t(out.size());
    return true;
}

}  // namespace

// MD5 with a different layout for the final block.
void DxbcChecksum(const uint8_t* data, size_t size, uint32_t out[4]) {
    static const uint32_t K[64] = {
        0xd76aa478, 0xe8c7b756, 0x242070db, 0xc1bdceee, 0xf57c0faf, 0x4787c62a, 0xa8304613, 0xfd469501,
        0x698098d8, 0x8b44f7af, 0xffff5bb1, 0x895cd7be, 0x6b901122, 0xfd987193, 0xa679438e, 0x49b40821,
        0xf61e2562, 0xc040b340, 0x265e5a51, 0xe9b6c7aa, 0xd62f105d, 0x02441453, 0xd8a1e681, 0xe7d3fbc8,
        0x21e1cde6, 0xc33707d6, 0xf4d50d87, 0x455a14ed, 0xa9e3e905, 0xfcefa3f8, 0x676f02d9, 0x8d2a4c8a,
        0xfffa3942, 0x8771f681, 0x6d9d6122, 0xfde5380c, 0xa4beea44, 0x4bdecfa9, 0xf6bb4b60, 0xbebfbc70,
        0x289b7ec6, 0xeaa127fa, 0xd4ef3085, 0x04881d05, 0xd9d4d039, 0xe6db99e5, 0x1fa27cf8, 0xc4ac5665,
        0xf4292244, 0x432aff97, 0xab9423a7, 0xfc93a039, 0x655b59c3, 0x8f0ccc92, 0xffeff47d, 0x85845dd1,
        0x6fa87e4f, 0xfe2ce6e0, 0xa3014314, 0x4e0811a1, 0xf7537e82, 0xbd3af235, 0x2ad7d2bb, 0xeb86d391};
    static const uint8_t S[4][4] = {{7, 12, 17, 22}, {5, 9, 14, 20}, {4, 11, 16, 23}, {6, 10, 15, 21}};
    uint32_t h[4] = {0x67452301, 0xefcdab89, 0x98badcfe, 0x10325476};
    auto block = [&](const uint8_t* p) {
        uint32_t x[16];
        memcpy(x, p, 64);
        uint32_t a = h[0], b = h[1], c = h[2], d = h[3];
        for (uint32_t i = 0; i < 64; i++) {
            uint32_t f, g;
            if (i < 16) { f = (b & c) | (~b & d); g = i; }
            else if (i < 32) { f = (d & b) | (~d & c); g = (5 * i + 1) & 15; }
            else if (i < 48) { f = b ^ c ^ d; g = (3 * i + 5) & 15; }
            else { f = c ^ (b | ~d); g = (7 * i) & 15; }
            uint32_t v = a + f + K[i] + x[g], s = S[i / 16][i & 3];
            a = d; d = c; c = b;
            b += v << s | v >> (32 - s);
        }
        h[0] += a; h[1] += b; h[2] += c; h[3] += d;
    };

    size_t full = size / 64 * 64, rest = size - full;
    for (size_t i = 0; i < full; i += 64) block(data + i);
    uint32_t bits = uint32_t(size * 8), bits2 = bits >> 2 | 1;
    uint8_t last[64] = {};
    if (rest >= 56) {
        memcpy(last, data + full, rest);
        last[rest] = 0x80;
        block(last);
        memset(last, 0, sizeof(last));
    } else {
        memcpy(last + 4, data + full, rest);
        last[4 + rest] = 0x80;
    }
    memcpy(last, &bits, 4);
    memcpy(last + 60, &bits2, 4);
    block(last);
    memcpy(out, h, 16);
}

std::vector<uint8_t> PatchShader(const void* code, size_t size, int outputGroup, int groups) {
    std::vector<Chunk> chunks;
    if (!Chunks(code, size, chunks)) return {};
    const uint8_t* p = static_cast<const uint8_t*>(code);
    Names names({0, nullptr, 0});
    bool isFloat = false, rewritten = false;
    for (const Chunk& c : chunks) {
        if (c.tag == FourCC("RDEF")) names = Names(c);
        if (c.tag == FourCC("OSGN")) isFloat = FirstOutputIsFloat(c);
    }
    if (outputGroup >= 0 && !isFloat) return {};
    const Sites sites(names);

    std::vector<uint8_t> out(p, p + 32 + chunks.size() * 4);
    for (size_t i = 0; i < chunks.size(); i++) {
        const Chunk& c = chunks[i];
        uint32_t offset = uint32_t(out.size());
        memcpy(&out[32 + i * 4], &offset, 4);
        if (c.tag == FourCC("SHDR") || c.tag == FourCC("SHEX")) {
            std::vector<uint32_t> tokens(c.size / 4), result;
            memcpy(tokens.data(), c.data, tokens.size() * 4);
            uint32_t found;
            if (!Rewrite(tokens.data(), tokens.size(), sites, outputGroup, groups, result, found)) return {};
            if (!found && outputGroup < 0) return {};
            uint32_t head[2] = {c.tag, uint32_t(result.size() * 4)};
            const uint8_t* h = reinterpret_cast<const uint8_t*>(head);
            const uint8_t* r = reinterpret_cast<const uint8_t*>(result.data());
            out.insert(out.end(), h, h + 8);
            out.insert(out.end(), r, r + head[1]);
            rewritten = true;
        } else {
            out.insert(out.end(), c.data - 8, c.data + c.size);
        }
    }
    if (!rewritten) return {};
    uint32_t total = uint32_t(out.size()), sum[4];
    memcpy(&out[24], &total, 4);
    DxbcChecksum(out.data() + 20, out.size() - 20, sum);
    memcpy(&out[4], sum, 16);
    return out;
}

uint32_t FindLights(const void* code, size_t size) {
    std::vector<Chunk> chunks;
    if (!Chunks(code, size, chunks)) return 0;
    for (const Chunk& r : chunks) {
        if (r.tag != FourCC("RDEF")) continue;
        const Sites sites{Names(r)};
        if (sites.vectors.empty() && sites.tintSlot < 0 && sites.lampSlot < 0 && sites.ambientSlot < 0) return 0;
        for (const Chunk& c : chunks) {
            if (c.tag != FourCC("SHDR") && c.tag != FourCC("SHEX")) continue;
            std::vector<uint32_t> tokens(c.size / 4), result;
            memcpy(tokens.data(), c.data, tokens.size() * 4);
            uint32_t found;
            return Rewrite(tokens.data(), tokens.size(), sites, -1, kLights, result, found) ? found : 0;
        }
    }
    return 0;
}

SunPart FindSun(const void* code, size_t size) {
    std::vector<Chunk> chunks;
    if (!Chunks(code, size, chunks)) return SunPart::kNone;
    for (const Chunk& c : chunks) {
        if (c.tag != FourCC("RDEF")) continue;
        const Names names(c);
        if (names.Slot("FlareDiffuseSampler", kBindTexture) >= 0) return SunPart::kGlow;
        for (const Names::Variable& v : names.variables)
            if (v.buffer == "CCelestialBodyShaderParameterProvider" && v.name == "SunRadiance") return SunPart::kDisc;
    }
    return SunPart::kNone;
}

bool FindSkyPass(const void* code, size_t size, SkySlots& slots) {
    std::vector<Chunk> chunks;
    if (!Chunks(code, size, chunks)) return false;
    for (const Chunk& c : chunks) {
        if (c.tag != FourCC("RDEF")) continue;
        const Names names(c);
        const struct { const char* name; int& slot; } wanted[] = {
            {"CViewportShaderParameterProvider", slots.viewport}, {"CBrunetonAtmosphereComputeParameterProvider", slots.atmosphere},
            {"CBrunetonSkyParameterProvider", slots.bruneton}, {"ExposureBuffer", slots.exposure}, {"g_CompressedSSampler", slots.scattering},
            {"DepthBuffer", slots.depth}, {"SSLROutputTextureAlpha", slots.mirrorAlpha}, {"HDRColorTarget", slots.scene}, {"SSLROutputTexture", slots.mirrored}};
        for (const auto& w : wanted) {
            const auto it = std::find_if(names.bindings.begin(), names.bindings.end(), [&](const Names::Binding& b) { return b.name == w.name; });
            if (it == names.bindings.end()) return false;
            w.slot = int(it->slot);
        }
        return true;
    }
    return false;
}

SkyThing FindSkyThing(const void* code, size_t size) {
    std::vector<Chunk> chunks;
    if (!Chunks(code, size, chunks)) return SkyThing::kNone;
    for (const Chunk& c : chunks) {
        if (c.tag != FourCC("RDEF")) continue;
        const Names names(c);
        if (names.Slot("FlareDiffuseSampler", kBindTexture) >= 0 || names.Slot("CCelestialBodyShaderParameterProvider", kBindConstants) >= 0) return SkyThing::kLights;
        for (const char* n : {"CloudTexture", "CloudTexture_Layer1", "CloudHighMipTexture_Layer1"}) if (names.Slot(n, kBindTexture) >= 0) return SkyThing::kClouds;
        for (const Names::Binding& b : names.bindings) if (b.type == kBindTexture && !b.name.compare(0, 4, "Star")) return SkyThing::kLights;
    }
    return SkyThing::kNone;
}

std::string GameName(const void* code, size_t size) {
    std::vector<Chunk> chunks;
    if (!Chunks(code, size, chunks)) return {};
    std::string engine;
    for (const Chunk& c : chunks) {
        if (c.tag != FourCC("RDEF")) continue;
        for (const Names::Binding& b : Names(c).bindings) {
            if (b.type != kBindConstants) continue;
            std::string name = b.name;
            size_t provider = name.find("Provider");
            // Settings of a material have a plain name; the engine's own ones are called C...Provider.
            if (provider == std::string::npos && name[0] != '$' && name.compare(0, 6, "CScene")) return name;
            if (name == "CViewportShaderParameterProvider" || !engine.empty()) continue;
            for (const char* cut : {"ShaderParameterProvider", "ParameterProvider", "Provider"}) {
                size_t at = name.find(cut);
                if (at != std::string::npos) { name.resize(at); break; }
            }
            if (name.size() > 1 && name[0] == 'C') name.erase(0, 1);
            engine = name;
        }
    }
    return engine;
}

bool HasTexture(const void* code, size_t size, const char* name) {
    std::vector<Chunk> chunks;
    if (!Chunks(code, size, chunks)) return false;
    for (const Chunk& c : chunks)
        if (c.tag == FourCC("RDEF") && Names(c).Slot(name, kBindTexture) >= 0) return true;
    return false;
}

std::vector<std::pair<uint32_t, std::string>> TextureNames(const void* code, size_t size) {
    std::vector<Chunk> chunks;
    std::vector<std::pair<uint32_t, std::string>> out;
    if (!Chunks(code, size, chunks)) return out;
    for (const Chunk& c : chunks)
        if (c.tag == FourCC("RDEF"))
            for (const Names::Binding& b : Names(c).bindings) if (b.type == kBindTexture) out.emplace_back(b.slot, b.name);
    return out;
}

bool FindSceneView(const void* code, size_t size, int& constants, int& depth) {
    std::vector<Chunk> chunks;
    if (!Chunks(code, size, chunks)) return false;
    for (const Chunk& c : chunks) {
        if (c.tag != FourCC("RDEF")) continue;
        Names n(c);
        constants = n.Slot("CViewportShaderParameterProvider", kBindConstants);
        depth = n.Slot("Depth", kBindTexture);
        return constants >= 0 && depth >= 0 && n.Slot("CTileLightingParameterProvider", kBindConstants) >= 0;
    }
    return false;
}

int FindCamera(const void* code, size_t size) {
    std::vector<Chunk> chunks;
    if (!Chunks(code, size, chunks)) return -1;
    for (const Chunk& c : chunks)
        if (c.tag == FourCC("RDEF")) return Names(c).Slot("CViewportShaderParameterProvider", kBindConstants);
    return -1;
}

int FindPlace(const void* code, size_t size, unsigned& offset) {
    std::vector<Chunk> chunks;
    if (!Chunks(code, size, chunks)) return -1;
    for (const Chunk& c : chunks) {
        if (c.tag != FourCC("RDEF")) continue;
        Names n(c);
        for (const Names::Variable& v : n.variables)
            if (v.buffer == "CSceneTransformParameterProvider" && v.name == "WorldMatrix") {
                offset = v.offset;
                return n.Slot(v.buffer.c_str(), kBindConstants);
            }
    }
    return -1;
}

bool IsSkinned(const void* code, size_t size) {
    std::vector<Chunk> chunks;
    if (!Chunks(code, size, chunks)) return false;
    // BlendMatrices are the bones. BakedVertexBuffer is a model that was already moved by its bones in an earlier step.
    static const char* const kNames[] = {"BlendMatrices", "BakedVertexBuffer"};
    static const char* const kInputs[] = {"BLENDINDICES", "BLENDWEIGHT"};
    auto has = [](const std::string& text, const char* const (&words)[2]) {
        return text.find(words[0]) != std::string::npos || text.find(words[1]) != std::string::npos;
    };
    for (const Chunk& c : chunks) {
        if (c.tag == FourCC("ISGN") && has(std::string(reinterpret_cast<const char*>(c.data), c.size), kInputs)) return true;
        if (c.tag != FourCC("RDEF")) continue;
        Names n(c);
        for (const Names::Binding& b : n.bindings) if (has(b.name, kNames)) return true;
        for (const Names::Variable& v : n.variables) if (has(v.name, kNames)) return true;
    }
    return false;
}

std::string Bindings(const void* code, size_t size) {
    std::vector<Chunk> chunks;
    std::string all;
    if (!Chunks(code, size, chunks)) return all;
    for (const Chunk& c : chunks)
        if (c.tag == FourCC("RDEF"))
            for (const Names::Binding& b : Names(c).bindings) all += (all.empty() ? "" : " ") + b.name;
    return all;
}

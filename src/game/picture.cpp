#include "picture.h"

#include <openexr.h>
#include <wincodec.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>

namespace picture {

std::wstring Wide(const std::string& text) {
    std::wstring out(size_t(MultiByteToWideChar(CP_UTF8, 0, text.data(), int(text.size()), nullptr, 0)), 0);
    MultiByteToWideChar(CP_UTF8, 0, text.data(), int(text.size()), &out[0], int(out.size()));
    return out;
}
std::string Narrow(const std::wstring& text) {
    std::string out(size_t(WideCharToMultiByte(CP_UTF8, 0, text.data(), int(text.size()), nullptr, 0, nullptr, nullptr)), 0);
    WideCharToMultiByte(CP_UTF8, 0, text.data(), int(text.size()), &out[0], int(out.size()), nullptr, nullptr);
    return out;
}

namespace {

constexpr float kPi = 3.14159265f;

template <typename T>
void Drop(T*& p) { if (p) p->Release(); p = nullptr; }

// A positive number as an unsigned float with 5 bits for the exponent.
uint32_t Small(float value, int mantissa) {
    if (!(value > 6.2e-5f)) return 0;
    int exponent;
    const float part = std::frexp(std::min(value, 60000.0f), &exponent) * 2 - 1;  // 0 to 1
    return uint32_t(exponent - 1 + 15) << mantissa | uint32_t(part * float(1 << mantissa));
}

bool Fits(int width, int height) { return width >= 8 && width <= 32768 && height >= 4 && height <= 32768; }

// Light values as one byte for each color and one for their common exponent, as in Radiance files.
void Pack(const float* rgb, uint8_t* out) {
    const float most = std::max(rgb[0], std::max(rgb[1], rgb[2]));
    if (!(most > 1e-32f)) { memset(out, 0, 4); return; }
    int exponent;
    const float scale = std::frexp(most, &exponent) * 256 / most;
    for (int c = 0; c < 3; c++) out[c] = uint8_t(rgb[c] * scale);
    out[3] = uint8_t(std::min(std::max(exponent + 128, 1), 255));
}
void Unpack(const uint8_t* in, float* rgb) {
    const float scale = in[3] ? std::ldexp(1.0f, int(in[3]) - 136) : 0;
    for (int c = 0; c < 3; c++) rgb[c] = (float(in[c]) + 0.5f) * scale;
}

// Takes a picture line by line and packs it. When it is too large, squares of pixels become one.
class Shrinker {
public:
    Shrinker(int width, int height, UINT largest, Pixels& out) : m_out(out) {
        m_by = std::max(1, int((UINT(std::max(width, height)) + largest - 1) / largest));
        out.width = UINT(width / m_by);
        out.height = UINT(height / m_by);
        out.alpha = false;
        out.rgba.assign(size_t(out.width) * out.height * 4, 0);
        m_sum.assign(size_t(out.width) * 3, 0);
    }
    void Add(const float* rgb) {
        const UINT row = UINT(m_lines / m_by);
        if (row >= m_out.height) return;
        for (size_t x = 0; x < size_t(m_out.width) * m_by; x++)
            for (int c = 0; c < 3; c++) {
                const float v = rgb[x * 3 + c];
                m_sum[x / size_t(m_by) * 3 + c] += v > 0 ? std::min(v, 1e9f) : 0;  // also not for what is no number
            }
        if (++m_lines % m_by) return;
        for (UINT x = 0; x < m_out.width; x++) {
            float mean[3];
            for (int c = 0; c < 3; c++) mean[c] = m_sum[size_t(x) * 3 + c] / float(m_by * m_by);
            Pack(mean, &m_out.rgba[(size_t(row) * m_out.width + x) * 4]);
        }
        std::fill(m_sum.begin(), m_sum.end(), 0.0f);
    }
private:
    Pixels& m_out;
    int m_by, m_lines = 0;
    std::vector<float> m_sum;
};

// Gives the packed light values a usual brightness, in the format for the graphics card.
void Balance(Pixels& p) {
    // The middle value and not the average, which a sun thousands of times brighter than the rest would decide.
    std::vector<float> samples;
    float rgb[3];
    for (UINT y = 0; y < p.height / 2; y += std::max(1u, p.height / 256))
        for (UINT x = 0; x < p.width; x += std::max(1u, p.width / 256)) {
            Unpack(&p.rgba[(size_t(y) * p.width + x) * 4], rgb);
            samples.push_back(0.2126f * rgb[0] + 0.7152f * rgb[1] + 0.0722f * rgb[2]);
        }
    std::nth_element(samples.begin(), samples.begin() + long(samples.size() / 2), samples.end());
    const float scale = 0.35f / std::max(samples[samples.size() / 2], 1e-6f);
    for (size_t i = 0; i < p.rgba.size(); i += 4) {
        Unpack(&p.rgba[i], rgb);
        for (float& c : rgb) c = std::min(c * scale, 40.0f);
        const uint32_t packed = Small(rgb[0], 6) | Small(rgb[1], 6) << 11 | Small(rgb[2], 5) << 22;
        memcpy(&p.rgba[i], &packed, 4);
    }
}

// Which channels hold red, green and blue. Programs put a layer's name in front, and grey pictures only have Y.
bool FindColors(const exr_attr_chlist_t& list, std::string (&names)[3]) {
    auto has = [&](const std::string& name) {
        for (int i = 0; i < list.num_channels; i++)
            if (name == list.entries[i].name.str) return list.entries[i].x_sampling == 1 && list.entries[i].y_sampling == 1;
        return false;
    };
    auto take = [&](const std::string& layer) {
        for (const char* set : {"RGB", "rgb"}) {
            for (int c = 0; c < 3; c++) names[c] = layer + set[c];
            if (has(names[0]) && has(names[1]) && has(names[2])) return true;
        }
        return false;
    };
    if (take("")) return true;
    for (int i = 0; i < list.num_channels; i++) {
        const std::string name = list.entries[i].name.str;
        const size_t dot = name.find_last_of('.');
        if (dot != std::string::npos && take(name.substr(0, dot + 1))) return true;
    }
    names[0] = names[1] = names[2] = "Y";
    return has("Y");
}

// The first picture in an EXR file.
bool ReadPart(exr_context_t file, UINT largest, Pixels& out) {
    exr_storage_t storage;
    exr_attr_box2i_t window;
    const exr_attr_chlist_t* channels = nullptr;
    std::string names[3];
    if (exr_get_storage(file, 0, &storage) || exr_get_data_window(file, 0, &window) || exr_get_channels(file, 0, &channels)) return false;
    if (storage != EXR_STORAGE_SCANLINE && storage != EXR_STORAGE_TILED) return false;
    const int64_t wide = int64_t(window.max.x) - window.min.x + 1, high = int64_t(window.max.y) - window.min.y + 1;
    if (wide > 32768 || high > 32768 || !Fits(int(wide), int(high)) || !FindColors(*channels, names)) return false;
    const int width = int(wide), height = int(high);
    int32_t lines = 0, tileWidth = 0, tileHeight = 0;
    if (storage == EXR_STORAGE_TILED ? exr_get_tile_sizes(file, 0, 0, 0, &tileWidth, &tileHeight) : exr_get_scanlines_per_chunk(file, 0, &lines)) return false;
    if (storage == EXR_STORAGE_TILED) lines = tileHeight;
    else tileWidth = width;
    if (lines < 1 || tileWidth < 1 || lines > 32768) return false;
    lines = std::min(lines, height);

    Shrinker rows(width, height, largest, out);
    std::vector<float> light(size_t(width) * lines * 3);
    exr_decode_pipeline_t decode = EXR_DECODE_PIPELINE_INITIALIZER;
    bool begun = false, ok = true;
    for (int top = 0; ok && top < height; top += lines) {
        for (int left = 0; ok && left < width; left += tileWidth) {
            exr_chunk_info_t chunk;
            ok = !(storage == EXR_STORAGE_TILED ? exr_read_tile_chunk_info(file, 0, left / tileWidth, top / lines, 0, 0, &chunk)
                                                : exr_read_scanline_chunk_info(file, 0, window.min.y + top, &chunk));
            ok = ok && !(begun ? exr_decoding_update(file, 0, &chunk, &decode) : exr_decoding_initialize(file, 0, &chunk, &decode));
            if (!ok) break;
            for (int i = 0; i < decode.channel_count; i++) {
                exr_coding_channel_info_t& c = decode.channels[i];
                c.decode_to_ptr = nullptr;
                for (int color = 0; color < 3; color++) {
                    if (names[color] != c.channel_name) continue;
                    // A chunk at the edge is smaller. Never write more than there is room for.
                    if (c.width > width - left || c.height > std::min(lines, height - top)) { ok = false; break; }
                    c.decode_to_ptr = reinterpret_cast<uint8_t*>(&light[size_t(left) * 3 + size_t(color)]);
                    c.user_pixel_stride = 3 * sizeof(float);
                    c.user_line_stride = width * 3 * int(sizeof(float));
                    c.user_bytes_per_element = sizeof(float);
                    c.user_data_type = EXR_PIXEL_FLOAT;
                    break;
                }
            }
            if (!begun) ok = ok && !exr_decoding_choose_default_routines(file, 0, &decode);
            begun = true;
            ok = ok && !exr_decoding_run(file, 0, &decode);
        }
        if (names[0] == names[1]) for (size_t i = 0; i < light.size(); i += 3) light[i + 1] = light[i + 2] = light[i];
        for (int y = 0; ok && y < std::min(lines, height - top); y++) rows.Add(&light[size_t(y) * width * 3]);
    }
    exr_decoding_destroy(file, &decode);
    return ok;
}

// One line of a Radiance file, 4 bytes per pixel.
bool Line(FILE* f, uint8_t* out, int width) {
    uint8_t head[4];
    if (fread(head, 1, 4, f) != 4) return false;
    if (head[0] != 2 || head[1] != 2 || (head[2] << 8 | head[3]) != width) {  // not compressed
        memcpy(out, head, 4);
        return fread(out + 4, 4, size_t(width - 1), f) == size_t(width - 1);
    }
    for (int channel = 0; channel < 4; channel++) {
        for (int x = 0; x < width;) {
            const int count = fgetc(f);
            if (count == EOF) return false;
            const bool same = count > 128;
            const int length = same ? count - 128 : count;
            if (!length || x + length > width) return false;
            int value = same ? fgetc(f) : 0;
            for (int i = 0; i < length; i++, x++) {
                if (!same) value = fgetc(f);
                if (value == EOF) return false;
                out[x * 4 + channel] = uint8_t(value);
            }
        }
    }
    return true;
}

}  // namespace

bool Contents(const std::wstring& path, std::vector<uint8_t>& out, int64_t most) {
    HANDLE f = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING, 0, nullptr);
    if (f == INVALID_HANDLE_VALUE) return false;
    LARGE_INTEGER size = {};
    DWORD got = 0;
    out.clear();
    if (GetFileSizeEx(f, &size) && size.QuadPart > 0 && size.QuadPart <= most) {
        out.resize(size_t(size.QuadPart));
        if (!ReadFile(f, out.data(), DWORD(out.size()), &got, nullptr)) got = 0;
    }
    CloseHandle(f);
    return got && got == out.size();
}

bool ReadTga(const void* data, size_t size, Pixels& out) {
    const uint8_t* in = static_cast<const uint8_t*>(data);
    if (size < 18) return false;
    const int kind = in[2] & 7, depth = in[16] / 8;  // kind: 2 is colors and 3 is gray
    const bool packed = (in[2] & 8) != 0;
    const UINT width = UINT(in[12] | in[13] << 8), height = UINT(in[14] | in[15] << 8);
    if (in[1] || (in[2] & ~8) != kind || !((kind == 2 && (depth == 3 || depth == 4)) || (kind == 3 && depth == 1))) return false;
    if (!width || !height || width > 8192 || height > 8192) return false;
    out.width = width;
    out.height = height;
    out.alpha = false;
    out.rgba.assign(size_t(width) * height * 4, 255);
    const uint8_t *at = in + 18 + in[0], *end = in + size;
    int left = 0;         // pixels of the current run
    bool same = false;    // whether they are all the same one
    for (size_t i = 0; i < size_t(width) * height; i++) {
        if (packed && !left) {
            if (at >= end) return false;
            same = (*at & 0x80) != 0;
            left = (*at++ & 0x7f) + 1;
        }
        if (end - at < depth) return false;
        const size_t line = i / width, x = i % width;
        uint8_t* p = &out.rgba[((in[17] & 0x20 ? line : height - 1 - line) * width + (in[17] & 0x10 ? width - 1 - x : x)) * 4];
        for (int c = 0; c < 3; c++) p[c] = depth == 1 ? at[0] : at[2 - c];
        if (depth == 4) p[3] = at[3];
        out.alpha |= p[3] != 255;
        if (packed) left--;
        if (!packed || !same || !left) at += depth;
    }
    return true;
}

bool Read(IWICImagingFactory* factory, const std::wstring& path, UINT largest, Pixels& out) {
    // Into memory first, so that the file is not locked while an editor wants to save it.
    std::vector<uint8_t> bytes;
    return Contents(path, bytes) && ReadFrom(factory, bytes.data(), bytes.size(), largest, out);
}

bool ReadFrom(IWICImagingFactory* factory, const void* data, size_t size, UINT largest, Pixels& out) {
    IWICStream* stream = nullptr;
    IWICBitmapDecoder* decoder = nullptr;
    IWICBitmapFrameDecode* frame = nullptr;
    IWICBitmapScaler* scaler = nullptr;
    IWICFormatConverter* converter = nullptr;
    IWICBitmapSource* source = nullptr;
    UINT w = 0, h = 0;
    bool ok = SUCCEEDED(factory->CreateStream(&stream)) && SUCCEEDED(stream->InitializeFromMemory(static_cast<BYTE*>(const_cast<void*>(data)), DWORD(size))) &&
              SUCCEEDED(factory->CreateDecoderFromStream(stream, nullptr, WICDecodeMetadataCacheOnDemand, &decoder)) &&
              SUCCEEDED(decoder->GetFrame(0, &frame)) && SUCCEEDED(frame->GetSize(&w, &h)) && w && h;
    if (ok) source = frame;
    if (ok && std::max(w, h) > largest) {
        const double scale = double(largest) / std::max(w, h);
        w = std::max(1u, UINT(w * scale));
        h = std::max(1u, UINT(h * scale));
        ok = SUCCEEDED(factory->CreateBitmapScaler(&scaler)) && SUCCEEDED(scaler->Initialize(frame, w, h, WICBitmapInterpolationModeFant));
        source = scaler;
    }
    ok = ok && SUCCEEDED(factory->CreateFormatConverter(&converter)) &&
         SUCCEEDED(converter->Initialize(source, GUID_WICPixelFormat32bppRGBA, WICBitmapDitherTypeNone, nullptr, 0, WICBitmapPaletteTypeCustom));
    if (ok) {
        out.width = w;
        out.height = h;
        out.rgba.resize(size_t(w) * h * 4);
        ok = SUCCEEDED(converter->CopyPixels(nullptr, w * 4, UINT(out.rgba.size()), out.rgba.data()));
        out.alpha = false;
        for (size_t i = 3; i < out.rgba.size() && !out.alpha; i += 4) out.alpha = out.rgba[i] != 255;
    }
    Drop(converter);
    Drop(scaler);
    Drop(frame);
    Drop(decoder);
    Drop(stream);
    return ok;
}

bool ReadHdr(const std::wstring& path, UINT largest, Pixels& out) {
    FILE* f = _wfopen(path.c_str(), L"rb");
    if (!f) return false;
    char line[256];
    int width = 0, height = 0;
    bool ok = fgets(line, sizeof(line), f) && !strncmp(line, "#?", 2);
    while (ok && fgets(line, sizeof(line), f) && line[0] != '\n' && line[0] != '\r') {}
    ok = ok && fgets(line, sizeof(line), f) && sscanf(line, "-Y %d +X %d", &height, &width) == 2 && Fits(width, height);
    if (ok) {
        Shrinker rows(width, height, largest, out);
        std::vector<uint8_t> packed(size_t(width) * 4);
        std::vector<float> light(size_t(width) * 3);
        for (int y = 0; ok && y < height; y++) {
            ok = Line(f, packed.data(), width);
            for (int x = 0; ok && x < width; x++) Unpack(&packed[size_t(x) * 4], &light[size_t(x) * 3]);
            if (ok) rows.Add(light.data());
        }
    }
    fclose(f);
    if (ok) Balance(out);
    return ok;
}

bool ReadExr(const std::wstring& path, UINT largest, Pixels& out) {
    exr_context_t file = nullptr;
    exr_context_initializer_t start = EXR_DEFAULT_CONTEXT_INITIALIZER;
    start.error_handler_fn = [](exr_const_context_t, exr_result_t, const char*) {};
    if (exr_start_read(&file, Narrow(path).c_str(), &start) != EXR_ERR_SUCCESS) return false;
    const bool ok = ReadPart(file, largest, out);
    exr_finish(&file);
    if (ok) Balance(out);
    return ok;
}

bool CrossToPanorama(Pixels& p) {
    const int side = int(p.width / 4);
    if (side < 16 || p.width != UINT(side) * 4 || p.height != UINT(side) * 3) return false;
    // The corners of a cross are empty. A usual photo has the same shape, but not that.
    auto pixel = [&](int x, int y) { return &p.rgba[(size_t(y) * p.width + size_t(x)) * 4]; };
    for (int corner = 0; corner < 2; corner++) {
        const int left = corner ? side * 3 : 0, top = corner ? side * 2 : 0;
        const uint8_t* first = pixel(left + side / 2, top + side / 2);
        for (int y = 1; y < 8; y++) for (int x = 1; x < 8; x++) {
            const uint8_t* other = pixel(left + side * x / 8, top + side * y / 8);
            for (int c = 0; c < 3; c++) if (std::abs(int(other[c]) - int(first[c])) > 6) return false;
        }
    }
    Pixels out;
    out.width = UINT(std::min(side * 4, 8192));
    out.height = out.width / 2;
    out.rgba.resize(size_t(out.width) * out.height * 4);
    std::vector<float> sines(out.width), cosines(out.width);
    for (UINT x = 0; x < out.width; x++) {
        const float around = (float(x) + 0.5f) / float(out.width) * 2 * kPi - kPi;
        sines[x] = std::sin(around);
        cosines[x] = std::cos(around);
    }
    for (UINT y = 0; y < out.height; y++) {
        const float down = (float(y) + 0.5f) / float(out.height) * kPi, level = std::sin(down), up = std::cos(down);
        for (UINT x = 0; x < out.width; x++) {
            const float right = level * sines[x], ahead = level * cosines[x];
            const float r = std::fabs(right), a = std::fabs(ahead), u = std::fabs(up);
            int column, row = 1;
            float across, below;
            if (u >= r && u >= a) {  // the squares above and below the one ahead
                column = 1;
                row = up > 0 ? 0 : 2;
                across = right / u;
                below = up > 0 ? ahead / u : -ahead / u;
            } else if (a >= r) {
                column = ahead > 0 ? 1 : 3;
                across = (ahead > 0 ? right : -right) / a;
                below = -up / a;
            } else {
                column = right > 0 ? 2 : 0;
                across = (right > 0 ? -ahead : ahead) / r;
                below = -up / r;
            }
            const float last = float(side - 1);
            const float px = std::min(std::max((across + 1) / 2 * float(side) - 0.5f, 0.0f), last), py = std::min(std::max((below + 1) / 2 * float(side) - 0.5f, 0.0f), last);
            const int x0 = int(px), y0 = int(py), x1 = std::min(x0 + 1, side - 1), y1 = std::min(y0 + 1, side - 1);
            const float fx = px - float(x0), fy = py - float(y0);
            const int left = column * side, top = row * side;
            const uint8_t *p00 = pixel(left + x0, top + y0), *p10 = pixel(left + x1, top + y0), *p01 = pixel(left + x0, top + y1), *p11 = pixel(left + x1, top + y1);
            uint8_t* to = &out.rgba[(size_t(y) * out.width + x) * 4];
            for (int c = 0; c < 3; c++)
                to[c] = uint8_t((float(p00[c]) * (1 - fx) + float(p10[c]) * fx) * (1 - fy) + (float(p01[c]) * (1 - fx) + float(p11[c]) * fx) * fy + 0.5f);
            to[3] = 255;
        }
    }
    p = std::move(out);
    return true;
}

}  // namespace picture

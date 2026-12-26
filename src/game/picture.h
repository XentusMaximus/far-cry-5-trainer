#pragma once
#include <windows.h>

#include <cstdint>
#include <string>
#include <vector>

struct IWICImagingFactory;

// Reads picture files.
namespace picture {

struct Pixels {
    UINT width = 0, height = 0;
    bool alpha = false;          // some of it is see-through
    std::vector<uint8_t> rgba;   // 4 bytes per pixel, as sRGB. From ReadHdr and ReadExr it is R11G11B10_FLOAT
};

std::wstring Wide(const std::string& text);
std::string Narrow(const std::wstring& text);

bool Contents(const std::wstring& path, std::vector<uint8_t>& out, int64_t most = 256 << 20);  // all of a file, unless it is larger

// Whatever Windows can read. A picture with a side above "largest" is made smaller.
bool Read(IWICImagingFactory* factory, const std::wstring& path, UINT largest, Pixels& out);
bool ReadFrom(IWICImagingFactory* factory, const void* data, size_t size, UINT largest, Pixels& out);  // a file in memory
bool ReadTga(const void* data, size_t size, Pixels& out);  // TGA files, which Windows can't read
// Radiance (.hdr) and OpenEXR (.exr) files. The upper half gets a usual brightness, as each file has its own scale.
bool ReadHdr(const std::wstring& path, UINT largest, Pixels& out);
bool ReadExr(const std::wstring& path, UINT largest, Pixels& out);
// Turns the six sides of a cube, laid out as a cross of 4 by 3 squares, into a panorama. False when it is none.
bool CrossToPanorama(Pixels& p);

}  // namespace picture

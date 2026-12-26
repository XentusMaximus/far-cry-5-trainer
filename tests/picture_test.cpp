// Reads .hdr and .exr files and prints a few pixels. Usage: picture_test.exe files. Exits with the number that could not be read.
#include "game/picture.h"

#include <cmath>
#include <cstdio>
#include <cstring>

static float Value(uint32_t packed, int mantissa) {
    const int exponent = int(packed >> mantissa);
    return exponent ? std::ldexp(1 + float(packed & ((1u << mantissa) - 1)) / float(1 << mantissa), exponent - 15) : 0;
}

int main(int argc, char** argv) {
    int bad = 0;
    for (int i = 1; i < argc; i++) {
        const std::wstring path = picture::Wide(argv[i]);
        const ULONGLONG start = GetTickCount64();
        picture::Pixels p;
        const bool exr = strstr(argv[i], ".exr") != nullptr;
        if (!(exr ? picture::ReadExr(path, 8192, p) : picture::ReadHdr(path, 8192, p))) {
            printf("%s: could not be read\n", argv[i]);
            bad++;
            continue;
        }
        printf("%s: %u x %u, %llu ms", argv[i], p.width, p.height, GetTickCount64() - start);
        for (float at : {0.1f, 0.4f, 0.9f}) {
            uint32_t v;
            memcpy(&v, &p.rgba[(size_t(float(p.height) * at) * p.width + size_t(float(p.width) * at)) * 4], 4);
            printf(" | %.3f %.3f %.3f", Value(v & 2047, 6), Value(v >> 11 & 2047, 6), Value(v >> 22, 5));
        }
        printf("\n");
    }
    return bad;
}

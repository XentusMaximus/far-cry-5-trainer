#include "cheats/camo.h"

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <unordered_map>
#include <vector>

#include "game/log.h"

namespace camo {
namespace {

using Bytes = std::vector<uint8_t>;

// Black Ops 3 keeps the larger sizes of its images in packs, under a number for each size. The numbers are from
// the game's own list of images.
struct Image {
    const char* name;
    DXGI_FORMAT format;
    UINT width, sizes;
    uint64_t keys[4];  // the largest first, each half as wide as the one before
};

// A camo has up to three glowing layers, one over the other. The numbers are those of the game's materials, and mean the
// same as in its shader: see Glowing in visuals.cpp.
constexpr int kNone = -1;
struct Layer {
    int image = kNone;
    float tint[3] = {}, scroll[2] = {}, scale[2] = {1, 1}, offset[2] = {}, zoom[2] = {1, 1};
    float turn[2] = {};     // degrees, and how much more of them each second
    float zoomSpeed = 0, depth = 0;
    float flicker[4] = {1, 1, 0, 0};  // the least, the most, how fast, and how rare the bright moments are
    bool still = false;     // as the image is: not moved, scaled or turned
};
struct Camo {
    const char* name;
    int color;              // the image below the glowing ones, which needs light
    float colorTint[3];
    int shine;              // where that one reflects
    Layer layers[3];
};

enum ImageName { kCrystal, kOpal, kStreaks, kIce, kZodColor, kZodGlow, kZodGlow3, kIslandColor, kObsidianGlow2, kObsidianGlow3, kMeteor, kDragonColor, kDragonCracks, kDragonMask, kNineColor, kNineGlow2, kStormGlow, kStormGlow2, kOldColor, kOldShine, kImageCount };
const Image kImage[] = {
    {"i_mtl_p7_zm_sha_crystal_c", DXGI_FORMAT_BC7_UNORM_SRGB, 256, 3, {0x4bfafbe514eea302, 0x2ddcebef48639188, 0x01d10461db014cec}},
    {"i_t7_camo_rainbow_opal_c", DXGI_FORMAT_BC3_UNORM_SRGB, 1024, 4, {0x61256da60811da1e, 0x5192caa4dc4fa7fc, 0x2048ecf30b7ea9fb, 0x1c1dc69ee22d88ac}},
    {"i_t7_camo_pap_dlc4_01_e3", DXGI_FORMAT_BC3_UNORM_SRGB, 1024, 4, {0x632da27759a0bc03, 0x5b1c8e46eab6ff6e, 0x3e693a69a4fa6877, 0x0eeb1953ab2a77d9}},
    {"i_wpn_t7_camo_ice_e", DXGI_FORMAT_BC1_UNORM_SRGB, 1024, 4, {0x6e8d61be43aa8e0f, 0x52aa6ec8038aa869, 0x3fa081efaa1fdc4a, 0x047553e229a8f192}},
    {"i_t7_camo_zod_pap_c", DXGI_FORMAT_BC7_UNORM_SRGB, 1024, 4, {0x75cb947d756e5f5d, 0x5126bcec207a2140, 0x3bac4ed616c6d7ef, 0x0b768364f8eeae33}},
    {"i_t7_camo_zod_pap_e", DXGI_FORMAT_BC7_UNORM_SRGB, 1024, 4, {0x7278efb41744edd1, 0x59a3a26b579c5129, 0x3ebe26049a3f0898, 0x1b8ef53e4378d477}},
    {"i_t7_camo_zod_pap_e3", DXGI_FORMAT_BC7_UNORM_SRGB, 1024, 4, {0x660738db61021a69, 0x47977d4c4d0ad521, 0x2b8be0c7e5b2f48b, 0x1f05056642e14afe}},
    {"i_wpn_t7_camo_pap_island_01_c", DXGI_FORMAT_BC7_UNORM_SRGB, 1024, 4, {0x7fda893d98cfda16, 0x48c36e96aab60b73, 0x2445199f02761137, 0x02654ebe73310e87}},
    {"i_wpn_t7_camo_zm_dlc2_pap02_e2", DXGI_FORMAT_BC7_UNORM_SRGB, 1024, 4, {0x65e88fc7bafbbb9a, 0x409555d334d67302, 0x3dee62ea9fda2d2c, 0x1e66b6f086344108}},
    {"i_wpn_t7_camo_zm_dlc2_pap9_e3", DXGI_FORMAT_BC7_UNORM_SRGB, 512, 4, {0x64f1e2a005717615, 0x5bf266762d11739d, 0x26666e18c81f3b93, 0x08c414880b14c296}},
    {"i_mtl_p7_zm_ctl_meteor_crystal_c", DXGI_FORMAT_BC7_UNORM_SRGB, 512, 4, {0x7faddc7efcfd0d31, 0x44bf695407e92fda, 0x26dda0f51005be3f, 0x1444e22a66f39fdb}},
    {"i_wpn_t7_camo_dlc3_pap_c", DXGI_FORMAT_BC7_UNORM_SRGB, 1024, 4, {0x61db8720ba39d6c6, 0x517afdb61015e5aa, 0x22e8ecbc6e682a65, 0x079d879e828ee59d}},
    {"i_wpn_t7_camo_dlc3_pap_e", DXGI_FORMAT_BC7_UNORM_SRGB, 1024, 4, {0x785f7d44d290dcf4, 0x511f6fd624c3f744, 0x316485029eca244d, 0x18e50089375696c3}},
    {"i_wpn_t7_camo_dlc3_pap_e3", DXGI_FORMAT_BC7_UNORM_SRGB, 1024, 4, {0x7d06510e297dfe6b, 0x43295d49cac7ecaf, 0x26a828c53f249642, 0x1affe34ad241ed2c}},
    {"i_t7_camo_pap_dlc4_01_c", DXGI_FORMAT_BC7_UNORM_SRGB, 1024, 4, {0x63a3faf9029b0f56, 0x4e6d507e92929ec9, 0x3a30e140748fd61b, 0x19ecfb5b484337f3}},
    {"i_t7_camo_pap_dlc4_01_e2", DXGI_FORMAT_BC7_UNORM_SRGB, 1024, 4, {0x746292605da443f3, 0x5ed8c4088a956d46, 0x39319d8c06dbd347, 0x013b2e7e52ae213d}},
    {"i_wpn_t7_camo_obsidian_e", DXGI_FORMAT_BC7_UNORM_SRGB, 1024, 4, {0x733d3bda5f6dbff0, 0x59ea0d50d6b5711a, 0x20c1222a866cd0fc, 0x16a24255e87a96aa}},
    {"i_wpn_t7_camo_obsidian_2e", DXGI_FORMAT_BC7_UNORM_SRGB, 1024, 4, {0x67e8c87f371fc5bd, 0x56e2e96bc535b757, 0x35416fdf4617f2e4, 0x0937f03e0a7c278b}},
    {"i_t7_camo_zmbhd_bo1_pap_c", DXGI_FORMAT_BC7_UNORM_SRGB, 1024, 4, {0x71f978a9707993fb, 0x419249f041b8374e, 0x3c2314869000f254, 0x080d9def3377cc10}},
    {"i_t7_camo_zmbhd_bo1_pap_s", DXGI_FORMAT_BC1_UNORM_SRGB, 1024, 4, {0x6ca69b74f5b6bbfe, 0x559b7326e2a6005f, 0x3300451d1f26705e, 0x0b84fd0c37ce47d0}}};

// The names are the game's own. Those with a color and a map, and Kino der Toten, have none in the game.
const Camo kCamo[] = {
    // mtl_t7_camo_summertime_cherry_fizz
    {"Cherry Fizz", kNone, {0.0999f, 0.0999f, 0.0999f}, kNone, {
        {kCrystal, {3.165f, 0.3239f, 5.165f}, {0, 0.02f}, {1.7f, 2.4f}, {0, 0}, {1, 1}, {0, 0}, 0, 0.2f, {1, 1, 0, 1}, false},
        {kOpal, {16.74f, 10.37f, 2.223f}, {0, 0.1f}, {0.8f, 1.2f}, {-0.9f, 0}, {1, 1}, {0, 0}, 0, 0.1f, {1, 1, 0, 0}, false},
        {kStreaks, {2.952f, 4.864f, 12.41f}, {0.2f, 0}, {1.6f, 0.6f}, {0, 0}, {1, 1}, {24.9f, 0}, 0, 0.15f, {1, 1, 0, 0}, false}}},
    // mtl_t7_camo_zod_pap
    {"Ritual", kZodColor, {1, 1, 1}, kNone, {
        {kZodGlow3, {104.3f, 104.3f, 104.3f}, {0.02f, 0.01f}, {1, 1}, {0, 0}, {1, 1}, {0, 5}, 0, 0, {1, 1, 1, 1}, false},
        {kZodGlow3, {101.6f, 101.6f, 101.6f}, {0.01f, -0.01f}, {1, 1}, {1, 1}, {0.2f, 0.4f}, {0, 0}, 0, 0, {0, 1, 0, 0}, false},
        {kZodGlow, {0, 0, 0}, {0, 0}, {1, 1}, {0, 0}, {1, 1}, {0, 0}, 0, 0, {1, 1, 0, 0}, true}}},
    // mtl_wpn_t7_camo_zm_dlc2_pap01
    {"Topaz", kNone, {0, 0, 0}, kNone, {
        {kIce, {5.448f, 3.771f, 0}, {0.02f, 0}, {0.6f, 0.6f}, {0, 0}, {1, 1}, {0, 0}, 0, 0.05f, {1, 1, 0.228f, 0.5f}, false},
        {kMeteor, {0, 0, 0}, {-0.05f, -0.03f}, {0.9f, 0.9f}, {0, 0}, {1.2f, 1}, {0, 0}, 0.0005f, 0.02f, {1, 1, 0, 0}, false},
        {kObsidianGlow3, {0, 0, 0}, {0, 0}, {1, 1}, {0, 0}, {1, 1}, {0, 0}, 0, 0, {0, 1, 0, 0}, true}}},
    // mtl_wpn_t7_camo_zm_dlc2_pap02
    {"Garnet", kNone, {0, 0, 0}, kNone, {
        {kIce, {5.951f, 0, 0}, {0.02f, 0}, {0.6f, 0.6f}, {0, 0}, {1, 1}, {0, 0}, 0, 0.05f, {1, 1, 0.228f, 0.5f}, false},
        {kObsidianGlow2, {40.2f, 2.123f, 0}, {-0.05f, -0.03f}, {1, 2}, {0, 0}, {1.2f, 1}, {0, 0}, 0.0005f, 0.02f, {1, 1, 0, 0}, false},
        {kObsidianGlow3, {0, 0, 0}, {0, 0}, {1, 1}, {0, 0}, {1, 1}, {0, 0}, 0, 0, {0, 1, 0, 0}, true}}},
    // mtl_wpn_t7_camo_zm_dlc2_pap03
    {"Sapphire", kNone, {0, 0, 0}, kNone, {
        {kIce, {0, 0.2749f, 3.82f}, {0.02f, 0}, {0.6f, 0.6f}, {0, 0}, {1, 1}, {0, 0}, 0, 0.05f, {1, 1, 0.228f, 0.5f}, false},
        {kObsidianGlow2, {0.04311f, 5.256f, 46.21f}, {-0.05f, -0.03f}, {1, 2}, {0, 0}, {1.2f, 1}, {0, 0}, 0.0005f, 0.02f, {1, 1, 0, 0}, false},
        {kObsidianGlow3, {0, 0, 0}, {0, 0}, {1, 1}, {0, 0}, {1, 1}, {0, 0}, 0, 0, {0, 1, 0, 0}, true}}},
    // mtl_wpn_t7_camo_zm_dlc2_pap04
    {"Emerald", kNone, {0, 0, 0}, kNone, {
        {kIce, {0, 1.444f, 1.152f}, {0.02f, 0}, {0.6f, 0.6f}, {0, 0}, {1, 1}, {0, 0}, 0, 0.05f, {1, 1, 0.228f, 0.5f}, false},
        {kObsidianGlow2, {0.7368f, 17.14f, 2.639f}, {-0.05f, -0.03f}, {1, 2}, {0, 0}, {1.2f, 1}, {0, 0}, 0.0005f, 0.02f, {1, 1, 0, 0}, false},
        {kObsidianGlow3, {0, 0, 0}, {0, 0}, {1, 1}, {0, 0}, {1, 1}, {0, 0}, 0, 0, {0, 1, 0, 0}, true}}},
    // mtl_wpn_t7_camo_zm_dlc2_pap05
    {"Amethyst", kNone, {0, 0, 0}, kNone, {
        {kIce, {1.403f, 0.1362f, 2.519f}, {0.02f, 0}, {0.6f, 0.6f}, {0, 0}, {1, 1}, {0, 0}, 0, 0.05f, {1, 1, 0.228f, 0.5f}, false},
        {kObsidianGlow2, {18.3f, 0.1362f, 27.47f}, {-0.05f, -0.03f}, {1, 2}, {0, 0}, {1.2f, 1}, {0, 0}, 0.0005f, 0.02f, {1, 1, 0, 0}, false},
        {kObsidianGlow3, {0, 0, 0}, {0, 0}, {1, 1}, {0, 0}, {1, 1}, {0, 0}, 0, 0, {0, 1, 0, 0}, true}}},
    // mtl_wpn_t7_camo_zm_dlc2_pap06
    {"White Eisendrache", kNone, {0, 0, 0}, kNone, {
        {kIce, {2.519f, 2.519f, 2.519f}, {0.02f, 0}, {0.6f, 0.6f}, {0, 0}, {1, 1}, {0, 0}, 0, 0.05f, {1, 1, 0.228f, 0.5f}, false},
        {kObsidianGlow2, {2.519f, 2.519f, 2.519f}, {-0.05f, -0.03f}, {1, 2}, {0, 0}, {1.2f, 1}, {0, 0}, 0.0005f, 0.02f, {1, 1, 0, 0}, false},
        {kObsidianGlow3, {0, 0, 0}, {0, 0}, {1, 1}, {0, 0}, {1, 1}, {0, 0}, 0, 0, {0, 1, 0, 0}, true}}},
    // mtl_wpn_t7_camo_dlc3_pap_base
    {"Dragon Fire", kDragonColor, {1, 1, 1}, kNone, {
        {kIce, {244.2f, 16.86f, 0}, {0, -0.008f}, {1, 1}, {0, 0}, {1, 1}, {0.36f, 1}, 0, 0.01f, {1, 1, 1, 1}, false},
        {kDragonMask, {0, 0, 0}, {0.001f, -0.01f}, {0.8f, 0.8f}, {0, 0}, {1, 1}, {1, 1.2f}, 0, 0.01f, {0, 0, 0, 0}, false},
        {kDragonCracks, {1.214f, 0.9354f, 0.08551f}, {0, 0}, {1, 1}, {0, 0}, {1, 1}, {0, 0}, 0.3f, 0, {1, 1, 0, 0}, true}}},
    // mtl_wpn_t7_camo_dlc3_pap_01
    {"Blue Gorod Krovi", kDragonColor, {1, 1, 1}, kNone, {
        {kIce, {0.4034f, 42.75f, 76.48f}, {0, -0.008f}, {1, 1}, {0, 0}, {1, 1}, {0.36f, 1}, 0, 0.01f, {1, 1, 1, 1}, false},
        {kDragonMask, {0, 0, 0}, {0.001f, -0.01f}, {0.8f, 0.8f}, {0, 0}, {1, 1}, {1, 1.2f}, 0, 0.01f, {0, 0, 0, 0}, false},
        {kDragonCracks, {1.214f, 0.9354f, 0.08551f}, {0, 0}, {1, 1}, {0, 0}, {1, 1}, {0, 0}, 0.3f, 0, {1, 1, 0, 0}, true}}},
    // mtl_wpn_t7_camo_dlc3_pap_02
    {"Atomic Fire", kDragonColor, {1, 1, 1}, kNone, {
        {kIce, {17.74f, 72.47f, 3.668f}, {0, -0.008f}, {1, 1}, {0, 0}, {1, 1}, {0.36f, 1}, 0, 0.01f, {1, 1, 1, 1}, false},
        {kDragonMask, {0, 0, 0}, {0.001f, -0.01f}, {0.8f, 0.8f}, {0, 0}, {1, 1}, {1, 1.2f}, 0, 0.01f, {0, 0, 0, 0}, false},
        {kDragonCracks, {0.2305f, 0.8499f, 0.08645f}, {0, 0}, {1, 1}, {0, 0}, {1, 1}, {0, 0}, 0.3f, 0, {1, 1, 0, 0}, true}}},
    // mtl_wpn_t7_camo_dlc3_pap_03
    {"Red Gorod Krovi", kDragonColor, {1, 1, 1}, kNone, {
        {kIce, {13.66f, 0.4931f, 0}, {0, -0.008f}, {1, 1}, {0, 0}, {1, 1}, {0.36f, 1}, 0, 0.01f, {1, 1, 1, 1}, false},
        {kDragonMask, {0, 0, 0}, {0.001f, -0.01f}, {0.8f, 0.8f}, {0, 0}, {1, 1}, {1, 1.2f}, 0, 0.01f, {0, 0, 0, 0}, false},
        {kDragonCracks, {1.518f, 0.6714f, 0.1069f}, {0, 0}, {1, 1}, {0, 0}, {1, 1}, {0, 0}, 0.3f, 0, {1, 1, 0, 0}, true}}},
    // mtl_wpn_t7_camo_dlc3_pap_04
    {"Arcane Fire", kDragonColor, {1, 1, 1}, kNone, {
        {kIce, {52.82f, 9.88f, 65.07f}, {0, -0.008f}, {1, 1}, {0, 0}, {1, 1}, {0.36f, 1}, 0, 0.01f, {1, 1, 1, 1}, false},
        {kDragonMask, {0, 0, 0}, {0.001f, -0.01f}, {0.8f, 0.8f}, {0, 0}, {1, 1}, {1, 1.2f}, 0, 0.01f, {0, 0, 0, 0}, false},
        {kDragonCracks, {0.2114f, 0.07736f, 2.012f}, {0, 0}, {1, 1}, {0, 0}, {1, 1}, {0, 0}, 0.3f, 0, {1, 1, 0, 0}, true}}},
    // mtl_t7_camo_pap_dlc4_01
    {"Red Revelations", kNone, {1, 1, 1}, kNone, {
        {kNineColor, {0, 11.81f, 16.34f}, {0.09f, 0.02f}, {1.5f, 1}, {0, 0}, {1, 1}, {0.72f, 0.3f}, 0, 0.08f, {1, 1, 1, 1}, false},
        {kNineGlow2, {27.25f, 3.896f, 0.2732f}, {0.01f, 0.05f}, {1, 1}, {0, 0}, {0.8f, 1.3f}, {1, 1}, 0, 0.2f, {0.4f, 1, 0.5f, 1.9f}, false},
        {kStormGlow2, {114.4f, 0.7104f, 0}, {-0.01f, -0.005f}, {1, 1}, {0, 0}, {0.9f, 1}, {0.2f, 1}, 0, 0.2f, {1, 1, 0, 0}, false}}},
    // mtl_t7_camo_pap_dlc4_02
    {"Cosmic", kNone, {1, 1, 1}, kNone, {
        {kNineColor, {0, 42.38f, 3.82f}, {0.03f, 0}, {1, 2}, {0, 0}, {1, 1}, {0.72f, 2}, 0, 0.02f, {1, 1, 1, 1}, false},
        {kNineGlow2, {72.43f, 135.2f, 0}, {0.01f, 0.05f}, {1, 1}, {0, 0}, {0.8f, 1.3f}, {1, 1}, 0, 0.2f, {0.83f, 1, 0.1f, 0.04f}, false},
        {kNineColor, {0, 3.099f, 2.716f}, {-0.09f, -0.06f}, {2, 2}, {0, 0}, {1, 1}, {0.2f, -0.8f}, 1, 0.1f, {1, 1, 0, 0}, false}}},
    // mtl_t7_camo_pap_dlc4_03
    {"Orange Revelations", kNone, {1, 1, 1}, kNone, {
        {kNineColor, {35.76f, 5.086f, 3.637f}, {0.03f, 0}, {1, 2.5f}, {0, 0}, {1, 1}, {0.72f, 5}, 0, 0.02f, {1, 1, 1, 1}, false},
        {kNineGlow2, {45.9f, 68.46f, 0.5163f}, {0.01f, 0.05f}, {1, 1}, {0, 0}, {0.8f, 1.3f}, {1, 1}, 0, 0.2f, {0.83f, 1, 0.1f, 0.04f}, false},
        {kNineColor, {4.254f, 11.2f, 77.24f}, {-0.03f, -0.03f}, {2, 2}, {0, 0}, {1, 1}, {0.2f, -0.8f}, 1, 0.1f, {1, 1, 0, 0}, false}}},
    // mtl_t7_camo_pap_dlc4_04
    {"Into the Void", kNone, {1, 1, 1}, kNone, {
        {kNineColor, {13.54f, 24.78f, 46.78f}, {0.03f, 0}, {1, 2.5f}, {0, 0}, {1, 1}, {0.72f, 5}, 0, 0.02f, {1, 1, 1, 1}, false},
        {kNineGlow2, {48.61f, 48.61f, 48.61f}, {0.01f, 0.01f}, {1, 0.5f}, {0, 0}, {0.8f, 1.3f}, {3, 0.1f}, 0, 0.2f, {0.83f, 1, 0.1f, 0.04f}, false},
        {kStormGlow2, {43.24f, 41.4f, 40.42f}, {0.3f, 0.3f}, {0.2f, 0.4f}, {0, 0}, {0.8f, 1}, {0.2f, 50}, 0.5f, 0.1f, {0.01f, 1, 0.55f, 3.98f}, false}}},
    // mtl_t7_camo_pap_dlc4_05
    {"Violet Revelations", kNone, {1, 1, 1}, kNone, {
        {kNineColor, {21.72f, 12.58f, 24.07f}, {0.005f, -0.002f}, {1, 1.3f}, {0, 0}, {1, 1}, {1.8f, 2}, 0, 0.01f, {1, 1, 1, 1}, false},
        {kStormGlow, {4.799f, 0.1793f, 0.1091f}, {-0.04f, 0.01f}, {1, 0.6f}, {-0.7f, -0.9f}, {0.8f, 1.3f}, {5.4f, 0.1f}, 0, 0.2f, {0.83f, 1, 0.1f, 0.04f}, false},
        {kMeteor, {0, 0, 0}, {-0.03f, -0.005f}, {1.5f, 1.5f}, {0, 0}, {1, 1}, {0.5f, 1}, 1, 0.05f, {1, 1, 0, 0}, false}}},
    // mtl_wpn_t7_camo_pap_island is drawn by another shader, whose names are not known: colors and movement are its own, the rest is a guess
    {"Overgrowth", kIslandColor, {0.6018f, 1, 0.3813f}, kNone, {
        {kIce, {12.78f, 14.41f, 0.164f}, {-0.01f, 0.02f}, {1, 1}, {0, 0}, {1, 1}, {0, 0}, 0, 0.02f, {1, 1, 0, 0}, false}}},
    // mtl_t7_camo_zmbhd_bo1_pap does not move
    {"Kino der Toten", kOldColor, {1, 1, 1}, kOldShine, {}}};
static_assert(kImageCount == kImages && sizeof(kImage) / sizeof(kImage[0]) == kImages && sizeof(kCamo) / sizeof(kCamo[0]) == kCamos, "the numbers in camo.h");

std::wstring g_folder;  // of the trainer
ID3D11ShaderResourceView* g_views[kImages];
bool g_looked;
bool g_bad[kImages];  // damaged
struct Found { int pack = -1; uint64_t at = 0, size = 0; };  // at: in the file
std::vector<std::wstring> g_packs;
Found g_found[kImages][4];

struct File {
    FILE* f;
    explicit File(const std::wstring& path) : f(_wfopen(path.c_str(), L"rb")) {}
    ~File() { if (f) fclose(f); }
    File(const File&) = delete;
    File& operator=(const File&) = delete;
    bool Read(uint64_t at, void* out, size_t size) { return !_fseeki64(f, int64_t(at), SEEK_SET) && fread(out, 1, size, f) == size; }
};

std::wstring Wide(const std::string& s) {
    std::wstring out(size_t(MultiByteToWideChar(CP_UTF8, 0, s.data(), int(s.size()), nullptr, 0)), 0);
    MultiByteToWideChar(CP_UTF8, 0, s.data(), int(s.size()), &out[0], int(out.size()));
    return out;
}

// The text of a small file, empty when there is none.
std::string Text(const std::wstring& path) {
    File file(path);
    if (!file.f) return {};
    std::string text(1 << 20, 0);
    text.resize(fread(&text[0], 1, text.size(), file.f));
    return text;
}

// Where Black Ops 3 may be: the folder named in blackops3.txt, then the game folders of Steam.
std::vector<std::wstring> Places() {
    std::vector<std::wstring> places;
    std::string own = Text(g_folder + L"\\blackops3.txt");
    if (!own.compare(0, 3, "\xEF\xBB\xBF")) own.erase(0, 3);
    own = own.substr(0, own.find_first_of("\r\n"));
    while (!own.empty() && strchr("\" \\/", own.back())) own.pop_back();
    while (!own.empty() && strchr("\" ", own.front())) own.erase(0, 1);
    if (!own.empty()) places.push_back(Wide(own));

    const wchar_t kGame[] = L"\\steamapps\\common\\Call of Duty Black Ops III";
    wchar_t steam[MAX_PATH] = {};
    DWORD size = sizeof(steam) - sizeof(wchar_t);
    if (RegGetValueW(HKEY_CURRENT_USER, L"Software\\Valve\\Steam", L"SteamPath", RRF_RT_REG_SZ, nullptr, steam, &size)) return places;
    places.push_back(std::wstring(steam) + kGame);
    // Every other folder is a line like "path" "F:\\SteamLibrary".
    std::string list = Text(std::wstring(steam) + L"\\steamapps\\libraryfolders.vdf");
    for (size_t at = 0; (at = list.find("\"path\"", at)) != std::string::npos;) {
        size_t from = list.find('"', at + 6), to = from == std::string::npos ? from : list.find('"', from + 1);
        if (to == std::string::npos) break;
        std::string path;
        for (size_t i = from + 1; i < to; i++) {
            path += list[i];
            if (list[i] == '\\' && list[i + 1] == '\\') i++;
        }
        places.push_back(Wide(path) + kGame);
        at = to;
    }
    return places;
}

// Adds what a block of LZ4 holds. False when the block is damaged.
bool Unpack(const uint8_t* in, size_t size, Bytes& out, size_t most) {
    const uint8_t* end = in + size;
    const size_t start = out.size();
    auto length = [&](size_t& n) {
        if (n != 15) return true;
        for (uint8_t more = 255; more == 255; n += more) {
            if (in == end) return false;
            more = *in++;
        }
        return true;
    };
    while (in < end) {
        const uint8_t token = *in++;
        size_t plain = token >> 4, copy = token & 15;
        if (!length(plain) || plain > size_t(end - in) || out.size() + plain > most) return false;
        out.insert(out.end(), in, in + plain);
        in += plain;
        if (in == end) return true;  // the last one has nothing to copy
        if (end - in < 2) return false;
        const size_t back = in[0] | in[1] << 8;
        in += 2;
        if (!length(copy) || !back || back > out.size() - start || out.size() + copy + 4 > most) return false;
        for (copy += 4; copy; copy--) out.push_back(out[out.size() - back]);
    }
    return true;
}

// An entry of the pack: groups of up to 30 pieces. Each group begins with how many there are, a place, and for each
// piece its size and in the upper 8 bits how it is packed. Groups start at multiples of 128.
bool Entry(const Bytes& raw, Bytes& out, size_t most) {
    constexpr size_t kHead = 128;
    for (size_t at = 0; at + kHead <= raw.size(); at = (at + 127) & ~size_t(127)) {
        uint32_t head[32];
        memcpy(head, &raw[at], kHead);
        if (head[0] > 30) return false;
        at += kHead;
        for (uint32_t i = 0; i < head[0]; i++) {
            const size_t size = head[2 + i] & 0xFFFFFF;
            const uint32_t how = head[2 + i] >> 24;
            if (size > raw.size() - at) return false;
            if (how == 3) {
                if (!Unpack(&raw[at], size, out, most)) return false;
            } else if (how == 0) {
                if (out.size() + size > most) return false;
                out.insert(out.end(), raw.begin() + ptrdiff_t(at), raw.begin() + ptrdiff_t(at + size));
            }  // the rest is only there to fill up
            at += size;
        }
    }
    return true;
}

// Looks which of the images are in a pack. The upper four bits of the numbers are not always the same.
constexpr uint64_t kKeyBits = (1ull << 60) - 1;
void Search(const std::wstring& path) {
    struct { uint32_t magic; uint16_t unknown, version; uint64_t one, size, count, data, dataSize, keys, keysAt, keysSize; } head;
    static_assert(sizeof(head) == 72, "layout of the pack");
    struct Key { uint64_t key, at, size; };
    File pack(path);
    if (!pack.f || !pack.Read(0, &head, sizeof(head)) || head.magic != 0x4950414B || !head.keys || head.keys > 1000000) return;
    std::vector<Key> keys(size_t(head.keys));
    if (!pack.Read(head.keysAt, keys.data(), keys.size() * sizeof(Key))) return;
    static const std::unordered_map<uint64_t, Found*> wanted = [] {
        std::unordered_map<uint64_t, Found*> all;
        for (int n = 0; n < kImages; n++) for (UINT i = 0; i < kImage[n].sizes; i++) all[kImage[n].keys[i] & kKeyBits] = &g_found[n][i];
        return all;
    }();
    bool any = false;
    for (const Key& k : keys) {
        auto it = wanted.find(k.key & kKeyBits);
        if (it == wanted.end() || it->second->pack >= 0) continue;
        *it->second = {int(g_packs.size()), head.data + k.at, k.size};
        any = true;
    }
    if (any) g_packs.push_back(path);
}

bool HasImage(int n) {
    if (n == kNone) return true;
    if (g_bad[n]) return false;
    for (UINT i = 0; i < kImage[n].sizes; i++) if (g_found[n][i].pack < 0) return false;
    return true;
}

template <class F>
bool ForImages(int camo, F f) {  // until one is false
    const Camo& c = kCamo[camo];
    for (int n : {c.color, c.shine, c.layers[0].image, c.layers[1].image, c.layers[2].image}) if (n != kNone && !f(n)) return false;
    return true;
}

void Look() {
    g_looked = true;
    for (const std::wstring& place : Places()) {
        const std::wstring zone = place + L"\\zone\\";
        // Most are in the first ones. What the game loads at its start, such as the camo of Shadows of Evil, is in the others.
        bool any = false;
        for (const wchar_t* packs : {L"base*.xpak", L"*initial.xpak"}) {
            WIN32_FIND_DATAW file;
            HANDLE all = FindFirstFileW((zone + packs).c_str(), &file);
            if (all == INVALID_HANDLE_VALUE) continue;
            any = true;
            do Search(zone + file.cFileName); while (FindNextFileW(all, &file));
            FindClose(all);
        }
        if (!any) continue;
        int images = 0, camos = 0;
        for (int n = 0; n < kImages; n++) {
            if (HasImage(n)) images++;
            else Log("Camo: %s was not found", kImage[n].name);
        }
        for (int c = 0; c < kCamos; c++) camos += ForImages(c, HasImage);
        Log("Camo: %ls has %d of %d images, enough for %d of %d camos", place.c_str(), images, kImages, camos, kCamos);
        if (camos) return;
        for (auto& image : g_found) for (Found& f : image) f = {};
        g_packs.clear();
    }
    Log("Camo: Black Ops 3 was not found, so there are none of its camos");
}

bool Make(ID3D11Device* device, int n) {
    const Image& image = kImage[n];
    const UINT block = image.format == DXGI_FORMAT_BC1_UNORM_SRGB ? 8 : 16;
    Bytes texels[4];
    D3D11_SUBRESOURCE_DATA data[4] = {};
    for (UINT i = 0; i < image.sizes; i++) {
        const Found& found = g_found[n][i];
        const size_t side = image.width >> i, size = side * side / 16 * block, most = 2 * size;  // the smallest one is followed by all that are smaller still
        File pack(g_packs[size_t(found.pack)]);
        if (!pack.f || found.size > 2 * most + 4096) return false;
        Bytes raw(size_t(found.size));
        texels[i].reserve(most);
        if (!pack.Read(found.at, raw.data(), raw.size()) || !Entry(raw, texels[i], most) || texels[i].size() < size) return false;
        data[i] = {texels[i].data(), UINT(side / 4 * block), 0};
    }
    D3D11_TEXTURE2D_DESC td = {image.width, image.width, image.sizes, 1, image.format, {1, 0}, D3D11_USAGE_IMMUTABLE, D3D11_BIND_SHADER_RESOURCE, 0, 0};
    ID3D11Texture2D* texture = nullptr;
    if (FAILED(device->CreateTexture2D(&td, data, &texture))) return false;
    HRESULT hr = device->CreateShaderResourceView(texture, nullptr, &g_views[n]);
    texture->Release();
    return SUCCEEDED(hr);
}

}  // namespace

void Load(HMODULE self) {
    wchar_t path[MAX_PATH] = {};
    GetModuleFileNameW(self, path, MAX_PATH);
    g_folder = path;
    g_folder.resize(g_folder.find_last_of(L"\\/") + 1);
    if (!g_folder.empty()) g_folder.pop_back();
}

bool Has(int camo) {
    if (!g_looked) Look();
    return camo >= 0 && camo < kCamos && ForImages(camo, HasImage);
}
bool Available() {
    for (int c = 0; c < kCamos; c++) if (Has(c)) return true;
    return false;
}
const char* Name(int camo) { return kCamo[camo].name; }

const float (*Rows())[4] {
    static float rows[kCamos * kRows][4];
    float (*r)[4] = rows;
    for (const Camo& c : kCamo) {
        auto row = [&](float x, float y, float z, float w) { (*r)[0] = x; (*r)[1] = y; (*r)[2] = z; (*r++)[3] = w; };
        row(c.colorTint[0], c.colorTint[1], c.colorTint[2], float(c.color));
        row(float(c.shine), c.shine == kNone ? 0 : float(kImage[c.shine].width), c.color == kNone ? 0 : float(kImage[c.color].width), 0);
        for (const Layer& l : c.layers) {
            row(l.tint[0], l.tint[1], l.tint[2], float(l.image));
            row(l.scroll[0], l.scroll[1], l.scale[0], l.scale[1]);
            row(l.offset[0], l.offset[1], l.zoom[0], l.zoom[1]);
            row(l.turn[0], l.turn[1], l.zoomSpeed, l.depth);
            row(l.flicker[0], l.flicker[1], l.flicker[2], l.flicker[3]);
            // The crystals have a seam at the top, so they are mirrored there.
            row(l.image == kNone ? 0 : float(kImage[l.image].width), l.still, l.image == kCrystal, 0);
        }
        r = rows + (&c - kCamo + 1) * kRows;
    }
    return rows;
}

bool Use(ID3D11Device* device, int camo) {
    if (!Has(camo)) return false;
    return ForImages(camo, [&](int n) {
        if (g_views[n] || Make(device, n)) return true;
        Log("Camo: %s can't be used", kImage[n].name);
        g_bad[n] = true;
        return false;
    });
}

ID3D11ShaderResourceView* const* Images() { return g_views; }

void Reset() {
    for (auto*& v : g_views) { if (v) v->Release(); v = nullptr; }
}

}  // namespace camo

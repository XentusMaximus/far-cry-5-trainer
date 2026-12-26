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
    int bumps = kNone;      // how the surface is bent. Not needed to use the camo
    float metal[3] = {};    // the color of what is reflected
    float smooth = 0;       // up to 1. 0 for those that have only a simple shine
};

enum ImageName {
    kCrystal, kOpal, kStreaks, kIce, kZodColor, kZodGlow, kZodGlow3, kIslandColor, kObsidianGlow2, kObsidianGlow3,
    kMeteor, kDragonColor, kDragonCracks, kDragonMask, kNineColor, kNineGlow2, kStormGlow, kStormGlow2, kOldColor,
    kOldShine, kContractsGlow, kContractsBumps, kContractsCrystalsGlow, kContractsCrystalsBumps, kCodxpGlow,
    kCodxpColor, kCodxpBumps, kCodxpGlow2, kCwlGlow, kCwlColor, kCwlBumps, kGoldBumps, kDiamondInlayGlow,
    kDiamondInlayColor, kDiamondInlayShine, kDiamondInlayBumps, kInfinityGlow2, kObsidianBumps,
    kShuffleboardColor, kHypnosis2Color, kShuffleboardBumps, kRainbowCandy2Color,
    kRainbowCandy2Shine, kVictorian2Bumps, kWatermelonGlow, kWatermelonGlow2, kWatermelonColor, kWatermelonBumps,
    kHoneycombAmberColor, kHoneycombAmberGlow, kObsidianBumps3, kCe115Glow, kCe115Color, kCe115Bumps, kCeBo3Glow,
    kCeBo3Color, kCeCyborgGlow, kCeCyborgColor, kCeCyborgBumps, kObsidianColor, kLucidGlow, kLucidBumps, kPatricksGlow,
    kPatricksColor, kPatricksShine, kPatricksBumps, kWinterGlowC2, kWinterColor, kWinterGlowShine, kArtBattleGlowC2,
    kArtBattleEpicGlow, kArtBattleSchemeColor, kArtBattleGlowMask, kArtSchemeColor, kArtGoldColor, kArtBattleGoldShine,
    kObsidianMask, kBloodyhellColor, kBloodyhellShine, kBloodyhellBumps, kChameleonLegendMask, kFlecktarnGlowColor,
    kFlecktarnLegendColor, kHeatstrokeGlowColor, kHeatstrokeLegendColor, kScorchGlowA, kScorchGlowColor, kScorchShine,
    kSection9Glow, kSection9Color, kSection9Shine, kSection9Bumps, kLoyaltyPrestigeGlow, kLoyaltyShine, kLoyaltyBumps,
    kNuketownGlow, kNuketownColor, kNuketownShine, kNuketownBumps, kIceColor, kIceShine, kIceBumps, kWarTornEpicGlow,
    kWarTornColor, kWarTornBumps, kImageCount};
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
    {"i_t7_camo_zmbhd_bo1_pap_s", DXGI_FORMAT_BC1_UNORM_SRGB, 1024, 4, {0x6ca69b74f5b6bbfe, 0x559b7326e2a6005f, 0x3300451d1f26705e, 0x0b84fd0c37ce47d0}},
    {"i_t7_camo_loot_contracts_e", DXGI_FORMAT_BC7_UNORM_SRGB, 1024, 4, {0x68442962def5e884, 0x42c3ece98404c2c1, 0x2eb9c5919370963a, 0x08b8c436291cce7a}},
    {"i_t7_camo_loot_contracts_n", DXGI_FORMAT_BC7_UNORM, 1024, 4, {0x7baccf37a84f7404, 0x475810fccb53cf0c, 0x23ff0f5aedef0e1a, 0x05c1c85f1b5fdcbc}},
    {"i_t7_camo_loot_contracts_crystals_e", DXGI_FORMAT_BC7_UNORM_SRGB, 1024, 4, {0x74f68b54df7474a6, 0x448c433eb67c5e82, 0x21562023c8f4721a, 0x0ccf6a0f584b9e9f}},
    {"i_t7_camo_loot_contracts_crystals_n", DXGI_FORMAT_BC7_UNORM, 1024, 4, {0x65be523f5948246a, 0x4a10cf8c2d589317, 0x24234893343e8be6, 0x04e7a14ff6231dcf}},
    {"i_mtl_wpn_t7_camo_codxp_e", DXGI_FORMAT_BC7_UNORM_SRGB, 1024, 4, {0x6ca6d39a5aa018fe, 0x5f31f4556f4e9744, 0x2272c93c620282d4, 0x02a4a9ef7d6185cc}},
    {"i_mtl_wpn_t7_camo_codxp_c", DXGI_FORMAT_BC7_UNORM_SRGB, 512, 4, {0x7ff5c495d1174492, 0x5d8ba45ff5bab95d, 0x2e6544a9a04280d0, 0x172c2983964ad008}},
    {"i_mtl_wpn_t7_camo_codxp_n", DXGI_FORMAT_BC7_UNORM, 1024, 4, {0x6bb4c1f6f427bcb4, 0x4a83c19134bbf950, 0x29b5acda76a5fb50, 0x01ea1534300917be}},
    {"i_mtl_wpn_t7_camo_codxp_e2", DXGI_FORMAT_BC7_UNORM_SRGB, 512, 4, {0x73545b84c32c1590, 0x58e2078918426339, 0x28ba01966cbedc3e, 0x0a6e158ee50d4fb4}},
    {"i_mtl_wpn_t7_camo_cwl_e", DXGI_FORMAT_BC7_UNORM_SRGB, 1024, 4, {0x75e87490008e97c5, 0x5738a5c3c0cb9898, 0x21be4e41c4f9935c, 0x1e1a3570daa77fcd}},
    {"i_mtl_wpn_t7_camo_cwl_c", DXGI_FORMAT_BC7_UNORM_SRGB, 1024, 4, {0x786a98b637713c73, 0x420a305837c4b66e, 0x22942ef10e1628e6, 0x15cdb7592e24ad8a}},
    {"i_mtl_wpn_t7_camo_cwl_n", DXGI_FORMAT_BC7_UNORM, 1024, 4, {0x619ea41c0c61d10d, 0x55597d4e3c3edb2e, 0x3088486b700c9c1a, 0x173c636642b42034}},
    {"i_wpn_t7_camo_gold_n", DXGI_FORMAT_BC7_UNORM, 256, 3, {0x5629a6255c8751d5, 0x38d034520246a627, 0x1b7f090c133c75e5}},
    {"i_t7_camo_diamond_inlay_e", DXGI_FORMAT_BC7_UNORM_SRGB, 1024, 4, {0x74afdff54941a261, 0x45a7097750faacea, 0x3cb5751bb83d8ddb, 0x080bf2c4f631a8a0}},
    {"i_t7_camo_diamond_inlay_c", DXGI_FORMAT_BC7_UNORM_SRGB, 1024, 4, {0x7a34284e08ffcfb0, 0x5224e40d2cc2f40b, 0x3901595baddee0c5, 0x15f6de563e33d8a5}},
    {"i_t7_camo_diamond_inlay_s", DXGI_FORMAT_BC1_UNORM_SRGB, 1024, 4, {0x6ac975dabe6cb343, 0x5268c1387f0cf9cb, 0x3f6749ac303ae60d, 0x1b49ce2c3326cb16}},
    {"i_t7_camo_diamond_inlay_n", DXGI_FORMAT_BC7_UNORM, 1024, 4, {0x785a5c71460ff938, 0x4208820446692646, 0x377087cd41d39fd9, 0x0ba0abd328412212}},
    {"i_mtl_mtl_wpn_t7_camo_inifinity_e2", DXGI_FORMAT_BC7_UNORM_SRGB, 1024, 1, {0x092767410133c061}},
    {"i_wpn_t7_camo_obsidian_n", DXGI_FORMAT_BC7_UNORM, 1024, 4, {0x7842819ee7ec1fac, 0x5ed6a0ef34bb0776, 0x32d4cb534fc68f98, 0x1e4b707457e0e5ad}},
    {"i_t7_ntx_plastic_shuffleboard_background_01_c", DXGI_FORMAT_BC7_UNORM_SRGB, 1024, 4, {0x70d0b9a53c59fa68, 0x419f4348fe23cacf, 0x23b8a2da3129f81d, 0x0a6435b0e3df38a7}},
    {"i_wpn_t7_camo_hypnosis2_c", DXGI_FORMAT_BC7_UNORM_SRGB, 1024, 4, {0x79d50b269a58d740, 0x5fb2006ba8bdf1bd, 0x21bf0b52a11f9a60, 0x0725f3080bf153fd}},
    {"i_t7_ntx_plastic_shuffleboard_background_01_n", DXGI_FORMAT_BC7_UNORM, 1024, 4, {0x7d73bb9571c77956, 0x539bfde689d8c9be, 0x36be30e4c6793943, 0x0dfac8adc1d7c342}},
    {"i_t7_camo_rainbow_candy2_c", DXGI_FORMAT_BC7_UNORM_SRGB, 1024, 4, {0x7fa52a67e08f38c9, 0x49456a06b25fb272, 0x3e7392ca0042ce07, 0x0a887be595e3b968}},
    {"i_t7_camo_rainbow_candy2_s", DXGI_FORMAT_BC4_UNORM, 1024, 4, {0x6f5124842a65a613, 0x503beeda548d608f, 0x20796b5b7fce6900, 0x1f831544a95cd175}},
    {"i_t7_camo_victorian_2_n", DXGI_FORMAT_BC7_UNORM, 1024, 4, {0x7fbd61af019f7977, 0x4a36cb7e322f7d47, 0x32a8402258d91c1a, 0x1701546e353f8e81}},
    {"i_t7_camo_summertime_wpn_wm_01_e", DXGI_FORMAT_BC7_UNORM_SRGB, 1024, 4, {0x7a3be6cc2dce078e, 0x44190b0f62fb2b6b, 0x337610967c26c165, 0x14368e4a4fe5d624}},
    {"i_t7_camo_summertime_wpn_wm_01_e2", DXGI_FORMAT_BC7_UNORM_SRGB, 1024, 4, {0x68211e892cbdeb02, 0x4a34bb763bd4e930, 0x270ccef6f476d28e, 0x1ce9ea851d9d4aa1}},
    {"i_t7_camo_summertime_wpn_wm_01_c", DXGI_FORMAT_BC7_UNORM_SRGB, 1024, 4, {0x7a1c9a3febac85d0, 0x4aa561922b8d8107, 0x345e0358866e51c8, 0x1629bd1afbd2054e}},
    {"i_t7_camo_summertime_wpn_wm_01_n", DXGI_FORMAT_BC7_UNORM, 1024, 4, {0x79deee6a478618bc, 0x55d05b2dd48e93ed, 0x278ddbd361a5f9d8, 0x1ccc9fa8229fb953}},
    {"i_t7_camo_honeycomb_amber_wpn_c", DXGI_FORMAT_BC7_UNORM_SRGB, 512, 4, {0x63ac7e31e8613419, 0x48b7e71cf4e7d694, 0x31aa30a4513d4554, 0x13509212c941019a}},
    {"i_t7_camo_honeycomb_amber_wpn_e", DXGI_FORMAT_BC7_UNORM_SRGB, 1024, 4, {0x7444cdea917033e5, 0x5f0abdd20c7bfcef, 0x260953388b7cf0bd, 0x05bcd7e18f09c3ca}},
    {"i_wpn_t7_camo_zm_dlc2_pap8_3n", DXGI_FORMAT_BC7_UNORM, 1024, 4, {0x7084b8664e2501bf, 0x426a0b084ae545c0, 0x2d77a6fc578ee63a, 0x0529a4f600fa0a6e}},
    {"i_t7_camo_ce_115_e", DXGI_FORMAT_BC7_UNORM_SRGB, 512, 4, {0x7ae9519926c524e6, 0x4eba30344010be60, 0x22156e5cfc51306b, 0x19bce8ea89f68a1f}},
    {"i_t7_camo_ce_115_c", DXGI_FORMAT_BC7_UNORM_SRGB, 512, 4, {0x6b11eb619f634ad2, 0x592386ab2d38f68b, 0x33d42fa4330633b8, 0x16796e750ba5b98e}},
    {"i_t7_camo_ce_115_n", DXGI_FORMAT_BC7_UNORM, 512, 4, {0x74b42d904049454a, 0x45fcda235c372a3f, 0x22e6aab78161fc8a, 0x13f1836f1823f1f4}},
    {"i_t7_camo_ce_bo3_e", DXGI_FORMAT_BC7_UNORM_SRGB, 1024, 4, {0x70a114dd23dd0f49, 0x526965b453c7ebf3, 0x21c40e733836aabb, 0x075e889f873757b4}},
    {"i_t7_camo_ce_bo3_c", DXGI_FORMAT_BC7_UNORM_SRGB, 1024, 4, {0x73c2b291817219d3, 0x488898f7ea7bcfd7, 0x21734ff1c5d37187, 0x101d12ca77d5d0f0}},
    {"i_t7_camo_ce_cyborg_e", DXGI_FORMAT_BC7_UNORM_SRGB, 1024, 4, {0x67216b94aeb7579c, 0x524b558c68abd314, 0x236ee2b3db5d022e, 0x1638ec00575a5e3a}},
    {"i_t7_camo_ce_cyborg_c", DXGI_FORMAT_BC7_UNORM_SRGB, 1024, 4, {0x6c969e1ffe63cf1d, 0x4b426337eb028d65, 0x362c4c256ea5679d, 0x1613ed2c3996c4dd}},
    {"i_t7_camo_ce_cyborg_n", DXGI_FORMAT_BC7_UNORM, 1024, 4, {0x7648529d9335219c, 0x598d949f7aaa6800, 0x36744052b2926125, 0x18d2fe2545edac25}},
    {"i_wpn_t7_camo_obsidian_c", DXGI_FORMAT_BC7_UNORM_SRGB, 1024, 4, {0x60fbb1d178361942, 0x5104893612c0c31a, 0x3a2dbabbd40d5189, 0x0a6a7de744c7cbc7}},
    {"i_t7_camo_loot_lucid_e", DXGI_FORMAT_BC7_UNORM_SRGB, 512, 4, {0x662f4a243ac80498, 0x4b9b13c53b1f3398, 0x259cde494bbc146e, 0x16c370f663744738}},
    {"i_t7_camo_loot_lucid_n", DXGI_FORMAT_BC7_UNORM, 1024, 4, {0x67e810a349251c17, 0x432bb8b78fe77807, 0x2486ddc3649fbbce, 0x1535968d1b1521be}},
    {"i_t7_camo_loot_patricks_e", DXGI_FORMAT_BC7_UNORM_SRGB, 512, 4, {0x7a06f0fc260cb7c8, 0x5c8dd01fafa82eb3, 0x26a0a5ed01dcee15, 0x142831aec361ae13}},
    {"i_t7_camo_loot_patricks_c", DXGI_FORMAT_BC7_UNORM_SRGB, 512, 4, {0x7b7519e270903021, 0x438863455896807f, 0x260ae5e533ad0764, 0x04b35db83c8b773d}},
    {"i_t7_camo_loot_patricks_s", DXGI_FORMAT_BC4_UNORM, 512, 3, {0x5a0319f211cf2391, 0x37489478e0d62f86, 0x098dc0c10120d4c7}},
    {"i_t7_camo_loot_patricks_n", DXGI_FORMAT_BC7_UNORM, 1024, 4, {0x7cb02e819a5623cf, 0x5b2847343482ad40, 0x2ec2c195dc90038b, 0x0850236aa289e2d6}},
    {"i_t7_camo_soviet_winter_blue_emissive_c2", DXGI_FORMAT_BC7_UNORM_SRGB, 1024, 3, {0x486087b590bc3b32, 0x24f613d2bf2502ae, 0x033676aab0be7348}},
    {"i_t7_camo_soviet_winter_blue_c", DXGI_FORMAT_BC7_UNORM_SRGB, 1024, 4, {0x7eb81ec72b65e91e, 0x46b4a86336b7fd58, 0x30969818be4c8a9f, 0x09940ed40dbe3fc6}},
    {"i_t7_camo_soviet_winter_blue_emissive_s", DXGI_FORMAT_BC4_UNORM, 1024, 4, {0x7c273acdf93620bc, 0x45b8b4c99c1debc8, 0x2ea930952ce28674, 0x195d60ec25eb83f1}},
    {"i_t7_camo_artofwar_battle_emissive_c2", DXGI_FORMAT_BC7_UNORM_SRGB, 512, 4, {0x688a3933e592fee9, 0x4c6f518d41de37b3, 0x2cacefc7e7ac0ad8, 0x14e3657356527af1}},
    {"i_t7_camo_artofwar_battle_epic_emissive", DXGI_FORMAT_BC7_UNORM_SRGB, 512, 4, {0x692c0bc67b0a8cfe, 0x4ffd35b34bdc2d24, 0x3f8ffaeeaa959626, 0x0a39275e43750d97}},
    {"i_t7_camo_artofwar_battle_scheme_c", DXGI_FORMAT_BC7_UNORM_SRGB, 512, 4, {0x652102e073cd0eef, 0x54edafd3a5235098, 0x285dd5715aa3264d, 0x0fe12adb5139bfe9}},
    {"i_t7_camo_artofwar_battle_emissive_r", DXGI_FORMAT_BC7_UNORM_SRGB, 512, 4, {0x6df35e5337ea9244, 0x5c083ddefc181c75, 0x31dda9cdb5dfb528, 0x02a4777923fafb87}},
    {"i_t7_camo_artofwar_scheme_c", DXGI_FORMAT_BC7_UNORM_SRGB, 512, 4, {0x7e8e64055940de24, 0x4bf76126378d4ba7, 0x2a9522b96649dce7, 0x0a909fdf6ad2cf50}},
    {"i_t7_camo_artofwar_gold_c", DXGI_FORMAT_BC7_UNORM_SRGB, 512, 4, {0x6bc3d74e82fd9919, 0x54900a8dab34f5e3, 0x3c1bcd23a1a60aea, 0x07e77f8c39501aa7}},
    {"i_t7_camo_artofwar_battle_gold_s", DXGI_FORMAT_BC1_UNORM_SRGB, 512, 3, {0x572decaf556d8ec8, 0x2bca17420f515268, 0x1343525b2bd6ed52}},
    {"i_wpn_t7_camo_obsidian_r", DXGI_FORMAT_BC4_UNORM, 512, 3, {0x542e0f24ac73d6f0, 0x363622babbf7b8bc, 0x1ac229e3d8093a15}},
    {"i_wpn_t7_camo_bloodyhell_c", DXGI_FORMAT_BC7_UNORM_SRGB, 512, 4, {0x6974e6187805dacb, 0x5a9efda6e342b66f, 0x2b267e253e996f35, 0x0ab5f7347a9c7f7e}},
    {"i_t7_camo_bloodyhell_s", DXGI_FORMAT_BC4_UNORM, 512, 3, {0x474de72b2b761a96, 0x2eb7cec26200ce13, 0x19f5e90d274fb750}},
    {"i_wpn_t7_camo_bloodyhell_n", DXGI_FORMAT_BC7_UNORM, 1024, 4, {0x77e51b7648500045, 0x4b77de6273defddd, 0x3c7c938be78aab33, 0x13b85db4bb2db98e}},
    {"i_t7_camo_chameleon_legend_r", DXGI_FORMAT_BC7_UNORM_SRGB, 512, 4, {0x6057517854654f5e, 0x45d50cd2817176ee, 0x2adfacd87a4a097e, 0x06a89315568993ec}},
    {"i_t7_camo_flecktarn_emissive_c", DXGI_FORMAT_BC7_UNORM_SRGB, 512, 4, {0x768c63360245ed18, 0x5a62694dcc4cbe0c, 0x3b85b7c0836d33d8, 0x02b506b84a016a83}},
    {"i_t7_camo_flecktarn_legend_c", DXGI_FORMAT_BC7_UNORM_SRGB, 512, 4, {0x6413bdaa796ea893, 0x5fa01f96d2f90593, 0x2a4a97feb8bacecd, 0x1bd4422948bafac7}},
    {"i_t7_camo_heatstroke_emissive_c", DXGI_FORMAT_BC7_UNORM_SRGB, 512, 4, {0x647017f5b6e2664e, 0x59280b9216ab06b2, 0x225f7e894b417143, 0x179cffb3825e5e15}},
    {"i_t7_camo_heatstroke_legend_c", DXGI_FORMAT_BC7_UNORM_SRGB, 512, 4, {0x65a65a81742e8bc0, 0x4fc8e15240eb2a84, 0x318a7c858a2790cc, 0x0712e4a46cc044b7}},
    {"i_t7_camo_scorch_emissive_a", DXGI_FORMAT_BC7_UNORM_SRGB, 256, 3, {0x46a1a158193645dd, 0x266b07576f1c32c3, 0x0f2c7b342353533d}},
    {"i_t7_camo_scorch_emissive_c", DXGI_FORMAT_BC7_UNORM_SRGB, 512, 4, {0x75139497206a1f66, 0x41e1a32a3e038268, 0x2c6abefa2b043bc2, 0x0e6014ae8f43ba4f}},
    {"i_t7_camo_scorch_s", DXGI_FORMAT_BC1_UNORM_SRGB, 512, 3, {0x489d22d398a0eb63, 0x32af761c4bb8c5bb, 0x0c4b6433f3f9c650}},
    {"i_t7_camo_loot_section9_e", DXGI_FORMAT_BC7_UNORM_SRGB, 512, 4, {0x75e69b582ba734d8, 0x5291e953a7574f83, 0x3c3302ccc714d9fb, 0x0e1f59407105a29d}},
    {"i_t7_camo_loot_section9_c", DXGI_FORMAT_BC7_UNORM_SRGB, 1024, 4, {0x780c79a017d37d7b, 0x467f52cbbe114b1d, 0x3b483bcc544f121c, 0x17dffe11555d5f9c}},
    {"i_t7_camo_loot_section9_s", DXGI_FORMAT_BC1_UNORM_SRGB, 512, 3, {0x5e3e1122cdd65c7f, 0x33c65df09bc3d7de, 0x10a96bad82323696}},
    {"i_t7_camo_loot_section9_n", DXGI_FORMAT_BC7_UNORM, 1024, 4, {0x7baccf37a84f7404, 0x475810fccb53cf0c, 0x23ff0f5aedef0e1a, 0x05c1c85f1b5fdcbc}},
    {"i_t7_camo_loyalty_prestige_e", DXGI_FORMAT_BC7_UNORM_SRGB, 1024, 4, {0x61ae69d03d59867f, 0x527c3d9cbc01d49d, 0x3877aab03d4670a7, 0x167b3d4a52b908a8}},
    {"i_t7_camo_loyalty_s", DXGI_FORMAT_BC1_UNORM_SRGB, 1024, 4, {0x68152b6a498934a6, 0x56959a1fd45f7b4f, 0x30a288a6259a3c45, 0x1109c93f345839e1}},
    {"i_t7_camo_loyalty_n", DXGI_FORMAT_BC7_UNORM, 1024, 4, {0x7c9178cb669d085b, 0x460ec5eccb62a9a2, 0x3a171916a3955ea1, 0x0635c0efdb5ceb5b}},
    {"i_t7_camo_nuketown_e", DXGI_FORMAT_BC7_UNORM_SRGB, 1024, 3, {0x46fda5b8deed2fee, 0x3eba40d1fa341dbe, 0x1d997c01168e9902}},
    {"i_t7_camo_nuketown_c", DXGI_FORMAT_BC7_UNORM_SRGB, 1024, 4, {0x7fe1743633b93f32, 0x560bf9d9fdc64dfb, 0x2100cf84db1afc6b, 0x0e607d367dacc36b}},
    {"i_t7_camo_nuketown_s", DXGI_FORMAT_BC1_UNORM_SRGB, 1024, 3, {0x5ca271d5fbc4f0fe, 0x271dec9bb6ce67c0, 0x1753bf49a394584c}},
    {"i_t7_camo_nuketown_n", DXGI_FORMAT_BC7_UNORM, 1024, 3, {0x55e5c8515aec4157, 0x38df5759d633d57b, 0x091de80ccd291d40}},
    {"i_mtl_wpn_t7_camo_ice_c", DXGI_FORMAT_BC1_UNORM_SRGB, 1024, 4, {0x78fc3bfd0ac5871a, 0x5b60ed3db1bbde69, 0x25b2cd0f7328b09b, 0x018deedb8b2707f1}},
    {"i_mtl_wpn_t7_camo_ice_s", DXGI_FORMAT_BC1_UNORM_SRGB, 1024, 4, {0x6fabeeceb6a10935, 0x59a1db0a54993856, 0x3f836ad524bdd76f, 0x09130dc001488f5c}},
    {"i_mtl_wpn_t7_camo_ice_n", DXGI_FORMAT_BC7_UNORM, 1024, 4, {0x703a78a7afa463ff, 0x5b6eaed60b8065f5, 0x20a487f3d980f556, 0x1ca617446f6df618}},
    {"i_wpn_t7_camo_war_torn_epic_e", DXGI_FORMAT_BC1_UNORM_SRGB, 1024, 4, {0x74afd70d49a44a44, 0x44842cb39c3e87ef, 0x3cac76a92d8f4970, 0x19894aa802218c2e}},
    {"i_wpn_t7_camo_war_torn_c", DXGI_FORMAT_BC1_UNORM_SRGB, 1024, 4, {0x66a3f4ba3f4457f5, 0x40da66b08373cc9f, 0x2c49bd9ad610b566, 0x0efb261e0266262b}},
    {"i_wpn_t7_camo_war_torn_n", DXGI_FORMAT_BC7_UNORM, 1024, 4, {0x68886905bdbe9653, 0x4be388cfca97e51c, 0x234c36e420df8d07, 0x170bfd0e78b4b01b}}};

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
    {"Kino der Toten", kOldColor, {1, 1, 1}, kOldShine, {}},
    // mtl_t7_camo_loot_contract
    {"Rage Quit", kNone, {1, 1, 1}, kNone, {
        {kContractsGlow, {4.95f, 0.2905f, 0.01224f}, {0.001f, 0}, {0.3f, 0.3f}, {0, 0}, {1, 2}, {0, 0}, 0.5f, 0.1f, {1, 1, 0.228f, 0.5f}, false},
        {kObsidianGlow2, {0.6937f, 0.1734f, 0}, {-0.05f, -0.03f}, {0.9f, 0.9f}, {0, 0}, {1.2f, 1}, {0, 0}, 0.0005f, 0.025f, {1, 1, 0, 0}, false}}, kContractsBumps, {0.05f, 0.05f, 0.05f}, 0.9412f},
    // mtl_t7_camo_loot_contract_crystals
    {"Underworld", kNone, {0, 0, 0}, kNone, {
        {kIce, {29.88f, 2.118f, 0}, {0.02f, 0}, {2, 2}, {0, 0}, {1, 1}, {0, 0}, 0, 0.05f, {1, 1, 0.228f, 0.5f}, false},
        {kObsidianGlow2, {1.375f, 24.98f, 0.37f}, {-0.05f, -0.03f}, {0.9f, 0.9f}, {0, 0}, {1.2f, 1}, {0, 0}, 0.0005f, 0.02f, {1, 1, 0, 0}, false},
        {kContractsCrystalsGlow, {222, 122.7f, 18.96f}, {-2.6f, 0}, {1, 1}, {0, 0}, {1, 1}, {0, 0}, 1, 0, {0, 1, 0, 0}, true}}, kContractsCrystalsBumps, {0.05f, 0.05f, 0.05f}, 0.9412f},
    // mtl_wpn_t7_camo_codxp
    {"CoD XP", kCodxpColor, {1, 1, 1}, kNone, {
        {kStormGlow, {13.72f, 4.95f, 0}, {0.05f, 0.08f}, {2, 2}, {0, 0}, {1, 1}, {0.36f, 0.72f}, 0, 0.02f, {1, 1, 0.1f, 0}, false},
        {kZodGlow3, {80, 15.03f, 0}, {0.06f, 0.08f}, {0.5f, 0.5f}, {0, 0}, {1, 1}, {0, 0}, 0, 0.03f, {0, 1, 0, 0}, false},
        {kCodxpGlow, {33, 1.937f, 0.0816f}, {0, 0}, {1, 1}, {0, 0}, {1, 1}, {0, 0}, 0, 0, {1, 1, 0, 0}, true}}, kCodxpBumps, {0.05f, 0.05f, 0.05f}, 0.8824f},
    // mtl_wpn_t7_camo_cwl
    {"CoD World League", kCwlColor, {1, 1, 1}, kNone, {
        {kStormGlow, {10.29f, 3.713f, 0}, {0.05f, 0.08f}, {2, 2}, {0, 0}, {1, 1}, {0.36f, 0.72f}, 0, 0.02f, {1, 1, 0.1f, 0}, false},
        {kCodxpGlow2, {60, 11.27f, 0}, {0.06f, 0.08f}, {0.5f, 0.5f}, {0, 0}, {1, 1}, {0, 0}, 0, 0.03f, {0, 1, 0, 0}, false},
        {kCwlGlow, {22.27f, 0.1626f, 0.0234f}, {0, 0}, {1, 1}, {0, 0}, {1, 1}, {0, 0}, 0, 0, {1, 1, 0, 0}, true}}, kCwlBumps, {0.05f, 0.05f, 0.05f}, 1},
    // mtl_wpn_t7_camo_gold. Its shine is in a file that was not looked into, so that is made up here.
    {"Gold", kNone, {1, 1, 1}, kNone, {}, kGoldBumps, {1, 0.6f, 0.16f}, 1},
    // mtl_t7_camo_diamond_inlay
    {"Diamond", kDiamondInlayColor, {1, 1, 1}, kDiamondInlayShine, {
        {kDiamondInlayGlow, {100, 100, 100}, {0.02f, -0.7f}, {6, 6}, {0, 0}, {1, 1}, {0, 0}, 0.128f, 0, {0, 0.5f, 0.3f, 4}, true}}, kDiamondInlayBumps, {1, 1, 1}, 1},
    // mtl_wpn_t7_camo_darkmater_epic
    {"Dark Matter", kNone, {1, 1, 1}, kNone, {
        {kDiamondInlayGlow, {512, 3.261f, 2.058f}, {0.02f, 0.02f}, {1, 0.8f}, {0, 0}, {1, 1}, {0, 0}, 0, 0.1f, {0.01f, 1, 0.228f, 0.5f}, false},
        {kInfinityGlow2, {0.9677f, 3.84f, 30.47f}, {0.06f, -0.07f}, {1, 2}, {0, 0}, {1, 1}, {-4.8f, 0.6f}, 0.1f, 0.05f, {1, 1, 0, 0}, false},
        {kInfinityGlow2, {22.05f, 1.71f, 82.96f}, {0.01f, -0.03f}, {1, 1}, {0, 0}, {1, 1}, {3.3f, 2.6f}, 1, 0.02f, {0, 1, 0, 0}, false}}, kObsidianBumps, {0.05f, 0.05f, 0.05f}, 1},
    // mtl_wpn_t7_camo_transgression
    {"Transgression", kHypnosis2Color, {1, 1, 1}, kNone, {
        {kZodGlow3, {13.2f, 0.02624f, 0.02624f}, {0.02f, 0.06f}, {1, 1}, {0, 0}, {1, 1}, {0.36f, 0.72f}, 0, 0.02f, {1, 1, 0.1f, 0}, false},
        {kZodGlow3, {17.06f, 0.3184f, 0.02944f}, {0.02f, -0.061f}, {1, 1}, {0, 0}, {1, 1}, {0, 0}, 0, 0.02f, {0, 1, 0, 0}, false},
        {kShuffleboardColor, {0, 0, 0}, {0, 0}, {1, 1}, {0, 0}, {1, 1}, {0, 0}, 0, 0, {1, 1, 0, 0}, true}}, kShuffleboardBumps, {0.05f, 0.05f, 0.05f}, 0.5f},
    // mtl_t7_camo_vip_bubbles
    {"Empire", kNone, {0.0999f, 0.0999f, 0.0999f}, kRainbowCandy2Shine, {
        {kStreaks, {0, 0, 0}, {0.2f, 0.2f}, {1, 1}, {0, 0}, {1, 1}, {0, 0}, 0, 0.15f, {1, 1, 0, 1}, false},
        {kOpal, {3.382f, 2.184f, 0.679f}, {0, 0.1f}, {0.8f, 1.2f}, {-0.9f, 0}, {1, 1}, {0, 0}, 0, 0.1f, {1, 1, 0, 0}, false},
        {kRainbowCandy2Color, {12.72f, 1.918f, 1.918f}, {0, 0}, {1, 1}, {0, 0}, {1, 1.1f}, {0, 0}, 0.01f, 0.01f, {1, 1, 0, 0}, false}}, kVictorian2Bumps, {0.7835f, 0.3924f, 0.02426f}, 0.8647f},
    // mtl_t7_camo_summertime_wpn
    {"Watermelon", kWatermelonColor, {1, 1, 1}, kNone, {
        {kCrystal, {3.84f, 11.55f, 0}, {0.2f, 0}, {0.5f, 0.5f}, {0, 0}, {1, 1}, {0, 0}, 0, 1, {1, 1, 0.228f, 0}, false},
        {kWatermelonGlow, {0, 10.38f, 1.368f}, {0, -0.04f}, {1, 1.3f}, {0, 0}, {1.2f, 4}, {0, 1}, 0, 0.2f, {1, 1, 0, 0}, false},
        {kWatermelonGlow2, {0, 0, 0}, {-0.6f, 0}, {1, 1}, {0, 0}, {1, 1}, {0, 0}, 0, 0, {0, 1, 0, 0}, true}}, kWatermelonBumps, {0.05f, 0.05f, 0.05f}, 0.9412f},
    // mtl_t7_camo_honeycomb_amber_wpn
    {"Honeycomb", kNone, {1, 1, 1}, kNone, {
        {kHoneycombAmberColor, {0.6779f, 0.2595f, 0.0429f}, {0, 0}, {1, 1}, {0, 0}, {1, 1}, {0, 0}, 0, 0.15f, {0.1f, 1, 1, 0.5f}, false},
        {kHoneycombAmberGlow, {0.6561f, 0.1719f, 0}, {0.01f, 0}, {2, 2}, {0, 0}, {1, 1}, {37.5f, 0}, 0, 0.01f, {1, 1, 0.01f, 0.03f}, false},
        {kObsidianGlow2, {2.668f, 0.3369f, 0}, {0, 0}, {1, 1}, {-0.6f, 0.3f}, {1, 1}, {0, 0}, 0, 0.05f, {1, 1, 0, 0}, false}}, kObsidianBumps3, {0.05f, 0.05f, 0.05f}, 0.5294f},
    // mtl_t7_camo_ce_115
    {"Weaponized 115", kCe115Color, {1, 1, 1}, kNone, {
        {kIce, {0.14f, 4.458f, 0.07486f}, {0, 0}, {1, 1}, {0, 0}, {1, 1}, {0, 0}, 0, 0.1f, {0, 1, 0, 1}, false},
        {kCe115Glow, {0.06575f, 0.3112f, 0.03515f}, {0, 0}, {1, 1}, {0, 0}, {1, 1}, {0, 0}, 0, 0.1f, {1, 1, 0, 0}, true}}, kCe115Bumps, {0.05f, 0.05f, 0.05f}, 0.5294f},
    // mtl_t7_camo_ce_zmbhd_115
    {"Weaponized 115, Zombies", kZodColor, {1, 1, 1}, kNone, {
        {kIce, {0, 3.163f, 7.951f}, {0, 0}, {1, 1}, {0, 0}, {1, 1}, {0, 0}, 0, 0.15f, {0.1f, 1, 1, 0.5f}, false},
        {kObsidianGlow2, {0.05729f, 2.993f, 18.99f}, {0.01f, 0}, {2, 2}, {0, 0}, {1, 1}, {37.5f, 0}, 0, 0.01f, {1, 1, 0.01f, 0.03f}, false},
        {kObsidianGlow2, {0.5501f, 4.006f, 21.95f}, {0, 0}, {1, 1}, {-0.6f, 0.3f}, {1, 1}, {0, 0}, 0, 0.05f, {1, 1, 0, 0}, false}}, kObsidianBumps3, {0.05f, 0.05f, 0.05f}, 0.5294f},
    // mtl_t7_camo_ce_bo3
    {"Black Ops III", kCeBo3Color, {1, 1, 1}, kNone, {
        {kCeBo3Glow, {23.14f, 4.519f, 0.0096f}, {0, 0}, {1, 1}, {0, 0}, {1, 1}, {0, 0}, 0, 0, {0, 1, 1, 1}, false}}, kNone, {0.05f, 0.05f, 0.05f}, 1},
    // mtl_t7_camo_ce_cyborg
    {"Cyborg", kCeCyborgColor, {1, 1, 1}, kNone, {
        {kCeCyborgGlow, {2.033f, 0.2734f, 0.01184f}, {0, 0}, {1, 1}, {0, 0}, {1, 1}, {0, 0}, 0, 0, {0.7f, 1, 0.3f, 1}, false}}, kCeCyborgBumps, {0.05f, 0.05f, 0.05f}, 0.8941f},
    // mtl_t7_camo_storm
    {"Storm", kObsidianColor, {1, 1, 1}, kNone, {
        {kStormGlow2, {2.643f, 15.23f, 50}, {0.03f, 0}, {0.75f, 0.75f}, {0, 0}, {1, 1}, {0.72f, 0.36f}, 0, 0.1f, {0, 0.973f, 0.25f, 6}, false},
        {kStormGlow, {1.26f, 0.9605f, 0.7125f}, {0, -0.1f}, {1, 1}, {0.1f, 0.28f}, {1, 1}, {1, 3}, 1, 0.01f, {0.1f, 0.35f, 0.29f, 0.11f}, false}}, kObsidianBumps, {0.05f, 0.05f, 0.05f}, 0.8824f},
    // mtl_t7_camo_loot_lucid_emissive
    {"Lucid", kNone, {0.02029f, 0.02029f, 0.02029f}, kNone, {
        {kStormGlow, {351.7f, 18.25f, 0}, {0.02f, 0}, {2, 2}, {0, 0}, {1, 1}, {0, 0}, 0, 0.02f, {1, 1, 0.228f, 0.5f}, false},
        {kObsidianGlow2, {124.7f, 48.84f, 0}, {-0.02f, -0.03f}, {1.3f, 1.3f}, {0, 0}, {1.2f, 1}, {0, 0}, 0.0005f, 0.01f, {1, 1, 0, 0}, false},
        {kLucidGlow, {0, 0, 0}, {-2.6f, 0}, {1, 1}, {0, 0}, {1, 1}, {0, 0}, 0, 0, {0, 1, 0, 0}, true}}, kLucidBumps, {0.05f, 0.05f, 0.05f}, 0.8235f},
    // mtl_t7_camo_loot_patricks_03
    {"St. Patrick", kPatricksColor, {0.3712f, 0.1739f, 0}, kPatricksShine, {
        {kStormGlow, {0, 19.33f, 1.968f}, {0.02f, 0}, {2, 2}, {0, 0}, {1, 1}, {0, 0}, 0, 0.02f, {1, 1, 0.228f, 0.5f}, false},
        {kObsidianGlow2, {0, 555.1f, 37.65f}, {-0.02f, -0.03f}, {1.3f, 1.3f}, {0, 0}, {1.2f, 1}, {0, 0}, 0.0005f, 0.03f, {1, 1, 0, 0}, false},
        {kPatricksGlow, {0, 0, 0}, {-2.6f, 0}, {1, 1}, {0, 0}, {1, 1}, {0, 0}, 0, 0, {0, 1, 0, 0}, true}}, kPatricksBumps, {0.7835f, 0.4707f, 0.06291f}, 0.9412f},
    // mtl_t7_camo_soviet_winter_blue_emissive
    {"Soviet winter", kWinterColor, {0.8308f, 0.8308f, 0.8308f}, kWinterGlowShine, {
        {kIce, {0.06192f, 2.906f, 6.207f}, {0, -0.008f}, {1, 1}, {0, 0}, {1, 1}, {0.36f, 1}, 0, 0.01f, {1, 1, 1, 1}, false},
        {kWinterGlowC2, {0, 0, 0}, {0.001f, -0.01f}, {0.8f, 0.8f}, {0, 0}, {1, 1}, {1, 1.2f}, 0, 0.01f, {0, 0, 0, 0}, true},
        {kStormGlow, {1.176f, 1.176f, 1.176f}, {0.1f, 0.01f}, {1, 4.3f}, {0, 0}, {1, 1}, {0, 0}, 0.3f, 0.01f, {1, 1, 0, 0}, false}}, kObsidianBumps, {0.03955f, 0.03955f, 0.03955f}, 0.5882f},
    // mtl_t7_camo_loot_artofwar_gem. Which image the lowest layer has is a guess.
    {"Gem", kArtBattleSchemeColor, {1, 1, 1}, kNone, {
        {kArtBattleGlowC2, {11.88f, 11.88f, 11.88f}, {0.02f, 0.06f}, {1, 1}, {0, 0}, {1, 1}, {0.36f, 0.72f}, 0, 0.02f, {1, 1, 0.1f, 0}, false},
        {kArtBattleGlowC2, {32, 32, 32}, {0.02f, -0.061f}, {1, 1}, {0, 0}, {1, 1}, {0, 0}, 0, 0.02f, {0, 1, 0, 0}, false},
        {kArtBattleEpicGlow, {0, 0, 0}, {0, 0}, {1, 1}, {0, 0}, {1, 1}, {0, 0}, 0, 0, {1, 1, 0, 0}, true}}, kNone, {0.05f, 0.05f, 0.05f}, 0.5f},
    // mtl_t7_camo_loot_artofwar_animation. Another shader: the parts that bend and hide the glow are left out.
    {"Monochrome", kArtSchemeColor, {1, 1, 1}, kNone, {
        {kArtBattleGlowMask, {10, 3.614f, 0}, {0, -0.05f}, {2.5f, 2.5f}, {0, 0}, {1, 1}, {0, 0}, 0, 0.06f, {0.01f, 1, 0.228f, 0.5f}, false}}, kNone, {0.05f, 0.05f, 0.05f}, 0.9412f},
    // mtl_t7_camo_loot_artofwar_goldink
    {"Halcyon", kArtGoldColor, {1, 1, 1}, kArtBattleGoldShine, {}, kNone, {1, 1, 1}, 0.9412f},
    // mtl_t7_camo_loot_nightmare. Another shader: the parts that bend and hide the glow are left out.
    {"Nightmare", kBloodyhellColor, {1, 1, 1}, kBloodyhellShine, {
        {kObsidianMask, {1.212f, 0.005f, 0}, {0, -0.15f}, {2, 1.3f}, {0, 0}, {1, 1}, {0, 0}, 0, 0.05f, {0.01f, 1, 0.228f, 0.5f}, false}}, kBloodyhellBumps, {0.3f, 0.3f, 0.3f}, 0.9412f},
    // mtl_t7_camo_loot_chameleon_emissive
    {"Swindler", kNone, {0.02315f, 0.02315f, 0.02315f}, kNone, {
        {kChameleonLegendMask, {30, 30, 30}, {0.06f, 0.04f}, {1.2f, 1.2f}, {0, 0}, {1, 2}, {0.07f, 0.3f}, 0.003f, 0.1f, {0, 1, 0, 1}, false}}, kNone, {0.05f, 0.05f, 0.05f}, 0.9412f},
    // mtl_t7_camo_loot_flecktarn_emissive
    {"Light", kFlecktarnLegendColor, {1, 1, 1}, kNone, {
        {kFlecktarnGlowColor, {1.063f, 0.06768f, 0.06768f}, {0, 0}, {1, 1}, {0, 0}, {1, 1}, {0, 0}, 0, 0, {0.8f, 1, 1, 1}, false}}, kNone, {0.05f, 0.05f, 0.05f}, 0.5882f},
    // mtl_t7_camo_loot_heatstroke_emissive
    {"Intensity", kHeatstrokeLegendColor, {1, 1, 1}, kNone, {
        {kHeatstrokeGlowColor, {8, 1.55f, 0}, {0, 0}, {1, 1}, {0, 0}, {1, 1}, {0, 0}, 0, 0, {0, 1, 1, 1}, false}}, kNone, {0.05f, 0.05f, 0.05f}, 0.7059f},
    // mtl_t7_camo_loot_scorch_emissive
    {"Firebrand", kScorchGlowColor, {1, 1, 1}, kScorchShine, {
        {kScorchGlowA, {3.343f, 3.256f, 0}, {0, 0}, {1, 1}, {0, 0}, {1, 1}, {0, 0}, 0, 0, {0.9f, 1, 1, 1}, false}}, kNone, {1, 1, 1}, 0.4118f},
    // mtl_t7_camo_loot_section9
    {"Haptic", kSection9Color, {1, 1, 1}, kSection9Shine, {
        {kSection9Glow, {8, 8, 8}, {0.4f, 0.3f}, {1.3f, 1.3f}, {0, 0}, {1, 1}, {45, 0}, 0, 1, {0.7f, 1, 0.3f, 1}, false}}, kSection9Bumps, {1, 1, 1}, 0.8941f},
    // mtl_t7_camo_loyalty_prestige
    {"Prestige", kNone, {0.2582f, 0.2582f, 0.2582f}, kLoyaltyShine, {
        {kLoyaltyPrestigeGlow, {4.952f, 2.987f, 1.704f}, {0, 0}, {1, 1}, {0, 0}, {1, 1}, {0, 0}, 0, 0, {0.9f, 1, 1, 1}, false}}, kLoyaltyBumps, {1, 1, 1}, 1},
    // mtl_t7_camo_nuketown
    {"Nuk3town", kNuketownColor, {1, 1, 1}, kNuketownShine, {
        {kNuketownGlow, {0.008f, 1.032f, 5.156f}, {0, 0}, {1, 1}, {0, 0}, {1, 1}, {0, 0}, 0, 0, {0.8f, 1, 1, 1}, false}}, kNuketownBumps, {1, 1, 1}, 1},
    // mtl_t7_camo_ice_epic
    {"Ice, mastery", kIceColor, {0.9473f, 0.9473f, 0.9473f}, kIceShine, {
        {kIce, {0.09968f, 1.039f, 1.712f}, {0.04f, 0}, {1, 1}, {0, 0}, {1, 1}, {10, 0.36f}, 0, 0.08f, {1, 1, 1, 1}, false}}, kIceBumps, {1, 1, 1}, 0.5941f},
    // mtl_wpn_t7_camo_war_torn_epic
    {"Wartorn, mastery", kWarTornColor, {0.5972f, 0.5708f, 0.5165f}, kNone, {
        {kWarTornEpicGlow, {15.9f, 2.438f, 0.198f}, {0, 0}, {1, 1}, {0, 0}, {1, 1}, {0, 0}, 0.01f, 0, {0.2f, 1, 0.2f, 0.5f}, false}}, kWarTornBumps, {0.05f, 0.05f, 0.05f}, 0.3f},
    // mtl_t7_camo_loot_nightmare_rotation. Another shader: the parts that bend and hide the glow are left out.
    {"Nightmare, turning", kBloodyhellColor, {1, 1, 1}, kBloodyhellShine, {
        {kObsidianMask, {1.212f, 0.005f, 0}, {0, -0.08f}, {1, 1.8f}, {0.16f, 0}, {1, 1}, {90, 0}, 0, 0.05f, {0.01f, 1, 0.228f, 0.5f}, false}}, kBloodyhellBumps, {0.3f, 0.3f, 0.3f}, 0.9412f},
    // mtl_t7_camo_diamond_inlay_test. It glitters in another way there, here as Diamond does.
    {"Green diamond", kDiamondInlayColor, {0.1535f, 0.8388f, 0.4781f}, kDiamondInlayShine, {
        {kDiamondInlayGlow, {100, 100, 100}, {0.02f, -0.7f}, {6, 6}, {0, 0}, {1, 1}, {0, 0}, 0.128f, 0, {0, 0.5f, 0.3f, 4}, true}}, kDiamondInlayBumps, {1, 1, 1}, 1}};
static_assert(kImageCount == kImages && sizeof(kImage) / sizeof(kImage[0]) == kImages && sizeof(kCamo) / sizeof(kCamo[0]) == kCamos, "the numbers in camo.h");

std::wstring g_folder;  // of the trainer
ID3D11ShaderResourceView* g_views[kImages];
ID3D11ShaderResourceView* g_bound[kSlots];  // those that the shader sees
int g_slot[kImages];                         // where in there each is, or -1
bool g_arranged[kCamos];                    // the camos that were asked for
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
    // Images can share a size, when they look the same there.
    static const std::unordered_multimap<uint64_t, Found*> wanted = [] {
        std::unordered_multimap<uint64_t, Found*> all;
        for (int n = 0; n < kImages; n++) for (UINT i = 0; i < kImage[n].sizes; i++) all.emplace(kImage[n].keys[i] & kKeyBits, &g_found[n][i]);
        return all;
    }();
    bool any = false;
    for (const Key& k : keys) {
        auto same = wanted.equal_range(k.key & kKeyBits);
        for (auto it = same.first; it != same.second; ++it) {
            if (it->second->pack >= 0) continue;
            *it->second = {int(g_packs.size()), head.data + k.at, k.size};
            any = true;
        }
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

bool Missing() {
    for (int n = 0; n < kImages; n++) if (!HasImage(n)) return true;
    return false;
}

void Look() {
    g_looked = true;
    for (const std::wstring& place : Places()) {
        const std::wstring zone = place + L"\\zone\\";
        // Most are in the first ones. What the game loads at its start, such as the camo of Shadows of Evil, is in the others.
        bool any = false;
        for (const wchar_t* packs : {L"base*.xpak", L"*initial.xpak", L"*.xpak"}) {
            if (any && !Missing()) break;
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
    const UINT block = image.format == DXGI_FORMAT_BC1_UNORM_SRGB || image.format == DXGI_FORMAT_BC4_UNORM ? 8 : 16;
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

Category CategoryOf(int camo) {
    // One letter for each of kCamo, in its order
    static const char kOf[] =
        "B"                    // Cherry Fizz
        "PPPPPPPPPPPPPPPPPPP"  // Ritual to Kino der Toten
        "BBSS"                 // Rage Quit, Underworld, CoD XP, CoD World League
        "MMM"                  // Gold, Diamond, Dark Matter
        "BBBB"                 // Transgression to Honeycomb
        "SSSS"                 // Weaponized 115 to Cyborg
        "BBBBBBBBBBBBB"        // Storm to Haptic
        "SS"                   // Prestige, Nuk3town
        "MM"                   // Ice, Wartorn
        "HH";                  // Nightmare turning, Green diamond
    static_assert(sizeof kOf == kCamos + 1, "a category for each camo");
    switch (kOf[camo]) {
        case 'M': return kMastery;
        case 'P': return kPackAPunch;
        case 'B': return kBlackMarket;
        case 'S': return kSpecial;
    }
    return kHidden;
}

namespace {
float Width(int image) { return image == kNone ? 0 : float(kImage[image].width); }
float Slot(int image) { return image == kNone || !g_views[image] ? -1 : float(g_slot[image]); }
bool Gray(int image) { return image != kNone && kImage[image].format == DXGI_FORMAT_BC4_UNORM; }  // red is all it has
}  // namespace

const float (*Rows())[4] {
    static float rows[kCamos * kRows][4];
    float (*r)[4] = rows;
    for (const Camo& c : kCamo) {
        auto row = [&](float x, float y, float z, float w) { (*r)[0] = x; (*r)[1] = y; (*r)[2] = z; (*r++)[3] = w; };
        row(c.colorTint[0], c.colorTint[1], c.colorTint[2], Slot(c.color));
        row(Slot(c.shine), Width(c.shine), Width(c.color), c.smooth);
        for (const Layer& l : c.layers) {
            row(l.tint[0], l.tint[1], l.tint[2], Slot(l.image));
            row(l.scroll[0], l.scroll[1], l.scale[0], l.scale[1]);
            row(l.offset[0], l.offset[1], l.zoom[0], l.zoom[1]);
            row(l.turn[0], l.turn[1], l.zoomSpeed, l.depth);
            row(l.flicker[0], l.flicker[1], l.flicker[2], l.flicker[3]);
            // The crystals have a seam at the top, so they are mirrored there.
            row(Width(l.image), l.still, l.image == kCrystal ? 1.0f : Gray(l.image) ? 2.0f : 0.0f, 0);
        }
        row(c.metal[0], c.metal[1], c.metal[2], Slot(c.bumps));
        row(Width(c.bumps), Gray(c.shine), 0, 0);
        r = rows + (&c - kCamo + 1) * kRows;
    }
    return rows;
}

bool Use(ID3D11Device* device, int camo) {
    if (!Has(camo)) return false;
    auto use = [&](int n) {
        if (g_views[n] || Make(device, n)) return true;
        Log("Camo: %s can't be used", kImage[n].name);
        g_bad[n] = true;
        return false;
    };
    const int bumps = kCamo[camo].bumps;
    if (bumps != kNone && HasImage(bumps)) use(bumps);
    return ForImages(camo, use);
}

bool Arrange(const bool (&used)[kCamos]) {
    if (!memcmp(used, g_arranged, sizeof(used))) return false;
    memcpy(g_arranged, used, sizeof(used));
    for (int& s : g_slot) s = -1;
    for (auto*& v : g_bound) v = nullptr;
    int count = 0;
    for (int c = 0; c < kCamos; c++) {
        if (!used[c]) continue;
        const Camo& camo = kCamo[c];
        for (int n : {camo.color, camo.shine, camo.bumps, camo.layers[0].image, camo.layers[1].image, camo.layers[2].image}) {
            if (n == kNone || !g_views[n] || g_slot[n] >= 0 || count == kSlots) continue;
            g_bound[count] = g_views[n];
            g_slot[n] = count++;
        }
    }
    return true;
}

ID3D11ShaderResourceView* const* Images() { return g_bound; }

void Reset() {
    for (auto*& v : g_views) { if (v) v->Release(); v = nullptr; }
    for (auto*& v : g_bound) v = nullptr;
    for (bool& a : g_arranged) a = false;
}

}  // namespace camo

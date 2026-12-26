#pragma once
#include <cstddef>
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

// Patches compiled SM4/SM5 shaders so that chosen colors in them follow the trainer's own constant buffer.
//
// For a group g the buffer holds two rows: [2g] = replace and [2g + 1] = multiply - 1.
// New color = color * multiply + brightness(color) * replace. An empty buffer changes nothing.
constexpr uint32_t kLookSlot = 13;  // the last constant buffer slot; no shader of the game was seen using it

// The game's light values that can be found by name. They are also the first group numbers.
enum Light { kSun, kSky, kAmbient, kLamps, kMoon, kLights };

// Bit mask of the Light values that this shader uses in a way that can be patched.
uint32_t FindLights(const void* code, size_t size);

// Returns a patched copy: the shader's lights follow their groups, and if outputGroup is not -1 the
// first output of a pixel shader follows that group. Empty when that can't be done safely.
std::vector<uint8_t> PatchShader(const void* code, size_t size, int outputGroup, int groups);

// What the game's developers called the shader's own settings, such as "Weapon". Can be empty.
std::string GameName(const void* code, size_t size);

// Whether the shader reads a texture that the game's developers gave this name.
bool HasTexture(const void* code, size_t size, const char* name);

// The textures that a shader reads, by slot, with the names of the game's developers.
std::vector<std::pair<uint32_t, std::string>> TextureNames(const void* code, size_t size);

// Which part of the sun this pixel shader draws, if any. The glow is also used for the flares of other lights.
enum class SunPart { kNone, kDisc, kGlow };
SunPart FindSun(const void* code, size_t size);

// Whether this compute shader paints the game's sky. Gives the slots of what it uses.
struct SkySlots { int viewport, atmosphere, bruneton, exposure, scattering, depth, mirrorAlpha, scene, mirrored; };
bool FindSkyPass(const void* code, size_t size, SkySlots& slots);

// What else a pixel shader draws into the sky. kLights: the sun with its glow, the moon and stars.
enum class SkyThing { kNone, kLights, kClouds };
SkyThing FindSkyThing(const void* code, size_t size);

// Whether this is one of the game's lighting shaders. Gives the slots of its camera constants and scene depth.
bool FindSceneView(const void* code, size_t size, int& constants, int& depth);

// The slot of the camera's constants in a shader, or -1.
int FindCamera(const void* code, size_t size);

// Where a vertex shader has the place of its model: the slot of the constants, or -1, and the offset in bytes.
int FindPlace(const void* code, size_t size, unsigned& offset);

// Whether a vertex shader moves its model with bones.
bool IsSkinned(const void* code, size_t size);

// The names of all buffers and textures that a shader reads, for the log.
std::string Bindings(const void* code, size_t size);

// The checksum that Direct3D expects in bytes 4 to 19 of a compiled shader.
void DxbcChecksum(const uint8_t* data, size_t size, uint32_t out[4]);

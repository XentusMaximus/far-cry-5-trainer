#pragma once
#include <d3d11.h>
#include <cstdint>

#include <string>

#include "dxbc.h"

// Keeps track of the game's shaders and swaps in copies whose colors follow the groups below.
namespace shaders {

struct Group {
    const char* name;   // in the menu
    const char* key;    // in the settings file
    bool enabled = false;
    float color[3] = {1, 1, 1};
    float strength = 1;    // 0 keeps the game's color, 1 uses only the chosen color
    float brightness = 1;
    int count = 0;         // shaders that use it
};
// The first kLights groups are light values inside the game's lighting shaders, found by name.
// The others are things in the world: whole shaders that were added to the group.
enum { kSunItself = kLights, kClouds, kFire, kSmoke, kLeaves, kGrass, kOther, kGroups };
extern Group groups[kGroups];

void Load(HMODULE self);  // reads the saved groups; call before the hooks are enabled
void Save();
std::string Write();                  // all groups and what was put into them, as text
void Read(const std::string& text);  // the same back. What was put into groups since then is taken out

// Called by the hooks.
void OnCreatePixel(ID3D11PixelShader* shader, const void* code, SIZE_T size);
void OnCreateCompute(ID3D11ComputeShader* shader, const void* code, SIZE_T size);
// Calls call(shader to use, constants). If constants is not null, the shader needs it in slot kLookSlot.
template <typename Shader, typename Call>
void OnSet(Shader* shader, bool plain, Call call);

// Called once per frame from Present. Makes the copies that are needed.
void Frame(ID3D11Device* device, ID3D11DeviceContext* context);
void SetSuspended(bool suspended);  // shows the game's own colors without forgetting anything
void Reset();  // drops every recolored copy

void ClearGroup(int group);

struct Stats {
    int seen, usable;  // pixel shaders used in the last frame
    int unknown;       // times the game set a pixel shader that was created before the trainer loaded
    int created;       // pixel shaders that the game created since then
};
Stats LastFrame();

// Paints one shader pink, to see what it draws. 0 stops that.
void SetPink(uint64_t hash);
uint64_t Pink();

// A name that the person gave to a shader. Saved in labels.txt beside the DLL.
std::string Label(uint64_t hash);
void SetLabel(uint64_t hash, const char* label);
std::string GameNameOf(uint64_t hash);
std::vector<std::pair<uint32_t, std::string>> TexturesOf(uint64_t hash);  // slot and name

void Assign(uint64_t hash, int group);  // -1 takes the shader out of its group
int GroupOf(uint64_t hash);             // -1 when it has none
bool Usable(uint64_t hash);             // false if this shader cannot be recolored

uint64_t HashOf(void* shader);  // 0 if the trainer has not seen it; also knows our recolored copies

void SetWindow(HWND hwnd);
HWND Window();

int Dump();  // writes the shaders used recently to the "shaders" folder beside the DLL; -1 on failure

// ---- implementation of the template
ID3D11DeviceChild* BeginSet(ID3D11DeviceChild* shader, bool plain, ID3D11Buffer** constants);
void EndSet();
template <typename Shader, typename Call>
void OnSet(Shader* shader, bool plain, Call call) {
    ID3D11Buffer* constants = nullptr;
    auto* use = static_cast<Shader*>(BeginSet(shader, plain, &constants));  // the lock keeps both alive during the call
    call(use, constants);
    EndSet();
}

}  // namespace shaders

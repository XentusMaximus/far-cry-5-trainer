#pragma once
#include <d3d11.h>

#include <cstdint>
#include <string>
#include <vector>

// Shows pictures of the person in place of the game's textures. A texture is known by a checksum of one of its small
// mips, so it is found again in every start, and at whatever size the game has loaded it.
namespace textures {

constexpr UINT kMostViews = 128;  // D3D11's slots of one shader

void Load(HMODULE self);  // finds the folders and starts the thread that reads the pictures
void SetSuspended(bool suspended);

// Called by the hooks.
void OnView(ID3D11ShaderResourceView* view);  // the game has made one
// Calls call(views to use).
template <typename Call>
void OnBind(UINT count, ID3D11ShaderResourceView* const* views, Call call);

void Frame(ID3D11Device* device, ID3D11DeviceContext* context);  // once per Present
void Reset();

// ---- choosing them

struct Found {
    uint64_t hash;
    ID3D11ShaderResourceView* small;  // a preview, without transparency
    UINT width, height;
    bool color;                       // or data such as bumps and gloss
    std::string name;                 // what the game's shader calls it
};
struct Clicked { ID3D11ShaderResourceView* view; std::string name; };
void Picked(std::vector<Clicked> views);  // what the clicked surface is made of. Takes over the references
bool Looking();                                             // Picked was called, but Frame has not seen it yet
const std::vector<Found>& Picks();

struct Rule {
    uint64_t hash;
    UINT width, height;
    std::string file;  // UTF-8, in the folder
    bool found, seen;  // the picture could be read, and the game has used the texture since the start
};
std::vector<Rule> Rules();
std::vector<std::string> Images();                                 // the pictures in the folder
std::string ImageOf(uint64_t hash);                                // empty without one
void SetImage(uint64_t hash, UINT width, UINT height, const std::string& file);  // empty takes it away. Saved at once
void SaveOriginal(uint64_t hash);  // of a pick, as PNG in the folder "originals"
std::string Told();                // what became of that
bool On();
void SetOn(bool on);
void OpenFolder();

// ---- implementation of the template
bool BeginBind(UINT count, ID3D11ShaderResourceView* const* views, ID3D11ShaderResourceView** use);
void EndBind();
template <typename Call>
void OnBind(UINT count, ID3D11ShaderResourceView* const* views, Call call) {
    ID3D11ShaderResourceView* use[kMostViews];
    if (!BeginBind(count, views, use)) return call(views);
    call(use);  // the lock keeps ours alive during the call
    EndBind();
}

}  // namespace textures

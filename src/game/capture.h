#pragma once
#include <d3d11.h>
#include <cstdint>
#include <string>
#include <vector>

// Finds out which draws changed one pixel, by copying that pixel before and after every draw.
namespace capture {

struct Hit {
    uint64_t hash;
    bool compute;
    bool wholeScreen;    // a screen-sized pass without a depth test, such as tone mapping
    bool blended;
    int draws;           // how many draws of this shader changed the pixel
};

void Load(HMODULE self);
void Start(float u, float v);          // position on the screen, from 0 to 1
void StartTextures(float u, float v);  // the same, but the result is the textures of that surface, for textures::Picked
bool Busy();
bool Done();                           // a result is there
const std::vector<Hit>& Hits();
int Saved();                           // number of the folder that the last result went to, or -1
void SetNote(const char* note);        // what the person clicked, saved in that folder

void Frame(ID3D11Device* device, ID3D11DeviceContext* context);  // once per Present

// Called around the game's draws while Recording() is true.
bool Recording();
struct Probe { int record = -1; };
Probe BeforeDraw(ID3D11DeviceContext* context, int vertices);
void AfterDraw(ID3D11DeviceContext* context, const Probe& probe);
Probe BeforeDispatch(ID3D11DeviceContext* context);

}  // namespace capture

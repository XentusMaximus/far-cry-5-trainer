#pragma once
#include <d3d11.h>

#include "bound.h"

#include <string>
#include <vector>

#include "rigger.h"

// Draws a model of the person in place of the player's body. The game's own is hidden, and ours is drawn into the same
// passes of the game: the one that prepares the lighting, and the ones for shadows. So it is lit like everything else.
namespace avatar {

struct Settings {
    bool on = false;
    std::string file;      // UTF-8, in the folder "models" beside the DLL
    float size = 1;
    float height = 0;      // meters up
    bool arms = true;      // also in first person, in place of the game's arms
    bool hands = true;     // the hands reach to the game's, so that they hold the weapon
    bool curl = true;      // bend the fingers when the game's are not known
    float brightness = 1;
};
extern Settings settings;

void Load(HMODULE self);
void Save();
void SetSuspended(bool suspended);

// Called by the hooks.
void OnCreateVertex(ID3D11VertexShader* shader, const void* code, SIZE_T size);
bool Active();
int SlotOf(void* vertexShader);  // of the constants with the camera, or -1
void AfterDraw(ID3D11DeviceContext* context, bound::Draw& draw);  // of the game. Draws ours when it is time, the calls are not the game's
void OnClear(ID3D11DepthStencilView* depth);

void Frame(ID3D11Device* device, ID3D11DeviceContext* context);  // once per Present
void Reset();

std::vector<std::string> Files();  // the models in the folder
// The bones of a model that has none are found from its shape, and the person can move them.
bool HasMarks(rigger::Marks& marks, rigger::Outline& outline);  // false: the model has bones of its own
void SetMarks(const rigger::Marks& marks);  // reads the model again
std::string Told();                // about the chosen one: its size, or what is wrong
void OpenFolder();

// A picture of the model alone for the menu. Ask for it in every frame in which it is shown, also while the model is
// off in the game.
struct Pose { enum { kWalking, kResting, kGame }; };
struct Wish {
    UINT width = 0, height = 0;
    int pose = Pose::kWalking;
    float yaw = 0, pitch = 0;       // where it is seen from, in radians. 0 is the front
    float zoom = 1, x = 0, z = 0;   // and what is in the middle, in meters
};
void WantPreview(const Wish& wish);
ID3D11ShaderResourceView* Preview();  // null until it has been drawn
bool GamePose();                      // whether the player can be seen in the game now, so that it can be shown like that

}  // namespace avatar

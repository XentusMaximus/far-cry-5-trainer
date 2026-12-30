#pragma once
#include <d3d11.h>

#include <string>
#include <vector>

// Shows a panorama of the person in place of the game's sky. The game paints the sky in one compute shader, wherever
// nothing solid is. Right after it, a shader of ours runs on the same picture and paints ours there.
namespace sky {

struct Settings {
    bool on = false;
    std::string file;        // UTF-8, in the folder "sky" beside the DLL
    float turn = 0;          // degrees, to the right
    float tilt = 0;          // degrees, the north side goes up and the south side down
    bool rotates = false;    // turns or tilts on by itself
    int way = 0;             // 0 right, 1 left, 2 up, 3 down
    float speed = 2;         // degrees per second
    float brightness = 1;
    bool daylight = true;    // as bright as the game's sky is at that time
    bool sun = false, clouds = false;  // whether the game's own ones stay
};
extern Settings settings;

void Load(HMODULE self);
void Save();
void SetSuspended(bool suspended);

// Called by the hooks.
void OnCreateCompute(ID3D11ComputeShader* shader, const void* code, SIZE_T size);  // after shaders::OnCreateCompute
void OnCreatePixel(ID3D11PixelShader* shader, const void* code, SIZE_T size);      // after shaders::OnCreatePixel
bool Active();
int ThingOf(void* pixelShader);  // 0: no part of the sky
bool Hides(int thing);            // whether the next draw is a part of the game's sky that is not wanted

// If the last dispatch painted the sky, this sets our shader until it is destroyed, for the same dispatch again.
class Repaint {
public:
    explicit Repaint(ID3D11DeviceContext* context);
    ~Repaint();
    explicit operator bool() const { return m_ours != nullptr; }
private:
    ID3D11DeviceContext* m_context;
    ID3D11ComputeShader *m_shader = nullptr, *m_ours = nullptr;
    ID3D11ShaderResourceView* m_view = nullptr;
    ID3D11SamplerState* m_sampler = nullptr;
    ID3D11Buffer* m_constants = nullptr;
};

void Frame(ID3D11Device* device, ID3D11DeviceContext* context);  // once per Present
void Reset();

std::vector<std::string> Images();  // the pictures in the folder
std::string Told();                 // about the chosen one: its size, or what is wrong
void OpenFolder();

}  // namespace sky

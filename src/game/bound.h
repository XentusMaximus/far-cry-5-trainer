#pragma once
#include <d3d11.h>

#include <atomic>

// Which shaders are set in each context, noted when they are set. Asking DirectX on every draw costs more, because
// the game draws thousands of times per frame, on several threads.
namespace bound {

extern std::atomic<bool> wanted;  // false: always ask DirectX

struct Context {
    std::atomic<void*> key{nullptr};
    // Only touched by the thread that uses the context.
    ID3D11VertexShader* vs;
    ID3D11PixelShader* ps;
    bool knowsVs, knowsPs;  // false until the first one is set
    // What is known about these shaders, looked up at the first draw with them. Below 0: not yet
    signed char skinned, kind, thing;
    int slot;
    // Tests of the targets that failed. They stay so until other targets are set.
    LONG wrongSize;   // these are not the targets of the lighting for a picture of this size
    void* notScreen;  // the target is not this buffer
    unsigned draws;
};

void SetVertex(ID3D11DeviceContext* context, ID3D11VertexShader* shader);
void SetPixel(ID3D11DeviceContext* context, ID3D11PixelShader* shader);
void SetTargets(ID3D11DeviceContext* context);
void Distrust();  // the hooks are not there, so always ask
void Forget(ID3D11DeviceContext* context);  // lists of draws and ClearState change what is set

// The shaders of the next draw. No reference is held: the context has one.
class Draw {
public:
    explicit Draw(ID3D11DeviceContext* context);
    Draw(const Draw&) = delete;
    ID3D11VertexShader* Vertex() const { return m_at->vs; }
    ID3D11PixelShader* Pixel() const { return m_at->ps; }
    bool Skinned();
    int Kind();   // the material, see visuals::KindOf
    int Slot();   // of the camera, see avatar::SlotOf
    int Thing();  // a part of the sky, see sky::ThingOf
    LONG& WrongSize() { return m_at->wrongSize; }
    void*& NotScreen() { return m_at->notScreen; }
private:
    Context* m_at;
    Context m_asked;  // when nothing is noted
};

}  // namespace bound

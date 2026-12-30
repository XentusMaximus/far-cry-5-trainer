#pragma once
#include <d3d11.h>

// Measures what the trainer costs, while that is wanted. Nothing is measured otherwise.
namespace perf {

extern volatile LONG measuring;
void Measure(bool on);

struct Numbers {
    bool ready;      // false until the first second is over
    float frame;     // milliseconds from one Present to the next
    float draws;     // of the processor: our work at the game's draws, all threads together
    float present;   // of the processor: our work once per frame
    float graphics;  // of the graphics card: the whole frame, or -1 when not known
    float visuals;   // of that: chams, ESP and tracers. Not the models that are drawn again
    int count;       // draws of the game in a frame
    int again;       // model parts drawn again
    int kept;        // things kept behind walls
};
Numbers Last();

// The work of a part of the code, until the end of the block.
enum Part { kDraws, kPresent, kParts };
class Scope {
public:
    explicit Scope(Part part) : m_part(part) { if (measuring) Start(); }
    ~Scope() { if (m_start) Stop(); }
    Scope(const Scope&) = delete;
private:
    void Start();
    void Stop();
    Part m_part;
    LONGLONG m_start = 0;
};
void Kept(int things);

// Marks for the graphics card, around our drawing.
void BeginVisuals(ID3D11DeviceContext* context);
void EndVisuals(ID3D11DeviceContext* context);

void Frame(ID3D11Device* device, ID3D11DeviceContext* context, int again, bool saving);  // once per Present
void Reset();

}  // namespace perf

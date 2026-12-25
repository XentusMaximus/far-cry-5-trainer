#pragma once
#include <d3d11.h>

// Camos of Black Ops 3: Cherry Fizz and those of the Pack-a-Punch machine. How they are put together is known here,
// but their images are read from an installed copy of the game. Nothing of them is in this project.
namespace camo {

constexpr int kCamos = 20, kImages = 20;
constexpr int kRows = 20;  // of four numbers for each camo in the shader, see Rows

void Load(HMODULE self);  // remembers the trainer's folder, where blackops3.txt can name the folder of the game

// Which of them can be used: those whose images were all found. Looks for the game the first time.
bool Has(int camo);
bool Available();  // any
const char* Name(int camo);

const float (*Rows())[4];  // kCamos * kRows of them, for the shader

// Reads the images of a camo if they are not there yet. False when they turn out to be damaged, and then Has is false too.
bool Use(ID3D11Device* device, int camo);
ID3D11ShaderResourceView* const* Images();  // kImages of them, null where nothing has used it
void Reset();

}  // namespace camo

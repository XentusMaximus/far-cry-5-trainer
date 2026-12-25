#pragma once
#include <d3d11.h>

// The images of the "Cherry Fizz" camo, read from an installed copy of Black Ops 3. Nothing of them is in this project.
namespace camo {

constexpr int kImages = 3;

void Load(HMODULE self);  // remembers the trainer's folder, where blackops3.txt can name the folder of the game

bool Available();  // whether the game is there and has the images. Looks for it the first time

// The images, or null when there are none. When they turn out to be damaged, they are no longer available.
ID3D11ShaderResourceView* const* Images(ID3D11Device* device);
void Reset();

}  // namespace camo

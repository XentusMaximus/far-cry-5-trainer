#pragma once
#include <d3d11.h>

// Camos of Black Ops 3 that glow, move or shine, among them those of the Pack-a-Punch machine. How they are put together is known here,
// but their images are read from an installed copy of the game. Nothing of them is in this project.
namespace camo {

constexpr int kCamos = 54, kImages = 105;
// Images that can be shown at once: 6 for each of the 8 groups. The test window under Wine has room for fewer.
#ifdef FEW_IMAGES
constexpr int kSlots = 20;
#else
constexpr int kSlots = 48;
#endif
constexpr int kRows = 22;  // of four numbers for each camo in the shader, see Rows

void Load(HMODULE self);  // remembers the trainer's folder, where blackops3.txt can name the folder of the game

// Which of them can be used: those whose images were all found. Looks for the game the first time.
bool Has(int camo);
bool Available();  // any
const char* Name(int camo);

// For the menu: by where a camo comes from in the game.
enum Category { kMastery, kPackAPunch, kBlackMarket, kSpecial, kHidden, kCategories };
Category CategoryOf(int camo);

// Reads the images of a camo if they are not there yet. False when they turn out to be damaged, and then Has is false too.
bool Use(ID3D11Device* device, int camo);

// Puts the images of the used camos where the shader finds them. True when that is something else than before, and then
// Rows is, too.
bool Arrange(const bool (&used)[kCamos]);
const float (*Rows())[4];                  // kCamos * kRows of them, for the shader
ID3D11ShaderResourceView* const* Images();  // kSlots of them, null where there is nothing
void Reset();

}  // namespace camo

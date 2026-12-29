#pragma once
#include <windows.h>

namespace entities {

void SetMapFile(HMODULE self);   // where the map from before is kept, beside the DLL
void SetMapRevealed(bool on);
bool MapWorks();

}  // namespace entities

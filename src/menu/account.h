#pragma once
#include <d3d11.h>

// The player's name and picture in Ubisoft Connect, asked from the library that the game has loaded for it.
namespace account {

void Frame(ID3D11Device* device, ID3D11DeviceContext* context);  // once per Present while something shows them
void Reset();                                                     // another device
const char* Name();                                               // UTF-8, empty while it is not known
ID3D11ShaderResourceView* Picture();                              // null without one

}  // namespace account

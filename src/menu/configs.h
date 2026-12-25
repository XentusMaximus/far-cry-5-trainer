#pragma once
#include <windows.h>

#include <string>
#include <vector>

// Named sets of colors, one file each in the configs folder beside the DLL. Names are UTF-8.
namespace configs {

void Load(HMODULE self);                    // only finds the folder
std::string Clean(const std::string& name);  // without what a file name can't have. Empty when nothing is left
std::vector<std::string> List();

bool Save(const std::string& name);  // the colors as they are now
// Takes over the recolors of the world, the colors of everything else, or both. False when it is not such a file.
bool Open(const std::string& name, bool world, bool rest);
bool Delete(const std::string& name);

bool CanUndo();
void Undo();  // back to the colors from before the last Open

void OpenFolder();  // in the Explorer

}  // namespace configs

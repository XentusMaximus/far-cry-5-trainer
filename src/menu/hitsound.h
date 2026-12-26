#pragma once
#include <windows.h>

#include <string>
#include <vector>

// Plays a sound when the player hits an enemy: one of ours, or a file from the folder "sounds" beside the DLL.
namespace hitsound {

struct Settings {
    bool on = false;
    bool others = false;       // also for neutral people, friends, animals and vehicles
    float volume = 0.5f;
    std::string sound;         // a name from Sounds()
};
extern Settings settings;

void Load(HMODULE self);
void Save();
void SetSuspended(bool suspended);
bool Wanted();
void Poll();     // once per frame
void Preview();  // plays it now

std::vector<std::string> Sounds();  // ours first, then the files
bool IsFile(const std::string& sound);
std::string Problem();              // why the chosen one can't be heard, or empty
void OpenFolder();

}  // namespace hitsound

#pragma once

#include <cstdint>
#include <string>
#include <vector>

// Puts anything of the game's list (game/objects.h) into the world, and takes it away again.
namespace entities {

struct SpawnPlace { float most = 30, height = 0, turn = 0; };  // no further than that, above the ground, and degrees away from facing the player
void SetPlace(const SpawnPlace& place);
void SetNextSpawn(uint64_t kind, const char* name, bool drops);  // for the hotkey too. drops: starts a little above the ground
void SpawnNext();                                                 // where the player looks
enum Take { kTakeLast, kTakeLooked, kTakeAll };
void TakeSpawned(Take which);
std::vector<std::string> SpawnedNames();  // the last one at the end
const char* SpawnNote();                  // what came of it

}  // namespace entities

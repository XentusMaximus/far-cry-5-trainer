#pragma once
#include <cstdint>
#include <string>
#include <vector>

// What the game can spawn: its own list of archetypes, read from its archives.
namespace objects {

enum Kind { kAll, kVehicles, kPeople, kAnimals, kWeapons, kItems, kProps, kNature, kLights, kKinds };
extern const char* const kKindNames[kKinds];

struct Object {
    uint64_t id;
    Kind kind;
    std::string name, path;  // to read, and the game's own
    std::string find;        // both in lower case, for the search
};

enum State { kNotRead, kReading, kReady, kFailed };
State Load();                      // begins to read when that has not been done, in the background
const std::vector<Object>& List();  // sorted by name. Only when the state is kReady

// For the test.
bool Parse(const std::vector<uint8_t>& file, std::vector<Object>& out);
std::string NameOf(const std::string& path);
Kind KindOf(const std::string& type, const std::string& path);  // kAll: not for the list

}  // namespace objects

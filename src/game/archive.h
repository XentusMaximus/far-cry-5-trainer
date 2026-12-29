#pragma once
#include <cstdint>
#include <string>
#include <vector>

// Reads single files out of the game's archives, the .fat and .dat files. Nothing is ever written to them.
namespace archive {

uint64_t NameHash(const char* path);  // of a file's path in the game
std::wstring Folder();                // data_final\pc\ of the running game
// The first of the archives that has the file is taken. They are named without ".fat".
bool Read(const std::wstring& folder, const std::vector<std::wstring>& archives, const char* path, std::vector<uint8_t>& out);
bool Unpack(const uint8_t* from, size_t size, uint8_t* to, size_t room);  // one LZ4 block that fills the room exactly

}  // namespace archive

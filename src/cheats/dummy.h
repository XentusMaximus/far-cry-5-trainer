#pragma once

#include <cstdint>

// Somebody to shoot at: a copy of the last enemy nearby. They stand still, take damage and don't die.
namespace entities {

enum DummyState { kNoDummy, kDummyComes, kDummyStands, kDummyAway, kNobodyToCopy, kDummyFailed };
void SpawnDummy(float distance);  // straight ahead, on the ground there. Takes the place of the one before
void RemoveDummy();
struct Dummy {
    int state = kNoDummy, hits = 0;
    float last = 0, sum = 0;  // damage of the last hit and of all, before armor
};
Dummy CurrentDummy();
void SetDummyKind(uint64_t kind);  // whom to copy when nobody is around, kept in cheats.ini. 0: not known yet
uint64_t DummyKind();

}  // namespace entities

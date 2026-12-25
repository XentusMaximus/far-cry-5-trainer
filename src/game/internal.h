#pragma once
#include "memory.h"
#include "vector.h"

#include <unordered_map>

// What the parts in game\ share with each other and with cheats\. Everybody else uses entities.h.
namespace entities {

// ---------------------------------------------------------------- entities.cpp

extern volatile LONG g_wanted;
extern volatile LONG g_state;
extern SRWLOCK g_lock;

struct Entry { Person person; ULONGLONG time; float velocity[3], from[3]; double moved; };  // from, moved: where they were when the velocity was last worked out, and when that was, in seconds

extern std::unordered_map<uint64_t, Entry> g_people;
extern volatile LONG g_armsShown;
extern Object* g_player;  // the handle, guarded by g_lock
extern float g_playerPosition[3];  // guarded by g_lock too

Object* Component(Object* entity, Object* wanted);
double Seconds();
bool IsPlayersHandle(Object* handle);

// ---------------------------------------------------------------- names.cpp

void InstallNames();
void ReadWeapon(Object* self, Person& p);

// ---------------------------------------------------------------- hidden.cpp

void HookHiddenTest();
void KeepAwake(Object* entity, Object* graphic);  // called after the update of a person or animal

}  // namespace entities

#pragma once
#include <windows.h>

// Writes to FarCry5Trainer.log beside the DLL.
void LogInit(HMODULE self);
void Log(const char* fmt, ...);

// Notes where memory errors in the game happen. A game can recover from some of them,
// so only the last ones before a crash matter.
void LogCrashes();

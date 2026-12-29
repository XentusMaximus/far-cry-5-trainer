#pragma once
#include <windows.h>

// Writes to FarCry5Trainer.log beside the DLL.
void LogInit(HMODULE self);
void Log(const char* fmt, ...);

// Notes where memory errors in the game happen. A game can recover from some of them,
// so only the last ones before a crash matter.
void LogCrashes();

// Notes what the threads with the trainer on their stack were doing when the game has drawn nothing for 8 seconds.
void LogDrawn();       // for each picture
void LogWhenStuck();   // now and then, on a thread of our own

#pragma once

// The time of day in the game.
namespace entities {

enum ClockMode { kClockOff, kClockHold, kClockFast, kClockReal };
void SetClock(int mode, float hour, float speed);  // hour: 0 to 24, for kClockHold. speed: how many times as fast, for kClockFast
void JumpClock(float hour);  // once, and it runs on from there
bool ClockWorks();
float GameHour();  // 0 to 24, or below 0 when it is not known

}  // namespace entities

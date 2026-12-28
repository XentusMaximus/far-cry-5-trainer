// The time of day. The game keeps it as seconds since midnight and adds to it in every frame.
#include "internal.h"
#include "clock.h"

#include <atomic>
#include <cmath>

namespace entities {

volatile LONG g_clockMode, g_clockWorks = 1;

namespace {

constexpr float kDay = 86400;
using SetTimeFn = void (*)(Object* look, bool atOnce, float seconds);
SetTimeFn g_setTime;
std::atomic<float> g_hour{12}, g_clockSpeed{1}, g_gameHour{-1}, g_jumpTo{-1};
// The game's own speed, and what was written instead of it. Only used in the update of the player.
float g_ownSpeed, g_writtenSpeed;
bool g_speedIsOurs;

float WantedSeconds(int mode) {
    if (mode == kClockHold) return g_hour * 3600;
    SYSTEMTIME t;
    GetLocalTime(&t);
    return float(t.wHour * 3600 + t.wMinute * 60 + t.wSecond) + float(t.wMilliseconds) / 1000;
}

void RunAt(float& speed, float times) {
    if (!g_speedIsOurs || speed != g_writtenSpeed) g_ownSpeed = speed;  // the game has chosen another one
    speed = g_writtenSpeed = g_ownSpeed * times;
    g_speedIsOurs = true;
}

}  // namespace

void FollowClock() {
    const int mode = g_clockMode;
    if (!g_clockWorks) return;
    static bool checked;
    if (!checked) {
        checked = true;
        if (!Resolve(kSetTime, g_setTime)) {
            InterlockedExchange(&g_clockWorks, 0);
            Log("Clock: the game's function for the time was not found, so the time stays as it is");
            return;
        }
    }
    bool known = true;
    auto follow = [&] {
        Object* holder = At<Object*>(g_game.base, kWorldLook);
        Object* look = holder ? At<Object*>(holder, 0x10) : nullptr;
        if (!look) return;
        float& now = *reinterpret_cast<float*>(look + (At<uint8_t>(look, kOtherTime) ? kTime + 8 : kTime));
        float& speed = *reinterpret_cast<float*>(look + kTimeSpeed);
        if (!(now >= 0 && now <= kDay && speed >= 0 && speed <= 1e6f)) { known = false; return; }
        static volatile LONG logged;
        if (!InterlockedExchange(&logged, 1)) Log("Clock: it is %02d:%02d in the game, which runs %.1f times as fast as real time", int(now / 3600), int(now / 60) % 60, speed);
        if (mode == kClockFast) RunAt(speed, g_clockSpeed);
        else if (g_speedIsOurs) {
            if (speed == g_writtenSpeed) speed = g_ownSpeed;
            g_speedIsOurs = false;
        }
        const float jump = g_jumpTo.exchange(-1);
        if (jump >= 0 && mode != kClockHold && mode != kClockReal) {
            const float to = std::fmin(jump * 3600, kDay - 1);
            g_setTime(look, true, to);
            now = to;
        }
        if (mode == kClockHold || mode == kClockReal) {
            // Not the very last second, as the game would count a new day in each frame.
            const float wanted = std::fmin(std::fmax(WantedSeconds(mode), 0.0f), kDay - 1);
            float off = std::fabs(wanted - now);
            off = std::fmin(off, kDay - off);
            if (off > 60) g_setTime(look, true, wanted);  // also moves the clouds and the mix of colors along
            now = wanted;
        }
        g_gameHour = now / 3600;
    };
    if (Guarded(follow) && known) return;
    InterlockedExchange(&g_clockWorks, 0);
    Log("Clock: the time is not where it was expected, so it stays as it is");
}

void SetClock(int mode, float hour, float speed) {
    g_hour = hour;
    g_clockSpeed = speed;
    InterlockedExchange(&g_clockMode, mode);
}
void JumpClock(float hour) { g_jumpTo = hour; }
bool ClockWorks() { return g_clockWorks != 0; }
float GameHour() { return g_gameHour; }

}  // namespace entities

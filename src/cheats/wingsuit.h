#pragma once

namespace entities {

struct Wings {
    bool on = false;
    float cruise = 20, most = 60;   // meters per second: never slower than the first, never faster than the second
    float sink = 0;                 // meters per second that it goes down by itself
    float dive = 1;                 // how much looking down makes faster and looking up slower
    float steep = 60;               // degrees that it can point up or down
    float turn = 1;                 // how many times as fast it turns
    bool climbs = true;             // whether it can point up at all
};
void SetWings(const Wings& wings);
bool WingsWork();
float WingSpeed();                  // now, in meters per second, or below 0 when it is not open

}  // namespace entities

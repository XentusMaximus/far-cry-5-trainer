#pragma once

namespace entities {

// Turns the player's drawn body in third person, with everything attached to it. Only the picture is turned:
// the player still looks, walks and shoots as before. Yaw goes around, tilt forward. Angles are in degrees.
// Pitch bends the back, neck and head, as if the player looked up (above 0) or down. It never goes further than
// kMostPitch, and spin moves it up and down by its width.
enum SpinMode { kNoSpin, kSpinAround, kSpinJitter, kSpinRandom, kSpinBackwards, kSpinStatic };  // static: only the angle
struct Turning {
    int mode = kNoSpin;    // backwards is only for yaw
    float angle = 0;       // added to what the mode does
    float speed = 1.5f;    // spin: turns in a second, below 0 the other way
    float width = 60;      // jitter: between its two sides
    bool On() const { return mode != kNoSpin; }
};
struct Spin {
    static constexpr float kMostPitch = 89;
    Turning yaw, pitch, tilt;
    bool middle = false;  // tilt around the middle of the body and not the feet
    bool On() const { return yaw.On() || pitch.On() || tilt.On(); }
};
void SetSpin(const Spin& spin);
bool SpinWorks();

}  // namespace entities

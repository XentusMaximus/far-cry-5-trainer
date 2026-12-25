#pragma once

namespace entities {

// Where the gun in the player's hands was, for the last few frames, so that a pattern can hold on to it.
// The picture is some frames behind the game, so each row also says which camera it belongs to.
struct Grip {
    static constexpr int kFrames = 8, kRows = 5;
    // The newest frame first. Rows: the camera's place and 1 (0 when there is no such frame), its direction, and
    // three rows that turn a point in front of the camera (right, up, ahead) into one on the gun.
    float rows[kFrames][kRows][4];
};

void SetGrip(bool wanted);
bool CurrentGrip(Grip& out);  // false when the gun is not known, for example with empty hands

}  // namespace entities

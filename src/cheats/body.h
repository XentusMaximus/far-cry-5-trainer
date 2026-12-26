#pragma once
#include <cstdint>

#include "game/model.h"

namespace entities {

struct Turn { float x, y, z, w; };  // a quaternion

// The player's own body in one frame, for putting another model in its place. Its bones are numbered as in model::Bone,
// and are in the space of the body: right, ahead, up in meters, from the ground between the feet.
struct Body {
    uint64_t id = 0;               // another one for each frame, larger for later ones
    Vector eye;                    // of the camera, to know which picture this belongs to
    float place[4][4];             // rows: the body's right, ahead, up and its place. Turned by the spinbot, if it is on
    struct Bone { bool known; Turn turn; Vector at; } bones[model::kBones];
    // In first person only the arms count, and the rest of the body may be anywhere. They are drawn with the view of the
    // hands: this is 1 / tan of half of how wide it is, and 0 for the view of the world.
    bool arms = false;
    float handsView = 0;
    // The same bones with the arms and legs in their usual place, which the game's artists began with.
    struct Rest { bool known = false; Bone bones[model::kBones]; } rest;
};
constexpr int kKeptBodies = 6;

// follow: keep reading the player's body. hide: don't let the game draw its own. arms: also in first person.
void SetBody(bool follow, bool hide, bool arms);
int CurrentBodies(Body (&out)[kKeptBodies]);  // the newest first. 0: there is none
uint64_t NewestBody();                        // its id, or 0. Quick
bool BodyWorks();

}  // namespace entities

#pragma once

namespace entities {

// Aim assistance: turns the player's view to a target, or only the bullets that the player fires.
enum AimMode { kNoAim, kSnapAim, kSilentAim };
enum AimPart { kAimHead, kAimNeck, kAimChest, kAimNearest };
struct Aim {
    int mode = kNoAim, part = kAimHead;
    bool magic = false;    // bullets start right in front of the target, behind any cover
    bool visible = true;   // leave out who is behind something. Not used with magic
    bool wall = false;     // counts who is behind something as clear when a bullet gets through it
    float left = 0.2f;     // and still has this part of its damage
    // Who may be a target. People who are neutral or not known never are, animals count whatever they think of the player.
    bool enemies = true, friendlies = false, animals = false;
    float degrees = 10;    // how far from the middle of the view a target may be
    float distance = 200;  // meters
    float smooth = 0;      // seconds that turning the view takes, about
    bool shoot = false;    // fires by itself as soon as there is a target that can be hit
    bool On() const { return mode != kNoAim || magic; }
};
void SetAim(const Aim& aim);
void HoldAim(bool held);  // whether the view may be turned now
void AllowShooting(bool allowed);  // whether the player is in the game, and not in the menu or another window
bool AimWorks();
bool WallsWork();
bool HasTarget();

}  // namespace entities

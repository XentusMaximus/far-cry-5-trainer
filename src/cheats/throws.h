#pragma once
#include "tracers.h"

namespace entities {

// The way that a dynamite stick, a grenade or a knife will take, worked out while the player aims it.
struct ThrowPath {
    std::vector<float> points;  // three for each
    bool lands;                 // it ends at something, not just because it is far away
    bool somebody;              // that is a person or an animal
    float normal[3];            // of the ground or the wall there
};
void SetThrows(bool predict, bool mine, bool others, float keep);  // keep: seconds after its end that a throw is remembered
bool PredictThrow(ThrowPath& out);  // false when nothing is aimed
void Throws(std::vector<Shot>& out);
bool ThrowsWork();

}  // namespace entities

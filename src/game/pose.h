#pragma once
#include <vector>

#include "cheats/body.h"
#include "model.h"

// Moves the bones of somebody's model like the ones of the player's body in the game.
namespace pose {

struct Fit {
    float size = 1;    // times the size of the game's body
    float height = 0;  // meters up
    bool hands = true; // the hands reach to where the game's are, so that they hold the weapon
    bool curl = true;  // bend the fingers when the game's are not known
};

// Where each node is, in the space of the body.
void Move(const model::Model& model, const entities::Body& body, const Fit& fit, std::vector<model::Affine>& nodes);

// Walking on the spot without the game, to see how a model bends. step: how far, where 1 is two steps.
void Walk(const model::Model& model, float step, std::vector<model::Affine>& nodes);

}  // namespace pose

#pragma once
#include <cstdint>
#include <vector>

namespace entities {

struct Goal { uint64_t id; float at[3], distance; };  // an outpost or an objective. distance: from the player, in meters

enum Travel { kNoTravel, kToMarker, kToCrosshair, kToGoal, kToMapPlace, kAboveMapPlace };
void TravelTo(Travel where, uint64_t goal = 0);
const char* TravelNote();            // what came of the last one, for the menu
std::vector<Goal> Outposts();        // the ones that are not freed yet, the nearest first. Looks for them while it is asked
std::vector<Goal> Objectives();
bool GoalsKnown();                   // whether they were looked for
void AllowFastTravel(bool always);
bool TravelWorks();

}  // namespace entities

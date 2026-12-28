#pragma once

// The vehicle that the player sits in takes no damage.
namespace entities {

void SetToughVehicle(bool on);
bool ToughVehicleWorks();
bool InVehicle();
struct Person;
bool SitsIn(const Person& vehicle);  // whether the player does. Standing on it does not count

}  // namespace entities

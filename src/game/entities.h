#pragma once
#include <cstdint>
#include <vector>

// Reads the people, animals and vehicles in the game: where they are, their bones or box, health and
// whether they are hostile.
namespace entities {

enum Joint {
    kHips, kSpine, kSpine1, kSpine2, kNeck, kHead,
    kLeftShoulder, kLeftArm, kLeftForeArm, kLeftHand, kRightShoulder, kRightArm, kRightForeArm, kRightHand,
    kLeftUpLeg, kLeftLeg, kLeftFoot, kRightUpLeg, kRightLeg, kRightFoot, kJoints
};

// How a person stands to the player, with the game's own numbers.
enum Relation { kUnknown = -1, kHostile, kSuspicious, kNeutral, kFriendly, kAllied };

enum Kind { kHuman, kAnimal, kVehicle };

struct Person {
    uint64_t id;
    int kind;
    float position[3];           // at the feet, in meters, Z is up
    // A position each, then 1 if it is there. Of a human the bones of Joint, of an animal some bones
    // that are spread over its body, of a vehicle the 8 corners of its box: bit 0 of the number is
    // the side along the box's first axis, bit 1 along the second, bit 2 is the top.
    float joints[kJoints][4];
    bool skeleton;               // whether any joint is there
    float health, maxHealth;     // maxHealth is 0 when it is not known
    int relation;
    char weapon[40];             // the name of what a person holds, UTF-8, or empty
    float distance;              // to the player, or 0 when that is not known
    bool self;                   // the player, who is only there while the game shows their whole body
};

enum class State { kOff, kWaiting, kWrongVersion, kRunning, kStopped };

void SetWanted(bool wanted);  // nothing in the game is touched before the first time this is true
void Poll();                  // called regularly by the trainer's own thread
State Status();
void Snapshot(std::vector<Person>& out);  // all that are alive and that the game updated just now
bool Inside(const Person& vehicle, const float (&point)[3], float margin);
bool PlayerPosition(float (&out)[3]);

// The game does not draw what is fully behind something. What reaches into these boxes is drawn anyway.
struct Place {
    float low[3], high[3];
};
Place PlaceOf(const Person& p);
void KeepDrawn(const std::vector<Place>& places);

bool FirstPerson();  // whether the game shows the player's arms. True when it is not known

}  // namespace entities

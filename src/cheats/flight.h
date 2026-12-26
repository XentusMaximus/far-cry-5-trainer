#pragma once

namespace entities {

// How projectiles fly: their speed, how they fall and which way they take.
enum FlightPath { kStraightWay, kHomingWay, kGuidedWay, kSpiralWay, kWaveWay, kZigzagWay, kDrunkWay, kBoomerangWay, kFlightPaths };
enum FallStart { kFallsAsUsual, kFallsAtOnce, kFallsLater, kFallStarts };
struct Ballistics {
    bool bullets = false, arrows = false, throws = false;  // which of the player's. Rockets and the like count as arrows
    float speed = 1, gravity = 1, range = 1;               // times the usual. Below 0 gravity lifts them up. range: bullets only
    int falls = kFallsAsUsual;
    float straight = 100;                                  // meters until they fall, for kFallsLater
    int path = kStraightWay;
    float size = 1, length = 15;                           // meters: how far a pattern goes to the side, and until it repeats
    float radius = 15;                                     // of the tightest turn, for those that turn to something
    float back = 30;                                       // meters after which a boomerang comes back
    int bounces = 0;                                       // of a bullet that would have been stopped
    bool through = false;                                  // bullets go through everything
    float others = 1;                                      // times the speed of everybody else's bullets, arrows and rockets
    bool Bends() const { return speed != 1 || gravity != 1 || range != 1 || falls || path || bounces; }
    bool Changes() const { return Bends() || through; }
    bool Mine() const { return (bullets || arrows || throws) && Changes(); }
    bool On() const { return Mine() || others != 1; }
};
void SetBallistics(const Ballistics& b);
bool BallisticsWork();

}  // namespace entities

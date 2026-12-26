#pragma once
// A body like the player's in the game, for tests: each bone has axes of its own, as in the game.
#include <cmath>

#include "cheats/body.h"

namespace fake {
using entities::Turn;
using entities::Vector;
inline Turn Times(const Turn& a, const Turn& b) {
    return {a.w * b.x + a.x * b.w + a.y * b.z - a.z * b.y, a.w * b.y - a.x * b.z + a.y * b.w + a.z * b.x,
            a.w * b.z + a.x * b.y - a.y * b.x + a.z * b.w, a.w * b.w - a.x * b.x - a.y * b.y - a.z * b.z};
}
inline Turn Around(Vector axis, float angle) {
    axis = entities::Unit(axis);
    const float s = std::sin(angle / 2);
    return {axis.x * s, axis.y * s, axis.z * s, std::cos(angle / 2)};
}
inline Vector Turned(const Turn& q, const Vector& v) {
    const Vector a = {q.x, q.y, q.z}, t = Cross(a, v) * 2;
    return v + t * q.w + Cross(a, t);
}
}  // namespace fake

// sway: -1 to 1. Holds something in front of the chest and has one knee bent.
inline entities::Body FakeBody(float sway, bool rest, bool fingers = false) {
    using namespace model;
    using namespace fake;
    Vector at[kBones] = {{0, 0, .98f}, {0, 0, 1.08f}, {0, -.01f, 1.2f}, {0, -.01f, 1.34f}, {0, 0, 1.52f}, {0, .03f, 1.62f}};
    const Vector side[8] = {{-.05f, 0, 1.46f}, {-.19f, 0, 1.44f}, {-.4f, .0f, 1.23f}, {-.58f, .05f, 1.05f}, {-.1f, 0, .94f}, {-.12f, .02f, .5f}, {-.13f, 0, .09f}, {-.14f, .14f, .02f}};
    for (int i = 0; i < 8; i++) { at[kLeft + i] = side[i]; at[kLeft + kSide + i] = {-side[i].x, side[i].y, side[i].z}; }
    const Vector hand = side[3], along = entities::Unit(side[3] - side[2]);
    for (int f = 0; f < 5; f++)
        for (int i = 0; i < 3; i++) {
            const Vector p = hand + along * (.04f + (f ? .05f : 0) + .03f * i) + Vector{0, .05f - .02f * f, 0};
            at[kLeftFingers + f * 3 + i] = p;
            at[kRightFingers + f * 3 + i] = {-p.x, p.y, p.z};
        }
    entities::Body b;
    Turn moved[kBones];
    for (int i = 0; i < kBones; i++) {
        const int parent = kParentOf(i);
        Turn own = {0, 0, 0, 1};
        if (i == kSpine1) own = Around({0, 0, 1}, .3f * sway);
        if (i == kHead) own = Around({1, 0, 0}, .3f * sway);
        if (i == kLeftArm) own = Times(Around({1, 0, 0}, .5f), Around({0, 0, 1}, -.6f));
        if (i == kRightArm) own = Times(Around({1, 0, 0}, .5f), Around({0, 0, 1}, .5f));
        if (i == kLeftForeArm) own = Around({.7f, 0, -.7f}, 1.4f);
        if (i == kRightForeArm) own = Around({.7f, 0, .7f}, 1.5f);
        if (i == kLeftUpLeg) own = Around({1, 0, 0}, .5f + .3f * sway);
        if (i == kLeftLeg) own = Around({1, 0, 0}, -.7f - .3f * sway);
        if (i >= kLeftFingers && i % 3 != kLeftFingers % 3) own = Around({0, i < kRightFingers ? 1.f : -1.f, 0}, -.5f);
        moved[i] = parent < 0 ? own : Times(moved[parent], own);
        const Turn axes = Around({std::sin(i * 1.7f), std::cos(i * 2.3f), std::sin(i * .9f + 1)}, i * .7f);
        b.rest.bones[i] = {true, axes, at[i]};
        const bool known = i < kLeftFingers || fingers;
        b.bones[i] = {known, Times(moved[i], axes), parent < 0 ? at[i] : b.bones[parent].at + Turned(moved[parent], at[i] - at[parent])};
    }
    b.rest.known = rest;
    return b;
}

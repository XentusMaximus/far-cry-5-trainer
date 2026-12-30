// The kill effects: a bolt of lightning, and blood that flies and stays on the ground. Everything follows from the number of
// the kill and the time since then, so nothing has to be remembered from frame to frame.
#include "killfx.h"

#include <algorithm>
#include <cmath>

namespace killfx {
namespace {

struct V { float x, y, z; };
V operator+(V a, V b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
V operator*(V a, float f) { return {a.x * f, a.y * f, a.z * f}; }

// Chance that is the same in every frame.
class Dice {
public:
    explicit Dice(uint32_t seed) : m_state(seed * 2654435761u + 0x9e3779b9u) { One(); One(); }
    float One() {  // 0 to 1
        m_state ^= m_state << 13; m_state ^= m_state >> 17; m_state ^= m_state << 5;
        return float(m_state >> 8) / 16777216.0f;
    }
    float Either() { return One() * 2 - 1; }
private:
    uint32_t m_state;
};

constexpr float kBehind = 2;  // hidden by what is in front, unlike a tracer
// width in meters. matte: 0 glows and has a bright middle, 0.4 only glows, 1 neither.
void Line(std::vector<float>& rows, V a, V b, const float* c, float strength, float width, float matte) {
    rows.insert(rows.end(), {a.x, a.y, a.z, 1, b.x, b.y, b.z, kBehind, c[0], c[1], c[2], strength, 0.8f, width, matte, 0});
}
// A stain that lies on the ground. along and across: half of its size. seed gives its outline.
void Stain(std::vector<float>& rows, V at, V along, V across, const float* c, float strength, float seed) {
    rows.insert(rows.end(), {at.x, at.y, at.z, 5, along.x, along.y, along.z, seed, c[0], c[1], c[2], strength, across.x, across.y, across.z, 0});
}

float GroundAt(const entities::Kill& k, float x, float y) { return k.at[2] + k.slope[0] * (x - k.at[0]) + k.slope[1] * (y - k.at[1]); }

// ---------------------------------------------------------------- lightning

// Bends the way from a to b at its middle, and then each half again.
void Fork(std::vector<V>& points, V a, V b, float bend, int depth, Dice& dice) {
    if (!depth) { points.push_back(b); return; }
    const V middle = (a + b) * 0.5f + V{dice.Either() * bend, dice.Either() * bend, dice.Either() * bend * 0.4f};
    Fork(points, a, middle, bend * 0.52f, depth - 1, dice);
    Fork(points, middle, b, bend * 0.52f, depth - 1, dice);
}

void Bolt(std::vector<float>& rows, const entities::Kill& k, const Settings& s, const float* color) {
    const float t = k.ago / std::max(s.boltTime, 0.1f);
    if (t >= 1) return;
    // It strikes three times, each time another way. In between it glows on.
    static const float kStrikes[] = {0, 0.16f, 0.36f};
    int strike = 0;
    while (strike < 2 && t >= kStrikes[strike + 1]) strike++;
    const float since = t - kStrikes[strike], lasts = (strike < 2 ? kStrikes[strike + 1] : 1.0f) - kStrikes[strike];
    const float strength = strike < 2 ? 1 - 0.75f * since / lasts : (1 - since / lasts) * (1 - since / lasts);
    const float bright[3] = {color[0] * 0.35f + 0.65f, color[1] * 0.35f + 0.65f, color[2] * 0.35f + 0.65f};
    Dice dice(k.number * 8 + uint32_t(strike));
    const V foot = {k.at[0], k.at[1], k.at[2]}, top = foot + V{dice.Either() * 12, dice.Either() * 12, 70};
    auto draw = [&](const std::vector<V>& points, float width, float power) {
        for (size_t i = 0; i + 1 < points.size(); i++) Line(rows, points[i], points[i + 1], color, power * 0.35f, width * 3, 0);
        for (size_t i = 0; i + 1 < points.size(); i++) Line(rows, points[i], points[i + 1], bright, power, width, 0);
    };
    std::vector<V> trunk = {top}, branch;
    Fork(trunk, top, foot, 7, 7, dice);
    draw(trunk, 0.09f * s.boltSize, strength);
    for (int i = 0; i < 7; i++) {
        const V from = trunk[size_t((0.15f + 0.75f * dice.One()) * float(trunk.size() - 1))];
        const float left = from.z - foot.z, angle = dice.One() * 6.2831853f, out = left * (0.25f + 0.35f * dice.One());
        const V to = from + V{std::cos(angle) * out, std::sin(angle) * out, -left * (0.3f + 0.45f * dice.One())};
        branch.assign(1, from);
        Fork(branch, from, to, out * 0.25f, 4, dice);
        draw(branch, 0.04f * s.boltSize, strength * 0.7f);
    }
    // Where it goes into the ground: arcs that run away from there, and a ring.
    for (int i = 0; i < 7; i++) {
        const float angle = (float(i) + dice.One()) * 0.8976f, out = 1 + 2 * dice.One();
        V to = foot + V{std::cos(angle) * out, std::sin(angle) * out, 0};
        to.z = GroundAt(k, to.x, to.y);
        branch.assign(1, foot);
        Fork(branch, foot, to, out * 0.2f, 3, dice);
        for (V& p : branch) p.z = std::max(p.z, GroundAt(k, p.x, p.y)) + 0.04f;
        draw(branch, 0.025f * s.boltSize, strength);
    }
    const float radius = 0.4f + 5 * std::sqrt(t);
    V before = {};
    for (int i = 0; i <= 40; i++) {
        const float angle = 6.2831853f * float(i) / 40;
        V p = foot + V{std::cos(angle) * radius, std::sin(angle) * radius, 0};
        p.z = GroundAt(k, p.x, p.y) + 0.05f;
        if (i) Line(rows, before, p, color, (1 - t) * (1 - t) * 0.8f, 0.05f * s.boltSize, 0);
        before = p;
    }
}

// ---------------------------------------------------------------- blood

void Blood(std::vector<float>& rows, const entities::Kill& k, const Settings& s, const float* color) {
    const float t = k.ago, left = std::min((s.bloodTime - t) / std::min(2.0f, s.bloodTime * 0.4f), 1.0f);
    if (left <= 0) return;
    constexpr float kGravity = 9.81f;
    Dice dice(k.number * 8 + 5);
    const V from = {k.at[0], k.at[1], k.at[2] + 1.15f};
    const int drops = int(150 * s.bloodAmount);
    // A pool that grows below them.
    const float pool = (0.4f + 0.4f * std::min(s.bloodAmount, 2.0f)) * std::min(std::sqrt(std::max(t - 0.3f, 0.0f) / 3), 1.0f);
    const auto lie = [&](V at, float size, float longer, float angle, float shade) {
        const float x = std::cos(angle), y = std::sin(angle);
        const V along = V{x, y, k.slope[0] * x + k.slope[1] * y} * (size * longer), across = V{-y, x, -k.slope[0] * y + k.slope[1] * x} * size;
        const float c[3] = {color[0] * shade, color[1] * shade, color[2] * shade};
        at.z = GroundAt(k, at.x, at.y) + 0.02f;
        Stain(rows, at, along, across, c, left * 0.92f, dice.One() * 50);
    };
    if (pool > 0.02f) lie({k.at[0] + k.away[0] * 0.15f, k.at[1] + k.away[1] * 0.15f, 0}, pool, 1.25f, std::atan2(k.away[1], k.away[0]), 0.75f);
    else dice.One();
    for (int i = 0; i < drops; i++) {
        // Most of it goes on in the direction of the shot, some to all sides.
        const bool on = dice.One() < 0.65f;
        const float speed = 1 + 6 * dice.One() * dice.One(), angle = dice.One() * 6.2831853f, up = 0.5f + 3 * dice.One(), size = 0.022f + 0.09f * dice.One() * dice.One() * dice.One();
        const float spread = dice.Either() * 0.7f, cx = std::cos(spread), sx = std::sin(spread), shade = 0.7f + 0.5f * dice.One(), seed = dice.One() * 50;
        const V go = on ? V{(k.away[0] * cx - k.away[1] * sx) * speed, (k.away[0] * sx + k.away[1] * cx) * speed, up} : V{std::cos(angle) * speed * 0.5f, std::sin(angle) * speed * 0.5f, up};
        const auto at = [&](float when) { return from + go * when + V{0, 0, -kGravity / 2 * when * when}; };
        // When it lands: the ground rises along its way too.
        const float climb = go.z - k.slope[0] * go.x - k.slope[1] * go.y, lands = (climb + std::sqrt(climb * climb + 2 * kGravity * 1.15f)) / kGravity;
        const float c[3] = {color[0] * shade, color[1] * shade, color[2] * shade};
        if (t < lands) {
            const V now = at(t), last = at(std::max(t - 0.03f, 0.0f));
            Line(rows, last, now, c, 0.95f, size * 1.2f, 1);
            continue;
        }
        V end = at(lands);
        end.z = GroundAt(k, end.x, end.y) + 0.02f;
        const float flat = std::sqrt(go.x * go.x + go.y * go.y), x = go.x / std::max(flat, 0.01f), y = go.y / std::max(flat, 0.01f), wide = size * 2.8f * std::min((t - lands) / 0.05f + 0.4f, 1.0f);
        // The flatter it comes in, the longer it is.
        Stain(rows, end, V{x, y, k.slope[0] * x + k.slope[1] * y} * (wide * (1 + flat * 0.22f)), V{-y, x, -k.slope[0] * y + k.slope[1] * x} * wide, c, left * 0.92f, seed);
    }
    // A mist for a moment.
    if (t < 0.35f)
        for (int i = 0; i < 6; i++) {
            const V at = from + V{k.away[0] * t * 2.5f + dice.Either() * (0.1f + t), k.away[1] * t * 2.5f + dice.Either() * (0.1f + t), dice.Either() * 0.2f};
            Line(rows, at, at + V{dice.Either() * 0.12f, dice.Either() * 0.12f, 0.1f}, color, 0.6f * (1 - t / 0.35f), 0.2f + t * 0.8f, 0.4f);
        }
}

}  // namespace

float Settings::Longest() const { return std::max(lightning ? boltTime : 0.0f, blood ? bloodTime : 0.0f); }

void Add(std::vector<float>& rows, const std::vector<entities::Kill>& kills, const Settings& s, const float* boltColor, const float* bloodColor) {
    for (const entities::Kill& k : kills) {
        if (s.enemiesOnly && !k.enemy) continue;
        if (s.blood) Blood(rows, k, s, bloodColor);
        if (s.lightning) Bolt(rows, k, s, boltColor);
    }
}

}  // namespace killfx

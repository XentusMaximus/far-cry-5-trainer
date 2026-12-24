#pragma once
#include <cmath>

namespace entities {

// The same layout as the game's own.
struct Vector { float x, y, z; };

inline Vector operator+(const Vector& a, const Vector& b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
inline Vector operator-(const Vector& a, const Vector& b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
inline Vector operator*(const Vector& a, float f) { return {a.x * f, a.y * f, a.z * f}; }
inline float Dot(const Vector& a, const Vector& b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
inline Vector Cross(const Vector& a, const Vector& b) { return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; }
inline Vector Unit(const Vector& a) { float l = std::sqrt(Dot(a, a)); return l > 1e-6f ? a * (1 / l) : Vector{0, 0, 0}; }

}  // namespace entities

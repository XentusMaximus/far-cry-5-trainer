#pragma once
#include <algorithm>
#include <cmath>

// Takes the small swing of each step out of something, and lets large movements through. The middle of the
// swing is followed slowly, and what is left is the swing.
class Steady {
public:
    struct Vec { float x = 0, y = 0, z = 0; };
    static constexpr int kAges = 3;

    // Swings larger than small are taken away less and less, and not at all from large on.
    Steady(float small, float large) : m_small(small), m_large(large) {}

    // v: the same thing, measured against numbers that are 0, 1 and 2 frames old, as it is not known which of
    // them the game used. The smoothest is right. Returns what to add to it. calm: only slow swings are expected,
    // like breathing, so the middle is followed far more slowly.
    // gently: comes and goes slowly.
    Vec Next(const Vec (&v)[kAges], float seconds, bool allowed = true, bool calm = false, bool gently = false) {
        if (!(seconds > 0.0005f && seconds < 0.1f) || !(Length(v[0]) + Length(v[1]) + Length(v[2]) < 100)) { Reset(); return {}; }
        for (int i = 0; i < kAges; i++) {
            One& o = m_ones[i];
            if (m_frames) o.rough += (Length(Add(v[i], o.last, -1)) - o.rough) * 0.05f;
            else o.middle = v[i];
            o.last = v[i];
        }
        for (int i = 0; i < kAges; i++) if (m_ones[i].rough < m_ones[m_age].rough * 0.8f) m_age = i;
        if (m_frames < 100) m_frames++;
        float far_ = Length(Add(v[m_age], m_ones[m_age].middle, -1));
        // In seconds. Quick after a large movement, then slower and slower, so that it finds the new middle and stays there.
        m_follow = far_ > m_large ? 0.08f : std::min(m_follow + seconds * (calm ? 2 : 0.7f), calm ? 12.0f : 2.0f);
        for (int i = 0; i < kAges; i++) {
            One& o = m_ones[i];
            o.middle = Add(o.middle, Add(v[i], o.middle, -1), 1 - std::exp(-seconds / m_follow));
        }
        float wanted = allowed ? std::min(std::max((m_large - far_) / (m_large - m_small), 0.0f), 1.0f) : 0;
        float step = seconds * (gently && (!allowed || m_weight < wanted) ? 1.2f : 5);
        m_weight = wanted > m_weight ? std::min(wanted, m_weight + step) : std::max(wanted, m_weight - 3 * step);
        m_swing += (far_ - m_swing) * 0.02f;
        Vec off = Add(v[m_age], m_ones[m_age].middle, -1);
        return {-off.x * m_weight, -off.y * m_weight, -off.z * m_weight};
    }
    void Reset() { *this = Steady(m_small, m_large); }

    int Frames() const { return m_age; }
    float Swing() const { return m_swing; }  // how far it swings on average

private:
    struct One { Vec last, middle; float rough = 0; };
    static Vec Add(const Vec& a, const Vec& b, float f = 1) { return {a.x + b.x * f, a.y + b.y * f, a.z + b.z * f}; }
    static float Length(const Vec& a) { return std::sqrt(a.x * a.x + a.y * a.y + a.z * a.z); }

    float m_small, m_large;
    One m_ones[kAges];
    int m_age = 0, m_frames = 0;
    float m_weight = 0, m_swing = 0, m_follow = 0.08f;
};

#include "rigger.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <functional>
#include <queue>

namespace rigger {

namespace {

using namespace model;

constexpr int kHigh = 160;                // cells from the feet to the top
constexpr float kCell = 1.0f / kHigh;
constexpr float kNever = 1e9f;

float Size(const Vector& v) { return std::sqrt(Dot(v, v)); }

// The figure as small cubes, filled inside.
struct Cubes {
    int nx = 0, ny = 0, nz = 0;
    Vector low;
    std::vector<uint8_t> full;
    std::vector<int> list;                // all full ones

    int At(int x, int y, int z) const { return (z * ny + y) * nx + x; }
    bool Full(int x, int y, int z) const { return x >= 0 && y >= 0 && z >= 0 && x < nx && y < ny && z < nz && full[size_t(At(x, y, z))]; }
    int X(float v) const { return int(std::floor((v - low.x) / kCell)); }
    int Y(float v) const { return int(std::floor((v - low.y) / kCell)); }
    int Z(float v) const { return int(std::floor((v - low.z) / kCell)); }
    Vector Middle(int c) const { return {low.x + (float(c % nx) + .5f) * kCell, low.y + (float(c / nx % ny) + .5f) * kCell, low.z + (float(c / (nx * ny)) + .5f) * kCell}; }

    bool Make(const Shape& s) {
        Vector a = {kNever, kNever, kNever}, b = a * -1;
        for (const Vector& p : s.points) {
            a = {std::min(a.x, p.x), std::min(a.y, p.y), std::min(a.z, p.z)};
            b = {std::max(b.x, p.x), std::max(b.y, p.y), std::max(b.z, p.z)};
        }
        low = a - Vector{2, 2, 2} * kCell;
        nx = int((b.x - a.x) / kCell) + 5;
        ny = int((b.y - a.y) / kCell) + 5;
        nz = int((b.z - a.z) / kCell) + 5;
        if (nx > 1200 || ny > 1200 || size_t(nx) * size_t(ny) * size_t(nz) > 40000000) return false;
        full.assign(size_t(nx) * size_t(ny) * size_t(nz), 0);
        for (size_t t = 0; t + 2 < s.indices.size(); t += 3) {
            const Vector &p = s.points[s.indices[t]], u = s.points[s.indices[t + 1]] - p, v = s.points[s.indices[t + 2]] - p;
            const int steps = std::max(1, int(std::ceil(std::max(Size(u), std::max(Size(v), Size(u - v))) / (kCell * .6f))));
            for (int i = 0; i <= steps; i++)
                for (int k = 0; k + i <= steps; k++) {
                    const Vector q = p + u * (float(i) / float(steps)) + v * (float(k) / float(steps));
                    full[size_t(At(X(q.x), Y(q.y), Z(q.z)))] = 1;
                }
        }
        // Everything that can't be reached from outside is inside.
        std::vector<int> open = {0};
        full[0] = 2;
        while (!open.empty()) {
            const int c = open.back(), x = c % nx, y = c / nx % ny, z = c / (nx * ny);
            open.pop_back();
            const int next[6][3] = {{x - 1, y, z}, {x + 1, y, z}, {x, y - 1, z}, {x, y + 1, z}, {x, y, z - 1}, {x, y, z + 1}};
            for (auto& n : next) {
                if (n[0] < 0 || n[1] < 0 || n[2] < 0 || n[0] >= nx || n[1] >= ny || n[2] >= nz) continue;
                uint8_t& f = full[size_t(At(n[0], n[1], n[2]))];
                if (!f) { f = 2; open.push_back(At(n[0], n[1], n[2])); }
            }
        }
        for (size_t i = 0; i < full.size(); i++) {
            full[i] = full[i] != 2;
            if (full[i]) list.push_back(int(i));
        }
        return !list.empty();
    }

    int Nearest(const Vector& p) const {
        const int x = X(p.x), y = Y(p.y), z = Z(p.z);
        if (Full(x, y, z)) return At(x, y, z);
        int best = -1;
        float least = kNever;
        for (int r = 1; r <= 3 && best < 0; r++)
            for (int dz = -r; dz <= r; dz++) for (int dy = -r; dy <= r; dy++) for (int dx = -r; dx <= r; dx++) {
                if (!Full(x + dx, y + dy, z + dz)) continue;
                const float d = Size(Middle(At(x + dx, y + dy, z + dz)) - p);
                if (d < least) { least = d; best = At(x + dx, y + dy, z + dz); }
            }
        if (best >= 0) return best;
        for (int c : list) { const Vector d = Middle(c) - p; if (Dot(d, d) < least) { least = Dot(d, d); best = c; } }
        return best;
    }

    // How far it is to each cube from the first ones, through the figure. before: the way back.
    void Ways(const std::vector<std::pair<int, float>>& from, float most, std::vector<float>& far_, std::vector<int>* before) const {
        far_.assign(full.size(), kNever);
        if (before) before->assign(full.size(), -1);
        using Entry = std::pair<float, int>;
        std::priority_queue<Entry, std::vector<Entry>, std::greater<Entry>> open;
        for (auto& f : from) if (f.second < far_[size_t(f.first)]) { far_[size_t(f.first)] = f.second; open.push({f.second, f.first}); }
        while (!open.empty()) {
            const auto [d, c] = open.top();
            open.pop();
            if (d > far_[size_t(c)] || d > most) continue;
            const int x = c % nx, y = c / nx % ny, z = c / (nx * ny);
            for (int dz = -1; dz <= 1; dz++) for (int dy = -1; dy <= 1; dy++) for (int dx = -1; dx <= 1; dx++) {
                if (!Full(x + dx, y + dy, z + dz)) continue;
                static const float kSteps[4] = {0, kCell, kCell * 1.41421f, kCell * 1.73205f};
                const float to = d + kSteps[std::abs(dx) + std::abs(dy) + std::abs(dz)];
                const int n = At(x + dx, y + dy, z + dz);
                if (to >= far_[size_t(n)]) continue;
                far_[size_t(n)] = to;
                if (before) (*before)[size_t(n)] = c;
                open.push({to, n});
            }
        }
    }
};

struct Finder {
    const Cubes& c;
    std::vector<uint8_t> front;           // whether there is anything at this x and z
    explicit Finder(const Cubes& cubes) : c(cubes), front(size_t(cubes.nx) * size_t(cubes.nz), 0) {
        for (int i : c.list) front[size_t(i / (c.nx * c.ny)) * size_t(c.nx) + size_t(i % c.nx)] = 1;
    }
    bool Front(int x, int z) const { return x >= 0 && z >= 0 && x < c.nx && z < c.nz && front[size_t(z) * size_t(c.nx) + size_t(x)]; }

    // The piece around the middle at one height: how far it goes to the left and right. 0, 0: nothing.
    std::pair<float, float> Body(float z) const {
        const int row = c.Z(z), middle = c.X(0);
        int at = -1;
        for (int d = 0; d < 5 && at < 0; d++) at = Front(middle + d, row) ? middle + d : Front(middle - d, row) ? middle - d : -1;
        if (at < 0) return {0, 0};
        int a = at, b = at;
        while (Front(a - 1, row)) a--;
        while (Front(b + 1, row)) b++;
        return {-(c.low.x + float(a) * kCell), c.low.x + float(b + 1) * kCell};
    }
    float Half(float z) const { const auto b = Body(z); return std::min(b.first, b.second); }

    // Halfway through the figure at this place, or at the nearest one that has something.
    float Depth(float px, float pz) const {
        const int x = c.X(px), z = c.Z(pz);
        double sum = 0;
        int count = 0;
        for (int r = 0; r < 12 && !count; r++)
            for (int dz = -r; dz <= r; dz++) for (int dx = -r; dx <= r; dx++) {
                if (std::max(std::abs(dx), std::abs(dz)) != r || !Front(x + dx, z + dz)) continue;
                int first = -1, last = -1;
                for (int y = 0; y < c.ny; y++) if (c.Full(x + dx, y, z + dz)) { if (first < 0) first = y; last = y; }
                sum += (first + last + 1) / 2.0;
                count++;
            }
        return count ? c.low.y + float(sum / count) * kCell : 0;
    }

    // The middle of the limb around a point on it, cut straight through.
    Vector Center(Vector p, const Vector& along) const {
        for (int i = 0; i < 3; i++) {
            Vector sum = {0, 0, 0};
            int count = 0;
            const int r = 9, x = c.X(p.x), y = c.Y(p.y), z = c.Z(p.z);
            for (int dz = -r; dz <= r; dz++) for (int dy = -r; dy <= r; dy++) for (int dx = -r; dx <= r; dx++) {
                if (dx * dx + dy * dy + dz * dz > r * r || !c.Full(x + dx, y + dy, z + dz)) continue;
                const Vector q = c.Middle(c.At(x + dx, y + dy, z + dz));
                if (std::fabs(Dot(q - p, along)) > kCell) continue;
                sum = sum + q;
                count++;
            }
            if (!count) break;
            p = sum * (1.0f / float(count));
        }
        return p;
    }

    Marks Find() const {
        Marks m;
        // The legs are apart below the crotch.
        float crotch = .47f;
        auto apart = [&](float z) {
            const int row = c.Z(z), middle = c.X(0);
            bool gap = false, left = false, right = false;
            for (int d = -3; d <= 3; d++) gap = gap || !Front(middle + d, row);
            for (int d = 0; d < 40; d++) { left = left || Front(middle - d, row); right = right || Front(middle + d, row); }
            return gap && left && right;
        };
        for (float z = .6f; z > .2f; z -= kCell)
            if (apart(z) && apart(z - 2 * kCell)) { if (z > .3f) crotch = z; break; }

        // The chest, where the arms are not a part of it.
        std::vector<float> widths;
        for (float z = crotch + .1f; z < crotch + .28f; z += kCell) { const float h = Half(z); if (h > .03f && h < .17f) widths.push_back(h); }
        float chest = .095f;
        if (widths.size() > 4) { std::sort(widths.begin(), widths.end()); chest = widths[widths.size() * 3 / 4]; }
        chest = std::min(std::max(chest, .06f), .095f);  // a wide jacket has no wider shoulders

        // The neck is thinner than what is above and below.
        float neck = .855f, best = kNever;
        for (float z = crotch + .25f; z < .95f; z += kCell) {
            const float h = Half(z);
            if (!(h > .01f)) continue;
            float above = 0, below = 0;
            for (float t = z; t < 1; t += kCell) above = std::max(above, Half(t));
            for (float t = z; t > z - .1f; t -= kCell) below = std::max(below, Half(t));
            if (above > h * 1.2f && below > h * 1.5f && h < best) { best = h; neck = z; }
        }

        // The arms end at what is farthest from the chest, on the way through the figure.
        std::vector<float> ways;
        std::vector<int> before;
        const float heart = (crotch + neck) / 2 + .08f;
        c.Ways({{c.Nearest({0, Depth(0, heart), heart}), 0.0f}}, kNever, ways, &before);
        for (int side = 0; side < 2; side++) {
            const float sign = side ? 1.0f : -1.0f;
            Point* p = m.sides[side];
            float most = 0;
            int tip = -1;
            float wide = 0;
            for (int i : c.list) { const Vector q = c.Middle(i); if (q.z > crotch - .12f) wide = std::max(wide, q.x * sign); }
            for (int i : c.list) {
                const Vector q = c.Middle(i);
                if (q.z < crotch - .12f || q.z > neck + .12f || q.x * sign < std::max(chest * 1.15f, wide * .6f) || ways[size_t(i)] >= kNever) continue;
                if (ways[size_t(i)] > most) { most = ways[size_t(i)]; tip = i; }
            }
            p[Marks::kNeck] = {0, neck};
            const float in = chest;
            Vector shoulder = {sign * in, 0, neck - .055f}, elbow = {sign * (in + .04f), 0, neck - .2f}, wrist = {sign * (in + .07f), 0, neck - .35f};
            if (tip >= 0) {
                std::vector<Vector> way;
                for (int i = tip; i >= 0; i = before[size_t(i)]) { way.push_back(c.Middle(i)); if (way.back().x * sign < in) break; }
                std::vector<Vector> middle;
                for (size_t i = 0; i < way.size(); i += 2) {
                    const size_t a = i > 8 ? i - 8 : 0, b = std::min(i + 8, way.size() - 1);
                    middle.push_back(b > a ? Center(way[i], Unit(way[b] - way[a])) : way[i]);
                }
                std::vector<float> length = {0};
                for (size_t i = 1; i < middle.size(); i++) length.push_back(length.back() + Size(way[std::min(i * 2, way.size() - 1)] - way[i * 2 - 2]));
                auto at = [&](float part) {
                    size_t i = 0;
                    while (i + 1 < middle.size() && length[i] < part * length.back()) i++;
                    Vector sum = {0, 0, 0};
                    int count = 0;
                    for (size_t k = i > 2 ? i - 2 : 0; k <= std::min(i + 2, middle.size() - 1); k++, count++) sum = sum + middle[k];
                    return sum * (1.0f / float(count));
                };
                wrist = at(.26f);
                elbow = at(.6f);
                shoulder = at(1);
                // In the direction of the upper arm, as the way through the figure takes a short cut at the armpit.
                const Vector near_ = at(.85f);
                const Vector along = Unit(near_ - elbow);
                if (along.x * -sign > .2f) shoulder = near_ + along * ((near_.x * sign - in) / (-along.x * sign));
                shoulder.x = sign * in;
                shoulder.z = std::min(std::max(shoulder.z, neck - .075f), neck - .02f);
            }
            p[Marks::kShoulder] = {shoulder.x, shoulder.z};
            p[Marks::kElbow] = {elbow.x, elbow.z};
            p[Marks::kWrist] = {wrist.x, wrist.z};

            // The middle of a leg at some heights.
            auto leg = [&](float z) {
                double sum = 0;
                int count = 0;
                for (int x = 0; x < c.nx; x++) {
                    const float px = c.low.x + (float(x) + .5f) * kCell;
                    if (px * sign > 0 && px * sign < .25f && Front(x, c.Z(z))) { sum += px; count++; }
                }
                return count ? float(sum / count) : sign * .05f;
            };
            // Trousers and skirts make the crotch lower than it is.
            const float hip = std::min(std::max(crotch + .05f, neck * .62f), neck * .68f), ankle = .055f, knee = ankle + (hip - ankle) * .5f;
            p[Marks::kHip] = {std::max(std::min(leg(crotch - .04f) * sign * .95f, .08f), .035f) * sign, hip};
            p[Marks::kKnee] = {leg(knee), knee};
            p[Marks::kAnkle] = {leg(.07f), ankle};
        }
        Middles(m);
        return m;
    }

    // Between the hips and the neck.
    static void Middles(Marks& m) {
        const Point &l = m.sides[0][Marks::kHip], &r = m.sides[1][Marks::kHip], &neck = m.sides[0][Marks::kNeck];
        const Point pelvis = {(l.x + r.x) / 2, (l.z + r.z) / 2 + .03f};
        m.middle[Marks::kPelvis] = pelvis;
        m.middle[Marks::kChest] = {pelvis.x + (neck.x - pelvis.x) * .66f, pelvis.z + (neck.z - .025f - pelvis.z) * .66f};
        m.whole = true;
    }

    // Where the figure is most like its own mirror image. A sword in one hand or a raised arm does not move that.
    float Middle() const {
        auto alike = [&](int sum) {  // of the numbers of two columns that mirror each other
            int count = 0;
            for (int z = 0; z < c.nz; z++)
                for (int x = std::max(0, sum - c.nx + 1); x * 2 <= sum && x < c.nx; x++) count += Front(x, z) && Front(sum - x, z);
            return count;
        };
        const int zero = int(std::lround(-2 * c.low.x / kCell)) - 1, far_ = int(.3f / kCell);
        int best = zero, most = alike(zero);
        const int least = most + most / 20;
        for (int s = zero - far_; s <= zero + far_; s++) if (const int n = alike(s); n > most) { most = n; best = s; }
        return most > least ? c.low.x + float(best + 1) / 2 * kCell : 0;
    }
};

struct Builder {
    const Cubes& c;
    const Finder& f;
    Rig& rig;
    int node[kBones];

    void Add(int bone, const Vector& at) {
        int parent = kParentOf(bone);
        while (parent >= 0 && node[parent] < 0) parent = kParentOf(parent);
        node[bone] = int(rig.bones.size());
        rig.bones.push_back(bone);
        rig.parents.push_back(parent < 0 ? -1 : node[parent]);
        rig.places.push_back(at);
    }

    void Skeleton() {
        std::fill(std::begin(node), std::end(node), -1);
        const Marks& m = rig.marks;
        auto mark = [&](int side, int i) { const Point& p = m.sides[side][i]; return Vector{p.x, f.Depth(p.x, p.z), p.z}; };
        const Vector neck = mark(0, Marks::kNeck);
        const Point pelvis = m.middle[Marks::kPelvis], chest = m.middle[Marks::kChest];
        const Vector hips = {pelvis.x, f.Depth(pelvis.x, pelvis.z), pelvis.z};
        const Vector base = {neck.x, neck.y, neck.z - .025f};
        auto back = [&](float part) {  // the chest is at .66
            const float x = pelvis.x + (chest.x - pelvis.x) * part / .66f, z = pelvis.z + (chest.z - pelvis.z) * part / .66f;
            return Vector{x, f.Depth(x, z) * .6f + (hips.y + (base.y - hips.y) * part) * .4f, z};
        };
        Add(model::kHips, hips);
        Add(model::kSpine, back(.2f));
        Add(model::kSpine1, back(.42f));
        Add(model::kSpine2, back(.66f));
        Add(model::kNeck, base);
        Add(model::kHead, {neck.x, neck.y, neck.z + .02f});
        for (int side = 0; side < 2; side++) {
            const int at = kLeft + side * kSide;
            const float sign = side ? 1.0f : -1.0f;
            const Vector shoulder = mark(side, Marks::kShoulder), elbow = mark(side, Marks::kElbow), wrist = mark(side, Marks::kWrist);
            Add(at, {neck.x + sign * .025f, shoulder.y, shoulder.z + .015f});
            Add(at + 1, shoulder);
            Add(at + 2, elbow);
            Add(at + 3, wrist);
            const Vector ankle = mark(side, Marks::kAnkle);
            Add(at + 4, mark(side, Marks::kHip));
            Add(at + 5, mark(side, Marks::kKnee));
            Add(at + 6, ankle);
            float ahead = ankle.y + .06f;
            for (int i : c.list) { const Vector q = c.Middle(i); if (q.z < .04f && std::fabs(q.x - ankle.x) < .05f) ahead = std::max(ahead, q.y); }
            Add(at + 7, {ankle.x, ankle.y + (ahead - ankle.y) * .62f, .015f});
            Fingers(side, elbow, wrist);
        }
    }

    // Four fingers beside each other. They bend together, so it matters little if they don't lie exactly in the model's.
    void Fingers(int side, const Vector& elbow, const Vector& wrist) {
        const Vector arm = Unit(wrist - elbow);
        std::vector<Vector> hand;
        Vector middle = {0, 0, 0};
        for (int i : c.list) {
            const Vector q = c.Middle(i), d = q - wrist;
            const float along = Dot(d, arm);
            if (along < 0 || along > .16f || Size(d - arm * along) > .07f) continue;
            hand.push_back(q);
            middle = middle + q;
        }
        if (hand.size() < 12) return;
        middle = middle * (1.0f / float(hand.size()));
        const Vector along = Unit(middle - wrist);
        float length = 0;
        for (const Vector& q : hand) length = std::max(length, Dot(q - wrist, along));
        // The widest direction across the hand goes from the little finger to the index finger, which is in front or on top.
        const Vector start = Unit(Vector{0, 1, 0} - along * along.y), other = Cross(along, start);
        float xx = 0, xy = 0, yy = 0;
        for (const Vector& q : hand) { const float a = Dot(q - middle, start), b = Dot(q - middle, other); xx += a * a; xy += a * b; yy += b * b; }
        const float angle = .5f * std::atan2(2 * xy, xx - yy);
        Vector across = start * std::cos(angle) + other * std::sin(angle);
        if (std::fabs(across.y) > .35f ? across.y < 0 : across.z < 0) across = across * -1;
        float wide = 0;
        for (const Vector& q : hand) wide = std::max(wide, std::fabs(Dot(q - middle, across)));
        const float step = std::min(wide, .035f) * .45f;
        const int first = kLeftFingers + side * 15;
        for (int finger = 1; finger < 5; finger++)
            for (int i = 0; i < 3; i++)
                Add(first + finger * 3 + i, wrist + along * (length * (.5f + .17f * float(i))) + across * (step * (2.5f - float(finger))));
    }

    // Where a bone ends: at the next one. The last ones go on for a while.
    Vector EndOf(int b) const {
        const int bone = rig.bones[size_t(b)];
        const Vector from = rig.places[size_t(b)];
        const bool finger = bone >= kLeftFingers;
        int next = -1;
        for (size_t i = 0; i < rig.bones.size(); i++)
            if (rig.parents[i] == b && (bone != model::kSpine2 || rig.bones[i] == model::kNeck) && (bone != model::kHips || rig.bones[i] == model::kSpine) && next < 0) next = int(i);
        if (bone == model::kHead) return {from.x, from.y, std::max(from.z + .02f, .97f)};
        if (bone == model::kLeftToe || bone == model::kRightToe) return from + Vector{0, .03f, 0};
        if (bone == model::kLeftHand || bone == model::kRightHand) {
            const int middle = node[(bone == model::kLeftHand ? int(kLeftFingers) : int(kRightFingers)) + 6];
            return middle >= 0 ? rig.places[size_t(middle)] : from + Unit(from - rig.places[size_t(rig.parents[size_t(b)])]) * .08f;
        }
        if (finger && next < 0) return from + (from - rig.places[size_t(rig.parents[size_t(b)])]);
        return next < 0 ? from : rig.places[size_t(next)];
    }

    // Each point follows the bones that are near to it, on the way through the inside of the figure.
    void Tie(const Shape& s) {
        struct Near { float away[6]; int bone[6]; };
        std::vector<Near> cells(c.list.size());
        for (Near& n : cells) { std::fill(n.away, n.away + 6, kNever); std::fill(n.bone, n.bone + 6, 0); }
        std::vector<int> number(c.full.size(), -1);
        for (size_t i = 0; i < c.list.size(); i++) number[size_t(c.list[i])] = int(i);
        std::vector<float> ways;
        for (int b = 0; b < int(rig.bones.size()); b++) {
            const Vector from = rig.places[size_t(b)], to = EndOf(b);
            const int steps = std::max(1, int(Size(to - from) / kCell));
            std::vector<std::pair<int, float>> start;
            for (int i = 0; i <= steps; i++) {
                const Vector p = from + (to - from) * (float(i) / float(steps));
                const int cell = c.Nearest(p);
                start.push_back({cell, Size(c.Middle(cell) - p)});
            }
            c.Ways(start, rig.bones[size_t(b)] >= kLeftFingers ? .12f : .5f, ways, nullptr);
            for (size_t i = 0; i < c.list.size(); i++) {
                float d = ways[size_t(c.list[i])];
                if (d >= kNever) {  // a loose piece, or too far away
                    const Vector p = c.Middle(c.list[i]), way = to - from;
                    const float t = std::min(std::max(Dot(p - from, way) / std::max(Dot(way, way), 1e-9f), 0.0f), 1.0f);
                    d = 2 + Size(p - from - way * t) * 4;
                }
                Near& n = cells[i];
                int k = 6;
                while (k > 0 && n.away[k - 1] > d) k--;
                if (k == 6) continue;
                for (int j = 5; j > k; j--) { n.away[j] = n.away[j - 1]; n.bone[j] = n.bone[j - 1]; }
                n.away[k] = d;
                n.bone[k] = b;
            }
        }
        using Weights = std::array<std::pair<int, float>, 8>;
        const size_t count = s.points.size();
        std::vector<Weights> now(count), next(count);
        for (size_t i = 0; i < count; i++) {
            Weights& w = now[i];
            w.fill({-1, 0.0f});
            const Near& n = cells[size_t(number[size_t(c.Nearest(s.points[i]))])];
            const float least = std::max(n.away[0], kCell);
            float sum = 0;
            for (int k = 0; k < 6; k++) {
                const float part = std::pow(least / std::max(n.away[k], kCell), 5.0f);
                if (n.away[k] >= kNever || part < .02f) continue;
                w[size_t(k)] = {n.bone[k], part};
                sum += part;
            }
            for (auto& e : w) e.second /= sum;
        }
        // Points at the same place belong together, wherever the surface has a seam. Then neighbors become more alike.
        std::vector<uint32_t> order(count), same(count);
        for (size_t i = 0; i < count; i++) order[i] = uint32_t(i);
        auto less = [&](uint32_t a, uint32_t b) {
            const Vector &p = s.points[a], &q = s.points[b];
            return p.x != q.x ? p.x < q.x : p.y != q.y ? p.y < q.y : p.z != q.z ? p.z < q.z : a < b;
        };
        std::sort(order.begin(), order.end(), less);
        for (size_t i = 0; i < count; i++) {
            const bool again = i && !(s.points[order[i]].x != s.points[order[i - 1]].x || s.points[order[i]].y != s.points[order[i - 1]].y || s.points[order[i]].z != s.points[order[i - 1]].z);
            same[order[i]] = again ? same[order[i - 1]] : order[i];
        }
        std::vector<std::pair<uint32_t, uint32_t>> edges;
        for (size_t t = 0; t + 2 < s.indices.size(); t += 3)
            for (int k = 0; k < 3; k++) {
                const uint32_t a = same[s.indices[t + size_t(k)]], b = same[s.indices[t + size_t((k + 1) % 3)]];
                if (a != b) { edges.push_back({a, b}); edges.push_back({b, a}); }
            }
        std::sort(edges.begin(), edges.end());
        edges.erase(std::unique(edges.begin(), edges.end()), edges.end());
        std::vector<float> sums(rig.bones.size());
        for (int round = 0; round < 4; round++) {
            next = now;
            for (size_t e = 0; e < edges.size();) {
                const uint32_t a = edges[e].first;
                std::vector<int> touched;
                auto add = [&](const Weights& w, float times) {
                    for (auto& x : w) if (x.first >= 0) { if (sums[size_t(x.first)] == 0) touched.push_back(x.first); sums[size_t(x.first)] += x.second * times; }
                };
                size_t end = e;
                while (end < edges.size() && edges[end].first == a) end++;
                for (size_t k = e; k < end; k++) add(now[edges[k].second], .5f / float(end - e));
                add(now[a], .5f);
                std::sort(touched.begin(), touched.end());
                touched.erase(std::unique(touched.begin(), touched.end()), touched.end());
                std::sort(touched.begin(), touched.end(), [&](int x, int y) { return sums[size_t(x)] > sums[size_t(y)]; });
                Weights& w = next[a];
                w.fill({-1, 0.0f});
                for (size_t k = 0; k < touched.size() && k < 8; k++) w[k] = {touched[k], sums[size_t(touched[k])]};
                for (int t : touched) sums[size_t(t)] = 0;
                e = end;
            }
            now.swap(next);
        }
        rig.ties.resize(count);
        for (size_t i = 0; i < count; i++) {
            Weights w = now[same[i]];
            std::sort(w.begin(), w.end(), [](auto& a, auto& b) { return a.second > b.second; });
            float sum = 0;
            for (int k = 0; k < 4; k++) sum += w[size_t(k)].second;
            for (int k = 0; k < 4; k++) {
                rig.ties[i].bone[k] = std::max(w[size_t(k)].first, 0);
                rig.ties[i].weight[k] = sum > 0 ? w[size_t(k)].second / sum : k == 0 ? 1.0f : 0.0f;
            }
        }
    }
};

// Moves the figure so that it is 1 high, on the ground and in the middle.
Affine Stand(Shape& s, const Affine& turn) {
    std::vector<float> across;
    Vector a = {kNever, kNever, kNever}, b = a * -1;
    for (Vector& p : s.points) {
        p = turn.Turn(p);
        a = {std::min(a.x, p.x), std::min(a.y, p.y), std::min(a.z, p.z)};
        b = {std::max(b.x, p.x), std::max(b.y, p.y), std::max(b.z, p.z)};
    }
    // One that lies down would become very wide, and is only looked at until somebody turns it.
    const float size = 1 / std::max({b.z - a.z, (b.x - a.x) * .8f, (b.y - a.y) * .8f, 1e-9f});
    const Vector to = {-(a.x + b.x) / 2 * size, -(a.y + b.y) / 2 * size, -a.z * size};
    for (Vector& p : s.points) p = p * size + to;
    // A thing in one hand can make it wider on one side, so the middle is the one of the legs and the head.
    double sum = 0;
    size_t count = 0;
    for (const Vector& p : s.points) if (p.z > .9f && std::fabs(p.x) < .3f) { sum += p.x; count++; }
    Affine out = {turn.x * size, turn.y * size, turn.z * size, to};
    if (count > 10 && std::fabs(sum / double(count)) < .15) {
        const float off = float(sum / double(count));
        for (Vector& p : s.points) p.x -= off;
        out.at.x -= off;
    }
    return out;
}

// Whether the toes point to -Y.
bool LooksBack(const Shape& s) {
    float ahead = -kNever, back = kNever;
    double sum = 0;
    int count = 0;
    for (const Vector& p : s.points) {
        if (p.z < .03f) { ahead = std::max(ahead, p.y); back = std::min(back, p.y); }
        if (p.z > .06f && p.z < .12f) { sum += p.y; count++; }
    }
    if (!count || ahead < back) return false;
    const float leg = float(sum / count);
    return leg - back > (ahead - leg) * 1.15f;
}

// There is nothing in the middle between the legs.
bool OnItsHead(const Shape& s) {
    int below = 0, above = 0;
    for (const Vector& p : s.points) {
        if (std::fabs(p.x) > .012f) continue;
        below += p.z > .05f && p.z < .3f;
        above += p.z > .7f && p.z < .95f;
    }
    return below > above;
}

}  // namespace

bool Make(Shape& shape, const Marks& marks, Rig& out) {
    out = {};
    if (shape.points.size() < 50 || shape.indices.size() < 150) return false;
    Affine turn;
    // The arms or shoulders are wider than the chest is deep.
    Vector a = {kNever, kNever, kNever}, b = a * -1;
    for (const Vector& p : shape.points) {
        a = {std::min(a.x, p.x), std::min(a.y, p.y), std::min(a.z, p.z)};
        b = {std::max(b.x, p.x), std::max(b.y, p.y), std::max(b.z, p.z)};
    }
    const Affine quarter = {{0, 1, 0}, {-1, 0, 0}, {0, 0, 1}, {}}, tip = {{1, 0, 0}, {0, 0, 1}, {0, -1, 0}, {}};
    // Nobody is deeper than high, so then it lies down.
    const Vector whole = b - a;
    const bool lies = whole.z < whole.x * .7f && whole.z < whole.y;
    if (lies) turn = tip;
    // Tipping it goes to the next way in which it does not lie down.
    std::vector<Affine> ways;
    for (int i = 0; i < 4; i++) {
        const Vector size = turn.Turn(whole);
        if (!i || std::fabs(size.z) > std::max(std::fabs(size.x), std::fabs(size.y)) * .6f) ways.push_back(turn);
        turn = tip * turn;
    }
    turn = ways[size_t(marks.tip) % ways.size()];
    const Vector size = turn.Turn(whole);
    if (std::fabs(size.y) > std::fabs(size.x) * 1.1f) turn = quarter * turn;
    Affine all = Stand(shape, turn);
    if (lies && !(marks.tip & 3) && OnItsHead(shape)) {
        const Affine half = {{1, 0, 0}, {0, -1, 0}, {0, 0, -1}, {0, 0, 1}};
        for (Vector& p : shape.points) p = half.Move(p);
        all = half * all;
    }
    if (LooksBack(shape)) {
        const Affine half = quarter * quarter;
        for (Vector& p : shape.points) p = half.Move(p);
        all = half * all;
    }
    for (int i = 0; i < (marks.turn & 3); i++) {
        for (Vector& p : shape.points) p = quarter.Move(p);
        all = quarter * all;
    }
    out.moved = all;

    Cubes cubes;
    if (!cubes.Make(shape)) return false;
    const Finder finder(cubes);
    const float shift = marks.own ? marks.shift : finder.Middle();
    for (Vector& p : shape.points) p.x -= shift;
    cubes.low.x -= shift;
    out.moved.at.x -= shift;
    out.marks = marks.own ? marks : finder.Find();
    if (!out.marks.whole) Finder::Middles(out.marks);
    out.marks.shift = shift;
    out.marks.tip = marks.tip;
    out.marks.turn = marks.turn;
    out.outline.cell = kCell;
    for (int z = 0; z < cubes.nz; z++)
        for (int x = 0; x < cubes.nx; x++) {
            if (!finder.Front(x, z) || finder.Front(x - 1, z)) continue;
            int end = x;
            while (finder.Front(end, z)) end++;
            out.outline.runs.push_back({cubes.low.z + float(z) * kCell, cubes.low.x + float(x) * kCell, cubes.low.x + float(end) * kCell});
        }
    Builder builder{cubes, finder, out, {}};
    builder.Skeleton();
    builder.Tie(shape);
    return true;
}

bool ReadMarks(const std::wstring& path, Marks& out) {
    FILE* f = _wfopen(path.c_str(), L"r");
    if (!f) return false;
    Marks m;
    char line[200];
    int found = 0, middles = 0;
    while (fgets(line, sizeof(line), f)) {
        int side, i, on;
        Point p;
        if (sscanf(line, "mark %d %d %f %f", &side, &i, &p.x, &p.z) == 4 && side >= 0 && side < 2 && i >= 0 && i < Marks::kCount && std::fabs(p.x) < 2 && p.z > -.5f && p.z < 1.5f) { m.sides[side][i] = p; found++; }
        if (sscanf(line, "middle %d %f %f", &i, &p.x, &p.z) == 3 && i >= 0 && i < Marks::kMiddles && std::fabs(p.x) < 2 && p.z > -.5f && p.z < 1.5f) { m.middle[i] = p; middles++; }
        if (sscanf(line, "shift %f", &p.x) == 1 && std::fabs(p.x) < 2) m.shift = p.x;
        if (sscanf(line, "flip %d", &on) == 1) m.tip = on & 3;
        if (sscanf(line, "face %d", &on) == 1) m.turn = on & 3;
    }
    fclose(f);
    m.own = found == 2 * Marks::kCount;
    m.whole = middles == Marks::kMiddles;
    out = m;
    return true;
}

bool WriteMarks(const std::wstring& path, const Marks& m) {
    FILE* f = _wfopen(path.c_str(), L"w");
    if (!f) return false;
    fprintf(f, "flip %d\nface %d\n", m.tip, m.turn);
    for (int side = 0; m.own && side < 2; side++)
        for (int i = 0; i < Marks::kCount; i++) fprintf(f, "mark %d %d %.4f %.4f\n", side, i, m.sides[side][i].x, m.sides[side][i].z);
    for (int i = 0; m.own && m.whole && i < Marks::kMiddles; i++) fprintf(f, "middle %d %.4f %.4f\n", i, m.middle[i].x, m.middle[i].z);
    if (m.own) fprintf(f, "shift %.5f\n", m.shift);
    fclose(f);
    return true;
}

}  // namespace rigger

#include "pose.h"

#include <algorithm>
#include <cmath>

namespace pose {

namespace {

using namespace model;
using entities::Body;
using entities::Turn;

// All of these only turn: x, y and z are at right angles and 1 long.
Affine Of(const Turn& q) {
    const float x = q.x, y = q.y, z = q.z, w = q.w;
    return {{1 - 2 * (y * y + z * z), 2 * (x * y + z * w), 2 * (x * z - y * w)},
            {2 * (x * y - z * w), 1 - 2 * (x * x + z * z), 2 * (y * z + x * w)},
            {2 * (x * z + y * w), 2 * (y * z - x * w), 1 - 2 * (x * x + y * y)}, {}};
}
Affine Back(const Affine& a) { return {{a.x.x, a.y.x, a.z.x}, {a.x.y, a.y.y, a.z.y}, {a.x.z, a.y.z, a.z.z}, {}}; }
Affine Around(const Vector& axis, float angle) {
    const float s = std::sin(angle / 2);
    return Of({axis.x * s, axis.y * s, axis.z * s, std::cos(angle / 2)});
}
// The shortest turn from one direction to another.
Affine Swing(const Vector& from, const Vector& to) {
    const Vector a = Unit(from), b = Unit(to);
    if (Dot(a, a) < 0.5f || Dot(b, b) < 0.5f) return {};
    const float c = Dot(a, b);
    if (c < -0.9999f) return Around(Unit(Cross(a, std::fabs(a.x) < 0.7f ? Vector{1, 0, 0} : Vector{0, 1, 0})), 3.14159265f);
    const Vector n = Cross(a, b);
    const float w = std::sqrt((1 + c) / 2), s = 0.5f / w;
    return Of({n.x * s, n.y * s, n.z * s, w});
}
// Looking along "ahead", with "side" as near to its side as it can be.
Affine Facing(const Vector& ahead, const Vector& side) {
    const Vector y = Unit(ahead), x = Unit(side - y * Dot(side, y));
    return {x, y, Cross(x, y), {}};
}
bool Good(const Affine& a) { return Dot(a.x, a.x) > 0.5f && Dot(a.y, a.y) > 0.5f && Dot(a.z, a.z) > 0.5f; }

float Away(const Vector& a, const Vector& b) { const Vector d = a - b; return std::sqrt(Dot(d, d)); }

struct Limb { int upper, lower, end; };

// The length of the bones from the feet to the head, whatever the pose is.
template <typename At, typename Has>
float Tall(At at, Has has) {
    float sum = 0;
    for (int side = 0; side < 2; side++) {
        const int leg = kLeft + side * kSide + 4;
        sum += (Away(at(leg), at(leg + 1)) + Away(at(leg + 1), at(leg + 2))) / 2;
    }
    int last = kHips;
    for (int b : {kSpine, kSpine1, kSpine2, kNeck, kHead}) if (has(b)) { sum += Away(at(last), at(b)); last = b; }
    return sum;
}

struct Mover {
    const Model& m;
    const Body& body;
    const Fit& fit;
    std::vector<Affine>& nodes;
    Affine turn[kBones];                 // how far each bone is turned from the rest of the model
    bool turned[kBones] = {};
    Vector put[kBones];                  // places that do not follow from the turns
    bool isPut[kBones] = {};
    float size = 1;
    // How much larger a bone is than in the file: along the way to the next bone, and to the sides.
    struct Shape {
        Vector way = {};
        float along = 1, aside = 1;
        Vector operator()(const Vector& v) const { return v * aside + way * (Dot(way, v) * (along - aside)); }
    };
    Shape shape[kBones];
    std::vector<Shape> shapes;  // of the nodes. Those that are no known bone have the one of what they hang on

    bool Ours(int b) const { return m.bones[size_t(b)] >= 0; }
    bool Games(int b) const { return body.bones[b].known; }
    Vector RestOf(int b) const { return m.nodes[size_t(m.bones[size_t(b)])].rest.at; }
    Vector Now(int b) const { return body.bones[b].at; }
    int Before(int b) const {  // the next bone towards the hips that both have
        do b = kParentOf(b); while (b > kHips && !(Ours(b) && Games(b)));
        return b;
    }
    int Middle(int hand) const { return hand == kLeftHand ? kLeftFingers + 6 : kRightFingers + 6; }

    void Set(int b, const Affine& a) { if (Ours(b)) { turn[b] = a; turned[b] = true; } }

    // The bones of the game tell how far they are turned from their own rest. What is left is that the arms of the
    // two are at rest in different ways, for example straight to the side or a little down.
    void FromRest() {
        const auto& rest = body.rest.bones;
        Affine lean[kBones];
        for (int b = 0; b < kBones; b++) {
            if (!Ours(b) || !Games(b) || !rest[b].known) continue;
            int next = -1;
            for (int side = 0; side < 2; side++) {
                const int at = kLeft + side * kSide, fingers = kLeftFingers + side * 15;
                if (b == at + 1 || b == at + 2 || b == at + 4 || b == at + 5) next = b + 1;
                if (b >= fingers && b < fingers + 15 && (b - fingers) % 3 < 2) next = b + 1;
                if (b == at + 3) {
                    lean[b] = lean[at + 2];
                    const int index = fingers + 3, middle = fingers + 6, little = fingers + 12;
                    if (Ours(index) && Ours(middle) && Ours(little) && rest[index].known && rest[middle].known && rest[little].known) {
                        const Affine to = Facing(rest[middle].at - rest[b].at, rest[index].at - rest[little].at);
                        const Affine from = Facing(RestOf(middle) - RestOf(b), RestOf(index) - RestOf(little));
                        if (Good(to) && Good(from)) lean[b] = to * Back(from);
                    }
                }
                if (b >= fingers && b < fingers + 15) lean[b] = lean[Before(b)];
            }
            if (next >= 0 && Ours(next) && rest[next].known)
                lean[b] = Swing(lean[b].Turn(RestOf(next) - RestOf(b)), rest[next].at - rest[b].at) * lean[b];
            Set(b, Of(body.bones[b].turn) * Back(Of(rest[b].turn)) * lean[b]);
        }
    }

    // Only from where the bones are. The way an elbow or knee bends tells how a limb is turned.
    void FromPlaces() {
        const Vector side = Now(kRightUpLeg) - Now(kLeftUpLeg), ourSide = RestOf(kRightUpLeg) - RestOf(kLeftUpLeg);
        const bool chest = Games(kRightArm) && Games(kLeftArm), legs = !body.arms;
        const Vector shoulders = chest ? Now(kRightArm) - Now(kLeftArm) : side, ourShoulders = RestOf(kRightArm) - RestOf(kLeftArm);
        auto along = [&](int b, int to, const Vector& across, const Vector& ourAcross) {
            const Affine now = Facing(Now(to) - Now(b), across), rest = Facing(RestOf(to) - RestOf(b), ourAcross);
            return Good(now) && Good(rest) ? now * Back(rest) : Affine{};
        };
        int next[kHead + 1];  // up the back: the next bone that both have
        for (int b = kHead, last = kHead; b >= kHips; b--) { next[b] = last; if (Ours(b) && Games(b)) last = b; }
        for (int b = kHips; b < kHead && legs; b++)
            if (Ours(b) && Games(b) && next[b] != b) Set(b, along(b, next[b], b == kHips ? side : shoulders, b == kHips ? ourSide : ourShoulders));
        int neck = kNeck;
        while (neck > kHips && !turned[neck]) neck--;
        Set(kHead, turn[neck]);
        for (int s = 0; s < 2; s++) {
            const int at = kLeft + s * kSide;
            auto limb = [&](int upper, const Vector& bends, const Vector& ourBends) {
                Vector now = Cross(Now(upper + 1) - Now(upper), Now(upper + 2) - Now(upper + 1));
                const float straight = Away(Now(upper), Now(upper + 1)) * Away(Now(upper + 1), Now(upper + 2));
                const Vector usual = Cross(Now(upper + 1) - Now(upper), bends);
                if (Dot(now, now) < 0.01f * straight * straight || Dot(now, usual) < 0) now = usual;
                const Vector ours = Cross(RestOf(upper + 1) - RestOf(upper), ourBends);
                Set(upper, along(upper, upper + 1, now, ours));
                Set(upper + 1, along(upper + 1, upper + 2, now, ours));
            };
            const int back = Games(kSpine2) && turned[kSpine2] ? int(kSpine2) : int(kHips);
            limb(at + 1, turn[back].Turn({0, 1, 0}), {0, 1, 0});
            if (legs) limb(at + 4, turn[kHips].Turn({0, -1, 0}), {0, -1, 0});
            Set(at + 3, turn[at + 2]);
            const int middle = Middle(at + 3), index = middle - 3, little = middle + 6;
            if (Ours(middle) && Ours(index) && Ours(little) && Games(middle) && Games(index) && Games(little)) {
                Set(at + 3, along(at + 3, middle, Now(index) - Now(little), RestOf(index) - RestOf(little)));
                for (int b = middle - 6; b < middle + 9; b++) {
                    if (!Ours(b) || !Games(b)) continue;
                    const Affine& before = turn[Before(b)];
                    const bool last = (b - (middle - 6)) % 3 == 2 || !Ours(b + 1) || !Games(b + 1);
                    Set(b, last ? before : Swing(before.Turn(RestOf(b + 1) - RestOf(b)), Now(b + 1) - Now(b)) * before);
                }
            }
            if (!legs) continue;
            if (Ours(at + 7) && Games(at + 7)) Set(at + 6, along(at + 6, at + 7, turn[at + 5].Turn({1, 0, 0}), {1, 0, 0}));
            else Set(at + 6, turn[at + 5]);
        }
    }

    // Fingers around a handle, when nothing better is known.
    void Curl() {
        for (int side = 0; side < 2; side++) {
            const int hand = kLeft + side * kSide + 3, first = kLeftFingers + side * 15;
            if (!Ours(first + 3) || !Ours(first + 6) || !Ours(first + 12) || turned[first + 6]) continue;
            const Vector along = RestOf(first + 6) - RestOf(hand), across = RestOf(first + 3) - RestOf(first + 12);
            const Vector palm = Cross(along, across) * (side ? -1.0f : 1.0f), axis = Unit(Cross(along, palm));
            for (int b = first + 3; b < first + 15; b++) {
                if (!Ours(b)) continue;
                const int joint = (b - first) % 3;
                Set(b, turn[hand] * Around(axis, (joint + 1) * 0.6f));
            }
        }
    }

    // The hips, and everything that hangs on them. The rest of the file goes wherever the hips go.
    std::vector<bool> below;

    // Until the end only the turn from the rest is kept in the nodes.
    void Place() {
        for (size_t i = 0; i < m.nodes.size(); i++) {
            const Node& n = m.nodes[i];
            const bool hangs = n.parent >= 0 && below[size_t(n.parent)];
            const int on = hangs ? n.parent : m.bones[kHips];
            const Affine& before = hangs ? nodes[size_t(on)] : turn[kHips];
            const Vector from = hangs ? nodes[size_t(on)].at : put[kHips];
            const Shape& held = hangs ? shapes[size_t(on)] : shape[kHips];
            Affine a = n.bone >= 0 && turned[n.bone] ? turn[n.bone] : before;
            shapes[i] = n.bone >= 0 && turned[n.bone] ? shape[n.bone] : held;
            a.at = n.bone >= 0 && isPut[n.bone] ? put[n.bone] : from + before.Turn(held(n.rest.at - m.nodes[size_t(on)].rest.at));
            nodes[i] = a;
        }
    }

    // Bends an arm or a leg so that its end comes to a certain place.
    void Reach(const Limb& l, const Vector& target) {
        auto at = [&](int b) { return nodes[size_t(m.bones[size_t(b)])].at; };
        const Vector from = at(l.upper), knee = at(l.lower), end = at(l.end);
        float a = Away(from, knee), b = Away(knee, end);
        const float apart = Away(from, target);
        if (!(a > 1e-4f && b > 1e-4f && apart > 1e-4f)) return;
        const float most = (a + b) * 0.999f;
        const float longer = std::min(std::max(apart / most, 1.0f), 1.15f);  // a little longer looks better than a hand beside the weapon
        a *= longer;
        b *= longer;
        const Vector way = Unit(target - from);
        const float d = std::max(std::min(apart, (a + b) * 0.9995f), std::fabs(a - b) * 1.001f + 1e-4f);
        Vector out = knee - from;
        out = out - way * Dot(out, way);
        if (Dot(out, out) < 1e-8f) {  // it is straight, so it bends as usual: elbows to the back, knees to the front
            const bool leg = l.upper == kLeftUpLeg || l.upper == kRightUpLeg;
            out = turn[kHips].Turn({0, leg ? 1.0f : -1.0f, 0});
            out = out - way * Dot(out, way);
        }
        out = Unit(out);
        const float along = (a * a - b * b + d * d) / (2 * d), aside = std::sqrt(std::max(a * a - along * along, 0.0f));
        const Vector newKnee = from + way * along + out * aside, newEnd = from + way * d;
        turn[l.upper] = Swing(knee - from, newKnee - from) * turn[l.upper];
        turn[l.lower] = Swing(end - knee, newEnd - newKnee) * turn[l.lower];
        turned[l.upper] = turned[l.lower] = true;
        put[l.lower] = newKnee;
        put[l.end] = newEnd;
        isPut[l.lower] = isPut[l.end] = true;
    }

    void Start() {
        nodes.assign(m.nodes.size(), {});
        below.assign(m.nodes.size(), false);
        for (size_t i = 0; i < m.nodes.size(); i++)
            below[i] = int(i) == m.bones[kHips] || (m.nodes[i].parent >= 0 && below[size_t(m.nodes[i].parent)]);
        shapes.assign(m.nodes.size(), {});
    }

    void Run() {
        Start();
        if (body.arms) return RunArms();
        const float games = Tall([&](int b) { return Now(b); }, [&](int b) { return Games(b); });
        const float ours = Tall([&](int b) { return RestOf(b); }, [&](int b) { return Ours(b); });
        size = fit.size * (ours > 0.1f ? games / ours : 1);
        Everywhere();
        if (body.rest.known) FromRest();
        else FromPlaces();
        if (fit.curl) Curl();
        const Vector up = {0, 0, fit.height};
        // The feet on the ground, with whatever soles they have. Longer legs also need higher hips.
        const float sole = m.sole * size, gamesSole = (body.rest.known && body.rest.bones[kLeftFoot].at.z > 0.02f && body.rest.bones[kLeftFoot].at.z < 0.2f ? body.rest.bones[kLeftFoot].at.z : 0.1f) * fit.size;
        auto leg = [&](auto at) { return Away(at(kLeftUpLeg), at(kLeftLeg)) + Away(at(kLeftLeg), at(kLeftFoot)); };
        const float longer = leg([&](int b) { return RestOf(b); }) * size - leg([&](int b) { return Now(b); }) * fit.size + sole - gamesSole;
        put[kHips] = Now(kHips) * fit.size + up + Vector{0, 0, longer};
        isPut[kHips] = true;
        Place();
        for (int upper : {int(kLeftUpLeg), int(kRightUpLeg)})
            if (Games(upper + 2)) Reach({upper, upper + 1, upper + 2}, Now(upper + 2) * fit.size + up + Vector{0, 0, sole - gamesSole});
        if (fit.hands)
            for (int upper : {int(kLeftArm), int(kRightArm)})
                if (Games(upper + 2)) Reach({upper, upper + 1, upper + 2}, Now(upper + 2));
        Place();
        Finish();
    }

    void Everywhere() { for (Shape& s : shape) s = {{}, size, size}; }

    // The arm, the hand and the fingers get the lengths of the game's, so that all joints are where the game has them
    // and the hand holds the weapon in the same way. The hand as a whole is as large as the game's.
    void FitArm(int side) {
        const int at = kLeft + side * kSide, hand = at + 3, fingers = kLeftFingers + side * 15;
        auto ratio = [&](int from, int to, float usual) {
            if (!Ours(from) || !Ours(to) || !Games(from) || !Games(to)) return usual;
            const float ours = Away(RestOf(from), RestOf(to));
            return ours > 1e-5f ? std::min(std::max(Away(Now(from), Now(to)) / ours, usual * 0.6f), usual * 1.6f) : usual;
        };
        auto stretch = [&](int b, float aside) {
            if (Ours(b) && Ours(b + 1) && turned[b]) shape[b] = {Unit(RestOf(b + 1) - RestOf(b)), ratio(b, b + 1, aside), aside};
        };
        stretch(at + 1, size);
        stretch(at + 2, size);
        float palm = 0;
        int known = 0;
        for (int finger = 1; finger < 5; finger++) {
            const int b = fingers + finger * 3;
            if (Ours(hand) && Ours(b) && Games(b)) { palm += ratio(hand, b, size); known++; }
        }
        if (!known) return;
        palm /= float(known);
        shape[hand] = {{}, palm, palm};
        for (int b = fingers; b < fingers + 15; b++) {
            shape[b] = {{}, palm, palm};
            if ((b - fingers) % 3 < 2) stretch(b, palm);
            if ((b - fingers) % 3 == 0 && Ours(b) && Games(b)) { put[b] = Now(b); isPut[b] = true; }
        }
    }

    // First person: each arm begins at the shoulder of the game's, and is as long as that one.
    void RunArms() {
        auto arm = [&](auto at) { float sum = 0; for (int b : {int(kLeftArm), int(kRightArm)}) sum += Away(at(b), at(b + 1)) + Away(at(b + 1), at(b + 2)); return sum; };
        const float ours = arm([&](int b) { return RestOf(b); });
        size = ours > 0.05f ? arm([&](int b) { return Now(b); }) / ours : 1;
        if (body.rest.known) FromRest();
        else FromPlaces();
        if (fit.curl) Curl();
        Everywhere();
        for (int side = 0; side < 2; side++) FitArm(side);
        if (Games(kHips)) put[kHips] = Now(kHips);
        for (int b : {int(kLeftArm), int(kRightArm)}) { put[b] = Now(b); isPut[b] = true; }
        Place();
        for (int b : {int(kLeftArm), int(kRightArm)}) Reach({b, b + 1, b + 2}, Now(b + 2));
        Place();
        Finish();
    }

    void RunWalk(float step) {
        Start();
        Everywhere();
        const float swing = std::sin(step * 6.2831853f);
        const Affine hips = Around({0, 0, 1}, -0.06f * swing), chest = Around({0, 0, 1}, 0.1f * swing);
        Set(kHips, hips);
        Set(kSpine1, chest);
        Set(kSpine2, chest);
        Set(kNeck, {});
        Set(kHead, {});
        for (int side = 0; side < 2; side++) {
            const int at = kLeft + side * kSide;
            const float ahead = side ? swing : -swing, out = side ? 1.0f : -1.0f;  // of the leg. The arm goes the other way
            const float lift = std::max(0.0f, std::cos(step * 6.2831853f) * (side ? 1.0f : -1.0f));
            auto hang = [&](int b, const Vector& to) { Set(b, Swing(RestOf(b + 1) - RestOf(b), to)); };
            hang(at + 1, chest.Turn({out * 0.22f, -0.42f * ahead, -1}));
            hang(at + 2, chest.Turn({out * 0.1f, 0.35f - 0.5f * ahead, -1}));
            Set(at + 3, turn[at + 2]);
            Set(at + 4, Around({1, 0, 0}, 0.4f * ahead + 0.25f * lift));
            Set(at + 5, Around({1, 0, 0}, 0.4f * ahead + 0.25f * lift - 0.12f - 0.85f * lift));
            Set(at + 6, Around({1, 0, 0}, 0.2f * ahead - 0.3f * lift));
        }
        put[kHips] = RestOf(kHips);
        isPut[kHips] = true;
        Place();
        // One foot stays on the ground.
        float low = 1e9f;
        for (int foot : {int(kLeftFoot), int(kRightFoot)}) low = std::min(low, nodes[size_t(m.bones[size_t(foot)])].at.z - RestOf(foot).z);
        for (Affine& n : nodes) n.at.z -= low;
        Finish();
    }

    void Finish() {
        for (size_t i = 0; i < nodes.size(); i++) {
            const Affine& rest = m.nodes[i].rest;
            const Affine t = nodes[i];
            nodes[i] = {t.Turn(shapes[i](rest.x)), t.Turn(shapes[i](rest.y)), t.Turn(shapes[i](rest.z)), t.at};
        }
    }
};

}  // namespace

void Move(const Model& model, const Body& body, const Fit& fit, std::vector<Affine>& nodes) {
    Mover mover{model, body, fit, nodes};
    mover.Run();
}

void Walk(const Model& model, float step, std::vector<Affine>& nodes) {
    static const Body none = {};
    Mover mover{model, none, {}, nodes};
    mover.RunWalk(step);
}

}  // namespace pose

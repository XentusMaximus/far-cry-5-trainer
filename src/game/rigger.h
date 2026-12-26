#pragma once
#include <string>
#include <vector>

#include "model.h"

// Gives bones to a figure that has none: finds the joints from its shape, and ties the surface to them. It has to stand
// like a person with its arms away from the body.
namespace rigger {

using entities::Vector;

struct Point { float x, z; };

// Where the joints are, seen from the front. The figure is 1 high, its feet are at 0 and its middle is at x = 0.
struct Marks {
    enum { kNeck, kShoulder, kElbow, kWrist, kHip, kKnee, kAnkle, kCount };
    enum { kPelvis, kChest, kMiddles };
    Point sides[2][kCount];     // left (below 0) and right. The neck counts once
    Point middle[kMiddles];
    float shift = 0;            // how far the figure was moved to the side, so that its own middle is at x = 0
    int tip = 0, turn = 0;      // how often it was tipped over, and turned to the side by a quarter
    bool whole = false;         // the ones in the middle are known. Older files don't have them
    bool own = false;           // moved by the person, so they are not looked for
};

// What a figure looks like from the front, for the menu. In the same space as the marks.
struct Outline {
    struct Run { float z, from, to; };
    std::vector<Run> runs;
    float cell = 0;
};

struct Shape {
    std::vector<Vector> points;       // with +Z up and the front to +Y, as far as the file says. Changed to the space of the marks
    std::vector<uint32_t> indices;
};

struct Rig {
    Marks marks;
    Outline outline;
    model::Affine moved;                         // from the points as they came to the space of the marks
    std::vector<int> bones;                      // of model::Bone, each after its parent
    std::vector<int> parents;                    // in this list
    std::vector<Vector> places;
    struct Tie { int bone[4]; float weight[4]; };
    std::vector<Tie> ties;                       // for each point, to this list
};

// marks: with own set, they are used as they are. Otherwise only tip and turn.
bool Make(Shape& shape, const Marks& marks, Rig& out);

// Beside the model, so that they stay with it.
bool ReadMarks(const std::wstring& path, Marks& out);
bool WriteMarks(const std::wstring& path, const Marks& marks);

}  // namespace rigger

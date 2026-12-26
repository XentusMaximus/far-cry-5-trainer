#pragma once
#include <array>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include "picture.h"
#include "vector.h"

// Reads models of characters: FBX, OBJ, GLTF, GLB and VRM files.
namespace rigger { struct Rig; }

namespace model {

using entities::Vector;
using entities::Unit;  // Dot and Cross are found by their arguments

// Three axes and a place. A point p becomes x * p.x + y * p.y + z * p.z + at.
struct Affine {
    Vector x = {1, 0, 0}, y = {0, 1, 0}, z = {0, 0, 1}, at = {0, 0, 0};
    Vector Turn(const Vector& v) const { return x * v.x + y * v.y + z * v.z; }
    Vector Move(const Vector& p) const { return Turn(p) + at; }
};
Affine operator*(const Affine& a, const Affine& b);  // first b, then a
Affine Inverse(const Affine& a);

// The bones that a person has, in an order where each one comes after the one it hangs on.
enum Bone {
    kHips, kSpine, kSpine1, kSpine2, kNeck, kHead,
    kLeftShoulder, kLeftArm, kLeftForeArm, kLeftHand, kLeftUpLeg, kLeftLeg, kLeftFoot, kLeftToe,
    kRightShoulder, kRightArm, kRightForeArm, kRightHand, kRightUpLeg, kRightLeg, kRightFoot, kRightToe,
    kLeftFingers, kRightFingers = kLeftFingers + 15, kBones = kRightFingers + 15  // thumb, index, middle, ring, little: 3 bones each
};
constexpr int kLeft = kLeftShoulder, kSide = kRightShoulder - kLeftShoulder;
constexpr int kParentOf(int bone) {
    return bone == kHips ? -1 : bone <= kHead ? bone - 1
         : bone >= kLeftFingers ? ((bone - kLeftFingers) % 3 ? bone - 1 : bone < kRightFingers ? int(kLeftHand) : int(kRightHand))
         : (bone - kLeft) % kSide == 0 ? int(kSpine2) : (bone - kLeft) % kSide == 4 ? int(kHips) : bone - 1;
}

struct Vertex {
    Vector at, normal;
    float u, v;
    uint16_t joints[4];
    uint8_t weights[4];  // together 255
};

struct Material {
    int picture = -1;           // in Model::pictures
    float color[4] = {1, 1, 1, 1};
    float smoothness = 0.3f;
    float cutoff = 0;           // less alpha than this is a hole
};

struct Part { uint32_t first, count; int material; };  // of the indices

// Bones and other nodes, each after its parent.
struct Node {
    int parent = -1;
    int bone = -1;              // of the enum
    Affine rest;                // in the space of the finished model
    std::string name;
};

// What moves vertices: a node, and the way into its space.
struct Joint { int node; Affine into; };

// In meters, upright, looking along +Y with its right along +X, and as tall as its file says.
struct Model {
    std::vector<Vertex> vertices;
    std::vector<uint32_t> indices;
    std::vector<Part> parts;
    std::vector<Material> materials;
    std::vector<picture::Pixels> pictures;
    std::vector<Node> nodes;
    std::vector<Joint> joints;
    std::array<int, kBones> bones;  // the node of each, or -1
    std::shared_ptr<rigger::Rig> rig;  // when the bones were made here. Without the ties
    float sole = 0;                 // how far the lowest point is below the ankles
};

// How a model gets bones when it has none. Beside its file is one that says where the person has put them.
enum class Bones { kOwn, kMade };  // made: also when it has some

// False with the reason in "told", which is also set when something is missing that is not needed.
bool Read(IWICImagingFactory* factory, const std::wstring& path, Model& out, std::string& told, Bones bones = Bones::kOwn);
std::wstring MarksOf(const std::wstring& path);  // the file with the places of the bones
bool Knows(const std::wstring& name);  // whether the name of the file ends like one that can be read

// Which bone somebody means with a name, for example "mixamorig:LeftArm", "upperarm_r" or "Bip01 L Calf". -1: none.
int BoneNamed(const std::string& name);

}  // namespace model

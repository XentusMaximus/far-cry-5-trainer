#include "model.h"

#include <algorithm>
#include <cctype>
#include <cstring>
#include <map>
#include <set>

#include "../../third_party/cgltf/cgltf.h"
#include "../../third_party/ufbx/ufbx.h"
#include "rigger.h"

namespace model {

Affine operator*(const Affine& a, const Affine& b) { return {a.Turn(b.x), a.Turn(b.y), a.Turn(b.z), a.Move(b.at)}; }

Affine Inverse(const Affine& a) {
    const Vector yz = Cross(a.y, a.z), zx = Cross(a.z, a.x), xy = Cross(a.x, a.y);
    const float size = Dot(a.x, yz), by = std::fabs(size) > 1e-30f ? 1 / size : 0;
    Affine r = {{yz.x * by, zx.x * by, xy.x * by}, {yz.y * by, zx.y * by, xy.y * by}, {yz.z * by, zx.z * by, xy.z * by}, {}};
    r.at = r.Turn(a.at) * -1;
    return r;
}

namespace {

// ---------------------------------------------------------------- names of bones

// Splits a name into lower case words: at signs, at digits, and where a capital follows a small letter.
std::vector<std::string> Words(std::string name) {
    if (size_t colon = name.find_last_of(":|"); colon != std::string::npos) name = name.substr(colon + 1);
    std::vector<std::string> words;
    char before = 0;
    for (char c : name) {
        const bool letter = isalpha(uint8_t(c)) != 0, digit = isdigit(uint8_t(c)) != 0;
        if (letter || digit) {
            const bool fresh = !(isalpha(uint8_t(before)) || isdigit(uint8_t(before))) || (digit != (isdigit(uint8_t(before)) != 0)) || (isupper(uint8_t(c)) && islower(uint8_t(before)));
            if (fresh || words.empty()) words.emplace_back();
            words.back() += char(tolower(uint8_t(c)));
        }
        before = c;
    }
    return words;
}

struct Meaning { const char* word; int bone; };  // for the sides it is the left one
constexpr int kLowerOrWhole = 1000;              // "leg" is the lower one if there is another name for the upper one
constexpr Meaning kMeanings[] = {
    {"hips", kHips}, {"hip", kHips}, {"pelvis", kHips},
    {"spine", kSpine}, {"torso", kSpine}, {"abdomen", kSpine}, {"waist", kSpine}, {"chest", kSpine}, {"upperchest", kSpine}, {"chestupper", kSpine}, {"chestlower", kSpine}, {"abdomenupper", kSpine}, {"abdomenlower", kSpine}, {"spineupper", kSpine}, {"spinelower", kSpine},
    {"neck", kNeck}, {"necklower", kNeck}, {"head", kHead},
    {"shoulder", kLeftShoulder}, {"clavicle", kLeftShoulder}, {"collar", kLeftShoulder}, {"collarbone", kLeftShoulder},
    {"arm", kLeftArm}, {"upperarm", kLeftArm}, {"uparm", kLeftArm}, {"armupper", kLeftArm}, {"shldr", kLeftArm}, {"shldrbend", kLeftArm}, {"bicep", kLeftArm},
    {"forearm", kLeftForeArm}, {"lowerarm", kLeftForeArm}, {"lowarm", kLeftForeArm}, {"armlower", kLeftForeArm}, {"elbow", kLeftForeArm}, {"forearmbend", kLeftForeArm},
    {"hand", kLeftHand}, {"wrist", kLeftHand},
    {"upleg", kLeftUpLeg}, {"upperleg", kLeftUpLeg}, {"legupper", kLeftUpLeg}, {"thigh", kLeftUpLeg}, {"thighbend", kLeftUpLeg},
    {"leg", kLeftLeg}, {"lowerleg", kLeftLeg}, {"leglower", kLeftLeg}, {"calf", kLeftLeg}, {"shin", kLeftLeg}, {"knee", kLeftLeg}, {"lowleg", kLeftLeg},
    {"foot", kLeftFoot}, {"ankle", kLeftFoot},
    {"toe", kLeftToe}, {"toes", kLeftToe}, {"toebase", kLeftToe}, {"ball", kLeftToe}, {"football", kLeftToe}};
constexpr const char* kFingerNames[5][3] = {{"thumb", nullptr, nullptr}, {"index", "forefinger", "pointer"}, {"middle", "mid", nullptr}, {"ring", nullptr, nullptr}, {"little", "pinky", "pinkie"}};
// Words in front that only say what made the skeleton, and ones for helpers that are no bones of a person.
constexpr const char* kIgnored[] = {"bip", "valve", "biped", "j", "jbip", "c", "def", "org", "mixamorig", "character", "base", "bone", "jnt", "joint", "sk", "rig", "cc", "b", "bn", "f", "skeleton", "armature", "human", "root", "g", "main", "m", "ctrl", "sim", "bind"};
constexpr const char* kHelpers[] = {"twist", "roll", "ik", "pole", "target", "end", "nub", "sec", "adj", "aim", "tip", "helper", "fk", "metacarpal", "attach", "weapon", "prop", "slot", "socket", "offset", "corrective", "driver", "mch", "leaf", "jiggle", "share", "holder", "effector", "eye", "pad"};

bool Among(const std::string& word, const char* const* list, size_t count) {
    return std::any_of(list, list + count, [&](const char* w) { return w && word == w; });
}

struct Named { int bone = -1, side = 0, number = 0; bool exact = true; };  // side: -1 left, 1 right

Named NameMeans(const std::string& name) {
    Named out;
    std::string rest;
    int digits = 0;
    std::vector<std::string> words = Words(name);
    for (std::string& w : words) {
        if (isdigit(uint8_t(w[0]))) {
            if (!rest.empty()) { out.number = atoi(w.c_str()); digits++; }  // the one of "Bip01" is not meant
            continue;
        }
        if (w == "l" || w == "left") { if (!out.side) out.side = -1; continue; }
        if (w == "r" || w == "right") { if (!out.side) out.side = 1; continue; }
        for (const char* side : {"left", "right"}) {  // leftarm, handleft
            const size_t n = strlen(side), at = w.size() > n ? (!w.compare(0, n, side) ? 0 : !w.compare(w.size() - n, n, side) ? w.size() - n : std::string::npos) : std::string::npos;
            if (at == std::string::npos || out.side) continue;
            out.side = side[0] == 'l' ? -1 : 1;
            w.erase(at, n);
        }
        if (Among(w, kHelpers, std::size(kHelpers))) return {};
        if (Among(w, kIgnored, std::size(kIgnored)) && !(w == "base" && !rest.empty())) continue;
        rest += w;
    }
    if (rest.empty()) return {};
    // Fingers: thumb1, handindex2, indexproximal, findex01, fingerring3
    if (out.side) {
        std::string finger = rest;
        for (const char* front : {"hand", "finger"}) if (!finger.compare(0, strlen(front), front) && finger.size() > strlen(front)) finger.erase(0, strlen(front));
        int number = out.number;
        const Meaning ends[] = {{"proximal", 1}, {"intermediate", 2}, {"distal", 3}, {"finger", number}};
        for (const Meaning& e : ends) {
            const size_t n = strlen(e.word);
            if (finger.size() > n && !finger.compare(finger.size() - n, n, e.word)) { finger.erase(finger.size() - n); number = e.bone; break; }
        }
        for (int f = 0; f < 5; f++) {
            if (!Among(finger, kFingerNames[f], 3)) continue;
            if (number < 1 || number > 3 || digits > 1) return {};
            out.bone = kLeftFingers + (out.side > 0 ? 15 : 0) + f * 3 + number - 1;
            return out;
        }
    }
    for (const Meaning& m : kMeanings) {
        if (rest != m.word) continue;
        const bool sided = m.bone >= kLeftShoulder;
        if (sided != (out.side != 0)) return {};
        out.bone = m.bone + (out.side > 0 ? kSide : 0);
        out.exact = rest != "leg" && rest != "shoulder";
        return out;
    }
    return {};
}

// ---------------------------------------------------------------- the file as it is read

struct Skin {
    std::vector<int> nodes;
    std::vector<Affine> into;  // from the mesh to the bone when it was attached
};

struct Mesh {
    int skin = -1, node = -1;
    uint32_t first = 0, count = 0;  // vertices
};

struct Raw {
    Model& out;
    std::vector<Affine> now;    // where the nodes are in the file
    std::vector<Skin> skins;
    std::vector<Mesh> meshes;
    std::array<int, kBones> given;  // bones that the file itself names
    std::vector<std::string> missingPictures;
    Affine upright = {{-1, 0, 0}, {0, 0, 1}, {0, 1, 0}, {}};  // from the file's axes to +Z up and the front to +Y
    explicit Raw(Model& m) : out(m) { given.fill(-1); }
};

constexpr size_t kMostTriangles = 10000000;
constexpr int64_t kLargest = 2000ll << 20;  // of a file

struct Folder {
    IWICImagingFactory* factory;
    std::wstring at;  // with \ at the end
};

bool AddPicture(const Folder& folder, const void* data, size_t size, Model& out) {
    picture::Pixels p;
    if (!data || !size) return false;
    if (!picture::ReadFrom(folder.factory, data, size, 2048, p) && !picture::ReadTga(data, size, p)) return false;
    out.pictures.push_back(std::move(p));
    return true;
}

// What is left of a picture's name without its type, signs and the case. People and web sites change those: a texture
// that the model calls "Skin 1.tga" can lie there as "skin_1.tga.png".
std::string Loose(std::string name) {
    for (char& c : name) c = char(tolower(uint8_t(c)));
    for (bool again = true; again;) {
        again = false;
        for (const char* end : {".png", ".jpg", ".jpeg", ".tga", ".bmp", ".dds", ".tif", ".tiff", ".psd", ".webp", ".gif", ".exr"}) {
            const size_t n = strlen(end);
            if (name.size() > n && !name.compare(name.size() - n, n, end)) { name.resize(name.size() - n); again = true; }
        }
    }
    name.erase(std::remove_if(name.begin(), name.end(), [](char c) { return uint8_t(c) < 128 && !isalnum(uint8_t(c)); }), name.end());
    return name;
}

const wchar_t* const kPictureFolders[] = {L"", L"textures\\", L"tex\\", L"source\\", L"maps\\", L"..\\textures\\"};

// Looks for a picture beside the model, wherever the one who made it had it.
bool FindPicture(const Folder& folder, std::string name, const std::wstring& model, Model& out) {
    std::vector<uint8_t> bytes;
    std::replace(name.begin(), name.end(), '/', '\\');
    std::string last = name.substr(name.find_last_of('\\') + 1);
    if (last.empty()) return false;
    std::vector<std::wstring> dirs(std::begin(kPictureFolders), std::end(kPictureFolders)), places;
    dirs.push_back(model + L".fbm\\");
    dirs.push_back(model + L"\\");
    if (name.find(':') == std::string::npos && name[0] != '\\' && name.find("..") == std::string::npos) places.push_back(picture::Wide(name));
    const std::wstring file = picture::Wide(last);
    if (file.find_first_of(L":*?") == std::wstring::npos) for (const std::wstring& dir : dirs) places.push_back(dir + file);
    for (const std::wstring& place : places)
        if (picture::Contents(folder.at + place, bytes) && AddPicture(folder, bytes.data(), bytes.size(), out)) return true;
    const std::string loose = Loose(last);
    if (loose.empty()) return false;
    for (const std::wstring& dir : dirs) {
        WIN32_FIND_DATAW data;
        HANDLE h = FindFirstFileW((folder.at + dir + L"*").c_str(), &data);
        if (h == INVALID_HANDLE_VALUE) continue;
        bool found = false;
        do {
            if (data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY || Knows(data.cFileName) || Loose(picture::Narrow(data.cFileName)) != loose) continue;
            found = picture::Contents(folder.at + dir + data.cFileName, bytes) && AddPicture(folder, bytes.data(), bytes.size(), out);
        } while (!found && FindNextFileW(h, &data));
        FindClose(h);
        if (found) return true;
    }
    return false;
}

// For a material whose texture is not there or not named in the file: a picture that is called like the material.
bool FindFor(const Folder& folder, const std::string& material, const std::wstring& model, Model& out) {
    if (Loose(material).size() < 3) return false;
    for (const char* end : {"", "_diffuse", "_basecolor", "_base_color", "_albedo", "_color", "_diff", "_d", "_txtr"})
        if (FindPicture(folder, material + end, model, out)) return true;
    return false;
}

// Keeps the four strongest bones of a vertex.
void SetWeights(Vertex& v, std::vector<std::pair<float, int>>& weights) {
    std::sort(weights.begin(), weights.end(), [](auto& a, auto& b) { return a.first > b.first; });
    if (weights.size() > 4) weights.resize(4);
    float sum = 0;
    for (auto& w : weights) sum += w.first;
    memset(v.joints, 0, sizeof(v.joints));
    memset(v.weights, 0, sizeof(v.weights));
    int left = 255;
    for (size_t i = 0; i < weights.size() && sum > 0; i++) {
        const int part = std::min(left, int(weights[i].first / sum * 255 + 0.5f));
        v.joints[i] = uint16_t(weights[i].second);
        v.weights[i] = uint8_t(part);
        left -= part;
    }
    v.weights[0] = uint8_t(v.weights[0] + left);
}

// ---------------------------------------------------------------- FBX and OBJ

Vector From(const ufbx_vec3& v) { return {float(v.x), float(v.y), float(v.z)}; }
Affine From(const ufbx_matrix& m) { return {From(m.cols[0]), From(m.cols[1]), From(m.cols[2]), From(m.cols[3])}; }

bool ReadFbx(const Folder& folder, const std::wstring& name, const std::vector<uint8_t>& bytes, Raw& raw, std::string& told) {
    Model& out = raw.out;
    ufbx_load_opts opts = {};
    opts.geometry_transform_handling = UFBX_GEOMETRY_TRANSFORM_HANDLING_MODIFY_GEOMETRY;
    opts.generate_missing_normals = true;
    opts.ignore_missing_external_files = true;
    opts.evaluate_skinning = false;
    const std::string utf8 = picture::Narrow(folder.at + name);
    opts.filename = {utf8.data(), utf8.size()};
    opts.temp_allocator.memory_limit = opts.result_allocator.memory_limit = size_t(2) << 30;
    ufbx_error error;
    ufbx_scene* scene = ufbx_load_memory(bytes.data(), bytes.size(), &opts, &error);
    if (!scene) {
        told = "This file can't be read: " + std::string(error.description.data, error.description.length);
        return false;
    }
    for (size_t i = 0; i < scene->nodes.count; i++) {  // sorted by depth
        const ufbx_node* n = scene->nodes.data[i];
        Node node;
        node.parent = n->parent ? int(n->parent->typed_id) : -1;
        node.name.assign(n->name.data, n->name.length);
        out.nodes.push_back(node);
        raw.now.push_back(From(n->node_to_world));
    }
    if (const auto up = scene->settings.axes.up; up == UFBX_COORDINATE_AXIS_POSITIVE_Z) raw.upright = {{-1, 0, 0}, {0, -1, 0}, {0, 0, 1}, {}};
    std::map<const ufbx_texture*, int> pictures;
    const std::wstring beside = name.substr(0, name.find_last_of(L'.'));
    for (size_t i = 0; i < scene->materials.count; i++) {
        const ufbx_material* m = scene->materials.data[i];
        const std::string called(m->name.data, m->name.length);
        Material material;
        const ufbx_material_map& color = m->pbr.base_color.has_value || m->pbr.base_color.texture ? m->pbr.base_color : m->fbx.diffuse_color;
        const ufbx_texture* t = color.texture_enabled && color.texture ? color.texture : m->fbx.diffuse_color.texture;
        if (t && t->file_textures.count) t = t->file_textures.data[0];
        if (color.has_value && !t) for (int c = 0; c < 3; c++) material.color[c] = float((&color.value_vec4.x)[c]);
        if (t) {
            auto known = pictures.find(t);
            if (known == pictures.end()) {
                int index = int(out.pictures.size());
                const ufbx_string file = t->relative_filename.length ? t->relative_filename : t->filename;
                if (!AddPicture(folder, t->content.data, t->content.size, out) && !FindPicture(folder, std::string(file.data, file.length), beside, out) && !FindFor(folder, called, beside, out)) {
                    index = -1;
                    const std::string whole(file.data, file.length);
                    raw.missingPictures.push_back(whole.substr(whole.find_last_of("/\\") + 1));
                }
                known = pictures.emplace(t, index).first;
            }
            material.picture = known->second;
        } else if (FindFor(folder, called, beside, out)) {
            material.picture = int(out.pictures.size()) - 1;
            for (float& c : material.color) c = 1;
        }
        if (material.picture >= 0 && out.pictures[size_t(material.picture)].alpha) material.cutoff = 0.4f;
        out.materials.push_back(material);
    }
    std::map<const ufbx_skin_deformer*, int> skins;
    std::vector<uint32_t> triangles;
    size_t total = 0;
    for (size_t i = 0; i < scene->nodes.count; i++) {
        const ufbx_node* n = scene->nodes.data[i];
        const ufbx_mesh* mesh = n->mesh;
        if (!mesh || !n->visible || !mesh->num_triangles) continue;
        total += mesh->num_triangles;
        if (total > kMostTriangles) { ufbx_free_scene(scene); told = "This model has too many triangles. 10 million is the most."; return false; }
        const ufbx_skin_deformer* skin = mesh->skin_deformers.count ? mesh->skin_deformers.data[0] : nullptr;
        if (skin && !skins.count(skin)) {
            Skin s;
            for (size_t c = 0; c < skin->clusters.count; c++) {
                const ufbx_skin_cluster* cluster = skin->clusters.data[c];
                s.nodes.push_back(cluster->bone_node ? int(cluster->bone_node->typed_id) : 0);
                s.into.push_back(From(cluster->geometry_to_bone));
            }
            skins[skin] = int(raw.skins.size());
            raw.skins.push_back(s);
        }
        Mesh record;
        record.skin = skin ? skins[skin] : -1;
        record.node = int(n->typed_id);
        record.first = uint32_t(out.vertices.size());
        triangles.resize(mesh->max_face_triangles * 3);
        std::vector<Vertex> corners;
        std::vector<std::pair<float, int>> weights;
        const Affine flat = From(n->geometry_to_node);
        for (size_t p = 0; p < mesh->material_parts.count; p++) {
            const ufbx_mesh_part& part = mesh->material_parts.data[p];
            if (!part.num_triangles) continue;
            corners.clear();
            for (size_t f = 0; f < part.num_faces; f++) {
                const uint32_t count = ufbx_triangulate_face(triangles.data(), triangles.size(), mesh, mesh->faces.data[part.face_indices.data[f]]);
                for (uint32_t k = 0; k < count * 3; k++) {
                    const uint32_t at = triangles[k];
                    Vertex v;
                    memset(&v, 0, sizeof(v));  // compared as bytes below
                    v.at = From(ufbx_get_vertex_vec3(&mesh->vertex_position, at));
                    if (mesh->vertex_normal.exists) v.normal = Unit(From(ufbx_get_vertex_vec3(&mesh->vertex_normal, at)));
                    if (!skin) { v.at = flat.Move(v.at); v.normal = Unit(flat.Turn(v.normal)); }
                    if (mesh->vertex_uv.exists) {
                        const ufbx_vec2 uv = ufbx_get_vertex_vec2(&mesh->vertex_uv, at);
                        v.u = float(uv.x);
                        v.v = 1 - float(uv.y);
                    }
                    const uint32_t vertex = mesh->vertex_indices.data[at];
                    weights.clear();
                    if (skin && vertex < skin->vertices.count) {
                        const ufbx_skin_vertex& sv = skin->vertices.data[vertex];
                        for (uint32_t w = 0; w < sv.num_weights; w++) {
                            const ufbx_skin_weight& sw = skin->weights.data[sv.weight_begin + w];
                            weights.push_back({float(sw.weight), int(sw.cluster_index)});
                        }
                    }
                    SetWeights(v, weights);
                    corners.push_back(v);
                }
            }
            std::vector<uint32_t> indices(corners.size());
            ufbx_vertex_stream stream = {corners.data(), corners.size(), sizeof(Vertex)};
            const size_t unique = ufbx_generate_indices(&stream, 1, indices.data(), indices.size(), nullptr, nullptr);
            const uint32_t base = uint32_t(out.vertices.size());
            const ufbx_material* m = p < n->materials.count ? n->materials.data[p] : p < mesh->materials.count ? mesh->materials.data[p] : nullptr;
            out.parts.push_back({uint32_t(out.indices.size()), uint32_t(indices.size()), m ? int(m->typed_id) : -1});
            for (uint32_t index : indices) out.indices.push_back(base + index);
            out.vertices.insert(out.vertices.end(), corners.begin(), corners.begin() + ptrdiff_t(unique));
        }
        record.count = uint32_t(out.vertices.size()) - record.first;
        raw.meshes.push_back(record);
    }
    ufbx_free_scene(scene);
    return true;
}

// ---------------------------------------------------------------- GLTF, GLB and VRM

cgltf_result ReadWide(const cgltf_memory_options*, const cgltf_file_options*, const char* path, cgltf_size* size, void** data) {
    std::vector<uint8_t> bytes;
    if (!picture::Contents(picture::Wide(path), bytes, kLargest) || (*size && bytes.size() < *size)) return cgltf_result_file_not_found;
    *data = malloc(bytes.size());
    if (!*data) return cgltf_result_out_of_memory;
    memcpy(*data, bytes.data(), bytes.size());
    if (!*size) *size = bytes.size();
    return cgltf_result_success;
}
void FreeRead(const cgltf_memory_options*, const cgltf_file_options*, void* data, cgltf_size) { free(data); }

Affine From(const float* m) { return {{m[0], m[1], m[2]}, {m[4], m[5], m[6]}, {m[8], m[9], m[10]}, {m[12], m[13], m[14]}}; }

// VRM files say themselves which bone is which, as {"hips": {"node": 3}} or [{"bone": "hips", "node": 3}].
void ReadVrm(const char* json, size_t count, std::array<int, kBones>& given) {
    static const char* const kNames[] = {"hips", "spine", "chest", "upperChest", "neck", "head"};
    static const char* const kSides[] = {"Shoulder", "UpperArm", "LowerArm", "Hand", "UpperLeg", "LowerLeg", "Foot", "Toes"};
    static const char* const kFingers[] = {"Thumb", "Index", "Middle", "Ring", "Little"};
    static const char* const kPieces[] = {"Proximal", "Intermediate", "Distal"}, * const kThumb[] = {"Metacarpal", "Proximal", "Distal"};
    const char* bones = strstr(json, "\"humanBones\"");
    if (!bones) return;
    const bool old = strcspn(bones, "[") < strcspn(bones, "{");
    const bool metacarpal = strstr(bones, "ThumbMetacarpal") != nullptr;
    auto find = [&](const std::string& name, int bone) {
        const char* at = strstr(bones, ("\"" + name + "\"").c_str());
        if (!at) return;
        const char *from = at, *to = at;
        if (old) {  // the object around the name
            while (from > bones && *from != '{') from--;
        }
        while (*to && *to != '}') to++;
        const char* node = std::search(from, to, "\"node\"", "\"node\"" + 6);
        if (node == to) return;
        const int index = atoi(node + 6 + strspn(node + 6, " \t\r\n:"));
        if (index >= 0 && size_t(index) < count) given[size_t(bone)] = index;
    };
    for (int i = 0; i < 6; i++) find(kNames[i], i);
    for (int side = 0; side < 2; side++) {
        const std::string front = side ? "right" : "left";
        for (int i = 0; i < 8; i++) find(front + kSides[i], kLeft + side * kSide + i);
        for (int f = 0; f < 5; f++)
            for (int i = 0; i < 3; i++) find(front + kFingers[f] + (f || !metacarpal ? kPieces : kThumb)[i], kLeftFingers + side * 15 + f * 3 + i);
    }
}

bool ReadGltf(const Folder& folder, const std::wstring& name, const std::vector<uint8_t>& bytes, Raw& raw, std::string& told) {
    Model& out = raw.out;
    cgltf_options options = {};
    options.file.read = ReadWide;
    options.file.release = FreeRead;
    cgltf_data* data = nullptr;
    if (cgltf_parse(&options, bytes.data(), bytes.size(), &data) != cgltf_result_success) { told = "This file can't be read. It may be damaged."; return false; }
    struct Free { cgltf_data* d; ~Free() { cgltf_free(d); } } free{data};
    for (size_t i = 0; i < data->extensions_required_count; i++)
        if (strstr(data->extensions_required[i], "compression")) {
            told = "This file is compressed (" + std::string(data->extensions_required[i]) + "), which does not work. Import it into Blender and export it again without compression.";
            return false;
        }
    if (cgltf_load_buffers(&options, data, picture::Narrow(folder.at + name).c_str()) != cgltf_result_success) { told = "A .bin file that belongs to this model is missing. It has to be in the same folder."; return false; }
    if (cgltf_validate(data) != cgltf_result_success) { told = "This file is damaged."; return false; }

    // Parents first.
    std::vector<int> number(data->nodes_count, -1);
    std::vector<const cgltf_node*> order;
    for (size_t i = 0; i < data->nodes_count; i++) if (!data->nodes[i].parent) order.push_back(&data->nodes[i]);
    for (size_t i = 0; i < order.size() && order.size() <= data->nodes_count; i++)
        for (size_t c = 0; c < order[i]->children_count; c++) order.push_back(order[i]->children[c]);
    if (order.size() != data->nodes_count) { told = "This file is damaged."; return false; }
    for (size_t i = 0; i < order.size(); i++) number[size_t(order[i] - data->nodes)] = int(i);
    auto numbered = [&](const cgltf_node* n) { return n ? number[size_t(n - data->nodes)] : -1; };
    for (const cgltf_node* n : order) {
        Node node;
        node.parent = numbered(n->parent);
        node.name = n->name ? n->name : "";
        out.nodes.push_back(node);
        float m[16];
        cgltf_node_transform_world(n, m);
        raw.now.push_back(From(m));
    }
    for (size_t i = 0; i < data->data_extensions_count; i++) {
        const cgltf_extension& e = data->data_extensions[i];
        if (!e.name || !e.data || (strcmp(e.name, "VRM") && strcmp(e.name, "VRMC_vrm"))) continue;
        ReadVrm(e.data, data->nodes_count, raw.given);
        for (int& g : raw.given) if (g >= 0) g = number[size_t(g)];
    }

    std::map<const cgltf_image*, int> pictures;
    for (size_t i = 0; i < data->materials_count; i++) {
        const cgltf_material& m = data->materials[i];
        Material material;
        const cgltf_texture_view* view = nullptr;
        if (m.has_pbr_metallic_roughness) {
            view = &m.pbr_metallic_roughness.base_color_texture;
            memcpy(material.color, m.pbr_metallic_roughness.base_color_factor, sizeof(material.color));
            if (!m.pbr_metallic_roughness.metallic_roughness_texture.texture) material.smoothness = std::min(1 - m.pbr_metallic_roughness.roughness_factor, 0.8f);
        } else if (m.has_pbr_specular_glossiness) {
            view = &m.pbr_specular_glossiness.diffuse_texture;
            memcpy(material.color, m.pbr_specular_glossiness.diffuse_factor, sizeof(material.color));
        }
        for (int c = 0; c < 3; c++) material.color[c] = std::sqrt(std::max(material.color[c], 0.0f));  // as sRGB, about
        const cgltf_texture* t = view ? view->texture : nullptr;
        const cgltf_image* image = t ? (t->image ? t->image : t->has_webp ? t->webp_image : nullptr) : nullptr;
        if (t && !image) raw.missingPictures.push_back("one without a name");
        if (image) {
            auto known = pictures.find(image);
            if (known == pictures.end()) {
                int index = int(out.pictures.size());
                bool ok = false;
                if (image->buffer_view) {
                    ok = AddPicture(folder, cgltf_buffer_view_data(image->buffer_view), image->buffer_view->size, out);
                } else if (image->uri && !strncmp(image->uri, "data:", 5)) {
                    const char* start = strstr(image->uri, ";base64,");
                    void* decoded = nullptr;
                    if (start) {
                        start += 8;
                        size_t length = strlen(start);
                        while (length && start[length - 1] == '=') length--;
                        const size_t size = length * 3 / 4;
                        if (cgltf_load_buffer_base64(&options, size, start, &decoded) == cgltf_result_success) ok = AddPicture(folder, decoded, size, out);
                        ::free(decoded);
                    }
                } else if (image->uri) {
                    std::string uri = image->uri;
                    cgltf_decode_uri(&uri[0]);
                    ok = FindPicture(folder, uri.c_str(), name.substr(0, name.find_last_of(L'.')), out);
                }
                if (!ok) {
                    index = -1;
                    const std::string whole = image->uri && strncmp(image->uri, "data:", 5) ? image->uri : image->name ? image->name : "one inside of the file";
                    raw.missingPictures.push_back(whole.substr(whole.find_last_of("/\\") + 1));
                }
                known = pictures.emplace(image, index).first;
            }
            material.picture = known->second;
        }
        if (m.alpha_mode == cgltf_alpha_mode_mask) material.cutoff = std::max(m.alpha_cutoff, 0.01f);
        if (m.alpha_mode == cgltf_alpha_mode_blend) material.cutoff = 0.5f;
        out.materials.push_back(material);
    }

    for (size_t i = 0; i < data->skins_count; i++) {
        const cgltf_skin& s = data->skins[i];
        Skin skin;
        for (size_t j = 0; j < s.joints_count; j++) {
            float m[16] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
            if (s.inverse_bind_matrices) cgltf_accessor_read_float(s.inverse_bind_matrices, j, m, 16);
            skin.nodes.push_back(numbered(s.joints[j]));
            skin.into.push_back(From(m));
        }
        raw.skins.push_back(skin);
    }
    size_t total = 0;
    std::vector<std::pair<float, int>> weights;
    for (const cgltf_node* n : order) {
        if (!n->mesh) continue;
        Mesh record;
        record.skin = n->skin ? int(n->skin - data->skins) : -1;
        record.node = numbered(n);
        record.first = uint32_t(out.vertices.size());
        for (size_t p = 0; p < n->mesh->primitives_count; p++) {
            const cgltf_primitive& part = n->mesh->primitives[p];
            const cgltf_accessor *at = nullptr, *normal = nullptr, *uv = nullptr, *joints[2] = {}, *weight[2] = {};
            int wanted = 0;  // the set of texture coordinates that the picture is made for
            if (const cgltf_material* m = part.material)
                wanted = m->has_pbr_metallic_roughness ? m->pbr_metallic_roughness.base_color_texture.texcoord : m->has_pbr_specular_glossiness ? m->pbr_specular_glossiness.diffuse_texture.texcoord : 0;
            for (size_t a = 0; a < part.attributes_count; a++) {
                const cgltf_attribute& t = part.attributes[a];
                if (t.type == cgltf_attribute_type_position) at = t.data;
                if (t.type == cgltf_attribute_type_normal) normal = t.data;
                if (t.type == cgltf_attribute_type_texcoord && (t.index == wanted || (!uv && t.index == 0))) uv = t.data;
                if (t.type == cgltf_attribute_type_joints && t.index < 2) joints[t.index] = t.data;
                if (t.type == cgltf_attribute_type_weights && t.index < 2) weight[t.index] = t.data;
            }
            if (!at || part.type != cgltf_primitive_type_triangles) continue;
            const size_t count = part.indices ? part.indices->count : at->count;
            total += count / 3;
            if (total > kMostTriangles) { told = "This model has too many triangles. 10 million is the most."; return false; }
            const uint32_t base = uint32_t(out.vertices.size()), first = uint32_t(out.indices.size());
            for (size_t i = 0; i < at->count; i++) {
                Vertex v = {};
                float f[4] = {};
                cgltf_accessor_read_float(at, i, f, 3);
                v.at = {f[0], f[1], f[2]};
                if (normal && cgltf_accessor_read_float(normal, i, f, 3)) v.normal = Unit({f[0], f[1], f[2]});
                if (uv && cgltf_accessor_read_float(uv, i, f, 2)) { v.u = f[0]; v.v = f[1]; }
                weights.clear();
                for (int k = 0; k < 2 && record.skin >= 0; k++) {
                    if (!joints[k] || !weight[k]) continue;
                    cgltf_uint which[4] = {};
                    cgltf_accessor_read_uint(joints[k], i, which, 4);
                    cgltf_accessor_read_float(weight[k], i, f, 4);
                    for (int c = 0; c < 4; c++)
                        if (f[c] > 0 && which[c] < raw.skins[size_t(record.skin)].nodes.size()) weights.push_back({f[c], int(which[c])});
                }
                SetWeights(v, weights);
                out.vertices.push_back(v);
            }
            for (size_t i = 0; i < count - count % 3; i++) {
                const size_t index = part.indices ? cgltf_accessor_read_index(part.indices, i) : i;
                out.indices.push_back(base + uint32_t(index < at->count ? index : 0));
            }
            if (!normal) {
                for (size_t i = first; i + 2 < out.indices.size(); i += 3) {
                    Vertex* v[3] = {&out.vertices[out.indices[i]], &out.vertices[out.indices[i + 1]], &out.vertices[out.indices[i + 2]]};
                    const Vector face = Cross(v[1]->at - v[0]->at, v[2]->at - v[0]->at);
                    for (Vertex* c : v) c->normal = c->normal + face;
                }
                for (size_t i = base; i < out.vertices.size(); i++) out.vertices[i].normal = Unit(out.vertices[i].normal);
            }
            out.parts.push_back({first, uint32_t(out.indices.size()) - first, part.material ? int(part.material - data->materials) : -1});
        }
        record.count = uint32_t(out.vertices.size()) - record.first;
        if (record.count) raw.meshes.push_back(record);
    }
    return true;
}

// ---------------------------------------------------------------- making it one upright model

bool HangsOn(const std::vector<Node>& nodes, int node, int on) {
    for (int n = node; n >= 0; n = nodes[size_t(n)].parent) if (n == on) return true;
    return false;
}

// Each node after its parent again.
void Sort(Raw& raw) {
    Model& out = raw.out;
    std::vector<int> order, number(out.nodes.size(), -1);
    std::vector<Node> nodes;
    std::vector<Affine> now;
    while (order.size() < out.nodes.size()) {
        const size_t before = order.size();
        for (size_t i = 0; i < out.nodes.size(); i++) {
            const int parent = out.nodes[i].parent;
            if (number[i] >= 0 || (parent >= 0 && number[size_t(parent)] < 0)) continue;
            number[i] = int(order.size());
            order.push_back(int(i));
        }
        if (order.size() == before) return;  // can't be, they would hang on each other
    }
    for (int i : order) {
        nodes.push_back(out.nodes[size_t(i)]);
        if (nodes.back().parent >= 0) nodes.back().parent = number[size_t(nodes.back().parent)];
        now.push_back(raw.now[size_t(i)]);
    }
    out.nodes.swap(nodes);
    raw.now.swap(now);
    for (Skin& s : raw.skins) for (int& n : s.nodes) n = number[size_t(n)];
    for (Mesh& m : raw.meshes) if (m.node >= 0) m.node = number[size_t(m.node)];
    for (int& b : out.bones) if (b >= 0) b = number[size_t(b)];
    for (int& b : raw.given) if (b >= 0) b = number[size_t(b)];
}

// In some files a forearm hangs beside the upper arm and only a rule of the program that made it keeps them together.
bool HangUp(Raw& raw, int end, int on) {
    std::vector<Node>& nodes = raw.out.nodes;
    const int upper = raw.out.bones[size_t(on)], hips = raw.out.bones[kHips];
    int top = raw.out.bones[size_t(end)];
    while (top >= 0 && !(nodes[size_t(top)].parent >= 0 && HangsOn(nodes, upper, nodes[size_t(top)].parent))) top = nodes[size_t(top)].parent;
    if (top < 0 || HangsOn(nodes, upper, top) || !HangsOn(nodes, nodes[size_t(top)].parent, hips)) return false;
    nodes[size_t(top)].parent = upper;
    Sort(raw);
    return true;
}

const char* BoneText(int bone) {
    static const char* const kText[] = {"hips", "spine", "spine", "spine", "neck", "head"};
    static const char* const kSides[2][8] = {{"left shoulder", "left upper arm", "left forearm", "left hand", "left thigh", "left shin", "left foot", "left toes"},
                                             {"right shoulder", "right upper arm", "right forearm", "right hand", "right thigh", "right shin", "right foot", "right toes"}};
    return bone < kLeft ? kText[bone] : bone < kLeftFingers ? kSides[(bone - kLeft) / kSide][(bone - kLeft) % kSide] : "finger";
}

// The Rigify skeleton of Blender. Its bones that move the surface (DEF-) hang on helpers that Blender keeps in place by
// rules, which are not in the file. So they are put on each other here, and the helpers (ORG-) on them.
void FindRigify(Raw& raw) {
    Model& out = raw.out;
    std::map<std::string, int> known;
    for (size_t i = 0; i < out.nodes.size(); i++) {
        std::string name = out.nodes[i].name;
        for (char& c : name) c = c == '.' ? '_' : char(tolower(uint8_t(c)));
        known.emplace(name, int(i));
    }
    auto find = [&](const std::string& name) { const auto at = known.find(name); return at == known.end() ? -1 : at->second; };
    std::vector<int> back;  // from the hips to the head
    for (int i = 0; i < 20; i++) {
        char name[32];
        snprintf(name, sizeof(name), i ? "def-spine_%03d" : "def-spine", i);
        if (find(name) < 0) break;
        back.push_back(find(name));
    }
    if (back.size() < 5) return;
    std::array<int, kBones> given;
    given.fill(-1);
    const int last = int(back.size()) - 1;
    int chest = std::min(3, last - 2);  // the one that the shoulders hang on
    static const char* const kParts[] = {"shoulder", "upper_arm", "forearm", "hand", "thigh", "shin", "foot", "toe"};
    for (int side = 0; side < 2; side++) {
        const std::string end = side ? "_r" : "_l";
        for (int i = 0; i < 8; i++) {
            const int n = given[size_t(kLeft + side * kSide + i)] = find(std::string("def-") + kParts[i] + end);
            if (n < 0 && i != 0 && i != 7) return;
        }
        static const char* const kFingers[] = {"thumb", "f_index", "f_middle", "f_ring", "f_pinky"};
        for (int f = 0; f < 5; f++)
            for (int i = 0; i < 3; i++) given[size_t(kLeftFingers + side * 15 + f * 3 + i)] = find(std::string("def-") + kFingers[f] + "_0" + char('1' + i) + end);
    }
    for (int i = 1, found = 0; i < last - 1; i++) {
        char name[32];
        snprintf(name, sizeof(name), "org-spine_%03d", i);
        const int arm = given[size_t(kLeft + 1)], org = find(name);
        if ((org >= 0 && HangsOn(out.nodes, arm, org)) || HangsOn(out.nodes, arm, back[size_t(i)])) found = chest = i;
        else if (found) break;
    }
    given[kHips] = back[0];
    given[kSpine] = back[1];
    given[kSpine1] = back[size_t(chest + 1) / 2];
    given[kSpine2] = back[size_t(chest)];
    given[kNeck] = back[size_t(chest + 1)];
    given[kHead] = back[size_t(last)];
    if (given[kSpine1] == given[kSpine]) given[kSpine] = -1;
    auto hang = [&](int node, int on) {
        if (node < 0 || on < 0 || node == on || HangsOn(out.nodes, node, on) || HangsOn(out.nodes, on, node)) return;
        out.nodes[size_t(node)].parent = on;
    };
    // The back first, as everything else hangs on it. Something above it can only be a helper.
    out.nodes[size_t(back[0])].parent = -1;
    for (size_t i = 1; i < back.size(); i++) hang(back[i], back[i - 1]);
    for (int b = kLeft; b < kBones; b++) {
        int on = kParentOf(b);
        while (on > kHips && given[size_t(on)] < 0) on = kParentOf(on);
        hang(given[size_t(b)], given[size_t(on)]);
    }
    for (const auto& [name, n] : known) if (!name.compare(0, 4, "org-")) hang(n, find("def-" + name.substr(4)));
    raw.given = given;
    Sort(raw);
}

bool FindBones(Raw& raw, std::string& told) {
    if (raw.given[kHips] < 0) FindRigify(raw);
    Model& out = raw.out;
    std::vector<int> used(out.nodes.size(), 2);  // 0: moves the surface, 1: could, as a mesh knows it, 2: neither
    for (const Skin& s : raw.skins) for (int n : s.nodes) used[size_t(n)] = 1;
    for (const Mesh& m : raw.meshes)
        for (uint32_t i = m.first; m.skin >= 0 && i < m.first + m.count; i++)
            for (int k = 0; k < 4; k++) {
                const auto& nodes = raw.skins[size_t(m.skin)].nodes;
                if (out.vertices[i].weights[k] && out.vertices[i].joints[k] < nodes.size()) used[size_t(nodes[out.vertices[i].joints[k]])] = 0;
            }
    out.bones = raw.given;
    std::vector<int> spine;
    if (out.bones[kHips] < 0) {
        // Of several nodes with the same meaning, bones that move something come first, then the first in the tree.
        // What somebody pulls at to pose it comes last.
        std::array<int, kBones> loose;
        loose.fill(-1);
        auto isHandle = [&](size_t i) {
            const std::vector<std::string> words = Words(out.nodes[i].name);
            return std::any_of(words.begin(), words.end(), [](const std::string& w) { return w == "ctrl" || w == "control" || w == "pull" || w == "con"; });
        };
        for (int pass = 0; pass < 6; pass++)
            for (size_t i = 0; i < out.nodes.size(); i++) {
                if (used[i] != pass % 3 || isHandle(i) != (pass > 2)) continue;
                const Named n = NameMeans(out.nodes[i].name);
                if (n.bone < 0 || n.bone == kSpine) continue;
                int& place = (n.exact ? out.bones : loose)[size_t(n.bone)];
                if (place < 0) place = int(i);
            }
        // Some have a bone for bending and one for twisting on another one with the same meaning. That one moves both.
        for (int& b : out.bones)
            while (b >= 0 && out.nodes[size_t(b)].parent >= 0) {
                const Named n = NameMeans(out.nodes[size_t(b)].name), on = NameMeans(out.nodes[size_t(out.nodes[size_t(b)].parent)].name);
                if (on.bone != n.bone || !on.exact || isHandle(size_t(out.nodes[size_t(b)].parent))) break;
                b = out.nodes[size_t(b)].parent;
            }
        for (int side = 0; side < 2; side++) {
            const int at = kLeft + side * kSide;
            auto take = [&](int bone, int from) { if (out.bones[size_t(bone)] < 0) { out.bones[size_t(bone)] = loose[size_t(from)]; loose[size_t(from)] = -1; } };
            if (out.bones[size_t(at + 4)] < 0 && out.bones[size_t(at + 5)] >= 0) take(at + 4, at + 5);  // "leg" and "knee"
            take(at + 5, at + 5);
            if (out.bones[size_t(at + 1)] < 0) take(at + 1, at);  // "shoulder" and "elbow"
            take(at, at);
        }
    }
    std::set<std::string> missing;
    for (int b : {int(kHips), int(kHead)}) if (out.bones[size_t(b)] < 0) missing.insert(BoneText(b));
    for (int side = 0; side < 2; side++)
        for (int i : {1, 2, 3, 4, 5, 6}) if (out.bones[size_t(kLeft + side * kSide + i)] < 0) missing.insert(BoneText(kLeft + side * kSide + i));
    if (!missing.empty()) {
        if (raw.skins.empty()) { told = "This model has no bones, so it can't move. Upload it to mixamo.com, which adds them for free, and download it from there as FBX."; return false; }
        told = "Its bones have names that are not known. Not found: ";
        size_t n = 0;
        for (const std::string& m : missing) {
            if (n++ == 4) { told += " and more"; break; }
            told += (n > 1 ? ", " : "") + m;
        }
        told += ". Upload it to mixamo.com, which gives it new bones, and download it from there as FBX.";
        return false;
    }
    // In some files the back hangs beside the hips, both on a helper.
    if (!HangsOn(out.nodes, out.bones[kHead], out.bones[kHips])) {
        int low = out.bones[kHead];
        while (out.nodes[size_t(low)].parent >= 0 && !HangsOn(out.nodes, out.bones[kHips], out.nodes[size_t(low)].parent)) low = out.nodes[size_t(low)].parent;
        if (out.nodes[size_t(low)].parent >= 0 && !HangsOn(out.nodes, out.bones[kHips], low)) {
            out.nodes[size_t(low)].parent = out.bones[kHips];
            Sort(raw);
        }
    }
    // The back: up to three bones between the hips and the neck, spread evenly.
    for (int b : {int(kSpine), int(kSpine1), int(kSpine2)}) if (raw.given[kHips] >= 0 && out.bones[size_t(b)] >= 0) spine.push_back(out.bones[size_t(b)]);
    if (raw.given[kHips] < 0) {
        const int top = out.bones[kNeck] >= 0 ? out.bones[kNeck] : out.bones[kHead];
        for (int n = out.nodes[size_t(top)].parent; n >= 0 && n != out.bones[kHips]; n = out.nodes[size_t(n)].parent)
            if (NameMeans(out.nodes[size_t(n)].name).bone == kSpine) spine.insert(spine.begin(), n);
    }
    for (int i = 0; i < 3; i++) out.bones[size_t(kSpine + i)] = -1;
    const int count = int(spine.size());
    if (count == 1) out.bones[kSpine1] = spine[0];
    else if (count == 2) { out.bones[kSpine] = spine[0]; out.bones[kSpine2] = spine[1]; }
    else for (int i = 0; i < 3 && count; i++) out.bones[size_t(kSpine + i)] = spine[size_t(i * (count - 1) / 2)];
    // A limb has to hang together, otherwise a name was understood in the wrong way.
    for (int side = 0; side < 2; side++) {
        const int at = kLeft + side * kSide;
        for (auto [end, on] : {std::pair<int, int>{at + 3, at + 2}, {at + 2, at + 1}, {at + 6, at + 5}, {at + 5, at + 4}})
            if (!HangsOn(out.nodes, out.bones[size_t(end)], out.bones[size_t(on)]) && !HangUp(raw, end, on)) {
                told = std::string("Its ") + BoneText(end) + " does not hang on its " + BoneText(on) + ", so it can't be moved. Upload it to mixamo.com, which gives it new bones.";
                return false;
            }
        for (int b = kLeftFingers + side * 15; b < kLeftFingers + side * 15 + 15; b++)
            if (out.bones[size_t(b)] >= 0 && !HangsOn(out.nodes, out.bones[size_t(b)], out.bones[size_t(at + 3)])) out.bones[size_t(b)] = -1;
        if (out.bones[size_t(at)] >= 0 && !HangsOn(out.nodes, out.bones[size_t(at + 1)], out.bones[size_t(at)])) out.bones[size_t(at)] = -1;
        if (out.bones[size_t(at + 7)] >= 0 && !HangsOn(out.nodes, out.bones[size_t(at + 7)], out.bones[size_t(at + 6)])) out.bones[size_t(at + 7)] = -1;
    }
    if (out.bones[kNeck] >= 0 && !HangsOn(out.nodes, out.bones[kHead], out.bones[kNeck])) out.bones[kNeck] = -1;
    for (int b = 0; b < kBones; b++) if (out.bones[size_t(b)] >= 0) out.nodes[size_t(out.bones[size_t(b)])].bone = b;
    return true;
}

// The place of everything when the bones were attached. The file can show another pose, for example of a dance.
void FindRest(Raw& raw) {
    Model& out = raw.out;
    std::vector<bool> known(out.nodes.size());
    std::vector<Affine> fromSkin(raw.skins.size());  // from the space of the mesh
    std::vector<bool> placed(raw.skins.size());
    size_t main = 0;
    for (size_t s = 1; s < raw.skins.size(); s++) if (raw.skins[s].nodes.size() > raw.skins[main].nodes.size()) main = s;
    auto place = [&](size_t s, const Affine& from) {
        fromSkin[s] = from;
        placed[s] = true;
        for (size_t j = 0; j < raw.skins[s].nodes.size(); j++) {
            const size_t n = size_t(raw.skins[s].nodes[j]);
            if (known[n]) continue;
            out.nodes[n].rest = from * Inverse(raw.skins[s].into[j]);
            known[n] = true;
        }
    };
    auto rest = [&](size_t n) {  // of a node that moves nothing: as far from the next bone as in the file
        int on = int(n);
        while (on >= 0 && !known[size_t(on)]) on = out.nodes[size_t(on)].parent;
        if (on < 0) for (on = 0; size_t(on) < known.size() && !known[size_t(on)];) on++;
        return out.nodes[size_t(on)].rest * Inverse(raw.now[size_t(on)]) * raw.now[n];
    };
    if (!raw.skins.empty()) place(main, Affine{});
    for (size_t round = 0; round < raw.skins.size(); round++)
        for (size_t s = 0; s < raw.skins.size(); s++) {
            if (placed[s] || raw.skins[s].nodes.empty()) continue;
            size_t shared = 0;
            while (shared < raw.skins[s].nodes.size() && !known[size_t(raw.skins[s].nodes[shared])]) shared++;
            if (shared == raw.skins[s].nodes.size()) {
                if (round + 1 < raw.skins.size()) continue;
                shared = 0;
            }
            const size_t n = size_t(raw.skins[s].nodes[shared]);
            place(s, (known[n] ? out.nodes[n].rest : rest(n)) * raw.skins[s].into[shared]);
        }
    std::vector<Affine> all(out.nodes.size());
    for (size_t n = 0; n < out.nodes.size(); n++) all[n] = known[n] ? out.nodes[n].rest : rest(n);
    for (size_t n = 0; n < out.nodes.size(); n++) out.nodes[n].rest = all[n];
}

// The nearest of the six directions along an axis, or the direction itself when it is far from all of them.
Vector Straight(const Vector& v) {
    const float a[3] = {std::fabs(v.x), std::fabs(v.y), std::fabs(v.z)};
    const int i = int(std::max_element(a, a + 3) - a);
    if (a[i] < 0.87f) return v;
    return {i == 0 ? std::copysign(1.0f, v.x) : 0, i == 1 ? std::copysign(1.0f, v.y) : 0, i == 2 ? std::copysign(1.0f, v.z) : 0};
}

bool Finish(Raw& raw, std::string& told) {
    Model& out = raw.out;
    FindRest(raw);
    // Bones to numbers of joints: the ones of all skins one after the other, then a joint for each mesh without bones.
    std::vector<uint32_t> start;
    for (const Skin& s : raw.skins) {
        start.push_back(uint32_t(out.joints.size()));
        for (size_t j = 0; j < s.nodes.size(); j++) out.joints.push_back({s.nodes[j], s.into[j]});
    }
    for (const Mesh& m : raw.meshes) {
        uint32_t own = uint32_t(out.joints.size());
        if (m.skin < 0) out.joints.push_back({m.node, Affine{}});
        else own = start[size_t(m.skin)];
        for (uint32_t i = m.first; i < m.first + m.count; i++)
            for (uint16_t& j : out.vertices[i].joints) j = uint16_t(m.skin < 0 ? own : own + j);
    }
    if (out.joints.size() > 4096) { told = "This model has too many bones."; return false; }

    auto at = [&](int bone) { return out.nodes[size_t(out.bones[size_t(bone)])].rest.at; };
    const Vector feet = (at(kLeftFoot) + at(kRightFoot)) * 0.5f;
    const Vector up = Straight(Unit(at(kHead) - feet));
    Vector right = at(kRightUpLeg) - at(kLeftUpLeg);
    right = Straight(Unit(right - up * Dot(right, up)));
    right = Unit(right - up * Dot(right, up));
    const Vector ahead = Cross(up, right);
    const float tall = Dot(at(kHead) - feet, up);
    if (!(tall > 1e-6f) || !(Dot(right, right) > 0.5f)) { told = "Its bones are not in the shape of a person."; return false; }
    const float size = 1.5f / tall;  // a usual person, from the ankles to the head's bone
    Affine turn = {{right.x, ahead.x, up.x}, {right.y, ahead.y, up.y}, {right.z, ahead.z, up.z}, {}};
    turn.x = turn.x * size, turn.y = turn.y * size, turn.z = turn.z * size;
    turn.at = turn.Turn(feet) * -1;
    for (Node& n : out.nodes) n.rest = turn * n.rest;
    float lowest = 0;
    std::vector<Affine> rest;
    for (const Joint& j : out.joints) rest.push_back(out.nodes[size_t(j.node)].rest * j.into);
    for (const Vertex& v : out.vertices) {
        float z = 0;
        for (int i = 0; i < 4; i++) if (v.weights[i]) z += rest[v.joints[i]].Move(v.at).z * v.weights[i] / 255;
        lowest = std::min(lowest, z);
    }
    out.sole = std::min(-lowest, 0.3f);
    return true;
}

// Takes the bones away, if there are any, and makes new ones.
bool MakeBones(Raw& raw, const std::wstring& path, std::string& told) {
    Model& out = raw.out;
    if (raw.skins.empty()) for (Node& n : out.nodes) n.rest = raw.now[size_t(&n - out.nodes.data())];
    else {
        FindRest(raw);
        // The usual pose is in the space of the largest mesh, which can lie on its back until its bones raise it.
        size_t main = 0;
        for (size_t s = 1; s < raw.skins.size(); s++) if (raw.skins[s].nodes.size() > raw.skins[main].nodes.size()) main = s;
        if (!raw.skins[main].nodes.empty()) {
            const Affine up = raw.now[size_t(raw.skins[main].nodes[0])] * raw.skins[main].into[0];
            const Affine turn = {Straight(Unit(up.x)), Straight(Unit(up.y)), Straight(Unit(up.z)), {}};
            if (std::fabs(Dot(Cross(turn.x, turn.y), turn.z)) > 0.9f) raw.upright = raw.upright * turn;
        }
    }
    rigger::Shape shape;
    shape.indices = out.indices;
    shape.points.resize(out.vertices.size());
    for (const Mesh& m : raw.meshes) {
        std::vector<Affine> joints;
        if (m.skin < 0) joints.push_back(raw.upright * out.nodes[size_t(m.node)].rest);
        else for (size_t j = 0; j < raw.skins[size_t(m.skin)].nodes.size(); j++) joints.push_back(raw.upright * out.nodes[size_t(raw.skins[size_t(m.skin)].nodes[j])].rest * raw.skins[size_t(m.skin)].into[j]);
        for (uint32_t i = m.first; i < m.first + m.count; i++) {
            Vertex& v = out.vertices[i];
            Vector at = {0, 0, 0}, normal = {0, 0, 0};
            for (int k = 0; k < 4; k++) {
                if (!v.weights[k]) continue;
                const Affine& a = joints[m.skin < 0 ? 0 : std::min(size_t(v.joints[k]), joints.size() - 1)];
                at = at + a.Move(v.at) * (float(v.weights[k]) / 255);
                normal = normal + a.Turn(v.normal) * (float(v.weights[k]) / 255);
            }
            shape.points[i] = at;
            v.normal = normal;
        }
    }
    rigger::Marks marks;
    rigger::ReadMarks(MarksOf(path), marks);
    auto rig = std::make_shared<rigger::Rig>();
    if (!rigger::Make(shape, marks, *rig)) { told = "This model has no bones, and its shape is not understood."; return false; }
    out.nodes.clear();
    raw.now.clear();
    raw.meshes.clear();
    raw.skins.assign(1, {});
    out.bones.fill(-1);
    for (size_t i = 0; i < rig->bones.size(); i++) {
        Node n;
        n.parent = rig->parents[i];
        n.bone = rig->bones[i];
        n.rest.at = rig->places[i];
        n.name = "made";
        out.bones[size_t(n.bone)] = int(i);
        out.nodes.push_back(n);
        raw.now.push_back(n.rest);
        raw.skins[0].nodes.push_back(int(i));
        raw.skins[0].into.push_back(Inverse(n.rest));
    }
    std::vector<std::pair<float, int>> weights;
    for (size_t i = 0; i < out.vertices.size(); i++) {
        Vertex& v = out.vertices[i];
        v.at = shape.points[i];
        v.normal = Unit(rig->moved.Turn(v.normal));
        weights.clear();
        for (int k = 0; k < 4; k++) if (rig->ties[i].weight[k] > 0) weights.push_back({rig->ties[i].weight[k], rig->ties[i].bone[k]});
        SetWeights(v, weights);
    }
    rig->ties.clear();
    raw.meshes.push_back({0, 0, 0, uint32_t(out.vertices.size())});
    out.rig = rig;
    return true;
}

}  // namespace

std::wstring MarksOf(const std::wstring& path) { return path + L".bones"; }

int BoneNamed(const std::string& name) { return NameMeans(name).bone; }

bool Knows(const std::wstring& name) {
    const size_t dot = name.find_last_of(L'.');
    if (dot == std::wstring::npos) return false;
    for (const wchar_t* end : {L".fbx", L".obj", L".gltf", L".glb", L".vrm"}) if (!_wcsicmp(name.c_str() + dot, end)) return true;
    return false;
}

bool Read(IWICImagingFactory* factory, const std::wstring& path, Model& out, std::string& told, Bones bones) {
    out = {};
    told.clear();
    std::vector<uint8_t> bytes;
    if (!picture::Contents(path, bytes, kLargest)) { told = "This file can't be opened, or it is larger than 2 GB."; return false; }
    const size_t slash = path.find_last_of(L'\\') + 1, dot = path.find_last_of(L'.');
    const Folder folder = {factory, path.substr(0, slash)};
    const std::wstring name = path.substr(slash), end = path.substr(dot);
    Raw raw(out);
    const bool fbx = !_wcsicmp(end.c_str(), L".fbx") || !_wcsicmp(end.c_str(), L".obj");
    if (!(fbx ? ReadFbx(folder, name, bytes, raw, told) : ReadGltf(folder, name, bytes, raw, told))) return false;
    if (out.indices.empty()) { told = "This file has no model in it, only bones or an animation. On Mixamo choose \"With Skin\" when you download."; return false; }
    if (bones == Bones::kMade || !FindBones(raw, told)) {
        const std::string why = raw.skins.empty() || told.empty() ? "" : "Its own bones are not known, so they were replaced.";
        if (!MakeBones(raw, path, told)) return false;
        told = why;
    }
    if (!Finish(raw, told)) return false;
    const auto& missing = raw.missingPictures;
    if (!missing.empty()) {
        told += std::string(told.empty() ? "" : " ") + "Textures not found: ";
        for (size_t i = 0; i < missing.size() && i < 6; i++) told += (i ? ", " : "") + missing[i];
        told += missing.size() > 6 ? " and more. " : ". ";
        told += "Put them into the same folder as the model. The type may be another one, such as PNG.";
    }
    return true;
}

}  // namespace model

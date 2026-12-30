#pragma once
#include <d3d11.h>

#include "game/bound.h"

#include <string>

#include "killfx.h"
#include "burning.h"
#include "hudcolors.h"

// Chams, boxes, skeletons, health bars and texts, drawn over the finished picture.
namespace visuals {

// Everybody belongs to one of these, and each has its own switches and colors.
// The player's own body, arms and weapon come after them and only have chams.
enum Group { kHostiles, kFriendlies, kNeutrals, kAnimals, kVehicles, kGroups, kSelf = kGroups, kArms, kWeapon, kStyles };
enum Mode { kTextured, kFlat, kMetallic, kPrisma, kWireframe, kDarkMatter, kCamo };
enum BoxStyle { kNoBox, kFullBox, kCorners };

// What can stand around the box of somebody, each on one of its sides.
enum Element { kHealthBar, kHealthNumber, kWeaponName, kDistance, kElements };
enum Side { kLeft, kRight, kTop, kBottom, kSides };
struct Spot {
    bool on;
    int side, order;  // the smallest order is closest to the box
};

struct Style {
    float visible[3], hidden[3], box[3], bones[3];  // colors
    bool chams = false, throughWalls = true, skeleton = false;
    int mode = kTextured, boxStyle = kNoBox;
    int camo = 0;                           // which one from Black Ops 3, see camo.h
    float camoBright = 1;
    float fill[3] = {0.05f, 0.15f, 0.35f};  // between the lines of a wireframe
    bool filled = false;                    // without it, one sees through between the lines
    float glow[3] = {1, 1, 1};              // the outline, set to the color of the chams at first
    bool outline = false;
    float thickness = 8, strength = 1;      // of the outline: pixels at a height of 1080, and how bright it is
    float text[3] = {1, 1, 1};
    float boxWidth = 1.2f, boneWidth = 1.5f, barWidth = 3;  // of the lines and the health bar, in pixels at a height of 1080
    Spot spots[kElements] = {{false, kLeft, 0}, {false, kLeft, 1}, {false, kBottom, 0}, {false, kBottom, 1}};
    bool Around() const { for (const Spot& s : spots) if (s.on) return true; return false; }
    bool Any() const { return Model() || skeleton || boxStyle || Around(); }
    bool Model() const { return chams || outline; }  // whether something is done with the model
    bool Wires() const { return chams && mode == kWireframe; }
};

// Lines along the way of each bullet.
struct Tracers {
    bool mine = false, others = false, hitsOnly = false;  // hitsOnly: those that hit something with health
    float mineColor[3] = {0.25f, 0.85f, 1.0f}, othersColor[3] = {1.0f, 0.35f, 0.15f};
    float show = 1.0f, fade = 1.0f;  // seconds after the hit: at full strength, and then until it is gone
    float width = 2;                 // at a height of 1080 pixels
    bool throughWalls = true;
    bool holes = true;               // a box where a bullet went through a surface
    float holeColor[3] = {1.0f, 0.8f, 0.2f}, holeSize = 12, holeWidth = 1.5f;  // centimeters, and pixels
    bool Any() const { return mine || others; }
};

// The hitmarker at the end of a tracer in visuals.ini of older versions. Now it is in menu/tracermark.h.
struct OldMark {
    bool known = false, on = true;
    float color[3] = {1, 1, 1}, size = 10, width = 2;
};
extern OldMark oldMark;

// The same for dynamite, grenades and knives, with the times of the tracers. And the way that one will take.
struct Throws {
    bool predict = false, mine = false, others = false;
    float pathColor[3] = {1, 1, 1}, hitColor[3] = {1.0f, 0.3f, 0.3f};  // hit: when it ends at somebody
    float mineColor[3] = {0.45f, 1.0f, 0.45f}, othersColor[3] = {1.0f, 0.75f, 0.1f};
    float width = 2, pathWidth = 2;  // at a height of 1080 pixels
    bool Any() const { return predict || mine || others; }
};

// Shows how far from the middle a target of the aim assistance may be.
struct Circle {
    bool on = true;
    float color[3] = {1, 1, 1}, found[3] = {1.0f, 0.3f, 0.3f};  // found: while there is a target
    float width = 2;
};

// On the ground around the player, how far the kill-aura reaches.
struct Ring {
    bool on = true;
    float color[3] = {1.0f, 0.3f, 0.3f};
    float width = 2;
};

// Colors for the parts of the game's own HUD, or one for all of them.
struct HudColors {
    bool on = false, one = true;
    float all[3] = {0.35f, 0.8f, 1.0f};
    float parts[entities::kHudParts][3];
    HudColors() { for (auto& part : parts) for (float& x : part) x = 1; }
};

struct Settings {
    Tracers tracers;
    Throws throws;
    Circle circle;
    Ring ring;
    HudColors hud;
    killfx::Settings kills;
    entities::Burning burning;
    float distance = 200;    // meters
    float strength = 0.7f;   // of the chams, 0 to 1
    float wireWidth = 1.5f;  // lines of the wireframe, at a height of 1080 pixels
    Style groups[kStyles] = {
        {{1.0f, 0.15f, 0.1f}, {1.0f, 0.75f, 0.0f}, {1, 1, 1}, {1, 1, 1}},
        {{0.1f, 0.9f, 0.3f}, {0.0f, 0.55f, 0.5f}, {0.4f, 1, 0.55f}, {1, 1, 1}},
        {{1.0f, 0.9f, 0.25f}, {0.65f, 0.45f, 0.9f}, {1, 0.95f, 0.5f}, {1, 1, 1}},
        {{1.0f, 0.5f, 0.1f}, {0.75f, 0.3f, 0.65f}, {1, 0.75f, 0.45f}, {1, 1, 1}},
        {{0.2f, 0.6f, 1.0f}, {0.3f, 0.25f, 0.9f}, {0.5f, 0.8f, 1}, {1, 1, 1}},
        {{0.25f, 0.85f, 1.0f}, {0.2f, 0.35f, 0.8f}, {1, 1, 1}, {1, 1, 1}},
        {{0.25f, 0.85f, 1.0f}, {0.25f, 0.85f, 1.0f}, {1, 1, 1}, {1, 1, 1}},
        {{0.85f, 0.35f, 1.0f}, {0.85f, 0.35f, 1.0f}, {1, 1, 1}, {1, 1, 1}}};
    bool Any() const { for (const Style& g : groups) if (g.Any()) return true; return false; }
    bool Models() const { for (const Style& g : groups) if (g.Model()) return true; return false; }
};
extern Settings settings;

void Load(HMODULE self);
void Save();
void SetSuspended(bool suspended);

// Called by the hooks. The game's lighting shader is given the camera and the depth of the scene,
// so both are copied when it runs.
void OnCreateCompute(ID3D11ComputeShader* shader, const void* code, SIZE_T size);
void OnCreateVertex(ID3D11VertexShader* shader, const void* code, SIZE_T size);
void OnCreatePixel(ID3D11PixelShader* shader);  // after shaders::OnCreatePixel
bool WantsDispatches();
void BeforeDispatch(ID3D11DeviceContext* context);

// When the last draw was a character or a weapon, this points the context at our own layer until it is
// destroyed. The layer has its own depth, so people behind walls are in it too.
bool WantsDraws();
enum Material { kNoMaterial, kCharacter, kWeaponMaterial, kVehicle };
int KindOf(void* pixelShader);  // Material
bool IsSkinnedShader(void* vertexShader);
std::string VertexNames(void* shader);  // what a vertex shader reads, for the log
class ModelDraw {
public:
    ModelDraw(ID3D11DeviceContext* context, bound::Draw& draw);
    ~ModelDraw();
    explicit operator bool() const { return m_active; }
    bool Wires();  // whether it is wanted a third time, for the lines of its triangles. Changes the context for that
private:
    ID3D11DeviceContext* m_context;
    bool m_active = false;
    ID3D11RenderTargetView* m_targets[8];
    ID3D11DepthStencilView* m_depth;
    ID3D11DepthStencilView* m_layer;  // what it is drawn into the second time
    ID3D11DepthStencilState* m_state;
    ID3D11Predicate* m_predicate = nullptr;
    BOOL m_predicateValue = FALSE;
    ID3D11RasterizerState* m_raster = nullptr;
    ID3D11RasterizerState* m_wires = nullptr;  // for the lines, when they are wanted
    UINT m_ref;
};

// After a draw of the game's. The first one into the screen's buffer is where what is below the HUD ends, so ours comes next.
bool WaitsForHud();
void AfterDraw(ID3D11DeviceContext* context, bound::Draw& draw);

// Called once per frame from Present. Draws what could not be drawn below the HUD.
void Frame(IDXGISwapChain* chain, ID3D11Device* device, ID3D11DeviceContext* context);
void Reset();  // the device is going away

struct Stats { int people, animals, vehicles, shown, parts; bool camera; };
Stats LastFrame();

// A picture for the menu of a person, an animal or a car, with the current settings of its group.
// It is drawn in the next Frame, so ask for it again as long as it is shown.
// scale: how large the menu is drawn.
void WantPreview(UINT width, UINT height, float scale, int group, bool occluded);
ID3D11ShaderResourceView* Preview();  // null until it has been drawn
// Where things are in that picture, from 0 to 1: left, top, right, bottom.
struct PreviewPlaces { float box[4]; bool shown[kElements]; float elements[kElements][4]; };
const PreviewPlaces& PlacesInPreview();

}  // namespace visuals

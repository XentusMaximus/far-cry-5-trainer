#include "visuals.h"
#include "game/bound.h"
#include "game/perf.h"
#include "aim.h"
#include "camo.h"
#include "grip.h"
#include "labels.h"
#include "throws.h"
#include "tracers.h"
#include "menu/tracermark.h"
#include "vehicle.h"
#include "game/dxbc.h"
#include "aura.h"
#include "cheats.h"
#include "game/entities.h"
#include "game/fade.h"
#include "game/log.h"
#include "game/shaders.h"

#include <d3dcompiler.h>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <future>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace visuals {

Settings settings;
OldMark oldMark;

namespace {

constexpr UINT kRows = entities::kJoints + 3;  // per person: joints, position + has skeleton, health, group + kind
constexpr UINT kMaxPeople = 256;
constexpr UINT kMaxTrails = 65536, kTrail = 16;  // pieces, and the numbers of each
constexpr UINT kLines = 19;
constexpr UINT kMaxQuads = 12288;

// Layout of the game's CViewportShaderParameterProvider, checked with constants saved from the game.
const char kShader[] = R"(
cbuffer Camera : register(b0) {
    float4 InvProjection[4] : packoffset(c0);
    float4 InvView[4] : packoffset(c4);
    float4 ViewProjection[4] : packoffset(c16);
    float4 CameraPosition : packoffset(c43);
};
cbuffer Look : register(b1) {
    float4 Screen;    // width, height, how large a pixel of a height of 1080 is
    float4 Visible[8], Hidden[8], Box[8], Bones[8];  // by group. The a of Bones is 0 without a skeleton
    float4 Use[8];    // by group: chams, box style (1 full, 2 corners), -, chams through walls
    float4 Mode[8];   // by group: the look of the chams, the width of the lines of a wireframe, which camo, how bright that is
    float4 Fill[8];   // by group: between the lines of a wireframe. The a is 0 when that stays empty
    float4 More;      // whether the player's arms are shown, seconds, -, the vehicle that the player is in or -1
    float4 Scene;     // width and height of Depth and the layer, how far things are shown, how many are in People
    float4 Glow[8];   // by group: the outline. The a is 0 without one
    float4 Spread[8]; // by group: its thickness in pixels, its strength, how thick the lines of the box and of the skeleton are
    float4 Stage;     // 1 while the shapes for the outline are drawn instead of the chams, the largest thickness
    float4 Fixed;     // for the preview: the rectangle around the figure, which does not change while it turns
    float4 Grips[40]; // where the gun was in the last 8 frames, 5 rows each. See Grip in grip.h
    float4 Pose;      // for the preview in the menu: group, occluded. z: how strong a tracer is behind something
};
StructuredBuffer<float4> People : register(t0);
Texture2D<float4> Depth : register(t1);
// The layer with the characters: what the game writes for its lighting, and depth. See ModelDraw.
Texture2D<float4> ModelColor : register(t2);
Texture2D<float4> ModelNormal : register(t3);
Texture2D<float4> ModelDepth : register(t4);
Texture2D<uint2> ModelKind : register(t5);  // y is what was drawn, see KindAt
// The same for weapons (1) and vehicles (2), so that they don't cut holes into the people behind them.
Texture2D<float4> ThingColor : register(t60);
Texture2D<float4> ThingNormal : register(t61);
Texture2D<float4> ThingDepth : register(t62);
Texture2D<uint2> ThingKind : register(t63);
Texture2D<float4> Camo[20] : register(t11);  // the images in use, see camo.h
Texture2D<float4> MoreCamo[28] : register(t32);
StructuredBuffer<float4> Camos : register(t31);  // what is known about each camo, see Rows in camo.cpp
SamplerState Repeat : register(s0);

static const uint kRows = 23, kJoints = 20;
static const uint kHuman = 0, kAnimal = 1, kVehicle = 2;
float4 Joint(uint person, uint joint) { return People[person * kRows + joint]; }
uint Group(uint person) { return uint(Joint(person, kJoints + 2).x); }
uint Kind(uint person) { return uint(Joint(person, kJoints + 2).y); }

float4 Clip(float3 p) {
    float4 v = float4(p, 1);
    return float4(dot(ViewProjection[0], v), dot(ViewProjection[1], v), dot(ViewProjection[2], v), dot(ViewProjection[3], v));
}
float2 Pixel(float4 clip) { return (clip.xy / clip.w * float2(0.5, -0.5) + 0.5) * Screen.xy; }
float4 Position(float2 pixel) { return float4((pixel / Screen.xy - 0.5) * float2(2, -2), 0, 1); }

static const float kNear = 0.15;

// The person's rectangle on the screen. x: some of it is in front of the camera, y: some is not.
bool2 Rectangle(uint person, float pad, out float4 r) {
    if (Fixed.z > 0) { r = Fixed; return bool2(true, false); }
    r = float4(1e6, 1e6, -1e6, -1e6);
    bool2 state = false;
    float perMeter = length(ViewProjection[1].xyz) * 0.5 * Screen.y;
    float4 base = Joint(person, kJoints);
    uint kind = Kind(person);
    if (kind == kAnimal) pad += 0.08;
    if (kind == kVehicle) pad = 0;
    for (uint i = 0; i < kJoints + 2; i++) {
        float4 p;
        float size = pad;
        if (base.w > 0) {
            if (i > kJoints) break;
            if (i == kJoints && kind != kHuman) break;
            if (i == kJoints) { p = Joint(person, 5); p.z += 0.15; }
            else p = Joint(person, i);
            if (p.w == 0) continue;
        } else {
            if (i > 1) break;
            p = float4(base.xyz + float3(0, 0, i * 1.7), 1);
            size = max(pad, 0.3);
        }
        float4 c = Clip(p.xyz);
        if (c.w < kNear) { state.y = true; continue; }
        state.x = true;
        float2 at = Pixel(c);
        float extent = size * perMeter / c.w;
        r = float4(min(r.xy, at - extent), max(r.zw, at + extent));
    }
    return state;
}

float2 Corner(uint v) { return float2(v == 1 || v == 2 || v == 4, v == 2 || v == 4 || v == 5); }
static const float4 kNowhere = float4(2, 2, 2, 1);

// ---- chams

struct ChamsIn { float4 at : SV_Position; nointerpolation uint person : PERSON; };

ChamsIn Cover(uint v, uint person, float pad, bool wanted) {
    ChamsIn o;
    o.person = person;
    float4 r;
    bool2 state = Rectangle(person, pad, r);
    if (state.y) r = float4(0, 0, Screen.xy);  // close enough to be partly behind the camera
    r = clamp(r, 0, Screen.xyxy);
    o.at = wanted && state.x && Joint(person, kJoints).w > 0 ? Position(lerp(r.xy, r.zw, Corner(v))) : kNowhere;
    return o;
}

ChamsIn ModelVS(uint v : SV_VertexID, uint person : SV_InstanceID) { return Cover(v, person, 0.7, Kind(person) != kVehicle && Use[Group(person)].x > 0); }
float4 FullVS(uint v : SV_VertexID) : SV_Position { return Position(Corner(v) * Screen.xy); }

// ---- looks

float3 Rainbow(float x) { return 0.5 + 0.5 * cos(6.2832 * (x + float3(0, 0.33, 0.67))); }

// Smooth noise from 0 to 1.
float Hash(int3 c) {
    uint h = uint(c.x) * 73856093u ^ uint(c.y) * 19349663u ^ uint(c.z) * 83492791u;
    h = (h ^ (h >> 13)) * 1274126177u;
    return ((h ^ (h >> 16)) & 0xFFFF) / 65535.0;
}
float Noise(float3 p) {
    int3 c = int3(floor(p));
    float3 f = p - floor(p);
    f = f * f * f * (f * (f * 6 - 15) + 10);
    float4 low = float4(Hash(c), Hash(c + int3(1, 0, 0)), Hash(c + int3(0, 1, 0)), Hash(c + int3(1, 1, 0)));
    float4 high = float4(Hash(c + int3(0, 0, 1)), Hash(c + int3(1, 0, 1)), Hash(c + int3(0, 1, 1)), Hash(c + 1));
    float4 x = lerp(low, high, f.z);
    float2 y = lerp(x.xz, x.yw, f.x);
    return lerp(y.x, y.y, f.y);
}
float Smoke(float3 p) { return Noise(p) * 0.56 + Noise(p * 2.03 + 7) * 0.28 + Noise(p * 4.1 + 13) * 0.16; }

// Violet and blue smoke that drifts through black, with red spots. It has a second layer deeper inside the model.
// p: where the pixel is on the model, in meters. dir: the way there from the eye, seen from the model too.
float3 DarkMatter(float3 p, float3 dir, float size, float facing, float detail) {
    float t = More.y;
    float3 q = p / size;
    float3 sway = float3(Noise(q * 0.8 + float3(0, 0, t * 0.31)), Noise(q * 0.8 + float3(5.2, 1.3, -t * 0.27)), Noise(q.zxy * 0.8 + float3(t * 0.29, 9, 2))) - 0.5;
    float front = Smoke(q + sway * 3.2 + float3(0, t * 0.11, 0));
    float deep = Smoke((q + dir * 0.9) * 0.75 - sway.yzx * 2.6 + float3(31, 4, -t * 0.09));
    float3 color = float3(0.010, 0.004, 0.028);
    color += float3(0.04, 0.08, 0.50) * smoothstep(0.42, 0.80, deep);
    color += float3(0.36, 0.05, 0.78) * pow(smoothstep(0.40, 0.76, front), 1.5);
    float thread = pow(saturate(1 - abs(front - 0.52) * 11), 3) * smoothstep(0.40, 0.66, deep);
    color += float3(0.66, 0.30, 1.0) * thread * 0.7;
    color += float3(0.80, 0.02, 0.20) * pow(smoothstep(0.66, 0.95, Noise(q * 1.2 - sway * 2.5 + float3(17, -t * 0.17, 3))), 1.4) * 0.8;
    color *= (0.5 + 0.5 * facing) * lerp(1, detail, 0.35);
    return color + float3(0.34, 0.12, 0.62) * pow(1 - facing, 3) * 0.6;
}

// How large a pixel is on the model, in meters. Set before Paint.
static float PixelSize = 0;

float4 CamoImage(uint image, float2 uv, float level) {
#define ONE(i) case i: return Camo[i].SampleLevel(Repeat, uv, level);
#define TWO(i) case i: return MoreCamo[i - 20].SampleLevel(Repeat, uv, level);
    switch (image) {
        EACH_IMAGE
    }
#undef TWO
#undef ONE
    return 0;
}

// Where one of the glowing layers of a camo is in its image. The layer's rows begin at row. at: the place on the surface, 1 is
// the size of the image. slant: how far one gets sideways on the way into the surface, for images that lie deeper. Works as
// the game's own shader.
float2 LayerAt(uint row, float2 at, float2 slant, float pixel, out float level) {
    float4 move = Camos[row + 1], place = Camos[row + 2], turn = Camos[row + 3], image = Camos[row + 5];
    float t = More.y, zoom = 1;
    float2 uv = at, scale = 1;
    if (image.y == 0) {
        scale = move.zw;
        uv = (at + slant * turn.w + place.xy) * scale;
        float angle = radians(turn.x * (1 + turn.y * t)), s = sin(angle), c = cos(angle);
        uv = float2(c * uv.x + s * uv.y, c * uv.y - s * uv.x) + move.xy * scale * t;
        zoom = lerp(place.z, place.w, 0.5 - 0.5 * sin(turn.z * t));
        uv /= zoom;
    }
    uv += 0.5;
    level = log2(max(pixel * image.x * max(scale.x, scale.y) / zoom, 1));
    if (image.z == 1) {  // mirrored, because this one has a seam at the top. The very edge is left out for the same reason
        float edge = min(0.5 * exp2(ceil(level)) / image.x, 0.25);
        uv.y = lerp(edge, 1 - edge, abs(frac(uv.y * 0.5) * 2 - 1));
    }
    return uv;
}

// What a shiny camo shows of the world: a made-up room with a bright ceiling, a dark horizon and two lamps. y is up.
float Room(float3 r, float smoothness) {
    float light = lerp(0.10, 1.0, smoothstep(-0.05, 0.8, r.y)) + 0.30 * smoothstep(0.0, -0.8, r.y);
    light += 0.7 * smoothness * smoothstep(0.7, 0.95, sin(r.y * 8 + r.x * 3 + r.z * 2));
    float sharp = lerp(4, 60, smoothness * smoothness);
    light += (0.6 + 2.4 * smoothness) * pow(saturate(dot(r, normalize(float3(0.5, 0.75, 0.4)))), sharp);
    return light + (0.4 + 1.6 * smoothness) * pow(saturate(dot(r, normalize(float3(-0.7, 0.5, -0.3)))), sharp);
}

// A camo from Black Ops 3. The images are laid onto the model from the side, from above and from ahead.
// For p, y is up and z is ahead, and size is that of the images.
float3 PaintCamo(uint camo, float3 p, float3 dir, float3 n, float size, float facing, float detail, float bright) {
    float3 weight = pow(abs(n), 6);
    weight /= max(dot(weight, 1), 1e-5);
    p /= size;
    uint first = camo * 22;
    float4 below = Camos[first], shine = Camos[first + 1], metal = Camos[first + 20], more = Camos[first + 21];
    float pixel = PixelSize / size;
    float3 lit = below.rgb * (0.35 + 0.65 * facing), color = 0;
    float reflected = 0.15 + 1.6 * pow(saturate(facing), 8) + 0.8 * pow(saturate(1 - facing), 3);
    [loop] for (uint side = 0; side < 3; side++) {
        if (weight[side] < 0.02) continue;
        // Seen from either side, letters are the right way around.
        float turned = n[side] < 0 ? -1 : 1;
        float3 along = side == 2 ? float3(-turned, 0, 0) : float3(0, 0, turned), down = side == 1 ? float3(1, 0, 0) : float3(0, -1, 0);
        float2 at = float2(dot(p, along), dot(p, down));
        float2 slant = float2(dot(dir, along), dot(dir, down)) / max(abs(dir[side]), 0.35);
        float3 sum = 0, bent = n;
        // The glowing layers from the bottom, then the image below them, how the surface is bent and what it reflects.
        // One loop, so that there is only one place that reads images: each needs a case for every image.
        [loop] for (uint i = 0; i < 6; i++) {
            uint row = first + 2 + i * 6;
            float image = i < 3 ? Camos[row].a : i == 3 ? below.a : i == 4 ? metal.a : shine.x;
            float4 c = float4(1, 1, 1, 1);
            if (image >= 0) {
                float level = log2(max(pixel * (i == 3 ? shine.z : i == 4 ? more.x : shine.y), 1));
                float2 uv = at + 0.5;
                if (i < 3) uv = LayerAt(row, at, slant, pixel, level);
                c = CamoImage(uint(image), uv, level);
                if (i < 3 ? Camos[row + 5].z == 2 : i == 5 && more.y > 0) c = float4(c.rrr, 1);
            } else if (i < 5 || shine.w == 0) {
                continue;
            }
            if (i < 3) {
                float4 flicker = Camos[row + 4];
                float now = flicker.w > 0 ? pow(max(Noise(float3(More.y * flicker.z * 16, row, 0.5)), 1e-4), flicker.w) : 1;
                sum = sum * (1 - c.a) + c.rgb * Camos[row].rgb * c.a * lerp(flicker.x, flicker.y, now);
            } else if (i == 3) {
                sum += c.rgb * lit;
            } else if (i == 4) {
                // Nothing at all is an image that could not be read.
                if (any(c.xy)) bent = normalize(n + (along * (c.x * 2 - 1) + down * (c.y * 2 - 1)) * 0.9);
            } else if (shine.w == 0) {
                sum += c.rgb * reflected;
            } else {
                float3 face = c.rgb * metal.rgb;
                float edge = pow(1 - saturate(-dot(bent, dir)), 5) * shine.w;
                sum += lerp(face, 1, 0.5 * edge) * Room(reflect(dir, bent), shine.w);
            }
        }
        color += sum * weight[side];
    }
    color *= (0.55 + 0.45 * facing) * lerp(1, detail, 0.4) * bright;
    return pow(max(1 - exp(-0.9 * color), 0), 1 / 2.2);
}

// These have their own colors, which are right only when nothing shines through.
bool HasOwnColors(uint group) { return Mode[group].x > 4.5; }
bool IsCamo(uint group) { return Mode[group].x > 5.5; }
float Opacity(uint group, float a) { return HasOwnColors(group) ? 1 : a; }

// detail is how bright the model's own texture is, around 1. For p and inward see DarkMatter. across: n, but as p and inward.
float3 Paint(uint group, float3 color, float3 n, float3 dir, float detail, float3 p, float3 inward, float3 across) {
    float facing = saturate(-dot(n, dir));
    int mode = int(Mode[group].x + 0.5);
    if (mode == 1) return color;
    if (mode == 5) return DarkMatter(p, inward, group == 4 ? 0.4 : group < 6 ? 0.16 : 0.06, facing, detail);
    if (mode == 6) {
        // The gun has y up and z ahead, the others have it the other way around.
        uint camo = uint(Mode[group].z + 0.5);
        if (group > 5) return PaintCamo(camo, p, inward, across, 0.35, facing, detail, Mode[group].w);
        return PaintCamo(camo, p.xzy, inward.xzy, across.xzy, group == 4 ? 2.5 : 0.8, facing, detail, Mode[group].w);
    }
    if (mode == 2) {  // a made-up studio with a bright sky, a dark horizon and two lamps
        float3 r = reflect(dir, n);
        float sky = lerp(0.12, 0.95, smoothstep(-0.05, 0.75, r.z)) + 0.35 * smoothstep(0.1, -0.7, r.z);
        float stripe = 0.35 * smoothstep(0.75, 0.95, sin(r.z * 7 + r.x * 2 + r.y * 3));
        float lamps = pow(saturate(dot(r, normalize(float3(0.5, 0.4, 0.75)))), 24) + 0.6 * pow(saturate(dot(r, normalize(float3(-0.7, 0.2, 0.5)))), 40);
        float rim = pow(1 - facing, 4);
        return color * (sky + stripe) * (0.8 + 0.2 * detail) + lamps * lerp(1, color, 0.3) + rim * 0.35;
    }
    if (mode == 3) {
        float x = facing * 1.3 + dot(n, float3(0.35, 0.25, 0.5)) + More.y * 0.12;
        float glint = pow(saturate(dot(reflect(dir, n), normalize(float3(0.3, 0.5, 0.8)))), 16);
        return lerp(Rainbow(x), color, 0.3) * (0.55 + 0.45 * facing) + glint * 0.7 + 0.25 * pow(1 - facing, 3) * Rainbow(x + 0.4);
    }
    return color * (0.4 + 0.6 * facing) * detail;
}

// ---- outline: the shapes of all models go into a texture, and each pixel around them looks for the nearest one

Texture2D<float2> Shapes : register(t7);   // x: group + 1
Texture2D<float2> Nearest : register(t8);  // the nearest shape in the same row. x: how far, y: group + 1

float4 ShapeOf(uint group) { return float4((group + 1) / 255.0, 0, 0, 1); }

float4 RowPS(float4 pos : SV_Position) : SV_Target {
    int reach = int(ceil(Stage.y));
    [loop] for (int d = 0; d <= reach; d++) {
        float found = max(Shapes.Load(int3(pos.x - d, pos.y, 0)).x, Shapes.Load(int3(pos.x + d, pos.y, 0)).x);
        if (found > 0) return float4(d / 255.0, found, 0, 1);
    }
    discard;
    return 0;
}

// How the outline looks at a distance from the model, in pixels.
float4 Outline(uint group, float away) {
    float x = saturate(1 - away / max(Spread[group].x, 1));
    float a = 1 - exp(-4 * Spread[group].y * x * x);
    return float4(lerp(Glow[group].rgb, 1, 0.3 * a * a * x), a);
}

// The screen in tiles of 32 x 32 pixels, to leave out those without a shape near. Only TileCS and TileVS see these
// lines, so that a compiler which doesn't like them can't spoil the other shaders.
#if TILES == 1
RWStructuredBuffer<uint> TileMarks : register(u0);
groupshared uint InTile;
uint2 TileCount() { return (uint2(Screen.xy) + 31) / 32; }
[numthreads(32, 32, 1)]
void TileCS(uint3 at : SV_DispatchThreadID, uint3 tile : SV_GroupID, uint index : SV_GroupIndex) {
    if (index == 0) InTile = 0;
    GroupMemoryBarrierWithGroupSync();
    if (Shapes.Load(int3(at.xy, 0)).x > 0) InterlockedOr(InTile, 1);
    GroupMemoryBarrierWithGroupSync();
    if (index == 0) TileMarks[tile.y * TileCount().x + tile.x] = InTile;
}
#elif TILES == 2
StructuredBuffer<uint> TileIsMarked : register(t12);
uint2 TileCount() { return (uint2(Screen.xy) + 31) / 32; }
float4 TileVS(uint v : SV_VertexID, uint i : SV_InstanceID) : SV_Position {
    int2 all = int2(TileCount()), tile = int2(i % TileCount().x, i / TileCount().x);
    uint near = 0;
    [loop] for (int y = -1; y <= 1; y++) [loop] for (int x = -1; x <= 1; x++) {
        int2 t = clamp(tile + int2(x, y), int2(0, 0), all - 1);
        near |= TileIsMarked[t.y * all.x + t.x];
    }
    float2 from = tile * 32.0, to = min(from + 32, Screen.xy);
    return Position(near > 0 ? lerp(from, to, Corner(v)) : float2(0, 0));
}
#endif
float4 GlowPS(float4 pos : SV_Position) : SV_Target {
    int reach = int(ceil(Stage.y));
    float best = 1e9, group = 0;
    [loop] for (int y = -reach; y <= reach; y++) {
        float2 near = Nearest.Load(int3(pos.x, pos.y + y, 0)) * 255;
        if (near.y < 0.5) continue;
        float d = near.x * near.x + y * y;
        if (d < best) { best = d; group = near.y; }
    }
    if (best < 0.5 || best > 1e8) discard;  // the model itself, or nothing near
    float4 color = Outline(uint(group - 0.5), sqrt(best) - 1);
    if (color.a < 0.004) discard;
    return color;
}

bool IsWire(uint group) { return Mode[group].x > 3.5 && Mode[group].x < 4.5; }

// A wireframe. line is how much of the pixel a line covers.
float4 Wired(uint group, float4 look, float covered) {
    if (Fill[group].a > 0) return float4(lerp(Fill[group].rgb, look.rgb, covered), look.a);
    if (covered <= 0) discard;
    return float4(look.rgb, look.a * covered);
}

// Lines for shapes that have no triangles: where the surface goes through evenly spaced planes. pixel is its size there.
float Lattice(float3 p, float3 n, float spacing, float pixel, uint group) {
    static const float3 kPlanes[4] = {float3(1, 0, 0), float3(0, 1, 0), float3(0, 0, 1), float3(0.57735, 0.57735, 0.57735)};
    float covered = 0;
    [unroll] for (int i = 0; i < 4; i++) {
        float along = dot(n, kPlanes[i]), steps = dot(p, kPlanes[i]) / (i == 3 ? spacing * 0.57735 : spacing);
        float away = abs(frac(steps + 0.5) - 0.5) * (i == 3 ? spacing * 0.57735 : spacing);
        covered = max(covered, saturate(Mode[group].y * 0.5 + 0.5 - away / (max(sqrt(1 - along * along), 1e-3) * pixel)));
    }
    return covered;
}

// Pairs of joints and the radius of the body between them.
static const uint kParts = 17;
static const uint2 kPart[kParts] = {
    uint2(0, 1), uint2(1, 2), uint2(2, 3), uint2(3, 4), uint2(4, 5), uint2(5, 5),
    uint2(6, 7), uint2(7, 8), uint2(8, 9), uint2(10, 11), uint2(11, 12), uint2(12, 13),
    uint2(14, 15), uint2(15, 16), uint2(17, 18), uint2(18, 19), uint2(14, 17)};
static const float kRadius[kParts] = {
    0.19, 0.19, 0.20, 0.13, 0.11, 0.15, 0.12, 0.09, 0.08, 0.12, 0.09, 0.08, 0.13, 0.10, 0.13, 0.10, 0.15};

// Depth is near / distance, but a little less, so that it is 0 at the end of the view (10 km) and not only beyond it.
// Without adding this again, something 180 m away would seem to be 3 m further.
float FullDepth(float depth) { return max(depth + InvProjection[3].w / InvProjection[3].z, 1e-7); }

// Rays: where the camera looks at a point of the screen, and how far one unit of 1 / FullDepth is.
void Ray(float2 uv, out float3 dir, out float unit) {
    // Every distance along the ray follows from one point on it.
    const float ref = 0.05;
    float4 c = float4((uv - 0.5) * float2(2, -2), ref, 1), v;
    [unroll] for (int k = 0; k < 4; k++) v[k] = dot(InvProjection[k], c);
    v.xyz /= v.w;
    float3 ray = float3(dot(InvView[0].xyz, v.xyz), dot(InvView[1].xyz, v.xyz), dot(InvView[2].xyz, v.xyz)) * FullDepth(ref);
    unit = length(ray);
    dir = ray / unit;
}

// How large a pixel is at a distance.
float PixelAt(float2 uv, float3 dir, float t) {
    float3 next;
    float unit;
    Ray(uv + float2(1 / Screen.x, 0), next, unit);
    return distance(next, dir) * t;
}

// A direction or a place seen from the camera: right, up, ahead.
float3 InView(float3 v) { return InvView[0].xyz * v.x + InvView[1].xyz * v.y + InvView[2].xyz * v.z; }

float Along(float3 p, float3 a, float3 b) { float3 d = b - a; return saturate(dot(p - a, d) / max(dot(d, d), 1e-6)); }

// How far a point is outside of a person's body, or of an animal around its bones.
float Outside(uint person, float3 p) {
    float best = 1e9;
    uint kind = Kind(person);
    if (kind == kVehicle) return best;
    if (kind == kAnimal) {
        [loop] for (uint i = 0; i < kJoints; i++) {
            float4 a = Joint(person, i);
            if (a.w > 0) best = min(best, distance(p, a.xyz - CameraPosition.xyz) - 0.3);
        }
        return best;
    }
    [loop] for (uint n = 0; n < kParts; n++) {
        float4 a = Joint(person, kPart[n].x), b = Joint(person, kPart[n].y);
        if (a.w == 0 || b.w == 0) continue;
        a.xyz -= CameraPosition.xyz;
        b.xyz -= CameraPosition.xyz;
        if (n == 5) b.z += 0.12;
        best = min(best, distance(p, lerp(a.xyz, b.xyz, Along(p, a.xyz, b.xyz))) - kRadius[n]);
    }
    return best;
}

// Which of the two layers the functions below read.
static bool Things = false;
float DepthAt(int2 at) { return Things ? ThingDepth.Load(int3(at, 0)).r : ModelDepth.Load(int3(at, 0)).r; }
uint StencilAt(int2 at) { return Things ? ThingKind.Load(int3(at, 0)).y : ModelKind.Load(int3(at, 0)).y; }
float3 NormalAt(int2 at) { return Things ? ThingNormal.Load(int3(at, 0)).xyz : ModelNormal.Load(int3(at, 0)).xyz; }

// Brightness of the model's own color. The game stores the square root of a color as Y, and Co or Cg.
float Brightness(int2 at) { float y = Things ? ThingColor.Load(int3(at, 0)).x : ModelColor.Load(int3(at, 0)).x; return y * y; }

// The stencil of the layer: what was drawn there, and a mark on the lines of its triangles.
static const uint kLineMark = 128;
uint KindAt(int2 at) { return StencilAt(at) & (kLineMark - 1); }

// How much of a pixel is covered by the lines of the triangles. Lines of something behind or in front don't count.
float LinesAt(int2 at, float depth, float width) {
    float covered = 0;
    int reach = int(ceil(width * 0.5 - 0.5));
    [loop] for (int y = -reach; y <= reach; y++)
        [loop] for (int x = -reach; x <= reach; x++) {
            int2 there = at + int2(x, y);
            if (StencilAt(there) < kLineMark) continue;
            float other = DepthAt(there);
            if (other < depth * 0.93 || other > depth * 1.07) continue;
            covered = max(covered, saturate(width * 0.5 + 0.5 - length(float2(x, y))));
        }
    return covered;
}

// Turns a place in front of the camera into one on the gun, so that a pattern stays on it while it moves. The picture
// is a little older than what the trainer knows, so the frame with the same camera is taken.
void HoldGun(inout float3 p, inout float3 way, inout float3 n) {
    float3 ahead;
    float unused, best = 1e9;
    Ray(0.5, ahead, unused);
    uint frame = 0;
    [loop] for (uint i = 0; i < 8; i++) {
        if (Grips[i * 5].w == 0) break;
        float off = distance(Grips[i * 5].xyz, CameraPosition.xyz) + distance(Grips[i * 5 + 1].xyz, ahead);
        off += 1e-4 * abs(int(i) - 1);  // when nothing moves, the picture is most likely one frame old
        if (off < best) { best = off; frame = i; }
    }
    if (best > 1) return;  // not the player's own camera
    float4 a = Grips[frame * 5 + 2], b = Grips[frame * 5 + 3], c = Grips[frame * 5 + 4];
    float side = InView(ahead).z < 0 ? -1 : 1;  // some cameras count backwards
    p.z *= side;
    way.z *= side;
    n.z *= side;
    float4 from = float4(p, 1);
    p = float3(dot(a, from), dot(b, from), dot(c, from));
    way = normalize(float3(dot(a.xyz, way), dot(b.xyz, way), dot(c.xyz, way)));
    n = normalize(float3(dot(a.xyz, n), dot(b.xyz, n), dot(c.xyz, n)));
}

// Paints a pixel of the layer. unit is as in Ray, t the distance.
// zero: a point that moves with the model, seen from the camera. The arms and the weapon hang on the gun instead.
float4 PaintModel(float2 uv, int2 at, float3 dir, float unit, float t, uint group, float3 zero) {
    float depth = DepthAt(at);
    float scene = unit / FullDepth(Depth.Load(int3(uv * Scene.xy, 0)).r);
    bool seen = group > 5 || scene > t - max(0.08, t * 0.004);  // the arms and the weapon are in front of everything
    if (!seen && Use[group].w == 0) discard;
    if (Stage.x > 0) return ShapeOf(group);
    if (IsWire(group)) return Wired(group, seen ? Visible[group] : Hidden[group], LinesAt(at, depth, Mode[group].y));

    float edge = 0;  // softer at the outline
    static const int2 kSide[4] = {int2(1, 0), int2(-1, 0), int2(0, 1), int2(0, -1)};
    [unroll] for (int e = 0; e < 4; e++) edge += DepthAt(at + kSide[e]) > depth * 0.8 ? 0.25 : 0;
    float3 n = NormalAt(at) * 2.007874 - 1;
    n = dot(n, n) > 0.01 ? normalize(n) : -dir;
    float detail = 0.35 + 1.5 * sqrt(Brightness(at));
    float4 look = seen ? Visible[group] : Hidden[group];
    float3 p = dir * t - zero, inward = dir, across = n;
    if (group > 5) {
        p = InView(p);
        inward = InView(dir);
        across = InView(n);
        HoldGun(p, inward, across);
    }
    PixelSize = PixelAt(uv, dir, t);
    return float4(Paint(group, look.rgb, n, dir, detail, p, inward, across), Opacity(group, look.a) * (0.4 + 0.6 * edge));
}

static const float kReach = 1.2, kBarrel = 1.5;  // how far the player's own arms and weapon can be from the camera

// Whether a point is in the box of a vehicle, or close to it.
bool InVehicle(uint vehicle, float3 p) {
    float3 zero = Joint(vehicle, 0).xyz;
    p += CameraPosition.xyz - zero;
    [unroll] for (uint axis = 0; axis < 3; axis++) {
        float3 side = Joint(vehicle, 1u << axis).xyz - zero;
        float size = max(length(side), 1e-3), along = dot(p, side) / size;
        if (along < -0.4 || along > size + 0.4) return false;
    }
    return true;
}

// Vehicles are told from the rest by what the layer says, so this also works for those that stand
// still and that the game does not update.
float4 VehiclePS(float4 pos : SV_Position) : SV_Target {
    float2 uv = pos.xy / Screen.xy;
    int2 at = int2(uv * Scene.xy);
    Things = true;
    float depth = DepthAt(at);
    if (depth <= 0 || KindAt(at) != 2) discard;
    float3 dir;
    float unit;
    Ray(uv, dir, unit);
    float t = unit / FullDepth(depth);
    if (t > Scene.z || (More.w >= 0 && InVehicle(uint(More.w), dir * t))) discard;
    // Somebody who is in plain sight in front of it is not covered by it. Those behind a wall are painted over it later.
    float person = ModelDepth.Load(int3(at, 0)).r;
    if (person > depth) {
        float there = unit / FullDepth(person);
        if (there < kReach || abs(unit / FullDepth(Depth.Load(int3(at, 0)).r) - there) < max(0.08, there * 0.004)) discard;
    }
    return PaintModel(uv, at, dir, unit, t, 4, -CameraPosition.xyz);
}

// The player's arms and weapon. Nothing says that they are the player's, but nothing else is this close to
// the camera, except for somebody who stands right in front of it.
float4 HandsPS(float4 pos : SV_Position) : SV_Target {
    float2 uv = pos.xy / Screen.xy;
    int2 at = int2(uv * Scene.xy);
    Things = ThingDepth.Load(int3(at, 0)).r > ModelDepth.Load(int3(at, 0)).r;  // whichever is in front
    float depth = DepthAt(at);
    uint kind = KindAt(at), group = kind == 1 ? 7 : 6;
    if (depth <= 0 || kind > 1 || Use[group].x == 0) discard;
    float3 dir;
    float unit;
    Ray(uv, dir, unit);
    float t = unit / FullDepth(depth);
    if (t > (kind == 1 ? kBarrel : kReach)) discard;
    if (kind == 0)
        [loop] for (uint i = 0; i < uint(Scene.w); i++) {
            float4 base = Joint(i, kJoints);
            if (base.w > 0 && distance(base.xyz + float3(0, 0, 1), CameraPosition.xyz) < 3 && Outside(i, dir * t) < 0.1) discard;
        }
    return PaintModel(uv, at, dir, unit, t, group, 0);
}

float4 ModelPS(ChamsIn i) : SV_Target {
    float2 uv = i.at.xy / Screen.xy;
    int2 at = int2(uv * Scene.xy);
    float depth = ModelDepth.Load(int3(at, 0)).r;
    if (depth <= 0 || KindAt(at) != 0) discard;
    float3 dir;
    float unit;
    Ray(uv, dir, unit);
    float t = unit / FullDepth(depth);
    float3 p = dir * t;
    // The weapon in the player's own hands stays in front of everybody.
    float gun = ThingDepth.Load(int3(at, 0)).r;
    if (More.x > 0 && gun > depth && (ThingKind.Load(int3(at, 0)).y & (kLineMark - 1)) == 1 && unit / FullDepth(gun) < kBarrel) discard;

    // The layer has every character. This pixel belongs to whoever is nearest to it.
    float mine = Outside(i.person, p);
    // Behind walls the model can be a little out of step with the bones, so there is more room for those. In plain sight
    // the picture has the model itself, at the same depth.
    bool covered = abs(unit / FullDepth(Depth.Load(int3(at, 0)).r) - t) > max(0.03, t * 0.0005);
    if (mine > (More.x > 0 && t < kReach ? 0.1 : covered ? 0.5 : Kind(i.person) == kAnimal ? 0.5 : 0.3) + max(Joint(i.person, kJoints).w - 1, 0)) discard;
    float4 others = float4(Joint(i.person, kJoints + 1).zw, Joint(i.person, kJoints + 2).zw);
    [loop] for (uint k = 0; k < 4; k++) {
        int other = int(others[k]);
        if (other < 0) continue;
        float theirs = Outside(uint(other), p);
        if (theirs < mine || (theirs == mine && uint(other) < i.person)) discard;
    }
    return PaintModel(uv, at, dir, unit, t, Group(i.person), Joint(i.person, kJoints).xyz - CameraPosition.xyz);
}

// ---- skeleton

static const uint2 kLine[19] = {
    uint2(0, 1), uint2(1, 2), uint2(2, 3), uint2(3, 4), uint2(4, 5),
    uint2(3, 6), uint2(6, 7), uint2(7, 8), uint2(8, 9), uint2(3, 10), uint2(10, 11), uint2(11, 12), uint2(12, 13),
    uint2(0, 14), uint2(14, 15), uint2(15, 16), uint2(0, 17), uint2(17, 18), uint2(18, 19)};

struct LineIn { float4 at : SV_Position; nointerpolation uint group : GROUP; };

float4 LineAt(uint v, uint n) {
    uint2 pair = kLine[n % 19];
    float4 a = Joint(n / 19, pair.x), b = Joint(n / 19, pair.y);
    if (a.w == 0 || b.w == 0 || Kind(n / 19) != kHuman || Bones[Group(n / 19)].a == 0) return kNowhere;
    float4 p = Clip(a.xyz), q = Clip(b.xyz);
    if (p.w < kNear && q.w < kNear) return kNowhere;
    if (p.w < kNear) p = lerp(p, q, (kNear - p.w) / (q.w - p.w));
    if (q.w < kNear) q = lerp(q, p, (kNear - q.w) / (p.w - q.w));
    float2 s = Pixel(p), e = Pixel(q), along = e - s;
    along /= max(length(along), 1e-3);
    float2 corner = Corner(v);
    return Position(lerp(s, e, corner.x) + float2(-along.y, along.x) * (corner.y - 0.5) * Spread[Group(n / 19)].w);
}
LineIn LineVS(uint v : SV_VertexID, uint n : SV_InstanceID) {
    LineIn o;
    o.at = LineAt(v, n);
    o.group = Group(n / 19);
    return o;
}
float4 LinePS(LineIn i) : SV_Target { return Bones[i.group]; }

// ---- tracers

StructuredBuffer<float4> Trails : register(t6);  // for each piece: its start, its end, a color with how strong it is, and how thick it is. w of the first is 3
// for a piece of the circle for aiming: from where the player looks, as the tangent of the angle.
// The second is 1, or 2 when the piece is hidden by what is in front of it. Behind the width: the least one in meters, and 1 for a matte one, 0.4 for one without a white middle.
// It is 5 for a stain on the ground, see killfx.cpp: its middle, half of it along and then across, with the seed of its outline.
// It is 4 for a piece of a hitmarker, see tracermark.h: the place in the world, the piece in pixels, its color, and how far it shines, how it is turned, whether it is a ring
struct TrailIn {
    float4 at : SV_Position;
    noperspective float across : ACROSS;  // pixels from the middle
    noperspective float depth : DEPTH;    // near / distance, like in Depth
    nointerpolation float4 color : COLOR;
    nointerpolation float width : WIDTH;
    noperspective float2 inside : INSIDE;  // of a piece of a hitmarker: pixels from its middle, along its sides
    nointerpolation float4 piece : PIECE;  // half of its size, whether it is a ring, how far it shines
};
static const float kGlow = 3.5;
TrailIn MarkPiece(uint v, uint n) {
    TrailIn o = (TrailIn)0;
    float4 p = Clip(Trails[n * 4].xyz), box = Trails[n * 4 + 1], look = Trails[n * 4 + 3];
    o.color = Trails[n * 4 + 2];
    o.piece = float4(box.zw, look.w, look.x);
    o.width = 1;
    o.depth = 1e9;  // never behind anything
    float2 size = look.w > 0 ? box.zz + box.ww : box.zw;
    o.inside = (Corner(v) * 2 - 1) * (size + look.x + 1);
    // Its middle is between pixels, so that straight lines are sharp.
    o.at = p.w < kNear ? kNowhere : Position(round(Pixel(p)) + box.xy + float2(o.inside.x * look.y - o.inside.y * look.z, o.inside.x * look.z + o.inside.y * look.y));
    return o;
}
TrailIn CirclePiece(uint v, uint n) {
    TrailIn o = (TrailIn)0;
    // Straight ahead is beside the middle of the screen, as the game moves the middle of its lens.
    float3 ahead = normalize(ViewProjection[3].xyz), up = ViewProjection[1].xyz;
    float4 p = float4(dot(ViewProjection[0].xyz, ahead), dot(up, ahead), 0, length(ViewProjection[3].xyz));
    float4 ends = Trails[n * 4 + 1] * length(up - ahead * dot(up, ahead)) * 0.5 * Screen.y;
    float2 along = normalize(ends.zw - ends.xy), corner = Corner(v);
    o.color = Trails[n * 4 + 2];
    o.width = Trails[n * 4 + 3].x * Screen.z;
    o.across = (corner.y - 0.5) * 2 * (o.width * kGlow + 1);
    o.depth = 1e9;  // never behind anything
    o.at = p.w < kNear ? kNowhere : Position(Pixel(p) + lerp(ends.xy, ends.zw, corner.x) + float2(-along.y, along.x) * o.across);
    return o;
}
TrailIn StainPiece(uint v, uint n) {
    TrailIn o = (TrailIn)0;
    o.color = Trails[n * 4 + 2];
    o.piece = float4(Trails[n * 4 + 1].w, 0, 2, 0);
    o.inside = Corner(v) * 2 - 1;
    float4 p = Clip(Trails[n * 4].xyz + Trails[n * 4 + 1].xyz * o.inside.x + Trails[n * 4 + 3].xyz * o.inside.y);
    float4 middle = Clip(Trails[n * 4].xyz);
    bool there = middle.w >= 0.5 && p.w >= kNear;  // only one return, as the compiler of some versions of Windows refuses more
    o.depth = there ? p.z / p.w : 0;
    o.at = there ? Position(Pixel(p)) : kNowhere;
    return o;
}
TrailIn TrailVS(uint v : SV_VertexID, uint n : SV_InstanceID) {
    TrailIn o = (TrailIn)0;
    if (Trails[n * 4].w > 4.5) return StainPiece(v, n);
    if (Trails[n * 4].w > 3.5) return MarkPiece(v, n);
    if (Trails[n * 4].w > 1.5) return CirclePiece(v, n);
    float4 p = Clip(Trails[n * 4].xyz), q = Clip(Trails[n * 4 + 1].xyz);
    o.color = Trails[n * 4 + 2];
    o.width = Trails[n * 4 + 3].x * Screen.z;
    o.across = o.depth = 0;
    o.at = kNowhere;
    if (p.w < kNear && q.w < kNear) return o;
    if (p.w < kNear) p = lerp(p, q, (kNear - p.w) / (q.w - p.w));
    if (q.w < kNear) q = lerp(q, p, (kNear - q.w) / (p.w - q.w));
    o.width = min(max(o.width, Trails[n * 4 + 3].y * length(ViewProjection[1].xyz) * 0.5 * Screen.y / min(p.w, q.w)), Screen.y * 0.2);
    o.piece = float4(Trails[n * 4 + 1].w, 0, 0, Trails[n * 4 + 3].z);
    float2 s = Pixel(p), e = Pixel(q), along = e - s, corner = Corner(v);
    along /= max(length(along), 1e-3);
    o.across = (corner.y - 0.5) * 2 * (o.width * kGlow + 1);
    o.depth = lerp(p.z / p.w, q.z / q.w, corner.x);
    o.at = Position(lerp(s, e, corner.x) + float2(-along.y, along.x) * o.across);
    return o;
}
float4 TrailPS(TrailIn i) : SV_Target {
    if (i.piece.z > 1.5) {
        float angle = atan2(i.inside.y, i.inside.x), seed = i.piece.x, away = length(i.inside);
        float edge = 0.72 + 0.12 * sin(angle * 3 + seed) + 0.09 * sin(angle * 5 + seed * 2.3) + 0.06 * sin(angle * 9 + seed * 4.1);
        float soft = max(fwidth(away), 0.02), behind = Depth.Load(int3(i.at.xy / Screen.xy * Scene.xy, 0)).r;
        // Darker at the rim, as when it dries. What stands on it or in front of it hides it.
        return float4(i.color.rgb * lerp(1, 0.7, smoothstep(edge * 0.6, edge, away)), saturate((edge - away) / soft) * i.color.a * (behind > i.depth * 1.03 ? 0 : 1));
    }
    if (i.piece.y > 0) {
        float2 off = abs(i.inside) - i.piece.xy;
        float away = i.piece.z > 0 ? abs(length(i.inside) - i.piece.x) - i.piece.y : length(max(off, 0)) + min(max(off.x, off.y), 0);
        float full = saturate(0.5 - away), shine = i.piece.w > 0 ? pow(saturate(1 - max(away, 0) / i.piece.w), 2) * 0.4 : 0;
        return float4(lerp(i.color.rgb, 1, i.piece.w > 0 ? full * 0.35 : 0), max(full, shine) * i.color.a);
    }
    float a = abs(i.across), radius = i.width * 0.5;
    float core = saturate(radius + 0.5 - a), glow = pow(saturate(1 - a / (i.width * kGlow)), 2) * 0.4;
    if (i.piece.w > 0.5) glow = 0;
    float strength = max(core, glow) * i.color.a;
    float scene = Depth.Load(int3(i.at.xy / Screen.xy * Scene.xy, 0)).r;
    if (scene > i.depth * 1.03) strength *= i.piece.x > 1.5 ? 0 : Pose.z;
    return float4(lerp(i.color.rgb, 1, i.piece.w > 0.2 ? 0 : core * 0.35), strength);
}

// ---- box

struct BoxIn { float4 at : SV_Position; nointerpolation float4 r : RECT; nointerpolation uint group : GROUP; };

BoxIn BoxVS(uint v : SV_VertexID, uint person : SV_InstanceID) {
    BoxIn o;
    bool2 state = Rectangle(person, 0.1, o.r);
    o.r = round(o.r);
    o.group = Group(person);
    float margin = 2;
    o.at = Use[o.group].y > 0 && all(state == bool2(true, false)) ? Position(lerp(o.r.xy - margin, o.r.zw + margin, Corner(v))) : kNowhere;
    return o;
}

float4 BoxPS(BoxIn i) : SV_Target {
    float2 p = i.at.xy;
    float w = max(1, round(Spread[i.group].z));
    bool full = Use[i.group].y < 1.5;
    float2 inside = min(p - i.r.xy, i.r.zw - p);
    float edge = min(inside.x, inside.y);
    float2 size = i.r.zw - i.r.xy;
    float arm = max(min(size.x, size.y) * 0.3, 3 * w);
    float along = max(inside.x, inside.y);  // on a side, this is how far the nearest corner is
    bool shown = full || along < arm, border = full || along < arm + 1;
    if (shown && edge >= 0 && edge < w) return Box[i.group];
    if (!border || edge < -1 || edge >= w + 1) discard;
    return float4(0, 0, 0, 0.7);
}

// ---- what stands around the box: plain rectangles and letters. See labels.h

StructuredBuffer<float4> Quads : register(t9);
Texture2D<float2> Letters : register(t10);
struct QuadIn { float4 at : SV_Position; noperspective float2 texel : TEXEL; nointerpolation float4 color : COLOR; nointerpolation bool plain : PLAIN; };

QuadIn QuadVS(uint v : SV_VertexID, uint n : SV_InstanceID) {
    QuadIn o;
    float4 points = Quads[n * 5], pixels = Quads[n * 5 + 1], texels = Quads[n * 5 + 2], r;
    bool2 state = Rectangle(uint(Quads[n * 5 + 4].x), 0.1, r);
    r = round(r);
    float2 corner = Corner(v);
    float4 at = round(lerp(r.xyxy, r.zwzw, points)) + pixels;
    o.at = all(state == bool2(true, false)) ? Position(lerp(at.xy, at.zw, corner)) : kNowhere;
    o.texel = lerp(texels.xy, texels.zw, corner);
    o.color = Quads[n * 5 + 3];
    o.plain = texels.x < 0;
    return o;
}

float4 QuadPS(QuadIn i) : SV_Target {
    if (i.plain) return i.color;
    float2 letter = Letters.Load(int3(i.texel, 0));
    float a = max(letter.x, letter.y * 0.75);
    if (a <= 0) discard;
    return float4(i.color.rgb * letter.x / a, a * i.color.a);
}
)" R"(
// ---- the preview in the menu: a made-up person, wolf or pickup truck, a floor, and a wall when it is occluded

static const float kSize[kParts] = {
    0.145, 0.15, 0.165, 0.07, 0.065, 0.1, 0.085, 0.065, 0.045, 0.085, 0.065, 0.045, 0.1, 0.07, 0.1, 0.07, 0.115};

float Smooth(float a, float b, float k) {
    float h = max(k - abs(a - b), 0) / k;
    return min(a, b) - h * h * k * 0.25;
}
float Capsule(float3 p, float3 a, float3 b, float r) { return distance(p, lerp(a, b, Along(p, a, b))) - r; }
float Block(float3 p, float3 size, float r) {
    float3 q = abs(p) - size + r;
    return length(max(q, 0)) + min(max(q.x, max(q.y, q.z)), 0) - r;
}

// Where a point is for the figure: to its left, ahead of it, up.
float3 Local(float3 p) {
    bool car = Kind(0) == kVehicle;
    float3 left = car ? Joint(0, 2).xyz - Joint(0, 0).xyz : Joint(0, 7).xyz - Joint(0, 11).xyz;
    left = normalize(float3(left.xy, 0));
    float3 ahead = cross(left, float3(0, 0, 1));
    p -= Joint(0, kJoints).xyz;
    return float3(dot(p, left), dot(p, ahead), p.z);
}

// Distance to the figure. what: 0 cloth, 1 trousers, 2 skin, 3 boots, 4 paint, 5 glass, 6 tires, 7 fur.
float Figure(float3 p, out int what) {
    float3 q = Local(p);
    float best = 1e9;
    what = 0;
    if (Kind(0) == kVehicle) {
        float body = Smooth(Block(q - float3(0, 0, 0.72), float3(0.93, 2.35, 0.27), 0.1), Block(q - float3(0, 1.5, 0.85), float3(0.88, 0.8, 0.27), 0.12), 0.05);
        body = max(body, -Block(q - float3(0, -1.4, 1.05), float3(0.78, 0.85, 0.35), 0.03));
        float cabin = Block(q - float3(0, 0.1, 1.27), float3(0.8 - 0.22 * saturate(q.z - 0.95), 0.72 - 0.35 * saturate(q.z - 0.95), 0.42), 0.08);
        float3 w = float3(abs(q.x) - 0.84, abs(q.y - 0.05) - 1.45, q.z - 0.38);
        float2 tire = float2(length(w.yz) - 0.35, abs(w.x) - 0.1);
        float wheel = min(max(tire.x, tire.y), 0) + length(max(tire, 0)) - 0.03;
        body = max(body, -(max(length(w.yz) - 0.45, abs(w.x) - 0.2)));
        best = min(min(body, cabin), wheel);
        what = best == wheel ? 6 : best == cabin && q.z > 1.12 && q.z < 1.52 ? 5 : 4;
        return best;
    }
    if (Kind(0) == kAnimal) {
        what = 7;
        float3 m = float3(abs(q.x), q.yz);  // both sides are the same
        best = Smooth(Capsule(m, float3(0, -0.42, 0.74), float3(0, 0, 0.70), 0.13), Capsule(m, float3(0, 0, 0.70), float3(0, 0.34, 0.74), 0.17), 0.1);
        best = Smooth(best, Capsule(m, float3(0, 0.38, 0.80), float3(0, 0.62, 1.0), 0.105), 0.1);  // neck
        best = Smooth(best, Capsule(m, float3(0, 0.64, 1.04), float3(0, 0.73, 1.03), 0.095), 0.05);
        best = Smooth(best, Capsule(m, float3(0, 0.76, 1.0), float3(0, 0.94, 0.965), 0.042), 0.05);
        best = Smooth(best, Capsule(m, float3(0.055, 0.63, 1.11), float3(0.07, 0.62, 1.2), 0.022), 0.03);
        best = Smooth(best, Capsule(m, float3(0, -0.52, 0.76), float3(0, -0.86, 0.5), 0.05), 0.08);
        best = Smooth(best, Capsule(m, float3(0.1, 0.33, 0.62), float3(0.1, 0.3, 0.36), 0.055), 0.06);  // legs
        best = Smooth(best, Capsule(m, float3(0.1, 0.3, 0.36), float3(0.1, 0.33, 0.04), 0.036), 0.03);
        best = Smooth(best, Capsule(m, float3(0.1, -0.44, 0.66), float3(0.1, -0.38, 0.42), 0.075), 0.06);
        best = Smooth(best, Capsule(m, float3(0.1, -0.38, 0.42), float3(0.1, -0.52, 0.26), 0.042), 0.03);
        return Smooth(best, Capsule(m, float3(0.1, -0.52, 0.26), float3(0.1, -0.48, 0.04), 0.034), 0.03);
    }
    float nearest = 1e9;
    [loop] for (uint n = 0; n < kParts; n++) {
        float3 a = Joint(0, kPart[n].x).xyz, b = Joint(0, kPart[n].y).xyz;
        if (n == 5) { a.z += 0.05; b.z += 0.15; }
        float d = Capsule(p, a, b, kSize[n]);
        if (d < nearest) { nearest = d; what = n == 4 || n == 5 ? 2 : n >= 12 ? 1 : 0; }
        best = Smooth(best, d, n == 5 ? 0.02 : 0.06);
    }
    float3 left = normalize(Joint(0, 7).xyz - Joint(0, 11).xyz), ahead = cross(left, float3(0, 0, 1));
    [unroll] for (uint s = 0; s < 2; s++) {
        float3 hand = Joint(0, s ? 13 : 9).xyz, foot = Joint(0, s ? 19 : 16).xyz;
        float d = distance(p, hand) - 0.055;
        if (d < nearest) { nearest = d; what = 2; }
        best = Smooth(best, d, 0.03);
        d = Capsule(p, foot + ahead * -0.03, foot + ahead * 0.15 - float3(0, 0, 0.03), 0.06);
        if (d < nearest) { nearest = d; what = 3; }
        best = Smooth(best, d, 0.03);
    }
    return best;
}

// Two arms with a rifle, around the grip. what: 0 sleeve, 3 glove, 8 metal, 9 wood.
float Held(float3 p, out int what) {
    float3 q = Local(p) - float3(0, -0.1, 0.95);
    float metal = min(Block(q - float3(0, 0.10, 0.03), float3(0.024, 0.16, 0.042), 0.01), Capsule(q, float3(0, 0.25, 0.045), float3(0, 0.62, 0.045), 0.012));
    metal = min(metal, Capsule(q, float3(0, 0.6, 0.045), float3(0, 0.66, 0.045), 0.018));
    metal = min(metal, Block(q - float3(0, 0.15 - 0.15 * (q.z + 0.07), -0.07), float3(0.014, 0.035, 0.08), 0.008));  // magazine
    metal = min(metal, min(Block(q - float3(0, 0.1, 0.1), float3(0.017, 0.055, 0.02), 0.008), Block(q - float3(0, 0.54, 0.07), float3(0.004, 0.008, 0.02), 0.002)));
    float wood = min(Block(q - float3(0, 0.36, 0.04), float3(0.027, 0.13, 0.03), 0.014), Capsule(q, float3(0, 0, 0.0), float3(0, -0.04, -0.09), 0.019));
    wood = min(wood, min(Capsule(q, float3(0, -0.05, 0.03), float3(0, -0.3, 0.01), 0.022), Block(q - float3(0, -0.31, -0.005), float3(0.018, 0.03, 0.058), 0.012)));
    float glove = Smooth(Capsule(q, float3(-0.015, -0.03, -0.045), float3(-0.05, -0.1, -0.07), 0.038), Capsule(q, float3(0.02, 0.36, 0.005), float3(0.06, 0.29, -0.04), 0.038), 0.02);
    float sleeve = min(Capsule(q, float3(-0.055, -0.11, -0.075), float3(-0.17, -0.34, -0.2), 0.05), Capsule(q, float3(0.065, 0.28, -0.045), float3(0.2, 0.02, -0.21), 0.05));
    float best = min(min(metal, wood), min(glove, sleeve));
    what = best == metal ? 8 : best == wood ? 9 : best == glove ? 3 : 0;
    return best;
}
float Shape(float3 p, out int what) {
    if (Pose.x > 5.5) return Held(p, what);
    return Figure(p, what);
}

float3 Fabric(float3 q, int what) {
    static const float3 kFabric[10] = {float3(0.36, 0.40, 0.27), float3(0.34, 0.29, 0.22), float3(0.80, 0.60, 0.48), float3(0.16, 0.13, 0.11),
                                      float3(0.62, 0.60, 0.56), float3(0.10, 0.13, 0.16), float3(0.09, 0.09, 0.10), float3(0.42, 0.36, 0.30),
                                       float3(0.17, 0.18, 0.20), float3(0.36, 0.21, 0.11)};
    float patches = sin(q.x * 23 + sin(q.z * 17)) * sin(q.z * 21 + sin(q.y * 19 + q.x * 7)) * (what < 2 ? 1 : what == 7 ? 0.7 : 0);
    float lines = what == 0 && Pose.x < 5.5 && abs(q.x) < 0.012 && q.y > 0 && q.z > 1 ? 0.5 : 1;  // the zipper
    if (what == 4) lines = abs(abs(q.y - 0.1) - 0.72) < 0.012 && q.z > 0.55 ? 0.5 : 1;  // the doors
    return kFabric[what] * (1 + 0.35 * smoothstep(0.1, 0.25, patches) - 0.3 * smoothstep(-0.1, -0.25, patches)) * lines;
}

float4 PreviewPS(float4 pos : SV_Position) : SV_Target {
    float2 uv = pos.xy / Screen.xy;
    float3 dir;
    float unit;
    Ray(uv, dir, unit);
    float3 middle = Joint(0, kJoints).xyz + float3(0, 0, Kind(0) == kAnimal ? 0.65 : 0.9);
    bool car = Kind(0) == kVehicle, hands = Pose.x > 5.5;

    float3 color = lerp(float3(0.062, 0.078, 0.102), float3(0.022, 0.030, 0.043), saturate(length(uv - float2(0.5, 0.45)) * 1.7));
    if (dir.z < 0 && !hands) {
        float3 ground = CameraPosition.xyz - dir * (CameraPosition.z / dir.z);
        float away = length(Local(ground).xy * (car ? float2(0.75, 0.32) : float2(1.4, 1.4)));
        float far = exp(-0.06 * distance(ground, CameraPosition.xyz));
        float2 grid = abs(frac(ground.xy) - 0.5);
        color = lerp(color, float3(0.052, 0.068, 0.090) + 0.02 * step(0.485, max(grid.x, grid.y)), far) * (0.35 + 0.65 * smoothstep(0.1, 1.1, away));
    }

    // Steps along the ray until it touches the figure, only close to where the figure is.
    float3 to = middle - CameraPosition.xyz;
    float radius = (car ? 2.9 : hands ? 0.85 : 1.15) + 0.1, along = dot(to, dir), miss = length(to - dir * along);
    float t = along - radius;
    bool hit = false;
    int what = 0, nearWhat = 0;
    float nearest = 1e9, pixel = PixelAt(uv, dir, along);  // how close the ray gets to the figure
    if (miss < radius)
        [loop] for (int i = 0; i < 70 && t < along + radius && !hit; i++) {
            float d = Shape(CameraPosition.xyz + dir * t, what);
            hit = d < (hands ? 0.0008 : 0.002);
            if (d < nearest) { nearest = d; nearWhat = what; }
            t += d * 0.9;
        }

    float3 n = -dir, base = 0;
    if (hit) {
        float3 p = CameraPosition.xyz + dir * t;
        n = 0;
        int ignored;
        [loop] for (int k = 0; k < 4; k++) {
            float3 e = k == 0 ? float3(1, -1, -1) : k == 1 ? float3(-1, -1, 1) : k == 2 ? float3(-1, 1, -1) : float3(1, 1, 1);
            n += e * Shape(p + e * (hands ? 0.0012 : 0.003), ignored);
        }
        n = normalize(n);
        base = Fabric(Local(p), what);
        float light = 0.35 + 0.75 * saturate(dot(n, normalize(float3(-0.45, -0.7, 0.6)))) + 0.15 * n.z;
        color = base * light;
    }

    bool covered = Pose.y > 0 && uv.x > 0.05 && uv.x < 0.95 && uv.y > 0.05;
    if (covered) {
        float2 brick = pos.xy / Screen.x * float2(7, 16);
        brick.x += 0.5 * (int(brick.y) & 1);
        float2 gap = min(frac(brick), 1 - frac(brick)) * float2(1 / 7.0, 1 / 16.0);
        float shade = frac(sin(dot(floor(brick), float2(12.98, 78.23))) * 43758.5);
        color = min(gap.x, gap.y) < 0.0025 ? float3(0.12, 0.13, 0.14) : float3(0.27, 0.20, 0.17) * (0.8 + 0.3 * shade);
    }
    uint group = hands ? (what >= 8 ? 7 : 6) : uint(Pose.x);  // the arms and the weapon are always shown together
    if (hit && Use[group].x > 0 && (!covered || Use[group].w > 0)) {
        float4 look = covered ? Hidden[group] : Visible[group];
        float detail = 0.35 + 1.5 * dot(base, float3(0.3, 0.6, 0.1));
        if (IsWire(group)) {
            float3 p = CameraPosition.xyz + dir * t, q = Local(p);
            float covered = Lattice(q, Local(p + n) - q, car ? 0.22 : hands ? 0.035 : 0.1, PixelAt(uv, dir, t), group);
            color = lerp(color, Fill[group].a > 0 ? lerp(Fill[group].rgb, look.rgb, covered) : look.rgb, look.a * (Fill[group].a > 0 ? 1 : covered));
        } else {
            float3 on = CameraPosition.xyz + dir * t;
            float3 p = Local(on), inward = Local(on + dir) - p, across = Local(on + n) - p;
            if (hands && IsCamo(group)) { p = p.xzy; inward = inward.xzy; across = across.xzy; }  // as on the real gun
            PixelSize = pixel;
            color = lerp(color, saturate(Paint(group, look.rgb, n, dir, detail, p, inward, across)), Opacity(group, look.a));
        }
    }
    uint around = hands ? (nearWhat >= 8 ? 7 : 6) : uint(Pose.x);
    if (!hit && nearest < 1e8 && Glow[around].a > 0 && (!covered || Use[around].w > 0)) {
        float4 glow = Outline(around, nearest / pixel);
        color = lerp(color, glow.rgb, glow.a);
    }
    return float4(color, 1);
}
)";

struct Slots { int constants, depth; };
struct Look { float screen[4], visible[kStyles][4], hidden[kStyles][4], box[kStyles][4], bones[kStyles][4], use[kStyles][4], mode[kStyles][4], fill[kStyles][4], more[4], scene[4], glow[kStyles][4], spread[kStyles][4], pass[4], fixed[4], grips[entities::Grip::kFrames * entities::Grip::kRows][4], sample[4]; };

// Our copies of what the game's lighting shader read. Deferred contexts can record two at once,
// for the picture and for a reflection, so each size has its own.
struct View {
    UINT width, height, bytes;
    DXGI_FORMAT format;
    ID3D11Texture2D* depth;
    ID3D11ShaderResourceView* srv;
    ID3D11Buffer* camera;
    LONG frame;
};

// Characters drawn a second time, in the formats that the game uses for its lighting.
struct Layer {
    UINT width, height;
    ID3D11Texture2D* textures[4];  // color, normal, depth, copy of depth
    ID3D11RenderTargetView* targets[2];
    ID3D11DepthStencilView* depth;
    ID3D11ShaderResourceView* views[4];  // color, normal, depth, kind
    LONG used;  // the last frame in which something was drawn into it
    bool Used() const;
};

SRWLOCK g_modelLock = SRWLOCK_INIT;  // guards everything up to g_layerFailed
std::unordered_set<void*> g_skinned;             // vertex shaders
std::unordered_map<void*, std::string> g_vertexNames;  // what each vertex shader reads
std::unordered_map<void*, Material> g_materials;      // pixel shaders
Layer g_layers[2];  // characters, then weapons and vehicles, which is only made when it is needed
ID3D11DepthStencilState *g_layerState, *g_wireState;
struct Rasters { ID3D11RasterizerState *solid, *wires; };
std::unordered_map<ID3D11RasterizerState*, Rasters> g_rasters;  // the game's own, which are kept alive -> what a wireframe uses instead
bool g_layerFailed;
volatile LONG g_drawModels, g_drawVehicles, g_drawWeapons, g_drawWires, g_viewSize, g_parts, g_lastParts;

SRWLOCK g_lock = SRWLOCK_INIT;
std::unordered_map<uint64_t, Slots> g_lighting;  // by the shader's hash
std::vector<View> g_views;
volatile LONG g_active, g_haveLighting, g_frame = 100;
inline bool Layer::Used() const { return g_frame - used <= 2; }  // lists can be recorded before the last picture is shown
bool g_suspended;
Stats g_stats;
std::wstring g_file;

ID3D11Device* g_device;
ID3D11SamplerState* g_repeat;
ID3D11Buffer* g_camos;
ID3D11ShaderResourceView* g_camosView;
bool g_usesCamo;
bool g_failed;
ID3D11DeviceContext* g_deferred;
ID3D11VertexShader *g_fullVS, *g_modelVS, *g_lineVS, *g_boxVS;
ID3D11PixelShader *g_vehiclePS, *g_handsPS, *g_previewPS, *g_modelPS, *g_linePS, *g_boxPS;
ID3D11Buffer *g_people, *g_look;
ID3D11ShaderResourceView* g_peopleView;
ID3D11VertexShader* g_trailVS;
ID3D11PixelShader* g_trailPS;
// For the outline, as large as the picture: the shapes of the models, and what is nearest in each row.
struct Shapes {
    UINT width, height;
    ID3D11Texture2D* textures[2];
    ID3D11RenderTargetView* targets[2];
    ID3D11ShaderResourceView* views[2];
} g_shapes;
ID3D11PixelShader *g_rowPS, *g_glowPS;
ID3D11Buffer* g_trails;
ID3D11ShaderResourceView* g_trailsView;
ID3D11VertexShader* g_quadVS;
ID3D11PixelShader* g_quadPS;
ID3D11Buffer* g_quads;
ID3D11ShaderResourceView* g_quadsView;
struct Letters {
    labels::Font font;
    ID3D11ShaderResourceView* view;
    int failed;  // the size that could not be made
} g_letters[2];  // for the picture of the game, and for the preview
ID3D11BlendState* g_blend;
ID3D11RasterizerState* g_raster;
ID3D11DepthStencilState* g_noDepth;

// The preview in the menu.
struct Sample {
    bool wanted, occluded;
    UINT width, height;
    float scale;
    int group;
    PreviewPlaces places;
    ID3D11Texture2D* texture;
    ID3D11RenderTargetView* target;
    ID3D11ShaderResourceView* view;
    ID3D11Buffer* camera;
} g_sample;

template <typename T>
void Drop(T*& p) { if (p) p->Release(); p = nullptr; }

void DropView(View& v) { Drop(v.depth); Drop(v.srv); Drop(v.camera); }

ID3DBlob* Compile(const char* entry, const char* model) {
    ID3DBlob *code = nullptr, *errors = nullptr;
    std::string each;
    for (int i = 0; i < camo::kSlots; i++) each += (i < 20 ? "ONE(" : "TWO(") + std::to_string(i) + ") ";
    const D3D_SHADER_MACRO known[] = {{"EACH_IMAGE", each.c_str()}, {"TILES", !strcmp(entry, "TileCS") ? "1" : !strcmp(entry, "TileVS") ? "2" : "0"}, {nullptr, nullptr}};
    if (FAILED(D3DCompile(kShader, sizeof(kShader) - 1, nullptr, known, nullptr, entry, model, 0, 0, &code, &errors)))
        Log("Visuals: %s did not compile: %s", entry, errors ? static_cast<char*>(errors->GetBufferPointer()) : "?");
    if (errors) errors->Release();
    return code;
}

// That takes seconds for all of them, so it starts long before the first picture needs them, each in a thread of its own.
const char* const kVertexShaders[] = {"ModelVS", "FullVS", "LineVS", "BoxVS", "QuadVS", "TrailVS", "TileVS"};
const char* const kPixelShaders[] = {"ModelPS", "VehiclePS", "HandsPS", "PreviewPS", "LinePS", "BoxPS", "QuadPS", "TrailPS", "RowPS", "GlowPS"};
std::unordered_map<std::string, std::shared_future<ID3DBlob*>> g_code;  // kept until the end, for the next device
void StartCompiling() {
    auto start = [](const char* entry, const char* model) {
        g_code[entry] = std::async(std::launch::async, [=] {
            SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL);
            return Compile(entry, model);
        }).share();
    };
    for (const char* entry : kPixelShaders) start(entry, "ps_5_0");
    for (const char* entry : kVertexShaders) start(entry, "vs_5_0");
    start("TileCS", "cs_5_0");
}

bool MakeVS(ID3D11Device* device, const char* entry, ID3D11VertexShader** out) {
    ID3DBlob* code = g_code.at(entry).get();
    if (!code) return false;
    HRESULT hr = device->CreateVertexShader(code->GetBufferPointer(), code->GetBufferSize(), nullptr, out);
    return SUCCEEDED(hr);
}
bool MakePS(ID3D11Device* device, const char* entry, ID3D11PixelShader** out) {
    ID3DBlob* code = g_code.at(entry).get();
    if (!code) return false;
    HRESULT hr = device->CreatePixelShader(code->GetBufferPointer(), code->GetBufferSize(), nullptr, out);
    return SUCCEEDED(hr);
}

bool Init(ID3D11Device* device) {
    if (g_code.empty()) StartCompiling();
    g_device = device;
    device->AddRef();
    bool ok = SUCCEEDED(device->CreateDeferredContext(0, &g_deferred)) &&
              MakeVS(device, "ModelVS", &g_modelVS) && MakePS(device, "ModelPS", &g_modelPS) &&
              MakeVS(device, "FullVS", &g_fullVS) && MakePS(device, "VehiclePS", &g_vehiclePS) && MakePS(device, "HandsPS", &g_handsPS) &&
              MakeVS(device, "LineVS", &g_lineVS) && MakePS(device, "LinePS", &g_linePS) &&
              MakeVS(device, "BoxVS", &g_boxVS) && MakePS(device, "BoxPS", &g_boxPS) &&
              MakeVS(device, "QuadVS", &g_quadVS) && MakePS(device, "QuadPS", &g_quadPS) &&
              MakeVS(device, "TrailVS", &g_trailVS) && MakePS(device, "TrailPS", &g_trailPS) &&
              MakePS(device, "RowPS", &g_rowPS) && MakePS(device, "GlowPS", &g_glowPS);
    D3D11_BUFFER_DESC people = {kRows * kMaxPeople * 16, D3D11_USAGE_DYNAMIC, D3D11_BIND_SHADER_RESOURCE, D3D11_CPU_ACCESS_WRITE,
                                D3D11_RESOURCE_MISC_BUFFER_STRUCTURED, 16};
    D3D11_BUFFER_DESC trails = people;
    trails.ByteWidth = kTrail * kMaxTrails * 4;
    D3D11_BUFFER_DESC quads = people;
    quads.ByteWidth = kMaxQuads * sizeof(labels::Quad);
    static_assert(camo::kRows == 22 && camo::kSlots <= 48, "as in the shader");
    D3D11_BUFFER_DESC camos = {camo::kCamos * camo::kRows * 16, D3D11_USAGE_DEFAULT, D3D11_BIND_SHADER_RESOURCE, 0, D3D11_RESOURCE_MISC_BUFFER_STRUCTURED, 16};
    D3D11_SUBRESOURCE_DATA camoRows = {camo::Rows(), 0, 0};
    ok = ok && SUCCEEDED(device->CreateBuffer(&camos, &camoRows, &g_camos)) && SUCCEEDED(device->CreateShaderResourceView(g_camos, nullptr, &g_camosView));
    D3D11_BUFFER_DESC look = {sizeof(Look), D3D11_USAGE_DYNAMIC, D3D11_BIND_CONSTANT_BUFFER, D3D11_CPU_ACCESS_WRITE, 0, 0};
    ok = ok && SUCCEEDED(device->CreateBuffer(&people, nullptr, &g_people)) && SUCCEEDED(device->CreateBuffer(&look, nullptr, &g_look)) &&
         SUCCEEDED(device->CreateShaderResourceView(g_people, nullptr, &g_peopleView)) &&
         SUCCEEDED(device->CreateBuffer(&trails, nullptr, &g_trails)) && SUCCEEDED(device->CreateShaderResourceView(g_trails, nullptr, &g_trailsView)) &&
         SUCCEEDED(device->CreateBuffer(&quads, nullptr, &g_quads)) && SUCCEEDED(device->CreateShaderResourceView(g_quads, nullptr, &g_quadsView));
    D3D11_BLEND_DESC blend = {};
    blend.RenderTarget[0] = {TRUE, D3D11_BLEND_SRC_ALPHA, D3D11_BLEND_INV_SRC_ALPHA, D3D11_BLEND_OP_ADD, D3D11_BLEND_ONE, D3D11_BLEND_ZERO,
                             D3D11_BLEND_OP_ADD, D3D11_COLOR_WRITE_ENABLE_RED | D3D11_COLOR_WRITE_ENABLE_GREEN | D3D11_COLOR_WRITE_ENABLE_BLUE};
    D3D11_RASTERIZER_DESC raster = {};
    raster.FillMode = D3D11_FILL_SOLID;
    raster.CullMode = D3D11_CULL_NONE;
    raster.DepthClipEnable = TRUE;
    D3D11_DEPTH_STENCIL_DESC depth = {};  // both tests off
    depth.DepthFunc = D3D11_COMPARISON_ALWAYS;
    depth.FrontFace = depth.BackFace = {D3D11_STENCIL_OP_KEEP, D3D11_STENCIL_OP_KEEP, D3D11_STENCIL_OP_KEEP, D3D11_COMPARISON_ALWAYS};
    D3D11_SAMPLER_DESC repeat = {};
    repeat.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR;
    repeat.AddressU = repeat.AddressV = repeat.AddressW = D3D11_TEXTURE_ADDRESS_WRAP;
    repeat.ComparisonFunc = D3D11_COMPARISON_NEVER;
    repeat.MaxLOD = D3D11_FLOAT32_MAX;
    ok = ok && SUCCEEDED(device->CreateSamplerState(&repeat, &g_repeat));
    ok = ok && SUCCEEDED(device->CreateBlendState(&blend, &g_blend)) && SUCCEEDED(device->CreateRasterizerState(&raster, &g_raster)) &&
         SUCCEEDED(device->CreateDepthStencilState(&depth, &g_noDepth));
    Log(ok ? "Visuals: ready to draw" : "Visuals: could not set up drawing");
    return ok;
}

// The letters in a size, or null when they can't be made.
const Letters* LettersFor(int which, int size) {
    Letters& l = g_letters[which];
    if (l.view && l.font.size == size) return &l;
    if (l.failed == size) return nullptr;
    Drop(l.view);
    ID3D11Texture2D* texture = nullptr;
    bool ok = labels::MakeFont(size, which ? 2 : size > 20 ? 2 : 1, l.font);
    if (ok) {
        D3D11_TEXTURE2D_DESC td = {l.font.width, l.font.height, 1, 1, DXGI_FORMAT_R8G8_UNORM, {1, 0}, D3D11_USAGE_IMMUTABLE, D3D11_BIND_SHADER_RESOURCE, 0, 0};
        D3D11_SUBRESOURCE_DATA data = {l.font.pixels.data(), l.font.width * 2, 0};
        ok = SUCCEEDED(g_device->CreateTexture2D(&td, &data, &texture)) && SUCCEEDED(g_device->CreateShaderResourceView(texture, nullptr, &l.view));
        Drop(texture);
    }
    std::vector<unsigned char>().swap(l.font.pixels);
    Log("Visuals: %s letters of %d pixels", ok ? "made" : "could not make", size);
    if (!ok) { Drop(l.view); l.failed = size; return nullptr; }
    return &l;
}

void DropShapes() {
    for (int i = 0; i < 2; i++) { Drop(g_shapes.textures[i]); Drop(g_shapes.targets[i]); Drop(g_shapes.views[i]); }
    g_shapes = {};
}
struct Tiles {
    UINT count;
    bool failed;
    ID3D11ComputeShader* shader;
    ID3D11Buffer* buffer;
    ID3D11UnorderedAccessView* marks;
    ID3D11ShaderResourceView* view;
} g_tiles;
ID3D11VertexShader* g_tileVS;
void DropTiles() {
    Drop(g_tiles.shader);
    Drop(g_tiles.buffer);
    Drop(g_tiles.marks);
    Drop(g_tiles.view);
    Drop(g_tileVS);
    g_tiles = {};
}

bool MakeShapes(ID3D11Device* device, UINT width, UINT height) {
    static bool failed = false;
    if (g_shapes.width == width && g_shapes.height == height) return true;
    if (failed) return false;
    DropShapes();
    D3D11_TEXTURE2D_DESC td = {width, height, 1, 1, DXGI_FORMAT_R8G8_UNORM, {1, 0}, D3D11_USAGE_DEFAULT, D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE, 0, 0};
    bool ok = true;
    for (int i = 0; i < 2; i++)
        ok = ok && SUCCEEDED(device->CreateTexture2D(&td, nullptr, &g_shapes.textures[i])) && SUCCEEDED(device->CreateRenderTargetView(g_shapes.textures[i], nullptr, &g_shapes.targets[i])) &&
             SUCCEEDED(device->CreateShaderResourceView(g_shapes.textures[i], nullptr, &g_shapes.views[i]));
    Log("Visuals: %s the %ux%u pictures for the outline", ok ? "made" : "could not make", width, height);
    if (!ok) { DropShapes(); failed = true; return false; }
    g_shapes.width = width;
    g_shapes.height = height;
    return true;
}

// Marks the tiles of the screen that have a piece of a shape. Gives their number, or 0 when the whole screen has to do.
constexpr UINT kTile = 32;  // as in the shader
UINT FindTiles(ID3D11DeviceContext* c, UINT width, UINT height) {
    const UINT columns = (width + kTile - 1) / kTile, rows = (height + kTile - 1) / kTile, count = columns * rows;
    if (!bound::wanted || g_tiles.failed) return 0;
    if (g_tiles.count != count) {
        DropTiles();
        const D3D11_BUFFER_DESC bd = {count * 4, D3D11_USAGE_DEFAULT, D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_UNORDERED_ACCESS, 0, D3D11_RESOURCE_MISC_BUFFER_STRUCTURED, 4};
        ID3DBlob* code = g_code.at("TileCS").get();
        const bool ok = code && SUCCEEDED(g_device->CreateComputeShader(code->GetBufferPointer(), code->GetBufferSize(), nullptr, &g_tiles.shader)) &&
                        MakeVS(g_device, "TileVS", &g_tileVS) && SUCCEEDED(g_device->CreateBuffer(&bd, nullptr, &g_tiles.buffer)) &&
                        SUCCEEDED(g_device->CreateUnorderedAccessView(g_tiles.buffer, nullptr, &g_tiles.marks)) &&
                        SUCCEEDED(g_device->CreateShaderResourceView(g_tiles.buffer, nullptr, &g_tiles.view));
        Log("Visuals: the outline %s", ok ? "is only worked out near the models" : "is worked out for the whole screen");
        if (!ok) { DropTiles(); g_tiles.failed = true; return 0; }
        g_tiles.count = count;
    }
    ID3D11ShaderResourceView* none = nullptr;
    ID3D11UnorderedAccessView* noMarks = nullptr;
    c->VSSetShaderResources(12, 1, &none);
    c->CSSetShader(g_tiles.shader, nullptr, 0);
    c->CSSetConstantBuffers(1, 1, &g_look);
    c->CSSetShaderResources(7, 1, &g_shapes.views[0]);
    c->CSSetUnorderedAccessViews(0, 1, &g_tiles.marks, nullptr);
    c->Dispatch(columns, rows, 1);
    c->CSSetUnorderedAccessViews(0, 1, &noMarks, nullptr);
    c->CSSetShaderResources(7, 1, &none);
    c->VSSetShaderResources(12, 1, &g_tiles.view);
    return count;
}

void DropLayer(Layer& l) {
    for (auto& t : l.textures) Drop(t);
    for (auto& t : l.targets) Drop(t);
    for (auto& v : l.views) Drop(v);
    Drop(l.depth);
    l = {};
}
void DropLayers() { for (Layer& l : g_layers) DropLayer(l); }

// Call with g_modelLock held.
bool MakeLayer(ID3D11DeviceContext* context, Layer& l, UINT width, UINT height) {
    DropLayer(l);
    ID3D11Device* device = nullptr;
    context->GetDevice(&device);
    l.width = width;
    l.height = height;
    constexpr DXGI_FORMAT kFormats[2] = {DXGI_FORMAT_R8G8B8A8_UNORM, DXGI_FORMAT_R10G10B10A2_UNORM};
    D3D11_TEXTURE2D_DESC td = {width, height, 1, 1, DXGI_FORMAT_UNKNOWN, {1, 0}, D3D11_USAGE_DEFAULT,
                               D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE, 0, 0};
    bool ok = true;
    for (int i = 0; i < 2; i++) {
        td.Format = kFormats[i];
        ok = ok && SUCCEEDED(device->CreateTexture2D(&td, nullptr, &l.textures[i])) &&
             SUCCEEDED(device->CreateRenderTargetView(l.textures[i], nullptr, &l.targets[i])) &&
             SUCCEEDED(device->CreateShaderResourceView(l.textures[i], nullptr, &l.views[i]));
    }
    td.Format = DXGI_FORMAT_R32G8X24_TYPELESS;
    td.BindFlags = D3D11_BIND_DEPTH_STENCIL | D3D11_BIND_SHADER_RESOURCE;
    D3D11_DEPTH_STENCIL_VIEW_DESC dd = {};
    dd.Format = DXGI_FORMAT_D32_FLOAT_S8X24_UINT;
    dd.ViewDimension = D3D11_DSV_DIMENSION_TEXTURE2D;
    D3D11_SHADER_RESOURCE_VIEW_DESC sd = {};
    sd.Format = DXGI_FORMAT_R32_FLOAT_X8X24_TYPELESS;
    sd.ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D;
    sd.Texture2D.MipLevels = 1;
    ok = ok && SUCCEEDED(device->CreateTexture2D(&td, nullptr, &l.textures[2])) &&
         SUCCEEDED(device->CreateDepthStencilView(l.textures[2], &dd, &l.depth)) &&
         SUCCEEDED(device->CreateShaderResourceView(l.textures[2], &sd, &l.views[2]));
    // The kind is read from a copy: Wine can't show both halves of one texture to a shader.
    td.BindFlags = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_DEPTH_STENCIL;
    sd.Format = DXGI_FORMAT_X32_TYPELESS_G8X24_UINT;
    ok = ok && SUCCEEDED(device->CreateTexture2D(&td, nullptr, &l.textures[3])) &&
         SUCCEEDED(device->CreateShaderResourceView(l.textures[3], &sd, &l.views[3]));
    if (!g_layerState) {
        D3D11_DEPTH_STENCIL_DESC s = {};
        s.DepthEnable = TRUE;
        s.DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ALL;
        s.DepthFunc = D3D11_COMPARISON_GREATER_EQUAL;  // near is 1
        s.StencilEnable = TRUE;
        s.StencilReadMask = s.StencilWriteMask = 0xFF;
        s.FrontFace = s.BackFace = {D3D11_STENCIL_OP_KEEP, D3D11_STENCIL_OP_KEEP, D3D11_STENCIL_OP_REPLACE, D3D11_COMPARISON_ALWAYS};
        ok = ok && SUCCEEDED(device->CreateDepthStencilState(&s, &g_layerState));
        // The lines only leave a mark beside the kind. A part that is drawn in front of them later wipes it out.
        s.DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ZERO;
        s.StencilWriteMask = 0x80;
        ok = ok && SUCCEEDED(device->CreateDepthStencilState(&s, &g_wireState));
    }
    device->Release();
    Log("Visuals: %s a %ux%u layer for the %s", ok ? "made" : "could not make", width, height, &l == g_layers ? "characters" : "weapons and vehicles");
    if (!ok) { DropLayers(); g_layerFailed = true; }
    return ok;
}

// The surface goes back a little, so that the lines of its triangles are always in front of it. Call with g_modelLock held.
const Rasters* FindRasters(ID3D11DeviceContext* context, ID3D11RasterizerState* own) {
    auto it = g_rasters.find(own);
    if (it != g_rasters.end()) return &it->second;
    D3D11_RASTERIZER_DESC d = {};
    d.FillMode = D3D11_FILL_SOLID;
    d.CullMode = D3D11_CULL_BACK;
    d.DepthClipEnable = TRUE;
    if (own) own->GetDesc(&d);
    D3D11_RASTERIZER_DESC lines = d;
    lines.FillMode = D3D11_FILL_WIREFRAME;
    lines.MultisampleEnable = lines.AntialiasedLineEnable = FALSE;
    d.DepthBias -= 64;  // near is 1
    d.SlopeScaledDepthBias -= 1;
    Rasters made = {};
    ID3D11Device* device = nullptr;
    context->GetDevice(&device);
    bool ok = SUCCEEDED(device->CreateRasterizerState(&d, &made.solid)) && SUCCEEDED(device->CreateRasterizerState(&lines, &made.wires));
    device->Release();
    if (!ok) { Drop(made.solid); return nullptr; }
    if (own) own->AddRef();
    return &(g_rasters[own] = made);
}

// The view that belongs to a depth texture, made when it is new. Call with the lock held.
View* FindView(ID3D11Texture2D* source, ID3D11ShaderResourceView* srv, ID3D11Buffer* camera) {
    D3D11_TEXTURE2D_DESC td;
    D3D11_BUFFER_DESC bd;
    source->GetDesc(&td);
    camera->GetDesc(&bd);
    if (td.SampleDesc.Count != 1 || td.ArraySize != 1 || bd.ByteWidth < 44 * 16) return nullptr;
    for (View& v : g_views)
        if (v.width == td.Width && v.height == td.Height && v.format == td.Format && v.bytes == bd.ByteWidth) return &v;
    if (g_views.size() >= 8) {
        auto oldest = std::min_element(g_views.begin(), g_views.end(), [](const View& a, const View& b) { return a.frame < b.frame; });
        DropView(*oldest);
        g_views.erase(oldest);
    }
    View v = {td.Width, td.Height, bd.ByteWidth, td.Format, nullptr, nullptr, nullptr, -1};
    D3D11_SHADER_RESOURCE_VIEW_DESC sd;
    srv->GetDesc(&sd);
    td.Usage = D3D11_USAGE_DEFAULT;
    td.BindFlags &= D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_DEPTH_STENCIL;
    td.MiscFlags = 0;
    td.CPUAccessFlags = 0;
    bd.Usage = D3D11_USAGE_DEFAULT;
    bd.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
    bd.CPUAccessFlags = bd.MiscFlags = 0;
    ID3D11Device* device = nullptr;
    source->GetDevice(&device);
    bool ok = SUCCEEDED(device->CreateTexture2D(&td, nullptr, &v.depth)) && SUCCEEDED(device->CreateShaderResourceView(v.depth, &sd, &v.srv)) &&
              SUCCEEDED(device->CreateBuffer(&bd, nullptr, &v.camera));
    device->Release();
    Log("Visuals: %s the depth of a %ux%u view, format %d", ok ? "copying" : "could not copy", v.width, v.height, int(v.format));
    if (!ok) DropView(v);
    g_views.push_back(v);  // also when it failed, so that it is not tried again every time
    return &g_views.back();
}

int GroupOf(const entities::Person& p) {
    using namespace entities;
    if (p.self) return kSelf;
    if (p.kind == entities::kVehicle) return kVehicles;
    if (p.kind == entities::kAnimal) return kAnimals;
    return p.relation == kHostile ? kHostiles : p.relation == kFriendly || p.relation == kAllied ? kFriendlies : kNeutrals;
}

bool Shown(const entities::Person& p) {
    if (p.distance > settings.distance) return false;
    if (entities::SitsIn(p)) return false;
    return settings.groups[GroupOf(p)].Any();
}

// Whether the player's arms or weapon are to be painted.
bool Hands() { return entities::FirstPerson() && (settings.groups[kArms].Model() || settings.groups[kWeapon].Model()); }

template <typename T>
bool Fill(ID3D11DeviceContext* context, ID3D11Buffer* buffer, const T* data, size_t count) {
    D3D11_MAPPED_SUBRESOURCE m;
    if (FAILED(context->Map(buffer, 0, D3D11_MAP_WRITE_DISCARD, 0, &m))) return false;
    memcpy(m.pData, data, count * sizeof(T));
    context->Unmap(buffer, 0);
    return true;
}

// How far the picture can be from the bones because somebody moves quickly, such as on a vehicle: the way of two frames.
float Lag(const entities::Person& p) {
    struct Seen { float at[3]; double time; float speed; };
    static std::unordered_map<uint64_t, Seen> seen;
    LARGE_INTEGER now, second;
    QueryPerformanceCounter(&now);
    QueryPerformanceFrequency(&second);
    const double time = double(now.QuadPart) / double(second.QuadPart);
    if (seen.size() > 500) seen.clear();
    Seen& s = seen[p.id];
    float way = 0;
    for (int a = 0; a < 3; a++) way += (p.position[a] - s.at[a]) * (p.position[a] - s.at[a]);
    const double passed = time - s.time;
    if (way > 1e-6f || passed > 0.25) {
        s.speed = passed > 0.001 && passed < 0.25 ? std::sqrt(way) / float(passed) : 0;
        memcpy(s.at, p.position, sizeof(s.at));
        s.time = time;
    }
    return s.speed < 8 || s.speed > 120 ? 0 : std::min(s.speed * 0.033f, 1.2f);  // slower than 8 m/s there is room enough
}

std::vector<float> Rows(const std::vector<entities::Person>& people) {
    std::vector<float> rows;
    rows.reserve(people.size() * kRows * 4);
    for (const entities::Person& p : people) {
        // The closest others within reach, so that each pixel goes to the right person.
        constexpr int kOthers = 4;
        float reach[kOthers], other[kOthers];
        for (int i = 0; i < kOthers; i++) reach[i] = 2.5f * 2.5f, other[i] = -1;
        for (size_t k = 0; k < people.size(); k++) {
            const entities::Person& q = people[k];
            if (&q == &p || !q.skeleton || q.kind == entities::kVehicle) continue;
            float d = 0;
            for (int a = 0; a < 3; a++) d += (q.position[a] - p.position[a]) * (q.position[a] - p.position[a]);
            if (d >= reach[kOthers - 1]) continue;
            int slot = kOthers - 1;
            for (; slot > 0 && d < reach[slot - 1]; slot--) reach[slot] = reach[slot - 1], other[slot] = other[slot - 1];
            reach[slot] = d;
            other[slot] = float(k);
        }
        rows.insert(rows.end(), &p.joints[0][0], &p.joints[0][0] + entities::kJoints * 4);
        rows.insert(rows.end(), {p.position[0], p.position[1], p.position[2], p.skeleton ? 1.0f + Lag(p) : 0.0f});
        rows.insert(rows.end(), {p.maxHealth > 0 ? std::min(1.0f, p.health / p.maxHealth) : 0, p.maxHealth > 0 ? 1.0f : 0.0f, other[0], other[1]});
        rows.insert(rows.end(), {float(GroupOf(p)), float(p.kind), other[2], other[3]});
    }
    return rows;
}

Look MakeLook(float width, float height) {
    const Settings& s = settings;
    Look look = {};
    look.screen[0] = width;
    look.screen[1] = height;
    look.screen[2] = height / 1080;
    auto color = [](float (&out)[4], const float (&c)[3], float a) { memcpy(out, fade::Now(c), sizeof(c)); out[3] = a; };
    for (int g = 0; g < kStyles; g++) {
        color(look.visible[g], s.groups[g].visible, s.strength);
        color(look.hidden[g], s.groups[g].hidden, s.strength);
        color(look.box[g], s.groups[g].box, 1);
        const Style& style = s.groups[g];
        color(look.bones[g], style.bones, style.skeleton);
        const float use[4] = {float(style.chams), float(style.boxStyle), 0, float(style.throughWalls)};
        memcpy(look.use[g], use, sizeof(use));
        look.mode[g][0] = float(style.mode);
        look.mode[g][2] = float(style.camo);
        look.mode[g][3] = style.camoBright;
        look.mode[g][1] = std::min(s.wireWidth * std::max(height / 1080, 1.0f), 7.0f);
        color(look.fill[g], style.fill, style.filled);
        color(look.glow[g], style.glow, style.outline);
        look.spread[g][0] = std::min(style.thickness * std::max(height / 1080, 0.5f), 100.0f);
        look.spread[g][1] = style.strength;
        look.spread[g][2] = style.boxWidth * height / 1080;
        look.spread[g][3] = std::max(style.boneWidth * height / 1080, 1.0f);
        if (style.outline) look.pass[1] = std::max(look.pass[1], look.spread[g][0]);
    }
    look.more[1] = float(GetTickCount64() % 1000000) / 1000;
    look.more[3] = -1;
    return look;
}

void Pass(ID3D11VertexShader* vs, ID3D11PixelShader* ps, UINT instances) {
    g_deferred->VSSetShader(vs, nullptr, 0);
    g_deferred->PSSetShader(ps, nullptr, 0);
    g_deferred->DrawInstanced(6, instances, 0, 0);
}

// Everything is drawn through a context of our own: running its list puts the game's state back by itself.
bool Begin(ID3D11RenderTargetView* target, ID3D11Buffer* camera, const std::vector<float>& rows, const Look& look) {
    ID3D11DeviceContext* c = g_deferred;
    if (!Fill(c, g_people, rows.data(), rows.size()) || !Fill(c, g_look, &look, 1)) return false;
    D3D11_VIEWPORT vp = {0, 0, look.screen[0], look.screen[1], 0, 1};
    ID3D11Buffer* constants[2] = {camera, g_look};
    c->OMSetRenderTargets(1, &target, nullptr);
    c->OMSetBlendState(g_blend, nullptr, ~0u);
    c->OMSetDepthStencilState(g_noDepth, 0);
    c->RSSetState(g_raster);
    c->RSSetViewports(1, &vp);
    c->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    c->VSSetConstantBuffers(0, 2, constants);
    c->PSSetConstantBuffers(0, 2, constants);
    c->VSSetShaderResources(0, 1, &g_peopleView);
    c->PSSetShaderResources(0, 1, &g_peopleView);
    if (g_usesCamo) {
        c->PSSetShaderResources(31, 1, &g_camosView);
        c->PSSetShaderResources(11, 20, camo::Images());
        if (camo::kSlots > 20) c->PSSetShaderResources(32, camo::kSlots - 20, camo::Images() + 20);
    }
    c->PSSetSamplers(0, 1, &g_repeat);
    return true;
}
// After Begin, whose viewport and target it uses.
void DrawLabels(const Letters& letters, const std::vector<labels::Quad>& quads) {
    size_t count = std::min(quads.size(), size_t(kMaxQuads));
    if (!count || !Fill(g_deferred, g_quads, quads.data(), count)) return;
    g_deferred->VSSetShaderResources(9, 1, &g_quadsView);
    g_deferred->PSSetShaderResources(10, 1, &letters.view);
    Pass(g_quadVS, g_quadPS, UINT(count));
}
void End(ID3D11DeviceContext* context) {
    ID3D11CommandList* list = nullptr;
    if (FAILED(g_deferred->FinishCommandList(FALSE, &list))) return;
    perf::BeginVisuals(context);
    context->ExecuteCommandList(list, TRUE);
    perf::EndVisuals(context);
    list->Release();
}

// Four rows for each piece of each tracer, see Trails in the shader. The newest come last and stay.
bool AimCircle() { return settings.circle.on && cheats::settings.Aims() && cheats::settings.aimDegrees <= 60; }
bool AuraCircle() { return settings.ring.on && cheats::settings.aura; }
std::vector<float> TrailRows(float height) {
    static std::vector<entities::Shot> shots;
    const Tracers& t = settings.tracers;
    std::vector<float> rows;
    if (AimCircle()) {
        const float* c = fade::Now(entities::HasTarget() ? settings.circle.found : settings.circle.color);
        float size = std::tan(cheats::settings.aimDegrees / 57.29578f);
        constexpr int kPieces = 72;
        for (int i = 0; i < kPieces; i++) {
            float a = 6.2831853f * i / kPieces, b = 6.2831853f * (i + 1) / kPieces;
            rows.insert(rows.end(), {0, 0, 0, 3, std::cos(a) * size, std::sin(a) * size, std::cos(b) * size, std::sin(b) * size, c[0], c[1], c[2], 0.6f, settings.circle.width, 0, 0, 0});
        }
    }
    // A line through points, three numbers each.
    auto line = [&](const float* points, int count, const float* c, float strength, float width) {
        for (int i = 0; i + 1 < count; i++, points += 3)
            rows.insert(rows.end(), {points[0], points[1], points[2], 1, points[3], points[4], points[5], 1, c[0], c[1], c[2], strength, width, 0, 0, 0});
    };
    static std::vector<float> ring;
    if (AuraCircle() && entities::AuraRing(ring)) line(ring.data(), int(ring.size() / 3), fade::Now(settings.ring.color), 1, settings.ring.width);
    auto strengthOf = [&](const entities::Shot& s) { return std::min(1 - (s.ended - t.show) / std::max(t.fade, 0.01f), 1.0f); };
    const Throws& w = settings.throws;
    if (w.mine || w.others) {
        entities::Throws(shots);
        for (const entities::Shot& s : shots)
            if (strengthOf(s) > 0) line(s.points[0].data(), s.count, fade::Now(s.mine ? w.mineColor : w.othersColor), strengthOf(s), w.width);
    }
    static entities::ThrowPath path;
    if (w.predict && entities::PredictThrow(path) && path.points.size() >= 6) {
        const float* c = fade::Now(path.somebody ? w.hitColor : w.pathColor);
        line(path.points.data(), int(path.points.size() / 3), c, 1, w.pathWidth);
        if (path.lands) {  // two rings that lie on the ground or the wall
            const float *end = &path.points[path.points.size() - 3], *n = path.normal;
            float side[3] = {n[1], -n[0], 0}, size = std::sqrt(side[0] * side[0] + side[1] * side[1]);
            if (size < 0.01f) side[0] = size = 1, side[1] = 0;
            for (float& x : side) x /= size;
            const float up[3] = {n[1] * side[2] - n[2] * side[1], n[2] * side[0] - n[0] * side[2], n[0] * side[1] - n[1] * side[0]};
            constexpr int kPieces = 32;
            for (float radius : {0.08f, 0.35f}) {
                float ring[(kPieces + 1) * 3];
                for (int i = 0; i <= kPieces; i++) {
                    float a = 6.2831853f * i / kPieces, x = std::cos(a) * radius, y = std::sin(a) * radius;
                    for (int k = 0; k < 3; k++) ring[i * 3 + k] = end[k] + n[k] * 0.03f + side[k] * x + up[k] * y;
                }
                line(ring, kPieces + 1, c, 1, w.pathWidth);
            }
        }
    }
    if (settings.kills.Any()) {
        static std::vector<entities::Kill> kills;
        entities::Kills(kills);
        killfx::Add(rows, kills, settings.kills, fade::Now(settings.kills.boltColor), fade::Now(settings.kills.bloodColor));
    }
    if (!t.Any()) return rows;
    entities::Shots(shots);
    const tracermark::Settings& mark = tracermark::settings;
    static std::vector<tracermark::Piece> pieces;
    if (mark.on) pieces = tracermark::Pieces(height);
    const float outline = tracermark::Outline(height), glow = tracermark::Glow(height);
    auto addMark = [&](const entities::Shot& s, float strength) {
        const float* m = fade::Now(mark.color);
        for (int black = outline > 0 ? 1 : 0; black >= 0; black--) {
            const float grown = black ? outline : 0;
            for (const tracermark::Piece& p : pieces)
                rows.insert(rows.end(), {s.mark[0], s.mark[1], s.mark[2], 4, p.x, p.y, p.ring ? p.wide : p.wide + grown, p.high + grown, black ? 0 : m[0], black ? 0 : m[1], black ? 0 : m[2],
                                         strength * mark.opacity, black ? 0 : glow, p.cosine, p.sine, p.ring ? 1.0f : 0.0f});
        }
    };
    for (const entities::Shot& s : shots) {
        float strength = strengthOf(s);
        if (mark.on && s.struck) {
            const float own = mark.ownTime ? std::min(1 - (s.ended - mark.show) / std::max(mark.fade, 0.01f), 1.0f) : strength;
            if (own > 0) addMark(s, own);
        }
        if (strength <= 0 || (t.hitsOnly && !s.struck)) continue;
        const float* c = fade::Now(s.mine ? t.mineColor : t.othersColor);
        line(s.points[0].data(), s.count, c, strength, t.width);
        for (size_t h = 0; t.holes && h < s.holes.size(); h++) {
            // A box whose sides follow the surface, as four edges in each of its directions.
            const float *at = s.holes[h].data(), *n = at + 3, half = t.holeSize / 200;
            float side[3] = {n[1], -n[0], 0}, size = std::sqrt(side[0] * side[0] + side[1] * side[1]);
            if (size < 0.01f) side[0] = size = 1, side[1] = 0;
            for (float& x : side) x /= size;
            const float up[3] = {n[1] * side[2] - n[2] * side[1], n[2] * side[0] - n[0] * side[2], n[0] * side[1] - n[1] * side[0]};
            const float* axes[3] = {n, side, up};
            for (int k = 0; k < 12; k++) {
                const float *along = axes[k / 4], *a = axes[(k / 4 + 1) % 3], *b = axes[(k / 4 + 2) % 3], x = k & 1 ? half : -half, y = k & 2 ? half : -half;
                float ends[6];
                for (int i = 0; i < 3; i++) {
                    const float middle = at[i] + a[i] * x + b[i] * y;
                    ends[i] = middle - along[i] * half;
                    ends[i + 3] = middle + along[i] * half;
                }
                line(ends, 2, fade::Now(t.holeColor), strength, t.holeWidth);
            }
        }
    }
    constexpr size_t kMost = kMaxTrails * kTrail;
    if (rows.size() > kMost) rows.erase(rows.begin(), rows.end() - kMost);
    return rows;
}

void Draw(ID3D11Texture2D* buffer, ID3D11DeviceContext* context, const View& view, const std::vector<entities::Person>& people, UINT count,
          const std::vector<float>& trails) {
    ID3D11RenderTargetView* target = nullptr;
    D3D11_TEXTURE2D_DESC td;
    buffer->GetDesc(&td);
    if (FAILED(g_device->CreateRenderTargetView(buffer, nullptr, &target))) return;

    const Settings& s = settings;
    Look look = MakeLook(float(td.Width), float(td.Height));
    look.sample[2] = s.tracers.throughWalls ? 0.35f : 0;
    look.scene[0] = float(view.width);
    look.scene[1] = float(view.height);
    look.scene[2] = s.distance;
    look.scene[3] = float(people.size());
    look.more[0] = entities::FirstPerson() ? 1.0f : 0.0f;
    entities::Grip grip;
    if (entities::CurrentGrip(grip)) memcpy(look.grips, grip.rows, sizeof(look.grips));
    for (size_t i = 0; i < people.size(); i++)
        if (entities::SitsIn(people[i])) look.more[3] = float(i);

    ID3D11DeviceContext* c = g_deferred;
    AcquireSRWLockShared(&g_modelLock);
    auto fits = [&](const Layer& l) { return l.depth && l.width == view.width && l.height == view.height; };
    const bool things = fits(g_layers[1]), model = (fits(g_layers[0]) && g_layers[0].Used()) || (things && g_layers[1].Used());
    if (Begin(target, view.camera, Rows(people), look)) {
        ID3D11ShaderResourceView* resources[5] = {view.srv};
        for (const Layer& l : g_layers) if (fits(l) && l.Used()) c->CopyResource(l.textures[3], l.textures[2]);
        if (fits(g_layers[0])) memcpy(resources + 1, g_layers[0].views, sizeof(g_layers[0].views));
        if (things) c->PSSetShaderResources(60, 4, g_layers[1].views);
        c->VSSetShaderResources(1, 5, resources);
        c->PSSetShaderResources(1, 5, resources);
        // The shaders leave out the groups that do not have it switched on.
        bool skeleton = false, boxes = false, around = false;
        for (const Style& g : s.groups) {
            skeleton = skeleton || g.skeleton;
            boxes = boxes || g.boxStyle;
            around = around || g.Around();
        }
        // The models of the groups that have something on: their chams, or their shapes for the outline.
        auto models = [&](bool Style::*on) {
            bool any = false;
            for (const Style& g : s.groups) any = any || g.*on;
            if (model && s.groups[kVehicles].*on) Pass(g_fullVS, g_vehiclePS, 1);
            if (model && Hands() && (s.groups[kArms].*on || s.groups[kWeapon].*on)) Pass(g_fullVS, g_handsPS, 1);
            if (model && any) Pass(g_modelVS, g_modelPS, count);
        };
        if (look.pass[1] > 0 && model && MakeShapes(g_device, td.Width, td.Height)) {
            Look shapes = look;
            shapes.pass[0] = 1;
            for (int g = 0; g < kStyles; g++) shapes.use[g][0] = float(s.groups[g].outline);
            const float none[4] = {};
            for (auto* t : g_shapes.targets) c->ClearRenderTargetView(t, none);
            if (Fill(c, g_look, &shapes, 1)) {
                c->OMSetRenderTargets(1, &g_shapes.targets[0], nullptr);
                models(&Style::outline);
                c->OMSetRenderTargets(1, &g_shapes.targets[1], nullptr);
                c->PSSetShaderResources(7, 1, &g_shapes.views[0]);
                // The next two look around at every pixel, so they only run where a shape is near.
                const UINT tiles = FindTiles(c, td.Width, td.Height);
                Pass(tiles ? g_tileVS : g_fullVS, g_rowPS, tiles ? tiles : 1);
                c->OMSetRenderTargets(1, &target, nullptr);
                c->PSSetShaderResources(8, 1, &g_shapes.views[1]);
                Pass(tiles ? g_tileVS : g_fullVS, g_glowPS, tiles ? tiles : 1);
            }
            Fill(c, g_look, &look, 1);
        }
        models(&Style::chams);
        if (skeleton) Pass(g_lineVS, g_linePS, count * kLines);
        if (boxes) Pass(g_boxVS, g_boxPS, count);
        const Letters* letters = around ? LettersFor(0, std::max(11, int(td.Height * 13 / 1080.0f + 0.5f))) : nullptr;
        if (letters) {
            static std::vector<labels::Quad> quads;
            quads.clear();
            for (UINT i = 0; i < count && quads.size() < kMaxQuads; i++) labels::Add(s.groups[GroupOf(people[i])], people[i], int(i), letters->font, look.screen[2], quads, nullptr);
            DrawLabels(*letters, quads);
        }
        if (!trails.empty() && Fill(c, g_trails, trails.data(), trails.size())) {
            c->VSSetShaderResources(6, 1, &g_trailsView);
            Pass(g_trailVS, g_trailPS, UINT(trails.size() / kTrail));
        }
    }
    ReleaseSRWLockShared(&g_modelLock);
    End(context);
    target->Release();
}

// ---------------------------------------------------------------- preview

void DropSample() {
    Drop(g_sample.texture);
    Drop(g_sample.target);
    Drop(g_sample.view);
    Drop(g_sample.camera);
}

// The figure for the preview at 0, 0, 0. It turns to and fro: swing goes from -1 to 1.
entities::Person Model(int group, float swing) {
    using namespace entities;
    static const float kPose[kJoints][3] = {  // to its left, ahead, up
        {0, 0, 1.0f}, {0, 0, 1.12f}, {0, .01f, 1.26f}, {0, .01f, 1.4f}, {0, 0, 1.53f}, {0, .02f, 1.6f},
        {.06f, 0, 1.45f}, {.19f, 0, 1.43f}, {.3f, -.03f, 1.18f}, {.36f, .09f, .95f}, {-.06f, 0, 1.45f}, {-.19f, 0, 1.43f}, {-.3f, -.03f, 1.18f}, {-.36f, .09f, .95f},
        {.09f, 0, .95f}, {.13f, .03f, .51f}, {.17f, -.02f, .09f}, {-.09f, 0, .95f}, {-.12f, .05f, .51f}, {-.15f, .04f, .09f}};
    static const float kWolf[kJoints][3] = {
        {0, 0, .87f}, {0, .95f, .96f}, {0, .7f, 1.13f}, {.07f, .62f, 1.2f}, {-.07f, .62f, 1.2f}, {0, -.86f, .5f}, {0, -.45f, .85f},
        {.14f, .33f, .7f}, {.1f, .33f, .04f}, {.1f, -.48f, .04f}, {0, .34f, .9f}, {-.14f, .33f, .7f}, {-.1f, .33f, .04f}, {-.1f, -.48f, .04f}};
    Person p = {};
    bool car = group == kVehicles, wolf = group == kAnimals;
    p.kind = car ? entities::kVehicle : wolf ? kAnimal : kHuman;
    p.self = group >= kSelf;
    p.relation = group == kHostiles ? kHostile : group == kFriendlies ? kFriendly : kNeutral;
    p.skeleton = true;
    p.health = 70;
    p.maxHealth = 100;
    if (p.kind == kHuman) snprintf(p.weapon, sizeof(p.weapon), "AR-C");
    p.distance = 35;
    float turn = car || wolf ? 0.9f + 0.5f * swing : group > kSelf ? 2.3f + 0.35f * swing : 0.65f * swing;
    float left[2] = {std::cos(turn), std::sin(turn)}, ahead[2] = {left[1], -left[0]};
    for (int j = 0; j < (car ? 8 : wolf ? 14 : int(kJoints)); j++) {
        float at[3] = {j & 2 ? 0.98f : -0.98f, j & 1 ? 2.4f : -2.4f, j & 4 ? 1.72f : 0.0f};
        if (!car) memcpy(at, wolf ? kWolf[j] : kPose[j], sizeof(at));
        p.joints[j][0] = left[0] * at[0] + ahead[0] * at[1];
        p.joints[j][1] = left[1] * at[0] + ahead[1] * at[1];
        p.joints[j][2] = at[2];
        p.joints[j][3] = 1;
    }
    return p;
}

// The rectangle around the figure in all its turns, in pixels. The same sums as Rectangle in the shader.
void BoxOf(int group, const float (&clip)[4][4], float width, float height, float (&out)[4]) {
    out[0] = out[1] = 1e6f;
    out[2] = out[3] = -1e6f;
    for (int turn = -4; turn <= 4; turn++) {
        entities::Person p = Model(group, float(turn) / 4);
        for (int j = 0; j <= entities::kJoints; j++) {
            bool top = j == entities::kJoints;
            if (top && p.kind != entities::kHuman) break;
            const float* at = p.joints[top ? int(entities::kHead) : j];
            if (at[3] == 0) continue;
            float v[4] = {at[0], at[1], at[2] + (top ? 0.15f : 0), 1}, c[4] = {};
            for (int row = 0; row < 4; row++) for (int k = 0; k < 4; k++) c[row] += clip[row][k] * v[k];
            float pad = (p.kind == entities::kVehicle ? 0 : p.kind == entities::kAnimal ? 0.18f : 0.1f) * clip[1][2] * 0.5f * height / c[3];
            float x = (c[0] / c[3] * 0.5f + 0.5f) * width, y = (c[1] / c[3] * -0.5f + 0.5f) * height;
            out[0] = std::min(out[0], x - pad);
            out[1] = std::min(out[1], y - pad);
            out[2] = std::max(out[2], x + pad);
            out[3] = std::max(out[3], y + pad);
        }
    }
    for (float& v : out) v = std::round(v);
}

void DrawSample(ID3D11Device* device, ID3D11DeviceContext* context) {
    // The largest shader by far, so it is only compiled once somebody looks at a preview.
    static bool failed = false;
    if (!g_previewPS && (failed || !MakePS(device, "PreviewPS", &g_previewPS))) {
        failed = true;
        return;
    }
    // Twice as large as shown, which smooths the edges.
    UINT width = g_sample.width * 2, height = g_sample.height * 2;
    D3D11_TEXTURE2D_DESC td = {};
    if (g_sample.texture) g_sample.texture->GetDesc(&td);
    if (td.Width != width || td.Height != height) {
        DropSample();
        td = {width, height, 1, 1, DXGI_FORMAT_R8G8B8A8_UNORM, {1, 0}, D3D11_USAGE_DEFAULT, D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE, 0, 0};
        D3D11_BUFFER_DESC bd = {44 * 16, D3D11_USAGE_DYNAMIC, D3D11_BIND_CONSTANT_BUFFER, D3D11_CPU_ACCESS_WRITE, 0, 0};
        if (FAILED(device->CreateTexture2D(&td, nullptr, &g_sample.texture)) || FAILED(device->CreateBuffer(&bd, nullptr, &g_sample.camera)) ||
            FAILED(device->CreateRenderTargetView(g_sample.texture, nullptr, &g_sample.target)) ||
            FAILED(device->CreateShaderResourceView(g_sample.texture, nullptr, &g_sample.view))) {
            DropSample();
            return;
        }
    }
    // The same numbers that the game gives for its own camera, here looking along Y from this far away.
    bool car = g_sample.group == kVehicles, wolf = g_sample.group == kAnimals;
    float away = car ? 9.0f : 4.5f, up = car ? 0.95f : wolf ? 0.65f : g_sample.group > kSelf ? 0.88f : 0.9f, aspect = float(width) / float(height), nearest = 0.1f;
    bool hands = g_sample.group > kSelf;
    float across = car ? 7.6f : hands ? 1.1f : wolf ? 3.1f : std::max(1.9f, 2.75f * aspect);  // how many meters fit into the picture
    float fx = 2 * away / across, fy = fx * aspect;
    float camera[44][4] = {{1 / fx}, {0, 1 / fy}, {0, 0, 0, 1}, {0, 0, 1 / nearest, 0}, {1, 0, 0, 0}, {0, 0, 1, -away}, {0, 1, 0, up}, {0, 0, 0, 1}};
    const float clip[4][4] = {{fx, 0, 0, 0}, {0, 0, fy, -fy * up}, {0, 0, 0, nearest}, {0, 1, 0, away}}, eye[4] = {0, -away, up, 0};
    memcpy(camera[16], clip, sizeof(clip));
    memcpy(camera[43], eye, sizeof(eye));

    const Settings& s = settings;
    Look look = MakeLook(float(width), float(height));
    look.screen[2] = 2;  // the preview is shown at half its size
    const float sample[4] = {float(g_sample.group), g_sample.occluded ? 1.0f : 0.0f, 0, 0};
    memcpy(look.sample, sample, sizeof(sample));
    for (auto& m : look.mode) m[1] = s.wireWidth * 2;
    for (int g = 0; g < kStyles; g++) look.spread[g][0] = s.groups[g].thickness * 2, look.spread[g][2] = s.groups[g].boxWidth * 2, look.spread[g][3] = s.groups[g].boneWidth * 2;
    if (!hands) BoxOf(g_sample.group, clip, float(width), float(height), look.fixed);
    float swing = std::sin(float(GetTickCount64() % 1000000) / (car || wolf ? 2600 : hands ? 1900 : 1600));
    entities::Person figure = Model(g_sample.group, swing);
    // The texts, and where all of it is for the menu.
    PreviewPlaces& places = g_sample.places;
    places = {};
    const Letters* letters = g_sample.group < kGroups ? LettersFor(1, int(26 * g_sample.scale + 0.5f)) : nullptr;
    std::vector<labels::Quad> quads;
    std::vector<labels::Room> rooms;
    if (letters) labels::Add(s.groups[g_sample.group], figure, 0, letters->font, look.screen[2], quads, &rooms);
    const float whole[4] = {float(width), float(height), float(width), float(height)};
    for (int i = 0; i < 4; i++) places.box[i] = look.fixed[i] / whole[i];
    for (const labels::Room& r : rooms) {
        places.shown[r.element] = true;
        for (int i = 0; i < 4; i++) {
            float from = look.fixed[i & 1], to = look.fixed[2 + (i & 1)];
            places.elements[r.element][i] = (from + (to - from) * r.points[i] + r.pixels[i]) / whole[i];
        }
    }
    const float black[4] = {0, 0, 0, 1};
    g_deferred->ClearRenderTargetView(g_sample.target, black);
    if (Fill(g_deferred, g_sample.camera, camera, 44) && Begin(g_sample.target, g_sample.camera, Rows({figure}), look)) {
        Pass(g_fullVS, g_previewPS, 1);
        if (!hands) Pass(g_lineVS, g_linePS, kLines);
        if (!hands) Pass(g_boxVS, g_boxPS, 1);
        if (letters) DrawLabels(*letters, quads);
    }
    End(context);
}

}  // namespace

const PreviewPlaces& PlacesInPreview() { return g_sample.places; }
void WantPreview(UINT width, UINT height, float scale, int group, bool occluded) {
    g_sample.wanted = width > 0 && height > 0 && width < 2000 && height < 2000;
    g_sample.width = width;
    g_sample.height = height;
    g_sample.scale = scale;
    g_sample.group = group;
    g_sample.occluded = occluded;
}
ID3D11ShaderResourceView* Preview() { return g_sample.view; }

// ---------------------------------------------------------------- settings

static const char* const kGroupKeys[kStyles] = {"hostile", "friendly", "neutral", "animal", "vehicle", "self", "arms", "weapon"};  // before the dot in the names of its settings
static const char* const kHudKeys[entities::kHudParts] = {"hud.crosshair", "hud.compass", "hud.health", "hud.ammo", "hud.missions", "hud.pickups", "hud.prompts", "hud.companions", "hud.wheel", "hud.rest", "hud.menus"};
static const char* const kSpotKeys[kElements] = {"bar", "number", "held", "distance"};  // the same, after the dot

static int HudKey(const char* key) {
    for (int i = 0; i < entities::kHudParts; i++) if (!strcmp(key, kHudKeys[i])) return i;
    return -1;
}

void Load(HMODULE self) {
    StartCompiling();
    for (int g = 0; g < kStyles; g++) {
        Style& c = settings.groups[g];
        auto add = [&](const char* key, float* rgb) { fade::Add((std::string(kGroupKeys[g]) + "." + key).c_str(), rgb); };
        add("visible", c.visible);
        add("hidden", c.hidden);
        add("box", c.box);
        add("bones", c.bones);
        add("fill", c.fill);
        add("glow", c.glow);
        add("text", c.text);
        memcpy(settings.groups[g].glow, c.visible, sizeof(c.glow));
    }
    fade::Add("tracers.mine", settings.tracers.mineColor);
    fade::Add("tracers.others", settings.tracers.othersColor);
    fade::Add("tracers.holes", settings.tracers.holeColor);
    fade::Add("throws.path", settings.throws.pathColor);
    fade::Add("throws.hit", settings.throws.hitColor);
    fade::Add("throws.mine", settings.throws.mineColor);
    fade::Add("throws.others", settings.throws.othersColor);
    fade::Add("aim.color", settings.circle.color);
    fade::Add("aim.found", settings.circle.found);
    fade::Add("aura.color", settings.ring.color);
    fade::Add("kills.lightning", settings.kills.boltColor);
    fade::Add("kills.blood", settings.kills.bloodColor);
    fade::Add("hud.all", settings.hud.all);
    for (int i = 0; i < entities::kHudParts; i++) fade::Add(kHudKeys[i], settings.hud.parts[i]);
    fade::Add("burning.color", settings.burning.color);
    wchar_t path[MAX_PATH];
    DWORD n = GetModuleFileNameW(self, path, MAX_PATH);
    if (!n || n >= MAX_PATH) return;
    g_file = path;
    g_file.resize(g_file.find_last_of(L'\\') + 1);
    g_file += L"visuals.ini";
    FILE* f = _wfopen(g_file.c_str(), L"r");
    if (!f) return;
    char line[256], key[32];
    float v[6];
    bool widths = false;
    Settings& s = settings;
    Tracers& t = s.tracers;
    // Files from before every group had its own switches: one of each, and whom to show.
    Style all;
    bool old = true, animals = true, boxes = false, corners = false, show[kGroups] = {true, false, false, true, true};
    while (fgets(line, sizeof(line), f)) {
        int count = sscanf(line, "%31s %f %f %f %f %f %f", key, &v[0], &v[1], &v[2], &v[3], &v[4], &v[5]) - 1;
        auto is = [&](const char* name, int values) { return count == values && !strcmp(key, name); };
        auto mode = [](float value) { return std::min(std::max(int(value), 0), int(camo::Available() ? kCamo : kDarkMatter)); };
        if (is("distance", 1)) s.distance = v[0];
        else if (is("tracers", 6)) {
            auto in = [](float value, float low, float high) { return value >= low ? std::min(value, high) : low; };
            t.mine = v[0] != 0;
            t.others = v[1] != 0;
            t.throughWalls = v[2] != 0;
            t.show = in(v[3], 0, 30);
            t.fade = in(v[4], 0, 30);
            t.width = in(v[5], 0.5f, 20);
            if (!widths) oldMark.width = s.throws.width = s.throws.pathWidth = s.circle.width = s.ring.width = t.width;  // from before each had its own
        }
        else if (is("widths", 5)) {
            float* const to[] = {&oldMark.width, &s.throws.width, &s.throws.pathWidth, &s.circle.width, &s.ring.width};
            for (int i = 0; i < 5; i++) *to[i] = v[i] >= 0.5f ? std::min(v[i], 20.0f) : 0.5f;
            widths = true;
        }
        else if (is("tracers.marks", 5)) {
            oldMark.known = true;
            oldMark.on = v[0] != 0;
            oldMark.size = v[1] >= 2 ? std::min(v[1], 60.0f) : 2;
            memcpy(oldMark.color, v + 2, 12);
        }
        else if (is("tracers.hits", 1)) t.hitsOnly = v[0] != 0;
        else if (is("tracers.holes", 6)) {
            t.holes = v[0] != 0;
            t.holeSize = v[1] >= 1 ? std::min(v[1], 200.0f) : 1;
            t.holeWidth = v[2] >= 0.5f ? std::min(v[2], 20.0f) : 0.5f;
            memcpy(t.holeColor, v + 3, 12);
        }
        else if (is("kills", 3)) s.kills.lightning = v[0] != 0, s.kills.blood = v[1] != 0, s.kills.enemiesOnly = v[2] != 0;
        else if (is("kills.lightning", 5)) {
            memcpy(s.kills.boltColor, v, 12);
            s.kills.boltSize = std::min(std::max(v[3], 0.3f), 4.0f);
            s.kills.boltTime = std::min(std::max(v[4], 0.2f), 5.0f);
        }
        else if (is("kills.blood", 5)) {
            memcpy(s.kills.bloodColor, v, 12);
            s.kills.bloodAmount = std::min(std::max(v[3], 0.2f), 4.0f);
            s.kills.bloodTime = std::min(std::max(v[4], 1.0f), 60.0f);
        }
        else if (is("aura.circle", 1)) s.ring.on = v[0] != 0;
        else if (is("aura.color", 3)) memcpy(s.ring.color, v, 12);
        else if (int part = count == 3 ? HudKey(key) + 1 : 0) memcpy(s.hud.parts[part - 1], v, 12);
        else if (is("hud", 2)) s.hud.on = v[0] != 0, s.hud.one = v[1] != 0;
        else if (is("hud.all", 3)) memcpy(s.hud.all, v, 12);
        else if (is("burning", 3)) {
            s.burning.on = v[0] != 0;
            s.burning.steps = std::min(std::max(v[1], -10.0f), 10.0f);
            s.burning.recolor = v[2] != 0;
        }
        else if (is("burning.width", 1)) s.burning.width = std::min(std::max(v[0], 1.0f), 10.0f);
        else if (is("burning.color", 3)) memcpy(s.burning.color, v, 12);
        else if (is("aim.circle", 1)) s.circle.on = v[0] != 0;
        else if (is("aim.color", 3)) memcpy(s.circle.color, v, 12);
        else if (is("aim.found", 3)) memcpy(s.circle.found, v, 12);
        else if (is("throws", 3)) {
            s.throws.predict = v[0] != 0;
            s.throws.mine = v[1] != 0;
            s.throws.others = v[2] != 0;
        }
        else if (is("throws.path", 3)) memcpy(s.throws.pathColor, v, 12);
        else if (is("throws.hit", 3)) memcpy(s.throws.hitColor, v, 12);
        else if (is("throws.mine", 3)) memcpy(s.throws.mineColor, v, 12);
        else if (is("throws.others", 3)) memcpy(s.throws.othersColor, v, 12);
        else if (is("tracers.mine", 3)) memcpy(t.mineColor, v, 12);
        else if (is("tracers.others", 3)) memcpy(t.othersColor, v, 12);
        else if (is("strength", 1)) s.strength = v[0];
        else if (is("wires", 1)) s.wireWidth = v[0] >= 1 ? std::min(v[0], 4.0f) : 1;
        else if (is("chams", 1)) all.chams = v[0] != 0;
        else if (is("walls", 1)) all.throughWalls = v[0] != 0;
        else if (is("boxes", 1)) boxes = v[0] != 0;
        else if (is("skeleton", 1)) all.skeleton = v[0] != 0;
        else if (is("health", 1)) all.spots[kHealthBar].on = v[0] != 0;
        else if (is("mode", 1)) all.mode = mode(v[0]);
        else if (is("corners", 1)) corners = v[0] != 0;
        else if (is("animals", 1)) animals = v[0] != 0;
        else if (is("who", 1)) { show[kNeutrals] = v[0] >= 1; show[kFriendlies] = v[0] >= 2; }
        else if (is("visible", 3)) memcpy(s.groups[kHostiles].visible, v, 12);
        else if (is("hidden", 3)) memcpy(s.groups[kHostiles].hidden, v, 12);
        else if (is("box", 3)) memcpy(s.groups[kHostiles].box, v, 12);
        else if (is("bones", 3)) for (Style& g : s.groups) memcpy(g.bones, v, 12);
        else for (int g = 0; g < kStyles; g++) {
            size_t n = strlen(kGroupKeys[g]);
            if (strncmp(key, kGroupKeys[g], n) || key[n] != '.') continue;
            const char* name = key + n + 1;
            Style& c = s.groups[g];
            if (count == 1 && g < kGroups && !strcmp(name, "show")) show[g] = v[0] != 0;
            if (count == 6 && !strcmp(name, "use")) {
                old = false;
                c.chams = v[0] != 0;
                c.mode = mode(v[1]);
                c.throughWalls = v[2] != 0;
                c.boxStyle = std::min(std::max(int(v[3]), 0), int(kCorners));
                c.skeleton = v[4] != 0;
                c.spots[kHealthBar].on = v[5] != 0;
            }
            for (int e = 0; e < kElements; e++)
                if (count == 3 && !strcmp(name, kSpotKeys[e])) c.spots[e] = {v[0] != 0, std::min(std::max(int(v[1]), 0), kSides - 1), std::min(std::max(int(v[2]), 0), 100)};
            if (count == 1 && !strcmp(name, "filled")) c.filled = v[0] != 0;
            if (count == 2 && !strcmp(name, "camo")) {
                if (v[0] >= 0 && v[0] < camo::kCamos) c.camo = int(v[0]);
                c.camoBright = v[1] >= 0.1f ? std::min(v[1], 5.0f) : 1;
            }
            if (count == 3 && !strcmp(name, "outline")) {
                c.outline = v[0] != 0;
                c.thickness = v[1] >= 1 ? std::min(v[1], 30.0f) : 1;
                c.strength = v[2] >= 0.1f ? std::min(v[2], 5.0f) : 0.1f;
            }
            if (count == 3 && !strcmp(name, "widths")) {
                float* const to[] = {&c.boxWidth, &c.boneWidth, &c.barWidth};
                for (int i = 0; i < 3; i++) *to[i] = v[i] >= 0.5f ? std::min(v[i], 20.0f) : 0.5f;
            }
            float* color = !strcmp(name, "text") ? c.text : !strcmp(name, "glow") ? c.glow : !strcmp(name, "fill") ? c.fill : !strcmp(name, "visible") ? c.visible : !strcmp(name, "hidden") ? c.hidden : !strcmp(name, "box") ? c.box : !strcmp(name, "bones") ? c.bones : nullptr;
            if (count == 3 && color) memcpy(color, v, 12);
        }
    }
    fclose(f);
    if (!old) return;
    show[kAnimals] = animals;
    for (int g = 0; g < kGroups; g++) {
        Style& c = s.groups[g];
        c.mode = all.mode;
        c.throughWalls = all.throughWalls;
        c.chams = show[g] && all.chams;
        c.boxStyle = !show[g] || !boxes ? kNoBox : corners ? kCorners : kFullBox;
        c.skeleton = show[g] && all.skeleton;
        c.spots[kHealthBar].on = show[g] && all.spots[kHealthBar].on;
    }
}

void Save() {
    if (g_file.empty()) return;
    FILE* f = _wfopen(g_file.c_str(), L"w");
    if (!f) { Log("Could not write visuals.ini"); return; }
    const Settings& s = settings;
    fprintf(f, "distance %f\nstrength %f\nwires %f\n", s.distance, s.strength, s.wireWidth);
    const Tracers& t = s.tracers;
    // the player's, the others', through walls, seconds shown, seconds fading, width
    fprintf(f, "tracers %d %d %d %f %f %f\n", t.mine, t.others, t.throughWalls, t.show, t.fade, t.width);
    // the hitmarkers of older versions, thrown things, their prediction, the circle for aiming, the range of the kill-aura
    fprintf(f, "widths %f %f %f %f %f\n", oldMark.width, s.throws.width, s.throws.pathWidth, s.circle.width, s.ring.width);
    fprintf(f, "tracers.mine %f %f %f\ntracers.others %f %f %f\n", t.mineColor[0], t.mineColor[1], t.mineColor[2], t.othersColor[0], t.othersColor[1], t.othersColor[2]);
    const Throws& w = s.throws;
    fprintf(f, "throws %d %d %d\n", w.predict, w.mine, w.others);
    auto thrown = [&](const char* key, const float (&c)[3]) { fprintf(f, "throws.%s %f %f %f\n", key, c[0], c[1], c[2]); };
    thrown("path", w.pathColor);
    thrown("hit", w.hitColor);
    thrown("mine", w.mineColor);
    thrown("others", w.othersColor);
    const Ring& a = s.ring;
    fprintf(f, "aura.circle %d\naura.color %f %f %f\n", a.on, a.color[0], a.color[1], a.color[2]);
    const entities::Burning& b = s.burning;
    fprintf(f, "burning %d %f %d\nburning.width %f\nburning.color %f %f %f\n", b.on, b.steps, b.recolor, b.width, b.color[0], b.color[1], b.color[2]);
    const killfx::Settings& k = s.kills;
    fprintf(f, "kills %d %d %d\nkills.lightning %f %f %f %f %f\n", k.lightning, k.blood, k.enemiesOnly, k.boltColor[0], k.boltColor[1], k.boltColor[2], k.boltSize, k.boltTime);
    fprintf(f, "kills.blood %f %f %f %f %f\n", k.bloodColor[0], k.bloodColor[1], k.bloodColor[2], k.bloodAmount, k.bloodTime);
    const Circle& o = s.circle;
    fprintf(f, "aim.circle %d\naim.color %f %f %f\naim.found %f %f %f\n", o.on, o.color[0], o.color[1], o.color[2], o.found[0], o.found[1], o.found[2]);
    fprintf(f, "tracers.hits %d\n", t.hitsOnly);
    fprintf(f, "hud %d %d\nhud.all %f %f %f\n", s.hud.on, s.hud.one, s.hud.all[0], s.hud.all[1], s.hud.all[2]);
    for (int i = 0; i < entities::kHudParts; i++) fprintf(f, "%s %f %f %f\n", kHudKeys[i], s.hud.parts[i][0], s.hud.parts[i][1], s.hud.parts[i][2]);
    fprintf(f, "tracers.holes %d %f %f %f %f %f\n", t.holes, t.holeSize, t.holeWidth, t.holeColor[0], t.holeColor[1], t.holeColor[2]);
    for (int g = 0; g < kStyles; g++) {
        const Style& c = s.groups[g];
        auto color = [&](const char* key, const float (&v)[3]) { fprintf(f, "%s.%s %f %f %f\n", kGroupKeys[g], key, v[0], v[1], v[2]); };
        // chams, their mode, through walls, box style, skeleton, health bar
        fprintf(f, "%s.use %d %d %d %d %d %d\n", kGroupKeys[g], c.chams, c.mode, c.throughWalls, c.boxStyle, c.skeleton, c.spots[kHealthBar].on);
        color("visible", c.visible);
        color("hidden", c.hidden);
        color("box", c.box);
        color("bones", c.bones);
        color("fill", c.fill);
        color("glow", c.glow);
        color("text", c.text);
        // on, side of the box, place in the order on that side
        for (int e = 0; g < kGroups && e < kElements; e++) fprintf(f, "%s.%s %d %d %d\n", kGroupKeys[g], kSpotKeys[e], c.spots[e].on, c.spots[e].side, c.spots[e].order);
        if (g < kGroups) fprintf(f, "%s.widths %f %f %f\n", kGroupKeys[g], c.boxWidth, c.boneWidth, c.barWidth);
        fprintf(f, "%s.outline %d %f %f\n", kGroupKeys[g], c.outline, c.thickness, c.strength);
        fprintf(f, "%s.filled %d\n%s.camo %d %f\n", kGroupKeys[g], c.filled, kGroupKeys[g], c.camo, c.camoBright);
    }
    fclose(f);
}

void SetSuspended(bool suspended) { g_suspended = suspended; }
Stats LastFrame() { return g_stats; }

// ---------------------------------------------------------------- hooks

void OnCreateCompute(ID3D11ComputeShader* shader, const void* code, SIZE_T size) {
    Slots slots;
    if (!FindSceneView(code, size, slots.constants, slots.depth)) return;
    uint64_t hash = shaders::HashOf(shader);
    AcquireSRWLockExclusive(&g_lock);
    g_lighting[hash] = slots;
    ReleaseSRWLockExclusive(&g_lock);
    InterlockedExchange(&g_haveLighting, 1);
}

void OnCreateVertex(ID3D11VertexShader* shader, const void* code, SIZE_T size) {
    bool skinned = IsSkinned(code, size);
    std::string names = Bindings(code, size);
    AcquireSRWLockExclusive(&g_modelLock);
    g_vertexNames[shader] = names;
    if (skinned) g_skinned.insert(shader);
    else g_skinned.erase(shader);  // the address of a deleted one can come back
    ReleaseSRWLockExclusive(&g_modelLock);
}

void OnCreatePixel(ID3D11PixelShader* shader) {
    std::string name = shaders::GameNameOf(shaders::HashOf(shader));
    Material kind = !name.compare(0, 9, "Character") ? kCharacter : !name.compare(0, 6, "Weapon") ? kWeaponMaterial : !name.compare(0, 7, "Vehicle") ? kVehicle : kNoMaterial;
    AcquireSRWLockExclusive(&g_modelLock);
    if (kind) g_materials[shader] = kind;
    else g_materials.erase(shader);
    ReleaseSRWLockExclusive(&g_modelLock);
}

std::string VertexNames(void* shader) {
    AcquireSRWLockShared(&g_modelLock);
    auto it = g_vertexNames.find(shader);
    std::string names = it == g_vertexNames.end() ? "?" : it->second;
    if (g_skinned.count(shader)) names += " (a character)";
    ReleaseSRWLockShared(&g_modelLock);
    return names;
}

bool WantsDraws() { return g_drawModels && g_viewSize; }

int KindOf(void* shader) {
    AcquireSRWLockShared(&g_modelLock);
    auto it = g_materials.find(shader);
    const int kind = it == g_materials.end() ? kNoMaterial : it->second;
    ReleaseSRWLockShared(&g_modelLock);
    return kind;
}

bool IsSkinnedShader(void* shader) {
    AcquireSRWLockShared(&g_modelLock);
    const bool is = g_skinned.count(shader) != 0;
    ReleaseSRWLockShared(&g_modelLock);
    return is;
}

ModelDraw::ModelDraw(ID3D11DeviceContext* context, bound::Draw& draw) : m_context(context) {
    if (!draw.Vertex() || !draw.Pixel()) return;
    const bool skinned = draw.Skinned();
    const int kind = draw.Kind();
    const bool known = skinned || kind == kCharacter || (kind == kVehicle && g_drawVehicles) || (kind == kWeaponMaterial && g_drawWeapons);
    if (!known) return;

    // Only the pass that prepares the lighting of the main picture: its second target holds normals.
    LONG size = g_viewSize;
    if (draw.WrongSize() == size) return;  // as at an earlier draw with the same targets
    context->OMGetRenderTargets(8, m_targets, &m_depth);
    UINT width = UINT(size) >> 16, height = UINT(size) & 0xFFFF;
    bool right = false;
    if (m_targets[0] && m_targets[1] && m_depth) {
        D3D11_RENDER_TARGET_VIEW_DESC rd;
        m_targets[1]->GetDesc(&rd);
        if (rd.Format == DXGI_FORMAT_R10G10B10A2_UNORM && rd.ViewDimension == D3D11_RTV_DIMENSION_TEXTURE2D) {
            ID3D11Resource* resource = nullptr;
            ID3D11Texture2D* texture = nullptr;
            m_targets[1]->GetResource(&resource);
            if (SUCCEEDED(resource->QueryInterface(IID_PPV_ARGS(&texture)))) {
                D3D11_TEXTURE2D_DESC td;
                texture->GetDesc(&td);
                right = td.Width == width && td.Height == height && td.SampleDesc.Count == 1;
                texture->Release();
            }
            resource->Release();
        }
    }
    if (right) {
        ID3D11UnorderedAccessView* uavs[4] = {};
        context->OMGetRenderTargetsAndUnorderedAccessViews(0, nullptr, nullptr, 4, 4, uavs);
        for (auto* u : uavs) if (u) { right = false; u->Release(); }  // these would be lost
    }
    if (!right) draw.WrongSize() = size;
    if (right) {
        AcquireSRWLockExclusive(&g_modelLock);
        Layer& layer = g_layers[kind == kWeaponMaterial || kind == kVehicle];
        if (!g_layerFailed && ((layer.depth && layer.width == width && layer.height == height) || MakeLayer(context, layer, width, height))) {
            m_active = true;
            m_layer = layer.depth;
            layer.used = g_frame;
            context->OMGetDepthStencilState(&m_state, &m_ref);
            // The game can tell the graphics card to skip what an earlier test found to be hidden. Not for the layer.
            context->GetPredication(&m_predicate, &m_predicateValue);
            if (m_predicate) context->SetPredication(nullptr, FALSE);
            context->OMSetRenderTargets(2, layer.targets, layer.depth);
            context->OMSetDepthStencilState(g_layerState, kind == kWeaponMaterial ? 1 : kind == kVehicle ? 2 : 0);
            // The kinds that have a wireframe, as bits. What only has bones may be anybody's.
            if (g_drawWires >> kind & 1) {
                context->RSGetState(&m_raster);
                if (const Rasters* r = FindRasters(context, m_raster)) {
                    context->RSSetState(r->solid);
                    m_wires = r->wires;
                }
            }
        }
        ReleaseSRWLockExclusive(&g_modelLock);
    }
    if (m_active) {
        InterlockedIncrement(&g_parts);
        static volatile LONG logged[2], skipped;
        if (m_predicate && !InterlockedExchange(&skipped, 1)) Log("Visuals: the graphics card may skip characters, but not in the layer");
        if (kind == kWeaponMaterial && g_drawWeapons && !InterlockedExchange(&logged[skinned], 1)) {
            D3D11_VIEWPORT v[D3D11_VIEWPORT_AND_SCISSORRECT_OBJECT_COUNT_PER_PIPELINE] = {};
            UINT count = 1;
            context->RSGetViewports(&count, v);
            Log("Visuals: a weapon %s bones, depths from %.3f to %.3f", skinned ? "with" : "without", v[0].MinDepth, v[0].MaxDepth);
        }
        return;
    }
    for (auto* t : m_targets) if (t) t->Release();
    if (m_depth) m_depth->Release();
}

bool ModelDraw::Wires() {
    if (!m_wires) return false;
    m_context->OMSetRenderTargets(0, nullptr, m_layer);
    m_context->OMSetDepthStencilState(g_wireState, 0x80);
    m_context->RSSetState(m_wires);
    return true;
}

ModelDraw::~ModelDraw() {
    if (!m_active) return;
    if (m_wires) m_context->RSSetState(m_raster);
    if (m_predicate) {
        m_context->SetPredication(m_predicate, m_predicateValue);
        m_predicate->Release();
    }
    if (m_raster) m_raster->Release();
    m_context->OMSetRenderTargets(8, m_targets, m_depth);
    m_context->OMSetDepthStencilState(m_state, m_ref);
    for (auto* t : m_targets) if (t) t->Release();
    if (m_depth) m_depth->Release();
    if (m_state) m_state->Release();
}

bool WantsDispatches() { return g_active && g_haveLighting; }

void BeforeDispatch(ID3D11DeviceContext* context) {
    ID3D11ComputeShader* shader = nullptr;
    context->CSGetShader(&shader, nullptr, nullptr);
    if (!shader) return;
    uint64_t hash = shaders::HashOf(shader);
    shader->Release();

    AcquireSRWLockExclusive(&g_lock);
    auto it = g_lighting.find(hash);
    if (it != g_lighting.end()) {
        ID3D11ShaderResourceView* srv = nullptr;
        ID3D11Buffer* camera = nullptr;
        context->CSGetShaderResources(UINT(it->second.depth), 1, &srv);
        context->CSGetConstantBuffers(UINT(it->second.constants), 1, &camera);
        if (srv && camera) {
            ID3D11Resource* resource = nullptr;
            ID3D11Texture2D* depth = nullptr;
            srv->GetResource(&resource);
            if (SUCCEEDED(resource->QueryInterface(IID_PPV_ARGS(&depth)))) {
                View* v = FindView(depth, srv, camera);
                if (v && v->srv && v->frame != g_frame) {  // the lighting runs several times with the same view
                    v->frame = g_frame;
                    context->CopyResource(v->depth, depth);
                    context->CopyResource(v->camera, camera);
                }
                depth->Release();
            }
            resource->Release();
        }
        if (srv) srv->Release();
        if (camera) camera->Release();
    }
    ReleaseSRWLockExclusive(&g_lock);
}

// ---------------------------------------------------------------- per frame

// The game copies its finished picture to the screen's buffer and then draws the HUD on top. What we draw belongs in between.
// That is found by the first draw into this buffer, which can come from another thread than Present.
enum { kNotYet, kBelowHud, kNoPicture };
volatile LONG g_shown;            // in this frame
ID3D11Texture2D* volatile g_screen;  // only to compare, there is no reference
SRWLOCK g_showLock = SRWLOCK_INIT;   // around everything that draws

// Everything that is not in the menu. Call with g_showLock held.
bool Show(ID3D11Texture2D* buffer, ID3D11DeviceContext* context) {
    Stats stats = {};
    stats.parts = g_stats.parts;
    static std::vector<entities::Person> people;
    static std::vector<entities::Place> places;
    if (settings.Any()) entities::Snapshot(people);
    else people.clear();
    D3D11_TEXTURE2D_DESC size;
    buffer->GetDesc(&size);
    const LONG frame = g_frame;
    std::vector<float> trails = TrailRows(float(size.Height));
    for (const entities::Person& p : people) if (!p.self) (p.kind == entities::kHuman ? stats.people : p.kind == entities::kAnimal ? stats.animals : stats.vehicles)++;
    // Those to show come first. The others are only needed to tell people apart.
    auto end = std::partition(people.begin(), people.end(), Shown);
    UINT shown = UINT(end - people.begin());
    if (people.size() > kMaxPeople) {
        std::sort(people.begin(), people.begin() + shown, [](auto& a, auto& b) { return a.distance < b.distance; });
        people.resize(kMaxPeople);
        shown = std::min(shown, kMaxPeople);
    }
    stats.shown = int(shown);
    places.clear();
    for (UINT i = 0; i < shown; i++) {
        const Style& g = settings.groups[GroupOf(people[i])];
        if (g.Model() && g.throughWalls) places.push_back(entities::PlaceOf(people[i]));
    }
    entities::KeepDrawn(places);

    AcquireSRWLockExclusive(&g_lock);
    const View* best = nullptr;  // reflections use smaller views
    for (const View& v : g_views)
        if (v.srv && frame - v.frame <= 2 && (!best || v.width * v.height > best->width * best->height)) best = &v;
    stats.camera = best != nullptr;
    if (best) InterlockedExchange(&g_viewSize, LONG(best->width << 16 | best->height));
    if (best && (shown || settings.groups[kVehicles].Model() || Hands() || !trails.empty())) Draw(buffer, context, *best, people, shown, trails);
    ReleaseSRWLockExclusive(&g_lock);

    g_stats = stats;
    return best != nullptr;
}

bool WaitsForHud() { return g_active && g_screen && g_shown == kNotYet; }

void AfterDraw(ID3D11DeviceContext* context, bound::Draw& draw) {
    ID3D11Texture2D* const screen = g_screen;
    if (draw.NotScreen() == screen) return;
    ID3D11RenderTargetView* target = nullptr;
    context->OMGetRenderTargets(1, &target, nullptr);
    if (!target) { draw.NotScreen() = screen; return; }
    ID3D11Resource* resource = nullptr;
    target->GetResource(&resource);
    target->Release();
    ID3D11Texture2D* buffer = nullptr;
    if (resource != static_cast<ID3D11Resource*>(screen)) draw.NotScreen() = screen;
    else resource->QueryInterface(IID_PPV_ARGS(&buffer));
    resource->Release();
    if (!buffer) return;
    if (InterlockedCompareExchange(&g_shown, kNoPicture, kNotYet) == kNotYet) {
        AcquireSRWLockExclusive(&g_showLock);
        if (g_device && !g_failed && g_active && Show(buffer, context)) InterlockedExchange(&g_shown, kBelowHud);
        ReleaseSRWLockExclusive(&g_showLock);
    }
    buffer->Release();
}

static void FrameNow(IDXGISwapChain* chain, ID3D11Device* device, ID3D11DeviceContext* context) {
    const LONG shown = InterlockedExchange(&g_shown, kNotYet);
    bool usable = !g_suspended && !g_failed, active = usable && (settings.Any() || settings.tracers.Any() || settings.throws.Any() || settings.kills.Any() || AimCircle() || AuraCircle());
    const Tracers& tracers = settings.tracers;
    InterlockedExchange(&g_active, active);
    entities::SetWanted(usable && settings.Any());
    float hud[entities::kHudParts][3];
    for (int i = 0; i < entities::kHudParts; i++) memcpy(hud[i], fade::Now(settings.hud.one ? settings.hud.all : settings.hud.parts[i]), sizeof(hud[i]));
    entities::SetHudColors(!g_suspended && settings.hud.on, hud);
    entities::Burning burning = settings.burning;
    burning.on = burning.on && !g_suspended;
    memcpy(burning.color, fade::Now(settings.burning.color), sizeof(burning.color));
    entities::SetBurning(burning);
    auto holds = [](const Style& s) { return s.Model() && s.mode >= kDarkMatter; };
    entities::SetGrip(active && (holds(settings.groups[kArms]) || holds(settings.groups[kWeapon])));
    const tracermark::Settings& mark = tracermark::settings;
    entities::SetTracers(usable && tracers.mine, usable && tracers.others, std::max(tracers.show + tracers.fade, mark.on && mark.ownTime ? mark.show + mark.fade : 0));
    entities::SetThrows(usable && settings.throws.predict, usable && settings.throws.mine, usable && settings.throws.others, tracers.show + tracers.fade);
    entities::WatchKills(usable && settings.kills.Any(), settings.kills.Longest());
    if (!active) g_stats = {};
    g_stats.parts = int(InterlockedExchange(&g_parts, 0));
    InterlockedExchange(&g_drawModels, active && settings.Models());
    InterlockedExchange(&g_drawVehicles, settings.groups[kVehicles].Model());
    InterlockedExchange(&g_drawWeapons, active && (Hands() || (entities::FirstPerson() && settings.Models())));  // it also covers others
    LONG wires = 0;
    for (int g = 0; g < kStyles; g++)
        if (settings.groups[g].Wires()) wires |= g == kVehicles ? 1 << kVehicle : g == kWeapon ? 1 << kWeaponMaterial : 1 << kCharacter | 1 << kNoMaterial;
    InterlockedExchange(&g_drawWires, wires);
    LONG frame = InterlockedIncrement(&g_frame);
    if (g_failed || !(active || g_sample.wanted)) return;
    if (!g_device && !Init(device)) { g_failed = true; return; }
    g_usesCamo = false;
    bool camos[camo::kCamos] = {};
    for (Style& s : settings.groups) {
        if (!s.chams || s.mode != kCamo) continue;
        if (camo::Use(device, s.camo)) g_usesCamo = camos[s.camo] = true;
        else s.mode = kDarkMatter;
    }
    if (camo::Arrange(camos)) context->UpdateSubresource(g_camos, 0, nullptr, camo::Rows(), 0, 0);
    if (g_sample.wanted) DrawSample(device, context);
    g_sample.wanted = false;
    if (!active) return;

    ID3D11Texture2D* buffer = nullptr;
    if (SUCCEEDED(chain->GetBuffer(0, IID_PPV_ARGS(&buffer)))) {
        g_screen = buffer;
        if (shown != kBelowHud) Show(buffer, context);
        buffer->Release();
    }
    static int frames, below;
    if (g_stats.camera && frames < 300) {
        below += shown == kBelowHud;
        if (++frames == 300) Log("Visuals: drawn below the HUD in %d of 300 frames", below);
    }

    AcquireSRWLockExclusive(&g_modelLock);
    for (Layer& l : g_layers) if (l.depth && l.Used()) context->ClearDepthStencilView(l.depth, D3D11_CLEAR_DEPTH | D3D11_CLEAR_STENCIL, 0, 0);
    ReleaseSRWLockExclusive(&g_modelLock);
    if (g_stats.parts && !InterlockedExchange(&g_lastParts, 1)) Log("Visuals: %d model parts in the first frame with characters", g_stats.parts);
}
void Frame(IDXGISwapChain* chain, ID3D11Device* device, ID3D11DeviceContext* context) {
    AcquireSRWLockExclusive(&g_showLock);
    FrameNow(chain, device, context);
    ReleaseSRWLockExclusive(&g_showLock);
}

static void ResetNow() {
    g_screen = nullptr;
    AcquireSRWLockExclusive(&g_lock);
    for (View& v : g_views) DropView(v);
    g_views.clear();
    ReleaseSRWLockExclusive(&g_lock);
    AcquireSRWLockExclusive(&g_modelLock);
    DropLayers();
    DropTiles();
    g_tiles.failed = false;
    Drop(g_layerState);
    Drop(g_wireState);
    for (auto& r : g_rasters) {
        if (r.first) r.first->Release();
        r.second.solid->Release();
        r.second.wires->Release();
    }
    g_rasters.clear();
    g_layerFailed = false;
    ReleaseSRWLockExclusive(&g_modelLock);
    InterlockedExchange(&g_viewSize, 0);
    DropSample();
    DropShapes();
    Drop(g_rowPS); Drop(g_glowPS);
    Drop(g_fullVS); Drop(g_vehiclePS); Drop(g_handsPS); Drop(g_previewPS); Drop(g_modelVS); Drop(g_modelPS);
    Drop(g_lineVS); Drop(g_boxVS); Drop(g_linePS); Drop(g_boxPS);
    Drop(g_people); Drop(g_look); Drop(g_peopleView); Drop(g_trailVS); Drop(g_trailPS); Drop(g_trails); Drop(g_trailsView);
    Drop(g_quadVS); Drop(g_quadPS); Drop(g_quads); Drop(g_quadsView);
    for (Letters& l : g_letters) { Drop(l.view); l = {}; }
    g_usesCamo = false;
    Drop(g_camos); Drop(g_camosView);
    camo::Reset();
    Drop(g_repeat); Drop(g_blend); Drop(g_raster); Drop(g_noDepth);
    Drop(g_deferred); Drop(g_device);
    g_failed = false;
}
void Reset() {
    AcquireSRWLockExclusive(&g_showLock);
    ResetNow();
    ReleaseSRWLockExclusive(&g_showLock);
}

}  // namespace visuals

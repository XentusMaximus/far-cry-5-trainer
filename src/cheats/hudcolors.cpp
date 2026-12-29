// Colors for the game's HUD. Each part of it is an object that the game updates in every frame, and holds the clips of a
// Flash movie. A clip has a color that all of its picture is multiplied with, which the game's scripts can set as well.
#include "internal.h"
#include "hudcolors.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <unordered_map>
#include <vector>

namespace entities {

struct ColorTransform { float add[4], times[4]; };  // red, green, blue, opacity
using ClipColorFn = void (*)(Object* clip, ColorTransform* color);
using ClipThereFn = bool (*)(Object* clip);

struct HudPlace {
    HudPart part;
    uint32_t table;  // of the class
    int clips[5];    // where it holds them, up to the first 0
};
// CFCXUIElement..., of the newer UI
constexpr HudPlace kHudElements[] = {
    {kHudCrosshair, 0x44f0a28, {0x98}},              // Reticle
    {kHudCompass, 0x44e8e68, {0x98}},                // Compass
    {kHudHealth, 0x44ea7e0, {0x98}},                 // Health
    {kHudHealth, 0x44e9db0, {0x98}},                 // EnergyGauge
    {kHudHealth, 0x44e8a20, {0x98}},                 // Buffs
    {kHudHealth, 0x44ed050, {0x98}},                 // HudSurvivalInstinct
    {kHudMissions, 0x44ebf30, {0xa0}},               // HudObjective
    {kHudMissions, 0x44ec328, {0x98}},               // HudOpenWorld
    {kHudMissions, 0x44e8010, {0x98, 0xa8, 0xb8}},   // AreaMessage
    {kHudMissions, 0x44ebc50, {0x98}},               // HudHint
    {kHudPickups, 0x44eeb90, {0x98}},                // Looting
    {kHudPickups, 0x44eccd8, {0x98}},                // HudRewards
    {kHudPickups, 0x44ec3f0, {0x98}},                // HudPerkPoints
    {kHudPickups, 0x44ec890, {0x98, 0xc0}},          // HudProgressNotification
    {kHudPickups, 0x44f0508, {0x98}},                // Reputation
    {kHudPrompts, 0x44ed178, {0x98}},                // Interaction
    {kHudPrompts, 0x450c7d0, {0x98}},                // InteractionPC
    {kHudPrompts, 0x44ebd30, {0x98}},                // HudInVehicleBuyAmmo
    {kHudPrompts, 0x44eaf58, {0x98}},                // HudAutodriveStatus
    {kHudCompanions, 0x44eb880, {0xb0}},             // HudGunsForHire
    {kHudWheel, 0x44f3e90, {0x98}},                  // WeaponWheel
    {kHudWheel, 0x450dcc0, {0x98}},                  // WeaponWheelPC
    {kHudWheel, 0x44f4118, {0x98}},                  // Wheel, for crafting
    {kHudWheel, 0x44f4348, {0x98}},                  // WheelHeader
    {kHudWheel, 0x44e9060, {0xa0}},                  // CraftingPanel
};
// Of CFCXHudService: the ammo with what is thrown, and the prompts for doors, the wingsuit and lying weapons.
constexpr HudPlace kHudWeapon = {kHudAmmo, kHudWeaponUpdate.table, {0x210, 0x260, 0x268, 0x270, 0x280}};
constexpr HudPlace kHudInteraction = {kHudPrompts, kHudInteractionUpdate.table, {0x38, 0x48, 0xb8}};

volatile LONG g_colorHud, g_hudColorsWork = 1;
float g_hudColors[kHudParts][3];  // guarded by g_lock
UpdateFn g_elementUpdate, g_hudWeaponUpdate, g_hudInteractionUpdate;

// What was done to a clip. The game may color it too, for example while something flashes, and that is kept.
// Only used by the thread of the game's menus and displays.
// Each screen, so the HUD and every menu, is a layout with a movie of its own. The whole movie is colored where it is drawn,
// which also reaches what is not listed above. The clips inside are multiplied with that again, so they get what is missing.
// A movie is known by what holds it, which its elements know too.
struct HudMovie { void* holder; ULONGLONG seen; bool wheel; ULONGLONG colored; };  // when it was last colored as a whole
HudMovie g_hudMovies[16];  // those of the HUD, and of the weapon wheel. Guarded by g_lock

void SawHudMovie(void* holder, bool wheel) {
    const ULONGLONG now = GetTickCount64();
    AcquireSRWLockExclusive(&g_lock);
    HudMovie* place = &g_hudMovies[0];
    for (HudMovie& m : g_hudMovies) {
        if (m.holder == holder) { place = &m; wheel = wheel && m.wheel; break; }
        if (m.seen < place->seen) place = &m;
    }
    *place = {holder, now, wheel, place->holder == holder ? place->colored : 0};
    ReleaseSRWLockExclusive(&g_lock);
}

// The color of a whole movie, in the steps that the game keeps. Not quite 0, so that a clip can still have more of it.
// Returns if it is a menu.
bool MovieColor(void* holder, bool on, float* out) {  // needs g_lock
    bool hud = false, wheel = false;
    for (const HudMovie& m : g_hudMovies) if (m.holder == holder) (m.wheel ? wheel : hud) = true;
    const float* c = g_hudColors[hud ? kHudRest : kHudMenus];
    for (int i = 0; i < 3; i++) out[i] = on ? std::max(std::round(c[i] * 256), 5.0f) / 256 : 1;
    return !hud && !wheel;
}

// Some parts, like the ammo, are in movies that are no layouts, so nothing colors those as a whole.
bool ColoredAsWhole(void* holder) {  // needs g_lock
    const ULONGLONG now = GetTickCount64();
    for (const HudMovie& m : g_hudMovies) if (m.holder == holder && m.colored && now - m.colored < 500) return true;
    return false;
}

struct Tint { Object* owner; int at; Object* clip; float games[3], ours[3]; };
// The game may update its displays on several threads. No function of the game is called while this lock is held.
SRWLOCK g_tintLock = SRWLOCK_INIT;
std::vector<Tint> g_tints;
std::atomic<int> g_tintCount;

bool FindTint(Object* owner, int at, Tint* out) {
    AcquireSRWLockShared(&g_tintLock);
    auto known = std::find_if(g_tints.begin(), g_tints.end(), [&](const Tint& t) { return t.owner == owner && t.at == at; });
    const bool found = known != g_tints.end();
    if (found) *out = *known;
    ReleaseSRWLockShared(&g_tintLock);
    return found;
}

void KeepTint(const Tint& tint, bool keep) {
    AcquireSRWLockExclusive(&g_tintLock);
    auto known = std::find_if(g_tints.begin(), g_tints.end(), [&](const Tint& t) { return t.owner == tint.owner && t.at == tint.at; });
    if (known != g_tints.end() && keep) *known = tint;
    else if (known != g_tints.end()) g_tints.erase(known);
    else if (keep) {
        if (g_tints.size() >= 256) g_tints.clear();  // more than there can be, so most of them are long gone
        g_tints.push_back(tint);
    }
    g_tintCount = int(g_tints.size());
    ReleaseSRWLockExclusive(&g_tintLock);
}

void HudColorsFailed() {
    if (InterlockedExchange(&g_hudColorsWork, 0)) Log("HUD: its parts are not built as expected, so their colors stay until the next start");
}

void TintClip(Object* owner, int at, const float* color) {
    Object* clip = At<Object*>(owner, size_t(at));
    Tint t = {owner, at, nullptr, {1, 1, 1}, {1, 1, 1}};
    const bool known = FindTint(owner, at, &t);
    const bool white = std::fabs(color[0] - 1) + std::fabs(color[1] - 1) + std::fabs(color[2] - 1) < 0.01f;
    if (!clip) {
        if (known) KeepTint(t, false);
        return;
    }
    if (!known && white) return;
    if (At<uint8_t*>(clip, 0) != g_game.base + kClipSetColor.table) return;
    void** table = At<void**>(clip, 0);
    if (!reinterpret_cast<ClipThereFn>(table[kClipIsThere])(clip)) return;
    ColorTransform now = {{0, 0, 0, 0}, {1, 1, 1, 1}};
    reinterpret_cast<ClipColorFn>(table[kClipGetColorIndex])(clip, &now);
    for (float x : now.times) if (!(std::fabs(x) < 200)) return;
    auto same = [](const float* a, const float* b) { return std::fabs(a[0] - b[0]) + std::fabs(a[1] - b[1]) + std::fabs(a[2] - b[2]) < 0.015f; };
    if (t.clip != clip || !same(now.times, t.ours)) memcpy(t.games, now.times, sizeof(t.games));
    t.clip = clip;
    const float wanted[3] = {t.games[0] * color[0], t.games[1] * color[1], t.games[2] * color[2]};
    if (!same(now.times, wanted) || white) {
        memcpy(t.ours, wanted, sizeof(wanted));
        memcpy(now.times, wanted, sizeof(wanted));
        for (float& x : now.add) if (x != 0) x += x > 0 ? 0.001f : -0.001f;  // the game keeps whole steps of 1/255 and cuts the rest off
        reinterpret_cast<ClipColorFn>(table[kClipSetColorIndex])(clip, &now);
    }
    KeepTint(t, !white);
}

void TintPlace(Object* owner, const HudPlace& place, void* holder) {
    const bool on = g_colorHud && g_state == LONG(State::kRunning);
    if (!g_hudColorsWork || (!on && !g_tintCount)) return;
    if (on) SawHudMovie(holder, place.part == kHudWheel);
    float color[3];
    AcquireSRWLockShared(&g_lock);
    MovieColor(holder, on, color);
    const bool whole = ColoredAsWhole(holder);
    for (int i = 0; i < 3; i++) color[i] = !on ? 1 : whole ? g_hudColors[place.part][i] / color[i] : g_hudColors[place.part][i];
    ReleaseSRWLockShared(&g_lock);
    auto tint = [&] {
        for (int at : place.clips) if (at) TintClip(owner, at, color);
    };
    if (!Guarded(tint)) return HudColorsFailed();
    static bool logged[kHudParts];
    if (on && !logged[place.part]) {
        logged[place.part] = true;
        Log("HUD: part %d is there, its movie %p is %s, thread %lu", int(place.part), holder, whole ? "colored as a whole" : "not colored as a whole", GetCurrentThreadId());
    }
}

void ElementUpdate(Object* element, float seconds, uint64_t a, uint64_t b) {
    g_elementUpdate(element, seconds, a, b);
    const HudPlace* place = nullptr;
    void* holder = nullptr;
    auto find = [&] {
        if (At<int>(element, kElementState) != kElementReady) return;
        holder = At<void*>(element, kElementMovie);
        const uint64_t table = uint64_t(At<uint8_t*>(element, 0) - g_game.base);
        for (const HudPlace& p : kHudElements) if (p.table == table) place = &p;
    };
    if (g_hudColorsWork && !Guarded(find)) HudColorsFailed();
    if (place) TintPlace(element, *place, holder);
}

// These hold their movie at +8, and nothing without it.
void HudWeaponUpdate(Object* hud, float seconds, uint64_t a, uint64_t b) {
    g_hudWeaponUpdate(hud, seconds, a, b);
    if (At<void*>(hud, 8)) TintPlace(hud, kHudWeapon, At<void*>(hud, 8));
}
void HudInteractionUpdate(Object* hud, float seconds, uint64_t a, uint64_t b) {
    g_hudInteractionUpdate(hud, seconds, a, b);
    if (At<void*>(hud, 8)) TintPlace(hud, kHudInteraction, At<void*>(hud, 8));
}

// The same for whole movies. The game draws them on several threads.
// In a menu, pictures that fill the screen keep their colors, like the map or what is behind the pause menu. Then not the
// whole movie is colored, but every largest part of it that has no such picture inside.
struct PieceColor { int kind; int16_t parts[8]; };  // factor and what is added, in 1/256 and 1/255: opacity, red, green, blue
using MovieLockFn = void (*)(Object* lock);
using PieceColorFn = void (*)(Object* piece, PieceColor* color);
using TouchPieceFn = bool (*)(Object* piece);
MovieLockFn g_lockMovie, g_unlockMovie;
PieceColorFn g_setPieceColor;
TouchPieceFn g_touchPiece;
struct PieceTint { int16_t games[3], ours[3]; unsigned round; };
struct MovieTint { unsigned round = 0; std::unordered_map<Object*, PieceTint> pieces; };
std::unordered_map<Object*, MovieTint> g_movieTints;  // by the level of the movie. Guarded by g_movieLock
std::atomic<int> g_movieTintCount;
SRWLOCK g_movieLock = SRWLOCK_INIT;

void TintPiece(MovieTint& movie, Object* piece, const float* color, bool white, bool root) {
    auto known = movie.pieces.find(piece);
    const bool isNew = known == movie.pieces.end();
    if (isNew && white) return;
    PieceColor now = At<PieceColor>(piece, kPieceColor);
    if (isNew) known = movie.pieces.insert({piece, {{}, {-1, -1, -1}, 0}}).first;
    PieceTint& t = known->second;
    bool same = !isNew, changed = false;
    for (int i = 0; i < 3; i++) same = same && now.parts[2 + i * 2] == t.ours[i];
    for (int i = 0; i < 3; i++) {
        int16_t& part = now.parts[2 + i * 2];
        if (!same) t.games[i] = part;
        t.ours[i] = int16_t(std::lround(t.games[i] * color[i]));
        changed = changed || part != t.ours[i];
        part = t.ours[i];
    }
    t.round = movie.round;
    if (changed) {
        now.kind = 0;
        for (int i = 0; i < 8; i++) if (now.parts[i] != (i % 2 ? 0 : 256)) now.kind |= i % 2 ? 2 : 1;
        g_setPieceColor(piece, &now);
        if (root) piece[kPieceFlags] |= 1;  // so that the movie does not take it back, as the game does for whole movies
        g_touchPiece(piece);
    }
    if (white) movie.pieces.erase(known);
}

// If it is a picture over most of the screen.
bool FillsScreen(Object* piece, const float (&screen)[4], float* size) {
    Object* what = At<Object*>(piece, kPieceWhat);
    if (!what || At<uint16_t>(piece, kPieceMask)) return false;  // a mask is not drawn
    for (int i = 0; i < 4 && At<uint8_t>(what, kWhatKind) == kKindOther; i++) {
        what = At<Object*>(what, 0);
        if (!what) return false;
    }
    const int kind = At<uint8_t>(what, kWhatKind);
    if (kind == kKindText || kind == kKindInput) return false;
    const int* at = reinterpret_cast<const int*>(piece + kPiecePlace);
    // Its place is only known once it was drawn. Until then it stays as it is, which is better than a flash of color.
    if (at[0] == kNowhere) return kind == kKindShape || kind == kKindBitmap || kind == kKindMorph;
    const float wide = std::min(float(at[1]), screen[1]) - std::max(float(at[0]), screen[0]);
    const float high = std::min(float(at[3]), screen[3]) - std::max(float(at[2]), screen[2]);
    size[0] = wide / (screen[1] - screen[0]);
    size[1] = high / (screen[3] - screen[2]);
    return size[0] > 0.6f && size[1] > 0.6f;
}

struct Piece { Object* at; int above; bool holds, colored; };  // holds: a picture that fills the screen

void TintMovie(void* holder, Object* level, Object* root, const float* color, bool white, bool menu) {
    if (white && !g_movieTints.count(level)) return;
    if (!g_movieTints.count(level)) {
        static int seen;
        if (seen++ < 30) Log("HUD: coloring screen %p of movie %p as %s, thread %lu", level, holder, menu ? "a menu" : "a whole", GetCurrentThreadId());
    }
    if (g_movieTints.size() >= 64 && !g_movieTints.count(level)) g_movieTints.clear();  // most of them are long gone
    MovieTint& movie = g_movieTints[level];
    movie.round++;
    static std::vector<Piece> pieces;  // everything in the movie, each after what it is in
    pieces.assign(1, {root, -1, false, false});
    const Object* core = level - kCoreLevel;
    const int* frame = reinterpret_cast<const int*>(core + kCoreFrame);
    const int* camera = reinterpret_cast<const int*>(core + kCoreCamera);
    const float screen[4] = {frame[0] * (camera[0] / 65536.0f) + camera[4], frame[1] * (camera[0] / 65536.0f) + camera[4],
                             frame[2] * (camera[3] / 65536.0f) + camera[5], frame[3] * (camera[3] / 65536.0f) + camera[5]};
    int kept = 0;
    float size[2] = {}, largest[2] = {};
    menu = menu && screen[1] > screen[0] && screen[3] > screen[2];
    if (menu || movie.pieces.size() > 1) {  // or it was taken for a menu before, and its pieces have to get their colors back
        for (size_t i = 0; i < pieces.size(); i++) {
            Object* piece = pieces[i].at;
            bool sound = true;
            for (Object* in = At<Object*>(piece, kPieceInside); in; in = At<Object*>(in, kPieceNext)) {
                if (At<Object*>(in, kClipAbove) != piece || pieces.size() >= 20000) { sound = false; break; }
                pieces.push_back({in, int(i), false, false});
            }
            if (!sound) { pieces.resize(1); pieces[0].holds = false; break; }
            if (!menu || !FillsScreen(piece, screen, size)) continue;
            kept++;
            if (size[0] * size[1] > largest[0] * largest[1]) memcpy(largest, size, sizeof(size));
            for (int up = int(i); up >= 0 && !pieces[size_t(up)].holds; up = pieces[size_t(up)].above) pieces[size_t(up)].holds = true;
        }
    }
    const float none[3] = {1, 1, 1};
    for (Piece& p : pieces) {
        const bool above = p.above >= 0 && pieces[size_t(p.above)].colored;
        const bool here = !above && !p.holds;
        TintPiece(movie, p.at, here ? color : none, !here || white, p.above < 0);
        p.colored = above || here;
    }
    for (auto i = movie.pieces.begin(); i != movie.pieces.end();) i = i->second.round == movie.round ? std::next(i) : movie.pieces.erase(i);  // gone
    static int logged;
    if (movie.round == 60 && kept && logged < 20) {
        logged++;
        Log("HUD: a menu of %d pieces keeps %d large pictures, the largest over %.0f%% x %.0f%% of the screen, and has %d parts colored", int(pieces.size()), kept, largest[0] * 100, largest[1] * 100, int(movie.pieces.size()));
    }
    if (white) g_movieTints.erase(level);
}

// Right before a layout is drawn.
void TintLayout(Object* layout) {
    const bool on = g_colorHud && g_state == LONG(State::kRunning);
    if (!g_hudColorsWork || !g_setPieceColor || (!on && !g_movieTintCount)) return;
    Object *lock = nullptr, *level = nullptr, *root = nullptr;
    void* holder = nullptr;
    auto find = [&] {
        if (At<int>(layout, kLayoutState) != kLayoutReady) return;
        holder = At<void*>(layout, kLayoutHolder);
        Object* movie = At<Object*>(layout, kLayoutMovie);
        Object* file = movie ? At<Object*>(movie, 8) : nullptr;
        if (!holder || !file || !At<uint8_t>(file, kFileLoaded) || At<void*>(file, kFileProblem)) return;
        Object *shared = At<Object*>(file, kFileLock), *plays = At<Object*>(file, kFilePlays);
        Object* player = plays ? At<Object*>(plays, 8) : nullptr;
        Object* core = player ? At<Object*>(player, 8) : nullptr;
        if (!shared || !core) return;
        level = core + kCoreLevel;
        root = At<Object*>(level, kLevelRoot);
        // The root is what it should be when it belongs to this level and is in nothing else.
        if (!root) return;
        Object* above = At<Object*>(root, kClipAbove);
        if (At<Object*>(root, kClipLevel) != level || (above && above != core + kCoreStage)) return HudColorsFailed();
        lock = shared + 0x10;
    };
    if (!Guarded(find)) return HudColorsFailed();
    if (!lock) return;
    float color[3];
    AcquireSRWLockShared(&g_lock);
    const bool menu = MovieColor(holder, on, color);
    ReleaseSRWLockShared(&g_lock);
    const bool white = color[0] == 1 && color[1] == 1 && color[2] == 1;
    auto tint = [&] { TintMovie(holder, level, root, color, white, menu); };
    g_lockMovie(lock);  // the game takes it for drawing as well
    AcquireSRWLockExclusive(&g_movieLock);
    const bool ok = Guarded(tint);
    g_movieTintCount = int(g_movieTints.size());
    ReleaseSRWLockExclusive(&g_movieLock);
    g_unlockMovie(lock);
    if (!ok) return HudColorsFailed();
    if (!menu && on) {
        AcquireSRWLockExclusive(&g_lock);
        for (HudMovie& m : g_hudMovies) if (m.holder == holder) m.colored = GetTickCount64();
        ReleaseSRWLockExclusive(&g_lock);
    }
    static std::atomic<int> logged;
    if (!white && int(g_movieTintCount) > logged.load()) {
        logged = int(g_movieTintCount);
        Log("HUD: %d screens have a color of their own", logged.load());
    }
}

void InstallHudColors() {
    bool ok = Is(kClipSetColor, kClipSetColorIndex) && Is(kClipGetColor, kClipGetColorIndex) && Is(kHudWeaponUpdate, kHudUpdateIndex) && Is(kHudInteractionUpdate, kHudUpdateIndex);
    for (const HudPlace& p : kHudElements) ok = ok && Is({p.table, kElementUpdate}, kHudUpdateIndex);
    PieceColorFn set = nullptr;
    ok = ok && Resolve(kLockMovie, g_lockMovie) && Resolve(kUnlockMovie, g_unlockMovie) && Resolve(kTouchPiece, g_touchPiece) && Resolve(kSetPieceColor, set) && HookLayouts();
    if (ok) g_setPieceColor = set;
    for (const HudPlace& p : kHudElements) ok = ok && Swap(Method{p.table, kElementUpdate}, kHudUpdateIndex, &ElementUpdate, g_elementUpdate);
    ok = ok && Swap(kHudWeaponUpdate, kHudUpdateIndex, &HudWeaponUpdate, g_hudWeaponUpdate) &&
         Swap(kHudInteractionUpdate, kHudUpdateIndex, &HudInteractionUpdate, g_hudInteractionUpdate);
    if (ok) return;
    InterlockedExchange(&g_hudColorsWork, 0);
    Log("HUD: its parts were not found, so they keep their colors");
}

void SetHudColors(bool on, const float (*colors)[3]) {
    AcquireSRWLockExclusive(&g_lock);
    memcpy(g_hudColors, colors, sizeof(g_hudColors));
    ReleaseSRWLockExclusive(&g_lock);
    InterlockedExchange(&g_colorHud, on);
}
bool HudColorsWork() { return g_hudColorsWork != 0; }

}  // namespace entities

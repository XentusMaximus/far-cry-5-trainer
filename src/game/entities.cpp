// Reads people, animals and vehicles when the game has updated them, and starts the parts that are switched on.
#include "cheats/internal.h"

#include <algorithm>
#include <cmath>

namespace entities {

UpdateFn g_original[kUpdateCount];
volatile LONG g_wanted;
volatile LONG g_state = LONG(State::kOff);
volatile LONG g_playerSeen;
SRWLOCK g_lock = SRWLOCK_INIT;
std::unordered_map<uint64_t, Entry> g_people;
Object* g_player;  // the player's handle, with a reference held by us
float g_playerPosition[3];
ULONGLONG g_playerTime;
Entry g_self;
volatile LONG g_armsShown = 1;

// The entity's component of a class, or of a class made from it.
Object* Component(Object* entity, Object* wanted) {
    uint32_t depth = At<uint32_t>(wanted, 8);
    if (depth == 0 || depth > 32) return nullptr;
    uint32_t id = At<uint32_t>(wanted, 0x10 + 4 * (depth - 1));  // the ids of its bases come first
    Object* list = At<Object*>(entity, 0xA8);
    uint32_t count = At<uint32_t>(entity, 0xB4) & 0x7fffffff;
    if (!list || count > 512) return nullptr;
    for (uint32_t i = 1; i < count; i++) {
        Object* component = At<Object*>(list, i * 8);
        if (!component) continue;
        Object* type = reinterpret_cast<ClassOfFn>(At<void*>(At<void*>(component, 0), 8))(component);
        uint32_t ids = At<uint32_t>(type, 8);
        if (depth <= ids && ids <= 32 && At<uint32_t>(type, 0x10 + 4 * (depth - 1)) == id) return component;
    }
    return nullptr;
}

void ReadBones(Object* graphic, Person& p) {
    Object* skeleton = reinterpret_cast<SkeletonFn>(At<void*>(At<void*>(graphic, 0), kSkeletonIndex * 8))(graphic);
    if (!skeleton) return;
    float m[4][4];
    memcpy(m, graphic + kGraphicMatrix, sizeof(m));
    for (int j = 0; j < kJoints; j++) {
        int index = g_game.boneIndex(skeleton, &kBones[j]);
        float b[3];
        if (index < 0 || !g_game.bonePosition(skeleton, index, b)) continue;
        for (int i = 0; i < 3; i++) p.joints[j][i] = b[0] * m[0][i] + b[1] * m[1][i] + b[2] * m[2][i] + m[3][i];
        float away = 0;
        for (int i = 0; i < 3; i++) away += std::fabs(p.joints[j][i] - p.position[i]);
        if (!(away < 10)) continue;  // not a sensible pose, also when it is not a number
        p.joints[j][3] = 1;
        p.skeleton = true;
    }
}

// The corners of the graphic's box in the world, or false when the numbers make no sense.
// It is kept around the object itself, but in case it is one in the world, that is recognized.
bool ReadBox(Object* graphic, const Person& p, float (&corners)[8][3]) {
    float m[4][4], box[2][3];
    memcpy(m, graphic + kGraphicMatrix, sizeof(m));
    memcpy(box, graphic + kGraphicBox, sizeof(box));
    float fromZero = 0, fromHere = 0;
    for (int i = 0; i < 3; i++) {
        float size = box[1][i] - box[0][i], middle = (box[0][i] + box[1][i]) / 2;
        if (!(size > 0.05f && size < 60)) return false;
        fromZero += std::fabs(middle);
        fromHere += std::fabs(middle - p.position[i]);
    }
    if (!(std::min(fromZero, fromHere) < 60)) return false;
    bool world = fromHere < fromZero;
    for (int c = 0; c < 8; c++) {
        float at[3] = {box[c & 1][0], box[c >> 1 & 1][1], box[c >> 2 & 1][2]};
        for (int i = 0; i < 3; i++)
            corners[c][i] = world ? at[i] : at[0] * m[0][i] + at[1] * m[1][i] + at[2] * m[2][i] + m[3][i];
    }
    for (int i = 0; i < 3; i++) if (!(std::fabs(corners[0][i] - p.position[i]) < 90)) return false;
    return true;
}

// An animal's bones have other names for each kind, so this takes those that are furthest apart.
void ReadAnimalBones(Object* graphic, Person& p) {
    Object* skeleton = reinterpret_cast<SkeletonFn>(At<void*>(At<void*>(graphic, 0), kSkeletonIndex * 8))(graphic);
    if (!skeleton) return;
    float m[4][4], corners[8][3], low[3], high[3];
    memcpy(m, graphic + kGraphicMatrix, sizeof(m));
    bool boxed = ReadBox(graphic, p, corners);
    for (int i = 0; i < 3; i++) {
        low[i] = p.position[i] - 5;
        high[i] = p.position[i] + 5;
        for (int c = 0; boxed && c < 8; c++) {
            low[i] = c ? std::min(low[i], corners[c][i] - 0.3f) : corners[c][i] - 0.3f;
            high[i] = c ? std::max(high[i], corners[c][i] + 0.3f) : corners[c][i] + 0.3f;
        }
    }
    constexpr int kMost = 300;
    float bones[kMost][3], reach[kMost];  // reach: how far the nearest chosen bone is
    int count = std::min(int(At<uint32_t>(skeleton, 0x2C) & 0x7fffffff), kMost), found = 0;
    for (int n = 0; n < count; n++) {
        float b[3], w[3];
        if (!g_game.bonePosition(skeleton, n, b)) continue;
        bool good = true;
        for (int i = 0; i < 3; i++) {
            w[i] = b[0] * m[0][i] + b[1] * m[1][i] + b[2] * m[2][i] + m[3][i];
            good = good && w[i] > low[i] && w[i] < high[i];
        }
        if (!good) continue;
        memcpy(bones[found], w, sizeof(w));
        reach[found++] = 1e9f;
    }
    if (found < 4) return;
    for (int j = 0, next = 0; j < kJoints; j++) {
        memcpy(p.joints[j], bones[next], sizeof(bones[next]));
        p.joints[j][3] = 1;
        p.skeleton = true;
        int furthest = 0;
        for (int n = 0; n < found; n++) {
            float d = 0;
            for (int i = 0; i < 3; i++) d += (bones[n][i] - bones[next][i]) * (bones[n][i] - bones[next][i]);
            reach[n] = std::min(reach[n], d);
            if (reach[n] > reach[furthest]) furthest = n;
        }
        if (reach[furthest] < 0.0004f) break;  // the rest is within 2 cm
        next = furthest;
    }
}

void ReadVehicleBox(Object* graphic, Person& p) {
    float corners[8][3];
    bool read = ReadBox(graphic, p, corners);
    static volatile LONG logged;
    if (!read && !InterlockedExchange(&logged, 1)) Log("Visuals: a vehicle without a usable box gets one of a common size");
    for (int c = 0; c < 8; c++) {
        const float common[3] = {c & 1 ? 1.6f : -1.6f, c & 2 ? 1.6f : -1.6f, c & 4 ? 1.8f : 0.0f};
        for (int i = 0; i < 3; i++) p.joints[c][i] = read ? corners[c][i] : p.position[i] + common[i];
        p.joints[c][3] = 1;
    }
    p.skeleton = true;
}

// self is any component of the person, animal or vehicle.
bool ReadPerson(Object* self, Kind kind, Object* player, Person& p) {
    memset(&p, 0, sizeof(p));
    p.kind = kind;
    p.relation = kUnknown;
    Object* handle = At<Object*>(self, 8);
    Object* entity = handle ? At<Object*>(handle, 0x10) : nullptr;
    if (!entity) return false;
    p.id = At<uint64_t>(entity, 8);
    memcpy(p.position, entity + 0x60, sizeof(p.position));

    if (Object* counters = Component(entity, g_game.countersClass()))
        if (Object* health = At<Object*>(counters, 0x48)) {
            p.health = At<float>(health, 0x18);
            p.maxHealth = At<float>(health, 0x1C);
            if (!(p.maxHealth > 0 && p.maxHealth < 1e7f)) p.maxHealth = 0;
            else if (!(p.health > 0)) return false;
        }
    ShowDummyHealth(p);
    if (player && kind != kVehicle)
        if (Object* agent = Component(entity, kind == kAnimal ? g_game.animalAgentClass() : g_game.agentClass())) {
            const Relations& r = kind == kAnimal ? kAnimalRelations : kPersonRelations;
            if (At<uint8_t*>(agent, r.offset) == g_game.base + r.table) {
                int relation = g_game.relationship(agent + r.offset, &player);
                if (relation >= kHostile && relation <= kAllied) p.relation = relation;
            }
        }
    if (Object* graphic = Component(entity, g_game.graphicClass())) {
        kind == kHuman ? ReadBones(graphic, p) : kind == kAnimal ? ReadAnimalBones(graphic, p) : ReadVehicleBox(graphic, p);
        if (kind != kVehicle && player) KeepAwake(entity, graphic);
    }
    return true;
}

void Stop() {
    if (InterlockedExchange(&g_state, LONG(State::kStopped)) != LONG(State::kStopped))
        Log("Visuals: reading a person failed, so people are not read any more until the next start");
}

double Seconds() {
    static const double tick = [] { LARGE_INTEGER f; QueryPerformanceFrequency(&f); return 1.0 / double(f.QuadPart); }();
    LARGE_INTEGER now;
    QueryPerformanceCounter(&now);
    return double(now.QuadPart) * tick;
}

// Keeps the person, and works out how fast they move.
void Track(Entry& e, const Person& p) {
    double now = Seconds();
    float step = float(now - e.moved);
    bool known = e.person.id == p.id && step < 0.5f;
    if (known && step < 0.005f) {  // too soon to tell
        e.person = p;
        e.time = GetTickCount64();
        return;
    }
    for (int i = 0; i < 3; i++) {
        float v = known ? (p.position[i] - e.from[i]) / step : 0;
        if (!(std::fabs(v) < 60)) v = 0;  // moved by the game to another place
        e.velocity[i] += (v - e.velocity[i]) * (known ? 0.4f : 1.0f);
        e.from[i] = p.position[i];
    }
    e.person = p;
    e.time = GetTickCount64();
    e.moved = now;
}

void AfterAi(Object* self, Kind kind) {
    AcquireSRWLockExclusive(&g_lock);
    Object* player = GetTickCount64() - g_playerTime < 1000 ? g_player : nullptr;
    if (player) InterlockedIncrement(reinterpret_cast<volatile LONG*>(player + 8));
    ReleaseSRWLockExclusive(&g_lock);

    Person p;
    bool alive = false;
    auto read = [&] { alive = ReadPerson(self, kind, player, p); };
    if (!Guarded(read)) return Stop();
    if (alive && kind == kHuman) ReadWeapon(self, p);
    if (!alive && p.id) {
        const Vector at = {p.position[0], p.position[1], p.position[2]};
        NoteDead(p.id, &at);
    }
    // Our own reference in g_player outlives this one, or the handle is simply left behind. It is tiny.
    if (player) InterlockedDecrement(reinterpret_cast<volatile LONG*>(player + 8));

    AcquireSRWLockExclusive(&g_lock);
    if (alive) {
        if (player) {
            float d = 0;
            for (int i = 0; i < 3; i++) d += (p.position[i] - g_playerPosition[i]) * (p.position[i] - g_playerPosition[i]);
            p.distance = std::sqrt(d);
        }
        Track(g_people[p.id], p);
    } else if (p.id) {
        g_people.erase(p.id);
    }
    ReleaseSRWLockExclusive(&g_lock);

    static volatile LONG logged[3];
    if (alive && player && logged[kind] < 5 && InterlockedIncrement(&logged[kind]) <= 5) {
        static const char* const kNames[] = {"person", "animal", "vehicle"};
        int bones = 0;
        for (auto& j : p.joints) bones += j[3] != 0;
        Place box = PlaceOf(p);
        if (kind == kVehicle)
            Log("Visuals: vehicle at %.1f %.1f %.1f, %.0f m away, health %.0f of %.0f, box %.1f x %.1f x %.1f m", p.position[0], p.position[1],
                p.position[2], p.distance, p.health, p.maxHealth, box.high[0] - box.low[0],
                box.high[1] - box.low[1], box.high[2] - box.low[2]);
        else Log("Visuals: %s at %.1f %.1f %.1f, %.0f m away, health %.0f of %.0f, relation %d, %d of %d bones", kNames[kind], p.position[0],
            p.position[1], p.position[2], p.distance, p.health, p.maxHealth, p.relation, bones, int(kJoints));
    }
}

void AfterPlayer(Object* pawn) {
    Object* handle = nullptr;
    float position[3] = {};
    bool whole = false;
    Person self = {};
    auto read = [&] {
        handle = At<Object*>(pawn, 8);
        Object* entity = handle ? At<Object*>(handle, 0x10) : nullptr;
        if (entity) memcpy(position, entity + 0x60, sizeof(position));
        else handle = nullptr;
    };
    if (!Guarded(read)) return Stop();
    if (!handle) return;
    // In a vehicle the player's own place may stay where they got in, so the vehicle's is taken.
    float vehicle[3];
    if (VehiclePosition(vehicle)) {
        float off = 0;
        for (int i = 0; i < 3; i++) off = std::max(off, std::fabs(vehicle[i] - position[i]));
        static volatile LONG logged;
        if (off > 10 && !InterlockedExchange(&logged, 1)) Log("Vehicle: the player's own place stays behind in a vehicle, by %.0f m", off);
        if (off > 3) memcpy(position, vehicle, sizeof(position));
    }
    static volatile LONG bodyFailed;
    auto body = [&] {
        Object* state = At<Object*>(pawn, kPawnState);
        InterlockedExchange(&g_armsShown, !state || At<uint8_t>(state, kArmsShown) != 0);
        whole = g_wanted && !g_armsShown && ReadPerson(pawn, kHuman, nullptr, self);
    };
    if (!bodyFailed && !Guarded(body)) {
        InterlockedExchange(&bodyFailed, 1);
        InterlockedExchange(&g_armsShown, 1);
        whole = false;
        Log("Visuals: the player's own body is not built as expected, so it is left alone");
    }
    self.self = true;
    Turned turned;
    if (whole && IsTurned(turned))
        for (auto& j : self.joints) if (j[3]) TurnAround(turned, position, j);
    AcquireSRWLockExclusive(&g_lock);
    if (g_player != handle) {
        InterlockedIncrement(reinterpret_cast<volatile LONG*>(handle + 8));
        if (g_player) InterlockedDecrement(reinterpret_cast<volatile LONG*>(g_player + 8));
        g_player = handle;
    }
    memcpy(g_playerPosition, position, sizeof(position));
    g_playerTime = GetTickCount64();
    if (whole) g_self = {self, g_playerTime};
    ReleaseSRWLockExclusive(&g_lock);
    static volatile LONG logged;
    if (whole && self.skeleton && !InterlockedExchange(&logged, 1)) Log("Visuals: found the player's own body");
    if (!InterlockedExchange(&g_playerSeen, 1)) Log("Visuals: found the player at %.1f %.1f %.1f", position[0], position[1], position[2]);
}

template <int N>
void Update(Object* self, float seconds, uint64_t phase, uint64_t unused) {
    if (kUpdates[N].actor == kCar && g_state == LONG(State::kRunning) && WatchesVehicles()) ToughenVehicle(self);
    if (kUpdates[N].actor != kPerson || g_state != LONG(State::kRunning) || !HoldsDummy(self)) g_original[N](self, seconds, phase, unused);
    if (g_state != LONG(State::kRunning)) return;
    constexpr Actor kActor = kUpdates[N].actor;
    if (kActor == kPlayer) {
        FollowOwnVehicle(self);
        AfterPlayer(self);
        UpdateGodMode();
        FollowThrows(self);
        BendThrows(self);
        UpdateClassics(self);
        UpdateMoves(self);
        NoteHands(self);
        Autoshoot(self);
        FollowClock();
        FollowAura();
        FollowBurning();
        FollowDummy(self);
        FollowKills(self);
        FollowSpawner(self);
        FollowStorm();
        FollowMap();
        FollowGravity(self, true);
        FollowTravel(self);
        FollowNoclip(self);
    } else if (g_wanted || g_aimOn || g_bendOn || g_predictThrows || g_jam || g_oneHit || g_auraOn || g_dummyOn || g_killsOn) {
        AfterAi(self, kActor == kPerson ? kHuman : kActor == kBeast ? kAnimal : kVehicle);
    }
    if (kActor == kPerson || kActor == kBeast) FollowGravity(self, false);
}

constexpr UpdateFn kDetours[kUpdateCount] = {Update<0>, Update<1>, Update<2>, Update<3>, Update<4>, Update<5>,
                                             Update<6>, Update<7>, Update<8>, Update<9>, Update<10>};

bool IsPlayersHandle(Object* handle) {
    AcquireSRWLockShared(&g_lock);
    bool is = handle && handle == g_player;
    ReleaseSRWLockShared(&g_lock);
    return is;
}

bool Bind(uint8_t* base) {
    auto* dos = reinterpret_cast<IMAGE_DOS_HEADER*>(base);
    auto* nt = reinterpret_cast<IMAGE_NT_HEADERS64*>(base + dos->e_lfanew);
    const DWORD build = nt->FileHeader.TimeDateStamp;
    if (build != kBuild && build != kPlusBuild) {
        Log("Visuals: this is another version of the game (FC_m64.dll %lu)", static_cast<unsigned long>(build));
        return false;
    }
    g_game.base = base;
    g_game.size = nt->OptionalHeader.SizeOfImage;
    g_game.plus = build == kPlusBuild;
    if (g_game.plus) Log("Visuals: this is the Ubisoft+ version of the game");
    bool ok = Resolve(kRelationship, g_game.relationship) && Resolve(kBoneIndex, g_game.boneIndex) &&
              Resolve(kBonePosition, g_game.bonePosition) && Resolve(kGraphicClass, g_game.graphicClass) &&
              Resolve(kCountersClass, g_game.countersClass) && Resolve(kAgentClass, g_game.agentClass) &&
              Resolve(kAnimalAgentClass, g_game.animalAgentClass);
    for (const UpdateMethod& u : kUpdates) ok = ok && At<uint8_t*>(base + u.method.table, u.index * 8) == base + u.method.function;
    if (!ok) Log("Visuals: the game's code is not what was expected");
    return ok;
}

bool Install() {
    for (int i = 0; i < kUpdateCount; i++)
        if (!Swap(kUpdates[i].method, kUpdates[i].index, kDetours[i], g_original[i])) return false;
    return true;
}

Place PlaceOf(const Person& p) {
    Place place;
    float side = p.kind == kHuman ? 0.4f : 1, height = p.kind == kHuman ? 1.8f : 1.5f;
    for (int i = 0; i < 3; i++) {
        place.low[i] = p.position[i] - (i < 2 ? side : 0);
        place.high[i] = p.position[i] + (i < 2 ? side : height);
        bool first = p.kind != kHuman;  // of a person this adds to the place at the feet, which can be elsewhere in a vehicle
        for (const auto& j : p.joints) {
            if (j[3] == 0) continue;
            place.low[i] = first ? j[i] : std::min(place.low[i], j[i]);
            place.high[i] = first ? j[i] : std::max(place.high[i], j[i]);
            first = false;
        }
    }
    return place;
}

bool Inside(const Person& vehicle, const float (&point)[3], float margin) {
    if (vehicle.kind != kVehicle || !vehicle.skeleton) return false;
    const float* zero = vehicle.joints[0];
    for (int axis = 0; axis < 3; axis++) {
        const float* end = vehicle.joints[1 << axis];
        float length = 0, along = 0;
        for (int i = 0; i < 3; i++) {
            length += (end[i] - zero[i]) * (end[i] - zero[i]);
            along += (end[i] - zero[i]) * (point[i] - zero[i]);
        }
        length = std::sqrt(length);
        if (along < -margin * length || along > length * (length + margin)) return false;
    }
    return true;
}

bool PlayerPosition(float (&out)[3]) {
    AcquireSRWLockShared(&g_lock);
    bool known = GetTickCount64() - g_playerTime < 1000;
    memcpy(out, g_playerPosition, sizeof(out));
    ReleaseSRWLockShared(&g_lock);
    return known;
}

void SetWanted(bool wanted) {
    InterlockedExchange(&g_wanted, wanted);
    if (!wanted) KeepDrawn({});
}
bool FirstPerson() { return g_armsShown != 0; }
State Status() { return State(g_state); }

void Poll() {
    if (g_wanted && Status() == State::kRunning) HookHiddenTest();
    bool cheats = g_god || g_ammo || g_noSpread || g_noRecoil || g_noHeat || g_throwables || g_fireSpeed != 100 || g_noBob || g_noSway || g_stillHands || g_anyClassic || g_addTime || g_anyMove || g_oneHit;
    if (cheats && Status() == State::kRunning) {
        static bool installed;
        if (!installed) InstallWeapons();
        installed = true;
    }
    if ((g_anyClassic || g_addTime || g_pullOn) && Status() == State::kRunning) {
        static bool installed;
        if (!installed) InstallClassics();
        installed = true;
    }
    PollClassics();
    bool hits = g_oneHit || g_watchHits || g_dummyOn || g_killsOn, others = g_dummyOn || g_spawnerOn || g_clockMode || g_auraOn || g_tough || g_burnOn ||
        g_noclip || g_pullOn || g_wingsOn || g_travelOn || g_mapOn || g_storm || g_noEffects;
    if (hits && Status() == State::kRunning) {
        static bool installed;
        if (!installed) InstallDamage();
        installed = true;
    }
    bool reticle = g_followReticle || g_hideReticle || g_hideHud;
    if (reticle && Status() == State::kRunning) {
        static bool installed;
        if (!installed) InstallReticle(), InstallHud();
        installed = true;
    }
    if (g_colorHud && Status() == State::kRunning) {
        static bool installed;
        if (!installed) InstallHudColors();
        installed = true;
    }
    if (g_wingsOn && Status() == State::kRunning) {
        static bool installed;
        if (!installed) InstallWings();
        installed = true;
    }
    if (g_noEffects && Status() == State::kRunning) {
        static bool installed;
        if (!installed) InstallEffects();
        installed = true;
    }
    if ((g_anyMove || g_noclip || g_travelOn) && Status() == State::kRunning) {
        static bool installed;
        if (!installed) InstallMoves();
        installed = true;
    }
    View v = CurrentView();
    bool tracers = g_traceMine || g_traceOthers || AimRuns() || g_hitscan;
    if (tracers && Status() == State::kRunning) {
        static bool installed;
        if (!installed) InstallTracers();
        installed = true;
    }
    bool view = v.fov || v.hands || v.third || g_watchSights || g_traceMine || g_gripOn || AimRuns() || g_wallsWatched || g_dummyOn || g_killsOn || g_spawnerOn || g_noclip || g_travelOn || g_noBob || g_noSway || g_stillHands || g_noHeat || g_fireSpeed != 100 || g_blurOff;
    if (view && Status() == State::kRunning) {
        static bool installed;
        if (!installed) InstallView();
        installed = true;
    }
    if (g_stillHands && Status() == State::kRunning) {
        static bool installed;
        if (!installed) InstallHands();
        installed = true;
    }
    if ((g_noBob || g_noSway) && Status() == State::kRunning) {
        static bool installed;
        if (!installed) InstallBob();
        installed = true;
    }
    if ((AimRuns() || g_wallsWatched || g_dummyOn || g_killsOn || g_spawnerOn || g_noclip || g_travelOn) && Status() == State::kRunning) {
        static bool installed;
        if (!installed) InstallAim();
        installed = true;
    }
    if ((g_spinOn || g_followBody) && v.third && Status() == State::kRunning) {  // needs the view, which is there with third person
        static bool installed;
        if (!installed) { InstallSpin(); InstallBody(); }
        installed = true;
    }
    bool throws = g_predictThrows || g_traceThrows || g_traceOthersThrows || g_aimOn || g_bendOn;
    if (throws && Status() == State::kRunning) {
        static bool installed;
        if (!installed) InstallThrows(), InstallFlight();
        installed = true;
    }
    if (!(g_wanted || cheats || view || tracers || throws || reticle || hits || others || g_colorHud) || (Status() != State::kOff && Status() != State::kWaiting)) return;
    uint8_t* base = reinterpret_cast<uint8_t*>(GetModuleHandleW(L"FC_m64.dll"));
    if (!base) { InterlockedExchange(&g_state, LONG(State::kWaiting)); return; }
    StartGuard();
    bool ok = Bind(base);
    if (ok) InstallNames();
    ok = ok && Install();
    InterlockedExchange(&g_state, LONG(ok ? State::kRunning : State::kWrongVersion));
    if (ok) Log("Visuals: reading people");
}

void Snapshot(std::vector<Person>& out) {
    out.clear();
    ULONGLONG now = GetTickCount64();
    AcquireSRWLockExclusive(&g_lock);
    for (auto it = g_people.begin(); it != g_people.end();) {
        if (now - it->second.time > 500) { it = g_people.erase(it); continue; }  // gone, or the game is paused
        out.push_back(it->second.person);
        ++it;
    }
    if (g_self.time && now - g_self.time < 500 && !g_armsShown) out.push_back(g_self.person);
    ReleaseSRWLockExclusive(&g_lock);
}

}  // namespace entities

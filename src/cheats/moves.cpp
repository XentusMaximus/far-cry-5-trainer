// Bunnyhop, firing while sprinting, and not being knocked down.
#include "internal.h"

namespace entities {

volatile LONG g_hop, g_sprintFire, g_noRagdoll, g_jumpsAllowed, g_spaceHeld;
volatile LONG g_hopFailed, g_sprintFireFailed, g_ragdollFailed, g_movesReady, g_anyMove;

using CanJumpFn = bool (*)(Object* input);
using DevicesFn = Object* (*)();
using ButtonValueFn = float (*)(Object* devices, int level, uint32_t button, bool raw);
using ChangeStatFn = void (*)(Object* stats, int stat, const uint32_t* source);

CanJumpFn g_canJump;
WishFn g_wish;
PartOfPawnFn g_inputOf;
MotionOfFn g_motionOf;
ChangeStatFn g_addStat, g_removeStat;
DevicesFn g_inputDevices;
ButtonValueFn g_buttonValue;

// ---------------------------------------------------------------- bunnyhop

bool IsInAir(Object* pawn) {
    Object* motion = g_motionOf(pawn, 0);
    Object* body = motion ? At<Object*>(motion, kMotionBody) : nullptr;
    return body && At<bool (*)(Object*)>(At<Object*>(body, 0), kInAirIndex * 8)(body);
}

// Whether a button that the game has bound to jumping is down, on whatever device.
bool JumpButton() {
    Object* players = At<Object*>(g_game.base, kPlayers);
    if (!players || !(At<uint32_t>(players, kPlayersCount) & 0x7fffffff)) return false;
    Object* player = At<Object*>(At<Object*>(players, kPlayersList), 0);
    Object* owner = player ? At<Object*>(player, 8) : nullptr;
    Object* devices = g_inputDevices();
    if (!owner || !devices) return false;
    Object* inputs = owner + kPlayerInputs;
    Object* binding = At<Object*>(inputs, kBindings);
    uint32_t count = At<uint32_t>(inputs, kBindings + kListCount) & 0x7fffffff;
    for (uint32_t i = 0; binding && i < count && i < 4096; i++, binding += kBindingSize) {
        if (!binding[kBindingOn]) continue;
        Object *actions = At<Object*>(binding, kBindingActions), *buttons = At<Object*>(binding, kBindingButtons);
        uint32_t actionCount = At<uint32_t>(binding, kBindingActions + kListCount) & 0x7fffffff;
        uint32_t buttonCount = At<uint32_t>(binding, kBindingButtons + kListCount) & 0x7fffffff;
        bool jumps = false;
        for (uint32_t n = 0; n < actionCount && n < 64; n++) jumps = jumps || At<uint32_t>(actions, n * kActionSize) == kJumpAction;
        for (uint32_t n = 0; jumps && n < buttonCount && n < 16; n++) {
            uint32_t button = At<uint32_t>(buttons, n * 4);
            if (!(g_buttonValue(devices, At<int>(binding, kBindingLevel), button, false) > 0.3f)) continue;
            static volatile LONG told;
            if (InterlockedIncrement(&told) == 1) Log("Moves: the game says that a jump button is down (%u)", button);
            return true;
        }
    }
    return false;
}

bool JumpHeld() {
    if (!g_jumpsAllowed) return false;
    static volatile LONG failed;
    bool held = false;
    auto ask = [&] { held = JumpButton(); };
    if (g_inputDevices && g_buttonValue && !failed && !Guarded(ask)) {
        held = false;
        if (!InterlockedExchange(&failed, 1)) Log("Moves: the game's buttons are not built as expected, so bunnyhop only knows Space");
    }
    return held || g_spaceHeld;
}

// The first jump is the game's own. As long as the button stays down, each landing then gives the same wish to jump that a new
// press of the button gives. Without a jump before, holding it does nothing, such as on a ladder or in a car.
void UpdateHop(Object* pawn) {
    static bool s_flew;
    static DWORD s_inAir;  // when that was the case for the last time
    if (!g_hop || g_hopFailed || !JumpHeld()) { s_flew = false; return; }
    auto hop = [&] {
        DWORD now = GetTickCount();
        if (IsInAir(pawn)) {
            s_flew = true;
            s_inAir = now;
            return;
        }
        if (!s_flew) return;
        if (now - s_inAir > kLandingTime) { s_flew = false; return; }
        Object* input = g_inputOf(pawn);
        if (!input || At<Object*>(input, kInputPawn) != pawn || !g_canJump(input)) return;
        g_wish(pawn, kWishToJump, kJumpWishTime);
        static volatile LONG logged;
        if (InterlockedIncrement(&logged) <= 3) Log("Moves: landed with the jump button held, so the next jump follows");
    };
    if (!Guarded(hop) && !InterlockedExchange(&g_hopFailed, 1)) Log("Moves: jumping is not built as expected, so bunnyhop is left alone until the next start");
}

// ---------------------------------------------------------------- firing while sprinting

using AllowsFn = int (*)(Object* state, int action);
using UsableFn = bool (*)(Object* weapon);
AllowsFn g_shootAllows;
UsableFn g_usable[2];
UsableFn g_weaponUp;

// The state of shooting, asked what else may be done meanwhile. With no opinion on sprinting the others decide.
int ShootAllows(Object* state, int action) {
    int answer = g_shootAllows(state, action);
    if (!g_sprintFire || g_sprintFireFailed || action != kToSprint || answer != kNo) return answer;
    bool players = false;
    auto look = [&] {
        Object* start = state - At<int>(state, -4);
        Object* pawn = At<Object*>(start + At<int>(At<Object*>(start, kStateBases), 4), kStatePawn);
        players = pawn && IsPlayersHandle(At<Object*>(pawn, 8));
    };
    if (!Guarded(look)) {
        if (!InterlockedExchange(&g_sprintFireFailed, 1)) Log("Moves: shooting is not built as expected, so it ends the sprint as usual until the next start");
        return answer;
    }
    if (!players) return answer;
    static volatile LONG logged;
    if (InterlockedIncrement(&logged) == 1) Log("Moves: a shot leaves the sprint alone");
    return kNoOpinion;
}

template <int which>
bool Usable(Object* weapon) {
    bool usable = g_usable[which](weapon);
    if (usable || !g_sprintFire || __builtin_return_address(0) != g_game.base + kTriggerAsks) return usable;
    static volatile LONG logged;
    if (InterlockedIncrement(&logged) == 1) Log("Moves: the trigger leaves the sprint alone");
    return true;
}

// The state of shooting waits with its first shot until the weapon has left the pose of sprinting.
bool WeaponUp(Object* locomotion) {
    bool up = g_weaponUp(locomotion);
    if (up || !g_sprintFire || g_sprintFireFailed) return up;
    static volatile LONG logged;
    if (InterlockedIncrement(&logged) == 1) Log("Moves: the shot does not wait for the end of the sprint");
    return true;
}

// Reloading ends the sprint too, unless a stat allows it. Perks and the like give a pawn numbered stats, each with a list
// of what it comes from. This adds a source of our own, which is not one of the player's perks and so not in the save game.
constexpr uint32_t kOurSource = 0x49636557;

Object* StatOf(Object* stats) {
    int16_t number = At<int16_t>(At<Object*>(stats, kStatNumbers), kFireInSprint * 2);
    Object* all = At<Object*>(stats, kStatValues);
    return number < 0 || !all ? nullptr : all + number * kStatSize;
}

bool HasOurs(Object* stat) {
    Object* list = At<Object*>(stat, 0);
    uint32_t count = At<uint32_t>(stat, kListCount) & 0x7fffffff;
    for (uint32_t i = 0; list && i < count && i < 256; i++) if (At<uint32_t>(list, i * 4) == kOurSource) return true;
    return false;
}

void UpdateSprintFire(Object* pawn) {
    static Object* s_changed;  // the pawn that has our source
    if (g_sprintFireFailed || (!g_sprintFire && !s_changed)) return;
    auto change = [&] {
        Object* stats = At<Object*>(pawn, kPawnStats);
        if (!stats || (At<uint32_t>(stats, kStatNumbers + kListCount) & 0x7fffffff) <= uint32_t(kFireInSprint)) return;
        Object* stat = StatOf(stats);
        bool ours = stat && HasOurs(stat);
        if (!g_sprintFire) {
            if (ours) g_removeStat(stats, kFireInSprint, &kOurSource);  // the game frees the stat, or works it out again
            s_changed = nullptr;
            Log("Moves: firing in a sprint is off");
            return;
        }
        if (!ours) {
            bool fresh = !stat;
            g_addStat(stats, kFireInSprint, &kOurSource);
            stat = StatOf(stats);
            if (!stat || !HasOurs(stat)) {
                InterlockedExchange(&g_sprintFireFailed, 1);
                Log("Moves: the player's stats are not built as expected, so firing in a sprint is left alone until the next start");
                return;
            }
            if (fresh) for (int at : kStatParts) memcpy(stat + at, &kNoValue, 4);
            s_changed = pawn;
            static volatile LONG logged;
            if (InterlockedIncrement(&logged) <= 5) Log("Moves: firing in a sprint is on");
        }
        // The game works the values out again when perks change, and does not know our source then.
        const float allowed = 1;
        if (At<float>(stat, kStatFactor) != allowed) memcpy(stat + kStatFactor, &allowed, 4);
    };
    if (!Guarded(change) && !InterlockedExchange(&g_sprintFireFailed, 1))
        Log("Moves: the player's stats are not built as expected, so firing in a sprint is left alone until the next start");
}

// Says in the log what became of the first times that the trigger was pulled in a sprint.
void FollowTrigger(Object* pawn) {
    static int s_told;
    static DWORD s_pulled;
    static bool s_down;
    if (!g_sprintFire || g_sprintFireFailed || s_told >= 8) return;
    auto look = [&] {
        Object* state = At<Object*>(pawn, kPawnState);
        Object* input = g_inputOf(pawn);
        if (!state || !input) return;
        DWORD now = GetTickCount();
        bool sprints = At<uint8_t>(state, kSprints) & 0x80, down = At<uint8_t>(state, kTrigger);
        if (down && !s_down && sprints) s_pulled = now ? now : 1;
        s_down = down;
        if (!s_pulled || now - s_pulled < 400) return;
        bool fired = int(g_lastShot - s_pulled) >= 0;
        Log("Moves: trigger pulled in a sprint: %s, %s, forward %.2f, aiming %d", fired ? "fired" : "no shot", sprints ? "still sprinting" : "the sprint ended",
            At<float>(input, kForwardKey), At<uint8_t>(state, kAims));
        s_pulled = 0;
        s_told++;
    };
    if (!Guarded(look)) s_told = 8;
}

// ---------------------------------------------------------------- not being knocked down

using MustEnterFn = bool (*)(Object* pawn, Object* how);
using WantsFn = bool (*)(Object* pawn, int wish);
MustEnterFn g_mustStun;
WantsFn g_wants;

// The wish to go down ends by itself, so nothing else is needed. The damage and the push stay as they are.
bool MustStun(Object* pawn, Object* how) {
    if (g_noRagdoll) {
        bool players = false;
        auto look = [&] { players = IsPlayersHandle(At<Object*>(pawn, 8)); };
        if (Guarded(look) && players) {
            static volatile LONG logged;
            if (g_wants && g_wants(pawn, kWishToStun) && InterlockedIncrement(&logged) <= 3) Log("Moves: the player stays standing");
            return false;
        }
    }
    return g_mustStun(pawn, how);
}

// The entry is made while the game starts, so it is looked for once a player is there. It stays changed, like the tables.
void KeepStanding() {
    static bool s_done;
    if (s_done || !g_noRagdoll || g_ragdollFailed) return;
    MustEnterFn original = nullptr;
    auto change = [&] {
        Object* entries = At<Object*>(g_game.base, kStateEntries);
        uint32_t count = At<uint32_t>(g_game.base, kStateEntries + kListCount) & 0x7fffffff;
        for (uint32_t i = 0; entries && i < count && i < 512; i++) {
            Object* entry = At<Object*>(entries, i * 8);
            if (!entry || At<Object*>(entry, 0) != g_game.base + kStunEntry) continue;
            if (At<MustEnterFn>(entry, kStateMustEnter) != original) return;
            g_mustStun = original;
            InterlockedExchangePointer(reinterpret_cast<void**>(entry + kStateMustEnter), reinterpret_cast<void*>(&MustStun));
            s_done = true;
            return;
        }
    };
    if (!Resolve(kWants, g_wants)) g_wants = nullptr;  // only for the log
    if (Resolve(kMustStun, original) && Guarded(change) && s_done) { Log("Moves: ragdoll is off"); return; }
    InterlockedExchange(&g_ragdollFailed, 1);
    Log("Moves: what knocks the player down was not found, so that is left alone until the next start");
}

// ---------------------------------------------------------------- landing without a stagger

using LandedFn = void (*)(Object* state, Object* how);
LandedFn g_landed;
AllowsFn g_fallAllows, g_fallKeeps;
void (*g_fallHurts)(Object* pawn, bool deadly, float amount);
Object* (*g_fallLimits)(Object* pawn);
float (*g_withPerks)(Object* perks, int stat, float value, bool always);

bool GodModeIsOn() {
    Object* game = At<Object*>(g_game.base, kGamePointer);
    Object* world = game ? At<Object*>(game, kWorldInGame) : nullptr;
    Object* rules = world ? At<Object*>(world, kRulesInWorld) : nullptr;
    return rules && At<uint32_t>(rules, kGodMode) >= 1;
}

// A hard landing is told on as a soft one. The fall still hurts as much as before, and a deadly one stays deadly.
void Landed(Object* state, Object* how) {
    int hard = 0;
    float hurts = 0;
    Object* pawn = nullptr;
    auto soften = [&] {
        const bool harmless = g_softLanding != 0;
        if ((!g_noRagdoll && !harmless) || g_ragdollFailed) return;
        int told = At<int>(how, kLandedHow);
        if (told < kHardLanding || told > kDeadlyLanding + 1) return;
        pawn = At<Object*>(state + At<int>(At<Object*>(state, kLandedBases), 4), kLandedPawn);
        if (!pawn || !IsPlayersHandle(At<Object*>(pawn, 8))) return;
        InterlockedExchange(&g_softLanding, 0);
        const bool god = harmless || GodModeIsOn();
        if (told >= kDeadlyLanding && !god) return;
        if (!god && At<uint8_t>(g_game.base, kDecidesDamage)) {
            Object* limits = g_fallLimits(pawn);
            if (limits) hurts = g_withPerks(pawn + kPawnPerks, kFallDamageStat, At<float>(limits, kFallDamage + (told - kHardLanding) * 4), true);
        }
        const int soft = 0;
        memcpy(how + kLandedHow, &soft, 4);
        hard = told;
    };
    if (!Guarded(soften) && !InterlockedExchange(&g_ragdollFailed, 1))
        Log("Moves: landing is not built as expected, so that is left alone until the next start");
    g_landed(state, how);
    if (!hard) return;
    auto finish = [&] {
        memcpy(how + kLandedHow, &hard, 4);
        if (hurts > 0) g_fallHurts(pawn, false, hurts);
    };
    bool done = Guarded(finish);
    static volatile LONG logged;
    if (InterlockedIncrement(&logged) <= 3) Log("Moves: a landing of strength %d without a stagger, damage %.0f%s", hard, hurts, done ? "" : " (failed)");
}

bool PlayerFalls(Object* state) {
    if (!g_noRagdoll || g_ragdollFailed) return false;
    bool players = false;
    auto look = [&] {
        Object* start = state - At<int>(state, -4);
        Object* pawn = At<Object*>(start + At<int>(At<Object*>(start, kFallBases), 4), kFallPawn);
        players = pawn && IsPlayersHandle(At<Object*>(pawn, 8));
    };
    if (!Guarded(look) && !InterlockedExchange(&g_ragdollFailed, 1))
        Log("Moves: falling is not built as expected, so that is left alone until the next start");
    return players;
}

int FallAllows(Object* state, int action) {
    int answer = g_fallAllows(state, action);
    if (action == kHolsterInFall) return answer == kYes && PlayerFalls(state) ? int(kNoOpinion) : answer;
    for (int stopped : kStopsInFall) if (action == stopped && answer == kNo && PlayerFalls(state)) return kYes;
    return answer;
}

int FallKeeps(Object* state, int kind) {
    int answer = g_fallKeeps(state, kind);
    return kind == kWeaponInHand && answer == kNo && PlayerFalls(state) ? int(kYes) : answer;
}

void InstallLanding() {
    if (Resolve(kFallHurts, g_fallHurts) && Resolve(kFallLimits, g_fallLimits) && Resolve(kWithPerks, g_withPerks) &&
        Is(kLanded, 0) && Is(kFallAllows, kAllowsIndex) && Is(kFallKeeps, kKeepsIndex) &&
        Swap(kLanded, 0, &Landed, g_landed) && Swap(kFallAllows, kAllowsIndex, &FallAllows, g_fallAllows) &&
        Swap(kFallKeeps, kKeepsIndex, &FallKeeps, g_fallKeeps)) return;
    InterlockedExchange(&g_ragdollFailed, 1);
    Log("Moves: what happens after a fall was not found");
}

// ---------------------------------------------------------------- all of them

void UpdateMoves(Object* pawn) {
    if (!g_movesReady) return;
    UpdateHop(pawn);
    UpdateSprintFire(pawn);
    FollowTrigger(pawn);
    KeepStanding();
}

void InstallMoves() {
    if (!(Resolve(kCanJump, g_canJump) && Resolve(kWish, g_wish) && Resolve(kInputOf, g_inputOf) && Resolve(kMotionOf, g_motionOf))) {
        InterlockedExchange(&g_hopFailed, 1);
        Log("Moves: jumping was not found");
    }
    if (!(Resolve(kInputDevices, g_inputDevices) && Resolve(kButtonValue, g_buttonValue))) {
        g_inputDevices = nullptr;
        Log("Moves: the game's buttons were not found, so bunnyhop only knows Space");
    }
    if (!(Resolve(kAddStat, g_addStat) && Resolve(kRemoveStat, g_removeStat))) {
        InterlockedExchange(&g_sprintFireFailed, 1);
        Log("Moves: the player's stats were not found");
    }
    bool found = Is(kShootAllows, kAllowsIndex) && Is(kUsableInSprint[0], kUsableIndex) && Is(kUsableInSprint[1], kUsableIndex) &&
                 Is(kWeaponUp, kWeaponUpIndex);
    if (!found || !Swap(kShootAllows, kAllowsIndex, &ShootAllows, g_shootAllows) ||
        !Swap(kUsableInSprint[0], kUsableIndex, &Usable<0>, g_usable[0]) || !Swap(kUsableInSprint[1], kUsableIndex, &Usable<1>, g_usable[1]) ||
        !Swap(kWeaponUp, kWeaponUpIndex, &WeaponUp, g_weaponUp)) {
        InterlockedExchange(&g_sprintFireFailed, 1);
        Log("Moves: what ends the sprint was not found");
    }
    InstallLanding();
    InterlockedExchange(&g_movesReady, 1);
}

void SetMoves(bool hop, bool fireInSprint, bool noRagdoll) {
    InterlockedExchange(&g_hop, hop);
    InterlockedExchange(&g_sprintFire, fireInSprint);
    InterlockedExchange(&g_noRagdoll, noRagdoll);
    InterlockedExchange(&g_anyMove, hop || fireInSprint || noRagdoll);
}

void AllowJumps(bool allowed, bool space) {
    InterlockedExchange(&g_jumpsAllowed, allowed);
    InterlockedExchange(&g_spaceHeld, space);
}

bool MovesWork() { return !g_hopFailed && !g_sprintFireFailed && !g_ragdollFailed; }

}  // namespace entities

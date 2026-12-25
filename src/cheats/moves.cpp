// Bunnyhop, and firing while sprinting.
#include "internal.h"

namespace entities {

volatile LONG g_hop, g_sprintFire, g_jumpsAllowed, g_spaceHeld;
volatile LONG g_hopFailed, g_sprintFireFailed, g_movesReady, g_anyMove;

using CanJumpFn = bool (*)(Object* input);
using PartOfPawnFn = Object* (*)(Object* pawn);
using MotionOfFn = Object* (*)(Object* pawn, int unused);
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

// ---------------------------------------------------------------- both

void UpdateMoves(Object* pawn) {
    if (!g_movesReady) return;
    UpdateHop(pawn);
    UpdateSprintFire(pawn);
    FollowTrigger(pawn);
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
    InterlockedExchange(&g_movesReady, 1);
}

void SetMoves(bool hop, bool fireInSprint) {
    InterlockedExchange(&g_hop, hop);
    InterlockedExchange(&g_sprintFire, fireInSprint);
    InterlockedExchange(&g_anyMove, hop || fireInSprint);
}

void AllowJumps(bool allowed, bool space) {
    InterlockedExchange(&g_jumpsAllowed, allowed);
    InterlockedExchange(&g_spaceHeld, space);
}

bool MovesWork() { return !g_hopFailed && !g_sprintFireFailed; }

}  // namespace entities

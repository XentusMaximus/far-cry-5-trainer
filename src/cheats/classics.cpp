// Stamina, oxygen, homeopathics, stealth, speed, slow motion, jammed weapons, fishing, countdowns, money, perks,
// crafting and the shop.
#include "internal.h"

#include <algorithm>
#include <cmath>
#include <vector>

namespace entities {

uint32_t CountAt(Object* object, int list) { return At<uint32_t>(object, list + 4) & 0x7fffffff; }  // of a list in the middle of something

volatile LONG g_stamina, g_oxygen, g_buffs, g_stealth, g_jam, g_line, g_money, g_perks, g_components, g_potions, g_crafting, g_shop;
volatile LONG g_speed = 100, g_time = 100, g_jump = 100;  // in percent
volatile LONG g_addTime;                    // seconds that countdowns still have to get
volatile LONG g_anyClassic;

// The parts work without each other, and each is left alone after it failed once.
enum Part { kJumpPart, kBody, kBag, kStealthPart, kTimePart, kPerkPart, kShopPart, kTimerPart, kLinePart, kJamPart, kParts };
const char* const kPartNames[kParts] = {"jump height", "stamina, oxygen and speed", "money and homeopathics", "stealth", "slow motion", "perk points", "the shop",
                                        "countdowns", "the fishing line", "jammed weapons"};
volatile LONG g_partFailed[kParts];

void PartFailed(Part part) {
    if (!InterlockedExchange(&g_partFailed[part], 1)) Log("Classics: %s: the game is not built as expected, so this is left alone until the next start", kPartNames[part]);
}

template <typename Call>
void Try(Part part, Call call) {
    if (!g_partFailed[part] && !Guarded(call)) PartFailed(part);
}

using SpeedFn = void (*)(Object* counters);
using FishingFn = void (*)(Object* self, float seconds);
using ActivityFn = bool (*)(Object* activity, float seconds);
using CanCraftFn = bool (*)(Object* inventory, Object* recipe);
using QuantityFn = int (*)(Object* inventory, uint64_t item);
using SetQuantityFn = void (*)(Object* inventory, uint64_t item, int amount);
using AddToLimitFn = bool (*)(Object* timer, float seconds);
using SetTimerFn = void (*)(Object* timer, float seconds, bool tell);
using ShopStateFn = uint8_t* (*)(Object* states, const uint64_t* item);

SpeedFn g_updateSpeed[2];
FishingFn g_fishing;
ActivityFn g_activity;
CanCraftFn g_canCraft;
AddToLimitFn g_addToLimit;
SetTimerFn g_setTimer;
ShopStateFn g_shopState;
ClassFn g_playerCountersClass, g_abilitiesClass, g_bagClass;
volatile LONG g_classicsReady;
volatile LONG g_playerTicks;  // GetTickCount of the player's last update
Object* g_pawnNow;            // the player's pawn, only used by the game's thread for the player

// ---------------------------------------------------------------- the player's body

void Fill(Object* counters, int which) {
    Object* attribute = At<Object*>(counters, which);
    if (!attribute) return;
    float most = At<float>(attribute, kAttributeMost), now = At<float>(attribute, kAttributeValue);
    if (most > 0 && most < 1e6f && now < most) memcpy(attribute + kAttributeValue, &most, sizeof(most));
}

void Times(Object* at, float factor) {
    float v = At<float>(at, 0) * factor;
    if (v > 0 && v < 200) memcpy(at, &v, sizeof(v));
}

// The game works out the player's speeds anew in each update, so they are only made larger after that.
template <int N>
void UpdateSpeed(Object* counters) {
    g_updateSpeed[N](counters);
    if (g_speed == 100) return;
    Try(kBody, [&] {
        Object* handle = At<Object*>(counters, 8);
        Object* pawn = g_pawnNow;
        if (!IsPlayersHandle(handle) || !pawn || At<Object*>(pawn, 8) != handle) return;
        Object* state = At<Object*>(pawn, kPawnState);
        if (!state) return;
        for (int at : kSpeeds) Times(state + at, float(g_speed) / 100);
        static volatile LONG logged;
        if (!InterlockedExchange(&logged, 1)) Log("Classics: speed, walking now x%.2f, sprinting %.1f m/s", At<float>(state, kSpeeds[0]), At<float>(state, kSpeeds[1]));
    });
}

// Always worked out from the usual height, so it does not grow from update to update. Switched off, the game's own is back.
void UpdateJump(Object* pawn) {
    static bool changed;  // only the game's thread for the player comes here
    // The game jumps harder with more gravity, so that the height stays the same. Here the jump stays the same.
    LONG percent = g_jump;
    if (const float pull = PlayersGravity(); pull != 1) percent = LONG(float(percent) / std::min(std::max(pull, 0.02f), 10.0f));
    if (percent == 100 && !changed) return;
    Try(kJumpPart, [&] {
        Object* state = At<Object*>(pawn, kPawnState);
        if (!state) return;
        float usual = At<float>(state, kJumpUsual), asked = At<float>(pawn, kJumpAsked);
        if (asked > 0) usual = asked;
        if (!(usual > 0 && usual < 100)) return;
        float height = usual * float(percent) / 100;
        memcpy(state + kJumpNow, &height, sizeof(height));
        changed = percent != 100;
        static volatile LONG logged;
        if (changed && !InterlockedExchange(&logged, 1)) Log("Classics: jump height, usually %.2f m, now %.2f m", usual, height);
    });
}

void UpdateBody(Object* entity) {
    if (!g_stamina && !g_oxygen && g_speed == 100) return;
    Try(kBody, [&] {
        Object* counters = Component(entity, g_playerCountersClass());
        static volatile LONG logged;
        if (!InterlockedExchange(&logged, 1)) {
            Object* table = counters ? At<Object*>(counters, 0) : nullptr;
            Log("Classics: the player's needs are of class %llx, speed by %llx", table ? static_cast<unsigned long long>(table - g_game.base) : 0,
                table ? At<unsigned long long>(table, kSpeedIndex * 8) - reinterpret_cast<uintptr_t>(g_game.base) : 0);
        }
        if (!counters) return;
        if (g_stamina) Fill(counters, kStamina);
        if (g_oxygen) { Fill(counters, kOxygen); Fill(counters, kOxygenMask); }
    });
}

void UpdateStealth() {
    static bool ours;
    if (!g_stealth && !ours) return;
    Try(kStealthPart, [] {
        Object* game = At<Object*>(g_game.base, kGamePointer);
        Object* world = game ? At<Object*>(game, kWorldInGame) : nullptr;
        Object* rules = world ? At<Object*>(world, kRulesInWorld) : nullptr;
        if (!rules) return;
        volatile uint32_t* ignored = reinterpret_cast<uint32_t*>(rules + kPlayerIgnored);
        if (g_stealth && *ignored == 0) {
            *ignored = 1;
            if (!ours) Log("Classics: stealth on");
            ours = true;
        } else if (!g_stealth) {
            if (*ignored == 1) *ignored = 0;
            ours = false;
            Log("Classics: stealth off");
        }
    });
}

// ---------------------------------------------------------------- the world

// The game's own changes, such as its slow motion for a wheel or a pause, are left as they are.
void UpdateTime(bool normal) {
    static double ours;
    static SRWLOCK lock = SRWLOCK_INIT;  // the trainer's thread puts it back when there is no player any more
    if (!ours && (normal || g_time == 100)) return;
    AcquireSRWLockExclusive(&lock);
    Try(kTimePart, [&] {
        Object* clock = At<Object*>(g_game.base, kClock);
        if (!clock) return;
        volatile double* scale = reinterpret_cast<double*>(clock + kTimeScale);
        double now = *scale;
        if (now != 1 && now != ours) return;
        double wanted = normal || g_time == 100 ? 1 : g_time / 100.0;
        if (now != wanted) {
            *scale = wanted;
            static volatile LONG logged;
            if (InterlockedIncrement(&logged) <= 6) Log("Classics: the game runs at %.2f", wanted);
        }
        ours = wanted == 1 ? 0 : wanted;
    });
    ReleaseSRWLockExclusive(&lock);
}

bool Jammed(Object* handle) {
    if (!g_jam || !handle) return false;
    if (IsPlayersHandle(handle)) return false;
    uint64_t id = 0;
    Try(kJamPart, [&] { id = At<uint64_t>(handle, 0); });
    AcquireSRWLockShared(&g_lock);
    auto it = g_people.find(id);
    bool jammed = it != g_people.end() && it->second.person.kind == kHuman && it->second.person.relation == kHostile;
    ReleaseSRWLockShared(&g_lock);
    static volatile LONG logged;
    if (jammed && !InterlockedExchange(&logged, 1)) Log("Classics: an enemy's shot was held back");
    return jammed;
}

void Fishing(Object* self, float seconds) {
    g_fishing(self, seconds);
    if (!g_line) return;
    Try(kLinePart, [&] {
        // The table belongs to a base class in the middle of the object: the game finds its start like this as well.
        Object* state = self - At<int>(self - 4, 0) - kFishingBase;
        float health = At<float>(state, kLineHealth);
        if (!(health >= -10 && health <= 1)) return;
        const float whole = 1, none = 0;
        memcpy(state + kLineHealth, &whole, 4);
        memcpy(state + kLineBreaks, &none, 4);
        static volatile LONG logged;
        if (health < 1 && !InterlockedExchange(&logged, 1)) Log("Classics: the fishing line was at %.2f and is whole again", health);
    });
}

// Countdowns of missions that are told as activities. The game calls this for each of them while it runs.
volatile LONG g_addToActivities, g_activitiesUntil, g_addNumber;  // the last one counts how often time was added

bool Activity(Object* activity, float seconds) {
    bool changed = g_activity(activity, seconds);
    LONG add = g_addToActivities;
    if (!add || LONG(GetTickCount()) - g_activitiesUntil > 0) return changed;
    static Object* s_done[32];
    static LONG s_doneFor, s_count;
    static SRWLOCK s_lock = SRWLOCK_INIT;
    AcquireSRWLockExclusive(&s_lock);
    if (s_doneFor != g_addNumber) { s_doneFor = g_addNumber; s_count = 0; }
    bool fresh = s_count < 32 && std::find(s_done, s_done + s_count, activity) == s_done + s_count;
    if (fresh) s_done[s_count++] = activity;
    ReleaseSRWLockExclusive(&s_lock);
    if (!fresh) return changed;
    Try(kTimerPart, [&] {
        if (At<int>(activity, kActivityState) != kActivityRuns) return;
        Object* all = At<Object*>(activity, kObjectives);
        if (!all) return;
        Object* list = At<Object*>(all, 8);
        uint32_t count = CountAt(all, 0x10);
        for (uint32_t i = 0; list && i < count && i < 256; i++) {
            Object* objective = At<Object*>(list, i * 8);
            Object* timer = objective ? objective + kObjectiveTimer : nullptr;
            if (!timer || At<float>(timer, kTimerLimit) <= 0) continue;
            if (!g_addToLimit(timer, float(add))) continue;
            changed = true;  // the game then tells everybody who shows it
            Log("Classics: %ld seconds more for an objective, its limit is now %.0f", add, At<float>(timer, kTimerLimit));
        }
    });
    return changed;
}

// The other countdowns have names, which scripts use.
int AddToTimers(Object* node, float add, int depth = 0) {
    if (!node || depth > 40) return 0;
    int count = AddToTimers(At<Object*>(node, 0), add, depth + 1) + AddToTimers(At<Object*>(node, 8), add, depth + 1);
    Object* timer = At<Object*>(node, kTreeObject);
    if (!timer) return count;
    uint32_t flags = At<uint32_t>(timer, kTimerFlags);
    float left = At<float>(timer, kTimerSeconds);
    if (!(flags & 1) || (flags & 2) || !(left > 0 && left < 1e6f)) return count;  // stopped, or counts up
    g_setTimer(timer, left + add, false);
    Log("Classics: a countdown went from %.0f to %.0f seconds", left, left + add);
    return count + 1;
}

void UpdateTimers() {
    LONG add = InterlockedExchange(&g_addTime, 0);
    if (!add) return;
    InterlockedExchange(&g_activitiesUntil, LONG(GetTickCount()) + 500);
    InterlockedExchange(&g_addToActivities, add);
    InterlockedIncrement(&g_addNumber);
    Try(kTimerPart, [&] {
        Object* timers = At<Object*>(g_game.base, kNamedTimers);
        int count = timers ? AddToTimers(At<Object*>(timers, kTimerTree), float(add)) : 0;
        if (!count) Log("Classics: no countdown with a name runs now");
    });
}

// ---------------------------------------------------------------- items

struct Potion { Object* item; float seconds; int count; bool active, seen; float held; };  // held: seconds that it worked longer than it should
std::vector<Potion> g_potionsHeld;  // only used in the player's update
volatile LONG g_potionSold;         // so what was held is not true any more

bool IsPotion(Object* item) { return At<Object*>(item, 8) == g_game.base + kPotionItem; }

void HoldPotion(Object* item) {
    float seconds = At<float>(item, kPotionSeconds);
    int count = At<int>(item, kPieces);
    bool active = item[kPotionActive] != 0 && seconds > 0;
    auto it = std::find_if(g_potionsHeld.begin(), g_potionsHeld.end(), [&](const Potion& p) { return p.item == item; });
    if (it == g_potionsHeld.end()) {
        g_potionsHeld.push_back({item, seconds, count, active, true, 0});
        return;
    }
    it->seen = true;
    if (!active || !it->active || seconds > it->seconds) it->held = 0;  // over, or taken again
    if (g_buffs && active && it->active && seconds < it->seconds) {
        it->held += it->seconds - seconds;
        memcpy(item + kPotionSeconds, &it->seconds, 4);
        static volatile LONG logged;
        if (!InterlockedExchange(&logged, 1)) Log("Classics: a homeopathic stays at %.0f seconds", it->seconds);
    } else if (!g_buffs && it->held > 0) {
        // Switched off: the time goes on from where it would be. The game ends the effect itself when nothing is left.
        float left = std::max(seconds - it->held, 0.001f);
        memcpy(item + kPotionSeconds, &left, 4);
        Log("Classics: a homeopathic worked %.0f seconds longer, now %.0f are left", it->held, left);
        it->seconds = left;
        it->held = 0;
    } else {
        it->seconds = seconds;
    }
    it->active = active;
    if (g_potions && count > 0 && count < it->count && it->count < 1000) memcpy(item + kPieces, &it->count, 4);
    else it->count = count;
}

void HoldPotions(Object* entry, int depth = 0) {
    if (!entry || depth > 40) return;
    Object* item = At<Object*>(entry, kTreeObject);
    if (item && IsPotion(item)) HoldPotion(item);
    HoldPotions(At<Object*>(entry, 0), depth + 1);
    HoldPotions(At<Object*>(entry, 8), depth + 1);
}

// Called before the game takes an item away. True: it stays, and the game is told that it was taken.
bool StaysInBag(Object* inventory, uint64_t item, int reason) {
    if (!g_components && !g_crafting && !g_potions) return false;
    bool stays = false;
    Try(kBag, [&] {
        if (!IsPlayersHandle(At<Object*>(inventory, 8))) return;
        if (reason == kCrafted) { stays = g_components || g_crafting; return; }
        if (!g_potions) return;
        Object* found = g_findItem(inventory, item);
        if (!found || !IsPotion(found)) return;
        stays = reason != kSold;
        if (!stays) InterlockedExchange(&g_potionSold, 1);
    });
    return stays;
}

bool CanCraft(Object* inventory, Object* recipe) {
    bool can = g_canCraft(inventory, recipe);
    if (can || !g_crafting || !recipe) return can;
    Try(kBag, [&] {
        if (!IsPlayersHandle(At<Object*>(inventory, 8))) return;
        auto room = At<QuantityFn>(At<Object*>(inventory, 0), kRoomIndex * 8);
        can = room(inventory, At<uint64_t>(recipe, kProduct)) != 0;
    });
    return can;
}

void FillPurse(Object* inventory) {
    Object* items = At<Object*>(g_game.base, kSpecialItems);
    uint64_t money = items ? At<uint64_t>(items, kMoneyItem) : 0;
    if (!money || money == ~0ull) return;
    int has = At<QuantityFn>(At<Object*>(inventory, 0), kQuantityIndex * 8)(inventory, money);
    static int most = kFullPurse;  // less if the game does not let the purse get so full
    if (has < 0 || has >= most) return;
    At<SetQuantityFn>(At<Object*>(inventory, 0), kSetQuantityIndex * 8)(inventory, money, kFullPurse);
    int now = At<QuantityFn>(At<Object*>(inventory, 0), kQuantityIndex * 8)(inventory, money);
    most = std::min(kFullPurse, std::max(now, 1));
    static volatile LONG logged;
    if (InterlockedIncrement(&logged) <= 5) Log("Classics: filled the purse from %d to %d dollars", has, now);
}

void UpdateBag(Object* entity) {
    if (InterlockedExchange(&g_potionSold, 0)) for (Potion& p : g_potionsHeld) p.count = 0;
    bool owed = false;
    for (const Potion& p : g_potionsHeld) owed |= p.held > 0;
    bool potions = g_buffs || g_potions || owed;
    if (!potions) g_potionsHeld.clear();
    if (!g_money && !potions) return;
    Try(kBag, [&] {
        Object* inventory = Component(entity, g_bagClass());
        if (!inventory || At<Object*>(inventory, 0) != g_game.base + kInventoryTable) return;
        static DWORD next;
        if (g_money && LONG(GetTickCount() - next) >= 0) {
            next = GetTickCount() + 500;
            FillPurse(inventory);
        }
        if (!potions) return;
        for (Potion& p : g_potionsHeld) p.seen = false;
        HoldPotions(At<Object*>(inventory, kItemTree + 0x10));
        g_potionsHeld.erase(std::remove_if(g_potionsHeld.begin(), g_potionsHeld.end(), [](const Potion& p) { return !p.seen; }), g_potionsHeld.end());
    });
}

void UpdatePerks(Object* entity) {
    if (!g_perks) return;
    Try(kPerkPart, [&] {
        Object* abilities = Component(entity, g_abilitiesClass());
        if (!abilities || At<Object*>(abilities, 0) != g_game.base + kAbilitiesTable) return;
        int has = At<int>(abilities, kPerkPoints);
        if (has >= kEnoughPerks) return;
        memcpy(abilities + kPerkPoints, &kEnoughPerks, 4);
        static volatile LONG logged;
        if (InterlockedIncrement(&logged) <= 5) Log("Classics: perk points from %d to %d", has, kEnoughPerks);
    });
}

// What the game sells is locked by a state for each thing. Those that only wait for progress in the game are opened, and
// closed again when this is switched off. What needs a purchase, an account or the network is left alone.
void UpdateShop() {
    static std::vector<uint64_t> opened;
    static DWORD next;
    if (!g_shop && opened.empty()) return;
    if (g_shop && LONG(GetTickCount() - next) < 0) return;
    next = GetTickCount() + 3000;
    Try(kShopPart, [&] {
        Object* states = g_game.base + kShopStates;
        if (!g_shop) {
            for (uint64_t id : opened) {
                uint8_t* state = g_shopState(states, &id);
                if (state && *state == 1) *state = 0;
            }
            Log("Classics: locked %d things in the shop again", int(opened.size()));
            opened.clear();
            return;
        }
        Object* shop = At<Object*>(g_game.base, kShop);
        Object* list = shop && At<uint64_t>(shop, kShopList) ? At<Object*>(shop, kShopList + 8) : nullptr;
        if (reinterpret_cast<uintptr_t>(list) < 2) return;  // not loaded yet
        Object* items = At<Object*>(list, 0x20);
        uint32_t count = CountAt(list, 0x28);
        size_t before = opened.size();
        int left = 0;
        for (uint32_t i = 0; items && i < count && i < 20000; i++) {
            Object* item = At<Object*>(items, i * 16 + 8);
            if (reinterpret_cast<uintptr_t>(item) < 2) continue;
            bool waits = false, bought = item[kDlcFlag] && At<uint32_t>(item, kDlcNumber);
            for (int at : kProgressLocks) waits |= item[at] != 0;
            for (int at : kPaidLocks) bought |= item[at] != 0;
            if (!waits) continue;
            uint64_t id = At<uint64_t>(item, 0x20);
            uint8_t* state = g_shopState(states, &id);
            if (!state || *state != 0) continue;
            if (bought) { left++; continue; }
            *state = 1;
            opened.push_back(id);
        }
        static volatile LONG logged;
        if (opened.size() != before && InterlockedIncrement(&logged) <= 5)
            Log("Classics: opened %d of %u things in the shop, %d stay locked as they are not part of the game's progress", int(opened.size() - before), count, left);
    });
}

// ---------------------------------------------------------------- all of them

void UpdateClassics(Object* pawn) {
    if (!g_classicsReady) return;
    InterlockedExchange(&g_playerTicks, LONG(GetTickCount()));
    g_pawnNow = pawn;
    Object* entity = nullptr;
    auto look = [&] {
        Object* handle = At<Object*>(pawn, 8);
        entity = handle ? At<Object*>(handle, 0x10) : nullptr;
    };
    if (!Guarded(look) || !entity) return;
    UpdateJump(pawn);
    UpdateBody(entity);
    UpdateStealth();
    UpdateTime(false);
    UpdateTimers();
    UpdateBag(entity);
    UpdatePerks(entity);
    UpdateShop();
}

void InstallClassics() {
    struct { const char* name; bool ok; } parts[] = {
        {"speed", Resolve(kPlayerCountersClass, g_playerCountersClass) && Is(kSpeed[0], kSpeedIndex) && Is(kSpeed[1], kSpeedIndex)},
        {"fishing", Is(kFishing, 0)},
        {"activities", Resolve(kAddToLimit, g_addToLimit) && Resolve(kSetTimer, g_setTimer) && Is(kActivity, kActivityIndex)},
        {"items", Resolve(kInventoryClass, g_bagClass) && Resolve(kFindItem, g_findItem) && Is(kCanCraft, kCanCraftIndex) && Is(kQuantity, kQuantityIndex) && Is(kSetQuantity, kSetQuantityIndex) && Is(kRoom, kRoomIndex)},
        {"perks", Resolve(kAbilitiesClass, g_abilitiesClass)},
        {"shop", Resolve(kShopState, g_shopState)}};
    const Part which[] = {kBody, kLinePart, kTimerPart, kBag, kPerkPart, kShopPart};
    for (int i = 0; i < 6; i++) if (!parts[i].ok) PartFailed(which[i]);
    if (parts[0].ok && !(Swap(kSpeed[0], kSpeedIndex, &UpdateSpeed<0>, g_updateSpeed[0]) && Swap(kSpeed[1], kSpeedIndex, &UpdateSpeed<1>, g_updateSpeed[1]))) PartFailed(kBody);
    if (parts[1].ok && !Swap(kFishing, 0, &Fishing, g_fishing)) PartFailed(kLinePart);
    if (parts[2].ok && !Swap(kActivity, kActivityIndex, &Activity, g_activity)) PartFailed(kTimerPart);
    if (parts[3].ok && !Swap(kCanCraft, kCanCraftIndex, &CanCraft, g_canCraft)) PartFailed(kBag);
    InterlockedExchange(&g_classicsReady, 1);
    Log("Classics: ready");
}

// From the trainer's own thread: a loading screen or the main menu has no player, and should not be slow.
void PollClassics() {
    if (!g_classicsReady || LONG(GetTickCount()) - g_playerTicks <= 1000) return;
    UpdateTime(true);
    InterlockedExchange(&g_addTime, 0);
}

void SetClassics(const Classics& c) {
    const struct { volatile LONG* flag; bool on; } all[] = {
        {&g_stamina, c.stamina}, {&g_oxygen, c.oxygen}, {&g_buffs, c.buffs}, {&g_stealth, c.stealth}, {&g_jam, c.jam}, {&g_line, c.line},
        {&g_money, c.money}, {&g_perks, c.perks}, {&g_components, c.components}, {&g_potions, c.potions}, {&g_crafting, c.crafting}, {&g_shop, c.shop}};
    bool any = false;
    for (auto& a : all) {
        InterlockedExchange(a.flag, a.on);
        any |= a.on;
    }
    auto percent = [](float v, float low, float high) { return LONG(std::min(std::max(v, low), high) * 100 + 0.5f); };
    InterlockedExchange(&g_speed, percent(c.speed, 1, 10));
    InterlockedExchange(&g_time, percent(c.time, 0.05f, 1));
    InterlockedExchange(&g_jump, percent(c.jump, 1, 20));
    InterlockedExchange(&g_anyClassic, any || g_speed != 100 || g_time != 100 || g_jump != 100);
}

void AddTime(int seconds) { InterlockedExchangeAdd(&g_addTime, seconds); }

bool ClassicsWork() {
    for (volatile LONG& failed : g_partFailed) if (failed) return false;
    return true;
}

}  // namespace entities

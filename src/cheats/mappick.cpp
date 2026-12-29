// Fast travel to any place on the map. Picking one where there is nothing asks the game's own question, as for a settlement.
#include "internal.h"
#include "travel.h"

#include <atomic>
#include <utility>

namespace entities {
namespace {

using MapStepFn = uint64_t (*)(Object* page, int event);
using MapCursorFn = Vector* (*)(Object* page, Vector* out);
using MapButtonsFn = void (*)(Object* page, uint8_t* question, const uint8_t* on);
using QuestionFn = void (*)(uint8_t* question);
using GameTextFn = void* (*)(Object* texts, void* out, int number, const void* values, bool);
using StoreFn = void (*)(Object* store, Object* value);
using StoreReadFn = uint8_t* (*)(Object* store, Object* value);
using StoreFindFn = Object* (*)(Object* store, const void* key);
using StoreTellFn = void (*)(Object* store, const void* key, void*);
using SetQuestionFn = void (*)(uint8_t* to, const uint8_t* from);
using ShowQuestionFn = void (*)(Object* binding, const uint8_t* on);
using LeaveMapFn = void (*)(Object* pause, int why);

MapStepFn g_mapStep;
MapCursorFn g_mapCursor;
MapButtonsFn g_mapButtons;
QuestionFn g_questionStarts, g_questionEnds;
GameTextFn g_gameText;
StoreFn g_storeLocks, g_storeFrees, g_storeWrites, g_storeWritten;
StoreReadFn g_storeReads;
StoreFindFn g_storeFinds;
StoreTellFn g_storeTells;
SetQuestionFn g_setQuestion;
ShowQuestionFn g_showQuestion;
LeaveMapFn g_leaveMap;

volatile LONG g_mapPickWorks = 1;
std::atomic<ULONGLONG> g_mapSeen{0};
Vector g_picked;           // only used by the map's page
int g_answer;              // 1 by land, 2 by air. Only used by the map's page

bool ReadFlag(Object* page, int at) {
    Object* store = At<Object*>(g_game.base, kStore);
    Object* value = At<Object*>(page, at);
    g_storeLocks(store, value);
    const bool on = *g_storeReads(store, value) != 0;
    g_storeFrees(store, value);
    return on;
}

void Answered(Object* page, int how) {
    const uint8_t off = 0;
    g_showQuestion(page + kMapQuestion, &off);
    g_answer = how;
}
void ByLand(Object* page) { Answered(page, 1); }
void ByAir(Object* page) { Answered(page, 2); }

void Ask(Object* page) {
    Object* store = At<Object*>(g_game.base, kStore);
    Object* texts = At<Object*>(g_game.base, kGameTexts);
    if (!store || !texts) return;
    alignas(16) uint8_t question[0x80] = {};
    const uint8_t none[0x20] = {}, on = 1;
    g_questionStarts(question);
    g_gameText(texts, question, kTravelTitle, none, false);
    g_gameText(texts, question + 0x10, kTravelQuestion, none, false);
    g_mapButtons(page, question, &on);
    // The game's buttons lead to its own travelling, which needs a settlement.
    Object* buttons = At<Object*>(question, kButtons);
    const uint32_t count = At<uint32_t>(question, kButtons + kListCount) & 0x7fffffff;
    int ours = 0;
    for (uint32_t i = 0; buttons && i < count && i < 10; i++) {
        uint8_t* call = buttons + i * kButtonSize + kButtonCall;
        void* to = At<void*>(call, 0);
        void* instead = to == g_game.base + kMapByLand.at ? reinterpret_cast<void*>(&ByLand) : to == g_game.base + kMapByAir.at ? reinterpret_cast<void*>(&ByAir) : nullptr;
        if (instead) memcpy(call, &instead, sizeof(instead)), ours++;
    }
    if (ours) {
        Object* value = g_storeFinds(store, g_game.base + kQuestionKey);
        g_storeWrites(store, value);
        g_setQuestion(g_storeReads(store, value), question);
        g_storeWritten(store, value);
        g_storeTells(store, g_game.base + kQuestionKey, nullptr);
        g_showQuestion(page + kMapQuestion, &on);
    }
    g_questionEnds(question);
    Log("Travel: asked about %.0f %.0f %.0f on the map, %d of %u buttons", g_picked.x, g_picked.y, g_picked.z, ours, count);
}

uint64_t MapStep(Object* page, int event) {
    if (event != 0 || !g_mapPickWorks) return g_mapStep(page, event);
    g_mapSeen = GetTickCount64();
    auto pick = [&] {
        if (const int how = std::exchange(g_answer, 0)) {
            TravelToMapPlace(g_picked, how == 2);
            if (Object* pause = At<Object*>(g_game.base, kPauseService)) g_leaveMap(pause, 0);
            return;
        }
        if (!PicksOnMap() || !At<uint8_t>(page, kMapPressed) || At<Object*>(page, kMapHovered)) return;
        for (int busy : kMapBusy) if (ReadFlag(page, busy)) return;
        page[kMapPressed] = 0;
        g_mapCursor(page, &g_picked);
        Ask(page);
    };
    if (!Guarded(pick) && InterlockedExchange(&g_mapPickWorks, 0)) Log("Travel: the map is not built as expected, so places on it can't be picked");
    return g_mapStep(page, event);
}

}  // namespace

void InstallMapPick() {
    static bool tried;
    if (tried) return;
    tried = true;
    const bool ok = Resolve(kMapCursor, g_mapCursor) && Resolve(kMapButtons, g_mapButtons) && Resolve(kQuestionStarts, g_questionStarts) &&
                    Resolve(kQuestionEnds, g_questionEnds) && Resolve(kGameText, g_gameText) && Resolve(kStoreLocks, g_storeLocks) &&
                    Resolve(kStoreReads, g_storeReads) && Resolve(kStoreFrees, g_storeFrees) && Resolve(kStoreFinds, g_storeFinds) &&
                    Resolve(kStoreWrites, g_storeWrites) && Resolve(kStoreWritten, g_storeWritten) && Resolve(kStoreTells, g_storeTells) &&
                    Resolve(kSetQuestion, g_setQuestion) && Resolve(kShowQuestion, g_showQuestion) && Resolve(kLeaveMap, g_leaveMap) &&
                    Begins(kMapByLand) && Begins(kMapByAir);
    if (ok && Is(kMapStep, 0) && Swap(kMapStep, 0, &MapStep, g_mapStep)) return Log("Travel: any place on the map can be picked");
    InterlockedExchange(&g_mapPickWorks, 0);
    Log("Travel: the map's page was not found, so places on it can't be picked");
}

bool MapIsOpen() { return GetTickCount64() - g_mapSeen < 300; }

}  // namespace entities

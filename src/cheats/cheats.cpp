#include "cheats.h"
#include "aim.h"
#include "aura.h"
#include "dummy.h"
#include "blur.h"
#include "classics.h"
#include "clock.h"
#include "damage.h"
#include "flight.h"
#include "gravity.h"
#include "hud.h"
#include "map.h"
#include "moves.h"
#include "noclip.h"
#include "projectiles.h"
#include "spin.h"
#include "spawner.h"
#include "travel.h"
#include "vehicle.h"
#include "view.h"
#include "weapons.h"
#include "weather.h"
#include "wingsuit.h"
#include "game/entities.h"
#include "game/log.h"

#include <cstdio>
#include <cstring>
#include <string>

namespace cheats {

Settings settings;
static std::wstring g_file;
static bool g_suspended;

static const struct { const char* key; bool Settings::*value; } kKeys[] = {
    {"god", &Settings::god}, {"ammo", &Settings::ammo}, {"nospread", &Settings::noSpread}, {"norecoil", &Settings::noRecoil},
    {"nooverheat", &Settings::noHeat}, {"throwables", &Settings::throwables}, {"rapidfire", &Settings::rapid}, {"nobob", &Settings::noBob}, {"nosway", &Settings::noSway}, {"stillhands", &Settings::stillHands},
    {"stamina", &Settings::stamina}, {"oxygen", &Settings::oxygen}, {"buffs", &Settings::buffs}, {"stealth", &Settings::stealth}, {"jam", &Settings::jam}, {"fishingline", &Settings::line},
    {"money", &Settings::money}, {"perks", &Settings::perks}, {"components", &Settings::components}, {"homeopathics", &Settings::potions}, {"crafting", &Settings::crafting}, {"shop", &Settings::shop},
    {"speed", &Settings::fast}, {"jump", &Settings::jump}, {"noragdoll", &Settings::noRagdoll}, {"bunnyhop", &Settings::hop}, {"sprintfire", &Settings::sprintFire}, {"hitscan", &Settings::hitscan}, {"onehit", &Settings::oneHit}, {"slowmotion", &Settings::slow},
    {"fov", &Settings::fov}, {"viewmodel", &Settings::hands}, {"viewmodel.closer", &Settings::closer}, {"third", &Settings::third},
    {"aim.magic", &Settings::aimMagic}, {"aim.visible", &Settings::aimVisible}, {"aim.enemies", &Settings::aimEnemies}, {"aim.friendlies", &Settings::aimFriendlies}, {"aim.animals", &Settings::aimAnimals}, {"aim.shoot", &Settings::aimShoot}, {"aim.wall", &Settings::aimWall},
    {"flight", &Settings::flight}, {"flight.bullets", &Settings::flightBullets}, {"flight.arrows", &Settings::flightArrows}, {"flight.throws", &Settings::flightThrows}, {"flight.through", &Settings::flightThrough},
    {"pitch.middle", &Settings::pitchMiddle}, {"watermark", &Settings::watermark}, {"faster", &Settings::faster}, {"menu.bright", &Settings::bright}, {"hidehud", &Settings::hideHud}, {"noblur", &Settings::noBlur},
    {"aura", &Settings::aura}, {"vehicle", &Settings::toughVehicle}, {"noclip", &Settings::noclip}, {"gravity", &Settings::gravity}, {"wingsuit", &Settings::wings}, {"wingsuit.climb", &Settings::wingsClimb},
    {"fasttravel", &Settings::fastTravel}, {"map", &Settings::map}, {"noeffects", &Settings::noEffects}};
static const struct { const char* key; float Settings::*value; } kNumbers[] = {
    {"rapidfire.speed", &Settings::rapidSpeed}, {"speed.times", &Settings::fastSpeed}, {"jump.times", &Settings::jumpTimes}, {"slowmotion.times", &Settings::slowSpeed},
    {"fov.degrees", &Settings::degrees}, {"viewmodel.degrees", &Settings::handsDegrees},
    {"viewmodel.right", &Settings::right}, {"viewmodel.forward", &Settings::forward}, {"viewmodel.up", &Settings::up},
    {"third.back", &Settings::thirdBack}, {"third.right", &Settings::thirdRight}, {"third.up", &Settings::thirdUp}, {"third.key", &Settings::thirdKey}, {"menu.key", &Settings::menuKey}, {"menu.theme", &Settings::theme}, {"menu.light", &Settings::light}, {"crosshair.key", &Settings::crosshairKey}, {"hidehud.key", &Settings::hudKey},
    {"aim.mode", &Settings::aimMode}, {"aim.part", &Settings::aimPart}, {"aim.degrees", &Settings::aimDegrees}, {"aim.distance", &Settings::aimDistance},
    {"aim.smooth", &Settings::aimSmooth}, {"aim.key", &Settings::aimKey}, {"aim.wall.left", &Settings::aimLeft},
    {"flight.speed", &Settings::flightSpeed}, {"flight.gravity", &Settings::flightGravity}, {"flight.falls", &Settings::flightFalls}, {"flight.straight", &Settings::flightStraight},
    {"flight.range", &Settings::flightRange}, {"flight.path", &Settings::flightPath}, {"flight.size", &Settings::flightSize}, {"flight.length", &Settings::flightLength},
    {"flight.radius", &Settings::flightRadius}, {"flight.back", &Settings::flightBack}, {"flight.bounces", &Settings::flightBounces}, {"flight.others", &Settings::flightOthers},
    {"yaw.mode", &Settings::yawMode}, {"yaw.angle", &Settings::yawAngle}, {"yaw.speed", &Settings::yawSpeed}, {"yaw.width", &Settings::yawWidth},
    {"pitch.mode", &Settings::pitchMode}, {"pitch.angle", &Settings::pitchAngle}, {"pitch.speed", &Settings::pitchSpeed}, {"pitch.width", &Settings::pitchWidth},
    {"look.mode", &Settings::lookMode}, {"look.angle", &Settings::lookAngle}, {"look.speed", &Settings::lookSpeed}, {"look.width", &Settings::lookWidth},
    {"clock", &Settings::clock}, {"clock.hour", &Settings::clockHour}, {"clock.speed", &Settings::clockSpeed}, {"aura.range", &Settings::auraRange}, {"dummy.distance", &Settings::dummyAway},
    {"noclip.speed", &Settings::noclipSpeed}, {"noclip.key", &Settings::noclipKey}, {"marker.key", &Settings::markerKey}, {"look.key", &Settings::lookKey},
    {"spawn.far", &Settings::spawnFar}, {"spawn.height", &Settings::spawnHeight}, {"spawn.turn", &Settings::spawnTurn}, {"spawn.key", &Settings::spawnKey},
    {"gravity.own", &Settings::gravityOwn}, {"gravity.people", &Settings::gravityPeople}, {"gravity.things", &Settings::gravityThings},
    {"wingsuit.cruise", &Settings::wingsCruise}, {"wingsuit.most", &Settings::wingsMost}, {"wingsuit.sink", &Settings::wingsSink}, {"wingsuit.dive", &Settings::wingsDive},
    {"wingsuit.steep", &Settings::wingsSteep}, {"wingsuit.turn", &Settings::wingsTurn}, {"weather", &Settings::weather}, {"weather.storm", &Settings::storm}};

void Load(HMODULE self) {
    wchar_t path[MAX_PATH];
    DWORD n = GetModuleFileNameW(self, path, MAX_PATH);
    if (!n || n >= MAX_PATH) return;
    g_file = path;
    g_file.resize(g_file.find_last_of(L'\\') + 1);
    g_file += L"cheats.ini";
    if (FILE* f = _wfopen(g_file.c_str(), L"r")) {
        char line[64], key[32];
        float value;
        while (fgets(line, sizeof(line), f)) {
            unsigned long long kind;
            if (sscanf(line, "dummy.kind %llu", &kind) == 1) { entities::SetDummyKind(kind); continue; }
            if (sscanf(line, "%31s %f", key, &value) == 2) {
                for (auto& k : kKeys)
                    if (!strcmp(key, k.key)) settings.*k.value = value != 0;
                for (auto& k : kNumbers)
                    if (!strcmp(key, k.key) && value > -1000 && value < 1000) settings.*k.value = value;
            }
        }
        fclose(f);
    }
    Apply();
}

void Save() {
    if (g_file.empty()) return;
    FILE* f = _wfopen(g_file.c_str(), L"w");
    if (!f) { Log("Could not write cheats.ini"); return; }
    for (auto& k : kKeys) fprintf(f, "%s %d\n", k.key, settings.*k.value);
    for (auto& k : kNumbers) fprintf(f, "%s %.5f\n", k.key, settings.*k.value);
    if (entities::DummyKind()) fprintf(f, "dummy.kind %llu\n", static_cast<unsigned long long>(entities::DummyKind()));
    fclose(f);
}

void Apply() {
    entities::Cheats c;
    if (!g_suspended) c = {settings.god, settings.ammo, settings.noSpread, settings.noRecoil, settings.noHeat, settings.throwables, settings.noBob, settings.noSway, settings.stillHands, settings.rapid ? settings.rapidSpeed : 1};
    entities::SetCheats(c);
    const Settings& s = settings;
    entities::Classics classics;
    if (!g_suspended) classics = {s.stamina, s.oxygen, s.buffs, s.stealth, s.jam, s.line, s.money, s.perks, s.components, s.potions, s.crafting, s.shop,
                                  s.fast ? s.fastSpeed : 1, s.slow ? s.slowSpeed : 1, s.jump ? s.jumpTimes : 1};
    entities::SetClassics(classics);
    entities::SetMoves(!g_suspended && s.hop, !g_suspended && s.sprintFire, !g_suspended && s.noRagdoll);
    entities::SetOneHit(!g_suspended && s.oneHit);
    auto between = [](float v, float low, float high) { return v < low ? low : v > high ? high : v; };
    entities::SetClock(g_suspended ? 0 : int(between(s.clock, 0, 3)), between(s.clockHour, 0, 24), between(s.clockSpeed, 0, 1000));
    entities::SetAura(!g_suspended && s.aura, between(s.auraRange, 1, 500));
    entities::SetNoclip(!g_suspended && s.noclip, between(s.noclipSpeed, 1, 500));
    entities::SetPlace({between(s.spawnFar, 2, 300), between(s.spawnHeight, -5, 100), between(s.spawnTurn, -180, 180)});
    const bool pulls = !g_suspended && s.gravity;
    entities::SetGravity(pulls ? between(s.gravityOwn, 0.02f, 5) : 1, pulls ? between(s.gravityPeople, -1, 5) : 1, pulls ? between(s.gravityThings, -1, 5) : 1);
    entities::Wings w;
    w.on = !g_suspended && s.wings;
    w.cruise = between(s.wingsCruise, 0, 200);
    w.most = between(s.wingsMost, 5, 200);
    w.sink = between(s.wingsSink, 0, 20);
    w.dive = between(s.wingsDive, 0, 10);
    w.steep = between(s.wingsSteep, 5, 85);
    w.turn = between(s.wingsTurn, 0.1f, 5);
    w.climbs = s.wingsClimb;
    entities::SetWings(w);
    entities::AllowFastTravel(!g_suspended && s.fastTravel);
    entities::SetMapRevealed(s.map);  // stays, so that the map is not saved again and again
    entities::SetWeather(g_suspended ? 0 : int(between(s.weather, 0, 2)), between(s.storm, 0, 100) / 100);
    entities::SetEffectsOff(!g_suspended && s.noEffects);
    entities::SetToughVehicle(!g_suspended && s.toughVehicle);
    entities::SetBlurOff(!g_suspended && s.noBlur);
    entities::SetHudHidden(!g_suspended && s.hideHud);
    entities::SetHitscan(!g_suspended && s.hitscan);
    entities::View v;
    auto fov = [](float degrees) { return degrees < 20 ? 20 : degrees > 170 ? 170 : degrees; };
    if (!g_suspended) v = {s.fov && s.degrees > 0, fov(s.degrees), s.hands && s.handsDegrees > 0, fov(s.handsDegrees), {s.right / 100, s.forward / 100, s.up / 100},
                             s.third, s.thirdBack, s.thirdRight, s.thirdUp, s.closer && (s.fov || s.hands)};
    entities::SetView(v);
    entities::Aim a;
    auto in = [](float v, float low, float high) { return v < low ? low : v > high ? high : v; };
    a.mode = g_suspended ? 0 : int(in(s.aimMode, 0, 2));
    a.magic = !g_suspended && s.aimMagic;
    a.part = int(in(s.aimPart, 0, 3));
    a.visible = s.aimVisible;
    a.enemies = s.aimEnemies;
    a.friendlies = s.aimFriendlies;
    a.animals = s.aimAnimals;
    a.shoot = !g_suspended && s.aimShoot;
    a.wall = !g_suspended && s.aimWall;
    a.left = in(s.aimLeft, 1, 100) / 100;
    a.degrees = in(s.aimDegrees, 1, 90);
    a.distance = in(s.aimDistance, 10, 500);
    a.smooth = in(s.aimSmooth, 0, 2);
    entities::SetAim(a);
    entities::Ballistics b;
    if (!g_suspended && s.flight) {
        b.bullets = s.flightBullets;
        b.arrows = s.flightArrows;
        b.throws = s.flightThrows;
        b.speed = in(s.flightSpeed, 0.05f, 10);
        b.gravity = in(s.flightGravity, -3, 10);
        b.range = in(s.flightRange, 0.05f, 10);
        b.falls = int(in(s.flightFalls, 0, entities::kFallStarts - 1));
        b.straight = in(s.flightStraight, 0, 500);
        b.path = int(in(s.flightPath, 0, entities::kFlightPaths - 1));
        b.size = in(s.flightSize, 0, 10);
        b.length = in(s.flightLength, 2, 100);
        b.radius = in(s.flightRadius, 1, 100);
        b.back = in(s.flightBack, 2, 300);
        b.bounces = int(in(s.flightBounces, 0, 20) + 0.5f);
        b.through = s.flightThrough;
        b.others = in(s.flightOthers, 0.05f, 3);
    }
    entities::SetBallistics(b);
    entities::Spin spin;
    // Backwards is only for yaw.
    auto mode = [](float v, bool backwards) { int m = int(v); return m < 0 || m > entities::kSpinStatic || (m == entities::kSpinBackwards && !backwards) ? 0 : m; };
    if (!g_suspended) {
        spin.yaw = {mode(s.yawMode, true), in(s.yawAngle, -180, 180), in(s.yawSpeed, -5, 5), in(s.yawWidth, 0, 180)};
        spin.pitch = {mode(s.lookMode, false), in(s.lookAngle, -89, 89), in(s.lookSpeed, 0, 5), in(s.lookWidth, 0, 178)};
        spin.tilt = {mode(s.pitchMode, false), in(s.pitchAngle, -180, 180), in(s.pitchSpeed, -5, 5), in(s.pitchWidth, 0, 180)};
        spin.middle = s.pitchMiddle;
    }
    entities::SetSpin(spin);
}

// Not the mouse buttons that work the menu, End, Escape, and what belongs to the shortcuts of Windows. AltGr also presses the left Ctrl.
bool CanBeHotkey(int vk) {
    switch (vk) {
    case VK_LBUTTON: case VK_RBUTTON: case VK_CANCEL: case VK_ESCAPE: case VK_END: case VK_LWIN: case VK_RWIN: case VK_SNAPSHOT:
    case VK_SHIFT: case VK_CONTROL: case VK_MENU: case VK_LCONTROL: case VK_LMENU: case VK_RMENU:
        return false;
    }
    return vk > 0 && vk < 255;
}
int MenuKey() { return CanBeHotkey(int(settings.menuKey)) ? int(settings.menuKey) : VK_INSERT; }

bool ShowsWatermark() { return settings.watermark && !g_suspended; }

void ToggleThird() {
    if (g_suspended) return;
    settings.third = !settings.third;
    Apply();
    Save();
}

void ToggleNoclip() {
    if (g_suspended) return;
    settings.noclip = !settings.noclip;
    Apply();
    Save();
}

void ToggleHud() {
    if (g_suspended) return;
    settings.hideHud = !settings.hideHud;
    Apply();
    Save();
}

void SetSuspended(bool suspended) {
    g_suspended = suspended;
    Apply();
}

}  // namespace cheats

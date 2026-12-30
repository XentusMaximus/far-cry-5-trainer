#include "configs.h"
#include "crosshair.h"
#include "hitmarker.h"
#include "tracermark.h"
#include "hitsound.h"
#include "input.h"
#include "menu.h"
#include "account.h"
#include "game/perf.h"
#include "game/avatar.h"
#include "game/capture.h"
#include "cheats/aim.h"
#include "cheats/aura.h"
#include "cheats/dummy.h"
#include "cheats/blur.h"
#include "cheats/body.h"
#include "cheats/camo.h"
#include "cheats/burning.h"
#include "cheats/clock.h"
#include "cheats/vehicle.h"
#include "cheats/cheats.h"
#include "cheats/classics.h"
#include "cheats/damage.h"
#include "cheats/flight.h"
#include "cheats/gravity.h"
#include "cheats/map.h"
#include "cheats/moves.h"
#include "cheats/noclip.h"
#include "cheats/spawner.h"
#include "cheats/travel.h"
#include "game/objects.h"
#include "cheats/weather.h"
#include "cheats/wingsuit.h"
#include "cheats/projectiles.h"
#include "cheats/spin.h"
#include "cheats/throws.h"
#include "cheats/tracers.h"
#include "cheats/hud.h"
#include "cheats/hudcolors.h"
#include "cheats/reticle.h"
#include "cheats/view.h"
#include "cheats/weapons.h"
#include "game/entities.h"
#include "game/fade.h"
#include "imgui.h"
#include "game/shaders.h"
#include "game/textures.h"
#include "game/sky.h"
#include "cheats/visuals.h"
#include "preview.h"
#include "custom.h"
#include "search.h"
#include "widgets.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

// A text box. Returns true on every change, so that closing the menu while typing loses nothing.
static bool NameBox(const char* id, const char* hint, const std::string& saved, std::string& out) {
    char text[64];
    snprintf(text, sizeof(text), "%s", saved.c_str());
    ImGui::SetNextItemWidth(-1);
    if (!ImGui::InputTextWithHint(id, hint, text, sizeof(text))) return false;
    out = text;
    return true;
}

// One shader of a pick. Returns true when a group changed.
static bool HitRow(const capture::Hit& h) {
    using namespace shaders;
    bool changed = false;
    std::string label = Label(h.hash), game = GameNameOf(h.hash), typed;
    ImGui::PushID(int(h.hash));
    if (!h.compute) {
        bool pink = Pink() == h.hash;
        ImGui::BeginDisabled(!Usable(h.hash));
        if (ui::Button(pink ? "Stop##try" : "Try##try", pink) && ((pink = !pink), true)) SetPink(pink ? h.hash : 0);
        for (int i = kLights; i < kGroups; i++) {
            ImGui::SameLine(0, ui::Px(5));
            bool in = GroupOf(h.hash) == i;
            if (ui::Button(groups[i].name, in)) {
                Assign(h.hash, in ? -1 : i);
                if (!in) groups[i].enabled = true;
                SetPink(0);
                changed = true;
            }
        }
        ImGui::EndDisabled();
    }
    ui::Hint("%s, %s, %dx", game.empty() ? "no name in the game" : game.c_str(),
                        h.compute ? "compute" : h.blended ? "see-through" : "solid", h.draws);
    if (NameBox("##label", "Your name for it, such as fire or smoke", label, typed)) SetLabel(h.hash, typed.c_str());
    ImGui::PopID();
    ImGui::Spacing();
    return changed;
}

// Lists the shaders that drew the clicked pixel. Returns true when a group changed.
static bool Picker() {
    using namespace shaders;
    static bool waiting = false;
    static std::string note;
    bool changed = false;

    if (waiting) {
        ImGui::TextWrapped("Click the thing you want to recolor, outside this window. The game stops for a moment.");
        if (ui::Button("Cancel")) waiting = false;
        else if (ImGui::IsMouseClicked(0) && !ImGui::GetIO().WantCaptureMouse) {
            ImVec2 p = ImGui::GetIO().MousePos, size = ImGui::GetIO().DisplaySize;
            capture::Start(p.x / size.x, p.y / size.y);
            note.clear();
            waiting = false;
        }
        return false;
    }
    if (capture::Busy()) {
        ImGui::TextUnformatted("Checking every draw at that point...");
        return false;
    }
    if (ui::Button("Pick something with the mouse", true, -1)) {
        SetPink(0);
        waiting = true;
    }
    if (!capture::Done()) return false;

    if (capture::Saved() > 0) {
        ImGui::AlignTextToFramePadding();
        ImGui::Text("Pick %d", capture::Saved());
        ImGui::SameLine();
        std::string typed;
        if (NameBox("##note", "What did you click? For example: campfire at night", note, typed)) {
            note = typed;
            capture::SetNote(note.c_str());
        }
    }
    ui::Hint("%s", "These drew the point you clicked. Press Try to paint one pink, then add the right one to a group. "
                       "Names are saved in labels.txt beside the DLL.");
    ImGui::Spacing();
    static const char* const kTitles[] = {"Things in the world", "Whole screen (changes everything)", "Compute (can only be named)"};
    int listed = 0;
    for (int kind = 0; kind < 3; kind++) {
        int count = 0;
        for (const capture::Hit& h : capture::Hits()) count += (h.compute ? 2 : h.wholeScreen ? 1 : 0) == kind;
        listed += count;
        if (!count || !ImGui::CollapsingHeader(kTitles[kind], kind ? 0 : ImGuiTreeNodeFlags_DefaultOpen)) continue;
        for (const capture::Hit& h : capture::Hits())
            if ((h.compute ? 2 : h.wholeScreen ? 1 : 0) == kind) changed |= HitRow(h);
    }
    if (!listed) ImGui::TextUnformatted("No shader changed that point.");
    return changed;
}

// Saves once the person lets go of a slider or closes a color.
template <typename Save>
static void SaveWhenDone(bool& dirty, Save save) {
    if (!dirty || ImGui::IsAnyItemActive()) return;
    save();
    dirty = false;
}

// ---------------------------------------------------------------- pages

static bool g_lightingDirty, g_visualsDirty, g_cheatsDirty;
static bool g_customDirty;
static bool g_crosshairDirty, g_hitmarkerDirty, g_tracermarkDirty, g_hitsoundDirty, g_skyDirty, g_modelDirty;

static bool ShadersMissing() {
    shaders::Stats stats = shaders::LastFrame();
    if (stats.seen) return false;
    ui::BeginCard("NOT READY");
    if (stats.unknown)
        ImGui::TextWrapped("The game was already running when IceWare loaded, so its shaders can't be recolored. "
                           "Close the game completely, start the loader, then start the game again.");
    else
        ImGui::TextWrapped("The game has not drawn anything yet that IceWare can see.");
    ui::Hint("%d shaders created, %d calls with unknown shaders", stats.created, stats.unknown);
    ui::EndCard();
    return true;
}

static void GroupCard(int i, const char* title) {
    shaders::Group& g = shaders::groups[i];
    ui::BeginCard(title);
    g_lightingDirty |= ui::Switch("Recolor", &g.enabled);
    if (g.enabled) {
        g_lightingDirty |= ui::Color("Color", g.color);
        g_lightingDirty |= ui::Slider("Strength", &g.strength, 0, 1, "%.2f");
        g_lightingDirty |= ui::Slider("Brightness", &g.brightness, 0, 10, "%.2f", true);
    }
    if (i == shaders::kSunItself) {
        ui::Hint("%s", g.count ? "The sun you see and its glow. Flares of other lamps change too."
                               : "The game has not loaded the sun yet.");
    } else if (i == kMoon) {
        ui::Hint("%s", g.count ? "The moon you see, not the light it gives." : "The game has not loaded the moon yet.");
    } else if (i == shaders::kLeaves || i == shaders::kGrass) {
        ui::Hint("%s", !g.count ? "The game has not loaded any yet."
                       : i == shaders::kLeaves ? "Trees and bushes, near and far. Far away, the trunks change too."
                                               : "Grass and small plants on the ground.");
    } else if (i >= kLights) {
        ui::Hint(g.count ? g.count == 1 ? "%d shader" : "%d shaders" : "Nothing here yet. Add it on the Picker page.", g.count);
        if (g.enabled && g.count && ui::Button("Forget these shaders")) {
            shaders::ClearGroup(i);
            g_lightingDirty = true;
        }
    }
    ui::EndCard();
}

static void LightPage() {
    if (ShadersMissing()) return;
    ui::BeginCards();
    GroupCard(shaders::kSunItself, "SUN");
    GroupCard(kSun, "SUNLIGHT");
    GroupCard(kAmbient, "LIGHT FROM THE SKY");
    ui::NextColumn();
    GroupCard(kMoon, "MOON");
    GroupCard(kSky, "SKY");
    GroupCard(kLamps, "LAMPS AND FIRELIGHT");
    ui::EndCards();
}

static void TimePage() {
    cheats::Settings& s = cheats::settings;
    static const char* const kModes[] = {"The game's", "Stopped", "Other speed", "Real time"};
    bool changed = false;
    int mode = std::min(std::max(int(s.clock), 0), 3);
    const float hour = entities::GameHour();
    ui::BeginCards();
    ui::BeginCard("CLOCK");
    if (ui::Choice("Time", &mode, kModes, IM_ARRAYSIZE(kModes))) {
        if (mode == entities::kClockHold && hour >= 0) s.clockHour = hour;  // stops where it is
        s.clock = float(mode);
        changed = true;
    }
    if (mode != entities::kClockReal && (mode == entities::kClockHold || hour >= 0)) {
        // While the clock runs, the sliders run along.
        const bool stopped = mode == entities::kClockHold;
        const int now = std::min(std::max(int((stopped ? s.clockHour : hour) * 3600 + (stopped ? 0.5f : 0)), 0), 24 * 3600 - 1);
        float parts[3] = {float(now / 3600), float(now / 60 % 60), float(now % 60)};
        bool set = ui::Slider("Hour", &parts[0], 0, 23, "%02.0f");
        set |= ui::Slider("Minute", &parts[1], 0, 59, "%02.0f");
        set |= ui::Slider("Second", &parts[2], 0, 59, "%02.0f");
        if (set) {
            const float wanted = std::round(parts[0]) + std::round(parts[1]) / 60 + std::round(parts[2]) / 3600;
            if (stopped) s.clockHour = wanted, changed = true;
            else entities::JumpClock(wanted + 0.1f / 3600);  // a bit into the second, so that it does not show the one before
        }
        ui::Hint(stopped ? "The clock stays at this time." : "Set any time, and the clock runs on from there.");
    }
    if (mode == entities::kClockFast) changed |= ui::Slider("Speed##clock", &s.clockSpeed, 0.1f, 200, "%.1fx", true);
    if (mode == entities::kClockReal) ui::Hint("The game has the same time as this PC.");
    ui::EndCard();
    ui::BeginCard("WEATHER");
    static const char* const kWeather[] = {"The game's", "Clear", "Storm"};
    int weather = std::min(std::max(int(s.weather), 0), 2);
    if (ui::Choice("Weather", &weather, kWeather, IM_ARRAYSIZE(kWeather))) s.weather = float(weather), changed = true;
    if (weather == entities::kStormyWeather) changed |= ui::Slider("Strength##storm", &s.storm, 5, 100, "%.0f%%");
    ui::Hint(entities::WeatherWorks() ? "The change takes a few seconds." : "The game's weather is not built as expected, so this does nothing.");
    ui::EndCard();
    ui::NextColumn();
    ui::BeginCard("NOW");
    const entities::State state = entities::Status();
    if (state == entities::State::kWrongVersion) ImGui::TextWrapped("This version of the game is different from the one IceWare knows, so this does nothing.");
    else if (state == entities::State::kStopped || !entities::ClockWorks()) ImGui::TextWrapped("The game's clock is not as expected, so this is off until the next start. Details are in FarCry5Trainer.log.");
    else if (hour < 0) ui::Hint("%s", mode ? "Waiting for the game." : "Not known yet.");
    else ui::Hint("It is %02d:%02d:%02d in the game.", int(hour) % 24, int(hour * 60) % 60, int(hour * 3600) % 60);
    ui::EndCard();
    ui::EndCards();
    if (changed) {
        cheats::Apply();
        g_cheatsDirty = true;
    }
}

static void BurningCard() {
    entities::Burning& b = visuals::settings.burning;
    ui::BeginCard("BURNING THINGS");
    g_visualsDirty |= ui::Switch("Change the glow", &b.on);
    if (b.on) {
        g_visualsDirty |= ui::Slider("Glow", &b.steps, -10, 10, "%+.1f");
        g_visualsDirty |= ui::Slider("Width of the glow", &b.width, 1, 10, "%.1fx");
        g_visualsDirty |= ui::Switch("Recolor##burning", &b.recolor);
        if (b.recolor) g_visualsDirty |= ui::Color("Color##burning", b.color);
    }
    if (!entities::BurningWorks()) ui::Hint("The game's settings for fire were not found, so this is off until the next start.");
    else ui::Hint(b.on ? "This is the line where trees, grass and houses burn away. The flames have their own card." : "Trees, grass and houses that are on fire. The flames have their own card.");
    ui::EndCard();
}

static void ThingsPage() {
    if (ShadersMissing()) return;
    ui::BeginCards();
    GroupCard(shaders::kLeaves, "LEAVES");
    GroupCard(shaders::kClouds, "CLOUDS");
    GroupCard(shaders::kSmoke, "SMOKE");
    ui::NextColumn();
    GroupCard(shaders::kGrass, "GRASS");
    GroupCard(shaders::kFire, "FIRE");
    BurningCard();
    GroupCard(shaders::kOther, "OTHER");
    ui::EndCards();
}

static void PickerPage() {
    if (ShadersMissing()) return;
    ui::BeginCard("FIND A SHADER");
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(ui::Px(8), ui::Px(6)));
    g_lightingDirty |= Picker();
    ImGui::PopStyleVar();
    shaders::Stats stats = shaders::LastFrame();
    ui::Hint("%d shaders in this frame, %d can be recolored", stats.seen, stats.usable);
    ui::EndCard();
}

static void StatusCard() {
    visuals::Settings& s = visuals::settings;
    if (!s.Any()) return;
    ui::BeginCard("STATUS");
    visuals::Stats stats = visuals::LastFrame();
    switch (entities::Status()) {
    case entities::State::kWrongVersion:
        ImGui::TextWrapped("This version of the game is different from the one IceWare knows, so it can't find the people in it.");
        break;
    case entities::State::kStopped:
        ImGui::TextWrapped("Reading the people in the game failed, so this is off until the next start. Details are in FarCry5Trainer.log.");
        break;
    case entities::State::kRunning:
        ui::Hint("Nearby: %d people, %d animals, %d vehicles", stats.people, stats.animals, stats.vehicles);
        ui::Hint("%d shown", stats.shown);
        if (s.Models()) ui::Hint("%d model parts drawn again", stats.parts);
        if (!stats.camera) ui::Hint("Waiting for the game to draw the world.");
        break;
    default:
        ui::Hint("Starting...");
    }
    ui::EndCard();
}

static int g_group = visuals::kHostiles;  // whose switches and colors the pages show

// Whose switches these are. The dot is on the groups for which something of the page is on.
template <typename IsOn, typename Copy>
static void GroupTabs(IsOn isOn, Copy copy) {
    static const char* const kNames[] = {"Hostiles", "Friendlies", "Neutral", "Animals", "Vehicles"};
    visuals::Style* groups = visuals::settings.groups;
    bool marked[visuals::kGroups];
    for (int g = 0; g < visuals::kGroups; g++) marked[g] = isOn(groups[g]);
    ui::Tabs(kNames, marked, visuals::kGroups, &g_group);
    if (ui::Button("Use these switches for all groups")) {
        for (int g = 0; g < visuals::kGroups; g++) copy(groups[g], groups[g_group]);
        g_visualsDirty = true;
    }
}

static void WidthRow();
static void AllGroupsCard(bool chams) {
    visuals::Settings& s = visuals::settings;
    ui::BeginCard("ALL GROUPS");
    if (chams) {
        g_visualsDirty |= ui::Slider("Strength", &s.strength, 0.1f, 1, "%.2f");
        WidthRow();
    }
    g_visualsDirty |= ui::Slider("Distance", &s.distance, 20, 1000, "%.0f m", true);
    ui::EndCard();
}

// The window with the preview is drawn after the menu, for the page that has asked for it.
static int g_previewGroup = -1;
static bool g_previewWalls, g_previewModel;
static void ShowPreview(int group, bool walls = true) {
    g_previewGroup = group;
    g_previewWalls = walls;
}

static const char* const kModes[] = {"Textured", "Flat", "Metallic", "Prisma", "Wireframe", "Dark matter", "BO3 camo"};
// The camos are the last one and only there with Black Ops 3.
static int ModeCount() { return IM_ARRAYSIZE(kModes) - !camo::Available(); }
static bool HasOwnColors(const visuals::Style& g) { return g.mode >= visuals::kDarkMatter; }
// For the modes that have their own colors. Which of the camos, for the last one: those whose images were found.
static void OwnColorsRows(visuals::Style& g) {
    if (g.mode == visuals::kDarkMatter) return ui::Hint("Moving violet and blue smoke. It has its own colors.");
    static const char* const kNames[] = {"Mastery", "Pack-a-Punch", "Black Market", "Special", "Hidden"};
    static_assert(IM_ARRAYSIZE(kNames) == camo::kCategories);
    // By name in each category. What was picked last in one comes back with it.
    std::vector<int> camos[camo::kCategories];
    static int last[camo::kCategories] = {-1, -1, -1, -1, -1};
    for (int c = 0; c < camo::kCamos; c++) if (camo::Has(c)) camos[camo::CategoryOf(c)].push_back(c);
    const int now = camo::CategoryOf(g.camo);
    const char* names[camo::kCamos];
    int which[camo::kCategories], count = 0, at = 0;
    for (int k = 0; k < camo::kCategories; k++) {
        if (camos[k].empty() && k != now) continue;
        std::sort(camos[k].begin(), camos[k].end(), [](int a, int b) { return strcmp(camo::Name(a), camo::Name(b)) < 0; });
        if (k == now) at = count;
        which[count] = k;
        names[count++] = kNames[k];
    }
    if (ui::Choice("Category", &at, names, count) && which[at] != now) {
        last[now] = g.camo;
        const int to = which[at];
        g.camo = last[to] >= 0 ? last[to] : camos[to][0];
        g_visualsDirty = true;
    }
    const std::vector<int>& list = camos[camo::CategoryOf(g.camo)];
    count = at = 0;
    for (int c : list) {
        if (c == g.camo) at = count;
        names[count++] = camo::Name(c);
    }
    if (count && ui::Choice("Camo", &at, names, count)) {
        g.camo = list[at];
        g_visualsDirty = true;
    }
    g_visualsDirty |= ui::Slider("Brightness", &g.camoBright, 0.1f, 5, "%.1f", true);
    ui::Hint("From Black Ops 3, read from the game on this PC.");
}

// What only a wireframe has: something between its lines.
static void FillRows(visuals::Style& g) {
    if (g.mode != visuals::kWireframe) return;
    g_visualsDirty |= ui::Switch("Fill", &g.filled);
    if (g.filled) g_visualsDirty |= ui::Color("Fill color", g.fill);
}
static void OutlineCard(visuals::Style& g) {
    ui::BeginCard("OUTLINE");
    g_visualsDirty |= ui::Switch("Glowing outline", &g.outline);
    if (g.outline) {
        g_visualsDirty |= ui::Color("Color##outline", g.glow);
        g_visualsDirty |= ui::Slider("Thickness", &g.thickness, 1, 30, "%.0f");
        g_visualsDirty |= ui::Slider("Glow strength", &g.strength, 0.1f, 5, "%.1f", true);
    }
    ui::EndCard();
}
static void WidthRow() {
    for (const visuals::Style& g : visuals::settings.groups) {
        if (!g.Wires()) continue;
        g_visualsDirty |= ui::Slider("Wireframe lines", &visuals::settings.wireWidth, 1, 4, "%.1f");
        break;
    }
}

// The player's own arms, weapon and body.
static void LocalPage() {
    static const char* const kNames[] = {"Arms", "Weapon", "Body"};
    static const int kWhich[] = {visuals::kArms, visuals::kWeapon, visuals::kSelf};
    static int part = 0;
    visuals::Settings& s = visuals::settings;
    bool marked[3];
    for (int i = 0; i < 3; i++) marked[i] = s.groups[kWhich[i]].Model();
    ui::Tabs(kNames, marked, 3, &part);
    visuals::Style& g = s.groups[kWhich[part]];
    bool body = kWhich[part] == visuals::kSelf;
    ui::BeginCards();
    ui::BeginCard("CHAMS");
    g_visualsDirty |= ui::Switch("Enabled", &g.chams);
    g_visualsDirty |= ui::Choice("Mode", &g.mode, kModes, ModeCount());
    if (body) g_visualsDirty |= ui::Switch("Show through walls", &g.throughWalls);
    const bool own = HasOwnColors(g);
    if (own) OwnColorsRows(g);
    if (!own) g_visualsDirty |= ui::Color(body ? "In sight" : "Color", g.visible);
    if (body) {
        if (!own) g_visualsDirty |= ui::Color("Occluded", g.hidden);
        FillRows(g);
        ui::Hint("Your body is only seen in third person, which is on the View page.");
    } else {
        FillRows(g);
    }
    ui::EndCard();
    OutlineCard(g);
    ui::NextColumn();
    ui::BeginCard("ALL CHAMS");
    g_visualsDirty |= ui::Slider("Strength", &s.strength, 0.1f, 1, "%.2f");
    WidthRow();
    ui::EndCard();
    ShowPreview(kWhich[part], body);
    StatusCard();
    ui::EndCards();
}

static void ChamsPage() {
    GroupTabs([](const visuals::Style& g) { return g.Model(); }, [](visuals::Style& to, const visuals::Style& from) {
        to.chams = from.chams;
        to.mode = from.mode;
        to.camo = from.camo;
        to.camoBright = from.camoBright;
        to.filled = from.filled;
        to.outline = from.outline;
        to.thickness = from.thickness;
        to.strength = from.strength;
        to.throughWalls = from.throughWalls;
    });
    visuals::Style& g = visuals::settings.groups[g_group];
    ui::BeginCards();
    ui::BeginCard("CHAMS");
    g_visualsDirty |= ui::Switch("Enabled", &g.chams);
    g_visualsDirty |= ui::Choice("Mode", &g.mode, kModes, ModeCount());
    g_visualsDirty |= ui::Switch("Show through walls", &g.throughWalls);
    if (HasOwnColors(g)) {
        OwnColorsRows(g);
    } else {
        g_visualsDirty |= ui::Color("In sight", g.visible);
        g_visualsDirty |= ui::Color("Occluded", g.hidden);
    }
    FillRows(g);
    ui::EndCard();
    OutlineCard(g);
    ui::NextColumn();
    AllGroupsCard(true);
    ShowPreview(g_group);
    StatusCard();
    ui::EndCards();
}

// A button that waits for the next key. Escape or a click leaves the key as it is. Only one waits at a time.
enum Hotkey { kMenuKey, kThirdKey, kCrosshairKey, kHudKey, kNoclipKey, kMarkerKey, kLookKey, kSpawnKey, kHotkeys };
static bool KeyRow(cheats::Settings& s, Hotkey which, const char* label = "Hotkey") {
    static float cheats::Settings::* const kKeys[kHotkeys] = {&cheats::Settings::menuKey, &cheats::Settings::thirdKey, &cheats::Settings::crosshairKey, &cheats::Settings::hudKey,
                                                              &cheats::Settings::noclipKey, &cheats::Settings::markerKey, &cheats::Settings::lookKey, &cheats::Settings::spawnKey};
    static const char* const kUsers[kHotkeys] = {"for the menu", "for third person", "for the crosshair", "for the HUD", "for NoClip", "for going to the marker", "for going where you look", "for spawning"};
    static Hotkey waiting;  // which of the buttons waits
    static char problems[kHotkeys][96];
    auto key = [&](int i) { return i == kMenuKey ? cheats::MenuKey() : int(s.*kKeys[i]); };
    char* problem = problems[which];
    char name[32] = "None";
    if (key(which) > 0) input::KeyName(key(which), name, sizeof(name));
    if (ui::KeyButton(label, name, input::WaitsForKey() && waiting == which)) {
        for (char* p : problems) p[0] = 0;
        waiting = which;
        input::WaitForKey(true);
    }
    const bool waits = input::WaitsForKey() && waiting == which;
    bool changed = false;
    if (int vk = waits ? input::TakeKey() : 0) {
        input::WaitForKey(false);
        input::KeyName(vk, name, sizeof(name));
        const char* user = vk == input::kOffKey ? "for switching everything off" : vk == int(s.aimKey) ? "for the aimbot" : nullptr;
        for (int i = 0; i < kHotkeys; i++) if (i != which && vk == key(i)) user = kUsers[i];
        if (vk == VK_ESCAPE || vk == VK_LBUTTON || vk == VK_RBUTTON) {
        } else if (which != kMenuKey && vk == VK_BACK) {
            s.*kKeys[which] = 0;
            changed = true;
        } else if (user) {
            snprintf(problem, sizeof(problems[0]), "%s is already used %s.", name, user);
        } else if (!cheats::CanBeHotkey(vk)) {
            snprintf(problem, sizeof(problems[0]), "%s can't be used for this.", name);
        } else {
            s.*kKeys[which] = float(vk);
            changed = true;
        }
    }
    if (input::WaitsForKey() && waiting == which) ui::Hint(which == kMenuKey ? "Escape or a click cancels." : "Escape or a click cancels. Backspace removes the key.");
    else if (problem[0]) ui::Hint("%s", problem);
    else if (which == kMenuKey) ui::Hint("Shows and hides the menu. Pick a key that the game does not use.");
    return changed;
}

static void CrosshairPage() {
    crosshair::Settings& s = crosshair::settings;
    static const char* const kShapes[crosshair::kShapes] = {"Cross", "T-shape", "Ring", "Dot", "Your drawing"};
    static const char* const kGamesOwn[crosshair::kGamesOwn] = {"Automatic", "Show", "Hide"};
    bool changed = false;
    ui::BeginCards();
    ui::BeginCard("CROSSHAIR");
    changed |= ui::Switch("Enabled", &s.on);
    changed |= ui::Choice("Shape", &s.shape, kShapes, crosshair::kShapes);
    changed |= ui::Color("Color", s.color);
    changed |= ui::Slider("Opacity", &s.opacity, 0.1f, 1, "%.2f");
    changed |= ui::Switch("Hide while aiming", &s.hides);
    if (s.hides && !entities::SightsWork()) ui::Hint("Not possible with this version of the game.");
    if (KeyRow(cheats::settings, kCrosshairKey)) g_cheatsDirty = true;
    changed |= ui::Choice("Game's own", &s.gamesOwn, kGamesOwn, crosshair::kGamesOwn);
    ui::Hint(entities::ReticleWorks() ? "Automatic hides the game's own crosshair while yours is on." : "The game's own crosshair was not found, so it stays.");
    ui::EndCard();
    ui::BeginCard("SIZE");
    if (s.shape == crosshair::kDrawing) {
        changed |= ui::Slider("Size of a square", &s.square, 1, 4, "%.0f px");
    } else if (s.shape != crosshair::kDot) {
        if (s.shape != crosshair::kRing) changed |= ui::Slider("Length", &s.length, 1, 32, "%.0f px");
        changed |= ui::Slider("Gap", &s.gap, 0, 24, "%.0f px");
        changed |= ui::Slider("Thickness", &s.thickness, 1, 10, "%.0f px");
        changed |= ui::Switch("Dot in the middle", &s.dot);
    }
    if (s.shape == crosshair::kDot || (s.shape != crosshair::kDrawing && s.dot)) changed |= ui::Slider("Radius of the dot", &s.dotRadius, 1, 12, "%.0f px");
    changed |= ui::Slider("Black outline", &s.outline, 0, 4, "%.0f px");
    ui::EndCard();
    if (s.shape != crosshair::kRing && s.shape != crosshair::kDot) {
        ui::BeginCard("ROTATION");
        changed |= ui::Switch("Enabled##turns", &s.turns);
        if (s.turns) changed |= ui::Slider("Degrees per second", &s.speed, -360, 360, "%.0f");
        ui::EndCard();
    }
    ui::NextColumn();
    ui::BeginCard("PENETRATION");
    changed |= ui::Switch("Enabled##walls", &s.walls);
    if (s.walls) {
        changed |= ui::Color("Goes through", s.through);
        changed |= ui::Color("Stopped", s.stopped);
        changed |= ui::Switch("Show the damage", &s.damage);
    }
    ui::Hint(entities::WallsWork() ? "Counts every wall up to somebody behind them, or up to where the bullet is stopped, and shows the damage that is left." : "Not possible with this version of the game.");
    ui::EndCard();
    ui::BeginCard("PREVIEW");
    ImGui::Dummy(ImVec2(0, ui::Px(4)));
    crosshair::Preview();
    ui::EndCard();
    if (s.shape == crosshair::kDrawing) {
        ui::BeginCard("DRAW");
        ui::Hint("Left button: draw. Right button: erase.");
        changed |= crosshair::Canvas();
        ImGui::Dummy(ImVec2(0, ui::Px(4)));
        ImGui::BeginDisabled(!s.drawing.CanUndo());
        if (ui::Button("Undo / redo")) {
            s.drawing.Undo();
            changed = true;
        }
        ImGui::EndDisabled();
        ImGui::SameLine();
        if (ui::Button("Clear")) {
            s.drawing.Clear();
            changed = true;
        }
        ui::EndCard();
    }
    ui::BeginCard("POSITION");
    changed |= ui::Slider("Left / right", &s.right, -200, 200, "%.0f px");
    changed |= ui::Slider("Up / down", &s.down, -200, 200, "%.0f px");
    if (ui::Button("Back to its place")) {
        s.right = s.down = 0;
        changed = true;
    }
    ImGui::SameLine();
    if (ui::Button("Reset look")) {
        crosshair::Reset();
        changed = true;
    }
    ui::EndCard();
    ui::EndCards();
    if (changed) g_crosshairDirty = true;
}

static void HitSoundCard() {
    hitsound::Settings& s = hitsound::settings;
    bool changed = false;
    ui::BeginCard("HIT SOUND");
    changed |= ui::Switch("Play a sound", &s.on);
    std::vector<std::string> sounds = hitsound::Sounds();
    if (std::find(sounds.begin(), sounds.end(), s.sound) == sounds.end()) sounds.push_back(s.sound);
    std::vector<const char*> names;
    int chosen = 0;
    for (const std::string& n : sounds) {
        if (n == s.sound) chosen = int(names.size());
        names.push_back(n.c_str());
    }
    if (ui::Choice("Sound", &chosen, names.data(), int(names.size()))) {
        s.sound = names[size_t(chosen)];
        hitsound::Preview();
        changed = true;
    }
    changed |= ui::Slider("Volume", &s.volume, 0, 1, "%.2f");
    changed |= ui::Switch("Also for animals and others", &s.others);
    ImGui::Dummy(ImVec2(0, ui::Px(4)));
    if (ui::Button("Play")) hitsound::Preview();
    ImGui::SameLine();
    if (ui::Button("Open the folder")) hitsound::OpenFolder();
    const std::string problem = hitsound::Problem();
    ui::Hint("%s", !problem.empty() ? problem.c_str() : "Your own: put WAV, MP3, M4A or FLAC files into the sounds folder.");
    ui::EndCard();
    if (changed) g_hitsoundDirty = true;
}

static int g_hitsTab;  // 1: the kill effects

static void KillCards() {
    killfx::Settings& k = visuals::settings.kills;
    ui::BeginCards();
    ui::BeginCard("LIGHTNING");
    g_visualsDirty |= ui::Switch("Enabled##lightning", &k.lightning);
    g_visualsDirty |= ui::Color("Color##lightning", k.boltColor);
    g_visualsDirty |= ui::Slider("Thickness##lightning", &k.boltSize, 0.3f, 4, "%.1f");
    g_visualsDirty |= ui::Slider("Stay for##lightning", &k.boltTime, 0.2f, 5, "%.1f s");
    ui::Hint("A bolt from the sky strikes whoever you kill.");
    ui::EndCard();
    ui::NextColumn();
    ui::BeginCard("BLOOD SPLATTER");
    g_visualsDirty |= ui::Switch("Enabled##blood", &k.blood);
    g_visualsDirty |= ui::Color("Color##blood", k.bloodColor);
    g_visualsDirty |= ui::Slider("Amount", &k.bloodAmount, 0.2f, 4, "%.1f");
    g_visualsDirty |= ui::Slider("Stay for##blood", &k.bloodTime, 1, 60, "%.0f s");
    ui::Hint("Sprays away from you and stays on the ground for a while.");
    ui::EndCard();
    ui::BeginCard("KILL EFFECTS");
    g_visualsDirty |= ui::Switch("Only for enemies", &k.enemiesOnly);
    ImGui::Dummy(ImVec2(0, ui::Px(4)));
    ImGui::BeginDisabled(!k.Any());
    if (ui::Button("Show one")) entities::TryKill();
    ImGui::EndDisabled();
    ui::Hint(entities::OneHitWorks() ? "Both can be on at once. The button plays them a few meters in front of you." : "Kills can't be noticed in this version of the game.");
    ui::EndCard();
    ui::EndCards();
}

static void HitmarkerPage() {
    static const char* const kTabs[] = {"Hitmarker", "Kill effects"};
    const bool marked[] = {hitmarker::settings.on || hitsound::settings.on, visuals::settings.kills.Any()};
    ui::Tabs(kTabs, marked, 2, &g_hitsTab);
    if (g_hitsTab) return KillCards();
    hitmarker::Settings& s = hitmarker::settings;
    bool changed = false;
    ui::BeginCards();
    ui::BeginCard("HITMARKER");
    changed |= ui::Switch("Enabled", &s.on);
    changed |= ui::Color("Color", s.color);
    changed |= ui::Slider("Opacity", &s.opacity, 0.1f, 1, "%.2f");
    changed |= ui::Slider("Size of a square", &s.square, 1, 4, "%.0f px");
    changed |= ui::Slider("Black outline", &s.outline, 0, 4, "%.0f px");
    ui::Hint(entities::OneHitWorks() ? "Flashes over the crosshair when you hurt somebody, or anything else with health." : "Not possible with this version of the game.");
    ui::EndCard();
    ui::BeginCard("TIME");
    changed |= ui::Slider("Stay for", &s.show, 0, 2, "%.2f s");
    changed |= ui::Slider("Fade out over", &s.fade, 0, 2, "%.2f s");
    ui::EndCard();
    HitSoundCard();
    ui::NextColumn();
    ui::BeginCard("PREVIEW");
    ImGui::Dummy(ImVec2(0, ui::Px(4)));
    hitmarker::Preview();
    ui::EndCard();
    ui::BeginCard("DRAW");
    ui::Hint("Left button: draw. Right button: erase.");
    changed |= hitmarker::Canvas();
    ImGui::Dummy(ImVec2(0, ui::Px(4)));
    ImGui::BeginDisabled(!s.drawing.CanUndo());
    if (ui::Button("Undo / redo")) {
        s.drawing.Undo();
        changed = true;
    }
    ImGui::EndDisabled();
    ImGui::SameLine();
    if (ui::Button("Clear")) {
        s.drawing.Clear();
        changed = true;
    }
    ImGui::SameLine();
    if (ui::Button("X")) {
        hitmarker::DrawCross();
        changed = true;
    }
    ui::EndCard();
    ui::EndCards();
    if (changed) g_hitmarkerDirty = true;
}

// What can be changed about the theme ImGui, while it is on.
static void CustomColorsCard() {
    custom::Look& l = custom::look;
    bool changed = false;
    ui::BeginCard("THEME COLORS");
    for (int i = 0; i < custom::kParts; i++) changed |= ui::Color(custom::kPartNames[i], l.colors[i]);
    ui::EndCard();
    if (changed) g_customDirty = true;
}

static void CustomShapeCard() {
    custom::Look& l = custom::look;
    bool changed = false;
    ui::BeginCard("THEME SHAPE");
    int font = std::min(std::max(int(l.font), 0), ui::kFonts - 1);
    if (ui::Choice("Font", &font, ui::kFontNames, ui::kFonts)) l.font = float(font), changed = true;
    changed |= ui::Slider("Text size", &l.text, 12, 18, "%.0f px");
    changed |= ui::Slider("Size of everything", &l.scale, 0.7f, 1.6f, "%.2fx");
    changed |= ui::Slider("Opacity##theme", &l.opacity, 0.3f, 1, "%.2f");
    changed |= ui::Slider("Round corners", &l.corners, 0, 10, "%.0f px");
    changed |= ui::Slider("Edge of the window", &l.edge, 0, 4, "%.0f px");
    changed |= ui::Slider("Room between rows", &l.gap, 0, 14, "%.0f px");
    changed |= ui::Slider("Width of sliders", &l.field, 120, 400, "%.0f px");
    changed |= ui::Slider("Width of the menu", &l.width, 600, 1400, "%.0f px");
    changed |= ui::Slider("Height of the menu", &l.height, 400, 1200, "%.0f px");
    static DWORD asked;  // one wrong click must not cost the whole look
    const bool sure = asked && GetTickCount() - asked < 4000;
    if (ui::Button(sure ? "Sure?###resettheme" : "Reset the theme###resettheme")) {
        if (sure) custom::Reset(), ui::fadesChanged = changed = true;
        asked = sure ? 0 : GetTickCount();
    }
    ui::Hint("Saved in imgui-theme.ini beside the DLL. To share your theme, send that file.");
    ui::EndCard();
    if (changed) g_customDirty = true;
}

static void HudColorsCard() {
    visuals::HudColors& h = visuals::settings.hud;
    ui::BeginCard("HUD COLORS");
    g_visualsDirty |= ui::Switch("Recolor##hud", &h.on);
    if (h.on) {
        g_visualsDirty |= ui::Switch("One color for all of it", &h.one);
        if (h.one) g_visualsDirty |= ui::Color("Color##hud", h.all);
    }
    ui::Hint(entities::HudColorsWork() ? "Also for the game's menus, but not for pictures that fill the screen, like the map. What is white in the game gets your color, other colors are mixed with it." : "The game's HUD is not as expected, so it keeps its colors.");
    ui::EndCard();
}

static void HudPartsCard() {
    static const char* const kNames[entities::kHudParts] = {"Crosshair", "Compass", "Health", "Ammo and throwables", "Missions and messages", "Pickups and rewards", "Button prompts", "Companions", "Weapon wheel", "Rest of the HUD", "Menus"};
    visuals::HudColors& h = visuals::settings.hud;
    ui::BeginCard("HUD PARTS");
    if (h.on && !h.one) for (int i = 0; i < entities::kHudParts; i++) g_visualsDirty |= ui::Color(kNames[i], h.parts[i]);
    ui::Hint(!h.on ? "Turn on Recolor to color the HUD." : h.one ? "Turn off \"One color for all of it\" to give each part its own." : "White keeps the game's colors.");
    ui::EndCard();
}

static bool SpeedCard(cheats::Settings& s) {
    ui::BeginCard("SPEED");
    const bool changed = ui::Switch("Faster drawing", &s.faster);
    static bool shows;
    ui::Switch("Show the cost", &shows);
    perf::Measure(shows);
    if (shows) {
        const perf::Numbers n = perf::Last();
        auto row = [](const char* name, const char* format, auto... values) {
            char text[64];
            snprintf(text, sizeof(text), format, values...);
            ImGui::TextUnformatted(name);
            ImGui::SameLine(std::max(ImGui::GetContentRegionMax().x - ImGui::CalcTextSize(text).x, 0.0f));
            ImGui::TextUnformatted(text);
        };
        if (!n.ready) {
            ImGui::TextUnformatted("Measuring...");
        } else {
            row("One frame", "%.1f ms", n.frame);
            row("Our work at draws", "%.2f ms", n.draws);
            row("Our work per frame", "%.2f ms", n.present);
            if (n.graphics >= 0) {
                row("Graphics card", "%.1f ms", n.graphics);
                row("of that our visuals", "%.2f ms", n.visuals);
            }
            row("Draws of the game", "%d", n.count);
            row("Parts drawn again", "%d", n.again);
            row("Kept behind walls", "%d", n.kept);
        }
    }
    ui::Hint("Faster drawing should look the same. Switch it off if chams are missing.");
    ui::EndCard();
    return changed;
}

static int g_viewTab;  // see kTabs in ViewPage

static void ViewPage() {
    static const char* const kTabs[] = {"Camera", "HUD", "Menu"};
    cheats::Settings& s = cheats::settings;
    entities::GameView game = entities::GamesView();
    bool changed = false;
    const bool marked[] = {s.fov || s.third || s.hands || s.noBlur, s.hideHud || visuals::settings.hud.on, false};
    ui::Tabs(kTabs, marked, 3, &g_viewTab);
    ui::BeginCards();
    if (g_viewTab == 0) {
        ui::BeginCard("FIELD OF VIEW");
        changed |= ui::Switch("Enabled", &s.fov);
        if (s.degrees == 0) s.degrees = 90;
        changed |= ui::Slider("Degrees", &s.degrees, 50, 170, "%.0f");
        if (game.degrees > 0) ui::Hint("The game's own is %.0f", game.degrees);
        ui::EndCard();
        ui::BeginCard("THIRD PERSON");
        changed |= ui::Switch("Enabled", &s.third);
        changed |= ui::Slider("Distance", &s.thirdBack, 1, 8, "%.1f m");
        changed |= ui::Slider("Left / right", &s.thirdRight, -1.5f, 1.5f, "%.2f m");
        changed |= ui::Slider("Down / up", &s.thirdUp, -1, 1.5f, "%.2f m");
        changed |= KeyRow(s, kThirdKey);
        ui::Hint("The camera stops at walls.");
        ui::EndCard();
        ui::BeginCard("DEPTH OF FIELD");
        changed |= ui::Switch("Turn off", &s.noBlur);
        ui::Hint(entities::BlurWorks() ? "The game's blur of what is not in focus." : "The game's blur was not found, so it stays.");
        ui::EndCard();
        ui::NextColumn();
        ui::BeginCard("VIEWMODEL");
        changed |= ui::Switch("Enabled", &s.hands);
        if (s.handsDegrees == 0) s.handsDegrees = 60;
        changed |= ui::Slider("Field of view", &s.handsDegrees, 30, 130, "%.0f");
        if (game.handsDegrees > 0) ui::Hint("The game's own is %.0f", game.handsDegrees);
        changed |= ui::Slider("Left / right", &s.right, -30, 30, "%.1f cm");
        changed |= ui::Slider("Back / forward", &s.forward, -30, 30, "%.1f cm");
        changed |= ui::Slider("Down / up", &s.up, -30, 30, "%.1f cm");
        changed |= ui::Switch("Show the back of the gun", &s.closer);
        if (ui::Button("Back to the middle")) {
            s.right = s.forward = s.up = 0;
            changed = true;
        }
        ui::Hint("The position returns to normal while you aim.");
        ui::EndCard();
        if (s.fov || s.hands || s.third) {
            ui::BeginCard("STATUS");
            entities::State state = entities::Status();
            if (state == entities::State::kWrongVersion)
                ImGui::TextWrapped("This version of the game is different from the one IceWare knows, so these do nothing.");
            else if (state == entities::State::kStopped || !entities::ViewWorks())
                ImGui::TextWrapped("Something in the game was not as expected, so these are off until the next start. Details are in FarCry5Trainer.log.");
            else if (s.third && !entities::ThirdWorks())
                ImGui::TextWrapped("Third person did not work as expected, so it is off until the next start. Details are in FarCry5Trainer.log.");
            else if (state != entities::State::kRunning || ((s.fov || s.hands) && game.degrees == 0))
                ui::Hint("Waiting for the game's camera.");
            else
                ui::Hint("Ready");
            ui::EndCard();
        }
    } else if (g_viewTab == 1) {
        ui::BeginCard("GAME'S HUD");
        changed |= ui::Switch("Hide", &s.hideHud);
        changed |= KeyRow(s, kHudKey);
        ui::Hint(entities::HudWorks() ? "For screenshots. The game's menus stay." : "The game's HUD was not found, so it stays.");
        ui::EndCard();
        HudColorsCard();
        ui::NextColumn();
        HudPartsCard();
    } else {
        ui::BeginCard("MENU");
        int theme = int(s.theme);
        if (ui::Choice("Theme", &theme, ui::kThemeNames, ui::kThemes)) {
            s.theme = float(theme);
            changed = true;
        }
        if (theme == ui::kOriginal) changed |= ui::Switch("Light mode", &s.bright);
        if (theme == ui::kStandard) ui::Hint("Every part of it can be changed in the other cards.");
        if (theme == ui::kClaudeWare) {
            static const char* const kLights[] = {"The game's time", "Paper", "Ink"};
            int light = std::min(std::max(int(s.light), 0), 2);
            if (ui::Choice("Light", &light, kLights, 3)) s.light = float(light), changed = true;
        }
        changed |= KeyRow(s, kMenuKey);
        ui::EndCard();
        if (ui::Standard()) CustomShapeCard();
        ui::NextColumn();
        if (ui::Standard()) CustomColorsCard();
        ui::BeginCard("WATERMARK");
        changed |= ui::Switch("Enabled", &s.watermark);
        ui::Hint("The name, frames per second and time at the top right. It stays when the menu is closed.");
        ui::EndCard();
        changed |= SpeedCard(s);
    }
    ui::EndCards();
    if (changed) {
        cheats::Apply();
        g_cheatsDirty = true;
    }
}

bool DummyCard() {
    cheats::Settings& s = cheats::settings;
    const entities::Dummy dummy = entities::CurrentDummy();
    const bool there = dummy.state == entities::kDummyStands || dummy.state == entities::kDummyAway;
    static uint64_t kind = entities::DummyKind();
    bool changed = kind != entities::DummyKind();
    kind = entities::DummyKind();
    ui::BeginCard("TEST DUMMY");
    changed |= ui::Slider("Distance##dummy", &s.dummyAway, 2, 100, "%.0f m");
    if (ui::Button(there ? "Spawn again" : "Spawn")) entities::SpawnDummy(s.dummyAway);
    if (there) {
        ImGui::SameLine();
        if (ui::Button("Despawn")) entities::RemoveDummy();
    }
    switch (dummy.state) {
    case entities::kDummyComes: ui::Hint("Coming..."); break;
    case entities::kDummyAway: ui::Hint("Too far away, or gone since the game loaded another place."); break;
    case entities::kNobodyToCopy: ui::Hint("Go near an enemy once and try again. The dummy is a copy of them, and IceWare remembers whom."); break;
    case entities::kDummyFailed: ui::Hint("The game did not make one. Details are in FarCry5Trainer.log."); break;
    case entities::kDummyStands:
        if (dummy.hits) ui::Hint("Last hit: %.0f damage. %d hits, %.0f in all, before armor.", dummy.last, dummy.hits, dummy.sum);
        else ui::Hint("Stands there. Shoot at them.");
        break;
    default: ui::Hint("An enemy that takes damage but does not die, straight ahead of you. With a larger distance they stand behind the wall.");
    }
    ui::EndCard();
    return changed;
}

static void AimPage() {
    cheats::Settings& s = cheats::settings;
    visuals::Circle& circle = visuals::settings.circle;
    bool changed = false;
    auto choice = [&](const char* name, float& value, const char* const* names, int count) {
        int i = std::min(std::max(int(value), 0), count - 1);
        if (!ui::Choice(name, &i, names, count)) return;
        value = float(i);
        changed = true;
    };
    ui::BeginCards();
    ui::BeginCard("AIMBOT");
    static const char* const kModes[] = {"Off", "Snap", "Silent"};
    static const char* const kParts[] = {"Head", "Neck", "Chest", "Nearest"};
    choice("Mode", s.aimMode, kModes, 3);
    choice("Aim at", s.aimPart, kParts, 4);
    if (int(s.aimMode) == entities::kSnapAim) {
        static const char* const kKeys[] = {"Always", "Right mouse", "Left mouse", "Mouse 4", "Mouse 5", "Shift", "Alt"};
        static const int kCodes[] = {0, VK_RBUTTON, VK_LBUTTON, VK_XBUTTON1, VK_XBUTTON2, VK_SHIFT, VK_MENU};
        int key = 0;
        for (int i = 0; i < IM_ARRAYSIZE(kCodes); i++) if (kCodes[i] == int(s.aimKey)) key = i;
        if (ui::Choice("While holding", &key, kKeys, IM_ARRAYSIZE(kKeys))) { s.aimKey = float(kCodes[key]); changed = true; }
        changed |= ui::Slider("Smoothing", &s.aimSmooth, 0, 1, "%.2f s");
        ui::Hint("Turns your view to the target.");
    } else if (int(s.aimMode) == entities::kSilentAim) {
        ui::Hint("Your view stays where it is. Only what you shoot or throw flies to the target.");
    }
    ui::EndCard();
    ui::BeginCard("AUTOSHOOT");
    changed |= ui::Switch("Enabled##shoot", &s.aimShoot);
    ui::Hint(!s.Aims() ? "Needs a mode or magic bullet." : int(s.aimMode) == entities::kSnapAim && !s.aimMagic
        ? "Fires by itself once your view is on the target. For guns only." : "Fires by itself as soon as a target can be hit. For guns only.");
    ui::EndCard();
    ui::BeginCard("MAGIC BULLET");
    changed |= ui::Switch("Enabled##magic", &s.aimMagic);
    ui::Hint("What you shoot or throw starts right in front of the target, so cover does not stop it. Works with every mode.");
    ui::EndCard();
    if (s.Aims()) {
        ui::BeginCard("STATUS");
        entities::State state = entities::Status();
        if (state == entities::State::kWrongVersion)
            ImGui::TextWrapped("This version of the game is different from the one IceWare knows, so this does nothing.");
        else if (state == entities::State::kStopped || !entities::AimWorks())
            ImGui::TextWrapped("Something in the game was not as expected, so this is off until the next start. Details are in FarCry5Trainer.log.");
        else if (state != entities::State::kRunning) ui::Hint("Starting...");
        else ui::Hint(entities::HasTarget() ? "Ready. There is a target." : "Ready. No target now.");
        ui::EndCard();
    }
    ui::BeginCard("KILL-AURA");
    changed |= ui::Switch("Enabled##aura", &s.aura);
    changed |= ui::Slider("Range", &s.auraRange, 1, 200, "%.0f m");
    g_visualsDirty |= ui::Switch("Show range", &visuals::settings.ring.on);
    g_visualsDirty |= ui::Color("Color##aura", visuals::settings.ring.color);
    g_visualsDirty |= ui::Slider("Thickness##aura", &visuals::settings.ring.width, 0.5f, 10, "%.1f");
    if (!entities::AuraWorks()) ui::Hint("The game's function for this did not work, so it is off until the next start.");
    else if (s.aura) ui::Hint("Kills all targets in range, also behind walls. So far: %d", entities::AuraKills());
    else ui::Hint("Kills everyone in range who is switched on under Targets, also behind walls. It works without the aimbot.");
    ui::EndCard();
    ui::NextColumn();
    ui::BeginCard("TARGETS");
    changed |= ui::Switch("Enemies", &s.aimEnemies);
    changed |= ui::Switch("Friendlies", &s.aimFriendlies);
    changed |= ui::Switch("Animals", &s.aimAnimals);
    ui::Hint(s.aimEnemies || s.aimFriendlies || s.aimAnimals ? "Neutral people are left out." : "Nothing is chosen, so there is never a target.");
    ui::EndCard();
    ui::BeginCard("RANGE");
    changed |= ui::Slider("Field of view", &s.aimDegrees, 1, 90, "%.0f\xC2\xB0");
    changed |= ui::Slider("Distance", &s.aimDistance, 10, 500, "%.0f m");
    changed |= ui::Switch("Only visible", &s.aimVisible);
    if (s.aimMagic) ui::Hint("Magic bullet also picks targets behind cover.");
    ui::EndCard();
    ui::BeginCard("AUTOWALL");
    changed |= ui::Switch("Enabled##wall", &s.aimWall);
    changed |= ui::Slider("Damage left", &s.aimLeft, 1, 100, "%.0f%%");
    if (s.aimMagic) ui::Hint("Not needed with magic bullet.");
    else if (!s.Aims()) ui::Hint("Needs a mode of the aimbot.");
    else if (!s.aimVisible && !s.aimShoot) ui::Hint("Changes nothing now, as Only visible and autoshoot are off.");
    else if (!entities::WallsWork()) ui::Hint("Something in the game was not as expected, so this is off until the next start.");
    else ui::Hint("Targets behind cover count when your bullet gets through and keeps at least this much damage. For guns only.");
    ui::EndCard();
    changed |= DummyCard();
    ui::BeginCard("CIRCLE");
    g_visualsDirty |= ui::Switch("Show field of view", &circle.on);
    g_visualsDirty |= ui::Color("Color", circle.color);
    g_visualsDirty |= ui::Color("With a target", circle.found);
    g_visualsDirty |= ui::Slider("Thickness##circle", &circle.width, 0.5f, 10, "%.1f");
    ui::EndCard();
    ui::EndCards();
    if (changed) {
        cheats::Apply();
        g_cheatsDirty = true;
    }
}

static void FunPage() {
    cheats::Settings& s = cheats::settings;
    bool changed = false;
    ui::BeginCards();
    // As shown in the menu, and what each is for the game. Backwards is only for yaw.
    static const int kModes[] = {entities::kNoSpin, entities::kSpinStatic, entities::kSpinAround, entities::kSpinJitter, entities::kSpinRandom, entities::kSpinBackwards};
    static const char* const kNames[] = {"Off", "Static", "Spin", "Jitter", "Random", "Backwards"};
    static const char* const kPitchNames[] = {"Off", "Static", "Up and down", "Jitter", "Random"};
    auto choose = [&](const char* const* names, int count, float& mode) {
        int m = 0;
        for (int i = 0; i < count; i++) if (kModes[i] == int(mode)) m = i;
        if (ui::Choice("Mode", &m, names, count)) {
            mode = float(kModes[m]);
            changed = true;
        }
        return kModes[m];
    };
    auto turning = [&](int count, float& mode, float& angle, float& speed, float& width) {
        int m = choose(kNames, count, mode);
        if (m == entities::kNoSpin) return;
        changed |= ui::Slider("Angle", &angle, -180, 180, "%.0f\xC2\xB0");
        if (m == entities::kSpinAround) changed |= ui::Slider("Speed", &speed, -5, 5, "%.1f turns/s");
        if (m == entities::kSpinJitter) changed |= ui::Slider("Width", &width, 0, 180, "%.0f\xC2\xB0");
    };
    ui::BeginCard("SPINBOT YAW");
    ImGui::PushID("yaw");
    turning(6, s.yawMode, s.yawAngle, s.yawSpeed, s.yawWidth);
    ImGui::PopID();
    ui::Hint("Turns you around. Static keeps one angle, and the other modes add it.");
    ui::EndCard();
    ui::BeginCard("SPINBOT PITCH");
    ImGui::PushID("pitch");
    int pitch = choose(kPitchNames, 5, s.lookMode);
    if (pitch != entities::kNoSpin) changed |= ui::Slider("Down / up", &s.lookAngle, -89, 89, "%.0f\xC2\xB0");
    if (pitch == entities::kSpinAround) changed |= ui::Slider("Speed", &s.lookSpeed, 0, 5, "%.1f per second");
    if (pitch == entities::kSpinAround || pitch == entities::kSpinJitter) changed |= ui::Slider("Width", &s.lookWidth, 0, 178, "%.0f\xC2\xB0");
    ImGui::PopID();
    ui::Hint("Bends your head and back as if you looked up or down.");
    ui::EndCard();
    if (s.Spins()) {
        ui::BeginCard("STATUS");
        entities::State state = entities::Status();
        if (state == entities::State::kWrongVersion)
            ImGui::TextWrapped("This version of the game is different from the one IceWare knows, so this does nothing.");
        else if (state == entities::State::kStopped || !entities::SpinWorks())
            ImGui::TextWrapped("Something in the game was not as expected, so this is off until the next start. Details are in FarCry5Trainer.log.");
        else if (!s.third) ui::Hint("Turn on third person to see it.");
        else if (state != entities::State::kRunning) ui::Hint("Starting...");
        else ui::Hint(entities::FirstPerson() ? "The game shows only your arms now." : "Ready");
        ui::EndCard();
    }
    ui::NextColumn();
    ui::BeginCard("OTHER MANIPULATION");
    ImGui::PushID("tilt");
    turning(5, s.pitchMode, s.pitchAngle, s.pitchSpeed, s.pitchWidth);
    if (s.pitchMode != 0) changed |= ui::Switch("Around the middle", &s.pitchMiddle);
    ImGui::PopID();
    ui::Hint("Tilts your whole body, forward above 0. It turns around your feet, or around the middle of your body.");
    ui::EndCard();
    ui::BeginCard("THIRD PERSON");
    changed |= ui::Switch("Enabled", &s.third);
    ui::Hint("Distance and key are on the View page. Only your drawn body turns. You still look, walk and shoot as before.");
    ui::EndCard();
    ui::EndCards();
    if (changed) {
        cheats::Apply();
        g_cheatsDirty = true;
    }
}

// Only shown while one of the page's switches is on.
static void CheatsStatus(const char* broken) {
    ui::BeginCard("STATUS");
    entities::State state = entities::Status();
    if (state == entities::State::kWrongVersion)
        ImGui::TextWrapped("This version of the game is different from the one IceWare knows, so these do nothing.");
    else if (state == entities::State::kStopped)
        ImGui::TextWrapped("Something in the game was not as expected, so these are off until the next start. Details are in FarCry5Trainer.log.");
    else if (state != entities::State::kRunning)
        ui::Hint("Starting...");
    else if (broken)
        ImGui::TextWrapped("%s", broken);
    else
        ui::Hint("Ready");
    ui::EndCard();
}

static const char* ClassicsBroken() {
    return entities::ClassicsWork() && entities::MovesWork() && entities::HitscanWorks() && entities::OneHitWorks() ? nullptr : "One of these did not find what it needs in the game and is left alone. FarCry5Trainer.log says which.";
}

static void ProjectilesPage() {
    cheats::Settings& s = cheats::settings;
    bool changed = false;
    auto choice = [&](const char* name, float& value, const char* const* names, int count) {
        int i = std::min(std::max(int(value), 0), count - 1);
        if (!ui::Choice(name, &i, names, count)) return;
        value = float(i);
        changed = true;
    };
    ui::BeginCards();
    ui::BeginCard("PROJECTILES");
    changed |= ui::Switch("Enabled##flight", &s.flight);
    changed |= ui::Switch("Bullets", &s.flightBullets);
    changed |= ui::Switch("Arrows and rockets", &s.flightArrows);
    changed |= ui::Switch("Throwables", &s.flightThrows);
    ui::Hint(s.flight && s.hitscan ? "Hitscan bullets is on (Player page), so bullets are left out." : "Changes how your shots and throws fly. The aimbot takes it into account.");
    ui::EndCard();
    ui::BeginCard("SPEED AND DROP");
    changed |= ui::Slider("Speed", &s.flightSpeed, 0.05f, 5, "%.2fx");
    changed |= ui::Slider("Gravity", &s.flightGravity, -3, 10, "%.1fx");
    static const char* const kFalls[] = {"As usual", "At once", "After a distance"};
    choice("Starts to drop", s.flightFalls, kFalls, 3);
    if (int(s.flightFalls) == entities::kFallsLater) changed |= ui::Slider("Straight for", &s.flightStraight, 0, 300, "%.0f m");
    changed |= ui::Slider("Bullet range", &s.flightRange, 0.05f, 5, "%.2fx");
    ui::Hint("0 is no drop, and below 0 they rise.");
    if (ui::Button("Back to normal")) {
        s.flightSpeed = s.flightGravity = s.flightRange = s.flightOthers = 1;
        s.flightFalls = s.flightPath = s.flightBounces = 0;
        s.flightThrough = false;
        changed = true;
    }
    ui::EndCard();
    if (s.flight) CheatsStatus(entities::BallisticsWork() ? nullptr : "Something in the game was not as expected, so some projectiles fly as usual until the next start. Details are in FarCry5Trainer.log.");
    ui::NextColumn();
    ui::BeginCard("FLIGHT PATH");
    static const char* const kPaths[] = {"Normal", "Homing", "Guided by view", "Corkscrew", "Wave", "Zigzag", "Drunk", "Boomerang"};
    static const char* const kAbout[] = {"", "They turn to the nearest target ahead. The Aim page says who counts.", "They fly to what is under your crosshair, also when you look elsewhere on the way. The aimbot leaves them alone.", "", "", "", "", "They come back to you."};
    choice("Path", s.flightPath, kPaths, entities::kFlightPaths);
    int path = std::min(std::max(int(s.flightPath), 0), entities::kFlightPaths - 1);
    if (path >= entities::kSpiralWay && path <= entities::kDrunkWay) {
        changed |= ui::Slider("Width", &s.flightSize, 0.1f, 5, "%.1f m");
        changed |= ui::Slider("Length", &s.flightLength, 2, 60, "%.0f m");
    } else if (path) changed |= ui::Slider("Turning circle", &s.flightRadius, 1, 60, "%.0f m");
    if (path == entities::kBoomerangWay) changed |= ui::Slider("Comes back after", &s.flightBack, 5, 150, "%.0f m");
    if (*kAbout[path]) ui::Hint("%s", kAbout[path]);
    ui::EndCard();
    ui::BeginCard("BULLET HITS");
    changed |= ui::Slider("Bounces", &s.flightBounces, 0, 20, "%.0f");
    changed |= ui::Switch("Through everything", &s.flightThrough);
    ui::Hint(s.flightThrough ? "Bullets do not stop at walls or people, so they do not bounce either." : "Bullets bounce off walls and the ground, not off people.");
    ui::EndCard();
    ui::BeginCard("EVERYBODY ELSE");
    changed |= ui::Slider("Speed##others", &s.flightOthers, 0.05f, 3, "%.2fx");
    ui::Hint("Of the bullets, arrows and rockets that others shoot. Slow ones can be dodged.");
    ui::EndCard();
    ui::EndCards();
    if (changed) {
        cheats::Apply();
        g_cheatsDirty = true;
    }
}

static const char* Direction(const entities::Goal& g) {
    float at[3];
    if (!entities::PlayerPosition(at)) return "";
    static const char* const kNames[] = {"east", "north-east", "north", "north-west", "west", "south-west", "south", "south-east"};
    return kNames[(int(std::floor(std::atan2(g.at[1] - at[1], g.at[0] - at[0]) / 0.7853982f + 0.5f)) + 8) % 8];
}

static std::string Away(const entities::Goal& g) {
    char text[64];
    if (g.distance < 1000) snprintf(text, sizeof(text), "%.0f m %s", g.distance, Direction(g));
    else snprintf(text, sizeof(text), "%.1f km %s", g.distance / 1000, Direction(g));
    return text;
}

// A list of places and a button that goes to the chosen one.
static void GoalRow(const char* id, const std::vector<entities::Goal>& goals, uint64_t& chosen, const char* none) {
    const entities::Goal* now = nullptr;
    for (const auto& g : goals) if (g.id == chosen) now = &g;
    if (!now && !goals.empty()) now = &goals[0];
    if (!now) return ui::Hint("%s", entities::GoalsKnown() ? none : "Waiting for the game.");
    ImGui::PushID(id);
    const std::string shown = Away(*now);
    ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x);
    if (ui::BeginList("##goal", shown.c_str())) {
        for (const auto& g : goals) {
            ImGui::PushID(&g);
            if (ui::ListItem(Away(g).c_str(), &g == now)) chosen = g.id;
            ImGui::PopID();
        }
        ui::EndList();
    }
    if (ui::Button("Teleport", true)) chosen = now->id, entities::TravelTo(entities::kToGoal, now->id);
    ImGui::PopID();
}

static void TravelPage() {
    cheats::Settings& s = cheats::settings;
    static uint64_t outpost, objective;
    bool changed = false;
    ui::BeginCards();
    ui::BeginCard("TELEPORT");
    if (ui::Button("To the marker on the map", true)) entities::TravelTo(entities::kToMarker);
    if (ui::Button("Where I look", false)) entities::TravelTo(entities::kToCrosshair);
    if (entities::TravelNote()[0]) ui::Hint("%s", entities::TravelNote());
    changed |= KeyRow(s, kMarkerKey, "Marker hotkey");
    changed |= KeyRow(s, kLookKey, "Look hotkey");
    ui::EndCard();
    ui::BeginCard("OBJECTIVES");
    GoalRow("objective", entities::Objectives(), objective, "There is no objective right now.");
    ui::EndCard();
    ui::BeginCard("OUTPOSTS");
    GoalRow("outpost", entities::Outposts(), outpost, "All of them are freed.");
    ui::Hint("The ones that are not freed yet, the nearest first.");
    ui::EndCard();
    ui::NextColumn();
    ui::BeginCard("NOCLIP");
    changed |= ui::Switch("Enabled##noclip", &s.noclip);
    changed |= ui::Slider("Speed##noclip", &s.noclipSpeed, 2, 200, "%.0f m/s", true);
    changed |= KeyRow(s, kNoclipKey);
    ui::Hint(entities::NoclipWorks() ? "You fly where you look, through everything. Jump goes up, Ctrl down, Shift is faster. Only on foot." : "The player is not built as expected, so this does nothing.");
    ui::EndCard();
    ui::BeginCard("MAP");
    changed |= ui::Switch("Fast travel anywhere", &s.fastTravel);
    ui::Hint("On the game's map, pick any spot as you would a settlement, and answer the question.");
    changed |= ui::Switch("Reveal the map", &s.map);
    ui::Hint(entities::MapWorks() ? "The game may save the revealed map. The old one is kept in map-before.bin and comes back when you switch this off."
                                  : "The map could not be changed. Details are in FarCry5Trainer.log.");
    ui::EndCard();
    if (entities::Status() == entities::State::kWrongVersion || !entities::TravelWorks()) {
        ui::BeginCard("STATUS");
        ImGui::TextWrapped("Something in the game was not as expected, so teleports are off until the next start. Details are in FarCry5Trainer.log.");
        ui::EndCard();
    }
    ui::EndCards();
    if (changed) {
        cheats::Apply();
        g_cheatsDirty = true;
    }
}

// What of the game's list fits the search. Every word of it has to be in the name or the path.
static const std::vector<int>& Matches(const std::string& text, int kind) {
    static std::vector<int> found;
    static std::string before = "?";
    static int kindBefore;
    if (text == before && kind == kindBefore) return found;
    before = text;
    kindBefore = kind;
    std::vector<std::string> words(1);
    for (char c : text) {
        if (c == ' ' || c == '_') words.emplace_back();
        else words.back() += c >= 'A' && c <= 'Z' ? char(c + 32) : c;
    }
    found.clear();
    const auto& all = objects::List();
    for (size_t i = 0; i < all.size(); i++) {
        bool fits = kind == objects::kAll || all[i].kind == kind;
        for (const std::string& w : words) fits = fits && all[i].find.find(w) != std::string::npos;
        if (fits) found.push_back(int(i));
    }
    return found;
}

static void SpawnerPage() {
    cheats::Settings& s = cheats::settings;
    static std::string text, chosen;
    static uint64_t chosenId;
    static int kind = objects::kAll;
    bool changed = false;
    const objects::State state = objects::Load();
    ui::BeginCards();
    ui::BeginCard("OBJECTS");
    std::string typed;
    if (NameBox("##find", "Search, such as truck or bear", text, typed)) text = typed;
    ui::Choice("Kind", &kind, objects::kKindNames, objects::kKinds);
    if (state == objects::kReady) {
        const std::vector<int>& found = Matches(text, kind);
        ImGui::BeginChild("objects", ImVec2(0, ui::Px(430)));
        static size_t shown;
        static int shownKind = -1;
        if (shown != found.size() || shownKind != kind) ImGui::SetScrollY(0);
        shown = found.size();
        shownKind = kind;
        ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(ui::Px(8), ui::Px(6)));
        ImGuiListClipper clipper;
        clipper.Begin(int(found.size()));
        while (clipper.Step())
            for (int i = clipper.DisplayStart; i < clipper.DisplayEnd; i++) {
                const objects::Object& o = objects::List()[found[i]];
                ImGui::PushID(found[i]);
                if (ImGui::Selectable(o.name.c_str(), o.id == chosenId, ImGuiSelectableFlags_AllowDoubleClick)) {
                    chosenId = o.id;
                    chosen = o.name;
                    entities::SetNextSpawn(o.id, o.name.c_str(), o.kind == objects::kVehicles);
                    if (ImGui::IsMouseDoubleClicked(0)) entities::SpawnNext();
                }
                ui::Tip(o.path.c_str());
                ImGui::PopID();
            }
        ImGui::PopStyleVar();
        ImGui::EndChild();
        ui::Hint("%d found. A double click spawns it.", int(found.size()));
    } else {
        ui::Hint("%s", state == objects::kFailed ? "The game's list of objects could not be read. Details are in FarCry5Trainer.log." : "Reading the game's list...");
    }
    ui::EndCard();
    ui::NextColumn();
    ui::BeginCard("SPAWN");
    ui::Hint("%s", chosenId ? chosen.c_str() : "Choose something from the list.");
    if (ui::Button("Spawn where I look", true)) entities::SpawnNext();
    if (entities::SpawnNote()[0]) ui::Hint("%s", entities::SpawnNote());
    changed |= KeyRow(s, kSpawnKey, "Spawn hotkey");
    changed |= ui::Slider("Farthest", &s.spawnFar, 3, 200, "%.0f m", true);
    changed |= ui::Slider("Height", &s.spawnHeight, 0, 50, "%.1f m");
    changed |= ui::Slider("Turned", &s.spawnTurn, -180, 180, "%.0f deg");
    ui::Hint("It faces you. The game may stop for a moment while it loads something new.");
    ui::EndCard();
    ui::BeginCard("SPAWNED");
    const std::vector<std::string> names = entities::SpawnedNames();
    if (names.empty()) ui::Hint("Nothing yet.");
    else ui::Hint("%d of 100, the last one is %s.", int(names.size()), names.back().c_str());
    if (ui::Button("Remove the last one")) entities::TakeSpawned(entities::kTakeLast);
    if (ui::Button("Remove what I look at")) entities::TakeSpawned(entities::kTakeLooked);
    if (ui::Button("Remove all")) entities::TakeSpawned(entities::kTakeAll);
    ui::EndCard();
    ui::EndCards();
    if (changed) {
        cheats::Apply();
        g_cheatsDirty = true;
    }
}

static void PhysicsPage() {
    cheats::Settings& s = cheats::settings;
    bool changed = false;
    ui::BeginCards();
    ui::BeginCard("GRAVITY");
    changed |= ui::Switch("Enabled##gravity", &s.gravity);
    changed |= ui::Slider("You", &s.gravityOwn, 0, 3, "%.2fx");
    changed |= ui::Slider("People and animals", &s.gravityPeople, -1, 3, "%.2fx");
    changed |= ui::Slider("Things and vehicles", &s.gravityThings, -1, 3, "%.2fx");
    ui::Hint(entities::GravityWorks() ? "1 is the game's own, 0 is none, and below 0 they fall up. What lies still only notices once it moves." : "The game's physics are not built as expected, so this does nothing.");
    ui::EndCard();
    ui::NextColumn();
    ui::BeginCard("WINGSUIT");
    changed |= ui::Switch("Infinite wingsuit", &s.wings);
    changed |= ui::Switch("Climb by looking up", &s.wingsClimb);
    changed |= ui::Slider("Keeps at least", &s.wingsCruise, 0, 100, "%.0f m/s");
    changed |= ui::Slider("Top speed", &s.wingsMost, 10, 150, "%.0f m/s");
    changed |= ui::Slider("Sinking", &s.wingsSink, 0, 10, "%.1f m/s");
    changed |= ui::Slider("Speed from diving", &s.wingsDive, 0, 5, "%.1fx");
    changed |= ui::Slider("Steepest angle", &s.wingsSteep, 10, 85, "%.0f deg");
    changed |= ui::Slider("Turning", &s.wingsTurn, 0.2f, 4, "%.1fx");
    if (!entities::WingsWork()) ui::Hint("The wingsuit is not built as expected, so this does nothing.");
    else if (entities::WingSpeed() >= 0) ui::Hint("%.0f m/s now.", entities::WingSpeed());
    else ui::Hint("Without sinking and with a speed to keep, you fly as long as you like.");
    ui::EndCard();
    ui::EndCards();
    if (changed) {
        cheats::Apply();
        g_cheatsDirty = true;
    }
}

static void PlayerPage() {
    cheats::Settings& s = cheats::settings;
    bool changed = false;
    ui::BeginCards();
    ui::BeginCard("BODY");
    changed |= ui::Switch("God mode", &s.god);
    changed |= ui::Switch("No ragdoll", &s.noRagdoll);
    changed |= ui::Switch("Infinite stamina", &s.stamina);
    changed |= ui::Switch("Infinite oxygen", &s.oxygen);
    changed |= ui::Switch("Infinite buff duration", &s.buffs);
    changed |= ui::Switch("Super speed", &s.fast);
    if (s.fast) changed |= ui::Slider("Speed", &s.fastSpeed, 1.1f, 10, "%.1fx");
    changed |= ui::Switch("Jump height", &s.jump);
    if (s.jump) changed |= ui::Slider("Height", &s.jumpTimes, 1.1f, 20, "%.1fx");
    changed |= ui::Switch("Auto bunnyhop", &s.hop);
    ui::Hint("Hold the jump button to jump again on every landing.");
    ui::EndCard();
    ui::BeginCard("ENEMIES");
    changed |= ui::Switch("One hit kill", &s.oneHit);
    changed |= ui::Switch("Stealth mode", &s.stealth);
    changed |= ui::Switch("Jam enemies' weapons", &s.jam);
    ui::Hint("One hit kill spares friendlies and what you sit in. With stealth mode nobody notices you.");
    ui::EndCard();
    if (s.Any()) CheatsStatus(entities::WeaponsWork() ? ClassicsBroken() : "The game's weapons are not built as expected, so those cheats are left alone.");
    ui::NextColumn();
    ui::BeginCard("WEAPONS");
    changed |= ui::Switch("Infinite ammo", &s.ammo);
    changed |= ui::Switch("No spread", &s.noSpread);
    changed |= ui::Switch("No recoil", &s.noRecoil);
    changed |= ui::Switch("No overheat", &s.noHeat);
    changed |= ui::Switch("Infinite throwables", &s.throwables);
    changed |= ui::Switch("Rapid fire", &s.rapid);
    if (s.rapid) changed |= ui::Slider("Rate", &s.rapidSpeed, 1.5f, 5, "%.1fx");
    changed |= ui::Switch("Shoot while sprinting", &s.sprintFire);
    changed |= ui::Switch("Hitscan bullets", &s.hitscan);
    ui::Hint("With infinite ammo you never reload. Hitscan bullets hit at once and do not fall.");
    ui::EndCard();
    ui::BeginCard("CAMERA");
    changed |= ui::Switch("No camera bob", &s.noBob);
    changed |= ui::Switch("No camera sway", &s.noSway);
    changed |= ui::Switch("No weapon sway", &s.stillHands);
    changed |= ui::Switch("No screen effects", &s.noEffects);
    ui::Hint(entities::EffectsWork() ? "No blur and colors from drugs, hits and the like." : "The screen effects were not found, so they stay.");
    ui::EndCard();
    ui::BeginCard("VEHICLE");
    changed |= ui::Switch("Indestructible", &s.toughVehicle);
    ui::Hint(entities::ToughVehicleWorks() ? "The one you sit in takes no damage. What is already broken stays broken." : "The game's vehicles are not built as expected, so this does nothing.");
    ui::EndCard();
    ui::EndCards();
    if (changed) {
        cheats::Apply();
        g_cheatsDirty = true;
    }
}

static void ItemsPage() {
    cheats::Settings& s = cheats::settings;
    bool changed = false;
    ui::BeginCards();
    ui::BeginCard("MONEY AND PERKS");
    changed |= ui::Switch("Infinite money", &s.money);
    changed |= ui::Switch("Infinite perk points", &s.perks);
    changed |= ui::Switch("Unlock all shop items", &s.shop);
    ui::Hint("These end up in your save game. Silver bars, add-ons and Ubisoft Club items are not touched.");
    ui::EndCard();
    ui::BeginCard("CRAFTING");
    changed |= ui::Switch("No crafting requirement", &s.crafting);
    changed |= ui::Switch("Infinite components", &s.components);
    changed |= ui::Switch("Infinite homeopathics", &s.potions);
    ui::Hint("Infinite means that they are not used up. You need one of each first, except with no crafting requirement.");
    ui::EndCard();
    if (s.AnyItem()) CheatsStatus(ClassicsBroken());
    ui::NextColumn();
    ui::BeginCard("TIME");
    changed |= ui::Switch("Slow motion", &s.slow);
    if (s.slow) changed |= ui::Slider("Speed", &s.slowSpeed, 0.1f, 0.9f, "%.2fx");
    if (ui::Button("Add 30 seconds to the countdown", true, -1)) entities::AddTime(30);
    ui::Hint("For missions against the clock. Press it while the countdown runs.");
    ui::EndCard();
    ui::BeginCard("FISHING");
    changed |= ui::Switch("Line won't break", &s.line);
    ui::EndCard();
    ui::EndCards();
    if (changed) {
        cheats::Apply();
        g_cheatsDirty = true;
    }
}

static void EspPage() {
    static const char* const kStyles[] = {"Off", "Full", "Corners"};
    GroupTabs([](const visuals::Style& g) { return g.boxStyle || g.skeleton || g.Around(); }, [](visuals::Style& to, const visuals::Style& from) {
        to.boxStyle = from.boxStyle;
        to.skeleton = from.skeleton;
        to.boxWidth = from.boxWidth;
        to.boneWidth = from.boneWidth;
        to.barWidth = from.barWidth;
        std::copy(std::begin(from.spots), std::end(from.spots), std::begin(to.spots));
    });
    visuals::Style& g = visuals::settings.groups[g_group];
    bool people = g_group < visuals::kAnimals;
    ui::BeginCards();
    ui::BeginCard("ESP");
    g_visualsDirty |= ui::Choice("Box", &g.boxStyle, kStyles, 3);
    if (people) g_visualsDirty |= ui::Switch("Skeleton", &g.skeleton);
    g_visualsDirty |= ui::Color("Box color", g.box);
    if (people) g_visualsDirty |= ui::Color("Skeleton color", g.bones);
    g_visualsDirty |= ui::Slider("Box thickness", &g.boxWidth, 1, 10, "%.1f");
    if (people) g_visualsDirty |= ui::Slider("Skeleton thickness", &g.boneWidth, 1, 10, "%.1f");
    ui::EndCard();
    ui::BeginCard("AROUND THE BOX");
    g_visualsDirty |= ui::Switch("Health bar", &g.spots[visuals::kHealthBar].on);
    g_visualsDirty |= ui::Switch("Health", &g.spots[visuals::kHealthNumber].on);
    if (people) g_visualsDirty |= ui::Switch("Weapon name", &g.spots[visuals::kWeaponName].on);
    g_visualsDirty |= ui::Switch("Distance", &g.spots[visuals::kDistance].on);
    g_visualsDirty |= ui::Color("Text color", g.text);
    g_visualsDirty |= ui::Slider("Bar thickness", &g.barWidth, 1, 12, "%.0f");
    ui::Hint("Drag them to their places in the preview.");
    ui::EndCard();
    ui::NextColumn();
    AllGroupsCard(false);
    ShowPreview(g_group);
    StatusCard();
    ui::EndCards();
}

// The mark at the end of a tracer.
static void TracerMarkCards() {
    tracermark::Settings& s = tracermark::settings;
    static const char* const kShapes[tracermark::kShapes] = {"X", "Cross", "T-shape", "Ring", "Dot", "Your drawing"};
    const bool drawn = s.shape == tracermark::kDrawing;
    bool changed = false;
    ui::BeginCards();
    ui::BeginCard("TRACER HITMARKER");
    changed |= ui::Switch("Enabled", &s.on);
    changed |= ui::Choice("Shape", &s.shape, kShapes, tracermark::kShapes);
    changed |= ui::Color("Color", s.color);
    changed |= ui::Slider("Opacity", &s.opacity, 0.1f, 1, "%.2f");
    if (!drawn) changed |= ui::Switch("Glow", &s.glow);
    ui::Hint(visuals::settings.tracers.Any() ? "Where a tracer hits a person, an animal or anything else with health." : "Turn on tracers first. It is where they hit a person, an animal or anything else with health.");
    ui::EndCard();
    ui::BeginCard("TRACER HITMARKER SIZE");
    if (drawn) {
        changed |= ui::Slider("Size of a square", &s.square, 1, 4, "%.0f px");
    } else if (s.shape != tracermark::kDot) {
        if (s.shape != tracermark::kRing) changed |= ui::Slider("Length", &s.length, 1, 40, "%.0f px");
        changed |= ui::Slider("Gap", &s.gap, 0, 24, "%.0f px");
        changed |= ui::Slider("Thickness", &s.thickness, 0.5f, 10, "%.1f px");
        changed |= ui::Switch("Dot in the middle", &s.dot);
    }
    if (s.shape == tracermark::kDot || (!drawn && s.dot)) changed |= ui::Slider("Radius of the dot", &s.dotRadius, 1, 12, "%.0f px");
    changed |= ui::Slider("Black outline", &s.outline, 0, 4, "%.0f px");
    if (ui::Button("Reset look")) {
        tracermark::Reset();
        changed = true;
    }
    ui::EndCard();
    if (s.shape != tracermark::kRing && s.shape != tracermark::kDot) {
        ui::BeginCard("TRACER HITMARKER ROTATION");
        changed |= ui::Switch("Enabled##turns", &s.turns);
        if (s.turns) changed |= ui::Slider("Degrees per second", &s.speed, -360, 360, "%.0f");
        ui::EndCard();
    }
    ui::BeginCard("TRACER HITMARKER TIME");
    changed |= ui::Switch("Its own time", &s.ownTime);
    if (s.ownTime) {
        changed |= ui::Slider("Stay for", &s.show, 0, 10, "%.1f s");
        changed |= ui::Slider("Fade out over", &s.fade, 0, 5, "%.1f s");
    } else {
        ui::Hint("Goes away together with the tracer.");
    }
    ui::EndCard();
    ui::NextColumn();
    ui::BeginCard("PREVIEW");
    ImGui::Dummy(ImVec2(0, ui::Px(4)));
    tracermark::Preview();
    ui::EndCard();
    if (drawn) {
        ui::BeginCard("DRAW THE TRACER HITMARKER");
        ui::Hint("Left button: draw. Right button: erase.");
        changed |= tracermark::Canvas();
        ImGui::Dummy(ImVec2(0, ui::Px(4)));
        ImGui::BeginDisabled(!s.drawing.CanUndo());
        if (ui::Button("Undo / redo")) s.drawing.Undo(), changed = true;
        ImGui::EndDisabled();
        ImGui::SameLine();
        if (ui::Button("Clear")) s.drawing.Clear(), changed = true;
        ImGui::SameLine();
        if (ui::Button("From Hits")) s.drawing.Replace(hitmarker::settings.drawing.cells), changed = true;
        ui::EndCard();
    }
    ui::EndCards();
    if (changed) g_tracermarkDirty = true;
}

static int g_tracersTab;  // 1: the hitmarker

// Some pages have tabs that hold different cards.
static void OpenTab(const char* page, const char* card) {
    if (!strcmp(page, "Tracers")) g_tracersTab = strstr(card, "TRACER HITMARKER") != nullptr;
    if (!strcmp(page, "Hits")) g_hitsTab = !strcmp(card, "LIGHTNING") || !strcmp(card, "BLOOD SPLATTER") || !strcmp(card, "KILL EFFECTS");
    if (!strcmp(page, "View")) g_viewTab = strstr(card, "HUD") ? 1 : !strcmp(card, "MENU") || !strcmp(card, "WATERMARK") || !strcmp(card, "SPEED") || !strncmp(card, "THEME ", 6) ? 2 : 0;
}

static void TracersPage() {
    visuals::Tracers& t = visuals::settings.tracers;
    static const char* const kTabs[] = {"Tracers", "Hitmarker"};
    const bool marked[] = {t.Any() || visuals::settings.throws.Any(), tracermark::settings.on};
    ui::Tabs(kTabs, marked, 2, &g_tracersTab);
    if (g_tracersTab) return TracerMarkCards();
    ui::BeginCards();
    ui::BeginCard("YOUR SHOTS");
    g_visualsDirty |= ui::Switch("Enabled", &t.mine);
    g_visualsDirty |= ui::Color("Color", t.mineColor);
    ui::EndCard();
    ui::BeginCard("EVERYBODY ELSE'S SHOTS");
    g_visualsDirty |= ui::Switch("Enabled##others", &t.others);
    g_visualsDirty |= ui::Color("Color##others", t.othersColor);
    ui::EndCard();
    ui::BeginCard("PENETRATIONS");
    g_visualsDirty |= ui::Switch("Enabled##holes", &t.holes);
    g_visualsDirty |= ui::Color("Color##holes", t.holeColor);
    g_visualsDirty |= ui::Slider("Box size", &t.holeSize, 2, 100, "%.0f cm", true);
    g_visualsDirty |= ui::Slider("Thickness##holes", &t.holeWidth, 0.5f, 10, "%.1f");
    ui::Hint("A small box on every surface that a bullet with a tracer went through.");
    ui::EndCard();
    ui::NextColumn();
    visuals::Throws& w = visuals::settings.throws;
    ui::BeginCard("THROW PREDICTION");
    g_visualsDirty |= ui::Switch("Enabled##predict", &w.predict);
    g_visualsDirty |= ui::Color("Path", w.pathColor);
    g_visualsDirty |= ui::Color("When it hits somebody", w.hitColor);
    g_visualsDirty |= ui::Slider("Thickness##predict", &w.pathWidth, 0.5f, 10, "%.1f");
    ui::Hint("While you aim dynamite, a grenade or a knife: its way to the first thing it hits.");
    ui::EndCard();
    ui::BeginCard("THROW TRACERS");
    g_visualsDirty |= ui::Switch("Yours", &w.mine);
    g_visualsDirty |= ui::Color("Color##yourthrows", w.mineColor);
    g_visualsDirty |= ui::Switch("Everybody else's", &w.others);
    g_visualsDirty |= ui::Color("Color##otherthrows", w.othersColor);
    g_visualsDirty |= ui::Slider("Thickness##throws", &w.width, 0.5f, 10, "%.1f");
    ui::EndCard();
    ui::BeginCard("LOOK");
    g_visualsDirty |= ui::Switch("Hit only", &t.hitsOnly);
    ui::Hint("Shows only bullets that hit a person, an animal or anything else with health.");
    g_visualsDirty |= ui::Slider("Stay for", &t.show, 0, 10, "%.1f s");
    g_visualsDirty |= ui::Slider("Fade out over", &t.fade, 0, 5, "%.1f s");
    g_visualsDirty |= ui::Slider("Tracer thickness", &t.width, 0.5f, 10, "%.1f");
    g_visualsDirty |= ui::Switch("Show through walls", &t.throughWalls);
    ui::Hint("The times are for shots and throws. The time starts when a shot hits something, or a thrown thing is gone or lies still.");
    ui::EndCard();
    if (t.Any() || w.Any()) {
        ui::BeginCard("STATUS");
        entities::State state = entities::Status();
        if (state == entities::State::kWrongVersion)
            ImGui::TextWrapped("This version of the game is different from the one IceWare knows, so it can't find the bullets in it.");
        else if (w.Any() && !entities::ThrowsWork())
            ImGui::TextWrapped("Reading what is thrown did not work as expected, so some of it is off until the next start. Details are in FarCry5Trainer.log.");
        else if (t.Any() && !entities::TracersWork())
            ImGui::TextWrapped("Reading the bullets did not work as expected, so tracers are off until the next start. Details are in FarCry5Trainer.log.");
        else if (state != entities::State::kRunning) ui::Hint("Starting...");
        else if (!visuals::LastFrame().camera) ui::Hint("Waiting for the game to draw the world.");
        else ui::Hint("Ready. Flames have no tracers.");
        ui::EndCard();
    }
    ui::EndCards();
}

// ---------------------------------------------------------------- the watermark

void DrawWatermark() {
    // The frames of half a second are counted, so that the number stays readable.
    static float shown, seconds;
    static int frames;
    float step = ImGui::GetIO().DeltaTime;
    if (step > 1) {  // it was not drawn for a while
        shown = seconds = 0;
        frames = 0;
    } else {
        seconds += step;
        frames++;
    }
    if (frames && (seconds >= 0.5f || shown == 0)) shown = float(frames) / std::max(seconds, 0.0001f);
    if (seconds >= 0.5f) {
        seconds = 0;
        frames = 0;
    }
    SYSTEMTIME now;
    GetLocalTime(&now);
    char fps[32], time[32];
    snprintf(fps, sizeof(fps), "%.0f FPS", shown);
    snprintf(time, sizeof(time), "%02d:%02d:%02d", now.wHour, now.wMinute, now.wSecond);
    if (ui::Original()) {
        char took[32];
        snprintf(took, sizeof(took), "%.1f MS", shown > 0 ? 1000 / shown : 0.0f);
        const char* const parts[] = {fps, took, time, account::Name()[0] ? account::Name() : "Far Cry 5"};
        return ui::Watermark("IW", parts, 4, account::Picture());
    }
    const char* const parts[] = {fps, time};
    ui::Watermark("IceWare", parts, 2);
}

// ---------------------------------------------------------------- textures

// A list of the pictures in the folder. Returns true when another one was chosen.
static bool ImageChoice(std::string& file, const std::vector<std::string>& images) {
    bool changed = false;
    if (ui::BeginList("##image", file.empty() ? "The game's own" : file.c_str())) {
        if (ui::ListItem("The game's own", file.empty())) file.clear(), changed = true;
        for (const std::string& n : images)
            if (ui::ListItem(n.c_str(), n == file)) file = n, changed = true;
        ui::EndList();
    }
    return changed;
}

static void TexturesPage() {
    static bool waiting = false, asked = false;
    const std::vector<std::string> images = textures::Images();

    ui::BeginCard("CHANGE A TEXTURE");
    if (waiting) {
        ImGui::TextWrapped("Click the surface you want to change, outside this window. The game stops for a moment.");
        if (ui::Button("Cancel")) waiting = false;
        else if (ImGui::IsMouseClicked(0) && !ImGui::GetIO().WantCaptureMouse) {
            const ImVec2 p = ImGui::GetIO().MousePos, size = ImGui::GetIO().DisplaySize;
            capture::StartTextures(p.x / size.x, p.y / size.y);
            waiting = false;
            asked = true;
        }
    } else if (capture::Busy() || textures::Looking()) {
        ImGui::TextUnformatted("Looking at that surface...");
    } else {
        if (ui::Button("Click a surface", true, -1)) waiting = true;
        ui::Hint("%s", images.empty() ? "First put pictures (PNG, JPG and others) into the textures folder. They show up here at once."
                                      : "Then choose a picture for its texture. The first ones are the most likely, bumps and gloss come last.");
        if (asked && textures::Picks().empty()) ImGui::TextWrapped("Nothing there can be replaced. The ground and water are built in other ways, and the sky is on the Skybox page.");
        ImGui::Dummy(ImVec2(0, ui::Px(4)));
        const float side = ui::Px(72);
        for (const textures::Found& t : textures::Picks()) {
            ImGui::PushID(int(t.hash));
            ImGui::PushID(int(t.hash >> 32));
            const ImVec2 at = ImGui::GetCursorScreenPos();
            const float scale = side / float(std::max(t.width, t.height));
            const ImVec2 size(float(t.width) * scale, float(t.height) * scale), corner(at.x + (side - size.x) / 2, at.y + (side - size.y) / 2);
            if (t.small) ImGui::GetWindowDrawList()->AddImage(ImTextureID(uintptr_t(t.small)), corner, ImVec2(corner.x + size.x, corner.y + size.y));
            ImGui::GetWindowDrawList()->AddRect(at, ImVec2(at.x + side, at.y + side), ImGui::GetColorU32(ImGuiCol_Border));
            ImGui::Dummy(ImVec2(side, side));
            ImGui::SameLine(0, ui::Px(12));
            ImGui::BeginGroup();
            ImGui::TextUnformatted(t.name.empty() ? "Texture" : t.name.c_str());
            ui::Hint("%u x %u, %s", t.width, t.height, t.color ? "colors" : "other data, such as bumps");
            const float save = ui::Px(110);
            ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x - save - ui::Px(8));
            std::string file = textures::ImageOf(t.hash);
            if (ImageChoice(file, images)) textures::SetImage(t.hash, t.width, t.height, file);
            ImGui::SameLine(0, ui::Px(8));
            if (ui::Button("Save as PNG", false, save)) textures::SaveOriginal(t.hash);
            ImGui::EndGroup();
            ImGui::PopID();
            ImGui::PopID();
            ImGui::Dummy(ImVec2(0, ui::Px(4)));
        }
        const std::string told = textures::Told();
        if (!told.empty()) ui::Hint("%s", told.c_str());
    }
    ui::EndCard();

    ui::BeginCard("REPLACED");
    bool on = textures::On();
    if (ui::Switch("Show my pictures", &on)) textures::SetOn(on);
    const std::vector<textures::Rule> rules = textures::Rules();
    if (rules.empty()) ui::Hint("%s", "Nothing yet.");
    for (const textures::Rule& t : rules) {
        ImGui::PushID(int(t.hash));
        ImGui::PushID(int(t.hash >> 32));
        const float remove = ui::Px(80), room = ImGui::GetContentRegionAvail().x;
        ImGui::SetNextItemWidth(std::floor(room * 0.45f));
        std::string file = t.file;
        if (ImageChoice(file, images)) textures::SetImage(t.hash, t.width, t.height, file);
        ImGui::SameLine(0, ui::Px(10));
        ImGui::AlignTextToFramePadding();
        ImGui::TextDisabled("%u x %u, %s", t.width, t.height, !t.found ? "can't read the picture" : t.seen ? "in use" : "not seen yet");
        ImGui::SameLine();
        ImGui::SetCursorPosX(ImGui::GetCursorPosX() + std::max(0.0f, ImGui::GetContentRegionAvail().x - remove));
        if (ui::Button("Remove", false, remove)) textures::SetImage(t.hash, 0, 0, "");
        ImGui::PopID();
        ImGui::PopID();
    }
    ImGui::Dummy(ImVec2(0, ui::Px(4)));
    if (ui::Button("Open the folder")) textures::OpenFolder();
    ui::Hint("%s", "A picture that you save again in an editor changes in the game at once. Everything that shares the texture changes with it.");
    ui::EndCard();
}

// ---------------------------------------------------------------- skybox

static void SkyPage() {
    if (ShadersMissing()) return;
    sky::Settings& s = sky::settings;
    bool changed = false;
    ui::BeginCards();
    ui::BeginCard("SKYBOX");
    changed |= ui::Switch("Use my picture", &s.on);
    std::vector<std::string> images = sky::Images();
    const bool none = images.empty();
    if (std::find(images.begin(), images.end(), s.file) == images.end()) images.insert(images.begin(), s.file);
    std::vector<const char*> names;
    int chosen = 0;
    for (const std::string& n : images) {
        if (n == s.file) chosen = int(names.size());
        names.push_back(n.empty() ? "Choose one" : n.c_str());
    }
    if (ui::Choice("Picture", &chosen, names.data(), int(names.size()))) {
        s.file = images[size_t(chosen)];
        s.on = changed = true;
    }
    ImGui::Dummy(ImVec2(0, ui::Px(4)));
    if (ui::Button("Open the folder")) sky::OpenFolder();
    const std::string told = sky::Told();
    if (s.on && !told.empty()) ui::Hint("%s", told.c_str());
    else if (none) ui::Hint("%s", "Put a panorama into the sky folder. It shows up here at once.");
    ui::EndCard();
    ui::BeginCard("LOOK");
    changed |= ui::Slider("Turn", &s.turn, 0, 360, "%.0f\xC2\xB0");
    changed |= ui::Slider("Tilt", &s.tilt, -180, 180, "%.0f\xC2\xB0");
    changed |= ui::Slider("Brightness", &s.brightness, 0.05f, 10, "%.2f", true);
    changed |= ui::Switch("Darker at night", &s.daylight);
    ui::Hint("%s", s.daylight ? "Your picture is as bright as the game's sky would be at that time." : "Your picture always has the same brightness.");
    ui::EndCard();
    ui::BeginCard("ROTATION");
    changed |= ui::Switch("Rotate by itself", &s.rotates);
    if (s.rotates) {
        static const char* const ways[] = {"To the right", "To the left", "Up", "Down"};
        changed |= ui::Choice("Direction", &s.way, ways, 4);
        changed |= ui::Slider("Speed", &s.speed, 0.1f, 90, "%.1f\xC2\xB0/s", true);
        const float minutes = 6 / s.speed;
        if (minutes >= 1) ui::Hint("Once around in %.0f minutes.", minutes);
        else ui::Hint("Once around in %.0f seconds.", minutes * 60);
    }
    ui::EndCard();
    ui::NextColumn();
    ui::BeginCard("KEEP FROM THE GAME");
    changed |= ui::Switch("Sun, moon and glow", &s.sun);
    changed |= ui::Switch("Clouds", &s.clouds);
    ui::Hint("%s", "Without the glow, the flares of other lights are gone too. The light on the world stays the game's own, see the Lighting page.");
    ui::EndCard();
    ui::BeginCard("WHICH FILES WORK");
    ImGui::TextWrapped("A 360 degree panorama, twice as wide as high, for example 4096 x 2048 or 8192 x 4096.");
    ui::Hint("%s", "Also called equirectangular or HDRI. JPG, PNG, HDR and EXR files work.\n\nA panorama of only the upper half works too (four times as wide as high), and so do the six sides of a cube in the shape of a cross.");
    ui::EndCard();
    ui::EndCards();
    if (changed) g_skyDirty = true;
}

// ---------------------------------------------------------------- model

// The model from the front with its joints, which can be dragged. Only for one whose bones were made here.
static void BonesCard() {
    using rigger::Marks;
    static Marks marks;
    static rigger::Outline outline;
    enum { kNone = -1, kCenter = 2, kAll };
    static int side = kNone, held;  // the joint that is being dragged: left, right, in the center, or all together
    static Marks before;            // when that began
    static ImVec2 from;
    static bool both = true;
    static DWORD changed;          // what was changed stays until the model was read again
    Marks read;
    if (side < 0) {
        static rigger::Outline now;
        const bool has = avatar::HasMarks(read, now), waited = GetTickCount() - changed > 5000;
        bool same = has && read.own == marks.own && read.tip == marks.tip && read.turn == marks.turn;
        for (int s = 0; same && marks.own && s < 2; s++)
            for (int i = 0; i < Marks::kCount; i++) same = same && std::fabs(read.sides[s][i].x - marks.sides[s][i].x) + std::fabs(read.sides[s][i].z - marks.sides[s][i].z) < .001f;
        for (int i = 0; same && marks.own && i < Marks::kMiddles; i++) same = std::fabs(read.middle[i].x - marks.middle[i].x) + std::fabs(read.middle[i].z - marks.middle[i].z) < .001f;
        if (!has && waited) return;
        if (has && (same || waited)) { marks = read; outline = now; }
    }
    ui::BeginCard("BONES");
    ImGui::TextWrapped("This model had no usable bones, so IceWare made some. Drag the dots to its joints if something bends in the wrong place. Drag beside them to move all at once.");
    // From the front, like the preview: its right side is on the left.
    const float wide = ImGui::GetContentRegionAvail().x, high = std::min(wide, ui::Px(300));
    const ImVec2 at = ImGui::GetCursorScreenPos();
    ImGui::InvisibleButton("##bones", ImVec2(wide, high));
    const bool pressed = ImGui::IsItemActivated(), active = ImGui::IsItemActive();
    float most = .3f;
    for (const auto& r : outline.runs) most = std::max(most, std::max(-r.from, r.to));
    const float scale = std::min(high * .97f, wide / 2 / most * .97f);
    auto place = [&](const rigger::Point& p) { return ImVec2(at.x + wide / 2 - p.x * scale, at.y + high / 2 - (p.z - .5f) * scale); };
    ImDrawList* d = ImGui::GetWindowDrawList();
    d->AddRectFilled(at, ImVec2(at.x + wide, at.y + high), ui::palette.picture, ui::Round(6));
    for (const auto& r : outline.runs) d->AddRectFilled(place({r.to, r.z + outline.cell}), place({r.from, r.z}), ui::palette.shape);
    const ImVec2 mouse = ImGui::GetIO().MousePos;
    if (pressed) {
        float least = ui::Px(14) * ui::Px(14);
        auto near_ = [&](const rigger::Point& mark, int s, int i) {
            const ImVec2 p = place(mark);
            const float away = (p.x - mouse.x) * (p.x - mouse.x) + (p.y - mouse.y) * (p.y - mouse.y);
            if (away < least) { least = away; side = s; held = i; }
        };
        side = kAll;
        for (int i = 0; i < Marks::kMiddles; i++) near_(marks.middle[i], kCenter, i);
        for (int s = 0; s < 2; s++) for (int i = 0; i < Marks::kCount; i++) near_(marks.sides[s][i], s, i);
        before = marks;
        from = mouse;
    }
    if (side >= 0 && active) {
        const float x = (from.x - mouse.x) / scale, z = (from.y - mouse.y) / scale;
        auto move = [&](const rigger::Point& p, float dx) { return rigger::Point{std::clamp(p.x + dx, -most, most), std::clamp(p.z + z, .0f, 1.0f)}; };
        for (int s = 0; s < 2; s++)
            for (int i = 0; i < Marks::kCount; i++) {
                const bool neck = i == Marks::kNeck, this_ = i == held && side < kCenter;  // the neck is in both sides
                if (side == kAll || (this_ && (s == side || neck))) marks.sides[s][i] = move(before.sides[s][i], x);
                else if (this_ && both) marks.sides[s][i] = move(before.sides[s][i], -x);
            }
        for (int i = 0; i < Marks::kMiddles; i++)
            if (side == kAll || (side == kCenter && i == held)) marks.middle[i] = move(before.middle[i], x);
    }
    auto send = [&] { avatar::SetMarks(marks); changed = GetTickCount(); };
    if (side >= 0 && !active) {
        side = kNone;
        if (std::fabs(mouse.x - from.x) + std::fabs(mouse.y - from.y) > 1) { marks.own = true; send(); }  // else it was only a click
    }
    const ImU32 line = IM_COL32(255, 255, 255, 150);
    auto connect = [&](const rigger::Point& a, const rigger::Point& b) { d->AddLine(place(a), place(b), line, ui::Px(1.5f)); };
    auto dot = [&](const rigger::Point& p, bool on) { d->AddCircleFilled(place(p), ui::Px(on ? 6.0f : 4.5f), on ? ui::palette.text : ui::palette.accent); };
    connect(marks.sides[0][Marks::kNeck], marks.middle[Marks::kChest]);
    connect(marks.middle[Marks::kChest], marks.middle[Marks::kPelvis]);
    for (int s = 0; s < 2; s++) {
        const rigger::Point* p = marks.sides[s];
        connect(marks.middle[Marks::kPelvis], p[Marks::kHip]);
        for (auto [a, b] : {std::pair{Marks::kNeck, Marks::kShoulder}, {Marks::kShoulder, Marks::kElbow}, {Marks::kElbow, Marks::kWrist}, {Marks::kHip, Marks::kKnee}, {Marks::kKnee, Marks::kAnkle}})
            connect(p[a], p[b]);
        for (int i = 0; i < Marks::kCount; i++) {
            dot(p[i], side == kAll || (side >= 0 && side < kCenter && i == held && (s == side || both || i == Marks::kNeck)));
        }
    }
    for (int i = 0; i < Marks::kMiddles; i++) dot(marks.middle[i], side == kAll || (side == kCenter && i == held));
    ui::Switch("Move both sides", &both);
    ui::Hint("%s", "Seen from the front. Only use these if the model looks to the wrong side or stands on its head.");
    const float half = (wide - ui::Px(6)) / 2;
    if (ui::Button("Turn", false, half)) { marks.turn = (marks.turn + 1) & 3; marks.own = false; send(); }
    ImGui::SameLine(0, ui::Px(6));
    if (ui::Button("Upside down", false, half)) { marks.tip = (marks.tip + 1) & 3; marks.own = false; send(); }
    if ((marks.own || marks.tip || marks.turn) && ui::Button("Start over", false, wide)) { marks = Marks{}; send(); }
    ui::EndCard();
}

static void ModelPage() {
    avatar::Settings& s = avatar::settings;
    bool changed = false;
    g_previewModel = !s.file.empty();
    ui::BeginCards();
    ui::BeginCard("PLAYER MODEL");
    changed |= ui::Switch("Use my model", &s.on);
    std::vector<std::string> files = avatar::Files();
    const bool none = files.empty();
    if (std::find(files.begin(), files.end(), s.file) == files.end()) files.insert(files.begin(), s.file);
    std::vector<const char*> names;
    int chosen = 0;
    for (const std::string& n : files) {
        if (n == s.file) chosen = int(names.size());
        names.push_back(n.empty() ? "Choose one" : n.c_str());
    }
    if (ui::Choice("Model", &chosen, names.data(), int(names.size())) && !files[size_t(chosen)].empty()) {
        s.file = files[size_t(chosen)];
        s.on = changed = true;
    }
    ImGui::Dummy(ImVec2(0, ui::Px(4)));
    if (ui::Button("Open the folder")) avatar::OpenFolder();
    const std::string told = avatar::Told();
    if (s.on && !s.file.empty() && !told.empty()) ui::Hint("%s", told.c_str());
    else if (none) ui::Hint("%s", "Put a model into the models folder. It shows up here at once.");
    if (!entities::BodyWorks() && entities::Status() == entities::State::kRunning) ui::Hint("%s", "The game's body could not be found, so this does not work now.");
    else if (s.on && !cheats::settings.third) {
        ImGui::TextWrapped(s.arms ? "In first person you see its arms. All of it is in third person." : "You only see it in third person.");
        if (ui::Button("Turn on third person")) cheats::ToggleThird();
    }
    ui::EndCard();
    ui::BeginCard("FIT");
    changed |= ui::Slider("Size", &s.size, 0.3f, 3, "%.2f", true);
    changed |= ui::Slider("Height", &s.height, -1, 1, "%.2f m");
    changed |= ui::Slider("Brightness", &s.brightness, 0.1f, 3, "%.2f", true);
    changed |= ui::Switch("Arms in first person", &s.arms);
    changed |= ui::Switch("Hands on the weapon", &s.hands);
    changed |= ui::Switch("Close the fingers", &s.curl);
    ui::Hint("%s", "It is as tall as the game's body when the size is 1. The spinbot turns it too.");
    ui::EndCard();
    ui::NextColumn();
    if (s.on && !s.file.empty()) BonesCard();
    ui::BeginCard("WHICH FILES WORK");
    ImGui::TextWrapped("A character as FBX, GLB, GLTF, VRM or OBJ file, with or without bones.");
    ui::Hint("%s", "Characters from Mixamo and VRoid work right away, and most others with usual names for their bones. Textures can be inside of the file or in the same folder.\n\nWithout bones, IceWare makes them. The model has to stand upright with its arms away from the body.");
    ui::EndCard();
    ui::EndCards();
    if (changed) g_modelDirty = true;
}

// ---------------------------------------------------------------- configs

static void ConfigsPage() {
    static std::string name, sure;  // sure: the config whose Delete or Save over was pressed once
    static bool replace;            // which of the two
    static std::string told;
    static bool world = true, rest = true;
    static DWORD looked;
    static std::vector<std::string> list;
    if (list.empty() || GetTickCount() - looked > 1000) {  // files can also be put there by hand
        list = configs::List();
        looked = GetTickCount();
    }
    auto done = [&](const std::string& text) { told = text; sure.clear(); looked = GetTickCount() - 2000; };

    ui::BeginCard("SAVE");
    std::string typed;
    ImGui::Dummy(ImVec2(0, ui::Px(3)));
    if (NameBox("##name", "A name, such as red night", name, typed)) name = typed;
    ImGui::Dummy(ImVec2(0, ui::Px(4)));
    const std::string clean = configs::Clean(name);
    const bool taken = std::find_if(list.begin(), list.end(), [&](const std::string& n) { return !_stricmp(n.c_str(), clean.c_str()); }) != list.end();
    ImGui::BeginDisabled(clean.empty() || taken);
    if (ui::Button("Save my colors", true, -1)) {
        const bool saved = configs::Save(clean);
        done(saved ? "Saved " + clean + "." : "Windows did not let IceWare write the file.");
        if (saved) name.clear();
    }
    ImGui::EndDisabled();
    ui::Hint("%s", taken ? "There is one with this name. Use Save over below to replace it."
                         : "Saves every color in this menu, the rainbow fades, and the recolors with their strength and brightness.");
    ui::EndCard();

    ui::BeginCard("LOAD");
    ui::Switch("World recolors", &world);
    ui::Switch("Chams, ESP, tracers and crosshair colors", &rest);
    ImGui::Spacing();
    if (list.empty()) ui::Hint("%s", "Nothing saved yet.");
    for (const std::string& n : list) {
        ImGui::PushID(n.c_str());
        const bool asks = sure == n;
        const float gap = ui::Px(6), wide = ui::Px(92), small = ui::Px(72), all = small * 2 + wide + gap * 2;
        const ImVec2 at = ImGui::GetCursorScreenPos();
        const float room = ImGui::GetContentRegionAvail().x - all - ui::Px(10);
        ImGui::AlignTextToFramePadding();
        ImGui::PushClipRect(at, ImVec2(at.x + room, at.y + ImGui::GetFrameHeight()), true);
        ImGui::TextUnformatted(n.c_str());
        ImGui::PopClipRect();
        ImGui::SameLine();
        ImGui::SetCursorScreenPos(ImVec2(at.x + room + ui::Px(10), at.y));
        ImGui::BeginDisabled(!world && !rest);
        if (ui::Button("Load", true, small)) done(configs::Open(n, world, rest) ? "Loaded " + n + "." : n + " is not a config of IceWare.");
        ImGui::EndDisabled();
        ImGui::SameLine(0, gap);
        if (ui::Button(asks && replace ? "Sure?###over" : "Save over###over", false, wide)) {
            if (asks && replace) done(configs::Save(n) ? "Saved " + n + "." : "Windows did not let IceWare write the file.");
            else sure = n, replace = true;
        }
        ImGui::SameLine(0, gap);
        if (ui::Button(asks && !replace ? "Sure?###delete" : "Delete###delete", false, small)) {
            if (asks && !replace) done(configs::Delete(n) ? "Deleted " + n + "." : "Windows did not let IceWare delete the file.");
            else sure = n, replace = false;
        }
        ImGui::PopID();
        ImGui::Dummy(ImVec2(0, ui::Px(2)));
    }
    ImGui::Dummy(ImVec2(0, ui::Px(4)));
    if (configs::CanUndo()) {
        if (ui::Button("Undo the last load")) { configs::Undo(); done("Your colors from before are back."); }
        ImGui::SameLine();
    }
    if (ui::Button("Open the folder")) configs::OpenFolder();
    if (!told.empty()) ui::Hint("%s", told.c_str());
    ui::Hint("%s", "Each config is one file. To share one, send it to a friend, who puts it into the configs folder beside the DLL.");
    ui::EndCard();
}

// ---------------------------------------------------------------- the window

// Save and a list of the configs, at the top of the Original theme. True when there is none to save to yet, so that the page for it opens.
static bool ConfigBar() {
    static std::vector<std::string> list;
    static std::string chosen;
    static const char* told = "";
    static DWORD looked, toldAt;
    if (list.empty() || GetTickCount() - looked > 1000) {
        list = configs::List();
        looked = GetTickCount();
        if (std::find(list.begin(), list.end(), chosen) == list.end()) chosen.clear();
    }
    bool open = false;
    const bool fresh = told[0] && GetTickCount() - toldAt < 1500;
    char label[48];
    snprintf(label, sizeof(label), "%s###save", fresh ? told : "Save");
    if (ui::BarButton(label, true)) {
        if (chosen.empty()) open = true;
        else told = configs::Save(chosen) ? "Saved" : "Failed", toldAt = GetTickCount();
    }
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", chosen.empty() ? "Opens the page to save your colors as a new config" : ("Saves your colors to " + chosen).c_str());
    ImGui::SameLine(0, ui::Px(14));
    ImGui::SetNextItemWidth(ui::Px(230));
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(ui::Px(13), (ui::Px(34) - ImGui::GetFontSize()) / 2));
    const bool shown = ui::BeginList("##config", chosen.empty() ? "Your colors" : chosen.c_str());
    ImGui::PopStyleVar(shown ? 0 : 1);
    if (shown) {
        if (list.empty()) ui::Hint("Nothing saved yet.");
        for (const std::string& n : list)
            if (ui::ListItem(n.c_str(), n == chosen) && configs::Open(n, true, true)) chosen = n;
        ui::EndList();
        ImGui::PopStyleVar();
    }
    ImGui::SameLine();
    return open;
}

// What is on, for the lower end of the window of ClaudeWare. A click goes to its switch.
struct OnNow { const char *name, *page, *card, *row; bool (*on)(); };
static const OnNow* OnNowRow(float room) {
#define SWITCH(name, page, card, row, setting) {name, page, card, row, [] { return bool(setting); }}
    static const OnNow kAll[] = {
        SWITCH("Aimbot", "Aim", "AIMBOT", "Mode", cheats::settings.aimMode),
        SWITCH("Autoshoot", "Aim", "AUTOSHOOT", nullptr, cheats::settings.aimShoot),
        SWITCH("Magic bullet", "Aim", "MAGIC BULLET", nullptr, cheats::settings.aimMagic),
        SWITCH("Kill-aura", "Aim", "KILL-AURA", nullptr, cheats::settings.aura),
        SWITCH("Autowall", "Aim", "AUTOWALL", nullptr, cheats::settings.aimWall),
        SWITCH("Spinbot", "Spinbot", "SPINBOT YAW", "Mode", cheats::settings.Spins()),
        SWITCH("NoClip", "Travel", "NOCLIP", nullptr, cheats::settings.noclip),
        SWITCH("God mode", "Player", "BODY", "God mode", cheats::settings.god),
        SWITCH("Ammo", "Player", "WEAPONS", "Infinite ammo", cheats::settings.ammo),
        SWITCH("Stealth", "Player", "ENEMIES", "Stealth mode", cheats::settings.stealth),
        SWITCH("One hit kill", "Player", "ENEMIES", "One hit kill", cheats::settings.oneHit),
        SWITCH("Super speed", "Player", "BODY", "Super speed", cheats::settings.fast),
        SWITCH("Jump height", "Player", "BODY", "Jump height", cheats::settings.jump),
        SWITCH("Bunnyhop", "Player", "BODY", "Auto bunnyhop", cheats::settings.hop),
        SWITCH("Rapid fire", "Player", "WEAPONS", "Rapid fire", cheats::settings.rapid),
        SWITCH("No spread", "Player", "WEAPONS", "No spread", cheats::settings.noSpread),
        SWITCH("No recoil", "Player", "WEAPONS", "No recoil", cheats::settings.noRecoil),
        SWITCH("Hitscan", "Player", "WEAPONS", "Hitscan bullets", cheats::settings.hitscan),
        SWITCH("Projectiles", "Projectiles", "PROJECTILES", nullptr, cheats::settings.flight),
        SWITCH("Gravity", "Physics", "GRAVITY", nullptr, cheats::settings.gravity),
        SWITCH("Wingsuit", "Physics", "WINGSUIT", "Infinite wingsuit", cheats::settings.wings),
        SWITCH("Slow motion", "Items", "TIME", "Slow motion", cheats::settings.slow),
        SWITCH("Clock", "Time", "CLOCK", "Time", cheats::settings.clock),
        SWITCH("Weather", "Time", "WEATHER", "Weather", cheats::settings.weather),
        SWITCH("Third person", "View", "THIRD PERSON", nullptr, cheats::settings.third),
        SWITCH("Field of view", "View", "FIELD OF VIEW", nullptr, cheats::settings.fov),
        SWITCH("No HUD", "View", "GAME'S HUD", "Hide", cheats::settings.hideHud),
        SWITCH("HUD colors", "View", "HUD COLORS", "Recolor", visuals::settings.hud.on),
        SWITCH("Own model", "Model", "PLAYER MODEL", "Use my model", avatar::settings.on),
        SWITCH("Own sky", "Skybox", "SKYBOX", "Use my picture", sky::settings.on),
        SWITCH("Crosshair", "Crosshair", "CROSSHAIR", nullptr, crosshair::settings.on),
        SWITCH("Hitmarker", "Hits", "HITMARKER", nullptr, hitmarker::settings.on),
        SWITCH("Tracers", "Tracers", "YOUR SHOTS", nullptr, visuals::settings.tracers.Any()),
    };
#undef SWITCH
    const float gap = ui::Px(16), more = ui::Px(70), y = ImGui::GetCursorPosY();
    int count = 0;
    for (const OnNow& o : kAll) count += o.on();
    ImGui::PushStyleColor(ImGuiCol_Text, ui::palette.muted);
    ImGui::TextUnformatted(count ? "On now" : "Nothing is on");
    ImGui::PopStyleColor();
    float left = room - ImGui::GetItemRectSize().x;
    const OnNow* chosen = nullptr;
    for (const OnNow& o : kAll) {
        if (!o.on()) continue;
        const float wide = ImGui::CalcTextSize(o.name).x + gap;
        ImGui::SameLine(0, gap);
        ImGui::SetCursorPosY(y);
        if (left - wide < (count > 1 ? more : 0)) {
            ImGui::PushStyleColor(ImGuiCol_Text, ui::palette.muted);
            ImGui::Text("and %d more", count);
            ImGui::PopStyleColor();
            break;
        }
        if (ui::LinkText(o.name)) chosen = &o;
        left -= wide;
        count--;
    }
    return chosen;
}

void DrawMenu() {
    static const struct Page { const char *section, *name; ui::Icon icon; void (*draw)(); ui::Group group; const char* about; } kPages[] = {
        {"World", "Lighting", ui::kSun, LightPage, ui::kWorldGroup, "The sun, the moon and every lamp in Hope County."},
        {nullptr, "Time", ui::kClock, TimePage, ui::kWorldGroup, "The hour of the day, and the weather."},
        {nullptr, "Things", ui::kDrop, ThingsPage, ui::kWorldGroup, "Leaves, grass, smoke and fire in other colors."},
        {nullptr, "Picker", ui::kTarget, PickerPage, ui::kWorldGroup, "Click anything in the world and give it a color."},
        {nullptr, "Textures", ui::kPicture, TexturesPage, ui::kWorldGroup, "Your own pictures on the surfaces of the game."},
        {nullptr, "Skybox", ui::kDome, SkyPage, ui::kWorldGroup, "Another sky, from a picture of yours."},
        {"Visuals", "Chams", ui::kPerson, ChamsPage, ui::kVisualsGroup, "People, animals and vehicles in clear colors."},
        {nullptr, "ESP", ui::kBox, EspPage, ui::kVisualsGroup, "Boxes, bones and health, wherever they are."},
        {nullptr, "Local", ui::kHand, LocalPage, ui::kVisualsGroup, "Your own arms, weapon and body."},
        {nullptr, "Model", ui::kPerson, ModelPage, ui::kModelGroup, "Play as any character you have a file of."},
        {nullptr, "Tracers", ui::kBullet, TracersPage, ui::kVisualsGroup, "The way of each bullet, and of what you throw."},
        {nullptr, "Crosshair", ui::kPlus, CrosshairPage, ui::kVisualsGroup, "Your own, in the middle of the screen."},
        {nullptr, "Hits", ui::kStrokes, HitmarkerPage, ui::kVisualsGroup, "What you see and hear when a bullet lands."},
        {nullptr, "View", ui::kEye, ViewPage, ui::kVisualsGroup, "The camera, the weapon and this menu."},
        {"Cheats", "Aim", ui::kCross, AimPage, ui::kAimGroup, "Who gets hit, and how much help you want."},
        {nullptr, "Projectiles", ui::kBullet, ProjectilesPage, ui::kAimGroup, "How bullets, arrows and rockets fly."},
        {nullptr, "Player", ui::kShield, PlayerPage, ui::kPlayerGroup, "What you can survive, and how fast you are."},
        {nullptr, "Travel", ui::kTarget, TravelPage, ui::kPlayerGroup, "Get anywhere without the walk."},
        {nullptr, "Spawner", ui::kBox, SpawnerPage, ui::kPlayerGroup, "Put anything the game has in front of you."},
        {nullptr, "Physics", ui::kDrop, PhysicsPage, ui::kPlayerGroup, "How strongly the ground pulls."},
        {nullptr, "Items", ui::kBag, ItemsPage, ui::kPlayerGroup, "Money, perks and what is in your bag."},
        {nullptr, "Spinbot", ui::kSpin, FunPage, ui::kModelGroup, "Only for looks, best in third person."},
        {"Settings", "Configs", ui::kFile, ConfigsPage, ui::kConfigsGroup, "Keep your colors, and share them."},
    };
    static int current = 0;
    using ui::Px;
    const int before = current;
    bool results = false;  // instead of the page
    // The page, or what the search found.
    auto draw = [&] {
        if (!results) return kPages[current].draw();
        const search::Feature* found = search::Results([](const char* page) {
            for (const Page& p : kPages) if (!strcmp(p.name, page)) return p.icon;
            return ui::kSearch;
        });
        for (int i = 0; found && i < IM_ARRAYSIZE(kPages); i++) if (!strcmp(kPages[i].name, found->page)) current = i;
        if (found) OpenTab(found->page, found->card);
    };
    ImVec2 menuAt, menuSize;
    g_previewGroup = -1;
    g_previewModel = false;

    ImVec2 screen = ImGui::GetIO().DisplaySize;
    static ImVec2 held(custom::look.width, custom::look.height);
    if (!ImGui::IsMouseDown(ImGuiMouseButton_Left)) held = ImVec2(custom::look.width, custom::look.height);  // not while the slider for it moves
    ImVec2 window(std::min(Px(ui::ClaudeWare() ? 980 : ui::Original() ? 940 : ui::Standard() ? held.x : 780), screen.x), std::min(Px(ui::ClaudeWare() ? 880 : ui::Original() ? 904 : ui::Standard() ? held.y : 780), screen.y));
    ImGui::SetNextWindowPos(ImVec2(std::min(Px(60), (screen.x - window.x) / 2), std::min(Px(60), (screen.y - window.y) / 2)), ImGuiCond_FirstUseEver);
    ImGui::SetNextWindowSize(window);
    if (ImGui::Begin("IceWare", nullptr, ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse)) {
        ImVec2 at = ImGui::GetWindowPos(), size = ImGui::GetWindowSize();
        menuAt = at;
        menuSize = size;
        char key[32];
        input::KeyName(cheats::MenuKey(), key, sizeof(key));
        // The other themes have groups of pages. Each one opens where it was left.
        static int last[ui::kGroupCount] = {-1, -1, -1, -1, -1, -1};
        const ui::Group group = kPages[current].group;
        last[group] = current;
        auto open = [&](int g) {
            current = last[g];
            for (int i = 0; current < 0; i++) if (kPages[i].group == g) current = i;
        };
        if (ui::Gamesense()) {
            // The groups are icons at the left, and the pages of a group are tabs above the page.
            ui::WindowBack("IceWare");
            const float edge = Px(8), side = Px(84);
            ImGui::SetCursorPos(ImVec2(edge, edge));
            ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(0, 0));
            ImGui::BeginChild("groups", ImVec2(side, size.y - edge * 2), 0, ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
            for (int g = 0; g < ui::kGroupCount; g++)
                if (ui::GroupItem(ui::Group(g), g == group) && g != group) open(g);
            char below[64];
            snprintf(below, sizeof(below), "%.0f FPS\n[%s]", ImGui::GetIO().Framerate, key);
            ui::SidebarNote(below);
            ImGui::EndChild();

            const ImVec2 room(size.x - edge * 2 - side - Px(26), size.y - edge * 2 - Px(28));
            ImGui::SetCursorPos(ImVec2(edge + side + Px(20), edge + Px(12)));
            ImGui::BeginChild("tabs", ImVec2(room.x, Px(24)), 0, ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
            if (search::Open()) search::Field();
            else {
                for (int i = 0; i < IM_ARRAYSIZE(kPages); i++)
                    if (kPages[i].group == kPages[current].group && ui::PageTab(kPages[i].name, i == current)) current = i;
                ImGui::SetCursorPos(ImVec2(room.x - Px(24), 0));
                search::Button();
            }
            ImGui::EndChild();
            ImGui::PopStyleVar();
            ImGui::SetCursorPos(ImVec2(edge + side + Px(20), edge + Px(12) + Px(34)));
            results = search::Typed();
            ImGui::PushID(results ? -1 : current);
            ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
            ImGui::BeginChild("page", ImVec2(room.x + Px(6), room.y - Px(20)));  // the scrollbar is beside the cards
            ImGui::PopStyleVar();
            ui::KeepWidth(Px(6));
            draw();
            ImGui::EndChild();
            ImGui::PopID();
        } else if (ui::Standard()) {
            // The groups are tabs below the title, and their pages are buttons over the whole width.
            ui::WindowBack("IceWare");
            const float edge = Px(8);
            ImGui::SetCursorPos(ImVec2(edge, ui::TitleHeight() + Px(5)));
            ImGui::BeginChild("tabs", ImVec2(size.x - edge * 2, Px(24)), 0, ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
            if (search::Open()) search::Field();
            else {
                for (int g = 0; g < ui::kGroupCount; g++)
                    if (ui::GroupTab(ui::Group(g), g == group) && g != group) open(g);
                char note[64];
                snprintf(note, sizeof(note), "%.0f FPS   %s: show or hide", ImGui::GetIO().Framerate, key);
                ui::TabsNote(note, Px(28));
                ImGui::SetCursorPos(ImVec2(size.x - edge * 2 - Px(24), -Px(2)));
                search::Button();
            }
            ImGui::EndChild();
            ImGui::SetCursorPosX(edge);
            int count = 0;
            for (const Page& p : kPages) count += p.group == kPages[current].group;
            const float gap = Px(4), wide = std::floor((size.x - edge * 2 - gap * float(count - 1)) / float(count));
            const ui::Group shown = kPages[current].group;
            for (int i = 0; i < IM_ARRAYSIZE(kPages); i++) {
                if (kPages[i].group != shown) continue;
                if (ui::PageButton(kPages[i].name, i == current, wide)) current = i;
                ImGui::SameLine(0, gap);
            }
            ImGui::NewLine();
            ImGui::SetCursorPos(ImVec2(edge, ImGui::GetCursorPosY() + Px(2)));
            results = search::Typed();
            ImGui::PushID(results ? -1 : current);
            const ImVec2 room = ImGui::GetContentRegionAvail();
            ImGui::BeginChild("page", ImVec2(room.x, room.y - Px(8)));
            ui::KeepWidth(Px(9));  // the scrollbar is beside the cards
            draw();
            ImGui::EndChild();
            ImGui::PopID();
        } else if (ui::ClaudeWare()) {
            // A list of the pages at the left, the title of the page above it, and at the lower end what is on.
            const float side = Px(196), top = Px(96), foot = Px(46), left = side + Px(22), wide = size.x - left - Px(28);
            ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(Px(16), Px(22)));
            ImGui::BeginChild("sidebar", ImVec2(side, 0), ImGuiChildFlags_AlwaysUseWindowPadding, ImGuiWindowFlags_NoScrollbar);
            ImGui::PopStyleVar();
            if (ui::Wordmark("IceWare", "ClaudeWare edition")) {
                cheats::settings.light = float(ui::IsPaper() ? ui::kAlwaysInk : ui::kAlwaysPaper);
                g_cheatsDirty = true;
            }
            ui::Tip(ui::IsPaper() ? "Turn to ink" : "Turn to paper");
            ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(0, 0));
            for (int i = 0; i < IM_ARRAYSIZE(kPages); i++) {
                if (kPages[i].section) ui::TextGroup(kPages[i].section);
                if (ui::TextItem(kPages[i].name, i == current)) current = i;
            }
            ImGui::PopStyleVar();
            ImGui::EndChild();

            ImGui::SetCursorPos(ImVec2(left, Px(18)));
            ImGui::BeginChild("bar", ImVec2(wide, Px(62)), 0, ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
            if (search::Open()) search::Field();
            else {
                ImGui::SetCursorPos(ImVec2(0, Px(4)));
                ui::PageHead(kPages[current].name, kPages[current].about);
                ImGui::SetCursorPos(ImVec2(wide - Px(28), Px(8)));
                search::Button();
            }
            ImGui::EndChild();

            ImGui::SetCursorPos(ImVec2(left, top));
            results = search::Typed();
            ImGui::PushID(results ? -1 : current);
            ImGui::BeginChild("page", ImVec2(wide + Px(16), size.y - top - foot));
            ui::KeepWidth(Px(16));  // the scrollbar is beside the text
            draw();
            ImGui::EndChild();
            ImGui::PopID();

            ImGui::GetWindowDrawList()->AddRectFilled(ImVec2(at.x + left, at.y + size.y - foot), ImVec2(at.x + left + wide, at.y + size.y - foot + 1), ui::palette.line);
            char note[48];
            snprintf(note, sizeof(note), "%s hides this", key);
            const float noted = ImGui::CalcTextSize(note).x;
            const float y = std::floor(size.y - (foot + ImGui::GetFontSize()) / 2);
            ImGui::GetWindowDrawList()->AddText(ImVec2(std::floor(at.x + left + wide - noted), at.y + y), ui::palette.muted, note);
            ImGui::SetCursorPos(ImVec2(left, y));
            if (const OnNow* o = OnNowRow(wide - noted - Px(24))) {
                for (int i = 0; i < IM_ARRAYSIZE(kPages); i++) if (!strcmp(kPages[i].name, o->page)) current = i;
                OpenTab(o->page, o->card);
                ui::Point(o->card, o->row, nullptr);
            }
        } else {
            const float side = Px(200), top = Px(62);
            ui::OriginalBack(side, top);
            ImGui::PushStyleColor(ImGuiCol_ChildBg, IM_COL32(0, 0, 0, 0));
            ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(Px(11), Px(14)));
            ImGui::BeginChild("sidebar", ImVec2(side, 0), ImGuiChildFlags_AlwaysUseWindowPadding, ImGuiWindowFlags_NoScrollbar);
            ui::Logo("IceWare");
            ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(ImGui::GetStyle().ItemSpacing.x, 0));
            for (int i = 0; i < IM_ARRAYSIZE(kPages); i++) {
                if (kPages[i].section) ui::Heading(kPages[i].section);
                if (ui::NavItem(kPages[i].name, kPages[i].icon, i == current)) current = i;
            }
            ImGui::PopStyleVar();
            if (ImGui::GetCursorPosY() <= ImGui::GetWindowHeight() - Px(56)) {  // left out when a small screen has no room
                ImGui::SetCursorPos(ImVec2(Px(14), ImGui::GetWindowHeight() - Px(52)));
                ui::SidebarFoot(account::Name()[0] ? account::Name() : "Far Cry 5", "Menu:", key, account::Picture());
            }
            ImGui::EndChild();

            ImGui::SameLine(0, 0);
            ImGui::PopStyleVar();
            ImGui::BeginGroup();
            ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(Px(20), Px(14)));
            ImGui::BeginChild("bar", ImVec2(0, top), ImGuiChildFlags_AlwaysUseWindowPadding, ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
            if (search::Open()) search::Field();
            else {
                if (ConfigBar()) {
                    for (int i = 0; i < IM_ARRAYSIZE(kPages); i++) if (kPages[i].draw == ConfigsPage) current = i;
                }
                char note[48];
                snprintf(note, sizeof(note), "%.0f FPS   End: switch off", ImGui::GetIO().Framerate);
                ui::BarNote(note, Px(40));
                ImGui::SetCursorPos(ImVec2(ImGui::GetWindowWidth() - Px(44), (top - Px(24)) / 2));
                search::Button();
            }
            ImGui::EndChild();
            ImGui::PopStyleVar();
            ImGui::SetCursorPos(ImVec2(side, top + 1));
            ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(Px(20), Px(12)));
            results = search::Typed();
            ImGui::PushID(results ? -1 : current);  // each page keeps its own scroll position
            ImGui::BeginChild("page", ImVec2(0, 0), ImGuiChildFlags_AlwaysUseWindowPadding);
            ImGui::PopStyleVar();
            ImGui::PopStyleColor();
            draw();
            ImGui::EndChild();
            ImGui::PopID();
            ImGui::EndGroup();
        }
        ui::DraggedColor();
        ui::PointDone();
        if (current != before) search::Close();  // another page was opened
    }
    ImGui::End();
    if (g_previewModel) preview::DrawModel(menuAt, menuSize);
    if (g_previewGroup >= 0) g_visualsDirty |= preview::Draw(g_previewGroup, g_previewWalls, menuAt, menuSize);
    SaveWhenDone(g_lightingDirty, shaders::Save);
    SaveWhenDone(g_visualsDirty, visuals::Save);
    SaveWhenDone(g_cheatsDirty, cheats::Save);
    SaveWhenDone(g_crosshairDirty, crosshair::Save);
    SaveWhenDone(g_hitmarkerDirty, hitmarker::Save);
    SaveWhenDone(g_tracermarkDirty, tracermark::Save);
    SaveWhenDone(g_customDirty, custom::Save);
    SaveWhenDone(g_hitsoundDirty, hitsound::Save);
    SaveWhenDone(g_skyDirty, sky::Save);
    SaveWhenDone(g_modelDirty, avatar::Save);
    SaveWhenDone(ui::fadesChanged, fade::Save);
}

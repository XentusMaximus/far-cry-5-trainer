#pragma once
#include <windows.h>

// God mode, ammo, spread, recoil and the view: the switches and where they are saved. The files beside this one do the work in the game.
namespace cheats {

struct Settings {
    bool god = false, ammo = false, noSpread = false, noRecoil = false, noHeat = false, throwables = false, rapid = false, noBob = false, noSway = false, stillHands = false;
    float rapidSpeed = 3;  // how many times as fast
    // The usual ones of a trainer, see entities::Classics.
    bool stamina = false, oxygen = false, buffs = false, stealth = false, jam = false, line = false;
    bool money = false, perks = false, components = false, potions = false, crafting = false, shop = false;
    bool fast = false, slow = false, hop = false, sprintFire = false, hitscan = false, oneHit = false, jump = false, noRagdoll = false;  // hop: jump again on each landing while the jump button is held
    float fastSpeed = 2, slowSpeed = 0.4f;  // how many times as fast the player and the game are
    float jumpTimes = 3;                    // how many times as high
    bool faster = true;     // the trainer saves work where that does not change the picture
    bool watermark = true;  // name, frames per second and time in the corner of the screen
    float theme = 0;        // of the menu, see ui::Theme
    bool bright = false;    // the theme Original in light colors
    float light = 0;        // of the theme ClaudeWare, see ui::Light
    // The time of day, see entities::ClockMode. The kill-aura's range is in meters.
    float clock = 0, clockHour = 12, clockSpeed = 10;
    bool aura = false, toughVehicle = false;
    float auraRange = 25, dummyAway = 10;  // where the test dummy is put, in meters
    // Moving, see entities::Wings. The keys are Windows key codes, or 0.
    bool noclip = false, gravity = false, wings = false, wingsClimb = true;
    float noclipSpeed = 20, noclipKey = 0, markerKey = 0, lookKey = 0;
    float spawnFar = 30, spawnHeight = 0, spawnTurn = 0, spawnKey = 0;
    float gravityOwn = 1, gravityPeople = 1, gravityThings = 1;  // times the usual
    float wingsCruise = 20, wingsMost = 60, wingsSink = 0, wingsDive = 1, wingsSteep = 60, wingsTurn = 1;
    bool fastTravel = false, map = false, noEffects = false;
    float weather = 0, storm = 100;  // see entities::Storm. In percent
    bool noBlur = false;    // the game's depth of field
    bool hideHud = false;   // the game's own
    // The field of view, and the hands with the weapon: degrees, and centimeters to the right, forward and up.
    bool fov = false, hands = false, closer = true;
    float degrees = 0, handsDegrees = 0, right = 0, forward = 0, up = 0;  // 0 degrees: not chosen yet
    // The camera behind the player, in meters, and the key that switches it as a Windows key code, or 0.
    bool third = false;
    float thirdBack = 2.5f, thirdRight = 0.5f, thirdUp = 0.2f, thirdKey = VK_F7;
    float menuKey = VK_INSERT, crosshairKey = VK_F8, hudKey = VK_F9;
    // Aim assistance, see entities::Aim. The key is what has to be held to turn the view, or 0 for always.
    float aimMode = 0, aimPart = 0, aimDegrees = 10, aimDistance = 200, aimSmooth = 0, aimKey = VK_RBUTTON;
    bool aimMagic = false, aimVisible = true, aimEnemies = true, aimFriendlies = false, aimAnimals = false, aimShoot = false, aimWall = false;
    float aimLeft = 20;                                // percent of the damage
    // How projectiles fly, see entities::Ballistics.
    bool flight = false, flightBullets = true, flightArrows = true, flightThrows = true, flightThrough = false;
    float flightSpeed = 1, flightGravity = 1, flightFalls = 0, flightStraight = 100, flightRange = 1, flightPath = 0, flightSize = 1, flightLength = 15, flightRadius = 15, flightBack = 30, flightBounces = 0, flightOthers = 1;
    // The body in third person, see entities::Spin.
    float yawMode = 0, yawAngle = 0, yawSpeed = 1.5f, yawWidth = 60;
    float pitchMode = 0, pitchAngle = 0, pitchSpeed = 1, pitchWidth = 60;
    bool pitchMiddle = false;
    float lookMode = 0, lookAngle = 0, lookSpeed = 1, lookWidth = 120;  // the head up and down. pitch above is the whole body
    bool Spins() const { return yawMode != 0 || lookMode != 0 || pitchMode != 0; }
    bool Aims() const { return aimMode != 0 || aimMagic; }
    bool Any() const { return god || ammo || noSpread || noRecoil || noHeat || throwables || rapid || noBob || noSway || stillHands || stamina || oxygen || buffs || stealth || fast || jam || hop || sprintFire || hitscan || oneHit || toughVehicle || noclip || gravity || wings || fastTravel || noEffects; }
    bool AnyItem() const { return money || perks || components || potions || crafting || shop || slow || line; }
};
extern Settings settings;

void Load(HMODULE self);
void Save();
void Apply();  // after a change of the settings
void SetSuspended(bool suspended);
bool ShowsWatermark();
bool CanBeHotkey(int vk);
int MenuKey();  // shows and hides the menu
void ToggleThird();  // for the key
void ToggleHud();
void ToggleNoclip();

}  // namespace cheats

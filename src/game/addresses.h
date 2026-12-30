#pragma once
#include "entities.h"

#include <windows.h>

// Every place below was found in the normal build of FC_m64.dll. The one of Ubisoft+ (bin_plus) was made from
// the same code 38 minutes later and has everything at the same places. In another build they would point at something else, so nothing is used until the build and the functions have been compared.
// How they were found is in the reverse engineering notes.
namespace entities {

constexpr DWORD kBuild = 1743608884, kPlusBuild = 1743611148;  // time stamps in the files' headers
// Many functions only jump into the protected code, which begins here. That part differs between the two builds.
constexpr uint32_t kProtected = 0x57ce000;
struct Function { uint32_t at; uint8_t start[8]; };
constexpr Function kRelationship = {0x260bfc0, {0x48, 0x89, 0x5c, 0x24, 0x10, 0x48, 0x89, 0x6c}};
constexpr Function kBoneIndex = {0x7e0800, {0xe9, 0x6b, 0x71, 0xa7, 0x06, 0xcc, 0xcc, 0xcc}};
constexpr Function kBonePosition = {0x7e0ad0, {0xe9, 0x5b, 0x7a, 0xa7, 0x06, 0xcc, 0xcc, 0xcc}};
constexpr Function kGraphicClass = {0xada170, {0xe9, 0x7b, 0x39, 0x59, 0x07, 0xcc, 0xcc, 0xcc}};
constexpr Function kCountersClass = {0xef8680, {0xe9, 0x0b, 0x31, 0x21, 0x08, 0xcc, 0xcc, 0xcc}};
constexpr Function kAgentClass = {0x2586700, {0x40, 0x53, 0x48, 0x83, 0xec, 0x20, 0x48, 0x83}};
constexpr Function kAnimalAgentClass = {0x2585400, {0x40, 0x53, 0x48, 0x83, 0xec, 0x20, 0x48, 0x83}};
struct Method { uint32_t table, function; };
// The method that ends an update, in the tables of the classes for people, the player and animals. For
// vehicles it is the update of the component with their physics: a base, and one for each way to move.
enum Actor { kPerson, kPlayer, kBeast, kCar };
struct UpdateMethod { Method method; int index; Actor actor; };
constexpr UpdateMethod kUpdates[] = {
    {{0x460a488, 0x2c7bf30}, 42, kPerson}, {{0x44b2758, 0x21249b0}, 42, kPlayer}, {{0x44b24a8, 0x1bf6090}, 42, kPlayer},
    {{0x4570360, 0x2912f00}, 42, kBeast}, {{0x4291720, 0xf16e10}, 42, kBeast},
    {{0x42d7440, 0x1198df0}, 38, kCar}, {{0x42d83a8, 0x1199bb0}, 38, kCar}, {{0x42d87c8, 0x1198720}, 38, kCar},
    {{0x42d7e48, 0x1197ff0}, 38, kCar}, {{0x42da9e0, 0x1199ad0}, 38, kCar}, {{0x42d7a00, 0x1197790}, 38, kCar}};
constexpr int kUpdateCount = int(sizeof(kUpdates) / sizeof(kUpdates[0]));
// Where an agent keeps how it stands to others, and the table that is there when it does.
struct Relations { int offset; uint32_t table; };
constexpr Relations kPersonRelations = {0x298, 0x45eac00}, kAnimalRelations = {0x2c70, 0x452dfc8};
constexpr int kGraphicMatrix = 0x2A0, kGraphicBox = 0xA8;
constexpr int kSkeletonIndex = 38;  // CGraphicComponent's method that returns its skeleton
// The jobs that test what is hidden, for all objects of a view and for far away stand-ins. The game calls them
// through pointers in its data.
constexpr Function kHiddenTest = {0x31edb80, {0x48, 0x8d, 0x15, 0x09, 0x00, 0x00, 0x00, 0xe9}};
constexpr Function kHiddenTestBody = {0x31edb90, {0x48, 0x89, 0x4c, 0x24, 0x08, 0x53, 0x55, 0x56}};
constexpr uint32_t kHiddenTestPointer = 0x4f717d0;
constexpr Function kFarTest = {0x31ecf70, {0x48, 0x8d, 0x15, 0x09, 0x00, 0x00, 0x00, 0xe9}};
constexpr Function kFarTestBody = {0x31ecf80, {0x48, 0x89, 0x5c, 0x24, 0x08, 0x48, 0x89, 0x6c}};
constexpr uint32_t kFarTestPointer = 0x4f71640;
// The game's settings for drawing. Two of them switch off what hides things behind walls: DisableAntiPortals (volumes,
// also for whole areas) and DisableOcclusionMeshes. The functions read the pointer and the two numbers.
constexpr uint32_t kDrawSettings = 0x4eb73e8;
// The picture on the screen can have settings of its own: a method of the object at the pointer (mov rax, [rcx+48h])
// gives the screen, and that has them.
constexpr uint32_t kScreens = 0x5060728;
constexpr int kMainScreen = 0x48, kScreenSettings = 0x80;
constexpr int kNoVolumes = 0x18c, kNoOcclusion = 0x194;
constexpr Function kReadsSettings[] = {{0x4ec69e, {0x48, 0x8b, 0x05, 0x43, 0xad, 0x9c, 0x04, 0x44}},
    {0x51ed80, {0x44, 0x39, 0xa0, 0x8c, 0x01, 0x00, 0x00, 0x75}}, {0x51eda0, {0x44, 0x39, 0xa0, 0x94, 0x01, 0x00, 0x00, 0x75}}};
// Bones are found by the CRC-32 of their name, in the order of Joint.
constexpr uint32_t kBones[kJoints] = {
    0xded10611, 0x530ec1cb, 0x8f39fa4e, 0x1630abf4, 0x8023796d, 0x07c159a2,
    0x2d4660a8, 0xeb830ada, 0x89b93a80, 0xb675f36c, 0xf60647e5, 0x6bb3f727, 0x7257a1aa, 0x75f94d30,
    0x176183f0, 0x060df401, 0x58988870, 0x757f1291, 0x863d09fc, 0x9b14362c};
// The player's god mode: the object with the rules of the game, and the number that the game's own
// script function EnableGodMode writes there. 1 is on for damage, falls and dying.
constexpr uint32_t kGamePointer = 0x5060728;
constexpr int kWorldInGame = 0x40, kRulesInWorld = 0x90, kGodMode = 0x4C;
constexpr Function kGodModeReader = {0x181b7b0, {0xe9, 0x7b, 0x51, 0xf2, 0x09, 0xcc, 0xcc, 0xcc}};
// Methods for weapons, in the tables of their classes.
constexpr Method kShoots[] = {{0x44390e0, 0x1e37000}, {0x44018e0, 0x1e37000}};
constexpr int kShootIndex = 40;          // CWeapon: one shot, with its recoil, spread and ammo
constexpr Method kFlame = {0x443d2a0, 0x1e21880};
constexpr int kFlameIndex = 7;           // CWeaponFireFlameStrategy: burns fuel while it is on
constexpr Method kRemoveItem = {0x447d7e8, 0x1f5bcf0};
constexpr int kRemoveItemIndex = 46;     // CInventoryComponent: takes items away, for a reason
constexpr int kThrownAway = 15;          // that reason when a piece is taken from the pouch of something thrown, seen in the game
constexpr int kUsedByWeapon = 14;        // that reason when a weapon is loaded or shot without a clip
constexpr int kThrown[] = {0, 7, kUsedByWeapon, kThrownAway};  // reasons when something is thrown or placed
constexpr Function kFindItem = {0x1f19250, {0xe9, 0xfb, 0x50, 0x22, 0x0c, 0xcc, 0xcc, 0xcc}};
constexpr uint32_t kThrowables[] = {0x447d050, 0x447ce90};  // tables of CInventoryItemThrown and CInventoryItemGadget
// What is thrown is counted in a pouch: an item for ammo (number of pieces at kPieces). The game takes
// one out as soon as a throw begins.
constexpr uint32_t kAmmoItem = 0x447c8c0;             // table of CInventoryItemAmmo, also the second one
constexpr int kPieces = 0x4C;
constexpr int kItemTree = 0x198;                      // in the inventory: items sorted by number, first entry at +0x10
constexpr int kTreeItem = 0x20, kTreeObject = 0x28;   // in an entry: lower at +0, higher at +8
constexpr int kUseIndex = 27;                         // CItemDescriptor: how a thrown item or gadget is used, or nullptr
constexpr int kPouchOfUse = 0x38;                     // ammoitemAmmoPouchId
constexpr uint32_t kThrowStrategyTable = 0x443df48;   // CWeaponThrowStrategy
constexpr int kWeaponAmmoItem = 0x318;                // in a weapon's shared values
constexpr Method kFireRates[] = {{0x44390e0, 0x1d96c60}, {0x44018e0, 0x1d96c60}};
constexpr int kFireRateIndex = 46;       // CWeapon: shots per minute. The player's own code calls it without the table
constexpr int kOwnRate = 0x110;          // in a weapon: a number that is used instead of the shared one, or -1
// In a weapon: how hot it is (0 to 1, then a byte that says it has to cool down), and the numbers for it.
constexpr int kHeat = 0x1F0, kTooHot = 0x1FC, kHeatValues = 0x3A8, kGetsHot = 8;
constexpr Function kCoolDown = {0x1d76e00, {0xe9, 0xab, 0x29, 0xdd, 0x0b, 0xcc, 0xcc, 0xcc}};
constexpr uint32_t kBulletStrategyTable = 0x4439fa0;
// The camera of a pawn: its update works out the fields of view and hands them to the render camera.
constexpr Method kCamera = {0x42965d0, 0xf3e0d0};
constexpr int kCameraIndex = 38;
constexpr Function kRenderCamera = {0xbe8080, {0x48, 0x8d, 0x51, 0x1c, 0x41, 0xb0, 0x01, 0x48}};
constexpr int kBaseFov = 0x5C, kBaseNearFov = 0x60, kHasNearFov = 0xD0;  // in the camera, radians
// What the update worked out last, before it was handed over. The third is used for both when it is above 0.
constexpr int kOwnFov = 0x11C, kOwnNearFov = 0x120, kForcedFov = 0x124;  // in the camera, radians
constexpr int kStart = 0x0C;  // in the render camera: nothing nearer than this is drawn, in meters
constexpr int kFov = 0x14, kNearFov = 0x1C;  // in the render camera, each twice. Near is for hands and weapon
// The projection (0x43f460) draws the world with kFov * kFovScale while both bytes of kFovScaled are set (0x34fd60, at most
// 120 degrees). The scale is the player's field of view in the game's own options. While the first byte is set, the world
// and the hands also go through 0x43c0d0, which fits them to the screen and stops at 120 as well. Otherwise the pairs of
// values are taken as they are: the width, and the height or 0.
constexpr int kFovScale = 0x2C, kFovScaled = 0x60;  // in the render camera
// The player's method that works out how the weapon is held. It ends by adding a turn and a shift of
// the hands to a list of the animation.
constexpr Method kHold = {0x44b2758, 0x2124980};
constexpr int kHoldIndex = 51;
constexpr Function kAnimationClass = {0xad7660, {0xe9, 0x1b, 0xf0, 0x58, 0x07, 0xcc, 0xcc, 0xcc}};
constexpr Function kHeldWeapon = {0x1ac35d0, {0x40, 0x53, 0x55, 0x56, 0x57, 0x41, 0x56, 0x48}};
constexpr uint32_t kNoHandle = 0x4cb9e70;  // the handle of nobody, which is not counted
constexpr int kAimed = 0x550;              // in a weapon: 0 from the hip, 1 with the sights up
constexpr int kShifts = 0x228, kShiftSize = 0x30;  // the list: quaternion, shift, -1, bone
// The list also turns bones. An entry with a number at +0x26 other than 0 is in the space of the body (right,
// forward, up), and the bones behind it follow. Bones are numbered as in the rig, found by the name's CRC-32.
constexpr Function kAddShift = {0xb3ead0, {0xe9, 0xfb, 0xef, 0x6d, 0x07, 0xcc, 0xcc, 0xcc}};
constexpr Function kRigOf = {0xb6d540, {0xe9, 0x8b, 0xe3, 0x73, 0x07, 0xcc, 0xcc, 0xcc}};
constexpr Function kRigBone = {0x7dc670, {0xe9, 0x3b, 0x56, 0xa6, 0x06, 0xcc, 0xcc, 0xcc}};
constexpr Function kBoneTurn = {0x7e0da0, {0xe9, 0x1b, 0x86, 0xa7, 0x06, 0xcc, 0xcc, 0xcc}};
// The turn and place of a bone in its body, from the pose at kPoseBones of a skeleton. Then where a graphic has its
// models, and what the renderer knows each one by, with a function that shows or hides that.
constexpr Function kBonePlace = {0x7dfd10, {0xe9, 0xfb, 0x35, 0xa7, 0x06, 0xcc, 0xcc, 0xcc}};
constexpr Function kShowModel = {0x4dafe0, {0xe9, 0xcb, 0x40, 0x53, 0x06, 0xcc, 0xcc, 0xcc}};
constexpr int kModels = 0xC0, kModelDrawn = 0xC8, kModelFlags = 0xD0;  // flags: 1 shown, 8 left out
constexpr int kPoseParent = 0x24, kRigParent = 0x22, kRigName = 0x28;  // in a bone of the skeleton, and of the rig
// What the pawn's camera is worked out from, besides that bone's turn: how high it is above the pawn, and in the
// pawn's state a turn around right, forward and up that is added.
constexpr int kEyeHeight = 0x98, kAddedTurn = 0x534;
// The game's own sway of the player's view, one of the effects that turn the body's pose and with it that bone. Its update
// works out a turn and a shift for standing, walking and so on: six floats at kSwayOut.
constexpr Method kSway = {0x43e9420, 0x1a7e210};
constexpr int kSwayIndex = 1, kSwayOut = 0x10, kSwayKind = 0xB8;
// In the camera, from its last update: the turn and the shift that were added to the bone's.
constexpr int kExtraTurn = 0xD4, kExtraShift = 0xEC;
constexpr int kPoseBones = 0x98, kPoseNames = 0xD8;  // in a skeleton: its bones, and pairs of name and number
constexpr int kBoneSize = 0x30, kBonesBehind = 0x28;  // in a bone: how many come after it that hang on it
constexpr int kLookBone = 0x30;  // in the pawn's state: the bone whose turn the camera takes over
// Third person. The game has a switch between the arms and the whole body, which its other cameras use,
// and the camera stops at walls with the same test that the pawn's camera uses for itself.
constexpr Function kPawnOf = {0xf285e0, {0xe9, 0x9b, 0xa6, 0x47, 0x08, 0xcc, 0xcc, 0xcc}};
constexpr Function kShowArms = {0x1be0830, {0xe9, 0x3b, 0xe2, 0xa2, 0x0a, 0xcc, 0xcc, 0xcc}};
constexpr Function kCastRay = {0x793250, {0x48, 0x89, 0x5c, 0x24, 0x08, 0x48, 0x89, 0x6c}};
constexpr Function kMakeFilter = {0x70ad30, {0xe9, 0x9b, 0xa2, 0x88, 0x06, 0xcc, 0xcc, 0xcc}};
constexpr Function kDropFilter = {0x70f750, {0xe9, 0x9b, 0x20, 0x89, 0x06, 0xcc, 0xcc, 0xcc}};
constexpr Function kDropHits = {0x6df020, {0xe9, 0x1b, 0x97, 0x86, 0x06, 0xcc, 0xcc, 0xcc}};
constexpr Function kPhysicsOf = {0x1a39490, {0xe9, 0xab, 0x00, 0x68, 0x0a, 0xcc, 0xcc, 0xcc}};
constexpr Function kBodiesOf = {0x1554060, {0xe9, 0xeb, 0x61, 0x6e, 0x09, 0xcc, 0xcc, 0xcc}};
constexpr uint32_t kPhysicsWorld = 0x4f7e828;
constexpr int kCameraActive = 0x1A;                  // in the camera
constexpr int kPawnState = 0x2A68, kArmsShown = 0x671;  // the pawn's state object, and a flag in it
constexpr int kEye = 0x7C, kForward = 0x94, kUp = 0xA0, kRight = 0xAC;  // in the render camera
constexpr uint32_t kCameraRays = 0x2dbf;  // what stops the camera, and the kind of test
constexpr int kCameraTest = 0x13;
// Where a body is drawn. When something has moved, method 25 of its graphic copies the place and turn from
// the object, and kSendGraphic later gives them to the renderer. The object itself stays as it is.
constexpr Method kMoved = {0x424c6c8, 0xc4ec00};
constexpr int kMovedIndex = 25;
// Objects that hang on another one are placed later, once the pose is known. Their graphic hears of it
// through its class's list of handlers for events: 0x20 bytes each, with the function at +8.
constexpr uint32_t kGraphicHandlers = 0x4fa09a8, kMoveHandler = 0xc59b30;
constexpr int kParentLink = 0x28, kParent = 0xC0, kObjectFlags = 0xE8;  // object -> link -> handle of what it hangs on
constexpr uint8_t kHasParent = 8;
constexpr Function kSendGraphic = {0xc85e90, {0xb2, 0x01, 0xe9, 0xd9, 0xf9, 0xff, 0xff, 0xcc}};
// The game stops sending what was not on the screen for 60 frames to the renderer. This function starts that again.
constexpr Function kWakeGraphic = {0xc57c70, {0x40, 0x53, 0x48, 0x83, 0xec, 0x20, 0x80, 0x89}};
constexpr int kGraphicAwake = 0x2F0;  // frames left
constexpr int kGraphicChanged = 0x110, kGraphicFlags = 0x111, kGraphicShift = 0x2E0;
constexpr uint8_t kPlaceChanged = 1, kPlaceOfObject = 2;  // a bit of each: send again; take the place from the object, plus a shift
// Bullets. A weapon has a strategy for how it fires, and those for bullets keep a list of the ones in
// the air. Phase 1 of their update asks for a ray along the next step of each bullet, phase 2 takes
// what the ray has hit, and either moves the bullet or takes it out of the list.
constexpr Method kBullets[] = {{0x4439fa0, 0x1e21830}, {0x443b7b0, 0x1e222e0}, {0x443f2e0, 0x1e222e0}, {0x443d5c8, 0x1e21490}, {0x443d898, 0x1e21560}};
constexpr int kBulletClasses = 5, kBulletIndex = 7;
constexpr int kMuzzleBoneIndex = 67, kMuzzleIndex = 68;  // methods: the bone of the muzzle or -1, and its matrix
constexpr uint32_t kMuzzleBone = 0x1da7ae0, kMuzzle = 0x1da7b10;
constexpr Function kRayResult = {0x78b520, {0xe9, 0xdb, 0x2a, 0x9c, 0x06, 0xcc, 0xcc, 0xcc}};  // null when there is none yet
constexpr Function kBodyOf = {0x78d890, {0xe9, 0x0b, 0xb3, 0x9c, 0x06, 0xcc, 0xcc, 0xcc}};  // the body with a number, or null
// Throwing. The hand holds a gadget, and what is done with that is a strategy: here the one for throwing.
constexpr Function kHeldGadget = {0x1ac3450, {0x40, 0x53, 0x55, 0x56, 0x57, 0x41, 0x56, 0x48}};  // like kHeldWeapon
constexpr int kGadgetStrategy = 0x50;
constexpr Function kThingOf = {0xad8700, {0xe9, 0x6b, 0x05, 0x59, 0x07, 0xcc, 0xcc, 0xcc}};  // (handle*): the component that moves it, with the methods for velocity below
constexpr Method kWeaponThrow = {0x443df48, 0x1e38060};  // of a CWeaponThrowStrategy: (self, pawn), lets go of a melee weapon and gives it its velocity
constexpr int kWeaponThrowIndex = 12;
// Thrown melee weapons are shot by a CWeaponFireProjectileStrategy, which gets a CArrow ready as soon as one is aimed.
constexpr uint32_t kShootsThings = 0x443b7b0;
constexpr int kLoadedThing = 0xB98, kShootsValues = 0xAD0, kShootsJoint = 0xADC;  // the handle of what flies next, and the bone it starts at
constexpr int kKeepsRight = 0x98C, kKeepsUp = 0x990, kKeepsAhead = 0x994;         // of its values: how much of the player's speed is added
constexpr int kLaunchSpeed = 0x38, kLaunchFalls = 0x54, kLaunchCurve = 0x78;      // of the arrow's values
constexpr int kArrowPower = 0x680;
constexpr Function kArrowOf = {0x10f6d40, {0xe9, 0x5b, 0x46, 0x9a, 0x08, 0xcc, 0xcc, 0xcc}};
constexpr Function kCurve = {0x2f3970, {0x4c, 0x8b, 0x41, 0x10, 0x0f, 0x28, 0xc1, 0x48}};
constexpr Function kSkeletonOf = {0xad88b0, {0xe9, 0x6b, 0x0d, 0x59, 0x07, 0xcc, 0xcc, 0xcc}};
constexpr Function kJoint = {0xc44c10, {0xe9, 0x7b, 0xa6, 0x90, 0x07, 0xcc, 0xcc, 0xcc}};       // where a bone is, as a matrix
constexpr Function kPlayerLook = {0x1d92380, {0xe9, 0x8b, 0x8e, 0xdd, 0x0b, 0xcc, 0xcc, 0xcc}};
constexpr Function kShiftShot = {0x1d6e0a0, {0xe9, 0x2b, 0xc1, 0xdc, 0x0b, 0xcc, 0xcc, 0xcc}};  // moves the start and tilts the way, as the weapon's values say
constexpr Function kMeetLook = {0x1d6a8e0, {0x48, 0x89, 0x5c, 0x24, 0x18, 0x55, 0x56, 0x57}};   // turns it to what is under the crosshair
constexpr Method kRigidPush = {0x4237c10, 0xba4fb0};    // CRigidPhysComponent: its method kSetVelocityIndex
constexpr int kThrownByWeapon = 0xC8;                // in a CWeaponThrowStrategy: the handle of what will fly
constexpr uint32_t kThrowUse = 0x43f33e0;             // table of CGadgetUseThrowStrategy
constexpr int kThrowAiming = 0x8C, kThrowHeld = 0x98;  // whether a throw is aimed, and the handle of what will fly
// Works out the start, the speed and the spin of a throw. The game does it for the throw itself and for its own
// line that shows the way in one of its modes.
constexpr Function kAimThrow = {0x1ad0370, {0x40, 0x55, 0x53, 0x57, 0x41, 0x56, 0x48, 0x8d}};
constexpr int kThrowFrom = 0x68, kThrowSpeed = 0x74;
constexpr float kThrowGravity = 9.807f;                   // from 0x1b6790. Nothing slows the thrown thing down
// What a ray stops at is a mask: bit n is for bodies in layer n + 1, and layer 0 always counts. The game's own line for
// throws uses 0x23, so layers 1, 2 and 6. That leaves out leaves, which stop the camera, but also the terrain, so it
// looks at the terrain's height as well: (unused, x, y), and -1 where there is none. The pointer is null without terrain.
constexpr uint32_t kThrowRays = 0x23;
constexpr uint32_t kBulletRays = 0x1fbb;             // what the bullets' own rays look at: people and the terrain too, but no leaves
constexpr int kLayerBits = 15;                       // the lowest bits of the mask
constexpr int kAllHits = 0x12;                       // the kind of test that gives everything on the way. With bit 0 set only the nearest
constexpr Function kTerrainHeight = {0x5dbaa0, {0x0f, 0x28, 0xc1, 0x0f, 0x28, 0xca, 0xe9, 0x05}};
constexpr uint32_t kTerrain = 0x4f744b8;
// The updates of things that fly by themselves: CSimpleProjectile, CProjectile, CArrow and CRocket.
constexpr Method kFlyers[] = {{0x443ce88, 0x1e20770}, {0x43ff688, 0x1e20200}, {0x442dec8, 0x1d2fc60}, {0x443b588, 0x1e20250}};
enum FlyerKind { kSimple, kPlain, kArrow, kRocket };
constexpr FlyerKind kFlyerKinds[] = {kSimple, kPlain, kArrow, kRocket};
constexpr int kFlyerClasses = 4, kFlyerIndex = 38;
// Bit 0 of the flags: it was shot. The age is in seconds since then. The owner is a handle's number, and with rockets the handle.
constexpr int kFlyerFlags = 0xA9, kSimpleAge = 0xB8, kSimpleOwner = 0xC0;
constexpr int kArrowFlags = 0x129, kArrowState = 0x12C, kArrowAge = 0x1BC, kArrowOwner = 0x1C0;
// An arrow flies in two parts, which are its states 1 and 2: first straight ahead, then it falls. The first one ends after
// a distance from the start, or with another setting after a time that depends on how far the bow was drawn.
constexpr uint8_t kArrowSticks = 4;  // of the flags
constexpr int kArrowStraight = 0x1F0, kArrowDrawn = 0x238, kArrowValues = 0x230, kArrowAddedGravity = 0x670;
constexpr int kArrowByDistance = 0x11C, kArrowTime = 0x124, kArrowFalls = 0x128;  // of the values
constexpr int kWorldGravity = 0x10C;  // of the physics world. A body with a gravity of -1, -1, -1 takes this

constexpr int kRocketState = 0xAC, kRocketAge = 0x1C4, kRocketOwner = 0x1D0;                    // state 3 and 4: the engine runs
constexpr Function kRigidOf = {0xf48d00, {0xe9, 0xbb, 0xff, 0x4c, 0x08, 0xcc, 0xcc, 0xcc}};     // CParticlePhysComponent, or null
// Its rigid body: the component has the game's object for it, that has the one that keeps place and speed, and that has Havok's
// hkpRigidBody. Which method gives the speed tells where the second one is. The damping is the upper half of a float.
constexpr int kThingBody = 0xE8, kBodySpeedIndex = 42, kBodyState = 0x58, kBodyStateOther = 0xC0, kStateHavok = 0xB8;
constexpr uint32_t kBodySpeed = 0x78f0a0, kBodySpeedOther = 0x78eff0, kStateTable = 0x41bb170, kHavokBodyTable = 0x47fbda8;
constexpr int kHavokDamping = 0x214;
constexpr int kSetVelocityIndex = 56, kGetVelocityIndex = 58;  // methods of that
constexpr int kRigidBody = 0x150, kBodyGravity = 0xF0;         // gravity: only the part that goes up, so it is negative
constexpr Function kPlaceEntity = {0xceaff0, {0xe9, 0xeb, 0x00, 0x00, 0x00, 0xcc, 0xcc, 0xcc}};
constexpr Function kTurnEntity = {0xce9420, {0x45, 0x33, 0xc0, 0xe9, 0x08, 0x00, 0x00, 0x00}};
constexpr Function kAnglesOf = {0x252c00, {0xe9, 0x2b, 0xa2, 0xad, 0x05, 0xcc, 0xcc, 0xcc}};
constexpr Function kFaceArrow = {0x1d21c60, {0x48, 0x8b, 0xc4, 0x48, 0x89, 0x78, 0x20, 0x55}};  // turns an arrow to where it flies
constexpr int kHitNormal = 0xC;
constexpr int kHitSize = 0x30, kHitBody = 0x18;  // in the ray's result: the place first, and the number of the body
constexpr int kStrategyWeapon = 0x50, kWeaponOwner = 0x70, kFlying = 0x7A8;  // the list: pointer, space, count
constexpr int kBulletSize = 0x80;
// Where the player looks: three angles in radians, up, sideways and around. The scripts' function
// SetPlayerLookAnglesFromAngles uses the last two of these, the second one for a pawn that stands on something turned.
constexpr Function kLookOf = {0x1ba2070, {0xe9, 0x7b, 0x28, 0xfe, 0xff, 0xcc, 0xcc, 0xcc}};
constexpr Function kGetLook = {0x1a562e0, {0xe9, 0x7b, 0xd5, 0x6a, 0x0a, 0xcc, 0xcc, 0xcc}};
constexpr Function kLocalLook = {0x1a94d80, {0xe9, 0xeb, 0x4e, 0x6f, 0x0a, 0xcc, 0xcc, 0xcc}};
constexpr Function kSetLook = {0x1a76920, {0xe9, 0x1b, 0x86, 0x6d, 0x0a, 0xcc, 0xcc, 0xcc}};
// How a bullet falls: values of the strategy, each times one of the weapon.
constexpr int kWeaponStrategy = 0x1E0, kEntityShown = 0xE8;  // of the weapon, and of its entity: the highest bit
constexpr float kOnTarget = 0.12f;                           // meters beside the target that still count as on it
constexpr int kStrategyValues = 0xC0, kGravity = 0x518, kFallsFrom = 0x51C, kWeaponGravity = 0x7E0, kWeaponFallsFrom = 0x7E4;
constexpr int kBulletStep = 0x1C, kBulletVelocity = 0x34, kBulletAge = 0x4C, kBulletLife = 0x50, kBulletFlown = 0x54;
constexpr int kBulletEnergy = 0x64, kBulletLastBody = 0x68;  // the body it hit last
// Of the strategy: what a bullet loses for each hit is this times a number of the thing, which is the second one for what stops everything.
constexpr int kEnergyCost = 0x710;
constexpr float kMostCost = 999999;
// That energy is the damage of the shot: this is what a weapon gives its bullets, before what is attached to it adds more.
constexpr int kShotDamage = 0x430;
// The number of a thing is in its material, which each hit of a ray names. Bodies of one kind stop everything, and what
// has no material costs the usual. What was hit just before is free, but not another part of a vehicle.
constexpr Function kMaterialOf = {0xd01a90, {0xe9, 0x9b, 0xe1, 0xba, 0x07, 0xcc, 0xcc, 0xcc}};  // (number in the hit), or null
constexpr Function kVehicleClass = {0xef8cf0, {0xe9, 0xdb, 0x6a, 0x21, 0x08, 0xcc, 0xcc, 0xcc}};
constexpr int kHitPart = 0x22, kHitMaterial = 0x23, kResistance = 0x50;
constexpr int kBodyKindIndex = 2, kStopsAll = 5, kUsualCost = 100;
constexpr int kFliesSlowly = 0x510;  // value of the strategy: without it the game's own bullets arrive at once

// The name of what somebody holds: an inventory has the number of the item in each hand, the item points to
// its description, and that has the number of a text in the game's language.
constexpr Function kInventoryClass = {0xf64790, {0xe9, 0xcb, 0xab, 0x51, 0x08, 0xcc, 0xcc, 0xcc}};
constexpr uint32_t kInventoryTable = 0x447d7e8, kDescriptorTable = 0x447bc78;  // CInventoryComponent, CItemDescriptor
constexpr int kHeldIndex = 89;  // its method that reads the number of the item in a hand, from this list:
constexpr int kHeldItems = 0xA8, kItemDescriptor = 0x28, kDescriptorData = 0x48, kDisplayName = 0x28;
constexpr Function kTranslate = {0x2fa1eb0, {0x40, 0x53, 0x48, 0x83, 0xec, 0x30, 0x48, 0x8b}};
constexpr uint32_t kTexts = 0x4fafd08;  // a pointer that kTranslate reads

// The player's needs: CFCXCountersComponentPlayer. Its method for the speed is called in each update and works out how fast
// the player walks (a factor) and sprints (two speeds, tired or not) in the pawn's state. The second table is of
// CFCXCountersComponentPlayerMP, made from the first class, whose method calls the first one without its table.
constexpr Function kPlayerCountersClass = {0xfd44c0, {0xe9, 0xbb, 0xc4, 0x74, 0x08, 0xcc, 0xcc, 0xcc}};
constexpr Method kSpeed[] = {{0x42e0490, 0x11a3190}, {0x42e3828, 0x11a3370}};
constexpr int kSpeedIndex = 141, kSpeeds[] = {0x94, 0xDB0, 0xDB4};
// How high the player jumps, in meters. The state holds the usual height and the one that counts, the pawn the one that
// a script asked for, or 0. 0x1ba05fd and 0x1be13a0 write the one that counts, 0x1bac7e0 reads it.
constexpr int kJumpUsual = 0x80, kJumpNow = 0x7A8, kJumpAsked = 0x2B50;
constexpr int kStamina = 0x428, kOxygen = 0x468, kOxygenMask = 0x470;  // pointers to values with:
constexpr int kAttributeValue = 0x18, kAttributeMost = 0x1C;
// In the rules beside god mode: other than 0 when the senses of the AI pass over the player. Read by 0x181d020.
constexpr int kPlayerIgnored = 0x60;
// The game's clock, and how fast it goes as a double. The scripts' function SetSlowMotion writes it.
constexpr uint32_t kClock = 0x4eb59f8;
constexpr int kTimeScale = 0x70;
// The state for fishing: a table of a base class inside of it, how whole the line is and for how long it has been at 0.
constexpr Method kFishing = {0x44b3ec0, 0x211b044};
constexpr int kFishingBase = 0x438, kLineHealth = 0x27C, kLineBreaks = 0x3D4;
// Countdowns. Activities have objectives that can have one, and a method that is called while they run. The others
// have a name and are kept in a tree like the one for items.
constexpr Method kActivity = {0x464d558, 0x2e0b9a0};
constexpr int kActivityIndex = 26, kActivityState = 0x34, kActivityRuns = 0x20, kObjectives = 0x68, kObjectiveTimer = 0x58;
constexpr int kTimerLimit = 0x1C;
constexpr Function kAddToLimit = {0x2e18870, {0x40, 0x53, 0x48, 0x83, 0xec, 0x40, 0x48, 0x8b}};
constexpr uint32_t kNamedTimers = 0x4fae588;
constexpr int kTimerTree = 0x50, kTimerSeconds = 0x40, kTimerFlags = 0x48;  // flags: 1 runs, 2 counts up
constexpr Function kSetTimer = {0xd7dae0, {0xe9, 0xdb, 0x26, 0xcb, 0x07, 0xcc, 0xcc, 0xcc}};
// Items: how many there are, how many more fit, and whether something can be crafted.
constexpr Method kQuantity = {0x447d7e8, 0x1f42630}, kSetQuantity = {0x447d7e8, 0x1f63cd0}, kRoom = {0x447d7e8, 0x1f42770}, kCanCraft = {0x447d7e8, 0x1f2ce90};
constexpr int kSetQuantityIndex = 53, kQuantityIndex = 54, kRoomIndex = 56, kCanCraftIndex = 145;
constexpr int kProduct = 0x58;                        // in a recipe
constexpr int kCrafted = 12, kSold = 18;              // reasons of kRemoveItem
constexpr uint32_t kSpecialItems = 0x5059f48;
constexpr int kMoneyItem = 0x28A8;
constexpr int kFullPurse = 999999;
constexpr uint32_t kPotionItem = 0x447c530;           // second table of CInventoryItemPotion, a homeopathic
constexpr int kPotionActive = 0x60, kPotionSeconds = 0x64;
constexpr Function kAbilitiesClass = {0xfd50f0, {0xe9, 0x8b, 0x22, 0x75, 0x08, 0xcc, 0xcc, 0xcc}};
constexpr uint32_t kAbilitiesTable = 0x43e3ca8;       // CFCXPlayerAbilitiesComponent
constexpr int kPerkPoints = 0xE8, kEnoughPerks = 999999;
// The shop: a list of things, why each can be locked, and a state for each number: 0 locked, 1 for sale, 3 owned.
constexpr uint32_t kShop = 0x4fd27b8, kShopStates = 0x507aa10;
constexpr int kShopList = 0x58;
constexpr Function kShopState = {0xde24d0, {0xe9, 0x5b, 0xb2, 0xe2, 0x07, 0xcc, 0xcc, 0xcc}};
constexpr int kProgressLocks[] = {0x220, 0x221, 0x248, 0x2F0, 0x388};  // found, quests, resistance level, outposts, perks
constexpr int kPaidLocks[] = {0x3C0, 0x3C1, 0x3C9};                    // online, Ubisoft Club, a paid add-on
constexpr int kDlcFlag = 0x3C8, kDlcNumber = 0x3C4;

// Jumping. What reads the player's keys asks whether a jump is possible, and then tells the pawn a wish that ends by itself.
constexpr Function kCanJump = {0x1b96de0, {0xe9, 0xdb, 0xd3, 0x9b, 0x0a, 0xcc, 0xcc, 0xcc}};
constexpr Function kWish = {0xeecc90, {0xe9, 0x4b, 0x12, 0x20, 0x08, 0xcc, 0xcc, 0xcc}};
constexpr Function kInputOf = {0x1bac780, {0xe9, 0x2b, 0x41, 0x9e, 0x0a, 0xcc, 0xcc, 0xcc}};
constexpr int kInputPawn = 0x240, kWishToJump = 0x35;
constexpr int kWishToShoot = 7, kWishToStun = 0x18;
constexpr Function kWants = {0xf01e70, {0xe9, 0x8b, 0xb5, 0x22, 0x08, 0xcc, 0xcc, 0xcc}};  // whether a pawn has a wish
constexpr float kShootWishTime = 0.06f;               // told again in each frame, so this is how long it goes on after that
constexpr float kJumpWishTime = 0.1f;                 // what the game uses for the key
constexpr DWORD kLandingTime = 1000;                  // how long after a landing the wish is still told, in milliseconds
// Being knocked down, the player's CStateStun. Explosions, hits, a used up stun health and crashes all tell wish 0x18. The
// game keeps a list with one entry for each state, and asks the function at +0x48 of it whether the pawn has to go there.
constexpr uint32_t kStateEntries = 0x508dc70, kStunEntry = 0x44c4818;  // the list, and the table of the entry for CStateStun
constexpr int kStateMustEnter = 0x48;
constexpr Function kMustStun = {0x2095f80, {0x48, 0x89, 0x5c, 0x24, 0x08, 0x57, 0x48, 0x83}};
// CStateInAir. When the fall ends, it is told how hard that was: 0 as after a jump, 1 to 3 with an animation, 4 and 5 are deadly.
// Everything that a hard landing does follows from that number: the animation, the weapon that goes down, the held view.
constexpr Method kLanded = {0x449d718, 0x2028cf0};
constexpr int kLandedHow = 0x10, kLandedBases = 0x10, kLandedPawn = 0x18;  // the number, in what it is told; then in the state
constexpr int kHardLanding = 1, kDeadlyLanding = 4;
constexpr Function kFallHurts = {0x1bdef70, {0x48, 0x8b, 0x89, 0x68, 0x2a, 0x00, 0x00, 0xe9}};  // pawn, deadly, how much
constexpr Function kFallLimits = {0x1ba7290, {0xe9, 0x5b, 0xfc, 0x9d, 0x0a, 0xcc, 0xcc, 0xcc}};
constexpr Function kWithPerks = {0x1426100, {0xe9, 0x2b, 0x02, 0x39, 0x09, 0xcc, 0xcc, 0xcc}};   // changes a value by a stat
constexpr int kFallDamage = 0x14, kFallDamageStat = 0x46, kPawnPerks = 0x18;  // three amounts, for 1 to 3
constexpr uint32_t kDecidesDamage = 0x4cc8fac;                                // off for a guest in co-op
// The same state while a long fall lasts: what may be done meanwhile, and which states may stay. It takes the weapon away.
constexpr Method kFallAllows = {0x449d720, 0x2020ac0}, kFallKeeps = {0x449d720, 0x2035594};
constexpr int kKeepsIndex = 2, kFallBases = -0x80, kFallPawn = -0x78;
constexpr int kStopsInFall[] = {1, 9, 0x22}, kHolsterInFall = 0x4F, kWeaponInHand = 0x15;
constexpr Function kMotionOf = {0xf48950, {0xe9, 0x0b, 0xe7, 0x4c, 0x08, 0xcc, 0xcc, 0xcc}};
constexpr int kMotionBody = 0x4E0, kInAirIndex = 87;
// The buttons that are bound to the player's actions, for the keyboard, the mouse and controllers alike. The player's bindings
// are found from a list of players. Each binding has a level, the buttons and the actions they are for, by the CRC-32 of the name.
constexpr uint32_t kPlayers = 0x4fb3110;
constexpr int kPlayersList = 8, kPlayersCount = 0x14, kPlayerInputs = 0x248;
constexpr int kBindings = 0x1528, kBindingSize = 0x78, kBindingLevel = 4, kBindingButtons = 0x28, kBindingActions = 0x60, kBindingOn = 0x74;
constexpr int kActionSize = 0x24;
constexpr uint32_t kJumpAction = 0xa7b30616;
constexpr Function kInputDevices = {0x2746a0, {0xe9, 0x9b, 0x1b, 0xb3, 0x05, 0xcc, 0xcc, 0xcc}};
constexpr Function kButtonValue = {0x272b50, {0x40, 0x53, 0x55, 0x41, 0x57, 0x48, 0x83, 0xec}};
// CFCXCountersService: how much a hit changes the health of whoever it hits, below 0 for damage. The game applies armor, weak
// spots and what may not die after that.
constexpr Method kDamage = {0x433d090, 0x148b4e0};
// What the scripts' function KillPawn calls: the entity's number, and that of the killer.
constexpr Function kKill = {0x2faaa10, {0x48, 0x8b, 0xc4, 0x48, 0x89, 0x50, 0x10, 0x55}};
// The number of the vehicle that a person sits in, from the scripts' function GetPawnVehicle.
constexpr Function kVehicleOf = {0x2fa2c30, {0x40, 0x53, 0x48, 0x83, 0xec, 0x20, 0x48, 0x8b}};
constexpr int kCanBreak = 0x1ba;  // of CVehiclePhysComponent, a byte. The game asks for it before all damage to a vehicle
// The scripts' functions SpawnEntityFromArchetype_Legacy, GetArchetypeId, RemoveEntity and IgnoreEntityLimiter.
constexpr Function kSpawnKind = {0x2fc2a80, {0x48, 0x89, 0x5c, 0x24, 0x08, 0x57, 0x48, 0x81}};
constexpr Function kKindOf = {0x2f9e530, {0x48, 0x89, 0x5c, 0x24, 0x10, 0x57, 0x48, 0x83}};
constexpr Function kRemoveEntity = {0x2fb3140, {0x48, 0x8b, 0x09, 0x33, 0xd2, 0xe9, 0x46, 0x01}};
constexpr Function kKeepLoaded = {0x2fa6fd0, {0x40, 0x53, 0x48, 0x83, 0xec, 0x30, 0x4c, 0x8b}};
// CFCXCountersComponentAI: apart from the health it has a counter for each of three parts of the body. When one of them is
// used up, the person dies whatever health is left.
constexpr uint32_t kAiCounters = 0x42e00d0, kCounterTable = 0x42be9c8;
constexpr int kPartCounters[] = {0x228, 0x230, 0x238};
constexpr int kDamageIndex = 24, kDamageFrom = 0x50;  // the handle of who did it
// The numbered stats of a pawn: a list with the place of each one's values or -1, and a list of values. Those begin with
// the list of where they come from, then two amounts, each for above and below 0, and the most that it can be.
constexpr int kPawnStats = 0x48;
constexpr int kStatNumbers = 8, kStatValues = 0x28, kStatSize = 0x28, kListCount = 12;
constexpr int kStatParts[] = {0x10, 0x14, 0x18, 0x1C, 0x20}, kStatFactor = 0x14;
constexpr float kNoValue = 3.402823466e+38f;
constexpr int kFireInSprint = 31;                     // asked for by 0x1d74990, for reloading
constexpr Function kAddStat = {0x1414270, {0x4c, 0x8b, 0xdc, 0x49, 0x89, 0x5b, 0x08, 0x49}};
constexpr Function kRemoveStat = {0x144fd10, {0xe9, 0x1b, 0xa7, 0x3e, 0x09, 0xcc, 0xcc, 0xcc}};
// Each state that a pawn is in says whether something else may be done meanwhile. CStateShoot says no to sprinting, which
// ends the sprint with the first shot.
constexpr Method kShootAllows = {0x44bc768, 0x20dc940};
constexpr int kAllowsIndex = 1, kToSprint = 0x11;
enum { kNo, kYes, kNoOpinion };
constexpr int kSprints = 0x1A8, kAims = 0x311, kTrigger = 0x312;  // in the pawn's state; sprinting is the highest bit
constexpr int kForwardKey = 0x1CC;                                   // of the input
constexpr int kStateBases = -0x40, kStatePawn = -0x38;  // from the start of the part that is asked
// CWeapon, bCanUseWhenRunning: what reads the trigger ends the sprint for weapons without it, and asks at one place.
constexpr Method kUsableInSprint[] = {{0x44390e0, 0x1d74f70}, {0x44018e0, 0x1d74f70}};
constexpr int kUsableIndex = 42, kTriggerAsks = 0x1bc523f;
// CPawnLocomotionPlayer: whether the weapon has come up again after a sprint. Only the start of CStateShoot asks.
constexpr Method kWeaponUp = {0x43f7a98, 0x1ad1ed0};
constexpr int kWeaponUpIndex = 7, kSprintPose = 0x124;
// The game's crosshair: CFCXUILogicReticle works it out and CFCXUIElementReticle draws it. Its place is where the middle
// of the camera's lens is, which the game moves away from the middle of the screen (in the view at +0x428).
constexpr Method kReticleUpdate = {0x450b2d8, 0x239e8d0}, kShowReticle = {0x44f0a28, 0x2350350};
constexpr int kReticleUpdateIndex = 3, kShowReticleIndex = 9;
constexpr int kReticleElement = 0x2D0, kReticleAt = 0x47C;  // in the first one. Right and down, 1 is the edge of the screen
constexpr int kElementState = 0x10, kElementReady = 2, kElementShown = 0x20;
constexpr int kReticleClip = 0x98;                          // ReticleMC, which holds the lines and the dot
constexpr int kClipIsThere = 1, kClipShow = 23;             // methods of the clip
constexpr int kReticleHolder = 0x48, kReticleExtra = 0x80, kReticleExtraPlace = 0x144;
constexpr int kWeaponReticle = 0x4E4;                       // in a weapon: the same place, before it is drawn

// Depth of field. What the world looks like is mixed from layers, each with a pointer to its CEnvironmentDepthOfField.
// Behind the layers is the one of scripts, and the effects that the mix is written to, one pointer for each kind.
constexpr Function kMixBlur = {0x10bee90, {0x48, 0x89, 0x5c, 0x24, 0x08, 0x48, 0x89, 0x74}};
// The time of day, in the object at kWorldLook: seconds since midnight, how fast it goes, and whether the time beside it is the one that runs.
constexpr int kTime = 0xf28, kTimeSpeed = 0xf24, kOtherTime = 0x6d2;
constexpr Function kSetTime = {0x10e6f90, {0xe9, 0xbb, 0x35, 0x97, 0x08, 0xcc, 0xcc, 0xcc}};
constexpr uint32_t kWorldLook = 0x4ccbff8, kBlurTable = 0x4162390, kBlurPlace = 0x4ebadc4;  // the place among the effects
constexpr int kLookLayers = 0xB60, kLayerSize = 0x110, kLayerBlur = 0x40, kLookScriptBlur = 0xD78, kLookEffects = 0x1110;
constexpr int kBlurOn = 8;       // after it: focus distance, end of the near blur, start of the far one, circle of confusion
constexpr int kMixOn = 0x10 - 8;  // the pointer goes to its second table

// What the renderer needs to know about the world. The function returns the copy that may be written in this frame. In it are
// the color and the brightness (in steps of twice as bright) of burning things, from CRenderWorldSettings.
constexpr Function kWorldForDrawing = {0x3e7370, {0xe9, 0x4b, 0x6a, 0x18, 0x06, 0xcc, 0xcc, 0xcc}};
constexpr int kBurnColor = 0x118, kBurnGlow = 0x138;
constexpr int kBurnMiddle = 0x15C, kBurnEdge = 0x160;  // how wide the glowing line and its soft edge are

// The game's HUD. CFCXHudService holds a list of players, each with two movies and 18 parts with their reasons to be hidden.
// CUILayoutFire draws one layout of the newer UI.
constexpr uint32_t kHudService = 0x508e798;
constexpr Method kHudShowAll = {29 * 8, 0x244b890};         // the first number is the place in the table of the service
constexpr int kHudPlayers = 0x60, kHudPlayerSize = 0x18;
constexpr int kHudMovies[] = {0x8, 0x28}, kHudReasons = 0x88;
constexpr uint64_t kHudGameHides = 0x20;                    // the reason that the game sets when it hides everything
constexpr Function kShowMovie = {0x8edc10, {0xe9, 0x9b, 0x37, 0x05, 0x07, 0xcc, 0xcc, 0xcc}};
constexpr Function kHideMovie = {0x8e76d0, {0xe9, 0x7b, 0xd0, 0x04, 0x07, 0xcc, 0xcc, 0xcc}};
constexpr Method kLayoutRender = {0x41e5ea8, 0x8ebd20};
constexpr int kLayoutRenderIndex = 8, kLayoutMovie = 0x30, kLayoutPicture = 0x38, kPictureClear = 29;
// The colors of its parts. A clip has a color that its picture is multiplied with: four numbers to add, then four factors.
constexpr Method kClipSetColor = {0x41e61a0, 0x8efc80}, kClipGetColor = {0x41e61a0, 0x8d9070};
constexpr int kClipSetColorIndex = 52, kClipGetColorIndex = 53;
constexpr uint32_t kElementUpdate = 0x23991e0;               // the same one for all classes of CFCXUIFireElement
constexpr Method kHudWeaponUpdate = {0x44f7b70, 0x2497980}, kHudInteractionUpdate = {0x44f85d0, 0x2496d90};
constexpr int kElementMovie = 0x28;                          // what holds the movie, the same as in its layout
// The whole movie of a layout, down to its level 0 and the clip that has all others in it.
constexpr Function kSetPieceColor = {0x343bec0, {0x83, 0x49, 0x6c, 0x02, 0x83, 0x79, 0x58, 0x00}};
constexpr Function kTouchPiece = {0x343ba90, {0x48, 0x89, 0x5c, 0x24, 0x08, 0x57, 0x48, 0x83}};  // so that a kept picture of it is drawn again
constexpr Function kLockMovie = {0x33d3470, {0x48, 0x8b, 0x09, 0x48, 0xff, 0x25, 0x9e, 0x60}};
constexpr Function kUnlockMovie = {0x33d5a90, {0x48, 0x8b, 0x09, 0x48, 0xff, 0x25, 0x76, 0x3a}};
constexpr int kLayoutState = 0xC, kLayoutReady = 4, kLayoutHolder = 0x48;
constexpr int kFileLock = 0x50, kFilePlays = 0x90, kFileLoaded = 0x228, kFileProblem = 0x258;
constexpr int kCoreLevel = 8, kCoreStage = 0x740, kLevelRoot = 0xB0, kClipAbove = 0xA8, kClipLevel = 0xC8;
constexpr int kCoreFrame = 0x42C, kCoreCamera = 0x710;       // left, right, top and bottom of the movie, and what turns that into pixels
// Everything in a movie is such a clip or a smaller piece. Its place on the screen is left, right, top and bottom in pixels.
constexpr int kPieceColor = 0x58, kPiecePlace = 0x74, kPieceNext = 0xB0, kPieceInside = 0xB8, kPieceWhat = 0xC0, kPieceMask = 0x126, kPieceFlags = 0x12C;
constexpr int kWhatKind = 0xD2, kKindShape = 0, kKindBitmap = 1, kKindText = 4, kKindMorph = 7, kKindInput = 9, kKindOther = 0x60;  // the last stands for another one, at +0
constexpr int kNowhere = int(0x80000000);
constexpr int kHudUpdateIndex = 4;                           // in all of them
constexpr int kClipHandle = 0x18, kNodeFile = 0x30, kFilePlayer = 0x10;

// ---------------------------------------------------------------- gravity, NoClip, travel, weather and screen effects

// CCharacterPhysComponent: what moves a person. Its body is at kMotionBody, with a table of its own, and holds the part with the numbers.
constexpr Method kSolidMethod = {0x4237638, 0xba0b40};   // (component, on): whether the person is in the world of physics
constexpr Method kBodyGravityMethod = {0x41bb418, 0x76fd40};  // (body, three floats)
constexpr int kSolidIndex = 62, kBodyGravityIndex = 100;
constexpr int kIsSolid = 0x5D1, kBodyNumbers = 0x50, kBodyPull = 0x294;
constexpr int kStateSpeed = 0x598;                       // in the pawn's state: the speed of the person in the world, three floats
// Havok's world, for everything else that falls.
constexpr int kWorldHolder = 0x118, kHavokWorld = 0x28, kHavokPull = 0x20;
constexpr uint32_t kHavokWorldTable = 0x47fb7d8;
constexpr int kSidewaysKey = 0x1D0;                      // of the input, beside kForwardKey

// The wingsuit's body. It has a copy of the settings for this flight, and its speed.
constexpr Method kWingStep = {0x41bdc38, 0x72f5f0};
constexpr int kWingStepIndex = 84, kWingSettings = 0x438, kWingSettingsSize = 0x158, kWingSpeed = 0x598, kWingBody = 0xB8, kWingState = 0x5CC, kWingFlies = 1;
constexpr int kWingPitch = 0x20, kWingDive = 0x30, kWingRollTurn = 0x34, kWingTurnAcc = 0x38, kWingSink = 0x48, kWingLowSink = 0x50, kWingMost = 0x60;
constexpr int kWingPitchUp = 0x144, kWingPitchBack = 0x148;
constexpr float kWingCap = 27.77f;                       // meters per second along the ground, which the function itself does not go beyond
constexpr int kRigidPlace = 0x1A0, kRigidMotion = 0x150, kRigidSpeed = 0x230, kSetRigidSpeedIndex = 19;  // in Havok's rigid body. The method is one of the motion

// CTeleport: fill in, change, execute.
constexpr Function kTravelDefaults = {0x17df250, {0xe9, 0x8b, 0xee, 0xea, 0x09, 0xcc, 0xcc, 0xcc}};
constexpr Function kTravel = {0x17d6150, {0x4c, 0x8b, 0xc1, 0x48, 0x8d, 0x15, 0x1e, 0xb7}};
constexpr Function kTextAllocator = {0x1cf140, {0xe9, 0x6b, 0xcf, 0x00, 0x00, 0xcc, 0xcc, 0xcc}};
constexpr int kTravelSize = 0x78, kTravelTo = 0x20, kTravelLoads = 0x54, kTravelFindsGround = 0x56, kTravelText = 0x60;
// The marker that the player puts on the map.
constexpr Function kPlayerNumber = {0x1750eb0, {0xe9, 0x1b, 0xb4, 0xbe, 0x09, 0xcc, 0xcc, 0xcc}};
constexpr Function kPlayersMarker = {0x17d9cc0, {0xe9, 0x6b, 0x22, 0xea, 0x09, 0xcc, 0xcc, 0xcc}};
constexpr int kMarkAt = 4, kMarkState = 0x10, kMarkOn = 0x18;
// CMapObjectiveMarkerManager: all markers by their number, and a tree with those of the current objectives.
constexpr uint32_t kMarkers = 0x5061c60;
constexpr int kMarkerPlaces = 0xE0, kMarkerPlaceCount = 0xD8, kObjectiveTree = 0x168, kTreeRoot = 0x10, kTreeKey = 0x20;
constexpr int kMarkerAt = 0x138;
// CFCXOpenWorldManager has the outposts, each with a CSafeHouseComponent.
constexpr uint32_t kOpenWorld = 0x5059f20;
constexpr Function kOutpostClass = {0xfd6ea0, {0xe9, 0xfb, 0x0a, 0x76, 0x08, 0xcc, 0xcc, 0xcc}};
constexpr int kOutposts = 0x3B8, kOutpostState = 0xB0, kOutpostHostile = 1, kOutpostMarker = 0xB8;
// CFCXPauseService: two switches that both have to be on for fast travel. CFogOfWarService: a bit for each place, 1 = uncovered.
constexpr uint32_t kPauseService = 0x5055150, kFogOfWar = 0x4fd2838;
constexpr int kTravelAllowed[] = {0x16C, 0x16D};
// The map's page (CModifierWorldMap) works in steps, each with a function that is called in every frame. This is the step with the
// free cursor. The game's own question "travel there?" is made of a title, a text and buttons, and kept in a store of values.
constexpr Method kMapStep = {0x4cd7dc0, 0x252cee0};
constexpr uint32_t kGameTexts = 0x505cb90, kStore = 0x4f84958, kQuestionKey = 0x4fbd784;
constexpr int kMapHovered = 0xB28, kMapPressed = 0xB3E, kMapQuestion = 0x1320, kMapBusy[] = {0x1338, 0x1178};
constexpr int kTravelTitle = 0x27412, kTravelQuestion = 0x16c58;
constexpr int kButtons = 0x20, kButtonSize = 0x38, kButtonCall = 0x18;
constexpr Function kMapCursor = {0x2516990, {0x48, 0x89, 0x5c, 0x24, 0x08, 0x57, 0x48, 0x83}};
constexpr Function kMapByAir = {0x250f3e0, {0xb2, 0x01, 0xe9, 0xc9, 0x6a, 0x00, 0x00, 0xcc}};
constexpr Function kMapByLand = {0x250fbf0, {0x33, 0xd2, 0xe9, 0xb9, 0x62, 0x00, 0x00, 0xcc}};
constexpr Function kMapButtons = {0x250fc00, {0x48, 0x8b, 0xc4, 0x55, 0x57, 0x48, 0x8d, 0xa8}};
constexpr Function kQuestionStarts = {0x1801900, {0xe9, 0x7b, 0x69, 0xee, 0x09, 0xcc, 0xcc, 0xcc}};
constexpr Function kQuestionEnds = {0x1803ae0, {0xe9, 0x8b, 0xa3, 0xee, 0x09, 0xcc, 0xcc, 0xcc}};
constexpr Function kGameText = {0x174f080, {0xe9, 0x2b, 0x56, 0xbe, 0x09, 0xcc, 0xcc, 0xcc}};
constexpr Function kStoreLocks = {0x8d17d0, {0x48, 0x8d, 0x4a, 0x0c, 0xe9, 0x07, 0x00, 0x00}};
constexpr Function kStoreReads = {0x8d9630, {0x48, 0x8b, 0x02, 0xc3, 0xcc, 0xcc, 0xcc, 0xcc}};
constexpr Function kStoreFrees = {0x8d6cd0, {0x48, 0x8d, 0x4a, 0x0c, 0xe9, 0x07, 0x00, 0x00}};
constexpr Function kStoreFinds = {0x8e3a40, {0xe9, 0xfb, 0x20, 0x04, 0x07, 0xcc, 0xcc, 0xcc}};
constexpr Function kStoreWrites = {0x8d1b80, {0xe9, 0x8b, 0xf0, 0x01, 0x07, 0xcc, 0xcc, 0xcc}};
constexpr Function kStoreWritten = {0x8d6e50, {0xe9, 0x6b, 0x7f, 0x02, 0x07, 0xcc, 0xcc, 0xcc}};
constexpr Function kStoreTells = {0xeece00, {0xe9, 0xfb, 0x1b, 0x20, 0x08, 0xcc, 0xcc, 0xcc}};
constexpr Function kSetQuestion = {0x250ae30, {0x48, 0x89, 0x5c, 0x24, 0x08, 0x48, 0x89, 0x74}};
constexpr Function kShowQuestion = {0x2158aa0, {0x48, 0x89, 0x5c, 0x24, 0x08, 0x48, 0x89, 0x74}};
constexpr Function kLeaveMap = {0x1606270, {0x48, 0x89, 0x5c, 0x24, 0x08, 0x57, 0x48, 0x83}};
constexpr int kFogBits = 0x40, kFogSize = 0x20000;

// The storm, in the object at kWorldLook: how strong, and a value that goes from one to another in some seconds.
constexpr Function kStartStorm = {0x10e7630, {0xe9, 0x4b, 0x4e, 0x97, 0x08, 0xcc, 0xcc, 0xcc}};
constexpr Function kStopStorm = {0x10caa40, {0xe9, 0x2b, 0xf1, 0x95, 0x08, 0xcc, 0xcc, 0xcc}};
constexpr int kStorm = 0xD40, kStormTo = 0xD48, kStormNow = 0xD54, kStormSky = 0x130, kSkyStarts = 6, kSkyStops = 7;

// CPostFxManager: ten running effects for each player.
constexpr Method kEffectsStep = {0x4406380, 0x1bed3f0};
constexpr int kEffectsStepIndex = 9, kEffectPlayers = 0x198, kEffectPlayerSize = 0x18, kEffectCount = 10, kEffectSize = 0xA0;
constexpr int kEffectShown = 8;
// The parts of an effect: blur, burned colors, color mask, split colors, distortion. Then exposure and bloom.
constexpr Method kClipWeigh[] = {{0x4298fd0, 0xf32190}, {0x4299450, 0xf32250}, {0x42998d8, 0xf32280}, {0x4299b18, 0xf32310}, {0x4299690, 0xf324e0}};
constexpr Method kLightStart[] = {{0x42989e0, 0xf30dd0}, {0x4298be0, 0xf30590}}, kLightStop[] = {{0x42989e0, 0xf31780}, {0x4298be0, 0xf312e0}};
constexpr int kClipWeighIndex = 65, kLightStartIndex = 36, kLightStopIndex = 39, kPartAbove = 0x28, kClipWeight = 0x90;

}  // namespace entities

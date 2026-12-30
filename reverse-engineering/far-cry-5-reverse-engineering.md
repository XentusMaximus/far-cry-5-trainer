# Far Cry 5: reverse engineering notes

What was found out about the game while building the trainer, for continuing the work later. Last updated 2026-12-30.

- **Build:** `FC_m64.dll` with time stamp 1743608884, 250,234,888 bytes, SHA-256 `00833fae4d5d70213158a146ca98439b28a8e962b934885ecccd906204880af2` (Ubisoft Connect). **Every address below is only right for this build and the Ubisoft+ one, see section 1.**
- **Addresses** are offsets from the start of `FC_m64.dll` in memory. In a disassembler add the image base `0x180000000`.
- **Status:** "seen" means that it works in the real game. "From code" means that it was read in the code or tested with made-up objects only. Where nothing is said, the trainer uses it in the real game without errors.
- The addresses are in the trainer's `src\game\addresses.h`. The code that uses them is in `src\game` (reading the game) and in `src\cheats`, one file for each feature. Direct3D is in `src\cheats\visuals.cpp`, `src\game\shaders.cpp` and `src\game\dxbc.cpp`.

Files next to this one, all made by scanning the DLL:

| File | Content |
|---|---|
| `classes.csv` | 10,309 class names with their class getters, method tables for 8,628 of them, and the class each one is built on (parent, for 10,056). Some small classes share code, so a parent can be the name of a sibling |
| `script-functions.csv` | 1,161 functions that the game's scripts can call, by name, with what they take and return and the game function behind them. What they take is read from the type checks and is only rough |
| `settings.csv` | 1068 settings of the engine and the game with class, offset and often the developers' description |
| `render-options.csv` | the 240 graphics options with their offset from the live settings at `0x4EB73E8` (section 11) |
| `start-options.csv` | options for the command line (section 12a) |
| `services.csv` | 119 services (single objects such as the unlocks) with the address of the pointer to each |
| `enums.csv` | 972 lists of options with the names of their values, such as `UiSafehouseStateEnum`. 1,296 of the 7,126 values are blank because they could not be read |
| `properties.csv` | 2,882 names of settings with their offset in the object, such as `fRecoilMaxPitch` |
| `properties-with-tooltips.csv` | 17,598 names of settings with the function that registers them and their offset, 5,160 with the developers' own explanation. The longer list, but some rows pair a name with the wrong text or number |
| `functions.zip` | **all 274,703 functions that were found**, one line each, with name, game system, texts and callers. Explained in section 3a |
| `ghidra-functions.txt` | the 57,371 names from it for Ghidra, in the same form as `ghidra-symbols.txt`. The import has not been tried |
| `ghidra-symbols.txt` | the names above as `name address type`, meant for Ghidra's `ImportSymbolsScript.py`. That import has not been tried |

## 1. The file and how to read it

- `FarCry5.exe` is only a small starter. The game is in `FC_m64.dll`. The engine is Dunia.
- The section names are misleading: `.reloc` (0x1000 to 0x4108C00) holds plain code, `.xtls` (from 0x4109000) constants and method tables, `.sbss` (from 0x4CB9000) changing data.
- Many functions are only a jump (`E9`) into `.xpdata`, from 0x57CE000. That code is often shuffled and harder to read. Follow the jump, but call the first address.
- `.pdata` is not the usual exception table; take its place from the PE header. It gives the start and end of nearly every function, also chained parts.
- C++ RTTI names exist for only about 840 types. Instead, the engine's own classes have **class getters** (see below) that contain their names.

**The Ubisoft+ version** is in `bin_plus` instead of `bin`. Its `FC_m64.dll` has the time stamp 1743611148 and 307,797,512 bytes. It was built from the same code 38 minutes later. Compared byte by byte:

- Tables, data and the plain code are at the same places, so all addresses in these notes also fit there. The changing data (`.sbss`) is the same.
- The protected code from 0x57CE000 on is laid out differently. So a function that is only a jump has another jump target. Compare the `E9` and the padding behind the jump, not the target.
- Some of the section names differ. Do not look for sections by name.
- 34 short ranges of the plain code differ in other ways, such as `0x9C7AE1` and `0xD3CAA0`. No address from these notes is in or near them.
- The tests that run the game's own code pass with both files. A friend tried the trainer in the running Ubisoft+ game, and one hit kill, bunnyhop and the dark matter pattern work there. No log of that was read.

## 2. Basic objects

**Class getters and tables.** Method 1 of nearly every table returns the object's class. A class has its depth at `+0x08` and the ids of all its base classes, then its own, from `+0x10` (4 bytes each). An object is of class C when `ids[depth(C) - 1]` is C's own id.

**Lists** are `pointer, u32 space, u32 count` (count at `+0x0C`). Mask the count with `0x7FFFFFFF`.

**Handles** are small counted objects: reference count at `+0x08`, entity at `+0x10`. A component has its entity's handle at `+0x08`. `0x4CB9E70` is the handle of nobody.

**Entity**

| Offset | Meaning |
|---|---|
| `+0x08` | id, 64 bit |
| `+0x28` | link to what it hangs on; that one's handle is at link `+0xC0` |
| `+0x30`, `+0x40`, `+0x50` | right, forward, up |
| `+0x60` | position, meters, Z up. For people this is at the feet |
| `+0xA8` | components: pointer, count at `+0xB4`. The first entry is skipped |
| `+0xE8` | flags; bit 3 (value 8) = hangs on another entity |

Matrices are row vectors: `world = x * right + y * forward + z * up + position`.

**Health:** `CCountersComponentGO` `+0x48` is an object with the current value at `+0x18` and the maximum at `+0x1C` (floats). Some vehicles have 0 of 0, so do not take that for destroyed.

**Relation to the player:** `CPawnAgent + 0x298` for people (table there `0x45EAC00`), `CAnimalAgentBase + 0x2C70` for animals (table `0x452DFC8`), given to the function `0x260BFC0` with a pointer to the player's handle.

## 3. Functions

| Address | Real code | What it is |
|---|---|---|
| `0x260bfc0` | same | int Relation(relations, handle**): 0 hostile, 1 suspicious, 2 neutral, 3 friendly, 4 allied |
| `0x7e0800` | `0x7257970` | int BoneIndex(skeleton, crc32*): number in the skeleton or -1 |
| `0x7e0ad0` | `0x7258530` | bool BonePosition(skeleton, index, float[3]): in the space of the body |
| `0xada170` | `0x806daf0` | class getter: CGraphicComponent |
| `0xef8680` | `0x910b790` | class getter: CCountersComponentGO |
| `0x2586700` | same | class getter: CPawnAgent |
| `0x2585400` | same | class getter: CAnimalAgentBase |
| `0x31edb80` | same | start of the visibility test for all objects of a view (CPU job), body at `0x31edb90`, see section 11 |
| `0x31ecf70` | same | start of the hidden test for far stand-ins and trees only (`ImpostorOcclusionBufferQuery`) |
| `0x31ecf80` | same | its body: boxes in, one byte per box out, 1 = hidden |
| `0xc57c70` | same | WakeGraphic(graphic): sends its model to the renderer again for the next 60 frames |
| `0xc808a0` | `0x8603be0` | update of one graphic, called for all by the loop at `0x9ecb170` |
| `0x181b7b0` | `0xb740930` | reads the god mode number |
| `0xbe8080` | same | RenderCamera(camera component) |
| `0xad7660` | `0x8066680` | class getter: CMigrationAnimComponent |
| `0x1ac35d0` | same | HeldWeapon(handle**, hand) |
| `0xb3ead0` | `0x821dad0` | AddBoneChange(animation component, entry*) |
| `0xb6d540` | `0x82ab8d0` | Rig(animation component) |
| `0x7dc670` | `0x7241cb0` | int16 RigBone(rig, crc32) |
| `0xf285e0` | `0x93a2c80` | Pawn(camera component) |
| `0x1be0830` | `0xc60ea70` | ShowArms(pawn, bool): arms or whole body |
| `0x793250` | same | CastRay(world, from*, along*, hits*, filter*, ignored, kind) |
| `0x70ad30` | `0x6f94fd0` | MakeFilter(filter[128], mask, 0) |
| `0x70f750` | `0x6fa17f0` | frees a filter |
| `0x6df020` | `0x6f48740` | frees a hits list |
| `0x1a39490` | `0xc0b9540` | Physics(pawn, 0) |
| `0x1554060` | `0xac3a250` | Bodies(physics): what a ray should ignore |
| `0xc85e90` | same | Send(graphic): gives the place to the renderer |
| `0x78b520` | `0x714e000` | RayResult(world, ray number): hits or null; reading does not use it up |
| `0x78d890` | `0x7158ba0` | Body(world, body number) |
| `0x1ba2070` | `0xc50d240` | Look(pawn) |
| `0x1a562e0` | `0xc103860` | GetAngles(look, out): in the world |
| `0x1a94d80` | `0xc189c70` | ToLocal(out, handle**, angles*) |
| `0x1a76920` | `0xc14ef40` | SetAngles(look, angles*) |
| `0x1ba3010` | same | turn of a bone in the world, used by the camera |
| `0x7e0da0` | `0x72593c0` | BoneTurn(skeleton, bone, quaternion*) |
| `0xf420b0` | same | adds the extra turn and the shakes to the camera |
| `0x1d96c60` | same | float FireRate(weapon), shots per minute |
| `0x20e5910` | same | start of the player's firing state |
| `0x20f94b0` | same | whether the next shot may come |
| `0x1dcc360` | same | a weapon is put away; sets its own fire rate back to -1 |
| `0x1f19250` | `0xe13e350` | FindItem(inventory, item) |

## 3a. The list of all functions

`functions.zip` holds `functions.csv`. It was made by a script from the exception table, the method tables and the calls between functions. A function that only jumps into the protected part is one line, with the real code in the second column.

| How much is known | Functions |
|---|---|
| read by hand | 55 |
| script function, or the work behind one | 2,057 |
| method of a class with a name | 55,259 |
| only used by one class (`helper_of_...`) | 15,898 |
| method of a class whose name is not in the file (`table_...`) | 73,138 |
| shared by unrelated classes, mostly tiny ones | 461 |
| only its texts, its Windows functions, or its simple content | 21,694 |
| a guess from its neighbors | 3,856 |
| only who calls it | 75,627 |
| nothing | 26,658 |

**So about 73,000 of the functions, a bit more than a quarter, can be tied to a named class or script. A name tells what a function belongs to, not what it does in detail.**

How to use it:

- **Search the texts column** for a word, then go to the callers. **Search for a class** to see its methods and helpers together.
- `X::method12` is place 12 in the class's method table (byte `0x60`). `X::setup` works with the table of X itself: it creates, destroys or registers it.
- *What it does* is filled in only for functions with one simple step, such as "returns +0x40, a float". These are good for finding offsets.

What can be wrong:

- The guesses from neighbors were right in 79 of 100 cases where the answer was known.
- The compiler merges functions with the same content, so a small one can carry the name of a class that has nothing to do with it.
- The game system comes from words in class names, so it is rough.
- Calls through an object's method table are not in the list of callers. A small function without its own entry can be counted as the one before it.

**The functions used most**, read by hand. Knowing them makes other code much easier to read:

| Address | Meaning |
|---|---|
| `0x1DFC50`, `0x1478850` | get memory and give it back (the second is a guess), through pointers near `0x4CB9670` |
| `0x1D6A80`, `0x1D6AC0`, `0x1CF140` | the same from a quick store that each thread has, and whether it is in use |
| `0x1B7CF0` | makes the description of a class |
| `0x28D790`, `0x2AA5B0`, `0x110E5F0` | describe a setting, and read an object's settings from the group `Attributes` |
| `0x199250`, `0x1A5740`, `0x1A86D0` | strings: set, copy, share |
| `0x1F94E0`, `0x1FA3E0`, `0x1FA0F0` | counted pointers: copy, assign, let go |
| `0x3492A20` | writes text with a pattern |
| `0xCCD250`, `0xCCCFF0` | an entity's component of a class |
| `0xCD1B30`, `0xCD6510` | an entity's place, and what it hangs on |
| `0xEE4100` | the local player's `CPlayer`, from `[0x4FD27E0] + 0x50` |
| `0x8D17E0`, `0x8D6CE0` | take and release a spinning lock |
| `0x34A43F0`, `0x34A4400` | enter and leave a lock of Windows |
| `0x402F3F0`, `0x4030150`, `0x402F3A8` | parts of the compiler, can be ignored |

## 4. Methods in tables

The trainer swaps these pointers instead of patching code. Address of a slot = table + 8 * method.

| Class | Table | Method | Function | What it does |
|---|---|---|---|---|
| CPawnAi | `0x460a488` | 42 | `0x2c7bf30` | end of update of a person |
| CPawnPlayer | `0x44b2758` | 42 | `0x21249b0` | end of update of the player |
| CGamePawnPlayer | `0x44b24a8` | 42 | `0x1bf6090` | the same for this class |
| CAnimalAi | `0x4570360` | 42 | `0x2912f00` | end of update of an animal |
| CAnimal | `0x4291720` | 42 | `0xf16e10` | the same for this class |
| CVehiclePhysComponent | `0x42d7440` | 38 | `0x1198df0` | update of a vehicle, base class |
| CVehicleWheeledPhysComponent | `0x42d83a8` | 38 | `0x1199bb0` | cars |
| CVehicleMotorcyclePhysComponent | `0x42d87c8` | 38 | `0x1198720` | motorcycles |
| CVehicleHelicopterPhysComponent | `0x42d7e48` | 38 | `0x1197ff0` | helicopters |
| CVehiclePlanePhysComponent | `0x42da9e0` | 38 | `0x1199ad0` | planes |
| CVehicleFloatingPhysComponent | `0x42d7a00` | 38 | `0x1197790` | boats |
| CWeapon | `0x44390e0` | 40 | `0x1e37000` | one shot: recoil, spread, ammo (weapon, pawn) |
| CFCXWeapon | `0x44018e0` | 40 | `0x1e37000` | the same function for this class |
| CWeaponFireFlameStrategy | `0x443d2a0` | 7 | `0x1e21880` | burns fuel while the flamethrower is on |
| CInventoryComponent | `0x447d7e8` | 46 | `0x1f5bcf0` | RemoveItem(inventory, item, amount, reason); reason 14 = loaded or shot by a weapon, 15 = thrown (taken from its pouch), 0 and 7 = other uses |
| CWeapon | `0x44390e0`, `0x44018e0` | 46 | `0x1d96c60` | float FireRate(weapon), shots per minute; weapon `+0x110` unless -1, else values `+0x74`. **Swapping this slot does nothing for the player**, see section 9 |
| CWeaponFireBulletStrategy | `0x4439fa0` | 7 | `0x1e21830` | update of the bullets in the air (strategy, seconds, phase) |
| CWeaponFireProjectileStrategy | `0x443b7b0` | 7 | `0x1e222e0` | the same for projectiles |
| CWeaponFishingRodStrategy | `0x443f2e0` | 7 | `0x1e222e0` | the same for the fishing rod |
| CWeaponFireArrowStrategy | `0x443d5c8` | 7 | `0x1e21490` | the same for arrows |
| CWeaponFireAutoCrossbowStrategy | `0x443d898` | 7 | `0x1e21560` | the same for the auto crossbow |
| CWeaponFireBulletStrategy | `0x4439fa0` | 67 | `0x1da7ae0` | number of the muzzle bone or -1 |
| CWeaponFireBulletStrategy | `0x4439fa0` | 68 | `0x1da7b10` | matrix of the muzzle |
| CCameraPawnComponent | `0x42965d0` | 38 | `0xf3e0d0` | update of the camera: field of view, eye |
| CPawnPlayer | `0x44b2758` | 51 | `0x2124980` | how the player holds the weapon; adds to the bone-change list |
| CFCXCountersService | `0x433d090` | 24 | `0x148b4e0` | works out every damage, see section 9a |
| CGraphicComponent | `0x424c6c8` | 25 | `0xc4ec00` | copies the place from the entity when that has moved |
| CGraphicComponent | `0x424c6c8` | 38 | `0xc46080` | returns the skeleton |

`CGraphicComponent` also gets a `CEntityMoveEvent`: the list of handlers is at `0x4FA09A8` (pointer at `+0x08`, count at `+0x14`, 0x20 bytes each, function at `+0x08`), and the handler is `0xC59B30`.

The game calls its two visibility tests through pointers that are empty in the file and set while it runs: `0x4F717D0` for all objects, `0x4F71640` for far stand-ins.

## 5. Global data

| Address | Meaning |
|---|---|
| `0x5060728` | the game. `[[[0x5060728] + 0x40] + 0x90]` holds the rules: `+0x4C` god mode (1 = on, 2 also exists), `+0x54` the scripts' switch for unlimited ammo (from code, not used), `+0x60` the AI does not notice the player |
| `0x4FD1558` | the counters service, which works out damage (section 9a) |
| `0x4FB3110` | the players, for their inputs (section 10b) |
| `0x4EB59F8` | the clock, see section 10a |
| `0x4F7E828` | the physics world, for rays |
| `0x4CB9E70` | the handle of nobody |
| `0x4CCBFF8` | `[[0x4CCBFF8] + 0x10]` is the look of the world, with time and weather (section 10e) |
| `0x4FD2838` | `CFogOfWarService`, the covered parts of the map (section 10e) |
| `0x5061C60` | `CMapObjectiveMarkerManager`, the markers on the map (section 10e) |
| `0x5059F10` | `CFCXWorldMapService` |
| `0x5055150` | `CFCXPauseService`, with switches for the map and fast travel (section 10e) |
| `0x5059F20` | `CFCXOpenWorldManager`, with the list of outposts (section 10e) |
| `0x5058B60` | `CPostFxService` (section 10g) |
| `0x4FAC1E0` | the entities, to find one by its id |

All services are in `services.csv`. Each class has a method that only stores its own object in a global pointer, and those methods were searched for. The pointers were not looked at in the running game.

## 6. Skeletons and poses

- `CGraphicComponent`: matrix at `+0x2A0`, box of 6 floats at `+0xA8`, skeleton from method 38.
- Bones are named by the **CRC-32 (the usual zlib one) of the name**: Hips `DED10611`, Spine `530EC1CB`, Spine1 `8F39FA4E`, Spine2 `1630ABF4`, Neck `8023796D`, Head `07C159A2`, LeftShoulder `2D4660A8`, LeftArm `EB830ADA`, LeftForeArm `89B93A80`, LeftHand `B675F36C`, LeftUpLeg `176183F0`, LeftLeg `060DF401`, LeftFoot `58988870`. The right side has the same names with Right. Animals use other names, which are not known.

**Skeleton**

| Offset | Meaning |
|---|---|
| `+0x2C` | number of bones |
| `+0x98` | bones, 0x30 bytes each: parent `+0x24` (i16), number of bones behind it that hang on it `+0x28` (u16) |
| `+0xA0`, `+0xA8` | transforms relative to the parent, and in the body: 0x20 bytes each, quaternion then position |
| `+0xB0` | flags per bone; bit 3 = the transform in the body still has to be worked out |
| `+0xB8`, `+0xBC` | a u32, then the scale (float, 1.0). With scale 0 all positions come out as 0 |
| `+0xD8` | pairs of name and number, count at `+0xE4` |

**Changing bones.** The animation has a list of changes that is applied to every pose. It is at `[[CMigrationAnimComponent + 0x18] + 0x30] + 0x228`. Entries have 0x30 bytes:

| Offset | Meaning |
|---|---|
| `+0x00` | quaternion x, y, z, w |
| `+0x10` | shift, 3 floats |
| `+0x20` | -1 |
| `+0x24` | bone (u16), numbered as in the **rig** and not as in the skeleton |
| `+0x26` | 0 = relative to the parent, else in the space of the body, and all bones behind it follow |

Add entries with `0xB3EAD0`. They are used by `0x85A000` (step type 11) one after another, so turns on a chain of bones add up. A turn by angle a around X (right) is `(sin(a/2), 0, 0, cos(a/2))`, with a above 0 looking up. The trainer adds a fifth of the angle to Spine, Spine1, Spine2, Neck and Head.

The rig has its bones at `+0x00`, count at `+0x0C`, 0x30 bytes each with the name at `+0x28`.

**Where a bone is.** `0x7DFD10(skeleton + 0x98, index)` returns its transform in the body, quaternion then position, and works it out first when needed (seen).

**The pose that the bones began with** is in the rig: each entry starts with a quaternion and a position relative to its parent, so go up the parents and add them up. This was checked against the body in the real game: the distance and direction from one bone to the next never change, seen from the first. The skeleton's own list was not needed.

The player's body has 570 bones. All 30 of the fingers and 2 toes are found by their names.

## 7. The player

- **Pawn:** `0xF285E0(camera)`. Its state object is at `+0x2A68`: byte `+0x671` = the arms are shown and not the whole body; int `+0x30` = the bone whose turn the camera takes over (read in `0x1BA3010`).
- **How the weapon is held:** method 51 of the pawn calls `0x1AB40F0`, which works out the offset and adds it as the last entry of the bone-change list. The offsets for each stance are chosen in `0x1AA13A0`.
- **Third person:** `0x1BE0830(pawn, false)` shows the whole body, then the trainer moves the eye of the render camera back.

- **The arms are the same graphic as the body.** In first person the game shows only the arms, but all bones, the legs included, are still in the pawn's skeleton. So one model can be moved from there in both views (seen).

**Look angles.** `look = 0x1BA2070(pawn)`, read with `0x1A562E0`, turned into the pawn's own frame with `0x1A94D80`, set with `0x1A76920`. In radians: x = pitch, y = roll, z = yaw. In the look object they are at `+0x10`, `+0x14`, `+0x18`.
`forward = (-sin(yaw) cos(pitch), cos(yaw) cos(pitch), sin(pitch))`

**Camera** (`CCameraPawnComponent`): `+0x1A` active, `+0x5C` base field of view, `+0x60` base field of view of the hands, `+0xD0` the hands have their own.

**How the camera gets its turn and place** (method 38, `0xF3E0D0`):

1. Place: position of the pawn's entity + camera `+0x90`, `+0x94`, `+0x98` (the last is the eye's height) + a turned offset from camera `+0xEC`. It does not come from a bone.
2. Turn: turn of the entity, times the turn of the bone at pawn state `+0x30`, times an extra turn at camera `+0xD4`.
3. `0xF420B0` fills that extra turn every frame, from pawn state `+0x534` (pitch, roll, yaw in radians) and the camera shakes.

**Camera bob.** In the logs `+0x534` and the height did not swing at all, while the bone swung by up to 5 degrees. (In one later log `+0x534` moved by 2.3 degrees once, before any shot. Why is not known.) So the bob comes from the bone, which means from the animation. The trainer measures how the bone swings around the look angles, writes the opposite turn to `+0x534` before method 38, and puts the old value back afterwards. It leaves out the extra turn for 0.4 seconds after a shot, because recoil uses it too.

**Render camera** (`0xBE8080(camera)`): `+0x14`, `+0x18` field of view, `+0x1C`, `+0x20` the same for the hands, `+0x7C` eye, `+0x94` forward, `+0xA0` up, `+0xAC` right. All angles are in radians. Change it after method 38 of the camera has run.

**Where the picture starts.** `+0x0C` of the render camera is the distance of the near plane, 0.10 m, and `+0x10` the far one. The arms and the gun use it too. With a wide view of the hands, the back of a gun is nearer than that and is cut off. The trainer writes 0.03 m after method 38 while the arms are shown, and the cut is gone (seen). The value stays there and is copied to the second render camera, so it has to be put back.

**How the camera sways while standing**

- The player's pawn has a list of view effects at `+0x2E88`, updated in `0x1A7EF80`, with the effects themselves at `+0x30` of it. The sway is the one with the table `0x43E9420`. Its method 1 (`0x1A7E210`) writes six floats at `+0x10`, which go into the animation of the body and from there into the camera's bone. With zeros there the camera stands still (from code, tested with an imitated camera, not confirmed in the game).
- `0x43E93D0` is only the class with its settings, `CFirstPersonCameraSwayData`.
- Two more places can move the camera: the pawn's state at `+0x528` to `+0x548`, and the list of `CPawnBeautifierComponent` at its `+0x28`. `0xF420B0` adds both to the camera at `+0xD4` and `+0xEC` (from code).

**How the field of view reaches the picture**

- The camera keeps what it worked out last at `+0x11C` (world) and `+0x120` (hands). `+0x124` is used for both when it is above 0.
- There are **two render cameras in turns**, and the game copies one to the other when it does not work the values out again. So a changed value can turn up in either of them. To tell a fresh value from your own, compare it with the camera's `+0x11C` and `+0x120`.
- `0x37E8D0(render + 8, radians, kind)` sets a pair of values: kind 0 the world, 1 the hands, 2 the base, 3 all of them.
- The projection is `0x43F460` (first argument: the render camera + 8). While the byte `+0x60` is set, it changes the values twice, and **each step stops at 120 degrees**:
  1. While the byte `+0x61` is set too, `0x34FD60` multiplies the world's value by `+0x2C`, the player's own choice in the game's options. The hands are not multiplied.
  2. `0x43C0D0` fits the world and the hands to the shape of the screen. Its 120 comes from `0x1835820`, which only returns that number.
- While `+0x60` is 0, both steps are skipped and the pairs are taken as they are: the width, and the height. A height of 0 follows from the width. This is how the trainer gets past 120. It is confirmed in the real game, also in the build of Ubisoft+.
- On a screen wider than 16:9 step 2 shows more to the sides, so a finished value has to include that.

## 8. Where bodies are drawn

`CGraphicComponent`: `+0x110` bits 0 and 1 = has to be sent to the renderer again, `+0x111` bit 1 = take the place from the entity plus the shift at `+0x2E0`.

- Method 25 copies the place from the entity, `0xC85E90` sends it to the renderer. To turn only the picture, write the matrix, send it, and put the old one back.
- **Attached objects such as the weapon** are placed later through the move event, and are sent once more when their own pose is done (`0x84D9F40`). Their turned matrix has to stay until the player's next method 51. With this the gun turns with the body (seen).

## 9. Weapons

**CWeapon:** `+0x70` owner's handle, `+0x108` shared resource (its values start at `+0x18`), `+0x188` rounds in the clip, `+0x1D0` clip is empty, `+0xC4` clip has changed, `+0x1E0` fire strategy, `+0x408` spread at this moment, `+0x550` aimed (0 to 1), `+0x7E0` gravity factor, `+0x7E4` factor for where falling begins.

**Weapon values** (shared by everybody with that weapon, so change them only during the player's own shot): `0x18C` to `0x1A8` reload times, `0x21C`, `0x220`, `0x224` recoil left, right, vertical, `0x228`, `0x22C` roll, `0x234`, `0x254` Y offset per shot, `0x328` clip size, `0x1DC0` bHasInfiniteAmmo. From code, not used: `0x74` iFireRate, `0x41C` fIronsightFOVDegrees, `0x1D8` fDrawTime. The names are registered in `0x1DEF570`; 372 are in `properties.csv`.

**Bullet strategy:** `+0x50` weapon, `+0xC0` its values (`0x4A0` to `0x4AC` spread angles, `0x518` gravity, `0x51C` distance from which bullets fall), `+0x7A8` list of the bullets in the air. Spread is applied in `0x1D6BA30`, one bullet is fired by `0x1E10CF0`.

**A bullet in the air**, 0x80 bytes:

| Offset | Meaning |
|---|---|
| `+0x00` | number of its ray, -1 for none |
| `+0x10` | position |
| `+0x1C` | next step |
| `+0x28` | direction |
| `+0x34` | velocity |
| `+0x40` | which bullet of the shot it is |
| `+0x48` | the same number for all bullets of one shot |
| `+0x4C`, `+0x50` | age and life |
| `+0x54` | meters flown |
| `+0x64` | energy left |

**The update has phases.** Phase 1 (`0x1E30750`) asks for a ray along the next step. Phase 2 (`0x1E30140`) reads what it hit (`0x1DD3320`), then moves or removes the bullet. Changes to the direction belong before phase 1. One shot in the log had a speed of 280 m/s and gravity of -20 m/s², starting after 40 m. A bullet with 0 meters flown is put back to the eye, so one that is placed somewhere else needs a small value there.

**Ray results** are lists of hits, 0x30 bytes each: place at `+0x00`, body number at `+0x18`. `0x78D890(world, number)` gives the body, whose handle is at `+0x08`. Bodies without an entity are walls and ground.

**Rays of your own:** make a filter (the trainer uses mask `0x2DBF`, kind `0x13`, which is what the pawn's camera uses), call `0x793250`, then free the hits and the filter. `along` is the whole way and not a direction of length 1.

**Heat.** In the weapon at `+0x1F0`: float heat 0 to 1, int state `+0x1F8`, byte too hot `+0x1FC`. Pointer to its numbers at `+0x3A8`, where byte `+8` is UseOverheat. `0x1DB4D50(heat, amount)` adds heat, `0x1D76E00(heat)` resets everything.

**Throwables.** `0x1F19250(inventory, item)` finds an item in an inventory. Thrown things are CInventoryItemThrown (`0x447d050`), gadgets CInventoryItemGadget (`0x447ce90`). These tables are at `+8` of the item.

The number of pieces is not in those items but in a pouch, an item of class CInventoryItemAmmo (table `0x447c8c0` at `+8`, count at `+0x4C`). At the start of a throw the game calls RemoveItem on the pouch with amount 1 and **reason 15** (seen in the running game with dynamite and knives). When that call is answered with the amount but not passed on, the throw still happens and the count stays (confirmed in the running game). Where reason 15 is passed from was not found: no direct call has it as a fixed number.

To find the pouch of a thrown item or gadget: method 27 of its descriptor (item `+0x28`) gives how it is used, with `ammoitemAmmoPouchId` at `+0x38` and `bUnlimitedUses` at `+0x48`. The items of an inventory are a tree at `+0x198` (first entry at `+0x10`; an entry has lower at `+0`, higher at `+8`, number at `+0x20`, item at `+0x28`). This way of finding the pouch gave the right answer for both things thrown in the running game.

Only read from the code: `0x1DC47E0` (CWeapon method 57) can load the weapon in the hand from its pouch with reason 0, with the pouch's number in the weapon's values at `+0x318`. This was not seen for thrown things.

**Sway and bob.** `0x1ABE330(sway, pawn, weapon, seconds, shift, turn)` adds up the sway of the weapon. All of it is multiplied with six floats in the weapon at `+0x5EC` to `+0x603`; with 0 there is none, and the place for aiming stays. `0x1DC09F0` works out the sway of the aim into `+0x4DC`, `+0x4E0`. The hands and weapon hang on the bone `Attachment` (`3602DA6B`), and the shift of method 51 of the pawn goes there. The camera takes its place from the pawn and not from a bone, only its turn comes from one. `0x7E0DA0(skeleton, bone, quaternion*)` reads a bone's turn. In the game the hands swing by about 7 to 56 mm on average (seen).

**Holding the gun still** (tested through the game's own pose code, only partly confirmed in the game). The arms and the gun sway because the whole pose of the body does. An extra entry in the animation's list, in the space of the body, can move the bone `Attachment` back to its middle, the same way as the spinbot's pitch. While aiming, the middle has to be measured relative to the view. During a shot the correction must stay as it is: followed at that time, it works against the recoil.

**Where bullets go.** They fly from the eye to the crosshair, and not along the drawn gun, so holding the gun still does not change where shots land. The extra turn at the weapon's `+0x4C0` and `+0x4CC` is never written by the weapon's own code.

**Fire rate.** The player's firing state (table `0x44BC758`, start `0x20E5910`) calls `0x1D96C60` directly and not through the table, so a swapped slot 46 has no effect.

| Offset in the state | Meaning |
|---|---|
| `+0x48` | phase; 2 = may fire again |
| `+0x4C` | seconds between shots, 60 / rate |
| `+0x50` | time since the last shot |

To change the rate, write shots per minute to the weapon at `+0x110`. -1 there means that the shared value counts, and `0x1DCC360` sets it back to -1. If the weapon's values `+0x78` are 0, the next shot waits only for the animation. The weapon's fire mode is at `+0x648`.

Rates seen in the game: 600, 350, 165, 20, and 60000 for one weapon, which looks like "no limit". That the changed value is written is seen in the log; how much faster each kind of weapon really fires is not measured.

### How a throw flies

Read from the code, and compared with 9 throws in the running game: until it should have landed, the thrown thing was never more than 1.1 m from the curve worked out this way, at up to 60 m of flight. Most of that is the thing stopping a little before the end of the curve.

- Dynamite, grenades and knives are used through CGadgetUseThrowStrategy (`0x43f33e0`), not through CWeaponThrowStrategy. `0x1AC3450(handle*, hand)` gives the gadget in a hand and uses up one reference of the handle; the strategy is at gadget `+0x50`. The game's own trajectory asks for hand 2, the throw for hand 0.
- In the strategy: aiming at `+0x8C`, handle of what will fly at `+0x98` (it can still be there for a moment after the throw, so a throw is over when `+0x8C` goes back to 0), start `+0x68`, speed `+0x74`, spin `+0x80`, values at `+0x1A0` (strength `+0x20`, angle `+0x24`, highest angle `+0x28`).
- `0x1AD0370(strategy, pawn, true)` works out start, speed and spin from the way the player looks and moves. The throw itself (`0x1AF9FC0`) and the game's trajectory (`0x1A7D4D0`, CFCXPlayerAbilityShowThrowableTrajectory) both call it.
- `0x1A52D40(start*, speed*, points, seconds, list*, time*, water)` is the curve: `start + speed*t - 4.9035*t*t`, no air resistance. The points are at `(i + 1) * seconds / points`. Its rays use `0x23` for the filter (the camera uses `0x2DBF`). The filter is a bit mask, and `0x23` misses the terrain (seen in the running game), so the game also asks `0x5DBAA0(unused, x, y)` for the terrain's height, -1 where there is none; the terrain is at `0x4F744B8`.
- Things that fly by themselves have their update in method 38: CSimpleProjectile `0x443ce88` -> `0x1e20770`, CProjectile `0x43ff688` -> `0x1e20200`, CArrow `0x442dec8`, CRocket `0x443b588`, CFlare `0x4401bd8`.
- Seen in the running game: the thrown thing keeps the handle that was in the strategy, so its place can be read from its entity (`+0x60`) until it lies still or is gone. That is how the tracers follow it. The updates of CSimpleProjectile and CProjectile did not run for the player's throws, so tracers for other people's throws, which are found through those, are not confirmed.
- Speeds seen when throwing: 23 and 60 m/s, for different things.
- How things bounce: see "Rigid bodies" below.

### Slow and hitscan bullets, arrows and rockets

The person confirmed hitscan bullets, aimed bows and tracers of projectiles in the game. In its log a bow shot at 100 m/s, straight for 25 m and then with a gravity of -10. After 40 m most arrows were within 0.2 m of the way that was worked out. Rocket offsets come from the game's code, and no rocket was in a log yet.

- Bullets: byte `+0x510` of the strategy's values (`strategy+0xC0`) says whether a bullet takes time. When it is 0 the first step is the whole range, which is the game's own hitscan. `+0x514` is the speed, times `+0x7DC` of the weapon. In a bullet, `+0x34` is the velocity, `+0x4C` the age and `+0x50` the life, which is range / speed.
- Phase 1 (`0x1e30750`) moves by the step `+0x1C`, which stays the same until the bullet has flown `+0x51C` of the values, and then by velocity x min(life - age, time since the last update). It then asks for a ray. Without a ray (`-1`) it changes nothing. Phase 2 (`0x1e30140`) handles the hits and drops a bullet whose life is over. The trainer's hitscan raises both the step and the velocity and shortens the life for one phase 1.
- `CArrow` (table `0x442dec8`): `+0x129` bit 0 launched, bit 2 sticks in something, `+0x12C` state (1 flies straight, 2 falls), `+0x130` start, `+0x1BC` seconds since the launch, `+0x1C0` number of the shooter's handle, `+0x230` values (`+0x38` speed, `+0x54` gravity), `+0x23C` factor of the tension. State 1 ends (`0x1d2a380`) after the distance `+0x1F0`, or when byte `+0x11C` of the values is 0 after the time `+0x124` of the values x `+0x238` of the arrow. The gravity is then `+0x128` of the values plus `+0x670` of the arrow. Launch `0x1d2a5f0`. `0x1d21c60(arrow)` turns it to its velocity.
- `CRocket` (`0x443b588`): `+0xA9` bit 0 launched, `+0xAC` state (1 launch, 2 falling, 3 engine, 4 seeking), `+0x1C4` age, `+0x1D0` the shooter's handle, `+0x8A8` velocity taken over from the shooter.
- `CSimpleProjectile` (`0x443ce88`): `+0xA9` bit 0 launched, `+0xB8` age, `+0xC0` number of the shooter's handle, `+0xD0` gravity. Launch `0x1dc8490`.
- Method 38 of each is its update. `0xf48d00(self)` gives the `CParticlePhysComponent`: method 56 sets the velocity, method 58 gets it, and its body (`+0x150`) has the velocity at `+0x88` and the gravity at `+0xE8` to `+0xF0`. Three times -1 there means the gravity of the physics world, `+0x10C`. `0x7125870(body, seconds, under water)` moves it: only gravity, no drag in the air.
- `0xceaff0(entity, place, 0)` moves an entity, `0xce9420(entity, angles)` turns it, `0x252c00(angles, direction)` makes angles from a direction.
- Strategies: arrows `0x443d5c8`, projectiles `0x443b7b0`, automatic crossbow `0x443d898`.

### Changing how projectiles fly

Confirmed in the game by the person: shots guided to the spot under the crosshair, and grenades and melee weapons that go to a target. The other paths, bounces and going through walls are only tested with imitated projectiles.

- **What a hit costs a bullet:** each bullet has an energy at `+0x64`. In `0x1dd3320` each thing it hits takes that thing's number x `+0x710` of the strategy, and a number of 999999 stops everything. With 0 at `+0x710` a bullet goes through all.
- **Turning a bullet:** the step `+0x1C` and the way `+0x28` before phase 1. The velocity `+0x34` only counts for guns with byte `+0x510` of the values set, once the bullet has flown far enough to fall.
- **Moving anything else:** `0xad8700(handle*)` gives the component that moves an entity. Its method 9 wakes it up, 56 sets the velocity and 58 gets it. For `CRigidPhysComponent` (`0x4237c10`) these are `0xba4fb0` and `0xb73b90` with the body at `+0xE8`, for `CParticlePhysComponent` (`0x423c2d0`) `0xba4f90` with the body at `+0x150`. Grenades and thrown melee weapons are rigid bodies.
- To hit somebody with a throw, turning it once was not enough. The trainer sets the velocity again in each update.

### Thrown melee weapons

- A bat, shovel or pipe that is thrown is **an arrow**: `CWeaponFireProjectileStrategy` (`0x443b7b0`, weapon `+0x1E0` while a throw is aimed) launches a `CArrow` that has a rigid body, so `0xf48d00` gives null for it. `CWeaponThrowStrategy` (`0x443df48`) looks like the right class, but its method 12 (`0x1e38060`) never ran for the player's throws.
- **In the strategy:** `+0xB98` handle of the thing that is loaded, `+0xAD0` values, `+0xADC` bone where it starts. `0x10f6d40(handle*)` gives the `CArrow`. The weapon's `+0x550` (aimed) goes above 0 while the throw is aimed.
- **Start and direction:** method 79 (`0x1e0f480`) asks method 83 (`0x1d8ced0`), which takes the bone's place (`0xc44c10`), the player's eye and view (`0x1d92380`), moves and tilts them by the weapon's values (`0x1d6e0a0`), turns the way to what is under the crosshair (`0x1d6a8e0`) and adds the spread (`0x1d6ba30`, which changes the strategy, so the prediction leaves it out). Launch: `0x1d8dcb0`, then `0x1d2a5f0` of the arrow.
- **Speed:** `+0x38` of the arrow's values x the curve at `+0x78` for the arrow's `+0x238` x the arrow's `+0x680`. A curve is read with `0x2f3970(curve, x)`. A share of the player's speed is added: `+0x98C` right, `+0x990` up, `+0x994` ahead, in the strategy's values.
- **Fall:** the same two parts as for arrows. Seen in the game for one weapon: 35 m/s, no gravity for 0.1 s, then 10 m/s².
- **How well the prediction fits:** start and direction were right in almost every throw (0.00 m, 0.2 degrees). The speed was right for throws that were aimed fully (35 m/s). Quick ones left slower than predicted, such as 27.4 instead of 30.9 and 18.1 instead of 25.1 m/s, so the speed still changes at the very end. In full throws without a target the weapon was 2.2 to 2.6 m off after one second and about 33 m, and more later. So something slows it down in the air, such as damping of the rigid body. See "Rigid bodies" below.

### What rays and bodies collide with

- The collision filter is Havok's hkpGroupFilter, changed by the game: `0x35EC060(filter, out, info, info)`. A body's info has its layer in the lowest 5 bits. A ray's info is `0x10000` plus a mask, where bit n is for layer n + 1; layer 0 always counts. Two bodies are looked up in the filter's table at `+0x50`, one row of 32 bits for each layer.
- `0x793250(world, from*, along*, hits*, filter, ignored, kind)`: with bit 0 of kind only the nearest hit is given, without it all of them. A hit is 0x30 bytes: place, normal `+0x0C`, body `+0x18`, distance `+0x1C`, instance `+0x20`, two bytes for the surface `+0x22`.
- The game's line for throws uses mask `0x23` (layers 1, 2, 6), the camera `0x2DBF`. With the camera's mask the line for a throw stopped at leaves, with `0x23` it goes through them (confirmed in the running game).

What is in a layer, from what the ways of three throws met in the running game. Few cases, so take it as a hint:

| Layer | Probably |
|---|---|
| 1 | solid things such as walls: a throw ended there |
| 5 | the terrain: met at the same moment as the terrain's height, twice at or behind the end of a throw |
| 9 | people: met at the same moment as somebody in the way |
| 4 | something at the hand of the player, met right at the start |
| 3 | not known. Some of the game's masks (`0x2DBB`, `0x1FBB`) leave out only this one or few more, so leaves are a guess |

### What a bullet goes through (Autowall)

- **The energy of a bullet is its damage.** It starts at `+0x64` of the bullet with what the strategy holds: values at `+0x390`, base value `+0xA0` (so `+0x430`) and worked-out value `+0xA4`. `0x1D920A0(strategy, first, pawn)` gives the damage of a new bullet with attachments. The type of ammunition (registered in `0xDC65E4A`) brings `BaseDamage` `+0x40`, `BaseDamageSecondary` `+0x200` and `fPiercingMultiplier` `+0x28`, which ends up at `+0x710` of the strategy.
- **Each hit costs damage** (`0x1DD3320`, in the order of the hits): `iPiercingResistance` of the material x the piercing multiplier. The bullet stops when nothing is left.
- **The material:** `0xD01A90(byte at +0x23 of the hit)`. Its values are registered in `0x88E4452`: `+0x50` `iPiercingResistance` (whole number), `+0x54` `fTransparency`, `+0x58` `fArrowPiercingAmount`, `+0x5C` `bLaserPierceable`, `+0x5E` `bCanBurn`. Without a material the cost is 100.
- **Special cases:** a body whose method 2 returns 5 costs 999999 and stops everything. The body that was hit just before (bullet `+0x68`) is free, except for another part (`+0x22` of the hit) of a vehicle.
- **One update can be the whole way of a bullet**, with every wall in it. To know where a bullet ended, the sum has to be done over all hits of its ray in the order of their distance, starting with the energy at `+0x64` and the last body at `+0x68` before the update. The first hit alone is not the end. The tracers do this (seen in the running game).
- **The same thing twice:** `0x1DD3320` keeps the last body in the bullet at `+0x68`. Another hit on that body costs nothing, unless it is a vehicle and another part (`0x1DD39C0` to `0x1DD3A19`). So several walls of a building in one piece cost only once, and each separate one costs again.
- After a fast travel the weapon that was in the hands can be freed while the camera already runs. Pointers from the player's last update must not be used then.
- The trainer's Autowall follows the same sum along the line to the target, with the synchronous ray and all hits. It works in the running game (seen). The log lines "Autowall: material ..." show it.

### Rigid bodies: what slows them down (Havok)

- A rigid body is Havok's `hkpRigidBody`. The damping of its movement is at `+0x214`, that of its rotation at `+0x216`. Both are Havok's half floats: the upper 16 bits of a normal float that was multiplied by the number at `0x41B7A8C` (1.0039).
- **In every step of the physics** (`0x37375D5`) the speed is multiplied by `max(0, 1 - damping x time)`, before gravity and hits. This is what slows a thrown melee weapon down: 2.2 to 2.6 m less after one second at 35 m/s fits a damping of about 0.13 to 0.15. That number is worked out from the throws; the trainer now reads the real one and writes it to its log.
- **The way to the damping of a thing:** handle, then the component from `0xAD8700(&handle)` with the table `0x4237C10` (`CRigidPhysComponent`), its `+0xE8` is the game's body. That one keeps an object with the table `0x41BB170` at `+0x58` when its method 42 (speed) is `0x78F0A0`, or at `+0xC0` when it is `0x78EFF0`. The `+0xB8` of that object is the `hkpRigidBody` with the table `0x47FBDA8`. Bodies of several parts (`0x41CDA90`) are built differently.
- **With damping `d`** the way after `t` seconds is `speed x (1 - e^(-d t)) / d`, and the fall is `gravity x (t - (1 - e^(-d t)) / d) / d`. The throw prediction uses this. If the weapon has no body yet while it is in the hand, the trainer reads the damping from the first one that flies and keeps it for that kind.
- **Hits between two bodies:** the material is at `+0xC8` of the `hkpRigidBody`, with friction at `+0xCC` and bounciness (restitution) at `+0xD0`. `0x368FCC0` (`hkpSimpleConstraintContactMgr`) mixes both the same way: `sqrt(a x b)`. The bounciness is then kept as a byte, times 128. A thing with bounciness 0 on either side does not bounce.
- **Where the values come from:** `CSingleRigidBodyMeta` (table `0x41CB588`, registered in `0x793840`) has `Mass`, `LinearDamping`, `AngularDamping` and `GravityFactor` for each body of a model. A negative value keeps the original. `0x72B4B0` writes them into the body.
- **Setting them:** for bodies made of several parts (table `0x41CDA90`, the parts are at `+0x50`) method 72 (`0x795870`) sets the first and 73 (`0x794E80`) the second one, method 68 the speed. `0x3724DA0` gives the body of a character's proxy.
- **Bouncing:** each material has `fRigidFriction` `+0x30` and `fRigidRestitution` `+0x34` (registered in `0x7171640`), which Havok mixes for the two things that touch. How the game mixes them was not looked at, so the prediction still ends at the first hit.

### Names of weapons

From somebody to the name of what they hold, in the game's language:

1. The entity's inventory: component of class CInventoryComponentExt (getter `0xF64790`), usually a CInventoryComponent (`0x447D7E8`).
2. `+0xA8 + 8 * hand`: the number of the item in a hand (u64, 12 of them). 0 and all bits set mean nothing. Method 89 (`0x1F40EA0`) reads it.
3. `0x1F19250(inventory, item)` returns the item (CInventoryItemWeapon, ...). The map is at inventory `+0x198`: root at `+0x10`, in each node left `+0`, right `+8`, number `+0x20`, item `+0x28`.
4. Item `+0x28`: its CItemDescriptor (table `0x447BC78`, number of the item at `+0x20`).
5. Descriptor `+0x48`: CItemDescriptorData (CWeaponDescriptorData for weapons). `+0x28` is locidDisplayName, the number of the text. Method 17 of the descriptor returns it too.
6. `0x2FA1EB0(out, number)` translates it, from the texts at `[0x4FAFD08]`. `out` is an ndString: allocator byte, `+8` pointer to {length, -, uses at `+8`, UTF-8 characters from `+0xC`}.

Confirmed in the running game, with names such as "AR-C", "1911", "COMPOUND BOW" and "M133". Everybody met so far had this kind of inventory.

Items have several tables. The one listed in `classes.csv` is at `+8` of the object, because the class says its type through its second base. At `+0` is another one (`0x447D168` for CInventoryItemWeapon).

## 9a. Damage

Used by the trainer for one hit kill and the hitmarker. The addresses are from the code, and the result was confirmed in the running game.

- **One place for all damage:** method 24 of `CFCXCountersService`, `float 0x148B4E0(service, CDamageData*, handle** victim, const float* place, handle** other, float most)`. It returns the change of health before armor, factors and immunity; below 0 is damage. The victim's handle is passed by value, and the function gives it back.
- **Who calls it:** people `0x1118FC0` (from the handlers `0x1165610` and `0x114D050`), `0x1119C70`, the player `0x114B6A0`, animals `0x9AF1120` and `0x1113D00`, and also `0x9C50990` and `0x114E230`.
- **CDamageData:** `+0x40` source or weapon, `+0x50` who did it, `+0x58` crc32 of the type, `+0x5C` type, `+0xA0` and `+0xA4` amount.
- **Health counter:** table `0x42BE9C8`, method 6 (`0x108E340`) sets the value. `+0x08` owner, `+0x18` value, `+0x1C` most.
- **Hitmarker:** the same method tells when the player hurts somebody: `+0x50` of the `CDamageData` is the player's handle, the victim is not the player, and the result is below 0. The victim's handle has to be read before the game's function is called, because that gives it back. Confirmed in the running game.
- **Noticing a kill** (seen): the result of method 24 comes before the factors for headshots and armor, so it can be smaller than the health although the hit kills. Somebody the player has hurt has to be watched for a few seconds until the health is 0.
- **Do not write 0 into the counter to kill.** The game decides about death from its own copy of the result and then calls method 111 of the component, so the person would stay standing with no health. Returning a very large damage from method 24 goes the normal way.
- **Animals that cannot die:** byte `+0x230` keeps the health at 0.1 or more, but only in `CFCXCountersComponentAnimal` (`0x1119B06`). **Never write it for people:** in `CFCXCountersComponentAI` there is a pointer at that place, and the game crashes at the next hit (seen).
- **Parts of the body of people:** `CFCXCountersComponentAI` (table `0x42E00D0`) has pointers to three more `CCounter` at `+0x228`, `+0x230` and `+0x238`, made in `0x9ACA420`. Their damage method `0x1119C70` lets somebody die when one of the three is used up, whatever health is left, and some hits, such as takedowns, take the most health (`+0x1C`) at once.

### Spawning somebody (spawning was seen in the running game)

- **Spawn:** `0x2FC2A80(&out, archetype, x, y, z, angle x, y, z)`, the scripts' `SpawnEntityFromArchetype_Legacy`. The archetype is a 64 bit number, the angles are in degrees, and out is the entity's number or -1. It loads the archetype (`0xCCB120`) and makes the entity (`0xCEE0E0`) at once.
- **Archetype of somebody:** `0x2F9E530(&id)`. **Remove:** `0x2FB3140(&id)`. **Keep loaded:** `0x2FA6FD0(&id)`, the scripts' `IgnoreEntityLimiter`.
- **Anything can be spawned** this way, also what is not loaded: the function loads the archetype itself (`0xCEDCE0`, then method 4 of the loader at `[0x4FAC1A0]`, `0xCCA5B0`, `0x2C9530`), with a short stop. Seen with an animal and a person from the list below.
- **The list of archetypes:** `generated\worlds\fc5_main\entitylibrary.fcb` in `worlds\farcry5.dat`, 11,009 of them. `worlds\installpkg.dat` has a smaller one.
- **Test dummy:** a copy of an enemy whose `CPawnAi` update is left out after 1.5 s. In every frame the health and the three part counters get 1,000,000 as the most and twice that as the value.

### The game's archives and binary objects (read with the player's own files)

- **Archives** are pairs in `data_final\pc`: a `.fat` with the list and a `.dat` with the contents. The `.fat` starts with `2TAF`, version 10, and has the number of files at `+0x14`. From `+0x18` there are 20 bytes for each file: upper and lower half of the hash of its name, `size << 2 | packing` (0 none, 2 one LZ4 block), `place >> 3`, and `(place & 7) << 29 | packed size`.
- **Hash of a name:** CRC64, reflected, with the polynomial `0xD800000000000000`, starting at 0 and without a last step. The name is the lower case path with backslashes.
- **`.fcb` files:** `nbCF`, version and flags (16 bits each), two counts, and from `+0x10` one object. An object is: number of children, hash of its type, number of fields, the fields (hash of the name, size, value), then its children.
- **Numbers of children, fields and bytes** take one byte. `0xFF` means that 32 bits follow. `0xFE` means that 32 bits follow which tell how many bytes earlier, counted from this byte, the same thing stands already.
- **An archetype** (type `0x63243E40`) has the fields `0x1BA57278` (its number, 64 bits), `0x15193718` (class), `0x6EA390DB` (name with its path) and `0xB435B769` (file).

### Killing somebody, and vehicles

- **Kill:** `0x2FAAA10(&id, killer id)`, the scripts' `KillPawn`. It sends a damage of 100000 twice through the entity's method 13, so the game counts it as a normal kill (seen).
- **Vehicle of a person:** `0x2FA2C30(&id, &out)`, -1 = none (seen).
- **Damage of a vehicle:** `CVehiclePhysComponent` has a byte `+0x1BA` "may be damaged", which `0x111C000` and `0x1111470` check. Health is at `+0x144` to `+0x150`, parts are at `+0x120` to `+0x130`, `0x118ABB0` sets the health. The trainer sets the byte to 0 while the player sits inside. This works in the running game (seen).

## 10. Script functions

The game's scripts are Lua. `0x3303D0` pushes a function and `0x308BC0` stores it under a name, which gave the list in `script-functions.csv`. Each takes the Lua state. **This is the quickest way to find something new**: look for a script function that does nearly what is wanted, and see what it calls. God mode (`EnableGodMode`) and the look angles (`SetPlayerLookAnglesFromAngles`) were found like this.

Not looked at yet, but promising: `BeginTimedSlowMotion`, `OverridePlayerPosition` (`0x2FAC380`, takes a switch and a place). `SetSlowMotion` is used, see below.

## 10a. Needs, items, time and the shop

Read from the code and tested with the game's own functions on made-up objects. **Confirmed in the running game:** speed and the time of homeopathics. **Ran in the game without an error, by the log:** stealth and holding back enemies' shots. The rest was not seen in a log yet.

- **Stamina, oxygen:** `CFCXCountersComponentPlayer` (getter `0xFD44C0`, table `0x42E0490`): `+0x428` stamina, `+0x468` oxygen, `+0x470` oxygen of the mask. Each is a pointer to a value with `+0x18` now and `+0x1C` most. `+0x460` exhausted.
- **The player in the campaign** has (seen in the game) the class `CFCXCountersComponentPlayerMP` (table `0x42E3828`), made from that one. A hook in the first table alone never ran in the game. **For each class whose method is hooked, look for classes made from it**: their table can have its own version that calls the first one directly.
- **Speed:** method 141 (`0x11A3190`, for the second class `0x11A3370`) works out the speeds anew in each update, in the pawn's state: `+0x94` factor for walking, `+0xDB0` and `+0xDB4` sprinting (meters per second, 7.5 without changes). To change them, multiply after each call.
- **Perks and buffs** go through a table of numbered stats: `0x1426100(pawn + 0x18, stat, base, invert)`. Known: 17 walking, 18 sprinting, 43 breathing under water, 65 stamina drain, 66 duration of homeopathics, 94 oxygen drain.
- **Stealth:** in the rules (section 5) `+0x60` other than 0 makes the senses of the AI pass over the player, `+0x64` probably the companions. Read by `0x181D020`.
- **Senses:** `CSensorySystem` has table `0x46092A0`. A byte at `[[sensory + 0x210]] + 0x614` makes one AI blind (script function SetIsBlind).
- **Time:** `[0x4EB59F8] + 0x70` is how fast the game runs, a double, 1 = normal. Written by SetSlowMotion and by the game itself.
- **Inventory** (table `0x447D7E8`): methods 42 add, 46 remove, 53 set the number, 54 get the number, 56 how many more fit, 145 whether a recipe can be crafted (ingredients at recipe `+0x90`, 0x18 bytes each, product at `+0x58`). Removing with reason 12 is crafting, 18 selling.
- **Money** is an item, its number is at `[0x5059F48] + 0x28A8`. The trainer fills it to 999,999. Whether the game has a lower limit is not known; the trainer reads the amount back and accepts what is there.
- **Homeopathics:** `CInventoryItemPotion` (second table `0x447C530` at `+8`): `+0x4C` how many, `+0x60` works now, `+0x64` seconds left, run down by `0x1F69180`. At 0 that calls `0x1F62300(item, 0, 1)`, which also takes the effect away. So an effect is ended early by writing a very small number of seconds, not 0: with 0 the update does nothing and the effect stays.
- **Perk points:** `CFCXPlayerAbilitiesComponent` (getter `0xFD50F0`, table `0x43E3CA8`): `+0xE8` to spend, `+0xEC` earned, `+0xF0` spent. `0x1A62CD0` adds some. `0x1A507F0` buys one: its price (`+0x9C` of the perk) is taken from `+0xE8` and added to `+0xF0`. The player's update does not run while the perk menu is open, so a refill from there only comes after it is closed.
- **Fishing:** the slot `0x44B3EC0` holds the update of the state. The state starts at `self - *(int*)(self - 4) - 0x438`: `+0x27C` how whole the line is, `+0x3D4` for how long it has been at 0.
- **Countdowns with a name:** a tree at `[0x4FAE588] + 0x50`, sorted like the one for items. A timer has `+0x40` seconds and `+0x48` flags (1 runs, 2 counts up). `0xD7DAE0(timer, seconds, false)` sets it.
- **Countdowns of activities:** method 26 of `0x464D558` is called for each running activity. Its objectives are at `[+0x68]` (`+8` list, `+0x14` number), each with a timer at `+0x58`. `0x2E18870(timer, seconds)` adds to its limit.
- **Shop:** `[0x4FD27B8] + 0x60` is the list (`+0x20` entries of a number and a pointer, `+0x2C` count). The state of each number is in a map at `0x507AA10`, read with `0xDE24D0(map, &number)`: 0 locked, 1 for sale, 3 owned. Reasons for a lock, in the item: `+0x220` found, `+0x221` quests, `+0x248` resistance level, `+0x2F0` outposts, `+0x388` perks; `+0x3C0` online, `+0x3C1` Ubisoft Club, `+0x3C8` and `+0x3C9` add-ons.
- The script functions SetCraftingFulfill, SetCraftingUnlockAll, SetShopItemsUnlockAll and GiveSkillPoints do nothing in this build.

## 10b. Jumping, sprinting and firing

All of this is used by the trainer and confirmed in the running game: bunnyhop, shooting while sprinting and autoshoot.

- **Input:** `0x1BAC780(pawn)` = pawn state `+0xBF0`, the part that reads the player's actions (`+0x240` = pawn). Actions are the crc32 of their names in lower case (`jump` = `0xA7B30616`).
- **Wishes:** the input tells the pawn a wish, kept in a list at pawn `+0x88` (0x10 bytes each: number, `+8` seconds). `0xEECC90(pawn, wish, seconds)` tells one that ends by itself, `0xEECD50(pawn, wish)` one that stays, `0xEF2740(pawn, wish)` takes it back, `0xF01E70(pawn, wish)` asks for it.
- **Jump:** if `0x1B96DE0(input)` allows it, wish `0x35` for 0.1 seconds. The states for walking then start the jump when the player is not in the air.
- **Whether a jump button is held, on any device:** used by the trainer for bunnyhop, so that it works with a controller and changed keys.
  - The inputs of a player are at `[[[[0x4FB3110] + 8]] + 8] + 0x248`, with the number of players at `+0x14` of the list's object.
  - The bindings are a list at inputs `+0x1528`, 0x78 bytes each: `+0x00` type, `+0x04` level, `+0x28` list of buttons, `+0x60` list of actions (0x24 bytes each, the crc32 first), `+0x74` switched on.
  - `0x2746A0()` gives the input devices, and `0x272B50(devices, level, button, raw)` the value of a button now. The trainer counts more than 0.3 as held.
  - `0xD51BF0`, `0x2793C0` and `0x279440` look similar, but only say whether a button exists or is bound.
  - The jump event itself arrives in `0x1B9DD90(listener, event)`, slot 3 of table `0x44078A0`, which compares the action with the global `0x4CD072C` and then calls `0x1BC4750(input)`.
- **In the air:** method 87 of `[0xF48950(pawn, 0) + 0x4E0]`.
- **States of the pawn:** pawn `+0x70`. `0xF01330(states, kind)` = is in a state of that kind: `0x5D` shooting (`CStateShoot`), `0x2C` reloading (`CStateReload`), `0x2F` `CStatePrepareWeapon`, `0x24` melee.
- **What may be done meanwhile:** `0xEEFC60(states, action)` asks every state the pawn is in, with numbers of their own: `0x11` sprint, `0x43` shoot. Slot 1 of each state's last table answers 0 no, 1 yes, 2 no opinion. One no is enough to forbid it, and at least one yes is needed.
- **Flags** at `0x1BAE140(pawn) + 8`: `0x40` jump now (cleared when done), `0x80` sprints.
- **Whether a sprint goes on:** `0x1B97010(input)`, asked in each update by `0x1BFAA10`. `0x1B972C0(input)` ends it. It needs the way forward (`input +0x1CC`), no aiming (pawn state `+0x311`) and leave from all states. The sprint is the highest bit of pawn state `+0x1A8`.
- **Shooting in a sprint:** the shot is allowed, but `CStateShoot` (table `0x44BC768`, slot 1, `0x20DC940`) answers no to sprinting, so the first shot ends the sprint. The trainer changes that answer to no opinion for the player.
- **Waiting for the weapon:** `CStateShoot` is entered at once, but its shots only begin when method 7 of `CPawnLocomotionPlayer` (table `0x43F7A98`, `0x1AD1ED0`) says yes. That needs the pose of sprinting, `+0x124`, to be back at 0. Nothing else asks this method. Seen in the game: with only the change above, the shot came when the sprint ended.
- **Where shots in a sprint go:** exactly where the player looks (0.0 degrees off in the log), although the weapon is drawn in its sprint pose. Turning the bullets to a target works the same as when standing.
- **Firing without the trigger:** wish 7 with a short time, told again in each frame. The game keeps to the weapon's rate, and takes the wish back after each shot of a weapon that needs one pull per shot. This is how autoshoot works. Only weapons with the bullet strategy (`[weapon + 0x1E0]` has table `0x4439FA0`) are fired, and only while they are out: the highest bit of the byte at `[[weapon + 8] + 0x10] + 0xE8`. Pawn state `+0x312` says that the player pulls the trigger. A wish that ends by itself replaces the one that stays, so it must not be told then.
- **How a layer of states works:** pawn `+0x70`, list `+0x30`, 0x1B8 bytes per layer: state `+0xE0` with its phase `+0xF0`, next state `+0x188`. Phase 2 waits for slot 27 of the state's last table, and phase 3 runs it (`0xF18150`).
- **Trigger:** `0x1BC4FA0(input, event)`. Most weapons get wish 7. Those that fire when the trigger is let go (`0x1D73DC0(weapon)`) end the sprint there, unless the weapon's method 42 (`bCanUseWhenRunning`, value `+0x1BDC`) says yes.
- **Reloading in a sprint** is numbered stat 31 (`0x1D74990(weapon)` asks the weapon and its pawn). It is asked for by reloading and by staying in the sprint, not by the shot.
- **Where the stats are:** `[pawn + 0x48]`: `+8` list of 16 bit places, -1 = none, `+0x28` values of 0x28 bytes: list of sources, then `+0x10` and `+0x18` amounts to add, `+0x14` and `+0x1C` factors, `+0x20` the most. The largest float means not set. A stat that is a yes or no counts as yes above 1, starting from 1. `0x1414270(stats, stat, &source)` adds a source, `0x144FD10` removes it, `0x1419530(stats, stat)` works the values out again and passes over sources it does not know.

### How high a jump goes

Used by the trainer (Jump height) and confirmed in the running game.

- Pawn state (`[pawn + 0x2A68]`): `+0x80` = the usual height, `+0x7A8` = the one that counts. Data loading writes them at `0x1BA05FD`.
- Pawn `+0x2B50` = a height asked for by a script, set with `0x1BE13A0(pawn, height)`. `0x1BAC7E0(pawn)` reads the one that counts.
- The jump starts at `0x1AEA4FE`, which hands the height to `0x744F40(controller, height)`.

### Being knocked down

The trainer's No ragdoll, confirmed in the running game.

- The state is `CStateStun`, asked for by wish `0x18`. It is told by damage (`0x111AF5D`, `0x111B1F4`), by a used up stun health (counters `+0x4B8`, `0x1121160`) and by a crash (`0x2052EB5`).
- **List of all states:** `0x508DC70` (pointer, count at `+0xC`), one entry for each state. The function at entry `+0x48` is asked with (pawn, how) whether the pawn must go there. For stun the entry has table `0x44C4818` and the function is `0x2095F80`. The trainer answers no for the player.
- What calls `+0x48` was not found. Being downed is another state (`CStateDown`) and is left alone.

### Falling and landing

Part of the same switch, confirmed in the running game.

- **State:** `CStateInAir`. In the class, the pawn is found over the base list at state `+0x20`.
- **How hard a landing is:** `0x20224B0(state)` compares the fall with the limits from `0x1BA7290(pawn)`: five heights from `+0x00`, then the damage for strength 1, 2 and 3 at `+0x14`, `+0x18`, `+0x1C`. Stats `0x56` to `0x59` and `0x132` change the heights. The result is 0 for soft, 1 to 3 for a landing with an animation, 4 and 5 for a deadly one.
- **The landing is told** through table slot `0x449D718` (`0x2028CF0`), with the strength at `+0x10` of the message. It is kept at state `+0x68`, and `0x203B300` works out the rest:
  - `+0x6C` = animation, sent as `Landing_Type` (id at `0x4CD1834`) by `0x20540D0`. 0 is a usual landing, 6 a deadly one.
  - `+0x70` = hard landing: holds the view and forbids some actions. `+0x71` = the weapon goes down, unless its class is in `KeepWeaponDuringStumbleAnimation` (static data `+0x15C`).
  - Damage goes through `0x1BDEF70(pawn, deadly, amount)`, with the amount changed by stat `0x46` (`0x1426100(pawn + 0x18, stat, value, true)`). God mode skips it. The byte `0x4CC8FAC` decides whether damage for strength 1 to 3 is done here at all.
- **The trainer** tells strength 0 for the player and does the damage itself. Strength 4 and 5 are only changed with god mode on.
- **A long fall:** pawn `+0x3524` is set by the update that ends at `0x211E62A`, and `0x204FD50` then sets state `+0x91`. That takes the weapon away: slot 1 of table `0x449D720` (`0x2020AC0`) says no to actions 1, 9 and `0x22` and yes to `0x4F`, and slot 2 (`0x2035594`) no longer lets kind `0x15` stay. The trainer changes these answers for the player, not the flag, because action 8 is only allowed while the flag is set.
- `CStateInAirWithGravityBelt` (Mars add-on) has copies of all this (`0x203BF00`, `0x2054320`), which the trainer does not touch.

## 10c. The game's crosshair (reticle)

- **It is not in the middle of the screen, on purpose.** The game moves the middle of the camera's lens: the view (`0xE673E0(views, 0)`, 0x450 bytes each) has the shift at `+0x428` (two floats, 1 = half the screen), and `0x3A4A80` puts it into the projection. Where the player looks is therefore beside the middle of the screen, and the crosshair is drawn there. Down is positive.
- **From the view to the screen:** the weapon copies it to `+0x4E4` and adds its sway (`0x1DC09F0`). `CFCXUILogicReticle` (table `0x450B2D8`, method 3 `0x239E8D0`, each frame) keeps it at `+0x47C`, `+0x480` and hands it to its `CFCXUIElementReticle` at `+0x2D0` (`0x2371B10`, then `0x2465F70`).
- `0x2465F70` works in 1920 x 1080: 960 + 960 x right, 540 + 540 x down, corrected for screens that are not 16:9. If the object at `[[game +0x48] +0x80] +0x144` holds something other than 0, 0, it adds `(1 - y) * 540 * down` for places below the middle. What that object is, is not known.
- **CFCXUIElementReticle** (table `0x44F0A28`): `+0x10` = 2 when it is loaded, byte `+0x20` = shown. Method 9 (`0x2350350`) shows or hides it. Its clips: `+0x98` ReticleMC (all lines and the dot), `+0xA8` ReticleDotMC, `+0xC8` to `+0xE0` left, right, up, down, `+0xB8` TargetLinesMC and `+0xC0` ReticleRocketCircle (locking on). Methods of a clip: 1 is it there, 6 move (two doubles), 21 alpha, 23 show.
- The kind of crosshair is set in `0x237F640`: -1 none, 0 without the upper line, 1 all four lines, 2 not looked at, 3 locking on.
- **Straight ahead on the screen:** the fourth row of the view-projection is the way the player looks. Put through the other rows it gives the place of the crosshair, also without the game's objects. The circle for aiming uses that.
- **Aiming down the sights:** weapon `+0x550` goes from 0 to 1. IceWare's crosshair fades with it, but not in third person, where the arms are not shown (`+0x671` of the pawn's state).
- Confirmed in the game on 2026-12-25: the place, hiding the game's crosshair, hiding ours with the sights up, and the circle.

## 10d. The game's HUD

The UI is made with "Fire", Ubisoft's own player for Flash movies. What is on the screen while playing comes from two places. Hiding both is confirmed in the game, and the game's menus stay.

- **CFCXHudService** (pointer `0x508E798`, table `0x44F37F0`) has a list of players at `+0x60` with their number at `+0x6C` (the highest bit is a flag). An entry has `0x18` bytes, with the player's part of the HUD at `+8`:
  - `+8` and `+0x28` are two movies. `0x8EDC10(movie)` shows one and `0x8E76D0(movie)` hides it. The byte `+0x28` of a movie says that it is hidden, and `+8` is its player.
  - `+0x88` starts 18 parts of 16 bytes each, with a 64 bit mask of the reasons to be hidden. Their names are listed at `0x4CCDC90`: interaction, ammo, blood, grenadeindicator, stealthindicator, xpindicators, objective, tutorial, objectiveindicator, weaponswapping, warning, arenaenemycount, floatingpopup, openworldsuccess, centremessage, progressbar, bleedouttimer, tutorialpopup.
  - Method 29 (`0x244B890(service, visible)`) is the game's own way to hide all of it. It sets reason `0x20` in every part (`0x2472600`) and hides the movies. Method 28 (`0x244B7E0`) does it for one player, and method 68 (`0x244B570`) sets any reason.
- **CUILayoutFire** (table `0x41E5EA8`) is one layout of the newer UI: `+0x18` visible, `+0x19` active, `+0x0C` state (4 = ready), `+0x30` movie, `+0x38` what draws it (table `0x41E6AB8`). Method 8 (`0x8EBD20`) draws it, also on other threads. Method 9 (`0x8F1AD0`) shows or hides it, and calls method 29 of the drawing part (`0x8ED6E0`) so that the old picture goes away.
- **Which layout is the HUD:** crosshair, compass, health and the like share one, and each menu has its own. The crosshair leads to it: its clip (`+0x98`), then `+0x18`, `+0`, `+0x30` and `+0x10` is the same object as `[layout +0x30] +8`. The trainer does not draw that layout and calls method 29 of its drawing part instead.
- The script functions such as `SetHudVisible` do nothing in this build.

### Colors of the HUD and of the menus

Confirmed in the game on 2026-12-29.

- **A clip of the UI** (table `0x41E61A0`) has a color that its picture is multiplied with: method 52 (`0x8EFC80`) sets it and method 53 (`0x8D9070`) reads it. It is eight floats: four to add, four factors, each as red, green, blue and opacity. Method 1 says if the clip is there.
- **The parts of the HUD** are classes named `CFCXUIElement...`. They share one update, `0x23991E0` in slot 4 of their tables, and hold their main clip mostly at `+0x98`. `+0x28` is what holds their movie. Tables: Reticle `0x44F0A28`, Compass `0x44E8E68`, Health `0x44EA7E0`, HudObjective `0x44EBF30`, Looting `0x44EEB90`, Interaction `0x44ED178`, HudGunsForHire `0x44EB880`, WeaponWheel `0x44F3E90`, WeaponWheelPC `0x450DCC0`. The rest are in `hudcolors.cpp`.
- **Ammo** is `CFCXHudWeapon` (table `0x44F7B70`, clips at `+0x210` and `+0x260` to `+0x280`), and `CFCXHudInteraction` (`0x44F85D0`) has more prompts.
- **These updates run on more than one thread** (seen), so a list about them needs a lock.
- **Whole menus.** The player below Fire is Adobe's Flash Lite. From a layout: `+0x30` movie, `+8` file, and in the file `+0x50` lock, `+0x90` then `+8` then `+8` the core of the player. The core has level 0 at `+8`, and `+0xB0` of a level is the root of everything in the movie. `0x33D3470` and `0x33D5A90` take and release the lock (at `+0x10` of what `+0x50` points to). The game draws under it.

| In a piece of the movie | Meaning |
|---|---|
| `+0x40` | matrix, 16.16 fixed point: a, b, c, d, then x and y |
| `+0x58` | color: a number (1 = has factors, 2 = adds something), then factor and addition for opacity, red, green and blue as 16 bit numbers, 256 = 1.0 |
| `+0x74` | its place in pixels: left, right, top, bottom. `0x80000000` until it was drawn |
| `+0xA8`, `+0xB0`, `+0xB8` | the piece above it, the next one beside it, the first one inside |
| `+0xC0` | what it shows. The byte `+0xD2` of that is the kind: 0 shape, 1 bitmap, 2 button, 4 text, 6 clip, 7 morph shape, 9 text field, `0x60` stands for the one at `+0` |
| `+0x126` | not 0 for a mask, which is not drawn itself |
| `+0x12C` | bit 1: the movie's own animation does not move or color it any more. Only set it on the root |

- `0x343BEC0(piece, color)` sets the color, and `0x343BA90(piece)` throws away a kept picture of it. The frame of the movie is at core `+0x42C` (left, right, top, bottom in twentieths), and the matrix that makes pixels of it at `+0x710`.
- The menus have 17 to more than 3,500 pieces. The map and the background of the pause menu are pictures that fill the screen, so the trainer leaves every picture over 60% of the screen in both directions alone and colors the largest parts that have none inside.
- **Open:** the movie with crosshair, compass and health was not seen in `0x8EBD20` while its color was set, so what is in it and in none of the classes keeps its color.

## 10e. The world: time of day, weather, map and travel

Found on 2026-12-27. Unless a line says "seen", all of this is **from code** and has not been tried in the running game. The first bytes of the functions here were compared with the Ubisoft+ file: where they are reached by a jump, only the jump target differs.

### Time of day

`look = [[0x4CCBFF8] + 0x10]` is the same object that keeps what the world looks like (section 11).

| Offset | Meaning |
|---|---|
| `+0xF20` | the clock in use, 0 = setting the time does nothing |
| `+0xF24` | game seconds for each real second (seen: 1.0) |
| `+0xF28` | seconds of the day (seen) |
| `+0xF2C` | the time that was set last |
| `+0xF30` | a second clock, used instead when byte `+0x6D2` is not 0 |
| `+0x10A8` | the time as 0 to 1 |
| `+0x12E8` | counts the days |

- `0x10E6F90(look, bool at once, float seconds)` sets the time. The trainer calls it, which works in the running game (seen).
- `0x10EF4B0` moves the world on in every frame. The scripts' `SetTimeScale` ends in `0x10E8E10`.

### Weather

The same object also keeps the storm:

| Offset | Meaning |
|---|---|
| `+0xD40` | strength |
| `+0xD44`, `+0xD48` | where the change starts and ends |
| `+0xD4C`, `+0xD50` | how long the change takes, and how much of that has passed |
| `+0xD54`, `+0xD58` | the value now and in the frame before |

What the world uses is `+0xD40` times `+0xD54`. It is stepped in `0x10EF51C` to `0x10EFC68`.

- **Start:** `0x10E7630(look, strength 0 to 1, seconds, end value 0 to 1)`. `StartStorm` is `0x2FC4890(seconds)`: the same with 1 and 1, and then method 6 of the object at `look + 0x130`.
- **Stop:** `0x10CAA40(look, seconds, bool)`. `StopStorm` also calls method 7 of the object at `+0x130`.
- **Wind:** `0x10E8FB0(look, &name, a, b)`, removed by the script function at `0x2F84BA0`.
- **Fog:** `0x10E4210(look, &name, a, b)`, removed by `0x2FB3550`. Both keep overrides under a name.
- The game's own weather changes by itself in between, so a fixed weather has to be set again.

### The map's fog of war

`CFogOfWarService` is `[0x4FD2838]`.

| Offset | Meaning |
|---|---|
| `+0x40` | 1024 x 1024 bits (0x20000 bytes), 1 = uncovered |
| `+0x200DC`, `+0x200E0` | multipliers of the radius that is uncovered around the player |
| `+0x200F4`, `+0x200F8`, `+0x200FC` | that radius on foot and for two other ways of moving |
| `+0x20110` | switched on |
| `+0x20113` | places may be uncovered (`SetCanUnfog`) |

- `ResetFogOfWar` (`0x1510590`) fills the bits with 0. **So filling them with 1 should uncover the whole map.**
- The map's picture is 256 x 256 and is made from the bits in `0x2511250`. A dot is only clear when all 4 x 4 bits are set.
- `0x14E9FE0` works out the radius, so a larger one is another way.
- **Careful:** whether the bits end up in the save game was not checked. They probably do. Keep a copy of the old ones.

### Markers on the map

`CMapObjectiveMarkerManager` is `[0x5061C60]`. It keeps the markers in a hash table: places at `+0xE0` (a pointer for each), number of places at `+0xD8`, number of markers probably at `+0xD0`. An entry is `next, u64 id, marker`.

`0x1859C90(manager, &out, id, 0)` finds a marker by its id. The answer is counted, so it has to be given back. Reading the table directly avoids that.

| Offset in `CMapObjectiveMarker` | Meaning |
|---|---|
| `+0x138` | place in the world, three floats |
| `+0x150` | name |
| `+0x160` | offset of the icon |
| `+0x170` | switched on (byte) |
| `+0x180`, `+0x190` | type of the marker while locked and later |
| `+0x1A8` | entity where the player appears |
| `+0x1C0` | **the outpost it belongs to**, an entity id |
| `+0x260` | its own id |

- **The player's own marker:** `0x17D9CC0(player index)` returns 0x28 bytes: `+0x00` the index, `+0x04` the place, `+0x10` a state (0 and 2 = no marker shown), `+0x18` the id of a marker when it was put on one. When there is such an id, the game takes the place of that marker instead. Without a marker it returns an empty entry at `0x4CCE480`. The compass (`CFCXPlayerMarkerIndicator`, method 2, `0x2499CC0`) does just this. The index comes from `0x1750EB0(&out, &player id)`.
- The height in the player's own marker was not checked. It may be 0, so ask for the ground there (`0x5DBAA0`) before going to it.
- **Outposts:** all markers with a `+0x1C0` belong to one. How to tell which are freed is below.
- Icons for objectives are set with `0x147B3A0`, which the scripts' `SetObjectiveMarker` (`0x2FBD300`) ends in.

### Outposts

From code. The game calls an outpost a safe house.

- `[0x5059F20]` is `CFCXOpenWorldManager`. `+0x3B8` points to a list of entity handles, and the count is the four bytes at `+0x3C4`. The entity is at `+0x10` of each handle.
- The entity has a `CSafeHouseComponent` (class getter `0xFD6EA0`). To get a component from an entity: `0xCCD250(entity, &class id)`.

| Offset in the component | Meaning |
|---|---|
| `+0xB0` | **state** (`UiSafehouseStateEnum`): 0 unused, 1 hostile, 2 liberated |
| `+0xB8`, `+0xC0` | its marker, the marker of its cargo |
| `+0xC8` | the region it belongs to |
| `+0xDE` | is a compound (byte) |
| `+0x118` | distance at which the marker is switched off |

- So the list of outposts that are not freed yet is: walk the list and keep those with state 1.
- Scripts: `IsSafeHouseHostile` `0x2FAA270(&id)`, `IsSafeHouseUnlocked` `0x2FAA330`, `GetClosestSafeHouse` `0x2F9F630`, `UnlockSafeHouse` `0x2FCA1D0`, `LockSafeHouseHostile` `0x2FAB7A0`, `IsSafeHouseAlarmActivated` `0x2FAA1B0`, `IsSafeHouseAIInCombat` `0x2FAA0F0`. `UnlockAllSafeHouses` (`0x2FCA0C0`) walks the list above with `0x1709070(manager, 1)`. **Unlocking changes the progress of the save game.**

### Teleport and fast travel

The game has one function for all of its jumps, with the loading of the place:

1. `0x17DF250(params)` fills 0x78 bytes with the usual values.
2. Fill in the rest.
3. `0x17D6150(params)`, which the game calls `CTeleport::Execute`. It hands the job on under that name, so it does not happen at once.

| Offset in `params` | Meaning (names from the game's own log text) |
|---|---|
| `+0x00` | entity to move |
| `+0x08` | entity to go to, or nobody |
| `+0x20` | `destPos` |
| `+0x2C` | rotation (guess) |
| `+0x38`, `+0x44` | `remoteDestPos`, `dynLoadEntityPos` |
| `+0x50` | `saveType` |
| `+0x54` | `loadingScreen` |
| `+0x55` | `noSynch` |
| `+0x56` | `zCheck` |
| `+0x57` | `resetEntities` |
| `+0x58` | `waitPlayGame` |
| `+0x59` | `changedEngineFlags` |
| `+0x5A` | `fastTravel` |

- One caller, `0x1CCDBA8`, fills in only a place and the usual rotation, so no target entity is needed. It also sets the word at `+0x54` to 1, so a loading screen and no `noSynch`.
- The scripts' `TeleportEntity` is `0x2FC67A0`. The map itself calls it in `0x2515FC1`, with a loading screen and without `zCheck`.
- **Fast travel allowed (solved, from code):** `0x15CF510(CFCXPauseService)` says yes or no. The map's own fast travel, `0x2515EB0`, asks it, and so does `0x250C870`. It says no when one of these is true:
  - byte `+0x16C` or `+0x16D` of `CFCXPauseService`, `[0x5055150]`, is 0. The first is set by `SetFastTravelEnabled` (`0x15F6670`), also when a mission fails and around challenges.
  - a challenge is running: `0x1AA2540([0x506BD58])` looks at byte `+0xA8` and at `+0x82` (4 to 7) of `CFCXChallengeManager`.
  - the player is knocked down or dead: method 40 (`+0x140`, `0x1152340`) of the player's `CCountersComponent` is method 38 (`0x11523A0`, health used up but not dead) or method 39 (`0x1152280`, dead).
  - an invasion: byte `+0x78` of `CInvasionService`, `[0x4FD1590]`, or byte `0x4CC8FAC` is 0 while that service exists. The fog of war sends the uncovered map to somebody who joins only while `0x4CC8FAC` is set, so it most likely stands for being the host of a co-op game (a guess).
  - the object from the function pointer at `0x4CC46A8` says no with its method 15 (`+0x78`). That pointer starts as `0x1581F00`, which gives nothing, and then this check is skipped. Which object it gives later was not seen.
- `0x2515EB0` also stops when the number at `+0x32C` of `[0x505CBB0]` (`CFCXCampaignGameFilesService`) is not 0, or when no marker is chosen.
- **For fast travel at any time:** calling the jump above (`0x17D6150`) leaves out all of these checks. Byte `+0x16E` only keeps the map from opening.

### Picking a place on the map (worked in the running game)

The map's page is `CModifierWorldMap` (set up in `0x2518D60`). It works in steps. The step it is in is byte `+0x14A`, a step inside of step 3 is byte `+0x153`.

- **Table of the steps:** `0x4CD7C60`, 0x58 bytes for each. It is data that the game fills in when it starts, so a pointer can be swapped there. The first pointer of a step is called as `(page, event)`, with event 0 in every frame.
- **Step 4 is the free cursor:** pointer at `0x4CD7DC0`, function `0x252CEE0`.

| Offset in the page | Meaning |
|---|---|
| `+0xB28` | the icon under the cursor, 0 without one |
| `+0xB3E` | the key to pick something was pressed (byte, set by `0x251BAF0`) |
| `+0xB45` | the cursor is on the player's own marker |
| `+0x69C`, `+0x6B0`, `+0xBB4` | middle of the map, its scale, and the cursor. Place in the world = (cursor - middle) x scale |
| `+0x1178`, `+0x1338` | values that are on while something else has the attention, such as the question |

- `0x2516990(page, out)` gives the place under the cursor in the world, for mouse and controller. The key for the marker is `0x2520C30`.
- **The question "travel there?"** is asked in `0x250F3F0`: title `0x27412` and text `0x16C58` from the game's texts (`0x174F080([0x505CB90], out, number, values, 0)`), buttons from `0x250FC00(page, question, &on)`. The question goes into the store of values `[0x4F84958]` under the key at `0x4FBD784`, and `0x2158AA0(page + 0x1320, &on)` shows it.
- The buttons are a list at `+0x20` of the question, 0x38 bytes each, with the function at `+0x18`: `0x250F3E0` arrives by air, `0x250FBF0` on the ground. Both lead to `0x2515EB0`, which needs a settlement. The trainer puts its own functions there.
- `0x1606270(CFCXPauseService, 0)` closes the map, as `ShowWorldMap(false)` does. The jump is started after that.

### Moving an entity, gravity

- `0xCEAFF0(entity, const float place[3], 0)` puts an entity somewhere at once, `0xCD1B30(entity, out)` reads its place. The scripts' `SetEntityPosition` is `0x2FB99F0(&id, axis, value)`.
- An entity from its id: `0xB27D60([0x4FAC1E0], &handle, id)` or `0x2739A0`. The handle is counted.
- **The player too (from code):** the third argument of `0xCEAFF0` is who moved the entity. It is passed on at `+0x28` of `CEntityMoveEvent`, and a part ignores only the events that it caused itself. With 0 there, the physics component takes the event (`0x82F1418`) and moves its body to the new place. So the player should stay where they are put, and NoClip can set the place in every frame. **NoClip works this way in the running game.** The person is also taken out of the physics with method 62.
- **The view belongs to the body:** the angles that the game keeps for the view are relative to the turn of the entity, and limited to it. Without the physics the body does not turn along, so the view stops at some angle. The game's own helper `0x161E4F0` shows the way: turn the entity with `0xCE9420(entity, {0, 0, yaw})`, work out the angles again with `0x1A94D80`, set them with `0x1A76920`.
- **Gravity of one entity:** the scripts' `SetGravity` is `0x2FBA770(&id, const float vector[3])`. It takes the entity's physics component (class getter `0xADA120`), the body at `+0x4E0` and its method 100 with the vector. A second class (`0xADA1C0`) is handled after that.
- **`CCharacterPhysComponent`** (table `0x4237638`), the physics of a person: body `+0x4E0`, a second one at `+0x4F0` (ragdoll, a guess). Methods: 48 (`+0x180`) sets the place, 49 reads it, 50 sets the rotation, 51 reads it, 62 (`0xBA0B40`) switches the physics on or off, with the state in byte `+0x5D1`. In its update (`0xBAFFD0`) it writes the body's place into the entity.
- For NoClip the falling has to be stopped as well: either method 62, or the speed set to 0. `SetWorldSpeed` (`0x2FC0040`) writes three floats at `[pawn + 0x2A68] + 0x598`.
- `SetImmuneToCollisions` (`0x2FBB8E0`) sets byte `+0x207` of `CFCXCountersComponent`. By that class it is about damage from collisions, not about walking through walls (a guess).
- **Where the numbers are:** a person's body has a part at `+0x50`, and its gravity is three floats at `+0x294` of that. Vehicles, dead bodies and loose things use the one of Havok's world: `[[[0x4F7E828] + 0x118] + 0x28] + 0x20`. Bodies that sleep only notice a change when something wakes them.
- The game jumps harder with more gravity, so that a jump stays as high as before.

### The player's name and picture

The game takes both from `uplay_r1_loader64.dll`:

- `UPLAY_USER_GetNameUtf8()` returns the name, `UPLAY_USER_GetAccountIdUtf8()` the account.
- `UPLAY_AVATAR_Get(account, size, &pixels, &request)` asks for the picture. Size 1 is 128 x 128, four bytes for each pixel, from the top, **blue first**. It is there once `UPLAY_HasOverlappedOperationCompleted(&request)` says so, and `UPLAY_AVATAR_Release(pixels)` gives it back. The game does this in `0x6095A60` and `0x2FFF70`.

## 10f. The wingsuit

From code. `CVehicleTypeWingsuit` is the wingsuit in the world, `CVehicleWingsuitPhysComponent` (table `0x42DAF68`) its physics.

The settings are `CVehicleWingsuitProperties` (table `0x4419D28`), and those of the flight begin at `+0x50` in it, with their own table `0x41BAED0`. They are registered in `0x7678F0` and get their first values in `0x70E050`. **The files of the game probably replace these values**, so read them in the running game before changing them.

| Offset from the flight settings | Name | First value |
|---|---|---|
| `+0x10` | `fMaxRollAngle` | 0.785 (45 degrees) |
| `+0x14`, `+0x18`, `+0x1C` | `fRollVelScale`, `fRollVelMax`, `fRollAcc` | 2, 5, 1 |
| `+0x20` | `fMaxPitchAngle` | 0.698 (40 degrees) |
| `+0x24`, `+0x28`, `+0x2C` | `fPitchVelScale`, `fPitchVelMax`, `fPitchAcc` | 1.5, 5, 1 |
| `+0x30` | `fPitchSpeedScale`: faster when pointing down | -8 |
| `+0x34` | `fRollAngleToTurnSpeed` | -2 |
| `+0x38` | `fTurnAcc` | 1 |
| `+0x3C` | `fUpPitchAngleSpeedFade` | 2 |
| `+0x40` | `fBaseSpeed` | 8 |
| `+0x44` | `fSpeedTurnMax` | 12 |
| `+0x48` | `fDownSpeed`: always pulls down, "to simulate gravity" | -0.5 |
| `+0x4C`, `+0x50` | `fLowAltitudeGlideHeight`, `fLowAltitudeDownSpeed` | 0, 0 |
| `+0x54`, `+0x58`, `+0x5C` | the brakes | 3, 4, 6 |
| `+0x60` | `fMaxSpeed` | 13 |
| `+0xE0`, `+0xEC` | opening the parachute by itself | 1, 0.5 |
| `+0x144` | `bAllowPitchUp` | 0 |
| `+0x148` | `fPitchUpRestoreRate` | 20 |
| `+0x150` | `fWindPitchFactor` | 1 |

- **For a flight that never ends:** `fDownSpeed` to 0, `bAllowPitchUp` on, and larger speeds and angles. The hang glider has almost the same settings with other offsets (`0x70DC51C`), so do not mix them up.
- **Who reads them (solved, from code):** `0x72F5F0`, method 84 of the wingsuit's physics body (table `0x41BDC38`, 0x620 bytes, made in `0x70E2C0`). The body keeps **its own copy of the flight settings at `+0x438`**, so `fMaxSpeed` is at `+0x498` of the body and `fDownSpeed` at `+0x480`.
- **From the component to the body:** `[[[component + 0x70]] + 0xC0]`. The object in between (table `0x41CE6F8`) only passes calls on. The list at `+0x70` is filled in by method 122 (`0x1118CF0`). The number of entries is in the four bytes at `+0x7C`, 0 without a flight.
- **Best place for a cheat:** change the copy in the body while the wingsuit is open. It is only for this one flight, and a new body starts with the normal values again.
- The component keeps the id of a resource at `+0x450` and its pointer at `+0x458` (0 = none, 1 = not looked up yet). `0x10F7B80([0x4EB5AA8], &id)` looks it up. `[resource + 0x18]` is the `CVehicleWingsuitProperties` with the settings above, and method 122 hands `+0x50` of it to the new body.
- **The function has a limit of its own:** 27.77 m/s along the ground. For more, the speed of Havok's rigid body has to be set after the step (body `+0xB8`, its motion at `+0x150`, method 19, speed at `+0x230`).
- **Opening it:** `DeployWingsuit` is `0x2F977B0(&id)`, which ends in `0x1BE4930(pawn, 1)`. The conditions are in `0x1CADA90`: `+0x33C` allowed at all, `+0x340` lowest height, `+0x344` lowest speed.

## 10g. Effects on the screen

From code. Effects such as those of drugs are named and run on a person.

- **Start and stop by name:** `StartPostFX` is `0x2FC41C0(&entity id, &name)`, `StopPostFX` `0x2FC5AF0`, for all players `0x2FC5D40`. The strength is set with `0x2FBEE20(&entity id, &name, value)`.
- The name is looked up with `0x1BA7660(&name)`.
- **`CPostFxManager`** (table `0x4406380`) is a single object, `[[0x4CD01C8] + 0x10]`, and not a part of a person. At `+0x198` is a list with 0x18 bytes for each player (number of the player, then a list of running effects at `+8`), with the count in the four bytes at `+0x1A4`. Method 9 (`0x1BED3F0`) steps each effect with `0x1BF20D0` in every frame.
- **Every effect starts in one place:** `0x1BDB000(manager, kind, &handle, info, strength)`, with about 75 callers. It goes on to `0x1BDAEE0`, which returns a number for the effect. Stopping is `0x1BE74C0(manager, kind, &handle, info, how)`, a new strength `0x1BE0470`.
- **A running effect:** `+0x04` busy, `+0x08` what is playing, `+0x38` strength, `+0x3C` time, `+0x40` state, `+0x48` its settings (`CPostFxInfo`).
- **Hiding effects (worked in the running game):** what is playing is a sequence, with its state at `+0x50`, its speed at `+0x6C` and its **weight at `+0x70`**. Each part (blur, colors, masks, distortion) is multiplied by that weight in every frame. With 0 nothing shows, while the effect starts and ends as usual. The game only writes the weight while an effect fades, so it has to be kept and put back for effects that are still running. `+0x64` is not the weight: with 0 there the effect stays on the screen.
- The kinds of effects are clips: `CBlurPostFxClip`, `CColorBurnPostFxClip`, `CColorMaskPostFxClip`, `CDOFPostFxClip`, `CMotionBlurPostFxClip`, `CRGBSepPostFxClip`, `CSourceDistortionPostFxClip`, `CExposurePostFxClip` and `CBloomPostFxClip`, with tables from `0x42989E0` to `0x4299B18`.
- **Where the results go:** the clips fill one description of the whole screen, built in `0x84BCFA0`: `+0xA0` blur, `+0x100` color mask, `+0x150` split colors (`RGBSeparation`), `+0x1A0` color burn, `+0x1D0` distortion, `+0x210` motion blur. Each is a class `CDescPostFx...`. The renderer has a class `CScenePostFx...` for each, like the one for the depth of field.
- **Ideas for a switch, none tried:** set the strength at `+0x38` of each running effect to 0 in every frame, before method 9 runs. Or switch off the kinds in the renderer in the same way as the depth of field, where byte `+0x10` is the switch. The strength is the first one to try, because effects still start and end normally for the game.

- **Why the weight alone is not enough:** a new strength (`0x1BE0470`, then `0x1B95060`) writes the weight again later in the same frame, for example in drugged water. The safe place is the clip itself, right before it is used: its method 65 gets its weight at the clip's `+0x90`. That is `0x4298FD0` for blur, `0x4299450` for burn, `0x42998D8` for the mask, `0x4299B18` for split colors and `0x4299690` for distortion.
- Exposure (`0x42989E0`) and bloom (`0x4298BE0`) ignore the weight. Their methods 36 (start) and 39 (stop) have to be skipped, both or neither.
- The same clips are used for other things too, so only the ones in the manager's list should be hidden. The top of a clip's sequence is at `+0x28`. (The clips are from code and tested on both builds.)

**The Ubisoft+ build:** the functions named in 10e to 10g were compared with it. They are at the same addresses, except for places inside the protected part of the file (from `0x57CE000` on), such as `0x82F1418` and `0x84BCFA0`. Those differ and must not be used as addresses.

## 11. Rendering

- Direct3D 11 with deferred contexts, so hooks must cover those too.
- **The shaders keep their names** (RDEF part), so they can be found by the names of their buffers and values:

| Light | Buffer and value |
|---|---|
| Sun on solid things | `CTileLightingParameterProvider`, `SunColor` |
| Sun on see-through things | `CTileLightingBlendedParameterProvider`, `SunColor` |
| Sun on clouds | `CSunShadowProvider`, `SunColor` |
| Reflections | `CEnvMapReLightingParameterProvider`, `LightColor` |
| The sun itself | `CCelestialBodyShaderParameterProvider`, `SunRadiance` (byte 132) |
| The moon itself | `CCelestialBodyShaderParameterProvider`, `MoonSunShineRadiance` (byte 160) and `MoonEarthShineRadiance` (byte 176) |
| Sky | `CBrunetonSkyParameterProvider`, `TintAndMultiply` |
| Lamps and fires | structured buffer `LightsLightingData`, color at byte 16 |
| Light from the sky | written by `cs_13ac4ecbb8d16a87` to `g_SkyParamBuffer` |

- Single shaders, by the trainer's own hash: sky `cs_6cabfa32faf585f7`, fire `ps_800925ea58cc5108`, smoke `ps_a140d94783dc714f`, clouds `ps_226c727032bcf92a`, disc of the sun `ps_2fc3da68453a5db6`, glow of the sun `ps_79de662d2003fe0a`.
- `ps_5d5c8b31ceb83665` also changes the pixel when the sun is picked, but it only makes a half-size copy of the picture.
- **Solid things do not write red, green and blue** (read from the shaders of picks 1 to 4). Their first target is 8 bits per channel:
  - x is the brightness: 0.25 red + 0.5 green + 0.25 blue, all from the **square root** of the color.
  - y is a color difference plus 0.498. It alternates like a chessboard: 0.5 red - 0.5 blue on one pixel, -0.25 red + 0.5 green - 0.25 blue on the next.
  - z and w hold values of the material and flags.
  - Changing x, y and z like a color gives wrong colors. The trainer looks for `dp3 r, l(0.25, 0.5, 0.25, 0), color` and changes the color right before it. All 48 shaders of solid things that were saved have it.
- **Leaves and grass**, by the names in the shaders (recoloring them is confirmed in the game):
  - Leaves nearby: material `Biome_Leaf`, such as `ps_5062f510ecf17eff` (picked). It also has shaders that only write depth, without a color.
  - Trees further away are pictures: `ps_760c60bf01178aef` with `CImpostorDataProvider`, and the farthest `ps_8e384fa9d1765969` with the texture `AlbedoAtlas`.
  - Grass: material `Grass`, small plants `Biome_Clutter`, and probably grass far away `ps_b2db12071fc25d80` with the texture `BaseColorAtlas`.
  - Trunks are `Biome_Trunk`, and the far landscape is `Backdrop`. The trainer leaves both alone.
- **The moon in the sky** is one draw, `ps_25bb06d67271a538` (found with the picker). It calculates a real moon, 384400 km away and lit by the sun, so the phase is right by itself:
  - `MoonSunShineRadiance` lights the side that faces the sun. It was 0.23, 0.26, 0.32 in one pick. `MoonEarthShineRadiance` lights the dark side and was about 0.00002, so that side looks black.
  - Texture 1 is the color of the ground, texture 2 its bumps. The air in front of the moon is added afterwards, in the same shader.
  - The trainer changes the two radiances as the shader reads them. That keeps craters, phase and the air as they are. The values are small enough to show a color, so they need no scaling like the sun's. Confirmed in the game.
- **The sun in the sky** is drawn in two parts, and the light on the world is separate from both (seen):
  - **Disc:** the shader multiplies `SunRadiance` with how much light the air and fog let through and with the exposure. The result in one pick was about 4800, 3600, 2800, where the sky behind it was between 2 and 11. Any color that bright turns white, so the trainer recolors the output and multiplies it with 1/300. The same buffer holds `HDRMul` (128), `SunDirection` (144) and `MoonDirectionWS` (192).
  - **Glow:** a texture called `FlareDiffuseSampler` times a color from the vertex shader, added in a half-size picture with 16 draws a frame. Nothing in the shader says which light it belongs to, so flares of other lights probably use it too (a guess).
- **Exposure** is the first value in the structured buffer `ExposureBuffer`. The disc and the glow multiply with it and then limit the result to 8192.
- **Camera:** buffer `CViewportShaderParameterProvider`: inverse projection at byte 0, inverse view at 64, view-projection at 256, camera position at 688. `clip = dot(row, position)`.
- **Depth** is `0.1 / z - 0.00001`, and 0 for the sky. The view ends at 10 km, and the small part comes from that. Read it from the inverse projection: `[3].w / [3].z`. Leaving it out puts a point at 120 m about 1.4 m too far away and one at 176 m about 3 m. That was why far people had no chams, and it is confirmed fixed in the game.
- **G-buffer:** target 0 = square root of the color as Y with Co and Cg in a checkerboard, smoothness in z. Target 1 (R10G10B10A2) = world normal * 2.0079 - 1.
- **Characters** have a `BlendMatrices` buffer in the vertex shader. Material names start with `Character`, `Weapon` or `Vehicle`.
- The scene's depth texture is `R32G8X24_TYPELESS` (format 19), in one log with 2560x1440.
- The arms and weapon are drawn with their own field of view. To match the picture, multiply how far a point of the weapon is right and up from the middle of the view by `tan(world / 2) / tan(hands / 2)`.

### How one frame is drawn

From code and from a recorded frame of the real game (2560x1440, about 860 draws and dispatches). Function addresses are for the normal build.

| Step | What happens | Where |
|---|---|---|
| Collect | every kind of object puts what it wants drawn into lists: grass, trees, tree pictures, scene objects, terrain, water | `0x47FE80` (`CallObjectRenderers`) |
| Shadows | cascades of the sun, long-range shadows, lamps | `0x55A070`, `0x507540` (`ShadowMapRenderer`) |
| Depth | 171 draws that only write depth | `0x498D50` |
| G-buffer | about 460 draws: characters, buildings, vehicles, trees, terrain, decals at the end | `0x499270` |
| Hands | arms and weapon have their own lists ("NearZ") | `0x49A470` |
| Helpers | small depth picture, motion, ambient occlusion | `0x5122D0`, `0x4C5A40` |
| Reflections | rays through the finished depth picture (SSLR), then smoothing over time | `0x59DDC0`, `0x570E10` |
| Shadow mask | half size, then enlarged | `0x52EF20`, `0x4CB2A0` |
| Light | in tiles, by compute shaders `cs_cade48f4`, `cs_87a20188` | in `0x4D0620` |
| Fog, sky, see-through things | fog, sky, clouds, water, glass | `0x47C460`, `0x4CD9D0`, `0x4CDF00` |
| Particles | into a half-size picture, then enlarged by `ps_731fc88d` | `0x591210`, `0x56CBA0` |
| Screen effects | distortion, exposure, bloom, tone mapping (`ps_06f193a9`) | `0x4D0260` |
| Smooth edges | SMAA, smoothing over time, sharpening | `0x4CFBF0` |
| HUD | copied to the screen by `ps_2d15084cd6f1a38c`, then the HUD on top | `0x47F120`, `0x49ACB0` |

- One frame is `0x4CC9C0`, one view `0x4D3C70`, the 3D scene in it `0x4D0620`.
- **The moment before the HUD** is right after the first draw to the back buffer (`ps_2d15084cd6f1a38c`). The trainer draws ESP, chams and tracers there, so the HUD is on top of them (seen).
- **Drawing for captures:** programs such as OBS and Discord patch the start of `Present` and copy the picture there. Whatever is drawn by a hook that was set earlier comes too late for them. The game finds `Present` through the swap chain's method table (slot 8, `Present1` is 22), so a function put into that table runs before the capture. Seen in the running game.

**The lists.** `0x4B1E20` creates all of them with `0x440DC0(lists, id, name, order, ...)`. `0x445FA0(lists, id)` returns one: `lists[id & 0xFF][id >> 8]`.

| Id | List | Id | List |
|---|---|---|---|
| 0x0 | Opaque | 0x10, 0x11 | BlendedParticles, BlendedAfterParticles |
| 0x1 | Grass | 0x12 | Decal |
| 0x3 | BlendedAfterWater (0x103 before water, 0x403 hands) | 0x13 to 0x15 | Water, WaterOcclusion, WaterDisplacement |
| 0x4 | Depth | 0x16 | Clouds |
| 0x6 | Sky | 0x19 | Unlit |
| 0x7 | VisibilityTest | 0x1A, 0x1B | UIDepth |
| 0x8 | Distortion | 0x1C, 0x1D | UI3D (before and after smoothing) |
| 0x9 to 0xB | Terrain, TerrainShade, TerrainDecal | **0x1E** | **UI2D, the HUD** |
| 0xD | Shadow (0x10D with holes) | 0x200, 0x300 | OpaqueMotion (things that move) |
| 0xE | ShowThroughWalls | 0x600, 0x700 | OpaqueMotionNearZ (arms and weapon) |
| 0xF | Intuition | 0xA00, 0xB00 | OpaqueMotionVisTest |

- **An entry** in a list has its sort key at `+0x00`, the material at `+0x10`, a second key at `+0x38`, a group at `+0x2C` and the distance at `+0x30`. `0x388460` adds one.
- **Order** (`0x399820`): 0 by shader and material, so the graphics card has to switch less. 1 near to far, 2 by distance in steps and then by shader, 3 near to far, 4 and 8 far to near (glass and smoke), 5 by whole meters and then by shader, 9 as added. Shadows use 2.
- **Drawing a list** is `0x443480`, `0x442080` and `0x38A700`. The last one only changes shaders, textures and buffers that differ from the entry before.
- **Counters:** `[0x4EB9148] + 0x88` to `+0x9C` are six counters that `0x38A700` adds to for each list. Two are the entries and how often the shader changed; the others were not matched to a name yet.
- `0x3C2640` sets a color target, `0x3C1EC0` the depth target.

### Threads

- The engine has its own task system: one worker per core, named `Core_n - Thread n` (`0x1F9160`, all created in `0x201740`). `0x202100` sets it up with one worker per processor, and never fewer than 4.
- Its kinds of work: EngineThread, EngineThreadHighPrio, RenderThread, AITask, ComponentUpdates, RenderJobs, LPRenderJobs, EngineJobs, HPEngineJobs, StreamingJobs, PhysicJobs.
- `...FrameJobPool` (shadows, helpers, post effects) are not threads. They are supplies of small lists, used again each frame.
- Which part of a frame runs as `RenderJobs` was not found. That matters for drawing chams: the trainer has to expect several deferred contexts at once.

### The engine's own graphics options

`[0x4EB73E8]` is the live `CRenderConfig`. The smaller ones are inside it, and `render-options.csv` lists them all with their offset from there:

| Part | Offset | Part | Offset |
|---|---|---|---|
| Environment | 0x420 | Terrain | 0x940 |
| AntiPortal | 0x4C0 | Geometry | 0x9E0 |
| Portals | 0x5D0 | Ambient | 0xAF0 |
| Post effects | 0x670 | DeferredAmbient | 0xB88 |
| Texture | 0x700 | Shadow | 0xC08 |
| VolumetricFog | 0x788 | Resolution | 0xDB0 |
| Water | 0x808 | VSync | 0xE80 |
| Vegetation | 0x8C0 | | |

**The shipped game still reads many of the developers' switches in every frame.** They are 4-byte numbers, 0 is normal, and anything else switches the thing off. Found in `0x47FE80`, `0x47F120` and `0x4D0620`:

| Offset | Switch | Offset | Switch |
|---|---|---|---|
| 0x15C | DisableTerrain | 0x178 | DisableDecals |
| 0x160 | DisableTerrainGrass | **0x17C** | **DisableFireUiPrimitives (the HUD)** |
| 0x164 | DisableLightEffects | 0x180 | DisablePhoenixUiPrimitives |
| 0x168 | DisableParticles | 0x184 | DisableClusters (bushes and clutter) |
| 0x16C | DisableObjects | 0x188 | DisableTrees |
| 0x170 | DisableSplinePrimitives | 0x460 | DisableSky |
| 0x174 | DisablePrimitives | 0x464 | DisableRain |

- Values instead of switches: `PostFXLevel` 0x6B0 (0 off), `ArtisticPost` 0x6B4, `GameDepthOfField` 0x6B8, `CinematicDepthOfField` 0x6BC, `ParticleBuffer` 0x6C0, `SSLRMode` 0x47C (0 to 3), `SSAO` 0xB4C, `LodScale` 0xA68, `SunShadowRange0` to `2` 0xC54 to 0xC5C, `LastGrassShadowCascade` 0xC90, `PCSSQuality` 0xC98, `ResolutionScale` 0x130, `ClusterInstancing` 0x1E8.
- `ArtisticPost` and the two for depth of field are described as "Disable ...", but which number means off was not checked.
- None of this was tried in the real game. The names and offsets come from the code that registers them, and `LodScale`, `KillLodScale` and `MinZoomFactor` agree with what was found before in another way.
- `CSceneViewportRenderConfig` has the same kind of switches for one view (sun, fog, sky, clouds, water, particles, bloom, motion blur and more).
- `CRenderWorldSettings` has all values for burning things, such as `FireGlowBrightnessEV` at `+0xD0` and `BurnSpeedScale` at `+0xD4`.

### Shadows, reflections and particles

- **Sun:** up to three cascades, one after the other, with the ranges `SunShadowRange0` to `2`. At night there are only two (`SunShadowNightRange`). `0x10F13E0` reads the ranges.
- **Far away:** an "adaptive shadow map" (ASM). It keeps finished pieces in an atlas and only draws what is new (`0x52AF50`, `0x52CB20`, texts such as `CopyCacheToAtlas`). The next time of day is prepared and faded in (`ASMTimeOfDayLerpFactor`).
- **Lamps:** the options start with `LLSM`. Things that don't move are kept, things that move are drawn again (`LLSMFrameDynamicUpdates` per frame).
- **What is left out of shadows:** `MinProjectedRatio` 0xC88 skips small things.
- **Reflections** on wet or shiny things are rays on the screen, so something outside the picture can't be reflected. Water also has real mirror pictures (`WaterReflectionQuality` 0x850, size at 0x85C and 0x860).
- **Particles** are drawn at half size when `ParticleBuffer` is set. That is why the edges of smoke look soft.

### Drawing the game's models again

This is how the chams, the wireframe and the outline get the exact shape of a model (all seen, with good performance):

1. **Find the draws.** After each draw, look at the shaders that are set. A vertex shader with `BlendMatrices`, or a pixel shader whose material name starts with `Character`, `Vehicle` or `Weapon`, belongs to a model. The same models are also drawn in other passes, such as shadows, so only take draws where target 1 is `R10G10B10A2` and as large as the main picture.
2. **Repeat the draw** with the same arguments, into targets of your own with their own depth. All buffers, bones and textures are still set, so the pose is always right. Own depth also keeps the parts behind walls. The first frame with characters had 17 such draws.
3. **Skip draws with unordered access views** in the targets, because setting other targets would lose them.
4. **Remember the kind in the stencil:** 0 for characters, 1 for weapons, 2 for vehicles. The game's own stencil is not touched.
5. **Put the game's state back** afterwards: targets, depth state and rasterizer state.

- **Weapons come in two kinds:** with bones and without. Both have been seen in first person, with viewport depths from 0 to 1, so the game does not squeeze the weapon into a part of the depth range.
- **Whose pixel it is** is not in the draw. The trainer gives each pixel to the person whose bones are nearest. For the arms and weapon it uses the material and the distance to the camera (1.2 m and 1.5 m).
- **Behind walls** the game does not draw people at all. See "What the game leaves out" below.
- **Far people** use the same shaders as near ones (material `Character_Clothing` and so on, with `BlendMatrices`), seen in picks at about 176 m.

**Wireframe.** The same draw a third time, with a copy of the game's rasterizer state set to `D3D11_FILL_WIREFRAME`. This shows the real triangles, and needs no change to the shaders.

- It only writes bit 128 of the stencil. A part that is drawn in front of it later overwrites that, so hidden lines disappear by themselves.
- Lines and surface have the same depth and flicker against each other. The surface needs a depth bias **below** 0 (-64, slope -1) to go back, because near is 1 and far is 0 in this game.
- One rasterizer state is made for each one that the game uses, so its culling is kept.

**Outline.** This needs nothing more from the game. All pixels of the models go into a mask, and two passes find the nearest one, first in the row and then in the column. That gives the true distance in pixels.

**Moving patterns (the Dark matter mode).** The repeated draw gives depth and normal, but no texture coordinates. So the pattern is a 3D noise that is read at the place of each pixel, which comes from the depth:

- What the place is measured from decides if the pattern sticks to the model: the person's position for people, the world for vehicles, and the held gun for the own arms and weapon.
- **The gun's place** is the matrix of its `CGraphicComponent` (`+0x2A0`; rows are right, ahead, up and place). When bit 1 of `+0x111` is set, the place is the entity's plus the shift at `+0x2E0`. `0x1AC35D0` gives the held weapon. Texture coordinates are not needed.
- **The hands have their own field of view.** Before a pixel is turned into a place on the gun, divide how far it is right and up by `tan(world / 2) / tan(hands / 2)`.
- **The picture is older than the game's numbers.** The trainer keeps the last 8 cameras with the gun's place, and the shader takes the one whose camera matches the picture.
- **Which gun belongs to which camera** is measured, because the gun may be placed before or after the camera of a frame. The pair in which the gun moves less while the player looks around is the right one. The log line `Grip: the gun belongs to the camera of ...` tells the answer. In a log of the real game it was the camera of the same frame.
- Limits: parts that move on the gun, such as the magazine, and hands that let go of it can still slide against the pattern.
- It is painted on the finished picture, so the light of the world does not change it. The look and that it stays on the gun are confirmed in the real game.

### What our drawing costs

Measured on the player's PC (seen, 2026-12-30), with chams, ESP and an outline on: frames of 8 to 13 ms with 800 to 3,400 draws, limited by the graphics card. Our work at the draws takes 0.2 to 0.6 ms of the processor on all threads together, the work once per frame 0.2 to 0.6 ms, and the visuals 0.5 to 1.3 ms of the graphics card. 30 to 225 parts of models are drawn again per frame, which is not in these numbers.

- **Noting instead of asking:** which shaders a context has can be noted in hooks on `VSSetShader` (11), `PSSetShader` (9) and `OMSetRenderTargets` (33, 34). `ExecuteCommandList` (58), `ClearState` (110) and `FinishCommandList` (114) change them too. A check of every 256th draw found no difference in the running game.

### What the game leaves out

All of this was read from the code. That people behind walls and far away get chams with these changes is confirmed in the game.

1. **Settings.** The pointer at `0x4EB73E8` leads to the settings for drawing. `+0x18C` is `DisableAntiPortals` (volumes that hide what is behind them, also whole sectors) and `+0x194` is `DisableOcclusionMeshes`. While people are to be shown behind walls the trainer sets only the first to 1, because the volumes hide whole sectors, whose things never come to the test below. The second can stay at 0: the things of the people are added back one by one (step 2), and the rest stays left out (seen, 4 to 470 things added per frame). With its "Faster drawing" off it sets both. The screen can have its own settings at `[[0x5060728]+0x48]+0x80`. In the logs so far it was the same object.
2. **The test for all objects** (`0x31EDB90`). It gets items of `0x98` bytes, one for each part of the scene in each view:

| Offset in the item | What it is |
|---|---|
| `+0x00`, `+0x08` | planes of the view and their number |
| `+0x0C`, `+0x18` | camera, and a scale for distances |
| `+0x20`, `+0x28` | two lists of things: with a ball, and with a box only |
| `+0x30`, `+0x34` | how many things, 256 at most |
| `+0x3C` | number of hiding volumes |
| `+0x64`, `+0x68` | whether things behind others are left out, and the buffer for it |
| `+0x70` | three floats: smallest size on the screen, by the kind of thing (bits 21 and 22 of its flags) |
| `+0x88`, `+0x90` | output: how many are to be drawn, and their numbers |

   A thing is `0x40` bytes: ball at `+0`, box at `+0x10`, farthest distance at which it is drawn at `+0x28`, number and flags at `+0x2C`.
   The trainer lets the game's test run a second time for things at people only, without hiding, smallest size and farthest distance, and adds what is new to the output. What is outside of the view stays out.
3. **Sectors.** `0x51ED50` collects them, `0x534610` goes through them and `0x512030` fills the items. After the test, a function for each kind of node adds the parts. A model made of parts is kind 14 (`0x6AA11F0`).
4. **Models that were off the screen** are not sent to the renderer any more after 60 frames (`+0x2F0` of the graphic counts down). `0xC57C70` starts it again, and the trainer calls it for people. If this is really needed was not tested alone, because the wrong depth above looked the same.

### Showing another player model

Confirmed in the game.

- **Hiding the game's body:** the graphic has a list of its models at `+0xC0`, count at `+0xCC`. Each one has the renderer's object at `+0xC8` and flags at `+0xD0` (1 = shown, 8 = left out). `0x4DAFE0(renderer's object, bool)` shows or hides it. The body of the player has 11 models. The flags stay as they are, so they tell what the game wants to show, for example no arms behind some scopes.
- **Drawing the model:** after a draw of the game into the buffers for the lighting (the second target is `R10G10B10A2`), with the game's targets and depth still set. Then the game lights it. The shadow comes from drawing it into the depth-only passes too.
- **More rows of `CViewportShaderParameterProvider`:** 20 to 23 view-projection without the camera's place, 24 to 27 the one of the frame before, 40 the size, 43 the camera, 44 the camera of the frame before, 51 offsets for the motion. The depth is reversed and has no end: 1 at the near plane, and near plane / distance behind it.
- **The gun has a viewport buffer of its own.** Its field of view starts as the one of the hands, and then changes by itself, for example while aiming, when the value in the render camera stays. So arms that hold the gun have to be drawn with the buffer that is set while the gun is drawn, or they slide over it. The trainer knows the gun as the weapon that is nearest to the camera.
- **The gun's place** is `WorldMatrix` in `CSceneTransformParameterProvider`: turn and place in the world, without any stretching.

### Replacing the sky

Confirmed in the game.

- **The sky is one compute shader**, `cs_6cabfa32faf585f7`. It writes `HDRColorTarget` where `DepthBuffer` is 0. Directly after it, the trainer runs the same dispatch again with a shader of its own, so all buffers are still set.
- **Other outputs:** `SSLROutputTexture` is a copy in half size for the reflections, and has to be written too. The alpha holds the brightness.
- **The direction of a pixel** comes from the inverse view-projection in `CBrunetonAtmosphereComputeParameterProvider`, minus the camera's position.
- **How bright:** the color is multiplied with a value of the viewport buffer (`CViewportShaderParameterProvider`, constant 56, y). How bright the sky would be at this time comes from the game's table for the air (`g_CompressedSSampler`), so a picture can get darker at night.
- **Sun, moon and clouds are drawn later**, each on its own. They are known by names in the pixel shader: `FlareDiffuseSampler` or `CCelestialBodyShaderParameterProvider` for sun, glow and moon, and `CloudTexture`, `CloudTexture_Layer1` or `CloudHighMipTexture_Layer1` for clouds. That stars use a texture starting with `Star` is a guess.
- The light on the world is not changed by any of this.

### The glow of burning things (FireGlowEV)

- **The setting:** `CRenderWorldSettings` (table `0x41AE890`, class getter `0x669090`, registered in `0x6A7D80`) holds what fire looks like and how it spreads: `clrColorBurning` `+0xB0`, `BorderMaxGlow` `+0xCC`, `FireGlowBrightnessEV` `+0xD0`, `BurnSpeedScale` `+0xD4`, then the masks and widths up to `DissolveBlendDistance` `+0x100`.
- **The way to the shaders:** method 6 (`0x694FE0`) copies them once, when a world is loaded, into the object that the renderer reads (color `+0x118`, `BorderMaxGlow` `+0x134`, glow `+0x138`). In every frame `0x5A4020` takes them from there into the shaders' `CGlobalShaderParameterProvider`: `BurnColor` `+0x00`, `FireGlowEV` `+0xD0`. EV means exposure: each 1 more is twice as bright.
- **That object is kept twice.** `0x3E7370()` gives the copy that the game may write (number at `0x4EBADC4`), `0x3EAD70()` the one that is being drawn (number at `0x4CBC640`). When both are the same one, the first function makes a new copy, so nothing is changed while it is drawn. Many systems hand their values over this way, so this is the place for changing what the renderer gets.
- **The trainer** calls `0x3E7370()` in the player's update and writes only the glow and the color. The game's own values come back when the switch is off. That the values arrive was seen in the log of the real game.
- **What you see of it is small.** It is about the line at which grass, trees and houses burn away. Flames are particles with their own shaders. Seen in the game: the glow was 12, the color 0.008 each, and +10 with white was hardly noticed.
- **In the shaders:** grass (`ps_54e539dedb97512e`) paints that line with `BurnColor` and stores how much it glows, in 16 steps. The tile lighting (`cs_cade48f4`, `cs_87a20188`) adds color x (2^(`FireGlowEV` x glow + exposure) - (1 - glow) x 2^exposure) x 0.000183, limited to 8192. So the brightest part is at the limit early, and more steps only lift the weak parts.
- **The width** is `CenterBurnlineWidth` (`+0x15C` in the renderer's copy) plus `TransitionToBurnlineWidth` (`+0x160`). The trainer can multiply both (seen).
- Other values in the same shader buffer: `NormalizedTimeOfDay` `+0xCC`, `WetnessFactor` `+0x104`, `DirtFactor` `+0x108`, `IronSightFactor` `+0x10C`, wind from `+0x80`.

### How simpler models are chosen (LOD)

- Every model has a list of distances: `loddistances` with one `distance` each, in `CGeometryResourceLODMeta` (table `0x41A58B0`, registered in `0x5FC8E0`). Beyond each distance the next simpler model is taken, and beyond the last one nothing.
- `CRenderGeometryConfig` (table `0x414DAB8`, registered in `0x377DF0`) scales these distances: `LodScale` `+0x88`, `KillLodScale` `+0x8C` (where things vanish), `MinZoomFactor` `+0xD4` (looking through a scope counts as closer), and the same for plants from `+0x78` on. These belong to the graphics settings.
- **The settings in use** are one `CRenderConfig` (table `0x414DE40`), and the pointer to it is at `0x4EB73E8`. The settings of models are inside of it from `+0x9E0` on, so `LodScale` is at `+0xA68`, `KillLodScale` at `+0xA6C` and `MinZoomFactor` at `+0xAB4`. The field of view of the settings is at `+0x12C`. The game loads `engine\settings\DefaultRenderConfig.xml` for it and knows a second file, `OverrideRenderConfig.xml`.
- **They can be changed while playing.** The game does it itself: the script function `SetExtremeZoomCamera` (`0x19E7CF0`) keeps the old `LodScale`, writes 0.1 and calls `0x3733E0(settings)`. A trainer could use the same place to show better models further away. Not tried.
- **The scales for a model** come from `0x47DC50(out, settings, ?, model, view)`: model `+0x118` x `+0x11C` x `LodScale` x zoom at `out + 0x24`, and model `+0x120` x `+0x124` x `KillLodScale` x zoom at `out + 0x28`. The zoom comes from the view (`0x483180`) and is at least `MinZoomFactor`. The comparison with the distances comes after that, in its callers `0x49FBD0` and `0x4B1090`; the exact line was not looked up.
- Bones have one too: `BoneLODDistance` (`+0x2A` of each bone), beyond which a bone is no longer moved by itself (the last part is a guess from the name).
- Not found yet: the function that compares the distance, and where the settings in use are kept.

### Turning off depth of field

Confirmed in the game.

- **What the world looks like** is kept by one object, `[[0x4CCBFF8] + 0x10]`. It mixes layers in every frame: list at `+0xB60`, count at `+0xB6C`, 0x110 bytes each. Weapons and aiming add layers of their own, with a weight at `+0xFC` of the layer.
- **The settings of a layer** are at its `+0x40`, a `CEnvironmentDepthOfField` (table `0x4162390`): `+0x08` on, `+0x0C` focus distance, `+0x10` end of the near blur, `+0x14` start of the far blur, `+0x18` circle of confusion, `+0x1C` and `+0x1D` two switches. The settings of scripts and cutscenes are at `+0xD78` of the object itself.
- **The mix:** `0x10BEE90(object, effect)` writes them into a `CScenePostFxDepthOfField`: `+0x10` on, then the four numbers from `+0x18`. It is on when any layer is on. `0x10EBEA0` does this once per frame, and adds the settings of scripts and those at `+0xAE0` (their meaning is a guess: zones or weather).
- **Where the effect is:** `[object + 0x1110]` is a list of pointers, one for each kind of effect. The number at `0x4EBADC4` tells which one to use. It is not a number for depth of field, as was written here before, but the copy that the game writes in this frame. The pointer goes to its second table, so take 8 off.
- **Turning it off:** the trainer clears the "on" byte of all these settings after the camera's update, and sets it again later.
- The render settings also have `GameDepthOfField` ("Disable the InGame Depth of Field", an int at `+0x48` of a quality preset) and `bEnableDoF` (`+0x26` of `CSceneViewportRenderConfig`). Neither was tried.

### Replacing textures

Confirmed in the game.

- Textures have no names at run time. The trainer knows one by a checksum of its first mip that is at most 32 pixels wide and high, which stays the same between starts.
- The game may fill a texture only after making it, so the checksum has to be tried again some frames later.
- The replacement is put in when the game sets its textures (`PSSetShaderResources`, method 8 of the context). New ones are noticed in `CreateShaderResourceView` (method 7 of the device).
- The alpha of a texture can hold something else than transparency, so the original's alpha is kept when the new picture has none.
- Not possible this way: the ground (texture arrays), water, sky and textures of one plain color.

### A camo from Black Ops 3 (the Cherry Fizz mode)

How the camo was found in the files of Call of Duty: Black Ops 3, so that others can be added the same way. Everything was read from the installed files, never from the running game. The trainer reads the images from there too, so none of them are in this project.

- **Where a camo is.** `zone\core_frontend_patch.ff` lists the camos with their menu icons. The materials are in `core_common.ff`, but the later ones only after its update `core_common.fd` is applied. Cherry Fizz is `mc/mtl_t7_camo_summertime_cherry_fizz`.
- **`.ff`**: a header of `0x248` bytes, then blocks with 4 numbers each (packed size, real size, block size, place) and zlib data.
- **`.fd`**: two such headers (new and old), `0x28` bytes, then zlib data from `0x4B8`. Unpacked it is VCDIFF (RFC 3284 with a checksum of 4 bytes after each window), and it applies to the **unpacked** `.ff`.
- **Pointers** in these files are `-1` when the data follows, or `0x5000000000000001` plus a place in memory for something that was already loaded.
- **A material** has a list of images, 32 bytes each: pointer, hash of the slot, 1, 1, 0, 0, flags. The three glowing layers have the slots `14AC89C0`, `15AC89C0` and `16AC89C0` (bytes in the file), and **the last of them is the lowest layer**.
- **The numbers** (tint, scale, scroll, turn, depth per layer, brightness 140) are in a block of `0x220` bytes in the material. The shaders keep their reflection names, so the list of names (`emissiveTint1`, `scaleUVs`, `scrollUVs`, ...) comes from a shader with a block of that size.
- **An image** has up to 4 sizes with 40 bytes each: size and flags, width, height, a number of 8 bytes. That number is the key in the `.xpak` files.
- **`.xpak`**: number of entries at `+0x30`, their place at `+0x38`, start of the data at `+0x20`. An entry is key, place and size. The data comes in groups: 128 bytes of head (how many pieces, a place, 30 pieces with 24 bits size and 8 bits kind), then the pieces. Kind 0 is plain, 3 is LZ4, `0xCF` only fills up. The images of Cherry Fizz are in `base_patch_tu23.xpak`, as BC3 and BC7.
- **On the gun** there are no texture coordinates, so the images are laid onto it from the side, from above and from ahead, with 1 image size = 0.35 m. The lowest layer has a seam, so it is mirrored there.
- The result was compared with the camo's own menu icon and matches it closely. It is confirmed in the real game.

### The Pack-a-Punch camos from Black Ops 3

Nineteen more camos, added the same way. All 20 were found on a real PC, and the person who uses the trainer confirmed them in the running game. `src/cheats/camo.cpp` holds the numbers of each.

- **Materials** (in `core_common` after its update, `mc/` in front): `mtl_t7_camo_zod_pap`, `mtl_wpn_t7_camo_zm_dlc2_pap01` to `06`, `mtl_wpn_t7_camo_dlc3_pap_base` and `01` to `04`, `mtl_t7_camo_pap_dlc4_01` to `05`, `mtl_wpn_t7_camo_pap_island`, `mtl_t7_camo_zmbhd_bo1_pap`.
- **The block of numbers** starts 32 bytes after the first 8 bytes of `FF` that follow the material's name. 544 bytes is the shader of Cherry Fizz. 560 is the same with 16 more bytes at `0xB0`, so everything after that is moved. (In Cherry Fizz it is at the name `+430`.)
- **The hash of an image slot** is made from its name in lower case: start with 0, then for each letter `h = h * 33 ^ letter`, 32 bits. `emissiveMap1` gives the bytes `16AC89C0`. This tells which image is the color, which one glows and in which layer.
- **How a layer is placed**, from the game's shader: start at the texture coordinate minus 0.5, plus the slant of the view times the depth, plus the offset, all times the scale. Turn it by `rotate.x * (1 + rotate.y * time)` degrees. Add scroll * scale * time. Divide by the zoom, which moves between its two values with `0.5 - 0.5 * sin(zoomRate * time)`. Add 0.5. With `uvMotionToggle` at 1 the coordinate is used as it is.
- **Color of a layer**: image * tint * alpha * `hdrScale`, laid over the one below by its alpha. The game looks the flickering up in an image. The trainer uses smooth noise instead, so it does not flicker in the same rhythm.
- **An image's description** in memory: the DXGI format is 24 bytes before the name, and the keys of its sizes, small to large, are at -256, -216, -176 and -136, with width and height (16 bits each) 4 bytes before each key. Only the lowest 60 bits of a key are the same in the `.xpak`.
- **Which packs**: most images are in `base*.xpak`. Those of `mtl_t7_camo_zod_pap` are not, but they were found once `*initial.xpak` (`initial`, `mp_initial`, `zm_initial`) was searched too. Those hold what the game loads at its start.
- **Guesses:** `mtl_wpn_t7_camo_pap_island` uses another shader. Its colors and movement are its own, the rest was chosen by eye. `mtl_t7_camo_zmbhd_bo1_pap` has no moving layers.

**Their names.** `gamedata/weapons/common/weaponoptions.csv` in `core_patch.ff` ties a text key to each camo and its menu icon, and `en_core_patch.ff` holds the texts. A text that is used twice is stored once, so its key may only have a pointer to it.

| Material | Key | Name |
|---|---|---|
| `zod_pap` | `MPUI_CAMO_ZOD_PAP` | Ritual |
| `zm_dlc2_pap01` to `05` | `MPUI_CAMO_DLC5_REWARD_1` to `_5` | Topaz, Garnet, Sapphire, Emerald, Amethyst |
| `dlc3_pap_base` | `MPUI_CAMO_ZMHD_EVENT_01` | Dragon Fire |
| `dlc3_pap_02` | `MPUI_CAMO_PROMO_02` | Atomic Fire |
| `dlc3_pap_04` | `MPUI_CAMO_PROMO_03` | Arcane Fire |
| `pap_dlc4_02` | `MPUI_CAMO_ZMHD_EVENT_02` | Cosmic |
| `pap_dlc4_04` | `MPUI_CAMO_ZMHD_LE_01` | Into the Void |
| `pap_island` | `MPUI_CAMO_ZMHD_PAP_01` | Overgrowth |

No name was found for `zm_dlc2_pap06`, `dlc3_pap_01`, `dlc3_pap_03`, `pap_dlc4_01`, `03`, `05` and `zmbhd_bo1_pap`. The trainer calls them by color and map.

### More camos from Black Ops 3: mastery, glowing and hidden ones

34 more, also confirmed in the real game. The numbers of each are in `src/cheats/camo.cpp`.

- **Files.** Most materials are in `core_common`. Some have to be looked for in `core_frontend_patch.ff`, such as `mtl_t7_camo_loot_contract` (Rage Quit) and `mtl_t7_camo_loot_contract_crystals` (Underworld).
- **One family of shaders.** The size of the block of constants tells what a material has: 176 or 192 bytes nothing that glows, 240 a diamond that glitters, 336 or 352 one glowing layer, 432 two, 544 or 560 three, 464 one that is also bent and partly hidden by masks. A material has several such blocks, one for each pass, and the first small one is the depth pass.
- **Which image is which.** A material's list of images uses a hash for each use:

| Hash | Use |
| --- | --- |
| `4110aba0` | color |
| `0f0dd359` | how the surface is bent, in red and green |
| `986c0a6d` | gloss |
| `043844ec` | color of the reflection |
| `16ac89c0`, `15ac89c0`, `14ac89c0` | glowing layers from the bottom to the top |
| `47436134` | the glowing layer, where there is only one |

- **Image list.** The name of an image follows its sizes: up to four entries, 40 bytes apart, with width, height and the 64 bit key in the packs. The last one is 140 bytes before the name and is the largest. The format (a DXGI number) is 24 bytes before the name. A name that begins with a comma only refers to an image in another file.
- **One key, several images.** Different images can share the key of a size, so a search has to fill in all of them.
- **Names** come from `MPUI_CAMO_*` as above, for example `vip_bubbles` = Empire, `summertime_wpn` = Watermelon, `loot_chameleon_emissive` = Swindler, `loot_artofwar_goldink` = Halcyon. No text was tied for certain to Honeycomb, St. Patrick, Soviet winter, Prestige and Nightmare.
- **Guesses:** the color that Gold reflects, the lowest layer of Gem, the glitter of the hidden green diamond, and Nightmare and Monochrome without their bending and masks. The room that the shiny ones reflect is made up.

## 12. Open questions and guesses

- The box of `CGraphicComponent` (`+0xA8`) looks right in the logs, but whether it is always relative to the body is a guess. The trainer accepts both.
- The glow shader of the sun is a general one for lens flares: a picture (`FlareDiffuseSampler`) times a color times the exposure. One recorded frame used it 33 times. Which of those were lamps or headlights was not recorded, but changing the shader itself would change every flare.
- Whether other values of `LodScale` and `KillLodScale` (section 11) work well while playing.
- Particles such as smoke get their sunlight in vertex shaders, which are not patched.
- Autowall (section 9) and the width of the glow of burning things (section 11) come from code and pass tests outside of the game. The penetration crosshair shows autowall's sum for what is under the crosshair, which makes it easy to compare with real shots.
- Which work of a frame is done by several cores at once, and whether the graphics options of section 11 react while playing.
- `properties.csv` is incomplete, and it was read by a script that pairs each name with the number next to it. **Check an offset before writing to it.** Entries of nested groups can count from the start of the group.

- Whether a melee weapon already has its body while it is in the hand. The trainer's log says so (`not known in the hand`).
- The prediction ends at the first hit. Drawing the bounces would also need the mass, the spin and the surface normal of each hit.
- Which class moves things thrown by others was not seen.
- Whether opened shop items stay open in a save game, and which countdowns on the screen are activities and which have names, was not tried.
- Whether the uncovered map is saved: the part that writes the world into a save (`CWorldSaveable`, table `0x438FEA0`, method 9 `0x1769F00`) uses the time and `CPersistenceMgr`, but not the pointer to `CFogOfWarService` (`0x4FD2838`). So the map is saved through something else, or worked out again on loading. Method 15 of that service is protected code.
- Section 10e: whether the map can say the height of a place that is not loaded. The height under its cursor was 3 m off in the one jump that was logged.
- Section 3a: 102,000 functions are known only by who calls them or not at all, and 73,000 belong to classes without a known name.

## 12a. Start options

The game reads its command line in many places (`start-options.csv`, 106 options). In Ubisoft Connect they go into the game's launch arguments. Most were for the developers, and **none was tried**, so some may do nothing:

- `-gravityMultiplier=` (`0x201A40`): a number for gravity, read once when the game starts.
- `-cpuaffinities` (`0x202100`): binds each worker to its core.
- `-nomip0` (`0x3414D0`): leaves out the sharpest textures, which saves memory.
- `-RenderProfile_GPU`: takes the default settings of another graphics card class.
- `-ingamebenchmark`, `-run_benchmark`, `-run_benchmark_autoexit`: the benchmark.
- `-exec` and `-execline` (`0x1CA4C90`): hand over a file or a line of console commands when a campaign starts. The same function has the texts `cheat_GodMode 2` and `multi_SkipIntroMovie 3`. The earlier ones (`-earlyexec`) go to an empty function, so they do nothing. Whether the later ones reach a working console is open.

## 13. How to continue

1. **For something with a name:** search `functions.csv` (in `functions.zip`) for its texts and classes, then `script-functions.csv`, `services.csv` and `properties.csv`. `enums.csv` tells what the numbers in a state mean.
2. **For a class:** take its method table, and look at who uses the class getter.
3. **For a value in a setting:** open the function that registers it, take the offset, and search the code for that offset.
4. **For a setting of the engine:** search `settings.csv` (1068 entries, many with the developers' description).
5. **For something you can see:** use the trainer's Picker page on it. `draws.txt` in the `pickN` folder lists every draw, and `*` marks those that changed the pixel, with its value before and after (half floats in hex, low byte first). The shaders themselves are in the `shaders` folder next to it.
6. **If a swapped table slot does nothing**, look for direct calls to the function. The game often skips the table, as with the fire rate. Then change the value that the function reads.
7. **Prefer swapping a pointer in a table** to patching code, and check the expected pointer or the first bytes first. `Resolve`, `Is` and `Swap` in `src\game\memory.h` do this.
8. **Read the game's data inside `Guarded`**, so that a wrong guess switches off one feature and does not crash the game. It can't be used inside itself.
9. **After a game update** the time stamp differs and the trainer switches these features off. Class names, script names, property names and bone names stay the best way to find everything again. Offsets inside objects often stay, addresses do not.

The trainer is for the solo campaign. It stays out when Easy Anti-Cheat runs, and nothing here is about getting around that. Rename `winmm.dll` before co-op or Arcade.

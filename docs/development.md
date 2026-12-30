# Developer notes

## Build

Double-click `build.bat`. It builds the trainer and copies it to `bin`, `game-folder` and the game folder.

- **The first time** it offers to download the compiler (236 MB, about 900 MB unpacked) into the `tools` folder. Nothing gets installed in Windows. To get rid of it, delete `tools`.
- **If the game runs**, the script waits until you have closed it.
- **If the game is in another folder**, change the line with `GAME` at the top of `build.bat`.
- **If something is odd after moving files**, run `build.bat clean`.

It does not touch the `winmm.dll` in the game folder, so a trainer that is switched off stays off. After a change to `src/game/proxy.cpp`, copy `game-folder/winmm.dll` there yourself.

Without the script: `cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release`, then `cmake --build build`, with MinGW-w64. Visual Studio is not tested and can't build `winmm.dll`.

## Starting without winmm.dll

`bin\FarCry5Loader.exe` puts the trainer into the game too. Run it before the game, with `FarCry5Trainer.dll` in the same folder, because the trainer can only recolor shaders that it sees being created. If both ways are used, only one trainer starts.

## Layout

`src/dllmain.cpp` starts everything and holds the DirectX 11 and input hooks. The rest is in three folders.

`src/game`: what knows the game and the process it runs in

- `entities`: reads people, animals and vehicles, their bones, health and hostility, and starts the parts that are switched on
- `names.cpp`: the names of weapons, in the game's language
- `archive`: reads single files out of the game's archives
- `objects`: the list of what can be spawned, with names and kinds
- `hidden.cpp`: keeps people behind walls drawn
- `addresses.h`: every address and offset in the game
- `memory`: reads the game's memory safely, finds its functions and swaps its methods
- `vector.h`, `internal.h`: what these files and the cheats share
- `shaders`: shader tracking and saved colors
- `textures`: shows your own pictures in place of the game's textures
- `sky`: paints your own panorama where the game paints its sky
- `picture`: reads picture files
- `model`: reads the files of player models and finds their bones by name
- `rigger`: finds the joints of a model without bones, and ties its surface to them
- `pose`: moves a model's bones like the game's body
- `avatar`: draws the model where the game draws, with its light and shadow. The arms are drawn with the camera of the gun
- `dxbc`: finds the light values in a compiled shader and adds the recoloring
- `fade`: the rainbow fade. A new color field needs `fade::Add` where it is loaded and `fade::Now` where it is drawn
- `capture`: finds the draws behind a clicked point
- `bound`: notes which shaders each context has, so that DirectX is not asked at every draw. It compares now and then, and stops for good when something is different
- `perf`: measures what the trainer costs, for the Speed card and the log
- `log`: the log file, with crashes and what threads did when the game stands still
- `loader.cpp`: loads the DLL into the game
- `proxy.cpp`, `proxy_exports.inc`, `winmm.def`: the `winmm.dll` that the game loads by itself

`src/cheats`: one file for each feature

- `aim`: aim assistance and magic bullets
- `penetration`: whether a bullet gets through what is ahead, for the crosshair. The sum itself is in `aim`
- `aura`: the kill-aura and its circle
- `dummy`: the test dummy, spawned with what the game's scripts use
- `weapons`: god mode, ammo, spread, recoil, heat, throwables and rapid fire
- `damage`: one hit kill, and when the player has hurt somebody
- `kills`: notices who the player has killed
- `killfx`: the lightning and the blood splatter, as rows for the shader of the tracers
- `reticle`: where the game's own crosshair is, and hiding it
- `grip`: where the gun is, for the patterns that stay on it (Dark matter, the camos)
- `camo`: the camos from Black Ops 3: how each is put together, and reading its images from an installed copy of the game. The images belong to its makers, so don't add them to this project
- `view`: field of view, the weapon's place and third person
- `bob.cpp`, `steady.h`: no camera bob and no camera sway
- `hands.cpp`: no weapon sway
- `blur`: turns off the depth of field
- `moves`: bunnyhop, and firing while sprinting
- `projectiles`: hitscan bullets, and arrows and rockets that go to the target
- `flight`: how projectiles fly (speed, drop, paths, bounces), and throws that go to the target
- `classics`: stamina, oxygen, speed, stealth, slow motion, jammed weapons, countdowns, money, perks, crafting, the shop and fishing. Each part ends by itself when something is not as expected
- `vehicle`: the indestructible vehicle, and whether the player sits in one
- `clock`: the time of day
- `burning`: the glow of burning things
- `weather`: storms and clear weather, and hiding the effects on the screen
- `noclip`: flying through everything
- `travel`: teleports, the lists of outposts and objectives, and fast travel
- `spawner`: makes things of that list, and removes them
- `mappick`: travelling to any place that is picked on the game's map
- `map`: uncovers the map
- `gravity`: gravity of the player, of people and of things
- `wingsuit`: the wingsuit without an end
- `spin`: the spinbot
- `hud`: hides the game's HUD
- `hudcolors`: the colors of the HUD and of the game's menus
- `body`: reads the bones of the player's own body for the model, and hides what the game draws
- `tracers`: follows bullets for tracers and hitmarkers, and works out which walls they get through
- `throws`: works out where a throw will land, and follows what is thrown
- `melee`: how a bat, shovel or pipe would fly when it is thrown now
- `visuals`: draws chams, boxes, skeletons, health bars, tracers and the preview
- `labels`: the letters, and where the health bar and the texts around a box go
- `cheats`: the settings of the Aim, Player, Spinbot and View pages
- `internal.h`: what the cheats share with each other

**When things are drawn.** `visuals` draws right after the first draw into the back buffer, which is the moment before the HUD. Only when that does not come does it draw in `Present`, on top of everything. The menu is drawn in `Present`, through the swap chain's method table, so that it comes before the captures of OBS and Discord. `dx11_app hud` draws a stand-in for the HUD, and `dx11_app capture` saves what a capture would see as `capture.ppm`.

**Saving work** ("Faster drawing", `bound::wanted`): the shaders are noted instead of asked for, only people are added back behind walls (`hidden.cpp`), the outline only runs in tiles of 32 pixels near a shape (`TileCS`, `TileVS`), and layers without a model are neither copied nor cleared. New savings should follow the same switch, so that they can be compared.

**Shaders** are compiled on the user's PC, and the compiler of Windows is stricter than others. A helper of a vertex shader must not have an early `return`: the usual compilers only warn (X4000), Windows refuses it (X4580), and then nothing is drawn.

`src/menu`: the window

- `menu`: the pages
- `search`: the search for features. Its list is kept by hand, so add a line for every new card and control
- `account`: the name and picture from Ubisoft Connect
- `crosshair`, `hitmarker`: your own crosshair and hitmarker
- `tracermark`: the look of the hitmarker at the end of a tracer. `visuals` draws it
- `hitsound`: reads and plays the hit sound
- `drawing`: the field to draw them on
- `preview`: the window with the preview, and its drag and drop
- `widgets`: the look of the menu and its controls, in all themes. Take colors from `ui::palette`, so that they fit the theme
- `gamesense`: what only the Gamesense theme has, such as its window, sidebar and icons
- `standard`: the same for the ImGui theme
- `custom`: the colors and sizes the user picks for the ImGui theme, and `imgui-theme.ini`
- `input`: keeps the mouse and keyboard away from the game while the menu is open

## Tests and libraries

- `tests/dx11_app.cpp`: a small stand-in for the game (`cmake --build build --target dx11_app`)
- `tests/fake_entities.cpp`: made-up people, an animal and a vehicle for the stand-in (`FarCry5TrainerTest`)
- `tests/entities_test.cpp`: runs the files that read and change the game against the game's own `FC_m64.dll`
- `tests/sound_test.cpp`: reads and plays sound files
- `tests/picture_test.cpp`: reads HDR and EXR files and prints some of their pixels
- `tests/rigger_test.cpp`: takes the bones of models away, makes new ones and tells how far they are from the old
- `tests/model_test.cpp`: checks the names of bones, and tells what was understood of the models it is given
- `tests/pose_test.cpp`: moves these models like a made-up body (`fake_body.h`) and compares the limbs
- `tests/objects_test.cpp`: reads made-up archives and a made-up list of objects, or prints the game's own when it is given that file
- `tests/configs_test.cpp`: saves, loads and undoes sets of colors
- `tests/search_check.py`: names every card and control that is missing in the list of the search (`python tests/search_check.py`)
- `tests/dxbc_test.cpp`: checks the recoloring on compiled shaders
- `tests/patch_test.cpp`: patches the shaders saved in `bin\shaders` and checks the result
- `third_party`: Dear ImGui 1.92.5, MinHook 1.3.4, and for EXR pictures the C library of OpenEXR 3.3.5 with libdeflate 1.22 (three small config headers in `openexr/core` are written by hand). Outfit is the font of the ImGui theme. ufbx and cgltf read the files of models

# IceWare for Far Cry 5

An internal trainer for the single-player campaign of Far Cry 5. It runs inside the game, opens with one key, and changes how the world looks and how the game plays.

![The Chams page with its preview](docs/chams.png)

> **Solo campaign only.** Do not use it in co-op or Arcade (most of the things wont work, since we are not using the online structs for them anyway).

## Features

| Page | What it does |
|---|---|
| **Lighting**, **Things** | Recolors the sun, moon, sunlight, sky, lamps, clouds, leaves, grass, fire, smoke and the glow of burning things. Any color can also fade through the rainbow |
| **Time** | Stop the game's clock, set it, make it faster or slower, or keep it at real time. Clear weather or a storm |
| **Picker** | Click anything in the game to find what draws it, then give it a color |
| **Textures** | Show your own pictures in place of the game's textures |
| **Skybox** | Your own panorama as the sky |
| **Model** | Your own player model, with or without bones, and its arms in first person |
| **Chams**, **ESP** | Colored models, wireframes, glowing outlines, boxes, skeletons, health, weapon names and distances that you place by drag and drop, set separately for hostiles, friendlies, neutral people, animals and vehicles |
| **Local** | Chams for your own arms, weapon and body, including a moving dark matter camo |
| **Tracers** | Lines that follow each bullet and each throw, through walls too, with a small box on each surface that a bullet went through, a hitmarker that you can design or draw, and where a throw will land |
| **Crosshair** | Your own crosshair: a few shapes or one that you draw yourself, with color, outline and rotation. It can show whether a bullet gets through the walls ahead and how much damage is left |
| **Hits** | A mark that you draw yourself and a sound of your choice when you hurt somebody, and lightning or a blood splatter where you kill |
| **View** | Field of view, weapon position, third person, no depth of field, hiding the game's HUD or giving it and the game's menus other colors, a watermark, the menu's theme, and what IceWare costs per frame |
| **Aim** | Aimbot (snap or silent) for guns, bows, launchers and throws, with autoshoot, autowall and magic bullets, a choice of targets, a kill-aura, and a test dummy to shoot at |
| **Projectiles** | Speed, drop and range of bullets, arrows, rockets and throws, homing, guided and other flight paths, bouncing bullets, slower enemy shots |
| **Player** | God mode, infinite ammo, throwables, stamina and oxygen, no spread, recoil, overheat, camera bob, sway or screen effects, rapid fire, shooting while sprinting, hitscan bullets, super speed, higher jumps, no ragdoll, auto bunnyhop, one hit kill, indestructible vehicle, stealth, jammed enemy weapons |
| **Travel** | NoClip, teleports to your marker, where you look, objectives and outposts, fast travel to any spot on the map, revealing the map |
| **Spawner** | Puts almost 6,000 things of the game in front of you: vehicles, people, animals, weapons, props and more, with a search |
| **Physics** | Gravity for you, for people and for things, and a wingsuit that never has to land |
| **Items** | Infinite money, perk points, components and homeopathics, free crafting, unlocked shop, slow motion, more time for countdowns, a fishing line that holds |
| **Spinbot** | Spins or turns your own character, visible in third person |
| **Configs** | Save your colors under a name, load them again, share them as a file |

<p>
  <img src="docs/aim.png" width="49%" alt="The Aim page">
  <img src="docs/player.png" width="49%" alt="The Player page">
</p>
<p>
  <img src="docs/travel.png" width="49%" alt="The Travel page">
  <img src="docs/physics.png" width="49%" alt="The Physics page">
</p>
<p>
  <img src="docs/spawner.png" width="49%" alt="The Spawner page">
  <img src="docs/tracers.png" width="49%" alt="The Tracers page">
</p>
<p>
  <img src="docs/tracer-hitmarker.png" width="49%" alt="The hitmarker of the tracers">
  <img src="docs/hud.png" width="49%" alt="The colors of the game's HUD">
</p>
<p>
  <img src="docs/projectiles.png" width="49%" alt="The Projectiles page">
  <img src="docs/view.png" width="49%" alt="The View page">
</p>
<p>
  <img src="docs/model.png" width="49%" alt="The Model page with its preview">
  <img src="docs/gamesense.png" width="49%" alt="The Chams page in the Gamesense theme">
</p>
<p>
  <img src="docs/imgui.png" width="49%" alt="The ESP page in the ImGui theme">
  <img src="docs/crosshair.png" width="49%" alt="The Crosshair page">
</p>
<p>
  <img src="docs/kill-effects.png" width="49%" alt="The kill effects">
  <img src="docs/search.png" width="49%" alt="The search">
</p>
<p>
  <img src="docs/light.png" width="49%" alt="The View page in light mode">
  <img src="docs/imgui-custom.png" width="49%" alt="The ImGui theme with other colors">
</p>

The [user guide](docs/guide.md) explains every page, and the [player model guide](docs/player-model.md) shows how to use your own character.

## Requirements

- Windows 10 or 11, 64-bit
- Far Cry 5 from Ubisoft Connect. The visuals and cheats work with one build of the game and switch themselves off on any other. Recoloring does not depend on the build.

## Getting started

1. Open `build.bat` in a text editor and set `GAME` to your game's `bin` folder, the one with `FarCry5.exe`. With Ubisoft+ it is `bin_plus`.
2. Double-click `build.bat`. The first time, it offers to download a compiler into the `tools` folder (236 MB, about 900 MB unpacked). Nothing gets installed in Windows.
3. Copy `game-folder\winmm.dll` into the game's `bin` folder. You only need to do this once, and no file of the game is replaced.
4. Start the game and load your save.

| Key | Action |
|---|---|
| **Insert** | Show or hide the menu. You can set another key on the View page |
| **End** | Switch everything off. The menu's key brings it back |
| **F7** | Third person. You can set another key on the View page |
| **F9** | Hide or show the game's HUD. You can set another key on the View page |

The magnifying glass in the menu finds any feature by its name.

**To play without the trainer**, rename `winmm.dll` in the game's folder to `winmm.dll.off`. Always do this before co-op or Arcade.

## How it works

The game loads `winmm.dll` from its own folder. This one passes every call on to the real Windows file and starts the trainer. The trainer draws its menu with Dear ImGui over DirectX 11, patches the game's shaders to change colors, and replaces pointers in the game's method tables for the cheats. No file of the game is changed.

```
src/
  dllmain.cpp   start, DirectX and input hooks
  game/         reading the game: addresses, memory, people, shaders
  cheats/       one file for each feature
  menu/         pages, look and input
tests/          tests, and a small program that stands in for the game
docs/           user guide, player model guide and developer notes
blender/        exports a model from Blender for the trainer
reverse-engineering/   what is known about the game's code
```

To work on the code, start with the [developer notes](docs/development.md) and the [reverse engineering notes](reverse-engineering/far-cry-5-reverse-engineering.md).

## Credits

[Dear ImGui](https://github.com/ocornut/imgui) by Omar Cornut, [MinHook](https://github.com/TsudaKageyu/minhook) by Tsuda Kageyu, [OpenEXR](https://github.com/AcademySoftwareFoundation/openexr) by the Academy Software Foundation, [libdeflate](https://github.com/ebiggers/libdeflate) by Eric Biggers, [Outfit](https://github.com/Outfitio/Outfit-Fonts) by the Outfit Project Authors, [ufbx](https://github.com/ufbx/ufbx) by Samuli Raivio and [cgltf](https://github.com/jkuhlmann/cgltf) by Johannes Kuhlmann. Their licenses are in `third_party`.

This is a fan project and has no connection to Ubisoft.

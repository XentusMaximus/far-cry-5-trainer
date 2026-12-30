# User guide

Press **Insert** to show or hide the menu. You can set another key on the View page. While it is open, the mouse and keyboard only control the menu. All settings are saved in the `FarCry5Trainer` folder in the game's `bin` folder (`bin_plus` with Ubisoft+).

## Search for a feature

Click the **magnifying glass** at the top right of the menu and type what you look for. Other words for a feature find it too, such as fov, bhop or wallhack. Click a result, or choose one with the arrow keys and Enter: its page opens and it lights up for a moment. When a feature only appears once something else is on, that switch lights up instead. Escape or the cross closes the search.

![The search in the Original theme](search.png)

## Recolor the light

Switch on **Recolor** in a card on the **Lighting** page and set its color, strength and brightness. These work without picking anything:

- **Sun**: the sun you see in the sky and its glow, without changing the light in the world. Flares of other lights, such as headlights, use the same shader and change too.
- **Moon**: the moon you see in the sky. Its shadows and craters stay, and so does the light at night.
- **Sunlight**: the light that the sun puts on the world, on clouds and in fog, and the sun itself while **Sun** is off.
- **Sky**: the color of the sky and of the haze in the distance.
- **Light from the sky**: the soft light in the shade.
- **Lamps and firelight**: the light that lamps and fires put on things around them.

## Recolor things

Clouds, leaves and grass are found on their own. **Leaves** covers trees and bushes, near and far. Far away the game draws a tree as one picture, so its trunk changes too. For fire, smoke and anything else:

1. On the **Picker** page, press **Pick something with the mouse** and click the thing in the game, outside the menu.
2. The menu lists every shader that changed that point. Press **Try** to paint one pink.
3. When only the right thing is pink, add it to the group that fits, or to Other. Their colors are on the **Things** page.

Shaders under "Whole screen" recolor everything, so they are rarely the right ones. One thing can use several shaders. Choices are saved in `FarCry5Trainer.ini`.

**Burning things** on the Things page changes the glow on trees, grass and houses that are on fire. Each step of **Glow** makes it twice as bright, or half as bright. **Width of the glow** makes the glowing line wider. With a high value, what has burned keeps glowing for longer. **Recolor** gives it another color. The flames themselves are the group Fire.

## Set the time of day

The **Time** page has three ways to change the clock in the game:

- **Stopped** keeps the time that you set with hour, minute and second.
- **Other speed** lets the day pass slower or up to 200 times as fast. You can also set a time, and the clock runs on from there.
- **Real time** gives the game the same time as your PC.

## Label what you find

Type a name under any shader in the list, and what you clicked next to the pick's number. Shader names go to `labels.txt` and the pick's name goes to `note.txt` in its folder. The grey text shows what the game's developers called the shader, if they left a name in it.

Each pick is saved in `pick1`, `pick2` and so on, with the draws and lighting values behind that point. The compiled shaders go to `shaders`.

## See people, animals and vehicles

The **Chams** and **ESP** pages have chams (one color for what is in sight and one for what is behind something), boxes, a skeleton, and around the box a health bar, the health as a number, the weapon's name and the distance. The settings are saved in `visuals.ini`.

Choose a group at the top: hostiles, friendlies, neutral, animals or vehicles. Everything in the first card then only counts for that group, so hostiles can have a box and chams while friendlies have nothing. A dot marks the groups that have something on. **Use these switches for all groups** copies the switches, but not the colors.

- **Box**: off, the full box or only its corners.
- **Mode**: Textured keeps the pattern of the clothes, Flat is one plain color, Metallic looks like polished metal, Prisma is a moving rainbow, Wireframe draws the lines of the model's triangles and Dark matter is slowly moving violet and blue smoke with a few red spots, in its own colors and always at full strength. On your own weapon and arms the pattern moves with the gun.
- **BO3 camo**, the last mode, puts animated camos from Call of Duty: Black Ops 3 on the model: the camos of its Pack-a-Punch machine, the mastery camos Gold, Diamond and Dark Matter, and others that glow, move or shine, such as Cherry Fizz, Rage Quit and CoD XP. They have the names from that game where one was found. **Category** sorts them into Mastery, Pack-a-Punch, Black Market, Special and Hidden, **Camo** picks one of those and **Brightness** changes how much it glows. The trainer reads the images from the files of that game on your PC, so it has to be installed. Nothing in that game is changed, and it does not have to run. The game is looked for in the folders of Steam. If it is somewhere else, write its folder into a text file named `blackops3.txt` next to the trainer's DLL. Without the game the mode is not in the list, and a camo whose images are missing is not either. `FarCry5Trainer.log` names the missing ones.
- **Fill**: only for Wireframe. It paints the areas between the lines with **Fill color**. Without it you see through them. **Wireframe lines** sets the thickness for all groups. Models have many small triangles, so far away the lines run together.
- **Glowing outline**: a glow around the models, with its own color, thickness and glow strength for each group. It also works without the chams, and it follows **Show through walls**.
- Chams color the character's real model, which is drawn a second time into a layer of the trainer. With **Show through walls** on, the game also draws the people, animals and vehicles that are hidden behind walls, which costs a little performance.
- **Interactive ESP preview**: a window beside the menu with a made-up person, wolf or pickup truck and your current settings. Drag the health bar and the texts to any side of the box, or past each other to change their order. Drag one out of the picture to remove it. The buttons below switch them on and off, and can be dragged onto the figure. Each group has its own places. **Occluded** puts a wall in front of it. The switch only changes the preview.
- **Animals** have chams, a box, a health bar, the health and the distance, but no skeleton lines. They only work with the game model.
- **Vehicles** have chams, a box, the distance, and the health if the game keeps it for them. The one that you are in is left out. A parked vehicle may get chams but no box.

The game normally skips people who are fully behind something. With "Show through walls" and the game model on, it draws the shown people anyway, which can cost some frames per second.

Chams, ESP and tracers are drawn below the game's HUD, so they never cover it. The menu, the watermark, your crosshair and your hitmarker stay on top. All of it is part of the game's picture, so it also shows up in game captures and streams, together with your name in the watermark.

This part depends on the game's version. If `FC_m64.dll` is not the known build, it stays off and the page says so.

## Your own arms, weapon and body

The **Local** page has chams for yourself. **Arms**, **Weapon** and **Body** each have their own switch, mode and color, and a preview.

- **Arms** and **Weapon** are the hands and weapon that you see in first person. The trainer tells them apart by the game's materials and by how close they are to the camera, so somebody who stands right in front of you may be colored too.
- **Body** is your own character, which you only see in third person.

## Bullet tracers

The **Tracers** page draws a line along the way of each bullet, from the muzzle to where it ended, curved when the bullet drops. When the bullet gets through a wall, so does the line. Your shots and everybody else's have their own switch and color.

- **Stay for** is how long a line stays after the hit, and **Fade out over** is how long it then takes to disappear.
- **Show through walls** draws the parts behind something faintly. Without it they are left out.
- **Hit only** shows only the bullets that hit a person, an animal or anything else with health.
- **Penetrations** puts a small box on every surface that a bullet with a tracer went through. It has its own color, size and thickness.
- **Hitmarker**, the second tab of the page, puts a mark where a tracer hits a person, an animal or anything else with health:
  - **Shape** is an X, a cross, a T, a ring, a dot or your own drawing. For a drawing, a field to draw on appears, and **From Hits** copies the one of the Hits page.
  - Color, opacity, glow, length, gap, thickness, a dot in the middle and a black outline can be changed, and it can turn. The preview shows it.
  - It goes away together with its line. **Its own time** gives it another time to stay and to fade.
  - It is saved in `tracer-mark.ini`. The mark over the crosshair is on the Hits page, see below.
- **Throw prediction** draws the way of dynamite, a grenade, a knife or a melee weapon such as a bat or a shovel while you aim to throw it, up to the first solid thing it hits, with a ring where it lands. Leaves do not stop it. The line changes its color when somebody is in the way. What happens after the first hit, such as bouncing or rolling, is not predicted. The line takes into account that the air slows things down.
- **Throw tracers** draw the way that a thrown thing really took, with all its bounces, until it is gone or lies still. Yours and everybody else's have their own switch and color. The times and showing through walls are the same as for bullets.
- **Thickness**: tracers, throw tracers, the throw prediction, the circle for aiming and the range of the kill-aura each have their own slider. The box, the skeleton and the health bar have theirs on the ESP page, for each group.
- Arrows, rockets and other projectiles use the colors and switches of the bullets. They have no hitmarker. Flames have no tracers. The settings are saved in `visuals.ini`.

## Aim assistance

The **Aim** page, for the solo campaign only:

- **Snap** turns your view to the target while you hold the key you choose. **Smoothing** is about how long the turn takes.
- **Silent** leaves your view alone and turns only the bullets, arrows and rockets you fire and what you throw.
- **Autoshoot** fires by itself as soon as a target can be hit. With snap it waits until your view is on the target. It works with guns, not with bows, launchers, flamethrowers or melee weapons, and not while the menu is open.
- **Magic bullet** starts your bullets right in front of the target, so cover does not stop them. It works with every mode, also with the mode off.
- **Autowall** also picks targets behind things your bullets go through, such as wood, thin metal and plants. **Damage left** is how much of the damage has to arrive. It uses the game's own numbers for each material and your weapon. For guns, with a mode of the aimbot.
- **Test dummy** puts a copy of an enemy straight ahead of you, at the distance you set, so also behind a wall. They stand still, take damage and heal, but don't die, and can't hurt you. The card shows the last hit. The first time an enemy has to be nearby to copy, and after that IceWare remembers whom.
- **Kill-aura** kills everyone in its range who is switched on under **Targets**, also behind walls, and works without the aimbot. **Show range** draws a circle around you. Story characters that the game does not let die are left alone.
- **Targets**: enemies, friendlies and animals each have a switch. Neutral people are never targets. Animals are all of them, also tame ones.
- A target has to be inside the circle around the crosshair. The one nearest to its middle is picked, and kept while it stays inside.
- Snap and silent aim ahead of moving targets and a little higher when the bullet falls.
- Arrows and rockets are aimed by their own speed and fall, so bows, crossbows and launchers work with every mode. Arrows first fly straight and only then begin to fall, and both parts count. An arrow is aimed once, when it leaves the bow. A rocket keeps following its target. With snap this only corrects a few degrees, so your view has to be on the target.
- Very slow projectiles have a limit: a target that is out of reach is aimed at directly.
- It works on foot.
- **Throws** are aimed too: grenades, knives, and melee weapons such as bats and shovels. With silent aim they are led to the target all the way, and thrown harder when it is far away, so that they arrive in about a second.

The settings are saved in `cheats.ini`, the circle in `visuals.ini`.

## Spinbot

The **Spinbot** page turns your drawn body. You see it in third person, which you can switch on there too.

- **Spinbot yaw** turns you around.
- **Spinbot pitch** bends your head and back as if you looked up or down, up to 89 degrees. It is added to how your body already looks.
- **Other manipulation** tilts your whole body forward or back.
- Each has its own mode and values, so they can be used alone or together.
- **Mode**: Spin goes around at the speed you choose, below 0 the other way. Jitter flips between two sides, Random jumps to a new angle 8 times a second, and Backwards (yaw only) faces the camera. For pitch, Up and down nods instead of Spin.
- **Angle** is added to what the mode does. With **Static** it is a fixed angle. **Off** is back to normal, whatever the angle.
- **Around the middle** tilts you around the middle of your body and not your feet, which suits flips.
- The weapon in your hands and other things attached to you turn along.
- Only the picture turns. Your view, walking, shooting and what the game knows about you stay as they are, so people react to you as before.

The settings are saved in `cheats.ini`.

## Rainbow fade

Click any color field and switch on **Rainbow fade** below the picker. The color then runs through the whole rainbow by itself, and **One round** sets how many seconds that takes, from 1 to 60. Colors with the same time always match. Switch it off to get your chosen color back. The settings are saved in `fades.ini`.

## Copying colors

Drag any color field onto another one to copy its color. A rainbow fade is copied too. To reach another page or tab, hold the color over its name for a moment until it opens.

## Saving and loading your colors

On the **Configs** page, type a name and press **Save my colors**. That keeps every color in the menu, the rainbow fades, and the recolors of the world with their strength, brightness and the shaders you added on the Picker page. Other settings, such as which chams are on, are not part of it.

- **Load** brings the colors back. The two switches above the list choose whether the world, everything else, or both change.
- **Undo the last load** returns to the colors from before.
- **Save over** and **Delete** ask once more before they do it.

Each config is one file in the `configs` folder beside the DLL. To share one, send the file to a friend, who puts it into the same folder.

## Your own crosshair

The **Crosshair** page puts your own crosshair where the game's is, and hides that one meanwhile unless you choose otherwise: a cross, a T, a ring, a dot or your own drawing. **F8** shows and hides it while the menu is closed, and the **Hotkey** button changes that key.

- **Your drawing** opens a field of 31 x 31 squares. Draw with the left mouse button and erase with the right one. The yellow square is the middle. **Undo / redo** takes back the last stroke or **Clear**, and brings it back when you click again. The drawing stays when you choose another shape.
- **Color** can fade through the rainbow like every other color.
- **Rotation** turns the cross, the T or the drawing. Numbers below 0 turn it the other way.
- **Position** moves it away from the place of the game's crosshair, which is not the middle of the screen.

**Penetration** shows whether a bullet of your weapon gets through what you look at. The crosshair turns green when it does and red when it doesn't, and the number below is the damage that is left for somebody behind it, or behind the last wall it gets through if nobody is there, with the number of walls. A headshot or armor changes what really arrives. Without your own crosshair it is a small dot. It is only for guns, works without the aimbot, and uses the same sum as autowall.

It does not follow the spread of the weapon. **Hide while aiming** takes it away while you look down the sights. In third person it stays, as no sights are on the screen there. **Game's own** decides about the game's crosshair: **Automatic** hides it while yours is on, **Show** always leaves it there, and **Hide** always takes it away, also without one of your own. The settings are saved in `crosshair.ini`.

## Hitmarker and hit sound

The **Hits** page flashes a mark over the crosshair when you hurt somebody, or anything else with health: with bullets, arrows, explosions or your fists. It is an X at first. Draw your own on the field at the right: the left button draws, the right one erases, and **X** brings the first one back. **Stay for** and **Fade out over** set how long it is seen. The settings are saved in `hitmarker.ini`.

**Hit sound** on the same page plays a sound whenever you hurt an enemy. Tick, Bell and Pop are built in. For your own, put WAV, MP3, M4A or FLAC files into the `sounds` folder beside the DLL and choose one from the list; only the first 10 seconds are used. All pellets of a shotgun make one sound. **Also for animals and others** adds animals, vehicles, neutral people and friends. The settings are saved in `hitsound.ini`.

**Kill effects**, the second tab of the page, shows something where you kill a person, an animal or a vehicle. Both effects can be on together:

- **Lightning**: a bolt strikes them from the sky. Color, thickness and how long it stays can be changed.
- **Blood splatter**: blood sprays away from you and stays on the ground for a while, with its own color, amount and time.

**Only for enemies** leaves out everybody who is not hostile. **Show one** plays them some meters in front of you, to try them out. The settings are saved in `visuals.ini`.

![The kill effects](kill-effects.png)

## Your own textures

1. Put pictures (PNG, JPG, BMP, WebP and others) into the `textures` folder beside the DLL.
2. On the **Textures** page, press **Click a surface** and click the thing in the game, outside the menu.
3. The page lists the textures of that surface. Choose a picture for the one you want to change.

**Save as PNG** writes the game's own texture to `textures\originals`, so that you can paint over it. When you save a picture again in an editor, the game shows the change at once.

- The list below shows everything you replaced. It is saved in `textures.ini` and used again at the next start. **Show my pictures** switches all of them on and off.
- Everything that uses the same texture changes with it.
- The game keeps things such as gloss in the transparency of some textures. A picture without transparency keeps the game's own.
- The ground and water are built in other ways and can't be replaced. The sky has a page of its own, see below. Pictures larger than 4096 pixels are made smaller.

## Your own sky

1. Put a panorama into the `sky` folder beside the DLL.
2. On the **Skybox** page, choose it from the list.

Which files work:

- **Shape:** a 360 degree panorama, exactly twice as wide as high. The usual names are equirectangular panorama, 360 panorama, spherical skybox and HDRI. The middle of the picture is north, its upper edge is straight up, and the middle line is the horizon.
- **Size:** 4096 x 2048 looks good, 8192 x 4096 is the sharpest. Larger files are made smaller, which takes a few seconds.
- **Type:** JPG, PNG, BMP, TIFF, WebP, Radiance HDR (`.hdr`) and OpenEXR (`.exr`). HDR and EXR keep a bright sun bright.
- **Six sides of a cube** work as one picture with 4 by 3 squares in the shape of a cross. Upper row: up in the second square. Middle row: left, front, right, back. Lower row: down in the second square. The corners have to be one plain color. Six separate files have to be joined or converted into a panorama first.
- **Only the upper half** works too, if it is four times as wide as high.
- A usual photo works as well, but it is stretched around you.

**Turn** moves the picture around you, for example to put its sun where the light comes from. **Tilt** moves it up and down: the north side rises and the south side sinks, or the other way round. **Rotate by itself** keeps it moving to the right, to the left, up or down, at 0.1 to 90 degrees per second. When you switch it off, the picture goes back to your Turn and Tilt. A picture of only the upper half has nothing below the horizon, so tilting it shows a stretched edge. **Darker at night** gives it the brightness that the game's sky has at that time; without it, it always looks the same. The game's sun, moon and clouds are hidden and can be switched on again. The light and the color of the light on the world stay as they are, see the Lighting page. The settings are saved in `sky.ini`.

## Your own player model

The [player model guide](player-model.md) goes through this step by step.

You see all of it in third person, and its arms in first person. **Arms in first person** switches those back to the game's.

1. Put the model into the `models` folder beside the DLL. Its textures can be inside of the file or in the same folder.
2. On the **Model** page, choose it from the list. The page also says what is wrong with a file that does not work.
3. Turn on third person, on the same page or with its key (F7).

Which files work:

- **Type:** FBX, GLB, GLTF, VRM and OBJ.
- **Bones:** the names of Mixamo, VRoid, Unreal, Valve, 3ds Max Biped, Character Creator, Rigify and most others are known. A model without bones, or with unknown names, gets new ones from IceWare, see below.
- **Blender files** (`.blend`) have to be exported first, and the `blender` folder does that for you. Drop the file on `Export for IceWare.bat`. Or open it in Blender, click **Scripting**, **Open**, choose `export_for_iceware.py` and press the play button. It takes the character without floor, lights and cameras, simplifies its materials to their color textures, and saves a GLB in the `models` folder. The `.blend` file itself is not changed.
- **Textures** are looked for in the folder of the model and in `textures` inside of it. Each one needs the name that the model has for it, or the name of its material. The type doesn't matter, so `Skin.tga.png` is found for `Skin.tga`. The Model page lists the ones that are missing, and a texture that is added later shows up by itself.
- **Size and direction** don't matter, it is turned upright and made as tall as the game's body.
- Files up to 2 GB and 10 million triangles. A very detailed model costs frames. GLB files with Draco or Meshopt compression have to be exported again without it.

The model moves like the player, its feet stand on the ground, and its hands hold the weapon. It is lit by the game and has a shadow. The spinbot turns it, and the chams of your own body work on it. Hair, clothes and faces don't move by themselves. **Hands on the weapon** can be switched off when the arms look strange, which can happen with very short or long ones. The settings are saved in `model.ini`.

**Models without bones.** IceWare finds the joints from the shape of the model and ties its surface to them. This works for something that is built like a person, stands upright and holds its arms away from the body, straight to the side or half down. The **Bones** card shows what it found. Drag a dot to where the joint really is if something bends in the wrong place. **Turn** and **Upside down** help when the model faces another way or stands on its head, and **Start over** goes back to what IceWare found by itself. This is saved beside the model, in a file that ends with `.bones`. The fingers only bend together. If the result is not good enough, [mixamo.com](https://www.mixamo.com) can add bones too: upload the model there and download it as FBX Binary, with skin.

## Field of view and viewmodel

The **View** page has three tabs. **Camera** is about your view and your weapon, **HUD** about what the game draws over the world, and **Menu** about IceWare itself. The settings are saved in `cheats.ini`, the colors of the HUD in `visuals.ini`.

The **Menu** tab has the switch for the **watermark** at the top right: the name, your frames per second and your PC's time. In the Original theme it also shows how long a frame takes, and your name and picture from Ubisoft Connect. It stays while the menu is closed, and End hides it.

The **Speed** card is about what IceWare costs:

- **Faster drawing** saves work where the picture stays the same, and is on by default. If chams are missing, behind walls for example, try without it.
- **Show the cost** measures how long a frame takes, and how much of that is IceWare. It keeps measuring while the menu is closed, and writes the numbers to `FarCry5Trainer.log` every few seconds.

![The Menu tab with the Speed card](speed.png)

The **Menu** card beside it has the **Theme** of the menu. It changes at once, is remembered, and leaves all other settings alone:

- **Original**: dark blue after the CS2 menu Neverlose, with every page in the list on the left. At the top, **Save** writes your colors to the config that is chosen beside it, and the list loads another one.
  - **Light mode**, a switch below the theme, turns this theme and its watermark light.
- **Gamesense**: a dark look with green checkboxes, after the CS2 menu of that name. The large icons on the left are groups: Aim, Visuals, World, Player, Model and Configs. The pages of a group are the tabs at the top. The minus and plus at the ends of a slider change it in small steps, and a box that is too long for the window scrolls by itself.
- **ImGui**: close to how ImGui menus look by default, with a blue title bar. The groups are the same as in Gamesense: they are in the top row, and the pages of a group are the buttons below. You can change all of it, see below.

![The Chams page in the Gamesense theme](gamesense.png)

![The ESP page in the ImGui theme](imgui.png)

![The Original theme in light mode](light.png)

While the ImGui theme is on, two more cards are on this tab:

- **Theme colors**: every color of the menu, from the title bar to the edges. Each one can use the rainbow fade.
- **Theme shape**: the font, the size of the text and of everything, opacity, round corners, the edge of the window, the room between rows, and the size of the sliders and the menu. **Reset the theme** brings the usual look back, after a second click.

Your look is saved in `imgui-theme.ini` beside the DLL. To share it, send that file. It is not part of the color configs.

![A light look made with these cards](imgui-custom.png)

The same card sets the **hotkey** that shows and hides the menu. Click the button, then press the new key or mouse button. Escape or a click cancels. End, Escape, the left Ctrl, Alt and the Windows key are not possible, and neither are keys that the trainer already uses for something else. Pick a key that the game does not use, because the game notices it too. If you forget the key, look for it in the lower left of the menu (at the top right in the ImGui theme), or delete the line `menu.key` in `cheats.ini` to get Insert back.

- **Field of view** replaces the one from the game's options. Aiming down sights still zooms in. It goes up to 170 degrees, past the 120 where the game stops by itself.
- **Viewmodel** has its own field of view for your hands and weapon, and moves them left or right, back or forward, down or up. The position returns to normal while you aim, so the sights still line up. **Show the back of the gun** draws what is nearer than 10 cm to your eyes, which the game cuts off. It only acts while one of the two fields of view is on. Turn it off if shadows or other effects look odd.
- **Depth of field** turns off the game's blur of what is not in focus, which the game's options can't do. It looks wrong with another field of view, because the game sets it up for its own.
- **Game's HUD** hides everything that the game draws over the world, for screenshots. **F9** switches it, and the **Hotkey** button changes that key. The game's menus stay. What IceWare draws has its own switches, such as the watermark.
- **HUD colors** gives the game's HUD other colors, either one for all of it or one for each part: crosshair, compass, health, ammo, missions, pickups, button prompts, companions and the weapon wheel. **Menus** is for the main menu, the pause menu, the map and the like. What is white in the game gets your color, other colors are mixed with it, and white keeps the game's own. In menus, pictures that fill most of the screen stay as they are, such as the map. Every color can use the rainbow fade.

![The colors of the game's HUD](hud.png)

- **Third person** puts the camera behind you, with a distance and a shift to the side and up. **F7** switches it. To set another **hotkey**, click its button and press the new key, or Backspace for none. The camera stops at walls. Shots still go where the game aims them, so at short range they can land a little beside the middle of the screen.

It works in first person. Other cameras, such as in cutscenes, are left alone.

## Cheats

The **Player** page has the cheats for your body, your weapons and your enemies, and the **Items** page the ones for money, crafting, time and fishing. The settings are saved in `cheats.ini`.

- **God mode** uses the game's own switch. It covers damage, falls and dying. Switch it off if a story scene that needs you to go down does not continue.
- **Infinite ammo**: a shot takes nothing from the clip. Reloading a clip that is already part empty still takes ammo from your bag.
- **No spread** sends every bullet to the middle of the crosshair, also all pellets of a shotgun. The crosshair itself still opens.
- **No recoil** stops the aim from climbing. The weapon still moves in your hands.
- **No camera bob** holds the view still while you walk and run. Your weapon and hands still move. Recoil and other large movements of the camera stay.
- **No camera sway** holds the view still while you stand. Walking brings it back softly, unless **No camera bob** is on.
- **No weapon sway** keeps your arms and gun still while you stand or aim, without a jump when it starts and ends. Recoil and reloading look as usual.
- **No overheat** keeps weapons that get hot, such as mounted guns, cold.
- **Infinite throwables**: grenades, molotovs, bait and the like are not used up. You need at least one. Thrown shovels and other melee weapons are still gone.
- **Rapid fire** makes the weapon in your hands fire 1.5 to 5 times as fast, at most 3000 shots a minute. Semi-automatic weapons still need a click for each shot, and weapons that wait for their animation, such as pump or bolt-action ones, keep their pace.
- **Infinite stamina** and **infinite oxygen**: both stay full.
- **Infinite buff duration**: a homeopathic keeps working at the time that was left when you switched this on. When you switch it off, the time it worked longer is taken back, and what should be over ends.
- **Auto bunnyhop**: hold the jump button, and you jump again on every landing. It follows the game's own jump action, so it works with a controller and with keys you changed in the game. The first jump is your own, so holding it on a ladder or in a car does nothing extra.
- **Shoot while sprinting**: firing no longer ends your sprint. Reloading does not end it either. The shots go to the aimbot's target, or where you look when there is none.
- **Hitscan bullets**: your bullets hit at once, at any range the weapon has, and do not fall. This also means the aimbot does not aim ahead. Arrows, rockets, flames and other people's bullets keep their speed.
- **Super speed**: you walk and sprint 1.1 to 10 times as fast.
- **No ragdoll**: explosions, heavy hits and crashes no longer knock you to the ground, and landing after a big fall no longer makes you stagger, so you can go on shooting. In a long fall the weapon stays in your hands. Hits and falls still hurt, a deadly fall is still deadly without god mode, and running out of health still brings you down.
- **Jump height**: you jump 1.1 to 20 times as high. Falls still hurt, so switch on god mode for the high ones.
- **One hit kill**: people, animals and vehicles that you hurt die at once, whatever the weapon. Friendlies, companions and the vehicle you sit in take normal damage. Story characters that the game does not let die stay alive.
- **Indestructible vehicle**: the vehicle you sit in takes no damage. Once you get out, it can be damaged again.
- **Stealth mode**: the senses of people and animals pass over you. Who already fights you can need a moment to forget you.
- **Jam enemies' weapons**: hostile people aim at you, but no shot comes out. They can still throw things and hit you.
- **Infinite money**: your purse is filled to 999,999 dollars, and again after you spend some. Silver bars are not touched.
- **Infinite perk points**: you get 999,999, and what you spend comes back when you leave the menu.
- **Unlock all shop items**: what waits for quests, outposts, finds, perks or the resistance level is for sale. Paid add-ons, Ubisoft Club and online items stay locked. Switching it off locks what you have not bought again.
- **No crafting requirement**: you can craft without the ingredients. The game may still show them as missing.
- **Infinite components** and **infinite homeopathics**: they are not used up. You need them once.
- **Slow motion**: the whole game runs at 0.1 to 0.9 of its speed.
- **Add 30 seconds to the countdown**: for every countdown that runs at that moment.
- **Line won't break**: the fishing line stays whole.

Money, perk points and what you buy or craft are saved in your save game. Copy the save game first if you want to go back.

## Travel, NoClip and the map

The **Travel** page:

- **Teleport**: to your marker on the map, or to where you look (up to about 1000 meters). Both can have a hotkey.
- **Objectives** and **Outposts**: lists with the distance and direction. Outposts are the ones that are not freed yet, the nearest first. The game has no names for them that IceWare can read. Far places are loaded with the game's own loading screen.
- **NoClip**: you fly where you look, through walls and ground. Jump goes up, Ctrl down, Shift is four times as fast. It only works on foot, and the first landing afterwards does not hurt. Close the menu to fly.
- **Fast travel anywhere**: on the game's map, pick any empty spot the way you pick a settlement and answer the question. It also works where the game forbids fast travel, such as during missions. Travelling in the middle of a mission can confuse the mission.
- **Reveal the map**: uncovers everything. The game may save this, so the old map is kept in `map-before.bin` beside the DLL and comes back when you switch it off. If you play with several save games, switch it off before you load another one.

## Spawn things

The **Spawner** page puts vehicles, people, animals, weapons, items, props, plants and lights into the world.

![The Spawner page](spawner.png)

- **Objects** is the game's own list, read from your game's files when you open the page. Type a few words to search it, or choose a **Kind**. The names are the game's own, a little tidied up. Point at one to see its full name.
- **Spawn where I look**, a double click in the list or the **Spawn hotkey** makes the chosen one. When nothing is in the way, it appears on the ground at the distance **Farthest**. **Height** lifts it, **Turned** turns it, and at 0 it faces you.
- **Spawned** removes the last one, the one you look at, or all of them. 100 at a time are the most.
- The game can stop for a moment when it loads something for the first time.
- Things sold for real money, quest items, collectibles and characters of missions are not in the list. What you pick up can stay in your save, so make a copy of it first if that matters to you.

## Gravity and wingsuit

The **Physics** page:

- **Gravity**: separately for you, for people and animals, and for things and vehicles. 1 is the game's own, 0 is none, and below 0 they fall up. Things that lie still only notice once something moves them. The throw prediction follows it.
- **Wingsuit**: with **Infinite wingsuit** you do not lose height. **Keeps at least** is the speed you never fall below, **Top speed** the fastest. **Sinking** pulls you down slowly, **Speed from diving** is how much a dive speeds you up, **Steepest angle** how far you can look up or down, and **Turning** how quickly you turn.

The weather is on the **Time** page: the game's own, always clear, or a storm. **No screen effects** on the **Player** page removes blur and colors from drugs, hits and the like.

## How projectiles fly

The **Projectiles** page changes how your bullets, arrows, rockets and throwables fly. Switch on **Enabled**, then choose for which of them. The aimbot aims for the new speed and drop, tracers show the new way, and the prediction of throws does too. The settings are saved in `cheats.ini`.

- **Speed** and **Gravity** are times the usual. With 0 gravity nothing drops, below 0 it rises. **Starts to drop** decides when: as the weapon does it, at once, or after a distance.
- **Bullet range** makes bullets vanish sooner or fly farther. A slowed bullet is gone after 15 seconds, or later when it would have flown for longer by itself.
- **Path**: *Homing* turns to the nearest target ahead, which the Aim page chooses. *Guided by view* flies to the exact spot under your crosshair and follows when you look elsewhere. People and animals close to the crosshair count as well, moving ones are led, and the aimbot and magic bullet leave guided shots alone. *Boomerang* turns around after a distance and comes back. *Corkscrew*, *Wave*, *Zigzag* and *Drunk* go around the usual way, as wide and as long as you set.
- **Bounces** lets bullets bounce off walls and the ground. **Through everything** lets them pass through walls and people.
- **Everybody else** makes the shots of others slower or faster, so that you can dodge them.

Guns whose bullets hit at once in the game get bullets that need time to fly (300 meters per second at normal speed) as soon as you change more than **Through everything**. **Hitscan bullets** on the Player page wins over all this for bullets. Flames and thrown fire are left alone.

## If something does not work

| What you see | What to do |
|---|---|
| No menu, and no `proxy.log` in the `FarCry5Trainer` folder | The game did not load `winmm.dll`. Check that it is next to `FarCry5.exe` |
| No menu, but there is a `proxy.log` | It says whether the trainer was started, and why not |
| The game crashed | Look at the end of `FarCry5Trainer.log`. The run before is in `FarCry5Trainer.previous.log` |
| A page says that the game's version is different | The game was updated. Recoloring still works, the rest needs new addresses |

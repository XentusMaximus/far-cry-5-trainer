# Using your own player model

IceWare can show a character of your choice in place of the game's. You see all of it in third person, and its arms in first person. No file of the game is changed.

![The Model page](model.png)

## Quick start

1. Get a character as `.fbx`, `.glb`, `.gltf`, `.vrm` or `.obj`.
2. Put it into `FarCry5Trainer\models` in the game's `bin` folder (`bin_plus` with Ubisoft+). On the **Model** page, **Open the folder** takes you there. Separate texture files go into the same folder.
3. Open the menu with Insert, go to **Model** and choose your file from the list.
4. Turn on third person with F7 or on the same page.

The **preview** beside the menu shows the model right away, also while it is off or you are in first person. Drag to turn it, use the wheel to come closer and the right mouse button to move it. Under **Pose** it walks, stands as it is in its file, or does what you do in the game.

## Where to get a model

- [Mixamo](https://www.mixamo.com): free characters, needs a free Adobe account. Download as **FBX Binary** in the **T-pose**.
- [VRoid Hub](https://hub.vroid.com): anime characters as `.vrm`. Only some of them allow downloads.
- [Sketchfab](https://sketchfab.com): tick **Downloadable**, search for "rigged character" and download as **GLB**.

Look at the license before you share a model or pictures of it.

## What a file needs

| | |
|---|---|
| **Shape** | One character that is built like a person. Size and direction don't matter, it is turned upright and made as tall as the game's body |
| **Bones** | Best with bones. The names used by Mixamo, VRoid, Daz, Unreal, Valve, 3ds Max Biped, Character Creator and Rigify are known, and so are most others. Without them, IceWare makes its own |
| **Textures** | Inside of the file, or beside it under the name that the model has for them. The type may differ, so `Skin.png` is found for `Skin.tga` |
| **Limits** | 2 GB and 10 million triangles. A very detailed model costs frames. GLB files must not use Draco or Meshopt compression |

## Models from Blender

A `.blend` file has to be exported first. The script in the [`blender`](../blender) folder does that for you, and does not change your file. Blender has to be installed.

**The short way:** drop the `.blend` file on `Export for IceWare.bat`.

**Inside of Blender**, if that does not work:

1. Open your file and click **Scripting** at the top.
2. Click **Open** and choose `export_for_iceware.py`.
3. Press the play button. Blender does not react while it works. The Python console (the part with `>>>`) says `IceWare: DONE` when the model is saved.

It leaves out floor, lights and cameras, turns the materials into plain color textures, and saves a GLB file in the `models` folder. If the script does not find the game, the file is saved beside your `.blend` file. You can also write the folder into the line `FOLDER` near the top of the script.

## Models without bones

IceWare finds the joints from the shape and ties the surface to them. For that the model has to stand upright, with its arms away from the body, straight to the side or half down.

The **Bones** card shows what it found:

- **Drag a dot** to where the joint really is, if something bends in the wrong place. With **Move both sides** the other side follows.
- **Drag beside the dots** to move all of them at once, for example when a sword in one hand shifts everything to a side.
- **Turn** and **Upside down** are for a model that faces the wrong way or stands on its head.
- **Start over** goes back to what IceWare found by itself.

This is saved beside the model, in a file that ends with `.bones`. All fingers of a hand bend together.

If the result is not good enough, upload the model to [Mixamo](https://www.mixamo.com), which adds bones too, and download it as **FBX Binary** with **With Skin**.

## Settings

| Setting | What it does |
|---|---|
| **Size**, **Height** | Makes the model larger, or moves it up and down |
| **Brightness** | For models that look too dark or too bright beside the game |
| **Arms in first person** | Shows the model's arms. Off means the game's own arms |
| **Hands on the weapon** | Stretches the arms so that the hands reach the weapon in third person |
| **Close the fingers** | Bends the fingers when the game does not say how |

The spinbot turns the model too, and the chams for your own body work on it.

## When something is off

| Problem | What helps |
|---|---|
| The file is not in the list | It has another type. Export it as GLB or FBX |
| It is white or gray | Textures are missing. The page lists their names, so put them into the same folder. They show up by themselves |
| It floats, or its feet are in the ground | **Height** |
| Its arms look strange in third person | Turn off **Hands on the weapon** |
| A limb bends in the wrong place | Move the dots on the **Bones** card |
| You see the hand through the back of the gun | Turn on **Show the back of the gun** on the View page |
| Fingers or sleeves poke through the gun | The model's hands or sleeves are thicker than the game's. Turn off **Arms in first person** if it bothers you |
| Anything else | The text below the file's name says what is wrong |

Hair, clothes and faces don't move by themselves.

#define IMGUI_DEFINE_MATH_OPERATORS
#include "search.h"
#include "imgui_internal.h"

#include <algorithm>
#include <cctype>
#include <string>
#include <vector>

namespace search {

// Kept by hand, as many rows only appear when something else is on. tests/search_check.py compares it
// with the pages.
const Feature kFeatures[] = {
    // Lighting
    {"Lighting", "SUN", nullptr, "sun disc color", "Recolor"},
    {"Lighting", "SUNLIGHT", nullptr, "sun light color brightness", "Recolor"},
    {"Lighting", "LIGHT FROM THE SKY", nullptr, "ambient shadows night color brightness", "Recolor"},
    {"Lighting", "MOON", nullptr, "color night brightness", "Recolor"},
    {"Lighting", "SKY", nullptr, "color brightness", "Recolor"},
    {"Lighting", "LAMPS AND FIRELIGHT", nullptr, "lights lanterns color brightness", "Recolor"},
    // Time
    {"Time", "CLOCK", nullptr, "day night hour stop freeze time", "Time"},
    {"Time", "CLOCK", "Time", "clock day night freeze real time sync stopped", nullptr},
    {"Time", "CLOCK", "Hour", "clock", "Time"},
    {"Time", "CLOCK", "Minute", "clock", "Time"},
    {"Time", "CLOCK", "Second", "clock", "Time"},
    {"Time", "CLOCK", "Speed", "clock fast", "Time"},
    {"Time", "WEATHER", nullptr, "rain storm fog clear sunny cloudy", "Weather"},
    {"Time", "WEATHER", "Strength", "storm rain", "Weather"},
    // Things
    {"Things", "LEAVES", nullptr, "trees foliage plants color", "Recolor"},
    {"Things", "CLOUDS", nullptr, "color", "Recolor"},
    {"Things", "SMOKE", nullptr, "color", "Recolor"},
    {"Things", "GRASS", nullptr, "color", "Recolor"},
    {"Things", "FIRE", nullptr, "flames color", "Recolor"},
    {"Things", "BURNING THINGS", nullptr, "fire embers", "Change the glow"},
    {"Things", "BURNING THINGS", "Change the glow", "fire burning", nullptr},
    {"Things", "BURNING THINGS", "Glow", "fire brightness", "Change the glow"},
    {"Things", "BURNING THINGS", "Width of the glow", "fire", "Change the glow"},
    {"Things", "BURNING THINGS", "Recolor", "fire glow color", "Change the glow"},
    {"Things", "OTHER", nullptr, "color picked", "Recolor"},
    // Picker
    {"Picker", "FIND A SHADER", "Pick something with the mouse", "label find object shader recolor", nullptr},
    // Textures
    {"Textures", "CHANGE A TEXTURE", "Click a surface", "replace own image picture png skin", nullptr},
    {"Textures", "CHANGE A TEXTURE", "Save as PNG", "export texture original", "Click a surface"},
    {"Textures", "REPLACED", "Show my pictures", "own textures images", nullptr},
    {"Textures", "REPLACED", "Open the folder", "textures images pictures", nullptr},
    // Skybox
    {"Skybox", "SKYBOX", nullptr, "own sky hdri hdr exr panorama", "Use my picture"},
    {"Skybox", "SKYBOX", "Picture", "sky image file", nullptr},
    {"Skybox", "SKYBOX", "Open the folder", "sky images", nullptr},
    {"Skybox", "LOOK", "Turn", "sky rotate yaw", nullptr},
    {"Skybox", "LOOK", "Tilt", "sky rotate vertical", nullptr},
    {"Skybox", "LOOK", "Brightness", "sky exposure", nullptr},
    {"Skybox", "LOOK", "Darker at night", "sky daylight", nullptr},
    {"Skybox", "ROTATION", nullptr, "sky spin", "Rotate by itself"},
    {"Skybox", "ROTATION", "Direction", "sky", "Rotate by itself"},
    {"Skybox", "ROTATION", "Speed", "sky", "Rotate by itself"},
    {"Skybox", "KEEP FROM THE GAME", "Sun, moon and glow", "sky", nullptr},
    {"Skybox", "KEEP FROM THE GAME", "Clouds", "sky", nullptr},
    // Chams
    {"Chams", "CHAMS", nullptr, "wallhack models colored players enemies friendlies animals vehicles", nullptr},
    {"Chams", "CHAMS", "Mode", "material flat metallic textured prisma wireframe camo dark matter black ops 3", nullptr},
    {"Chams", "CHAMS", "Show through walls", "wallhack occluded xray", nullptr},
    {"Chams", "CHAMS", "In sight", "visible color", nullptr},
    {"Chams", "CHAMS", "Occluded", "behind walls hidden color", nullptr},
    {"Chams", "CHAMS", "Fill", "wireframe", "Mode"},
    {"Chams", "CHAMS", "Fill color", "wireframe", "Mode"},
    {"Chams", "CHAMS", "Category", "camo black ops 3", "Mode"},
    {"Chams", "CHAMS", "Camo", "black ops 3 cherry fizz pack a punch animated", "Mode"},
    {"Chams", "CHAMS", "Brightness", "camo", "Mode"},
    {"Chams", "OUTLINE", nullptr, "glow", "Glowing outline"},
    {"Chams", "OUTLINE", "Glowing outline", "glow", nullptr},
    {"Chams", "OUTLINE", "Color", "glow", "Glowing outline"},
    {"Chams", "OUTLINE", "Thickness", "glow width", "Glowing outline"},
    {"Chams", "OUTLINE", "Glow strength", "brightness", "Glowing outline"},
    {"Chams", "ALL GROUPS", "Strength", "chams opacity transparent", nullptr},
    {"Chams", "ALL GROUPS", "Distance", "chams esp range", nullptr},
    {"Chams", "ALL GROUPS", "Wireframe lines", "thickness width", "Distance"},
    // ESP
    {"ESP", "ESP", nullptr, "wallhack enemies players animals vehicles", "Box"},
    {"ESP", "ESP", "Box", "corners 2d", nullptr},
    {"ESP", "ESP", "Skeleton", "bones", nullptr},
    {"ESP", "ESP", "Box color", nullptr, nullptr},
    {"ESP", "ESP", "Skeleton color", "bones", nullptr},
    {"ESP", "ESP", "Box thickness", "width", nullptr},
    {"ESP", "ESP", "Skeleton thickness", "bones width", nullptr},
    {"ESP", "AROUND THE BOX", "Health bar", "hp", nullptr},
    {"ESP", "AROUND THE BOX", "Health", "hp number", nullptr},
    {"ESP", "AROUND THE BOX", "Weapon name", "gun", nullptr},
    {"ESP", "AROUND THE BOX", "Distance", "meters range", nullptr},
    {"ESP", "AROUND THE BOX", "Text color", nullptr, nullptr},
    {"ESP", "AROUND THE BOX", "Bar thickness", "health width", nullptr},
    {"ESP", "ALL GROUPS", "Distance", "esp chams range", nullptr},
    // Local
    {"Local", "CHAMS", nullptr, "arms weapon body viewmodel hands gun", nullptr},
    {"Local", "CHAMS", "Mode", "arms weapon gun camo dark matter black ops 3 wireframe metallic", nullptr},
    {"Local", "CHAMS", "Show through walls", "body", nullptr},
    {"Local", "CHAMS", "In sight", "body color", "Mode"},
    {"Local", "CHAMS", "Color", "arms weapon gun", "Mode"},
    {"Local", "CHAMS", "Occluded", "body color", "Mode"},
    {"Local", "CHAMS", "Fill", "wireframe", "Mode"},
    {"Local", "CHAMS", "Fill color", "wireframe", "Mode"},
    {"Local", "CHAMS", "Category", "camo black ops 3", "Mode"},
    {"Local", "CHAMS", "Camo", "weapon gun black ops 3 cherry fizz pack a punch animated", "Mode"},
    {"Local", "CHAMS", "Brightness", "camo", "Mode"},
    {"Local", "OUTLINE", nullptr, "glow arms weapon", "Glowing outline"},
    {"Local", "ALL CHAMS", "Strength", "opacity transparent", nullptr},
    // Model
    {"Model", "PLAYER MODEL", nullptr, "custom own character skin fbx glb vrm obj", "Use my model"},
    {"Model", "PLAYER MODEL", "Model", "custom character file", nullptr},
    {"Model", "PLAYER MODEL", "Open the folder", "models", nullptr},
    {"Model", "FIT", "Size", "model scale", nullptr},
    {"Model", "FIT", "Height", "model", nullptr},
    {"Model", "FIT", "Brightness", "model", nullptr},
    {"Model", "FIT", "Arms in first person", "viewmodel hands model", nullptr},
    {"Model", "FIT", "Hands on the weapon", "model grip gun", nullptr},
    {"Model", "FIT", "Close the fingers", "model grip gun", "Hands on the weapon"},
    {"Model", "BONES", nullptr, "skeleton rig made up model", nullptr},
    {"Model", "BONES", "Move both sides", "mirror", nullptr},
    {"Model", "BONES", "Turn", "model rotate", nullptr},
    {"Model", "BONES", "Upside down", "model flip", nullptr},
    // Tracers
    {"Tracers", "YOUR SHOTS", nullptr, "bullet tracers lines", nullptr},
    {"Tracers", "YOUR SHOTS", "Color", "bullet tracer", nullptr},
    {"Tracers", "EVERYBODY ELSE'S SHOTS", nullptr, "bullet tracers enemies", nullptr},
    {"Tracers", "EVERYBODY ELSE'S SHOTS", "Color", "bullet tracer", nullptr},
    {"Tracers", "TRACER HITMARKER", nullptr, "tracers end 3d hit cross mark", nullptr},
    {"Tracers", "TRACER HITMARKER", "Shape", "cross x ring dot own drawing", nullptr},
    {"Tracers", "TRACER HITMARKER", "Color", nullptr, nullptr},
    {"Tracers", "TRACER HITMARKER", "Opacity", "transparent alpha", nullptr},
    {"Tracers", "TRACER HITMARKER", "Glow", "shine", "Shape"},
    {"Tracers", "TRACER HITMARKER SIZE", "Size of a square", "drawing", nullptr},
    {"Tracers", "TRACER HITMARKER SIZE", "Length", nullptr, nullptr},
    {"Tracers", "TRACER HITMARKER SIZE", "Gap", nullptr, nullptr},
    {"Tracers", "TRACER HITMARKER SIZE", "Thickness", "width", nullptr},
    {"Tracers", "TRACER HITMARKER SIZE", "Dot in the middle", nullptr, nullptr},
    {"Tracers", "TRACER HITMARKER SIZE", "Radius of the dot", nullptr, "Dot in the middle"},
    {"Tracers", "TRACER HITMARKER SIZE", "Black outline", "border", nullptr},
    {"Tracers", "TRACER HITMARKER SIZE", "Reset look", nullptr, nullptr},
    {"Tracers", "TRACER HITMARKER ROTATION", nullptr, "spin turn rotate", nullptr},
    {"Tracers", "TRACER HITMARKER ROTATION", "Degrees per second", "spin speed", nullptr},
    {"Tracers", "TRACER HITMARKER TIME", "Its own time", "duration", nullptr},
    {"Tracers", "TRACER HITMARKER TIME", "Stay for", "duration", "Its own time"},
    {"Tracers", "TRACER HITMARKER TIME", "Fade out over", "duration", "Its own time"},
    {"Tracers", "DRAW THE TRACER HITMARKER", nullptr, "paint own drawing", nullptr},
    {"Tracers", "DRAW THE TRACER HITMARKER", "From Hits", "drawing hitmarker", nullptr},
    {"Tracers", "PENETRATIONS", nullptr, "wall bang boxes 3d holes autowall through", nullptr},
    {"Tracers", "PENETRATIONS", "Color", "wall box", nullptr},
    {"Tracers", "PENETRATIONS", "Box size", "wall hole 3d", nullptr},
    {"Tracers", "PENETRATIONS", "Thickness", "wall box width", nullptr},
    {"Tracers", "THROW PREDICTION", nullptr, "grenade trajectory path throwables knives line", nullptr},
    {"Tracers", "THROW PREDICTION", "Path", "grenade color", nullptr},
    {"Tracers", "THROW PREDICTION", "When it hits somebody", "grenade color", nullptr},
    {"Tracers", "THROW PREDICTION", "Thickness", "grenade width", nullptr},
    {"Tracers", "THROW TRACERS", nullptr, "grenade arrows", "Yours"},
    {"Tracers", "THROW TRACERS", "Yours", "grenade", nullptr},
    {"Tracers", "THROW TRACERS", "Everybody else's", "grenade enemies", nullptr},
    {"Tracers", "THROW TRACERS", "Thickness", "grenade width", nullptr},
    {"Tracers", "LOOK", "Hit only", "tracers hits damage health filter", nullptr},
    {"Tracers", "LOOK", "Stay for", "tracers time duration", nullptr},
    {"Tracers", "LOOK", "Fade out over", "tracers time", nullptr},
    {"Tracers", "LOOK", "Tracer thickness", "width", nullptr},
    {"Tracers", "LOOK", "Show through walls", "tracers", nullptr},
    // Crosshair
    {"Crosshair", "CROSSHAIR", nullptr, "own reticle", nullptr},
    {"Crosshair", "CROSSHAIR", "Shape", "cross circle dot drawing", nullptr},
    {"Crosshair", "CROSSHAIR", "Color", nullptr, nullptr},
    {"Crosshair", "CROSSHAIR", "Opacity", "transparent alpha", nullptr},
    {"Crosshair", "CROSSHAIR", "Hide while aiming", "ads scope", nullptr},
    {"Crosshair", "CROSSHAIR", "Hotkey", "key bind toggle", nullptr},
    {"Crosshair", "CROSSHAIR", "Game's own", "hide engine reticle", nullptr},
    {"Crosshair", "SIZE", "Size of a square", "drawing", "Black outline"},
    {"Crosshair", "SIZE", "Length", nullptr, "Black outline"},
    {"Crosshair", "SIZE", "Gap", nullptr, "Black outline"},
    {"Crosshair", "SIZE", "Thickness", "width", "Black outline"},
    {"Crosshair", "SIZE", "Dot in the middle", "center", "Black outline"},
    {"Crosshair", "SIZE", "Radius of the dot", "size", "Black outline"},
    {"Crosshair", "SIZE", "Black outline", "border", nullptr},
    {"Crosshair", "ROTATION", nullptr, "spin turn", nullptr},
    {"Crosshair", "ROTATION", "Degrees per second", "speed spin", nullptr},
    {"Crosshair", "PENETRATION", nullptr, "autowall wall bullet wallbang", nullptr},
    {"Crosshair", "PENETRATION", "Goes through", "color wall", nullptr},
    {"Crosshair", "PENETRATION", "Stopped", "color wall", nullptr},
    {"Crosshair", "PENETRATION", "Show the damage", "number wall", nullptr},
    {"Crosshair", "DRAW", nullptr, "own crosshair paint", nullptr},
    {"Crosshair", "POSITION", "Left / right", "crosshair move", nullptr},
    {"Crosshair", "POSITION", "Up / down", "crosshair move", nullptr},
    {"Crosshair", "POSITION", "Back to its place", "reset crosshair", nullptr},
    {"Crosshair", "POSITION", "Reset look", "crosshair", nullptr},
    // Hits
    {"Hits", "HITMARKER", nullptr, "crosshair hit", nullptr},
    {"Hits", "HITMARKER", "Color", nullptr, nullptr},
    {"Hits", "HITMARKER", "Opacity", "transparent alpha", nullptr},
    {"Hits", "HITMARKER", "Size of a square", nullptr, nullptr},
    {"Hits", "HITMARKER", "Black outline", "border", nullptr},
    {"Hits", "HIT SOUND", nullptr, "audio wav mp3", "Play a sound"},
    {"Hits", "HIT SOUND", "Sound", "audio file wav mp3", nullptr},
    {"Hits", "HIT SOUND", "Volume", "loud audio", nullptr},
    {"Hits", "HIT SOUND", "Also for animals and others", "sound", nullptr},
    {"Hits", "HIT SOUND", "Open the folder", "sounds audio", nullptr},
    {"Hits", "TIME", "Stay for", "hitmarker duration", nullptr},
    {"Hits", "TIME", "Fade out over", "hitmarker", nullptr},
    {"Hits", "DRAW", nullptr, "hitmarker paint", nullptr},
    {"Hits", "LIGHTNING", nullptr, "kill effect bolt thunder strike", nullptr},
    {"Hits", "LIGHTNING", "Color", "kill effect bolt", nullptr},
    {"Hits", "LIGHTNING", "Thickness", "kill effect bolt width", nullptr},
    {"Hits", "LIGHTNING", "Stay for", "kill effect bolt duration", nullptr},
    {"Hits", "BLOOD SPLATTER", nullptr, "kill effect gore", nullptr},
    {"Hits", "BLOOD SPLATTER", "Color", "kill effect gore", nullptr},
    {"Hits", "BLOOD SPLATTER", "Amount", "kill effect gore drops", nullptr},
    {"Hits", "BLOOD SPLATTER", "Stay for", "kill effect gore duration", nullptr},
    {"Hits", "KILL EFFECTS", "Only for enemies", "lightning blood animals", nullptr},
    {"Hits", "KILL EFFECTS", "Show one", "try test preview lightning blood", nullptr},
    // View
    {"View", "FIELD OF VIEW", nullptr, "fov zoom", nullptr},
    {"View", "FIELD OF VIEW", "Degrees", "fov", nullptr},
    {"View", "THIRD PERSON", nullptr, "camera 3rd behind", nullptr},
    {"View", "THIRD PERSON", "Distance", "camera", nullptr},
    {"View", "THIRD PERSON", "Left / right", "camera shoulder", nullptr},
    {"View", "THIRD PERSON", "Down / up", "camera height", nullptr},
    {"View", "THIRD PERSON", "Hotkey", "key bind", nullptr},
    {"View", "VIEWMODEL", nullptr, "weapon gun arms hands position", nullptr},
    {"View", "VIEWMODEL", "Field of view", "fov gun", nullptr},
    {"View", "VIEWMODEL", "Left / right", "gun", nullptr},
    {"View", "VIEWMODEL", "Back / forward", "gun", nullptr},
    {"View", "VIEWMODEL", "Down / up", "gun", nullptr},
    {"View", "VIEWMODEL", "Show the back of the gun", nullptr, nullptr},
    {"View", "VIEWMODEL", "Back to the middle", "reset", nullptr},
    {"View", "DEPTH OF FIELD", nullptr, "dof blur", "Turn off"},
    {"View", "GAME'S HUD", nullptr, "interface screenshot ui", "Hide"},
    {"View", "GAME'S HUD", "Hotkey", "key bind hide", nullptr},
    {"View", "HUD COLORS", nullptr, "recolor interface ui rainbow", "Recolor"},
    {"View", "HUD COLORS", "One color for all of it", "hud recolor", "Recolor"},
    {"View", "HUD COLORS", "Color", "hud recolor", "Recolor"},
    {"View", "HUD PARTS", nullptr, "recolor interface ui", nullptr},
    {"View", "HUD PARTS", "Crosshair", "hud recolor game's own", "Recolor"},
    {"View", "HUD PARTS", "Compass", "hud recolor", "Recolor"},
    {"View", "HUD PARTS", "Health", "hud recolor bar", "Recolor"},
    {"View", "HUD PARTS", "Ammo and throwables", "hud recolor weapon", "Recolor"},
    {"View", "HUD PARTS", "Missions and messages", "hud recolor objective", "Recolor"},
    {"View", "HUD PARTS", "Pickups and rewards", "hud recolor loot money", "Recolor"},
    {"View", "HUD PARTS", "Button prompts", "hud recolor interaction", "Recolor"},
    {"View", "HUD PARTS", "Companions", "hud recolor guns for hire", "Recolor"},
    {"View", "HUD PARTS", "Weapon wheel", "hud recolor crafting", "Recolor"},
    {"View", "HUD PARTS", "Rest of the HUD", "recolor markers hints everything else", "Recolor"},
    {"View", "HUD PARTS", "Menus", "recolor game main pause menu text map", "Recolor"},
    {"View", "WATERMARK", nullptr, "fps clock name", nullptr},
    {"View", "SPEED", "Faster drawing", "performance fps optimize lag cost", nullptr},
    {"View", "SPEED", "Show the cost", "performance fps measure timer milliseconds", nullptr},
    {"View", "MENU", "Light mode", "original neverlose white bright dark", "Theme"},
    {"View", "MENU", "Light", "claudeware paper ink day night dark mode", "Theme"},
    {"View", "MENU", "Theme", "claudeware neverlose gamesense imgui original look style", nullptr},
    {"View", "MENU", "Hotkey", "key bind open menu", nullptr},
    {"View", "THEME COLORS", nullptr, "imgui customize custom style menu", nullptr},
    {"View", "THEME COLORS", "Title bar", "imgui theme customize menu color", nullptr},
    {"View", "THEME COLORS", "Title text", "imgui theme customize menu color", nullptr},
    {"View", "THEME COLORS", "Accent", "imgui theme customize menu color", nullptr},
    {"View", "THEME COLORS", "Lines", "imgui theme customize menu color", nullptr},
    {"View", "THEME COLORS", "Background", "imgui theme customize menu color", nullptr},
    {"View", "THEME COLORS", "Text", "imgui theme customize menu color", nullptr},
    {"View", "THEME COLORS", "Grey text", "imgui theme customize menu color", nullptr},
    {"View", "THEME COLORS", "Controls", "imgui theme customize menu color", nullptr},
    {"View", "THEME COLORS", "Controls, hovered", "imgui theme customize menu color", nullptr},
    {"View", "THEME COLORS", "Slider knobs", "imgui theme customize menu color", nullptr},
    {"View", "THEME COLORS", "Lists and popups", "imgui theme customize menu color", nullptr},
    {"View", "THEME COLORS", "Edges", "imgui theme customize menu color", nullptr},
    {"View", "THEME SHAPE", nullptr, "imgui customize custom style menu", nullptr},
    {"View", "THEME SHAPE", "Font", "imgui theme customize menu typeface", nullptr},
    {"View", "THEME SHAPE", "Text size", "imgui theme customize menu font", nullptr},
    {"View", "THEME SHAPE", "Size of everything", "imgui theme customize menu scale zoom", nullptr},
    {"View", "THEME SHAPE", "Opacity", "imgui theme customize menu transparent", nullptr},
    {"View", "THEME SHAPE", "Round corners", "imgui theme customize menu rounding", nullptr},
    {"View", "THEME SHAPE", "Edge of the window", "imgui theme customize menu border", nullptr},
    {"View", "THEME SHAPE", "Room between rows", "imgui theme customize menu spacing", nullptr},
    {"View", "THEME SHAPE", "Width of sliders", "imgui theme customize menu ", nullptr},
    {"View", "THEME SHAPE", "Width of the menu", "imgui theme customize menu window size", nullptr},
    {"View", "THEME SHAPE", "Height of the menu", "imgui theme customize menu window size", nullptr},
    {"View", "THEME SHAPE", "Reset the theme", "imgui theme customize menu default", nullptr},
    // Aim
    {"Aim", "AIMBOT", nullptr, "aim assist silent snap lock", "Mode"},
    {"Aim", "AIMBOT", "Mode", "silent snap off", nullptr},
    {"Aim", "AIMBOT", "Aim at", "head neck chest bone hitbox", nullptr},
    {"Aim", "AIMBOT", "While holding", "key bind", "Mode"},
    {"Aim", "AIMBOT", "Smoothing", "smooth", "Mode"},
    {"Aim", "AUTOSHOOT", nullptr, "triggerbot auto fire", nullptr},
    {"Aim", "MAGIC BULLET", nullptr, "through walls", nullptr},
    {"Aim", "KILL-AURA", nullptr, "killaura kill all", nullptr},
    {"Aim", "KILL-AURA", "Range", "distance radius", nullptr},
    {"Aim", "KILL-AURA", "Show range", "circle", nullptr},
    {"Aim", "KILL-AURA", "Color", "circle", nullptr},
    {"Aim", "KILL-AURA", "Thickness", "circle width", nullptr},
    {"Aim", "TARGETS", "Enemies", "hostile", nullptr},
    {"Aim", "TARGETS", "Friendlies", "allies civilians", nullptr},
    {"Aim", "TARGETS", "Animals", "wildlife", nullptr},
    {"Aim", "RANGE", "Field of view", "fov aimbot", nullptr},
    {"Aim", "RANGE", "Distance", "aimbot meters", nullptr},
    {"Aim", "RANGE", "Only visible", "wall check", nullptr},
    {"Aim", "AUTOWALL", nullptr, "wallbang penetration", nullptr},
    {"Aim", "AUTOWALL", "Damage left", "minimum mindamage", nullptr},
    {"Aim", "TEST DUMMY", nullptr, "npc practice", "Spawn"},
    {"Aim", "TEST DUMMY", "Distance", "spawn", nullptr},
    {"Aim", "TEST DUMMY", "Spawn", "dummy npc", nullptr},
    {"Aim", "CIRCLE", "Show field of view", "fov aimbot", nullptr},
    {"Aim", "CIRCLE", "Color", "fov", nullptr},
    {"Aim", "CIRCLE", "With a target", "color fov", nullptr},
    {"Aim", "CIRCLE", "Thickness", "fov width", nullptr},
    // Projectiles
    {"Projectiles", "PROJECTILES", nullptr, "manipulation bullets", nullptr},
    {"Projectiles", "PROJECTILES", "Bullets", nullptr, nullptr},
    {"Projectiles", "PROJECTILES", "Arrows and rockets", "bow launcher", nullptr},
    {"Projectiles", "PROJECTILES", "Throwables", "grenades knives", nullptr},
    {"Projectiles", "SPEED AND DROP", "Speed", "bullet projectile velocity", nullptr},
    {"Projectiles", "SPEED AND DROP", "Gravity", "bullet drop", nullptr},
    {"Projectiles", "SPEED AND DROP", "Starts to drop", "bullet gravity", nullptr},
    {"Projectiles", "SPEED AND DROP", "Straight for", "bullet", "Starts to drop"},
    {"Projectiles", "SPEED AND DROP", "Bullet range", "distance", nullptr},
    {"Projectiles", "SPEED AND DROP", "Back to normal", "reset", nullptr},
    {"Projectiles", "FLIGHT PATH", nullptr, "homing guided corkscrew wave zigzag drunk boomerang", "Path"},
    {"Projectiles", "FLIGHT PATH", "Path", "homing guided by view corkscrew wave zigzag drunk boomerang", nullptr},
    {"Projectiles", "FLIGHT PATH", "Width", nullptr, "Path"},
    {"Projectiles", "FLIGHT PATH", "Length", nullptr, "Path"},
    {"Projectiles", "FLIGHT PATH", "Turning circle", "homing", "Path"},
    {"Projectiles", "FLIGHT PATH", "Comes back after", "boomerang", "Path"},
    {"Projectiles", "BULLET HITS", "Bounces", "ricochet", nullptr},
    {"Projectiles", "BULLET HITS", "Through everything", "walls penetration", nullptr},
    {"Projectiles", "EVERYBODY ELSE", "Speed", "enemies bullets slow", nullptr},
    // Player
    {"Player", "BODY", "God mode", "invincible immortal health", nullptr},
    {"Player", "BODY", "No ragdoll", "stagger fall knock", nullptr},
    {"Player", "BODY", "Infinite stamina", "endurance sprint", nullptr},
    {"Player", "BODY", "Infinite oxygen", "breath dive water", nullptr},
    {"Player", "BODY", "Infinite buff duration", "drugs homeopathics", nullptr},
    {"Player", "BODY", "Super speed", "run fast speedhack", nullptr},
    {"Player", "BODY", "Speed", "run", "Super speed"},
    {"Player", "BODY", "Jump height", "super high jump", nullptr},
    {"Player", "BODY", "Height", "jump", "Jump height"},
    {"Player", "BODY", "Auto bunnyhop", "bhop jump", nullptr},
    {"Player", "ENEMIES", "One hit kill", "damage instant", nullptr},
    {"Player", "ENEMIES", "Stealth mode", "invisible undetected", nullptr},
    {"Player", "ENEMIES", "Jam enemies' weapons", nullptr, nullptr},
    {"Player", "WEAPONS", "Infinite ammo", "unlimited no reload", nullptr},
    {"Player", "WEAPONS", "No spread", "accuracy", nullptr},
    {"Player", "WEAPONS", "No recoil", "kick", nullptr},
    {"Player", "WEAPONS", "No overheat", "heat", nullptr},
    {"Player", "WEAPONS", "Infinite throwables", "unlimited grenades", nullptr},
    {"Player", "WEAPONS", "Rapid fire", "fast rate", nullptr},
    {"Player", "WEAPONS", "Rate", nullptr, "Rapid fire"},
    {"Player", "WEAPONS", "Shoot while sprinting", "run fire", nullptr},
    {"Player", "WEAPONS", "Hitscan bullets", "instant", nullptr},
    {"Player", "CAMERA", "No camera bob", "headbob shake", nullptr},
    {"Player", "CAMERA", "No camera sway", "idle breathing standing still", nullptr},
    {"Player", "CAMERA", "No weapon sway", "idle arms hands viewmodel gun standing still", nullptr},
    {"Player", "CAMERA", "No screen effects", "drugs bliss blood vignette", nullptr},
    {"Player", "VEHICLE", "Indestructible", "car god mode invincible", nullptr},
    // Travel
    {"Spawner", "OBJECTS", nullptr, "object spawn create list vehicle car plane helicopter boat animal npc weapon prop", nullptr},
    {"Spawner", "OBJECTS", "Kind", "category filter", nullptr},
    {"Spawner", "SPAWN", "Spawn where I look", "create place object", nullptr},
    {"Spawner", "SPAWN", "Spawn hotkey", "key bind", nullptr},
    {"Spawner", "SPAWN", "Farthest", "distance range", nullptr},
    {"Spawner", "SPAWN", "Height", "above ground", nullptr},
    {"Spawner", "SPAWN", "Turned", "rotate angle yaw", nullptr},
    {"Spawner", "SPAWNED", nullptr, "delete despawn", nullptr},
    {"Spawner", "SPAWNED", "Remove the last one", "delete undo despawn", nullptr},
    {"Spawner", "SPAWNED", "Remove what I look at", "delete despawn", nullptr},
    {"Spawner", "SPAWNED", "Remove all", "delete clear despawn", nullptr},
    {"Travel", "TELEPORT", "To the marker on the map", "waypoint tp warp", nullptr},
    {"Travel", "TELEPORT", "Where I look", "crosshair tp warp", nullptr},
    {"Travel", "TELEPORT", "Marker hotkey", "key bind", nullptr},
    {"Travel", "TELEPORT", "Look hotkey", "key bind", nullptr},
    {"Travel", "OBJECTIVES", nullptr, "mission quest teleport tp", nullptr},
    {"Travel", "OUTPOSTS", nullptr, "cult teleport tp", nullptr},
    {"Travel", "NOCLIP", nullptr, "fly ghost walls", nullptr},
    {"Travel", "NOCLIP", "Speed", "fly", nullptr},
    {"Travel", "NOCLIP", "Hotkey", "key bind", nullptr},
    {"Travel", "MAP", "Fast travel anywhere", "teleport", nullptr},
    {"Travel", "MAP", "Reveal the map", "fog of war uncover", nullptr},
    // Physics
    {"Physics", "GRAVITY", nullptr, "low moon fall", nullptr},
    {"Physics", "GRAVITY", "You", "player low", nullptr},
    {"Physics", "GRAVITY", "People and animals", "low", nullptr},
    {"Physics", "GRAVITY", "Things and vehicles", "low cars", nullptr},
    {"Physics", "WINGSUIT", "Infinite wingsuit", "elytra fly glide", nullptr},
    {"Physics", "WINGSUIT", "Climb by looking up", "fly", nullptr},
    {"Physics", "WINGSUIT", "Keeps at least", "speed", nullptr},
    {"Physics", "WINGSUIT", "Top speed", "maximum", nullptr},
    {"Physics", "WINGSUIT", "Sinking", "glide", nullptr},
    {"Physics", "WINGSUIT", "Speed from diving", nullptr, nullptr},
    {"Physics", "WINGSUIT", "Steepest angle", nullptr, nullptr},
    {"Physics", "WINGSUIT", "Turning", nullptr, nullptr},
    // Items
    {"Items", "MONEY AND PERKS", "Infinite money", "cash dollars", nullptr},
    {"Items", "MONEY AND PERKS", "Infinite perk points", "skills", nullptr},
    {"Items", "MONEY AND PERKS", "Unlock all shop items", "store weapons", nullptr},
    {"Items", "CRAFTING", "No crafting requirement", "free", nullptr},
    {"Items", "CRAFTING", "Infinite components", "materials", nullptr},
    {"Items", "CRAFTING", "Infinite homeopathics", "drugs potions", nullptr},
    {"Items", "TIME", "Slow motion", "slowmo time", nullptr},
    {"Items", "TIME", "Speed", "slow motion", "Slow motion"},
    {"Items", "TIME", "Add 30 seconds to the countdown", "timer mission", nullptr},
    {"Items", "FISHING", "Line won't break", "rod", nullptr},
    // Spinbot
    {"Spinbot", "SPINBOT YAW", nullptr, "spin anti-aim turn", "Mode"},
    {"Spinbot", "SPINBOT YAW", "Mode", "static jitter random backwards", nullptr},
    {"Spinbot", "SPINBOT YAW", "Angle", nullptr, "Mode"},
    {"Spinbot", "SPINBOT YAW", "Speed", nullptr, "Mode"},
    {"Spinbot", "SPINBOT YAW", "Width", "jitter", "Mode"},
    {"Spinbot", "SPINBOT PITCH", nullptr, "spin head anti-aim", "Mode"},
    {"Spinbot", "SPINBOT PITCH", "Mode", "head up down", nullptr},
    {"Spinbot", "SPINBOT PITCH", "Down / up", nullptr, "Mode"},
    {"Spinbot", "SPINBOT PITCH", "Speed", nullptr, "Mode"},
    {"Spinbot", "SPINBOT PITCH", "Width", nullptr, "Mode"},
    {"Spinbot", "OTHER MANIPULATION", nullptr, "tilt roll body lean", "Mode"},
    {"Spinbot", "OTHER MANIPULATION", "Mode", "tilt", nullptr},
    {"Spinbot", "OTHER MANIPULATION", "Angle", "tilt", "Mode"},
    {"Spinbot", "OTHER MANIPULATION", "Speed", "tilt", "Mode"},
    {"Spinbot", "OTHER MANIPULATION", "Width", "tilt", "Mode"},
    {"Spinbot", "OTHER MANIPULATION", "Around the middle", "tilt", "Mode"},
    {"Spinbot", "THIRD PERSON", nullptr, "camera", nullptr},
    // Configs
    {"Configs", "SAVE", "Save my colors", "config preset export", nullptr},
    {"Configs", "LOAD", nullptr, "config preset import share", nullptr},
    {"Configs", "LOAD", "World recolors", "config", nullptr},
    {"Configs", "LOAD", "Chams, ESP, tracers and crosshair colors", "config", nullptr},
    {"Configs", "LOAD", "Undo the last load", "config", nullptr},
    {"Configs", "LOAD", "Open the folder", "configs share", nullptr},
};
const int kFeatureCount = IM_ARRAYSIZE(kFeatures);

namespace {

bool g_open, g_focus, g_enter;
char g_text[64];
int g_chosen;  // among the results, for the arrow keys

std::string Letters(const char* text) {  // small ones and digits, with one space between words
    std::string out = " ";
    for (; text && *text; text++) {
        if (*text == '\'') continue;
        if (isalnum((unsigned char)*text)) out += char(tolower((unsigned char)*text));
        else if (out.back() != ' ') out += ' ';
    }
    return out;
}

std::string Together(const std::string& text) {
    std::string out;
    for (char c : text) if (c != ' ') out += c;
    return out;
}

std::string Name(const Feature& f) {
    if (f.row) return f.row;
    char title[64];
    ui::Sentence(f.card, title, sizeof(title));
    return title;
}

std::string Place(const Feature& f) {
    std::string out = f.page;
    if (f.row) {
        char title[64];
        ui::Sentence(f.card, title, sizeof(title));
        out += std::string("  >  ") + title;
        if (f.under) out += std::string("  >  ") + f.under;
    }
    return out;
}

// How well it fits, 0 is the best. Below 0 it doesn't.
int Fit(const Feature& f, const std::string& typed) {
    const std::string name = Letters(Name(f).c_str()), all = name + " " + Letters(f.words) + " " + Letters(Place(f).c_str());
    const std::string joined = Together(typed), start = " " + typed.substr(1);
    if (Together(name).compare(0, joined.size(), joined) == 0) return f.row ? 1 : 0;
    if (name.find(start) != std::string::npos) return 2;
    if (joined.size() > 2 && Together(name).find(joined) != std::string::npos) return 3;
    // Every word is somewhere, at the start of a word.
    int result = 4;
    for (size_t at = 0; at < typed.size();) {
        size_t end = typed.find(' ', at + 1);
        if (end == std::string::npos) end = typed.size();
        const std::string word = typed.substr(at, end - at);
        if (word.size() > 1) {
            if (all.find(word) == std::string::npos) result = -1;
            else if (result >= 0 && name.find(word) == std::string::npos) result = std::max(result, Letters(f.words).find(word) != std::string::npos ? 5 : 6);
        }
        if (result < 0) break;
        at = end;
    }
    if (result < 0 && joined.size() > 3 && Together(Letters(f.words)).find(joined) != std::string::npos) return 7;
    return result;
}

}  // namespace

bool Open() { return g_open; }

void Close() {
    g_open = false;
    g_text[0] = 0;
    g_chosen = 0;
}

bool Typed() { return g_open && Letters(g_text).size() > 1; }

void Button() {
    if (ui::IconButton("##search", ui::kSearch)) g_open = g_focus = true;
    ui::Tip("Search for a feature");
}

void Field() {
    const ImVec2 at = ImGui::GetWindowPos(), size = ImGui::GetWindowSize();
    const bool large = ui::Original();
    const bool page = ui::ClaudeWare();
    if (page) ImGui::PushFont(ui::Serif(), 25);
    const float pad = ui::Px(large ? 20 : 4), icon = ui::Px(24), high = ImGui::GetFontSize();
    ImDrawList* d = ImGui::GetWindowDrawList();
    if (page) d->AddRectFilled(ImVec2(at.x, at.y + size.y - 1), at + size, ui::palette.line);
    else if (!large) d->AddRectFilled(at, at + size, ui::palette.field, ui::Round(5));
    else d->AddRectFilled(at + ImVec2(1, 1), at + ImVec2(size.x - 1, size.y), ui::palette.field, ui::Px(9), ImDrawFlags_RoundCornersTopRight);
    d->AddRectFilled(ImVec2(at.x + 1, at.y + size.y - ui::Px(large ? 2 : 1)), at + size, ui::palette.accent);
    ui::DrawIcon(d, ui::kSearch, ImFloor(ImVec2(at.x + pad + icon / 2, at.y + size.y / 2)), ui::palette.accent);

    ImGui::SetCursorScreenPos(ImVec2(at.x + pad + icon + ui::Px(large ? 10 : 4), at.y));
    ImGui::SetNextItemWidth(size.x - pad * 2 - icon * 2 - ui::Px(large ? 20 : 8));
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(0, std::floor((size.y - high) / 2)));
    ImGui::PushStyleVar(ImGuiStyleVar_FrameBorderSize, 0);
    for (ImGuiCol c : {ImGuiCol_FrameBg, ImGuiCol_FrameBgHovered, ImGuiCol_FrameBgActive}) ImGui::PushStyleColor(c, 0);
    if (g_focus) ImGui::SetKeyboardFocusHere();
    g_focus = false;
    const std::string before = g_text;
    g_enter = ImGui::InputTextWithHint("##find", "Search for a feature, such as fov or recoil", g_text, sizeof(g_text), ImGuiInputTextFlags_EnterReturnsTrue);
    if (before != g_text) g_chosen = 0;
    ImGui::PopStyleColor(3);
    ImGui::PopStyleVar(2);
    if (page) ImGui::PopFont();
    ImGui::SetCursorScreenPos(ImFloor(ImVec2(at.x + size.x - pad - icon, at.y + (size.y - icon) / 2)));
    if (ui::IconButton("##close", ui::kClose) || ImGui::IsKeyPressed(ImGuiKey_Escape, false)) Close();
}

const Feature* Results(ui::Icon (*icon)(const char* page)) {
    static std::vector<const Feature*> found;
    static std::string of;
    const std::string typed = Letters(g_text);
    if (typed != of) {
        of = typed;
        std::string words = typed;
        while (words.size() > 1 && words.back() == ' ') words.pop_back();
        std::vector<std::pair<int, const Feature*>> fits;
        for (const Feature& f : kFeatures) {
            if (!ui::Standard() && !strncmp(f.card, "THEME ", 6)) continue;  // only there while that theme is on
            const int fit = Fit(f, words);
            if (fit >= 0) fits.push_back({fit, &f});
        }
        std::stable_sort(fits.begin(), fits.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
        found.clear();
        for (const auto& f : fits) found.push_back(f.second);
    }
    const int count = int(found.size());
    ui::Hint(count == 1 ? "1 feature" : count ? "%d features" : "Nothing found. Try another word for it.", count);
    ImGui::Dummy(ImVec2(0, ui::Px(2)));
    const int step = ImGui::IsKeyPressed(ImGuiKey_DownArrow) - ImGui::IsKeyPressed(ImGuiKey_UpArrow);
    g_chosen = std::max(0, std::min(g_chosen + step, count - 1));
    const Feature* picked = nullptr;
    const bool moved = ImGui::GetIO().MouseDelta.x != 0 || ImGui::GetIO().MouseDelta.y != 0;
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(0, ui::Px(2)));
    for (int i = 0; i < count; i++) {
        ImGui::PushID(i);
        if (ui::ResultRow(Name(*found[i]).c_str(), Place(*found[i]).c_str(), icon(found[i]->page), i == g_chosen)) picked = found[i];
        if (moved && ImGui::IsItemHovered()) g_chosen = i;
        if (step && i == g_chosen) ImGui::SetScrollHereY(0.5f);
        ImGui::PopID();
    }
    ImGui::PopStyleVar();
    if (g_enter && count) picked = found[g_chosen];
    if (picked) {
        ui::Point(picked->card, picked->row, picked->under);
        Close();
    }
    return picked;
}

}  // namespace search

# Saves the character of a .blend file as a GLB file that IceWare can use as player model.
#
# In Blender: open your .blend file, click "Scripting" at the top, then "Open", choose this file and press the play
# button. Your .blend file is not changed, everything happens to a copy.
#
# It also works without opening Blender: drop a .blend file on "Export for IceWare.bat".

import math
import os
import subprocess
import sys
import tempfile
import traceback

import bpy
import mathutils
import mathutils.kdtree

# Where the file is saved. Leave it empty to use the models folder of the game, or the folder of the .blend file if the
# game is not found. Example: FOLDER = r"D:\Games\Far Cry 5\bin\FarCry5Trainer\models"
FOLDER = r""

MOST_TRIANGLES = 1900000  # IceWare reads up to 2 million
MARK = "--iceware"


LOG = []


def say(text):
    LOG.append(text)
    print("IceWare: " + text, flush=True)


def note(text):
    """Only for the file last-export.txt, to find out what went wrong."""
    LOG.append("  " + text)


# ---------------------------------------------------------------- where the file goes

def game_folders():
    games = []
    try:
        import winreg
        for root in (r"SOFTWARE\WOW6432Node\Ubisoft\Launcher\Installs", r"SOFTWARE\Ubisoft\Launcher\Installs"):
            try:
                with winreg.OpenKey(winreg.HKEY_LOCAL_MACHINE, root) as key:
                    for i in range(winreg.QueryInfoKey(key)[0]):
                        with winreg.OpenKey(key, winreg.EnumKey(key, i)) as one:
                            games.append(winreg.QueryValueEx(one, "InstallDir")[0])
            except OSError:
                pass
    except ImportError:
        return []
    for drive in "CDEFGH":
        for place in (r"UPLAY", r"Ubisoft Game Launcher\games", r"Program Files (x86)\Ubisoft\Ubisoft Game Launcher\games",
                      r"Program Files (x86)\Steam\steamapps\common", r"SteamLibrary\steamapps\common", r"Games"):
            games.append(drive + ":\\" + place + "\\Far Cry 5")
    return games


def folder_for(beside):
    if FOLDER:
        os.makedirs(FOLDER, exist_ok=True)
        return FOLDER
    for game in game_folders():
        for part in ("bin", "bin_plus"):
            trainer = os.path.join(game, part, "FarCry5Trainer")
            if os.path.isdir(trainer):
                models = os.path.join(trainer, "models")
                os.makedirs(models, exist_ok=True)
                return models
    return beside


# ---------------------------------------------------------------- which objects are the character

def box_of(o):
    points = [o.matrix_world @ mathutils.Vector(c) for c in o.bound_box]
    return [min(p[i] for p in points) for i in range(3)], [max(p[i] for p in points) for i in range(3)]


def skeleton_of(o):
    for m in o.modifiers:
        if m.type == "ARMATURE" and m.object:
            return m.object
    while o.parent:
        o = o.parent
        if o.type == "ARMATURE":
            return o
    return None


HAIR = ("hair", "scalp", "brow", "lash", "beard", "wimper", "haar", "ponytail", "bangs")


def is_hair(o):
    names = [o.name, o.data.name if o.data else ""] + [s.material.name for s in o.material_slots if s.material]
    return any(word in name.lower() for name in names for word in HAIR)


def show_hair():
    """Hair is often hidden while somebody works on a model, but is there in a finished picture."""
    for layer in every_layer(bpy.context.view_layer.layer_collection):
        if not layer.exclude and not layer.collection.hide_render and any(w in layer.name.lower() for w in HAIR):
            layer.hide_viewport = layer.collection.hide_viewport = False
    for o in bpy.context.view_layer.objects:
        if o.type in {"MESH", "CURVE", "CURVES"} and is_hair(o) and not o.hide_render and not o.visible_get():
            o.hide_viewport = False
            o.hide_set(False)
            say("Showing hidden hair: " + o.name)
        if o.type == "MESH" and not o.hide_render:
            for m in o.modifiers:
                if m.type == "PARTICLE_SYSTEM" and m.show_render and m.particle_system.settings.type == "HAIR":
                    m.show_viewport = True
    bpy.context.view_layer.update()


def every_layer(layer):
    yield layer
    for child in layer.children:
        yield from every_layer(child)


def pick():
    """The objects to export, and the skeleton if there is one."""
    shown = [o for o in bpy.context.view_layer.objects if o.type in {"MESH", "CURVE", "SURFACE", "META", "CURVES"} and o.visible_get() and not o.hide_render]
    solid = []
    for o in shown:
        low, high = box_of(o)
        size = sorted(high[i] - low[i] for i in range(3))
        if size[2] <= 0 or (o.type == "MESH" and not o.data.polygons and not o.modifiers):
            continue
        solid.append((o, low, high, size))
    sizes = {}
    for o, low, high, size in solid:
        bones = skeleton_of(o)
        if bones and o.type == "MESH":
            sizes[bones] = sizes.get(bones, 0) + len(o.data.vertices)
    if sizes:
        bones = max(sizes, key=sizes.get)
        own = [x for x in solid if skeleton_of(x[0]) == bones]
        low = [min(x[1][i] for x in own) for i in range(3)]
        high = [max(x[2][i] for x in own) for i in range(3)]
        chosen = [x[0] for x in own]
        # Eyes or hair are sometimes only placed there and do not hang on the skeleton, or on one of their own.
        for o, a, b, size in solid:
            if o in chosen:
                continue
            room = 0.4 if is_hair(o) or o.type == "CURVES" else 0.05
            if (skeleton_of(o) is None or is_hair(o)) and all(a[i] > low[i] - room * (high[i] - low[i]) and b[i] < high[i] + room * (high[i] - low[i]) for i in range(3)):
                chosen.append(o)
        return chosen, bones
    # Without a skeleton: everything but floors and walls, which are flat and large.
    tall = max((x[3][2] for x in solid), default=0)
    return [o for o, a, b, size in solid if not (size[0] < 0.01 * size[2] and size[1] > 0.3 * tall and len(solid) > 1)], None


# ---------------------------------------------------------------- hair that is made of single strands

MOST_STRANDS = 24000
POINTS = 7  # along each strand


def particle_strands(o, graph):
    """Of the older kind of hair, for each of its systems: the material and the strands in the space of the world."""
    out = []
    one = o.evaluated_get(graph)
    for i, system in enumerate(getattr(one, "particle_systems", [])):
        settings = system.settings
        if settings.type != "HAIR" or settings.render_type not in {"PATH", "LINE"}:
            continue
        shown = [m for m in one.modifiers if m.type == "PARTICLE_SYSTEM" and m.particle_system and m.particle_system.name == system.name]
        if shown and not shown[0].show_viewport:
            continue
        parents, children = len(system.particles), len(system.child_particles)
        numbers = range(0 if settings.use_parent_particles or not children else parents, parents + children)
        numbers = numbers[::max(1, len(numbers) // MOST_STRANDS)]
        steps = 2 ** settings.display_step
        strands = []
        for n in numbers:
            points = [system.co_hair(object=one, particle_no=n, step=k * steps // (POINTS - 1)) for k in range(POINTS)]
            points = [p.copy() for p in points if p.length > 1e-9]
            if len(points) > 1:
                strands.append(points)
        slot = o.material_slots[settings.material - 1] if 0 < settings.material <= len(o.material_slots) else None
        out.append((slot.material if slot else None, strands))
        note("particle hair %s: %d strands of %d" % (system.name, len(strands), parents + children))
    return out


def curve_strands(graph):
    """Of the newer kind of hair, by the name of its object. Modifiers can also make it out of a mesh."""
    out = {}
    for item in graph.object_instances:
        o = item.object
        if o.type != "CURVES":
            continue
        owner = item.parent if item.is_instance and item.parent else o
        curves = o.data
        flat = [0.0] * (len(curves.points) * 3)
        curves.points.foreach_get("position", flat)
        every = max(1, len(curves.curves) // MOST_STRANDS)
        place = item.matrix_world.copy()
        strands = []
        for c in range(0, len(curves.curves), every):
            first, count = curves.curves[c].first_point_index, curves.curves[c].points_length
            if count < 2:
                continue
            picked = sorted({first + k * (count - 1) // (POINTS - 1) for k in range(POINTS)})
            strands.append([place @ mathutils.Vector(flat[3 * p:3 * p + 3]) for p in picked])
        material = next((m for m in curves.materials if m), None)
        out.setdefault(owner.original.name, []).append((material.original if material else None, strands))
        note("curve hair %s: %d strands of %d" % (owner.name, len(strands), len(curves.curves)))
    return out


def ribbons(name, material, strands, tall):
    """A mesh with a thin strip for each strand. Every second one stands upright, so that they show from all sides."""
    width = tall * 0.0006 * max(1, 20000 / max(len(strands), 1)) ** 0.5
    points, faces, roots = [], [], []
    for n, strand in enumerate(strands):
        along = strand[-1] - strand[0]
        side = along.cross(mathutils.Vector((0, 0, 1) if n % 2 else (0.7, 0.7, 0.1)))
        if side.length < 1e-9:
            side = mathutils.Vector((1, 0, 0))
        side = side.normalized() * width
        for k, p in enumerate(strand):
            thin = 1 - 0.7 * k / (len(strand) - 1)
            first = len(points)
            points += [p - side * thin, p + side * thin]
            roots += [strand[0]] * 2
            if k:
                faces.append((first - 2, first - 1, first + 1, first))
    mesh = bpy.data.meshes.new(name)
    mesh.from_pydata(points, [], faces)
    if material:
        mesh.materials.append(material)
    o = bpy.data.objects.new(name, mesh)
    bpy.context.scene.collection.objects.link(o)
    return o, roots


def hang_on(hair, roots, body, bones):
    """Moves each strand like the place of the body where it grows."""
    tree = mathutils.kdtree.KDTree(len(body.data.vertices))
    for v in body.data.vertices:
        tree.insert(body.matrix_world @ v.co, v.index)
    tree.balance()
    names = [g.name for g in body.vertex_groups]
    known, before, near = {}, None, 0
    for i, root in enumerate(roots):
        if root is not before:
            near, before = tree.find(root)[1], root
        for g in body.data.vertices[near].groups:
            if g.weight > 0.05 and g.group < len(names):
                known.setdefault((names[g.group], round(g.weight, 2)), []).append(i)
    for (name, weight), numbers in known.items():
        group = hair.vertex_groups.get(name) or hair.vertex_groups.new(name=name)
        group.add(numbers, weight, "ADD")
    hair.parent = bones
    hair.matrix_parent_inverse = bones.matrix_world.inverted()
    hair.modifiers.new("Armature", "ARMATURE").object = bones


def make_hair(objects, bones):
    """Turns strands into strips, as the exporter leaves strands out."""
    if bones:
        bones.data.pose_position = "REST"
        bpy.context.view_layer.update()
    graph = bpy.context.evaluated_depsgraph_get()
    found = []
    for o in objects:
        if o.type == "MESH":
            found += [(o, m, s) for m, s in particle_strands(o, graph) if s]
    names = {o.name for o in objects}
    for name, groups in curve_strands(graph).items():
        if name in names:
            found += [(bpy.data.objects[name], m, s) for m, s in groups if s]
    if not found:
        return objects
    meshes = [o for o in objects if o.type == "MESH" and o.data.vertices]
    tall = max((max(b[i] - a[i] for i in range(3)) for a, b in (box_of(o) for o in meshes)), default=1)
    made = []
    for n, (o, material, strands) in enumerate(found):
        hair, roots = ribbons("IceWare hair %d" % n, material, strands, tall)
        body = o if o.type == "MESH" and o.vertex_groups else o.parent if o.parent and o.parent.type == "MESH" and o.parent.vertex_groups else None
        if not body:
            body = max((m for m in meshes if m.vertex_groups), key=lambda m: len(m.data.vertices), default=None)
        if bones and body:
            hang_on(hair, roots, body, bones)
        made.append(hair)
        say("Hair of %s: %d strands." % (o.name, len(strands)))
    for o in objects:  # what the strands grow on stays, without them
        for m in [m for m in o.modifiers if m.type == "PARTICLE_SYSTEM"]:
            o.modifiers.remove(m)
    bpy.context.view_layer.update()
    return [o for o in objects if o.type != "CURVES"] + made


# ---------------------------------------------------------------- materials

NOT_COLOR = ("normal", "nrm", "_nor", "rough", "metal", "bump", "disp", "height", "_ao", "occlusion", "spec", "gloss", "mask", "emis", "opacity", "_sss")
KNOWN_INPUTS = ("Base Color", "Color", "Diffuse Color")
HAIR_NODES = {"BSDF_HAIR_PRINCIPLED", "BSDF_HAIR"}


def pictures_before(socket, seen):
    """All image nodes that lead to a socket, the nearest first."""
    found, now = [], [socket]
    while now:
        after = []
        for s in now:
            for link in s.links:
                node = link.from_node
                key = (node.id_data.name, node.name)
                if key in seen:
                    continue
                seen.add(key)
                if node.type == "TEX_IMAGE" and node.image:
                    found.append(node)
                elif node.type == "GROUP" and node.node_tree:
                    for inner in node.node_tree.nodes:
                        if inner.type == "GROUP_OUTPUT":
                            after += list(inner.inputs)
                after += list(node.inputs)
        now = after
    return found


def color_like(node):
    name = (node.image.name + " " + os.path.basename(node.image.filepath)).lower()
    return not any(word in name for word in NOT_COLOR) and node.image.colorspace_settings.name.lower() not in {"non-color", "raw"}


def hair_color(node):
    """Hair can be colored by its pigments instead of a color."""
    if getattr(node, "parametrization", "") != "MELANIN" or "Melanin" not in node.inputs:
        return None
    much, red = node.inputs["Melanin"].default_value, node.inputs["Melanin Redness"].default_value
    much = -math.log(max(1 - much, 0.0001))
    dark, warm = much * (1 - red), much * red
    # How much light comes back out of hair, with the numbers that Blender uses.
    left = [math.exp(-(dark * a + warm * b) ** 0.5 * 4) for a, b in ((0.506, 0.343), (0.841, 0.733), (1.653, 1.924))]
    return tuple(max(0.01, c) for c in left) + (1,)


def simplify(material):
    """The exporter only understands a picture that goes straight into a Principled BSDF, so make that of whatever is there."""
    tree = material.node_tree
    if not tree:
        return None
    surface = [n for n in tree.nodes if n.type in {"BSDF_PRINCIPLED", "BSDF_DIFFUSE", "EMISSION", "BSDF_TOON", "BSDF_GLOSSY", "SUBSURFACE_SCATTERING"} | HAIR_NODES]
    surface.sort(key=lambda n: (n.type != "BSDF_PRINCIPLED", not any(s.is_linked for s in n.inputs)))
    main = surface[0] if surface else None
    color, picture, alpha, pictures = (0.8, 0.8, 0.8, 1), None, False, []
    if main:
        socket = next((main.inputs[n] for n in KNOWN_INPUTS if n in main.inputs), None)
        if socket:
            color = tuple(socket.default_value)
            pictures = pictures_before(socket, set())
            picture = next((p for p in pictures if color_like(p)), None)
        if main.type in HAIR_NODES:
            color = hair_color(main) or color
        if "Alpha" in main.inputs:
            alpha = main.inputs["Alpha"].is_linked
    if not picture:
        ends = [n for n in tree.nodes if n.type == "OUTPUT_MATERIAL"]
        pictures = [p for n in ends for p in pictures_before(n.inputs[0], set())]
        picture = next((p for p in pictures if color_like(p)), None)
    if picture and any(n.type == "BSDF_TRANSPARENT" for n in tree.nodes):
        alpha = True
    image = picture.image if picture else None
    note("material %s: %s, picture %s of %s, alpha %s" % (material.name, main.type if main else "nothing known", image.name if image else None, [p.image.name for p in pictures], alpha))
    layer = None
    if picture:
        for link in picture.inputs[0].links:
            node = link.from_node
            while node.type == "MAPPING" and node.inputs[0].links:
                node = node.inputs[0].links[0].from_node
            if node.type == "UVMAP":
                layer = node.uv_map or None
    rough = main.inputs["Roughness"].default_value if main and "Roughness" in main.inputs else 0.6
    tree.nodes.clear()
    out, simple = tree.nodes.new("ShaderNodeOutputMaterial"), tree.nodes.new("ShaderNodeBsdfPrincipled")
    tree.links.new(simple.outputs[0], out.inputs[0])
    simple.inputs["Roughness"].default_value = rough
    simple.inputs["Base Color"].default_value = color
    if image:
        node = tree.nodes.new("ShaderNodeTexImage")
        node.image = image
        tree.links.new(node.outputs["Color"], simple.inputs["Base Color"])
        if alpha:
            tree.links.new(node.outputs["Alpha"], simple.inputs["Alpha"])
    return image, layer


def one_layer(o, used):
    """Each material can use another set of texture coordinates, but there is only room for one. So they are put together."""
    mesh = o.data
    layers = mesh.uv_layers
    if not len(layers) or not mesh.polygons:
        return
    usual = next((l.name for l in layers if l.active_render), layers[0].name)
    names = []
    for slot in o.material_slots:
        wanted = used.get(slot.material.name) if slot.material else None
        names.append(wanted[1] if wanted and wanted[1] and wanted[1] in layers else usual)
    note("%s: sets of coordinates %s, used %s" % (o.name, [l.name for l in layers], names))
    if len(layers) < 2:
        return
    count = len(mesh.loops)
    flat = {}
    for name in {usual, *names}:
        flat[name] = [0.0] * (count * 2)
        layers[name].data.foreach_get("uv", flat[name])
    whole = list(flat[usual])
    for p in mesh.polygons:
        name = names[p.material_index] if p.material_index < len(names) else usual
        if name != usual:
            a, b = 2 * p.loop_start, 2 * (p.loop_start + p.loop_total)
            whole[a:b] = flat[name][a:b]
    for other in [l.name for l in layers if l.name != usual]:
        layers.remove(layers[other])
    layers[0].data.foreach_set("uv", whole)
    layers[0].active_render = True


def find_pictures(folder):
    """Pictures whose path is wrong are looked for around the .blend file."""
    lost = [i for i in bpy.data.images if i.source == "FILE" and not i.packed_file and i.filepath and not os.path.isfile(bpy.path.abspath(i.filepath, library=i.library))]
    if not lost:
        return
    near = {}
    for start in (folder, os.path.join(os.path.dirname(folder), "textures")):
        for at, dirs, files in os.walk(start):
            if at[len(start):].count(os.sep) > 3 or len(near) > 20000:
                dirs.clear()
            for f in files:
                if f.lower().endswith((".png", ".jpg", ".jpeg", ".tga", ".tif", ".tiff", ".bmp", ".webp", ".exr", ".dds")):
                    near.setdefault(f.lower(), os.path.join(at, f))
                    near.setdefault("*" + os.path.splitext(f)[0].lower(), os.path.join(at, f))
    for image in lost:
        name = image.filepath.replace("\\", "/").split("/")[-1].lower()
        there = near.get(name) or near.get("*" + os.path.splitext(name)[0])
        if there:
            image.filepath = there
            image.reload()
        else:
            say("A texture is missing: " + name + ". Put it beside the .blend file and run this again.")


# ---------------------------------------------------------------- the export

def triangles_of(objects):
    graph = bpy.context.evaluated_depsgraph_get()
    count = 0
    for o in objects:
        one = o.evaluated_get(graph)
        mesh = one.to_mesh()
        if mesh:
            count += sum(len(p.vertices) - 2 for p in mesh.polygons)
            one.to_mesh_clear()
    return count


def lighten(objects):
    """Takes smoothing down until IceWare can read it, and thins it out if that is not enough."""
    for o in objects:
        for m in o.modifiers:
            if m.type == "SUBSURF":
                m.levels = min(m.levels, 1)
            elif m.type == "MULTIRES":
                m.levels = min(m.levels, 2)
    bpy.context.view_layer.update()
    count = triangles_of(objects)
    if count > MOST_TRIANGLES:
        for o in objects:
            if o.type == "MESH":
                o.modifiers.new("IceWare", "DECIMATE").ratio = 0.9 * MOST_TRIANGLES / count
        bpy.context.view_layer.update()


def export(target, folder):
    if bpy.context.object and bpy.context.object.mode != "OBJECT":
        bpy.ops.object.mode_set(mode="OBJECT")
    show_hair()
    for o in bpy.context.view_layer.objects:
        note("%s %s, shown %s, in pictures %s, parent %s, materials %s, modifiers %s" % (o.type, o.name, o.visible_get(), not o.hide_render, o.parent.name if o.parent else None,
             [s.material.name for s in o.material_slots if s.material], [m.type + ("" if m.show_viewport else " (off)") for m in o.modifiers]))
    objects, bones = pick()
    if not objects:
        say("FAILED: there is no visible model in this file. Is it hidden?")
        return False
    note("chosen: " + ", ".join(o.name for o in objects))
    find_pictures(folder)
    objects = make_hair(objects, bones)
    used = {}
    for o in objects:
        for slot in o.material_slots:
            m = slot.material
            if m and m.name not in used:
                used[m.name] = simplify(m)
    done = set()
    for o in objects:
        if o.type == "MESH" and o.data.name not in done:
            done.add(o.data.name)
            one_layer(o, used)
    count = triangles_of(objects)
    if count > MOST_TRIANGLES:
        say("This model is very detailed (%d triangles), so it is made simpler." % count)
        lighten(objects)
    for o in bpy.context.view_layer.objects:
        o.select_set(False)
    if bones:
        bones.hide_set(False)
        bones.hide_viewport = False
        bones.data.pose_position = "REST"
    for o in objects + ([bones] if bones else []):
        o.hide_select = False
        o.select_set(True)
    bpy.context.view_layer.objects.active = objects[0]
    bpy.context.view_layer.update()

    wanted = {"filepath": target, "export_format": "GLB", "use_selection": True, "export_apply": True, "export_animations": False,
              "export_morph": False, "export_skins": True, "export_yup": True, "export_cameras": False, "export_lights": False, "export_extras": False,
              "export_draco_mesh_compression_enable": False, "export_meshopt_compression_enable": False, "export_image_format": "AUTO", "export_def_bones": False}
    known = bpy.ops.export_scene.gltf.get_rna_type().properties  # not every Blender has all of them
    if "FINISHED" not in bpy.ops.export_scene.gltf(**{k: v for k, v in wanted.items() if k in known}):
        say("FAILED: Blender could not export it.")
        return False
    pictures = {r[0].name for r in used.values() if r and r[0]}
    say("%d objects, %s, %d textures." % (len(objects), "with a skeleton" if bones else "no skeleton (IceWare makes one)", len(pictures)))
    say("DONE: " + target)
    return True


def name_of(path):
    name = os.path.splitext(os.path.basename(path))[0] or "model"
    return "".join(c for c in name if c not in '<>:"/\\|?*') + ".glb"


def in_background():
    """Works on the file that this Blender was started with."""
    rest = sys.argv[sys.argv.index(MARK) + 1:]
    file = rest[0] if rest else bpy.data.filepath
    folder = os.path.dirname(os.path.abspath(file))
    target = os.path.join(folder_for(folder), name_of(file))
    try:
        return export(target, folder)
    except Exception as error:
        say("FAILED: %s" % error)
        LOG.append(traceback.format_exc())
        return False
    finally:
        try:
            with open(os.path.join(os.path.dirname(target), "last-export.txt"), "w", encoding="utf-8") as f:
                f.write("Blender %s\n" % bpy.app.version_string + "\n".join(LOG) + "\n")
        except OSError:
            pass


def show(lines, icon):
    def draw(self, context):
        for line in lines:
            self.layout.label(text=line)
    bpy.context.window_manager.popup_menu(draw, title="IceWare", icon=icon)


def in_window():
    """Lets a second Blender work on a copy, so that nothing changes in the open file."""
    file = bpy.data.filepath
    if not file:
        show(["Open your .blend file first, then run this again."], "ERROR")
        return
    with tempfile.TemporaryDirectory() as temp:
        copy = os.path.join(temp, "copy.blend")
        bpy.ops.wm.save_as_mainfile(filepath=copy, copy=True)
        script = os.path.join(temp, "export.py")
        text = getattr(bpy.context.space_data, "text", None)  # the one in the editor, with the changes made there
        with open(script, "w", encoding="utf-8") as f:
            f.write(text.as_string() if text and MARK in text.as_string() else open(os.path.abspath(__file__), encoding="utf-8").read())
        done = subprocess.run([bpy.app.binary_path, "--background", copy, "--python", script, "--", MARK, file],
                              stdout=subprocess.PIPE, stderr=subprocess.STDOUT, encoding="utf-8", errors="replace")
    lines = [l[len("IceWare: "):] for l in done.stdout.splitlines() if l.startswith("IceWare: ")]
    good = any(l.startswith("DONE") for l in lines)
    print(done.stdout)
    show(lines if good else (lines or ["It did not work."]) + done.stdout.strip().splitlines()[-3:], "CHECKMARK" if good else "ERROR")


if MARK in sys.argv:
    if not in_background():
        sys.exit(1)
elif bpy.app.background:
    say("Start it with " + MARK)
else:
    in_window()

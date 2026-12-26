# Saves the character of a .blend file as a GLB file that IceWare can use as player model.
#
# In Blender: open your .blend file, click "Scripting" at the top, then "Open", choose this file and press the play
# button. Your .blend file is not changed, everything happens to a copy.
#
# It also works without opening Blender: drop a .blend file on "Export for IceWare.bat".

import math
import os
import re
import subprocess
import sys
import tempfile
import time
import traceback

import bmesh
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


def wanted(o):
    """What can be seen in the window. Some of it can be switched off for finished pictures, which is usual for helpers. But
    something with a material that hangs on a skeleton, or hair, was only forgotten there."""
    if o.type not in {"MESH", "CURVE", "SURFACE", "META", "CURVES"} or not o.visible_get():
        return False
    return not o.hide_render or (o.display_type in {"SOLID", "TEXTURED"} and any(s.material for s in o.material_slots) and (is_hair(o) or skeleton_of(o) is not None))


def pick():
    """The objects to export, and the skeleton if there is one."""
    shown = [o for o in bpy.context.view_layer.objects if wanted(o)]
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


def color_like(node, others=()):
    """Whether a picture looks like one of colors, by its name. A word that other pictures of the material have at the same
    place is a part of the model's name: in Gloss_Head_CL and Gloss_Head_N it is not about gloss."""
    if node.image.colorspace_settings.name.lower() in {"non-color", "raw"}:
        return False

    def parts(image):
        return re.split(r"[_\-. ]+", os.path.splitext(re.sub(r"\.\d{3}$", "", image.name.lower()))[0])
    mine = parts(node.image)
    same = 0
    for other in {o.image for o in others if o.image != node.image}:
        both = 0
        for a, b in zip(mine, parts(other)):
            if a != b:
                break
            both += 1
        same = max(same, both)
    name = "_" + "_".join(mine[same:] if same < len(mine) else mine)
    return not any(word in name for word in NOT_COLOR)


# What the sockets of a group are called that take the color of a material, the best first.
COLOR_SOCKETS = ("base color", "basecolor", "albedo", "litdiffuse", "lit diffuse", "diffuse", "main tex", "maintex", "color")
OTHER_SOCKETS = ("shad", "emis", "spec", "rim", "outline", "line", "normal", "tint", "mask", "sss", "subsurface", "ssc", "coat", "sheen")
PASSED_ON = {"HUE_SAT": "Color", "GAMMA": "Color", "BRIGHTCONTRAST": "Color", "CURVE_RGB": "Color", "INVERT": "Color", "REROUTE": None}


def outside(link, groups):
    """Where a value comes from: the node, its socket and the groups around it. Goes into groups and out of them."""
    node, socket = link.from_node, link.from_socket
    if node.type == "GROUP_INPUT" and groups:
        inner = next((i for i, o in enumerate(node.outputs) if o == socket), 0)
        return groups[-1].inputs[inner], groups[:-1]
    if node.type == "GROUP" and node.node_tree:
        end = next((n for n in node.node_tree.nodes if n.type == "GROUP_OUTPUT" and n.is_active_output), None)
        which = next((i for i, o in enumerate(node.outputs) if o == socket), 0)
        if end and which < len(end.inputs):
            return end.inputs[which], groups + (node,)
    return None, groups


HOLDER = [None]  # the object whose material is looked at


def of_object(node):
    """A setting that the material reads from its object, for example which one of several outfits to show."""
    kind, name = getattr(node, "attribute_type", ""), node.attribute_name
    o = HOLDER[0]
    if kind in {"OBJECT", "INSTANCER"}:
        places = [o, o.data if o else None]
    elif kind == "VIEW_LAYER":
        places = [bpy.context.view_layer, bpy.context.scene, bpy.context.scene.world]
    else:
        return None
    for place in places:
        if not place:
            continue
        for path in (name, '["%s"]' % name.replace('"', '\\"')):
            try:
                return float(place.path_resolve(path))
            except (ValueError, TypeError):
                pass
    return 0.0  # as Blender does


def chosen_input(node, groups):
    """Of a switch with several inputs: the one that it lets through, or None."""
    socket = node.inputs[0]
    for _ in range(20):
        if not socket.links:
            break
        if socket.links[0].from_node.type == "REROUTE":
            socket = socket.links[0].from_node.inputs[0]
            continue
        inner, groups = outside(socket.links[0], groups)
        if not inner:
            return None
        socket = inner
    value = getattr(socket, "default_value", None)
    if isinstance(value, str):
        return next((i for i in node.inputs[1:] if i.name == value), None)
    return next((i for i in node.inputs[1:] if i.name == str(value)), None)


def number(socket, groups, depth=0):
    """What a socket is worth, or None when that is not the same everywhere on the model."""
    if not socket.links:
        value = getattr(socket, "default_value", None)
        return float(value) if isinstance(value, (int, float)) else None
    node = socket.links[0].from_node
    if depth > 40:
        return None
    if node.type == "VALUE":
        return float(node.outputs[0].default_value)
    if node.type == "REROUTE":
        return number(node.inputs[0], groups, depth + 1)
    if node.type == "ATTRIBUTE":
        return of_object(node)
    if node.type == "CLAMP":
        return number(node.inputs[0], groups, depth + 1)
    if node.type == "MIX" and node.data_type == "FLOAT":
        much, a, b = [number(i, groups, depth + 1) for i in node.inputs if i.enabled][:3]
        return None if None in (much, a, b) else a + (b - a) * much
    if node.type == "MATH":
        values = [number(i, groups, depth + 1) for i in node.inputs if i.enabled]
        if None in values or not values:
            return None
        a, b = values[0], values[1] if len(values) > 1 else 0
        done = {"ADD": a + b, "SUBTRACT": a - b, "MULTIPLY": a * b, "DIVIDE": a / b if b else 0, "GREATER_THAN": float(a > b),
                "LESS_THAN": float(a < b), "MINIMUM": min(a, b), "MAXIMUM": max(a, b), "ROUND": math.floor(a + 0.5), "FLOOR": math.floor(a), "CEIL": math.ceil(a),
                "COMPARE": float(abs(a - b) <= max(values[2], 1e-5)) if len(values) > 2 else None}.get(node.operation)
        return None if done is None else min(max(done, 0), 1) if node.use_clamp else done
    inner, around = outside(socket.links[0], groups)
    return number(inner, around, depth + 1) if inner else None


def by_name(node):
    """The input of a group that takes the color, if its name tells."""
    named = [i for i in node.inputs if i.type in {"RGBA", "VECTOR"} and i.links and not any(w in i.name.lower() for w in OTHER_SOCKETS)]
    for word in COLOR_SOCKETS:
        for i in named:
            if word in i.name.lower():
                return i
    return None


def color_of(socket, groups, others, depth=0):
    """Follows the color of a material back to (picture, color). Both are None when it can't be told."""
    if not socket.links:
        value = getattr(socket, "default_value", None)
        return None, tuple(value) if socket.type == "RGBA" else None
    node = socket.links[0].from_node
    if depth > 60:
        return None, None

    def go(s, g=groups):
        return color_of(s, g, others, depth + 1)
    if node.type in {"MENU_SWITCH", "INDEX_SWITCH"}:
        through = chosen_input(node, groups)
        return go(through) if through else next((f for f in (go(i) for i in node.inputs[1:] if i.links) if f[0]), (None, None))
    if node.type == "TEX_IMAGE":
        good = node.image and node.outputs[0] == socket.links[0].from_socket and color_like(node, others)
        return (node if good else None), None
    if node.type == "RGB":
        return None, tuple(node.outputs[0].default_value)
    if node.type in PASSED_ON:
        return go(node.inputs[PASSED_ON[node.type]] if PASSED_ON[node.type] else node.inputs[0])
    if node.type in {"MIX", "MIX_RGB"}:
        usable = [i for i in node.inputs if i.enabled]
        if len(usable) < 3:
            return None, None
        much, usable = number(usable[0], groups), usable[-2:]
        plain = node.blend_type == "MIX"
        first = go(usable[0])
        if much is not None and much < 0.02:
            return first
        second = go(usable[1])
        if plain and much is not None and much > 0.98:
            return second
        if first[0] or second[0]:
            better = second if not first[0] or (plain and second[0] and much is not None and much > 0.5) else first
            return better
        if plain and first[1] and second[1]:
            m = 0.5 if much is None else much
            return None, tuple(a + (b - a) * m for a, b in zip(first[1], second[1]))
        return None, None
    if node.type == "GROUP":
        named = by_name(node)
        found = go(named) if named else (None, None)
        if found[0]:
            return found
    inner, around = outside(socket.links[0], groups)
    return go(inner, around) if inner else (None, None)


def color_of_surface(socket, groups, others, depth=0):
    """The same from the end of a material, through what mixes or changes its surfaces."""
    if not socket.links or depth > 60:
        return None, None
    node = socket.links[0].from_node

    def go(s, g=groups):
        return color_of_surface(s, g, others, depth + 1)
    if node.type == "REROUTE":
        return go(node.inputs[0])
    if node.type == "GROUP_INPUT":
        inner, around = outside(socket.links[0], groups)
        return go(inner, around) if inner else (None, None)
    if node.type in {"MENU_SWITCH", "INDEX_SWITCH"}:
        through = chosen_input(node, groups)
        return go(through) if through else (None, None)
    if node.type in {"MIX_SHADER", "ADD_SHADER"}:
        usable = [i for i in node.inputs if i.type == "SHADER"]
        much = number(node.inputs[0], groups) if node.type == "MIX_SHADER" else None
        if much is not None and much > 0.5:
            usable.reverse()
        tried = [go(i) for i in usable[:1 if much is not None and not 0.02 < much < 0.98 else 2]]
        return next((t for t in tried if t[0]), next((t for t in tried if t[1]), (None, None)))
    named = next((node.inputs[n] for n in KNOWN_INPUTS if n in node.inputs), None)
    if node.type != "GROUP":
        return color_of(named, groups, others) if named and node.type not in {"BSDF_TRANSPARENT", "BSDF_GLOSSY", "BSDF_GLASS"} | HAIR_NODES else (None, None)
    before = next((i for i in node.inputs if i.type == "SHADER" and i.links), None)  # it changes another surface
    named = by_name(node)
    if named and not before:
        found = color_of(named, groups, others)
        if found[0] or found[1]:
            return found
    inner, around = outside(socket.links[0], groups)
    found = go(inner, around) if inner else (None, None)
    if found[0] or found[1] or not before:
        return found
    return next((f for f in (go(i) for i in node.inputs if i.type == "SHADER" and i.links) if f[0] or f[1]), found)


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


def solid_part(socket, groups, depth=0):
    """How solid a surface is, from 0 (nothing to see) to 1. Something that changes over the surface counts as half."""
    if not socket.links or depth > 60:
        return 0
    node = socket.links[0].from_node

    def go(s, g=groups):
        return solid_part(s, g, depth + 1)
    if node.type == "REROUTE":
        return go(node.inputs[0])
    if node.type in {"GROUP", "GROUP_INPUT"}:
        inner, around = outside(socket.links[0], groups)
        return go(inner, around) if inner else 1
    if node.type in {"MENU_SWITCH", "INDEX_SWITCH"}:
        through = chosen_input(node, groups)
        return go(through) if through else 1
    if node.type == "MIX_SHADER":
        much = number(node.inputs[0], groups)
        much = 0.5 if much is None else min(max(much, 0), 1)
        return go(node.inputs[1]) * (1 - much) + go(node.inputs[2]) * much
    if node.type == "ADD_SHADER":
        return min(1, sum(go(i) for i in node.inputs))
    if node.type in {"BSDF_TRANSPARENT", "BSDF_REFRACTION", "BSDF_GLASS", "HOLDOUT"}:
        return 0
    if node.type == "BSDF_PRINCIPLED":
        alpha = number(node.inputs["Alpha"], groups)
        glass = node.inputs.get("Transmission Weight") or node.inputs.get("Transmission")
        glass = number(glass, groups) if glass else 0
        return min(max(0.5 if alpha is None else alpha, 0), 1) * (1 - min(max(glass or 0, 0), 1))
    return 1


def describe(material, holder):
    """Everything that a material is made of, for last-export-materials.txt."""
    lines = ["", "MATERIAL %s of %s, shown as %s" % (material.name, holder.name if holder else None, getattr(material, "surface_render_method", getattr(material, "blend_method", "")))]

    def value(i):
        if i.links:
            return "<- %s.%s" % (i.links[0].from_node.name, i.links[0].from_socket.name)
        v = getattr(i, "default_value", None)
        return "%.3g" % v if isinstance(v, float) else str([round(x, 3) for x in v]) if hasattr(v, "__len__") and not isinstance(v, str) else str(v)

    def tree(t, name, seen):
        lines.append(" TREE " + name)
        groups = []
        for n in t.nodes:
            if n.type in {"FRAME", "NORMAL_MAP", "BUMP"}:
                continue
            extra = [str(getattr(n, a)) for a in ("operation", "blend_type", "data_type", "attribute_type", "attribute_name", "uv_map", "layer_name") if getattr(n, a, "")]
            if n.type == "TEX_IMAGE" and n.image:
                extra += [n.image.name, n.image.colorspace_settings.name, "%dx%d" % tuple(n.image.size)]
            if n.type == "GROUP" and n.node_tree:
                extra.append("= " + n.node_tree.name)
                if n.node_tree.name not in seen:
                    seen.add(n.node_tree.name)
                    groups.append(n.node_tree)
            if n.mute:
                extra.append("MUTED")
            lines.append("  %s %s %s | %s" % (n.type, n.name, extra, "; ".join("%s %s" % (i.name, value(i)) for i in n.inputs if i.enabled and (i.links or len(n.inputs) < 40))))
            if not n.inputs and n.outputs and n.type in {"VALUE", "RGB"}:
                v = n.outputs[0].default_value
                lines.append("    = %s" % (list(v) if hasattr(v, "__len__") else v))
        for g in groups:
            tree(g, g.name, seen)
    tree(material.node_tree, "", set())
    return lines


DETAILS = []


def simplify(material, holder=None):
    """The exporter only understands a picture that goes straight into a Principled BSDF, so make that of whatever is there."""
    tree = material.node_tree
    if not tree:
        return None
    HOLDER[0] = holder
    try:
        DETAILS.extend(describe(material, holder))
    except Exception as error:  # only for finding mistakes
        DETAILS.append("  not all of it could be read: %s" % error)
    surface = [n for n in tree.nodes if n.type in {"BSDF_PRINCIPLED", "BSDF_DIFFUSE", "EMISSION", "BSDF_TOON", "BSDF_GLOSSY", "SUBSURFACE_SCATTERING"} | HAIR_NODES]
    surface.sort(key=lambda n: (n.type != "BSDF_PRINCIPLED", not any(s.is_linked for s in n.inputs)))
    main = surface[0] if surface else None
    color, picture, alpha, pictures = (0.8, 0.8, 0.8, 1), None, False, []
    end = next((n for n in tree.nodes if n.type == "OUTPUT_MATERIAL" and n.is_active_output), None)
    every = pictures_before(end.inputs[0], set()) if end else []
    followed = color_of_surface(end.inputs[0], (), every) if end else (None, None)
    if main:
        socket = next((main.inputs[n] for n in KNOWN_INPUTS if n in main.inputs), None)
        if socket:
            color = tuple(socket.default_value)
            pictures = pictures_before(socket, set())
            picture = next((p for p in pictures if color_like(p, every)), None)
        if main.type in HAIR_NODES:
            color = hair_color(main) or color
        if "Alpha" in main.inputs:
            alpha = main.inputs["Alpha"].is_linked
    if not picture:
        pictures = every
        picture = next((p for p in pictures if color_like(p, every)), None)
    if followed[0]:
        picture = followed[0]
    elif followed[1] and not (main and main.type in HAIR_NODES):  # one color, whatever pictures there are around it
        picture, color = None, followed[1]
    if picture and any(n.type == "BSDF_TRANSPARENT" for n in tree.nodes):
        alpha = True
    image = picture.image if picture else None
    # Without a picture and hardly solid: a shadow, a glow or the shine of an eye. IceWare can't draw that, and as a solid
    # surface it would hide what is below.
    solid = solid_part(end.inputs[0], ()) if end else 1
    effect = not image and solid < 0.55 and not any(w in material.name.lower() for w in HAIR)
    note("material %s: %s, %s, picture %s, color %s of %s, alpha %s, solid %.2f" % (material.name, main.type if main else "nothing known", "followed" if followed[0] or followed[1] else "guessed", image.name if image else None, [round(c, 2) for c in color], [p.image.name for p in pictures], alpha, solid))
    if effect:
        note("  it is an effect that one can see through, so it is left out")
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
    return image, layer, effect


def leave_out_effects(objects, used):
    """Takes away the faces that have such a material. The points stay, as other things can count on them."""
    def effect(slot):
        return bool(slot.material and (used.get(slot.material.name) or (None, None, False))[2])
    kept = [o for o in objects if not o.material_slots or not all(effect(s) for s in o.material_slots)]
    if not kept:
        return objects
    for o in kept:
        slots = {i for i, s in enumerate(o.material_slots) if effect(s)}
        if o.type != "MESH" or not slots or not any(p.material_index in slots for p in o.data.polygons):
            continue
        shape = bmesh.new()
        shape.from_mesh(o.data)
        bmesh.ops.delete(shape, geom=[f for f in shape.faces if f.material_index in slots], context="FACES_ONLY")
        shape.to_mesh(o.data)
        shape.free()
    return kept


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
                used[m.name] = simplify(m, o)
    objects = leave_out_effects(objects, used)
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
            with open(os.path.join(os.path.dirname(target), "last-export-materials.txt"), "w", encoding="utf-8") as f:
                f.write("\n".join(DETAILS) + "\n")
        except OSError:
            pass


def show(lines, icon):
    def draw(self, context):
        for line in lines:
            self.layout.label(text=line)
    bpy.context.window_manager.popup_menu(draw, title="IceWare", icon=icon)


def tell(lines, kind="OUTPUT"):
    """Writes into the Python console of Blender (the one with >>>), wherever one is open."""
    for window in bpy.context.window_manager.windows:
        for area in window.screen.areas:
            region = next((r for r in area.regions if r.type == "WINDOW"), None)
            if area.type != "CONSOLE" or not region:
                continue
            try:
                with bpy.context.temp_override(window=window, area=area, region=region):
                    for line in lines:
                        bpy.ops.console.scrollback_append(text="IceWare: " + line, type=kind)
                area.tag_redraw()
            except Exception as error:  # the export matters more than this
                print("IceWare: the console could not be written to: %s" % error)


def in_window():
    """Lets a second Blender work on a copy, so that nothing changes in the open file."""
    file = bpy.data.filepath
    if not file:
        show(["Open your .blend file first, then run this again."], "ERROR")
        tell(["Open your .blend file first, then run this again."], "ERROR")
        return
    start = time.time()
    text = getattr(bpy.context.space_data, "text", None)  # the one in the editor, with the changes made there; asked before
    # the redraw, which forgets the editor
    tell(["Working. This can take a minute, and Blender does not react until it is done."], "INFO")
    try:
        bpy.ops.wm.redraw_timer(type="DRAW_WIN_SWAP", iterations=1)  # else the line only shows up at the end
    except Exception:
        pass
    with tempfile.TemporaryDirectory() as temp:
        copy = os.path.join(temp, "copy.blend")
        bpy.ops.wm.save_as_mainfile(filepath=copy, copy=True)
        script = os.path.join(temp, "export.py")
        with open(script, "w", encoding="utf-8") as f:
            f.write(text.as_string() if text and MARK in text.as_string() else open(os.path.abspath(__file__), encoding="utf-8").read())
        done = subprocess.run([bpy.app.binary_path, "--background", copy, "--python", script, "--", MARK, file],
                              stdout=subprocess.PIPE, stderr=subprocess.STDOUT, encoding="utf-8", errors="replace")
    lines = [l[len("IceWare: "):] for l in done.stdout.splitlines() if l.startswith("IceWare: ")]
    good = any(l.startswith("DONE") for l in lines)
    print(done.stdout)
    if not good:
        lines = (lines or ["It did not work."]) + done.stdout.strip().splitlines()[-3:]
    tell(lines, "OUTPUT" if good else "ERROR")
    if good:
        tell(["Finished after %d seconds." % (time.time() - start)], "INFO")
    show(lines, "CHECKMARK" if good else "ERROR")


if MARK in sys.argv:
    if not in_background():
        sys.exit(1)
elif bpy.app.background:
    say("Start it with " + MARK)
else:
    in_window()

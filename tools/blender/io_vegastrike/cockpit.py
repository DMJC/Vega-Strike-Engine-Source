# SPDX-License-Identifier: GPL-3.0-or-later
# Vega Strike Blender tools: 3D cockpits.
#
# A cockpit is an empty (kind COCKPIT) holding the cockpit's mesh objects as
# children and the .cpt's HUD elements as a list. Elements with a display
# texture are drawn by the game on that texture of the mesh; their rectangle is
# a position in the texture (-1..1, y up). Elements without one stay on the
# screen, as does the targeting reticle (Crosshairs) always.
#
# The cockpit's mesh is in the pilot's view: the eye is at the origin, looking
# along Blender -Y (the engine's +Z) with +Z up.

import os
import re

import bpy
from bpy.props import BoolProperty, EnumProperty, IntProperty, StringProperty
from bpy_extras.io_utils import ImportHelper

from . import cockpit_file, mesh_convert
from .ship import adopt_selected, find_root, model_frame, model_parts

GUIDE_COLORS = [(0.9, 0.3, 0.3), (0.3, 0.8, 0.3), (0.3, 0.5, 1.0), (0.95, 0.8, 0.2),
                (0.8, 0.4, 0.9), (0.2, 0.85, 0.85), (1.0, 0.6, 0.2), (0.7, 0.7, 0.7)]


def _attributes_text(attributes):
    return " ".join('%s="%s"' % (k, v) for k, v in attributes.items())


def _parse_attributes(text):
    return dict(re.findall(r'([A-Za-z_][\w:.-]*)\s*=\s*"([^"]*)"', text or ""))


# ---------------------------------------------------------------- import

def load_elements(root, cpt: cockpit_file.CockpitFile):
    c = root.vs_cockpit
    c.elements.clear()
    for index, element in enumerate(cpt.elements()):
        if element.tag not in cockpit_file.ELEMENT_TAGS:
            continue                    # <Event> and the like: kept in the file untouched
        item = c.elements.add()
        item.tag = element.tag
        item.source_index = index
        item.texture = element.texture
        x, y, w, h = element.placement()
        item.has_position = x is not None or y is not None
        item.xcent, item.ycent = x or 0.0, y or 0.0
        item.has_size = w is not None or h is not None
        item.width, item.height = (w if w is not None else 2.0), (h if h is not None else 2.0)
        others = {k: v for k, v in element.node.attrib.items() if k not in cockpit_file.PLACEMENT + ("texture",)}
        item.other = _attributes_text(others)


def import_cockpit(context, path, merge_vertices=True):
    cpt = cockpit_file.CockpitFile(path)
    name = os.path.splitext(os.path.basename(path))[0]
    collection = bpy.data.collections.new(name)
    context.scene.collection.children.link(collection)
    root = bpy.data.objects.new(name, None)
    root.empty_display_type = "PLAIN_AXES"     # the pilot's eye
    root.empty_display_size = 0.2
    root.vs_object.kind = "COCKPIT"
    root.vs_cockpit.cpt_path = path
    root.vs_cockpit.mesh_file = cpt.mesh
    collection.objects.link(root)
    folder = os.path.dirname(os.path.abspath(path))
    data = os.path.dirname(os.path.dirname(folder))
    if cpt.mesh and os.path.isfile(os.path.join(folder, cpt.mesh)):
        obj, lods = mesh_convert.import_bfxm(os.path.join(folder, cpt.mesh), collection,
                                             search_dirs=[os.path.join(data, "textures"), data],
                                             merge_vertices=merge_vertices, clockwise=False)
        for o in [obj] + lods:
            o.parent = root
    load_elements(root, cpt)
    return root


# ---------------------------------------------------------------- display textures

def display_textures(root):
    return sorted({e.texture for e in root.vs_cockpit.elements if e.texture and e.tag != "Crosshairs"})


def _cockpit_images(root):
    images = {}
    for o in model_parts(root):
        for slot in o.material_slots:
            for image in mesh_convert.material_textures(slot.material).values():
                images[mesh_convert.image_file_name(image).lower()] = image
    return images


# A small 3x5 pixel font for labelling the layout guide
_FONT = {
    "A": "010101111101101", "B": "110101110101110", "C": "011100100100011", "D": "110101101101110",
    "E": "111100110100111", "F": "111100110100100", "G": "011100101101011", "H": "101101111101101",
    "I": "111010010010111", "J": "001001001101010", "K": "101101110101101", "L": "100100100100111",
    "M": "101111111101101", "N": "110101101101101", "O": "010101101101010", "P": "110101110100100",
    "Q": "010101101110011", "R": "110101110101101", "S": "011100010001110", "T": "111010010010010",
    "U": "101101101101111", "V": "101101101101010", "W": "101101111111101", "X": "101101010101101",
    "Y": "101101010010010", "Z": "111001010100111", "0": "111101101101111", "1": "010110010010111",
    "2": "110001010100111", "3": "110001010001110", "4": "101101111001001", "5": "111100110001110",
    "6": "011100111101111", "7": "111001010010010", "8": "111101111101111", "9": "111101111001110",
    " ": "000000000000000", "-": "000000111000000", ".": "000000000000010",
}


def draw_guide(image, elements):
    """Paints the layout of `elements` into `image`: dark ground, a grid, and each
    element's rectangle, outlined and labelled, where the game will draw it."""
    w, h = image.size
    if not w or not h:
        return
    px = [0.04, 0.04, 0.05, 1.0] * (w * h)

    def put(x, y, color):
        if 0 <= x < w and 0 <= y < h:
            i = (y * w + x) * 4
            px[i:i + 3] = color

    grid = (0.12, 0.12, 0.14)
    for k in range(1, 8):
        for x in range(w):
            put(x, k * h // 8, grid)
        for y in range(h):
            put(k * w // 8, y, grid)
    scale = max(1, min(w, h) // 160)
    for n, e in enumerate(elements):
        color = GUIDE_COLORS[n % len(GUIDE_COLORS)]
        x, y = (e.xcent, e.ycent) if e.has_position else (0.0, 0.0)
        ew, eh = (e.width, e.height) if e.has_size else (0.5, 0.5)
        x0 = int((x - abs(ew) / 2 + 1) / 2 * w)
        x1 = int((x + abs(ew) / 2 + 1) / 2 * w) - 1
        y0 = int((y - abs(eh) / 2 + 1) / 2 * h)
        y1 = int((y + abs(eh) / 2 + 1) / 2 * h) - 1
        dim = tuple(c * 0.25 for c in color)
        for yy in range(max(0, y0), min(h, y1 + 1)):
            for xx in range(max(0, x0), min(w, x1 + 1)):
                put(xx, yy, dim)
        for t in range(scale):
            for xx in range(x0, x1 + 1):
                put(xx, y0 + t, color)
                put(xx, y1 - t, color)
            for yy in range(y0, y1 + 1):
                put(x0 + t, yy, color)
                put(x1 - t, yy, color)
        label = e.tag.upper()
        cx, cy = x0 + 3 * scale, y1 - 3 * scale         # top-left inside the box (image y is up)
        for ch in label:
            glyph = _FONT.get(ch, _FONT[" "])
            for row in range(5):
                for col in range(3):
                    if glyph[row * 3 + col] == "1":
                        for sy in range(scale):
                            for sx in range(scale):
                                put(cx + col * scale + sx, cy - row * scale - sy, color)
            cx += 4 * scale
    image.pixels.foreach_set(px)
    image.update()


def guide_image(root, texture, size=1024):
    """The cockpit's image for a display texture, made (a power-of-two square) if missing"""
    images = _cockpit_images(root)
    image = images.get(texture.lower()) or bpy.data.images.get(texture)
    if image is None:
        image = bpy.data.images.new(texture, size, size)
        image.filepath_raw = "//" + texture
        image.file_format = "PNG"
    return image


# ---------------------------------------------------------------- export

def export_cockpit(context, root, report):
    c = root.vs_cockpit
    path = bpy.path.abspath(c.cpt_path)
    if not path:
        raise ValueError("set the cockpit file (.cpt) to save to")
    folder = os.path.dirname(path)
    try:
        cpt = cockpit_file.CockpitFile(path) if os.path.isfile(path) else cockpit_file.CockpitFile()
    except SyntaxError as e:            # what the XML parser raises
        raise ValueError("%s is not valid XML (%s): correct or delete it first" % (path, e))

    meshes = model_parts(root)
    if not any(len(o.data.polygons) for o in meshes) and (cpt.mesh or not cpt.attributes.get("front")):
        # (a 2D cockpit, drawn from its front art, needs no mesh)
        raise ValueError("%s has no meshes, so nothing was saved: select the cockpit's meshes, then the %s object, "
                         "and parent them with Ctrl+P > Object (Keep Transform)" % (root.name, root.name))
    os.makedirs(folder, exist_ok=True)
    lods = [o for o in root.children_recursive if o.type == "MESH" and o.vs_object.kind == "LOD"]
    warnings = []
    if meshes:
        mesh_file = c.mesh_file or os.path.splitext(os.path.basename(path))[0] + ".bfxm"
        if not mesh_file.lower().endswith(".bfxm"):
            mesh_file += ".bfxm"
        c.mesh_file = mesh_file
        levels = [(o.vs_object.lod_size, [o]) for o in sorted(lods, key=lambda o: o.name)]
        # The eye is the cockpit's origin
        images = mesh_convert.export_bfxm(os.path.join(folder, mesh_file), meshes,
                                          model_frame(root), levels,
                                          screens=display_textures(root), clockwise=False)
        displays = {t.lower() for t in display_textures(root)}
        # Ordinary textures are copied if missing; display placeholders are
        # always written (the game ignores their contents; the guide helps UV work)
        warnings += mesh_convert.save_images({k: v for k, v in images.items() if k.lower() not in displays}, folder)
        warnings += mesh_convert.save_images({k: v for k, v in images.items() if k.lower() in displays}, folder,
                                             overwrite=True)
        for texture in display_textures(root):
            if texture.lower() not in {k.lower() for k in images}:
                warnings.append("no material of the cockpit mesh uses %s, so its elements will stay on the screen"
                                % texture)
        cpt.mesh = mesh_file

    # Elements: update the ones that came from the file, drop deleted ones, add new ones
    nodes = cpt.elements()
    kept = set()
    for item in c.elements:
        if 0 <= item.source_index < len(nodes) and nodes[item.source_index].tag in cockpit_file.ELEMENT_TAGS:
            element = nodes[item.source_index]
            if element.tag != item.tag:
                element.node.tag = item.tag
            kept.add(item.source_index)
        else:
            element = cpt.add(item.tag)
        attributes = _parse_attributes(item.other)
        for k in list(element.node.attrib):
            if k not in cockpit_file.PLACEMENT + ("texture",) and k not in attributes:
                del element.node.attrib[k]
        for k, v in attributes.items():
            element.node.set(k, v)      # as written: an empty value (e.g. a Radar's file="") is meaningful
        element.set("texture", item.texture if item.tag != "Crosshairs" else "")
        element.set("xcent", item.xcent if item.has_position else None)
        element.set("ycent", item.ycent if item.has_position else None)
        element.set("width", item.width if item.has_size else None)
        element.set("height", item.height if item.has_size else None)
    for index, element in enumerate(nodes):
        if element.tag in cockpit_file.ELEMENT_TAGS and index not in kept:
            cpt.remove(element)
    cpt.save(path)
    load_elements(root, cockpit_file.CockpitFile(path))     # indices now match the saved file
    for w in warnings:
        report({"WARNING"}, w)
    return path


# ---------------------------------------------------------------- operators

class IMPORT_OT_vs_cockpit(bpy.types.Operator, ImportHelper):
    """Import a cockpit (.cpt): its 3D mesh and its HUD layout"""
    bl_idname = "import_scene.vs_cockpit"
    bl_label = "Import Vega Strike Cockpit"
    bl_options = {"REGISTER", "UNDO"}

    filename_ext = ".cpt"
    filter_glob: StringProperty(default="*.cpt", options={"HIDDEN"})
    merge_vertices: BoolProperty(name="Merge vertices", default=True)

    def execute(self, context):
        try:
            root = import_cockpit(context, self.filepath, self.merge_vertices)
        except (OSError, ValueError, SyntaxError) as e:
            self.report({"ERROR"}, str(e))
            return {"CANCELLED"}
        context.view_layer.objects.active = root
        return {"FINISHED"}


class VS_OT_new_cockpit(bpy.types.Operator):
    """Make the selected meshes a cockpit, to be saved as a .cpt"""
    bl_idname = "vegastrike.new_cockpit"
    bl_label = "New Cockpit"
    bl_options = {"REGISTER", "UNDO"}

    cpt_path: StringProperty(name="Cockpit file", subtype="FILE_PATH",
                             description="e.g. .../cockpits/orion-3d.cpt/orion-3d.cpt")

    def invoke(self, context, event):
        return context.window_manager.invoke_props_dialog(self)

    def execute(self, context):
        name = os.path.splitext(os.path.basename(self.cpt_path))[0] or "Cockpit"
        root = bpy.data.objects.new(name, None)
        root.empty_display_type = "PLAIN_AXES"
        root.empty_display_size = 0.2
        root.vs_object.kind = "COCKPIT"
        root.vs_cockpit.cpt_path = self.cpt_path
        context.collection.objects.link(root)
        taken = adopt_selected(context, root)
        if not taken:
            self.report({"WARNING"}, "No meshes were selected: parent the cockpit's meshes to %s" % root.name)
        item = root.vs_cockpit.elements.add()
        item.tag = "Crosshairs"
        item.other = 'file="crosshairs.spr"'
        item.xcent, item.ycent, item.has_size = 0.0, 0.0, False
        context.view_layer.objects.active = root
        return {"FINISHED"}


class VS_OT_export_cockpit(bpy.types.Operator):
    """Save the cockpit mesh and its .cpt"""
    bl_idname = "vegastrike.export_cockpit"
    bl_label = "Export Cockpit"

    @classmethod
    def poll(cls, context):
        return find_root(context.object, "COCKPIT") is not None

    def execute(self, context):
        root = find_root(context.object, "COCKPIT")
        try:
            path = export_cockpit(context, root, self.report)
        except (OSError, ValueError, SyntaxError) as e:
            self.report({"ERROR"}, str(e))
            return {"CANCELLED"}
        mesh_file = root.vs_cockpit.mesh_file if model_parts(root) else "no mesh"
        self.report({"INFO"}, "Saved %s (%s)" % (path, mesh_file))
        return {"FINISHED"}


class VS_OT_cockpit_element_add(bpy.types.Operator):
    """Add a HUD element to the cockpit"""
    bl_idname = "vegastrike.cockpit_element_add"
    bl_label = "Add Element"
    bl_options = {"REGISTER", "UNDO"}

    tag: EnumProperty(name="Element", items=[(t, t, "") for t in cockpit_file.ELEMENT_TAGS], default="VDU")

    @classmethod
    def poll(cls, context):
        return find_root(context.object, "COCKPIT") is not None

    def invoke(self, context, event):
        return context.window_manager.invoke_props_dialog(self)

    def execute(self, context):
        c = find_root(context.object, "COCKPIT").vs_cockpit
        item = c.elements.add()
        item.tag = self.tag
        if self.tag in cockpit_file.VDU_TAGS:
            item.other = 'file="vdu.spr" TextRows="15" TextCols="25" type="Target Weapon Nav Objectives Damage"'
        else:
            item.other = 'file=""'
        item.width = item.height = 2.0 if self.tag in cockpit_file.VDU_TAGS else 0.5
        c.active = len(c.elements) - 1
        return {"FINISHED"}


class VS_OT_cockpit_element_remove(bpy.types.Operator):
    """Remove the selected HUD element"""
    bl_idname = "vegastrike.cockpit_element_remove"
    bl_label = "Remove Element"
    bl_options = {"REGISTER", "UNDO"}

    @classmethod
    def poll(cls, context):
        root = find_root(context.object, "COCKPIT")
        return root is not None and len(root.vs_cockpit.elements) > 0

    def execute(self, context):
        c = find_root(context.object, "COCKPIT").vs_cockpit
        c.elements.remove(c.active)
        c.active = max(0, min(c.active, len(c.elements) - 1))
        return {"FINISHED"}


class VS_OT_cockpit_guide(bpy.types.Operator):
    """Paint the display texture with the layout of the elements on it, to line UVs up against"""
    bl_idname = "vegastrike.cockpit_guide"
    bl_label = "Draw Layout Guide"
    bl_options = {"REGISTER", "UNDO"}

    texture: StringProperty(name="Display texture")
    size: IntProperty(name="Size (if new)", default=1024, min=64, max=4096)

    @classmethod
    def poll(cls, context):
        return find_root(context.object, "COCKPIT") is not None

    def execute(self, context):
        root = find_root(context.object, "COCKPIT")
        texture = self.texture
        if not texture:
            c = root.vs_cockpit
            texture = c.elements[c.active].texture if 0 <= c.active < len(c.elements) else ""
        if not texture:
            self.report({"ERROR"}, "The selected element has no display texture")
            return {"CANCELLED"}
        image = guide_image(root, texture, self.size)
        w, h = image.size
        if w & (w - 1) or h & (h - 1):
            self.report({"WARNING"}, "%s is %dx%d: the game needs power-of-two sizes" % (texture, w, h))
        draw_guide(image, [e for e in root.vs_cockpit.elements if e.texture.lower() == texture.lower()])
        self.report({"INFO"}, "Drew the layout of %s" % texture)
        return {"FINISHED"}


CLASSES = (IMPORT_OT_vs_cockpit, VS_OT_new_cockpit, VS_OT_export_cockpit, VS_OT_cockpit_element_add,
           VS_OT_cockpit_element_remove, VS_OT_cockpit_guide)

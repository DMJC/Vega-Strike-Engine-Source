# SPDX-License-Identifier: GPL-3.0-or-later
# Vega Strike Blender tools: ships (units): meshes plus weapon mounts, docking
# ports and engine glows / lights, read from and written to units.json.

import os

import bpy
from bpy.props import StringProperty, BoolProperty, EnumProperty
from bpy_extras.io_utils import ImportHelper
from mathutils import Matrix, Vector

from . import mesh_convert, unitdata
from .mesh_convert import to_blender, to_engine


# ---------------------------------------------------------------- helpers

def unit_folder(units_json, unit):
    directory = (unit.get("Directory") or unit.get("Key") or "").strip()
    return os.path.normpath(os.path.join(os.path.dirname(units_json), directory))


def texture_dirs(units_json, folder):
    data = os.path.dirname(os.path.dirname(os.path.abspath(units_json)))
    return [folder, os.path.join(data, "textures"), data]


def orientation(forward, up):
    """Blender rotation for an empty pointing along engine `forward` with engine `up`"""
    z = to_blender(forward)
    y = to_blender(up)
    if z.length < 1e-6:
        z = Vector((0, -1, 0))
    z.normalize()
    x = y.cross(z)
    if x.length < 1e-6:
        x = Vector((1, 0, 0)) if abs(z.x) < 0.9 else Vector((0, 1, 0))
        x = (x - z * x.dot(z))
    x.normalize()
    y = z.cross(x)
    return Matrix((x, y, z)).transposed()


def _tidy(v, places=6):
    """Rounded, so single-precision noise (0.0328149981, 7.5e-08) is not written out"""
    return tuple(round(c, places) + 0.0 for c in v)


def frame_of(obj, root_inverse):
    """Engine position, forward and up of an empty, relative to the ship"""
    m = root_inverse @ obj.matrix_world
    rot = m.to_3x3().normalized()
    return (_tidy(to_engine(m.translation)), _tidy(to_engine(rot @ Vector((0, 0, 1)))),
            _tidy(to_engine(rot @ Vector((0, 1, 0)))))


def _size_of(obj):
    return round(obj.empty_display_size * max(obj.matrix_world.to_scale()), 6)


def make_empty(name, kind, root, collection, display, size, matrix):
    obj = bpy.data.objects.new(name, None)
    obj.empty_display_type = display
    obj.empty_display_size = size if size > 0 else 0.5
    obj.vs_object.kind = kind
    collection.objects.link(obj)
    obj.parent = root
    obj.matrix_world = root.matrix_world @ matrix
    return obj


def ship_children(root):
    return [o for o in root.children_recursive]


def model_parts(root):
    """The mesh objects of a ship or cockpit. A mesh whose own role was set to
    Ship or Cockpit is both the root and part of the model."""
    parts = [o for o in root.children_recursive if o.type == "MESH" and o.vs_object.kind == "NONE"]
    return ([root] if root.type == "MESH" else []) + parts


def model_frame(root):
    """World to model space. A mesh that is its own root keeps where it stands:
    the world's origin is the model's (the pilot's eye, for a cockpit)."""
    return Matrix.Identity(4) if root.type == "MESH" else root.matrix_world.inverted()


def adopt_selected(context, root):
    """Puts the selected meshes, and those below selected objects, under `root`
    without moving them, whatever they were parented to. Returns them."""
    chosen = []
    for o in context.selected_objects:
        for m in [o] + list(o.children_recursive):
            if m.type == "MESH" and m is not root and m not in chosen:
                chosen.append(m)
    context.view_layer.update()
    worlds = [(m, m.matrix_world.copy()) for m in chosen]
    for m, world in worlds:
        if m.vs_object.kind not in ("NONE", "LOD"):
            m.vs_object.kind = "NONE"
        m.parent = root
        m.parent_type = "OBJECT"
        m.matrix_parent_inverse = root.matrix_world.inverted()
        m.matrix_world = world
    context.view_layer.update()
    return chosen


# ---------------------------------------------------------------- import

def import_ship(context, units_json, key, merge_vertices=True):
    units = unitdata.UnitsFile(units_json)
    unit = units.get(key)
    if unit is None:
        raise KeyError("no unit %r in %s" % (key, units_json))
    folder = unit_folder(units_json, unit)
    collection = bpy.data.collections.new(key)
    context.scene.collection.children.link(collection)

    root = bpy.data.objects.new(key, None)
    root.empty_display_type = "PLAIN_AXES"
    root.vs_object.kind = "SHIP"
    root.vs_object.unit_key = key
    root.vs_object.units_json = units_json
    collection.objects.link(root)

    for ref in unitdata.parse_meshes(unit.get("Mesh", "")):
        path = os.path.join(folder, ref.file)
        if not os.path.isfile(path):
            continue
        obj, lods = mesh_convert.import_bfxm(path, collection, search_dirs=texture_dirs(units_json, folder),
                                             merge_vertices=merge_vertices)
        for o in [obj] + lods:
            o.parent = root

    for i, m in enumerate(unitdata.parse_mounts(unit.get("Mounts", ""))):
        matrix = Matrix.Translation(to_blender(m.position)) @ orientation(m.forward, m.up).to_4x4()
        obj = make_empty("Mount.%02d %s" % (i + 1, m.weapon or "empty"), "MOUNT", root, collection,
                         "SINGLE_ARROW", m.xyscale or 0.5, matrix)
        p = obj.vs_object
        p.weapon, p.ammo, p.volume, p.mount_size = m.weapon, m.ammo, m.volume, m.size
        p.xyscale, p.zscale, p.function, p.max_function = m.xyscale, m.zscale, m.function, m.max_function
        p.banked = "DEFAULT" if m.banked is None else ("TRUE" if m.banked else "FALSE")

    for i, d in enumerate(unitdata.parse_docks(unit.get("Dock", ""))):
        obj = make_empty("Dock.%02d" % (i + 1), "DOCK", root, collection, "SPHERE", d.radius,
                         Matrix.Translation(to_blender(d.position)))
        obj.vs_object.dock_type = str(d.type) if str(d.type) in ("0", "1", "10", "11") else "0"
        obj.vs_object.min_radius = d.min_radius

    for i, light in enumerate(unitdata.parse_lights(unit.get("Light", ""))):
        matrix = Matrix.Translation(to_blender(light.position)) @ orientation(light.forward, light.up).to_4x4()
        obj = make_empty("Light.%02d" % (i + 1), "LIGHT", root, collection, "SINGLE_ARROW", light.scale, matrix)
        p = obj.vs_object
        p.light_file = light.file
        p.light_color = light.color
        p.activation = "" if light.activation is None else unitdata._num(light.activation)
    return root


# ---------------------------------------------------------------- export

def export_ship(context, root, report):
    p = root.vs_object
    units = unitdata.UnitsFile(bpy.path.abspath(p.units_json))
    unit = units.get(p.unit_key)
    if unit is None:
        raise KeyError("no unit %r in %s" % (p.unit_key, p.units_json))
    folder = unit_folder(units.path, unit)
    os.makedirs(folder, exist_ok=True)
    root_inverse = model_frame(root)
    children = ship_children(root)

    # Meshes, by file; LODs go with the mesh they are a detail of
    existing = unitdata.parse_meshes(unit.get("Mesh", ""))
    default_file = existing[0].file if existing else p.unit_key + ".bfxm"
    parts = {}
    for o in model_parts(root):
        name = o.vs_object.mesh_file or default_file
        parts.setdefault(name, []).append(o)
    lods = {}
    for o in children:
        if o.type == "MESH" and o.vs_object.kind == "LOD" and o.vs_object.lod_of:
            name = o.vs_object.lod_of.vs_object.mesh_file or default_file
            lods.setdefault(name, []).append(o)
    warnings = []
    for name, objects in parts.items():
        levels = [(o.vs_object.lod_size, [o]) for o in sorted(lods.get(name, []), key=lambda o: o.name)]
        images = mesh_convert.export_bfxm(os.path.join(folder, name), objects, root_inverse, levels)
        warnings += mesh_convert.save_images(images, folder)
    refs = {r.file: r for r in existing}
    mesh_refs = [refs.get(name, unitdata.MeshRef(name)) for name in parts] + \
                [r for r in existing if r.file not in parts]
    fields = {"Mesh": unitdata.format_meshes(mesh_refs)} if parts else {}

    def ordered(kind):
        return sorted((o for o in children if o.vs_object.kind == kind), key=lambda o: o.name)

    if p.export_mounts:
        mounts = []
        for o in ordered("MOUNT"):
            q = o.vs_object
            position, forward, up = frame_of(o, root_inverse)
            mounts.append(unitdata.Mount(q.weapon, q.ammo, q.volume, q.mount_size, position, round(q.xyscale, 6),
                                         round(q.zscale, 6), forward, up, round(q.function, 6),
                                         round(q.max_function, 6),
                                         None if q.banked == "DEFAULT" else q.banked == "TRUE"))
        fields["Mounts"] = unitdata.format_mounts(mounts)
    if p.export_docks:
        docks = []
        for o in ordered("DOCK"):
            position, _, _ = frame_of(o, root_inverse)
            docks.append(unitdata.Dock(int(o.vs_object.dock_type), position, _size_of(o), o.vs_object.min_radius))
        fields["Dock"] = unitdata.format_docks(docks)
    if p.export_lights:
        lights = []
        for o in ordered("LIGHT"):
            q = o.vs_object
            position, forward, up = frame_of(o, root_inverse)
            activation = float(q.activation) if q.activation.strip() else None
            lights.append(unitdata.Light(q.light_file, position, _size_of(o), _tidy(q.light_color), activation,
                                         forward, up))
        fields["Light"] = unitdata.format_lights(lights)
    units.set_fields(p.unit_key, fields)
    units.save()
    for w in warnings:
        report({"WARNING"}, w)
    return folder, list(parts)


# ---------------------------------------------------------------- operators

def _unit_search(self, context, edit_text):
    path = bpy.path.abspath(self.filepath)
    if not os.path.isfile(path):
        return []
    try:
        keys = unitdata.UnitsFile(path).keys()
    except (OSError, ValueError):
        return []
    text = edit_text.lower()
    return [k for k in keys if text in k.lower()][:200]


class IMPORT_OT_vs_ship(bpy.types.Operator, ImportHelper):
    """Import a ship from units.json: its meshes, weapon mounts, docking ports and engine glows"""
    bl_idname = "import_scene.vs_ship"
    bl_label = "Import Vega Strike Ship"
    bl_options = {"REGISTER", "UNDO"}

    filename_ext = ".json"
    filter_glob: StringProperty(default="*.json", options={"HIDDEN"})
    unit: StringProperty(name="Unit", description="The unit's Key in units.json", search=_unit_search)
    merge_vertices: BoolProperty(name="Merge vertices", default=True,
                                 description="Join vertices split only for their normals (normals are kept)")

    def draw(self, context):
        self.layout.prop(self, "unit")
        self.layout.prop(self, "merge_vertices")

    def execute(self, context):
        if not self.unit:
            self.report({"ERROR"}, "Choose the unit to import")
            return {"CANCELLED"}
        try:
            root = import_ship(context, self.filepath, self.unit, self.merge_vertices)
        except (KeyError, OSError, ValueError) as e:
            self.report({"ERROR"}, str(e))
            return {"CANCELLED"}
        for o in context.selected_objects:
            o.select_set(False)
        root.select_set(True)
        context.view_layer.objects.active = root
        return {"FINISHED"}


def find_root(obj, kind):
    while obj is not None:
        if obj.vs_object.kind == kind:
            return obj
        obj = obj.parent
    return None


class VS_OT_export_ship(bpy.types.Operator):
    """Save the ship's meshes and write its mounts, docks and lights to units.json"""
    bl_idname = "vegastrike.export_ship"
    bl_label = "Export Ship"

    @classmethod
    def poll(cls, context):
        return find_root(context.object, "SHIP") is not None

    def execute(self, context):
        root = find_root(context.object, "SHIP")
        try:
            folder, files = export_ship(context, root, self.report)
        except (KeyError, OSError, ValueError) as e:
            self.report({"ERROR"}, str(e))
            return {"CANCELLED"}
        self.report({"INFO"}, "Saved %s to %s and updated %s" % (", ".join(files) or "hardpoints", folder,
                                                                 os.path.basename(root.vs_object.units_json)))
        return {"FINISHED"}


class VS_OT_new_ship(bpy.types.Operator):
    """Make the selected meshes a ship, for a unit in units.json"""
    bl_idname = "vegastrike.new_ship"
    bl_label = "New Ship"
    bl_options = {"REGISTER", "UNDO"}

    unit: StringProperty(name="Unit", description="The unit's Key in units.json")
    units_json: StringProperty(name="units.json", subtype="FILE_PATH")

    def invoke(self, context, event):
        return context.window_manager.invoke_props_dialog(self)

    def execute(self, context):
        root = bpy.data.objects.new(self.unit or "Ship", None)
        root.empty_display_type = "PLAIN_AXES"
        root.vs_object.kind = "SHIP"
        root.vs_object.unit_key = self.unit
        root.vs_object.units_json = self.units_json
        context.collection.objects.link(root)
        if not adopt_selected(context, root):
            self.report({"WARNING"}, "No meshes were selected: parent the ship's meshes to %s" % root.name)
        context.view_layer.objects.active = root
        return {"FINISHED"}


class VS_OT_add_hardpoint(bpy.types.Operator):
    """Add a weapon mount, docking port or engine glow to the ship, at the 3D cursor"""
    bl_idname = "vegastrike.add_hardpoint"
    bl_label = "Add Hardpoint"
    bl_options = {"REGISTER", "UNDO"}

    kind: EnumProperty(items=[("MOUNT", "Weapon mount", ""), ("DOCK", "Docking port", ""),
                              ("LIGHT", "Engine glow / light", "")])

    @classmethod
    def poll(cls, context):
        return find_root(context.object, "SHIP") is not None

    def execute(self, context):
        root = find_root(context.object, "SHIP")
        collection = root.users_collection[0] if root.users_collection else context.collection
        names = {"MOUNT": "Mount", "DOCK": "Dock", "LIGHT": "Light"}
        display = {"MOUNT": "SINGLE_ARROW", "DOCK": "SPHERE", "LIGHT": "SINGLE_ARROW"}[self.kind]
        # Pointing forward (engine +Z, Blender -Y), up along Blender +Z
        facing = orientation((0, 0, 1), (0, 1, 0)).to_4x4()
        if self.kind == "LIGHT":
            facing = orientation((0, 0, -1), (0, 1, 0)).to_4x4()     # engine glows face backwards
        matrix = root.matrix_world.inverted() @ Matrix.Translation(context.scene.cursor.location) @ facing
        obj = make_empty(names[self.kind], self.kind, root, collection, display, 0.5, matrix)
        for o in context.selected_objects:
            o.select_set(False)
        obj.select_set(True)
        context.view_layer.objects.active = obj
        return {"FINISHED"}


CLASSES = (IMPORT_OT_vs_ship, VS_OT_export_ship, VS_OT_new_ship, VS_OT_add_hardpoint)

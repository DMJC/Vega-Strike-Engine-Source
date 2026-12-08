# SPDX-License-Identifier: GPL-3.0-or-later
# Vega Strike Blender tools: data the add-on keeps on objects, materials and cockpits.

import bpy
from bpy.props import (BoolProperty, CollectionProperty, EnumProperty, FloatProperty,
                       FloatVectorProperty, IntProperty, PointerProperty, StringProperty)

from . import cockpit_file

KINDS = [
    ("NONE", "Model", "Part of the model"),
    ("SHIP", "Ship", "A ship (unit) in units.json: its meshes and hardpoints are its children"),
    ("COCKPIT", "Cockpit", "A cockpit (.cpt): its meshes are its children"),
    ("LOD", "Level of detail", "A simpler version of a mesh, used further away"),
    ("MOUNT", "Weapon mount", "A gun or missile hardpoint: points along its local Z, up is its local Y"),
    ("DOCK", "Docking port", "Where ships dock: the empty's size is the port's radius"),
    ("LIGHT", "Engine glow / light", "An engine flame or light: points along its local Z, the empty's size is its scale"),
]

DOCK_TYPES = [
    ("0", "Outside", "Dock on the outside of the hull"),
    ("1", "Inside", "Dock inside (a landing bay)"),
    ("10", "Connected outside", "Outside, part of a connected route"),
    ("11", "Connected inside", "Inside, part of a connected route"),
]

BANKED = [
    ("DEFAULT", "Default", "Leave the field out"),
    ("TRUE", "Banked", "Fire together with the other banked mounts"),
    ("FALSE", "Not banked", ""),
]


class VSMaterialProps(bpy.types.PropertyGroup):
    imported: BoolProperty(default=False, options={"HIDDEN"})
    blend_src: IntProperty(name="Blend source", default=2, min=1, max=15,
                           description="Engine blend factor (2 = ONE, 5 = SRCALPHA)")
    blend_dst: IntProperty(name="Blend destination", default=1, min=1, max=15,
                           description="Engine blend factor (1 = ZERO, 6 = INVSRCALPHA, 2 = ONE)")
    lighting: BoolProperty(name="Lit", default=True, description="Lit by the scene's lights")
    reflect: BoolProperty(name="Reflective", default=True, description="Reflects the environment map")
    use_normals: BoolProperty(name="Use normals", default=True)
    alpha_test: FloatProperty(name="Alpha test", default=0.0, min=0.0, max=1.0,
                              description="Pixels less opaque than this are not drawn")
    polygon_offset: FloatProperty(name="Polygon offset", default=0.0)
    power: FloatProperty(name="Shininess", default=60.0, min=0.0)
    ambient: FloatVectorProperty(name="Ambient", size=4, subtype="COLOR", default=(1, 1, 1, 1), min=0, max=1)
    emissive: FloatVectorProperty(name="Emissive", size=4, subtype="COLOR", default=(0, 0, 0, 1), min=0, max=1)
    specular: FloatVectorProperty(name="Specular", size=4, subtype="COLOR", default=(1, 1, 1, 1), min=0, max=1)
    technique: StringProperty(name="Technique", description="Engine shader technique (blank = default)")
    detail_texture: StringProperty(name="Detail texture")


class VSObjectProps(bpy.types.PropertyGroup):
    kind: EnumProperty(name="Vega Strike", items=KINDS, default="NONE")
    # Ship
    unit_key: StringProperty(name="Unit", description="The unit's Key in units.json")
    units_json: StringProperty(name="units.json", subtype="FILE_PATH")
    export_mounts: BoolProperty(name="Mounts", default=True, description="Write the weapon mounts to units.json")
    export_docks: BoolProperty(name="Docks", default=True, description="Write the docking ports to units.json")
    export_lights: BoolProperty(name="Lights", default=True, description="Write the engine glows and lights to units.json")
    # A model part: the mesh file it is saved in
    mesh_file: StringProperty(name="Mesh file", description="BFXM file this part is saved in")
    # Level of detail
    lod_of: PointerProperty(name="Detail of", type=bpy.types.Object)
    lod_size: FloatProperty(name="Switch size", default=0.0, min=0.0,
                            description="Size on screen below which this level is drawn")
    # Weapon mount
    weapon: StringProperty(name="Weapon", description="Weapon fitted (blank = empty mount)")
    ammo: IntProperty(name="Ammo", default=-1, description="-1 = unlimited / not used")
    volume: IntProperty(name="Volume", default=0)
    mount_size: StringProperty(name="Sizes", default="Light Medium Heavy Special",
                               description="Weapon classes the mount accepts")
    xyscale: FloatProperty(name="Width scale", default=0.0, min=0.0)
    zscale: FloatProperty(name="Length scale", default=0.0, min=0.0)
    function: FloatProperty(name="Working", default=1.0, min=0.0, max=1.0)
    max_function: FloatProperty(name="Max working", default=1.0, min=0.0, max=1.0)
    banked: EnumProperty(name="Banked", items=BANKED, default="DEFAULT")
    # Docking port
    dock_type: EnumProperty(name="Type", items=DOCK_TYPES, default="0")
    min_radius: FloatProperty(name="Min radius", default=0.0, min=0.0)
    # Engine glow / light
    light_file: StringProperty(name="Sprite", default="supernova.png.bfxm")
    light_color: FloatVectorProperty(name="Colour", size=4, subtype="COLOR", default=(1, 1, 1, 1), min=0)
    activation: StringProperty(name="Activation", description="Speed at which an engine glow lights (blank = default)")


class VSCockpitElement(bpy.types.PropertyGroup):
    tag: EnumProperty(name="Element", items=[(t, t, "") for t in cockpit_file.ELEMENT_TAGS], default="VDU")
    texture: StringProperty(name="Display texture",
                            description="Texture of the cockpit mesh this element is drawn on (blank = on the screen)")
    has_position: BoolProperty(name="Position", default=True)
    xcent: FloatProperty(name="X", default=0.0, step=1, precision=4)
    ycent: FloatProperty(name="Y", default=0.0, step=1, precision=4)
    has_size: BoolProperty(name="Size", default=True)
    width: FloatProperty(name="Width", default=2.0, step=1, precision=4)
    height: FloatProperty(name="Height", default=2.0, step=1, precision=4)
    other: StringProperty(name="Other attributes",
                          description="The element's other attributes, as name=\"value\" pairs (file, TextRows, type...)")
    source_index: IntProperty(default=-1, options={"HIDDEN"})


class VSCockpitProps(bpy.types.PropertyGroup):
    cpt_path: StringProperty(name="Cockpit file", subtype="FILE_PATH")
    mesh_file: StringProperty(name="Mesh file", description="BFXM written next to the .cpt")
    elements: CollectionProperty(type=VSCockpitElement)
    active: IntProperty(default=0)


CLASSES = (VSMaterialProps, VSObjectProps, VSCockpitElement, VSCockpitProps)


def register():
    for cls in CLASSES:
        bpy.utils.register_class(cls)
    bpy.types.Material.vs_material = PointerProperty(type=VSMaterialProps)
    bpy.types.Object.vs_object = PointerProperty(type=VSObjectProps)
    bpy.types.Object.vs_cockpit = PointerProperty(type=VSCockpitProps)


def unregister():
    del bpy.types.Object.vs_cockpit
    del bpy.types.Object.vs_object
    del bpy.types.Material.vs_material
    for cls in reversed(CLASSES):
        bpy.utils.unregister_class(cls)

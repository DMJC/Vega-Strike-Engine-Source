# SPDX-License-Identifier: GPL-3.0-or-later
# Vega Strike Blender tools: File menu entries, mesh import/export, and the
# "Vega Strike" tab in the 3D view's sidebar.

import os

import bpy
from bpy.props import BoolProperty, StringProperty
from bpy_extras.io_utils import ExportHelper, ImportHelper

from . import animated, bfxm, cockpit, mesh_convert, ship
from .ship import find_root


class IMPORT_OT_vs_bfxm(bpy.types.Operator, ImportHelper):
    """Import a Vega Strike mesh (.bfxm)"""
    bl_idname = "import_scene.vs_bfxm"
    bl_label = "Import BFXM"
    bl_options = {"REGISTER", "UNDO"}

    filename_ext = ".bfxm"
    filter_glob: StringProperty(default="*.bfxm", options={"HIDDEN"})
    merge_vertices: BoolProperty(name="Merge vertices", default=True,
                                 description="Join vertices split only for their normals (normals are kept)")

    def execute(self, context):
        try:
            obj, _ = mesh_convert.import_bfxm(self.filepath, context.collection, merge_vertices=self.merge_vertices)
        except (OSError, bfxm.BFXMError) as e:
            self.report({"ERROR"}, str(e))
            return {"CANCELLED"}
        context.view_layer.objects.active = obj
        return {"FINISHED"}


class EXPORT_OT_vs_bfxm(bpy.types.Operator, ExportHelper):
    """Export the selected meshes as a Vega Strike mesh (.bfxm), one part per material"""
    bl_idname = "export_scene.vs_bfxm"
    bl_label = "Export BFXM"

    filename_ext = ".bfxm"
    filter_glob: StringProperty(default="*.bfxm", options={"HIDDEN"})
    copy_textures: BoolProperty(name="Copy textures", default=True,
                                description="Save the textures used next to the mesh if not there already")

    def execute(self, context):
        objects = [o for o in context.selected_objects if o.type == "MESH" and o.vs_object.kind != "LOD"]
        if not objects:
            self.report({"ERROR"}, "Select the meshes to export")
            return {"CANCELLED"}
        lods = [o for o in context.selected_objects if o.type == "MESH" and o.vs_object.kind == "LOD"]
        levels = [(o.vs_object.lod_size, [o]) for o in sorted(lods, key=lambda o: o.name)]
        images = mesh_convert.export_bfxm(self.filepath, objects, lods=levels)
        if self.copy_textures:
            for w in mesh_convert.save_images(images, os.path.dirname(self.filepath)):
                self.report({"WARNING"}, w)
        return {"FINISHED"}


class EXPORT_OT_vs_character(bpy.types.Operator, ExportHelper):
    """Export the selected meshes as an animated character (.bfxm), with the bones of the
    armature they follow and their shape keys"""
    bl_idname = "export_scene.vs_character"
    bl_label = "Export Character"

    filename_ext = ".bfxm"
    filter_glob: StringProperty(default="*.bfxm", options={"HIDDEN"})
    copy_textures: BoolProperty(name="Copy textures", default=True,
                                description="Save the textures used next to the mesh if not there already, "
                                            "no bigger than %d pixels" % animated.MAX_TEXTURE)

    def execute(self, context):
        objects = [o for o in context.selected_objects if o.type == "MESH"]
        if not objects:
            self.report({"ERROR"}, "Select the meshes to export")
            return {"CANCELLED"}
        armatures = {animated.armature_of(o) for o in objects} - {None}
        if len(armatures) > 1:
            self.report({"ERROR"}, "The selected meshes follow different armatures")
            return {"CANCELLED"}
        try:
            images, warnings = animated.export_animated(self.filepath, objects, armatures.pop() if armatures else None)
        except (OSError, bfxm.BFXMError) as e:
            self.report({"ERROR"}, str(e))
            return {"CANCELLED"}
        if self.copy_textures:
            warnings += mesh_convert.save_images(images, os.path.dirname(self.filepath),
                                                 max_size=animated.MAX_TEXTURE)
        for w in warnings:
            self.report({"WARNING"}, w)
        return {"FINISHED"}


def menu_import(self, context):
    self.layout.operator(IMPORT_OT_vs_bfxm.bl_idname, text="Vega Strike Mesh (.bfxm)")
    self.layout.operator(ship.IMPORT_OT_vs_ship.bl_idname, text="Vega Strike Ship (units.json)")
    self.layout.operator(cockpit.IMPORT_OT_vs_cockpit.bl_idname, text="Vega Strike Cockpit (.cpt)")


def menu_export(self, context):
    self.layout.operator(EXPORT_OT_vs_bfxm.bl_idname, text="Vega Strike Mesh (.bfxm)")
    self.layout.operator(EXPORT_OT_vs_character.bl_idname, text="Vega Strike Character (.bfxm)")


# ---------------------------------------------------------------- sidebar

class VSPanel:
    bl_space_type = "VIEW_3D"
    bl_region_type = "UI"
    bl_category = "Vega Strike"


class VIEW3D_PT_vs_object(VSPanel, bpy.types.Panel):
    bl_label = "Vega Strike"

    def draw(self, context):
        layout = self.layout
        obj = context.object
        if obj is None:
            layout.label(text="Select an object")
            return
        p = obj.vs_object
        layout.prop(p, "kind", text="Role")
        if p.kind == "MOUNT":
            layout.prop(p, "weapon")
            layout.prop(p, "mount_size")
            row = layout.row()
            row.prop(p, "ammo")
            row.prop(p, "volume")
            row = layout.row()
            row.prop(p, "xyscale")
            row.prop(p, "zscale")
            row = layout.row()
            row.prop(p, "function")
            row.prop(p, "max_function")
            layout.prop(p, "banked")
            layout.label(text="Fires along the arrow (local Z)", icon="INFO")
        elif p.kind == "DOCK":
            layout.prop(p, "dock_type")
            layout.prop(obj, "empty_display_size", text="Radius")
            layout.prop(p, "min_radius")
        elif p.kind == "LIGHT":
            layout.prop(p, "light_file")
            layout.prop(p, "light_color")
            layout.prop(obj, "empty_display_size", text="Scale")
            layout.prop(p, "activation")
        elif p.kind == "LOD":
            layout.prop(p, "lod_of")
            layout.prop(p, "lod_size")
        elif p.kind == "NONE" and obj.type == "MESH":
            layout.prop(p, "mesh_file")
        if obj.type == "MESH" and obj.active_material:
            box = layout.box()
            box.label(text="Material: " + obj.active_material.name)
            m = obj.active_material.vs_material
            row = box.row()
            row.prop(m, "lighting")
            row.prop(m, "reflect")
            box.prop(m, "alpha_test")
            row = box.row()
            row.prop(m, "blend_src")
            row.prop(m, "blend_dst")
            box.prop(m, "technique")
        if find_root(obj, "COCKPIT") is None:
            row = layout.row()
            if find_root(obj, "SHIP") is None:
                row.operator(ship.VS_OT_new_ship.bl_idname, icon="AUTO")
            row.operator(cockpit.VS_OT_new_cockpit.bl_idname, icon="VIEW_CAMERA")


class VIEW3D_PT_vs_ship(VSPanel, bpy.types.Panel):
    bl_label = "Ship"

    @classmethod
    def poll(cls, context):
        return find_root(context.object, "SHIP") is not None

    def draw(self, context):
        layout = self.layout
        root = find_root(context.object, "SHIP")
        p = root.vs_object
        layout.label(text=root.name, icon="AUTO")
        layout.prop(p, "unit_key")
        layout.prop(p, "units_json")
        row = layout.row(align=True)
        row.label(text="Add:")
        row.operator(ship.VS_OT_add_hardpoint.bl_idname, text="Mount").kind = "MOUNT"
        row.operator(ship.VS_OT_add_hardpoint.bl_idname, text="Dock").kind = "DOCK"
        row.operator(ship.VS_OT_add_hardpoint.bl_idname, text="Light").kind = "LIGHT"
        row = layout.row()
        row.label(text="Write:")
        row.prop(p, "export_mounts")
        row.prop(p, "export_docks")
        row.prop(p, "export_lights")
        layout.operator(ship.VS_OT_export_ship.bl_idname, icon="EXPORT")


class VS_UL_cockpit_elements(bpy.types.UIList):
    def draw_item(self, context, layout, data, item, icon, active_data, active_property, index=0, flt_flag=0):
        row = layout.row()
        row.label(text=item.tag, icon="IMAGE_DATA" if item.texture else "WINDOW")
        row.label(text=item.texture or ("reticle" if item.tag == "Crosshairs" else "screen"))


class VIEW3D_PT_vs_cockpit(VSPanel, bpy.types.Panel):
    bl_label = "Cockpit"

    @classmethod
    def poll(cls, context):
        return find_root(context.object, "COCKPIT") is not None

    def draw(self, context):
        layout = self.layout
        root = find_root(context.object, "COCKPIT")
        c = root.vs_cockpit
        layout.label(text="%s  (eye at origin, looking -Y)" % root.name, icon="VIEW_CAMERA")
        layout.prop(c, "cpt_path")
        layout.prop(c, "mesh_file")
        row = layout.row()
        row.template_list("VS_UL_cockpit_elements", "", c, "elements", c, "active", rows=6)
        col = row.column(align=True)
        col.operator(cockpit.VS_OT_cockpit_element_add.bl_idname, text="", icon="ADD")
        col.operator(cockpit.VS_OT_cockpit_element_remove.bl_idname, text="", icon="REMOVE")
        if 0 <= c.active < len(c.elements):
            e = c.elements[c.active]
            box = layout.box()
            box.prop(e, "tag")
            if e.tag == "Crosshairs":
                box.label(text="The targeting reticle stays on the screen", icon="INFO")
            else:
                box.prop(e, "texture")
                box.label(text=("Position in %s (-1..1, y up)" % e.texture) if e.texture
                           else "Position on the screen (-1..1)")
            row = box.row()
            row.prop(e, "has_position", text="")
            sub = row.row(align=True)
            sub.enabled = e.has_position
            sub.prop(e, "xcent")
            sub.prop(e, "ycent")
            row = box.row()
            row.prop(e, "has_size", text="")
            sub = row.row(align=True)
            sub.enabled = e.has_size
            sub.prop(e, "width")
            sub.prop(e, "height")
            box.prop(e, "other", text="")
            if e.texture:
                op = box.operator(cockpit.VS_OT_cockpit_guide.bl_idname, icon="UV")
                op.texture = e.texture
        textures = cockpit.display_textures(root)
        if textures:
            layout.label(text="Displays: " + ", ".join(textures))
        layout.operator(cockpit.VS_OT_export_cockpit.bl_idname, icon="EXPORT")


CLASSES = (IMPORT_OT_vs_bfxm, EXPORT_OT_vs_bfxm, EXPORT_OT_vs_character, VS_UL_cockpit_elements,
           VIEW3D_PT_vs_object, VIEW3D_PT_vs_ship, VIEW3D_PT_vs_cockpit)

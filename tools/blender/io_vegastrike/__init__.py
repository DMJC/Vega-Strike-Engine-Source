# SPDX-License-Identifier: GPL-3.0-or-later
# Vega Strike Blender tools: import and export ships and 3D cockpits.
#
#   File > Import / Export:  Vega Strike Mesh (.bfxm), Ship (units.json), Cockpit (.cpt)
#   3D View sidebar > Vega Strike:  hardpoints, HUD layout, export
#
# bfxm.py, unitdata.py and cockpit_file.py are plain Python (no Blender), and
# can be used from scripts on their own.

if "_CLASSES" in locals():
    import importlib
    from . import bfxm, unitdata, cockpit_file, props, mesh_convert, ship, cockpit, ui
    for module in (bfxm, unitdata, cockpit_file, props, mesh_convert, ship, cockpit, ui):
        importlib.reload(module)

try:
    import bpy
except ImportError:         # used outside Blender: only the plain modules are available
    bpy = None

if bpy is not None:
    from . import props, ship, cockpit, ui

    _CLASSES = ship.CLASSES + cockpit.CLASSES + ui.CLASSES


def register():
    props.register()
    for cls in _CLASSES:
        bpy.utils.register_class(cls)
    bpy.types.TOPBAR_MT_file_import.append(ui.menu_import)
    bpy.types.TOPBAR_MT_file_export.append(ui.menu_export)


def unregister():
    bpy.types.TOPBAR_MT_file_export.remove(ui.menu_export)
    bpy.types.TOPBAR_MT_file_import.remove(ui.menu_import)
    for cls in reversed(_CLASSES):
        bpy.utils.unregister_class(cls)
    props.unregister()

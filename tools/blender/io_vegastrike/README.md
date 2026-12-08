# Vega Strike Ships and Cockpits (Blender extension)

Import and export Vega Strike meshes (`.bfxm`), ships with their hardpoints
(`units.json`), and 3D cockpits (`.cpt`). For Blender 4.2 and later (made on 5.2 LTS).

## Install

From this folder:

    blender --command extension build --source-dir . --output-dir /tmp
    blender --command extension install-file -r user_default -e /tmp/io_vegastrike-1.1.2.zip

or in Blender: Edit > Preferences > Get Extensions > Install from Disk.

## Use

- **File > Import / Export > Vega Strike Mesh (.bfxm)**: a mesh on its own.
  Each material becomes one part of the BFXM.
- **File > Export > Vega Strike Character (.bfxm)**: the selected meshes with the
  armature they follow and their shape keys, for the game to animate. Textures
  over 2048 pixels are saved scaled down. Characters go in the game data as
  `meshes/heads/<name>/<name>.bfxm`, with their textures. Modifiers other than
  Armature are not applied. An object parented to a bone (an eye, named `Eye_L` or
  `Eye_R`) gets a bone of its own name, so the game can turn it. Objects keep their
  names as parts, which outfits show and hide: see `meshes/heads/README.md` in the game data.
- **File > Import > Vega Strike Ship (units.json)**: pick `units.json`, then the
  unit. You get an empty for the ship, its meshes (and levels of detail, hidden),
  and empties for its weapon mounts, docking ports and engine glows / lights.
- **File > Import > Vega Strike Cockpit (.cpt)**: the cockpit's 3D mesh and its
  HUD layout.
- **3D View sidebar > Vega Strike**: the selected object's role and settings;
  for a ship, add hardpoints and **Export Ship**; for a cockpit, edit the HUD
  elements and **Export Cockpit**. To start from your own model, select its
  meshes and press **New Ship** or **New Cockpit**; they are moved under it,
  from whatever they were parented to, without changing place.

## Conventions

- **Axes**: models face **-Y** with **+Z** up (Blender's usual "front").
  The add-on converts to the engine's axes (+Z forward, +Y up).
- **Units**: one Blender unit is one unit of the mesh file. The game scales
  meshes and hardpoints together by the unit's `Unit_Scale`.
- **Weapon mounts** fire along the empty's local **Z** arrow; local **Y** is up.
  Engine glows point the same way (usually backwards, +Y in Blender).
  A docking port's radius, and a light's scale, are the empty's display size.
- **Materials**: Principled BSDF. Base Color, Specular Tint, Emission Color and
  Normal (through a Normal Map node) map to the game's diffuse, specular, glow
  and normal textures; an Image Texture node labelled `VS damage` is the
  damage texture. Texture files must have power-of-two sides (512, 1024...):
  the game cannot load other sizes on meshes. The material panel also has the
  game's own switches (lit, reflective, alpha test, blend mode).
- **Cockpits**: the pilot's eye is the cockpit empty's origin, looking along -Y.
  A HUD element given a **display texture** is drawn live by the game on every
  face whose material uses an image of that name; its X/Y/width/height are then
  a rectangle of that texture (-1..1, y up). **Draw Layout Guide** paints those
  rectangles, labelled, into the image, to line the screen faces' UVs up with.
  Screens are exported unlit and fully emissive. The targeting reticle
  (Crosshairs) always stays on the screen.

## Notes

- Meshes are written as triangles.
- Faces in ship meshes are stored clockwise and in cockpit meshes
  counter-clockwise (the engine draws cockpits through a mirrored matrix); the
  add-on handles both, so faces show from the side Blender shows them.
- `bfxm.py`, `unitdata.py` and `cockpit_file.py` do not need Blender and can be
  used from scripts.
- Saving a ship rewrites only its `Mesh`, `Mounts`, `Dock` and `Light` fields
  in `units.json` (each can be switched off), leaving the rest of the file as it was.

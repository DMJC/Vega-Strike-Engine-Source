# SPDX-License-Identifier: GPL-3.0-or-later
# Vega Strike Blender tools: BFXM meshes <-> Blender objects and materials.
#
# Axes: the engine has +Z forward, +Y up and the right-hand side at -X.
# Blender models face -Y with +Z up (right-hand side at -X too), so
#     engine (x, y, z) = Blender (x, z, -y)
# which is a rotation, not a mirror. The game's ship meshes list each face's
# corners clockwise (seen from outside), Blender counter-clockwise, so their
# faces are reversed both ways. Cockpit meshes are the exception: the engine
# draws them through a mirrored matrix, so they keep Blender's order
# (clockwise=False).
# Texture t is measured from the top of the image, Blender's v from the bottom.

import os

import bpy
from mathutils import Matrix, Vector

from . import bfxm

SLOT_LABELS = {
    bfxm.SLOT_DIFFUSE: "VS diffuse",
    bfxm.SLOT_SPECULAR: "VS specular",
    bfxm.SLOT_DAMAGE: "VS damage",
    bfxm.SLOT_GLOW: "VS glow",
    bfxm.SLOT_NORMAL: "VS normal",
}


def to_blender(v):
    return Vector((v[0], -v[2], v[1]))


def to_engine(v):
    return (v[0], v[2], -v[1])


# Rotation from engine axes into Blender's, for orienting empties
ENGINE_TO_BLENDER = Matrix(((1, 0, 0), (0, 0, -1), (0, 1, 0)))


# ---------------------------------------------------------------- materials

def _find_image(name, search_dirs):
    if not name:
        return None
    base = os.path.basename(name)
    existing = bpy.data.images.get(base)
    if existing:
        return existing
    for d in search_dirs:
        path = os.path.join(d, base)
        if os.path.isfile(path):
            image = bpy.data.images.load(path, check_existing=True)
            image.name = base
            return image
    # Keep the name even when the file is not found, so it exports unchanged
    image = bpy.data.images.new(base, 64, 64)
    image.filepath = base
    image.source = "FILE"
    return image


def _input(node, *names):
    for name in names:
        if name in node.inputs:
            return node.inputs[name]
    return None


def make_material(mesh: bfxm.Mesh, name, search_dirs):
    mat = bpy.data.materials.new(name)
    nodes = mat.node_tree.nodes
    links = mat.node_tree.links
    bsdf = next((n for n in nodes if n.type == "BSDF_PRINCIPLED"), None)
    if bsdf is None:
        bsdf = nodes.new("ShaderNodeBsdfPrincipled")
    m = mesh.material
    bsdf.inputs["Base Color"].default_value = (*m.diffuse[:3], 1.0)
    mat.diffuse_color = (*m.diffuse[:3], m.diffuse[3])

    x = -500
    for slot in sorted(SLOT_LABELS):
        tex = mesh.texture(slot)
        if not tex:
            continue
        node = nodes.new("ShaderNodeTexImage")
        node.label = SLOT_LABELS[slot]
        node.location = (x, 300 - 280 * slot)
        node.image = _find_image(tex, search_dirs)
        if slot in (bfxm.SLOT_SPECULAR, bfxm.SLOT_NORMAL) and node.image:
            node.image.colorspace_settings.name = "Non-Color"
        if slot == bfxm.SLOT_DIFFUSE:
            links.new(node.outputs["Color"], bsdf.inputs["Base Color"])
            if mesh.blend_src == bfxm.SRCALPHA:
                links.new(node.outputs["Alpha"], bsdf.inputs["Alpha"])
        elif slot == bfxm.SLOT_SPECULAR:
            target = _input(bsdf, "Specular Tint")
            if target:
                links.new(node.outputs["Color"], target)
        elif slot == bfxm.SLOT_GLOW:
            target = _input(bsdf, "Emission Color", "Emission")
            if target:
                links.new(node.outputs["Color"], target)
            strength = _input(bsdf, "Emission Strength")
            if strength:
                strength.default_value = 1.0
        elif slot == bfxm.SLOT_NORMAL:
            normal_map = nodes.new("ShaderNodeNormalMap")
            normal_map.location = (x + 250, 300 - 280 * slot)
            links.new(node.outputs["Color"], normal_map.inputs["Color"])
            links.new(normal_map.outputs["Normal"], bsdf.inputs["Normal"])

    if mesh.blend_src == bfxm.SRCALPHA or mesh.blend_dst == bfxm.ONE:
        if hasattr(mat, "surface_render_method"):
            mat.surface_render_method = "BLENDED"
    mat.use_backface_culling = bool(mesh.cullface)

    # What Blender has no place for, kept so it exports unchanged
    p = mat.vs_material
    p.imported = True
    p.blend_src = mesh.blend_src
    p.blend_dst = mesh.blend_dst
    p.lighting = bool(mesh.lighting)
    p.reflect = bool(mesh.reflect)
    p.use_normals = bool(mesh.use_normals)
    p.alpha_test = mesh.alpha_test
    p.polygon_offset = mesh.polygon_offset
    p.power = m.power
    p.ambient = m.ambient
    p.emissive = m.emissive
    p.specular = m.specular
    p.technique = mesh.technique
    p.detail_texture = mesh.detail_texture
    return mat


def _linked_image(socket):
    """The image feeding a socket, through a Normal Map node if need be."""
    if socket is None or not socket.is_linked:
        return None
    node = socket.links[0].from_node
    if node.type == "TEX_IMAGE":
        return node.image
    if node.type == "NORMAL_MAP":
        return _linked_image(node.inputs.get("Color"))
    return None


def material_textures(mat):
    """{slot: image} for a Blender material"""
    out = {}
    if mat is None or not mat.node_tree:
        return out
    nodes = mat.node_tree.nodes
    for node in nodes:
        if node.type == "TEX_IMAGE" and node.image:
            for slot, label in SLOT_LABELS.items():
                if node.label == label:
                    out[slot] = node.image
    bsdf = next((n for n in nodes if n.type == "BSDF_PRINCIPLED"), None)
    if bsdf:
        for slot, names in ((bfxm.SLOT_DIFFUSE, ("Base Color",)), (bfxm.SLOT_SPECULAR, ("Specular Tint",)),
                            (bfxm.SLOT_GLOW, ("Emission Color", "Emission")), (bfxm.SLOT_NORMAL, ("Normal",))):
            if slot not in out:
                image = _linked_image(_input(bsdf, *names))
                if image:
                    out[slot] = image
    return out


def image_file_name(image):
    path = image.filepath_raw or image.filepath or ""
    name = os.path.basename(bpy.path.abspath(path)) if path else ""
    if not name:
        name = image.name
        if not os.path.splitext(name)[1]:
            name += ".png"
    return name


def mesh_settings(mat, mesh: bfxm.Mesh, screens=()):
    """Fills a BFXM mesh's material, textures and flags from a Blender material.
    A material whose diffuse texture is one of `screens` (cockpit displays) is
    made unlit and fully emissive, so the display shows at its own brightness."""
    if mat is None:
        return
    p = mat.vs_material
    bsdf = next((n for n in mat.node_tree.nodes if n.type == "BSDF_PRINCIPLED"), None) if mat.node_tree else None
    diffuse = tuple(mat.diffuse_color)
    if bsdf and not bsdf.inputs["Base Color"].is_linked:
        diffuse = (*bsdf.inputs["Base Color"].default_value[:3], 1.0)
    emissive = tuple(p.emissive)
    if bsdf and not p.imported:
        # Blender's own emission, when the material was made in Blender
        color = _input(bsdf, "Emission Color", "Emission")
        strength = _input(bsdf, "Emission Strength")
        if color is not None and not color.is_linked:
            k = strength.default_value if strength is not None else 1.0
            emissive = (*(min(1.0, c * k) for c in color.default_value[:3]), 1.0)
    mesh.material = bfxm.Material(
        power=p.power, ambient=tuple(p.ambient), diffuse=diffuse,
        emissive=emissive, specular=tuple(p.specular))
    blended = getattr(mat, "surface_render_method", "DITHERED") == "BLENDED"
    if p.imported:
        mesh.blend_src, mesh.blend_dst = p.blend_src, p.blend_dst
    elif blended:
        mesh.blend_src, mesh.blend_dst = bfxm.SRCALPHA, bfxm.INVSRCALPHA
    mesh.cullface = 1 if mat.use_backface_culling else 0
    mesh.lighting = 1 if p.lighting else 0
    mesh.reflect = 1 if p.reflect else 0
    mesh.use_normals = 1 if p.use_normals else 0
    mesh.alpha_test = p.alpha_test
    mesh.polygon_offset = p.polygon_offset
    mesh.technique = p.technique
    mesh.detail_texture = p.detail_texture
    textures = material_textures(mat)
    mesh.textures = [bfxm.Texture(image_file_name(image), slot) for slot, image in sorted(textures.items())]
    diffuse_image = textures.get(bfxm.SLOT_DIFFUSE)
    if diffuse_image is not None and image_file_name(diffuse_image).lower() in screens:
        mesh.lighting = 0
        mesh.material.emissive = (1.0, 1.0, 1.0, 1.0)
        mesh.material.diffuse = (1.0, 1.0, 1.0, 1.0)


# ---------------------------------------------------------------- import

def build_object(meshes, name, materials, collection, merge_vertices=True, clockwise=True):
    """One Blender object from BFXM meshes (one material each)."""
    positions, index_of = [], {}
    faces, face_materials, face_smooth = [], [], []
    loop_uvs, loop_normals = [], []
    for mat_index, m in enumerate(meshes):
        local = []
        for v in m.vertices:
            p = to_blender(v)
            if merge_vertices:
                key = (round(p.x, 6), round(p.y, 6), round(p.z, 6))
                if key not in index_of:
                    index_of[key] = len(positions)
                    positions.append(p)
                local.append(index_of[key])
            else:
                local.append(len(positions))
                positions.append(p)
        for face, flat in zip(m.faces, m.flatshade or [False] * len(m.faces)):
            if clockwise:
                face = list(reversed(face))     # clockwise in the game, counter-clockwise in Blender
            indices = [local[c[0]] for c in face]
            if len(set(indices)) < len(indices):
                continue                    # degenerate once merged
            faces.append(indices)
            face_materials.append(mat_index)
            face_smooth.append(not flat)
            for c in face:
                loop_uvs.append((c[1], 1.0 - c[2]))
                n = m.normals[c[0]] if c[0] < len(m.normals) else (0.0, 1.0, 0.0)
                loop_normals.append(tuple(to_blender(n)))

    me = bpy.data.meshes.new(name)
    me.from_pydata([tuple(p) for p in positions], [], faces)
    for mat in materials:
        me.materials.append(mat)
    me.polygons.foreach_set("material_index", face_materials)
    me.polygons.foreach_set("use_smooth", face_smooth)
    uv = me.uv_layers.new(name="UVMap")
    flat_uvs = [c for uvs in loop_uvs for c in uvs]
    uv.data.foreach_set("uv", flat_uvs)
    me.validate(clean_customdata=False)
    me.update()
    if len(loop_normals) == len(me.loops):
        me.normals_split_custom_set(loop_normals)
    obj = bpy.data.objects.new(name, me)
    collection.objects.link(obj)
    return obj


def import_bfxm(path, collection, name=None, search_dirs=None, merge_vertices=True, clockwise=True):
    """Imports a BFXM file: the object, and one object per level of detail
    (hidden, tagged with the distance at which it takes over)."""
    meshes = bfxm.read(path)
    name = name or os.path.splitext(os.path.basename(path))[0]
    folder = os.path.dirname(os.path.abspath(path))
    dirs = [folder] + list(search_dirs or [])
    materials = []
    for i, m in enumerate(meshes):
        label = os.path.splitext(os.path.basename(m.texture(bfxm.SLOT_DIFFUSE) or ""))[0] or "mat%d" % i
        materials.append(make_material(m, "%s_%s" % (name, label), dirs))
    obj = build_object(meshes, name, materials, collection, merge_vertices, clockwise)
    obj.vs_object.mesh_file = os.path.basename(path)

    lod_count = max((len(m.lods) for m in meshes), default=0)
    lods = []
    for level in range(lod_count):
        parts, mats, size = [], [], 0.0
        for m, mat in zip(meshes, materials):
            if level < len(m.lods):
                size = m.lods[level][0]
                parts.append(m.lods[level][1])
                mats.append(mat)
        lod = build_object(parts, "%s_LOD%d" % (name, level + 1), mats, collection, merge_vertices, clockwise)
        lod.vs_object.kind = "LOD"
        lod.vs_object.lod_of = obj
        lod.vs_object.lod_size = size
        lod.hide_set(True)
        lod.hide_render = True
        lods.append(lod)
    return obj, lods


# ---------------------------------------------------------------- export

def _object_meshes(objects, relative_to, depsgraph, screens=(), clockwise=True):
    """BFXM meshes, one per material, from Blender objects (modifiers applied),
    with positions relative to `relative_to` (a matrix)."""
    by_material = {}
    order = []
    for obj in objects:
        evaluated = obj.evaluated_get(depsgraph)
        me = evaluated.to_mesh()
        try:
            matrix = relative_to @ obj.matrix_world
            normal_matrix = matrix.to_3x3().inverted_safe().transposed()
            # A mirrored object (negative scale) turns its faces inside out, so swap the corner order back
            reverse = clockwise != (matrix.determinant() < 0)
            me.calc_loop_triangles()
            uv_layer = me.uv_layers.active
            corner_normals = me.corner_normals
            tris_of = {}
            for tri in me.loop_triangles:
                tris_of.setdefault(tri.polygon_index, []).append(tri)
            for poly in me.polygons:
                mat = obj.material_slots[poly.material_index].material \
                    if poly.material_index < len(obj.material_slots) else None
                key = mat.name if mat else ""
                if key not in by_material:
                    by_material[key] = (mat, bfxm.Mesh(), {})
                    order.append(key)
                _, out, vertex_index = by_material[key]

                def corner(loop_index):
                    vi = me.loops[loop_index].vertex_index
                    p = matrix @ me.vertices[vi].co
                    n = (normal_matrix @ Vector(corner_normals[loop_index].vector)).normalized()
                    vkey = (round(p.x, 6), round(p.y, 6), round(p.z, 6),
                            round(n.x, 4), round(n.y, 4), round(n.z, 4))
                    if vkey not in vertex_index:
                        vertex_index[vkey] = len(out.vertices)
                        out.vertices.append(to_engine(p))
                        out.normals.append(to_engine(n))
                    s, t = (uv_layer.data[loop_index].uv if uv_layer else (0.0, 0.0))
                    return (vertex_index[vkey], s, 1.0 - t)

                # Corners clockwise as the game's ship meshes list them (cockpits: as Blender does)
                def ordered(loops):
                    return list(reversed(loops)) if reverse else list(loops)

                # Triangles only: quads in a mesh are not drawn by the current renderer
                if poly.loop_total == 3:
                    out.faces.append([corner(li) for li in ordered(poly.loop_indices)])
                    out.flatshade.append(False)
                else:
                    for tri in tris_of.get(poly.index, []):
                        out.faces.append([corner(li) for li in ordered(tri.loops)])
                        out.flatshade.append(False)
        finally:
            evaluated.to_mesh_clear()
    result = []
    for key in order:
        mat, mesh, _ = by_material[key]
        mesh_settings(mat, mesh, screens)
        result.append((key, mesh))
    return result


def export_bfxm(path, objects, relative_to=None, lods=None, depsgraph=None, screens=(), clockwise=True):
    """Writes objects to a BFXM file, one record per material. `lods` is a list
    of (size, [objects]) levels of detail; each is split by material and paired
    with the main mesh of the same material. Returns the image files used."""
    depsgraph = depsgraph or bpy.context.evaluated_depsgraph_get()
    relative_to = relative_to if relative_to is not None else Matrix.Identity(4)
    screens = {s.lower() for s in screens}
    main = _object_meshes(objects, relative_to, depsgraph, screens, clockwise)
    for size, lod_objects in (lods or []):
        lod_meshes = dict(_object_meshes(lod_objects, relative_to, depsgraph, screens, clockwise))
        for key, mesh in main:
            if key in lod_meshes:
                mesh.lods.append((size, lod_meshes[key]))
    meshes = [m for _, m in main]
    bfxm.write(path, meshes)
    images = {}
    for obj in objects:
        for slot in obj.material_slots:
            for image in material_textures(slot.material).values():
                images[image_file_name(image)] = image
    return images


def save_images(images, folder, overwrite=False, max_size=0):
    """Copies the textures a mesh uses next to it (packed images are unpacked
    there). With max_size, bigger ones are saved scaled down to it. Returns warnings, e.g. for sizes the engine cannot load."""
    warnings = []
    for name, image in images.items():
        w, h = image.size
        if w and h and (w & (w - 1) or h & (h - 1)):
            warnings.append("%s is %dx%d: the game only loads textures whose sides are powers of two"
                            % (name, w, h))
        target = os.path.join(folder, name)
        if os.path.exists(target) and not overwrite:
            continue
        source = bpy.path.abspath(image.filepath) if image.filepath else ""
        try:
            if max_size and max(w, h) > max_size:
                saved = image.copy()
                k = max_size / max(w, h)
                saved.scale(int(w * k), int(h * k))
                saved.filepath_raw = target
                saved.file_format = "PNG"
                saved.save()
                bpy.data.images.remove(saved)
            elif image.packed_file or not os.path.isfile(source):
                if image.has_data or image.packed_file:
                    saved = image.copy()
                    saved.filepath_raw = target
                    saved.file_format = "PNG"
                    saved.save()
                    bpy.data.images.remove(saved)
            elif os.path.abspath(source) != os.path.abspath(target):
                import shutil
                shutil.copyfile(source, target)
        except (RuntimeError, OSError) as e:
            warnings.append("could not save %s: %s" % (name, e))
    return warnings

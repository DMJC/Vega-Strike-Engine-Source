# SPDX-License-Identifier: GPL-3.0-or-later
# Vega Strike Blender tools: animated characters (rigged meshes with shape keys)
# to BFXM. See mesh_convert.py for the axes.

import numpy as np
import bpy
from mathutils import Matrix, Vector

from . import bfxm, mesh_convert

# Blender axes to the engine's: (x, y, z) -> (x, z, -y)
TO_ENGINE = Matrix(((1, 0, 0, 0), (0, 0, 1, 0), (0, -1, 0, 0), (0, 0, 0, 1)))
MOVED = 1e-6        # how far a shape key must move a vertex to count


def _engine(a):
    return np.stack((a[:, 0], a[:, 2], -a[:, 1]), axis=1)


def _unit(a):
    length = np.linalg.norm(a, axis=1, keepdims=True)
    return a / np.where(length > 1e-12, length, 1.0)


def _get(collection, attribute, width, dtype=np.float32):
    out = np.empty(len(collection) * width, dtype=dtype)
    collection.foreach_get(attribute, out)
    return out.reshape(-1, width) if width > 1 else out


MAX_TEXTURE = 2048


def skeleton(armature, relative_to):
    """The bones (parents first) with their rest places in the model, engine axes"""
    ordered = []

    def add(bone):
        ordered.append(bone)
        for child in bone.children:
            add(child)
    for bone in armature.data.bones:
        if bone.parent is None:
            add(bone)
    index = {b.name: n for n, b in enumerate(ordered)}
    to_model = relative_to @ armature.matrix_world
    bones = []
    for bone in ordered:
        m = TO_ENGINE @ to_model @ bone.matrix_local @ TO_ENGINE.inverted()
        bones.append(bfxm.Bone(bone.name, index[bone.parent.name] if bone.parent else -1,
                               tuple(m[r][c] for r in range(3) for c in range(4))))
    return bones


def carried_bones(objects, armature, bones, relative_to):
    """Objects carried whole by a bone (eyes) get a bone of their own, named after
    them, at their middle, so that the game can turn them"""
    index = {b.name: n for n, b in enumerate(bones)}
    for obj in objects:
        if obj.parent != armature or obj.parent_type != "BONE" or obj.parent_bone not in index or obj.name in index:
            continue
        middle = sum((Vector(c) for c in obj.bound_box), Vector()) / 8
        p = mesh_convert.to_engine(relative_to @ obj.matrix_world @ middle)
        bones.append(bfxm.Bone(obj.name, index[obj.parent_bone],
                               (1, 0, 0, p[0], 0, 1, 0, p[1], 0, 0, 1, p[2])))


def _influences(obj, me, armature, bone_index):
    """Per Blender vertex: [(bone, weight)]"""
    if armature is None:
        return None
    if any(m.type == "ARMATURE" and m.object == armature for m in obj.modifiers):
        group_bone = {g.index: bone_index.get(g.name) for g in obj.vertex_groups}
        return [[(group_bone[g.group], g.weight) for g in v.groups
                 if group_bone.get(g.group) is not None and g.weight > 0.0] for v in me.vertices]
    # Not deformed, but carried by a bone (or by something that is)
    carrier = obj
    while carrier is not None:
        if carrier.parent == armature and carrier.parent_type == "BONE" and carrier.parent_bone in bone_index:
            own = bone_index.get(obj.name, bone_index[carrier.parent_bone])
            return [[(own, 1.0)]] * len(me.vertices)
        carrier = carrier.parent
    return [[]] * len(me.vertices)


def armature_of(obj):
    """The armature that deforms an object, or that it hangs from"""
    for m in obj.modifiers:
        if m.type == "ARMATURE" and m.object:
            return m.object
    parent = obj.parent
    while parent is not None and parent.type != "ARMATURE":
        parent = parent.parent
    return parent


def _ignored_modifiers(obj):
    return [m.name for m in obj.modifiers if m.type != "ARMATURE" and m.show_viewport]


def _add_object(obj, relative_to, armature, bone_index, parts, warnings):
    me = obj.data
    for name in _ignored_modifiers(obj):
        warnings.append("%s: modifier %s is not exported; apply it first" % (obj.name, name))
    me.calc_loop_triangles()
    matrix = np.array(relative_to @ obj.matrix_world, dtype=np.float64)
    linear = matrix[:3, :3]
    normal_matrix = np.linalg.inv(linear).T
    mirrored = np.linalg.det(linear) < 0

    keys = me.shape_keys.key_blocks if me.shape_keys else None
    basis = _get(me.vertices, "co", 3).astype(np.float64)
    if keys:
        basis = _get(me.shape_keys.reference_key.data, "co", 3).astype(np.float64)
        normals = np.array(me.shape_keys.reference_key.normals_split_get(), dtype=np.float64).reshape(-1, 3)
    else:
        normals = _get(me.corner_normals, "vector", 3).astype(np.float64)
    normals = _unit(normals)
    loop_vertex = _get(me.loops, "vertex_index", 1, np.int32)
    uv_layer = me.uv_layers.active
    uvs = _get(uv_layer.uv, "vector", 2) if uv_layer else np.zeros((len(me.loops), 2), dtype=np.float32)
    tri_loops = _get(me.loop_triangles, "loops", 3, np.int32)
    tri_material = _get(me.loop_triangles, "material_index", 1, np.int32)

    positions = basis @ linear.T + matrix[:3, 3]
    out_normals = _unit(normals @ normal_matrix.T)

    moved = []
    if keys:
        for key in keys:
            if key == me.shape_keys.reference_key:
                continue
            against = key.relative_key
            dp = (_get(key.data, "co", 3).astype(np.float64) - _get(against.data, "co", 3)) @ linear.T
            kn = np.array(key.normals_split_get(), dtype=np.float64).reshape(-1, 3)
            rn = np.array(against.normals_split_get(), dtype=np.float64).reshape(-1, 3)
            dn = _unit(kn @ normal_matrix.T) - _unit(rn @ normal_matrix.T)
            moved.append((key.name, dp, dn))

    influences = _influences(obj, me, armature, bone_index)

    for slot in np.unique(tri_material):
        mat = obj.material_slots[slot].material if slot < len(obj.material_slots) else None
        name = mat.name if mat else ""
        # One record per object and material: outfits show and hide objects
        _, out, out_keys = parts.setdefault((obj.name, name), (mat, bfxm.Mesh(part=obj.name), {}))
        tris = tri_loops[tri_material == slot]
        # Corners clockwise, as the game's meshes list them
        tris = tris if mirrored else tris[:, ::-1]
        loops = np.unique(tris)
        # One vertex for the corners that share a Blender vertex, normal and texture coordinate
        rows = np.column_stack((loop_vertex[loops], np.round(out_normals[loops] * 1e4).astype(np.int64),
                                np.round(uvs[loops] * 1e6).astype(np.int64)))
        _, first, inverse = np.unique(rows, axis=0, return_index=True, return_inverse=True)
        inverse = inverse.reshape(-1)
        chosen = loops[first]
        base = len(out.vertices)
        where = np.full(len(me.loops), -1, dtype=np.int64)
        where[loops] = inverse + base

        vertices = loop_vertex[chosen]
        st = uvs[chosen].astype(np.float64)
        st[:, 1] = 1.0 - st[:, 1]
        out.vertices.extend(map(tuple, _engine(positions[vertices]).tolist()))
        out.normals.extend(map(tuple, _engine(out_normals[chosen]).tolist()))
        out.vertex_st.extend(map(tuple, st.tolist()))
        for a, b, c in where[tris].tolist():
            out.faces.append([(i, *out.vertex_st[i]) for i in (a, b, c)])
        out.flatshade.extend([False] * len(tris))
        if influences is not None:
            out.skin.extend(influences[v] for v in vertices.tolist())
        for key_name, dp, dn in moved:
            p, n = _engine(dp[vertices]), _engine(dn[chosen])
            hit = np.nonzero((np.abs(p).max(axis=1) > MOVED) | (np.abs(n).max(axis=1) > 1e-3))[0]
            # A key whose own vertices don't move here only has noise in its normals
            if not len(hit) or np.abs(p).max() <= MOVED:
                continue
            key = out_keys.setdefault(key_name, bfxm.ShapeKey(key_name))
            key.deltas.extend((i + base, tuple(dpi), tuple(dni)) for i, dpi, dni in
                              zip(hit.tolist(), p[hit].tolist(), n[hit].tolist()))


def export_animated(path, objects, armature=None, relative_to=None):
    """Writes a character: one record per object and material, the skeleton and shape keys.
    Returns (images used, warnings)."""
    relative_to = relative_to if relative_to is not None else Matrix.Identity(4)
    warnings = []
    pose = armature.data.pose_position if armature else None
    if armature:
        # Places things carried by bones as they are at rest
        armature.data.pose_position = "REST"
    try:
        bpy.context.view_layer.update()
        bones = skeleton(armature, relative_to) if armature else []
        if armature:
            carried_bones(objects, armature, bones, relative_to)
        bone_index = {b.name: n for n, b in enumerate(bones)}
        parts = {}
        for obj in objects:
            _add_object(obj, relative_to, armature, bone_index, parts, warnings)
    finally:
        if armature:
            armature.data.pose_position = pose
            bpy.context.view_layer.update()
    meshes = []
    for mat, mesh, keys in parts.values():
        mesh_convert.mesh_settings(mat, mesh)
        mesh.keys = list(keys.values())
        meshes.append(mesh)
    bfxm.write(path, meshes, bones)
    images = {}
    for obj in objects:
        for slot in obj.material_slots:
            for image in mesh_convert.material_textures(slot.material).values():
                images[mesh_convert.image_file_name(image)] = image
    return images, warnings

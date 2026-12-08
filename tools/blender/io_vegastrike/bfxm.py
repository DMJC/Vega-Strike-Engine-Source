# SPDX-License-Identifier: GPL-3.0-or-later
# Vega Strike Blender tools: reading and writing BFXM, the engine's binary mesh format.
#
# Pure Python (no bpy), so it can be tested on its own. Follows what the engine's
# writer (engine/objconv/mesher/to_BFXM.cpp) produces and its reader
# (libraries/gfx_generic/mesh_bxm.cpp) accepts:
#
#   file    = superheader, records...
#   record  = header, meshes...   (one record per material: the mesh, then its LODs)
#   mesh    = header (material, flags), variable attributes (textures, LODs...), geometry,
#             animation blocks
#
# Animation is in blocks (tag, length of the data in bytes, data), which engines
# that don't know them skip: SKIN and MRPH after a mesh's geometry, SKEL after the
# last record. libraries/gfx_generic/mesh_animation.h describes them.
#
# Everything is little-endian 32-bit. Coordinates are the engine's (x, y, z);
# texture coordinates are as stored (t = 0 is the top row of the image).

import struct
from dataclasses import dataclass, field
from typing import List, Optional, Tuple

VERSION = 20                    # what the engine's converter writes
SUPERHEADER_LENGTH = 4 + 9 * 4
MESH_HEADER_LENGTH = 11 * 4 + 20 * 4

# Texture kinds (libraries/gfx_generic/mesh_io.h)
ALPHAMAP, ANIMATION, TEXTURE, TECHNIQUE = 0, 1, 2, 3

# Texture slots (decal indices) as the game's techniques use them
SLOT_DIFFUSE, SLOT_SPECULAR, SLOT_DAMAGE, SLOT_GLOW, SLOT_NORMAL = 0, 1, 2, 3, 4
SLOT_NAMES = {SLOT_DIFFUSE: "diffuse", SLOT_SPECULAR: "specular", SLOT_DAMAGE: "damage",
              SLOT_GLOW: "glow", SLOT_NORMAL: "normal"}

# Blend factors (engine/src/gfxlib_struct.h BLENDFUNC)
ZERO, ONE, SRCALPHA, INVSRCALPHA = 1, 2, 5, 6


class BFXMError(Exception):
    pass


@dataclass
class Texture:
    name: str
    index: int = 0              # slot: SLOT_DIFFUSE ...
    kind: int = TEXTURE


@dataclass
class Material:
    power: float = 60.0
    ambient: Tuple[float, float, float, float] = (1.0, 1.0, 1.0, 1.0)
    diffuse: Tuple[float, float, float, float] = (1.0, 1.0, 1.0, 1.0)
    emissive: Tuple[float, float, float, float] = (0.0, 0.0, 0.0, 1.0)
    specular: Tuple[float, float, float, float] = (1.0, 1.0, 1.0, 1.0)


@dataclass
class Bone:
    name: str
    parent: int = -1                    # index of an earlier bone
    rest: Tuple[float, ...] = (1.0, 0.0, 0.0, 0.0, 0.0, 1.0, 0.0, 0.0, 0.0, 0.0, 1.0, 0.0)


@dataclass
class ShapeKey:
    name: str
    # (vertex, (position change), (normal change)) for each vertex it moves
    deltas: List[Tuple[int, Tuple[float, float, float], Tuple[float, float, float]]] = field(default_factory=list)


@dataclass
class Mesh:
    """One mesh: geometry with a single material. Faces are lists of corners,
    each corner (vertex index, s, t); triangles and quads."""
    vertices: List[Tuple[float, float, float]] = field(default_factory=list)
    normals: List[Tuple[float, float, float]] = field(default_factory=list)
    # Per-vertex texture coordinates (unused by the game, which takes each
    # corner's own; kept so files round-trip unchanged)
    vertex_st: List[Tuple[float, float]] = field(default_factory=list)
    faces: List[List[Tuple[int, float, float]]] = field(default_factory=list)
    flatshade: List[bool] = field(default_factory=list)
    material: Material = field(default_factory=Material)
    textures: List[Texture] = field(default_factory=list)
    detail_texture: str = ""
    technique: str = ""
    scale: float = 1.0
    reverse: int = 0
    force_texture: int = 0
    share_vertex: int = 0
    polygon_offset: float = 0.0
    blend_src: int = ONE
    blend_dst: int = ZERO
    cullface: int = 1
    lighting: int = 1
    reflect: int = 1
    use_normals: int = 1
    alpha_test: float = 0.0
    # Older files have no alpha test field in the mesh header (120 bytes, not 124)
    header_has_alpha_test: bool = True
    # For a top-level mesh: (size, mesh) for each level of detail, coarser further out
    lods: List[Tuple[float, "Mesh"]] = field(default_factory=list)

    # Animation: per vertex, up to four (bone index, weight); and shape keys. Such a
    # mesh has triangles only, and each vertex one texture coordinate (vertex_st)
    skin: List[List[Tuple[int, float]]] = field(default_factory=list)
    keys: List[ShapeKey] = field(default_factory=list)
    part: str = ""                      # the part of the model it is, for outfits

    def texture(self, slot):
        for t in self.textures:
            if t.index == slot and t.kind == TEXTURE:
                return t.name
        return None


# ---------------------------------------------------------------- reading

class _Reader:
    def __init__(self, data: bytes):
        self.data = data
        self.pos = 0

    def int(self):
        (v,) = struct.unpack_from("<I", self.data, self.pos)
        self.pos += 4
        return v

    def sint(self):
        (v,) = struct.unpack_from("<i", self.data, self.pos)
        self.pos += 4
        return v

    def float(self):
        (v,) = struct.unpack_from("<f", self.data, self.pos)
        self.pos += 4
        return v

    def floats(self, n):
        v = struct.unpack_from("<%df" % n, self.data, self.pos)
        self.pos += 4 * n
        return v

    def string(self):
        n = self.int()
        s = self.data[self.pos:self.pos + n].decode("latin-1")
        self.pos += n + ((4 - n % 4) % 4)
        return s

    def corner(self):
        index = self.int()
        s, t = self.floats(2)
        return (index, s, t)


def _read_mesh(r: _Reader) -> Tuple[Mesh, List[Tuple[float, int]]]:
    m = Mesh()
    begin = r.pos
    header_length = r.int()
    mesh_length = r.int()
    m.scale = r.float()
    m.reverse = r.int()
    m.force_texture = r.int()
    m.share_vertex = r.int()
    m.polygon_offset = r.float()
    m.blend_src = r.int()
    m.blend_dst = r.int()
    mat = Material()
    mat.power = r.float()
    mat.ambient = r.floats(4)
    mat.diffuse = r.floats(4)
    mat.emissive = r.floats(4)
    mat.specular = r.floats(4)
    m.material = mat
    m.cullface = r.int()
    m.lighting = r.int()
    m.reflect = r.int()
    m.use_normals = r.int()
    m.header_has_alpha_test = header_length > 30 * 4
    if m.header_has_alpha_test:
        m.alpha_test = r.float()
    r.pos = begin + header_length

    # Variable-length attributes
    attributes_begin = r.pos
    attributes_length = r.int()
    m.detail_texture = r.string()
    for _ in range(r.int()):            # detail planes
        r.floats(3)
    for _ in range(r.int()):
        kind = r.int()
        index = r.int()
        name = r.string()
        if kind == TECHNIQUE:
            m.technique = name
        else:
            m.textures.append(Texture(name, index, kind))
    for _ in range(r.int()):            # logos
        r.floats(3)
        r.int()
        for _ in range(r.int()):
            r.int()
            r.float()
    lod_refs = []
    for _ in range(r.int()):
        size = r.float()
        lod_refs.append((size, r.int()))
    for _ in range(r.int()):            # animations (not imported)
        r.string()
        r.float()
        for _ in range(r.int()):
            r.int()
    r.pos = attributes_begin + attributes_length

    # Geometry
    count = r.int()
    for _ in range(count):
        x, y, z, i, j, k, s, t = r.floats(8)
        m.vertices.append((x, y, z))
        m.normals.append((i, j, k))
        m.vertex_st.append((s, t))
    for _ in range(r.int()):            # lines: skipped
        r.int()
        r.corner()
        r.corner()
    for _ in range(r.int()):
        flat = r.int()
        m.faces.append([r.corner() for _ in range(3)])
        m.flatshade.append(bool(flat))
    for _ in range(r.int()):
        flat = r.int()
        m.faces.append([r.corner() for _ in range(4)])
        m.flatshade.append(bool(flat))
    for _ in range(r.int()):            # line strips: skipped
        n = r.int()
        r.int()
        for _ in range(n):
            r.corner()
    for _ in range(r.int()):            # triangle strips
        n = r.int()
        flat = bool(r.int())
        strip = [r.corner() for _ in range(n)]
        for a in range(n - 2):
            tri = [strip[a], strip[a + 1], strip[a + 2]] if a % 2 == 0 else [strip[a + 1], strip[a], strip[a + 2]]
            m.faces.append(tri)
            m.flatshade.append(flat)
    for _ in range(r.int()):            # triangle fans
        n = r.int()
        flat = bool(r.int())
        fan = [r.corner() for _ in range(n)]
        for a in range(1, n - 1):
            m.faces.append([fan[0], fan[a], fan[a + 1]])
            m.flatshade.append(flat)
    for _ in range(r.int()):            # quad strips
        n = r.int()
        flat = bool(r.int())
        strip = [r.corner() for _ in range(n)]
        for a in range(0, n - 3, 2):
            m.faces.append([strip[a], strip[a + 1], strip[a + 3], strip[a + 2]])
            m.flatshade.append(flat)
    for tag, block in _blocks(r, begin + mesh_length):
        if tag == b"SKIN":
            for _ in range(block.int()):
                indices = struct.unpack_from("4B", block.data, block.pos)
                weights = struct.unpack_from("4B", block.data, block.pos + 4)
                block.pos += 8
                m.skin.append([(i, w / 255.0) for i, w in zip(indices, weights) if w])
        elif tag == b"MRPH":
            for _ in range(block.int()):
                key = ShapeKey(block.string())
                for _ in range(block.int()):
                    vertex = block.int()
                    key.deltas.append((vertex, block.floats(3), block.floats(3)))
                m.keys.append(key)
        elif tag == b"PART":
            m.part = block.string()
    r.pos = begin + mesh_length
    return m, lod_refs


def _blocks(r: _Reader, end):
    """The animation blocks from here to `end`"""
    end = min(end, len(r.data))
    while r.pos + 8 <= end:
        tag = r.data[r.pos:r.pos + 4]
        (length,) = struct.unpack_from("<I", r.data, r.pos + 4)
        if length % 4 or r.pos + 8 + length > end:
            return
        yield tag, _Reader(r.data[r.pos + 8:r.pos + 8 + length])
        r.pos += 8 + length


def read_skeleton(path) -> List[Bone]:
    """The bones of a BFXM file, if it has any"""
    with open(path, "rb") as f:
        data = f.read()
    if data[:4] != b"BFXM":
        raise BFXMError("not a BFXM file")
    r = _Reader(data)
    r.pos = 12
    start = r.int()
    r.pos = 12 + 5 * 4
    records = r.int()
    r.pos = start
    for _ in range(records):
        r.pos += struct.unpack_from("<I", data, r.pos + 4)[0]
    bones = []
    for tag, block in _blocks(r, len(data)):
        if tag == b"SKEL":
            for _ in range(block.int()):
                bones.append(Bone(block.string(), block.sint(), block.floats(12)))
    return bones


def read(path) -> List[Mesh]:
    """The top-level meshes of a BFXM file (one per material), each with its LODs."""
    with open(path, "rb") as f:
        return read_bytes(f.read())


def read_bytes(data: bytes) -> List[Mesh]:
    if data[:4] != b"BFXM":
        raise BFXMError("not a BFXM file")
    r = _Reader(data)
    r.pos = 4
    r.int()                             # version
    r.int()                             # file length
    superheader_length = r.int()
    r.pos += 4 * 4                      # fields per vertex/polygon/reference/animation
    records = r.int()
    r.pos = superheader_length
    out = []
    for _ in range(records):
        begin = r.pos
        header_length = r.int()
        record_length = r.int()
        count = r.int()
        r.pos = begin + header_length
        meshes = []
        lods = []
        for i in range(count):
            mesh, refs = _read_mesh(r)
            meshes.append(mesh)
            if i == 0:
                lods = refs
        top = meshes[0]
        for size, ref in lods:
            if 0 < ref < len(meshes):
                top.lods.append((size, meshes[ref]))
        out.append(top)
        r.pos = begin + record_length
    return out


# ---------------------------------------------------------------- writing

class _Writer:
    def __init__(self):
        self.parts = []
        self.length = 0

    def raw(self, b):
        self.parts.append(b)
        self.length += len(b)

    def int(self, v):
        self.raw(struct.pack("<I", int(v) & 0xFFFFFFFF))

    def float(self, v):
        self.raw(struct.pack("<f", float(v)))

    def floats(self, vs):
        self.raw(struct.pack("<%df" % len(vs), *[float(v) for v in vs]))

    def string(self, s):
        b = s.encode("latin-1", "replace")
        self.int(len(b))
        self.raw(b + b"\0" * ((4 - len(b) % 4) % 4))

    def bytes(self):
        return b"".join(self.parts)


def _normalised(rgba):
    """The converter scales colours brighter than 1 back into range."""
    r, g, b, a = rgba
    biggest = max(r, g, b, a)
    if biggest > 1:
        r, g, b = r / biggest, g / biggest, b / biggest
        if a > 1:
            a /= biggest
    return (r, g, b, a)


def _mesh_bytes(m: Mesh, lod_count: int) -> bytes:
    attributes = _Writer()
    attributes.string(m.detail_texture)
    attributes.int(0)                   # detail planes
    textures = list(m.textures)
    if m.technique:
        textures.append(Texture(m.technique, 0, TECHNIQUE))
    attributes.int(len(textures))
    for t in textures:
        attributes.int(t.kind)
        attributes.int(t.index)
        attributes.string(t.name)
    attributes.int(0)                   # logos
    attributes.int(lod_count)
    for n, (size, _) in enumerate(m.lods[:lod_count]):
        attributes.float(size)
        attributes.int(n + 1)           # the LOD meshes follow this one in the record
    attributes.int(0)                   # animations

    geometry = _Writer()
    geometry.int(len(m.vertices))
    vertex_st = m.vertex_st if len(m.vertex_st) == len(m.vertices) else [(0.0, 0.0)] * len(m.vertices)
    for v, n, st in zip(m.vertices, m.normals, vertex_st):
        length = (n[0] * n[0] + n[1] * n[1] + n[2] * n[2]) ** 0.5
        if length > 0.0001 and abs(length - 1.0) > 1e-5:
            n = (n[0] / length, n[1] / length, n[2] / length)
        geometry.floats((v[0], v[1], v[2], n[0], n[1], n[2], st[0], st[1]))
    geometry.int(0)                     # lines
    tris = [(f, s) for f, s in zip(m.faces, m.flatshade or [False] * len(m.faces)) if len(f) == 3]
    quads = [(f, s) for f, s in zip(m.faces, m.flatshade or [False] * len(m.faces)) if len(f) == 4]
    for group in (tris, quads):
        geometry.int(len(group))
        for face, flat in group:
            geometry.int(1 if flat else 0)
            for index, s, t in face:
                geometry.int(index)
                geometry.floats((s, t))
    for _ in range(4):                  # line strips, triangle strips, fans, quad strips
        geometry.int(0)
    if m.skin or m.keys or m.part:
        if quads:
            raise BFXMError("an animated mesh must be all triangles")
        geometry.raw(_animation_bytes(m))

    header = _Writer()
    mat = m.material
    attributes_bytes = attributes.bytes()
    geometry_bytes = geometry.bytes()
    with_alpha_test = m.header_has_alpha_test or m.alpha_test != 0.0
    header_length = MESH_HEADER_LENGTH if with_alpha_test else MESH_HEADER_LENGTH - 4
    total = header_length + 4 + len(attributes_bytes) + len(geometry_bytes)
    header.int(header_length)
    header.int(total)
    header.float(m.scale)
    header.int(m.reverse)
    header.int(m.force_texture)
    header.int(m.share_vertex)
    header.float(m.polygon_offset)
    header.int(m.blend_src)
    header.int(m.blend_dst)
    header.float(mat.power)
    for rgba in (mat.ambient, mat.diffuse, mat.emissive, mat.specular):
        header.floats(_normalised(rgba))
    header.int(m.cullface)
    header.int(m.lighting)
    header.int(m.reflect)
    header.int(m.use_normals)
    if with_alpha_test:
        header.float(m.alpha_test)
    out = _Writer()
    out.raw(header.bytes())
    out.int(4 + len(attributes_bytes))  # attributes length, counting this field
    out.raw(attributes_bytes)
    out.raw(geometry_bytes)
    return out.bytes()


def _block(tag, content: _Writer) -> bytes:
    data = content.bytes()
    return tag + struct.pack("<I", len(data)) + data


def _skin_bytes(influences) -> bytes:
    """One vertex: four bone indices and four weights, in bytes adding up to 255"""
    best = sorted(((w, i) for i, w in influences if w > 0.0), reverse=True)[:4]
    total = sum(w for w, _ in best)
    indices, weights = [0] * 4, [0] * 4
    if total > 0.0:
        for n, (w, i) in enumerate(best):
            indices[n] = i
            weights[n] = int(round(255.0 * w / total))
        weights[0] += 255 - sum(weights)
    return struct.pack("8B", *indices, *weights)


def _animation_bytes(m: Mesh) -> bytes:
    out = b""
    if m.skin:
        if len(m.skin) != len(m.vertices):
            raise BFXMError("a skinned mesh needs weights for every vertex")
        block = _Writer()
        block.int(len(m.skin))
        block.raw(b"".join(_skin_bytes(v) for v in m.skin))
        out += _block(b"SKIN", block)
    if m.keys:
        block = _Writer()
        block.int(len(m.keys))
        for key in m.keys:
            block.string(key.name)
            block.int(len(key.deltas))
            block.raw(b"".join(struct.pack("<I6f", v, *p, *n) for v, p, n in key.deltas))
        out += _block(b"MRPH", block)
    if m.part:
        block = _Writer()
        block.string(m.part)
        out += _block(b"PART", block)
    return out


def _skeleton_bytes(bones: List[Bone]) -> bytes:
    if not bones:
        return b""
    if len(bones) > 256:
        raise BFXMError("a model can have up to 256 bones")
    block = _Writer()
    block.int(len(bones))
    for n, bone in enumerate(bones):
        if bone.parent >= n:
            raise BFXMError("bone %s comes before its parent" % bone.name)
        block.string(bone.name)
        block.int(bone.parent)
        block.floats(bone.rest)
    return _block(b"SKEL", block)


def _split_polygons(m: Mesh) -> Mesh:
    """BFXM holds triangles and quads: anything bigger becomes a fan of triangles."""
    if all(len(f) in (3, 4) for f in m.faces):
        return m
    faces, flats = [], []
    for face, flat in zip(m.faces, m.flatshade or [False] * len(m.faces)):
        if len(face) in (3, 4):
            faces.append(face)
            flats.append(flat)
        else:
            for a in range(1, len(face) - 1):
                faces.append([face[0], face[a], face[a + 1]])
                flats.append(flat)
    m.faces, m.flatshade = faces, flats
    return m


def write_bytes(meshes: List[Mesh], bones: List[Bone] = ()) -> bytes:
    records = []
    for top in meshes:
        top = _split_polygons(top)
        lods = [(size, _split_polygons(lod)) for size, lod in top.lods]
        top.lods = lods
        body = _Writer()
        body.raw(_mesh_bytes(top, len(lods)))
        for _, lod in lods:
            lod.lods = []
            body.raw(_mesh_bytes(lod, 0))
        record = _Writer()
        body_bytes = body.bytes()
        record.int(12)
        record.int(12 + len(body_bytes))
        record.int(1 + len(lods))
        record.raw(body_bytes)
        records.append(record.bytes())
    content = b"".join(records) + _skeleton_bytes(bones)
    head = _Writer()
    head.raw(b"BFXM")
    head.int(VERSION)
    head.int(SUPERHEADER_LENGTH + len(content))
    head.int(SUPERHEADER_LENGTH)
    for v in (8, 1, 3, 1):              # fields per vertex, polygon, referenced vertex, animation
        head.int(v)
    head.int(len(meshes))
    head.int(1)                         # fields per animation definition
    return head.bytes() + content


def write(path, meshes: List[Mesh], bones: List[Bone] = ()):
    data = write_bytes(meshes, bones)
    with open(path, "wb") as f:
        f.write(data)

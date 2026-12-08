/*
 * mesh_animation.h
 *
 * Vega Strike - Space Simulation, Combat and Trading
 * Copyright (C) 2001-2026 The Vega Strike Contributors:
 * Project creator: Daniel Horn
 * Original development team: As listed in the AUTHORS file
 * Current development team: Roy Falk, Benjamen R. Meyer, Stephen G. Tuggy
 *
 *
 * https://github.com/vegastrike/Vega-Strike-Engine-Source
 *
 * This file is part of Vega Strike.
 *
 * Vega Strike is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 2 of the License, or
 * (at your option) any later version.
 *
 * Vega Strike is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with Vega Strike.  If not, see <https://www.gnu.org/licenses/>.
 */
#ifndef VEGA_STRIKE_LIBRARIES_GFX_GENERIC_MESH_ANIMATION_H
#define VEGA_STRIKE_LIBRARIES_GFX_GENERIC_MESH_ANIMATION_H

/**
 * Animation data of a BFXM mesh: bone weights and shape keys.
 *
 * It is stored in tagged blocks (tag, length of the data in bytes, data; all
 * in 32-bit little-endian words) that loaders without animation skip:
 *
 *  after a mesh's geometry, within the mesh's length:
 *   SKIN  vertex count, then per vertex four bone indices (bytes) and four
 *         weights (bytes, 255 = 1). All weights 0: the vertex is not skinned.
 *   MRPH  key count, then per key: name, count of vertices it moves, and for
 *         each the vertex index, position change and normal change (floats)
 *   PART  the name of the part of the model (its Blender object)
 *  after the last record of the file:
 *   SKEL  bone count, then per bone (parents first): name, parent (-1 = none),
 *         rest matrix from bone to model space (three rows of four floats)
 *
 * A string is its length, then its bytes padded to a whole word. An animated
 * mesh has triangles only, and each of its vertices has one normal and one
 * texture coordinate, so the file's vertices are the ones drawn.
 */

#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

#include "src/gfxlib_struct.h"

/// Three rows of four: rotation/scale and translation
struct BoneMatrix {
    std::array<float, 12> m{1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0};

    BoneMatrix operator*(const BoneMatrix &b) const;
    BoneMatrix Inverse() const;
};

struct MeshSkeleton {
    struct Bone {
        std::string name;
        int parent = -1;
        BoneMatrix rest;            // bone to model space
        BoneMatrix inverse_rest;
    };
    std::vector<Bone> bones;

    int Find(const std::string &name) const;
};

/// What an animated model is doing: how far its bones are turned and its shape keys on
class MeshPose {
public:
    void Reset();
    void SetKey(const std::string &key, float weight);
    float Key(const std::string &key) const;
    /// Adds to a key, up to fully on
    void AddKey(const std::string &key, float weight);
    /// Turns a bone about its own head by angles (radians) around the model's
    /// axes: pitch about x, then yaw about y, then roll about z; and moves it
    void SetBone(const std::string &bone, const Vector &angles, const Vector &offset);
    /// Adds to a bone's angles and offset
    void AddBone(const std::string &bone, const Vector &angles, const Vector &offset);
    /// The matrices that take rest positions to posed ones, scaled as the mesh is
    std::vector<BoneMatrix> Palette(const MeshSkeleton &skeleton, float scale) const;

private:
    struct BonePose {
        Vector angles{0, 0, 0};
        Vector offset{0, 0, 0};
    };
    std::unordered_map<std::string, float> keys_;
    std::unordered_map<std::string, BonePose> bones_;
};

struct MeshAnimation {
    struct Delta {
        uint32_t vertex;
        float position[3];
        float normal[3];
    };
    struct Key {
        std::string name;
        std::vector<Delta> deltas;
    };
    std::string part;
    /// Per vertex: the packed indices and weights, or empty when not skinned
    std::vector<std::array<uint32_t, 2>> skin;
    std::vector<Key> keys;
    std::shared_ptr<MeshSkeleton> skeleton;
    float scale = 1.0f;
    /// The vertices as loaded (cleared once they are on the GPU)
    std::vector<GFXVertex> rest;
    /// The renderer's own data
    std::shared_ptr<void> gpu;
};

/// Reads the blocks after a mesh's geometry; null if it has no animation (or
/// it is not valid, which is logged)
std::shared_ptr<MeshAnimation> ReadMeshAnimation(const void *data, size_t words, size_t vertex_count,
        const std::string &what);
/// Reads the blocks after the records; null if there is no skeleton
std::shared_ptr<MeshSkeleton> ReadMeshSkeleton(const void *data, size_t words, const std::string &what);

#endif //VEGA_STRIKE_LIBRARIES_GFX_GENERIC_MESH_ANIMATION_H

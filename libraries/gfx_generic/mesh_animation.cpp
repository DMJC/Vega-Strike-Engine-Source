/*
 * mesh_animation.cpp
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
#include "gfx_generic/mesh_animation.h"

#include <algorithm>
#include <cmath>
#include <cstring>

#include "src/endianness.h"
#include "src/vs_logging.h"

BoneMatrix BoneMatrix::operator*(const BoneMatrix &b) const {
    BoneMatrix r;
    for (int row = 0; row < 3; ++row) {
        for (int col = 0; col < 4; ++col) {
            float v = (col == 3) ? m[row * 4 + 3] : 0.0f;
            for (int k = 0; k < 3; ++k) {
                v += m[row * 4 + k] * b.m[k * 4 + col];
            }
            r.m[row * 4 + col] = v;
        }
    }
    return r;
}

BoneMatrix BoneMatrix::Inverse() const {
    const auto a = [this](int row, int col) { return m[row * 4 + col]; };
    BoneMatrix r;
    const float det = a(0, 0) * (a(1, 1) * a(2, 2) - a(1, 2) * a(2, 1))
            - a(0, 1) * (a(1, 0) * a(2, 2) - a(1, 2) * a(2, 0))
            + a(0, 2) * (a(1, 0) * a(2, 1) - a(1, 1) * a(2, 0));
    if (std::fabs(det) < 1e-20f) {
        return r;
    }
    for (int row = 0; row < 3; ++row) {
        for (int col = 0; col < 3; ++col) {
            // The cofactor of (col, row), with the sign folded into the cyclic indices
            const int r1 = (col + 1) % 3, r2 = (col + 2) % 3;
            const int c1 = (row + 1) % 3, c2 = (row + 2) % 3;
            r.m[row * 4 + col] = (a(r1, c1) * a(r2, c2) - a(r1, c2) * a(r2, c1)) / det;
        }
    }
    for (int row = 0; row < 3; ++row) {
        r.m[row * 4 + 3] = -(r.m[row * 4] * a(0, 3) + r.m[row * 4 + 1] * a(1, 3) + r.m[row * 4 + 2] * a(2, 3));
    }
    return r;
}

int MeshSkeleton::Find(const std::string &name) const {
    for (size_t i = 0; i < bones.size(); ++i) {
        if (bones[i].name == name) {
            return static_cast<int>(i);
        }
    }
    return -1;
}

void MeshPose::Reset() {
    keys_.clear();
    bones_.clear();
}

void MeshPose::SetKey(const std::string &key, float weight) {
    keys_[key] = weight;
}

void MeshPose::AddKey(const std::string &key, float weight) {
    float &value = keys_[key];
    value = std::min(std::max(value, 1.0f), value + weight);
}

float MeshPose::Key(const std::string &key) const {
    const auto found = keys_.find(key);
    return found == keys_.end() ? 0.0f : found->second;
}

void MeshPose::SetBone(const std::string &bone, const Vector &angles, const Vector &offset) {
    bones_[bone] = BonePose{angles, offset};
}

void MeshPose::AddBone(const std::string &bone, const Vector &angles, const Vector &offset) {
    BonePose &pose = bones_[bone];
    pose.angles = pose.angles + angles;
    pose.offset = pose.offset + offset;
}

std::vector<BoneMatrix> MeshPose::Palette(const MeshSkeleton &skeleton, float scale) const {
    std::vector<BoneMatrix> palette(skeleton.bones.size());
    for (size_t i = 0; i < skeleton.bones.size(); ++i) {
        const MeshSkeleton::Bone &bone = skeleton.bones[i];
        BoneMatrix turn;
        const auto posed = bones_.find(bone.name);
        if (posed != bones_.end()) {
            const Vector &a = posed->second.angles;
            const float cx = std::cos(a.i), sx = std::sin(a.i);
            const float cy = std::cos(a.j), sy = std::sin(a.j);
            const float cz = std::cos(a.k), sz = std::sin(a.k);
            BoneMatrix x, y, z;
            x.m = {1, 0, 0, 0, 0, cx, -sx, 0, 0, sx, cx, 0};
            y.m = {cy, 0, sy, 0, 0, 1, 0, 0, -sy, 0, cy, 0};
            z.m = {cz, -sz, 0, 0, sz, cz, 0, 0, 0, 0, 1, 0};
            turn = z * y * x;
            // About the bone's head
            const float head[3] = {bone.rest.m[3], bone.rest.m[7], bone.rest.m[11]};
            const float offset[3] = {posed->second.offset.i, posed->second.offset.j, posed->second.offset.k};
            for (int row = 0; row < 3; ++row) {
                turn.m[row * 4 + 3] = head[row] + offset[row] - (turn.m[row * 4] * head[0]
                        + turn.m[row * 4 + 1] * head[1] + turn.m[row * 4 + 2] * head[2]);
            }
        }
        // Parents come first (checked when read)
        palette[i] = bone.parent >= 0 ? palette[bone.parent] * turn : turn;
    }
    for (BoneMatrix &matrix : palette) {
        for (int row = 0; row < 3; ++row) {
            matrix.m[row * 4 + 3] *= scale;
        }
    }
    return palette;
}

namespace {

/// Bounds-checked reading of little-endian words; after a read past the end, ok is false
class Reader {
public:
    Reader(const unsigned char *data, size_t bytes) : data_(data), bytes_(bytes) {
    }

    bool ok = true;

    size_t Left() const {
        return bytes_ - pos_;
    }
    uint32_t Int() {
        uint32_t v = 0;
        if (!Need(4)) {
            return 0;
        }
        std::memcpy(&v, data_ + pos_, 4);
        pos_ += 4;
        return VSSwapHostIntToLittle(v);
    }
    float Float() {
        const uint32_t v = Int();
        float f;
        std::memcpy(&f, &v, 4);
        return f;
    }
    std::string String() {
        const size_t length = Int();
        if (length > Left() || !Need((length + 3) / 4 * 4)) {
            ok = false;
            return std::string();
        }
        std::string s(reinterpret_cast<const char *>(data_ + pos_), length);
        pos_ += (length + 3) / 4 * 4;
        return s;
    }
    const unsigned char *Bytes(size_t count) {
        if (!Need(count)) {
            return nullptr;
        }
        const unsigned char *p = data_ + pos_;
        pos_ += count;
        return p;
    }
    /// Is there room for `count` items of `size` bytes each?
    bool Fits(uint32_t count, size_t size) {
        if (count > Left() / size) {
            ok = false;
        }
        return ok;
    }

private:
    bool Need(size_t bytes) {
        if (!ok || bytes > Left()) {
            ok = false;
            return false;
        }
        return true;
    }

    const unsigned char *data_;
    size_t bytes_;
    size_t pos_ = 0;
};

constexpr uint32_t Tag(char a, char b, char c, char d) {
    return static_cast<uint32_t>(a) | static_cast<uint32_t>(b) << 8 | static_cast<uint32_t>(c) << 16
            | static_cast<uint32_t>(d) << 24;
}

/// Calls handle(tag, block) for every block; stops at anything that is not one
template<typename F>
void ForEachBlock(const void *data, size_t words, F handle) {
    Reader reader(static_cast<const unsigned char *>(data), words * 4);
    while (reader.Left() >= 8) {
        const uint32_t tag = reader.Int();
        const uint32_t length = reader.Int();
        if (length % 4 != 0 || length > reader.Left()) {
            return;
        }
        handle(tag, Reader(reader.Bytes(length), length));
    }
}

} // namespace

std::shared_ptr<MeshAnimation> ReadMeshAnimation(const void *data, size_t words, size_t vertex_count,
        const std::string &what) {
    auto animation = std::make_shared<MeshAnimation>();
    bool valid = true;
    ForEachBlock(data, words, [&](uint32_t tag, Reader block) {
        if (tag == Tag('S', 'K', 'I', 'N')) {
            const uint32_t count = block.Int();
            if (count != vertex_count || !block.Fits(count, 8)) {
                valid = false;
                return;
            }
            animation->skin.resize(count);
            for (auto &vertex : animation->skin) {
                vertex[0] = block.Int();
                vertex[1] = block.Int();
            }
        } else if (tag == Tag('M', 'R', 'P', 'H')) {
            const uint32_t count = block.Int();
            for (uint32_t k = 0; k < count && block.ok; ++k) {
                MeshAnimation::Key key;
                key.name = block.String();
                const uint32_t moved = block.Int();
                if (!block.Fits(moved, sizeof(MeshAnimation::Delta))) {
                    break;
                }
                key.deltas.resize(moved);
                for (MeshAnimation::Delta &delta : key.deltas) {
                    delta.vertex = block.Int();
                    for (float &f : delta.position) {
                        f = block.Float();
                    }
                    for (float &f : delta.normal) {
                        f = block.Float();
                    }
                    valid = valid && delta.vertex < vertex_count;
                }
                animation->keys.push_back(std::move(key));
            }
        } else if (tag == Tag('P', 'A', 'R', 'T')) {
            animation->part = block.String();
        }
        valid = valid && block.ok;
    });
    if (!valid) {
        VS_LOG(error, (boost::format("Mesh %1%: damaged animation data, ignored") % what));
        return nullptr;
    }
    if (animation->skin.empty() && animation->keys.empty() && animation->part.empty()) {
        return nullptr;
    }
    return animation;
}

std::shared_ptr<MeshSkeleton> ReadMeshSkeleton(const void *data, size_t words, const std::string &what) {
    std::shared_ptr<MeshSkeleton> skeleton;
    ForEachBlock(data, words, [&](uint32_t tag, Reader block) {
        if (tag != Tag('S', 'K', 'E', 'L')) {
            return;
        }
        auto read = std::make_shared<MeshSkeleton>();
        const uint32_t count = block.Int();
        bool valid = count <= 256;      // bone indices are bytes
        for (uint32_t i = 0; valid && i < count; ++i) {
            MeshSkeleton::Bone bone;
            bone.name = block.String();
            bone.parent = static_cast<int32_t>(block.Int());
            for (float &f : bone.rest.m) {
                f = block.Float();
            }
            valid = block.ok && bone.parent >= -1 && bone.parent < static_cast<int>(i);
            bone.inverse_rest = bone.rest.Inverse();
            read->bones.push_back(std::move(bone));
        }
        if (valid) {
            skeleton = read;
        } else {
            VS_LOG(error, (boost::format("Mesh %1%: damaged skeleton, ignored") % what));
        }
    });
    return skeleton;
}

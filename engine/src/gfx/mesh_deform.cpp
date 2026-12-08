/*
 * mesh_deform.cpp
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
#include "gfx/mesh_deform.h"

#include <SDL3/SDL.h>

#include <algorithm>
#include <cstddef>
#include <vector>

#include "gfx_generic/mesh.h"
#include "gfx_generic/mesh_animation.h"
#include "gldrv/gl_globals.h"
#include "gldrv/gl_renderer.h"
#include "src/vs_logging.h"

namespace {

// The shader addresses vertices as floats
static_assert(sizeof(GFXVertex) == 12 * sizeof(float), "GFXVertex layout");
static_assert(offsetof(GFXVertex, i) == 2 * sizeof(float), "GFXVertex layout");
static_assert(offsetof(GFXVertex, x) == 5 * sizeof(float), "GFXVertex layout");
static_assert(offsetof(GFXVertex, tx) == 8 * sizeof(float), "GFXVertex layout");

const char *const kShader = R"(
layout(local_size_x = 64) in;
layout(std430, binding = 0) readonly buffer Rest { float rest[]; };
layout(std430, binding = 1) readonly buffer Skin { uvec2 skin[]; };
// For vertex v, deltas first[v] to first[v + 1]
layout(std430, binding = 2) readonly buffer First { uint first[]; };
struct Delta { uint key; float d[6]; };
layout(std430, binding = 3) readonly buffer Deltas { Delta deltas[]; };
layout(std430, binding = 4) readonly buffer Weights { float weights[]; };
layout(std430, binding = 5) readonly buffer Bones { vec4 bones[]; };
layout(std430, binding = 6) writeonly buffer Posed { float posed[]; };
uniform uint vertices;
uniform uint skinned;
uniform uint keyed;

vec3 rest3(uint at) { return vec3(rest[at], rest[at + 1u], rest[at + 2u]); }
vec3 unit(vec3 v, vec3 fallback) { float l = length(v); return l > 1e-8 ? v / l : fallback; }

void main() {
    uint v = gl_GlobalInvocationID.x;
    if (v >= vertices) { return; }
    uint at = v * 12u;
    vec3 n = rest3(at + 2u);
    vec3 p = rest3(at + 5u);
    vec3 t = rest3(at + 8u);
    vec3 n0 = n;
    if (keyed != 0u) {
        for (uint i = first[v]; i < first[v + 1u]; ++i) {
            float w = weights[deltas[i].key];
            p += w * vec3(deltas[i].d[0], deltas[i].d[1], deltas[i].d[2]);
            n += w * vec3(deltas[i].d[3], deltas[i].d[4], deltas[i].d[5]);
        }
        n = unit(n, n0);
        t = t - n * dot(n, t);
    }
    if (skinned != 0u) {
        uvec2 s = skin[v];
        vec4 w = unpackUnorm4x8(s.y);
        float total = w.x + w.y + w.z + w.w;
        if (total > 0.0) {
            vec4 r0 = vec4(0), r1 = vec4(0), r2 = vec4(0);
            for (int i = 0; i < 4; ++i) {
                uint b = ((s.x >> (8 * i)) & 255u) * 3u;
                float k = w[i] / total;
                if (k > 0.0) {
                    r0 += k * bones[b];
                    r1 += k * bones[b + 1u];
                    r2 += k * bones[b + 2u];
                }
            }
            p = vec3(dot(r0, vec4(p, 1)), dot(r1, vec4(p, 1)), dot(r2, vec4(p, 1)));
            n = vec3(dot(r0.xyz, n), dot(r1.xyz, n), dot(r2.xyz, n));
            t = vec3(dot(r0.xyz, t), dot(r1.xyz, t), dot(r2.xyz, t));
        }
    }
    n = unit(n, n0);
    t = unit(t, vec3(0));
    posed[at] = rest[at];
    posed[at + 1u] = rest[at + 1u];
    posed[at + 2u] = n.x; posed[at + 3u] = n.y; posed[at + 4u] = n.z;
    posed[at + 5u] = p.x; posed[at + 6u] = p.y; posed[at + 7u] = p.z;
    posed[at + 8u] = t.x; posed[at + 9u] = t.y; posed[at + 10u] = t.z;
    posed[at + 11u] = rest[at + 11u];
}
)";

struct GL {
    PFNGLDISPATCHCOMPUTEPROC DispatchCompute = nullptr;
    PFNGLMEMORYBARRIERPROC Barrier = nullptr;
    PFNGLBINDBUFFERBASEPROC BindBufferBase = nullptr;
    PFNGLPROGRAMUNIFORM1UIPROC ProgramUniform1ui = nullptr;
    GLuint program = 0;
    GLint vertices = -1, skinned = -1, keyed = -1;
};

template<typename F>
void Load(F &f, const char *name) {
    f = reinterpret_cast<F>(SDL_GL_GetProcAddress(name));
}

/// The compute program, built on first use; null when compute shaders cannot be used
const GL *Compute() {
    static GL gl;
    static bool tried = false;
    if (tried) {
        return gl.program != 0 ? &gl : nullptr;
    }
    tried = true;
    const vsgl::ContextProfile &profile = vsgl::CurrentProfile();
    if (!vsgl::VersionSatisfies(profile, profile.major, profile.minor) || profile.GLSLVersion() < 430) {
        VS_LOG(warning, "Animated meshes need OpenGL 4.3: they will not move");
        return nullptr;
    }
    Load(gl.DispatchCompute, "glDispatchCompute");
    Load(gl.Barrier, "glMemoryBarrier");
    Load(gl.BindBufferBase, "glBindBufferBase");
    Load(gl.ProgramUniform1ui, "glProgramUniform1ui");
    if (!gl.DispatchCompute || !gl.Barrier || !gl.BindBufferBase || !gl.ProgramUniform1ui) {
        VS_LOG(error, "Compute shader functions are missing: animated meshes will not move");
        return nullptr;
    }
    const std::string source = profile.GLSLVersionDirective() + "\n" + kShader;
    const char *text = source.c_str();
    char log[2048] = "";
    GLint ok = 0;
    const GLuint shader = (*glCreateShader_p)(GL_COMPUTE_SHADER);
    (*glShaderSource_p)(shader, 1, &text, nullptr);
    (*glCompileShader_p)(shader);
    (*glGetShaderiv_p)(shader, GL_COMPILE_STATUS, &ok);
    if (!ok) {
        (*glGetShaderInfoLog_p)(shader, sizeof(log), nullptr, log);
    } else {
        const GLuint program = (*glCreateProgram_p)();
        (*glAttachShader_p)(program, shader);
        (*glLinkProgram_p)(program);
        (*glGetProgramiv_p)(program, GL_LINK_STATUS, &ok);
        if (ok) {
            gl.program = program;
            gl.vertices = (*glGetUniformLocation_p)(program, "vertices");
            gl.skinned = (*glGetUniformLocation_p)(program, "skinned");
            gl.keyed = (*glGetUniformLocation_p)(program, "keyed");
        } else {
            (*glGetProgramInfoLog_p)(program, sizeof(log), nullptr, log);
            (*glDeleteProgram_p)(program);
        }
    }
    (*glDeleteShader_p)(shader);
    if (gl.program == 0) {
        VS_LOG(error, (boost::format("Mesh deformation shader: %1%") % log));
        return nullptr;
    }
    return &gl;
}

/// A mesh's buffers for the shader
struct Buffers {
    enum { kRest, kSkin, kFirst, kDeltas, kWeights, kBones, kCount };
    GLuint names[kCount] = {};
    GLuint vertex_count = 0;
    bool skinned = false;
    bool keyed = false;

    ~Buffers() {
        // Meshes still held at exit outlive the context
        if (SDL_GL_GetCurrentContext() != nullptr) {
            (*glDeleteBuffersARB_p)(kCount, names);
        }
    }
};

void Upload(GLuint buffer, const void *data, size_t bytes, GLenum usage) {
    // Binding 0 bytes is an error in the shader: keep at least one element
    (*glBindBufferARB_p)(GL_SHADER_STORAGE_BUFFER, buffer);
    (*glBufferDataARB_p)(GL_SHADER_STORAGE_BUFFER, std::max<size_t>(bytes, 16), nullptr, usage);
    if (bytes > 0) {
        (*glBufferSubData_p)(GL_SHADER_STORAGE_BUFFER, 0, bytes, data);
    }
}

struct Delta {
    uint32_t key;
    float d[6];
};

std::shared_ptr<Buffers> MakeBuffers(MeshAnimation &animation) {
    auto buffers = std::make_shared<Buffers>();
    const size_t count = animation.rest.size();
    buffers->vertex_count = static_cast<GLuint>(count);
    buffers->skinned = !animation.skin.empty() && animation.skeleton && !animation.skeleton->bones.empty();
    buffers->keyed = !animation.keys.empty();
    if (buffers->skinned) {
        // A bone index past the skeleton's end would read outside the buffer
        const uint32_t bones = static_cast<uint32_t>(animation.skeleton->bones.size());
        for (const auto &vertex : animation.skin) {
            for (int i = 0; i < 4; ++i) {
                if (((vertex[1] >> (8 * i)) & 255u) != 0 && ((vertex[0] >> (8 * i)) & 255u) >= bones) {
                    buffers->skinned = false;
                }
            }
        }
        if (!buffers->skinned) {
            VS_LOG(error, "Animated mesh uses bones its skeleton lacks: not skinned");
        }
    }
    (*glGenBuffersARB_p)(Buffers::kCount, buffers->names);
    Upload(buffers->names[Buffers::kRest], animation.rest.data(), count * sizeof(GFXVertex), GL_STATIC_DRAW);
    Upload(buffers->names[Buffers::kSkin], animation.skin.data(), animation.skin.size() * 8, GL_STATIC_DRAW);
    // Shape keys are stored by key; the shader wants them by vertex
    std::vector<uint32_t> first(count + 1, 0);
    for (const MeshAnimation::Key &key : animation.keys) {
        for (const MeshAnimation::Delta &delta : key.deltas) {
            ++first[delta.vertex + 1];
        }
    }
    for (size_t v = 0; v < count; ++v) {
        first[v + 1] += first[v];
    }
    std::vector<Delta> deltas(first[count]);
    std::vector<uint32_t> next(first.begin(), first.end() - 1);
    for (size_t k = 0; k < animation.keys.size(); ++k) {
        for (const MeshAnimation::Delta &delta : animation.keys[k].deltas) {
            Delta &out = deltas[next[delta.vertex]++];
            out.key = static_cast<uint32_t>(k);
            for (int c = 0; c < 3; ++c) {
                out.d[c] = delta.position[c] * animation.scale;
                // The loader flips the normals of every mesh
                out.d[c + 3] = -delta.normal[c];
            }
        }
    }
    Upload(buffers->names[Buffers::kFirst], first.data(), first.size() * 4, GL_STATIC_DRAW);
    Upload(buffers->names[Buffers::kDeltas], deltas.data(), deltas.size() * sizeof(Delta), GL_STATIC_DRAW);
    // On the GPU now
    std::vector<GFXVertex>().swap(animation.rest);
    animation.skin.clear();
    animation.skin.shrink_to_fit();
    for (MeshAnimation::Key &key : animation.keys) {
        std::vector<MeshAnimation::Delta>().swap(key.deltas);
    }
    return buffers;
}

} // namespace

bool MeshDeformSupported() {
    return Compute() != nullptr;
}

bool DeformMesh(Mesh &mesh, const MeshPose &pose) {
    MeshAnimation *animation = mesh.getAnimation();
    if (animation == nullptr || mesh.getVertexList() == nullptr) {
        return false;
    }
    if (!animation->gpu && animation->skin.empty() && animation->keys.empty()) {
        return false;
    }
    const GL *gl = Compute();
    if (gl == nullptr) {
        return false;
    }
    if (!animation->gpu) {
        animation->gpu = MakeBuffers(*animation);
    }
    const Buffers &buffers = *static_cast<const Buffers *>(animation->gpu.get());

    std::vector<float> weights;
    for (const MeshAnimation::Key &key : animation->keys) {
        weights.push_back(pose.Key(key.name));
    }
    Upload(buffers.names[Buffers::kWeights], weights.data(), weights.size() * 4, GL_STREAM_DRAW);
    if (buffers.skinned) {
        const std::vector<BoneMatrix> palette = pose.Palette(*animation->skeleton, animation->scale);
        Upload(buffers.names[Buffers::kBones], palette.data(), palette.size() * sizeof(BoneMatrix), GL_STREAM_DRAW);
    } else {
        Upload(buffers.names[Buffers::kBones], nullptr, 0, GL_STREAM_DRAW);
    }
    for (GLuint i = 0; i < Buffers::kCount; ++i) {
        gl->BindBufferBase(GL_SHADER_STORAGE_BUFFER, i, buffers.names[i]);
    }
    gl->BindBufferBase(GL_SHADER_STORAGE_BUFFER, Buffers::kCount, mesh.getVertexList()->GetVertexBuffer());
    gl->ProgramUniform1ui(gl->program, gl->vertices, buffers.vertex_count);
    gl->ProgramUniform1ui(gl->program, gl->skinned, buffers.skinned ? 1 : 0);
    gl->ProgramUniform1ui(gl->program, gl->keyed, buffers.keyed ? 1 : 0);
    vsgl::BindProgram(gl->program);
    gl->DispatchCompute((buffers.vertex_count + 63) / 64, 1, 1);
    gl->Barrier(GL_VERTEX_ATTRIB_ARRAY_BARRIER_BIT);
    for (GLuint i = 0; i <= Buffers::kCount; ++i) {
        gl->BindBufferBase(GL_SHADER_STORAGE_BUFFER, i, 0);
    }
    return true;
}

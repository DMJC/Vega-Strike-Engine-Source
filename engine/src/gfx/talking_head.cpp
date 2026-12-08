/*
 * talking_head.cpp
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
#include "gfx/talking_head.h"

#include <SDL3/SDL.h>

#include <algorithm>
#include <cmath>

#include "gfx/aux_texture.h"
#include "gfx/mesh_deform.h"
#include "gfx_generic/mesh.h"
#include "gldrv/gl_globals.h"
#include "gldrv/gl_renderer.h"
#include "src/vs_logging.h"
#include "vegadisk/vsfilesystem.h"

namespace {

/// Texture slots, and the units they are bound to
enum { kDiffuse = 0, kSpecular = 1, kGlow = 3, kNormal = 4 };

/// The program characters are drawn with: their own lights, not the game's
struct HeadProgram {
    GLuint program = 0;
    GLint view_projection = -1, model = -1, unlit = -1, eye = -1;
    GLint diffuse_color = -1, emissive_color = -1, specular_color = -1, power = -1;
    GLint has = -1, additive = -1, opaque = -1;
    GLint light_direction = -1, light_color = -1, ambient = -1;
};

const char *const kHeadVertex = R"(
layout(location = 0) in vec3 position;
layout(location = 1) in vec3 normal;
layout(location = 8) in vec2 texcoord;
layout(location = 10) in vec4 tangent;
uniform mat4 view_projection;
uniform mat4 model;
out vec3 at;
out vec3 n;
out vec4 t;
out vec2 uv;
void main() {
    at = vec3(model * vec4(position, 1.0));
    n = -(mat3(model) * normal);        // the loader flips every mesh's normals
    t = vec4(mat3(model) * tangent.xyz, tangent.w);
    uv = texcoord;
    gl_Position = view_projection * vec4(at, 1.0);
}
)";

const char *const kHeadFragment = R"(
in vec3 at;
in vec3 n;
in vec4 t;
in vec2 uv;
uniform vec3 eye;
uniform vec4 diffuse_color;
uniform vec3 emissive_color;
uniform vec3 specular_color;
uniform float power;
uniform vec4 has;      // diffuse, specular, glow, normal textures
uniform bool additive;
uniform bool opaque;
uniform bool unlit;
uniform vec3 light_direction[3];
uniform vec3 light_color[3];
uniform vec3 ambient;
uniform sampler2D diffuse_map;
uniform sampler2D specular_map;
uniform sampler2D glow_map;
uniform sampler2D normal_map;
out vec4 color;
void main() {
    vec3 N = normalize(n);
    if (has.w > 0.5) {
        vec3 T = t.xyz - N * dot(N, t.xyz);
        if (dot(T, T) > 1e-8) {
            T = normalize(T);
            vec3 B = cross(N, T) * (t.w < 0.0 ? -1.0 : 1.0);
            vec3 m = texture(normal_map, uv).xyz * 2.0 - 1.0;
            N = normalize(m.x * T + m.y * B + m.z * N);
        }
    }
    vec4 base = diffuse_color;
    if (has.x > 0.5) { base *= texture(diffuse_map, uv); }
    vec3 V = normalize(eye - at);
    vec3 lit = ambient;
    vec3 shine = vec3(0.0);
    for (int i = 0; i < 3; ++i) {
        float d = dot(N, light_direction[i]);
        // Wrapped a little around the edge, softer on skin
        lit += light_color[i] * max((d + 0.2) / 1.2, 0.0);
        vec3 H = normalize(light_direction[i] + V);
        shine += light_color[i] * step(0.0, d) * pow(max(dot(N, H), 0.0), max(power, 1.0));
    }
    if (unlit) {
        lit = vec3(1.0);
        shine = vec3(0.0);
    }
    vec3 gloss = has.y > 0.5 ? specular_color * texture(specular_map, uv).rgb : vec3(0.0);
    vec3 glow = has.z > 0.5 ? texture(glow_map, uv).rgb : vec3(0.0);
    float a = opaque ? 1.0 : clamp(base.a, 0.0, 1.0);
    // Already multiplied by how much it covers
    color = vec4((base.rgb * lit + emissive_color * base.rgb) * a + shine * gloss + glow, additive ? 0.0 : a);
}
)";

const HeadProgram &Head() {
    static HeadProgram head;
    static bool tried = false;
    if (!tried) {
        tried = true;
        const std::string version = vsgl::CurrentProfile().GLSLVersionDirective() + "\n";
        head.program = vsgl::BuildProgram(version + kHeadVertex, version + kHeadFragment, "character");
        if (head.program != 0) {
            const auto find = [](const char *name) {
                return (*glGetUniformLocation_p)(head.program, name);
            };
            head.view_projection = find("view_projection");
            head.model = find("model");
            head.unlit = find("unlit");
            head.eye = find("eye");
            head.diffuse_color = find("diffuse_color");
            head.emissive_color = find("emissive_color");
            head.specular_color = find("specular_color");
            head.power = find("power");
            head.has = find("has");
            head.additive = find("additive");
            head.opaque = find("opaque");
            head.light_direction = find("light_direction");
            head.light_color = find("light_color");
            head.ambient = find("ambient");
            vsgl::BindProgram(head.program);
            (*glUniform1i_p)(find("diffuse_map"), kDiffuse);
            (*glUniform1i_p)(find("specular_map"), kSpecular);
            (*glUniform1i_p)(find("glow_map"), kGlow);
            (*glUniform1i_p)(find("normal_map"), kNormal);
        }
    }
    return head;
}

void SetVec3(GLint location, const Vector &v) {
    (*glUniform3f_p)(location, v.i, v.j, v.k);
}

/// The program that draws a background's picture
struct PictureProgram {
    GLuint program = 0;
    GLuint vertex_array = 0;
    GLint window = -1, limits = -1, blur = -1, image = -1;
};

const PictureProgram &Picture() {
    static PictureProgram picture;
    static bool tried = false;
    if (!tried) {
        tried = true;
        const std::string version = vsgl::CurrentProfile().GLSLVersionDirective() + "\n";
        picture.program = vsgl::BuildProgram(version + R"(
uniform vec4 window;    // left, top, right, bottom
out vec2 at;
void main() {
    vec2 corner = vec2(gl_VertexID & 1, gl_VertexID >> 1);
    at = vec2(mix(window.x, window.z, corner.x), mix(window.w, window.y, corner.y));
    gl_Position = vec4(corner * 2.0 - 1.0, 0.0, 1.0);
}
)", version + R"(
uniform sampler2D image;
uniform vec4 limits;    // as window, for blurring
uniform vec2 blur;      // radius across and down
in vec2 at;
out vec4 color;
vec3 pick(vec2 p) { return texture(image, clamp(p, limits.xy, limits.zw)).rgb; }
void main() {
    vec3 total = pick(at);
    if (blur.y > 0.0) {
        // Points spread evenly over a disc
        for (int i = 1; i < 48; ++i) {
            float r = sqrt(float(i) / 48.0), a = float(i) * 2.39996323;
            total += pick(at + blur * r * vec2(cos(a), sin(a)));
        }
        total /= 48.0;
    }
    color = vec4(total, 1.0);
}
)", "head background");
        if (picture.program != 0) {
            picture.window = (*glGetUniformLocation_p)(picture.program, "window");
            picture.limits = (*glGetUniformLocation_p)(picture.program, "limits");
            picture.blur = (*glGetUniformLocation_p)(picture.program, "blur");
            picture.image = (*glGetUniformLocation_p)(picture.program, "image");
            (*glGenVertexArrays_p)(1, &picture.vertex_array);
        }
    }
    return picture;
}

/// Draws meshes with the character program, which must be set up
void DrawMeshes(const HeadProgram &head, const std::vector<Mesh *> &meshes) {
    for (Mesh *mesh : meshes) {
        // Binding a texture may go through the GFX layer: before the program
        GLint has[4] = {0, 0, 0, 0};
        const int slots[4] = {kDiffuse, kSpecular, kGlow, kNormal};
        for (int i = 0; i < 4; ++i) {
            if (slots[i] < static_cast<int>(mesh->numTextures()) && mesh->texture(slots[i]) != nullptr
                    && mesh->texture(slots[i])->LoadSuccess()) {
                mesh->texture(slots[i])->MakeActive(slots[i]);
                has[i] = 1;
            }
        }
        const GFXMaterial &material = mesh->GetMaterial();
        const bool blended = mesh->getBlendDst() != ZERO;
        glDepthMask(blended ? GL_FALSE : GL_TRUE);
        vsgl::BindProgram(head.program);
        (*glUniform4f_p)(head.diffuse_color, material.dr, material.dg, material.db, material.da);
        (*glUniform3f_p)(head.emissive_color, material.er, material.eg, material.eb);
        (*glUniform3f_p)(head.specular_color, material.sr, material.sg, material.sb);
        (*glUniform1f_p)(head.power, material.power);
        (*glUniform4f_p)(head.has, has[0], has[1], has[2], has[3]);
        (*glUniform1i_p)(head.additive, mesh->getBlendDst() == ONE ? 1 : 0);
        (*glUniform1i_p)(head.opaque, blended ? 0 : 1);
        (*glUniform1i_p)(head.unlit, mesh->getLighting() ? 0 : 1);
        mesh->getVertexList()->DrawRaw();
    }
}

/// The program that copies a head's image to the screen
struct ShowProgram {
    GLuint program = 0;
    GLuint vertex_array = 0;
    GLint rect = -1, matrix = -1, image = -1;
    GLint tint = -1, scanlines = -1, noise = -1, seed = -1;
};

const ShowProgram &Shower() {
    static ShowProgram show;
    static bool tried = false;
    if (!tried) {
        tried = true;
        const std::string version = vsgl::CurrentProfile().GLSLVersionDirective() + "\n";
        show.program = vsgl::BuildProgram(version + R"(
uniform vec4 rect;      // centre, half size
uniform mat4 matrix;
out vec2 at;
void main() {
    vec2 corner = vec2(gl_VertexID & 1, gl_VertexID >> 1);
    at = corner;
    gl_Position = matrix * vec4(rect.xy + (corner * 2.0 - 1.0) * rect.zw, 0.0, 1.0);
}
)", version + R"(
uniform sampler2D image;
uniform vec3 tint;
uniform float scanlines, noise, seed;
in vec2 at;
out vec4 color;
void main() {
    color = texture(image, at);
    color.rgb *= tint;
    // As on a tube of 160 lines, whatever the size it is shown at
    if (scanlines > 0.0) { color.rgb *= 1.0 - scanlines * (0.5 + 0.5 * cos(at.y * 160.0 * 6.2831853)); }
    if (noise > 0.0) {
        vec2 cell = floor(at * 160.0);
        float n = fract(sin(dot(cell + seed, vec2(12.9898, 78.233))) * 43758.5453);
        color.rgb = mix(color.rgb, vec3(n) * color.a, noise * noise);    // the eye sees it in the dark
    }
}
)", "talking head");
        if (show.program != 0) {
            show.rect = (*glGetUniformLocation_p)(show.program, "rect");
            show.matrix = (*glGetUniformLocation_p)(show.program, "matrix");
            show.tint = (*glGetUniformLocation_p)(show.program, "tint");
            show.scanlines = (*glGetUniformLocation_p)(show.program, "scanlines");
            show.noise = (*glGetUniformLocation_p)(show.program, "noise");
            show.seed = (*glGetUniformLocation_p)(show.program, "seed");
            show.image = (*glGetUniformLocation_p)(show.program, "image");
            (*glGenVertexArrays_p)(1, &show.vertex_array);
        }
    }
    return show;
}

} // namespace

TalkingHead::Model::~Model() {
    for (Mesh *mesh : meshes) {
        delete mesh;
    }
}

std::shared_ptr<TalkingHead::Model> TalkingHead::Load(const std::string &mesh_file,
        const std::string &settings_file) {
    const bool vdu = !settings_file.empty();
    // The last models used, newest first. Never destroyed: at exit the context is gone
    using Models = std::vector<std::pair<std::string, std::shared_ptr<Model>>>;
    static auto &rooms = *new Models, &vdus = *new Models;
    Models &recent = vdu ? vdus : rooms;
    const std::string key = mesh_file + "|" + settings_file;
    constexpr size_t kKeep = 4;
    for (size_t i = 0; i < recent.size(); ++i) {
        if (recent[i].first == key) {
            std::rotate(recent.begin(), recent.begin() + i, recent.begin() + i + 1);
            return recent[0].second;
        }
    }
    auto model = std::make_shared<Model>();
    // Its textures are in its own folder
    const size_t slash = mesh_file.rfind('/');
    VSFileSystem::current_path.push_back("meshes");
    VSFileSystem::current_subdirectory.push_back(slash == std::string::npos ? "" : "/" + mesh_file.substr(0, slash));
    VSFileSystem::current_type.push_back(VSFileSystem::MeshFile);
    model->meshes = Mesh::LoadMeshes(mesh_file.c_str(), Vector(1, 1, 1), 0, nullptr);
    VSFileSystem::current_type.pop_back();
    VSFileSystem::current_subdirectory.pop_back();
    VSFileSystem::current_path.pop_back();
    if (model->meshes.empty()) {
        VS_LOG(error, (boost::format("Talking head: cannot load %1%") % mesh_file));
        return nullptr;
    }
    // See-through parts (a visor) after what is behind them
    std::stable_sort(model->meshes.begin(), model->meshes.end(), [](const Mesh *a, const Mesh *b) {
        return (a->getBlendDst() == ZERO) && (b->getBlendDst() != ZERO);
    });
    if (vdu) {
        model->settings = HeadSettings::Read(settings_file, true);
    } else if (slash != std::string::npos) {
        model->settings = HeadSettings::Read(mesh_file.substr(0, slash) + "/head.json");
    }
    recent.insert(recent.begin(), std::make_pair(key, model));
    if (!vdu && recent.size() > kKeep) {
        recent.resize(kKeep);
    }
    return model;
}

TalkingHead::TalkingHead(const std::string &mesh_file) : model_(Load(mesh_file, "")) {
    Start();
}

TalkingHead::TalkingHead(const std::string &mesh_file, const std::string &settings_file)
        : model_(Load(mesh_file, settings_file)) {
    Start();
}

void TalkingHead::Preload(const std::string &mesh_file, const std::string &settings_file) {
    Load(mesh_file, settings_file);
}

void TalkingHead::Start() {
    if (!model_) {
        return;
    }
    background_ = HeadBackground::Load(model_->settings.background);
    if (model_->settings.outfit.empty() || !SetOutfit(model_->settings.outfit)) {
        Wear(HeadOutfit());
    }
}

TalkingHead::~TalkingHead() = default;

bool TalkingHead::SetOutfit(const std::string &name) {
    if (!model_) {
        return false;
    }
    const auto found = model_->settings.outfits.find(name);
    if (found == model_->settings.outfits.end()) {
        VS_LOG(warning, (boost::format("Talking head: there is no outfit %1%") % name));
        return false;
    }
    Wear(found->second);
    return true;
}

void TalkingHead::Wear(const HeadOutfit &outfit) {
    outfit_ = outfit;
    shown_.clear();
    for (Mesh *mesh : model_->meshes) {
        const MeshAnimation *animation = mesh->getAnimation();
        if (outfit.parts.empty() || animation == nullptr || animation->part.empty()
                || std::find(outfit.parts.begin(), outfit.parts.end(), animation->part) != outfit.parts.end()) {
            shown_.push_back(mesh);
        }
    }
    if (shown_.empty()) {
        VS_LOG(warning, "Talking head: the outfit has none of the model's parts");
        shown_ = model_->meshes;
    }
    std::vector<Mesh *> framed;
    for (Mesh *mesh : shown_) {
        const MeshAnimation *animation = mesh->getAnimation();
        if (animation != nullptr
                && std::find(outfit.frame.begin(), outfit.frame.end(), animation->part) != outfit.frame.end()) {
            framed.push_back(mesh);
        }
    }
    if (framed.empty()) {
        framed = shown_;
    }
    low_ = framed[0]->corner_min();
    high_ = framed[0]->corner_max();
    for (Mesh *mesh : framed) {
        const Vector a = mesh->corner_min(), b = mesh->corner_max();
        low_ = Vector(std::min(low_.i, a.i), std::min(low_.j, a.j), std::min(low_.k, a.k));
        high_ = Vector(std::max(high_.i, b.i), std::max(high_.j, b.j), std::max(high_.k, b.k));
    }
}

void TalkingHead::Preload(const std::string &mesh_file) {
    Load(mesh_file, "");
}

void TalkingHead::Render(int width, int height) {
    const int limit = vsgl::MaxRenderTargetSize();
    width = std::max(1, std::min(width, limit));
    height = std::max(1, std::min(height, limit));
    if (!model_) {
        return;
    }
    if (!target_.Valid() || target_.Width() != width || target_.Height() != height) {
        vsgl::RenderTargetDesc desc;
        desc.width = width;
        desc.height = height;
        desc.color_format = vsgl::WindowColorFormat();
        desc.samples = std::min(4, vsgl::MaxRenderTargetSamples());
        if (!target_.Create(desc)) {
            return;
        }
    }
    MeshPose pose = pose_;
    for (const auto &key : outfit_.keys) {
        pose.AddKey(key.first, key.second);
    }
    performance_.Apply(pose, high_.j - low_.j);
    for (Mesh *mesh : shown_) {
        DeformMesh(*mesh, pose);
    }

    const HeadProgram &head = Head();
    if (head.program == 0) {
        return;
    }

    vsgl::RenderTarget *const previous = vsgl::CurrentRenderTarget();
    GLint viewport[4];
    glGetIntegerv(GL_VIEWPORT, viewport);
    const GLboolean scissor = glIsEnabled(GL_SCISSOR_TEST);
    vsgl::BindRenderTarget(&target_);

    // Frame the whole model at rest from in front (it faces +z), cut off at the
    // bottom of the image as a bust, a little above its lower edge so that edge never shows
    const HeadSettings &settings = model_->settings;
    const Vector &low = low_, &high = high_;
    const float aspect = static_cast<float>(width) / static_cast<float>(height);
    const float tall = high.j - low.j;
    const float bottom = low.j + 0.04f * tall;
    const float fit = std::max(0.5f * (high.j + 0.1f * tall - bottom), 0.52f * (high.i - low.i) / aspect);
    // Zooming in keeps the face, not the middle of the chest, in the picture
    const float half = fit / settings.zoom;
    const float middle = settings.zoom > 1.0f ? high.j + 0.1f * tall - half : bottom + half;
    const Vector centre((low.i + high.i) * 0.5f - settings.x * half, middle - settings.y * half,
            (low.k + high.k) * 0.5f);
    const float radians = static_cast<float>(M_PI) / 180.0f;
    const float depth = high.k - low.k;
    const float scale = 1.0f / std::tan(settings.fov * 0.5f * radians);
    const float distance = half * scale + depth * 0.5f;

    // The camera wanders slowly around the character
    const float drift = std::max(settings.drift, background_ ? background_->drift : 0.0f);
    const float time = std::fmod(static_cast<float>(SDL_GetTicksNS() / 1000000ull % 1000000ull) * 0.001f, 1000.0f);
    const float drift_x = std::sin(time * 0.31f) * 0.7f + std::sin(time * 0.53f + 1.0f) * 0.3f;
    const float drift_y = std::sin(time * 0.23f + 2.0f) * 0.7f + std::sin(time * 0.47f) * 0.3f;
    const float yaw = (settings.yaw + drift * drift_x) * radians;
    const float pitch = (settings.pitch + drift * 0.5f * drift_y) * radians;
    // From the character towards the camera, and the camera's right and up
    const Vector back(std::sin(yaw) * std::cos(pitch), std::sin(pitch), std::cos(yaw) * std::cos(pitch));
    const Vector right(std::cos(yaw), 0, -std::sin(yaw));
    const Vector up = back.Cross(right);
    const Vector eye = centre + back * distance;
    const float reach = background_ && !background_->meshes.empty() ? background_->radius : 0.0f;
    const float near_z = reach > 0 ? distance * 0.1f : std::max(distance - depth * 1.5f, distance * 0.05f);
    const float far_z = distance + depth * 1.5f + reach * 2.0f + eye.Magnitude();
    const float a = (far_z + near_z) / (near_z - far_z), b = 2.0f * far_z * near_z / (near_z - far_z);
    const float sx = scale / aspect;
    // Column by column
    const float ex = -right.Dot(eye), ey = -up.Dot(eye), ez = -back.Dot(eye);
    const GLfloat view_projection[16] = {
            sx * right.i, scale * up.i, a * back.i, -back.i,
            sx * right.j, scale * up.j, a * back.j, -back.j,
            sx * right.k, scale * up.k, a * back.k, -back.k,
            sx * ex, scale * ey, a * ez + b, -ez};
    // Key from the upper left, a weaker fill from the right, and a rim from behind
    const GLfloat default_directions[9] = {-0.51f, 0.51f, 0.69f, 0.80f, 0.10f, 0.59f, 0.46f, 0.62f, -0.64f};
    const GLfloat default_colors[9] = {0.75f, 0.72f, 0.68f, 0.18f, 0.20f, 0.25f, 0.30f, 0.32f, 0.38f};
    const GLfloat default_ambient[3] = {0.22f, 0.22f, 0.24f};
    const GLfloat *directions = default_directions, *colors = default_colors, *ambient = default_ambient;
    const HeadLights *const sources[2] = {&settings.lights, background_ ? &background_->lights : nullptr};
    for (const HeadLights *lights : sources) {
        if (lights != nullptr && lights->lights_set) {
            directions = lights->directions;
            colors = lights->colors;
        }
        if (lights != nullptr && lights->ambient_set) {
            ambient = lights->ambient;
        }
    }

    // State the GFX layer keeps track of is put back exactly as it was
    GLint src_rgb, dst_rgb;
    GLint depth_func;
    GLfloat clear[4];
    GLboolean depth_mask;
    glGetIntegerv(GL_BLEND_SRC_RGB, &src_rgb);
    glGetIntegerv(GL_BLEND_DST_RGB, &dst_rgb);
    glGetIntegerv(GL_DEPTH_FUNC, &depth_func);
    glGetFloatv(GL_COLOR_CLEAR_VALUE, clear);
    glGetBooleanv(GL_DEPTH_WRITEMASK, &depth_mask);
    const GLboolean blend = glIsEnabled(GL_BLEND);
    const GLboolean cull = glIsEnabled(GL_CULL_FACE);
    const GLboolean depth_test = glIsEnabled(GL_DEPTH_TEST);

    if (reach > 0) {
        glClearColor(background_->color[0], background_->color[1], background_->color[2], 1);
    } else if (settings.vdu) {
        glClearColor(settings.color[0], settings.color[1], settings.color[2], 1);
    } else {
        glClearColor(0, 0, 0, 0);
    }
    glDepthMask(GL_TRUE);
    glDisable(GL_SCISSOR_TEST);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT | GL_STENCIL_BUFFER_BIT);
    glClearColor(clear[0], clear[1], clear[2], clear[3]);
    glEnable(GL_DEPTH_TEST);
    glDepthFunc(GL_LEQUAL);
    glDisable(GL_CULL_FACE);
    glEnable(GL_BLEND);
    glBlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA);

    if (background_ && background_->Picture() != nullptr) {
        glDisable(GL_DEPTH_TEST);
        DrawPicture(aspect, drift_x, drift_y);
        glEnable(GL_DEPTH_TEST);
    }
    vsgl::BindProgram(head.program);
    (*glUniformMatrix4fv_p)(head.view_projection, 1, GL_FALSE, view_projection);
    SetVec3(head.eye, eye);
    (*glUniform3fv_p)(head.light_direction, 3, directions);
    (*glUniform3fv_p)(head.light_color, 3, colors);
    (*glUniform3f_p)(head.ambient, ambient[0], ambient[1], ambient[2]);
    if (reach > 0) {
        const float c = std::cos(background_->yaw * radians) * background_->scale;
        const float n = std::sin(background_->yaw * radians) * background_->scale;
        const Vector &p = background_->position;
        const GLfloat set[16] = {c, 0, -n, 0, 0, background_->scale, 0, 0, n, 0, c, 0, p.i, p.j, p.k, 1};
        (*glUniformMatrix4fv_p)(head.model, 1, GL_FALSE, set);
        DrawMeshes(head, background_->meshes);
    }
    const GLfloat identity[16] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
    vsgl::BindProgram(head.program);
    (*glUniformMatrix4fv_p)(head.model, 1, GL_FALSE, identity);
    DrawMeshes(head, shown_);

    vsgl::BindStreamVertexArray();
    glDepthMask(depth_mask);
    glDepthFunc(depth_func);
    glBlendFunc(src_rgb, dst_rgb);
    if (!blend) {
        glDisable(GL_BLEND);
    }
    if (cull) {
        glEnable(GL_CULL_FACE);
    }
    if (!depth_test) {
        glDisable(GL_DEPTH_TEST);
    }
    target_.Resolve();
    vsgl::BindRenderTarget(previous);
    glViewport(viewport[0], viewport[1], viewport[2], viewport[3]);
    if (scissor) {
        glEnable(GL_SCISSOR_TEST);
    }
}

void TalkingHead::DrawPicture(float aspect, float drift_x, float drift_y) const {
    const PictureProgram &picture = Picture();
    Texture *texture = background_->Picture();
    if (picture.program == 0 || texture == nullptr) {
        return;
    }
    texture->MakeActive(0);
    (*glActiveTextureARB_p)(GL_TEXTURE0);
    GLint w = 1, h = 1;
    glGetTexLevelParameteriv(GL_TEXTURE_2D, 0, GL_TEXTURE_WIDTH, &w);
    glGetTexLevelParameteriv(GL_TEXTURE_2D, 0, GL_TEXTURE_HEIGHT, &h);
    const float *uv = background_->uv;
    float middle_x = (uv[0] + uv[2]) * 0.5f, middle_y = (uv[1] + uv[3]) * 0.5f;
    float half_x = (uv[2] - uv[0]) * 0.5f, half_y = (uv[3] - uv[1]) * 0.5f;
    if (background_->fill && h > 0 && half_y != 0) {
        // Cut the sides, or the top and bottom, to the image's shape
        const float own = (half_x * static_cast<float>(w)) / (half_y * static_cast<float>(h));
        if (own > aspect) {
            half_x *= aspect / own;
        } else {
            half_y *= own / aspect;
        }
    }
    // Room to move in, and where it has moved to
    const float shift = std::min(0.4f, std::max(0.0f, background_->parallax));
    const float move_x = half_x * shift, move_y = half_y * shift;
    half_x -= move_x;
    half_y -= move_y;
    middle_x += move_x * drift_x;
    middle_y -= move_y * 0.5f * drift_y;
    vsgl::BindProgram(picture.program);
    (*glUniform4f_p)(picture.window, middle_x - half_x, middle_y - half_y, middle_x + half_x, middle_y + half_y);
    (*glUniform4f_p)(picture.limits, std::min(uv[0], uv[2]), std::min(uv[1], uv[3]), std::max(uv[0], uv[2]),
            std::max(uv[1], uv[3]));
    (*glUniform2f_p)(picture.blur, std::fabs(half_x) * 2 * background_->blur / aspect,
            std::fabs(half_y) * 2 * background_->blur);
    (*glUniform1i_p)(picture.image, 0);
    (*glBindVertexArray_p)(picture.vertex_array);
    glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
    vsgl::BindStreamVertexArray();
}

void TalkingHead::Show(float x, float y, float width, float height) const {
    const float identity[16] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
    Show(Vector(x, y, 0), width, height, identity);
}

void TalkingHead::Show(const Vector &centre, float width, float height, const float *matrix) const {
    const ShowProgram &show = Shower();
    if (!model_ || !target_.Valid() || show.program == 0) {
        return;
    }
    // State the GFX layer keeps track of is put back exactly as it was
    GLint active = 0, texture = 0, src_rgb, dst_rgb;
    glGetIntegerv(GL_ACTIVE_TEXTURE, &active);
    (*glActiveTextureARB_p)(GL_TEXTURE0);
    glGetIntegerv(GL_TEXTURE_BINDING_2D, &texture);
    glGetIntegerv(GL_BLEND_SRC_RGB, &src_rgb);
    glGetIntegerv(GL_BLEND_DST_RGB, &dst_rgb);
    const GLboolean blend = glIsEnabled(GL_BLEND);
    const GLboolean cull = glIsEnabled(GL_CULL_FACE);
    const GLboolean depth = glIsEnabled(GL_DEPTH_TEST);
    const GLboolean srgb = glIsEnabled(GL_FRAMEBUFFER_SRGB);

    glBindTexture(GL_TEXTURE_2D, target_.ColorTexture());
    glEnable(GL_BLEND);
    // The image's edges are already multiplied by their coverage
    glBlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
    glDisable(GL_CULL_FACE);
    glDisable(GL_DEPTH_TEST);
    if (target_.Desc().color_format == GL_SRGB8_ALPHA8) {
        glEnable(GL_FRAMEBUFFER_SRGB);
    }
    vsgl::BindProgram(show.program);
    (*glUniform4f_p)(show.rect, centre.i, centre.j, width * 0.5f, height * 0.5f);
    (*glUniformMatrix4fv_p)(show.matrix, 1, GL_FALSE, matrix);
    const HeadSettings &settings = model_->settings;
    (*glUniform3f_p)(show.tint, settings.tint[0], settings.tint[1], settings.tint[2]);
    (*glUniform1f_p)(show.scanlines, settings.scanlines);
    (*glUniform1f_p)(show.noise, settings.noise);
    // New noise 20 times a second
    (*glUniform1f_p)(show.seed, static_cast<float>(SDL_GetTicks() / 50 % 97));
    (*glUniform1i_p)(show.image, 0);
    (*glBindVertexArray_p)(show.vertex_array);
    glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);

    vsgl::BindStreamVertexArray();
    if (!srgb) {
        glDisable(GL_FRAMEBUFFER_SRGB);
    }
    if (depth) {
        glEnable(GL_DEPTH_TEST);
    }
    if (cull) {
        glEnable(GL_CULL_FACE);
    }
    if (!blend) {
        glDisable(GL_BLEND);
    }
    glBlendFunc(src_rgb, dst_rgb);
    glBindTexture(GL_TEXTURE_2D, texture);
    (*glActiveTextureARB_p)(active);
}

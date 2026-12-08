/*
 * gl_planet_clouds.cpp
 *
 * Vega Strike - Space Simulation, Combat and Trading
 * Copyright (C) 2001-2026 The Vega Strike Contributors:
 * Project creator: Daniel Horn
 * Original development team: As listed in the AUTHORS file
 * Current development team: Roy Falk, Benjamen R. Meyer, Stephen G. Tuggy
 *
 * https://github.com/vegastrike/Vega-Strike-Engine-Source
 *
 * This file is part of Vega Strike.
 *
 * Vega Strike is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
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

/**
 * Procedural, volumetric cloud layers round planets.
 *
 * Each layer is a camera-facing quad covering the silhouette of a shell of
 * cloud a little above the planet's surface. Its fragment shader works in
 * the planet's own frame (so the clouds turn with the planet) and steps the
 * view ray through the shell, from the cloud tops down to the base (or out
 * through the tops again, at the limb). The cloud there is built from
 * domain-warped fractal noise: the warp twists it into storms, a stretch
 * along the pole draws it into bands, a threshold sets how much of the sky
 * is covered, and the threshold rising with height gives domed tops over
 * flattish bases, with fine noise eating into the sides. Each sample is lit
 * by the sunlight left after passing through the cloud towards the sun
 * (self-shadowing, with an allowance for light scattered on inside the
 * cloud), a phase function for silver linings, skylight, the planet's own
 * shadow with a reddened terminator, and city light from below at night.
 *
 * Like the halos, this is a native core-profile program with its own vertex
 * array; it tests against depth but does not write it. The halo, drawn
 * after it, veils it towards the limb.
 */

#include <algorithm>
#include <cmath>
#include <string>
#include <vector>

#include "gl_globals.h"
#include "gl_renderer.h"
#include "gl_ffp_compat.h"
#include "gl_ffp_state.h"
#include "src/gfxlib.h"
#include "src/vs_logging.h"

namespace {

const char *const kVertexBody = R"GLSL(
layout(location = 0) in vec3 a_position;   // relative to the camera, metres

uniform mat4 u_projection;
uniform float u_scale;

out vec3 v_position;

void main() {
    v_position = a_position;
    gl_Position = u_projection * vec4(a_position * u_scale, 1.0);
}
)GLSL";

const char *const kFragmentBody = R"GLSL(
in vec3 v_position;

uniform mat4 u_projection;
uniform float u_scale;
uniform vec3 u_center;       // planet centre relative to the camera, metres
uniform float u_radius;      // planet radius, metres
uniform float u_base;        // cloud base, in planet radii from the centre
uniform float u_top;         // cloud tops, in planet radii
uniform vec3 u_axis_x;       // the planet's own axes, world space; y is the pole
uniform vec3 u_axis_y;
uniform vec3 u_axis_z;
uniform vec3 u_sun;          // unit direction from the planet towards its light
uniform vec3 u_seed;         // this planet's patch of the noise
uniform vec3 u_color;
uniform vec3 u_underglow;
uniform float u_coverage;
uniform float u_opacity;
uniform float u_softness;
uniform float u_frequency;
uniform int u_octaves;
uniform float u_bands;
uniform float u_swirl;
uniform float u_night;
uniform float u_drift;       // radians turned round the pole
uniform float u_evolve;

out vec4 frag_color;

// pcg3d: a well mixed integer hash, the same on every GPU
uvec3 pcg3d(uvec3 v) {
    v = v * 1664525u + 1013904223u;
    v.x += v.y * v.z; v.y += v.z * v.x; v.z += v.x * v.y;
    v ^= v >> 16u;
    v.x += v.y * v.z; v.y += v.z * v.x; v.z += v.x * v.y;
    return v;
}

float lattice(ivec3 i) {
    return float(pcg3d(uvec3(i)).x >> 8u) * (1.0 / 16777215.0);
}

// Value noise, 0..1, with quintic interpolation (no creases between cells)
float noise(vec3 p) {
    ivec3 i = ivec3(floor(p));
    vec3 f = fract(p);
    vec3 u = f * f * f * (f * (f * 6.0 - 15.0) + 10.0);
    float x00 = mix(lattice(i), lattice(i + ivec3(1, 0, 0)), u.x);
    float x10 = mix(lattice(i + ivec3(0, 1, 0)), lattice(i + ivec3(1, 1, 0)), u.x);
    float x01 = mix(lattice(i + ivec3(0, 0, 1)), lattice(i + ivec3(1, 0, 1)), u.x);
    float x11 = mix(lattice(i + ivec3(0, 1, 1)), lattice(i + ivec3(1, 1, 1)), u.x);
    return mix(mix(x00, x10, u.y), mix(x01, x11, u.y), u.z);
}

// Turns each octave so the lattice's axes do not line up into streaks
const mat3 kOctave = mat3(0.00, 0.80, 0.60,
                         -0.80, 0.36, -0.48,
                         -0.60, -0.48, 0.64);

float fbm(vec3 p, int octaves) {
    float sum = 0.0;
    float amplitude = 0.5;
    float total = 0.0;
    for (int i = 0; i < 8; ++i) {
        if (i >= octaves) {
            break;
        }
        sum += amplitude * noise(p);
        total += amplitude;
        p = kOctave * p * 2.03;
        amplitude *= 0.5;
    }
    return sum / total;
}

// Into noise space: turned with the drift, stretched for bands, offset by the seed
vec3 NoisePoint(vec3 q) {
    float c = cos(u_drift);
    float s = sin(u_drift);
    q = vec3(c * q.x + s * q.z, q.y, -s * q.x + c * q.z);
    vec3 p = q * u_frequency;
    p.y *= 1.0 + 4.0 * u_bands;
    return p + u_seed;
}

// Large, slowly changing twist: storm spirals and the cloud's evolution
vec3 Warp(vec3 p) {
    vec3 w = p * 0.35 + vec3(0.0, 0.5, 1.0) * u_evolve;
    return (vec3(fbm(w, 3), fbm(w + vec3(5.2, 1.3, 2.8), 3), fbm(w + vec3(1.7, 9.2, 4.1), 3)) - 0.5)
            * (0.6 + 5.0 * u_swirl);
}

float g_threshold;
float g_soft;

// Cloud density, 0..1, at x (planet frame, in planet radii)
float Density(vec3 x, vec3 warp, int octaves) {
    float r = length(x);
    float h = (r - u_base) / (u_top - u_base);          // 0 at the base, 1 at the tops
    if (h <= 0.0 || h >= 1.0) {
        return 0.0;
    }
    vec3 p = NoisePoint(x / r);
    float n = fbm(p + warp + vec3(0.3 * u_evolve), octaves);
    if (octaves > 3) {
        // Billows: fine noise, varying with height, eats into the clouds' sides
        n -= 0.07 * (1.0 - u_softness) * noise(p * 5.0 + h * vec3(2.1, 3.7, 1.3));
    }
    // The denser the cloud, the higher it reaches: domed tops over flattish, rounded bases.
    // Soft cloud (smog) is more evenly layered.
    float dome = mix(0.28, 0.06, u_softness);
    float t = g_threshold + dome * h * h + 0.12 * (1.0 - smoothstep(0.0, 0.2, h));
    return smoothstep(t - g_soft, t + g_soft, n);
}

// Henyey-Greenstein phase function, scaled so scattering evenly in all directions is 1
float HG(float c, float g) {
    float g2 = g * g;
    return (1.0 - g2) / pow(1.0 + g2 - 2.0 * g * c, 1.5);
}

void main() {
    vec3 dir_world = normalize(v_position);
    // Work in the planet's own frame, in planet radii: the clouds turn with the planet
    mat3 axes = mat3(u_axis_x, u_axis_y, u_axis_z);
    vec3 dir = normalize(dir_world * axes);
    vec3 eye = (-u_center * axes) / u_radius;
    vec3 sun = normalize(u_sun * axes);

    // Where the ray meets the layer, measured from its closest approach to the
    // centre so that nothing cancels out when the planet is far away
    float tc = -dot(eye, dir);
    vec3 closest = eye + dir * tc;
    float b2 = dot(closest, closest);
    float top2 = u_top * u_top;
    if (b2 >= top2) {
        discard;
    }
    float half_chord = sqrt(top2 - b2);
    float t_enter = tc - half_chord;
    if (t_enter <= 0.0) {
        discard;
    }
    vec3 entry = closest - dir * half_chord;            // enters through the cloud tops...
    float base2 = u_base * u_base;
    float length_in = (b2 < base2) ? half_chord - sqrt(base2 - b2)  // ...leaves through the base
                                   : 2.0 * half_chord;              // ...or out through the tops

    g_threshold = 0.72 - 0.52 * u_coverage;
    g_soft = 0.015 + 0.22 * u_softness;
    // The twist changes slowly, so once per pixel will do
    vec3 warp = Warp(NoisePoint(normalize(entry + dir * (0.5 * length_in))));

    float thickness = u_top - u_base;
    // About four steps per layer depth; more along long, grazing paths, up to 40
    int steps = int(clamp(length_in / thickness * 4.0, 8.0, 40.0));
    float ds = length_in / float(steps);
    // Extinction: dense cloud goes opaque well within the layer's depth
    float sigma = (0.5 + 7.5 * u_opacity) / thickness;
    float light_step = 0.3 * thickness;
    int light_octaves = min(u_octaves, 3);
    // Bright silver linings looking towards the sun, a little back-scatter away from it
    float cos_sun = dot(dir, sun);
    float phase = 0.6 * HG(cos_sun, 0.5) + 0.4 * HG(cos_sun, -0.2);
    // Each pixel starts its steps at a different offset: noise rather than banding
    float jitter = fract(sin(dot(gl_FragCoord.xy, vec2(12.9898, 78.233))) * 43758.5453);

    float transmittance = 1.0;
    vec3 gathered = vec3(0.0);
    for (int i = 0; i < 40; ++i) {
        if (i >= steps || transmittance < 0.02) {
            break;
        }
        vec3 x = entry + dir * ((float(i) + jitter) * ds);
        float d = Density(x, warp, u_octaves);
        if (d <= 0.001) {
            continue;
        }
        // Sunlight reaching here through the cloud between this point and the sun
        float shade = 0.0;
        for (int j = 1; j <= 3; ++j) {
            shade += Density(x + sun * (light_step * float(j)), warp, light_octaves);
        }
        float depth_to_sun = sigma * light_step * shade;
        // Light scattered on inside the cloud keeps the far side from going black
        float to_sun = max(exp(-depth_to_sun), 0.7 * exp(-0.25 * depth_to_sun));

        vec3 up = normalize(x);
        float sun_height = dot(up, sun);
        float day = smoothstep(-0.12, 0.25, sun_height);      // the planet's own shadow
        vec3 tint = mix(vec3(1.0, 0.6, 0.35), vec3(1.0), smoothstep(-0.05, 0.3, sun_height));
        float h = (length(x) - u_base) / thickness;

        vec3 sunlit = u_color * tint * (day * to_sun * phase);
        vec3 sky = u_color * (mix(u_night, 0.35, day) * mix(0.6, 1.0, h));   // brighter at the tops
        vec3 city = u_underglow * (1.0 - day) * (1.0 - h);                  // lights the bases from below

        float absorbed = 1.0 - exp(-sigma * d * ds);
        gathered += transmittance * absorbed * (sunlit + sky + city);
        transmittance *= 1.0 - absorbed;
    }
    float alpha = 1.0 - transmittance;
    if (alpha <= 0.002) {
        discard;
    }
    frag_color = vec4(gathered, alpha);                 // already premultiplied

    vec4 clip = u_projection * vec4(dir_world * (t_enter * u_radius * u_scale), 1.0);
    gl_FragDepth = clamp(clip.z / clip.w * 0.5 + 0.5, 0.0, 1.0);
}
)GLSL";

struct CloudProgram {
    bool tried = false;
    GLuint program = 0;
    GLuint vao = 0;
    GLuint vbo = 0;
    GLint projection = -1;
    GLint scale = -1;
    GLint center = -1;
    GLint radius = -1;
    GLint base = -1;
    GLint top = -1;
    GLint axis[3] = {-1, -1, -1};
    GLint sun = -1;
    GLint seed = -1;
    GLint color = -1;
    GLint underglow = -1;
    GLint coverage = -1;
    GLint opacity = -1;
    GLint softness = -1;
    GLint frequency = -1;
    GLint octaves = -1;
    GLint bands = -1;
    GLint swirl = -1;
    GLint night = -1;
    GLint drift = -1;
    GLint evolve = -1;
};

CloudProgram g_clouds;

bool EnsureProgram() {
    if (g_clouds.tried) {
        return g_clouds.program != 0;
    }
    g_clouds.tried = true;
    const std::string version = vsgl::CurrentProfile().GLSLVersionDirective() + "\n";
    g_clouds.program = vsgl::BuildProgram(version + kVertexBody, version + kFragmentBody, "planet clouds");
    if (g_clouds.program == 0) {
        VS_LOG(error, "Planet clouds are disabled: their shader did not build");
        return false;
    }
    const GLuint p = g_clouds.program;
    auto at = [p](const char *name) { return (*glGetUniformLocation_p)(p, name); };
    g_clouds.projection = at("u_projection");
    g_clouds.scale = at("u_scale");
    g_clouds.center = at("u_center");
    g_clouds.radius = at("u_radius");
    g_clouds.base = at("u_base");
    g_clouds.top = at("u_top");
    g_clouds.axis[0] = at("u_axis_x");
    g_clouds.axis[1] = at("u_axis_y");
    g_clouds.axis[2] = at("u_axis_z");
    g_clouds.sun = at("u_sun");
    g_clouds.seed = at("u_seed");
    g_clouds.color = at("u_color");
    g_clouds.underglow = at("u_underglow");
    g_clouds.coverage = at("u_coverage");
    g_clouds.opacity = at("u_opacity");
    g_clouds.softness = at("u_softness");
    g_clouds.frequency = at("u_frequency");
    g_clouds.octaves = at("u_octaves");
    g_clouds.bands = at("u_bands");
    g_clouds.swirl = at("u_swirl");
    g_clouds.night = at("u_night");
    g_clouds.drift = at("u_drift");
    g_clouds.evolve = at("u_evolve");

    (*glGenVertexArrays_p)(1, &g_clouds.vao);
    (*glGenBuffersARB_p)(1, &g_clouds.vbo);
    (*glBindVertexArray_p)(g_clouds.vao);
    GFXBindBuffer(g_clouds.vbo);
    (*glEnableVertexAttribArray_p)(0);
    (*glVertexAttribPointer_p)(0, 3, GL_FLOAT, GL_FALSE, 3 * sizeof(float), nullptr);
    vsgl::BindStreamVertexArray();
    return true;
}

/**
 * The quad, as two triangles, centred on the planet and facing the camera,
 * big enough to cover the silhouette of the cloud layer. Returns false when
 * the camera is inside (or almost inside) the layer.
 */
bool BuildQuad(const GFXPlanetClouds &c, std::vector<float> &out) {
    const double outer = static_cast<double>(c.radius) * c.top;
    const double dist = c.center.Magnitude();
    if (dist <= outer * 1.001) {
        return false;
    }
    // Half-size at the centre's depth that covers the silhouette cone, plus a margin
    const double half = outer * dist / std::sqrt(dist * dist - outer * outer) * 1.02;
    Vector forward = c.center;
    forward.Normalize();
    Vector helper = std::fabs(forward.j) < 0.9 ? Vector(0, 1, 0) : Vector(1, 0, 0);
    Vector right = forward.Cross(helper);
    right.Normalize();
    Vector up = right.Cross(forward);
    const Vector centre = c.center;
    const Vector r = right * static_cast<float>(half);
    const Vector u = up * static_cast<float>(half);
    const Vector corners[6] = {centre - r - u, centre + r - u, centre + r + u,
                               centre - r - u, centre + r + u, centre - r + u};
    for (const Vector &v : corners) {
        out.push_back(v.i);
        out.push_back(v.j);
        out.push_back(v.k);
    }
    return true;
}

} // namespace

void GFXDrawPlanetClouds(const std::vector<GFXPlanetClouds> &layers) {
    if (layers.empty() || !EnsureProgram()) {
        return;
    }
    std::vector<float> vertices;
    std::vector<const GFXPlanetClouds *> drawn;
    vertices.reserve(layers.size() * 18);
    for (const GFXPlanetClouds &c : layers) {
        if (BuildQuad(c, vertices)) {
            drawn.push_back(&c);
        }
    }
    if (drawn.empty()) {
        return;
    }

    // Leave culling and depth writes as they were found
    const bool was_culling = glIsEnabled(GL_CULL_FACE) == GL_TRUE;
    GLboolean was_writing_depth = GL_TRUE;
    glGetBooleanv(GL_DEPTH_WRITEMASK, &was_writing_depth);

    GFXPushBlendMode();
    GFXEnable(DEPTHTEST);
    GFXDisable(DEPTHWRITE);
    GFXDisable(CULLFACE);
    // Premultiplied alpha: cloud veils the surface below it
    GFXBlendMode(ONE, INVSRCALPHA);

    vsgl::BindProgram(g_clouds.program);
    (*glBindVertexArray_p)(g_clouds.vao);
    GFXBindBuffer(g_clouds.vbo);
    (*glBufferDataARB_p)(GL_ARRAY_BUFFER, vertices.size() * sizeof(float), vertices.data(), GL_STREAM_DRAW);

    (*glUniformMatrix4fv_p)(g_clouds.projection, 1, GL_FALSE, vsglState().Projection().m);
    (*glUniform1f_p)(g_clouds.scale, static_cast<float>(GFX_SCALE));
    for (size_t i = 0; i < drawn.size(); ++i) {
        const GFXPlanetClouds &c = *drawn[i];
        (*glUniform3f_p)(g_clouds.center, c.center.i, c.center.j, c.center.k);
        (*glUniform1f_p)(g_clouds.radius, c.radius);
        (*glUniform1f_p)(g_clouds.base, c.base);
        (*glUniform1f_p)(g_clouds.top, c.top);
        for (int a = 0; a < 3; ++a) {
            (*glUniform3f_p)(g_clouds.axis[a], c.axes[a].i, c.axes[a].j, c.axes[a].k);
        }
        (*glUniform3f_p)(g_clouds.sun, c.sun.i, c.sun.j, c.sun.k);
        (*glUniform3f_p)(g_clouds.seed, c.seed.i, c.seed.j, c.seed.k);
        (*glUniform3f_p)(g_clouds.color, c.color.r, c.color.g, c.color.b);
        (*glUniform3f_p)(g_clouds.underglow, c.underglow.r, c.underglow.g, c.underglow.b);
        (*glUniform1f_p)(g_clouds.coverage, c.coverage);
        (*glUniform1f_p)(g_clouds.opacity, c.opacity);
        (*glUniform1f_p)(g_clouds.softness, c.softness);
        // "scale" is roughly how many cloud systems fit round the equator
        (*glUniform1f_p)(g_clouds.frequency, std::max(c.scale * 0.5f, 0.05f));
        (*glUniform1i_p)(g_clouds.octaves, std::min(std::max(c.detail, 1), 8));
        (*glUniform1f_p)(g_clouds.bands, c.bands);
        (*glUniform1f_p)(g_clouds.swirl, c.swirl);
        (*glUniform1f_p)(g_clouds.night, c.night);
        (*glUniform1f_p)(g_clouds.drift, c.drift);
        (*glUniform1f_p)(g_clouds.evolve, c.evolve);
        glDrawArrays(GL_TRIANGLES, static_cast<GLint>(i * 6), 6);
    }

    vsgl::BindStreamVertexArray();
    if (was_culling) {
        GFXEnable(CULLFACE);
    }
    if (was_writing_depth) {
        GFXEnable(DEPTHWRITE);
    }
    GFXPopBlendMode();
}

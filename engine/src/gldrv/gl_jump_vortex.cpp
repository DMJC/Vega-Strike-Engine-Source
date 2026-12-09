/*
 * gl_jump_vortex.cpp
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
 * The jump drive's portal, in four additive layers:
 *
 *  0. a shallow cone, its open rim facing the viewer and its apex receding
 *     along the vortex's forward axis, carrying the purple spiral: arms,
 *     wisps, filaments, haze and outward-drifting particles, all built from
 *     one tileable fBm noise texture wound into a spiral in polar coordinates;
 *  1. a counter-rotating white-hot core on a quad at the cone's apex;
 *  2. the jump_energy_cloud.png picture across the mouth, on a finely
 *     subdivided square whose vertices a travelling wave packet pushes about,
 *     so the picture ripples in rings; it shows first, before the cone appears;
 *  3. the jump_pink_cloud.png picture on a square across the mouth, which
 *     spins, grows and then contracts.
 *
 * The look was tuned in tools/jump_vortex_viewer, and its settings are baked
 * into the fragment shader below as constants. gfx/jump_vortex.cpp runs each
 * vortex's timeline and hands this code the brightness and size of each layer.
 *
 * Like the planet halos, this is a native core-profile program with its own
 * vertex array, not a fixed-function or translated data-set shader.
 *
 * GFXDrawJumpTunnel draws the pilot's view of their own jump over the whole
 * screen with the same noise: a white-out, then rolling cloud walls rushing past
 * round a white-hot opening, with speed lines, until the opening widens onto
 * the destination. Its look is the viewer's tunnel.frag, baked likewise;
 * gfx/jump_tunnel.cpp runs its timeline.
 */

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <string>
#include <vector>

#include "gl_globals.h"
#include "gl_renderer.h"
#include "gl_ffp_compat.h"
#include "gl_ffp_state.h"
#include "src/gfxlib.h"
#include "src/vs_logging.h"

namespace {

/// Texture units the noise and the picture are bound to; high, out of the way of the engine's own
constexpr int kNoiseUnit = 7;
constexpr int kPictureUnit = 6;
constexpr int kNoiseSize = 256;
/// Segments round the cone's rim
constexpr int kConeSegments = 128;
/// Cells along each side of the energy cloud's mesh
constexpr int kCloudCells = 128;

const char *const kVertexBody = R"GLSL(
layout(location = 0) in vec3 a_position;   // relative to the camera, metres
layout(location = 1) in vec2 a_uv;         // -1..1 across the layer

uniform mat4 u_projection;
uniform float u_scale;

out vec2 v_uv;

void main() {
    v_uv = a_uv;
    gl_Position = u_projection * vec4(a_position * u_scale, 1.0);
}
)GLSL";

const char *const kFragmentBody = R"GLSL(
// Baked from tools/jump_vortex_viewer (bake_vortex.py): its vortex.frag with the
// settings in its vortex_params.txt made constants. Change the look in the viewer, then bake again.

in vec2 v_uv;               // -1..1 across the disc

uniform sampler2D u_noise;  // tileable greyscale fBm
uniform float u_time;       // the vortex's animation clock (runs backwards while it collapses, if set)
uniform float u_intensity;  // 0..1
uniform vec2 u_seed;        // offset into the noise
uniform int u_layer;        // 0 cone, 1 core quad, 3 pink cloud picture
uniform sampler2D u_pink_tex;   // jump_pink_cloud.png
uniform float u_pink_angle;     // radians it has turned

// Simple swirl

// Spiral and motion
const float k_twist = 0.646;          // turns of angular offset, rim to core
const float k_twist_curve = 0.1;    // exponent on the radius: 0.5 winds hardest near the core
const float k_spin = 0.262;           // turns per second
const int k_spin_reverse = 0;     // 1: the arms turn the other way
const float k_inflow = 0.676;         // inward drift, log-radius units per second
const float k_spaghetti = 0.0;      // spaghettification: how much longer features get towards the rim
const float k_spaghetti_curve = 0.644;// how the stretch grows with radius: 1 steadily, > 1 mostly near the rim
// Turbulence
const float k_turb_scale = 0.187;
const float k_turb_speed = 2.374;
const float k_turb_angle = 0.09;
const float k_turb_radius = 0.28;
// Broad ribbons
const int k_arm_count = 8;
const float k_arm_shape = 0.783;      // exponent on the arm wave: < 1 fattens the arms
const float k_arm_mix = 0.32;        // 0 all noise .. 1 all regular arms
const int k_ribbon_freq = 2;
const float k_ribbon_radial = 1.41;
const float k_ribbon_lo = 0.211;
const float k_ribbon_hi = 0.683;
// Wisps
const int k_wisp_freq = 10;
const float k_wisp_radial = 0.05;
const float k_wisp_speed = 2.168;
const float k_wisp_lo = 0.134;
const float k_wisp_hi = 0.399;
// Filaments
const int k_fil_freq = 9;
const float k_fil_radial = 1.655;
const float k_fil_power = 5.424;
const float k_fil_gain = 3.424;
// Mixing and brightness
const float k_w_ribbons = 0.87;
const float k_w_wisps = 0.533;
const float k_w_fil = 2.0;
const float k_gain = 1.088;
const float k_inner_boost = 2.088;
const float k_outer_dim = 0.349;
const float k_edge_start = 0.5;
const float k_haze = 0.64;
const float k_outer_wisps = 0.541;
// Glow and core
const float k_glow = 2.0;
const float k_glow_size = 1.0;
const float k_core_size = 0.5;
const float k_core_gain = 0.9;
const float k_core_spin = 0.209;
const int k_core_spin_reverse = 0;    // 1: the core turns the other way
const float k_core_flow = 0.22;
const float k_mottle = 0.7;
// Outward-moving white particles
const int k_particle_count = 0;
const float k_particle_speed = 1.0;
const float k_particle_turns = 2.0;
const int k_particle_reverse = 0;     // 1: the particles curl the other way
const float k_particle_spread = 1.0;    // how far out they go, fraction of the cone's radius
const float k_particle_size = 0.001;
const float k_particle_gain = 0.424;
// Colours
const vec3 k_c0 = vec3(0.094118, 0.0, 0.301961);              // outer wisps
const vec3 k_c1 = vec3(0.223529, 0.0, 0.658824);              // dark plasma
const vec3 k_c2 = vec3(0.333333, 0.0, 1.0);              // main ribbons
const vec3 k_c3 = vec3(0.47451, 0.25098, 1.0);              // bright plasma
const vec3 k_c4 = vec3(0.478533, 0.361351, 0.715686);              // inner highlights
const vec3 k_glow_color = vec3(0.333333, 0.0, 1.0);
const vec3 k_core_color = vec3(0.901961, 0.701961, 1.0);      // the core's edge; its middle is white

out vec4 frag_color;

const float TAU = 6.28318531;

// -1 when a part's Reverse switch is on
float direction(int reverse) {
    return reverse == 1 ? -1.0 : 1.0;
}

float noise(vec2 p) {
    return texture(u_noise, p).r;
}

vec3 ramp(float d) {
    float x = clamp(d, 0.0, 1.0) * 4.0;
    if (x < 1.0) {
        return mix(k_c0, k_c1, x);
    }
    if (x < 2.0) {
        return mix(k_c1, k_c2, x - 1.0);
    }
    if (x < 3.0) {
        return mix(k_c2, k_c3, x - 2.0);
    }
    return mix(k_c3, k_c4, x - 3.0);
}

float particle_hash(float n) {
    return fract(sin(n * 127.1 + 311.7) * 43758.5453);
}

float particle_field(vec2 uv) {
    float light = 0.0;
    float pixel = max(fwidth(uv.x), fwidth(uv.y));
    for (int i = 0; i < 64; ++i) {
        if (i >= k_particle_count) break;
        float id = float(i) + u_seed.x * 71.0 + u_seed.y * 193.0;
        float phase = fract(particle_hash(id + 2.0) + u_time * k_particle_speed
                            * mix(0.75, 1.25, particle_hash(id + 3.0)));
        float radius = phase * 0.96 * k_particle_spread;
        float angle = TAU * (particle_hash(id + 4.0) + k_particle_turns * direction(k_particle_reverse) * phase);
        vec2 center = radius * vec2(cos(angle), sin(angle));
        float size = k_particle_size * mix(0.6, 1.4, particle_hash(id + 5.0));
        float distance_to_particle = length(uv - center);
        float dot_light = 1.0 - smoothstep(max(size - pixel, 0.0), size + pixel, distance_to_particle);
        float glow = exp(-distance_to_particle * distance_to_particle / max(size * size * 12.0, 0.0000001));
        float fade = smoothstep(0.02, 0.14, phase) * (1.0 - smoothstep(0.75, 1.0, phase));
        light += (dot_light + 0.3 * glow) * fade * mix(0.6, 1.0, particle_hash(id + 6.0));
    }
    return light * k_particle_gain;
}

void main() {
    vec2 uv = v_uv;
    if (u_layer == 3) {
        // The picture fills a square whose corners stay inside this quad (sqrt 2 larger)
        // however it turns, so nothing is clipped
        float c = cos(u_pink_angle);
        float s = sin(u_pink_angle);
        vec2 p = mat2(c, s, -s, c) * uv * 1.41421356;
        if (abs(p.x) > 1.0 || abs(p.y) > 1.0) {
            discard;
        }
        vec4 picture = texture(u_pink_tex, vec2(p.x * 0.5 + 0.5, 0.5 - p.y * 0.5));
        // The picture is not quite clear at its borders: fade them out so no square edge shows
        float border = 1.0 - smoothstep(0.88, 1.0, max(abs(p.x), abs(p.y)));
        frag_color = vec4(picture.rgb * picture.a * border * u_intensity, 1.0);
        return;
    }
    float r = length(uv);
    if (r >= 1.0) {
        discard;
    }
    if (u_layer == 1) {
    vec3 color = k_glow_color * exp(-r * r / k_glow_size) * k_glow * (1.0 - smoothstep(k_edge_start, 1.0, r));
    float angle = atan(uv.y, uv.x) / TAU;
    float t = u_time;
    float core = exp(-r * r / k_core_size);
    // A separate, counter-rotating energy layer: its motion does not depend
    // on the purple arms' spin, inflow, or turbulence controls.
    float ca = angle + k_core_spin * direction(k_core_spin_reverse) * t + 0.35 * (1.0 - sqrt(max(r, 0.0)));
    float cr = log(max(r, 0.008)) * 0.38 - k_core_flow * t;
    float energy = noise(vec2(ca * 5.0, cr) + u_seed * 1.3);
    float fine = noise(vec2(ca * 9.0, cr * 1.7) + u_seed.yx * 2.1);
    float mottle = mix(1.0, 0.35 + 0.85 * energy + 0.35 * fine, k_mottle);
    float halo_core = exp(-r * r / max(k_core_size * 2.5, 0.001));
    color += k_core_color * halo_core * 0.18 * k_core_gain;
    color += mix(k_core_color, vec3(1.0), core * core) * core * mottle * k_core_gain;
    // Out to nothing at the quad's edge, which the cone's rim no longer hides once
    // the core and the arms have sizes of their own
    color *= 1.0 - smoothstep(0.75, 1.0, r);

        frag_color = vec4(color * u_intensity, 1.0);
        return;
    }
    float t = u_time;

    vec2 warp = vec2(noise(uv * k_turb_scale + u_seed + vec2(0.021, 0.013) * t * k_turb_speed),
                     noise(uv * k_turb_scale + u_seed.yx + vec2(-0.017, 0.023) * t * k_turb_speed)) - 0.5;

    float rad = max(r * (1.0 + warp.y * k_turb_radius), 0.002);
    float angle = atan(uv.y, uv.x) / TAU;
    float a = angle + k_twist * (1.0 - pow(rad, k_twist_curve)) + k_spin * direction(k_spin_reverse) * t + warp.x * k_turb_angle;

    // Spaghettification: features are stretched along the spiral by 1 + k r^p, so they grow
    // longer (not wider) the further out they are. This is the integral of 1 / (r (1 + k r^p)):
    // with k = 0 it is plain log(r), where features keep their shape at every radius.
    float lr = log(rad) - log(1.0 + k_spaghetti * pow(rad, k_spaghetti_curve)) / k_spaghetti_curve;
    float inflow = k_inflow * t;

    // Slowly varying, periodic perturbations break the evenly spaced pinwheel.
    float irregular = 0.045 * sin(TAU * (3.0 * a + lr * 0.24 - inflow * 0.3))
                    + 0.025 * sin(TAU * (5.0 * a - lr * 0.16 + inflow * 0.2));
    float arms = pow(0.5 + 0.5 * cos(TAU * float(k_arm_count) * (a + irregular)), k_arm_shape);
    float base = noise(vec2(a * float(k_ribbon_freq), lr * k_ribbon_radial - inflow) + u_seed);
    float ribbons = smoothstep(k_ribbon_lo, k_ribbon_hi, mix(base, arms, k_arm_mix));

    float wisps = smoothstep(k_wisp_lo, k_wisp_hi,
            noise(vec2(a * float(k_wisp_freq), lr * k_wisp_radial - inflow * k_wisp_speed) + u_seed * 1.7));

    float filaments = pow(noise(vec2(a * float(k_fil_freq), lr * k_fil_radial - inflow * 0.5) + u_seed * 2.3),
            k_fil_power) * k_fil_gain;

    float edge = 1.0 - smoothstep(k_edge_start, 1.0, r);
    float density = (ribbons * k_w_ribbons + wisps * k_w_wisps + filaments * k_w_fil)
            * edge * mix(k_inner_boost, k_outer_dim, r);
    // Compress highlights before adding the core so purple detail remains visible.
    float plasma = 1.0 - exp(-density * k_gain);
    vec3 color = ramp(plasma) * plasma;

    // A diffuse, broken cloud and thin trailing streaks extend beyond the
    // brighter ribbons. Both are periodic across the polar seam.
    float cloud = noise(vec2(a * 3.0, lr * 0.28 - inflow * 0.55) + u_seed * 1.4);
    float halo = exp(-r * r / 0.48) * smoothstep(0.2, 0.8, cloud);
    color += k_c1 * halo * k_haze * edge;
    float streak = pow(noise(vec2(a * 11.0, lr * 0.16 - inflow * 0.7) + u_seed * 2.7), 6.0);
    float outer = smoothstep(0.35, 0.65, r) * (1.0 - smoothstep(0.78, 1.0, r));
    color += k_c3 * streak * outer * k_outer_wisps;



    color += vec3(particle_field(uv));
    frag_color = vec4(color * u_intensity, 1.0);
}
)GLSL";

const char *const kCloudVertexBody = R"GLSL(
// Baked from tools/jump_vortex_viewer (bake_vortex.py): its warp_cloud.vert with the
// settings in its vortex_params.txt made constants. The radial amplitude stays a uniform:
// the CPU limits it so the mesh never folds.

layout(location = 0) in vec2 a_position;   // original position, -1..1
layout(location = 1) in vec2 a_uv;         // original texture coordinate

uniform mat4 u_projection;
uniform vec3 u_center;          // centre of the vortex's mouth, relative to the camera, metres
uniform vec3 u_right;           // the mouth's axes, scaled to the cloud's half-width and half-height
uniform vec3 u_up;
uniform vec3 u_forward;         // unit, along the cone
uniform float u_scale;          // GFX_SCALE
uniform float u_progress;       // 0..1 through the ripple animation
uniform int u_deform;           // 0: draw the flat mesh (before and after the animation)
const int k_ec_mode = 0;             // 0 radial XY, 1 perpendicular Z, 2 both
const float k_ec_travel = 1.4;         // how far the packet's centre moves over the animation
const float k_ec_wavelength = 0.14;     // distance between ripples
const float k_ec_packet = 0.16;         // Gaussian sigma of the packet
uniform float u_radial_amp;     // radial displacement (already limited so nothing folds)
const float k_ec_z_amp = 0.0;          // perpendicular displacement
const float k_ec_attack_end = 0.15;     // deformation grows in over 0..attack_end
const float k_ec_decay_start = 0.55;    // and dies away over decay_start..decay_end
const float k_ec_decay_end = 1.0;
const float k_ec_damping = 0.0;        // extra exponential damping over the animation (0: none)
const float k_ec_edge_start = 0.8;     // the quad's border is held still from here outward
const float k_ec_edge_end = 1.0;

out vec2 v_uv;

const float TWO_PI = 6.28318530718;

// Scalar displacement at an original position: wave x packet x time x falloffs
float displacement(vec2 original, float t) {
    float r = length(original);
    float distance_to_packet = r - t * k_ec_travel;
    float wave = sin(TWO_PI * distance_to_packet / k_ec_wavelength);
    float q = distance_to_packet / k_ec_packet;
    float envelope = exp(-0.5 * q * q);
    float temporal = smoothstep(0.0, k_ec_attack_end, t) * (1.0 - smoothstep(k_ec_decay_start, k_ec_decay_end, t))
            * exp(-k_ec_damping * t);
    float centre = smoothstep(0.0, 0.05, r);
    float edge = 1.0 - smoothstep(k_ec_edge_start, k_ec_edge_end, max(abs(original.x), abs(original.y)));
    return wave * envelope * temporal * centre * edge;
}

void main() {
    v_uv = a_uv;
    vec3 position = vec3(a_position, 0.0);
    if (u_deform == 1) {
        float t = clamp(u_progress, 0.0, 1.0);
        float d = displacement(a_position, t);
        float r = length(a_position);
        vec2 direction = a_position / max(r, 0.00001);
        if (k_ec_mode != 1) {
            position.xy += direction * d * u_radial_amp;
        }
        if (k_ec_mode != 0) {
            position.z += d * k_ec_z_amp;
        }
    }
    // The ripple's z is in the quad's half-widths, towards the viewer as in the viewer (forward points away)
    vec3 world = u_center + u_right * position.x + u_up * position.y - u_forward * (position.z * length(u_right));
    gl_Position = u_projection * vec4(world * u_scale, 1.0);
}
)GLSL";

const char *const kCloudFragmentBody = R"GLSL(
// The energy cloud's texture, unlit, at the given opacity. Drawn additively
// (ONE, ONE) like the rest of the effect, so the colour is the texture's
// colour times its own alpha times the opacity, applied once.

in vec2 v_uv;

uniform sampler2D u_texture;
uniform float u_opacity;        // 0..maximum opacity

out vec4 frag_color;

void main() {
    vec4 picture = texture(u_texture, v_uv);
    frag_color = vec4(picture.rgb * picture.a * u_opacity, 1.0);
}
)GLSL";

const char *const kTunnelVertexBody = R"GLSL(
uniform mat4 u_projection;      // the eye's projection and view rotation, as the vortices use

out vec3 v_ray;

// One triangle that covers the screen. Each corner's view direction is the
// unprojected point on the near plane: linear across the screen, so it can be
// interpolated, and the fragment shader divides it out per pixel.
void main() {
    vec2 corner = vec2(float((gl_VertexID << 1) & 2), float(gl_VertexID & 2)) * 2.0 - 1.0;
    v_ray = (inverse(u_projection) * vec4(corner, -1.0, 1.0)).xyz;
    gl_Position = vec4(corner, 0.0, 1.0);
}
)GLSL";

const char *const kTunnelFragmentBody = R"GLSL(
// Baked from tools/jump_vortex_viewer: its tunnel.frag with the settings in its
// vortex_params.txt made constants. Change the look in the viewer, then bake again.

in vec3 v_ray;                  // view direction, unnormalised, camera-relative world space
uniform vec3 u_right;           // the ship camera's axes
uniform vec3 u_up;
uniform vec3 u_forward;
uniform float u_tan_half;       // tan of half the monitor's vertical field of view

uniform vec2 u_resolution;      // pixels
uniform sampler2D u_noise;      // tileable greyscale fBm
uniform vec2 u_seed;
uniform float u_t;              // seconds since the white-out began
uniform float u_white;          // white-out cover, 0..1
uniform float u_tunnel;         // tunnel cover, 0..1
uniform float u_exit;           // how far the exit has opened, 0..1
uniform float u_dest;           // destination sky cover, 0..1
uniform float u_streaks;        // speed lines, 0..1

// Walls
const float k_tn_speed = 2.5;       // how fast the walls rush past
const float k_tn_depth = 1.0;       // depth scale: larger stretches the bands out
const float k_tn_spin = -0.5;        // turns per second
const int k_tn_around = 3;        // cloud lumps around the tunnel
const float k_tn_contrast = 1.0;
const float k_tn_bands = 0.25;       // strength of the concentric bands
const float k_tn_bright = 1.0;
const vec3 k_tn_dark = vec3(0.415686, 0.168627, 0.878431);         // deep purple
const vec3 k_tn_mid = vec3(0.780392, 0.490196, 0.921569);          // pink-lilac
const vec3 k_tn_light = vec3(0.956863, 0.901961, 1.0);        // near-white
const vec3 k_tn_tint = vec3(0.498039, 0.878431, 0.941176);         // the odd cyan glint
const float k_tn_tint_amount = 0.12;
// The opening ahead
const float k_tn_hole = 0.33;        // radius, fraction of the screen's half-height
const float k_tn_hole_rag = 0.35;    // how ragged its edge is
const float k_tn_hole_spikes = 0.35; // radial spikes on its edge
const float k_tn_hole_glow = 0.6;   // glow of the walls nearest it
const float k_tn_ring = 0.5;        // the faint thin ring inside it
const float k_tn_ring_radius = 0.14;
// Speed lines
const int k_st_count = 150;         // slots round the circle
const float k_st_density = 0.25;     // fraction of slots with a line
const float k_st_speed = 0.9;
const float k_st_length = 0.45;      // length, as a fraction of how far out the line's head is
const float k_st_width = 4.0;       // pixels, at the edge of the screen
const float k_st_inner = 0.12;       // radius they start from
const float k_st_gain = 1.2;
// Exit
const float k_ex_stars = 1.0;
const vec3 k_ex_wall_tint = vec3(0.541176, 0.415686, 0.376471);    // the walls dull towards this as the exit opens
const int k_ex_reveal = 1;        // 1: the exit opens onto whatever is behind (the game's real sky),
                                // 0: onto this shader's own starry black

out vec4 frag_color;

const float TAU = 6.28318531;

float noise(vec2 p) {
    return texture(u_noise, p).r;
}

float hash(float n) {
    return fract(sin(n * 127.1 + 311.7) * 43758.5453);
}

float hash2(vec2 p) {
    return fract(sin(dot(p, vec2(127.1, 311.7))) * 43758.5453);
}

// The destination: black sky with stars
vec3 destination(vec2 p, float rho) {
    vec3 sky = vec3(0.0);
    vec2 px = (p * 0.5 + 0.5) * u_resolution.y;
    vec2 cell = floor(px / 7.0);
    float h = hash2(cell + u_seed * 13.0);
    if (h > 0.965) {
        vec2 centre = (cell + vec2(hash2(cell + 3.1), hash2(cell + 7.7))) * 7.0;
        float d = length(px - centre);
        sky += vec3(1.0, 0.92, 0.88) * (h - 0.965) * 28.0 * exp(-d * d / 0.7) * k_ex_stars;
    }
    return sky;
}

// The rushing cloud walls
vec3 walls(float rho, float turns) {
    float t = u_t;
    float z = k_tn_depth / max(rho, 0.03);          // depth along the tunnel
    float w = z + k_tn_speed * t;                    // scrolls outward past the camera
    float a = turns + k_tn_spin * t;
    float k = float(k_tn_around);
    // Lumps are longer around the tunnel than along it, so they read as rolling rings
    float big = noise(vec2(a * k, w * 0.9) + u_seed);
    float mid = noise(vec2(a * k * 2.0, w * 2.2) + u_seed * 1.7);
    float fine = noise(vec2(a * k * 5.0, w * 5.0) + u_seed * 2.3);
    float cloud = big * 0.55 + mid * 0.3 + fine * 0.15;
    float bands = 0.5 + 0.5 * sin(TAU * (w * 1.5 + big * 0.8));
    float v = clamp((cloud - 0.5) * (1.0 + 3.0 * k_tn_contrast) + 0.5 + (bands - 0.5) * k_tn_bands, 0.0, 1.0);
    vec3 color = mix(k_tn_dark, k_tn_mid, smoothstep(0.15, 0.6, v));
    color = mix(color, k_tn_light, smoothstep(0.7, 1.0, v));
    float glint = pow(noise(vec2(a * k * 7.0, w * 6.0) + u_seed * 3.1), 14.0);
    color = mix(color, k_tn_tint, clamp(glint * k_tn_tint_amount * 8.0, 0.0, 1.0));
    return color * k_tn_bright;
}

// Thin white lines streaking outward, faster and longer the further out they are
float speed_lines(float rho, float turns01) {
    float total = 0.0;
    for (int layer = 0; layer < 2; ++layer) {
        float n = float(k_st_count) * (layer == 0 ? 1.0 : 1.7);
        float slot = floor(turns01 * n);
        for (int k = -1; k <= 1; ++k) {
            float s = mod(slot + float(k), n);
            float id = s + float(layer) * 1013.0 + u_seed.x * 71.0;
            if (hash(id) > k_st_density) {
                continue;
            }
            float centre = (s + 0.5 + (hash(id + 1.0) - 0.5) * 0.6) / n;
            float phase = fract(hash(id + 2.0) + u_t * k_st_speed * mix(0.6, 1.4, hash(id + 3.0)));
            float head = mix(k_st_inner, 2.4, phase * phase);   // accelerates outward
            float tail = head - k_st_length * head;
            if (rho > head || rho < tail) {
                continue;
            }
            float d = turns01 - centre;
            d -= floor(d + 0.5);                                 // wrap to -1/2..1/2 turn
            float across = abs(d) * TAU * rho * u_resolution.y * 0.5;   // pixels from the line
            float width = k_st_width * (0.35 + 0.65 * min(head, 1.5));
            float line = 1.0 - smoothstep(width * 0.5, width * 0.5 + 1.0, across);
            float taper = smoothstep(tail, tail + (head - tail) * 0.4, rho);
            total += line * taper * mix(0.6, 1.0, hash(id + 4.0));
        }
    }
    return total * k_st_gain;
}

void main() {
    float aspect = u_resolution.x / max(u_resolution.y, 1.0);
    // Where this pixel looks, in screen half-heights on the monitor (as v_pos * (aspect, 1) there)
    vec3 local = vec3(dot(v_ray, u_right), dot(v_ray, u_up), dot(v_ray, u_forward));
    vec2 p = local.xy / (max(local.z, 1e-4 * length(local)) * u_tan_half);
    float rho = length(p);
    float turns = atan(p.y, p.x) / TAU;
    float turns01 = fract(turns);

    // Premultiplied colour and coverage, layered back to front
    vec3 color = vec3(0.0);
    float alpha = 0.0;

    // What the exit opens onto, premultiplied: this shader's own sky, or nothing (see through)
    float own = k_ex_reveal == 1 ? 0.0 : 1.0;
    vec3 sky = destination(p, rho) * own;
    color = sky * u_dest;
    alpha = own * u_dest;

    if (u_tunnel > 0.0) {
        // The opening: a ragged, spiky white disc that widens past the screen as the exit opens
        float rag = noise(vec2(turns * 7.0, u_t * 0.4) + u_seed) - 0.5;
        float spikes = pow(noise(vec2(turns * 41.0, u_t * 0.9) + u_seed * 1.9), 3.0);
        float open = u_exit * u_exit;
        // The spikes settle as the exit opens
        float hole = k_tn_hole * (1.0 + k_tn_hole_rag * rag + k_tn_hole_spikes * spikes * (1.0 - u_exit))
                * mix(1.0, 7.0, open);
        float inside = 1.0 - smoothstep(hole * 0.93, hole * 1.04, rho);

        vec3 opening = vec3(1.0) * (1.0 - k_tn_ring * 0.18
                * exp(-pow((rho - k_tn_ring_radius) / 0.005, 2.0)));
        float opened = smoothstep(0.0, 0.35, u_exit);
        opening = mix(opening, sky, opened);
        float opening_cover = mix(1.0, own, opened);

        vec3 wall = walls(rho, turns);
        wall += k_tn_light * k_tn_hole_glow * exp(-max(rho - hole, 0.0) / 0.12);
        // The walls dull towards the destination's colours as the exit opens
        wall = mix(wall, wall * k_ex_wall_tint * 1.6, smoothstep(0.1, 0.6, u_exit));
        // The tunnel, premultiplied, over the destination
        vec3 tunnel_color = mix(wall, opening, inside) * u_tunnel;
        float tunnel_cover = mix(1.0, opening_cover, inside) * u_tunnel;
        color = tunnel_color + (1.0 - tunnel_cover) * color;
        alpha = tunnel_cover + (1.0 - tunnel_cover) * alpha;
    }

    color += vec3(1.0, 0.97, 1.0) * speed_lines(rho, turns01) * u_streaks;

    color = mix(color, vec3(1.0), u_white);
    alpha = mix(alpha, 1.0, u_white);
    frag_color = vec4(color, alpha);
}
)GLSL";

struct TunnelProgram {
    bool tried = false;
    GLuint program = 0;
    GLuint vao = 0;             ///empty: the vertex shader makes its own corners
    GLint resolution = -1;
    GLint noise_sampler = -1;
    GLint seed = -1;
    GLint time = -1;
    GLint white = -1;
    GLint tunnel = -1;
    GLint exit = -1;
    GLint dest = -1;
    GLint streaks = -1;
    GLint projection = -1;
    GLint right = -1;
    GLint up = -1;
    GLint forward = -1;
    GLint tan_half = -1;
};

TunnelProgram g_tunnel;

struct VortexProgram {
    bool tried = false;
    GLuint program = 0;
    GLuint vao = 0;
    GLuint vbo = 0;
    GLuint noise = 0;
    GLint projection = -1;
    GLint scale = -1;
    GLint noise_sampler = -1;
    GLint picture_sampler = -1;
    GLint time = -1;
    GLint intensity = -1;
    GLint seed = -1;
    GLint layer = -1;
    GLint picture_angle = -1;
};

VortexProgram g_vortex;

/// The energy cloud: its picture on a grid of kCloudCells squared cells over -1..1
struct CloudProgram {
    bool tried = false;
    GLuint program = 0;
    GLuint vao = 0;
    GLuint vbo = 0;
    GLuint ibo = 0;
    GLsizei index_count = 0;
    GLint projection = -1;
    GLint scale = -1;
    GLint center = -1;
    GLint right = -1;
    GLint up = -1;
    GLint forward = -1;
    GLint progress = -1;
    GLint deform = -1;
    GLint radial_amp = -1;
    GLint picture_sampler = -1;
    GLint opacity = -1;
};

CloudProgram g_cloud;

uint32_t Hash(uint32_t x, uint32_t y, uint32_t octave) {
    uint32_t h = x * 0x8da6b343u ^ y * 0xd8163841u ^ octave * 0xcb1ab31fu;
    h ^= h >> 13;
    h *= 0x5bd1e995u;
    h ^= h >> 15;
    return h;
}
float LatticeNoise(float x, float y, int period, uint32_t octave) {
    const int x0 = static_cast<int>(std::floor(x));
    const int y0 = static_cast<int>(std::floor(y));
    float fx = x - static_cast<float>(x0);
    float fy = y - static_cast<float>(y0);
    fx = fx * fx * fx * (fx * (fx * 6.0f - 15.0f) + 10.0f);
    fy = fy * fy * fy * (fy * (fy * 6.0f - 15.0f) + 10.0f);
    auto at = [&](int ix, int iy) {
        const uint32_t wx = static_cast<uint32_t>(((ix % period) + period) % period);
        const uint32_t wy = static_cast<uint32_t>(((iy % period) + period) % period);
        return static_cast<float>(Hash(wx, wy, octave) & 0xffffu) / 65535.0f;
    };
    const float a = at(x0, y0) + (at(x0 + 1, y0) - at(x0, y0)) * fx;
    const float b = at(x0, y0 + 1) + (at(x0 + 1, y0 + 1) - at(x0, y0 + 1)) * fx;
    return a + (b - a) * fy;
}
std::vector<unsigned char> MakeNoise() {
    std::vector<float> values(kNoiseSize * kNoiseSize);
    float lo = 1e9f;
    float hi = -1e9f;
    for (int y = 0; y < kNoiseSize; ++y) {
        for (int x = 0; x < kNoiseSize; ++x) {
            float sum = 0;
            float amplitude = 0.5f;
            int period = 4;
            for (uint32_t octave = 0; octave < 6; ++octave) {
                const float scale = static_cast<float>(period) / kNoiseSize;
                sum += amplitude * LatticeNoise(x * scale, y * scale, period, octave);
                amplitude *= 0.5f;
                period *= 2;
            }
            values[y * kNoiseSize + x] = sum;
            lo = std::min(lo, sum);
            hi = std::max(hi, sum);
        }
    }
    std::vector<unsigned char> texels(values.size());
    const float range = std::max(hi - lo, 1e-6f);
    for (size_t i = 0; i < values.size(); ++i) {
        texels[i] = static_cast<unsigned char>(std::lround((values[i] - lo) / range * 255.0f));
    }
    return texels;
}

bool EnsureProgram() {
    if (g_vortex.tried) {
        return g_vortex.program != 0;
    }
    g_vortex.tried = true;
    const std::string version = vsgl::CurrentProfile().GLSLVersionDirective() + "\n";
    g_vortex.program = vsgl::BuildProgram(version + kVertexBody, version + kFragmentBody, "jump vortex");
    if (g_vortex.program == 0) {
        VS_LOG(error, "Jump vortices are disabled: their shader did not build");
        return false;
    }
    const GLuint p = g_vortex.program;
    g_vortex.projection = (*glGetUniformLocation_p)(p, "u_projection");
    g_vortex.scale = (*glGetUniformLocation_p)(p, "u_scale");
    g_vortex.noise_sampler = (*glGetUniformLocation_p)(p, "u_noise");
    g_vortex.picture_sampler = (*glGetUniformLocation_p)(p, "u_pink_tex");
    g_vortex.time = (*glGetUniformLocation_p)(p, "u_time");
    g_vortex.intensity = (*glGetUniformLocation_p)(p, "u_intensity");
    g_vortex.seed = (*glGetUniformLocation_p)(p, "u_seed");
    g_vortex.layer = (*glGetUniformLocation_p)(p, "u_layer");
    g_vortex.picture_angle = (*glGetUniformLocation_p)(p, "u_pink_angle");

    (*glGenVertexArrays_p)(1, &g_vortex.vao);
    (*glGenBuffersARB_p)(1, &g_vortex.vbo);
    (*glBindVertexArray_p)(g_vortex.vao);
    GFXBindBuffer(g_vortex.vbo);
    (*glEnableVertexAttribArray_p)(0);
    (*glVertexAttribPointer_p)(0, 3, GL_FLOAT, GL_FALSE, 5 * sizeof(float), nullptr);
    (*glEnableVertexAttribArray_p)(1);
    (*glVertexAttribPointer_p)(1, 2, GL_FLOAT, GL_FALSE, 5 * sizeof(float),
            reinterpret_cast<const void *>(3 * sizeof(float)));
    vsgl::BindStreamVertexArray();

    // The noise lives on its own unit; leave that unit's binding as it was
    const std::vector<unsigned char> texels = MakeNoise();
    GLint active = GL_TEXTURE0;
    glGetIntegerv(GL_ACTIVE_TEXTURE, &active);
    (*glActiveTextureARB_p)(GL_TEXTURE0 + kNoiseUnit);
    GLint previous = 0;
    glGetIntegerv(GL_TEXTURE_BINDING_2D, &previous);
    GLint alignment = 4;
    glGetIntegerv(GL_UNPACK_ALIGNMENT, &alignment);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    glGenTextures(1, &g_vortex.noise);
    glBindTexture(GL_TEXTURE_2D, g_vortex.noise);
    // No mipmaps: the angle's wrap from +1/2 to -1/2 turn would pick a blurry level along a seam
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_REPEAT);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_REPEAT);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAX_LEVEL, 0);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_R8, kNoiseSize, kNoiseSize, 0, GL_RED, GL_UNSIGNED_BYTE, texels.data());
    glPixelStorei(GL_UNPACK_ALIGNMENT, alignment);
    glBindTexture(GL_TEXTURE_2D, static_cast<GLuint>(previous));
    (*glActiveTextureARB_p)(static_cast<GLenum>(active));
    return true;
}

bool EnsureCloudProgram() {
    if (g_cloud.tried) {
        return g_cloud.program != 0;
    }
    g_cloud.tried = true;
    const std::string version = vsgl::CurrentProfile().GLSLVersionDirective() + "\n";
    g_cloud.program = vsgl::BuildProgram(version + kCloudVertexBody, version + kCloudFragmentBody, "jump energy cloud");
    if (g_cloud.program == 0) {
        VS_LOG(error, "The jump vortex's energy cloud is disabled: its shader did not build");
        return false;
    }
    const GLuint p = g_cloud.program;
    g_cloud.projection = (*glGetUniformLocation_p)(p, "u_projection");
    g_cloud.scale = (*glGetUniformLocation_p)(p, "u_scale");
    g_cloud.center = (*glGetUniformLocation_p)(p, "u_center");
    g_cloud.right = (*glGetUniformLocation_p)(p, "u_right");
    g_cloud.up = (*glGetUniformLocation_p)(p, "u_up");
    g_cloud.forward = (*glGetUniformLocation_p)(p, "u_forward");
    g_cloud.progress = (*glGetUniformLocation_p)(p, "u_progress");
    g_cloud.deform = (*glGetUniformLocation_p)(p, "u_deform");
    g_cloud.radial_amp = (*glGetUniformLocation_p)(p, "u_radial_amp");
    g_cloud.picture_sampler = (*glGetUniformLocation_p)(p, "u_texture");
    g_cloud.opacity = (*glGetUniformLocation_p)(p, "u_opacity");

    // The grid: each vertex's position and its texture coordinate, the picture's top row at y = 1
    constexpr int side = kCloudCells + 1;
    std::vector<float> vertices;
    vertices.reserve(side * side * 4);
    for (int j = 0; j < side; ++j) {
        for (int i = 0; i < side; ++i) {
            const float x = -1.0f + 2.0f * static_cast<float>(i) / kCloudCells;
            const float y = -1.0f + 2.0f * static_cast<float>(j) / kCloudCells;
            vertices.insert(vertices.end(), {x, y, 0.5f * x + 0.5f, 0.5f - 0.5f * y});
        }
    }
    static_assert(side * side <= 65536, "the cloud's indices are 16-bit");
    std::vector<uint16_t> indices;
    indices.reserve(kCloudCells * kCloudCells * 6);
    for (int j = 0; j < kCloudCells; ++j) {
        for (int i = 0; i < kCloudCells; ++i) {
            const uint16_t a = static_cast<uint16_t>(j * side + i);
            const uint16_t b = a + 1;
            const uint16_t c = a + side;
            const uint16_t d = c + 1;
            indices.insert(indices.end(), {a, b, d, a, d, c});
        }
    }
    g_cloud.index_count = static_cast<GLsizei>(indices.size());
    (*glGenVertexArrays_p)(1, &g_cloud.vao);
    (*glGenBuffersARB_p)(1, &g_cloud.vbo);
    (*glGenBuffersARB_p)(1, &g_cloud.ibo);
    (*glBindVertexArray_p)(g_cloud.vao);
    GFXBindBuffer(g_cloud.vbo);
    (*glBufferDataARB_p)(GL_ARRAY_BUFFER, vertices.size() * sizeof(float), vertices.data(), GL_STATIC_DRAW);
    (*glEnableVertexAttribArray_p)(0);
    (*glVertexAttribPointer_p)(0, 2, GL_FLOAT, GL_FALSE, 4 * sizeof(float), nullptr);
    (*glEnableVertexAttribArray_p)(1);
    (*glVertexAttribPointer_p)(1, 2, GL_FLOAT, GL_FALSE, 4 * sizeof(float),
            reinterpret_cast<const void *>(2 * sizeof(float)));
    (*glBindBufferARB_p)(GL_ELEMENT_ARRAY_BUFFER, g_cloud.ibo);
    (*glBufferDataARB_p)(GL_ELEMENT_ARRAY_BUFFER, indices.size() * sizeof(uint16_t), indices.data(), GL_STATIC_DRAW);
    vsgl::BindStreamVertexArray();
    return true;
}

bool EnsureTunnelProgram() {
    if (g_tunnel.tried) {
        return g_tunnel.program != 0;
    }
    g_tunnel.tried = true;
    // The vortex's program makes the noise both use
    if (!EnsureProgram()) {
        return false;
    }
    const std::string version = vsgl::CurrentProfile().GLSLVersionDirective() + "\n";
    g_tunnel.program = vsgl::BuildProgram(version + kTunnelVertexBody, version + kTunnelFragmentBody, "jump tunnel");
    if (g_tunnel.program == 0) {
        VS_LOG(error, "The jump tunnel is disabled: its shader did not build");
        return false;
    }
    const GLuint p = g_tunnel.program;
    g_tunnel.resolution = (*glGetUniformLocation_p)(p, "u_resolution");
    g_tunnel.noise_sampler = (*glGetUniformLocation_p)(p, "u_noise");
    g_tunnel.seed = (*glGetUniformLocation_p)(p, "u_seed");
    g_tunnel.time = (*glGetUniformLocation_p)(p, "u_t");
    g_tunnel.white = (*glGetUniformLocation_p)(p, "u_white");
    g_tunnel.tunnel = (*glGetUniformLocation_p)(p, "u_tunnel");
    g_tunnel.exit = (*glGetUniformLocation_p)(p, "u_exit");
    g_tunnel.dest = (*glGetUniformLocation_p)(p, "u_dest");
    g_tunnel.streaks = (*glGetUniformLocation_p)(p, "u_streaks");
    g_tunnel.projection = (*glGetUniformLocation_p)(p, "u_projection");
    g_tunnel.right = (*glGetUniformLocation_p)(p, "u_right");
    g_tunnel.up = (*glGetUniformLocation_p)(p, "u_up");
    g_tunnel.forward = (*glGetUniformLocation_p)(p, "u_forward");
    g_tunnel.tan_half = (*glGetUniformLocation_p)(p, "u_tan_half");
    (*glGenVertexArrays_p)(1, &g_tunnel.vao);
    vsgl::BindStreamVertexArray();
    return true;
}

void Push(std::vector<float> &out, const Vector &p, float s, float t) {
    out.insert(out.end(), {p.i, p.j, p.k, s, t});
}

/// A square of half-size `half` across the mouth (depth 0) or at depth `depth` along forward
void PushQuad(std::vector<float> &out, const GFXJumpVortex &v, float half, float depth) {
    const Vector c = v.center + v.forward * depth;
    const Vector r = v.right * half;
    const Vector u = v.up * half;
    Push(out, c - r - u, -1, -1);
    Push(out, c + r - u, 1, -1);
    Push(out, c + r + u, 1, 1);
    Push(out, c - r - u, -1, -1);
    Push(out, c + r + u, 1, 1);
    Push(out, c - r + u, -1, 1);
}

/// The cone, as triangles: rim at the mouth, `arms_size` times the cone's radius, and apex
/// `cone_depth` radii along forward (the arms' size widens it without deepening it)
void PushCone(std::vector<float> &out, const GFXJumpVortex &v) {
    const float radius = v.cone_radius * v.arms_size;
    const Vector apex = v.center + v.forward * (v.cone_depth * v.cone_radius);
    auto rim = [&](int i, float &s, float &t) {
        const float angle = 6.28318530718f * static_cast<float>(i) / kConeSegments;
        s = std::cos(angle);
        t = std::sin(angle);
        return v.center + (v.right * s + v.up * t) * radius;
    };
    for (int i = 0; i < kConeSegments; ++i) {
        float s0, t0, s1, t1;
        const Vector a = rim(i, s0, t0);
        const Vector b = rim(i + 1, s1, t1);
        Push(out, apex, 0, 0);
        Push(out, a, s0, t0);
        Push(out, b, s1, t1);
    }
}

struct Range {
    int layer;
    GLint first;
    GLsizei count;
    float level;
    const GFXJumpVortex *vortex;
};

} // namespace

/// The energy clouds, additively, each on the rippling grid
void DrawClouds(const std::vector<GFXJumpVortex> &vortices) {
    bool any = false;
    for (const GFXJumpVortex &v : vortices) {
        any = any || (v.cloud_radius > 0.0f && v.cloud_level > 0.0f && v.cloud_texture != 0);
    }
    if (!any || !EnsureCloudProgram()) {
        return;
    }
    vsgl::BindProgram(g_cloud.program);
    (*glBindVertexArray_p)(g_cloud.vao);
    (*glUniformMatrix4fv_p)(g_cloud.projection, 1, GL_FALSE, vsglState().Projection().m);
    (*glUniform1f_p)(g_cloud.scale, static_cast<float>(GFX_SCALE));
    (*glUniform1i_p)(g_cloud.picture_sampler, kPictureUnit);
    (*glActiveTextureARB_p)(GL_TEXTURE0 + kPictureUnit);
    for (const GFXJumpVortex &v : vortices) {
        if (v.cloud_radius <= 0.0f || v.cloud_level <= 0.0f || v.cloud_texture == 0) {
            continue;
        }
        glBindTexture(GL_TEXTURE_2D, v.cloud_texture);
        const Vector right = v.right * v.cloud_radius;
        const Vector up = v.up * (v.cloud_radius * v.cloud_aspect);
        (*glUniform3f_p)(g_cloud.center, v.center.i, v.center.j, v.center.k);
        (*glUniform3f_p)(g_cloud.right, right.i, right.j, right.k);
        (*glUniform3f_p)(g_cloud.up, up.i, up.j, up.k);
        (*glUniform3f_p)(g_cloud.forward, v.forward.i, v.forward.j, v.forward.k);
        (*glUniform1f_p)(g_cloud.progress, v.cloud_progress);
        (*glUniform1i_p)(g_cloud.deform, v.cloud_progress > 0.0f && v.cloud_progress < 1.0f ? 1 : 0);
        (*glUniform1f_p)(g_cloud.radial_amp, v.cloud_ripple);
        (*glUniform1f_p)(g_cloud.opacity, std::min(std::max(v.cloud_level, 0.0f), 4.0f));
        glDrawElements(GL_TRIANGLES, g_cloud.index_count, GL_UNSIGNED_SHORT, nullptr);
    }
}

void GFXDrawJumpVortices(const std::vector<GFXJumpVortex> &vortices) {
    if (vortices.empty() || !EnsureProgram()) {
        return;
    }
    std::vector<float> vertices;
    std::vector<Range> ranges;
    auto add = [&](int layer, float level, const GFXJumpVortex &v, auto &&push) {
        if (level <= 0.0f) {
            return;
        }
        const GLint first = static_cast<GLint>(vertices.size() / 5);
        push();
        ranges.push_back({layer, first, static_cast<GLsizei>(vertices.size() / 5) - first, level, &v});
    };
    for (const GFXJumpVortex &v : vortices) {
        if (v.cone_radius > 0.0f) {
            add(0, v.intensity, v, [&] { PushCone(vertices, v); });
            add(1, v.intensity, v, [&] {
                PushQuad(vertices, v, v.cone_radius * v.core_size, v.cone_depth * v.cone_radius);
            });
        }
        if (v.picture_radius > 0.0f && v.picture_texture != 0) {
            // The picture's square fits inside this one, sqrt 2 larger, however it turns
            add(3, v.picture_level, v, [&] { PushQuad(vertices, v, v.picture_radius * 1.41421356f, 0.0f); });
        }
    }
    // Leave culling, depth writes and the two units' bindings as they were found
    const bool was_culling = glIsEnabled(GL_CULL_FACE) == GL_TRUE;
    GLboolean was_writing_depth = GL_TRUE;
    glGetBooleanv(GL_DEPTH_WRITEMASK, &was_writing_depth);
    GLint active = GL_TEXTURE0;
    glGetIntegerv(GL_ACTIVE_TEXTURE, &active);
    (*glActiveTextureARB_p)(GL_TEXTURE0 + kPictureUnit);
    GLint previous_picture = 0;
    glGetIntegerv(GL_TEXTURE_BINDING_2D, &previous_picture);
    (*glActiveTextureARB_p)(GL_TEXTURE0 + kNoiseUnit);
    GLint previous_noise = 0;
    glGetIntegerv(GL_TEXTURE_BINDING_2D, &previous_noise);
    glBindTexture(GL_TEXTURE_2D, g_vortex.noise);

    GFXPushBlendMode();
    GFXBlendMode(ONE, ONE);
    GFXEnable(DEPTHTEST);
    GFXDisable(DEPTHWRITE);
    GFXDisable(CULLFACE);

    DrawClouds(vortices);

    vsgl::BindProgram(g_vortex.program);
    (*glBindVertexArray_p)(g_vortex.vao);
    GFXBindBuffer(g_vortex.vbo);
    (*glBufferDataARB_p)(GL_ARRAY_BUFFER, vertices.size() * sizeof(float), vertices.data(), GL_STREAM_DRAW);

    (*glUniformMatrix4fv_p)(g_vortex.projection, 1, GL_FALSE, vsglState().Projection().m);
    (*glUniform1f_p)(g_vortex.scale, static_cast<float>(GFX_SCALE));
    (*glUniform1i_p)(g_vortex.noise_sampler, kNoiseUnit);
    (*glUniform1i_p)(g_vortex.picture_sampler, kPictureUnit);
    GLuint bound_picture = 0;       ///the clouds' pictures were bound on this unit: rebind for the first
    (*glActiveTextureARB_p)(GL_TEXTURE0 + kPictureUnit);
    glBindTexture(GL_TEXTURE_2D, 0);
    for (const Range &range : ranges) {
        const GFXJumpVortex &v = *range.vortex;
        if (range.layer == 3 && bound_picture != v.picture_texture) {
            (*glActiveTextureARB_p)(GL_TEXTURE0 + kPictureUnit);
            glBindTexture(GL_TEXTURE_2D, v.picture_texture);
            bound_picture = v.picture_texture;
        }
        (*glUniform1i_p)(g_vortex.layer, range.layer);
        (*glUniform1f_p)(g_vortex.time, v.time);
        (*glUniform1f_p)(g_vortex.intensity, std::min(std::max(range.level, 0.0f), 4.0f));
        (*glUniform2f_p)(g_vortex.seed, v.seed, std::fmod(v.seed * 7.31f, 1.0f));
        (*glUniform1f_p)(g_vortex.picture_angle, v.picture_angle);
        glDrawArrays(GL_TRIANGLES, range.first, range.count);
    }

    vsgl::BindStreamVertexArray();
    (*glActiveTextureARB_p)(GL_TEXTURE0 + kNoiseUnit);
    glBindTexture(GL_TEXTURE_2D, static_cast<GLuint>(previous_noise));
    (*glActiveTextureARB_p)(GL_TEXTURE0 + kPictureUnit);
    glBindTexture(GL_TEXTURE_2D, static_cast<GLuint>(previous_picture));
    (*glActiveTextureARB_p)(static_cast<GLenum>(active));
    if (was_culling) {
        GFXEnable(CULLFACE);
    }
    if (was_writing_depth) {
        GFXEnable(DEPTHWRITE);
    }
    GFXPopBlendMode();
}

void GFXDrawJumpTunnel(const GFXJumpTunnel &tunnel) {
    if (tunnel.white <= 0.0f && tunnel.tunnel <= 0.0f && tunnel.streaks <= 0.0f) {
        return;
    }
    if (!EnsureTunnelProgram()) {
        return;
    }
    GLint viewport[4] = {0, 0, 1, 1};
    glGetIntegerv(GL_VIEWPORT, viewport);

    // Leave depth testing, depth writes, culling and the noise unit's binding as they were found
    const bool was_testing_depth = glIsEnabled(GL_DEPTH_TEST) == GL_TRUE;
    const bool was_culling = glIsEnabled(GL_CULL_FACE) == GL_TRUE;
    GLboolean was_writing_depth = GL_TRUE;
    glGetBooleanv(GL_DEPTH_WRITEMASK, &was_writing_depth);
    GLint active = GL_TEXTURE0;
    glGetIntegerv(GL_ACTIVE_TEXTURE, &active);
    (*glActiveTextureARB_p)(GL_TEXTURE0 + kNoiseUnit);
    GLint previous_noise = 0;
    glGetIntegerv(GL_TEXTURE_BINDING_2D, &previous_noise);
    glBindTexture(GL_TEXTURE_2D, g_vortex.noise);

    // Premultiplied alpha, over everything drawn so far
    GFXPushBlendMode();
    GFXBlendMode(ONE, INVSRCALPHA);
    GFXDisable(DEPTHTEST);
    GFXDisable(DEPTHWRITE);
    GFXDisable(CULLFACE);

    vsgl::BindProgram(g_tunnel.program);
    (*glBindVertexArray_p)(g_tunnel.vao);
    (*glUniform2f_p)(g_tunnel.resolution, static_cast<float>(std::max(viewport[2], 1)),
            static_cast<float>(std::max(viewport[3], 1)));
    (*glUniform1i_p)(g_tunnel.noise_sampler, kNoiseUnit);
    (*glUniform2f_p)(g_tunnel.seed, tunnel.seed, std::fmod(tunnel.seed * 7.31f, 1.0f));
    (*glUniform1f_p)(g_tunnel.time, tunnel.time);
    (*glUniform1f_p)(g_tunnel.white, std::min(std::max(tunnel.white, 0.0f), 1.0f));
    (*glUniform1f_p)(g_tunnel.tunnel, std::min(std::max(tunnel.tunnel, 0.0f), 1.0f));
    (*glUniform1f_p)(g_tunnel.exit, std::min(std::max(tunnel.exit, 0.0f), 1.0f));
    (*glUniform1f_p)(g_tunnel.dest, 0.0f);   // the game's own sky is the destination
    (*glUniform1f_p)(g_tunnel.streaks, std::min(std::max(tunnel.streaks, 0.0f), 1.0f));
    (*glUniformMatrix4fv_p)(g_tunnel.projection, 1, GL_FALSE, vsglState().Projection().m);
    (*glUniform3f_p)(g_tunnel.right, tunnel.right.i, tunnel.right.j, tunnel.right.k);
    (*glUniform3f_p)(g_tunnel.up, tunnel.up.i, tunnel.up.j, tunnel.up.k);
    (*glUniform3f_p)(g_tunnel.forward, tunnel.forward.i, tunnel.forward.j, tunnel.forward.k);
    (*glUniform1f_p)(g_tunnel.tan_half, std::max(tunnel.tan_half, 0.01f));
    glDrawArrays(GL_TRIANGLES, 0, 3);

    vsgl::BindStreamVertexArray();
    (*glActiveTextureARB_p)(GL_TEXTURE0 + kNoiseUnit);
    glBindTexture(GL_TEXTURE_2D, static_cast<GLuint>(previous_noise));
    (*glActiveTextureARB_p)(static_cast<GLenum>(active));
    if (was_testing_depth) {
        GFXEnable(DEPTHTEST);
    }
    if (was_writing_depth) {
        GFXEnable(DEPTHWRITE);
    }
    if (was_culling) {
        GFXEnable(CULLFACE);
    }
    GFXPopBlendMode();
}

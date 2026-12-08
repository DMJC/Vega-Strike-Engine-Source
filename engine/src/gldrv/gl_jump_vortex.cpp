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
 *  2. a billowing magenta-to-blue energy cloud across the mouth, which shows
 *     first, before the cone appears;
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
// Baked from tools/jump_vortex_viewer: its vortex.frag with the settings in its
// vortex_params.txt made constants. Change the look in the viewer, then bake again.

in vec2 v_uv;               // -1..1 across the layer's disc or square

uniform sampler2D u_noise;  // tileable greyscale fBm
uniform float u_time;       // seconds since the cone appeared
uniform float u_intensity;  // 0..1
uniform vec2 u_seed;        // offset into the noise
uniform int u_layer;        // 0 cone, 1 core quad, 2 energy cloud, 3 pink cloud picture
uniform sampler2D u_pink_tex;   // jump_pink_cloud.png
uniform float u_pink_angle;     // radians it has turned
uniform float u_cloud_time; // seconds since the cloud began
// Energy cloud
const float k_cloud_gain = 0.201;
const float k_cloud_billow = 0.5;
const float k_cloud_churn = 1.0;
const vec3 k_cloud_center = vec3(0.921569, 0.019608, 0.968627);
const vec3 k_cloud_edge = vec3(0.031373, 0.219608, 0.815686);
const float k_cloud_blend = 0.2;


// Spiral and motion
const float k_twist = 0.627;          // turns of angular offset, rim to core
const float k_twist_curve = 0.5;    // exponent on the radius: 0.5 winds hardest near the core
const float k_spin = 0.202;           // turns per second
const float k_inflow = 0.12;         // inward drift, log-radius units per second
const float k_spaghetti = 0.0;      // spaghettification: how much longer features get towards the rim
const float k_spaghetti_curve = 1.0;// how the stretch grows with radius: 1 steadily, > 1 mostly near the rim
// Turbulence
const float k_turb_scale = 1.158;
const float k_turb_speed = 1.0;
const float k_turb_angle = 0.09;
const float k_turb_radius = 0.28;
// Broad ribbons
const int k_arm_count = 4;
const float k_arm_shape = 0.8;      // exponent on the arm wave: < 1 fattens the arms
const float k_arm_mix = 0.32;        // 0 all noise .. 1 all regular arms
const int k_ribbon_freq = 2;
const float k_ribbon_radial = 0.461;
const float k_ribbon_lo = 0.15;
const float k_ribbon_hi = 0.75;
// Wisps
const int k_wisp_freq = 10;
const float k_wisp_radial = 0.319;
const float k_wisp_speed = 1.6;
const float k_wisp_lo = 0.35;
const float k_wisp_hi = 0.85;
// Filaments
const int k_fil_freq = 9;
const float k_fil_radial = 1.503;
const float k_fil_power = 5.0;
const float k_fil_gain = 2.5;
// Mixing and brightness
const float k_w_ribbons = 1.153;
const float k_w_wisps = 0.504;
const float k_w_fil = 1.559;
const float k_gain = 1.088;
const float k_inner_boost = 2.088;
const float k_outer_dim = 0.55;
const float k_edge_start = 0.5;
const float k_haze = 0.5;
const float k_outer_wisps = 0.65;
// Glow and core
const float k_glow = 0.28;
const float k_glow_size = 0.12;
const float k_core_size = 0.125;
const float k_core_gain = 0.9;
const float k_core_spin = -0.18;
const float k_core_flow = 0.22;
const float k_mottle = 0.7;
// Outward-moving white particles
const int k_particle_count = 56;
const float k_particle_speed = 1.0;
const float k_particle_turns = 2.0;
const float k_particle_size = 0.002;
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
        float radius = phase * 0.96;
        float angle = TAU * (particle_hash(id + 4.0) + k_particle_turns * phase);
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

// A soft, billowing ball of energy: hot magenta in the middle, blue at a ragged,
// cauliflower edge. Sampled in x/y (not polar), so it has no seam.
vec3 energy_cloud(vec2 uv) {
    float t = u_cloud_time * k_cloud_churn;
    float r = length(uv);
    // Large billows push the edge in and out; smaller ones crinkle it
    float big = noise(uv * 0.45 + u_seed + vec2(0.020, -0.013) * t);
    float small = noise(uv * 1.15 + u_seed.yx + vec2(-0.031, 0.024) * t);
    float billow = big * 0.65 + small * 0.35 - 0.5;
    float shape = 1.0 - smoothstep(0.62, 0.98, r + billow * k_cloud_billow);
    // Soft, cloudy texture inside
    float puff = noise(uv * 2.3 + u_seed * 2.9 + vec2(0.04, 0.03) * t);
    float body = shape * (0.72 + 0.56 * puff);
    vec3 color = mix(k_cloud_edge, k_cloud_center, exp(-r * r / k_cloud_blend));
    return color * body * k_cloud_gain;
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
    if (u_layer == 2) {
        frag_color = vec4(energy_cloud(uv) * u_intensity, 1.0);
        return;
    }
    if (u_layer == 1) {
    vec3 color = k_glow_color * exp(-r * r / k_glow_size) * k_glow * (1.0 - smoothstep(k_edge_start, 1.0, r));
    float angle = atan(uv.y, uv.x) / TAU;
    float t = u_time;
    float core = exp(-r * r / k_core_size);
    // A separate, counter-rotating energy layer: its motion does not depend
    // on the purple arms' spin, inflow, or turbulence controls.
    float ca = angle + k_core_spin * t + 0.35 * (1.0 - sqrt(max(r, 0.0)));
    float cr = log(max(r, 0.008)) * 0.38 - k_core_flow * t;
    float energy = noise(vec2(ca * 5.0, cr) + u_seed * 1.3);
    float fine = noise(vec2(ca * 9.0, cr * 1.7) + u_seed.yx * 2.1);
    float mottle = mix(1.0, 0.35 + 0.85 * energy + 0.35 * fine, k_mottle);
    float halo_core = exp(-r * r / max(k_core_size * 2.5, 0.001));
    color += k_core_color * halo_core * 0.18 * k_core_gain;
    color += mix(k_core_color, vec3(1.0), core * core) * core * mottle * k_core_gain;

        frag_color = vec4(color * u_intensity, 1.0);
        return;
    }
    float t = u_time;

    vec2 warp = vec2(noise(uv * k_turb_scale + u_seed + vec2(0.021, 0.013) * t * k_turb_speed),
                     noise(uv * k_turb_scale + u_seed.yx + vec2(-0.017, 0.023) * t * k_turb_speed)) - 0.5;

    float rad = max(r * (1.0 + warp.y * k_turb_radius), 0.002);
    float angle = atan(uv.y, uv.x) / TAU;
    float a = angle + k_twist * (1.0 - pow(rad, k_twist_curve)) + k_spin * t + warp.x * k_turb_angle;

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
    GLint cloud_time = -1;
    GLint intensity = -1;
    GLint seed = -1;
    GLint layer = -1;
    GLint picture_angle = -1;
};

VortexProgram g_vortex;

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
    g_vortex.cloud_time = (*glGetUniformLocation_p)(p, "u_cloud_time");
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

/// The cone, as triangles: rim at the mouth, apex `cone_depth` radii along forward
void PushCone(std::vector<float> &out, const GFXJumpVortex &v) {
    const float radius = v.cone_radius;
    const Vector apex = v.center + v.forward * (v.cone_depth * radius);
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
            add(1, v.intensity, v, [&] { PushQuad(vertices, v, v.cone_radius, v.cone_depth * v.cone_radius); });
        }
        if (v.cloud_radius > 0.0f) {
            add(2, v.cloud_level, v, [&] { PushQuad(vertices, v, v.cloud_radius, 0.0f); });
        }
        if (v.picture_radius > 0.0f && v.picture_texture != 0) {
            // The picture's square fits inside this one, sqrt 2 larger, however it turns
            add(3, v.picture_level, v, [&] { PushQuad(vertices, v, v.picture_radius * 1.41421356f, 0.0f); });
        }
    }
    if (ranges.empty()) {
        return;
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

    vsgl::BindProgram(g_vortex.program);
    (*glBindVertexArray_p)(g_vortex.vao);
    GFXBindBuffer(g_vortex.vbo);
    (*glBufferDataARB_p)(GL_ARRAY_BUFFER, vertices.size() * sizeof(float), vertices.data(), GL_STREAM_DRAW);

    (*glUniformMatrix4fv_p)(g_vortex.projection, 1, GL_FALSE, vsglState().Projection().m);
    (*glUniform1f_p)(g_vortex.scale, static_cast<float>(GFX_SCALE));
    (*glUniform1i_p)(g_vortex.noise_sampler, kNoiseUnit);
    (*glUniform1i_p)(g_vortex.picture_sampler, kPictureUnit);
    GLuint bound_picture = 0;
    for (const Range &range : ranges) {
        const GFXJumpVortex &v = *range.vortex;
        if (range.layer == 3 && bound_picture != v.picture_texture) {
            (*glActiveTextureARB_p)(GL_TEXTURE0 + kPictureUnit);
            glBindTexture(GL_TEXTURE_2D, v.picture_texture);
            bound_picture = v.picture_texture;
        }
        (*glUniform1i_p)(g_vortex.layer, range.layer);
        (*glUniform1f_p)(g_vortex.time, v.time);
        (*glUniform1f_p)(g_vortex.cloud_time, v.cloud_time);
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

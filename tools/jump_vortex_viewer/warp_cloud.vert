// The energy cloud's warp: a finely subdivided quad whose vertices a radial,
// travelling wave packet pushes about, so the texture mapped onto it is
// compressed and stretched into concentric rings. The texture coordinates
// stay with their vertices; only the positions move.
// The viewer reloads this file whenever it changes on disk.
#version 330 core

layout(location = 0) in vec2 a_position;   // original position, -1..1
layout(location = 1) in vec2 a_uv;         // original texture coordinate

uniform mat4 u_mvp;
uniform vec2 u_scale;           // half-size of the quad in model units (x, y), for the picture's aspect
uniform float u_progress;       // 0..1 through the ripple animation
uniform int u_deform;           // 0: draw the flat mesh (before and after the animation)
uniform int u_mode;             // 0 radial XY, 1 perpendicular Z, 2 both
uniform float u_travel;         // how far the packet's centre moves over the animation
uniform float u_wavelength;     // distance between ripples
uniform float u_packet;         // Gaussian sigma of the packet
uniform float u_radial_amp;     // radial displacement (already limited so nothing folds)
uniform float u_z_amp;          // perpendicular displacement
uniform float u_attack_end;     // deformation grows in over 0..attack_end
uniform float u_decay_start;    // and dies away over decay_start..decay_end
uniform float u_decay_end;
uniform float u_damping;        // extra exponential damping over the animation (0: none)
uniform float u_edge_start;     // the quad's border is held still from here outward
uniform float u_edge_end;

out vec2 v_uv;

const float TWO_PI = 6.28318530718;

// Scalar displacement at an original position: wave x packet x time x falloffs
float displacement(vec2 original, float t) {
    float r = length(original);
    float distance_to_packet = r - t * u_travel;
    float wave = sin(TWO_PI * distance_to_packet / u_wavelength);
    float q = distance_to_packet / u_packet;
    float envelope = exp(-0.5 * q * q);
    float temporal = smoothstep(0.0, u_attack_end, t) * (1.0 - smoothstep(u_decay_start, u_decay_end, t))
            * exp(-u_damping * t);
    float centre = smoothstep(0.0, 0.05, r);
    float edge = 1.0 - smoothstep(u_edge_start, u_edge_end, max(abs(original.x), abs(original.y)));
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
        if (u_mode != 1) {
            position.xy += direction * d * u_radial_amp;
        }
        if (u_mode != 0) {
            position.z += d * u_z_amp;
        }
    }
    gl_Position = u_mvp * vec4(position.xy * u_scale, position.z, 1.0);
}

// The jump vortex, as engine/src/gldrv/gl_jump_vortex.cpp draws it, with each
// of its numbers made a uniform so the viewer can put it on a slider.
// The viewer reloads this file whenever it changes on disk.
#version 330 core

in vec2 v_uv;               // -1..1 across the disc

uniform sampler2D u_noise;  // tileable greyscale fBm
uniform float u_time;       // seconds since the vortex opened
uniform float u_intensity;  // 0..1
uniform vec2 u_seed;        // offset into the noise
uniform int u_layer;        // 0 cone, 1 core quad, 3 pink cloud picture (the energy cloud is warp_cloud.*)
uniform sampler2D u_pink_tex;   // pink_cloud.png
uniform float u_pink_angle;     // radians it has turned
uniform int u_style;        // 0 layered (the engine's), 1 simple swirl (ChatGPT's suggestion)

// Simple swirl
uniform float u_s_twist;        // radians of twist per unit radius
uniform float u_s_spin;         // radians per second
uniform int u_s_spin_reverse;   // 1: the other way
uniform float u_s_scale;        // noise scale
uniform float u_s_power;        // contrast
uniform float u_s_outer;        // radius where the outer fade begins
uniform float u_s_inner_lo;     // hollow centre: fully transparent inside this...
uniform float u_s_inner_hi;     // ...fully opaque outside this
uniform float u_s_gain;
uniform vec3 u_s_color;

// Spiral and motion
uniform float u_twist;          // turns of angular offset, rim to core
uniform float u_twist_curve;    // exponent on the radius: 0.5 winds hardest near the core
uniform float u_spin;           // turns per second
uniform int u_spin_reverse;     // 1: the arms turn the other way
uniform float u_inflow;         // inward drift, log-radius units per second
uniform float u_spaghetti;      // spaghettification: how much longer features get towards the rim
uniform float u_spaghetti_curve;// how the stretch grows with radius: 1 steadily, > 1 mostly near the rim
// Turbulence
uniform float u_turb_scale;
uniform float u_turb_speed;
uniform float u_turb_angle;
uniform float u_turb_radius;
// Broad ribbons
uniform int u_arm_count;
uniform float u_arm_shape;      // exponent on the arm wave: < 1 fattens the arms
uniform float u_arm_mix;        // 0 all noise .. 1 all regular arms
uniform int u_ribbon_freq;
uniform float u_ribbon_radial;
uniform float u_ribbon_lo;
uniform float u_ribbon_hi;
// Wisps
uniform int u_wisp_freq;
uniform float u_wisp_radial;
uniform float u_wisp_speed;
uniform float u_wisp_lo;
uniform float u_wisp_hi;
// Filaments
uniform int u_fil_freq;
uniform float u_fil_radial;
uniform float u_fil_power;
uniform float u_fil_gain;
// Mixing and brightness
uniform float u_w_ribbons;
uniform float u_w_wisps;
uniform float u_w_fil;
uniform float u_gain;
uniform float u_inner_boost;
uniform float u_outer_dim;
uniform float u_edge_start;
uniform float u_haze;
uniform float u_outer_wisps;
// Glow and core
uniform float u_glow;
uniform float u_glow_size;
uniform float u_core_size;
uniform float u_core_gain;
uniform float u_core_spin;
uniform int u_core_spin_reverse;    // 1: the core turns the other way
uniform float u_core_flow;
uniform float u_mottle;
// Outward-moving white particles
uniform int u_particle_count;
uniform float u_particle_speed;
uniform float u_particle_turns;
uniform int u_particle_reverse;     // 1: the particles curl the other way
uniform float u_particle_spread;    // how far out they go, fraction of the cone's radius
uniform float u_particle_size;
uniform float u_particle_gain;
// Colours
uniform vec3 u_c0;              // outer wisps
uniform vec3 u_c1;              // dark plasma
uniform vec3 u_c2;              // main ribbons
uniform vec3 u_c3;              // bright plasma
uniform vec3 u_c4;              // inner highlights
uniform vec3 u_glow_color;
uniform vec3 u_core_color;      // the core's edge; its middle is white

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
        return mix(u_c0, u_c1, x);
    }
    if (x < 2.0) {
        return mix(u_c1, u_c2, x - 1.0);
    }
    if (x < 3.0) {
        return mix(u_c2, u_c3, x - 2.0);
    }
    return mix(u_c3, u_c4, x - 3.0);
}

// ChatGPT's suggestion, as given (its uv * 2 - 1 is our v_uv already)
vec3 simple_swirl(vec2 p) {
    float r = length(p);
    float a = atan(p.y, p.x);
    a += r * u_s_twist;
    a += u_time * u_s_spin * direction(u_s_spin_reverse);
    vec2 spiral_uv = vec2(cos(a), sin(a)) * r;
    float plasma = texture(u_noise, spiral_uv * u_s_scale + 0.5 + u_seed).r;
    float outer = 1.0 - smoothstep(u_s_outer, 1.0, r);
    float inner = smoothstep(u_s_inner_lo, u_s_inner_hi, r);
    float intensity = pow(plasma, u_s_power) * outer * inner;
    return u_s_color * intensity * u_s_gain;
}

float particle_hash(float n) {
    return fract(sin(n * 127.1 + 311.7) * 43758.5453);
}

float particle_field(vec2 uv) {
    float light = 0.0;
    float pixel = max(fwidth(uv.x), fwidth(uv.y));
    for (int i = 0; i < 64; ++i) {
        if (i >= u_particle_count) break;
        float id = float(i) + u_seed.x * 71.0 + u_seed.y * 193.0;
        float phase = fract(particle_hash(id + 2.0) + u_time * u_particle_speed
                            * mix(0.75, 1.25, particle_hash(id + 3.0)));
        float radius = phase * 0.96 * u_particle_spread;
        float angle = TAU * (particle_hash(id + 4.0) + u_particle_turns * direction(u_particle_reverse) * phase);
        vec2 center = radius * vec2(cos(angle), sin(angle));
        float size = u_particle_size * mix(0.6, 1.4, particle_hash(id + 5.0));
        float distance_to_particle = length(uv - center);
        float dot_light = 1.0 - smoothstep(max(size - pixel, 0.0), size + pixel, distance_to_particle);
        float glow = exp(-distance_to_particle * distance_to_particle / max(size * size * 12.0, 0.0000001));
        float fade = smoothstep(0.02, 0.14, phase) * (1.0 - smoothstep(0.75, 1.0, phase));
        light += (dot_light + 0.3 * glow) * fade * mix(0.6, 1.0, particle_hash(id + 6.0));
    }
    return light * u_particle_gain;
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
        if (u_style == 1) discard;
    vec3 color = u_glow_color * exp(-r * r / u_glow_size) * u_glow * (1.0 - smoothstep(u_edge_start, 1.0, r));
    float angle = atan(uv.y, uv.x) / TAU;
    float t = u_time;
    float core = exp(-r * r / u_core_size);
    // A separate, counter-rotating energy layer: its motion does not depend
    // on the purple arms' spin, inflow, or turbulence controls.
    float ca = angle + u_core_spin * direction(u_core_spin_reverse) * t + 0.35 * (1.0 - sqrt(max(r, 0.0)));
    float cr = log(max(r, 0.008)) * 0.38 - u_core_flow * t;
    float energy = noise(vec2(ca * 5.0, cr) + u_seed * 1.3);
    float fine = noise(vec2(ca * 9.0, cr * 1.7) + u_seed.yx * 2.1);
    float mottle = mix(1.0, 0.35 + 0.85 * energy + 0.35 * fine, u_mottle);
    float halo_core = exp(-r * r / max(u_core_size * 2.5, 0.001));
    color += u_core_color * halo_core * 0.18 * u_core_gain;
    color += mix(u_core_color, vec3(1.0), core * core) * core * mottle * u_core_gain;
    // Out to nothing at the quad's edge, which the cone's rim no longer hides once
    // the core and the arms have sizes of their own
    color *= 1.0 - smoothstep(0.75, 1.0, r);

        frag_color = vec4(color * u_intensity, 1.0);
        return;
    }
    if (u_style == 1) {
        frag_color = vec4((simple_swirl(uv) + vec3(particle_field(uv))) * u_intensity, 1.0);
        return;
    }
    float t = u_time;

    vec2 warp = vec2(noise(uv * u_turb_scale + u_seed + vec2(0.021, 0.013) * t * u_turb_speed),
                     noise(uv * u_turb_scale + u_seed.yx + vec2(-0.017, 0.023) * t * u_turb_speed)) - 0.5;

    float rad = max(r * (1.0 + warp.y * u_turb_radius), 0.002);
    float angle = atan(uv.y, uv.x) / TAU;
    float a = angle + u_twist * (1.0 - pow(rad, u_twist_curve)) + u_spin * direction(u_spin_reverse) * t + warp.x * u_turb_angle;

    // Spaghettification: features are stretched along the spiral by 1 + k r^p, so they grow
    // longer (not wider) the further out they are. This is the integral of 1 / (r (1 + k r^p)):
    // with k = 0 it is plain log(r), where features keep their shape at every radius.
    float lr = log(rad) - log(1.0 + u_spaghetti * pow(rad, u_spaghetti_curve)) / u_spaghetti_curve;
    float inflow = u_inflow * t;

    // Slowly varying, periodic perturbations break the evenly spaced pinwheel.
    float irregular = 0.045 * sin(TAU * (3.0 * a + lr * 0.24 - inflow * 0.3))
                    + 0.025 * sin(TAU * (5.0 * a - lr * 0.16 + inflow * 0.2));
    float arms = pow(0.5 + 0.5 * cos(TAU * float(u_arm_count) * (a + irregular)), u_arm_shape);
    float base = noise(vec2(a * float(u_ribbon_freq), lr * u_ribbon_radial - inflow) + u_seed);
    float ribbons = smoothstep(u_ribbon_lo, u_ribbon_hi, mix(base, arms, u_arm_mix));

    float wisps = smoothstep(u_wisp_lo, u_wisp_hi,
            noise(vec2(a * float(u_wisp_freq), lr * u_wisp_radial - inflow * u_wisp_speed) + u_seed * 1.7));

    float filaments = pow(noise(vec2(a * float(u_fil_freq), lr * u_fil_radial - inflow * 0.5) + u_seed * 2.3),
            u_fil_power) * u_fil_gain;

    float edge = 1.0 - smoothstep(u_edge_start, 1.0, r);
    float density = (ribbons * u_w_ribbons + wisps * u_w_wisps + filaments * u_w_fil)
            * edge * mix(u_inner_boost, u_outer_dim, r);
    // Compress highlights before adding the core so purple detail remains visible.
    float plasma = 1.0 - exp(-density * u_gain);
    vec3 color = ramp(plasma) * plasma;

    // A diffuse, broken cloud and thin trailing streaks extend beyond the
    // brighter ribbons. Both are periodic across the polar seam.
    float cloud = noise(vec2(a * 3.0, lr * 0.28 - inflow * 0.55) + u_seed * 1.4);
    float halo = exp(-r * r / 0.48) * smoothstep(0.2, 0.8, cloud);
    color += u_c1 * halo * u_haze * edge;
    float streak = pow(noise(vec2(a * 11.0, lr * 0.16 - inflow * 0.7) + u_seed * 2.7), 6.0);
    float outer = smoothstep(0.35, 0.65, r) * (1.0 - smoothstep(0.78, 1.0, r));
    color += u_c3 * streak * outer * u_outer_wisps;



    color += vec3(particle_field(uv));
    frag_color = vec4(color * u_intensity, 1.0);
}

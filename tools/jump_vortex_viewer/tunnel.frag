// The cockpit's view of a jump, once the vortex has swallowed the ship: a full-screen
// pass drawn over the scene (premultiplied alpha: ONE, ONE_MINUS_SRC_ALPHA).
//
//  - a white-out;
//  - a tunnel of rolling purple, pink and white cloud rushing outward past the camera,
//    round a white-hot opening ahead;
//  - thin white speed lines streaking outward from the centre;
//  - the exit: the opening turns to the destination's starry sky and widens past
//    the edges of the screen, the walls thin away, the streaks run on and fade.
//    (It used to open onto a red nebula: see RED_NEBULA.md.)
//
// The viewer reloads this file whenever it changes on disk.
#version 330 core

in vec2 v_pos;                  // -1..1 across the screen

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
uniform float u_tn_speed;       // how fast the walls rush past
uniform float u_tn_depth;       // depth scale: larger stretches the bands out
uniform float u_tn_spin;        // turns per second
uniform int u_tn_around;        // cloud lumps around the tunnel
uniform float u_tn_contrast;
uniform float u_tn_bands;       // strength of the concentric bands
uniform float u_tn_bright;
uniform vec3 u_tn_dark;         // deep purple
uniform vec3 u_tn_mid;          // pink-lilac
uniform vec3 u_tn_light;        // near-white
uniform vec3 u_tn_tint;         // the odd cyan glint
uniform float u_tn_tint_amount;
// The opening ahead
uniform float u_tn_hole;        // radius, fraction of the screen's half-height
uniform float u_tn_hole_rag;    // how ragged its edge is
uniform float u_tn_hole_spikes; // radial spikes on its edge
uniform float u_tn_hole_glow;   // glow of the walls nearest it
uniform float u_tn_ring;        // the faint thin ring inside it
uniform float u_tn_ring_radius;
// Speed lines
uniform int u_st_count;         // slots round the circle
uniform float u_st_density;     // fraction of slots with a line
uniform float u_st_speed;
uniform float u_st_length;      // length, as a fraction of how far out the line's head is
uniform float u_st_width;       // pixels, at the edge of the screen
uniform float u_st_inner;       // radius they start from
uniform float u_st_gain;
// Exit
uniform float u_ex_stars;
uniform vec3 u_ex_wall_tint;    // the walls dull towards this as the exit opens
uniform int u_ex_reveal;        // 1: the exit opens onto whatever is behind (the game's real sky),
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
        sky += vec3(1.0, 0.92, 0.88) * (h - 0.965) * 28.0 * exp(-d * d / 0.7) * u_ex_stars;
    }
    return sky;
}

// The rushing cloud walls
vec3 walls(float rho, float turns) {
    float t = u_t;
    float z = u_tn_depth / max(rho, 0.03);          // depth along the tunnel
    float w = z + u_tn_speed * t;                    // scrolls outward past the camera
    float a = turns + u_tn_spin * t;
    float k = float(u_tn_around);
    // Lumps are longer around the tunnel than along it, so they read as rolling rings
    float big = noise(vec2(a * k, w * 0.9) + u_seed);
    float mid = noise(vec2(a * k * 2.0, w * 2.2) + u_seed * 1.7);
    float fine = noise(vec2(a * k * 5.0, w * 5.0) + u_seed * 2.3);
    float cloud = big * 0.55 + mid * 0.3 + fine * 0.15;
    float bands = 0.5 + 0.5 * sin(TAU * (w * 1.5 + big * 0.8));
    float v = clamp((cloud - 0.5) * (1.0 + 3.0 * u_tn_contrast) + 0.5 + (bands - 0.5) * u_tn_bands, 0.0, 1.0);
    vec3 color = mix(u_tn_dark, u_tn_mid, smoothstep(0.15, 0.6, v));
    color = mix(color, u_tn_light, smoothstep(0.7, 1.0, v));
    float glint = pow(noise(vec2(a * k * 7.0, w * 6.0) + u_seed * 3.1), 14.0);
    color = mix(color, u_tn_tint, clamp(glint * u_tn_tint_amount * 8.0, 0.0, 1.0));
    return color * u_tn_bright;
}

// Thin white lines streaking outward, faster and longer the further out they are
float speed_lines(float rho, float turns01) {
    float total = 0.0;
    for (int layer = 0; layer < 2; ++layer) {
        float n = float(u_st_count) * (layer == 0 ? 1.0 : 1.7);
        float slot = floor(turns01 * n);
        for (int k = -1; k <= 1; ++k) {
            float s = mod(slot + float(k), n);
            float id = s + float(layer) * 1013.0 + u_seed.x * 71.0;
            if (hash(id) > u_st_density) {
                continue;
            }
            float centre = (s + 0.5 + (hash(id + 1.0) - 0.5) * 0.6) / n;
            float phase = fract(hash(id + 2.0) + u_t * u_st_speed * mix(0.6, 1.4, hash(id + 3.0)));
            float head = mix(u_st_inner, 2.4, phase * phase);   // accelerates outward
            float tail = head - u_st_length * head;
            if (rho > head || rho < tail) {
                continue;
            }
            float d = turns01 - centre;
            d -= floor(d + 0.5);                                 // wrap to -1/2..1/2 turn
            float across = abs(d) * TAU * rho * u_resolution.y * 0.5;   // pixels from the line
            float width = u_st_width * (0.35 + 0.65 * min(head, 1.5));
            float line = 1.0 - smoothstep(width * 0.5, width * 0.5 + 1.0, across);
            float taper = smoothstep(tail, tail + (head - tail) * 0.4, rho);
            total += line * taper * mix(0.6, 1.0, hash(id + 4.0));
        }
    }
    return total * u_st_gain;
}

void main() {
    float aspect = u_resolution.x / max(u_resolution.y, 1.0);
    vec2 p = v_pos * vec2(aspect, 1.0);
    float rho = length(p);
    float turns = atan(p.y, p.x) / TAU;
    float turns01 = fract(turns);

    // Premultiplied colour and coverage, layered back to front
    vec3 color = vec3(0.0);
    float alpha = 0.0;

    // What the exit opens onto, premultiplied: this shader's own sky, or nothing (see through)
    float own = u_ex_reveal == 1 ? 0.0 : 1.0;
    vec3 sky = destination(p, rho) * own;
    color = sky * u_dest;
    alpha = own * u_dest;

    if (u_tunnel > 0.0) {
        // The opening: a ragged, spiky white disc that widens past the screen as the exit opens
        float rag = noise(vec2(turns * 7.0, u_t * 0.4) + u_seed) - 0.5;
        float spikes = pow(noise(vec2(turns * 41.0, u_t * 0.9) + u_seed * 1.9), 3.0);
        float open = u_exit * u_exit;
        // The spikes settle as the exit opens
        float hole = u_tn_hole * (1.0 + u_tn_hole_rag * rag + u_tn_hole_spikes * spikes * (1.0 - u_exit))
                * mix(1.0, 7.0, open);
        float inside = 1.0 - smoothstep(hole * 0.93, hole * 1.04, rho);

        vec3 opening = vec3(1.0) * (1.0 - u_tn_ring * 0.18
                * exp(-pow((rho - u_tn_ring_radius) / 0.005, 2.0)));
        float opened = smoothstep(0.0, 0.35, u_exit);
        opening = mix(opening, sky, opened);
        float opening_cover = mix(1.0, own, opened);

        vec3 wall = walls(rho, turns);
        wall += u_tn_light * u_tn_hole_glow * exp(-max(rho - hole, 0.0) / 0.12);
        // The walls dull towards the destination's colours as the exit opens
        wall = mix(wall, wall * u_ex_wall_tint * 1.6, smoothstep(0.1, 0.6, u_exit));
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

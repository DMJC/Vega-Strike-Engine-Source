/*
 * Jump vortex viewer
 *
 * Draws the jump drive's vortex (engine/src/gldrv/gl_jump_vortex.cpp) on a
 * loop, with every number in its shader on a slider, so the look can be
 * tuned before it is baked into the engine.
 *
 *  - vortex.frag, beside this file, is the shader; it is reloaded whenever
 *    it changes on disk.
 *  - Settings are saved to vortex_params.txt beside it (Save button, and on
 *    exit) and loaded from there at start.
 *  - F12 saves a screenshot of the vortex without the panel; Space pauses.
 *
 * This file is part of Vega Strike, under the GNU GPL version 3 or later.
 */

#define GL_GLEXT_PROTOTYPES 1
#include <GL/gl.h>
#include <GL/glext.h>
#include <SDL3/SDL.h>
#include <SDL3_image/SDL_image.h>

#include "imgui.h"
#include "imgui_impl_opengl3.h"
#include "imgui_impl_sdl3.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <random>
#include <sstream>
#include <string>
#include <vector>

namespace {

const std::string kShaderPath = std::string(VORTEX_SHADER_DIR) + "/vortex.frag";
const std::string kParamsPath = std::string(VORTEX_SHADER_DIR) + "/vortex_params.txt";

// ---------------------------------------------------------------- parameters

enum class Kind { Float, Int, Color };

struct Param {
    const char *group;
    const char *name;       ///uniform name without u_, and the key in the file
    const char *label;
    Kind kind;
    float value[3];
    float engine[3];        ///what the engine draws today
    float lo;
    float hi;
    const char *help;
};

constexpr Kind F = Kind::Float;
constexpr Kind I = Kind::Int;
constexpr Kind C = Kind::Color;

/// Colour from #RRGGBB
#define HEX(h) {((h) >> 16 & 255) / 255.0f, ((h) >> 8 & 255) / 255.0f, ((h) & 255) / 255.0f}
#define V1(x) {x, 0, 0}

std::vector<Param> MakeParams() {
    // The engine's values as they stand: "Reset all" goes back to these
    std::vector<Param> p = {
        {"Nebula background", "bg_seed", "System seed", I, {}, V1(42), 0, 10000, "Same seed produces the same sky, independently of the vortex"},
        {"Nebula background", "bg_yaw", "Look yaw", F, {}, V1(0), -180, 180, "Rotate the view through the continuous sky"},
        {"Nebula background", "bg_pitch", "Look pitch", F, {}, V1(0), -89, 89, "Look up or down through the continuous sky"},
        {"Nebula background", "bg_cloud", "Cloud brightness", F, {}, V1(0.45f), 0, 1, "Brightness of faint nebula clouds"},
        {"Nebula background", "bg_scale", "Cloud scale", F, {}, V1(2.6f), 0.5f, 8, "Spatial frequency of the nebula"},
        {"Nebula background", "bg_stars", "Star density", F, {}, V1(0.6f), 0, 1, "Density of faint stars and clusters"},
        {"Nebula background", "bg_red_stars", "Red stars", F, {}, V1(0.15f), 0, 1, "Share of the stars that are red"},
        {"Nebula background", "bg_blue_stars", "Blue stars", F, {}, V1(0.2f), 0, 1, "Share of the stars that are blue (the rest are white)"},
        {"Nebula background", "bg_red_color", "Red star colour", C, {}, {1.0f, 0.22f, 0.12f}, 0, 1, ""},
        {"Nebula background", "bg_blue_color", "Blue star colour", C, {}, {0.25f, 0.45f, 1.0f}, 0, 1, ""},
        {"Nebula background", "bg_primary", "Violet clouds", C, {}, {0.28f, 0.09f, 0.43f}, 0, 1, "Colour of the violet gas"},
        {"Nebula background", "bg_secondary", "Blue clouds", C, {}, {0.06f, 0.12f, 0.32f}, 0, 1, "Colour of the blue gas"},
        {"Nebula background", "bg_red", "Red clouds", C, {}, {0.43f, 0.09f, 0.10f}, 0, 1, "Colour of the red gas, in patches over the violet and blue"},
        {"Nebula background", "bg_red_share", "Red share", F, {}, V1(0.35f), 0, 1, "In a mixed sky, how much of it the red gas takes: 0 none, 1 most"},
        {"Nebula background", "bg_palette", "Gas (-1 from seed)", I, {}, V1(-1), -1, 4, "-1: chosen from the seed, as the game does; 0 none, 1 red, 2 violet, 3 blue, 4 mixed"},

        {"Geometry", "cone_depth", "Cone depth", F, {}, V1(0.8f), 0, 2, "Depth from the open rim to the core, relative to the radius"},
        {"Style", "style", "Style (0 layered, 1 simple)", I, {}, V1(0), 0, 1, "0: the layered vortex the engine draws; 1: ChatGPT's simple swirl"},

        {"Simple swirl", "s_twist", "Twist (radians/radius)", F, {}, V1(6.0f), -20, 20, "Winds hardest at the rim"},
        {"Simple swirl", "s_spin", "Spin (radians/s)", F, {}, V1(0.8f), -5, 5, "Rotates the whole pattern"},
        {"Simple swirl", "s_spin_reverse", "Reverse spin", I, {}, V1(0), 0, 1, "1: turns the other way"},
        {"Simple swirl", "s_scale", "Noise scale", F, {}, V1(1.5f), 0.1f, 6, "Larger: finer plasma"},
        {"Simple swirl", "s_power", "Contrast", F, {}, V1(1.8f), 0.2f, 6, ""},
        {"Simple swirl", "s_outer", "Outer fade start", F, {}, V1(0.65f), 0, 0.99f, ""},
        {"Simple swirl", "s_inner_lo", "Hole: clear inside", F, {}, V1(0.05f), 0, 1, ""},
        {"Simple swirl", "s_inner_hi", "Hole: solid outside", F, {}, V1(0.25f), 0, 1, ""},
        {"Simple swirl", "s_gain", "Gain", F, {}, V1(1.0f), 0, 5, ""},
        {"Simple swirl", "s_color", "Colour", C, {}, {0.32f, 0.025f, 1.0f}, 0, 1, ""},

        {"Spiral", "twist", "Twist (turns)", F, {}, V1(0.55f), 0, 2, "Angular offset from rim to core: how tightly the arms wind"},
        {"Spiral", "twist_curve", "Twist curve", F, {}, V1(0.5f), 0.1f, 3, "< 1 winds hardest near the core; 1 winds evenly"},
        {"Spiral", "spin", "Spin (turns/s)", F, {}, V1(0.12f), -1, 1, "How fast the whole vortex turns"},
        {"Spiral", "arms_size", "Arms size", F, {}, V1(1.0f), 0.1f, 3, "Size of the arms' cone (and the particles on it), as a fraction of the vortex's size"},
        {"Spiral", "spin_reverse", "Reverse spin", I, {}, V1(0), 0, 1, "1: the arms turn the other way (their winding stays as it is)"},
        {"Spiral", "inflow", "Inflow speed", F, {}, V1(0.12f), -1, 1, "How fast the pattern pours into the centre"},
        {"Spiral", "spaghetti", "Spaghettification", F, {}, V1(0.0f), 0, 20, "How much longer wisps and filaments get towards the rim (0: off)"},
        {"Spiral", "spaghetti_curve", "Spaghetti curve", F, {}, V1(1.0f), 0.25f, 4, "1: stretch grows steadily outward; > 1: mostly near the rim; < 1: from close in"},

        {"Turbulence", "turb_scale", "Scale", F, {}, V1(0.35f), 0.05f, 2, "Size of the distorting noise (smaller: broader swirls)"},
        {"Turbulence", "turb_speed", "Speed", F, {}, V1(1.0f), 0, 10, "How fast the distortion churns"},
        {"Turbulence", "turb_angle", "Angular push", F, {}, V1(0.09f), 0, 0.5f, "How far the noise bends the arms sideways"},
        {"Turbulence", "turb_radius", "Radial push", F, {}, V1(0.25f), 0, 1, "How far the noise pushes the arms in and out"},

        {"Ribbons", "arm_count", "Arm count", I, {}, V1(3), 1, 8, "Number of main purple arms"},
        {"Ribbons", "arm_shape", "Arm fatness", F, {}, V1(0.5f), 0.1f, 3, "< 1 fattens the arms, > 1 thins them"},
        {"Ribbons", "arm_mix", "Regularity", F, {}, V1(0.45f), 0, 1, "0: arms are all noise; 1: clean regular arms"},
        {"Ribbons", "ribbon_freq", "Noise breakup", I, {}, V1(2), 1, 8, "How many noisy lumps around the circle"},
        {"Ribbons", "ribbon_radial", "Radial stretch", F, {}, V1(0.35f), 0.05f, 2, "Smaller stretches lumps along the spiral"},
        {"Ribbons", "ribbon_lo", "Threshold low", F, {}, V1(0.15f), 0, 1, "Lower: more of the swirl is ribbon (wider)"},
        {"Ribbons", "ribbon_hi", "Threshold high", F, {}, V1(0.75f), 0, 1, "Lower: ribbons reach full brightness sooner"},

        {"Wisps", "wisp_freq", "Count", I, {}, V1(4), 1, 16, "Number of wispy arms around the circle"},
        {"Wisps", "wisp_radial", "Radial stretch", F, {}, V1(0.6f), 0.05f, 3, "Smaller stretches them along the spiral"},
        {"Wisps", "wisp_speed", "Inflow speed", F, {}, V1(1.6f), 0, 5, "Relative to the main inflow"},
        {"Wisps", "wisp_lo", "Threshold low", F, {}, V1(0.35f), 0, 1, "Lower: wider wisps"},
        {"Wisps", "wisp_hi", "Threshold high", F, {}, V1(0.85f), 0, 1, ""},

        {"Filaments", "fil_freq", "Count", I, {}, V1(9), 1, 32, "Fine bright streaks around the circle"},
        {"Filaments", "fil_radial", "Radial stretch", F, {}, V1(0.25f), 0.05f, 2, "Smaller makes them longer"},
        {"Filaments", "fil_power", "Sharpness", F, {}, V1(5.0f), 1, 12, "Higher: thinner, rarer streaks"},
        {"Filaments", "fil_gain", "Gain", F, {}, V1(2.5f), 0, 8, ""},

        {"Brightness", "w_ribbons", "Ribbons weight", F, {}, V1(0.6f), 0, 2, ""},
        {"Brightness", "w_wisps", "Wisps weight", F, {}, V1(0.35f), 0, 2, ""},
        {"Brightness", "w_fil", "Filaments weight", F, {}, V1(0.3f), 0, 2, ""},
        {"Brightness", "gain", "Overall gain", F, {}, V1(1.3f), 0, 5, "Higher pushes more of the swirl towards white"},
        {"Brightness", "inner_boost", "Inner boost", F, {}, V1(1.25f), 0, 3, "Density multiplier at the centre"},
        {"Brightness", "outer_dim", "Outer dim", F, {}, V1(0.7f), 0, 3, "Density multiplier at the rim"},
        {"Brightness", "edge_start", "Edge fade start", F, {}, V1(0.45f), 0, 0.99f, "Radius where the fade to transparent begins"},

        {"Brightness", "haze", "Diffuse haze", F, {}, V1(0.5f), 0, 2, "Soft violet cloud beneath the ribbons"},
        {"Brightness", "outer_wisps", "Outer wisps", F, {}, V1(0.65f), 0, 3, "Fine faint streaks beyond the main spiral"},

        {"Core", "glow", "Glow strength", F, {}, V1(0.25f), 0, 2, "Soft purple haze under the arms"},
        {"Core", "glow_size", "Glow size", F, {}, V1(0.15f), 0.01f, 1, ""},
        {"Core", "core_size", "Core size", F, {}, V1(0.05f), 0.002f, 0.5f, "White core radius"},
        {"Core", "core_gain", "Core brightness", F, {}, V1(1.1f), 0, 4, ""},
        {"Core", "core_spin", "Core spin (turns/s)", F, {}, V1(-0.18f), -1, 1, "Independent rotation of the white energy"},
        {"Core", "core_scale", "Overall size", F, {}, V1(1.0f), 0.1f, 3, "Scales the core and its glow together, on their own quad at the cone's apex"},
        {"Core", "core_spin_reverse", "Reverse core spin", I, {}, V1(0), 0, 1, "1: the core turns the other way"},
        {"Core", "core_flow", "Core flow speed", F, {}, V1(0.22f), -1, 1, "Independent inward motion of the white energy"},
        {"Core", "mottle", "Core mottling", F, {}, V1(0.5f), 0, 1, "How blotchy the core is"},

        {"Particles", "particle_count", "Count", I, {}, V1(40), 0, 64, "Number of outward-moving white particles"},
        {"Particles", "particle_speed", "Outward speed", F, {}, V1(0.32f), 0, 1, "Particle lifetime cycles per second"},
        {"Particles", "particle_turns", "Spiral turns", F, {}, V1(0.65f), -2, 2, "Turns from the centre to the edge"},
        {"Particles", "particle_spread", "Spread", F, {}, V1(1.0f), 0.05f, 1, "How far out the particles fly before they fade, as a fraction of the arms' radius"},
        {"Particles", "particle_reverse", "Reverse spiral", I, {}, V1(0), 0, 1, "1: the particles curl the other way as they fly out"},
        {"Particles", "particle_size", "Size", F, {}, V1(0.004f), 0.001f, 0.03f, "Particle radius relative to vortex radius"},
        {"Particles", "particle_gain", "Brightness", F, {}, V1(1.0f), 0, 4, "White particle intensity"},

        {"Colours", "c0", "Outer wisps", C, {}, HEX(0x18004D), 0, 1, ""},
        {"Colours", "c1", "Dark plasma", C, {}, HEX(0x3900A8), 0, 1, ""},
        {"Colours", "c2", "Main ribbons", C, {}, HEX(0x5500FF), 0, 1, ""},
        {"Colours", "c3", "Bright plasma", C, {}, HEX(0x7940FF), 0, 1, ""},
        {"Colours", "c4", "Inner highlights", C, {}, HEX(0xAA80FF), 0, 1, ""},
        {"Colours", "glow_color", "Glow", C, {}, HEX(0x5500FF), 0, 1, ""},
        {"Colours", "core_color", "Core edge", C, {}, HEX(0xE6B3FF), 0, 1, "The core fades from white to this"},

        {"Energy cloud", "cloud_lead", "Cone appears after (s)", F, {}, V1(0.3f), 0, 3, "The cone and the rest of the vortex start this long after the cloud"},
        {"Energy cloud", "cloud_size", "Size", F, {}, V1(0.75f), 0.1f, 2, "Half-width of the cloud's quad, as a fraction of the vortex's full size"},
        {"Energy cloud", "ec_subdiv", "Mesh subdivisions", I, {}, V1(128), 16, 256, "Grid cells along each side: 16, 32, 64, 128 or 256"},
        {"Energy cloud", "ec_mode", "Displacement", I, {}, V1(0), 0, 2, "Radial XY, perpendicular Z, or both"},
        {"Energy cloud", "ec_duration", "Ripple duration (s)", F, {}, V1(2.0f), 0.1f, 8, "Length of the whole ripple animation"},
        {"Energy cloud", "ec_fade_in", "Fade in (s)", F, {}, V1(2.0f), 0.01f, 8, "From fully transparent to the maximum opacity"},
        {"Energy cloud", "ec_max_opacity", "Maximum opacity", F, {}, V1(1.0f), 0, 3, ""},
        {"Energy cloud", "ec_travel", "Wave travel", F, {}, V1(1.4f), 0, 4, "How far the packet's centre moves over the animation (quad half-widths)"},
        {"Energy cloud", "ec_wavelength", "Wavelength", F, {}, V1(0.14f), 0.02f, 1, "Distance between ripples"},
        {"Energy cloud", "ec_packet", "Packet width", F, {}, V1(0.16f), 0.02f, 1, "Gaussian sigma: wider gives more ripples at once"},
        {"Energy cloud", "ec_radial_amp", "Radial amplitude", F, {}, V1(0.018f), 0, 0.1f, "In-plane push; the fold guard limits it so no triangle inverts"},
        {"Energy cloud", "ec_z_amp", "Z amplitude", F, {}, V1(0.0f), 0, 0.5f, "Push out of the plane (visible when tilted)"},
        {"Energy cloud", "ec_attack_end", "Deformation attack end", F, {}, V1(0.15f), 0.001f, 1, "Fraction of the animation over which the ripples grow in"},
        {"Energy cloud", "ec_decay_start", "Decay start", F, {}, V1(0.55f), 0, 1, "Fraction at which the ripples start to die away"},
        {"Energy cloud", "ec_decay_end", "Decay end", F, {}, V1(1.0f), 0, 1, "Fraction at which they are gone (at most 1, so it ends flat)"},
        {"Energy cloud", "ec_damping", "Extra damping", F, {}, V1(0.0f), 0, 10, "Exponential damping over the animation, on top of the decay"},
        {"Energy cloud", "ec_edge_start", "Edge hold start", F, {}, V1(0.80f), 0, 1, "The quad's border is held still from here outward"},
        {"Energy cloud", "ec_edge_end", "Edge hold end", F, {}, V1(1.0f), 0, 1, ""},

        {"Pink cloud", "pink_gain", "Brightness", F, {}, V1(1.0f), 0, 4, "0: off. pink_cloud.png on a spinning quad"},
        {"Pink cloud", "pink_delay", "Appears after (s)", F, {}, V1(0.3f), 0, 3, "Seconds after the start"},
        {"Pink cloud", "pink_fade_in", "Fade in (s)", F, {}, V1(0.15f), 0.01f, 2, ""},
        {"Pink cloud", "pink_spin", "Spin (turns/s)", F, {}, V1(0.3f), -3, 3, ""},
        {"Pink cloud", "pink_scale", "Overall size", F, {}, V1(1.0f), 0.1f, 3, "Scales its size all through: on appearing, at its biggest and at the end"},
        {"Pink cloud", "pink_spin_reverse", "Reverse spin", I, {}, V1(0), 0, 1, "1: it starts turning the other way (and still swaps on contracting, if set)"},
        {"Pink cloud", "pink_reverse", "Reverse spin on contracting", I, {}, V1(1), 0, 1, "1: it turns the other way once it starts to contract"},
        {"Pink cloud", "pink_turnaround", "Turnaround time (s)", F, {}, V1(0.2f), 0.0f, 2, "How long the spin takes to swing round (0: at once)"},
        {"Pink cloud", "pink_start", "Size on appearing", F, {}, V1(0.3f), 0, 3, "Radius, as a fraction of the vortex's full size"},
        {"Pink cloud", "pink_peak", "Size at its biggest", F, {}, V1(1.2f), 0, 3, ""},
        {"Pink cloud", "pink_expand", "Expand time (s)", F, {}, V1(0.8f), 0.01f, 5, "From appearing to its biggest"},
        {"Pink cloud", "pink_contract", "Contract time (s)", F, {}, V1(0.8f), 0.01f, 5, "From its biggest to its final size"},
        {"Pink cloud", "pink_end", "Final size", F, {}, V1(0.0f), 0, 3, "0: it shrinks away to nothing"},

        {"Cockpit timing", "tj_open", "Vortex opens at (s)", F, {}, V1(0.75f), 0, 5, "Cockpit jump: when the vortex appears ahead"},
        {"Cockpit timing", "tj_offset", "Opens off-centre by", F, {}, V1(0.25f), -1, 1, "Sideways, as a fraction of the screen's half-height; it drifts to the centre as it rushes in"},
        {"Cockpit timing", "tj_rush_start", "Rushes in at (s)", F, {}, V1(1.0f), 0, 6, "When the vortex starts rushing at the camera"},
        {"Cockpit timing", "tj_rush_time", "Rush time (s)", F, {}, V1(0.55f), 0.05f, 3, ""},
        {"Cockpit timing", "tj_rush_scale", "Rush growth", F, {}, V1(14.0f), 1, 60, "How many times bigger it gets as it rushes in"},
        {"Cockpit timing", "tj_white_start", "White-out at (s)", F, {}, V1(1.25f), 0, 6, ""},
        {"Cockpit timing", "tj_white_in", "White-out fade in (s)", F, {}, V1(0.25f), 0.01f, 2, ""},
        {"Cockpit timing", "tj_white_hold", "White-out hold (s)", F, {}, V1(0.55f), 0, 3, ""},
        {"Cockpit timing", "tj_white_out", "White-out fade out (s)", F, {}, V1(0.5f), 0.01f, 3, "The tunnel shows through as it fades"},
        {"Cockpit timing", "tj_exit_start", "Exit at (s)", F, {}, V1(3.9f), 0, 12, ""},
        {"Cockpit timing", "tj_exit_time", "Exit time (s)", F, {}, V1(0.75f), 0.05f, 4, "The opening widens past the screen"},
        {"Cockpit timing", "tj_streak_fade", "Speed lines fade (s)", F, {}, V1(0.7f), 0.05f, 4, "After the exit"},
        {"Cockpit timing", "tj_end_hold", "Hold at the end (s)", F, {}, V1(1.2f), 0, 5, "Before it loops"},

        {"Tunnel walls", "tn_speed", "Rush speed", F, {}, V1(2.5f), 0, 10, "How fast the walls rush past"},
        {"Tunnel walls", "tn_depth", "Depth scale", F, {}, V1(1.0f), 0.1f, 5, "Larger stretches the cloud bands out"},
        {"Tunnel walls", "tn_spin", "Spin (turns/s)", F, {}, V1(0.03f), -0.5f, 0.5f, ""},
        {"Tunnel walls", "tn_around", "Lumps around", I, {}, V1(3), 1, 24, ""},
        {"Tunnel walls", "tn_contrast", "Contrast", F, {}, V1(1.0f), 0, 3, ""},
        {"Tunnel walls", "tn_bands", "Ring bands", F, {}, V1(0.25f), 0, 1, "Strength of the concentric bands"},
        {"Tunnel walls", "tn_bright", "Brightness", F, {}, V1(1.0f), 0, 3, ""},
        {"Tunnel walls", "tn_dark", "Deep colour", C, {}, HEX(0x6A2BE0), 0, 1, ""},
        {"Tunnel walls", "tn_mid", "Middle colour", C, {}, HEX(0xC77DEB), 0, 1, ""},
        {"Tunnel walls", "tn_light", "Light colour", C, {}, HEX(0xF4E6FF), 0, 1, ""},
        {"Tunnel walls", "tn_tint", "Glint colour", C, {}, HEX(0x7FE0F0), 0, 1, "The odd cyan glint"},
        {"Tunnel walls", "tn_tint_amount", "Glints", F, {}, V1(0.12f), 0, 1, ""},
        {"Tunnel walls", "tn_hole", "Opening radius", F, {}, V1(0.33f), 0.02f, 1.5f, "The white-hot opening ahead, fraction of the screen's half-height"},
        {"Tunnel walls", "tn_hole_rag", "Opening raggedness", F, {}, V1(0.35f), 0, 1.5f, ""},
        {"Tunnel walls", "tn_hole_spikes", "Opening spikes", F, {}, V1(0.35f), 0, 2, "Radial spikes on its edge"},
        {"Tunnel walls", "tn_hole_glow", "Glow round it", F, {}, V1(0.6f), 0, 3, ""},
        {"Tunnel walls", "tn_ring", "Thin ring", F, {}, V1(0.5f), 0, 3, "The faint circle inside the opening"},
        {"Tunnel walls", "tn_ring_radius", "Thin ring radius", F, {}, V1(0.14f), 0.01f, 1, ""},

        {"Speed lines", "st_count", "Slots", I, {}, V1(150), 10, 600, "Places round the circle a line can be"},
        {"Speed lines", "st_density", "Density", F, {}, V1(0.25f), 0, 1, "Fraction of slots with a line"},
        {"Speed lines", "st_speed", "Speed", F, {}, V1(0.9f), 0, 5, ""},
        {"Speed lines", "st_length", "Length", F, {}, V1(0.45f), 0.02f, 1, "As a fraction of how far out the line is"},
        {"Speed lines", "st_width", "Width (pixels)", F, {}, V1(4.0f), 0.3f, 10, ""},
        {"Speed lines", "st_inner", "Start radius", F, {}, V1(0.12f), 0, 1, ""},
        {"Speed lines", "st_gain", "Brightness", F, {}, V1(1.2f), 0, 4, ""},

        {"Tunnel exit", "ex_stars", "Stars", F, {}, V1(1.0f), 0, 3, ""},
        {"Tunnel exit", "ex_reveal", "See the scene behind (as in the game)", I, {}, V1(0), 0, 1, "1: the exit opens onto the viewer's background, as the game opens onto the real sky; 0: onto the shader's own starry black"},
        {"Tunnel exit", "ex_wall_tint", "Walls dull to", C, {}, HEX(0x8A6A60), 0, 1, "Colour the walls take on as the exit opens"},

        {"Lifecycle", "fade_in", "Fade in (s)", F, {}, V1(0.35f), 0.01f, 3, "jump_vortex.cpp kFadeIn"},
        {"Lifecycle", "fade_out", "Fade out (s)", F, {}, V1(2.0f), 0.1f, 6, "jump_vortex.cpp kFadeOut"},
        {"Lifecycle", "collapse_reverse", "Reverse when collapsing", I, {}, V1(0), 0, 1, "1: once it starts to collapse, the vortex's animation runs backwards: it unwinds, its arms drift outwards and its particles fall back in"},
        {"Lifecycle", "collapse_turnaround", "Reversal time (s)", F, {}, V1(0.5f), 0, 3, "How long it takes to slow, stop and speed up the other way"},
    };
    for (Param &q : p) {
        std::copy(q.engine, q.engine + 3, q.value);
    }
    return p;
}

Param *Find(std::vector<Param> &params, const char *name) {
    for (Param &p : params) {
        if (std::string(p.name) == name) {
            return &p;
        }
    }
    return nullptr;
}

float Get(std::vector<Param> &params, const char *name) {
    return Find(params, name)->value[0];
}

void Save(const std::vector<Param> &params) {
    std::ofstream out(kParamsPath);
    for (const Param &p : params) {
        out << p.name;
        const int n = p.kind == Kind::Color ? 3 : 1;
        for (int i = 0; i < n; ++i) {
            out << ' ' << p.value[i];
        }
        out << '\n';
    }
}

void Load(std::vector<Param> &params) {
    std::ifstream in(kParamsPath);
    std::string line;
    while (std::getline(in, line)) {
        std::istringstream s(line);
        std::string name;
        s >> name;
        if (Param *p = Find(params, name.c_str())) {
            for (float &v : p->value) {
                if (!(s >> v)) {
                    break;
                }
            }
        }
    }
}

std::string Hex(const float *c) {
    char buf[8];
    std::snprintf(buf, sizeof buf, "#%02X%02X%02X", static_cast<int>(std::lround(c[0] * 255)),
            static_cast<int>(std::lround(c[1] * 255)), static_cast<int>(std::lround(c[2] * 255)));
    return buf;
}

// ---------------------------------------------------------------- noise (as the engine makes it)

constexpr int kNoiseSize = 256;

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

GLuint MakeNoiseTexture() {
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
    for (size_t i = 0; i < values.size(); ++i) {
        texels[i] = static_cast<unsigned char>(std::lround((values[i] - lo) / (hi - lo) * 255.0f));
    }
    GLuint tex = 0;
    glGenTextures(1, &tex);
    glBindTexture(GL_TEXTURE_2D, tex);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_REPEAT);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_REPEAT);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAX_LEVEL, 0);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_R8, kNoiseSize, kNoiseSize, 0, GL_RED, GL_UNSIGNED_BYTE, texels.data());
    glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
    return tex;
}

// ---------------------------------------------------------------- pictures

/// Loads a picture into a texture (RGBA, mipmapped, clamped); 0 if it cannot be read
GLuint LoadTexture(const std::string &path, std::string &log) {
    SDL_Surface *loaded = IMG_Load(path.c_str());
    if (!loaded) {
        log = "Could not load " + path + ": " + SDL_GetError();
        return 0;
    }
    SDL_Surface *rgba = SDL_ConvertSurface(loaded, SDL_PIXELFORMAT_ABGR8888);
    SDL_DestroySurface(loaded);
    if (!rgba) {
        log = "Could not convert " + path + ": " + SDL_GetError();
        return 0;
    }
    GLuint tex = 0;
    glGenTextures(1, &tex);
    glBindTexture(GL_TEXTURE_2D, tex);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    glPixelStorei(GL_UNPACK_ROW_LENGTH, rgba->pitch / 4);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, rgba->w, rgba->h, 0, GL_RGBA, GL_UNSIGNED_BYTE, rgba->pixels);
    glPixelStorei(GL_UNPACK_ROW_LENGTH, 0);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
    glGenerateMipmap(GL_TEXTURE_2D);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    log = "Loaded " + path + " (" + std::to_string(rgba->w) + "x" + std::to_string(rgba->h) + ")";
    SDL_DestroySurface(rgba);
    return tex;
}

// ---------------------------------------------------------------- the energy cloud's warp mesh

/// A flat grid of n x n cells over -1..1, with texture coordinates covering the picture
struct WarpMesh {
    GLuint vao = 0;
    GLuint vbo = 0;
    GLuint ibo = 0;
    int cells = 0;
    GLsizei index_count = 0;
    GLenum index_type = GL_UNSIGNED_SHORT;
};

void BuildWarpMesh(WarpMesh &mesh, int cells) {
    if (!mesh.vao) {
        glGenVertexArrays(1, &mesh.vao);
        glGenBuffers(1, &mesh.vbo);
        glGenBuffers(1, &mesh.ibo);
    }
    const int side = cells + 1;
    std::vector<float> vertices;
    vertices.reserve(static_cast<size_t>(side) * side * 4);
    for (int j = 0; j < side; ++j) {
        for (int i = 0; i < side; ++i) {
            const float x = -1.0f + 2.0f * static_cast<float>(i) / cells;
            const float y = -1.0f + 2.0f * static_cast<float>(j) / cells;
            // Pictures load top row first, so the top of the quad (y = 1) takes v = 0
            vertices.insert(vertices.end(), {x, y, 0.5f * x + 0.5f, 0.5f - 0.5f * y});
        }
    }
    std::vector<uint32_t> indices;
    indices.reserve(static_cast<size_t>(cells) * cells * 6);
    for (int j = 0; j < cells; ++j) {
        for (int i = 0; i < cells; ++i) {
            const uint32_t a = j * side + i;
            const uint32_t b = a + 1;
            const uint32_t c = a + side;
            const uint32_t d = c + 1;
            indices.insert(indices.end(), {a, b, d, a, d, c});
        }
    }
    glBindVertexArray(mesh.vao);
    glBindBuffer(GL_ARRAY_BUFFER, mesh.vbo);
    glBufferData(GL_ARRAY_BUFFER, vertices.size() * sizeof(float), vertices.data(), GL_STATIC_DRAW);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 4 * sizeof(float), nullptr);
    glEnableVertexAttribArray(1);
    glVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, 4 * sizeof(float), reinterpret_cast<const void *>(2 * sizeof(float)));
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, mesh.ibo);
    // 16-bit indices while they fit (up to 128 cells: 16,641 vertices); 32-bit beyond
    if (static_cast<size_t>(side) * side <= 65536) {
        std::vector<uint16_t> small(indices.begin(), indices.end());
        glBufferData(GL_ELEMENT_ARRAY_BUFFER, small.size() * sizeof(uint16_t), small.data(), GL_STATIC_DRAW);
        mesh.index_type = GL_UNSIGNED_SHORT;
    } else {
        glBufferData(GL_ELEMENT_ARRAY_BUFFER, indices.size() * sizeof(uint32_t), indices.data(), GL_STATIC_DRAW);
        mesh.index_type = GL_UNSIGNED_INT;
    }
    mesh.cells = cells;
    mesh.index_count = static_cast<GLsizei>(indices.size());
}

/// The nearest supported subdivision count
int SnapSubdivisions(float value) {
    int best = 16;
    for (int n : {16, 32, 64, 128, 256}) {
        if (std::fabs(value - n) < std::fabs(value - best)) {
            best = n;
        }
    }
    return best;
}

/// warp_cloud.vert's settings
struct Warp {
    float travel, wavelength, packet, attack_end, decay_start, decay_end, damping, edge_start, edge_end;
};

double SmoothStep(double e0, double e1, double x) {
    if (e1 <= e0) {
        return x < e0 ? 0.0 : 1.0;
    }
    const double c = std::clamp((x - e0) / (e1 - e0), 0.0, 1.0);
    return c * c * (3.0 - 2.0 * c);
}

/// The same scalar displacement warp_cloud.vert computes, for the fold guard
double WarpDisplacement(const Warp &w, double x, double y, double t) {
    const double r = std::hypot(x, y);
    const double d = r - t * w.travel;
    const double wave = std::sin(6.28318530718 * d / w.wavelength);
    const double q = d / w.packet;
    const double temporal = SmoothStep(0.0, w.attack_end, t) * (1.0 - SmoothStep(w.decay_start, w.decay_end, t))
            * std::exp(-w.damping * t);
    const double edge = 1.0 - SmoothStep(w.edge_start, w.edge_end, std::max(std::fabs(x), std::fabs(y)));
    return wave * std::exp(-0.5 * q * q) * temporal * SmoothStep(0.0, 0.05, r) * edge;
}

/**
 * The largest radial amplitude, up to `wanted`, at which no part of the mesh folds
 * over at progress t: along rays from the centre, each point's new radius
 * r + A D(r) must keep increasing with r (keeping at least a tenth of its spacing)
 * and stay outside the centre.
 */
double FoldSafeAmplitude(const Warp &w, double t, double wanted) {
    constexpr double kMinStretch = 0.1;
    double limit = wanted;
    for (double angle : {0.0, 0.19634954, 0.39269908, 0.58904862, 0.78539816}) {
        const double cx = std::cos(angle);
        const double cy = std::sin(angle);
        const double reach = 1.0 / std::max(cx, cy);     // to the quad's edge
        constexpr int steps = 2048;
        const double h = reach / steps;
        double previous = WarpDisplacement(w, 0, 0, t);
        for (int k = 1; k <= steps; ++k) {
            const double r = k * h;
            const double now = WarpDisplacement(w, r * cx, r * cy, t);
            const double slope = (now - previous) / h;
            if (slope < 0) {
                limit = std::min(limit, (1.0 - kMinStretch) / -slope);
            }
            if (now < 0) {
                limit = std::min(limit, (1.0 - kMinStretch) * r / -now);
            }
            previous = now;
        }
    }
    return std::max(limit, 0.0);
}

/// Which gas a system's sky has, from its seed: 0 none (stars only), 1 red, 2 violet,
/// 3 blue, 4 all three. The same as engine/src/gldrv/gl_procedural_nebula.cpp's.
int NebulaPalette(float seed) {
    uint32_t h = static_cast<uint32_t>(seed) * 2654435761u;
    h ^= h >> 15;
    h *= 0x2c1b3c6du;
    h ^= h >> 12;
    const uint32_t roll = h % 100u;
    if (roll < 15u) return 0;   // 15% no gas
    if (roll < 35u) return 1;   // 20% red
    if (roll < 55u) return 2;   // 20% violet
    if (roll < 75u) return 3;   // 20% blue
    return 4;                   // 25% mixed
}

// ---------------------------------------------------------------- shaders

const char *const kVortexVertex = R"GLSL(#version 330 core
layout(location = 0) in vec2 a_corner;    // -1..1
uniform mat4 u_mvp;
uniform int u_layer;
uniform float u_cone_depth;
uniform float u_arms_size;      // the cone's radius, fraction of the vortex's
uniform float u_core_scale;     // the core quad's half-size, likewise
out vec2 v_uv;
void main() {
    v_uv = a_corner;
    // 0: the cone; 1: the core, at its apex; 2: the energy cloud, across its mouth.
    // Each part's size changes its width only: the apex stays at the cone's depth
    float z = u_layer == 0 ? -u_cone_depth * (1.0 - length(a_corner)) : (u_layer == 1 ? -u_cone_depth : 0.0);
    float size = u_layer == 0 ? u_arms_size : (u_layer == 1 ? u_core_scale : 1.0);
    gl_Position = u_mvp * vec4(a_corner * size, z, 1.0);
}
)GLSL";

const char *const kBackgroundVertex = R"GLSL(#version 330 core
layout(location = 0) in vec2 a_corner;
out vec2 v_pos;
void main() {
    v_pos = a_corner;
    gl_Position = vec4(a_corner, 0.0, 1.0);
}
)GLSL";

const char *const kBackgroundFragment = R"GLSL(#version 330 core
in vec2 v_pos;
uniform int u_mode;
uniform vec2 u_resolution;
uniform float u_bg_seed, u_bg_yaw, u_bg_pitch, u_bg_cloud, u_bg_scale, u_bg_stars;
uniform vec3 u_bg_primary, u_bg_secondary, u_bg_red;
uniform float u_bg_red_share;
uniform float u_palette;     // see NebulaPalette
uniform float u_bg_red_stars, u_bg_blue_stars;
uniform vec3 u_bg_red_color, u_bg_blue_color;
out vec4 frag_color;
float hash(vec2 p) { return fract(sin(dot(p, vec2(127.1, 311.7))) * 43758.5453); }
float hash3(vec3 p) { return fract(sin(dot(p, vec3(127.1, 311.7, 74.7))) * 43758.5453); }
float noise3(vec3 p) {
    vec3 i = floor(p), f = fract(p); f = f*f*(3.0-2.0*f);
    return mix(mix(mix(hash3(i),hash3(i+vec3(1,0,0)),f.x),
                   mix(hash3(i+vec3(0,1,0)),hash3(i+vec3(1,1,0)),f.x),f.y),
               mix(mix(hash3(i+vec3(0,0,1)),hash3(i+vec3(1,0,1)),f.x),
                   mix(hash3(i+vec3(0,1,1)),hash3(i+vec3(1,1,1)),f.x),f.y),f.z);
}
float fbm(vec3 p) {
    float v=0.0, a=0.5;
    for (int i=0; i<5; ++i) { v+=a*noise3(p); p=p*2.03+vec3(17.1,9.2,13.7); a*=0.5; }
    return v;
}
// The gas's colour for the system's palette (see NebulaPalette): 1 red, 2 violet or 3 blue
// alone, in lighter and darker shades; 4 all three, violet and blue blending with red patches
vec3 gas_tint(vec3 p, float palette, vec3 red, vec3 violet, vec3 blue, float red_share) {
    float shade = smoothstep(0.35, 0.65, fbm(p*0.7+43.0));
    if (palette < 1.5) return mix(red*0.6, red, shade);
    if (palette < 2.5) return mix(violet*0.6, violet, shade);
    if (palette < 3.5) return mix(blue*0.6, blue, shade);
    vec3 tint = mix(blue, violet, shade);
    // Red patches from their own large-scale noise; the larger red_share, the more sky they take
    float red_from = mix(0.66, 0.36, red_share);
    return mix(tint, red, smoothstep(red_from, red_from+0.08, fbm(p*0.6+131.0)));
}
vec3 sky_direction() {
    vec2 p = v_pos * vec2(u_resolution.x / max(u_resolution.y,1.0), 1.0) * tan(0.4);
    vec3 d = normalize(vec3(p, -1.0));
    float pitch = radians(u_bg_pitch), yaw = radians(u_bg_yaw);
    d.yz = mat2(cos(pitch), sin(pitch), -sin(pitch), cos(pitch)) * d.yz;
    d.xz = mat2(cos(yaw), sin(yaw), -sin(yaw), cos(yaw)) * d.xz;
    return d;
}
// Each star is white, red or blue, picked by its own hash
vec3 stars(vec3 d, float scale, float density, float seed, vec3 white) {
    // The seed's offset stays under 256 cells: the hash takes the sine of its input, which GPUs
    // get wrong for large numbers, so big seeds (systems' run to 9999) used to show no stars
    vec3 p = d * scale + fract(seed * vec3(0.1309, 0.0717, 0.1931)) * 256.0;
    vec3 base = floor(p); vec3 result = vec3(0.0);
    for (int z=-1; z<=1; ++z) for (int y=-1; y<=1; ++y) for (int x=-1; x<=1; ++x) {
        vec3 cell = base + vec3(x,y,z);
        float h = hash3(cell);
        if (h > 1.0 - density) {
            vec3 point = cell + vec3(hash3(cell+11.3), hash3(cell+23.7), hash3(cell+39.1));
            float dist = length(p-point);
            float brightness = 0.18 + 0.82*pow(hash3(cell+53.9), 3.0);
            float kind = hash3(cell+71.3);
            vec3 tint = kind < u_bg_red_stars ? u_bg_red_color
                      : (kind < u_bg_red_stars + u_bg_blue_stars ? u_bg_blue_color : white);
            result += tint * brightness * exp(-dist*dist / 0.026);
        }
    }
    return result;
}
void main() {
    if (u_mode == 2) { frag_color=vec4(vec3(0.18),1); return; }
    if (u_mode == 0) { frag_color=vec4(0,0,0,1); return; }
    if (u_mode == 1) {
        vec3 c = vec3(0.0);
        vec2 px = (v_pos * 0.5 + 0.5) * u_resolution;
        for (int layer = 0; layer < 2; ++layer) {
            float cell = layer == 0 ? 9.0 : 23.0;
            vec2 id = floor(px / cell);
            float h = hash(id + float(layer) * 17.0);
            if (h > (layer == 0 ? 0.93 : 0.8)) {
                vec2 centre = (id + vec2(hash(id + 3.1), hash(id + 7.7))) * cell;
                float d = length(px - centre);
                float b = (h - 0.8) * 5.0 * (layer == 0 ? 0.5 : 1.0);
                c += vec3(0.85, 0.85, 1.0) * b * exp(-d * d / (layer == 0 ? 0.6 : 1.2));
            }
        }
        frag_color = vec4(c, 1.0);
        return;
    }
    vec3 d=sky_direction(); float seed=u_bg_seed;
    vec3 off=vec3(seed*0.173,seed*0.097,seed*0.137);
    vec3 p=d*u_bg_scale+off;
    vec3 warp=vec3(fbm(p+13.1),fbm(p+29.3),fbm(p+47.7))-0.5;
    float cloud=fbm(p+warp*1.8);
    float detail=fbm(p*2.7+warp*2.0+19.2);
    float dust=fbm(p*1.2+71.0);
    float structure=pow(smoothstep(0.27,0.68,cloud),1.8)*(0.35+0.8*detail);
    structure*=mix(0.25,1.0,smoothstep(0.30,0.65,dust));
    structure += 0.45 * pow(smoothstep(0.42, 0.72, detail), 2.0) * smoothstep(0.3, 0.65, cloud);
    if (u_palette < 0.5) structure = 0.0;       // no gas: stars only
    vec3 tint=gas_tint(p, u_palette, u_bg_red, u_bg_primary, u_bg_secondary, u_bg_red_share);
    vec3 color=vec3(0.001,0.001,0.003)+tint*structure*u_bg_cloud;
    float cluster=smoothstep(0.38,0.7,fbm(d*7.0+off+93.0));
    color += stars(d, 420.0, u_bg_stars*(0.08+0.16*cluster), seed, vec3(1.0))*0.55;
    color += stars(d, 145.0, u_bg_stars*0.045, seed+7.0, vec3(1.0))*0.9;
    frag_color=vec4(color,1);
}
)GLSL";

GLuint Compile(GLenum type, const std::string &source, std::string &log) {
    GLuint s = glCreateShader(type);
    const char *src = source.c_str();
    glShaderSource(s, 1, &src, nullptr);
    glCompileShader(s);
    GLint ok = 0;
    glGetShaderiv(s, GL_COMPILE_STATUS, &ok);
    if (!ok) {
        char buf[4096];
        glGetShaderInfoLog(s, sizeof buf, nullptr, buf);
        log += buf;
        glDeleteShader(s);
        return 0;
    }
    return s;
}

GLuint Link(const std::string &vertex, const std::string &fragment, std::string &log) {
    GLuint vs = Compile(GL_VERTEX_SHADER, vertex, log);
    GLuint fs = Compile(GL_FRAGMENT_SHADER, fragment, log);
    if (!vs || !fs) {
        if (vs) glDeleteShader(vs);
        if (fs) glDeleteShader(fs);
        return 0;
    }
    GLuint p = glCreateProgram();
    glAttachShader(p, vs);
    glAttachShader(p, fs);
    glLinkProgram(p);
    glDeleteShader(vs);
    glDeleteShader(fs);
    GLint ok = 0;
    glGetProgramiv(p, GL_LINK_STATUS, &ok);
    if (!ok) {
        char buf[4096];
        glGetProgramInfoLog(p, sizeof buf, nullptr, buf);
        log += buf;
        glDeleteProgram(p);
        return 0;
    }
    return p;
}

std::string ReadFile(const std::string &path) {
    std::ifstream in(path);
    std::stringstream s;
    s << in.rdbuf();
    return s.str();
}

// ---------------------------------------------------------------- matrices

struct Mat4 {
    float m[16];
};

Mat4 Multiply(const Mat4 &a, const Mat4 &b) {
    Mat4 r{};
    for (int c = 0; c < 4; ++c) {
        for (int row = 0; row < 4; ++row) {
            float s = 0;
            for (int k = 0; k < 4; ++k) {
                s += a.m[k * 4 + row] * b.m[c * 4 + k];
            }
            r.m[c * 4 + row] = s;
        }
    }
    return r;
}

Mat4 Perspective(float fovy, float aspect, float znear, float zfar) {
    const float f = 1.0f / std::tan(fovy * 0.5f);
    Mat4 r{};
    r.m[0] = f / aspect;
    r.m[5] = f;
    r.m[10] = (zfar + znear) / (znear - zfar);
    r.m[11] = -1;
    r.m[14] = 2 * zfar * znear / (znear - zfar);
    return r;
}

/// Tilts the disc about the X axis, scales it and moves it `distance` in front of the camera
Mat4 Model(float tilt, float scale, float distance) {
    const float c = std::cos(tilt);
    const float s = std::sin(tilt);
    Mat4 r{};
    r.m[0] = scale;
    r.m[5] = c * scale;
    r.m[6] = s * scale;
    r.m[9] = -s * scale;
    r.m[10] = c * scale;
    r.m[14] = -distance;
    r.m[15] = 1;
    return r;
}

float Smooth(double x) {
    const double c = std::min(std::max(x, 0.0), 1.0);
    return static_cast<float>(c * c * (3.0 - 2.0 * c));
}

/// Model(), shifted `x` sideways
Mat4 ModelAt(float tilt, float scale, float distance, float x) {
    Mat4 m = Model(tilt, scale, distance);
    m.m[12] = x;
    return m;
}

// ---------------------------------------------------------------- the effect's life, as the engine runs it

enum Lifecycle { Steady = 0, Departure = 1, Arrival = 2, Cockpit = 3 };

struct Vortex {
    double born = 0;        ///viewer time it opened
    double fading = -1;     ///viewer time it began to fade, or -1
    float size = 1;         ///radius, fraction of full size
    float seed = 0.3f;
};

} // namespace

int main(int argc, char **argv) {
    // --snap SECONDS: save a screenshot that many seconds in, then quit (for checking it works)
    // --solo: only the energy cloud; --scrub P: hold its ripple at progress P; --wire: wireframe too
    // --cockpit: start in the cockpit jump
    double snap_at = -1;
    bool arg_solo = false;
    bool arg_wire = false;
    bool arg_cockpit = false;   ///start in the cockpit jump
    double arg_scrub = -1;
    for (int i = 1; i < argc; ++i) {
        const std::string arg(argv[i]);
        if (arg == "--snap" && i + 1 < argc) {
            snap_at = std::atof(argv[++i]);
        } else if (arg == "--scrub" && i + 1 < argc) {
            arg_scrub = std::atof(argv[++i]);
        } else if (arg == "--solo") {
            arg_solo = true;
        } else if (arg == "--wire") {
            arg_wire = true;
        } else if (arg == "--cockpit") {
            arg_cockpit = true;
        }
    }
    if (!SDL_Init(SDL_INIT_VIDEO)) {
        std::fprintf(stderr, "SDL_Init: %s\n", SDL_GetError());
        return 1;
    }
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_CORE);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 3);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 3);
    SDL_GL_SetAttribute(SDL_GL_DOUBLEBUFFER, 1);
    SDL_Window *window = SDL_CreateWindow("Jump vortex viewer", 1500, 950,
            SDL_WINDOW_OPENGL | SDL_WINDOW_RESIZABLE | SDL_WINDOW_HIGH_PIXEL_DENSITY);
    if (!window) {
        std::fprintf(stderr, "SDL_CreateWindow: %s\n", SDL_GetError());
        return 1;
    }
    SDL_GLContext context = SDL_GL_CreateContext(window);
    SDL_GL_MakeCurrent(window, context);
    SDL_GL_SetSwapInterval(1);

    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImGui::GetIO().IniFilename = nullptr;
    ImGui::StyleColorsDark();
    ImGui_ImplSDL3_InitForOpenGL(window, context);
    ImGui_ImplOpenGL3_Init("#version 330 core");

    std::vector<Param> params = MakeParams();
    Load(params);

    GLuint noise = MakeNoiseTexture();

    // The pink cloud picture, reloaded whenever it changes on disk
    const std::string pink_path = PINK_CLOUD_PATH;
    GLuint pink = 0;
    std::string pink_log;
    std::filesystem::file_time_type pink_time{};
    auto reload_pink = [&]() {
        std::error_code ec;
        pink_time = std::filesystem::last_write_time(pink_path, ec);
        GLuint t = LoadTexture(pink_path, pink_log);
        if (t) {
            if (pink) {
                glDeleteTextures(1, &pink);
            }
            pink = t;
        }
    };
    reload_pink();

    // The energy cloud picture, likewise
    const std::string energy_path = ENERGY_CLOUD_PATH;
    GLuint energy = 0;
    float energy_aspect = 1.0f;          ///height / width
    std::string energy_log;
    std::filesystem::file_time_type energy_time{};
    auto reload_energy = [&]() {
        std::error_code ec;
        energy_time = std::filesystem::last_write_time(energy_path, ec);
        GLuint t = LoadTexture(energy_path, energy_log);
        if (t) {
            if (energy) {
                glDeleteTextures(1, &energy);
            }
            energy = t;
            GLint w = 1;
            GLint h = 1;
            glBindTexture(GL_TEXTURE_2D, energy);
            glGetTexLevelParameteriv(GL_TEXTURE_2D, 0, GL_TEXTURE_WIDTH, &w);
            glGetTexLevelParameteriv(GL_TEXTURE_2D, 0, GL_TEXTURE_HEIGHT, &h);
            energy_aspect = static_cast<float>(h) / static_cast<float>(std::max(w, 1));
        }
    };
    reload_energy();

    // The warp mesh, rebuilt only when its subdivision count changes
    WarpMesh warp_mesh;

    // warp_cloud.vert / .frag, reloaded whenever either changes
    const std::string warp_vert_path = std::string(VORTEX_SHADER_DIR) + "/warp_cloud.vert";
    const std::string warp_frag_path = std::string(VORTEX_SHADER_DIR) + "/warp_cloud.frag";
    GLuint warp_program = 0;
    std::string warp_log;
    std::filesystem::file_time_type warp_vert_time{};
    std::filesystem::file_time_type warp_frag_time{};
    auto reload_warp = [&]() {
        std::error_code ec;
        warp_vert_time = std::filesystem::last_write_time(warp_vert_path, ec);
        warp_frag_time = std::filesystem::last_write_time(warp_frag_path, ec);
        std::string log;
        GLuint p = Link(ReadFile(warp_vert_path), ReadFile(warp_frag_path), log);
        if (p) {
            if (warp_program) {
                glDeleteProgram(warp_program);
            }
            warp_program = p;
            warp_log = "warp_cloud shaders loaded";
        } else {
            warp_log = "warp_cloud shaders failed to build (still drawing the last good ones):\n" + log;
        }
    };
    reload_warp();

    GLuint vao = 0;
    GLuint vbo = 0;
    const float quad[12] = {-1, -1, 1, -1, 1, 1, -1, -1, 1, 1, -1, 1};
    glGenVertexArrays(1, &vao);
    glGenBuffers(1, &vbo);
    glBindVertexArray(vao);
    glBindBuffer(GL_ARRAY_BUFFER, vbo);
    glBufferData(GL_ARRAY_BUFFER, sizeof quad, quad, GL_STATIC_DRAW);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 0, nullptr);

    // A triangle fan describes the cone's open rim and recessed apex.
    constexpr int cone_segments = 128;
    std::vector<float> cone_vertices = {0.0f, 0.0f};
    for (int i = 0; i <= cone_segments; ++i) {
        const float angle = 6.28318530718f * static_cast<float>(i) / cone_segments;
        cone_vertices.push_back(std::cos(angle));
        cone_vertices.push_back(std::sin(angle));
    }
    GLuint cone_vao = 0, cone_vbo = 0;
    glGenVertexArrays(1, &cone_vao);
    glGenBuffers(1, &cone_vbo);
    glBindVertexArray(cone_vao);
    glBindBuffer(GL_ARRAY_BUFFER, cone_vbo);
    glBufferData(GL_ARRAY_BUFFER, cone_vertices.size() * sizeof(float), cone_vertices.data(), GL_STATIC_DRAW);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 0, nullptr);

    std::string background_log;
    GLuint background = Link(kBackgroundVertex, kBackgroundFragment, background_log);
    if (!background) { std::fprintf(stderr, "Background shader failed: %s\n", background_log.c_str()); return 1; }

    // tunnel.frag: the cockpit's view of the jump, full screen, reloaded whenever it changes
    const std::string tunnel_path = std::string(VORTEX_SHADER_DIR) + "/tunnel.frag";
    GLuint tunnel_program = 0;
    std::string tunnel_log;
    std::filesystem::file_time_type tunnel_time{};
    auto reload_tunnel = [&]() {
        std::error_code ec;
        tunnel_time = std::filesystem::last_write_time(tunnel_path, ec);
        std::string log;
        GLuint p = Link(kBackgroundVertex, ReadFile(tunnel_path), log);
        if (p) {
            if (tunnel_program) {
                glDeleteProgram(tunnel_program);
            }
            tunnel_program = p;
            tunnel_log = "tunnel.frag loaded";
        } else {
            tunnel_log = "tunnel.frag failed to build (still drawing the last good one):\n" + log;
        }
    };
    reload_tunnel();

    GLuint vortex_program = 0;
    std::string shader_log;
    std::filesystem::file_time_type shader_time{};
    auto reload = [&]() {
        std::error_code ec;
        shader_time = std::filesystem::last_write_time(kShaderPath, ec);
        std::string log;
        GLuint p = Link(kVortexVertex, ReadFile(kShaderPath), log);
        if (p) {
            if (vortex_program) {
                glDeleteProgram(vortex_program);
            }
            vortex_program = p;
            shader_log = "vortex.frag loaded";
        } else {
            shader_log = "vortex.frag failed to build (still drawing the last good one):\n" + log;
        }
    };
    reload();

    // View settings
    int lifecycle = arg_cockpit ? Cockpit : Departure;
    int background_mode = 3;
    float jump_delay = 3.0f;     ///seconds the departure gate grows for
    float shrink = 0.95f;        ///engine's jump_animation_shrink, per frame
    float rest = 0.7f;           ///pause between loops
    float zoom = 0.85f;
    float tilt_degrees = 0;
    float speed = 1.0f;
    bool paused = false;
    bool show_panel = true;
    bool background_only = false;
    bool screenshot = false;
    std::string status;

    std::mt19937 rng(std::random_device{}());
    std::uniform_real_distribution<float> unit(0.0f, 1.0f);
    double clock = 0;            ///viewer time, seconds
    Vortex vortex;
    vortex.seed = unit(rng);
    double vortex_time = 0;      ///the vortex's own animation clock: runs backwards while it collapses, if asked
    auto restart = [&]() {
        vortex_time = 0;
        vortex = Vortex{};
        vortex.born = clock;
        vortex.seed = unit(rng);
        if (lifecycle == Cockpit) {
            vortex.born = clock + Get(params, "tj_open");
        }
        if (lifecycle == Arrival) {
            vortex.fading = clock;
        }
    };
    restart();

    double pink_angle = 0;       ///radians the pink cloud has turned
    // Energy cloud debugging
    bool warp_scrub = arg_scrub >= 0;    ///hold the ripple at warp_scrub_at instead of playing it
    float warp_scrub_at = arg_scrub >= 0 ? static_cast<float>(arg_scrub) : 0.5f;  ///progress, 0..1
    bool warp_wireframe = arg_wire;
    bool warp_texture = true;
    bool solo_cloud = arg_solo;          ///draw only the energy cloud
    float warp_amp_used = 0.0f;  ///radial amplitude after the fold guard
    Uint64 last = SDL_GetPerformanceCounter();
    bool running = true;
    while (running) {
        SDL_Event e;
        while (SDL_PollEvent(&e)) {
            ImGui_ImplSDL3_ProcessEvent(&e);
            if (e.type == SDL_EVENT_QUIT) {
                running = false;
            }
            if (e.type == SDL_EVENT_KEY_DOWN && !ImGui::GetIO().WantCaptureKeyboard) {
                switch (e.key.key) {
                    case SDLK_ESCAPE: running = false; break;
                    case SDLK_SPACE: paused = !paused; break;
                    case SDLK_TAB: show_panel = !show_panel; break;
                    case SDLK_F12: screenshot = true; break;
                    case SDLK_R: restart(); break;
                    default: break;
                }
            }
        }

        // Hot-reload the shader
        {
            std::error_code ec;
            auto t = std::filesystem::last_write_time(kShaderPath, ec);
            if (!ec && t != shader_time) {
                reload();
            }
            auto pt = std::filesystem::last_write_time(pink_path, ec);
            if (!ec && pt != pink_time) {
                reload_pink();
            }
            auto et = std::filesystem::last_write_time(energy_path, ec);
            if (!ec && et != energy_time) {
                reload_energy();
            }
            auto tt = std::filesystem::last_write_time(tunnel_path, ec);
            if (!ec && tt != tunnel_time) {
                reload_tunnel();
            }
            auto wv = std::filesystem::last_write_time(warp_vert_path, ec);
            auto wf = std::filesystem::last_write_time(warp_frag_path, ec);
            if (!ec && (wv != warp_vert_time || wf != warp_frag_time)) {
                reload_warp();
            }
        }

        const Uint64 now_counter = SDL_GetPerformanceCounter();
        const double dt = static_cast<double>(now_counter - last) / static_cast<double>(SDL_GetPerformanceFrequency());
        last = now_counter;
        if (!paused) {
            clock += dt * speed;
        }

        // Run the vortex's life as the engine does
        // The energy cloud fades in first; the cone and the rest follow `lead` seconds later
        const float fade_in = Get(params, "fade_in");
        const float fade_out = Get(params, "fade_out");
        const double lead = Get(params, "cloud_lead");
        const double age = clock - vortex.born;
        const double vortex_age = age - lead;      ///seconds since the cone appeared
        float intensity = vortex_age > 0 ? Smooth(vortex_age / fade_in) : 0.0f;
        // The energy cloud: the ripple runs over its duration (or is held where scrubbed);
        // the opacity fades in on its own clock and stays once the ripple is done
        const double warp_duration = Get(params, "ec_duration");
        const double warp_elapsed = warp_scrub ? warp_scrub_at * warp_duration : std::max(age, 0.0);
        const double warp_progress = std::clamp(warp_elapsed / warp_duration, 0.0, 1.0);
        float cloud = static_cast<float>(SmoothStep(0.0, 1.0, std::clamp(warp_elapsed / Get(params, "ec_fade_in"), 0.0, 1.0)))
                * Get(params, "ec_max_opacity");
        if (lifecycle == Steady || lifecycle == Cockpit) {
            vortex.size = 1;
            vortex.fading = -1;
        } else if (lifecycle == Departure) {
            if (vortex.fading < 0) {
                // Grows from the moment the cone appears until the jump
                vortex.size = static_cast<float>(std::clamp(vortex_age / std::max(jump_delay - lead, 0.1), 0.0, 1.0));
                if (age >= std::max<double>(jump_delay, lead)) {
                    vortex.fading = clock;
                }
            } else if (!paused) {
                vortex.size *= shrink;
            }
        } else if (!paused && vortex_age > 0) {
            vortex.size *= shrink;
        }
        // The vortex's animation clock. It runs forwards; with "Reverse when collapsing" it slows
        // from the moment the vortex starts to collapse, stops, and runs backwards
        if (!paused && vortex_age > 0) {
            double direction = 1.0;
            if (vortex.fading >= 0 && std::lround(Get(params, "collapse_reverse")) == 1) {
                const double turnaround = Get(params, "collapse_turnaround");
                const double since = clock - std::max(vortex.fading, vortex.born + lead);
                direction = turnaround > 0 ? 1.0 - 2.0 * Smooth(since / turnaround) : -1.0;
            }
            vortex_time += std::min(dt * speed, vortex_age) * direction;
        }
        // The pink cloud: appears after a delay, spinning; grows to its biggest, then contracts
        float pink_level = 0.0f;
        float pink_size = 0.0f;
        const double pink_age = age - Get(params, "pink_delay");
        if (pink_age < 0) {
            pink_angle = 0;
        } else if (!paused) {
            // Spins one way while it expands and, if asked, the other once it contracts,
            // swinging round over the turnaround time
            double direction = 1.0;
            if (std::lround(Get(params, "pink_reverse")) == 1) {
                const double half = 0.5 * Get(params, "pink_turnaround");
                const double from_peak = pink_age - Get(params, "pink_expand");
                direction = half > 0 ? 1.0 - 2.0 * Smooth((from_peak + half) / (2.0 * half)) : (from_peak < 0 ? 1.0 : -1.0);
            }
            if (std::lround(Get(params, "pink_spin_reverse")) == 1) {
                direction = -direction;
            }
            pink_angle += 6.28318530718 * Get(params, "pink_spin") * direction * dt * speed;
        }
        if (pink_age >= 0) {
            const double expand = Get(params, "pink_expand");
            const double contract = Get(params, "pink_contract");
            pink_level = Smooth(pink_age / Get(params, "pink_fade_in")) * Get(params, "pink_gain");
            if (pink_age < expand) {
                // Eases out: fast at first, slowing to its biggest
                const double k = pink_age / expand;
                pink_size = static_cast<float>(Get(params, "pink_start")
                        + (Get(params, "pink_peak") - Get(params, "pink_start")) * (1.0 - (1.0 - k) * (1.0 - k)));
            } else {
                // Eases in: slow at first, then pulling in quickly
                const double k = std::min((pink_age - expand) / contract, 1.0);
                pink_size = static_cast<float>(Get(params, "pink_peak")
                        + (Get(params, "pink_end") - Get(params, "pink_peak")) * k * k);
            }
        }
        if (vortex.fading >= 0) {
            const float out = 1.0f - Smooth((clock - vortex.fading) / fade_out);
            intensity *= out;
            cloud *= out;
            pink_level *= out;
            if (clock - vortex.fading >= fade_out + rest) {
                restart();
            }
        }

        // The cockpit jump: the vortex opens ahead and rushes at the camera, the screen whites
        // out, the tunnel shows through, then the exit opens onto the destination
        float rush = 1.0f;           ///how many times bigger the vortex is drawn
        float rush_x = 0.0f;         ///its sideways offset, fraction of the screen's half-height
        float tj_white = 0.0f, tj_tunnel = 0.0f, tj_exit = 0.0f, tj_dest = 0.0f, tj_streaks = 0.0f;
        double tj_t = 0.0;           ///seconds since the white-out began
        if (lifecycle == Cockpit) {
            const double T = clock - (vortex.born - Get(params, "tj_open"));
            const double k = std::clamp((T - Get(params, "tj_rush_start")) / Get(params, "tj_rush_time"), 0.0, 1.0);
            rush = static_cast<float>(std::pow(static_cast<double>(Get(params, "tj_rush_scale")), k * k));
            rush_x = Get(params, "tj_offset") * (1.0f - Smooth(k));
            const double ws = Get(params, "tj_white_start");
            const double white_full = ws + Get(params, "tj_white_in");
            const double white_fade = white_full + Get(params, "tj_white_hold");
            tj_white = Smooth((T - ws) / Get(params, "tj_white_in"))
                    * (1.0f - Smooth((T - white_fade) / Get(params, "tj_white_out")));
            const double es = Get(params, "tj_exit_start");
            const double exit_end = es + Get(params, "tj_exit_time");
            tj_exit = static_cast<float>(std::clamp((T - es) / Get(params, "tj_exit_time"), 0.0, 1.0));
            tj_tunnel = T >= white_full ? 1.0f - Smooth((tj_exit - 0.6) / 0.4) : 0.0f;
            tj_dest = T >= white_full ? Smooth((tj_exit - 0.5) / 0.5) : 0.0f;
            tj_streaks = Smooth((T - white_full) / 0.3) * (1.0f - Smooth((T - exit_end) / Get(params, "tj_streak_fade")));
            tj_t = std::max(T - ws, 0.0);
            // Once the screen is white the vortex is behind the camera
            if (T >= white_full) {
                intensity = 0.0f;
                cloud = 0.0f;
                pink_level = 0.0f;
            }
            if (T >= exit_end + Get(params, "tj_streak_fade") + Get(params, "tj_end_hold")) {
                restart();
            }
        }

        int width = 0;
        int height = 0;
        SDL_GetWindowSizeInPixels(window, &width, &height);
        glViewport(0, 0, width, height);
        glDisable(GL_DEPTH_TEST);
        glDisable(GL_CULL_FACE);
        glDisable(GL_BLEND);

        // Background
        glUseProgram(background);
        glUniform1i(glGetUniformLocation(background, "u_mode"), background_mode);
        for (const Param &q : params) {
            if (std::string(q.name).rfind("bg_", 0) != 0 || std::string(q.name) == "bg_palette") continue;
            const GLint loc = glGetUniformLocation(background, (std::string("u_") + q.name).c_str());
            if (q.kind == Kind::Color) glUniform3fv(loc, 1, q.value);
            else glUniform1f(loc, q.value[0]);
        }
        {
            const int chosen = static_cast<int>(std::lround(Get(params, "bg_palette")));
            const int palette = chosen < 0 ? NebulaPalette(Get(params, "bg_seed")) : chosen;
            glUniform1f(glGetUniformLocation(background, "u_palette"), static_cast<float>(palette));
        }
        glUniform2f(glGetUniformLocation(background, "u_resolution"), static_cast<float>(width),
                static_cast<float>(height));
        glBindVertexArray(vao);
        glDrawArrays(GL_TRIANGLES, 0, 6);

        // The vortex, additively
        const bool pink_shows = pink != 0 && pink_level > 0.0f && pink_size > 0.0f;
        if (solo_cloud) {
            intensity = 0.0f;
        }
        if (!background_only && vortex_program && (pink_shows || (vortex.size > 0.0f && intensity > 0.0f)) && !solo_cloud) {
            glEnable(GL_BLEND);
            glBlendFunc(GL_ONE, GL_ONE);
            const GLuint p = vortex_program;
            glUseProgram(p);
            const float aspect = static_cast<float>(width) / static_cast<float>(std::max(height, 1));
            const float fov = 0.8f;
            const float distance = 3.0f;
            // Full size fills `zoom` of the window's height
            const float full = std::tan(fov * 0.5f) * distance * zoom * rush;
            const float shift = std::tan(fov * 0.5f) * distance * rush_x;
            const Mat4 projection = Perspective(fov, aspect, 0.1f, 100.0f);
            const float tilt = tilt_degrees * 3.14159265f / 180.0f;
            const Mat4 mvp = Multiply(projection, ModelAt(tilt, full * vortex.size, distance, shift));
            glUniformMatrix4fv(glGetUniformLocation(p, "u_mvp"), 1, GL_FALSE, mvp.m);
            glActiveTexture(GL_TEXTURE0);
            glBindTexture(GL_TEXTURE_2D, noise);
            glUniform1i(glGetUniformLocation(p, "u_noise"), 0);
            // The vortex's own animation starts when the cone appears
            glUniform1f(glGetUniformLocation(p, "u_time"), static_cast<float>(vortex_time));
            glUniform1f(glGetUniformLocation(p, "u_intensity"), intensity);
            glUniform2f(glGetUniformLocation(p, "u_seed"), vortex.seed, std::fmod(vortex.seed * 7.31f, 1.0f));
            for (const Param &q : params) {
                const GLint loc = glGetUniformLocation(p, (std::string("u_") + q.name).c_str());
                if (loc < 0) {
                    continue;
                }
                switch (q.kind) {
                    case Kind::Float: glUniform1f(loc, q.value[0]); break;
                    case Kind::Int: glUniform1i(loc, static_cast<int>(std::lround(q.value[0]))); break;
                    case Kind::Color: glUniform3fv(loc, 1, q.value); break;
                }
            }
            // The procedural arms and particles live on the cone; the core is
            // a separate quad placed at its apex, both composited additively.
            if (vortex.size > 0.0f && intensity > 0.0f) {
                glUniform1i(glGetUniformLocation(p, "u_layer"), 0);
                glBindVertexArray(cone_vao);
                glDrawArrays(GL_TRIANGLE_FAN, 0, cone_segments + 2);
                glUniform1i(glGetUniformLocation(p, "u_layer"), 1);
                glBindVertexArray(vao);
                glDrawArrays(GL_TRIANGLES, 0, 6);
            }
            // The pink cloud picture, spinning, on its own quad
            if (pink_shows) {
                const Mat4 pink_mvp = Multiply(projection, ModelAt(tilt, full * pink_size * Get(params, "pink_scale") * 1.41421356f, distance, shift));
                glUniformMatrix4fv(glGetUniformLocation(p, "u_mvp"), 1, GL_FALSE, pink_mvp.m);
                glUniform1f(glGetUniformLocation(p, "u_intensity"), pink_level);
                glActiveTexture(GL_TEXTURE1);
                glBindTexture(GL_TEXTURE_2D, pink);
                glActiveTexture(GL_TEXTURE0);
                glUniform1i(glGetUniformLocation(p, "u_pink_tex"), 1);
                glUniform1f(glGetUniformLocation(p, "u_pink_angle"), static_cast<float>(pink_angle));
                glUniform1i(glGetUniformLocation(p, "u_layer"), 3);
                glBindVertexArray(vao);
                glDrawArrays(GL_TRIANGLES, 0, 6);
            }
            glDisable(GL_BLEND);
        }

        // The energy cloud: its picture on the subdivided quad, rippled in the vertex shader
        warp_amp_used = 0.0f;
        if (!background_only && warp_program && energy && (cloud > 0.0f || warp_wireframe)) {
            const int cells = SnapSubdivisions(Get(params, "ec_subdiv"));
            if (warp_mesh.cells != cells) {
                BuildWarpMesh(warp_mesh, cells);
            }
            const Warp w{Get(params, "ec_travel"), Get(params, "ec_wavelength"), Get(params, "ec_packet"),
                    Get(params, "ec_attack_end"), Get(params, "ec_decay_start"),
                    std::min(Get(params, "ec_decay_end"), 1.0f), Get(params, "ec_damping"),
                    Get(params, "ec_edge_start"), Get(params, "ec_edge_end")};
            const int mode = static_cast<int>(std::lround(Get(params, "ec_mode")));
            // Only while the ripple runs; before and after, the flat mesh is drawn as it is
            const bool deforming = warp_progress > 0.0 && warp_progress < 1.0;
            if (deforming && mode != 1) {
                warp_amp_used = static_cast<float>(FoldSafeAmplitude(w, warp_progress, Get(params, "ec_radial_amp")));
            }
            const float aspect = static_cast<float>(width) / static_cast<float>(std::max(height, 1));
            const float fov = 0.8f;
            const float distance = 3.0f;
            const float full = std::tan(fov * 0.5f) * distance * zoom * rush;
            const Mat4 cloud_mvp = Multiply(Perspective(fov, aspect, 0.1f, 100.0f),
                    ModelAt(tilt_degrees * 3.14159265f / 180.0f, full * Get(params, "cloud_size"), distance,
                            std::tan(fov * 0.5f) * distance * rush_x));
            const GLuint wp = warp_program;
            glUseProgram(wp);
            glUniformMatrix4fv(glGetUniformLocation(wp, "u_mvp"), 1, GL_FALSE, cloud_mvp.m);
            glUniform2f(glGetUniformLocation(wp, "u_scale"), 1.0f, energy_aspect);
            glUniform1f(glGetUniformLocation(wp, "u_progress"), static_cast<float>(warp_progress));
            glUniform1i(glGetUniformLocation(wp, "u_deform"), deforming ? 1 : 0);
            glUniform1i(glGetUniformLocation(wp, "u_mode"), mode);
            glUniform1f(glGetUniformLocation(wp, "u_travel"), w.travel);
            glUniform1f(glGetUniformLocation(wp, "u_wavelength"), w.wavelength);
            glUniform1f(glGetUniformLocation(wp, "u_packet"), w.packet);
            glUniform1f(glGetUniformLocation(wp, "u_radial_amp"), warp_amp_used);
            glUniform1f(glGetUniformLocation(wp, "u_z_amp"), Get(params, "ec_z_amp"));
            glUniform1f(glGetUniformLocation(wp, "u_attack_end"), w.attack_end);
            glUniform1f(glGetUniformLocation(wp, "u_decay_start"), w.decay_start);
            glUniform1f(glGetUniformLocation(wp, "u_decay_end"), w.decay_end);
            glUniform1f(glGetUniformLocation(wp, "u_damping"), w.damping);
            glUniform1f(glGetUniformLocation(wp, "u_edge_start"), w.edge_start);
            glUniform1f(glGetUniformLocation(wp, "u_edge_end"), w.edge_end);
            glActiveTexture(GL_TEXTURE0);
            glBindTexture(GL_TEXTURE_2D, energy);
            glUniform1i(glGetUniformLocation(wp, "u_texture"), 0);
            glBindVertexArray(warp_mesh.vao);
            // Transparent and emissive: additive, depth tested but never written
            glEnable(GL_BLEND);
            glBlendFunc(GL_ONE, GL_ONE);
            glDepthMask(GL_FALSE);
            if (warp_texture && cloud > 0.0f) {
                glUniform1i(glGetUniformLocation(wp, "u_wireframe"), 0);
                glUniform1f(glGetUniformLocation(wp, "u_opacity"), cloud);
                glDrawElements(GL_TRIANGLES, warp_mesh.index_count, warp_mesh.index_type, nullptr);
            }
            if (warp_wireframe) {
                glUniform1i(glGetUniformLocation(wp, "u_wireframe"), 1);
                glPolygonMode(GL_FRONT_AND_BACK, GL_LINE);
                glDrawElements(GL_TRIANGLES, warp_mesh.index_count, warp_mesh.index_type, nullptr);
                glPolygonMode(GL_FRONT_AND_BACK, GL_FILL);
            }
            glDepthMask(GL_TRUE);
            glDisable(GL_BLEND);
        }

        // The cockpit's view of the jump, full screen, over everything (premultiplied alpha)
        if (!background_only && lifecycle == Cockpit && tunnel_program && (tj_white > 0.0f || tj_tunnel > 0.0f || tj_dest > 0.0f || tj_streaks > 0.0f)) {
            const GLuint tp = tunnel_program;
            glUseProgram(tp);
            glEnable(GL_BLEND);
            glBlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
            glActiveTexture(GL_TEXTURE0);
            glBindTexture(GL_TEXTURE_2D, noise);
            glUniform1i(glGetUniformLocation(tp, "u_noise"), 0);
            glUniform2f(glGetUniformLocation(tp, "u_resolution"), static_cast<float>(width), static_cast<float>(height));
            glUniform2f(glGetUniformLocation(tp, "u_seed"), vortex.seed, std::fmod(vortex.seed * 7.31f, 1.0f));
            glUniform1f(glGetUniformLocation(tp, "u_t"), static_cast<float>(tj_t));
            glUniform1f(glGetUniformLocation(tp, "u_white"), tj_white);
            glUniform1f(glGetUniformLocation(tp, "u_tunnel"), tj_tunnel);
            glUniform1f(glGetUniformLocation(tp, "u_exit"), tj_exit);
            glUniform1f(glGetUniformLocation(tp, "u_dest"), tj_dest);
            glUniform1f(glGetUniformLocation(tp, "u_streaks"), tj_streaks);
            for (const Param &q : params) {
                const GLint loc = glGetUniformLocation(tp, (std::string("u_") + q.name).c_str());
                if (loc < 0) {
                    continue;
                }
                switch (q.kind) {
                    case Kind::Float: glUniform1f(loc, q.value[0]); break;
                    case Kind::Int: glUniform1i(loc, static_cast<int>(std::lround(q.value[0]))); break;
                    case Kind::Color: glUniform3fv(loc, 1, q.value); break;
                }
            }
            glBindVertexArray(vao);
            glDrawArrays(GL_TRIANGLES, 0, 6);
            glDisable(GL_BLEND);
        }

        const bool snapping = snap_at >= 0 && clock >= snap_at;
        if (screenshot || snapping) {
            screenshot = false;
            std::vector<unsigned char> pixels(static_cast<size_t>(width) * height * 4);
            glPixelStorei(GL_PACK_ALIGNMENT, 1);
            glReadPixels(0, 0, width, height, GL_RGBA, GL_UNSIGNED_BYTE, pixels.data());
            std::vector<unsigned char> flipped(pixels.size());
            const size_t row = static_cast<size_t>(width) * 4;
            for (int y = 0; y < height; ++y) {
                std::copy_n(&pixels[(height - 1 - y) * row], row, &flipped[y * row]);
            }
            SDL_Surface *surface = SDL_CreateSurfaceFrom(width, height, SDL_PIXELFORMAT_ABGR8888, flipped.data(),
                    static_cast<int>(row));
            char name[64];
            std::snprintf(name, sizeof name, "/vortex_%ld.bmp", static_cast<long>(std::time(nullptr)));
            const std::string path = std::string(VORTEX_SHADER_DIR) + name;
            status = surface && SDL_SaveBMP(surface, path.c_str()) ? "Saved " + path : "Screenshot failed";
            SDL_DestroySurface(surface);
            if (snapping) {
                std::printf("%s\n%s\n", status.c_str(), shader_log.c_str());
                running = false;
            }
        }

        // The panel
        ImGui_ImplOpenGL3_NewFrame();
        ImGui_ImplSDL3_NewFrame();
        ImGui::NewFrame();
        if (show_panel) {
            ImGui::SetNextWindowPos(ImVec2(10, 10), ImGuiCond_FirstUseEver);
            ImGui::SetNextWindowSize(ImVec2(430, 900), ImGuiCond_FirstUseEver);
            ImGui::Begin("Jump vortex  (Tab hides, Space pauses, R restarts, F12 screenshot)");
            ImGui::Text("%.0f fps   t = %.2f s   size %.2f   vortex %.2f   cloud %.2f", ImGui::GetIO().Framerate,
                    clock - vortex.born, vortex.size, intensity, cloud);
            ImGui::Text("ripple %3.0f%%   radial amplitude in use %.4f%s", warp_progress * 100.0, warp_amp_used,
                    warp_amp_used + 1e-6f < Get(params, "ec_radial_amp") && warp_progress > 0 && warp_progress < 1
                            ? "  (fold guard)" : "");

            if (ImGui::CollapsingHeader("Energy cloud debug", ImGuiTreeNodeFlags_DefaultOpen)) {
                ImGui::Checkbox("Show only the energy cloud", &solo_cloud);
                ImGui::Checkbox("Scrub", &warp_scrub);
                ImGui::SameLine();
                ImGui::SliderFloat("Ripple progress", &warp_scrub_at, 0.0f, 1.0f, "%.3f");
                if (ImGui::IsItemActive()) {
                    warp_scrub = true;
                }
                ImGui::Checkbox("Wireframe", &warp_wireframe);
                ImGui::SameLine();
                ImGui::Checkbox("Texture", &warp_texture);
                auto set = [&](const char *name, float v) {
                    Find(params, name)->value[0] = v;
                };
                if (ImGui::Button("Spec starting values")) {
                    for (Param &q : params) {
                        if (std::string(q.name).rfind("ec_", 0) == 0) {
                            std::copy(q.engine, q.engine + 3, q.value);
                        }
                    }
                }
                if (ImGui::IsItemHovered()) {
                    ImGui::SetTooltip("Radial XY only, amplitude 0.018: no folding, subtle rings");
                }
                ImGui::SameLine();
                if (ImGui::Button("Strongest fold-free")) {
                    set("ec_mode", 0);
                    set("ec_radial_amp", 0.1f);
                    set("ec_wavelength", 0.22f);
                    set("ec_packet", 0.2f);
                    set("ec_z_amp", 0.0f);
                }
                if (ImGui::IsItemHovered()) {
                    ImGui::SetTooltip("Radial XY only, as strong as the fold guard allows");
                }
                ImGui::SameLine();
                if (ImGui::Button("Reference look")) {
                    set("ec_mode", 2);
                    set("ec_radial_amp", 0.1f);
                    set("ec_wavelength", 0.22f);
                    set("ec_packet", 0.2f);
                    set("ec_z_amp", 0.15f);
                }
                if (ImGui::IsItemHovered()) {
                    ImGui::SetTooltip("XY and Z with perspective: bright rings like the reference frames, but\n"
                                      "they come from the mesh overlapping itself on screen (additive)");
                }
            }

            if (ImGui::CollapsingHeader("View", ImGuiTreeNodeFlags_DefaultOpen)) {
                bool changed = ImGui::Combo("Lifecycle", &lifecycle,
                        "Steady (always open)\0Departure (grows, then collapses)\0Arrival (bursts, then shrinks)\0"
                        "Cockpit jump (into the tunnel)\0");
                if (changed) {
                    restart();
                }
                if (lifecycle == Departure) {
                    ImGui::SliderFloat("Jump delay (s)", &jump_delay, 0.5f, 10.0f);
                }
                if (lifecycle == Departure || lifecycle == Arrival) {
                    ImGui::SliderFloat("Shrink per frame", &shrink, 0.8f, 1.0f, "%.3f");
                    ImGui::SliderFloat("Pause between loops (s)", &rest, 0.0f, 3.0f);
                }
                ImGui::Combo("Background", &background_mode, "Black\0Stars\0Grey\0Procedural nebula\0");
                ImGui::Checkbox("Background only", &background_only);
                ImGui::SliderFloat("Zoom", &zoom, 0.1f, 3.0f);
                ImGui::SliderFloat("Tilt (degrees)", &tilt_degrees, -85.0f, 85.0f);
                ImGui::SliderFloat("Time speed", &speed, 0.0f, 4.0f);
                ImGui::Checkbox("Paused", &paused);
                ImGui::SameLine();
                if (ImGui::Button("Restart")) {
                    restart();
                }
                ImGui::SameLine();
                if (ImGui::Button("Reverse all spins")) {
                    // Flips each rotating part's Reverse switch
                    for (Param &q : params) {
                        const std::string name = q.name;
                        if (name == "spin_reverse" || name == "core_spin_reverse" || name == "particle_reverse"
                                || name == "pink_spin_reverse" || name == "s_spin_reverse") {
                            q.value[0] = q.value[0] > 0.5f ? 0.0f : 1.0f;
                        }
                    }
                }
                ImGui::SameLine();
                if (ImGui::Button("New seed")) {
                    vortex.seed = unit(rng);
                }
            }

            const char *group = "";
            bool open = false;
            const bool simple = std::lround(Get(params, "style")) == 1;
            for (Param &q : params) {
                const std::string g(q.group);
                const bool cockpit_group = g == "Cockpit timing" || g == "Tunnel walls" || g == "Speed lines" || g == "Tunnel exit";
                if (cockpit_group && lifecycle != Cockpit) {
                    continue;
                }
                const bool applies = cockpit_group || g == "Nebula background" || g == "Style" || g == "Geometry" || g == "Energy cloud" || g == "Pink cloud" || g == "Lifecycle" || g == "Particles" || (g == "Simple swirl") == simple;
                if (!applies) {
                    continue;
                }
                if (std::string(group) != q.group) {
                    group = q.group;
                    open = ImGui::CollapsingHeader(group, ImGuiTreeNodeFlags_DefaultOpen);
                }
                if (!open) {
                    continue;
                }
                ImGui::PushID(q.name);
                const bool differs = !std::equal(q.value, q.value + (q.kind == Kind::Color ? 3 : 1), q.engine);
                if (differs) {
                    ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(1.0f, 0.8f, 0.3f, 1.0f));
                }
                switch (q.kind) {
                    case Kind::Float:
                        ImGui::SliderFloat(q.label, q.value, q.lo, q.hi, "%.3f");
                        break;
                    case Kind::Int: {
                        int v = static_cast<int>(std::lround(q.value[0]));
                        if (std::string(q.name) == "ec_subdiv") {
                            const int choices[] = {16, 32, 64, 128, 256};
                            int which = 0;
                            for (int c = 0; c < 5; ++c) {
                                if (choices[c] == SnapSubdivisions(q.value[0])) {
                                    which = c;
                                }
                            }
                            if (ImGui::Combo(q.label, &which, "16\0" "32\0" "64\0" "128\0" "256\0")) {
                                q.value[0] = static_cast<float>(choices[which]);
                            }
                        } else if (std::string(q.name) == "ec_mode") {
                            if (ImGui::Combo(q.label, &v, "Radial XY\0Perpendicular Z\0Combined XY and Z\0")) {
                                q.value[0] = static_cast<float>(v);
                            }
                        } else if (ImGui::SliderInt(q.label, &v, static_cast<int>(q.lo), static_cast<int>(q.hi))) {
                            q.value[0] = static_cast<float>(v);
                        }
                        break;
                    }
                    case Kind::Color:
                        ImGui::ColorEdit3(q.label, q.value);
                        ImGui::SameLine();
                        ImGui::TextDisabled("%s", Hex(q.value).c_str());
                        break;
                }
                if (differs) {
                    ImGui::PopStyleColor();
                }
                if (*q.help && ImGui::IsItemHovered()) {
                    ImGui::SetTooltip("%s", q.help);
                }
                if (differs) {
                    ImGui::SameLine();
                    if (ImGui::SmallButton("reset")) {
                        std::copy(q.engine, q.engine + 3, q.value);
                    }
                }
                ImGui::PopID();
            }

            ImGui::Separator();
            ImGui::TextDisabled("Settings in orange differ from the engine's.");
            if (ImGui::Button("Save")) {
                Save(params);
                status = "Saved " + kParamsPath;
            }
            ImGui::SameLine();
            if (ImGui::Button("Reload saved")) {
                Load(params);
                status = "Loaded " + kParamsPath;
            }
            ImGui::SameLine();
            if (ImGui::Button("Reset all to engine")) {
                for (Param &q : params) {
                    std::copy(q.engine, q.engine + 3, q.value);
                }
            }
            if (!status.empty()) {
                ImGui::TextWrapped("%s", status.c_str());
            }
            ImGui::TextWrapped("%s", shader_log.c_str());
            ImGui::TextWrapped("%s", tunnel_log.c_str());
            ImGui::TextWrapped("%s", pink_log.c_str());
            ImGui::TextWrapped("%s", energy_log.c_str());
            ImGui::TextWrapped("%s", warp_log.c_str());
            ImGui::End();
        }
        ImGui::Render();
        ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
        SDL_GL_SwapWindow(window);
    }

    Save(params);
    glDeleteBuffers(1, &cone_vbo);
    glDeleteVertexArrays(1, &cone_vao);
    glDeleteBuffers(1, &vbo);
    glDeleteVertexArrays(1, &vao);
    ImGui_ImplOpenGL3_Shutdown();
    ImGui_ImplSDL3_Shutdown();
    ImGui::DestroyContext();
    SDL_GL_DestroyContext(context);
    SDL_DestroyWindow(window);
    SDL_Quit();
    return 0;
}

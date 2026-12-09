/* Procedural per-system sky, based on tools/jump_vortex_viewer. */
#include <string>
#include "gl_globals.h"
#include "gl_renderer.h"
#include "gl_ffp_compat.h"
#include "gl_ffp_state.h"
#include "src/gfxlib.h"
#include "src/vs_logging.h"
namespace {
const char *vertex = R"GLSL(
uniform mat4 u_projection;
out vec3 v_ray;
void main() {
    vec2 corner = vec2(float((gl_VertexID << 1) & 2), float(gl_VertexID & 2)) * 2.0 - 1.0;
    v_ray = (inverse(u_projection) * vec4(corner, -1.0, 1.0)).xyz;
    gl_Position = vec4(corner, 0.0, 1.0);
}
)GLSL";
const char *fragment = R"GLSL(
in vec3 v_ray;
uniform float u_seed;
out vec4 frag_color;
// Star colours: the share of stars that are red and blue (the rest are white), and their colours
const float k_red_stars = 0.15;
const float k_blue_stars = 0.2;
const vec3 k_red_color = vec3(1.0, 0.22, 0.12);
const vec3 k_blue_color = vec3(0.25, 0.45, 1.0);
float hash3(vec3 p) { return fract(sin(dot(p, vec3(127.1, 311.7, 74.7))) * 43758.5453); }
float nebula_noise(vec3 p) {
    vec3 i = floor(p), f = fract(p); f = f*f*(3.0-2.0*f);
    return mix(mix(mix(hash3(i),hash3(i+vec3(1,0,0)),f.x),
                   mix(hash3(i+vec3(0,1,0)),hash3(i+vec3(1,1,0)),f.x),f.y),
               mix(mix(hash3(i+vec3(0,0,1)),hash3(i+vec3(1,0,1)),f.x),
                   mix(hash3(i+vec3(0,1,1)),hash3(i+vec3(1,1,1)),f.x),f.y),f.z);
}
float fbm(vec3 p) {
    float v=0.0, a=0.5;
    for (int i=0; i<5; ++i) { v+=a*nebula_noise(p); p=p*2.03+vec3(17.1,9.2,13.7); a*=0.5; }
    return v;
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
            vec3 tint = kind < k_red_stars ? k_red_color
                      : (kind < k_red_stars + k_blue_stars ? k_blue_color : white);
            result += tint * brightness * exp(-dist*dist / 0.026);
        }
    }
    return result;
}
void main() {
    vec3 d=normalize(v_ray); float seed=u_seed;
    vec3 off=vec3(seed*0.173,seed*0.097,seed*0.137);
    vec3 p=d*2.6+off;
    vec3 warp=vec3(fbm(p+13.1),fbm(p+29.3),fbm(p+47.7))-0.5;
    float cloud=fbm(p+warp*1.8);
    float detail=fbm(p*2.7+warp*2.0+19.2);
    float dust=fbm(p*1.2+71.0);
    float structure=pow(smoothstep(0.27,0.68,cloud),1.8)*(0.35+0.8*detail);
    structure*=mix(0.25,1.0,smoothstep(0.30,0.65,dust));
    structure += 0.45 * pow(smoothstep(0.42, 0.72, detail), 2.0) * smoothstep(0.3, 0.65, cloud);
    vec3 tint=mix(vec3(0.06,0.12,0.32),vec3(0.28,0.09,0.43),smoothstep(0.35,0.65,fbm(p*0.7+43.0)));
    vec3 color=vec3(0.001,0.001,0.003)+tint*structure*0.45;
    float cluster=smoothstep(0.38,0.7,fbm(d*7.0+off+93.0));
    color += stars(d, 420.0, 0.6*(0.08+0.16*cluster), seed, vec3(1.0))*0.55;
    color += stars(d, 145.0, 0.6*0.045, seed+7.0, vec3(1.0))*0.9;
    frag_color=vec4(color,1);
}
)GLSL";
GLuint program = 0, vao = 0;
GLint projection = -1, seed_location = -1;
bool tried = false;
bool EnsureProgram() {
    if (tried) return program != 0;
    tried = true;
    const std::string version = vsgl::CurrentProfile().GLSLVersionDirective() + "\n";
    program = vsgl::BuildProgram(version + vertex, version + fragment, "procedural nebula");
    if (!program) { VS_LOG(error, "Procedural nebula shader failed; using system skybox"); return false; }
    projection = (*glGetUniformLocation_p)(program, "u_projection");
    seed_location = (*glGetUniformLocation_p)(program, "u_seed");
    (*glGenVertexArrays_p)(1, &vao);
    return true;
}
}
bool GFXDrawProceduralNebula(float seed) {
    if (!EnsureProgram()) return false;
    const bool depth = glIsEnabled(GL_DEPTH_TEST) == GL_TRUE;
    const bool cull = glIsEnabled(GL_CULL_FACE) == GL_TRUE;
    GLboolean write = GL_TRUE; glGetBooleanv(GL_DEPTH_WRITEMASK, &write);
    GFXPushBlendMode();
    GFXBlendMode(ONE, ZERO);
    GFXDisable(DEPTHTEST); GFXDisable(DEPTHWRITE); GFXDisable(CULLFACE);
    vsgl::BindProgram(program);
    (*glBindVertexArray_p)(vao);
    (*glUniformMatrix4fv_p)(projection, 1, GL_FALSE, vsglState().Projection().m);
    (*glUniform1f_p)(seed_location, seed);
    glDrawArrays(GL_TRIANGLES, 0, 3);
    vsgl::BindStreamVertexArray();
    if (depth) GFXEnable(DEPTHTEST);
    if (write) GFXEnable(DEPTHWRITE);
    if (cull) GFXEnable(CULLFACE);
    GFXPopBlendMode();
    return true;
}

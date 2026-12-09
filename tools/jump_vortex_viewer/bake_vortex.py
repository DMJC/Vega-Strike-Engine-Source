# Usage: python3 bake_vortex.py <viewer dir> <engine gl_jump_vortex.cpp>
# Bakes the viewer's vortex.frag, with its settings as constants, into kFragmentBody in
# engine/src/gldrv/gl_jump_vortex.cpp, and the energy cloud's warp_cloud.vert into
# kCloudVertexBody. Prints the timeline's settings for gfx/jump_vortex.cpp.
import re, sys
viewer, target = sys.argv[1], sys.argv[2]
params = {}
for line in open(viewer + '/vortex_params.txt'):
    k, *v = line.split()
    params[k] = [float(x) for x in v]
# Defaults from main.cpp for anything the params file lacks
main = open(viewer + '/main.cpp').read()
for m in re.finditer(r'\{"[^"]+", "(\w+)", "[^"]*", (F|I|C), \{\}, (V1\(([-\d.f]+)\)|\{([-\d., f]+)\})', main):
    name = m.group(1)
    if name in params:
        continue
    if m.group(4):
        params[name] = [float(m.group(4).rstrip('f'))]
    else:
        params[name] = [float(x.strip().rstrip('f')) for x in m.group(5).split(',')]
if round(params['style'][0]) != 0:
    sys.exit('The engine draws the layered style only: set Style to 0 before baking')

def fmt(x):
    s = repr(round(x, 6))
    return s if ('.' in s or 'e' in s) else s + '.0'

def bake(src, runtime, dropped=()):
    out = []
    consts = []
    for line in src.split('\n'):
        m = re.match(r'uniform (float|int|vec3) u_(\w+);(.*)', line)
        if m and m.group(2) in dropped:
            continue
        if m and m.group(2) not in runtime:
            t, n, c = m.groups()
            v = params[n]
            val = str(int(round(v[0]))) if t == 'int' else (
                f'vec3({fmt(v[0])}, {fmt(v[1])}, {fmt(v[2])})' if t == 'vec3' else fmt(v[0]))
            out.append(f'const {t} k_{n} = {val};{c}')
            consts.append(n)
        else:
            out.append(line)
    src = '\n'.join(out)
    for n in consts:
        src = re.sub(r'\bu_' + n + r'\b', 'k_' + n, src)
    src = src.replace('#version 330 core\n', '')
    left = set(re.findall(r'\bu_(\w+)', src)) - set(runtime)
    assert not left, left
    return src

def cut(src, old, new=''):
    assert src.count(old) == 1, old[:80]
    return src.replace(old, new)

# ---- the vortex: cone, core and picture
src = open(viewer + '/vortex.frag').read()
# The engine draws the layered style only: drop the simple swirl
start = src.index('// ChatGPT\'s suggestion')
end = src.index('float particle_hash')
src = src[:start] + src[end:]
src = cut(src, '        if (u_style == 1) discard;\n')
src = cut(src, '''    if (u_style == 1) {
        frag_color = vec4((simple_swirl(uv) + vec3(particle_field(uv))) * u_intensity, 1.0);
        return;
    }
''')
dropped = {'style'} | {n for n in params if n.startswith('s_')}
src = bake(src, {'noise', 'time', 'intensity', 'seed', 'layer', 'pink_tex', 'pink_angle'}, dropped)
src = re.sub(r'\A(//.*\n)+', '// Baked from tools/jump_vortex_viewer (bake_vortex.py): its vortex.frag with the\n'
             '// settings in its vortex_params.txt made constants. Change the look in the viewer, then bake again.\n', src)
src = src.replace('uniform float u_time;       // seconds since the vortex opened',
                  'uniform float u_time;       // the vortex\'s animation clock (runs backwards while it collapses, if set)')
src = src.replace('3 pink cloud picture (the energy cloud is warp_cloud.*)', '3 pink cloud picture')
src = src.replace('uniform sampler2D u_pink_tex;   // pink_cloud.png', 'uniform sampler2D u_pink_tex;   // jump_pink_cloud.png')
vortex = src

# ---- the energy cloud's ripple
src = open(viewer + '/warp_cloud.vert').read()
src = cut(src, 'uniform mat4 u_mvp;\n', '''uniform mat4 u_projection;
uniform vec3 u_center;          // centre of the vortex's mouth, relative to the camera, metres
uniform vec3 u_right;           // the mouth's axes, scaled to the cloud's half-width and half-height
uniform vec3 u_up;
uniform vec3 u_forward;         // unit, along the cone
uniform float u_scale;          // GFX_SCALE
''')
src = cut(src, 'uniform vec2 u_scale;           // half-size of the quad in model units (x, y), for the picture\'s aspect\n')
src = cut(src, '    gl_Position = u_mvp * vec4(position.xy * u_scale, position.z, 1.0);',
          '''    // The ripple's z is in the quad's half-widths, towards the viewer as in the viewer (forward points away)
    vec3 world = u_center + u_right * position.x + u_up * position.y - u_forward * (position.z * length(u_right));
    gl_Position = u_projection * vec4(world * u_scale, 1.0);''')
mode = round(params['ec_mode'][0])
params['ec_decay_end'] = [min(params['ec_decay_end'][0], 1.0)]
names = {'travel', 'wavelength', 'packet', 'z_amp', 'attack_end', 'decay_start', 'decay_end', 'damping',
         'edge_start', 'edge_end'}
for n in names:
    src = re.sub(r'\bu_' + n + r'\b', 'u_ec_' + n, src)
src = src.replace('uniform int u_mode;', 'uniform int u_ec_mode;').replace('u_mode', 'u_ec_mode')
src = bake(src, {'projection', 'center', 'right', 'up', 'forward', 'scale', 'progress', 'deform', 'radial_amp'})
src = re.sub(r'\A(//.*\n)+', '// Baked from tools/jump_vortex_viewer (bake_vortex.py): its warp_cloud.vert with the\n'
             '// settings in its vortex_params.txt made constants. The radial amplitude stays a uniform:\n'
             '// the CPU limits it so the mesh never folds.\n', src)
cloud_vertex = src
cloud_fragment = cut(open(viewer + '/warp_cloud.frag').read(), '''    if (u_wireframe == 1) {
        frag_color = vec4(0.15, 0.75, 0.35, 1.0);
        return;
    }
''')
cloud_fragment = cut(cloud_fragment, 'uniform int u_wireframe;        // 1: flat colour, for the wireframe pass\n')
cloud_fragment = cloud_fragment.replace('#version 330 core\n', '')

cpp = open(target).read()
def splice(cpp, name, body):
    head = f'const char *const {name} = R"GLSL(\n'
    a = cpp.index(head) + len(head)
    b = cpp.index(')GLSL";', a)
    return cpp[:a] + body.rstrip('\n') + '\n' + cpp[b:]
cpp = splice(cpp, 'kFragmentBody', vortex)
cpp = splice(cpp, 'kCloudVertexBody', cloud_vertex)
cpp = splice(cpp, 'kCloudFragmentBody', cloud_fragment)
open(target, 'w').write(cpp)

for n in ('cloud_lead', 'fade_in', 'fade_out', 'cone_depth', 'arms_size', 'core_scale', 'cloud_size',
          'ec_duration', 'ec_fade_in', 'ec_max_opacity', 'ec_radial_amp', 'ec_mode', 'ec_subdiv',
          'ec_travel', 'ec_wavelength', 'ec_packet', 'ec_attack_end', 'ec_decay_start', 'ec_decay_end',
          'ec_damping', 'ec_edge_start', 'ec_edge_end',
          'collapse_reverse', 'collapse_turnaround',
          'pink_gain', 'pink_delay', 'pink_fade_in', 'pink_spin', 'pink_spin_reverse', 'pink_reverse',
          'pink_turnaround', 'pink_start', 'pink_peak', 'pink_end', 'pink_expand', 'pink_contract', 'pink_scale'):
    print(n, params[n][0])

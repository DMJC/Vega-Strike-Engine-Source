# Usage: python3 bake_tunnel.py <viewer dir> <out.glsl>
# Writes tunnel.frag with its settings as constants, for kTunnelFragmentBody in
# engine/src/gldrv/gl_jump_vortex.cpp, and prints the timings for gfx/jump_tunnel.cpp.
# Bake the viewer's tunnel.frag into engine GLSL: its settings become constants
import re, sys
viewer = sys.argv[1]
src = open(viewer + '/tunnel.frag').read()
params = {}
for line in open(viewer + '/vortex_params.txt'):
    k, *v = line.split()
    params[k] = [float(x) for x in v]
# Defaults from main.cpp for anything the params file lacks
main = open(viewer + '/main.cpp').read()
for m in re.finditer(r'\{"[^"]+", "(\w+)", "[^"]*", (F|I|C), \{\}, (V1\(([-\d.f]+)\)|HEX\(0x([0-9A-Fa-f]{6})\))', main):
    name = m.group(1)
    if name in params:
        continue
    if m.group(5):
        h = int(m.group(5), 16)
        params[name] = [((h >> 16) & 255) / 255, ((h >> 8) & 255) / 255, (h & 255) / 255]
    else:
        params[name] = [float(m.group(4).rstrip('f'))]
params['ex_reveal'] = [1]   # the game always opens onto the real sky
runtime = {'resolution', 'noise', 'seed', 't', 'white', 'tunnel', 'exit', 'dest', 'streaks'}
def fmt(x):
    s = repr(round(x, 6))
    return s if ('.' in s or 'e' in s) else s + '.0'
out = []; consts = []
for line in src.split('\n'):
    m = re.match(r'uniform (float|int|vec3) u_(\w+);(.*)', line)
    if m and m.group(2) not in runtime:
        t, n, c = m.groups()
        v = params[n]
        val = str(int(round(v[0]))) if t == 'int' else (f'vec3({fmt(v[0])}, {fmt(v[1])}, {fmt(v[2])})' if t == 'vec3' else fmt(v[0]))
        out.append(f'const {t} k_{n} = {val};{c}')
        consts.append(n)
    else:
        out.append(line)
src = '\n'.join(out)
for n in consts:
    src = re.sub(r'\bu_' + n + r'\b', 'k_' + n, src)
src = src.replace('#version 330 core\n', '')
src = re.sub(r'\A(//.*\n)+', '// Baked from tools/jump_vortex_viewer: its tunnel.frag with the settings in its\n// vortex_params.txt made constants. Change the look in the viewer, then bake again.\n', src)
# In the game the tunnel is fixed to the ship's heading, not to the screen: each pixel's
# place in it comes from its view direction, so in VR both eyes see the same tunnel,
# far away, and it stays put when the pilot turns their head
src = src.replace('in vec2 v_pos;                  // -1..1 across the screen\n',
    'in vec3 v_ray;                  // view direction, unnormalised, camera-relative world space\n'
    'uniform vec3 u_right;           // the ship camera\'s axes\n'
    'uniform vec3 u_up;\n'
    'uniform vec3 u_forward;\n'
    'uniform float u_tan_half;       // tan of half the monitor\'s vertical field of view\n', 1)
assert 'v_ray' in src
before = src
src = src.replace('    vec2 p = v_pos * vec2(aspect, 1.0);\n',
    '    // Where this pixel looks, in screen half-heights on the monitor (as v_pos * (aspect, 1) there)\n'
    '    vec3 local = vec3(dot(v_ray, u_right), dot(v_ray, u_up), dot(v_ray, u_forward));\n'
    '    vec2 p = local.xy / (max(local.z, 1e-4 * length(local)) * u_tan_half);\n', 1)
assert src != before
runtime |= {'right', 'up', 'forward', 'tan_half'}
left = set(re.findall(r'\bu_(\w+)', src)) - runtime
assert not left, left
open(sys.argv[2], 'w').write(src)
# Timeline constants for gfx/jump_tunnel.cpp
for n in ('tj_white_start', 'tj_white_in', 'tj_white_hold', 'tj_white_out', 'tj_exit_start', 'tj_exit_time', 'tj_streak_fade'):
    print(n, params[n][0])

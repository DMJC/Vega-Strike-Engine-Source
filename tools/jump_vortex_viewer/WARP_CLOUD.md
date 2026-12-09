# Energy cloud warp (jump vortex viewer)

The jump effect's energy cloud is the supplied picture (`Glowing Magenta Blue
Energy Cloud.png`) mapped onto a finely subdivided quad. Concentric ripples are
made only by moving that quad's vertices; nothing else is drawn over the picture.

## Source files

| File | What it holds |
|---|---|
| `warp_cloud.vert` | The displacement: a travelling, Gaussian-enveloped radial wave, applied in the vertex shader |
| `warp_cloud.frag` | The picture, unlit, at the current opacity (and a flat colour for the wireframe pass) |
| `main.cpp` | Mesh building (`BuildWarpMesh`), the fold guard (`WarpDisplacement`, `FoldSafeAmplitude`), timing, drawing and the panel |
| `CMakeLists.txt` | `ENERGY_CLOUD_PATH`: where the picture is read from (reloaded whenever it changes) |

Both shader files reload whenever they change on disk.

## Mesh

A grid of N x N cells (N = 16, 32, 64, 128 or 256; 128 by default: 16,641
vertices, 32,768 triangles) over -1..1 in x and y, z = 0, centred on the origin.
Each vertex keeps its original position and a texture coordinate covering the
whole picture (u = x/2 + 1/2, v = 1/2 - y/2). Vertex and index buffers are built
once and rebuilt only when N changes. Indices are 16-bit up to 65,536 vertices
(N <= 128) and 32-bit above. The quad's height is scaled by the picture's
aspect ratio after displacement.

## Displacement

For each vertex, from its *original* position p (never accumulated between frames)
at animation progress t in 0..1:

    r        = |p|,  direction = p / r
    d        = r - t * travel                        distance from the packet's centre
    wave     = sin(2 pi d / wavelength)
    envelope = exp(-(d / packet)^2 / 2)               Gaussian packet, sigma = packet
    temporal = smoothstep(0, attack_end, t)
             * (1 - smoothstep(decay_start, decay_end, t))
             * exp(-damping * t)
    centre   = smoothstep(0, 0.05, r)                 no instability at the centre
    edge     = 1 - smoothstep(edge_start, edge_end, max(|x|, |y|))   border held still
    D        = wave * envelope * temporal * centre * edge

    radial XY:      p.xy += direction * D * radial_amplitude
    perpendicular:  p.z  += D * z_amplitude

Displacement modes: XY only (default), Z only, or both. At t = 0 the attack term
is 0 and at t = 1 (decay end clamped to at most 1) the decay term is 0, so the
mesh is exactly flat at both ends. Outside 0 < t < 1 the vertex shader skips the
displacement altogether and draws the flat mesh.

### Fold guard

Each frame, while the ripple runs, the CPU evaluates the same D along five rays
from the centre (0 to 45 degrees; the field is symmetric beyond that) at 2,048
steps each. It lowers the radial amplitude until every point's new radius,
r + A D(r), still increases with r (keeping at least a tenth of its original
spacing) and stays outside the centre. No triangle can then invert or overlap in
the plane. The panel shows the amplitude in use and says when the guard is
limiting it.

Z displacement is not guarded: seen head-on in perspective it pushes rings of
the mesh over one another on screen. See "Tuning" below.

## Opacity

Opacity is separate from the deformation:

    opacity = smoothstep(0, 1, clamp(elapsed / fade_in, 0, 1)) * maximum_opacity

It starts fully transparent and stays at its maximum once the ripple is done.
Drawing is additive (ONE, ONE), like the rest of the jump effect, so the output
is texture.rgb * texture.alpha * opacity. The opacity is applied once and the
picture's own alpha is kept. Depth writes are off. The viewer has no depth
buffer to test against; in the engine the cloud must be depth tested.
Everything runs on elapsed time, so it is frame-rate independent. In the jump's
lifecycle, the whole effect (cloud included) still fades out at its very end.

## Parameters (panel: "Energy cloud")

| Setting | Key | Start |
|---|---|---:|
| Mesh subdivisions | `ec_subdiv` | 128 |
| Displacement (XY / Z / both) | `ec_mode` | XY |
| Ripple duration (s) | `ec_duration` | 2.0 |
| Fade in (s) | `ec_fade_in` | 2.0 |
| Maximum opacity | `ec_max_opacity` | 1.0 |
| Wave travel | `ec_travel` | 1.4 |
| Wavelength | `ec_wavelength` | 0.14 |
| Packet width (sigma) | `ec_packet` | 0.16 |
| Radial amplitude | `ec_radial_amp` | 0.018 |
| Z amplitude | `ec_z_amp` | 0.0 |
| Deformation attack end | `ec_attack_end` | 0.15 |
| Decay start / end | `ec_decay_start`, `ec_decay_end` | 0.55 / 1.0 |
| Extra damping | `ec_damping` | 0 |
| Edge hold start / end | `ec_edge_start`, `ec_edge_end` | 0.80 / 1.0 |
| Size (quad half-width, x vortex size) | `cloud_size` | 0.75 |
| Cone appears after (s) | `cloud_lead` | 0.3 |

Spatial values are relative to the -1..1 quad.

## Debug controls (panel: "Energy cloud debug")

- Show only the energy cloud.
- Scrub: hold the ripple at a chosen progress, 0 to 100%.
- Wireframe (shows that the rings come from the moving mesh) and Texture on/off.
- Presets: "Spec starting values", "Strongest fold-free" (XY, amplitude 0.1
  limited by the guard, wavelength 0.22, packet 0.2) and "Reference look" (the
  same, plus Z amplitude 0.15).

Playback, pause (Space), restart (R) and time speed are in the View section.
Settings are saved with the rest in `vortex_params.txt`.

Command line, for testing: `--snap SECONDS` saves a frame and quits;
`--solo` draws only the cloud; `--scrub P` holds the ripple at progress P;
`--wire` adds the wireframe.

## Tuning

The picture is soft, so compressing and stretching it radially changes it only
where it has an edge, and the fold guard caps the push at about 0.14 of a
wavelength. At the starting values the rings are faint. "Strongest fold-free"
makes them as clear as XY displacement can without folding.

The reference frames' bright, sharp blue rings appear with XY and Z
displacement under perspective ("Reference look"). Those rings are bright
because rings of the mesh overlap on screen and the overlaps add up. That is the
overlap the specification asks to avoid, so it is offered as a preset, not the
default.

## Not tested

- Inside the engine: `bake_vortex.py` bakes it into `engine/src/gldrv/gl_jump_vortex.cpp`
  (a fixed 128-cell mesh; the fold guard runs once at startup over 129 points of
  the ripple), drawing the data set's `textures/jump_energy_cloud.png`. It builds,
  but has not been seen in the game.
- Depth testing against other objects: the viewer has none.
- Frame-rate independence was checked by reasoning (everything is driven by
  elapsed time), not measured at different frame rates.

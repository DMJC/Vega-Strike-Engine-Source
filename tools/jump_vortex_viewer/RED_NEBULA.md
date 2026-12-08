# The red nebula (removed)

The cockpit jump (`tunnel.frag`) used to open onto a dark red-brown nebula: it
showed through the tunnel's opening as the exit began, then covered the whole
screen once the tunnel had gone. It was removed on 2026-12-08; the exit now opens
onto black sky with stars. This is how it was made, so it can be put back.

## Inputs

| Input | What it is |
|---|---|
| `p` | The pixel's position, with the screen's centre at (0, 0) and its half-height 1 (x is scaled by the aspect ratio, so the screen spans -aspect..aspect by -1..1) |
| `rho` | `length(p)`: distance from the screen's centre |
| `u_noise` | The viewer's 256 x 256 tileable fBm noise texture (six octaves of value noise, stretched to 0..1, repeating) |
| `u_seed` | The vortex's seed, (s, fract(7.31 s)): moves the clouds so each jump differs |
| `u_ex_sky` | Sky colour, `#3A120E` (0.227, 0.071, 0.055) |
| `u_ex_glow` | Colour of the brighter middle, `#8A2A1A` (0.541, 0.165, 0.102) |

## The sky

Two noise samples at different scales are multiplied, which leaves broad, soft,
patchy clouds with plenty of dark between them:

```glsl
float n = noise(p * 0.22 + u_seed + vec2(0.31, 0.17))   // large clouds: the noise repeats every ~2.3 screen heights
        * noise(p * 0.55 + u_seed.yx);                   // smaller lumps that break them up
```

Measured over 20 seeds, the product runs from 0 to about 0.95, with a median of
0.27 and nine values in ten between 0.08 and 0.57. It scales the sky colour from
0.45 times (where it is 0) to about 2 times (at its brightest), and a soft red
glow is added in the middle, a Gaussian that falls to 1/e at a radius of about
0.77 of the screen's half-height:

```glsl
vec3 sky = u_ex_sky * (0.45 + 1.6 * n)
         + u_ex_glow * exp(-rho * rho / 0.6) * 0.6;
```

So away from the middle the sky runs from about (0.10, 0.03, 0.02) in the
darkest gaps, through (0.20, 0.06, 0.05) typically, to (0.31, 0.10, 0.07) in the
brighter clouds and (0.45, 0.14, 0.11) at the very brightest; the glow adds up
to (0.32, 0.10, 0.06) at the centre of the screen.

## How it was used

- `destination()` returned the sky with the stars added (the stars are
  still there; see below).
- Behind everything, covering the screen by `u_dest` (0 until the exit is half
  open, rising to 1 as it finishes, then staying at 1):
  `color = sky * u_dest; alpha = u_dest;`
- Inside the tunnel's opening, replacing the white as the exit opened:
  `opening = mix(white, sky, smoothstep(0.0, 0.35, u_exit));`
- The tunnel walls dull towards `u_ex_wall_tint` (`#8A6A60`, a brownish grey)
  as the exit opens. That was chosen to suit the nebula, and is still there.

The panel's **Tunnel exit** group had two colour pickers for it: **Destination
sky** (`ex_sky`) and **Sky's middle** (`ex_glow`).

## To put it back

In `tunnel.frag`, declare the two colours again

```glsl
uniform vec3 u_ex_sky;          // the destination's dark red sky
uniform vec3 u_ex_glow;         // its brighter middle
```

and in `destination()`, start from the nebula instead of black:

```glsl
float n = noise(p * 0.22 + u_seed + vec2(0.31, 0.17)) * noise(p * 0.55 + u_seed.yx);
vec3 sky = u_ex_sky * (0.45 + 1.6 * n) + u_ex_glow * exp(-rho * rho / 0.6) * 0.6;
```

In `main.cpp`, add the two settings back to the **Tunnel exit** group in `MakeParams()`:

```cpp
{"Tunnel exit", "ex_sky", "Destination sky", C, {}, HEX(0x3A120E), 0, 1, ""},
{"Tunnel exit", "ex_glow", "Sky's middle", C, {}, HEX(0x8A2A1A), 0, 1, ""},
```

## The stars (kept)

For reference, since they were drawn over the nebula: the screen is divided
into 7 x 7-pixel cells; a cell holds a star if its hash is above 0.965 (about
one cell in 29). The star sits at a random point in the cell, is a Gaussian
dot (falling to 1/e at about 0.84 pixels), slightly warm white (1.0, 0.92, 0.88),
and its brightness rises with how far its hash is above the threshold, times
`u_ex_stars`.

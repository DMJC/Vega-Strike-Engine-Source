/*
 * planet_clouds.h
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
#ifndef VEGA_STRIKE_ENGINE_GFX_PLANET_CLOUDS_H
#define VEGA_STRIKE_ENGINE_GFX_PLANET_CLOUDS_H

#include <string>

#include "src/gfxlib_struct.h"
#include "gfx_generic/vec.h"

class Matrix;

/**
 * Procedural cloud layers round planets, styled per planet type from the
 * data set's planet_clouds.json (same layout as planet_halos.json):
 *
 *   {
 *     "enabled": true,
 *     "defaults": { "coverage": 0.45, "scale": 7, ... },
 *     "types":   { "agricultural": { "coverage": 0.5 }, ... },
 *     "planets": { "New_Detroit": { "color": [0.7, 0.62, 0.5] } }
 *   }
 *
 * A planet's type is its texture's name ("planets/agricultural.png" ->
 * "agricultural"). "planets" entries (by planet name) win over "types";
 * a "*" type applies to every other planet. Any entry may be false to give
 * no clouds. Fields an entry leaves out come from "defaults":
 *   color      [r, g, b], 0..1: the clouds in full sunlight
 *   underglow  [r, g, b]: light from the cities below, on the night side
 *   coverage   how much of the sky is cloud, 0..1
 *   opacity    how opaque the thickest cloud is, 0..1
 *   softness   edges, 0 (crisp cumulus) .. 1 (hazy smog)
 *   scale      size of the weather: roughly how many cloud systems fit round
 *              the equator (small: continents of cloud, large: fine puffs)
 *   detail     noise octaves, 1..8 (more: finer, ragged edges)
 *   bands      0..1: stretches clouds east-west into streaks and bands
 *   swirl      0..1: twists clouds into storm spirals
 *   altitude   height of the cloud base above the surface, as a fraction of the radius
 *   thickness  depth of the cloud layer (base to tops), as a fraction of the radius
 *   drift      how fast the layer turns round the planet, degrees per minute
 *   evolve     how fast the clouds change shape (0: frozen)
 *   night      brightness of the unlit side, 0..1
 * Each planet's clouds are its own (seeded by its name), so planets of one
 * type do not share a sky.
 */
namespace PlanetClouds {

struct Style {
    GFXColor color{1.0f, 1.0f, 1.0f, 1.0f};
    GFXColor underglow{0.0f, 0.0f, 0.0f, 1.0f};
    float coverage = 0.45f;
    float opacity = 0.9f;
    float softness = 0.3f;
    float scale = 7.0f;
    int detail = 5;
    float bands = 0.2f;
    float swirl = 0.3f;
    float altitude = 0.004f;
    float thickness = 0.005f;
    float drift = 1.0f;
    float evolve = 0.05f;
    float night = 0.02f;
};

/// The style for a planet, by its name and then its type; nullptr for no clouds
const Style *StyleFor(const std::string &planet_name, const std::string &type);

/// Drops clouds queued but not drawn (a pass that did not run); call at the start of a frame
void BeginFrame();

/// Queues a planet's clouds for this frame (call when the planet is drawn).
/// `orientation` is the planet's transformation, so the clouds turn with it;
/// `seed` makes each planet's clouds its own.
void Queue(const QVector &position, float radius, const Matrix &orientation, const Style *style, unsigned seed);

/// Draws the clouds of planets drawn in the far pass (before their halos)
void DrawFar();

/// Draws the clouds of planets drawn in the near pass (before their halos)
void DrawNear();

/// A stable seed from a planet's name
unsigned SeedFor(const std::string &planet_name);

} // namespace PlanetClouds

#endif //VEGA_STRIKE_ENGINE_GFX_PLANET_CLOUDS_H

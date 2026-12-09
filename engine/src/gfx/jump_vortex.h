/*
 * jump_vortex.h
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
#ifndef VEGA_STRIKE_ENGINE_GFX_JUMP_VORTEX_H
#define VEGA_STRIKE_ENGINE_GFX_JUMP_VORTEX_H

#include <string>
#include <vector>

#include "gfx_generic/vec.h"

/**
 * The jump drive's portal, drawn procedurally (see gldrv/gl_jump_vortex.cpp)
 * instead of as a sprite animation. A data set picks it by naming "vortex"
 * as graphics.jump_gate in config.json.
 *
 * Its mouth lies in the plane of its orientation's p and q axes and its cone
 * recedes along r, the way a departing ship is flying. It offers the calls
 * the jump code makes on the animations it stands in for.
 *
 * Its timeline, tuned in tools/jump_vortex_viewer:
 *  - the jump_energy_cloud.png picture fades in across the mouth, rippling once;
 *  - a moment later the cone and its white core appear;
 *  - later still the jump_pink_cloud.png picture appears, spinning, grows,
 *    then contracts to nothing;
 *  - once the jump is made (or the ship has arrived), everything fades out,
 *    and the cone's swirl slows and runs backwards as it collapses.
 */
class JumpVortex {
public:
    /// The name a data set gives in place of an animation file
    static bool IsVortexName(const std::string &name);

    JumpVortex();

    void SetPosition(const QVector &position) {
        position_ = position;
    }
    QVector Position() const {
        return position_;
    }
    void SetOrientation(const Vector &p, const Vector &q, const Vector &r);
    /// The cone's mouth: half-width and half-height, metres. It grows and shrinks with the jump.
    void SetDimensions(float width, float height) {
        width_ = width;
        height_ = height;
    }
    void GetDimensions(float &width, float &height) const {
        width = width_;
        height = height_;
    }
    /// The cone's full radius: the energy cloud and the picture are sized from it
    void SetFullSize(float radius) {
        full_ = radius;
    }

    /// The jump is made (or the ship has arrived): fade out from now on
    void BeginFading();
    /// Faded out, and may be deleted
    bool Done() const;
    /// Seconds after it opens that the cone appears
    static double ConeDelay();
    /// The cone has appeared (before that only the energy cloud shows, and the cone keeps its size)
    bool ConeShowing() const;
    /// The cone's animation clock at `now`: seconds since it appeared, running backwards
    /// once it starts to collapse
    double ConeTime(double now) const;

    /// Draws these, now, with the current camera
    static void DrawAll(const std::vector<const JumpVortex *> &vortices);

private:
    QVector position_;
    Vector p_{1, 0, 0};
    Vector q_{0, 1, 0};
    Vector r_{0, 0, 1};
    float width_ = 0;
    float height_ = 0;
    float full_ = 0;
    double born_;
    double fading_since_ = -1;
    float seed_;
};

#endif //VEGA_STRIKE_ENGINE_GFX_JUMP_VORTEX_H

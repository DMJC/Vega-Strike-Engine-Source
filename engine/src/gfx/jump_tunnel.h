/*
 * jump_tunnel.h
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
#ifndef VEGA_STRIKE_ENGINE_GFX_JUMP_TUNNEL_H
#define VEGA_STRIKE_ENGINE_GFX_JUMP_TUNNEL_H

/**
 * The pilot's view of their own jump, over the whole screen: as the jump drive
 * fires the screen whites out; once the ship is in the new system the white
 * clears to a tunnel of rolling cloud rushing past round a white-hot opening,
 * with speed lines; then the opening widens past the screen onto the new
 * system's sky, and the speed lines run on and fade.
 *
 * The look and timings were tuned in tools/jump_vortex_viewer ("Cockpit jump").
 * Shown only when the data set's jump effect is the procedural vortex.
 */
class JumpTunnel {
public:
    /// The player's ship has begun to jump; it will go `delay` seconds from now
    static void Begin(double delay);
    /// The player's ship is in the new system
    static void Arrive();
    /// Draws it over everything drawn so far, if a jump is under way
    static void Draw();
};

#endif //VEGA_STRIKE_ENGINE_GFX_JUMP_TUNNEL_H

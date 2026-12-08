/*
 * jump_tunnel.cpp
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
#include "gfx/jump_tunnel.h"

#include <algorithm>
#include <cmath>
#include <random>

#include "gfx/camera.h"
#include "src/universe.h"

#include "root_generic/lin_time.h"
#include "src/gfxlib.h"

namespace {

// From the viewer's "Cockpit timing" settings
constexpr double kWhiteIn = 0.25;       ///seconds the white-out takes to cover the screen
constexpr double kWhiteHold = 0.55;     ///seconds it stays, once the ship is through
constexpr double kWhiteOut = 0.5;       ///seconds it takes to clear, showing the tunnel
constexpr double kExitAfter = 2.4;      ///seconds from full white to the exit opening
constexpr double kExitTime = 0.75;      ///seconds the opening takes to widen past the screen
constexpr double kStreakFade = 0.7;     ///seconds the speed lines take to fade after that
constexpr double kWhiteEarly = 0.1;     ///starts the white-out this much early, so it is full before the cut
constexpr double kArrivalTimeout = 15.0;///gives up waiting for the ship to arrive after this

bool g_active = false;
double g_white_from = 0;                ///when the white-out begins
double g_arrived = -1;                  ///when the ship arrived, or -1
float g_seed = 0;

float Smooth(double x) {
    const double c = std::min(std::max(x, 0.0), 1.0);
    return static_cast<float>(c * c * (3.0 - 2.0 * c));
}

} // namespace

void JumpTunnel::Begin(double delay) {
    static std::mt19937 random{std::random_device{}()};
    g_active = true;
    g_white_from = realTime() + std::max(delay - kWhiteIn - kWhiteEarly, 0.0);
    g_arrived = -1;
    g_seed = std::uniform_real_distribution<float>(0.0f, 1.0f)(random);
}

void JumpTunnel::Arrive() {
    if (g_active && g_arrived < 0) {
        g_arrived = realTime();
    }
}

void JumpTunnel::Draw() {
    if (!g_active) {
        return;
    }
    const double now = realTime();
    if (g_arrived < 0 && now > g_white_from + kWhiteIn + kArrivalTimeout) {
        // The jump never finished (the ship was lost on the way): clear as if it had
        g_arrived = now;
    }
    GFXJumpTunnel tunnel;
    tunnel.seed = g_seed;
    // Fixed to the ship camera's heading, sized as on the monitor: in VR both eyes
    // see it in the same place, and it holds still when the pilot looks around
    Camera *camera = _Universe->AccessCamera();
    if (camera) {
        Vector p, q, r;
        camera->GetOrientation(p, q, r);
        tunnel.forward = r;
        tunnel.up = q;
        tunnel.right = q.Cross(-r);     // as the view matrix makes it (see GFXLookAt)
        Normalize(tunnel.right);
        tunnel.tan_half = std::tan(camera->GetZoom() * camera->GetFov() * 3.14159265f / 360.0f);
    }
    tunnel.time = static_cast<float>(std::max(now - g_white_from, 0.0));
    tunnel.white = Smooth((now - g_white_from) / kWhiteIn);
    if (g_arrived >= 0) {
        // Everything after counts from when the screen is fully white and the ship is through
        const double through = std::max(g_arrived, g_white_from + kWhiteIn);
        const double exit_end = through + kExitAfter + kExitTime;
        if (now >= exit_end + kStreakFade) {
            g_active = false;
            return;
        }
        tunnel.white *= 1.0f - Smooth((now - (through + kWhiteHold)) / kWhiteOut);
        tunnel.exit = static_cast<float>(std::min(std::max((now - (through + kExitAfter)) / kExitTime, 0.0), 1.0));
        if (now >= through) {
            tunnel.tunnel = 1.0f - Smooth((tunnel.exit - 0.6) / 0.4);
            tunnel.streaks = Smooth((now - through) / 0.3) * (1.0f - Smooth((now - exit_end) / kStreakFade));
        }
    }
    GFXDrawJumpTunnel(tunnel);
}

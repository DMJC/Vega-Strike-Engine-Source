/*
 * stereo_camera.cpp
 *
 * Vega Strike - Space Simulation, Combat and Trading
 * Copyright (C) 2001-2026 The Vega Strike Contributors:
 * Project creator: Daniel Horn
 * Original development team: As listed in the AUTHORS file
 * Current development team: Roy Falk, Benjamen R. Meyer, Stephen G. Tuggy
 *
 *
 * https://github.com/vegastrike/Vega-Strike-Engine-Source
 *
 * This file is part of Vega Strike.
 *
 * Vega Strike is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 2 of the License, or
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

#include "gfx/stereo_camera.h"

#include <cmath>

#include "src/gfxlib.h"
#include "root_generic/lin_time.h"

namespace {

const StereoCamera *g_active_eye = nullptr;
bool g_repeat_pass = false;
void (*g_hud_panel_begin)() = nullptr;
void (*g_hud_panel_end)() = nullptr;
bool g_hud_panel_open = false;

/// Rotates v by the unit quaternion q = (x, y, z, w)
void Rotate(const float q[4], const float v[3], float out[3]) {
    const float x = q[0], y = q[1], z = q[2], w = q[3];
    // t = 2 * cross(q.xyz, v); out = v + w * t + cross(q.xyz, t)
    const float tx = 2.0F * (y * v[2] - z * v[1]);
    const float ty = 2.0F * (z * v[0] - x * v[2]);
    const float tz = 2.0F * (x * v[1] - y * v[0]);
    out[0] = v[0] + w * tx + (y * tz - z * ty);
    out[1] = v[1] + w * ty + (z * tx - x * tz);
    out[2] = v[2] + w * tz + (x * ty - y * tx);
}

/// The camera's basis as the view matrix sees it (see GFXLookAt): x right,
/// y up, z backwards. Right is up x backwards, as LookAtHelper computes it.
struct Basis {
    Vector right, up, back;

    Basis(const Vector &forward, const Vector &up_vector) {
        back = -forward;
        up = up_vector;
        right = up.Cross(back);
        Normalize(right);
    }

    /// A vector given in the head's space (x right, y up, z back) in world terms
    Vector ToWorld(const float v[3]) const {
        return right * v[0] + up * v[1] + back * v[2];
    }
};

} // namespace

void StereoCamera::Begin(bool repeat_pass) const {
    g_active_eye = this;
    g_repeat_pass = repeat_pass;
    FreezeElapsedTime(repeat_pass);
}

void StereoCamera::End() {
    g_active_eye = nullptr;
    g_repeat_pass = false;
    FreezeElapsedTime(false);
}

const StereoCamera *StereoCamera::Active() {
    return g_active_eye;
}

bool StereoCamera::IsRepeatPass() {
    return g_repeat_pass;
}

void StereoCamera::SetHudPanelHandler(void (*begin)(), void (*end)()) {
    g_hud_panel_begin = begin;
    g_hud_panel_end = end;
}

void StereoCamera::BeginHudPanel() {
    if (g_active_eye && g_hud_panel_begin && !g_hud_panel_open) {
        g_hud_panel_open = true;
        g_hud_panel_begin();
    }
}

void StereoCamera::EndHudPanel() {
    if (g_hud_panel_open) {
        g_hud_panel_open = false;
        g_hud_panel_end();
    }
}

void StereoCamera::ApplyProjection(float znear, float zfar) const {
    GFXPerspectiveOffAxis(std::tan(angle_left), std::tan(angle_right),
            std::tan(angle_down), std::tan(angle_up), znear, zfar);
}

void StereoCamera::ApplyView(const QVector &camera_position, const Vector &forward, const Vector &up,
        bool centered) const {
    const Basis basis(forward, up);
    static const float kBack[3] = {0.0F, 0.0F, 1.0F};
    static const float kUp[3] = {0.0F, 1.0F, 0.0F};
    float eye_back[3];
    float eye_up[3];
    Rotate(orientation, kBack, eye_back);
    Rotate(orientation, kUp, eye_up);

    const Vector offset = basis.ToWorld(position) * world_scale;
    const QVector center = (centered ? QVector(0, 0, 0) : camera_position) + offset.Cast();
    GFXLookAt(basis.ToWorld(eye_back), center, basis.ToWorld(eye_up));
}

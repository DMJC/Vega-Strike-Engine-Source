/*
 * stereo_camera.h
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
#ifndef VEGA_STRIKE_ENGINE_GFX_STEREO_CAMERA_H
#define VEGA_STRIKE_ENGINE_GFX_STEREO_CAMERA_H

/**
 * Stereo sub-cameras.
 *
 * A Camera keeps aiming the way it always has: its position (Coord) and its
 * basis (P, Q, R) are set by the cockpit, the chase view, cutscenes and so
 * on, exactly as on a monitor. A StereoCamera is a sub-camera for one eye of
 * a headset. It does not move the Camera; it takes the Camera's finished
 * position and basis and adds, on top of them:
 *
 *  - the eye's position relative to where the head was when the view was
 *    centred (head movement plus half the eye separation),
 *  - the head's rotation, and
 *  - the eye's own lens frustum, which is off-centre.
 *
 * While an eye pass is active (StereoCamera::Begin ... End), Camera::UpdateGFX
 * hands the projection and view to the active StereoCamera instead of using
 * the monitor's symmetric frustum. Outside an eye pass nothing changes.
 *
 * Poses use OpenXR's conventions (x right, y up, z backwards, metres), so a
 * headset's view can be copied in directly, but nothing here depends on
 * OpenXR.
 */

#include "gfx_generic/vec.h"

class StereoCamera {
public:
    /// Lens angles in radians from the view axis; left and down are negative
    float angle_left = -0.785F;
    float angle_right = 0.785F;
    float angle_down = -0.785F;
    float angle_up = 0.785F;
    /// Eye orientation as a unit quaternion (x, y, z, w) in the head's
    /// reference space: x right, y up, z backwards
    float orientation[4] = {0.0F, 0.0F, 0.0F, 1.0F};
    /// Eye position in metres in the same space
    float position[3] = {0.0F, 0.0F, 0.0F};
    /// Game units per metre for `position`
    float world_scale = 1.0F;

    /// Makes this eye the one Camera::UpdateGFX draws for. A repeat pass is
    /// any eye after the first in a frame: it draws the same moment again, so
    /// GetElapsedTime() reads 0 until End() and nothing drawn twice advances twice.
    void Begin(bool repeat_pass) const;
    /// Back to drawing for the monitor
    static void End();

    /// The eye being drawn, or null outside an eye pass
    static const StereoCamera *Active();
    /// True during a second or later eye in the same frame
    static bool IsRepeatPass();

    /// The flat 2D cockpit and HUD (everything drawn in GFXHudMode) belong to
    /// the cockpit, not to either eye: in VR they are drawn once per frame into
    /// a panel the headset shows fixed in the cockpit. The cockpit brackets its
    /// 2D drawing with these; during an eye pass they redirect it to the panel
    /// (via the handler the headset device registers), otherwise they do nothing.
    static void SetHudPanelHandler(void (*begin)(), void (*end)());
    static void BeginHudPanel();
    static void EndHudPanel();

    /// Loads this eye's projection, with the near/far planes the camera chose
    void ApplyProjection(float znear, float zfar) const;
    /// Loads this eye's view from the parent camera's position and basis
    /// (R forward, Q up). With `centered`, the camera sits at the origin and
    /// only the eye offset moves it, as Camera::UpdateGFX does for the cockpit.
    void ApplyView(const QVector &camera_position, const Vector &forward, const Vector &up, bool centered) const;
};

#endif //VEGA_STRIKE_ENGINE_GFX_STEREO_CAMERA_H

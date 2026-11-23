/*
 * xr_device.h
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
#ifndef VEGA_STRIKE_ENGINE_GFX_XR_DEVICE_H
#define VEGA_STRIKE_ENGINE_GFX_XR_DEVICE_H

/**
 * The VR headset, through OpenXR.
 *
 * Turned on by graphics.vr.enabled. The device starts on the first frame
 * (it needs the game's GL context) and from then on owns the frame timing:
 *
 *     if (XrDevice::BeginFrame()) {           // waits for the headset's next frame
 *         for (int eye = 0; eye < XrDevice::EyeCount(); ++eye) {
 *             XrDevice::BeginEye(eye);        // binds the eye's image, starts its StereoCamera
 *             ...draw the scene as usual...
 *             XrDevice::EndEye(eye);
 *         }
 *     }
 *     XrDevice::EndFrame();                   // always, after BeginFrame
 *
 * If the engine was built without OpenXR, or the runtime, headset or GL
 * binding is not available, Active() stays false and the game draws to the
 * monitor as usual (the reason is logged once).
 */

namespace XrDevice {

/// Should the window be set up for VR (X11/GLX on Linux)? True when VR is
/// turned on and the engine has OpenXR; decided before the window opens.
bool WantsVR();

/// True once the headset session is set up and running
bool Active();

/// Starts the headset frame (starting the device on first use). Returns true
/// when this frame should be drawn into the eyes. EndFrame() must follow
/// whenever Active() is true, whatever this returns.
bool BeginFrame();
int EyeCount();
void BeginEye(int eye);
void EndEye(int eye);
void EndFrame();

/// After the eyes are drawn: calls `draw` with the cockpit panel bound (its size
/// given), to add screen-space drawing that happens at the end of the frame,
/// such as ImGui's text and windows. Does nothing unless the eyes were drawn.
void DrawOnPanel(void (*draw)(int width, int height));

/// For screens drawn flat on the monitor (base screens, the main menu): shows
/// the given part of the window (in its pixels, origin bottom-left) on the
/// headset's panel. Call between BeginFrame and EndFrame, once the window's
/// picture is finished and before it is presented.
void ShowWindowOnPanel(int x, int y, int width, int height);

/// Makes the current head position and facing the centre of the cockpit view
void Recenter();

/// Ends the session and releases the runtime
void Shutdown();

} // namespace XrDevice

#endif //VEGA_STRIKE_ENGINE_GFX_XR_DEVICE_H

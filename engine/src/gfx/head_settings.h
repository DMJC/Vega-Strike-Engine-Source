/*
 * head_settings.h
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
#ifndef VEGA_STRIKE_ENGINE_GFX_HEAD_SETTINGS_H
#define VEGA_STRIKE_ENGINE_GFX_HEAD_SETTINGS_H

/**
 * The settings files of talking heads, all optional:
 *
 * meshes/heads/<name>/head.json
 *   "camera":     {"fov": 30, "zoom": 1, "x": 0, "y": 0, "yaw": 0, "pitch": 0, "drift": 0}
 *                 x and y move the picture (1 = half its height); angles are in degrees;
 *                 drift is how far the camera wanders
 *   "background": the name of one, when a script does not say
 *   "outfit":     the one worn at first
 *   "outfits":    {"<name>": {"parts": ["Head", ...], "frame": [...], "keys": {"<shape key>": 1}}}
 *                 parts are the Blender names of the objects shown; frame, those the
 *                 picture is fitted to (e.g. without a hanging hose)
 *   "lights":     [{"direction": [x, y, z], "color": [r, g, b]}, ...] up to three; the
 *                 direction is towards the light (x: screen right, y up, z to the camera)
 *   "ambient":    [r, g, b]
 *   "model":      another character whose model is used, on VDUs
 *   "vdu":        any of the above, for VDUs, and
 *                 "color": [r, g, b] behind a character without a background
 *                 "scanlines", "noise": 0 to 1, how much; "tint": [r, g, b]
 *
 * meshes/heads/backgrounds/<name>/background.json
 *   "image":      2D: a picture in the folder
 *   "sprite":     2D: or a .spr of the game
 *   "mesh":       3D: a .bfxm in the folder, with "position", "yaw" and "scale"
 *   "color":      [r, g, b] behind a 3D set
 *   "blur":       2D: part of the picture's height, e.g. 0.006
 *   "parallax":   2D: how far it moves as the camera drifts, part of its height
 *   "drift", "lights", "ambient": as above; these win over the head's
 */

#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

#include "gfx/sprite.h"
#include "gfx_generic/vec.h"

class Mesh;
class Texture;

struct HeadLights {
    bool lights_set = false;
    bool ambient_set = false;
    float directions[9] = {};
    float colors[9] = {};
    float ambient[3] = {};
};

struct HeadOutfit {
    std::vector<std::string> parts;     // none: all of them
    std::vector<std::string> frame;     // none: all of those shown
    std::unordered_map<std::string, float> keys;
};

struct HeadSettings {
    float fov = 30;
    float zoom = 1;
    float x = 0, y = 0;
    float yaw = 0, pitch = 0;           // degrees
    float drift = 0;                    // degrees
    std::string background;
    std::string outfit;
    std::unordered_map<std::string, HeadOutfit> outfits;
    HeadLights lights;
    // On VDUs
    std::string model;
    bool vdu = false;
    float color[3] = {0.02f, 0.03f, 0.04f};
    float scanlines = 0;
    float noise = 0;
    float tint[3] = {1, 1, 1};

    /// From `file` (as OpenReadOnly takes it); defaults if there is none
    static HeadSettings Read(const std::string &file, bool vdu = false);
};

struct HeadBackground {
    // 2D
    std::unique_ptr<Texture> image;
    std::unique_ptr<VSSprite> sprite;
    float uv[4] = {0, 0, 1, 1};         // what part of the picture is shown: left, top, right, bottom
    bool fill = true;                   // cut to fill the image, keeping its shape
    float blur = 0;
    float parallax = 0;
    // 3D
    std::vector<Mesh *> meshes;
    Vector position{0, 0, 0};
    float yaw = 0;                      // degrees
    float scale = 1;
    float radius = 0;                   // the set's reach from the origin
    float color[3] = {0, 0, 0};

    float drift = 0;
    HeadLights lights;

    HeadBackground() = default;
    ~HeadBackground();
    HeadBackground(const HeadBackground &) = delete;
    HeadBackground &operator=(const HeadBackground &) = delete;

    Texture *Picture() const;

    /// By name; null for "" or "none" or if it cannot be loaded. The last few are kept loaded
    static std::shared_ptr<HeadBackground> Load(const std::string &name);
    /// A room's own picture, blurred, as it is seen when drawn at x, y
    static std::shared_ptr<HeadBackground> FromRoom(const std::string &sprite, float x, float y);
};

#endif //VEGA_STRIKE_ENGINE_GFX_HEAD_SETTINGS_H

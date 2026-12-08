/*
 * comm_head.h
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
#ifndef VEGA_STRIKE_ENGINE_GFX_COMM_HEAD_H
#define VEGA_STRIKE_ENGINE_GFX_COMM_HEAD_H

#include <memory>
#include <string>

#include "gfx/talking_head.h"

class Animation;
class VSSprite;

/**
 * A 3D character on a VDU, in place of a comm animation: <name>.ani is replaced
 * by meshes/heads/<name>/<name>_vdu.bfxm, or <name>.bfxm if there is none. The
 * "vdu" part of its head.json wins over the rest there.
 */
class CommHead {
public:
    /// Null if the animation has no model. `mood` is from -1 (hostile) to 1
    static std::unique_ptr<CommHead> For(Animation *animation, float mood);
    /// Loads an animation's model ahead of its use; they stay loaded
    static void Preload(const Animation *animation);

    /// Moves the mouth to a sound that has just begun
    void Speak(const std::string &sound);
    bool SetMood(const std::string &mood);
    bool Done() const;
    /// Draws it where a sprite is
    void Draw(VSSprite &where);

private:
    CommHead(const std::string &mesh, const std::string &settings, float seconds);
    static std::string Find(const Animation *animation, std::string &settings);

    TalkingHead head_;
    double start_ = 0;
    double last_drawn_ = 0;
    float seconds_ = 0;
};

#endif //VEGA_STRIKE_ENGINE_GFX_COMM_HEAD_H

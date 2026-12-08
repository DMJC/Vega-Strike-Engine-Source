/*
 * comm_head.cpp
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
#include "gfx/comm_head.h"

#include <SDL3/SDL.h>

#include <algorithm>
#include <cmath>
#include <unordered_map>

#include "gfx/animation.h"
#include "gfx/sprite.h"
#include "gldrv/gl_ffp_compat.h"
#include "gldrv/gl_render_target.h"
#include "vegadisk/vsfilesystem.h"

namespace {

double Now() {
    return static_cast<double>(SDL_GetTicksNS()) * 1e-9;
}

bool Exists(const std::string &file) {
    return VSFileSystem::LookForFile(file, VSFileSystem::MeshFile) <= VSFileSystem::Ok;
}

} // namespace

std::string CommHead::Find(const Animation *animation, std::string &settings) {
    std::string name = animation->FileName();
    if (name.size() > 4 && name.compare(name.size() - 4, 4, ".ani") == 0) {
        name.resize(name.size() - 4);
    }
    if (name.empty()) {
        return std::string();
    }
    settings = "heads/" + name + "/head.json";
    static std::unordered_map<std::string, std::string> found;
    const auto known = found.find(name);
    if (known != found.end()) {
        return known->second;
    }
    std::string model = name;
    if (Exists(settings)) {
        const std::string other = HeadSettings::Read(settings, true).model;
        if (!other.empty()) {
            model = other;
        }
    }
    const std::string base = "heads/" + model + "/" + model;
    std::string mesh;
    if (Exists(base + "_vdu.bfxm")) {
        mesh = base + "_vdu.bfxm";
    } else if (Exists(base + ".bfxm")) {
        mesh = base + ".bfxm";
    }
    found[name] = mesh;
    return mesh;
}

CommHead::CommHead(const std::string &mesh, const std::string &settings, float seconds)
        : head_(mesh, settings), start_(Now()), seconds_(seconds) {
}

std::unique_ptr<CommHead> CommHead::For(Animation *animation, float mood) {
    std::string settings;
    const std::string mesh = animation != nullptr ? Find(animation, settings) : std::string();
    if (mesh.empty()) {
        return nullptr;
    }
    // As long as the animation it replaces, if that is there
    float seconds = 3;
    if (animation->LoadSuccess() && animation->framesPerSecond() > 0) {
        seconds = std::max(1.5f, static_cast<float>(animation->numFrames()) / animation->framesPerSecond());
    }
    std::unique_ptr<CommHead> made(new CommHead(mesh, settings, seconds));
    if (!made->head_.Valid()) {
        return nullptr;
    }
    // Until there is a voice, if any
    made->head_.Performance().SpeakFor(seconds - 0.4f);
    if (mood <= -0.1f) {
        made->SetMood("angry");
    } else if (mood < -0.001f) {
        made->SetMood("stern");
    } else if (mood >= 0.1f) {
        made->SetMood("happy");
    }
    return made;
}

void CommHead::Preload(const Animation *animation) {
    std::string settings;
    const std::string mesh = animation != nullptr ? Find(animation, settings) : std::string();
    if (!mesh.empty()) {
        TalkingHead::Preload(mesh, settings);
    }
}

void CommHead::Speak(const std::string &sound) {
    if (head_.Performance().Speak(sound, 0)) {
        start_ = Now();
        seconds_ = head_.Performance().Length() + 0.5f;
    }
}

bool CommHead::SetMood(const std::string &mood) {
    return head_.Performance().SetMood(mood);
}

bool CommHead::Done() const {
    return Now() >= start_ + seconds_;
}

void CommHead::Draw(VSSprite &where) {
    Vector ll, lr, ur, ul;
    where.DrawHere(ll, lr, ur, ul);
    const vsgl::Mat4 mvp = vsglState().ModelViewProjection();
    GLint viewport[4];
    glGetIntegerv(GL_VIEWPORT, viewport);
    const float width = std::fabs(lr.i - ll.i) * 0.5f * static_cast<float>(viewport[2]);
    const float height = std::fabs(ul.j - ll.j) * 0.5f * static_cast<float>(viewport[3]);
    const double now = Now();
    // Each eye shows the same image
    if (now - last_drawn_ > 0.004) {
        head_.Render(static_cast<int>(width + 0.5f), static_cast<int>(height + 0.5f));
        last_drawn_ = now;
    }
    head_.Show((ll + ur) * 0.5f, std::fabs(lr.i - ll.i), std::fabs(ul.j - ll.j), mvp.m);
}

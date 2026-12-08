/*
 * head_settings.cpp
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
#include "gfx/head_settings.h"

#include <algorithm>
#include <cmath>
#include <utility>

#include <boost/json.hpp>

#include "gfx/aux_texture.h"
#include "gfx_generic/mesh.h"
#include "src/vs_logging.h"
#include "vegadisk/vsfilesystem.h"

namespace {

using boost::json::object;
using boost::json::value;

/// Reads a JSON object. False if there is no such file or it is not valid (which is logged)
bool ReadJson(const std::string &file, object &result) {
    VSFileSystem::VSFile f;
    if (f.OpenReadOnly(file, VSFileSystem::MeshFile) > VSFileSystem::Ok) {
        return false;
    }
    const std::string text = f.ReadFull();
    f.Close();
    boost::system::error_code error;
    value parsed = boost::json::parse(text, error);
    if (error || !parsed.is_object()) {
        VS_LOG(error, (boost::format("%1%: not valid JSON (%2%)") % file % error.message()));
        return false;
    }
    result = parsed.as_object();
    return true;
}

float Number(const value &v, float otherwise) {
    return v.is_number() ? static_cast<float>(v.to_number<double>()) : otherwise;
}

float Number(const object &o, const char *name, float otherwise) {
    const value *v = o.if_contains(name);
    return v != nullptr ? Number(*v, otherwise) : otherwise;
}

std::string Text(const object &o, const char *name) {
    const value *v = o.if_contains(name);
    return v != nullptr && v->is_string() ? std::string(v->as_string().c_str()) : std::string();
}

std::vector<std::string> Names(const object &o, const char *name) {
    std::vector<std::string> names;
    const value *v = o.if_contains(name);
    if (v != nullptr && v->is_array()) {
        for (const value &one : v->as_array()) {
            if (one.is_string()) {
                names.emplace_back(one.as_string().c_str());
            }
        }
    }
    return names;
}

/// Three numbers; false (and nothing changed) if they are not there
bool Triple(const object &o, const char *name, float out[3]) {
    const value *v = o.if_contains(name);
    if (v == nullptr || !v->is_array() || v->as_array().size() != 3) {
        return false;
    }
    for (int i = 0; i < 3; ++i) {
        out[i] = Number(v->as_array()[i], 0);
    }
    return true;
}

HeadLights ReadLights(const object &o) {
    HeadLights lights;
    if (const value *list = o.if_contains("lights")) {
        if (list->is_array()) {
            lights.lights_set = true;
            for (size_t i = 0; i < std::min<size_t>(3, list->as_array().size()); ++i) {
                const value &one = list->as_array()[i];
                if (!one.is_object()) {
                    continue;
                }
                float *d = lights.directions + i * 3;
                if (Triple(one.as_object(), "direction", d)) {
                    const float length = std::sqrt(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]);
                    for (int c = 0; c < 3 && length > 0; ++c) {
                        d[c] /= length;
                    }
                }
                Triple(one.as_object(), "color", lights.colors + i * 3);
            }
        }
    }
    lights.ambient_set = Triple(o, "ambient", lights.ambient);
    return lights;
}

/// Files named in `folder` (under meshes) are found while this exists
class Folder {
public:
    explicit Folder(const std::string &folder) {
        VSFileSystem::current_path.push_back("meshes");
        VSFileSystem::current_subdirectory.push_back("/" + folder);
        VSFileSystem::current_type.push_back(VSFileSystem::MeshFile);
    }
    ~Folder() {
        VSFileSystem::current_type.pop_back();
        VSFileSystem::current_subdirectory.pop_back();
        VSFileSystem::current_path.pop_back();
    }
};

/// The last backgrounds used, newest first. Never destroyed: at exit the context is gone
template<typename F>
std::shared_ptr<HeadBackground> Recent(const std::string &key, F make) {
    static auto &recent = *new std::vector<std::pair<std::string, std::shared_ptr<HeadBackground>>>;
    constexpr size_t kKeep = 4;
    for (size_t i = 0; i < recent.size(); ++i) {
        if (recent[i].first == key) {
            std::rotate(recent.begin(), recent.begin() + i, recent.begin() + i + 1);
            return recent[0].second;
        }
    }
    std::shared_ptr<HeadBackground> made = make();
    recent.insert(recent.begin(), std::make_pair(key, made));
    if (recent.size() > kKeep) {
        recent.resize(kKeep);
    }
    return made;
}

} // namespace

/// Settings given in an object replace those there are
static void Apply(const object &o, HeadSettings &s) {
    if (const value *camera = o.if_contains("camera")) {
        if (camera->is_object()) {
            const object &c = camera->as_object();
            s.fov = std::min(120.0f, std::max(5.0f, Number(c, "fov", s.fov)));
            s.zoom = std::max(0.05f, Number(c, "zoom", s.zoom));
            s.x = Number(c, "x", s.x);
            s.y = Number(c, "y", s.y);
            s.yaw = Number(c, "yaw", s.yaw);
            s.pitch = Number(c, "pitch", s.pitch);
            s.drift = Number(c, "drift", s.drift);
        }
    }
    for (const auto &text : {std::make_pair("background", &s.background), std::make_pair("outfit", &s.outfit),
            std::make_pair("model", &s.model)}) {
        if (o.if_contains(text.first)) {
            *text.second = Text(o, text.first);
        }
    }
    if (const value *outfits = o.if_contains("outfits")) {
        if (outfits->is_object()) {
            for (const auto &entry : outfits->as_object()) {
                HeadOutfit outfit;
                if (!entry.value().is_object()) {
                    continue;
                }
                const object &from = entry.value().as_object();
                outfit.parts = Names(from, "parts");
                outfit.frame = Names(from, "frame");
                if (const value *keys = from.if_contains("keys")) {
                    if (keys->is_object()) {
                        for (const auto &key : keys->as_object()) {
                            outfit.keys[std::string(key.key())] = Number(key.value(), 0);
                        }
                    }
                }
                s.outfits[std::string(entry.key())] = outfit;
            }
        }
    }
    const HeadLights lights = ReadLights(o);
    if (lights.lights_set) {
        std::copy(lights.directions, lights.directions + 9, s.lights.directions);
        std::copy(lights.colors, lights.colors + 9, s.lights.colors);
        s.lights.lights_set = true;
    }
    if (lights.ambient_set) {
        std::copy(lights.ambient, lights.ambient + 3, s.lights.ambient);
        s.lights.ambient_set = true;
    }
}

HeadSettings HeadSettings::Read(const std::string &file, bool vdu) {
    HeadSettings s;
    s.vdu = vdu;
    object o;
    if (!ReadJson(file, o)) {
        return s;
    }
    Apply(o, s);
    const value *screen = vdu ? o.if_contains("vdu") : nullptr;
    if (screen != nullptr && screen->is_object()) {
        const object &v = screen->as_object();
        Apply(v, s);
        Triple(v, "color", s.color);
        Triple(v, "tint", s.tint);
        s.scanlines = std::min(1.0f, std::max(0.0f, Number(v, "scanlines", 0)));
        s.noise = std::min(1.0f, std::max(0.0f, Number(v, "noise", 0)));
    }
    return s;
}

HeadBackground::~HeadBackground() {
    for (Mesh *mesh : meshes) {
        delete mesh;
    }
}

Texture *HeadBackground::Picture() const {
    Texture *picture = sprite ? sprite->getTexture() : image.get();
    return picture != nullptr && picture->LoadSuccess() ? picture : nullptr;
}

std::shared_ptr<HeadBackground> HeadBackground::Load(const std::string &name) {
    if (name.empty() || name == "none") {
        return nullptr;
    }
    return Recent(name, [&name]() -> std::shared_ptr<HeadBackground> {
        const std::string folder = "heads/backgrounds/" + name;
        object o;
        if (!ReadJson(folder + "/background.json", o)) {
            VS_LOG(error, (boost::format("Talking head: no background %1%") % name));
            return nullptr;
        }
        auto made = std::make_shared<HeadBackground>();
        made->blur = Number(o, "blur", 0);
        made->parallax = Number(o, "parallax", 0);
        made->yaw = Number(o, "yaw", 0);
        made->scale = Number(o, "scale", 1);
        made->drift = Number(o, "drift", 0);
        float at[3] = {0, 0, 0};
        Triple(o, "position", at);
        made->position = Vector(at[0], at[1], at[2]);
        Triple(o, "color", made->color);
        made->lights = ReadLights(o);

        const std::string image = Text(o, "image"), sprite = Text(o, "sprite"), mesh = Text(o, "mesh");
        const Folder here(folder);
        if (!mesh.empty()) {
            // By its whole name, as loaded meshes are remembered by name
            made->meshes = Mesh::LoadMeshes((folder + "/" + mesh).c_str(), Vector(1, 1, 1), 0, nullptr);
            for (Mesh *m : made->meshes) {
                made->radius = std::max(made->radius,
                        std::max(m->corner_min().Magnitude(), m->corner_max().Magnitude()));
            }
            made->radius = made->radius * std::fabs(made->scale) + made->position.Magnitude();
            std::stable_sort(made->meshes.begin(), made->meshes.end(), [](const Mesh *a, const Mesh *b) {
                return (a->getBlendDst() == ZERO) && (b->getBlendDst() != ZERO);
            });
        } else if (!image.empty()) {
            made->image.reset(new Texture(image.c_str(), 0, MIPMAP));
        } else if (!sprite.empty()) {
            made->sprite.reset(new VSSprite(sprite.c_str(), BILINEAR, GFXTRUE));
        }
        if (made->meshes.empty() && made->Picture() == nullptr) {
            VS_LOG(error, (boost::format("Talking head: cannot load the background %1%") % name));
            return nullptr;
        }
        return made;
    });
}

std::shared_ptr<HeadBackground> HeadBackground::FromRoom(const std::string &file, float x, float y) {
    const std::string key = (boost::format("%1% %2% %3%") % file % x % y).str();
    return Recent(key, [&]() -> std::shared_ptr<HeadBackground> {
        auto made = std::make_shared<HeadBackground>();
        made->sprite.reset(new VSSprite(file.c_str(), BILINEAR, GFXTRUE));
        if (made->Picture() == nullptr) {
            VS_LOG(error, (boost::format("Talking head: cannot load the picture %1%") % file));
            return nullptr;
        }
        // The part of the picture that is inside the screen (-1 to 1, y up), short of
        // the edges: the 320x200 rooms stop at 0.97, with padding beyond
        constexpr float kEdge = 0.96f;
        float w = 0, h = 0, px = 0, py = 0;
        made->sprite->GetSize(w, h);
        made->sprite->GetPosition(px, py);
        if (w != 0 && h != 0) {
            // As drawn, its left edge is at the centre less half the width, and the
            // bottom of the picture at the centre plus half the (signed) height
            const float left = x + px - w * 0.5f, top = y + py - h * 0.5f;
            made->uv[0] = (-kEdge - left) / w;
            made->uv[2] = (kEdge - left) / w;
            made->uv[1] = (kEdge - top) / h;
            made->uv[3] = (-kEdge - top) / h;
            for (float &v : made->uv) {
                v = std::min(1.0f, std::max(0.0f, v));
            }
        }
        made->fill = false;
        made->blur = 0.008f;
        return made;
    });
}

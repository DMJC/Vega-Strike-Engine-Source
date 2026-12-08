/*
 * planet_clouds.cpp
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
#include "gfx/planet_clouds.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <map>
#include <memory>
#include <vector>

#include <boost/format.hpp>
#include <boost/json.hpp>

#include "src/gfxlib.h"
#include "src/universe.h"
#include "src/star_system.h"
#include "src/vs_logging.h"
#include "cmd/unit_generic.h"
#include "cmd/unit_util.h"
#include "configuration/configuration.h"
#include "gfx_generic/matrix.h"
#include "root_generic/lin_time.h"
#include "vegadisk/vsfilesystem.h"

namespace PlanetClouds {
namespace {

const char *const kConfigFile = "planet_clouds.json";

struct Table {
    bool loaded = false;
    bool enabled = true;
    std::map<std::string, std::unique_ptr<Style>> types;    // nullptr: no clouds
    std::map<std::string, std::unique_ptr<Style>> planets;
    bool has_wildcard = false;
    std::unique_ptr<Style> wildcard;
};

Table g_table;

struct Queued {
    QVector position;
    float radius;
    Vector axes[3];     // the planet's own x, y (its pole) and z, in world space
    const Style *style;
    unsigned seed;
};

std::vector<Queued> g_near;
std::vector<Queued> g_far;

std::string Key(std::string s) {
    for (char &c : s) {
        c = (c == ' ') ? '_' : static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    }
    return s;
}

float Number(const boost::json::object &o, const char *name, float fallback) {
    if (const boost::json::value *v = o.if_contains(name)) {
        if (v->is_number()) {
            return static_cast<float>(v->to_number<double>());
        }
        VS_LOG(warning, (boost::format("%1%: \"%2%\" should be a number") % kConfigFile % name));
    }
    return fallback;
}

GFXColor Color(const boost::json::object &o, const char *name, const GFXColor &fallback) {
    if (const boost::json::value *v = o.if_contains(name)) {
        const boost::json::array *a = v->if_array();
        if (a && a->size() >= 3 && (*a)[0].is_number() && (*a)[1].is_number() && (*a)[2].is_number()) {
            return GFXColor(static_cast<float>((*a)[0].to_number<double>()),
                            static_cast<float>((*a)[1].to_number<double>()),
                            static_cast<float>((*a)[2].to_number<double>()), 1.0f);
        }
        VS_LOG(warning, (boost::format("%1%: \"%2%\" should be [r, g, b]") % kConfigFile % name));
    }
    return fallback;
}

float Clamp01(float v) {
    return std::min(std::max(v, 0.0f), 1.0f);
}

Style ParseStyle(const boost::json::object &o, const Style &base) {
    Style s = base;
    s.color = Color(o, "color", s.color);
    s.underglow = Color(o, "underglow", s.underglow);
    s.coverage = Clamp01(Number(o, "coverage", s.coverage));
    s.opacity = Clamp01(Number(o, "opacity", s.opacity));
    s.softness = Clamp01(Number(o, "softness", s.softness));
    s.scale = std::max(Number(o, "scale", s.scale), 0.1f);
    s.detail = std::min(std::max(static_cast<int>(std::lround(Number(o, "detail", static_cast<float>(s.detail)))), 1), 8);
    s.bands = Clamp01(Number(o, "bands", s.bands));
    s.swirl = Clamp01(Number(o, "swirl", s.swirl));
    s.altitude = std::max(Number(o, "altitude", s.altitude), 0.0005f);
    s.thickness = std::max(Number(o, "thickness", s.thickness), 0.0005f);
    s.drift = Number(o, "drift", s.drift);
    s.evolve = std::max(Number(o, "evolve", s.evolve), 0.0f);
    s.night = Clamp01(Number(o, "night", s.night));
    return s;
}

/// An entry: an object gives a style, false/null gives no clouds
std::unique_ptr<Style> ParseEntry(const boost::json::value &v, const Style &base, const std::string &name) {
    if (v.is_object()) {
        return std::unique_ptr<Style>(new Style(ParseStyle(v.as_object(), base)));
    }
    if (!(v.is_null() || (v.is_bool() && !v.as_bool()))) {
        VS_LOG(warning, (boost::format("%1%: entry \"%2%\" should be an object or false") % kConfigFile % name));
    }
    return nullptr;
}

void Load() {
    g_table.loaded = true;
    VSFileSystem::VSFile file;
    if (file.OpenReadOnly(kConfigFile, VSFileSystem::UnknownFile) > VSFileSystem::Ok) {
        VS_LOG(info, (boost::format("No %1%: planets have no cloud layers") % kConfigFile));
        g_table.enabled = false;
        return;
    }
    const std::string text = file.ReadFull();
    file.Close();
    try {
        const boost::json::object root = boost::json::parse(text).as_object();
        if (const boost::json::value *v = root.if_contains("enabled")) {
            g_table.enabled = v->is_bool() ? v->as_bool() : true;
        }
        Style defaults;
        if (const boost::json::value *v = root.if_contains("defaults")) {
            if (v->is_object()) {
                defaults = ParseStyle(v->as_object(), defaults);
            }
        }
        if (const boost::json::value *v = root.if_contains("types")) {
            if (v->is_object()) {
                for (const auto &entry : v->as_object()) {
                    const std::string name(entry.key());
                    if (name == "*") {
                        g_table.has_wildcard = true;
                        g_table.wildcard = ParseEntry(entry.value(), defaults, name);
                    } else {
                        g_table.types[Key(name)] = ParseEntry(entry.value(), defaults, name);
                    }
                }
            }
        }
        if (const boost::json::value *v = root.if_contains("planets")) {
            if (v->is_object()) {
                for (const auto &entry : v->as_object()) {
                    const std::string name(entry.key());
                    g_table.planets[Key(name)] = ParseEntry(entry.value(), defaults, name);
                }
            }
        }
        VS_LOG(info, (boost::format("Loaded %1%: %2% planet types, %3% planets") % kConfigFile
                % g_table.types.size() % g_table.planets.size()));
    } catch (const std::exception &e) {
        VS_LOG(error, (boost::format("Could not read %1%: %2%; planets have no cloud layers")
                % kConfigFile % e.what()));
        g_table.enabled = false;
    }
}

/// Positions of the suns of the active star system
std::vector<QVector> Suns() {
    std::vector<QVector> suns;
    StarSystem *system = _Universe->activeStarSystem();
    if (!system) {
        return suns;
    }
    Unit *un;
    for (un_iter it = system->gravitationalUnits().createIterator(); (un = *it) != nullptr; ++it) {
        if (UnitUtil::isSun(un)) {
            suns.push_back(un->Position());
        }
    }
    return suns;
}

Vector Normalized(Vector v, const Vector &fallback) {
    const float m = v.Magnitude();
    return m > 1e-6f ? v * (1.0f / m) : fallback;
}

void Draw(std::vector<Queued> &queue) {
    if (queue.empty()) {
        return;
    }
    const QVector camera = _Universe->AccessCamera()->GetPosition();
    const std::vector<QVector> suns = Suns();
    const double minutes = getNewTime() / 60.0;
    constexpr double kTwoPi = 6.283185307179586;
    std::vector<GFXPlanetClouds> layers;
    layers.reserve(queue.size());
    for (const Queued &q : queue) {
        const Style &s = *q.style;
        GFXPlanetClouds c;
        c.center = (q.position - camera).Cast();
        c.radius = q.radius;
        c.base = 1.0f + s.altitude;
        c.top = c.base + s.thickness;
        for (int i = 0; i < 3; ++i) {
            c.axes[i] = q.axes[i];
        }
        c.color = s.color;
        c.underglow = s.underglow;
        c.coverage = s.coverage;
        c.opacity = s.opacity;
        c.softness = s.softness;
        c.scale = s.scale;
        c.detail = s.detail;
        c.bands = s.bands;
        c.swirl = s.swirl;
        c.night = s.night;
        // Kept small, for the GPU's single precision
        c.drift = static_cast<float>(std::fmod(minutes * s.drift * kTwoPi / 360.0, kTwoPi));
        c.evolve = static_cast<float>(std::fmod(minutes * s.evolve, 1024.0));
        // Each planet its own patch of the noise
        c.seed = Vector(static_cast<float>(q.seed & 0x3ff) * 0.173f,
                        static_cast<float>((q.seed >> 10) & 0x3ff) * 0.191f,
                        static_cast<float>((q.seed >> 20) & 0x3ff) * 0.157f);
        // Lit by the nearest sun; with none, by the camera's direction
        QVector to_light = camera - q.position;
        double best = -1;
        for (const QVector &sun : suns) {
            const double d = (sun - q.position).MagnitudeSquared();
            if (best < 0 || d < best) {
                best = d;
                to_light = sun - q.position;
            }
        }
        c.sun = Normalized(to_light.Cast(), Vector(0, 0, 1));
        layers.push_back(c);
    }
    // Back to front, so nearer layers blend over farther ones
    std::sort(layers.begin(), layers.end(), [](const GFXPlanetClouds &a, const GFXPlanetClouds &b) {
        return a.center.MagnitudeSquared() > b.center.MagnitudeSquared();
    });
    GFXDrawPlanetClouds(layers);
    queue.clear();
}

} // namespace

const Style *StyleFor(const std::string &planet_name, const std::string &type) {
    if (!g_table.loaded) {
        Load();
    }
    if (!g_table.enabled) {
        return nullptr;
    }
    auto planet = g_table.planets.find(Key(planet_name));
    if (planet != g_table.planets.end()) {
        return planet->second.get();
    }
    auto found = g_table.types.find(Key(type));
    if (found != g_table.types.end()) {
        return found->second.get();
    }
    return g_table.has_wildcard ? g_table.wildcard.get() : nullptr;
}

unsigned SeedFor(const std::string &planet_name) {
    // FNV-1a
    unsigned h = 2166136261u;
    for (char c : Key(planet_name)) {
        h ^= static_cast<unsigned char>(c);
        h *= 16777619u;
    }
    return h;
}

void Queue(const QVector &position, float radius, const Matrix &orientation, const Style *style, unsigned seed) {
    if (!style || radius <= 0 || style->coverage <= 0 || style->opacity <= 0) {
        return;
    }
    Queued q;
    q.position = position;
    q.radius = radius;
    q.axes[0] = Normalized(orientation.getP(), Vector(1, 0, 0));
    q.axes[1] = Normalized(orientation.getQ(), Vector(0, 1, 0));
    q.axes[2] = Normalized(orientation.getR(), Vector(0, 0, 1));
    q.style = style;
    q.seed = seed;
    // Same test Mesh::Draw uses to put a mesh in the far pass
    const double distance = (position - _Universe->AccessCamera()->GetPosition()).Magnitude();
    const double outer = radius * (1.0 + style->altitude + style->thickness);
    if (distance + outer > configuration().graphics.zfar_dbl) {
        g_far.push_back(q);
    } else {
        g_near.push_back(q);
    }
}

void BeginFrame() {
    g_near.clear();
    g_far.clear();
}

void DrawFar() {
    Draw(g_far);
}

void DrawNear() {
    Draw(g_near);
}

} // namespace PlanetClouds

/*
 * jump_vortex.cpp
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
#include "gfx/jump_vortex.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <random>

#include <boost/format.hpp>

#include "src/gfxlib.h"
#include "src/universe.h"
#include "src/vs_logging.h"
#include "gfx/aux_texture.h"
#include "gfx/camera.h"
#include "root_generic/lin_time.h"

namespace {

// The timeline, from tools/jump_vortex_viewer's saved settings (seconds unless noted)
constexpr double kConeDelay = 0.3;          ///cloud_lead: the cone appears this long after the cloud
constexpr double kFadeIn = 0.35;            ///fade_in: the cone's fade in
constexpr double kFadeOut = 2.0;            ///fade_out: everything's fade out once the jump is made
constexpr double kCloudFadeIn = 0.2;        ///cloud_fade_in
constexpr float kCloudHold = 0.35f;         ///cloud_hold: the cloud's level once the cone is open
constexpr float kCloudSize = 0.165f;        ///cloud_size: radius, as a fraction of the cone's full radius
constexpr float kConeDepth = 0.8f;          ///cone_depth: depth of the apex, in radii
constexpr float kPictureGain = 0.24f;       ///pink_gain
constexpr double kPictureDelay = 1.018;     ///pink_delay
constexpr double kPictureFadeIn = 0.15;     ///pink_fade_in
constexpr double kPictureSpin = 0.3;        ///pink_spin: turns per second
constexpr bool kPictureReverse = true;      ///pink_reverse: spins the other way as it contracts
constexpr double kPictureTurnaround = 0.504;///pink_turnaround: seconds to swing round
constexpr double kPictureStart = 0.3;       ///pink_start: sizes, as fractions of the cone's full radius
constexpr double kPicturePeak = 0.594;      ///pink_peak
constexpr double kPictureEnd = 0.0;         ///pink_end
constexpr double kPictureExpand = 1.521;    ///pink_expand: seconds to grow to its biggest
constexpr double kPictureContract = 1.502;  ///pink_contract: seconds to contract
const char *const kPictureFile = "jump_pink_cloud.png";

double Smooth(double x) {
    const double c = std::min(std::max(x, 0.0), 1.0);
    return c * c * (3.0 - 2.0 * c);
}

/// The integral of Smooth from 0 to u
double SmoothIntegral(double u) {
    if (u <= 0.0) {
        return 0.0;
    }
    if (u >= 1.0) {
        return 0.5 + (u - 1.0);
    }
    return u * u * u - 0.5 * u * u * u * u;
}

/// Radians the picture has turned `age` seconds after it appeared: one way while it grows, then
/// (if it reverses) the other, swinging round smoothly over the turnaround time
double PictureAngle(double age) {
    double reversed = 0.0;      ///seconds' worth of spin spent going the other way
    if (kPictureReverse) {
        const double w = kPictureTurnaround;
        if (w > 0.0) {
            const double from = kPictureExpand - 0.5 * w;
            reversed = w * (SmoothIntegral((age - from) / w) - SmoothIntegral(-from / w));
        } else {
            reversed = std::max(age - kPictureExpand, 0.0);
        }
    }
    return 6.283185307179586 * kPictureSpin * (age - 2.0 * reversed);
}

/// Size of the picture, as a fraction of the cone's full radius: it eases out to its biggest,
/// then eases in as it contracts
double PictureSize(double age) {
    if (age < kPictureExpand) {
        const double k = age / kPictureExpand;
        return kPictureStart + (kPicturePeak - kPictureStart) * (1.0 - (1.0 - k) * (1.0 - k));
    }
    const double k = std::min((age - kPictureExpand) / kPictureContract, 1.0);
    return kPicturePeak + (kPictureEnd - kPicturePeak) * k * k;
}

/// The picture's GL texture, loaded from the data set the first time; 0 if it is missing
unsigned int PictureTexture() {
    static bool tried = false;
    static Texture *picture = nullptr;
    if (!tried) {
        tried = true;
        picture = new Texture(kPictureFile, 0, MIPMAP, TEXTURE2D, TEXTURE_2D, GFXTRUE);
        if (!picture->LoadSuccess()) {
            VS_LOG(warning, (boost::format("Jump vortex: could not load %1%; it is drawn without it") % kPictureFile));
            delete picture;
            picture = nullptr;
        }
    }
    return picture ? GFXTextureGLName(picture->name) : 0;
}

} // namespace

bool JumpVortex::IsVortexName(const std::string &name) {
    std::string lower(name);
    std::transform(lower.begin(), lower.end(), lower.begin(),
            [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return lower == "vortex";
}

JumpVortex::JumpVortex() : born_(realTime()) {
    static std::minstd_rand generator(std::random_device{}());
    seed_ = std::uniform_real_distribution<float>(0.0f, 1.0f)(generator);
}

void JumpVortex::SetOrientation(const Vector &p, const Vector &q, const Vector &r) {
    p_ = p;
    q_ = q;
    r_ = r;
}

void JumpVortex::BeginFading() {
    if (fading_since_ < 0) {
        fading_since_ = realTime();
    }
}

bool JumpVortex::Done() const {
    return fading_since_ >= 0 && realTime() - fading_since_ >= kFadeOut;
}

double JumpVortex::ConeDelay() {
    return kConeDelay;
}

bool JumpVortex::ConeShowing() const {
    return realTime() - born_ > kConeDelay;
}

void JumpVortex::DrawAll(const std::vector<const JumpVortex *> &vortices) {
    if (vortices.empty()) {
        return;
    }
    const QVector camera = _Universe->AccessCamera()->GetPosition();
    const double now = realTime();
    const unsigned int picture = PictureTexture();
    std::vector<GFXJumpVortex> drawn;
    drawn.reserve(vortices.size());
    for (const JumpVortex *v : vortices) {
        const double age = now - v->born_;
        const double cone_age = age - kConeDelay;
        const double picture_age = age - kPictureDelay;
        const double out = v->fading_since_ >= 0 ? 1.0 - Smooth((now - v->fading_since_) / kFadeOut) : 1.0;
        const float full = v->full_ > 0.0f ? v->full_ : std::max(v->width_, v->height_);

        GFXJumpVortex g;
        g.center = (v->position_ - camera).Cast();
        g.right = v->p_;
        g.up = v->q_;
        g.forward = v->r_;
        g.seed = v->seed_;

        // The cone and its core, once they have appeared
        const float intensity = cone_age > 0 ? static_cast<float>(Smooth(cone_age / kFadeIn) * out) : 0.0f;
        g.cone_radius = cone_age > 0 ? std::max(v->width_, 0.0f) : 0.0f;
        g.cone_depth = kConeDepth;
        g.time = static_cast<float>(std::max(cone_age, 0.0));
        g.intensity = intensity;

        // The energy cloud, first in, dimming as the cone opens
        const float cone_open = cone_age > 0 ? static_cast<float>(Smooth(cone_age / kFadeIn)) : 0.0f;
        g.cloud_radius = full * kCloudSize;
        g.cloud_time = static_cast<float>(age);
        g.cloud_level = static_cast<float>(Smooth(age / kCloudFadeIn) * out) * (1.0f - (1.0f - kCloudHold) * cone_open);

        // The picture: spinning, growing, then contracting
        if (picture_age >= 0 && picture != 0) {
            g.picture_texture = picture;
            g.picture_radius = full * static_cast<float>(PictureSize(picture_age));
            g.picture_level = static_cast<float>(Smooth(picture_age / kPictureFadeIn) * out) * kPictureGain;
            g.picture_angle = static_cast<float>(PictureAngle(picture_age));
        }
        if (g.intensity > 0.0f || g.cloud_level > 0.0f || g.picture_level > 0.0f) {
            drawn.push_back(g);
        }
    }
    GFXDrawJumpVortices(drawn);
}

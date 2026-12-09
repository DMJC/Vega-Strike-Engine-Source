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
// (bake_vortex.py prints them)
constexpr double kConeDelay = 0.369;        ///cloud_lead: the cone appears this long after the cloud
constexpr double kFadeIn = 0.35;            ///fade_in: the cone's fade in
constexpr double kFadeOut = 2.0;            ///fade_out: everything's fade out once the jump is made
constexpr float kConeDepth = 0.8f;          ///cone_depth: depth of the apex, in radii
constexpr float kArmsSize = 2.872f;         ///arms_size: the arms' rim, as a multiple of the cone's radius
constexpr float kCoreSize = 1.501f;         ///core_scale: the core's half-size, likewise
constexpr bool kCollapseReverse = true;     ///collapse_reverse: the cone's animation runs backwards as it collapses
constexpr double kCollapseTurnaround = 0.087;   ///collapse_turnaround: seconds to swing round

// The energy cloud: its picture, rippling. The ripple's shape is baked into gldrv/gl_jump_vortex.cpp's
// kCloudVertexBody; the fold guard below needs the same numbers
constexpr float kCloudSize = 0.165f;        ///cloud_size: half-width, as a fraction of the cone's full radius
constexpr double kCloudFadeIn = 2.0;        ///ec_fade_in
constexpr float kCloudOpacity = 1.0f;       ///ec_max_opacity
constexpr double kCloudRipple = 2.0;        ///ec_duration: seconds the ripple runs
constexpr double kCloudRippleAmp = 0.018;   ///ec_radial_amp: the push asked for, before the fold guard
constexpr double kWarpTravel = 1.4;         ///ec_travel
constexpr double kWarpWavelength = 0.14;    ///ec_wavelength
constexpr double kWarpPacket = 0.16;        ///ec_packet
constexpr double kWarpAttackEnd = 0.15;     ///ec_attack_end
constexpr double kWarpDecayStart = 0.55;    ///ec_decay_start
constexpr double kWarpDecayEnd = 1.0;       ///ec_decay_end
constexpr double kWarpDamping = 0.0;        ///ec_damping
constexpr double kWarpEdgeStart = 0.8;      ///ec_edge_start
constexpr double kWarpEdgeEnd = 1.0;        ///ec_edge_end
const char *const kCloudFile = "jump_energy_cloud.png";
constexpr float kCloudAspect = 1245.0f / 1263.0f;   ///the picture's height over its width

constexpr float kPictureGain = 0.24f;       ///pink_gain
constexpr double kPictureDelay = 1.018;     ///pink_delay
constexpr double kPictureFadeIn = 0.15;     ///pink_fade_in
constexpr double kPictureSpin = 0.3;        ///pink_spin: turns per second
constexpr bool kPictureSpinReverse = false; ///pink_spin_reverse: starts turning the other way
constexpr bool kPictureReverse = false;     ///pink_reverse: spins the other way as it contracts
constexpr double kPictureTurnaround = 0.504;///pink_turnaround: seconds to swing round
constexpr double kPictureScale = 1.0;       ///pink_scale: scales all three sizes below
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
    return 6.283185307179586 * kPictureSpin * (kPictureSpinReverse ? -1.0 : 1.0) * (age - 2.0 * reversed);
}

double SmoothStep(double e0, double e1, double x) {
    if (e1 <= e0) {
        return x < e0 ? 0.0 : 1.0;
    }
    return Smooth((x - e0) / (e1 - e0));
}

/// The ripple's displacement at (x, y) on the cloud's -1..1 square at progress t, as the shader has it
double WarpDisplacement(double x, double y, double t) {
    const double r = std::hypot(x, y);
    const double d = r - t * kWarpTravel;
    const double wave = std::sin(6.283185307179586 * d / kWarpWavelength);
    const double q = d / kWarpPacket;
    const double temporal = SmoothStep(0.0, kWarpAttackEnd, t) * (1.0 - SmoothStep(kWarpDecayStart, kWarpDecayEnd, t))
            * std::exp(-kWarpDamping * t);
    const double edge = 1.0 - SmoothStep(kWarpEdgeStart, kWarpEdgeEnd, std::max(std::fabs(x), std::fabs(y)));
    return wave * std::exp(-0.5 * q * q) * temporal * SmoothStep(0.0, 0.05, r) * edge;
}

/**
 * The largest radial push, up to the one asked for, at which the cloud's mesh does not fold
 * at progress t: along rays from the centre each point's new radius must keep increasing
 * (keeping a tenth of its spacing) and stay outside the centre. The viewer's fold guard.
 */
double FoldSafeAmplitude(double t) {
    constexpr double kMinStretch = 0.1;
    double limit = kCloudRippleAmp;
    for (double angle : {0.0, 0.19634954, 0.39269908, 0.58904862, 0.78539816}) {
        const double cx = std::cos(angle);
        const double cy = std::sin(angle);
        const double reach = 1.0 / std::max(cx, cy);
        constexpr int steps = 2048;
        const double h = reach / steps;
        double previous = WarpDisplacement(0, 0, t);
        for (int k = 1; k <= steps; ++k) {
            const double r = k * h;
            const double now = WarpDisplacement(r * cx, r * cy, t);
            const double slope = (now - previous) / h;
            if (slope < 0) {
                limit = std::min(limit, (1.0 - kMinStretch) / -slope);
            }
            if (now < 0) {
                limit = std::min(limit, (1.0 - kMinStretch) * r / -now);
            }
            previous = now;
        }
    }
    return std::max(limit, 0.0);
}

/// FoldSafeAmplitude through the ripple, worked out once: the lower of the two nearest
/// samples, so it never pushes past either's limit
float CloudRipple(double progress) {
    constexpr int kSamples = 128;
    static std::vector<float> table;
    if (table.empty()) {
        table.resize(kSamples + 1);
        for (int i = 0; i <= kSamples; ++i) {
            table[i] = static_cast<float>(FoldSafeAmplitude(static_cast<double>(i) / kSamples));
        }
    }
    const double x = std::min(std::max(progress, 0.0), 1.0) * kSamples;
    const int i = std::min(static_cast<int>(x), kSamples - 1);
    return std::min(table[i], table[i + 1]);
}

/// Size of the picture, as a fraction of the cone's full radius: it eases out to its biggest,
/// then eases in as it contracts
double PictureSize(double age) {
    if (age < kPictureExpand) {
        const double k = age / kPictureExpand;
            return kPictureScale * (kPictureStart + (kPicturePeak - kPictureStart) * (1.0 - (1.0 - k) * (1.0 - k)));
    }
    const double k = std::min((age - kPictureExpand) / kPictureContract, 1.0);
    return kPictureScale * (kPicturePeak + (kPictureEnd - kPicturePeak) * k * k);
}

/// A picture's GL texture, loaded from the data set the first time; 0 if it is missing
unsigned int LoadPicture(const char *file, bool &tried, Texture *&picture) {
    if (!tried) {
        tried = true;
        picture = new Texture(file, 0, MIPMAP, TEXTURE2D, TEXTURE_2D, GFXTRUE);
        if (!picture->LoadSuccess()) {
            VS_LOG(warning, (boost::format("Jump vortex: could not load %1%; it is drawn without it") % file));
            delete picture;
            picture = nullptr;
        }
    }
    return picture ? GFXTextureGLName(picture->name) : 0;
}

unsigned int PictureTexture() {
    static bool tried = false;
    static Texture *picture = nullptr;
    return LoadPicture(kPictureFile, tried, picture);
}

unsigned int CloudTexture() {
    static bool tried = false;
    static Texture *picture = nullptr;
    return LoadPicture(kCloudFile, tried, picture);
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

double JumpVortex::ConeTime(double now) const {
    const double start = born_ + kConeDelay;
    if (now <= start) {
        return 0.0;
    }
    if (!kCollapseReverse || fading_since_ < 0) {
        return now - start;
    }
    // Forwards until it starts to collapse, then slowing, stopping and running backwards
    // over the turnaround: the integral of 1 - 2 Smooth(since / turnaround)
    const double turn = std::max(fading_since_, start);
    if (now <= turn) {
        return now - start;
    }
    const double since = now - turn;
    const double w = kCollapseTurnaround;
    const double backwards = w > 0.0 ? w * SmoothIntegral(since / w) : since;
    return (turn - start) + since - 2.0 * backwards;
}

void JumpVortex::DrawAll(const std::vector<const JumpVortex *> &vortices) {
    if (vortices.empty()) {
        return;
    }
    const QVector camera = _Universe->AccessCamera()->GetPosition();
    const double now = realTime();
    const unsigned int picture = PictureTexture();
    const unsigned int cloud_picture = CloudTexture();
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
        g.arms_size = kArmsSize;
        g.core_size = kCoreSize;
        g.time = static_cast<float>(v->ConeTime(now));
        g.intensity = intensity;

        // The energy cloud, first in: it ripples once as it fades in, and stays
        if (cloud_picture != 0) {
            const double progress = std::min(std::max(age / kCloudRipple, 0.0), 1.0);
            g.cloud_texture = cloud_picture;
            g.cloud_radius = full * kCloudSize;
            g.cloud_aspect = kCloudAspect;
            g.cloud_progress = static_cast<float>(progress);
            g.cloud_ripple = CloudRipple(progress);
            g.cloud_level = static_cast<float>(Smooth(age / kCloudFadeIn) * out) * kCloudOpacity;
        }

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

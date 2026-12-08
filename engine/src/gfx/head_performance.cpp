/*
 * head_performance.cpp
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
#include "gfx/head_performance.h"

#include <SDL3/SDL.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <cstring>

#include "aldrv/al_globals.h"
#include "src/vs_logging.h"

namespace {

constexpr float kStep = 0.01f;          // seconds between mouth shapes
constexpr float kBlink = 0.16f;         // seconds, closing and opening
constexpr float kRadians = 3.14159265f / 180.0f;

double Now() {
    return static_cast<double>(SDL_GetTicksNS()) * 1e-9;
}

float Clamp(float v, float low, float high) {
    return std::max(low, std::min(high, v));
}

/// How far to go towards a target in dt, with a time constant
float Ease(float dt, float constant) {
    return 1.0f - std::exp(-dt / constant);
}

/// A sound as one channel of samples, -1 to 1. False if it cannot be read
bool ReadSamples(const std::string &sound, std::vector<float> &samples, int &rate) {
#ifdef HAVE_AL
    AUDSoundProperties info;
    if (!AUDLoadSoundFile(sound.c_str(), &info) || info.wave == nullptr) {
        return false;
    }
    const int channels = (info.format == AL_FORMAT_STEREO8 || info.format == AL_FORMAT_STEREO16) ? 2 : 1;
    const bool wide = info.format == AL_FORMAT_MONO16 || info.format == AL_FORMAT_STEREO16;
    const size_t frames = static_cast<size_t>(info.size) / channels / (wide ? 2 : 1);
    samples.resize(frames);
    const unsigned char *bytes = static_cast<const unsigned char *>(info.wave);
    for (size_t i = 0; i < frames; ++i) {
        float total = 0;
        for (int c = 0; c < channels; ++c) {
            const size_t at = i * channels + c;
            if (wide) {
                int16_t v;
                std::memcpy(&v, bytes + at * 2, 2);
                total += static_cast<float>(v) / 32768.0f;
            } else {
                total += (static_cast<float>(bytes[at]) - 128.0f) / 128.0f;
            }
        }
        samples[i] = total / static_cast<float>(channels);
    }
    rate = info.freq;
    free(info.wave);
    return rate > 0 && frames > 0;
#else
    return false;
#endif
}

using Weights = std::unordered_map<std::string, float>;

const std::unordered_map<std::string, Weights> &Moods() {
    static const std::unordered_map<std::string, Weights> moods = {
            {"neutral", {}},
            {"happy", {{"Smile", 0.6f}, {"Brow_Up", 0.2f}}},
            {"angry", {{"Brow_Down", 0.8f}, {"Frown", 0.35f}}},
            {"sad", {{"Frown", 0.6f}, {"Brow_Up", 0.35f}}},
            {"surprised", {{"Brow_Up", 0.9f}, {"Mouth_Open", 0.15f}}},
            {"worried", {{"Brow_Up", 0.5f}, {"Frown", 0.3f}}},
            {"stern", {{"Brow_Down", 0.5f}}},
    };
    return moods;
}

} // namespace

HeadPerformance::HeadPerformance() : random_(std::random_device{}()) {
    last_ = Now();
    phase_ = Random(0, 100);
    next_blink_ = last_ + Random(0.5f, 3);
    next_look_ = last_ + Random(0.5f, 2);
}

float HeadPerformance::Random(float low, float high) {
    return std::uniform_real_distribution<float>(low, high)(random_);
}

bool HeadPerformance::Speak(const std::string &sound, float elapsed) {
    // From before the sound is read, which takes a moment
    voice_start_ = Now() - elapsed;
    voice_.clear();
    std::vector<float> samples;
    int rate = 0;
    if (!ReadSamples(sound, samples, rate)) {
        VS_LOG(warning, (boost::format("Talking head: cannot read the sound %1%") % sound));
        return false;
    }
    // Loudness, and how hissy (by how often the wave crosses zero), around each moment
    const size_t hop = std::max<size_t>(1, static_cast<size_t>(kStep * rate));
    const size_t steps = samples.size() / hop + 1;
    std::vector<float> loudness(steps), crossings(steps);
    for (size_t s = 0; s < steps; ++s) {
        const size_t begin = s * hop > hop ? s * hop - hop : 0;
        const size_t end = std::min(samples.size(), s * hop + hop);
        float energy = 0;
        int crossed = 0;
        for (size_t i = begin; i < end; ++i) {
            energy += samples[i] * samples[i];
            crossed += i > begin && (samples[i] < 0) != (samples[i - 1] < 0);
        }
        const float length = static_cast<float>(std::max<size_t>(1, end > begin ? end - begin : 1));
        loudness[s] = std::sqrt(energy / length);
        crossings[s] = static_cast<float>(crossed) * static_cast<float>(rate) / (2.0f * length);
    }
    // Against the recording's own loud parts, so quiet recordings open the mouth too
    std::vector<float> sorted(loudness);
    const size_t loud = sorted.size() * 95 / 100;
    std::nth_element(sorted.begin(), sorted.begin() + loud, sorted.end());
    const float full = std::max(sorted[loud], 0.005f);
    voice_.resize(steps);
    for (size_t s = 0; s < steps; ++s) {
        const float level = Clamp((loudness[s] / full - 0.1f) / 0.9f, 0, 1);
        const float hiss = Clamp((crossings[s] - 600.0f) / 2000.0f, 0, 1);
        const float hum = Clamp((500.0f - crossings[s]) / 300.0f, 0, 1);
        Mouth &mouth = voice_[s];
        mouth.open = std::pow(level, 0.8f) * (1.0f - 0.6f * hiss) * 0.85f;
        mouth.wide = level * hiss * 0.7f;
        mouth.pucker = level * hum * 0.45f;
    }
    Smooth();
    return true;
}

void HeadPerformance::SpeakFor(float seconds) {
    voice_start_ = Now();
    voice_.assign(static_cast<size_t>(Clamp(seconds, 0, 600) / kStep), Mouth());
    // Syllables, with a pause every few
    size_t at = 0;
    int until_pause = static_cast<int>(Random(6, 14));
    while (at < voice_.size()) {
        const size_t length = static_cast<size_t>(Random(0.12f, 0.24f) / kStep);
        const float open = Random(0.25f, 0.8f), wide = Random(0, 0.4f), pucker = Random(-0.3f, 0.5f);
        for (size_t i = 0; i < length && at + i < voice_.size(); ++i) {
            const float k = std::sin(3.14159265f * static_cast<float>(i) / static_cast<float>(length));
            voice_[at + i] = Mouth{open * k, wide * k, std::max(0.0f, pucker) * k};
        }
        at += length;
        if (--until_pause <= 0) {
            at += static_cast<size_t>(Random(0.25f, 0.5f) / kStep);
            until_pause = static_cast<int>(Random(6, 14));
        }
    }
    Smooth();
}

void HeadPerformance::Smooth() {
    // A mouth opens faster than it closes
    const auto follow = [](float &value, float target) {
        value += (target - value) * Ease(kStep, target > value ? 0.025f : 0.06f);
        return value;
    };
    Mouth now;
    for (Mouth &mouth : voice_) {
        mouth.open = follow(now.open, mouth.open);
        mouth.wide = follow(now.wide, mouth.wide);
        mouth.pucker = follow(now.pucker, mouth.pucker);
    }
}

void HeadPerformance::StopSpeaking() {
    voice_.clear();
}

float HeadPerformance::Length() const {
    return static_cast<float>(voice_.size()) * kStep;
}

bool HeadPerformance::SetMood(const std::string &mood) {
    const auto found = Moods().find(mood);
    if (found == Moods().end()) {
        VS_LOG(warning, (boost::format("Talking head: there is no mood %1%") % mood));
        mood_.clear();
        return false;
    }
    mood_ = found->second;
    return true;
}

HeadPerformance::Mouth HeadPerformance::Speaking() const {
    const double at = (Now() - voice_start_) / kStep;
    if (at < 0 || at >= static_cast<double>(voice_.size())) {
        return Mouth();
    }
    return voice_[static_cast<size_t>(at)];
}

void HeadPerformance::Apply(MeshPose &pose, float size) {
    const double now = Now();
    // After a pause (the room was not shown) carry on rather than jump
    const float dt = Clamp(static_cast<float>(now - last_), 0, 0.1f);
    last_ = now;
    const float t = std::fmod(static_cast<float>(std::fmod(now, 10000.0)) + phase_, 10000.0f);
    const auto wave = [t](float period, float shift) {
        return std::sin(6.2831853f * t / period + shift);
    };

    const Mouth mouth = Speaking();
    energy_ += (mouth.open - energy_) * Ease(dt, 0.25f);

    // Mood, eased into; a smile gives way to speech
    for (const auto &key : mood_) {
        showing_.emplace(key.first, 0.0f);
    }
    for (auto &key : showing_) {
        const auto wanted = mood_.find(key.first);
        const float target = wanted == mood_.end() ? 0.0f : wanted->second;
        key.second += (target - key.second) * Ease(dt, 0.25f);
        const bool lips = key.first == "Smile" || key.first == "Frown";
        pose.AddKey(key.first, key.second * (lips ? 1.0f - 0.5f * mouth.open : 1.0f));
    }

    pose.AddKey("Mouth_Open", mouth.open);
    pose.AddKey("Mouth_Wide", mouth.wide);
    pose.AddKey("Mouth_Pucker", mouth.pucker);
    pose.AddKey("Brow_Up", Clamp(energy_ - 0.2f, 0, 1) * 0.5f);

    // Blinks, sometimes twice
    if (now >= next_blink_) {
        blink_start_ = now;
        next_blink_ = now + (Random(0, 1) < 0.15f ? 0.28f : Random(2, 6));
    }
    const float blink = static_cast<float>(now - blink_start_) / kBlink;
    if (blink < 1.0f) {
        // Shut quickly, open more slowly
        const float shut = blink < 0.4f ? blink / 0.4f : (1.0f - blink) / 0.6f;
        pose.AddKey("Blink_L", shut);
        pose.AddKey("Blink_R", shut);
    }

    // Mostly at the player, with a glance away now and then
    if (now >= next_look_) {
        const bool away = Random(0, 1) < 0.2f;
        look_yaw_ = away ? Random(-11, 11) : Random(-2, 2);
        look_pitch_ = away ? Random(-5, 5) : Random(-1, 1);
        next_look_ = now + (away ? Random(0.4f, 1.0f) : Random(0.7f, 3.0f));
    }
    eye_yaw_ += (look_yaw_ - eye_yaw_) * Ease(dt, 0.025f);
    eye_pitch_ += (look_pitch_ - eye_pitch_) * Ease(dt, 0.025f);
    const Vector eyes(eye_pitch_ * kRadians, eye_yaw_ * kRadians, 0);
    pose.AddBone("Eye_L", eyes, Vector(0, 0, 0));
    pose.AddBone("Eye_R", eyes, Vector(0, 0, 0));

    // Sway, livelier in speech, and a nod with the voice
    const float lively = 1.0f + 1.5f * energy_;
    const float pitch = (0.7f * wave(5.3f, 0) + 0.4f * wave(3.1f, 1) + lively * 0.4f * wave(1.7f, 2)) + energy_ * 2.5f;
    const float yaw = (1.4f * wave(7.9f, 3) + 0.6f * wave(4.3f, 4)) * lively;
    const float roll = (0.7f * wave(6.7f, 5) + 0.3f * wave(3.7f, 6)) * lively;
    pose.AddBone("Head", Vector(pitch, yaw, roll) * (0.65f * kRadians), Vector(0, 0, 0));
    pose.AddBone("Neck", Vector(pitch, yaw, roll) * (0.35f * kRadians), Vector(0, 0, 0));

    // Breath
    const float breath = wave(4.1f, 0);
    pose.AddBone("Chest", Vector(-0.3f * breath * kRadians, 0, 0), Vector(0, 0.0025f * size * breath, 0));
}

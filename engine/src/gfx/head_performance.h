/*
 * head_performance.h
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
#ifndef VEGA_STRIKE_ENGINE_GFX_HEAD_PERFORMANCE_H
#define VEGA_STRIKE_ENGINE_GFX_HEAD_PERFORMANCE_H

#include <random>
#include <string>
#include <unordered_map>
#include <vector>

#include "gfx_generic/mesh_animation.h"

/**
 * What a talking head does by itself: it breathes, blinks, sways and looks
 * about, shows a mood, and moves its mouth to a voice. Everything is added to a
 * pose, so it goes on top of what scripts ask for; keys and bones a model
 * lacks are ignored.
 *
 * Shape keys used: Blink_L, Blink_R, Mouth_Open, Mouth_Wide, Mouth_Pucker,
 * Smile, Frown, Brow_Up, Brow_Down. Bones: Chest, Neck, Head, Eye_L, Eye_R.
 */
class HeadPerformance {
public:
    HeadPerformance();

    /// Moves the mouth to a sound file that began `elapsed` seconds ago. Does not play it.
    /// Returns false if the sound cannot be read.
    bool Speak(const std::string &sound, float elapsed);
    /// Moves the mouth as if speaking, for lines without a sound
    void SpeakFor(float seconds);
    void StopSpeaking();
    /// Seconds of the voice, from its beginning
    float Length() const;
    /// neutral, happy, angry, sad, surprised, worried or stern; false if not one of them
    bool SetMood(const std::string &mood);

    /// Adds the performance to a pose. `size` is the model's height
    void Apply(MeshPose &pose, float size);

private:
    /// The mouth, every kStep seconds
    struct Mouth {
        float open = 0;
        float wide = 0;
        float pucker = 0;
    };
    void Smooth();
    Mouth Speaking() const;
    float Random(float low, float high);

    std::mt19937 random_;
    double last_ = 0;
    // Voice
    std::vector<Mouth> voice_;
    double voice_start_ = 0;
    float energy_ = 0;
    // Mood
    std::unordered_map<std::string, float> mood_;
    std::unordered_map<std::string, float> showing_;
    // Blinks and gaze
    double next_blink_ = 0;
    double blink_start_ = -10;
    double next_look_ = 0;
    float look_yaw_ = 0, look_pitch_ = 0;
    float eye_yaw_ = 0, eye_pitch_ = 0;
    // So that two heads do not sway together
    float phase_ = 0;
};

#endif //VEGA_STRIKE_ENGINE_GFX_HEAD_PERFORMANCE_H

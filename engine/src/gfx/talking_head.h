/*
 * talking_head.h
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
#ifndef VEGA_STRIKE_ENGINE_GFX_TALKING_HEAD_H
#define VEGA_STRIKE_ENGINE_GFX_TALKING_HEAD_H

#include <memory>
#include <string>
#include <vector>

#include "gfx/head_performance.h"
#include "gfx/head_settings.h"
#include "gfx_generic/mesh_animation.h"
#include "gldrv/gl_render_target.h"

class Mesh;

/**
 * An animated 3D character, drawn into an image of its own and from there onto
 * the screen. Behind it there is a 2D picture or 3D set, or nothing: then the
 * image is transparent around the character. See head_settings.h.
 */
class TalkingHead {
public:
    explicit TalkingHead(const std::string &mesh_file);
    ~TalkingHead();
    /// Loads a model ahead of its use. The last few used are kept loaded
    static void Preload(const std::string &mesh_file);
    /// One for a VDU, with its own settings file. These stay loaded
    TalkingHead(const std::string &mesh_file, const std::string &settings_file);
    static void Preload(const std::string &mesh_file, const std::string &settings_file);
    TalkingHead(const TalkingHead &) = delete;
    TalkingHead &operator=(const TalkingHead &) = delete;

    /// False when the model could not be loaded
    bool Valid() const {
        return model_ != nullptr;
    }
    /// What scripts ask for; the performance is added to it
    MeshPose &Pose() {
        return pose_;
    }
    HeadPerformance &Performance() {
        return performance_;
    }
    /// What is behind the character; null for nothing
    void SetBackground(std::shared_ptr<HeadBackground> background) {
        background_ = std::move(background);
    }
    /// One of the head.json's outfits; false if it has no such outfit
    bool SetOutfit(const std::string &name);
    /// Draws the image at `width` x `height` pixels
    void Render(int width, int height);
    /// Puts the image on the screen, centred at x, y (-1 to 1, y up)
    void Show(float x, float y, float width, float height) const;
    /// The same through a matrix (column by column)
    void Show(const Vector &centre, float width, float height, const float *matrix) const;

private:
    void Wear(const HeadOutfit &outfit);
    /// Draws the background's picture over the whole image
    void DrawPicture(float aspect, float drift_x, float drift_y) const;

    struct Model {
        std::vector<Mesh *> meshes;
        HeadSettings settings;
        ~Model();
    };
    /// For a VDU if there is a settings file
    static std::shared_ptr<Model> Load(const std::string &mesh_file, const std::string &settings_file);
    void Start();

    std::shared_ptr<Model> model_;
    std::shared_ptr<HeadBackground> background_;
    HeadPerformance performance_;
    std::vector<Mesh *> shown_;     // the parts of the outfit
    HeadOutfit outfit_;
    Vector low_, high_;             // their extent at rest
    MeshPose pose_;
    vsgl::RenderTarget target_;
};

#endif //VEGA_STRIKE_ENGINE_GFX_TALKING_HEAD_H

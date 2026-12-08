/*
 * cockpit_display.h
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
#ifndef VEGA_STRIKE_ENGINE_GFX_COCKPIT_DISPLAY_H
#define VEGA_STRIKE_ENGINE_GFX_COCKPIT_DISPLAY_H

/**
 * Displays on a 3D cockpit.
 *
 * A cockpit with a mesh can put any HUD element (VDU, gauge, radar, panel
 * sprite) on the model instead of the screen: the element names a texture in
 * the .cpt, e.g. <VDU ... texture="VDU1.png"/>, and wherever the cockpit mesh
 * uses a texture with that file name, it shows the element live. The image file
 * itself is only a placeholder; its size sets the display's resolution.
 *
 * An element's xcent/ycent/width/height are then positions in that texture,
 * from -1 to 1 as on the screen (y up), so xcent="0" ycent="0" width="2"
 * height="2" fills it. Several elements may share one texture.
 *
 * Each frame the elements draw into the display as they would onto the screen
 * (see DisplayScope); at the end of the frame (FinishFrame) the display's text
 * is added and the image is handed to the model, so displays show the previous
 * frame's values.
 */

#include <map>
#include <memory>
#include <string>
#include <vector>

class Mesh;
class VSSprite;
class CockpitDisplay;

class CockpitDisplays {
public:
    CockpitDisplays();
    ~CockpitDisplays();
    CockpitDisplays(const CockpitDisplays &) = delete;
    CockpitDisplays &operator=(const CockpitDisplays &) = delete;

    /// Puts `element` on the display for texture file `texture` (as named in the
    /// .cpt). `text_rows` (a VDU's TextRows) sizes its text to fit that many lines.
    /// With `backdrop`, each frame of the display starts from the mesh texture's own
    /// image (e.g. a radar's grid) instead of a dark screen. With `transparent`, the
    /// display is clear (alpha 0) where nothing is drawn, for a mesh material that
    /// blends, so text floats over what is behind it.
    void Attach(const VSSprite *element, const std::string &texture, int text_rows = 0, bool backdrop = false,
            bool transparent = false);
    /// Once the cockpit is loaded: finds the attached textures in the cockpit's
    /// meshes and makes them show their displays. Elements whose texture the
    /// meshes don't use stay on the screen (and a warning is logged).
    void Bind(const std::vector<Mesh *> &meshes);
    /// Puts the meshes' own textures back and forgets every display
    void Clear();

    /// The display `element` is on, or null when it is drawn on the screen
    CockpitDisplay *For(const VSSprite *element) const;
    /// The text rows given when `element` was attached (0 = none)
    int TextRowsFor(const VSSprite *element) const;

    /// End of frame, after ImGui has rendered: adds each display's text and
    /// hands the finished images to the cockpit meshes
    static void FinishFrame();

    /// A backdrop image, read from its file as RGBA rows (top row first)
    struct BackdropImage {
        int width = 0;
        int height = 0;
        std::vector<unsigned char> rgba;
    };

private:
    struct Attachment {
        std::string texture;
        int text_rows = 0;
        bool backdrop = false;
        bool transparent = false;
    };
    std::map<const VSSprite *, Attachment> attached_;
    std::map<std::string, BackdropImage> backdrop_images_;  // by lower-case file name
    std::map<std::string, std::unique_ptr<CockpitDisplay>> displays_;   // by lower-case file name
    std::map<const VSSprite *, CockpitDisplay *> by_element_;
};

/// While it exists, drawing (sprites, and TextPlane text) goes into `element`'s
/// display, if it has one; otherwise it does nothing. Draw the element inside
/// GFXHudMode as for the screen.
class DisplayScope {
public:
    DisplayScope(const CockpitDisplays *displays, const VSSprite *element);
    DisplayScope(const CockpitDisplays &displays, const VSSprite *element)
            : DisplayScope(&displays, element) {
    }
    ~DisplayScope();
    DisplayScope(const DisplayScope &) = delete;
    DisplayScope &operator=(const DisplayScope &) = delete;

    /// True when the element is drawn on a display rather than the screen
    bool OnDisplay() const {
        return display_ != nullptr;
    }

private:
    CockpitDisplay *display_ = nullptr;
    void *previous_target_ = nullptr;
};

#endif //VEGA_STRIKE_ENGINE_GFX_COCKPIT_DISPLAY_H

/*
 * cockpit_display.cpp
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

#include "gfx/cockpit_display.h"

#include <algorithm>
#include <cctype>
#include <set>
#include <utility>
#include <vector>

#include <boost/format.hpp>

#include "imgui.h"
#include "backends/imgui_impl_opengl3.h"

#include "gldrv/gl_globals.h"
#include "gldrv/gl_render_target.h"
#include "gfx/aux_texture.h"
#include "gfx/hud.h"
#include "gfx/sprite.h"
#include "gfx/vsimage.h"
#include "gfx_generic/mesh.h"
#include "src/gfxlib.h"
#include "src/vs_logging.h"

/// One texture on the cockpit mesh, drawn live
class CockpitDisplay {
public:
    std::string texture;
    int width = 0;
    int height = 0;
    /// Elements draw here, the right way up for drawing (top at clip-space +1)
    vsgl::RenderTarget draw;
    /// What the mesh samples: `draw` flipped to match how textures load from
    /// image files (their top row first)
    vsgl::RenderTarget shown;
    /// The mesh texture handles showing this display, with the GL texture each had
    std::vector<std::pair<int, unsigned int>> replaced;
    /// The mesh texture's own image, for displays that start each frame from it
    vsgl::RenderTarget backdrop;
    /// Clear (alpha 0) where nothing is drawn, rather than a dark screen
    bool transparent = false;
    /// This frame's text, rendered at the end of the frame
    std::unique_ptr<ImDrawList> text;
    TextPlane::Redirect redirect;
    bool drawn_this_frame = false;
};

#ifndef GL_TEXTURE_SRGB_DECODE_EXT
#define GL_TEXTURE_SRGB_DECODE_EXT 0x8A48
#define GL_SKIP_DECODE_EXT 0x8A4A
#endif

namespace {

/// Every cockpit's displays, for FinishFrame
std::set<CockpitDisplays *> g_all_displays;

std::string FileKey(const std::string &path) {
    std::string name = path;
    const size_t slash = name.find_last_of("/\\");
    if (slash != std::string::npos) {
        name = name.substr(slash + 1);
    }
    std::transform(name.begin(), name.end(), name.begin(), [](unsigned char c) {
        return static_cast<char>(std::tolower(c));
    });
    return name;
}

/// Does a texture's stored name refer to image file `key`? The stored name is the
/// lower-case file name with its folder in front, sometimes without a separator
/// (e.g. "orion-cockpit.cptvdu1.png"), so it is matched on how it ends.
bool NamesFile(const std::string &stored, const std::string &key) {
    const std::string name = FileKey(stored);
    return name.size() >= key.size() && name.compare(name.size() - key.size(), key.size(), key) == 0;
}

/// Reads image file `name` (looked for as textures are) into RGBA rows, top row first
bool ReadBackdrop(const std::string &name, CockpitDisplays::BackdropImage &image) {
    VSFileSystem::VSFile file;
    if (file.OpenReadOnly(name, VSFileSystem::TextureFile) > VSFileSystem::Ok) {
        VS_LOG(warning, (boost::format("Cockpit display %1%: can't open the image for its backdrop") % name));
        return false;
    }
    VSImage reader;
    unsigned char *data = reader.ReadImage(&file, nullptr, true, nullptr);
    file.Close();
    const int channels = reader.mode == VSImage::_24BITRGBA ? 4 : reader.mode == VSImage::_24BIT ? 3
            : (reader.mode == VSImage::_8BIT && !reader.palette) ? 1 : 0;
    if (!data || channels == 0 || reader.sizeX == 0 || reader.sizeY == 0) {
        VS_LOG(warning, (boost::format("Cockpit display %1%: the image for its backdrop isn't an 8-bit"
                " RGB, RGBA or grey image") % name));
        free(data);
        return false;
    }
    image.width = static_cast<int>(reader.sizeX);
    image.height = static_cast<int>(reader.sizeY);
    image.rgba.resize(static_cast<size_t>(image.width) * image.height * 4);
    for (size_t i = 0, n = static_cast<size_t>(image.width) * image.height; i < n; ++i) {
        const unsigned char *in = data + i * channels;
        unsigned char *out = &image.rgba[i * 4];
        out[0] = in[0];
        out[1] = channels >= 3 ? in[1] : in[0];
        out[2] = channels >= 3 ? in[2] : in[0];
        out[3] = channels == 4 ? in[3] : 255;
    }
    free(data);
    return true;
}

void ClearTarget(float r, float g, float b, float a) {
    GLfloat clear[4];
    glGetFloatv(GL_COLOR_CLEAR_VALUE, clear);
    glClearColor(r, g, b, a);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT | GL_STENCIL_BUFFER_BIT);
    glClearColor(clear[0], clear[1], clear[2], clear[3]);
}

/// Starts a display's frame: cleared to a dark screen, and a fresh text list
void StartDisplayFrame(CockpitDisplay &display) {
    ClearTarget(0, 0, 0, display.transparent ? 0.0f : 1.0f);
    if (display.backdrop.Valid()) {
        // The image is the way up textures load (top row first); `draw` is the other way up
        const GLboolean srgb = glIsEnabled(GL_FRAMEBUFFER_SRGB);
        glDisable(GL_FRAMEBUFFER_SRGB);
        glDisable(GL_SCISSOR_TEST);
        (*glBindFramebuffer_p)(GL_READ_FRAMEBUFFER, display.backdrop.DrawFramebuffer());
        (*glBindFramebuffer_p)(GL_DRAW_FRAMEBUFFER, display.draw.DrawFramebuffer());
        (*glBlitFramebuffer_p)(0, 0, display.backdrop.Width(), display.backdrop.Height(),
                0, display.height, display.width, 0, GL_COLOR_BUFFER_BIT, GL_LINEAR);
        if (srgb) {
            glEnable(GL_FRAMEBUFFER_SRGB);
        }
        vsgl::BindRenderTarget(&display.draw);
    }
    if (!display.text) {
        display.text = std::make_unique<ImDrawList>(ImGui::GetDrawListSharedData());
    }
    display.text->_ResetForNewFrame();
    display.text->PushClipRect(ImVec2(0, 0), ImVec2(static_cast<float>(display.width),
            static_cast<float>(display.height)));
    display.text->PushTexture(ImGui::GetIO().Fonts->TexRef);
    display.redirect.draw_list = display.text.get();
    display.redirect.width = static_cast<float>(display.width);
    display.redirect.height = static_cast<float>(display.height);
    display.drawn_this_frame = true;
}

/// Ends a display's frame: its text on top, then the flipped copy the mesh shows
void FinishDisplay(CockpitDisplay &display) {
    vsgl::RenderTarget *previous = vsgl::CurrentRenderTarget();
    vsgl::BindRenderTarget(&display.draw);
    ImDrawData *frame = ImGui::GetDrawData();
    if (display.text && display.text->CmdBuffer.Size > 0 && frame) {
        display.text->_PopUnusedDrawCmd();
        ImDrawData data;
        data.Valid = true;
        data.DisplayPos = ImVec2(0, 0);
        data.DisplaySize = ImVec2(static_cast<float>(display.width), static_cast<float>(display.height));
        data.FramebufferScale = ImVec2(1, 1);
        data.Textures = frame->Textures;    // the font atlas, already brought up to date this frame
        data.AddDrawList(display.text.get());
        if (data.TotalVtxCount > 0) {
            ImGui_ImplOpenGL3_RenderDrawData(&data);
        }
    }
    display.draw.Resolve();
    {   // DEBUG(speed text): remove once the Excalibur speed screens work
        static int debug_frames = 0;
        if ((debug_frames++ % 2400) < 12) {
            std::vector<unsigned char> px(static_cast<size_t>(display.width) * display.height * 4);
            (*glBindFramebuffer_p)(GL_READ_FRAMEBUFFER, display.draw.ResolvedFramebuffer());
            glPixelStorei(GL_PACK_ALIGNMENT, 1);
            glReadPixels(0, 0, display.width, display.height, GL_RGBA, GL_UNSIGNED_BYTE, px.data());
            int lit = 0;
            for (size_t i = 0; i < px.size(); i += 4) {
                lit += (px[i] > 40 || px[i + 1] > 40 || px[i + 2] > 40) ? 1 : 0;
            }
            VS_LOG(warning, (boost::format("DEBUG display %1%: %2%x%3% cmds=%4% vtx=%5% frame=%6% lit_pixels=%7%")
                    % display.texture % display.width % display.height
                    % (display.text ? display.text->CmdBuffer.Size : -1)
                    % (display.text ? display.text->VtxBuffer.Size : -1) % (frame != nullptr) % lit));
        }
    }

    // Copy the bytes upside down into the image the mesh samples
    const GLboolean srgb = glIsEnabled(GL_FRAMEBUFFER_SRGB);
    glDisable(GL_FRAMEBUFFER_SRGB);
    glDisable(GL_SCISSOR_TEST);
    (*glBindFramebuffer_p)(GL_READ_FRAMEBUFFER, display.draw.ResolvedFramebuffer());
    (*glBindFramebuffer_p)(GL_DRAW_FRAMEBUFFER, display.shown.DrawFramebuffer());
    (*glBlitFramebuffer_p)(0, 0, display.width, display.height, 0, display.height, display.width, 0,
            GL_COLOR_BUFFER_BIT, GL_NEAREST);
    if (srgb) {
        glEnable(GL_FRAMEBUFFER_SRGB);
    }
    vsgl::BindRenderTarget(previous);
    display.drawn_this_frame = false;
}

} // namespace

CockpitDisplays::CockpitDisplays() {
    g_all_displays.insert(this);
}

CockpitDisplays::~CockpitDisplays() {
    Clear();
    g_all_displays.erase(this);
}

void CockpitDisplays::Attach(const VSSprite *element, const std::string &texture, int text_rows, bool backdrop,
        bool transparent) {
    if (element && !texture.empty()) {
        const std::string key = FileKey(texture);
        attached_[element] = Attachment{key, text_rows, backdrop, transparent};
        if (backdrop && backdrop_images_.find(key) == backdrop_images_.end()) {
            BackdropImage image;
            if (ReadBackdrop(texture, image)) {
                backdrop_images_[key] = std::move(image);
            }
        }
    }
}

int CockpitDisplays::TextRowsFor(const VSSprite *element) const {
    auto found = attached_.find(element);
    return found == attached_.end() ? 0 : found->second.text_rows;
}

void CockpitDisplays::Bind(const std::vector<Mesh *> &meshes) {
    by_element_.clear();
    for (const auto &attached : attached_) {
        const std::string &key = attached.second.texture;
        auto found = displays_.find(key);
        if (found == displays_.end()) {
            // The mesh textures with this file name
            std::vector<int> handles;
            int width = 0;
            int height = 0;
            for (Mesh *mesh : meshes) {
                for (unsigned int i = 0; mesh && i < mesh->numTextures(); ++i) {
                    Texture *texture = mesh->texture(i);
                    if (!texture || texture->name < 0 || !NamesFile(texture->texfilename, key)) {
                        continue;
                    }
                    if (std::find(handles.begin(), handles.end(), texture->name) == handles.end()) {
                        handles.push_back(texture->name);
                        width = std::max<int>(width, texture->boundSizeX);
                        height = std::max<int>(height, texture->boundSizeY);
                    }
                }
            }
            if (handles.empty()) {
                std::string have;
                for (Mesh *mesh : meshes) {
                    for (unsigned int i = 0; mesh && i < mesh->numTextures(); ++i) {
                        Texture *texture = mesh->texture(i);
                        if (texture) {
                            have += (have.empty() ? "" : ", ") + FileKey(texture->texfilename)
                                    + (texture->name < 0 ? " (not loaded)" : "");
                        }
                    }
                }
                VS_LOG(warning, (boost::format("Cockpit display %1%: the cockpit mesh has no texture of that name"
                        " (it has: %2%); drawing its elements on the screen") % key % (have.empty() ? "none" : have)));
                displays_[key] = nullptr;
                continue;
            }
            const int max_size = std::min(4096, vsgl::MaxRenderTargetSize());
            auto display = std::make_unique<CockpitDisplay>();
            display->texture = key;
            display->width = std::max(64, std::min(width > 0 ? width : 512, max_size));
            display->height = std::max(64, std::min(height > 0 ? height : 512, max_size));
            vsgl::RenderTargetDesc desc;
            desc.width = display->width;
            desc.height = display->height;
            desc.color_format = vsgl::WindowColorFormat();
            desc.depth_stencil = true;      // a VDU can show a 3D view of the target
            vsgl::RenderTargetDesc shown_desc = desc;
            shown_desc.depth_stencil = false;
            if (!display->draw.Create(desc) || !display->shown.Create(shown_desc)) {
                VS_LOG(error, (boost::format("Cockpit display %1%: could not create a %2%x%3% image")
                        % key % display->width % display->height));
                displays_[key] = nullptr;
                continue;
            }
            // Meshes take their textures' bytes as they are: so too with this one
            if (shown_desc.color_format == GL_SRGB8_ALPHA8) {
                GLint bound = 0;
                glGetIntegerv(GL_TEXTURE_BINDING_2D, &bound);
                glBindTexture(GL_TEXTURE_2D, display->shown.ColorTexture());
                glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_SRGB_DECODE_EXT, GL_SKIP_DECODE_EXT);
                glBindTexture(GL_TEXTURE_2D, bound);
            }
            for (const auto &other : attached_) {
                display->transparent = display->transparent
                        || (other.second.texture == key && other.second.transparent);
            }
            // Start dark (or clear), until the first frame is drawn
            vsgl::RenderTarget *previous = vsgl::CurrentRenderTarget();
            vsgl::BindRenderTarget(&display->shown);
            ClearTarget(0, 0, 0, display->transparent ? 0.0f : 1.0f);
            vsgl::BindRenderTarget(previous);
            for (int handle : handles) {
                const unsigned int original = GFXTextureUseGLName(handle, display->shown.ColorTexture());
                display->replaced.emplace_back(handle, original);
            }
            // The image file itself as the backdrop. (The mesh's copy of it may be
            // compressed, and can't be drawn from, so the file was read for this.)
            auto image = backdrop_images_.find(key);
            if (image != backdrop_images_.end()) {
                vsgl::RenderTargetDesc backdrop_desc;
                backdrop_desc.width = image->second.width;
                backdrop_desc.height = image->second.height;
                backdrop_desc.color_format = GL_RGBA8;
                backdrop_desc.depth_stencil = false;
                if (display->backdrop.Create(backdrop_desc)) {
                    GLint bound = 0;
                    glGetIntegerv(GL_TEXTURE_BINDING_2D, &bound);
                    glBindTexture(GL_TEXTURE_2D, display->backdrop.ColorTexture());
                    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
                    // Row 0 (the image's top) at y = 0, as image files load
                    glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, image->second.width, image->second.height,
                            GL_RGBA, GL_UNSIGNED_BYTE, image->second.rgba.data());
                    glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
                    glBindTexture(GL_TEXTURE_2D, static_cast<GLuint>(bound));
                } else {
                    VS_LOG(warning, (boost::format("Cockpit display %1%: no room for its backdrop") % key));
                }
            }
            VS_LOG(info, (boost::format("Cockpit display %1%: %2%x%3%, on %4% mesh texture(s)")
                    % key % display->width % display->height % handles.size()));
            found = displays_.emplace(key, std::move(display)).first;
        }
        if (found->second) {
            by_element_[attached.first] = found->second.get();
        }
    }
}

void CockpitDisplays::Clear() {
    for (auto &entry : displays_) {
        if (!entry.second) {
            continue;
        }
        for (const auto &replaced : entry.second->replaced) {
            GFXTextureUseGLName(replaced.first, replaced.second);
        }
    }
    displays_.clear();
    by_element_.clear();
    attached_.clear();
}

CockpitDisplay *CockpitDisplays::For(const VSSprite *element) const {
    auto found = by_element_.find(element);
    return found == by_element_.end() ? nullptr : found->second;
}

void CockpitDisplays::FinishFrame() {
    for (CockpitDisplays *displays : g_all_displays) {
        for (auto &entry : displays->displays_) {
            if (entry.second && entry.second->drawn_this_frame) {
                FinishDisplay(*entry.second);
            }
        }
    }
}

DisplayScope::DisplayScope(const CockpitDisplays *displays, const VSSprite *element) {
    display_ = displays ? displays->For(element) : nullptr;
    if (!display_) {
        return;
    }
    previous_target_ = vsgl::CurrentRenderTarget();
    vsgl::BindRenderTarget(&display_->draw);
    if (!display_->drawn_this_frame) {
        StartDisplayFrame(*display_);
    }
    display_->redirect.rows = displays->TextRowsFor(element);
    TextPlane::SetRedirect(&display_->redirect);
}

DisplayScope::~DisplayScope() {
    if (!display_) {
        return;
    }
    TextPlane::SetRedirect(nullptr);
    vsgl::BindRenderTarget(static_cast<vsgl::RenderTarget *>(previous_target_));
}

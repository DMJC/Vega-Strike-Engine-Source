/*
 * hud.cpp
 *
 * Vega Strike - Space Simulation, Combat and Trading
 * Copyright (C) 2001-2026 The Vega Strike Contributors:
 * Project creator: Daniel Horn
 * Original development team: As listed in the AUTHORS file. Specifically: pyramid3d, ace123, dan_w, jacks, klaussfreire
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

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <vector>
#include <string>
#include <utility>

#include "configuration/configuration.h"
#include "gfx/hud.h"
#include "src/config_xml.h"
#include "gldrv/mouse_cursor.h"

#include "imgui.h"
#include <boost/format.hpp>  // DEBUG(speed text)
#include "src/vs_logging.h"  // DEBUG(speed text)
#include "gui/guidefs.h"


float getFontHeight() {
    return configuration().graphics.font_point_flt / configuration().graphics.resolution_y;
}

TextPlane::TextPlane(const GFXColor &c, const GFXColor &bgcol) {
    color = static_cast<ImU32>(c);
    background_color = static_cast<ImU32>(bgcol);
    myDims.i = 2;
    myDims.j = -2;
    myFontMetrics.Set(.06, .08, 0);
    SetPos(0, 0);
}

TextPlane::~TextPlane() = default;

int TextPlane::Draw(int offset) {
    return Draw(myText, offset, true, false, true);
}


static unsigned char HexToChar(char a) {
    if (a >= '0' && a <= '9') {
        return a - '0';
    } else if (a >= 'a' && a <= 'f') {
        return 10 + a - 'a';
    } else if (a >= 'A' && a <= 'F') {
        return 10 + a - 'A';
    }
    return 0;
}

static unsigned char TwoCharToByte(char a, char b) {
    return 16 * HexToChar(a) + HexToChar(b);
}

static float TwoCharToFloat(char a, char b) {
    return TwoCharToByte(a, b) / 255.;
}

static ImU32 MakeColorU32(float r, float g, float b, float a) {
    return IM_COL32(
        int(r * 255.0f),
        int(g * 255.0f),
        int(b * 255.0f),
        int(a * 255.0f));
}

static void FlushBuffer(std::vector<TextSegment>& segments, std::string& buffer, ImU32 currentColor) {
    if (buffer.empty()) {
        return;
    }

    TextSegment segment{buffer, currentColor};
    segments.emplace_back(segment);
    buffer.clear();
}


std::vector<TextLine> TextPlane::ParseText(const std::string& text, ImU32 default_color) {
    std::vector<TextLine> lines;
    std::vector<TextSegment> segments;

    ImU32 current_color = default_color;
    std::string buffer;
    std::string current_line;
    size_t lastWordSeparator = 0;
    size_t lastWordSeparatorInBuffer = 0;
    // Lines wrap at the box's width. myDims.i is the box's right edge and myDims.k its
    // left edge (see SetSize), so the width is their difference; measure it against
    // the same resolution Draw() positions the text with (the base letterbox when set).
    // we need a slight margin as otherwise some texts won't fit
    const float boxWidth = myDims.i - myDims.k;
    const float resX = (m_resW > 0.0f) ? m_resW : ImGui::GetIO().DisplaySize.x;
    float widthInPixels = Coordinates::normToPixelW(boxWidth, resX) * 1.05f;
    if(widthInPixels < 0) {
        widthInPixels = INFINITY;
    }

    // Can't use for-each because we need i to move forward and back
    for (size_t i = 0; i < text.size(); ++i) {
        char c = text[i];

        // '_' is rendered as space
        if (c == '_') {
            c = ' ';
        }

        if (c == ' ') {
            lastWordSeparator = i;
            lastWordSeparatorInBuffer = buffer.size();
        }

        // Color tag: #RRGGBB
        if (c == '#' && i + 6 < text.size()) {
            FlushBuffer(segments, buffer, current_color);

            float r = TwoCharToFloat(text[i + 1], text[i + 2]);
            float g = TwoCharToFloat(text[i + 3], text[i + 4]);
            float b = TwoCharToFloat(text[i + 5], text[i + 6]);

            if (r == 0 && g == 0 && b == 0)
                current_color = default_color;
            else
                current_color = MakeColorU32(r, g, b, 1.0);

            i += 6;
            lastWordSeparator = i;
            lastWordSeparatorInBuffer = 0;
            continue;
        }

        // Newline - either because of a newline char or because we are out of space
        const float currentSize = ImGui::CalcTextSize(current_line.c_str()).x;
        if(c=='\n' || currentSize > widthInPixels) {
            // if line is too wide and word not too long for the line
            if( currentSize > widthInPixels && lastWordSeparatorInBuffer > 0 ) {
                // clear the current incomplete word
                buffer.resize(lastWordSeparatorInBuffer);
                FlushBuffer(segments, buffer, current_color);
            } else if (c=='\n') {
                FlushBuffer(segments, buffer, current_color);
            }
            // keep color when we need to break the line becaus of length, otherwise reset
            if(c=='\n') {
                current_color = default_color;
            }

            TextLine line;
            line.width = currentSize;
            line.segments = segments;
            lines.emplace_back(line);
            segments.clear();
            current_line = "";

            if( currentSize > widthInPixels) {
                // we go one back to the last word separator to preserve the chars
                if( lastWordSeparatorInBuffer > 0 ) {
                    i = lastWordSeparator;
                } else {
                    i--;
                }
                
            }
            lastWordSeparator = i;
            lastWordSeparatorInBuffer = 0;

            continue;
        }

        // Tabs are kept as-is (rendering decides width)
        // if (c == '\t') {
        //     flush();
        //     result.emplace_back("\t", currentColor);
        //     continue;
        // }

        // Normal character (includes tabs but not including newline)
        buffer.push_back(c);
        current_line.push_back(c);
    }

    FlushBuffer(segments, buffer, current_color);
    TextLine line;
    line.segments = segments;
    lines.emplace_back(line);
    return lines;
}

// TODO: move to gui library/utilities
bool isTransparent(ImU32 color) {
    return ((color >> IM_COL32_A_SHIFT) & 0xFF) == 0;
}

// Draw background
/*if (!automatte && drawbg) {
    GFXColorf(this->bgcol);
    DrawSquare(col, this->myDims.i, row - rowheight * .25, row + rowheight);
}*/

/*if (!automatte && drawbg) {
    GFXColorf(this->bgcol);
    DrawSquare(col, this->myDims.i, row - rowheight * .25, row + rowheight * .75);
}*/

void drawBackground(ImDrawList* draw_list, ImU32 background_color, 
                    ImVec2 position, ImVec2 size, bool automatte) {
    //const ImVec2 pad(4.0f, 2.0f); // TODO: make this variable
}

void drawBackgroundAroundText(ImDrawList* draw_list, ImU32 background_color, 
                              ImVec2 position, std::string text, bool automatte) {
    ImVec2 text_size = ImGui::CalcTextSize(text.c_str());                        
    drawBackground(draw_list, background_color, position, text_size, automatte);
}



float TextPlane::GetTextWidth(const std::string &text) {
    float widest = 0.0f;
    for (const TextLine &line : ParseText(text, color)) {
        float width = 0.0f;
        for (const TextSegment &segment : line.segments) {
            width += ImGui::CalcTextSize(segment.text.c_str()).x;
        }
        widest = std::max(widest, width);
    }
    const float res_w = (m_resW > 0.0f && m_resH > 0.0f) ? m_resW : ImGui::GetIO().DisplaySize.x;
    return res_w > 0.0f ? widest * 2.0f / res_w : 0.0f;
}

namespace {
const TextPlane::Redirect *g_text_redirect = nullptr;
}

void TextPlane::SetRedirect(const Redirect *redirect) {
    g_text_redirect = redirect;
}

int TextPlane::Draw(const string &newText, int offset, bool start_lower, bool force_highquality, bool automatte) {
    // Anchor: when a per-text resolution is set, map normalized coords against it and
    // shift by the letterbox offset; otherwise use the legacy native-pixel mapping.
    float anchor_x = 0.0f, anchor_y = 0.0f;
    if (m_resW > 0.0f && m_resH > 0.0f) {
        anchor_x = Coordinates::normToPixelX(myDims.k, m_resW) + m_offX;
        anchor_y = Coordinates::normToPixelY(myFontMetrics.k, m_resH) + m_offY;
    } else {
        std::pair<int,int> native = CalculateAbsoluteXY(myDims.k, myFontMetrics.k);
        anchor_x = static_cast<float>(native.first);
        anchor_y = static_cast<float>(native.second);
    }
    // On a cockpit display (see SetRedirect) the text goes into the display's own
    // draw list, placed in its pixels and sized to fit it
    const Redirect *redirect = g_text_redirect;
    float font_px = 0.0f;
    if (redirect) {
        anchor_x = (myDims.k + 1.0f) * 0.5f * redirect->width;
        anchor_y = (1.0f - myFontMetrics.k) * 0.5f * redirect->height;
        if (redirect->rows > 0) {
            font_px = std::fabs(myFontMetrics.k - myDims.j) * 0.5f * redirect->height / redirect->rows;
        } else {
            font_px = std::fabs(myFontMetrics.j) * 0.5f * redirect->height;
        }
        font_px = std::max(6.0f, font_px);
        static int debug_draws = 0;     // DEBUG(speed text): remove once the Excalibur speed screens work
        if (redirect->rows == 0 && (debug_draws++ % 1200) == 0) {
            VS_LOG(warning, (boost::format("DEBUG redirected text '%1%': display %2%x%3%, anchor %4%,%5%, font %6%px (ImGui font %7%), color %8$08x")
                    % newText % redirect->width % redirect->height % anchor_x % anchor_y % font_px % ImGui::GetFontSize() % color));
        }
    }
    const float scale = (redirect && ImGui::GetFontSize() > 0.0f) ? font_px / ImGui::GetFontSize() : 1.0f;
    auto measure = [scale](const char *s) {
        const ImVec2 size = ImGui::CalcTextSize(s);
        return ImVec2(size.x * scale, size.y * scale);
    };
    ImVec2 position(anchor_x, anchor_y);

    std::vector<TextLine> lines = ParseText(newText, color);
    {   // DEBUG(nav colours): remove once the Nav VDU shows red/yellow
        static int nav_debug_draws = 0;
        if (newText.find("Destination") != std::string::npos && (nav_debug_draws++ % 600) == 0) {
            std::string dump;
            for (const TextLine &l : lines) {
                for (const TextSegment &s : l.segments) {
                    dump += (boost::format("[%08x '%s'] ") % s.color % s.text).str();
                }
            }
            VS_LOG(warning, (boost::format("DEBUG nav text: redirect=%1% default=%2$08x segments: %3%")
                    % (redirect != nullptr) % color % dump));
        }
    }
    ImVec2 text_size;
    ImDrawList* draw_list = redirect ? redirect->draw_list : ImGui::GetBackgroundDrawList();
    const ImVec2 pad(4.0f * scale, 2.0f * scale); // TODO: make this variable
    
    // Move one line up if not start_lower 
    if(!start_lower) {
        // Calculate dummy line, otherwise, text might move several lines down
        text_size = measure("hello world");
        position.y -= text_size.y;
    }

    // Clipping coords to avoid overrunning text
    // ImVec4 clipRect(position.x, position.y - 5, position.x + Coordinates::normToPixelW(myDims.i), position.y + Coordinates::normToPixelH(myDims.y) + 10);
    // debug rectangle for clipping
    // ImGui::GetForegroundDrawList()->AddRect(ImVec2(clipRect.x, clipRect.y), ImVec2(clipRect.z, clipRect.w), IM_COL32(255, 0, 0, 255));

    for (TextLine& line : lines) {
        for(TextSegment& segment : line.segments) {
            text_size = measure(segment.text.c_str());

            // Background rectangle
            if(!isTransparent(background_color) && !automatte) {
                // Need these because we pass a reference
                // Need explicit construction because ImVec2 did not overload arithmetic operators
                // TODO: add this to imgui
                
                const ImVec2 start_position(position.x - pad.x, position.y - pad.y);
                const ImVec2 end_position(position.x + text_size.x + pad.x, position.y +text_size.y + pad.y);
                draw_list->AddRectFilled(
                    start_position,
                    end_position,
                    background_color,
                    0.0f // No rounded borders
                );

            }

            // FIXME last param should be proper cliprect
            draw_list->AddText(redirect ? ImGui::GetFont() : nullptr, redirect ? font_px : 0.0f, position,
                    segment.color, segment.text.c_str(), nullptr, 0.0f, nullptr);
             
            position.x += text_size.x;
        }

        if(line.segments.empty()) {
           text_size = measure("hello world"); 
        }

        position.y += text_size.y;
        position.x = anchor_x;
    }

    return 1;
}


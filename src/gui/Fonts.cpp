// rebound-gui: a graphical interface for the REBOUND N-body integrator.
// Copyright (C) 2026 crespinl
//
// This program is free software: you can redistribute it and/or modify
// it under the terms of the GNU General Public License as published by
// the Free Software Foundation, either version 3 of the License, or
// (at your option) any later version.
//
// This program is distributed in the hope that it will be useful,
// but WITHOUT ANY WARRANTY; without even the implied warranty of
// MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
// GNU General Public License for more details.
//
// You should have received a copy of the GNU General Public License
// along with this program.  If not, see <https://www.gnu.org/licenses/>.
//
// SPDX-License-Identifier: GPL-3.0-or-later

#include "gui/Fonts.hpp"

#include <imgui.h>

namespace rgui::fonts
{
namespace
{
// Generated at build time from the file set by REBOUND_GUI_FONT. Defines
// interface_font_compressed_data and interface_font_compressed_size.
#include "InterfaceFont.inl"
} // namespace

void load_interface_font(ImGuiIO& io)
{
    // REBOUND_GUI_FONT_SIZE may be written as an integer or a decimal number in
    // CMake, so it is converted here rather than suffixed with 'f'.
    constexpr auto font_size = static_cast<float>(REBOUND_GUI_FONT_SIZE);

    // The size given here becomes style.FontSizeBase on the first frame; DPI
    // scaling is applied separately through style.FontScaleDpi.
    ImFont* const font = io.Fonts->AddFontFromMemoryCompressedTTF(interface_font_compressed_data,
        static_cast<int>(interface_font_compressed_size), font_size);
    if (font == nullptr)
        io.Fonts->AddFontDefault();
}
} // namespace rgui::fonts

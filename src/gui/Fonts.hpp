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

#pragma once

struct ImGuiIO;

namespace rgui::fonts
{
/// Loads the interface font embedded at build time (see fonts/ and the
/// REBOUND_GUI_FONT / REBOUND_GUI_FONT_SIZE CMake options) and makes it the
/// default ImGui font. Must be called after ImGui::CreateContext().
void load_interface_font(ImGuiIO& io);
} // namespace rgui::fonts

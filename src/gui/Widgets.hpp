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

#include <imgui.h>

#include <array>
#include <numbers>
#include <optional>
#include <span>
#include <string>
#include <string_view>

// Numeric inputs that show their unit to the right of the field, outside of the
// edited text: [ value ] unit  Label. The field, the unit and the label share the
// current item width, so labels stay aligned with the other widgets.
namespace rgui::widgets
{

// A unit the user can pick to display and type a value in.
// displayed value = stored value * scale.
struct DisplayUnit
{
    std::string_view name;
    double scale;
};

// Angles are stored in radians.
inline constexpr std::array angle_units {
    DisplayUnit { "deg", 180.0 / std::numbers::pi },
    DisplayUnit { "rad", 1.0 },
};

// An empty unit draws a plain numeric input.
bool input_double(char const* label, double& value, std::string_view unit = {}, char const* format = "%.10g");

// Three components labelled x, y, z. Room is kept for `reserve_unit` if it is wider
// than `unit`: give rows shown together the same one so that their components line up.
bool input_double3(char const* label, std::array<double, 3>& value, std::string_view unit = {},
    std::string_view reserve_unit = {}, char const* format = "%.10g");

// The unit is a drop-down list: the value is converted for display and editing.
// The chosen unit is remembered per widget.
bool input_double_units(char const* label, double& value, std::span<DisplayUnit const> units,
    char const* format = "%.10g");

// Double-clicking the slider sets it to `reset_value`, if given.
bool slider_double(char const* label, double& value, double min, double max, std::string_view unit,
    char const* format = "%.3g", ImGuiSliderFlags flags = ImGuiSliderFlags_None,
    std::optional<double> reset_value = std::nullopt);

// Looks like ImGui::Text (in the current text color), but the user can select
// it with the mouse and copy it with Ctrl+C. `id` must be unique in the window.
void selectable_text(char const* id, std::string const& text);

} // namespace rgui::widgets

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

#include "core/SimulationSetup.hpp"

#include <cstddef>
#include <optional>

namespace rgui
{

struct SetupPanelState
{
    std::optional<std::size_t> selected_body;
    int preset_index = 0;
};

struct SetupPanelResult
{
    bool changed = false; // the setup was edited
    // The user asked to load this preset. The panel does not replace the setup
    // itself: the application first asks about unsaved changes.
    std::optional<std::size_t> preset_requested;
};

// Editor for the initial conditions, integrator and physics options.
SetupPanelResult draw_setup_panel(SimulationSetup& setup, SetupPanelState& state);

} // namespace rgui

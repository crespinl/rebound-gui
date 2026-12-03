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

#include "core/Simulation.hpp"
#include "core/SimulationSetup.hpp"

#include <nlohmann/json.hpp>

#include <expected>
#include <filesystem>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace rgui
{

// Project files (.rgproj) are JSON documents holding everything needed to
// resume a session exactly where it was left:
// - the setup being edited and the one the current simulation was built from,
// - the exact current state of the simulation in REBOUND's binary format
//   (base64), so that the integration continues bit for bit,
// - the conservation reference values (energy and angular momentum at t0),
// - particle colors,
// - a free-form "gui" object (view, playback and export settings) that the
//   interface fills in.
inline constexpr std::string_view project_extension = "rgproj";
inline constexpr int project_format_version = 1;

struct Project
{
    SimulationSetup setup;        // being edited (used by "Reset")
    SimulationSetup applied_setup; // initial conditions of the saved simulation

    struct State
    {
        std::string rebound; // REBOUND binary data
        Simulation::ConservationReference reference;
        std::map<std::string, Color> colors; // by particle name
    };
    std::optional<State> state; // empty if there was no valid simulation

    nlohmann::json gui = nlohmann::json::object();

    // Fill `state` from a simulation.
    void capture(Simulation const& simulation);
    // Rebuild the simulation stored in `state`. Non fatal problems are appended to `notes`.
    std::expected<Simulation, std::string> restore(std::vector<std::string>& notes) const;
};

nlohmann::json project_to_json(Project const& project);
// Non fatal problems (e.g. newer format, other REBOUND version) are appended to `notes`.
std::expected<Project, std::string> project_from_json(nlohmann::json const& json, std::vector<std::string>& notes);

// The file is written to a temporary file first, then renamed: an existing
// project is never left half written.
std::expected<void, std::string> save_project(std::filesystem::path const& path, Project const& project);
std::expected<Project, std::string> load_project(std::filesystem::path const& path, std::vector<std::string>& notes);

// The shortest decimal value that reads back as `value` (0.36f is written
// 0.36 instead of 0.36000001430511475).
double json_float(float value);
nlohmann::json json_color(Color const& color);

// JSON conversions, also usable by the interface (e.g. copy/paste of a setup).
void to_json(nlohmann::json& json, SimulationSetup const& setup);
void from_json(nlohmann::json const& json, SimulationSetup& setup);

} // namespace rgui

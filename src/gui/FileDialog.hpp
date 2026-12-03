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

#include <expected>
#include <filesystem>
#include <optional>
#include <span>
#include <string>
#include <string_view>

struct GLFWwindow;

namespace rgui::fileDialog
{

struct Filter
{
    char const* name; // e.g. "REBOUND GUI project"
    char const* spec; // comma separated extensions without dot, e.g. "bin,sa"
};

// Native file dialogs (nativefiledialog-extended): the system dialog on
// Windows and macOS, the desktop's own dialog (xdg-desktop-portal) on Linux.
// Dialogs are modal and block until the user answers.

// Call once after the window was created; dialogs are attached to it.
void initialize(GLFWwindow* window);
void shutdown();
// False if the program was built without dialogs or initialization failed:
// the interface then lets users type paths.
bool available();

// An empty optional means the user cancelled.
using Result = std::expected<std::optional<std::filesystem::path>, std::string>;

Result open(std::string_view title, std::span<Filter const> filters, std::filesystem::path const& start = {});
// `suggested` gives the initial directory and file name.
Result save(std::string_view title, std::span<Filter const> filters, std::filesystem::path const& suggested = {});
Result pick_folder(std::string_view title, std::filesystem::path const& start = {});

} // namespace rgui::fileDialog

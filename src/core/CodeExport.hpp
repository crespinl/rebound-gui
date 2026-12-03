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

#include <string>

namespace rgui
{

struct CodeExportOptions
{
    double integrate_until = 100.0; // the generated script integrates up to this time
    bool include_output = true;     // print time and energy error at the end
};

// A standalone Python script using the `rebound` package that recreates the
// simulation described by `setup`.
std::string export_python(SimulationSetup const& setup, CodeExportOptions const& options = {});

// A standalone C `problem.c` using the REBOUND C library.
std::string export_c(SimulationSetup const& setup, CodeExportOptions const& options = {});

} // namespace rgui

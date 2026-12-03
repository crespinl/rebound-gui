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

#include <array>
#include <string_view>

namespace rgui
{

// REBOUND itself is unit-less: only the value of G matters. A unit system is a
// convenient way to pick G and to label quantities in the interface.
enum class UnitSystem
{
    Code,       // G = 1, dimensionless
    AuYearMsun, // G = 4 pi^2
    AuDayMsun,  // G = k^2 (Gaussian gravitational constant)
    SI,         // G = 6.674e-11
    Custom,     // user given G
};

struct UnitInfo
{
    UnitSystem system;
    std::string_view name;
    std::string_view length;
    std::string_view time;
    std::string_view mass;
    double g;
};

inline constexpr std::array unit_systems {
    UnitInfo { UnitSystem::Code, "Code units (G = 1)", "", "", "", 1.0 },
    UnitInfo { UnitSystem::AuYearMsun, "AU, yr, Msun", "AU", "yr", "Msun", 0.01720209895 * 0.01720209895 * 365.25 * 365.25 },
    UnitInfo { UnitSystem::AuDayMsun, "AU, day, Msun", "AU", "day", "Msun", 0.01720209895 * 0.01720209895 },
    UnitInfo { UnitSystem::SI, "SI (m, s, kg)", "m", "s", "kg", 6.67430e-11 },
    UnitInfo { UnitSystem::Custom, "Custom G", "", "", "", 1.0 },
};

UnitInfo const& unit_info(UnitSystem system);

} // namespace rgui

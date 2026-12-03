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

#include "core/SimulationSetup.hpp"

#include <algorithm>
#include <cmath>
#include <format>
#include <ranges>

namespace rgui
{

IntegratorDescription const& integrator_description(IntegratorType type)
{
    auto const it = std::ranges::find(integrator_descriptions, type, &IntegratorDescription::type);
    return it != integrator_descriptions.end() ? *it : integrator_descriptions.front();
}

std::optional<std::size_t> SimulationSetup::active_particle_count() const
{
    auto const is_massive = [](BodySpec const& b) { return b.mass != 0.0; };
    auto const first_massless = std::ranges::find_if_not(bodies, is_massive);
    if (first_massless == bodies.end())
        return std::nullopt; // no test particles
    if (std::ranges::any_of(first_massless, bodies.end(), is_massive))
        return std::nullopt; // test particles are interleaved with massive ones
    return static_cast<std::size_t>(std::ranges::distance(bodies.begin(), first_massless));
}

std::vector<std::string> SimulationSetup::validate() const
{
    std::vector<std::string> issues;

    if (!std::isfinite(g) || g <= 0.0)
        issues.emplace_back("The gravitational constant G must be positive.");

    if (!std::isfinite(integrator.dt) || integrator.dt <= 0.0)
        issues.emplace_back("The timestep must be positive.");
    if (softening < 0.0)
        issues.emplace_back("The softening length cannot be negative.");

    if (integrator.type == IntegratorType::Mercurius && collision == CollisionDetection::Line)
        issues.emplace_back("MERCURIUS only supports the 'Direct' collision search.");
    if (collision != CollisionDetection::None
        && std::ranges::none_of(bodies, [](BodySpec const& b) { return b.radius > 0.0; }))
        issues.emplace_back("Collision detection is on but no body has a non-zero radius.");

    for (auto const [i, body] : std::views::enumerate(bodies))
    {
        auto const label = body.name.empty() ? std::format("Body #{}", i) : std::format("Body #{} ({})", i, body.name);

        if (body.mass < 0.0)
            issues.emplace_back(std::format("{}: mass cannot be negative.", label));
        if (body.radius < 0.0)
            issues.emplace_back(std::format("{}: radius cannot be negative.", label));
        if (body.mode != BodyInitMode::Orbital)
            continue;

        if (i == 0)
            issues.emplace_back(std::format("{}: the first body needs Cartesian coordinates (there is no primary).", label));
        if (body.primary != primary_jacobi && (body.primary < 0 || body.primary >= i))
            issues.emplace_back(std::format("{}: the primary must be a body defined before it.", label));
        if (body.e < 0.0)
            issues.emplace_back(std::format("{}: eccentricity cannot be negative.", label));
        if (body.e == 1.0)
            issues.emplace_back(std::format("{}: parabolic orbits (e = 1) are not supported.", label));
        if (body.e < 1.0 && body.a <= 0.0)
            issues.emplace_back(std::format("{}: bound orbits (e < 1) need a > 0.", label));
        if (body.e > 1.0 && body.a >= 0.0)
            issues.emplace_back(std::format("{}: hyperbolic orbits (e > 1) need a < 0.", label));
        if (body.e > 1.0 && body.anomaly_type == AnomalyType::True
            && std::cos(body.anomaly) <= -1.0 / body.e)
            issues.emplace_back(std::format("{}: this true anomaly is not reachable on the hyperbola.", label));
    }

    return issues;
}

Color default_color(std::size_t index)
{
    static constexpr std::array palette {
        Color { 0.36f, 0.62f, 0.95f },
        Color { 0.95f, 0.55f, 0.25f },
        Color { 0.45f, 0.80f, 0.45f },
        Color { 0.90f, 0.35f, 0.40f },
        Color { 0.70f, 0.50f, 0.90f },
        Color { 0.30f, 0.80f, 0.80f },
        Color { 0.95f, 0.80f, 0.30f },
        Color { 0.85f, 0.55f, 0.75f },
    };
    return palette[index % palette.size()];
}

} // namespace rgui

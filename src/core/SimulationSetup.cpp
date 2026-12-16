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

SabaTypeInfo const& saba_type_info(SabaType type)
{
    auto const it = std::ranges::find(saba_types, type, &SabaTypeInfo::type);
    return it != saba_types.end() ? *it : *std::ranges::find(saba_types, SabaType::SABA10_6_4, &SabaTypeInfo::type);
}

std::array<double, 3> BoundarySettings::box_size() const
{
    return { root_size * root_boxes[0], root_size * root_boxes[1], root_size * root_boxes[2] };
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

    // Integrator options (same rules as REBOUND, checked before it reports errors).
    switch (integrator.type)
    {
    case IntegratorType::IAS15:
        if (!(integrator.ias15_epsilon >= 0.0))
            issues.emplace_back("IAS15's epsilon cannot be negative.");
        if (!(integrator.ias15_min_dt >= 0.0))
            issues.emplace_back("IAS15's minimum timestep cannot be negative.");
        break;
    case IntegratorType::WHFast:
        if (!std::ranges::contains(whfast_corrector_orders, integrator.whfast_corrector))
            issues.emplace_back("WHFast's symplectic corrector must be of order 0, 3, 5, 7, 11 or 17.");
        if (integrator.whfast_corrector != 0 && integrator.whfast_coordinates == WHFastCoordinates::WHDS)
            issues.emplace_back("WHFast's symplectic correctors do not support WHDS coordinates.");
        if (integrator.whfast_kernel != WHFastKernel::Default && integrator.whfast_coordinates != WHFastCoordinates::Jacobi)
            issues.emplace_back("WHFast's non-default kernels need Jacobi coordinates.");
        if (integrator.whfast_keep_unsynchronized && integrator.whfast_safe_mode)
            issues.emplace_back("WHFast's 'keep unsynchronized' option needs safe mode off.");
        break;
    case IntegratorType::TRACE:
        if (integrator.trace_peri_switching == TracePeriSwitching::Default && !(integrator.trace_peri_crit_eta > 0.0))
            issues.emplace_back("TRACE's pericenter criterion (eta) must be positive.");
        [[fallthrough]];
    case IntegratorType::Mercurius:
        if (!(integrator.hybrid_r_crit_hill > 0.0))
            issues.emplace_back("The critical radius (in Hill radii) must be positive.");
        break;
    case IntegratorType::Leapfrog:
        if (!std::ranges::contains(leapfrog_orders, integrator.leapfrog_order))
            issues.emplace_back("Leapfrog's order must be 2, 4, 6 or 8.");
        break;
    case IntegratorType::BS:
        if (!(integrator.bs_eps_rel >= 0.0) || !(integrator.bs_eps_abs >= 0.0))
            issues.emplace_back("Bulirsch-Stoer's tolerances cannot be negative.");
        if (!(integrator.bs_min_dt >= 0.0) || !(integrator.bs_max_dt >= 0.0))
            issues.emplace_back("Bulirsch-Stoer's minimum and maximum timesteps cannot be negative (0 = no limit).");
        else if (integrator.bs_min_dt > 0.0 && integrator.bs_max_dt > 0.0 && integrator.bs_min_dt > integrator.bs_max_dt)
            issues.emplace_back("Bulirsch-Stoer's minimum timestep is larger than its maximum timestep.");
        break;
    case IntegratorType::SABA:
        if (std::ranges::find(saba_types, integrator.saba_type, &SabaTypeInfo::type) == saba_types.end())
            issues.emplace_back("Unknown SABA method.");
        if (integrator.saba_keep_unsynchronized && integrator.saba_safe_mode)
            issues.emplace_back("SABA's 'keep unsynchronized' option needs safe mode off.");
        break;
    case IntegratorType::EOS:
        if (integrator.eos_n < 1)
            issues.emplace_back("EOS needs at least one inner step.");
        if (static_cast<std::size_t>(integrator.eos_phi0) >= eos_scheme_names.size()
            || static_cast<std::size_t>(integrator.eos_phi1) >= eos_scheme_names.size())
            issues.emplace_back("Unknown EOS splitting scheme.");
        break;
    case IntegratorType::JANUS:
        if (!std::ranges::contains(janus_orders, integrator.janus_order))
            issues.emplace_back("JANUS's order must be 2, 4, 6, 8 or 10.");
        if (!(integrator.janus_scale_pos > 0.0) || !(integrator.janus_scale_vel > 0.0)
            || !std::isfinite(integrator.janus_scale_pos) || !std::isfinite(integrator.janus_scale_vel))
            issues.emplace_back("JANUS's position and velocity scales must be positive.");
        // JANUS integrates integer copies of the particles: changes made to
        // the floating point particles (bounces) would be ignored.
        if (collision != CollisionDetection::None && collision_resolution == CollisionResolution::HardSphere)
            issues.emplace_back("JANUS does not support hard sphere collisions (the bounces would be lost).");
        break;
    }

    if (integrator.type == IntegratorType::Mercurius && collision == CollisionDetection::Line)
        issues.emplace_back("MERCURIUS only supports the 'Direct' collision search.");
    if (collision != CollisionDetection::None
        && std::ranges::none_of(bodies, [](BodySpec const& b) { return b.radius > 0.0; }))
        issues.emplace_back("Collision detection is on but no body has a non-zero radius.");

    if (boundary.type != BoundaryCondition::None)
    {
        if (!std::isfinite(boundary.root_size) || boundary.root_size <= 0.0)
            issues.emplace_back("The size of the simulation box must be positive.");
        if (std::ranges::any_of(boundary.root_boxes, [](int n) { return n < 1; }))
            issues.emplace_back("The box needs at least one root box along each axis.");
    }
    if (boundary.type == BoundaryCondition::Periodic)
    {
        if (std::ranges::any_of(boundary.ghost_boxes, [](int n) { return n < 0; }))
            issues.emplace_back("The number of ghost boxes cannot be negative.");
        // WHFast, SABA, EOS and the hybrid integrators work in heliocentric or
        // Jacobi coordinates with their own gravity, and JANUS on integer
        // copies of the particles: wrapping positions breaks them.
        auto const t = integrator.type;
        if (t != IntegratorType::IAS15 && t != IntegratorType::Leapfrog && t != IntegratorType::BS)
            issues.emplace_back(std::format("{} does not support periodic boundaries. Use IAS15, Leapfrog or "
                                            "Bulirsch-Stoer.",
                integrator_description(t).label));
        // REBOUND's compensated summation does not loop over ghost boxes.
        if (gravity == GravityMode::Compensated && std::ranges::any_of(boundary.ghost_boxes, [](int n) { return n > 0; }))
            issues.emplace_back("Compensated gravity ignores ghost boxes: use basic gravity with periodic boundaries.");
    }

    if (chaos.megno)
    {
        // Restrictions of REBOUND's variational equations.
        auto const t = integrator.type;
        if (!supports_megno(t))
            issues.emplace_back(std::format("MEGNO needs IAS15 or WHFast (REBOUND does not compute it with {}).",
                integrator_description(t).label));
        if (t == IntegratorType::WHFast && integrator.whfast_coordinates != WHFastCoordinates::Jacobi)
            issues.emplace_back("MEGNO with WHFast needs Jacobi coordinates.");
        if (t == IntegratorType::WHFast && !integrator.whfast_safe_mode)
            issues.emplace_back("MEGNO with WHFast needs safe mode.");
        if (t == IntegratorType::WHFast && integrator.whfast_kernel != WHFastKernel::Default)
            issues.emplace_back("MEGNO with WHFast needs the default kernel.");
        if (t == IntegratorType::WHFast && integrator.whfast_corrector2)
            issues.emplace_back("MEGNO with WHFast does not support the second corrector.");
        if (gravity == GravityMode::Compensated && t != IntegratorType::WHFast)
            issues.emplace_back("MEGNO needs basic gravity: REBOUND has no compensated variational gravity.");
        // Removing particles is impossible with variational particles, and
        // collision kicks are not part of the variational equations.
        if (collision != CollisionDetection::None && collision_resolution != CollisionResolution::Halt)
            issues.emplace_back("MEGNO only works without collisions or with the 'Halt simulation' resolution.");
        // Open boundaries remove particles; the variational gravity ignores ghost boxes.
        if (boundary.type != BoundaryCondition::None)
            issues.emplace_back("MEGNO does not support boundary conditions.");
    }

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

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

#include "core/Presets.hpp"

#include <array>
#include <format>
#include <numbers>
#include <random>

namespace rgui
{

namespace
{

constexpr double deg = std::numbers::pi / 180.0;

BodySpec cartesian(std::string name, double mass, std::array<double, 3> position, std::array<double, 3> velocity,
    Color color, double radius = 0.0)
{
    BodySpec b;
    b.name = std::move(name);
    b.mass = mass;
    b.radius = radius;
    b.color = color;
    b.mode = BodyInitMode::Cartesian;
    b.position = position;
    b.velocity = velocity;
    return b;
}

struct Elements
{
    double a = 1.0, e = 0.0, inc = 0.0, big_omega = 0.0, omega = 0.0, anomaly = 0.0;
    AnomalyType anomaly_type = AnomalyType::True;
    int primary = primary_jacobi;
};

BodySpec orbital(std::string name, double mass, Elements const& el, Color color, double radius = 0.0)
{
    BodySpec b;
    b.name = std::move(name);
    b.mass = mass;
    b.radius = radius;
    b.color = color;
    b.mode = BodyInitMode::Orbital;
    b.primary = el.primary;
    b.a = el.a;
    b.e = el.e;
    b.inc = el.inc;
    b.big_omega = el.big_omega;
    b.omega = el.omega;
    b.anomaly = el.anomaly;
    b.anomaly_type = el.anomaly_type;
    return b;
}

SimulationSetup in_au_year_msun(SimulationSetup setup)
{
    setup.units = UnitSystem::AuYearMsun;
    setup.g = unit_info(UnitSystem::AuYearMsun).g;
    return setup;
}

// ---------------------------------------------------------------------
// Solar system at J2000, from the mean Keplerian elements of
// E. M. Standish, "Keplerian Elements for Approximate Positions of the
// Major Planets" (JPL). Heliocentric ecliptic elements.
// ---------------------------------------------------------------------
struct PlanetData
{
    std::string_view name;
    double mass;                                                 // Msun
    double radius;                                               // AU
    double a, e, inc, mean_longitude, longitude_perihelion, big_omega; // AU, -, degrees
    Color color;
};

constexpr std::array planets {
    PlanetData { "Mercury", 1.6601e-7, 1.631e-5, 0.38709927, 0.20563593, 7.00497902, 252.25032350, 77.45779628,
        48.33076593, { 0.65f, 0.62f, 0.60f } },
    PlanetData { "Venus", 2.4478e-6, 4.045e-5, 0.72333566, 0.00677672, 3.39467605, 181.97909950, 131.60246718,
        76.67984255, { 0.93f, 0.80f, 0.55f } },
    PlanetData { "Earth", 3.0404e-6, 4.259e-5, 1.00000261, 0.01671123, -0.00001531, 100.46457166, 102.93768193,
        0.0, { 0.30f, 0.55f, 0.95f } },
    PlanetData { "Mars", 3.2272e-7, 2.266e-5, 1.52371034, 0.09339410, 1.84969142, -4.55343205, -23.94362959,
        49.55953891, { 0.90f, 0.40f, 0.25f } },
    PlanetData { "Jupiter", 9.5479e-4, 4.779e-4, 5.20288700, 0.04838624, 1.30439695, 34.39644051, 14.72847983,
        100.47390909, { 0.85f, 0.70f, 0.55f } },
    PlanetData { "Saturn", 2.8589e-4, 4.028e-4, 9.53667594, 0.05386179, 2.48599187, 49.95424423, 92.59887831,
        113.66242448, { 0.92f, 0.83f, 0.60f } },
    PlanetData { "Uranus", 4.3662e-5, 1.709e-4, 19.18916464, 0.04725744, 0.77263783, 313.23810451, 170.95427630,
        74.01692503, { 0.60f, 0.85f, 0.90f } },
    PlanetData { "Neptune", 5.1514e-5, 1.655e-4, 30.06992276, 0.00859048, 1.77004347, -55.12002969, 44.96476227,
        131.78422574, { 0.35f, 0.45f, 0.95f } },
};

constexpr Color sun_color { 1.0f, 0.85f, 0.35f };
constexpr double sun_radius = 0.00465047; // AU

BodySpec planet(PlanetData const& p)
{
    Elements el;
    el.primary = 0; // heliocentric elements
    el.a = p.a;
    el.e = p.e;
    el.inc = p.inc * deg;
    el.big_omega = p.big_omega * deg;
    el.omega = (p.longitude_perihelion - p.big_omega) * deg;
    el.anomaly = (p.mean_longitude - p.longitude_perihelion) * deg;
    el.anomaly_type = AnomalyType::Mean;
    return orbital(std::string(p.name), p.mass, el, p.color, p.radius);
}

SimulationSetup solar_system()
{
    auto setup = in_au_year_msun({});
    setup.title = "Solar system (J2000)";
    setup.integrator.type = IntegratorType::WHFast;
    setup.integrator.dt = 0.005; // yr, ~1/50 of Mercury's period
    setup.bodies.push_back(cartesian("Sun", 1.0, {}, {}, sun_color, sun_radius));
    for (auto const& p : planets)
        setup.bodies.push_back(planet(p));
    return setup;
}

SimulationSetup inner_solar_system()
{
    auto setup = in_au_year_msun({});
    setup.title = "Inner solar system + Jupiter";
    setup.integrator.type = IntegratorType::IAS15;
    setup.integrator.dt = 0.001;
    setup.bodies.push_back(cartesian("Sun", 1.0, {}, {}, sun_color, sun_radius));
    for (auto const& p : std::span(planets).first(5))
        setup.bodies.push_back(planet(p));
    return setup;
}

SimulationSetup figure_eight()
{
    // Chenciner & Montgomery (2000), initial conditions from Simo.
    SimulationSetup setup;
    setup.title = "Figure-eight three-body choreography";
    setup.integrator.type = IntegratorType::IAS15;
    setup.integrator.dt = 1e-3;
    // The acceleration of the middle body vanishes at the symmetric points,
    // which makes the per-particle PRS23 criterion collapse the timestep.
    setup.integrator.ias15_adaptive_mode = Ias15AdaptiveMode::Global;
    constexpr double x = 0.97000436, y = -0.24308753;
    constexpr double vx = -0.93240737, vy = -0.86473146;
    setup.bodies.push_back(cartesian("A", 1.0, { x, y, 0.0 }, { -vx / 2, -vy / 2, 0.0 }, default_color(0), 0.02));
    setup.bodies.push_back(cartesian("B", 1.0, { -x, -y, 0.0 }, { -vx / 2, -vy / 2, 0.0 }, default_color(1), 0.02));
    setup.bodies.push_back(cartesian("C", 1.0, { 0.0, 0.0, 0.0 }, { vx, vy, 0.0 }, default_color(2), 0.02));
    return setup;
}

SimulationSetup resonant_pair()
{
    SimulationSetup setup;
    setup.title = "Two planets near the 2:1 resonance";
    setup.integrator.type = IntegratorType::WHFast;
    setup.integrator.dt = 0.02; // inner period is 2 pi
    setup.bodies.push_back(cartesian("Star", 1.0, {}, {}, sun_color, 0.005));
    setup.bodies.push_back(orbital("b", 1e-3, { .a = 1.0, .e = 0.05 }, default_color(0), 5e-4));
    setup.bodies.push_back(
        orbital("c", 1e-3, { .a = 1.5874, .e = 0.05, .omega = 1.0, .anomaly = 2.0 }, default_color(1), 5e-4));
    return setup;
}

SimulationSetup circumbinary()
{
    SimulationSetup setup;
    setup.title = "Circumbinary planet";
    setup.integrator.type = IntegratorType::IAS15;
    setup.integrator.dt = 1e-3;
    setup.bodies.push_back(cartesian("Star A", 1.0, {}, {}, sun_color, 0.01));
    setup.bodies.push_back(orbital("Star B", 0.5, { .a = 1.0, .e = 0.3 }, { 1.0f, 0.5f, 0.3f }, 0.007));
    setup.bodies.push_back(orbital("Planet", 1e-4, { .a = 4.0, .e = 0.02, .inc = 5.0 * deg }, default_color(0)));
    return setup;
}

SimulationSetup asteroid_belt()
{
    auto setup = in_au_year_msun({});
    setup.title = "Asteroid belt perturbed by Jupiter";
    setup.integrator.type = IntegratorType::WHFast;
    setup.integrator.dt = 0.05; // yr
    setup.bodies.push_back(cartesian("Sun", 1.0, {}, {}, sun_color, sun_radius));
    setup.bodies.push_back(planet(planets[4]));

    std::mt19937_64 rng(42); // fixed seed: the preset is reproducible
    std::uniform_real_distribution<double> semi_major(2.0, 3.6), ecc(0.0, 0.15), incl(0.0, 8.0 * deg),
        angle(0.0, 2.0 * std::numbers::pi);
    for (int i = 0; i < 500; ++i)
    {
        Elements el { .a = semi_major(rng), .e = ecc(rng), .inc = incl(rng), .big_omega = angle(rng), .omega = angle(rng), .anomaly = angle(rng), .anomaly_type = AnomalyType::Mean, .primary = 0 };
        setup.bodies.push_back(orbital(std::format("Asteroid {}", i + 1), 0.0, el, { 0.70f, 0.70f, 0.70f }));
    }
    return setup;
}

SimulationSetup compact_system()
{
    SimulationSetup setup;
    setup.title = "Unstable compact system (mergers)";
    setup.integrator.type = IntegratorType::Mercurius;
    setup.integrator.dt = 0.02; // inner period is 2 pi
    setup.integrator.hybrid_r_crit_hill = 3.0;
    setup.collision = CollisionDetection::Direct; // the only search MERCURIUS supports
    setup.collision_resolution = CollisionResolution::Merge;
    setup.bodies.push_back(cartesian("Star", 1.0, {}, {}, sun_color, 0.005));

    std::mt19937_64 rng(7);
    std::uniform_real_distribution<double> angle(0.0, 2.0 * std::numbers::pi), ecc(0.0, 0.05),
        incl(0.0, 2.0 * deg);
    for (int i = 0; i < 8; ++i)
    {
        Elements el { .a = 1.0 + 0.09 * i, .e = ecc(rng), .inc = incl(rng), .big_omega = angle(rng), .omega = angle(rng), .anomaly = angle(rng) };
        // Earth-like masses, radii inflated x5 to make collisions frequent.
        setup.bodies.push_back(orbital(std::format("Planet {}", i + 1), 3e-5, el, default_color(i), 2e-4));
    }
    return setup;
}

SimulationSetup single_star()
{
    SimulationSetup setup;
    setup.title = "Empty system";
    setup.bodies.push_back(cartesian("Star", 1.0, {}, {}, sun_color, 0.005));
    return setup;
}

SimulationSetup gravity_assist()
{
    auto setup = in_au_year_msun({});
    setup.integrator.dt = 1e-5;
    setup.integrator.ias15_adaptive_mode = Ias15AdaptiveMode::Global;
    setup.title = "Gravity assist";
    setup.bodies.push_back(cartesian("Sun", 1.0, {}, {}, sun_color, 0.005));
    setup.bodies.push_back(cartesian("Jupiter", 0.0009546, {4.986994048, -1.454771294, 0.0}, {0.7715844771, 2.642488088, 0.0}, default_color(0), 0.000467));
    setup.bodies.push_back(cartesian("Probe", 1e-27, {4.026350845, -0.8264628873, 0.0}, {2.64956159, 1.487162816, 0.0}, default_color(1), 0.0));
    return setup;
}

// A patch of Saturn's A ring in the shearing sheet, after REBOUND's
// shearing_sheet example (SI units).
SimulationSetup saturn_rings()
{
    SimulationSetup setup;
    setup.title = "Saturn's rings (shearing sheet)";
    setup.units = UnitSystem::SI;
    setup.g = unit_info(UnitSystem::SI).g;
    setup.move_to_com = false;

    double const omega = 0.00013143527; // orbital frequency at ~130,000 km from Saturn (rad/s)
    setup.shearing_sheet.omega = omega;
    setup.integrator.type = IntegratorType::SEI;
    setup.integrator.dt = 1e-3 * 2.0 * std::numbers::pi / omega; // 1000 steps per orbit

    setup.gravity = GravityMode::Tree;
    setup.opening_angle = 0.7;
    setup.softening = 0.1;
    setup.collision = CollisionDetection::Tree;
    setup.collision_resolution = CollisionResolution::HardSphere;
    setup.hard_sphere.restitution = RestitutionModel::Bridges;
    setup.hard_sphere.minimum_velocity = 1.0 * omega * 0.001; // small fraction of the shear across a particle

    setup.boundary.type = BoundaryCondition::Shear;
    setup.boundary.root_size = 100.0;
    setup.boundary.root_boxes = { 2, 2, 1 };
    setup.boundary.ghost_boxes = { 2, 2, 0 };

    setup.ring.enabled = true; // defaults: 400 kg/m^2, ice of 400 kg/m^3, radii 1-4 m (slope -3), 1 m thick
    setup.ring.seed = 1;
    return setup;
}

constexpr std::array preset_list {
    Preset { "Solar system (J2000)", "Sun and the eight planets, WHFast, AU/yr/Msun.", solar_system },
    Preset { "Inner solar system + Jupiter", "Mercury to Jupiter with IAS15.", inner_solar_system },
    Preset { "Figure-eight", "Three equal masses on a figure-eight choreography.", figure_eight },
    Preset { "2:1 resonant pair", "Two Jupiter-mass planets near the 2:1 mean motion resonance.", resonant_pair },
    Preset { "Circumbinary planet", "A planet orbiting an eccentric binary star.", circumbinary },
    Preset { "Asteroid belt", "Jupiter and 500 massless asteroids (test particles).", asteroid_belt },
    Preset { "Compact system (mergers)", "Eight closely packed planets, MERCURIUS + collisions.", compact_system },
    Preset { "Gravity assist", "Gravity assist", gravity_assist },
    Preset { "Saturn's rings (shearing sheet)",
        "~1500 colliding, self-gravitating ring particles in a 200 m patch: SEI, shear boundary, tree code.",
        saturn_rings, 2000.0 }, // one orbit (13 h) in 24 s
    Preset { "Empty system", "A single star to start from scratch.", single_star },
};

} // namespace

std::span<Preset const> presets()
{
    return preset_list;
}

} // namespace rgui

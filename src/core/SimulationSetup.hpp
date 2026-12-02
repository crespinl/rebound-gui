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

#include "core/Units.hpp"

#include <array>
#include <cstddef>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace rgui
{

// ---------------------------------------------------------------------------
// Integrator configuration
// ---------------------------------------------------------------------------

enum class IntegratorType
{
    IAS15,
    WHFast,
    Mercurius,
    TRACE,
    Leapfrog,
    BS,
};

struct IntegratorDescription
{
    IntegratorType type;
    std::string_view label;
    std::string_view reboundName; // name passed to reb_simulation_set_integrator
    std::string_view summary;
    bool fixedTimestep;
};

inline constexpr std::array integratorDescriptions {
    IntegratorDescription { IntegratorType::IAS15, "IAS15", "ias15",
        "15th order, adaptive timestep, accurate to machine precision. Best general choice, handles close encounters.",
        false },
    IntegratorDescription { IntegratorType::WHFast, "WHFast", "whfast",
        "Symplectic Wisdom-Holman. Very fast for hierarchical (planetary) systems with a dominant central mass. "
        "Fixed timestep (~1/20 of the shortest orbital period). No close encounters.",
        true },
    IntegratorDescription { IntegratorType::Mercurius, "MERCURIUS", "mercurius",
        "Hybrid symplectic: WHFast far from encounters, IAS15 during close encounters between planets.", true },
    IntegratorDescription { IntegratorType::TRACE, "TRACE", "trace",
        "Time-reversible hybrid integrator. Handles close encounters and close pericenter passages.", true },
    IntegratorDescription { IntegratorType::Leapfrog, "Leapfrog", "leapfrog",
        "Second order symplectic, fixed timestep. Simple, good for large N with softening.", true },
    IntegratorDescription { IntegratorType::BS, "Bulirsch-Stoer", "bs",
        "Adaptive Gragg-Bulirsch-Stoer. Accuracy set by relative/absolute tolerances.", false },
};

IntegratorDescription const& integratorDescription(IntegratorType type);

// How IAS15 chooses its timestep (values match REBOUND's enum).
enum class Ias15AdaptiveMode
{
    Individual = 0, // max over particles of (acceleration error / acceleration)
    Global = 1,     // max acceleration error / max acceleration (default before 2024)
    PRS23 = 2,      // Pham, Rein & Spiegel (2023), REBOUND's default
    Aarseth85 = 3,  // Aarseth (1985)
};

inline constexpr std::array ias15AdaptiveModeNames { "Individual", "Global", "PRS23 (default)", "Aarseth 1985" };
inline constexpr std::array ias15AdaptiveModeCodeNames { "individual", "global", "prs23", "aarseth85" };

enum class WHFastCoordinates
{
    Jacobi = 0,
    DemocraticHeliocentric = 1,
    WHDS = 2,
    Barycentric = 3,
};

inline constexpr std::array whfastCoordinateNames { "Jacobi", "Democratic heliocentric", "WHDS", "Barycentric" };
inline constexpr std::array whfastCoordinateCodeNames { "jacobi", "democraticheliocentric", "whds", "barycentric" };
inline constexpr std::array whfastCorrectorOrders { 0u, 3u, 5u, 7u, 11u, 17u };

struct IntegratorSettings
{
    IntegratorType type = IntegratorType::IAS15;
    double dt = 1e-3; // initial timestep for adaptive integrators

    // IAS15
    double ias15Epsilon = 1e-9;
    double ias15MinDt = 0.0;
    Ias15AdaptiveMode ias15AdaptiveMode = Ias15AdaptiveMode::PRS23;

    // WHFast
    unsigned whfastCorrector = 0;
    WHFastCoordinates whfastCoordinates = WHFastCoordinates::Jacobi;
    bool whfastSafeMode = true;

    // MERCURIUS / TRACE
    double hybridRCritHill = 3.0;

    // Bulirsch-Stoer
    double bsEpsRel = 1e-9;
    double bsEpsAbs = 1e-9;

    friend bool operator==(IntegratorSettings const&, IntegratorSettings const&) = default;
};

// ---------------------------------------------------------------------------
// Physics options
// ---------------------------------------------------------------------------

enum class GravityMode
{
    Basic,
    Compensated,
};

enum class CollisionDetection
{
    None,
    Direct,
    Line,
};

enum class CollisionResolution
{
    Merge,
    HardSphere,
    Halt,
};

// ---------------------------------------------------------------------------
// Bodies
// ---------------------------------------------------------------------------

using Color = std::array<float, 3>;

enum class BodyInitMode
{
    Cartesian,
    Orbital,
};

enum class AnomalyType
{
    True, // f
    Mean, // M
};

// Index meaning "center of mass of all previously added bodies" (Jacobi
// coordinates). This is REBOUND's default when no primary is given.
inline constexpr int primaryJacobi = -1;

struct BodySpec
{
    std::string name;
    double mass = 0.0;
    double radius = 0.0;
    Color color { 1.0f, 1.0f, 1.0f };

    BodyInitMode mode = BodyInitMode::Cartesian;

    // Cartesian initial conditions
    std::array<double, 3> position { 0.0, 0.0, 0.0 };
    std::array<double, 3> velocity { 0.0, 0.0, 0.0 };

    // Orbital elements (angles in radians)
    int primary = primaryJacobi;
    double a = 1.0;
    double e = 0.0;
    double inc = 0.0;
    double Omega = 0.0;
    double omega = 0.0;
    double anomaly = 0.0;
    AnomalyType anomalyType = AnomalyType::True;

    friend bool operator==(BodySpec const&, BodySpec const&) = default;
};

// ---------------------------------------------------------------------------
// Full description of the initial state of a simulation. This is what the
// user edits in the GUI; a reb_simulation is built from it.
// ---------------------------------------------------------------------------

struct SimulationSetup
{
    std::string title = "Untitled simulation";
    UnitSystem units = UnitSystem::Code;
    double G = 1.0;

    IntegratorSettings integrator;
    GravityMode gravity = GravityMode::Basic;
    double softening = 0.0;

    CollisionDetection collision = CollisionDetection::None;
    CollisionResolution collisionResolution = CollisionResolution::Merge;

    bool moveToCom = true;

    std::vector<BodySpec> bodies;

    // Number of active (massive) particles if all massless bodies come after
    // the massive ones, which lets REBOUND skip their gravity. Otherwise empty.
    std::optional<std::size_t> activeParticleCount() const;

    // Human readable problems that prevent building the simulation.
    std::vector<std::string> validate() const;

    friend bool operator==(SimulationSetup const&, SimulationSetup const&) = default;
};

// Colors cycled through for new bodies.
Color defaultColor(std::size_t index);

} // namespace rgui

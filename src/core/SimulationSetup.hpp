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
    SABA,
    EOS,
    JANUS,
    SEI,
};

struct IntegratorDescription
{
    IntegratorType type;
    std::string_view label;
    std::string_view rebound_name; // name passed to reb_simulation_set_integrator
    std::string_view summary;
    bool fixed_timestep;
    bool supports_backward; // can integrate with a negative timestep
};

inline constexpr std::array integrator_descriptions {
    IntegratorDescription { IntegratorType::IAS15, "IAS15", "ias15",
        "15th order, adaptive timestep, accurate to machine precision. Best general choice, handles close encounters.",
        false, true },
    IntegratorDescription { IntegratorType::WHFast, "WHFast", "whfast",
        "Symplectic Wisdom-Holman. Very fast for hierarchical (planetary) systems with a dominant central mass. "
        "Fixed timestep (~1/20 of the shortest orbital period). No close encounters.",
        true, true },
    IntegratorDescription { IntegratorType::Mercurius, "MERCURIUS", "mercurius",
        "Hybrid symplectic: WHFast far from encounters, IAS15 during close encounters between planets.", true, true },
    IntegratorDescription { IntegratorType::TRACE, "TRACE", "trace",
        "Time-reversible hybrid integrator. Handles close encounters and close pericenter passages.", true,
        false }, // REBOUND's TRACE encounter step only integrates forward
    IntegratorDescription { IntegratorType::Leapfrog, "Leapfrog", "leapfrog",
        "Symplectic (order 2, 4, 6 or 8), fixed timestep. Simple, good for large N with softening.", true, true },
    IntegratorDescription { IntegratorType::BS, "Bulirsch-Stoer", "bs",
        "Adaptive Gragg-Bulirsch-Stoer. Accuracy set by relative/absolute tolerances.", false, true },
    IntegratorDescription { IntegratorType::SABA, "SABA", "saba",
        "Higher order symplectic Wisdom-Holman methods (Laskar & Robutel 2001, Blanes et al. 2013) in Jacobi "
        "coordinates. For systems with a dominant central mass: more accurate than WHFast at the same timestep. "
        "No close encounters.",
        true, true },
    IntegratorDescription { IntegratorType::EOS, "EOS", "eos",
        "Embedded operator splitting (Rein 2019): high order symplectic schemes for systems with a dominant central "
        "mass, without a Kepler solver. Fixed timestep.",
        true, true },
    IntegratorDescription { IntegratorType::JANUS, "JANUS", "janus",
        "Symplectic integrator with integer arithmetic (Rein & Tamayo 2018): exactly time-reversible, integrating "
        "forward then backward returns bit for bit to the start. Fixed timestep.",
        true, true },
    IntegratorDescription { IntegratorType::SEI, "SEI", "sei",
        "Symplectic epicycle integrator (Rein & Tremaine 2011) for the shearing sheet: Hill's equations in a "
        "local frame rotating at the orbital frequency OMEGA. For planetary rings. Fixed timestep.",
        true, true },
};

IntegratorDescription const& integrator_description(IntegratorType type);

// How IAS15 chooses its timestep (values match REBOUND's enum).
enum class Ias15AdaptiveMode
{
    Individual = 0, // max over particles of (acceleration error / acceleration)
    Global = 1,     // max acceleration error / max acceleration (default before 2024)
    PRS23 = 2,      // Pham, Rein & Spiegel (2023), REBOUND's default
    Aarseth85 = 3,  // Aarseth (1985)
};

inline constexpr std::array ias15_adaptive_mode_names { "Individual", "Global", "PRS23 (default)", "Aarseth 1985" };
inline constexpr std::array ias15_adaptive_mode_code_names { "individual", "global", "prs23", "aarseth85" };

enum class WHFastCoordinates
{
    Jacobi = 0,
    DemocraticHeliocentric = 1,
    WHDS = 2,
    Barycentric = 3,
};

inline constexpr std::array whfast_coordinate_names { "Jacobi", "Democratic heliocentric", "WHDS", "Barycentric" };
inline constexpr std::array whfast_coordinate_code_names { "jacobi", "democraticheliocentric", "whds", "barycentric" };
inline constexpr std::array whfast_corrector_orders { 0u, 3u, 5u, 7u, 11u, 17u };

// WHFast kernels (Rein, Tamayo & Brown 2019; values match REBOUND's enum).
enum class WHFastKernel
{
    Default = 0,      // standard kick
    ModifiedKick = 1, // exact modified kick
    Composition = 2,  // composition kernel (Wisdom et al. 1996)
    Lazy = 3,         // lazy implementer's modified kick
};

inline constexpr std::array whfast_kernel_names { "Default (kick)", "Modified kick", "Composition", "Lazy implementer" };
inline constexpr std::array whfast_kernel_code_names { "default", "modifiedkick", "composition", "lazy" };

inline constexpr std::array leapfrog_orders { 2u, 4u, 6u, 8u };

// MERCURIUS changeover function L between the WHFast and IAS15 parts.
enum class MercuriusSwitching
{
    Mercury,  // polynomial of the MERCURY code (REBOUND's default)
    Infinity, // infinitely differentiable
    C4,       // Hernandez (2019)
    C5,       // Hernandez (2019)
};

inline constexpr std::array mercurius_switching_names { "MERCURY (default)", "Infinitely differentiable",
    "C4 (Hernandez 2019)", "C5 (Hernandez 2019)" };
// REBOUND function implementing each switching function.
inline constexpr std::array mercurius_switching_functions { "reb_integrator_mercurius_L_mercury",
    "reb_integrator_mercurius_L_infinity", "reb_integrator_mercurius_L_C4", "reb_integrator_mercurius_L_C5" };

// How TRACE integrates close pericenter passages (values match REBOUND's enum).
enum class TracePeriMode
{
    PartialBS = 0, // only the Kepler part with Bulirsch-Stoer
    FullBS = 1,    // the whole step with Bulirsch-Stoer (REBOUND's default)
    FullIAS15 = 2, // the whole step with IAS15
};

inline constexpr std::array trace_peri_mode_names { "Partial BS", "Full BS (default)", "Full IAS15" };
inline constexpr std::array trace_peri_mode_code_names { "partial_bs", "full_bs", "full_ias15" };

// TRACE's test for close pericenter passages.
enum class TracePeriSwitching
{
    Default, // timescale criterion (Pham, Rein & Spiegel 2024), uses peri_crit_eta
    None,    // never flag pericenter passages
};

inline constexpr std::array trace_peri_switching_names { "Default (timescale)", "None" };
inline constexpr std::array trace_peri_switching_functions { "reb_integrator_trace_switch_peri_default",
    "reb_integrator_trace_switch_peri_none" };

// SABA methods (values match REBOUND's enum; they are not contiguous).
enum class SabaType
{
    SABA1 = 0x0, // Wisdom-Holman
    SABA2 = 0x1,
    SABA3 = 0x2,
    SABA4 = 0x3,
    SABACM1 = 0x100, // with modified kick corrector
    SABACM2 = 0x101,
    SABACM3 = 0x102,
    SABACM4 = 0x103,
    SABACL1 = 0x200, // with lazy corrector
    SABACL2 = 0x201,
    SABACL3 = 0x202,
    SABACL4 = 0x203,
    SABA10_4 = 0x4,
    SABA8_6_4 = 0x5,
    SABA10_6_4 = 0x6, // REBOUND's default
    SABAH8_4_4 = 0x7,
    SABAH8_6_4 = 0x8,
    SABAH10_6_4 = 0x9,
};

struct SabaTypeInfo
{
    SabaType type;
    std::string_view label;
    std::string_view rebound_name; // name of the enum value in REBOUND (Python strings, C constants)
};

inline constexpr std::array saba_types {
    SabaTypeInfo { SabaType::SABA1, "SABA1 (Wisdom-Holman)", "1" },
    SabaTypeInfo { SabaType::SABA2, "SABA2", "2" },
    SabaTypeInfo { SabaType::SABA3, "SABA3", "3" },
    SabaTypeInfo { SabaType::SABA4, "SABA4", "4" },
    SabaTypeInfo { SabaType::SABACM1, "SABACM1 (modified kick corrector)", "CM_1" },
    SabaTypeInfo { SabaType::SABACM2, "SABACM2 (modified kick corrector)", "CM_2" },
    SabaTypeInfo { SabaType::SABACM3, "SABACM3 (modified kick corrector)", "CM_3" },
    SabaTypeInfo { SabaType::SABACM4, "SABACM4 (modified kick corrector)", "CM_4" },
    SabaTypeInfo { SabaType::SABACL1, "SABACL1 (lazy corrector)", "CL_1" },
    SabaTypeInfo { SabaType::SABACL2, "SABACL2 (lazy corrector)", "CL_2" },
    SabaTypeInfo { SabaType::SABACL3, "SABACL3 (lazy corrector)", "CL_3" },
    SabaTypeInfo { SabaType::SABACL4, "SABACL4 (lazy corrector)", "CL_4" },
    SabaTypeInfo { SabaType::SABA10_4, "SABA(10,4), 7 stages", "10_4" },
    SabaTypeInfo { SabaType::SABA8_6_4, "SABA(8,6,4), 7 stages", "8_6_4" },
    SabaTypeInfo { SabaType::SABA10_6_4, "SABA(10,6,4), 8 stages (default)", "10_6_4" },
    SabaTypeInfo { SabaType::SABAH8_4_4, "SABAH(8,4,4), 6 stages", "H_8_4_4" },
    SabaTypeInfo { SabaType::SABAH8_6_4, "SABAH(8,6,4), 8 stages", "H_8_6_4" },
    SabaTypeInfo { SabaType::SABAH10_6_4, "SABAH(10,6,4), 9 stages", "H_10_6_4" },
};

// Description of a SABA method (the default one for unknown values).
SabaTypeInfo const& saba_type_info(SabaType type);

// Operator splitting schemes of EOS (values match REBOUND's enum).
enum class EosScheme
{
    LF = 0,       // leapfrog, 2nd order
    LF4 = 1,      // 4th order
    LF6 = 2,      // 6th order
    LF8 = 3,      // 8th order
    LF4_2 = 4,    // generalized order (4,2)
    LF8_6_4 = 5,  // generalized order (8,6,4)
    PLF7_6_4 = 6, // processed, generalized order (7,6,4)
    PMLF4 = 7,    // processed with modified kicks, 4th order
    PMLF6 = 8,    // processed with modified kicks, 6th order
};

inline constexpr std::array eos_scheme_names { "LF (leapfrog, 2nd order)", "LF4 (4th order)", "LF6 (6th order)",
    "LF8 (8th order)", "LF4_2 (order 4,2)", "LF8_6_4 (order 8,6,4)", "PLF7_6_4 (processed, order 7,6,4)",
    "PMLF4 (processed modified kick, 4th order)", "PMLF6 (processed modified kick, 6th order)" };
inline constexpr std::array eos_scheme_code_names { "LF", "LF4", "LF6", "LF8", "LF4_2", "LF8_6_4", "PLF7_6_4",
    "PMLF4", "PMLF6" };

inline constexpr std::array janus_orders { 2u, 4u, 6u, 8u, 10u };

struct IntegratorSettings
{
    IntegratorType type = IntegratorType::IAS15;
    double dt = 1e-3; // initial timestep for adaptive integrators

    // IAS15
    double ias15_epsilon = 1e-9;
    double ias15_min_dt = 0.0;
    Ias15AdaptiveMode ias15_adaptive_mode = Ias15AdaptiveMode::PRS23;

    // WHFast
    unsigned whfast_corrector = 0;
    WHFastCoordinates whfast_coordinates = WHFastCoordinates::Jacobi;
    bool whfast_safe_mode = true;
    WHFastKernel whfast_kernel = WHFastKernel::Default;
    bool whfast_corrector2 = false; // second corrector (C2 of Wisdom et al. 1996)
    // Synchronize a copy of the particles, so that outputs do not change the
    // integration (bit-wise reproducibility). Needs safe mode off.
    bool whfast_keep_unsynchronized = false;

    // MERCURIUS / TRACE
    double hybrid_r_crit_hill = 3.0;

    // MERCURIUS
    bool mercurius_safe_mode = true;
    MercuriusSwitching mercurius_switching = MercuriusSwitching::Mercury;

    // TRACE
    TracePeriMode trace_peri_mode = TracePeriMode::FullBS;
    TracePeriSwitching trace_peri_switching = TracePeriSwitching::Default;
    double trace_peri_crit_eta = 1.0;

    // Leapfrog
    unsigned leapfrog_order = 2;

    // Bulirsch-Stoer
    double bs_eps_rel = 1e-9;
    double bs_eps_abs = 1e-9;
    double bs_min_dt = 0.0; // 0 = no limit
    double bs_max_dt = 0.0; // 0 = no limit

    // SABA
    SabaType saba_type = SabaType::SABA10_6_4;
    bool saba_safe_mode = true;
    bool saba_keep_unsynchronized = false; // as in WHFast, needs safe mode off

    // EOS: outer splitting phi0 (interactions between planets), inner
    // splitting phi1 (Keplerian part), applied eos_n times per step.
    EosScheme eos_phi0 = EosScheme::LF;
    EosScheme eos_phi1 = EosScheme::LF;
    unsigned eos_n = 2;
    bool eos_safe_mode = true;

    // JANUS: positions and velocities are stored as 64 bit integers in units
    // of these scales, which set both the precision and the largest values.
    unsigned janus_order = 6;
    double janus_scale_pos = 1e-16;
    double janus_scale_vel = 1e-16;

    friend bool operator==(IntegratorSettings const&, IntegratorSettings const&) = default;
};

// ---------------------------------------------------------------------------
// Physics options
// ---------------------------------------------------------------------------

enum class GravityMode
{
    Basic,
    Compensated,
    Tree, // Barnes-Hut tree, O(N log N); needs a simulation box
};

enum class CollisionDetection
{
    None,
    Direct,
    Line,
    Tree,     // tree based search, O(N log N); needs a simulation box
    LineTree, // tree based search for collisions during the step
};

// Whether tree gravity can be used with this integrator (the tree code does
// not skip the interactions that WHFast-like integrators handle themselves).
constexpr bool supports_tree_gravity(IntegratorType type)
{
    return type == IntegratorType::IAS15 || type == IntegratorType::Leapfrog || type == IntegratorType::SEI
        || type == IntegratorType::JANUS;
}

// Coefficient of restitution of hard sphere collisions: ratio of the normal
// relative velocities after and before the collision.
enum class RestitutionModel
{
    Elastic,  // 1 (REBOUND's default)
    Constant, // constant epsilon
    Bridges,  // epsilon = min(1, (|v| / v_c)^-0.234), Bridges, Hatzes & Lin (1984), for ice
};

struct HardSphereSettings
{
    RestitutionModel restitution = RestitutionModel::Elastic;
    double epsilon = 0.5;  // Constant
    double bridges_v_c = 7.68e-5; // Bridges: velocity scale v_c (7.68e-5 m/s for ice, in simulation units)
    // REBOUND's minimum_collision_velocity: the separation velocity is at least
    // this times the radius of the smaller particle (avoids particles sinking
    // into each other). In 1 / time.
    double minimum_velocity = 0.0;

    friend bool operator==(HardSphereSettings const&, HardSphereSettings const&) = default;
};

// Coefficient of restitution for a normal impact velocity v.
double coefficient_of_restitution(HardSphereSettings const& settings, double v);

enum class CollisionResolution
{
    Merge,
    HardSphere,
    Halt,
};

// What happens at the edges of the simulation box (values match REBOUND's enum).
enum class BoundaryCondition
{
    None = 0,     // infinite space, no box
    Open = 1,     // particles leaving the box are removed
    Periodic = 2, // particles leaving the box re-enter on the opposite side
    Shear = 3,    // shearing sheet: periodic, with the shift of the shear flow (needs SEI)
};

// Local frame rotating with a ring at the orbital frequency OMEGA (Hill's
// approximation): x is radial, y azimuthal (direction of motion), z vertical.
// Used by the SEI integrator and the shear boundary.
struct ShearingSheetSettings
{
    double omega = 0.0;   // orbital (epicyclic) frequency, 1 / time
    double omega_z = 0.0; // vertical frequency; 0 means OMEGA

    friend bool operator==(ShearingSheetSettings const&, ShearingSheetSettings const&) = default;
};

struct BoundarySettings
{
    BoundaryCondition type = BoundaryCondition::None;
    // The box is centered on the origin and made of root boxes (cubes of side
    // `root_size`): its size is root_size * root_boxes along each axis.
    double root_size = 10.0;
    std::array<int, 3> root_boxes { 1, 1, 1 };
    // Periodic and shear: number of ghost copies of the box on each side whose
    // gravity is included (0 ignores the gravity of the periodic images).
    std::array<int, 3> ghost_boxes { 1, 1, 1 };

    std::array<double, 3> box_size() const;

    friend bool operator==(BoundarySettings const&, BoundarySettings const&) = default;
};

// Chaos indicators. REBOUND integrates the first order variational equations
// of a random initial deviation and computes from them the MEGNO <Y>
// (Cincotta & Simo 2000) and the largest Lyapunov characteristic number.
struct ChaosSettings
{
    bool megno = false;
    // Seed of the random initial deviation vector (reproducible results).
    unsigned seed = 0;

    friend bool operator==(ChaosSettings const&, ChaosSettings const&) = default;
};

// Whether REBOUND computes the MEGNO with this integrator (Bulirsch-Stoer
// integrates variational equations, but not the MEGNO).
constexpr bool supports_megno(IntegratorType type)
{
    return type == IntegratorType::IAS15 || type == IntegratorType::WHFast;
}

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
inline constexpr int primary_jacobi = -1;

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
    int primary = primary_jacobi;
    double a = 1.0;
    double e = 0.0;
    double inc = 0.0;
    double big_omega = 0.0;
    double omega = 0.0;
    double anomaly = 0.0;
    AnomalyType anomaly_type = AnomalyType::True;

    friend bool operator==(BodySpec const&, BodySpec const&) = default;
};

// Patch of a planetary ring filling the simulation box (shearing sheet), as in
// REBOUND's shearing sheet example: particles are added with REBOUND's random
// generator until the surface density is reached. Positions are uniform in x
// and y, Gaussian in z, velocities follow the shear flow vy = -3/2 OMEGA x.
struct RingPatch
{
    bool enabled = false;
    double surface_density = 400.0; // mass / length^2
    double particle_density = 400.0; // mass / length^3
    double radius_min = 1.0;
    double radius_max = 4.0;
    double radius_slope = -3.0; // power law index of the size distribution dN/dr ~ r^slope
    double thickness = 1.0;     // standard deviation of z
    unsigned seed = 0;          // REBOUND's rand_seed
    Color color { 0.85f, 0.78f, 0.62f };

    // Expected number of particles for a box of the given area.
    // Mean of r^k over the size distribution.
    double mean_radius_power(double k) const;
    // Expected number of particles in a box of the given area (x times y).
    double expected_count(double area) const;

    friend bool operator==(RingPatch const&, RingPatch const&) = default;
};

// Largest ring patch accepted.
inline constexpr double max_ring_particles = 100'000;

// ---------------------------------------------------------------------------
// Full description of the initial state of a simulation. This is what the
// user edits in the GUI; a reb_simulation is built from it.
// ---------------------------------------------------------------------------

struct SimulationSetup
{
    std::string title = "Untitled simulation";
    UnitSystem units = UnitSystem::Code;
    double g = 1.0;

    IntegratorSettings integrator;
    GravityMode gravity = GravityMode::Basic;
    double opening_angle = 0.5; // tree gravity: REBOUND's opening_angle2 is its square
    double softening = 0.0;

    CollisionDetection collision = CollisionDetection::None;
    CollisionResolution collision_resolution = CollisionResolution::Merge;
    HardSphereSettings hard_sphere;

    BoundarySettings boundary;
    ShearingSheetSettings shearing_sheet;
    RingPatch ring;

    ChaosSettings chaos;

    bool move_to_com = true;

    std::vector<BodySpec> bodies;

    // Number of active (massive) particles if all massless bodies come after
    // the massive ones, which lets REBOUND skip their gravity. Otherwise empty.
    std::optional<std::size_t> active_particle_count() const;

    // Local rotating frame of a planetary ring (SEI integrator or shear boundary).
    bool is_shearing_sheet() const
    {
        return integrator.type == IntegratorType::SEI || boundary.type == BoundaryCondition::Shear;
    }

    // Human readable problems that prevent building the simulation.
    std::vector<std::string> validate() const;

    friend bool operator==(SimulationSetup const&, SimulationSetup const&) = default;
};

// Colors cycled through for new bodies.
Color default_color(std::size_t index);

} // namespace rgui

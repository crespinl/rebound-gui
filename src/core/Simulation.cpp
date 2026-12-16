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

#include "core/Simulation.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <format>
#include <numbers>
#include <ranges>
#include <system_error>
#include <utility>

namespace rgui
{

namespace
{

bool supports_compensated_gravity(IntegratorType type)
{
    return type == IntegratorType::IAS15 || type == IntegratorType::Leapfrog || type == IntegratorType::BS;
}

std::string_view current_integrator_name(reb_simulation const& r)
{
    return r.integrator.name ? std::string_view(r.integrator.name) : std::string_view {};
}

// REBOUND functions behind the switching options, in the order of the enums
// (and of the function names in SimulationSetup.hpp, used by code export).
using MercuriusL = double (*)(reb_simulation const*, double, double);
constexpr std::array<MercuriusL, 4> mercurius_switching_pointers { reb_integrator_mercurius_L_mercury,
    reb_integrator_mercurius_L_infinity, reb_integrator_mercurius_L_C4, reb_integrator_mercurius_L_C5 };
using TraceSPeri = int (*)(reb_simulation*, std::size_t);
constexpr std::array<TraceSPeri, 2> trace_peri_switching_pointers { reb_integrator_trace_switch_peri_default,
    reb_integrator_trace_switch_peri_none };

// Function pointers of the integrator state (not saved in REBOUND files).
void apply_integrator_functions(reb_simulation& r, IntegratorSettings const& s)
{
    void* state = r.integrator.state;
    if (!state || current_integrator_name(r) != integrator_description(s.type).rebound_name)
        return;
    if (s.type == IntegratorType::Mercurius)
        static_cast<reb_integrator_mercurius_state*>(state)->L
            = mercurius_switching_pointers[static_cast<std::size_t>(s.mercurius_switching)];
    else if (s.type == IntegratorType::TRACE)
        // NULL is REBOUND's default; set it explicitly anyway.
        static_cast<reb_integrator_trace_state*>(state)->S_peri
            = trace_peri_switching_pointers[static_cast<std::size_t>(s.trace_peri_switching)];
}

void apply_integrator(reb_simulation& r, IntegratorSettings const& s)
{
    auto const& desc = integrator_description(s.type);
    void* state = reb_simulation_set_integrator(&r, std::string(desc.rebound_name).c_str());
    r.dt = s.dt;
    if (!state)
        return;

    switch (s.type)
    {
    case IntegratorType::IAS15:
    {
        auto* ias15 = static_cast<reb_integrator_ias15_state*>(state);
        ias15->epsilon = s.ias15_epsilon;
        ias15->min_dt = s.ias15_min_dt;
        ias15->adaptive_mode = static_cast<decltype(ias15->adaptive_mode)>(s.ias15_adaptive_mode);
        break;
    }
    case IntegratorType::WHFast:
    {
        auto* whfast = static_cast<reb_integrator_whfast_state*>(state);
        whfast->corrector = s.whfast_corrector;
        whfast->coordinates = static_cast<decltype(whfast->coordinates)>(s.whfast_coordinates);
        whfast->safe_mode = s.whfast_safe_mode ? 1 : 0;
        whfast->kernel = static_cast<decltype(whfast->kernel)>(s.whfast_kernel);
        whfast->corrector2 = s.whfast_corrector2 ? 1 : 0;
        whfast->keep_unsynchronized = s.whfast_keep_unsynchronized ? 1 : 0;
        break;
    }
    case IntegratorType::Mercurius:
    {
        auto* mercurius = static_cast<reb_integrator_mercurius_state*>(state);
        mercurius->r_crit_hill = s.hybrid_r_crit_hill;
        mercurius->safe_mode = s.mercurius_safe_mode ? 1 : 0;
        break;
    }
    case IntegratorType::TRACE:
    {
        auto* trace = static_cast<reb_integrator_trace_state*>(state);
        trace->r_crit_hill = s.hybrid_r_crit_hill;
        trace->peri_mode = static_cast<decltype(trace->peri_mode)>(s.trace_peri_mode);
        trace->peri_crit_eta = s.trace_peri_crit_eta;
        break;
    }
    case IntegratorType::BS:
    {
        auto* bs = static_cast<reb_integrator_bs_state*>(state);
        bs->eps_rel = s.bs_eps_rel;
        bs->eps_abs = s.bs_eps_abs;
        bs->min_dt = s.bs_min_dt;
        bs->max_dt = s.bs_max_dt;
        break;
    }
    case IntegratorType::Leapfrog:
        static_cast<reb_integrator_leapfrog_state*>(state)->order = s.leapfrog_order;
        break;
    case IntegratorType::SABA:
    {
        auto* saba = static_cast<reb_integrator_saba_state*>(state);
        saba->type = static_cast<decltype(saba->type)>(s.saba_type);
        saba->safe_mode = s.saba_safe_mode ? 1 : 0;
        saba->keep_unsynchronized = s.saba_keep_unsynchronized ? 1 : 0;
        break;
    }
    case IntegratorType::EOS:
    {
        auto* eos = static_cast<reb_integrator_eos_state*>(state);
        eos->phi0 = static_cast<REB_INTEGRATOR_EOS_TYPE>(s.eos_phi0);
        eos->phi1 = static_cast<REB_INTEGRATOR_EOS_TYPE>(s.eos_phi1);
        eos->n = s.eos_n;
        eos->safe_mode = s.eos_safe_mode ? 1 : 0;
        break;
    }
    case IntegratorType::JANUS:
    {
        auto* janus = static_cast<reb_integrator_janus_state*>(state);
        janus->order = s.janus_order;
        janus->scale_pos = s.janus_scale_pos;
        janus->scale_vel = s.janus_scale_vel;
        break;
    }
    case IntegratorType::SEI: // OMEGA is a property of the simulation (apply_physics)
        break;
    }
    apply_integrator_functions(r, s);
}

void apply_physics(reb_simulation& r, SimulationSetup const& setup)
{
    r.G = setup.g;
    r.softening = setup.softening;
    if (setup.gravity == GravityMode::Compensated && supports_compensated_gravity(setup.integrator.type))
        r.gravity = reb_simulation::REB_GRAVITY_COMPENSATED;
    if (setup.gravity == GravityMode::Tree)
    {
        r.gravity = reb_simulation::REB_GRAVITY_TREE;
        r.opening_angle2 = setup.opening_angle * setup.opening_angle;
    }
    if (setup.is_shearing_sheet())
    {
        r.OMEGA = setup.shearing_sheet.omega;
        r.OMEGAZ = setup.shearing_sheet.omega_z > 0.0 ? setup.shearing_sheet.omega_z : -1.0; // -1: same as OMEGA
    }

    switch (setup.collision)
    {
    case CollisionDetection::None:
        r.collision = reb_simulation::REB_COLLISION_NONE;
        break;
    case CollisionDetection::Direct:
        r.collision = reb_simulation::REB_COLLISION_DIRECT;
        break;
    case CollisionDetection::Line:
        r.collision = reb_simulation::REB_COLLISION_LINE;
        break;
    case CollisionDetection::Tree:
        r.collision = reb_simulation::REB_COLLISION_TREE;
        break;
    case CollisionDetection::LineTree:
        r.collision = reb_simulation::REB_COLLISION_LINETREE;
        break;
    }
    r.minimum_collision_velocity = setup.collision_resolution == CollisionResolution::HardSphere
        ? setup.hard_sphere.minimum_velocity
        : 0.0;
    if (setup.collision != CollisionDetection::None)
    {
        switch (setup.collision_resolution)
        {
        case CollisionResolution::Merge:
            r.collision_resolve = reb_collision_resolve_merge;
            r.track_energy_offset = 1; // keeps the energy diagnostic meaningful
            break;
        case CollisionResolution::HardSphere:
            r.collision_resolve = reb_collision_resolve_hardsphere;
            break;
        case CollisionResolution::Halt:
            r.collision_resolve = reb_collision_resolve_halt;
            break;
        }
    }
}

// Must be called once all particles are added: REBOUND refuses to add
// particles outside of the box.
void apply_boundary(reb_simulation& r, BoundarySettings const& b)
{
    r.boundary = static_cast<decltype(r.boundary)>(b.type);
    if (b.type == BoundaryCondition::None)
        return;
    r.root_size = b.root_size;
    r.N_root_x = static_cast<std::size_t>(b.root_boxes[0]);
    r.N_root_y = static_cast<std::size_t>(b.root_boxes[1]);
    r.N_root_z = static_cast<std::size_t>(b.root_boxes[2]);
    if (b.type == BoundaryCondition::Periodic || b.type == BoundaryCondition::Shear)
    {
        r.N_ghost_x = b.ghost_boxes[0];
        r.N_ghost_y = b.ghost_boxes[1];
        r.N_ghost_z = b.ghost_boxes[2];
    }
    else
    {
        r.track_energy_offset = 1; // energy carried away by removed particles
    }
}

std::optional<BoundarySettings> read_boundary(reb_simulation const& r)
{
    BoundarySettings b;
    switch (r.boundary)
    {
    case reb_simulation::REB_BOUNDARY_NONE:
        return b;
    case reb_simulation::REB_BOUNDARY_OPEN:
        b.type = BoundaryCondition::Open;
        break;
    case reb_simulation::REB_BOUNDARY_PERIODIC:
        b.type = BoundaryCondition::Periodic;
        break;
    case reb_simulation::REB_BOUNDARY_SHEAR:
        b.type = BoundaryCondition::Shear;
        break;
    default:
        return std::nullopt;
    }
    b.root_size = r.root_size;
    b.root_boxes = { static_cast<int>(r.N_root_x), static_cast<int>(r.N_root_y), static_cast<int>(r.N_root_z) };
    b.ghost_boxes = { r.N_ghost_x, r.N_ghost_y, r.N_ghost_z };
    return b;
}

// REBOUND's callback; the parameters are owned by the Simulation (r->extras).
double restitution_callback(reb_simulation const* const r, double v)
{
    return coefficient_of_restitution(*static_cast<HardSphereSettings const*>(r->extras), v);
}

// Function pointers are not saved in REBOUND binary files.
void restore_function_pointers(reb_simulation& r, SimulationSetup const& setup)
{
    apply_integrator_functions(r, setup.integrator);
    if (r.collision == reb_simulation::REB_COLLISION_NONE)
        return;
    switch (setup.collision_resolution)
    {
    case CollisionResolution::Merge:
        r.collision_resolve = reb_collision_resolve_merge;
        break;
    case CollisionResolution::HardSphere:
        r.collision_resolve = reb_collision_resolve_hardsphere;
        break;
    case CollisionResolution::Halt:
        r.collision_resolve = reb_collision_resolve_halt;
        break;
    }
}

// Messages of REBOUND's binary reader (same wording as the Python package).
struct BinaryWarning
{
    int bit;
    bool fatal;
    std::string_view text;
};
constexpr std::array binary_warnings {
    BinaryWarning { 1, true, "cannot read the binary data" },
    BinaryWarning { 2, false, "the state was saved with a different version of REBOUND; the format might have changed" },
    BinaryWarning { 8, false, "the number of particles does not match the expected number (corrupted data?)" },
    BinaryWarning { 16, true, "error while reading the binary data" },
    BinaryWarning { 32, true, "snapshot index out of range" },
    BinaryWarning { 64, true, "error while seeking in the binary data" },
    BinaryWarning { 128, false, "unknown field (saved with a different version of REBOUND?)" },
    BinaryWarning { 256, true, "the integrator is not supported by this version of REBOUND" },
    BinaryWarning { 512, false, "the data seems corrupted; only the readable parts were loaded" },
    BinaryWarning { 1024, true, "archives older than version 2 are not supported" },
    // 4 (function pointers must be reset) is expected and handled.
};

std::optional<IntegratorSettings> read_integrator(reb_simulation const& r)
{
    if (!r.integrator.name)
        return std::nullopt;
    std::string_view const name = r.integrator.name;
    auto const it = std::ranges::find(integrator_descriptions, name, &IntegratorDescription::rebound_name);
    if (it == integrator_descriptions.end())
        return std::nullopt;

    IntegratorSettings s;
    s.type = it->type;
    s.dt = std::abs(r.dt); // the sign is the integration direction, not part of the setup
    void* state = r.integrator.state;
    if (!state)
        return s;
    switch (s.type)
    {
    case IntegratorType::IAS15:
    {
        auto const* ias15 = static_cast<reb_integrator_ias15_state const*>(state);
        s.ias15_epsilon = ias15->epsilon;
        s.ias15_min_dt = ias15->min_dt;
        s.ias15_adaptive_mode = static_cast<Ias15AdaptiveMode>(ias15->adaptive_mode);
        break;
    }
    case IntegratorType::WHFast:
    {
        auto const* whfast = static_cast<reb_integrator_whfast_state const*>(state);
        s.whfast_corrector = whfast->corrector;
        s.whfast_coordinates = static_cast<WHFastCoordinates>(whfast->coordinates);
        s.whfast_safe_mode = whfast->safe_mode != 0;
        s.whfast_kernel = static_cast<WHFastKernel>(whfast->kernel);
        s.whfast_corrector2 = whfast->corrector2 != 0;
        s.whfast_keep_unsynchronized = whfast->keep_unsynchronized != 0;
        break;
    }
    case IntegratorType::Mercurius:
    {
        // The switching function is a function pointer: not in the file.
        auto const* mercurius = static_cast<reb_integrator_mercurius_state const*>(state);
        s.hybrid_r_crit_hill = mercurius->r_crit_hill;
        s.mercurius_safe_mode = mercurius->safe_mode != 0;
        break;
    }
    case IntegratorType::TRACE:
    {
        auto const* trace = static_cast<reb_integrator_trace_state const*>(state);
        s.hybrid_r_crit_hill = trace->r_crit_hill;
        s.trace_peri_mode = static_cast<TracePeriMode>(trace->peri_mode);
        s.trace_peri_crit_eta = trace->peri_crit_eta;
        break;
    }
    case IntegratorType::BS:
    {
        auto const* bs = static_cast<reb_integrator_bs_state const*>(state);
        s.bs_eps_rel = bs->eps_rel;
        s.bs_eps_abs = bs->eps_abs;
        s.bs_min_dt = bs->min_dt;
        s.bs_max_dt = bs->max_dt;
        break;
    }
    case IntegratorType::Leapfrog:
        s.leapfrog_order = static_cast<reb_integrator_leapfrog_state const*>(state)->order;
        break;
    case IntegratorType::SABA:
    {
        auto const* saba = static_cast<reb_integrator_saba_state const*>(state);
        s.saba_type = static_cast<SabaType>(saba->type);
        s.saba_safe_mode = saba->safe_mode != 0;
        s.saba_keep_unsynchronized = saba->keep_unsynchronized != 0;
        break;
    }
    case IntegratorType::EOS:
    {
        auto const* eos = static_cast<reb_integrator_eos_state const*>(state);
        s.eos_phi0 = static_cast<EosScheme>(eos->phi0);
        s.eos_phi1 = static_cast<EosScheme>(eos->phi1);
        s.eos_n = eos->n;
        s.eos_safe_mode = eos->safe_mode != 0;
        break;
    }
    case IntegratorType::JANUS:
    {
        auto const* janus = static_cast<reb_integrator_janus_state const*>(state);
        s.janus_order = janus->order;
        s.janus_scale_pos = janus->scale_pos;
        s.janus_scale_vel = janus->scale_vel;
        break;
    }
    case IntegratorType::SEI:
        break;
    }
    return s;
}

// JANUS stores positions / scale_pos and velocities / scale_vel as 64 bit
// integers: they must fit, with room for the orbits to evolve.
std::optional<std::string> check_janus_grid(reb_simulation const& r, IntegratorSettings const& s)
{
    double max_pos = 0.0, max_vel = 0.0;
    for (std::size_t i = 0; i < r.N; ++i)
    {
        auto const& p = r.particles[i];
        max_pos = std::max({ max_pos, std::abs(p.x), std::abs(p.y), std::abs(p.z) });
        max_vel = std::max({ max_vel, std::abs(p.vx), std::abs(p.vy), std::abs(p.vz) });
    }
    // Largest integer is ~9.2e18; leave a factor ~10 of margin.
    constexpr double limit = 1e18;
    // Smallest power of ten that leaves a factor ~100 of margin.
    auto const suggestion = [](double value) { return std::pow(10.0, std::ceil(std::log10(value / 1e17))); };
    if (max_pos / s.janus_scale_pos > limit)
        return std::format("JANUS: positions up to {:.3g} do not fit its integer grid with a position scale of {:.3g}. "
                           "Use a position scale of at least {:.0e}.",
            max_pos, s.janus_scale_pos, suggestion(max_pos));
    if (max_vel / s.janus_scale_vel > limit)
        return std::format("JANUS: velocities up to {:.3g} do not fit its integer grid with a velocity scale of "
                           "{:.3g}. Use a velocity scale of at least {:.0e}.",
            max_vel, s.janus_scale_vel, suggestion(max_vel));
    return std::nullopt;
}

std::string path_string(std::filesystem::path const& path)
{
    auto const u8 = path.u8string();
    return { u8.begin(), u8.end() };
}

} // namespace

std::expected<reb_particle, std::string> make_particle(reb_simulation& sim, BodySpec const& body)
{
    if (body.mode == BodyInitMode::Cartesian)
    {
        reb_particle p {};
        p.m = body.mass;
        p.r = body.radius;
        p.x = body.position[0];
        p.y = body.position[1];
        p.z = body.position[2];
        p.vx = body.velocity[0];
        p.vy = body.velocity[1];
        p.vz = body.velocity[2];
        return p;
    }

    if (sim.N == 0)
        return std::unexpected("an orbit needs a primary, but no body was added before");

    reb_particle primary {};
    if (body.primary == primary_jacobi)
        primary = reb_simulation_com(&sim);
    else if (body.primary >= 0 && std::cmp_less(body.primary, sim.N))
        primary = sim.particles[body.primary];
    else
        return std::unexpected("invalid primary index");

    double f = body.anomaly;
    if (body.anomaly_type == AnomalyType::Mean)
    {
        if (body.e >= 1.0)
            return std::unexpected("the mean anomaly is only supported for bound orbits (e < 1)");
        f = reb_M_to_f(body.e, body.anomaly);
    }

    int err = 0;
    reb_particle p = reb_particle_from_orbit_err(sim.G, primary, body.mass, body.a, body.e, body.inc, body.big_omega,
        body.omega, f, &err);
    switch (err)
    {
    case 0:
        break;
    case 1:
        return std::unexpected("cannot set e exactly to 1");
    case 2:
        return std::unexpected("eccentricity must be positive");
    case 3:
        return std::unexpected("bound orbit (a > 0) must have e < 1");
    case 4:
        return std::unexpected("unbound orbit (a < 0) must have e > 1");
    case 5:
        return std::unexpected("unbound orbit cannot have this true anomaly");
    case 6:
        return std::unexpected("the primary has no mass");
    default:
        return std::unexpected(std::format("REBOUND could not build this orbit (error {})", err));
    }
    p.r = body.radius;
    return p;
}

Simulation::Simulation(reb_simulation* sim)
    : m_sim(sim)
{
    m_sim->save_messages = 1; // collect messages instead of printing them
}

std::expected<Simulation, std::string> Simulation::create(SimulationSetup const& setup)
{
    if (auto const issues = setup.validate(); !issues.empty())
        return std::unexpected(issues.front());

    Simulation simulation(reb_simulation_create());
    auto& r = simulation.raw();

    apply_integrator(r, setup.integrator);
    apply_physics(r, setup);
    simulation.set_hard_sphere(setup);

    for (auto const [index, body] : std::views::enumerate(setup.bodies))
    {
        auto particle = make_particle(r, body);
        if (!particle)
        {
            auto const name = body.name.empty() ? std::format("#{}", index) : body.name;
            return std::unexpected(std::format("Body {}: {}", name, particle.error()));
        }
        reb_simulation_add(&r, *particle);
        auto const name = body.name.empty() ? std::format("body{}", index) : body.name;
        reb_particle_set_name(&r.particles[r.N - 1], name.c_str());
        simulation.m_colors_by_name[name] = body.color;
    }

    if (setup.ring.enabled)
        simulation.add_ring_patch(setup);

    if (auto const active = setup.active_particle_count())
        r.N_active = *active;
    if (setup.move_to_com && r.N > 0)
        reb_simulation_move_to_com(&r);

    apply_boundary(r, setup.boundary);
    if (setup.boundary.type != BoundaryCondition::None)
    {
        auto const size = setup.boundary.box_size();
        for (std::size_t i = 0; i < r.N; ++i)
        {
            auto const& p = r.particles[i];
            if (std::abs(p.x) > size[0] / 2.0 || std::abs(p.y) > size[1] / 2.0 || std::abs(p.z) > size[2] / 2.0)
                return std::unexpected(std::format("Body {} starts outside of the simulation box ({} x {} x {}{}).",
                    simulation.name_of(i), size[0], size[1], size[2],
                    setup.move_to_com ? ", after moving to the center of mass frame" : ""));
        }
    }

    if (setup.integrator.type == IntegratorType::JANUS)
    {
        if (auto const problem = check_janus_grid(r, setup.integrator))
            return std::unexpected(*problem);
    }

    // Last: the random deviation vectors are drawn for the particles in the
    // simulation, in their final frame.
    if (setup.chaos.megno)
        reb_simulation_init_megno_seed(&r, setup.chaos.seed);

    simulation.reset_conservation_reference();
    return simulation;
}

std::expected<Simulation::Loaded, std::string> Simulation::load_from_file(std::filesystem::path const& path)
{
    std::error_code ec;
    if (!std::filesystem::exists(path, ec))
        return std::unexpected(std::format("File not found: {}", path_string(path)));

    auto const filename = path_string(path);
    reb_simulation* raw = reb_simulation_create_from_file(const_cast<char*>(filename.c_str()), -1);
    if (!raw)
        return std::unexpected(std::format("REBOUND could not read {}", filename));

    Simulation simulation(raw);
    std::vector<std::string> notes;

    SimulationSetup base;
    base.title = path.stem().string();
    base.g = raw->G;
    base.units = UnitSystem::Custom;
    for (auto const& info : unit_systems)
    {
        if (info.system != UnitSystem::Custom && std::abs(info.g - raw->G) <= 1e-12 * info.g)
        {
            base.units = info.system;
            break;
        }
    }
    base.softening = raw->softening;
    base.move_to_com = false; // keep the frame stored in the file
    if (auto integrator = read_integrator(*raw))
    {
        base.integrator = *integrator;
        // Function pointers are not stored in REBOUND files.
        if (integrator->type == IntegratorType::Mercurius)
            notes.emplace_back("MERCURIUS's switching function is not stored in REBOUND files; using MERCURY's.");
        if (integrator->type == IntegratorType::TRACE)
            notes.emplace_back("TRACE's pericenter switching function is not stored in REBOUND files; using the "
                               "default one.");
        apply_integrator_functions(*raw, base.integrator);
    }
    else
    {
        notes.emplace_back(std::format("Integrator '{}' is not supported by the GUI; using IAS15.",
            raw->integrator.name ? raw->integrator.name : "?"));
        apply_integrator(*raw, base.integrator);
    }
    if (raw->gravity == reb_simulation::REB_GRAVITY_COMPENSATED)
        base.gravity = GravityMode::Compensated;
    if (raw->gravity == reb_simulation::REB_GRAVITY_TREE)
    {
        base.gravity = GravityMode::Tree;
        base.opening_angle = std::sqrt(raw->opening_angle2);
    }
    switch (raw->collision)
    {
    case reb_simulation::REB_COLLISION_DIRECT:
        base.collision = CollisionDetection::Direct;
        break;
    case reb_simulation::REB_COLLISION_TREE:
        base.collision = CollisionDetection::Tree;
        break;
    case reb_simulation::REB_COLLISION_LINE:
        base.collision = CollisionDetection::Line;
        break;
    case reb_simulation::REB_COLLISION_LINETREE:
        base.collision = CollisionDetection::LineTree;
        break;
    default:
        base.collision = CollisionDetection::None;
        break;
    }
    base.boundary = read_boundary(*raw).value_or(BoundarySettings {});
    base.shearing_sheet.omega = raw->OMEGA;
    base.shearing_sheet.omega_z = raw->OMEGAZ > 0.0 && raw->OMEGAZ != raw->OMEGA ? raw->OMEGAZ : 0.0;
    if (base.collision != CollisionDetection::None)
    {
        // Function pointers are not stored in REBOUND files.
        notes.emplace_back(base.is_shearing_sheet()
                ? "Collision resolution is not stored in REBOUND files; using hard spheres with REBOUND's default "
                  "(elastic) coefficient of restitution."
                : "Collision resolution is not stored in REBOUND files; using 'merge'.");
        if (base.is_shearing_sheet())
        {
            base.collision_resolution = CollisionResolution::HardSphere;
            base.hard_sphere.minimum_velocity = raw->minimum_collision_velocity;
        }
        restore_function_pointers(*raw, base);
        if (base.collision_resolution == CollisionResolution::Merge)
            raw->track_energy_offset = 1;
    }
    // The MEGNO state (variational particles and running sums) is in the file.
    base.chaos.megno = raw->calculate_megno != 0;
    base.chaos.seed = raw->rand_seed;
    if (raw->N_var > 0 && !base.chaos.megno)
        notes.emplace_back("The file contains variational equations: they are integrated but not shown.");

    for (std::size_t i = 0; i < raw->N; ++i)
    {
        auto const& p = raw->particles[i];
        auto const name = p.name ? std::string(p.name) : std::format("body{}", i);
        if (!p.name)
            reb_particle_set_name(&raw->particles[i], name.c_str());
        simulation.m_colors_by_name[name] = default_color(i);
    }

    auto setup = simulation.capture_setup(base);
    simulation.reset_conservation_reference();
    for (auto& message : simulation.drain_messages())
        notes.push_back(std::move(message.text));

    return Loaded { std::move(simulation), std::move(setup), std::move(notes) };
}

std::string Simulation::serialize() const
{
    char* buffer = nullptr;
    std::size_t size = 0;
    // REBOUND does not modify the simulation, but its API is not const-correct.
    reb_binarydata_simulation_to_stream(const_cast<reb_simulation*>(m_sim.get()), &buffer, &size);
    std::string data(buffer, size);
    std::free(buffer);
    return data;
}

std::expected<Simulation, std::string> Simulation::deserialize(std::string_view data, SimulationSetup const& setup,
    std::vector<std::string>& notes)
{
    if (data.empty())
        return std::unexpected("Empty REBOUND state");
    // REBOUND reads through a FILE* opened on the buffer: it needs a mutable copy.
    std::string buffer(data);
    int warnings = 0;
    std::unique_ptr<reb_simulationarchive, decltype(&reb_simulationarchive_free)> archive(
        reb_simulationarchive_create_from_buffer_with_messages(buffer.data(), buffer.size(), &warnings),
        &reb_simulationarchive_free);
    Simulation simulation(reb_simulation_create());
    if (archive && !(warnings & 1))
        reb_simulation_init_from_simulationarchive_with_messages(&simulation.raw(), archive.get(), -1, &warnings);
    for (auto const& warning : binary_warnings)
    {
        if (!(warnings & warning.bit))
            continue;
        if (warning.fatal)
            return std::unexpected(std::format("REBOUND state: {}", warning.text));
        notes.emplace_back(std::format("REBOUND state: {}", warning.text));
    }

    auto& r = simulation.raw();
    r.save_messages = 1;
    restore_function_pointers(r, setup);
    simulation.set_hard_sphere(setup);
    for (std::size_t i = 0; i < r.N; ++i)
    {
        auto const name = r.particles[i].name ? std::string(r.particles[i].name) : std::format("body{}", i);
        if (!r.particles[i].name)
            reb_particle_set_name(&r.particles[i], name.c_str());
        simulation.m_colors_by_name[name] = default_color(i);
    }
    for (auto const& body : setup.bodies)
        if (!body.name.empty())
            simulation.m_colors_by_name[body.name] = body.color;
    simulation.reset_conservation_reference();
    for (auto& message : simulation.drain_messages())
        notes.push_back(std::move(message.text));
    return simulation;
}

void Simulation::set_hard_sphere(SimulationSetup const& setup)
{
    auto& r = *m_sim;
    bool const custom = setup.collision != CollisionDetection::None
        && setup.collision_resolution == CollisionResolution::HardSphere
        && setup.hard_sphere.restitution != RestitutionModel::Elastic;
    if (!custom)
    {
        r.coefficient_of_restitution = nullptr; // elastic
        return;
    }
    m_hard_sphere = std::make_unique<HardSphereSettings>(setup.hard_sphere);
    r.extras = m_hard_sphere.get();
    r.coefficient_of_restitution = restitution_callback;
}

void Simulation::add_ring_patch(SimulationSetup const& setup)
{
    // Same algorithm and order of random draws as REBOUND's shearing sheet
    // example, so that exported scripts generate the same particles.
    auto& r = *m_sim;
    auto const& ring = setup.ring;
    auto const size = setup.boundary.box_size();
    r.rand_seed = ring.seed;
    double const total_mass = ring.surface_density * size[0] * size[1];
    double mass = 0.0;
    std::size_t index = 0;
    while (mass < total_mass)
    {
        reb_particle p {};
        p.x = reb_random_uniform(&r, -size[0] / 2.0, size[0] / 2.0);
        p.y = reb_random_uniform(&r, -size[1] / 2.0, size[1] / 2.0);
        p.z = reb_random_normal(&r, ring.thickness * ring.thickness); // REBOUND takes the variance
        p.vy = -1.5 * p.x * setup.shearing_sheet.omega;
        p.r = reb_random_powerlaw(&r, ring.radius_min, ring.radius_max, ring.radius_slope);
        p.m = ring.particle_density * 4.0 / 3.0 * std::numbers::pi * p.r * p.r * p.r;
        reb_simulation_add(&r, p);
        auto const name = std::format("ring{}", index++);
        reb_particle_set_name(&r.particles[r.N - 1], name.c_str());
        m_colors_by_name[name] = ring.color;
        mass += p.m;
    }
}

void Simulation::reset_conservation_reference()
{
    // O(N^2), and not conserved in a shearing sheet: skipped there.
    m_initial_energy = is_shearing_sheet() ? 0.0 : energy();
    m_initial_angular_momentum = angular_momentum();
}

Simulation::AdvanceResult Simulation::advance_to(double target_time, std::chrono::duration<double> wall_budget,
    AdvanceOptions const& options)
{
    bool const exact = options.exact;
    using clock = std::chrono::steady_clock;
    AdvanceResult result;
    if (has_stopped() || m_sim->N == 0)
        return result;
    // A target behind the current time (in the integration direction) is
    // already reached: an overshooting step is never undone.
    double const direction = integrates_backward() ? -1.0 : 1.0;

    auto const start = clock::now();
    auto const budget = wall_budget.count();
    constexpr std::size_t max_batch = 100'000;
    double max_span = options.max_batch_span;

    while (direction * (target_time - m_sim->t) > 0.0)
    {
        double const elapsed = std::chrono::duration<double>(clock::now() - start).count();
        if (elapsed >= budget)
            return result;

        // Number of steps that fits both in the remaining simulated time and
        // in the remaining wall time budget.
        double const step_size = std::abs(m_sim->dt) > 0.0 ? std::abs(m_sim->dt) : 1.0;
        double const steps_left = direction * (target_time - m_sim->t) / step_size;
        // Adaptive integrators can grow their timestep within a batch, so in
        // exact mode they advance one step at a time near the target.
        bool const adaptive = !integrator_description(current_integrator()).fixed_timestep;
        if (exact && steps_left <= (adaptive ? 1.0 : 2.0))
        {
            // Let REBOUND shorten the final step(s) to finish exactly on time.
            auto const before = m_sim->steps_done;
            auto const dcrit = check_backward_dcrit();
            reb_simulation_integrate(m_sim.get(), target_time);
            report_backward_dcrit(dcrit);
            result.steps += m_sim->steps_done - before;
            result.reached_target = !has_stopped();
            if (options.after_batch)
                options.after_batch(*this);
            return result;
        }
        auto by_time = static_cast<std::size_t>(std::ceil(std::min(steps_left, static_cast<double>(max_batch))));
        if (exact)
            by_time = adaptive ? 1 : static_cast<std::size_t>(std::floor(steps_left - 1.0));
        // Stop regularly so that the caller can observe the trajectory (never
        // shortens a step: at least one full step per batch).
        if (max_span >= 0.0 && std::isfinite(max_span))
            by_time = std::min(by_time, static_cast<std::size_t>(std::min(max_span / step_size, 1e9)));
        std::size_t by_wall = 1;
        if (m_seconds_per_step > 0.0)
            by_wall = static_cast<std::size_t>((budget - elapsed) / m_seconds_per_step);
        auto const batch = std::clamp<std::size_t>(std::min(by_time, by_wall), 1, max_batch);

        auto const batch_start = clock::now();
        auto const dcrit = check_backward_dcrit();
        reb_simulation_steps(m_sim.get(), batch);
        report_backward_dcrit(dcrit);
        double const batch_seconds = std::chrono::duration<double>(clock::now() - batch_start).count();
        double const per_step = batch_seconds / static_cast<double>(batch);
        m_seconds_per_step = m_seconds_per_step > 0.0 ? 0.7 * m_seconds_per_step + 0.3 * per_step : per_step;
        result.steps += batch;
        if (options.after_batch)
            max_span = options.after_batch(*this);

        if (has_stopped())
            return result;
    }
    result.reached_target = true;
    return result;
}

void Simulation::step(std::size_t count)
{
    if (has_stopped() || m_sim->N == 0)
        return;
    auto const dcrit = check_backward_dcrit();
    reb_simulation_steps(m_sim.get(), count);
    report_backward_dcrit(dcrit);
}

Simulation::DcritCheck Simulation::check_backward_dcrit() const
{
    DcritCheck check { .particles = m_sim->N };
    if (!integrates_backward() || current_integrator() != IntegratorType::Mercurius || !m_sim->integrator.state)
        return check;
    // Same conditions as in reb_integrator_mercurius_step(): first step, or
    // particles were added, removed (merges) or modified.
    auto const* mercurius = static_cast<reb_integrator_mercurius_state const*>(m_sim->integrator.state);
    check.recomputes = m_sim->did_modify_particles != 0 || mercurius->N_allocated_dcrit < m_sim->N;
    return check;
}

void Simulation::report_backward_dcrit(DcritCheck const& before)
{
    if (!integrates_backward() || current_integrator() != IntegratorType::Mercurius)
        return;
    // Particles removed during the batch (merges) trigger a recomputation at
    // the next step: already done unless the flag is still pending, in which
    // case the next check reports it.
    bool const removed_during_batch = m_sim->N != before.particles && m_sim->did_modify_particles == 0;
    if (before.recomputes || removed_during_batch)
        reb_simulation_warning(m_sim.get(),
            "MERCURIUS recomputed its switching radii while integrating backward: they only use the Hill and "
            "physical radii, not the velocity criteria, so close encounters may be less accurate. Integrate "
            "forward for at least one step after adding or removing particles to avoid it.");
}

std::optional<std::string> Simulation::backward_unsupported_reason() const
{
    auto const& desc = integrator_description(current_integrator());
    if (!desc.supports_backward)
        return std::format("{} cannot integrate backward in time.", desc.label);
    // MEGNO is a time average since its initialization: REBOUND assumes that
    // the time increases.
    if (computes_megno())
        return "MEGNO can only be computed forward in time.";
    return std::nullopt;
}

bool Simulation::supports_backward() const
{
    return !backward_unsupported_reason();
}

double Simulation::megno() const
{
    return computes_megno() ? reb_simulation_megno(m_sim.get()) : 0.0;
}

double Simulation::lyapunov() const
{
    return computes_megno() ? reb_simulation_lyapunov(m_sim.get()) : 0.0;
}

bool Simulation::set_backward(bool backward)
{
    if (backward == integrates_backward())
        return true;
    if (backward && !supports_backward())
        return false;
    // Same as reb_simulation_integrate() when the target is behind: particles
    // are synchronized after every batch, so only the sign of dt changes.
    // IAS15 must not extrapolate its predictor from the previous step, done
    // in the other direction.
    synchronize_fully();
    m_sim->dt = -m_sim->dt;
    m_sim->dt_last_done = 0.0;
    return true;
}

void Simulation::synchronize_fully()
{
    // With keep_unsynchronized, WHFast and SABA only synchronize a copy and
    // continue from their unsynchronized state: turn it off for this
    // synchronization.
    unsigned* keep_flag = nullptr;
    if (m_sim->integrator.state)
    {
        auto const name = current_integrator_name(*m_sim);
        if (name == "whfast")
            keep_flag = &static_cast<reb_integrator_whfast_state*>(m_sim->integrator.state)->keep_unsynchronized;
        else if (name == "saba")
            keep_flag = &static_cast<reb_integrator_saba_state*>(m_sim->integrator.state)->keep_unsynchronized;
    }
    unsigned const keep = keep_flag ? std::exchange(*keep_flag, 0u) : 0u;
    reb_simulation_synchronize(m_sim.get());
    if (keep_flag)
        *keep_flag = keep;
}

bool Simulation::remove_particle(std::size_t index)
{
    if (index >= m_sim->N || !can_remove_particles())
        return false;
    synchronize_fully(); // the particle array must be the current state
    return reb_simulation_remove_particle(m_sim.get(), index) == 0;
}

std::optional<std::uint64_t> Simulation::ias15_iterations_max_exceeded() const
{
    if (current_integrator_name(*m_sim) != "ias15" || !m_sim->integrator.state)
        return std::nullopt;
    return static_cast<reb_integrator_ias15_state const*>(m_sim->integrator.state)->iterations_max_exceeded;
}

std::string_view Simulation::describe_status(REB_STATUS status)
{
    switch (status)
    {
    case REB_STATUS_SUCCESS:
    case REB_STATUS_RUNNING:
    case REB_STATUS_LAST_STEP:
    case REB_STATUS_PAUSED:
    case REB_STATUS_SINGLE_STEP:
    case REB_STATUS_SCREENSHOT:
    case REB_STATUS_SCREENSHOT_READY:
        return "OK";
    case REB_STATUS_GENERIC_ERROR:
        return "Integration error";
    case REB_STATUS_NO_PARTICLES:
        return "No particles left";
    case REB_STATUS_ENCOUNTER:
        return "Stopped: close encounter";
    case REB_STATUS_ESCAPE:
        return "Stopped: particle escaped";
    case REB_STATUS_USER:
        return "Stopped by user";
    case REB_STATUS_SIGINT:
        return "Interrupted";
    case REB_STATUS_COLLISION:
        return "Stopped: collision";
    }
    return "Unknown status";
}

IntegratorType Simulation::current_integrator() const
{
    if (m_sim->integrator.name)
    {
        std::string_view const name = m_sim->integrator.name;
        auto const it = std::ranges::find(integrator_descriptions, name, &IntegratorDescription::rebound_name);
        if (it != integrator_descriptions.end())
            return it->type;
    }
    return IntegratorType::IAS15;
}

double Simulation::energy() const
{
    return reb_simulation_energy(m_sim.get());
}

double Simulation::relative_energy_error() const
{
    if (m_initial_energy == 0.0)
        return std::abs(energy());
    return std::abs((energy() - m_initial_energy) / m_initial_energy);
}

reb_vec3d Simulation::angular_momentum() const
{
    return reb_simulation_angular_momentum(m_sim.get());
}

double Simulation::relative_angular_momentum_error() const
{
    auto const l = angular_momentum();
    auto const& l0 = m_initial_angular_momentum;
    double const dx = l.x - l0.x, dy = l.y - l0.y, dz = l.z - l0.z;
    double const norm0 = std::sqrt(l0.x * l0.x + l0.y * l0.y + l0.z * l0.z);
    double const diff = std::sqrt(dx * dx + dy * dy + dz * dz);
    return norm0 > 0.0 ? diff / norm0 : diff;
}

Simulation::SheetStatistics Simulation::sheet_statistics() const
{
    SheetStatistics stats;
    double const omega = m_sim->OMEGA;
    // Velocity relative to the Keplerian shear flow vy = -1.5 OMEGA x.
    auto const peculiar = [omega](reb_particle const& p) {
        return std::array { p.vx, p.vy + 1.5 * omega * p.x, p.vz };
    };
    double mass = 0.0;
    double cross_section = 0.0;
    std::array<double, 3> mean {};
    for (auto const& p : particles())
    {
        mass += p.m;
        cross_section += std::numbers::pi * p.r * p.r;
        auto const v = peculiar(p);
        for (std::size_t k = 0; k < 3; ++k)
            mean[k] += p.m * v[k];
    }
    if (mass > 0.0)
    {
        double v2 = 0.0, z2 = 0.0;
        for (auto const& p : particles())
        {
            auto const v = peculiar(p);
            for (std::size_t k = 0; k < 3; ++k)
            {
                double const dv = v[k] - mean[k] / mass;
                v2 += p.m * dv * dv;
            }
            z2 += p.m * p.z * p.z;
        }
        stats.velocity_dispersion = std::sqrt(v2 / mass);
        stats.rms_height = std::sqrt(z2 / mass);
    }
    if (auto const size = box_size())
        stats.optical_depth = cross_section / ((*size)[0] * (*size)[1]);
    return stats;
}

std::string_view Simulation::name_of(std::size_t index) const
{
    if (index >= m_sim->N || !m_sim->particles[index].name)
        return {};
    return m_sim->particles[index].name;
}

Color Simulation::color_of(std::size_t index) const
{
    auto const name = name_of(index);
    if (!name.empty())
    {
        if (auto const it = m_colors_by_name.find(std::string(name)); it != m_colors_by_name.end())
            return it->second;
    }
    return default_color(index);
}

void Simulation::set_color(std::size_t index, Color color)
{
    if (auto const name = name_of(index); !name.empty())
        m_colors_by_name[std::string(name)] = color;
}

std::vector<LogMessage> Simulation::drain_messages()
{
    std::vector<LogMessage> messages;
    std::array<char, 1024> buffer {};
    while (reb_pop_message(m_sim->messages, buffer.data()))
    {
        LogMessage message;
        switch (buffer[0])
        {
        case 'e':
            message.level = LogMessage::Level::Error;
            break;
        case 'w':
            message.level = LogMessage::Level::Warning;
            break;
        default:
            message.level = LogMessage::Level::Info;
            break;
        }
        message.text = std::string(buffer.data() + 1);
        messages.push_back(std::move(message));
    }
    return messages;
}

std::expected<void, std::string> Simulation::save_snapshot(std::filesystem::path const& path, bool overwrite)
{
    std::error_code ec;
    if (overwrite && std::filesystem::exists(path, ec) && !std::filesystem::remove(path, ec))
        return std::unexpected(std::format("Cannot overwrite {}: {}", path_string(path), ec.message()));

    reb_simulation_save_to_file(m_sim.get(), path_string(path).c_str());
    if (!std::filesystem::exists(path, ec))
        return std::unexpected(std::format("REBOUND could not write {}", path_string(path)));
    return {};
}

std::expected<void, std::string> Simulation::start_archive(std::filesystem::path const& path, double interval,
    bool overwrite)
{
    if (!(interval > 0.0))
        return std::unexpected("The archive interval must be positive.");
    std::error_code ec;
    if (overwrite && std::filesystem::exists(path, ec) && !std::filesystem::remove(path, ec))
        return std::unexpected(std::format("Cannot overwrite {}: {}", path_string(path), ec.message()));

    // Force REBOUND to schedule the next output from the current time.
    m_sim->simulationarchive_auto_interval = 0.0;
    reb_simulation_save_to_file_interval(m_sim.get(), path_string(path).c_str(), interval);
    return {};
}

void Simulation::stop_archive()
{
    std::free(m_sim->simulationarchive_filename);
    m_sim->simulationarchive_filename = nullptr;
    m_sim->simulationarchive_auto_interval = 0.0;
}

std::optional<std::array<double, 3>> Simulation::box_size() const
{
    if (m_sim->boundary == reb_simulation::REB_BOUNDARY_NONE || m_sim->root_size <= 0.0)
        return std::nullopt;
    auto const s = m_sim->root_size;
    return std::array { s * static_cast<double>(m_sim->N_root_x), s * static_cast<double>(m_sim->N_root_y),
        s * static_cast<double>(m_sim->N_root_z) };
}

SimulationSetup Simulation::capture_setup(SimulationSetup const& base) const
{
    SimulationSetup setup = base;
    setup.bodies.clear();
    setup.move_to_com = false; // positions are already in the frame we want
    setup.integrator.dt = std::abs(m_sim->dt);

    for (std::size_t i = 0; i < m_sim->N; ++i)
    {
        auto const& p = m_sim->particles[i];
        BodySpec body;
        body.name = std::string(name_of(i));
        body.mass = p.m;
        body.radius = p.r;
        body.color = color_of(i);
        body.mode = BodyInitMode::Cartesian;
        body.position = { p.x, p.y, p.z };
        body.velocity = { p.vx, p.vy, p.vz };
        setup.bodies.push_back(std::move(body));
    }
    return setup;
}

} // namespace rgui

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

#include "core/CodeExport.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <format>
#include <iterator>
#include <ranges>
#include <string_view>

namespace rgui
{

namespace
{

// Shortest representation that round-trips exactly.
std::string num(double value)
{
    return std::format("{}", value);
}

std::string quoted(std::string_view text)
{
    std::string out = "\"";
    for (char const c : text)
    {
        switch (c)
        {
        case '"':
            out += "\\\"";
            break;
        case '\\':
            out += "\\\\";
            break;
        case '\n':
            out += "\\n";
            break;
        default:
            out += c;
        }
    }
    out += '"';
    return out;
}

std::string unit_comment(SimulationSetup const& setup)
{
    auto const& info = unit_info(setup.units);
    if (info.length.empty())
        return {};
    return std::format("units: {}, {}, {}", info.length, info.time, info.mass);
}

std::string_view collision_name(CollisionDetection c)
{
    switch (c)
    {
    case CollisionDetection::Direct:
        return "direct";
    case CollisionDetection::Line:
        return "line";
    case CollisionDetection::Tree:
        return "tree";
    case CollisionDetection::LineTree:
        return "linetree";
    case CollisionDetection::None:
        break;
    }
    return "none";
}

std::string_view resolve_name(CollisionResolution c)
{
    switch (c)
    {
    case CollisionResolution::HardSphere:
        return "hardsphere";
    case CollisionResolution::Halt:
        return "halt";
    case CollisionResolution::Merge:
        break;
    }
    return "merge";
}

bool uses_compensated_gravity(SimulationSetup const& setup)
{
    auto const t = setup.integrator.type;
    return setup.gravity == GravityMode::Compensated
        && (t == IntegratorType::IAS15 || t == IntegratorType::Leapfrog || t == IntegratorType::BS);
}

std::string_view boundary_name(BoundaryCondition b)
{
    switch (b)
    {
    case BoundaryCondition::Open:
        return "open";
    case BoundaryCondition::Periodic:
        return "periodic";
    case BoundaryCondition::Shear:
        return "shear";
    case BoundaryCondition::None:
        break;
    }
    return "none";
}

// Name of a REBOUND C enum value from its Python name ("linetree" -> "LINETREE").
std::string upper(std::string_view text)
{
    std::string out(text);
    std::ranges::transform(out, out.begin(), [](unsigned char c) { return static_cast<char>(std::toupper(c)); });
    return out;
}

bool has_ghost_boxes(BoundaryCondition b)
{
    return b == BoundaryCondition::Periodic || b == BoundaryCondition::Shear;
}

bool uses_restitution_function(SimulationSetup const& setup)
{
    return setup.collision != CollisionDetection::None && setup.collision_resolution == CollisionResolution::HardSphere
        && setup.hard_sphere.restitution != RestitutionModel::Elastic;
}

bool uses_minimum_collision_velocity(SimulationSetup const& setup)
{
    return setup.collision != CollisionDetection::None && setup.collision_resolution == CollisionResolution::HardSphere
        && setup.hard_sphere.minimum_velocity > 0.0;
}

// Values baked into the ring generation code. They are computed exactly as in
// Simulation::add_ring_patch so that the generated particles are identical.
struct RingConstants
{
    double half_x;
    double half_y;
    double variance;
    double total_mass;
};

RingConstants ring_constants(SimulationSetup const& setup)
{
    auto const size = setup.boundary.box_size();
    auto const& ring = setup.ring;
    return { size[0] / 2.0, size[1] / 2.0, ring.thickness * ring.thickness,
        ring.surface_density * size[0] * size[1] };
}

std::string body_label(BodySpec const& body, std::size_t index)
{
    return body.name.empty() ? std::format("body{}", index) : body.name;
}

} // namespace

// ---------------------------------------------------------------------------
// Python
// ---------------------------------------------------------------------------

std::string export_python(SimulationSetup const& setup, CodeExportOptions const& options)
{
    std::string out;
    auto line = [&out]<typename... Args>(std::format_string<Args...> fmt, Args&&... args) {
        std::format_to(std::back_inserter(out), fmt, std::forward<Args>(args)...);
        out += '\n';
    };
    auto const& integrator = setup.integrator;
    auto const& desc = integrator_description(integrator.type);

    line("# {}", setup.title);
    line("# Generated by rebound-gui. Requires the REBOUND Python package: pip install rebound");
    // Function pointers of the integrator state are set through ctypes.
    bool const sets_function_pointer
        = (integrator.type == IntegratorType::Mercurius && integrator.mercurius_switching != MercuriusSwitching::Mercury)
        || (integrator.type == IntegratorType::TRACE && integrator.trace_peri_switching != TracePeriSwitching::Default);
    if (sets_function_pointer || setup.ring.enabled)
        line("import ctypes");
    if (setup.ring.enabled)
        line("import math");
    line("import rebound");
    line("");
    line("sim = rebound.Simulation()");
    if (auto const units = unit_comment(setup); !units.empty())
        line("sim.G = {}  # {}", num(setup.g), units);
    else
        line("sim.G = {}", num(setup.g));

    line("sim.integrator = {}", quoted(desc.rebound_name));
    line("sim.dt = {}", num(integrator.dt));
    switch (integrator.type)
    {
    case IntegratorType::IAS15:
        line("sim.integrator.epsilon = {}", num(integrator.ias15_epsilon));
        if (integrator.ias15_min_dt > 0.0)
            line("sim.integrator.min_dt = {}", num(integrator.ias15_min_dt));
        if (integrator.ias15_adaptive_mode != Ias15AdaptiveMode::PRS23)
            line("sim.integrator.adaptive_mode = {}",
                quoted(ias15_adaptive_mode_code_names[static_cast<std::size_t>(integrator.ias15_adaptive_mode)]));
        break;
    case IntegratorType::WHFast:
        line("sim.integrator.corrector = {}", integrator.whfast_corrector);
        line("sim.integrator.coordinates = {}",
            quoted(whfast_coordinate_code_names[static_cast<std::size_t>(integrator.whfast_coordinates)]));
        line("sim.integrator.safe_mode = {}", integrator.whfast_safe_mode ? 1 : 0);
        if (integrator.whfast_kernel != WHFastKernel::Default)
            line("sim.integrator.kernel = {}",
                quoted(whfast_kernel_code_names[static_cast<std::size_t>(integrator.whfast_kernel)]));
        if (integrator.whfast_corrector2)
            line("sim.integrator.corrector2 = 1");
        if (integrator.whfast_keep_unsynchronized)
            line("sim.integrator.keep_unsynchronized = 1");
        break;
    case IntegratorType::Mercurius:
        line("sim.integrator.r_crit_hill = {}", num(integrator.hybrid_r_crit_hill));
        if (!integrator.mercurius_safe_mode)
            line("sim.integrator.safe_mode = 0");
        if (integrator.mercurius_switching != MercuriusSwitching::Mercury)
            line("sim.integrator.L = ctypes.cast(rebound.clibrebound.{}, ctypes.c_void_p).value",
                mercurius_switching_functions[static_cast<std::size_t>(integrator.mercurius_switching)]);
        break;
    case IntegratorType::TRACE:
        line("sim.integrator.r_crit_hill = {}", num(integrator.hybrid_r_crit_hill));
        if (integrator.trace_peri_switching == TracePeriSwitching::Default)
        {
            line("sim.integrator.peri_crit_eta = {}", num(integrator.trace_peri_crit_eta));
        }
        else
        {
            // REBOUND 5.2.3's field descriptor of S_peri has the offset of S:
            // `sim.integrator.S_peri = ...` would replace S.
            line("# S_peri is the second field of the TRACE state (REBOUND's S_peri field descriptor points to S).");
            line("ctypes.c_void_p.from_address(sim.integrator.state + ctypes.sizeof(ctypes.c_void_p)).value = \\");
            line("    ctypes.cast(rebound.clibrebound.{}, ctypes.c_void_p).value",
                trace_peri_switching_functions[static_cast<std::size_t>(integrator.trace_peri_switching)]);
        }
        if (integrator.trace_peri_mode != TracePeriMode::FullBS)
            line("sim.integrator.peri_mode = {}",
                quoted(trace_peri_mode_code_names[static_cast<std::size_t>(integrator.trace_peri_mode)]));
        break;
    case IntegratorType::BS:
        line("sim.integrator.eps_rel = {}", num(integrator.bs_eps_rel));
        line("sim.integrator.eps_abs = {}", num(integrator.bs_eps_abs));
        if (integrator.bs_min_dt > 0.0)
            line("sim.integrator.min_dt = {}", num(integrator.bs_min_dt));
        if (integrator.bs_max_dt > 0.0)
            line("sim.integrator.max_dt = {}", num(integrator.bs_max_dt));
        break;
    case IntegratorType::Leapfrog:
        if (integrator.leapfrog_order != 2)
            line("sim.integrator.order = {}", integrator.leapfrog_order);
        break;
    case IntegratorType::SABA:
        line("sim.integrator.type = {}", quoted(saba_type_info(integrator.saba_type).rebound_name));
        line("sim.integrator.safe_mode = {}", integrator.saba_safe_mode ? 1 : 0);
        if (integrator.saba_keep_unsynchronized)
            line("sim.integrator.keep_unsynchronized = 1");
        break;
    case IntegratorType::EOS:
        line("sim.integrator.phi0 = {}", quoted(eos_scheme_code_names[static_cast<std::size_t>(integrator.eos_phi0)]));
        line("sim.integrator.phi1 = {}", quoted(eos_scheme_code_names[static_cast<std::size_t>(integrator.eos_phi1)]));
        line("sim.integrator.n = {}", integrator.eos_n);
        line("sim.integrator.safe_mode = {}", integrator.eos_safe_mode ? 1 : 0);
        break;
    case IntegratorType::JANUS:
        line("sim.integrator.order = {}", integrator.janus_order);
        line("sim.integrator.scale_pos = {}", num(integrator.janus_scale_pos));
        line("sim.integrator.scale_vel = {}", num(integrator.janus_scale_vel));
        break;
    case IntegratorType::SEI:
        break;
    }

    if (setup.softening > 0.0)
        line("sim.softening = {}", num(setup.softening));
    if (uses_compensated_gravity(setup))
        line("sim.gravity = \"compensated\"");
    if (setup.gravity == GravityMode::Tree)
    {
        line("sim.gravity = \"tree\"");
        line("sim.opening_angle2 = {}  # square of the opening angle", num(setup.opening_angle * setup.opening_angle));
    }
    if (setup.is_shearing_sheet())
    {
        line("sim.OMEGA = {}  # orbital frequency of the shearing sheet", num(setup.shearing_sheet.omega));
        if (setup.shearing_sheet.omega_z > 0.0)
            line("sim.OMEGAZ = {}  # vertical epicyclic frequency", num(setup.shearing_sheet.omega_z));
    }
    if (setup.collision != CollisionDetection::None)
    {
        line("sim.collision = {}", quoted(collision_name(setup.collision)));
        line("sim.collision_resolve = {}", quoted(resolve_name(setup.collision_resolution)));
        if (setup.collision_resolution == CollisionResolution::Merge)
            line("sim.track_energy_offset = 1");
        if (uses_minimum_collision_velocity(setup))
            line("sim.minimum_collision_velocity = {}  # multiplied by the particle radius",
                num(setup.hard_sphere.minimum_velocity));
        if (uses_restitution_function(setup))
        {
            line("");
            if (setup.hard_sphere.restitution == RestitutionModel::Constant)
            {
                line("def coefficient_of_restitution(sim_pointer, v):");
                line("    return {}", num(setup.hard_sphere.epsilon));
            }
            else
            {
                line("def coefficient_of_restitution(sim_pointer, v):");
                line("    # Bridges et al. (1984): eps = (v / v_c)^-0.234, clamped to [0, 1]");
                line("    if v == 0.0:");
                line("        return 1.0");
                line("    return min(max((abs(v) / {}) ** -0.234, 0.0), 1.0)", num(setup.hard_sphere.bridges_v_c));
            }
            line("sim.coefficient_of_restitution = coefficient_of_restitution");
        }
    }

    auto const python_box = [&](std::string_view comment) {
        auto const& b = setup.boundary;
        if (b.type == BoundaryCondition::None)
            return;
        line("");
        line("{}", comment);
        line("sim.boundary = {}", quoted(boundary_name(b.type)));
        line("sim.root_size = {}", num(b.root_size));
        line("sim.N_root_x, sim.N_root_y, sim.N_root_z = {}, {}, {}", b.root_boxes[0], b.root_boxes[1], b.root_boxes[2]);
        if (has_ghost_boxes(b.type))
            line("sim.N_ghost_x, sim.N_ghost_y, sim.N_ghost_z = {}, {}, {}", b.ghost_boxes[0], b.ghost_boxes[1],
                b.ghost_boxes[2]);
        else
            line("sim.track_energy_offset = 1");
    };
    // The Python package refuses to add particles when a tree is used before
    // the box exists. Otherwise the box comes last, so that bodies can start
    // outside of it before the move to the center of mass frame.
    bool const box_first = setup.gravity == GravityMode::Tree || setup.collision == CollisionDetection::Tree
        || setup.collision == CollisionDetection::LineTree;
    if (box_first)
        python_box("# Before adding the particles: the tree needs the simulation box.");

    line("");
    for (auto const [i, body] : std::views::enumerate(setup.bodies))
    {
        auto const name = quoted(body_label(body, static_cast<std::size_t>(i)));
        std::string const radius = body.radius > 0.0 ? std::format(", r={}", num(body.radius)) : "";
        if (body.mode == BodyInitMode::Cartesian)
        {
            line("sim.add(m={}{}, x={}, y={}, z={}, vx={}, vy={}, vz={}, name={})", num(body.mass), radius,
                num(body.position[0]), num(body.position[1]), num(body.position[2]), num(body.velocity[0]),
                num(body.velocity[1]), num(body.velocity[2]), name);
        }
        else
        {
            std::string const primary
                = body.primary == primary_jacobi ? "" : std::format("primary=sim.particles[{}], ", body.primary);
            std::string_view const anomaly = body.anomaly_type == AnomalyType::Mean ? "M" : "f";
            line("sim.add({}m={}{}, a={}, e={}, inc={}, Omega={}, omega={}, {}={}, name={})", primary, num(body.mass),
                radius, num(body.a), num(body.e), num(body.inc), num(body.big_omega), num(body.omega), anomaly,
                num(body.anomaly), name);
        }
    }

    if (setup.ring.enabled)
    {
        auto const& ring = setup.ring;
        auto const c = ring_constants(setup);
        line("");
        line("# Ring patch: same algorithm and random draws as REBOUND's shearing sheet example.");
        line("for _f in (\"reb_random_uniform\", \"reb_random_normal\", \"reb_random_powerlaw\"):");
        line("    getattr(rebound.clibrebound, _f).restype = ctypes.c_double");
        line("def draw(function, *args):");
        line("    return getattr(rebound.clibrebound, function)(ctypes.byref(sim), *map(ctypes.c_double, args))");
        line("sim.rand_seed = {}", ring.seed);
        line("ring_mass, i = 0.0, 0");
        line("while ring_mass < {}:  # surface density times the area of the box", num(c.total_mass));
        line("    x = draw(\"reb_random_uniform\", {}, {})", num(-c.half_x), num(c.half_x));
        line("    y = draw(\"reb_random_uniform\", {}, {})", num(-c.half_y), num(c.half_y));
        line("    z = draw(\"reb_random_normal\", {})  # variance: thickness squared", num(c.variance));
        line("    r = draw(\"reb_random_powerlaw\", {}, {}, {})", num(ring.radius_min), num(ring.radius_max),
            num(ring.radius_slope));
        line("    m = {} * 4.0 / 3.0 * math.pi * r * r * r", num(ring.particle_density));
        line("    sim.add(m=m, r=r, x=x, y=y, z=z, vy=-1.5 * x * {}, name=f\"ring{{i}}\")",
            num(setup.shearing_sheet.omega));
        line("    ring_mass += m");
        line("    i += 1");
    }

    line("");
    if (auto const active = setup.active_particle_count())
        line("sim.N_active = {}  # the remaining particles are test particles", *active);
    if (setup.move_to_com)
        line("sim.move_to_com()");
    if (!box_first)
        python_box("# Set after adding the particles: REBOUND refuses particles outside of the box.");
    if (setup.chaos.megno)
    {
        line("");
        line("# Variational equations for the chaos indicators (after all particles are added).");
        line("sim.init_megno(seed={})", setup.chaos.seed);
    }

    if (options.include_output)
    {
        line("");
        if (setup.is_shearing_sheet())
        {
            // The energy is not conserved in a shearing sheet.
            line("sim.integrate({})", num(options.integrate_until));
            line("print(f\"t = {{sim.t}}, N = {{sim.N}}\")");
        }
        else
        {
            line("E0 = sim.energy()");
            line("sim.integrate({})", num(options.integrate_until));
            line("dE = abs((sim.energy() - E0) / E0) if E0 != 0 else abs(sim.energy() - E0)");
            line("print(f\"t = {{sim.t}}, N = {{sim.N}}, relative energy error = {{dE:.3e}}\")");
        }
        if (setup.chaos.megno)
            line("print(f\"MEGNO = {{sim.megno()}}, Lyapunov exponent = {{sim.lyapunov()}}\")");
        line("for p in sim.particles:");
        line("    print(p.name, p.x, p.y, p.z)");
    }
    return out;
}

// ---------------------------------------------------------------------------
// C
// ---------------------------------------------------------------------------

std::string export_c(SimulationSetup const& setup, CodeExportOptions const& options)
{
    std::string out;
    auto line = [&out]<typename... Args>(std::format_string<Args...> fmt, Args&&... args) {
        std::format_to(std::back_inserter(out), fmt, std::forward<Args>(args)...);
        out += '\n';
    };
    auto const& integrator = setup.integrator;
    auto const& desc = integrator_description(integrator.type);

    std::string title = setup.title;
    for (auto pos = title.find("*/"); pos != std::string::npos; pos = title.find("*/", pos))
        title.replace(pos, 2, "* /");
    line("/**");
    line(" * {}", title);
    // Careful: no "*" followed by "/" in this comment, it would end it.
    line(" * Generated by rebound-gui. Build it like the REBOUND examples: compile with -I<rebound>/src");
    line(" * and link against librebound (see the Makefile of any REBOUND example).");
    line(" */");
    line("#include <math.h>");
    line("#include <stdio.h>");
    line("#include <stdlib.h>");
    line("#include \"rebound.h\"");
    line("");
    if (uses_restitution_function(setup))
    {
        line("static double coefficient_of_restitution(const struct reb_simulation* const r, double v) {{");
        line("    (void)r;");
        if (setup.hard_sphere.restitution == RestitutionModel::Constant)
        {
            line("    (void)v;");
            line("    return {};", num(setup.hard_sphere.epsilon));
        }
        else
        {
            line("    // Bridges et al. (1984): eps = (v / v_c)^-0.234, clamped to [0, 1]");
            line("    double eps = pow(fabs(v) / {}, -0.234);", num(setup.hard_sphere.bridges_v_c));
            line("    return eps > 1. ? 1. : (eps < 0. ? 0. : eps);");
        }
        line("}}");
        line("");
    }
    line("int main(int argc, char* argv[]) {{");
    line("    struct reb_simulation* r = reb_simulation_create();");
    if (auto const units = unit_comment(setup); !units.empty())
        line("    r->G = {}; // {}", num(setup.g), units);
    else
        line("    r->G = {};", num(setup.g));

    switch (integrator.type)
    {
    case IntegratorType::IAS15:
        line("    struct reb_integrator_ias15_state* ias15 = reb_simulation_set_integrator(r, \"ias15\");");
        line("    ias15->epsilon = {};", num(integrator.ias15_epsilon));
        if (integrator.ias15_min_dt > 0.0)
            line("    ias15->min_dt = {};", num(integrator.ias15_min_dt));
        if (integrator.ias15_adaptive_mode != Ias15AdaptiveMode::PRS23)
        {
            static constexpr std::array mode_enums { "REB_IAS15_ADAPTIVEMODE_INDIVIDUAL",
                "REB_IAS15_ADAPTIVEMODE_GLOBAL", "REB_IAS15_ADAPTIVEMODE_PRS23", "REB_IAS15_ADAPTIVEMODE_AARSETH85" };
            line("    ias15->adaptive_mode = {};", mode_enums[static_cast<std::size_t>(integrator.ias15_adaptive_mode)]);
        }
        break;
    case IntegratorType::WHFast:
    {
        static constexpr std::array coordinate_enums { "REB_INTEGRATOR_WHFAST_COORDINATES_JACOBI",
            "REB_INTEGRATOR_WHFAST_COORDINATES_DEMOCRATICHELIOCENTRIC", "REB_INTEGRATOR_WHFAST_COORDINATES_WHDS",
            "REB_INTEGRATOR_WHFAST_COORDINATES_BARYCENTRIC" };
        line("    struct reb_integrator_whfast_state* whfast = reb_simulation_set_integrator(r, \"whfast\");");
        line("    whfast->corrector = {};", integrator.whfast_corrector);
        line("    whfast->coordinates = {};", coordinate_enums[static_cast<std::size_t>(integrator.whfast_coordinates)]);
        line("    whfast->safe_mode = {};", integrator.whfast_safe_mode ? 1 : 0);
        if (integrator.whfast_kernel != WHFastKernel::Default)
        {
            static constexpr std::array kernel_enums { "REB_INTEGRATOR_WHFAST_KERNEL_DEFAULT",
                "REB_INTEGRATOR_WHFAST_KERNEL_MODIFIEDKICK", "REB_INTEGRATOR_WHFAST_KERNEL_COMPOSITION",
                "REB_INTEGRATOR_WHFAST_KERNEL_LAZY" };
            line("    whfast->kernel = {};", kernel_enums[static_cast<std::size_t>(integrator.whfast_kernel)]);
        }
        if (integrator.whfast_corrector2)
            line("    whfast->corrector2 = 1;");
        if (integrator.whfast_keep_unsynchronized)
            line("    whfast->keep_unsynchronized = 1;");
        break;
    }
    case IntegratorType::Mercurius:
        line("    struct reb_integrator_mercurius_state* mercurius = reb_simulation_set_integrator(r, \"mercurius\");");
        line("    mercurius->r_crit_hill = {};", num(integrator.hybrid_r_crit_hill));
        if (!integrator.mercurius_safe_mode)
            line("    mercurius->safe_mode = 0;");
        if (integrator.mercurius_switching != MercuriusSwitching::Mercury)
            line("    mercurius->L = {};",
                mercurius_switching_functions[static_cast<std::size_t>(integrator.mercurius_switching)]);
        break;
    case IntegratorType::TRACE:
    {
        static constexpr std::array peri_mode_enums { "REB_INTEGRATOR_TRACE_PERIMODE_PARTIAL_BS",
            "REB_INTEGRATOR_TRACE_PERIMODE_FULL_BS", "REB_INTEGRATOR_TRACE_PERIMODE_FULL_IAS15" };
        line("    struct reb_integrator_trace_state* trace = reb_simulation_set_integrator(r, \"trace\");");
        line("    trace->r_crit_hill = {};", num(integrator.hybrid_r_crit_hill));
        if (integrator.trace_peri_switching == TracePeriSwitching::Default)
            line("    trace->peri_crit_eta = {};", num(integrator.trace_peri_crit_eta));
        else
            line("    trace->S_peri = {};",
                trace_peri_switching_functions[static_cast<std::size_t>(integrator.trace_peri_switching)]);
        if (integrator.trace_peri_mode != TracePeriMode::FullBS)
            line("    trace->peri_mode = {};", peri_mode_enums[static_cast<std::size_t>(integrator.trace_peri_mode)]);
        break;
    }
    case IntegratorType::BS:
        line("    struct reb_integrator_bs_state* bs = reb_simulation_set_integrator(r, \"bs\");");
        line("    bs->eps_rel = {};", num(integrator.bs_eps_rel));
        line("    bs->eps_abs = {};", num(integrator.bs_eps_abs));
        if (integrator.bs_min_dt > 0.0)
            line("    bs->min_dt = {};", num(integrator.bs_min_dt));
        if (integrator.bs_max_dt > 0.0)
            line("    bs->max_dt = {};", num(integrator.bs_max_dt));
        break;
    case IntegratorType::Leapfrog:
        if (integrator.leapfrog_order != 2)
        {
            line("    struct reb_integrator_leapfrog_state* leapfrog = reb_simulation_set_integrator(r, \"leapfrog\");");
            line("    leapfrog->order = {};", integrator.leapfrog_order);
        }
        else
        {
            line("    reb_simulation_set_integrator(r, {});", quoted(desc.rebound_name));
        }
        break;
    case IntegratorType::SABA:
        line("    struct reb_integrator_saba_state* saba = reb_simulation_set_integrator(r, \"saba\");");
        line("    saba->type = REB_INTEGRATOR_SABA_TYPE_{};", saba_type_info(integrator.saba_type).rebound_name);
        line("    saba->safe_mode = {};", integrator.saba_safe_mode ? 1 : 0);
        if (integrator.saba_keep_unsynchronized)
            line("    saba->keep_unsynchronized = 1;");
        break;
    case IntegratorType::EOS:
        line("    struct reb_integrator_eos_state* eos = reb_simulation_set_integrator(r, \"eos\");");
        line("    eos->phi0 = REB_INTEGRATOR_EOS_TYPE_{};",
            eos_scheme_code_names[static_cast<std::size_t>(integrator.eos_phi0)]);
        line("    eos->phi1 = REB_INTEGRATOR_EOS_TYPE_{};",
            eos_scheme_code_names[static_cast<std::size_t>(integrator.eos_phi1)]);
        line("    eos->n = {};", integrator.eos_n);
        line("    eos->safe_mode = {};", integrator.eos_safe_mode ? 1 : 0);
        break;
    case IntegratorType::JANUS:
        line("    struct reb_integrator_janus_state* janus = reb_simulation_set_integrator(r, \"janus\");");
        line("    janus->order = {};", integrator.janus_order);
        line("    janus->scale_pos = {};", num(integrator.janus_scale_pos));
        line("    janus->scale_vel = {};", num(integrator.janus_scale_vel));
        break;
    case IntegratorType::SEI:
        line("    reb_simulation_set_integrator(r, \"sei\");");
        break;
    }
    line("    r->dt = {};", num(integrator.dt));

    if (setup.softening > 0.0)
        line("    r->softening = {};", num(setup.softening));
    if (uses_compensated_gravity(setup))
        line("    r->gravity = REB_GRAVITY_COMPENSATED;");
    if (setup.gravity == GravityMode::Tree)
    {
        line("    r->gravity = REB_GRAVITY_TREE;");
        line("    r->opening_angle2 = {}; // square of the opening angle", num(setup.opening_angle * setup.opening_angle));
    }
    if (setup.is_shearing_sheet())
    {
        line("    r->OMEGA = {}; // orbital frequency of the shearing sheet", num(setup.shearing_sheet.omega));
        if (setup.shearing_sheet.omega_z > 0.0)
            line("    r->OMEGAZ = {}; // vertical epicyclic frequency", num(setup.shearing_sheet.omega_z));
    }
    if (setup.collision != CollisionDetection::None)
    {
        line("    r->collision = REB_COLLISION_{};", upper(collision_name(setup.collision)));
        line("    r->collision_resolve = reb_collision_resolve_{};", resolve_name(setup.collision_resolution));
        if (setup.collision_resolution == CollisionResolution::Merge)
            line("    r->track_energy_offset = 1;");
        if (uses_minimum_collision_velocity(setup))
            line("    r->minimum_collision_velocity = {}; // multiplied by the particle radius",
                num(setup.hard_sphere.minimum_velocity));
        if (uses_restitution_function(setup))
            line("    r->coefficient_of_restitution = coefficient_of_restitution;");
    }

    for (auto const [i, body] : std::views::enumerate(setup.bodies))
    {
        line("");
        line("    {{ // {}", body_label(body, static_cast<std::size_t>(i)));
        if (body.mode == BodyInitMode::Cartesian)
        {
            line("        struct reb_particle p = {{0}};");
            line("        p.m = {};", num(body.mass));
            line("        p.x = {}; p.y = {}; p.z = {};", num(body.position[0]), num(body.position[1]),
                num(body.position[2]));
            line("        p.vx = {}; p.vy = {}; p.vz = {};", num(body.velocity[0]), num(body.velocity[1]),
                num(body.velocity[2]));
        }
        else
        {
            if (body.primary == primary_jacobi)
                line("        struct reb_particle primary = reb_simulation_com(r); // Jacobi coordinates");
            else
                line("        struct reb_particle primary = r->particles[{}];", body.primary);
            if (body.anomaly_type == AnomalyType::Mean)
                line("        double f = reb_M_to_f({}, {}); // from the mean anomaly", num(body.e), num(body.anomaly));
            else
                line("        double f = {};", num(body.anomaly));
            line("        struct reb_particle p = reb_particle_from_orbit(r->G, primary, {}, {}, {}, {}, {}, {}, f);",
                num(body.mass), num(body.a), num(body.e), num(body.inc), num(body.big_omega), num(body.omega));
        }
        if (body.radius > 0.0)
            line("        p.r = {};", num(body.radius));
        line("        reb_simulation_add(r, p);");
        line("        reb_particle_set_name(&r->particles[r->N - 1], {});",
            quoted(body_label(body, static_cast<std::size_t>(i))));
        line("    }}");
    }

    if (setup.ring.enabled)
    {
        auto const& ring = setup.ring;
        auto const c = ring_constants(setup);
        line("");
        line("    {{ // Ring patch: same algorithm and random draws as REBOUND's shearing sheet example.");
        line("        r->rand_seed = {};", ring.seed);
        line("        double ring_mass = 0.;");
        line("        for (int i = 0; ring_mass < {}; i++) {{ // surface density times the area of the box",
            num(c.total_mass));
        line("            struct reb_particle p = {{0}};");
        line("            p.x = reb_random_uniform(r, {}, {});", num(-c.half_x), num(c.half_x));
        line("            p.y = reb_random_uniform(r, {}, {});", num(-c.half_y), num(c.half_y));
        line("            p.z = reb_random_normal(r, {}); // variance: thickness squared", num(c.variance));
        line("            p.vy = -1.5 * p.x * {};", num(setup.shearing_sheet.omega));
        line("            p.r = reb_random_powerlaw(r, {}, {}, {});", num(ring.radius_min), num(ring.radius_max),
            num(ring.radius_slope));
        line("            p.m = {} * 4. / 3. * M_PI * p.r * p.r * p.r;", num(ring.particle_density));
        line("            reb_simulation_add(r, p);");
        line("            char name[32];");
        line(R"(            snprintf(name, sizeof(name), "ring%d", i);)");
        line("            reb_particle_set_name(&r->particles[r->N - 1], name);");
        line("            ring_mass += p.m;");
        line("        }}");
        line("    }}");
    }

    line("");
    if (auto const active = setup.active_particle_count())
        line("    r->N_active = {}; // the remaining particles are test particles", *active);
    if (setup.move_to_com)
        line("    reb_simulation_move_to_com(r);");
    if (auto const& b = setup.boundary; b.type != BoundaryCondition::None)
    {
        line("");
        line("    // Set after adding the particles: REBOUND refuses particles outside of the box.");
        line("    r->boundary = REB_BOUNDARY_{};", upper(boundary_name(b.type)));
        line("    r->root_size = {};", num(b.root_size));
        line("    r->N_root_x = {}; r->N_root_y = {}; r->N_root_z = {};", b.root_boxes[0], b.root_boxes[1],
            b.root_boxes[2]);
        if (has_ghost_boxes(b.type))
            line("    r->N_ghost_x = {}; r->N_ghost_y = {}; r->N_ghost_z = {};", b.ghost_boxes[0], b.ghost_boxes[1],
                b.ghost_boxes[2]);
        else
            line("    r->track_energy_offset = 1;");
    }
    if (setup.chaos.megno)
    {
        line("");
        line("    // Variational equations for the chaos indicators (after all particles are added).");
        line("    reb_simulation_init_megno_seed(r, {});", setup.chaos.seed);
    }

    if (options.include_output)
    {
        line("");
        if (setup.is_shearing_sheet())
        {
            // The energy is not conserved in a shearing sheet.
            line("    reb_simulation_integrate(r, {});", num(options.integrate_until));
            line(R"(    printf("t = %.16g, N = %zu\n", r->t, r->N);)");
        }
        else
        {
            line("    double E0 = reb_simulation_energy(r);");
            line("    reb_simulation_integrate(r, {});", num(options.integrate_until));
            line("    double dE = E0 != 0. ? fabs((reb_simulation_energy(r) - E0) / E0) : fabs(reb_simulation_energy(r) - E0);");
            line(R"(    printf("t = %g, N = %zu, relative energy error = %.3e\n", r->t, r->N, dE);)");
        }
        if (setup.chaos.megno)
            line(R"(    printf("MEGNO = %.16g, Lyapunov exponent = %.16g\n", reb_simulation_megno(r), reb_simulation_lyapunov(r));)");
        line("    for (size_t i = 0; i < r->N; i++) {{");
        line("        struct reb_particle p = r->particles[i];");
        line(R"(        printf("%s %.16g %.16g %.16g\n", p.name ? p.name : "", p.x, p.y, p.z);)");
        line("    }}");
    }
    line("    reb_simulation_free(r);");
    line("    return EXIT_SUCCESS;");
    line("}}");
    return out;
}

} // namespace rgui

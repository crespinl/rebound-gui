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

#include "gui/SetupPanel.hpp"

#include "core/Presets.hpp"
#include "gui/Widgets.hpp"

#include <imgui.h>
#include <imgui_stdlib.h>

#include <algorithm>
#include <format>
#include <numbers>
#include <string>
#include <utility>

namespace rgui
{

namespace
{

using widgets::input_double;
using widgets::input_double3;

bool input_angle(char const* label, double& radians)
{
    return widgets::input_double_units(label, radians, widgets::angle_units);
}

void help_marker(std::string_view text)
{
    ImGui::SameLine();
    ImGui::TextDisabled("(?)");
    if (ImGui::BeginItemTooltip())
    {
        ImGui::PushTextWrapPos(ImGui::GetFontSize() * 30.0f);
        ImGui::TextUnformatted(text.data(), text.data() + text.size());
        ImGui::PopTextWrapPos();
        ImGui::EndTooltip();
    }
}

template<typename Enum, std::size_t N>
bool enum_combo(char const* label, Enum& value, std::array<char const*, N> const& names)
{
    int index = static_cast<int>(value);
    if (ImGui::Combo(label, &index, names.data(), static_cast<int>(N)))
    {
        value = static_cast<Enum>(index);
        return true;
    }
    return false;
}

std::optional<std::size_t> draw_presets(SetupPanelState& state)
{
    auto const list = presets();
    state.preset_index = std::clamp(state.preset_index, 0, static_cast<int>(list.size()) - 1);
    ImGui::SetNextItemWidth(-ImGui::CalcTextSize("Load").x - ImGui::GetStyle().FramePadding.x * 4.0f);
    if (ImGui::BeginCombo("##preset", list[state.preset_index].name.data()))
    {
        for (int i = 0; std::cmp_less(i, list.size()); ++i)
        {
            if (ImGui::Selectable(list[i].name.data(), i == state.preset_index))
                state.preset_index = i;
            ImGui::SetItemTooltip("%s", list[i].description.data());
        }
        ImGui::EndCombo();
    }
    ImGui::SameLine();
    std::optional<std::size_t> requested;
    if (ImGui::Button("Load"))
        requested = static_cast<std::size_t>(state.preset_index);
    ImGui::TextDisabled("%s", list[state.preset_index].description.data());
    return requested;
}

bool draw_units(SimulationSetup& setup)
{
    bool changed = false;
    auto const& current = unit_info(setup.units);
    if (ImGui::BeginCombo("Units", current.name.data()))
    {
        for (auto const& info : unit_systems)
        {
            if (ImGui::Selectable(info.name.data(), info.system == setup.units))
            {
                setup.units = info.system;
                if (info.system != UnitSystem::Custom)
                    setup.g = info.g;
                changed = true;
            }
        }
        ImGui::EndCombo();
    }
    help_marker("REBOUND is unit-less: only G matters. Changing units does not convert the values of existing "
               "bodies.");
    ImGui::BeginDisabled(setup.units != UnitSystem::Custom);
    changed |= input_double("G", setup.g, {}, "%.12g");
    ImGui::EndDisabled();
    return changed;
}

bool draw_integrator(SimulationSetup& setup)
{
    bool changed = false;
    auto& s = setup.integrator;
    auto const& current = integrator_description(s.type);
    auto const time = unit_info(setup.units).time;

    if (ImGui::BeginCombo("Integrator##type", current.label.data()))
    {
        for (auto const& desc : integrator_descriptions)
        {
            if (ImGui::Selectable(desc.label.data(), desc.type == s.type))
            {
                s.type = desc.type;
                changed = true;
            }
            ImGui::SetItemTooltip("%s", desc.summary.data());
        }
        ImGui::EndCombo();
    }
    help_marker(current.summary);

    changed |= input_double(current.fixed_timestep ? "Timestep" : "Initial timestep", s.dt, time);

    switch (s.type)
    {
    case IntegratorType::IAS15:
        changed |= input_double("Epsilon", s.ias15_epsilon, {}, "%.3g");
        help_marker("Precision parameter. The default 1e-9 gives machine precision for most problems.");
        changed |= enum_combo("Timestep criterion", s.ias15_adaptive_mode, ias15_adaptive_mode_names);
        help_marker("PRS23 (REBOUND's default) uses a per-particle timescale: it can shrink the timestep "
                   "without bound when a particle's acceleration passes through zero (e.g. symmetric "
                   "configurations). Global uses max(error)/max(acceleration) over all particles.");
        changed |= input_double("Minimum timestep", s.ias15_min_dt, time);
        help_marker("0 = no minimum. A minimum can prevent the integration from stalling during very close "
                   "encounters, at the cost of accuracy.");
        break;
    case IntegratorType::WHFast:
    {
        int corrector = static_cast<int>(std::ranges::find(whfast_corrector_orders, s.whfast_corrector)
            - whfast_corrector_orders.begin());
        static constexpr std::array corrector_names { "None", "3rd order", "5th order", "7th order", "11th order",
            "17th order" };
        if (ImGui::Combo("Symplectic corrector", &corrector, corrector_names.data(),
                static_cast<int>(corrector_names.size())))
        {
            s.whfast_corrector = whfast_corrector_orders[static_cast<std::size_t>(corrector)];
            changed = true;
        }
        help_marker("Correctors improve accuracy, but they are applied at every synchronization: with safe mode on, "
                   "or with frequent outputs and trails, each step becomes much slower (about 30x for 11th order). "
                   "Use them with safe mode off and infrequent outputs.");
        changed |= ImGui::Checkbox("Second corrector", &s.whfast_corrector2);
        help_marker("Second symplectic corrector (C2 of Wisdom et al. 1996), applied at synchronizations like "
                   "the first one.");
        changed |= enum_combo("Coordinates", s.whfast_coordinates, whfast_coordinate_names);
        changed |= enum_combo("Kernel", s.whfast_kernel, whfast_kernel_names);
        help_marker("Kernel method (Rein, Tamayo & Brown 2019). The modified kick and composition kernels reduce "
                   "the error from the interaction between planets, at the cost of more force evaluations. "
                   "Non-default kernels need Jacobi coordinates.");
        changed |= ImGui::Checkbox("Safe mode", &s.whfast_safe_mode);
        help_marker("Synchronizes after every step. Disable for speed only if you do not modify particles "
                   "between steps.");
        ImGui::BeginDisabled(s.whfast_safe_mode);
        changed |= ImGui::Checkbox("Keep unsynchronized", &s.whfast_keep_unsynchronized);
        ImGui::EndDisabled();
        help_marker("Synchronize a copy of the particles for outputs (display, trails, CSV) and continue from the "
                   "unsynchronized state: outputs no longer change the integration, which stays bit-wise "
                   "reproducible. Needs safe mode off.");
        if (s.whfast_safe_mode && s.whfast_keep_unsynchronized)
        {
            s.whfast_keep_unsynchronized = false; // incompatible, see REBOUND's documentation
            changed = true;
        }
        break;
    }
    case IntegratorType::Mercurius:
        changed |= input_double("Critical radius (Hill radii)", s.hybrid_r_crit_hill, {}, "%.4g");
        help_marker("Close encounters within this many Hill radii are integrated with a high order scheme.");
        changed |= enum_combo("Switching function", s.mercurius_switching, mercurius_switching_names);
        help_marker("Changeover function L between the WHFast and IAS15 parts of the Hamiltonian, as a function of "
                   "the distance relative to the critical radius. Smoother functions (C4, C5, infinitely "
                   "differentiable) can improve energy conservation during encounters.");
        changed |= ImGui::Checkbox("Safe mode", &s.mercurius_safe_mode);
        help_marker("Synchronizes after every step. Disable for speed only if you do not modify particles "
                   "between steps.");
        break;
    case IntegratorType::TRACE:
        changed |= input_double("Critical radius (Hill radii)", s.hybrid_r_crit_hill, {}, "%.4g");
        help_marker("Close encounters between non-central bodies within this many (modified) Hill radii are "
                   "integrated with Bulirsch-Stoer.");
        changed |= enum_combo("Pericenter switching", s.trace_peri_switching, trace_peri_switching_names);
        help_marker("Test that flags close pericenter passages around the central body. None: never flag them "
                   "(only encounters between non-central bodies switch the integrator).");
        ImGui::BeginDisabled(s.trace_peri_switching == TracePeriSwitching::None);
        changed |= input_double("Pericenter eta", s.trace_peri_crit_eta, {}, "%.4g");
        help_marker("A pericenter passage is flagged when the timestep is larger than eta times a timescale "
                   "derived from the heliocentric orbit (Pham, Rein & Spiegel 2024). Smaller values flag fewer "
                   "passages. Default 1.");
        changed |= enum_combo("Pericenter integration", s.trace_peri_mode, trace_peri_mode_names);
        help_marker("How flagged pericenter passages are integrated. Partial BS: only the Kepler part with "
                   "Bulirsch-Stoer. Full BS / Full IAS15: the whole step with Bulirsch-Stoer or IAS15.");
        ImGui::EndDisabled();
        break;
    case IntegratorType::BS:
        changed |= input_double("Relative tolerance", s.bs_eps_rel, {}, "%.3g");
        changed |= input_double("Absolute tolerance", s.bs_eps_abs, {}, "%.3g");
        changed |= input_double("Minimum timestep", s.bs_min_dt, time);
        help_marker("0 = no minimum. REBOUND logs a warning each time it limits the timestep.");
        changed |= input_double("Maximum timestep", s.bs_max_dt, time);
        help_marker("0 = no maximum. A maximum keeps outputs and trails smooth when the timestep would grow large. "
                   "REBOUND logs a warning each time it limits the timestep.");
        break;
    case IntegratorType::Leapfrog:
    {
        int order = static_cast<int>(
            std::ranges::find(leapfrog_orders, s.leapfrog_order) - leapfrog_orders.begin());
        static constexpr std::array order_names { "2nd order", "4th order (Yoshida)", "6th order",
            "8th order (Blanes & Casas)" };
        if (ImGui::Combo("Order", &order, order_names.data(), static_cast<int>(order_names.size())))
        {
            s.leapfrog_order = leapfrog_orders[static_cast<std::size_t>(order)];
            changed = true;
        }
        help_marker("Higher orders need more force evaluations per step (1, 3, 9 and 17). Some of their substeps "
                   "move particles backward, so collisions may be missed.");
        break;
    }
    case IntegratorType::SABA:
    {
        auto const& current_type = saba_type_info(s.saba_type);
        if (ImGui::BeginCombo("Method", current_type.label.data()))
        {
            for (auto const& info : saba_types)
                if (ImGui::Selectable(info.label.data(), info.type == s.saba_type))
                {
                    s.saba_type = info.type;
                    changed = true;
                }
            ImGui::EndCombo();
        }
        help_marker("SABAn: n stages, error O(eps dt^2n + eps^2 dt^2) for a perturbation eps. Correctors (CM: "
                   "modified kick, CL: lazy) remove the eps^2 dt^2 term; they are applied at synchronizations. "
                   "SABA(10,6,4) and the SABAH methods have higher generalized orders (Rein, Tamayo & Brown 2019).");
        changed |= ImGui::Checkbox("Safe mode", &s.saba_safe_mode);
        help_marker("Synchronizes after every step. Disable for speed only if you do not modify particles "
                   "between steps.");
        ImGui::BeginDisabled(s.saba_safe_mode);
        changed |= ImGui::Checkbox("Keep unsynchronized", &s.saba_keep_unsynchronized);
        ImGui::EndDisabled();
        help_marker("Synchronize a copy of the particles for outputs and continue from the unsynchronized state: "
                   "outputs no longer change the integration, which stays bit-wise reproducible. Needs safe mode "
                   "off.");
        if (s.saba_safe_mode && s.saba_keep_unsynchronized)
        {
            s.saba_keep_unsynchronized = false;
            changed = true;
        }
        break;
    }
    case IntegratorType::EOS:
    {
        changed |= enum_combo("Outer scheme (phi0)", s.eos_phi0, eos_scheme_names);
        help_marker("Splitting between the interactions between planets and the rest. The (processed) generalized "
                   "order schemes such as PLF7_6_4 or LF8_6_4 are efficient for planetary systems.");
        changed |= enum_combo("Inner scheme (phi1)", s.eos_phi1, eos_scheme_names);
        help_marker("Splitting of the Keplerian part (motion around the central body), applied n times per step "
                   "instead of a Kepler solver.");
        int n = static_cast<int>(s.eos_n);
        if (ImGui::InputInt("Inner steps (n)", &n))
        {
            s.eos_n = static_cast<unsigned>(std::max(n, 1));
            changed = true;
        }
        help_marker("Number of inner steps per timestep. More steps integrate the Keplerian motion more "
                   "accurately. Default 2.");
        changed |= ImGui::Checkbox("Safe mode", &s.eos_safe_mode);
        help_marker("Synchronizes after every step. Disable for speed only if you do not modify particles "
                   "between steps.");
        break;
    }
    case IntegratorType::JANUS:
    {
        int order = static_cast<int>(std::ranges::find(janus_orders, s.janus_order) - janus_orders.begin());
        static constexpr std::array order_names { "2nd order", "4th order", "6th order (default)", "8th order",
            "10th order" };
        if (ImGui::Combo("Order", &order, order_names.data(), static_cast<int>(order_names.size())))
        {
            s.janus_order = janus_orders[static_cast<std::size_t>(order)];
            changed = true;
        }
        auto const length = unit_info(setup.units).length;
        changed |= input_double("Position scale", s.janus_scale_pos, length, "%.3g");
        help_marker("Positions are stored as 64 bit integers in units of this scale: it is the precision of the "
                   "positions, and |x| / scale must stay below ~1e18. A good value is the size of the system "
                   "times 1e-16 (default 1e-16, for systems of size ~1).");
        changed |= input_double("Velocity scale", s.janus_scale_vel, {}, "%.3g");
        help_marker("Same for velocities (in simulation units): the typical velocity times 1e-16.");
        break;
    }
    case IntegratorType::SEI:
        ImGui::TextDisabled("The orbital frequency OMEGA is set in Physics > Shearing sheet.");
        break;
    }
    return changed;
}

bool draw_physics(SimulationSetup& setup)
{
    bool changed = false;
    auto const& units = unit_info(setup.units);
    auto const length = units.length;
    std::string const velocity = units.length.empty() ? std::string {} : std::format("{}/{}", units.length, units.time);
    std::string const frequency = units.time.empty() ? std::string {} : std::format("rad/{}", units.time);

    changed |= enum_combo("Gravity", setup.gravity,
        std::array { "Basic (direct sum)", "Compensated (direct sum)", "Tree (Barnes-Hut)" });
    help_marker("Compensated summation reduces round-off errors; it is only used by IAS15, Leapfrog and BS, the "
               "other integrators use their own gravity routine. Tree gravity approximates distant groups of "
               "bodies (O(N log N)): for many particles in a box, with IAS15, Leapfrog, SEI or JANUS.");
    if (setup.gravity == GravityMode::Tree)
    {
        changed |= input_double("Opening angle", setup.opening_angle, "rad", "%.3g");
        help_marker("A tree cell is used as a whole when its size seen from the particle is below this angle. "
                   "Smaller is more accurate and slower (0.5 is common).");
    }

    changed |= input_double("Softening", setup.softening, length);
    help_marker("Gravitational softening length. Use 0 for point masses (planetary systems).");

    changed |= enum_combo("Collisions", setup.collision,
        std::array { "None", "Direct", "Line (swept)", "Tree", "Line tree (swept)" });
    help_marker("Direct checks overlaps at the end of each step. Line also catches collisions during the step "
               "(recommended for hybrid integrators). The tree variants search with a tree, for many particles "
               "in a box. Bodies need a radius.");
    ImGui::BeginDisabled(setup.collision == CollisionDetection::None);
    changed |= enum_combo("Resolution", setup.collision_resolution,
        std::array { "Merge (conserves mass and momentum)", "Hard sphere (bounce)", "Halt simulation" });
    if (setup.collision_resolution == CollisionResolution::HardSphere)
    {
        auto& hs = setup.hard_sphere;
        ImGui::Indent();
        changed |= enum_combo("Restitution", hs.restitution,
            std::array { "Elastic", "Constant", "Bridges et al. (ice)" });
        help_marker("Ratio of the normal velocities after and before a bounce. Bridges et al. (1984) measured "
                   "eps = (v / v_c)^-0.234 for ice at low temperature, used for planetary rings.");
        if (hs.restitution == RestitutionModel::Constant)
            changed |= input_double("Coefficient", hs.epsilon, {}, "%.4g");
        if (hs.restitution == RestitutionModel::Bridges)
        {
            changed |= input_double("v_c", hs.bridges_v_c, velocity, "%.4g");
            help_marker("Impact velocity at which the bounce becomes inelastic (7.68e-5 m/s in the "
                       "measurements). Converted to the simulation units.");
        }
        changed |= input_double("Minimum velocity", hs.minimum_velocity, frequency, "%.4g");
        help_marker("Minimum separation velocity after a bounce, per unit radius of the smaller particle "
                   "(REBOUND's minimum_collision_velocity): avoids particles sinking into each other with strongly "
                   "inelastic bounces. ~0.001 OMEGA in ring simulations; 0 disables it.");
        ImGui::Unindent();
    }
    ImGui::EndDisabled();

    changed |= enum_combo("Boundary", setup.boundary.type,
        std::array { "None", "Open", "Periodic", "Shear (shearing sheet)" });
    help_marker("None: infinite space. Open: bodies leaving the box are removed. Periodic: bodies leaving the box "
               "re-enter on the opposite side. Shear: periodic in a shearing sheet, the images in x slide along "
               "y with the shear flow (needs SEI). The box is centered on the origin.");
    if (setup.boundary.type != BoundaryCondition::None)
    {
        changed |= input_double("Root box size", setup.boundary.root_size, length);
        help_marker("Side of one (cubic) root box.");
        changed |= ImGui::InputInt3("Root boxes", setup.boundary.root_boxes.data());
        help_marker("Number of root boxes along x, y and z. The box is root size x this number along each axis.");
        auto const size = setup.boundary.box_size();
        ImGui::TextDisabled("Box: %.6g x %.6g x %.6g %s", size[0], size[1], size[2], length.data());
    }
    if (setup.boundary.type == BoundaryCondition::Periodic || setup.boundary.type == BoundaryCondition::Shear)
    {
        changed |= ImGui::InputInt3("Ghost boxes", setup.boundary.ghost_boxes.data());
        help_marker("Copies of the box on each side whose gravity is included (and collisions with the nearest "
                   "ones). 0 ignores the periodic images. The cost grows as (2n+1)^3.");
    }

    if (setup.is_shearing_sheet())
    {
        ImGui::SeparatorText("Shearing sheet");
        changed |= input_double("OMEGA", setup.shearing_sheet.omega, frequency, "%.8g");
        help_marker("Orbital frequency at the center of the patch. The frame rotates at OMEGA: x points away from "
                   "the planet, y along the orbit. The Keplerian shear flow is vy = -1.5 OMEGA x.");
        changed |= input_double("OMEGAZ", setup.shearing_sheet.omega_z, frequency, "%.8g");
        help_marker("Vertical epicyclic frequency. 0 uses OMEGA (Keplerian potential); larger values model the "
                   "self-gravity or the oblateness of the planet.");
    }

    changed |= ImGui::Checkbox("Move to center of mass frame", &setup.move_to_com);
    return changed;
}

bool draw_ring(SimulationSetup& setup)
{
    bool changed = false;
    auto& ring = setup.ring;
    auto const& units = unit_info(setup.units);
    auto const length = units.length;
    std::string const surface = units.mass.empty() ? std::string {} : std::format("{}/{}^2", units.mass, units.length);
    std::string const volume = units.mass.empty() ? std::string {} : std::format("{}/{}^3", units.mass, units.length);

    changed |= ImGui::Checkbox("Fill the box with ring particles", &ring.enabled);
    help_marker("Adds a random patch of a planetary ring when the simulation is built: uniform in x and y over "
               "the box, Gaussian in z, on the shear flow, with a power law size distribution. Same algorithm as "
               "REBOUND's shearing sheet example. Usually with SEI, the shear boundary, tree gravity and "
               "hard sphere collisions.");
    ImGui::BeginDisabled(!ring.enabled);
    changed |= input_double("Surface density", ring.surface_density, surface, "%.6g");
    help_marker("Mass per unit area of the ring: particles are added until the box contains this density.");
    changed |= input_double("Particle density", ring.particle_density, volume, "%.6g");
    help_marker("Bulk density of the particles (water ice: ~400-900 kg/m^3 with porosity).");
    changed |= input_double("Minimum radius", ring.radius_min, length, "%.6g");
    changed |= input_double("Maximum radius", ring.radius_max, length, "%.6g");
    changed |= input_double("Size slope", ring.radius_slope, {}, "%.3g");
    help_marker("dN/dr is proportional to r^slope between the two radii (about -3 in Saturn's rings).");
    changed |= input_double("Thickness", ring.thickness, length, "%.6g");
    help_marker("Standard deviation of the initial heights. Collisions and self-gravity set the final thickness.");
    int seed = static_cast<int>(ring.seed);
    if (ImGui::InputInt("Seed##ring", &seed))
    {
        ring.seed = static_cast<unsigned>(std::max(seed, 0));
        changed = true;
    }
    help_marker("Seed of REBOUND's random generator: the same seed gives the same particles (also in the "
               "exported code).");
    changed |= ImGui::ColorEdit3("Color##ring", ring.color.data());
    if (setup.boundary.type == BoundaryCondition::None)
    {
        ImGui::TextDisabled("Set a boundary: the patch fills the simulation box.");
    }
    else
    {
        auto const size = setup.boundary.box_size();
        double const area = size[0] * size[1];
        ImGui::TextDisabled("About %.0f particles, optical depth %.3g", ring.expected_count(area),
            ring.expected_count(area) * std::numbers::pi * ring.mean_radius_power(2.0) / area);
    }
    ImGui::EndDisabled();
    return changed;
}

bool draw_chaos(SimulationSetup& setup)
{
    bool changed = false;
    auto& chaos = setup.chaos;
    changed |= ImGui::Checkbox("MEGNO and Lyapunov exponent", &chaos.megno);
    help_marker("Integrates the variational equations of a random deviation to measure chaos (shown in the "
               "Diagnostics panel). MEGNO <Y> tends to 2 for quasi-periodic orbits and grows linearly for chaotic "
               "ones. Needs IAS15 or WHFast (Jacobi coordinates, safe mode), basic gravity, no "
               "boundary, and no collisions that modify particles. About doubles the cost of each step.");
    ImGui::BeginDisabled(!chaos.megno);
    int seed = static_cast<int>(chaos.seed);
    if (ImGui::InputInt("Seed", &seed))
    {
        chaos.seed = static_cast<unsigned>(std::max(seed, 0));
        changed = true;
    }
    help_marker("Seed of the random initial deviation. The indicators do not depend on it in the long run.");
    ImGui::EndDisabled();
    return changed;
}

bool draw_body_editor(SimulationSetup& setup, std::size_t index)
{
    bool changed = false;
    auto& body = setup.bodies[index];
    auto const& units = unit_info(setup.units);
    std::string const velocity_unit
        = units.length.empty() ? std::string() : std::format("{}/{}", units.length, units.time);

    changed |= ImGui::InputText("Name", &body.name);
    changed |= input_double("Mass", body.mass, units.mass);
    help_marker("A mass of 0 makes a test particle: it feels gravity but does not exert any.");
    changed |= input_double("Radius", body.radius, units.length);
    help_marker("Physical radius, used for collisions and to size the body in the viewport.");
    changed |= ImGui::ColorEdit3("Color", body.color.data());

    int mode = static_cast<int>(body.mode);
    changed |= ImGui::RadioButton("Cartesian", &mode, static_cast<int>(BodyInitMode::Cartesian));
    ImGui::SameLine();
    changed |= ImGui::RadioButton("Orbital elements", &mode, static_cast<int>(BodyInitMode::Orbital));
    body.mode = static_cast<BodyInitMode>(mode);

    if (body.mode == BodyInitMode::Cartesian)
    {
        // Same unit column for both rows, so that their components line up.
        changed |= input_double3("Position", body.position, units.length, velocity_unit);
        changed |= input_double3("Velocity", body.velocity, velocity_unit, units.length);
        return changed;
    }

    // Orbital elements
    auto primary_label = [&](int primary) {
        if (primary == primary_jacobi)
            return std::string("Center of mass of previous bodies (Jacobi)");
        auto const& other = setup.bodies[static_cast<std::size_t>(primary)];
        return std::format("#{} {}", primary, other.name);
    };
    bool const primary_valid = body.primary == primary_jacobi
        || (body.primary >= 0 && std::cmp_less(body.primary, index));
    if (ImGui::BeginCombo("Primary", primary_valid ? primary_label(body.primary).c_str() : "(invalid)"))
    {
        for (int p = primary_jacobi; std::cmp_less(p, index); ++p)
        {
            if (ImGui::Selectable(primary_label(p).c_str(), p == body.primary))
            {
                body.primary = p;
                changed = true;
            }
        }
        ImGui::EndCombo();
    }
    changed |= input_double("Semi-major axis a", body.a, units.length);
    help_marker("Negative for hyperbolic orbits (e > 1).");
    changed |= input_double("Eccentricity e", body.e, {}, "%.10g");
    changed |= input_angle("Inclination", body.inc);
    changed |= input_angle("Long. of ascending node", body.big_omega);
    changed |= input_angle("Argument of pericenter", body.omega);
    changed |= enum_combo("Anomaly type", body.anomaly_type, std::array { "True anomaly f", "Mean anomaly M" });
    changed |= input_angle(body.anomaly_type == AnomalyType::True ? "True anomaly" : "Mean anomaly", body.anomaly);
    return changed;
}

bool draw_bodies(SimulationSetup& setup, SetupPanelState& state)
{
    bool changed = false;
    auto& bodies = setup.bodies;
    if (state.selected_body && *state.selected_body >= bodies.size())
        state.selected_body.reset();

    if (ImGui::Button("Add body"))
    {
        BodySpec body;
        body.name = std::format("Body {}", bodies.size());
        body.color = default_color(bodies.size());
        if (bodies.empty())
        {
            body.mass = 1.0;
        }
        else
        {
            // A sensible default: a small planet on a circular orbit outside the last body.
            body.mode = BodyInitMode::Orbital;
            body.mass = 1e-6 * bodies.front().mass;
            body.primary = primary_jacobi;
            double max_a = 0.0;
            for (auto const& b : bodies)
                if (b.mode == BodyInitMode::Orbital)
                    max_a = std::max(max_a, b.a);
            body.a = max_a > 0.0 ? max_a * 1.5 : 1.0;
        }
        bodies.push_back(std::move(body));
        state.selected_body = bodies.size() - 1;
        changed = true;
    }
    ImGui::SameLine();
    ImGui::BeginDisabled(!state.selected_body);
    if (ImGui::Button("Duplicate") && state.selected_body)
    {
        auto copy = bodies[*state.selected_body];
        copy.name += " (copy)";
        bodies.insert(bodies.begin() + static_cast<std::ptrdiff_t>(*state.selected_body) + 1, std::move(copy));
        state.selected_body = *state.selected_body + 1;
        changed = true;
    }
    ImGui::SameLine();
    if (ImGui::Button("Remove") && state.selected_body)
    {
        auto const removed = static_cast<int>(*state.selected_body);
        bodies.erase(bodies.begin() + removed);
        // Keep primaries pointing at the same bodies.
        for (auto& b : bodies)
        {
            if (b.primary == removed)
                b.primary = primary_jacobi;
            else if (b.primary > removed)
                --b.primary;
        }
        state.selected_body.reset();
        changed = true;
    }
    ImGui::EndDisabled();
    ImGui::SameLine();
    ImGui::BeginDisabled(bodies.empty());
    if (ImGui::Button("Clear all"))
    {
        bodies.clear();
        state.selected_body.reset();
        changed = true;
    }
    ImGui::EndDisabled();

    ImGuiTableFlags const flags = ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersOuter | ImGuiTableFlags_ScrollY
        | ImGuiTableFlags_Resizable;
    float const height = ImGui::GetTextLineHeightWithSpacing() * std::clamp(static_cast<float>(bodies.size()) + 1.5f, 3.0f, 10.0f);
    if (ImGui::BeginTable("bodies", 4, flags, ImVec2(0, height)))
    {
        ImGui::TableSetupScrollFreeze(0, 1);
        ImGui::TableSetupColumn("#", ImGuiTableColumnFlags_WidthFixed);
        ImGui::TableSetupColumn("Name");
        ImGui::TableSetupColumn("Mass");
        ImGui::TableSetupColumn("Init", ImGuiTableColumnFlags_WidthFixed);
        ImGui::TableHeadersRow();

        ImGuiListClipper clipper;
        clipper.Begin(static_cast<int>(bodies.size()));
        while (clipper.Step())
        {
            for (int row = clipper.DisplayStart; row < clipper.DisplayEnd; ++row)
            {
                auto const& body = bodies[static_cast<std::size_t>(row)];
                ImGui::TableNextRow();
                ImGui::TableNextColumn();
                ImGui::PushID(row);
                ImGui::ColorButton("##c", ImVec4(body.color[0], body.color[1], body.color[2], 1.0f),
                    ImGuiColorEditFlags_NoTooltip, ImVec2(10, 10));
                ImGui::SameLine();
                bool const is_selected = state.selected_body == static_cast<std::size_t>(row);
                if (ImGui::Selectable(std::to_string(row).c_str(), is_selected,
                        ImGuiSelectableFlags_SpanAllColumns))
                    state.selected_body = static_cast<std::size_t>(row);
                ImGui::PopID();
                ImGui::TableNextColumn();
                ImGui::TextUnformatted(body.name.c_str());
                ImGui::TableNextColumn();
                ImGui::Text("%.4g", body.mass);
                ImGui::TableNextColumn();
                ImGui::TextUnformatted(body.mode == BodyInitMode::Cartesian ? "xyz" : "orbit");
            }
        }
        ImGui::EndTable();
    }

    if (state.selected_body)
    {
        ImGui::SeparatorText(std::format("Body #{}", *state.selected_body).c_str());
        ImGui::PushID("body-editor");
        changed |= draw_body_editor(setup, *state.selected_body);
        ImGui::PopID();
    }
    return changed;
}

} // namespace

SetupPanelResult draw_setup_panel(SimulationSetup& setup, SetupPanelState& state)
{
    SetupPanelResult result;
    if (!ImGui::Begin("Setup"))
    {
        ImGui::End();
        return result;
    }
    ImGui::PushItemWidth(-ImGui::GetFontSize() * 11.0f);

    ImGui::SeparatorText("Start from a preset");
    result.preset_requested = draw_presets(state);

    ImGui::SeparatorText("Simulation");
    result.changed |= ImGui::InputText("Title", &setup.title);
    result.changed |= draw_units(setup);

    if (ImGui::CollapsingHeader("Integrator", ImGuiTreeNodeFlags_DefaultOpen))
        result.changed |= draw_integrator(setup);
    if (ImGui::CollapsingHeader("Physics"))
        result.changed |= draw_physics(setup);
    if (ImGui::CollapsingHeader("Ring patch"))
        result.changed |= draw_ring(setup);
    if (ImGui::CollapsingHeader("Chaos indicators"))
        result.changed |= draw_chaos(setup);
    if (ImGui::CollapsingHeader(std::format("Bodies ({})###bodies", setup.bodies.size()).c_str(),
            ImGuiTreeNodeFlags_DefaultOpen))
        result.changed |= draw_bodies(setup, state);

    ImGui::PopItemWidth();
    ImGui::End();
    return result;
}

} // namespace rgui

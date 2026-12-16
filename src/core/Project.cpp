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

#include "core/Project.hpp"

#include "core/Base64.hpp"

#include <algorithm>
#include <charconv>
#include <format>
#include <fstream>
#include <ranges>
#include <sstream>
#include <stdexcept>
#include <system_error>
#include <utility>

namespace rgui
{

using nlohmann::json;

namespace
{

constexpr std::string_view format_name = "rebound-gui project";

// ---------------------------------------------------------------------------
// Enums are stored by name: files stay readable and do not depend on the
// order of the C++ enumerators.
// ---------------------------------------------------------------------------

template<typename E>
using EnumNames = std::initializer_list<std::pair<E, std::string_view>>;

template<typename E>
std::string_view enum_name(E value, EnumNames<E> names)
{
    for (auto const& [v, name] : names)
        if (v == value)
            return name;
    throw std::logic_error("enum value without a name");
}

template<typename E>
E enum_value(json const& j, EnumNames<E> names)
{
    auto const text = j.get<std::string>();
    for (auto const& [v, name] : names)
        if (name == text)
            return v;
    throw std::runtime_error(std::format("unknown value '{}'", text));
}

EnumNames<UnitSystem> const unit_names { { UnitSystem::Code, "code" }, { UnitSystem::AuYearMsun, "au-yr-msun" },
    { UnitSystem::AuDayMsun, "au-day-msun" }, { UnitSystem::SI, "si" }, { UnitSystem::Custom, "custom" } };
EnumNames<IntegratorType> const integrator_names { { IntegratorType::IAS15, "ias15" },
    { IntegratorType::WHFast, "whfast" }, { IntegratorType::Mercurius, "mercurius" },
    { IntegratorType::TRACE, "trace" }, { IntegratorType::Leapfrog, "leapfrog" }, { IntegratorType::BS, "bs" },
    { IntegratorType::SABA, "saba" }, { IntegratorType::EOS, "eos" }, { IntegratorType::JANUS, "janus" },
    { IntegratorType::SEI, "sei" } };
EnumNames<Ias15AdaptiveMode> const adaptive_mode_names { { Ias15AdaptiveMode::Individual, "individual" },
    { Ias15AdaptiveMode::Global, "global" }, { Ias15AdaptiveMode::PRS23, "prs23" },
    { Ias15AdaptiveMode::Aarseth85, "aarseth85" } };
EnumNames<WHFastCoordinates> const coordinate_names { { WHFastCoordinates::Jacobi, "jacobi" },
    { WHFastCoordinates::DemocraticHeliocentric, "democraticheliocentric" }, { WHFastCoordinates::WHDS, "whds" },
    { WHFastCoordinates::Barycentric, "barycentric" } };
EnumNames<WHFastKernel> const kernel_names { { WHFastKernel::Default, "default" },
    { WHFastKernel::ModifiedKick, "modifiedkick" }, { WHFastKernel::Composition, "composition" },
    { WHFastKernel::Lazy, "lazy" } };
EnumNames<MercuriusSwitching> const switching_names { { MercuriusSwitching::Mercury, "mercury" },
    { MercuriusSwitching::Infinity, "infinity" }, { MercuriusSwitching::C4, "C4" }, { MercuriusSwitching::C5, "C5" } };
EnumNames<TracePeriMode> const peri_mode_names { { TracePeriMode::PartialBS, "partial_bs" },
    { TracePeriMode::FullBS, "full_bs" }, { TracePeriMode::FullIAS15, "full_ias15" } };
EnumNames<TracePeriSwitching> const peri_switching_names { { TracePeriSwitching::Default, "default" },
    { TracePeriSwitching::None, "none" } };
// Same names as REBOUND's enum values.
EnumNames<EosScheme> const eos_scheme_names_json { { EosScheme::LF, "LF" }, { EosScheme::LF4, "LF4" },
    { EosScheme::LF6, "LF6" }, { EosScheme::LF8, "LF8" }, { EosScheme::LF4_2, "LF4_2" },
    { EosScheme::LF8_6_4, "LF8_6_4" }, { EosScheme::PLF7_6_4, "PLF7_6_4" }, { EosScheme::PMLF4, "PMLF4" },
    { EosScheme::PMLF6, "PMLF6" } };

json saba_type_to_json(SabaType type)
{
    return std::string(saba_type_info(type).rebound_name);
}

void read_saba_type(json const& j, char const* key, SabaType& type)
{
    auto const it = j.find(key);
    if (it == j.end() || !it->is_string())
        return;
    auto const name = it->get<std::string>();
    if (auto const info = std::ranges::find(saba_types, name, &SabaTypeInfo::rebound_name); info != saba_types.end())
        type = info->type;
    else
        throw std::runtime_error(std::format("unknown SABA method '{}'", name));
}

EnumNames<GravityMode> const gravity_names { { GravityMode::Basic, "basic" },
    { GravityMode::Compensated, "compensated" }, { GravityMode::Tree, "tree" } };
EnumNames<CollisionDetection> const collision_names { { CollisionDetection::None, "none" },
    { CollisionDetection::Direct, "direct" }, { CollisionDetection::Line, "line" },
    { CollisionDetection::Tree, "tree" }, { CollisionDetection::LineTree, "linetree" } };
EnumNames<CollisionResolution> const resolution_names { { CollisionResolution::Merge, "merge" },
    { CollisionResolution::HardSphere, "hardsphere" }, { CollisionResolution::Halt, "halt" } };
EnumNames<BoundaryCondition> const boundary_names { { BoundaryCondition::None, "none" },
    { BoundaryCondition::Open, "open" }, { BoundaryCondition::Periodic, "periodic" },
    { BoundaryCondition::Shear, "shear" } };
EnumNames<RestitutionModel> const restitution_names { { RestitutionModel::Elastic, "elastic" },
    { RestitutionModel::Constant, "constant" }, { RestitutionModel::Bridges, "bridges" } };
EnumNames<BodyInitMode> const init_mode_names { { BodyInitMode::Cartesian, "cartesian" },
    { BodyInitMode::Orbital, "orbital" } };
EnumNames<AnomalyType> const anomaly_names { { AnomalyType::True, "true" }, { AnomalyType::Mean, "mean" } };

// Missing keys keep their default value, so that files written by older
// versions (with fewer fields) still load.
template<typename T>
void read(json const& j, char const* key, T& value)
{
    if (auto const it = j.find(key); it != j.end())
        it->get_to(value);
}

template<typename E>
void read_enum(json const& j, char const* key, E& value, EnumNames<E> names)
{
    if (auto const it = j.find(key); it != j.end())
        value = enum_value(*it, names);
}

json integrator_to_json(IntegratorSettings const& s)
{
    return {
        { "type", enum_name(s.type, integrator_names) },
        { "dt", s.dt },
        { "ias15",
            { { "epsilon", s.ias15_epsilon }, { "minDt", s.ias15_min_dt },
                { "adaptiveMode", enum_name(s.ias15_adaptive_mode, adaptive_mode_names) } } },
        { "whfast",
            { { "corrector", s.whfast_corrector }, { "coordinates", enum_name(s.whfast_coordinates, coordinate_names) },
                { "safeMode", s.whfast_safe_mode }, { "kernel", enum_name(s.whfast_kernel, kernel_names) },
                { "corrector2", s.whfast_corrector2 }, { "keepUnsynchronized", s.whfast_keep_unsynchronized } } },
        { "hybrid", { { "rCritHill", s.hybrid_r_crit_hill } } },
        { "mercurius",
            { { "safeMode", s.mercurius_safe_mode },
                { "switching", enum_name(s.mercurius_switching, switching_names) } } },
        { "trace",
            { { "periMode", enum_name(s.trace_peri_mode, peri_mode_names) },
                { "periSwitching", enum_name(s.trace_peri_switching, peri_switching_names) },
                { "periCritEta", s.trace_peri_crit_eta } } },
        { "leapfrog", { { "order", s.leapfrog_order } } },
        { "bs",
            { { "epsRel", s.bs_eps_rel }, { "epsAbs", s.bs_eps_abs }, { "minDt", s.bs_min_dt },
                { "maxDt", s.bs_max_dt } } },
        { "saba",
            { { "type", saba_type_to_json(s.saba_type) }, { "safeMode", s.saba_safe_mode },
                { "keepUnsynchronized", s.saba_keep_unsynchronized } } },
        { "eos",
            { { "phi0", enum_name(s.eos_phi0, eos_scheme_names_json) },
                { "phi1", enum_name(s.eos_phi1, eos_scheme_names_json) }, { "n", s.eos_n },
                { "safeMode", s.eos_safe_mode } } },
        { "janus",
            { { "order", s.janus_order }, { "scalePos", s.janus_scale_pos }, { "scaleVel", s.janus_scale_vel } } },
    };
}

IntegratorSettings integrator_from_json(json const& j)
{
    IntegratorSettings s;
    read_enum(j, "type", s.type, integrator_names);
    read(j, "dt", s.dt);
    if (auto const it = j.find("ias15"); it != j.end())
    {
        read(*it, "epsilon", s.ias15_epsilon);
        read(*it, "minDt", s.ias15_min_dt);
        read_enum(*it, "adaptiveMode", s.ias15_adaptive_mode, adaptive_mode_names);
    }
    if (auto const it = j.find("whfast"); it != j.end())
    {
        read(*it, "corrector", s.whfast_corrector);
        read_enum(*it, "coordinates", s.whfast_coordinates, coordinate_names);
        read(*it, "safeMode", s.whfast_safe_mode);
        read_enum(*it, "kernel", s.whfast_kernel, kernel_names);
        read(*it, "corrector2", s.whfast_corrector2);
        read(*it, "keepUnsynchronized", s.whfast_keep_unsynchronized);
    }
    if (auto const it = j.find("hybrid"); it != j.end())
        read(*it, "rCritHill", s.hybrid_r_crit_hill);
    if (auto const it = j.find("mercurius"); it != j.end())
    {
        read(*it, "safeMode", s.mercurius_safe_mode);
        read_enum(*it, "switching", s.mercurius_switching, switching_names);
    }
    if (auto const it = j.find("trace"); it != j.end())
    {
        read_enum(*it, "periMode", s.trace_peri_mode, peri_mode_names);
        read_enum(*it, "periSwitching", s.trace_peri_switching, peri_switching_names);
        read(*it, "periCritEta", s.trace_peri_crit_eta);
    }
    if (auto const it = j.find("leapfrog"); it != j.end())
        read(*it, "order", s.leapfrog_order);
    if (auto const it = j.find("bs"); it != j.end())
    {
        read(*it, "epsRel", s.bs_eps_rel);
        read(*it, "epsAbs", s.bs_eps_abs);
        read(*it, "minDt", s.bs_min_dt);
        read(*it, "maxDt", s.bs_max_dt);
    }
    if (auto const it = j.find("saba"); it != j.end())
    {
        read_saba_type(*it, "type", s.saba_type);
        read(*it, "safeMode", s.saba_safe_mode);
        read(*it, "keepUnsynchronized", s.saba_keep_unsynchronized);
    }
    if (auto const it = j.find("eos"); it != j.end())
    {
        read_enum(*it, "phi0", s.eos_phi0, eos_scheme_names_json);
        read_enum(*it, "phi1", s.eos_phi1, eos_scheme_names_json);
        read(*it, "n", s.eos_n);
        read(*it, "safeMode", s.eos_safe_mode);
    }
    if (auto const it = j.find("janus"); it != j.end())
    {
        read(*it, "order", s.janus_order);
        read(*it, "scalePos", s.janus_scale_pos);
        read(*it, "scaleVel", s.janus_scale_vel);
    }
    return s;
}

json body_to_json(BodySpec const& b)
{
    // Both sets of initial conditions are kept: the editor remembers them
    // when switching between Cartesian and orbital input.
    return {
        { "name", b.name },
        { "mass", b.mass },
        { "radius", b.radius },
        { "color", json_color(b.color) },
        { "init", enum_name(b.mode, init_mode_names) },
        { "position", b.position },
        { "velocity", b.velocity },
        { "orbit",
            {
                { "primary", b.primary == primary_jacobi ? json("jacobi") : json(b.primary) },
                { "a", b.a },
                { "e", b.e },
                { "inc", b.inc },
                { "Omega", b.big_omega },
                { "omega", b.omega },
                { "anomaly", b.anomaly },
                { "anomalyType", enum_name(b.anomaly_type, anomaly_names) },
            } },
    };
}

BodySpec body_from_json(json const& j)
{
    BodySpec b;
    read(j, "name", b.name);
    read(j, "mass", b.mass);
    read(j, "radius", b.radius);
    read(j, "color", b.color);
    read_enum(j, "init", b.mode, init_mode_names);
    read(j, "position", b.position);
    read(j, "velocity", b.velocity);
    if (auto const it = j.find("orbit"); it != j.end())
    {
        auto const& o = *it;
        if (auto const primary = o.find("primary"); primary != o.end())
            b.primary = primary->is_string() && primary->get<std::string>() == "jacobi" ? primary_jacobi
                                                                                        : primary->get<int>();
        read(o, "a", b.a);
        read(o, "e", b.e);
        read(o, "inc", b.inc);
        read(o, "Omega", b.big_omega);
        read(o, "omega", b.omega);
        read(o, "anomaly", b.anomaly);
        read_enum(o, "anomalyType", b.anomaly_type, anomaly_names);
    }
    return b;
}

std::string path_string(std::filesystem::path const& path)
{
    auto const text = path.u8string();
    return { text.begin(), text.end() };
}

} // namespace

double json_float(float value)
{
    std::array<char, 32> buffer {};
    auto const [end, ec] = std::to_chars(buffer.data(), buffer.data() + buffer.size(), value);
    double result = value;
    if (ec == std::errc {})
        std::from_chars(buffer.data(), end, result);
    return result;
}

json json_color(Color const& color)
{
    return { json_float(color[0]), json_float(color[1]), json_float(color[2]) };
}

void to_json(json& j, SimulationSetup const& setup)
{
    j = {
        { "title", setup.title },
        { "units", enum_name(setup.units, unit_names) },
        { "G", setup.g },
        { "integrator", integrator_to_json(setup.integrator) },
        { "gravity", enum_name(setup.gravity, gravity_names) },
        { "openingAngle", setup.opening_angle },
        { "softening", setup.softening },
        { "collision",
            { { "detection", enum_name(setup.collision, collision_names) },
                { "resolution", enum_name(setup.collision_resolution, resolution_names) } } },
        { "hardSphere",
            { { "restitution", enum_name(setup.hard_sphere.restitution, restitution_names) },
                { "epsilon", setup.hard_sphere.epsilon }, { "bridgesVc", setup.hard_sphere.bridges_v_c },
                { "minimumVelocity", setup.hard_sphere.minimum_velocity } } },
        { "shearingSheet", { { "omega", setup.shearing_sheet.omega }, { "omegaZ", setup.shearing_sheet.omega_z } } },
        { "ring",
            { { "enabled", setup.ring.enabled }, { "surfaceDensity", setup.ring.surface_density },
                { "particleDensity", setup.ring.particle_density }, { "radiusMin", setup.ring.radius_min },
                { "radiusMax", setup.ring.radius_max }, { "radiusSlope", setup.ring.radius_slope },
                { "thickness", setup.ring.thickness }, { "seed", setup.ring.seed },
                { "color", json_color(setup.ring.color) } } },
        { "boundary",
            { { "type", enum_name(setup.boundary.type, boundary_names) }, { "rootSize", setup.boundary.root_size },
                { "rootBoxes", setup.boundary.root_boxes }, { "ghostBoxes", setup.boundary.ghost_boxes } } },
        { "chaos", { { "megno", setup.chaos.megno }, { "seed", setup.chaos.seed } } },
        { "moveToCom", setup.move_to_com },
        { "angles", "radian" },
        { "bodies", setup.bodies | std::views::transform(body_to_json) | std::ranges::to<std::vector>() },
    };
}

void from_json(json const& j, SimulationSetup& setup)
{
    setup = {};
    read(j, "title", setup.title);
    read_enum(j, "units", setup.units, unit_names);
    read(j, "G", setup.g);
    if (auto const it = j.find("integrator"); it != j.end())
        setup.integrator = integrator_from_json(*it);
    read_enum(j, "gravity", setup.gravity, gravity_names);
    read(j, "openingAngle", setup.opening_angle);
    read(j, "softening", setup.softening);
    if (auto const it = j.find("collision"); it != j.end())
    {
        read_enum(*it, "detection", setup.collision, collision_names);
        read_enum(*it, "resolution", setup.collision_resolution, resolution_names);
    }
    if (auto const it = j.find("hardSphere"); it != j.end())
    {
        read_enum(*it, "restitution", setup.hard_sphere.restitution, restitution_names);
        read(*it, "epsilon", setup.hard_sphere.epsilon);
        read(*it, "bridgesVc", setup.hard_sphere.bridges_v_c);
        read(*it, "minimumVelocity", setup.hard_sphere.minimum_velocity);
    }
    if (auto const it = j.find("shearingSheet"); it != j.end())
    {
        read(*it, "omega", setup.shearing_sheet.omega);
        read(*it, "omegaZ", setup.shearing_sheet.omega_z);
    }
    if (auto const it = j.find("ring"); it != j.end())
    {
        auto& ring = setup.ring;
        read(*it, "enabled", ring.enabled);
        read(*it, "surfaceDensity", ring.surface_density);
        read(*it, "particleDensity", ring.particle_density);
        read(*it, "radiusMin", ring.radius_min);
        read(*it, "radiusMax", ring.radius_max);
        read(*it, "radiusSlope", ring.radius_slope);
        read(*it, "thickness", ring.thickness);
        read(*it, "seed", ring.seed);
        read(*it, "color", ring.color);
    }
    if (auto const it = j.find("boundary"); it != j.end())
    {
        read_enum(*it, "type", setup.boundary.type, boundary_names);
        read(*it, "rootSize", setup.boundary.root_size);
        read(*it, "rootBoxes", setup.boundary.root_boxes);
        read(*it, "ghostBoxes", setup.boundary.ghost_boxes);
    }
    if (auto const it = j.find("chaos"); it != j.end())
    {
        read(*it, "megno", setup.chaos.megno);
        read(*it, "seed", setup.chaos.seed);
    }
    read(j, "moveToCom", setup.move_to_com);
    if (auto const it = j.find("bodies"); it != j.end())
        setup.bodies = *it | std::views::transform(body_from_json) | std::ranges::to<std::vector>();
}

void Project::capture(Simulation const& simulation)
{
    State s;
    s.rebound = simulation.serialize();
    s.reference = simulation.conservation_reference();
    s.colors = { simulation.colors_by_name().begin(), simulation.colors_by_name().end() };
    state = std::move(s);
}

std::expected<Simulation, std::string> Project::restore(std::vector<std::string>& notes) const
{
    if (!state)
        return std::unexpected("The project contains no simulation state");
    auto simulation = Simulation::deserialize(state->rebound, applied_setup, notes);
    if (!simulation)
        return simulation;
    simulation->set_conservation_reference(state->reference);
    for (auto const& [name, color] : state->colors)
        simulation->set_color_by_name(name, color);
    return simulation;
}

json project_to_json(Project const& project)
{
    json j {
        { "format", format_name },
        { "version", project_format_version },
        { "application", std::format("rebound-gui {}", REBOUND_GUI_VERSION) },
        { "reboundVersion", reb_version_str },
        { "setup", project.setup },
        { "appliedSetup", project.applied_setup },
        { "gui", project.gui },
    };
    if (project.state)
    {
        auto const& s = *project.state;
        auto const& l = s.reference.angular_momentum;
        j["state"] = {
            { "reference", { { "energy", s.reference.energy }, { "angularMomentum", { l.x, l.y, l.z } } } },
            { "colors", s.colors | std::views::transform([](auto const& entry) {
            return std::pair { entry.first, json_color(entry.second) };
        }) | std::ranges::to<std::map<std::string, json>>() },
            { "rebound", base64_encode(s.rebound) },
        };
    }
    return j;
}

std::expected<Project, std::string> project_from_json(json const& j, std::vector<std::string>& notes)
{
    try
    {
        if (!j.is_object() || j.value("format", std::string {}) != format_name)
            return std::unexpected("Not a rebound-gui project file");
        int const version = j.value("version", 0);
        if (version > project_format_version)
            notes.emplace_back(std::format("The project was written by a newer version of rebound-gui (format {}, "
                                           "this version reads {}); some settings may be ignored.",
                version, project_format_version));
        if (auto const saved = j.value("reboundVersion", std::string {}); !saved.empty() && saved != reb_version_str)
            notes.emplace_back(std::format("The project was saved with REBOUND {}, this is REBOUND {}.", saved,
                std::string_view(reb_version_str)));

        Project project;
        read(j, "setup", project.setup);
        project.applied_setup = project.setup;
        read(j, "appliedSetup", project.applied_setup);
        read(j, "gui", project.gui);
        if (auto const it = j.find("state"); it != j.end() && it->is_object())
        {
            Project::State s;
            auto const data = base64_decode(it->at("rebound").get<std::string>());
            if (!data)
                return std::unexpected("The simulation state is not valid base64 data");
            s.rebound = *data;
            if (auto const ref = it->find("reference"); ref != it->end())
            {
                read(*ref, "energy", s.reference.energy);
                if (auto const l = ref->find("angularMomentum"); l != ref->end())
                {
                    auto const v = l->get<std::array<double, 3>>();
                    s.reference.angular_momentum = { v[0], v[1], v[2] };
                }
            }
            read(*it, "colors", s.colors);
            project.state = std::move(s);
        }
        return project;
    }
    catch (std::exception const& e)
    {
        return std::unexpected(std::format("Invalid project file: {}", e.what()));
    }
}

std::expected<void, std::string> save_project(std::filesystem::path const& path, Project const& project)
{
    std::string text;
    try
    {
        text = project_to_json(project).dump(2);
    }
    catch (std::exception const& e) // e.g. invalid UTF-8 in a name
    {
        return std::unexpected(std::format("Cannot write the project: {}", e.what()));
    }

    auto temporary = path;
    temporary += ".tmp";
    {
        std::ofstream file(temporary, std::ios::binary | std::ios::trunc);
        if (!file)
            return std::unexpected(std::format("Cannot write {}", path_string(temporary)));
        file << text << '\n';
        file.close();
        if (!file)
            return std::unexpected(std::format("Error while writing {}", path_string(temporary)));
    }
    std::error_code ec;
    std::filesystem::rename(temporary, path, ec);
    if (ec)
    {
        std::filesystem::remove(temporary, ec);
        return std::unexpected(std::format("Cannot write {}: {}", path_string(path), ec.message()));
    }
    return {};
}

std::expected<Project, std::string> load_project(std::filesystem::path const& path, std::vector<std::string>& notes)
{
    std::ifstream file(path, std::ios::binary);
    if (!file)
        return std::unexpected(std::format("Cannot open {}", path_string(path)));
    std::ostringstream content;
    content << file.rdbuf();
    auto const j = json::parse(content.view(), nullptr, false);
    if (j.is_discarded())
        return std::unexpected(std::format("{} is not a valid JSON file", path_string(path)));
    return project_from_json(j, notes);
}

} // namespace rgui

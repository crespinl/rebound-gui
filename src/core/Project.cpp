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

constexpr std::string_view formatName = "rebound-gui project";

// ---------------------------------------------------------------------------
// Enums are stored by name: files stay readable and do not depend on the
// order of the C++ enumerators.
// ---------------------------------------------------------------------------

template<typename E>
using EnumNames = std::initializer_list<std::pair<E, std::string_view>>;

template<typename E>
std::string_view enumName(E value, EnumNames<E> names)
{
    for (auto const& [v, name] : names)
        if (v == value)
            return name;
    throw std::logic_error("enum value without a name");
}

template<typename E>
E enumValue(json const& j, EnumNames<E> names)
{
    auto const text = j.get<std::string>();
    for (auto const& [v, name] : names)
        if (name == text)
            return v;
    throw std::runtime_error(std::format("unknown value '{}'", text));
}

EnumNames<UnitSystem> const unitNames { { UnitSystem::Code, "code" }, { UnitSystem::AuYearMsun, "au-yr-msun" },
    { UnitSystem::AuDayMsun, "au-day-msun" }, { UnitSystem::SI, "si" }, { UnitSystem::Custom, "custom" } };
EnumNames<IntegratorType> const integratorNames { { IntegratorType::IAS15, "ias15" },
    { IntegratorType::WHFast, "whfast" }, { IntegratorType::Mercurius, "mercurius" },
    { IntegratorType::TRACE, "trace" }, { IntegratorType::Leapfrog, "leapfrog" }, { IntegratorType::BS, "bs" } };
EnumNames<Ias15AdaptiveMode> const adaptiveModeNames { { Ias15AdaptiveMode::Individual, "individual" },
    { Ias15AdaptiveMode::Global, "global" }, { Ias15AdaptiveMode::PRS23, "prs23" },
    { Ias15AdaptiveMode::Aarseth85, "aarseth85" } };
EnumNames<WHFastCoordinates> const coordinateNames { { WHFastCoordinates::Jacobi, "jacobi" },
    { WHFastCoordinates::DemocraticHeliocentric, "democraticheliocentric" }, { WHFastCoordinates::WHDS, "whds" },
    { WHFastCoordinates::Barycentric, "barycentric" } };
EnumNames<GravityMode> const gravityNames { { GravityMode::Basic, "basic" },
    { GravityMode::Compensated, "compensated" } };
EnumNames<CollisionDetection> const collisionNames { { CollisionDetection::None, "none" },
    { CollisionDetection::Direct, "direct" }, { CollisionDetection::Line, "line" } };
EnumNames<CollisionResolution> const resolutionNames { { CollisionResolution::Merge, "merge" },
    { CollisionResolution::HardSphere, "hardsphere" }, { CollisionResolution::Halt, "halt" } };
EnumNames<BodyInitMode> const initModeNames { { BodyInitMode::Cartesian, "cartesian" },
    { BodyInitMode::Orbital, "orbital" } };
EnumNames<AnomalyType> const anomalyNames { { AnomalyType::True, "true" }, { AnomalyType::Mean, "mean" } };

// Missing keys keep their default value, so that files written by older
// versions (with fewer fields) still load.
template<typename T>
void read(json const& j, char const* key, T& value)
{
    if (auto const it = j.find(key); it != j.end())
        it->get_to(value);
}

template<typename E>
void readEnum(json const& j, char const* key, E& value, EnumNames<E> names)
{
    if (auto const it = j.find(key); it != j.end())
        value = enumValue(*it, names);
}

json integratorToJson(IntegratorSettings const& s)
{
    return {
        { "type", enumName(s.type, integratorNames) },
        { "dt", s.dt },
        { "ias15",
            { { "epsilon", s.ias15Epsilon }, { "minDt", s.ias15MinDt },
                { "adaptiveMode", enumName(s.ias15AdaptiveMode, adaptiveModeNames) } } },
        { "whfast",
            { { "corrector", s.whfastCorrector }, { "coordinates", enumName(s.whfastCoordinates, coordinateNames) },
                { "safeMode", s.whfastSafeMode } } },
        { "hybrid", { { "rCritHill", s.hybridRCritHill } } },
        { "bs", { { "epsRel", s.bsEpsRel }, { "epsAbs", s.bsEpsAbs } } },
    };
}

IntegratorSettings integratorFromJson(json const& j)
{
    IntegratorSettings s;
    readEnum(j, "type", s.type, integratorNames);
    read(j, "dt", s.dt);
    if (auto const it = j.find("ias15"); it != j.end())
    {
        read(*it, "epsilon", s.ias15Epsilon);
        read(*it, "minDt", s.ias15MinDt);
        readEnum(*it, "adaptiveMode", s.ias15AdaptiveMode, adaptiveModeNames);
    }
    if (auto const it = j.find("whfast"); it != j.end())
    {
        read(*it, "corrector", s.whfastCorrector);
        readEnum(*it, "coordinates", s.whfastCoordinates, coordinateNames);
        read(*it, "safeMode", s.whfastSafeMode);
    }
    if (auto const it = j.find("hybrid"); it != j.end())
        read(*it, "rCritHill", s.hybridRCritHill);
    if (auto const it = j.find("bs"); it != j.end())
    {
        read(*it, "epsRel", s.bsEpsRel);
        read(*it, "epsAbs", s.bsEpsAbs);
    }
    return s;
}

json bodyToJson(BodySpec const& b)
{
    // Both sets of initial conditions are kept: the editor remembers them
    // when switching between Cartesian and orbital input.
    return {
        { "name", b.name },
        { "mass", b.mass },
        { "radius", b.radius },
        { "color", jsonColor(b.color) },
        { "init", enumName(b.mode, initModeNames) },
        { "position", b.position },
        { "velocity", b.velocity },
        { "orbit",
            {
                { "primary", b.primary == primaryJacobi ? json("jacobi") : json(b.primary) },
                { "a", b.a },
                { "e", b.e },
                { "inc", b.inc },
                { "Omega", b.Omega },
                { "omega", b.omega },
                { "anomaly", b.anomaly },
                { "anomalyType", enumName(b.anomalyType, anomalyNames) },
            } },
    };
}

BodySpec bodyFromJson(json const& j)
{
    BodySpec b;
    read(j, "name", b.name);
    read(j, "mass", b.mass);
    read(j, "radius", b.radius);
    read(j, "color", b.color);
    readEnum(j, "init", b.mode, initModeNames);
    read(j, "position", b.position);
    read(j, "velocity", b.velocity);
    if (auto const it = j.find("orbit"); it != j.end())
    {
        auto const& o = *it;
        if (auto const primary = o.find("primary"); primary != o.end())
            b.primary = primary->is_string() && primary->get<std::string>() == "jacobi" ? primaryJacobi
                                                                                        : primary->get<int>();
        read(o, "a", b.a);
        read(o, "e", b.e);
        read(o, "inc", b.inc);
        read(o, "Omega", b.Omega);
        read(o, "omega", b.omega);
        read(o, "anomaly", b.anomaly);
        readEnum(o, "anomalyType", b.anomalyType, anomalyNames);
    }
    return b;
}

std::string pathString(std::filesystem::path const& path)
{
    auto const text = path.u8string();
    return { text.begin(), text.end() };
}

} // namespace

double jsonFloat(float value)
{
    std::array<char, 32> buffer {};
    auto const [end, ec] = std::to_chars(buffer.data(), buffer.data() + buffer.size(), value);
    double result = value;
    if (ec == std::errc {})
        std::from_chars(buffer.data(), end, result);
    return result;
}

json jsonColor(Color const& color)
{
    return { jsonFloat(color[0]), jsonFloat(color[1]), jsonFloat(color[2]) };
}

void to_json(json& j, SimulationSetup const& setup)
{
    j = {
        { "title", setup.title },
        { "units", enumName(setup.units, unitNames) },
        { "G", setup.G },
        { "integrator", integratorToJson(setup.integrator) },
        { "gravity", enumName(setup.gravity, gravityNames) },
        { "softening", setup.softening },
        { "collision",
            { { "detection", enumName(setup.collision, collisionNames) },
                { "resolution", enumName(setup.collisionResolution, resolutionNames) } } },
        { "moveToCom", setup.moveToCom },
        { "angles", "radian" },
        { "bodies", setup.bodies | std::views::transform(bodyToJson) | std::ranges::to<std::vector>() },
    };
}

void from_json(json const& j, SimulationSetup& setup)
{
    setup = {};
    read(j, "title", setup.title);
    readEnum(j, "units", setup.units, unitNames);
    read(j, "G", setup.G);
    if (auto const it = j.find("integrator"); it != j.end())
        setup.integrator = integratorFromJson(*it);
    readEnum(j, "gravity", setup.gravity, gravityNames);
    read(j, "softening", setup.softening);
    if (auto const it = j.find("collision"); it != j.end())
    {
        readEnum(*it, "detection", setup.collision, collisionNames);
        readEnum(*it, "resolution", setup.collisionResolution, resolutionNames);
    }
    read(j, "moveToCom", setup.moveToCom);
    if (auto const it = j.find("bodies"); it != j.end())
        setup.bodies = *it | std::views::transform(bodyFromJson) | std::ranges::to<std::vector>();
}

void Project::capture(Simulation const& simulation)
{
    State s;
    s.rebound = simulation.serialize();
    s.reference = simulation.conservationReference();
    s.colors = { simulation.colorsByName().begin(), simulation.colorsByName().end() };
    state = std::move(s);
}

std::expected<Simulation, std::string> Project::restore(std::vector<std::string>& notes) const
{
    if (!state)
        return std::unexpected("The project contains no simulation state");
    auto simulation = Simulation::deserialize(state->rebound, appliedSetup, notes);
    if (!simulation)
        return simulation;
    simulation->setConservationReference(state->reference);
    for (auto const& [name, color] : state->colors)
        simulation->setColorByName(name, color);
    return simulation;
}

json projectToJson(Project const& project)
{
    json j {
        { "format", formatName },
        { "version", projectFormatVersion },
        { "application", std::format("rebound-gui {}", REBOUND_GUI_VERSION) },
        { "reboundVersion", reb_version_str },
        { "setup", project.setup },
        { "appliedSetup", project.appliedSetup },
        { "gui", project.gui },
    };
    if (project.state)
    {
        auto const& s = *project.state;
        auto const& L = s.reference.angularMomentum;
        j["state"] = {
            { "reference", { { "energy", s.reference.energy }, { "angularMomentum", { L.x, L.y, L.z } } } },
            { "colors", s.colors | std::views::transform([](auto const& entry) {
            return std::pair { entry.first, jsonColor(entry.second) };
        }) | std::ranges::to<std::map<std::string, json>>() },
            { "rebound", base64Encode(s.rebound) },
        };
    }
    return j;
}

std::expected<Project, std::string> projectFromJson(json const& j, std::vector<std::string>& notes)
{
    try
    {
        if (!j.is_object() || j.value("format", std::string {}) != formatName)
            return std::unexpected("Not a rebound-gui project file");
        int const version = j.value("version", 0);
        if (version > projectFormatVersion)
            notes.emplace_back(std::format("The project was written by a newer version of rebound-gui (format {}, "
                                           "this version reads {}); some settings may be ignored.",
                version, projectFormatVersion));
        if (auto const saved = j.value("reboundVersion", std::string {}); !saved.empty() && saved != reb_version_str)
            notes.emplace_back(std::format("The project was saved with REBOUND {}, this is REBOUND {}.", saved,
                std::string_view(reb_version_str)));

        Project project;
        read(j, "setup", project.setup);
        project.appliedSetup = project.setup;
        read(j, "appliedSetup", project.appliedSetup);
        read(j, "gui", project.gui);
        if (auto const it = j.find("state"); it != j.end() && it->is_object())
        {
            Project::State s;
            auto const data = base64Decode(it->at("rebound").get<std::string>());
            if (!data)
                return std::unexpected("The simulation state is not valid base64 data");
            s.rebound = *data;
            if (auto const ref = it->find("reference"); ref != it->end())
            {
                read(*ref, "energy", s.reference.energy);
                if (auto const L = ref->find("angularMomentum"); L != ref->end())
                {
                    auto const v = L->get<std::array<double, 3>>();
                    s.reference.angularMomentum = { v[0], v[1], v[2] };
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

std::expected<void, std::string> saveProject(std::filesystem::path const& path, Project const& project)
{
    std::string text;
    try
    {
        text = projectToJson(project).dump(2);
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
            return std::unexpected(std::format("Cannot write {}", pathString(temporary)));
        file << text << '\n';
        file.close();
        if (!file)
            return std::unexpected(std::format("Error while writing {}", pathString(temporary)));
    }
    std::error_code ec;
    std::filesystem::rename(temporary, path, ec);
    if (ec)
    {
        std::filesystem::remove(temporary, ec);
        return std::unexpected(std::format("Cannot write {}: {}", pathString(path), ec.message()));
    }
    return {};
}

std::expected<Project, std::string> loadProject(std::filesystem::path const& path, std::vector<std::string>& notes)
{
    std::ifstream file(path, std::ios::binary);
    if (!file)
        return std::unexpected(std::format("Cannot open {}", pathString(path)));
    std::ostringstream content;
    content << file.rdbuf();
    auto const j = json::parse(content.view(), nullptr, false);
    if (j.is_discarded())
        return std::unexpected(std::format("{} is not a valid JSON file", pathString(path)));
    return projectFromJson(j, notes);
}

} // namespace rgui

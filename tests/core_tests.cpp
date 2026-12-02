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

// Minimal self-contained tests for the core library (no GUI involved).

#include "core/Base64.hpp"
#include "core/CodeExport.hpp"
#include "core/DataExport.hpp"
#include "core/Presets.hpp"
#include "core/Project.hpp"
#include "core/Simulation.hpp"

#include <chrono>
#include <cmath>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <functional>
#include <print>
#include <source_location>
#include <string>
#include <vector>

namespace
{

int failures = 0;

void check(bool condition, std::string_view what, std::source_location where = std::source_location::current())
{
    if (!condition)
    {
        ++failures;
        std::println(stderr, "  FAILED: {} ({}:{})", what, where.file_name(), where.line());
    }
}

bool near(double a, double b, double tolerance)
{
    return std::abs(a - b) <= tolerance;
}

using namespace rgui;
using namespace std::chrono_literals;

std::filesystem::path tempPath(std::string_view name)
{
    return std::filesystem::temp_directory_path() / std::format("rebound_gui_test_{}", name);
}

void allPresetsBuild()
{
    for (auto const& preset : presets())
    {
        auto const setup = preset.make();
        check(setup.validate().empty(), std::format("preset '{}' validates", preset.name));
        auto sim = Simulation::create(setup);
        check(sim.has_value(), std::format("preset '{}' builds: {}", preset.name, sim ? "" : sim.error()));
        if (sim)
        {
            check(sim->size() == setup.bodies.size(), "particle count matches");
            sim->step(10);
            check(!sim->hasStopped(), std::format("preset '{}' integrates", preset.name));
        }
    }
}

void orbitalElementsRoundTrip()
{
    SimulationSetup setup;
    BodySpec star;
    star.mass = 1.0;
    setup.bodies.push_back(star);
    BodySpec planet;
    planet.mode = BodyInitMode::Orbital;
    planet.mass = 1e-3;
    planet.a = 1.3;
    planet.e = 0.2;
    planet.inc = 0.1;
    planet.Omega = 0.5;
    planet.omega = 1.0;
    planet.anomaly = 2.0;
    planet.anomalyType = AnomalyType::Mean;
    planet.primary = 0;
    setup.bodies.push_back(planet);
    setup.moveToCom = false;

    auto sim = Simulation::create(setup);
    check(sim.has_value(), "two body simulation builds");
    if (!sim)
        return;
    auto const p = sim->particles();
    auto const orbit = reb_orbit_from_particle(sim->raw().G, p[1], p[0]);
    check(near(orbit.a, 1.3, 1e-12), "semi-major axis round trip");
    check(near(orbit.e, 0.2, 1e-12), "eccentricity round trip");
    check(near(orbit.inc, 0.1, 1e-12), "inclination round trip");
    check(near(orbit.M, 2.0, 1e-10), "mean anomaly round trip");
}

void figureEightConservesEnergy()
{
    auto const& preset = presets()[2];
    auto sim = Simulation::create(preset.make());
    check(sim.has_value(), "figure-eight builds");
    if (!sim)
        return;
    auto const start = sim->particles()[0];
    constexpr double period = 6.32591398;
    auto const result = sim->advanceTo(period, 10s, { .exact = true });
    check(result.reachedTarget, "figure-eight reaches one period");
    check(near(sim->time(), period, 1e-12), std::format("exact finish time ({})", sim->time()));
    check(sim->relativeEnergyError() < 1e-12, std::format("energy conserved ({:.2e})", sim->relativeEnergyError()));
    auto const end = sim->particles()[0];
    check(near(start.x, end.x, 1e-5) && near(start.y, end.y, 1e-5), "orbit is periodic");
}

void validationCatchesErrors()
{
    SimulationSetup setup;
    BodySpec body;
    body.mode = BodyInitMode::Orbital;
    setup.bodies.push_back(body);
    check(!setup.validate().empty(), "first body cannot be orbital");
    check(!Simulation::create(setup).has_value(), "invalid setup does not build");

    setup.bodies.front().mode = BodyInitMode::Cartesian;
    setup.bodies.front().mass = 1.0;
    BodySpec hyperbolic;
    hyperbolic.mode = BodyInitMode::Orbital;
    hyperbolic.a = 1.0;
    hyperbolic.e = 1.5;
    setup.bodies.push_back(hyperbolic);
    check(!setup.validate().empty(), "hyperbolic orbit with a > 0 is rejected");
}

void activeParticles()
{
    auto const setup = presets()[5].make(); // asteroid belt
    check(setup.activeParticleCount() == 2u, "asteroid belt has two active particles");
    auto sim = Simulation::create(setup);
    check(sim && sim->raw().N_active == 2, "N_active is set");
}

void codeExport()
{
    auto setup = presets()[0].make();
    setup.integrator.whfastCorrector = 11;
    auto const python = exportPython(setup);
    auto const c = exportC(setup);
    auto count = [](std::string const& text, std::string_view needle) {
        std::size_t n = 0;
        for (auto pos = text.find(needle); pos != std::string::npos; pos = text.find(needle, pos + 1))
            ++n;
        return n;
    };
    check(count(python, "sim.add(") == setup.bodies.size(), "python adds every body");
    check(python.find("sim.integrator = \"whfast\"") != std::string::npos, "python sets integrator");
    check(count(c, "reb_simulation_add(r, p);") == setup.bodies.size(), "C adds every body");
    check(c.find("whfast->corrector = 11;") != std::string::npos, "C sets corrector");
}

void saveAndLoad()
{
    auto const path = tempPath("snapshot.bin");
    auto setup = presets()[0].make();
    setup.integrator.whfastCorrector = 11;
    auto sim = Simulation::create(setup);
    check(sim.has_value(), "solar system builds");
    if (!sim)
        return;
    sim->advanceTo(1.0, 10s);
    auto saved = sim->saveSnapshot(path, true);
    check(saved.has_value(), "snapshot saved");

    auto loaded = Simulation::loadFromFile(path);
    check(loaded.has_value(), std::format("snapshot loads: {}", loaded ? "" : loaded.error()));
    if (loaded)
    {
        auto& other = loaded->simulation;
        check(other.size() == sim->size(), "same particle count");
        check(other.nameOf(3) == "Earth", "names are preserved");
        check(other.particles()[3].x == sim->particles()[3].x, "positions are bit-identical");
        check(loaded->setup.integrator.type == IntegratorType::WHFast, "integrator is restored");
        check(loaded->setup.integrator.whfastCorrector == 11, "integrator options are restored");
        check(loaded->setup.units == UnitSystem::AuYearMsun, "unit system is recognised");
    }
    std::filesystem::remove(path);
}

void csvRecording()
{
    auto const path = tempPath("output.csv");
    auto sim = Simulation::create(presets()[3].make());
    if (!sim)
        return;
    CsvRecorder recorder;
    check(recorder.open(path, 1.0, 0.0).has_value(), "csv opens");
    while (sim->time() < 10.0)
    {
        auto const next = *recorder.nextOutputTime();
        sim->advanceTo(next, 10s, { .exact = true });
        recorder.recordIfDue(*sim);
    }
    recorder.close();
    // Outputs at t = 0, 1, ..., 10
    check(recorder.blocksWritten() == 11, std::format("11 output blocks written ({})", recorder.blocksWritten()));

    std::ifstream in(path);
    std::string line;
    std::size_t lines = 0;
    while (std::getline(in, line))
        ++lines;
    check(lines == 1 + 11 * sim->size(), "csv has header + one row per particle and output");
    std::filesystem::remove(path);
}

} // namespace

void base64RoundTrip()
{
    std::string binary;
    for (int i = 0; i < 1000; ++i)
        binary += static_cast<char>(i * 37 % 256);
    for (std::size_t length : { 0, 1, 2, 3, 4, 5, 999, 1000 })
    {
        auto const data = binary.substr(0, length);
        auto const decoded = base64Decode(base64Encode(data));
        check(decoded && *decoded == data, std::format("base64 round trip, {} bytes", length));
    }
    check(base64Encode("foob") == "Zm9vYg==", "base64 reference value");
    check(!base64Decode("Zm9v!"), "invalid character rejected");
    check(!base64Decode("Zm9vYg==Zm9v"), "data after padding rejected");
}

void setupJsonRoundTrip()
{
    for (auto const& preset : presets())
    {
        auto setup = preset.make();
        if (!setup.bodies.empty())
        {
            // Exercise every field, including the ones presets leave at their default.
            setup.bodies.front().primary = 0;
            setup.bodies.back().anomalyType = AnomalyType::Mean;
        }
        setup.integrator.ias15AdaptiveMode = Ias15AdaptiveMode::Aarseth85;
        setup.collisionResolution = CollisionResolution::HardSphere;
        nlohmann::json const j = setup;
        // Through text, as in a file.
        auto const back = nlohmann::json::parse(j.dump()).get<SimulationSetup>();
        check(back == setup, std::format("setup JSON round trip: {}", preset.name));
    }
    // Older files with missing keys load with defaults.
    auto const partial = nlohmann::json::parse(R"({"title": "x", "bodies": [{"mass": 1}]})").get<SimulationSetup>();
    check(partial.title == "x" && partial.bodies.size() == 1 && partial.bodies[0].mass == 1.0
            && partial.integrator == IntegratorSettings {},
        "missing keys keep their defaults");
}

bool sameParticles(Simulation const& a, Simulation const& b)
{
    if (a.size() != b.size() || a.time() != b.time())
        return false;
    for (std::size_t i = 0; i < a.size(); ++i)
    {
        auto const& p = a.particles()[i];
        auto const& q = b.particles()[i];
        double const pv[] { p.x, p.y, p.z, p.vx, p.vy, p.vz, p.m, p.r };
        double const qv[] { q.x, q.y, q.z, q.vx, q.vy, q.vz, q.m, q.r };
        if (std::memcmp(pv, qv, sizeof pv) != 0)
            return false;
    }
    return true;
}

// Saving a project and loading it again must give a simulation that continues
// bit for bit like the original one, for every integrator used by the presets.
void projectRoundTrip()
{
    auto const path = tempPath("project.rgproj");
    for (auto const& preset : presets())
    {
        auto const setup = preset.make();
        if (setup.bodies.empty())
            continue;
        auto original = Simulation::create(setup);
        check(original.has_value(), "preset builds");
        if (!original)
            continue;
        original->step(50);
        original->setColor(0, { 0.25f, 0.5f, 0.75f });

        Project project;
        project.setup = setup;
        project.setup.title = "edited setup";
        project.appliedSetup = setup;
        project.capture(*original);
        project.gui = { { "anything", 42 } };
        auto const saved = saveProject(path, project);
        check(saved.has_value(), "project saved");

        std::vector<std::string> notes;
        auto const loaded = loadProject(path, notes);
        check(loaded.has_value(), std::format("project loaded: {}", preset.name));
        if (!loaded)
            continue;
        check(notes.empty(), std::format("no warnings: {}", preset.name));
        check(loaded->setup == project.setup && loaded->appliedSetup == project.appliedSetup, "setups restored");
        check(loaded->gui == project.gui, "gui state restored");
        auto copy = loaded->restore(notes);
        check(copy.has_value(), std::format("simulation restored: {}", preset.name));
        if (!copy)
            continue;
        check(sameParticles(*original, *copy), std::format("same state: {}", preset.name));
        check(copy->colorOf(0) == Color { 0.25f, 0.5f, 0.75f }, "colors restored");
        check(copy->initialEnergy() == original->initialEnergy(), "energy reference restored");
        check(copy->relativeEnergyError() == original->relativeEnergyError(), "same energy error");
        check(copy->raw().collision_resolve == original->raw().collision_resolve, "collision resolution restored");
        check(copy->raw().N_active == original->raw().N_active, "active particles restored");

        original->step(200);
        copy->step(200);
        check(sameParticles(*original, *copy), std::format("integration continues bit for bit: {}", preset.name));
    }
    std::filesystem::remove(path);
}

void invalidProjects()
{
    std::vector<std::string> notes;
    check(!projectFromJson(nlohmann::json::parse(R"({"hello": 1})"), notes), "foreign JSON rejected");
    auto const bad = nlohmann::json::parse(
        R"({"format": "rebound-gui project", "version": 1, "state": {"rebound": "not base64 !"}})");
    check(!projectFromJson(bad, notes), "invalid state rejected");
    auto const badEnum = nlohmann::json::parse(
        R"({"format": "rebound-gui project", "version": 1, "setup": {"integrator": {"type": "rk4"}}})");
    auto const result = projectFromJson(badEnum, notes);
    check(!result && result.error().find("rk4") != std::string::npos, "unknown integrator reported");
    auto const path = tempPath("not-json.rgproj");
    std::ofstream(path) << "REBOUND Binary File";
    check(!loadProject(path, notes), "non JSON file rejected");
    std::filesystem::remove(path);

    // A newer format still loads, with a warning.
    notes.clear();
    auto const newer = nlohmann::json::parse(R"({"format": "rebound-gui project", "version": 99})");
    check(projectFromJson(newer, notes).has_value() && notes.size() == 1, "newer format loads with a warning");
}

int main()
{
    std::vector<std::pair<std::string_view, std::function<void()>>> const tests {
        { "all presets build", allPresetsBuild },
        { "orbital elements round trip", orbitalElementsRoundTrip },
        { "figure-eight conserves energy", figureEightConservesEnergy },
        { "validation catches errors", validationCatchesErrors },
        { "active particles", activeParticles },
        { "code export", codeExport },
        { "save and load", saveAndLoad },
        { "csv recording", csvRecording },
        { "base64", base64RoundTrip },
        { "setup JSON round trip", setupJsonRoundTrip },
        { "project round trip", projectRoundTrip },
        { "invalid projects", invalidProjects },
    };
    for (auto const& [name, test] : tests)
    {
        std::println("[ RUN  ] {}", name);
        int const before = failures;
        test();
        std::println("[ {} ] {}", failures == before ? " OK " : "FAIL", name);
    }
    std::println("{} failure(s)", failures);
    return failures == 0 ? 0 : 1;
}

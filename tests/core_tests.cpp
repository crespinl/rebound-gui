// Minimal self-contained tests for the core library (no GUI involved).

#include "core/CodeExport.hpp"
#include "core/DataExport.hpp"
#include "core/Presets.hpp"
#include "core/Simulation.hpp"

#include <chrono>
#include <cmath>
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

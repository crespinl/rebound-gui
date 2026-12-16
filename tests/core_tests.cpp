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

#include <array>
#include <bit>
#include <chrono>
#include <cstdint>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <algorithm>
#include <functional>
#include <print>
#include <ranges>
#include <source_location>
#include <string>
#include <tuple>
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

std::filesystem::path temp_path(std::string_view name)
{
    return std::filesystem::temp_directory_path() / std::format("rebound_gui_test_{}", name);
}

void all_presets_build()
{
    for (auto const& preset : presets())
    {
        auto const setup = preset.make();
        check(setup.validate().empty(), std::format("preset '{}' validates", preset.name));
        auto sim = Simulation::create(setup);
        check(sim.has_value(), std::format("preset '{}' builds: {}", preset.name, sim ? "" : sim.error()));
        if (sim)
        {
            check(setup.ring.enabled || sim->size() == setup.bodies.size(), "particle count matches");
            sim->step(10);
            check(!sim->has_stopped(), std::format("preset '{}' integrates", preset.name));
        }
    }
}

void orbital_elements_round_trip()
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
    planet.big_omega = 0.5;
    planet.omega = 1.0;
    planet.anomaly = 2.0;
    planet.anomaly_type = AnomalyType::Mean;
    planet.primary = 0;
    setup.bodies.push_back(planet);
    setup.move_to_com = false;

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

void figure_eight_conserves_energy()
{
    auto const& preset = presets()[2];
    auto sim = Simulation::create(preset.make());
    check(sim.has_value(), "figure-eight builds");
    if (!sim)
        return;
    auto const start = sim->particles()[0];
    constexpr double period = 6.32591398;
    auto const result = sim->advance_to(period, 10s, { .exact = true });
    check(result.reached_target, "figure-eight reaches one period");
    check(near(sim->time(), period, 1e-12), std::format("exact finish time ({})", sim->time()));
    check(sim->relative_energy_error() < 1e-12, std::format("energy conserved ({:.2e})", sim->relative_energy_error()));
    auto const end = sim->particles()[0];
    check(near(start.x, end.x, 1e-5) && near(start.y, end.y, 1e-5), "orbit is periodic");
}

void validation_catches_errors()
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

void active_particles()
{
    auto const setup = presets()[5].make(); // asteroid belt
    check(setup.active_particle_count() == 2u, "asteroid belt has two active particles");
    auto sim = Simulation::create(setup);
    check(sim && sim->raw().N_active == 2, "N_active is set");
}

void code_export()
{
    auto setup = presets()[0].make();
    setup.integrator.whfast_corrector = 11;
    auto const python = export_python(setup);
    auto const c = export_c(setup);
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

void save_and_load()
{
    auto const path = temp_path("snapshot.bin");
    auto setup = presets()[0].make();
    setup.integrator.whfast_corrector = 11;
    auto sim = Simulation::create(setup);
    check(sim.has_value(), "solar system builds");
    if (!sim)
        return;
    sim->advance_to(1.0, 10s);
    auto saved = sim->save_snapshot(path, true);
    check(saved.has_value(), "snapshot saved");

    auto loaded = Simulation::load_from_file(path);
    check(loaded.has_value(), std::format("snapshot loads: {}", loaded ? "" : loaded.error()));
    if (loaded)
    {
        auto& other = loaded->simulation;
        check(other.size() == sim->size(), "same particle count");
        check(other.name_of(3) == "Earth", "names are preserved");
        check(other.particles()[3].x == sim->particles()[3].x, "positions are bit-identical");
        check(loaded->setup.integrator.type == IntegratorType::WHFast, "integrator is restored");
        check(loaded->setup.integrator.whfast_corrector == 11, "integrator options are restored");
        check(loaded->setup.units == UnitSystem::AuYearMsun, "unit system is recognised");
    }
    std::filesystem::remove(path);
}

void csv_recording()
{
    auto const path = temp_path("output.csv");
    auto sim = Simulation::create(presets()[3].make());
    if (!sim)
        return;
    CsvRecorder recorder;
    check(recorder.open(path, 1.0, 0.0).has_value(), "csv opens");
    while (sim->time() < 10.0)
    {
        auto const next_time = recorder.next_output_time();
        check(next_time.has_value(), "csv has a next output time");
        if (!next_time)
            break;
        auto const next = *next_time;
        sim->advance_to(next, 10s, { .exact = true });
        recorder.record_if_due(*sim);
    }
    recorder.close();
    // Outputs at t = 0, 1, ..., 10
    check(recorder.blocks_written() == 11, std::format("11 output blocks written ({})", recorder.blocks_written()));

    std::ifstream in(path);
    std::string line;
    std::size_t lines = 0;
    while (std::getline(in, line))
        ++lines;
    check(lines == 1 + 11 * sim->size(), "csv has header + one row per particle and output");
    std::filesystem::remove(path);
}

SimulationSetup planetary_setup(IntegratorType integrator)
{
    SimulationSetup setup;
    BodySpec star;
    star.name = "Star";
    star.mass = 1.0;
    setup.bodies.push_back(star);
    for (auto const [a, e] : { std::pair { 1.0, 0.1 }, std::pair { 1.6, 0.05 } })
    {
        BodySpec planet;
        planet.name = std::format("Planet {}", setup.bodies.size());
        planet.mass = 1e-3;
        planet.mode = BodyInitMode::Orbital;
        planet.primary = 0;
        planet.a = a;
        planet.e = e;
        planet.anomaly = a; // spread the planets
        setup.bodies.push_back(planet);
    }
    setup.integrator.type = integrator;
    setup.integrator.dt = 0.01;
    return setup;
}

void backward_integration()
{
    for (auto const& desc : integrator_descriptions)
    {
        if (desc.type == IntegratorType::SEI)
            continue; // needs a shearing sheet: tested in shearing_sheet()
        auto sim = Simulation::create(planetary_setup(desc.type));
        check(sim.has_value(), std::format("{}: builds", desc.label));
        if (!sim)
            continue;
        check(sim->supports_backward() == desc.supports_backward, std::format("{}: capability", desc.label));
        if (!desc.supports_backward)
        {
            check(!sim->set_backward(true) && !sim->integrates_backward(),
                std::format("{}: backward integration is refused", desc.label));
            continue;
        }
        auto const start = std::vector(sim->particles().begin(), sim->particles().end());

        sim->advance_to(2.0, 10s, { .exact = true });
        check(near(sim->time(), 2.0, 1e-12), std::format("{}: forward to t = 2 ({})", desc.label, sim->time()));
        // Forward only: a target behind is already reached, nothing moves.
        auto const before = sim->steps_done();
        check(sim->advance_to(1.0, 10s).reached_target && sim->steps_done() == before,
            std::format("{}: a target behind does not integrate backward", desc.label));

        check(sim->set_backward(true) && sim->integrates_backward(), std::format("{}: set backward", desc.label));
        check(sim->advance_to(0.0, 10s, { .exact = true }).reached_target,
            std::format("{}: backward reaches t = 0", desc.label));
        check(near(sim->time(), 0.0, 1e-12), std::format("{}: back at t = 0 ({})", desc.label, sim->time()));
        check(sim->integrates_backward(), std::format("{}: still backward after an exact finish", desc.label));
        // Back to the initial conditions, up to the integration error.
        double max_error = 0.0;
        for (auto const [p, q] : std::views::zip(start, sim->particles()))
            max_error = std::max({ max_error, std::abs(p.x - q.x), std::abs(p.y - q.y), std::abs(p.z - q.z) });
        check(max_error < 1e-5, std::format("{}: initial positions recovered ({:.2e})", desc.label, max_error));
        check(sim->relative_energy_error() < 1e-5,
            std::format("{}: energy conserved ({:.2e})", desc.label, sim->relative_energy_error()));

        // The direction is not part of the setup.
        check(sim->capture_setup(planetary_setup(desc.type)).integrator.dt > 0.0,
            std::format("{}: captured timestep is positive", desc.label));
    }
}

void mercurius_backward_warning()
{
    auto has_warning = [](Simulation& sim) {
        return std::ranges::any_of(sim.drain_messages(), [](LogMessage const& m) {
            return m.level == LogMessage::Level::Warning && m.text.contains("switching radii");
        });
    };
    // Fresh simulation: the switching radii are first computed while going backward.
    auto sim = Simulation::create(planetary_setup(IntegratorType::Mercurius));
    if (!sim)
        return;
    sim->drain_messages();
    sim->set_backward(true);
    sim->step();
    check(has_warning(*sim), "warning when dcrit is computed backward");
    sim->step(10);
    check(!has_warning(*sim), "no repeated warning while nothing changes");

    // Computed forward first: reversing keeps them, no warning.
    sim = Simulation::create(planetary_setup(IntegratorType::Mercurius));
    if (!sim)
        return;
    sim->step();
    sim->drain_messages();
    sim->set_backward(true);
    sim->advance_to(-1.0, 10s, { .exact = true });
    check(!has_warning(*sim), "no warning when dcrit was computed forward");
    // Particles modified (e.g. removed) while going backward.
    sim->raw().did_modify_particles = 1;
    sim->step();
    check(has_warning(*sim), "warning when particles change while going backward");
}

void csv_recording_backward()
{
    auto const path = temp_path("backward.csv");
    auto sim = Simulation::create(planetary_setup(IntegratorType::IAS15));
    if (!sim)
        return;
    CsvRecorder recorder;
    check(recorder.open(path, 1.0, 0.0).has_value(), "csv opens");
    std::vector<double> times;
    auto run_to = [&](double end) {
        while (true)
        {
            auto const next = recorder.next_output_time();
            if (!next || (sim->integrates_backward() ? *next < end : *next > end))
                break;
            sim->advance_to(*next, 10s, { .exact = true });
            auto const blocks = recorder.blocks_written();
            recorder.record_if_due(*sim);
            if (recorder.blocks_written() != blocks)
                times.push_back(sim->time());
        }
    };
    run_to(3.0);
    sim->set_backward(true);
    recorder.set_backward(true, sim->time());
    check(recorder.next_output_time() && near(*recorder.next_output_time(), 2.0, 1e-12),
        "next output after reversing is t = 2");
    run_to(-2.0);
    recorder.close();
    std::vector<double> const expected { 0.0, 1.0, 2.0, 3.0, 2.0, 1.0, 0.0, -1.0, -2.0 };
    check(times.size() == expected.size(), std::format("{} outputs ({})", expected.size(), times.size()));
    for (auto const [t, e] : std::views::zip(times, expected))
        check(near(t, e, 1e-12), std::format("output at t = {} ({})", e, t));
    std::filesystem::remove(path);
}

} // namespace

void base64_round_trip()
{
    std::string binary;
    for (int i = 0; i < 1000; ++i)
        binary += static_cast<char>(i * 37 % 256);
    for (std::size_t length : { 0, 1, 2, 3, 4, 5, 999, 1000 })
    {
        auto const data = binary.substr(0, length);
        auto const decoded = base64_decode(base64_encode(data));
        check(decoded && *decoded == data, std::format("base64 round trip, {} bytes", length));
    }
    check(base64_encode("foob") == "Zm9vYg==", "base64 reference value");
    check(!base64_decode("Zm9v!"), "invalid character rejected");
    check(!base64_decode("Zm9vYg==Zm9v"), "data after padding rejected");
}

void setup_json_round_trip()
{
    for (auto const& preset : presets())
    {
        auto setup = preset.make();
        if (!setup.bodies.empty())
        {
            // Exercise every field, including the ones presets leave at their default.
            setup.bodies.front().primary = 0;
            setup.bodies.back().anomaly_type = AnomalyType::Mean;
        }
        setup.integrator.ias15_adaptive_mode = Ias15AdaptiveMode::Aarseth85;
        setup.collision_resolution = CollisionResolution::HardSphere;
        setup.chaos = { .megno = true, .seed = 42 };
        auto& i = setup.integrator;
        i.whfast_kernel = WHFastKernel::Lazy;
        i.whfast_corrector2 = true;
        i.whfast_keep_unsynchronized = true;
        i.mercurius_safe_mode = false;
        i.mercurius_switching = MercuriusSwitching::C5;
        i.trace_peri_mode = TracePeriMode::FullIAS15;
        i.trace_peri_switching = TracePeriSwitching::None;
        i.trace_peri_crit_eta = 0.5;
        i.leapfrog_order = 6;
        i.bs_min_dt = 1e-6;
        i.bs_max_dt = 0.25;
        i.saba_type = SabaType::SABACL3;
        i.saba_safe_mode = false;
        i.saba_keep_unsynchronized = true;
        i.eos_phi0 = EosScheme::PLF7_6_4;
        i.eos_phi1 = EosScheme::PMLF6;
        i.eos_n = 5;
        i.eos_safe_mode = false;
        i.janus_order = 10;
        i.janus_scale_pos = 1e-14;
        i.janus_scale_vel = 1e-15;
        setup.opening_angle = 0.3;
        setup.hard_sphere = { .restitution = RestitutionModel::Bridges, .epsilon = 0.25, .bridges_v_c = 2e-3,
            .minimum_velocity = 1e-7 };
        setup.shearing_sheet = { .omega = 2e-4, .omega_z = 3e-4 };
        setup.ring.surface_density = 123.0;
        setup.ring.particle_density = 456.0;
        setup.ring.radius_min = 0.5;
        setup.ring.radius_max = 2.5;
        setup.ring.radius_slope = -2.75;
        setup.ring.thickness = 0.75;
        setup.ring.seed = 99;
        setup.ring.color = { 0.125f, 0.25f, 0.5f };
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

bool same_particles(Simulation const& a, Simulation const& b)
{
    if (a.size() != b.size() || a.time() != b.time())
        return false;
    for (std::size_t i = 0; i < a.size(); ++i)
    {
        auto const& p = a.particles()[i];
        auto const& q = b.particles()[i];
        // Bitwise comparison on purpose: -0.0 != 0.0 and NaN == NaN here.
        auto const bits = [](reb_particle const& x) {
            return std::bit_cast<std::array<std::uint64_t, 8>>(
                std::array { x.x, x.y, x.z, x.vx, x.vy, x.vz, x.m, x.r });
        };
        if (bits(p) != bits(q))
            return false;
    }
    return true;
}

// Saving a project and loading it again must give a simulation that continues
// bit for bit like the original one, for every integrator used by the presets.
void project_round_trip()
{
    auto const path = temp_path("project.rgproj");
    for (auto const& preset : presets())
    {
        auto const setup = preset.make();
        if (setup.bodies.empty() && !setup.ring.enabled)
            continue;
        auto original = Simulation::create(setup);
        check(original.has_value(), "preset builds");
        if (!original)
            continue;
        original->step(50);
        original->set_color(0, { 0.25f, 0.5f, 0.75f });

        Project project;
        project.setup = setup;
        project.setup.title = "edited setup";
        project.applied_setup = setup;
        project.capture(*original);
        project.gui = { { "anything", 42 } };
        auto const saved = save_project(path, project);
        check(saved.has_value(), "project saved");

        std::vector<std::string> notes;
        auto const loaded = load_project(path, notes);
        check(loaded.has_value(), std::format("project loaded: {}", preset.name));
        if (!loaded)
            continue;
        check(notes.empty(), std::format("no warnings: {}", preset.name));
        check(loaded->setup == project.setup && loaded->applied_setup == project.applied_setup, "setups restored");
        check(loaded->gui == project.gui, "gui state restored");
        auto copy = loaded->restore(notes);
        check(copy.has_value(), std::format("simulation restored: {}", preset.name));
        if (!copy)
            continue;
        check(same_particles(*original, *copy), std::format("same state: {}", preset.name));
        check(copy->color_of(0) == Color { 0.25f, 0.5f, 0.75f }, "colors restored");
        check(copy->initial_energy() == original->initial_energy(), "energy reference restored");
        check(copy->relative_energy_error() == original->relative_energy_error(), "same energy error");
        check(copy->raw().collision_resolve == original->raw().collision_resolve, "collision resolution restored");
        check(copy->raw().N_active == original->raw().N_active, "active particles restored");

        original->step(200);
        copy->step(200);
        check(same_particles(*original, *copy), std::format("integration continues bit for bit: {}", preset.name));
    }
    std::filesystem::remove(path);
}

void invalid_projects()
{
    std::vector<std::string> notes;
    check(!project_from_json(nlohmann::json::parse(R"({"hello": 1})"), notes), "foreign JSON rejected");
    auto const bad = nlohmann::json::parse(
        R"({"format": "rebound-gui project", "version": 1, "state": {"rebound": "not base64 !"}})");
    check(!project_from_json(bad, notes), "invalid state rejected");
    auto const bad_enum = nlohmann::json::parse(
        R"({"format": "rebound-gui project", "version": 1, "setup": {"integrator": {"type": "rk4"}}})");
    auto const result = project_from_json(bad_enum, notes);
    check(!result && result.error().find("rk4") != std::string::npos, "unknown integrator reported");
    auto const path = temp_path("not-json.rgproj");
    std::ofstream(path) << "REBOUND Binary File";
    check(!load_project(path, notes), "non JSON file rejected");
    std::filesystem::remove(path);

    // A newer format still loads, with a warning.
    notes.clear();
    auto const newer = nlohmann::json::parse(R"({"format": "rebound-gui project", "version": 99})");
    check(project_from_json(newer, notes).has_value() && notes.size() == 1, "newer format loads with a warning");
}

SimulationSetup boundary_setup(BoundaryCondition type)
{
    SimulationSetup setup;
    setup.integrator.type = IntegratorType::Leapfrog;
    setup.integrator.dt = 1e-3;
    setup.move_to_com = false;
    setup.boundary.type = type;
    setup.boundary.root_size = 10.0;
    setup.boundary.ghost_boxes = { 0, 0, 0 };
    BodySpec a;
    a.position = { 1.0, 0.0, 0.0 };
    a.velocity = { 5.0, 15.1, 26.0 };
    BodySpec b;
    b.position = { -1.0, 0.0, 0.0 };
    b.velocity = { -5.0, -15.1, -26.0 };
    setup.bodies = { a, b };
    return setup;
}

SimulationSetup star_and_planets(std::size_t planets, double spacing)
{
    SimulationSetup setup;
    BodySpec star;
    star.name = "star";
    star.mass = 1.0;
    setup.bodies.push_back(star);
    for (std::size_t i = 0; i < planets; ++i)
    {
        BodySpec planet;
        planet.name = std::format("planet{}", i);
        planet.mode = BodyInitMode::Orbital;
        planet.mass = 1e-3;
        planet.a = std::pow(spacing, static_cast<double>(i));
        planet.e = 0.05;
        planet.anomaly = static_cast<double>(i) * 2.0;
        setup.bodies.push_back(planet);
    }
    setup.chaos.megno = true;
    setup.integrator.dt = 0.05;
    return setup;
}

void megno_indicators()
{
    // A widely spaced pair of planets is quasi-periodic: <Y> -> 2.
    for (auto const type : { IntegratorType::IAS15, IntegratorType::WHFast })
    {
        auto setup = star_and_planets(2, 2.0);
        setup.integrator.type = type;
        auto const label = integrator_description(type).label;
        check(setup.validate().empty(), std::format("{}: MEGNO setup validates", label));
        auto sim = Simulation::create(setup);
        check(sim.has_value(), std::format("{}: MEGNO simulation builds", label));
        if (!sim)
            continue;
        check(sim->computes_megno(), "MEGNO is computed");
        check(!sim->supports_backward() && sim->backward_unsupported_reason().has_value(),
            "no backward integration with MEGNO");
        check(!sim->can_remove_particles(), "particles cannot be removed with variational particles");
        sim->advance_to(2000.0, 60s);
        auto const messages = sim->drain_messages();
        check(std::ranges::none_of(messages, [](LogMessage const& m) { return m.level == LogMessage::Level::Error; }),
            std::format("{}: no REBOUND error", label));
        check(near(sim->megno(), 2.0, 0.1), std::format("{}: quasi-periodic MEGNO {} ~ 2", label, sim->megno()));
        check(std::abs(sim->lyapunov()) < 1e-2, std::format("{}: small Lyapunov exponent {}", label, sim->lyapunov()));
    }

    // Pythagorean three-body problem: strongly chaotic.
    {
        SimulationSetup setup;
        for (auto const [m, x, y] : { std::tuple { 3.0, 1.0, 3.0 }, { 4.0, -2.0, -1.0 }, { 5.0, 1.0, -1.0 } })
        {
            BodySpec body;
            body.mass = m;
            body.position = { x, y, 0.0 };
            setup.bodies.push_back(body);
        }
        setup.chaos.megno = true;
        auto sim = Simulation::create(setup);
        check(sim.has_value(), "Pythagorean problem builds");
        if (sim)
        {
            sim->advance_to(30.0, 60s);
            check(sim->megno() > 4.0, std::format("chaotic MEGNO {} grows", sim->megno()));
            check(sim->lyapunov() > 0.0, std::format("chaotic Lyapunov exponent {} is positive", sim->lyapunov()));
        }
    }

    // Unsupported combinations are rejected before REBOUND reports errors.
    auto const rejected = [](auto modify) {
        auto setup = star_and_planets(1, 2.0);
        modify(setup);
        return !setup.validate().empty();
    };
    check(rejected([](SimulationSetup& s) { s.integrator.type = IntegratorType::Mercurius; }), "MERCURIUS rejected");
    check(rejected([](SimulationSetup& s) { s.integrator.type = IntegratorType::Leapfrog; }), "Leapfrog rejected");
    check(rejected([](SimulationSetup& s) { s.integrator.type = IntegratorType::BS; }), "Bulirsch-Stoer rejected");
    check(rejected([](SimulationSetup& s) {
        s.integrator.type = IntegratorType::WHFast;
        s.integrator.whfast_coordinates = WHFastCoordinates::DemocraticHeliocentric;
    }),
        "WHFast democratic heliocentric rejected");
    check(rejected([](SimulationSetup& s) { s.gravity = GravityMode::Compensated; }), "compensated gravity rejected");
    check(rejected([](SimulationSetup& s) {
        s.collision = CollisionDetection::Direct;
        s.collision_resolution = CollisionResolution::Merge;
    }),
        "merging collisions rejected");
    check(rejected([](SimulationSetup& s) { s.boundary.type = BoundaryCondition::Open; }), "boundaries rejected");
    check(!rejected([](SimulationSetup& s) {
        s.collision = CollisionDetection::Direct;
        s.collision_resolution = CollisionResolution::Halt;
        s.bodies[0].radius = 0.01;
    }),
        "halting collisions accepted");

    // The seed makes the result reproducible, and the state survives a save.
    auto const setup = star_and_planets(3, 1.4);
    auto a = Simulation::create(setup);
    auto b = Simulation::create(setup);
    check(a && b, "MEGNO simulations build");
    if (!a || !b)
        return;
    a->advance_to(50.0, 10s);
    b->advance_to(50.0, 10s);
    check(a->megno() == b->megno(), "same seed, same MEGNO");
    std::vector<std::string> notes;
    auto c = Simulation::deserialize(a->serialize(), setup, notes);
    check(c.has_value() && c->computes_megno(), "MEGNO state deserializes");
    if (!c)
        return;
    // Same number of steps (advance_to's batches depend on the measured wall time).
    a->step(500);
    c->step(500);
    check(same_particles(*a, *c) && a->megno() == c->megno() && a->lyapunov() == c->lyapunov(),
        "deserialized MEGNO continues bit for bit");

    auto const path = temp_path("megno.bin");
    check(a->save_snapshot(path, true).has_value(), "MEGNO snapshot saved");
    auto loaded = Simulation::load_from_file(path);
    check(loaded && loaded->setup.chaos.megno && loaded->simulation.computes_megno(), "MEGNO detected in REBOUND file");
    std::filesystem::remove(path);

    auto const python = export_python(setup, {});
    auto const c_code = export_c(setup, {});
    check(python.contains("sim.init_megno(seed=0)"), "Python export initializes MEGNO");
    check(c_code.contains("reb_simulation_init_megno_seed(r, 0);"), "C export initializes MEGNO");
}

void integrator_options()
{
    auto const no_errors = [](Simulation& sim) {
        auto const messages = sim.drain_messages();
        return std::ranges::none_of(messages, [](LogMessage const& m) { return m.level == LogMessage::Level::Error; });
    };
    auto make = [](auto modify) {
        auto setup = star_and_planets(3, 1.6);
        setup.chaos.megno = false;
        modify(setup.integrator);
        check(setup.validate().empty(), "options validate");
        return std::pair { setup, Simulation::create(setup) };
    };

    // Every option reaches REBOUND, survives a REBOUND file, and integrates.
    auto const path = temp_path("integrator_options.bin");
    {
        auto [setup, sim] = make([](IntegratorSettings& i) {
            i.type = IntegratorType::WHFast;
            i.whfast_kernel = WHFastKernel::ModifiedKick;
            i.whfast_corrector = 5;
            i.whfast_corrector2 = true;
            i.whfast_safe_mode = false;
            i.whfast_keep_unsynchronized = true;
        });
        check(sim.has_value(), "WHFast with options builds");
        if (sim)
        {
            auto const* whfast = static_cast<reb_integrator_whfast_state const*>(sim->raw().integrator.state);
            check(whfast->kernel == 1 && whfast->corrector2 == 1 && whfast->keep_unsynchronized == 1,
                "WHFast options applied");
            sim->step(100);
            check(no_errors(*sim), "WHFast with options integrates");
            check(sim->save_snapshot(path, true).has_value(), "WHFast snapshot saved");
            auto const loaded = Simulation::load_from_file(path);
            check(loaded && loaded->setup.integrator == setup.integrator, "WHFast options read from file");
        }
    }
    {
        auto [setup, sim] = make([](IntegratorSettings& i) {
            i.type = IntegratorType::Mercurius;
            i.dt = 0.01;
            i.mercurius_safe_mode = false;
            i.mercurius_switching = MercuriusSwitching::Infinity;
        });
        check(sim.has_value(), "MERCURIUS with options builds");
        if (sim)
        {
            auto const* mercurius = static_cast<reb_integrator_mercurius_state const*>(sim->raw().integrator.state);
            check(mercurius->safe_mode == 0 && mercurius->L == reb_integrator_mercurius_L_infinity,
                "MERCURIUS options applied");
            sim->step(100);
            check(no_errors(*sim), "MERCURIUS with options integrates");
            // Function pointers are not in REBOUND's binary format: restored from the setup.
            std::vector<std::string> notes;
            auto const copy = Simulation::deserialize(sim->serialize(), setup, notes);
            check(copy && static_cast<reb_integrator_mercurius_state const*>(copy->raw().integrator.state)->L
                    == reb_integrator_mercurius_L_infinity,
                "MERCURIUS switching function restored");
            check(sim->save_snapshot(path, true).has_value(), "MERCURIUS snapshot saved");
            auto const loaded = Simulation::load_from_file(path);
            check(loaded && !loaded->setup.integrator.mercurius_safe_mode
                    && loaded->setup.integrator.mercurius_switching == MercuriusSwitching::Mercury
                    && std::ranges::any_of(loaded->notes, [](auto const& n) { return n.contains("switching"); }),
                "MERCURIUS options read from file, switching function reported");
        }
    }
    {
        auto [setup, sim] = make([](IntegratorSettings& i) {
            i.type = IntegratorType::TRACE;
            i.dt = 0.01;
            i.trace_peri_mode = TracePeriMode::PartialBS;
            i.trace_peri_switching = TracePeriSwitching::None;
            i.trace_peri_crit_eta = 0.5;
        });
        check(sim.has_value(), "TRACE with options builds");
        if (sim)
        {
            auto const* trace = static_cast<reb_integrator_trace_state const*>(sim->raw().integrator.state);
            check(trace->peri_mode == 0 && trace->peri_crit_eta == 0.5
                    && trace->S_peri == reb_integrator_trace_switch_peri_none,
                "TRACE options applied");
            sim->step(100);
            check(no_errors(*sim), "TRACE with options integrates");
            std::vector<std::string> notes;
            auto const copy = Simulation::deserialize(sim->serialize(), setup, notes);
            check(copy && static_cast<reb_integrator_trace_state const*>(copy->raw().integrator.state)->S_peri
                    == reb_integrator_trace_switch_peri_none,
                "TRACE pericenter switching restored");
        }
    }
    for (auto const order : leapfrog_orders)
    {
        auto [setup, sim] = make([order](IntegratorSettings& i) {
            i.type = IntegratorType::Leapfrog;
            i.dt = 0.01;
            i.leapfrog_order = order;
        });
        check(sim.has_value(), "Leapfrog builds");
        if (!sim)
            continue;
        sim->advance_to(10.0, 10s);
        check(no_errors(*sim), std::format("Leapfrog order {} integrates", order));
        // Higher orders conserve energy better at the same timestep.
        std::println("    leapfrog order {}: |dE/E0| = {:.3e}", order, sim->relative_energy_error());
        if (order == 8)
            check(sim->relative_energy_error() < 1e-10, "8th order leapfrog is accurate");
    }
    {
        auto [setup, sim] = make([](IntegratorSettings& i) {
            i.type = IntegratorType::BS;
            i.dt = 0.01;
            i.bs_max_dt = 0.02;
        });
        check(sim.has_value(), "BS with options builds");
        if (sim)
        {
            sim->step(50);
            check(no_errors(*sim), "BS with options integrates");
            check(std::abs(sim->raw().dt) <= 0.02, "BS maximum timestep respected");
            check(sim->save_snapshot(path, true).has_value(), "BS snapshot saved");
            auto const loaded = Simulation::load_from_file(path);
            check(loaded && loaded->setup.integrator.bs_max_dt == 0.02, "BS options read from file");
        }
    }
    std::filesystem::remove(path);

    // keep_unsynchronized: outputs (synchronizations after each batch) do not
    // change the integration.
    {
        auto keep = [](IntegratorSettings& i) {
            i.type = IntegratorType::WHFast;
            i.whfast_safe_mode = false;
            i.whfast_keep_unsynchronized = true;
            i.whfast_corrector = 11;
        };
        auto [setup_a, a] = make(keep);
        auto [setup_b, b] = make(keep);
        check(a && b, "keep unsynchronized builds");
        if (a && b)
        {
            a->step(1000);
            for (int k = 0; k < 100; ++k)
                b->step(10);
            check(same_particles(*a, *b), "keep unsynchronized: bit-wise identical with frequent outputs");

            // Going backward needs a real synchronization first.
            auto [setup_c, c] = make(keep);
            auto const initial = std::vector(c->particles().begin(), c->particles().end());
            c->step(500);
            check(c->set_backward(true), "keep unsynchronized can integrate backward");
            c->step(500);
            double max_error = 0.0;
            for (auto const [p, q] : std::views::zip(initial, c->particles()))
                max_error = std::max({ max_error, std::abs(p.x - q.x), std::abs(p.y - q.y), std::abs(p.vx - q.vx) });
            check(max_error < 1e-9, std::format("forward then backward returns to the start ({:.2e})", max_error));
            check(no_errors(*c), "no REBOUND error going backward");
        }
    }

    // Combinations REBOUND rejects are reported by the setup validation.
    auto const rejected = [](auto modify) {
        auto setup = star_and_planets(1, 2.0);
        modify(setup);
        return !setup.validate().empty();
    };
    check(rejected([](SimulationSetup& s) {
        s.chaos.megno = false;
        s.integrator.type = IntegratorType::WHFast;
        s.integrator.whfast_kernel = WHFastKernel::Composition;
        s.integrator.whfast_coordinates = WHFastCoordinates::DemocraticHeliocentric;
    }),
        "non-default kernel needs Jacobi coordinates");
    check(rejected([](SimulationSetup& s) {
        s.chaos.megno = false;
        s.integrator.type = IntegratorType::WHFast;
        s.integrator.whfast_keep_unsynchronized = true;
    }),
        "keep unsynchronized needs safe mode off");
    check(rejected([](SimulationSetup& s) {
        s.integrator.type = IntegratorType::WHFast;
        s.integrator.whfast_corrector2 = true;
    }),
        "MEGNO rejects the second corrector");
    check(rejected([](SimulationSetup& s) {
        s.chaos.megno = false;
        s.integrator.type = IntegratorType::Leapfrog;
        s.integrator.leapfrog_order = 3;
    }),
        "unsupported leapfrog order rejected");
    check(rejected([](SimulationSetup& s) {
        s.chaos.megno = false;
        s.integrator.type = IntegratorType::BS;
        s.integrator.bs_min_dt = 1.0;
        s.integrator.bs_max_dt = 0.1;
    }),
        "BS minimum timestep above maximum rejected");
    check(rejected([](SimulationSetup& s) {
        s.chaos.megno = false;
        s.integrator.type = IntegratorType::TRACE;
        s.integrator.trace_peri_crit_eta = 0.0;
    }),
        "TRACE eta must be positive");

    // Code export.
    auto setup = star_and_planets(2, 1.6);
    setup.chaos.megno = false;
    setup.integrator.type = IntegratorType::Mercurius;
    setup.integrator.mercurius_switching = MercuriusSwitching::C4;
    check(export_c(setup).contains("mercurius->L = reb_integrator_mercurius_L_C4;"), "C exports the switching function");
    check(export_python(setup).contains("rebound.clibrebound.reb_integrator_mercurius_L_C4"),
        "Python exports the switching function");
    setup.integrator.type = IntegratorType::TRACE;
    setup.integrator.trace_peri_switching = TracePeriSwitching::None;
    setup.integrator.trace_peri_mode = TracePeriMode::FullIAS15;
    auto const c_trace = export_c(setup);
    check(c_trace.contains("trace->S_peri = reb_integrator_trace_switch_peri_none;")
            && c_trace.contains("trace->peri_mode = REB_INTEGRATOR_TRACE_PERIMODE_FULL_IAS15;"),
        "C exports TRACE options");
    check(export_python(setup).contains("sim.integrator.peri_mode = \"full_ias15\""), "Python exports TRACE options");
    setup.integrator.type = IntegratorType::Leapfrog;
    setup.integrator.leapfrog_order = 8;
    check(export_python(setup).contains("sim.integrator.order = 8") && export_c(setup).contains("leapfrog->order = 8;"),
        "leapfrog order exported");
}

void additional_integrators()
{
    auto const no_problem = [](Simulation& sim) {
        auto const messages = sim.drain_messages();
        for (auto const& m : messages)
            std::println("    REBOUND: {}", m.text);
        return messages.empty();
    };
    auto make = [](auto modify) {
        auto setup = star_and_planets(3, 1.6);
        setup.chaos.megno = false;
        setup.integrator.dt = 0.02;
        modify(setup.integrator);
        auto const issues = setup.validate();
        check(issues.empty(), std::format("validates: {}", issues.empty() ? "" : issues.front()));
        return std::pair { setup, Simulation::create(setup) };
    };
    auto const path = temp_path("additional_integrators.bin");
    auto energy_error = [&](auto modify, std::string_view label) {
        auto [setup, sim] = make(modify);
        check(sim.has_value(), std::format("{} builds: {}", label, sim ? "" : sim.error()));
        if (!sim)
            return 1.0;
        sim->advance_to(200.0, 30s);
        check(no_problem(*sim), std::format("{}: no REBOUND message", label));
        check(sim->save_snapshot(path, true).has_value(), "snapshot saved");
        auto const loaded = Simulation::load_from_file(path);
        check(loaded && loaded->setup.integrator == setup.integrator, std::format("{}: options read from file", label));
        double const error = sim->relative_energy_error();
        std::println("    {:<28} |dE/E0| = {:.2e}", label, error);
        return error;
    };

    double worst = 0.0;
    for (auto const& info : saba_types)
    {
        double const error = energy_error([&](IntegratorSettings& i) {
            i.type = IntegratorType::SABA;
            i.saba_type = info.type;
        }, info.label);
        worst = std::max(worst, error);
    }
    check(worst < 1e-4, "every SABA method conserves energy");
    double const wh = energy_error([](IntegratorSettings& i) {
        i.type = IntegratorType::SABA;
        i.saba_type = SabaType::SABA1;
    }, "SABA1");
    double const high = energy_error([](IntegratorSettings& i) {
        i.type = IntegratorType::SABA;
        i.saba_type = SabaType::SABA10_6_4;
    }, "SABA(10,6,4)");
    check(high < wh / 10.0, "SABA(10,6,4) is more accurate than SABA1 at the same timestep");

    for (auto const [scheme, label] : std::views::zip(
             std::array { EosScheme::LF, EosScheme::LF4, EosScheme::LF8_6_4, EosScheme::PLF7_6_4, EosScheme::PMLF6 },
             std::array { "EOS LF/LF", "EOS LF4/LF4", "EOS LF8_6_4/LF8_6_4", "EOS PLF7_6_4/PLF7_6_4",
                 "EOS PMLF6/PMLF6" }))
    {
        double const error = energy_error([scheme](IntegratorSettings& i) {
            i.type = IntegratorType::EOS;
            i.eos_phi0 = scheme;
            i.eos_phi1 = scheme;
            i.eos_n = 4;
        }, label);
        check(error < 1e-3, std::format("{} conserves energy", label));
    }
    for (auto const order : janus_orders)
    {
        double const error = energy_error([order](IntegratorSettings& i) {
            i.type = IntegratorType::JANUS;
            i.janus_order = order;
        }, std::format("JANUS order {}", order));
        check(error < 1e-3, "JANUS conserves energy");
    }
    std::filesystem::remove(path);

    // JANUS is bit-wise time-reversible.
    {
        auto [setup, sim] = make([](IntegratorSettings& i) { i.type = IntegratorType::JANUS; });
        if (sim)
        {
            sim->step(10);
            auto const start = std::vector(sim->particles().begin(), sim->particles().end());
            double const t0 = sim->time();
            sim->step(1000);
            check(sim->set_backward(true), "JANUS integrates backward");
            sim->step(1000);
            // The time is a floating point sum of the timesteps (not part of
            // JANUS's integer state): equal up to rounding.
            check(near(sim->time(), t0, 1e-12), "JANUS back to the earlier time");
            bool identical = true;
            for (auto const [p, q] : std::views::zip(start, sim->particles()))
                identical = identical && p.x == q.x && p.y == q.y && p.z == q.z && p.vx == q.vx && p.vy == q.vy;
            check(identical, "JANUS returns bit for bit to its earlier state");
        }
    }

    // JANUS's integer grid must hold the coordinates.
    {
        auto setup = star_and_planets(1, 2.0);
        setup.chaos.megno = false;
        setup.units = UnitSystem::SI;
        setup.g = 6.674e-11;
        setup.bodies[0].mass = 2e30;
        setup.bodies[1].mass = 6e24;
        setup.bodies[1].a = 1.5e11;
        setup.integrator.type = IntegratorType::JANUS;
        setup.integrator.dt = 3600.0;
        auto const sim = Simulation::create(setup);
        check(!sim && sim.error().contains("position scale of at least"), "JANUS reports positions off its grid");
        setup.integrator.janus_scale_pos = 1e-5;
        setup.integrator.janus_scale_vel = 1e-12;
        check(Simulation::create(setup).has_value(), "JANUS works with scales adapted to SI units");
    }

    // SABA with keep_unsynchronized: outputs do not change the integration.
    {
        auto keep = [](IntegratorSettings& i) {
            i.type = IntegratorType::SABA;
            i.saba_type = SabaType::SABACM4;
            i.saba_safe_mode = false;
            i.saba_keep_unsynchronized = true;
        };
        auto [setup_a, a] = make(keep);
        auto [setup_b, b] = make(keep);
        if (a && b)
        {
            a->step(1000);
            for (int k = 0; k < 100; ++k)
                b->step(10);
            check(same_particles(*a, *b), "SABA keep unsynchronized: bit-wise identical with frequent outputs");
        }
    }

    // Combinations that cannot work are rejected.
    auto const rejected = [](auto modify) {
        auto setup = star_and_planets(1, 2.0);
        setup.chaos.megno = false;
        modify(setup);
        return !setup.validate().empty();
    };
    check(rejected([](SimulationSetup& s) {
        s.integrator.type = IntegratorType::SABA;
        s.boundary.type = BoundaryCondition::Periodic;
    }),
        "SABA rejects periodic boundaries");
    check(rejected([](SimulationSetup& s) {
        s.integrator.type = IntegratorType::JANUS;
        s.collision = CollisionDetection::Direct;
        s.collision_resolution = CollisionResolution::HardSphere;
        s.bodies[0].radius = 0.01;
    }),
        "JANUS rejects hard sphere collisions");
    check(rejected([](SimulationSetup& s) {
        s.integrator.type = IntegratorType::SABA;
        s.integrator.saba_keep_unsynchronized = true;
    }),
        "SABA keep unsynchronized needs safe mode off");
    check(rejected([](SimulationSetup& s) {
        s.integrator.type = IntegratorType::JANUS;
        s.integrator.janus_order = 3;
    }),
        "unsupported JANUS order rejected");
    check(rejected([](SimulationSetup& s) {
        s.integrator.type = IntegratorType::EOS;
        s.chaos.megno = true;
    }),
        "MEGNO rejected with EOS");

    // Code export.
    auto setup = star_and_planets(2, 1.6);
    setup.chaos.megno = false;
    setup.integrator.type = IntegratorType::SABA;
    setup.integrator.saba_type = SabaType::SABAH8_6_4;
    check(export_python(setup).contains("sim.integrator.type = \"H_8_6_4\"")
            && export_c(setup).contains("saba->type = REB_INTEGRATOR_SABA_TYPE_H_8_6_4;"),
        "SABA method exported");
    setup.integrator.type = IntegratorType::EOS;
    setup.integrator.eos_phi0 = EosScheme::PLF7_6_4;
    check(export_python(setup).contains("sim.integrator.phi0 = \"PLF7_6_4\"")
            && export_c(setup).contains("eos->phi0 = REB_INTEGRATOR_EOS_TYPE_PLF7_6_4;"),
        "EOS schemes exported");
    setup.integrator.type = IntegratorType::JANUS;
    setup.integrator.janus_order = 8;
    check(export_python(setup).contains("sim.integrator.order = 8") && export_c(setup).contains("janus->order = 8;"),
        "JANUS order exported");
}

void boundary_conditions()
{
    // Same scenario as REBOUND's test_boundary.py (massless particles).
    auto periodic = Simulation::create(boundary_setup(BoundaryCondition::Periodic));
    check(periodic.has_value(), "periodic simulation builds");
    if (periodic)
    {
        periodic->advance_to(1.0, 10s, { .exact = true });
        auto const p = periodic->particles();
        check(periodic->size() == 2, "periodic boundary keeps particles");
        check(near(p[0].x, -4.0, 1e-9) && near(p[0].y, -4.9, 1e-9) && near(p[0].z, -4.0, 1e-9),
            "periodic boundary wraps positions");
        auto const size = periodic->box_size();
        check(size && (*size)[0] == 10.0, "box size reported");
    }

    auto open = Simulation::create(boundary_setup(BoundaryCondition::Open));
    check(open.has_value(), "open simulation builds");
    if (open)
    {
        open->advance_to(1.0, 10s, { .exact = true });
        check(open->size() == 0, "open boundary removes escaping particles");
    }

    check(!Simulation::create(boundary_setup(BoundaryCondition::None)).value().box_size(), "no box without boundary");

    auto outside = boundary_setup(BoundaryCondition::Open);
    outside.bodies[0].position = { 6.0, 0.0, 0.0 };
    auto const rejected = Simulation::create(outside);
    check(!rejected && rejected.error().find("outside") != std::string::npos, "body outside the box rejected");

    auto bad = boundary_setup(BoundaryCondition::Periodic);
    bad.integrator.type = IntegratorType::WHFast;
    bad.boundary.root_size = 0.0;
    bad.boundary.root_boxes = { 1, 0, 1 };
    bad.boundary.ghost_boxes = { -1, 0, 0 };
    check(bad.validate().size() == 4, "invalid boundary settings reported");

    auto setup = boundary_setup(BoundaryCondition::Periodic);
    setup.boundary.root_boxes = { 2, 3, 1 };
    setup.boundary.ghost_boxes = { 1, 2, 0 };
    nlohmann::json const j = setup;
    check(nlohmann::json::parse(j.dump()).get<SimulationSetup>() == setup, "boundary JSON round trip");

    auto const python = export_python(setup);
    check(python.find("sim.boundary = \"periodic\"") != std::string::npos
            && python.find("sim.N_root_x, sim.N_root_y, sim.N_root_z = 2, 3, 1") != std::string::npos
            && python.find("sim.N_ghost_x, sim.N_ghost_y, sim.N_ghost_z = 1, 2, 0") != std::string::npos,
        "boundary exported to Python");
    auto const c = export_c(setup);
    check(c.find("r->boundary = REB_BOUNDARY_PERIODIC;") != std::string::npos, "boundary exported to C");

    // The box is part of REBOUND's binary format.
    std::vector<std::string> notes;
    auto const copy = Simulation::deserialize(periodic->serialize(), setup, notes);
    check(copy && copy->is_periodic() && copy->box_size() == periodic->box_size(), "boundary survives serialization");
}

void shearing_sheet()
{
    auto const preset = std::ranges::find(presets(), std::string_view("Saturn's rings (shearing sheet)"), &Preset::name);
    check(preset != presets().end(), "Saturn's rings preset exists");
    if (preset == presets().end())
        return;
    auto const setup = preset->make();
    auto const issues = setup.validate();
    check(issues.empty(), std::format("preset validates: {}", issues.empty() ? "" : issues.front()));

    // Restitution laws.
    HardSphereSettings hs;
    check(coefficient_of_restitution(hs, 1.0) == 1.0, "elastic restitution");
    hs.restitution = RestitutionModel::Constant;
    hs.epsilon = 0.3;
    check(coefficient_of_restitution(hs, 1.0) == 0.3, "constant restitution");
    hs.restitution = RestitutionModel::Bridges;
    check(coefficient_of_restitution(hs, 0.0) == 1.0 && coefficient_of_restitution(hs, 1e-6) == 1.0,
        "Bridges law is elastic at low velocity");
    // REBOUND's example: 0.32 (100 v)^-0.234 with v in m/s.
    check(near(coefficient_of_restitution(hs, 0.01), 0.32 * std::pow(1.0, -0.234), 1e-3)
            && near(coefficient_of_restitution(hs, -0.05), 0.32 * std::pow(5.0, -0.234), 1e-3),
        "Bridges law matches REBOUND's example");

    auto sim = Simulation::create(setup);
    check(sim.has_value(), std::format("ring patch builds: {}", sim ? "" : sim.error()));
    if (!sim)
        return;
    auto const size = setup.boundary.box_size();
    double const expected = setup.ring.expected_count(size[0] * size[1]);
    std::println("    {} ring particles (expected about {:.0f})", sim->size(), expected);
    check(std::abs(static_cast<double>(sim->size()) - expected) < 0.2 * expected, "particle count close to the estimate");
    double mass = 0.0;
    for (auto const& p : sim->particles())
        mass += p.m;
    check(mass >= setup.ring.surface_density * size[0] * size[1], "surface density reached");
    auto const& r = sim->raw();
    check(sim->is_shearing_sheet() && sim->is_periodic() && r.boundary == reb_simulation::REB_BOUNDARY_SHEAR,
        "shear boundary");
    check(r.OMEGA == setup.shearing_sheet.omega && r.gravity == reb_simulation::REB_GRAVITY_TREE
            && r.collision == reb_simulation::REB_COLLISION_TREE,
        "OMEGA, tree gravity and tree collisions set");
    check(r.coefficient_of_restitution != nullptr && r.minimum_collision_velocity > 0.0, "restitution law set");
    check(sim->name_of(0) == "ring0" && sim->color_of(0) == setup.ring.color, "ring particles named and colored");

    // Same seed, same particles; another seed, other particles.
    auto again = Simulation::create(setup);
    check(again && same_particles(*sim, *again), "ring patch is reproducible");
    auto other_seed = setup;
    other_seed.ring.seed = 2;
    auto other = Simulation::create(other_seed);
    check(other && !same_particles(*sim, *other), "the seed changes the ring patch");

    auto const before = sim->sheet_statistics();
    check(before.optical_depth > 0.0 && near(before.rms_height, setup.ring.thickness, 0.15)
            && before.velocity_dispersion < 1e-9,
        "statistics of the initial patch (cold, on the shear flow)");
    sim->step(300); // 0.3 orbit: collisions happen
    auto const messages = sim->drain_messages();
    for (auto const& m : messages)
        std::println("    REBOUND: {}", m.text);
    check(messages.empty() && !sim->has_stopped(), "integrates without REBOUND messages");
    auto const after = sim->sheet_statistics();
    std::println("    after 0.3 orbit: dispersion {:.3g} m/s, rms z {:.3g} m, tau {:.3g}", after.velocity_dispersion,
        after.rms_height, after.optical_depth);
    check(std::isfinite(after.velocity_dispersion) && after.velocity_dispersion > 0.0, "self-gravity heats the ring");
    auto const box = sim->box_size();
    check(std::ranges::all_of(sim->particles(), [&](reb_particle const& p) {
        return std::abs(p.x) <= (*box)[0] / 2.0 && std::abs(p.y) <= (*box)[1] / 2.0;
    }), "particles stay in the box");

    // The restitution law is a function pointer: it is restored after deserialization.
    std::vector<std::string> notes;
    auto copy = Simulation::deserialize(sim->serialize(), setup, notes);
    check(copy && copy->raw().coefficient_of_restitution != nullptr, "restitution restored after deserialization");
    if (copy)
    {
        sim->step(100);
        copy->step(100);
        check(same_particles(*sim, *copy), "deserialized sheet continues bit for bit");
    }

    // REBOUND binary files keep the shearing sheet.
    auto const path = temp_path("sheet.bin");
    check(sim->save_snapshot(path, true).has_value(), "sheet snapshot saved");
    auto const loaded = Simulation::load_from_file(path);
    check(loaded.has_value(), std::format("sheet snapshot loads: {}", loaded ? "" : loaded.error()));
    if (loaded)
    {
        auto const& s = loaded->setup;
        check(s.integrator.type == IntegratorType::SEI && s.boundary.type == BoundaryCondition::Shear
                && s.shearing_sheet.omega == setup.shearing_sheet.omega && s.gravity == GravityMode::Tree
                && near(s.opening_angle, setup.opening_angle, 1e-12) && s.collision == CollisionDetection::Tree
                && s.collision_resolution == CollisionResolution::HardSphere,
            "shearing sheet read from file");
        auto const load_issues = s.validate();
        check(load_issues.empty() || !s.ring.enabled, "loaded setup does not regenerate the ring");
    }
    std::filesystem::remove(path);

    // SEI is time reversible. Without collisions (irreversible) and without
    // self-gravity (overlapping particles would make it chaotic).
    auto reversible = setup;
    reversible.collision = CollisionDetection::None;
    reversible.g = 1e-30;
    if (auto rev = Simulation::create(reversible))
    {
        auto const start = std::vector(rev->particles().begin(), rev->particles().end());
        check(rev->supports_backward(), "SEI supports backward integration");
        rev->step(200);
        check(rev->set_backward(true), "SEI set backward");
        rev->step(200);
        double max_error = 0.0;
        for (auto const [p, q] : std::views::zip(start, rev->particles()))
            max_error = std::max({ max_error, std::abs(p.x - q.x), std::abs(p.y - q.y), std::abs(p.z - q.z) });
        std::println("    SEI forward and back: max position error {:.2e} m", max_error);
        check(near(rev->time(), 0.0, 1e-6) && max_error < 1e-6, "SEI integrates back to the initial conditions");
    }
    else
    {
        check(false, std::format("sheet without collisions builds: {}", rev.error()));
    }

    // Validation.
    auto invalid = [&](auto modify, std::string_view what) {
        auto bad = setup;
        modify(bad);
        check(!bad.validate().empty(), what);
    };
    invalid([](SimulationSetup& s) { s.integrator.type = IntegratorType::IAS15; }, "shear needs SEI");
    invalid([](SimulationSetup& s) { s.shearing_sheet.omega = 0.0; }, "OMEGA must be positive");
    invalid([](SimulationSetup& s) { s.move_to_com = true; }, "no move to COM in the sheet");
    invalid([](SimulationSetup& s) {
        s.boundary.type = BoundaryCondition::None;
        s.integrator.type = IntegratorType::IAS15;
    }, "tree and ring need a box");
    invalid([](SimulationSetup& s) {
        s.boundary.type = BoundaryCondition::Periodic;
        s.integrator.type = IntegratorType::WHFast;
    }, "tree gravity needs a compatible integrator");
    invalid([](SimulationSetup& s) { s.opening_angle = 0.0; }, "opening angle must be positive");
    invalid([](SimulationSetup& s) { s.ring.surface_density = 1e6; }, "too many ring particles");
    invalid([](SimulationSetup& s) { s.ring.thickness = 10.0; }, "ring too thick for the box");
    invalid([](SimulationSetup& s) { s.ring.radius_max = 0.5; }, "ring radii ordered");
    invalid([](SimulationSetup& s) {
        s.hard_sphere.restitution = RestitutionModel::Constant;
        s.hard_sphere.epsilon = 1.5;
    }, "coefficient of restitution at most 1");

    // Code export.
    auto const python = export_python(setup);
    for (auto const needle : { "sim.integrator = \"sei\"", "sim.boundary = \"shear\"", "sim.gravity = \"tree\"",
             "sim.collision = \"tree\"", "sim.OMEGA = 0.00013143527", "sim.coefficient_of_restitution = ",
             "sim.minimum_collision_velocity = ", "sim.rand_seed = 1", "reb_random_powerlaw",
             "sim.N_ghost_x, sim.N_ghost_y, sim.N_ghost_z = 2, 2, 0" })
        check(python.find(needle) != std::string::npos, std::format("python export contains {}", needle));
    auto const c = export_c(setup);
    for (auto const needle : { "reb_simulation_set_integrator(r, \"sei\");", "r->boundary = REB_BOUNDARY_SHEAR;",
             "r->gravity = REB_GRAVITY_TREE;", "r->collision = REB_COLLISION_TREE;", "r->OMEGA = 0.00013143527;",
             "r->coefficient_of_restitution = coefficient_of_restitution;", "r->rand_seed = 1;",
             "r->N_ghost_x = 2; r->N_ghost_y = 2; r->N_ghost_z = 0;" })
        check(c.find(needle) != std::string::npos, std::format("C export contains {}", needle));
}

int run_tests()
{
    std::vector<std::pair<std::string_view, std::function<void()>>> const tests {
        { "all presets build", all_presets_build },
        { "orbital elements round trip", orbital_elements_round_trip },
        { "figure-eight conserves energy", figure_eight_conserves_energy },
        { "validation catches errors", validation_catches_errors },
        { "active particles", active_particles },
        { "code export", code_export },
        { "save and load", save_and_load },
        { "csv recording", csv_recording },
        { "backward integration", backward_integration },
        { "csv recording backward", csv_recording_backward },
        { "MERCURIUS backward warning", mercurius_backward_warning },
        { "base64", base64_round_trip },
        { "setup JSON round trip", setup_json_round_trip },
        { "project round trip", project_round_trip },
        { "invalid projects", invalid_projects },
        { "boundary conditions", boundary_conditions },
        { "MEGNO and Lyapunov exponent", megno_indicators },
        { "integrator options", integrator_options },
        { "SABA, EOS and JANUS", additional_integrators },
        { "shearing sheet and rings", shearing_sheet },
    };
    for (auto const& [name, test] : tests)
    {
        std::println("[ RUN  ] {}", name);
        int const before = failures;
        try
        {
            test();
        }
        catch (std::exception const& e)
        {
            std::println("    unexpected exception: {}", e.what());
            ++failures;
        }
        catch (...)
        {
            std::println("    unexpected unknown exception");
            ++failures;
        }
        std::println("[ {} ] {}", failures == before ? " OK " : "FAIL", name);
    }
    std::println("{} failure(s)", failures);
    return failures == 0 ? 0 : 1;
}

int main()
{
    try
    {
        return run_tests();
    }
    catch (...)
    {
        std::fputs("unexpected exception outside of a test\n", stderr);
    }
    return 1;
}

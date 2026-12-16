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

#include "core/Rebound.hpp"
#include "core/SimulationSetup.hpp"

#include <array>
#include <chrono>
#include <cstdint>
#include <expected>
#include <filesystem>
#include <functional>
#include <limits>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace rgui
{

struct LogMessage
{
    enum class Level
    {
        Info,
        Warning,
        Error,
    };
    Level level = Level::Info;
    std::string text;
    int repeat = 1; // identical consecutive messages are merged
};

class Simulation;

struct AdvanceOptions
{
    // Shorten the last step to land exactly on the target (use it for
    // outputs only: changing the timestep breaks symplecticity).
    // Otherwise the integration may overshoot the target by up to one step.
    bool exact = false;
    // Return control to `afterBatch` after at most `maxBatchSpan` of simulated
    // time (but never less than one step), e.g. to sample trails. `afterBatch`
    // returns the maximum span of the next batch.
    double max_batch_span = std::numeric_limits<double>::infinity();
    std::function<double(Simulation const&)> after_batch;
};

// Owns a reb_simulation and adds what the GUI needs around it: building from a
// SimulationSetup, time-budgeted integration, conservation diagnostics,
// display colors and REBOUND message collection.
class Simulation
{
public:
    // Build a simulation from the initial conditions described in `setup`.
    static std::expected<Simulation, std::string> create(SimulationSetup const& setup);

    struct Loaded;
    // Load the last snapshot of a REBOUND binary file / Simulationarchive.
    static std::expected<Loaded, std::string> load_from_file(std::filesystem::path const& path);

    // Exact state in REBOUND's binary format: time, particles, integrator
    // internals... Integrating a deserialized copy gives bit-identical results.
    std::string serialize() const;
    // Inverse of serialize(). Function pointers are not part of the binary
    // format: the collision resolution is restored from `setup`, colors too
    // (by name). Non fatal problems are appended to `notes`.
    static std::expected<Simulation, std::string> deserialize(std::string_view data, SimulationSetup const& setup,
        std::vector<std::string>& notes);

    Simulation(Simulation&&) noexcept = default;
    Simulation& operator=(Simulation&&) noexcept = default;
    ~Simulation() = default;

    reb_simulation& raw() { return *m_sim; }
    reb_simulation const& raw() const { return *m_sim; }

    double time() const { return m_sim->t; }
    std::uint64_t steps_done() const { return m_sim->steps_done; }
    std::span<reb_particle const> particles() const { return { m_sim->particles, m_sim->N }; }
    std::size_t size() const { return m_sim->N; }
    // Size of the simulation box (centered on the origin), if there is a boundary.
    std::optional<std::array<double, 3>> box_size() const;
    // Whether particles leaving the box re-enter on the other side.
    bool is_periodic() const
    {
        return m_sim->boundary == reb_simulation::REB_BOUNDARY_PERIODIC
            || m_sim->boundary == reb_simulation::REB_BOUNDARY_SHEAR;
    }
    // Local rotating frame of a planetary ring (SEI or shear boundary): orbits
    // around a central body are meaningless.
    bool is_shearing_sheet() const
    {
        return m_sim->boundary == reb_simulation::REB_BOUNDARY_SHEAR || current_integrator() == IntegratorType::SEI;
    }

    struct AdvanceResult
    {
        bool reached_target = false;
        std::uint64_t steps = 0;
    };

    // Integrate towards `targetTime` in the current direction (see
    // set_backward()) but return early once `wallBudget` is used up so the GUI
    // stays responsive. Particles are synchronized after each batch of steps.
    // A target behind the current time counts as reached.
    AdvanceResult advance_to(double target_time, std::chrono::duration<double> wall_budget,
        AdvanceOptions const& options = {});
    // Steps in the current direction (see set_backward()).
    void step(std::size_t count = 1);

    IntegratorType current_integrator() const;
    // Why the simulation cannot integrate backward in time (integrator, MEGNO),
    // or nothing if it can.
    std::optional<std::string> backward_unsupported_reason() const;
    bool supports_backward() const;
    // Direction of time: the sign of REBOUND's timestep.
    bool integrates_backward() const { return m_sim->dt < 0.0; }
    // Flip the sign of the timestep if needed. Returns false (and does
    // nothing) if the integrator cannot integrate backward.
    bool set_backward(bool backward);
    // Measured average wall time of one step (0 until steps were taken).
    double seconds_per_step() const { return m_seconds_per_step; }

    // A status > 0 means the integration stopped (collision halt, error, ...).
    REB_STATUS status() const { return m_sim->status; }
    bool has_stopped() const { return m_sim->status > 0; }
    static std::string_view describe_status(REB_STATUS status);

    double energy() const;
    double initial_energy() const { return m_initial_energy; }
    double relative_energy_error() const;
    reb_vec3d angular_momentum() const;
    double relative_angular_momentum_error() const;

    // Statistics of a shearing sheet (ring patch), where the energy is not
    // conserved (rotating frame, inelastic collisions).
    struct SheetStatistics
    {
        double velocity_dispersion = 0.0; // mass weighted rms velocity relative to the shear flow
        double rms_height = 0.0;          // mass weighted rms z: the thickness of the ring
        double optical_depth = 0.0;       // geometric: sum of pi r^2 over the area of the box
    };
    SheetStatistics sheet_statistics() const;
    // Use the current energy and angular momentum as reference values (e.g.
    // after particles were removed by hand).
    void reset_conservation_reference();
    struct ConservationReference
    {
        double energy = 0.0;
        reb_vec3d angular_momentum {};
    };
    ConservationReference conservation_reference() const { return { m_initial_energy, m_initial_angular_momentum }; }
    void set_conservation_reference(ConservationReference const& reference)
    {
        m_initial_energy = reference.energy;
        m_initial_angular_momentum = reference.angular_momentum;
    }

    // Chaos indicators (see ChaosSettings), 0 when not computed.
    bool computes_megno() const { return m_sim->calculate_megno != 0; }
    // MEGNO <Y>: tends to 2 for quasi-periodic orbits, grows as lambda * t / 2 for chaotic ones.
    double megno() const;
    // Largest Lyapunov characteristic number (1 / time), estimated from the MEGNO.
    double lyapunov() const;
    // Removing particles is impossible while variational equations are integrated.
    bool can_remove_particles() const { return m_sim->N_var == 0; }
    // Remove a particle (after a full synchronization). Returns false if it
    // could not be removed.
    bool remove_particle(std::size_t index);

    // Number of IAS15 steps whose predictor-corrector iteration did not
    // converge (a sign of a too large timestep), if IAS15 is used.
    std::optional<std::uint64_t> ias15_iterations_max_exceeded() const;

    std::string_view name_of(std::size_t index) const;
    Color color_of(std::size_t index) const;
    void set_color(std::size_t index, Color color);
    // Colors of all named particles, including those removed by merges.
    std::unordered_map<std::string, Color> const& colors_by_name() const { return m_colors_by_name; }
    void set_color_by_name(std::string const& name, Color color) { m_colors_by_name[name] = color; }

    // Messages REBOUND produced since the last call.
    std::vector<LogMessage> drain_messages();

    // Write the current state to a REBOUND binary file. REBOUND appends a
    // snapshot when the file exists, unless `overwrite` is set.
    std::expected<void, std::string> save_snapshot(std::filesystem::path const& path, bool overwrite);
    // Let REBOUND write a snapshot every `interval` time units (Simulationarchive).
    std::expected<void, std::string> start_archive(std::filesystem::path const& path, double interval, bool overwrite);
    void stop_archive();
    bool is_archiving() const { return m_sim->simulationarchive_filename != nullptr; }

    // Current state as a new set of (Cartesian) initial conditions, keeping
    // the physics and integrator options of `base`.
    SimulationSetup capture_setup(SimulationSetup const& base) const;

private:
    struct Deleter
    {
        void operator()(reb_simulation* r) const { reb_simulation_free(r); }
    };

    explicit Simulation(reb_simulation* sim);

    // Coefficient of restitution of hard sphere collisions (REBOUND callback
    // reading its parameters from m_hard_sphere through r->extras).
    void set_hard_sphere(SimulationSetup const& setup);
    void add_ring_patch(SimulationSetup const& setup);

    // Synchronize the particles, also with WHFast's keep_unsynchronized
    // option (needed before changing the timestep or the particles).
    void synchronize_fully();

    // MERCURIUS computes its switching radii (dcrit) from the signed timestep:
    // when they are (re)computed during a backward integration, the velocity
    // criteria vanish. Take a check before stepping and report it afterwards.
    struct DcritCheck
    {
        bool recomputes = false;
        std::size_t particles = 0;
    };
    DcritCheck check_backward_dcrit() const;
    void report_backward_dcrit(DcritCheck const& before);

    std::unique_ptr<reb_simulation, Deleter> m_sim;
    // Colors are keyed by particle name so they survive merges/removals.
    std::unordered_map<std::string, Color> m_colors_by_name;
    double m_initial_energy = 0.0;
    reb_vec3d m_initial_angular_momentum {};
    double m_seconds_per_step = 0.0; // running estimate used to size step batches
    std::unique_ptr<HardSphereSettings> m_hard_sphere; // parameters of the restitution callback
};

struct Simulation::Loaded
{
    Simulation simulation;
    SimulationSetup setup;
    std::vector<std::string> notes;
};

// Particle created by REBOUND for the given body, given the bodies already in
// the simulation. Exposed for tests and code export checks.
std::expected<reb_particle, std::string> make_particle(reb_simulation& sim, BodySpec const& body);

} // namespace rgui

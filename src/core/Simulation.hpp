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

#include <chrono>
#include <cstdint>
#include <expected>
#include <filesystem>
#include <functional>
#include <limits>
#include <memory>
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
    Level level;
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
    double maxBatchSpan = std::numeric_limits<double>::infinity();
    std::function<double(Simulation const&)> afterBatch;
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
    static std::expected<Loaded, std::string> loadFromFile(std::filesystem::path const& path);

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

    reb_simulation& raw() { return *sim_; }
    reb_simulation const& raw() const { return *sim_; }

    double time() const { return sim_->t; }
    std::uint64_t stepsDone() const { return sim_->steps_done; }
    std::span<reb_particle const> particles() const { return { sim_->particles, sim_->N }; }
    std::size_t size() const { return sim_->N; }

    struct AdvanceResult
    {
        bool reachedTarget = false;
        std::uint64_t steps = 0;
    };

    // Integrate towards `targetTime` but return early once `wallBudget` is
    // used up so the GUI stays responsive. Particles are synchronized after
    // each batch of steps.
    AdvanceResult advanceTo(double targetTime, std::chrono::duration<double> wallBudget,
        AdvanceOptions const& options = {});
    void step(std::size_t count = 1);

    IntegratorType currentIntegrator() const;
    // Measured average wall time of one step (0 until steps were taken).
    double secondsPerStep() const { return secondsPerStep_; }

    // A status > 0 means the integration stopped (collision halt, error, ...).
    REB_STATUS status() const { return sim_->status; }
    bool hasStopped() const { return sim_->status > 0; }
    static std::string_view describeStatus(REB_STATUS status);

    double energy() const;
    double initialEnergy() const { return initialEnergy_; }
    double relativeEnergyError() const;
    reb_vec3d angularMomentum() const;
    double relativeAngularMomentumError() const;
    // Use the current energy and angular momentum as reference values (e.g.
    // after particles were removed by hand).
    void resetConservationReference();
    struct ConservationReference
    {
        double energy = 0.0;
        reb_vec3d angularMomentum {};
    };
    ConservationReference conservationReference() const { return { initialEnergy_, initialAngularMomentum_ }; }
    void setConservationReference(ConservationReference const& reference)
    {
        initialEnergy_ = reference.energy;
        initialAngularMomentum_ = reference.angularMomentum;
    }

    std::string_view nameOf(std::size_t index) const;
    Color colorOf(std::size_t index) const;
    void setColor(std::size_t index, Color color);
    // Colors of all named particles, including those removed by merges.
    std::unordered_map<std::string, Color> const& colorsByName() const { return colorsByName_; }
    void setColorByName(std::string const& name, Color color) { colorsByName_[name] = color; }

    // Messages REBOUND produced since the last call.
    std::vector<LogMessage> drainMessages();

    // Write the current state to a REBOUND binary file. REBOUND appends a
    // snapshot when the file exists, unless `overwrite` is set.
    std::expected<void, std::string> saveSnapshot(std::filesystem::path const& path, bool overwrite);
    // Let REBOUND write a snapshot every `interval` time units (Simulationarchive).
    std::expected<void, std::string> startArchive(std::filesystem::path const& path, double interval, bool overwrite);
    void stopArchive();
    bool isArchiving() const { return sim_->simulationarchive_filename != nullptr; }

    // Current state as a new set of (Cartesian) initial conditions, keeping
    // the physics and integrator options of `base`.
    SimulationSetup captureSetup(SimulationSetup const& base) const;

private:
    struct Deleter
    {
        void operator()(reb_simulation* r) const { reb_simulation_free(r); }
    };

    explicit Simulation(reb_simulation* sim);

    std::unique_ptr<reb_simulation, Deleter> sim_;
    // Colors are keyed by particle name so they survive merges/removals.
    std::unordered_map<std::string, Color> colorsByName_;
    double initialEnergy_ = 0.0;
    reb_vec3d initialAngularMomentum_ {};
    double secondsPerStep_ = 0.0; // running estimate used to size step batches
};

struct Simulation::Loaded
{
    Simulation simulation;
    SimulationSetup setup;
    std::vector<std::string> notes;
};

// Particle created by REBOUND for the given body, given the bodies already in
// the simulation. Exposed for tests and code export checks.
std::expected<reb_particle, std::string> makeParticle(reb_simulation& sim, BodySpec const& body);

} // namespace rgui

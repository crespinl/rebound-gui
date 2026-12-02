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
#include <ranges>
#include <system_error>

namespace rgui
{

namespace
{

bool supportsCompensatedGravity(IntegratorType type)
{
    return type == IntegratorType::IAS15 || type == IntegratorType::Leapfrog || type == IntegratorType::BS;
}

void applyIntegrator(reb_simulation& r, IntegratorSettings const& s)
{
    auto const& desc = integratorDescription(s.type);
    void* state = reb_simulation_set_integrator(&r, std::string(desc.reboundName).c_str());
    r.dt = s.dt;
    if (!state)
        return;

    switch (s.type)
    {
    case IntegratorType::IAS15:
    {
        auto* ias15 = static_cast<reb_integrator_ias15_state*>(state);
        ias15->epsilon = s.ias15Epsilon;
        ias15->min_dt = s.ias15MinDt;
        ias15->adaptive_mode = static_cast<decltype(ias15->adaptive_mode)>(s.ias15AdaptiveMode);
        break;
    }
    case IntegratorType::WHFast:
    {
        auto* whfast = static_cast<reb_integrator_whfast_state*>(state);
        whfast->corrector = s.whfastCorrector;
        whfast->coordinates = static_cast<decltype(whfast->coordinates)>(s.whfastCoordinates);
        whfast->safe_mode = s.whfastSafeMode ? 1 : 0;
        break;
    }
    case IntegratorType::Mercurius:
        static_cast<reb_integrator_mercurius_state*>(state)->r_crit_hill = s.hybridRCritHill;
        break;
    case IntegratorType::TRACE:
        static_cast<reb_integrator_trace_state*>(state)->r_crit_hill = s.hybridRCritHill;
        break;
    case IntegratorType::BS:
    {
        auto* bs = static_cast<reb_integrator_bs_state*>(state);
        bs->eps_rel = s.bsEpsRel;
        bs->eps_abs = s.bsEpsAbs;
        break;
    }
    case IntegratorType::Leapfrog:
        break;
    }
}

void applyPhysics(reb_simulation& r, SimulationSetup const& setup)
{
    r.G = setup.G;
    r.softening = setup.softening;
    if (setup.gravity == GravityMode::Compensated && supportsCompensatedGravity(setup.integrator.type))
        r.gravity = reb_simulation::REB_GRAVITY_COMPENSATED;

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
    }
    if (setup.collision != CollisionDetection::None)
    {
        switch (setup.collisionResolution)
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

// Function pointers are not saved in REBOUND binary files.
void restoreFunctionPointers(reb_simulation& r, SimulationSetup const& setup)
{
    if (r.collision == reb_simulation::REB_COLLISION_NONE)
        return;
    switch (setup.collisionResolution)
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
constexpr std::array binaryWarnings {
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

std::optional<IntegratorSettings> readIntegrator(reb_simulation const& r)
{
    if (!r.integrator.name)
        return std::nullopt;
    std::string_view const name = r.integrator.name;
    auto const it = std::ranges::find(integratorDescriptions, name, &IntegratorDescription::reboundName);
    if (it == integratorDescriptions.end())
        return std::nullopt;

    IntegratorSettings s;
    s.type = it->type;
    s.dt = r.dt;
    void* state = r.integrator.state;
    if (!state)
        return s;
    switch (s.type)
    {
    case IntegratorType::IAS15:
    {
        auto const* ias15 = static_cast<reb_integrator_ias15_state const*>(state);
        s.ias15Epsilon = ias15->epsilon;
        s.ias15MinDt = ias15->min_dt;
        s.ias15AdaptiveMode = static_cast<Ias15AdaptiveMode>(ias15->adaptive_mode);
        break;
    }
    case IntegratorType::WHFast:
    {
        auto const* whfast = static_cast<reb_integrator_whfast_state const*>(state);
        s.whfastCorrector = whfast->corrector;
        s.whfastCoordinates = static_cast<WHFastCoordinates>(whfast->coordinates);
        s.whfastSafeMode = whfast->safe_mode != 0;
        break;
    }
    case IntegratorType::Mercurius:
        s.hybridRCritHill = static_cast<reb_integrator_mercurius_state const*>(state)->r_crit_hill;
        break;
    case IntegratorType::TRACE:
        s.hybridRCritHill = static_cast<reb_integrator_trace_state const*>(state)->r_crit_hill;
        break;
    case IntegratorType::BS:
    {
        auto const* bs = static_cast<reb_integrator_bs_state const*>(state);
        s.bsEpsRel = bs->eps_rel;
        s.bsEpsAbs = bs->eps_abs;
        break;
    }
    case IntegratorType::Leapfrog:
        break;
    }
    return s;
}

std::string pathString(std::filesystem::path const& path)
{
    auto const u8 = path.u8string();
    return { u8.begin(), u8.end() };
}

} // namespace

std::expected<reb_particle, std::string> makeParticle(reb_simulation& sim, BodySpec const& body)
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
    if (body.primary == primaryJacobi)
        primary = reb_simulation_com(&sim);
    else if (body.primary >= 0 && static_cast<std::size_t>(body.primary) < sim.N)
        primary = sim.particles[body.primary];
    else
        return std::unexpected("invalid primary index");

    double f = body.anomaly;
    if (body.anomalyType == AnomalyType::Mean)
    {
        if (body.e >= 1.0)
            return std::unexpected("the mean anomaly is only supported for bound orbits (e < 1)");
        f = reb_M_to_f(body.e, body.anomaly);
    }

    int err = 0;
    reb_particle p = reb_particle_from_orbit_err(sim.G, primary, body.mass, body.a, body.e, body.inc, body.Omega,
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
    : sim_(sim)
{
    sim_->save_messages = 1; // collect messages instead of printing them
}

std::expected<Simulation, std::string> Simulation::create(SimulationSetup const& setup)
{
    if (auto const issues = setup.validate(); !issues.empty())
        return std::unexpected(issues.front());

    Simulation simulation(reb_simulation_create());
    auto& r = simulation.raw();

    applyIntegrator(r, setup.integrator);
    applyPhysics(r, setup);

    for (auto const [index, body] : std::views::enumerate(setup.bodies))
    {
        auto particle = makeParticle(r, body);
        if (!particle)
        {
            auto const name = body.name.empty() ? std::format("#{}", index) : body.name;
            return std::unexpected(std::format("Body {}: {}", name, particle.error()));
        }
        reb_simulation_add(&r, *particle);
        auto const name = body.name.empty() ? std::format("body{}", index) : body.name;
        reb_particle_set_name(&r.particles[r.N - 1], name.c_str());
        simulation.colorsByName_[name] = body.color;
    }

    if (auto const active = setup.activeParticleCount())
        r.N_active = *active;
    if (setup.moveToCom && r.N > 0)
        reb_simulation_move_to_com(&r);

    simulation.resetConservationReference();
    return simulation;
}

std::expected<Simulation::Loaded, std::string> Simulation::loadFromFile(std::filesystem::path const& path)
{
    std::error_code ec;
    if (!std::filesystem::exists(path, ec))
        return std::unexpected(std::format("File not found: {}", pathString(path)));

    auto const filename = pathString(path);
    reb_simulation* raw = reb_simulation_create_from_file(const_cast<char*>(filename.c_str()), -1);
    if (!raw)
        return std::unexpected(std::format("REBOUND could not read {}", filename));

    Simulation simulation(raw);
    std::vector<std::string> notes;

    SimulationSetup base;
    base.title = path.stem().string();
    base.G = raw->G;
    base.units = UnitSystem::Custom;
    for (auto const& info : unitSystems)
    {
        if (info.system != UnitSystem::Custom && std::abs(info.G - raw->G) <= 1e-12 * info.G)
        {
            base.units = info.system;
            break;
        }
    }
    base.softening = raw->softening;
    base.moveToCom = false; // keep the frame stored in the file
    if (auto integrator = readIntegrator(*raw))
    {
        base.integrator = *integrator;
    }
    else
    {
        notes.emplace_back(std::format("Integrator '{}' is not supported by the GUI; using IAS15.",
            raw->integrator.name ? raw->integrator.name : "?"));
        applyIntegrator(*raw, base.integrator);
    }
    if (raw->gravity == reb_simulation::REB_GRAVITY_COMPENSATED)
        base.gravity = GravityMode::Compensated;
    switch (raw->collision)
    {
    case reb_simulation::REB_COLLISION_DIRECT:
    case reb_simulation::REB_COLLISION_TREE:
        base.collision = CollisionDetection::Direct;
        break;
    case reb_simulation::REB_COLLISION_LINE:
    case reb_simulation::REB_COLLISION_LINETREE:
        base.collision = CollisionDetection::Line;
        break;
    default:
        base.collision = CollisionDetection::None;
        break;
    }
    if (base.collision != CollisionDetection::None)
    {
        // Function pointers are not stored in REBOUND files.
        notes.emplace_back("Collision resolution is not stored in REBOUND files; using 'merge'.");
        applyPhysics(*raw, base);
    }

    for (std::size_t i = 0; i < raw->N; ++i)
    {
        auto const& p = raw->particles[i];
        auto const name = p.name ? std::string(p.name) : std::format("body{}", i);
        if (!p.name)
            reb_particle_set_name(&raw->particles[i], name.c_str());
        simulation.colorsByName_[name] = defaultColor(i);
    }

    auto setup = simulation.captureSetup(base);
    simulation.resetConservationReference();
    for (auto& message : simulation.drainMessages())
        notes.push_back(std::move(message.text));

    return Loaded { std::move(simulation), std::move(setup), std::move(notes) };
}

std::string Simulation::serialize() const
{
    char* buffer = nullptr;
    std::size_t size = 0;
    // REBOUND does not modify the simulation, but its API is not const-correct.
    reb_binarydata_simulation_to_stream(const_cast<reb_simulation*>(sim_.get()), &buffer, &size);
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
    for (auto const& warning : binaryWarnings)
    {
        if (!(warnings & warning.bit))
            continue;
        if (warning.fatal)
            return std::unexpected(std::format("REBOUND state: {}", warning.text));
        notes.emplace_back(std::format("REBOUND state: {}", warning.text));
    }

    auto& r = simulation.raw();
    r.save_messages = 1;
    restoreFunctionPointers(r, setup);
    for (std::size_t i = 0; i < r.N; ++i)
    {
        auto const name = r.particles[i].name ? std::string(r.particles[i].name) : std::format("body{}", i);
        if (!r.particles[i].name)
            reb_particle_set_name(&r.particles[i], name.c_str());
        simulation.colorsByName_[name] = defaultColor(i);
    }
    for (auto const& body : setup.bodies)
        if (!body.name.empty())
            simulation.colorsByName_[body.name] = body.color;
    simulation.resetConservationReference();
    for (auto& message : simulation.drainMessages())
        notes.push_back(std::move(message.text));
    return simulation;
}

void Simulation::resetConservationReference()
{
    initialEnergy_ = energy();
    initialAngularMomentum_ = angularMomentum();
}

Simulation::AdvanceResult Simulation::advanceTo(double targetTime, std::chrono::duration<double> wallBudget,
    AdvanceOptions const& options)
{
    bool const exact = options.exact;
    using clock = std::chrono::steady_clock;
    AdvanceResult result;
    if (hasStopped() || sim_->N == 0)
        return result;

    auto const start = clock::now();
    auto const budget = wallBudget.count();
    constexpr std::size_t maxBatch = 100'000;
    double maxSpan = options.maxBatchSpan;

    while (sim_->t < targetTime)
    {
        double const elapsed = std::chrono::duration<double>(clock::now() - start).count();
        if (elapsed >= budget)
            return result;

        // Number of steps that fits both in the remaining simulated time and
        // in the remaining wall time budget.
        double const stepSize = std::abs(sim_->dt) > 0.0 ? std::abs(sim_->dt) : 1.0;
        double const stepsLeft = (targetTime - sim_->t) / stepSize;
        // Adaptive integrators can grow their timestep within a batch, so in
        // exact mode they advance one step at a time near the target.
        bool const adaptive = !integratorDescription(currentIntegrator()).fixedTimestep;
        if (exact && stepsLeft <= (adaptive ? 1.0 : 2.0))
        {
            // Let REBOUND shorten the final step(s) to finish exactly on time.
            auto const before = sim_->steps_done;
            reb_simulation_integrate(sim_.get(), targetTime);
            result.steps += sim_->steps_done - before;
            result.reachedTarget = !hasStopped();
            if (options.afterBatch)
                options.afterBatch(*this);
            return result;
        }
        auto byTime = static_cast<std::size_t>(std::ceil(std::min(stepsLeft, static_cast<double>(maxBatch))));
        if (exact)
            byTime = adaptive ? 1 : static_cast<std::size_t>(std::floor(stepsLeft - 1.0));
        // Stop regularly so that the caller can observe the trajectory (never
        // shortens a step: at least one full step per batch).
        if (maxSpan >= 0.0 && std::isfinite(maxSpan))
            byTime = std::min(byTime, static_cast<std::size_t>(std::min(maxSpan / stepSize, 1e9)));
        std::size_t byWall = 1;
        if (secondsPerStep_ > 0.0)
            byWall = static_cast<std::size_t>((budget - elapsed) / secondsPerStep_);
        auto const batch = std::clamp<std::size_t>(std::min(byTime, byWall), 1, maxBatch);

        auto const batchStart = clock::now();
        reb_simulation_steps(sim_.get(), batch);
        double const batchSeconds = std::chrono::duration<double>(clock::now() - batchStart).count();
        double const perStep = batchSeconds / static_cast<double>(batch);
        secondsPerStep_ = secondsPerStep_ > 0.0 ? 0.7 * secondsPerStep_ + 0.3 * perStep : perStep;
        result.steps += batch;
        if (options.afterBatch)
            maxSpan = options.afterBatch(*this);

        if (hasStopped())
            return result;
    }
    result.reachedTarget = true;
    return result;
}

void Simulation::step(std::size_t count)
{
    if (!hasStopped() && sim_->N > 0)
        reb_simulation_steps(sim_.get(), count);
}

std::string_view Simulation::describeStatus(REB_STATUS status)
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

IntegratorType Simulation::currentIntegrator() const
{
    if (sim_->integrator.name)
    {
        std::string_view const name = sim_->integrator.name;
        auto const it = std::ranges::find(integratorDescriptions, name, &IntegratorDescription::reboundName);
        if (it != integratorDescriptions.end())
            return it->type;
    }
    return IntegratorType::IAS15;
}

double Simulation::energy() const
{
    return reb_simulation_energy(sim_.get());
}

double Simulation::relativeEnergyError() const
{
    if (initialEnergy_ == 0.0)
        return std::abs(energy());
    return std::abs((energy() - initialEnergy_) / initialEnergy_);
}

reb_vec3d Simulation::angularMomentum() const
{
    return reb_simulation_angular_momentum(sim_.get());
}

double Simulation::relativeAngularMomentumError() const
{
    auto const L = angularMomentum();
    auto const& L0 = initialAngularMomentum_;
    double const dx = L.x - L0.x, dy = L.y - L0.y, dz = L.z - L0.z;
    double const norm0 = std::sqrt(L0.x * L0.x + L0.y * L0.y + L0.z * L0.z);
    double const diff = std::sqrt(dx * dx + dy * dy + dz * dz);
    return norm0 > 0.0 ? diff / norm0 : diff;
}

std::string_view Simulation::nameOf(std::size_t index) const
{
    if (index >= sim_->N || !sim_->particles[index].name)
        return {};
    return sim_->particles[index].name;
}

Color Simulation::colorOf(std::size_t index) const
{
    auto const name = nameOf(index);
    if (!name.empty())
    {
        if (auto const it = colorsByName_.find(std::string(name)); it != colorsByName_.end())
            return it->second;
    }
    return defaultColor(index);
}

void Simulation::setColor(std::size_t index, Color color)
{
    if (auto const name = nameOf(index); !name.empty())
        colorsByName_[std::string(name)] = color;
}

std::vector<LogMessage> Simulation::drainMessages()
{
    std::vector<LogMessage> messages;
    std::array<char, 1024> buffer {};
    while (reb_pop_message(sim_->messages, buffer.data()))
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

std::expected<void, std::string> Simulation::saveSnapshot(std::filesystem::path const& path, bool overwrite)
{
    std::error_code ec;
    if (overwrite && std::filesystem::exists(path, ec) && !std::filesystem::remove(path, ec))
        return std::unexpected(std::format("Cannot overwrite {}: {}", pathString(path), ec.message()));

    reb_simulation_save_to_file(sim_.get(), pathString(path).c_str());
    if (!std::filesystem::exists(path, ec))
        return std::unexpected(std::format("REBOUND could not write {}", pathString(path)));
    return {};
}

std::expected<void, std::string> Simulation::startArchive(std::filesystem::path const& path, double interval,
    bool overwrite)
{
    if (!(interval > 0.0))
        return std::unexpected("The archive interval must be positive.");
    std::error_code ec;
    if (overwrite && std::filesystem::exists(path, ec) && !std::filesystem::remove(path, ec))
        return std::unexpected(std::format("Cannot overwrite {}: {}", pathString(path), ec.message()));

    // Force REBOUND to schedule the next output from the current time.
    sim_->simulationarchive_auto_interval = 0.0;
    reb_simulation_save_to_file_interval(sim_.get(), pathString(path).c_str(), interval);
    return {};
}

void Simulation::stopArchive()
{
    std::free(sim_->simulationarchive_filename);
    sim_->simulationarchive_filename = nullptr;
    sim_->simulationarchive_auto_interval = 0.0;
}

SimulationSetup Simulation::captureSetup(SimulationSetup const& base) const
{
    SimulationSetup setup = base;
    setup.bodies.clear();
    setup.moveToCom = false; // positions are already in the frame we want
    setup.integrator.dt = sim_->dt;

    for (std::size_t i = 0; i < sim_->N; ++i)
    {
        auto const& p = sim_->particles[i];
        BodySpec body;
        body.name = std::string(nameOf(i));
        body.mass = p.m;
        body.radius = p.r;
        body.color = colorOf(i);
        body.mode = BodyInitMode::Cartesian;
        body.position = { p.x, p.y, p.z };
        body.velocity = { p.vx, p.vy, p.vz };
        setup.bodies.push_back(std::move(body));
    }
    return setup;
}

} // namespace rgui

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

#include "gui/Application.hpp"

#include "core/CodeExport.hpp"
#include "core/Presets.hpp"
#include "core/Project.hpp"
#include "gui/FileDialog.hpp"

#include <imgui.h>
#include <imgui_internal.h> // DockBuilder API
#include <imgui_stdlib.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <format>
#include <fstream>
#include <limits>
#include <numbers>
#include <ranges>

namespace rgui
{

namespace
{

using namespace std::chrono_literals;

constexpr std::size_t maxLogEntries = 500;
constexpr std::size_t maxDiagnosticSamples = 4000;
constexpr auto diagnosticPeriod = 100ms;
constexpr double radToDeg = 180.0 / std::numbers::pi;

ImVec4 const errorColor { 1.0f, 0.45f, 0.4f, 1.0f };
ImVec4 const warningColor { 1.0f, 0.8f, 0.35f, 1.0f };
ImVec4 const okColor { 0.5f, 0.85f, 0.5f, 1.0f };

float safeLog10(double value)
{
    return static_cast<float>(std::log10(std::max(value, 1e-17)));
}

// InputDouble that also shows the unit, e.g. "1.5 yr".
bool inputDoubleUnit(char const* label, double& value, std::string_view unit)
{
    auto const format = unit.empty() ? std::string("%.8g") : std::format("%.8g {}", unit);
    return ImGui::InputDouble(label, &value, 0.0, 0.0, format.c_str());
}

void textWrappedColored(ImVec4 const& color, std::string_view text)
{
    ImGui::PushStyleColor(ImGuiCol_Text, color);
    ImGui::TextWrapped("%.*s", static_cast<int>(text.size()), text.data());
    ImGui::PopStyleColor();
}

} // namespace

Application::Application()
{
    loadSetup(presets().front().make());
    markSaved();
}

bool Application::loadPreset(std::size_t index)
{
    auto const list = presets();
    if (index >= list.size())
        return false;
    setupPanel_.presetIndex = static_cast<int>(index);
    loadSetup(list[index].make());
    projectPath_.reset();
    markSaved();
    return true;
}

// ---------------------------------------------------------------------------
// Simulation life cycle
// ---------------------------------------------------------------------------

void Application::loadSetup(SimulationSetup setup)
{
    setup_ = std::move(setup);
    running_ = false;
    setupPanel_.selectedBody.reset();
    viewport_.selected.reset();
    viewport_.setFrameCenter(FrameCenter::CenterOfMass);
    rebuildSimulation();
    if (simulation_)
        viewport_.frameAll(*simulation_);
}

void Application::rebuildSimulation()
{
    auto result = Simulation::create(setup_);
    if (!result)
    {
        // Keep showing the last valid simulation; the error is displayed in the control panel.
        buildError_ = result.error();
        return;
    }
    buildError_.clear();
    stopRecordings();
    simulation_ = std::move(*result);
    appliedSetup_ = setup_;
    viewport_.clearTrails();
    if (viewport_.selected && *viewport_.selected >= simulation_->size())
        viewport_.selected.reset();
    if (viewport_.followedParticle >= simulation_->size())
        viewport_.setFrameCenter(FrameCenter::CenterOfMass);
    viewport_.recordTrails(*simulation_);
    resetDiagnostics();
    collectMessages();
}

void Application::stopRecordings()
{
    if (csv_.isOpen())
    {
        csv_.close();
        log(LogMessage::Level::Info, "CSV recording stopped (simulation was replaced).");
    }
    if (frames_.isRecording())
    {
        frames_.stop();
        log(LogMessage::Level::Info, "Frame recording stopped (simulation was replaced).");
    }
    pendingFrameTarget_.reset();
    playbackClock_.reset();
}

void Application::adoptSimulation(Simulation simulation, SimulationSetup setup, SimulationSetup appliedSetup)
{
    running_ = false;
    stopRecordings();
    setup_ = std::move(setup);
    appliedSetup_ = std::move(appliedSetup);
    simulation_ = std::move(simulation);
    buildError_.clear();
    setupPanel_.selectedBody.reset();
    viewport_.selected.reset();
    viewport_.setFrameCenter(FrameCenter::CenterOfMass);
    viewport_.recordTrails(*simulation_);
    viewport_.frameAll(*simulation_);
    resetDiagnostics();
    collectMessages();
}

void Application::advance()
{
    if (!running_ || !simulation_)
    {
        measuredSpeed_ = 0.0;
        playbackClock_.reset();
        return;
    }
    auto& sim = *simulation_;
    auto const& io = ImGui::GetIO();
    double const t0 = sim.time();
    // Capped: after a long frame (e.g. a file dialog was open), the simulation
    // does not try to catch up.
    double const realDt = std::clamp(static_cast<double>(io.DeltaTime), 1e-4, 0.1);

    double target = 0.0;
    std::chrono::duration<double> budget = 15ms; // keeps the interface at ~60 fps
    if (frames_.isRecording())
    {
        // Video: every recorded frame advances by the same simulated time.
        if (!pendingFrameTarget_)
            pendingFrameTarget_ = t0 + frames_.simTimePerFrame();
        target = *pendingFrameTarget_;
        budget = 250ms;
    }
    else if (maxSpeed_)
    {
        target = std::numeric_limits<double>::infinity();
        budget = 30ms;
    }
    else
    {
        // Persistent clock: when a step overshoots, the following frames wait for
        // the clock to catch up instead of drifting faster than requested.
        if (!playbackClock_)
            playbackClock_ = t0;
        *playbackClock_ += speed_ * realDt;
        target = *playbackClock_;
    }
    if (stopAtEnabled_)
        target = std::min(target, stopAt_);

    // Trails are sampled during the integration (not once per frame) so that
    // they stay smooth whatever the speed.
    viewport_.updateTrailSampling(sim);
    AdvanceOptions options;
    options.maxBatchSpan = viewport_.trailSampleInterval();
    if (viewport_.settings.showTrails)
        options.afterBatch = [this](Simulation const& s) { return viewport_.sampleTrails(s); };

    auto const deadline = std::chrono::steady_clock::now() + budget;
    while (true)
    {
        // Land exactly on CSV output times and on the stop time.
        double goal = target;
        bool exact = stopAtEnabled_ && goal == stopAt_;
        if (auto const next = csv_.nextOutputTime(); next && *next <= goal)
        {
            goal = *next;
            exact = true;
        }
        auto const remaining = deadline - std::chrono::steady_clock::now();
        if (remaining <= 0s)
            break;
        options.exact = exact;
        auto const result = sim.advanceTo(goal, remaining, options);
        csv_.recordIfDue(sim);
        if (!result.reachedTarget || sim.hasStopped() || goal >= target)
            break;
    }

    // Too slow to follow the requested speed: drop the backlog rather than accumulate it.
    if (playbackClock_ && sim.time() < *playbackClock_)
        playbackClock_ = sim.time();
    if (frames_.isRecording() || maxSpeed_)
        playbackClock_.reset();

    if (frames_.isRecording() && pendingFrameTarget_ && sim.time() >= *pendingFrameTarget_)
    {
        frames_.markFrameReady();
        pendingFrameTarget_.reset();
    }
    if (sim.time() != t0)
        viewport_.recordTrails(sim);

    double const instantSpeed = (sim.time() - t0) / realDt;
    measuredSpeed_ = measuredSpeed_ == 0.0 ? instantSpeed : 0.9 * measuredSpeed_ + 0.1 * instantSpeed;

    if (stopAtEnabled_ && sim.time() >= stopAt_)
    {
        running_ = false;
        log(LogMessage::Level::Info, std::format("Reached the stop time t = {}.", sim.time()));
    }
    if (sim.hasStopped())
    {
        running_ = false;
        log(LogMessage::Level::Warning,
            std::format("{} at t = {}.", Simulation::describeStatus(sim.status()), sim.time()));
    }
    checkTimestep();
    sampleDiagnostics();
}

void Application::checkTimestep()
{
    // Adaptive integrators can get stuck with a vanishing timestep (e.g. IAS15's
    // PRS23 criterion when an acceleration passes through zero). Compare the
    // current timestep with its running (geometric) average and warn once.
    if (!simulation_ || timestepWarned_)
        return;
    double const dt = std::abs(simulation_->raw().dt);
    if (!(dt > 0.0) || !std::isfinite(dt))
        return;
    double const logDt = std::log(dt);
    if (!logDtAverage_)
    {
        logDtAverage_ = logDt;
        return;
    }
    constexpr double collapseFactor = 1e-4;
    if (logDt < *logDtAverage_ + std::log(collapseFactor))
    {
        timestepWarned_ = true;
        std::string advice;
        if (simulation_->currentIntegrator() == IntegratorType::IAS15)
            advice = " With IAS15, try the 'Global' timestep criterion (Setup > Integrator) or a minimum timestep.";
        log(LogMessage::Level::Warning,
            std::format("The timestep dropped to {:.3g} at t = {:.6g} (typically {:.3g}): the simulation will be very "
                        "slow.{}",
                dt, simulation_->time(), std::exp(*logDtAverage_), advice));
        return;
    }
    logDtAverage_ = 0.95 * *logDtAverage_ + 0.05 * logDt;
}

void Application::resetDiagnostics()
{
    diagnostics_.clear();
    measuredSpeed_ = 0.0;
    logDtAverage_.reset();
    timestepWarned_ = false;
    sampleDiagnostics(true);
}

void Application::sampleDiagnostics(bool force)
{
    if (!simulation_)
        return;
    auto const now = std::chrono::steady_clock::now();
    if (!force && now - lastSample_ < diagnosticPeriod)
        return;
    lastSample_ = now;

    currentEnergyError_ = simulation_->relativeEnergyError();
    currentAngularMomentumError_ = simulation_->relativeAngularMomentumError();
    auto const t = static_cast<float>(simulation_->time());
    if (!diagnostics_.empty() && diagnostics_.back().time == t)
        return;
    diagnostics_.push_back({ t, safeLog10(currentEnergyError_), safeLog10(currentAngularMomentumError_) });
    if (diagnostics_.size() > maxDiagnosticSamples)
    {
        // Decimate: keep every other sample so the plot covers the whole run.
        std::vector<DiagnosticSample> kept;
        kept.reserve(diagnostics_.size() / 2 + 1);
        for (std::size_t i = 0; i < diagnostics_.size(); i += 2)
            kept.push_back(diagnostics_[i]);
        diagnostics_ = std::move(kept);
    }
}

void Application::collectMessages()
{
    if (!simulation_)
        return;
    for (auto& message : simulation_->drainMessages())
        log(message.level, "REBOUND: " + message.text);
}

void Application::log(LogMessage::Level level, std::string text)
{
    if (!log_.empty() && log_.back().level == level && log_.back().text == text)
    {
        ++log_.back().repeat;
        return;
    }
    log_.push_back({ level, std::move(text) });
    while (log_.size() > maxLogEntries)
        log_.pop_front();
    scrollLogToBottom_ = true;
    if (level != LogMessage::Level::Info)
        showLog_ = true;
}

std::string_view Application::lengthUnit() const
{
    return unitInfo(appliedSetup_.units).length;
}

std::string_view Application::timeUnit() const
{
    return unitInfo(appliedSetup_.units).time;
}

// ---------------------------------------------------------------------------
// Frame
// ---------------------------------------------------------------------------

void Application::frame()
{
    auto const& io = ImGui::GetIO();
    if (!io.WantTextInput && ImGui::IsKeyPressed(ImGuiKey_Space, false) && simulation_)
        running_ = !running_;

    drawMenuBar();
    drawDockSpace();

    auto const setupResult = drawSetupPanel(setup_, setupPanel_);
    if (setupResult.presetRequested)
    {
        runAfterSaveCheck(PendingAction::NewFromPreset, *setupResult.presetRequested);
    }
    else if (setupResult.changed)
    {
        // Live preview: while nothing was integrated yet, edits rebuild the simulation immediately.
        bool const pristine = !simulation_ || simulation_->stepsDone() == 0;
        if (!running_ && pristine)
            rebuildSimulation();
    }

    advance();

    viewport_.lengthUnit = lengthUnit();
    viewport_.timeUnit = timeUnit();
    viewport_.draw(simulation_ ? &*simulation_ : nullptr);

    drawControlPanel();
    drawViewSettings();
    drawParticlesPanel();
    drawDiagnosticsPanel();
    drawExportPanel();
    drawCodeWindow();
    drawLogWindow();
    drawAboutWindow();
    drawUnsavedChangesPopup();
    drawPathPopup();
    if (showImGuiDemo_)
        ImGui::ShowDemoWindow(&showImGuiDemo_);

    // A docked tab is selected when its window gets focus, one window per frame.
    if (focusDefaultTabs_ > 0)
    {
        static constexpr std::array focusOrder { "Viewport", "Simulation", "Diagnostics" };
        auto const index = static_cast<std::size_t>(--focusDefaultTabs_);
        if (index < focusOrder.size())
            ImGui::SetWindowFocus(focusOrder[index]);
    }

    collectMessages();
}

void Application::afterRender(int framebufferWidth, int framebufferHeight, float scaleX, float scaleY)
{
    auto const min = viewport_.canvasMin();
    auto const max = viewport_.canvasMax();
    PixelRect rect;
    rect.x = std::clamp(static_cast<int>(std::lround(min.x * scaleX)), 0, framebufferWidth);
    rect.y = std::clamp(static_cast<int>(std::lround(min.y * scaleY)), 0, framebufferHeight);
    rect.width = std::clamp(static_cast<int>(std::lround(max.x * scaleX)), 0, framebufferWidth) - rect.x;
    rect.height = std::clamp(static_cast<int>(std::lround(max.y * scaleY)), 0, framebufferHeight) - rect.y;
    if (auto error = frames_.capture(rect, framebufferHeight))
        log(LogMessage::Level::Error, std::move(*error));
}

// ---------------------------------------------------------------------------
// Layout
// ---------------------------------------------------------------------------

void Application::drawDockSpace()
{
    ImGuiViewport const* mainViewport = ImGui::GetMainViewport();
    ImGuiID const dockspace = ImGui::GetID("MainDockSpace");

    if (resetLayout_ || !ImGui::DockBuilderGetNode(dockspace))
    {
        resetLayout_ = false;
        ImGui::DockBuilderRemoveNode(dockspace);
        ImGui::DockBuilderAddNode(dockspace, ImGuiDockNodeFlags_DockSpace);
        ImGui::DockBuilderSetNodeSize(dockspace, mainViewport->WorkSize);

        ImGuiID center = dockspace;
        ImGuiID const left = ImGui::DockBuilderSplitNode(center, ImGuiDir_Left, 0.25f, nullptr, &center);
        ImGuiID right = ImGui::DockBuilderSplitNode(center, ImGuiDir_Right, 0.30f, nullptr, &center);
        ImGuiID const rightBottom = ImGui::DockBuilderSplitNode(right, ImGuiDir_Down, 0.45f, nullptr, &right);
        ImGuiID const bottom = ImGui::DockBuilderSplitNode(center, ImGuiDir_Down, 0.28f, nullptr, &center);

        ImGui::DockBuilderDockWindow("Setup", left);
        ImGui::DockBuilderDockWindow("Simulation", right);
        ImGui::DockBuilderDockWindow("View", right);
        ImGui::DockBuilderDockWindow("Particles", rightBottom);
        ImGui::DockBuilderDockWindow("Diagnostics", bottom);
        ImGui::DockBuilderDockWindow("Export", bottom);
        ImGui::DockBuilderDockWindow("Log", bottom);
        ImGui::DockBuilderDockWindow("Viewport", center);
        ImGui::DockBuilderFinish(dockspace);
        focusDefaultTabs_ = 5; // windows must be docked before they can be focused
    }
    ImGui::DockSpaceOverViewport(dockspace, mainViewport);
}

void Application::drawMenuBar()
{
    if (!ImGui::BeginMainMenuBar())
        return;
    if (ImGui::BeginMenu("File"))
    {
        if (ImGui::BeginMenu("New from preset"))
        {
            for (auto const [index, preset] : std::views::enumerate(presets()))
            {
                if (ImGui::MenuItem(preset.name.data()))
                    runAfterSaveCheck(PendingAction::NewFromPreset, static_cast<std::size_t>(index));
                ImGui::SetItemTooltip("%s", preset.description.data());
            }
            ImGui::EndMenu();
        }
        ImGui::Separator();
        if (ImGui::MenuItem("Open...", "Ctrl+O"))
            runAfterSaveCheck(PendingAction::Open);
        ImGui::SetItemTooltip("Open a project (.%s) or a REBOUND binary file.", projectExtension.data());
        if (ImGui::MenuItem("Save project", "Ctrl+S"))
            saveProject();
        if (ImGui::MenuItem("Save project as...", "Ctrl+Shift+S"))
            saveProjectAs();
        ImGui::SetItemTooltip("Projects keep the setup, the exact state of the simulation (it continues bit for "
                              "bit), the view and the export settings.");
        ImGui::Separator();
        if (ImGui::MenuItem("REBOUND files, CSV, video..."))
            ImGui::SetWindowFocus("Export");
        if (ImGui::MenuItem("Export as Python..."))
        {
            codeLanguage_ = 0;
            codeWindowOpen_ = true;
            code_.clear();
        }
        if (ImGui::MenuItem("Export as C..."))
        {
            codeLanguage_ = 1;
            codeWindowOpen_ = true;
            code_.clear();
        }
        ImGui::Separator();
        if (ImGui::MenuItem("Quit", "Ctrl+Q"))
            requestQuit();
        ImGui::EndMenu();
    }
    if (ImGui::BeginMenu("Simulation"))
    {
        if (ImGui::MenuItem(running_ ? "Pause" : "Run", "Space", false, simulation_.has_value()))
            running_ = !running_;
        if (ImGui::MenuItem("Step", nullptr, false, simulation_.has_value() && !running_) && simulation_)
        {
            simulation_->step();
            viewport_.recordTrails(*simulation_);
            sampleDiagnostics(true);
        }
        if (ImGui::MenuItem("Reset to initial conditions"))
        {
            running_ = false;
            rebuildSimulation();
        }
        ImGui::EndMenu();
    }
    if (ImGui::BeginMenu("View"))
    {
        ImGui::MenuItem("Log", nullptr, &showLog_);
        ImGui::MenuItem("ImGui demo", nullptr, &showImGuiDemo_);
        ImGui::Separator();
        if (ImGui::MenuItem("Reset window layout"))
            resetLayout_ = true;
        ImGui::EndMenu();
    }
    if (ImGui::BeginMenu("Help"))
    {
        if (ImGui::MenuItem("About"))
            showAbout_ = true;
        ImGui::EndMenu();
    }
    if (ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiKey_Q))
        requestQuit();
    if (ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiKey_O))
        runAfterSaveCheck(PendingAction::Open);
    if (ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiKey_S))
        saveProject();
    if (ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiMod_Shift | ImGuiKey_S))
        saveProjectAs();
    ImGui::EndMainMenuBar();
}

// ---------------------------------------------------------------------------
// Panels
// ---------------------------------------------------------------------------

void Application::drawControlPanel()
{
    if (!ImGui::Begin("Simulation"))
    {
        ImGui::End();
        return;
    }
    ImGui::PushItemWidth(-ImGui::GetFontSize() * 9.0f);

    ImGui::TextUnformatted(appliedSetup_.title.c_str());
    if (simulation_)
    {
        auto const& r = simulation_->raw();
        ImGui::Text("t = %.10g %.*s", r.t, static_cast<int>(timeUnit().size()), timeUnit().data());
        ImGui::SameLine();
        if (simulation_->hasStopped())
            ImGui::TextColored(errorColor, "(%s)", Simulation::describeStatus(simulation_->status()).data());
        else
            ImGui::TextColored(running_ ? okColor : warningColor, running_ ? "(running)" : "(paused)");
    }

    // Transport controls
    ImGui::BeginDisabled(!simulation_);
    if (ImGui::Button(running_ ? "Pause" : "Run", ImVec2(ImGui::GetFontSize() * 5.0f, 0)))
        running_ = !running_;
    ImGui::SameLine();
    ImGui::BeginDisabled(running_);
    if (ImGui::Button("Step") && simulation_)
    {
        simulation_->step();
        viewport_.recordTrails(*simulation_);
        sampleDiagnostics(true);
    }
    ImGui::EndDisabled();
    ImGui::SameLine();
    if (ImGui::Button("Reset"))
    {
        running_ = false;
        rebuildSimulation();
    }
    ImGui::SetItemTooltip("Rebuild the simulation from the initial conditions of the Setup panel.");
    ImGui::EndDisabled();

    // Setup state
    auto const issues = setup_.validate();
    for (auto const& issue : issues)
        textWrappedColored(errorColor, issue);
    if (issues.empty() && !buildError_.empty())
        textWrappedColored(errorColor, buildError_);
    if (issues.empty() && buildError_.empty() && !(setup_ == appliedSetup_))
    {
        textWrappedColored(warningColor, "The setup was modified since the simulation started.");
        if (ImGui::Button("Apply setup and reset"))
        {
            running_ = false;
            rebuildSimulation();
        }
    }

    ImGui::SeparatorText("Speed");
    {
        double const minSpeed = 1e-6, maxSpeedValue = 1e9;
        auto const format = std::format("%.3g {}/s", timeUnit().empty() ? "units" : timeUnit());
        ImGui::BeginDisabled(maxSpeed_ || frames_.isRecording());
        ImGui::SliderScalar("Speed", ImGuiDataType_Double, &speed_, &minSpeed, &maxSpeedValue, format.c_str(),
            ImGuiSliderFlags_Logarithmic);
        ImGui::EndDisabled();
        ImGui::SetItemTooltip("Simulated time per real second (ctrl+click to type a value).");
        ImGui::Checkbox("As fast as possible", &maxSpeed_);
        if (running_)
            ImGui::Text("Actual: %.3g %s/s", measuredSpeed_, timeUnit().empty() ? "units" : timeUnit().data());
        ImGui::Checkbox("Stop at", &stopAtEnabled_);
        ImGui::SameLine();
        ImGui::BeginDisabled(!stopAtEnabled_);
        inputDoubleUnit("##stopAt", stopAt_, timeUnit());
        ImGui::EndDisabled();
    }

    if (simulation_)
    {
        auto const& r = simulation_->raw();
        ImGui::SeparatorText("Integrator");
        ImGui::Text("%s", integratorDescription(simulation_->currentIntegrator()).label.data());
        ImGui::Text("Steps done: %llu", static_cast<unsigned long long>(r.steps_done));
        ImGui::Text("Timestep: %.6g (last: %.6g)", r.dt, r.dt_last_done);
        ImGui::Text("Wall time per step: %.3g us", simulation_->secondsPerStep() * 1e6);
        ImGui::Text("Particles: %zu", r.N);

        ImGui::Spacing();
        if (ImGui::Button("Use current state as initial conditions"))
        {
            setup_ = simulation_->captureSetup(appliedSetup_);
            running_ = false;
            rebuildSimulation();
            log(LogMessage::Level::Info, "Current state copied to the setup (Cartesian coordinates, t reset to 0).");
        }
        ImGui::SetItemTooltip("Replace the bodies of the Setup panel with the current positions and velocities.");
    }

    ImGui::PopItemWidth();
    ImGui::End();
}

void Application::drawViewSettings()
{
    if (!ImGui::Begin("View"))
    {
        ImGui::End();
        return;
    }
    auto& s = viewport_.settings;
    auto& camera = viewport_.camera();
    ImGui::PushItemWidth(-ImGui::GetFontSize() * 9.0f);

    ImGui::SeparatorText("Reference frame");
    int center = static_cast<int>(viewport_.frameCenter);
    if (ImGui::Combo("Center", &center, "Origin\0Center of mass\0Particle\0"))
        viewport_.setFrameCenter(static_cast<FrameCenter>(center));
    if (viewport_.frameCenter == FrameCenter::Particle && simulation_)
    {
        auto const current = simulation_->nameOf(viewport_.followedParticle);
        if (ImGui::BeginCombo("Follow", current.data()))
        {
            ImGuiListClipper clipper;
            clipper.Begin(static_cast<int>(simulation_->size()));
            while (clipper.Step())
            {
                for (int i = clipper.DisplayStart; i < clipper.DisplayEnd; ++i)
                {
                    auto const index = static_cast<std::size_t>(i);
                    auto const label = std::format("#{} {}", i, simulation_->nameOf(index));
                    if (ImGui::Selectable(label.c_str(), index == viewport_.followedParticle))
                        viewport_.follow(index);
                }
            }
            ImGui::EndCombo();
        }
    }

    ImGui::SeparatorText("Camera");
    if (ImGui::Button("Top"))
        camera.setTopView();
    ImGui::SameLine();
    if (ImGui::Button("Side"))
        camera.setSideView();
    ImGui::SameLine();
    if (ImGui::Button("Front"))
        camera.setFrontView();
    ImGui::SameLine();
    if (ImGui::Button("Fit all") && simulation_)
        viewport_.frameAll(*simulation_);
    ImGui::Checkbox("Orthographic", &camera.orthographic);
    ImGui::TextDisabled("Left drag: rotate, right drag / shift+drag: pan,\nwheel: zoom, click: select, "
                        "double-click: follow");

    ImGui::SeparatorText("Display");
    ImGui::Checkbox("Trails", &s.showTrails);
    ImGui::SameLine();
    ImGui::Checkbox("Test particle trails", &s.trailsForTestParticles);
    ImGui::SliderFloat("Trail length", &s.trailOrbits, 0.05f, 50.0f, "%.2f orbits", ImGuiSliderFlags_Logarithmic);
    ImGui::SetItemTooltip("Length of each trail in orbital periods of that particle (osculating Jacobi orbit).");
    ImGui::SliderInt("Trail resolution", &s.pointsPerOrbit, 10, 1000, "%d points/orbit", ImGuiSliderFlags_Logarithmic);
    ImGui::SetItemTooltip("Trails are sampled in simulated time, independently of the frame rate.\n"
                          "Sampling cannot be finer than the integrator timestep.");
    if (ImGui::Button("Clear trails"))
        viewport_.clearTrails();
    ImGui::Checkbox("Osculating orbits", &s.showOrbits);
    ImGui::BeginDisabled(!s.showOrbits);
    int primary = static_cast<int>(s.orbitPrimary);
    if (ImGui::Combo("Orbit primary", &primary, "Heliocentric (particle 0)\0Jacobi\0"))
        s.orbitPrimary = static_cast<OrbitPrimary>(primary);
    ImGui::EndDisabled();
    ImGui::Checkbox("Grid", &s.showGrid);
    ImGui::SameLine();
    ImGui::Checkbox("Labels", &s.showLabels);
    ImGui::SameLine();
    ImGui::Checkbox("Axes", &s.showAxes);
    ImGui::SliderFloat("Point size", &s.pointSize, 1.0f, 12.0f, "%.1f px");
    ImGui::SliderFloat("Radius scale", &s.radiusScale, 1.0f, 10000.0f, "x%.0f", ImGuiSliderFlags_Logarithmic);
    ImGui::SetItemTooltip("Inflate physical radii to make bodies visible (1 = true size).");

    ImGui::PopItemWidth();
    ImGui::End();
}

void Application::drawParticlesPanel()
{
    if (!ImGui::Begin("Particles"))
    {
        ImGui::End();
        return;
    }
    if (!simulation_)
    {
        ImGui::TextDisabled("No simulation.");
        ImGui::End();
        return;
    }
    auto& sim = *simulation_;
    auto const particles = sim.particles();
    double const G = sim.raw().G;
    if (viewport_.selected && *viewport_.selected >= particles.size())
        viewport_.selected.reset();

    ImGuiTableFlags const flags = ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersOuter | ImGuiTableFlags_ScrollY
        | ImGuiTableFlags_ScrollX | ImGuiTableFlags_Resizable;
    float const tableHeight = viewport_.selected ? ImGui::GetContentRegionAvail().y * 0.5f : 0.0f;
    if (ImGui::BeginTable("particles", 8, flags, ImVec2(0, tableHeight)))
    {
        ImGui::TableSetupScrollFreeze(2, 1);
        ImGui::TableSetupColumn("#", ImGuiTableColumnFlags_WidthFixed);
        ImGui::TableSetupColumn("Name", ImGuiTableColumnFlags_WidthFixed, ImGui::GetFontSize() * 6.0f);
        ImGui::TableSetupColumn("Mass");
        ImGui::TableSetupColumn("x");
        ImGui::TableSetupColumn("y");
        ImGui::TableSetupColumn("z");
        ImGui::TableSetupColumn("a");
        ImGui::TableSetupColumn("e");
        ImGui::TableHeadersRow();

        ImGuiListClipper clipper;
        clipper.Begin(static_cast<int>(particles.size()));
        while (clipper.Step())
        {
            for (int row = clipper.DisplayStart; row < clipper.DisplayEnd; ++row)
            {
                auto const i = static_cast<std::size_t>(row);
                auto const& p = particles[i];
                ImGui::TableNextRow();
                ImGui::TableNextColumn();
                ImGui::PushID(row);
                auto const color = sim.colorOf(i);
                ImGui::ColorButton("##c", ImVec4(color[0], color[1], color[2], 1.0f), ImGuiColorEditFlags_NoTooltip,
                    ImVec2(10, 10));
                ImGui::SameLine();
                if (ImGui::Selectable(std::to_string(row).c_str(), viewport_.selected == i,
                        ImGuiSelectableFlags_SpanAllColumns | ImGuiSelectableFlags_AllowDoubleClick))
                {
                    viewport_.selected = i;
                    if (ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left))
                        viewport_.follow(i);
                }
                ImGui::PopID();
                ImGui::TableNextColumn();
                auto const name = sim.nameOf(i);
                ImGui::TextUnformatted(name.data(), name.data() + name.size());
                ImGui::TableNextColumn();
                ImGui::Text("%.4g", p.m);
                ImGui::TableNextColumn();
                ImGui::Text("%.5g", p.x);
                ImGui::TableNextColumn();
                ImGui::Text("%.5g", p.y);
                ImGui::TableNextColumn();
                ImGui::Text("%.5g", p.z);
                int err = 1;
                reb_orbit orbit {};
                if (i > 0)
                    orbit = reb_orbit_from_particle_err(G, p, particles[0], &err);
                ImGui::TableNextColumn();
                if (err == 0)
                    ImGui::Text("%.5g", orbit.a);
                ImGui::TableNextColumn();
                if (err == 0)
                    ImGui::Text("%.4f", orbit.e);
            }
        }
        ImGui::EndTable();
    }

    if (viewport_.selected)
    {
        auto const i = *viewport_.selected;
        auto const& p = particles[i];
        ImGui::SeparatorText(std::format("#{} {}", i, sim.nameOf(i)).c_str());
        auto color = sim.colorOf(i);
        if (ImGui::ColorEdit3("Color", color.data(), ImGuiColorEditFlags_NoInputs))
            sim.setColor(i, color);
        ImGui::SameLine();
        if (ImGui::Button("Follow"))
            viewport_.follow(i);
        ImGui::SameLine();
        if (ImGui::Button("Remove"))
        {
            reb_simulation_remove_particle(&sim.raw(), i);
            viewport_.selected.reset();
            viewport_.clearTrails();
            if (viewport_.followedParticle >= sim.size())
                viewport_.setFrameCenter(FrameCenter::CenterOfMass);
            sim.resetConservationReference();
            log(LogMessage::Level::Info, std::format("Removed particle #{}; energy reference reset.", i));
            ImGui::End();
            return;
        }

        ImGui::Text("m = %.10g   r = %.6g", p.m, p.r);
        ImGui::Text("pos = (%.10g, %.10g, %.10g)", p.x, p.y, p.z);
        ImGui::Text("vel = (%.10g, %.10g, %.10g)", p.vx, p.vy, p.vz);
        if (i > 0)
        {
            int err = 0;
            auto const orbit = reb_orbit_from_particle_err(G, p, particles[0], &err);
            if (err == 0)
            {
                ImGui::TextDisabled("Osculating orbit relative to #0 %s", sim.nameOf(0).data());
                ImGui::Text("a = %.10g   e = %.8f   P = %.6g", orbit.a, orbit.e, orbit.P);
                ImGui::Text("inc = %.6f deg   Omega = %.6f deg", orbit.inc * radToDeg, orbit.Omega * radToDeg);
                ImGui::Text("omega = %.6f deg   f = %.6f deg", orbit.omega * radToDeg, orbit.f * radToDeg);
            }
        }
    }
    ImGui::End();
}

void Application::drawDiagnosticsPanel()
{
    if (!ImGui::Begin("Diagnostics"))
    {
        ImGui::End();
        return;
    }
    if (!simulation_)
    {
        ImGui::End();
        return;
    }
    ImGui::Text("Relative energy error |dE/E0|: %.3e", currentEnergyError_);
    ImGui::SameLine(0, 30);
    ImGui::Text("Relative angular momentum error: %.3e", currentAngularMomentumError_);
    if (simulation_->raw().track_energy_offset)
        ImGui::TextDisabled("Energy lost in mergers is accounted for (track_energy_offset).");

    if (diagnostics_.size() >= 2)
    {
        float const width = ImGui::GetContentRegionAvail().x;
        float const height = std::max(60.0f, (ImGui::GetContentRegionAvail().y - ImGui::GetFrameHeightWithSpacing()) / 2);
        auto plot = [&](char const* label, float DiagnosticSample::* member) {
            std::vector<float> values;
            values.reserve(diagnostics_.size());
            for (auto const& s : diagnostics_)
                values.push_back(s.*member);
            auto const [minIt, maxIt] = std::ranges::minmax_element(values);
            auto const overlay = std::format("{}  (t = {:.4g} .. {:.4g})", label, diagnostics_.front().time,
                diagnostics_.back().time);
            float const minValue = *minIt, maxValue = *maxIt;
            ImGui::PlotLines(std::format("##{}", label).c_str(), values.data(), static_cast<int>(values.size()), 0,
                overlay.c_str(), std::floor(minValue) - 0.5f, std::ceil(maxValue) + 0.5f, ImVec2(width, height));
        };
        plot("log10 |dE/E0|", &DiagnosticSample::log10EnergyError);
        plot("log10 |dL/L0|", &DiagnosticSample::log10AngularMomentumError);
    }
    ImGui::End();
}

void Application::drawExportPanel()
{
    if (!ImGui::Begin("Export"))
    {
        ImGui::End();
        return;
    }
    ImGui::PushItemWidth(-ImGui::GetFontSize() * 12.0f);
    auto reportResult = [this](std::expected<void, std::string> const& result, std::string success) {
        if (result)
            log(LogMessage::Level::Info, std::move(success));
        else
            log(LogMessage::Level::Error, result.error());
    };

    if (ImGui::BeginTabBar("export-tabs"))
    {
        if (ImGui::BeginTabItem("REBOUND file"))
        {
            ImGui::TextWrapped("Native REBOUND binary format: can be opened by the REBOUND Python and C libraries "
                               "(rebound.Simulation(\"file.bin\")).");
            ImGui::InputText("File", &binaryPath_);
            browseButton("##browseBinary", binaryPath_, BrowseMode::Save, "REBOUND binary", "bin");
            ImGui::BeginDisabled(!simulation_);
            if (ImGui::Button("Save (overwrite)") && simulation_)
                reportResult(simulation_->saveSnapshot(binaryPath_, true), std::format("Saved {}", binaryPath_));
            ImGui::SameLine();
            if (ImGui::Button("Append snapshot") && simulation_)
                reportResult(simulation_->saveSnapshot(binaryPath_, false),
                    std::format("Appended a snapshot to {}", binaryPath_));
            ImGui::EndDisabled();
            ImGui::SameLine();
            if (ImGui::Button("Open"))
                openReboundFile(binaryPath_);
            ImGui::SetItemTooltip("Loads the last snapshot of the file above. The setup becomes the loaded state.");
            if (fileDialog::available())
            {
                ImGui::SameLine();
                if (ImGui::Button("Open..."))
                {
                    if (browseButton(nullptr, binaryPath_, BrowseMode::Open, "REBOUND binary", "bin,sa"))
                        openReboundFile(binaryPath_);
                }
            }

            ImGui::SeparatorText("Simulationarchive (periodic snapshots)");
            ImGui::InputText("Archive file", &archivePath_);
            browseButton("##browseArchive", archivePath_, BrowseMode::Save, "Simulationarchive", "bin,sa");
            inputDoubleUnit("Interval##archive", archiveInterval_, timeUnit());
            if (simulation_ && simulation_->isArchiving())
            {
                ImGui::TextColored(okColor, "Recording to %s", simulation_->raw().simulationarchive_filename);
                if (ImGui::Button("Stop archive"))
                {
                    simulation_->stopArchive();
                    log(LogMessage::Level::Info, "Simulationarchive stopped.");
                }
            }
            else
            {
                ImGui::BeginDisabled(!simulation_);
                if (ImGui::Button("Start archive (overwrite)") && simulation_)
                    reportResult(simulation_->startArchive(archivePath_, archiveInterval_, true),
                        std::format("Recording a Simulationarchive to {}", archivePath_));
                ImGui::EndDisabled();
            }
            ImGui::EndTabItem();
        }

        if (ImGui::BeginTabItem("CSV"))
        {
            ImGui::TextWrapped("One row per particle and output time: t, index, name, m, r, x, y, z, vx, vy, vz "
                               "and optionally heliocentric orbital elements.");
            ImGui::InputText("File##csv", &csvPath_);
            browseButton("##browseCsv", csvPath_, BrowseMode::Save, "CSV", "csv");
            ImGui::Checkbox("Orbital elements", &csvOrbitalElements_);
            ImGui::BeginDisabled(!simulation_);
            if (ImGui::Button("Write current state") && simulation_)
                reportResult(writeCsvSnapshot(csvPath_, *simulation_, { .orbitalElements = csvOrbitalElements_ }),
                    std::format("Wrote {}", csvPath_));
            ImGui::EndDisabled();

            ImGui::SeparatorText("Time series");
            inputDoubleUnit("Interval##csv", csvInterval_, timeUnit());
            if (csv_.isOpen())
            {
                ImGui::TextColored(okColor, "Recording: %zu outputs written to %s", csv_.blocksWritten(),
                    csv_.path().string().c_str());
                if (ImGui::Button("Stop recording"))
                {
                    csv_.close();
                    log(LogMessage::Level::Info, std::format("CSV recording stopped ({} outputs).", csv_.blocksWritten()));
                }
            }
            else
            {
                ImGui::BeginDisabled(!simulation_);
                if (ImGui::Button("Start recording") && simulation_)
                    reportResult(csv_.open(csvPath_, csvInterval_, simulation_->time(),
                                     { .orbitalElements = csvOrbitalElements_ }),
                        std::format("Recording CSV to {}", csvPath_));
                ImGui::EndDisabled();
                ImGui::TextDisabled("The integration stops exactly on each output time.");
            }
            ImGui::EndTabItem();
        }

        if (ImGui::BeginTabItem("Code"))
        {
            ImGui::TextWrapped("Generate a standalone script that recreates the initial conditions with the REBOUND "
                               "library.");
            inputDoubleUnit("Integrate until", codeIntegrateUntil_, timeUnit());
            if (ImGui::Button("Python script"))
            {
                codeLanguage_ = 0;
                codeWindowOpen_ = true;
                code_.clear();
            }
            ImGui::SameLine();
            if (ImGui::Button("C program"))
            {
                codeLanguage_ = 1;
                codeWindowOpen_ = true;
                code_.clear();
            }
            ImGui::EndTabItem();
        }

        if (ImGui::BeginTabItem("Images / video"))
        {
            ImGui::InputText("Screenshot", &screenshotPath_);
            browseButton("##browseScreenshot", screenshotPath_, BrowseMode::Save, "PNG image", "png");
            if (ImGui::Button("Save screenshot"))
            {
                frames_.requestScreenshot(screenshotPath_);
                log(LogMessage::Level::Info, std::format("Screenshot saved to {}", screenshotPath_));
            }

            ImGui::SeparatorText("Frame sequence");
            ImGui::InputText("Directory", &framesDirectory_);
            browseButton("##browseFrames", framesDirectory_, BrowseMode::Folder);
            inputDoubleUnit("Time per frame", simTimePerFrame_, timeUnit());
            ImGui::SetItemTooltip("Simulated time between two frames, so that the video is smooth whatever the "
                                  "computation speed.");
            if (frames_.isRecording())
            {
                ImGui::TextColored(okColor, "Recording: %zu frames", frames_.framesWritten());
                if (ImGui::Button("Stop recording##frames"))
                {
                    frames_.stop();
                    log(LogMessage::Level::Info, std::format("Recorded {} frames.", frames_.framesWritten()));
                }
            }
            else
            {
                ImGui::BeginDisabled(!simulation_);
                if (ImGui::Button("Start recording##frames"))
                {
                    pendingFrameTarget_.reset();
                    reportResult(frames_.start(framesDirectory_, simTimePerFrame_),
                        std::format("Recording frames to {}/ (press Run)", framesDirectory_));
                }
                ImGui::EndDisabled();
            }
            if (frames_.framesWritten() > 0)
            {
                ImGui::TextDisabled("Make a video with:");
                auto command = frames_.ffmpegCommand();
                ImGui::InputText("##ffmpeg", &command, ImGuiInputTextFlags_ReadOnly);
                ImGui::SameLine();
                if (ImGui::Button("Copy"))
                    ImGui::SetClipboardText(command.c_str());
            }
            ImGui::EndTabItem();
        }
        ImGui::EndTabBar();
    }
    ImGui::PopItemWidth();
    ImGui::End();
}

void Application::drawCodeWindow()
{
    if (!codeWindowOpen_)
        return;
    ImGui::SetNextWindowSize(ImVec2(760, 600), ImGuiCond_FirstUseEver);
    if (!ImGui::Begin("Code export", &codeWindowOpen_))
    {
        ImGui::End();
        return;
    }

    bool regenerate = code_.empty();
    regenerate |= ImGui::RadioButton("Python", &codeLanguage_, 0);
    ImGui::SameLine();
    regenerate |= ImGui::RadioButton("C", &codeLanguage_, 1);
    ImGui::SameLine();
    regenerate |= ImGui::RadioButton("Initial conditions", &codeSource_, 0);
    ImGui::SameLine();
    ImGui::BeginDisabled(!simulation_);
    regenerate |= ImGui::RadioButton("Current state", &codeSource_, 1);
    ImGui::EndDisabled();
    ImGui::SameLine();
    regenerate |= ImGui::Button("Refresh");

    if (regenerate)
    {
        SimulationSetup const exported
            = codeSource_ == 1 && simulation_ ? simulation_->captureSetup(appliedSetup_) : setup_;
        CodeExportOptions const options { .integrateUntil = codeIntegrateUntil_ };
        code_ = codeLanguage_ == 0 ? exportPython(exported, options) : exportC(exported, options);
        codePath_ = codeLanguage_ == 0 ? "simulation.py" : "problem.c";
    }

    if (ImGui::Button("Copy to clipboard"))
        ImGui::SetClipboardText(code_.c_str());
    ImGui::SameLine();
    ImGui::SetNextItemWidth(ImGui::GetFontSize() * 16.0f);
    ImGui::InputText("##codePath", &codePath_);
    ImGui::SameLine();
    bool const python = codeLanguage_ == 0;
    // Choosing a file in the dialog saves directly.
    bool const browsed = browseButton("##browseCode", codePath_, BrowseMode::Save,
        python ? "Python script" : "C source", python ? "py" : "c");
    ImGui::SameLine();
    if (ImGui::Button("Save") || browsed)
    {
        std::ofstream file(codePath_);
        file << code_;
        if (file)
            log(LogMessage::Level::Info, std::format("Code saved to {}", codePath_));
        else
            log(LogMessage::Level::Error, std::format("Cannot write {}", codePath_));
    }

    ImGui::InputTextMultiline("##code", &code_, ImVec2(-1, -1), ImGuiInputTextFlags_ReadOnly);
    ImGui::End();
}

void Application::drawLogWindow()
{
    if (!showLog_)
        return;
    if (!ImGui::Begin("Log", &showLog_))
    {
        ImGui::End();
        return;
    }
    if (ImGui::Button("Clear"))
        log_.clear();
    ImGui::Separator();
    ImGui::BeginChild("log-scroll", ImVec2(0, 0), ImGuiChildFlags_None, ImGuiWindowFlags_HorizontalScrollbar);
    for (auto const& entry : log_)
    {
        auto const repeat = entry.repeat > 1 ? std::format(" (x{})", entry.repeat) : std::string();
        switch (entry.level)
        {
        case LogMessage::Level::Error:
            ImGui::TextColored(errorColor, "[error] %s%s", entry.text.c_str(), repeat.c_str());
            break;
        case LogMessage::Level::Warning:
            ImGui::TextColored(warningColor, "[warning] %s%s", entry.text.c_str(), repeat.c_str());
            break;
        case LogMessage::Level::Info:
            ImGui::Text("%s%s", entry.text.c_str(), repeat.c_str());
            break;
        }
    }
    if (scrollLogToBottom_)
    {
        ImGui::SetScrollHereY(1.0f);
        scrollLogToBottom_ = false;
    }
    ImGui::EndChild();
    ImGui::End();
}

void Application::drawAboutWindow()
{
    if (!showAbout_)
        return;
    if (ImGui::Begin("About rebound-gui", &showAbout_, ImGuiWindowFlags_AlwaysAutoResize))
    {
        ImGui::Text("rebound-gui %s", REBOUND_GUI_VERSION);
        ImGui::Text("A graphical interface for the REBOUND N-body code (version %s).", reb_version_str);
        ImGui::TextDisabled("Free software under the GNU GPL, version 3 or later. It comes with ABSOLUTELY NO "
                            "WARRANTY.");
        ImGui::Separator();
        ImGui::TextUnformatted("If you use REBOUND in scientific work, please cite the REBOUND papers:");
        ImGui::BulletText("Rein & Liu 2012, A&A 537, A128 (REBOUND)");
        ImGui::BulletText("Rein & Spiegel 2015, MNRAS 446, 1424 (IAS15)");
        ImGui::BulletText("Rein & Tamayo 2015, MNRAS 452, 376 (WHFast)");
        ImGui::BulletText("Rein et al. 2019, MNRAS 485, 5490 (MERCURIUS)");
        ImGui::BulletText("Lu, Hernandez & Rein 2024, MNRAS 533, 3708 (TRACE)");
    }
    ImGui::End();
}

} // namespace rgui

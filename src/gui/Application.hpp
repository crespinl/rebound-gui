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

#include "core/DataExport.hpp"
#include "core/Simulation.hpp"
#include "core/SimulationSetup.hpp"
#include "gui/FrameRecorder.hpp"
#include "gui/SetupPanel.hpp"
#include "gui/Viewport.hpp"

#include <nlohmann/json_fwd.hpp>

#include <chrono>
#include <cstdint>
#include <deque>
#include <filesystem>
#include <optional>
#include <string>
#include <vector>

namespace rgui
{

class Application
{
public:
    Application();

    // Build the whole user interface and advance the simulation. Call once per frame
    // between ImGui::NewFrame() and ImGui::Render().
    void frame();

    // Call after the frame was rendered, before swapping buffers (screenshots / video frames).
    void afterRender(int framebufferWidth, int framebufferHeight, float framebufferScaleX, float framebufferScaleY);

    bool wantsToQuit() const { return quitRequested_; }
    // Quit, after asking what to do with unsaved changes.
    void requestQuit();

    // Open a project (.rgproj) or a REBOUND binary file / Simulationarchive.
    bool openFile(std::filesystem::path const& path);
    // Save everything (setup, exact simulation state, view...) to a project file.
    bool saveProjectTo(std::filesystem::path const& path);
    // e.g. "orbits.rgproj* - REBOUND GUI"
    std::string windowTitle() const;

    // Used by the command line options.
    bool loadPreset(std::size_t index);
    void setRunning(bool running) { running_ = running && simulation_.has_value(); }
    // Simulated time per second; 0 means as fast as possible.
    void setSpeed(double speed)
    {
        maxSpeed_ = speed <= 0.0;
        if (speed > 0.0)
            speed_ = speed;
    }
    void setViewSettings(ViewSettings const& settings) { viewport_.settings = settings; }
    ViewSettings const& viewSettings() const { return viewport_.settings; }

private:
    // Simulation life cycle
    void rebuildSimulation();
    void loadSetup(SimulationSetup setup);
    // Replace the current simulation by one that was loaded from a file.
    void adoptSimulation(Simulation simulation, SimulationSetup setup, SimulationSetup appliedSetup);
    void stopRecordings();
    void advance();
    void sampleDiagnostics(bool force = false);
    void checkTimestep();
    void resetDiagnostics();
    void collectMessages();
    void log(LogMessage::Level level, std::string text);

    // Project files
    bool openProject(std::filesystem::path const& path);
    bool openReboundFile(std::filesystem::path const& path);
    void openDialog();
    bool saveProject();   // to the current path, or ask for one
    bool saveProjectAs(); // always ask
    // State of the interface stored in project files (view, playback, export settings...).
    nlohmann::json saveGuiState() const;
    void loadGuiState(nlohmann::json const& state);
    void markSaved();
    bool hasUnsavedChanges() const;
    // Ask about unsaved changes before `action` (runs it directly if there are none).
    enum class PendingAction
    {
        None,
        Quit,
        Open,
        NewFromPreset,
    };
    void runAfterSaveCheck(PendingAction action, std::size_t presetIndex = 0);
    void runPendingAction();
    void drawUnsavedChangesPopup();
    void drawPathPopup(); // asks for a project path when native dialogs are not available
    // "..." button next to a path field. Returns true if the path was changed.
    enum class BrowseMode
    {
        Open,
        Save,
        Folder,
    };
    bool browseButton(char const* id, std::string& path, BrowseMode mode, char const* filterName = nullptr,
        char const* filterSpec = nullptr);

    // UI
    void drawDockSpace();
    void drawMenuBar();
    void drawControlPanel();
    void drawViewSettings();
    void drawParticlesPanel();
    void drawDiagnosticsPanel();
    void drawExportPanel();
    void drawCodeWindow();
    void drawLogWindow();
    void drawAboutWindow();

    std::string_view lengthUnit() const;
    std::string_view timeUnit() const;

    // State
    SimulationSetup setup_;        // being edited
    SimulationSetup appliedSetup_; // the running simulation was built from this
    std::optional<Simulation> simulation_;
    std::string buildError_;
    SetupPanelState setupPanel_;
    Viewport viewport_;

    bool running_ = false;
    double speed_ = 1.0; // simulated time per real second
    bool maxSpeed_ = false;
    bool stopAtEnabled_ = false;
    double stopAt_ = 100.0;
    double measuredSpeed_ = 0.0;
    std::optional<double> pendingFrameTarget_; // used while recording a video
    std::optional<double> playbackClock_;      // simulated time the display should have reached

    struct DiagnosticSample
    {
        float time;
        float log10EnergyError;
        float log10AngularMomentumError;
    };
    std::vector<DiagnosticSample> diagnostics_;
    std::chrono::steady_clock::time_point lastSample_ {};
    double currentEnergyError_ = 0.0;
    double currentAngularMomentumError_ = 0.0;
    std::optional<double> logDtAverage_; // running average of log(timestep)
    bool timestepWarned_ = false;

    std::deque<LogMessage> log_;
    bool scrollLogToBottom_ = false;

    // Export state
    std::string binaryPath_ = "simulation.bin";
    std::string archivePath_ = "archive.bin";
    double archiveInterval_ = 1.0;
    std::string csvPath_ = "simulation.csv";
    double csvInterval_ = 1.0;
    bool csvOrbitalElements_ = true;
    CsvRecorder csv_;
    std::string framesDirectory_ = "frames";
    double simTimePerFrame_ = 0.01;
    std::string screenshotPath_ = "screenshot.png";
    FrameRecorder frames_;

    bool codeWindowOpen_ = false;
    int codeLanguage_ = 0; // 0 = Python, 1 = C
    int codeSource_ = 0;   // 0 = initial conditions, 1 = current state
    double codeIntegrateUntil_ = 100.0;
    std::string code_;
    std::string codePath_;

    // Project file
    std::optional<std::filesystem::path> projectPath_;
    struct SavedState
    {
        SimulationSetup setup;
        SimulationSetup appliedSetup;
        std::uint64_t steps = 0;
        double time = 0.0;
        std::size_t particles = 0;
    };
    SavedState saved_;
    PendingAction pendingAction_ = PendingAction::None;
    std::size_t pendingPreset_ = 0;
    bool openUnsavedPopup_ = false;
    std::string typedProjectPath_; // used when native dialogs are not available
    bool openPathPopup_ = false;
    bool pathPopupSaves_ = false;

    bool showLog_ = true;
    bool showAbout_ = false;
    bool showImGuiDemo_ = false;
    bool resetLayout_ = false;
    int focusDefaultTabs_ = 0; // frames before selecting the default tabs of a new layout
    bool quitRequested_ = false;
};

} // namespace rgui

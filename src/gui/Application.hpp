#pragma once

#include "core/DataExport.hpp"
#include "core/Simulation.hpp"
#include "core/SimulationSetup.hpp"
#include "gui/FrameRecorder.hpp"
#include "gui/SetupPanel.hpp"
#include "gui/Viewport.hpp"

#include <chrono>
#include <deque>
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
    void advance();
    void sampleDiagnostics(bool force = false);
    void checkTimestep();
    void resetDiagnostics();
    void collectMessages();
    void log(LogMessage::Level level, std::string text);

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

    bool showLog_ = true;
    bool showAbout_ = false;
    bool showImGuiDemo_ = false;
    bool resetLayout_ = false;
    int focusDefaultTabs_ = 0; // frames before selecting the default tabs of a new layout
    bool quitRequested_ = false;
};

} // namespace rgui

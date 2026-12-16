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
    void after_render(int framebuffer_width, int framebuffer_height, float framebuffer_scale_x, float framebuffer_scale_y);

    bool wants_to_quit() const { return m_quit_requested; }
    // Quit, after asking what to do with unsaved changes.
    void request_quit();

    // Open a project (.rgproj) or a REBOUND binary file / Simulationarchive.
    bool open_file(std::filesystem::path const& path);
    // Save everything (setup, exact simulation state, view...) to a project file.
    bool save_project_to(std::filesystem::path const& path);
    // e.g. "orbits.rgproj* - REBOUND GUI"
    std::string window_title() const;

    // Used by the command line options.
    bool load_preset(std::size_t index);
    // Starting is refused (and logged) while the setup has errors.
    void set_running(bool running);
    // Simulated time per second; 0 means as fast as possible.
    void set_speed(double speed)
    {
        m_max_speed = speed <= 0.0;
        if (speed > 0.0)
            m_speed = speed;
    }
    void set_view_settings(ViewSettings const& settings) { m_viewport.settings = settings; }
    ViewSettings const& view_settings() const { return m_viewport.settings; }

private:
    // Simulation life cycle
    void rebuild_simulation();
    void load_setup(SimulationSetup setup);
    // Replace the current simulation by one that was loaded from a file.
    // Returns the simulation now owned by the application.
    Simulation& adopt_simulation(Simulation simulation, SimulationSetup setup, SimulationSetup applied_setup);
    void stop_recordings();
    void advance();
    // Make the simulation and the recordings follow m_backward (falls back to
    // forward if the integrator cannot integrate backward).
    void apply_direction();
    void step_once(); // a single step in the current direction
    // Why the simulation cannot be started or stepped: no simulation, or errors
    // in the setup (the simulation shown would not match the Setup panel).
    std::optional<std::string> start_blocker() const;
    void toggle_running() { set_running(!m_running); }
    void sample_diagnostics(bool force = false);
    void check_timestep();
    void reset_diagnostics();
    void collect_messages();
    void log(LogMessage::Level level, std::string text);

    // Project files
    bool open_project(std::filesystem::path const& path);
    bool open_rebound_file(std::filesystem::path const& path);
    void open_dialog();
    bool save_project();   // to the current path, or ask for one
    bool save_project_as(); // always ask
    // State of the interface stored in project files (view, playback, export settings...).
    nlohmann::json save_gui_state() const;
    void load_gui_state(nlohmann::json const& state);
    void mark_saved();
    bool has_unsaved_changes() const;
    // Ask about unsaved changes before `action` (runs it directly if there are none).
    enum class PendingAction
    {
        None,
        Quit,
        Open,
        NewFromPreset,
    };
    void run_after_save_check(PendingAction action, std::size_t preset_index = 0);
    void run_pending_action();
    void draw_unsaved_changes_popup();
    void draw_path_popup(); // asks for a project path when native dialogs are not available
    // "..." button next to a path field. Returns true if the path was changed.
    enum class BrowseMode
    {
        Open,
        Save,
        Folder,
    };
    bool browse_button(char const* id, std::string& path, BrowseMode mode, char const* filter_name = nullptr,
        char const* filter_spec = nullptr);

    // UI
    void draw_dock_space();
    void draw_menu_bar();
    void draw_control_panel();
    void draw_view_settings();
    void draw_particles_panel();
    void draw_diagnostics_panel();
    void draw_export_panel();
    void draw_code_window();
    void draw_log_window();
    void draw_about_window();

    std::string_view length_unit() const;
    std::string_view time_unit() const;

    // State
    SimulationSetup m_setup;        // being edited
    SimulationSetup m_applied_setup; // the running simulation was built from this
    std::optional<Simulation> m_simulation;
    std::string m_build_error;
    SetupPanelState m_setup_panel;
    Viewport m_viewport;

    bool m_running = false;
    static constexpr double default_speed = 1.0;
    double m_speed = default_speed; // simulated time per real second
    bool m_max_speed = false;
    bool m_backward = false; // integrate backward in time (negative timestep)
    bool m_stop_at_enabled = false;
    double m_stop_at = 100.0;
    bool m_pause_on_single_particle = true;
    double m_measured_speed = 0.0;
    struct SpeedWindow
    {
        double simulated = 0.0; // simulated time integrated during the window
        double real = 0.0;      // real seconds
    } m_speed_window;
    std::optional<double> m_pending_frame_target; // used while recording a video
    std::optional<double> m_playback_clock;      // simulated time the display should have reached

    struct DiagnosticSample
    {
        float time;
        float log10_energy_error;
        float log10_angular_momentum_error;
        float megno; // NaN when the simulation does not compute it
        // Shearing sheet only (NaN otherwise).
        float velocity_dispersion;
        float rms_height;
    };
    std::vector<DiagnosticSample> m_diagnostics;
    std::chrono::steady_clock::time_point m_last_sample {};
    double m_current_energy_error = 0.0;
    double m_current_angular_momentum_error = 0.0;
    double m_current_megno = 0.0;
    double m_current_lyapunov = 0.0;
    Simulation::SheetStatistics m_current_sheet {};
    std::optional<double> m_log_dt_average; // running average of log(timestep)
    bool m_timestep_warned = false;

    std::deque<LogMessage> m_log;
    bool m_scroll_log_to_bottom = false;
    std::string m_log_context_line; // the log entry right-clicked to open the context menu

    // Export state
    std::string m_binary_path = "simulation.bin";
    std::string m_archive_path = "archive.bin";
    double m_archive_interval = 1.0;
    std::string m_csv_path = "simulation.csv";
    double m_csv_interval = 1.0;
    bool m_csv_orbital_elements = true;
    CsvRecorder m_csv;
    std::string m_frames_directory = "frames";
    double m_sim_time_per_frame = 0.01;
    std::string m_screenshot_path = "screenshot.png";
    FrameRecorder m_frames;

    bool m_code_window_open = false;
    int m_code_language = 0; // 0 = Python, 1 = C
    int m_code_source = 0;   // 0 = initial conditions, 1 = current state
    double m_code_integrate_until = 100.0;
    std::string m_code;
    std::string m_code_path;

    // Project file
    std::optional<std::filesystem::path> m_project_path;
    struct SavedState
    {
        SimulationSetup setup;
        SimulationSetup applied_setup;
        std::uint64_t steps = 0;
        double time = 0.0;
        std::size_t particles = 0;
    };
    SavedState m_saved;
    PendingAction m_pending_action = PendingAction::None;
    std::size_t m_pending_preset = 0;
    bool m_open_unsaved_popup = false;
    std::string m_typed_project_path; // used when native dialogs are not available
    bool m_open_path_popup = false;
    bool m_path_popup_saves = false;

    bool m_show_log = true;
    bool m_show_about = false;
    bool m_show_im_gui_demo = false;
    bool m_reset_layout = false;
    int m_focus_default_tabs = 0; // frames before selecting the default tabs of a new layout
    bool m_quit_requested = false;
};

} // namespace rgui

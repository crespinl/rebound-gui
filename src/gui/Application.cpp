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
#include "gui/Widgets.hpp"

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

constexpr std::size_t max_log_entries = 500;
constexpr std::size_t max_diagnostic_samples = 4000;
constexpr auto diagnostic_period = 100ms;
constexpr double rad_to_deg = 180.0 / std::numbers::pi;

ImVec4 const error_color { 1.0f, 0.45f, 0.4f, 1.0f };
ImVec4 const warning_color { 1.0f, 0.8f, 0.35f, 1.0f };
ImVec4 const ok_color { 0.5f, 0.85f, 0.5f, 1.0f };

float safe_log10(double value)
{
    return static_cast<float>(std::log10(std::max(value, 1e-17)));
}

// One log entry as shown and copied, e.g. "[warning] Timestep collapsed (x3)".
std::string log_line(LogMessage const& entry)
{
    std::string_view const prefix = entry.level == LogMessage::Level::Error ? "[error] "
        : entry.level == LogMessage::Level::Warning                       ? "[warning] "
                                                                          : "";
    std::string line = std::format("{}{}", prefix, entry.text);
    if (entry.repeat > 1)
        line += std::format(" (x{})", entry.repeat);
    return line;
}

void text_wrapped_colored(ImVec4 const& color, std::string_view text)
{
    ImGui::PushStyleColor(ImGuiCol_Text, color);
    ImGui::TextWrapped("%.*s", static_cast<int>(text.size()), text.data());
    ImGui::PopStyleColor();
}

} // namespace

Application::Application()
{
    load_setup(presets().front().make());
    mark_saved();
}

bool Application::load_preset(std::size_t index)
{
    auto const list = presets();
    if (index >= list.size())
        return false;
    m_setup_panel.preset_index = static_cast<int>(index);
    load_setup(list[index].make());
    if (list[index].playback_speed > 0.0)
    {
        m_speed = list[index].playback_speed;
        m_max_speed = false;
    }
    m_project_path.reset();
    mark_saved();
    return true;
}

// ---------------------------------------------------------------------------
// Simulation life cycle
// ---------------------------------------------------------------------------

void Application::load_setup(SimulationSetup setup)
{
    m_setup = std::move(setup);
    m_running = false;
    m_setup_panel.selected_body.reset();
    m_viewport.selected.reset();
    m_viewport.set_frame_center(FrameCenter::CenterOfMass);
    rebuild_simulation();
    if (m_simulation)
        m_viewport.frame_all(*m_simulation);
}

void Application::rebuild_simulation()
{
    auto result = Simulation::create(m_setup);
    if (!result)
    {
        // Keep showing the last valid simulation; the error is displayed in the control panel.
        m_build_error = result.error();
        return;
    }
    m_build_error.clear();
    stop_recordings();
    m_simulation = std::move(*result);
    m_applied_setup = m_setup;
    m_viewport.clear_trails();
    if (m_viewport.selected && *m_viewport.selected >= m_simulation->size())
        m_viewport.selected.reset();
    if (m_viewport.followed_particle >= m_simulation->size())
        m_viewport.set_frame_center(FrameCenter::CenterOfMass);
    m_viewport.record_trails(*m_simulation);
    reset_diagnostics();
    collect_messages();
}

void Application::stop_recordings()
{
    if (m_csv.is_open())
    {
        m_csv.close();
        log(LogMessage::Level::Info, "CSV recording stopped (simulation was replaced).");
    }
    if (m_frames.is_recording())
    {
        m_frames.stop();
        log(LogMessage::Level::Info, "Frame recording stopped (simulation was replaced).");
    }
    m_pending_frame_target.reset();
    m_playback_clock.reset();
}

Simulation& Application::adopt_simulation(Simulation simulation, SimulationSetup setup, SimulationSetup applied_setup)
{
    m_running = false;
    stop_recordings();
    m_setup = std::move(setup);
    m_applied_setup = std::move(applied_setup);
    auto& adopted = m_simulation.emplace(std::move(simulation));
    m_backward = adopted.integrates_backward(); // saved states keep their direction of time
    m_build_error.clear();
    m_setup_panel.selected_body.reset();
    m_viewport.selected.reset();
    m_viewport.set_frame_center(FrameCenter::CenterOfMass);
    m_viewport.record_trails(adopted);
    m_viewport.frame_all(adopted);
    reset_diagnostics();
    collect_messages();
    return adopted;
}

void Application::advance()
{
    if (!m_running || !m_simulation)
    {
        m_measured_speed = 0.0;
        m_speed_window = {};
        m_playback_clock.reset();
        return;
    }
    apply_direction();
    auto& sim = *m_simulation;
    auto const& io = ImGui::GetIO();
    double const t0 = sim.time();
    std::size_t const n0 = sim.size();
    double const direction = m_backward ? -1.0 : 1.0;
    // Capped: after a long frame (e.g. a file dialog was open), the simulation
    // does not try to catch up.
    double const real_dt = std::clamp(static_cast<double>(io.DeltaTime), 1e-4, 0.1);

    double target = 0.0;
    std::chrono::duration<double> budget = 15ms; // keeps the interface at ~60 fps
    if (m_frames.is_recording())
    {
        // Video: every recorded frame advances by the same simulated time.
        if (!m_pending_frame_target)
            m_pending_frame_target = t0 + direction * m_frames.sim_time_per_frame();
        target = *m_pending_frame_target;
        budget = 250ms;
    }
    else if (m_max_speed)
    {
        target = direction * std::numeric_limits<double>::infinity();
        budget = 30ms;
    }
    else
    {
        // Persistent clock: when a step overshoots, the following frames wait for
        // the clock to catch up instead of drifting faster than requested.
        if (!m_playback_clock)
            m_playback_clock = t0;
        *m_playback_clock += direction * m_speed * real_dt;
        target = *m_playback_clock;
    }
    // The stop time only applies when it is ahead in the direction of time.
    std::optional<double> stop_time;
    if (m_stop_at_enabled && direction * (m_stop_at - t0) >= 0.0)
    {
        stop_time = m_stop_at;
        target = m_backward ? std::max(target, m_stop_at) : std::min(target, m_stop_at);
    }

    // Trails are sampled during the integration (not once per frame) so that
    // they stay smooth whatever the speed.
    m_viewport.update_trail_sampling(sim);
    AdvanceOptions options;
    options.max_batch_span = m_viewport.trail_sample_interval();
    if (m_viewport.settings.show_trails)
        options.after_batch = [this](Simulation const& s) { return m_viewport.sample_trails(s); };

    auto const deadline = std::chrono::steady_clock::now() + budget;
    while (true)
    {
        // Land exactly on CSV output times and on the stop time.
        double goal = target;
        bool exact = stop_time && goal == *stop_time;
        if (auto const next = m_csv.next_output_time(); next && direction * (*next - goal) <= 0.0)
        {
            goal = *next;
            exact = true;
        }
        auto const remaining = deadline - std::chrono::steady_clock::now();
        if (remaining <= 0s)
            break;
        options.exact = exact;
        auto const result = sim.advance_to(goal, remaining, options);
        m_csv.record_if_due(sim);
        if (!result.reached_target || sim.has_stopped() || goal == target)
            break;
    }

    // Too slow to follow the requested speed: drop the backlog rather than accumulate it.
    if (m_playback_clock && direction * (sim.time() - *m_playback_clock) < 0.0)
        m_playback_clock = sim.time();
    if (m_frames.is_recording() || m_max_speed)
        m_playback_clock.reset();

    if (m_frames.is_recording() && m_pending_frame_target
        && direction * (sim.time() - *m_pending_frame_target) >= 0.0)
    {
        m_frames.mark_frame_ready();
        m_pending_frame_target.reset();
    }
    if (sim.time() != t0)
        m_viewport.record_trails(sim);

    // Measured over windows of at least half a second: with long timesteps,
    // most frames do not integrate (they wait for the playback clock).
    m_speed_window.simulated += std::abs(sim.time() - t0);
    m_speed_window.real += real_dt;
    if (m_speed_window.real >= 0.5)
    {
        m_measured_speed = m_speed_window.simulated / m_speed_window.real;
        m_speed_window = {};
    }

    if (stop_time && direction * (sim.time() - *stop_time) >= 0.0)
    {
        m_running = false;
        log(LogMessage::Level::Info, std::format("Reached the stop time t = {}.", sim.time()));
    }
    if (sim.has_stopped())
    {
        m_running = false;
        log(LogMessage::Level::Warning,
            std::format("{} at t = {}.", Simulation::describe_status(sim.status()), sim.time()));
    }
    // Only on the transition, so that the user can still resume with a single particle.
    if (m_pause_on_single_particle && n0 > 1 && sim.size() <= 1)
    {
        m_running = false;
        log(LogMessage::Level::Info,
            std::format("Paused: {} particle{} left at t = {}.", sim.size(), sim.size() == 1 ? "" : "s", sim.time()));
    }
    check_timestep();
    sample_diagnostics();
}

void Application::apply_direction()
{
    if (!m_simulation)
        return;
    if (auto const reason = m_simulation->backward_unsupported_reason(); m_backward && reason)
    {
        m_backward = false;
        log(LogMessage::Level::Warning, std::format("{} Integrating forward.", *reason));
    }
    if (m_simulation->integrates_backward() != m_backward)
    {
        m_simulation->set_backward(m_backward);
        // Targets computed for the other direction are meaningless now.
        m_playback_clock.reset();
        m_pending_frame_target.reset();
    }
    m_csv.set_backward(m_backward, m_simulation->time());
}

std::optional<std::string> Application::start_blocker() const
{
    if (!m_simulation)
        return "there is no simulation";
    if (auto const issues = m_setup.validate(); !issues.empty())
        return std::format("the setup has {} error{} (see the Simulation panel).", issues.size(),
            issues.size() == 1 ? "" : "s");
    if (!m_build_error.empty())
        return "the setup cannot be built (see the Simulation panel).";
    return std::nullopt;
}

void Application::set_running(bool running)
{
    if (!running || m_running)
    {
        m_running = running && m_simulation.has_value();
        return;
    }
    if (auto const reason = start_blocker())
    {
        log(LogMessage::Level::Warning, std::format("Cannot run: {}", *reason));
        return;
    }
    m_running = true;
}

void Application::step_once()
{
    if (auto const reason = start_blocker())
    {
        log(LogMessage::Level::Warning, std::format("Cannot step: {}", *reason));
        return;
    }
    apply_direction();
    m_simulation->step();
    m_csv.record_if_due(*m_simulation);
    m_viewport.record_trails(*m_simulation);
    sample_diagnostics(true);
}

void Application::check_timestep()
{
    // Adaptive integrators can get stuck with a vanishing timestep (e.g. IAS15's
    // PRS23 criterion when an acceleration passes through zero). Compare the
    // current timestep with its running (geometric) average and warn once.
    if (!m_simulation || m_timestep_warned)
        return;
    double const dt = std::abs(m_simulation->raw().dt);
    if (!(dt > 0.0) || !std::isfinite(dt))
        return;
    double const log_dt = std::log(dt);
    if (!m_log_dt_average)
    {
        m_log_dt_average = log_dt;
        return;
    }
    constexpr double collapse_factor = 1e-4;
    if (log_dt < *m_log_dt_average + std::log(collapse_factor))
    {
        m_timestep_warned = true;
        std::string advice;
        if (m_simulation->current_integrator() == IntegratorType::IAS15)
            advice = " With IAS15, try the 'Global' timestep criterion (Setup > Integrator) or a minimum timestep.";
        log(LogMessage::Level::Warning,
            std::format("The timestep dropped to {:.3g} at t = {:.6g} (typically {:.3g}): the simulation will be very "
                        "slow.{}",
                dt, m_simulation->time(), std::exp(*m_log_dt_average), advice));
        return;
    }
    m_log_dt_average = 0.95 * *m_log_dt_average + 0.05 * log_dt;
}

void Application::reset_diagnostics()
{
    m_diagnostics.clear();
    m_measured_speed = 0.0;
    m_speed_window = {};
    m_log_dt_average.reset();
    m_timestep_warned = false;
    sample_diagnostics(true);
}

void Application::sample_diagnostics(bool force)
{
    if (!m_simulation)
        return;
    auto const now = std::chrono::steady_clock::now();
    if (!force && now - m_last_sample < diagnostic_period)
        return;
    m_last_sample = now;

    // The energy is O(N^2) and not conserved in a shearing sheet.
    bool const sheet = m_simulation->is_shearing_sheet();
    m_current_energy_error = sheet ? std::numeric_limits<double>::quiet_NaN() : m_simulation->relative_energy_error();
    m_current_angular_momentum_error
        = sheet ? std::numeric_limits<double>::quiet_NaN() : m_simulation->relative_angular_momentum_error();
    m_current_sheet = sheet ? m_simulation->sheet_statistics() : Simulation::SheetStatistics {};
    m_current_megno = m_simulation->megno();
    m_current_lyapunov = m_simulation->lyapunov();
    auto const t = static_cast<float>(m_simulation->time());
    if (!m_diagnostics.empty() && m_diagnostics.back().time == t)
        return;
    float const megno = m_simulation->computes_megno() ? static_cast<float>(m_current_megno)
                                                       : std::numeric_limits<float>::quiet_NaN();
    float const nan = std::numeric_limits<float>::quiet_NaN();
    m_diagnostics.push_back({ t, safe_log10(m_current_energy_error), safe_log10(m_current_angular_momentum_error),
        megno, sheet ? static_cast<float>(m_current_sheet.velocity_dispersion) : nan,
        sheet ? static_cast<float>(m_current_sheet.rms_height) : nan });
    if (m_diagnostics.size() > max_diagnostic_samples)
    {
        // Decimate: keep every other sample so the plot covers the whole run.
        std::vector<DiagnosticSample> kept;
        kept.reserve(m_diagnostics.size() / 2 + 1);
        for (std::size_t i = 0; i < m_diagnostics.size(); i += 2)
            kept.push_back(m_diagnostics[i]);
        m_diagnostics = std::move(kept);
    }
}

void Application::collect_messages()
{
    if (!m_simulation)
        return;
    for (auto& message : m_simulation->drain_messages())
        log(message.level, "REBOUND: " + message.text);
}

void Application::log(LogMessage::Level level, std::string text)
{
    if (!m_log.empty() && m_log.back().level == level && m_log.back().text == text)
    {
        ++m_log.back().repeat;
        return;
    }
    m_log.push_back({ level, std::move(text) });
    while (m_log.size() > max_log_entries)
        m_log.pop_front();
    m_scroll_log_to_bottom = true;
    if (level != LogMessage::Level::Info)
        m_show_log = true;
}

std::string_view Application::length_unit() const
{
    return unit_info(m_applied_setup.units).length;
}

std::string_view Application::time_unit() const
{
    return unit_info(m_applied_setup.units).time;
}

// ---------------------------------------------------------------------------
// Frame
// ---------------------------------------------------------------------------

void Application::frame()
{
    auto const& io = ImGui::GetIO();
    if (!io.WantTextInput && ImGui::IsKeyPressed(ImGuiKey_Space, false) && m_simulation)
        toggle_running();

    draw_menu_bar();
    draw_dock_space();

    auto const setup_result = draw_setup_panel(m_setup, m_setup_panel);
    if (setup_result.preset_requested)
    {
        run_after_save_check(PendingAction::NewFromPreset, *setup_result.preset_requested);
    }
    else if (setup_result.changed)
    {
        // Live preview: while nothing was integrated yet, edits rebuild the simulation immediately.
        bool const pristine = !m_simulation || m_simulation->steps_done() == 0;
        if (!m_running && pristine)
            rebuild_simulation();
    }

    advance();

    m_viewport.length_unit = length_unit();
    m_viewport.time_unit = time_unit();
    m_viewport.draw(m_simulation ? &*m_simulation : nullptr);

    draw_control_panel();
    draw_view_settings();
    draw_particles_panel();
    draw_diagnostics_panel();
    draw_export_panel();
    draw_code_window();
    draw_log_window();
    draw_about_window();
    draw_unsaved_changes_popup();
    draw_path_popup();

    // A docked tab is selected when its window gets focus, one window per frame.
    if (m_focus_default_tabs > 0)
    {
        static constexpr std::array focus_order { "Viewport", "Simulation", "Diagnostics" };
        auto const index = static_cast<std::size_t>(--m_focus_default_tabs);
        if (index < focus_order.size())
            ImGui::SetWindowFocus(focus_order[index]);
    }

    collect_messages();
}

void Application::after_render(int framebuffer_width, int framebuffer_height, float scale_x, float scale_y)
{
    auto const min = m_viewport.canvas_min();
    auto const max = m_viewport.canvas_max();
    PixelRect rect;
    rect.x = std::clamp(static_cast<int>(std::lround(min.x * scale_x)), 0, framebuffer_width);
    rect.y = std::clamp(static_cast<int>(std::lround(min.y * scale_y)), 0, framebuffer_height);
    rect.width = std::clamp(static_cast<int>(std::lround(max.x * scale_x)), 0, framebuffer_width) - rect.x;
    rect.height = std::clamp(static_cast<int>(std::lround(max.y * scale_y)), 0, framebuffer_height) - rect.y;
    if (auto error = m_frames.capture(rect, framebuffer_height))
        log(LogMessage::Level::Error, std::move(*error));
}

// ---------------------------------------------------------------------------
// Layout
// ---------------------------------------------------------------------------

void Application::draw_dock_space()
{
    ImGuiViewport const* main_viewport = ImGui::GetMainViewport();
    ImGuiID const dockspace = ImGui::GetID("MainDockSpace");

    if (m_reset_layout || !ImGui::DockBuilderGetNode(dockspace))
    {
        m_reset_layout = false;
        ImGui::DockBuilderRemoveNode(dockspace);
        ImGui::DockBuilderAddNode(dockspace, ImGuiDockNodeFlags_DockSpace);
        ImGui::DockBuilderSetNodeSize(dockspace, main_viewport->WorkSize);

        ImGuiID center = dockspace;
        ImGuiID const left = ImGui::DockBuilderSplitNode(center, ImGuiDir_Left, 0.25f, nullptr, &center);
        ImGuiID right = ImGui::DockBuilderSplitNode(center, ImGuiDir_Right, 0.30f, nullptr, &center);
        ImGuiID const right_bottom = ImGui::DockBuilderSplitNode(right, ImGuiDir_Down, 0.45f, nullptr, &right);
        ImGuiID const bottom = ImGui::DockBuilderSplitNode(center, ImGuiDir_Down, 0.28f, nullptr, &center);

        ImGui::DockBuilderDockWindow("Setup", left);
        ImGui::DockBuilderDockWindow("Simulation", right);
        ImGui::DockBuilderDockWindow("View", right);
        ImGui::DockBuilderDockWindow("Particles", right_bottom);
        ImGui::DockBuilderDockWindow("Diagnostics", bottom);
        ImGui::DockBuilderDockWindow("Export", bottom);
        ImGui::DockBuilderDockWindow("Log", bottom);
        ImGui::DockBuilderDockWindow("Viewport", center);
        ImGui::DockBuilderFinish(dockspace);
        m_focus_default_tabs = 5; // windows must be docked before they can be focused
    }
    ImGui::DockSpaceOverViewport(dockspace, main_viewport);
}

void Application::draw_menu_bar()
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
                    run_after_save_check(PendingAction::NewFromPreset, static_cast<std::size_t>(index));
                ImGui::SetItemTooltip("%s", preset.description.data());
            }
            ImGui::EndMenu();
        }
        ImGui::Separator();
        if (ImGui::MenuItem("Open...", "Ctrl+O"))
            run_after_save_check(PendingAction::Open);
        ImGui::SetItemTooltip("Open a project (.%s) or a REBOUND binary file.", project_extension.data());
        if (ImGui::MenuItem("Save project", "Ctrl+S"))
            save_project();
        if (ImGui::MenuItem("Save project as...", "Ctrl+Shift+S"))
            save_project_as();
        ImGui::SetItemTooltip("Projects keep the setup, the exact state of the simulation (it continues bit for "
                              "bit), the view and the export settings.");
        ImGui::Separator();
        if (ImGui::MenuItem("REBOUND files, CSV, video..."))
            ImGui::SetWindowFocus("Export");
        if (ImGui::MenuItem("Export as Python..."))
        {
            m_code_language = 0;
            m_code_window_open = true;
            m_code.clear();
        }
        if (ImGui::MenuItem("Export as C..."))
        {
            m_code_language = 1;
            m_code_window_open = true;
            m_code.clear();
        }
        ImGui::Separator();
        if (ImGui::MenuItem("Quit", "Ctrl+Q"))
            request_quit();
        ImGui::EndMenu();
    }
    if (ImGui::BeginMenu("Simulation"))
    {
        bool const can_start = !start_blocker();
        if (ImGui::MenuItem(m_running ? "Pause" : "Run", "Space", false, m_running || can_start))
            toggle_running();
        if (ImGui::MenuItem("Step", nullptr, false, can_start && !m_running))
            step_once();
        bool const can_reverse = m_simulation && m_simulation->supports_backward();
        if (ImGui::MenuItem("Integrate backward", nullptr, &m_backward, can_reverse))
            apply_direction();
        if (ImGui::MenuItem("Reset to initial conditions"))
        {
            m_running = false;
            rebuild_simulation();
        }
        ImGui::EndMenu();
    }
    if (ImGui::BeginMenu("View"))
    {
        ImGui::MenuItem("Log", nullptr, &m_show_log);
        ImGui::Separator();
        if (ImGui::MenuItem("Reset window layout"))
            m_reset_layout = true;
        ImGui::EndMenu();
    }
    if (ImGui::BeginMenu("Help"))
    {
        if (ImGui::MenuItem("About"))
            m_show_about = true;
        ImGui::EndMenu();
    }
    if (ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiKey_Q))
        request_quit();
    if (ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiKey_O))
        run_after_save_check(PendingAction::Open);
    if (ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiKey_S))
        save_project();
    if (ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiMod_Shift | ImGuiKey_S))
        save_project_as();
    ImGui::EndMainMenuBar();
}

// ---------------------------------------------------------------------------
// Panels
// ---------------------------------------------------------------------------

void Application::draw_control_panel()
{
    if (!ImGui::Begin("Simulation"))
    {
        ImGui::End();
        return;
    }
    ImGui::PushItemWidth(-ImGui::GetFontSize() * 9.0f);

    ImGui::TextUnformatted(m_applied_setup.title.c_str());
    if (m_simulation)
    {
        auto const& r = m_simulation->raw();
        ImGui::Text("t = %.10g %.*s", r.t, static_cast<int>(time_unit().size()), time_unit().data());
        ImGui::SameLine();
        if (m_simulation->has_stopped())
            ImGui::TextColored(error_color, "(%s)", Simulation::describe_status(m_simulation->status()).data());
        else
            ImGui::TextColored(m_running ? ok_color : warning_color, "(%s%s)", m_running ? "running" : "paused",
                m_backward ? ", backward" : "");
    }

    // Transport controls. A running simulation can always be paused, but it
    // cannot be started while the setup has errors.
    auto const blocker = start_blocker();
    ImGui::BeginDisabled(!m_simulation);
    ImGui::BeginDisabled(!m_running && blocker.has_value());
    auto const blocked_tooltip = [&] {
        if (!m_running && blocker && m_simulation)
            ImGui::SetItemTooltip("Cannot run: %s", blocker->c_str());
    };
    if (ImGui::Button(m_running ? "Pause" : "Run", ImVec2(ImGui::GetFontSize() * 5.0f, 0)))
        toggle_running();
    blocked_tooltip();
    ImGui::SameLine();
    ImGui::BeginDisabled(m_running);
    if (ImGui::Button("Step"))
        step_once();
    blocked_tooltip();
    ImGui::EndDisabled();
    ImGui::EndDisabled();
    ImGui::SameLine();
    if (ImGui::Button("Reset"))
    {
        m_running = false;
        rebuild_simulation();
    }
    ImGui::SetItemTooltip("Rebuild the simulation from the initial conditions of the Setup panel.");
    ImGui::EndDisabled();

    // Setup state
    auto const issues = m_setup.validate();
    for (auto const& issue : issues)
        text_wrapped_colored(error_color, issue);
    if (issues.empty() && !m_build_error.empty())
        text_wrapped_colored(error_color, m_build_error);
    if (issues.empty() && m_build_error.empty() && !(m_setup == m_applied_setup))
    {
        text_wrapped_colored(warning_color, "The setup was modified since the simulation started.");
        if (ImGui::Button("Apply setup and reset"))
        {
            m_running = false;
            rebuild_simulation();
        }
    }

    ImGui::SeparatorText("Speed");
    {
        double const min_speed = 1e-6, max_speed_value = 1e9;
        auto const speed_unit = std::format("{}/s", time_unit().empty() ? "units" : time_unit());
        ImGui::BeginDisabled(m_max_speed || m_frames.is_recording());
        widgets::slider_double("Speed", m_speed, min_speed, max_speed_value, speed_unit, "%.3g",
            ImGuiSliderFlags_Logarithmic, default_speed);
        ImGui::EndDisabled();
        ImGui::SetItemTooltip("Simulated time per real second. Ctrl+click to type a value, double-click to reset "
                              "to %g %s.",
            default_speed, speed_unit.c_str());
        ImGui::Checkbox("As fast as possible", &m_max_speed);

        bool const can_reverse = m_simulation && m_simulation->supports_backward();
        ImGui::BeginDisabled(!can_reverse);
        int direction = m_backward ? 1 : 0;
        bool direction_changed = ImGui::RadioButton("Forward", &direction, 0);
        ImGui::SameLine();
        direction_changed |= ImGui::RadioButton("Backward", &direction, 1);
        ImGui::EndDisabled();
        if (m_simulation && !can_reverse)
            ImGui::SetItemTooltip("%s", m_simulation->backward_unsupported_reason().value_or("").c_str());
        else
            ImGui::SetItemTooltip("Direction of time. Integrating backward uses a negative timestep.");
        if (direction_changed)
        {
            m_backward = direction == 1;
            apply_direction();
        }
        if (m_running)
            ImGui::Text("Actual: %.3g %s/s", m_measured_speed, time_unit().empty() ? "units" : time_unit().data());
        // Fewer than one step per second looks frozen: the display only
        // changes when the playback clock reaches the next step.
        if (m_simulation && !m_max_speed && !m_frames.is_recording())
        {
            double const step = std::abs(m_simulation->raw().dt);
            if (step > m_speed)
                text_wrapped_colored(warning_color,
                    std::format("One step is {:.3g} {}: at this speed the simulation advances once every {:.3g} s. "
                                "Increase the speed.",
                        step, time_unit().empty() ? "units" : time_unit(), step / m_speed));
        }
        ImGui::Checkbox("Stop at", &m_stop_at_enabled);
        ImGui::SameLine();
        ImGui::BeginDisabled(!m_stop_at_enabled);
        widgets::input_double("##stopAt", m_stop_at, time_unit());
        ImGui::EndDisabled();
        ImGui::Checkbox("Pause when <= 1 particle left", &m_pause_on_single_particle);
        ImGui::SetItemTooltip("Pause the simulation when collisions or escapes leave at most one particle.");
    }

    if (m_simulation)
    {
        auto const& r = m_simulation->raw();
        ImGui::SeparatorText("Integrator");
        ImGui::Text("%s", integrator_description(m_simulation->current_integrator()).label.data());
        ImGui::Text("Steps done: %llu", static_cast<unsigned long long>(r.steps_done));
        ImGui::Text("Timestep: %.6g (last: %.6g)", r.dt, r.dt_last_done);
        ImGui::Text("Wall time per step: %.3g us", m_simulation->seconds_per_step() * 1e6);
        if (auto const not_converged = m_simulation->ias15_iterations_max_exceeded())
        {
            if (*not_converged > 0)
                ImGui::TextColored(ImVec4(1.0f, 0.75f, 0.3f, 1.0f), "Non-converged steps: %llu",
                    static_cast<unsigned long long>(*not_converged));
            else
                ImGui::Text("Non-converged steps: 0");
            ImGui::SetItemTooltip("IAS15 steps whose predictor-corrector iteration did not converge. A few are "
                                  "harmless; many mean the timestep is too large (lower epsilon or check the "
                                  "minimum timestep).");
        }
        ImGui::Text("Particles: %zu", r.N);

        ImGui::Spacing();
        if (ImGui::Button("Use current state as initial conditions"))
        {
            m_setup = m_simulation->capture_setup(m_applied_setup);
            m_running = false;
            rebuild_simulation();
            log(LogMessage::Level::Info, "Current state copied to the setup (Cartesian coordinates, t reset to 0).");
        }
        ImGui::SetItemTooltip("Replace the bodies of the Setup panel with the current positions and velocities.");
    }

    ImGui::PopItemWidth();
    ImGui::End();
}

void Application::draw_view_settings()
{
    if (!ImGui::Begin("View"))
    {
        ImGui::End();
        return;
    }
    auto& s = m_viewport.settings;
    auto& camera = m_viewport.camera();
    ImGui::PushItemWidth(-ImGui::GetFontSize() * 9.0f);

    ImGui::SeparatorText("Reference frame");
    int center = static_cast<int>(m_viewport.frame_center);
    if (ImGui::Combo("Center", &center, "Origin\0Center of mass\0Particle\0"))
        m_viewport.set_frame_center(static_cast<FrameCenter>(center));
    if (m_viewport.frame_center == FrameCenter::Particle && m_simulation)
    {
        auto const current = m_simulation->name_of(m_viewport.followed_particle);
        if (ImGui::BeginCombo("Follow", current.data()))
        {
            ImGuiListClipper clipper;
            clipper.Begin(static_cast<int>(m_simulation->size()));
            while (clipper.Step())
            {
                for (int i = clipper.DisplayStart; i < clipper.DisplayEnd; ++i)
                {
                    auto const index = static_cast<std::size_t>(i);
                    auto const label = std::format("#{} {}", i, m_simulation->name_of(index));
                    if (ImGui::Selectable(label.c_str(), index == m_viewport.followed_particle))
                        m_viewport.follow(index);
                }
            }
            ImGui::EndCombo();
        }
    }

    ImGui::SeparatorText("Camera");
    if (ImGui::Button("Top"))
        camera.set_top_view();
    ImGui::SameLine();
    if (ImGui::Button("Side"))
        camera.set_side_view();
    ImGui::SameLine();
    if (ImGui::Button("Front"))
        camera.set_front_view();
    ImGui::SameLine();
    if (ImGui::Button("Fit all") && m_simulation)
        m_viewport.frame_all(*m_simulation);
    ImGui::Checkbox("Orthographic", &camera.orthographic);
    ImGui::TextDisabled("Left drag: rotate, right drag / shift+drag: pan,\nwheel: zoom, click: select, "
                        "double-click: follow");

    ImGui::SeparatorText("Display");
    ImGui::Checkbox("Trails", &s.show_trails);
    ImGui::SameLine();
    ImGui::Checkbox("Test particle trails", &s.trails_for_test_particles);
    ImGui::SliderFloat("Trail length", &s.trail_orbits, 0.05f, 50.0f, "%.2f orbits", ImGuiSliderFlags_Logarithmic);
    ImGui::SetItemTooltip("Length of each trail in orbital periods of that particle (osculating Jacobi orbit).");
    ImGui::SliderInt("Trail resolution", &s.points_per_orbit, 10, 1000, "%d points/orbit", ImGuiSliderFlags_Logarithmic);
    ImGui::SetItemTooltip("Trails are sampled in simulated time, independently of the frame rate.\n"
                          "Sampling cannot be finer than the integrator timestep.");
    if (ImGui::Button("Clear trails"))
        m_viewport.clear_trails();
    ImGui::Checkbox("Osculating orbits", &s.show_orbits);
    ImGui::BeginDisabled(!s.show_orbits);
    int primary = static_cast<int>(s.orbit_primary);
    if (ImGui::Combo("Orbit primary", &primary, "Heliocentric (particle 0)\0Jacobi\0"))
        s.orbit_primary = static_cast<OrbitPrimary>(primary);
    ImGui::EndDisabled();
    ImGui::Checkbox("Grid", &s.show_grid);
    ImGui::SameLine();
    ImGui::Checkbox("Labels", &s.show_labels);
    ImGui::SameLine();
    ImGui::Checkbox("Axes", &s.show_axes);
    ImGui::SameLine();
    ImGui::Checkbox("Box", &s.show_box);
    ImGui::SetItemTooltip("Simulation box (open or periodic boundaries only).");
    ImGui::SliderFloat("Point size", &s.point_size, 1.0f, 12.0f, "%.1f px");
    ImGui::SliderFloat("Radius scale", &s.radius_scale, 1.0f, 10000.0f, "x%.0f", ImGuiSliderFlags_Logarithmic);
    ImGui::SetItemTooltip("Inflate physical radii to make bodies visible (1 = true size).");

    ImGui::PopItemWidth();
    ImGui::End();
}

void Application::draw_particles_panel()
{
    if (!ImGui::Begin("Particles"))
    {
        ImGui::End();
        return;
    }
    if (!m_simulation)
    {
        ImGui::TextDisabled("No simulation.");
        ImGui::End();
        return;
    }
    auto& sim = *m_simulation;
    auto const particles = sim.particles();
    double const g = sim.raw().G;
    if (m_viewport.selected && *m_viewport.selected >= particles.size())
        m_viewport.selected.reset();

    ImGuiTableFlags const flags = ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersOuter | ImGuiTableFlags_ScrollY
        | ImGuiTableFlags_ScrollX | ImGuiTableFlags_Resizable;
    float const table_height = m_viewport.selected ? ImGui::GetContentRegionAvail().y * 0.5f : 0.0f;
    if (ImGui::BeginTable("particles", 8, flags, ImVec2(0, table_height)))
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
                auto const color = sim.color_of(i);
                ImGui::ColorButton("##c", ImVec4(color[0], color[1], color[2], 1.0f), ImGuiColorEditFlags_NoTooltip,
                    ImVec2(10, 10));
                ImGui::SameLine();
                if (ImGui::Selectable(std::to_string(row).c_str(), m_viewport.selected == i,
                        ImGuiSelectableFlags_SpanAllColumns | ImGuiSelectableFlags_AllowDoubleClick))
                {
                    m_viewport.selected = i;
                    if (ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left))
                        m_viewport.follow(i);
                }
                ImGui::PopID();
                ImGui::TableNextColumn();
                auto const name = sim.name_of(i);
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
                    orbit = reb_orbit_from_particle_err(g, p, particles[0], &err);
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

    if (m_viewport.selected)
    {
        auto const i = *m_viewport.selected;
        auto const& p = particles[i];
        ImGui::SeparatorText(std::format("#{} {}", i, sim.name_of(i)).c_str());
        auto color = sim.color_of(i);
        if (ImGui::ColorEdit3("Color", color.data(), ImGuiColorEditFlags_NoInputs))
            sim.set_color(i, color);
        ImGui::SameLine();
        if (ImGui::Button("Follow"))
            m_viewport.follow(i);
        ImGui::SameLine();
        ImGui::BeginDisabled(!sim.can_remove_particles());
        bool const remove = ImGui::Button("Remove");
        ImGui::EndDisabled();
        if (!sim.can_remove_particles())
            ImGui::SetItemTooltip("REBOUND cannot remove particles while it integrates variational equations (MEGNO).");
        if (remove && sim.remove_particle(i))
        {
            m_viewport.selected.reset();
            m_viewport.clear_trails();
            if (m_viewport.followed_particle >= sim.size())
                m_viewport.set_frame_center(FrameCenter::CenterOfMass);
            sim.reset_conservation_reference();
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
            auto const orbit = reb_orbit_from_particle_err(g, p, particles[0], &err);
            if (err == 0)
            {
                ImGui::TextDisabled("Osculating orbit relative to #0 %s", sim.name_of(0).data());
                ImGui::Text("a = %.10g   e = %.8f   P = %.6g", orbit.a, orbit.e, orbit.P);
                ImGui::Text("inc = %.6f deg   Omega = %.6f deg", orbit.inc * rad_to_deg, orbit.Omega * rad_to_deg);
                ImGui::Text("omega = %.6f deg   f = %.6f deg", orbit.omega * rad_to_deg, orbit.f * rad_to_deg);
            }
        }
    }
    ImGui::End();
}

void Application::draw_diagnostics_panel()
{
    if (!ImGui::Begin("Diagnostics"))
    {
        ImGui::End();
        return;
    }
    if (!m_simulation)
    {
        ImGui::End();
        return;
    }
    bool const sheet = m_simulation->is_shearing_sheet();
    if (sheet)
    {
        ImGui::Text("Velocity dispersion: %.4g", m_current_sheet.velocity_dispersion);
        ImGui::SetItemTooltip("Mass weighted rms velocity relative to the shear flow vy = -1.5 OMEGA x (simulation "
                              "units). Collisions damp it, gravitational encounters and wakes heat it.");
        ImGui::SameLine(0, 30);
        ImGui::Text("Thickness (rms z): %.4g", m_current_sheet.rms_height);
        ImGui::SameLine(0, 30);
        ImGui::Text("Optical depth: %.4g", m_current_sheet.optical_depth);
        ImGui::SetItemTooltip("Geometric optical depth: total cross section of the particles over the area of the "
                              "box.");
        ImGui::TextDisabled("Energy and angular momentum are not conserved in a shearing sheet (rotating frame, "
                            "boundary, inelastic collisions): they are not shown.");
    }
    else
    {
        ImGui::Text("Relative energy error |dE/E0|: %.3e", m_current_energy_error);
        ImGui::SameLine(0, 30);
        ImGui::Text("Relative angular momentum error: %.3e", m_current_angular_momentum_error);
        if (m_simulation->raw().track_energy_offset)
            ImGui::TextDisabled("Energy lost in mergers is accounted for (track_energy_offset).");
    }

    // Only plot the MEGNO if the whole history has it (it is reset with the simulation).
    bool const plot_megno = m_simulation->computes_megno()
        && std::ranges::none_of(m_diagnostics, [](DiagnosticSample const& s) { return std::isnan(s.megno); });
    if (m_simulation->computes_megno())
    {
        ImGui::Text("MEGNO <Y>: %.6g", m_current_megno);
        ImGui::SetItemTooltip("Tends to 2 for quasi-periodic orbits, to 0 for stable isochronous ones, and grows "
                              "as lambda t / 2 for chaotic ones. Integrate over many orbital periods.");
        ImGui::SameLine(0, 30);
        if (m_current_lyapunov > 0.0)
            ImGui::Text("Lyapunov exponent: %.4g (Lyapunov time %.4g)", m_current_lyapunov, 1.0 / m_current_lyapunov);
        else
            ImGui::Text("Lyapunov exponent: %.4g", m_current_lyapunov);
        ImGui::SetItemTooltip("Largest Lyapunov characteristic number, from a linear fit of the MEGNO (Cincotta & "
                              "Simo 2000). In inverse time units; the Lyapunov time is its inverse.");
    }

    if (m_diagnostics.size() >= 2)
    {
        float const width = ImGui::GetContentRegionAvail().x;
        float const plots = plot_megno ? 3.0f : 2.0f;
        float const height
            = std::max(60.0f, (ImGui::GetContentRegionAvail().y - ImGui::GetFrameHeightWithSpacing()) / plots);
        // log10 plots are framed on whole decades, linear ones on their range.
        auto plot = [&](char const* label, float DiagnosticSample::* member, bool log_scale = true) {
            std::vector<float> values;
            values.reserve(m_diagnostics.size());
            for (auto const& s : m_diagnostics)
                values.push_back(s.*member);
            auto const [minIt, maxIt] = std::ranges::minmax_element(values);
            auto const overlay = std::format("{}  (t = {:.4g} .. {:.4g})", label, m_diagnostics.front().time,
                m_diagnostics.back().time);
            float const min_value = *minIt, max_value = *maxIt;
            float const margin = 0.1f * std::max(max_value - min_value, std::abs(max_value) * 1e-3f);
            float const low = log_scale ? std::floor(min_value) - 0.5f : min_value - margin;
            float const high = log_scale ? std::ceil(max_value) + 0.5f : max_value + margin;
            ImGui::PlotLines(std::format("##{}", label).c_str(), values.data(), static_cast<int>(values.size()), 0,
                overlay.c_str(), low, high, ImVec2(width, height));
        };
        // Same rule as the MEGNO: the whole history must have the quantity.
        bool const plot_sheet = sheet
            && std::ranges::none_of(m_diagnostics, [](DiagnosticSample const& s) { return std::isnan(s.rms_height); });
        if (plot_sheet)
        {
            plot("Velocity dispersion", &DiagnosticSample::velocity_dispersion, false);
            plot("Thickness (rms z)", &DiagnosticSample::rms_height, false);
        }
        else if (!sheet)
        {
            plot("log10 |dE/E0|", &DiagnosticSample::log10_energy_error);
            plot("log10 |dL/L0|", &DiagnosticSample::log10_angular_momentum_error);
        }
        if (plot_megno)
            plot("MEGNO <Y>", &DiagnosticSample::megno);
    }
    ImGui::End();
}

void Application::draw_export_panel()
{
    if (!ImGui::Begin("Export"))
    {
        ImGui::End();
        return;
    }
    ImGui::PushItemWidth(-ImGui::GetFontSize() * 12.0f);
    auto report_result = [this](std::expected<void, std::string> const& result, std::string success) {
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
            ImGui::InputText("File", &m_binary_path);
            browse_button("##browseBinary", m_binary_path, BrowseMode::Save, "REBOUND binary", "bin");
            ImGui::BeginDisabled(!m_simulation);
            if (ImGui::Button("Save (overwrite)") && m_simulation)
                report_result(m_simulation->save_snapshot(m_binary_path, true), std::format("Saved {}", m_binary_path));
            ImGui::SameLine();
            if (ImGui::Button("Append snapshot") && m_simulation)
                report_result(m_simulation->save_snapshot(m_binary_path, false),
                    std::format("Appended a snapshot to {}", m_binary_path));
            ImGui::EndDisabled();
            ImGui::SameLine();
            if (ImGui::Button("Open"))
                open_rebound_file(m_binary_path);
            ImGui::SetItemTooltip("Loads the last snapshot of the file above. The setup becomes the loaded state.");
            if (fileDialog::available())
            {
                ImGui::SameLine();
                if (ImGui::Button("Open..."))
                {
                    if (browse_button(nullptr, m_binary_path, BrowseMode::Open, "REBOUND binary", "bin,sa"))
                        open_rebound_file(m_binary_path);
                }
            }

            ImGui::SeparatorText("Simulationarchive (periodic snapshots)");
            ImGui::InputText("Archive file", &m_archive_path);
            browse_button("##browseArchive", m_archive_path, BrowseMode::Save, "Simulationarchive", "bin,sa");
            widgets::input_double("Interval##archive", m_archive_interval, time_unit());
            if (m_simulation && m_simulation->is_archiving())
            {
                ImGui::TextColored(ok_color, "Recording to %s", m_simulation->raw().simulationarchive_filename);
                if (ImGui::Button("Stop archive"))
                {
                    m_simulation->stop_archive();
                    log(LogMessage::Level::Info, "Simulationarchive stopped.");
                }
            }
            else
            {
                ImGui::BeginDisabled(!m_simulation);
                if (ImGui::Button("Start archive (overwrite)") && m_simulation)
                    report_result(m_simulation->start_archive(m_archive_path, m_archive_interval, true),
                        std::format("Recording a Simulationarchive to {}", m_archive_path));
                ImGui::EndDisabled();
            }
            ImGui::EndTabItem();
        }

        if (ImGui::BeginTabItem("CSV"))
        {
            ImGui::TextWrapped("One row per particle and output time: t, index, name, m, r, x, y, z, vx, vy, vz "
                               "and optionally heliocentric orbital elements.");
            ImGui::InputText("File##csv", &m_csv_path);
            browse_button("##browseCsv", m_csv_path, BrowseMode::Save, "CSV", "csv");
            ImGui::Checkbox("Orbital elements", &m_csv_orbital_elements);
            ImGui::BeginDisabled(!m_simulation);
            if (ImGui::Button("Write current state") && m_simulation)
                report_result(write_csv_snapshot(m_csv_path, *m_simulation, { .orbital_elements = m_csv_orbital_elements }),
                    std::format("Wrote {}", m_csv_path));
            ImGui::EndDisabled();

            ImGui::SeparatorText("Time series");
            widgets::input_double("Interval##csv", m_csv_interval, time_unit());
            if (m_csv.is_open())
            {
                ImGui::TextColored(ok_color, "Recording: %zu outputs written to %s", m_csv.blocks_written(),
                    m_csv.path().string().c_str());
                if (ImGui::Button("Stop recording"))
                {
                    m_csv.close();
                    log(LogMessage::Level::Info, std::format("CSV recording stopped ({} outputs).", m_csv.blocks_written()));
                }
            }
            else
            {
                ImGui::BeginDisabled(!m_simulation);
                if (ImGui::Button("Start recording") && m_simulation)
                    report_result(m_csv.open(m_csv_path, m_csv_interval, m_simulation->time(),
                                     { .orbital_elements = m_csv_orbital_elements }),
                        std::format("Recording CSV to {}", m_csv_path));
                ImGui::EndDisabled();
                ImGui::TextDisabled("The integration stops exactly on each output time.");
            }
            ImGui::EndTabItem();
        }

        if (ImGui::BeginTabItem("Code"))
        {
            ImGui::TextWrapped("Generate a standalone script that recreates the initial conditions with the REBOUND "
                               "library.");
            widgets::input_double("Integrate until", m_code_integrate_until, time_unit());
            if (ImGui::Button("Python script"))
            {
                m_code_language = 0;
                m_code_window_open = true;
                m_code.clear();
            }
            ImGui::SameLine();
            if (ImGui::Button("C program"))
            {
                m_code_language = 1;
                m_code_window_open = true;
                m_code.clear();
            }
            ImGui::EndTabItem();
        }

        if (ImGui::BeginTabItem("Images / video"))
        {
            ImGui::InputText("Screenshot", &m_screenshot_path);
            browse_button("##browseScreenshot", m_screenshot_path, BrowseMode::Save, "PNG image", "png");
            if (ImGui::Button("Save screenshot"))
            {
                m_frames.request_screenshot(m_screenshot_path);
                log(LogMessage::Level::Info, std::format("Screenshot saved to {}", m_screenshot_path));
            }

            ImGui::SeparatorText("Frame sequence");
            ImGui::InputText("Directory", &m_frames_directory);
            browse_button("##browseFrames", m_frames_directory, BrowseMode::Folder);
            widgets::input_double("Time per frame", m_sim_time_per_frame, time_unit());
            ImGui::SetItemTooltip("Simulated time between two frames, so that the video is smooth whatever the "
                                  "computation speed.");
            if (m_frames.is_recording())
            {
                ImGui::TextColored(ok_color, "Recording: %zu frames", m_frames.frames_written());
                if (ImGui::Button("Stop recording##frames"))
                {
                    m_frames.stop();
                    log(LogMessage::Level::Info, std::format("Recorded {} frames.", m_frames.frames_written()));
                }
            }
            else
            {
                ImGui::BeginDisabled(!m_simulation);
                if (ImGui::Button("Start recording##frames"))
                {
                    m_pending_frame_target.reset();
                    report_result(m_frames.start(m_frames_directory, m_sim_time_per_frame),
                        std::format("Recording frames to {}/ (press Run)", m_frames_directory));
                }
                ImGui::EndDisabled();
            }
            if (m_frames.frames_written() > 0)
            {
                ImGui::TextDisabled("Make a video with:");
                auto command = m_frames.ffmpeg_command();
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

void Application::draw_code_window()
{
    if (!m_code_window_open)
        return;
    ImGui::SetNextWindowSize(ImVec2(760, 600), ImGuiCond_FirstUseEver);
    if (!ImGui::Begin("Code export", &m_code_window_open))
    {
        ImGui::End();
        return;
    }

    bool regenerate = m_code.empty();
    regenerate |= ImGui::RadioButton("Python", &m_code_language, 0);
    ImGui::SameLine();
    regenerate |= ImGui::RadioButton("C", &m_code_language, 1);
    ImGui::SameLine();
    regenerate |= ImGui::RadioButton("Initial conditions", &m_code_source, 0);
    ImGui::SameLine();
    ImGui::BeginDisabled(!m_simulation);
    regenerate |= ImGui::RadioButton("Current state", &m_code_source, 1);
    ImGui::EndDisabled();
    ImGui::SameLine();
    regenerate |= ImGui::Button("Refresh");

    if (regenerate)
    {
        SimulationSetup const exported
            = m_code_source == 1 && m_simulation ? m_simulation->capture_setup(m_applied_setup) : m_setup;
        CodeExportOptions const options { .integrate_until = m_code_integrate_until };
        m_code = m_code_language == 0 ? export_python(exported, options) : export_c(exported, options);
        m_code_path = m_code_language == 0 ? "simulation.py" : "problem.c";
    }

    if (ImGui::Button("Copy to clipboard"))
        ImGui::SetClipboardText(m_code.c_str());
    ImGui::SameLine();
    ImGui::SetNextItemWidth(ImGui::GetFontSize() * 16.0f);
    ImGui::InputText("##codePath", &m_code_path);
    ImGui::SameLine();
    bool const python = m_code_language == 0;
    // Choosing a file in the dialog saves directly.
    bool const browsed = browse_button("##browseCode", m_code_path, BrowseMode::Save,
        python ? "Python script" : "C source", python ? "py" : "c");
    ImGui::SameLine();
    if (ImGui::Button("Save") || browsed)
    {
        std::ofstream file(m_code_path);
        file << m_code;
        if (file)
            log(LogMessage::Level::Info, std::format("Code saved to {}", m_code_path));
        else
            log(LogMessage::Level::Error, std::format("Cannot write {}", m_code_path));
    }

    ImGui::InputTextMultiline("##code", &m_code, ImVec2(-1, -1), ImGuiInputTextFlags_ReadOnly);
    ImGui::End();
}

void Application::draw_log_window()
{
    if (!m_show_log)
        return;
    if (!ImGui::Begin("Log", &m_show_log))
    {
        ImGui::End();
        return;
    }
    auto copy_all = [this] {
        std::string all;
        for (auto const& entry : m_log)
            all += log_line(entry) + '\n';
        ImGui::SetClipboardText(all.c_str());
    };
    if (ImGui::Button("Clear"))
        m_log.clear();
    ImGui::SameLine();
    ImGui::BeginDisabled(m_log.empty());
    if (ImGui::Button("Copy all"))
        copy_all();
    ImGui::EndDisabled();
    ImGui::SameLine();
    ImGui::TextDisabled("Select text with the mouse, Ctrl+C to copy.");
    ImGui::Separator();
    ImGui::BeginChild("log-scroll", ImVec2(0, 0), ImGuiChildFlags_None, ImGuiWindowFlags_HorizontalScrollbar);
    for (auto const [index, entry] : std::views::enumerate(m_log))
    {
        auto const line = log_line(entry);
        bool const colored = entry.level != LogMessage::Level::Info;
        if (colored)
            ImGui::PushStyleColor(ImGuiCol_Text, entry.level == LogMessage::Level::Error ? error_color : warning_color);
        ImGui::PushID(static_cast<int>(index));
        widgets::selectable_text("##line", line);
        ImGui::PopID();
        if (colored)
            ImGui::PopStyleColor();
        if (ImGui::IsItemHovered() && ImGui::IsMouseReleased(ImGuiMouseButton_Right))
            m_log_context_line = line;
    }
    if (ImGui::BeginPopupContextWindow("log-menu"))
    {
        if (ImGui::MenuItem("Copy line", nullptr, false, !m_log_context_line.empty()))
            ImGui::SetClipboardText(m_log_context_line.c_str());
        if (ImGui::MenuItem("Copy all", nullptr, false, !m_log.empty()))
            copy_all();
        ImGui::EndPopup();
    }
    else
    {
        m_log_context_line.clear();
    }
    if (m_scroll_log_to_bottom)
    {
        ImGui::SetScrollHereY(1.0f);
        m_scroll_log_to_bottom = false;
    }
    ImGui::EndChild();
    ImGui::End();
}

void Application::draw_about_window()
{
    if (!m_show_about)
        return;
    if (ImGui::Begin("About rebound-gui", &m_show_about, ImGuiWindowFlags_AlwaysAutoResize))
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

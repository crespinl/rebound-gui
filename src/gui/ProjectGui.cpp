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

// Project files, native file dialogs and unsaved changes handling of the Application.

#include "gui/Application.hpp"

#include "core/Project.hpp"
#include "gui/FileDialog.hpp"

#include <imgui.h>
#include <imgui_stdlib.h>
#include <nlohmann/json.hpp>

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <format>
#include <fstream>
#include <limits>
#include <utility>

namespace rgui
{

namespace
{

using nlohmann::json;

std::string to_utf8(std::filesystem::path const& path)
{
    auto const text = path.u8string();
    return { text.begin(), text.end() };
}

template<typename T>
void read(json const& j, char const* key, T& value)
{
    if (auto const it = j.find(key); it != j.end() && !it->is_null())
        it->get_to(value);
}

std::string const project_spec(project_extension);
std::array const open_filters {
    fileDialog::Filter { "Projects and REBOUND files", "rgproj,bin,sa" },
    fileDialog::Filter { "REBOUND GUI project", project_spec.c_str() },
    fileDialog::Filter { "REBOUND binary / Simulationarchive", "bin,sa" },
};
std::array const project_filters { fileDialog::Filter { "REBOUND GUI project", project_spec.c_str() } };

// A project file is JSON; REBOUND files are binary.
bool looks_like_project(std::filesystem::path const& path)
{
    if (path.extension() == std::format(".{}", project_extension))
        return true;
    std::ifstream file(path, std::ios::binary);
    char c = 0;
    while (file.get(c))
        if (c != ' ' && c != '\n' && c != '\r' && c != '\t')
            return c == '{';
    return false;
}

std::filesystem::path with_project_extension(std::filesystem::path path)
{
    if (path.extension().empty())
        path += std::format(".{}", project_extension);
    return path;
}

// File name suggested for a new project, from the simulation title.
std::string suggested_name(std::string_view title)
{
    std::string name;
    for (char const c : title)
    {
        auto const u = static_cast<unsigned char>(c);
        bool const keep = std::isalnum(u) || c == '-' || c == '_' || c == '(' || c == ')' || u >= 0x80;
        name += keep ? c : (c == ' ' ? '_' : '\0');
        if (name.back() == '\0')
            name.pop_back();
    }
    if (name.empty())
        name = "simulation";
    return std::format("{}.{}", name, project_extension);
}

} // namespace

// ---------------------------------------------------------------------------
// Opening
// ---------------------------------------------------------------------------

bool Application::open_file(std::filesystem::path const& path)
{
    std::error_code ec;
    if (!std::filesystem::is_regular_file(path, ec))
    {
        log(LogMessage::Level::Error, std::format("File not found: {}", to_utf8(path)));
        return false;
    }
    return looks_like_project(path) ? open_project(path) : open_rebound_file(path);
}

bool Application::open_project(std::filesystem::path const& path)
{
    std::vector<std::string> notes;
    auto project = load_project(path, notes);
    if (!project)
    {
        log(LogMessage::Level::Error, project.error());
        return false;
    }

    std::optional<Simulation> simulation;
    if (project->state)
    {
        if (auto restored = project->restore(notes))
            simulation = std::move(*restored);
        else
            notes.push_back(std::format("{}. The simulation was rebuilt from its initial conditions.", restored.error()));
    }
    if (!simulation)
    {
        auto built = Simulation::create(project->applied_setup);
        if (!built)
        {
            log(LogMessage::Level::Error, std::format("Cannot open {}: {}", to_utf8(path), built.error()));
            return false;
        }
        simulation = std::move(*built);
    }

    auto const& adopted = adopt_simulation(std::move(*simulation), project->setup, project->applied_setup);
    try
    {
        load_gui_state(project->gui);
    }
    catch (std::exception const& e)
    {
        notes.push_back(std::format("Some interface settings could not be restored: {}", e.what()));
    }
    m_project_path = path;
    mark_saved();

    for (auto& note : notes)
        log(LogMessage::Level::Warning, std::move(note));
    log(LogMessage::Level::Info, std::format("Opened project {} (t = {:.10g}, N = {})", to_utf8(path), adopted.time(), adopted.size()));
    return true;
}

bool Application::open_rebound_file(std::filesystem::path const& path)
{
    auto loaded = Simulation::load_from_file(path);
    if (!loaded)
    {
        log(LogMessage::Level::Error, loaded.error());
        return false;
    }
    // Two distinct objects: the evaluation order of function arguments is unspecified.
    auto applied_setup = loaded->setup;
    auto const& adopted
        = adopt_simulation(std::move(loaded->simulation), std::move(loaded->setup), std::move(applied_setup));
    m_project_path.reset(); // a new, untitled project
    mark_saved();
    for (auto& note : loaded->notes)
        log(LogMessage::Level::Warning, std::move(note));
    log(LogMessage::Level::Info, std::format("Opened {} (t = {:.10g}, N = {})", to_utf8(path), adopted.time(), adopted.size()));
    return true;
}

void Application::open_dialog()
{
    if (!fileDialog::available())
    {
        m_typed_project_path = m_project_path ? to_utf8(*m_project_path) : std::string {};
        m_path_popup_saves = false;
        m_open_path_popup = true;
        return;
    }
    auto const start = m_project_path ? m_project_path->parent_path() : std::filesystem::path {};
    auto const result = fileDialog::open("Open a project or a REBOUND file", open_filters, start);
    if (!result)
        log(LogMessage::Level::Error, result.error());
    else if (*result)
        open_file(**result);
}

// ---------------------------------------------------------------------------
// Saving
// ---------------------------------------------------------------------------

bool Application::save_project_to(std::filesystem::path const& path)
{
    Project project;
    project.setup = m_setup;
    project.applied_setup = m_applied_setup;
    if (m_simulation)
        project.capture(*m_simulation);
    project.gui = save_gui_state();

    if (auto const result = rgui::save_project(path, project); !result)
    {
        log(LogMessage::Level::Error, result.error());
        return false;
    }
    m_project_path = path;
    mark_saved();
    log(LogMessage::Level::Info, std::format("Saved project {}{}", to_utf8(path), m_simulation ? std::format(" (t = {:.10g})", m_simulation->time()) : ""));
    return true;
}

bool Application::save_project()
{
    return m_project_path ? save_project_to(*m_project_path) : save_project_as();
}

bool Application::save_project_as()
{
    auto const suggested = m_project_path ? *m_project_path
                                        : std::filesystem::current_path() / suggested_name(m_applied_setup.title);
    if (!fileDialog::available())
    {
        m_typed_project_path = to_utf8(suggested);
        m_path_popup_saves = true;
        m_open_path_popup = true;
        return false;
    }
    auto const result = fileDialog::save("Save project", project_filters, suggested);
    if (!result)
    {
        log(LogMessage::Level::Error, result.error());
        return false;
    }
    if (!*result)
        return false; // cancelled
    return save_project_to(with_project_extension(**result));
}

// ---------------------------------------------------------------------------
// Interface state stored in projects
// ---------------------------------------------------------------------------

namespace
{

// JSON has no NaN: it is written as null (and read back as NaN).
std::vector<float> read_floats(json const& j, char const* key)
{
    std::vector<float> values;
    auto const it = j.find(key);
    if (it == j.end() || !it->is_array())
        return values;
    values.reserve(it->size());
    for (auto const& v : *it)
        values.push_back(v.is_number() ? v.get<float>() : std::numeric_limits<float>::quiet_NaN());
    return values;
}

} // namespace

json Application::save_gui_state() const
{
    json diagnostics = json::object();
    // A series is only stored if the whole history has it.
    auto const store = [&](char const* key, float DiagnosticSample::* member) {
        if (m_diagnostics.empty()
            || std::ranges::all_of(m_diagnostics, [&](DiagnosticSample const& s) { return std::isnan(s.*member); }))
            return;
        json values = json::array();
        for (auto const& sample : m_diagnostics)
            values.push_back(std::isnan(sample.*member) ? json(nullptr) : json(json_float(sample.*member)));
        diagnostics[key] = std::move(values);
    };
    diagnostics["time"] = json::array();
    for (auto const& sample : m_diagnostics)
        diagnostics["time"].push_back(json_float(sample.time));
    store("log10EnergyError", &DiagnosticSample::log10_energy_error);
    store("log10AngularMomentumError", &DiagnosticSample::log10_angular_momentum_error);
    store("megno", &DiagnosticSample::megno);
    store("velocityDispersion", &DiagnosticSample::velocity_dispersion);
    store("rmsHeight", &DiagnosticSample::rms_height);
    return {
        { "view", m_viewport.save_state() },
        { "selected", m_viewport.selected ? json(*m_viewport.selected) : json(nullptr) },
        { "playback",
            { { "speed", m_speed }, { "maxSpeed", m_max_speed }, { "stopAtEnabled", m_stop_at_enabled },
                { "stopAt", m_stop_at }, { "pauseOnSingleParticle", m_pause_on_single_particle } } },
        { "diagnostics", std::move(diagnostics) },
        { "export",
            {
                { "binaryPath", m_binary_path },
                { "archivePath", m_archive_path },
                { "archiveInterval", m_archive_interval },
                { "csvPath", m_csv_path },
                { "csvInterval", m_csv_interval },
                { "csvOrbitalElements", m_csv_orbital_elements },
                { "framesDirectory", m_frames_directory },
                { "simTimePerFrame", m_sim_time_per_frame },
                { "screenshotPath", m_screenshot_path },
                { "codeLanguage", m_code_language == 0 ? "python" : "c" },
                { "codeSource", m_code_source == 0 ? "initial" : "current" },
                { "codeIntegrateUntil", m_code_integrate_until },
            } },
        { "presetIndex", m_setup_panel.preset_index },
    };
}

void Application::load_gui_state(json const& state)
{
    if (!state.is_object())
        return;
    auto const* simulation = m_simulation ? &*m_simulation : nullptr;
    if (auto const it = state.find("view"); it != state.end())
        m_viewport.load_state(*it, simulation);
    if (auto const it = state.find("selected"); it != state.end() && it->is_number_unsigned() && simulation
        && it->get<std::size_t>() < simulation->size())
        m_viewport.selected = it->get<std::size_t>();
    if (auto const it = state.find("playback"); it != state.end())
    {
        read(*it, "speed", m_speed);
        read(*it, "maxSpeed", m_max_speed);
        read(*it, "stopAtEnabled", m_stop_at_enabled);
        read(*it, "stopAt", m_stop_at);
        read(*it, "pauseOnSingleParticle", m_pause_on_single_particle);
    }
    if (auto const it = state.find("diagnostics"); it != state.end())
    {
        auto const time = read_floats(*it, "time");
        auto const energy = read_floats(*it, "log10EnergyError");
        auto const angular_momentum = read_floats(*it, "log10AngularMomentumError");
        auto const megno = read_floats(*it, "megno");
        auto const dispersion = read_floats(*it, "velocityDispersion");
        auto const height = read_floats(*it, "rmsHeight");
        // Missing (or inconsistent) series are NaN.
        auto const at = [&time](std::vector<float> const& values, std::size_t i) {
            return values.size() == time.size() ? values[i] : std::numeric_limits<float>::quiet_NaN();
        };
        if (!time.empty())
        {
            m_diagnostics.clear();
            for (std::size_t i = 0; i < time.size(); ++i)
                m_diagnostics.push_back({ time[i], at(energy, i), at(angular_momentum, i), at(megno, i),
                    at(dispersion, i), at(height, i) });
            sample_diagnostics(true); // current values, after the stored history
        }
    }
    if (auto const it = state.find("export"); it != state.end())
    {
        auto const& e = *it;
        read(e, "binaryPath", m_binary_path);
        read(e, "archivePath", m_archive_path);
        read(e, "archiveInterval", m_archive_interval);
        read(e, "csvPath", m_csv_path);
        read(e, "csvInterval", m_csv_interval);
        read(e, "csvOrbitalElements", m_csv_orbital_elements);
        read(e, "framesDirectory", m_frames_directory);
        read(e, "simTimePerFrame", m_sim_time_per_frame);
        read(e, "screenshotPath", m_screenshot_path);
        if (auto const language = e.find("codeLanguage"); language != e.end() && language->is_string())
            m_code_language = language->get<std::string>() == "c" ? 1 : 0;
        if (auto const source = e.find("codeSource"); source != e.end() && source->is_string())
            m_code_source = source->get<std::string>() == "current" ? 1 : 0;
        read(e, "codeIntegrateUntil", m_code_integrate_until);
        m_code.clear();
    }
    read(state, "presetIndex", m_setup_panel.preset_index);
}

// ---------------------------------------------------------------------------
// Unsaved changes
// ---------------------------------------------------------------------------

void Application::mark_saved()
{
    m_saved.setup = m_setup;
    m_saved.applied_setup = m_applied_setup;
    m_saved.steps = m_simulation ? m_simulation->steps_done() : 0;
    m_saved.time = m_simulation ? m_simulation->time() : 0.0;
    m_saved.particles = m_simulation ? m_simulation->size() : 0;
}

bool Application::has_unsaved_changes() const
{
    if (!(m_setup == m_saved.setup) || !(m_applied_setup == m_saved.applied_setup))
        return true;
    if (!m_simulation)
        return false;
    return m_simulation->steps_done() != m_saved.steps || m_simulation->time() != m_saved.time
        || m_simulation->size() != m_saved.particles;
}

std::string Application::window_title() const
{
    auto const name = m_project_path ? to_utf8(m_project_path->filename()) : std::string("Untitled");
    return std::format("{}{} - REBOUND GUI", name, has_unsaved_changes() ? "*" : "");
}

void Application::request_quit()
{
    run_after_save_check(PendingAction::Quit);
}

void Application::run_after_save_check(PendingAction action, std::size_t preset_index)
{
    m_pending_action = action;
    m_pending_preset = preset_index;
    if (has_unsaved_changes())
    {
        m_running = false; // the state to save must not change while the user decides
        m_open_unsaved_popup = true;
    }
    else
    {
        run_pending_action();
    }
}

void Application::run_pending_action()
{
    auto const action = std::exchange(m_pending_action, PendingAction::None);
    switch (action)
    {
    case PendingAction::None:
        break;
    case PendingAction::Quit:
        m_quit_requested = true;
        break;
    case PendingAction::Open:
        open_dialog();
        break;
    case PendingAction::NewFromPreset:
        load_preset(m_pending_preset);
        break;
    }
}

void Application::draw_unsaved_changes_popup()
{
    constexpr char const* popup_name = "Unsaved changes";
    if (m_open_unsaved_popup)
    {
        ImGui::OpenPopup(popup_name);
        m_open_unsaved_popup = false;
    }
    ImGui::SetNextWindowPos(ImGui::GetMainViewport()->GetCenter(), ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
    if (!ImGui::BeginPopupModal(popup_name, nullptr, ImGuiWindowFlags_AlwaysAutoResize))
        return;
    auto const name = m_project_path ? to_utf8(m_project_path->filename()) : std::string("The current simulation");
    ImGui::Text("%s has unsaved changes.", name.c_str());
    ImGui::TextDisabled("The setup or the state of the simulation changed since it was last saved.");
    ImGui::Spacing();
    if (ImGui::Button("Save"))
    {
        ImGui::CloseCurrentPopup();
        if (save_project())
            run_pending_action();
        else if (!m_open_path_popup) // failed or cancelled (otherwise: waiting for a typed path)
            m_pending_action = PendingAction::None;
    }
    ImGui::SameLine();
    if (ImGui::Button("Discard changes"))
    {
        ImGui::CloseCurrentPopup();
        run_pending_action();
    }
    ImGui::SameLine();
    if (ImGui::Button("Cancel") || ImGui::IsKeyPressed(ImGuiKey_Escape))
    {
        ImGui::CloseCurrentPopup();
        m_pending_action = PendingAction::None;
    }
    ImGui::EndPopup();
}

void Application::draw_path_popup()
{
    constexpr char const* popup_name = "Project file";
    if (m_open_path_popup)
    {
        ImGui::OpenPopup(popup_name);
        m_open_path_popup = false;
    }
    ImGui::SetNextWindowPos(ImGui::GetMainViewport()->GetCenter(), ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
    if (!ImGui::BeginPopupModal(popup_name, nullptr, ImGuiWindowFlags_AlwaysAutoResize))
        return;
    ImGui::TextUnformatted(m_path_popup_saves ? "Save the project to:" : "Open a project or a REBOUND file:");
    if (ImGui::IsWindowAppearing())
        ImGui::SetKeyboardFocusHere();
    ImGui::SetNextItemWidth(ImGui::GetFontSize() * 30.0f);
    bool const entered = ImGui::InputText("##path", &m_typed_project_path, ImGuiInputTextFlags_EnterReturnsTrue);
    if ((ImGui::Button("OK") || entered) && !m_typed_project_path.empty())
    {
        ImGui::CloseCurrentPopup();
        std::filesystem::path const path(m_typed_project_path);
        if (m_path_popup_saves)
        {
            if (save_project_to(with_project_extension(path)))
                run_pending_action();
            else
                m_pending_action = PendingAction::None;
        }
        else
        {
            open_file(path);
        }
    }
    ImGui::SameLine();
    if (ImGui::Button("Cancel") || ImGui::IsKeyPressed(ImGuiKey_Escape))
    {
        ImGui::CloseCurrentPopup();
        m_pending_action = PendingAction::None;
    }
    ImGui::EndPopup();
}

// ---------------------------------------------------------------------------
// Browse buttons
// ---------------------------------------------------------------------------

bool Application::browse_button(char const* id, std::string& path, BrowseMode mode, char const* filter_name,
    char const* filter_spec)
{
    if (!fileDialog::available())
        return false; // paths are typed
    if (id)
    {
        ImGui::SameLine();
        if (!ImGui::Button(std::format("...{}", id).c_str()))
            return false;
    }
    std::array const filters { fileDialog::Filter { filter_name, filter_spec } };
    std::span<fileDialog::Filter const> const filter_list
        = filter_name ? std::span<fileDialog::Filter const>(filters) : std::span<fileDialog::Filter const> {};
    std::filesystem::path const current(path);
    fileDialog::Result result;
    switch (mode)
    {
    case BrowseMode::Open:
        result = fileDialog::open("Open", filter_list, current);
        break;
    case BrowseMode::Save:
        result = fileDialog::save("Save as", filter_list, current);
        break;
    case BrowseMode::Folder:
        result = fileDialog::pick_folder("Choose a directory", current);
        break;
    }
    if (!result)
    {
        log(LogMessage::Level::Error, result.error());
        return false;
    }
    if (!*result)
        return false;
    path = to_utf8(**result);
    return true;
}

} // namespace rgui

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
#include <format>
#include <fstream>
#include <utility>

namespace rgui
{

namespace
{

using nlohmann::json;

std::string toUtf8(std::filesystem::path const& path)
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

std::string const projectSpec(projectExtension);
std::array const openFilters {
    fileDialog::Filter { "Projects and REBOUND files", "rgproj,bin,sa" },
    fileDialog::Filter { "REBOUND GUI project", projectSpec.c_str() },
    fileDialog::Filter { "REBOUND binary / Simulationarchive", "bin,sa" },
};
std::array const projectFilters { fileDialog::Filter { "REBOUND GUI project", projectSpec.c_str() } };

// A project file is JSON; REBOUND files are binary.
bool looksLikeProject(std::filesystem::path const& path)
{
    if (path.extension() == std::format(".{}", projectExtension))
        return true;
    std::ifstream file(path, std::ios::binary);
    char c = 0;
    while (file.get(c))
        if (c != ' ' && c != '\n' && c != '\r' && c != '\t')
            return c == '{';
    return false;
}

std::filesystem::path withProjectExtension(std::filesystem::path path)
{
    if (path.extension().empty())
        path += std::format(".{}", projectExtension);
    return path;
}

// File name suggested for a new project, from the simulation title.
std::string suggestedName(std::string_view title)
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
    return std::format("{}.{}", name, projectExtension);
}

} // namespace

// ---------------------------------------------------------------------------
// Opening
// ---------------------------------------------------------------------------

bool Application::openFile(std::filesystem::path const& path)
{
    std::error_code ec;
    if (!std::filesystem::is_regular_file(path, ec))
    {
        log(LogMessage::Level::Error, std::format("File not found: {}", toUtf8(path)));
        return false;
    }
    return looksLikeProject(path) ? openProject(path) : openReboundFile(path);
}

bool Application::openProject(std::filesystem::path const& path)
{
    std::vector<std::string> notes;
    auto project = loadProject(path, notes);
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
        auto built = Simulation::create(project->appliedSetup);
        if (!built)
        {
            log(LogMessage::Level::Error, std::format("Cannot open {}: {}", toUtf8(path), built.error()));
            return false;
        }
        simulation = std::move(*built);
    }

    adoptSimulation(std::move(*simulation), project->setup, project->appliedSetup);
    try
    {
        loadGuiState(project->gui);
    }
    catch (std::exception const& e)
    {
        notes.push_back(std::format("Some interface settings could not be restored: {}", e.what()));
    }
    projectPath_ = path;
    markSaved();

    for (auto& note : notes)
        log(LogMessage::Level::Warning, std::move(note));
    log(LogMessage::Level::Info, std::format("Opened project {} (t = {:.10g}, N = {})", toUtf8(path), simulation_->time(), simulation_->size()));
    return true;
}

bool Application::openReboundFile(std::filesystem::path const& path)
{
    auto loaded = Simulation::loadFromFile(path);
    if (!loaded)
    {
        log(LogMessage::Level::Error, loaded.error());
        return false;
    }
    auto setup = loaded->setup;
    adoptSimulation(std::move(loaded->simulation), setup, std::move(setup));
    projectPath_.reset(); // a new, untitled project
    markSaved();
    for (auto& note : loaded->notes)
        log(LogMessage::Level::Warning, std::move(note));
    log(LogMessage::Level::Info, std::format("Opened {} (t = {:.10g}, N = {})", toUtf8(path), simulation_->time(), simulation_->size()));
    return true;
}

void Application::openDialog()
{
    if (!fileDialog::available())
    {
        typedProjectPath_ = projectPath_ ? toUtf8(*projectPath_) : std::string {};
        pathPopupSaves_ = false;
        openPathPopup_ = true;
        return;
    }
    auto const start = projectPath_ ? projectPath_->parent_path() : std::filesystem::path {};
    auto const result = fileDialog::open("Open a project or a REBOUND file", openFilters, start);
    if (!result)
        log(LogMessage::Level::Error, result.error());
    else if (*result)
        openFile(**result);
}

// ---------------------------------------------------------------------------
// Saving
// ---------------------------------------------------------------------------

bool Application::saveProjectTo(std::filesystem::path const& path)
{
    Project project;
    project.setup = setup_;
    project.appliedSetup = appliedSetup_;
    if (simulation_)
        project.capture(*simulation_);
    project.gui = saveGuiState();

    if (auto const result = rgui::saveProject(path, project); !result)
    {
        log(LogMessage::Level::Error, result.error());
        return false;
    }
    projectPath_ = path;
    markSaved();
    log(LogMessage::Level::Info, std::format("Saved project {}{}", toUtf8(path), simulation_ ? std::format(" (t = {:.10g})", simulation_->time()) : ""));
    return true;
}

bool Application::saveProject()
{
    return projectPath_ ? saveProjectTo(*projectPath_) : saveProjectAs();
}

bool Application::saveProjectAs()
{
    auto const suggested = projectPath_ ? *projectPath_
                                        : std::filesystem::current_path() / suggestedName(appliedSetup_.title);
    if (!fileDialog::available())
    {
        typedProjectPath_ = toUtf8(suggested);
        pathPopupSaves_ = true;
        openPathPopup_ = true;
        return false;
    }
    auto const result = fileDialog::save("Save project", projectFilters, suggested);
    if (!result)
    {
        log(LogMessage::Level::Error, result.error());
        return false;
    }
    if (!*result)
        return false; // cancelled
    return saveProjectTo(withProjectExtension(**result));
}

// ---------------------------------------------------------------------------
// Interface state stored in projects
// ---------------------------------------------------------------------------

json Application::saveGuiState() const
{
    json time = json::array(), energy = json::array(), angularMomentum = json::array();
    for (auto const& sample : diagnostics_)
    {
        time.push_back(jsonFloat(sample.time));
        energy.push_back(jsonFloat(sample.log10EnergyError));
        angularMomentum.push_back(jsonFloat(sample.log10AngularMomentumError));
    }
    return {
        { "view", viewport_.saveState() },
        { "selected", viewport_.selected ? json(*viewport_.selected) : json(nullptr) },
        { "playback",
            { { "speed", speed_ }, { "maxSpeed", maxSpeed_ }, { "stopAtEnabled", stopAtEnabled_ },
                { "stopAt", stopAt_ } } },
        { "diagnostics",
            { { "time", std::move(time) }, { "log10EnergyError", std::move(energy) },
                { "log10AngularMomentumError", std::move(angularMomentum) } } },
        { "export",
            {
                { "binaryPath", binaryPath_ },
                { "archivePath", archivePath_ },
                { "archiveInterval", archiveInterval_ },
                { "csvPath", csvPath_ },
                { "csvInterval", csvInterval_ },
                { "csvOrbitalElements", csvOrbitalElements_ },
                { "framesDirectory", framesDirectory_ },
                { "simTimePerFrame", simTimePerFrame_ },
                { "screenshotPath", screenshotPath_ },
                { "codeLanguage", codeLanguage_ == 0 ? "python" : "c" },
                { "codeSource", codeSource_ == 0 ? "initial" : "current" },
                { "codeIntegrateUntil", codeIntegrateUntil_ },
            } },
        { "presetIndex", setupPanel_.presetIndex },
    };
}

void Application::loadGuiState(json const& state)
{
    if (!state.is_object())
        return;
    auto const* simulation = simulation_ ? &*simulation_ : nullptr;
    if (auto const it = state.find("view"); it != state.end())
        viewport_.loadState(*it, simulation);
    if (auto const it = state.find("selected"); it != state.end() && it->is_number_unsigned() && simulation
        && it->get<std::size_t>() < simulation->size())
        viewport_.selected = it->get<std::size_t>();
    if (auto const it = state.find("playback"); it != state.end())
    {
        read(*it, "speed", speed_);
        read(*it, "maxSpeed", maxSpeed_);
        read(*it, "stopAtEnabled", stopAtEnabled_);
        read(*it, "stopAt", stopAt_);
    }
    if (auto const it = state.find("diagnostics"); it != state.end())
    {
        std::vector<float> time, energy, angularMomentum;
        read(*it, "time", time);
        read(*it, "log10EnergyError", energy);
        read(*it, "log10AngularMomentumError", angularMomentum);
        if (time.size() == energy.size() && time.size() == angularMomentum.size() && !time.empty())
        {
            diagnostics_.clear();
            for (std::size_t i = 0; i < time.size(); ++i)
                diagnostics_.push_back({ time[i], energy[i], angularMomentum[i] });
            sampleDiagnostics(true); // current values, after the stored history
        }
    }
    if (auto const it = state.find("export"); it != state.end())
    {
        auto const& e = *it;
        read(e, "binaryPath", binaryPath_);
        read(e, "archivePath", archivePath_);
        read(e, "archiveInterval", archiveInterval_);
        read(e, "csvPath", csvPath_);
        read(e, "csvInterval", csvInterval_);
        read(e, "csvOrbitalElements", csvOrbitalElements_);
        read(e, "framesDirectory", framesDirectory_);
        read(e, "simTimePerFrame", simTimePerFrame_);
        read(e, "screenshotPath", screenshotPath_);
        if (auto const language = e.find("codeLanguage"); language != e.end() && language->is_string())
            codeLanguage_ = language->get<std::string>() == "c" ? 1 : 0;
        if (auto const source = e.find("codeSource"); source != e.end() && source->is_string())
            codeSource_ = source->get<std::string>() == "current" ? 1 : 0;
        read(e, "codeIntegrateUntil", codeIntegrateUntil_);
        code_.clear();
    }
    read(state, "presetIndex", setupPanel_.presetIndex);
}

// ---------------------------------------------------------------------------
// Unsaved changes
// ---------------------------------------------------------------------------

void Application::markSaved()
{
    saved_.setup = setup_;
    saved_.appliedSetup = appliedSetup_;
    saved_.steps = simulation_ ? simulation_->stepsDone() : 0;
    saved_.time = simulation_ ? simulation_->time() : 0.0;
    saved_.particles = simulation_ ? simulation_->size() : 0;
}

bool Application::hasUnsavedChanges() const
{
    if (!(setup_ == saved_.setup) || !(appliedSetup_ == saved_.appliedSetup))
        return true;
    if (!simulation_)
        return false;
    return simulation_->stepsDone() != saved_.steps || simulation_->time() != saved_.time
        || simulation_->size() != saved_.particles;
}

std::string Application::windowTitle() const
{
    auto const name = projectPath_ ? toUtf8(projectPath_->filename()) : std::string("Untitled");
    return std::format("{}{} - REBOUND GUI", name, hasUnsavedChanges() ? "*" : "");
}

void Application::requestQuit()
{
    runAfterSaveCheck(PendingAction::Quit);
}

void Application::runAfterSaveCheck(PendingAction action, std::size_t presetIndex)
{
    pendingAction_ = action;
    pendingPreset_ = presetIndex;
    if (hasUnsavedChanges())
    {
        running_ = false; // the state to save must not change while the user decides
        openUnsavedPopup_ = true;
    }
    else
    {
        runPendingAction();
    }
}

void Application::runPendingAction()
{
    auto const action = std::exchange(pendingAction_, PendingAction::None);
    switch (action)
    {
    case PendingAction::None:
        break;
    case PendingAction::Quit:
        quitRequested_ = true;
        break;
    case PendingAction::Open:
        openDialog();
        break;
    case PendingAction::NewFromPreset:
        loadPreset(pendingPreset_);
        break;
    }
}

void Application::drawUnsavedChangesPopup()
{
    constexpr char const* popupName = "Unsaved changes";
    if (openUnsavedPopup_)
    {
        ImGui::OpenPopup(popupName);
        openUnsavedPopup_ = false;
    }
    ImGui::SetNextWindowPos(ImGui::GetMainViewport()->GetCenter(), ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
    if (!ImGui::BeginPopupModal(popupName, nullptr, ImGuiWindowFlags_AlwaysAutoResize))
        return;
    auto const name = projectPath_ ? toUtf8(projectPath_->filename()) : std::string("The current simulation");
    ImGui::Text("%s has unsaved changes.", name.c_str());
    ImGui::TextDisabled("The setup or the state of the simulation changed since it was last saved.");
    ImGui::Spacing();
    if (ImGui::Button("Save"))
    {
        ImGui::CloseCurrentPopup();
        if (saveProject())
            runPendingAction();
        else if (!openPathPopup_) // failed or cancelled (otherwise: waiting for a typed path)
            pendingAction_ = PendingAction::None;
    }
    ImGui::SameLine();
    if (ImGui::Button("Discard changes"))
    {
        ImGui::CloseCurrentPopup();
        runPendingAction();
    }
    ImGui::SameLine();
    if (ImGui::Button("Cancel") || ImGui::IsKeyPressed(ImGuiKey_Escape))
    {
        ImGui::CloseCurrentPopup();
        pendingAction_ = PendingAction::None;
    }
    ImGui::EndPopup();
}

void Application::drawPathPopup()
{
    constexpr char const* popupName = "Project file";
    if (openPathPopup_)
    {
        ImGui::OpenPopup(popupName);
        openPathPopup_ = false;
    }
    ImGui::SetNextWindowPos(ImGui::GetMainViewport()->GetCenter(), ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
    if (!ImGui::BeginPopupModal(popupName, nullptr, ImGuiWindowFlags_AlwaysAutoResize))
        return;
    ImGui::TextUnformatted(pathPopupSaves_ ? "Save the project to:" : "Open a project or a REBOUND file:");
    if (ImGui::IsWindowAppearing())
        ImGui::SetKeyboardFocusHere();
    ImGui::SetNextItemWidth(ImGui::GetFontSize() * 30.0f);
    bool const entered = ImGui::InputText("##path", &typedProjectPath_, ImGuiInputTextFlags_EnterReturnsTrue);
    if ((ImGui::Button("OK") || entered) && !typedProjectPath_.empty())
    {
        ImGui::CloseCurrentPopup();
        std::filesystem::path const path(typedProjectPath_);
        if (pathPopupSaves_)
        {
            if (saveProjectTo(withProjectExtension(path)))
                runPendingAction();
            else
                pendingAction_ = PendingAction::None;
        }
        else
        {
            openFile(path);
        }
    }
    ImGui::SameLine();
    if (ImGui::Button("Cancel") || ImGui::IsKeyPressed(ImGuiKey_Escape))
    {
        ImGui::CloseCurrentPopup();
        pendingAction_ = PendingAction::None;
    }
    ImGui::EndPopup();
}

// ---------------------------------------------------------------------------
// Browse buttons
// ---------------------------------------------------------------------------

bool Application::browseButton(char const* id, std::string& path, BrowseMode mode, char const* filterName,
    char const* filterSpec)
{
    if (!fileDialog::available())
        return false; // paths are typed
    if (id)
    {
        ImGui::SameLine();
        if (!ImGui::Button(std::format("...{}", id).c_str()))
            return false;
    }
    std::array const filters { fileDialog::Filter { filterName, filterSpec } };
    std::span<fileDialog::Filter const> const filterList
        = filterName ? std::span<fileDialog::Filter const>(filters) : std::span<fileDialog::Filter const> {};
    std::filesystem::path const current(path);
    fileDialog::Result result;
    switch (mode)
    {
    case BrowseMode::Open:
        result = fileDialog::open("Open", filterList, current);
        break;
    case BrowseMode::Save:
        result = fileDialog::save("Save as", filterList, current);
        break;
    case BrowseMode::Folder:
        result = fileDialog::pickFolder("Choose a directory", current);
        break;
    }
    if (!result)
    {
        log(LogMessage::Level::Error, result.error());
        return false;
    }
    if (!*result)
        return false;
    path = toUtf8(**result);
    return true;
}

} // namespace rgui

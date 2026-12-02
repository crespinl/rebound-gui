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

#include "gui/SetupPanel.hpp"

#include "core/Presets.hpp"

#include <imgui.h>
#include <imgui_stdlib.h>

#include <algorithm>
#include <format>
#include <numbers>
#include <string>

namespace rgui
{

namespace
{

constexpr double radToDeg = 180.0 / std::numbers::pi;

std::string withUnit(std::string_view unit)
{
    return unit.empty() ? std::string("%.10g") : std::format("%.10g {}", unit);
}

bool inputDouble(char const* label, double& value, std::string const& format = "%.10g")
{
    return ImGui::InputDouble(label, &value, 0.0, 0.0, format.c_str());
}

bool inputDouble3(char const* label, std::array<double, 3>& value, std::string const& format)
{
    return ImGui::InputScalarN(label, ImGuiDataType_Double, value.data(), 3, nullptr, nullptr, format.c_str());
}

bool inputAngle(char const* label, double& radians)
{
    double degrees = radians * radToDeg;
    if (ImGui::InputDouble(label, &degrees, 0.0, 0.0, "%.8g deg"))
    {
        radians = degrees / radToDeg;
        return true;
    }
    return false;
}

void helpMarker(std::string_view text)
{
    ImGui::SameLine();
    ImGui::TextDisabled("(?)");
    if (ImGui::BeginItemTooltip())
    {
        ImGui::PushTextWrapPos(ImGui::GetFontSize() * 30.0f);
        ImGui::TextUnformatted(text.data(), text.data() + text.size());
        ImGui::PopTextWrapPos();
        ImGui::EndTooltip();
    }
}

template<typename Enum, std::size_t N>
bool enumCombo(char const* label, Enum& value, std::array<char const*, N> const& names)
{
    int index = static_cast<int>(value);
    if (ImGui::Combo(label, &index, names.data(), static_cast<int>(N)))
    {
        value = static_cast<Enum>(index);
        return true;
    }
    return false;
}

std::optional<std::size_t> drawPresets(SetupPanelState& state)
{
    auto const list = presets();
    state.presetIndex = std::clamp(state.presetIndex, 0, static_cast<int>(list.size()) - 1);
    ImGui::SetNextItemWidth(-ImGui::CalcTextSize("Load").x - ImGui::GetStyle().FramePadding.x * 4.0f);
    if (ImGui::BeginCombo("##preset", list[state.presetIndex].name.data()))
    {
        for (int i = 0; i < static_cast<int>(list.size()); ++i)
        {
            if (ImGui::Selectable(list[i].name.data(), i == state.presetIndex))
                state.presetIndex = i;
            ImGui::SetItemTooltip("%s", list[i].description.data());
        }
        ImGui::EndCombo();
    }
    ImGui::SameLine();
    std::optional<std::size_t> requested;
    if (ImGui::Button("Load"))
        requested = static_cast<std::size_t>(state.presetIndex);
    ImGui::TextDisabled("%s", list[state.presetIndex].description.data());
    return requested;
}

bool drawUnits(SimulationSetup& setup)
{
    bool changed = false;
    auto const& current = unitInfo(setup.units);
    if (ImGui::BeginCombo("Units", current.name.data()))
    {
        for (auto const& info : unitSystems)
        {
            if (ImGui::Selectable(info.name.data(), info.system == setup.units))
            {
                setup.units = info.system;
                if (info.system != UnitSystem::Custom)
                    setup.G = info.G;
                changed = true;
            }
        }
        ImGui::EndCombo();
    }
    helpMarker("REBOUND is unit-less: only G matters. Changing units does not convert the values of existing "
               "bodies.");
    ImGui::BeginDisabled(setup.units != UnitSystem::Custom);
    changed |= inputDouble("G", setup.G, "%.12g");
    ImGui::EndDisabled();
    return changed;
}

bool drawIntegrator(SimulationSetup& setup)
{
    bool changed = false;
    auto& s = setup.integrator;
    auto const& current = integratorDescription(s.type);
    auto const time = unitInfo(setup.units).time;

    if (ImGui::BeginCombo("Integrator##type", current.label.data()))
    {
        for (auto const& desc : integratorDescriptions)
        {
            if (ImGui::Selectable(desc.label.data(), desc.type == s.type))
            {
                s.type = desc.type;
                changed = true;
            }
            ImGui::SetItemTooltip("%s", desc.summary.data());
        }
        ImGui::EndCombo();
    }
    helpMarker(current.summary);

    changed |= inputDouble(current.fixedTimestep ? "Timestep" : "Initial timestep", s.dt, withUnit(time));

    switch (s.type)
    {
    case IntegratorType::IAS15:
        changed |= inputDouble("Epsilon", s.ias15Epsilon, "%.3g");
        helpMarker("Precision parameter. The default 1e-9 gives machine precision for most problems.");
        changed |= enumCombo("Timestep criterion", s.ias15AdaptiveMode, ias15AdaptiveModeNames);
        helpMarker("PRS23 (REBOUND's default) uses a per-particle timescale: it can shrink the timestep "
                   "without bound when a particle's acceleration passes through zero (e.g. symmetric "
                   "configurations). Global uses max(error)/max(acceleration) over all particles.");
        changed |= inputDouble("Minimum timestep", s.ias15MinDt, withUnit(time));
        helpMarker("0 = no minimum. A minimum can prevent the integration from stalling during very close "
                   "encounters, at the cost of accuracy.");
        break;
    case IntegratorType::WHFast:
    {
        int corrector = static_cast<int>(std::ranges::find(whfastCorrectorOrders, s.whfastCorrector)
            - whfastCorrectorOrders.begin());
        static constexpr std::array correctorNames { "None", "3rd order", "5th order", "7th order", "11th order",
            "17th order" };
        if (ImGui::Combo("Symplectic corrector", &corrector, correctorNames.data(),
                static_cast<int>(correctorNames.size())))
        {
            s.whfastCorrector = whfastCorrectorOrders[static_cast<std::size_t>(corrector)];
            changed = true;
        }
        helpMarker("Correctors improve accuracy, but they are applied at every synchronization: with safe mode on, "
                   "or with frequent outputs and trails, each step becomes much slower (about 30x for 11th order). "
                   "Use them with safe mode off and infrequent outputs.");
        changed |= enumCombo("Coordinates", s.whfastCoordinates, whfastCoordinateNames);
        changed |= ImGui::Checkbox("Safe mode", &s.whfastSafeMode);
        helpMarker("Synchronizes after every step. Disable for speed only if you do not modify particles "
                   "between steps.");
        break;
    }
    case IntegratorType::Mercurius:
    case IntegratorType::TRACE:
        changed |= inputDouble("Critical radius (Hill radii)", s.hybridRCritHill, "%.4g");
        helpMarker("Close encounters within this many Hill radii are integrated with a high order scheme.");
        break;
    case IntegratorType::BS:
        changed |= inputDouble("Relative tolerance", s.bsEpsRel, "%.3g");
        changed |= inputDouble("Absolute tolerance", s.bsEpsAbs, "%.3g");
        break;
    case IntegratorType::Leapfrog:
        break;
    }
    return changed;
}

bool drawPhysics(SimulationSetup& setup)
{
    bool changed = false;
    auto const length = unitInfo(setup.units).length;
    auto const type = setup.integrator.type;
    bool const compensatedAvailable
        = type == IntegratorType::IAS15 || type == IntegratorType::Leapfrog || type == IntegratorType::BS;

    ImGui::BeginDisabled(!compensatedAvailable);
    changed |= enumCombo("Gravity", setup.gravity, std::array { "Basic (direct sum)", "Compensated (direct sum)" });
    ImGui::EndDisabled();
    helpMarker("Compensated summation reduces round-off errors. Only used by IAS15, Leapfrog and BS; the other "
               "integrators use their own gravity routine.");

    changed |= inputDouble("Softening", setup.softening, withUnit(length));
    helpMarker("Gravitational softening length. Use 0 for point masses (planetary systems).");

    changed |= enumCombo("Collisions", setup.collision, std::array { "None", "Direct", "Line (swept)" });
    helpMarker("Direct checks overlaps at the end of each step. Line also catches collisions during the step "
               "(recommended for hybrid integrators). Bodies need a radius.");
    ImGui::BeginDisabled(setup.collision == CollisionDetection::None);
    changed |= enumCombo("Resolution", setup.collisionResolution,
        std::array { "Merge (conserves mass and momentum)", "Hard sphere (bounce)", "Halt simulation" });
    ImGui::EndDisabled();

    changed |= ImGui::Checkbox("Move to center of mass frame", &setup.moveToCom);
    return changed;
}

bool drawBodyEditor(SimulationSetup& setup, std::size_t index)
{
    bool changed = false;
    auto& body = setup.bodies[index];
    auto const& units = unitInfo(setup.units);
    std::string const velocityUnit
        = units.length.empty() ? std::string() : std::format("{}/{}", units.length, units.time);

    changed |= ImGui::InputText("Name", &body.name);
    changed |= inputDouble("Mass", body.mass, withUnit(units.mass));
    helpMarker("A mass of 0 makes a test particle: it feels gravity but does not exert any.");
    changed |= inputDouble("Radius", body.radius, withUnit(units.length));
    helpMarker("Physical radius, used for collisions and to size the body in the viewport.");
    changed |= ImGui::ColorEdit3("Color", body.color.data());

    int mode = static_cast<int>(body.mode);
    changed |= ImGui::RadioButton("Cartesian", &mode, static_cast<int>(BodyInitMode::Cartesian));
    ImGui::SameLine();
    changed |= ImGui::RadioButton("Orbital elements", &mode, static_cast<int>(BodyInitMode::Orbital));
    body.mode = static_cast<BodyInitMode>(mode);

    if (body.mode == BodyInitMode::Cartesian)
    {
        changed |= inputDouble3("Position", body.position, withUnit(units.length));
        changed |= inputDouble3("Velocity", body.velocity, withUnit(velocityUnit));
        return changed;
    }

    // Orbital elements
    auto primaryLabel = [&](int primary) {
        if (primary == primaryJacobi)
            return std::string("Center of mass of previous bodies (Jacobi)");
        auto const& other = setup.bodies[static_cast<std::size_t>(primary)];
        return std::format("#{} {}", primary, other.name);
    };
    bool const primaryValid = body.primary == primaryJacobi
        || (body.primary >= 0 && static_cast<std::size_t>(body.primary) < index);
    if (ImGui::BeginCombo("Primary", primaryValid ? primaryLabel(body.primary).c_str() : "(invalid)"))
    {
        for (int p = primaryJacobi; p < static_cast<int>(index); ++p)
        {
            if (ImGui::Selectable(primaryLabel(p).c_str(), p == body.primary))
            {
                body.primary = p;
                changed = true;
            }
        }
        ImGui::EndCombo();
    }
    changed |= inputDouble("Semi-major axis a", body.a, withUnit(units.length));
    helpMarker("Negative for hyperbolic orbits (e > 1).");
    changed |= inputDouble("Eccentricity e", body.e, "%.10g");
    changed |= inputAngle("Inclination", body.inc);
    changed |= inputAngle("Long. of ascending node", body.Omega);
    changed |= inputAngle("Argument of pericenter", body.omega);
    changed |= enumCombo("Anomaly type", body.anomalyType, std::array { "True anomaly f", "Mean anomaly M" });
    changed |= inputAngle(body.anomalyType == AnomalyType::True ? "True anomaly" : "Mean anomaly", body.anomaly);
    return changed;
}

bool drawBodies(SimulationSetup& setup, SetupPanelState& state)
{
    bool changed = false;
    auto& bodies = setup.bodies;
    if (state.selectedBody && *state.selectedBody >= bodies.size())
        state.selectedBody.reset();

    if (ImGui::Button("Add body"))
    {
        BodySpec body;
        body.name = std::format("Body {}", bodies.size());
        body.color = defaultColor(bodies.size());
        if (bodies.empty())
        {
            body.mass = 1.0;
        }
        else
        {
            // A sensible default: a small planet on a circular orbit outside the last body.
            body.mode = BodyInitMode::Orbital;
            body.mass = 1e-6 * bodies.front().mass;
            body.primary = primaryJacobi;
            double maxA = 0.0;
            for (auto const& b : bodies)
                if (b.mode == BodyInitMode::Orbital)
                    maxA = std::max(maxA, b.a);
            body.a = maxA > 0.0 ? maxA * 1.5 : 1.0;
        }
        bodies.push_back(std::move(body));
        state.selectedBody = bodies.size() - 1;
        changed = true;
    }
    ImGui::SameLine();
    ImGui::BeginDisabled(!state.selectedBody);
    if (ImGui::Button("Duplicate") && state.selectedBody)
    {
        auto copy = bodies[*state.selectedBody];
        copy.name += " (copy)";
        bodies.insert(bodies.begin() + static_cast<std::ptrdiff_t>(*state.selectedBody) + 1, std::move(copy));
        state.selectedBody = *state.selectedBody + 1;
        changed = true;
    }
    ImGui::SameLine();
    if (ImGui::Button("Remove") && state.selectedBody)
    {
        auto const removed = static_cast<int>(*state.selectedBody);
        bodies.erase(bodies.begin() + removed);
        // Keep primaries pointing at the same bodies.
        for (auto& b : bodies)
        {
            if (b.primary == removed)
                b.primary = primaryJacobi;
            else if (b.primary > removed)
                --b.primary;
        }
        state.selectedBody.reset();
        changed = true;
    }
    ImGui::EndDisabled();
    ImGui::SameLine();
    ImGui::BeginDisabled(bodies.empty());
    if (ImGui::Button("Clear all"))
    {
        bodies.clear();
        state.selectedBody.reset();
        changed = true;
    }
    ImGui::EndDisabled();

    ImGuiTableFlags const flags = ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersOuter | ImGuiTableFlags_ScrollY
        | ImGuiTableFlags_Resizable;
    float const height = ImGui::GetTextLineHeightWithSpacing() * std::clamp<float>(bodies.size() + 1.5f, 3.0f, 10.0f);
    if (ImGui::BeginTable("bodies", 4, flags, ImVec2(0, height)))
    {
        ImGui::TableSetupScrollFreeze(0, 1);
        ImGui::TableSetupColumn("#", ImGuiTableColumnFlags_WidthFixed);
        ImGui::TableSetupColumn("Name");
        ImGui::TableSetupColumn("Mass");
        ImGui::TableSetupColumn("Init", ImGuiTableColumnFlags_WidthFixed);
        ImGui::TableHeadersRow();

        ImGuiListClipper clipper;
        clipper.Begin(static_cast<int>(bodies.size()));
        while (clipper.Step())
        {
            for (int row = clipper.DisplayStart; row < clipper.DisplayEnd; ++row)
            {
                auto const& body = bodies[static_cast<std::size_t>(row)];
                ImGui::TableNextRow();
                ImGui::TableNextColumn();
                ImGui::PushID(row);
                ImGui::ColorButton("##c", ImVec4(body.color[0], body.color[1], body.color[2], 1.0f),
                    ImGuiColorEditFlags_NoTooltip, ImVec2(10, 10));
                ImGui::SameLine();
                bool const isSelected = state.selectedBody == static_cast<std::size_t>(row);
                if (ImGui::Selectable(std::to_string(row).c_str(), isSelected,
                        ImGuiSelectableFlags_SpanAllColumns))
                    state.selectedBody = static_cast<std::size_t>(row);
                ImGui::PopID();
                ImGui::TableNextColumn();
                ImGui::TextUnformatted(body.name.c_str());
                ImGui::TableNextColumn();
                ImGui::Text("%.4g", body.mass);
                ImGui::TableNextColumn();
                ImGui::TextUnformatted(body.mode == BodyInitMode::Cartesian ? "xyz" : "orbit");
            }
        }
        ImGui::EndTable();
    }

    if (state.selectedBody)
    {
        ImGui::SeparatorText(std::format("Body #{}", *state.selectedBody).c_str());
        ImGui::PushID("body-editor");
        changed |= drawBodyEditor(setup, *state.selectedBody);
        ImGui::PopID();
    }
    return changed;
}

} // namespace

SetupPanelResult drawSetupPanel(SimulationSetup& setup, SetupPanelState& state)
{
    SetupPanelResult result;
    if (!ImGui::Begin("Setup"))
    {
        ImGui::End();
        return result;
    }
    ImGui::PushItemWidth(-ImGui::GetFontSize() * 11.0f);

    ImGui::SeparatorText("Start from a preset");
    result.presetRequested = drawPresets(state);

    ImGui::SeparatorText("Simulation");
    result.changed |= ImGui::InputText("Title", &setup.title);
    result.changed |= drawUnits(setup);

    if (ImGui::CollapsingHeader("Integrator", ImGuiTreeNodeFlags_DefaultOpen))
        result.changed |= drawIntegrator(setup);
    if (ImGui::CollapsingHeader("Physics"))
        result.changed |= drawPhysics(setup);
    if (ImGui::CollapsingHeader(std::format("Bodies ({})###bodies", setup.bodies.size()).c_str(),
            ImGuiTreeNodeFlags_DefaultOpen))
        result.changed |= drawBodies(setup, state);

    ImGui::PopItemWidth();
    ImGui::End();
    return result;
}

} // namespace rgui

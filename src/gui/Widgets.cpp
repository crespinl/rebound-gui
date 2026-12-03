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

#include "gui/Widgets.hpp"

#include <imgui_internal.h> // ClearActiveID

#include <algorithm>
#include <concepts>
#include <ranges>
#include <string>

namespace rgui::widgets
{

namespace
{

// The part of an ImGui label that is displayed (before any "##").
std::string_view visible_label(char const* label)
{
    std::string_view const text(label);
    return text.substr(0, text.find("##"));
}

float text_width(std::string_view text)
{
    return ImGui::CalcTextSize(text.data(), text.data() + text.size()).x;
}

void text(std::string_view value)
{
    ImGui::TextUnformatted(value.data(), value.data() + value.size());
}

// Draws [field][unit][label] within the current item width. `field` draws the
// value widget with the given hidden label, `unit` draws the unit in a column
// `unit_width` wide. The label goes where ImGui puts its own labels, whatever the
// unit's actual width. Grouped so that tooltips and hover tests apply to the whole.
template<std::invocable<char const*> Field, std::invocable<> Unit>
bool field_with_unit(char const* label, float unit_width, Field const& field, Unit const& unit)
{
    float const spacing = ImGui::GetStyle().ItemInnerSpacing.x;
    float const total_width = ImGui::CalcItemWidth();
    float const reserved = unit_width > 0.0f ? unit_width + spacing : 0.0f;
    float const start_x = ImGui::GetCursorPosX();

    ImGui::PushID(label);
    ImGui::BeginGroup();
    ImGui::SetNextItemWidth(std::max(total_width - reserved, 1.0f));
    bool const changed = field("##value");
    if (unit_width > 0.0f)
    {
        ImGui::SameLine(0.0f, spacing);
        unit();
    }
    if (auto const shown = visible_label(label); !shown.empty())
    {
        ImGui::SameLine(start_x + total_width + spacing);
        text(shown);
    }
    ImGui::EndGroup();
    ImGui::PopID();
    return changed;
}

template<std::invocable<char const*> Field>
bool field_with_text_unit(
    char const* label, std::string_view unit, Field const& field, std::string_view reserve_unit = {})
{
    float const width = std::max(unit.empty() ? 0.0f : text_width(unit), text_width(reserve_unit));
    return field_with_unit(label, width, field, [&] { text(unit); });
}

} // namespace

bool input_double(char const* label, double& value, std::string_view unit, char const* format)
{
    return field_with_text_unit(label, unit,
        [&](char const* id) { return ImGui::InputDouble(id, &value, 0.0, 0.0, format); });
}

bool input_double3(char const* label, std::array<double, 3>& value, std::string_view unit,
    std::string_view reserve_unit, char const* format)
{
    static constexpr std::array<std::string_view, 3> axes { "x", "y", "z" };
    return field_with_text_unit(label, unit, [&](char const* id) {
        // Called right after the width of the whole field was set: split it between the components.
        float const spacing = ImGui::GetStyle().ItemInnerSpacing.x;
        float const axis_width = std::ranges::max(axes | std::views::transform(text_width));
        float const total_width = ImGui::CalcItemWidth();
        float const component_width = std::max(
            (total_width - static_cast<float>(axes.size()) * (axis_width + spacing)
                - static_cast<float>(axes.size() - 1) * spacing)
                / static_cast<float>(axes.size()),
            1.0f);

        bool changed = false;
        ImGui::PushID(id);
        ImGui::AlignTextToFramePadding();
        for (auto const [i, axis] : std::views::enumerate(axes))
        {
            if (i > 0)
                ImGui::SameLine(0.0f, spacing);
            ImGui::PushID(static_cast<int>(i));
            ImGui::TextDisabled("%.*s", static_cast<int>(axis.size()), axis.data());
            // Pad so that the fields line up even if the axis names differ in width.
            ImGui::SameLine(0.0f, spacing + axis_width - text_width(axis));
            ImGui::SetNextItemWidth(component_width);
            changed |= ImGui::InputDouble("##component", &value[static_cast<std::size_t>(i)], 0.0, 0.0, format);
            ImGui::PopID();
        }
        ImGui::PopID();
        return changed;
    }, reserve_unit);
}

bool input_double_units(char const* label, double& value, std::span<DisplayUnit const> units, char const* format)
{
    if (units.empty())
        return input_double(label, value, {}, format);

    auto const& style = ImGui::GetStyle();
    float const widest = std::ranges::max(units | std::views::transform([](auto const& u) { return text_width(u.name); }));
    float const combo_width = widest + style.FramePadding.x * 2.0f + ImGui::GetFrameHeight();

    // The chosen unit lives in the window's state storage, keyed by this widget's ID.
    ImGui::PushID(label);
    ImGuiID const unit_key = ImGui::GetID("unit");
    ImGui::PopID();
    auto* storage = ImGui::GetStateStorage();
    int const selected = std::clamp(storage->GetInt(unit_key, 0), 0, static_cast<int>(units.size()) - 1);
    auto const& unit = units[static_cast<std::size_t>(selected)];

    return field_with_unit(
        label, combo_width,
        [&](char const* id) {
            double displayed = value * unit.scale;
            if (!ImGui::InputDouble(id, &displayed, 0.0, 0.0, format))
                return false;
            value = displayed / unit.scale;
            return true;
        },
        [&] {
            ImGui::SetNextItemWidth(combo_width);
            if (ImGui::BeginCombo("##unit", std::string(unit.name).c_str()))
            {
                for (auto const [i, choice] : std::views::enumerate(units))
                {
                    if (ImGui::Selectable(std::string(choice.name).c_str(), i == selected))
                        storage->SetInt(unit_key, static_cast<int>(i));
                }
                ImGui::EndCombo();
            }
        });
}

bool slider_double(char const* label, double& value, double min, double max, std::string_view unit,
    char const* format, ImGuiSliderFlags flags, std::optional<double> reset_value)
{
    return field_with_text_unit(label, unit, [&](char const* id) {
        bool changed = ImGui::SliderScalar(id, ImGuiDataType_Double, &value, &min, &max, format, flags);
        if (reset_value && ImGui::IsItemHovered() && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left))
        {
            value = *reset_value;
            // Release the slider, or it would keep following the mouse while the button is held.
            ImGui::ClearActiveID();
            changed = true;
        }
        return changed;
    });
}

void selectable_text(char const* id, std::string const& text)
{
    // A read-only InputText without frame: ImGui has no selectable text widget.
    ImVec2 const size = ImGui::CalcTextSize(text.c_str());
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(0.0f, 0.0f));
    ImGui::PushStyleVar(ImGuiStyleVar_FrameBorderSize, 0.0f);
    for (auto const color : { ImGuiCol_FrameBg, ImGuiCol_FrameBgHovered, ImGuiCol_FrameBgActive })
        ImGui::PushStyleColor(color, ImVec4(0.0f, 0.0f, 0.0f, 0.0f));

    // ImGui never writes to a read-only buffer.
    auto* buffer = const_cast<char*>(text.c_str());
    auto const capacity = text.size() + 1;
    // One extra pixel so that the text cursor stays visible at the end of the line.
    ImVec2 const box(size.x + 1.0f, size.y);
    if (text.contains('\n'))
    {
        ImGui::InputTextMultiline(id, buffer, capacity, ImVec2(box.x, box.y + 1.0f),
            ImGuiInputTextFlags_ReadOnly | ImGuiInputTextFlags_NoHorizontalScroll);
    }
    else
    {
        ImGui::SetNextItemWidth(box.x);
        ImGui::InputText(id, buffer, capacity, ImGuiInputTextFlags_ReadOnly);
    }

    ImGui::PopStyleColor(3);
    ImGui::PopStyleVar(2);
}

} // namespace rgui::widgets

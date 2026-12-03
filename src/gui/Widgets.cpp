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
// value widget with the given hidden label, `unit` draws the unit (at most
// `unit_width` wide). Grouped so that tooltips and hover tests apply to the whole.
template<std::invocable<char const*> Field, std::invocable<> Unit>
bool field_with_unit(char const* label, float unit_width, Field const& field, Unit const& unit)
{
    float const spacing = ImGui::GetStyle().ItemInnerSpacing.x;
    float const total_width = ImGui::CalcItemWidth();
    float const reserved = unit_width > 0.0f ? unit_width + spacing : 0.0f;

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
        ImGui::SameLine(0.0f, spacing);
        text(shown);
    }
    ImGui::EndGroup();
    ImGui::PopID();
    return changed;
}

template<std::invocable<char const*> Field>
bool field_with_text_unit(char const* label, std::string_view unit, Field const& field)
{
    float const width = unit.empty() ? 0.0f : text_width(unit);
    return field_with_unit(label, width, field, [&] { text(unit); });
}

} // namespace

bool input_double(char const* label, double& value, std::string_view unit, char const* format)
{
    return field_with_text_unit(label, unit,
        [&](char const* id) { return ImGui::InputDouble(id, &value, 0.0, 0.0, format); });
}

bool input_double3(char const* label, std::array<double, 3>& value, std::string_view unit, char const* format)
{
    return field_with_text_unit(label, unit, [&](char const* id) {
        return ImGui::InputScalarN(id, ImGuiDataType_Double, value.data(), static_cast<int>(value.size()), nullptr,
            nullptr, format);
    });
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
    char const* format, ImGuiSliderFlags flags)
{
    return field_with_text_unit(label, unit, [&](char const* id) {
        return ImGui::SliderScalar(id, ImGuiDataType_Double, &value, &min, &max, format, flags);
    });
}

} // namespace rgui::widgets

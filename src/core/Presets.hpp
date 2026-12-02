#pragma once

#include "core/SimulationSetup.hpp"

#include <span>
#include <string_view>

namespace rgui
{

struct Preset
{
    std::string_view name;
    std::string_view description;
    SimulationSetup (*make)();
};

std::span<Preset const> presets();

} // namespace rgui

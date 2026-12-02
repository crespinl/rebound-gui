#pragma once

#include "core/SimulationSetup.hpp"

#include <cstddef>
#include <optional>

namespace rgui
{

struct SetupPanelState
{
    std::optional<std::size_t> selectedBody;
    int presetIndex = 0;
};

struct SetupPanelResult
{
    bool changed = false;      // the setup was edited
    bool presetLoaded = false; // the setup was replaced by a preset
};

// Editor for the initial conditions, integrator and physics options.
SetupPanelResult drawSetupPanel(SimulationSetup& setup, SetupPanelState& state);

} // namespace rgui

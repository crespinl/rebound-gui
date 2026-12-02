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
    bool changed = false; // the setup was edited
    // The user asked to load this preset. The panel does not replace the setup
    // itself: the application first asks about unsaved changes.
    std::optional<std::size_t> presetRequested;
};

// Editor for the initial conditions, integrator and physics options.
SetupPanelResult drawSetupPanel(SimulationSetup& setup, SetupPanelState& state);

} // namespace rgui

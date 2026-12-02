#pragma once

#include "core/SimulationSetup.hpp"

#include <string>

namespace rgui
{

struct CodeExportOptions
{
    double integrateUntil = 100.0; // the generated script integrates up to this time
    bool includeOutput = true;     // print time and energy error at the end
};

// A standalone Python script using the `rebound` package that recreates the
// simulation described by `setup`.
std::string exportPython(SimulationSetup const& setup, CodeExportOptions const& options = {});

// A standalone C `problem.c` using the REBOUND C library.
std::string exportC(SimulationSetup const& setup, CodeExportOptions const& options = {});

} // namespace rgui

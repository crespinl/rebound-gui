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

#pragma once

// Single entry point to include the REBOUND C API from C++.
// REBOUND headers use the C99 `restrict` keyword, which is not valid C++.

#ifndef restrict
#    define REBOUND_GUI_DEFINED_RESTRICT
#    if defined(_MSC_VER)
#        define restrict __restrict
#    else
#        define restrict __restrict__
#    endif
#endif

extern "C"
{
#include <rebound.h>

    // Declared in REBOUND's internal header but exported. Pops the oldest stored
    // message (first char is the type: 'i', 'w' or 'e'). Returns 0 if none.
    int reb_pop_message(char** messages, char* const buf);

    // Version string defined in rebound.c, e.g. "5.2.3".
    extern char const* reb_version_str;

    // Exported but declared in internal headers (binarydata.h, simulationarchive.h).
    // Serializes the simulation to a malloc'ed buffer in REBOUND's binary format.
    void reb_binarydata_simulation_to_stream(struct reb_simulation* r, char** bufp, size_t* sizep);
    // Reads a binary file / Simulationarchive from memory. The buffer must outlive the archive.
    // `warnings` receives a bit field of REB_BINARYDATA_ERROR_CODE values.
    struct reb_simulationarchive* reb_simulationarchive_create_from_buffer_with_messages(char* buffer, size_t size,
        int* warnings);
    void reb_simulation_init_from_simulationarchive_with_messages(struct reb_simulation* r,
        struct reb_simulationarchive* sa, int64_t snapshot, int* warnings);
}

#ifdef REBOUND_GUI_DEFINED_RESTRICT
#    undef restrict
#    undef REBOUND_GUI_DEFINED_RESTRICT
#endif

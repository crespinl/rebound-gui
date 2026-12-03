# rebound-gui: a graphical interface for the REBOUND N-body integrator.
# Copyright (C) 2026 crespinl
#
# This program is free software: you can redistribute it and/or modify
# it under the terms of the GNU General Public License as published by
# the Free Software Foundation, either version 3 of the License, or
# (at your option) any later version.
#
# This program is distributed in the hope that it will be useful,
# but WITHOUT ANY WARRANTY; without even the implied warranty of
# MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
# GNU General Public License for more details.
#
# You should have received a copy of the GNU General Public License
# along with this program.  If not, see <https://www.gnu.org/licenses/>.
#
# SPDX-License-Identifier: GPL-3.0-or-later

# Script run at build time (cmake -P) to turn a TTF file into a compressed C
# array with binary_to_compressed_c, the tool needs its output redirected and
# this keeps the redirection portable across generators.
#
# Expected variables: TOOL, INPUT, SYMBOL, OUTPUT.

foreach(var IN ITEMS TOOL INPUT SYMBOL OUTPUT)
    if(NOT DEFINED ${var})
        message(FATAL_ERROR "EmbedFont.cmake: ${var} is not defined")
    endif()
endforeach()

execute_process(
    COMMAND "${TOOL}" "${INPUT}" "${SYMBOL}"
    OUTPUT_FILE "${OUTPUT}.tmp"
    RESULT_VARIABLE result)
if(NOT result EQUAL 0)
    file(REMOVE "${OUTPUT}.tmp")
    message(FATAL_ERROR "Failed to embed font '${INPUT}' (exit code ${result})")
endif()
file(RENAME "${OUTPUT}.tmp" "${OUTPUT}")

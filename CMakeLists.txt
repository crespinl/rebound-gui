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

cmake_minimum_required(VERSION 3.24)

project(rebound-gui
    VERSION 0.1.0
    DESCRIPTION "Graphical user interface for the REBOUND N-body integrator"
    LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_BUILD_TYPE Release CACHE STRING "Build type" FORCE)
endif()

option(REBOUND_GUI_BUILD_TESTS "Build the rebound-gui unit tests" ON)

# Interface font, embedded in the executable at build time (see fonts/README.md).
# Relative paths are resolved from the source directory.
set(REBOUND_GUI_FONT "fonts/Inter.ttf" CACHE FILEPATH "TTF font used by the interface")
set(REBOUND_GUI_FONT_SIZE "16" CACHE STRING "Interface font size in pixels (before DPI scaling)")

include(cmake/Dependencies.cmake)

# ---------------------------------------------------------------------------
# Core library: everything that does not depend on the GUI. It can be tested
# and reused (e.g. by a future command line tool) without a window.
# ---------------------------------------------------------------------------
add_library(rebound_gui_core STATIC
    src/core/Units.cpp
    src/core/SimulationSetup.cpp
    src/core/Presets.cpp
    src/core/Simulation.cpp
    src/core/CodeExport.cpp
    src/core/DataExport.cpp
    src/core/Base64.cpp
    src/core/Project.cpp)
target_include_directories(rebound_gui_core PUBLIC src)
target_link_libraries(rebound_gui_core PUBLIC rebound nlohmann_json::nlohmann_json)
target_compile_definitions(rebound_gui_core PUBLIC REBOUND_GUI_VERSION="${PROJECT_VERSION}")
if(MSVC)
    target_compile_options(rebound_gui_core PRIVATE /W4)
else()
    target_compile_options(rebound_gui_core PRIVATE -Wall -Wextra -Wpedantic)
endif()

# ---------------------------------------------------------------------------
# Embedded interface font: the TTF file is compressed into a C array by
# binary_to_compressed_c (from Dear ImGui) every time it changes.
# ---------------------------------------------------------------------------
add_executable(binary_to_compressed_c fonts/binary_to_compressed_c.cpp)

cmake_path(ABSOLUTE_PATH REBOUND_GUI_FONT BASE_DIRECTORY "${CMAKE_SOURCE_DIR}"
    OUTPUT_VARIABLE rebound_gui_font_path)
set(rebound_gui_generated_dir "${CMAKE_CURRENT_BINARY_DIR}/generated")
set(rebound_gui_font_inl "${rebound_gui_generated_dir}/InterfaceFont.inl")
add_custom_command(
    OUTPUT "${rebound_gui_font_inl}"
    COMMAND ${CMAKE_COMMAND} -E make_directory "${rebound_gui_generated_dir}"
    COMMAND ${CMAKE_COMMAND}
        -DTOOL=$<TARGET_FILE:binary_to_compressed_c>
        -DINPUT=${rebound_gui_font_path}
        -DSYMBOL=interface_font
        -DOUTPUT=${rebound_gui_font_inl}
        -P "${CMAKE_SOURCE_DIR}/cmake/EmbedFont.cmake"
    DEPENDS binary_to_compressed_c "${rebound_gui_font_path}" "${CMAKE_SOURCE_DIR}/cmake/EmbedFont.cmake"
    COMMENT "Embedding interface font ${REBOUND_GUI_FONT}"
    VERBATIM)

# ---------------------------------------------------------------------------
# GUI application
# ---------------------------------------------------------------------------
add_executable(rebound-gui
    src/main.cpp
    src/gui/Application.cpp
    src/gui/Camera.cpp
    src/gui/Viewport.cpp
    src/gui/SetupPanel.cpp
    src/gui/Widgets.cpp
    src/gui/FrameRecorder.cpp
    src/gui/FileDialog.cpp
    src/gui/Fonts.cpp
    src/gui/ProjectGui.cpp
    "${rebound_gui_font_inl}")
target_include_directories(rebound-gui PRIVATE "${rebound_gui_generated_dir}")
target_compile_definitions(rebound-gui PRIVATE REBOUND_GUI_FONT_SIZE=${REBOUND_GUI_FONT_SIZE})
target_link_libraries(rebound-gui PRIVATE rebound_gui_core imgui glm::glm stb)
if(REBOUND_GUI_HAS_NFD)
    target_link_libraries(rebound-gui PRIVATE nfd)
    target_compile_definitions(rebound-gui PRIVATE REBOUND_GUI_HAS_NFD)
endif()
if(MSVC)
    target_compile_options(rebound-gui PRIVATE /W4)
else()
    target_compile_options(rebound-gui PRIVATE -Wall -Wextra -Wpedantic)
endif()

# ---------------------------------------------------------------------------
# Tests
# ---------------------------------------------------------------------------
if(REBOUND_GUI_BUILD_TESTS)
    enable_testing()
    add_executable(core_tests tests/core_tests.cpp)
    target_link_libraries(core_tests PRIVATE rebound_gui_core)
    add_test(NAME core_tests COMMAND core_tests)
endif()

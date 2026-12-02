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

# All third party dependencies are downloaded at configure time with
# FetchContent. Archives are pinned to a release (or a commit for stb) and
# verified with their SHA256 so builds are reproducible.

include(FetchContent)

set(FETCHCONTENT_QUIET OFF)

# ---------------------------------------------------------------------------
# REBOUND (C library). Upstream only ships a Makefile, so we build the sources
# ourselves as a static library.
# ---------------------------------------------------------------------------
FetchContent_Declare(rebound
    URL https://github.com/hannorein/rebound/archive/refs/tags/5.2.3.tar.gz
    URL_HASH SHA256=f2cfed8bb4627cd9289cbe3ea033f25d07a91e00a0eefae9f764ccf107898cfc
    DOWNLOAD_EXTRACT_TIMESTAMP TRUE)

# ---------------------------------------------------------------------------
# GLFW (window + input)
# ---------------------------------------------------------------------------
set(GLFW_BUILD_DOCS OFF CACHE BOOL "" FORCE)
set(GLFW_BUILD_TESTS OFF CACHE BOOL "" FORCE)
set(GLFW_BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
set(GLFW_INSTALL OFF CACHE BOOL "" FORCE)
FetchContent_Declare(glfw
    URL https://github.com/glfw/glfw/archive/refs/tags/3.5.1.tar.gz
    URL_HASH SHA256=5234f4f29473e9a06bc7847d8371858dd135d38466eeeaa652fdc9f8f9ff0c20
    DOWNLOAD_EXTRACT_TIMESTAMP TRUE)

# ---------------------------------------------------------------------------
# Dear ImGui (docking branch)
# ---------------------------------------------------------------------------
FetchContent_Declare(imgui
    URL https://github.com/ocornut/imgui/archive/refs/tags/v1.93.1-docking.tar.gz
    URL_HASH SHA256=055a0b9023905e7ad9c0852706a7b19ca4cc8a34e56f4b25732edb9d8efda961
    DOWNLOAD_EXTRACT_TIMESTAMP TRUE)

# ---------------------------------------------------------------------------
# GLM (vector maths for the camera)
# ---------------------------------------------------------------------------
set(GLM_BUILD_TESTS OFF CACHE BOOL "" FORCE)
set(GLM_BUILD_INSTALL OFF CACHE BOOL "" FORCE)
FetchContent_Declare(glm
    URL https://github.com/g-truc/glm/archive/refs/tags/1.0.3.tar.gz
    URL_HASH SHA256=6775e47231a446fd086d660ecc18bcd076531cfedd912fbd66e576b118607001
    DOWNLOAD_EXTRACT_TIMESTAMP TRUE)

# ---------------------------------------------------------------------------
# stb (PNG writing for screenshots / frame sequences)
# ---------------------------------------------------------------------------
FetchContent_Declare(stb
    URL https://github.com/nothings/stb/archive/6b5799bae8a1fe3792691ef4b72ae26434c3e799.tar.gz
    URL_HASH SHA256=87e9ecd2d2e0cb8fa35bf5a93ea6ca3999595ea4f0a4738ed1aac0a34cbd4da9
    DOWNLOAD_EXTRACT_TIMESTAMP TRUE)

# ---------------------------------------------------------------------------
# nlohmann/json (project files)
# ---------------------------------------------------------------------------
set(JSON_Install OFF CACHE BOOL "" FORCE)
FetchContent_Declare(nlohmann_json
    URL https://github.com/nlohmann/json/releases/download/v3.12.0/json.tar.xz
    URL_HASH SHA256=42f6e95cad6ec532fd372391373363b62a14af6d771056dbfc86160e6dfff7aa
    DOWNLOAD_EXTRACT_TIMESTAMP TRUE)

FetchContent_MakeAvailable(rebound glfw imgui glm stb nlohmann_json)

# ---------------------------------------------------------------------------
# Native file dialogs (nativefiledialog-extended). Windows and macOS use the
# system dialogs. On Linux, the xdg-desktop-portal backend (needs the D-Bus
# development files) gives the desktop's own dialog (KDE, GNOME...); GTK 3 is
# the alternative. Without either, the GUI falls back to typed paths.
# ---------------------------------------------------------------------------
option(REBOUND_GUI_FILE_DIALOGS "Use native file dialogs" ON)
set(REBOUND_GUI_HAS_NFD OFF)
if(REBOUND_GUI_FILE_DIALOGS)
    set(nfd_backend_available ON)
    if(UNIX AND NOT APPLE)
        find_package(PkgConfig)
        if(PkgConfig_FOUND)
            pkg_check_modules(REBOUND_GUI_DBUS QUIET dbus-1)
            pkg_check_modules(REBOUND_GUI_GTK3 QUIET gtk+-3.0)
        endif()
        if(REBOUND_GUI_DBUS_FOUND)
            set(NFD_PORTAL ON CACHE BOOL "" FORCE)
            message(STATUS "File dialogs: xdg-desktop-portal (D-Bus)")
        elseif(REBOUND_GUI_GTK3_FOUND)
            set(NFD_PORTAL OFF CACHE BOOL "" FORCE)
            message(STATUS "File dialogs: GTK 3")
        else()
            set(nfd_backend_available OFF)
            message(WARNING "Neither D-Bus (libdbus-1-dev) nor GTK 3 (libgtk-3-dev) development files were "
                            "found: native file dialogs are disabled.")
        endif()
    endif()
    if(nfd_backend_available)
        set(NFD_BUILD_TESTS OFF CACHE BOOL "" FORCE)
        set(NFD_INSTALL OFF CACHE BOOL "" FORCE)
        set(NFD_APPEND_EXTENSION ON CACHE BOOL "" FORCE)
        set(nfd_patch "")
        if(UNIX AND NOT APPLE)
            # Wayland support (dialogs attached to our window) needs one protocol
            # file from a git submodule that is not part of the release archive.
            FetchContent_Declare(xdg_foreign_protocol
                URL https://gitlab.freedesktop.org/wayland/wayland-protocols/-/raw/1.50/unstable/xdg-foreign/xdg-foreign-unstable-v1.xml
                URL_HASH SHA256=bf5ea82077193a03b511e04f483a2a1bcf7f91e3e93bc550be4a69a74c0ad571
                DOWNLOAD_NO_EXTRACT TRUE)
            FetchContent_MakeAvailable(xdg_foreign_protocol)
            pkg_check_modules(REBOUND_GUI_WAYLAND QUIET wayland-client)
            find_program(REBOUND_GUI_WAYLAND_SCANNER wayland-scanner)
            if(REBOUND_GUI_WAYLAND_FOUND AND REBOUND_GUI_WAYLAND_SCANNER)
                set(NFD_WAYLAND ON CACHE BOOL "" FORCE)
                set(nfd_patch PATCH_COMMAND ${CMAKE_COMMAND} -E copy
                    ${xdg_foreign_protocol_SOURCE_DIR}/xdg-foreign-unstable-v1.xml
                    <SOURCE_DIR>/3ps/wayland-protocols/unstable/xdg-foreign/xdg-foreign-unstable-v1.xml)
            else()
                set(NFD_WAYLAND OFF CACHE BOOL "" FORCE)
            endif()
        endif()
        FetchContent_Declare(nfd
            URL https://github.com/btzy/nativefiledialog-extended/archive/refs/tags/v1.4.1.tar.gz
            URL_HASH SHA256=4a01eafa921169f009f3e83bea8e287d9e5d0b94ca9064cf7f0a546652d7c884
            DOWNLOAD_EXTRACT_TIMESTAMP TRUE
            ${nfd_patch})
        FetchContent_MakeAvailable(nfd)
        set(REBOUND_GUI_HAS_NFD ON)
    endif()
endif()

find_package(OpenGL REQUIRED)
find_package(Threads REQUIRED)

# ---------------------------------------------------------------------------
# rebound target
# ---------------------------------------------------------------------------
set(REBOUND_SRC_DIR ${rebound_SOURCE_DIR}/src)
set(REBOUND_SOURCES
    rebound.c tree.c particle.c gravity.c integrator_whfast.c
    integrator_whfast512.c integrator_saba.c integrator_ias15.c
    integrator_sei.c integrator_bs.c integrator_leapfrog.c
    integrator_mercurius.c integrator_trace.c integrator_eos.c boundary.c
    binarydata.c output.c collision.c communication_mpi.c display.c tools.c
    rotations.c simulation.c derivatives.c simulationarchive.c glad.c
    integrator_janus.c transformations.c fmemopen.c server.c
    frequency_analysis.c)
list(TRANSFORM REBOUND_SOURCES PREPEND ${REBOUND_SRC_DIR}/)

# WHFast512 needs a hand written assembly kernel on x86_64 with GCC/Clang.
# Without it the C file compiles to stubs that report "AVX512 not supported".
if(CMAKE_SYSTEM_PROCESSOR MATCHES "^(x86_64|AMD64|amd64)$" AND NOT MSVC)
    enable_language(ASM)
    list(APPEND REBOUND_SOURCES ${REBOUND_SRC_DIR}/integrator_whfast512.s)
endif()

add_library(rebound STATIC ${REBOUND_SOURCES})
set_target_properties(rebound PROPERTIES
    C_STANDARD 99
    C_EXTENSIONS OFF
    POSITION_INDEPENDENT_CODE ON)
target_include_directories(rebound SYSTEM PUBLIC ${REBOUND_SRC_DIR})
target_compile_definitions(rebound PRIVATE _GNU_SOURCE)
if(WIN32)
    # Static build: make REB_API resolve to dllexport for everyone instead of dllimport.
    target_compile_definitions(rebound PUBLIC BUILDINGLIBREBOUND
        PRIVATE _CRT_SECURE_NO_WARNINGS _CRT_NONSTDC_NO_WARNINGS)
endif()
if(NOT MSVC)
    # Upstream code: do not flood our build output with its warnings.
    target_compile_options(rebound PRIVATE $<$<COMPILE_LANGUAGE:C>:-w>
                                           $<$<COMPILE_LANGUAGE:ASM>:-Wa,--noexecstack>)
endif()
if(UNIX AND NOT APPLE)
    target_link_libraries(rebound PUBLIC m rt)
endif()
target_link_libraries(rebound PUBLIC Threads::Threads)

# ---------------------------------------------------------------------------
# imgui target (core + GLFW/OpenGL3 backends + std::string helpers)
# ---------------------------------------------------------------------------
add_library(imgui STATIC
    ${imgui_SOURCE_DIR}/imgui.cpp
    ${imgui_SOURCE_DIR}/imgui_draw.cpp
    ${imgui_SOURCE_DIR}/imgui_tables.cpp
    ${imgui_SOURCE_DIR}/imgui_widgets.cpp
    ${imgui_SOURCE_DIR}/imgui_demo.cpp
    ${imgui_SOURCE_DIR}/backends/imgui_impl_glfw.cpp
    ${imgui_SOURCE_DIR}/backends/imgui_impl_opengl3.cpp
    ${imgui_SOURCE_DIR}/misc/cpp/imgui_stdlib.cpp)
target_include_directories(imgui SYSTEM PUBLIC
    ${imgui_SOURCE_DIR}
    ${imgui_SOURCE_DIR}/backends
    ${imgui_SOURCE_DIR}/misc/cpp)
target_compile_definitions(imgui PUBLIC IMGUI_DEFINE_MATH_OPERATORS)
target_link_libraries(imgui PUBLIC glfw OpenGL::GL)

# ---------------------------------------------------------------------------
# stb target (header only)
# ---------------------------------------------------------------------------
add_library(stb INTERFACE)
target_include_directories(stb SYSTEM INTERFACE ${stb_SOURCE_DIR})

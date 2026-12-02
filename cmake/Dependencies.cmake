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

FetchContent_MakeAvailable(rebound glfw imgui glm stb)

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

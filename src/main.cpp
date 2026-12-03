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

#include "core/Presets.hpp"
#include "gui/Application.hpp"
#include "gui/FileDialog.hpp"
#include "gui/Fonts.hpp"
#include "gui/FrameRecorder.hpp"

#include <GLFW/glfw3.h>
#include <imgui.h>
#include <imgui_impl_glfw.h>
#include <imgui_impl_opengl3.h>

#include <charconv>
#include <cstdio>
#include <cstdlib>
#include <exception>
#include <filesystem>
#include <memory>
#include <optional>
#include <print>
#include <ranges>
#include <span>
#include <string>
#include <string_view>

namespace
{

void glfw_error_callback(int error, char const* description)
{
    std::println(stderr, "GLFW error {}: {}", error, description);
}

struct GlfwContext
{
    GlfwContext() { ok = glfwInit() == GLFW_TRUE; }
    ~GlfwContext()
    {
        if (ok)
            glfwTerminate();
    }
    GlfwContext(GlfwContext const&) = delete;
    GlfwContext& operator=(GlfwContext const&) = delete;
    bool ok = false;
};

struct WindowDeleter
{
    void operator()(GLFWwindow* window) const { glfwDestroyWindow(window); }
};

struct Options
{
    std::optional<std::filesystem::path> file; // project or REBOUND file to open
    std::optional<std::filesystem::path> save_project;
    std::optional<std::size_t> preset;
    bool run = false;
    bool orbits = false;
    std::optional<double> speed;                     // simulated time per second, 0 = as fast as possible
    std::optional<std::filesystem::path> screenshot; // save the window after `frames` frames, then quit
    int frames = 120;
};

void print_usage()
{
    std::println("Usage: rebound-gui [options] [FILE]");
    std::println("  FILE                 project (.rgproj) or REBOUND binary file to open");
    std::println("  --preset N           start with preset number N:");
    for (auto const [i, preset] : std::views::enumerate(rgui::presets()))
        std::println("                         {} = {}", i, preset.name);
    std::println("  --run                start the simulation immediately");
    std::println("  --orbits             show osculating orbits");
    std::println("  --speed X            simulated time per second (0 = as fast as possible)");
    std::println("  --screenshot FILE    save a PNG of the window after --frames frames and quit");
    std::println("  --frames N           number of frames before the screenshot (default 120)");
    std::println("  --save-project FILE  save a project after --frames frames and quit");
}

std::optional<Options> parse_options(std::span<char* const> args)
{
    Options options;
    auto parse_int = [](std::string_view text) -> std::optional<int> {
        int value = 0;
        auto const [ptr, ec] = std::from_chars(text.data(), text.data() + text.size(), value);
        if (ec != std::errc {} || ptr != text.data() + text.size() || value < 0)
            return std::nullopt;
        return value;
    };
    for (std::size_t i = 1; i < args.size(); ++i)
    {
        std::string_view const arg = args[i];
        bool const has_value = i + 1 < args.size();
        if (arg == "--help" || arg == "-h")
        {
            print_usage();
            std::exit(EXIT_SUCCESS);
        }
        else if (arg == "--run")
        {
            options.run = true;
        }
        else if (arg == "--orbits")
        {
            options.orbits = true;
        }
        else if (arg == "--preset" && has_value)
        {
            auto const value = parse_int(args[++i]);
            if (!value)
                return std::nullopt;
            options.preset = static_cast<std::size_t>(*value);
        }
        else if (arg == "--frames" && has_value)
        {
            auto const value = parse_int(args[++i]);
            if (!value)
                return std::nullopt;
            options.frames = *value;
        }
        else if (arg == "--speed" && has_value)
        {
            std::string_view const text = args[++i];
            double value = 0.0;
            auto const [ptr, ec] = std::from_chars(text.data(), text.data() + text.size(), value);
            if (ec != std::errc {} || ptr != text.data() + text.size() || value < 0.0)
                return std::nullopt;
            options.speed = value;
        }
        else if (arg == "--screenshot" && has_value)
        {
            options.screenshot = args[++i];
        }
        else if (arg == "--save-project" && has_value)
        {
            options.save_project = args[++i];
        }
        else if (!arg.starts_with('-') && !options.file)
        {
            options.file = std::filesystem::path(arg);
        }
        else
        {
            return std::nullopt;
        }
    }
    return options;
}

int run(int argc, char** argv)
{
    auto const options = parse_options(std::span(argv, static_cast<std::size_t>(argc)));
    if (!options)
    {
        print_usage();
        return EXIT_FAILURE;
    }

    glfwSetErrorCallback(glfw_error_callback);
    GlfwContext glfw;
    if (!glfw.ok)
        return EXIT_FAILURE;

    char const* glsl_version = "#version 150";
    glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 3);
    glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 2);
    glfwWindowHint(GLFW_OPENGL_PROFILE, GLFW_OPENGL_CORE_PROFILE);
#ifdef __APPLE__
    glfwWindowHint(GLFW_OPENGL_FORWARD_COMPAT, GL_TRUE);
#endif
    glfwWindowHint(GLFW_SAMPLES, 4);

    float const content_scale = ImGui_ImplGlfw_GetContentScaleForMonitor(glfwGetPrimaryMonitor());
    std::unique_ptr<GLFWwindow, WindowDeleter> window(glfwCreateWindow(static_cast<int>(1600 * content_scale),
        static_cast<int>(950 * content_scale), "REBOUND GUI", nullptr, nullptr));
    if (!window)
        return EXIT_FAILURE;
    glfwMakeContextCurrent(window.get());
    glfwSwapInterval(1); // vsync

    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImGuiIO& io = ImGui::GetIO();
    io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard | ImGuiConfigFlags_DockingEnable;
    rgui::fonts::load_interface_font(io);
    ImGui::StyleColorsDark();
    ImGuiStyle& style = ImGui::GetStyle();
    style.ScaleAllSizes(content_scale);
    style.FontScaleDpi = content_scale;
    style.WindowRounding = 4.0f;
    style.FrameRounding = 3.0f;

    ImGui_ImplGlfw_InitForOpenGL(window.get(), true);
    ImGui_ImplOpenGL3_Init(glsl_version);
    rgui::fileDialog::initialize(window.get());

    {
        rgui::Application app;
        if (options->preset && !app.load_preset(*options->preset))
        {
            print_usage();
            return EXIT_FAILURE;
        }
        if (options->orbits)
        {
            auto settings = app.view_settings();
            settings.show_orbits = true;
            app.set_view_settings(settings);
        }
        if (options->file && !app.open_file(*options->file))
            std::println(stderr, "Cannot open {}", options->file->string());
        if (options->speed)
            app.set_speed(*options->speed);
        app.set_running(options->run);

        int frame_count = 0;
        std::string title;
        bool const scripted = options->screenshot || options->save_project;
        while (!app.wants_to_quit())
        {
            if (glfwWindowShouldClose(window.get()))
            {
                // The application asks about unsaved changes first.
                glfwSetWindowShouldClose(window.get(), GLFW_FALSE);
                app.request_quit();
            }
            if (auto new_title = app.window_title(); new_title != title)
            {
                title = std::move(new_title);
                glfwSetWindowTitle(window.get(), title.c_str());
            }
            glfwPollEvents();
            if (glfwGetWindowAttrib(window.get(), GLFW_ICONIFIED) != 0)
            {
                ImGui_ImplGlfw_Sleep(10);
                continue;
            }

            ImGui_ImplOpenGL3_NewFrame();
            ImGui_ImplGlfw_NewFrame();
            ImGui::NewFrame();
            app.frame();
            ImGui::Render();

            int width = 0, height = 0;
            glfwGetFramebufferSize(window.get(), &width, &height);
            glViewport(0, 0, width, height);
            glClearColor(0.05f, 0.05f, 0.07f, 1.0f);
            glClear(GL_COLOR_BUFFER_BIT);
            ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());

            app.after_render(width, height, io.DisplayFramebufferScale.x, io.DisplayFramebufferScale.y);
            if (scripted && ++frame_count >= options->frames)
            {
                if (options->screenshot)
                {
                    if (auto error = rgui::write_png(*options->screenshot, { 0, 0, width, height }, height))
                        std::println(stderr, "{}", *error);
                }
                if (options->save_project && !app.save_project_to(*options->save_project))
                    std::println(stderr, "Cannot save {}", options->save_project->string());
                break;
            }
            glfwSwapBuffers(window.get());
        }
    }

    rgui::fileDialog::shutdown();
    ImGui_ImplOpenGL3_Shutdown();
    ImGui_ImplGlfw_Shutdown();
    ImGui::DestroyContext();
    return EXIT_SUCCESS;
}

} // namespace

int main(int argc, char** argv)
{
    try
    {
        return run(argc, argv);
    }
    // C stdio rather than std::println, which may throw itself.
    catch (std::exception const& e)
    {
        std::fputs("Fatal error: ", stderr);
        std::fputs(e.what(), stderr);
        std::fputs("\n", stderr);
    }
    catch (...)
    {
        std::fputs("Fatal error: unknown exception\n", stderr);
    }
    return EXIT_FAILURE;
}

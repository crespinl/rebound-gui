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

#include "gui/FileDialog.hpp"

#ifdef REBOUND_GUI_HAS_NFD
#    if defined(_WIN32)
#        define GLFW_EXPOSE_NATIVE_WIN32
#    elif defined(__APPLE__)
#        define GLFW_EXPOSE_NATIVE_COCOA
#    else
#        define GLFW_EXPOSE_NATIVE_X11
#        if defined(NFD_WAYLAND) || __has_include(<wayland-client.h>)
#            define GLFW_EXPOSE_NATIVE_WAYLAND
#        endif
#    endif
#    include <GLFW/glfw3.h>
#    include <nfd.h>
#    include <nfd_glfw3.h>
#endif

#include <format>
#include <memory>
#include <string>
#include <vector>

namespace rgui::fileDialog
{

#ifdef REBOUND_GUI_HAS_NFD

namespace
{

GLFWwindow* window = nullptr;
bool initialized = false;

struct PathDeleter
{
    void operator()(nfdu8char_t* path) const { NFD_FreePathU8(path); }
};

std::string u8(std::filesystem::path const& path)
{
    auto const text = path.u8string();
    return { text.begin(), text.end() };
}

std::filesystem::path from_u8(char const* text)
{
    std::u8string const u8text(reinterpret_cast<char8_t const*>(text));
    return std::filesystem::path(u8text);
}

// Directory to start in: the given one, the parent of the given file, or the
// current directory.
std::string start_directory(std::filesystem::path const& path)
{
    std::error_code ec;
    auto absolute = std::filesystem::absolute(path.empty() ? std::filesystem::current_path(ec) : path, ec);
    if (ec)
        return {};
    if (!std::filesystem::is_directory(absolute, ec))
        absolute = absolute.parent_path();
    return std::filesystem::is_directory(absolute, ec) ? u8(absolute) : std::string {};
}

nfdwindowhandle_t parent_window()
{
    nfdwindowhandle_t handle {};
    if (window && !NFD_GetNativeWindowFromGLFWWindow(window, &handle))
        handle = {};
    return handle;
}

std::vector<nfdu8filteritem_t> to_nfd(std::span<Filter const> filters)
{
    std::vector<nfdu8filteritem_t> items;
    for (auto const& filter : filters)
        items.push_back({ filter.name, filter.spec });
    return items;
}

Result finish(nfdresult_t result, nfdu8char_t* raw)
{
    std::unique_ptr<nfdu8char_t, PathDeleter> path(raw);
    switch (result)
    {
    case NFD_OKAY:
        return from_u8(path.get());
    case NFD_CANCEL:
        return std::nullopt;
    default:
        break;
    }
    char const* error = NFD_GetError();
    auto message = std::format("File dialog error: {}", error ? error : "unknown error");
    NFD_ClearError();
    return std::unexpected(std::move(message));
}

} // namespace

void initialize(GLFWwindow* window)
{
    if (initialized)
        return;
    window = window;
    NFD_SetDisplayPropertiesFromGLFW(); // Wayland needs the display before NFD_Init
    initialized = NFD_Init() == NFD_OKAY;
}

void shutdown()
{
    if (initialized)
        NFD_Quit();
    initialized = false;
    window = nullptr;
}

bool available()
{
    return initialized;
}

Result open(std::string_view title, std::span<Filter const> filters, std::filesystem::path const& start)
{
    if (!initialized)
        return std::unexpected("File dialogs are not available");
    auto const items = to_nfd(filters);
    auto const directory = start_directory(start);
    std::string const title_text(title);
    nfdopendialogu8args_t args {};
    args.filterList = items.data();
    args.filterCount = static_cast<nfdfiltersize_t>(items.size());
    args.defaultPath = directory.empty() ? nullptr : directory.c_str();
    args.parentWindow = parent_window();
    args.title = title_text.c_str();
    nfdu8char_t* path = nullptr;
    auto const result = NFD_OpenDialogU8_With(&path, &args);
    return finish(result, path);
}

Result save(std::string_view title, std::span<Filter const> filters, std::filesystem::path const& suggested)
{
    if (!initialized)
        return std::unexpected("File dialogs are not available");
    auto const items = to_nfd(filters);
    std::error_code ec;
    bool const is_directory = !suggested.empty() && std::filesystem::is_directory(suggested, ec);
    auto const directory = start_directory(suggested);
    auto const name = is_directory || suggested.empty() ? std::string {} : u8(suggested.filename());
    std::string const title_text(title);
    nfdsavedialogu8args_t args {};
    args.filterList = items.data();
    args.filterCount = static_cast<nfdfiltersize_t>(items.size());
    args.defaultPath = directory.empty() ? nullptr : directory.c_str();
    args.defaultName = name.empty() ? nullptr : name.c_str();
    args.parentWindow = parent_window();
    args.title = title_text.c_str();
    nfdu8char_t* path = nullptr;
    auto const result = NFD_SaveDialogU8_With(&path, &args);
    return finish(result, path);
}

Result pick_folder(std::string_view title, std::filesystem::path const& start)
{
    if (!initialized)
        return std::unexpected("File dialogs are not available");
    auto const directory = start_directory(start);
    std::string const title_text(title);
    nfdpickfolderu8args_t args {};
    args.defaultPath = directory.empty() ? nullptr : directory.c_str();
    args.parentWindow = parent_window();
    args.title = title_text.c_str();
    nfdu8char_t* path = nullptr;
    auto const result = NFD_PickFolderU8_With(&path, &args);
    return finish(result, path);
}

#else // no native dialogs

void initialize(GLFWwindow*) { }
void shutdown() { }
bool available()
{
    return false;
}
Result open(std::string_view, std::span<Filter const>, std::filesystem::path const&)
{
    return std::unexpected("File dialogs are not available");
}
Result save(std::string_view, std::span<Filter const>, std::filesystem::path const&)
{
    return std::unexpected("File dialogs are not available");
}
Result pickFolder(std::string_view, std::filesystem::path const&)
{
    return std::unexpected("File dialogs are not available");
}

#endif

} // namespace rgui::fileDialog

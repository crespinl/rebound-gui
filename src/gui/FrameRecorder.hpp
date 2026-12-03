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

#include <cstddef>
#include <expected>
#include <filesystem>
#include <optional>
#include <string>

namespace rgui
{

// Pixel rectangle in framebuffer coordinates (origin at the top-left).
struct PixelRect
{
    int x = 0;
    int y = 0;
    int width = 0;
    int height = 0;
};

// Read a rectangle of the back buffer and save it as a PNG file.
std::optional<std::string> write_png(std::filesystem::path const& path, PixelRect rect, int framebuffer_height);

// Saves the viewport as PNG images: single screenshots, or one image per
// rendered frame to make a video (e.g. with ffmpeg).
class FrameRecorder
{
public:
    std::expected<void, std::string> start(std::filesystem::path const& directory, double sim_time_per_frame);
    void stop();
    bool is_recording() const { return m_recording; }
    double sim_time_per_frame() const { return m_sim_time_per_frame; }
    std::size_t frames_written() const { return m_frames; }
    std::filesystem::path const& directory() const { return m_directory; }
    std::string ffmpeg_command(int fps = 30) const;

    void request_screenshot(std::filesystem::path path) { m_screenshot = std::move(path); }

    // Mark that the current frame shows the state that should be recorded.
    void mark_frame_ready() { m_frame_ready = true; }

    // Call after rendering, before swapping buffers. Reads pixels from the
    // back buffer. Returns an error message if writing failed.
    std::optional<std::string> capture(PixelRect const& rect, int framebuffer_height);

private:
    bool m_recording = false;
    bool m_frame_ready = false;
    double m_sim_time_per_frame = 0.0;
    std::size_t m_frames = 0;
    std::filesystem::path m_directory;
    std::optional<std::filesystem::path> m_screenshot;
};

} // namespace rgui

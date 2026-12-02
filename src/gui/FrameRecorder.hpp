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
std::optional<std::string> writePng(std::filesystem::path const& path, PixelRect rect, int framebufferHeight);

// Saves the viewport as PNG images: single screenshots, or one image per
// rendered frame to make a video (e.g. with ffmpeg).
class FrameRecorder
{
public:
    std::expected<void, std::string> start(std::filesystem::path const& directory, double simTimePerFrame);
    void stop();
    bool isRecording() const { return recording_; }
    double simTimePerFrame() const { return simTimePerFrame_; }
    std::size_t framesWritten() const { return frames_; }
    std::filesystem::path const& directory() const { return directory_; }
    std::string ffmpegCommand(int fps = 30) const;

    void requestScreenshot(std::filesystem::path path) { screenshot_ = std::move(path); }

    // Mark that the current frame shows the state that should be recorded.
    void markFrameReady() { frameReady_ = true; }

    // Call after rendering, before swapping buffers. Reads pixels from the
    // back buffer. Returns an error message if writing failed.
    std::optional<std::string> capture(PixelRect const& rect, int framebufferHeight);

private:
    bool recording_ = false;
    bool frameReady_ = false;
    double simTimePerFrame_ = 0.0;
    std::size_t frames_ = 0;
    std::filesystem::path directory_;
    std::optional<std::filesystem::path> screenshot_;
};

} // namespace rgui

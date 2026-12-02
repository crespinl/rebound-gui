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

#include "gui/FrameRecorder.hpp"

#include <GLFW/glfw3.h>

#define STB_IMAGE_WRITE_IMPLEMENTATION
#include <stb_image_write.h>

#include <algorithm>
#include <cstdint>
#include <format>
#include <system_error>
#include <vector>

namespace rgui
{

std::optional<std::string> writePng(std::filesystem::path const& path, PixelRect rect, int framebufferHeight)
{
    // Even dimensions keep video encoders (yuv420p) happy.
    rect.width &= ~1;
    rect.height &= ~1;
    if (rect.width <= 0 || rect.height <= 0)
        return "The viewport is empty.";

    std::vector<std::uint8_t> pixels(static_cast<std::size_t>(rect.width) * rect.height * 4);
    glPixelStorei(GL_PACK_ALIGNMENT, 1);
    glReadBuffer(GL_BACK);
    // OpenGL's origin is the bottom-left corner.
    glReadPixels(rect.x, framebufferHeight - rect.y - rect.height, rect.width, rect.height, GL_RGBA,
        GL_UNSIGNED_BYTE, pixels.data());

    // Flip rows and force opaque alpha.
    std::size_t const stride = static_cast<std::size_t>(rect.width) * 4;
    std::vector<std::uint8_t> flipped(pixels.size());
    for (int row = 0; row < rect.height; ++row)
    {
        auto const* src = pixels.data() + static_cast<std::size_t>(rect.height - 1 - row) * stride;
        std::copy_n(src, stride, flipped.data() + static_cast<std::size_t>(row) * stride);
    }
    for (std::size_t i = 3; i < flipped.size(); i += 4)
        flipped[i] = 255;

    auto const filename = path.string();
    if (!stbi_write_png(filename.c_str(), rect.width, rect.height, 4, flipped.data(), static_cast<int>(stride)))
        return std::format("Could not write {}", filename);
    return std::nullopt;
}

std::expected<void, std::string> FrameRecorder::start(std::filesystem::path const& directory, double simTimePerFrame)
{
    if (!(simTimePerFrame > 0.0))
        return std::unexpected("The simulated time per frame must be positive.");
    std::error_code ec;
    std::filesystem::create_directories(directory, ec);
    if (ec)
        return std::unexpected(std::format("Cannot create {}: {}", directory.string(), ec.message()));
    directory_ = directory;
    simTimePerFrame_ = simTimePerFrame;
    frames_ = 0;
    frameReady_ = false;
    recording_ = true;
    return {};
}

void FrameRecorder::stop()
{
    recording_ = false;
    frameReady_ = false;
}

std::string FrameRecorder::ffmpegCommand(int fps) const
{
    return std::format("ffmpeg -framerate {} -i \"{}\" -c:v libx264 -pix_fmt yuv420p -crf 18 simulation.mp4", fps,
        (directory_ / "frame_%06d.png").string());
}

std::optional<std::string> FrameRecorder::capture(PixelRect const& rect, int framebufferHeight)
{
    std::optional<std::string> error;
    if (screenshot_)
    {
        error = writePng(*screenshot_, rect, framebufferHeight);
        screenshot_.reset();
    }
    if (recording_ && frameReady_)
    {
        frameReady_ = false;
        auto const path = directory_ / std::format("frame_{:06d}.png", frames_);
        if (auto frameError = writePng(path, rect, framebufferHeight))
        {
            stop();
            return frameError;
        }
        ++frames_;
    }
    return error;
}

} // namespace rgui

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

std::optional<std::string> write_png(std::filesystem::path const& path, PixelRect rect, int framebuffer_height)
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
    glReadPixels(rect.x, framebuffer_height - rect.y - rect.height, rect.width, rect.height, GL_RGBA,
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

std::expected<void, std::string> FrameRecorder::start(std::filesystem::path const& directory, double sim_time_per_frame)
{
    if (!(sim_time_per_frame > 0.0))
        return std::unexpected("The simulated time per frame must be positive.");
    std::error_code ec;
    std::filesystem::create_directories(directory, ec);
    if (ec)
        return std::unexpected(std::format("Cannot create {}: {}", directory.string(), ec.message()));
    m_directory = directory;
    m_sim_time_per_frame = sim_time_per_frame;
    m_frames = 0;
    m_frame_ready = false;
    m_recording = true;
    return {};
}

void FrameRecorder::stop()
{
    m_recording = false;
    m_frame_ready = false;
}

std::string FrameRecorder::ffmpeg_command(int fps) const
{
    return std::format("ffmpeg -framerate {} -i \"{}\" -c:v libx264 -pix_fmt yuv420p -crf 18 simulation.mp4", fps,
        (m_directory / "frame_%06d.png").string());
}

std::optional<std::string> FrameRecorder::capture(PixelRect const& rect, int framebuffer_height)
{
    std::optional<std::string> error;
    if (m_screenshot)
    {
        error = write_png(*m_screenshot, rect, framebuffer_height);
        m_screenshot.reset();
    }
    if (m_recording && m_frame_ready)
    {
        m_frame_ready = false;
        auto const path = m_directory / std::format("frame_{:06d}.png", m_frames);
        if (auto frame_error = write_png(path, rect, framebuffer_height))
        {
            stop();
            return frame_error;
        }
        ++m_frames;
    }
    return error;
}

} // namespace rgui

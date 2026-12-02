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

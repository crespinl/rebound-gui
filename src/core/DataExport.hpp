#pragma once

#include <cstddef>
#include <expected>
#include <filesystem>
#include <fstream>
#include <optional>
#include <string>

namespace rgui
{

class Simulation;

struct CsvOptions
{
    // Also write osculating orbital elements (heliocentric: relative to particle 0).
    bool orbitalElements = true;
};

// Writes particle states as CSV, one row per particle and output time.
// Columns: t, index, name, m, r, x, y, z, vx, vy, vz [, a, e, inc, Omega, omega, f]
class CsvRecorder
{
public:
    std::expected<void, std::string> open(std::filesystem::path const& path, double interval, double startTime,
        CsvOptions options = {});
    void close();
    bool isOpen() const { return file_.is_open(); }

    // Next simulation time at which a row block is due. Empty when closed.
    std::optional<double> nextOutputTime() const;
    // Write a block of rows if the simulation reached the next output time.
    void recordIfDue(Simulation const& simulation);
    // Unconditionally write the current state.
    void record(Simulation const& simulation);

    std::filesystem::path const& path() const { return path_; }
    std::size_t blocksWritten() const { return blocks_; }
    double interval() const { return interval_; }

private:
    std::ofstream file_;
    std::filesystem::path path_;
    CsvOptions options_;
    double interval_ = 0.0;
    double next_ = 0.0;
    std::size_t blocks_ = 0;
};

// Write the current state of `simulation` to a new CSV file.
std::expected<void, std::string> writeCsvSnapshot(std::filesystem::path const& path, Simulation const& simulation,
    CsvOptions options = {});

} // namespace rgui

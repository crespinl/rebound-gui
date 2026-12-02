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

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
    bool orbital_elements = true;
};

// Writes particle states as CSV, one row per particle and output time.
// Columns: t, index, name, m, r, x, y, z, vx, vy, vz [, a, e, inc, Omega, omega, f]
class CsvRecorder
{
public:
    std::expected<void, std::string> open(std::filesystem::path const& path, double interval, double start_time,
        CsvOptions options = {});
    void close();
    bool is_open() const { return m_file.is_open(); }

    // Next simulation time at which a row block is due. Empty when closed.
    std::optional<double> next_output_time() const;
    // Write a block of rows if the simulation reached the next output time.
    void record_if_due(Simulation const& simulation);
    // Follow the integration direction: outputs stay on the grid
    // start_time + k * interval, the next one is the first ahead of `time`.
    void set_backward(bool backward, double time);
    // Unconditionally write the current state.
    void record(Simulation const& simulation);

    std::filesystem::path const& path() const { return m_path; }
    std::size_t blocks_written() const { return m_blocks; }
    double interval() const { return m_interval; }

private:
    std::ofstream m_file;
    std::filesystem::path m_path;
    CsvOptions m_options;
    double m_interval = 0.0;
    double m_start = 0.0;
    double m_next = 0.0;
    bool m_backward = false;
    std::size_t m_blocks = 0;
};

// Write the current state of `simulation` to a new CSV file.
std::expected<void, std::string> write_csv_snapshot(std::filesystem::path const& path, Simulation const& simulation,
    CsvOptions options = {});

} // namespace rgui

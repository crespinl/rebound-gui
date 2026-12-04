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

#include "core/DataExport.hpp"

#include "core/Simulation.hpp"

#include <cmath>
#include <format>
#include <iterator>

namespace rgui
{

namespace
{

void write_header(std::ostream& out, CsvOptions const& options)
{
    out << "t,index,name,m,r,x,y,z,vx,vy,vz";
    if (options.orbital_elements)
        out << ",a,e,inc,Omega,omega,f";
    out << '\n';
}

std::string csv_field(std::string_view text)
{
    if (text.find_first_of(",\"\n") == std::string_view::npos)
        return std::string(text);
    std::string out = "\"";
    for (char const c : text)
    {
        if (c == '"')
            out += '"';
        out += c;
    }
    out += '"';
    return out;
}

void write_rows(std::ostream& out, Simulation const& simulation, CsvOptions const& options)
{
    auto const& r = simulation.raw();
    auto const particles = simulation.particles();
    std::string buffer;
    for (std::size_t i = 0; i < particles.size(); ++i)
    {
        auto const& p = particles[i];
        buffer.clear();
        auto it = std::back_inserter(buffer);
        std::format_to(it, "{},{},{},{},{},{},{},{},{},{},{}", r.t, i, csv_field(simulation.name_of(i)), p.m, p.r,
            p.x, p.y, p.z, p.vx, p.vy, p.vz);
        if (options.orbital_elements)
        {
            int err = 1;
            reb_orbit orbit {};
            if (i > 0)
                orbit = reb_orbit_from_particle_err(r.G, p, particles[0], &err);
            if (err == 0)
                std::format_to(it, ",{},{},{},{},{},{}", orbit.a, orbit.e, orbit.inc, orbit.Omega, orbit.omega,
                    orbit.f);
            else
                buffer += ",,,,,,";
        }
        buffer += '\n';
        out << buffer;
    }
}

} // namespace

std::expected<void, std::string> CsvRecorder::open(std::filesystem::path const& path, double interval,
    double start_time, CsvOptions options)
{
    close();
    if (!(interval > 0.0))
        return std::unexpected("The output interval must be positive.");
    m_file.open(path, std::ios::out | std::ios::trunc);
    if (!m_file)
        return std::unexpected(std::format("Cannot open {} for writing.", path.string()));
    m_path = path;
    m_options = options;
    m_interval = interval;
    m_start = start_time;
    m_next = start_time;
    m_backward = false;
    m_blocks = 0;
    write_header(m_file, m_options);
    return {};
}

void CsvRecorder::close()
{
    if (m_file.is_open())
        m_file.close();
}

std::optional<double> CsvRecorder::next_output_time() const
{
    if (!is_open())
        return std::nullopt;
    return m_next;
}

void CsvRecorder::record_if_due(Simulation const& simulation)
{
    if (!is_open())
        return;
    double const t = simulation.time();
    if (m_backward ? t > m_next : t < m_next)
        return;
    record(simulation);
    // Skip output times that were jumped over (e.g. adaptive steps larger than the interval).
    double const skipped = std::floor(std::abs(t - m_next) / m_interval) + 1.0;
    m_next += (m_backward ? -m_interval : m_interval) * skipped;
}

void CsvRecorder::set_backward(bool backward, double time)
{
    if (!is_open() || backward == m_backward)
        return;
    m_backward = backward;
    if (m_blocks == 0 && m_next == m_start)
        return; // the output at the start time is still due
    // Grid index of `time`, rounded so that an output time reached up to
    // rounding errors (already written) is not written again.
    double const position = (time - m_start) / m_interval;
    constexpr double tolerance = 1e-9;
    double const index = backward ? std::ceil(position - tolerance) - 1.0 : std::floor(position + tolerance) + 1.0;
    m_next = m_start + index * m_interval;
}

void CsvRecorder::record(Simulation const& simulation)
{
    if (!is_open())
        return;
    write_rows(m_file, simulation, m_options);
    m_file.flush();
    ++m_blocks;
}

std::expected<void, std::string> write_csv_snapshot(std::filesystem::path const& path, Simulation const& simulation,
    CsvOptions options)
{
    std::ofstream file(path, std::ios::out | std::ios::trunc);
    if (!file)
        return std::unexpected(std::format("Cannot open {} for writing.", path.string()));
    write_header(file, options);
    write_rows(file, simulation, options);
    if (!file)
        return std::unexpected(std::format("Error while writing {}.", path.string()));
    return {};
}

} // namespace rgui

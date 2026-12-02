#include "core/DataExport.hpp"

#include "core/Simulation.hpp"

#include <cmath>
#include <format>
#include <iterator>

namespace rgui
{

namespace
{

void writeHeader(std::ostream& out, CsvOptions const& options)
{
    out << "t,index,name,m,r,x,y,z,vx,vy,vz";
    if (options.orbitalElements)
        out << ",a,e,inc,Omega,omega,f";
    out << '\n';
}

std::string csvField(std::string_view text)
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

void writeRows(std::ostream& out, Simulation const& simulation, CsvOptions const& options)
{
    auto const& r = simulation.raw();
    auto const particles = simulation.particles();
    std::string buffer;
    for (std::size_t i = 0; i < particles.size(); ++i)
    {
        auto const& p = particles[i];
        buffer.clear();
        auto it = std::back_inserter(buffer);
        std::format_to(it, "{},{},{},{},{},{},{},{},{},{},{}", r.t, i, csvField(simulation.nameOf(i)), p.m, p.r,
            p.x, p.y, p.z, p.vx, p.vy, p.vz);
        if (options.orbitalElements)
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
    double startTime, CsvOptions options)
{
    close();
    if (!(interval > 0.0))
        return std::unexpected("The output interval must be positive.");
    file_.open(path, std::ios::out | std::ios::trunc);
    if (!file_)
        return std::unexpected(std::format("Cannot open {} for writing.", path.string()));
    path_ = path;
    options_ = options;
    interval_ = interval;
    next_ = startTime;
    blocks_ = 0;
    writeHeader(file_, options_);
    return {};
}

void CsvRecorder::close()
{
    if (file_.is_open())
        file_.close();
}

std::optional<double> CsvRecorder::nextOutputTime() const
{
    if (!isOpen())
        return std::nullopt;
    return next_;
}

void CsvRecorder::recordIfDue(Simulation const& simulation)
{
    if (!isOpen() || simulation.time() < next_)
        return;
    record(simulation);
    // Skip output times that were jumped over (e.g. adaptive steps larger than the interval).
    next_ += interval_ * (std::floor((simulation.time() - next_) / interval_) + 1.0);
}

void CsvRecorder::record(Simulation const& simulation)
{
    if (!isOpen())
        return;
    writeRows(file_, simulation, options_);
    file_.flush();
    ++blocks_;
}

std::expected<void, std::string> writeCsvSnapshot(std::filesystem::path const& path, Simulation const& simulation,
    CsvOptions options)
{
    std::ofstream file(path, std::ios::out | std::ios::trunc);
    if (!file)
        return std::unexpected(std::format("Cannot open {} for writing.", path.string()));
    writeHeader(file, options);
    writeRows(file, simulation, options);
    if (!file)
        return std::unexpected(std::format("Error while writing {}.", path.string()));
    return {};
}

} // namespace rgui

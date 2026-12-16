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

#include "gui/Viewport.hpp"

#include "core/Project.hpp"
#include "core/Simulation.hpp"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <cmath>
#include <format>
#include <numbers>
#include <optional>
#include <ranges>

namespace rgui
{

namespace
{

glm::dvec3 position_of(reb_particle const& p)
{
    return { p.x, p.y, p.z };
}

ImU32 to_im_color(Color const& c, float alpha = 1.0f)
{
    return ImGui::GetColorU32(ImVec4(c[0], c[1], c[2], alpha));
}

ImVec2 to_im_vec(glm::dvec2 v)
{
    return { static_cast<float>(v.x), static_cast<float>(v.y) };
}

// Largest power of 10 times 1, 2 or 5 below `value`.
double nice_length(double value)
{
    double const exponent = std::floor(std::log10(value));
    double const base = std::pow(10.0, exponent);
    double const mantissa = value / base;
    if (mantissa >= 5.0)
        return 5.0 * base;
    if (mantissa >= 2.0)
        return 2.0 * base;
    return base;
}

// Straight 3D line split in segments, so that the parts behind the camera can be skipped.
void draw_3d_line(ImDrawList& draw, Camera const& camera, glm::dvec3 a, glm::dvec3 b, ImU32 color, int segments,
    float thickness = 1.0f)
{
    for (int s = 0; s < segments; ++s)
    {
        auto const p0 = camera.project(glm::mix(a, b, static_cast<double>(s) / segments));
        auto const p1 = camera.project(glm::mix(a, b, static_cast<double>(s + 1) / segments));
        if (p0.visible && p1.visible)
            draw.AddLine(to_im_vec(p0.screen), to_im_vec(p1.screen), color, thickness);
    }
}

constexpr std::size_t max_particles_for_all_orbits = 100;
constexpr std::size_t max_particles_for_all_labels = 30;

} // namespace

glm::dvec3 Viewport::frame_origin(Simulation const& simulation) const
{
    auto const particles = simulation.particles();
    switch (frame_center)
    {
    case FrameCenter::Origin:
        break;
    case FrameCenter::CenterOfMass:
    {
        double mass = 0.0;
        glm::dvec3 weighted { 0.0 };
        for (auto const& p : particles)
        {
            mass += p.m;
            weighted += p.m * position_of(p);
        }
        if (mass > 0.0)
            return weighted / mass;
        break;
    }
    case FrameCenter::Particle:
        if (followed_particle < particles.size())
            return position_of(particles[followed_particle]);
        break;
    }
    return glm::dvec3 { 0.0 };
}

glm::dvec3 Viewport::frame_velocity(Simulation const& simulation) const
{
    auto const particles = simulation.particles();
    switch (frame_center)
    {
    case FrameCenter::Origin:
        break;
    case FrameCenter::CenterOfMass:
    {
        double mass = 0.0;
        glm::dvec3 weighted { 0.0 };
        for (auto const& p : particles)
        {
            mass += p.m;
            weighted += p.m * glm::dvec3 { p.vx, p.vy, p.vz };
        }
        if (mass > 0.0)
            return weighted / mass;
        break;
    }
    case FrameCenter::Particle:
        if (followed_particle < particles.size())
        {
            auto const& p = particles[followed_particle];
            return { p.vx, p.vy, p.vz };
        }
        break;
    }
    return glm::dvec3 { 0.0 };
}

void Viewport::follow(std::size_t index)
{
    followed_particle = index;
    set_frame_center(FrameCenter::Particle);
    m_camera.target = glm::dvec3 { 0.0 };
}

void Viewport::set_frame_center(FrameCenter center)
{
    frame_center = center;
    clear_trails(); // trails are stored relative to the frame origin
}

namespace
{

template<typename T>
void read(nlohmann::json const& j, char const* key, T& value)
{
    if (auto const it = j.find(key); it != j.end() && !it->is_null())
        it->get_to(value);
}

nlohmann::json vec_to_json(glm::dvec3 const& v)
{
    return { v.x, v.y, v.z };
}

glm::dvec3 vec_from_json(nlohmann::json const& j)
{
    return { j.at(0).get<double>(), j.at(1).get<double>(), j.at(2).get<double>() };
}

constexpr std::array frame_center_names { "origin", "com", "particle" };
constexpr std::array orbit_primary_names { "heliocentric", "jacobi" };

template<typename E, std::size_t N>
void read_enum(nlohmann::json const& j, char const* key, E& value, std::array<char const*, N> const& names)
{
    auto const it = j.find(key);
    if (it == j.end() || !it->is_string())
        return;
    for (std::size_t i = 0; i < N; ++i)
        if (it->get<std::string>() == names[i])
            value = static_cast<E>(i);
}

} // namespace

nlohmann::json Viewport::save_state() const
{
    nlohmann::json trails = nlohmann::json::array();
    for (auto const& trail : m_trails)
    {
        nlohmann::json points = nlohmann::json::array();
        for (auto const& p : trail.points)
            points.push_back(vec_to_json(p));
        trails.push_back({ { "points", std::move(points) }, { "lastSample", trail.last_sample },
            { "lastDirection", vec_to_json(trail.last_direction) }, { "turnRate", trail.turn_rate } });
    }
    return {
        { "settings",
            {
                { "showTrails", settings.show_trails },
                { "trailsForTestParticles", settings.trails_for_test_particles },
                { "trailOrbits", json_float(settings.trail_orbits) },
                { "pointsPerOrbit", settings.points_per_orbit },
                { "showOrbits", settings.show_orbits },
                { "orbitPrimary", orbit_primary_names[static_cast<std::size_t>(settings.orbit_primary)] },
                { "showGrid", settings.show_grid },
                { "showLabels", settings.show_labels },
                { "showAxes", settings.show_axes },
                { "showBox", settings.show_box },
                { "pointSize", json_float(settings.point_size) },
                { "radiusScale", json_float(settings.radius_scale) },
            } },
        { "camera",
            {
                { "target", vec_to_json(m_camera.target) },
                { "distance", m_camera.distance },
                { "yaw", m_camera.yaw },
                { "pitch", m_camera.pitch },
                { "fovY", m_camera.fov_y },
                { "orthographic", m_camera.orthographic },
            } },
        { "frameCenter", frame_center_names[static_cast<std::size_t>(frame_center)] },
        { "followedParticle", followed_particle },
        { "trails", std::move(trails) },
    };
}

void Viewport::load_state(nlohmann::json const& state, Simulation const* simulation)
{
    if (auto const it = state.find("settings"); it != state.end())
    {
        auto const& s = *it;
        read(s, "showTrails", settings.show_trails);
        read(s, "trailsForTestParticles", settings.trails_for_test_particles);
        read(s, "trailOrbits", settings.trail_orbits);
        read(s, "pointsPerOrbit", settings.points_per_orbit);
        read(s, "showOrbits", settings.show_orbits);
        read_enum(s, "orbitPrimary", settings.orbit_primary, orbit_primary_names);
        read(s, "showGrid", settings.show_grid);
        read(s, "showLabels", settings.show_labels);
        read(s, "showAxes", settings.show_axes);
        read(s, "showBox", settings.show_box);
        read(s, "pointSize", settings.point_size);
        read(s, "radiusScale", settings.radius_scale);
    }
    if (auto const it = state.find("camera"); it != state.end())
    {
        auto const& c = *it;
        if (auto const target = c.find("target"); target != c.end())
            m_camera.target = vec_from_json(*target);
        read(c, "distance", m_camera.distance);
        read(c, "yaw", m_camera.yaw);
        read(c, "pitch", m_camera.pitch);
        read(c, "fovY", m_camera.fov_y);
        read(c, "orthographic", m_camera.orthographic);
    }
    read_enum(state, "frameCenter", frame_center, frame_center_names);
    read(state, "followedParticle", followed_particle);
    std::size_t const count = simulation ? simulation->size() : 0;
    if (frame_center == FrameCenter::Particle && followed_particle >= count)
        frame_center = FrameCenter::CenterOfMass;

    clear_trails();
    if (auto const it = state.find("trails"); it != state.end() && it->is_array() && it->size() == count)
    {
        m_trails.resize(count);
        for (std::size_t i = 0; i < count; ++i)
        {
            auto const& t = (*it)[i];
            auto& trail = m_trails[i];
            for (auto const& p : t.at("points"))
                trail.points.push_back(vec_from_json(p));
            read(t, "lastSample", trail.last_sample);
            if (auto const direction = t.find("lastDirection"); direction != t.end())
                trail.last_direction = vec_from_json(*direction);
            read(t, "turnRate", trail.turn_rate);
        }
    }
    if (simulation)
        record_trails(*simulation);
}

void Viewport::clear_trails()
{
    m_trails.clear();
    m_next_sample_span = 0.0;
}

void Viewport::update_trail_sampling(Simulation const& simulation)
{
    auto const particles = simulation.particles();
    if (m_trails.size() != particles.size())
    {
        // Particles were added, removed or merged: indices are no longer valid.
        m_trails.assign(particles.size(), {});
    }
    // Osculating orbits and trails are meaningless in the rotating frame of a
    // shearing sheet, where particles also wrap around the box.
    if (!settings.show_trails || particles.empty() || simulation.is_shearing_sheet())
    {
        m_next_sample_span = std::numeric_limits<double>::infinity();
        return;
    }

    double const points_per_orbit = std::max(settings.points_per_orbit, 4);
    double const g = simulation.raw().G;
    std::size_t const n_active = simulation.raw().N_active;

    // The osculating (Jacobi) period caps the time between two samples. The
    // main criterion is geometric (see sampleTrails), because osculating
    // elements are meaningless for strongly interacting bodies.
    reb_particle com = particles[0];
    for (std::size_t i = 0; i < particles.size(); ++i)
    {
        auto const& p = particles[i];
        auto& trail = m_trails[i];
        trail.enabled = true;
        trail.max_interval = std::numeric_limits<double>::infinity();
        if (i == 0)
            continue;
        int err = 0;
        auto const orbit = reb_orbit_from_particle_err(g, p, com, &err);
        com = reb_particle_com_of_pair(com, p);
        if ((i >= n_active || p.m == 0.0) && !settings.trails_for_test_particles)
        {
            trail.enabled = false;
            trail.points.clear();
            continue;
        }
        if (err == 0 && orbit.e < 1.0 && std::isfinite(orbit.P) && orbit.P > 0.0)
            trail.max_interval = orbit.P / points_per_orbit;
    }
}

double Viewport::sample_trails(Simulation const& simulation)
{
    auto const particles = simulation.particles();
    m_next_sample_span = std::numeric_limits<double>::infinity();
    if (!settings.show_trails || m_trails.size() != particles.size() || simulation.is_shearing_sheet())
        return m_next_sample_span;

    double const t = simulation.time();
    double const turn_per_sample = 2.0 * std::numbers::pi / std::max(settings.points_per_orbit, 4);
    auto const max_points = static_cast<std::size_t>(
        std::clamp(std::ceil(settings.trail_orbits * static_cast<float>(settings.points_per_orbit)), 2.0f, 100000.0f));
    auto const origin = frame_origin(simulation);
    auto const origin_velocity = frame_velocity(simulation);

    for (std::size_t i = 0; i < particles.size(); ++i)
    {
        auto& trail = m_trails[i];
        if (!trail.enabled)
            continue;
        auto const& p = particles[i];
        glm::dvec3 const velocity = glm::dvec3 { p.vx, p.vy, p.vz } - origin_velocity;
        double const speed = glm::length(velocity);
        glm::dvec3 const direction = speed > 0.0 ? velocity / speed : trail.last_direction;

        // Time can run in both directions (backward integration): trails are
        // explicitly cleared when the simulation is replaced.
        bool const first = trail.points.empty();
        double const elapsed = std::abs(t - trail.last_sample);
        double const turned = first ? 0.0 : std::acos(std::clamp(glm::dot(direction, trail.last_direction), -1.0, 1.0));
        // Steps do not land exactly on the thresholds: small tolerance.
        bool const due = first || turned >= 0.999 * turn_per_sample || elapsed >= 0.999 * trail.max_interval;

        if (due)
        {
            if (first)
            {
                trail.points.clear();
                trail.turn_rate = 0.0;
            }
            else if (elapsed > 0.0)
            {
                trail.turn_rate = turned / elapsed;
            }
            trail.points.push_back(position_of(p) - origin);
            trail.last_sample = t;
            trail.last_direction = direction;
            while (trail.points.size() > max_points)
                trail.points.pop_front();
        }

        // When should the integrator stop next for this particle?
        double const since_sample = std::abs(t - trail.last_sample);
        double const turned_since_sample = due ? 0.0 : turned;
        double span = trail.max_interval - since_sample;
        if (trail.turn_rate > 0.0)
            // Safety factor: the turning rate can increase (close encounters).
            span = std::min(span, 0.7 * (turn_per_sample - turned_since_sample) / trail.turn_rate);
        else if (!std::isfinite(trail.max_interval))
            span = 0.0; // turning rate unknown yet: take one step and measure it
        m_next_sample_span = std::min(m_next_sample_span, std::max(span, 0.0));
    }
    return m_next_sample_span;
}

void Viewport::record_trails(Simulation const& simulation)
{
    update_trail_sampling(simulation);
    sample_trails(simulation);
}

double Viewport::trail_sample_interval() const
{
    return m_next_sample_span;
}

void Viewport::frame_all(Simulation const& simulation)
{
    auto const origin = frame_origin(simulation);
    double extent = 0.0;
    for (auto const& p : simulation.particles())
        extent = std::max(extent, glm::length(position_of(p) - origin));
    if (extent <= 0.0)
        extent = 1.0;
    m_camera.target = glm::dvec3 { 0.0 };
    m_camera.distance = 1.3 * extent / std::tan(m_camera.fov_y / 2.0);
}

void Viewport::handle_input(Simulation const* simulation, ImVec2 canvas_size)
{
    auto& io = ImGui::GetIO();
    ImGui::InvisibleButton("canvas", canvas_size,
        ImGuiButtonFlags_MouseButtonLeft | ImGuiButtonFlags_MouseButtonRight | ImGuiButtonFlags_MouseButtonMiddle);
    bool const hovered = ImGui::IsItemHovered();
    bool const active = ImGui::IsItemActive();

    if (active && ImGui::IsMouseDragging(ImGuiMouseButton_Left) && !io.KeyShift)
    {
        constexpr double radians_per_pixel = 0.006;
        m_camera.orbit(-io.MouseDelta.x * radians_per_pixel, io.MouseDelta.y * radians_per_pixel);
    }
    bool const panning = ImGui::IsMouseDragging(ImGuiMouseButton_Right)
        || ImGui::IsMouseDragging(ImGuiMouseButton_Middle)
        || (ImGui::IsMouseDragging(ImGuiMouseButton_Left) && io.KeyShift);
    if (active && panning)
        m_camera.pan({ io.MouseDelta.x, io.MouseDelta.y }, canvas_size.y);
    if (hovered && io.MouseWheel != 0.0f)
        m_camera.zoom(std::pow(0.85, static_cast<double>(io.MouseWheel)));

    // Click (without drag) selects the closest particle under the cursor.
    if (hovered && simulation && ImGui::IsMouseReleased(ImGuiMouseButton_Left)
        && ImGui::GetMouseDragDelta(ImGuiMouseButton_Left).x == 0.0f
        && ImGui::GetMouseDragDelta(ImGuiMouseButton_Left).y == 0.0f)
    {
        std::optional<std::size_t> best;
        float best_distance = 0.0f;
        for (auto const& sp : m_screen_particles)
        {
            ImVec2 const d = sp.position - io.MousePos;
            float const distance = std::sqrt(d.x * d.x + d.y * d.y);
            if (distance <= std::max(sp.radius, 8.0f) && (!best || distance < best_distance))
            {
                best = sp.index;
                best_distance = distance;
            }
        }
        selected = best;
    }
    if (hovered && simulation && selected && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left))
        follow(*selected);
}

void Viewport::draw(Simulation const* simulation)
{
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
    bool const open = ImGui::Begin("Viewport");
    ImGui::PopStyleVar();
    if (!open)
    {
        ImGui::End();
        return;
    }

    ImVec2 const canvas_min = ImGui::GetCursorScreenPos();
    ImVec2 const available = ImGui::GetContentRegionAvail();
    ImVec2 const canvas_size { std::max(available.x, 16.0f), std::max(available.y, 16.0f) };
    ImVec2 const canvas_max = canvas_min + canvas_size;
    m_canvas_min = canvas_min;
    m_canvas_max = canvas_max;

    handle_input(simulation, canvas_size);
    m_camera.set_viewport({ canvas_min.x, canvas_min.y }, { canvas_size.x, canvas_size.y });

    ImDrawList& draw = *ImGui::GetWindowDrawList();
    draw.PushClipRect(canvas_min, canvas_max, true);
    draw.AddRectFilled(canvas_min, canvas_max, IM_COL32(8, 10, 18, 255));

    if (settings.show_grid)
        draw_grid(draw);
    if (simulation)
    {
        auto const origin = frame_origin(*simulation);
        if (settings.show_box)
            draw_box(draw, *simulation, origin);
        // Orbits and trails around particle 0 are meaningless in a shearing sheet.
        bool const shearing_sheet = simulation->is_shearing_sheet();
        if (settings.show_orbits && !shearing_sheet)
            draw_orbits(draw, *simulation, origin);
        if (settings.show_trails && !shearing_sheet)
            draw_trails(draw, *simulation);
        draw_particles(draw, *simulation, origin);
    }
    if (settings.show_axes)
        draw_axes_gizmo(draw);
    draw_overlay(draw, simulation);
    draw.PopClipRect();

    ImGui::End();
}

void Viewport::draw_grid(ImDrawList& draw) const
{
    // Grid in the z = 0 plane around the camera target, spacing adapted to the zoom level.
    double const spacing = nice_length(m_camera.distance / 4.0);
    constexpr int half_lines = 12;
    constexpr int segments = 24;
    glm::dvec2 const center { std::round(m_camera.target.x / spacing) * spacing,
        std::round(m_camera.target.y / spacing) * spacing };
    double const half_size = spacing * half_lines;

    auto draw_line = [&](glm::dvec3 a, glm::dvec3 b, ImU32 color) {
        draw_3d_line(draw, m_camera, a, b, color, segments);
    };

    for (int i = -half_lines; i <= half_lines; ++i)
    {
        ImU32 const color = i == 0 ? IM_COL32(90, 100, 130, 110) : IM_COL32(60, 70, 95, 60);
        double const offset = i * spacing;
        draw_line({ center.x + offset, center.y - half_size, 0.0 }, { center.x + offset, center.y + half_size, 0.0 },
            color);
        draw_line({ center.x - half_size, center.y + offset, 0.0 }, { center.x + half_size, center.y + offset, 0.0 },
            color);
    }
}

void Viewport::draw_box(ImDrawList& draw, Simulation const& simulation, glm::dvec3 origin) const
{
    auto const size = simulation.box_size();
    if (!size)
        return;
    glm::dvec3 const half = glm::dvec3 { (*size)[0], (*size)[1], (*size)[2] } / 2.0;
    // Open boundaries remove particles: warm color. Periodic: cold color.
    ImU32 const color = simulation.is_periodic() ? IM_COL32(110, 170, 255, 150) : IM_COL32(255, 150, 80, 150);
    constexpr int segments = 16;
    for (int axis = 0; axis < 3; ++axis)
    {
        int const u = (axis + 1) % 3;
        int const v = (axis + 2) % 3;
        for (double const su : { -1.0, 1.0 })
        {
            for (double const sv : { -1.0, 1.0 })
            {
                glm::dvec3 a {};
                a[u] = su * half[u];
                a[v] = sv * half[v];
                glm::dvec3 b = a;
                a[axis] = -half[axis];
                b[axis] = half[axis];
                draw_3d_line(draw, m_camera, a - origin, b - origin, color, segments, 1.5f);
            }
        }
    }
}

void Viewport::draw_axes_gizmo(ImDrawList& draw) const
{
    ImVec2 const center { m_canvas_min.x + 45.0f, m_canvas_max.y - 45.0f };
    constexpr float length = 30.0f;
    auto const right = m_camera.right();
    auto const up = m_camera.up();
    struct Axis
    {
        glm::dvec3 direction;
        ImU32 color;
        char const* label;
    };
    std::array const axes { Axis { { 1, 0, 0 }, IM_COL32(230, 80, 80, 255), "x" },
        Axis { { 0, 1, 0 }, IM_COL32(80, 210, 80, 255), "y" }, Axis { { 0, 0, 1 }, IM_COL32(90, 130, 240, 255), "z" } };
    for (auto const& axis : axes)
    {
        ImVec2 const tip = center
            + ImVec2(static_cast<float>(glm::dot(axis.direction, right)),
                  -static_cast<float>(glm::dot(axis.direction, up)))
                * length;
        draw.AddLine(center, tip, axis.color, 2.0f);
        draw.AddText(tip + ImVec2(2, -7), axis.color, axis.label);
    }
}

void Viewport::draw_trails(ImDrawList& draw, Simulation const& simulation) const
{
    auto const particles = simulation.particles();
    if (m_trails.size() != particles.size())
        return;

    std::vector<ImVec2> points;
    auto const origin = frame_origin(simulation);
    // In a periodic box, a jump of more than half the box between two samples
    // is a body re-entering on the other side: do not join these points.
    std::optional<glm::dvec3> wrap_threshold;
    if (auto const size = simulation.box_size(); size && simulation.is_periodic())
        wrap_threshold = glm::dvec3 { (*size)[0], (*size)[1], (*size)[2] } / 2.0;
    auto const wrapped = [&](glm::dvec3 const& a, glm::dvec3 const& b) {
        return wrap_threshold && glm::any(glm::greaterThan(glm::abs(b - a), *wrap_threshold));
    };
    constexpr int fade_steps = 4; // older parts of the trail are drawn more transparent
    for (std::size_t i = 0; i < m_trails.size(); ++i)
    {
        auto const& trail = m_trails[i].points;
        if (trail.empty())
            continue;
        auto const color = simulation.color_of(i);
        std::size_t const chunk = (trail.size() + fade_steps - 1) / fade_steps;
        for (int step = 0; step < fade_steps; ++step)
        {
            std::size_t const begin = step * chunk;
            if (begin >= trail.size())
                break;
            std::size_t const end = std::min(trail.size(), begin + chunk + 1); // overlap one point
            float const alpha = 0.15f + 0.55f * static_cast<float>(step + 1) / fade_steps;
            points.clear();
            auto flush = [&] {
                if (points.size() >= 2)
                    draw.AddPolyline(points.data(), static_cast<int>(points.size()), to_im_color(color, alpha),
                        ImDrawFlags_None, 1.2f);
                points.clear();
            };
            for (std::size_t k = begin; k < end; ++k)
            {
                if (k > begin && wrapped(trail[k - 1], trail[k]))
                    flush();
                auto const projected = m_camera.project(trail[k]);
                if (projected.visible)
                    points.push_back(to_im_vec(projected.screen));
                else
                    flush();
            }
            if (end == trail.size())
            {
                // Join the trail to the current position of the body.
                auto const position = position_of(particles[i]) - origin;
                if (wrapped(trail.back(), position))
                    flush();
                auto const current = m_camera.project(position);
                if (current.visible)
                    points.push_back(to_im_vec(current.screen));
            }
            flush();
        }
    }
}

void Viewport::draw_orbits(ImDrawList& draw, Simulation const& simulation, glm::dvec3 origin) const
{
    auto const particles = simulation.particles();
    if (particles.size() < 2)
        return;
    double const g = simulation.raw().G;
    bool const all = particles.size() <= max_particles_for_all_orbits;
    constexpr int samples = 160;
    std::vector<ImVec2> points;

    reb_particle com = particles[0];
    for (std::size_t i = 1; i < particles.size(); ++i)
    {
        auto const& p = particles[i];
        reb_particle const primary = settings.orbit_primary == OrbitPrimary::Jacobi ? com : particles[0];
        com = reb_particle_com_of_pair(com, p);

        if (!all && p.m == 0.0 && selected != i)
            continue;
        int err = 0;
        auto const orbit = reb_orbit_from_particle_err(g, p, primary, &err);
        if (err != 0 || !(orbit.e < 1.0) || !(orbit.a > 0.0))
            continue;

        points.clear();
        for (int k = 0; k < samples; ++k)
        {
            double const f = 2.0 * std::numbers::pi * k / samples;
            auto const q = reb_particle_from_orbit(g, primary, p.m, orbit.a, orbit.e, orbit.inc, orbit.Omega,
                orbit.omega, f);
            auto const projected = m_camera.project(position_of(q) - origin);
            if (!projected.visible)
            {
                points.clear();
                break;
            }
            points.push_back(to_im_vec(projected.screen));
        }
        if (points.size() == samples)
        {
            float const alpha = selected == i ? 0.8f : 0.35f;
            draw.AddPolyline(points.data(), samples, to_im_color(simulation.color_of(i), alpha), ImDrawFlags_Closed,
                1.0f);
        }
    }
}

void Viewport::draw_particles(ImDrawList& draw, Simulation const& simulation, glm::dvec3 origin)
{
    auto const particles = simulation.particles();
    m_screen_particles.clear();
    for (auto const [i, p] : std::views::enumerate(particles))
    {
        auto const projected = m_camera.project(position_of(p) - origin);
        if (!projected.visible)
            continue;
        auto const physical = static_cast<float>(p.r * projected.pixels_per_unit) * settings.radius_scale;
        // Test particles are drawn smaller than massive bodies.
        float const minimum = p.m > 0.0 ? settings.point_size : std::max(1.0f, settings.point_size * 0.5f);
        float const radius = std::clamp(physical, minimum, 4000.0f);
        m_screen_particles.push_back({ static_cast<std::size_t>(i), to_im_vec(projected.screen), radius, projected.depth });
    }
    // Painter's algorithm: far particles first.
    std::ranges::sort(m_screen_particles, std::ranges::greater {}, &ScreenParticle::depth);

    bool const label_all = particles.size() <= max_particles_for_all_labels;
    // All the particles of a ring patch are massive: only label the selection.
    bool const label_massive = !simulation.is_shearing_sheet();
    for (auto const& sp : m_screen_particles)
    {
        auto const color = simulation.color_of(sp.index);
        draw.AddCircleFilled(sp.position, sp.radius, to_im_color(color));
        if (selected == sp.index)
            draw.AddCircle(sp.position, sp.radius + 4.0f, IM_COL32(255, 255, 255, 220), 0, 1.5f);
        if (settings.show_labels && (label_all || selected == sp.index || (label_massive && particles[sp.index].m > 0.0)))
        {
            auto const name = simulation.name_of(sp.index);
            if (!name.empty())
                draw.AddText(sp.position + ImVec2(sp.radius + 3.0f, -sp.radius - 10.0f), IM_COL32(220, 220, 230, 200),
                    name.data(), name.data() + name.size());
        }
    }
}

void Viewport::draw_overlay(ImDrawList& draw, Simulation const* simulation) const
{
    ImVec2 const padding { 10.0f, 8.0f };
    ImU32 const text_color = IM_COL32(220, 225, 235, 230);
    if (!simulation)
    {
        draw.AddText(m_canvas_min + padding, text_color, "No simulation. Pick a preset or add bodies in the Setup panel.");
        return;
    }

    std::string frame_text;
    switch (frame_center)
    {
    case FrameCenter::Origin:
        frame_text = "frame: origin";
        break;
    case FrameCenter::CenterOfMass:
        frame_text = "frame: center of mass";
        break;
    case FrameCenter::Particle:
        frame_text = std::format("frame: following {}", simulation->name_of(followed_particle));
        break;
    }
    auto const text
        = std::format("t = {:.6g} {}    N = {}    {}", simulation->time(), time_unit, simulation->size(), frame_text);
    draw.AddText(m_canvas_min + padding, text_color, text.c_str());

    // Scale bar at the target depth.
    auto const at_target = m_camera.project(m_camera.target);
    if (at_target.visible && at_target.pixels_per_unit > 0.0)
    {
        double const length = nice_length(120.0 / at_target.pixels_per_unit);
        auto const pixels = static_cast<float>(length * at_target.pixels_per_unit);
        ImVec2 const end { m_canvas_max.x - 20.0f, m_canvas_max.y - 20.0f };
        ImVec2 const start = end - ImVec2(pixels, 0.0f);
        draw.AddLine(start, end, text_color, 1.5f);
        draw.AddLine(start - ImVec2(0, 4), start + ImVec2(0, 4), text_color, 1.5f);
        draw.AddLine(end - ImVec2(0, 4), end + ImVec2(0, 4), text_color, 1.5f);
        auto const label = std::format("{:g} {}", length, length_unit);
        ImVec2 const size = ImGui::CalcTextSize(label.c_str());
        draw.AddText(ImVec2((start.x + end.x - size.x) * 0.5f, end.y - size.y - 6.0f), text_color, label.c_str());
    }
}

} // namespace rgui

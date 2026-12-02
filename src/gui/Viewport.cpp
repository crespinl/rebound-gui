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
#include <ranges>

namespace rgui
{

namespace
{

glm::dvec3 positionOf(reb_particle const& p)
{
    return { p.x, p.y, p.z };
}

ImU32 toImColor(Color const& c, float alpha = 1.0f)
{
    return ImGui::GetColorU32(ImVec4(c[0], c[1], c[2], alpha));
}

ImVec2 toImVec(glm::dvec2 v)
{
    return { static_cast<float>(v.x), static_cast<float>(v.y) };
}

// Largest power of 10 times 1, 2 or 5 below `value`.
double niceLength(double value)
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

constexpr std::size_t maxParticlesForAllOrbits = 100;
constexpr std::size_t maxParticlesForAllLabels = 30;

} // namespace

glm::dvec3 Viewport::frameOrigin(Simulation const& simulation) const
{
    auto const particles = simulation.particles();
    switch (frameCenter)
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
            weighted += p.m * positionOf(p);
        }
        if (mass > 0.0)
            return weighted / mass;
        break;
    }
    case FrameCenter::Particle:
        if (followedParticle < particles.size())
            return positionOf(particles[followedParticle]);
        break;
    }
    return glm::dvec3 { 0.0 };
}

glm::dvec3 Viewport::frameVelocity(Simulation const& simulation) const
{
    auto const particles = simulation.particles();
    switch (frameCenter)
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
        if (followedParticle < particles.size())
        {
            auto const& p = particles[followedParticle];
            return { p.vx, p.vy, p.vz };
        }
        break;
    }
    return glm::dvec3 { 0.0 };
}

void Viewport::follow(std::size_t index)
{
    followedParticle = index;
    setFrameCenter(FrameCenter::Particle);
    camera_.target = glm::dvec3 { 0.0 };
}

void Viewport::setFrameCenter(FrameCenter center)
{
    frameCenter = center;
    clearTrails(); // trails are stored relative to the frame origin
}

namespace
{

template<typename T>
void read(nlohmann::json const& j, char const* key, T& value)
{
    if (auto const it = j.find(key); it != j.end() && !it->is_null())
        it->get_to(value);
}

nlohmann::json vecToJson(glm::dvec3 const& v)
{
    return { v.x, v.y, v.z };
}

glm::dvec3 vecFromJson(nlohmann::json const& j)
{
    return { j.at(0).get<double>(), j.at(1).get<double>(), j.at(2).get<double>() };
}

constexpr std::array frameCenterNames { "origin", "com", "particle" };
constexpr std::array orbitPrimaryNames { "heliocentric", "jacobi" };

template<typename E, std::size_t N>
void readEnum(nlohmann::json const& j, char const* key, E& value, std::array<char const*, N> const& names)
{
    auto const it = j.find(key);
    if (it == j.end() || !it->is_string())
        return;
    for (std::size_t i = 0; i < N; ++i)
        if (it->get<std::string>() == names[i])
            value = static_cast<E>(i);
}

} // namespace

nlohmann::json Viewport::saveState() const
{
    nlohmann::json trails = nlohmann::json::array();
    for (auto const& trail : trails_)
    {
        nlohmann::json points = nlohmann::json::array();
        for (auto const& p : trail.points)
            points.push_back(vecToJson(p));
        trails.push_back({ { "points", std::move(points) }, { "lastSample", trail.lastSample },
            { "lastDirection", vecToJson(trail.lastDirection) }, { "turnRate", trail.turnRate } });
    }
    return {
        { "settings",
            {
                { "showTrails", settings.showTrails },
                { "trailsForTestParticles", settings.trailsForTestParticles },
                { "trailOrbits", jsonFloat(settings.trailOrbits) },
                { "pointsPerOrbit", settings.pointsPerOrbit },
                { "showOrbits", settings.showOrbits },
                { "orbitPrimary", orbitPrimaryNames[static_cast<std::size_t>(settings.orbitPrimary)] },
                { "showGrid", settings.showGrid },
                { "showLabels", settings.showLabels },
                { "showAxes", settings.showAxes },
                { "pointSize", jsonFloat(settings.pointSize) },
                { "radiusScale", jsonFloat(settings.radiusScale) },
            } },
        { "camera",
            {
                { "target", vecToJson(camera_.target) },
                { "distance", camera_.distance },
                { "yaw", camera_.yaw },
                { "pitch", camera_.pitch },
                { "fovY", camera_.fovY },
                { "orthographic", camera_.orthographic },
            } },
        { "frameCenter", frameCenterNames[static_cast<std::size_t>(frameCenter)] },
        { "followedParticle", followedParticle },
        { "trails", std::move(trails) },
    };
}

void Viewport::loadState(nlohmann::json const& state, Simulation const* simulation)
{
    if (auto const it = state.find("settings"); it != state.end())
    {
        auto const& s = *it;
        read(s, "showTrails", settings.showTrails);
        read(s, "trailsForTestParticles", settings.trailsForTestParticles);
        read(s, "trailOrbits", settings.trailOrbits);
        read(s, "pointsPerOrbit", settings.pointsPerOrbit);
        read(s, "showOrbits", settings.showOrbits);
        readEnum(s, "orbitPrimary", settings.orbitPrimary, orbitPrimaryNames);
        read(s, "showGrid", settings.showGrid);
        read(s, "showLabels", settings.showLabels);
        read(s, "showAxes", settings.showAxes);
        read(s, "pointSize", settings.pointSize);
        read(s, "radiusScale", settings.radiusScale);
    }
    if (auto const it = state.find("camera"); it != state.end())
    {
        auto const& c = *it;
        if (auto const target = c.find("target"); target != c.end())
            camera_.target = vecFromJson(*target);
        read(c, "distance", camera_.distance);
        read(c, "yaw", camera_.yaw);
        read(c, "pitch", camera_.pitch);
        read(c, "fovY", camera_.fovY);
        read(c, "orthographic", camera_.orthographic);
    }
    readEnum(state, "frameCenter", frameCenter, frameCenterNames);
    read(state, "followedParticle", followedParticle);
    std::size_t const count = simulation ? simulation->size() : 0;
    if (frameCenter == FrameCenter::Particle && followedParticle >= count)
        frameCenter = FrameCenter::CenterOfMass;

    clearTrails();
    if (auto const it = state.find("trails"); it != state.end() && it->is_array() && it->size() == count)
    {
        trails_.resize(count);
        for (std::size_t i = 0; i < count; ++i)
        {
            auto const& t = (*it)[i];
            auto& trail = trails_[i];
            for (auto const& p : t.at("points"))
                trail.points.push_back(vecFromJson(p));
            read(t, "lastSample", trail.lastSample);
            if (auto const direction = t.find("lastDirection"); direction != t.end())
                trail.lastDirection = vecFromJson(*direction);
            read(t, "turnRate", trail.turnRate);
        }
    }
    if (simulation)
        recordTrails(*simulation);
}

void Viewport::clearTrails()
{
    trails_.clear();
    nextSampleSpan_ = 0.0;
}

void Viewport::updateTrailSampling(Simulation const& simulation)
{
    auto const particles = simulation.particles();
    if (trails_.size() != particles.size())
    {
        // Particles were added, removed or merged: indices are no longer valid.
        trails_.assign(particles.size(), {});
    }
    if (!settings.showTrails || particles.empty())
    {
        nextSampleSpan_ = std::numeric_limits<double>::infinity();
        return;
    }

    double const pointsPerOrbit = std::max(settings.pointsPerOrbit, 4);
    double const G = simulation.raw().G;
    std::size_t const nActive = simulation.raw().N_active;

    // The osculating (Jacobi) period caps the time between two samples. The
    // main criterion is geometric (see sampleTrails), because osculating
    // elements are meaningless for strongly interacting bodies.
    reb_particle com = particles[0];
    for (std::size_t i = 0; i < particles.size(); ++i)
    {
        auto const& p = particles[i];
        auto& trail = trails_[i];
        trail.enabled = true;
        trail.maxInterval = std::numeric_limits<double>::infinity();
        if (i == 0)
            continue;
        int err = 0;
        auto const orbit = reb_orbit_from_particle_err(G, p, com, &err);
        com = reb_particle_com_of_pair(com, p);
        if ((i >= nActive || p.m == 0.0) && !settings.trailsForTestParticles)
        {
            trail.enabled = false;
            trail.points.clear();
            continue;
        }
        if (err == 0 && orbit.e < 1.0 && std::isfinite(orbit.P) && orbit.P > 0.0)
            trail.maxInterval = orbit.P / pointsPerOrbit;
    }
}

double Viewport::sampleTrails(Simulation const& simulation)
{
    auto const particles = simulation.particles();
    nextSampleSpan_ = std::numeric_limits<double>::infinity();
    if (!settings.showTrails || trails_.size() != particles.size())
        return nextSampleSpan_;

    double const t = simulation.time();
    double const turnPerSample = 2.0 * std::numbers::pi / std::max(settings.pointsPerOrbit, 4);
    auto const maxPoints = static_cast<std::size_t>(
        std::clamp(std::ceil(settings.trailOrbits * static_cast<float>(settings.pointsPerOrbit)), 2.0f, 100000.0f));
    auto const origin = frameOrigin(simulation);
    auto const originVelocity = frameVelocity(simulation);

    for (std::size_t i = 0; i < particles.size(); ++i)
    {
        auto& trail = trails_[i];
        if (!trail.enabled)
            continue;
        auto const& p = particles[i];
        glm::dvec3 const velocity = glm::dvec3 { p.vx, p.vy, p.vz } - originVelocity;
        double const speed = glm::length(velocity);
        glm::dvec3 const direction = speed > 0.0 ? velocity / speed : trail.lastDirection;

        bool const first = trail.points.empty() || t < trail.lastSample;
        double const elapsed = t - trail.lastSample;
        double const turned = first ? 0.0 : std::acos(std::clamp(glm::dot(direction, trail.lastDirection), -1.0, 1.0));
        // Steps do not land exactly on the thresholds: small tolerance.
        bool const due = first || turned >= 0.999 * turnPerSample || elapsed >= 0.999 * trail.maxInterval;

        if (due)
        {
            if (first)
            {
                trail.points.clear();
                trail.turnRate = 0.0;
            }
            else if (elapsed > 0.0)
            {
                trail.turnRate = turned / elapsed;
            }
            trail.points.push_back(positionOf(p) - origin);
            trail.lastSample = t;
            trail.lastDirection = direction;
            while (trail.points.size() > maxPoints)
                trail.points.pop_front();
        }

        // When should the integrator stop next for this particle?
        double const sinceSample = t - trail.lastSample;
        double const turnedSinceSample = due ? 0.0 : turned;
        double span = trail.maxInterval - sinceSample;
        if (trail.turnRate > 0.0)
            // Safety factor: the turning rate can increase (close encounters).
            span = std::min(span, 0.7 * (turnPerSample - turnedSinceSample) / trail.turnRate);
        else if (!std::isfinite(trail.maxInterval))
            span = 0.0; // turning rate unknown yet: take one step and measure it
        nextSampleSpan_ = std::min(nextSampleSpan_, std::max(span, 0.0));
    }
    return nextSampleSpan_;
}

void Viewport::recordTrails(Simulation const& simulation)
{
    updateTrailSampling(simulation);
    sampleTrails(simulation);
}

double Viewport::trailSampleInterval() const
{
    return nextSampleSpan_;
}

void Viewport::frameAll(Simulation const& simulation)
{
    auto const origin = frameOrigin(simulation);
    double extent = 0.0;
    for (auto const& p : simulation.particles())
        extent = std::max(extent, glm::length(positionOf(p) - origin));
    if (extent <= 0.0)
        extent = 1.0;
    camera_.target = glm::dvec3 { 0.0 };
    camera_.distance = 1.3 * extent / std::tan(camera_.fovY / 2.0);
}

void Viewport::handleInput(Simulation const* simulation, ImVec2 canvasSize)
{
    auto& io = ImGui::GetIO();
    ImGui::InvisibleButton("canvas", canvasSize,
        ImGuiButtonFlags_MouseButtonLeft | ImGuiButtonFlags_MouseButtonRight | ImGuiButtonFlags_MouseButtonMiddle);
    bool const hovered = ImGui::IsItemHovered();
    bool const active = ImGui::IsItemActive();

    if (active && ImGui::IsMouseDragging(ImGuiMouseButton_Left) && !io.KeyShift)
    {
        constexpr double radiansPerPixel = 0.006;
        camera_.orbit(-io.MouseDelta.x * radiansPerPixel, io.MouseDelta.y * radiansPerPixel);
    }
    bool const panning = ImGui::IsMouseDragging(ImGuiMouseButton_Right)
        || ImGui::IsMouseDragging(ImGuiMouseButton_Middle)
        || (ImGui::IsMouseDragging(ImGuiMouseButton_Left) && io.KeyShift);
    if (active && panning)
        camera_.pan({ io.MouseDelta.x, io.MouseDelta.y }, canvasSize.y);
    if (hovered && io.MouseWheel != 0.0f)
        camera_.zoom(std::pow(0.85, static_cast<double>(io.MouseWheel)));

    // Click (without drag) selects the closest particle under the cursor.
    if (hovered && simulation && ImGui::IsMouseReleased(ImGuiMouseButton_Left)
        && ImGui::GetMouseDragDelta(ImGuiMouseButton_Left).x == 0.0f
        && ImGui::GetMouseDragDelta(ImGuiMouseButton_Left).y == 0.0f)
    {
        std::optional<std::size_t> best;
        float bestDistance = 0.0f;
        for (auto const& sp : screenParticles_)
        {
            ImVec2 const d = sp.position - io.MousePos;
            float const distance = std::sqrt(d.x * d.x + d.y * d.y);
            if (distance <= std::max(sp.radius, 8.0f) && (!best || distance < bestDistance))
            {
                best = sp.index;
                bestDistance = distance;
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

    ImVec2 const canvasMin = ImGui::GetCursorScreenPos();
    ImVec2 const available = ImGui::GetContentRegionAvail();
    ImVec2 const canvasSize { std::max(available.x, 16.0f), std::max(available.y, 16.0f) };
    ImVec2 const canvasMax = canvasMin + canvasSize;
    canvasMin_ = canvasMin;
    canvasMax_ = canvasMax;

    handleInput(simulation, canvasSize);
    camera_.setViewport({ canvasMin.x, canvasMin.y }, { canvasSize.x, canvasSize.y });

    ImDrawList& draw = *ImGui::GetWindowDrawList();
    draw.PushClipRect(canvasMin, canvasMax, true);
    draw.AddRectFilled(canvasMin, canvasMax, IM_COL32(8, 10, 18, 255));

    if (settings.showGrid)
        drawGrid(draw);
    if (simulation)
    {
        auto const origin = frameOrigin(*simulation);
        if (settings.showOrbits)
            drawOrbits(draw, *simulation, origin);
        if (settings.showTrails)
            drawTrails(draw, *simulation);
        drawParticles(draw, *simulation, origin);
    }
    if (settings.showAxes)
        drawAxesGizmo(draw);
    drawOverlay(draw, simulation);
    draw.PopClipRect();

    ImGui::End();
}

void Viewport::drawGrid(ImDrawList& draw) const
{
    // Grid in the z = 0 plane around the camera target, spacing adapted to the zoom level.
    double const spacing = niceLength(camera_.distance / 4.0);
    constexpr int halfLines = 12;
    constexpr int segments = 24; // split lines so that parts behind the camera can be skipped
    glm::dvec2 const center { std::round(camera_.target.x / spacing) * spacing,
        std::round(camera_.target.y / spacing) * spacing };
    double const halfSize = spacing * halfLines;

    auto drawLine = [&](glm::dvec3 a, glm::dvec3 b, ImU32 color) {
        for (int s = 0; s < segments; ++s)
        {
            auto const p0 = camera_.project(glm::mix(a, b, static_cast<double>(s) / segments));
            auto const p1 = camera_.project(glm::mix(a, b, static_cast<double>(s + 1) / segments));
            if (p0.visible && p1.visible)
                draw.AddLine(toImVec(p0.screen), toImVec(p1.screen), color);
        }
    };

    for (int i = -halfLines; i <= halfLines; ++i)
    {
        ImU32 const color = i == 0 ? IM_COL32(90, 100, 130, 110) : IM_COL32(60, 70, 95, 60);
        double const offset = i * spacing;
        drawLine({ center.x + offset, center.y - halfSize, 0.0 }, { center.x + offset, center.y + halfSize, 0.0 },
            color);
        drawLine({ center.x - halfSize, center.y + offset, 0.0 }, { center.x + halfSize, center.y + offset, 0.0 },
            color);
    }
}

void Viewport::drawAxesGizmo(ImDrawList& draw) const
{
    ImVec2 const center { canvasMin_.x + 45.0f, canvasMax_.y - 45.0f };
    constexpr float length = 30.0f;
    auto const right = camera_.right();
    auto const up = camera_.up();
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

void Viewport::drawTrails(ImDrawList& draw, Simulation const& simulation) const
{
    auto const particles = simulation.particles();
    if (trails_.size() != particles.size())
        return;

    std::vector<ImVec2> points;
    auto const origin = frameOrigin(simulation);
    constexpr int fadeSteps = 4; // older parts of the trail are drawn more transparent
    for (std::size_t i = 0; i < trails_.size(); ++i)
    {
        auto const& trail = trails_[i].points;
        if (trail.empty())
            continue;
        auto const color = simulation.colorOf(i);
        std::size_t const chunk = (trail.size() + fadeSteps - 1) / fadeSteps;
        for (int step = 0; step < fadeSteps; ++step)
        {
            std::size_t const begin = step * chunk;
            if (begin >= trail.size())
                break;
            std::size_t const end = std::min(trail.size(), begin + chunk + 1); // overlap one point
            float const alpha = 0.15f + 0.55f * static_cast<float>(step + 1) / fadeSteps;
            points.clear();
            auto flush = [&] {
                if (points.size() >= 2)
                    draw.AddPolyline(points.data(), static_cast<int>(points.size()), toImColor(color, alpha),
                        ImDrawFlags_None, 1.2f);
                points.clear();
            };
            for (std::size_t k = begin; k < end; ++k)
            {
                auto const projected = camera_.project(trail[k]);
                if (projected.visible)
                    points.push_back(toImVec(projected.screen));
                else
                    flush();
            }
            if (end == trail.size())
            {
                // Join the trail to the current position of the body.
                auto const current = camera_.project(positionOf(particles[i]) - origin);
                if (current.visible)
                    points.push_back(toImVec(current.screen));
            }
            flush();
        }
    }
}

void Viewport::drawOrbits(ImDrawList& draw, Simulation const& simulation, glm::dvec3 origin) const
{
    auto const particles = simulation.particles();
    if (particles.size() < 2)
        return;
    double const G = simulation.raw().G;
    bool const all = particles.size() <= maxParticlesForAllOrbits;
    constexpr int samples = 160;
    std::vector<ImVec2> points;

    reb_particle com = particles[0];
    for (std::size_t i = 1; i < particles.size(); ++i)
    {
        auto const& p = particles[i];
        reb_particle const primary = settings.orbitPrimary == OrbitPrimary::Jacobi ? com : particles[0];
        com = reb_particle_com_of_pair(com, p);

        if (!all && p.m == 0.0 && selected != i)
            continue;
        int err = 0;
        auto const orbit = reb_orbit_from_particle_err(G, p, primary, &err);
        if (err != 0 || !(orbit.e < 1.0) || !(orbit.a > 0.0))
            continue;

        points.clear();
        for (int k = 0; k < samples; ++k)
        {
            double const f = 2.0 * std::numbers::pi * k / samples;
            auto const q = reb_particle_from_orbit(G, primary, p.m, orbit.a, orbit.e, orbit.inc, orbit.Omega,
                orbit.omega, f);
            auto const projected = camera_.project(positionOf(q) - origin);
            if (!projected.visible)
            {
                points.clear();
                break;
            }
            points.push_back(toImVec(projected.screen));
        }
        if (points.size() == samples)
        {
            float const alpha = selected == i ? 0.8f : 0.35f;
            draw.AddPolyline(points.data(), samples, toImColor(simulation.colorOf(i), alpha), ImDrawFlags_Closed,
                1.0f);
        }
    }
}

void Viewport::drawParticles(ImDrawList& draw, Simulation const& simulation, glm::dvec3 origin)
{
    auto const particles = simulation.particles();
    screenParticles_.clear();
    for (auto const [i, p] : std::views::enumerate(particles))
    {
        auto const projected = camera_.project(positionOf(p) - origin);
        if (!projected.visible)
            continue;
        auto const physical = static_cast<float>(p.r * projected.pixelsPerUnit) * settings.radiusScale;
        // Test particles are drawn smaller than massive bodies.
        float const minimum = p.m > 0.0 ? settings.pointSize : std::max(1.0f, settings.pointSize * 0.5f);
        float const radius = std::clamp(physical, minimum, 4000.0f);
        screenParticles_.push_back({ static_cast<std::size_t>(i), toImVec(projected.screen), radius, projected.depth });
    }
    // Painter's algorithm: far particles first.
    std::ranges::sort(screenParticles_, std::ranges::greater {}, &ScreenParticle::depth);

    bool const labelAll = particles.size() <= maxParticlesForAllLabels;
    for (auto const& sp : screenParticles_)
    {
        auto const color = simulation.colorOf(sp.index);
        draw.AddCircleFilled(sp.position, sp.radius, toImColor(color));
        if (selected == sp.index)
            draw.AddCircle(sp.position, sp.radius + 4.0f, IM_COL32(255, 255, 255, 220), 0, 1.5f);
        if (settings.showLabels && (labelAll || selected == sp.index || particles[sp.index].m > 0.0))
        {
            auto const name = simulation.nameOf(sp.index);
            if (!name.empty())
                draw.AddText(sp.position + ImVec2(sp.radius + 3.0f, -sp.radius - 10.0f), IM_COL32(220, 220, 230, 200),
                    name.data(), name.data() + name.size());
        }
    }
}

void Viewport::drawOverlay(ImDrawList& draw, Simulation const* simulation) const
{
    ImVec2 const padding { 10.0f, 8.0f };
    ImU32 const textColor = IM_COL32(220, 225, 235, 230);
    if (!simulation)
    {
        draw.AddText(canvasMin_ + padding, textColor, "No simulation. Pick a preset or add bodies in the Setup panel.");
        return;
    }

    std::string frameText;
    switch (frameCenter)
    {
    case FrameCenter::Origin:
        frameText = "frame: origin";
        break;
    case FrameCenter::CenterOfMass:
        frameText = "frame: center of mass";
        break;
    case FrameCenter::Particle:
        frameText = std::format("frame: following {}", simulation->nameOf(followedParticle));
        break;
    }
    auto const text
        = std::format("t = {:.6g} {}    N = {}    {}", simulation->time(), timeUnit, simulation->size(), frameText);
    draw.AddText(canvasMin_ + padding, textColor, text.c_str());

    // Scale bar at the target depth.
    auto const atTarget = camera_.project(camera_.target);
    if (atTarget.visible && atTarget.pixelsPerUnit > 0.0)
    {
        double const length = niceLength(120.0 / atTarget.pixelsPerUnit);
        auto const pixels = static_cast<float>(length * atTarget.pixelsPerUnit);
        ImVec2 const end { canvasMax_.x - 20.0f, canvasMax_.y - 20.0f };
        ImVec2 const start = end - ImVec2(pixels, 0.0f);
        draw.AddLine(start, end, textColor, 1.5f);
        draw.AddLine(start - ImVec2(0, 4), start + ImVec2(0, 4), textColor, 1.5f);
        draw.AddLine(end - ImVec2(0, 4), end + ImVec2(0, 4), textColor, 1.5f);
        auto const label = std::format("{:g} {}", length, lengthUnit);
        ImVec2 const size = ImGui::CalcTextSize(label.c_str());
        draw.AddText(ImVec2((start.x + end.x - size.x) * 0.5f, end.y - size.y - 6.0f), textColor, label.c_str());
    }
}

} // namespace rgui

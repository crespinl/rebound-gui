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

#include "gui/Camera.hpp"

#include <imgui.h>
#include <nlohmann/json_fwd.hpp>

#include <cstddef>
#include <deque>
#include <limits>
#include <optional>
#include <string>
#include <vector>

namespace rgui
{

class Simulation;

enum class FrameCenter
{
    Origin, // simulation coordinates as they are
    CenterOfMass,
    Particle, // follow one particle
};

enum class OrbitPrimary
{
    Heliocentric, // relative to particle 0
    Jacobi,       // relative to the center of mass of the inner particles
};

struct ViewSettings
{
    bool showTrails = true;
    bool trailsForTestParticles = false;
    float trailOrbits = 1.5f; // trail length, in orbital periods of each particle
    int pointsPerOrbit = 100; // sampling resolution of the trails
    bool showOrbits = false;
    OrbitPrimary orbitPrimary = OrbitPrimary::Jacobi; // best for hierarchical systems
    bool showGrid = true;
    bool showLabels = true;
    bool showAxes = true;
    float pointSize = 3.0f;   // minimum radius in pixels
    float radiusScale = 1.0f; // multiplies physical radii
};

// 3D view of the simulation drawn with ImGui draw lists (CPU projection in
// double precision, so no precision issues at astronomical scales).
class Viewport
{
public:
    ViewSettings settings;
    FrameCenter frameCenter = FrameCenter::CenterOfMass;
    std::size_t followedParticle = 0;
    std::optional<std::size_t> selected;
    std::string lengthUnit; // labels for the overlay
    std::string timeUnit;

    Camera& camera() { return camera_; }

    // Draw the "Viewport" window.
    void draw(Simulation const* simulation);

    // Trails are sampled during the integration, independently of the frame
    // rate: a point is added each time the velocity direction has turned by
    // 2 pi / pointsPerOrbit (and at least pointsPerOrbit times per osculating period).
    // updateTrailSampling() refreshes the per-particle settings (once per frame);
    // sampleTrails() appends the points that are due and returns the simulated
    // time after which it should be called again.
    void updateTrailSampling(Simulation const& simulation);
    double sampleTrails(Simulation const& simulation);
    // Both of the above.
    void recordTrails(Simulation const& simulation);
    // Simulated time until the next trail sample may be due (infinity when trails are off).
    double trailSampleInterval() const;
    void clearTrails();

    // Place the camera so that all particles are visible.
    void frameAll(Simulation const& simulation);

    void follow(std::size_t index);
    void setFrameCenter(FrameCenter center);

    // Display settings, camera, reference frame and trails, for project files.
    nlohmann::json saveState() const;
    // Missing keys keep their current value. Trails are restored only if
    // they match the number of particles of `simulation`.
    void loadState(nlohmann::json const& state, Simulation const* simulation);

    // Last canvas rectangle in ImGui (logical pixel) coordinates.
    ImVec2 canvasMin() const { return canvasMin_; }
    ImVec2 canvasMax() const { return canvasMax_; }

private:
    glm::dvec3 frameOrigin(Simulation const& simulation) const;
    glm::dvec3 frameVelocity(Simulation const& simulation) const;
    void handleInput(Simulation const* simulation, ImVec2 canvasSize);
    void drawGrid(ImDrawList& draw) const;
    void drawAxesGizmo(ImDrawList& draw) const;
    void drawTrails(ImDrawList& draw, Simulation const& simulation) const;
    void drawOrbits(ImDrawList& draw, Simulation const& simulation, glm::dvec3 origin) const;
    void drawParticles(ImDrawList& draw, Simulation const& simulation, glm::dvec3 origin);
    void drawOverlay(ImDrawList& draw, Simulation const* simulation) const;

    struct ScreenParticle
    {
        std::size_t index;
        ImVec2 position;
        float radius;
        double depth;
    };

    Camera camera_;
    struct Trail
    {
        std::deque<glm::dvec3> points;
        bool enabled = true;
        double maxInterval = std::numeric_limits<double>::infinity(); // from the osculating period
        double lastSample = 0.0;
        glm::dvec3 lastDirection { 1.0, 0.0, 0.0 }; // velocity direction at the last sample
        double turnRate = 0.0;                      // measured turning rate of the velocity (radians per time unit)
    };
    std::vector<Trail> trails_;
    double nextSampleSpan_ = 0.0;
    std::vector<ScreenParticle> screenParticles_;
    ImVec2 canvasMin_ {};
    ImVec2 canvasMax_ {};
};

} // namespace rgui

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
    bool show_trails = true;
    bool trails_for_test_particles = false;
    float trail_orbits = 1.5f; // trail length, in orbital periods of each particle
    int points_per_orbit = 100; // sampling resolution of the trails
    bool show_orbits = false;
    OrbitPrimary orbit_primary = OrbitPrimary::Jacobi; // best for hierarchical systems
    bool show_grid = true;
    bool show_labels = true;
    bool show_axes = true;
    bool show_box = true; // simulation box, when there is a boundary
    float point_size = 3.0f;   // minimum radius in pixels
    float radius_scale = 1.0f; // multiplies physical radii
};

// 3D view of the simulation drawn with ImGui draw lists (CPU projection in
// double precision, so no precision issues at astronomical scales).
class Viewport
{
public:
    ViewSettings settings;
    FrameCenter frame_center = FrameCenter::CenterOfMass;
    std::size_t followed_particle = 0;
    std::optional<std::size_t> selected;
    std::string length_unit; // labels for the overlay
    std::string time_unit;

    Camera& camera() { return m_camera; }

    // Draw the "Viewport" window.
    void draw(Simulation const* simulation);

    // Trails are sampled during the integration, independently of the frame
    // rate: a point is added each time the velocity direction has turned by
    // 2 pi / pointsPerOrbit (and at least pointsPerOrbit times per osculating period).
    // updateTrailSampling() refreshes the per-particle settings (once per frame);
    // sampleTrails() appends the points that are due and returns the simulated
    // time after which it should be called again.
    void update_trail_sampling(Simulation const& simulation);
    double sample_trails(Simulation const& simulation);
    // Both of the above.
    void record_trails(Simulation const& simulation);
    // Simulated time until the next trail sample may be due (infinity when trails are off).
    double trail_sample_interval() const;
    void clear_trails();

    // Place the camera so that all particles are visible.
    void frame_all(Simulation const& simulation);

    void follow(std::size_t index);
    void set_frame_center(FrameCenter center);

    // Display settings, camera, reference frame and trails, for project files.
    nlohmann::json save_state() const;
    // Missing keys keep their current value. Trails are restored only if
    // they match the number of particles of `simulation`.
    void load_state(nlohmann::json const& state, Simulation const* simulation);

    // Last canvas rectangle in ImGui (logical pixel) coordinates.
    ImVec2 canvas_min() const { return m_canvas_min; }
    ImVec2 canvas_max() const { return m_canvas_max; }

private:
    glm::dvec3 frame_origin(Simulation const& simulation) const;
    glm::dvec3 frame_velocity(Simulation const& simulation) const;
    void handle_input(Simulation const* simulation, ImVec2 canvas_size);
    void draw_grid(ImDrawList& draw) const;
    void draw_axes_gizmo(ImDrawList& draw) const;
    void draw_box(ImDrawList& draw, Simulation const& simulation, glm::dvec3 origin) const;
    void draw_trails(ImDrawList& draw, Simulation const& simulation) const;
    void draw_orbits(ImDrawList& draw, Simulation const& simulation, glm::dvec3 origin) const;
    void draw_particles(ImDrawList& draw, Simulation const& simulation, glm::dvec3 origin);
    void draw_overlay(ImDrawList& draw, Simulation const* simulation) const;

    struct ScreenParticle
    {
        std::size_t index = 0;
        ImVec2 position;
        float radius = 0.0f;
        double depth = 0.0;
    };

    Camera m_camera;
    struct Trail
    {
        std::deque<glm::dvec3> points;
        bool enabled = true;
        double max_interval = std::numeric_limits<double>::infinity(); // from the osculating period
        double last_sample = 0.0;
        glm::dvec3 last_direction { 1.0, 0.0, 0.0 }; // velocity direction at the last sample
        double turn_rate = 0.0;                      // measured turning rate of the velocity (radians per time unit)
    };
    std::vector<Trail> m_trails;
    double m_next_sample_span = 0.0;
    std::vector<ScreenParticle> m_screen_particles;
    ImVec2 m_canvas_min {};
    ImVec2 m_canvas_max {};
};

} // namespace rgui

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

#include <glm/glm.hpp>

namespace rgui
{

// Result of projecting a 3D point on the screen.
struct ProjectedPoint
{
    glm::dvec2 screen {};
    double depth = 0.0;         // distance along the view direction, larger is farther
    double pixels_per_unit = 0.0; // screen size of one length unit at this depth
    bool visible = false;       // false if behind the camera
};

// Orbit camera around a target point. The z axis is "up" so that the usual
// reference plane of orbital elements (xy) appears horizontal.
// All maths is in double precision: astronomical scales span many decades.
class Camera
{
public:
    glm::dvec3 target { 0.0 };
    double distance = 5.0;
    double yaw = -1.5707963267948966; // rotation around z (radians)
    double pitch = 0.6;               // elevation above the xy plane (radians)
    double fov_y = 0.7853981633974483; // 45 degrees
    bool orthographic = false;

    glm::dvec3 eye_position() const;
    glm::dvec3 forward() const;
    glm::dvec3 right() const;
    glm::dvec3 up() const;

    void orbit(double delta_yaw, double delta_pitch);
    // Move the target by a screen space offset (in pixels) for a viewport of the given height.
    void pan(glm::dvec2 pixels, double viewport_height);
    // factor < 1 zooms in, > 1 zooms out
    void zoom(double factor);

    void set_top_view();
    void set_side_view();
    void set_front_view();

    // Prepare projection for a viewport rectangle (in screen pixels).
    void set_viewport(glm::dvec2 origin, glm::dvec2 size);
    ProjectedPoint project(glm::dvec3 const& point) const;

private:
    glm::dmat4 m_view_projection { 1.0 };
    glm::dmat4 m_view { 1.0 };
    glm::dvec2 m_origin { 0.0 };
    glm::dvec2 m_size { 1.0 };
    double m_focal_pixels = 1.0; // pixels per unit at depth 1 (perspective) or per unit (ortho)
};

} // namespace rgui

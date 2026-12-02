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
    double pixelsPerUnit = 0.0; // screen size of one length unit at this depth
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
    double fovY = 0.7853981633974483; // 45 degrees
    bool orthographic = false;

    glm::dvec3 eyePosition() const;
    glm::dvec3 forward() const;
    glm::dvec3 right() const;
    glm::dvec3 up() const;

    void orbit(double deltaYaw, double deltaPitch);
    // Move the target by a screen space offset (in pixels) for a viewport of the given height.
    void pan(glm::dvec2 pixels, double viewportHeight);
    // factor < 1 zooms in, > 1 zooms out
    void zoom(double factor);

    void setTopView();
    void setSideView();
    void setFrontView();

    // Prepare projection for a viewport rectangle (in screen pixels).
    void setViewport(glm::dvec2 origin, glm::dvec2 size);
    ProjectedPoint project(glm::dvec3 const& point) const;

private:
    glm::dmat4 viewProjection_ { 1.0 };
    glm::dmat4 view_ { 1.0 };
    glm::dvec2 origin_ { 0.0 };
    glm::dvec2 size_ { 1.0 };
    double focalPixels_ = 1.0; // pixels per unit at depth 1 (perspective) or per unit (ortho)
};

} // namespace rgui

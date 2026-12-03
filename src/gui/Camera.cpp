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

#include "gui/Camera.hpp"

#include <glm/gtc/matrix_transform.hpp>

#include <algorithm>
#include <cmath>
#include <numbers>

namespace rgui
{

namespace
{
constexpr double max_pitch = std::numbers::pi / 2.0 - 1e-4;
constexpr glm::dvec3 world_up { 0.0, 0.0, 1.0 };
} // namespace

glm::dvec3 Camera::forward() const
{
    // Direction from the eye to the target.
    return -glm::dvec3 { std::cos(pitch) * std::cos(yaw), std::cos(pitch) * std::sin(yaw), std::sin(pitch) };
}

glm::dvec3 Camera::eye_position() const
{
    return target - forward() * distance;
}

glm::dvec3 Camera::right() const
{
    return glm::normalize(glm::cross(forward(), world_up));
}

glm::dvec3 Camera::up() const
{
    return glm::cross(right(), forward());
}

void Camera::orbit(double delta_yaw, double delta_pitch)
{
    yaw = std::remainder(yaw + delta_yaw, 2.0 * std::numbers::pi);
    pitch = std::clamp(pitch + delta_pitch, -max_pitch, max_pitch);
}

void Camera::pan(glm::dvec2 pixels, double viewport_height)
{
    // World units per pixel at the target distance.
    double const units_per_pixel = 2.0 * distance * std::tan(fov_y / 2.0) / std::max(viewport_height, 1.0);
    target += (-pixels.x * right() + pixels.y * up()) * units_per_pixel;
}

void Camera::zoom(double factor)
{
    distance = std::clamp(distance * factor, 1e-12, 1e15);
}

void Camera::set_top_view()
{
    yaw = -std::numbers::pi / 2.0;
    pitch = max_pitch;
}

void Camera::set_side_view()
{
    yaw = -std::numbers::pi / 2.0;
    pitch = 0.0;
}

void Camera::set_front_view()
{
    yaw = 0.0;
    pitch = 0.0;
}

void Camera::set_viewport(glm::dvec2 origin, glm::dvec2 size)
{
    m_origin = origin;
    m_size = glm::max(size, glm::dvec2(1.0));
    double const aspect = m_size.x / m_size.y;
    m_view = glm::lookAt(eye_position(), target, world_up);

    glm::dmat4 projection;
    if (orthographic)
    {
        double const half_height = distance * std::tan(fov_y / 2.0);
        double const half_width = half_height * aspect;
        projection = glm::ortho(-half_width, half_width, -half_height, half_height, -distance * 1e6, distance * 1e6);
        m_focal_pixels = m_size.y / (2.0 * half_height);
    }
    else
    {
        projection = glm::perspective(fov_y, aspect, distance * 1e-6, distance * 1e6);
        m_focal_pixels = m_size.y / (2.0 * std::tan(fov_y / 2.0));
    }
    m_view_projection = projection * m_view;
}

ProjectedPoint Camera::project(glm::dvec3 const& point) const
{
    ProjectedPoint result;
    glm::dvec4 const clip = m_view_projection * glm::dvec4(point, 1.0);
    double const view_depth = -(m_view * glm::dvec4(point, 1.0)).z;
    result.depth = view_depth;
    if (!orthographic && clip.w <= 0.0)
        return result;

    glm::dvec2 const ndc = glm::dvec2(clip) / clip.w;
    result.screen = { m_origin.x + (ndc.x + 1.0) * 0.5 * m_size.x, m_origin.y + (1.0 - ndc.y) * 0.5 * m_size.y };
    result.pixels_per_unit = orthographic ? m_focal_pixels : m_focal_pixels / view_depth;
    result.visible = std::isfinite(result.screen.x) && std::isfinite(result.screen.y);
    return result;
}

} // namespace rgui

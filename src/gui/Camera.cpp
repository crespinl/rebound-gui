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
constexpr double maxPitch = std::numbers::pi / 2.0 - 1e-4;
constexpr glm::dvec3 worldUp { 0.0, 0.0, 1.0 };
} // namespace

glm::dvec3 Camera::forward() const
{
    // Direction from the eye to the target.
    return -glm::dvec3 { std::cos(pitch) * std::cos(yaw), std::cos(pitch) * std::sin(yaw), std::sin(pitch) };
}

glm::dvec3 Camera::eyePosition() const
{
    return target - forward() * distance;
}

glm::dvec3 Camera::right() const
{
    return glm::normalize(glm::cross(forward(), worldUp));
}

glm::dvec3 Camera::up() const
{
    return glm::cross(right(), forward());
}

void Camera::orbit(double deltaYaw, double deltaPitch)
{
    yaw = std::remainder(yaw + deltaYaw, 2.0 * std::numbers::pi);
    pitch = std::clamp(pitch + deltaPitch, -maxPitch, maxPitch);
}

void Camera::pan(glm::dvec2 pixels, double viewportHeight)
{
    // World units per pixel at the target distance.
    double const unitsPerPixel = 2.0 * distance * std::tan(fovY / 2.0) / std::max(viewportHeight, 1.0);
    target += (-pixels.x * right() + pixels.y * up()) * unitsPerPixel;
}

void Camera::zoom(double factor)
{
    distance = std::clamp(distance * factor, 1e-12, 1e15);
}

void Camera::setTopView()
{
    yaw = -std::numbers::pi / 2.0;
    pitch = maxPitch;
}

void Camera::setSideView()
{
    yaw = -std::numbers::pi / 2.0;
    pitch = 0.0;
}

void Camera::setFrontView()
{
    yaw = 0.0;
    pitch = 0.0;
}

void Camera::setViewport(glm::dvec2 origin, glm::dvec2 size)
{
    origin_ = origin;
    size_ = glm::max(size, glm::dvec2(1.0));
    double const aspect = size_.x / size_.y;
    view_ = glm::lookAt(eyePosition(), target, worldUp);

    glm::dmat4 projection;
    if (orthographic)
    {
        double const halfHeight = distance * std::tan(fovY / 2.0);
        double const halfWidth = halfHeight * aspect;
        projection = glm::ortho(-halfWidth, halfWidth, -halfHeight, halfHeight, -distance * 1e6, distance * 1e6);
        focalPixels_ = size_.y / (2.0 * halfHeight);
    }
    else
    {
        projection = glm::perspective(fovY, aspect, distance * 1e-6, distance * 1e6);
        focalPixels_ = size_.y / (2.0 * std::tan(fovY / 2.0));
    }
    viewProjection_ = projection * view_;
}

ProjectedPoint Camera::project(glm::dvec3 const& point) const
{
    ProjectedPoint result;
    glm::dvec4 const clip = viewProjection_ * glm::dvec4(point, 1.0);
    double const viewDepth = -(view_ * glm::dvec4(point, 1.0)).z;
    result.depth = viewDepth;
    if (!orthographic && clip.w <= 0.0)
        return result;

    glm::dvec2 const ndc = glm::dvec2(clip) / clip.w;
    result.screen = { origin_.x + (ndc.x + 1.0) * 0.5 * size_.x, origin_.y + (1.0 - ndc.y) * 0.5 * size_.y };
    result.pixelsPerUnit = orthographic ? focalPixels_ : focalPixels_ / viewDepth;
    result.visible = std::isfinite(result.screen.x) && std::isfinite(result.screen.y);
    return result;
}

} // namespace rgui

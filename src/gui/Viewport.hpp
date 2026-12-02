#pragma once

#include "gui/Camera.hpp"

#include <imgui.h>

#include <cstddef>
#include <deque>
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
    int trailLength = 400; // points per particle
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

    // Append the current positions to the trails. Call after the simulation advanced.
    void recordTrails(Simulation const& simulation);
    void clearTrails();

    // Place the camera so that all particles are visible.
    void frameAll(Simulation const& simulation);

    void follow(std::size_t index);
    void setFrameCenter(FrameCenter center);

    // Last canvas rectangle in ImGui (logical pixel) coordinates.
    ImVec2 canvasMin() const { return canvasMin_; }
    ImVec2 canvasMax() const { return canvasMax_; }

private:
    glm::dvec3 frameOrigin(Simulation const& simulation) const;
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
    std::vector<std::deque<glm::dvec3>> trails_;
    std::vector<ScreenParticle> screenParticles_;
    ImVec2 canvasMin_ {};
    ImVec2 canvasMax_ {};
    double lastTrailTime_ = -1.0;
};

} // namespace rgui

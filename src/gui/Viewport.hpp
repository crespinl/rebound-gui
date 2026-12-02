#pragma once

#include "gui/Camera.hpp"

#include <imgui.h>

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

    // Trails are sampled in simulated time, independently of the frame rate:
    // each particle gets `pointsPerOrbit` points per (Jacobi) orbital period.
    // updateTrailSampling() recomputes the sampling intervals (once per frame);
    // sampleTrails() appends points that are due (call it often while integrating).
    void updateTrailSampling(Simulation const& simulation);
    void sampleTrails(Simulation const& simulation);
    // Both of the above.
    void recordTrails(Simulation const& simulation);
    // Simulated time between two trail samples (infinity when trails are off).
    double trailSampleInterval() const;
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
    struct Trail
    {
        std::deque<glm::dvec3> points;
        double interval = 0.0; // simulated time between samples, 0 = no trail
        double lastSample = -std::numeric_limits<double>::infinity();
    };
    std::vector<Trail> trails_;
    double sampleInterval_ = std::numeric_limits<double>::infinity();
    std::vector<ScreenParticle> screenParticles_;
    ImVec2 canvasMin_ {};
    ImVec2 canvasMax_ {};
};

} // namespace rgui

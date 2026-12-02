# rebound-gui

A graphical interface for the [REBOUND](https://github.com/hannorein/rebound) N-body integrator: build a
simulation without writing code, watch and control it in real time, then export the data, a video, or the
equivalent REBOUND Python/C code.

## Building

Requirements: CMake ≥ 3.24, a C++23 compiler (GCC 14+, Clang 18+, MSVC 17.10+), OpenGL, and on Linux the
X11/Wayland development headers needed by GLFW.

```sh
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build
./build/rebound-gui
ctest --test-dir build      # core tests
```

All dependencies are downloaded by CMake's `FetchContent` (pinned versions, SHA256 checked):
REBOUND 5.2.3, GLFW 3.5.1, Dear ImGui 1.93.1 (docking), GLM 1.0.3, stb (PNG writing).

## Features (v0.1)

- **Setup**: presets (solar system at J2000, figure-eight, resonant pair, circumbinary planet, asteroid
  belt with test particles, unstable compact system with mergers), bodies in Cartesian coordinates or
  orbital elements (true or mean anomaly, heliocentric or Jacobi primary), units (G = 1, AU/yr/Msun,
  AU/day/Msun, SI, custom G), integrators IAS15, WHFast (correctors, coordinates), MERCURIUS, TRACE,
  Leapfrog and Bulirsch-Stoer, softening, collisions (direct/line, merge/hard sphere/halt). Input is
  validated before the simulation is built.
- **Run**: play/pause/step/reset, speed in simulated time per second or as fast as possible, stop at a
  given time. The integration runs within a per-frame time budget so the interface stays responsive.
- **View**: 3D camera (orbit, pan, zoom, top/side/front, orthographic), frame centered on the origin, the
  center of mass or any particle, fading trails, osculating orbits, labels, grid and scale bar. Click to
  select, double-click to follow.
- **Diagnostics**: relative energy and angular momentum errors over time, REBOUND warnings in the log.
- **Export**:
  - REBOUND binary snapshots and Simulationarchives (readable by `rebound.Simulation("file.bin")`), and
    opening of REBOUND binary files;
  - CSV time series (positions, velocities, heliocentric orbital elements); the integrator lands exactly
    on each output time;
  - standalone Python script or C `problem.c` reproducing the setup;
  - screenshots and PNG frame sequences at a fixed simulated time per frame (turn into a video with the
    `ffmpeg` command shown in the interface).

Command line options (`rebound-gui --help`): `--preset N`, `--run`, `--orbits`,
`--screenshot FILE --frames N` (render N frames, save the window and quit).

## Layout

```
src/core/   GUI independent: setup model, REBOUND wrapper, presets, code and data export
src/gui/    Dear ImGui interface: application, panels, viewport/camera, frame recorder
tests/      tests of the core library
cmake/      dependency management (FetchContent)
```

## Scientific notes

- The setup is converted to REBOUND particles with REBOUND's own functions (`reb_particle_from_orbit`,
  `reb_M_to_f`, `reb_simulation_move_to_com`), so the generated Python/C code reproduces the GUI
  simulation exactly.
- Playback batches steps with `reb_simulation_steps`; it never shortens timesteps, so symplectic
  integrators keep their properties. Only outputs (CSV, stop time) use REBOUND's exact finish time.
- REBOUND files do not store function pointers: after opening a file with collisions, the collision
  resolution is set to "merge" (a note is written in the log).

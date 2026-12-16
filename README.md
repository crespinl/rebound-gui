# rebound-gui

A graphical interface for the [REBOUND](https://github.com/hannorein/rebound) N-body integrator: build a
simulation without writing code, watch and control it in real time, then export the data, a video, or the
equivalent REBOUND Python/C code.

![Demo image](assets/demo.png)

## Building

Requirements: CMake ≥ 3.24, a C++23 compiler (GCC 14+, Clang 18+, MSVC 17.10+), OpenGL, and on Linux the
X11/Wayland development headers needed by GLFW. Native file dialogs on Linux need the D-Bus development
files (`libdbus-1-dev`, the dialogs then come from xdg-desktop-portal: KDE, GNOME...) or GTK 3
(`libgtk-3-dev`); without them, or with `-DREBOUND_GUI_FILE_DIALOGS=OFF`, paths are typed in the interface.

```sh
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build
./build/rebound-gui
ctest --test-dir build      # core tests
```

All dependencies are downloaded by CMake's `FetchContent` (pinned versions, SHA256 checked):
REBOUND 5.2.3, GLFW 3.5.1, Dear ImGui 1.93.1 (docking), GLM 1.0.3, stb (PNG writing), nlohmann/json
3.12.0 (project files), nativefiledialog-extended 1.4.1 (file dialogs).

## Features (v0.1)

- **Setup**: presets (solar system at J2000, figure-eight, resonant pair, circumbinary planet, asteroid
  belt with test particles, unstable compact system with mergers, a patch of Saturn's rings), bodies in Cartesian coordinates or
  orbital elements (true or mean anomaly, heliocentric or Jacobi primary), units (G = 1, AU/yr/Msun,
  AU/day/Msun, SI, custom G), integrators IAS15, WHFast (correctors, second corrector, coordinates, kernels,
  keep unsynchronized), MERCURIUS (switching function, safe mode), TRACE (pericenter switching and
  integration), Leapfrog (order 2 to 8), Bulirsch-Stoer (tolerances, timestep limits), SABA (all
  methods, correctors), EOS (splitting schemes), JANUS (bit-wise reversible) and SEI (shearing sheet),
  basic, compensated or tree gravity, softening, collisions (direct/line/tree/line tree, merge/hard
  sphere/halt, constant or Bridges et al. coefficient of restitution), open/periodic/shear boundaries.
  Planetary rings: a shearing sheet (`OMEGA`, `OMEGAZ`) filled with a random ring patch (surface density,
  particle density, power law sizes, thickness, seed) generated like REBOUND's shearing sheet example.
  Input is validated before the simulation is built.
- **Run**: play/pause/step/reset, speed in simulated time per second or as fast as possible, stop at a
  given time. The integration runs within a per-frame time budget so the interface stays responsive.
- **View**: 3D camera (orbit, pan, zoom, top/side/front, orthographic), frame centered on the origin, the
  center of mass or any particle, fading trails, osculating orbits, labels, grid and scale bar. Click to
  select, double-click to follow.
- **Diagnostics**: relative energy and angular momentum errors over time, REBOUND warnings in the log. In a
  shearing sheet, where the energy is not conserved: velocity dispersion, thickness and optical depth.
  Optional chaos indicators (Setup > Chaos indicators): MEGNO <Y> over time and the largest Lyapunov
  exponent, from REBOUND's variational equations (IAS15 or WHFast).
- **Projects** (`.rgproj`, File > Open / Save project, Ctrl+O / Ctrl+S): everything needed to resume a
  session. The exact state of the simulation is stored in REBOUND's binary format, so a reopened
  simulation continues bit for bit; the project also keeps the edited and applied setups, the energy and
  angular momentum references (the error diagnostics stay relative to t = 0), colors, the camera and view
  settings, trails, the diagnostics history, playback and export settings. Unsaved changes are detected
  before quitting or opening another file.
- **Export**:
  - REBOUND binary snapshots and Simulationarchives (readable by `rebound.Simulation("file.bin")`), and
    opening of REBOUND binary files;
  - CSV time series (positions, velocities, heliocentric orbital elements); the integrator lands exactly
    on each output time;
  - standalone Python script or C `problem.c` reproducing the setup;
  - screenshots and PNG frame sequences at a fixed simulated time per frame (turn into a video with the
    `ffmpeg` command shown in the interface).

Command line options (`rebound-gui --help`): `rebound-gui FILE` opens a project or a REBOUND file,
`--preset N`, `--run`, `--orbits`, `--speed X`, `--screenshot FILE` / `--save-project FILE` with
`--frames N` (render N frames, save the window / the project and quit).

## Project file format

A project is a JSON document (format version 1):

```jsonc
{
  "format": "rebound-gui project", "version": 1,
  "application": "rebound-gui 0.1.0", "reboundVersion": "5.2.3",
  "setup": { ... },        // initial conditions being edited (angles in radians)
  "appliedSetup": { ... }, // initial conditions the saved simulation was built from
  "state": {
    "rebound": "UkVCT1VO...", // base64 of the REBOUND binary snapshot
    "reference": { "energy": ..., "angularMomentum": [...] },
    "colors": { "Sun": [1, 0.85, 0.3], ... }
  },
  "gui": { "view": ..., "playback": ..., "diagnostics": ..., "export": ... }
}
```

Missing keys take their default value, so the files stay easy to write by hand or with a script. The
state can be read without the GUI, e.g. in Python:
`rebound.Simulation(base64.b64decode(json.load(open("p.rgproj"))["state"]["rebound"]))`.

## Layout

```
src/core/   GUI independent: setup model, REBOUND wrapper, presets, project files, code and data export
src/gui/    Dear ImGui interface: application, panels, viewport/camera, frame recorder, file dialogs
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
  resolution is set to "merge" (a note is written in the log). Projects store it in their setup and
  restore it.

## License

rebound-gui is free software, released under the GNU General Public License, version 3 or (at your option)
any later version, like REBOUND itself. See [LICENSE](LICENSE). The dependencies keep their own licenses
(REBOUND: GPL-3.0-or-later; GLFW: zlib; Dear ImGui, GLM, nlohmann/json: MIT; stb: public domain / MIT;
nativefiledialog-extended: zlib).

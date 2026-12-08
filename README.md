# Catmull-Rom Spline Extruder

Extrudes a textured ribbon or closed 3D prism along a Catmull-Rom spline, from a points file, a PNG/JPEG texture and a width.
Modern OpenGL 3.3 Core, C++17 RAII, interactive Dear ImGui controls, and a headless CTest suite for the geometry kernel.

## Visual Output

**Step 1: Reference match and triangulation.** Textured extruded ribbon, blue-violet wireframe, white spline centerline, control points (yellow = first, white = rest).

![Reference View](screenshots/01_reference_view.png)

**Step 2: Arc-length UVs.** Overlays hidden. Texture tiles at a constant rate along the centerline, however unevenly the control points are spaced.

![Pure Textured Ribbon](screenshots/02_textured_clean.png)

**Step 3: 3D watertight prism and live UI.** Perspective orbit, Blinn-Phong lighting, side walls, end caps and the Dear ImGui parameter panel.

![3D Extruded Prism](screenshots/03_3d_extruded.png)

**Step 4: Uniform vs. Centripetal parameterization.** Side-by-side capture on the assignment points (segment lengths ranging from 1.41 to 7.28 units). Centripetal knot parameterization (α = 0.5) reduces the bend overshoot introduced by uniform Catmull-Rom (α = 0.0) on unevenly spaced control points.

![Uniform vs Centripetal Comparison](screenshots/04_parameterization_comparison.png)

## Quick Build and Run

**Prerequisites:** CMake 3.16+, a C++17 compiler, an OpenGL 3.3+ GPU and driver, Git and network access on first configure (FetchContent downloads GLFW, GLM, stb and Dear ImGui). Ninja for the commands below.

From the repository root (Windows, MinGW-w64):

```powershell
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release "-DCMAKE_POLICY_VERSION_MINIMUM=3.5"
cmake --build build
.\build\SplineExtruder.exe "assets/Assignment Points.txt" "assets/road_texture.png" 0.6
```

Visual Studio / MSVC: `cmake -S . -B build-vs -A x64 "-DCMAKE_POLICY_VERSION_MINIMUM=3.5"`, then `cmake --build build-vs --config Release`.
The binary is `build-vs\Release\SplineExtruder.exe`; run tests with `ctest --test-dir build-vs -C Release --output-on-failure`.

### Usage

```text
SplineExtruder <points_file.txt> <texture_file.png|jpg> <width>
```

- **Points:** one `x,y` or `x,y,z` per line. Spaces, tabs and semicolons also separate values; `#` starts a comment. CRLF and UTF-8 BOM are accepted.
- **Texture:** PNG or JPEG, any size up to the GPU limit (non-power-of-two is fine).
- **Width:** any positive number, in the same units as the points.
- Run with no arguments to be prompted for all three on stdin.

### Unit tests

```powershell
ctest --test-dir build --output-on-failure
```

Headless (no window or GPU needed). Covers parsing, error handling, control-point interpolation, arc-length UVs, triangle validity, prism watertightness and bounds.

## Engineering Notes

- **Centripetal Catmull-Rom (α = 0.5)** by default, evaluated in double-precision Hermite form. It avoids the cusps and self-intersections within a segment that the uniform form (α = 0) can produce on uneven spacing. Uniform and chordal (α = 1) are selectable.
- **Reflected phantom endpoints** `P[-1] = 2·P[0] − P[1]` and `P[n] = 2·P[n−1] − P[n−2]`, so the curve spans the first through last input point.
- **Mitred cross-sections** with a miter limit. Where the turn radius drops below half the width, the inner rail is pinned so it does not run backwards. Very wide ribbons can still overlap themselves.
- **Arc-length UVs:** `u` = centerline distance × repeat scale, `v` = 0 to 1 across the width. Mipmapped, `GL_REPEAT` along the path, `GL_CLAMP_TO_EDGE` across it.
- **Four render layers:** textured pass (unlit ribbon, Blinn-Phong prism), polygon-offset wireframe to avoid z-fighting, centerline, color-coded control points.
- **Move-only RAII wrappers** for shader programs, textures and mesh buffers, destroyed while the GL context is still current.
- **Headless kernel:** `SplineEngine` has no OpenGL or GLFW dependency, which is what makes it testable in CI.

## Controls and Hotkeys

| Input | Action |
|---|---|
| Left / right / middle drag (2D) | Pan |
| Left drag (3D) | Orbit |
| Right / middle drag (3D) | Pan |
| Mouse wheel | Zoom |
| `H` | Show / hide the UI panel |
| `S` | Save `output_screenshot_N.png` to the working directory |
| `V` | Toggle 2D top-down / 3D perspective camera |
| `T` | Toggle textured mesh |
| `W` | Toggle wireframe |
| `C` | Toggle centerline |
| `P` | Toggle control points |
| `R` | Reset camera |
| `Up` / `Down` | Width ± 0.05 (hold to repeat) |
| `Esc` | Quit |

3D thickness, subdivisions, UV repeat, miter limit, spline type and file reloading are in the panel.

## Project Structure

```text
.
├── CMakeLists.txt
├── README.md
├── assets/                  # points file and road texture
├── screenshots/             # images used above
├── src/
│   ├── main.cpp             # CLI, window, camera, UI
│   ├── SplineEngine.hpp/.cpp  # spline sampling and mesh generation (no GL)
│   ├── Renderer.hpp/.cpp    # shaders, textures, GPU buffers, screenshots
│   ├── Types.hpp            # shared vertex, mesh and parameter types
│   └── gl_loader.hpp        # minimal OpenGL 3.3 function loader
└── tests/
    └── test_spline.cpp      # dependency-free unit tests
```

#pragma once

// Headless spline + mesh kernel (no OpenGL / GLFW).
//
// Conventions
//   * Ground plane is XY, +Z is up. Width is offset horizontally; Z in the
//     input is treated as elevation (no banking).
//   * Front faces are counter-clockwise seen from outside.
//   * "Left" is the left-hand side when travelling along the spline.
//   * Top/bottom UV: u = arcLength * uvRepeatScale, v = 0 (right) .. 1 (left).
//   * thickness == 0 : single-sided ribbon at the path height, facing +Z.
//   * thickness  > 0 : closed prism from path height up to height + thickness.
//     Vertices are split per face for hard edges, so the mesh is watertight
//     when welded by position, not by index.

#include <cstdint>
#include <string>
#include <vector>

#include <glm/glm.hpp>

#include "Types.hpp"

class SplineEngine {
public:
    // One point per line: "x,y" or "x,y,z" (spaces/tabs/semicolons also work).
    // Blank lines and '#' comments are ignored.
    // Throws std::runtime_error on I/O or parse errors.
    static std::vector<glm::vec3> loadPointsFromFile(const std::string& filepath);

    // Point on the segment p1 -> p2, u in [0, 1] (clamped).
    // alpha: 0 = uniform, 0.5 = centripetal, 1 = chordal.
    static glm::vec3 evalCatmullRom(
        const glm::vec3& p0, const glm::vec3& p1,
        const glm::vec3& p2, const glm::vec3& p3,
        float u, float alpha);

    // Builds an open (non-looping) extrusion through all control points.
    // Throws std::invalid_argument on bad parameters or degenerate input.
    static ExtrudedMesh buildExtrudedMesh(
        const std::vector<glm::vec3>& controlPoints,
        const ExtrusionParams& params);
};

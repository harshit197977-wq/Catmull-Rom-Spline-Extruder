#pragma once
#include <glm/glm.hpp>
#include <cstdint>
#include <vector>

struct Vertex {
    glm::vec3 pos{0.0f};
    glm::vec3 normal{0.0f, 0.0f, 1.0f};
    glm::vec2 uv{0.0f};
};

enum class SplineType : int {
    Uniform = 0,     // alpha = 0.0
    Centripetal = 1, // alpha = 0.5 (default: no loops/cusps)
    Chordal = 2      // alpha = 1.0
};

struct ExtrusionParams {
    float width = 0.6f;
    float thickness = 0.0f;          // 0.0 = 2D flat ribbon; >0 = 3D watertight prism
    int samplesPerSegment = 24;
    SplineType type = SplineType::Centripetal;
    float uvRepeatScale = 1.0f;
    float miterLimit = 2.5f;         // Prevents corner pinching on sharp bends
};

struct ExtrudedMesh {
    std::vector<Vertex> vertices;
    std::vector<uint32_t> indices;
    std::vector<glm::vec3> centerline;
    glm::vec3 bboxMin{0.0f};
    glm::vec3 bboxMax{0.0f};
    float totalArcLength = 0.0f;
};

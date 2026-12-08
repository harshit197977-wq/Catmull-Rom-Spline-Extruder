#include "SplineEngine.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <fstream>
#include <limits>
#include <locale>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

#include <glm/glm.hpp>

namespace {

constexpr float kEpsilon = 1e-6f;
const glm::vec3 kUp{0.0f, 0.0f, 1.0f};

bool isFinite(const glm::vec3& v) {
    return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z);
}

float alphaFor(SplineType type) {
    switch (type) {
        case SplineType::Uniform:     return 0.0f;
        case SplineType::Centripetal: return 0.5f;
        case SplineType::Chordal:     return 1.0f;
    }
    throw std::invalid_argument("SplineEngine: unknown SplineType");
}

void validate(const ExtrusionParams& p) {
    if (!std::isfinite(p.width) || p.width <= 0.0f)
        throw std::invalid_argument("SplineEngine: width must be > 0");
    if (!std::isfinite(p.thickness) || p.thickness < 0.0f)
        throw std::invalid_argument("SplineEngine: thickness must be >= 0");
    if (p.samplesPerSegment < 1)
        throw std::invalid_argument("SplineEngine: samplesPerSegment must be >= 1");
    if (!std::isfinite(p.uvRepeatScale))
        throw std::invalid_argument("SplineEngine: uvRepeatScale must be finite");
    if (!std::isfinite(p.miterLimit) || p.miterLimit < 1.0f)
        throw std::invalid_argument("SplineEngine: miterLimit must be >= 1");
}

// Appends p unless it (nearly) repeats the previous point.
void pushDistinct(std::vector<glm::vec3>& out, const glm::vec3& p) {
    if (out.empty() || glm::distance(out.back(), p) > kEpsilon) out.push_back(p);
}

std::vector<glm::vec3> sampleCenterline(const std::vector<glm::vec3>& pts,
                                        int samples, float alpha) {
    const std::size_t n = pts.size();
    // Reflected phantom points let the curve reach both end control points.
    const glm::vec3 head = 2.0f * pts[0] - pts[1];
    const glm::vec3 tail = 2.0f * pts[n - 1] - pts[n - 2];

    std::vector<glm::vec3> line;
    line.reserve((n - 1) * static_cast<std::size_t>(samples) + 1);
    for (std::size_t i = 0; i + 1 < n; ++i) {
        const glm::vec3& p0 = (i == 0) ? head : pts[i - 1];
        const glm::vec3& p3 = (i + 2 < n) ? pts[i + 2] : tail;
        for (int j = 0; j < samples; ++j) {
            const float u = static_cast<float>(j) / static_cast<float>(samples);
            pushDistinct(line, SplineEngine::evalCatmullRom(
                                   p0, pts[i], pts[i + 1], p3, u, alpha));
        }
    }
    pushDistinct(line, pts.back());
    return line;
}

// Unit XY direction of every polyline segment. Vertical segments inherit a
// neighbour's heading so the cross-section never collapses.
std::vector<glm::vec3> planarDirections(const std::vector<glm::vec3>& line) {
    std::vector<glm::vec3> dirs(line.size() - 1, glm::vec3(0.0f));
    glm::vec3 last(0.0f);
    for (std::size_t i = 0; i < dirs.size(); ++i) {
        glm::vec3 d = line[i + 1] - line[i];
        d.z = 0.0f;
        const float len = glm::length(d);
        if (len > kEpsilon) last = d / len;
        dirs[i] = last;
    }
    for (std::size_t i = dirs.size(); i-- > 0;) {
        if (glm::dot(dirs[i], dirs[i]) > 0.0f) last = dirs[i];
        else dirs[i] = last;
    }
    if (glm::dot(last, last) == 0.0f)
        throw std::invalid_argument(
            "SplineEngine: path has no extent in the XY plane");
    return dirs;
}

struct CrossSections {
    std::vector<glm::vec3> left, right;        // base-height offset rails
    std::vector<glm::vec3> side;               // unit miter vector, points left
    std::vector<glm::vec3> up;                 // top-surface normal
    std::vector<float> arc;                    // cumulative centreline length
};

CrossSections buildSections(const std::vector<glm::vec3>& line,
                            const ExtrusionParams& params) {
    const std::size_t n = line.size();
    const std::vector<glm::vec3> dirs = planarDirections(line);
    const float halfWidth = 0.5f * params.width;

    CrossSections s;
    s.left.resize(n);
    s.right.resize(n);
    s.side.resize(n);
    s.up.resize(n);
    s.arc.resize(n, 0.0f);

    for (std::size_t i = 0; i < n; ++i) {
        const glm::vec3& dIn = dirs[i == 0 ? 0 : i - 1];
        const glm::vec3& dOut = dirs[i + 1 < n ? i : n - 2];
        const glm::vec3 nIn = glm::cross(kUp, dIn);
        const glm::vec3 nOut = glm::cross(kUp, dOut);

        glm::vec3 miter = nIn + nOut;
        float scale = 1.0f;
        const float len = glm::length(miter);
        if (len > 1e-4f) {
            miter /= len;
            const float cosHalf = glm::dot(miter, nIn);
            scale = std::min(1.0f / std::max(cosHalf, kEpsilon), params.miterLimit);
        } else {
            miter = nIn;  // exact reversal: no meaningful miter
        }

        s.side[i] = miter;
        s.left[i] = line[i] + miter * (halfWidth * scale);
        s.right[i] = line[i] - miter * (halfWidth * scale);

        const glm::vec3 tangent =
            line[std::min(i + 1, n - 1)] - line[i == 0 ? 0 : i - 1];
        const glm::vec3 up = glm::cross(tangent, miter);
        const float upLen = glm::length(up);
        s.up[i] = (upLen > kEpsilon && up.z > 0.0f) ? up / upLen : kUp;

        if (i > 0) s.arc[i] = s.arc[i - 1] + glm::distance(line[i - 1], line[i]);
    }

    // Where the turn radius is below half the width, the inner rail runs
    // backwards and folds over. Pin it in place until it advances again.
    for (std::vector<glm::vec3>* rail : {&s.left, &s.right}) {
        for (std::size_t i = 1; i < n; ++i) {
            if (glm::dot((*rail)[i] - (*rail)[i - 1], dirs[i - 1]) <= 0.0f)
                (*rail)[i] = (*rail)[i - 1];
        }
    }
    return s;
}

// Drops triangles collapsed by rail pinning (their positions are bit-identical).
void addTriangle(ExtrudedMesh& mesh, std::uint32_t a, std::uint32_t b,
                 std::uint32_t c) {
    const glm::vec3& pa = mesh.vertices[a].pos;
    const glm::vec3& pb = mesh.vertices[b].pos;
    const glm::vec3& pc = mesh.vertices[c].pos;
    if (pa == pb || pb == pc || pa == pc) return;
    mesh.indices.insert(mesh.indices.end(), {a, b, c});
}

// Quad strip between rails a and b; the face normal is (along) x (b - a).
void addStrip(ExtrudedMesh& mesh,
              const std::vector<glm::vec3>& a, const std::vector<glm::vec3>& b,
              const std::vector<glm::vec3>& normals,
              const std::vector<float>& arc, float uvScale,
              float va, float vb) {
    const auto base = static_cast<std::uint32_t>(mesh.vertices.size());
    for (std::size_t i = 0; i < a.size(); ++i) {
        const float u = arc[i] * uvScale;
        mesh.vertices.push_back({a[i], normals[i], {u, va}});
        mesh.vertices.push_back({b[i], normals[i], {u, vb}});
    }
    for (std::size_t i = 0; i + 1 < a.size(); ++i) {
        const auto a0 = base + static_cast<std::uint32_t>(2 * i);
        const std::uint32_t b0 = a0 + 1, a1 = a0 + 2, b1 = a0 + 3;
        // Pinned rails can fold one half of a quad over; the other diagonal
        // is then usually valid.
        const glm::vec3 face = normals[i] + normals[i + 1];
        const auto folded = [&](std::uint32_t p, std::uint32_t q, std::uint32_t r) {
            const glm::vec3& o = mesh.vertices[p].pos;
            return glm::dot(glm::cross(mesh.vertices[q].pos - o,
                                       mesh.vertices[r].pos - o), face) < 0.0f;
        };
        if (folded(a0, a1, b1) || folded(a0, b1, b0)) {
            addTriangle(mesh, a0, a1, b0);
            addTriangle(mesh, a1, b1, b0);
        } else {
            addTriangle(mesh, a0, a1, b1);
            addTriangle(mesh, a0, b1, b0);
        }
    }
}

// Corners are CCW seen from outside, starting bottom-left in texture space.
void addCap(ExtrudedMesh& mesh, const glm::vec3 (&corners)[4],
            const glm::vec3& normal) {
    const glm::vec2 uvs[4] = {{0.0f, 0.0f}, {1.0f, 0.0f},
                              {1.0f, 1.0f}, {0.0f, 1.0f}};
    const auto base = static_cast<std::uint32_t>(mesh.vertices.size());
    for (int k = 0; k < 4; ++k)
        mesh.vertices.push_back({corners[k], normal, uvs[k]});
    addTriangle(mesh, base, base + 1, base + 2);
    addTriangle(mesh, base, base + 2, base + 3);
}

// Smooth outward wall normals taken from the (mitred) rail itself.
std::vector<glm::vec3> wallNormals(const std::vector<glm::vec3>& rail,
                                   const std::vector<glm::vec3>& side,
                                   float sign) {
    std::vector<glm::vec3> out(rail.size());
    for (std::size_t i = 0; i < rail.size(); ++i) {
        glm::vec3 t = rail[std::min(i + 1, rail.size() - 1)] -
                      rail[i == 0 ? 0 : i - 1];
        t.z = 0.0f;
        const float len = glm::length(t);
        out[i] = sign * (len > kEpsilon ? glm::cross(kUp, t / len) : side[i]);
    }
    return out;
}

}  // namespace

std::vector<glm::vec3> SplineEngine::loadPointsFromFile(const std::string& filepath) {
    std::ifstream file(filepath);
    if (!file)
        throw std::runtime_error("SplineEngine: cannot open '" + filepath + "'");

    std::vector<glm::vec3> points;
    std::string line;
    std::size_t lineNo = 0;
    while (std::getline(file, line)) {
        ++lineNo;
        // Windows editors often prepend a UTF-8 BOM.
        if (lineNo == 1 && line.compare(0, 3, "\xEF\xBB\xBF") == 0) line.erase(0, 3);
        line = line.substr(0, line.find('#'));
        if (line.find_first_not_of(" \t\r") == std::string::npos) continue;

        const auto fail = [&]() {
            return std::runtime_error("SplineEngine: bad point at " + filepath +
                                      ":" + std::to_string(lineNo));
        };

        std::replace(line.begin(), line.end(), ',', ' ');
        std::replace(line.begin(), line.end(), ';', ' ');
        std::istringstream in(line);
        in.imbue(std::locale::classic());  // '.' is always the decimal point

        std::vector<float> values;
        std::string token;
        while (in >> token) {
            std::istringstream number(token);
            number.imbue(std::locale::classic());
            float value = 0.0f;
            if (!(number >> value) ||
                number.peek() != std::char_traits<char>::eof() ||
                !std::isfinite(value))
                throw fail();
            values.push_back(value);
        }
        if (values.size() < 2 || values.size() > 3) throw fail();
        points.emplace_back(values[0], values[1],
                            values.size() == 3 ? values[2] : 0.0f);
    }
    if (file.bad())
        throw std::runtime_error("SplineEngine: read error in '" + filepath + "'");
    if (points.empty())
        throw std::runtime_error("SplineEngine: no points in '" + filepath + "'");
    return points;
}

glm::vec3 SplineEngine::evalCatmullRom(
    const glm::vec3& p0, const glm::vec3& p1,
    const glm::vec3& p2, const glm::vec3& p3,
    float u, float alpha) {
    const glm::dvec3 a(p0), b(p1), c(p2), d(p3);
    const double t = std::clamp(static_cast<double>(u), 0.0, 1.0);
    const double exponent = static_cast<double>(alpha);

    const auto knot = [exponent](const glm::dvec3& x, const glm::dvec3& y) {
        return std::pow(glm::length(y - x), exponent);
    };
    double dt0 = knot(a, b);
    const double dt1 = knot(b, c);
    double dt2 = knot(c, d);

    if (dt1 < 1e-9) return p1;  // zero-length segment
    if (dt0 < 1e-9) dt0 = dt1;  // repeated neighbours: avoid divide-by-zero
    if (dt2 < 1e-9) dt2 = dt1;

    // Non-uniform Catmull-Rom in Hermite form (equivalent to Barry-Goldman).
    const glm::dvec3 m1 =
        ((b - a) / dt0 - (c - a) / (dt0 + dt1) + (c - b) / dt1) * dt1;
    const glm::dvec3 m2 =
        ((c - b) / dt1 - (d - b) / (dt1 + dt2) + (d - c) / dt2) * dt1;

    const double t2 = t * t, t3 = t2 * t;
    return glm::vec3((2 * t3 - 3 * t2 + 1) * b + (t3 - 2 * t2 + t) * m1 +
                     (-2 * t3 + 3 * t2) * c + (t3 - t2) * m2);
}

ExtrudedMesh SplineEngine::buildExtrudedMesh(
    const std::vector<glm::vec3>& controlPoints,
    const ExtrusionParams& params) {
    validate(params);
    const float alpha = alphaFor(params.type);

    std::vector<glm::vec3> points;
    for (const glm::vec3& p : controlPoints) {
        if (!isFinite(p))
            throw std::invalid_argument("SplineEngine: non-finite control point");
        pushDistinct(points, p);
    }
    if (points.size() < 2)
        throw std::invalid_argument(
            "SplineEngine: need at least 2 distinct control points");

    // Worst case is 8 vertices per sample plus 8 cap vertices.
    const std::uint64_t maxSamples =
        (std::numeric_limits<std::uint32_t>::max() - 8u) / 8u;
    if (static_cast<std::uint64_t>(points.size() - 1) >
        (maxSamples - 1) / static_cast<std::uint64_t>(params.samplesPerSegment))
        throw std::invalid_argument("SplineEngine: mesh exceeds 32-bit indices");

    ExtrudedMesh mesh;
    mesh.centerline = sampleCenterline(points, params.samplesPerSegment, alpha);
    if (mesh.centerline.size() < 2)
        throw std::invalid_argument("SplineEngine: degenerate spline");

    const CrossSections s = buildSections(mesh.centerline, params);
    mesh.totalArcLength = s.arc.back();
    const float uv = params.uvRepeatScale;

    if (params.thickness == 0.0f) {
        addStrip(mesh, s.right, s.left, s.up, s.arc, uv, 0.0f, 1.0f);
    } else {
        const glm::vec3 lift = kUp * params.thickness;
        std::vector<glm::vec3> topLeft = s.left, topRight = s.right;
        for (glm::vec3& p : topLeft) p += lift;
        for (glm::vec3& p : topRight) p += lift;
        std::vector<glm::vec3> down = s.up;
        for (glm::vec3& v : down) v = -v;

        addStrip(mesh, topRight, topLeft, s.up, s.arc, uv, 0.0f, 1.0f);
        addStrip(mesh, s.left, s.right, down, s.arc, uv, 1.0f, 0.0f);
        addStrip(mesh, topLeft, s.left, wallNormals(s.left, s.side, 1.0f),
                 s.arc, uv, 1.0f, 0.0f);
        addStrip(mesh, s.right, topRight, wallNormals(s.right, s.side, -1.0f),
                 s.arc, uv, 0.0f, 1.0f);

        const std::size_t e = mesh.centerline.size() - 1;
        const glm::vec3 startForward = glm::cross(s.side[0], kUp);
        const glm::vec3 endForward = glm::cross(s.side[e], kUp);
        addCap(mesh, {s.left[0], s.right[0], topRight[0], topLeft[0]},
               -startForward);
        addCap(mesh, {s.right[e], s.left[e], topLeft[e], topRight[e]},
               endForward);
    }

    mesh.bboxMin = mesh.bboxMax = mesh.vertices.front().pos;
    for (const Vertex& v : mesh.vertices) {
        mesh.bboxMin = glm::min(mesh.bboxMin, v.pos);
        mesh.bboxMax = glm::max(mesh.bboxMax, v.pos);
    }
    return mesh;
}

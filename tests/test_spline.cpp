// Headless unit tests for SplineEngine. No test framework, no OpenGL/GLFW.
// Exit code 0 = all checks passed.

#include "SplineEngine.hpp"

#include <glm/glm.hpp>

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <limits>
#include <map>
#include <stdexcept>
#include <string>
#include <system_error>
#include <utility>
#include <vector>

namespace fs = std::filesystem;

namespace {

int g_checks = 0;
int g_failures = 0;

void check(bool ok, const char* expr, int line) {
    ++g_checks;
    if (!ok) {
        ++g_failures;
        std::printf("  FAIL line %d: %s\n", line, expr);
    }
}

#define CHECK(cond) check(static_cast<bool>(cond), #cond, __LINE__)

#define CHECK_THROWS(expr, Type)                                   \
    do {                                                           \
        bool caught_ = false;                                      \
        try {                                                      \
            static_cast<void>(expr);                               \
        } catch (const Type&) {                                    \
            caught_ = true;                                        \
        } catch (...) {                                            \
        }                                                          \
        check(caught_, "throws " #Type ": " #expr, __LINE__);      \
    } while (false)

bool near(float a, float b, float eps = 1e-4f) { return std::fabs(a - b) <= eps; }
bool near(const glm::vec3& a, const glm::vec3& b, float eps = 1e-4f) {
    return glm::distance(a, b) <= eps;
}

// Unique scratch directory, removed on scope exit.
class TempDir {
public:
    TempDir() {
        const auto stamp =
            std::chrono::high_resolution_clock::now().time_since_epoch().count();
        for (int i = 0; i < 100; ++i) {
            path_ = fs::temp_directory_path() /
                    ("spline_tests_" + std::to_string(stamp) + "_" + std::to_string(i));
            if (fs::create_directory(path_)) return;
        }
        throw std::runtime_error("cannot create temporary directory");
    }
    ~TempDir() {
        std::error_code ec;
        fs::remove_all(path_, ec);
    }
    TempDir(const TempDir&) = delete;
    TempDir& operator=(const TempDir&) = delete;

    // Binary mode so CR/LF and BOM bytes reach disk exactly as written.
    std::string write(const std::string& name, const std::string& content) const {
        const fs::path file = path_ / name;
        std::ofstream out(file, std::ios::binary);
        out << content;
        if (!out) throw std::runtime_error("cannot write temporary file");
        return file.string();
    }
    std::string missing() const { return (path_ / "does_not_exist.txt").string(); }

private:
    fs::path path_;
};

const std::vector<glm::vec3> kAssignment = {
    {0, 0, 0}, {1, 1, 0}, {2, 3, 0}, {5, 1, 0}, {7, 8, 0}};

const SplineType kTypes[] = {SplineType::Uniform, SplineType::Centripetal,
                             SplineType::Chordal};

ExtrusionParams makeParams(float width = 0.6f, float thickness = 0.0f,
                           SplineType type = SplineType::Centripetal) {
    ExtrusionParams p;
    p.width = width;
    p.thickness = thickness;
    p.type = type;
    return p;
}

bool samePoints(const std::vector<glm::vec3>& a, const std::vector<glm::vec3>& b) {
    if (a.size() != b.size()) return false;
    for (std::size_t i = 0; i < a.size(); ++i)
        if (!near(a[i], b[i])) return false;
    return true;
}

bool indicesValid(const ExtrudedMesh& m) {
    if (m.indices.empty() || m.indices.size() % 3 != 0) return false;
    return std::all_of(m.indices.begin(), m.indices.end(),
                       [&](std::uint32_t i) { return i < m.vertices.size(); });
}

// Unnormalised face normal; its length is twice the triangle area.
glm::vec3 faceCross(const ExtrudedMesh& m, std::size_t first) {
    const glm::vec3 a = m.vertices[m.indices[first]].pos;
    const glm::vec3 b = m.vertices[m.indices[first + 1]].pos;
    const glm::vec3 c = m.vertices[m.indices[first + 2]].pos;
    return glm::cross(b - a, c - a);
}

// Welds by quantised position, then requires every directed edge a->b to be
// matched by exactly as many b->a edges.
bool isWatertight(const ExtrudedMesh& m) {
    using Key = std::array<long long, 3>;
    const auto key = [](const glm::vec3& p) {
        return Key{std::llround(p.x * 1e5), std::llround(p.y * 1e5),
                   std::llround(p.z * 1e5)};
    };
    std::map<std::pair<Key, Key>, int> balance;
    for (std::size_t i = 0; i + 2 < m.indices.size(); i += 3) {
        for (std::size_t e = 0; e < 3; ++e) {
            const Key a = key(m.vertices[m.indices[i + e]].pos);
            const Key b = key(m.vertices[m.indices[i + (e + 1) % 3]].pos);
            if (a == b) return false;  // collapsed edge
            if (a < b) ++balance[{a, b}];
            else --balance[{b, a}];
        }
    }
    return !balance.empty() &&
           std::all_of(balance.begin(), balance.end(),
                       [](const auto& kv) { return kv.second == 0; });
}

double signedVolume(const ExtrudedMesh& m) {
    double v = 0.0;
    for (std::size_t i = 0; i + 2 < m.indices.size(); i += 3) {
        const glm::dvec3 a(m.vertices[m.indices[i]].pos);
        const glm::dvec3 b(m.vertices[m.indices[i + 1]].pos);
        const glm::dvec3 c(m.vertices[m.indices[i + 2]].pos);
        v += glm::dot(a, glm::cross(b, c)) / 6.0;
    }
    return v;
}

// ---------------------------------------------------------------------------

void testParsing(const TempDir& tmp) {
    const auto load = SplineEngine::loadPointsFromFile;

    CHECK(samePoints(load(tmp.write("Assignment Points.txt",
                                    "0,0\n1,1\n2,3\n5,1\n7,8\n")),
                     kAssignment));
    CHECK(samePoints(load(tmp.write("crlf_bom.txt",
                                    "\xEF\xBB\xBF" "0,0\r\n1,1\r\n2,3\r\n5,1\r\n7,8\r\n")),
                     kAssignment));
    CHECK(samePoints(load(tmp.write("mixed.txt",
                                    "# header comment\n\n  0 0\n1;1\n\t2 , 3   # trailing\n"
                                    "   \r\n5\t1\n7 ; 8")),  // no final newline
                     kAssignment));

    const std::vector<glm::vec3> xyz = {{0, 0, 1}, {-1.5f, 2.25f, -3}, {1000, 0, 0.5f}};
    CHECK(samePoints(load(tmp.write("xyz.txt",
                                    "0,0,1\n-1.5; 2.25; -3\n1e3 0 .5\n")),
                     xyz));
}

void testFileErrors(const TempDir& tmp) {
    const auto load = SplineEngine::loadPointsFromFile;

    CHECK_THROWS(load(tmp.missing()), std::runtime_error);
    CHECK_THROWS(load(tmp.write("empty.txt", "")), std::runtime_error);
    CHECK_THROWS(load(tmp.write("comments.txt", "# nothing\n\n   \n")), std::runtime_error);

    const char* bad[] = {"1\n", "1,2,3,4\n", "a,b\n", "1.0x,2\n",
                         "nan,1\n", "inf,1\n", "0,0\n1,\n"};
    for (const char* content : bad)
        CHECK_THROWS(load(tmp.write("bad.txt", content)), std::runtime_error);
}

void testParameterErrors() {
    const auto build = SplineEngine::buildExtrudedMesh;
    const ExtrusionParams ok = makeParams();

    CHECK_THROWS(build({}, ok), std::invalid_argument);
    CHECK_THROWS(build({{1, 1, 0}}, ok), std::invalid_argument);
    CHECK_THROWS(build({{1, 1, 0}, {1, 1, 0}, {1, 1, 0}}, ok), std::invalid_argument);

    const float nan = std::numeric_limits<float>::quiet_NaN();
    CHECK_THROWS(build({{0, 0, 0}, {nan, 1, 0}}, ok), std::invalid_argument);

    for (float w : {0.0f, -1.0f, nan})
        CHECK_THROWS(build(kAssignment, makeParams(w)), std::invalid_argument);
    CHECK_THROWS(build(kAssignment, makeParams(0.6f, -0.1f)), std::invalid_argument);

    ExtrusionParams p = ok;
    p.samplesPerSegment = 0;
    CHECK_THROWS(build(kAssignment, p), std::invalid_argument);

    p = ok;
    p.miterLimit = 0.99f;
    CHECK_THROWS(build(kAssignment, p), std::invalid_argument);
}

void testInterpolation() {
    const float alphas[] = {0.0f, 0.5f, 1.0f};
    for (float alpha : alphas) {
        const auto& p = kAssignment;
        for (std::size_t i = 1; i + 2 < p.size(); ++i) {
            CHECK(near(SplineEngine::evalCatmullRom(p[i - 1], p[i], p[i + 1], p[i + 2],
                                                    0.0f, alpha), p[i]));
            CHECK(near(SplineEngine::evalCatmullRom(p[i - 1], p[i], p[i + 1], p[i + 2],
                                                    1.0f, alpha), p[i + 1]));
        }
    }

    // Through the full pipeline, including both end points (phantom neighbours).
    for (SplineType type : kTypes) {
        const ExtrusionParams params = makeParams(0.6f, 0.0f, type);
        const ExtrudedMesh m = SplineEngine::buildExtrudedMesh(kAssignment, params);
        const auto s = static_cast<std::size_t>(params.samplesPerSegment);
        CHECK(m.centerline.size() == (kAssignment.size() - 1) * s + 1);
        if (m.centerline.size() != (kAssignment.size() - 1) * s + 1) continue;
        for (std::size_t i = 0; i < kAssignment.size(); ++i)
            CHECK(near(m.centerline[i * s], kAssignment[i]));
    }
}

void testArcLengthAndUV() {
    for (SplineType type : kTypes) {
        ExtrusionParams params = makeParams(0.6f, 0.0f, type);
        params.uvRepeatScale = 1.75f;
        const ExtrudedMesh m = SplineEngine::buildExtrudedMesh(kAssignment, params);

        // Flat ribbon layout: one (right, left) vertex pair per centreline sample.
        CHECK(m.vertices.size() == 2 * m.centerline.size());
        if (m.vertices.size() != 2 * m.centerline.size()) continue;

        float arc = 0.0f;
        bool monotonic = true, uMatches = true, vMatches = true;
        for (std::size_t i = 0; i < m.centerline.size(); ++i) {
            if (i > 0) {
                arc += glm::distance(m.centerline[i - 1], m.centerline[i]);
                monotonic = monotonic && m.vertices[2 * i].uv.x > m.vertices[2 * i - 2].uv.x;
            }
            const Vertex& right = m.vertices[2 * i];
            const Vertex& left = m.vertices[2 * i + 1];
            uMatches = uMatches && near(right.uv.x, arc * params.uvRepeatScale) &&
                       near(left.uv.x, right.uv.x);
            vMatches = vMatches && right.uv.y == 0.0f && left.uv.y == 1.0f;
        }
        CHECK(monotonic);
        CHECK(uMatches);
        CHECK(vMatches);
        CHECK(near(m.totalArcLength, arc));
    }

    const ExtrudedMesh line =
        SplineEngine::buildExtrudedMesh({{0, 0, 0}, {3, 4, 0}}, makeParams());
    CHECK(near(line.totalArcLength, 5.0f));
}

// Widths are limited to <= 1.0 here: on wider ribbons the assignment path has
// bends tighter than half the width, where rails are pinned and fold.
void testFlatRibbon() {
    for (SplineType type : kTypes) {
        for (float width : {0.05f, 0.6f, 1.0f}) {
            const ExtrudedMesh m = SplineEngine::buildExtrudedMesh(
                kAssignment, makeParams(width, 0.0f, type));
            CHECK(indicesValid(m));
            if (!indicesValid(m)) continue;

            bool frontFacing = true;
            for (std::size_t i = 0; i < m.indices.size(); i += 3) {
                const glm::vec3 n = faceCross(m, i);
                frontFacing = frontFacing && n.z > 0.0f && glm::length(n) > 1e-9f;
            }
            CHECK(frontFacing);

            bool normalsUp = true;
            for (const Vertex& v : m.vertices)
                normalsUp = normalsUp && near(v.normal, {0, 0, 1});
            CHECK(normalsUp);
        }
    }
}

void testPrism() {
    for (SplineType type : kTypes) {
        for (float width : {0.05f, 0.6f, 1.0f}) {
            const ExtrudedMesh m = SplineEngine::buildExtrudedMesh(
                kAssignment, makeParams(width, 0.5f, type));
            CHECK(indicesValid(m));
            if (!indicesValid(m)) continue;
            CHECK(isWatertight(m));
            CHECK(signedVolume(m) > 0.0);  // consistently outward winding

            bool unit = true;
            for (const Vertex& v : m.vertices)
                unit = unit && near(glm::length(v.normal), 1.0f);
            CHECK(unit);

            // Each face winds the same way as its shading normals point.
            bool outward = true;
            for (std::size_t i = 0; i < m.indices.size(); i += 3) {
                const glm::vec3 shading = m.vertices[m.indices[i]].normal +
                                          m.vertices[m.indices[i + 1]].normal +
                                          m.vertices[m.indices[i + 2]].normal;
                outward = outward && glm::dot(faceCross(m, i), shading) > 0.0f;
            }
            CHECK(outward);
        }
    }

    // Straight box: volume = length * width * thickness.
    const ExtrudedMesh box =
        SplineEngine::buildExtrudedMesh({{0, 0, 0}, {3, 0, 0}}, makeParams(2.0f, 0.5f));
    CHECK(isWatertight(box));
    CHECK(std::fabs(signedVolume(box) - 3.0) < 1e-4);

    // Rail pinning must not open the mesh at the widest setting.
    CHECK(isWatertight(
        SplineEngine::buildExtrudedMesh(kAssignment, makeParams(5.0f, 0.5f))));
}

void testBoundingBox() {
    for (float thickness : {0.0f, 0.75f}) {
        for (float width : {0.05f, 0.6f, 5.0f}) {
            const ExtrudedMesh m = SplineEngine::buildExtrudedMesh(
                kAssignment, makeParams(width, thickness));
            glm::vec3 lo(std::numeric_limits<float>::max());
            glm::vec3 hi(std::numeric_limits<float>::lowest());
            for (const Vertex& v : m.vertices) {
                lo = glm::min(lo, v.pos);
                hi = glm::max(hi, v.pos);
            }
            // Contains every vertex and is tight.
            CHECK(near(m.bboxMin, lo));
            CHECK(near(m.bboxMax, hi));
            CHECK(near(m.bboxMax.z - m.bboxMin.z, thickness));
        }
    }
}

void testDegenerateInputs() {
    const std::vector<std::vector<glm::vec3>> inputs = {
        {{0, 0, 0}, {1, 0, 0}},                                    // two points
        {{0, 0, 0}, {1, 0, 0}, {5, 0, 0}},                         // collinear
        {{0, 0, 0}, {0, 0, 0}, {1, 1, 0}, {1, 1, 0}, {2, 0, 0}},   // duplicates
        {{0, 0, 0}, {2, 0, 0}, {1, 0, 0}},                         // reversal
    };
    for (const auto& pts : inputs) {
        for (float thickness : {0.0f, 0.5f}) {
            const ExtrudedMesh m =
                SplineEngine::buildExtrudedMesh(pts, makeParams(0.6f, thickness));
            CHECK(indicesValid(m));
            bool finite = true;
            for (const Vertex& v : m.vertices)
                for (int k = 0; k < 3; ++k)
                    finite = finite && std::isfinite(v.pos[k]) && std::isfinite(v.normal[k]);
            CHECK(finite);
        }
    }
    // A purely vertical path has no ground-plane heading.
    CHECK_THROWS(SplineEngine::buildExtrudedMesh({{0, 0, 0}, {0, 0, 5}}, makeParams()),
                 std::invalid_argument);
}

}  // namespace

int main() {
    try {
        const TempDir tmp;
        testParsing(tmp);
        testFileErrors(tmp);
        testParameterErrors();
        testInterpolation();
        testArcLengthAndUV();
        testFlatRibbon();
        testPrism();
        testBoundingBox();
        testDegenerateInputs();
    } catch (const std::exception& e) {
        std::printf("Unexpected exception: %s\n", e.what());
        return 1;
    }
    std::printf("%d checks, %d failures\n", g_checks, g_failures);
    return g_failures == 0 ? 0 : 1;
}

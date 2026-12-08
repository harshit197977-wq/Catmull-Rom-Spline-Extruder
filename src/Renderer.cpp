#include "Renderer.hpp"

#if defined(__GNUC__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wpedantic"
#pragma GCC diagnostic ignored "-Wmissing-field-initializers"
#pragma GCC diagnostic ignored "-Wunused-function"
#pragma GCC diagnostic ignored "-Wunused-parameter"
#pragma GCC diagnostic ignored "-Wsign-compare"
#endif

#define STB_IMAGE_IMPLEMENTATION
#define STBI_ONLY_PNG
#define STBI_ONLY_JPEG
#include <stb_image.h>

#define STB_IMAGE_WRITE_IMPLEMENTATION
#include <stb_image_write.h>

#if defined(__GNUC__)
#pragma GCC diagnostic pop
#endif

#include <glm/gtc/type_ptr.hpp>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <stdexcept>
#include <type_traits>
#include <utility>

static_assert(std::is_standard_layout<Vertex>::value, "Vertex must be standard layout");
static_assert(sizeof(glm::vec3) == 3 * sizeof(float), "glm::vec3 must be tightly packed");

namespace {

const char* const kMeshVertexShader = R"GLSL(#version 330 core
layout(location = 0) in vec3 aPos;
layout(location = 1) in vec3 aNormal;
layout(location = 2) in vec2 aUV;

uniform mat4 uMVP;

out vec3 vWorldPos;
out vec3 vNormal;
out vec2 vUV;

void main() {
    // Mesh vertices are already in world space.
    vWorldPos = aPos;
    vNormal = aNormal;
    vUV = aUV;
    gl_Position = uMVP * vec4(aPos, 1.0);
}
)GLSL";

const char* const kMeshFragmentShader = R"GLSL(#version 330 core
in vec3 vWorldPos;
in vec3 vNormal;
in vec2 vUV;

uniform sampler2D uTexture;
uniform int uEnableLighting;
uniform vec3 uLightDir;   // direction from the surface toward the light
uniform vec3 uViewPos;

out vec4 FragColor;

void main() {
    vec4 texel = texture(uTexture, vUV);
    if (texel.a < 0.01) {
        discard;
    }

    if (uEnableLighting == 0) {
        FragColor = texel;
        return;
    }

    vec3 N = normalize(vNormal);
    vec3 L = normalize(uLightDir);
    vec3 V = normalize(uViewPos - vWorldPos);
    vec3 H = normalize(L + V);

    float ambient = 0.32;
    float NdotL = max(dot(N, L), 0.0);
    float diffuse = 0.68 * NdotL;
    float specular = NdotL > 0.0 ? 0.15 * pow(max(dot(N, H), 0.0), 48.0) : 0.0;

    FragColor = vec4(texel.rgb * (ambient + diffuse) + vec3(specular), texel.a);
}
)GLSL";

const char* const kOverlayVertexShader = R"GLSL(#version 330 core
layout(location = 0) in vec3 aPos;

uniform mat4 uMVP;
uniform float uPointSize;

void main() {
    gl_Position = uMVP * vec4(aPos, 1.0);
    gl_PointSize = uPointSize;
}
)GLSL";

const char* const kOverlayFragmentShader = R"GLSL(#version 330 core
uniform vec4 uColor;

out vec4 FragColor;

void main() {
    FragColor = uColor;
}
)GLSL";

GLuint compileStage(GLenum type, const char* source) {
    const std::string stage = (type == GL_VERTEX_SHADER) ? "Vertex" : "Fragment";

    const GLuint shader = glCreateShader(type);
    if (shader == 0) {
        throw std::runtime_error(stage + " shader creation failed");
    }

    glShaderSource(shader, 1, &source, nullptr);
    glCompileShader(shader);

    GLint status = 0;
    glGetShaderiv(shader, GL_COMPILE_STATUS, &status);
    if (status == 0) {
        char log[4096] = {};
        glGetShaderInfoLog(shader, static_cast<GLsizei>(sizeof(log)), nullptr, log);
        glDeleteShader(shader);
        throw std::runtime_error(stage + " shader compilation failed:\n" + log);
    }
    return shader;
}

GLsizei checkedCount(std::size_t count) {
    if (count > static_cast<std::size_t>(std::numeric_limits<GLsizei>::max())) {
        throw std::runtime_error("Geometry is too large for a single draw call");
    }
    return static_cast<GLsizei>(count);
}

void setupPositionStream(GLuint vao, GLuint vbo) {
    glBindVertexArray(vao);
    glBindBuffer(GL_ARRAY_BUFFER, vbo);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE,
                          static_cast<GLsizei>(sizeof(glm::vec3)), nullptr);
}

void uploadPositions(GLuint vbo, const std::vector<glm::vec3>& positions) {
    glBindBuffer(GL_ARRAY_BUFFER, vbo);
    glBufferData(GL_ARRAY_BUFFER,
                 static_cast<GLsizeiptr>(positions.size() * sizeof(glm::vec3)),
                 positions.data(), GL_DYNAMIC_DRAW);
}

void setCapability(GLenum capability, bool enabled) {
    if (enabled) {
        glEnable(capability);
    } else {
        glDisable(capability);
    }
}

} // namespace

// ---------------------------------------------------------------------------
// ShaderProgram
// ---------------------------------------------------------------------------

ShaderProgram::ShaderProgram(const char* vertexSource, const char* fragmentSource) {
    const GLuint vs = compileStage(GL_VERTEX_SHADER, vertexSource);
    GLuint fs = 0;
    try {
        fs = compileStage(GL_FRAGMENT_SHADER, fragmentSource);
    } catch (...) {
        glDeleteShader(vs);
        throw;
    }

    const GLuint program = glCreateProgram();
    if (program == 0) {
        glDeleteShader(vs);
        glDeleteShader(fs);
        throw std::runtime_error("Shader program creation failed");
    }

    glAttachShader(program, vs);
    glAttachShader(program, fs);
    glLinkProgram(program);

    // Flagged for deletion now; freed together with the program.
    glDeleteShader(vs);
    glDeleteShader(fs);

    GLint status = 0;
    glGetProgramiv(program, GL_LINK_STATUS, &status);
    if (status == 0) {
        char log[4096] = {};
        glGetProgramInfoLog(program, static_cast<GLsizei>(sizeof(log)), nullptr, log);
        glDeleteProgram(program);
        throw std::runtime_error(std::string("Shader program link failed:\n") + log);
    }

    program_ = program;
}

ShaderProgram::~ShaderProgram() {
    release();
}

ShaderProgram::ShaderProgram(ShaderProgram&& other) noexcept
    : program_(std::exchange(other.program_, 0u)) {}

ShaderProgram& ShaderProgram::operator=(ShaderProgram&& other) noexcept {
    if (this != &other) {
        release();
        program_ = std::exchange(other.program_, 0u);
    }
    return *this;
}

void ShaderProgram::release() noexcept {
    if (program_ != 0) {
        glDeleteProgram(program_);
        program_ = 0;
    }
}

void ShaderProgram::bind() const {
    glUseProgram(program_);
}

GLint ShaderProgram::location(const char* name) const {
    return glGetUniformLocation(program_, name);
}

void ShaderProgram::setMat4(const char* name, const glm::mat4& value) const {
    glUniformMatrix4fv(location(name), 1, GL_FALSE, glm::value_ptr(value));
}

void ShaderProgram::setInt(const char* name, int value) const {
    glUniform1i(location(name), value);
}

void ShaderProgram::setFloat(const char* name, float value) const {
    glUniform1f(location(name), value);
}

void ShaderProgram::setVec3(const char* name, const glm::vec3& value) const {
    glUniform3fv(location(name), 1, glm::value_ptr(value));
}

void ShaderProgram::setVec4(const char* name, const glm::vec4& value) const {
    glUniform4fv(location(name), 1, glm::value_ptr(value));
}

// ---------------------------------------------------------------------------
// Texture2D
// ---------------------------------------------------------------------------

Texture2D::Texture2D(const std::string& path) {
    loadFromFile(path);
}

Texture2D::~Texture2D() {
    release();
}

Texture2D::Texture2D(Texture2D&& other) noexcept
    : texture_(std::exchange(other.texture_, 0u)),
      width_(std::exchange(other.width_, 0)),
      height_(std::exchange(other.height_, 0)) {}

Texture2D& Texture2D::operator=(Texture2D&& other) noexcept {
    if (this != &other) {
        release();
        texture_ = std::exchange(other.texture_, 0u);
        width_ = std::exchange(other.width_, 0);
        height_ = std::exchange(other.height_, 0);
    }
    return *this;
}

void Texture2D::release() noexcept {
    if (texture_ != 0) {
        glDeleteTextures(1, &texture_);
        texture_ = 0;
    }
    width_ = 0;
    height_ = 0;
}

void Texture2D::loadFromFile(const std::string& path) {
    int w = 0;
    int h = 0;
    int channels = 0;

    stbi_set_flip_vertically_on_load(1);
    stbi_uc* pixels = stbi_load(path.c_str(), &w, &h, &channels, STBI_rgb_alpha);
    stbi_set_flip_vertically_on_load(0);

    if (pixels == nullptr) {
        const char* reason = stbi_failure_reason();
        throw std::runtime_error("Failed to load texture '" + path + "': " +
                                 (reason ? reason : "unknown error"));
    }

    GLint maxSize = 0;
    glGetIntegerv(GL_MAX_TEXTURE_SIZE, &maxSize);
    if (w > maxSize || h > maxSize) {
        stbi_image_free(pixels);
        throw std::runtime_error("Texture '" + path + "' exceeds GL_MAX_TEXTURE_SIZE");
    }

    GLint previousBinding = 0;
    GLint previousAlignment = 4;
    glGetIntegerv(GL_TEXTURE_BINDING_2D, &previousBinding);
    glGetIntegerv(GL_UNPACK_ALIGNMENT, &previousAlignment);

    GLuint newTexture = 0;
    glGenTextures(1, &newTexture);
    glBindTexture(GL_TEXTURE_2D, newTexture);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, pixels);
    stbi_image_free(pixels);

    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_REPEAT);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glGenerateMipmap(GL_TEXTURE_2D);

    glPixelStorei(GL_UNPACK_ALIGNMENT, previousAlignment);
    glBindTexture(GL_TEXTURE_2D, static_cast<GLuint>(previousBinding));

    release();
    texture_ = newTexture;
    width_ = w;
    height_ = h;
}

int Texture2D::width() const {
    return width_;
}

int Texture2D::height() const {
    return height_;
}

void Texture2D::bind(int unit) const {
    glActiveTexture(static_cast<GLenum>(GL_TEXTURE0 + unit));
    glBindTexture(GL_TEXTURE_2D, texture_);
}

// ---------------------------------------------------------------------------
// SplineRenderer
// ---------------------------------------------------------------------------

SplineRenderer::~SplineRenderer() {
    release();
}

SplineRenderer::SplineRenderer(SplineRenderer&& other) noexcept {
    swap(other);
}

SplineRenderer& SplineRenderer::operator=(SplineRenderer&& other) noexcept {
    if (this != &other) {
        release();
        swap(other);
    }
    return *this;
}

void SplineRenderer::swap(SplineRenderer& other) noexcept {
    std::swap(meshShader_, other.meshShader_);
    std::swap(overlayShader_, other.overlayShader_);
    std::swap(meshVao_, other.meshVao_);
    std::swap(meshVbo_, other.meshVbo_);
    std::swap(meshEbo_, other.meshEbo_);
    std::swap(lineVao_, other.lineVao_);
    std::swap(lineVbo_, other.lineVbo_);
    std::swap(pointVao_, other.pointVao_);
    std::swap(pointVbo_, other.pointVbo_);
    std::swap(indexCount_, other.indexCount_);
    std::swap(centerlineCount_, other.centerlineCount_);
    std::swap(controlPointCount_, other.controlPointCount_);
}

void SplineRenderer::release() noexcept {
    auto deleteVertexArray = [](GLuint& id) {
        if (id != 0) {
            glDeleteVertexArrays(1, &id);
            id = 0;
        }
    };
    auto deleteBuffer = [](GLuint& id) {
        if (id != 0) {
            glDeleteBuffers(1, &id);
            id = 0;
        }
    };

    deleteVertexArray(meshVao_);
    deleteVertexArray(lineVao_);
    deleteVertexArray(pointVao_);
    deleteBuffer(meshVbo_);
    deleteBuffer(meshEbo_);
    deleteBuffer(lineVbo_);
    deleteBuffer(pointVbo_);

    meshShader_ = ShaderProgram();
    overlayShader_ = ShaderProgram();

    indexCount_ = 0;
    centerlineCount_ = 0;
    controlPointCount_ = 0;
}

void SplineRenderer::init() {
    // Compile before touching existing state, so a failure leaves the object unchanged.
    ShaderProgram meshShader(kMeshVertexShader, kMeshFragmentShader);
    ShaderProgram overlayShader(kOverlayVertexShader, kOverlayFragmentShader);

    release();
    meshShader_ = std::move(meshShader);
    overlayShader_ = std::move(overlayShader);

    glGenVertexArrays(1, &meshVao_);
    glGenBuffers(1, &meshVbo_);
    glGenBuffers(1, &meshEbo_);
    glGenVertexArrays(1, &lineVao_);
    glGenBuffers(1, &lineVbo_);
    glGenVertexArrays(1, &pointVao_);
    glGenBuffers(1, &pointVbo_);

    const GLsizei stride = static_cast<GLsizei>(sizeof(Vertex));

    glBindVertexArray(meshVao_);
    glBindBuffer(GL_ARRAY_BUFFER, meshVbo_);
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, meshEbo_); // recorded in the VAO
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, stride,
                          reinterpret_cast<const void*>(offsetof(Vertex, pos)));
    glEnableVertexAttribArray(1);
    glVertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, stride,
                          reinterpret_cast<const void*>(offsetof(Vertex, normal)));
    glEnableVertexAttribArray(2);
    glVertexAttribPointer(2, 2, GL_FLOAT, GL_FALSE, stride,
                          reinterpret_cast<const void*>(offsetof(Vertex, uv)));

    setupPositionStream(lineVao_, lineVbo_);
    setupPositionStream(pointVao_, pointVbo_);

    glBindVertexArray(0);
    glBindBuffer(GL_ARRAY_BUFFER, 0);
}

void SplineRenderer::uploadMesh(const ExtrudedMesh& mesh,
                                const std::vector<glm::vec3>& controlPoints) {
    if (meshVao_ == 0) {
        throw std::runtime_error("SplineRenderer::uploadMesh called before init()");
    }
    if (mesh.indices.size() % 3 != 0) {
        throw std::runtime_error("Mesh index count is not a multiple of 3");
    }
    for (const std::uint32_t index : mesh.indices) {
        if (index >= mesh.vertices.size()) {
            throw std::runtime_error("Mesh index is out of range");
        }
    }

    const GLsizei indexCount = checkedCount(mesh.indices.size());
    const GLsizei centerlineCount = checkedCount(mesh.centerline.size());
    const GLsizei controlPointCount = checkedCount(controlPoints.size());

    glBindVertexArray(meshVao_);
    glBindBuffer(GL_ARRAY_BUFFER, meshVbo_);
    glBufferData(GL_ARRAY_BUFFER,
                 static_cast<GLsizeiptr>(mesh.vertices.size() * sizeof(Vertex)),
                 mesh.vertices.data(), GL_DYNAMIC_DRAW);
    glBufferData(GL_ELEMENT_ARRAY_BUFFER,
                 static_cast<GLsizeiptr>(mesh.indices.size() * sizeof(std::uint32_t)),
                 mesh.indices.data(), GL_DYNAMIC_DRAW);
    glBindVertexArray(0);

    uploadPositions(lineVbo_, mesh.centerline);
    uploadPositions(pointVbo_, controlPoints);
    glBindBuffer(GL_ARRAY_BUFFER, 0);

    indexCount_ = indexCount;
    centerlineCount_ = centerlineCount;
    controlPointCount_ = controlPointCount;
}

void SplineRenderer::render(const glm::mat4& view,
                            const glm::mat4& proj,
                            const glm::vec3& cameraPos,
                            const Texture2D& texture,
                            const RenderOptions& opts) const {
    if (meshVao_ == 0) {
        return;
    }

    const glm::mat4 mvp = proj * view;

    const bool depthWasEnabled = glIsEnabled(GL_DEPTH_TEST) == GL_TRUE;
    const bool blendWasEnabled = glIsEnabled(GL_BLEND) == GL_TRUE;
    GLint previousDepthFunc = GL_LESS;
    glGetIntegerv(GL_DEPTH_FUNC, &previousDepthFunc);

    setCapability(GL_DEPTH_TEST, true);   // 2D view must respect elevation too
    glDepthFunc(GL_LEQUAL);
    glDepthMask(GL_TRUE);
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);

    glFrontFace(GL_CCW);
    glCullFace(GL_BACK);
    setCapability(GL_CULL_FACE, opts.is3DPrism);

    if (indexCount_ > 0) {
        glBindVertexArray(meshVao_);

        // Layer 1: textured geometry.
        if (opts.showTextured) {
            glPolygonMode(GL_FRONT_AND_BACK, GL_FILL);
            meshShader_.bind();
            meshShader_.setMat4("uMVP", mvp);
            meshShader_.setInt("uTexture", 0);
            meshShader_.setInt("uEnableLighting", opts.is3DPrism ? 1 : 0);
            meshShader_.setVec3("uLightDir", glm::normalize(glm::vec3(0.4f, -0.5f, 0.8f)));
            meshShader_.setVec3("uViewPos", cameraPos);
            texture.bind(0);
            glDrawElements(GL_TRIANGLES, indexCount_, GL_UNSIGNED_INT, nullptr);
            glBindTexture(GL_TEXTURE_2D, 0);
        }

        // Layer 2: triangle wireframe.
        if (opts.showWireframe) {
            glPolygonMode(GL_FRONT_AND_BACK, GL_LINE);
            glEnable(GL_POLYGON_OFFSET_LINE);
            glPolygonOffset(-1.0f, -1.0f);
            glLineWidth(1.0f);

            overlayShader_.bind();
            overlayShader_.setMat4("uMVP", mvp);
            overlayShader_.setFloat("uPointSize", 1.0f);
            overlayShader_.setVec4("uColor", glm::vec4(0.52f, 0.56f, 0.95f, 0.85f));
            glDrawElements(GL_TRIANGLES, indexCount_, GL_UNSIGNED_INT, nullptr);

            glPolygonOffset(0.0f, 0.0f);
            glDisable(GL_POLYGON_OFFSET_LINE);
            glPolygonMode(GL_FRONT_AND_BACK, GL_FILL);
        }
    }

    // Overlays are always drawn on top of the geometry.
    glDisable(GL_DEPTH_TEST);
    glDisable(GL_CULL_FACE);

    overlayShader_.bind();
    overlayShader_.setMat4("uMVP", mvp);
    overlayShader_.setFloat("uPointSize", 1.0f);

    // Layer 3: centerline.
    if (opts.showCenterline && centerlineCount_ > 1) {
        glLineWidth(1.0f);
        overlayShader_.setVec4("uColor", glm::vec4(0.95f, 0.95f, 0.95f, 1.0f));
        glBindVertexArray(lineVao_);
        glDrawArrays(GL_LINE_STRIP, 0, centerlineCount_);
    }

    // Layer 4: control points.
    if (opts.showControlPoints && controlPointCount_ > 0) {
        glEnable(GL_PROGRAM_POINT_SIZE);
        overlayShader_.setFloat("uPointSize", 8.0f);
        glBindVertexArray(pointVao_);

        if (controlPointCount_ > 1) {
            overlayShader_.setVec4("uColor", glm::vec4(1.0f, 1.0f, 1.0f, 1.0f));
            glDrawArrays(GL_POINTS, 1, controlPointCount_ - 1);
        }
        // Drawn last so the start marker stays visible if points coincide.
        overlayShader_.setVec4("uColor", glm::vec4(1.0f, 0.92f, 0.20f, 1.0f));
        glDrawArrays(GL_POINTS, 0, 1);

        glDisable(GL_PROGRAM_POINT_SIZE);
    }

    glPolygonMode(GL_FRONT_AND_BACK, GL_FILL);
    glDisable(GL_CULL_FACE);
    glBindVertexArray(0);
    glUseProgram(0);
    glDepthFunc(static_cast<GLenum>(previousDepthFunc));
    setCapability(GL_DEPTH_TEST, depthWasEnabled);
    setCapability(GL_BLEND, blendWasEnabled);
}

bool SplineRenderer::saveScreenshotPNG(int fbWidth, int fbHeight, const std::string& filepath) {
    if (fbWidth <= 0 || fbHeight <= 0 || filepath.empty() ||
        fbWidth > std::numeric_limits<int>::max() / 4) {
        return false;
    }

    const std::size_t rowBytes = static_cast<std::size_t>(fbWidth) * 4;
    const std::size_t rows = static_cast<std::size_t>(fbHeight);
    std::vector<unsigned char> pixels(rowBytes * rows);

    GLint previousAlignment = 4;
    glGetIntegerv(GL_PACK_ALIGNMENT, &previousAlignment);
    glPixelStorei(GL_PACK_ALIGNMENT, 1);
    glReadPixels(0, 0, fbWidth, fbHeight, GL_RGBA, GL_UNSIGNED_BYTE, pixels.data());
    glPixelStorei(GL_PACK_ALIGNMENT, previousAlignment);

    // OpenGL rows run bottom-up; PNG rows run top-down.
    for (std::size_t y = 0; y < rows / 2; ++y) {
        unsigned char* top = pixels.data() + y * rowBytes;
        unsigned char* bottom = pixels.data() + (rows - 1 - y) * rowBytes;
        std::swap_ranges(top, top + rowBytes, bottom);
    }

    // Blending can leave partial alpha in the framebuffer; save an opaque image.
    for (std::size_t i = 3; i < pixels.size(); i += 4) {
        pixels[i] = 255;
    }

    return stbi_write_png(filepath.c_str(), fbWidth, fbHeight, 4, pixels.data(),
                          static_cast<int>(rowBytes)) != 0;
}

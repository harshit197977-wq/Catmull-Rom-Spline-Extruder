#pragma once

#include "gl_loader.hpp"
#include "Types.hpp"

#include <glm/glm.hpp>

#include <string>
#include <vector>

struct RenderOptions {
    bool showTextured = true;
    bool showWireframe = true;
    bool showCenterline = true;
    bool showControlPoints = true;
    bool is3DPrism = false;
    bool is3DCamera = false;
};

// Move-only owner of a linked GLSL program.
// The uniform setters act on the currently bound program, so call bind() first.
class ShaderProgram {
public:
    ShaderProgram() = default;
    ShaderProgram(const char* vertexSource, const char* fragmentSource);
    ~ShaderProgram();

    ShaderProgram(const ShaderProgram&) = delete;
    ShaderProgram& operator=(const ShaderProgram&) = delete;
    ShaderProgram(ShaderProgram&& other) noexcept;
    ShaderProgram& operator=(ShaderProgram&& other) noexcept;

    void bind() const;

    void setMat4(const char* name, const glm::mat4& value) const;
    void setInt(const char* name, int value) const;
    void setFloat(const char* name, float value) const;
    void setVec3(const char* name, const glm::vec3& value) const;
    void setVec4(const char* name, const glm::vec4& value) const;

private:
    void release() noexcept;
    GLint location(const char* name) const;

    GLuint program_ = 0;
};

// Move-only owner of a mipmapped RGBA8 2D texture.
class Texture2D {
public:
    Texture2D() = default;
    explicit Texture2D(const std::string& path);
    ~Texture2D();

    Texture2D(const Texture2D&) = delete;
    Texture2D& operator=(const Texture2D&) = delete;
    Texture2D(Texture2D&& other) noexcept;
    Texture2D& operator=(Texture2D&& other) noexcept;

    // Throws std::runtime_error on failure and keeps the previous texture intact.
    void loadFromFile(const std::string& path);

    int width() const;
    int height() const;
    void bind(int unit = 0) const;

private:
    void release() noexcept;

    GLuint texture_ = 0;
    int width_ = 0;
    int height_ = 0;
};

// Move-only renderer for an extruded spline mesh and its debug overlays.
// A current OpenGL 3.3 context with loaded functions must outlive this object.
class SplineRenderer {
public:
    SplineRenderer() = default;
    ~SplineRenderer();

    SplineRenderer(const SplineRenderer&) = delete;
    SplineRenderer& operator=(const SplineRenderer&) = delete;
    SplineRenderer(SplineRenderer&& other) noexcept;
    SplineRenderer& operator=(SplineRenderer&& other) noexcept;

    void init();

    void uploadMesh(const ExtrudedMesh& mesh, const std::vector<glm::vec3>& controlPoints);

    void render(const glm::mat4& view,
                const glm::mat4& proj,
                const glm::vec3& cameraPos,
                const Texture2D& texture,
                const RenderOptions& opts) const;

    // Reads the currently bound read buffer. Call after rendering, before swapping buffers.
    static bool saveScreenshotPNG(int fbWidth, int fbHeight, const std::string& filepath);

private:
    void release() noexcept;
    void swap(SplineRenderer& other) noexcept;

    ShaderProgram meshShader_;
    ShaderProgram overlayShader_;

    GLuint meshVao_ = 0;
    GLuint meshVbo_ = 0;
    GLuint meshEbo_ = 0;
    GLuint lineVao_ = 0;
    GLuint lineVbo_ = 0;
    GLuint pointVao_ = 0;
    GLuint pointVbo_ = 0;

    GLsizei indexCount_ = 0;
    GLsizei centerlineCount_ = 0;
    GLsizei controlPointCount_ = 0;
};

// Catmull-Rom spline extruder: application shell, camera, Dear ImGui UI.
//
// Usage: SplineExtruder <points_file.txt> <texture_file.png|jpg> <width>
//
// NOTE: STB_IMAGE_IMPLEMENTATION / STB_IMAGE_WRITE_IMPLEMENTATION live in
// Renderer.cpp and must NOT be defined here.

#include "gl_loader.hpp"   // includes <GLFW/glfw3.h>
#include "Types.hpp"
#include "SplineEngine.hpp"
#include "Renderer.hpp"

#include <glm/glm.hpp>
#include <glm/gtc/matrix_transform.hpp>

#include "imgui.h"
#include "imgui_impl_glfw.h"
#include "imgui_impl_opengl3.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace {

// ---------------------------------------------------------------------------
// Constants
// ---------------------------------------------------------------------------
constexpr int   kWindowWidth  = 1280;
constexpr int   kWindowHeight = 720;
constexpr float kFov          = glm::radians(45.0f);
constexpr float kFitPadding   = 1.2f;   // ~20% breathing room
constexpr float kMinWidth     = 0.05f;
constexpr float kMaxWidth     = 5.0f;
constexpr float kWidthNudge   = 0.05f;
constexpr float kPrismEpsilon = 1e-4f;

// ---------------------------------------------------------------------------
// Scroll accumulation (installed BEFORE ImGui so ImGui chains to it)
// ---------------------------------------------------------------------------
double g_scrollY = 0.0;

void scrollCallback(GLFWwindow*, double, double yoffset) {
    g_scrollY += yoffset;
}

void glfwErrorCallback(int code, const char* description) {
    std::cerr << "[GLFW error " << code << "] " << description << "\n";
}

// ---------------------------------------------------------------------------
// String helpers / CLI
// ---------------------------------------------------------------------------
std::string trim(const std::string& s) {
    const char* ws = " \t\r\n";
    const std::size_t b = s.find_first_not_of(ws);
    if (b == std::string::npos) return {};
    const std::size_t e = s.find_last_not_of(ws);
    return s.substr(b, e - b + 1);
}

std::string stripQuotes(const std::string& raw) {
    std::string s = trim(raw);
    if (s.size() >= 2) {
        const char f = s.front();
        const char b = s.back();
        if ((f == '"' && b == '"') || (f == '\'' && b == '\'')) {
            s = trim(s.substr(1, s.size() - 2));
        }
    }
    return s;
}

float parseWidth(const std::string& raw) {
    const std::string s = stripQuotes(raw);
    if (s.empty()) throw std::invalid_argument("Width is empty.");
    std::size_t pos = 0;
    float value = 0.0f;
    try {
        value = std::stof(s, &pos);
    } catch (const std::exception&) {
        throw std::invalid_argument("Width '" + s + "' is not a valid number.");
    }
    if (pos != s.size()) {
        throw std::invalid_argument("Width '" + s + "' is not a valid number.");
    }
    if (!std::isfinite(value) || value <= 0.0f) {
        throw std::invalid_argument("Width must be a positive number (got '" + s + "').");
    }
    return value;
}

std::string promptLine(const char* prompt) {
    std::cout << prompt << std::flush;
    std::string line;
    if (!std::getline(std::cin, line)) {
        throw std::runtime_error("Unexpected end of input while reading from stdin.");
    }
    line = stripQuotes(line);
    if (line.empty()) throw std::invalid_argument("Empty input is not allowed.");
    return line;
}

struct CliInputs {
    std::string pointsPath;
    std::string texturePath;
    float       width = 0.6f;
};

CliInputs readInputs(int argc, char** argv) {
    CliInputs in;
    if (argc >= 4) {
        in.pointsPath  = stripQuotes(argv[1]);
        in.texturePath = stripQuotes(argv[2]);
        in.width       = parseWidth(argv[3]);
    } else {
        std::cout << "Usage: SplineExtruder <points_file.txt> <texture_file.png|jpg> <width>\n"
                  << "Not enough arguments; please enter them interactively.\n\n";
        in.pointsPath  = promptLine("Points file path   : ");
        in.texturePath = promptLine("Texture file path  : ");
        in.width       = parseWidth(promptLine("Ribbon width (> 0)  : "));
    }
    if (in.pointsPath.empty() || in.texturePath.empty()) {
        throw std::invalid_argument("Points path and texture path must not be empty.");
    }
    return in;
}

// ---------------------------------------------------------------------------
// Live extrusion parameters
// ---------------------------------------------------------------------------
struct Params {
    float width         = 0.6f;
    float thickness     = 0.0f;
    int   samples       = 24;
    float uvScale       = 1.0f;
    float miterLimit    = 2.5f;
    int   splineType    = static_cast<int>(SplineType::Centripetal);
};

ExtrusionParams toExtrusion(const Params& p) {
    ExtrusionParams e;
    e.width             = p.width;
    e.thickness         = (p.thickness > kPrismEpsilon) ? p.thickness : 0.0f;
    e.samplesPerSegment = p.samples;
    e.type              = static_cast<SplineType>(p.splineType);
    e.uvRepeatScale     = p.uvScale;
    e.miterLimit        = p.miterLimit;
    return e;
}

// ---------------------------------------------------------------------------
// Camera: 2D top-down ortho (+X right, +Y up) and 3D orbit (+Z up)
// ---------------------------------------------------------------------------
class Camera {
public:
    void fit(const glm::vec3& bmin, const glm::vec3& bmax, float aspect) {
        bmin_   = bmin;
        bmax_   = bmax;
        aspect  = std::max(aspect, 0.01f);

        const glm::vec3 ext = glm::max(bmax - bmin, glm::vec3(0.0f));
        target_ = (bmin + bmax) * 0.5f;
        radius_ = std::max(0.5f * glm::length(ext), 1e-3f);

        const float halfW = std::max(ext.x * 0.5f * kFitPadding, 1e-3f);
        const float halfH = std::max(ext.y * 0.5f * kFitPadding, 1e-3f);
        fitHalfH_    = std::max(halfH, halfW / aspect);
        halfH_       = fitHalfH_;
        halfHTarget_ = fitHalfH_;

        const float halfAngle = std::atan(std::tan(kFov * 0.5f) * std::min(1.0f, aspect));
        fitDist_    = radius_ * kFitPadding / std::sin(halfAngle);
        dist_       = fitDist_;
        distTarget_ = fitDist_;

        azimuth_   = glm::radians(-35.0f);
        elevation_ = glm::radians(35.0f);
    }

    // Called when switching 2D -> 3D: nice default angle, keep the target.
    void enter3D() {
        azimuth_    = glm::radians(-35.0f);
        elevation_  = glm::radians(35.0f);
        dist_       = fitDist_;
        distTarget_ = fitDist_;
    }

    void update(float dt) {
        const float k = 1.0f - std::exp(-15.0f * dt);
        halfH_ += (halfHTarget_ - halfH_) * k;
        dist_  += (distTarget_  - dist_)  * k;
    }

    void zoom(double scroll) {
        const float factor = std::pow(0.88f, static_cast<float>(scroll));
        halfHTarget_ = std::clamp(halfHTarget_ * factor, fitHalfH_ * 0.002f, fitHalfH_ * 50.0f);
        distTarget_  = std::clamp(distTarget_ * factor, radius_ * 0.02f, fitDist_ * 30.0f);
    }

    void orbit(float dx, float dy) {
        azimuth_   -= dx * 0.005f;
        elevation_ += dy * 0.005f;
        const float lim = glm::radians(89.0f);
        elevation_ = std::clamp(elevation_, -lim, lim);
    }

    void pan(float dx, float dy, float windowHeight, bool is3D) {
        windowHeight = std::max(windowHeight, 1.0f);
        if (!is3D) {
            const float s = 2.0f * halfH_ / windowHeight;
            target_.x -= dx * s;
            target_.y += dy * s;
        } else {
            const glm::vec3 up(0.0f, 0.0f, 1.0f);
            const glm::vec3 forward = glm::normalize(-direction());
            const glm::vec3 right   = glm::normalize(glm::cross(forward, up));
            const glm::vec3 camUp   = glm::cross(right, forward);
            const float s = 2.0f * dist_ * std::tan(kFov * 0.5f) / windowHeight;
            target_ += (-dx * right + dy * camUp) * s;
        }
    }

    void matrices(bool is3D, float aspect, glm::mat4& view, glm::mat4& proj, glm::vec3& eye) const {
        aspect = std::max(aspect, 0.01f);
        if (!is3D) {
            const float zExt = std::max(bmax_.z - bmin_.z, 0.0f);
            const float D    = radius_ * 4.0f + 1.0f;
            eye = glm::vec3(target_.x, target_.y, bmax_.z + D);
            view = glm::lookAt(eye, glm::vec3(target_.x, target_.y, eye.z - 1.0f),
                               glm::vec3(0.0f, 1.0f, 0.0f));
            const float hh = halfH_;
            const float hw = hh * aspect;
            proj = glm::ortho(-hw, hw, -hh, hh, D * 0.25f, D * 2.0f + zExt);
        } else {
            eye  = target_ + dist_ * direction();
            view = glm::lookAt(eye, target_, glm::vec3(0.0f, 0.0f, 1.0f));
            const float nearP = std::max(0.01f * radius_, 1e-4f);
            const float farP  = (dist_ + 2.0f * radius_) * 2.0f;
            proj = glm::perspective(kFov, aspect, nearP, farP);
        }
    }

private:
    glm::vec3 direction() const {
        return glm::vec3(std::cos(elevation_) * std::cos(azimuth_),
                         std::cos(elevation_) * std::sin(azimuth_),
                         std::sin(elevation_));
    }

    glm::vec3 bmin_{0.0f}, bmax_{0.0f}, target_{0.0f};
    float radius_      = 1.0f;
    float fitHalfH_    = 1.0f, halfH_ = 1.0f, halfHTarget_ = 1.0f;
    float fitDist_     = 5.0f, dist_  = 5.0f, distTarget_  = 5.0f;
    float azimuth_     = glm::radians(-35.0f);
    float elevation_   = glm::radians(35.0f);
};

// ---------------------------------------------------------------------------
// Key edge detection with optional hold-to-repeat
// ---------------------------------------------------------------------------
class KeyTracker {
public:
    bool pressed(GLFWwindow* w, int key, double now, bool repeat = false) {
        if (key < 0 || key > GLFW_KEY_LAST) return false;
        State& s = states_[static_cast<std::size_t>(key)];
        const bool down = glfwGetKey(w, key) == GLFW_PRESS;
        bool fire = false;
        if (down && !s.down) {
            fire = true;
            s.since = now;
            s.last  = now;
        } else if (down && repeat && (now - s.since) > 0.4 && (now - s.last) > 0.05) {
            fire = true;
            s.last = now;
        }
        s.down = down;
        return fire;
    }

private:
    struct State {
        bool   down  = false;
        double since = 0.0;
        double last  = 0.0;
    };
    std::array<State, GLFW_KEY_LAST + 1> states_{};
};

// ---------------------------------------------------------------------------
// RAII guards (destruction order: ImGui -> window -> GLFW)
// ---------------------------------------------------------------------------
struct GlfwGuard {
    ~GlfwGuard() { glfwTerminate(); }
};

struct WindowGuard {
    explicit WindowGuard(GLFWwindow* window) : w(window) {}
    ~WindowGuard() { if (w) glfwDestroyWindow(w); }
    WindowGuard(const WindowGuard&) = delete;
    WindowGuard& operator=(const WindowGuard&) = delete;
    GLFWwindow* w;
};

void applyImGuiStyle() {
    ImGui::StyleColorsDark();
    ImGuiStyle& style = ImGui::GetStyle();
    style.WindowRounding    = 6.0f;
    style.ChildRounding     = 4.0f;
    style.FrameRounding     = 4.0f;
    style.GrabRounding      = 4.0f;
    style.PopupRounding     = 4.0f;
    style.ScrollbarRounding = 6.0f;
    style.TabRounding       = 4.0f;
    style.WindowBorderSize  = 0.0f;
    style.FramePadding      = ImVec2(6.0f, 4.0f);
    style.ItemSpacing       = ImVec2(8.0f, 6.0f);
    style.WindowPadding     = ImVec2(10.0f, 10.0f);
}

class ImGuiSession {
public:
    explicit ImGuiSession(GLFWwindow* window) {
        IMGUI_CHECKVERSION();
        ImGui::CreateContext();
        ImGui::GetIO().IniFilename = nullptr;   // no imgui.ini; panel docks top-left each run
        applyImGuiStyle();
        if (!ImGui_ImplGlfw_InitForOpenGL(window, true)) {
            ImGui::DestroyContext();
            throw std::runtime_error("Failed to initialize the ImGui GLFW backend.");
        }
        if (!ImGui_ImplOpenGL3_Init("#version 330 core")) {
            ImGui_ImplGlfw_Shutdown();
            ImGui::DestroyContext();
            throw std::runtime_error("Failed to initialize the ImGui OpenGL3 backend.");
        }
    }
    ~ImGuiSession() {
        ImGui_ImplOpenGL3_Shutdown();
        ImGui_ImplGlfw_Shutdown();
        ImGui::DestroyContext();
    }
    ImGuiSession(const ImGuiSession&) = delete;
    ImGuiSession& operator=(const ImGuiSession&) = delete;
};

std::string nextScreenshotPath() {
    for (int i = 1; i < 100000; ++i) {
        const std::string p = "output_screenshot_" + std::to_string(i) + ".png";
        std::ifstream f(p, std::ios::binary);
        if (!f.good()) return p;
    }
    return "output_screenshot_overflow.png";
}

void copyToBuffer(char* dst, std::size_t cap, const std::string& s) {
    std::snprintf(dst, cap, "%s", s.c_str());
}

// ---------------------------------------------------------------------------
// Application
// ---------------------------------------------------------------------------
int run(const CliInputs& in) {
    // --- Validate data before opening a window -----------------------------
    Params params;
    params.width   = in.width;
    params.uvScale = 1.0f / std::max(in.width, kMinWidth);

    std::vector<glm::vec3> points = SplineEngine::loadPointsFromFile(in.pointsPath);
    ExtrudedMesh mesh = SplineEngine::buildExtrudedMesh(points, toExtrusion(params));

    // --- GLFW / window -------------------------------------------------------
    glfwSetErrorCallback(glfwErrorCallback);
    if (!glfwInit()) throw std::runtime_error("Failed to initialize GLFW.");
    GlfwGuard glfwGuard;

    glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 3);
    glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 3);
    glfwWindowHint(GLFW_OPENGL_PROFILE, GLFW_OPENGL_CORE_PROFILE);
#ifdef __APPLE__
    glfwWindowHint(GLFW_OPENGL_FORWARD_COMPAT, GLFW_TRUE);
#endif
    glfwWindowHint(GLFW_SAMPLES, 4);
    glfwWindowHint(GLFW_RESIZABLE, GLFW_TRUE);

    GLFWwindow* window = glfwCreateWindow(kWindowWidth, kWindowHeight,
                                          "Catmull-Rom Spline Extruder", nullptr, nullptr);
    if (!window) {
        throw std::runtime_error("Failed to create the GLFW window (OpenGL 3.3 core profile required).");
    }
    WindowGuard windowGuard(window);

    glfwMakeContextCurrent(window);
    glfwSwapInterval(1);

    if (!loadOpenGLFunctions()) {
        throw std::runtime_error("Failed to load required OpenGL functions.");
    }

    glEnable(GL_MULTISAMPLE);
    glEnable(GL_DEPTH_TEST);
    glEnable(GL_PROGRAM_POINT_SIZE);

    // Our scroll callback must be installed BEFORE ImGui so ImGui chains to it.
    glfwSetScrollCallback(window, scrollCallback);

    ImGuiSession imguiSession(window);

    // --- GL objects live in their own scope so they are destroyed while the
    //     context is still current (before ImGui shutdown, window destroy,
    //     and glfwTerminate). ----------------------------------------------
    {
        Texture2D       texture(in.texturePath);
        SplineRenderer  renderer;
        renderer.init();
        renderer.uploadMesh(mesh, points);

        RenderOptions opts;
        opts.is3DCamera = false;
        opts.is3DPrism  = params.thickness > kPrismEpsilon;

        int fbW = 0, fbH = 0;
        glfwGetFramebufferSize(window, &fbW, &fbH);
        float aspect = (fbW > 0 && fbH > 0) ? static_cast<float>(fbW) / static_cast<float>(fbH)
                                            : static_cast<float>(kWindowWidth) / static_cast<float>(kWindowHeight);

        Camera camera;
        camera.fit(mesh.bboxMin, mesh.bboxMax, aspect);

        // UI / app state
        bool        showUI              = true;
        bool        paramsDirty         = false;
        bool        screenshotRequested = false;
        std::string meshError;
        std::string fileStatus;
        bool        fileStatusOk        = true;
        std::string shotStatus;
        bool        shotStatusOk        = true;

        char pointsBuf[1024];
        char textureBuf[1024];
        copyToBuffer(pointsBuf,  sizeof(pointsBuf),  in.pointsPath);
        copyToBuffer(textureBuf, sizeof(textureBuf), in.texturePath);

        const ImVec4 kRed   (1.00f, 0.35f, 0.35f, 1.0f);
        const ImVec4 kGreen (0.40f, 0.90f, 0.45f, 1.0f);

        // --- Actions ---------------------------------------------------------
        auto rebuildMesh = [&]() {
            try {
                ExtrudedMesh m = SplineEngine::buildExtrudedMesh(points, toExtrusion(params));
                renderer.uploadMesh(m, points);
                mesh = std::move(m);
                opts.is3DPrism = params.thickness > kPrismEpsilon;
                meshError.clear();
            } catch (const std::exception& e) {
                meshError = e.what();
            }
        };

        auto resetCamera = [&]() {
            camera.fit(mesh.bboxMin, mesh.bboxMax, aspect);
        };

        auto setCameraMode = [&](bool is3D) {
            if (is3D == opts.is3DCamera) return;
            opts.is3DCamera = is3D;
            if (is3D) camera.enter3D();
        };

        auto reloadPoints = [&](const std::string& rawPath) {
            const std::string path = stripQuotes(rawPath);
            try {
                std::vector<glm::vec3> pts = SplineEngine::loadPointsFromFile(path);
                ExtrudedMesh m = SplineEngine::buildExtrudedMesh(pts, toExtrusion(params));
                renderer.uploadMesh(m, pts);
                points = std::move(pts);
                mesh   = std::move(m);
                opts.is3DPrism = params.thickness > kPrismEpsilon;
                meshError.clear();
                resetCamera();
                fileStatus   = "Loaded " + std::to_string(points.size()) + " control points.";
                fileStatusOk = true;
            } catch (const std::exception& e) {
                fileStatus   = std::string("Points reload failed: ") + e.what();
                fileStatusOk = false;
            }
        };

        auto reloadTexture = [&](const std::string& rawPath) {
            const std::string path = stripQuotes(rawPath);
            try {
                texture.loadFromFile(path);
                fileStatus   = "Loaded texture " + std::to_string(texture.width()) + " x " +
                               std::to_string(texture.height()) + ".";
                fileStatusOk = true;
            } catch (const std::exception& e) {
                fileStatus   = std::string("Texture reload failed: ") + e.what();
                fileStatusOk = false;
            }
        };

        // --- Main loop -------------------------------------------------------
        KeyTracker keys;
        bool   prevDown[3]  = {false, false, false};
        bool   dragging[3]  = {false, false, false};
        const int buttons[3] = {GLFW_MOUSE_BUTTON_LEFT, GLFW_MOUSE_BUTTON_RIGHT, GLFW_MOUSE_BUTTON_MIDDLE};
        double lastMx = 0.0, lastMy = 0.0;
        glfwGetCursorPos(window, &lastMx, &lastMy);
        double lastTime = glfwGetTime();

        while (!glfwWindowShouldClose(window)) {
            glfwPollEvents();

            const double now = glfwGetTime();
            const float  dt  = static_cast<float>(std::clamp(now - lastTime, 0.0, 0.1));
            lastTime = now;

            glfwGetFramebufferSize(window, &fbW, &fbH);
            if (fbW <= 0 || fbH <= 0) {   // minimized
                glfwWaitEvents();
                continue;
            }
            aspect = static_cast<float>(fbW) / static_cast<float>(fbH);

            ImGui_ImplOpenGL3_NewFrame();
            ImGui_ImplGlfw_NewFrame();
            ImGui::NewFrame();
            ImGuiIO& io = ImGui::GetIO();

            // ---- Hotkeys (edge states always updated; actions gated) ----
            const bool kH   = keys.pressed(window, GLFW_KEY_H, now);
            const bool kS   = keys.pressed(window, GLFW_KEY_S, now);
            const bool kV   = keys.pressed(window, GLFW_KEY_V, now);
            const bool kT   = keys.pressed(window, GLFW_KEY_T, now);
            const bool kW   = keys.pressed(window, GLFW_KEY_W, now);
            const bool kC   = keys.pressed(window, GLFW_KEY_C, now);
            const bool kP   = keys.pressed(window, GLFW_KEY_P, now);
            const bool kR   = keys.pressed(window, GLFW_KEY_R, now);
            const bool kUp  = keys.pressed(window, GLFW_KEY_UP, now, true);
            const bool kDn  = keys.pressed(window, GLFW_KEY_DOWN, now, true);
            const bool kEsc = keys.pressed(window, GLFW_KEY_ESCAPE, now);

            if (!io.WantCaptureKeyboard) {
                if (kEsc) glfwSetWindowShouldClose(window, GLFW_TRUE);
                if (kH) showUI = !showUI;
                if (kS) screenshotRequested = true;
                if (kV) setCameraMode(!opts.is3DCamera);
                if (kT) opts.showTextured      = !opts.showTextured;
                if (kW) opts.showWireframe     = !opts.showWireframe;
                if (kC) opts.showCenterline    = !opts.showCenterline;
                if (kP) opts.showControlPoints = !opts.showControlPoints;
                if (kR) resetCamera();
                if (kUp || kDn) {
                    float w = params.width;
                    if (kUp) w += kWidthNudge;
                    if (kDn) w -= kWidthNudge;
                    // A CLI width outside the slider range must not snap the wrong way.
                    params.width = std::clamp(w, std::min(kMinWidth, params.width),
                                              std::max(kMaxWidth, params.width));
                    paramsDirty = true;
                }
            }

            // ---- Mouse: drag + scroll ----
            double mx = 0.0, my = 0.0;
            glfwGetCursorPos(window, &mx, &my);
            const float dx = static_cast<float>(mx - lastMx);
            const float dy = static_cast<float>(my - lastMy);
            lastMx = mx;
            lastMy = my;

            for (int i = 0; i < 3; ++i) {
                const bool down = glfwGetMouseButton(window, buttons[i]) == GLFW_PRESS;
                if (down && !prevDown[i] && !io.WantCaptureMouse) dragging[i] = true;
                if (!down) dragging[i] = false;
                prevDown[i] = down;
            }

            int winW = 1, winH = 1;
            glfwGetWindowSize(window, &winW, &winH);
            const float winHf = static_cast<float>(std::max(winH, 1));

            if (dx != 0.0f || dy != 0.0f) {
                if (!opts.is3DCamera) {
                    if (dragging[0] || dragging[1] || dragging[2]) camera.pan(dx, dy, winHf, false);
                } else {
                    if (dragging[0]) camera.orbit(dx, dy);
                    if (dragging[1] || dragging[2]) camera.pan(dx, dy, winHf, true);
                }
            }

            const double scroll = g_scrollY;
            g_scrollY = 0.0;
            if (scroll != 0.0 && !io.WantCaptureMouse) camera.zoom(scroll);

            // ---- UI ----
            if (showUI) {
                ImGui::SetNextWindowPos(ImVec2(10.0f, 10.0f), ImGuiCond_FirstUseEver);
                ImGui::SetNextWindowSize(ImVec2(375.0f, 0.0f), ImGuiCond_FirstUseEver);
                ImGui::SetNextWindowSizeConstraints(ImVec2(375.0f, 0.0f),
                                                    ImVec2(800.0f, std::max(winHf - 20.0f, 200.0f)));
                ImGui::SetNextWindowBgAlpha(0.85f);
                if (ImGui::Begin("Spline Extruder Controls", &showUI, ImGuiWindowFlags_AlwaysAutoResize)) {
                    ImGui::SeparatorText("Live Parameters");

                    bool changed = false;
                    ImGui::PushItemWidth(180.0f);
                    changed |= ImGui::SliderFloat("Width", &params.width, kMinWidth, kMaxWidth,
                                                  "%.2f", ImGuiSliderFlags_AlwaysClamp);
                    changed |= ImGui::SliderFloat("3D Thickness", &params.thickness, 0.0f, 2.0f,
                                                  "%.2f", ImGuiSliderFlags_AlwaysClamp);
                    changed |= ImGui::SliderInt("Subdivisions", &params.samples, 2, 96,
                                                "%d", ImGuiSliderFlags_AlwaysClamp);
                    changed |= ImGui::SliderFloat("UV Repeat Scale", &params.uvScale, 0.1f, 1.0f / kMinWidth,
                                                  "%.2f", ImGuiSliderFlags_AlwaysClamp);
                    changed |= ImGui::SliderFloat("Miter Limit", &params.miterLimit, 1.0f, 6.0f,
                                                  "%.2f", ImGuiSliderFlags_AlwaysClamp);
                    ImGui::PopItemWidth();

                    ImGui::TextUnformatted("Spline Type");
                    changed |= ImGui::RadioButton("Uniform", &params.splineType,
                                                  static_cast<int>(SplineType::Uniform));
                    ImGui::SameLine();
                    changed |= ImGui::RadioButton("Centripetal", &params.splineType,
                                                  static_cast<int>(SplineType::Centripetal));
                    ImGui::SameLine();
                    changed |= ImGui::RadioButton("Chordal", &params.splineType,
                                                  static_cast<int>(SplineType::Chordal));
                    if (changed) paramsDirty = true;

                    if (!meshError.empty()) {
                        ImGui::PushStyleColor(ImGuiCol_Text, kRed);
                        ImGui::TextWrapped("Mesh error: %s", meshError.c_str());
                        ImGui::PopStyleColor();
                    }

                    ImGui::SeparatorText("Display Toggles");
                    ImGui::Checkbox("Textured Mesh (T)",      &opts.showTextured);
                    ImGui::Checkbox("Wireframe Overlay (W)",  &opts.showWireframe);
                    ImGui::Checkbox("Spline Centerline (C)",  &opts.showCenterline);
                    ImGui::Checkbox("Control Points (P)",     &opts.showControlPoints);
                    bool cam3D = opts.is3DCamera;
                    if (ImGui::Checkbox("3D Perspective Camera (V)", &cam3D)) setCameraMode(cam3D);

                    ImGui::SeparatorText("Files");
                    ImGui::TextUnformatted("Points Path");
                    ImGui::PushID("points");
                    ImGui::SetNextItemWidth(-1.0f);
                    ImGui::InputText("##path", pointsBuf, sizeof(pointsBuf));
                    if (ImGui::Button("Reload Points")) reloadPoints(pointsBuf);
                    ImGui::PopID();

                    ImGui::TextUnformatted("Texture Path");
                    ImGui::PushID("texture");
                    ImGui::SetNextItemWidth(-1.0f);
                    ImGui::InputText("##path", textureBuf, sizeof(textureBuf));
                    if (ImGui::Button("Reload Texture")) reloadTexture(textureBuf);
                    ImGui::PopID();

                    if (!fileStatus.empty()) {
                        ImGui::PushStyleColor(ImGuiCol_Text, fileStatusOk ? kGreen : kRed);
                        ImGui::TextWrapped("%s", fileStatus.c_str());
                        ImGui::PopStyleColor();
                    }

                    ImGui::SeparatorText("Actions");
                    if (ImGui::Button("Reset Camera (R)")) resetCamera();
                    ImGui::SameLine();
                    if (ImGui::Button("Save PNG (S)")) screenshotRequested = true;
                    ImGui::SameLine();
                    if (ImGui::Button("Hide UI (H)")) showUI = false;
                    ImGui::TextDisabled("Press H to show/hide this panel.");

                    if (!shotStatus.empty()) {
                        ImGui::PushStyleColor(ImGuiCol_Text, shotStatusOk ? kGreen : kRed);
                        ImGui::TextWrapped("%s", shotStatus.c_str());
                        ImGui::PopStyleColor();
                    }

                    ImGui::SeparatorText("Mesh Stats");
                    ImGui::Text("Control Points    : %llu", static_cast<unsigned long long>(points.size()));
                    ImGui::Text("Centerline Samples: %llu", static_cast<unsigned long long>(mesh.centerline.size()));
                    ImGui::Text("Vertices          : %llu", static_cast<unsigned long long>(mesh.vertices.size()));
                    ImGui::Text("Triangles         : %llu", static_cast<unsigned long long>(mesh.indices.size() / 3));
                    ImGui::Text("Total Arc Length  : %.3f", static_cast<double>(mesh.totalArcLength));
                    ImGui::Text("Texture           : %d x %d", texture.width(), texture.height());

                    ImGui::SeparatorText("Controls");
                    ImGui::TextDisabled(opts.is3DCamera
                        ? "3D: L-drag orbit, R-drag pan, wheel zoom"
                        : "2D: L-drag pan, wheel zoom");
                    ImGui::TextDisabled("Up/Down: width +/- 0.05   Esc: quit");
                }
                ImGui::End();
            }

            // ---- Apply parameter changes (UI or hotkeys) ----
            if (paramsDirty) {
                rebuildMesh();
                paramsDirty = false;
            }

            ImGui::Render();

            // ---- Render ----
            camera.update(dt);
            glm::mat4 view(1.0f), proj(1.0f);
            glm::vec3 eye(0.0f);
            camera.matrices(opts.is3DCamera, aspect, view, proj, eye);

            glViewport(0, 0, fbW, fbH);
            glClearColor(0.20f, 0.20f, 0.20f, 1.0f);
            glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);

            renderer.render(view, proj, eye, texture, opts);

            ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());

            // Screenshot right before the swap: what you see is what you get.
            if (screenshotRequested) {
                screenshotRequested = false;
                const std::string path = nextScreenshotPath();
                if (SplineRenderer::saveScreenshotPNG(fbW, fbH, path)) {
                    shotStatus   = "Saved " + path;
                    shotStatusOk = true;
                    std::cout << "Saved screenshot: " << path << "\n";
                } else {
                    shotStatus   = "Failed to save " + path;
                    shotStatusOk = false;
                    std::cerr << "Failed to save screenshot: " << path << "\n";
                }
            }

            glfwSwapBuffers(window);
        }
    }   // Texture2D and SplineRenderer destroyed here, GL context still current.

    // ImGuiSession, WindowGuard (glfwDestroyWindow) and GlfwGuard (glfwTerminate)
    // are destroyed in that order when this function returns.
    return 0;
}

}  // namespace

int main(int argc, char** argv) {
    try {
        const CliInputs inputs = readInputs(argc, argv);
        return run(inputs);
    } catch (const std::exception& e) {
        std::cerr << "Error: " << e.what() << "\n";
        return 1;
    } catch (...) {
        std::cerr << "Error: unknown fatal exception.\n";
        return 1;
    }
}

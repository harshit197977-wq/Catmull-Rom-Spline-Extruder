cmake_minimum_required(VERSION 3.16)
project(CatmullRomExtruder LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_BUILD_TYPE Release CACHE STRING "Build type" FORCE)
endif()

include(FetchContent)

# ---------------------------------------------------------------------------
# Third-party option overrides (set before MakeAvailable)
# ---------------------------------------------------------------------------
set(BUILD_SHARED_LIBS OFF CACHE BOOL "" FORCE)

set(GLFW_BUILD_DOCS     OFF CACHE BOOL "" FORCE)
set(GLFW_BUILD_TESTS    OFF CACHE BOOL "" FORCE)
set(GLFW_BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
set(GLFW_INSTALL        OFF CACHE BOOL "" FORCE)

set(GLM_BUILD_TESTS   OFF CACHE BOOL "" FORCE)
set(GLM_BUILD_INSTALL OFF CACHE BOOL "" FORCE)

# ---------------------------------------------------------------------------
# Dependencies
# ---------------------------------------------------------------------------
FetchContent_Declare(
    glfw
    GIT_REPOSITORY https://github.com/glfw/glfw.git
    GIT_TAG        3.4
    GIT_SHALLOW    TRUE
)

FetchContent_Declare(
    glm
    GIT_REPOSITORY https://github.com/g-truc/glm.git
    GIT_TAG        1.0.1
    GIT_SHALLOW    TRUE
)

FetchContent_Declare(
    stb
    GIT_REPOSITORY https://github.com/nothings/stb.git
    GIT_TAG        6b5799bae8a1fe3792691ef4b72ae26434c3e799
)

FetchContent_Declare(
    imgui
    GIT_REPOSITORY https://github.com/ocornut/imgui.git
    GIT_TAG        v1.91.5
    GIT_SHALLOW    TRUE
)

FetchContent_MakeAvailable(glfw glm stb imgui)

# Hedge: guarantee a glm::glm target exists regardless of how glm's own
# CMake configured itself.
if(NOT TARGET glm::glm)
    add_library(glm_header_only INTERFACE)
    target_include_directories(glm_header_only INTERFACE ${glm_SOURCE_DIR})
    add_library(glm::glm ALIAS glm_header_only)
endif()

find_package(OpenGL REQUIRED)

# ---------------------------------------------------------------------------
# Dear ImGui (static library, GLFW + OpenGL3 backends, built-in GL3 loader)
# ---------------------------------------------------------------------------
add_library(imgui STATIC
    ${imgui_SOURCE_DIR}/imgui.cpp
    ${imgui_SOURCE_DIR}/imgui_draw.cpp
    ${imgui_SOURCE_DIR}/imgui_tables.cpp
    ${imgui_SOURCE_DIR}/imgui_widgets.cpp
    ${imgui_SOURCE_DIR}/backends/imgui_impl_glfw.cpp
    ${imgui_SOURCE_DIR}/backends/imgui_impl_opengl3.cpp
)

target_include_directories(imgui SYSTEM PUBLIC
    ${imgui_SOURCE_DIR}
    ${imgui_SOURCE_DIR}/backends
)

target_link_libraries(imgui PUBLIC glfw OpenGL::GL)

# ---------------------------------------------------------------------------
# Application
# ---------------------------------------------------------------------------
add_executable(SplineExtruder
    src/main.cpp
    src/SplineEngine.cpp
    src/Renderer.cpp
)

target_include_directories(SplineExtruder PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/src
)
target_include_directories(SplineExtruder SYSTEM PRIVATE
    ${stb_SOURCE_DIR}
)

target_link_libraries(SplineExtruder PRIVATE
    glfw
    glm::glm
    imgui
    OpenGL::GL
)

set_target_properties(SplineExtruder PROPERTIES
    CXX_STANDARD 17
    CXX_STANDARD_REQUIRED ON
    CXX_EXTENSIONS OFF
)

# Warnings ONLY on our own target (never on FetchContent targets).
if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
    target_compile_options(SplineExtruder PRIVATE -Wall -Wextra -Wpedantic)
endif()

# Fully static runtime on MinGW so the .exe runs without extra DLLs.
if(MINGW)
    target_link_options(SplineExtruder PRIVATE -static)
endif()

# ---------------------------------------------------------------------------
# Headless unit tests (SplineEngine + GLM only)
# ---------------------------------------------------------------------------
enable_testing()

add_executable(SplineTests
    tests/test_spline.cpp
    src/SplineEngine.cpp
)
target_include_directories(SplineTests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src)
target_link_libraries(SplineTests PRIVATE glm::glm)
set_target_properties(SplineTests PROPERTIES CXX_EXTENSIONS OFF)

if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
    target_compile_options(SplineTests PRIVATE -Wall -Wextra -Wpedantic)
endif()
if(MINGW)
    target_link_options(SplineTests PRIVATE -static)
endif()

add_test(NAME SplineTests COMMAND SplineTests)

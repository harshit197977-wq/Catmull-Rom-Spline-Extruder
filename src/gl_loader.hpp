#pragma once

#include <GLFW/glfw3.h>
#include <cstddef>
#include <iostream>
#include <type_traits>

#ifndef APIENTRY
#define APIENTRY
#endif

// Linux/macOS <GL/gl.h> already declares this GL 1.3 function by name.
#ifndef _WIN32
#define glActiveTexture app_glActiveTexture
#endif

using GLchar = char;
using GLsizeiptr = std::ptrdiff_t;
using GLintptr = std::ptrdiff_t;

#ifndef GL_ARRAY_BUFFER
#define GL_ARRAY_BUFFER         0x8892
#define GL_ELEMENT_ARRAY_BUFFER 0x8893
#define GL_STATIC_DRAW          0x88E4
#define GL_DYNAMIC_DRAW         0x88E8
#define GL_FRAGMENT_SHADER      0x8B30
#define GL_VERTEX_SHADER        0x8B31
#define GL_COMPILE_STATUS       0x8B81
#define GL_LINK_STATUS          0x8B82
#define GL_TEXTURE0             0x84C0
#define GL_CLAMP_TO_EDGE        0x812F
#define GL_MULTISAMPLE          0x809D
#define GL_PROGRAM_POINT_SIZE   0x8642
#endif

using PFNGLGENVERTEXARRAYSPROC          = void (APIENTRY*)(GLsizei, GLuint*);
using PFNGLBINDVERTEXARRAYPROC          = void (APIENTRY*)(GLuint);
using PFNGLDELETEVERTEXARRAYSPROC       = void (APIENTRY*)(GLsizei, const GLuint*);
using PFNGLGENBUFFERSPROC               = void (APIENTRY*)(GLsizei, GLuint*);
using PFNGLBINDBUFFERPROC               = void (APIENTRY*)(GLenum, GLuint);
using PFNGLBUFFERDATAPROC               = void (APIENTRY*)(GLenum, GLsizeiptr, const void*, GLenum);
using PFNGLBUFFERSUBDATAPROC            = void (APIENTRY*)(GLenum, GLintptr, GLsizeiptr, const void*);
using PFNGLDELETEBUFFERSPROC            = void (APIENTRY*)(GLsizei, const GLuint*);
using PFNGLVERTEXATTRIBPOINTERPROC      = void (APIENTRY*)(GLuint, GLint, GLenum, GLboolean, GLsizei, const void*);
using PFNGLENABLEVERTEXATTRIBARRAYPROC  = void (APIENTRY*)(GLuint);
using PFNGLCREATESHADERPROC             = GLuint (APIENTRY*)(GLenum);
using PFNGLSHADERSOURCEPROC             = void (APIENTRY*)(GLuint, GLsizei, const GLchar* const*, const GLint*);
using PFNGLCOMPILESHADERPROC            = void (APIENTRY*)(GLuint);
using PFNGLGETSHADERIVPROC              = void (APIENTRY*)(GLuint, GLenum, GLint*);
using PFNGLGETSHADERINFOLOGPROC         = void (APIENTRY*)(GLuint, GLsizei, GLsizei*, GLchar*);
using PFNGLDELETESHADERPROC             = void (APIENTRY*)(GLuint);
using PFNGLCREATEPROGRAMPROC            = GLuint (APIENTRY*)();
using PFNGLATTACHSHADERPROC             = void (APIENTRY*)(GLuint, GLuint);
using PFNGLLINKPROGRAMPROC              = void (APIENTRY*)(GLuint);
using PFNGLGETPROGRAMIVPROC             = void (APIENTRY*)(GLuint, GLenum, GLint*);
using PFNGLGETPROGRAMINFOLOGPROC        = void (APIENTRY*)(GLuint, GLsizei, GLsizei*, GLchar*);
using PFNGLUSEPROGRAMPROC               = void (APIENTRY*)(GLuint);
using PFNGLDELETEPROGRAMPROC            = void (APIENTRY*)(GLuint);
using PFNGLGETUNIFORMLOCATIONPROC       = GLint (APIENTRY*)(GLuint, const GLchar*);
using PFNGLUNIFORMMATRIX4FVPROC         = void (APIENTRY*)(GLint, GLsizei, GLboolean, const GLfloat*);
using PFNGLUNIFORM1IPROC                = void (APIENTRY*)(GLint, GLint);
using PFNGLUNIFORM1FPROC                = void (APIENTRY*)(GLint, GLfloat);
using PFNGLUNIFORM3FPROC                = void (APIENTRY*)(GLint, GLfloat, GLfloat, GLfloat);
using PFNGLUNIFORM3FVPROC               = void (APIENTRY*)(GLint, GLsizei, const GLfloat*);
using PFNGLUNIFORM4FPROC                = void (APIENTRY*)(GLint, GLfloat, GLfloat, GLfloat, GLfloat);
using PFNGLUNIFORM4FVPROC               = void (APIENTRY*)(GLint, GLsizei, const GLfloat*);
using PFNGLACTIVETEXTUREPROC            = void (APIENTRY*)(GLenum);
using PFNGLGENERATEMIPMAPPROC           = void (APIENTRY*)(GLenum);

inline PFNGLGENVERTEXARRAYSPROC         glGenVertexArrays         = nullptr;
inline PFNGLBINDVERTEXARRAYPROC         glBindVertexArray         = nullptr;
inline PFNGLDELETEVERTEXARRAYSPROC      glDeleteVertexArrays      = nullptr;
inline PFNGLGENBUFFERSPROC              glGenBuffers              = nullptr;
inline PFNGLBINDBUFFERPROC              glBindBuffer              = nullptr;
inline PFNGLBUFFERDATAPROC              glBufferData              = nullptr;
inline PFNGLBUFFERSUBDATAPROC           glBufferSubData           = nullptr;
inline PFNGLDELETEBUFFERSPROC           glDeleteBuffers           = nullptr;
inline PFNGLVERTEXATTRIBPOINTERPROC     glVertexAttribPointer     = nullptr;
inline PFNGLENABLEVERTEXATTRIBARRAYPROC glEnableVertexAttribArray = nullptr;
inline PFNGLCREATESHADERPROC            glCreateShader            = nullptr;
inline PFNGLSHADERSOURCEPROC            glShaderSource            = nullptr;
inline PFNGLCOMPILESHADERPROC           glCompileShader           = nullptr;
inline PFNGLGETSHADERIVPROC             glGetShaderiv             = nullptr;
inline PFNGLGETSHADERINFOLOGPROC        glGetShaderInfoLog        = nullptr;
inline PFNGLDELETESHADERPROC            glDeleteShader            = nullptr;
inline PFNGLCREATEPROGRAMPROC           glCreateProgram           = nullptr;
inline PFNGLATTACHSHADERPROC            glAttachShader            = nullptr;
inline PFNGLLINKPROGRAMPROC             glLinkProgram             = nullptr;
inline PFNGLGETPROGRAMIVPROC            glGetProgramiv            = nullptr;
inline PFNGLGETPROGRAMINFOLOGPROC       glGetProgramInfoLog       = nullptr;
inline PFNGLUSEPROGRAMPROC              glUseProgram              = nullptr;
inline PFNGLDELETEPROGRAMPROC           glDeleteProgram           = nullptr;
inline PFNGLGETUNIFORMLOCATIONPROC      glGetUniformLocation      = nullptr;
inline PFNGLUNIFORMMATRIX4FVPROC        glUniformMatrix4fv        = nullptr;
inline PFNGLUNIFORM1IPROC               glUniform1i               = nullptr;
inline PFNGLUNIFORM1FPROC               glUniform1f               = nullptr;
inline PFNGLUNIFORM3FPROC               glUniform3f               = nullptr;
inline PFNGLUNIFORM3FVPROC              glUniform3fv              = nullptr;
inline PFNGLUNIFORM4FPROC               glUniform4f               = nullptr;
inline PFNGLUNIFORM4FVPROC              glUniform4fv              = nullptr;
inline PFNGLACTIVETEXTUREPROC           glActiveTexture           = nullptr;
inline PFNGLGENERATEMIPMAPPROC          glGenerateMipmap          = nullptr;

inline bool loadOpenGLFunctions() {
    auto load = [](auto& fn, const char* name) -> bool {
        fn = reinterpret_cast<std::remove_reference_t<decltype(fn)>>(glfwGetProcAddress(name));
        if (!fn) {
            std::cerr << "[GL Loader] Failed to load: " << name << "\n";
            return false;
        }
        return true;
    };

    bool ok = true;
    ok &= load(glGenVertexArrays,         "glGenVertexArrays");
    ok &= load(glBindVertexArray,         "glBindVertexArray");
    ok &= load(glDeleteVertexArrays,      "glDeleteVertexArrays");
    ok &= load(glGenBuffers,              "glGenBuffers");
    ok &= load(glBindBuffer,              "glBindBuffer");
    ok &= load(glBufferData,              "glBufferData");
    ok &= load(glBufferSubData,           "glBufferSubData");
    ok &= load(glDeleteBuffers,           "glDeleteBuffers");
    ok &= load(glVertexAttribPointer,     "glVertexAttribPointer");
    ok &= load(glEnableVertexAttribArray, "glEnableVertexAttribArray");
    ok &= load(glCreateShader,            "glCreateShader");
    ok &= load(glShaderSource,            "glShaderSource");
    ok &= load(glCompileShader,           "glCompileShader");
    ok &= load(glGetShaderiv,             "glGetShaderiv");
    ok &= load(glGetShaderInfoLog,        "glGetShaderInfoLog");
    ok &= load(glDeleteShader,            "glDeleteShader");
    ok &= load(glCreateProgram,           "glCreateProgram");
    ok &= load(glAttachShader,            "glAttachShader");
    ok &= load(glLinkProgram,             "glLinkProgram");
    ok &= load(glGetProgramiv,            "glGetProgramiv");
    ok &= load(glGetProgramInfoLog,       "glGetProgramInfoLog");
    ok &= load(glUseProgram,              "glUseProgram");
    ok &= load(glDeleteProgram,           "glDeleteProgram");
    ok &= load(glGetUniformLocation,      "glGetUniformLocation");
    ok &= load(glUniformMatrix4fv,        "glUniformMatrix4fv");
    ok &= load(glUniform1i,               "glUniform1i");
    ok &= load(glUniform1f,               "glUniform1f");
    ok &= load(glUniform3f,               "glUniform3f");
    ok &= load(glUniform3fv,              "glUniform3fv");
    ok &= load(glUniform4f,               "glUniform4f");
    ok &= load(glUniform4fv,              "glUniform4fv");
    ok &= load(glActiveTexture,           "glActiveTexture");
    ok &= load(glGenerateMipmap,          "glGenerateMipmap");
    return ok;
}

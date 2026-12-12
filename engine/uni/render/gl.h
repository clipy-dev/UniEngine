#pragma once
// 統一 OpenGL 入口：
//   Android / Headless(Linux 測試) -> OpenGL ES 3.0（系統標頭）
//   Windows -> OpenGL 3.3 Core（opengl32 只有 1.1，其餘函式自己載入）
// 引擎的 shader 以 GLSL ES 3.00 撰寫，加上 UNI_GLSL_HEADER 即可兩邊共用。

#if defined(__ANDROID__) || defined(UNI_HEADLESS)

#include <GLES3/gl3.h>
#define UNI_GLSL_HEADER "#version 300 es\nprecision mediump float;\n"

namespace uni::gl { inline bool load() { return true; } }

#elif defined(_WIN32)

#include <windows.h>
#include <GL/gl.h>
#include <cstddef>

#define UNI_GLSL_HEADER "#version 330 core\n"

typedef char GLchar;
typedef std::ptrdiff_t GLsizeiptr;
typedef std::ptrdiff_t GLintptr;

#ifndef GL_ARRAY_BUFFER
#define GL_ARRAY_BUFFER         0x8892
#define GL_ELEMENT_ARRAY_BUFFER 0x8893
#define GL_STATIC_DRAW          0x88E4
#define GL_DYNAMIC_DRAW         0x88E8
#define GL_FRAGMENT_SHADER      0x8B30
#define GL_VERTEX_SHADER        0x8B31
#define GL_COMPILE_STATUS       0x8B81
#define GL_LINK_STATUS          0x8B82
#define GL_INFO_LOG_LENGTH      0x8B84
#endif
#ifndef GL_CLAMP_TO_EDGE
#define GL_CLAMP_TO_EDGE        0x812F
#endif
#ifndef GL_TEXTURE0
#define GL_TEXTURE0             0x84C0
#endif

// X-macro：回傳型別、名稱、參數
#define UNI_GL_FUNCS(X)                                                                    \
    X(void,   glGenBuffers,          (GLsizei n, GLuint* buffers))                         \
    X(void,   glDeleteBuffers,       (GLsizei n, const GLuint* buffers))                   \
    X(void,   glBindBuffer,          (GLenum target, GLuint buffer))                       \
    X(void,   glBufferData,          (GLenum target, GLsizeiptr size, const void* data, GLenum usage)) \
    X(void,   glBufferSubData,       (GLenum target, GLintptr offset, GLsizeiptr size, const void* data)) \
    X(void,   glGenVertexArrays,     (GLsizei n, GLuint* arrays))                          \
    X(void,   glDeleteVertexArrays,  (GLsizei n, const GLuint* arrays))                    \
    X(void,   glBindVertexArray,     (GLuint array))                                       \
    X(void,   glEnableVertexAttribArray, (GLuint index))                                   \
    X(void,   glVertexAttribPointer, (GLuint index, GLint size, GLenum type, GLboolean normalized, GLsizei stride, const void* pointer)) \
    X(GLuint, glCreateShader,        (GLenum type))                                        \
    X(void,   glShaderSource,        (GLuint shader, GLsizei count, const GLchar* const* string, const GLint* length)) \
    X(void,   glCompileShader,       (GLuint shader))                                      \
    X(void,   glGetShaderiv,         (GLuint shader, GLenum pname, GLint* params))         \
    X(void,   glGetShaderInfoLog,    (GLuint shader, GLsizei bufSize, GLsizei* length, GLchar* infoLog)) \
    X(void,   glDeleteShader,        (GLuint shader))                                      \
    X(GLuint, glCreateProgram,       (void))                                               \
    X(void,   glAttachShader,        (GLuint program, GLuint shader))                      \
    X(void,   glLinkProgram,         (GLuint program))                                     \
    X(void,   glGetProgramiv,        (GLuint program, GLenum pname, GLint* params))        \
    X(void,   glGetProgramInfoLog,   (GLuint program, GLsizei bufSize, GLsizei* length, GLchar* infoLog)) \
    X(void,   glDeleteProgram,       (GLuint program))                                     \
    X(void,   glUseProgram,          (GLuint program))                                     \
    X(GLint,  glGetUniformLocation,  (GLuint program, const GLchar* name))                 \
    X(void,   glUniformMatrix4fv,    (GLint location, GLsizei count, GLboolean transpose, const GLfloat* value)) \
    X(void,   glUniform1i,           (GLint location, GLint v0))                           \
    X(void,   glActiveTexture,       (GLenum texture))

#define UNI_GL_DECLARE(ret, name, args)       \
    typedef ret(APIENTRY* PFN_uni_##name) args; \
    extern PFN_uni_##name name;
UNI_GL_FUNCS(UNI_GL_DECLARE)
#undef UNI_GL_DECLARE

namespace uni::gl {
// 需在 GL context 為 current 時呼叫
bool load();
}

#else
#error "UniEngine: unsupported platform"
#endif

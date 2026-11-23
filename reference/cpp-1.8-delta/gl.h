// Minimal OpenGL 3.3 core loader + helpers (no external dependencies)
#pragma once
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif
#ifndef _WIN32
#define glActiveTexture glActiveTexture_sys_
#endif
#include <GL/gl.h>
#ifndef _WIN32
#undef glActiveTexture
#endif
#include "../third_party/GL/glext.h"
#include <string>
#include <vector>

#define LFX_GL_FUNCS(X) \
  X(PFNGLCREATESHADERPROC, glCreateShader) X(PFNGLSHADERSOURCEPROC, glShaderSource) X(PFNGLCOMPILESHADERPROC, glCompileShader) \
  X(PFNGLGETSHADERIVPROC, glGetShaderiv) X(PFNGLGETSHADERINFOLOGPROC, glGetShaderInfoLog) X(PFNGLCREATEPROGRAMPROC, glCreateProgram) \
  X(PFNGLATTACHSHADERPROC, glAttachShader) X(PFNGLLINKPROGRAMPROC, glLinkProgram) X(PFNGLGETPROGRAMIVPROC, glGetProgramiv) \
  X(PFNGLGETPROGRAMINFOLOGPROC, glGetProgramInfoLog) X(PFNGLUSEPROGRAMPROC, glUseProgram) X(PFNGLDELETESHADERPROC, glDeleteShader) \
  X(PFNGLGETUNIFORMLOCATIONPROC, glGetUniformLocation) X(PFNGLUNIFORM1IPROC, glUniform1i) X(PFNGLUNIFORM1FPROC, glUniform1f) \
  X(PFNGLUNIFORM2FPROC, glUniform2f) X(PFNGLUNIFORM3FPROC, glUniform3f) X(PFNGLUNIFORM4FPROC, glUniform4f) \
  X(PFNGLUNIFORM1FVPROC, glUniform1fv) X(PFNGLUNIFORM2FVPROC, glUniform2fv) X(PFNGLUNIFORMMATRIX4FVPROC, glUniformMatrix4fv) \
  X(PFNGLGENBUFFERSPROC, glGenBuffers) X(PFNGLBINDBUFFERPROC, glBindBuffer) X(PFNGLBUFFERDATAPROC, glBufferData) \
  X(PFNGLBUFFERSUBDATAPROC, glBufferSubData) X(PFNGLDELETEBUFFERSPROC, glDeleteBuffers) X(PFNGLGENVERTEXARRAYSPROC, glGenVertexArrays) \
  X(PFNGLBINDVERTEXARRAYPROC, glBindVertexArray) X(PFNGLDELETEVERTEXARRAYSPROC, glDeleteVertexArrays) \
  X(PFNGLENABLEVERTEXATTRIBARRAYPROC, glEnableVertexAttribArray) X(PFNGLVERTEXATTRIBPOINTERPROC, glVertexAttribPointer) \
  X(PFNGLVERTEXATTRIBDIVISORPROC, glVertexAttribDivisor) X(PFNGLDRAWELEMENTSINSTANCEDPROC, glDrawElementsInstanced) \
  X(PFNGLACTIVETEXTUREPROC, glActiveTexture) X(PFNGLGENERATEMIPMAPPROC, glGenerateMipmap) X(PFNGLBLENDFUNCSEPARATEPROC, glBlendFuncSeparate) \
  X(PFNGLGENFRAMEBUFFERSPROC, glGenFramebuffers) X(PFNGLBINDFRAMEBUFFERPROC, glBindFramebuffer) X(PFNGLFRAMEBUFFERTEXTURE2DPROC, glFramebufferTexture2D) \
  X(PFNGLCHECKFRAMEBUFFERSTATUSPROC, glCheckFramebufferStatus) X(PFNGLDELETEFRAMEBUFFERSPROC, glDeleteFramebuffers) \
  X(PFNGLGENRENDERBUFFERSPROC, glGenRenderbuffers) X(PFNGLBINDRENDERBUFFERPROC, glBindRenderbuffer) X(PFNGLRENDERBUFFERSTORAGEPROC, glRenderbufferStorage) \
  X(PFNGLRENDERBUFFERSTORAGEMULTISAMPLEPROC, glRenderbufferStorageMultisample) X(PFNGLFRAMEBUFFERRENDERBUFFERPROC, glFramebufferRenderbuffer) \
  X(PFNGLBLITFRAMEBUFFERPROC, glBlitFramebuffer) X(PFNGLUNIFORM3FVPROC, glUniform3fv) X(PFNGLUNIFORM4FVPROC, glUniform4fv) \
  X(PFNGLGENQUERIESPROC, glGenQueries) X(PFNGLBEGINQUERYPROC, glBeginQuery) X(PFNGLENDQUERYPROC, glEndQuery) \
  X(PFNGLGETQUERYOBJECTUIVPROC, glGetQueryObjectuiv) X(PFNGLGETQUERYOBJECTUI64VPROC, glGetQueryObjectui64v)

namespace lfxgl {
#define LFX_DECL(type, name) extern type name;
LFX_GL_FUNCS(LFX_DECL)
#undef LFX_DECL
bool load();
#ifndef _WIN32
extern void* (*hostGetProc)(const char*);
#endif
}  // namespace lfxgl
using namespace lfxgl;

namespace lfx {
struct Shader {
  GLuint prog = 0;
  bool build(const char* vs, const char* fs, const char* name);
  // uniform locations are looked up once and cached: glGetUniformLocation is a synchronous driver query, and several
  // hundred of them per frame stall multithreaded drivers. Call sites pass string literals, so the pointer is the key.
  GLint loc(const char* n) const {
    for (auto& e : cache) if (e.first == n) return e.second;
    GLint l = glGetUniformLocation(prog, n); cache.emplace_back(n, l); return l;
  }
  mutable std::vector<std::pair<const char*, GLint>> cache;
  void use() const { glUseProgram(prog); }
};
// Interleaved mesh: position(3) normal(3) color(3) [+ uv(2)]
struct Mesh {
  GLuint vao = 0, vbo = 0, ibo = 0, inst = 0; int count = 0, instCount = 0; bool dynamic = false, instShared = false;
  void upload(const std::vector<float>& v, const std::vector<uint32_t>& idx, bool withUV = false, bool dyn = false);
  void updateVerts(const std::vector<float>& v);
  void setInstances(const std::vector<float>& data);  // per instance: mat4 (16) + color (3)
  void shareInstances(const Mesh& src);               // draw this mesh with another mesh's instance buffer (a lower-detail prototype)
  void draw() const;
  void free();
};
std::string glErrorString();
}  // namespace lfx

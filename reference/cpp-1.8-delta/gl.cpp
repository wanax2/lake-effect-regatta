#include <cstdlib>
#include <cstdio>
#include "gl.h"
#include "perf.h"
#include <cstdio>

namespace lfxgl {
#define LFX_DEF(type, name) type name = nullptr;
LFX_GL_FUNCS(LFX_DEF)
#undef LFX_DEF
#ifdef _WIN32
static void* getProc(const char* n) {
  void* p = (void*)wglGetProcAddress(n);
  if (p == nullptr || p == (void*)0x1 || p == (void*)0x2 || p == (void*)0x3 || p == (void*)-1) {
    static HMODULE m = LoadLibraryA("opengl32.dll");
    p = (void*)GetProcAddress(m, n);
  }
  return p;
}
#else
// headless tools (Linux, EGL): the host sets the loader before calling load()
void* (*hostGetProc)(const char*) = nullptr;
static void* getProc(const char* n) { return hostGetProc ? hostGetProc(n) : nullptr; }
#endif
bool load() {
  bool ok = true;
#define LFX_LOAD(type, name) name = (type)getProc(#name); if (!name) { ok = false; std::fprintf(stderr, "missing GL function %s\n", #name); }
  LFX_GL_FUNCS(LFX_LOAD)
#undef LFX_LOAD
  return ok;
}
}  // namespace lfxgl

namespace lfx {
std::string glErrorString() { GLenum e = glGetError(); if (!e) return ""; char b[32]; std::snprintf(b, 32, "GL error 0x%x", e); return b; }

static GLuint compile(GLenum type, const char* src, const char* name, std::string& log) {
  GLuint s = glCreateShader(type);
  if (const char* dd = std::getenv("LFX_SHADERDUMP")) { std::string fn = std::string(dd) + "/" + name + (type == GL_VERTEX_SHADER ? ".vert" : ".frag"); if (FILE* f = std::fopen(fn.c_str(), "wb")) { std::fputs(src, f); std::fclose(f); } }   // for offline validation with glslangValidator
  glShaderSource(s, 1, &src, nullptr); glCompileShader(s);
  GLint ok = 0; glGetShaderiv(s, GL_COMPILE_STATUS, &ok);
  if (!ok) { char buf[4096]; glGetShaderInfoLog(s, 4096, nullptr, buf); log += std::string(name) + (type == GL_VERTEX_SHADER ? " (vertex): " : " (fragment): ") + buf; }
  return s;
}
bool Shader::build(const char* vs, const char* fs, const char* name) {
  cache.clear();
  std::string log;
  GLuint v = compile(GL_VERTEX_SHADER, vs, name, log), f = compile(GL_FRAGMENT_SHADER, fs, name, log);
  prog = glCreateProgram(); glAttachShader(prog, v); glAttachShader(prog, f); glLinkProgram(prog);
  GLint ok = 0; glGetProgramiv(prog, GL_LINK_STATUS, &ok);
  if (!ok) { char buf[4096]; glGetProgramInfoLog(prog, 4096, nullptr, buf); log += buf; }
  glDeleteShader(v); glDeleteShader(f);
  if (!log.empty()) {
#ifdef _WIN32
    MessageBoxA(nullptr, log.c_str(), "Shader error", MB_OK);
#else
    std::fprintf(stderr, "Shader error (%s):\n%s\n", name, log.c_str());
#endif
    return false;
  }
  return true;
}

void Mesh::upload(const std::vector<float>& v, const std::vector<uint32_t>& idx, bool withUV, bool dyn) {
  dynamic = dyn;
  if (!vao) { glGenVertexArrays(1, &vao); glGenBuffers(1, &vbo); glGenBuffers(1, &ibo); }
  glBindVertexArray(vao);
  glBindBuffer(GL_ARRAY_BUFFER, vbo); glBufferData(GL_ARRAY_BUFFER, v.size() * 4, v.data(), dyn ? GL_DYNAMIC_DRAW : GL_STATIC_DRAW);
  glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, ibo); glBufferData(GL_ELEMENT_ARRAY_BUFFER, idx.size() * 4, idx.data(), GL_STATIC_DRAW);
  int stride = (withUV ? 11 : 9) * 4;
  glEnableVertexAttribArray(0); glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, stride, (void*)0);
  glEnableVertexAttribArray(1); glVertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, stride, (void*)12);
  glEnableVertexAttribArray(2); glVertexAttribPointer(2, 3, GL_FLOAT, GL_FALSE, stride, (void*)24);
  if (withUV) { glEnableVertexAttribArray(3); glVertexAttribPointer(3, 2, GL_FLOAT, GL_FALSE, stride, (void*)36); }
  count = (int)idx.size();
  glBindVertexArray(0);
}
void Mesh::updateVerts(const std::vector<float>& v) { glBindBuffer(GL_ARRAY_BUFFER, vbo); glBufferSubData(GL_ARRAY_BUFFER, 0, v.size() * 4, v.data()); }
static void instAttribs() {
  int stride = 19 * 4;
  for (int i = 0; i < 4; i++) { glEnableVertexAttribArray(4 + i); glVertexAttribPointer(4 + i, 4, GL_FLOAT, GL_FALSE, stride, (void*)(size_t)(i * 16)); glVertexAttribDivisor(4 + i, 1); }
  glEnableVertexAttribArray(8); glVertexAttribPointer(8, 3, GL_FLOAT, GL_FALSE, stride, (void*)64); glVertexAttribDivisor(8, 1);
}
void Mesh::shareInstances(const Mesh& src) {
  if (!vao || !src.inst) return;
  glBindVertexArray(vao); glBindBuffer(GL_ARRAY_BUFFER, src.inst); instAttribs(); glBindVertexArray(0);
  inst = src.inst; instCount = src.instCount; instShared = true;
}
void Mesh::setInstances(const std::vector<float>& d) {
  glBindVertexArray(vao);
  if (!inst) glGenBuffers(1, &inst);
  glBindBuffer(GL_ARRAY_BUFFER, inst); glBufferData(GL_ARRAY_BUFFER, d.size() * 4, d.data(), GL_DYNAMIC_DRAW);
  int stride = 19 * 4;
  for (int i = 0; i < 4; i++) { glEnableVertexAttribArray(4 + i); glVertexAttribPointer(4 + i, 4, GL_FLOAT, GL_FALSE, stride, (void*)(size_t)(i * 16)); glVertexAttribDivisor(4 + i, 1); }
  glEnableVertexAttribArray(8); glVertexAttribPointer(8, 3, GL_FLOAT, GL_FALSE, stride, (void*)64); glVertexAttribDivisor(8, 1);
  instCount = (int)(d.size() / 19);
  glBindVertexArray(0);
}
void Mesh::draw() const {
  if (!vao || !count) return;
  if (Perf::noDraw) { Perf::draws++; Perf::tris += inst ? count / 3 * instCount : count / 3; return; }
  glBindVertexArray(vao);
  if (inst) { if (instCount) { glDrawElementsInstanced(GL_TRIANGLES, count, GL_UNSIGNED_INT, nullptr, instCount); Perf::draws++; Perf::tris += count / 3 * instCount; } }
  else { glDrawElements(GL_TRIANGLES, count, GL_UNSIGNED_INT, nullptr); Perf::draws++; Perf::tris += count / 3; }
  glBindVertexArray(0);
}
void Mesh::free() {
  if (vao) { glDeleteVertexArrays(1, &vao); glDeleteBuffers(1, &vbo); glDeleteBuffers(1, &ibo); if (inst && !instShared) glDeleteBuffers(1, &inst); }
  vao = vbo = ibo = inst = 0; count = instCount = 0; instShared = false;
}
}  // namespace lfx

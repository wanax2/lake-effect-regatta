// 2D immediate-mode UI: batched quads, stb_truetype text, simple widgets
#pragma once
#include "gl.h"
#include <string>
#include <vector>

namespace lfx {

struct Col { float r = 1, g = 1, b = 1, a = 1; };
inline Col rgba(uint32_t hex, float a = 1) { return {((hex >> 16) & 255) / 255.f, ((hex >> 8) & 255) / 255.f, (hex & 255) / 255.f, a}; }
struct Rect { float x = 0, y = 0, w = 0, h = 0; bool has(float px, float py) const { return px >= x && py >= y && px < x + w && py < y + h; } };

struct InputState {
  float mx = 0, my = 0, wheel = 0; bool down = false, pressed = false, released = false, rdown = false;
  void endFrame() { pressed = released = false; wheel = 0; }
};

class UI {
 public:
  bool init();
  void begin(int w, int h, float scale);
  void end();
  // primitives (pixel coordinates)
  void rect(Rect r, Col c);
  void rectOutline(Rect r, Col c, float t = 1);
  void roundRect(Rect r, float rad, Col c);
  void line(float x0, float y0, float x1, float y1, float w, Col c);
  void dashed(float x0, float y0, float x1, float y1, float w, float on, float off, Col c);
  void circle(float x, float y, float r, Col c, int seg = 24);
  void ring(float x, float y, float r, float w, Col c, int seg = 32);
  void sector(float x, float y, float r, float a0, float a1, Col c, int seg = 24);
  void tri(float x0, float y0, float x1, float y1, float x2, float y2, Col c);
  void poly(const std::vector<float>& xy, Col c);  // convex, fan
  void image(GLuint tex, Rect r, float u0 = 0, float v0 = 0, float u1 = 1, float v1 = 1, Col tint = {});
  // text: size is one of the baked sizes (nearest), align: 0 left, 1 centre, 2 right
  float text(float x, float y, const std::string& s, float size, Col c, int align = 0, bool bold = false);
  float textWidth(const std::string& s, float size, bool bold = false);
  float wrapText(Rect r, const std::string& s, float size, Col c, float lineH = 1.35f);  // returns height used
  void clip(Rect r);
  void noClip();
  // widgets
  InputState in;
  bool button(Rect r, const std::string& label, bool pressed = false, bool primary = false, bool enabled = true);
  bool slider(Rect r, double& v, double lo, double hi, double step);
  bool checkbox(Rect r, const std::string& label, bool& v);
  int selector(Rect r, const std::string& label);  // returns -1 / +1 when arrows clicked or wheel
  bool hot(Rect r) const { return r.has(in.mx, in.my); }
  float S = 1;  // UI scale
  float bakeS = 1;  // scale the font atlas was baked at
  int W = 0, H = 0;
  bool mouseUsed = false;  // a widget consumed the click this frame
 private:
  struct Vtx { float x, y, u, v, r, g, b, a; };
  std::vector<Vtx> verts; GLuint curTex = 0; int curMode = 0;
  Shader sh; GLuint vao = 0, vbo = 0, fontTex = 0;
  struct Glyph { float x0, y0, x1, y1, u0, v0, u1, v1, adv; };
  struct Face { float px; Glyph g[224]; float ascent; bool bold; };
  std::vector<Face> faces;
  int dragId = -1; const void* dragPtr = nullptr;
  void flush();
  void setTex(GLuint t, int mode);
  void quad(float x0, float y0, float x1, float y1, float u0, float v0, float u1, float v1, Col c);
  const Face& face(float size, bool bold) const;
  bool clipOn = false; Rect clipR;
};

std::vector<uint32_t> utf8Latin1(const std::string& s);

}  // namespace lfx

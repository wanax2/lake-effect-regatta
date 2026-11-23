#include "ui.h"
#include "perf.h"
#include "common.h"
#define STB_TRUETYPE_IMPLEMENTATION
#include "stb_truetype.h"
#include <cmath>
#include <cstring>

namespace lfx {

std::vector<uint32_t> utf8Latin1(const std::string& s) {
  std::vector<uint32_t> out; out.reserve(s.size());
  for (size_t i = 0; i < s.size();) {
    unsigned char c = (unsigned char)s[i]; uint32_t cp; int n;
    if (c < 0x80) { cp = c; n = 1; } else if ((c >> 5) == 6) { cp = c & 31; n = 2; } else if ((c >> 4) == 14) { cp = c & 15; n = 3; } else { cp = c & 7; n = 4; }
    for (int k = 1; k < n && i + k < s.size(); k++) cp = (cp << 6) | ((unsigned char)s[i + k] & 63);
    i += n;
    if (cp > 255) {  // map a few typographic characters into Latin-1
      switch (cp) {
        case 0x2014: case 0x2013: case 0x2212: cp = '-'; break;
        case 0x2018: case 0x2019: cp = '\''; break;
        case 0x201C: case 0x201D: cp = '"'; break;
        case 0x2026: out.push_back('.'); out.push_back('.'); cp = '.'; break;
        case 0x27F2: case 0x21BA: cp = '*'; break;
        default: cp = '?';
      }
    }
    out.push_back(cp);
  }
  return out;
}

static const char* VS = R"(#version 330 core
layout(location=0) in vec2 aP; layout(location=1) in vec2 aUV; layout(location=2) in vec4 aC;
uniform vec2 uScreen; out vec2 vUV; out vec4 vC;
void main(){ vUV = aUV; vC = aC; gl_Position = vec4(aP.x/uScreen.x*2.0-1.0, 1.0-aP.y/uScreen.y*2.0, 0.0, 1.0); })";
static const char* FS = R"(#version 330 core
in vec2 vUV; in vec4 vC; uniform sampler2D uTex; uniform int uMode; out vec4 o;
void main(){
  if (uMode == 1) { o = texture(uTex, vUV) * vC; return; }
  float a = vUV.x < 0.0 ? 1.0 : texture(uTex, vUV).r;
  o = vec4(vC.rgb, vC.a * a);
})";

static std::vector<unsigned char> loadFont(bool bold) {
  std::vector<std::string> cands;
  const char* windir = std::getenv("WINDIR");
  std::string fd = std::string(windir ? windir : "C:\\Windows") + "\\Fonts\\";
  if (bold) cands = {fd + "segoeuib.ttf", fd + "arialbd.ttf", fd + "tahomabd.ttf", dataPath("fonts/ui-bold.ttf"), dataPath("fonts/ui.ttf")};
  else cands = {fd + "segoeui.ttf", fd + "arial.ttf", fd + "tahoma.ttf", dataPath("fonts/ui.ttf")};
  for (auto& c : cands) { std::string s; try { s = readFile(c); } catch (...) { continue; } if (s.size() > 1000) return std::vector<unsigned char>(s.begin(), s.end()); }
  return {};
}

bool UI::init() {
  if (!sh.build(VS, FS, "ui")) return false;
  glGenVertexArrays(1, &vao); glGenBuffers(1, &vbo);
  glBindVertexArray(vao); glBindBuffer(GL_ARRAY_BUFFER, vbo);
  glEnableVertexAttribArray(0); glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, sizeof(Vtx), (void*)0);
  glEnableVertexAttribArray(1); glVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, sizeof(Vtx), (void*)8);
  glEnableVertexAttribArray(2); glVertexAttribPointer(2, 4, GL_FLOAT, GL_FALSE, sizeof(Vtx), (void*)16);
  glBindVertexArray(0);
  // bake fonts
  const int AW = 2048, AH = 2048;
  std::vector<unsigned char> atlas(AW * AH, 0);
  auto reg = loadFont(false), bld = loadFont(true);
  if (reg.empty()) { return true; }  // no font: UI draws shapes only
  if (bld.empty()) bld = reg;
  stbtt_pack_context pc;
  stbtt_PackBegin(&pc, atlas.data(), AW, AH, 0, 1, nullptr);
  const float sizes[] = {11, 13, 15, 18, 22, 30, 46};
  bakeS = S;
  for (int w = 0; w < 2; w++) {
    auto& data = w ? bld : reg;
    stbtt_fontinfo fi; stbtt_InitFont(&fi, data.data(), stbtt_GetFontOffsetForIndex(data.data(), 0));
    int asc, desc, gap; stbtt_GetFontVMetrics(&fi, &asc, &desc, &gap);
    for (float sz : sizes) {
      float px = std::round(sz * bakeS);
      stbtt_PackSetOversampling(&pc, px < 24 ? 2 : 1, px < 24 ? 2 : 1);
      stbtt_packedchar pcs[224];
      if (!stbtt_PackFontRange(&pc, data.data(), 0, px, 32, 224, pcs)) continue;
      Face f; f.px = sz; f.bold = w == 1; f.ascent = asc * stbtt_ScaleForPixelHeight(&fi, px);
      for (int i = 0; i < 224; i++) {
        auto& p = pcs[i];
        f.g[i] = {p.xoff, p.yoff, p.xoff2, p.yoff2, p.x0 / (float)AW, p.y0 / (float)AH, p.x1 / (float)AW, p.y1 / (float)AH, p.xadvance};
      }
      faces.push_back(f);
    }
  }
  stbtt_PackEnd(&pc);
  glGenTextures(1, &fontTex); glBindTexture(GL_TEXTURE_2D, fontTex);
  glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
  glTexImage2D(GL_TEXTURE_2D, 0, GL_R8, AW, AH, 0, GL_RED, GL_UNSIGNED_BYTE, atlas.data());
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR); glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE); glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
  glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
  return true;
}

void UI::begin(int w, int h, float scale) {
  W = w; H = h; (void)scale; verts.clear(); curTex = fontTex; curMode = 0; mouseUsed = false;
  glDisable(GL_DEPTH_TEST); glDisable(GL_CULL_FACE); glEnable(GL_BLEND);
  glBlendFuncSeparate(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA, GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
  if (!in.down) { dragPtr = nullptr; }
}
void UI::end() { flush(); noClip(); glDisable(GL_BLEND); glEnable(GL_DEPTH_TEST); }

void UI::flush() {
  if (verts.empty()) return;
  sh.use();
  glUniform2f(sh.loc("uScreen"), (float)W, (float)H); glUniform1i(sh.loc("uMode"), curMode); glUniform1i(sh.loc("uTex"), 0);
  glActiveTexture(GL_TEXTURE0); glBindTexture(GL_TEXTURE_2D, curTex);
  glBindVertexArray(vao); glBindBuffer(GL_ARRAY_BUFFER, vbo);
  glBufferData(GL_ARRAY_BUFFER, verts.size() * sizeof(Vtx), verts.data(), GL_STREAM_DRAW);
  glDrawArrays(GL_TRIANGLES, 0, (GLsizei)verts.size());
  Perf::draws++; Perf::tris += (int)verts.size() / 3; Perf::passDraws[Perf::G_UI]++; Perf::passTris[Perf::G_UI] += (int)verts.size() / 3;
  glBindVertexArray(0);
  verts.clear();
}
void UI::setTex(GLuint t, int mode) { if (t != curTex || mode != curMode) { flush(); curTex = t; curMode = mode; } }
void UI::clip(Rect r) { flush(); clipOn = true; clipR = r; glEnable(GL_SCISSOR_TEST); glScissor((int)r.x, (int)(H - r.y - r.h), (int)r.w, (int)r.h); }
void UI::noClip() { flush(); clipOn = false; glDisable(GL_SCISSOR_TEST); }

void UI::quad(float x0, float y0, float x1, float y1, float u0, float v0, float u1, float v1, Col c) {
  Vtx a{x0, y0, u0, v0, c.r, c.g, c.b, c.a}, b{x1, y0, u1, v0, c.r, c.g, c.b, c.a}, d{x1, y1, u1, v1, c.r, c.g, c.b, c.a}, e{x0, y1, u0, v1, c.r, c.g, c.b, c.a};
  verts.insert(verts.end(), {a, b, d, a, d, e});
}
void UI::rect(Rect r, Col c) { setTex(fontTex, 0); quad(r.x, r.y, r.x + r.w, r.y + r.h, -1, -1, -1, -1, c); }
void UI::rectOutline(Rect r, Col c, float t) { rect({r.x, r.y, r.w, t}, c); rect({r.x, r.y + r.h - t, r.w, t}, c); rect({r.x, r.y + t, t, r.h - 2 * t}, c); rect({r.x + r.w - t, r.y + t, t, r.h - 2 * t}, c); }
void UI::tri(float x0, float y0, float x1, float y1, float x2, float y2, Col c) {
  setTex(fontTex, 0);
  verts.push_back({x0, y0, -1, -1, c.r, c.g, c.b, c.a}); verts.push_back({x1, y1, -1, -1, c.r, c.g, c.b, c.a}); verts.push_back({x2, y2, -1, -1, c.r, c.g, c.b, c.a});
}
void UI::poly(const std::vector<float>& p, Col c) { size_t n = p.size() / 2; for (size_t i = 1; i + 1 < n; i++) tri(p[0], p[1], p[i * 2], p[i * 2 + 1], p[i * 2 + 2], p[i * 2 + 3], c); }
void UI::roundRect(Rect r, float rad, Col c) {
  rad = std::min(rad, std::min(r.w, r.h) / 2);
  rect({r.x + rad, r.y, r.w - 2 * rad, r.h}, c); rect({r.x, r.y + rad, rad, r.h - 2 * rad}, c); rect({r.x + r.w - rad, r.y + rad, rad, r.h - 2 * rad}, c);
  sector(r.x + rad, r.y + rad, rad, (float)PI, (float)(1.5 * PI), c, 6); sector(r.x + r.w - rad, r.y + rad, rad, (float)(1.5 * PI), (float)(2 * PI), c, 6);
  sector(r.x + r.w - rad, r.y + r.h - rad, rad, 0, (float)(0.5 * PI), c, 6); sector(r.x + rad, r.y + r.h - rad, rad, (float)(0.5 * PI), (float)PI, c, 6);
}
void UI::line(float x0, float y0, float x1, float y1, float w, Col c) {
  float dx = x1 - x0, dy = y1 - y0, l = std::sqrt(dx * dx + dy * dy); if (l < 1e-4f) return;
  float nx = -dy / l * w / 2, ny = dx / l * w / 2;
  tri(x0 + nx, y0 + ny, x1 + nx, y1 + ny, x1 - nx, y1 - ny, c); tri(x0 + nx, y0 + ny, x1 - nx, y1 - ny, x0 - nx, y0 - ny, c);
}
void UI::dashed(float x0, float y0, float x1, float y1, float w, float on, float off, Col c) {
  float dx = x1 - x0, dy = y1 - y0, l = std::sqrt(dx * dx + dy * dy); if (l < 1e-4f) return;
  for (float s = 0; s < l; s += on + off) { float e = std::min(l, s + on); line(x0 + dx * s / l, y0 + dy * s / l, x0 + dx * e / l, y0 + dy * e / l, w, c); }
}
// angles: 0 = +x (screen right), increasing clockwise (screen y down)
void UI::sector(float x, float y, float r, float a0, float a1, Col c, int seg) {
  for (int i = 0; i < seg; i++) {
    float t0 = a0 + (a1 - a0) * i / seg, t1 = a0 + (a1 - a0) * (i + 1) / seg;
    tri(x, y, x + std::cos(t0) * r, y + std::sin(t0) * r, x + std::cos(t1) * r, y + std::sin(t1) * r, c);
  }
}
void UI::circle(float x, float y, float r, Col c, int seg) { sector(x, y, r, 0, (float)(2 * PI), c, seg); }
void UI::ring(float x, float y, float r, float w, Col c, int seg) {
  for (int i = 0; i < seg; i++) {
    float t0 = (float)(2 * PI * i / seg), t1 = (float)(2 * PI * (i + 1) / seg);
    float ax = std::cos(t0), ay = std::sin(t0), bx = std::cos(t1), by = std::sin(t1), ri = r - w / 2, ro = r + w / 2;
    tri(x + ax * ri, y + ay * ri, x + ax * ro, y + ay * ro, x + bx * ro, y + by * ro, c); tri(x + ax * ri, y + ay * ri, x + bx * ro, y + by * ro, x + bx * ri, y + by * ri, c);
  }
}
void UI::image(GLuint tex, Rect r, float u0, float v0, float u1, float v1, Col tint) { setTex(tex, 1); quad(r.x, r.y, r.x + r.w, r.y + r.h, u0, v0, u1, v1, tint); }

const UI::Face& UI::face(float size, bool bold) const {
  const Face* best = &faces[0]; float bd = 1e9f;
  for (auto& f : faces) { float d = std::fabs(f.px * bakeS - size * S) + (f.bold != bold ? 1000 : 0); if (d < bd) { bd = d; best = &f; } }
  return *best;
}
float UI::textWidth(const std::string& s, float size, bool bold) {
  if (faces.empty()) return s.size() * size * 0.5f * S;
  const Face& f = face(size, bold); float k = size * S / std::round(f.px * bakeS), w = 0;
  for (uint32_t cp : utf8Latin1(s)) if (cp >= 32 && cp < 256) w += f.g[cp - 32].adv * k;
  return w;
}
float UI::text(float x, float y, const std::string& s, float size, Col c, int align, bool bold) {
  if (faces.empty()) return 0;
  float w = textWidth(s, size, bold);
  if (align == 1) x -= w / 2; else if (align == 2) x -= w;
  const Face& f = face(size, bold); float k = size * S / std::round(f.px * bakeS);
  setTex(fontTex, 0);
  float pen = std::round(x), base = std::round(y + f.ascent * k);
  for (uint32_t cp : utf8Latin1(s)) {
    if (cp < 32 || cp >= 256) continue;
    const Glyph& g = f.g[cp - 32];
    if (cp != 32) quad(pen + g.x0 * k, base + g.y0 * k, pen + g.x1 * k, base + g.y1 * k, g.u0, g.v0, g.u1, g.v1, c);
    pen += g.adv * k;
  }
  return w;
}
float UI::wrapText(Rect r, const std::string& s, float size, Col c, float lineH) {
  float y = r.y, lh = size * S * lineH; std::string line, word;
  auto flushLine = [&]() { text(r.x, y, line, size, c); y += lh; line.clear(); };
  for (size_t i = 0; i <= s.size(); i++) {
    char ch = i < s.size() ? s[i] : ' ';
    if (ch == ' ' || ch == '\n') {
      std::string cand = line.empty() ? word : line + " " + word;
      if (!line.empty() && textWidth(cand, size) > r.w) { flushLine(); line = word; } else line = cand;
      word.clear();
      if (ch == '\n') flushLine();
    } else word += ch;
  }
  if (!line.empty()) flushLine();
  return y - r.y;
}

// ---------------- widgets ----------------
static const Col C_BTN = rgba(0x1d2f3e, 0.95f), C_BTN_HOT = rgba(0x29425a, 0.95f), C_ON = rgba(0xf2a03d), C_TXT = rgba(0xe9eef2), C_DIM = rgba(0x9fb0bd);
bool UI::button(Rect r, const std::string& label, bool pressed, bool primary, bool enabled) {
  bool h = enabled && hot(r);
  Col bg = primary ? (h ? rgba(0xf6b45e) : C_ON) : pressed ? rgba(0x3a5873) : h ? C_BTN_HOT : C_BTN;
  if (!enabled) bg.a = 0.5f;
  roundRect(r, 6 * S, bg);
  if (pressed && !primary) rectOutline(r, C_ON, 2 * S);
  text(r.x + r.w / 2, r.y + r.h / 2 - 9 * S, label, 15, primary ? rgba(0x10202c) : enabled ? C_TXT : C_DIM, 1, primary || pressed);
  bool clicked = enabled && h && in.pressed && !mouseUsed;
  if (clicked) mouseUsed = true;
  return clicked;
}
bool UI::slider(Rect r, double& v, double lo, double hi, double step) {
  float ty = r.y + r.h / 2;
  rect({r.x, ty - 2 * S, r.w, 4 * S}, rgba(0x2c4153));
  float f = (float)((v - lo) / (hi - lo));
  rect({r.x, ty - 2 * S, r.w * f, 4 * S}, C_ON);
  circle(r.x + r.w * f, ty, 8 * S, hot(r) || dragPtr == &v ? rgba(0xffffff) : rgba(0xdde4ea));
  if (hot(r) && in.pressed && !mouseUsed) { dragPtr = &v; mouseUsed = true; }
  if (dragPtr == &v && in.down) {
    double nv = lo + clampd((in.mx - r.x) / r.w, 0, 1) * (hi - lo); nv = std::round(nv / step) * step; nv = clampd(nv, lo, hi);
    if (nv != v) { v = nv; return true; }
  }
  if (hot(r) && in.wheel != 0) { v = clampd(v + (in.wheel > 0 ? step : -step), lo, hi); return true; }
  return false;
}
bool UI::checkbox(Rect r, const std::string& label, bool& v) {
  Rect b{r.x, r.y + (r.h - 18 * S) / 2, 18 * S, 18 * S};
  roundRect(b, 4 * S, v ? C_ON : rgba(0x2c4153));
  if (v) { line(b.x + 4 * S, b.y + 9 * S, b.x + 8 * S, b.y + 13 * S, 2.5f * S, rgba(0x10202c)); line(b.x + 8 * S, b.y + 13 * S, b.x + 14 * S, b.y + 5 * S, 2.5f * S, rgba(0x10202c)); }
  text(b.x + 26 * S, r.y + r.h / 2 - 9 * S, label, 15, hot(r) ? rgba(0xffffff) : C_TXT);
  if (hot(r) && in.pressed && !mouseUsed) { v = !v; mouseUsed = true; return true; }
  return false;
}
int UI::selector(Rect r, const std::string& label) {
  roundRect(r, 6 * S, hot(r) ? C_BTN_HOT : C_BTN);
  float a = r.h;  // arrow buttons are square
  Rect L{r.x, r.y, a, r.h}, R{r.x + r.w - a, r.y, a, r.h};
  Col ac = rgba(0xf2a03d);
  float cy = r.y + r.h / 2, s = 5 * S;
  tri(L.x + a * 0.6f, cy - s, L.x + a * 0.6f, cy + s, L.x + a * 0.38f, cy, hot(L) ? rgba(0xffffff) : ac);
  tri(R.x + a * 0.4f, cy - s, R.x + a * 0.62f, cy, R.x + a * 0.4f, cy + s, hot(R) ? rgba(0xffffff) : ac);
  std::string lab = label; float maxW = r.w - 2 * a - 8 * S;
  while (lab.size() > 3 && textWidth(lab, 15) > maxW) lab = lab.substr(0, lab.size() - 4) + "...";
  text(r.x + r.w / 2, cy - 9 * S, lab, 15, C_TXT, 1);
  int d = 0;
  if (in.pressed && !mouseUsed) { if (hot(L)) d = -1; else if (hot(R) || hot(r)) d = 1; if (d) mouseUsed = true; }
  if (hot(r) && in.wheel != 0) d = in.wheel > 0 ? -1 : 1;
  return d;
}

}  // namespace lfx

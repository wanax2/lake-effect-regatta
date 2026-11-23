#include "chart.h"
#include "geo.h"
#include "depth.h"
#include <chrono>
#include <cstdio>
#include <set>

namespace lfx {
const double CHART_BANDS[6] = {0, 2, 5, 10, 20, 50};
const uint8_t CHART_FILL[6][3] = {{126, 182, 222}, {154, 201, 234}, {186, 220, 242}, {214, 235, 248}, {236, 245, 251}, {250, 252, 253}};
static const uint8_t LAND[3] = {240, 227, 190};

static double nowMs() { return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now().time_since_epoch()).count(); }

void ChartRaster::upload(int idx, const uint8_t* px, int n) {
  if (!tex[idx]) {
    glGenTextures(1, &tex[idx]); glBindTexture(GL_TEXTURE_2D, tex[idx]);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR); glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE); glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
  }
  glBindTexture(GL_TEXTURE_2D, tex[idx]);
  glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, n, n, 0, GL_RGBA, GL_UNSIGNED_BYTE, px);
}
static void depthColor(double x, double z, uint8_t* o, int8_t& b) {
  DepthInfo d = Geo::depthAt(x, z);
  if (d.depth < 0) { o[0] = LAND[0]; o[1] = LAND[1]; o[2] = LAND[2]; b = -1; }
  else {
    b = 0; while (b < 5 && d.depth >= CHART_BANDS[b + 1]) b++;
    for (int k = 0; k < 3; k++) o[k] = (d.src == 0 || d.src == 3) ? (uint8_t)(CHART_FILL[b][k] * 0.92 + 18) : CHART_FILL[b][k];
  }
  o[3] = 255;
}
void ChartRaster::request(double ncx, double ncz, double nspan, int nres) {
  char k[96]; std::snprintf(k, 96, "%.0f:%.0f:%.0f:%d:%d", ncx, ncz, nspan, nres, Geo::regionVersion());
  if (key == k) return;
  if (done) { back ^= 1; frontValid = true; fcx = cx; fcz = cz; fspan = span; }  // previous result becomes the front image
  key = k; cx = ncx; cz = ncz; span = nspan; res = nres; row = 0; done = false;
  img.assign((size_t)res * res * 4, 0); band.assign((size_t)res * res, 0);
  if (!frontValid) {  // quick preview so the chart is never blank
    const int r = 64; std::vector<uint8_t> p(r * r * 4); double st = span / r; int8_t b;
    for (int j = 0; j < r; j++) for (int i = 0; i < r; i++) depthColor(cx - span / 2 + (i + 0.5) * st, cz - span / 2 + (j + 0.5) * st, &p[(j * r + i) * 4], b);
    upload(back ^ 1, p.data(), r); frontValid = true; fcx = cx; fcz = cz; fspan = span;
  }
}
void ChartRaster::work(double budgetMs) {
  if (done || res == 0) return;
  double t0 = nowMs(), step = span / res, x0 = cx - span / 2, z0 = cz - span / 2;
  while (row < res && nowMs() - t0 < budgetMs) {
    int j = row;
    for (int i = 0; i < res; i++) depthColor(x0 + (i + 0.5) * step, z0 + (j + 0.5) * step, &img[((size_t)j * res + i) * 4], band[(size_t)j * res + i]);
    row++;
  }
  if (row >= res) {
    for (int j = 1; j < res; j++) for (int i = 1; i < res; i++) {
      int8_t a = band[j * res + i], l = band[j * res + i - 1], u = band[(j - 1) * res + i];
      if (a != l || a != u) {
        uint8_t* d = &img[((size_t)j * res + i) * 4];
        if (a == -1 || l == -1 || u == -1) { d[0] = 90; d[1] = 80; d[2] = 60; }
        else { d[0] = (uint8_t)std::max(0, d[0] - 70); d[1] = (uint8_t)std::max(0, d[1] - 55); d[2] = (uint8_t)std::max(0, d[2] - 30); }
      }
    }
    upload(back, img.data(), res); done = true; frontValid = false;
  }
}
void ChartRaster::draw(UI& ui, Rect r, double vcx, double vcz, double vspan) {
  double sc = std::min(r.w, r.h) / vspan;
  auto put = [&](GLuint t, double ccx, double ccz, double cspan) {
    if (!t) return;
    float px = (float)(r.x + r.w / 2 + (ccx - cspan / 2 - vcx) * sc), pz = (float)(r.y + r.h / 2 + (ccz - cspan / 2 - vcz) * sc);
    ui.image(t, {px, pz, (float)(cspan * sc), (float)(cspan * sc)});
  };
  if (done) put(tex[back], cx, cz, span);
  else if (frontValid) put(tex[back ^ 1], fcx, fcz, fspan);
}

static Col aidCol(int c) {
  switch (c) { case 1: return rgba(0xffffff); case 2: return rgba(0x111111); case 3: return rgba(0xd4202a); case 4: return rgba(0x1a8a3a); case 6: return rgba(0xe8c21a); case 11: return rgba(0xe07b1a); default: return rgba(0x7a3fa0); }
}
static std::string shortName(std::string n) {
  for (const char* s : {" Lighted Buoy", " Lighted Bell Buoy", " Lighted Whistle Buoy", " Buoy", " Light", " Daybeacon"}) { auto p = n.find(s); if (p != std::string::npos) n = n.substr(0, p); }
  return n;
}
void drawChartOverlays(UI& ui, const std::function<float(double)>& tx, const std::function<float(double)>& tz, double sc, double span, double x0, double z0, double x1, double z1) {
  (void)sc;
  auto inV = [&](V2 p) { return p.x > x0 && p.x < x1 && p.z > z0 && p.z < z1; };
  float S = ui.S;
  if (span < 7000) {
    std::set<long long> used; float sep = 26 * S;
    for (auto& s : Depth::soundings) {
      if (!inV(s.p)) continue;
      float px = tx(s.p.x), pz = tz(s.p.z); long long k = (long long)std::floor(px / sep) * 100000 + (long long)std::floor(pz / sep);
      if (!used.insert(k).second) continue;
      char b[16]; if (s.depth < 10) std::snprintf(b, 16, "%.1f", s.depth); else std::snprintf(b, 16, "%.0f", s.depth);
      ui.text(px, pz - 6 * S, b, 11, rgba(0x1e2d3c, 0.8f), 1);
    }
  }
  if (span < 15000) {
    Col hc = rgba(0x3a2a5a); float r = 3 * S;
    for (auto& h : Depth::hazards) {
      if (!inV(h.p)) continue; float px = tx(h.p.x), pz = tz(h.p.z);
      if (h.type == "WRECKS") { ui.line(px - r * 1.5f, pz, px + r * 1.5f, pz, S, hc); ui.line(px, pz - r, px, pz + r, S, hc); }
      else if (h.type == "UWTROC") { ui.line(px - r, pz - r, px + r, pz + r, S, hc); ui.line(px + r, pz - r, px - r, pz + r, S, hc); ui.line(px - r, pz, px + r, pz, S, hc); }
      else ui.ring(px, pz, r * 1.3f, S, hc, 10);
    }
  }
  if (span < 40000) {
    for (auto& a : Depth::aids) {
      if (!inV(a.p)) continue;
      float px = tx(a.p.x), pz = tz(a.p.z), r = (float)(span < 8000 ? 4 : 2.5) * S;
      if (a.type == "LIGHTS") { ui.sector(px, pz, r * 2.2f, (float)(-1.9 - PI / 2 + PI / 2), (float)(-1.2), rgba(0xc828aa, 0.55f), 6); continue; }
      Col c = aidCol(a.colour), ol = rgba(0x222222);
      if (a.type.rfind("BCN", 0) == 0) { ui.rect({px - r * 0.6f - S * 0.8f, pz - r * 1.6f - S * 0.8f, r * 1.2f + 1.6f * S, r * 1.6f + 1.6f * S}, ol); ui.rect({px - r * 0.6f, pz - r * 1.6f, r * 1.2f, r * 1.6f}, c); }
      else if (a.shape == 1) { ui.rect({px - r * 0.7f - S * 0.8f, pz - r * 1.4f - S * 0.8f, r * 1.4f + 1.6f * S, r * 1.4f + 1.6f * S}, ol); ui.rect({px - r * 0.7f, pz - r * 1.4f, r * 1.4f, r * 1.4f}, c); }
      else if (a.shape == 2) { ui.tri(px - r - S, pz + S * 0.6f, px + r + S, pz + S * 0.6f, px, pz - r * 1.6f - 1.4f * S, ol); ui.tri(px - r * 0.8f, pz, px + r * 0.8f, pz, px, pz - r * 1.6f, c); }
      else { ui.circle(px, pz - r * 0.6f, r * 0.8f + S, ol, 10); ui.circle(px, pz - r * 0.6f, r * 0.8f, c, 10); }
      if (span < 4000 && !a.name.empty()) ui.text(px + r + 3 * S, pz - r - 8 * S, shortName(a.name), 11, rgba(0x4a2a5a));
    }
  }
}
}  // namespace lfx

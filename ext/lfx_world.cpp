// LfxWorld: the venue's world for the scene - terrain chunks with ground cover, trees, shore rocks, reeds and cottages
// (built on a worker thread), depth grids for the water, harbour structures from OpenStreetMap, the mapped buildings
// and roads, landmarks (lighthouses, bridges, towers, skylines), and the weather the sky / fog / rain / lightning draw.
// Scene coordinates = sim coordinates minus the session origin.
#include "lfx_common.h"
#include "sim/depth.h"
#include "sim/env.h"
#include "sim/geo.h"
#include "sim/scenery.h"
#include "sim/boatmodel.h"
#include "json.hpp"
#include <atomic>
#include <condition_variable>
#include <deque>
#include <mutex>
#include <thread>
#include <unordered_map>

namespace lfxg {
using namespace lfx;
using json = nlohmann::json;

namespace {
inline double h01(uint32_t a, uint32_t b, uint32_t c) { uint32_t h = a * 73856093u ^ b * 19349663u ^ c * 83492791u; h ^= h >> 13; h *= 0x5bd1e995u; h ^= h >> 15; return (h & 0xffffff) / 16777216.0; }
inline float hashf(int a, int b, int c) { return (float)h01((uint32_t)a, (uint32_t)b, (uint32_t)c); }

// ---------------------------------------------------------------- prop models (instanced)
// Vertex colour rgb = shade (multiplied by the instance colour), alpha = how much the vertex sways in the wind (0 = bark).
struct TM {
  Geom g; std::vector<float> uvk;   // uvk: u, v, alpha per vertex
  uint32_t vert(Vec3 p, Vec3 c, float a) { uvk.push_back(0); uvk.push_back(0); uvk.push_back(a); return g.vert(p, {0, 1, 0}, c); }
  void tri(uint32_t a, uint32_t b, uint32_t c) { g.tri(a, b, c); }
  // normals of the vertices from v0 on: face normals, bent `lean` of the way toward "away from centre" (soft crowns)
  void normals(uint32_t v0, Vec3 centre, float lean) {
    size_t nv = g.v.size() / 9; std::vector<Vec3> acc(nv, Vec3{0, 0, 0});
    auto P = [&](uint32_t k) { return Vec3{g.v[k * 9], g.v[k * 9 + 1], g.v[k * 9 + 2]}; };
    for (size_t k = 0; k + 2 < g.i.size(); k += 3) {
      uint32_t a = g.i[k], b = g.i[k + 1], c = g.i[k + 2]; if (a < v0) continue;
      Vec3 fn = (P(b) - P(a)).cross(P(c) - P(a)); acc[a] = acc[a] + fn; acc[b] = acc[b] + fn; acc[c] = acc[c] + fn;
    }
    for (size_t k = v0; k < nv; k++) {
      Vec3 nn = acc[k].norm(); if (lean > 0) nn = (nn * (1 - lean) + (P((uint32_t)k) - centre).norm() * lean).norm();
      if (nn.length() < 0.5f) nn = {0, 1, 0};
      g.v[k * 9 + 3] = nn.x; g.v[k * 9 + 4] = nn.y; g.v[k * 9 + 5] = nn.z;
    }
  }
  void limb(Vec3 a, Vec3 b, float ra, float rb, int seg, Vec3 col) {
    uint32_t v0 = (uint32_t)(g.v.size() / 9); Vec3 d = (b - a).norm(), up = std::fabs(d.y) > 0.9f ? Vec3{1, 0, 0} : Vec3{0, 1, 0}, s = d.cross(up).norm(), t = s.cross(d).norm();
    for (int k = 0; k <= seg; k++) { float an = (float)(2 * PI * k / seg); Vec3 o = s * std::cos(an) + t * std::sin(an); vert(a + o * ra, col * (0.8f + 0.2f * hashf(k, seg, 7)), 0); vert(b + o * rb, col, 0); }
    for (int k = 0; k < seg; k++) { uint32_t p = v0 + k * 2; tri(p, p + 2, p + 1); tri(p + 2, p + 3, p + 1); }
    normals(v0, a, 0);
  }
  void blob(Vec3 c0, Vec3 r, int seg, int rings, uint32_t seed, Vec3 crown, float crownR, float lump = 0.24f) {
    uint32_t v0 = (uint32_t)(g.v.size() / 9);
    for (int j = 0; j <= rings; j++) for (int k = 0; k <= seg; k++) {
      float phi = (float)(PI * j / rings), th = (float)(2 * PI * k / seg);
      Vec3 dir{std::sin(phi) * std::cos(th), std::cos(phi), std::sin(phi) * std::sin(th)};
      float d = 1 + lump * 2 * (hashf((j == 0 || j == rings) ? 0 : k % seg, j, (int)seed) - 0.5f);
      Vec3 p{c0.x + dir.x * r.x * d, c0.y + dir.y * r.y * d, c0.z + dir.z * r.z * d};
      float ao = 0.50f + 0.50f * (float)clampd((p.y - (crown.y - crownR)) / (2 * crownR), 0, 1);
      ao *= 0.72f + 0.28f * (float)clampd((p - crown).length() / crownR, 0, 1);
      ao *= 0.9f + 0.2f * hashf(k % seg, j + 31, (int)seed);
      vert(p, {ao, ao, ao}, (float)clampd(0.35 + 0.65 * (p.y - (crown.y - crownR)) / (2 * crownR), 0.1, 1));
    }
    for (int j = 0; j < rings; j++) for (int k = 0; k < seg; k++) { uint32_t a = v0 + j * (seg + 1) + k, b = a + 1, cc = a + seg + 1, e = cc + 1; if (j > 0) tri(a, cc, b); if (j < rings - 1) tri(b, cc, e); }
    normals(v0, crown, 0.55f);
  }
  void whorl(float y, float h, float r, int seg, uint32_t seed, float top) {
    uint32_t v0 = (uint32_t)(g.v.size() / 9);
    uint32_t apex = vert({0, y + h, 0}, {0.62f, 0.62f, 0.62f}, 0.25f * y / top);
    for (int k = 0; k <= seg; k++) {
      float an = (float)(2 * PI * k / seg), rr = r * (0.82f + 0.36f * hashf(k % seg, (int)seed, 3)), dy = -0.12f * r * hashf(k % seg, (int)seed, 5);
      float sh = 0.78f + 0.22f * hashf(k % seg, (int)seed, 9);
      vert({std::cos(an) * rr, y + dy, std::sin(an) * rr}, {sh, sh, sh}, (float)clampd(0.3 + 0.7 * y / top, 0, 1));
    }
    uint32_t under = vert({0, y + h * 0.28f, 0}, {0.30f, 0.30f, 0.30f}, 0.1f);
    for (int k = 0; k < seg; k++) { tri(apex, v0 + 1 + k, v0 + 2 + k); tri(under, v0 + 2 + k, v0 + 1 + k); }
    normals(v0, {0, y + h * 0.3f, 0}, 0.35f);
  }
  void box(Vec3 c0, Vec3 s, Vec3 col, float a = 0) {
    Geom b = lfx::box(s, col, c0); uint32_t v0 = (uint32_t)(g.v.size() / 9); g.append(b);
    for (size_t k = v0; k < g.v.size() / 9; k++) { uvk.push_back(0); uvk.push_back(0); uvk.push_back(a); }
  }
  void add(const Geom& o, float a) { g.append(o); while (uvk.size() < g.v.size() / 9 * 3) { uvk.push_back(0); uvk.push_back(0); uvk.push_back(a); } }
  Dictionary dict() const { return geomDict(g, &uvk); }
};
const Vec3 BARK{0.30f, 0.24f, 0.19f}, BIRCH{0.78f, 0.76f, 0.70f};

TM propModel(int kind) {
  TM m;
  switch (kind) {
    case 0: {   // spruce / white pine: a straight trunk and seven drooping whorls, about 17 m
      m.limb({0, -0.6f, 0}, {0, 15.5f, 0}, 0.30f, 0.05f, 6, BARK);
      float top = 17; for (int k = 0; k < 7; k++) { float f = k / 6.0f; m.whorl(2.6f + f * 11.2f, 4.6f - 2.0f * f, 3.9f * (1 - 0.80f * f), 9, 40 + k, top); }
      break; }
    case 1: {   // maple / oak: a short bole, three limbs and a broad crown of leaf masses, about 14 m
      m.limb({0, -0.6f, 0}, {0, 5.2f, 0}, 0.42f, 0.30f, 7, BARK);
      Vec3 crown{0, 9.4f, 0};
      const float L[3][3] = {{2.6f, 8.2f, 0.8f}, {-1.9f, 8.6f, 1.8f}, {-0.4f, 8.8f, -2.5f}};
      for (auto& l : L) m.limb({0, 4.6f, 0}, {l[0], l[1], l[2]}, 0.24f, 0.10f, 5, BARK);
      const float B[7][4] = {{0, 10.6f, 0, 3.6f}, {3.0f, 8.6f, 0.9f, 2.9f}, {-2.4f, 9.0f, 2.2f, 3.0f}, {-0.6f, 9.1f, -3.0f, 2.9f}, {1.6f, 11.6f, -1.6f, 2.5f}, {-2.0f, 11.3f, -0.4f, 2.5f}, {1.2f, 7.4f, 2.8f, 2.2f}};
      int q = 0; for (auto& b : B) m.blob({b[0], b[1], b[2]}, {b[3], b[3] * 0.82f, b[3]}, 8, 6, 100 + q++, crown, 5.6f);
      break; }
    case 2: {   // poplar / elm: tall and narrow, about 19 m
      m.limb({0, -0.6f, 0}, {0, 9.0f, 0}, 0.34f, 0.16f, 6, BIRCH * 0.75f);
      Vec3 crown{0, 11.5f, 0};
      const float B[5][5] = {{0, 7.2f, 0, 2.6f, 2.4f}, {0.5f, 10.4f, 0.3f, 3.2f, 3.0f}, {-0.4f, 13.6f, -0.3f, 2.9f, 3.0f}, {0.2f, 16.4f, 0.2f, 2.1f, 2.8f}, {0, 18.6f, 0, 1.2f, 1.8f}};
      int q = 0; for (auto& b : B) m.blob({b[0], b[1], b[2]}, {b[3], b[4], b[3]}, 8, 6, 200 + q++, crown, 7.8f, 0.2f);
      break; }
    case 3: {   // shrub / young tree
      m.limb({0, -0.4f, 0}, {0, 1.8f, 0}, 0.13f, 0.08f, 5, BARK);
      Vec3 crown{0, 3.0f, 0};
      m.blob({0, 3.3f, 0}, {2.3f, 2.0f, 2.3f}, 7, 5, 300, crown, 2.8f); m.blob({1.3f, 2.2f, 0.6f}, {1.6f, 1.3f, 1.6f}, 6, 4, 301, crown, 2.8f); m.blob({-1.1f, 2.4f, -0.9f}, {1.5f, 1.3f, 1.5f}, 6, 4, 302, crown, 2.8f);
      break; }
    case 4: {   // shore rock / riprap boulder (unit size, angular)
      const int seg = 7, rings = 5;
      for (int j = 0; j <= rings; j++) for (int k = 0; k <= seg; k++) {
        float phi = (float)(PI * j / rings), th = (float)(2 * PI * k / seg); Vec3 dir{std::sin(phi) * std::cos(th), std::cos(phi), std::sin(phi) * std::sin(th)};
        float d = 0.72f + 0.5f * hashf((j == 0 || j == rings) ? 0 : k % seg, j, 77); float sh = 0.75f + 0.25f * hashf(k % seg, j, 78);
        m.vert({dir.x * d, dir.y * d * 0.8f, dir.z * d}, {sh, sh, sh}, 0);
      }
      for (int j = 0; j < rings; j++) for (int k = 0; k < seg; k++) { uint32_t a = j * (seg + 1) + k, b = a + 1, cc = a + seg + 1, e = cc + 1; if (j > 0) m.tri(a, cc, b); if (j < rings - 1) m.tri(b, cc, e); }
      m.normals(0, {0, 0, 0}, 0.2f);
      break; }
    case 5: {   // a clump of reeds: thin blades
      for (int q = 0; q < 14; q++) {
        float a = q * 2.4f, r = 0.15f + 0.07f * q, h = 1.5f + 1.1f * hashf(q, 1, 55), w = 0.035f, lx = 0.35f * (hashf(q, 2, 55) - 0.5f), lz = 0.35f * (hashf(q, 3, 55) - 0.5f);
        Vec3 b{std::cos(a) * r, -0.3f, std::sin(a) * r}, s{std::cos(a + 1.3f) * w, 0, std::sin(a + 1.3f) * w}; float sh = 0.7f + 0.3f * hashf(q, 4, 55);
        uint32_t v0 = m.vert(b - s, {sh * 0.7f, sh * 0.7f, sh * 0.7f}, 0.02f); m.vert(b + s, {sh * 0.7f, sh * 0.7f, sh * 0.7f}, 0.02f); m.vert({b.x + lx, b.y + h, b.z + lz}, {sh, sh, sh}, 1);
        m.tri(v0, v0 + 1, v0 + 2);
      }
      m.normals(0, {0, -5, 0}, 0.8f);
      break; }
    case 6: {   // cottage dock: runs out along -z from the bank, with a swim platform
      Vec3 wood{0.56f, 0.47f, 0.36f}, dark{0.26f, 0.23f, 0.20f};
      m.box({0, 0.55f, -5.0f}, {1.7f, 0.16f, 11}, wood); m.box({2.1f, 0.55f, -9.0f}, {2.6f, 0.16f, 3.2f}, wood);
      for (float z : {-1.5f, -5.5f, -10.0f}) for (float x : {-0.8f, 0.8f}) m.box({x, -0.4f, z}, {0.16f, 2.4f, 0.16f}, dark);
      break; }
    case 7: {   // cottage: walls (alpha 1: windows drawn by the shader) under a gable roof
      Vec3 wall{1, 1, 1}, roof{0.36f, 0.33f, 0.32f};
      m.box({0, 2.6f, 0}, {8, 5.2f, 11}, wall, 1.0f);
      uint32_t v0 = (uint32_t)(m.g.v.size() / 9);
      Vec3 a{-4.6f, 5.2f, -5.9f}, b{4.6f, 5.2f, -5.9f}, c{4.6f, 5.2f, 5.9f}, d{-4.6f, 5.2f, 5.9f}, r0{0, 8.2f, -5.9f}, r1{0, 8.2f, 5.9f};
      uint32_t A = m.vert(a, roof, 0), B = m.vert(b, roof, 0), C = m.vert(c, roof, 0), D = m.vert(d, roof, 0), R0 = m.vert(r0, roof, 0), R1 = m.vert(r1, roof, 0);
      m.tri(A, R0, R1); m.tri(A, R1, D); m.tri(B, C, R1); m.tri(B, R1, R0);
      uint32_t ga = m.vert({-4.0f, 5.2f, -5.5f}, wall, 1), gb = m.vert({4.0f, 5.2f, -5.5f}, wall, 1), gc = m.vert({0, 7.9f, -5.5f}, wall, 1); m.tri(ga, gc, gb);
      uint32_t gd = m.vert({-4.0f, 5.2f, 5.5f}, wall, 1), ge = m.vert({4.0f, 5.2f, 5.5f}, wall, 1), gf = m.vert({0, 7.9f, 5.5f}, wall, 1); m.tri(gd, ge, gf);
      m.normals(v0, {0, 4, 0}, 0);
      break; }
  }
  return m;
}

// ---------------------------------------------------------------- harbour structures
void moundSegment(Geom& g, Vec3 a, Vec3 b, float baseW, float topW, float top, float bot, uint32_t seed) {
  Vec3 d = b - a; d.y = 0; float L = d.length(); if (L < 1e-3f) { d = {1, 0, 0}; L = 0; } else d = d * (1.0f / L);
  Vec3 sd{-d.z, 0, d.x};
  auto rockCol = [&](float f) { float v = 0.85f + 0.15f * f; return Vec3{0.80f * v, 0.78f * v, 0.73f * v}; };
  float ext = 4.0f; Vec3 A = a - d * ext, B = b + d * ext;
  Vec3 pts[8] = {A - sd * baseW * 0.5f, A - sd * topW * 0.5f, A + sd * topW * 0.5f, A + sd * baseW * 0.5f, B - sd * baseW * 0.5f, B - sd * topW * 0.5f, B + sd * topW * 0.5f, B + sd * baseW * 0.5f};
  float ys[4] = {bot, top, top, bot}; float f = ((seed * 2654435761u) >> 8 & 255) / 255.0f;
  for (int k = 0; k < 3; k++) {
    Vec3 p0 = pts[k], p1 = pts[k + 1], p2 = pts[k + 5], p3 = pts[k + 4];
    p0.y = ys[k]; p1.y = ys[k + 1]; p2.y = ys[k + 1]; p3.y = ys[k];
    Vec3 n = (p1 - p0).cross(p3 - p0).norm(); if (n.y < 0) n = n * -1.0f;
    Vec3 c = k == 1 ? rockCol(0.6f + 0.4f * f) * 1.08f : rockCol(f);
    uint32_t i0 = g.vert(p0, n, c), i1 = g.vert(p1, n, c), i2 = g.vert(p2, n, c), i3 = g.vert(p3, n, c);
    g.tri(i0, i1, i2); g.tri(i0, i2, i3);
  }
}
void deckSegment(Geom& g, V2 a, V2 b, float w, float top, float bot, Vec3 col) {
  V2 d = b - a; double L = len(d); if (L < 0.2) return; d = d * (1.0 / L);
  float h = (top - bot); Geom bx = box({w, h, (float)L + 0.6f}, col, {0, bot + h / 2, 0});
  float ang = (float)std::atan2(d.x, -d.z); bx.transform(Mat4::translate((float)((a.x + b.x) / 2), 0, (float)((a.z + b.z) / 2)) * Mat4::rotY(-ang)); g.append(bx);
}
void fillPolygon(Geom& g, std::vector<V2> P, float top, float bot, Vec3 col) {
  if (P.size() > 2 && len(P.front() - P.back()) < 0.01) P.pop_back();
  int n = (int)P.size(); if (n < 3 || n > 4000) return;
  double area = 0; for (int i = 0; i < n; i++) { const V2 &a = P[i], &b = P[(i + 1) % n]; area += a.x * b.z - b.x * a.z; }
  if (area < 0) std::reverse(P.begin(), P.end());
  std::vector<int> idx(n); for (int i = 0; i < n; i++) idx[i] = i;
  std::vector<uint32_t> vt(n); for (int i = 0; i < n; i++) vt[i] = g.vert({(float)P[i].x, top, (float)P[i].z}, {0, 1, 0}, col);
  auto cross = [](V2 a, V2 b, V2 c) { return (b.x - a.x) * (c.z - a.z) - (b.z - a.z) * (c.x - a.x); };
  int guard = 0;
  while (idx.size() > 3 && guard++ < 20000) {
    bool cut = false; int m = (int)idx.size();
    for (int k = 0; k < m; k++) {
      int i0 = idx[(k + m - 1) % m], i1 = idx[k], i2 = idx[(k + 1) % m];
      if (cross(P[i0], P[i1], P[i2]) <= 0) continue;
      bool inside = false;
      for (int q = 0; q < m && !inside; q++) { int j = idx[q]; if (j == i0 || j == i1 || j == i2) continue; if (cross(P[i0], P[i1], P[j]) >= 0 && cross(P[i1], P[i2], P[j]) >= 0 && cross(P[i2], P[i0], P[j]) >= 0) inside = true; }
      if (inside) continue;
      g.tri(vt[i0], vt[i2], vt[i1]); idx.erase(idx.begin() + k); cut = true; break;
    }
    if (!cut) break;
  }
  if (idx.size() == 3) g.tri(vt[idx[0]], vt[idx[2]], vt[idx[1]]);
  for (int i = 0; i < n; i++) {
    V2 a = P[i], b = P[(i + 1) % n]; V2 d = b - a; double L = len(d); if (L < 0.01) continue; Vec3 nn{(float)(d.z / L), 0, (float)(-d.x / L)};
    Vec3 c2 = col * 0.85f;
    uint32_t q0 = g.vert({(float)a.x, top, (float)a.z}, nn, c2), q1 = g.vert({(float)b.x, top, (float)b.z}, nn, c2), q2 = g.vert({(float)b.x, bot, (float)b.z}, nn, c2), q3 = g.vert({(float)a.x, bot, (float)a.z}, nn, c2);
    g.tri(q0, q1, q2); g.tri(q0, q2, q3);
  }
}
bool inPolyW(const std::vector<V2>& P, V2 q) {
  bool in = false; for (size_t i = 0, j = P.size() - 1; i < P.size(); j = i++) if (((P[i].z > q.z) != (P[j].z > q.z)) && (q.x < (P[j].x - P[i].x) * (q.z - P[i].z) / (P[j].z - P[i].z + 1e-12) + P[i].x)) in = !in; return in;
}

// Marina basins: the elevation data is too coarse for the water between the docks of a marina and often fills it in,
// which leaves docks lying in a lawn and berths with no water. Low ground close to the shore and right beside a mapped
// dock is drawn (and treated for berths and surf) as water.
struct PierSeg { V2 a, b; };
std::vector<PierSeg> gPiers; std::unordered_map<long long, std::vector<int>> gPierGrid; const double PG = 64, PIER_R = 14;
void pierIndex(double ox, double oz) {
  gPiers.clear(); gPierGrid.clear();
  const auto& H = Geo::harbours;
  for (size_t i = 0; i < H.size(); i++) {
    const auto& h = H[i]; if (h.type != "pier" || h.area || h.width > 5) continue;
    const auto& v = Geo::harbourXZ(i); if (v.size() < 2 || !Geo::inRegion(v[0].x, v[0].z) || std::hypot(v[0].x - ox, v[0].z - oz) > 9000) continue;
    for (size_t k = 0; k + 1 < v.size(); k++) {
      double L = std::hypot(v[k + 1].x - v[k].x, v[k + 1].z - v[k].z); if (L < 0.3 || L > 600) continue;
      int id = (int)gPiers.size(); gPiers.push_back({v[k], v[k + 1]});
      double x0 = std::min(v[k].x, v[k + 1].x) - PIER_R, x1 = std::max(v[k].x, v[k + 1].x) + PIER_R, z0 = std::min(v[k].z, v[k + 1].z) - PIER_R, z1 = std::max(v[k].z, v[k + 1].z) + PIER_R;
      for (int gx = (int)std::floor(x0 / PG); gx <= (int)std::floor(x1 / PG); gx++) for (int gz = (int)std::floor(z0 / PG); gz <= (int)std::floor(z1 / PG); gz++) gPierGrid[(long long)gx * 1000003LL + gz].push_back(id);
    }
  }
}
double basinHeight(double x, double z, double h, double sd, bool structure) {
  if (structure || h < -1.2 || h > 2.4 || sd < -45 || gPiers.empty()) return h;
  auto it = gPierGrid.find((long long)(int)std::floor(x / PG) * 1000003LL + (int)std::floor(z / PG)); if (it == gPierGrid.end()) return h;
  double best = 1e18;
  for (int id : it->second) {
    const PierSeg& sg = gPiers[id]; double vx = sg.b.x - sg.a.x, vz = sg.b.z - sg.a.z, L2 = vx * vx + vz * vz;
    double t = L2 > 0 ? std::clamp(((x - sg.a.x) * vx + (z - sg.a.z) * vz) / L2, 0.0, 1.0) : 0, dx = x - (sg.a.x + vx * t), dz = z - (sg.a.z + vz * t);
    best = std::min(best, dx * dx + dz * dz);
  }
  double d = std::sqrt(best); if (d >= PIER_R) return h;
  double k = std::clamp((PIER_R - d) / 4.0, 0.0, 1.0) * std::clamp((2.4 - h) / 0.8, 0.0, 1.0) * std::clamp((sd + 45) / 15.0, 0.0, 1.0);
  return h + (std::min(h, -1.4) - h) * k;
}
Elev groundAt(double x, double z) { Elev e = Geo::elevation(x, z); double h = basinHeight(x, z, e.h, e.sd, e.structure); if (h < 0 && e.h >= 0) e.sd = std::max(e.sd, 1.0); e.h = h; return e; }

// ---------------------------------------------------------------- terrain chunks (worker thread)
struct Job { int id = 0, kind = 0, n = 0, level = 0; double x0 = 0, z0 = 0, size = 0, density = 1; bool props = true; };
struct Result {
  int id = 0, kind = 0, n = 0, level = 0; double x0 = 0, z0 = 0, size = 0, ms = 0, ymin = 0, ymax = 0; int trees = 0;
  std::vector<Vector3> v, nrm; std::vector<Color> c; std::vector<Vector2> uv; std::vector<int32_t> idx;
  std::vector<float> near[4][16], far[16], rocks, reeds, docks, houses, grid;
};
void pushInst(std::vector<float>& buf, Vec3 o, float yaw, Vec3 s, Color col) {
  float cs = std::cos(yaw), sn = std::sin(yaw);
  // rows of the 3x4 transform (basis columns X = (cs,0,-sn)*sx, Y = (0,1,0)*sy, Z = (sn,0,cs)*sz), then the colour
  buf.insert(buf.end(), {cs * s.x, 0, sn * s.z, o.x, 0, s.y, 0, o.y, -sn * s.x, 0, cs * s.z, o.z, col.r, col.g, col.b, col.a});
}
Color leafColor(int type, double r2, bool autumn) {
  static const uint32_t TS[] = {0x2f5a27, 0x3b6b2c, 0x295024, 0x4a7a35}, TA[] = {0xb5531d, 0xd08a25, 0x8f2f1c, 0x5a6b2c, 0xc9a02a, 0x2f5a27};
  Vec3 c = hexColor(autumn && type != 0 ? TA[(int)(r2 * 97) % 6] : TS[(int)(r2 * 97) % 4]) * (float)(0.85 + r2 * 0.3); if (type == 0) c = c * 0.82f;
  return Color(c.x * 1.35f, c.y * 1.35f, c.z * 1.35f, 1);
}

void buildChunk(const Job& J, double ox, double oz, bool autumn, Result& R) {
  const int N = J.n + 1, M = N + 2; const double res = J.size / J.n, ax0 = J.x0 + ox, az0 = J.z0 + oz;
  R.id = J.id; R.kind = 0; R.level = J.level; R.n = J.n; R.x0 = J.x0; R.z0 = J.z0; R.size = J.size;
  std::vector<float> H((size_t)M * M), SD((size_t)M * M); std::vector<char> ST((size_t)M * M, 0);
  bool mapped = Scenery::loaded() && Scenery::covers(ax0 + J.size / 2, az0 + J.size / 2);
  for (int j = 0; j < M; j++) for (int i = 0; i < M; i++) {
    double x = ax0 + (i - 1) * res, z = az0 + (j - 1) * res; Elev e;
    if (J.level < 2) e = groundAt(x, z);
    else { double c = Geo::coarseSD(x, z); if (std::fabs(c) < 2600) e = groundAt(x, z); else { int lk = Geo::lakeAt(x, z); e = {c >= 0 ? -Geo::depthFrom(c, lk) : Geo::landHeight(-c, lk, x, z), c, lk, 0}; } }
    size_t k = (size_t)j * M + i; H[k] = (float)e.h; SD[k] = (float)e.sd; ST[k] = e.structure;
  }
  auto at = [&](int i, int j) { return (size_t)(j + 1) * M + (i + 1); };
  float drop = J.level == 0 ? 0.0f : J.level == 1 ? 0.5f : 1.6f;   // coarser levels sit a little lower so the finer one wins where both draw
  R.v.reserve((size_t)N * N); R.ymin = 1e9; R.ymax = -1e9;
  for (int j = 0; j < N; j++) for (int i = 0; i < N; i++) {
    size_t k = at(i, j); double h = H[k], sd = SD[k];
    double hx = H[at(i + 1, j)] - H[at(i - 1, j)], hz = H[at(i, j + 1)] - H[at(i, j - 1)];
    Vector3 nn = Vector3((float)(-hx / (2 * res)), 1.0f, (float)(-hz / (2 * res))).normalized();
    double x = ax0 + i * res, z = az0 + j * res;
    if (sd > 0 && h > 0.3) sd = -30;
    double dist = sd > 0 ? 0 : -sd; if (sd > -1.5 && sd <= -0.5 && h >= 0.55) dist = 60;
    float fForest = 0, fField = 0, fSand = 0, fPaved = 0, fLawn = 0;
    double fn = Geo::fbm(x / 2500, z / 2500), fn2 = Geo::vnoise(x / 400, z / 400);
    if (ST[k]) fPaved = 1;
    else if (h > 0) {
      int lu = mapped ? Scenery::landuse(x, z) : 0;
      if (lu) {
        switch (lu) {
          case Scenery::L_FOREST: fForest = 1; break;
          case Scenery::L_PARK: fLawn = 0.8f; break;
          case Scenery::L_RESIDENTIAL: fLawn = 0.5f; fField = 0.15f; break;
          case Scenery::L_INDUSTRIAL: fPaved = 0.85f; break;
          case Scenery::L_BEACH: fSand = 1; break;
          case Scenery::L_WETLAND: fField = 0.25f; break;
          case Scenery::L_FARM: fField = fn2 > 0.5 ? 0.9f : 0.45f; break;
          case Scenery::L_GOLF: fLawn = 1; break;
          case Scenery::L_SCRUB: fForest = 0.45f; break;
          default: break;
        }
      } else if (mapped) {
        fForest = (float)clampd((fn - 0.42) * 2.8, 0, 1) * 0.8f; fField = fn2 > 0.55 ? 0.45f : 0;
      } else {
        if (h < 1.6 && dist < 24) fSand = 1;
        fForest = (float)clampd((fn - 0.42) * 4, 0, 1) * (dist > 25 ? 1.0f : 0.0f); fField = fn2 > 0.5 ? (float)clampd((fn2 - 0.5) * 4, 0, 1) : 0;
      }
    } else if (h > -1.2 && dist < 8 && !mapped) fSand = 0.6f;
    R.v.push_back(Vector3((float)(i * res), (float)(h - drop), (float)(j * res))); R.nrm.push_back(nn);
    R.c.push_back(Color(fForest, fField, fSand, fPaved)); R.uv.push_back(Vector2((float)std::min(dist, 500.0), fLawn));
    R.ymin = std::min(R.ymin, h - drop); R.ymax = std::max(R.ymax, h - drop);
  }
  R.idx.reserve((size_t)(N - 1) * (N - 1) * 6);
  for (int j = 0; j < N - 1; j++) for (int i = 0; i < N - 1; i++) {
    int32_t a = j * N + i, b = a + 1, c = a + N, d = c + 1;
    // Godot front faces are clockwise from above: a, b, c then b, d, c
    if (((i + j) & 1) == 0) { R.idx.insert(R.idx.end(), {a, b, c, b, d, c}); } else { R.idx.insert(R.idx.end(), {a, b, d, a, d, c}); }
  }
  if (J.level != 0 || !J.props) return;
  // ---- trees, shrubs, cottages ----
  uint32_t seed = (uint32_t)((int)std::floor(ax0) * 73856093) ^ (uint32_t)((int)std::floor(az0) * 19349663);
  auto rnd = [&]() { seed = seed * 1103515245u + 12345u; return (seed & 0x7fffffff) / 2147483647.0; };
  auto sample = [&](double lx, double lz, double& h, double& sd) {
    double fi = lx / res, fj = lz / res; int i = std::max(0, std::min(N - 2, (int)fi)), j = std::max(0, std::min(N - 2, (int)fj)); double tx = fi - i, tz = fj - j;
    h = (H[at(i, j)] * (1 - tx) + H[at(i + 1, j)] * tx) * (1 - tz) + (H[at(i, j + 1)] * (1 - tx) + H[at(i + 1, j + 1)] * tx) * tz; sd = SD[at(i, j)];
  };
  static const uint32_t walls[] = {0xe8e2d4, 0xd9cbb0, 0xb9c4c9, 0xf0ece4, 0xa8432f, 0x6d7f8c};
  bool osmHouses = mapped && Scenery::hasBuildings();
  int attempts = (int)(2400 * J.density * (J.size / 960) * (J.size / 960));
  double cell = J.size / 4;
  for (int k = 0; k < attempts; k++) {
    double lx = rnd() * J.size, lz = rnd() * J.size, h, sd; sample(lx, lz, h, sd);
    double x = ax0 + lx, z = az0 + lz;
    if ((sd > -14 && !(sd > -1.5 && sd <= -0.5 && h >= 0.9)) || h < 0.9) continue;
    double f = Geo::fbm(x / 2500, z / 2500), p = (f - 0.42) * 3.5, r2 = rnd(); bool bushy = false;
    if (mapped) {
      if (Scenery::occupied(x, z)) continue;
      switch (Scenery::landuse(x, z)) {
        case Scenery::L_FOREST: p = 0.92; break; case Scenery::L_PARK: p = 0.13; break; case Scenery::L_RESIDENTIAL: p = 0.12; break; case Scenery::L_GOLF: p = 0.05; break;
        case Scenery::L_SCRUB: p = 0.3; bushy = true; break; case Scenery::L_WETLAND: p = 0.05; bushy = true; break;
        case Scenery::L_INDUSTRIAL: case Scenery::L_BEACH: case Scenery::L_FARM: case Scenery::L_ROCK: p = 0; break;
        default: p *= 0.7; break;
      }
    }
    int c = std::min(3, (int)(lz / cell)) * 4 + std::min(3, (int)(lx / cell));
    if (rnd() < p) {
      double sp = Geo::vnoise(x / 700 + 13, z / 700 + 7); int type = bushy ? 3 : sp < 0.3 ? 0 : sp < 0.72 ? 1 : (r2 < 0.5 ? 2 : 1); if (!bushy && r2 > 0.93) type = 3;
      double s = type == 3 ? 0.6 + rnd() * 0.5 : 0.62 + rnd() * rnd() * 0.9;
      Color col = leafColor(type, r2, autumn);
      Vec3 sc{(float)(s * (0.85 + 0.3 * rnd())), (float)s, (float)(s * (0.85 + 0.3 * rnd()))};
      Vec3 o{(float)lx, (float)(h - 0.3), (float)lz}; float yaw = (float)(r2 * 6.28);
      pushInst(R.near[type][c], o, yaw, sc, col);
      Color cc = col; cc.a = (type + 0.5f) / 4.0f;
      pushInst(R.far[c], o, 0, sc, cc);
      R.trees++;
    } else if (!osmHouses && rnd() < 0.02 && -sd < 600) {
      pushInst(R.houses, {(float)lx, (float)(h - 0.4), (float)lz}, (float)(rnd() * PI), {1, 1, 1}, colOf(walls[(int)(r2 * 60) % 6]));
    }
  }
  // ---- the water's edge: rocks on steep or stony shores, reeds in marsh and quiet shallows, cottage docks on the small lakes
  int lk = Geo::lakeAt(ax0 + J.size / 2, az0 + J.size / 2); std::string ln = lk >= 0 && lk < (int)Geo::lakes.size() ? Geo::lakes[lk].name : "";
  bool small = !Geo::worldRegion() && !ln.empty() && ln.find("Ontario") == std::string::npos && ln.find("Erie") == std::string::npos && ln.find("Huron") == std::string::npos && ln.find("Michigan") == std::string::npos && ln.find("Niagara") == std::string::npos;
  int stepc = res < 8 ? 2 : 1;
  for (int j = 0; j < N; j += stepc) for (int i = 0; i < N; i += stepc) {
    size_t k = at(i, j); if (SD[k] > 0 || ST[k] || H[k] < 0) continue;
    bool edge = SD[at(i + 1, j)] > 0 || SD[at(i - 1, j)] > 0 || SD[at(i, j + 1)] > 0 || SD[at(i, j - 1)] > 0; if (!edge) continue;
    double gx = SD[at(i + 1, j)] - SD[at(i - 1, j)], gz = SD[at(i, j + 1)] - SD[at(i, j - 1)], gl = std::hypot(gx, gz); if (gl < 1e-6) continue;
    V2 out{gx / gl, gz / gl};
    double x = ax0 + i * res, z = az0 + j * res; V2 sh = V2{i * res, j * res} + out * std::min(res, std::max(0.0, (double)-SD[k]));
    double hh = Geo::vnoise(x * 0.37 + 5, z * 0.37 + 9), h2 = Geo::vnoise(x * 0.11 + 31, z * 0.11 + 3);
    double slope = std::hypot(H[at(i + 1, j)] - H[at(i - 1, j)], H[at(i, j + 1)] - H[at(i, j - 1)]) / (2 * res);
    int lu = mapped ? Scenery::landuse(x, z) : 0;
    bool marsh = lu == Scenery::L_WETLAND || (small && slope < 0.05 && h2 > 0.72 && lu == 0);
    if (marsh) {
      for (int q = 0; q < 5; q++) { V2 w = sh + out * (1 + rnd() * 9) + V2{-out.z, out.x} * ((rnd() - 0.5) * res); double s = 0.7 + rnd() * 0.8;
        Vec3 col = hexColor(autumn ? 0xa89a52 : 0x6f8a3c) * (float)(0.8 + 0.4 * rnd());
        pushInst(R.reeds, {(float)w.x, -0.25f, (float)w.z}, (float)(rnd() * 6.28), {(float)s, (float)s, (float)s}, Color(col.x * 1.3f, col.y * 1.3f, col.z * 1.3f, 1)); }
    } else if (slope > 0.22 || hh > 0.62 || lu == Scenery::L_INDUSTRIAL) {
      int nr = slope > 0.22 ? 4 : 2;
      for (int q = 0; q < nr; q++) { V2 w = sh + out * (rnd() * 3 - 1.2) + V2{-out.z, out.x} * ((rnd() - 0.5) * res); double s = 0.45 + rnd() * rnd() * 1.6;
        Vec3 col = hexColor(0x8a857c) * (float)(0.7 + 0.5 * rnd());
        pushInst(R.rocks, {(float)w.x, (float)(0.05 * s), (float)w.z}, (float)(rnd() * 6.28), {(float)(s * 1.3), (float)(s * 0.7), (float)s}, Color(col.x, col.y, col.z, 1)); }
    }
    if (small && !marsh && slope < 0.6 && hh < 0.3 && (lu == 0 || lu == Scenery::L_RESIDENTIAL) && Geo::depthAt(ax0 + sh.x + out.x * 9, az0 + sh.z + out.z * 9).depth > 0.5 && !Geo::structureAt(ax0 + sh.x + out.x * 5, az0 + sh.z + out.z * 5)) {
      float ang = (float)std::atan2(out.x, -out.z);
      pushInst(R.docks, {(float)sh.x, 0, (float)sh.z}, -ang, {1, 1, 1}, Color(1, 1, 1, 1));
    }
  }
}

Dictionary resultDict(Result& r) {
  Dictionary d; d["id"] = r.id; d["kind"] = r.kind; d["ms"] = r.ms;
  auto pf = [](const std::vector<float>& a) { PackedFloat32Array p; p.resize((int64_t)a.size()); if (!a.empty()) std::memcpy(p.ptrw(), a.data(), a.size() * 4); return p; };
  if (r.kind == 1) { d["n"] = r.n; d["x0"] = r.x0; d["z0"] = r.z0; d["size"] = r.size; d["grid"] = pf(r.grid); return d; }
  d["level"] = r.level; d["n"] = r.n; d["x0"] = r.x0; d["z0"] = r.z0; d["size"] = r.size; d["ymin"] = r.ymin; d["ymax"] = r.ymax; d["trees"] = r.trees;
  PackedVector3Array v, n; PackedColorArray c; PackedVector2Array uv; PackedInt32Array idx;
  v.resize((int64_t)r.v.size()); std::memcpy(v.ptrw(), r.v.data(), r.v.size() * sizeof(Vector3));
  n.resize((int64_t)r.nrm.size()); std::memcpy(n.ptrw(), r.nrm.data(), r.nrm.size() * sizeof(Vector3));
  c.resize((int64_t)r.c.size()); std::memcpy(c.ptrw(), r.c.data(), r.c.size() * sizeof(Color));
  uv.resize((int64_t)r.uv.size()); std::memcpy(uv.ptrw(), r.uv.data(), r.uv.size() * sizeof(Vector2));
  idx.resize((int64_t)r.idx.size()); std::memcpy(idx.ptrw(), r.idx.data(), r.idx.size() * 4);
  d["v"] = v; d["nrm"] = n; d["c"] = c; d["uv"] = uv; d["i"] = idx;
  if (r.level == 0) {
    Array nearA; for (int t = 0; t < 4; t++) { Array cells; for (int k = 0; k < 16; k++) cells.push_back(pf(r.near[t][k])); nearA.push_back(cells); }
    Array farA; for (int k = 0; k < 16; k++) farA.push_back(pf(r.far[k]));
    d["near"] = nearA; d["far"] = farA; d["rocks"] = pf(r.rocks); d["reeds"] = pf(r.reeds); d["docks"] = pf(r.docks); d["houses"] = pf(r.houses);
  }
  return d;
}
}  // namespace

// ------------------------------------------------------------------------------------------------------------------
class LfxWorld : public RefCounted {
  GDCLASS(LfxWorld, RefCounted)
  double ox = 0, oz = 0; int port = -1; bool attached = false, autumn = false;
  Variant simObj;
  std::thread worker; std::mutex mtx; std::condition_variable cv; std::deque<Job> jobs; std::vector<Result> done; std::atomic<bool> quit{false}; std::atomic<int> busy{0};
  double nextFlash = -1, flashT = -1e9; uint32_t rng = 2463534242u; int flashSerial = 0; float flashL = 0, flashDist = 0, flashAlong = 0;
  double rnd() { rng ^= rng << 13; rng ^= rng >> 17; rng ^= rng << 5; return (rng & 0xffffff) / 16777216.0; }
  Dictionary over;   // set_weather overrides (pictures, tests)

  void run() {
    for (;;) {
      Job j;
      { std::unique_lock<std::mutex> lk(mtx); cv.wait(lk, [this] { return quit.load() || !jobs.empty(); }); if (quit.load()) return; j = jobs.front(); jobs.pop_front(); busy++; }
      Result r; double t0 = nowMs();
      try {
        if (j.kind == 0) buildChunk(j, ox, oz, autumn, r);
        else {
          r.id = j.id; r.kind = 1; r.n = j.n; r.x0 = j.x0; r.z0 = j.z0; r.size = j.size; r.grid.resize((size_t)j.n * j.n);
          double cell = j.size / j.n;
          for (int b = 0; b < j.n; b++) for (int a = 0; a < j.n; a++) {
            double x = j.x0 + ox - j.size / 2 + (a + 0.5) * cell, z = j.z0 + oz - j.size / 2 + (b + 0.5) * cell;
            Elev e = groundAt(x, z); r.grid[(size_t)b * j.n + a] = e.structure ? -3.0f : (float)e.h;
          }
        }
      } catch (...) {}
      r.ms = nowMs() - t0;
      { std::lock_guard<std::mutex> lk(mtx); done.push_back(std::move(r)); busy--; }
    }
  }
  void stopWorker() { if (worker.joinable()) { { std::lock_guard<std::mutex> lk(mtx); quit = true; jobs.clear(); } cv.notify_all(); worker.join(); } quit = false; }
  double simTime() { Object* o = simObj; return o ? (double)o->call("time") : 0; }
  Vector3 rel(double x, double y, double z) const { return Vector3((float)(x - ox), (float)y, (float)(z - oz)); }

 protected:
  static void _bind_methods() {
    ClassDB::bind_method(D_METHOD("attach", "sim"), &LfxWorld::attach);
    ClassDB::bind_method(D_METHOD("detach"), &LfxWorld::detach);
    ClassDB::bind_method(D_METHOD("hold"), &LfxWorld::hold);
    ClassDB::bind_method(D_METHOD("rebind", "sim"), &LfxWorld::rebind);
    ClassDB::bind_method(D_METHOD("origin"), &LfxWorld::origin);
    ClassDB::bind_method(D_METHOD("venue"), &LfxWorld::venue);
    ClassDB::bind_method(D_METHOD("request_chunk", "id", "x0", "z0", "size", "n", "level", "density", "props"), &LfxWorld::request_chunk);
    ClassDB::bind_method(D_METHOD("request_depth", "id", "x", "z", "size", "n"), &LfxWorld::request_depth);
    ClassDB::bind_method(D_METHOD("cancel", "ids"), &LfxWorld::cancel);
    ClassDB::bind_method(D_METHOD("pending"), &LfxWorld::pending);
    ClassDB::bind_method(D_METHOD("poll", "max"), &LfxWorld::poll);
    ClassDB::bind_method(D_METHOD("prop_mesh", "kind"), &LfxWorld::prop_mesh);
    ClassDB::bind_method(D_METHOD("scenery", "quality", "tile"), &LfxWorld::scenery);
    ClassDB::bind_method(D_METHOD("harbours", "radius", "boat_cap"), &LfxWorld::harbours);
    ClassDB::bind_method(D_METHOD("landmarks", "radius"), &LfxWorld::landmarks);
    ClassDB::bind_method(D_METHOD("height", "pos"), &LfxWorld::height);
    ClassDB::bind_method(D_METHOD("weather", "cam_pos"), &LfxWorld::weather);
    ClassDB::bind_method(D_METHOD("set_weather", "cfg"), &LfxWorld::set_weather);
    ClassDB::bind_method(D_METHOD("fog_field", "cx", "cz", "size", "n"), &LfxWorld::fog_field);
  }

 public:
  ~LfxWorld() { stopWorker(); }
  bool attach(const Variant& sim) {
    stopWorker(); simObj = sim; Object* o = sim; if (!o) return false;
    ox = double(o->call("origin_x")); oz = double(o->call("origin_z"));
    port = -1; double bd = 1e18;
    for (size_t i = 0; i < Geo::ports.size(); i++) { const auto& p = Geo::ports[i]; if (!Geo::inRegion(p.lx, p.lz)) continue; double d = std::hypot(p.lx - ox, p.lz - oz); if (d < bd) { bd = d; port = (int)i; } }
    if (port >= 0) Scenery::load(port);
    Geo::structureAt(ox, oz);                 // builds the harbour index on this thread, before the worker reads it
    Geo::elevation(ox, oz);
    pierIndex(ox, oz);
    { Sim* s = activeSim(); autumn = s && Env::foliage(s->cfg.season) == "autumn"; }
    attached = true; done.clear(); jobs.clear();
    worker = std::thread([this] { run(); });
    return true;
  }
  void detach() { stopWorker(); attached = false; { std::lock_guard<std::mutex> lk(mtx); jobs.clear(); done.clear(); } simObj = Variant(); }
  // Swapping the session at the same venue (the menu changing boat): hold() parks the builder and lets go of the sim,
  // rebind() takes the new one and keeps everything built. False if the new session has another origin.
  void hold() { if (worker.joinable()) { { std::lock_guard<std::mutex> lk(mtx); quit = true; } cv.notify_all(); worker.join(); } quit = false; simObj = Variant(); }
  bool rebind(const Variant& sim) {
    Object* o = sim; if (!o || !attached) return false;
    if (std::fabs(double(o->call("origin_x")) - ox) > 0.01 || std::fabs(double(o->call("origin_z")) - oz) > 0.01) return false;
    simObj = sim; if (!worker.joinable()) worker = std::thread([this] { run(); });
    return true;
  }
  Vector2 origin() const { return Vector2((float)ox, (float)oz); }
  Dictionary venue() const {
    Dictionary d; d["port"] = port; d["world_region"] = Geo::worldRegion(); if (port < 0) return d; const auto& p = Geo::ports[port];
    d["name"] = S8(p.name); d["lake"] = S8(p.lake); d["club"] = rel(p.x, 0, p.z); d["launch"] = rel(p.lx, 0, p.lz); d["out"] = p.out; d["lat"] = p.lat; d["lon"] = p.lon;
    d["scenery"] = Scenery::loaded(); d["mapped_buildings"] = Scenery::hasBuildings(); d["mapped_towers"] = Scenery::hasTowers();
    V2 so = Scenery::origin(); d["scenery_center"] = rel(so.x, 0, so.z);
    return d;
  }
  void request_chunk(int id, double x0, double z0, double size, int n, int level, double density, bool props) {
    Job j; j.id = id; j.kind = 0; j.x0 = x0; j.z0 = z0; j.size = size; j.n = std::max(4, std::min(256, n)); j.level = level; j.density = density; j.props = props;
    { std::lock_guard<std::mutex> lk(mtx); jobs.push_back(j); } cv.notify_one();
  }
  void request_depth(int id, double x, double z, double size, int n) {
    Job j; j.id = id; j.kind = 1; j.x0 = x; j.z0 = z; j.size = size; j.n = std::max(4, std::min(512, n));
    { std::lock_guard<std::mutex> lk(mtx); jobs.push_front(j); } cv.notify_one();
  }
  void cancel(const PackedInt32Array& ids) {
    std::lock_guard<std::mutex> lk(mtx);
    for (int k = 0; k < ids.size(); k++) { int id = ids[k]; jobs.erase(std::remove_if(jobs.begin(), jobs.end(), [id](const Job& j) { return j.kind == 0 && j.id == id; }), jobs.end()); }
  }
  int pending() { std::lock_guard<std::mutex> lk(mtx); return (int)jobs.size() + busy.load(); }
  Array poll(int mx) {
    Array a; std::vector<Result> take;
    { std::lock_guard<std::mutex> lk(mtx); int n = std::min((int)done.size(), std::max(1, mx)); for (int k = 0; k < n; k++) take.push_back(std::move(done[k])); done.erase(done.begin(), done.begin() + n); }
    for (auto& r : take) a.push_back(resultDict(r));
    return a;
  }
  Dictionary prop_mesh(int kind) { return propModel(kind).dict(); }

  // Mapped buildings and roads round the venue, in tiles.
  Dictionary scenery(int quality, double tile) {
    Dictionary d; if (!attached || !Scenery::loaded()) return d;
    Geom b, r; Scenery::Stats st; Scenery::build(b, std::max(0, std::min(2, quality)), &st, &r);
    V2 so = Scenery::origin(); Mat4 m = Mat4::translate((float)(so.x - ox), 0, (float)(so.z - oz));
    b.transform(m); r.transform(m);
    d["buildings"] = tiledArrays(b, tile); d["roads"] = tiledArrays(r, tile);
    Dictionary s; s["boxes"] = st.boxes; s["polys"] = st.polys; s["roads"] = st.roads; s["bridges"] = st.bridges; s["drawn"] = st.drawnBuildings; s["clubhouse_from_map"] = st.clubhouseFromMap; s["ms"] = st.ms;
    d["stats"] = s;
    return d;
  }

  // Harbour structures within `radius` of the origin: {rock, deck (tiles), berths: [{pos, yaw, loa, kind}], lights: [{pos, name}]}
  Dictionary harbours(double radius, int boat_cap) {
    Dictionary out; if (!attached) return out;
    Geo::structureAt(ox, oz); const auto& H = Geo::harbours;
    Geom rock, deck; Array berths; V2 O{ox, oz};
    std::vector<std::vector<V2>> marinas;
    for (size_t i = 0; i < H.size(); i++) if (H[i].type == "marina") { const auto& v = Geo::harbourXZ(i); if (v.size() > 2 && len(v[0] - O) < radius) marinas.push_back(v); }
    uint32_t rs = 12345; auto rn = [&]() { rs = rs * 1103515245u + 12345u; return (rs & 0x7fffffff) / 2147483647.0; };
    Vec3 wood = hexColor(0x8c7a62), conc = hexColor(0xa8a49c), dark = hexColor(0x4a4844); int boats = 0, nfeat = 0;
    std::vector<V2> taken;
    auto berth = [&](V2 c, double yaw, double loa, const char* kind) {
      for (auto& q : taken) if (len(q - c) < 4.2) return;
      Elev e = groundAt(c.x, c.z); if (e.h > -0.5) return;   // no boats on land
      taken.push_back(c); Dictionary b; b["pos"] = rel(c.x, 0, c.z); b["yaw"] = yaw; b["loa"] = loa; b["kind"] = kind; berths.push_back(b); boats++;
    };
    for (size_t i = 0; i < H.size(); i++) {
      const auto& h = H[i]; if (h.type == "marina") continue;
      const auto& v = Geo::harbourXZ(i); if (v.size() < 2 || len(v[0] - O) > radius || !Geo::inRegion(v[0].x, v[0].z)) continue;
      nfeat++; double w = h.width > 0 ? h.width : 3;
      std::vector<V2> q(v.size()); for (size_t k = 0; k < v.size(); k++) q[k] = v[k] - O;
      if (h.area && h.type == "pier") { fillPolygon(deck, q, 1.3f, -0.4f, wood); continue; }
      for (size_t k = 0; k + 1 < q.size(); k++) {
        V2 a = q[k], b = q[k + 1]; double L = len(b - a); if (L < 0.3 || L > 3000) continue;
        if (h.type == "breakwater" || h.type == "groyne") {
          float top = h.type == "breakwater" ? 2.6f : 1.6f, ww = (float)std::max(5.0, w);
          moundSegment(rock, {(float)a.x, 0, (float)a.z}, {(float)b.x, 0, (float)b.z}, ww * 1.7f, ww * 0.6f, top, -3.0f, (uint32_t)(i * 31 + k));
        } else if (h.type == "pier") {
          bool wide = w > 5; float ww = (float)std::max(1.6, w);
          deckSegment(deck, a, b, ww, wide ? 1.6f : 1.0f, wide ? -2.5f : 0.6f, wide ? conc : wood);
          V2 d = (b - a) * (1.0 / L), sd{-d.z, d.x};
          if (!wide) for (double t = 0; t <= L; t += 5) for (int s2 : {-1, 1}) {
            V2 p = a + d * t + sd * (ww * 0.45 * s2); if (groundAt(p.x + ox, p.z + oz).h > 0.2) continue;   // no piles standing in the grass
            deck.append(lfx::cylinder(0.14f, 0.14f, 3.2f, 6, dark, {(float)p.x, -0.9f, (float)p.z}));
          }
          V2 mid = (v[k] + v[k + 1]) * 0.5; bool inMarina = false; for (auto& m : marinas) if (inPolyW(m, mid)) { inMarina = true; break; }
          if (!inMarina && !wide && port >= 0 && std::hypot(mid.x - Geo::ports[port].x, mid.z - Geo::ports[port].z) < 650) inMarina = true;
          if (inMarina && boats < boat_cap) {
            if (L >= 6 && L <= 22) {
              if (rn() < 0.93) { double hl = 3.2 + rn() * 2.4; if (hl * 2 < L + 4) { int side = rn() < 0.5 ? -1 : 1; V2 c = a + d * std::max(hl + 1.0, L * 0.5) + sd * (side * (ww * 0.5 + 1.8)); berth(c + O, -std::atan2(-d.x, d.z), hl * 2, "finger"); } }
            } else if (L > 22) {
              for (double t = 6; t < L - 4 && boats < boat_cap; t += 4.6) for (int side : {-1, 1}) { if (rn() > 0.8) continue; double hl = 3.2 + rn() * 2.4; V2 c = a + d * t + sd * (side * (ww * 0.5 + hl + 1.2)); V2 aft = sd * (double)side; berth(c + O, -std::atan2(-aft.x, aft.z), hl * 2, "pier"); }
            }
          }
        } else deckSegment(deck, a, b, (float)std::max(1.5, std::min(w, 6.0)), 1.9f, -3.5f, conc);
      }
    }
    // no mapped piers near the club: three floating docks off the bank by the launch point
    if (port >= 0) {
      const auto& p = Geo::ports[port]; int osmClose = 0;
      for (size_t i = 0; i < H.size() && osmClose <= 3; i++) { if (H[i].type != "pier") continue; const auto& v = Geo::harbourXZ(i); if (!v.empty() && std::hypot(v[0].x - p.x, v[0].z - p.z) < 700) osmClose++; }
      if (osmClose <= 3) {
        auto isLand = [](double x, double z) { Elev e = Geo::elevation(x, z); return e.h > 0 || e.structure; };
        V2 s{p.lx, p.lz}; bool found = false; double dx = p.x - p.lx, dz = p.z - p.lz, L = std::max(1.0, std::hypot(dx, dz));
        for (double t = 0; t <= L + 400 && !found; t += 4) { double x = p.lx + dx / L * t, z = p.lz + dz / L * t; if (isLand(x, z)) { s = {x, z}; found = true; } }
        for (double r = 10; r <= 700 && !found; r += 10) for (int k = 0; k < 48 && !found; k++) { double a = k * PI / 24, x = p.lx + std::cos(a) * r, z = p.lz + std::sin(a) * r; if (isLand(x, z)) { s = {x, z}; found = true; } }
        V2 nrm{0, 0};
        for (int k = 0; k < 16; k++) { double a = k * PI / 8; V2 u{std::cos(a), std::sin(a)}; int w = 0; for (double dd : {30.0, 60.0, 100.0}) w += isLand(s.x + u.x * dd, s.z + u.z * dd) ? 0 : 1; nrm = nrm + u * (double)w; }
        if (len(nrm) < 1e-6) nrm = V2{p.lx - s.x, p.lz - s.z};
        nrm = nrm * (1.0 / std::max(1e-6, len(nrm))); V2 side{-nrm.z, nrm.x};
        if (found) for (int k = 0; k < 3; k++) {
          V2 a = s - O + side * ((k - 1) * 24.0), b = a + nrm * 60.0; deckSegment(deck, a, b, 2.4f, 0.75f, 0.3f, wood);
          for (double t = 0; t <= 60; t += 6) for (int s2 : {-1, 1}) { V2 q = a + nrm * t + side * (1.0 * s2); deck.append(lfx::cylinder(0.14f, 0.14f, 3.2f, 6, dark, {(float)q.x, -0.7f, (float)q.z})); }
          for (int m = 0; m < 6 && boats < boat_cap; m++) for (int sg : {-1, 1}) { if (rn() < 0.25) continue; double hl = 3.2 + rn() * 2.4; V2 c = a + O + nrm * (8 + m * 8.5) + side * (sg * (hl + 1.6)); V2 aft = side * (double)sg; berth(c, -std::atan2(-aft.x, aft.z), hl * 2, "club"); }
        }
        out["generated_docks"] = found;
      }
    }
    out["rock"] = tiledArrays(rock, 1200); out["deck"] = tiledArrays(deck, 1200); out["berths"] = berths; out["features"] = nfeat;
    // minor harbour lights from the chart: light towers at the ends of breakwaters
    Array lights;
    for (auto& a : Depth::aids) {
      if (a.type != "LIGHTS" || std::hypot(a.p.x - ox, a.p.z - oz) > radius) continue;
      Elev e = Geo::elevation(a.p.x, a.p.z); if (e.sd < -60) continue;
      Dictionary l; l["pos"] = rel(a.p.x, std::max(0.0, e.h) + (e.structure ? 2.6 : 0.5), a.p.z); l["name"] = S8(a.name); lights.push_back(l);
      if (lights.size() > 40) break;
    }
    out["lights"] = lights;
    return out;
  }

  // Lighthouses, bridges, towers and forts from data/landmarks.json, generic skylines, and the clubhouses of venues
  // without mapped scenery: {mesh, skyline (tiles), lights: [{pos, color, period, phase, kind}]}
  Dictionary landmarks(double radius) {
    Dictionary d; if (!attached) return d;
    Geom g, sky; Array lights; uint32_t rs = 99; auto rnd = [&]() { rs = (uint32_t)(((uint64_t)rs * 16807) % 2147483647); return rs / 2147483647.0; };
    const uint32_t cols[] = {0x9aa5ae, 0xb9c1c7, 0x6f7f8c, 0xd5d0c5, 0x8d9aa3, 0x44505a};
    auto near = [&](V2 p) { return std::hypot(p.x - ox, p.z - oz) < radius; };
    auto place = [&](Geom& out, double x, double z, double w, double dd, double h, uint32_t col) {
      Elev e = Geo::elevation(x, z); if (e.sd > -15) return false;
      Geom bx = box({(float)w, (float)h, (float)dd}, hexColor(col), {0, (float)(h / 2), 0});
      bx.transform(Mat4::translate((float)(x - ox), (float)(e.h - 1), (float)(z - oz)) * Mat4::rotY((float)(rnd() * 0.3)));
      out.append(bx); return true;
    };
    json L; try { L = json::parse(readFile(dataPath("landmarks.json"))); } catch (...) { L = json::object(); }
    auto hex = [](const json& j, const char* k, uint32_t def) { if (!j.contains(k)) return def; try { return (uint32_t)std::stoul(j[k].get<std::string>(), nullptr, 16); } catch (...) { return def; } };
    for (auto& l : L.value("landmarks", json::array())) {
      std::string type = l.value("type", "light");
      V2 p = Geo::toXZ(l.value("lat", 0.0), l.value("lon", 0.0)); if (!near(p) || !Geo::inRegion(p.x, p.z)) continue;
      double ground = std::max(0.0, Geo::elevation(p.x, p.z).h);
      if (type == "skyline") {
        if (Scenery::loaded() && Scenery::hasTowers() && Scenery::covers(p.x, p.z)) continue;
        double R = l.value("r", 1000.0), hmax = l.value("hmax", 60.0); int n = l.value("n", 50);
        for (int i = 0; i < n * 3 && n > 0; i++) {
          double a = rnd() * 2 * PI, r = std::sqrt(rnd()) * R, x = p.x + std::cos(a) * r, z = p.z + std::sin(a) * r;
          double tall = std::pow(1 - r / R, 2.2) * hmax * (0.3 + rnd() * 0.9) + 8;
          if (place(sky, x, z, 18 + rnd() * 25, 18 + rnd() * 25, tall, cols[(int)(rnd() * 6) % 6])) n--;
        }
        continue;
      }
      Geom m; double H = l.value("height", 15.0), base = l.value("base", 0.0); if (base > 0) ground = std::max(ground, base);
      Vec3 P0{(float)(p.x - ox), 0, (float)(p.z - oz)};
      if (type == "tower") {
        m = cylinder(3, 14, (float)(H * 0.62), 6, hexColor(0xc9c5bb), {0, (float)(H * 0.31), 0}); m.append(cylinder(20, 16, 22, 16, hexColor(0xa9a59b), {0, (float)(H * 0.62), 0})); m.append(cylinder(1.2f, 3, (float)(H * 0.38), 6, hexColor(0xe6e2da), {0, (float)(H * 0.81), 0}));
        Dictionary li; li["pos"] = rel(p.x, ground + H, p.z); li["color"] = Color(1, 0.15f, 0.1f); li["period"] = 2.0; li["phase"] = rnd() * 2; li["kind"] = "beacon"; lights.push_back(li);
      } else if (type == "fort") {
        m = box({60, 9, 45}, hexColor(0xa79b86), {0, 3, 0}); m.append(box({22, 16, 22}, hexColor(0xbfb3a0), {10, 8, -5}));
      } else if (type == "bridge") {
        V2 q = Geo::toXZ(l.value("lat2", 0.0), l.value("lon2", 0.0)); double span = l.value("span", 1000.0), dk = l.value("deck", 50.0);
        V2 dd = q - p; double Ltot = len(dd); V2 u = dd * (1.0 / std::max(1.0, Ltot)), mid = p + dd * 0.5; V2 t1 = mid - u * (span / 2), t2 = mid + u * (span / 2);
        Vec3 steel = hexColor(0xd8d4c6), rd = hexColor(0x6c7a5a);
        auto R3 = [&](V2 a, double y) { return Vec3{(float)(a.x - ox), (float)y, (float)(a.z - oz)}; };
        g.append(sparBetween(R3(p, dk * 0.4), R3(t1, dk), 6, steel)); g.append(sparBetween(R3(t1, dk), R3(t2, dk), 6, steel)); g.append(sparBetween(R3(t2, dk), R3(q, dk * 0.4), 6, steel));
        for (V2 tw : {t1, t2}) for (int sd = -1; sd <= 1; sd += 2) { V2 o{-u.z * sd * 10, u.x * sd * 10}; g.append(sparBetween(R3(tw + o, -2), R3(tw + o, H), 3, rd)); }
        for (int sd = -1; sd <= 1; sd += 2) {
          V2 o{-u.z * sd * 10, u.x * sd * 10}; Vec3 prev = R3(t1 + o, H);
          for (int k = 1; k <= 16; k++) { double f = k / 16.0; V2 pp = t1 + (t2 - t1) * f + o; double y = dk + 4 + (H - dk - 4) * std::pow(2 * f - 1, 2); Vec3 cur = R3(pp, y); g.append(sparBetween(prev, cur, 0.8f, steel)); prev = cur; }
        }
        for (V2 tw : {t1, t2}) { Dictionary li; li["pos"] = rel(tw.x, H + 2, tw.z); li["color"] = Color(1, 0.12f, 0.08f); li["period"] = 0.0; li["phase"] = 0.0; li["kind"] = "beacon"; lights.push_back(li); }
        continue;
      } else if (type == "screwpile") {
        Vec3 pile = hexColor(0x2b2b2b);
        for (int k = 0; k < 6; k++) { double a = k * PI / 3; g.append(sparBetween(P0 + Vec3{(float)(std::cos(a) * 6), -3, (float)(std::sin(a) * 6)}, P0 + Vec3{(float)(std::cos(a) * 5), 6, (float)(std::sin(a) * 5)}, 0.35f, pile)); }
        m = cylinder(6.2f, 6.2f, 0.6f, 6, hexColor(0x8a8a8a), {0, 6.3f, 0});
        m.append(cylinder(4.8f, 4.8f, 3.4f, 6, hexColor(0xf4f1ea), {0, 8.3f, 0}));
        m.append(cylinder(1.0f, 5.6f, 2.2f, 6, hexColor(0xb3302a), {0, 11.1f, 0}));
        m.append(cylinder(0.9f, 0.9f, 1.4f, 8, hexColor(0xfff6c8), {0, 12.9f, 0}));
        m.append(cylinder(0, 1.2f, 1.0f, 8, hexColor(0x222222), {0, 14.1f, 0}));
        H = 13;
      } else {
        uint32_t c1 = hex(l, "color", 0xf4f1ea), c2 = hex(l, "band", 0xb3302a); float r0 = (float)std::max(1.4, H * 0.12), r1 = r0 * 0.62f;
        m = cylinder(r1, r0, (float)(H * 0.62), 12, hexColor(c1), {0, (float)(H * 0.31), 0});
        m.append(cylinder(r1 * 0.98f, r1 * 1.0f, (float)(H * 0.2), 12, hexColor(c2), {0, (float)(H * 0.72), 0}));
        m.append(cylinder(r1 * 1.3f, r1 * 1.3f, 0.35f, 12, hexColor(0x30343a), {0, (float)(H * 0.83), 0}));
        m.append(cylinder(r1 * 0.8f, r1 * 0.8f, (float)(H * 0.1), 10, hexColor(0xfff6c8), {0, (float)(H * 0.885), 0}));
        m.append(cylinder(0, r1 * 1.05f, (float)(H * 0.08), 10, hexColor(0x222222), {0, (float)(H * 0.975), 0}));
      }
      m.transform(Mat4::translate(P0.x, (float)ground, P0.z)); g.append(m);
      if (type == "light" || type == "screwpile") {
        double ly = ground + (type == "screwpile" ? 12.9 : H * 0.885);
        Vec3 lc = hexColor(hex(l, "lantern", 0xfff1c8));
        Dictionary li; li["pos"] = rel(p.x, ly, p.z); li["color"] = Color(lc.x, lc.y, lc.z); li["period"] = l.value("flash", 0.0); li["phase"] = rnd() * 10; li["kind"] = "lighthouse"; lights.push_back(li);
      }
    }
    // generic club buildings at venues without mapped scenery
    for (size_t pidx = 0; pidx < Geo::ports.size(); pidx++) {
      const Port& p = Geo::ports[pidx];
      if (!Geo::inRegion(p.lx, p.lz) || !near(V2{p.x, p.z}) || Scenery::available((int)pidx)) continue;
      int placed = 0;
      for (int i = 0; i < 60 && placed < 30; i++) {
        double a = rnd() * 2 * PI, r = 150 + rnd() * 900;
        const uint32_t hc[] = {0xe8e2d4, 0xd9cbb0, 0xb9c4c9, 0xa8432f, 0x6d7f8c};
        if (place(g, p.x + std::cos(a) * r, p.z + std::sin(a) * r, 8 + rnd() * 10, 10 + rnd() * 14, 5 + rnd() * 9, hc[(int)(rnd() * 5) % 5])) placed++;
      }
      auto isLand = [](double x, double z) { Elev e = Geo::elevation(x, z); return e.h > 0 || e.structure; };
      V2 s{p.lx, p.lz}; bool found = false;
      { double dx = p.x - p.lx, dz = p.z - p.lz, Lq = std::max(1.0, std::hypot(dx, dz)); for (double t = 0; t <= Lq + 400 && !found; t += 4) { double x = p.lx + dx / Lq * t, z = p.lz + dz / Lq * t; if (isLand(x, z)) { s = {x, z}; found = true; } } }
      if (!found) continue;
      V2 nrm{0, 0};
      for (int k = 0; k < 16; k++) { double a = k * PI / 8; V2 u{std::cos(a), std::sin(a)}; int w = 0; for (double dd : {30.0, 60.0, 100.0}) w += isLand(s.x + u.x * dd, s.z + u.z * dd) ? 0 : 1; nrm = nrm + u * (double)w; }
      if (len(nrm) < 1e-6) continue; nrm = nrm * (1.0 / len(nrm));
      double ch = std::max(0.0, Geo::elevation(s.x - nrm.x * 30, s.z - nrm.z * 30).h); float a = (float)std::atan2(nrm.x, -nrm.z);
      Geom cb = box({28, 7, 14}, hexColor(0xe9e4d8), {0, 3.5f, 0}); cb.append(box({30, 0.6f, 16}, hexColor(0x4d5560), {0, 7.3f, 0}));
      cb.append(box({24, 0.3f, 6}, hexColor(0x9a8468), {0, 1.2f, -10})); cb.append(cylinder(0.08f, 0.1f, 14, 6, hexColor(0xf0f0f0), {14, 7, -14}));
      cb.transform(Mat4::translate((float)(s.x - nrm.x * 30 - ox), (float)ch, (float)(s.z - nrm.z * 30 - oz)) * Mat4::rotY(-a)); g.append(cb);
    }
    d["mesh"] = tiledArrays(g, 3000); d["skyline"] = tiledArrays(sky, 3000); d["lights"] = lights;
    return d;
  }

  double height(const Vector3& p) const { Elev e = groundAt(p.x + ox, p.z + oz); return e.h; }

  // ---- weather ----
  void set_weather(const Dictionary& cfg) { Array k = cfg.keys(); for (int i = 0; i < k.size(); i++) over[k[i]] = cfg[k[i]]; }
  Dictionary weather(const Vector3& cam) {
    Dictionary d; double t = simTime(), cx = cam.x + ox, cz = cam.z + oz;
    Env::Sky k = Env::skyAt(t, cx, cz);
    double h = Env::clockHours(t);
    d["time"] = t; d["clock"] = h; d["tod"] = h; d["sun_elev"] = k.sunElev; d["sun_az"] = k.sunAz; d["night"] = k.night; d["ambient"] = k.ambient; d["sun_intensity"] = k.sunIntensity;
    d["day_of_year"] = Env::S.dayOfYear; d["latitude"] = Env::S.latitude;
    Env::Wind w = Env::windAt(cx, cz, t);
    d["tws"] = Env::S.tws; d["twd"] = Env::S.twd; d["wind_here"] = w.tws; d["wind_from_here"] = w.twd;
    double cloud = k.cloud, vis = k.visibility;
    // fronts and squalls
    Env::FrontInfo f = Env::frontInfo(cx, cz, t);
    bool fOn = f.on, storm = f.storm; double fnx = f.nx, fnz = f.nz, fdist = f.dist, squall = f.on ? f.squall : 0, rainW = f.rainWidth, fspeed = 9;
    if (over.has("front_eta")) {   // a front placed by hand (pictures): coming from front_from, front_eta seconds away
      double from = over.get("front_from", 285.0), eta = over["front_eta"]; fOn = true; storm = over.get("storm", false); squall = over.get("squall", 0.8);
      double a = (from + 180) * D2R; fnx = std::sin(a); fnz = -std::cos(a); fdist = -eta * fspeed; rainW = 9000;
    }
    double rain = fOn ? Env::rainProfile(fdist, rainW, squall) : 0;
    double gloom = 0;
    if (fOn) { double under = smooth(-2500, -300, fdist) * (1 - smooth(rainW * 0.7, rainW + 1500, fdist)); gloom = clampd(under * (0.35 + 0.65 * clampd(squall * 1.4, 0, 1)) * (storm ? 1.0 : 0.8), 0, 1); }
    // lightning: flashes somewhere in the storm every 5-18 s while it is within ~25 km
    double flash = 0;
    if (fOn && storm && fdist > -25000 && fdist < rainW + 6000) {
      if (nextFlash < 0 || nextFlash > t + 40) nextFlash = t + 2 + rnd() * 8;
      if (t >= nextFlash) {
        flashT = t; nextFlash = t + 5 + rnd() * 13; flashSerial++;
        double along = rnd() * rainW * 0.6, lat = (rnd() - 0.5) * 9000; flashL = (float)lat; flashAlong = (float)(fdist - along); flashDist = (float)std::max(600.0, std::hypot(fdist - along, lat));
      }
      double a = t - flashT;
      if (a >= 0 && a < 0.7) flash = std::exp(-a * 5.0) * (0.55 + 0.45 * std::sin(a * 70.0) * std::sin(a * 23.0 + 1.0)) + (a > 0.22 && a < 0.3 ? 0.5 : 0.0);
      flash = clampd(flash, 0, 1);
    } else nextFlash = -1;
    if (const char* e = std::getenv("LFX_FLASH")) { flash = std::atof(e); flashL = 1500; flashAlong = (float)fdist - 2000; }
    // fog banks
    double fogBase = 0, fogSigma = 0; Vector2 drift;
    if (Env::S.fogVis > 0 && Env::S.climate) {
      double a = Env::S.twd * D2R, adv = Env::S.tws * 0.8 * t;
      drift = Vector2((float)std::fmod(std::sin(a) * adv, 6000.0 * 256), (float)std::fmod(-std::cos(a) * adv, 6000.0 * 256));
      double hh = Env::clockHours(t), sun = smooth(10, 13.5, hh) * (1 - smooth(17, 20, hh));
      double base = Env::S.fogVis * (1 + 0.6 * sun) * (Env::S.tws > 7 ? 1 + (Env::S.tws - 7) * 0.9 : 1.0);
      fogBase = base > 15000 ? 0 : std::max(30.0, base);
      fogSigma = vis < 1e8 ? 3.0 / vis : 0.0;
    }
    if (over.has("cloud")) cloud = std::max(cloud, (double)over["cloud"]);
    if (over.has("rain")) rain = std::max(rain, clampd((double)over["rain"] / 6.0, 0, 1));
    if (over.has("fog_vis")) { vis = over["fog_vis"]; fogBase = vis; fogSigma = 3.0 / std::max(30.0, vis); }
    d["cloud"] = cloud; d["visibility"] = vis; d["fog_density"] = k.fogDensity; d["fog_color"] = Color(k.fogColor.r, k.fogColor.g, k.fogColor.b);
    d["front"] = fOn; d["storm"] = storm; d["front_dir"] = Vector2((float)fnx, (float)fnz); d["front_dist"] = fOn ? fdist : -1e9; d["squall"] = squall; d["rain_width"] = rainW;
    d["front_eta"] = fOn ? -fdist / fspeed : 1e9; d["front_speed"] = fspeed;
    d["rain"] = rain; d["gloom"] = gloom; d["flash"] = flash; d["flash_serial"] = flashSerial; d["flash_dist"] = flashDist;
    d["flash_pos"] = Vector3((float)(cam.x - fnx * flashAlong - fnz * flashL), 0.0f, (float)(cam.z - fnz * flashAlong + fnx * flashL));
    d["thunder"] = storm && fOn;
    d["fog_base"] = fogBase; d["fog_drift"] = drift; d["fog_sigma"] = fogSigma; d["fog_vis"] = vis;
    return d;
  }
  // Fog extinction (1/m) on an n x n grid round (cx, cz) in scene coordinates: patchy banks drifting with the wind.
  PackedFloat32Array fog_field(double cx, double cz, double size, int n) {
    PackedFloat32Array out; if (n <= 0) return out; out.resize((int64_t)n * n); float* o = out.ptrw();
    double t = simTime(), base = Env::S.fogVis; if (over.has("fog_vis")) base = over["fog_vis"];
    double a = Env::S.twd * D2R, adv = Env::S.tws * 0.8 * t, cell = size / n;
    for (int j = 0; j < n; j++) for (int i = 0; i < n; i++) {
      double x = cx + ox - size / 2 + (i + 0.5) * cell, z = cz + oz - size / 2 + (j + 0.5) * cell;
      if (base <= 0) { o[j * n + i] = 0; continue; }
      double px = x + std::sin(a) * adv, pz = z - std::cos(a) * adv;
      double patch = Env::N(px / 6000 + 13.3, pz / 6000 + 41.7);
      double land = Geo::coarseSD(x, z) < -300 ? 0.25 : 1.0;   // banks thin out over land
      o[j * n + i] = (float)(3.0 / (base * (0.45 + 3.5 * smooth(0.45, 0.85, patch))) * land);
    }
    return out;
  }
};

void registerWorld() { GDREGISTER_CLASS(LfxWorld); }
}  // namespace lfxg

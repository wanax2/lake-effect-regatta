// Venue scenery from OpenStreetMap: buildings (oriented boxes and polygons with heights), land use, roads and bridges.
#include "scenery.h"
#include "common.h"
#include "../third_party/json.hpp"
#include "../third_party/stb_image.h"
#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <cstring>
#include <map>

using json = nlohmann::json;

namespace lfx {
namespace Scenery {

namespace {
struct Box { V2 c; float len, wid, ang, h; int kind; };                       // c: world XZ; ang: direction of the long axis in XZ (rad)
struct Poly { std::vector<V2> p; float h; int kind; V2 c; double area; };
struct Road { std::vector<V2> p; int cls; bool bridge; };
struct Named { std::string name; V2 c; };

int gPort = -1, gVersion = 0, gRegion = -1; bool gLoaded = false;
V2 gOrigin; double gHalf = 0;                       // mapped square: origin +/- gHalf
std::vector<Box> boxes; std::vector<Poly> polys; std::vector<Road> roads; std::vector<Named> named;
std::vector<unsigned char> luGrid, occGrid; int luN = 0, occN = 0; const double LU_CELL = 16, OCC_CELL = 8;
std::map<std::string, std::string> gIndex; bool gIndexTried = false;
int gTall = 0;

double hash2(double x, double z) { double s = std::sin(x * 12.9898 + z * 78.233) * 43758.5453; return s - std::floor(s); }
int cellOf(double v, double cell, int n) { return (int)std::floor((v + gHalf) / cell); }
bool inPoly(const std::vector<V2>& P, V2 q) {
  bool in = false;
  for (size_t i = 0, j = P.size() - 1; i < P.size(); j = i++)
    if (((P[i].z > q.z) != (P[j].z > q.z)) && (q.x < (P[j].x - P[i].x) * (q.z - P[i].z) / (P[j].z - P[i].z + 1e-12) + P[i].x)) in = !in;
  return in;
}
double polyArea(const std::vector<V2>& P) { double a = 0; for (size_t i = 0; i < P.size(); i++) { const V2 &p = P[i], &q = P[(i + 1) % P.size()]; a += p.x * q.z - q.x * p.z; } return a / 2; }

void loadIndex() {
  if (gIndexTried) return; gIndexTried = true;
  try { json j = json::parse(readFile(dataPath("scenery/index.json"))); for (auto& v : j["venues"]) gIndex[v["name"].get<std::string>()] = v["file"].get<std::string>(); } catch (...) {}
}
void occMark(V2 w, double r) {   // w relative to origin
  int i0 = cellOf(w.x - r, OCC_CELL, occN), i1 = cellOf(w.x + r, OCC_CELL, occN), j0 = cellOf(w.z - r, OCC_CELL, occN), j1 = cellOf(w.z + r, OCC_CELL, occN);
  for (int j = std::max(0, j0); j <= std::min(occN - 1, j1); j++) for (int i = std::max(0, i0); i <= std::min(occN - 1, i1); i++) occGrid[j * occN + i] = 1;
}
}  // namespace

bool available(int portIdx) { loadIndex(); return portIdx >= 0 && portIdx < (int)Geo::ports.size() && gIndex.count(Geo::ports[portIdx].name) > 0; }
void clear() { if (gLoaded) gVersion++; gLoaded = false; gPort = -1; boxes.clear(); polys.clear(); roads.clear(); named.clear(); luGrid.clear(); occGrid.clear(); gTall = 0; }
bool loaded() { return gLoaded; }
int version() { return gVersion; }
V2 origin() { return gOrigin; }
bool hasBuildings() { return gLoaded && boxes.size() + polys.size() > 150; }
bool hasTowers() { return gLoaded && gTall >= 4; }
bool covers(double x, double z) { return gLoaded && std::fabs(x - gOrigin.x) < gHalf && std::fabs(z - gOrigin.z) < gHalf; }
int landuse(double x, double z) {
  if (!covers(x, z)) return 0;
  int i = cellOf(x - gOrigin.x, LU_CELL, luN), j = cellOf(z - gOrigin.z, LU_CELL, luN);
  return i < 0 || j < 0 || i >= luN || j >= luN ? 0 : luGrid[j * luN + i];
}
bool occupied(double x, double z) {
  if (!covers(x, z)) return false;
  int i = cellOf(x - gOrigin.x, OCC_CELL, occN), j = cellOf(z - gOrigin.z, OCC_CELL, occN);
  return !(i < 0 || j < 0 || i >= occN || j >= occN) && occGrid[j * occN + i];
}

bool load(int portIdx) {
  if (portIdx < 0 || portIdx >= (int)Geo::ports.size()) { clear(); return false; }
  if (portIdx == gPort && gRegion == Geo::regionVersion()) return gLoaded;   // (a region switch re-projects everything)
  clear(); gPort = portIdx; gRegion = Geo::regionVersion(); gVersion++;
  loadIndex();
  const Port& P = Geo::ports[portIdx];
  auto it = gIndex.find(P.name); if (it == gIndex.end()) return false;
  json J;
  try {
    std::string z = readFile(dataPath("scenery/" + it->second)); if (z.empty()) return false;
    int n = 0; char* raw = stbi_zlib_decode_malloc(z.data(), (int)z.size(), &n); if (!raw) return false;
    J = json::parse(raw, raw + n); std::free(raw);
  } catch (...) { return false; }
  double la0 = J.value("lat", P.lat), lo0 = J.value("lon", P.lon), kx = 111320.0 * std::cos(la0 * D2R), ky = 110574.0;
  auto W = [&](double e, double n) { return Geo::toXZ(la0 + n / ky, lo0 + e / kx); };
  gOrigin = W(0, 0);
  V2 ex = W(100, 0) - gOrigin; double rot = std::atan2(ex.z, ex.x);   // direction of east in XZ (0 for the lake charts, small in ocean regions)
  double ext = 0;
  for (auto& b : J["b"]) {
    Box x; x.c = W(b[0].get<double>(), b[1].get<double>()); x.len = b[2]; x.wid = b[3]; x.ang = (float)(-b[4].get<double>() * D2R + rot); x.h = b[5]; x.kind = b[6];
    ext = std::max({ext, std::fabs(x.c.x - gOrigin.x), std::fabs(x.c.z - gOrigin.z)}); boxes.push_back(x);
  }
  for (auto& b : J["B"]) {
    Poly x; x.h = b[0]; x.kind = b[1];
    for (size_t k = 2; k + 1 < b.size(); k += 2) x.p.push_back(W(b[k].get<double>(), b[k + 1].get<double>()));
    if (x.p.size() < 3) continue;
    x.area = polyArea(x.p); if (x.area < 0) { std::reverse(x.p.begin(), x.p.end()); x.area = -x.area; }
    V2 c{0, 0}; for (auto& q : x.p) c = c + q; x.c = c * (1.0 / x.p.size());
    ext = std::max({ext, std::fabs(x.c.x - gOrigin.x), std::fabs(x.c.z - gOrigin.z)});
    if (x.h >= 30) gTall++;
    polys.push_back(std::move(x));
  }
  for (auto& r : J["r"]) {
    Road x; x.cls = r[0]; x.bridge = r[1].get<int>() != 0;
    for (size_t k = 2; k + 1 < r.size(); k += 2) x.p.push_back(W(r[k].get<double>(), r[k + 1].get<double>()));
    if (x.p.size() >= 2) roads.push_back(std::move(x));
  }
  if (J.contains("names")) for (auto& nm : J["names"]) named.push_back({nm[0].get<std::string>(), W(nm[1].get<double>(), nm[2].get<double>())});
  gHalf = std::min(6000.0, std::max(800.0, ext + 60));
  if (J.contains("half")) gHalf = clampd(J["half"].get<double>(), 800.0, 9000.0);   // a venue mapped by land cover alone says how far it reaches
  // land-use raster (largest polygons first so parks inside residential areas win)
  luN = (int)std::ceil(2 * gHalf / LU_CELL); luGrid.assign((size_t)luN * luN, 0);
  struct LP { int cls; std::vector<V2> p; double a; };
  std::vector<LP> lps;
  for (auto& l : J["l"]) {
    LP x; x.cls = l[0];
    for (size_t k = 1; k + 1 < l.size(); k += 2) x.p.push_back(W(l[k].get<double>(), l[k + 1].get<double>()) - gOrigin);
    if (x.p.size() < 3) continue; x.a = std::fabs(polyArea(x.p)); lps.push_back(std::move(x));
  }
  std::sort(lps.begin(), lps.end(), [](const LP& a, const LP& b) { return a.a > b.a; });
  for (auto& lp : lps) {
    double z0 = 1e18, z1 = -1e18; for (auto& q : lp.p) { z0 = std::min(z0, q.z); z1 = std::max(z1, q.z); }
    int j0 = std::max(0, cellOf(z0, LU_CELL, luN)), j1 = std::min(luN - 1, cellOf(z1, LU_CELL, luN));
    std::vector<double> xs;
    for (int j = j0; j <= j1; j++) {
      double zc = -gHalf + (j + 0.5) * LU_CELL; xs.clear();
      for (size_t i = 0, k = lp.p.size() - 1; i < lp.p.size(); k = i++) { const V2 &a = lp.p[i], &b = lp.p[k]; if ((a.z > zc) != (b.z > zc)) xs.push_back(a.x + (b.x - a.x) * (zc - a.z) / (b.z - a.z)); }
      std::sort(xs.begin(), xs.end());
      for (size_t k = 0; k + 1 < xs.size(); k += 2) {
        int i0 = std::max(0, (int)std::ceil((xs[k] + gHalf) / LU_CELL - 0.5)), i1 = std::min(luN - 1, (int)std::floor((xs[k + 1] + gHalf) / LU_CELL - 0.5));
        for (int i = i0; i <= i1; i++) luGrid[(size_t)j * luN + i] = (unsigned char)lp.cls;
      }
    }
  }
  // occupied ground: buildings and roads
  occN = (int)std::ceil(2 * gHalf / OCC_CELL); occGrid.assign((size_t)occN * occN, 0);
  for (auto& b : boxes) occMark(b.c - gOrigin, std::max(b.len, b.wid) * 0.5 + 3);
  for (auto& p : polys) {
    double x0 = 1e18, x1 = -1e18, z0 = 1e18, z1 = -1e18; for (auto& q : p.p) { x0 = std::min(x0, q.x); x1 = std::max(x1, q.x); z0 = std::min(z0, q.z); z1 = std::max(z1, q.z); }
    for (double z = z0 - 4; z <= z1 + 4; z += OCC_CELL) for (double x = x0 - 4; x <= x1 + 4; x += OCC_CELL) occMark(V2{x, z} - gOrigin, 1);
  }
  static const double RW[] = {6, 14, 10, 8, 6, 5};
  for (auto& r : roads) for (size_t k = 0; k + 1 < r.p.size(); k++) {
    V2 a = r.p[k] - gOrigin, d = r.p[k + 1] - r.p[k]; double L = len(d); int n = std::max(1, (int)(L / 6));
    for (int s = 0; s <= n; s++) occMark(a + d * ((double)s / n), RW[std::min(5, r.cls)] * 0.5 + 2.5);
  }
  gLoaded = true;
  return true;
}

// ---------------- the flat map ----------------
namespace {
struct Canvas {
  unsigned char* px; int res; double x0, z0, step;
  void dot(int i, int j, const unsigned char* c) { if (i < 0 || j < 0 || i >= res || j >= res) return; unsigned char* d = px + ((size_t)j * res + i) * 4; d[0] = c[0]; d[1] = c[1]; d[2] = c[2]; d[3] = 0; }
  bool outside(V2 a, V2 b, double pad) const { double w = res * step; return std::max(a.x, b.x) < x0 - pad || std::min(a.x, b.x) > x0 + w + pad || std::max(a.z, b.z) < z0 - pad || std::min(a.z, b.z) > z0 + w + pad; }
  // a line `width` metres wide (never thinner than one pixel)
  void line(V2 a, V2 b, double width, const unsigned char* c) {
    if (outside(a, b, width)) return;
    double ax = (a.x - x0) / step, az = (a.z - z0) / step, bx = (b.x - x0) / step, bz = (b.z - z0) / step, r = std::max(0.5, width / step * 0.5);
    double L = std::hypot(bx - ax, bz - az); int n = std::max(1, (int)std::ceil(L * 2)); int ir = (int)std::ceil(r);
    for (int s = 0; s <= n; s++) {
      double x = ax + (bx - ax) * s / n, z = az + (bz - az) * s / n;
      if (x < -ir || z < -ir || x > res + ir || z > res + ir) continue;
      if (r <= 0.75) { dot((int)std::floor(x), (int)std::floor(z), c); continue; }
      for (int j = (int)std::floor(z - r); j <= (int)std::floor(z + r); j++) for (int i = (int)std::floor(x - r); i <= (int)std::floor(x + r); i++)
        if ((i + 0.5 - x) * (i + 0.5 - x) + (j + 0.5 - z) * (j + 0.5 - z) <= r * r) dot(i, j, c);
    }
  }
  void polygon(const std::vector<V2>& P, const unsigned char* c) {
    double xa = 1e18, xb = -1e18, za = 1e18, zb = -1e18; for (auto& q : P) { xa = std::min(xa, q.x); xb = std::max(xb, q.x); za = std::min(za, q.z); zb = std::max(zb, q.z); }
    if (outside({xa, za}, {xb, zb}, 0)) return;
    int i0 = std::max(0, (int)std::floor((xa - x0) / step)), i1 = std::min(res - 1, (int)std::floor((xb - x0) / step)), j0 = std::max(0, (int)std::floor((za - z0) / step)), j1 = std::min(res - 1, (int)std::floor((zb - z0) / step));
    bool any = false;
    for (int j = j0; j <= j1; j++) for (int i = i0; i <= i1; i++) if (inPoly(P, {x0 + (i + 0.5) * step, z0 + (j + 0.5) * step})) { dot(i, j, c); any = true; }
    if (!any) dot((int)std::floor(((xa + xb) / 2 - x0) / step), (int)std::floor(((za + zb) / 2 - z0) / step), c);   // smaller than a pixel: one dot
  }
};
}
void drawMap(unsigned char* rgba, int res, double x0, double z0, double step) {
  if (!gLoaded || step > 45) return;
  Canvas cv{rgba, res, x0, z0, step};
  static const unsigned char ROADC[3] = {252, 249, 240}, MAJOR[3] = {248, 222, 150}, EDGE[3] = {168, 160, 146}, BLD[3] = {158, 146, 136}, TALL[3] = {128, 118, 114};
  static const double RW[] = {6, 14, 10, 8, 6, 5};
  // roads: minor ones drop out as the map zooms out; each is drawn with a darker casing when there is room for one
  for (int pass = 0; pass < 2; pass++) for (auto& r : roads) {
    int cls = std::min(5, std::max(0, r.cls)); bool major = cls >= 1 && cls <= 2; double w = RW[cls] * 1.3;
    if (!major && step > (cls == 3 ? 28 : 12)) continue;
    bool casing = w / step > 2.2;
    if (pass == 0 && !casing) continue;
    for (size_t k = 0; k + 1 < r.p.size(); k++) cv.line(r.p[k], r.p[k + 1], pass == 0 ? w + 2.4 * step : w, pass == 0 ? EDGE : (major ? MAJOR : ROADC));
  }
  if (step > 14) return;
  for (auto& b : boxes) {
    double ca = std::cos(b.ang), sa = std::sin(b.ang), hl = b.len * 0.5, hw = b.wid * 0.5;
    std::vector<V2> P = {b.c + V2{ca * hl - sa * hw, sa * hl + ca * hw}, b.c + V2{ca * hl + sa * hw, sa * hl - ca * hw}, b.c + V2{-ca * hl + sa * hw, -sa * hl - ca * hw}, b.c + V2{-ca * hl - sa * hw, -sa * hl + ca * hw}};
    cv.polygon(P, b.h >= 30 ? TALL : BLD);
  }
  for (auto& p : polys) cv.polygon(p.p, p.h >= 30 ? TALL : BLD);
}
std::vector<Label> names() { std::vector<Label> out; if (gLoaded) for (auto& n : named) out.push_back({n.name, n.c}); return out; }

// ---------------- geometry ----------------
namespace {
struct Builder {
  Geom& g; V2 o;
  Vec3 P(V2 w, double y) { return {(float)(w.x - o.x), (float)y, (float)(w.z - o.z)}; }
  void quad(Vec3 a, Vec3 b, Vec3 c, Vec3 d, Vec3 col) {   // a,b,c,d in order round the face
    Vec3 n = (b - a).cross(d - a).norm(); if (n.length() < 0.5f) n = {0, 1, 0};
    uint32_t i0 = g.vert(a, n, col), i1 = g.vert(b, n, col), i2 = g.vert(c, n, col), i3 = g.vert(d, n, col); g.tri(i0, i1, i2); g.tri(i0, i2, i3);
  }
  void triF(Vec3 a, Vec3 b, Vec3 c, Vec3 col) { Vec3 n = (b - a).cross(c - a).norm(); uint32_t i0 = g.vert(a, n, col), i1 = g.vert(b, n, col), i2 = g.vert(c, n, col); g.tri(i0, i1, i2); }
  // walls up from y0 to y1 round a polygon (any winding: faces are two-sided in the shader), flat roof by ear clipping
  void prism(const std::vector<V2>& p, double y0, double y1, Vec3 wall, Vec3 roof) {
    int n = (int)p.size();
    for (int i = 0; i < n; i++) { V2 a = p[i], b = p[(i + 1) % n]; quad(P(a, y0), P(b, y0), P(b, y1), P(a, y1), wall); }
    std::vector<int> idx(n); for (int i = 0; i < n; i++) idx[i] = i;
    std::vector<uint32_t> vt(n); for (int i = 0; i < n; i++) vt[i] = g.vert(P(p[i], y1), {0, 1, 0}, roof);
    auto cr = [](V2 a, V2 b, V2 c) { return (b.x - a.x) * (c.z - a.z) - (b.z - a.z) * (c.x - a.x); };
    int guard = 0;
    while (idx.size() > 3 && guard++ < 4000) {
      bool cut = false; int m = (int)idx.size();
      for (int k = 0; k < m; k++) {
        int i0 = idx[(k + m - 1) % m], i1 = idx[k], i2 = idx[(k + 1) % m];
        if (cr(p[i0], p[i1], p[i2]) <= 0) continue;
        bool inside = false;
        for (int q = 0; q < m && !inside; q++) { int j = idx[q]; if (j == i0 || j == i1 || j == i2) continue; if (cr(p[i0], p[i1], p[j]) > 0 && cr(p[i1], p[i2], p[j]) > 0 && cr(p[i2], p[i0], p[j]) > 0) inside = true; }
        if (inside) continue;
        g.tri(vt[i0], vt[i1], vt[i2]); idx.erase(idx.begin() + k); cut = true; break;
      }
      if (!cut) break;
    }
    if (idx.size() == 3) g.tri(vt[idx[0]], vt[idx[1]], vt[idx[2]]);
  }
  // a box with an optional gabled roof (ridge along the long axis)
  void house(V2 c, double L, double Wd, double ang, double y0, double eave, double rise, Vec3 wall, Vec3 roof) {
    V2 u{std::cos(ang), std::sin(ang)}, v{-u.z, u.x}; double a = L / 2, b = Wd / 2;
    V2 q[4] = {c - u * a - v * b, c + u * a - v * b, c + u * a + v * b, c - u * a + v * b};
    for (int i = 0; i < 4; i++) quad(P(q[i], y0), P(q[(i + 1) % 4], y0), P(q[(i + 1) % 4], eave), P(q[i], eave), wall);
    if (rise <= 0.05) { quad(P(q[0], eave), P(q[1], eave), P(q[2], eave), P(q[3], eave), roof); return; }
    V2 r0 = c - u * a, r1 = c + u * a; double top = eave + rise, ov = 0.35;
    V2 e0 = q[0] - v * ov, e1 = q[1] - v * ov, e2 = q[2] + v * ov, e3 = q[3] + v * ov;
    quad(P(e0, eave - 0.15), P(e1, eave - 0.15), P(r1, top), P(r0, top), roof);
    quad(P(e2, eave - 0.15), P(e3, eave - 0.15), P(r0, top), P(r1, top), roof);
    triF(P(q[1], eave), P(q[2], eave), P(r1, top), wall); triF(P(q[3], eave), P(q[0], eave), P(r0, top), wall);
  }
  void pole(V2 w, double y0, double h, double r, Vec3 col) { Geom c = cylinder((float)r, (float)r, (float)h, 6, col, {(float)(w.x - o.x), (float)(y0 + h / 2), (float)(w.z - o.z)}); g.append(c); }
};
const uint32_t WALLS[] = {0xe8e2d4, 0xd9cbb0, 0xc9c2b4, 0xf0ece4, 0xb9a48c, 0xa9b2b8, 0xdcd3c0, 0xb5543c, 0x9a8f80, 0xcfc8bb};
const uint32_t ROOFS[] = {0x4a4a4a, 0x5a4338, 0x3d4a52, 0x2f2f2f, 0x6b3a2a, 0x555a5e};
const uint32_t BIG[] = {0xb9c1c7, 0x9aa5ae, 0xd5d0c5, 0x8d9aa3, 0xc4b8a6, 0x7e8a94, 0xa8a49c, 0xbfc7cc};
}  // namespace

void build(Geom& g, int quality, Stats* st, Geom* roadsOut) {
  auto t0 = std::chrono::steady_clock::now();
  Stats S; if (!gLoaded || gPort < 0) { if (st) *st = S; return; }
  const Port& port = Geo::ports[gPort]; V2 club{port.x, port.z}, launch{port.lx, port.lz};
  Builder B{g, gOrigin};
  S.boxes = (int)boxes.size(); S.polys = (int)polys.size();
  auto ground = [](V2 w, bool& water) { Elev e = Geo::elevation(w.x, w.z); water = e.sd > 0.5; double top; if (water && Geo::structureAt(w.x, w.z, &top)) { water = false; return std::max(1.2, top); } return std::max(0.5, e.h); };
  // ---- buildings: nearest to the launch first, within the quality budget
  size_t capBox = quality >= 2 ? 45000 : quality == 1 ? 18000 : 7000, capPoly = quality >= 2 ? 6000 : quality == 1 ? 3000 : 1500;
  std::vector<int> ord(boxes.size()); for (size_t i = 0; i < ord.size(); i++) ord[i] = (int)i;
  if (ord.size() > capBox) { std::nth_element(ord.begin(), ord.begin() + capBox, ord.end(), [&](int a, int b) { return len(boxes[a].c - launch) < len(boxes[b].c - launch); }); ord.resize(capBox); }
  // the clubhouse: a mapped building at the club (by name, else the nearest substantial one within 90 m)
  int clubBox = -1, clubPoly = -1; double bd = 90; V2 clubAt = club;
  for (auto& nm : named) if (nm.name.find(port.name.substr(0, std::min<size_t>(8, port.name.size()))) != std::string::npos || nm.name.find("Yacht") != std::string::npos || nm.name.find("Sailing") != std::string::npos) { if (len(nm.c - club) < 600) { clubAt = nm.c; bd = 25; break; } }
  { double best = bd; for (size_t i = 0; i < boxes.size(); i++) { double d = len(boxes[i].c - clubAt); if (d < best && boxes[i].len * boxes[i].wid > 70) { best = d; clubBox = (int)i; } }
    for (size_t i = 0; i < polys.size(); i++) { double d = len(polys[i].c - clubAt); if (d < best + 15 && polys[i].area < 6000) { best = d - 15; clubPoly = (int)i; clubBox = -1; } } }
  Vec3 clubWall = hexColor(0xf6f3ea), clubRoof = hexColor(0x8a2f26);
  V2 flagAt = club; bool haveClub = false;
  for (int bi : ord) {
    const Box& b = boxes[bi]; bool water; double y = ground(b.c, water); if (water && b.kind != 7) continue;
    double hs = hash2(b.c.x * 0.37, b.c.z * 0.53), hs2 = hash2(b.c.z * 0.71, b.c.x * 0.29), area = b.len * b.wid;
    bool small = area < 320 && b.wid < 15;
    double h = b.h;
    if (h <= 0.5) {
      switch (b.kind) { case 1: h = hs < 0.45 ? 3.0 : 5.6; break; case 2: h = 9 + 6 * hs; break; case 3: h = 5 + 5 * hs; break; case 4: h = 6 + 4 * hs; break; case 5: h = 9; break; case 6: h = 2.6; break; case 7: h = 3.2; break;
        default: h = area < 60 ? 2.8 : small ? (hs < 0.5 ? 3.0 : 5.6) : 5 + 4 * hs; }
    }
    bool gable = small && b.kind != 4 && b.kind != 3 && h < 13;
    double rise = gable ? std::min(3.2, b.wid * 0.3) : 0, eave = gable && b.h > 0.5 ? std::max(2.4, h - rise) : h;
    Vec3 wall = hexColor(small ? WALLS[(int)(hs * 97) % 10] : BIG[(int)(hs * 97) % 8]) * (float)(0.9 + 0.2 * hs2);
    Vec3 roof = gable ? hexColor(ROOFS[(int)(hs2 * 89) % 6]) : hexColor(0x6a6c6e) * (float)(0.8 + 0.4 * hs2);
    if (bi == clubBox) { wall = clubWall; roof = clubRoof; flagAt = b.c + V2{std::cos(b.ang), std::sin(b.ang)} * (b.len / 2 + 3); haveClub = true; if (!gable) { rise = std::min(3.0, b.wid * 0.25); gable = true; } }
    B.house(b.c, b.len, b.wid, b.ang, y - 0.6, y + eave, rise, wall, roof); S.drawnBuildings++;
  }
  std::vector<int> po(polys.size()); for (size_t i = 0; i < po.size(); i++) po[i] = (int)i;
  if (po.size() > capPoly) { std::nth_element(po.begin(), po.begin() + capPoly, po.end(), [&](int a, int b) { return polys[a].h * 40 - len(polys[a].c - launch) > polys[b].h * 40 - len(polys[b].c - launch); }); po.resize(capPoly); }
  for (int pi : po) {
    const Poly& p = polys[pi]; bool water; double y = ground(p.c, water); if (water) continue;
    double hs = hash2(p.c.x * 0.37, p.c.z * 0.53), h = p.h;
    if (h <= 0.5) { switch (p.kind) { case 2: h = 14 + 10 * hs; break; case 4: h = 8 + 5 * hs; break; case 5: h = 14; break; case 8: h = 22; break; default: h = p.area > 4000 ? 9 + 6 * hs : 7 + 8 * hs; } }
    Vec3 wall = hexColor(BIG[(int)(hs * 97) % 8]) * (float)(0.9 + 0.2 * hash2(p.c.z, p.c.x)), roof = hexColor(0x5f6163) * (float)(0.8 + 0.5 * hs);
    if (h > 60) wall = hexColor(hs < 0.5 ? 0x7f8f9c : 0x9fb0bb);   // glassy towers
    if (pi == clubPoly) { if (p.h <= 0.5) h = 7.5; wall = clubWall; roof = clubRoof; flagAt = p.p[0] + (p.p[0] - p.c) * (4.0 / std::max(1.0, len(p.p[0] - p.c))); haveClub = true; }
    double ymin = y; for (auto& q : p.p) { bool w2; ymin = std::min(ymin, ground(q, w2)); }
    B.prism(p.p, ymin - 0.6, y + h, wall, roof); S.drawnBuildings++;
    if (h > 45 && p.area > 300) {   // roof plant / crown on towers
      std::vector<V2> in; for (auto& q : p.p) in.push_back(p.c + (q - p.c) * 0.55); B.prism(in, y + h, y + h + 3.5 + 4 * hs, wall * 0.85f, roof);
    }
  }
  S.clubhouseFromMap = haveClub;
  if (!haveClub) {   // no mapped clubhouse: a generated one ashore of the club point, facing the water
    V2 dir = launch - club; double dl = len(dir); dir = dl > 1 ? dir * (1.0 / dl) : V2{1, 0}; V2 c = club; bool found = false;
    for (double s = 0; s <= 260 && !found; s += 6) for (int sgn : {-1, 1}) { V2 q = club - dir * (s * sgn); Elev e = Geo::elevation(q.x, q.z); if (e.sd < -14 && e.sd > -400 && !occupied(q.x, q.z)) { c = q; found = true; break; } }
    if (found) {
      bool w; double y = ground(c, w); double ang = std::atan2(dir.z, dir.x) + PI / 2;
      B.house(c, 20, 10, ang, y - 0.6, y + 4.2, 2.6, clubWall, clubRoof);
      B.house(c + dir * 6.5, 14, 3, ang, y - 0.6, y + 0.5, 0, hexColor(0x9a8468), hexColor(0x9a8468));   // deck toward the water
      flagAt = c + dir * 10 + V2{-dir.z, dir.x} * 12; haveClub = true;
    }
  }
  if (haveClub) {   // flagpole with a yardarm and a burgee
    bool w; double y = ground(flagAt, w); Vec3 white = hexColor(0xf4f4f0);
    B.pole(flagAt, y, 12, 0.09, white);
    V2 u{1, 0}; B.quad(B.P(flagAt - u * 2.2, y + 9), B.P(flagAt + u * 2.2, y + 9), B.P(flagAt + u * 2.2, y + 9.12), B.P(flagAt - u * 2.2, y + 9.12), white);
    B.triF(B.P(flagAt, y + 11.9), B.P(flagAt, y + 10.9), B.P(flagAt + u * 1.9, y + 11.4), hexColor(0x1f4fa8));
  }
  size_t roadI0 = g.i.size(), roadV0 = g.v.size() / 9;
  // ---- roads (draped on the ground) and bridges (chained end to end, arched over water)
  static const double RW[] = {5, 13, 9.5, 7.5, 6, 4.5}, CLEAR[] = {7, 30, 20, 12, 7, 9};
  Vec3 asphalt = hexColor(0x4b4d50), deckCol = hexColor(0x8f9092), steel = hexColor(0x5d6a66);
  std::vector<Road> chain; std::vector<char> used(roads.size(), 0);
  for (size_t i = 0; i < roads.size(); i++) {
    if (!roads[i].bridge || used[i]) continue;
    Road c = roads[i]; used[i] = 1; bool grew = true;
    while (grew) {
      grew = false;
      for (size_t k = 0; k < roads.size(); k++) {
        if (used[k] || !roads[k].bridge || roads[k].cls != c.cls) continue; const auto& q = roads[k].p;
        if (len(q.front() - c.p.back()) < 2) { c.p.insert(c.p.end(), q.begin() + 1, q.end()); used[k] = 1; grew = true; }
        else if (len(q.back() - c.p.front()) < 2) { c.p.insert(c.p.begin(), q.begin(), q.end() - 1); used[k] = 1; grew = true; }
        else if (len(q.back() - c.p.back()) < 2) { c.p.insert(c.p.end(), q.rbegin() + 1, q.rend()); used[k] = 1; grew = true; }
        else if (len(q.front() - c.p.front()) < 2) { c.p.insert(c.p.begin(), q.rbegin(), q.rend() - 1); used[k] = 1; grew = true; }
      }
    }
    chain.push_back(std::move(c));
  }
  auto strip = [&](const std::vector<V2>& p, const std::vector<double>& y, double w, double thick, Vec3 col) {
    for (size_t k = 0; k + 1 < p.size(); k++) {
      V2 d = p[k + 1] - p[k]; double L = len(d); if (L < 0.05) continue; d = d * (1.0 / L); V2 s{-d.z * w / 2, d.x * w / 2};
      V2 a = p[k], b = p[k + 1];
      B.quad(B.P(a - s, y[k]), B.P(a + s, y[k]), B.P(b + s, y[k + 1]), B.P(b - s, y[k + 1]), col);
      if (thick > 0) {
        B.quad(B.P(a - s, y[k] - thick), B.P(b - s, y[k + 1] - thick), B.P(b - s, y[k + 1]), B.P(a - s, y[k]), col * 0.8f);
        B.quad(B.P(a + s, y[k]), B.P(b + s, y[k + 1]), B.P(b + s, y[k + 1] - thick), B.P(a + s, y[k] - thick), col * 0.8f);
        B.quad(B.P(a - s, y[k] - thick), B.P(a + s, y[k] - thick), B.P(b + s, y[k + 1] - thick), B.P(b - s, y[k + 1] - thick), col * 0.6f);
      }
    }
  };
  auto resample = [](const std::vector<V2>& p, double step) { std::vector<V2> o; o.push_back(p[0]); for (size_t k = 0; k + 1 < p.size(); k++) { V2 d = p[k + 1] - p[k]; double L = len(d); int n = std::max(1, (int)std::ceil(L / step)); for (int s = 1; s <= n; s++) o.push_back(p[k] + d * ((double)s / n)); } return o; };
  for (auto& r : roads) {
    if (r.bridge || r.cls == 5) continue;
    bool minor = r.cls >= 4; std::vector<V2> p = resample(r.p, 18); std::vector<double> y(p.size()); bool keep = false, wet = false;
    for (size_t k = 0; k < p.size(); k++) { Elev e = Geo::elevation(p[k].x, p[k].z); y[k] = std::max(0.5, e.h) + 0.22; if (e.sd > 2) wet = true; if (!minor || e.sd > -900) keep = true; }
    if (!keep || wet) continue;
    strip(p, y, RW[std::min(5, r.cls)], 0, asphalt * (minor ? 1.15f : 1.0f)); S.roads++;
  }
  for (auto& c : chain) {
    std::vector<V2> p = resample(c.p, 12); size_t n = p.size(); if (n < 2) continue;
    std::vector<double> gy(n), y(n), sdv(n); bool overWater = false; double total = 0; std::vector<double> s(n, 0);
    for (size_t k = 0; k < n; k++) { Elev e = Geo::elevation(p[k].x, p[k].z); gy[k] = e.sd > 0 ? 0 : std::max(0.5, e.h); sdv[k] = e.sd; if (e.sd > 3) overWater = true; if (k) { total += len(p[k] - p[k - 1]); s[k] = total; } }
    if (total < 8) continue;
    double w = RW[std::min(5, c.cls)] * 1.15, peak = overWater ? std::max(CLEAR[std::min(5, c.cls)], std::max(gy[0], gy[n - 1]) + 4) : 0;
    if (overWater && total < 120) peak = std::min(peak, 4 + total * 0.06);   // short spans over creeks and slips stay low
    for (size_t k = 0; k < n; k++) {
      double t = s[k] / total, base = gy[0] + (gy[n - 1] - gy[0]) * t + 0.3;
      y[k] = overWater ? std::max(base, base + (peak - base) * std::pow(std::sin(PI * t), 0.55)) : std::max(base, gy[k] + 5.5);   // over land: a flyover
      if (!overWater) { double ramp = std::min(1.0, std::min(t, 1 - t) * total / 60); y[k] = base + (y[k] - base) * ramp; }
    }
    strip(p, y, w, 1.3, deckCol); S.bridges++;
    double next = 20;
    for (size_t k = 1; k + 1 < n; k++) if (s[k] >= next) { next = s[k] + (c.cls <= 2 ? 45 : 30); double hgt = y[k] - 1.3 - (sdv[k] > 0 ? -3.0 : gy[k]); if (hgt > 2.5) { double bot = sdv[k] > 0 ? -3.0 : gy[k] - 0.5; Geom pr = box({(float)(w * 0.7), (float)(y[k] - 1.3 - bot), 2.2f}, c.cls == 5 ? steel : deckCol * 0.85f, {0, (float)((y[k] - 1.3 + bot) / 2), 0});
        V2 d = p[k + 1] - p[k - 1]; float ang = (float)std::atan2(d.x, -d.z); pr.transform(Mat4::translate((float)(p[k].x - gOrigin.x), 0, (float)(p[k].z - gOrigin.z)) * Mat4::rotY(-ang)); g.append(pr); } }
    if (c.cls == 5 && overWater) {   // railway truss: a simple through-truss outline over the water
      for (size_t k = 0; k + 1 < n; k++) if (sdv[k] > 0) for (int sg : {-1, 1}) { V2 d = p[k + 1] - p[k]; double L = len(d); if (L < 0.1) continue; d = d * (1.0 / L); V2 sd{-d.z * w / 2 * sg, d.x * w / 2 * sg};
          B.quad(B.P(p[k] + sd, y[k] + 6.5), B.P(p[k + 1] + sd, y[k + 1] + 6.5), B.P(p[k + 1] + sd, y[k + 1] + 7.1), B.P(p[k] + sd, y[k] + 7.1), steel);
          B.quad(B.P(p[k] + sd, y[k]), B.P(p[k] + sd + d * 0.5, y[k]), B.P(p[k + 1] + sd, y[k + 1] + 6.8), B.P(p[k + 1] + sd - d * 0.5, y[k + 1] + 6.8), steel); }
    }
  }
  S.ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
  if (st) *st = S;
  if (roadsOut) {   // roads and bridges to their own mesh (the renderer gives them another material)
    std::vector<int> remap(g.v.size() / 9, -1);
    for (size_t q = roadI0; q < g.i.size(); q++) { uint32_t v = g.i[q]; if (remap[v] < 0) { remap[v] = (int)(roadsOut->v.size() / 9); roadsOut->v.insert(roadsOut->v.end(), g.v.begin() + v * 9, g.v.begin() + v * 9 + 9); } roadsOut->i.push_back((uint32_t)remap[v]); }
    g.i.resize(roadI0); bool tail = true; for (uint32_t v : g.i) if (v >= roadV0) { tail = false; break; } if (tail) g.v.resize(roadV0 * 9);
  }
}

}  // namespace Scenery
}  // namespace lfx

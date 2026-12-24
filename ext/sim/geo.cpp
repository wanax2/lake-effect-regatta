#include "geo.h"
#include "depth.h"
#include "../third_party/json.hpp"
#include <unordered_map>
#include <fstream>
#include <sstream>
#include <deque>
#include <cstring>
#include <cmath>
#include "../third_party/stb_image.h"

using json = nlohmann::json;
namespace lfx {

static Rng gRng(12345);
double frand() { return gRng.next(); }
void frandSeed(unsigned s) { gRng = Rng(s); }
std::string readFile(const std::string& path) {
  std::ifstream f(path, std::ios::binary);
  if (!f) throw std::runtime_error("cannot open " + path);
  std::stringstream ss; ss << f.rdbuf(); return ss.str();
}

namespace TW { bool ground(double x, double z, double& h, double* cover); }
namespace Geo {
std::vector<Lake> lakes;
std::vector<Port> ports;
double lat0, lon0, kx, kz;

static std::vector<int16_t> SDF;
static std::vector<uint8_t> LAKEG, HFAR;
static int NX, NZ; static double X0, Z0, CELL;
struct Seg { double ax, az, bx, bz; int lake; int prev, next; };
static std::vector<Seg> segs;
static std::unordered_map<long long, std::vector<int>> hash;
static const double BUCKET = 1000;
static double SIGN = 1;
static double NEAR_T = 2600, NEAR_R = 2000;   // exact shoreline distance is used within NEAR_T of the coast
static bool AEQD = false; static double cLat = 0, cLon = 0, sinC0 = 0, cosC0 = 1, regionR = 0;
static int regionVer = 0;
static const double RE = 6371008.8;
static inline long long key(int i, int j) { return (long long)i * 100003LL + j; }

static std::vector<uint8_t> b64(const std::string& s) {
  static int T[256]; static bool init = false;
  if (!init) { for (int i = 0; i < 256; i++) T[i] = -1; const char* a = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/"; for (int i = 0; i < 64; i++) T[(unsigned char)a[i]] = i; init = true; }
  std::vector<uint8_t> out; out.reserve(s.size() * 3 / 4);
  int val = 0, bits = -8;
  for (unsigned char c : s) { if (T[c] < 0) continue; val = (val << 6) + T[c]; bits += 6; if (bits >= 0) { out.push_back((uint8_t)((val >> bits) & 0xFF)); bits -= 8; } }
  return out;
}

template <typename T> static double sampleGrid(const std::vector<T>& a, double x, double z, double scale) {
  double fx = (x - X0) / CELL, fz = (z - Z0) / CELL;
  fx = clampd(fx, 0, NX - 1.001); fz = clampd(fz, 0, NZ - 1.001);
  int i = (int)fx, j = (int)fz; double tx = fx - i, tz = fz - j;
  double A = a[j * NX + i], B = a[j * NX + i + 1], C = a[(j + 1) * NX + i], D = a[(j + 1) * NX + i + 1];
  return ((A * (1 - tx) + B * tx) * (1 - tz) + (C * (1 - tx) + D * tx) * tz) * scale;
}
static int gridNearest(const std::vector<uint8_t>& a, double x, double z) {
  int i = std::max(0, std::min(NX - 1, (int)std::lround((x - X0) / CELL)));
  int j = std::max(0, std::min(NZ - 1, (int)std::lround((z - Z0) / CELL)));
  return a[j * NX + i];
}
double coarseSD(double x, double z) { return sampleGrid(SDF, x, z, 1); }

static bool nearestSeg(double x, double z, double R, double& dist, int& bi, double& bt) {
  int ci = (int)std::floor(x / BUCKET), cj = (int)std::floor(z / BUCKET), rr = (int)std::ceil(R / BUCKET);
  double best = 1e18; bi = -1;
  // search rings of buckets outward and stop once nothing further out can be nearer
  for (int ring = 0; ring <= rr; ring++) {
    if (bi >= 0 && best <= (double)(ring - 1) * BUCKET * (ring - 1) * BUCKET && ring > 1) break;
    for (int i = ci - ring; i <= ci + ring; i++) for (int j = cj - ring; j <= cj + ring; j++) {
    if (std::max(std::abs(i - ci), std::abs(j - cj)) != ring) continue;
    auto it = hash.find(key(i, j)); if (it == hash.end()) continue;
    for (int k : it->second) {
      const Seg& s = segs[k];
      double dx = s.bx - s.ax, dz = s.bz - s.az, L2 = dx * dx + dz * dz; if (L2 == 0) L2 = 1;
      double t = ((x - s.ax) * dx + (z - s.az) * dz) / L2; t = clampd(t, 0, 1);
      double px = s.ax + t * dx - x, pz = s.az + t * dz - z, d2 = px * px + pz * pz;
      if (d2 < best) { best = d2; bi = k; bt = t; }
    }
    }
  }
  if (bi < 0) return false;
  dist = std::sqrt(best); return true;
}
static double segSide(int si, double x, double z) { const Seg& s = segs[si]; return (s.bx - s.ax) * (z - s.az) - (s.bz - s.az) * (x - s.ax); }

SignedDist signedDist(double x, double z) {
  double c = coarseSD(x, z);
  if (std::fabs(c) > NEAR_T) return {c, gridNearest(LAKEG, x, z)};
  double d, t; int i;
  if (!nearestSeg(x, z, NEAR_R, d, i, t)) return {c, gridNearest(LAKEG, x, z)};
  double side;
  if (t > 0.0001 && t < 0.9999) side = segSide(i, x, z);
  else {
    int other = t <= 0.0001 ? segs[i].prev : segs[i].next;
    side = sgn(segSide(i, x, z)) + sgn(segSide(other, x, z));
    if (side == 0) side = segSide(i, x, z);
  }
  return {(side * SIGN >= 0 ? 1 : -1) * d, segs[i].lake};
}

static uint32_t h2(int i, int j) { uint32_t n = (uint32_t)i * 374761393u + (uint32_t)j * 668265263u; n = (n ^ (n >> 13)) * 1274126177u; return n ^ (n >> 16); }
static double h2f(int i, int j) { return h2(i, j) / 4294967295.0; }
double vnoise(double x, double z) {
  int i = (int)std::floor(x), j = (int)std::floor(z); double fx = x - i, fz = z - j;
  double u = fx * fx * (3 - 2 * fx), v = fz * fz * (3 - 2 * fz);
  double a = h2f(i, j), b = h2f(i + 1, j), c = h2f(i, j + 1), d = h2f(i + 1, j + 1);
  return (a * (1 - u) + b * u) * (1 - v) + (c * (1 - u) + d * u) * v;
}
double fbm(double x, double z) { return vnoise(x, z) * 0.5 + vnoise(x * 2.03 + 17, z * 2.03 + 3) * 0.3 + vnoise(x * 4.1 + 5, z * 4.1 + 41) * 0.2; }

double depthFrom(double sd, int lake) {
  const Lake& L = lakes[lake >= 0 && lake < (int)lakes.size() ? lake : 0];
  return L.maxDepth * (1 - std::exp(-sd / L.depthL)) + std::min(sd, 40.0) * 0.02;
}
double landHeight(double d, int lake, double x, double z) {
  const Lake& L = lakes[lake >= 0 && lake < (int)lakes.size() ? lake : 0];
  // Where the elevation model covers the land, the hills are the real ones: a low bank at the water's edge (the model's
  // 120 m cells cannot draw a shoreline) that gives way to the measured ground over the first 300 m, and fades back
  // to the generated land where the model stops, about 10 km from the water.
  double g, cover;
  if (d < 8500 && TW::ground(x, z, g, &cover)) {
    double bank = L.bank * (1 - std::exp(-d / 60)) + 0.004 * d + 0.6;
    double w = clampd((d - 50) / 270, 0, 1); w = w * w * (3 - 2 * w);
    // (the shoreline is not always where the model has it - Lake George's is drawn up to 2 km off - so the measured ground
    // is kept under a slope of 1 in 2 from the water's edge and above a low floor: no walls at the shore, no land awash)
    g = std::max(g, 0.6 + 2.0 * (1 - std::exp(-d / 60)));
    double hd = std::max(0.6, std::min(bank * (1 - w) + g * w, 1.5 + 0.5 * d));
    double wf = std::max(clampd((d - 6000) / 2500, 0, 1), 1 - cover);
    if (wf <= 0) return hd;
    double nearH = L.bank * (1 - std::exp(-d / 60)) + L.rise * (1 - std::exp(-d / L.riseDist)) + 0.004 * d, far = sampleGrid(HFAR, x, z, 2), ww = clampd((d - 900) / 1400, 0, 1);
    double base = nearH * (1 - ww) + far * ww, n = (fbm(x / 1800, z / 1800) - 0.5) * 2, amp = std::min(1.0, d / 500) * (12 + base * 0.15);
    return hd * (1 - wf) + std::max(0.6, base + n * amp + 0.6) * wf;
  }
  double nearH = L.bank * (1 - std::exp(-d / 60)) + L.rise * (1 - std::exp(-d / L.riseDist)) + 0.004 * d;
  double far = sampleGrid(HFAR, x, z, 2);
  double w = clampd((d - 900) / 1400, 0, 1);
  double base = nearH * (1 - w) + far * w;
  double n = (fbm(x / 1800, z / 1800) - 0.5) * 2;
  double amp = std::min(1.0, d / 500) * (12 + base * 0.15);
  return std::max(0.6, base + n * amp + 0.6);
}
static const std::string& lakeName(int i) { return lakes[i >= 0 && i < (int)lakes.size() ? i : 0].name; }
static double oceanDepth(double x, double z, double sd);
static const int SRC_WORLD_SEA = 7, SRC_WORLD_LAKE = 8;
static int gLastSrc = SRC_WORLD_SEA;   // source of the last oceanDepth()/lakeDepthAt() answer
namespace W { static bool gridDepth(double lat, double lon, const std::string& lake, double& depth, int& src, double& res); static const char* gridSrcName(int s); }
// measured depth from a regional grid, blended toward the shore over one grid cell; < 0 if none
static double gridDepthBlend(double x, double z, double sd, const std::string& lake) {
  double la, lo; toLL(x, z, la, lo); double g, res; int src;
  if (!W::gridDepth(la, lo, lake, g, src, res)) return -1;
  double w = clampd(sd / std::max(1.0, res), 0, 1);
  gLastSrc = src;
  return std::max(0.4, 0.6 * (1 - w) + std::max(0.6, g) * w);
}
// world lakes: a steeper inshore slope than the old one-scale model, then the lake's own basin depth
static double lakeDepthW(double sd, int lake) {
  const Lake& L = lakes[lake >= 0 && lake < (int)lakes.size() ? lake : 0];
  double a = std::min(15.0, L.maxDepth * 0.3);
  return 1.0 + a * (1 - std::exp(-sd / 700)) + std::max(0.0, L.maxDepth - 1 - a) * (1 - std::exp(-sd / L.depthL));
}
static double lakeDepthAt(double x, double z, double sd, int lake) {
  double g = gridDepthBlend(x, z, sd, lakeName(lake));
  if (g >= 0) return g;
  gLastSrc = SRC_WORLD_LAKE; return lakeDepthW(sd, lake);
}
// ---------- harbour structures (OpenStreetMap) ----------
std::vector<Harbour> harbours;
static std::vector<std::vector<V2>> hXZ; static int hVer = -999;
struct HSeg { V2 a, b; float hw, top; };
static std::vector<HSeg> hSegs; static std::unordered_map<long long, std::vector<int>> hGrid; static const double HB = 150;
static void harbourLoad() {
  static bool tried = false; if (tried) return; tried = true;
  try {
    json J = json::parse(readFile(dataPath("harbours.json")));
    for (auto& f : J["features"]) { Harbour h; h.type = f["t"]; h.name = f.value("n", ""); h.width = f.value("w", 0.0); h.area = f.value("area", 0) != 0; for (auto& p : f["p"]) h.ll.push_back({p[0].get<double>(), p[1].get<double>()}); harbours.push_back(std::move(h)); }
  } catch (...) {}
}
static void harbourIndex() {
  harbourLoad();
  if (hVer == regionVer) return; hVer = regionVer;
  hXZ.clear(); hSegs.clear(); hGrid.clear();
  for (auto& h : harbours) {
    std::vector<V2> v; for (auto& p : h.ll) v.push_back(toXZ(p.first, p.second)); hXZ.push_back(v);
    if (h.type == "marina") continue;
    double w = h.width > 0 ? h.width : h.type == "breakwater" ? 14 : h.type == "groyne" ? 7 : h.type == "pier" ? 4 : 2.5;
    float top = h.type == "pier" ? 1.4f : h.type == "breakwater" ? 2.6f : 1.8f;
    for (size_t i = 0; i + 1 < v.size(); i++) {
      HSeg sg{v[i], v[i + 1], (float)(w / 2), top}; int id = (int)hSegs.size(); hSegs.push_back(sg);
      double x0 = std::min(sg.a.x, sg.b.x) - w, x1 = std::max(sg.a.x, sg.b.x) + w, z0 = std::min(sg.a.z, sg.b.z) - w, z1 = std::max(sg.a.z, sg.b.z) + w;
      if ((x1 - x0) / HB * (z1 - z0) / HB > 400) continue;   // skip absurd segments (projection seams)
      for (int gx = (int)std::floor(x0 / HB); gx <= (int)std::floor(x1 / HB); gx++) for (int gz = (int)std::floor(z0 / HB); gz <= (int)std::floor(z1 / HB); gz++) hGrid[(long long)gx * 1000003LL + gz].push_back(id);
    }
  }
}
const std::vector<V2>& harbourXZ(size_t i) { harbourIndex(); static std::vector<V2> none; return i < hXZ.size() ? hXZ[i] : none; }
bool structureAt(double x, double z, double* topH) {
  harbourIndex(); if (hSegs.empty()) return false;
  auto it = hGrid.find((long long)(int)std::floor(x / HB) * 1000003LL + (int)std::floor(z / HB)); if (it == hGrid.end()) return false;
  for (int id : it->second) {
    const HSeg& s = hSegs[id]; double vx = s.b.x - s.a.x, vz = s.b.z - s.a.z, L2 = vx * vx + vz * vz;
    double t = L2 > 0 ? clampd(((x - s.a.x) * vx + (z - s.a.z) * vz) / L2, 0, 1) : 0;
    double dx = x - (s.a.x + vx * t), dz = z - (s.a.z + vz * t);
    if (dx * dx + dz * dz <= (double)s.hw * s.hw) { if (topH) *topH = s.top; return true; }
  }
  return false;
}
static Elev elevationBase(double x, double z, const SignedDist& r);
Elev elevation(double x, double z) {
  SignedDist r = signedDist(x, z);
  if (r.sd > -2 && structureAt(x, z)) { Elev e = elevationBase(x, z, r); if (e.h > 0) { e.h = -2.0; e.sd = std::max(e.sd, 1.0); } e.structure = true; return e; }
  return elevationBase(x, z, r);
}
// Where the charts decide what is water, the land model still measures "distance inland" from the coarse coastline,
// and the two can disagree by a kilometre: ground beside the charted waterline came out 30-100 m high, a cliff round
// the lake with the docks at its foot. So near charted water the land is held under a bank profile measured from
// the real waterline: a low shore that steepens into the hillside over about 400 m.
static double shoreCap(double x, double z, const std::string& lake) {
  static const bool off = std::getenv("LFX_NOCAP") != nullptr; if (off) return 1e9;   // (to compare against the uncapped land)
  // Distance to the charted water from a cached field: 640 m tiles of nodes every 20 m (per thread), each built once
  // from the water mask round it by a two-pass chamfer transform, then read with bilinear interpolation.
  const double C = 20; const int T = 32, MG = 21, W = T + 1 + 2 * MG; const float FAR = 440;
  static thread_local std::unordered_map<long long, std::vector<float>> tiles; static thread_local int ver = -1;
  if (ver != regionVer) { tiles.clear(); ver = regionVer; }
  double gx = x / C, gz = z / C; long long ix = (long long)std::floor(gx), iz = (long long)std::floor(gz);
  long long tx = (long long)std::floor((double)ix / T), tz = (long long)std::floor((double)iz / T);
  long long key = (tx << 32) ^ (tz & 0xffffffffLL);
  auto it = tiles.find(key);
  if (it == tiles.end()) {
    std::vector<float> d((size_t)W * W, FAR); bool any = false;
    for (int b = 0; b < W; b++) for (int a = 0; a < W; a++) {
      double px = ((double)(tx * T + a - MG)) * C, pz = ((double)(tz * T + b - MG)) * C; double h; bool land, known; int src;
      if (Depth::surveyed(px, pz, lake, h, land, known, src) && !land) { d[(size_t)b * W + a] = 0; any = true; }
    }
    std::vector<float> out;
    if (any) {
      const float o = (float)C, g = (float)(C * 1.41421356);
      auto relax = [&](int a, int b, int a2, int b2, float w) { if (a2 < 0 || b2 < 0 || a2 >= W || b2 >= W) return; float v = d[(size_t)b2 * W + a2] + w; float& c = d[(size_t)b * W + a]; if (v < c) c = v; };
      for (int b = 0; b < W; b++) for (int a = 0; a < W; a++) { relax(a, b, a - 1, b, o); relax(a, b, a, b - 1, o); relax(a, b, a - 1, b - 1, g); relax(a, b, a + 1, b - 1, g); }
      for (int b = W - 1; b >= 0; b--) for (int a = W - 1; a >= 0; a--) { relax(a, b, a + 1, b, o); relax(a, b, a, b + 1, o); relax(a, b, a + 1, b + 1, g); relax(a, b, a - 1, b + 1, g); }
      out.resize((size_t)(T + 1) * (T + 1));
      for (int b = 0; b <= T; b++) for (int a = 0; a <= T; a++) out[(size_t)b * (T + 1) + a] = d[(size_t)(b + MG) * W + a + MG];
    }
    if (tiles.size() > 3000) tiles.clear();
    it = tiles.emplace(key, std::move(out)).first;
  }
  const std::vector<float>& F = it->second; if (F.empty()) return 1e9;   // no charted water within 400 m of this tile
  int a = (int)(ix - tx * T), b = (int)(iz - tz * T); double fx = gx - ix, fz = gz - iz;
  auto at = [&](int aa, int bb) { return (double)F[(size_t)bb * (T + 1) + aa]; };
  double dist = (at(a, b) * (1 - fx) + at(a + 1, b) * fx) * (1 - fz) + (at(a, b + 1) * (1 - fx) + at(a + 1, b + 1) * fx) * fz;
  if (dist >= 400) return 1e9;
  dist = std::max(0.0, dist - C * 0.5);   // the waterline lies about half a cell short of the first water node
  if (dist > 300) return 117.7 + (dist - 300);   // past 300 m the profile steepens to 1 in 1: real hillsides can stand above it there
  return 0.7 + 0.12 * dist + 0.0009 * dist * dist;   // 2 m at 10 m, 9 m at 50 m, 22 m at 100 m, 61 m at 200 m, 118 m at 300 m
}
static Elev elevationBase(double x, double z, const SignedDist& r) {
  if (AEQD) {
    if (r.sd < 0) return {landHeight(-r.sd, r.lake, x, z), r.sd, r.lake, SRC_WORLD_SEA};
    if (r.lake == 0) { double d = oceanDepth(x, z, r.sd); return {-d, r.sd, r.lake, gLastSrc}; }
    double d = lakeDepthAt(x, z, r.sd, r.lake); return {-d, r.sd, r.lake, gLastSrc};
  }
  double h; bool land, known; int src;
  if (Depth::surveyed(x, z, lakeName(r.lake), h, land, known, src)) {
    if (!land) return {std::min(-0.05, h), std::max(r.sd, 1.0), r.lake, src};
    if (r.sd > -2) {   // charted land the coastline doesn't have: a breakwater/pier (drawn as a wall by the renderer) or waterfront fill
      if (Depth::thinLand(x, z)) { Elev e{-std::max(1.5, std::min(4.0, depthFrom(std::max(r.sd, 20.0), r.lake))), std::max(r.sd, 1.0), r.lake, src}; e.structure = true; return e; }
      return {2.6 + 0.4 * vnoise(x / 90, z / 90), -1.0, r.lake, src};   // filled waterfront: low, flat, ends in a seawall
    }
    double hh = known ? h : landHeight(std::max(25.0, -r.sd), r.lake, x, z);
    if (known && h > 14) {   // a surveyed height far above the elevation model is measured from another lake's level
      double g;              // (round Oneida Lake the Lake Ontario grid stands the land 38 m too high): take the model's
      if (TW::ground(x, z, g, nullptr) && h - g > 12) { double w = clampd((h - g - 12) / 18, 0, 1); hh = h * (1 - w) + landHeight(std::max(25.0, -r.sd), r.lake, x, z) * w; }
    }
    if (hh > 3.0) hh = std::min(hh, shoreCap(x, z, lakeName(r.lake)));   // (no limit on r.sd: the charted water can run a kilometre past the coarse coastline)
    return {std::max(0.6, hh), std::min(r.sd, -1.0), r.lake, src};
  }
  if (r.sd >= 0) return {-depthFrom(r.sd, r.lake), r.sd, r.lake, 0};
  double lh = landHeight(-r.sd, r.lake, x, z);
  if (lh > 3.0 && r.sd > -2500 && Depth::ready()) lh = std::max(0.6, std::min(lh, shoreCap(x, z, lakeName(r.lake))));
  return {lh, r.sd, r.lake, 0};
}
DepthInfo depthAt(double x, double z) {
  SignedDist r = signedDist(x, z);
  if (r.sd > -2 && structureAt(x, z)) return {-1.0, -1.0, r.lake, 1};   // you can't sail through a breakwater or a pier
  if (AEQD) {
    if (r.sd < 0) return {-1.0, r.sd, r.lake, SRC_WORLD_SEA};
    if (r.lake == 0) { double d = oceanDepth(x, z, r.sd); return {d, r.sd, r.lake, gLastSrc}; }
    double d = lakeDepthAt(x, z, r.sd, r.lake); return {d, r.sd, r.lake, gLastSrc};
  }
  double h; bool land, known; int src;
  if (Depth::surveyed(x, z, lakeName(r.lake), h, land, known, src))
    return {land ? -1.0 : std::max(0.05, -h), land ? std::min(r.sd, -1.0) : std::max(r.sd, 1.0), r.lake, src};
  return {r.sd > 0 ? depthFrom(r.sd, r.lake) : -1.0, r.sd, r.lake, 0};
}
double coarseElevation(double x, double z) {
  double c = coarseSD(x, z); int lk = gridNearest(LAKEG, x, z);
  if (c >= 0) return AEQD ? (lk == 0 ? -oceanDepth(x, z, c) : -lakeDepthAt(x, z, c, lk)) : -depthFrom(c, lk);
  return landHeight(-c, lk, x, z);
}
double fetch(double x, double z, double dx, double dz, double maxD) {
  // The coastline is coarser than the charts (at the head of Cayuga Lake it puts 500 m of charted water ashore), so
  // near any shore the charted depth decides what is water; out in the open the coastline distance sets the stride.
  double t = 0;
  for (int k = 0; k < 500 && t < maxD; k++) {
    double px = x + dx * t, pz = z + dz * t, c = coarseSD(px, pz);
    if (c > 1500) { t += std::max(80.0, (c - 1400) * 0.9); continue; }
    if (c < -1500 || depthAt(px, pz).depth < 0.05) return t;
    t += 60;
  }
  return std::min(t, maxD);
}
int lakeAt(double x, double z) { return signedDist(x, z).lake; }
static V2 legacyXZ(double lat, double lon) { return {(lon - lon0) * kx, -(lat - lat0) * kz}; }
V2 toXZ(double lat, double lon) {
  if (!AEQD) return legacyXZ(lat, lon);
  // azimuthal equidistant on the sphere, centred on the region: distances and bearings from the centre are exact
  double f = lat * D2R, dl = lon * D2R - cLon, sf = std::sin(f), cf = std::cos(f), cd = std::cos(dl);
  double cc = clampd(sinC0 * sf + cosC0 * cf * cd, -1, 1), c = std::acos(cc), k = c < 1e-9 ? 1 : c / std::sin(c);
  return {RE * k * cf * std::sin(dl), -RE * k * (cosC0 * sf - sinC0 * cf * cd)};
}
void toLL(double x, double z, double& lat, double& lon) {
  if (!AEQD) { lat = lat0 - z / kz; lon = lon0 + x / kx; return; }
  double y = -z, rho = std::hypot(x, y);
  if (rho < 1e-9) { lat = cLat * R2D; lon = cLon * R2D; return; }
  double c = rho / RE, sc = std::sin(c), cc = std::cos(c);
  lat = std::asin(clampd(cc * sinC0 + y * sc * cosC0 / rho, -1, 1)) * R2D;
  lon = (cLon + std::atan2(x * sc, rho * cosC0 * cc - y * sinC0 * sc)) * R2D;
  if (lon > 180) lon -= 360; if (lon < -180) lon += 360;
}
V2 findWater(double x, double z, double minDepth, double maxR) {
  for (double r = 0; r <= maxR; r += 20) {
    int n = r == 0 ? 1 : std::max(8, (int)std::lround(r / 15));
    for (int k = 0; k < n; k++) { double a = (double)k / n * 2 * PI; double px = x + std::cos(a) * r, pz = z + std::sin(a) * r; if (depthAt(px, pz).depth >= minDepth) return {px, pz}; }
  }
  return {x, z};
}
Grid grid() { return {NX, NZ, X0, Z0, CELL, SDF.data(), LAKEG.data()}; }
const char* srcName(int s) {
  if (s == SRC_WORLD_SEA) return "GSHHG shoreline + SRTM30_PLUS bathymetry, 4' grid (coarse)";
  if (s == SRC_WORLD_LAKE) return "estimated from lake size and published depths";
  static std::unordered_map<int, std::string> cache;
  if (W::gridSrcName(s)) return W::gridSrcName(s);
  auto it = cache.find(s); if (it == cache.end()) it = cache.emplace(s, Depth::sourceName(s)).first;
  return it->second.c_str();
}

// ======================= whole-world regions =======================
namespace W {
struct LakeInfo { std::string name; double area = 0, maxDepth = 20, depthL = 1000, bank = 4, rise = 50, riseDist = 6000; };
static bool loaded = false; static std::string dir;
static std::vector<LakeInfo> lakes;
struct TileIdx { uint32_t off, clen, rlen; };
static std::unordered_map<int, TileIdx> coastIdx; static std::string coast; static size_t coastBase = 0;
static int MW = 0, MH = 0, MT = 0; static std::vector<std::pair<uint32_t, uint32_t>> maskIdx; static std::string mask; static size_t maskBase = 0;
static std::unordered_map<int, std::vector<uint8_t>> maskTiles;
static std::vector<uint16_t> bathy; static int bnx = 0, bny = 0; static double blon0 = 0, blat0 = 0, bdlon = 1, bdlat = -1; static bool bathyTried = false;
template <typename T> static T rd(const std::string& b, size_t o) { T v; std::memcpy(&v, b.data() + o, sizeof(T)); return v; }
// measured regional depth grids (finest first): 'depth' grids store decimetres + 1 (0 = none),
// 'elev' grids store elevation + 32768 (0 = none); lake depths come from the lake's surface level
struct DGrid { std::string file; bool elev = false; int src = 0; double res = 1000, lat1 = 0, lon0 = 0, dlat = -1, dlon = 1; int nx = 0, ny = 0; bool centre = true; bool tried = false; std::vector<uint16_t> v; };
static std::vector<DGrid> dgrids; static std::unordered_map<std::string, double> lakeSurf; static std::unordered_map<int, std::string> gridSrc;
static const char* gridSrcName(int s) { auto it = gridSrc.find(s); return it == gridSrc.end() ? nullptr : it->second.c_str(); }
static bool gridDepth(double lat, double lon, const std::string& lake, double& depth, int& src, double& res) {
  bool ocean = lake.empty(); double surf = NAN;
  if (!ocean) { auto it = lakeSurf.find(lake); if (it != lakeSurf.end()) surf = it->second; }
  for (auto& g : dgrids) {
    double lat0 = g.lat1 + g.dlat * (g.ny - 1), lon1 = g.lon0 + g.dlon * (g.nx - 1);
    if (lat > g.lat1 || lat < lat0 || lon < g.lon0 || lon > lon1) continue;
    if (g.elev && !ocean && std::isnan(surf)) continue;
    if (!g.tried) {
      g.tried = true; int w, h, c;
      stbi_us* p = stbi_load_16((dir + "/" + g.file).c_str(), &w, &h, &c, 1);
      if (p) { if (w == g.nx && h == g.ny) g.v.assign(p, p + (size_t)w * h); stbi_image_free(p); }
    }
    if (g.v.empty()) continue;
    double fx = (lon - g.lon0) / g.dlon - (g.centre ? 0.5 : 0), fy = (g.lat1 - lat) / -g.dlat - (g.centre ? 0.5 : 0);
    fx = clampd(fx, 0, g.nx - 1.001); fy = clampd(fy, 0, g.ny - 1.001);
    int i = (int)fx, j = (int)fy; double tx = fx - i, ty = fy - j;
    double w[4] = {(1 - tx) * (1 - ty), tx * (1 - ty), (1 - tx) * ty, tx * ty}, sw = 0, sv = 0;
    uint16_t q[4] = {g.v[(size_t)j * g.nx + i], g.v[(size_t)j * g.nx + i + 1], g.v[(size_t)(j + 1) * g.nx + i], g.v[(size_t)(j + 1) * g.nx + i + 1]};
    for (int k = 0; k < 4; k++) {
      if (!q[k]) continue;
      double d = g.elev ? (ocean ? -(q[k] - 32768.0) : surf - (q[k] - 32768.0)) : (q[k] - 1) * 0.1;
      if (d < 0.3) continue;        // the grid calls it land here (coarser than the shoreline): leave it to the shore model
      sv += d * w[k]; sw += w[k];
    }
    if (sw < 0.2) continue;
    depth = sv / sw; src = g.src; res = g.res; return true;
  }
  return false;
}
static int tkey(int la, int lo) { return (la + 90) * 360 + (lo + 180); }
static int maskAt(double lat, double lon) {  // 0 ocean, 1 land, 2 lake
  if (!MW) return 0;
  int i = (int)std::floor((lon + 180) / 360 * MW), j = (int)std::floor((lat + 90) / 180 * MH);
  i = ((i % MW) + MW) % MW; j = std::max(0, std::min(MH - 1, j));
  int tx = i / MT, ty = j / MT, t = ty * (MW / MT) + tx;
  auto it = maskTiles.find(t);
  if (it == maskTiles.end()) {
    std::vector<uint8_t> v((size_t)MT * MT, 0);
    if (t < (int)maskIdx.size()) {
      int n = 0; char* p = stbi_zlib_decode_malloc(mask.data() + maskBase + maskIdx[t].first, (int)maskIdx[t].second, &n);
      if (p) { std::memcpy(v.data(), p, std::min((size_t)n, v.size())); free(p); }
    }
    it = maskTiles.emplace(t, std::move(v)).first;
  }
  return it->second[(size_t)(j - ty * MT) * MT + (i - tx * MT)];
}
static double bathyAt(double lat, double lon) {  // metres (positive down), -1 where there is no ocean data
  if (!bathyTried) {
    bathyTried = true; int w, h, c;
    stbi_us* p = stbi_load_16((dir + "/bathy.png").c_str(), &w, &h, &c, 1);
    if (p) { bathy.assign(p, p + (size_t)w * h); bnx = w; bny = h; stbi_image_free(p); }
  }
  if (bathy.empty()) return -1;
  double fx = (lon - blon0) / bdlon, fz = (lat - blat0) / bdlat;
  if (fx < 0) fx += 360 / bdlon; if (fx > bnx - 1) fx -= 360 / bdlon;
  fz = clampd(fz, 0, bny - 1.001); fx = clampd(fx, 0, bnx - 1.001);
  int i = (int)fx, j = (int)fz; double tx = fx - i, tz = fz - j; double v[4] = {0, 0, 0, 0}, w[4] = {(1 - tx) * (1 - tz), tx * (1 - tz), (1 - tx) * tz, tx * tz}, sw = 0, s = 0;
  uint16_t q[4] = {bathy[(size_t)j * bnx + i], bathy[(size_t)j * bnx + i + 1], bathy[(size_t)(j + 1) * bnx + i], bathy[(size_t)(j + 1) * bnx + i + 1]};
  for (int k = 0; k < 4; k++) if (q[k] != 65535) { v[k] = q[k]; s += v[k] * w[k]; sw += w[k]; }
  return sw > 1e-6 ? s / sw : -1;
}
static bool load(const std::string& d) {
  try {
    dir = d;
    json I = json::parse(readFile(d + "/index.json"));
    for (auto& l : I["lakes"]) { LakeInfo L; L.name = l["name"]; L.area = l.value("area", 0.0); L.maxDepth = l.value("maxDepth", 20.0); L.depthL = l.value("depthL", 1000.0); L.bank = l.value("bank", 4.0); L.rise = l.value("rise", 50.0); L.riseDist = l.value("riseDist", 6000.0); lakes.push_back(L); }
    auto& b = I["bathy"]; blon0 = b["lon0"]; blat0 = b["lat0"]; bdlon = b["dlon"]; bdlat = b["dlat"];
    if (I.contains("grids")) for (auto& j : I["grids"]) {
      DGrid g; g.file = j["file"]; g.elev = j.value("kind", std::string("depth")) == "elev"; g.src = j.value("src", 0); g.res = j.value("res", 1000.0);
      g.lat1 = j["lat1"]; g.lon0 = j["lon0"]; g.dlat = j["dlat"]; g.dlon = j["dlon"]; g.nx = j["nx"]; g.ny = j["ny"]; g.centre = j.value("centre", true);
      dgrids.push_back(g);
    }
    if (I.contains("lakeSurface")) for (auto& kv : I["lakeSurface"].items()) lakeSurf[kv.key()] = kv.value().get<double>();
    if (I.contains("srcNames")) for (auto& kv : I["srcNames"].items()) gridSrc[std::stoi(kv.key())] = kv.value().get<std::string>();
    for (auto& p : I["ports"]) {
      Port P; P.name = p["name"]; P.lake = p["lake"]; P.place = p["place"]; P.lat = p["lat"]; P.lon = p["lon"]; P.llat = p["llat"]; P.llon = p["llon"];
      P.out = p.value("out", 0.0) * D2R; P.world = true; P.desc = p.value("desc", std::string());
      P.x = P.z = P.lx = P.lz = 1e9; ports.push_back(P);
    }
    coast = readFile(d + "/coast.bin");
    if (coast.size() < 12 || coast.compare(0, 4, "LFXC") != 0) return false;
    uint32_t n = rd<uint32_t>(coast, 8); size_t o = 12;
    for (uint32_t k = 0; k < n; k++, o += 16) coastIdx[tkey(rd<int16_t>(coast, o), rd<int16_t>(coast, o + 2))] = {rd<uint32_t>(coast, o + 4), rd<uint32_t>(coast, o + 8), rd<uint32_t>(coast, o + 12)};
    coastBase = o;
    mask = readFile(d + "/mask.bin");
    if (mask.size() >= 16 && mask.compare(0, 4, "LFXM") == 0) {
      MW = (int)rd<uint32_t>(mask, 4); MH = (int)rd<uint32_t>(mask, 8); MT = (int)rd<uint32_t>(mask, 12);
      int nt = (MW / MT) * (MH / MT); size_t q = 16;
      for (int k = 0; k < nt; k++, q += 8) maskIdx.push_back({rd<uint32_t>(mask, q), rd<uint32_t>(mask, q + 4)});
      maskBase = q;
    }
    loaded = true;
  } catch (...) { loaded = false; }
  return loaded;
}
}  // namespace W

// The Great Lakes region is kept aside while a world region is active
struct RegionState {
  std::vector<Lake> lakes; std::vector<int16_t> SDF; std::vector<uint8_t> LAKEG, HFAR; int NX = 0, NZ = 0; double X0 = 0, Z0 = 0, CELL = 1000;
  std::vector<Seg> segs; std::unordered_map<long long, std::vector<int>> hash; double SIGN = 1, NEAR_T = 2600, NEAR_R = 2000;
  std::vector<NavAid> aids; std::vector<Hazard> hazards; std::vector<Sounding> soundings;
};
static RegionState legacy; static bool haveLegacy = false;
static std::vector<V2> legacyPortXZ;
static std::vector<double> legacyOut;
static void saveLegacy() {
  legacy.lakes = lakes; legacy.SDF = SDF; legacy.LAKEG = LAKEG; legacy.HFAR = HFAR; legacy.NX = NX; legacy.NZ = NZ; legacy.X0 = X0; legacy.Z0 = Z0; legacy.CELL = CELL;
  legacy.segs = segs; legacy.hash = hash; legacy.SIGN = SIGN; legacy.NEAR_T = NEAR_T; legacy.NEAR_R = NEAR_R; haveLegacy = true;
}
static void placePorts() {
  for (size_t i = 0; i < ports.size(); i++) {
    Port& p = ports[i];
    if (!AEQD && !p.world && i < legacyPortXZ.size() / 2) { p.x = legacyPortXZ[2 * i].x; p.z = legacyPortXZ[2 * i].z; p.lx = legacyPortXZ[2 * i + 1].x; p.lz = legacyPortXZ[2 * i + 1].z; continue; }
    V2 a = toXZ(p.lat, p.lon), b = toXZ(p.llat, p.llon); p.x = a.x; p.z = a.z; p.lx = b.x; p.lz = b.z;
  }
}
static void useLegacy() {
  if (!AEQD || !haveLegacy) return;
  AEQD = false;
  lakes = legacy.lakes; SDF = legacy.SDF; LAKEG = legacy.LAKEG; HFAR = legacy.HFAR; NX = legacy.NX; NZ = legacy.NZ; X0 = legacy.X0; Z0 = legacy.Z0; CELL = legacy.CELL;
  segs = legacy.segs; hash = legacy.hash; SIGN = legacy.SIGN; NEAR_T = legacy.NEAR_T; NEAR_R = legacy.NEAR_R;
  Depth::aids.swap(legacy.aids); Depth::hazards.swap(legacy.hazards); Depth::soundings.swap(legacy.soundings);
  placePorts(); regionVer++;
}
static double gcDist(double la1, double lo1, double la2, double lo2) {
  double a = std::sin((la2 - la1) * D2R / 2), b = std::sin((lo2 - lo1) * D2R / 2);
  return 2 * RE * std::asin(std::min(1.0, std::sqrt(a * a + std::cos(la1 * D2R) * std::cos(la2 * D2R) * b * b)));
}
// 1-D squared Euclidean distance transform (Felzenszwalb & Huttenlocher)
static void edt1(const std::vector<double>& f, std::vector<double>& d, int n, std::vector<int>& v, std::vector<double>& zz) {
  int k = 0; v[0] = 0; zz[0] = -1e30; zz[1] = 1e30;
  for (int q = 1; q < n; q++) {
    double s;
    while (true) { s = ((f[q] + (double)q * q) - (f[v[k]] + (double)v[k] * v[k])) / (2.0 * q - 2.0 * v[k]); if (s <= zz[k] && k > 0) k--; else break; }
    if (s <= zz[k]) { v[0] = q; zz[0] = -1e30; zz[1] = 1e30; k = 0; continue; }
    k++; v[k] = q; zz[k] = s; zz[k + 1] = 1e30;
  }
  k = 0; for (int q = 0; q < n; q++) { while (zz[k + 1] < q) k++; d[q] = (double)(q - v[k]) * (q - v[k]) + f[v[k]]; }
}
static void buildWorldRegion(double latc, double lonc, double R, const std::string& waterName) {
  if (!AEQD) {  // leaving the Great Lakes region: park its chart features
    legacy.aids.swap(Depth::aids); legacy.hazards.swap(Depth::hazards); legacy.soundings.swap(Depth::soundings);
    Depth::aids.clear(); Depth::hazards.clear(); Depth::soundings.clear();
  }
  AEQD = true; cLat = latc * D2R; cLon = lonc * D2R; sinC0 = std::sin(cLat); cosC0 = std::cos(cLat); regionR = R;
  CELL = std::max(500.0, std::ceil(2 * R / 1000 / 100) * 100); NX = NZ = (int)std::ceil(2 * R / CELL) + 1; X0 = Z0 = -R;
  NEAR_T = std::max(2600.0, CELL * 2.2); NEAR_R = NEAR_T + CELL;
  // water bodies: 0 = the sea; lakes as they turn up
  lakes.clear();
  Lake sea; sea.name = waterName.empty() ? "Open water" : waterName; sea.maxDepth = 40; sea.depthL = 3000; sea.bank = 3; sea.rise = 30; sea.riseDist = 5000; lakes.push_back(sea);
  std::unordered_map<uint32_t, int> lakeLocal; int smallLake = -1;
  auto localLake = [&](uint32_t wid) -> int {
    if (wid == 0 || wid >= W::lakes.size()) return 0;
    auto it = lakeLocal.find(wid); if (it != lakeLocal.end()) return it->second;
    const W::LakeInfo& I = W::lakes[wid]; int idx;
    bool small = I.name == "Lake" && I.area < 25;
    if ((small || lakes.size() >= 250) && smallLake >= 0) idx = smallLake;
    else {
      Lake L; L.name = small ? "Lake" : I.name; L.maxDepth = I.maxDepth; L.depthL = I.depthL; L.bank = I.bank; L.rise = I.rise; L.riseDist = I.riseDist;
      idx = (int)lakes.size(); lakes.push_back(L); if (small) smallLake = idx;
    }
    lakeLocal[wid] = idx; return idx;
  };
  // shoreline segments from the 1-degree tiles that cover the region
  segs.clear(); hash.clear();
  double dlat = R / 110574 + 0.6, latA = std::max(-89.9, latc - dlat), latB = std::min(89.9, latc + dlat);
  double cmin = std::max(0.02, std::cos(std::max(std::fabs(latA), std::fabs(latB)) * D2R)), dlon = std::min(180.0, R / (111320 * cmin) + 0.6);
  double lim = R * 1.05;
  for (int la = (int)std::floor(latA); la <= (int)std::floor(latB); la++)
    for (int lo = (int)std::floor(lonc - dlon); lo <= (int)std::floor(lonc + dlon); lo++) {
      int lw = ((lo + 180) % 360 + 360) % 360 - 180;
      auto it = W::coastIdx.find(W::tkey(la, lw)); if (it == W::coastIdx.end()) continue;
      int n = 0; char* raw = stbi_zlib_decode_malloc(W::coast.data() + W::coastBase + it->second.off, (int)it->second.clen, &n);
      if (!raw) continue;
      std::string b(raw, raw + n); free(raw);
      uint32_t np = W::rd<uint32_t>(b, 0); size_t o = 4;
      for (uint32_t k = 0; k < np && o + 9 <= b.size(); k++) {
        uint32_t wid = W::rd<uint32_t>(b, o + 1), cnt = W::rd<uint32_t>(b, o + 5); o += 9;
        int lk = localLake(wid); long long qx = 0, qy = 0; V2 prev{0, 0}; bool havePrev = false, prevIn = false; int chainFirst = -1;
        for (uint32_t m = 0; m < cnt && o + 8 <= b.size(); m++, o += 8) {
          qx += W::rd<int32_t>(b, o); qy += W::rd<int32_t>(b, o + 4);
          V2 p = toXZ(qy * 1e-6, qx * 1e-6);
          bool in = std::fabs(p.x) < lim && std::fabs(p.z) < lim;
          if (havePrev && in && prevIn) {
            int idx = (int)segs.size();
            if (chainFirst < 0) { chainFirst = idx; segs.push_back({prev.x, prev.z, p.x, p.z, lk, idx, idx}); }
            else { segs.push_back({prev.x, prev.z, p.x, p.z, lk, idx - 1, idx}); segs[idx - 1].next = idx; }
          } else chainFirst = -1;
          prev = p; prevIn = in; havePrev = true;
        }
      }
    }
  for (int idx = 0; idx < (int)segs.size(); idx++) {
    const Seg& sg = segs[idx];
    int minx = (int)std::floor(std::min(sg.ax, sg.bx) / BUCKET), maxx = (int)std::floor(std::max(sg.ax, sg.bx) / BUCKET);
    int minz = (int)std::floor(std::min(sg.az, sg.bz) / BUCKET), maxz = (int)std::floor(std::max(sg.az, sg.bz) / BUCKET);
    for (int i = minx; i <= maxx; i++) for (int j = minz; j <= maxz; j++) hash[key(i, j)].push_back(idx);
  }
  SIGN = -1;  // the world pack keeps water on the left of every shoreline (lon east, lat north); z points south
  // coarse grid: land/sea mask for the sign, distance to the nearest shoreline cell for the magnitude
  size_t N = (size_t)NX * NZ;
  std::vector<uint8_t> land(N, 0); std::vector<int> owner(N, -1);
  for (int j = 0; j < NZ; j++) for (int i = 0; i < NX; i++) { double la, lo; toLL(X0 + i * CELL, Z0 + j * CELL, la, lo); land[(size_t)j * NX + i] = W::maskAt(la, lo) == 1; }
  std::deque<int> q;
  for (int idx = 0; idx < (int)segs.size(); idx++) {
    const Seg& sg = segs[idx]; double L = std::hypot(sg.bx - sg.ax, sg.bz - sg.az); int ns = std::max(1, (int)(L / (CELL * 0.5)));
    for (int k = 0; k <= ns; k++) {
      double x = sg.ax + (sg.bx - sg.ax) * k / ns, z = sg.az + (sg.bz - sg.az) * k / ns;
      int i = (int)std::lround((x - X0) / CELL), j = (int)std::lround((z - Z0) / CELL); if (i < 0 || j < 0 || i >= NX || j >= NZ) continue;
      size_t c = (size_t)j * NX + i; if (owner[c] < 0) { owner[c] = sg.lake; q.push_back((int)c); }
    }
  }
  std::vector<double> f(std::max(NX, NZ)), d(std::max(NX, NZ)), zz(std::max(NX, NZ) + 1); std::vector<int> v(std::max(NX, NZ));
  std::vector<double> D2(N);
  for (size_t c = 0; c < N; c++) D2[c] = owner[c] >= 0 ? 0 : 1e12;
  for (int j = 0; j < NZ; j++) { for (int i = 0; i < NX; i++) f[i] = D2[(size_t)j * NX + i]; edt1(f, d, NX, v, zz); for (int i = 0; i < NX; i++) D2[(size_t)j * NX + i] = d[i]; }
  for (int i = 0; i < NX; i++) { for (int j = 0; j < NZ; j++) f[j] = D2[(size_t)j * NX + i]; edt1(f, d, NZ, v, zz); for (int j = 0; j < NZ; j++) D2[(size_t)j * NX + i] = d[j]; }
  SDF.assign(N, 0); HFAR.assign(N, 0); LAKEG.assign(N, 0);
  for (size_t c = 0; c < N; c++) {
    double dist = segs.empty() ? 32000 : std::min(32000.0, std::sqrt(D2[c]) * CELL);
    SDF[c] = (int16_t)std::lround(land[c] ? -std::max(dist, 1.0) : dist);
    if (land[c]) HFAR[c] = (uint8_t)clampd((15 + dist * 0.006) / 2, 2, 120);
  }
  // nearest water body for every cell (multi-source breadth-first fill from the shoreline)
  while (!q.empty()) {
    int c = q.front(); q.pop_front(); int i = c % NX, j = c / NX;
    const int di[4] = {1, -1, 0, 0}, dj[4] = {0, 0, 1, -1};
    for (int k = 0; k < 4; k++) { int ni = i + di[k], nj = j + dj[k]; if (ni < 0 || nj < 0 || ni >= NX || nj >= NZ) continue; size_t nc = (size_t)nj * NX + ni; if (owner[nc] < 0) { owner[nc] = owner[c]; q.push_back((int)nc); } }
  }
  for (size_t c = 0; c < N; c++) {
    int o = owner[c] < 0 ? 0 : owner[c];
    // open water far from any lake shore that the mask calls ocean belongs to the sea
    if (!land[c] && o != 0) { double la, lo; toLL(X0 + (c % NX) * CELL, Z0 + (c / NX) * CELL, la, lo); if (W::maskAt(la, lo) == 0) o = 0; }
    LAKEG[c] = (uint8_t)o;
  }
  placePorts(); regionVer++;
}
static double oceanDepth(double x, double z, double sd) {
  double gd = gridDepthBlend(x, z, sd, std::string());
  if (gd >= 0) return gd;
  gLastSrc = SRC_WORLD_SEA;
  double la, lo; toLL(x, z, la, lo);
  double g = W::bathyAt(la, lo);
  double shelf = 1.5 + 25 * (1 - std::exp(-sd / 1500)) + 0.0012 * sd;   // inshore slope, then a gentle continental shelf
  if (g < 0) return shelf;
  double w = clampd((sd - 4000) / 16000, 0, 1); w = w * w * (3 - 2 * w);
  return std::max(0.5, (1 - w) * std::min(shelf, std::max(g, 2.0)) + w * std::max(g, 2.0));
}
bool worldLoaded() { return W::loaded; }
int regionVersion() { return regionVer; }
bool worldRegion() { return AEQD; }
bool inRegion(double x, double z) { return x >= X0 && z >= Z0 && x <= X0 + (NX - 1) * CELL && z <= Z0 + (NZ - 1) * CELL; }
static bool coversLegacy(double lat, double lon) {
  if (!haveLegacy) return false;
  V2 p = legacyXZ(lat, lon);
  return p.x >= legacy.X0 + 2000 && p.z >= legacy.Z0 + 2000 && p.x <= legacy.X0 + (legacy.NX - 1) * legacy.CELL - 2000 && p.z <= legacy.Z0 + (legacy.NZ - 1) * legacy.CELL - 2000;
}
static bool ensureWorld(const std::vector<std::pair<double, double>>& ll, const std::string& waterName) {
  if (!W::loaded || ll.empty()) return false;
  double la0 = 90, la1 = -90, lo0 = 1e9, lo1 = -1e9; bool shift = false;
  for (auto& p : ll) if (p.second > 150) shift = true;
  for (auto& p : ll) { double lo = p.second; if (shift && lo < -150) lo += 360; la0 = std::min(la0, p.first); la1 = std::max(la1, p.first); lo0 = std::min(lo0, lo); lo1 = std::max(lo1, lo); }
  double clat = (la0 + la1) / 2, clon = (lo0 + lo1) / 2; if (clon > 180) clon -= 360;
  double far = 0; for (auto& p : ll) far = std::max(far, gcDist(clat, clon, p.first, p.second));
  double R = std::min(2600000.0, std::max(150000.0, far + std::max(120000.0, far * 0.2)));
  if (AEQD) {
    bool ok = regionR <= R * 2.5;
    for (auto& p : ll) if (gcDist(cLat * R2D, cLon * R2D, p.first, p.second) + 60000 > regionR) ok = false;
    if (ok) { if (!waterName.empty()) lakes[0].name = waterName; return false; }
  }
  buildWorldRegion(clat, clon, R, waterName);
  return true;
}
bool regionForLL(double lat, double lon, double radiusM, const std::string& waterName) {
  if (coversLegacy(lat, lon) && radiusM < 100000) { bool was = AEQD; useLegacy(); return was; }
  double dl = radiusM / 111000;
  return ensureWorld({{lat - dl, lon}, {lat + dl, lon}, {lat, lon}}, waterName);
}
bool regionFor(int port, const std::vector<std::pair<double, double>>* pts, const std::string& waterName) {
  if (port < 0 || port >= (int)ports.size()) return false;
  const Port& P = ports[port];
  std::vector<std::pair<double, double>> ll = {{P.lat, P.lon}, {P.llat, P.llon}};
  if (pts) ll.insert(ll.end(), pts->begin(), pts->end());
  if (!P.world) {
    bool all = true; for (auto& p : ll) if (!coversLegacy(p.first, p.second)) all = false;
    if (all || !W::loaded) { bool was = AEQD; useLegacy(); return was; }
  }
  return ensureWorld(ll, waterName.empty() ? P.lake : waterName);
}

bool load(const std::string& path) {
  json W = json::parse(readFile(path));
  lat0 = W["lat0"]; lon0 = W["lon0"]; kx = W["kx"]; kz = W["kz"];
  auto& g = W["grid"];
  X0 = g["x0"]; Z0 = g["z0"]; NX = g["nx"]; NZ = g["nz"]; CELL = g["cell"];
  auto raw = b64(g["b64"].get<std::string>());
  SDF.resize(raw.size() / 2);
  for (size_t i = 0; i < SDF.size(); i++) SDF[i] = (int16_t)(raw[2 * i] | (raw[2 * i + 1] << 8));
  LAKEG = b64(g["lake"].get<std::string>()); HFAR = b64(g["hfar"].get<std::string>());
  for (auto& l : W["lakes"]) {
    Lake L; L.name = l["name"]; L.maxDepth = l["maxDepth"]; L.depthL = l["depthL"]; L.bank = l["bank"]; L.rise = l["rise"]; L.riseDist = l["riseDist"];
    for (auto& ring : l["rings"]) { std::vector<V2> r; for (auto& p : ring) r.push_back({p[0].get<double>(), p[1].get<double>()}); L.rings.push_back(r); }
    lakes.push_back(L);
  }
  for (auto& p : W["ports"]) ports.push_back({p["name"], p["lake"], p["place"], p["x"], p["z"], p["lx"], p["lz"], p["out"]});
  for (size_t li = 0; li < lakes.size(); li++) for (auto& ring : lakes[li].rings) {
    int n = (int)ring.size(), base = (int)segs.size();
    for (int i = 0; i < n; i++) { V2 a = ring[i], b = ring[(i + 1) % n]; segs.push_back({a.x, a.z, b.x, b.z, (int)li, base + (i - 1 + n) % n, base + (i + 1) % n}); }
  }
  for (int idx = 0; idx < (int)segs.size(); idx++) {
    const Seg& s = segs[idx];
    int minx = (int)std::floor(std::min(s.ax, s.bx) / BUCKET), maxx = (int)std::floor(std::max(s.ax, s.bx) / BUCKET);
    int minz = (int)std::floor(std::min(s.az, s.bz) / BUCKET), maxz = (int)std::floor(std::max(s.az, s.bz) / BUCKET);
    for (int i = minx; i <= maxx; i++) for (int j = minz; j <= maxz; j++) hash[key(i, j)].push_back(idx);
  }
  for (int tries = 0; tries < 200; tries++) {
    int si = (tries * 37) % (int)segs.size(); const Seg& s = segs[si];
    double mx = (s.ax + s.bx) / 2, mz = (s.az + s.bz) / 2, dx = s.bx - s.ax, dz = s.bz - s.az, L = std::hypot(dx, dz); if (L == 0) L = 1;
    double px = mx - dz / L * 900, pz = mz + dx / L * 900, c = coarseSD(px, pz);
    if (std::fabs(c) > 300) { SIGN = sgn(segSide(si, px, pz)) == sgn(c) ? 1 : -1; break; }
  }
  legacyPortXZ.clear();
  for (auto& p : ports) { toLL(p.x, p.z, p.lat, p.lon); toLL(p.lx, p.lz, p.llat, p.llon); legacyPortXZ.push_back({p.x, p.z}); legacyPortXZ.push_back({p.lx, p.lz}); }
  saveLegacy();
  std::string dir = path.substr(0, path.find_last_of("/\\") == std::string::npos ? 0 : path.find_last_of("/\\") + 1) + "world";
  W::load(dir);
  return true;
}
}  // namespace Geo
}  // namespace lfx

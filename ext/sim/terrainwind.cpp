// Terrain- and obstacle-aware surface wind (see terrainwind.h).
//
// Physics used (each piece deliberately simple and cheap):
//  * Internal boundary layer after the roughness change at the shore (Elliott 1958; Panofsky & Dutton 1984):
//      delta(x) = 0.75 z0^0.2 x^0.8, with the larger of the two roughness lengths. Below delta the wind follows a
//      water log-profile matched to the upwind land profile at delta; both profiles share the wind at a blending
//      height zb (~300 m). Far offshore (x > ~15 km) the wind is the open-water wind.
//  * Lee wakes behind hills, bluffs, tree lines and buildings of height H: a deficit Dmax up to ~3H, recovering
//    with an e-folding of ~9H, so the wind is back to ~90% by ~25H (shelterbelt measurements, Heisler & DeWalle 1988;
//    escarpment/separation behaviour from Taylor & Lee 1984). Dmax grows with how steep the obstacle rises from the
//    shore: gentle slopes keep the flow attached (small deficit), steep bluffs and solid tree lines separate it.
//  * Blocking to either side bends the flow round points and through gaps; flow speeds up beside a point.
//  * A high windward shore slows the wind just in front of it (stagnation, ~4H upstream).
//  * Valleys: the flow is channelled along a deep, narrow valley when it blows within ~60 deg of its axis (the
//    Finger Lakes' "up the lake / down the lake" winds), and is sheltered and turbulent when it blows across it.
//  * Offshore winds near the shore are backed (land friction turns the surface wind further toward low pressure)
//    and veer as the boundary layer adjusts over the water; they are also gustier and shiftier.
#include <array>
#include <mutex>
#include "terrainwind.h"
#include "geo.h"
#include "json.hpp"
#include "stb_image.h"
#include <map>
#include <memory>
#include <unordered_map>

namespace lfx {
namespace TW {
using json = nlohmann::json;
static const double Z0W = 0.0002, ZB = 300, XMAX = 15000;

// ---------------- Copernicus DEM tiles (data/dem) ----------------
struct DemTile { int w = 0, h = 0; std::vector<uint16_t> H; std::vector<uint8_t> Z; bool ok = false; };
static std::map<int, std::unique_ptr<DemTile>> demTiles;
static std::map<int, std::string> demTags;
static bool demIndex = false;
static int dkey(int la, int lo) { return (la + 90) * 1000 + (lo + 180); }
static void loadIndex() {
  if (demIndex) return;
  demIndex = true;
  try { json j = json::parse(readFile(dataPath("dem/index.json"))); for (auto& t : j["tiles"]) demTags[dkey(t["lat"].get<int>(), t["lon"].get<int>())] = t["tag"].get<std::string>(); } catch (...) {}
}
static std::mutex demMtx;   // the terrain builder's thread asks for the ground while the sim asks for the wind
static DemTile* demTile(int la, int lo) {
  std::lock_guard<std::mutex> lock(demMtx);
  loadIndex();
  int k = dkey(la, lo);
  auto it = demTiles.find(k);
  if (it != demTiles.end()) return it->second->ok ? it->second.get() : nullptr;
  auto t = std::make_unique<DemTile>();
  auto tg = demTags.find(k);
  if (tg != demTags.end()) {
    int w, h, c, w2, h2, c2;
    stbi_us* p = stbi_load_16(dataPath("dem/" + tg->second + "_h.png").c_str(), &w, &h, &c, 1);
    stbi_uc* q = stbi_load(dataPath("dem/" + tg->second + "_z.png").c_str(), &w2, &h2, &c2, 1);
    if (p && q && w == w2 && h == h2) { t->w = w; t->h = h; t->H.assign(p, p + w * h); t->Z.assign(q, q + w * h); t->ok = true; }
    if (p) stbi_image_free(p);
    if (q) stbi_image_free(q);
  }
  DemTile* r = t->ok ? t.get() : nullptr;
  demTiles[k] = std::move(t);
  return r;
}
// absolute surface height (m above the geoid) and roughness at lat/lon; false if no DEM there
static bool demSample(double lat, double lon, double& H, double& z0) {
  int la = (int)std::floor(lat), lo = (int)std::floor(lon);
  DemTile* t = demTile(la, lo);
  if (!t) return false;
  double fx = (lon - lo) * t->w - 0.5, fz = (la + 1 - lat) * t->h - 0.5;
  fx = clampd(fx, 0, t->w - 1.001); fz = clampd(fz, 0, t->h - 1.001);
  int i = (int)fx, j = (int)fz; double tx = fx - i, tz = fz - j;
  const uint16_t* a = &t->H[j * t->w + i];
  double A = a[0], B = a[1], C = a[t->w], D = a[t->w + 1];
  if (A == 0 || B == 0 || C == 0 || D == 0) return false;   // blanked: far from any water
  H = ((A * (1 - tx) + B * tx) * (1 - tz) + (C * (1 - tx) + D * tx) * tz) / 2.0 - 100;
  int zi = (int)std::lround(fx), zj = (int)std::lround(fz);
  z0 = Z0W * std::pow(1e4, t->Z[zj * t->w + zi] / 255.0);
  return true;
}

// ---------------- the ground itself, for the land you see ----------------
// The DEM is a surface model: over woods it follows the tree tops. Its roughness channel says where the canopy is
// (small-scale relief of a metre or more), and up to 10 m of canopy is taken off, so the game's own trees stand
// on the ground rather than on a plateau of tree tops.
static bool demGroundAbs(double lat, double lon, double& H, double* canopy = nullptr, double* towers = nullptr) {
  int la = (int)std::floor(lat), lo = (int)std::floor(lon);
  static thread_local DemTile* lt = nullptr; static thread_local int lk = -1;
  if (lk != dkey(la, lo)) { lt = demTile(la, lo); lk = dkey(la, lo); }
  DemTile* t = lt; if (!t) return false;
  double fx = (lon - lo) * t->w - 0.5, fz = (la + 1 - lat) * t->h - 0.5;
  fx = clampd(fx, 0, t->w - 1.001); fz = clampd(fz, 0, t->h - 1.001);
  int i = (int)fx, j = (int)fz; double tx = fx - i, tz = fz - j, w[4] = {(1 - tx) * (1 - tz), tx * (1 - tz), (1 - tx) * tz, tx * tz};
  size_t k[4] = {(size_t)j * t->w + i, (size_t)j * t->w + i + 1, (size_t)(j + 1) * t->w + i, (size_t)(j + 1) * t->w + i + 1};
  for (int q = 0; q < 4; q++) if (t->H[k[q]] == 0) return false;   // blanked: far from any water
  if (!canopy) { H = 0; for (int q = 0; q < 4; q++) H += w[q] * (t->H[k[q]] / 2.0 - 100); return true; }
  static float CAN[256], TOW[256]; static std::once_flag once;
  std::call_once(once, [] { for (int v = 0; v < 256; v++) {
    double sd = Z0W * std::pow(1e4, v / 255.0) / 0.3, c = clampd((sd - 0.6) / 0.6, 0, 1), u = clampd((sd - 3.5) / 2.0, 0, 1);   // the z0 code holds 0.3 x the relief
    CAN[v] = (float)(10.0 * c * c * (3 - 2 * c)); TOW[v] = (float)(u * u * (3 - 2 * u)); } });
  H = 0; double cn = 0, tw = 0;
  for (int q = 0; q < 4; q++) { H += w[q] * (t->H[k[q]] / 2.0 - 100); cn += w[q] * CAN[t->Z[k[q]]]; tw += w[q] * TOW[t->Z[k[q]]]; }
  *canopy = cn; if (towers) *towers = tw;
  return true;
}
// level of the nearest water in DEM metres, from a grid of nodes 3 km apart (each: the lowest DEM surface found on
// the water round it), so land between two lakes at different heights leans from one level to the other
static bool demWaterLevel(double x, double z, double& wl) {
  const double C = 3000;
  static thread_local std::unordered_map<long long, float> nodes; static thread_local int ver = -12345;
  if (ver != Geo::regionVersion()) { nodes.clear(); ver = Geo::regionVersion(); }
  double gx = x / C, gz = z / C; long long ix = (long long)std::floor(gx), iz = (long long)std::floor(gz);
  double fx = gx - ix, fz = gz - iz, sw = 0, s = 0;
  for (int b = 0; b < 2; b++) for (int a = 0; a < 2; a++) {
    long long key = ((ix + a) << 32) ^ ((iz + b) & 0xffffffffLL);
    auto it = nodes.find(key);
    if (it == nodes.end()) {
      double px = (ix + a) * C, pz = (iz + b) * C, best = 1e9;
      for (double r = 0; r <= 9600 && best > 1e8; r = r == 0 ? 300 : r * 2) {
        int n = r == 0 ? 1 : std::max(16, (int)(2 * PI * r / 250));   // (close enough together not to step over a lake a kilometre wide)
        for (int q = 0; q < n; q++) {
          double qx = px + r * std::cos(q * 2 * PI / n), qz = pz + r * std::sin(q * 2 * PI / n);
          if (Geo::signedDist(qx, qz).sd < 60) continue;
          double la, lo, H; Geo::toLL(qx, qz, la, lo);
          if (demGroundAbs(la, lo, H)) best = std::min(best, H);
        }
      }
      it = nodes.emplace(key, best > 1e8 ? NAN : (float)best).first;
    }
    if (std::isnan(it->second)) continue;
    double w = (a ? fx : 1 - fx) * (b ? fz : 1 - fz); s += w * it->second; sw += w;
  }
  if (sw < 1e-6) return false;
  wl = s / sw; return true;
}
bool ground(double x, double z, double& h, double* cover) {
  static const bool off = std::getenv("LFX_NODEMLAND") != nullptr; if (off) return false;   // (to compare with the generated hills)
  double la, lo, H, wl, cn, tw; Geo::toLL(x, z, la, lo);
  if (!demGroundAbs(la, lo, H, &cn, &tw) || !demWaterLevel(x, z, wl)) return false;
  h = H - wl; h -= std::min(cn, 0.6 * std::max(h, 0.0));   // (a town's roofs are rough too: never take most of a low shore away)
  // A city centre: the model has measured the towers, not the streets. Where the relief inside a cell is several
  // metres and the land at large is flat (a mountainside is rough too, but it slopes), and inside the skylines listed
  // in landmarks.json, the ground is taken as the low end of what the model shows within 360 m: streets, parks, quays.
  const double ky = 110574, kxl = 111320 * std::cos(la * D2R);
  double u = 0;
  if (tw > 0.02) {
    double e0, e1, n0, n1;
    if (demGroundAbs(la, lo + 480 / kxl, e1) && demGroundAbs(la, lo - 480 / kxl, e0) && demGroundAbs(la + 480 / ky, lo, n1) && demGroundAbs(la - 480 / ky, lo, n0)) {
      double sl = std::hypot(e1 - e0, n1 - n0) / 960, f = 1 - clampd((sl - 0.07) / 0.08, 0, 1);
      u = tw * f * f * (3 - 2 * f);
    }
  }
  static std::vector<std::array<double, 3>> cities; static std::once_flag once;
  std::call_once(once, [] {
    try { json L = json::parse(readFile(dataPath("landmarks.json")));
      for (auto& l : L.value("landmarks", json::array())) if (l.value("type", "") == "skyline") cities.push_back({l.value("lat", 0.0), l.value("lon", 0.0), l.value("r", 1000.0)});
    } catch (...) {}
  });
  for (auto& c : cities) {
    if (std::fabs(la - c[0]) > 0.06) continue;
    double q = std::hypot((la - c[0]) * ky, (lo - c[1]) * kxl) / c[2];
    if (q >= 1.3) continue;
    double v = 1 - clampd((q - 0.8) / 0.5, 0, 1); u = std::max(u, v * v * (3 - 2 * v)); break;
  }
  if (u > 0.01) {
    double v[49], t; int n = 0;
    for (int b = -3; b <= 3; b++) for (int a = -3; a <= 3; a++) if (demGroundAbs(la + b * 120.0 / ky, lo + a * 120.0 / kxl, t)) v[n++] = t;
    if (n >= 8) { std::nth_element(v, v + n / 10, v + n); h = h * (1 - u) + std::min(h, std::max(v[n / 10] - wl, 1.0)) * u; }
  }
  if (cover) {
    // the tiles are blank more than about 10 km from the water each one knows of, and that edge can cut across land
    // near another tile's lake: how far it is to the nearest blank (up to 800 m) lets the caller fade to its own hills
    const double R = 800; double m = R;
    const double dx[4] = {1, -1, 0, 0}, dz[4] = {0, 0, 1, -1};
    for (int q = 0; q < 4; q++) {
      double a, b, t; Geo::toLL(x + dx[q] * R, z + dz[q] * R, a, b);
      if (demGroundAbs(a, b, t)) continue;
      double lo_ = 0, hi_ = R;
      for (int it = 0; it < 6; it++) { double mid = (lo_ + hi_) / 2; Geo::toLL(x + dx[q] * mid, z + dz[q] * mid, a, b); if (demGroundAbs(a, b, t)) lo_ = mid; else hi_ = mid; }
      m = std::min(m, lo_);
    }
    double c = m / R; *cover = c * c * (3 - 2 * c);
  }
  return true;
}

// towns where we have no DEM (the DEM already contains the buildings)
struct Town { double x, z, r, h; };
static std::vector<Town> towns; static bool townsLoaded = false; static int townsRegion = -999;
static void loadTowns() {
  if (townsLoaded && townsRegion == Geo::regionVersion()) return;
  townsLoaded = true; townsRegion = Geo::regionVersion(); towns.clear();
  try {
    json L = json::parse(readFile(dataPath("landmarks.json")));
    for (auto& l : L.value("landmarks", json::array())) {
      if (l.value("type", "") != "skyline") continue;
      V2 p = Geo::toXZ(l.value("lat", 0.0), l.value("lon", 0.0));
      towns.push_back({p.x, p.z, l.value("r", 1000.0), l.value("hmax", 60.0)});
    }
  } catch (...) {}
}

// ---------------- terrain raster blocks (80 m) ----------------
static const double RC = 80, BLK = 9600; static const int NB = 120;
struct Smp { float H; float z0; uint8_t land, dem; };
struct Block { std::vector<Smp> s; double wl = NAN; };   // wl: water level (DEM metres) of open water in the block
static std::unordered_map<long long, std::unique_ptr<Block>> blocks;
static int seenRegion = -12345;
static long long bkey(int bx, int bz) { return ((long long)(bx + 100000) << 32) | (unsigned)(bz + 100000); }
static void checkRegion() {
  int v = Geo::regionVersion();
  if (v != seenRegion) { seenRegion = v; reset(); }
}
static Block* block(int bx, int bz) {
  long long k = bkey(bx, bz);
  auto it = blocks.find(k);
  if (it != blocks.end()) return it->second.get();
  loadTowns();
  auto b = std::make_unique<Block>(); b->s.resize(NB * NB);
  std::vector<double> wls;
  for (int j = 0; j < NB; j++) for (int i = 0; i < NB; i++) {
    double x = bx * BLK + (i + 0.5) * RC, z = bz * BLK + (j + 0.5) * RC;
    SignedDist sd = Geo::signedDist(x, z);
    Smp& s = b->s[j * NB + i]; s.land = sd.sd < 0; s.dem = 0;
    double lat, lon; Geo::toLL(x, z, lat, lon);
    double H, z0;
    if (demSample(lat, lon, H, z0)) {
      s.dem = 1; s.H = (float)H; s.z0 = (float)(s.land ? std::max(0.01, z0) : Z0W);
      if (!s.land && sd.sd > 150) wls.push_back(H);
    } else if (s.land) {
      double h = std::max(0.0, Geo::elevation(x, z).h);
      double F = sd.sd < -30 ? clampd((Geo::fbm(x / 2500, z / 2500) - 0.42) * 3.5, 0, 1) : 0;   // the renderer's woods
      double zz = 0.03 + 0.8 * F, hh = h + 18 * F;
      for (auto& t : towns) { double d = std::hypot(x - t.x, z - t.z); if (d < t.r) { double f = 1 - d / t.r; zz = std::max(zz, 0.5 + 1.0 * f); hh = std::max(hh, h + t.h * 0.35 * f + 8); } }
      s.H = (float)hh; s.z0 = (float)zz;
    } else { s.H = 0; s.z0 = (float)Z0W; }
  }
  if (!wls.empty()) { std::nth_element(wls.begin(), wls.begin() + wls.size() / 2, wls.end()); b->wl = wls[wls.size() / 2]; }
  Block* r = b.get(); blocks[k] = std::move(b);
  return r;
}
static Block* lastB = nullptr; static int lastBX = 1 << 30, lastBZ = 1 << 30;
static const Smp& smp(double x, double z, Block** bo = nullptr) {
  int bx = (int)std::floor(x / BLK), bz = (int)std::floor(z / BLK);
  if (bx != lastBX || bz != lastBZ || !lastB) { lastB = block(bx, bz); lastBX = bx; lastBZ = bz; }
  if (bo) *bo = lastB;
  int i = clampd(std::floor((x - bx * BLK) / RC), 0, NB - 1), j = clampd(std::floor((z - bz * BLK) / RC), 0, NB - 1);
  return lastB->s[j * NB + i];
}
// height of a sample above the water level wl (NaN wl: the sample's own relative height)
static inline double rel(const Smp& s, double wl) {
  if (!s.land) return 0;
  if (s.dem) return std::isnan(wl) ? 0 : std::max(0.0, s.H - wl);
  return s.H;
}
static double waterLevel(double x, double z) {
  Block* b; smp(x, z, &b);
  if (!std::isnan(b->wl)) return b->wl;
  // no open water with DEM in this block: look in the neighbours
  int bx = (int)std::floor(x / BLK), bz = (int)std::floor(z / BLK);
  for (int r = 1; r <= 2; r++) for (int dj = -r; dj <= r; dj++) for (int di = -r; di <= r; di++) {
    Block* n = block(bx + di, bz + dj); if (!std::isnan(n->wl)) { lastB = nullptr; return n->wl; }
  }
  lastB = nullptr;
  return NAN;
}

// ---------------- per-cell ingredients ----------------
struct CellS { float xw, z0L, D, defl, spdMul; uint8_t valid; };
struct CellC { float ax, az, c, sv; };   // valley axis as a doubled-angle unit vector, channelling and cross-valley shelter
static CellS evalCell(double x, double z, double fromDeg, double wl) {
  CellS r{(float)1e9, (float)Z0W, 0, 0, 1, 1};
  double th = fromDeg * D2R, ux = std::sin(th), uz = -std::cos(th);   // unit vector pointing upwind
  // 1. fetch: march upwind to the first land
  double s = 40, s0 = -1;
  while (s < XMAX) {
    double px = x + ux * s, pz = z + uz * s;
    if (smp(px, pz).land) { s0 = s; break; }
    double cs = Geo::coarseSD(px, pz);
    s += std::max(RC, cs * 0.7 - 400);
  }
  if (s0 >= 0) {
    // step back to find the shore within the last coarse step
    double a = std::max(40.0, s0 - 2000);
    for (double q = a; q <= s0; q += RC) if (smp(x + ux * q, z + uz * q).land) { s0 = q; break; }
    r.xw = (float)s0;
    // 2. the land profile upwind: roughness of the first 1.5 km and lee wakes of everything within ~4 km
    double lz = 0, lw = 0, D = 0;
    for (double q = s0; q < s0 + 4000; q += RC) {
      const Smp& m = smp(x + ux * q, z + uz * q);
      if (q < s0 + 1500) { double w = 1.0; lz += std::log(m.land ? m.z0 : Z0W) * w; lw += w; }
      if (!m.land) continue;
      double H = rel(m, wl);
      if (H < 3) continue;
      double slope = H / std::max(RC, q - s0 + 40);
      double Dmax = 0.15 + 0.45 * smooth(0.05, 0.3, slope);
      double xi = q / H, f = xi < 3 ? 1 : std::exp(-(xi - 3) / 9);
      D = std::max(D, Dmax * f);
    }
    r.z0L = (float)std::exp(lz / std::max(1.0, lw));
    r.D = (float)std::min(0.85, D);
  }
  // 3. blocking to either side (looking upwind): bends the flow toward the open side; speeds it up beside a point
  double Bl = 0, Br = 0;
  for (double a : {20.0, 40.0, 60.0}) for (double d : {500.0, 1200.0, 2500.0}) {
    double w = 1 / (1 + d / 800);
    double tl = (fromDeg - a) * D2R, tr = (fromDeg + a) * D2R;
    const Smp& L = smp(x + std::sin(tl) * d, z - std::cos(tl) * d); if (L.land) Bl += std::max(10.0, rel(L, wl)) * w;
    const Smp& R = smp(x + std::sin(tr) * d, z - std::cos(tr) * d); if (R.land) Br += std::max(10.0, rel(R, wl)) * w;
  }
  double asym = (Bl - Br) / (Bl + Br + 80);
  r.defl = (float)(15 * asym);
  double su = 1 + 0.10 * std::fabs(asym) * (1 - r.D);
  // 4. a high shore just downwind slows the wind in front of it
  double dec = 1;
  for (double d = RC; d <= 800; d += RC) {
    const Smp& m = smp(x - ux * d, z - uz * d);
    if (!m.land) continue;
    double H = rel(m, wl);
    if (H > 5 && d < 4 * H) dec = std::min(dec, 1 - 0.2 * (1 - d / (4 * H)));
  }
  r.spdMul = (float)(su * dec);
  return r;
}
static CellC evalChannel(double x, double z, double wl) {
  CellC r{1, 0, 0, 0};
  double best = -1, bphi = 0;
  auto run = [&](double dx, double dz, double maxD) {
    for (double d = RC; d < maxD; d += RC * 1.5) { const Smp& m = smp(x + dx * d, z + dz * d); if (m.land && rel(m, wl) > 30) return d; }
    return maxD;
  };
  // the axis of the water body we are on: the direction with the longest open water both ways
  auto wrun = [&](double dx, double dz, double maxD) {
    for (double d = RC; d < maxD; d += RC * 1.5) if (smp(x + dx * d, z + dz * d).land) return d;
    return maxD;
  };
  double Ls[24];
  for (int k = 0; k < 24; k++) {
    double ph = k * 7.5 * D2R, dx = std::sin(ph), dz = -std::cos(ph);
    Ls[k] = wrun(dx, dz, 15000) + wrun(-dx, -dz, 15000);
    best = std::max(best, Ls[k]);
  }
  {  // length-weighted mean axis (doubled angles): steadier than the single longest chord
    double ax = 0, az = 0;
    for (int k = 0; k < 24; k++) { double w = std::pow(Ls[k] / best, 6); ax += w * std::cos(2 * k * 7.5 * D2R); az += w * std::sin(2 * k * 7.5 * D2R); }
    bphi = 0.5 * std::atan2(az, ax);
  }
  (void)run;
  double nx = std::cos(bphi), nz = std::sin(bphi);   // perpendicular to the axis
  auto side = [&](double sx, double sz, double& w, double& ridge) {
    w = 5000; ridge = 0;
    for (double d = RC; d < 5000; d += RC * 1.5) {
      const Smp& m = smp(x + sx * d, z + sz * d);
      double H = rel(m, wl);
      if (m.land && H > 30 && w >= 5000) w = d;
      ridge = std::max(ridge, H);
    }
  };
  double wL, rL, wR, rR; side(nx, nz, wL, rL); side(-nx, -nz, wR, rR);
  double W = wL + wR, Hv = std::min(rL, rR), el = best / std::max(500.0, W);
  r.c = (float)(smooth(60, 200, Hv) * (1 - smooth(3000, 9000, W)) * smooth(1.5, 4, el));
  r.sv = (float)smooth(0.03, 0.12, Hv / std::max(500.0, W));
  r.ax = (float)std::cos(2 * bphi); r.az = (float)std::sin(2 * bphi);
  return r;
}

// ---------------- tiles ----------------
static const double TS = 2400, TC = 80; static const int NT = 30, NCH = 10;   // channel layer on a 240 m grid
struct Tile {
  double wl = NAN; bool open = false;   // open: far from any land - nothing to model
  std::vector<uint8_t> water;          // per cell: centre is water
  std::vector<CellC> ch;               // (NCH+1)^2
  std::unique_ptr<std::vector<CellS>> sec[36];
};
static std::unordered_map<long long, std::unique_ptr<Tile>> tiles;
void reset() { tiles.clear(); blocks.clear(); lastB = nullptr; lastBX = lastBZ = 1 << 30; }
int cachedTiles() { return (int)tiles.size(); }
static Tile* tile(int tx, int tz) {
  long long k = bkey(tx, tz);
  auto it = tiles.find(k);
  if (it != tiles.end()) return it->second.get();
  auto t = std::make_unique<Tile>();
  double cx = (tx + 0.5) * TS, cz = (tz + 0.5) * TS;
  t->open = Geo::coarseSD(cx, cz) > XMAX + TS + 4000;
  if (!t->open) {
    t->wl = waterLevel(cx, cz);
    t->water.resize(NT * NT);
    for (int j = 0; j < NT; j++) for (int i = 0; i < NT; i++) t->water[j * NT + i] = !smp(tx * TS + (i + 0.5) * TC, tz * TS + (j + 0.5) * TC).land;
    t->ch.resize((NCH + 1) * (NCH + 1));
    for (int j = 0; j <= NCH; j++) for (int i = 0; i <= NCH; i++) t->ch[j * (NCH + 1) + i] = evalChannel(tx * TS + i * TS / NCH, tz * TS + j * TS / NCH, t->wl);
  }
  Tile* r = t.get(); tiles[k] = std::move(t);
  return r;
}
static const std::vector<CellS>& sector(Tile* t, int tx, int tz, int sc) {
  if (!t->sec[sc]) {
    auto v = std::make_unique<std::vector<CellS>>(NT * NT);
    for (int j = 0; j < NT; j++) for (int i = 0; i < NT; i++) {
      if (!t->water[j * NT + i]) { (*v)[j * NT + i].valid = 0; continue; }
      (*v)[j * NT + i] = evalCell(tx * TS + (i + 0.5) * TC, tz * TS + (j + 0.5) * TC, sc * 10.0, t->wl);
    }
    t->sec[sc] = std::move(v);
  }
  return *t->sec[sc];
}

// the open-water-relative wind from the stored ingredients
static double iblFactor(double x, double z0L) {
  if (x >= XMAX || z0L <= Z0W * 1.01) return 1;
  double zl = std::max(z0L, Z0W), d = 0.75 * std::pow(zl, 0.2) * std::pow(std::max(1.0, x), 0.8);
  double eqW = std::log(10 / Z0W) / std::log(ZB / Z0W);
  double u;
  if (d <= 10) u = std::log(10 / zl) / std::log(ZB / zl);   // still inside the land profile
  else { double h = std::min(d, ZB); u = std::log(h / zl) / std::log(ZB / zl) * std::log(10 / Z0W) / std::log(h / Z0W); }
  return clampd(u / eqW, 0.25, 1.0);
}
static Mod combine(const CellS& c, double st, double hemi) {
  Mod m;
  bool off = c.xw < XMAX;
  double xe = c.xw * (st > 0 ? 1 - 0.6 * st : 1 - 0.4 * st);   // stable air: the boundary layer recovers slowly
  double ibl = off ? iblFactor(xe, c.z0L) : 1;
  double De = clampd(c.D * (1 + 0.3 * st), 0, 0.85);
  double near = off ? 1 - smooth(0, 3000, c.xw) : 0;
  m.spd = ibl * (1 - De) * c.spdMul;
  m.ddir = c.defl - (off ? hemi * 12 * (1 - smooth(0, 2500, c.xw)) : 0);   // offshore wind backed near the shore
  m.gust = 1 + 1.4 * De + 0.6 * near;
  m.shift = 1 + 2.0 * De + 0.8 * near;
  m.fetch = off ? c.xw : 1e9; m.shelter = De;
  return m;
}
static void addChannel(Mod& m, const CellC& c, double fromDeg) {
  if (c.c < 0.01 && c.sv < 0.01) return;
  double phi = 0.5 * std::atan2(c.az, c.ax) * R2D;            // axis, deg (mod 180)
  double s = std::fmod(fromDeg - phi + 3600 + 90, 180.0) - 90; // signed angle from the nearest axis direction
  double as = std::fabs(s), cs = std::sin(s * D2R), cross = cs * cs;
  m.ddir += -s * c.c * (1 - smooth(45, 75, as));
  m.spd *= (1 + 0.08 * c.c * (1 - smooth(30, 70, as))) * (1 - 0.45 * c.sv * cross);
  m.gust *= 1 + 0.6 * c.sv * cross; m.shift *= 1 + 0.8 * c.sv * cross;
  m.channel = c.c;
}

Mod at(double x, double z, double fromDeg, double stability) {
  checkRegion();
  if (tiles.size() > 900) reset();   // bounded memory on long races
  double lat, lon; Geo::toLL(x, z, lat, lon);
  double hemi = lat >= 0 ? 1 : -1;
  int tx = (int)std::floor(x / TS), tz = (int)std::floor(z / TS);
  Tile* t = tile(tx, tz);
  Mod out;
  if (t->open) return out;
  double fd = wrap360(fromDeg), sf = fd / 10; int s0 = (int)std::floor(sf) % 36, s1 = (s0 + 1) % 36; double ws = sf - std::floor(sf);
  // bilinear over the cell centres (cells may sit in neighbouring tiles)
  double fx = x / TC - 0.5, fz = z / TC - 0.5; int gi = (int)std::floor(fx), gj = (int)std::floor(fz); double ax = fx - gi, az = fz - gj;
  double W = 0, spd = 0, dd = 0, gu = 0, sh = 0, fe = 1e18, shl = 0;
  for (int k = 0; k < 4; k++) {
    int ci = gi + (k & 1), cj = gj + (k >> 1);
    double w = ((k & 1) ? ax : 1 - ax) * ((k >> 1) ? az : 1 - az);
    if (w < 1e-6) continue;
    int ttx = (int)std::floor(ci * TC / TS), ttz = (int)std::floor(cj * TC / TS);
    Tile* tt = (ttx == tx && ttz == tz) ? t : tile(ttx, ttz);
    if (tt->open) { W += w; spd += w; gu += w; sh += w; continue; }
    int li = ci - ttx * NT, lj = cj - ttz * NT;
    const CellS& a = sector(tt, ttx, ttz, s0)[lj * NT + li];
    if (!a.valid) continue;
    const CellS& b = sector(tt, ttx, ttz, s1)[lj * NT + li];
    Mod ma = combine(a, stability, hemi), mb = combine(b, stability, hemi);
    W += w; spd += w * lerpd(ma.spd, mb.spd, ws); dd += w * lerpd(ma.ddir, mb.ddir, ws); gu += w * lerpd(ma.gust, mb.gust, ws); sh += w * lerpd(ma.shift, mb.shift, ws);
    fe = std::min(fe, lerpd(ma.fetch, mb.fetch, ws)); shl += w * lerpd(ma.shelter, mb.shelter, ws);
  }
  if (W < 1e-6) {   // on or right next to land: evaluate this point directly
    CellS a = evalCell(x, z, fd, t->wl);
    out = combine(a, stability, hemi);
  } else { out.spd = spd / W; out.ddir = dd / W; out.gust = gu / W; out.shift = sh / W; out.fetch = fe; out.shelter = shl / W; }
  // valley channelling (direction independent layer, 240 m grid)
  double cx = (x - tx * TS) / (TS / NCH), cz = (z - tz * TS) / (TS / NCH);
  int ci = clampd(std::floor(cx), 0, NCH - 1), cj = clampd(std::floor(cz), 0, NCH - 1); double bx = cx - ci, bz = cz - cj;
  auto& C = t->ch; auto at2 = [&](int i, int j) -> const CellC& { return C[j * (NCH + 1) + i]; };
  CellC c{0, 0, 0, 0};
  for (int k = 0; k < 4; k++) {
    const CellC& q = at2(ci + (k & 1), cj + (k >> 1)); double w = ((k & 1) ? bx : 1 - bx) * ((k >> 1) ? bz : 1 - bz);
    c.ax += (float)(w * q.ax * q.c); c.az += (float)(w * q.az * q.c); c.c += (float)(w * q.c); c.sv += (float)(w * q.sv);
  }
  if (c.c > 1e-4) { double l = std::hypot(c.ax, c.az); if (l > 1e-6) { c.ax /= (float)l; c.az /= (float)l; } } else { c.ax = 1; c.az = 0; }
  // in a valley the channelling replaces the side-blocking and shore-backing turns (same flow, not added twice)
  out.ddir *= 1 - 0.85 * clampd(c.c, 0, 1);
  addChannel(out, c, fd);
  out.spd = clampd(out.spd, 0.12, 1.3);
  return out;
}

std::string explain(double x, double z, double fromDeg) {
  checkRegion();
  int tx = (int)std::floor(x / TS), tz = (int)std::floor(z / TS); Tile* t = tile(tx, tz);
  CellS a = evalCell(x, z, fromDeg, t->wl); CellC c = evalChannel(x, z, t->wl);
  char b[400]; std::snprintf(b, sizeof b, "wl %.1f fetch %.0f z0L %.3f D %.2f defl %.1f spdMul %.2f | axis %.0f c %.2f sv %.2f | ibl %.2f",
    t->wl, a.xw, a.z0L, a.D, a.defl, a.spdMul, std::fmod(0.5 * std::atan2(c.az, c.ax) * R2D + 360, 180), c.c, c.sv, iblFactor(a.xw, a.z0L));
  return b;
}
double surfaceAt(double x, double z, bool* dem) {
  checkRegion();
  const Smp& s = smp(x, z);
  if (dem) *dem = s.dem;
  return rel(s, waterLevel(x, z));
}
double roughnessAt(double x, double z) { checkRegion(); return smp(x, z).z0; }
bool hasDEM(double x, double z) { checkRegion(); return smp(x, z).dem; }
}  // namespace TW
}  // namespace lfx

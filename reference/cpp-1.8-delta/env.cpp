#include "env.h"
#include "terrainwind.h"
#include "geo.h"
#include "../third_party/json.hpp"

namespace lfx {
namespace Env {
Conditions S;
uint8_t noise[NS * NS];
std::vector<WaveComp> comps;
double waveHs = 0.3, waveLp = 12, waveDir = 90;
static std::vector<V2> NIAG;
static double lastT = 0;   // last sim time seen by windAt (for currentAt without t)
static double stabilityMul(double x, double z, double t, double& gustMul);
static V2 synopticFlow(double x, double z, double t);
static double landBreeze(double t);
// live forecast timeline state
Timeline live;
static struct { bool on = false; Timeline tl; double idx0 = 0, refX = 0, refZ = 0, lastTick = -1e18, lastRebase = -1e18; V2 breezeRef{0, 0}; WxHour now; } TL;
static bool gBreezeOnly = false;   // evaluating the thermal breeze alone at the reference point
static void timelineTick(double t);

void init() {
  uint32_t seed = 1337;
  auto rnd = [&]() { seed = seed * 1664525u + 1013904223u; return seed / 4294967296.0; };
  for (int i = 0; i < NS * NS; i++) noise[i] = (uint8_t)std::floor(rnd() * 256);
  std::vector<float> tmp(NS * NS);
  for (int pass = 0; pass < 2; pass++) {
    for (int j = 0; j < NS; j++) for (int i = 0; i < NS; i++) {
      double s = 0; for (int dj = -1; dj <= 1; dj++) for (int di = -1; di <= 1; di++) s += noise[((j + dj + NS) % NS) * NS + (i + di + NS) % NS];
      tmp[j * NS + i] = (float)(s / 9);
    }
    float mn = 255, mx = 0; for (float v : tmp) { mn = std::min(mn, v); mx = std::max(mx, v); }
    for (int i = 0; i < NS * NS; i++) noise[i] = (uint8_t)std::lround((tmp[i] - mn) / (mx - mn) * 255);
  }
  const double pts[][2] = {{43.2760, -79.0640}, {43.2708, -79.0617}, {43.2667, -79.0575}, {43.2625, -79.0542}, {43.2567, -79.0533}, {43.2514, -79.0553}, {43.2447, -79.0575}, {43.2378, -79.0592}, {43.2322, -79.0592}, {43.2272, -79.0578}, {43.2225, -79.0556}, {43.218, -79.0544}, {43.2133, -79.0522}, {43.2083, -79.0511}, {43.2025, -79.0511}, {43.1964, -79.0514}, {43.1908, -79.0525}, {43.1858, -79.0514}, {43.1806, -79.0503}, {43.1756, -79.0492}, {43.1708, -79.0469}};
  NIAG.clear(); for (auto& p : pts) NIAG.push_back(Geo::toXZ(p[0], p[1]));
  setWaves(0.3, 12, 90);
}
double N(double u, double v) {
  u -= 0.5; v -= 0.5;
  int i = (int)std::floor(u), j = (int)std::floor(v); double fx = u - i, fz = v - j;
  int i0 = ((i % NS) + NS) % NS, j0 = ((j % NS) + NS) % NS, i1 = (i0 + 1) % NS, j1 = (j0 + 1) % NS;
  double a = noise[j0 * NS + i0], b = noise[j0 * NS + i1], c = noise[j1 * NS + i0], d = noise[j1 * NS + i1];
  return ((a * (1 - fx) + b * fx) * (1 - fz) + (c * (1 - fx) + d * fx) * fz) / 255;
}
// Puffs: a broad puff/lull field, distinct puffs with fairly sharp edges and small cat's-paws. The field drifts downwind
// at about the gradient speed; puffs are a little longer along the wind than across it, and they develop and die away
// (two puff layers cross-fade over a ~4 minute life cycle) instead of being frozen shapes that slide past.
double puffWeight(double t) { return 0.5 + 0.5 * std::sin(2 * PI * t / 240.0); }
double gustAt(double x, double z, double t) {
  double a = S.twd * D2R, wx = -std::sin(a), wz = std::cos(a), adv = S.tws * 0.85 * t;
  double px = x - wx * adv, pz = z - wz * adv;
  double al = (px * wx + pz * wz) / 1.2, ac = -px * wz + pz * wx;   // along / across the wind
  double g = N(al / GUST_SCALE + 31.7, ac / GUST_SCALE + 7.3);
  double w = puffWeight(t), k = GUST_SCALE * 0.7;
  double l = N(al / k + 101.3, ac / k + 55.1) * (1 - w) + N(al / k + 17.9, ac / k + 143.3) * w;
  double c = N(al / PUFF_SCALE + 211.9, ac / PUFF_SCALE + 17.7);
  return (g - 0.5) * 1.6 + 0.8 * smooth(0.6, 0.72, l) + (c - 0.5) * 0.8 - 0.16;
}
// ---------- wind field ----------
static inline V2 flowVec(double spd, double fromDeg) { double a = fromDeg * D2R; return {-std::sin(a) * spd, std::cos(a) * spd}; }
static inline double fromDir(V2 v) { return wrap360(std::atan2(-v.x, v.z) * R2D); }
static inline double angBlend(double a, double b, double f) { return a + wrapPi((b - a) * D2R) * R2D * f; }

// distance (m) the front line has travelled past (x,z): >0 behind the front, <0 ahead of it
static double frontDist(double x, double z, double t) {
  double a = S.frontFrom * D2R, tx = -std::sin(a), tz = std::cos(a);
  double s = (x - S.frontX) * tx + (z - S.frontZ) * tz;
  return S.frontSpeed * (t - S.frontT) - s;
}
int dayOfYearM(int m);
static bool isMonthName(const std::string& s) { static const char* M3[] = {"jan", "feb", "mar", "apr", "may", "jun", "jul", "aug", "sep", "oct", "nov", "dec"}; for (auto m : M3) if (s.rfind(m, 0) == 0) return true; return false; }
int monthOf(const std::string& season);
int dayOfYear(const std::string& season) {
  if (isMonthName(season)) return dayOfYearM(monthOf(season));
  if (season == "spring") return 135;
  if (season == "autumn" || season == "fall") return 275;
  if (season == "winter") return 340;
  return 196;
}
double clockHours(double t) { double h = std::fmod(S.tod + t / 3600.0, 24.0); return h < 0 ? h + 24 : h; }
double seaBreezeStrength(double t) {
  if (!S.seaBreeze) return 0;
  double h = clockHours(t);
  double heat = smooth(10.5, 14.5, h) * (1 - smooth(18.0, 20.5, h));
  double season = 0.15 + 0.85 * std::exp(-std::pow((S.dayOfYear - 180) / 70.0, 2));
  if (S.climate) {  // the breeze is driven by how much warmer the land gets than the water: strongest over cold spring/early-summer water
    season = clampd((S.airHi - S.waterT - 1) / 9, 0, 1) * (1 - 0.7 * S.cloud);
    season = 0.1 + 0.9 * season;
  }
  return heat * season;
}
void scheduleFront(double t0, double etaSec, double x, double z, double fromDeg) {
  S.front = true; S.frontT = t0 + etaSec; S.frontX = x; S.frontZ = z; S.frontFrom = fromDeg;
}
double frontETA(double x, double z, double t) { if (!S.front) return 1e9; return -frontDist(x, z, t) / std::max(0.5, S.frontSpeed); }
double squallAt(double x, double z, double t) {
  if (!S.front) return 0;
  double d = frontDist(x, z, t);
  return S.squall * std::exp(-std::pow((d - 300) / 600, 2));
}

double rainProfile(double d, double W, double sq) { return clampd(sq * 1.5, 0, 1) * smooth(60, 450, d) * (1 - smooth(W * 0.55, W, d)); }
FrontInfo frontInfo(double x, double z, double t) {
  FrontInfo f; if (!S.front) return f;
  double a = S.frontFrom * D2R; f.on = true; f.nx = -std::sin(a); f.nz = std::cos(a); f.dist = frontDist(x, z, t);
  f.storm = S.frontRecover > 0; f.squall = S.squall; f.rainWidth = f.storm ? std::max(2500.0, S.frontRecover) : 7000;
  return f;
}
double rainAt(double x, double z, double t) { if (!S.front) return 0; FrontInfo f = frontInfo(x, z, t); return rainProfile(f.dist, f.rainWidth, f.squall); }

// how far the middle of this water body is from its shore (m): sets the reach and strength of its thermal breeze
static double lakeScale(double x, double z) {
  static std::vector<double> mx; static int ver = -12345;
  Geo::Grid G = Geo::grid();
  if (ver != Geo::regionVersion() || mx.empty()) {
    ver = Geo::regionVersion(); mx.assign(256, 0);
    for (int k = 0; k < G.NX * G.NZ; k++) if (G.SDF[k] > 0) mx[G.LAKE[k]] = std::max(mx[G.LAKE[k]], (double)G.SDF[k]);
  }
  int i = (int)clampd(std::lround((x - G.X0) / G.CELL), 0, G.NX - 1), j = (int)clampd(std::lround((z - G.Z0) / G.CELL), 0, G.NZ - 1);
  double m = mx[G.LAKE[j * G.NX + i]];
  return m > 0 ? m : 20000;
}
// the local speed factor of the mean wind (no puffs) relative to the gradient wind, for the renderer's water shading
void windFactorGrid(double cx, double cz, double cell, int n, float* out, double t) {
  for (int j = 0; j < n; j++) for (int i = 0; i < n; i++) {
    double x = cx + (i - (n - 1) * 0.5) * cell, z = cz + (j - (n - 1) * 0.5) * cell;
    out[j * n + i] = (float)(meanWindAt(x, z, t).tws / std::max(0.3, S.tws));
  }
}

struct Mean { double spd, dir, gustMul, shiftMul; };
static Mean meanWind(double x, double z, double t) {
  double bs = S.tws, bd = S.twd;   // the gradient wind: constant, or the live forecast's hourly wind
  if (TL.on) { if (std::fabs(t - TL.lastTick) > 20) timelineTick(t); WxHour w = TL.tl.at(TL.idx0 + t / 3600.0); bs = std::max(0.3, w.tws); bd = w.twd; }
  double spd = bs, dir = bd, gm = 1, sm = 1, breezeMul = 1;
  if (S.front && !gBreezeOnly) {
    double d = frontDist(x, z, t);
    if (d < 0) {
      double r = std::exp(d / 8000);
      dir = bd - S.frontBack * r; spd = bs * (1 - (1 - S.preFrontLight) * r); breezeMul = 1 - 0.7 * r;
    } else {
      double b = smooth(0, 1500, d), sq = S.squall * std::exp(-std::pow((d - 300) / 500, 2));
      dir = bd + S.frontVeer * b + 10 * sq; spd = bs * lerpd(1, S.postFrontSpeed, b) * (1 + 1.2 * sq);
      gm = lerpd(1, 0.6, b) + 1.5 * sq; sm = lerpd(1, 0.5, b); breezeMul = 1 - b;
      if (S.frontRecover > 0) {  // thunderstorm outflow: the gust front passes, then the old wind returns (a little lighter)
        double r = smooth(S.frontRecover, S.frontRecover * 3, d);
        dir = angBlend(dir, bd, r); spd = lerpd(spd, bs * 0.85, r); gm = lerpd(gm, 1.1, r); sm = lerpd(sm, 1, r); breezeMul = lerpd(breezeMul, 0.6, r);
      }
    }
  }
  if (S.synoptic) {  // moving highs and lows on long races
    V2 G = flowVec(spd, dir), P = synopticFlow(x, z, t); G.x += P.x; G.z += P.z;
    spd = std::max(0.5, std::hypot(G.x, G.z)); dir = fromDir(G);
  }
  double sb = seaBreezeStrength(t) * breezeMul;
  double lb = S.climate && S.seaBreeze ? landBreeze(t) * breezeMul : 0;
  if (lb > 0.01 && sb < 0.01) sb = -lb;   // night: a weak land breeze blows offshore
  if (std::fabs(sb) > 0.01) {
    // The thermal breeze from the real shoreline: onshore, perpendicular to the broad coast, reaching further out
    // over big water and pushing its front offshore through the afternoon, veering with Coriolis (clockwise in the
    // north) after mid-afternoon, and cancelled where an offshore gradient wind meets it (the calm convergence band).
    // Small lakes only make a weak breeze that reaches a short way out (Sills et al. 2011; Simpson 1994).
    double sd = Geo::coarseSD(x, z), Lmax = lakeScale(x, z);
    double R = clampd(0.45 * Lmax, 600, 1.5 * S.seaBreezeRange), size = 0.25 + 0.75 * smooth(1500, 15000, Lmax);
    if (sd > -3000 && sd < 4 * R) {
      // direction to open water at the breeze's own scale: the first moment of the shore distance on a circle round
      // us (a bay or harbour takes its breeze from the open water beyond, not from the nearest bank)
      const double Rr = clampd(0.6 * R, 400, 8000);
      double gx = 0, gz = 0;
      for (int k = 0; k < 16; k++) {
        double a = k * PI / 8, cx = std::sin(a), cz = -std::cos(a);
        double v = clampd(Geo::coarseSD(x + cx * Rr, z + cz * Rr), -1.5 * Rr, 1.5 * Rr);
        gx += v * cx; gz += v * cz;
      }
      gx /= 16 * 0.35 * Rr; gz /= 16 * 0.35 * Rr;
      double gl = std::hypot(gx, gz);
      if (gl > 1e-3) {
        double nx = gx / gl, nz = gz / gl;  // unit vector pointing offshore (towards deeper water)
        V2 G = flowVec(spd, dir);
        double offshore = G.x * nx + G.z * nz;  // >0: gradient blows offshore and fights the breeze
        double supp = offshore > 0 ? std::pow(clampd(1 - offshore / 8.0, 0, 1), 1.5) : clampd(1 - (-offshore) / 8, 0.25, 1);   // an offshore gradient above ~6-8 m/s keeps the breeze from forming (Biggs & Graves 1962 lake-breeze index; Laird et al. 2001)
        double h = clockHours(t), Rf = R * (0.8 + 2.2 * smooth(10.5, 15.5, h)) * (offshore > 0 ? 0.35 + 0.65 * supp : 1.0);   // the breeze front works offshore; an opposing gradient pins it near the shore
        double prox = std::exp(-std::max(0.0, sd - 0.2 * R) / R) * smooth(-2500, 800, sd) * std::min(1.0, gl) * (1 - smooth(0.85 * Rf, 1.15 * Rf, sd));
        double mag = S.seaBreezeMax * sb * supp * prox * size * (Lmax > 100000 ? 1.3 : 1.0);   // the open ocean drives a stronger sea breeze
        if (sb < 0) mag = 2.0 * sb * size * smooth(-2500, 800, sd) * std::min(1.0, gl) * std::exp(-std::max(0.0, sd - 1000) / std::min(2500.0, R));   // land breeze: shallow and close inshore
        double lat = S.latitude, hemi = lat >= 0 ? 1 : -1;
        double veer = sb > 0 ? hemi * clampd((h - 13) * 8, 0, 25) : 0;   // ~8 deg/h once established (Simpson 1994)
        double hb = std::atan2(-nx, nz) + veer * D2R;   // onshore flow direction, veered
        V2 W;
        if (sb > 0 && offshore > 0) {
          // An opposing (offshore) gradient: the breeze is a shallow layer of cool lake air under it. Inside the breeze
          // front it blows onshore and the gradient's offshore part rides over it (only its along-shore part mixes
          // down); outside the front the gradient wind blows; at the front itself the two meet in a calm, shifty band
          // that moves offshore through the afternoon (Simpson 1994, ch. 4; Sills et al. 2011).
          double Rfo = R * (0.3 + 1.0 * smooth(11.0, 16.5, h)) * (0.4 + 0.6 * supp);   // an opposed front stays much closer inshore
          double Bm = S.seaBreezeMax * sb * size * (0.45 + 0.55 * supp) * std::exp(-std::max(0.0, sd - 0.2 * R) / (1.5 * R)) * smooth(-2500, 800, sd) * std::min(1.0, gl) * (Lmax > 100000 ? 1.3 : 1.0);
          double win = (1 - smooth(Rfo - 500, Rfo + 500, sd)) * smooth(0.15, 0.4, supp * sb) * smooth(0.7, 1.3, Bm / std::max(0.1, offshore));   // inside the front; the breeze only wins where it beats the offshore flow
          V2 Gal{G.x - offshore * nx, G.z - offshore * nz};
          V2 Win{std::sin(hb) * Bm + 0.6 * Gal.x, -std::cos(hb) * Bm + 0.6 * Gal.z};
          W = {G.x + (Win.x - G.x) * win, G.z + (Win.z - G.z) * win};
          double band = std::exp(-std::pow((sd - Rfo) / 700, 2)) * smooth(0.15, 0.4, supp * sb) * smooth(0.5, 1.0, Bm / std::max(0.1, offshore));   // convergence calm at the front
          double sp = std::hypot(W.x, W.z) * (1 - 0.55 * band);
          spd = std::max(0.3, sp);
        } else {
          V2 B{std::sin(hb) * mag, -std::cos(hb) * mag};
          W = {G.x + B.x, G.z + B.z};
          spd = std::max({0.3, std::hypot(W.x, W.z), 0.35 * std::max(spd, std::fabs(mag))});
        }
        dir = fromDir(W);
      }
    }
  }
  if (gBreezeOnly) return {spd, dir, gm, sm};
  if (TL.on && (TL.breezeRef.x != 0 || TL.breezeRef.z != 0)) {
    // the forecast wind at the venue already holds the breeze the weather model resolved: keep only the breeze's
    // variation across the water (stronger inshore, the front and its calm band) about the reference point
    V2 W = flowVec(spd, dir); W.x -= TL.breezeRef.x; W.z -= TL.breezeRef.z;
    spd = std::max(0.3, std::hypot(W.x, W.z)); dir = fromDir(W);
  }
  if (S.climate) { double g2 = 1, f = stabilityMul(x, z, t, g2); if (!TL.on) spd *= f; gm *= g2; }   // a forecast's speed already includes stability; only the gust character is added
  if (S.terrainWind) {   // hills, trees, towns, shoreline and valleys (terrainwind.cpp)
    TW::Mod tm = TW::at(x, z, dir, S.climate ? stability(x, z, t) : 0);
    spd *= tm.spd; dir = wrap360(dir + tm.ddir); gm *= tm.gust; sm *= tm.shift;
  }
  return {spd, dir, gm, sm};
}
Wind meanWindAt(double x, double z, double t) { Mean m = meanWind(x, z, t); return {m.spd, m.dir, 0}; }
Wind windAt(double x, double z, double t) {
  lastT = t;
  Mean m = meanWind(x, z, t);
  double g = gustAt(x, z, t) * S.gustiness * m.gustMul;
  double persist = (N(x / SHIFT_SCALE + t * 0.0009 + 3.1, z / SHIFT_SCALE - t * 0.0006 + 9.4) - 0.5) * 2;
  double phase = N(x / 9000 + 50, z / 9000 + 70) * 2.5;
  double osc = std::sin(2 * PI * t / S.oscPeriod + phase) * S.oscAmp * S.shiftiness * m.shiftMul;
  double dir = m.dir + persist * 7 * S.shiftiness * m.shiftMul + osc + g * S.puffVeer;
  double spd = m.spd * std::max(0.35, 1 + 0.1 * persist + 0.65 * g);   // moderate gustiness: about 12% standard deviation, puffs to +40%
  return {std::max(0.3, spd), wrap360(dir), g};
}

// ---------- sky ----------
Sky sky(double h) {
  int doy = S.dayOfYear;
  double decl = 23.44 * std::sin(2 * PI * (284 + doy) / 365.0) * D2R, lat = S.latitude * D2R;
  bool dst = doy >= 70 && doy <= 308;
  double solar = h - (dst ? 1.0 : 0.0) - 2.0 / 15.0;  // ~77 W vs the 75 W zone meridian
  double H = (solar - 12) * 15 * D2R;
  double se = std::sin(lat) * std::sin(decl) + std::cos(lat) * std::cos(decl) * std::cos(H);
  double elev = std::asin(clampd(se, -1, 1)) * R2D;
  double az = std::atan2(std::sin(H), std::cos(H) * std::sin(lat) - std::tan(decl) * std::cos(lat)) * R2D + 180;
  struct K { double e; RGB top, hor, fog, sun; };
  static const K keys[] = {
      {-16, {0.01f, 0.015f, 0.04f}, {0.04f, 0.05f, 0.09f}, {0.03f, 0.04f, 0.07f}, {0, 0, 0}},
      {-8, {0.06f, 0.08f, 0.20f}, {0.25f, 0.22f, 0.35f}, {0.18f, 0.18f, 0.26f}, {0.4f, 0.3f, 0.4f}},
      {-2, {0.20f, 0.25f, 0.45f}, {0.92f, 0.58f, 0.40f}, {0.62f, 0.50f, 0.50f}, {1.0f, 0.5f, 0.3f}},
      {5, {0.28f, 0.45f, 0.70f}, {0.95f, 0.80f, 0.62f}, {0.89f, 0.79f, 0.69f}, {1.0f, 0.75f, 0.45f}},
      {20, {0.24f, 0.47f, 0.76f}, {0.81f, 0.87f, 0.91f}, {0.79f, 0.84f, 0.87f}, {1.0f, 0.96f, 0.88f}},
  };
  auto mix = [](RGB a, RGB b, double f) { return RGB{(float)(a.r + (b.r - a.r) * f), (float)(a.g + (b.g - a.g) * f), (float)(a.b + (b.b - a.b) * f)}; };
  Sky s; s.sunElev = elev; s.sunAz = wrap360(az);
  int n = sizeof(keys) / sizeof(keys[0]);
  if (elev <= keys[0].e) { s.skyTop = keys[0].top; s.skyHorizon = keys[0].hor; s.fog = keys[0].fog; s.sun = keys[0].sun; }
  else if (elev >= keys[n - 1].e) { s.skyTop = keys[n - 1].top; s.skyHorizon = keys[n - 1].hor; s.fog = keys[n - 1].fog; s.sun = keys[n - 1].sun; }
  else for (int i = 1; i < n; i++) if (elev <= keys[i].e) {
    double f = (elev - keys[i - 1].e) / (keys[i].e - keys[i - 1].e);
    s.skyTop = mix(keys[i - 1].top, keys[i].top, f); s.skyHorizon = mix(keys[i - 1].hor, keys[i].hor, f); s.fog = mix(keys[i - 1].fog, keys[i].fog, f); s.sun = mix(keys[i - 1].sun, keys[i].sun, f);
    break;
  }
  s.ambient = 0.04 + 0.96 * smooth(-12, 15, elev);
  s.sunIntensity = smooth(-2, 8, elev);
  s.night = elev < -6;
  return s;
}
bool isNight(double t) { return skyAt(t).night; }

double shoreFactor(double x, double z, double twd) {
  if (S.terrainWind) return 1;   // the terrain model in windAt() already includes the shore shadow
  double a = twd * D2R, ux = std::sin(a), uz = -std::cos(a), f = 1;
  for (double d : {120.0, 300.0, 700.0, 1400.0, 2500.0}) {
    double sd = Geo::coarseSD(x + ux * d, z + uz * d);
    bool land = sd < 0;
    if (std::fabs(sd) < 1200) land = Geo::signedDist(x + ux * d, z + uz * d).sd < 0;
    if (land) f = std::min(f, 1 - 0.5 * std::exp(-d / 500));   // wind shadow behind trees and hills recovers over a few hundred metres of water
  }
  return f;
}
Sea seaState(double U, double fetchM) {
  U = std::max(0.5, U); double F = std::max(200.0, fetchM);
  double hs = 0.0016 * U * std::sqrt(F / 9.81); hs = std::min(hs, 0.21 * U * U / 9.81);
  double tp = 0.286 * U / 9.81 * std::pow(9.81 * F / (U * U), 1.0 / 3); tp = std::min(tp, 8.13 * U / 9.81);
  hs = std::max(0.05, hs); tp = std::max(1.2, tp);
  return {hs, tp, 9.81 * tp * tp / (2 * PI)};
}
double waveRefX = 0, waveRefZ = 0;
static double waveDirCur = 0, waveSyncT = -1e18; static bool waveInit = false;
// The sea surface: 12 wind-sea components spread over wavelength (1.9 Lp .. Lp/7) and direction (wider for the short
// waves), amplitudes from a JONSWAP-shaped spectrum normalised so that 4*sqrt(m0) = Hs, random phases; plus 2 swell trains.
static void buildComps(bool keepPhase) {
  static const double OFF[12] = {-7, 9, -15, 3, 19, -12, 27, -24, 14, -34, 38, -5};                         // direction offset, deg
  static const double PH0[14] = {0.3, 4.1, 2.2, 5.7, 1.1, 3.6, 0.9, 5.0, 2.9, 4.6, 1.8, 3.3, 0.6, 2.5};
  std::vector<WaveComp> old = comps; comps.clear();
  // wavelengths from 1.9x the peak down to chop under a metre (geometric steps), whatever the size of the sea
  double R[12], E[12], sum = 0, q = std::pow(std::min(0.145, 0.8 / std::max(1.0, waveLp)) / 1.9, 1.0 / 11);
  for (int i = 0; i < 12; i++) R[i] = 1.9 * std::pow(q, i);
  for (int i = 0; i < 12; i++) {
    double f = 1 / std::sqrt(R[i]);                                    // frequency / peak frequency (deep water)
    double sg = f <= 1 ? 0.07 : 0.09, pk = std::pow(3.3, std::exp(-(f - 1) * (f - 1) / (2 * sg * sg)));
    double S = std::pow(f, -5) * std::exp(-1.25 * std::pow(f, -4)) * pk;
    double fl = 1 / std::sqrt(i > 0 ? std::sqrt(R[i] * R[i - 1]) : R[0] * 1.15), fh = 1 / std::sqrt(i < 11 ? std::sqrt(R[i] * R[i + 1]) : R[11] * 0.85);
    E[i] = S * (fh - fl); sum += E[i];
  }
  double m0 = (waveHs / 4) * (waveHs / 4), steep = 0;
  for (int i = 0; i < 12; i++) {
    double L = waveLp * R[i], kk = 2 * PI / L, w = std::sqrt(9.81 * kk), d = (waveDirCur + OFF[i]) * D2R, A = std::sqrt(2 * m0 * E[i] / sum);
    comps.push_back({std::sin(d), -std::cos(d), kk, w, A, 1.0, PH0[i]}); steep += kk * A;
  }
  double Q = clampd(0.85 / std::max(1e-6, steep), 0, 1);               // trochoidal sharpening, kept short of looping crests
  for (auto& c : comps) c.Q = Q;
  if (S.swellHs > 0.05) {  // long-period ocean swell, travelling away from where it came from
    static const double SW[2][3] = {{0, 1.0, 0.75}, {14, 1.25, 0.35}};
    int n = 12;
    for (auto& c : SW) {
      double L = 9.81 * S.swellTp * S.swellTp / (2 * PI) / c[1], kk = 2 * PI / L, w = std::sqrt(9.81 * kk), d = (S.swellFrom + 180 + c[0]) * D2R;
      comps.push_back({std::sin(d), -std::cos(d), kk, w, S.swellHs * 0.5 * c[2], 0.25, PH0[n++]});
    }
  }
  if (keepPhase) for (size_t i = 0; i < comps.size() && i < old.size(); i++) comps[i].ph = old[i].ph;
}
void setWaves(double hs, double lp, double dir) {
  waveHs = hs; waveLp = lp; waveDir = dir;
  if (!waveInit || comps.empty()) { waveDirCur = dir; waveInit = true; buildComps(false); return; }
  buildComps(true);
}
void waveSync(double t, double x, double z) {
  if (comps.empty()) return;
  double dt = t - waveSyncT; waveSyncT = t;
  if (dt < 0 || dt > 2) dt = 0;                                          // a new scene or a pause: just carry on from here
  double dd = wrapPi((waveDir - waveDirCur) * D2R) * R2D;               // the sea turns slowly toward a new wind direction
  if (std::fabs(dd) > 60) { waveDirCur = waveDir; buildComps(true); }
  else if (std::fabs(dd) > 0.01) { waveDirCur = wrap360(waveDirCur + clampd(dd, -0.4 * dt, 0.4 * dt)); buildComps(true); }
  double mx = x - waveRefX, mz = z - waveRefZ; if (mx * mx + mz * mz > 1e12) { mx = mz = 0; }
  waveRefX = x; waveRefZ = z;
  for (auto& c : comps) c.ph = std::fmod(c.ph + c.k * (c.dx * mx + c.dz * mz) - c.w * dt, 2 * PI);
}
double waveHeight(double x, double z, double) {
  double h = 0, rx = x - waveRefX, rz = z - waveRefZ; for (auto& c : comps) h += c.A * std::sin(c.k * (c.dx * rx + c.dz * rz) + c.ph); return h;
}
static V2 oceanCurrent(double x, double z, double t);
V2 currentAt(double x, double z) { return currentAt(x, z, lastT); }
V2 currentAt(double x, double z, double t) {
  V2 oc = oceanCurrent(x, z, t);
  if (oc.x != 0 || oc.z != 0) return oc;
  if (NIAG.empty()) return {0, 0};
  V2 m = NIAG[0];
  if (std::fabs(x - m.x) > 12000 || std::fabs(z - m.z) > 14000) return {0, 0};
  double best = 1e18, bt = 0; int bi = 0;
  for (size_t i = 0; i + 1 < NIAG.size(); i++) {
    V2 a = NIAG[i], b = NIAG[i + 1]; double dx = b.x - a.x, dz = b.z - a.z, L2 = dx * dx + dz * dz;
    double t = clampd(((x - a.x) * dx + (z - a.z) * dz) / L2, 0, 1);
    double px = a.x + t * dx - x, pz = a.z + t * dz - z, d2 = px * px + pz * pz;
    if (d2 < best) { best = d2; bi = (int)i; bt = t; }
  }
  V2 a = NIAG[bi], b = NIAG[bi + 1]; double dx = a.x - b.x, dz = a.z - b.z, L = std::hypot(dx, dz); dx /= L; dz /= L;
  double d = std::sqrt(best);
  if (bi == 0 && bt < 0.02) {
    V2 m0 = NIAG[0]; double s = (x - m0.x) * dx + (z - m0.z) * dz;
    if (s > 0) {
      double lat = std::fabs((x - m0.x) * -dz + (z - m0.z) * dx), width = 450 + s * 0.35;
      double sp = 0.9 * std::exp(-s / 3500) * std::max(0.0, 1 - std::pow(lat / width, 2));
      return {dx * sp, dz * sp};
    }
  }
  double sp = 1.0 * std::max(0.0, 1 - std::pow(d / 380, 2));
  return {dx * sp, dz * sp};
}

// =====================================================================================
// Climatology: data/climate.json (see tools/make_climate.py for the sources)
// =====================================================================================
std::vector<Region> regions;
Forecast forecast;
bool loadClimate(const std::string& path) {
  regions.clear();
  try {
    auto J = nlohmann::json::parse(readFile(path));
    for (auto& r : J["regions"]) {
      Region R; R.id = r["id"]; R.name = r["name"]; R.ocean = r.value("ocean", false);
      for (auto& l : r["lakes"]) R.lakes.push_back(l);
      R.lat0 = r["bbox"][0]; R.lat1 = r["bbox"][1]; R.lon0 = r["bbox"][2]; R.lon1 = r["bbox"][3];
      for (int m = 0; m < 12; m++) {
        R.spd[m] = r["spd"][m]; R.gust[m] = r["gust"][m]; R.water[m] = r["water"][m]; R.air[m] = r["air"][m];
        R.fog[m] = r["fog"][m]; R.storm[m] = r["storm"][m]; R.fronts[m] = r["fronts"][m]; R.gale[m] = r["gale"][m];
        for (int k = 0; k < 8; k++) R.dirs[m][k] = r["dirs"][m][k];
        if (r.contains("swell")) { R.hasSwell = true; for (int k = 0; k < 3; k++) R.swell[m][k] = r["swell"][m][k]; } else R.swell[m][0] = R.swell[m][1] = R.swell[m][2] = 0;
      }
      regions.push_back(R);
    }
  } catch (...) { return false; }
  return !regions.empty();
}
static bool ensureClimate() { if (regions.empty()) loadClimate(dataPath("climate.json")); return !regions.empty(); }
int regionFor(const std::string& lake, double lat, double lon) {
  if (!ensureClimate()) return -1;
  auto bboxD = [&](const Region& R) { double dl = std::max({R.lat0 - lat, 0.0, lat - R.lat1}), dn = std::max({R.lon0 - lon, 0.0, lon - R.lon1}) * std::cos(lat * D2R); return dl * dl + dn * dn; };
  // a water name only counts near the region (generic names like "Atlantic Ocean" or "Pacific Ocean" are shared worldwide)
  for (size_t i = 0; i < regions.size(); i++) for (auto& l : regions[i].lakes) if (!lake.empty() && (lake == l || lake.find(l) != std::string::npos || l.find(lake) != std::string::npos) && bboxD(regions[i]) < 4.0) return (int)i;
  int best = -1; double bd = 1e18;
  for (size_t i = 0; i < regions.size(); i++) {
    const Region& R = regions[i];
    double dl = std::max({R.lat0 - lat, 0.0, lat - R.lat1}), dn = std::max({R.lon0 - lon, 0.0, lon - R.lon1}) * std::cos(lat * D2R);
    double d = dl * dl + dn * dn;
    if (d < bd - 1e-12 || (d == 0 && bd == 0 && (R.lat1 - R.lat0) * (R.lon1 - R.lon0) < (regions[best].lat1 - regions[best].lat0) * (regions[best].lon1 - regions[best].lon0))) { bd = d; best = (int)i; }
  }
  return bd < 4.0 ? best : -1;   // within ~2 degrees
}
static const char* MON[] = {"jan", "feb", "mar", "apr", "may", "jun", "jul", "aug", "sep", "oct", "nov", "dec"};
static const char* MONL[] = {"January", "February", "March", "April", "May", "June", "July", "August", "September", "October", "November", "December"};
std::string monthName(int m) { return MONL[((m % 12) + 12) % 12]; }
int monthOf(const std::string& season) {
  std::string s = season; for (auto& c : s) c = (char)std::tolower((unsigned char)c);
  for (int m = 0; m < 12; m++) if (s.rfind(MON[m], 0) == 0) return m;
  if (s == "spring") return 4;
  if (s == "autumn" || s == "fall") return 9;
  if (s == "winter") return 11;
  return 6;
}
std::string foliage(const std::string& season) { int m = monthOf(season); return m >= 9 && m <= 10 ? "autumn" : m <= 4 || m == 11 ? "spring" : "summer"; }
int dayOfYearM(int m) { static const int mid[] = {15, 46, 74, 105, 135, 166, 196, 227, 258, 288, 319, 349}; return mid[((m % 12) + 12) % 12]; }

double airTemp(double t) {
  if (TL.on) return TL.tl.at(TL.idx0 + t / 3600.0).temp;
  double h = clockHours(t), f = 0.5 + 0.5 * std::cos(2 * PI * (h - 15) / 24);   // warmest mid-afternoon, coolest before dawn
  return S.airLo + (S.airHi - S.airLo) * f;
}
// Gulf Stream mean axis (core), lon -> lat; north wall is ~0.4 deg further north
static const double GSA[][2] = {{-75.3, 35.2}, {-74, 35.9}, {-72, 37.0}, {-70, 37.8}, {-68, 38.4}, {-66, 38.9}, {-64, 39.3}, {-62, 39.6}, {-60, 39.9}, {-55, 40.4}};
static double gsAxis(double lon, double t) {
  int n = sizeof(GSA) / sizeof(GSA[0]);
  if (lon < GSA[0][0] || lon > GSA[n - 1][0]) return 1e9;
  double lat = GSA[n - 1][1];
  for (int i = 1; i < n; i++) if (lon <= GSA[i][0]) { double f = (lon - GSA[i - 1][0]) / (GSA[i][0] - GSA[i - 1][0]); lat = GSA[i - 1][1] + (GSA[i][1] - GSA[i - 1][1]) * f; break; }
  // meanders grow downstream and drift east ~15 nm/day (Bermuda Race Gulf Stream primer)
  double s = (lon - GSA[0][0]) * 111e3 * std::cos(38 * D2R), amp = 22e3 + 60e3 * clampd((lon - GSA[0][0]) / 15.0, 0, 1);
  double ph = 2 * PI * (s - 0.32 * t) / 280e3 + S.tideSeed * 0.7;
  return lat + amp * std::sin(ph) / 111e3;
}
static double waterTempAt(double lat, double lon, double t) {
  if (!S.climate) return S.waterT;
  if (lat > 31 && lat < 42.5 && lon > -76 && lon < -55) {
    double ax = gsAxis(lon, t); if (ax > 1e8) return S.waterT;
    double n = (lat - ax) * 111e3;   // m north of the core
    double inStream = std::exp(-n * n / (2 * 35e3 * 35e3)), north = smooth(20e3, 80e3, n);
    return S.waterT + 3 * inStream - 6 * north;   // warm Stream, cool slope/shelf water to the north
  }
  return S.waterT;
}
double stability(double x, double z, double t) {
  if (!S.climate) return 0;
  double lat, lon; Geo::toLL(x, z, lat, lon);
  double air = airTemp(t), wt = waterTempAt(lat, lon, t);
  double st = clampd((air - wt) / 8, -1, 1);
  if (st > 0) st *= smooth(500, 5000, Geo::coarseSD(x, z));   // the stable layer builds over open water; near shore the land-heated air still mixes down
  return st;
}
static double stabilityMul(double x, double z, double t, double& gustMul) {
  double st = stability(x, z, t);
  if (st >= 0) { gustMul = 1 - 0.45 * st; return 1 - 0.2 * st; }   // warm air over cold water: light, steady, the breeze sits aloft
  gustMul = 1 - 0.6 * st; return 1 - 0.1 * st;                   // cold air over warm water: gusty, wind mixes down
}
static double landBreeze(double t) {
  double h = clockHours(t), night = smooth(20.5, 23, h) + (1 - smooth(6.5, 9, h)); night = clampd(night, 0, 1);
  return night * clampd((S.waterT - S.airLo) / 8, 0, 1) * (1 - 0.6 * S.cloud);
}
double visibility(double x, double z, double t) {
  if (!S.climate || S.fogVis <= 0) return 1e9;
  double a = S.twd * D2R, adv = S.tws * 0.8 * t, px = x + std::sin(a) * adv, pz = z - std::cos(a) * adv;
  double patch = N(px / 6000 + 13.3, pz / 6000 + 41.7);           // fog banks drift with the wind
  if (TL.on) { double v = S.fogVis * (0.6 + 0.9 * patch); return v > 20000 ? 1e9 : v; }   // forecast visibility, a little patchy
  double v = S.fogVis * (0.45 + 3.5 * smooth(0.45, 0.85, patch));
  double h = clockHours(t), sd = Geo::coarseSD(x, z);
  double sun = smooth(10, 13.5, h) * (1 - smooth(17, 20, h));
  v *= 1 + 8 * sun * (1 - smooth(800, 4000, sd)) * clampd((S.airHi - S.waterT) / 6, 0.2, 1);   // burns off near the warm shore
  v *= 1 + 0.6 * sun;
  if (S.tws > 7) v *= 1 + (S.tws - 7) * 0.9;   // a fresh breeze lifts it into low cloud
  return v > 20000 ? 1e9 : v;
}
Sky skyAt(double t, double x, double z) {
  Sky s = sky(clockHours(t));
  if (!S.climate && S.cloud <= 0) return s;   // overcast and squalls darken the day with or without the climate option
  double vis = visibility(x, z, t), cl = clampd(S.cloud + 0.8 * squallAt(x, z, t), 0, 1);
  auto mix = [](RGB a, RGB b, double f) { return RGB{(float)(a.r + (b.r - a.r) * f), (float)(a.g + (b.g - a.g) * f), (float)(a.b + (b.b - a.b) * f)}; };
  float L = (float)(0.25 + 0.6 * s.ambient);
  RGB grey{0.62f * L, 0.65f * L, 0.68f * L};
  if (cl > 0) {
    s.skyTop = mix(s.skyTop, grey, cl * 0.75); s.skyHorizon = mix(s.skyHorizon, grey, cl * 0.6); s.fog = mix(s.fog, grey, cl * 0.5);
    s.sunIntensity *= 1 - 0.75 * cl; s.ambient *= 1 - 0.2 * cl; s.cloud = cl;
  }
  if (vis < 1e8) {
    RGB fogc{0.78f * L, 0.80f * L, 0.82f * L};
    double f = clampd(1.5 - std::log10(vis) / 2.6, 0, 1);   // thick fog washes the whole sky out
    s.fog = mix(s.fog, fogc, 0.4 + 0.6 * f); s.skyHorizon = mix(s.skyHorizon, fogc, 0.3 + 0.7 * f); s.skyTop = mix(s.skyTop, fogc, f * 0.8);
    s.sunIntensity *= 1 - 0.8 * f;
    s.visibility = vis; s.fogDensity = 1.73 / vis; s.fogColor = RGB{0.78f, 0.80f, 0.82f};   // exp^2 fog: 5% contrast at the visibility distance
  }
  return s;
}
// --- moving pressure systems (long races) ---
struct Sys { double x0, z0, vx, vz, R, V, sign; };
static std::vector<Sys> SYS;
static V2 synopticFlow(double x, double z, double t) {
  V2 out{0, 0};
  for (auto& s : SYS) {
    double cx = s.x0 + s.vx * t, cz = s.z0 + s.vz * t, rx = x - cx, rz = z - cz, r = std::hypot(rx, rz);
    if (r < 1) continue;
    double q = r / s.R, v = s.V * q * std::exp(0.5 * (1 - q * q));
    double ex = rx / r, ez = rz / r;
    // north-up math frame: east = x, north = -z. Cyclonic (low) = anticlockwise, with ~20 deg inflow; highs the reverse.
    double tx = ez, tz = -ex;              // anticlockwise tangent in (x east, z south)
    double ux = s.sign * tx - 0.35 * s.sign * ex, uz = s.sign * tz - 0.35 * s.sign * ez;
    out.x += ux * v; out.z += uz * v;
  }
  return out;
}
// --- ocean currents: Gulf Stream, rings, tidal streams ---
struct Gate { double lat, lon, R, floodTo, vmax, phaseH; };
static const Gate GATES[] = {   // simple M2 tidal streams (max kn) - after NOAA tidal current tables
    {41.46, -71.36, 4e3, 15, 1.1, 0.0},     // East Passage, Newport
    {41.45, -71.42, 3e3, 10, 0.8, 0.2},     // West Passage
    {41.24, -72.06, 6e3, 290, 3.5, 1.5},    // The Race, Long Island Sound
    {41.20, -71.75, 18e3, 290, 1.4, 1.2},   // Block Island Sound
    {41.43, -71.03, 6e3, 50, 1.0, 0.4},     // Buzzards Bay entrance
    {41.40, -70.90, 5e3, 60, 2.0, 0.8},     // Quicks Hole / Vineyard Sound
    {36.97, -76.10, 12e3, 300, 1.5, 0.0},   // Chesapeake Bay entrance
    {37.90, -76.20, 15e3, 350, 0.9, 2.0},   // lower bay
    {38.99, -76.38, 6e3, 0, 0.8, 4.5},      // Annapolis / Bay Bridge
    {38.80, -75.10, 10e3, 320, 1.7, 0.5},   // Delaware Bay mouth
};
static V2 oceanCurrent(double x, double z, double t) {
  double lat, lon; Geo::toLL(x, z, lat, lon);
  if (lat < 30 || lat > 42.0 || lon < -77.6 || lon > -55) return {0, 0};
  double e = 0, n = 0;   // east, north (m/s)
  // Gulf Stream: ~60 nm wide, 4-5 kn maxima 20-30 nm inside the north wall (Bermuda Race primer); weak counterflow to the south
  double ax = gsAxis(lon, t);
  if (ax < 1e8) {
    double ax2 = gsAxis(lon + 0.05, t), slope = (ax2 - ax) / 0.05;   // deg lat per deg lon
    double de = std::cos(lat * D2R), dn = slope, L = std::hypot(de, dn); de /= L; dn /= L;
    double across = (lat - ax) * 111e3 * de;   // metres north of the core, measured square to the axis
    double u = 2.3 * std::exp(-across * across / (2 * 21e3 * 21e3)) - 0.12 * std::exp(-std::pow(across + 85e3, 2) / (2 * 30e3 * 30e3));
    e += u * de; n += u * dn;
  }
  // rings: a warm ring north of the Stream (clockwise) and a cold ring to the south (anticlockwise), ~3 kn at their edges
  {
    double o = S.tideSeed;   // varies the positions from race to race
    struct Ring { double lat, lon, R, V, cw; } rings[] = {{39.7 + 0.3 * std::sin(o), -68.3 + 0.8 * std::cos(o * 1.3), 45e3, 1.5, 1}, {36.6 + 0.4 * std::cos(o), -67.4 + 0.8 * std::sin(o * 0.7), 40e3, 1.4, -1}};
    for (auto& r : rings) {
      double rx = (lon - r.lon) * 111e3 * std::cos(lat * D2R), ry = (lat - r.lat) * 111e3, d = std::hypot(rx, ry);
      if (d > r.R * 4 || d < 1) continue;
      double q = d / r.R, v = r.V * q * std::exp(0.5 * (1 - q * q));
      double te = r.cw > 0 ? ry / d : -ry / d, tn = r.cw > 0 ? -rx / d : rx / d;
      e += te * v; n += tn * v;
    }
  }
  // tides (M2, 12.42 h)
  double th = S.tideSeed + t / 3600.0;
  for (auto& g : GATES) {
    double rx = (lon - g.lon) * 111e3 * std::cos(lat * D2R), ry = (lat - g.lat) * 111e3, d2 = rx * rx + ry * ry;
    if (d2 > 9 * g.R * g.R) continue;
    double w = std::exp(-d2 / (g.R * g.R)), u = g.vmax * KN * std::cos(2 * PI * (th - g.phaseH) / 12.42) * w;
    e += u * std::sin(g.floodTo * D2R); n += u * std::cos(g.floodTo * D2R);
  }
  {   // no current on land - but only where the chart actually covers (open ocean beyond the mapped area counts as water)
    Geo::Grid g = Geo::grid();
    bool inGrid = x >= g.X0 && z >= g.Z0 && x < g.X0 + g.NX * g.CELL && z < g.Z0 + g.NZ * g.CELL;
    if (inGrid && Geo::coarseSD(x, z) < 0) return {0, 0};
  }
  return {e, -n};
}
Sea seaStateAt(double x, double z, double U, double fetchM, double windFromDeg, double t) {
  Sea s = seaState(U, fetchM);
  V2 c = currentAt(x, z, t); if (c.x == 0 && c.z == 0) return s;
  V2 w = flowVec(1, windFromDeg);   // the direction the waves travel
  double opp = -(c.x * w.x + c.z * w.z);
  if (opp > 0.1) { double f = 1 + 0.55 * clampd(opp, 0, 2.2); s.hs *= f; s.tp /= std::sqrt(f); s.lp = 9.81 * s.tp * s.tp / (2 * PI); }   // wind against tide/Stream: short, steep, breaking seas
  return s;
}
// --- drawing a day's weather ---
Forecast drawForecast(int region, int month, double tod, double raceHours, uint32_t seed) {
  Forecast f; if (!ensureClimate() || region < 0 || region >= (int)regions.size()) return f;
  uint64_t st = (uint64_t)seed * 0x9E3779B97F4A7C15ull + 0xD1B54A32D192ED03ull;
  auto rnd = [&]() {   // splitmix64: well mixed even for small, consecutive seeds
    uint64_t z = (st += 0x9E3779B97F4A7C15ull); z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ull; z = (z ^ (z >> 27)) * 0x94D049BB133111EBull; z ^= z >> 31;
    return (z >> 11) * (1.0 / 9007199254740992.0);
  };
  auto gauss = [&]() { double u = std::max(1e-9, rnd()), v = rnd(); return std::sqrt(-2 * std::log(u)) * std::cos(2 * PI * v); };
  const Region& R = regions[region]; int m = ((month % 12) + 12) % 12;
  f.valid = true; f.region = region; f.month = m;
  f.waterT = R.water[m]; f.airHi = R.air[m];
  bool aft = tod >= 11 && tod <= 19.5, morning = tod < 11, night = tod > 20.5 || tod < 6;
  // direction: the month's sector frequencies
  double tot = 0; for (int k = 0; k < 8; k++) tot += R.dirs[m][k];
  double pick = rnd() * tot; int sec = 0; for (; sec < 7; sec++) { pick -= R.dirs[m][sec]; if (pick <= 0) break; }
  f.twd = wrap360(sec * 45 + (rnd() - 0.5) * 44);
  // speed: monthly afternoon mean, day-to-day spread, diurnal cycle (lakes calm down at night, the ocean less so)
  double spd = R.spd[m] * std::exp(0.33 * gauss() - 0.05);
  spd *= aft ? 1.0 : morning ? (R.ocean ? 0.92 : 0.82) : night ? (R.ocean ? 0.92 : 0.72) : 0.9;
  f.gale = rnd() < R.gale[m];
  if (f.gale) { static const int gs[] = {5, 6, 6, 7}; f.twd = wrap360(gs[(int)(rnd() * 4) % 4] * 45 + (rnd() - 0.5) * 40); spd = 22 + rnd() * 10; }
  f.tws = clampd(std::round(spd), 3, 34);
  f.gust = clampd((R.gust[m] - 1) * 1.9 + 0.12 * gauss() + (f.gale ? 0.15 : 0), 0.1, 1);
  bool narrow = R.id == "fingerlakes" || R.id == "lakegeorge" || R.id == "chautauqua";
  f.shift = clampd((R.ocean ? 0.35 : narrow ? 0.75 : 0.55) + 0.12 * gauss(), 0.1, 1);
  // events during the race
  double hrs = std::max(1.0, raceHours);
  double pFront = 1 - std::exp(-R.fronts[m] / (7 * 24) * hrs * 2.0);
  double pStorm = R.storm[m] * clampd(hrs / 6, 0.3, 1) * (aft ? 1.0 : 0.45);
  f.storm = !f.gale && rnd() < pStorm;
  f.front = !f.storm && rnd() < pFront + (f.gale ? 0.3 : 0);
  if (f.front || f.storm) f.frontHours = 0.25 + rnd() * std::max(0.5, std::min(hrs * 0.8, f.storm ? 2.5 : hrs));
  double pFog = R.fog[m] * (morning || night ? 1.6 : aft ? 0.7 : 1.0) * (f.tws < 13 ? 1.0 : 0.3) * (f.waterT < f.airHi ? 1.2 : 0.6);
  if (rnd() < pFog) f.fogVis = 120 + 900 * rnd() * rnd();
  f.cloud = f.gale || f.storm ? 0.55 + 0.3 * rnd() : f.fogVis > 0 ? 0.5 : f.front ? 0.35 : 0.08 + 0.3 * rnd() * rnd();
  if (R.hasSwell) { f.swellHs = R.swell[m][0] * (0.7 + 0.6 * rnd()) + (f.gale ? 1.2 : 0); f.swellTp = R.swell[m][1] * (0.9 + 0.2 * rnd()); f.swellFrom = wrap360(R.swell[m][2] + (rnd() - 0.5) * 40); }
  // summary
  static const char* CMP[] = {"N", "NE", "E", "SE", "S", "SW", "W", "NW"};
  char b[400];
  std::snprintf(b, sizeof b, "%s on %s: %s %.0f kn, gusts %.0f. Water %.0f C, air %.0f C.", MONL[m], R.name.c_str(), CMP[(int)std::floor(wrap360(f.twd + 22.5) / 45) % 8], f.tws, f.tws * (1 + 0.45 * f.gust), f.waterT, f.airHi);
  std::string sum = b;
  if (f.gale) sum += " Gale warning.";
  if (f.storm) sum += " Thunderstorms likely during the race.";
  else if (f.front) sum += " A cold front comes through during the race.";
  if (f.fogVis > 0) sum += f.fogVis < 400 ? " Thick fog." : " Patchy fog.";
  if (f.airHi - f.waterT > 5) sum += " Water cooler than the air: stable, steadier wind offshore and a good lake/sea breeze.";
  else if (f.waterT - f.airHi > 0) sum += " Warm water under cool air: puffy and gusty.";
  if (f.swellHs > 0.3) { std::snprintf(b, sizeof b, " Swell %.1f m from the %s.", f.swellHs, CMP[(int)std::floor(wrap360(f.swellFrom + 22.5) / 45) % 8]); sum += b; }
  f.summary = sum;
  return f;
}
void clearClimate() {
  clearTimeline();
  S.climate = false; S.synoptic = false; S.fogVis = 0; S.cloud = 0; S.swellHs = 0; S.frontRecover = 0;
  S.squall = 0.6; S.frontVeer = 45; S.frontBack = 15; S.frontSpeed = 9; S.preFrontLight = 0.7; S.postFrontSpeed = 1.2;
  SYS.clear();
}

// ---------------- live forecast timeline ----------------
int dayOfYearDate(const std::string& d) {
  if (d.size() < 10) return 196;
  int y = std::atoi(d.substr(0, 4).c_str()), m = std::atoi(d.substr(5, 2).c_str()), dd = std::atoi(d.substr(8, 2).c_str());
  static const int cum[] = {0, 31, 59, 90, 120, 151, 181, 212, 243, 273, 304, 334};
  bool leap = (y % 4 == 0 && y % 100 != 0) || y % 400 == 0;
  return cum[std::min(11, std::max(0, m - 1))] + dd + (leap && m > 2 ? 1 : 0);
}
int Timeline::indexOf(const std::string& date, int hour) const {
  char hh[8]; std::snprintf(hh, 8, "T%02d:", hour);
  std::string key = date + hh;
  for (size_t i = 0; i < time.size(); i++) if (time[i].compare(0, key.size(), key) == 0) return (int)i;
  return -1;
}
static double lerpNan(double a, double b, double f) { if (std::isnan(a)) return b; if (std::isnan(b)) return a; return a + (b - a) * f; }
static double lerpDir(double a, double b, double f) { if (std::isnan(a)) return b; if (std::isnan(b)) return a; return wrap360(a + wrapPi((b - a) * D2R) * R2D * f); }
WxHour Timeline::at(double idx) const {
  if (h.empty()) return WxHour();
  idx = clampd(idx, 0, (double)h.size() - 1);
  int i = (int)std::floor(idx), j = std::min((int)h.size() - 1, i + 1); double f = idx - i;
  const WxHour &a = h[i], &b = h[j]; WxHour o;
  // the wind turns as a vector when it is light (a calm between two directions), by angle when it is steady
  o.tws = a.tws + (b.tws - a.tws) * f; o.twd = lerpDir(a.twd, b.twd, f); o.gust = std::max(o.tws, a.gust + (b.gust - a.gust) * f);
  o.temp = a.temp + (b.temp - a.temp) * f; o.cloud = a.cloud + (b.cloud - a.cloud) * f; o.rain = a.rain + (b.rain - a.rain) * f;
  o.vis = a.vis + (b.vis - a.vis) * f; o.code = f < 0.5 ? a.code : b.code;
  o.waveHs = lerpNan(a.waveHs, b.waveHs, f); o.waveTp = lerpNan(a.waveTp, b.waveTp, f); o.waveDir = lerpDir(a.waveDir, b.waveDir, f);
  o.swellHs = lerpNan(a.swellHs, b.swellHs, f); o.swellTp = lerpNan(a.swellTp, b.swellTp, f); o.swellDir = lerpDir(a.swellDir, b.swellDir, f);
  o.sst = lerpNan(a.sst, b.sst, f);
  return o;
}
bool timelineOn() { return TL.on; }
WxHour timelineNow(double t) { return TL.on ? TL.tl.at(TL.idx0 + t / 3600.0) : WxHour(); }
void clearTimeline() { TL.on = false; TL.breezeRef = {0, 0}; TL.lastTick = TL.lastRebase = -1e18; S.rain = 0; S.thunder = false; }
// gust factor (gust / mean) -> puff amplitude: about 1.25 is a steady sea breeze, 1.5 a normal day, 2 a squally north-wester
static double gustinessFrom(const WxHour& w) { double gf = w.gust / std::max(1.0, w.tws); return clampd((gf - 1.15) / 0.85, 0.15, 1.0); }
static void timelineTick(double t) {
  TL.lastTick = t;
  WxHour w = TL.tl.at(TL.idx0 + t / 3600.0); TL.now = w;
  // The puff field, fog banks and water shading are laid out along the base wind S.tws/S.twd. Re-base it only when the
  // forecast wind has moved well away (a step: the puff pattern re-forms), not continuously (that would smear it).
  double dd = std::fabs(wrapPi((w.twd - S.twd) * D2R)) * R2D, rs = std::max(0.3, w.tws) / std::max(0.3, S.tws);
  if (TL.lastRebase < -1e17 || ((dd > 25 || rs > 1.45 || rs < 0.68) && t - TL.lastRebase > 900)) { S.tws = std::max(0.5, w.tws); S.twd = w.twd; TL.lastRebase = t; }
  S.gustiness += (gustinessFrom(w) - S.gustiness) * 0.25; S.shiftiness = clampd(0.25 + 0.6 * S.gustiness, 0, 1);
  S.cloud = clampd(w.cloud + (w.rain > 0.2 ? 0.3 : 0), 0, 1); S.rain = w.rain; S.thunder = w.thunder();
  S.fogVis = w.vis < 9000 ? std::max(60.0, w.vis) : 0;
  if (!std::isnan(w.sst)) S.waterT = w.sst;
  if (!std::isnan(w.swellHs) && !std::isnan(w.swellTp) && !std::isnan(w.swellDir)) { S.swellHs = w.swellHs; S.swellTp = std::max(4.0, w.swellTp); S.swellFrom = w.swellDir; }
  // the thermal breeze on its own at the reference point (see meanWind)
  TL.breezeRef = {0, 0};
  if (S.seaBreeze) {
    gBreezeOnly = true; Mean m = meanWind(TL.refX, TL.refZ, t); gBreezeOnly = false;
    V2 a = flowVec(m.spd, m.dir), g = flowVec(std::max(0.3, w.tws), w.twd);
    TL.breezeRef = {a.x - g.x, a.z - g.z};
  }
}
void applyTimeline(const Timeline& tl, double idx0, double refX, double refZ, double raceHours, double waterTFallback) {
  clearTimeline();
  if (!tl.valid || tl.h.empty()) return;
  TL.tl = tl; TL.idx0 = idx0; TL.refX = refX; TL.refZ = refZ;
  int i0 = (int)clampd(std::floor(idx0), 0, (double)tl.h.size() - 1);
  // the day's temperature range drives the thermal breeze; the water is the marine model's, else the monthly climate's
  int d0 = i0 - i0 % 24, d1 = std::min((int)tl.h.size(), d0 + 24); double hi = -99, lo = 99;
  for (int i = d0; i < d1; i++) { hi = std::max(hi, tl.h[i].temp); lo = std::min(lo, tl.h[i].temp); }
  S.climate = true; S.synoptic = false; S.airHi = hi; S.airLo = lo;
  WxHour w = tl.at(idx0);
  S.waterT = !std::isnan(w.sst) ? w.sst : waterTFallback;
  S.swellHs = 0; S.gustiness = gustinessFrom(w);
  if (i0 < (int)tl.time.size()) { S.dayOfYear = dayOfYearDate(tl.time[i0]); S.month = std::min(11, std::max(0, std::atoi(tl.time[i0].substr(5, 2).c_str()) - 1)); }
  S.tideSeed = frand() * 12.42;
  TL.on = true; timelineTick(0);
  // a thunderstorm hour during the race: its gust front arrives at the start of that hour, then the forecast wind returns
  S.front = false;
  for (int i = std::max(1, i0 + 1); i < (int)tl.h.size() && i - idx0 <= raceHours + 1; i++) if (tl.h[i].thunder() && !tl.h[i - 1].thunder()) {
    scheduleFront(0, (i - idx0) * 3600.0, refX, refZ, wrap360(tl.h[i].twd + 20));
    S.frontVeer = 30; S.frontBack = 5; S.squall = clampd(tl.h[i].gust / std::max(3.0, tl.h[i].tws) - 0.8, 0.6, 1.0); S.frontSpeed = 13; S.preFrontLight = 0.8; S.postFrontSpeed = 1.0; S.frontRecover = 4500;
    break;
  }
}
void applyClimate(const Forecast& f, double px, double pz, double t0, bool longRace) {
  if (!f.valid) return;
  S.climate = true; S.region = f.region; S.month = f.month; S.dayOfYear = dayOfYearM(f.month);
  const Region& R = regions[f.region];
  S.waterT = f.waterT; S.airHi = f.airHi; S.airLo = f.airHi - (R.ocean ? 5 : 10);
  S.fogVis = f.fogVis; S.cloud = f.cloud; S.swellHs = f.swellHs; S.swellTp = f.swellTp; S.swellFrom = f.swellFrom;
  S.tideSeed = frand() * 12.42;
  if (f.storm) {   // a summer squall line / thunderstorm outflow: sudden, strong, then it blows through
    scheduleFront(t0, f.frontHours * 3600, px, pz, wrap360(265 + frand() * 60));
    S.frontVeer = 25 + frand() * 25; S.frontBack = 5; S.squall = 1.0; S.frontSpeed = 13; S.preFrontLight = 0.75; S.postFrontSpeed = 1.0; S.frontRecover = 4500;
  } else if (f.front) {
    scheduleFront(t0, f.frontHours * 3600, px, pz, wrap360(290 + frand() * 45));
    S.frontVeer = 35 + frand() * 30; S.squall = f.month >= 8 || f.month <= 3 ? 0.75 : 0.55; S.postFrontSpeed = f.month >= 8 || f.month <= 3 ? 1.45 : 1.2; S.frontRecover = 0;
  }
  SYS.clear(); S.synoptic = longRace;
  if (longRace) {   // a low passing to the north and a high to the south, drifting east with the westerlies
    double V = S.tws * (0.35 + 0.25 * frand());
    SYS.push_back({px - 700e3 - frand() * 400e3, pz - 450e3 - frand() * 250e3, 10 + frand() * 4, -1, 420e3, V, 1});
    SYS.push_back({px - 300e3 - frand() * 500e3, pz + 500e3 + frand() * 200e3, 6 + frand() * 3, 0.5, 650e3, V * 0.6, -1});
  }
}
}  // namespace Env
}  // namespace lfx

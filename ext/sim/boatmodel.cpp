#include "boatmodel.h"
#include "common.h"
#include "../third_party/json.hpp"
#include <algorithm>
#include <cmath>
#include <map>
#include <memory>

namespace lfx {
std::vector<Geom>* rudderSink = nullptr; std::vector<Vec3> rudderPivots;

using json = nlohmann::json;

// ---------------------------------------------------------------- class looks
static void applyLook(BoatLook& L, const json& j) {
  auto num = [&](const char* k, double& v) { if (j.contains(k) && j[k].is_number()) v = j[k].get<double>(); };
  auto str = [&](const char* k, std::string& v) { if (j.contains(k)) v = j[k].is_string() ? j[k].get<std::string>() : std::string(); };
  auto bol = [&](const char* k, bool& v) { if (j.contains(k) && j[k].is_boolean()) v = j[k].get<bool>(); };
  str("bow", L.bow); num("bowOverhang", L.bowOverhang); num("sternOverhang", L.sternOverhang); num("bowW", L.bowW);
  num("transomW", L.transomW); num("transomRake", L.transomRake); num("maxBeamAt", L.maxBeamAt);
  num("fbBow", L.fbBow); num("fbAft", L.fbAft); num("bilge", L.bilge); num("deadrise", L.deadrise);
  if (j.contains("chine")) {
    if (j["chine"].is_object()) { auto& c = j["chine"]; L.chine = true; L.chineH = c.value("h", L.chineH); L.chineW = c.value("w", L.chineW); L.chineFrom = c.value("from", 0.0); }
    else L.chine = false;
  }
  str("deck", L.deck);
  if (j.contains("cockpit") && j["cockpit"].is_object()) { auto& c = j["cockpit"]; L.cockLen = c.value("len", L.cockLen); L.cockW = c.value("w", L.cockW); L.cockAft = c.value("aft", L.cockAft); L.cockDepth = c.value("depth", L.cockDepth); }
  if (j.contains("cabin")) {
    if (j["cabin"].is_object()) { auto& c = j["cabin"]; L.cabin = true; L.cabFrom = c.value("from", L.cabFrom); L.cabLen = c.value("len", L.cabLen); L.cabW = c.value("w", L.cabW); L.cabH = c.value("h", L.cabH); L.cabStyle = c.value("style", L.cabStyle); }
    else L.cabin = false;
  }
  bol("openTransom", L.openTransom); bol("lifelines", L.lifelines); bol("rudders2", L.twinRudders);
  str("steer", L.steer); str("rudder", L.rudder); str("sprit", L.sprit); str("foils", L.foils); str("cloth", L.cloth);
  if (j.contains("mast") && j["mast"].is_object()) {
    auto& m = j["mast"]; L.carbon = m.value("carbon", L.carbon); L.unstayed = m.value("unstayed", L.unstayed); L.joint = m.value("joint", L.joint);
    L.backstay = m.value("backstay", L.backstay); L.spreaders = m.value("spreaders", L.spreaders); L.sweep = m.value("sweep", L.sweep);
  }
  if (j.contains("main") && j["main"].is_object()) {
    auto& m = j["main"]; L.mainHead = m.value("head", L.mainHead); L.mainRoach = m.value("roach", L.mainRoach); L.battens = m.value("battens", L.battens);
    L.fullBattens = m.value("full", L.fullBattens); L.window = m.value("window", L.window);
  }
  if (j.contains("colors") && j["colors"].is_object()) {
    auto& c = j["colors"];
    if (c.contains("hull") && c["hull"].is_array() && !c["hull"].empty()) { L.hullColors.clear(); for (auto& h : c["hull"]) L.hullColors.push_back(h.get<uint32_t>()); }
    L.deckColor = c.value("deck", L.deckColor); L.nonskid = c.value("nonskid", L.nonskid); L.bottom = c.value("bottom", L.bottom); L.stripe = c.value("stripe", L.stripe);
  }
  if (j.contains("sailStripes") && j["sailStripes"].is_array()) { L.sailStripes.clear(); for (auto& h : j["sailStripes"]) L.sailStripes.push_back(h.get<uint32_t>()); }
}

const BoatLook& boatLook(const BoatSpec& S) {
  static std::map<std::string, BoatLook> cache; static json J; static bool loaded = false;
  auto it = cache.find(S.id); if (it != cache.end()) return it->second;
  if (!loaded) { loaded = true; try { J = json::parse(readFile(dataPath("boatgeom.json"))); } catch (...) { J = json::object(); } }
  BoatLook L;
  std::string grp = S.group.empty() ? "keelboat" : S.group;
  if (J.contains("groups") && J["groups"].contains(grp)) applyLook(L, J["groups"][grp]);
  std::function<void(const std::string&, int)> cls = [&](const std::string& id, int depth) {
    if (depth > 4 || !J.contains("classes") || !J["classes"].contains(id)) return;
    auto& c = J["classes"][id];
    if (c.contains("inherit") && c["inherit"].is_string()) cls(c["inherit"].get<std::string>(), depth + 1);
    applyLook(L, c);
  };
  cls(S.id, 0);
  if (S.rudder.count >= 2 && !S.isCat()) L.twinRudders = true;
  return cache[S.id] = L;
}

// ---------------------------------------------------------------- helpers
static double sstep(double a, double b, double x) { double t = clampd((x - a) / (b - a), 0, 1); return t * t * (3 - 2 * t); }
static void paintAll(Geom& g, Vec3 c) { for (size_t k = 0; k < g.v.size(); k += 9) { g.v[k + 6] = c.x; g.v[k + 7] = c.y; g.v[k + 8] = c.z; } }

Geom sparBetween(Vec3 a, Vec3 c, float r, Vec3 col, int seg) {
  Vec3 d = c - a; float L = d.length(); Geom w = cylinder(r, r, std::max(L, 1e-4f), seg, col); Vec3 dn = d.norm(); Vec3 up{0, 1, 0}; Vec3 ax = up.cross(dn);
  float ang = std::acos(std::max(-1.0f, std::min(1.0f, up.dot(dn)))); Mat4 rot = Mat4::identity();
  if (ax.length() > 1e-5f) {
    ax = ax.norm(); float cs = std::cos(ang), sn = std::sin(ang), tt = 1 - cs;
    rot.m[0] = tt * ax.x * ax.x + cs; rot.m[1] = tt * ax.x * ax.y + sn * ax.z; rot.m[2] = tt * ax.x * ax.z - sn * ax.y;
    rot.m[4] = tt * ax.x * ax.y - sn * ax.z; rot.m[5] = tt * ax.y * ax.y + cs; rot.m[6] = tt * ax.y * ax.z + sn * ax.x;
    rot.m[8] = tt * ax.x * ax.z + sn * ax.y; rot.m[9] = tt * ax.y * ax.z - sn * ax.x; rot.m[10] = tt * ax.z * ax.z + cs;
  } else if (dn.y < 0) rot = Mat4::rotX((float)PI);
  Vec3 mid = (a + c) * 0.5f; w.transform(Mat4::translate(mid.x, mid.y, mid.z) * rot); return w;
}
// Tapered elliptical tube along y from y0 to y1 (depth along z, width along x), centred at (x, z).
static Geom ellipseTube(double x, double z, double y0, double y1, double d0, double w0, double d1, double w1, Vec3 col, int seg = 12) {
  Geom g;
  for (int k = 0; k <= seg; k++) {
    double a = 2 * PI * k / seg, ca = std::cos(a), sa = std::sin(a);
    Vec3 n = Vec3{(float)(ca / std::max(1e-3, w0)), 0, (float)(sa / std::max(1e-3, d0))}.norm();
    g.vert({(float)(x + ca * w0 / 2), (float)y0, (float)(z + sa * d0 / 2)}, n, col);
    g.vert({(float)(x + ca * w1 / 2), (float)y1, (float)(z + sa * d1 / 2)}, n, col);
  }
  for (int k = 0; k < seg; k++) { uint32_t a = k * 2, b = a + 1, c = a + 2, d = a + 3; g.tri(a, c, b); g.tri(b, c, d); }
  uint32_t top = g.vert({(float)x, (float)y1, (float)z}, {0, 1, 0}, col);
  for (int k = 0; k < seg; k++) g.tri(top, k * 2 + 1, k * 2 + 3);
  return g;
}
// Quad with its own vertices (flat normal).
static void quad(Geom& g, Vec3 a, Vec3 b, Vec3 c, Vec3 d, Vec3 col) {
  Vec3 n = (b - a).cross(d - a).norm(); if (n.length() < 0.5f) n = {0, 1, 0};
  uint32_t i0 = g.vert(a, n, col), i1 = g.vert(b, n, col), i2 = g.vert(c, n, col), i3 = g.vert(d, n, col);
  g.tri(i0, i1, i2); g.tri(i0, i2, i3);
}
// A symmetric foil (NACA 00xx thickness) swept/tapered planform: root at the top (y0, chord cr, leading edge zle0),
// tip at the bottom; z grows aft. Optional cant (rotation about z through the root centre) and x offset.
static Geom foilBlade(double x0, double y0, double zle0, double cr, double ytip, double zleTip, double ct, double thick, Vec3 col, double cantRad = 0) {
  Geom g; const int NC = 14, NSP = 6;
  auto half = [&](double xc) { return 5 * thick * (0.2969 * std::sqrt(xc) - 0.126 * xc - 0.3516 * xc * xc + 0.2843 * xc * xc * xc - 0.1036 * xc * xc * xc * xc); };
  std::vector<double> xs; for (int i = 0; i <= NC; i++) { double t = (double)i / NC; xs.push_back(0.5 - 0.5 * std::cos(PI * t)); }
  int row = NC * 2 + 1;
  for (int j = 0; j <= NSP; j++) {
    double f = (double)j / NSP, y = y0 + (ytip - y0) * f, ch = cr + (ct - cr) * f, zle = zle0 + (zleTip - zle0) * f;
    for (int k = 0; k < row; k++) {
      int i = k <= NC ? NC - k : k - NC; double side = k <= NC ? 1 : -1;
      double xc = xs[i], hx = half(xc) * ch * side, z = zle + xc * ch;
      double px = x0 + hx * std::cos(cantRad) - (y - y0) * std::sin(cantRad), py = y0 + (y - y0) * std::cos(cantRad) + hx * std::sin(cantRad);
      g.vert({(float)px, (float)py, (float)z}, {0, 1, 0}, col);
    }
  }
  for (int j = 0; j < NSP; j++) for (int k = 0; k < row - 1; k++) { uint32_t a = j * row + k, b = a + 1, c = a + row, d = c + 1; g.tri(a, c, b); g.tri(b, c, d); }
  // tip cap
  uint32_t base = (uint32_t)(NSP * row);
  for (int k = 1; k < NC; k++) g.tri(base + k, base + k + 1, base + row - 1 - k);
  g.computeNormals();
  return g;
}
// Torpedo-shaped ballast bulb along z.
static Geom bulbGeom(double x, double y, double zNose, double len, double r, Vec3 col, double flat = 0.8) {
  Geom g; const int NA = 18, NR = 12;
  for (int i = 0; i <= NA; i++) {
    double t = (double)i / NA, z = zNose + t * len;
    double rr = r * std::pow(std::sin(PI * std::min(1.0, t * 0.92 + 0.04)), 0.55) * (t > 0.7 ? 1 - 0.6 * std::pow((t - 0.7) / 0.3, 2) : 1);
    for (int k = 0; k <= NR; k++) { double a = 2 * PI * k / NR; g.vert({(float)(x + std::cos(a) * rr), (float)(y + std::sin(a) * rr * flat), (float)z}, {0, 1, 0}, col); }
  }
  for (int i = 0; i < NA; i++) for (int k = 0; k < NR; k++) { uint32_t a = i * (NR + 1) + k, b = a + 1, c = a + NR + 1, d = c + 1; g.tri(a, b, c); g.tri(b, d, c); }
  g.computeNormals(); return g;
}

// ---------------------------------------------------------------- hull lines
struct HullLines {
  double L = 4, Bh = 0.7, Fm = 0.4, Dm = 0.15, xOff = 0; BoatLook lk; bool catHull = false, planing = false;
  double sm() const { return 1 - lk.maxBeamAt; }
  double sB() const { return std::max(0.5, 1 - lk.bowOverhang); }
  double sS() const { return std::min(0.3, lk.sternOverhang); }
  double sheer(double s) const {
    double m = 0.42, f = s < m ? std::pow((m - s) / m, 2) : std::pow((s - m) / (1 - m), 2);
    return Fm * (1 + ((s < m ? lk.fbAft : lk.fbBow) - 1) * f);
  }
  double halfB(double s) const {
    double m = sm();
    if (s < m) { double a = (m - s) / m, bT = lk.transomW * Bh; return bT + (Bh - bT) * (1 - std::pow(a, 2.4)); }
    double a = (s - m) / (1 - m), bb = lk.bowW * Bh;
    double pf = lk.bow == "scow" ? 2.8 : lk.bow == "pram" ? 3.2 : lk.bow == "plumb" ? 1.75 : 1.9;
    if (catHull) pf = 1.6;
    return std::max(0.004, bb + (Bh - bb) * (1 - std::pow(a, pf)));
  }
  bool bluntBow() const { return lk.bow == "scow" || lk.bow == "pram"; }
  double stemTop() const { return bluntBow() ? Fm * lk.fbBow * (lk.bow == "pram" ? 0.45 : 0.3) : sheer(1); }
  double transomBottom() const { return sS() > 0.01 ? Fm * 0.4 : -Dm * (lk.openTransom || planing ? 0.35 : 0.22); }
  double keelY(double s) const {
    double b = sB(), a = sS();
    if (s > b) {  // overhanging stem
      double u = (s - b) / std::max(1e-3, 1 - b), q = lk.bow == "spoon" ? 0.62 : 1.0;
      return stemTop() * std::pow(u, q);
    }
    if (s < a) { double u = s / a; return transomBottom() * (1 - std::pow(u, 0.9)); }
    double u = (s - a) / std::max(1e-3, b - a), um = 0.4;
    if (u < um) { double y0 = a > 0.01 ? 0.0 : transomBottom(); double t = u / um; return y0 + (-Dm - y0) * std::pow(std::sin(t * PI / 2), 0.9); }
    double t = (u - um) / (1 - um);
    double p = lk.bow == "plumb" ? 2.8 : lk.bow == "scow" ? 1.25 : lk.bow == "pram" ? 1.15 : lk.bow == "spoon" ? 1.6 : 1.9;
    double yEnd = lk.bow == "plumb" && b >= 0.985 ? -0.45 * Dm : bluntBow() && b >= 0.985 ? stemTop() : 0.0;
    if (catHull) { p = 1.5; }
    return -Dm + (Dm + yEnd) * std::pow(t, p);
  }
  double chineK(double s) const {
    if (!lk.chine) return 0;
    double from = 1 - lk.chineFrom; return 1 - sstep(from - 0.12, from + 0.02, s);
  }
  // half section point at station s, parameter t (0 keel .. 1 sheer)
  void section(double s, double t, double& x, double& y) const {
    double yk = keelY(s), ys = sheer(s), b = halfB(s), H = std::max(0.004, ys - yk);
    double ub = clampd((s - sm()) / (1 - sm()), 0, 1);
    double n = lk.bilge + (2.0 - lk.bilge) * ub * 0.85; if (catHull) n = 2.0;
    double dr = std::min(42.0, lk.deadrise * (1 + 1.3 * ub)) * D2R;
    double th = t * PI / 2, cx = std::pow(std::sin(th), 2 / n), cy = 1 - std::pow(std::cos(th), 2 / n);
    double xr = b * cx * (1 - 0.32 * ub * ub * (1 - cy)), yr = yk + H * cy;
    yr = std::min(ys, yr + std::tan(dr) * xr * std::pow(1 - cy, 1.5) * 0.6);
    double k = chineK(s);
    if (k > 0) {
      const double tc = 0.6;
      double cw = b * lk.chineW * (1 - 0.15 * ub), chH = yk + H * lk.chineH * (1 - 0.3 * ub);
      chH = std::max(chH, yk + std::tan(dr) * cw * 0.9); chH = std::min(chH, ys - 0.02 * H);
      double xc, yc;
      if (t < tc) { double a = t / tc; xc = cw * a; yc = yk + (chH - yk) * (0.8 * a + 0.2 * a * a); }
      else { double a = (t - tc) / (1 - tc); xc = cw + (b - cw) * a; yc = chH + (ys - chH) * a; }
      x = xr + (xc - xr) * k; y = yr + (yc - yr) * k;
    } else { x = xr; y = yr; }
  }
  double z(double s) const { return L / 2 - s * L; }
};

static std::vector<double> stationList(int n, std::initializer_list<double> extra) {
  std::vector<double> s;
  for (int i = 0; i <= n; i++) { double t = (double)i / n; s.push_back(0.6 * t + 0.4 * (0.5 - 0.5 * std::cos(PI * t))); }   // denser towards the bow and stern
  for (double e : extra) if (e > 0.002 && e < 0.998) s.push_back(e);
  std::sort(s.begin(), s.end()); s.erase(std::unique(s.begin(), s.end(), [](double a, double b) { return std::fabs(a - b) < 0.004; }), s.end());
  s.front() = 0; s.back() = 1; return s;
}

// Hull surface (both sides), transom and blunt bow panels, optional boot stripe.
static void buildHull(const HullLines& H, Vec3 hullC, Vec3 bottomC, Vec3 stripeC, bool stripe, double soleAft, double cockHalfW, Geom& g) {
  const int NP = 22; const double tc = 0.6;
  std::vector<double> ss = stationList(52, {});
  auto tparam = [&](int j) {
    if (H.lk.chine) return j <= 12 ? tc * j / 12.0 : tc + (1 - tc) * (j - 12) / 10.0;
    double t = (double)j / NP; return t;
  };
  auto colorAt = [&](double y) { return (bottomC.x + bottomC.y + bottomC.z > 0 && y < -0.015) ? bottomC : hullC; };
  for (int side : {1, -1}) {
    // chine boats: two strips so the chine is a crisp edge
    std::vector<std::pair<int, int>> strips = H.lk.chine ? std::vector<std::pair<int, int>>{{0, 12}, {12, NP}} : std::vector<std::pair<int, int>>{{0, NP}};
    for (auto st : strips) {
      Geom s; int row = st.second - st.first + 1;
      for (double sv : ss) {
        for (int j = st.first; j <= st.second; j++) {
          double x, y; H.section(sv, tparam(j), x, y);
          double z = H.z(sv);
          if (sv <= 0.0001) z += std::tan(H.lk.transomRake * D2R) * (H.sheer(0) - y) * -1;  // transom rake: + = top aft
          s.vert({(float)(H.xOff + side * x), (float)y, (float)z}, {0, 1, 0}, colorAt(y));
        }
      }
      for (size_t i = 0; i + 1 < ss.size(); i++) for (int k = 0; k < row - 1; k++) {
        uint32_t a = (uint32_t)(i * row + k), b = a + 1, c = a + row, d = c + 1;
        if (side > 0) { s.tri(a, c, b); s.tri(b, c, d); } else { s.tri(a, b, c); s.tri(b, d, c); }
      }
      s.computeNormals(); g.append(s);
    }
  }
  // boot stripe: a ribbon just outside the hull between two heights above the waterline
  if (stripe) {
    double y0 = 0.035 * H.Fm + 0.02, y1 = y0 + std::max(0.03, 0.07 * H.Fm);
    for (int side : {1, -1}) {
      Geom s;
      for (double sv : ss) {
        if (sv > H.sB() - 0.005 || sv < H.sS() + 0.002) { continue; }
        double xa = 0, xb = 0; bool fa = false, fb = false; double px = 0, py = -1e9;
        for (int j = 0; j <= 60; j++) { double x, y; H.section(sv, j / 60.0, x, y); if (!fa && py < y0 && y >= y0) { xa = px + (x - px) * (y0 - py) / std::max(1e-6, y - py); fa = true; } if (!fb && py < y1 && y >= y1) { xb = px + (x - px) * (y1 - py) / std::max(1e-6, y - py); fb = true; } px = x; py = y; }
        if (!fa || !fb) continue;
        float z = (float)H.z(sv);
        s.vert({(float)(H.xOff + side * (xa + 0.006)), (float)y0, z}, {(float)side, 0, 0}, stripeC); s.vert({(float)(H.xOff + side * (xb + 0.006)), (float)y1, z}, {(float)side, 0, 0}, stripeC);
      }
      int n = (int)(s.v.size() / 18);
      for (int i = 0; i + 1 < n; i++) { uint32_t a = i * 2, b = a + 1, c = a + 2, d = a + 3; s.tri(a, c, b); s.tri(b, c, d); }
      g.append(s);
    }
  }
  // transom: section outline, then across the deck (notched down to the cockpit sole for open transoms)
  auto panel = [&](double sv, bool notch) {
    std::vector<Vec3> P; double zr = std::tan(H.lk.transomRake * D2R);
    auto zAt = [&](double y) { return (float)(H.z(sv) - (sv <= 0.0001 ? zr * (H.sheer(0) - y) : 0)); };
    for (int j = 0; j <= NP; j++) { double x, y; H.section(sv, tparam(j), x, y); P.push_back({(float)(H.xOff + x), (float)y, zAt(y)}); }
    double ys = H.sheer(sv);
    if (notch && cockHalfW > 0.05) {
      double cw = std::min(cockHalfW, H.halfB(sv) * 0.9);
      P.push_back({(float)(H.xOff + cw), (float)ys, zAt(ys)}); P.push_back({(float)(H.xOff + cw), (float)soleAft, zAt(soleAft)}); P.push_back({(float)H.xOff, (float)soleAft, zAt(soleAft)});
    } else P.push_back({(float)H.xOff, (float)(ys + 0.02), zAt(ys)});
    double yk = H.keelY(sv), yc = yk + 0.25 * ((notch ? soleAft : ys) - yk);
    Vec3 C{(float)H.xOff, (float)yc, zAt(yc)};
    for (int side : {1, -1}) {
      uint32_t c = g.vert(C, {0, 0, 1}, hullC);
      std::vector<uint32_t> idx;
      for (auto p : P) { Vec3 q{(float)(H.xOff + side * (p.x - H.xOff)), p.y, p.z}; idx.push_back(g.vert(q, {0, 0, (float)(sv < 0.5 ? 1 : -1)}, colorAt(p.y))); }
      for (size_t k = 0; k + 1 < idx.size(); k++) g.tri(c, idx[k], idx[k + 1]);
    }
  };
  panel(0, H.lk.openTransom);
  if (H.bluntBow()) panel(1, false);
}

// ---------------------------------------------------------------- model
double BoatFrame::soleAt(double s) const {
  if (s >= cockS0 && s <= cockS1) return deckAt(s) - cockDepth;
  return deckAt(s);
}

void buildBoatGeometry(const BoatSpec& S, const BoatLook& lk, uint32_t hullColor, Geom& out, BoatFrame& F) {
  F.tillers = 0; F.wheels = 0; F.winches.clear();
  bool cat = S.isCat(), dinghy = S.isDinghy(), big = S.isBig();
  Vec3 hullC = hexColor(hullColor), deckC = hexColor(lk.deckColor), nonskidC = hexColor(lk.nonskid), bottomC = lk.bottom || (!dinghy && !cat) ? hexColor(lk.bottom) : Vec3{0, 0, 0};
  if (!lk.bottom && !dinghy && !cat) bottomC = hexColor(0x1a1a1a);
  if (dinghy || cat) bottomC = {0, 0, 0};
  Vec3 dark = hexColor(0x202428), foilC = hexColor(dinghy || cat ? 0xf0f0f0 : 0x1a1d21), metal = hexColor(lk.carbon ? 0x1c1d20 : 0xb9c0c7);
  Vec3 wire = hexColor(lk.carbon ? 0x15171a : 0x7a8086), steel = hexColor(0xc9ced3), black = hexColor(0x18191b);
  if (S.keelType == "dagger" || S.keelType == "centre") foilC = hexColor(dinghy ? 0xeeeeee : 0x2a2d31);
  HullLines H; H.L = S.loa; H.lk = lk; H.planing = S.hullType == "planing";
  H.Bh = cat ? S.hullBeam * 0.55 : S.beam / 2; H.Fm = S.freeboard; H.Dm = std::max(0.07, S.tc * (cat ? 1.6 : 1.15)); H.catHull = cat;
  if (cat) { H.lk.bow = "raked"; H.lk.bowOverhang = 0.04; H.lk.transomW = 0.35; H.lk.maxBeamAt = 0.55; H.lk.fbBow = 1.55; H.lk.fbAft = 0.75; H.lk.chine = false; H.lk.sternOverhang = 0; H.lk.openTransom = false; }
  F.L = S.loa; F.Bh = cat ? S.hullSep / 2 : H.Bh;
  // deck camber and cockpit
  double camber = cat ? 0.05 : lk.deck == "board" ? 0.012 : dinghy ? 0.03 : big ? 0.07 : 0.05;
  double cs0 = lk.cockAft, cs1 = std::min(0.9, lk.cockAft + lk.cockLen), cw = lk.cockW * H.Bh, cdepth = lk.cockDepth;
  bool hasCock = !cat && lk.cockLen > 0.01;
  auto Hp = std::make_shared<HullLines>(H);
  double hsep = S.hullSep / 2;
  F.halfBeam = cat ? std::function<double(double)>([hsep](double) { return hsep; }) : std::function<double(double)>([Hp](double s) { return Hp->halfB(s); });
  F.sheer = [Hp](double s) { return Hp->sheer(s); };
  double camB = camber * S.beam * 0.5;
  F.deckAt = cat ? std::function<double(double)>([Hp](double s) { return Hp->sheer(s); }) : std::function<double(double)>([Hp, camB](double s) { return Hp->sheer(s) + camB * Hp->halfB(s) / Hp->Bh; });
  F.cockS0 = hasCock ? cs0 : 1; F.cockS1 = hasCock ? cs1 : 0; F.cockHalfW = cw; F.cockDepth = cdepth;
  auto deckY = [&](double s, double x) { double b = H.halfB(s); double r = b > 1e-4 ? std::min(1.0, std::fabs(x) / b) : 1; return H.sheer(s) + camB * (b / H.Bh) * (1 - r * r); };
  auto soleY = [&](double s) { return std::max(H.keelY(s) + 0.06, deckY(s, 0) - cdepth); };
  double soleAft = soleY(0);

  if (cat) {
    for (int k : {1, -1}) { HullLines Hc = H; Hc.xOff = k * hsep; buildHull(Hc, hullC, bottomC, Vec3{}, false, 0, 0, out); }
    // crowned decks on the hulls
    for (int k : {1, -1}) {
      Geom d; std::vector<double> ss = stationList(30, {});
      for (double sv : ss) { double b = H.halfB(sv), y = H.sheer(sv); for (int j = -2; j <= 2; j++) { double x = b * j / 2.0; d.vert({(float)(k * hsep + x), (float)(y + 0.05 * b * (1 - (j * j) / 4.0)), (float)H.z(sv)}, {0, 1, 0}, hullC); } }
      for (size_t i = 0; i + 1 < ss.size(); i++) for (int j = 0; j < 4; j++) { uint32_t a = (uint32_t)(i * 5 + j), b = a + 1, c = a + 5, e = c + 1; d.tri(a, c, b); d.tri(b, c, e); }
      d.computeNormals(); out.append(d);
    }
    // beams, trampoline, dolphin striker
    double fz = -S.main.mastX, az = S.loa * 0.3, beamY = H.sheer(0.5) + 0.05;
    out.append(box({(float)(2 * hsep + 0.12), 0.1f, 0.14f}, steel, {0, (float)beamY, (float)fz}));
    out.append(box({(float)(2 * hsep + 0.12), 0.1f, 0.14f}, steel, {0, (float)beamY, (float)az}));
    Geom tramp; Vec3 tc = hexColor(0x1e2328);
    quad(tramp, {(float)(-hsep + H.Bh * 0.8f), (float)beamY, (float)fz}, {(float)(hsep - H.Bh * 0.8f), (float)beamY, (float)fz}, {(float)(hsep - H.Bh * 0.8f), (float)beamY, (float)az}, {(float)(-hsep + H.Bh * 0.8f), (float)beamY, (float)az}, tc);
    out.append(tramp);
  } else {
    buildHull(H, hullC, bottomC, hexColor(lk.stripe ? lk.stripe : 0x1b3a5c), lk.stripe != 0 && !dinghy, soleAft, hasCock ? cw : 0, out);
    // ---- deck with the cockpit cut out
    double cabS1 = lk.cabin ? 1 - lk.cabFrom : 0, cabS0 = lk.cabin ? cabS1 - lk.cabLen : 0;
    std::vector<double> ss = stationList(44, {cs0, cs1, cabS0, cabS1});
    Geom d;
    for (size_t i = 0; i + 1 < ss.size(); i++) {
      double sa = ss[i], sb = ss[i + 1], ba = H.halfB(sa), bb = H.halfB(sb);
      double ca = std::min(cw, ba * 0.86), cb = std::min(cw, bb * 0.86);
      bool inCock = hasCock && sa >= cs0 - 1e-6 && sb <= cs1 + 1e-6;
      double xa[5] = {ba, (ba + ca) / 2, ca, ca / 2, 0}, xb[5] = {bb, (bb + cb) / 2, cb, cb / 2, 0};
      for (int side : {1, -1}) for (int k = 0; k < 4; k++) {
        if (inCock && k >= 2) continue;
        Vec3 p0{(float)(side * xa[k]), (float)deckY(sa, xa[k]), (float)H.z(sa)}, p1{(float)(side * xa[k + 1]), (float)deckY(sa, xa[k + 1]), (float)H.z(sa)};
        Vec3 p2{(float)(side * xb[k + 1]), (float)deckY(sb, xb[k + 1]), (float)H.z(sb)}, p3{(float)(side * xb[k]), (float)deckY(sb, xb[k]), (float)H.z(sb)};
        Vec3 col = k == 0 ? deckC : nonskidC;
        if (lk.deck == "board" || lk.deck == "well") col = k == 0 ? deckC : (k == 1 ? deckC : nonskidC);
        if (side > 0) quad(d, p0, p1, p2, p3, col); else quad(d, p0, p3, p2, p1, col);
      }
      // toe rail (keelboats) along the sheer
      if (!dinghy) {
        for (int side : {1, -1}) {
          Vec3 a0{(float)(side * ba), (float)H.sheer(sa), (float)H.z(sa)}, b0{(float)(side * bb), (float)H.sheer(sb), (float)H.z(sb)};
          Vec3 up{0, (float)(0.025 + 0.004 * S.loa), 0};
          quad(d, a0, b0, b0 + up, a0 + up, hexColor(lk.carbon ? 0x2a2c30 : 0x9aa0a6));
        }
      }
    }
    out.append(d);
    // ---- cockpit well: inner walls, sole, end walls, benches
    if (hasCock) {
      Geom c; std::vector<double> cs; for (double s : ss) if (s >= cs0 - 1e-6 && s <= cs1 + 1e-6) cs.push_back(s);
      Vec3 wallC = deckC * 0.94f, soleC = nonskidC * 0.92f;
      bool benches = !dinghy && cdepth >= 0.38 && cw > 0.55;
      double bw = std::min(0.4, cw * 0.38);
      for (size_t i = 0; i + 1 < cs.size(); i++) {
        double sa = cs[i], sb = cs[i + 1], ca = std::min(cw, H.halfB(sa) * 0.86), cb = std::min(cw, H.halfB(sb) * 0.86);
        double za = H.z(sa), zb = H.z(sb), ya = soleY(sa), yb = soleY(sb);
        for (int side : {1, -1}) {
          Vec3 t0{(float)(side * ca), (float)deckY(sa, ca), (float)za}, t1{(float)(side * cb), (float)deckY(sb, cb), (float)zb};
          if (benches) {
            double ba = ya + (deckY(sa, ca) - ya) * 0.55, bb2 = yb + (deckY(sb, cb) - yb) * 0.55;
            Vec3 s0{(float)(side * ca), (float)ba, (float)za}, s1{(float)(side * cb), (float)bb2, (float)zb};
            Vec3 i0{(float)(side * (ca - bw)), (float)ba, (float)za}, i1{(float)(side * (cb - bw)), (float)bb2, (float)zb};
            Vec3 f0{(float)(side * (ca - bw)), (float)ya, (float)za}, f1{(float)(side * (cb - bw)), (float)yb, (float)zb};
            quad(c, t0, t1, s1, s0, wallC); quad(c, s0, s1, i1, i0, deckC); quad(c, i0, i1, f1, f0, wallC);
          } else {
            Vec3 b0{(float)(side * ca), (float)ya, (float)za}, b1{(float)(side * cb), (float)yb, (float)zb};
            quad(c, t0, t1, b1, b0, wallC);
          }
          double inner = benches ? bw : 0;
          quad(c, {(float)(side * (ca - inner)), (float)ya, (float)za}, {(float)(side * (cb - inner)), (float)yb, (float)zb}, {0, (float)yb, (float)zb}, {0, (float)ya, (float)za}, soleC);
        }
      }
      // forward wall (and aft wall unless the transom is open)
      auto endWall = [&](double sv) {
        double cc = std::min(cw, H.halfB(sv) * 0.86), y0 = soleY(sv);
        // (a cockpit that runs to the stern has its aft wall on the transom itself: keep it a finger's width inside,
        // following the rake - lying in the same plane the two flickered through each other on a painted hull)
        double zr = std::tan(lk.transomRake * D2R), sh0 = H.sheer(0);
        auto zw = [&](double y) { return (float)(sv < 0.02 ? H.z(sv) - zr * (sh0 - y) - 0.025 : H.z(sv)); };
        for (int side : {1, -1}) quad(c, {0, (float)y0, zw(y0)}, {(float)(side * cc), (float)y0, zw(y0)}, {(float)(side * cc), (float)deckY(sv, cc), zw(deckY(sv, cc))}, {0, (float)deckY(sv, 0), zw(deckY(sv, 0))}, wallC);
      };
      endWall(cs1); if (!(lk.openTransom && cs0 < 0.003)) endWall(cs0);
      // (nothing of the well may stand aft of a raked transom: the sole and the bench ends used to poke through it low down)
      if (cs0 < 0.02 && !cat) {
        double zr = std::tan(lk.transomRake * D2R), sh0 = H.sheer(0), z0 = H.z(0);
        for (size_t k = 0; k + 8 < c.v.size(); k += 9) { float lim = (float)(z0 - zr * (sh0 - c.v[k + 1]) - 0.025); if (c.v[k + 2] > lim) c.v[k + 2] = lim; }
      }
      out.append(c);
      // coamings and winches on keelboats
      if (!dinghy && lk.deck != "flush") {
        Geom cm; double ch = 0.06 + 0.012 * S.loa;
        for (size_t i = 0; i + 1 < cs.size(); i++) {
          double sa = cs[i], sb = cs[i + 1]; if (sa < cs0 + 0.25 * (cs1 - cs0)) continue;
          double ca = std::min(cw, H.halfB(sa) * 0.86), cb = std::min(cw, H.halfB(sb) * 0.86);
          for (int side : {1, -1}) {
            Vec3 a0{(float)(side * (ca + 0.03)), (float)deckY(sa, ca), (float)H.z(sa)}, b0{(float)(side * (cb + 0.03)), (float)deckY(sb, cb), (float)H.z(sb)};
            quad(cm, a0, b0, b0 + Vec3{0, (float)ch, 0}, a0 + Vec3{0, (float)ch, 0}, deckC);
          }
        }
        out.append(cm);
      }
      if (!dinghy) {
        int nw = big ? 2 : 1; double wr = 0.06 + 0.006 * S.loa;
        for (int k = 0; k < nw; k++) {
          double sv = cs0 + (cs1 - cs0) * (0.78 - 0.22 * k), cc = std::min(cw, H.halfB(sv) * 0.86) + wr + 0.06;
          for (int side : {1, -1}) {
            double y = deckY(sv, cc) + 0.02;
            if (side > 0) F.winches.push_back({(float)cc, (float)(y + wr * 1.9), (float)H.z(sv)});
            out.append(cylinder((float)(wr * 0.85), (float)wr, (float)(wr * 1.6), 12, steel, {(float)(side * cc), (float)(y + wr * 0.8), (float)H.z(sv)}));
            out.append(cylinder((float)(wr * 0.55), (float)(wr * 0.6), (float)(wr * 0.5), 10, black, {(float)(side * cc), (float)(y + wr * 1.85), (float)H.z(sv)}));
          }
        }
        // traveller bar across the cockpit
        if (lk.steer != "twinwheel" || true) {
          double sv = big ? cs0 + (cs1 - cs0) * 0.55 : cs0 + (cs1 - cs0) * 0.45, cc = std::min(cw, H.halfB(sv) * 0.86);
          out.append(box({(float)(cc * 1.8), 0.04f, 0.06f}, steel, {0, (float)(soleY(sv) + (deckY(sv, 0) - soleY(sv)) * 0.6), (float)H.z(sv)}));
        }
      }
      // dinghies: centreboard trunk and thwart in open cockpits
      if (dinghy && (S.keelType == "centre" || S.keelType == "dagger") && lk.deck == "open") {
        double kz = -S.keel.x, ch = S.keel.chord * (S.keelType == "centre" ? 1.3 : 0.6);
        double sv = clampd(0.5 - kz / S.loa, 0, 1), y0 = soleY(sv), top = y0 + std::min(0.32, cdepth * 0.75);
        out.append(box({0.07f, (float)(top - y0), (float)ch}, deckC * 0.95f, {0, (float)((top + y0) / 2), (float)kz}));
        if (S.keelType == "centre") {
          double tz = kz - ch * 0.6, tv = clampd(0.5 - tz / S.loa, 0, 1), cc = std::min(cw, H.halfB(tv) * 0.86);
          out.append(box({(float)(cc * 2), 0.04f, 0.22f}, deckC * 0.95f, {0, (float)top, (float)tz}));
        }
      }
    }
    // ---- cabin / cuddy / doghouse
    if (lk.cabin) {
      double s1 = cabS1, s0 = std::max(cabS0, hasCock ? std::min(cs1, s1 - 0.05) : cabS0);
      if (s0 > s1 - 0.04) s0 = s1 - 0.04;
      Geom cb; const int N = 14; double h = lk.cabH; bool dog = lk.cabStyle == "doghouse";
      Vec3 sideC = deckC * 0.97f, topC = nonskidC, glass = hexColor(0x1a232c);
      struct P { double z, wb, wt, yb, yt; };
      std::vector<P> ps;
      for (int i = 0; i <= N; i++) {
        double sv = s0 + (s1 - s0) * i / N, f = (double)i / N;   // 0 aft .. 1 front
        double b = H.halfB(sv), wb = std::min(b * lk.cabW * 1.0, b - 0.12);
        double hh = h * (dog ? (f < 0.45 ? 1.0 : 1.0 - 0.55 * sstep(0.45, 0.75, f)) : 1.0);
        hh *= std::pow(clampd((1 - f) / 0.22, 0, 1), 0.55) * 0.92 + 0.08;
        double yb = deckY(sv, wb), yt = deckY(sv, 0) + hh;
        ps.push_back({H.z(sv), wb, std::max(0.05, wb - 0.22 * hh - 0.03), yb, std::max(yb + 0.01, yt)});
      }
      for (int i = 0; i < N; i++) {
        P a = ps[i], b = ps[i + 1];
        for (int side : {1, -1}) {
          quad(cb, {(float)(side * a.wb), (float)a.yb, (float)a.z}, {(float)(side * b.wb), (float)b.yb, (float)b.z}, {(float)(side * b.wt), (float)b.yt, (float)b.z}, {(float)(side * a.wt), (float)a.yt, (float)a.z}, sideC);
          quad(cb, {(float)(side * a.wt), (float)a.yt, (float)a.z}, {(float)(side * b.wt), (float)b.yt, (float)b.z}, {0, (float)(b.yt + 0.02), (float)b.z}, {0, (float)(a.yt + 0.02), (float)a.z}, topC);
          // windows: band along the side in the middle of the cabin
          double fa = (double)i / N, fb = (double)(i + 1) / N;
          if (fa > 0.12 && fb < (dog ? 0.62 : 0.8) && a.yt - a.yb > 0.14) {
            auto pt = [&](const P& p, double t) { double w = p.wb + (p.wt - p.wb) * t; return Vec3{(float)(side * (w + 0.01)), (float)(p.yb + (p.yt - p.yb) * t), (float)p.z}; };
            quad(cb, pt(a, 0.35), pt(b, 0.35), pt(b, 0.72), pt(a, 0.72), glass);
          }
        }
      }
      // aft face (companionway) and front face
      for (int e : {0, N}) {
        P p = ps[e]; Vec3 col = e == 0 ? sideC : sideC;
        for (int side : {1, -1}) quad(cb, {0, (float)p.yb, (float)p.z}, {(float)(side * p.wb), (float)p.yb, (float)p.z}, {(float)(side * p.wt), (float)p.yt, (float)p.z}, {0, (float)(p.yt + 0.02), (float)p.z}, col);
      }
      if (h > 0.2) {  // companionway hatch opening (dark) and sliding hatch
        P p = ps[0]; double hw = std::min(0.32, p.wt * 0.6);
        quad(cb, {(float)-hw, (float)(p.yb + 0.03), (float)(p.z + 0.006)}, {(float)hw, (float)(p.yb + 0.03), (float)(p.z + 0.006)}, {(float)hw, (float)(p.yt - 0.03), (float)(p.z + 0.006)}, {(float)-hw, (float)(p.yt - 0.03), (float)(p.z + 0.006)}, glass);
      }
      if (dog) {  // sloped front windows of the doghouse
        int i0 = (int)(N * 0.45), i1 = (int)(N * 0.72);
        for (int i = i0; i < i1; i++) {
          P a = ps[i], b = ps[i + 1];
          quad(cb, {(float)-a.wt * 0.9f, (float)(a.yt + 0.025), (float)a.z}, {(float)a.wt * 0.9f, (float)(a.yt + 0.025), (float)a.z}, {(float)b.wt * 0.9f, (float)(b.yt + 0.025), (float)b.z}, {(float)-b.wt * 0.9f, (float)(b.yt + 0.025), (float)b.z}, glass);
        }
      }
      out.append(cb);
      // foredeck hatch
      double hv = std::min(0.92, s1 + 0.08); double hb = std::min(0.32, H.halfB(hv) * 0.45);
      if (!dinghy && S.loa > 7) out.append(box({(float)(hb * 2), 0.06f, (float)(hb * 2)}, glass * 1.4f, {0, (float)(deckY(hv, 0) + 0.03), (float)H.z(hv)}));
    }
    // ---- lifelines, pulpit and pushpit
    if (lk.lifelines) {
      Geom ll; double hgt = 0.62; std::vector<Vec3> top[2];
      int n = std::max(3, (int)(S.loa * 0.8 / 2.0));
      for (int k = 0; k <= n; k++) {
        double sv = 0.04 + 0.82 * k / n;
        for (int si = 0; si < 2; si++) {
          int side = si ? -1 : 1; double b = H.halfB(sv) * 0.95, y = H.sheer(sv);
          Vec3 a{(float)(side * b), (float)y, (float)H.z(sv)}, t{(float)(side * b * 0.98), (float)(y + hgt), (float)H.z(sv)};
          ll.append(sparBetween(a, t, 0.014f, steel, 6)); top[si].push_back(t);
        }
      }
      for (int si = 0; si < 2; si++) {
        for (size_t k = 0; k + 1 < top[si].size(); k++) { ll.append(sparBetween(top[si][k], top[si][k + 1], 0.005f, wire, 4)); ll.append(sparBetween(top[si][k] - Vec3{0, (float)(hgt * 0.45), 0}, top[si][k + 1] - Vec3{0, (float)(hgt * 0.45), 0}, 0.004f, wire, 4)); }
        // pulpit: from the forward stanchion to the bow
        Vec3 bow{0, (float)(H.sheer(1) + hgt * 0.8), (float)(H.z(1) + 0.3)};
        ll.append(sparBetween(top[si].back(), bow, 0.014f, steel, 6));
        ll.append(sparBetween(bow, {0, (float)H.sheer(0.98), (float)(H.z(0.98))}, 0.014f, steel, 6));
        // pushpit corner
        Vec3 pc{(float)((si ? -1 : 1) * H.halfB(0.0) * 0.8), (float)(H.sheer(0) + hgt), (float)(H.z(0) - 0.15)};
        ll.append(sparBetween(top[si].front(), pc, 0.014f, steel, 6)); ll.append(sparBetween(pc, pc - Vec3{0, (float)hgt, 0}, 0.014f, steel, 6));
      }
      out.append(ll);
    }
  }

  // ---------------- appendages
  double rootY = [&](double z) { double sv = clampd(0.5 - z / S.loa, 0, 1); return H.keelY(sv); }(-S.keel.x);
  if (cat) rootY = 0;
  if (S.keelType != "hull") {
    double kz = -S.keel.x, span = S.keel.span, ch = S.keel.chord;
    bool board = S.hasBoard();
    if (board) {  // centreboard / daggerboard: thin, nearly rectangular
      out.append(foilBlade(0, rootY + 0.02, kz - ch / 2, ch, rootY - span, kz - ch / 2 + ch * 0.12, ch * 0.92, 0.08, foilC));
      if (S.keelType == "dagger") out.append(foilBlade(0, deckY(clampd(0.5 + S.keel.x / S.loa, 0, 1), 0) + 0.12, kz - ch / 2, ch, rootY + 0.02, kz - ch / 2, ch, 0.08, foilC));  // head above the deck
    } else if (S.keelType == "bulb") {
      double cr = ch * 1.08, ct = ch * 0.85, sweep = span * 0.12;
      double tipY = rootY - span;
      out.append(foilBlade(0, rootY + 0.03, kz - cr * 0.45, cr, tipY + 0.05, kz - cr * 0.45 + sweep, ct, 0.1, foilC));
      double vb = std::max(0.002, S.ballast * 0.7 / 11340.0), d = std::cbrt(vb * 4 / (PI * 6.0)), Lb = std::max(6 * d, ch * 2.2);
      out.append(bulbGeom(0, tipY, kz - ct * 0.45 + sweep - Lb * 0.32, Lb, d * 0.62, foilC, 0.75));
    } else {  // fin keel: swept trapezoid
      bool longK = S.id == "etchells";
      double cr = ch * (longK ? 1.35 : 1.3), ct = ch * (longK ? 0.55 : 0.62), sweep = span * (longK ? 0.95 : 0.6);
      out.append(foilBlade(0, rootY + 0.03, kz - cr * 0.5, cr, rootY - span, kz - cr * 0.5 + sweep, ct, 0.12, foilC));
    }
  }
  if (lk.foils == "chistera") {  // Figaro 3 lifting foils: from the topsides, curving out and down
    double fz = -0.05 * S.loa, sv = clampd(0.5 - fz / S.loa, 0, 1), b = H.halfB(sv);
    for (int side : {1, -1}) {
      Geom f; const int N = 10; double ch = 0.32;
      for (int i = 0; i <= N; i++) {
        double t = (double)i / N, a = t * PI * 0.62;
        double x = side * (b * 0.95 + std::sin(a) * 0.9), y = 0.18 - (1 - std::cos(a)) * 0.95 - t * 0.2;
        f.vert({(float)x, (float)y, (float)(fz - ch / 2 + t * 0.15)}, {0, 1, 0}, foilC); f.vert({(float)x, (float)y, (float)(fz + ch / 2 + t * 0.15)}, {0, 1, 0}, foilC);
      }
      for (int i = 0; i < N; i++) { uint32_t a = i * 2; f.tri(a, a + 2, a + 1); f.tri(a + 1, a + 2, a + 3); }
      f.computeNormals(); out.append(f);
    }
  }
  // rudders
  {
    double span = S.rudder.span, ch = S.rudder.chord;
    bool transom = lk.rudder == "transom" || cat;
    int count = cat ? 2 : lk.twinRudders ? 2 : 1;
    for (int k = 0; k < count; k++) {
      double xo = count == 2 ? (k ? -1 : 1) * (cat ? hsep : H.halfB(0.03) * 0.62) : 0;
      double cant = count == 2 && !cat ? (k ? -1 : 1) * 10 * D2R : 0;
      Geom rg; Geom& rOut = rudderSink ? rg : out;   // the renderer may want the blades separately, to turn them with the helm
      if (transom) {
        double zt = H.z(0) + 0.04 + (cat ? 0 : std::tan(lk.transomRake * D2R) * 0.0), top = (cat ? H.sheer(0) : deckY(0, 0)) + 0.06;
        double bot = H.transomBottom() - span * (dinghy ? 1.0 : 0.95);
        // stock/head on the transom and the blade below
        rOut.append(box({0.05f, (float)(top - H.transomBottom() + 0.05), (float)(ch * 0.55)}, dark, {(float)xo, (float)((top + H.transomBottom()) / 2), (float)(zt + ch * 0.2)}));
        rOut.append(foilBlade(xo, H.transomBottom() + 0.02, zt - ch * 0.05, ch, bot, zt + ch * 0.12, ch * 0.75, 0.1, foilC));
        if (rudderSink) { rudderSink->push_back(rg); rudderPivots.push_back({(float)xo, 0, (float)(zt + ch * 0.02)}); }
        // tiller forward over the deck (+ extension for dinghies)
        double tl = std::min(S.loa * (dinghy || cat ? 0.28 : 0.22), cat ? 1.0 : 2.2);
        Vec3 a{(float)xo, (float)(top + 0.04), (float)(zt + 0.02)}, b{(float)xo, (float)(top + (dinghy ? 0.1 : 0.05)), (float)(zt - tl)};
        if (cat) { b = Vec3{(float)xo * 0.6f, (float)(top + 0.05), (float)(zt - tl)}; }
        if (count == 2) out.append(sparBetween(a, b, dinghy || cat ? 0.018f : 0.03f, hexColor(cat ? 0xc9ced3 : 0x8b6b3d), 6));
        if (count == 2) { F.tillers = 2; if (k == 0) F.tillerTip = b; else { F.tillerPivot = b; out.append(sparBetween(F.tillerTip, b, 0.014f, hexColor(0xc9ced3), 5)); F.tillerTip = (F.tillerTip + b) * 0.5f; F.tillerPivot = F.tillerTip; } F.extLen = cat ? 2.2 : 1.2; }
        else { F.tillers = 1; F.tillerPivot = a; F.tillerTip = b; F.tillerR = dinghy ? 0.018 : 0.03; F.tillerCol = hexColor(0x8b6b3d); F.extLen = dinghy ? clampd(S.beam * 0.72, 0.6, 1.15) : 0.8; }
      } else {
        double rz = -S.rudder.x, sv = clampd(0.5 - rz / S.loa, 0, 1), ry = H.keelY(sv) + 0.04;
        if (count == 2) { rz = H.z(0.05); sv = 0.05; ry = std::min(0.0, H.keelY(sv)) + 0.05; }
        rOut.append(foilBlade(xo, ry, rz - ch * 0.25, ch, ry - span, rz - ch * 0.2, ch * 0.72, 0.11, foilC, cant));
        if (rudderSink) { rudderSink->push_back(rg); rudderPivots.push_back({(float)xo, 0, (float)(rz - ch * 0.22)}); }
      }
    }
    // tiller / wheels for inboard rudders
    if (!transom && !cat) {
      double rz = count == 2 ? H.z(0.05) : -S.rudder.x, sv = clampd(0.5 - rz / S.loa, 0, 1);
      double top = (hasCock && sv >= cs0 && sv <= cs1) ? soleY(sv) + 0.25 : deckY(sv, 0) + 0.06;
      if (lk.steer == "wheel" || lk.steer == "twinwheel") {
        bool twin = lk.steer == "twinwheel";
        double wsv = cs0 + (cs1 - cs0) * (twin ? 0.12 : 0.18), wz = H.z(wsv), sy = soleY(wsv);
        double R = std::min(twin ? 0.55 : 0.75, 0.3 + 0.035 * S.loa); if (!twin) R = std::min(R, cw * 0.75);
        for (int k = 0; k < (twin ? 2 : 1); k++) {
          double wx = twin ? (k ? -1 : 1) * std::min(cw * 0.55, H.halfB(wsv) * 0.5) : 0, cy = sy + R + 0.12;
          F.wheelC[k] = {(float)wx, (float)cy, (float)wz}; F.wheels = k + 1; F.wheelR = R;
          out.append(sparBetween({(float)wx, (float)sy, (float)(wz + 0.25)}, {(float)wx, (float)(cy - 0.05), (float)(wz + 0.1)}, 0.06f, steel, 8));  // pedestal
          for (int i = 0; i < 18; i++) {
            double a0 = 2 * PI * i / 18, a1 = 2 * PI * (i + 1) / 18;
            out.append(sparBetween({(float)(wx + std::cos(a0) * R), (float)(cy + std::sin(a0) * R), (float)wz}, {(float)(wx + std::cos(a1) * R), (float)(cy + std::sin(a1) * R), (float)wz}, 0.017f, steel, 5));
          }
          for (int i = 0; i < 3; i++) { double a = 2 * PI * i / 3 + 0.3; out.append(sparBetween({(float)wx, (float)cy, (float)wz}, {(float)(wx + std::cos(a) * R), (float)(cy + std::sin(a) * R), (float)wz}, 0.012f, steel, 4)); }
        }
      } else {
        for (int k = 0; k < count; k++) {
          double xo = count == 2 ? (k ? -1 : 1) * H.halfB(0.03) * 0.62 : 0;
          double tl = std::min(S.loa * 0.22, 2.0);
          Vec3 a{(float)xo, (float)top, (float)rz}, b{(float)(xo * 0.85), (float)(top + 0.12), (float)(rz - tl)};
          if (count == 2) { out.append(sparBetween(a, b, 0.032f, hexColor(lk.carbon ? 0x1c1d20 : 0x8b6b3d), 6)); F.tillers = 2; F.tillerTip = F.tillerPivot = Vec3{0, b.y + 0.02f, (float)(rz - 0.4)}; F.extLen = 1.2; }
          else { F.tillers = 1; F.tillerPivot = a; F.tillerTip = b; F.tillerR = 0.032; F.tillerCol = hexColor(lk.carbon ? 0x1c1d20 : 0x8b6b3d); F.extLen = 0.9; }
        }
        if (count == 2) out.append(sparBetween({(float)(H.halfB(0.03) * 0.53), (float)(top + 0.1), (float)(rz - 0.4)}, {(float)(-H.halfB(0.03) * 0.53), (float)(top + 0.1), (float)(rz - 0.4)}, 0.015f, black, 5));  // tiller bar
      }
    }
  }

  // ---------------- rig
  bool lateen = S.rig == "lateen", sprit = S.rig == "sprit";
  F.mastZ = -S.main.mastX;
  double mastS = clampd(0.5 + S.main.mastX / S.loa, 0, 1);
  F.mastBase = cat ? H.sheer(0.5) + 0.1 : deckY(mastS, 0);
  F.mastTop = F.mastBase + S.mastHeight;
  F.boomH = F.mastBase + (dinghy ? 0.7 : cat ? 0.45 : big ? 1.35 : 0.95);
  if (lateen) { F.mastTop = F.mastBase + 1.9; F.boomH = F.mastBase + 0.5; }
  if (sprit) { F.mastTop = F.mastBase + std::max(2.0, S.mastHeight); F.boomH = F.mastBase + 0.3; }
  F.hound = S.I > 0 ? std::min(F.mastTop, F.mastBase + S.I * (cat ? 0.92 : 1.0)) : F.mastTop * 0.88;
  F.boomLen = lateen ? 4.2 : S.main.foot;
  F.bowZ = H.z(1); F.bowY = H.sheer(1); F.sternZ = H.z(0);
  F.jibTackZ = -S.jib.tackX; F.jibTackY = (cat ? H.sheer(1) : deckY(clampd(0.5 + S.jib.tackX / S.loa, 0, 1), 0)) + 0.1;
  F.kiteTackZ = -S.kite.tackX; F.kiteTackY = F.bowY + 0.15;
  double md = dinghy ? 0.065 : 0.0125 * S.mastHeight + 0.02, mw = md * (lk.unstayed ? 1.0 : 0.62);
  if (lateen || sprit) { md = mw = 0.055; }
  F.mastDepth = md; F.mastWidth = mw;
  // mast: tapered above the hounds (and the whole way for unstayed masts)
  {
    double taperFrom = lk.unstayed ? F.mastBase + 0.3 * S.mastHeight : F.hound;
    out.append(ellipseTube(0, F.mastZ, F.mastBase - (dinghy ? 0.0 : 0.05), taperFrom, md, mw, md * (lk.unstayed ? 0.85 : 1.0), mw * (lk.unstayed ? 0.85 : 1.0), metal));
    out.append(ellipseTube(0, F.mastZ, taperFrom, F.mastTop, md * (lk.unstayed ? 0.85 : 1.0), mw * (lk.unstayed ? 0.85 : 1.0), md * 0.45, mw * 0.55, metal));
    if (lk.joint) out.append(ellipseTube(0, F.mastZ, F.mastBase + 2.85, F.mastBase + 2.95, md * 1.15, mw * 1.15, md * 1.15, mw * 1.15, hexColor(0x8a9097)));
    if (!lateen && !sprit && !cat) out.append(box({(float)(mw * 1.6), 0.05f, (float)(md * 2.4)}, black, {0, (float)(F.mastTop + 0.02), (float)F.mastZ}));  // masthead crane
  }
  if (!lk.unstayed && !lateen && !sprit) {
    double chX = cat ? hsep : H.halfB(mastS) * 0.9, chZ = F.mastZ + (cat ? 0.1 : 0.05 * S.loa * std::sin(lk.sweep * D2R) * 2.2);
    double chY = cat ? H.sheer(0.5) : H.sheer(mastS) + 0.03;
    int ns = lk.spreaders;
    std::vector<Vec3> tipsS, tipsP; std::vector<double> hs;
    for (int i = 0; i < ns; i++) {
      double h = F.mastBase + (F.hound - F.mastBase) * (i + 1) / (ns + 1.0);
      double len = chX * (1.0 - 0.28 * i) * 0.92 * (ns == 1 ? 0.95 : 1.0), sw = lk.sweep * D2R;
      for (int side : {1, -1}) {
        Vec3 r{(float)(side * mw * 0.5), (float)h, (float)F.mastZ}, tip{(float)(side * len * std::cos(sw)), (float)h, (float)(F.mastZ + len * std::sin(sw))};
        out.append(sparBetween(r, tip, (float)(0.012 + 0.0015 * S.loa), metal, 6));
        (side > 0 ? tipsS : tipsP).push_back(tip);
      }
      hs.push_back(h);
    }
    for (int side : {1, -1}) {
      Vec3 chain{(float)(side * chX), (float)chY, (float)chZ};
      std::vector<Vec3>& tips = side > 0 ? tipsS : tipsP;
      Vec3 prev{0, (float)F.hound, (float)F.mastZ};
      for (int i = (int)tips.size() - 1; i >= 0; i--) { out.append(sparBetween(prev, tips[i], 0.005f, wire, 4)); prev = tips[i]; }
      out.append(sparBetween(prev, chain, 0.005f, wire, 4));
      if (!tips.empty()) out.append(sparBetween({0, (float)(hs[0] - 0.08), (float)F.mastZ}, chain + Vec3{0, 0, (float)(cat ? 0 : 0.1)}, 0.005f, wire, 4));  // lowers
    }
    // forestay (furler on keelboats) and backstay
    Vec3 fs{0, (float)F.hound, (float)F.mastZ}, ft{0, (float)F.jibTackY, (float)F.jibTackZ};
    if (cat) {  // bridle to both bows
      Vec3 bri{0, (float)(H.sheer(1) + 0.3), (float)(H.z(1) + 0.6)};
      out.append(sparBetween(fs, bri, 0.005f, wire, 4));
      for (int side : {1, -1}) out.append(sparBetween(bri, {(float)(side * hsep), (float)H.sheer(1), (float)H.z(0.98)}, 0.005f, wire, 4));
    } else {
      out.append(sparBetween(fs, ft, !dinghy ? 0.018f : 0.004f, !dinghy ? hexColor(0x9aa0a6) : wire, 6));
      if (!dinghy) out.append(cylinder(0.07f, 0.07f, 0.12f, 12, black, {0, (float)(F.jibTackY + 0.08), (float)F.jibTackZ}));  // furler drum
      if (lk.backstay) out.append(sparBetween({0, (float)F.mastTop, (float)F.mastZ}, {0, (float)(deckY(0, 0) + 0.05), (float)(H.z(0) - 0.1)}, 0.005f, wire, 4));
    }
  }
  if (lk.sprit == "fixed" && S.bowsprit > 0) {
    Vec3 a{0, (float)(F.bowY + 0.05), (float)(F.bowZ + 0.6)}, b{0, (float)(F.bowY + 0.12), (float)(F.bowZ - S.bowsprit)};
    out.append(sparBetween(a, b, 0.045f, metal, 8));
  }
}

Geom buildBoom(const BoatSpec& S, const BoatLook& lk, const BoatFrame& F) {
  Vec3 metal = hexColor(lk.carbon ? 0x1c1d20 : 0xb9c0c7);
  bool lateen = S.rig == "lateen", sprit = S.rig == "sprit", dinghy = S.isDinghy();
  double L = F.boomLen, d0 = dinghy ? 0.06 : 0.05 + 0.006 * S.loa;
  Geom g;
  // boom: deeper in the middle, tapered at the ends
  const int N = 8;
  for (int i = 0; i < N; i++) {
    double z0 = L * i / N, z1 = L * (i + 1) / N, h0 = d0 * (0.7 + 0.3 * std::sin(PI * i / N)), h1 = d0 * (0.7 + 0.3 * std::sin(PI * (i + 1) / N));
    g.append(box({(float)(d0 * 0.62), (float)((h0 + h1) / 2), (float)(z1 - z0)}, metal, {0, 0, (float)((z0 + z1) / 2)}));
  }
  if (!lateen && !sprit && !S.isCat()) {  // vang down to the mast base
    double drop = F.boomH - F.mastBase - 0.15;
    if (drop > 0.2) g.append(sparBetween({0, 0, (float)(L * 0.28)}, {0, (float)-drop, (float)(F.mastDepth * 0.5 + 0.02)}, dinghy ? 0.012f : 0.03f, dinghy ? hexColor(0x202020) : metal, 6));
  }
  return g;
}

}  // namespace lfx

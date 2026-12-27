// LfxBoats: what the Godot scene needs to draw the fleet - static hull / rig meshes per boat, per-frame sail and crew
// meshes (written in place into the scene's ArrayMeshes), poses, wakes and spray, race marks with the committee boat's
// signal flags, and moored boats. Local boat frame: x starboard, y up from the waterline, z aft.
// Ported from the v1.7 renderer (BoatModel, World::drawWake) with the alpha-3 smoothing of the rig.
#include "lfx_common.h"
#include <array>
#include <memory>
#include <godot_cpp/variant/packed_byte_array.hpp>

#include "sim/boatmodel.h"
#include "sim/crew.h"
#include "sim/env.h"
#include "sim/geo.h"
#include <algorithm>
#include <cmath>
#include <functional>
#include <map>

namespace lfxg {
using namespace lfx;

namespace {
const float K_MAIN = 0.2f, K_JIB = 0.4f, K_KITE = 0.6f, K_INK = 0.8f, K_HARD = 1.0f;

// What the eye should see of a boat's rig: the sim's angles and flow, low-pass filtered so that gust noise, wave pitching
// and the instant a sheet limit takes over do not make the cloth twitch; flutter phases are integrated so a change of wind
// speed changes the rate, not the position, of the ripples.
struct Vis {
  bool init = false; double lastT = 0;
  double boom = 0, jib = 0, kite = 0, aM = 14, aJ = 14, aK = 14, aws = 5, awa = 0.5, sM = 1, sJ = 1, sK = 1;
  double flapPh = 0, kitePh = 0, tuftPh = 0, tellPh = 0;
  static double sideOf(double deg) { return clampd(deg / 2.5, -1, 1); }
  void snap(const Boat& b) {
    boom = b.boomAngle; jib = b.jibAngle; kite = b.kiteAngle; aM = b.alphaMain; aJ = b.alphaJib; aK = b.alphaKite; aws = b.aws; awa = b.awa;
    sM = sideOf(boom); sJ = sideOf(jib); sK = sideOf(kite); if (sM == 0) sM = 1; if (sJ == 0) sJ = 1; if (sK == 0) sK = 1; init = true;
  }
  void update(const Boat& b, double t) {
    double dt = t - lastT; lastT = t;
    if (!init || dt < 0 || dt > 0.6) { snap(b); return; }
    if (dt <= 0) return;
    auto k = [&](double tau) { return 1 - std::exp(-dt / tau); };
    double kAng = k(0.085), kAl = k(0.22), kW = k(0.45), kS = k(0.12);
    boom += (b.boomAngle - boom) * kAng; jib += (b.jibAngle - jib) * kAng; kite += (b.kiteAngle - kite) * kAng;
    aM += (b.alphaMain - aM) * kAl; aJ += (b.alphaJib - aJ) * kAl; aK += (b.alphaKite - aK) * kAl; aws += (b.aws - aws) * kW;
    awa += wrapPi(b.awa - awa) * kAl; awa = wrapPi(awa);
    sM += (sideOf(boom) - sM) * kS; sJ += (sideOf(jib) - sJ) * kS; sK += (sideOf(kite) - sK) * kS;
    double w = std::max(1.0, aws);
    flapPh = std::fmod(flapPh + dt * (7 + 2.4 * w), 2000 * PI); kitePh = std::fmod(kitePh + dt * (5 + 1.2 * w), 2000 * PI);
    tuftPh = std::fmod(tuftPh + dt * (9 + aws), 2000 * PI); tellPh = std::fmod(tellPh + dt * 26, 2000 * PI);
  }
};

// ---- tiny stroke font for sail numbers ----
const std::vector<std::vector<float>>& strokeGlyph(char ch) {
  static std::map<char, std::vector<std::vector<float>>> F = {
    {'0', {{0, 0, 2, 0, 2, 4, 0, 4, 0, 0}}}, {'1', {{1, 0, 1, 4}, {0.3f, 3.3f, 1, 4}}}, {'2', {{0, 4, 2, 4, 2, 2, 0, 2, 0, 0, 2, 0}}},
    {'3', {{0, 4, 2, 4, 2, 0, 0, 0}, {0.4f, 2, 2, 2}}}, {'4', {{0, 4, 0, 2, 2, 2}, {2, 4, 2, 0}}}, {'5', {{2, 4, 0, 4, 0, 2, 2, 2, 2, 0, 0, 0}}},
    {'6', {{2, 4, 0, 4, 0, 0, 2, 0, 2, 2, 0, 2}}}, {'7', {{0, 4, 2, 4, 0.8f, 0}}}, {'8', {{0, 0, 2, 0, 2, 4, 0, 4, 0, 0}, {0, 2, 2, 2}}},
    {'9', {{2, 2, 0, 2, 0, 4, 2, 4, 2, 0, 0, 0}}}, {'A', {{0, 0, 1, 4, 2, 0}, {0.5f, 2, 1.5f, 2}}}, {'C', {{2, 4, 0, 4, 0, 0, 2, 0}}},
    {'N', {{0, 0, 0, 4, 2, 0, 2, 4}}}, {'S', {{2, 4, 0, 4, 0, 2, 2, 2, 2, 0, 0, 0}}}, {'U', {{0, 4, 0, 0, 2, 0, 2, 4}}},
    {'G', {{2, 4, 0, 4, 0, 0, 2, 0, 2, 2, 1, 2}}}, {'B', {{0, 0, 0, 4, 1.6f, 4, 1.6f, 2, 0, 2}, {1.6f, 2, 2, 2, 2, 0, 0, 0}}}, {'R', {{0, 0, 0, 4, 2, 4, 2, 2, 0, 2, 2, 0}}},
    {'E', {{2, 4, 0, 4, 0, 0, 2, 0}, {0, 2, 1.5f, 2}}}, {'I', {{1, 0, 1, 4}}}, {'T', {{0, 4, 2, 4}, {1, 4, 1, 0}}}, {'L', {{0, 4, 0, 0, 2, 0}}}};
  static const std::vector<std::vector<float>> none;
  auto it = F.find(ch); return it == F.end() ? none : it->second;
}
void sailText(Geom& g, const std::string& txt, const std::function<Vec3(double, double)>& f, double u0, double u1, double v0, double v1, double side, bool mirror, Vec3 col) {
  int n = (int)txt.size(); if (!n) return;
  double cw = (u1 - u0) / n, gw = cw * 0.62, gh = v1 - v0, lw = std::min(gw, gh) * 0.09;
  for (int k = 0; k < n; k++) {
    double cu = u0 + cw * (k + 0.5);
    for (auto& st : strokeGlyph(txt[k]))
      for (size_t i = 0; i + 3 < st.size(); i += 2) {
        double ua = cu + (st[i] - 1) / 2 * gw, va = v0 + st[i + 1] / 4 * gh, ub = cu + (st[i + 2] - 1) / 2 * gw, vb = v0 + st[i + 3] / 4 * gh;
        if (mirror) { ua = u0 + u1 - ua; ub = u0 + u1 - ub; }
        double du = ub - ua, dv = vb - va, l = std::max(1e-6, std::hypot(du, dv)), pu = -dv / l * lw, pv = du / l * lw * 1.6;
        Vec3 p[4] = {f(ua + pu, va + pv), f(ub + pu, vb + pv), f(ub - pu, vb - pv), f(ua - pu, va - pv)};
        Vec3 nn = (p[1] - p[0]).cross(p[3] - p[0]).norm() * (float)(0.012 * side);
        uint32_t a = g.vert(p[0] + nn, {0, 1, 0}, col), b2 = g.vert(p[1] + nn, {0, 1, 0}, col), c = g.vert(p[2] + nn, {0, 1, 0}, col), d = g.vert(p[3] + nn, {0, 1, 0}, col);
        g.tri(a, b2, c); g.tri(a, c, d);
      }
  }
}
double boomLiftOf(const Boat& b, double boomDeg) {
  if (b.spec->rig == "lateen") return 0;
  double eased = clampd((std::fabs(boomDeg) - 15) / 45, 0, 1), load = clampd(b.aws / 9, 0, 1.2);
  return (1 - b.vang) * eased * load * 7 * D2R;
}

// The sails, telltales, wind indicators and the moving spars of one boat for this instant.
void shapeSails(const Boat& b, const Vis& V, const BoatFrame& F, const BoatLook& look, Geom& g, std::vector<float>& uvk) {
  const BoatSpec& S = *b.spec; const double mastZ = F.mastZ, mastTop = F.mastTop;
  auto sync = [&](float kind) { size_t n = g.v.size() / 9; while (uvk.size() < n * 3) { uvk.push_back(0); uvk.push_back(0); uvk.push_back(kind); } };
  auto addSail = [&](int nu, int nv, float kind, const std::function<Vec3(double, double)>& f, const std::function<Vec3(double, double)>& cf) {
    sync(K_HARD);
    uint32_t base = (uint32_t)(g.v.size() / 9);
    for (int j = 0; j <= nv; j++) for (int i = 0; i <= nu; i++) { double u = (double)i / nu, v = (double)j / nv; g.vert(f(u, v), {0, 1, 0}, cf(u, v)); uvk.push_back((float)u); uvk.push_back((float)v); uvk.push_back(kind); }
    for (int j = 0; j < nv; j++) for (int i = 0; i < nu; i++) { uint32_t a = base + j * (nu + 1) + i, c = a + nu + 1; g.tri(a, a + 1, c); g.tri(a + 1, c + 1, c); }
  };
  bool cat = S.isCat(), lateen = S.rig == "lateen", sprit = S.rig == "sprit";
  Vec3 cloth = hexColor(S.sailColor), clothB = cloth;
  if (look.cloth == "laminate") { cloth = hexColor(0x5a5e63); clothB = hexColor(0x8d8f8c); }
  else if (look.cloth == "dark") { cloth = hexColor(0x26292d); clothB = hexColor(0x3a3d42); }
  else if (look.cloth == "mylar") { cloth = hexColor(0xe7e2cf); clothB = hexColor(0xd2cdb8); }
  auto sailFn = [&](bool isMain) {
    const SailSpec& sail = isMain ? S.main : S.jib;
    double alpha = isMain ? V.aM : V.aJ, ang = (isMain ? V.boom : V.jib) * D2R, side = isMain ? V.sM : V.sJ;
    double limDeg = sail.minAngle + (isMain ? b.mainSheet : b.jibSheet) * (sail.maxAngle - sail.minAngle);
    double over = limDeg - std::fabs(V.awa) * R2D;
    double flog = std::max(clampd(-alpha / 6, 0, 1), clampd(over / 9, 0, 1)), lift = clampd((5 - alpha) / 5, 0, 1);
    double aws = std::max(1.0, V.aws), flapPh = V.flapPh + (isMain ? 0.0 : 1.7);
    bool stayed = S.rig != "cat" && S.rig != "lateen" && S.rig != "sprit", bendy = !stayed || look.backstay;
    double draftPos = isMain ? 0.47 - 0.09 * b.cunningham + 0.03 * (1 - b.backstay) : 0.40 - 0.03 * b.cunningham + 0.04 * (b.jibLead - 0.5);
    double camber = (isMain ? 0.085 : 0.105) * (0.55 + 0.45 * b.flat) * (1 - 0.75 * flog);
    double footK = isMain ? 1.2 - 0.5 * b.outhaul : 1.15 - 0.3 * b.jibLead;
    double bend = isMain && bendy ? clampd(stayed ? b.backstay : 0.65 * b.vang + 0.35 * b.cunningham, 0, 1) : 0;
    double pw = std::log(0.5) / std::log(draftPos);
    double jibHead = F.hound - (cat ? 0.1 : 0.15);
    Vec3 tack = isMain ? Vec3{0, (float)(F.boomH + 0.03), (float)(mastZ + F.mastDepth * 0.5)} : Vec3{0, (float)(F.jibTackY + (S.isDinghy() ? 0.05 : 0.12)), (float)F.jibTackZ};
    Vec3 head = isMain ? Vec3{0, (float)(mastTop - (cat ? 0.05 : 0.12)), (float)(mastZ + F.mastDepth * 0.5)} : Vec3{0, (float)jibHead, (float)(mastZ - F.mastDepth * 0.6)};
    double foot = isMain ? F.boomLen * 0.97 : sail.foot;
    double twistMax = (isMain ? 6 + 14 * b.twist : 5 + 12 * b.jibLead) * D2R;
    if (!isMain) ang -= side * b.barber * 3.5 * D2R;
    double headW = isMain ? look.mainHead : 0.0, roach = isMain ? look.mainRoach : 0.0, luffLen = (head - tack).length();
    double lift0 = isMain ? boomLiftOf(b, V.boom) : 0;
    double leechFl = clampd((b.twist - 0.65) / 0.35, 0, 1) * clampd(aws / 6, 0, 1) * (1 - flog);
    double backwind = isMain && S.jib.present ? clampd((V.aJ - V.aM - 10) / 10, 0, 1) * (1 - flog) * (1 - lift) : 0;
    double cunn = b.cunningham;
    // The surface is sampled row by row (v up the luff, u along the chord): terms of v alone are cached per row and
    // terms of u alone in a small table, so a vertex costs a few multiplies instead of three pow, an exp and 8 sin.
    struct RowC { double v = -1, chord, dx, dz, vk, y0, lpx, lpz, sinB, wleech, liftY; };
    struct ColC { double u = -1, su, inB, ex, u6, sinU; };
    auto row = std::make_shared<RowC>(); auto cols = std::make_shared<std::array<ColC, 64>>();
    const double ph = flapPh, sph13 = std::sin(ph * 1.3);
    const double reach = 0.05 + 0.55 * lift * lift, rinv = 1.0 / std::max(0.02, reach);
    return std::function<Vec3(double, double)>([=](double u, double v) {
      RowC& R = *row;
      if (v != R.v) {
        R.v = v;
        Vec3 lp = tack + (head - tack) * (float)v;
        if (bend > 0) lp.z -= (float)(bend * 0.022 * luffLen * std::sin(PI * v));
        double chord;
        if (!isMain) chord = foot * (1 - v) * (1 - 0.06 * v);
        else if (sprit) chord = foot * (1 - 0.12 * v);
        else chord = foot * ((1 - v) * (1 - 0.06 * v) + headW * v * std::sqrt(v) + roach * std::sin(PI * std::pow(v, 0.85)) * (1 - 0.35 * v));
        double a = ang + side * twistMax * v * v;
        double vk = 1 + 0.2 * v;
        vk *= 1 + (footK - 1) * (1 - v) * (1 - v);
        vk *= 1 - 0.35 * bend * v;
        vk *= 1 - 0.25 * cunn * v * v;
        R.chord = chord; R.dx = std::sin(a); R.dz = std::cos(a); R.vk = vk; R.lpx = lp.x; R.lpz = lp.z;
        R.y0 = lp.y; R.liftY = isMain ? std::sin(lift0) * (1 - v) * (1 - v) : 0;
        R.sinB = backwind > 0 ? std::sin(PI * std::min(1.0, v * 1.3 + 0.1)) : 0;
        R.wleech = std::sin(ph * 1.3 + v * 9) * 0.03 * leechFl * v; (void)sph13;
      }
      ColC& C = (*cols)[(size_t)(u * 997.0) & 63];
      if (C.u != u) {
        C.u = u; C.su = std::sin(PI * std::pow(std::max(u, 1e-6), pw));
        double ib = 1 - std::min(1.0, u * rinv); C.inB = ib * ib;
        C.ex = backwind > 0 ? std::exp(-u * 7) : 0; double u3 = u * u * u; C.u6 = u3 * u3; C.sinU = std::sin(PI * u);
      }
      double chord = R.chord, c = chord * u;
      double off = camber * chord * C.su * R.vk;
      double bubble = lift * C.inB * (1 - flog);
      off *= 1 - 1.6 * bubble;
      if (backwind > 0) off *= 1 - 1.4 * backwind * C.ex * R.sinB;
      if (bubble > 1e-4 || flog > 1e-4) {
        double rip = std::sin(ph + u * 9 - v * 4) * 0.5 + std::sin(ph * 1.61 - u * 13 + v * 7) * 0.5;
        off += rip * chord * (0.05 * bubble + 0.1 * flog * C.sinU * (0.5 + u));
      }
      off += R.wleech * chord * C.u6;
      double y = R.y0 - (isMain ? 0 : u * 0.02) + c * R.liftY;
      return Vec3{(float)(R.lpx + R.dx * c + R.dz * off * side), (float)y, (float)(R.lpz + R.dz * c - R.dx * off * side)};
    });
  };
  auto clothCol = [&](bool) {
    return std::function<Vec3(double, double)>([=](double u, double v) -> Vec3 {
      if (look.cloth == "laminate" || look.cloth == "dark") return std::fmod(u * 5 + v * 2, 2.0) < 1.0 ? cloth : clothB;
      return cloth;
    });
  };
  auto battens = [&](const std::function<Vec3(double, double)>& f, int n, bool full, int sideFlag) {
    Vec3 bc = look.cloth == "dacron" || look.cloth == "mylar" ? cloth * 0.82f : cloth * 1.35f;
    for (int k = 1; k <= n; k++) {
      double v = (double)k / (n + 1) * (1.0 + 0.03 * k) * 0.92; if (v > 0.97) continue;
      double u0 = full ? 0.04 : 0.72 - 0.06 * (k == n), u1 = 0.985;
      Vec3 a = f(u0, v), c = f(u1, v), up = (f(u0, std::min(1.0, v + 0.01)) - a).norm() * 0.03f;
      Vec3 nrm = (c - a).cross(up).norm() * (float)(0.01 * sideFlag);
      uint32_t i0 = g.vert(a - up + nrm, {0, 1, 0}, bc), i1 = g.vert(c - up + nrm, {0, 1, 0}, bc), i2 = g.vert(c + up + nrm, {0, 1, 0}, bc), i3 = g.vert(a + up + nrm, {0, 1, 0}, bc);
      g.tri(i0, i1, i2); g.tri(i0, i2, i3);
    }
  };
  auto telltales = [&](const std::function<Vec3(double, double)>& f, double alpha0, double u, std::initializer_list<double> vs, bool leech, double twistDeg) {
    double len = std::max(0.14, 0.12 * std::sqrt(S.loa / 4)), w = len * 0.13;
    for (double v : vs) {
      double alpha = alpha0 - twistDeg * v * v * 0.6 + 3 * v;
      Vec3 P = f(u, v), T = (f(std::min(1.0, u + 0.03), v) - f(std::max(0.0, u - 0.03), v)).norm(), U = (f(u, std::min(1.0, v + 0.03)) - f(u, std::max(0.0, v - 0.03))).norm();
      Vec3 mid = (f(0, v) + f(1, v)) * 0.5f, Lw = (f(0.45, v) - mid); if (Lw.length() < 1e-4) Lw = T.cross(U); Lw = Lw.norm();
      for (int sgn_ : {1, -1}) {
        double k = leech ? clampd((alpha - 18) / 8 + (0.3 - b.twist) * 1.5, 0, 1) : sgn_ < 0 ? clampd((6 - alpha) / 6, 0, 1) : clampd((alpha - 20) / 10, 0, 1);
        double wig = std::sin(V.tellPh + v * 11 + sgn_) * (0.15 + 0.6 * k);
        Vec3 dir = (T * (float)(1 - k) + U * (float)((sgn_ < 0 && !leech ? 0.8 : -0.7) * k) + Lw * (float)(wig * sgn_)).norm();
        Vec3 base = P + Lw * (float)(0.012 * sgn_), Wd = U * (float)w, mid2 = base + dir * (float)(len * 0.5), tip = base + (dir + Lw * (float)(0.3 * wig * sgn_)).norm() * (float)len;
        Vec3 col = hexColor(sgn_ > 0 ? 0x1f9d4c : 0xd0262b);
        uint32_t i0 = (uint32_t)(g.v.size() / 9);
        g.vert(base, {0, 1, 0}, col); g.vert(base + Wd, {0, 1, 0}, col); g.vert(mid2, {0, 1, 0}, col); g.vert(mid2 + Wd, {0, 1, 0}, col); g.vert(tip, {0, 1, 0}, col); g.vert(tip + Wd, {0, 1, 0}, col);
        g.tri(i0, i0 + 1, i0 + 2); g.tri(i0 + 1, i0 + 3, i0 + 2); g.tri(i0 + 2, i0 + 3, i0 + 4); g.tri(i0 + 3, i0 + 5, i0 + 4);
      }
    }
  };
  Vec3 sparC = hexColor(look.carbon ? 0x1c1d20 : 0xb9c0c7);
  std::string num = b.sailNo; { auto sp = num.find(' '); if (sp != std::string::npos) num = num.substr(sp + 1); }
  if (lateen) {
    double ang = V.boom * D2R, side = V.sM, alpha = V.aM;
    double lift = clampd((5 - alpha) / 5, 0, 1), flog = clampd(-alpha / 6, 0, 1), fl = std::max(lift * 0.6, flog), flapPh = V.flapPh;
    Vec3 tackP{0, (float)(F.mastBase + 0.45), (float)(mastZ - 1.2)};
    double boomL = 4.2, yardL = 4.6, yardA = 62 * D2R;
    std::function<Vec3(double, double)> lf = [=](double u, double v) {
      double dx = std::sin(ang), dz = std::cos(ang);
      Vec3 clew{(float)(tackP.x + dx * boomL), tackP.y, (float)(tackP.z + dz * boomL)};
      Vec3 peak{(float)(tackP.x + dx * yardL * std::cos(yardA)), (float)(tackP.y + yardL * std::sin(yardA)), (float)(tackP.z + dz * yardL * std::cos(yardA))};
      Vec3 pnt = tackP + (clew - tackP) * (float)(u * (1 - v)) + (peak - tackP) * (float)v;
      double shape = 4 * u * (1 - u) * (1 - v) * (0.6 + 0.8 * v);
      double rip = std::sin(flapPh + u * 9 - v * 4) * 0.5 + std::sin(flapPh * 1.61 - u * 13 + v * 7) * 0.5;
      double off = (0.25 * (1 - 0.8 * fl) + rip * 0.1 * fl) * shape * side;
      return Vec3{(float)(pnt.x + dz * off), pnt.y, (float)(pnt.z - dx * off)};
    };
    addSail(16, 12, K_MAIN, lf, [&](double, double) -> Vec3 { return cloth; });
    if (!num.empty()) { sailText(g, num, lf, 0.25, 0.7, 0.42, 0.52, 1, false, hexColor(0x1b2a3a)); sailText(g, num, lf, 0.25, 0.7, 0.30, 0.40, -1, true, hexColor(0x1b2a3a)); }
    sync(K_INK);
    telltales(lf, alpha, 0.12, {0.2, 0.42}, false, 6);
    sync(K_INK);
  } else {
    auto mf = sailFn(true);
    addSail(12, 20, K_MAIN, mf, clothCol(true));
    battens(mf, look.battens, look.fullBattens, 1); battens(mf, look.battens, look.fullBattens, -1);
    if (!num.empty() && S.main.area > 4) {
      double luffLen = mastTop - F.boomH, hgt = clampd(0.055 * luffLen, 0.3, 0.75), dv = hgt / luffLen;
      double uw = std::min(0.75, num.size() * hgt * 0.95 / std::max(0.5, S.main.foot * 0.6));
      Vec3 ink = look.cloth == "dark" || look.cloth == "laminate" ? hexColor(0xe8e8e8) : hexColor(0x1b2a3a);
      sailText(g, num, mf, 0.15, 0.15 + uw, 0.6, 0.6 + dv, 1, false, ink);
      sailText(g, num, mf, 0.15, 0.15 + uw, 0.6 - dv * 1.5, 0.6 - dv * 0.5, -1, true, ink);
    }
    sync(K_INK);
    if (S.jib.present) addSail(10, 14, K_JIB, sailFn(false), clothCol(false));
    if (S.jib.present) telltales(sailFn(false), V.aJ, 0.07, {0.25, 0.5, 0.72}, false, 5 + 12 * b.jibLead);
    else telltales(mf, V.aM, 0.07, {0.3, 0.55}, false, 6 + 14 * b.twist);
    if (S.main.area > 4) telltales(mf, V.aM, 0.985, {0.35, 0.6, 0.82}, true, 6 + 14 * b.twist);
    sync(K_INK);
    if (sprit) { Vec3 lo{0, (float)(F.boomH + 0.55), (float)(mastZ + 0.03)}, peak = mf(0.97, 0.98); g.append(sparBetween(lo, peak, 0.018f, hexColor(0xb9c0c7), 6)); }
  }
  {  // masthead wind vane and shroud tufts
    double awa = V.awa, fs = std::sin(awa), fc = std::cos(awa);
    Vec3 from{(float)fs, 0, (float)-fc}, flow = from * -1.0f;
    double droop = clampd(1.2 / std::max(0.5, V.aws), 0, 0.9);
    Vec3 blk = hexColor(0x1c1c1c), red = hexColor(0xd0262b);
    float vl = (float)(S.isDinghy() ? 0.32 : 0.55); Vec3 top{0, (float)(mastTop + 0.05), (float)(mastZ + F.mastDepth * 0.5)};
    g.append(sparBetween(top, top + Vec3{0, vl * 0.5f, 0}, 0.006f, blk, 4));
    Vec3 pivot = top + Vec3{0, vl * 0.5f, 0}, tip = pivot + from * (vl * 0.6f), tail = pivot - from * (vl * 0.45f);
    g.append(sparBetween(tail, tip, 0.006f, blk, 4));
    sync(K_HARD);
    Vec3 up{0, 1, 0}; uint32_t i0 = g.vert(tail, {0, 1, 0}, red), i1 = g.vert(tail + from * (vl * 0.2f), {0, 1, 0}, red), i2 = g.vert(tail + up * (vl * 0.18f), {0, 1, 0}, red); g.tri(i0, i1, i2);
    sync(K_INK);
    for (int sd = -1; sd <= 1; sd += 2) {
      double ta = sd * 32 * D2R; Vec3 tdir{(float)std::sin(ta), 0, (float)std::cos(ta)};
      g.append(sparBetween(pivot - Vec3{0, 0.02f, 0}, pivot - Vec3{0, 0.02f, 0} + tdir * (vl * 0.35f), 0.004f, hexColor(0xe8e8e8), 3));
    }
    if (S.rig != "cat" && S.rig != "lateen" && S.rig != "sprit") {
      double sm = 0.55; for (double s2 = 0.3; s2 < 0.8; s2 += 0.01) if (std::fabs(F.sternZ + (F.bowZ - F.sternZ) * s2 - mastZ) < 0.2) { sm = s2; break; }
      double hb = F.halfBeam(sm) * 0.92, deckY = F.sheer(sm);
      for (int sd = -1; sd <= 1; sd += 2) for (double hh : {1.25, 1.65}) {
        Vec3 a{(float)(sd * hb * (1 - hh / (mastTop - deckY + 1e-3) * 0.8)), (float)(deckY + hh), (float)(mastZ + 0.05)};
        double wig = std::sin(V.tuftPh + hh * 5 + sd) * 0.25;
        Vec3 dir = (flow + Vec3{(float)(wig * fc), (float)-droop, (float)(wig * fs)}).norm();
        Vec3 m = a + dir * 0.06f, e = a + (dir + Vec3{0, (float)(-droop * 0.4), 0}).norm() * 0.13f;
        g.append(sparBetween(a, m, 0.006f, red, 3)); g.append(sparBetween(m, e, 0.006f, red, 3));
      }
    }
  }
  sync(K_HARD);
  if (look.sprit == "retract" && S.bowsprit > 0) {
    double ext = clampd(b.kiteDeploy * 3, 0, 1);
    Vec3 a{0, (float)(F.bowY + 0.05), (float)(F.bowZ + 0.8)}, e{0, (float)(F.bowY + 0.1), (float)(F.bowZ - S.bowsprit * ext - 0.05)};
    g.append(sparBetween(a, e, 0.04f, sparC, 8));
  }
  if (S.kite.present && b.kiteDeploy > 0.05) {
    double ang = V.kite * D2R, side = V.sK, dep = b.kiteDeploy;
    bool sym = S.kite.type == SailType::Sym;
    Vec3 tack = sym ? Vec3{(float)(-side * std::min(S.J * 0.9, 1.0 + S.J * 0.6) * dep), (float)(F.mastBase + 1.0), (float)(mastZ - S.J * 0.55)}
                    : Vec3{0, (float)(F.kiteTackY), (float)F.kiteTackZ};
    Vec3 head{0, (float)(sym || look.carbon ? mastTop - 0.2 : F.hound + 0.15), (float)mastZ};
    double foot = std::sqrt(S.kite.area) * 1.05, curl = clampd((7 - V.aK) / 7, 0, 1), collapse = V.aK < 0 ? clampd(-V.aK / 8, 0, 1) : 0;
    double kph = V.kitePh;
    Vec3 kc = hexColor(b.kiteColor), kc2 = kc * 0.55f + Vec3{0.42f, 0.42f, 0.42f};
    std::function<Vec3(double, double)> kf = [=](double u, double v) {
      Vec3 lp = tack + (head - tack) * (float)(v * dep + (1 - dep) * 0.95); lp.z -= (float)(std::sin(PI * v) * foot * 0.35);
      double chord = foot * (1 - v * 0.85) * (0.4 + 0.6 * dep), dx = std::sin(ang), dz = std::cos(ang), c = chord * u;
      double off = 0.28 * (1 - 0.6 * collapse) * chord * 4 * u * (1 - u) * std::sin(PI * std::min(1.0, v * 1.1 + 0.05));
      double reach = 0.1 + 0.5 * curl * curl, inC = 1 - std::min(1.0, u / reach);
      off *= 1 - 1.8 * curl * inC * inC;
      off += std::sin(kph + u * 7 + v * 3) * chord * (0.04 * curl * inC + 0.12 * collapse * std::sin(PI * u));
      return Vec3{(float)(lp.x + dx * c + dz * off * side), (float)(lp.y - u * chord * 0.15), (float)(lp.z + dz * c - dx * off * side)};
    };
    addSail(14, 16, K_KITE, kf, [=](double u, double v) -> Vec3 { double band = std::fabs(u - 0.5) * 2; return (band < 0.34 && v > 0.12 && v < 0.86) ? kc2 : kc; });
    sync(K_HARD);
    if (sym) g.append(sparBetween({0, (float)(F.mastBase + 1.0), (float)mastZ}, tack, 0.025f, hexColor(0xb8bfc6)));
    Vec3 clew = kf(1, 0), tk = kf(0, 0);
    double sm = 0.12, hb = F.halfBeam(sm) * 0.9;
    g.append(sparBetween(clew, {(float)(side * hb), (float)(F.sheer(sm) + 0.05), (float)F.zAt(sm)}, 0.005f, hexColor(0xd8d2c2), 3));
    if (!sym) g.append(sparBetween(tk, tack + Vec3{0, -0.02f, 0}, 0.004f, hexColor(0xd8d2c2), 3));
  }
  if (lateen) {  // the yard moves with the sail (the boom is the boom mesh)
    double ang = V.boom * D2R, dx = std::sin(ang), dz = std::cos(ang), yardA = 62 * D2R;
    Vec3 tackP{0, (float)(F.mastBase + 0.45), (float)(mastZ - 1.2)};
    g.append(sparBetween(tackP, {(float)(tackP.x + dx * 4.6 * std::cos(yardA)), (float)(tackP.y + 4.6 * std::sin(yardA)), (float)(tackP.z + dz * 4.6 * std::cos(yardA))}, 0.03f, hexColor(0xc0c4c8)));
  }
  // main and jib sheets to the boom end / deck
  if (!lateen) {
    double ang = V.boom * D2R, lift = boomLiftOf(b, V.boom);
    Vec3 bEnd{(float)(std::sin(ang) * F.boomLen * 0.95), (float)(F.boomH + std::sin(lift) * F.boomLen * 0.95), (float)(mastZ + F.mastDepth * 0.5 + std::cos(ang) * F.boomLen * 0.95)};
    double sm = clampd(F.sAt(bEnd.z), 0.03, 0.95);
    Vec3 deck{(float)(bEnd.x * 0.3), (float)(F.deckAt(sm) + 0.05), bEnd.z};
    g.append(sparBetween(bEnd, deck, 0.005f, hexColor(0xd8d2c2), 3));
    if (S.jib.present) {
      auto jf = sailFn(false); Vec3 clew = jf(1, 0); double js = clampd(F.sAt(clew.z + 0.5), 0.05, 0.95), sd = V.jib >= 0 ? 1 : -1;
      g.append(sparBetween(clew, {(float)(sd * F.halfBeam(js) * 0.85), (float)(F.sheer(js) + 0.04), (float)(clew.z + 0.5)}, 0.005f, hexColor(0xd8d2c2), 3));
    }
  }
  sync(K_HARD);
  g.computeNormals();
}

// Committee / finish boat: a ~12 m motor yacht (bow toward -z) with a signal mast.
Geom committeeBoatGeom() {
  Geom g; const float L = 12.0f, B = 4.1f; const int N = 14;
  Vec3 white{0.95f, 0.95f, 0.93f}, deck{0.82f, 0.80f, 0.74f}, boot{0.15f, 0.22f, 0.35f}, glass{0.12f, 0.16f, 0.2f};
  auto half = [&](float s) { float bb = s < 0.65f ? 1.0f : std::sqrt(std::max(0.0f, 1 - std::pow((s - 0.65f) / 0.35f, 2.0f))); return B / 2 * (0.86f + 0.14f * (s < 0.65f ? 1 : 0)) * std::max(0.03f, bb); };
  auto sheer = [&](float s) { return 1.25f + 0.55f * s * s; };
  auto keel = [&](float s) { return -0.75f + 0.55f * std::pow(std::max(0.0f, s - 0.55f) / 0.45f, 1.6f); };
  std::vector<uint32_t> top[2], bot[2];
  for (int k = 0; k <= N; k++) {
    float s = (float)k / N, z = L / 2 - s * L, hb = half(s), sh = sheer(s), kl = keel(s);
    for (int sd = 0; sd < 2; sd++) {
      float x = (sd ? 1 : -1) * hb;
      top[sd].push_back(g.vert({x, sh, z}, {x > 0 ? 1.0f : -1.0f, 0.2f, 0}, white));
      bot[sd].push_back(g.vert({x * 0.92f, -0.05f, z}, {x > 0 ? 1.0f : -1.0f, -0.3f, 0}, boot));
    }
    g.vert({0, kl, z}, {0, -1, 0}, boot);
  }
  for (int k = 0; k < N; k++) {
    for (int sd = 0; sd < 2; sd++) {
      uint32_t a = top[sd][k], b = top[sd][k + 1], c = bot[sd][k], d = bot[sd][k + 1];
      if (sd) { g.tri(a, b, c); g.tri(b, d, c); } else { g.tri(a, c, b); g.tri(b, c, d); }
      uint32_t ka = (uint32_t)(k * 5 + 4), kb = (uint32_t)((k + 1) * 5 + 4);
      if (sd) { g.tri(c, d, ka); g.tri(d, kb, ka); } else { g.tri(c, ka, d); g.tri(d, ka, kb); }
    }
    uint32_t c0 = g.vert({0, sheer(k / (float)N) + 0.08f, L / 2 - k * L / N}, {0, 1, 0}, deck), c1 = g.vert({0, sheer((k + 1) / (float)N) + 0.08f, L / 2 - (k + 1) * L / N}, {0, 1, 0}, deck);
    for (int sd = 0; sd < 2; sd++) {
      uint32_t a = g.vert(Vec3{g.v[top[sd][k] * 9], g.v[top[sd][k] * 9 + 1], g.v[top[sd][k] * 9 + 2]}, {0, 1, 0}, deck);
      uint32_t b = g.vert(Vec3{g.v[top[sd][k + 1] * 9], g.v[top[sd][k + 1] * 9 + 1], g.v[top[sd][k + 1] * 9 + 2]}, {0, 1, 0}, deck);
      if (sd) { g.tri(a, b, c0); g.tri(b, c1, c0); } else { g.tri(a, c0, b); g.tri(b, c0, c1); }
    }
  }
  { uint32_t a = g.vert({-half(0), sheer(0), L / 2}, {0, 0, 1}, white), b = g.vert({half(0), sheer(0), L / 2}, {0, 0, 1}, white), c = g.vert({half(0) * 0.92f, -0.05f, L / 2}, {0, 0, 1}, white), d = g.vert({-half(0) * 0.92f, -0.05f, L / 2}, {0, 0, 1}, white); g.tri(a, c, b); g.tri(a, d, c); }
  g.append(box({3.2f, 1.7f, 4.6f}, white, {0, 1.25f + 0.85f, -0.6f}));
  g.append(box({3.25f, 0.6f, 4.0f}, glass, {0, 2.35f, -0.6f}));
  g.append(box({3.0f, 0.12f, 3.2f}, white, {0, 3.05f, 0.2f}));
  g.append(box({2.6f, 0.06f, 2.4f}, {0.15f, 0.25f, 0.45f}, {0, 4.1f, 0.4f}));
  for (float xx : {-1.2f, 1.2f}) for (float zz : {-0.7f, 1.5f}) g.append(cylinder(0.025f, 0.025f, 1.05f, 5, {0.8f, 0.8f, 0.8f}, {xx, 3.6f, zz}));
  g.append(cylinder(0.05f, 0.06f, 4.2f, 6, {0.85f, 0.85f, 0.85f}, {0, 3.0f + 2.1f, -1.6f}));
  g.append(box({1.6f, 0.04f, 0.04f}, {0.85f, 0.85f, 0.85f}, {0, 6.3f, -1.6f}));
  g.append(box({0.02f, 0.65f, 0.95f}, {1.0f, 0.48f, 0.0f}, {0.75f, 5.9f, -1.6f + 0.5f}));
  for (int sd = -1; sd <= 1; sd += 2) for (int k = 1; k < N; k += 2) { float s = (float)k / N; g.append(cylinder(0.02f, 0.02f, 0.7f, 4, {0.8f, 0.8f, 0.8f}, {sd * half(s) * 0.95f, sheer(s) + 0.35f, L / 2 - s * L})); }
  g.computeNormals();
  return g;
}

// A signal flag in the flag's own frame (hoist along -y from its top corner, fly along +x), drawn as coloured cells.
void flagGeom(Geom& g, const std::string& f, Vec3 o, float w, float h, float wave, double t, int seed) {
  auto C = [](uint32_t c) { return hexColor(c); };
  Vec3 bl = C(0x1d4fa0), ye = C(0xf2c200), rd = C(0xc8102e), wh = C(0xffffff), bk = C(0x111111), orng = C(0xe86a17);
  auto col = [&](double u, double v) -> Vec3 {   // u along the fly 0..1, v down the hoist 0..1
    if (f == "P") return (u > 0.3 && u < 0.7 && v > 0.3 && v < 0.7) ? wh : bl;
    if (f == "I") return std::hypot(u - 0.5, (v - 0.5) * 0.7) < 0.2 ? bk : ye;
    if (f == "Z") return u < 0.5 ? (v < 0.5 ? bk : bl) : (v < 0.5 ? ye : rd);
    if (f == "U") return (u < 0.5) == (v < 0.5) ? rd : wh;
    if (f == "black") return bk;
    if (f == "X") return (std::fabs(u - 0.5) < 0.1 || std::fabs(v - 0.5) < 0.1) ? bl : wh;
    if (f == "FS") return (u > 0.25 && u < 0.75 && v > 0.25 && v < 0.75) ? bl : ye;
    if (f == "C") { int k = std::min(4, (int)(v * 5)); return k == 0 || k == 4 ? bl : k == 2 ? rd : wh; }
    if (f == "S") return (u > 0.3 && u < 0.7 && v > 0.3 && v < 0.7) ? bl : wh;
    if (f == "blue") return bl;
    return orng;
  };
  const int NU = 10, NV = 10; uint32_t base = (uint32_t)(g.v.size() / 9);
  for (int j = 0; j <= NV; j++) for (int i = 0; i <= NU; i++) {
    double u = (double)i / NU, v = (double)j / NV;
    double z = std::sin(t * 6 + u * 5 + seed) * 0.12 * w * u * wave;
    double cu = std::min(u + 0.5 / NU, 0.999), cv = std::min(v + 0.5 / NV, 0.999);
    g.vert({(float)(o.x + u * w), (float)(o.y - v * h), (float)(o.z + z)}, {0, 0, 1}, col(cu, cv));
  }
  for (int j = 0; j < NV; j++) for (int i = 0; i < NU; i++) { uint32_t a = base + j * (NU + 1) + i, c = a + NU + 1; g.tri(a, a + 1, c); g.tri(a + 1, c + 1, c); }
}

std::vector<Geom>& mooredClasses(std::vector<Geom>* lods = nullptr) {
  static std::vector<Geom> full, lod;
  if (full.empty()) {
    const char* cls[] = {"j24", "j30", "j35", "j105", "tartan10", "j22", "shark24", "j109"};
    const uint32_t hcol[] = {0xffffff, 0xf0eee8, 0x1d3b64, 0xf4f1e8, 0xffffff, 0x8a1c1c, 0xffffff, 0x2a4a3a};
    for (int c = 0; c < 8; c++) {
      const BoatSpec& S = boatSpec(cls[c]); BoatFrame F; Geom hull; buildBoatGeometry(S, boatLook(S), hcol[c], hull, F);
      Geom bm = buildBoom(S, boatLook(S), F); bm.transform(Mat4::translate(0, (float)F.boomH, (float)(F.mastZ + F.mastDepth * 0.5))); hull.append(bm);
      if (F.tillers == 1) hull.append(sparBetween(F.tillerPivot, F.tillerTip, (float)F.tillerR, F.tillerCol));
      // a furled sail on the boom and a cover
      Geom furl = cylinder(0.09f, 0.12f, (float)(F.boomLen * 0.85), 6, hexColor(0x1f4f7a)); furl.transform(Mat4::translate(0, (float)(F.boomH + 0.12), (float)(F.mastZ + F.boomLen * 0.47)) * Mat4::rotX((float)(PI / 2)));
      hull.append(furl);
      full.push_back(hull);
      Geom lo = sphere(1.0f, 8, 4, hexColor(hcol[c])); lo.transform(Mat4::translate(0, (float)(S.freeboard * 0.25), 0) * Mat4::scale((float)(S.beam * 0.5), (float)(S.freeboard * 0.75), (float)(S.loa * 0.5)));
      lo.append(cylinder((float)(F.mastWidth * 0.5), (float)(F.mastDepth * 0.6), (float)(F.mastTop - F.mastBase), 4, hexColor(0xb9c0c7), {0, (float)((F.mastTop + F.mastBase) * 0.5), (float)F.mastZ}));
      lod.push_back(lo);
    }
  }
  if (lods) *lods = lod;
  return full;
}
double geomHalfLen(const Geom& g) { double h = 0; for (size_t q = 2; q < g.v.size(); q += 9) h = std::max(h, (double)std::fabs(g.v[q])); return h; }
bool inPoly(const std::vector<V2>& P, V2 q) {
  bool in = false; for (size_t i = 0, j = P.size() - 1; i < P.size(); j = i++) if (((P[i].z > q.z) != (P[j].z > q.z)) && (q.x < (P[j].x - P[i].x) * (q.z - P[i].z) / (P[j].z - P[i].z + 1e-12) + P[i].x)) in = !in; return in;
}
}  // namespace

// ------------------------------------------------------------------------------------------------------------------
class LfxBoats : public RefCounted {
  GDCLASS(LfxBoats, RefCounted)
  struct MeshState { int nv = -1, ni = -1; uint64_t hash = 0; };
  struct Model { bool built = false; const BoatSpec* spec = nullptr; uint32_t hullColor = 0; BoatLook look; BoatFrame F; CrewState crew; Vis vis; MeshState sailMesh, crewMesh; double poseT = -1; Mat4 pose; };
  std::vector<Model> models; int gen = -1;
  struct WP { double x, z, fx, fz, u, age; };
  struct BoatFx { std::vector<WP> pts; double acc = 0, lastBowH = 0; bool has = false; };
  std::vector<BoatFx> fx; uint32_t fxRng = 777; bool gpuWaves = false;   // gpuWaves: the wake shader adds the wave height itself
  PackedByteArray vbuf;

  Sim* sim() {
    Session& s = session();
    if (gen != s.gen) { gen = s.gen; models.clear(); fx.clear(); }
    Sim* p = s.sim.get();
    if (p && models.size() != p->boats.size()) models.assign(p->boats.size(), Model{});
    return p;
  }
  Model* model(int i) {
    Sim* s = sim(); if (!s || i < 0 || i >= (int)s->boats.size()) return nullptr;
    Model& m = models[i]; const Boat& b = *s->boats[i];
    if (!m.built || m.spec != b.spec || m.hullColor != b.hullColor) {
      m.spec = b.spec; m.hullColor = b.hullColor; m.look = boatLook(*b.spec); Geom tmp; buildBoatGeometry(*b.spec, m.look, b.hullColor, tmp, m.F);
      m.built = true; m.crew = CrewState(); m.vis = Vis(); m.sailMesh = MeshState(); m.crewMesh = MeshState(); m.poseT = -1;
    }
    return &m;
  }
  // Boat pose in scene coordinates: position, heading, heel, plus heave / pitch / roll from the waves under the hull.
  Mat4 boatPose(const Boat& b, double t) {
    const BoatSpec& S = *b.spec; Session& ss = session();
    V2 f = b.fwd(), s = b.stb(); double L = S.loa * 0.4, Bm = S.beam * 0.45;
    auto wave = [t](double x, double z) { return Env::waveHeight(x, z, t); };
    double hB = wave(b.x + f.x * L, b.z + f.z * L), hS = wave(b.x - f.x * L, b.z - f.z * L), hP = wave(b.x - s.x * Bm, b.z - s.z * Bm), hR = wave(b.x + s.x * Bm, b.z + s.z * Bm);
    double heavy = clampd(S.mass / 6000, 0, 1);
    double heave = (hB + hS + hP + hR) / 4, pitch = std::atan2(hB - hS, 2 * L) * (0.9 - 0.3 * heavy), wroll = std::atan2(hR - hP, 2 * Bm) * 0.25;
    double sink = S.tc * 0.15 - b.planing * S.tc * 0.4;
    double roll = b.capsized ? -sgn(b.phi) * 1.45 : -(b.phi + wroll);
    return poseMatrix((float)(b.x - ss.ox), (float)(heave - sink), (float)(b.z - ss.oz), (float)-b.psi, (float)(pitch + b.planing * 0.035 + clampd(b.u, 0, 8) * 0.002), (float)roll);
  }
  // Put a per-frame mesh into `mesh` (an ArrayMesh, called by name). While the vertex count, triangles and colours stay
  // the same (nearly always: only the shape moves) positions and normals are written over the existing vertex buffer.
  bool fillMesh(Object* mesh, const Geom& g, const std::vector<float>* uvk, MeshState& st) {
    if (!mesh) return false;
    int nv = (int)(g.v.size() / 9), ni = (int)g.i.size();
    uint64_t h = 1469598103934665603ull;
    // what decides whether the buffer can be updated in place: colours, uv/kind and indices (4-byte words, all of them)
    auto mixw = [&](uint32_t x) { h = (h ^ x) * 0x100000001b3ull; h ^= h >> 29; };
    auto mix = [&](const void* p, size_t n) { const uint32_t* c = (const uint32_t*)p; for (size_t k = 0; k < n / 4; k++) mixw(c[k]); };
    for (int k = 0; k < nv; k++) mix(&g.v[(size_t)k * 9 + 6], 12);
    if (uvk && !uvk->empty()) mix(uvk->data(), uvk->size() * sizeof(float));
    if (ni) mix(g.i.data(), (size_t)ni * sizeof(g.i[0]));
    if (nv == 0) { if ((int)mesh->call("get_surface_count")) mesh->call("clear_surfaces"); st = MeshState(); st.nv = 0; return true; }
    if (nv == st.nv && ni == st.ni && h == st.hash && (int)mesh->call("get_surface_count") == 1) {
      // vertex buffer layout (Godot 4.4+): all positions (3 floats), then per vertex normal and tangent, octahedron-encoded in 2 x uint16 each
      vbuf.resize((int64_t)nv * 20); uint8_t* w = vbuf.ptrw(); float* pw = (float*)w; uint16_t* nw = (uint16_t*)(w + (size_t)nv * 12);
      auto q = [](float x) { return (uint16_t)std::clamp(x * 65535.0f, 0.0f, 65535.0f); };
      for (int k = 0; k < nv; k++) {
        const float* p = &g.v[(size_t)k * 9]; pw[k * 3] = p[0]; pw[k * 3 + 1] = p[1]; pw[k * 3 + 2] = p[2];
        Vector3 n(p[3], p[4], p[5]); Vector2 o = n.octahedron_encode();
        Vector2 tg = Vector3(n.z, -n.x, n.y).cross(n.normalized()).normalized().octahedron_tangent_encode(1.0f);
        nw[k * 4] = q(o.x); nw[k * 4 + 1] = q(o.y); nw[k * 4 + 2] = q(tg.x); nw[k * 4 + 3] = q(tg.y);
      }
      mesh->call("surface_update_vertex_region", 0, 0, vbuf);
      return true;
    }
    Dictionary d = geomDict(g, uvk);
    Array arr; arr.resize(13);                                    // Mesh.ARRAY_MAX; 0 vertex, 1 normal, 3 colour, 4 uv, 12 index
    arr[0] = d["v"]; arr[1] = d["n"]; arr[3] = d["c"]; arr[12] = d["i"];
    if (uvk) arr[4] = d["uv"];
    mesh->call("clear_surfaces");
    mesh->call("add_surface_from_arrays", 3, arr, Array(), Dictionary(), (int64_t)67108864);   // triangles, ARRAY_FLAG_USE_DYNAMIC_UPDATE
    st.nv = nv; st.ni = ni; st.hash = h;
    return true;
  }

 protected:
  static void _bind_methods() {
    ClassDB::bind_method(D_METHOD("ready"), &LfxBoats::ready);
    ClassDB::bind_method(D_METHOD("count"), &LfxBoats::count);
    ClassDB::bind_method(D_METHOD("model_data", "i"), &LfxBoats::model_data);
    ClassDB::bind_method(D_METHOD("frame", "i"), &LfxBoats::frame);
    ClassDB::bind_method(D_METHOD("sails", "i"), &LfxBoats::sails);
    ClassDB::bind_method(D_METHOD("crew", "i", "helm_view", "lod"), &LfxBoats::crew);
    ClassDB::bind_method(D_METHOD("sails_into", "i", "mesh"), &LfxBoats::sails_into);
    ClassDB::bind_method(D_METHOD("crew_into", "i", "helm_view", "lod", "mesh"), &LfxBoats::crew_into);
    ClassDB::bind_method(D_METHOD("reset_meshes"), &LfxBoats::reset_meshes);
    ClassDB::bind_method(D_METHOD("far_crew_mesh"), &LfxBoats::far_crew_mesh);
    ClassDB::bind_method(D_METHOD("far_crew", "i"), &LfxBoats::far_crew);
    ClassDB::bind_method(D_METHOD("wake", "cam", "dt"), &LfxBoats::wake);
    ClassDB::bind_method(D_METHOD("set_gpu_waves", "on"), &LfxBoats::set_gpu_waves);
    ClassDB::bind_method(D_METHOD("mark_meshes"), &LfxBoats::mark_meshes);
    ClassDB::bind_method(D_METHOD("marks"), &LfxBoats::marks);
    ClassDB::bind_method(D_METHOD("flags"), &LfxBoats::flags);
    ClassDB::bind_method(D_METHOD("flags_mesh", "finish_boat"), &LfxBoats::flags_mesh);
    ClassDB::bind_method(D_METHOD("moored", "radius", "cap"), &LfxBoats::moored);
    ClassDB::bind_method(D_METHOD("class_preview", "boat_id", "hull_color"), &LfxBoats::class_preview);
    ClassDB::bind_method(D_METHOD("set_kite", "i", "up", "instant"), &LfxBoats::set_kite);
    ClassDB::bind_method(D_METHOD("kite_up", "i"), &LfxBoats::kite_up);
  }

 public:
  bool ready() { return sim() != nullptr; }
  int count() { Sim* s = sim(); return s ? (int)s->boats.size() : 0; }

  Dictionary model_data(int i) {
    Dictionary d; Model* m = model(i); if (!m) return d;
    const Boat& b = *session().sim->boats[i]; const BoatSpec& S = *b.spec; const BoatLook& look = m->look;
    Geom hull; BoatFrame F; std::vector<Geom> rud; rudderPivots.clear(); rudderSink = &rud;
    buildBoatGeometry(S, look, b.hullColor, hull, F); rudderSink = nullptr;
    Array rudders;
    for (size_t k = 0; k < rud.size(); k++) { rud[k].computeNormals(); Dictionary r = geomDict(rud[k]); r["pivot"] = Vector3(rudderPivots[k].x, 0, rudderPivots[k].z); rudders.push_back(r); }
    Geom boom = buildBoom(S, look, F);
    Geom lo = sphere(1.0f, 8, 4, hexColor(b.hullColor)); lo.transform(Mat4::translate(0, (float)(S.freeboard * 0.25), (float)(-S.loa * 0.02)) * Mat4::scale((float)((S.isCat() ? S.hullSep + S.hullBeam : S.beam) * 0.5), (float)(S.freeboard * 0.75), (float)(S.loa * 0.5)));
    lo.append(cylinder((float)(F.mastWidth * 0.5), (float)(F.mastDepth * 0.6), (float)(F.mastTop - F.mastBase), 4, hexColor(look.carbon ? 0x1c1d20 : 0xb9c0c7), {0, (float)((F.mastTop + F.mastBase) * 0.5), (float)F.mastZ}));
    d["hull"] = geomDict(hull); d["boom"] = geomDict(boom); d["rudders"] = rudders; d["lod"] = geomDict(lo);
    bool lateen = S.rig == "lateen";
    d["boom_pivot"] = Vector3(0, (float)(lateen ? F.mastBase + 0.45 : F.boomH), (float)(lateen ? F.mastZ - 1.2 : F.mastZ + F.mastDepth * 0.5));
    d["id"] = S8(S.id); d["name"] = S8(S.name); d["rig"] = S8(S.rig); d["cloth"] = S8(look.cloth); d["carbon"] = look.carbon;
    d["loa"] = S.loa; d["lwl"] = S.lwl; d["beam"] = S.beam; d["freeboard"] = S.freeboard; d["mast_top"] = F.mastTop; d["mast_z"] = F.mastZ; d["boom_h"] = F.boomH; d["boom_len"] = F.boomLen;
    d["crew"] = S.crew; d["dinghy"] = S.isDinghy() || S.isCat(); d["cat"] = S.isCat(); d["has_kite"] = S.kite.present; d["has_jib"] = S.jib.present;
    d["hull_color"] = colOf(b.hullColor); d["deck_color"] = colOf(look.deckColor); d["nonskid"] = colOf(look.nonskid); d["bottom"] = colOf(look.bottom); d["kite_color"] = colOf(b.kiteColor);
    {  // where the hull is, for paint that follows it (a stripe under the sheer, a name on the quarters): stern z, bow z, the sheer at five stations, half-beam at the transom
      PackedFloat32Array fr; fr.push_back((float)F.sternZ); fr.push_back((float)F.bowZ);
      for (int k = 0; k < 5; k++) fr.push_back((float)F.sheer(k * 0.25));
      fr.push_back((float)F.halfBeam(0.0)); fr.push_back((float)F.halfBeam(0.12)); d["frame"] = fr;
    }
    d["window"] = look.window; { PackedColorArray st; for (uint32_t c : look.sailStripes) st.push_back(colOf(c)); d["sail_stripes"] = st; }
    d["sail_no"] = S8(b.sailNo); d["player"] = b.isPlayer; d["eye_z"] = std::fabs(S.eyeX) + 0.1; d["eye_h"] = S.freeboard + (S.isDinghy() ? 0.62 : 0.95);
    return d;
  }
  Dictionary frame(int i) {
    Dictionary d; Model* m = model(i); if (!m) return d;
    Sim* s = session().sim.get(); const Boat& b = *s->boats[i]; const BoatSpec& S = *b.spec; const BoatFrame& F = m->F; bool lateen = S.rig == "lateen";
    if (m->poseT != s->t) { m->pose = boatPose(b, s->t); m->poseT = s->t; m->vis.update(b, s->t); }
    d["xform"] = xf(m->pose);
    Mat4 bm = Mat4::translate(0, (float)(lateen ? F.mastBase + 0.45 : F.boomH), (float)(lateen ? F.mastZ - 1.2 : F.mastZ + F.mastDepth * 0.5)) * Mat4::rotY((float)(m->vis.boom * D2R)) * Mat4::rotX((float)-boomLiftOf(b, m->vis.boom));
    d["boom"] = xf(bm); d["rudder"] = b.rudder; d["speed"] = b.u; d["planing"] = b.planing; d["capsized"] = b.capsized;
    d["side"] = b.mainSide ? b.mainSide : b.tack(); d["hike"] = b.hike; d["heel"] = b.phi; d["kite"] = b.kiteDeploy;
    return d;
  }
  Dictionary sails(int i) {
    Model* m = model(i); if (!m) return Dictionary();
    const Boat& b = *session().sim->boats[i]; if (!m->vis.init) m->vis.snap(b);
    Geom g; std::vector<float> uvk; g.v.reserve(9 * 1600); shapeSails(b, m->vis, m->F, m->look, g, uvk);
    return geomDict(g, &uvk);
  }
  bool sails_into(int i, Object* mesh) {
    Model* m = model(i); if (!m) return false;
    const Boat& b = *session().sim->boats[i]; if (!m->vis.init) m->vis.snap(b);
    Geom g; std::vector<float> uvk; g.v.reserve(9 * 1600); shapeSails(b, m->vis, m->F, m->look, g, uvk);
    return fillMesh(mesh, g, &uvk, m->sailMesh);
  }
  Dictionary crew(int i, bool helm_view, int lod) {
    Model* m = model(i); if (!m) return Dictionary();
    Geom g; buildCrew(*session().sim->boats[i], m->F, m->look, m->crew, session().sim->t, helm_view, lod, g);
    return geomDict(g);
  }
  bool crew_into(int i, bool helm_view, int lod, Object* mesh) {
    Model* m = model(i); if (!m) return false;
    Geom g; buildCrew(*session().sim->boats[i], m->F, m->look, m->crew, session().sim->t, helm_view, lod, g);
    return fillMesh(mesh, g, nullptr, m->crewMesh);
  }
  void reset_meshes() { sim(); for (auto& m : models) { m.sailMesh = MeshState(); m.crewMesh = MeshState(); } }
  Dictionary far_crew_mesh() { return geomDict(farCrewFigure()); }
  PackedVector3Array far_crew(int i) {
    PackedVector3Array a; Model* m = model(i); if (!m) return a;
    const Boat& b = *session().sim->boats[i]; const BoatSpec& S = *b.spec; int side = b.mainSide ? b.mainSide : b.tack(); bool cat = S.isCat();
    for (int k = 0; k < S.crew; k++) {
      double z = std::fabs(S.eyeX) - k * std::min(0.8, S.loa * 0.09); if (S.isDinghy() && S.crew == 1) z = S.loa * 0.08;
      double x = side * ((cat ? S.hullSep : S.beam) / 2 - 0.1), y = (cat ? S.freeboard : m->F.sheer(0.4)) - 0.05;
      a.push_back(Vector3((float)x, (float)y, (float)z));
    }
    return a;
  }

  // Wakes of every boat near the camera in one mesh (stern track, Kelvin arms), plus the spray to emit this frame.
  // Mesh: v, c (r = 1 turbulent foam / 0 thin wave crest, a = strength), uv (x across 0..1, y age s). Spray: sp_pos, sp_vel, sp_size.
  void set_gpu_waves(bool on) { gpuWaves = on; }
  Dictionary wake(const Vector3& cam, double dt) {
    Dictionary d; Sim* s = sim(); if (!s) return d;
    Session& ss = session(); double gx = ss.ox, gz = ss.oz;
    double t = s->t, cx = cam.x + gx, cz = cam.z + gz;
    if (fx.size() != s->boats.size()) fx.assign(s->boats.size(), BoatFx{});
    auto rnd = [&]() { fxRng = fxRng * 1664525u + 1013904223u; return (fxRng >> 8) / 16777216.0; };
    std::vector<Vector3> v, spPos, spVel; std::vector<Color> c; std::vector<Vector2> uv; std::vector<float> spSize; v.reserve(8192); c.reserve(8192); uv.reserve(8192);
    const bool flat = gpuWaves; auto y = [&](double x, double z) { return flat ? 0.05f : (float)(Env::waveHeight(x, z, t) + 0.05); };
    struct Edge { double ax, az, bx, bz; float ay, by; double alpha, age; };
    auto emit = [&](const Edge& P, const Edge& Q, float kind) {
      if (P.alpha <= 0.003 && Q.alpha <= 0.003) return;
      Vector3 A((float)(P.ax - gx), P.ay, (float)(P.az - gz)), B((float)(P.bx - gx), P.by, (float)(P.bz - gz)), C((float)(Q.ax - gx), Q.ay, (float)(Q.az - gz)), D((float)(Q.bx - gx), Q.by, (float)(Q.bz - gz));
      Color c0(kind, 0, 0, (float)P.alpha), c1(kind, 0, 0, (float)Q.alpha);
      v.push_back(A); v.push_back(C); v.push_back(B); v.push_back(B); v.push_back(C); v.push_back(D);
      c.push_back(c0); c.push_back(c1); c.push_back(c0); c.push_back(c0); c.push_back(c1); c.push_back(c1);
      uv.push_back(Vector2(0, (float)P.age)); uv.push_back(Vector2(0, (float)Q.age)); uv.push_back(Vector2(1, (float)P.age)); uv.push_back(Vector2(1, (float)P.age)); uv.push_back(Vector2(0, (float)Q.age)); uv.push_back(Vector2(1, (float)Q.age));
    };
    for (size_t bi = 0; bi < s->boats.size(); bi++) {
      Boat& b = *s->boats[bi]; const BoatSpec& S = *b.spec; BoatFx& F = fx[bi];
      double dist = std::hypot(b.x - cx, b.z - cz);
      if (dist > 1800) { F.pts.clear(); F.has = false; continue; }
      V2 f = b.fwd(), sd = b.stb(); double spd = std::max(0.0, b.u), vh = std::max(1.0, 1.25 * std::sqrt(S.lwl));
      F.acc += dt;
      if (F.pts.empty() && spd > 0.3) for (int k = 1; k <= 38; k++) { double age = k * 0.18; F.pts.push_back({b.x - f.x * spd * age, b.z - f.z * spd * age, f.x, f.z, spd, age}); }
      if (F.acc >= 0.18) {
        F.acc = 0;
        if (!F.pts.empty() && std::hypot(F.pts[0].x - b.x, F.pts[0].z - b.z) > S.loa * 8) F.pts.clear();
        F.pts.insert(F.pts.begin(), {b.x, b.z, f.x, f.z, spd, 0});
        if (F.pts.size() > 70) F.pts.pop_back();
      }
      for (auto& p : F.pts) p.age += dt;
      double halfB = (S.isCat() ? S.hullSep / 2 + S.hullBeam / 2 : S.beam * 0.42);
      size_t np = dist > 600 ? std::min<size_t>(F.pts.size(), 24) : F.pts.size();
      int strips = S.isCat() ? 4 : 3;
      std::vector<Edge> prev(strips), cur(strips);
      size_t stride = dist > 600 ? 3 : dist > 120 ? 2 : 1;
      bool first = true;
      for (size_t i = 0; i <= np && !F.pts.empty(); i += (i == 0 ? 1 : stride)) {
        WP now{b.x, b.z, f.x, f.z, spd, 0};
        const WP& p = i == 0 ? now : F.pts[std::min(i, np) - 1];
        double ap = clampd(p.u / vh, 0, 1.3), fade = std::pow(std::max(0.0, 1 - p.age / 7), 1.6);
        double npx = -p.fz, npz = p.fx;
        int k = 0;
        for (int h = 0; h < (S.isCat() ? 2 : 1); h++) {   // stern track(s): from the transom(s), widening slowly
          double off = S.isCat() ? (h ? -1 : 1) * S.hullSep / 2 : 0, w = (S.isCat() ? S.hullBeam * 0.6 : halfB * 0.55) + p.age * 0.08;
          double sx = p.x - p.fx * S.loa * 0.48 + npx * off, sz = p.z - p.fz * S.loa * 0.48 + npz * off;
          Edge e{sx + npx * w, sz + npz * w, sx - npx * w, sz - npz * w, 0, 0, ap * 0.5 * fade * (i == 0 ? 0.3 : 1.0), p.age};
          e.ay = y(e.ax, e.az); e.by = y(e.bx, e.bz); cur[k++] = e;
        }
        double bp = S.loa * 0.42, kp = halfB + p.u * p.age * 0.354, aw = 0.12 + p.age * 0.035, ka = 0.3 * std::min(1.0, ap * ap * 1.4) * fade * 0.8;
        for (int sg : {-1, 1}) {   // Kelvin arms: from the bow, spreading at 19.5 degrees
          double ox = p.x + p.fx * bp + npx * kp * sg, oz = p.z + p.fz * bp + npz * kp * sg;
          Edge e{ox + p.fx * aw, oz + p.fz * aw, ox - p.fx * aw, oz - p.fz * aw, 0, 0, ka, p.age};
          e.ay = y(e.ax, e.az); e.by = y(e.bx, e.bz); cur[k++] = e;
        }
        if (!first) for (int q = 0; q < strips; q++) emit(prev[q], cur[q], q < (S.isCat() ? 2 : 1) ? 1.0f : 0.0f);
        prev = cur; first = false;
      }
      // bow wave: foam rolling off each side of the stem, stronger with speed and when planing
      if (dist < 500 && spd > 0.8) {
        double sl = clampd(spd / vh, 0, 1.6), a = clampd(sl * 0.45 + b.planing * 0.2, 0, 0.7);
        for (int sg : {-1, 1}) {
          double bx0 = b.x + f.x * S.loa * 0.46, bz0 = b.z + f.z * S.loa * 0.46;
          double bx1 = b.x + f.x * S.loa * 0.05 + sd.x * sg * (halfB + 0.25 + sl * 0.3), bz1 = b.z + f.z * S.loa * 0.05 + sd.z * sg * (halfB + 0.25 + sl * 0.3);
          double w0 = 0.15, w1 = 0.35 + sl * 0.4;
          Edge e0{bx0 + sd.x * sg * w0, bz0 + sd.z * sg * w0, bx0, bz0, 0, 0, a, 0.0}; e0.ay = y(e0.ax, e0.az); e0.by = y(e0.bx, e0.bz);
          Edge e1{bx1 + sd.x * sg * w1, bz1 + sd.z * sg * w1, bx1, bz1, 0, 0, a * 0.6, 0.6}; e1.ay = y(e1.ax, e1.az); e1.by = y(e1.bx, e1.bz);
          emit(e0, e1, 1.0f);
        }
      }
      // spray: driving fast, slamming into a rising wave, or planing
      if (dist < 700 && spd > 0.5) {
        double bx = b.x + f.x * S.loa * 0.45, bz = b.z + f.z * S.loa * 0.45, bh = Env::waveHeight(bx, bz, t);
        double rise = F.has ? (bh - F.lastBowH) / std::max(1e-3, dt) : 0; F.lastBowH = bh; F.has = true;
        double slam = clampd(rise * 0.6 + spd * 0.08 - 0.2, 0, 3) * clampd(Env::waveHs / 0.4, 0, 2);
        double rate = (std::pow(clampd(spd / vh, 0, 2), 3) * 25 + slam * 90 + b.planing * 30) * std::sqrt(S.beam);
        int n = (int)(rate * dt + rnd());
        for (int k = 0; k < n && spPos.size() < 400; k++) {
          int side = rnd() < 0.5 ? -1 : 1; double up = 1.0 + rnd() * (1.5 + slam * 1.5), out = 0.6 + rnd() * 1.6 + spd * 0.15;
          spPos.push_back(Vector3((float)(bx + sd.x * side * 0.15 - gx), (float)(bh + 0.1), (float)(bz + sd.z * side * 0.15 - gz)));
          spVel.push_back(Vector3((float)(sd.x * side * out + f.x * spd * 0.5), (float)up, (float)(sd.z * side * out + f.z * spd * 0.5)));
          spSize.push_back((float)(0.10 + rnd() * 0.18 + slam * 0.05));
        }
        if (b.planing > 0.3 && dist < 300) {   // planing: flat sheets of spray thrown sideways from the chines
          int n2 = (int)(b.planing * 40 * dt * std::sqrt(S.beam) + rnd());
          for (int k = 0; k < n2 && spPos.size() < 400; k++) {
            int side = rnd() < 0.5 ? -1 : 1; double along = S.loa * (0.22 - rnd() * 0.25), ox2 = b.x + f.x * along + sd.x * side * S.beam * 0.4, oz2 = b.z + f.z * along + sd.z * side * S.beam * 0.4;
            double out = 1.2 + rnd() * 1.5;
            spPos.push_back(Vector3((float)(ox2 - gx), (float)(Env::waveHeight(ox2, oz2, t) + 0.05), (float)(oz2 - gz)));
            spVel.push_back(Vector3((float)(sd.x * side * out + f.x * spd * 0.75), (float)(0.5 + rnd() * 1.0), (float)(sd.z * side * out + f.z * spd * 0.75)));
            spSize.push_back((float)(0.08 + rnd() * 0.1));
          }
        }
      }
    }
    PackedVector3Array pv; pv.resize((int64_t)v.size()); if (!v.empty()) std::memcpy(pv.ptrw(), v.data(), v.size() * sizeof(Vector3));
    PackedColorArray pc; pc.resize((int64_t)c.size()); if (!c.empty()) std::memcpy(pc.ptrw(), c.data(), c.size() * sizeof(Color));
    PackedVector2Array pu; pu.resize((int64_t)uv.size()); if (!uv.empty()) std::memcpy(pu.ptrw(), uv.data(), uv.size() * sizeof(Vector2));
    PackedVector3Array sp, sv; PackedFloat32Array ssz;
    for (size_t k = 0; k < spPos.size(); k++) { sp.push_back(spPos[k]); sv.push_back(spVel[k]); ssz.push_back(spSize[k]); }
    d["v"] = pv; d["c"] = pc; d["uv"] = pu; d["sp_pos"] = sp; d["sp_vel"] = sv; d["sp_size"] = ssz;
    return d;
  }

  // ---- race marks ----
  Dictionary mark_meshes() {
    Dictionary d;
    {  // inflatable racing mark: ~1.5 m diameter, ~1.8 m above the water (drawn 0.3 m sunk), rounded top, a collar
      Geom g = cylinder(0.74f, 0.76f, 1.75f, 24, {1, 1, 1}, {0, 0.875f, 0});
      Geom top = sphere(0.74f, 24, 8, {1, 1, 1}); top.transform(Mat4::translate(0, 1.75f, 0) * Mat4::scale(1, 0.38f, 1)); g.append(top);
      g.append(cylinder(0.77f, 0.77f, 0.08f, 24, {0.85f, 0.85f, 0.85f}, {0, 0.55f, 0}));
      d["buoy"] = geomDict(g);
    }
    { Geom g = sphere(0.5f, 16, 10, {1, 1, 1}, {0, 0.35f, 0}); g.append(cylinder(0.025f, 0.03f, 2.6f, 6, {0.2f, 0.2f, 0.2f}, {0, 1.6f, 0})); g.append(box({0.55f, 0.38f, 0.02f}, {1, 1, 1}, {0.29f, 2.7f, 0})); d["pin"] = geomDict(g); }
    { Geom g = cylinder(0.45f, 0.6f, 2.4f, 12, {0.14f, 0.64f, 0.42f}, {0, 0.9f, 0}); g.append(cylinder(0.0f, 0.5f, 0.8f, 12, {0.14f, 0.64f, 0.42f}, {0, 2.5f, 0})); d["waypoint"] = geomDict(g); }
    d["committee"] = geomDict(committeeBoatGeom());
    return d;
  }
  Array marks() {
    Array a; Sim* s = sim(); if (!s || !s->course) return a; Session& ss = session(); double t = s->t;
    for (auto& mk : s->course->marks) {
      Dictionary d; bool boat = mk.kind == "committee" || mk.kind == "finboat";
      double h = Env::waveHeight(mk.x, mk.z, t), yy = boat ? h * 0.6 : h - 0.3;
      Mat4 m = Mat4::translate((float)(mk.x - ss.ox), (float)yy, (float)(mk.z - ss.oz));
      if (boat) m = m * Mat4::rotY((float)(-s->cfg.twd * D2R));
      else { double tl = std::sin(t * 0.9 + mk.x * 0.01) * 0.06; m = m * Mat4::rotX((float)tl) * Mat4::rotZ((float)(std::cos(t * 0.7 + mk.z * 0.01) * 0.06)); }
      d["kind"] = S8(mk.kind); d["xform"] = xf(m); d["color"] = colOf(mk.color ? mk.color : 0xff7a00);
      a.push_back(d);
    }
    return a;
  }
  Array flags() { Array a; Sim* s = sim(); if (!s) return a; for (auto& f : s->cbFlags) a.push_back(S8(f)); return a; }
  Dictionary flags_mesh(bool finishBoat) {
    Sim* s = sim(); Geom g; if (!s) return geomDict(g);
    std::vector<std::string> fl;
    for (auto& f : s->cbFlags) { bool blue = f == "blue"; if (finishBoat == blue) fl.push_back(f); }
    float w = 0.9f, h = 0.62f; double t = s->t;
    for (size_t k = 0; k < fl.size() && k < 5; k++) {
      // hung from the yard (y 6.3 at z -1.6), alternately to each side of the mast
      float side = (k % 2 == 0) ? 1.0f : -1.0f; float x0 = side > 0 ? 0.05f + (k / 2) * 0.05f : -0.05f - w - (k / 2) * 0.05f;
      flagGeom(g, fl[k], {x0, 6.26f - (float)(k / 2) * 0.72f, -1.6f}, w, h, 1.0f, t, (int)k * 3);
    }
    g.computeNormals();
    return geomDict(g);
  }

  // Moored boats in the marinas near the venue: the class meshes, and a class + transform per berth.
  Dictionary moored(double radius, int cap) {
    Dictionary d; Sim* s = sim(); if (!s) return d; Session& ss = session();
    std::vector<Geom> lods; const auto& full = mooredClasses(&lods);
    Array fa, la; for (auto& g : full) fa.push_back(geomDict(g)); for (auto& g : lods) la.push_back(geomDict(g));
    PackedInt32Array cls; Array xforms;
    if (Geo::harbours.empty()) Geo::structureAt(0, 0);
    const auto& H = Geo::harbours;
    V2 focus = s->port ? V2{s->port->x, s->port->z} : V2{ss.ox, ss.oz};
    std::vector<std::vector<V2>> marinas;
    for (size_t i = 0; i < H.size(); i++) if (H[i].type == "marina") { const auto& v = Geo::harbourXZ(i); if (v.size() > 2 && Geo::inRegion(v[0].x, v[0].z) && len(v[0] - focus) < radius + 3000) marinas.push_back(v); }
    uint32_t rs = 12345; auto rnd = [&]() { rs = rs * 1103515245u + 12345u; return (rs & 0x7fffffff) / 2147483647.0; };
    int boats = 0;
    auto place = [&](int c, V2 at, float ang) { cls.push_back(c); xforms.push_back(xf(Mat4::translate((float)(at.x - ss.ox), 0, (float)(at.z - ss.oz)) * Mat4::rotY(-ang))); boats++; };
    for (size_t i = 0; i < H.size() && boats < cap; i++) {
      const auto& h = H[i]; if (h.type != "pier" || h.area) continue;
      const auto& v = Geo::harbourXZ(i); if (v.size() < 2 || !Geo::inRegion(v[0].x, v[0].z) || len(v[0] - focus) > radius) continue;
      double w = h.width > 0 ? h.width : 3, ww = std::max(1.6, w);
      for (size_t k = 0; k + 1 < v.size() && boats < cap; k++) {
        V2 a = v[k], b = v[k + 1]; double L = len(b - a); if (L < 0.3 || L > 3000) continue;
        V2 mid = (a + b) * 0.5; bool inMarina = false; for (auto& m : marinas) if (inPoly(m, mid)) { inMarina = true; break; }
        if (!inMarina) continue;
        V2 dd = (b - a) * (1.0 / L), sd{-dd.z, dd.x};
        if (L >= 6 && L <= 22) {
          if (rnd() < 0.85) { int c = (int)(rnd() * full.size()) % (int)full.size(); double hl = geomHalfLen(full[c]); if (hl * 2 < L + 4) { int side = rnd() < 0.5 ? -1 : 1; V2 at = a + dd * std::max(hl + 1.0, L * 0.5) + sd * (side * (ww * 0.5 + 1.8)); place(c, at, (float)std::atan2(-dd.x, dd.z)); } }
        } else if (L > 22) {
          for (double tt = 6; tt < L - 4 && boats < cap; tt += 4.6) for (int side : {-1, 1}) {
            if (rnd() > 0.6) continue;
            int c = (int)(rnd() * full.size()) % (int)full.size(); double hl = geomHalfLen(full[c]);
            V2 at = a + dd * tt + sd * (side * (ww * 0.5 + hl + 1.2)), aft = sd * (double)side; place(c, at, (float)std::atan2(-aft.x, aft.z));
          }
        }
      }
    }
    d["full"] = fa; d["lod"] = la; d["cls"] = cls; d["xforms"] = xforms;
    return d;
  }

  // A class seen on its own (the time-trial ghost): hull and a set of sails close-hauled.
  Dictionary class_preview(const String& boat_id, const Color& col) {
    Dictionary d; std::string id = canonicalBoatId(U8(boat_id));
    const BoatSpec& S = boatSpec(id); BoatLook look = boatLook(S); BoatFrame F; Geom hull;
    uint32_t hc = ((uint32_t)(col.r * 255) << 16) | ((uint32_t)(col.g * 255) << 8) | (uint32_t)(col.b * 255);
    buildBoatGeometry(S, look, hc, hull, F);
    Boat b(id); b.hullColor = hc; b.boomAngle = 7; b.jibAngle = 9; b.alphaMain = 14; b.alphaJib = 14; b.aws = 5; b.awa = 0.5; b.sailNo = "";
    Vis v; v.snap(b); Geom sg; std::vector<float> uvk; shapeSails(b, v, F, look, sg, uvk);
    d["hull"] = geomDict(hull); d["sails"] = geomDict(sg, &uvk); d["loa"] = S.loa; d["mast_top"] = F.mastTop; d["name"] = S8(S.name); d["cloth"] = S8(look.cloth);
    return d;
  }
  void set_kite(int i, bool up, bool instant) {
    Sim* s = sim(); if (!s || i < 0 || i >= (int)s->boats.size()) return; Boat& b = *s->boats[i];
    if (!b.spec->kite.present) return; b.kiteUp = up; if (instant) b.kiteDeploy = up ? 1.0 : 0.0;
  }
  bool kite_up(int i) { Sim* s = sim(); return s && i >= 0 && i < (int)s->boats.size() && s->boats[i]->kiteDeploy > 0.5; }
};

void registerBoats() { GDREGISTER_CLASS(LfxBoats); }
}  // namespace lfxg

// Articulated sailors (see crew.h). Everything is generated straight into one Geom per boat each frame from cached
// ring tables: a figure is about 20 lathed segments (a few hundred vertices), so a fleet costs little CPU.
#include "crew.h"
#include <algorithm>
#include <cmath>

namespace lfx {
namespace {

inline Vec3 V(double x, double y, double z) { return Vec3((float)x, (float)y, (float)z); }
inline Vec3 mix(Vec3 a, Vec3 b, double t) { return a + (b - a) * (float)t; }
inline double smooth01(double x) { x = clampd(x, 0, 1); return x * x * (3 - 2 * x); }

struct Ring { float off, w, d, ny; };   // offset along the axis, half-width (X), half-depth (Z), axial part of the normal
// Lathe: elliptical rings along an axis, optional poles at both ends. X hints the width direction.
void lathe(Geom& g, Vec3 a, Vec3 axis, Vec3 xHint, const Ring* r, int n, bool poleA, bool poleB, float poleOffA, float poleOffB, Vec3 col, int seg) {
  Vec3 d = axis.norm(); if (d.length() < 0.5f) d = {0, 1, 0};
  Vec3 X = xHint - d * xHint.dot(d); if (X.length() < 1e-4f) { X = Vec3{1, 0, 0} - d * d.x; if (X.length() < 1e-4f) X = {0, 0, 1}; }
  X = X.norm(); Vec3 Z = d.cross(X);
  static float cs[3][12], sn[3][12]; static bool tab = false;
  if (!tab) { tab = true; const int S[3] = {5, 8, 10}; for (int q = 0; q < 3; q++) for (int k = 0; k < S[q]; k++) { cs[q][k] = std::cos(2 * 3.14159265f * k / S[q]); sn[q][k] = std::sin(2 * 3.14159265f * k / S[q]); } }
  int q = seg <= 5 ? 0 : seg <= 8 ? 1 : 2; seg = q == 0 ? 5 : q == 1 ? 8 : 10;
  uint32_t base = (uint32_t)(g.v.size() / 9);
  for (int i = 0; i < n; i++) {
    Vec3 c = a + d * r[i].off; float nr = std::sqrt(std::max(0.0f, 1 - r[i].ny * r[i].ny));
    for (int k = 0; k < seg; k++) {
      Vec3 p = c + X * (cs[q][k] * r[i].w) + Z * (sn[q][k] * r[i].d);
      Vec3 nn = (X * (cs[q][k] * r[i].d) + Z * (sn[q][k] * r[i].w)).norm() * nr + d * r[i].ny;
      g.vert(p, nn, col);
    }
  }
  for (int i = 0; i + 1 < n; i++) for (int k = 0; k < seg; k++) {
    uint32_t a0 = base + i * seg + k, a1 = base + i * seg + (k + 1) % seg, b0 = a0 + seg, b1 = a1 + seg;
    g.tri(a0, a1, b0); g.tri(a1, b1, b0);
  }
  if (poleA) { uint32_t p = g.vert(a + d * poleOffA, d * -1.0f, col); for (int k = 0; k < seg; k++) g.tri(p, base + (k + 1) % seg, base + k); }
  if (poleB) { uint32_t p = g.vert(a + d * poleOffB, d, col), l = base + (n - 1) * seg; for (int k = 0; k < seg; k++) g.tri(p, l + k, l + (k + 1) % seg); }
}
// Tapered limb with rounded ends.
void tube(Geom& g, Vec3 a, Vec3 b, Vec3 xHint, float wa, float da, float wb, float db, Vec3 col, int seg, bool caps = true) {
  Vec3 ax = b - a; float L = ax.length(); if (L < 1e-5f) return;
  float ra = std::min(wa, da), rb = std::min(wb, db);
  if (!caps) { Ring r[2] = {{0, wa, da, 0}, {L, wb, db, 0}}; lathe(g, a, ax, xHint, r, 2, false, false, 0, 0, col, seg); return; }
  Ring r[4] = {{-ra * 0.7f, wa * 0.72f, da * 0.72f, -0.7f}, {0, wa, da, 0}, {L, wb, db, 0}, {L + rb * 0.7f, wb * 0.72f, db * 0.72f, 0.7f}};
  lathe(g, a, ax, xHint, r, 4, true, true, -ra, L + rb, col, seg);
}
inline void rod(Geom& g, Vec3 a, Vec3 b, float r, Vec3 col, int seg = 5) { tube(g, a, b, {1, 0, 0}, r, r, r, r, col, seg, false); }
void ball(Geom& g, Vec3 c, Vec3 up, Vec3 xHint, float rw, float rh, float rd, Vec3 col, int seg) {
  Ring r[5]; const float lat[5] = {-0.87f, -0.5f, 0, 0.5f, 0.87f};
  for (int i = 0; i < 5; i++) { float cl = std::sqrt(1 - lat[i] * lat[i]); r[i] = {lat[i] * rh, cl * rw, cl * rd, lat[i]}; }
  lathe(g, c, up, xHint, r, 5, true, true, -rh, rh, col, seg);
}

// Two-bone IK: returns the middle joint; 'end' is moved onto the reachable range.
Vec3 ik2(Vec3 root, Vec3& end, float l1, float l2, Vec3 pole) {
  Vec3 dv = end - root; float d = dv.length();
  float dmax = (l1 + l2) * 0.995f, dmin = std::fabs(l1 - l2) + 0.02f;
  if (d < 1e-4f) { dv = {0, -1, 0}; d = dmin; }
  Vec3 dir = dv * (1.0f / dv.length());
  d = std::max(dmin, std::min(dmax, d)); end = root + dir * d;
  float a = (l1 * l1 - l2 * l2 + d * d) / (2 * d), h = std::sqrt(std::max(0.0f, l1 * l1 - a * a));
  Vec3 perp = pole - dir * pole.dot(dir); if (perp.length() < 1e-4f) perp = Vec3{0, 1, 0} - dir * dir.y;
  return root + dir * a + perp.norm() * h;
}

struct Kit { Vec3 top, sleeve, pfd, legs, shin, boot, skin, hat; bool hasPfd = true, helmet = false, harness = false; };
struct Pose {
  Vec3 pelvis, up{0, 1, 0}, fw{0, 0, -1};
  Vec3 footL, footR, handL, handR;      // ankle and hand targets (L/R are the figure's own left and right)
  Vec3 knee{0, 1, 0};                   // which way the knees bend
  Vec3 look{0, 0, -1};
};
Pose mixPose(const Pose& a, const Pose& b, double t) {
  if (t <= 0) return a; if (t >= 1) return b;
  Pose p; p.pelvis = mix(a.pelvis, b.pelvis, t); p.up = mix(a.up, b.up, t).norm(); p.fw = mix(a.fw, b.fw, t).norm();
  p.footL = mix(a.footL, b.footL, t); p.footR = mix(a.footR, b.footR, t); p.handL = mix(a.handL, b.handL, t); p.handR = mix(a.handR, b.handR, t);
  p.knee = mix(a.knee, b.knee, t).norm(); p.look = mix(a.look, b.look, t).norm(); return p;
}
struct Built { Vec3 handL, handR, chest, head, R, fw, up; };

// part: 0 whole figure, 1 helm view (legs and forearms only, so the camera at the helm's eyes is not blocked)
Built figure(Geom& g, const Pose& P, const Kit& K, float k, int lod, int part) {
  int seg = lod == 0 ? 8 : 5;
  Vec3 up = P.up.norm(), R = P.fw.cross(up); if (R.length() < 1e-3f) R = Vec3{1, 0, 0}; R = R.norm(); Vec3 fw = up.cross(R);
  Vec3 pel = P.pelvis, chestTop = pel + up * (0.48f * k), headC = chestTop + up * (0.19f * k) + fw * (0.015f * k);
  Vec3 look = P.look - up * (P.look.dot(up) * 0.6f); look = look.length() < 1e-3f ? fw : look.norm();
  Built o; o.chest = pel + up * (0.38f * k); o.head = headC; o.R = R; o.fw = fw; o.up = up;
  if (part == 0) {
    tube(g, pel - up * (0.05f * k), pel + up * (0.1f * k), R, 0.17f * k, 0.115f * k, 0.165f * k, 0.11f * k, K.legs, seg);
    tube(g, pel + up * (0.06f * k), chestTop - up * (0.03f * k), R, 0.158f * k, 0.105f * k, 0.19f * k, 0.115f * k, K.top, seg);
    if (K.hasPfd) tube(g, pel + up * (0.2f * k), chestTop - up * (0.035f * k), R, 0.185f * k, 0.135f * k, 0.2f * k, 0.14f * k, K.pfd, seg);
    if (K.harness) tube(g, pel + up * (0.02f * k), pel + up * (0.17f * k), R, 0.18f * k, 0.125f * k, 0.18f * k, 0.125f * k, K.boot, seg, false);
    if (lod == 0) rod(g, chestTop - up * (0.02f * k), headC - up * (0.05f * k), 0.048f * k, K.skin, 6);
    Vec3 hx = look.cross(up).norm();
    ball(g, headC, up, hx, 0.092f * k / (k < 0.9f ? 0.9f : 1), 0.112f * k / (k < 0.9f ? 0.9f : 1), 0.1f * k / (k < 0.9f ? 0.9f : 1), K.skin, seg);
    float hr = 0.1f * (k < 0.9f ? k / 0.9f : k);
    if (K.helmet) ball(g, headC + up * (0.022f * k) - look * (0.022f * k), up, hx, hr * 1.06f, hr * 1.08f, hr * 1.1f, K.hat, seg);
    else {
      Ring r[3] = {{0, hr * 1.0f, hr * 1.06f, 0}, {hr * 0.55f, hr * 0.9f, hr * 0.95f, 0.45f}, {hr * 0.95f, hr * 0.5f, hr * 0.55f, 0.85f}};
      lathe(g, headC + up * (0.035f * k), up, hx, r, 3, false, true, 0, hr * 1.12f, K.hat, seg);
      if (lod == 0) tube(g, headC + up * (0.05f * k) + look * (0.07f * k), headC + up * (0.035f * k) + look * (0.185f * k), hx, 0.075f * k, 0.012f * k, 0.06f * k, 0.01f * k, K.hat, 6);
      if (lod == 0) tube(g, headC + up * (0.012f * k) + look * (0.082f * k) - hx * (0.05f * k), headC + up * (0.012f * k) + look * (0.082f * k) + hx * (0.05f * k), up, 0.018f * k, 0.014f * k, 0.018f * k, 0.014f * k, V(0.08, 0.08, 0.1), 5);  // sunglasses
    }
  }
  // legs
  for (int s = -1; s <= 1; s += 2) {
    Vec3 hip = pel + R * (s * 0.09f * k), ankle = s < 0 ? P.footL : P.footR;
    Vec3 knee = ik2(hip, ankle, 0.43f * k, 0.42f * k, P.knee + R * (s * 0.12f));
    tube(g, hip, knee, R, 0.078f * k, 0.078f * k, 0.058f * k, 0.058f * k, K.legs, seg);
    tube(g, knee, ankle, R, 0.055f * k, 0.055f * k, 0.04f * k, 0.04f * k, K.shin, seg);
    if (lod == 0) {
      Vec3 sd = (ankle - knee).norm(), fd = fw - sd * fw.dot(sd); if (fd.length() < 0.2f) fd = up - sd * up.dot(sd); fd = fd.norm();
      tube(g, ankle - fd * (0.03f * k), ankle + fd * (0.16f * k) + sd * (0.02f * k), sd.cross(fd), 0.046f * k, 0.042f * k, 0.042f * k, 0.03f * k, K.boot, 6);
    }
  }
  // arms
  for (int s = -1; s <= 1; s += 2) {
    Vec3 sh = chestTop + R * (s * 0.19f * k) - up * (0.035f * k), hand = s < 0 ? P.handL : P.handR;
    Vec3 elbow = ik2(sh, hand, 0.29f * k, 0.26f * k, up * -0.7f - fw * 0.45f + R * (s * 0.55f));
    if (part == 0) tube(g, sh, elbow, R, 0.052f * k, 0.052f * k, 0.042f * k, 0.042f * k, K.top, seg);
    tube(g, elbow, hand, R, 0.04f * k, 0.04f * k, 0.032f * k, 0.032f * k, K.sleeve, seg);
    if (lod == 0) ball(g, hand + (hand - elbow).norm() * (0.035f * k), (hand - elbow).norm(), R, 0.036f * k, 0.05f * k, 0.026f * k, K.skin, 6);
    (s < 0 ? o.handL : o.handR) = hand;
  }
  return o;
}

}  // namespace

Geom farCrewFigure() {
  Geom g; Kit K; K.top = hexColor(0x2e6fd2); K.sleeve = K.top; K.pfd = hexColor(0xff6f00); K.legs = hexColor(0x2a3340); K.shin = K.legs; K.boot = K.legs; K.skin = hexColor(0xe0b391); K.hat = hexColor(0xf0f0f0);
  Pose P; P.pelvis = {0, 0.09f, 0}; P.up = Vec3{0, 1, -0.1f}.norm(); P.fw = {0, 0, -1};
  P.footL = {-0.1f, -0.2f, -0.5f}; P.footR = {0.1f, -0.2f, -0.5f}; P.handL = {-0.2f, 0.25f, -0.35f}; P.handR = {0.2f, 0.25f, -0.35f}; P.knee = {0, 1, -0.3f};
  figure(g, P, K, 1, 1, 0); return g;
}

void buildCrew(const Boat& b, const BoatFrame& F, const BoatLook& look, CrewState& st, double t, bool helmView, int lod, Geom& g) {
  const BoatSpec& S = *b.spec; bool cat = S.isCat(), dinghy = S.isDinghy() || cat, big = S.isBig();
  int target = b.mainSide ? b.mainSide : b.tack();
  double dt = st.t < 0 ? 0 : clampd(t - st.t, 0, 0.2); st.t = t;
  double hk = clampd(b.hike, 0, 1);
  if (!st.init) { st.side = target; st.init = true; st.sheetPrev = b.mainSheet; st.jibPrev = b.jibSheet; st.kitePrev = b.kiteDeploy; }
  double rate = 2.0 / (dinghy ? 1.3 : big ? 3.2 : 2.2);   // full crossing (-1 -> +1) time in a tack or gybe
  st.side += clampd(target - st.side, -rate * dt, rate * dt);
  if (dt > 0) {
    double dm = std::fabs(b.mainSheet - st.sheetPrev) / dt, dj = (std::fabs(b.jibSheet - st.jibPrev) + std::fabs(b.kiteSheet * 0)) / dt, dkd = std::fabs(b.kiteDeploy - st.kitePrev) / dt;
    st.pump += (clampd(dm * 6, 0, 1) - st.pump) * std::min(1.0, dt * 5);
    st.grind += (clampd(dj * 8, 0, 1) - st.grind) * std::min(1.0, dt * (dj > 0.01 ? 6 : 0.7));
    bool bowWork = dkd > 0.01 || (b.kiteUp && std::fabs(st.side) < 0.8 && S.hasKite());
    st.bow += clampd((bowWork ? 1 : 0) - st.bow, -dt / 2.5, dt / 1.2);
    bool lightAir = b.twsW < 2.7 && hk < 0.1 && !b.capsized;
    st.light += clampd((lightAir ? 1 : 0) - st.light, -dt / 3, dt / 3);
    st.sheetPhase += dt * (7 + 6 * st.pump);
  }
  st.sheetPrev = b.mainSheet; st.jibPrev = b.jibSheet; st.kitePrev = b.kiteDeploy;
  double cs = st.side, side = cs >= 0 ? 1 : -1, crossing = 1 - std::fabs(cs);   // 0 settled .. 1 mid-boat
  double crossW = smooth01((crossing - 0.08) / 0.35), light = smooth01(st.light);

  // ---- tiller and extension (the tiller is not part of the static hull: it follows the rudder)
  Vec3 tip = F.tillerTip; bool wheel = F.wheels > 0;
  if (F.tillers == 1) {
    Vec3 v = F.tillerTip - F.tillerPivot; float c = std::cos((float)b.rudder), s = std::sin((float)b.rudder);
    tip = F.tillerPivot + Vec3{v.x * c + v.z * s, v.y, -v.x * s + v.z * c};
    rod(g, F.tillerPivot, tip, (float)F.tillerR, F.tillerCol, 6);
  }
  if (b.capsized && !dinghy) return;

  // ---- kit
  static const uint32_t tops[] = {0xd0342c, 0x1d4e89, 0xf2b705, 0x2e7d32, 0x37474f, 0xe0e0e0, 0x6a1b9a, 0xef6c00, 0x00838f, 0xfafafa};
  static const uint32_t pfds[] = {0xff6f00, 0xd32f2f, 0x1565c0, 0x212121, 0xfdd835, 0x2e7d32};
  static const uint32_t skins[] = {0xe0b391, 0xc68b62, 0x8d5a3b, 0xf1c9a5, 0xa86f4c};
  static const uint32_t hats[] = {0xf5f5f5, 0x1b2a41, 0xc62828, 0xf5f5f5, 0x37474f, 0xfbc02d};
  float k = S.id == "optimist" ? 0.8f : S.id == "ilca4" || S.id == "club420" ? 0.94f : 1.0f;   // child / youth / adult (1.75 m)
  int n = std::max(1, (int)std::lround(S.crew * clampd(b.crewFactor, 0.05, 1)));
  auto kitFor = [&](int i) {
    Kit K; unsigned h = (unsigned)(b.id * 7 + i * 3);
    K.skin = hexColor(skins[(b.id + i * 2) % 5]);
    if (dinghy) {
      K.top = hexColor(tops[(h + 1) % 10]); K.sleeve = (h % 3 == 0) ? K.skin : K.top; K.pfd = hexColor(pfds[h % 6]); K.hasPfd = true;
      K.legs = hexColor(0x1c2026); K.shin = (h % 2) ? K.skin : K.legs; K.boot = hexColor(0x15171a); K.hat = hexColor(hats[h % 6]);
      K.helmet = cat || S.trapeze > 0; if (K.helmet) K.hat = hexColor(hats[(h + 2) % 6]);
      K.harness = S.trapeze > 0 && i >= n - S.trapeze;
    } else {
      K.top = hexColor(tops[(unsigned)(b.id * 3) % 10]); K.sleeve = K.top; K.pfd = hexColor(0x263238); K.hasPfd = (S.group == "offshore") || ((h % 4) == 0);
      K.legs = hexColor((b.id % 2) ? 0x2a3340 : 0x5d5a4e); K.shin = (h % 3 == 1) ? K.skin : K.legs; K.boot = hexColor(0xe8e8e8); K.hat = hexColor(hats[(unsigned)(b.id + i) % 6]);
    }
    return K;
  };

  // ---- geometry helpers
  double c0 = F.cockS0, c1 = F.cockS1; bool hasCock = c1 > c0 + 0.02;
  if (!hasCock) { c0 = cat ? 0.2 : 0.28; c1 = cat ? 0.5 : 0.52; }
  auto hb = [&](double s) { return F.halfBeam(clampd(s, 0, 1)); };
  auto gun = [&](double s) { return F.sheer(clampd(s, 0, 1)); };
  auto sole = [&](double s) { return hasCock && s >= F.cockS0 && s <= F.cockS1 ? F.soleAt(s) : (cat ? gun(s) - 0.04 : F.deckAt(clampd(s, 0, 1))); };
  Vec3 boomBlock = V(std::sin(b.boomAngle * D2R) * F.boomLen * 0.55, F.boomH - 0.06, F.mastZ + std::cos(b.boomAngle * D2R) * F.boomLen * 0.55);
  Vec3 eye = V(side * std::max(0.2, std::min(S.beam / 2 + 0.15, S.hikeMin + (S.hikeMax - S.hikeMin) * hk + 0.1)), S.eyeH, std::fabs(S.eyeX) + 0.1);
  double pumpOsc = std::sin(st.sheetPhase) * st.pump;

  // seated on the side deck / hull, sitting in .. hiking hard (h 0..1)
  auto seatPose = [&](double s, double sd, double h, bool faceOut) {
    Pose P; double z = F.zAt(s), half = hb(s), gy = gun(s), so = sole(s);
    double lean = -0.1 + 0.94 * h * h * (3 - 2 * h) * (dinghy ? 1 : 0.4);
    double px = half - (dinghy ? 0.17 : 0.14) + (dinghy ? 0.2 : 0.06) * h;
    P.pelvis = V(sd * px, gy + 0.085 * k + 0.03 * h, z);
    if (faceOut) {   // keelboat rail: legs over the side, leaning on the lifeline
      P.up = V(sd * (0.1 + 0.3 * h), 1, -0.12).norm(); P.fw = V(sd, 0, -0.15).norm();
      P.footL = V(sd * (half + 0.2), gy - 0.4 * k, z + sd * 0.1); P.footR = V(sd * (half + 0.2), gy - 0.4 * k, z - sd * 0.1);
      if (sd < 0) std::swap(P.footL, P.footR);
      P.knee = V(sd, 0.6, 0);
    } else {
      P.up = V(sd * std::sin(lean), std::cos(lean), -0.1 * (1 - h)).norm(); P.fw = V(-sd * 0.8, 0, -0.6).norm();
      double fx = clampd(px - 0.7 * k, hasCock ? -F.cockHalfW + 0.1 : -0.2, std::max(0.05, (hasCock ? F.cockHalfW : half) - 0.12));
      Vec3 fa = V(sd * fx, so + 0.07, z - 0.16), fb = V(sd * (fx + 0.03), so + 0.07, z + 0.1);   // forward foot, aft foot
      // sitting on starboard facing inboard: the right foot is the forward one
      if (sd > 0) { P.footR = fa; P.footL = fb; } else { P.footL = fa; P.footR = fb; }
      P.knee = V(sd * 0.15, 1, -0.1);
    }
    return P;
  };
  // crouched low in the boat at lateral position x (crossing in a tack, or sitting to leeward in a drifter)
  auto crouchPose = [&](double s, double x, double duck) {
    Pose P; double z = F.zAt(s), so = sole(s);
    P.pelvis = V(x, so + (0.3 + 0.12 * (1 - duck)) * k, z + 0.05);
    P.up = V(0, 1 - 0.35 * duck, -0.35 - 0.45 * duck).norm(); P.fw = V(0, -0.5 * duck, -1).norm();
    P.footL = V(x - 0.13, so + 0.07, z + 0.02); P.footR = V(x + 0.13, so + 0.07, z - 0.12);
    P.knee = V(0, 0.8, -1);
    return P;
  };
  // out on the trapeze wire: feet on the gunwale, body straight
  auto trapPose = [&](double s, double sd, double h) {
    Pose P; double z = F.zAt(s), half = hb(s) + (cat ? S.hullBeam * 0.3 : 0), gy = gun(s) + 0.04;
    double ang = (52 + 30 * h) * D2R; Vec3 dir = V(sd * std::sin(ang), std::cos(ang), 0);
    Vec3 feet = V(sd * half, gy, z);
    P.pelvis = feet + dir * (0.82f * k); P.up = dir; P.fw = V(0, 0, -1);
    Vec3 fa = feet + V(0, 0, -0.22), fb = feet + V(0, 0, 0.12);
    if (sd > 0) { P.footL = fa; P.footR = fb; } else { P.footR = fa; P.footL = fb; }   // facing forward: the inboard... forward foot leads
    P.knee = V(0, 1, 0) * 0.3f + dir * -0.2f + V(0, 0.4, 0);
    return P;
  };
  auto setHands = [&](Pose& P, Vec3 fwdHand, Vec3 aftHand, double sd) {
    // which of the figure's hands is the aft one depends on which way it faces
    Vec3 up = P.up.norm(), R = P.fw.cross(up).norm();
    if (R.z > 0) { P.handR = aftHand; P.handL = fwdHand; } else { P.handL = aftHand; P.handR = fwdHand; }
    (void)sd;
  };
  auto chestOf = [&](const Pose& P) { return P.pelvis + P.up.norm() * (0.4f * k); };
  auto restHands = [&](Pose& P) {   // hands resting on the thighs / in the lap
    Vec3 up = P.up.norm(), R = P.fw.cross(up).norm(), fw = up.cross(R), c = chestOf(P);
    P.handL = c + fw * (0.28f * k) - up * (0.3f * k) - R * (0.12f * k); P.handR = c + fw * (0.28f * k) - up * (0.3f * k) + R * (0.12f * k);
  };
  auto emit = [&](const Pose& P, int i, bool isHelm) {
    Kit K = kitFor(i);
    Vec3 headGuess = P.pelvis + P.up.norm() * (0.67f * k);
    if (helmView && !isHelm && (headGuess - eye).length() < 1.25f) return Built{};   // nobody within arm's reach of the camera
    return figure(g, P, K, k, lod, helmView && isHelm ? 1 : 0);
  };

  // ---- capsized dinghy: standing on the centreboard, leaning back on the gunwale
  if (b.capsized) {
    double roll = -sgn(b.phi) * 1.45; Vec3 upB = V(std::sin(roll), std::cos(roll), 0);
    double zb = -S.keel.x, sgx = upB.x >= 0 ? 1 : -1;
    for (int i = 0; i < std::min(n, 2); i++) {
      Pose P; double z = zb + i * 0.5 - 0.1;
      Vec3 feet = V(sgx * 0.02, -std::max(0.35, S.draft * 0.55), z) + upB * 0.03f;
      Vec3 dir = (upB * 0.9f + V(0, -0.5, 0)).norm();
      P.pelvis = feet + dir * (0.8f * k); P.up = dir; P.fw = V(0, 1, 0);
      P.footL = feet + V(0, 0, -0.1); P.footR = feet + V(0, 0, 0.1); P.knee = V(0, 1, 0) + upB * 0.3f;
      Vec3 grab = V(sgx * hb(0.45), gun(0.45), z);
      P.handL = grab + V(0, 0, -0.15); P.handR = grab + V(0, 0, 0.15); P.look = V(0, 1, 0);
      emit(P, i, i == 0);
    }
    return;
  }

  Vec3 glance = V(0, 0, -1);
  { double ph = std::fmod(t * 0.09 + b.id * 0.37, 1.0); if (ph < 0.14) glance = V(side * 0.8, 0, -0.6).norm(); }   // a look upwind for the next puff

  if (dinghy) {
    for (int i = 0; i < n; i++) {
      double f = n == 1 ? 0.58 : n == 2 ? (i == 0 ? 0.3 : 0.82) : (i == 0 ? 0.2 : i == 1 ? 0.55 : 0.88);
      double s = c0 + (c1 - c0) * f; bool isHelm = i == 0;
      bool canTrap = S.trapeze > 0 && i >= n - S.trapeze;
      double trapW = canTrap ? smooth01((hk - 0.45) / 0.3) * (1 - crossW) : 0;
      Pose P = seatPose(s, side, canTrap ? std::min(hk * 1.6, 1.0) * (1 - trapW) : hk, false);
      restHands(P);
      if (trapW > 0) P = mixPose(P, trapPose(s, side, clampd((hk - 0.45) / 0.55, 0, 1)), trapW);
      if (light > 0 && trapW <= 0) P = mixPose(P, crouchPose(s, -side * hb(s) * 0.35, 0.2), light);
      if (crossW > 0) P = mixPose(P, crouchPose(s - (isHelm ? 0 : 0.02), cs * (hb(s) - 0.2), 1.0), crossW);
      Vec3 up = P.up.norm(), R = P.fw.cross(up).norm(), fw = up.cross(R), chest = chestOf(P);
      Vec3 fwdHand = chest + fw * (0.3f * k) - up * (0.2f * k) + V(0, 0, -0.08), aftHand = chest + fw * (0.26f * k) - up * (0.24f * k) + V(0, 0, 0.12);
      if (isHelm) {
        Vec3 toBoom = (boomBlock - chest).norm();
        fwdHand = chest + fw * (0.26f * k) - up * (0.14f * k) + V(0, 0, -0.06) + toBoom * (float)((0.1 - 0.16 * (1 - b.mainSheet) * 0.5 - 0.1 * pumpOsc) * k);
        if (F.tillers > 0) { Vec3 d = aftHand - tip; float L = d.length(); if (L > F.extLen) aftHand = tip + d * (float)(F.extLen / L); }
        P.look = glance.z > -0.99f ? glance : (V(0, F.boomH + 0.45 * S.mastHeight, F.mastZ) - chest).norm();
      } else if (trapW > 0.5) {
        Vec3 hound = V(0, F.hound, F.mastZ); fwdHand = P.pelvis + up * (0.2f * k) + (hound - P.pelvis).norm() * (0.5f * k);
        aftHand = chest - up * (0.12f * k) + V(-side * 0.3, 0.1, -0.1);
        P.look = V(0, 0, -1);
      } else { fwdHand = fwdHand + V(-side * 0.08, 0.02 + 0.03 * std::sin(st.sheetPhase * 0.5) * st.grind, -0.05); P.look = (V(0, F.boomH + 0.3 * S.mastHeight, F.jibTackZ * 0.5 + F.mastZ * 0.5) - chest).norm(); }
      if (isHelm && trapW > 0.5) { fwdHand = chest - up * (0.1f * k) + V(-side * 0.3, 0.1, -0.15); }
      setHands(P, fwdHand, aftHand, side);
      Built o = emit(P, i, isHelm);
      if (helmView && !isHelm && o.up.length() < 0.5f) continue;
      Vec3 aH = o.R.z > 0 ? o.handR : o.handL, fH = o.R.z > 0 ? o.handL : o.handR;
      if (isHelm) {
        if (F.tillers > 0) { Vec3 d = (aH - tip); float L = d.length(); if (L > 1e-3f) rod(g, tip, tip + d * (float)(std::max((double)L + 0.06, std::min(F.extLen, L + 0.25)) / L), 0.011f, V(0.1, 0.1, 0.11), 5); }
        if (lod == 0) rod(g, fH, boomBlock, 0.006f, V(0.85, 0.85, 0.8), 5);   // mainsheet from the hand to the boom
      }
      if (canTrap && trapW > 0.3) rod(g, P.pelvis + up * (0.12f * k), V(0, F.hound, F.mastZ), 0.004f, V(0.75, 0.77, 0.8), 5);   // trapeze wire
    }
    return;
  }

  // ---- keelboats
  double sHelm, zHelm;
  int w = side > 0 ? 0 : std::min(1, F.wheels - 1);   // windward wheel of a twin-wheel boat
  Vec3 wc = wheel ? F.wheelC[std::max(0, w)] : Vec3{};
  if (wheel) { zHelm = wc.z + 0.42; sHelm = F.sAt(zHelm); }
  else { zHelm = (F.tillers ? F.tillerTip.z : F.zAt(c0 + 0.25 * (c1 - c0))) - 0.1; sHelm = clampd(F.sAt(zHelm), c0 + 0.02, c1); zHelm = F.zAt(sHelm); }
  // rail spots forward of the helm and trimmers
  double sTrimMain = clampd(sHelm + 0.75 / S.loa, c0, c1), sTrimJib = clampd(sTrimMain + 0.7 / S.loa, c0, c1);
  int railN = std::max(0, n - (n >= 5 ? 3 : n >= 3 ? 2 : 1));
  double zB = F.zAt(std::max(sTrimJib, sHelm)) - 0.55, zA = F.mastZ + 0.35, sp = railN > 0 ? std::min(0.58, std::max(0.3, (zB - zA) / railN)) : 0.5;
  double zc = F.zAt(c1) - 0.15, z0 = std::max(zA, zc - railN * sp * 0.5); z0 = std::min(z0, zB - (railN - 1) * sp);
  int railK = 0;
  for (int i = 0; i < n; i++) {
    Pose P; bool isHelm = i == 0;
    if (isHelm) {
      if (wheel) {
        double so = sole(sHelm), x = wc.x + side * 0.06;
        P.pelvis = V(x, so + 0.9 * k, zHelm); P.up = V(side * 0.07, 1, -0.06).norm(); P.fw = V(0, 0, -1);
        P.footL = V(x - 0.17, so + 0.07, zHelm + 0.02); P.footR = V(x + 0.17, so + 0.07, zHelm + 0.02); P.knee = V(0, 0.2, -1);
        double a = b.rudder * 2.2, R0 = F.wheelR;
        P.handL = wc + V(-std::sin(0.9 - a) * R0, std::cos(0.9 - a) * R0 * 0.9, 0.03); P.handR = wc + V(std::sin(0.9 + a) * R0, std::cos(0.9 + a) * R0 * 0.9, 0.03);
        P.look = glance.z > -0.99f ? glance : V(0, 0.2, -1).norm();
      } else {
        double h = clampd(hk * 0.8, 0, 1);
        P = seatPose(sHelm, side, h, false);
        P.pelvis.x = (float)(side * std::max(std::min(hb(sHelm) - 0.16, F.cockHalfW + 0.14) + (hb(sHelm) - 0.16 - std::min(hb(sHelm) - 0.16, F.cockHalfW + 0.14)) * h, 0.2));
        P.fw = V(-side * 0.55, 0, -0.85).norm();
        if (light > 0) P = mixPose(P, seatPose(sHelm, -side, 0, false), light * 0.0);
        if (crossW > 0) P = mixPose(P, crouchPose(sHelm, cs * (F.cockHalfW), 0.5), crossW);
        Vec3 up = P.up.norm(), R = P.fw.cross(up).norm(), fw = up.cross(R), chest = chestOf(P);
        Vec3 aftHand = chest + fw * (0.24f * k) - up * (0.24f * k) + V(0, 0, 0.14), fwdHand = chest + fw * (0.26f * k) - up * (0.3f * k) + V(0, 0, -0.1);
        Vec3 d = aftHand - tip; float L = d.length(); if (L > F.extLen) aftHand = tip + d * (float)(F.extLen / L);
        if (n <= 2) fwdHand = chest + fw * (0.26f * k) - up * (0.16f * k) + (boomBlock - chest).norm() * (float)(0.1 - 0.1 * pumpOsc);
        setHands(P, fwdHand, aftHand, side);
        P.look = glance.z > -0.99f ? glance : V(-side * 0.2, 0.25, -1).norm();
      }
      Built o = emit(P, i, true);
      if (!wheel && F.tillers > 0) { Vec3 aH = o.R.z > 0 ? o.handR : o.handL; Vec3 d = aH - tip; float L = d.length(); if (L > 1e-3f) rod(g, tip, tip + d * ((L + 0.06f) / L), 0.012f, V(0.1, 0.1, 0.11), 5); }
      continue;
    }
    bool mainTrim = n >= 3 && i == 1, jibTrim = n >= 5 && i == 2, bowman = n >= 4 && i == n - 1;
    if (mainTrim) {
      P = seatPose(sTrimMain, side, clampd(hk * 0.7, 0, 1), false);
      P.pelvis.x = (float)(side * std::max(0.25, std::min(hb(sTrimMain) - 0.16, F.cockHalfW + 0.14)));
      if (crossW > 0) P = mixPose(P, crouchPose(sTrimMain, cs * F.cockHalfW, 0.6), crossW);
      Vec3 up = P.up.norm(), R = P.fw.cross(up).norm(), fw = up.cross(R), chest = chestOf(P), toBoom = (boomBlock - chest).norm();
      Vec3 h1 = chest + fw * (0.22f * k) - up * (0.12f * k) + toBoom * (float)(0.14 - 0.12 * pumpOsc), h2 = h1 - toBoom * 0.16f - up * 0.05f;
      setHands(P, h1, h2, side); P.look = (V(0, F.boomH + 0.5 * S.mastHeight, F.mastZ) - chest).norm();
      Built o = emit(P, i, false); if (lod == 0 && o.up.length() > 0.5f) rod(g, o.R.z > 0 ? o.handL : o.handR, boomBlock, 0.007f, V(0.85, 0.85, 0.8), 5);
      continue;
    }
    // rail / trimmer / bow
    double z = z0 + railK * sp, s = F.sAt(z); railK += jibTrim ? 0 : 1;
    if (jibTrim) { s = sTrimJib; z = F.zAt(s); }
    double h = smooth01((hk - 0.2) / 0.3);
    Pose in = seatPose(s, side, 0, false);   // sitting inboard on the deck / cockpit edge, facing in
    in.pelvis.x = (float)(side * std::max(0.2, hb(s) - 0.4)); in.pelvis.y = (float)(std::max((double)in.pelvis.y, F.deckAt(clampd(s, 0, 1)) + 0.09)); in.up = V(-side * 0.12, 1, -0.1).norm();
    if (!(hasCock && s >= F.cockS0 && s <= F.cockS1)) { in.footL.y = in.footR.y = (float)(F.deckAt(clampd(s, 0, 1)) + 0.06); in.footL.x = in.footR.x = (float)(side * std::max(0.0, hb(s) - 1.0)); in.footL.z -= 0.05f; }
    restHands(in);
    Pose out = seatPose(s, side, clampd((hk - 0.3) / 0.7, 0, 1), true);
    { Vec3 up = out.up.norm(), R = out.fw.cross(up).norm(), fw = up.cross(R), c = chestOf(out); out.handL = c + fw * 0.3f - up * 0.02f - R * 0.2f; out.handR = c + fw * 0.3f - up * 0.02f + R * 0.2f; }   // forearms on the lifeline
    P = mixPose(in, out, h);
    if (light > 0) { Pose lee = seatPose(s, -side, 0, false); lee.pelvis.x = (float)(-side * std::max(0.2, hb(s) - 0.4)); lee.pelvis.y = in.pelvis.y; lee.footL.y = lee.footR.y = in.footL.y; restHands(lee); P = mixPose(P, lee, light); }
    if (jibTrim && !F.winches.empty()) {   // at the leeward winch while the sheet is moving, in light air, or with the kite up
      double atW = std::max({smooth01(st.grind * 1.5), light, b.kiteUp ? 1.0 : 0.0});
      if (atW > 0) {
        Vec3 wv = F.winches[0]; wv.x *= (float)-side; double so = sole(F.sAt(wv.z));
        Pose W; W.pelvis = V(wv.x + side * 0.42, so + 0.52 * k, wv.z + 0.12); W.up = V(-side * 0.45, 1, -0.1).norm(); W.fw = V(-side, -0.2, -0.1).norm();
        W.footL = V(wv.x + side * 0.3, so + 0.07, wv.z + 0.25); W.footR = V(wv.x + side * 0.34, so + 0.07, wv.z - 0.1); W.knee = V(-side, 0.6, 0);
        double a = st.sheetPhase * 1.3; Vec3 hnd = wv + V(std::cos(a) * 0.13 * st.grind, 0.1, std::sin(a) * 0.13 * st.grind);
        W.handL = hnd + V(0, 0.02, 0.03); W.handR = hnd + V(0, 0, -0.03); W.look = V(0, 0.7, -0.7).norm();
        P = mixPose(P, W, atW);
      }
    }
    if (crossW > 0) {   // over the cabin top, crouched, staggered a little along the rail
      Pose X = crouchPose(s, cs * (hb(s) - 0.25), 0.7); X.pelvis.y = (float)(F.deckAt(clampd(s, 0, 1)) + 0.5 * k + 0.25 * crossing);
      X.footL.y = X.footR.y = X.pelvis.y - 0.4f * k; Vec3 c = chestOf(X); X.handL = c + V(-0.2, -0.35, -0.3); X.handR = c + V(0.2, -0.35, -0.3);
      P = mixPose(P, X, crossW);
    }
    if (bowman && st.bow > 0) {   // foredeck work: sets, drops and gybes
      double zb = F.mastZ - (F.mastZ - F.bowZ) * 0.45, sb = F.sAt(zb), dy = F.deckAt(clampd(sb, 0, 1));
      Pose Bw; Bw.pelvis = V(side * 0.15, dy + 0.86 * k, zb); Bw.up = V(0, 1, -0.12).norm(); Bw.fw = V(-side * 0.3, 0, -1).norm();
      Bw.footL = V(side * 0.15 - 0.16, dy + 0.07, zb + 0.08); Bw.footR = V(side * 0.15 + 0.16, dy + 0.07, zb - 0.1); Bw.knee = V(0, 0.2, -1);
      double a = t * 5; Vec3 c = chestOf(Bw);
      Bw.handL = c + V(-0.18, 0.25 + 0.12 * std::sin(a), -0.32); Bw.handR = c + V(0.18, 0.25 - 0.12 * std::sin(a), -0.32); Bw.look = V(0, 0.8, -0.6).norm();
      P = mixPose(P, Bw, smooth01(st.bow));
    }
    if (P.look.z > -0.2f && h < 0.5) P.look = V(0, 0.1, -1).norm();
    if (h >= 0.5 && crossW <= 0) P.look = V(side * 0.6, 0, -0.8).norm();
    emit(P, i, false);
  }
}

}  // namespace lfx

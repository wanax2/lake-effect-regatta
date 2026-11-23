// VPP core shared by tools/vpp.cpp and tests/physics_validate.cpp: steady-state sailing of the game's own Boat model.
#pragma once
#include "../src/physics.h"
#include "json.hpp"
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <map>
#include <functional>
#include <vector>
namespace vppcore {
using namespace lfx;
using json = nlohmann::json;
struct Pt { double bsp = 0, heel = 0, lee = 0, rud = 0, flat = 0, twist = 0; bool kite = false; bool capsized = false; };
// Standard lake sea state used for calibration and polars (short-fetch chop that builds with the wind)
static inline void calSea(double twsKn, double& hs, double& lp) { hs = clampd(0.02 * std::pow(std::max(0.0, twsKn - 4), 1.25), 0, 1.0); double tp = 1.8 + 2.6 * hs; lp = 1.56 * tp * tp; }

// Sail one point to steady state. twa in degrees (starboard tack), tws in knots at 10 m.
static inline Pt sailPoint(const BoatSpec& S, double twsKn, double twaDeg, bool kite, double guess, double simT = 28, const std::function<void(Boat&)>& setup = nullptr) {
  Boat b(S.id);
  if (setup) setup(b);   // e.g. fixed manual sail controls
  b.setWind(twsKn * KN, 0);
  double target = -twaDeg * D2R;  // wind from north, starboard tack (wind on the starboard side)
  b.psi = target; b.u = guess * KN * 0.8; b.kiteUp = kite; b.kiteDeploy = kite ? 1 : 0; b.hike = 1; b.board = 1;
  b.mainSheet = b.jibSheet = clampd(twaDeg / 150, 0.1, 1); b.kiteSheet = 0.5;
  if (S.waterBallast > 0) b.wbFill = (twaDeg < 125 && twsKn > 7) ? clampd((twsKn - 7) / 5, 0, 1) : 0;  // tanks already set (transfer takes longer than the run)
  double hs, lp; calSea(twsKn, hs, lp); b.seaLp = lp;
  const double dt = 1.0 / 30; int n = (int)(simT / dt), avgFrom = (int)(n * 0.7);
  double su = 0, sh = 0, sl = 0, sr = 0, herr = 0; int cnt = 0;
  double maxR = S.rudder.maxAngle * D2R, integ = 0;
  for (int i = 0; i < n; i++) {
    double err = wrapPi(target - b.psi), sp = std::max(0.6, std::fabs(b.u));
    integ = clampd(integ + err * dt * 0.6, -0.4, 0.4);
    double want = clampd(err * clampd(2.5 / sp, 0.3, 2.0) + integ - b.r * clampd(3.0 / sp, 0.4, 2.5), -maxR * 0.8, maxR * 0.8);
    b.rudder += clampd(want - b.rudder, -1.2 * dt, 1.2 * dt);
    double ht = b.heelTarget();
    b.autoTrim(dt, ht); b.autoHike(dt, ht); b.autoBoard(dt);
    b.step(dt, hs);
    if (std::getenv("VPPTRACE") && i % 20 == 0) std::printf("   t %5.1f u %5.2f phi %6.2f p %6.3f psiErr %5.2f awa %6.1f hike %.2f main %.2f kite %.2f drive %5.0f side %5.0f\n", i * dt, b.u / KN, b.phi * R2D, b.p, wrapPi(target - b.psi) * R2D, b.awa * R2D, b.hike, b.mainSheet, b.kiteSheet, b.drive, b.side);
    if (b.capsized) { Pt p; p.capsized = true; p.kite = kite; return p; }
    if (i >= avgFrom) { herr += std::fabs(wrapPi(target - b.psi)); su += b.u; sh += std::fabs(b.phi); sl += std::fabs(b.leeway); sr += std::fabs(b.rudder); cnt++; }
  }
  if (std::getenv("VPPDBG")) std::printf("  dbg awa %.1f aws %.1f alphaM %.1f alphaJ %.1f alphaK %.1f sheets %.2f/%.2f/%.2f herr %.1f flat %.2f twist %.2f dp %.2f drive %.0f side %.0f resist %.0f hike %.2f board %.2f planing %.2f\n",
      b.awa * R2D, b.aws / KN, b.alphaMain, b.alphaJib, b.alphaKite, b.mainSheet, b.jibSheet, b.kiteSheet, herr / std::max(1, cnt) * R2D, b.flat, b.twist, b.depowerState, b.drive, b.side, b.resist, b.hike, b.board, b.planing);
  Pt p; p.flat = b.flat; p.twist = b.twist; p.bsp = su / cnt / KN; p.heel = sh / cnt * R2D; p.lee = sl / cnt * R2D; p.rud = sr / cnt * R2D; p.kite = kite;
  return p;
}
static inline bool kiteUsable(const BoatSpec& S, double twa) { return S.kite.present && twa >= (S.kite.type == SailType::Sym ? 75 : 50); }
static inline Pt bestPoint(const BoatSpec& S, double tws, double twa, double guess) {
  Pt a = sailPoint(S, tws, twa, false, guess);
  if (a.capsized) a = sailPoint(S, tws, twa, false, guess * 0.4);  // start-up transient: try again from a gentler start
  if (kiteUsable(S, twa)) { Pt k = sailPoint(S, tws, twa, true, std::max(guess, a.bsp)); if (k.bsp > a.bsp) return k; }
  return a;
}
struct Opt { double ang = 0, vmg = 0, bsp = 0; bool kite = false; };
// beat: maximise bsp*cos(twa); run: maximise bsp*cos(180-twa)
static inline Opt optimise(const BoatSpec& S, double tws, bool beat, double guess) {
  std::vector<double> angs;
  if (beat) for (double a = 29; a <= 65; a += 3) angs.push_back(a);
  else for (double a = 124; a <= 180; a += 8) angs.push_back(a);
  std::vector<double> v; Opt best; best.vmg = -1;
  for (double a : angs) {
    Pt p = bestPoint(S, tws, a, guess); guess = std::max(0.3, p.bsp);
    double ca = a + p.lee;  // course made good includes leeway
    double vm = p.bsp * (beat ? std::cos(ca * D2R) : -std::cos(std::min(180.0, ca) * D2R));
    v.push_back(vm);
    if (vm > best.vmg) { best.vmg = vm; best.ang = a; best.bsp = p.bsp; best.kite = p.kite; }
  }
  // parabolic refinement around the best sample
  size_t i = 0; for (size_t k = 0; k < v.size(); k++) if (v[k] == best.vmg) i = k;
  if (i > 0 && i + 1 < v.size()) {
    double y0 = v[i - 1], y1 = v[i], y2 = v[i + 1], den = y0 - 2 * y1 + y2;
    if (den < -1e-9) {
      double off = 0.5 * (y0 - y2) / den, h = angs[i + 1] - angs[i];
      best.ang = angs[i] + off * h; best.vmg = y1 - 0.25 * (y0 - y2) * off;
    }
  }
  return best;
}

// ---------------- targets ----------------
struct Targets { std::vector<double> tws, beatA, beatV, runV, gybeA; std::map<int, std::vector<double>> bsp; bool ok = false; };
static inline double num(const json& j) { return j.is_number() ? j.get<double>() : NAN; }
static inline Targets targetsOf(const json& e) {
  Targets T; if (!e.contains("targets") || e["targets"].is_null()) return T;
  auto& t = e["targets"];
  for (auto& x : t["tws"]) T.tws.push_back(x);
  auto rd = [&](const char* k, std::vector<double>& v) { if (t.contains(k) && t[k].is_array()) for (auto& x : t[k]) v.push_back(num(x)); else v.assign(T.tws.size(), NAN); };
  rd("beat_angle", T.beatA); rd("beat_vmg", T.beatV); rd("run_vmg", T.runV); rd("gybe_angle", T.gybeA);
  if (t.contains("bsp")) for (auto it = t["bsp"].begin(); it != t["bsp"].end(); ++it) { std::vector<double> v; for (auto& x : it.value()) v.push_back(num(x)); T.bsp[std::stoi(it.key())] = v; }
  T.ok = !T.tws.empty(); return T;
}

struct Eval { double err = 0, rms = 0; std::vector<Opt> beat, run; std::map<int, std::vector<double>> reach; double timePerMile = 0; };
static const double PN_TWS[3] = {8, 12, 16};
// windward/leeward time per mile averaged over moderate winds (handicap comparison)
static inline double wlTime(const BoatSpec& S) {
  double T = 0;
  for (double w : PN_TWS) { Opt b = optimise(S, w, true, w * 0.45), r = optimise(S, w, false, w * 0.5); T += 0.5 / std::max(0.2, b.vmg) + 0.5 / std::max(0.2, r.vmg); }
  return T / 3;
}
static inline Eval evaluate(const BoatSpec& S, const Targets& T) {
  Eval E; double se = 0, sw = 0, sq = 0; int nq = 0;
  for (size_t i = 0; i < T.tws.size(); i++) {
    double w = T.tws[i];
    Opt b = optimise(S, w, true, std::isnan(T.beatV[i]) ? w * 0.45 : T.beatV[i] / 0.75);
    Opt r = optimise(S, w, false, std::isnan(T.runV[i]) ? w * 0.5 : T.runV[i]);
    E.beat.push_back(b); E.run.push_back(r);
    auto add = [&](double got, double want, double wt) { if (std::isnan(want) || want <= 0) return; double e = (got - want) / want; se += wt * e * e; sw += wt; sq += e * e; nq++; };
    add(b.vmg, T.beatV[i], 3); add(r.vmg, T.runV[i], 2.5);
    if (!std::isnan(T.beatA[i])) { double e = (b.ang - T.beatA[i]) / 40.0; se += 0.6 * e * e; sw += 0.6; }
    for (auto& kv : T.bsp) {
      if (kv.first != 60 && kv.first != 90 && kv.first != 120 && kv.first != 150) continue;
      if (i >= kv.second.size() || std::isnan(kv.second[i])) continue;
      Pt p = bestPoint(S, w, kv.first, kv.second[i]);
      E.reach[kv.first].push_back(p.bsp);
      add(p.bsp, kv.second[i], 1.0);
    }
  }
  E.err = sw > 0 ? se / sw : 0; E.rms = nq ? std::sqrt(sq / nq) : 0;
  return E;
}

}  // namespace vppcore

// Physics validation: the game's Boat model against real-world references.
//
//   physics_validate polar [raw] [ids...]   steady-state speeds vs ORC certificates / class targets (raw: calibration factors set to 1)
//   physics_validate handicap               W/L time per mile vs Portsmouth / PHRF ratings
//   physics_validate dyn [ids...]           dynamics: roll period, leeway, tacks, turning, capsize, puff response, top speeds, planing
//   physics_validate all
//
// References (see README / report):
//   ORC certificates and ORC One Design certificates (data.orc.org) -> data/boats.json "targets"
//   Day, Cameron & Turnock (2017) Performance prediction for sailing dinghies, Ocean Engineering (Laser angles, AWA, flat to 9 kn)
//   US Sailing "Tacking Tips Part II": keelboats lose 1-2 boat lengths per tack
//   Starpath "Navigation with Leeway": well-sailed boats make 3-5 deg leeway close-hauled
//   Afloat.ie Howth Laser racing: >14 kn reaching in ~20 kn gusting 28 (GPS)
//   US Portsmouth (D-PN) and PHRF ratings in data/boats.json
#include "../tools/vpp_core.h"
#include "../src/race.h"
#include <algorithm>
#include <cstring>
#include <mutex>
#include <thread>

using namespace vppcore;

static json g_db;
static const json* entryOf(const std::string& id) { for (auto& e : g_db["boats"]) if (e["id"] == id) return &e; return nullptr; }
static std::mutex g_mu;

// ---------------- polars ----------------
struct PolarRes { std::string id; double rms = 0, upV = 0, upA = 0, r1 = 0, r2 = 0, r3 = 0, dnV = 0; int n = 0; };
static PolarRes polarCheck(const BoatSpec& S, const Targets& T, bool verbose) {
  PolarRes R; R.id = S.id; double sq = 0; int n = 0; double su[7] = {0}; int cu[7] = {0};
  auto add = [&](int band, double got, double want) { if (std::isnan(want) || want <= 0) return; double e = (got - want) / want; sq += e * e; n++; su[band] += e; cu[band]++; };
  std::string lines;
  for (size_t i = 0; i < T.tws.size(); i++) {
    double w = T.tws[i];
    Opt b = optimise(S, w, true, std::isnan(T.beatV[i]) ? w * 0.45 : T.beatV[i] / 0.75), r = optimise(S, w, false, std::isnan(T.runV[i]) ? w * 0.5 : T.runV[i]);
    add(0, b.vmg, T.beatV[i]); add(6, r.vmg, T.runV[i]);
    if (!std::isnan(T.beatA[i])) { su[1] += b.ang - T.beatA[i]; cu[1]++; }
    char buf[400]; int k = std::snprintf(buf, sizeof buf, "   %4.0f kn  beat %4.1f/%4.2f (%4.1f/%4.2f)  run %4.2f (%4.2f) |", w, b.ang, b.vmg, T.beatA[i], T.beatV[i], r.vmg, T.runV[i]);
    for (auto& kv : T.bsp) {
      if (i >= kv.second.size() || std::isnan(kv.second[i])) continue;
      Pt p = bestPoint(S, w, kv.first, kv.second[i]);
      int band = kv.first <= 80 ? 2 : kv.first <= 125 ? 3 : 4;
      add(band, p.bsp, kv.second[i]);
      k += std::snprintf(buf + k, sizeof buf - k, " %d:%4.1f(%4.1f)", kv.first, p.bsp, kv.second[i]);
    }
    lines += std::string(buf) + "\n";
  }
  R.rms = n ? std::sqrt(sq / n) : 0; R.n = n;
  R.upV = cu[0] ? su[0] / cu[0] : NAN; R.upA = cu[1] ? su[1] / cu[1] : NAN; R.r1 = cu[2] ? su[2] / cu[2] : NAN; R.r2 = cu[3] ? su[3] / cu[3] : NAN; R.r3 = cu[4] ? su[4] / cu[4] : NAN; R.dnV = cu[6] ? su[6] / cu[6] : NAN;
  if (verbose) { std::lock_guard<std::mutex> lk(g_mu); std::printf("%s\n%s", S.id.c_str(), lines.c_str()); }
  return R;
}
static void runPolars(bool raw, std::vector<std::string> ids, bool verbose) {
  if (ids.empty()) for (auto& id : boatIds()) { const json* e = entryOf(id); if (e && e->contains("targets") && !(*e)["targets"].is_null()) ids.push_back(id); }
  if (raw) for (auto& id : ids) { BoatSpec& S = mutableBoatSpec(id); S.cal = Calibration(); }
  std::vector<PolarRes> res(ids.size()); size_t next = 0; std::mutex qm;
  auto work = [&]() { for (;;) { size_t k; { std::lock_guard<std::mutex> lk(qm); if (next >= ids.size()) return; k = next++; } const BoatSpec& S = boatSpec(ids[k]); res[k] = polarCheck(S, targetsOf(*entryOf(S.id)), verbose); } };
  std::vector<std::thread> th; for (int i = 0; i < 2; i++) th.emplace_back(work); for (auto& t : th) t.join();
  std::printf("\nPOLARS (%s): mean signed error by sector (model - reference)/reference; beat angle in degrees\n", raw ? "RAW model, calibration off" : "calibrated");
  std::printf("%-10s %6s | %7s %7s | %7s %7s %7s | %7s\n", "class", "rms", "upVMG", "upAng", "52-80", "90-120", "135-150", "dnVMG");
  double a[7] = {0}; int c = 0;
  for (auto& r : res) {
    std::printf("%-10s %5.1f%% | %+6.1f%% %+6.1f | %+6.1f%% %+6.1f%% %+6.1f%% | %+6.1f%%\n", r.id.c_str(), r.rms * 100, r.upV * 100, r.upA, r.r1 * 100, r.r2 * 100, r.r3 * 100, r.dnV * 100);
    a[0] += r.rms; a[1] += r.upV; a[2] += r.upA; if (!std::isnan(r.r1)) a[3] += r.r1; a[4] += r.r2; if (!std::isnan(r.r3)) a[5] += r.r3; a[6] += r.dnV; c++;
  }
  if (c) std::printf("%-10s %5.1f%% | %+6.1f%% %+6.1f | %+6.1f%% %+6.1f%% %+6.1f%% | %+6.1f%%\n", "MEAN", a[0] / c * 100, a[1] / c * 100, a[2] / c, a[3] / c * 100, a[4] / c * 100, a[5] / c * 100, a[6] / c * 100);
}

// ---------------- handicaps ----------------
static void runHandicap() {
  std::vector<std::string> ids = boatIds(); std::vector<double> t(ids.size());
  size_t next = 0; std::mutex qm;
  auto work = [&]() { for (;;) { size_t k; { std::lock_guard<std::mutex> lk(qm); if (next >= ids.size()) return; k = next++; } t[k] = wlTime(boatSpec(ids[k])); } };
  std::vector<std::thread> th; for (int i = 0; i < 2; i++) th.emplace_back(work); for (auto& x : th) x.join();
  double tL = 0, tJ = 0; for (size_t k = 0; k < ids.size(); k++) { if (ids[k] == "ilca7") tL = t[k]; if (ids[k] == "j105") tJ = t[k]; }
  std::printf("\nHANDICAPS: W/L time per mile at 8/12/16 kn -> implied rating (dinghies vs ILCA 7 D-PN 91.1, keelboats vs J/105 PHRF 84)\n");
  std::printf("%-10s %8s | %8s %8s %8s\n", "class", "min/nm", "rated", "implied", "error");
  double se = 0; int n = 0;
  for (size_t k = 0; k < ids.size(); k++) {
    const BoatSpec& S = boatSpec(ids[k]);
    if ((S.isDinghy() || S.isCat()) && S.dpn > 0) {
      double imp = 91.1 * t[k] / tL; std::printf("%-10s %8.2f | D-PN %5.1f %8.1f %+7.1f%%\n", S.id.c_str(), t[k] * 60, S.dpn, imp, (imp / S.dpn - 1) * 100); se += std::pow(imp / S.dpn - 1, 2); n++;
    } else if (S.phrf != 0) {
      double imp = (550 + 84) * t[k] / tJ - 550; std::printf("%-10s %8.2f | PHRF %5.0f %8.0f %+7.0f s/nm\n", S.id.c_str(), t[k] * 60, S.phrf, imp, imp - S.phrf); se += std::pow((550 + imp) / (550 + S.phrf) - 1, 2); n++;
    }
  }
  std::printf("rms time error %.1f%%\n", std::sqrt(se / std::max(1, n)) * 100);
}

// ---------------- dynamics ----------------
struct Sailor {  // the same automation the VPP uses: heading hold, auto-trim, auto-hike, board
  Boat& b; const BoatSpec& S; double integ = 0, hikeGain = 0.06; bool trim = true, hikeOn = true;
  Sailor(Boat& bb) : b(bb), S(*bb.spec) {}
  void steer(double target, double dt, double rudLim = 0.8) {
    double maxR = S.rudder.maxAngle * D2R, err = wrapPi(target - b.psi), sp = std::max(0.6, std::fabs(b.u));
    integ = clampd(integ + err * dt * 0.6, -0.4, 0.4);
    double want = clampd(err * clampd(2.5 / sp, 0.3, 2.0) + integ - b.r * clampd(3.0 / sp, 0.4, 2.5), -maxR * rudLim, maxR * rudLim);
    b.rudder += clampd(want - b.rudder, -1.2 * dt, 1.2 * dt);
  }
  void tend(double dt) { double ht = b.heelTarget(); if (trim) b.autoTrim(dt, ht); if (hikeOn) b.autoHike(dt, ht, hikeGain); b.autoBoard(dt); }
};
static Boat makeBoat(const BoatSpec& S, double tws, double twa, double u0) {
  Boat b(S.id); b.setWind(tws * KN, 0); b.psi = -twa * D2R; b.u = u0 * KN; b.hike = 1; b.board = 1; b.mainSheet = b.jibSheet = clampd(twa / 150, 0.1, 1);
  if (S.waterBallast > 0) b.wbFill = (twa < 125 && tws > 7) ? clampd((tws - 7) / 5, 0, 1) : 0;
  return b;
}
static void settle(Boat& b, Sailor& s, double target, double secs, double hs) { const double dt = 1.0 / 30; for (double t = 0; t < secs; t += dt) { s.steer(target, dt); s.tend(dt); b.step(dt, hs); } }

struct Dyn { double rollT = 0, rollZeta = 0, lee = 0, tackBL = 0, tackSec = 0, turnD = 0, puffHeel = 0, puffTau = 0, puffGain = 0, top20 = 0, top25 = 0; std::string capsize, planing; };
static Dyn dynamics(const BoatSpec& S) {
  Dyn D; const double dt = 1.0 / 30;
  // roll free decay: no wind, crew held still; find the static equilibrium first, then release 10 deg off it
  {
    Boat b(S.id); b.setWind(0, 0); b.u = 0; b.hike = 0.5; b.mainSheet = 1; b.jibSheet = 1; b.mainSide = 1;
    for (double t = 0; t < 40; t += dt) b.step(dt, 0);     // settle (crew on one side gives a small static heel)
    double eq = b.phi; b.phi = eq + 10 * D2R; b.p = 0;
    std::vector<double> tz; double prev = b.phi - eq, peak1 = 0, peak2 = 0; int nz = 0;
    for (double t = 0; t < 30 && nz < 5; t += dt) {
      b.step(dt, 0); if (b.capsized) break; double d = b.phi - eq;
      if ((prev > 0) != (d > 0)) { tz.push_back(t); nz++; }
      if (nz == 0) peak1 = std::max(peak1, d); if (nz == 2) peak2 = std::max(peak2, d);
      prev = d;
    }
    if (tz.size() >= 3) D.rollT = tz[2] - tz[0];
    if (peak2 > 0) { double dl = std::log(10 * D2R / std::max(1e-4, peak2)); D.rollZeta = dl / std::sqrt(4 * PI * PI + dl * dl); } else D.rollZeta = 1;
  }
  Polar P = polar(S.id, 12);
  // leeway close-hauled at 12 kn
  { Pt p = bestPoint(S, 12, std::max(36.0, P.up), 5); D.lee = p.lee; }
  // tack at 12 kn: distance made good upwind lost vs. continuing at steady VMG, over 60 s from the start of the turn
  {
    double tw = std::getenv("PV_TWS") ? std::atof(std::getenv("PV_TWS")) : 12;
    double up = std::max(34.0, P.up); Boat b = makeBoat(S, tw, up, polarSpeed(S.id, tw, up)); Sailor s(b); double hs, lp; calSea(tw, hs, lp); b.seaLp = lp;
    settle(b, s, -up * D2R, 40, hs);
    double v0 = 0; { double z0 = b.z; for (double t = 0; t < 10; t += dt) { s.steer(-up * D2R, dt); s.tend(dt); b.step(dt, hs); } v0 = -(b.z - z0) / 10; }
    double z0 = b.z, newHdg = up * D2R; bool turning = true; double tTurn = 0, t = 0;
    for (; t < 60; t += dt) {
      if (turning) {  // positive rudder and a steady turn rate, like the game's assisted tack
        double maxR = S.rudder.maxAngle * D2R; b.rudder += clampd(maxR * 0.6 - b.rudder, -1.5 * dt, 1.5 * dt);
        if (wrapPi(newHdg - b.psi) < 5 * D2R) { turning = false; tTurn = t; s.integ = 0; }
      } else s.steer(newHdg, dt);
      s.tend(dt); b.step(dt, hs); if (b.capsized) break;
      if (std::getenv("PVTRACE") && std::fmod(t, 1.0) < dt) std::printf("   tack t %4.1f u %5.2f v %5.2f twa %6.1f awa %6.1f heel %5.1f rud %5.1f main %.2f alpha %5.1f boom %5.1f drive %5.0f resist %5.0f lee %5.1f\n", t, b.u / KN, b.v / KN, b.twa() * R2D, b.awa * R2D, b.phi * R2D, b.rudder * R2D, b.mainSheet, b.alphaMain, b.boomAngle, b.drive, b.resist, b.leeway * R2D);
    }
    double made = -(b.z - z0); D.tackBL = (v0 * 60 - made) / S.loa; D.tackSec = (v0 * 60 - made) / std::max(0.1, v0); (void)tTurn;
  }
  // turning circle from a beam reach at 12 kn with 80% rudder: diameter = distance between the start and the 180-deg point
  {
    Boat b = makeBoat(S, 12, 90, polarSpeed(S.id, 12, 90)); Sailor s(b); settle(b, s, -90 * D2R, 30, 0);
    double x0 = b.x, z0 = b.z, h0 = b.headingTurn; double maxR = S.rudder.maxAngle * D2R;
    for (double t = 0; t < 60; t += dt) {
      b.rudder += clampd(-maxR * 0.8 - b.rudder, -1.5 * dt, 1.5 * dt); s.tend(dt); b.step(dt, 0);  // bear away (wind from the north, boat heading west)
      if (std::fabs(b.headingTurn - h0) >= PI) { D.turnD = std::hypot(b.x - x0, b.z - z0) / S.loa; break; }
    }
  }
  // puff: 12 -> 16 kn step at TWA 50 (beat-ish), human hiking lag
  {
    Boat b = makeBoat(S, 12, 50, polarSpeed(S.id, 12, 50)); Sailor s(b); s.hikeGain = 0.035; double hs, lp; calSea(12, hs, lp); b.seaLp = lp;
    settle(b, s, -50 * D2R, 45, hs);
    double u0 = b.u, h0 = std::fabs(b.phi); b.setWind(16 * KN, 0);
    double hmax = h0, u63 = -1, uEnd = 0; std::vector<double> us;
    for (double t = 0; t < 40; t += dt) { s.steer(-50 * D2R, dt); s.tend(dt); b.step(dt, hs); hmax = std::max(hmax, std::fabs(b.phi)); us.push_back(b.u); if (b.capsized) break; }
    uEnd = b.u; for (size_t i = 0; i < us.size(); i++) if (us[i] - u0 >= 0.63 * (uEnd - u0)) { u63 = i * dt; break; }
    D.puffHeel = (hmax - h0) * R2D; D.puffTau = u63; D.puffGain = (uEnd - u0) / KN;
  }
  // top speeds
  { double best = 0; for (double a : {90.0, 110.0, 130.0, 150.0}) best = std::max(best, bestPoint(S, 20, a, 8).bsp); D.top20 = best; best = 0; for (double a : {100.0, 120.0, 140.0, 160.0}) best = std::max(best, bestPoint(S, 25, a, 10).bsp); D.top25 = best; }
  // capsize test (dinghies/cats): sitting on the side deck (no hiking), sheets left at close-hauled trim, TWA 50
  if (S.capsize < 900) {
    for (double w : {8.0, 12.0, 16.0, 20.0}) {
      Boat b = makeBoat(S, w, 50, polarSpeed(S.id, w, 50) * 0.7); Sailor s(b); s.hikeOn = false; b.hike = 0.35;
      settle(b, s, -50 * D2R, 6, 0); s.trim = false; double hmax = 0;
      for (double t = 0; t < 25; t += dt) { s.steer(-50 * D2R, dt); b.autoBoard(dt); b.step(dt, 0); hmax = std::max(hmax, std::fabs(b.phi) * R2D); if (b.capsized) break; }
      char buf[40]; std::snprintf(buf, sizeof buf, "%2.0f:%s ", w, b.capsized ? "CAP" : (std::to_string((int)hmax) + "d").c_str()); D.capsize += buf;
    }
  }
  // planing: speed/length vs wind at TWA 110 (planing and semi hulls)
  if (S.hullType != "displacement") {
    double prev = 0;
    for (double w : {6.0, 8.0, 10.0, 12.0, 14.0, 16.0, 20.0}) {
      Pt p = bestPoint(S, w, 110, w * 0.6); double fn = p.bsp * KN / std::sqrt(9.81 * S.lwl);
      char buf[48]; std::snprintf(buf, sizeof buf, "%2.0f:%4.1f(%.2f)%s ", w, p.bsp, fn, prev > 0 && p.bsp - prev > 1.6 ? "^" : ""); D.planing += buf; prev = p.bsp;
    }
  }
  return D;
}
static void runDyn(std::vector<std::string> ids) {
  if (ids.empty()) ids = {"ilca7", "sunfish", "optimist", "club420", "melges15", "hobie16", "j22", "j70", "melges24", "etchells", "j105", "j35", "tp52", "class40", "figaro3", "swan48"};
  std::vector<Dyn> res(ids.size()); size_t next = 0; std::mutex qm;
  auto work = [&]() { for (;;) { size_t k; { std::lock_guard<std::mutex> lk(qm); if (next >= ids.size()) return; k = next++; } res[k] = dynamics(boatSpec(ids[k])); } };
  std::vector<std::thread> th; for (int i = 0; i < 2; i++) th.emplace_back(work); for (auto& t : th) t.join();
  std::printf("\nDYNAMICS (12 kn unless stated)\n%-10s %6s %5s %6s %6s %6s %6s %7s %6s %6s %6s %6s\n", "class", "rollT", "zeta", "lee", "tackBL", "tackS", "turnD", "puffHdg", "puffT", "puffKn", "top20", "top25");
  for (size_t k = 0; k < ids.size(); k++) {
    auto& d = res[k];
    std::printf("%-10s %5.2fs %5.2f %5.1fd %6.2f %5.1fs %5.2fL %+6.1fd %5.1fs %+5.2f %6.1f %6.1f  %s %s\n", ids[k].c_str(), d.rollT, d.rollZeta, d.lee, d.tackBL, d.tackSec, d.turnD, d.puffHeel, d.puffTau, d.puffGain, d.top20, d.top25,
                d.capsize.empty() ? "" : ("capsize[" + d.capsize + "]").c_str(), d.planing.empty() ? "" : ("plane[" + d.planing + "]").c_str());
  }
}

int main(int argc, char** argv) {
  g_db = json::parse(readFile(dataPath("boats.json"))); loadBoats(dataPath("boats.json")); loadPolars(dataPath("polars.json"));
  std::string cmd = argc > 1 ? argv[1] : "all"; std::vector<std::string> ids; bool raw = false;
  for (int i = 2; i < argc; i++) { if (!std::strcmp(argv[i], "raw")) raw = true; else ids.push_back(canonicalBoatId(argv[i])); }
  bool verbose = std::getenv("PV_VERBOSE") != nullptr;
  if (cmd == "point") {  // point <id> <tws> <twa> [raw] [kite]: one steady-state point with VPPDBG detail
    BoatSpec& S = mutableBoatSpec(argv[2]); if (argc > 5 && !std::strcmp(argv[5], "raw")) S.cal = Calibration();
    bool k = argc > 6 && !std::strcmp(argv[6], "kite"); setenv("VPPDBG", "1", 1);
    Pt p = sailPoint(S, std::atof(argv[3]), std::atof(argv[4]), k, std::atof(argv[3]) * 0.5, 40);
    std::printf("%s tws %s twa %s: bsp %.2f heel %.1f lee %.1f rud %.1f%s\n", S.id.c_str(), argv[3], argv[4], p.bsp, p.heel, p.lee, p.rud, p.capsized ? " CAPSIZED" : "");
    return 0;
  }
  if (cmd == "polar" || cmd == "all") runPolars(raw, ids, verbose);
  if (cmd == "handicap" || cmd == "all") runHandicap();
  if (cmd == "dyn" || cmd == "all") runDyn(ids);
  return 0;
}

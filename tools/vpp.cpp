// Lake Effect Regatta VPP: steady-state polars from the game's own dynamic physics, plus per-class calibration.
//
// Every polar point sails the real Boat model (same code the game runs) to steady state with the game's
// automation (heading hold, auto-trim with flatten/twist/ease depower, auto-hike, board position), so the
// polars the AI uses are exactly what a well-sailed boat achieves in the game.
//
//   vpp check  <id> [tws...]   print beat/run/reach vs targets
//   vpp calibrate [id...]      fit cal factors (rrLow, rrHigh, sail, kite) to ORC targets or handicap, write data/boats.json
//   vpp polars                 write data/polars.json for all classes
//   vpp all                    calibrate everything, then polars
//
// Build: g++ -O2 -std=c++17 -Ithird_party -o vpp tools/vpp.cpp src/physics.cpp src/platform.cpp src/geo.cpp src/depth.cpp
// (this layout:  mkdir -p /tmp/vppinc/x && ln -sfn $PWD/ext/sim /tmp/vppinc/src; cd ext &&
//   g++ -O2 -std=c++17 -Ithird_party -I/tmp/vppinc/x -o /tmp/vpp ../tools/vpp.cpp sim/physics.cpp sim/platform.cpp sim/geo.cpp
//   sim/depth.cpp sim/terrainwind.cpp sim/env.cpp sim/liveweather.cpp -lpthread;  run with LFX_DATA=<a copy of data>/ .
//   Calibrating one ORC class takes 1-4 minutes, all the polars under 2. LFX_PD=<factor> scales every hull's planing drag.)
#include "../src/physics.h"
#include "vpp_core.h"
#include "json.hpp"
#include <chrono>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <map>
#include <mutex>
#include <thread>

using namespace lfx;
using namespace vppcore;
using json = nlohmann::json;

// ---------------- optimiser (Nelder-Mead in log-parameter space) ----------------
static std::vector<double> nelderMead(std::function<double(const std::vector<double>&)> f, std::vector<double> x0, double step, int iters) {
  int n = (int)x0.size(); std::vector<std::vector<double>> P(n + 1, x0); std::vector<double> F(n + 1);
  for (int i = 0; i < n; i++) P[i + 1][i] += step;
  for (int i = 0; i <= n; i++) F[i] = f(P[i]);
  for (int it = 0; it < iters; it++) {
    std::vector<int> idx(n + 1); for (int i = 0; i <= n; i++) idx[i] = i;
    std::sort(idx.begin(), idx.end(), [&](int a, int b) { return F[a] < F[b]; });
    auto Pc = P; auto Fc = F; for (int i = 0; i <= n; i++) { P[i] = Pc[idx[i]]; F[i] = Fc[idx[i]]; }
    if (F[n] - F[0] < 1e-7) break;
    std::vector<double> c(n, 0); for (int i = 0; i < n; i++) for (int j = 0; j < n; j++) c[j] += P[i][j] / n;
    auto lin = [&](double a) { std::vector<double> x(n); for (int j = 0; j < n; j++) x[j] = c[j] + a * (P[n][j] - c[j]); return x; };
    auto xr = lin(-1); double fr = f(xr);
    if (fr < F[0]) { auto xe = lin(-2); double fe = f(xe); if (fe < fr) { P[n] = xe; F[n] = fe; } else { P[n] = xr; F[n] = fr; } }
    else if (fr < F[n - 1]) { P[n] = xr; F[n] = fr; }
    else { auto xc = lin(0.5); double fc = f(xc); if (fc < F[n]) { P[n] = xc; F[n] = fc; } else { for (int i = 1; i <= n; i++) { for (int j = 0; j < n; j++) P[i][j] = P[0][j] + 0.5 * (P[i][j] - P[0][j]); F[i] = f(P[i]); } } }
  }
  int b = 0; for (int i = 1; i <= n; i++) if (F[i] < F[b]) b = i;
  return P[b];
}

static json g_db; static std::mutex g_mu;
static json& entryOf(const std::string& id) { for (auto& e : g_db["boats"]) if (e["id"] == id) return e; throw std::runtime_error("no boat " + id); }
static void printEval(const BoatSpec& S, const Targets& T, const Eval& E) {
  std::printf("%-9s TWS  beat ang/vmg (target)        run ang/vmg (target)        reach90 (target)\n", S.id.c_str());
  for (size_t i = 0; i < T.tws.size(); i++) {
    double r90 = -1, t90 = NAN; auto it = E.reach.find(90); if (it != E.reach.end() && i < it->second.size()) r90 = it->second[i];
    auto tt = T.bsp.find(90); if (tt != T.bsp.end() && i < tt->second.size()) t90 = tt->second[i];
    std::printf("          %4.0f  %4.1f/%4.2f (%4.1f/%4.2f)   %5.1f/%4.2f%s (%5.1f/%4.2f)   %5.2f (%5.2f)\n", T.tws[i], E.beat[i].ang, E.beat[i].vmg, T.beatA[i], T.beatV[i],
                E.run[i].ang, E.run[i].vmg, E.run[i].kite ? "k" : " ", T.gybeA[i], T.runV[i], r90, t90);
  }
  std::printf("          rms %.3f   cal rrLow %.3f rrHigh %.3f sail %.3f kite %.3f\n", E.rms, S.cal.rrLow, S.cal.rrHigh, S.cal.sail, S.cal.kite);
}

static void calibrateTargets(const std::string& id) {
  BoatSpec& S = mutableBoatSpec(id);
  Targets T; { std::lock_guard<std::mutex> lk(g_mu); T = targetsOf(entryOf(id)); }
  bool kite = true;  // 4th factor: spinnaker power, or running drag for classes without a kite
  auto apply = [&](const std::vector<double>& x) { S.cal.rrLow = std::exp(x[0]); S.cal.rrHigh = std::exp(x[1]); S.cal.sail = std::exp(x[2]); S.cal.kite = kite ? std::exp(x[3]) : 1; };
  auto f = [&](const std::vector<double>& x) {
    for (double v : x) if (std::fabs(v) > 1.2) return 10.0;  // keep factors within ~0.3..3.3
    apply(x); return evaluate(S, T).err + 0.002 * (x[0] * x[0] + x[1] * x[1] + x[2] * x[2] + (kite ? x[3] * x[3] : 0));
  };
  std::vector<double> x0 = {std::log(S.cal.rrLow), std::log(S.cal.rrHigh), std::log(S.cal.sail)}; if (kite) x0.push_back(std::log(S.cal.kite));
  auto x = nelderMead(f, x0, 0.18, 55);
  apply(x);
  Eval E = evaluate(S, T); S.cal.rms = E.rms;
  std::lock_guard<std::mutex> lk(g_mu); printEval(S, T, E); std::fflush(stdout);
}
static void calibrateHandicap(const std::string& id, const std::string& by, const std::string& ref) {
  BoatSpec& S = mutableBoatSpec(id); const BoatSpec& R = boatSpec(ref);
  double ratio;
  if (by == "dpn") ratio = S.dpn / R.dpn;
  else ratio = (550 + S.phrf) / (550 + R.phrf);
  double tRef = wlTime(R), want = tRef * ratio;
  // Start from the reference boat's calibrated factors (they carry the model's systematic corrections), then fit one
  // free parameter, an overall hull-drag multiplier, so the handicap ratio comes out right.
  Calibration base = R.cal;
  if (S.kite.present && !R.kite.present) base.kite = 0.72;  // fleet-average spinnaker factor of the ORC-calibrated classes
  if (!S.kite.present && R.kite.present) base.kite = 1.0;
  if (!S.kite.present && S.rig != R.rig) base.kite = 1.0;   // the reference's running-drag factor belongs to its own rig type
  // x in [-0.9, ln 1.8]: scale hull drag. Beyond that the hull drag is held at a physically plausible limit and the
  // sail power changes instead (heavy old one-designs: stretchy low-aspect dacron rigs; small rigs: more power)
  const double XMAX = std::log(1.8);
  auto apply = [&](double x) {
    S.cal = base; double d = std::exp(clampd(x, -0.9, XMAX));
    S.cal.rrLow = base.rrLow * d; S.cal.rrHigh = base.rrHigh * d;
    if (x < -0.9) S.cal.sail = base.sail * std::exp(-(x + 0.9) * 0.6);
    if (x > XMAX) S.cal.sail = base.sail * std::exp(-(x - XMAX) * 0.6);
  };
  auto f = [&](const std::vector<double>& x) {
    if (x[0] > 1.6 || x[0] < -2.2) return 10.0;
    apply(x[0]); double t = wlTime(S); return std::pow(t / want - 1, 2);
  };
  auto x = nelderMead(f, {0.0}, 0.3, 25);
  apply(x[0]);
  double t = wlTime(S); S.cal.rms = std::fabs(t / want - 1);
  std::lock_guard<std::mutex> lk(g_mu);
  std::printf("%-9s handicap %s vs %s: time ratio %.3f (target %.3f)  drag x%.3f\n", id.c_str(), by.c_str(), ref.c_str(), t / tRef, ratio, std::exp(x[0])); std::fflush(stdout);
}

static void saveDb() {
  for (auto& e : g_db["boats"]) {
    const BoatSpec& S = boatSpec(e["id"]);
    e["cal"] = {{"rrLow", std::round(S.cal.rrLow * 1000) / 1000}, {"rrHigh", std::round(S.cal.rrHigh * 1000) / 1000}, {"sail", std::round(S.cal.sail * 1000) / 1000},
                {"kite", std::round(S.cal.kite * 1000) / 1000}, {"rms", std::round(S.cal.rms * 1000) / 1000}};
  }
  std::ofstream(dataPath("boats.json")) << g_db.dump(1);
}

static void writePolars() {
  const std::vector<double> TWS = {3, 5, 7, 9, 11, 13, 16, 20, 25, 30};
  std::vector<double> TWA; for (int a = 30; a <= 180; a += 5) TWA.push_back(a);
  json out = {{"TWS", TWS}, {"TWA", TWA}, {"boats", json::object()}, {"generator", "tools/vpp (steady-state runs of the game physics)"}};
  std::vector<std::string> ids = boatIds();
  std::vector<json> res(ids.size());
  auto work = [&](size_t k0) {
    for (size_t k = k0; k < ids.size(); k += 2) {
      const BoatSpec& S = boatSpec(ids[k]); json bsp = json::array(), kt = json::array(), up = json::array(), dn = json::array();
      for (double w : TWS) {
        json row = json::array(), krow = json::array(); double guess = w * 0.4;
        for (double a : TWA) { Pt p = bestPoint(S, w, a, guess); guess = std::max(0.3, p.bsp); row.push_back(std::round(p.bsp * 100) / 100); krow.push_back(p.kite ? 1 : 0); }
        bsp.push_back(row); kt.push_back(krow);
        Opt b = optimise(S, w, true, w * 0.45), r = optimise(S, w, false, w * 0.5);
        up.push_back({std::round(b.ang * 10) / 10, std::round(b.vmg * 100) / 100}); dn.push_back({std::round(r.ang * 10) / 10, std::round(r.vmg * 100) / 100});
      }
      res[k] = {{"bsp", bsp}, {"kite", kt}, {"up", up}, {"dn", dn}};
      std::lock_guard<std::mutex> lk(g_mu); std::printf("polar %s done\n", ids[k].c_str()); std::fflush(stdout);
    }
  };
  std::thread t1(work, 0), t2(work, 1); t1.join(); t2.join();
  for (size_t k = 0; k < ids.size(); k++) out["boats"][ids[k]] = res[k];
  std::ofstream(dataPath("polars.json")) << out.dump();
  std::printf("wrote %s\n", dataPath("polars.json").c_str());
}

int main(int argc, char** argv) {
  if (argc < 2) { std::printf("usage: vpp check <id> | calibrate [ids] | polars | all | point <id> <tws> <twa> [kite]\n"); return 1; }
  g_db = json::parse(readFile(dataPath("boats.json")));
  loadBoats(dataPath("boats.json"));
  std::string cmd = argv[1];
  auto t0 = std::chrono::steady_clock::now();
  if (cmd == "point") {
    const BoatSpec& S = boatSpec(argv[2]); Pt p = sailPoint(S, std::atof(argv[3]), std::atof(argv[4]), argc > 5, std::atof(argv[3]) * 0.4);
    std::printf("%s tws %s twa %s: bsp %.2f heel %.1f leeway %.1f rudder %.1f%s\n", S.id.c_str(), argv[3], argv[4], p.bsp, p.heel, p.lee, p.rud, p.capsized ? " CAPSIZED" : "");
  } else if (cmd == "check") {
    const BoatSpec& S = boatSpec(argv[2]); Targets T = targetsOf(entryOf(S.id));
    if (!T.ok) { T.tws = {6, 8, 10, 12, 16, 20}; T.beatA = T.beatV = T.runV = T.gybeA = std::vector<double>(6, NAN); }
    printEval(S, T, evaluate(S, T));
    std::printf("  geometry: mass %.0f vol %.2f SR %.2f Tc %.3f Bwl %.2f wetted %.2f+%.2f GM %.2f BM %.2f zG %.2f Ix %.0f Iz %.0f capsize %.0f\n", S.mass, S.vol, S.sr, S.tc, S.bwl, S.wetted, S.wettedApp,
                S.gm, S.BM, S.zGhull, S.Ix, S.Iz, S.capsize);
  } else if (cmd == "calibrate" || cmd == "all") {
    std::vector<std::string> ids; for (int i = 2; i < argc; i++) ids.push_back(canonicalBoatId(argv[i]));
    if (ids.empty()) ids = boatIds();
    std::vector<std::string> direct, hcap;
    for (auto& id : ids) { auto& e = entryOf(id); if (e.contains("targets") && !e["targets"].is_null()) direct.push_back(id); else hcap.push_back(id); }
    size_t next = 0; std::mutex qm;
    auto worker = [&]() { for (;;) { std::string id; { std::lock_guard<std::mutex> lk(qm); if (next >= direct.size()) return; id = direct[next++]; } calibrateTargets(id); } };
    { std::thread a(worker), b(worker); a.join(); b.join(); }
    next = 0;
    auto worker2 = [&]() { for (;;) { std::string id; { std::lock_guard<std::mutex> lk(qm); if (next >= hcap.size()) return; id = hcap[next++]; } auto& h = entryOf(id)["handicap"]; calibrateHandicap(id, h["by"], h["ref"]); } };
    { std::thread a(worker2), b(worker2); a.join(); b.join(); }
    saveDb();
    if (cmd == "all") writePolars();
  } else if (cmd == "polars") writePolars();
  std::printf("(%.1f s)\n", std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count());
  return 0;
}

// One boat on a set heading in a set sea: how fast it goes and how much its speed and heel swing.
//   surf_probe <boat> <tws kn> <hs m> <wave length m> <twa deg>
#include "../src/common.h"
#include "../src/geo.h"
#include "../src/depth.h"
#include "../src/env.h"
#include "../src/race.h"
#include <cstdio>
#include <cstdlib>
#include <cmath>
using namespace lfx;
int main(int argc, char** argv) {
  const char* boat = argc > 1 ? argv[1] : "j24"; double tws = argc > 2 ? atof(argv[2]) : 16, hs = argc > 3 ? atof(argv[3]) : 1.0, lp = argc > 4 ? atof(argv[4]) : 30, twa = argc > 5 ? atof(argv[5]) : 150;
  Geo::load(dataPath("world.json")); Depth::load(dataPath("depth")); Env::init(); loadPolars(dataPath("polars.json")); loadBoats(dataPath("boats.json"));
  SimConfig cfg; cfg.port = 3; cfg.boat = boat; cfg.fleet = 0; cfg.tws = tws; cfg.twd = 250; cfg.mode = "free"; cfg.gustiness = 0; cfg.shiftiness = 0;
  Sim sim(cfg); Boat& b = *sim.player; b.ai = new AIController(&b, &sim, 1.0);
  V2 w = Geo::findWater(b.x, b.z, 30, 20000); b.x = w.x; b.z = w.z;
  b.psi = wrapPi((b.twdW != 0 ? b.twdW : cfg.twd) * D2R - twa * D2R); b.u = 2;
  double dt = 1.0 / 30, su = 0, su2 = 0, umax = 0, sphi = 0, sphi2 = 0, n = 0, maxSlope = 0; int caps = 0; bool wasCap = false;
  for (double t = 0; t < 300; t += dt) {
    b.hasSea = false; Env::waveHs = hs;
    if (t == 0) Env::setWaves(hs, lp, wrap360(b.twdW + 180));
    double want = b.twdW * D2R - twa * D2R;
    sim.step(dt, [&](Boat& bb, double d) { bb.ai->wantHdg = want; bb.ai->useTwa = false; bb.ai->helm(d); bb.ai->trim(d); });
    if (b.capsized && !wasCap) caps++; wasCap = b.capsized; if (b.capsized) b.righting();
    if (t > 60) { su += b.u; su2 += b.u * b.u; umax = std::max(umax, b.u); sphi += b.phi; sphi2 += b.phi * b.phi; n++; maxSlope = std::max(maxSlope, std::fabs(b.waveSx)); }
  }
  double mu = su / n, sdu = std::sqrt(std::max(0.0, su2 / n - mu * mu)), mp = sphi / n, sdp = std::sqrt(std::max(0.0, sphi2 / n - mp * mp));
  double ps = polarSpeed(b.spec->id, tws, twa) * KN;
  printf("%-8s tws %4.1f hs %.2f lp %3.0f twa %3.0f: speed mean %.2f m/s (polar %.2f) sd %.2f max %.2f | heel mean %5.1f sd %4.1f deg | capsizes %d | max slope %.3f\n",
         boat, tws, hs, lp, twa, mu, ps, sdu, umax, mp * R2D, sdp * R2D, caps, maxSlope);
}

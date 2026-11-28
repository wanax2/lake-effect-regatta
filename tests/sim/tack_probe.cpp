// One boat, sailing upwind on the AI helm: forces a tack and prints speed / angles through it.
//   tack_probe <boat> <tws kn> [n tacks]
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
  const char* boat = argc > 1 ? argv[1] : "sunfish"; double tws = argc > 2 ? atof(argv[2]) : 8; int nt = argc > 3 ? atoi(argv[3]) : 3;
  bool quiet = std::getenv("LFX_Q") != nullptr;
  Geo::load(dataPath("world.json")); Depth::load(dataPath("depth")); Env::init(); loadPolars(dataPath("polars.json")); loadBoats(dataPath("boats.json"));
  SimConfig cfg; cfg.port = 2; cfg.boat = boat; cfg.fleet = 0; cfg.tws = tws; cfg.twd = 250; cfg.mode = "free"; cfg.gustiness = 0; cfg.shiftiness = 0;
  Sim sim(cfg); Boat& b = *sim.player; b.ai = new AIController(&b, &sim, 0.95);
  double dt = 1.0 / 30; int side = 1;
  auto run = [&](double T, bool log, const char* tag) {
    double t0 = sim.t, umin = 1e9, u0 = b.u; double tStall = 0;
    while (sim.t - t0 < T) {
      sim.step(dt, [&](Boat& bb, double d) { bb.ai->holdAngle(side); bb.ai->helm(d); bb.ai->trim(d); });
      umin = std::min(umin, b.u); if (b.u < 0.3 * u0) tStall += dt;
      if (log && !quiet && std::fmod(sim.t - t0, 1.0) < dt) printf("  %s t%5.1f u %5.2f twa %6.1f rud %6.1f r %5.1f main %.2f heel %5.1f\n", tag, sim.t - t0, b.u, b.twa() * R2D, b.rudder * R2D, b.r * R2D, b.mainSheet, b.phi * R2D), printf("        Fx: sail %6.0f windage %5.0f hull %6.0f board %6.0f rudder %6.0f N   v %5.2f\n", b.dbgFx[0], b.dbgFx[1], b.dbgFx[2], b.dbgFx[3], b.dbgFx[4], b.v);
    }
    return std::make_pair(umin, tStall);
  };
  side = b.tack() ? b.tack() : 1; run(90, false, "");
  printf("%s %g kn: steady u %.2f m/s twa %.0f\n", boat, tws, b.u, b.twa() * R2D);
  for (int k = 0; k < nt; k++) {
    double u0 = b.u; side = -side; b.ai->forceManeuver();
    auto r = run(25, k == 0, "tack");
    printf("tack %d: before %.2f  min %.2f  after 25 s %.2f m/s  (%.1f s under 30%% speed)\n", k, u0, r.first, b.u, r.second);
    run(20, false, "");
  }
}

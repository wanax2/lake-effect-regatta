// Player-style sailing check: a boat held on a fixed TWA with the auto-trim/auto-hike assists (as the game does)
#include "../src/geo.h"
#include "../src/depth.h"
#include "../src/env.h"
#include "../src/race.h"
#include <cstdio>
using namespace lfx;
int main(int argc, char** argv) {
  Geo::load(dataPath("world.json")); Depth::load(dataPath("depth")); Env::init(); loadPolars(dataPath("polars.json")); loadBoats(dataPath("boats.json"));
  const char* boat = argc > 1 ? argv[1] : "ilca7"; double tws = argc > 2 ? atof(argv[2]) : 12;
  for (double twa : {45.0, 60.0, 80.0, 100.0, 120.0, 150.0, 170.0}) {
    SimConfig cfg; cfg.port = 11; cfg.boat = boat; cfg.fleet = 0; cfg.tws = tws; cfg.twd = 200; cfg.mode = "free"; cfg.gustiness = argc > 3 ? atof(argv[3]) : 0.5; cfg.shiftiness = 0;
    Sim sim(cfg); Boat& b = *sim.player; double tmin = 99, tmax = 0, sa = 0, sh = 0, sp = 0, sb = 0, mx = 0, mn = 99; int n = 0, stall = 0, luff = 0;
    b.psi = wrapPi(cfg.twd * D2R - twa * D2R); b.u = 2;
    for (double t = 0; t < 240; t += 1.0 / 30) {
      sim.step(1.0 / 30, [&](Boat& bb, double dt) {
        double err = wrapPi((bb.twdW - twa) * D2R - bb.psi); bb.rudder = clampd(-err * 1.5 + bb.r * 0.8, -0.4, 0.4) * -1;
        bb.autoTrim(dt, bb.heelTarget()); bb.autoHike(dt, bb.heelTarget(), 0.035); bb.autoBoard(dt); });
      if (t > 60) { double heel = -b.phi * b.tack() * R2D; sa += b.alphaMain; sh += heel; sp += b.u; sb += b.mainSheet; n++; mx = std::max(mx, heel); mn = std::min(mn, heel); if (b.alphaMain > 28) stall++; tmin = std::min(tmin, b.twsW / KN); tmax = std::max(tmax, b.twsW / KN); if (b.alphaMain < 4) luff++; }
    }
    printf("%-8s tws %4.1f twa %5.0f | spd %5.2f kn  alpha %5.1f  sheet %.2f  heel avg %5.1f min %5.1f max %5.1f  stall %4.1f%% luff %4.1f%% twa_now %4.0f tws_local %.1f (%.1f-%.1f) awa %.0f\n", boat, tws, twa, sp / n / KN, sa / n, sb / n, sh / n, mn, mx, 100.0 * stall / n, 100.0 * luff / n, b.twa() * R2D, b.twsW / KN, tmin, tmax, b.awa * R2D);
  }
}

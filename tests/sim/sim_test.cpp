// Headless race test: AI sails every boat (player included) through a race; prints results and a polar check.
#include "../src/geo.h"
#include "../src/depth.h"
#include "../src/env.h"
#include "../src/race.h"
#include <cstdio>
#include <chrono>
using namespace lfx;
int main(int argc, char** argv) {
  auto t0 = std::chrono::steady_clock::now();
  Geo::load(dataPath("world.json")); bool dok = Depth::load(dataPath("depth")); Env::init(); loadPolars(dataPath("polars.json")); loadBoats(dataPath("boats.json"));
  printf("loaded in %.2fs depth=%d aids=%zu classes=%zu\n", std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count(), dok, Depth::aids.size(), boatIds().size());
  // polar check for every class
  printf("%-10s %-9s  up@8  up@12  up@20 | dn@12  | bsp90@12 bsp90@20\n", "class", "group");
  for (auto& id : boatIds()) {
    const BoatSpec& S = boatSpec(id); Polar a = polar(id, 8), b = polar(id, 12), c = polar(id, 20);
    printf("%-10s %-9s %5.1f/%4.2f %4.1f/%4.2f %4.1f/%4.2f | %5.1f/%4.2f | %5.2f %5.2f\n", id.c_str(), S.group.c_str(), a.up, polarSpeed(id, 8, a.up) * std::cos(a.up * D2R),
           b.up, polarSpeed(id, 12, b.up) * std::cos(b.up * D2R), c.up, polarSpeed(id, 20, c.up) * std::cos(c.up * D2R), b.dn, -polarSpeed(id, 12, b.dn) * std::cos(b.dn * D2R),
           polarSpeed(id, 12, 90), polarSpeed(id, 20, 90));
  }
  struct Case { int port; const char* boat; int fleet; double tws; const char* mode; };
  std::vector<Case> cases = {{11, "ilca7", 7, 11, "buoy"}, {12, "sunfish", 5, 10, "buoy"}, {2, "j70", 5, 12, "buoy"}, {3, "j105", 5, 14, "buoy"}, {14, "hobie16", 4, 12, "buoy"},
                             {11, "lightning", 4, 9, "buoy"}, {0, "j24", 5, 16, "buoy"}, {0, "j35", 3, 14, "distance"}, {3, "tp52", 4, 16, "buoy"}, {3, "class40", 3, 18, "buoy"}};
  if (argc > 1) { cases.clear(); cases.push_back({std::atoi(argv[1]), argv[2], 5, argc > 3 ? std::atof(argv[3]) : 12, "buoy"}); }
  int fails = 0;
  for (auto& c : cases) {
    SimConfig cfg; cfg.port = c.port; cfg.boat = c.boat; cfg.fleet = c.fleet; cfg.tws = c.tws; cfg.twd = std::getenv("LFX_TWD") ? std::atof(std::getenv("LFX_TWD")) : 200; cfg.laps = 1; cfg.courseScale = 1; cfg.seqLen = 180; cfg.mode = c.mode;
    if (std::string(c.mode) == "distance") { cfg.distanceRace = "tor_niag"; cfg.port = 3; cfg.twd = 270; }
    auto ts = std::chrono::steady_clock::now();
    Sim sim(cfg);
    sim.player->ai = new AIController(sim.player, &sim, 1.0);
    double dt = 1.0 / 30; double maxT = std::string(c.mode) == "distance" ? 4 * 3600 : 5400;  // light-air buoy races can run long
    int caps = 0; bool wasCap = false;
    while (sim.raceClock() < maxT) {
      sim.step(dt, [](Boat& b, double dt) { b.ai->update(dt); });
      for (auto& b : sim.boats) if (b->capsized && b->capsizeT > 4) b->righting();
      if (sim.player->capsized && !wasCap) caps++; wasCap = sim.player->capsized;
      if (std::getenv("LFX_TRACE") && std::fmod(sim.t, 20.0) < dt) { Boat& b = *sim.player; printf("   t %6.0f leg %d u %5.2f twa %5.0f phi %5.1f rud %5.1f mode %s tws %4.1f awa %4.0f aM %4.1f sheet %.2f flat %.2f tw %.2f hike %.2f board %.2f lee %.1f hs %.2f\n", sim.raceClock(), b.race.leg, b.u / KN, b.twa() * R2D, b.phi * R2D, b.rudder * R2D, b.ai->mode.c_str(), b.twsW / KN, b.awa * R2D, b.alphaMain, b.mainSheet, b.flat, b.twist, b.hike, b.board, b.leeway * R2D, b.seaHs); }
      bool all = true; for (auto& b : sim.boats) if (!b->race.finished) all = false;
      if (all) break;
    }
    double wall = std::chrono::duration<double>(std::chrono::steady_clock::now() - ts).count();
    int fin = 0; for (auto& b : sim.boats) fin += b->race.finished;
    printf("== port %d %s %s L=%.0f tws %.0f  sim %.0fs in %.1fs wall  finished %d/%zu  player capsizes %d\n", c.port, c.boat, c.mode, sim.course->length, c.tws, sim.raceClock(), wall, fin, sim.boats.size(), caps);
    for (auto& b : sim.boats) {
      printf("  %-9s %s leg %d pen %.0f", b->sailNo.c_str(), b->race.finished ? fmtTime(b->race.finishT).c_str() : "DNF", b->race.leg, b->race.penalty);
      if (!b->race.finished) printf("   mode %s u %.2f twa %.0f heel %.0f started %d ocs %d aground %d capsized %d dist %.0f depth %.1f", b->ai ? b->ai->mode.c_str() : "-", b->u / KN, b->twa() * R2D, b->phi * R2D, b->race.started, b->race.ocs, b->aground, b->capsized, b->race.dist, b->depth);
      printf("\n");
    }
    if (fin < (int)sim.boats.size()) fails++;
  }
  printf("%s\n", fails ? "SOME BOATS DID NOT FINISH" : "all races finished");
  return 0;
}

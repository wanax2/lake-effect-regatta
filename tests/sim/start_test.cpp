// Start-quality harness: runs only the starting sequence and the first minute, and reports per-boat start times.
//   start_test [boat|all] [seeds] [skill]     env LFX_ST=1: per-boat log at the go decision
#include "../src/geo.h"
#include "../src/depth.h"
#include "../src/env.h"
#include "../src/race.h"
#include <algorithm>
#include <cstdio>
#include <cstring>
using namespace lfx;
int main(int argc, char** argv) {
  Geo::load(dataPath("world.json")); Depth::load(dataPath("depth")); Env::init(); loadPolars(dataPath("polars.json")); loadBoats(dataPath("boats.json"));
  struct Case { int port; const char* boat; int fleet; double tws; };
  std::vector<Case> cases = {{11, "ilca7", 10, 11}, {11, "ilca7", 10, 17}, {12, "sunfish", 7, 9}, {11, "melges15", 7, 12}, {2, "j70", 9, 12}, {2, "j70", 9, 6},
                             {3, "j105", 7, 14}, {0, "j24", 8, 18}, {14, "hobie16", 6, 13}, {2, "melges24", 7, 10}, {11, "lightning", 7, 9}, {3, "j109", 6, 10}};
  const char* only = argc > 1 && std::strcmp(argv[1], "all") ? argv[1] : nullptr; int seeds = argc > 2 ? std::atoi(argv[2]) : 3; double skill = argc > 3 ? std::atof(argv[3]) : 1.0;
  std::vector<double> all; int ocsAll = 0, nAll = 0, contAll = 0, penAll = 0, recalls = 0;
  for (auto& c : cases) {
    if (only && std::strcmp(only, c.boat)) continue;
    std::vector<double> ts; int ocs = 0, n = 0, cont = 0, pen = 0;
    for (int seed = 0; seed < seeds; seed++) {
      SimConfig cfg; cfg.port = c.port; cfg.boat = c.boat; cfg.fleet = c.fleet; cfg.tws = c.tws; cfg.twd = 200 + seed * 37; cfg.laps = 2; cfg.courseScale = 0.8; cfg.mode = "buoy";
      cfg.seqLen = boatSpec(c.boat).isDinghy() || boatSpec(c.boat).isCat() ? 120 : 180; cfg.skill = skill;
      Sim sim(cfg); sim.player->ai = new AIController(sim.player, &sim, skill);
      double dt = 1.0 / 30; int guard = 0;
      double nextLog = -1e9;
      while (sim.raceClock() < 75 && guard++ < 30 * 1200) {
        sim.step(dt, [](Boat& b, double d) { b.ai->update(d); });
        if (std::getenv("LFX_ST") && seed == std::atoi(std::getenv("LFX_ST")) && sim.raceClock() > (std::getenv("LFX_ST0") ? std::atof(std::getenv("LFX_ST0")) : -70) && sim.raceClock() < 40 && sim.raceClock() >= nextLog) {
          nextLog = std::floor(sim.raceClock() / 5) * 5 + 5; auto& st = sim.course->start; V2 rt = rightOf(st.up);
          printf(" rc %4.0f twd-line %4.0f |", sim.raceClock(), wrapPi((sim.player->twdW - sim.cfg.twd) * D2R) * R2D);
          for (auto& bb : sim.boats) { double lat = (bb->x - st.mid.x) * rt.x + (bb->z - st.mid.z) * rt.z; printf(" %d%c%-5.5s %4.0f/%4.0f u%3.1f a%4.0f |", bb->id, bb->race.started ? '*' : ' ', bb->ai->mode.c_str(), -sim.lineSide(*bb), lat, bb->u, bb->twa() * R2D); }
          printf("\n");
        }
      }
      for (auto& b : sim.boats) { n++; ts.push_back(b->race.started ? b->race.startT : 75); }
      if (std::getenv("LFX_RACE")) { printf("   %s tws %.0f seed %d: ocs %d recalls %d contacts %d pens %d | starts:", c.boat, c.tws, seed, sim.stats.ocs, sim.generalRecalls, sim.stats.contacts, sim.stats.penalties); for (auto& b : sim.boats) printf(" %.0f", b->race.started ? b->race.startT : 75.0); printf("\n"); }
      ocs += sim.stats.ocs; cont += sim.stats.contacts; pen += sim.stats.penalties; recalls += sim.generalRecalls;
    }
    std::sort(ts.begin(), ts.end());
    printf("%-9s tws %2.0f n %3d | median %5.1f  p75 %5.1f  p90 %5.1f  max %5.1f | <5s %3.0f%%  late>15s %3.0f%% | ocs %d contacts %d pens %d\n", c.boat, c.tws, n, ts[n / 2], ts[n * 3 / 4], ts[n * 9 / 10], ts.back(),
           100.0 * std::count_if(ts.begin(), ts.end(), [](double t) { return t < 5; }) / n, 100.0 * std::count_if(ts.begin(), ts.end(), [](double t) { return t > 15; }) / n, ocs, cont, pen);
    all.insert(all.end(), ts.begin(), ts.end()); ocsAll += ocs; nAll += n; contAll += cont; penAll += pen;
  }
  std::sort(all.begin(), all.end());
  printf("ALL n %d | median %.1f p75 %.1f p90 %.1f | <5s %.0f%% late>15s %.0f%% | ocs %.2f/boat contacts %.2f pens %.2f recalls %d\n", nAll, all[nAll / 2], all[nAll * 3 / 4], all[nAll * 9 / 10],
         100.0 * std::count_if(all.begin(), all.end(), [](double t) { return t < 5; }) / nAll, 100.0 * std::count_if(all.begin(), all.end(), [](double t) { return t > 15; }) / nAll, (double)ocsAll / nAll, (double)contAll / nAll, (double)penAll / nAll, recalls);
}

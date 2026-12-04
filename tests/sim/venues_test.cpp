// Headless check of the new venues and distance races: every port launches in water and the AI fleet finishes each distance race.
#include "../src/geo.h"
#include "../src/depth.h"
#include "../src/env.h"
#include "../src/race.h"
#include <cstdio>
#include <cstring>
using namespace lfx;
int main(int argc, char** argv) {
  Geo::load(dataPath("world.json")); Depth::load(dataPath("depth")); Env::init(); loadPolars(dataPath("polars.json"));
  int bad = 0;
  if (std::getenv("LFX_PORTS_ONLY")) { for (size_t i = 0; i < Geo::ports.size(); i++) { Geo::regionFor((int)i); const Port& p = Geo::ports[i]; auto d = Geo::depthAt(p.lx, p.lz); if (d.depth < 1.0) printf("port %s launch depth %.1f\n", p.name.c_str(), d.depth); } printf("ports checked\n"); return 0; }
  for (size_t i = 0; i < Geo::ports.size(); i++) { Geo::regionFor((int)i); const Port& p = Geo::ports[i]; auto d = Geo::depthAt(p.lx, p.lz); if (d.depth < 1.0) { printf("port %s launch depth %.1f\n", p.name.c_str(), d.depth); bad++; } }
  static const char* WORLD_RACES[] = {"newport_bermuda", "annapolis_newport", "block_island", "chicago_mackinac", "bayview_mackinac"};
  for (auto& r : distanceRaces()) {
    if (argc > 1 && std::strcmp(argv[1], r.id.c_str())) continue;
    if (argc == 1 && r.id == "lo300") continue;  // long; run explicitly
    int port = -1; for (size_t i = 0; i < Geo::ports.size(); i++) if (Geo::ports[i].name == r.port) port = (int)i;
    if (port < 0) { printf("race %s: unknown port %s\n", r.id.c_str(), r.port.c_str()); bad++; continue; }
    bool world = false; for (const char* w : WORLD_RACES) if (r.id == w) world = true;
    SimConfig cfg; cfg.mode = "distance"; cfg.distanceRace = r.id; cfg.port = port; cfg.boat = world ? "j109" : boatIds()[std::min<size_t>(1, boatIds().size() - 1)]; cfg.fleet = 3; cfg.tws = 13; cfg.twd = 250; cfg.seqLen = 120;
    if (std::getenv("LFX_BOAT")) cfg.boat = std::getenv("LFX_BOAT");
    Sim sim(cfg); sim.player->ai = new AIController(sim.player, &sim, 1.0);
    double dt = world ? 1.0 / 10 : 1.0 / 20, maxT = (world ? 6 * 24 : 30) * 3600.0; int ground = 0;
    while (sim.raceClock() < maxT) {
      sim.step(dt, [](Boat& b, double d) { b.ai->update(d); });
      for (auto& b : sim.boats) if (b->aground && !b->race.finished) ground++;   // racing boats only
      if (std::getenv("LFX_VT") && std::fmod(sim.t, std::atof(std::getenv("LFX_VT")) > 1 ? std::atof(std::getenv("LFX_VT")) : 1800.0) < 0.04) for (auto& bp : sim.boats) { Boat& b = *bp; double la, lo; Geo::toLL(b.x, b.z, la, lo); printf("   %d t %6.0f leg %d mode %-7s u %.1f twa %4.0f depth %5.1f aground %d %.4f,%.4f %s want %.0f fin %.0f twd %.0f\n", b.id, sim.raceClock(), b.race.leg, b.ai->mode.c_str(), b.u / KN, b.twa() * R2D, b.depth, b.aground, la, lo, b.ai->reason.c_str(), std::fmod(b.ai->wantHdg * R2D + 720, 360), std::fmod(std::atan2(sim.course->finA.x+sim.course->finB.x-2*b.x, -(sim.course->finA.z+sim.course->finB.z-2*b.z))*R2D+720,360), b.twdW); }
      bool all = true; for (auto& b : sim.boats) if (!b->race.finished) all = false;
      if (all) break;
    }
    int fin = 0; for (auto& b : sim.boats) fin += b->race.finished;
    printf("%-14s %-28s %d/%zu finished in %s, aground-steps %d\n", r.id.c_str(), r.port.c_str(), fin, sim.boats.size(), fmtTime(sim.raceClock()).c_str(), ground);
    if (fin < (int)sim.boats.size()) bad++;
  }
  printf(bad ? "FAIL %d\n" : "OK\n", bad);
  return bad != 0;
}

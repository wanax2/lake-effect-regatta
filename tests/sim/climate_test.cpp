// Climatology / weather sanity checks: forecasts per region and month, Gulf Stream and tides, fog, and races with real weather on.
#include "../src/geo.h"
#include "../src/depth.h"
#include "../src/env.h"
#include "../src/race.h"
#include <cstdio>
#include <cstring>
using namespace lfx;

int main(int argc, char** argv) {
  Geo::load(dataPath("world.json")); Depth::load(dataPath("depth")); Env::init(); loadPolars(dataPath("polars.json")); loadBoats(dataPath("boats.json"));
  int bad = 0;
  if (!Env::loadClimate(dataPath("climate.json"))) { printf("climate.json failed to load\n"); return 1; }
  static const char* CMP[] = {"N", "NE", "E", "SE", "S", "SW", "W", "NW"};
  // 1. forecast statistics: mean speed, most common direction sector, event rates
  for (size_t r = 0; r < Env::regions.size(); r++) {
    printf("%-34s", Env::regions[r].name.c_str());
    for (int m : {4, 6, 9, 10}) {
      double sp = 0; int sec[8] = {}; int fog = 0, storm = 0, front = 0, gale = 0; const int N = 2000;
      for (int i = 0; i < N; i++) { auto f = Env::drawForecast((int)r, m, 14, 1.3, i * 7919 + 13); sp += f.tws; sec[(int)std::floor(wrap360(f.twd + 22.5) / 45) % 8]++; fog += f.fogVis > 0; storm += f.storm; front += f.front; gale += f.gale; }
      int best = 0; for (int k = 1; k < 8; k++) if (sec[k] > sec[best]) best = k;
      printf(" | %s %4.1fkn %-2s fog%3.0f%% ts%3.0f%% fr%3.0f%% gl%3.0f%%", Env::monthName(m).substr(0, 3).c_str(), sp / N, CMP[best], 100.0 * fog / N, 100.0 * storm / N, 100.0 * front / N, 100.0 * gale / N);
    }
    printf("\n");
  }
  // 2. region lookup
  struct Q { const char* lake; double lat, lon; const char* want; } qs[] = {{"Lake Ontario", 43.6, -77.5, "ontario"}, {"Cayuga Lake", 42.5, -76.5, "fingerlakes"}, {"", 41.45, -71.35, "newengland"}, {"", 34.0, -66.0, "atlantic"}, {"", 38.9, -76.4, "chesapeake"}, {"", 42.5, -87.5, "michigan"}, {"", 44.5, -82.5, "huron"}};
  for (auto& q : qs) { int r = Env::regionFor(q.lake, q.lat, q.lon); const char* got = r >= 0 ? Env::regions[r].id.c_str() : "none"; if (std::strcmp(got, q.want)) { printf("regionFor(%s %.2f,%.2f) = %s, want %s\n", q.lake, q.lat, q.lon, got, q.want); bad++; } }
  // 3. Gulf Stream across the Newport-Bermuda rhumb line (~38N 69W): strongest current should be ~4 kn setting ENE
  Env::S.tideSeed = 0; double best = 0, bdir = 0, blat = 0;
  for (double lat = 36.0; lat <= 40.5; lat += 0.02) { V2 p = Geo::toXZ(lat, -69.0); V2 c = Env::currentAt(p.x, p.z, 0); double s = std::hypot(c.x, c.z); if (s > best) { best = s; bdir = wrap360(std::atan2(c.x, -c.z) * R2D); blat = lat; } }
  printf("Gulf Stream at 69W: max %.1f kn setting %03.0f at %.2fN\n", best / KN, bdir, blat);
  if (best / KN < 3 || best / KN > 6 || bdir < 30 || bdir > 120) bad++;
  // tide at the Race
  { V2 p = Geo::toXZ(41.24, -72.06); double mx = 0; for (double t = 0; t < 13 * 3600; t += 600) mx = std::max(mx, std::hypot(Env::currentAt(p.x, p.z, t).x, Env::currentAt(p.x, p.z, t).z)); printf("The Race tidal stream max %.1f kn\n", mx / KN); if (mx / KN < 2.5) bad++; }
  // lakes have no ocean current
  { V2 p = Geo::toXZ(42.55, -76.55); V2 c = Env::currentAt(p.x, p.z, 0); if (std::hypot(c.x, c.z) > 0.01) { printf("current on Cayuga!\n"); bad++; } }
  // 4. races with real weather: one buoy race per region that has a venue, a long distance race
  int ok = 0, tot = 0;
  for (int pi = 0; pi < (int)Geo::ports.size(); pi += (argc > 1 ? 1 : 3)) {
    const Port& P = Geo::ports[pi]; double lat = P.lat, lon = P.lon;
    int reg = Env::regionFor(P.lake, lat, lon); if (reg < 0) { printf("no region for %s (%s)\n", P.name.c_str(), P.lake.c_str()); bad++; continue; }
    {  // baseline without climate: venues whose buoy course fails anyway are not a weather problem
      SimConfig cfg; cfg.port = pi; cfg.boat = "j70"; cfg.fleet = 3; cfg.mode = "buoy"; cfg.laps = 1; cfg.courseScale = 0.8; cfg.tws = 11; cfg.twd = 220;
      Sim sim(cfg); sim.player->ai = new AIController(sim.player, &sim, 1.0);
      while (sim.raceClock() < 1.5 * 3600) { sim.step(0.05, [](Boat& b, double d) { b.ai->update(d); }); if (sim.player->race.finished) break; }
      if (!sim.player->race.finished) { printf("  %-30s skipped: buoy course does not work here even without weather\n", P.name.c_str()); continue; }
    }
    for (int m : {4, 7, 10}) {
      Env::forecast = Env::drawForecast(reg, m, 14, 1.3, pi * 31 + m);
      SimConfig cfg; cfg.port = pi; cfg.boat = "j70"; cfg.fleet = 3; cfg.mode = "buoy"; cfg.climate = true; cfg.laps = 1; cfg.courseScale = 0.8; cfg.season = Env::monthName(m).substr(0, 3);
      cfg.tws = Env::forecast.tws; cfg.twd = Env::forecast.twd; cfg.gustiness = Env::forecast.gust; cfg.shiftiness = Env::forecast.shift; cfg.front = Env::forecast.front || Env::forecast.storm;
      Sim sim(cfg); sim.player->ai = new AIController(sim.player, &sim, 1.0);
      double dt = 1.0 / 20; int fogT = 0;
      while (sim.raceClock() < 2.5 * 3600) { sim.step(dt, [](Boat& b, double d) { b.ai->update(d); }); bool all = true; for (auto& b : sim.boats) if (!b->race.finished) all = false; if (all) break; if (std::fmod(sim.t, 60) < dt && Env::visibility(sim.player->x, sim.player->z, sim.t) < 1e8) fogT++; }
      int fin = 0; for (auto& b : sim.boats) fin += b->race.finished; tot++; if (fin == (int)sim.boats.size() || (Env::forecast.gale && fin >= 2)) ok++;
      printf("  %-30s %-9s %4.0f kn %03.0f %s%s%s finished %d/%zu in %s%s  water %.0f\n", P.name.c_str(), Env::monthName(m).c_str(), Env::forecast.tws, Env::forecast.twd, Env::forecast.gale ? "gale " : "", Env::forecast.storm ? "storm " : Env::forecast.front ? "front " : "", Env::forecast.fogVis > 0 ? "fog " : "", fin, sim.boats.size(), fmtTime(sim.raceClock()).c_str(), fogT ? (" (fog " + std::to_string(fogT) + " min)").c_str() : "", Env::S.waterT);
    }
  }
  printf("races with real weather: %d/%d finished\n", ok, tot);
  if (ok < tot * 0.9) bad++;
  printf("%s\n", bad ? "FAIL" : "OK");
  return bad ? 1 : 0;
}

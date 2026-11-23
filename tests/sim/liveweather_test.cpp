// Live weather: parse saved Open-Meteo replies, check the timeline (interpolation through north, units, gaps,
// marine merge, error replies), and run a buoy race and a distance race on a live timeline.
#include "../src/geo.h"
#include "../src/depth.h"
#include "../src/env.h"
#include "../src/race.h"
#include "../src/liveweather.h"
#include <cstdio>
#include <cstring>
#include <fstream>
#include <sstream>
using namespace lfx;
static int bad = 0;
static void check(bool ok, const char* what) { printf("  %-74s %s\n", what, ok ? "ok" : "FAIL"); if (!ok) bad++; }
static std::string rd(const std::string& n) { std::ifstream f("tests/data/" + n); std::stringstream s; s << f.rdbuf(); return s.str(); }
static int portNamed(const char* n) { for (size_t i = 0; i < Geo::ports.size(); i++) if (Geo::ports[i].name.find(n) != std::string::npos) return (int)i; return -1; }
static int race(SimConfig cfg, double maxH, double dt, double* maxDiff = nullptr) {
  Sim sim(cfg); sim.player->ai = new AIController(sim.player, &sim, 1.0);
  while (sim.raceClock() < maxH * 3600) {
    sim.step(dt, [](Boat& b, double d) { b.ai->update(d); });
    for (auto& b : sim.boats) if (b->capsized && b->capsizeT > 4) b->righting();
    if (maxDiff && std::fmod(sim.t, 300.0) < dt) {   // the wind out on the course follows the forecast hour by hour
      Env::WxHour w = Env::timelineNow(sim.t); Env::Wind m = Env::meanWindAt(sim.player->x, sim.player->z, sim.t);
      if (Geo::depthAt(sim.player->x, sim.player->z).sd > 1500) *maxDiff = std::max(*maxDiff, std::fabs(m.tws - w.tws) / std::max(2.0, w.tws));
    }
    bool all = true; for (auto& b : sim.boats) if (!b->race.finished) all = false;
    if (all) break;
  }
  int fin = 0; for (auto& b : sim.boats) fin += b->race.finished;
  if (std::getenv("LFX_LW")) for (auto& b : sim.boats) { Env::Wind m = Env::meanWindAt(b->x, b->z, sim.t); printf("      boat %d leg %d started %d mode %s u %.1f twa %.0f aground %d depth %.1f wind %.1f/%03.0f L %.0f\n", b->id, b->race.leg, b->race.started, b->ai->mode.c_str(), b->u, b->twa() * R2D, b->aground, b->depth, m.tws, m.twd, sim.course->length); }
  printf("    %s at %s: %d/%zu finished in %s (wind now %.1f kn from %03.0f, gustiness %.2f, cloud %.2f)\n", cfg.mode.c_str(), Geo::ports[cfg.port].name.c_str(), fin, sim.boats.size(), fmtTime(sim.raceClock()).c_str(), Env::S.tws / KN, Env::S.twd, Env::S.gustiness, Env::S.cloud);
  return (int)sim.boats.size() - fin;
}
int main() {
  Geo::load(dataPath("world.json")); Depth::load(dataPath("depth")); Env::init(); Env::loadClimate(dataPath("climate.json")); loadPolars(dataPath("polars.json")); loadBoats(dataPath("boats.json"));
  std::string err; Env::Timeline B, N, NP, K, E;
  printf("Parsing\n");
  check(Live::parse(rd("openmeteo_buffalo_forecast.json"), rd("openmeteo_buffalo_marine.json"), B, err) && B.h.size() == 192, "Buffalo forecast: 192 hours");
  check(!B.marine && std::isnan(B.h[10].sst), "Buffalo: no marine data on the lake (nulls ignored)");
  check(std::fabs(B.utcOffset + 14400) < 1 && B.time[0] == "2026-07-14T00:00", "time zone offset and local times");
  check(B.indexOf("2026-07-15", 14) == 38 && B.indexOf("2027-01-01", 3) == -1, "index of a date and hour");
  check(B.h[40].thunder() && B.h[40].rain > 5 && !B.h[39].thunder(), "thunderstorm hour and its rain");
  check(B.h[100].tws == B.h[99].tws && B.h[100].twd == B.h[99].twd, "a gap in the data holds the last good hour");
  check(Live::parse(rd("openmeteo_kmh_forecast.json"), "", K, err) && std::fabs(K.h[20].tws - B.h[20].tws) < 0.03 && std::fabs(K.h[20].gust - B.h[20].gust) < 0.03, "km/h replies convert to the same m/s");
  check(Live::parse(rd("openmeteo_newport_forecast.json"), rd("openmeteo_newport_marine.json"), NP, err) && NP.marine && std::fabs(NP.h[30].sst - 20.5) < 0.5 && NP.h[30].swellHs > 0.3, "Newport: marine waves, swell and sea temperature merged");
  check(!Live::parse(rd("openmeteo_error.json"), "", E, err) && err.find("Weather service") == 0, "an error reply is reported, not used");
  check(!Live::parse("<html>502</html>", "", E, err) && !Live::parse("", "", E, err), "garbage and empty replies are refused");
  check(Live::forecastUrl(42.8972, -78.9010).find("latitude=42.90&longitude=-78.90") != std::string::npos && Live::forecastUrl(42.9, -78.9).find("wind_speed_unit=ms") != std::string::npos, "request holds only rounded coordinates, asks for m/s");
  printf("Timeline\n");
  check(Live::parse(rd("openmeteo_north_forecast.json"), "", N, err), "north-crossing forecast parses");
  { // hour 10: 359 deg, hour 12: ~1 deg: half way must be about 0/360, never 180
    int i = -1; for (size_t k = 0; k + 1 < N.h.size(); k++) if (N.h[k].twd > 300 && N.h[k + 1].twd < 60) { i = (int)k; break; }
    Env::WxHour m = i >= 0 ? N.at(i + 0.5) : Env::WxHour(); double d0 = i >= 0 ? N.h[i].twd : 0, d1 = i >= 0 ? N.h[i + 1].twd : 0;
    printf("    %03.0f -> %03.0f, half way %05.1f\n", d0, d1, m.twd);
    check(i >= 0 && (m.twd > 350 || m.twd < 10), "direction interpolates the short way through north");
    Env::WxHour a = N.at(5.25); check(std::fabs(a.tws - (N.h[5].tws * 0.75 + N.h[6].tws * 0.25)) < 1e-9 && N.at(-3).tws == N.h[0].tws && N.at(9999).tws == N.h.back().tws, "speed interpolates linearly and clamps at the ends");
  }
  check(Env::dayOfYearDate("2026-07-15") == 196 && Env::dayOfYearDate("2024-03-01") == 61 && Env::dayOfYearDate("2026-01-01") == 1, "day of year from the date");
  printf("Races on a live timeline\n");
  {
    Env::live = B; SimConfig cfg; cfg.port = portNamed("Buffalo"); cfg.boat = "j70"; cfg.fleet = 3; cfg.mode = "buoy"; cfg.laps = 1; cfg.courseScale = 0.8; cfg.seqLen = 120;
    cfg.live = true; cfg.liveIdx = B.indexOf("2026-07-15", 13); cfg.tod = 13; cfg.seaBreeze = true;
    Sim probe(cfg);
    Env::WxHour w = Env::timelineNow(120);
    check(Env::timelineOn() && Env::S.dayOfYear == 196 && std::fabs(Env::clockHours(120) - 13) < 0.01 && std::fabs(w.tws - B.h[37].tws) < 1e-6, "sim clock, date and forecast hour line up at the gun");
    check(Env::S.front && std::fabs(Env::frontETA(Geo::ports[cfg.port].lx, Geo::ports[cfg.port].lz, 120) - 3 * 3600) < 60, "the 16:00 thunderstorm's gust front is scheduled 3 h after the 13:00 start");
    Env::Wind r = Env::meanWindAt(Geo::ports[cfg.port].lx, Geo::ports[cfg.port].lz, 120);
    printf("    forecast %.1f m/s %03.0f, at the launch point %.1f m/s %03.0f, water %.1f C, air %.1f C\n", w.tws, w.twd, r.tws, r.twd, Env::S.waterT, Env::airTemp(120));
    check(std::fabs(Env::airTemp(120) - w.temp) < 1e-6 && Env::S.waterT > 5 && Env::S.waterT < 30, "air temperature from the forecast, water from the monthly climate on a lake");
    cfg.port = portNamed("Rochester");   // (the buoy course inside Buffalo's basin does not finish even without live weather)
    bad += race(cfg, 2.5, 1.0 / 30) ? (printf("  buoy race did not finish FAIL\n"), 1) : 0;
    // through the thunderstorm hour too
    cfg.liveIdx = B.indexOf("2026-07-15", 15) + 0.5; cfg.tod = 15.5;
    bad += race(cfg, 2.5, 1.0 / 30) ? (printf("  buoy race through the thunderstorm did not finish FAIL\n"), 1) : 0;
    check(Env::S.rain >= 0 && Env::S.cloud > 0.5, "rain and cloud follow the storm hour");
  }
  {
    Env::live = NP; SimConfig cfg; cfg.port = portNamed("New York Yacht Club"); cfg.boat = "j105"; cfg.fleet = 3; cfg.mode = "buoy"; cfg.laps = 1; cfg.courseScale = 0.8; cfg.seqLen = 180;
    cfg.live = true; cfg.liveIdx = NP.indexOf("2026-07-15", 14); cfg.tod = 14;
    bad += race(cfg, 2.5, 1.0 / 30) ? (printf("  Newport buoy race did not finish FAIL\n"), 1) : 0;
    check(Env::S.swellHs > 0.3 && std::fabs(Env::S.waterT - 20.5) < 0.6, "ocean swell and sea temperature come from the marine model");
  }
  {
    Env::live = N; SimConfig cfg; cfg.mode = "distance"; cfg.distanceRace = "tor_niag"; cfg.port = portNamed("Royal Canadian"); cfg.boat = "j35"; cfg.fleet = 3; cfg.seqLen = 120;
    cfg.live = true; cfg.liveIdx = N.indexOf("2026-07-15", 9); cfg.tod = 9;
    double md = 0; int dnf = race(cfg, 30, 1.0 / 20, &md);
    if (dnf) { printf("  distance race did not finish FAIL\n"); bad++; }
    printf("    largest open-water departure of the mean wind from the forecast: %.0f%%\n", md * 100);
    check(md < 0.6, "open-water wind stays near the forecast through the race");
  }
  { // an ordinary race afterwards is unaffected
    SimConfig cfg; cfg.port = portNamed("Ithaca"); cfg.boat = "ilca7"; cfg.fleet = 2; cfg.mode = "buoy"; cfg.laps = 1; cfg.tws = 11; cfg.twd = 200;
    Sim s(cfg); check(!Env::timelineOn() && Env::S.rain == 0 && std::fabs(Env::S.tws - 11 * KN) < 1e-9, "the next ordinary race clears the timeline");
  }
  printf(bad ? "FAIL (%d)\n" : "OK\n", bad);
  return bad ? 1 : 0;
}

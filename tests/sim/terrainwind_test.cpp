// Terrain-aware wind: maps and profiles at real venues, and timing.
//   terrainwind_test            all scenarios
//   terrainwind_test map <port substring> <wind from deg> [half-size m] [cell m]
#include "../src/geo.h"
#include "../src/depth.h"
#include "../src/env.h"
#include "../src/terrainwind.h"
#include <chrono>
#include <cstdio>
#include <cstring>
using namespace lfx;

static int portIdx(const char* name) {
  for (size_t i = 0; i < Geo::ports.size(); i++) if (Geo::ports[i].name.find(name) != std::string::npos) return (int)i;
  return -1;
}
static void setPort(int pi) { Geo::regionFor(pi); TW::reset(); }
static void plainWind(double tws, double twd) {
  Env::S = Env::Conditions(); Env::S.tws = tws * KN; Env::S.twd = twd; Env::S.gustiness = 0; Env::S.shiftiness = 0;
}
// ASCII map: speed factor (digits 0-9 = 0..90%+, '#' land), plus direction deviation summary over the water
static void map(const char* port, double twd, double half = 5000, double cell = 250) {
  int pi = portIdx(port); if (pi < 0) { printf("no port %s\n", port); return; }
  setPort(pi); plainWind(12, twd);
  const Port& P = Geo::ports[pi];
  int n = (int)(2 * half / cell);
  double sum = 0, dmax = 0, dsum = 0, gsum = 0; int cnt = 0;
  printf("\n== %s, gradient %03.0f deg 12 kn: local speed %% (0-9 = x10%%, # land), N up, %.0f m cells, port at centre\n", P.name.c_str(), twd, cell);
  for (int j = 0; j < n; j++) {
    printf("   ");
    for (int i = 0; i < n; i++) {
      double x = P.x - half + (i + 0.5) * cell, z = P.z - half + (j + 0.5) * cell;
      if (Geo::signedDist(x, z).sd < 0) { printf("#"); continue; }
      Env::Wind w = Env::meanWindAt(x, z, 0);
      double f = w.tws / Env::S.tws, dd = std::remainder(w.twd - twd, 360.0);
      TW::Mod m = TW::at(x, z, twd, 0);
      sum += f; dsum += std::fabs(dd); dmax = std::max(dmax, std::fabs(dd)); gsum += m.gust; cnt++;
      int d = (int)std::floor(f * 10);
      if (getenv("TWDIR")) { int q = (int)std::lround(dd / 10); printf("%c", q == 0 ? '.' : q > 0 ? (char)('0' + std::min(9, q)) : (char)('a' + std::min(9, -q - 1))); }
      else printf("%c", f >= 1.05 ? '+' : '0' + std::max(0, std::min(9, d)));
    }
    printf("\n");
  }
  if (cnt) printf("   water cells %d: mean speed %.0f%%, mean |direction change| %.1f deg (max %.0f), mean gust x%.2f\n", cnt, 100 * sum / cnt, dsum / cnt, dmax, gsum / cnt);
}
// profile straight out from the port along a compass bearing
static void profile(const char* port, double twd, double brg, const char* note) {
  int pi = portIdx(port); if (pi < 0) return;
  setPort(pi); plainWind(12, twd);
  const Port& P = Geo::ports[pi];
  printf("\n-- %s, wind from %03.0f (%s); out along %03.0f from the launch:\n   dist_m  speed%%  dir   gust  fetch_m  shelter\n", P.name.c_str(), twd, note, brg);
  double ux = std::sin(brg * D2R), uz = -std::cos(brg * D2R);
  for (double d : {100.0, 250.0, 500.0, 1000.0, 2000.0, 3000.0, 5000.0, 8000.0, 12000.0}) {
    double x = P.lx + ux * d, z = P.lz + uz * d;
    if (Geo::signedDist(x, z).sd < 0) { printf("   %6.0f  (land)\n", d); continue; }
    Env::Wind w = Env::meanWindAt(x, z, 0); TW::Mod m = TW::at(x, z, twd, 0);
    printf("   %6.0f  %5.0f   %03.0f  x%.2f  %7.0f  %.2f   %s\n", d, 100 * w.tws / Env::S.tws, w.twd, m.gust, std::min(m.fetch, 99999.0), m.shelter, getenv("TWX") ? TW::explain(x, z, twd).c_str() : "");
  }
}
static void breeze(const char* port, double twd, double tws, double brg, int doy) {
  int pi = portIdx(port); if (pi < 0) return;
  setPort(pi); plainWind(tws, twd);
  Env::S.seaBreeze = true; Env::S.dayOfYear = doy; Env::S.tod = 0;
  double lat, lon; Geo::toLL(Geo::ports[pi].x, Geo::ports[pi].z, lat, lon); Env::S.latitude = lat;
  const Port& P = Geo::ports[pi];
  printf("\n-- %s lake/sea breeze: gradient %03.0f %.0f kn, day %d; out along %03.0f\n   hour |", P.name.c_str(), twd, tws, doy, brg);
  double ds[] = {500, 2000, 5000, 10000, 20000};
  for (double d : ds) printf("  %5.0f m   ", d);
  printf("\n");
  double ux = std::sin(brg * D2R), uz = -std::cos(brg * D2R);
  for (double h : {9.0, 11.0, 13.0, 15.0, 17.0, 19.0}) {
    printf("   %4.0f |", h);
    for (double d : ds) {
      double x = P.lx + ux * d, z = P.lz + uz * d;
      if (Geo::signedDist(x, z).sd < 0) { printf("   land     "); continue; }
      Env::Wind w = Env::meanWindAt(x, z, h * 3600);
      printf("  %03.0f/%4.1f  ", w.twd, w.tws / KN);
    }
    printf("\n");
  }
}

int main(int argc, char** argv) {
  Geo::load(dataPath("world.json")); Depth::load(dataPath("depth")); Env::init();
  if (argc > 3 && !strcmp(argv[1], "map")) { map(argv[2], atof(argv[3]), argc > 4 ? atof(argv[4]) : 5000, argc > 5 ? atof(argv[5]) : 250); return 0; }
  // timing: first (tile build) and warm lookups
  {
    int pi = portIdx("Ithaca"); setPort(pi); plainWind(12, 200);
    const Port& P = Geo::ports[pi];
    auto t0 = std::chrono::steady_clock::now();
    TW::Mod m = TW::at(P.lx, P.lz + -2000, 200, 0);
    double cold = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
    t0 = std::chrono::steady_clock::now(); double acc = 0; int N = 200000;
    for (int k = 0; k < N; k++) acc += TW::at(P.lx + (k % 100) * 7.0, P.lz - 2000 - (k / 100 % 50) * 9.0, 195 + (k % 11), 0).spd;
    double warm = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count() / N;
    printf("timing: first lookup (builds DEM blocks + tile) %.2f s, warm lookup %.2f us (%.3f, %d tiles)\n", cold, warm * 1e6, acc / N + m.spd * 0, TW::cachedTiles());
  }
  map("Ithaca", 180, 4000, 200);
  map("Ithaca", 270, 4000, 200);
  profile("Ithaca", 180, 340, "S wind: along the lake, off Ithaca's town and hills");
  profile("Ithaca", 270, 340, "W wind: straight across the 2 km lake");
  map("Royal Canadian", 0, 5000, 250);
  profile("Royal Canadian", 0, 180, "N wind: offshore over the city and the islands");
  profile("Rochester", 180, 0, "S wind: offshore");
  profile("Rochester", 0, 0, "N wind: onshore, 80 km of fetch");
  profile("Watkins", 180, 0, "S wind up Seneca Lake");
  profile("Watkins", 250, 0, "WSW wind across Seneca Lake");
  breeze("Rochester", 200, 6, 0, 196);
  breeze("Rochester", 200, 14, 0, 196);
  breeze("Ithaca", 220, 6, 340, 196);
  breeze("New York Yacht Club", 270, 8, 200, 196);
  breeze("Rochester", 237, 6, 0, 196); breeze("Rochester", 274, 6, 0, 196);
  map("New York Yacht Club", 225, 6000, 300);
  return 0;
}

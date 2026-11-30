// The set shift patterns over a race: pattern_probe [port]  (wind direction at the course centre every minute, each pattern)
#include "../src/geo.h"
#include "../src/depth.h"
#include "../src/env.h"
#include "../src/race.h"
#include "../src/common.h"
#include <cstdio>
#include <cstdlib>
using namespace lfx;
int main(int argc, char** argv) {
  Geo::load(dataPath("world.json")); Depth::load(dataPath("depth")); Env::init(); loadPolars(dataPath("polars.json")); loadBoats(dataPath("boats.json"));
  for (int p = 0; p <= 5; p++) {
    SimConfig c; c.port = argc > 1 ? atoi(argv[1]) : 11; c.boat = "ilca7"; c.fleet = 1; c.windPattern = p; c.tws = 10; c.twd = 200; c.seqLen = 120; c.climate = false;
    Sim s(c); double x = s.port->lx, z = s.port->lz;
    printf("pattern %d (course twd %.0f):", p, s.cfg.twd);
    for (double t = 0; t <= 1800; t += 60) printf(" %.0f", Env::windAt(x, z, t).twd);
    printf("\n");
  }
}

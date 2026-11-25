// Cost of Geo::elevation over the near terrain of a venue.  elev_bench <port>
#include "../src/common.h"
#include "../src/geo.h"
#include "../src/depth.h"
#include "../src/env.h"
#include "../src/race.h"
#include <chrono>
#include <cstdio>
#include <cstdlib>
using namespace lfx;
int main(int argc, char** argv) {
  int port = argc > 1 ? atoi(argv[1]) : 11;
  Geo::load(dataPath("world.json")); Depth::load(dataPath("depth")); Env::init(); const Port& p = Geo::ports[port];
  for (int pass = 0; pass < 2; pass++) {
    auto t0 = std::chrono::steady_clock::now(); long n = 0, land = 0; double sum = 0;
    for (double z = -1920; z < 1920; z += 7.5) for (double x = -1920; x < 1920; x += 7.5) { Elev e = Geo::elevation(p.lx + x, p.lz + z); n++; land += e.h > 0; sum += e.h; }
    double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
    printf("%s pass %d: %ld points (%ld land) %.0f ms  %.0f ns/point  mean h %.2f\n", p.name.c_str(), pass, n, land, ms, ms * 1e6 / n, sum / n);
  }
}

// Ground profile through a venue: from the launch point through the club and on inland.  shore_probe <port> [step] [n]
#include "../src/geo.h"
#include "../src/common.h"
#include "../src/depth.h"
#include "../src/env.h"
#include "../src/race.h"
#include <cstdio>
#include <cstdlib>
#include <cmath>
using namespace lfx;
int main(int argc, char** argv) {
  int port = argc > 1 ? atoi(argv[1]) : 11; double step = argc > 2 ? atof(argv[2]) : 25; int n = argc > 3 ? atoi(argv[3]) : 40;
  Geo::load(dataPath("world.json")); Depth::load(dataPath("depth")); Env::init(); const Port& p = Geo::ports[port];
  double dx = p.x - p.lx, dz = p.z - p.lz, L = std::hypot(dx, dz); dx /= L; dz /= L;
  printf("%s  launch->club %.0f m\n", p.name.c_str(), L);
  double worst = 0, prev = 0; bool first = true;
  for (int k = -4; k < n; k++) {
    double x = p.lx + dx * k * step, z = p.lz + dz * k * step; Elev e = Geo::elevation(x, z);
    if (!first) worst = std::max(worst, std::fabs(e.h - prev) / step); prev = e.h; first = false;
    printf("%6.0f m  h %7.1f  sd %7.0f  src %d%s\n", k * step, e.h, e.sd, e.src, e.structure ? " structure" : "");
  }
  printf("steepest step: %.2f (rise/run)\n", worst);
}

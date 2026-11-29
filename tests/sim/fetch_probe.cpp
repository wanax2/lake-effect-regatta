// Fetch round the compass from a venue's launch point.  fetch_probe <port>
#include "../src/geo.h"
#include "../src/common.h"
#include "../src/depth.h"
#include "../src/env.h"
#include <cstdio>
#include <cstdlib>
#include <cmath>
using namespace lfx;
int main(int argc, char** argv) {
  int port = argc > 1 ? atoi(argv[1]) : 13;
  Geo::load(dataPath("world.json")); Depth::load(dataPath("depth")); Env::init(); const Port& p = Geo::ports[port];
  auto sd = Geo::signedDist(p.lx, p.lz); DepthInfo d = Geo::depthAt(p.lx, p.lz);
  printf("%s launch: coastline sd %.0f (negative = land), coarse %.0f, charted depth %.1f\n", p.name.c_str(), sd.sd, Geo::coarseSD(p.lx, p.lz), d.depth);
  for (int a = 0; a < 360; a += 30) { double r = a * 3.14159265 / 180; printf("  toward %03d: %.0f m\n", a, Geo::fetch(p.lx, p.lz, std::sin(r), -std::cos(r))); }
}

// The land round each venue: land_probe [part of a port name]  -> per venue the highest ground and the steepest 40 m
// step within 5 km of the launch, and how much of the model's water the elevation data calls high ground (a sign that
// the shoreline is misplaced). LFX_NODEMLAND=1 gives the generated hills for comparison.
// land_probe <name> <bearing> <from m> <to m> <step m> prints a profile through the launch point.
#include "../src/geo.h"
#include "../src/depth.h"
#include "../src/env.h"
#include "../src/terrainwind.h"
#include <cstdio>
#include <cstring>
#include <cmath>
using namespace lfx;
int main(int argc, char** argv) {
  Geo::load(dataPath("world.json")); Depth::load(dataPath("depth")); Env::init();
  for (size_t pi = 0; pi < Geo::ports.size(); pi++) {
    if (argc > 1 && Geo::ports[pi].name.find(argv[1]) == std::string::npos) continue;
    Geo::regionFor((int)pi); const Port& p = Geo::ports[pi];
    if (argc > 5) {
      double brg = std::atof(argv[2]) * D2R, dx = std::sin(brg), dz = -std::cos(brg);
      for (double t = std::atof(argv[3]); t <= std::atof(argv[4]); t += std::atof(argv[5])) { double x = p.lx + dx * t, z = p.lz + dz * t; auto e = Geo::elevation(x, z); double g = NAN; TW::ground(x, z, g); printf("%6.0f: h %7.1f sd %6.0f dem %7.1f\n", t, e.h, e.sd, g); }
      continue;
    }
    double worst = 0, top = 0, wx = 0, wz = 0; long water = 0, wrong = 0, land = 0, dem = 0;
    for (double z = p.lz - 5000; z <= p.lz + 5000; z += 40) for (double x = p.lx - 5000; x <= p.lx + 5000; x += 40) {
      auto a = Geo::elevation(x, z), b = Geo::elevation(x + 40, z); double g;
      if (a.h > 0 && b.h > 0 && std::fabs(a.h - b.h) / 40 > worst) { worst = std::fabs(a.h - b.h) / 40; wx = x - p.lx; wz = z - p.lz; }
      if (a.h > 0) { land++; top = std::max(top, a.h); if (TW::ground(x, z, g)) dem++; }
      else if (a.sd > 150) { water++; if (TW::ground(x, z, g) && g > 15) wrong++; }
    }
    printf("%-42s top %4.0f m  steepest %.2f (%+.0f E %+.0f S)  land with DEM %3.0f%%  water on high ground %4.1f%%\n", p.name.substr(0, 42).c_str(), top, worst, wx, wz, land ? 100.0 * dem / land : 0, water ? 100.0 * wrong / water : 0);
  }
  return 0;
}

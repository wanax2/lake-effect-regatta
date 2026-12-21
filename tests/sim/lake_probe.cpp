// Check of a venue on a lake added by tools/add_lake.py: lake_probe <part of the port name> [bearing of the transect]
// prints the launch point, a transect of depth / ground height through it, the deepest water found and the wind shelter.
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
  const char* want = argc > 1 ? argv[1] : "Messalonskee"; int port = -1;
  for (size_t i = 0; i < Geo::ports.size(); i++) if (Geo::ports[i].name.find(want) != std::string::npos) port = (int)i;
  if (port < 0) { printf("no port matching %s\n", want); return 1; }
  Geo::regionFor(port); const Port& p = Geo::ports[port];
  auto d = Geo::depthAt(p.lx, p.lz); auto sdv = Geo::signedDist(p.lx, p.lz);
  printf("port %d %s | lake '%s' | launch depth %.1f m, %.0f m from shore, source: %s\n", port, p.name.c_str(), Geo::lakes[sdv.lake].name.c_str(), d.depth, sdv.sd, Geo::srcName(d.src));
  double brg = (argc > 2 ? std::atof(argv[2]) : 120) * D2R, dx = std::sin(brg), dz = -std::cos(brg);
  for (double t = -2400; t <= 2400; t += 200) { double x = p.lx + dx * t, z = p.lz + dz * t; auto e = Geo::elevation(x, z); printf("  %+5.0f m: h %7.1f sd %7.0f %s\n", t, e.h, e.sd, e.structure ? "structure" : ""); }
  double best = 0, bx = 0, bz = 0; long water = 0, cells = 0; double sum = 0;
  for (double z = p.lz - 9000; z <= p.lz + 9000; z += 50) for (double x = p.lx - 6000; x <= p.lx + 6000; x += 50) {
    auto s = Geo::signedDist(x, z); cells++; if (s.sd <= 0 || Geo::lakes[s.lake].name != Geo::lakes[sdv.lake].name) continue;
    double dd = Geo::depthAt(x, z).depth; if (dd <= 0) continue; water++; sum += dd; if (dd > best) { best = dd; bx = x; bz = z; }
  }
  double la, lo; Geo::toLL(bx, bz, la, lo);
  printf("lake within 9 km: %.1f km2 of water, mean depth %.1f m, deepest %.1f m at %.4f %.4f\n", water * 2500.0 / 1e6, water ? sum / water : 0, best, la, lo);
  bool dem = false; double sf = TW::surfaceAt(p.lx + 1500, p.lz, &dem);
  printf("terrain: surface 1.5 km east of the launch %.0f m above the water (%s)\n", sf, dem ? "from the DEM" : "no DEM");
  for (int k = 0; k < 8; k++) { auto w = TW::at(p.lx, p.lz, k * 45.0, 0); printf("  wind from %3d: speed x%.2f, turned %+.0f deg, fetch %.0f m\n", k * 45, w.spd, w.ddir, std::min(w.fetch, 99999.0)); }
  return 0;
}

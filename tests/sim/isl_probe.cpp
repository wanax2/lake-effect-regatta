#include "../src/geo.h"
#include "../src/common.h"
#include "../src/depth.h"
#include <cstdio>
#include <cstdlib>
using namespace lfx;
int main(int argc, char** argv) {
  Geo::load(dataPath("world.json")); Depth::load(dataPath("depth"));
  double x0 = atof(argv[1]), z0 = atof(argv[2]), st = argc > 3 ? atof(argv[3]) : 100;
  for (int j = -6; j <= 6; j++) { for (int i = -10; i <= 10; i++) {
    double x = x0 + i * st, z = z0 + j * st, h; bool land, known; int src;
    bool s = Depth::surveyed(x, z, "Lake Ontario", h, land, known, src); Elev e = Geo::elevation(x, z);
    printf("%s", !s ? "?" : land ? "#" : h > -0.05 ? "0" : h > -1 ? "1" : h > -3 ? "2" : "~"); (void)e; }
    printf("\n"); }
  double la, lo; Geo::toLL(x0 - 10 * st, z0 - 6 * st, la, lo); printf("NW %.4f %.4f\n", la, lo); Geo::toLL(x0 + 10 * st, z0 + 6 * st, la, lo); printf("SE %.4f %.4f\n", la, lo);
  V2 p = Geo::toXZ(43.6205, -79.3780); printf("islands at %.0f %.0f depth %.2f src %d\n", p.x, p.z, Geo::depthAt(p.x, p.z).depth, Geo::depthAt(p.x, p.z).src);
}
// (corners)

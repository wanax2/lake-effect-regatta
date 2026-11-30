// Depth along rays from a point.  depth_ray x z hdg1 [hdg2 ...]
#include "../src/geo.h"
#include "../src/common.h"
#include "../src/depth.h"
#include <cstdio>
#include <cstdlib>
#include <cmath>
using namespace lfx;
int main(int argc, char** argv) {
  Geo::load(dataPath("world.json")); Depth::load(dataPath("depth"));
  double x = atof(argv[1]), z = atof(argv[2]);
  for (int a = 3; a < argc; a++) { double h = atof(argv[a]) * 3.14159265 / 180; printf("hdg %s:", argv[a]); for (double r = 0; r <= 300; r += 20) printf(" %.1f", Geo::depthAt(x + sin(h) * r, z - cos(h) * r).depth); printf("\n"); }
}

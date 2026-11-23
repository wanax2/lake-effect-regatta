// Whole-world regions: projection round trips and distances, shoreline sign, depths at every world port.
#include "../src/geo.h"
#include "../src/depth.h"
#include <chrono>
#include <cstdio>
#include <cstring>
using namespace lfx;
static double gc(double la1, double lo1, double la2, double lo2) {
  double a = std::sin((la2 - la1) * D2R / 2), b = std::sin((lo2 - lo1) * D2R / 2);
  return 2 * 6371008.8 * std::asin(std::sqrt(a * a + std::cos(la1 * D2R) * std::cos(la2 * D2R) * b * b));
}
int main(int argc, char** argv) {
  Geo::load(dataPath("world.json")); Depth::load(dataPath("depth"));
  int bad = 0;
  if (!Geo::worldLoaded()) { printf("world pack missing\n"); return 1; }
  for (size_t i = 0; i < Geo::ports.size(); i++) {
    const Port& p0 = Geo::ports[i]; if (!p0.world) continue;
    if (argc > 1 && !std::strstr(p0.name.c_str(), argv[1])) continue;
    auto t0 = std::chrono::steady_clock::now();
    Geo::regionFor((int)i);
    double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
    const Port& p = Geo::ports[i];
    DepthInfo d = Geo::depthAt(p.lx, p.lz), dc = Geo::depthAt(p.x, p.z);
    double la, lo; Geo::toLL(p.lx, p.lz, la, lo);
    printf("%-38s build %6.0f ms  launch depth %6.1f sd %6.0f lake %-18s | club depth %6.1f | rt %.6f %.6f\n", p.name.c_str(), ms, d.depth, d.sd, Geo::lakes[d.lake].name.c_str(), dc.depth, la - p.llat, lo - p.llon);
    if (d.depth < 2) bad++;
  }
  // projection accuracy for a long race region
  {
    std::vector<std::pair<double, double>> pts = {{41.47, -71.33}, {32.37, -64.64}};
    int np = -1; for (size_t i = 0; i < Geo::ports.size(); i++) if (Geo::ports[i].name.find("Harbour Court") != std::string::npos) np = (int)i;
    Geo::regionFor(np, &pts, "Atlantic Ocean");
    V2 a = Geo::toXZ(41.47, -71.33), b = Geo::toXZ(32.37, -64.64);
    double dm = std::hypot(a.x - b.x, a.z - b.z), dt = gc(41.47, -71.33, 32.37, -64.64);
    printf("Newport-Bermuda: map %.1f km, true %.1f km, error %.3f%%\n", dm / 1000, dt / 1000, 100 * (dm - dt) / dt);
    if (std::fabs(dm - dt) / dt > 0.005) bad++;
    // a few known depths: open Atlantic should be deep, Gulf Stream area ~ 4000 m, Bermuda platform shallow-ish
    double ll[][2] = {{36.5, -68.0}, {39.0, -70.5}, {40.6, -71.5}, {32.45, -64.75}, {41.40, -71.40}};
    for (auto& q : ll) { V2 x = Geo::toXZ(q[0], q[1]); DepthInfo e = Geo::depthAt(x.x, x.z); printf("  depth at %.2f,%.2f = %.0f m (%s)\n", q[0], q[1], e.depth, Geo::srcName(e.src)); }
  }
  {  // cost of a chart-style depth sweep around Newport
    int np = -1; for (size_t i = 0; i < Geo::ports.size(); i++) if (Geo::ports[i].name.find("Harbour Court") != std::string::npos) np = (int)i;
    Geo::regionFor(np); const Port& p = Geo::ports[np];
    auto t0 = std::chrono::steady_clock::now(); double acc = 0; int n = 400;
    for (int j = 0; j < n; j++) for (int i = 0; i < n; i++) acc += Geo::depthAt(p.lx - 6000 + i * 30, p.lz - 6000 + j * 30).depth;
    double us = std::chrono::duration<double, std::micro>(std::chrono::steady_clock::now() - t0).count() / (n * n);
    printf("depthAt near Newport: %.2f us per call (%.0f)\n", us, acc / n / n);
  }
  printf("%s\n", bad ? "FAIL" : "OK");
  return bad ? 1 : 0;
}

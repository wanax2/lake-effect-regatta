// Weather test: lake breeze through an afternoon and a cold front passage at a shore point.
#include "../src/geo.h"
#include "../src/env.h"
#include <cstdio>
using namespace lfx;
static void line(double x, double z, double t) {
  auto w = Env::windAt(x, z, t); auto m = Env::meanWindAt(x, z, t); auto s = Env::skyAt(t);
  printf("  %05.2fh  mean %4.1f kn %03.0f  local %4.1f kn %03.0f  breeze %.2f  frontETA %7.0fs squall %.2f  sun %5.1f/%03.0f amb %.2f%s\n",
         Env::clockHours(t), m.tws / KN, m.twd, w.tws / KN, w.twd, Env::seaBreezeStrength(t), Env::frontETA(x, z, t), Env::squallAt(x, z, t), s.sunElev, s.sunAz, s.ambient, s.night ? " NIGHT" : "");
}
int main() {
  Geo::load(dataPath("world.json")); Env::init();
  // 2 km off Rochester (south shore of Lake Ontario): gradient SW 8 kn, offshore-ish
  V2 p = Geo::toXZ(43.29, -77.60);
  printf("shore point sd=%.0f m\n", Geo::coarseSD(p.x, p.z));
  Env::S.tws = 8 * KN; Env::S.twd = 200; Env::S.tod = 9; Env::S.dayOfYear = Env::dayOfYear("summer"); Env::S.seaBreeze = true;
  printf("Summer day, gradient 8 kn from 200 (lake breeze on):\n");
  for (double t = 0; t <= 13 * 3600; t += 3600) line(p.x, p.z, t);
  printf("Autumn, same gradient:\n"); Env::S.dayOfYear = Env::dayOfYear("autumn");
  for (double t = 5 * 3600; t <= 8 * 3600; t += 3600) line(p.x, p.z, t);
  printf("Offshore point 15 km out, summer 15:00:\n"); Env::S.dayOfYear = 196;
  V2 q = Geo::toXZ(43.43, -77.60); line(q.x, q.z, 6 * 3600);
  printf("Cold front from 300, arriving in 30 min, gradient 12 kn from 220:\n");
  Env::S.seaBreeze = false; Env::S.tws = 12 * KN; Env::S.twd = 220; Env::S.tod = 15;
  Env::scheduleFront(0, 1800, p.x, p.z, 300);
  for (double t = 0; t <= 3600; t += 300) line(p.x, p.z, t);
  printf("Sun through an evening (summer):\n"); Env::S.front = false; Env::S.tod = 18;
  for (double t = 0; t <= 4 * 3600; t += 1800) line(p.x, p.z, t);
}

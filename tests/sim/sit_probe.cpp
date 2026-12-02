// The rules situations with an AI at the player's helm (and with the player sailing straight on): sit_probe [boat]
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
  const char* boat = argc > 1 ? argv[1] : "j70";
  for (const char* id : {"port", "stbd", "windward", "leeward", "astern", "portlay", "markin", "markout"}) for (int straight = 0; straight < 2; straight++) {
    SimConfig c; c.port = argc > 2 ? atoi(argv[2]) : 11; c.boat = boat; c.fleet = 1; c.tws = 10; c.twd = 200; c.climate = false; c.laps = 2; c.mode = "buoy"; c.gustiness = 0.2; c.situation = id; c.protests = false; c.seaBreeze = false;
    Sim s(c); Boat& me = *s.player; Boat& ot = *s.boats[1]; me.ai = new AIController(&me, &s, 1.0);
    if (straight) { me.ai->script.on = true; me.ai->script.avoid = false; me.ai->script.until = 90; me.ai->script.twa = std::fabs(me.twa()) * R2D > 90 ? 165 : 0; me.ai->playShifts = false; }
    double d0 = std::hypot(me.x - ot.x, me.z - ot.z), dmin = 1e9, tmin = 0;
    printf("%-9s %s  legs %d  start: me twa %4.0f u %.1f | other twa %4.0f u %.1f | apart %.0f m\n", id, straight ? "straight" : "ai      ", (int)s.course->legs.size(), me.twa() * R2D, me.u, ot.twa() * R2D, ot.u, d0);
    while (s.t < 75) {
      s.step(1.0 / 30, [](Boat& b, double d) { b.ai->update(d); });
      double d = std::hypot(me.x - ot.x, me.z - ot.z); if (d < dmin) { dmin = d; tmin = s.t; }
    }
    printf("          closest %.1f m at %.0f s; contacts %d; me pen '%s' leg %d u %.1f; other pen '%s' leg %d dodge %.0f (%s)\n", dmin, tmin, s.stats.contacts, me.race.penaltyRule.c_str(), me.race.leg, me.u, ot.race.penaltyRule.c_str(), ot.race.leg, ot.ai->script.dodge, ot.ai->reason.c_str());
  }
}

// How well one AI boat alone plays each set shift pattern: shift_probe [boat] [seeds]
// (time to finish a one-lap windward-leeward with shift play on and off, and the tacks/gybes it took)
#include "../src/geo.h"
#include "../src/depth.h"
#include "../src/env.h"
#include "../src/race.h"
#include "../src/common.h"
#include <cstdio>
#include <cstdlib>
#include <cstring>
using namespace lfx;
int main(int argc, char** argv) {
  Geo::load(dataPath("world.json")); Depth::load(dataPath("depth")); Env::init(); loadPolars(dataPath("polars.json")); loadBoats(dataPath("boats.json"));
  const char* boat = argc > 1 ? argv[1] : "j70"; int seeds = argc > 2 ? atoi(argv[2]) : 4; bool verbose = getenv("LFX_V");
  for (int p = getenv("LFX_P") ? atoi(getenv("LFX_P")) : 0; p <= (getenv("LFX_P") ? atoi(getenv("LFX_P")) : 5); p++) {
    double tot[2] = {0, 0}; int tk[2] = {0, 0}, n = 0;
    for (int seed = 0; seed < seeds; seed++) {
      double el[2];
      for (int on = 0; on < 2; on++) {
        SimConfig c; c.port = 11; c.boat = boat; c.fleet = 0; c.windPattern = p; c.tws = 10; c.twd = 200 + seed * 37; c.seqLen = 60; c.climate = false; c.laps = 1; c.mode = "buoy"; c.gustiness = 0.3; frandSeed(100 + seed);
        Sim s(c); s.player->ai = new AIController(s.player, &s, 0.95); s.player->ai->playShifts = on;
        int tacks = 0; bool was = false; std::string last;
        while (s.raceClock() < 3600 && !s.player->race.finished) {
          s.step(1.0 / 30, [](Boat& b, double d) { b.ai->update(d); });
          bool m = s.player->tacking; if (m && !was && s.player->race.started) { tacks++; if (verbose) printf("   p%d on%d rc %5.0f leg %d %s\n", p, on, s.raceClock(), s.player->race.leg, s.player->ai->reason.c_str()); } was = m;
        }
        el[on] = s.player->race.finished ? s.player->race.finishT - s.player->race.startT : 3600; tk[on] += tacks;
      }
      tot[0] += el[0]; tot[1] += el[1]; n++;
      if (verbose) printf("  pattern %d seed %d: off %.0f s  on %.0f s\n", p, seed, el[0], el[1]);
    }
    printf("pattern %d: laylines only %.0f s (%d turns)   playing shifts %.0f s (%d turns)   gain %.1f%%\n", p, tot[0] / n, tk[0], tot[1] / n, tk[1], 100 * (tot[0] - tot[1]) / tot[0]);
  }
}

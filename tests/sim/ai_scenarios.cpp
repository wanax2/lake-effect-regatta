// Two-boat (and small group) encounter scenarios for the AI rules/avoidance logic.
#include "../src/geo.h"
#include "../src/depth.h"
#include "../src/env.h"
#include "../src/race.h"
#include <cstdio>
#include <cstring>
using namespace lfx;

static double g_tws = 12; static int g_contacts = 0, g_pen = 0, g_runs = 0, g_mt = 0, g_stuck = 0;
struct Placement { double along, across, twa, u; };  // relative to the windward mark approach: along = metres below the mark, across = metres right of the axis

static void run1(const char* name, const char* boat, double tws, std::vector<Placement> pl, int leg = 0, double secs = 90) {
  SimConfig cfg; cfg.port = 2; cfg.boat = boat; cfg.fleet = (int)pl.size() - 1; cfg.tws = tws; cfg.twd = 200; cfg.laps = 2; cfg.mode = "buoy"; cfg.seqLen = 60; cfg.gustiness = 0; cfg.shiftiness = 0; cfg.skill = 1;
  Sim sim(cfg);
  sim.player->ai = new AIController(sim.player, &sim, 1.0);
  // fast-forward the clock to after the start and place the boats
  sim.t = sim.gunT + 30;
  const Mark& W = sim.course->marks[0]; V2 up = upVec(cfg.twd), rt = rightOf(up);
  V2 ref = leg == 0 ? V2{W.x, W.z} - up * 0.0 : V2{sim.course->marks[1].x, sim.course->marks[1].z};
  for (size_t i = 0; i < pl.size(); i++) {
    Boat& b = *sim.boats[i]; auto& p = pl[i];
    V2 pos = leg == 0 ? ref - up * p.along + rt * p.across : ref + up * p.along + rt * p.across;
    b.x = pos.x; b.z = pos.z; b.psi = wrapPi(cfg.twd * D2R - p.twa * D2R); b.u = p.u; b.v = 0; b.r = 0;
    b.race.started = true; b.race.leg = leg; b.race.ocsChecked = true; b.race.lastPos = {b.x, b.z};
    b.mainSheet = 0.3; b.jibSheet = 0.3;
  }
  double minGap = 1e9; double dt = 1.0 / 30;
  for (double t = 0; t < secs; t += dt) {
    sim.step(dt, [](Boat& b, double d) { b.ai->update(d); });
    for (size_t i = 0; i < sim.boats.size(); i++) for (size_t j = i + 1; j < sim.boats.size(); j++) {
      Boat &A = *sim.boats[i], &B = *sim.boats[j];
      minGap = std::min(minGap, std::hypot(A.x - B.x, A.z - B.z));
    }
    if (std::getenv("LFX_SC") && std::fmod(t, 2.0) < dt) {
      printf("   t%5.1f", t); for (auto& b : sim.boats) { const Mark& W0 = sim.course->marks[b->race.leg % 2 == 0 ? 0 : 1]; V2 rel{b->x - W0.x, b->z - W0.z}; printf(" | %d %-6s u%4.1f twa%5.0f pen%.0f up%5.1f rt%5.1f want%4.0f hdg%4.0f sw%4.0f", b->id, b->ai->mode.c_str(), b->u, b->twa() * R2D, b->race.penalty, dot(rel, up), dot(rel, rt), std::fmod(b->ai->wantHdg * R2D + 720, 360), b->hdgDeg(), b->race.sweep * R2D); } printf("\n");
    }
  }
  if (pl.size() == 1 || std::getenv("LFX_RND")) printf("     %s: leg %d -> %d  markTouches %d  sweep %.0f\n", name, leg, sim.player->race.leg, sim.stats.markTouches, sim.player->race.sweep * R2D);
  g_mt += sim.stats.markTouches; if (sim.player->race.leg == leg) g_stuck++;
  std::string rules; for (auto& r : sim.stats.rules) rules += r.first + ":" + std::to_string(r.second) + " ";
  if (std::getenv("LFX_SC") || sim.stats.contacts) printf("   %-34s %-8s contacts %d penalties %d minDist %.1f  %s\n", name, boat, sim.stats.contacts, sim.stats.penalties, minGap, rules.c_str());
  g_contacts += sim.stats.contacts; g_pen += sim.stats.penalties; g_runs++;
}
static void run(const char* name, const char* boat, double tws, std::vector<Placement> pl, int leg = 0, double secs = 90) {
  int c0 = g_contacts, p0 = g_pen; int reps = std::getenv("LFX_REPS") ? std::atoi(std::getenv("LFX_REPS")) : 6;
  for (int i = 0; i < reps; i++) run1(name, boat, tws, pl, leg, secs);
  printf("%-34s %-8s contacts %d penalties %d over %d runs\n", name, boat, g_contacts - c0, g_pen - p0, reps);
}

int main(int argc, char** argv) {
  Geo::load(dataPath("world.json")); Depth::load(dataPath("depth")); Env::init(); loadPolars(dataPath("polars.json")); loadBoats(dataPath("boats.json"));
  const char* only = argc > 1 ? argv[1] : nullptr; if (std::getenv("LFX_TWS")) g_tws = std::atof(std::getenv("LFX_TWS"));
  if (argc > 5) { double L = boatSpec(argv[1]).loa; Polar p = polar(argv[1], 12); double v = polarSpeed(argv[1], 12, p.up) * KN; run("custom", argv[1], 12, {{L * std::atof(argv[3]), L * std::atof(argv[2]), std::atof(argv[4]), v}}, std::atoi(argv[5]), 90); return 0; }
  for (const char* boat : {"j70", "ilca7", "j105", "hobie16", "sunfish", "j24"}) {
    if (only && std::strcmp(only, boat)) continue;
    double L = boatSpec(boat).loa; Polar p = polar(boat, 12); double v = polarSpeed(boat, 12, p.up) * KN;
    if (!std::getenv("LFX_NOROUND")) {
      for (double ac : {-6.0, -3.0, 0.0, 2.0, 4.0, 8.0}) for (double al : {3.0, 6.0, 12.0}) {
        char nm[64]; std::snprintf(nm, 64, "W approach across %.0fL below %.0fL stb", ac, al); run(nm, boat, g_tws, {{L * al, L * ac, p.up, v}}, 0, 150);
        std::snprintf(nm, 64, "W approach across %.0fL below %.0fL port", ac, al); run(nm, boat, g_tws, {{L * al, L * ac, -p.up, v}}, 0, 150);
      }
      for (double ac : {-6.0, 0.0, 6.0}) for (double al : {4.0, 10.0}) for (double tw : {150.0, -150.0}) {
        char nm[64]; std::snprintf(nm, 64, "L approach across %.0fL above %.0fL twa %.0f", ac, al, tw); run(nm, boat, g_tws, {{L * al, L * ac, tw, v * 1.2}}, 1, 150);
      }
    }
    // port/starboard crossing on a beat: both boats reach the crossing point at the same time
    double tc = 25, dist = v * tc;  // metres each boat sails to the crossing point
    double a = p.up * D2R;
    // crossing point X at along=600; starboard boat comes from the right-lower side, port boat from left-lower
    run("port/starboard crossing", boat, 12, {{600 + dist * std::cos(a), dist * std::sin(a), p.up, v}, {600 + dist * std::cos(a), -dist * std::sin(a), -p.up, v}});
    run("port/starboard, port slightly ahead", boat, 12, {{600 + dist * std::cos(a), dist * std::sin(a), p.up, v}, {600 + (dist - L) * std::cos(a), -(dist - L) * std::sin(a), -p.up, v}});
    run("same tack, overlapped to windward", boat, 12, {{600, 0, p.up, v}, {600 + L * 0.3, -L * 1.2, p.up, v * 1.05}});
    run("same tack, overtaking from astern", boat, 12, {{600, 0, p.up, v * 0.85}, {600 + L * 2.2, L * 0.2, p.up, v * 1.1}});
    run("three-boat windward mark arrival", boat, 12, {{L * 7, L * 2, p.up, v}, {L * 9, L * 3.6, p.up, v}, {L * 8, -L * 3, -p.up, v}}, 0, 70);
    run("downwind gybe crossing", boat, 12, {{400, L * 6, -150, v * 1.2}, {400, -L * 6, 150, v * 1.2}}, 1, 60);
  }
  printf("TOTAL contacts %d penalties %d markTouches %d stuck %d in %d runs\n", g_contacts, g_pen, g_mt, g_stuck, g_runs);
}

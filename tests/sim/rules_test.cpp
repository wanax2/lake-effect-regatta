// Racing-format tests: course types, start flags and recalls, protests and the hearing, course changes and
// shortening, match racing and team racing. Every boat (player included) is sailed by the AI.
#include "../src/geo.h"
#include "../src/depth.h"
#include "../src/env.h"
#include "../src/race.h"
#include <cstdio>
#include <cstring>
#include <functional>
using namespace lfx;

static int fails = 0;
static void check(bool ok, const char* what) { printf("  %-62s %s\n", what, ok ? "ok" : "FAIL"); if (!ok) fails++; }

// run a race to the end; hook(sim) is called every step (for test interventions)
static void runRace(Sim& sim, double maxT, const std::function<void(Sim&)>& hook = nullptr) {
  if (!sim.player->ai) sim.player->ai = new AIController(sim.player, &sim, 1.0);
  double dt = 1.0 / 20;
  while (sim.raceClock() < maxT) {
    sim.step(dt, [](Boat& b, double d) { b.ai->update(d); });
    for (auto& b : sim.boats) if (b->capsized && b->capsizeT > 4) b->righting();
    if (hook) hook(sim);
    bool all = true; for (auto& b : sim.boats) if (!b->race.finished && !sim.X(*b).excluded) all = false;
    if (all) break;
  }
}
static int finished(Sim& s) { int n = 0; for (auto& b : s.boats) n += b->race.finished; return n; }
static int done(Sim& s) { int n = 0; for (auto& b : s.boats) n += b->race.finished || s.X(*b).excluded; return n; }
static SimConfig base(int port, const char* boat, int fleet, double tws) {
  SimConfig c; c.port = port; c.boat = boat; c.fleet = fleet; c.tws = tws; c.twd = 220; c.mode = "buoy"; c.laps = 2; c.courseScale = 0.8; c.seqLen = 180; c.skill = 0.9; return c;
}

int main(int argc, char** argv) {
  Geo::load(dataPath("world.json")); Depth::load(dataPath("depth")); Env::init(); loadPolars(dataPath("polars.json")); loadBoats(dataPath("boats.json"));
  const char* only = argc > 1 ? argv[1] : nullptr;
  auto want = [&](const char* k) { return !only || std::strcmp(only, k) == 0; };

  if (want("courses")) {
    printf("Course types\n");
    for (const char* k : {"wl", "wlo", "wlg", "wlog", "tri", "trap_o", "trap_i"}) {
      SimConfig c = base(3, "j70", 6, 12); c.courseType = k; c.gustiness = 0.4;
      Sim s(c); runRace(s, 4000);
      char buf[120]; std::snprintf(buf, 120, "%-7s built as %-7s %2zu legs, finished %d/%zu in %s", k, s.course->kind.c_str(), s.course->legs.size(), finished(s), s.boats.size(), fmtTime(s.raceClock()).c_str());
      check(s.course->kind == k && done(s) == (int)s.boats.size(), buf);
    }
  }
  if (want("flags")) {
    printf("Start flags\n");
    for (const char* f : {"I", "Z", "U", "black"}) {
      SimConfig c = base(2, "ilca7", 9, 11); c.startFlag = f; c.laps = 1;
      Sim s(c); bool seen = false;
      runRace(s, 3000, [&](Sim& q) { for (auto& fl : q.cbFlags) if (fl == f) seen = true; });
      int zfp = 0, ufd = 0, ret = 0; for (auto& b : s.boats) { zfp += s.X(*b).zfp; ufd += s.X(*b).code == "UFD" || s.X(*b).code == "BFD"; ret += s.X(*b).mustRoundEnd; }
      auto rows = s.scores();
      char buf[140]; std::snprintf(buf, 140, "%-5s flag flown %d, ZFP %d, UFD/BFD %d, done %d/%zu, scored %zu", f, seen, zfp, ufd, done(s), s.boats.size(), rows.size());
      check(seen && done(s) == (int)s.boats.size() && rows.size() == s.boats.size() && ret == 0, buf);
    }
  }
  if (want("recall")) {
    printf("General recall\n");
    SimConfig c = base(2, "ilca7", 9, 11); c.laps = 1; Sim s(c); bool pushed = false; int fs = 0;
    runRace(s, 3500, [&](Sim& q) {
      if (!pushed && q.raceClock() > -0.4 && q.raceClock() < 0) {   // the whole fleet is pushed over the line just before the gun
        pushed = true; for (auto& b : q.boats) { double push = std::max(12.0, -q.lineSide(*b) + 6); b->x += q.course->start.up.x * push; b->z += q.course->start.up.z * push; }
      }
      for (auto& fl : q.cbFlags) if (fl == "FS") fs++;
    });
    char buf[140]; std::snprintf(buf, 140, "recalls %d, First Substitute seen %d, restart flag %s, done %d/%zu", s.generalRecalls, fs > 0, s.startFlag.c_str(), done(s), s.boats.size());
    check(s.generalRecalls == 1 && fs > 0 && s.startFlag == "I" && done(s) == (int)s.boats.size(), buf);
  }
  if (want("protest")) {
    printf("Protests and the hearing\n");
    SimConfig c = base(3, "j24", 5, 12); c.laps = 1; Sim s(c); bool made = false;
    runRace(s, 3500, [&](Sim& q) {
      if (!made && q.raceClock() > 200) {   // an unpenalised incident, protested by the other boat
        made = true; Incident in; in.t = q.t; in.rc = q.raceClock(); in.fouler = 3; in.other = 4; in.rule = "Rule 10 - port/starboard"; in.protested = true; in.protestor = 4; q.incidents.push_back(in);
        Incident in2 = in; in2.fouler = 2; in2.other = 1; in2.protestor = 1; in2.penaltyTaken = true; q.incidents.push_back(in2);
      }
    });
    auto rows = s.scores(); std::string c3, d2; for (auto& r : rows) if (r.b->id == 3) c3 = r.code;
    for (auto& in : s.incidents) if (in.fouler == 2 && in.protestor == 1 && in.rule == "Rule 10 - port/starboard") d2 = in.decision;
    char buf[160]; std::snprintf(buf, 160, "hearing held %d: boat 3 scored '%s'; boat 2's took-penalty case: '%s'", s.heardAll, c3.c_str(), d2.c_str());
    check(s.heardAll && c3 == "DSQ" && d2.rfind("Penalty taken", 0) == 0, buf);
    // the player protests an incident against them
    SimConfig c2c = base(3, "j24", 3, 12); c2c.laps = 1; Sim s2(c2c);
    Incident in; in.t = s2.t; in.fouler = 1; in.other = 0; in.rule = "Rule 11 - windward boat"; s2.incidents.push_back(in);
    bool pr = s2.playerProtest();
    check(pr && s2.incidents.back().protested && s2.incidents.back().protestor == 0, "player protest is lodged");
    // scoring penalty (RRS 44.3)
    SimConfig c3c = base(3, "j24", 4, 12); c3c.laps = 1; c3c.penaltyKind = "scp"; Sim s3(c3c);
    runRace(s3, 3500, [&](Sim& q) {   // take a scoring penalty once, and for any later foul of ours too (else a protest disqualifies us)
      bool owed = q.raceClock() > 100 && q.X(*q.player).scp == 0;
      for (auto& in : q.incidents) if (in.fouler == q.player->id && !in.penaltyTaken && !in.heard) owed = true;
      if (owed) q.playerTakePenalty(); });
    auto r3 = s3.scores(); double pts = 0; std::string code; for (auto& r : r3) if (r.b->isPlayer) { pts = r.points; code = r.code; }
    if (std::getenv("LFX_RT")) for (auto& in : s3.incidents) printf("    incident fouler %d other %d rule %s protested %d pen %d decision %s\n", in.fouler, in.other, in.rule.c_str(), in.protested, in.penaltyTaken, in.decision.c_str());
    char b3[120]; std::snprintf(b3, 120, "scoring penalty: player code '%s', points %.0f", code.c_str(), pts);
    check(code == "SCP" || (s3.player->race.finished == false), b3);
  }
  if (want("committee")) {
    printf("Race committee\n");
    SimConfig c = base(3, "j70", 5, 12); c.laps = 3; Sim s(c); s.course->estTime = 200;   // pretend the race is going very slowly: shorten
    runRace(s, 5000);
    char buf[140]; std::snprintf(buf, 140, "shortened %d, legs now %zu, done %d/%zu", s.course->shortened, s.course->legs.size(), done(s), s.boats.size());
    check(s.course->shortened && done(s) == (int)s.boats.size(), buf);
    SimConfig c2 = base(3, "j70", 5, 12); c2.laps = 3; c2.front = true; Sim s2(c2);
    runRace(s2, 6000);
    char b2[140]; std::snprintf(b2, 140, "course changes after a front: %d, done %d/%zu", s2.course->changes, done(s2), s2.boats.size());
    check(done(s2) == (int)s2.boats.size(), b2);
  }
  if (want("match")) {
    printf("Match racing\n");
    for (int k = 0; k < 3; k++) {
      SimConfig c = base(3, "j70", 1, 11 + k * 3); c.mode = "match"; c.courseType = k == 1 ? "wlg" : "wl"; c.skill = 1;
      Sim s(c); int entered = 0;
      runRace(s, 4000, [&](Sim& q) { entered = 0; for (auto& b : q.boats) entered += q.X(*b).entered; });
      auto rows = s.scores();
      char buf[160]; std::snprintf(buf, 160, "match %d (%s, %.0f kn): entered %d/2, finished %d/2, penalties %d - %s", k + 1, c.courseType.c_str(), c.tws, entered, finished(s), s.stats.penalties, s.teamResult.c_str());
      check(s.umpired && entered == 2 && finished(s) == 2, buf);
    }
  }
  if (want("team")) {
    printf("Team racing\n");
    for (int n : {2, 3}) for (const char* k : {"dig_n", "dig_s"}) {
      SimConfig c = base(3, "j70", 0, 12); c.mode = "team"; c.teamSize = n; c.courseType = k; c.laps = 1;
      Sim s(c); runRace(s, 4000);
      int t0 = 0, t1 = 0; for (auto& b : s.boats) (s.X(*b).team == 0 ? t0 : t1)++;
      auto rows = s.scores();
      char buf[160]; std::snprintf(buf, 160, "%dv%d %s: sides %d/%d, done %d/%zu - %s", n, n, k, t0, t1, done(s), s.boats.size(), s.teamResult.c_str());
      check(t0 == n && t1 == n && done(s) == (int)s.boats.size() && !s.teamResult.empty() && s.course->kind == k, buf);
    }
  }
  printf("%s (%d failures)\n", fails ? "FAIL" : "OK", fails);
  return fails ? 1 : 0;
}

// AI quality harness: runs fleets of AI boats (player included) and scores starts, roundings,
// collisions/rules, and sailing efficiency against the class polars.
//   ai_metrics [filter-boat] [seeds]
#include "../src/geo.h"
#include "../src/depth.h"
#include "../src/env.h"
#include "../src/race.h"
#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <map>
using namespace lfx;

struct BoatTrack {
  std::map<std::string, double> zr; double zUmin = 1e9, zOut = 0;
  int lastLeg = -1; double legT0 = 0; bool wasTacking = false; int tacks = 0, gybes = 0; double ironsT = 0, groundT = 0, zoneT0 = -1, roundT = 0; int rounds = 0, longRounds = 0;
  double beatEff = 0, runEff = 0; int beatN = 0, runN = 0; double upAct = 0, upTgt = 0, dnAct = 0, dnTgt = 0; int caps = 0; bool wasCap = false; int prevTack = 0; double prevTwaAbs = 0;
};

static std::map<int, double> lastIronsDump;
int main(int argc, char** argv) {
  Geo::load(dataPath("world.json")); Depth::load(dataPath("depth")); Env::init(); loadPolars(dataPath("polars.json")); loadBoats(dataPath("boats.json"));
  struct Case { int port; const char* boat; int fleet; double tws; };
  std::vector<Case> cases = {{11, "ilca7", 10, 11}, {11, "ilca7", 10, 17}, {12, "sunfish", 7, 9}, {11, "melges15", 7, 12}, {2, "j70", 9, 12}, {2, "j70", 9, 6},
                             {3, "j105", 7, 14}, {0, "j24", 8, 18}, {14, "hobie16", 6, 13}, {2, "melges24", 7, 10}, {11, "lightning", 7, 9}, {3, "j109", 6, 10},
                             {3, "tp52", 6, 14}, {3, "class40", 5, 16}, {3, "figaro3", 6, 12}, {3, "j121", 6, 12}, {3, "swan48", 5, 12}, {3, "first36", 6, 10}, {3, "farr40", 6, 12}};
  const char* only = argc > 1 && std::strcmp(argv[1], "all") ? argv[1] : nullptr; int seeds = argc > 2 ? std::atoi(argv[2]) : 1;
  double T_contacts = 0, T_pen = 0, T_ocs = 0, T_dnf = 0, T_boats = 0, T_startLate = 0, T_beat = 0, T_run = 0, T_longR = 0, T_rounds = 0, T_irons = 0, T_ground = 0, T_caps = 0, T_mt = 0; int T_beatN = 0, T_runN = 0;
  printf("%-9s tws  n | cont pen  mt ocs dnf | startDelay late | beatEff runEff | roundT long | tacks irons ground caps | rules\n", "boat");
  for (auto& c : cases) {
    if (only && std::strcmp(only, c.boat)) continue;
    int seed0 = std::getenv("LFX_SEED0") ? std::atoi(std::getenv("LFX_SEED0")) : 0;
    for (int seed = seed0; seed < seed0 + seeds; seed++) {
      SimConfig cfg; cfg.port = std::getenv("LFX_PORT") ? std::atoi(std::getenv("LFX_PORT")) : c.port; cfg.boat = c.boat; cfg.fleet = std::getenv("LFX_SOLO") ? 0 : c.fleet; cfg.tws = std::getenv("LFX_TWS") ? std::atof(std::getenv("LFX_TWS")) : c.tws; cfg.twd = 200 + seed * 37; cfg.laps = 2; cfg.courseScale = 0.8; cfg.mode = "buoy";
      cfg.seqLen = boatSpec(c.boat).isDinghy() || boatSpec(c.boat).isCat() ? 120 : 180; cfg.skill = 0.8;
      cfg.aiShifts = !std::getenv("LFX_NOSHIFT");
      Sim sim(cfg);
      sim.player->ai = new AIController(sim.player, &sim, 0.95); sim.player->ai->playShifts = cfg.aiShifts;
      if (std::getenv("LFX_NOSHIFT")) for (auto& bb : sim.boats) bb->ai->playShifts = false;
      std::vector<BoatTrack> tr(sim.boats.size());
      double dt = 1.0 / 30, maxT = 5400; int lastPen = 0;
      struct Snap { double t; int id; double x, z, hdg, u, twa, wantHdg; std::string mode, reason; };
      std::vector<Snap> hist;
      while (sim.raceClock() < maxT) {
        sim.step(dt, [](Boat& b, double d) { b.ai->update(d); });
        if (std::getenv("LFX_PRE") && sim.raceClock() > -125 && sim.raceClock() < 95 && std::fmod(sim.t, 5.0) < dt) {   // the player through the start sequence
          Boat& pb = *sim.player; auto& st = sim.course->start; V2 rtv = rightOf(st.up);
          printf("  pre rc %5.0f up %6.1f rt %6.1f (line half %.0f) u %.2f twa %5.0f hdg %4.0f started %d mode %-8s | %s\n", sim.raceClock(), (pb.x - st.mid.x) * st.up.x + (pb.z - st.mid.z) * st.up.z,
                 (pb.x - st.mid.x) * rtv.x + (pb.z - st.mid.z) * rtv.z, std::hypot(st.cb.x - st.pin.x, st.cb.z - st.pin.z) / 2, pb.u, pb.twa() * R2D, pb.hdgDeg(), (int)pb.race.started, pb.ai->mode.c_str(), pb.ai->reason.c_str());
        }
        if (std::getenv("LFX_TRACE") && sim.raceClock() > 0 && sim.raceClock() < 900 && std::fmod(sim.t, 10.0) < dt) {
          V2 upv = upVec(sim.cfg.twd), rtv = rightOf(upv); const V2 o = sim.course->start.mid; const Mark& wm = sim.course->marks[sim.course->legs[0].mark];
          printf(" rc %4.0f wm(up %.0f rt %.0f):", sim.raceClock(), (wm.x - o.x) * upv.x + (wm.z - o.z) * upv.z, (wm.x - o.x) * rtv.x + (wm.z - o.z) * rtv.z);
          for (auto& bb : sim.boats) if (bb->id < 4) printf(" | %d %s up%4.0f rt%5.0f u%.1f twa%4.0f tws%.1f %.14s", bb->id, bb->race.leg == 0 ? "" : "*", (bb->x - o.x) * upv.x + (bb->z - o.z) * upv.z, (bb->x - o.x) * rtv.x + (bb->z - o.z) * rtv.z, bb->u, bb->twa() * R2D, bb->twsW / KN, bb->ai->reason.c_str());
          printf("\n");
        }
        if (std::getenv("LFX_HIST")) {
          if (std::fmod(sim.t, 1.0) < dt) for (auto& bb : sim.boats) hist.push_back({sim.raceClock(), bb->id, bb->x, bb->z, bb->hdgDeg(), bb->u, bb->twa() * R2D, bb->ai->wantHdg * R2D, bb->ai->mode, bb->ai->reason});
          if (sim.stats.penalties > lastPen && (sim.raceClock() > 0 || std::getenv("LFX_PREF")) && (sim.stats.lastFoulB >= 0 || std::getenv("LFX_MARKS"))) {
            int A = sim.stats.lastFoulA, B = sim.stats.lastFoulB < 0 ? A : sim.stats.lastFoulB; printf("  ---- foul rc %.1f: %d fouled %d (%s)\n", sim.raceClock(), A, B, sim.boats[A]->race.penaltyRule.c_str());
            for (auto& h : hist) if ((h.id == A || h.id == B) && h.t > sim.raceClock() - 10) {
              Boat& o = *sim.boats[h.id == A ? B : A]; (void)o;
              double md = 1e9; const Mark* nm = nullptr; for (auto& m : sim.course->marks) if (std::hypot(m.x - h.x, m.z - h.z) < md) { md = std::hypot(m.x - h.x, m.z - h.z); nm = &m; }
              V2 upv = upVec(sim.cfg.twd), rtv = rightOf(upv); double mup = nm ? (h.x - nm->x) * upv.x + (h.z - nm->z) * upv.z : 0, mrt = nm ? (h.x - nm->x) * rtv.x + (h.z - nm->z) * rtv.z : 0;
              printf("       [%s up %.1f right %.1f]", nm ? nm->id.c_str() : "-", mup, mrt);
              printf("     t%6.1f id%d %-6s hdg%4.0f want%4.0f u%4.1f twa%5.0f pos(%.0f,%.0f) mark %.1f %s\n", h.t, h.id, h.mode.c_str(), h.hdg, std::fmod(h.wantHdg + 720, 360), h.u, h.twa, h.x, h.z, md, h.reason.c_str()); }
          }
          lastPen = sim.stats.penalties; if (hist.size() > 4000) hist.erase(hist.begin(), hist.begin() + 2000);
        }
        if (std::getenv("LFX_PLOT") && sim.raceClock() < 90 && std::fmod(sim.t, 1.0) < dt) { static FILE* pf = std::fopen(std::getenv("LFX_PLOT"), "w"); for (auto& bb : sim.boats) std::fprintf(pf, "%.0f,%d,%.1f,%.1f,%s,%.2f,%d,%.0f\n", sim.raceClock(), bb->id, bb->x, bb->z, bb->ai->mode.c_str(), bb->u, bb->race.started, bb->twa() * R2D); std::fflush(pf);
          if (sim.raceClock() > -1 && sim.raceClock() < 0.05) { auto& st = sim.course->start; std::fprintf(pf, "LINE,%.1f,%.1f,%.1f,%.1f\n", st.pin.x, st.pin.z, st.cb.x, st.cb.z); } }
        if (std::getenv("LFX_PRE")) for (double tt : {-120.0, -90.0, -60.0, -30.0, -10.0, 0.0, 10.0, 40.0, 100.0, 300.0}) if (sim.raceClock() >= tt && sim.raceClock() < tt + dt) {
          printf("  rc %4.0f contacts %d pens %d\n", tt, sim.stats.contacts, sim.stats.penalties);
          for (auto& bb : sim.boats) { auto& st = sim.course->start; V2 rt = rightOf(st.up); double lat = (bb->x - st.mid.x) * rt.x + (bb->z - st.mid.z) * rt.z; printf("    %d %-6s toLine %6.1f lat %6.1f u %4.1f twa %5.0f pen %.0f started %d %s\n", bb->id, bb->ai->mode.c_str(), -sim.lineSide(*bb), lat, bb->u, bb->twa() * R2D, bb->race.penalty, bb->race.started, bb->ai->reason.c_str()); } }
        if (std::getenv("LFX_TRACE") && std::fmod(sim.t, 5.0) < dt) { Boat& b = *sim.player; double ps = polarSpeed(b.spec->id, b.twsW / KN, std::fabs(b.twa() * R2D)); printf("   t %6.0f leg %d %-6s u %5.2f pol %5.2f twa %5.0f tws %4.1f heel %5.1f rud %5.1f awa %4.0f aM %4.1f sh %.2f flat %.2f tw %.2f hike %.2f lee %4.1f wantErr %5.0f\n", sim.raceClock(), b.race.leg, b.ai->mode.c_str(), b.u / KN, ps, b.twa() * R2D, b.twsW / KN, b.phi * R2D, b.rudder * R2D, b.awa * R2D, b.alphaMain, b.mainSheet, b.flat, b.twist, b.hike, b.leeway * R2D, wrapPi(b.ai->wantHdg - b.psi) * R2D); }
        for (size_t i = 0; i < sim.boats.size(); i++) {
          Boat& b = *sim.boats[i]; BoatTrack& k = tr[i]; RaceState& R = b.race;
          if (b.capsized && !k.wasCap) k.caps++; k.wasCap = b.capsized;
          if (R.finished || !R.started) { k.lastLeg = R.leg; k.legT0 = sim.t; continue; }
          if (b.tacking && !k.wasTacking) k.tacks++; k.wasTacking = b.tacking;
          if (b.u < 0.3 && std::fabs(b.awa) < 35 * D2R) k.ironsT += dt;
          if (std::getenv("LFX_IRONS2") && b.u < 0.3 && std::fabs(b.awa) < 35 * D2R && sim.t - k.legT0 > 5 && sim.t > lastIronsDump[b.id] + 40) {
            lastIronsDump[b.id] = sim.t; printf("  ---- irons id %d rc %.0f\n", b.id, sim.raceClock());
            for (auto& h : hist) if (h.id == b.id && h.t > sim.raceClock() - 14) printf("     t%6.1f %-6s hdg%4.0f want%4.0f u%4.1f twa%5.0f %s\n", h.t, h.mode.c_str(), h.hdg, std::fmod(h.wantHdg + 720, 360), h.u, h.twa, h.reason.c_str());
          }
          if (std::getenv("LFX_IRONS") && b.u < 0.3 && std::fabs(b.awa) < 35 * D2R && std::fmod(sim.t, 5.0) < dt) printf("   irons rc %5.0f id %d leg %d u %.2f twa %5.0f awa %5.0f tws %.1f rud %5.1f main %.2f want %4.0f hdg %4.0f mode %s | %s\n", sim.raceClock(), b.id, R.leg, b.u, b.twa() * R2D, b.awa * R2D, b.twsW / KN, b.rudder * R2D, b.mainSheet, std::fmod(b.ai->wantHdg * R2D + 720, 360), b.hdgDeg(), b.ai->mode.c_str(), b.ai->reason.c_str());
          if (b.aground) { if (std::getenv("LFX_GROUND") && std::fmod(k.groundT, 120.0) < dt) { { const Leg& lg = sim.course->legs[std::min(b.race.leg, (int)sim.course->legs.size() - 1)]; const Mark& mm = sim.course->marks[std::max(0, lg.mark)]; printf("   mark %s %s at %.0f,%.0f depth %.1f  twd %.0f\n", lg.type.c_str(), mm.id.c_str(), mm.x, mm.z, Geo::depthAt(mm.x, mm.z).depth, sim.cfg.twd); }
            printf("   aground %s t %.0f leg %d at %.0f,%.0f depth %.1f u %.2f hdg %.0f twa %.0f mode %s | %s\n", b.sailNo.c_str(), sim.t, b.race.leg, b.x, b.z, b.depth, b.u, b.hdgDeg(), b.twa() * R2D, b.ai ? b.ai->mode.c_str() : "-", b.ai ? b.ai->reason.c_str() : ""); } k.groundT += dt; }
          {  // integrated VMG efficiency against the polar at the local wind (beats and runs only, outside the mark zones)
            const Leg& lg = sim.course->legs[std::min(R.leg, (int)sim.course->legs.size() - 1)];
            V2 tg = lg.type == "finish" ? (lg.a + lg.b) * 0.5 : V2{sim.course->marks[lg.mark].x, sim.course->marks[lg.mark].z};
            double dm = std::hypot(tg.x - b.x, tg.z - b.z);
            if (dm > b.spec->loa * 6 + 20) {
              V2 up = upVec(b.twdW); double rel = std::fabs(std::fmod(std::atan2(tg.x - b.x, -(tg.z - b.z)) * R2D - b.twdW + 540.0, 360.0) - 180);
              Polar p = polar(b.spec->id, b.twsW / KN); V2 f = b.fwd(); double vx = f.x * b.u - f.z * b.v * 0 + b.curX, vz = f.z * b.u + b.curZ;
              if (rel < p.up + 3) { k.upAct += (vx * up.x + vz * up.z) * dt; k.upTgt += polarSpeed(b.spec->id, b.twsW / KN, p.up) * KN * std::cos(p.up * D2R) * dt; }
              else if (rel > p.dn - 3) { k.dnAct += -(vx * up.x + vz * up.z) * dt; k.dnTgt += -polarSpeed(b.spec->id, b.twsW / KN, p.dn) * KN * std::cos(p.dn * D2R) * dt; }
            }
          }
          // mark zone timing
          const Leg& leg = sim.course->legs[std::min(R.leg, (int)sim.course->legs.size() - 1)];
          if (leg.type == "round") {
            const Mark& m = sim.course->marks[leg.mark]; double d = std::hypot(b.x - m.x, b.z - m.z), zone = 3 * b.spec->loa + 6;
            if (d < zone && k.zoneT0 < 0) k.zoneT0 = sim.t;
            if (std::getenv("LFX_MARK") && b.id == std::atoi(std::getenv("LFX_MARK")) && d < 90 && std::fmod(sim.t, 2.0) < dt) {
              V2 upv = upVec(sim.cfg.twd), rtv = rightOf(upv);
              printf("   mk rc %5.0f leg %d  up %6.1f rt %6.1f d %5.1f  u %4.1f twa %5.0f hdg %4.0f want %4.0f tws %4.1f shadow %.2f %-6s %s\n", sim.raceClock(), R.leg, (b.x - m.x) * upv.x + (b.z - m.z) * upv.z, (b.x - m.x) * rtv.x + (b.z - m.z) * rtv.z, d,
                     b.u, b.twa() * R2D, b.hdgDeg(), std::fmod(b.ai->wantHdg * R2D + 720, 360), b.twsW / KN, sim.shadowAt(b), b.ai->mode.c_str(), b.ai->reason.c_str());
            }
            if (k.zoneT0 >= 0) { k.zr[b.ai->mode + ": " + b.ai->reason] += dt; k.zUmin = std::min(k.zUmin, b.u); if (d > zone * 2.5) k.zOut += dt; }
          }
          if (R.leg != k.lastLeg) {
            if (k.lastLeg >= 0 && k.lastLeg < (int)sim.course->legs.size()) {
              const Leg& pl = sim.course->legs[k.lastLeg];
              if (k.zoneT0 >= 0) { double rt = sim.t - k.zoneT0; k.roundT += rt; k.rounds++; if (rt > 25 + b.spec->loa * 2) k.longRounds++;
                if (std::getenv("LFX_LONG") && rt > 25 + b.spec->loa * 2) {
                  printf("  LONG id %d leg %d (%s) %.0f s, slowest %.1f m/s, %.0f s far outside the zone:", b.id, k.lastLeg, pl.type.c_str(), rt, k.zUmin, k.zOut);
                  std::vector<std::pair<double, std::string>> v; for (auto& q : k.zr) v.push_back({q.second, q.first}); std::sort(v.rbegin(), v.rend());
                  for (size_t i = 0; i < v.size() && i < 4; i++) printf("  [%.0fs %s]", v[i].first, v[i].second.c_str()); printf("\n");
                }
                k.zr.clear(); k.zUmin = 1e9; k.zOut = 0; }
              // leg efficiency: projected distance along the wind / target VMG
              if (pl.type == "round") {
                V2 from = k.lastLeg == 0 ? sim.course->start.mid : V2{sim.course->marks[sim.course->legs[k.lastLeg - 1].mark].x, sim.course->marks[sim.course->legs[k.lastLeg - 1].mark].z};
                const Mark& m = sim.course->marks[pl.mark]; V2 up = upVec(sim.cfg.twd); double along = std::fabs((m.x - from.x) * up.x + (m.z - from.z) * up.z);
                Polar p = polar(b.spec->id, c.tws); bool upwind = ((m.x - from.x) * up.x + (m.z - from.z) * up.z) > 0;
                double vmg = upwind ? polarSpeed(b.spec->id, c.tws, p.up) * std::cos(p.up * D2R) : -polarSpeed(b.spec->id, c.tws, p.dn) * std::cos(p.dn * D2R);
                double ideal = along / (vmg * KN), took = sim.t - k.legT0, eff = ideal / took;
                if (upwind) { k.beatEff += eff; k.beatN++; } else { k.runEff += eff; k.runN++; }
                if (std::getenv("LFX_LEGS")) printf("   leg %d boat %d %s eff %.2f took %.0f tacks %d\n", k.lastLeg, b.id, upwind ? "beat" : "run", eff, took, k.tacks);
              }
            }
            k.lastLeg = R.leg; k.legT0 = sim.t; k.zoneT0 = -1;
          }
        }
        bool all = true; for (auto& b : sim.boats) if (!b->race.finished) all = false;
        if (all) break;
      }
      {   // how each kind of sailor did: mean finishing place as a fraction of the fleet (0 first, 1 last)
        static double pSum[5], pN[5]; std::vector<std::pair<double, int>> ord;
        for (auto& b : sim.boats) ord.push_back({b->race.finished ? b->race.finishT : 1e9 + b->id, b->id});
        std::sort(ord.begin(), ord.end());
        for (size_t k = 0; k < ord.size(); k++) { Boat& b = *sim.boats[ord[k].second]; int pn = b.ai ? b.ai->persona : 0; pSum[pn] += ord.size() > 1 ? (double)k / (ord.size() - 1) : 0; pN[pn]++; }
        if (std::getenv("LFX_PSTATS")) { printf("  places so far:"); for (int q = 0; q < 5; q++) if (pN[q] > 0) printf(" kind%d %.2f (n %.0f)", q, pSum[q] / pN[q], pN[q]); printf("\n"); }
      }
      int n = (int)sim.boats.size(), dnf = 0, late = 0; double sd = 0, beat = 0, run = 0, roundT = 0, irons = 0, ground = 0; int bN = 0, rN = 0, rounds = 0, longR = 0, tacks = 0, caps = 0;
      for (int i = 0; i < n; i++) {
        Boat& b = *sim.boats[i]; BoatTrack& k = tr[i];
        if (!b.race.finished) { dnf++; if (std::getenv("LFX_DNF")) printf("   DNF id %d leg %d rc %.0f u %.2f twa %.0f tws %.1f mode %s | %s | pen %d aground %d\n", b.id, b.race.leg, sim.raceClock(), b.u, b.twa() * R2D, b.twsW / KN, b.ai->mode.c_str(), b.ai->reason.c_str(), (int)b.race.penalty, (int)b.aground); }
        if (b.race.started) { sd += b.race.startT; if (b.race.startT > 15) late++; } else late++;
        if (std::getenv("LFX_START")) printf("     start %s t %.1f ocs %d\n", b.sailNo.c_str(), b.race.startT, b.race.ocs);
        if (k.upTgt > 0) { beat += k.upAct / k.upTgt; bN++; } if (k.dnTgt > 0) { run += k.dnAct / k.dnTgt; rN++; } roundT += k.roundT; rounds += k.rounds; longR += k.longRounds; tacks += k.tacks; irons += k.ironsT; ground += k.groundT; caps += k.caps;
      }
      std::string rules; for (auto& r : sim.stats.rules) rules += r.first.substr(5) + ":" + std::to_string(r.second) + " ";
      printf("%-9s %3.0f %2d | %4d %3d %3d %3d %3d | %9.1fs %4d | %6.0f%% %5.0f%% | %5.1fs %4d | %5.1f %5.0fs %5.0fs %4d | %s\n", c.boat, c.tws, n, sim.stats.contacts, sim.stats.penalties, sim.stats.markTouches,
             sim.stats.ocs, dnf, sd / n, late, bN ? beat / bN * 100 : 0, rN ? run / rN * 100 : 0, rounds ? roundT / rounds : 0, longR, (double)tacks / n, irons, ground, caps, rules.c_str());
      if (std::getenv("LFX_DNF")) for (auto& b : sim.boats) if (!b->race.finished) printf("     DNF %s leg %d mode %s u %.2f twa %.0f dist %.0f depth %.1f aground %d pen %.0f\n", b->sailNo.c_str(), b->race.leg, b->ai ? b->ai->mode.c_str() : "-", b->u / KN, b->twa() * R2D, b->race.dist, b->depth, b->aground, b->race.penalty);
      T_contacts += sim.stats.contacts; T_pen += sim.stats.penalties; T_ocs += sim.stats.ocs; T_dnf += dnf; T_boats += n; T_startLate += late; T_beat += beat; T_beatN += bN; T_run += run; T_runN += rN; T_longR += longR; T_rounds += rounds;
      T_irons += irons; T_ground += ground; T_caps += caps; T_mt += sim.stats.markTouches;
    }
  }
  printf("TOTAL boats %.0f | contacts %.0f penalties %.0f markTouch %.0f ocs %.0f dnf %.0f lateStarts %.0f | beatEff %.0f%% runEff %.0f%% | longRounds %.0f/%.0f | irons %.0fs ground %.0fs caps %.0f\n", T_boats, T_contacts, T_pen, T_mt, T_ocs, T_dnf, T_startLate,
         T_beatN ? T_beat / T_beatN * 100 : 0, T_runN ? T_run / T_runN * 100 : 0, T_longR, T_rounds, T_irons, T_ground, T_caps);
}

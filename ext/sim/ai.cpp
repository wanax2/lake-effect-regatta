// AI sailor: tactics (starts, laylines, shifts, roundings, rules), helm (tacks/gybes, steering by the wind) and trim.
// Conventions: twd = direction the wind comes FROM (deg). TWA > 0 = wind over the starboard side (starboard tack).
// Close-hauled heading on tack s: twd - s*upA.  Downwind on gybe s: twd - s*dnA.
#include "race.h"
#include "env.h"
#include "geo.h"
#include <queue>
#include <algorithm>

namespace lfx {

static double w180(double a) { a = std::fmod(a + 180.0, 360.0); if (a < 0) a += 360; return a - 180; }

AIController::AIController(Boat* bb, Sim* s, double sk) : b(bb), sim(s) {
  skill = clampd(sk, 0.2, 1.15);
  react = 0.15 + (1 - std::min(1.0, skill)) * 0.5;
  thinkT = frand() * react;
  twdS = meanTwd = b->twdW != 0 ? b->twdW : sim->cfg.twd; twsS = std::max(1.0, b->twsW);
    wantHdg = b->psi; baseHdgDeg = b->psi * R2D; planSide = b->tack();
  updatePolar();
}

// time constant of the acceleration from a near stop to close-hauled speed: heavier boats and lighter winds take longer (fitted to the physics)
double AIController::accelTau() const { double kn = std::max(3.0, twsS / KN); return clampd(0.36 * std::pow(std::max(60.0, b->spec->mass), 0.38) * std::pow(10.6 / kn, 1.8), 1.5, 30); }

void AIController::updatePolar() {
  double kn = std::max(2.0, twsS / KN); Polar p = polar(b->spec->id, kn);
  P.up = p.up + angleNoise - pointBias; P.dn = std::min(178.0, p.dn - angleNoise * 2 + pointBias * 2);
  P.vUp = polarSpeed(b->spec->id, kn, p.up) * KN; P.vDn = polarSpeed(b->spec->id, kn, p.dn) * KN;
}
double AIController::brgTo(V2 T) const { return std::atan2(T.x - b->x, -(T.z - b->z)) * R2D; }

bool AIController::shallow(double hdgDeg, double ahead) const {
  double need = b->spec->draft * 1.4 + 0.8; if ((b->spec->isDinghy() || b->spec->isCat())) need = 0.6;
  double hx = std::sin(hdgDeg * D2R), hz = -std::cos(hdgDeg * D2R);
  for (double f : {0.35, 0.7, 1.0}) if (Geo::depthAt(b->x + hx * ahead * f, b->z + hz * ahead * f).depth < need) return true;
  return false;
}
double AIController::needDepth() const { return (b->spec->isDinghy() || b->spec->isCat()) ? 0.6 : b->spec->draft * 1.4 + 0.8; }
bool AIController::clearLine(V2 a, V2 c) const {
  double L = len(c - a), need = needDepth(); if (L < 1) return true;
  V2 u = (c - a) * (1.0 / L);
  // stride by the clearance: long steps across open water, 40 m near the shore (ocean races are hundreds of km)
  for (double t = 40; ; ) {
    if (t > L) t = L;
    V2 p = a + u * t; DepthInfo d = Geo::depthAt(p.x, p.z);
    if (d.depth < need) return false;
    if (t >= L) return true;
    t += clampd(std::min(d.sd * 0.5, (d.depth - need) * 30), 40, 5000);
  }
}
// A* on a coarse depth grid between us and the goal (8-connected, cells must be deep enough with a margin)
bool AIController::planPath(V2 goal) {
  V2 st{b->x, b->z}; double D = len(goal - st), margin = std::max(2500.0, D * 0.35);
  double x0 = std::min(st.x, goal.x) - margin, z0 = std::min(st.z, goal.z) - margin, x1 = std::max(st.x, goal.x) + margin, z1 = std::max(st.z, goal.z) + margin;
  double cell = std::max(100.0, std::max(x1 - x0, z1 - z0) / 220); int W = (int)((x1 - x0) / cell) + 1, H = (int)((z1 - z0) / cell) + 1;
  double need = needDepth() + 0.6;
  std::vector<char> ok(W * H); for (int j = 0; j < H; j++) for (int i = 0; i < W; i++) ok[j * W + i] = Geo::depthAt(x0 + (i + 0.5) * cell, z0 + (j + 0.5) * cell).depth >= need;
  auto idx = [&](V2 p) { int i = clampd((p.x - x0) / cell, 0, W - 1), j = clampd((p.z - z0) / cell, 0, H - 1); return j * W + i; };
  int s0 = idx(st), g0 = idx(goal); ok[s0] = ok[g0] = 1;
  std::vector<float> gs(W * H, 1e30f); std::vector<int> par(W * H, -1);
  using QE = std::pair<float, int>; std::priority_queue<QE, std::vector<QE>, std::greater<QE>> q;
  auto hh = [&](int k) { return (float)std::hypot(k % W - g0 % W, k / W - g0 / W); };
  gs[s0] = 0; q.push({hh(s0), s0});
  while (!q.empty()) {
    auto [f, k] = q.top(); q.pop(); if (k == g0) break; if (f - hh(k) > gs[k] + 1e-3) continue;
    int i = k % W, j = k / W;
    for (int dj = -1; dj <= 1; dj++) for (int di = -1; di <= 1; di++) {
      if (!di && !dj) continue; int ni = i + di, nj = j + dj; if (ni < 0 || nj < 0 || ni >= W || nj >= H) continue;
      int nk = nj * W + ni; if (!ok[nk]) continue; if (di && dj && (!ok[j * W + ni] || !ok[nj * W + i])) continue;
      float ng = gs[k] + (di && dj ? 1.4142f : 1.0f); if (ng < gs[nk]) { gs[nk] = ng; par[nk] = k; q.push({ng + hh(nk), nk}); }
    }
  }
  path.clear(); pathGoal = goal; pathT = sim->t;
  if (par[g0] < 0 && g0 != s0) return false;
  for (int k = g0; k >= 0 && k != s0; k = par[k]) path.push_back({x0 + (k % W + 0.5) * cell, z0 + (k / W + 0.5) * cell});
  std::reverse(path.begin(), path.end()); path.back() = goal;
  return true;
}
// the furthest point along the planned route we can see in a straight line (or the goal itself when the way is clear)
V2 AIController::routeTarget(V2 T) {
  V2 me{b->x, b->z};
  if (len(T - me) < 300) { path.clear(); return T; }
  if (sim->t - clearT > 4 || len(T - clearGoal) > 50) { clearT = sim->t; clearGoal = T; clearOk = clearLine(me, T); }
  if (clearOk) { path.clear(); return T; }
  if (len(T - pathGoal) > 50 || sim->t - pathT > 90 || (path.empty() && !pathFail)) pathFail = !planPath(T);
  if (path.empty()) return T;
  V2 best = path.front();
  for (auto& p : path) { if (len(p - me) > 6000) break; if (clearLine(me, p)) best = p; else if (len(p - me) > 400) break; }
  return best;
}
bool AIController::clearOfOthers(double r) const {
  for (auto& o : sim->boats) if (o.get() != b && !o->race.finished && std::hypot(o->x - b->x, o->z - b->z) < r) return false;
  if (sim->course) for (auto& m : sim->course->marks) if (m.r > 0 && std::hypot(m.x - b->x, m.z - b->z) < b->spec->loa * 3.5 + m.r + 6) return false;
  return true;
}

// ---------------- top level ----------------
void AIController::update(double dt) { tactics(dt); helm(dt); trim(dt); }

void AIController::tactics(double dt) {
  double tw = b->twdW;
  twdS += w180(tw - twdS) * std::min(1.0, dt / 4.0);
  meanTwd += w180(tw - meanTwd) * std::min(1.0, dt / 150.0);
  { double dv = w180(twdS - meanTwd); if (dv > 4.5) devPosT = sim->t; else if (dv < -4.5) devNegT = sim->t; }   // when the wind was last clearly right / left of its mean
  twsS += (b->twsW - twsS) * std::min(1.0, dt / 5.0);
  if (b->u > 0.5) leeAvg += (std::fabs(b->leeway) * R2D - leeAvg) * std::min(1.0, dt / 20.0);
  trimErr += (frand() - 0.5) * dt * 6 * (1.2 - std::min(1.0, skill)); trimErr *= 1 - dt * 0.3;
  noiseT -= dt; if (noiseT <= 0) { noiseT = 20 + frand() * 30; angleNoise = (frand() - 0.5) * 2 * (1.05 - std::min(1.0, skill)) * 4; }
  thinkT -= dt;
  if (thinkT <= 0) {
    thinkT = react; updatePolar(); legPlan();
    if (script.on) {
      if (sim->t > script.until || b->race.penalty > 0 || b->race.finished) script.on = false;
      else {
        double a = script.twa > 0 ? script.twa : P.up; int tk = b->tack();
        mode = "beat"; useTwa = true; planSide = tk; luff = false; penaltyTurn = false; wantKite = false; reason = "Holding her course";
        baseHdgDeg = twdS - tk * a; double h = script.avoid ? avoid(baseHdgDeg) : baseHdgDeg;
        wantHdg = h * D2R; wantTwa = w180(twdS - h); script.dodge = std::max(script.dodge, std::fabs(w180(h - baseHdgDeg)));
        if (script.speed > 0) targetSpeed = script.speed * P.vUp;
      }
    }
  }
  if (useTwa) wantHdg = (twdS - wantTwa) * D2R;
}

void AIController::legPlan() {
  luff = false; targetSpeed = 0; reason.clear();
  if (b->race.finished || sim->X(*b).excluded) {  // sail clear of the finish (or out of the race) and drift, turning back before shoal water
    mode = "done"; useTwa = true; wantKite = false; luff = true;
    int tk = b->tack(); if (shallow(b->psi * R2D, std::max(60.0, b->spec->loa * 8))) tk = -tk;
    wantTwa = tk * 110; return;
  }
  if (b->aground || (b->depth >= 0 && b->depth < (b->spec->isDinghy() || b->spec->isCat() ? 0.4 : b->spec->draft + 0.2))) {
    // aground or about to be: head for the deepest water nearby
    double best = -1, bh = b->psi * R2D;
    for (int k = 0; k < 16; k++) { double h = k * 22.5, x = b->x + std::sin(h * D2R) * 40, z = b->z - std::cos(h * D2R) * 40; double dd = Geo::depthAt(x, z).depth; if (dd > best) { best = dd; bh = h; } }
    double rl = w180(bh - twdS); if (std::fabs(rl) < P.up + 5) bh = twdS + sgn(rl == 0 ? 1 : rl) * (P.up + 5);
    mode = "unstick"; useTwa = false; wantKite = false; baseHdgDeg = bh; wantHdg = bh * D2R; reason = "Aground: heading for deeper water"; return;
  }
  if (b->race.penalty <= 0) penaltyTurn = false;
  Course* c = sim->course.get(); RaceState& R = b->race; double rc = sim->raceClock();
  if (!c) { mode = "cruise"; useTwa = false; wantHdg = b->psi; wantKite = false; return; }

  // penalty turns: as soon as we're clear
  if (R.penalty > 0 && (R.started || rc < 0)) {
    if (penaltyTurn && !clearOfOthers(b->spec->loa * 1.1 + 2)) penaltyTurn = false;   // someone came close: stop turning and get clear again
    // a turn started without way on stalls head to wind: build speed on a close reach first
    if (!penaltyTurn && b->u < 0.5 * P.vUp && clearOfOthers(b->spec->loa * 1.8 + 4)) {
      mode = "penalty"; useTwa = true; wantTwa = b->tack() * 65.0; baseHdgDeg = twdS - wantTwa; wantHdg = baseHdgDeg * D2R; wantKite = false; reason = "Penalty: building speed for the turn"; return;
    }
    if (penaltyTurn || clearOfOthers(b->spec->loa * 1.8 + 4)) { if (!penaltyTurn) penaltyDir = b->tack() > 0 ? -1 : 1; mode = "penalty"; penaltyTurn = true; useTwa = false; wantKite = false; reason = "Penalty: sail clear and turn"; return; }
    // get clear first: head away from the nearby boats, favouring a course across or below the wind
    double ax = 0, az = 0; int nb = 0;
    for (auto& o : sim->boats) { if (o.get() == b || o->race.finished) continue; double dx = b->x - o->x, dz = b->z - o->z, d = std::hypot(dx, dz); if (d < b->spec->loa * 8 + 20) { ax += dx / (d * d + 1); az += dz / (d * d + 1); nb++; } }
    for (auto& m : sim->course->marks) { if (m.r <= 0) continue; double dx = b->x - m.x, dz = b->z - m.z, d = std::hypot(dx, dz); if (d < b->spec->loa * 6 + 25) { ax += 6 * dx / (d * d + 1); az += 6 * dz / (d * d + 1); nb++; } }
    if (nb) {
      double h = std::atan2(ax, -az) * R2D, rel = w180(h - twdS);
      if (std::fabs(rel) < P.up + 15) h = twdS + sgn(rel == 0 ? 1 : rel) * (P.up + 15);
      mode = "clear"; useTwa = false; wantKite = false; reason = "Penalty: sail clear of the fleet, then turn";
      baseHdgDeg = h; wantHdg = avoid(h) * D2R; return;
    }
  }
  if (!R.started) { preStartPlan(rc); return; }
  if (R.leg >= (int)c->legs.size()) return;
  const Leg& leg = c->legs[R.leg];
  if (R.leg != lastLeg) {
    exitMark = -1;
    if (lastLeg >= 0 && lastLeg < (int)c->legs.size() && c->legs[lastLeg].type == "round") exitMark = c->legs[lastLeg].mark;
    if (lastLeg >= 0 && lastLeg < (int)c->legs.size() && c->legs[lastLeg].type == "gate" && gateChoice >= 0) exitMark = gateChoice;
    lastLeg = R.leg;
  }
  holdSide = false;
  if (exitMark >= 0) {
    const Mark& em = c->marks[exitMark];
    if (std::hypot(em.x - b->x, em.z - b->z) < b->spec->loa * 3 + 15) holdSide = true; else exitMark = -1;
  }
  if (sim->cfg.mode == "team" && teamTactics(leg)) return;
  if (leg.type == "finish") { finishPlan(leg); return; }
  if (leg.type == "gate") {   // round one of the two gate marks (the right-hand one to port, the left-hand one to starboard)
    double dmin = std::min(std::hypot(c->marks[leg.mark].x - b->x, c->marks[leg.mark].z - b->z), std::hypot(c->marks[leg.mark2].x - b->x, c->marks[leg.mark2].z - b->z));
    if (gateLeg != R.leg || (dmin > b->spec->loa * 12 + 40 && frand() < 0.05)) { gateLeg = R.leg; gateChoice = chooseGate(leg); }
    Leg tmp = leg; tmp.type = "round"; tmp.mark = gateChoice; tmp.portRounding = gateChoice == leg.mark;
    bool rounding = false; roundPlan(tmp, c->marks[gateChoice], rounding); return;
  }
  const Mark& m = c->marks[leg.mark];
  if (leg.type == "pass") { navTo({m.x, m.z}, 2, true); wantHdg = avoid(baseHdgDeg) * D2R; if (useTwa) wantTwa = w180(twdS - wantHdg * R2D); return; }
  bool rounding = false; roundPlan(leg, m, rounding);
}

// Would sailing on heading h (after a tack/gybe) put us on a collision course with anyone? (we'd be the keep-clear boat)
bool AIController::maneuverClear(double h, const Boat** blocker) const {
  double loa = b->spec->loa, v = std::max(0.8, b->u * 0.55), hs = std::sin(h * D2R), hc = std::cos(h * D2R);
  double vx = hs * v, vz = -hc * v, horizon = clampd(6 * loa / v, 8, 30);
  for (auto& op : sim->boats) {
    const Boat* o = op.get(); if (o == b || o->race.finished) continue;
    double dx = o->x - b->x, dz = o->z - b->z; if (dx * dx + dz * dz > std::pow(loa * 10 + 40, 2)) continue;
    V2 of = o->fwd(); double rvx = of.x * o->u - vx, rvz = of.z * o->u - vz, rv2 = rvx * rvx + rvz * rvz + 1e-6;
    double tc = clampd(-(dx * rvx + dz * rvz) / rv2, 0, horizon), cx = dx + rvx * tc, cz = dz + rvz * tc;
    double La = (loa + o->spec->loa) / 2 + loa * 1.0 + 3, Lb = (b->spec->beam + o->spec->beam) / 2 + loa * 1.0 + 3;
    double dist = std::hypot(dx, dz), fwdN = dx * hs - dz * hc;   // fwdN: how far ahead of us the other boat lies along the new course
    if (dist < loa * 0.8 + 1.5) { if (blocker) *blocker = o; return false; }
    // a boat we turn away from - it ends up astern of the new course and the gap only opens - does not hold us:
    // the windward boat of a line sailing abreast can always tack off, which is what frees the ones below it
    if (fwdN < -0.6 * loa && tc <= 0.01) continue;
    if (dist < loa * 1.5 + 4) { if (blocker) *blocker = o; return false; }
    if (fwdN > -loa && dist < loa * 3.5 + 4) { if (blocker) *blocker = o; return false; }   // someone close on the side we would turn across: wait
    double a = (cx * of.x + cz * of.z) / La, q = (cx * o->stb().x + cz * o->stb().z) / Lb;
    if (a * a + q * q < 1) { if (blocker) *blocker = o; return false; }
  }
  return true;
}

// Sail toward T: beat with laylines and shift tactics, run with gybe laylines, or reach straight there.
void AIController::navTo(V2 T, double layMargin, bool allowShiftTacks) {
  bool shiftPlay = allowShiftTacks && playShifts;
  if (sim->cfg.mode == "distance") { V2 R = routeTarget(T); if (len(R - T) > 1) { T = R; layMargin = std::max(layMargin, 4.0); allowShiftTacks = false; } }
  double brg = brgTo(T), rel = w180(brg - twdS), dist = std::hypot(T.x - b->x, T.z - b->z), now = sim->t;
  double upA = P.up, dnA = P.dn, loa = b->spec->loa;
  // (laylines are judged with the widest best angle the next few knots of breeze could ask for: a boat whose best upwind angle
  //  opens with the wind - a catamaran above all - otherwise tacks for the mark and then cannot lay it when a puff arrives)
  double upLay = std::max(upA, polar(b->spec->id, twsS / KN + 2.5).up) + (b->spec->isCat() ? 3.0 : 0.0);
  double upCog = upLay + clampd(leeAvg, 1, 8);   // course made good is lower than the heading by the leeway
  double cur = std::hypot(b->curX, b->curZ);
  bool canManeuver = now - lastManeuver > 10 + (1 - std::min(1.0, skill)) * 12;
  int s = b->tack();
  if (std::fabs(rel) < upCog + layMargin) {
    mode = "beat";
    double over = 1 + (1 - std::min(1.0, skill)) * 3 + cur * 2 + layOver;  // overstand allowance
    // laylines: tack when the target bears along the other tack's course made good. In a swinging wind a layline called on
    // a lift is gone when the wind swings back, so far from the mark it is judged by the less kind of the wind now and
    // its mean; close to the mark the wind now is what counts.
    if (playShifts && now - devPosT < 300 && now - devNegT < 300) { double far = clampd((dist - loa * 6) / (loa * 12), 0, 1), dm = w180(meanTwd - twdS); rel -= far * (s > 0 ? std::max(0.0, dm) : std::min(0.0, dm)); }
    // a tack chosen for a shift or for clear air is carried through: without this the next look at the plan, a moment
    // later and before the helm has put the boat about, saw "just manoeuvred" and went back to the old tack
    bool carry = turnTo != 0 && turnTo != s && now - turnT < clampd(5 + 9 / std::max(0.4, b->u), 9, 28), sticky = false;   // (a slow boat takes longer to come round)
    if (!carry) turnTo = 0;
    if (carry) { s = turnTo; reason = turnWhy; }
    else if (s > 0 && rel >= upCog - 0.5 + over - 1) { s = -1; reason = "On the port layline: tack"; }
    else if (s < 0 && rel <= -(upCog - 0.5 + over - 1)) { s = 1; reason = "On the starboard layline: tack"; }
    else if (allowShiftTacks && !playShifts && canManeuver && dist > loa * 10) {
      // shift play switched off: exactly what the fleet did before it could play shifts (the plan asks for the other tack
      // for one look and then goes back, so the boat sails on to the layline)
      double header = -s * w180(twdS - meanTwd), thr = 4 + (1 - std::min(1.0, skill)) * 10;
      if (header > thr && std::fabs(rel) < upA * 0.75) { s = -s; reason = "Headed: tack onto the lifted tack"; }
      else if (std::fabs(rel) > upA * 0.95 && sgn(rel) == s && dist > loa * 20) { s = -s; reason = "Near the layline: tack back toward the middle"; }
    }
    else if (shiftPlay && canManeuver && dist > loa * 12 && b->race.started) {
      double header = -s * w180(twdS - meanTwd), thr = 5 + (1 - std::min(1.0, skill)) * 10;
      // Only where the wind has been swinging both ways lately: a wind that keeps turning one way (a persistent shift, a
      // front) also "heads" one tack, but tacking onto the lifted one then sails away from the new wind, so there she
      // leaves it to the laylines. A header also has to last a few seconds: a puff's flick is not a shift.
      bool swinging = now - devPosT < 300 && now - devNegT < 300;
      double dth = clampd(now - hdrLast, 0, 1.0); hdrLast = now;
      // In a drifter the wind's direction wanders more than it shifts, and a boat without way on cannot carry a tack:
      // every try leaves her head to wind. Shifts are played only with a real breeze and the boat moving well.
      bool way = twsS > 2.3 && b->u > 0.6 * P.vUp;
      hdrT = header > thr && swinging && way ? hdrT + dth : 0;
      // tack on a header unless that would sail us toward the layline we just left
      // (and only with open water round her: a tack in a pack of boats means crossings, and crossings mean fouls)
      if (hdrT > 3 && std::fabs(rel) < upA * 0.75 && clearOfOthers(loa * 7 + 15)) { s = -s; sticky = true; hdrT = 0; reason = "Headed: tack onto the lifted tack"; }
    }
    // More wind on the other side. Under a high shore, or with a breeze filling from one side, the wind on the two sides
    // of the beat can differ by a third, and in light air that is worth more than any shift. Every two seconds she
    // compares the mean wind (no puffs) over the next few hundred metres of this tack with the same stretch of the
    // other one, and after ten seconds of a clear difference goes where the wind is.
    if (allowShiftTacks && seekWind && !carry && s == b->tack() && canManeuver && b->race.started && dist > loa * 16 && std::fabs(rel) < upA * 0.6) {
      if (now - pressLast >= 2) {
        double dtp = clampd(now - pressLast, 0, 2.5); pressLast = now;
        double reach = clampd(dist * 0.5, loa * 10, 450), mine = 0, other = 0;
        for (int k = 1; k <= 3; k++) {
          double r = reach * k / 3, a1 = (twdS - s * upA) * D2R, a2 = (twdS + s * upA) * D2R;
          mine += Env::meanWindAt(b->x + std::sin(a1) * r, b->z - std::cos(a1) * r, sim->t).tws;
          other += Env::meanWindAt(b->x + std::sin(a2) * r, b->z - std::cos(a2) * r, sim->t).tws;
        }
        pressGain = (other - mine) / std::max(0.3, mine);
        pressT = pressGain > pressThr && (other - mine) / 3 > 0.25 ? pressT + dtp : 0;
      }
      if (pressT >= 10 && now - lastManeuver > 45 && clearOfOthers(loa * 7 + 15)) { s = -s; sticky = true; pressT = 0; reason = "More wind on the other side: tack"; }
    } else if (s != b->tack()) pressT = 0;
    // dirty air: sitting in another boat's wind shadow for a while, tack away for clear air if we are free to
    double dtAI = clampd(now - dirtyLast, 0, 0.5); dirtyLast = now;
    if (b->race.started && (sim->shadowAt(*b) > 0.07 || sim->bendAt(*b) > 3.5)) dirtyT += dtAI; else dirtyT = std::max(0.0, dirtyT - 2 * dtAI);
    if (!carry && s == b->tack() && allowShiftTacks && canManeuver && dist > loa * 14 && dirtyT > 8 + (1 - std::min(1.0, skill)) * 10 && (sgn(rel) == s || std::fabs(rel) < upA * 0.5)) { s = -s; reason = "Dirty air: tack for a clear lane"; }
    if (s != b->tack()) dirtyT = 0;
    // first beat: the fleet does not all go one way; some boats have picked the right-hand side and tack onto port
    // as soon as they have a clear lane (the boats to windward peel off first, which frees the ones below them)
    bool optional = false;
    if (s == b->tack() && s > 0 && allowShiftTacks && b->race.started && b->race.leg == 0 && canManeuver && dist > loa * 14 && std::fabs(rel) < upA * 0.6) {
      unsigned hsh = (unsigned)(b->id * 2654435761u) >> 11; double rcN = sim->raceClock();
      if ((hsh & 1) && rcN > 12 + (hsh >> 1) % 50 && rcN < 200) { s = -1; optional = true; reason = "Tacking out to the right-hand side"; }
    }
    bool forced = false;
    if (holdSide) s = b->tack();
    if (shallow(twdS - s * upA, std::max(60.0, b->u * 25))) { if (!shallow(twdS + s * upA, std::max(60.0, b->u * 25))) { s = -s; reason = "Shoal water ahead: tack"; forced = true; } }
    // don't tack into someone: wait until the new course is clear (laylines get a little slack)
    const Boat* blk = nullptr;
    if (s != b->tack() && !forced && !maneuverClear(twdS - s * upA, &blk)) {
      s = b->tack();
      if (optional) { reason.clear(); waitTackT = -1; }   // no hurry: keep sailing until the lane opens
      else {
        reason = "Waiting for room to tack";
        // boxed in by a boat on our hip: after a moment, slow down so it draws ahead and we can tack behind it
        if (waitTackT < 0) waitTackT = now;
        if (now - waitTackT > 3) targetSpeed = std::max(0.8, b->u * 0.7);
        waitTackLast = now;
      }
    } else waitTackT = -1;
    if (s != b->tack()) { if (!carry) { lastManeuver = now; if (sticky) { turnTo = s; turnT = now; turnWhy = reason; } } } else turnTo = 0;
    planSide = s; useTwa = true; wantTwa = s * upA; baseHdgDeg = twdS - s * upA;
  } else if (std::fabs(rel) > dnA - 3 && !(b->spec->isDinghy() && dnA > 172)) {
    mode = "run";
    double off = 180 - dnA, relDn = w180(rel - 180), over = 1 + (1 - std::min(1.0, skill)) * 4;
    // on starboard gybe (heading twd - dnA, rel -dnA) the mark drifts toward rel +dnA; gybe when it bears along the other gybe
    bool carry = turnTo != 0 && turnTo != s && now - turnT < clampd(5 + 9 / std::max(0.4, b->u), 9, 28), sticky = false;   // (a slow boat takes longer to come round)
    if (!carry) turnTo = 0;
    if (carry) { s = turnTo; reason = turnWhy; }
    else if (s > 0 && relDn >= off - over && relDn > 0) { s = -1; reason = "On the gybe layline: gybe"; }
    else if (s < 0 && relDn <= -(off - over) && relDn < 0) { s = 1; reason = "On the gybe layline: gybe"; }
    else if (allowShiftTacks && canManeuver && dist > loa * 12) {
      double lifted = s * w180(twdS - meanTwd), thr = 6 + (1 - std::min(1.0, skill)) * 12;  // downwind: gybe on a lift (headed by the other gybe)
      if (!playShifts) { if (lifted > thr && std::fabs(relDn) < off * 0.7) { s = -s; reason = "Lifted downwind: gybe"; } }
      else if (lifted > thr && twsS > 2.3 && now - devPosT < 300 && now - devNegT < 300 && std::fabs(relDn) < off * 0.7 && clearOfOthers(loa * 7 + 15)) { s = -s; sticky = true; reason = "Lifted downwind: gybe"; }
    }
    // more wind on the other gybe: downwind a band of breeze travels with the boat, so it is worth even more than upwind
    if (allowShiftTacks && seekWind && !carry && s == b->tack() && canManeuver && b->race.started && dist > loa * 16 && std::fabs(relDn) < off * 0.6) {
      if (now - pressLast >= 2) {
        double dtp = clampd(now - pressLast, 0, 2.5); pressLast = now;
        double reach = clampd(dist * 0.5, loa * 10, 450), mine = 0, other = 0;
        for (int k = 1; k <= 3; k++) {
          double r = reach * k / 3, a1 = (twdS - s * dnA) * D2R, a2 = (twdS + s * dnA) * D2R;
          mine += Env::meanWindAt(b->x + std::sin(a1) * r, b->z - std::cos(a1) * r, sim->t).tws;
          other += Env::meanWindAt(b->x + std::sin(a2) * r, b->z - std::cos(a2) * r, sim->t).tws;
        }
        pressGain = (other - mine) / std::max(0.3, mine);
        pressT = pressGain > pressThr && (other - mine) / 3 > 0.25 ? pressT + dtp : 0;
      }
      if (pressT >= 10 && now - lastManeuver > 45 && clearOfOthers(loa * 7 + 15)) { s = -s; sticky = true; pressT = 0; reason = "More wind on the other gybe: gybe"; }
    } else if (s != b->tack()) pressT = 0;
    bool forced = false;
    if (holdSide) s = b->tack();
    if (shallow(twdS - s * dnA, std::max(60.0, b->u * 25)) && !shallow(twdS + s * dnA, std::max(60.0, b->u * 25))) { s = -s; reason = "Shoal water ahead: gybe"; forced = true; }
    if (s != b->tack() && !forced && !maneuverClear(twdS - s * dnA)) { s = b->tack(); reason = "Waiting for room to gybe"; }
    if (s != b->tack()) { if (!carry) { lastManeuver = now; if (sticky) { turnTo = s; turnT = now; turnWhy = reason; } } } else turnTo = 0;
    planSide = s; useTwa = true; wantTwa = s * dnA; baseHdgDeg = twdS - s * dnA;
  } else {
    mode = "reach"; useTwa = false; baseHdgDeg = brg; planSide = rel > 0 ? -1 : 1;  // mark to the right of the wind = port... TWA sign
    planSide = w180(twdS - brg) >= 0 ? 1 : -1;
    // Reaching off to a target past the layline can mean tacking (a boat that was kept from tacking on the layline by
    // the boat beside her sails on beyond it, and then the target bears abaft the beam). That is still a tack, and
    // rule 13 still applies: wait for room as the beat does, close-hauled on the tack we are on.
    if (planSide != b->tack() && std::fabs(w180(brg - twdS)) < 90 && !b->tacking && !maneuverClear(brg) && !shallow(twdS - b->tack() * upA, std::max(60.0, b->u * 25))) {
      int tk = b->tack(); mode = "beat"; useTwa = true; planSide = tk; wantTwa = tk * upA; baseHdgDeg = twdS - tk * upA; reason = "Waiting for room to tack";
      if (waitTackT < 0) waitTackT = now;
      if (now - waitTackT > 3) targetSpeed = std::max(0.8, b->u * 0.7);   // let the boat beside draw ahead so we can tack behind her
      waitTackLast = now;
    } else
    // keep clear of shoals by bending the course
    if (shallow(brg, std::max(80.0, b->u * 30))) for (double o : {15.0, -15.0, 30.0, -30.0, 50.0, -50.0}) if (!shallow(brg + o, std::max(80.0, b->u * 30)) && std::fabs(w180(brg + o - twdS)) > upA) { baseHdgDeg = brg + o; break; }
  }
  // shoal ahead on the chosen course: take the clear, sailable heading that makes the best progress toward the target
  {
    double la = std::max(70.0, b->u * 30);
    if (sim->cfg.mode == "distance" && shallow(baseHdgDeg, la)) {  // long courses thread islands; buoy courses are laid in open water
      double bestS = -1e9, bestH = baseHdgDeg; bool found = false;
      for (int pass = 0; pass < 2 && !found; pass++) {
        double look = pass == 0 ? la * 3 : la;
        for (int k = 0; k < 36; k++) {
          double h = baseHdgDeg + k * 10; if (std::fabs(w180(h - twdS)) < upA) continue;
          if (shallow(h, look)) continue;
          double sc = std::cos((h - brg) * D2R) - (std::fabs(w180(h - baseHdgDeg)) > 100 ? 0.3 : 0);
          if (sc > bestS) { bestS = sc; bestH = h; found = true; }
        }
      }
      if (found) { baseHdgDeg = bestH; useTwa = false; reason = "Shoal water: steering for deeper water"; }
    }
  }
  // spinnaker from the polar
  if (b->spec->hasKite()) {
    double twaH = std::fabs(w180(twdS - baseHdgDeg)); bool k = false; polarSpeed(b->spec->id, twsS / KN, twaH, &k);
    bool want = k && twaH > 75;
    if (want != wantKite && sim->t - kiteChangeT > 6) { wantKite = want; kiteChangeT = sim->t; }
  } else wantKite = false;
}

void AIController::roundPlan(const Leg& leg, const Mark& m, bool& active) {
  Course& c = *sim->course; RaceState& R = b->race; double loa = b->spec->loa;
  double s = leg.portRounding ? 1 : -1;
  double rp = m.r + b->spec->beam * 0.5 + loa * 0.6 + 4.0;   // passing distance from the mark centre
  double zone = loa * 2.2 + rp + 8;
  double dx = b->x - m.x, dz = b->z - m.z, d = std::hypot(dx, dz);
  bool nextUp = false;
  if (R.leg + 1 < (int)c.legs.size()) {
    const Leg& nl = c.legs[R.leg + 1]; V2 nt = nl.type == "finish" ? (nl.a + nl.b) * 0.5 : V2{c.marks[nl.mark].x, c.marks[nl.mark].z};
    double nb = std::atan2(nt.x - m.x, -(nt.z - m.z)) * R2D; nextUp = std::fabs(w180(nb - twdS)) < 80;
  }
  V2 from = c.start.mid;
  if (R.leg > 0) { const Leg& pl = c.legs[R.leg - 1]; if (pl.type != "finish" && pl.mark >= 0) from = {c.marks[pl.mark].x, c.marks[pl.mark].z}; }
  V2 ld{m.x - from.x, m.z - from.z}; double ll = std::max(1.0, len(ld)); ld = ld * (1.0 / ll);
  V2 side = rightOf(ld) * s;                                  // unit vector from the mark toward where we pass it
  V2 pass = V2{m.x, m.z} + side * rp;                         // the point we pass abeam of the mark
  bool upwindMark = std::fabs(w180(std::atan2(ld.x, -ld.z) * R2D - twdS)) < 90;
  // our own measure of progress round the mark, counted only close to it
  {
    double th = std::atan2(-dz, dx);
    if (rsLeg != R.leg || d > zone * 1.3) { rsLeg = R.leg; rsSweep = 0; rsHas = false; }
    else if (d < rp * 2.2) { if (rsHas) rsSweep += wrapPi(th - rsTh) * s; rsTh = th; rsHas = true; }
    else rsHas = false;
  }
  if (rsSweep > 0.6 && d < rp * 2.5) active = true;  // already part way round: finish it
  // loop breaker: if we've been milling about near the mark for too long without getting round, sail well clear and start the approach again
  {
    if (rzLeg != R.leg) { rzLeg = R.leg; rzT = 0; rzEscape = false; rzLast = sim->t; }
    double dtz = clampd(sim->t - rzLast, 0, 2); rzLast = sim->t;
    if (d < zone * 2) rzT += dtz; else if (!rzEscape) rzT = std::max(0.0, rzT - dtz * 0.5);
    // (far enough to come back on the layline with way on - about ten lengths - not the 176 m a Laser used to retreat,
    // which made a spoiled rounding cost five minutes; and give up on the muddle a little sooner)
    double clearR = std::max(45.0, loa * 10) + zone;
    // (in a drifter everything takes longer: a boat making half a knot needs minutes to cross the zone, and giving up
    //  after the usual time sent her away and back for the rest of the race. The patience grows as her speed falls
    //  below what she does in 10 knots of wind.)
    double slow = clampd(polarSpeed(b->spec->id, 10, P.up) * KN / std::max(0.3, P.vUp), 1, 8);
    if (!rzEscape && rzT > (65 + loa * 5) * slow) { rzEscape = true; }
    if (rzEscape) {
      if (d > clearR) { rzEscape = false; rzT = 0; }
      else {
        V2 away{-ld.x, -ld.z}; V2 T = V2{m.x, m.z} + away * (clearR + 20) + side * (loa * 4);
        navTo(T, 2, false); mode = "reset"; reason = "Messed up the rounding: sail clear and set up again";
        wantHdg = avoid(baseHdgDeg) * D2R; if (useTwa) wantTwa = w180(twdS - wantHdg * R2D); return;
      }
    }
  }
  if (!active && upwindMark) {
    // windward mark: come in on the tack that bears away round it (starboard for a port rounding), on its layline
    int at = (int)s;
    // Having fallen below the layline at this mark once (headed and slowed in the lighter, bent wind under the shore or
    // in the dirty air of the boats ahead), she overstands the next approach: 6 degrees more for each failed fetch.
    if (layLeg != R.leg) { layLeg = R.leg; layExtra = 0; layFailT = -1e9; }
    double lay = std::max(P.up, polar(b->spec->id, twsS / KN + 2.5).up) + (b->spec->isCat() ? 3.0 : 0.0) + clampd(leeAvg, 1, 8) * 0.8 + 1 + (1 - std::min(1.0, skill)) * 2 + layExtra;
    double hA = twdS - at * lay; V2 dA{std::sin(hA * D2R), -std::cos(hA * D2R)};   // course made good on the approach tack
    V2 rel{b->x - pass.x, b->z - pass.z};
    double along = dot(rel, dA);                              // < 0: still before the pass point
    double offL = rel.x * dA.z - rel.z * dA.x;
    double above = -offL * at;                                // > 0: above (to windward of) the layline -> we can fetch
    bool onFinal = b->tack() == at && along < 0 && above > -loa * 0.3 && above < loa * 4 + 10 && -along < loa * 14 + 60;
    if (std::getenv("LFX_RDBG")) std::printf("      rdbg t%.1f tack %d at %d along %.1f above %.1f onFinal %d d %.1f zone %.1f lay %.1f\n", sim->t, b->tack(), at, along, above, onFinal, d, zone, lay);
    // a little below the layline on the approach tack with room still to run (the wind built or headed since we tacked for the
    // mark, and a boat whose best angle widens with the breeze - a catamaran - foots off below it): squeeze up to lay the mark
    // rather than sail on underneath it. Never more than a few degrees, and not right at the mark.
    bool pinch = false; double twaPinch = 0;
    if (b->tack() == at && along < -rp * 1.5 && above <= -loa * 0.3 && above > -(loa * 5 + 20) && -along < loa * 40 + 150) {
      double hNeed = brgTo(pass) + at * clampd(leeAvg, 1, 8);
      twaPinch = at * w180(twdS - hNeed);
      pinch = twaPinch > P.up - 7 && twaPinch < P.up + 2;   // (tried 4 degrees: more mark touches and stalls over 48 races, so 7 stays)
    }
    if (onFinal || (d < zone && b->tack() == at && above > -loa * 0.3)) active = true;
    else if (pinch) {
      mode = "beat"; useTwa = true; planSide = at; wantTwa = at * twaPinch; baseHdgDeg = twdS - wantTwa;
      reason = "Just below the layline: squeezing up to lay the mark";
    } else if (b->tack() == at && along > -loa * 6 - 15 && above <= -loa * 0.3) {
      // below the layline near the mark: tack away now and come back on the layline (two tacks), never pinch into the mark
      mode = "beat"; useTwa = true; planSide = -at; wantTwa = -at * P.up; baseHdgDeg = twdS - wantTwa;
      if (!maneuverClear(baseHdgDeg) || d < rp * 1.3) { planSide = at; wantTwa = at * P.up; baseHdgDeg = twdS - wantTwa; }
      reason = "Below the layline: two tacks to fetch the mark";
      // (never onto the shore: if the tack we chose runs into shoal water and the other does not, take the other)
      double la = std::max(50.0, b->u * 20);
      if (shallow(baseHdgDeg, la) && !shallow(twdS + planSide * P.up, la)) { planSide = -planSide; wantTwa = planSide * P.up; baseHdgDeg = twdS - wantTwa; reason = "Shoal water ahead: tack"; }
      if (sim->t - layFailT > 45) layExtra = std::min(18.0, layExtra + 6);   // once per failed approach
      layFailT = sim->t;
    } else if (b->tack() != at && along > -loa * 5 - 15) {
      navTo(pass, 1.0, false);                                 // close to the mark on the other tack: beat to the layline and tack onto it
    } else {
      V2 E = pass - dA * (loa * 5 + 15);                       // layline entry point below the pass point
      if (std::hypot(E.x - b->x, E.z - b->z) < loa * 3 + 12) {
        // at the entry point: get onto the approach tack and head up the layline
        mode = "beat"; useTwa = true; planSide = at;
        if (b->tack() != at) { wantTwa = at * P.up; baseHdgDeg = twdS - wantTwa; }
        else { double h = brgTo(pass), rl = w180(h - twdS); if (std::fabs(rl) < P.up) h = twdS - at * P.up; baseHdgDeg = h; wantTwa = w180(twdS - h); }
      } else navTo(E, 1.5, true);
    }
  } else if (!active) {
    if (d < zone) active = true;
    else {
      navTo(pass, 1.5, true);
      if (b->spec->hasKite() && nextUp) { double dd = loa * (4 + (1 - std::min(1.0, skill)) * 4) + b->u * (b->spec->isDinghy() ? 4 : 9); if (d < dd + zone) wantKite = false; }
    }
  }
  if (active) {
    mode = "round"; useTwa = false;
    // approach the pass point until level with the mark, then work round the circle via a point ahead of us
    bool beyond = (b->x - m.x) * ld.x + (b->z - m.z) * ld.z > -rp * 0.3;
    double h;
    if (!beyond && rsSweep < 0.6 && d > rp * 1.3) h = brgTo(pass);
    else {
      double th = std::atan2(-dz, dx), look = (45 + 35 * clampd((d - rp) / rp, 0, 1)) * D2R, tht = th + s * look, rr = rp * 1.1;
      V2 T{m.x + std::cos(tht) * rr, m.z - std::sin(tht) * rr};
      h = brgTo(T);
    }
    double rl = w180(h - twdS);
    if (std::fabs(rl) < P.up) {  // can't point there: close-hauled on the tack that makes progress round the mark (don't tack close to it)
      int tk = b->tack(); double hT = twdS - tk * P.up, hO = twdS + tk * P.up;
      double ux = dx / std::max(1.0, d), uz = dz / std::max(1.0, d); V2 tg{s > 0 ? uz : -uz, s > 0 ? -ux : ux};
      V2 vT{std::sin(hT * D2R), -std::cos(hT * D2R)}, vO{std::sin(hO * D2R), -std::cos(hO * D2R)};
      h = (d < rp * 1.6 || dot(vT, tg) >= dot(vO, tg) - 0.3) ? hT : hO;
    }
    baseHdgDeg = h; planSide = w180(twdS - h) >= 0 ? 1 : -1;
    if (b->spec->hasKite()) {
      if (nextUp) { double dd = loa * (4 + (1 - std::min(1.0, skill)) * 4) + b->u * (b->spec->isDinghy() ? 4 : 9); if (d < dd + zone) wantKite = false; }
      else if (rsSweep > 1.6) { double twaH = std::fabs(w180(twdS - h)); bool k = false; polarSpeed(b->spec->id, twsS / KN, twaH, &k); wantKite = k && twaH > 90; }
      else wantKite = false;
    }
  }
  wantHdg = avoid(baseHdgDeg) * D2R;
  if (useTwa) wantTwa = w180(twdS - wantHdg * R2D);
}

void AIController::finishPlan(const Leg& leg) {
  // aim at the nearer half of the finish line, a little past it
  V2 a = leg.a, c = leg.b, ab = c - a; double L2 = std::max(1.0, dot(ab, ab));
  double f = clampd(dot(V2{b->x, b->z} - a, ab) / L2, 0.2, 0.8);
  V2 p = a + ab * f; V2 dir = V2{p.x - b->x, p.z - b->z}; double dl = std::max(1.0, len(dir));
  V2 T = p + dir * (25.0 / dl);
  navTo(T, 1.0, std::hypot(p.x - b->x, p.z - b->z) > b->spec->loa * 15);
  wantHdg = avoid(baseHdgDeg) * D2R; if (useTwa) wantTwa = w180(twdS - wantHdg * R2D);
  if (b->spec->hasKite() && std::hypot(p.x - b->x, p.z - b->z) < b->spec->loa * 3) wantKite = wantKite && mode != "beat";
}

// Line-sitting start: each boat takes its own slot along the line, holds a few lengths below it
// luffing close-hauled, then trims on and accelerates so it reaches the line at the gun.
void AIController::preStartPlan(double rc) {
  const StartLine& st = sim->course->start; V2 up = st.up, rt = rightOf(up);
  // approach angle: close-hauled, but no wider than 50 deg - boats whose best upwind mode is a fast, wide one (a cat flying
  // a hull) would otherwise run along the line instead of up to it
  RaceState& R = b->race; double loa = b->spec->loa, upA = std::min(P.up, 50.0), timeLeft = -rc;
  double vUpS = P.up > 50 ? polarSpeed(b->spec->id, std::max(2.0, twsS / KN), 50) * KN : P.vUp;
  double lineLen = len(st.cb - st.pin); int n = std::max(1, (int)sim->boats.size());
  // favoured end: bias > 0 means the committee boat (right) end is upwind; good sailors shade toward it
  double lineBrg = std::atan2(st.cb.x - st.pin.x, -(st.cb.z - st.pin.z)) * R2D, bias = w180(twdS - (lineBrg - 90));
  double slot = (b->id + 0.5) / n;
  double frac = clampd(0.12 + 0.76 * slot + clampd(bias / 20, -0.1, 0.1) * std::min(1.0, skill), 0.1, 0.9);
  V2 A = st.mid + rt * ((frac - 0.5) * lineLen * 0.9);   // our point on the line
  double side = sim->lineSide(*b), toLine = -side;        // toLine > 0: below the line (m, bow)
  if (n <= 2 && rc < 0) {
    // alone (a time trial, practice) or with one rival there is no fleet to space out along the line: start wherever
    // the starboard approach from here lands, if that is between the ends. Holding out for the middle left the boat
    // off its track with a tack away and back in the last seconds.
    double hA = twdS - upA; V2 dA{std::sin(hA * D2R), -std::cos(hA * D2R)};
    double latNow = dot(V2{b->x - st.mid.x, b->z - st.mid.z}, rt), halfIn = std::max(loa, lineLen / 2 - loa * 1.5);
    double hit = latNow + std::max(0.0, toLine) / std::max(0.3, dot(dA, up)) * dot(dA, rt);
    A = st.mid + rt * clampd(hit, -0.25 * halfIn, halfIn);   // (a starboard approach only ever drifts towards the pin: keep room on that side)
  }
  double vT = vUpS * (0.92 + 0.06 * std::min(1.0, skill)) * (n > 3 ? 0.95 : 0.98), tau = accelTau();   // speed made good in a crowd: disturbed air, leeway
  wantKite = false; useTwa = false;
  if (rc < 0 && sim->cfg.mode == "match" && matchPreStart(rc)) return;
  if (rc >= 0) {  // the gun has gone and we haven't started: OCS or late
    mode = "start";
    double latNow = dot(V2{b->x - st.mid.x, b->z - st.mid.z}, rt), half = lineLen / 2;
    V2 inside = st.mid + rt * clampd(latNow, -half + loa * 1.5, half - loa * 1.5);
    if (sim->X(*b).mustRoundEnd) {  // I flag: back to the pre-start side across an extension of the line (round the nearer end)
      int e = latNow < 0 ? -1 : 1; V2 end = e < 0 ? st.pin : st.cb, outv = rt * (double)e;
      bool outside = std::fabs(latNow) > half + loa * 1.5; V2 ext = end + outv * (loa * 3 + 8);
      V2 T = !outside ? ext + up * (side > 0 ? loa : -loa) : side > 0 ? ext - up * (loa * 3 + 10) : ext + up * (loa * 3 + 10);
      navTo(T, 3, false); reason = "I flag: round the end of the line, then start";
    } else if (R.ocs || side > 0) {  // on the course side without a valid start: return below the line between the marks
      navTo(inside - up * (loa * 2 + 8), 3, false); reason = R.ocs ? "OCS: dip below the line and restart" : "Not started: return below the line";
    } else if (n > 2) { navTo(inside + up * 30.0, 3, false); if (rc > 3) reason = "Go: you're late for the start"; }
    else {
      // late and still below the line: take the tack whose close-hauled course crosses it between the ends (beating
      // up towards a point beyond the line let a fast boat slide past the pin and have to come back)
      double halfIn = half - loa * 1.5;
      auto hitLat = [&](int sd) { double h = twdS - sd * upA; V2 d{std::sin(h * D2R), -std::cos(h * D2R)}; return latNow + std::max(0.0, toLine) / std::max(0.3, dot(d, up)) * dot(d, rt); };
      int sd = b->tack() ? b->tack() : 1;
      if (std::fabs(hitLat(sd)) > halfIn && std::fabs(hitLat(-sd)) < std::fabs(hitLat(sd))) sd = -sd;
      useTwa = true; wantTwa = sd * upA; baseHdgDeg = twdS - wantTwa;
      if (rc > 3) reason = "Go: you're late for the start";
    }
    wantHdg = avoid(baseHdgDeg) * D2R; if (useTwa) wantTwa = w180(twdS - wantHdg * R2D);
    return;
  }
  // --- the line-up: each boat has a starboard close-hauled approach track that ends at its slot A on the line.
  // It creeps up the track at a slow holding speed, timed so that it is one acceleration run (Tgo) from the line when it is time to go,
  // then sheets on. The run is predicted with an acceleration model: v(t) = vT - (vT - v0) e^(-t/tau).
  double hApp = twdS - upA; V2 dApp{std::sin(hApp * D2R), -std::cos(hApp * D2R)};
  double hCmg = twdS - (upA + 3); V2 dCmg{std::sin(hCmg * D2R), -std::cos(hCmg * D2R)};   // course made good: a little leeway included
  double cosA = std::max(0.3, dot(dCmg, up));
  { // once we are moving on the approach, trust the measured closing rate on the line over the geometry
    V2 f = b->fwd(), sdv = b->stb(); double vx = f.x * b->u + sdv.x * b->v, vz = f.z * b->u + sdv.z * b->v, sp = std::hypot(vx, vz);
    double k = clampd((sp - 0.55 * vT) / (0.3 * vT), 0, 1);
    if (k > 0 && b->tack() > 0 && std::fabs(w180(b->hdgDeg() - hApp)) < 15) cosA = cosA * (1 - k) + clampd((vx * up.x + vz * up.z) / sp, 0.3, 1.0) * k;
  }
  double vHold = vT * 0.4;
  auto runDist = [&](double v0, double t) { double vF = std::max(vT, v0); return vF * t - (vF - v0) * tau * (1 - std::exp(-t / tau)); };   // already faster than the target: we stay that fast
  auto runTime = [&](double v0, double dist) {   // time to sail dist from speed v0 with the sheets on
    if (dist <= 0) return 0.0; double lo = 0, hi = dist / std::max(0.2, std::min(v0, vT)) + 1;
    for (int k = 0; k < 24; k++) { double m = (lo + hi) / 2; if (runDist(v0, m) < dist) lo = m; else hi = m; } return hi;
  };
  double Tgo = clampd(3 * tau + 4, 10, 45);
  double Lgo = runDist(vHold, Tgo);                                   // along-track distance of the final run
  const std::string& sf = sim->startFlag;
  double gusty = clampd(sim->cfg.gustiness, 0, 1.5), shifty = clampd(sim->cfg.shiftiness, 0, 1.5);
  double margin = 0.5 + 0.5 * gusty + 0.3 * shifty + (1 - std::min(1.0, skill)) * 5 + (sf == "I" ? 1.0 : sf == "Z" ? 1.5 : sf == "U" || sf == "black" ? 2.5 : 0);
  double holdDist = Lgo * cosA;                                        // kept for the checks below (distance below the line at the go point)
  for (int k = 0; k < 8; k++) {   // keep the go point in water deep enough
    V2 G = A - dApp * Lgo; double need = b->spec->isDinghy() || b->spec->isCat() ? 1.2 : b->spec->draft * 1.5 + 1;
    if (Geo::depthAt(G.x, G.z).depth >= need) break; A = A + (st.mid - A) * 0.25;
  }
  // where we should be on the track now: Lgo back at time Tgo (+ margin), further back before that by the creep
  V2 rel{b->x - A.x, b->z - A.z};
  double sNow = -dot(rel, dApp);                                         // our distance back along the track (bow not included)
  V2 nApp = rightOf(dApp); double offTrack = dot(rel, nApp);             // > 0: to the right of our track
  double path = std::max(0.0, toLine) / cosA;                             // bow to the line along the close-hauled course
  double vNow = std::max(0.0, b->u);
  double tNeed = runTime(vNow, path) + 0.8 * clampd(1 - vNow / std::max(0.3, vT), 0, 1);   // + sheeting on from a standstill
  startEta = tNeed; startTimeLeft = timeLeft;
  bool onTack = b->tack() > 0 && std::fabs(w180(b->hdgDeg() - hApp)) < 35;
  if (!goNow && timeLeft + margin <= tNeed && toLine > -loa * 0.2 && toLine < Lgo * cosA * 2.5 + loa * 3) goNow = true;
  if (goNow && timeLeft + margin > tNeed + 6 && toLine < loa * 1.2) goNow = false;   // far too early and on the line: back to the line-up logic (bail out)
  if (goNow) {
    if (mode != "go" && std::getenv("LFX_GO")) std::printf("   GO id %d timeLeft %.1f tNeed %.1f path %.1f u %.2f vT %.2f tau %.1f margin %.1f offTrack %.1f sNow %.1f Lgo %.1f\n", b->id, timeLeft, tNeed, path, b->u, vT, tau, margin, offTrack, sNow, Lgo);
    mode = "go";
    // pick the tack whose close-hauled course hits the line between the ends
    double latNow = dot(V2{b->x - st.mid.x, b->z - st.mid.z}, rt), half = lineLen / 2 - loa * 1.5;
    auto hitLat = [&](int sd) { double h = twdS - sd * upA; V2 d{std::sin(h * D2R), -std::cos(h * D2R)}; return latNow + std::max(0.0, toLine) / std::max(0.3, dot(d, up)) * dot(d, rt); };
    int sd = b->tack();
    if (std::fabs(hitLat(sd)) > half && std::fabs(hitLat(-sd)) < std::fabs(hitLat(sd))) sd = -sd;
    if (sd < 0 && std::fabs(hitLat(1)) <= half) sd = 1;  // prefer starboard (right of way) when it works
    useTwa = true; wantTwa = sd * upA; baseHdgDeg = twdS - wantTwa;
    if (toLine > Lgo * cosA * 2.5 + loa * 4) { navTo(A + up * 5.0, 2, false); mode = "go"; }
    // time on distance: full power unless we would clearly be early; then hold back just enough
    double early = timeLeft + margin - tNeed;                             // > 0: we'd cross before (gun + margin) at full power
    if (early > 0.3 && timeLeft > 0.3) {
      double avail = std::max(0.5, timeLeft + margin);
      targetSpeed = clampd(std::max(vNow, 0.3 * vT) * tNeed / avail, vT * 0.3, vT * 1.2);   // slow in proportion to how early we would be
      if (early > 2.5) { wantTwa = sd * (upA - 6); baseHdgDeg = twdS - wantTwa; reason = "Early: luff and ease to kill time"; }   // pinch: slows and saves distance
    }
    if (toLine < loa * 0.35 && timeLeft > 1.2) {   // bow on the line with time to go: bear off along it and stall
      useTwa = true; wantTwa = sd * (upA + 28); baseHdgDeg = twdS - wantTwa; targetSpeed = vT * 0.15; reason = "On the line early: bear off along it";
    }
    if (sf != "P" && timeLeft > 0.5) {   // I/Z/U/black flags: the bow must not poke over the line before the gun
      double tReach = std::max(0.0, toLine - loa * 0.3) / std::max(0.3, b->u);
      if (tReach < timeLeft) { targetSpeed = std::min(targetSpeed > 0 ? targetSpeed : vT, vT * clampd(tReach / timeLeft, 0.1, 1)); reason = "Flag start: don't cross early"; }
      if (toLine < loa * 0.6 && timeLeft > 2) { useTwa = true; wantTwa = sd * (upA + 30); baseHdgDeg = twdS - wantTwa; targetSpeed = vT * 0.15; }
    }
    if (timeLeft < 5 && tNeed > timeLeft + 2) reason = "Late: full speed for the line";
  } else if (toLine < loa * 1.0 || (toLine < Lgo * cosA * 0.45 && timeLeft + margin > tNeed + 8)) {
    // much too close to the line too early: bear away below it and come back up the track
    mode = "setup";
    double hLine = std::atan2(-up.x, up.z) * R2D;                 // straight down, away from the line
    double h = hLine + (w180(twdS - hLine) >= 0 ? -1 : 1) * (toLine < 0 ? 15 : 40);
    if (std::fabs(w180(h - twdS)) < upA + 8) h = twdS - sgn(w180(twdS - h)) * (upA + 8);
    useTwa = false; baseHdgDeg = h; reason = "Too close to the line: bear away";
  } else {
    // creep up the track at whatever speed puts us one acceleration run from the line when it is time to go
    double tLeftHold = timeLeft - Tgo + margin, vReq = (sNow - Lgo) / std::max(1.0, tLeftHold);
    double tol = loa * 4 + 0.35 * std::max(0.0, sNow);                // early on any parallel track will do; it tightens as we close the line
    if (n <= 2) tol = std::min(tol, std::max(loa * 2.5, 0.3 * lineLen));   // alone on a short line: an error off the track is an error along the line (a fleet's line-up needs the slack)
    bool near = std::fabs(offTrack) < tol && onTack && sNow > Lgo * 0.5;
    if (!near && !(mode == "hold" && std::fabs(offTrack) < tol * 1.4 && b->tack() > 0)) {
      mode = "setup";   // get onto the track, level with us or at the launch point, whichever is further back
      // (no further back than she can sail up again in the time left: joining 40 lengths back with a minute to go made her late)
      double backMax = n <= 2 ? std::min(Lgo + loa * 40, Lgo + loa * 1.5 + 0.55 * vT * std::max(0.0, timeLeft - Tgo - 10)) : Lgo + loa * 40;
      V2 Pt = A - dApp * std::max(Lgo + loa * 1.5, std::min(sNow - loa * 2, backMax));
      navTo(Pt, 4, false);
      if (std::hypot(Pt.x - b->x, Pt.z - b->z) < loa * 4 && tLeftHold > 10) targetSpeed = vT * 0.5;
    } else {
      mode = "hold";
      useTwa = true;
      double steer = clampd(offTrack / (loa * 2 + 0.12 * std::max(0.0, sNow)), -1, 1);               // right of the track: foot off to slide left; left of it: pinch
      wantTwa = upA + 3 + steer * (steer > 0 ? 16 : 6); baseHdgDeg = twdS - wantTwa;
      targetSpeed = clampd(vReq, vT * 0.3, vT * 0.9);                   // not slower: the boat needs steerage way to hold its lane
      if (vReq > vT * 0.9) targetSpeed = 0;                             // behind: full speed
      if (b->tack() < 0) targetSpeed = 0;                               // on port: keep speed so we can tack onto starboard
    }
  }
  wantHdg = avoid(baseHdgDeg) * D2R;
  if (useTwa) wantTwa = w180(twdS - wantHdg * R2D);
}

// Rules-aware collision avoidance: pick the heading near the plan with the least predicted conflict.
double AIController::avoid(double hdgDeg) {
  double loa = b->spec->loa, vme = std::max(1.2, b->u), now = sim->t;
  struct Th { Boat* o; double dx, dz, ovx, ovz; V2 f, sd; double hl, hb; bool giveWay; bool lineUp = false; double abreast = -1; };
  std::vector<Th> th;
  for (auto& op : sim->boats) {
    Boat* o = op.get(); if (o == b || o->race.finished) continue;
    double dx = o->x - b->x, dz = o->z - b->z, d = std::hypot(dx, dz);
    if (d > loa * 7 + 40) continue;
    V2 of = o->fwd(), os = o->stb(); double ovx = of.x * o->u + os.x * o->v + o->curX, ovz = of.z * o->u + os.z * o->v + o->curZ;
    bool gw = sim->whoKeepsClear(b, o).first == b;
    th.push_back({o, dx, dz, ovx, ovz, of, os, o->spec->loa / 2, o->spec->beam / 2, gw});
    // lining up for the start: boats on the same tack on near-parallel courses sit a boat's width apart
    double rcNow = sim->raceClock();
    if (!b->race.started && !o->race.started && rcNow < 0 && b->tack() == o->tack() && std::fabs(w180((o->psi - b->psi) * R2D)) < 30 && std::fabs(o->u - b->u) < std::max(1.0, 0.5 * P.vUp)) th.back().lineUp = true;
    // racing side by side on the same tack at the same speed: no more room can be asked for than there is
    else if (b->race.started && b->tack() == o->tack() && std::fabs(w180((o->psi - b->psi) * R2D)) < 20 && std::fabs(o->u - b->u) < std::max(0.8, 0.35 * P.vUp)) th.back().abreast = std::fabs(dx * os.x + dz * os.z);
  }
  // static obstacles: marks we're not rounding right now, committee boats
  struct Ob { double x, z, r; };
  std::vector<Ob> obs;
  if (sim->course) for (auto& m : sim->course->marks) if (m.r > 0 && std::hypot(m.x - b->x, m.z - b->z) < loa * 6 + 40) obs.push_back({m.x, m.z, m.r + loa * 0.45 + 1.5});
  bool penaltyNow = b->race.penalty > 0;
  double horizon = clampd(6 * loa / std::max(1.0, b->u), 10, 30);
  double upA = P.up;
  bool started = b->race.started;
  auto cost = [&](double h, bool& conflict) {
    // our velocity on this heading, including leeway (sway) and current
    double hs = std::sin(h * D2R), hc = std::cos(h * D2R);
    double vx = hs * vme + hc * b->v + b->curX, vz = -hc * vme + hs * b->v + b->curZ, c = std::fabs(w180(h - hdgDeg)) / 25.0;
    double rel = std::fabs(w180(h - twdS));
    if (rel < upA - 7) c += 4 + (upA - 7 - rel) * 0.4;      // pinching a few degrees is fine; much higher stalls the boat
    else if (rel < upA - 1) c += (upA - 1 - rel) * 0.08;
    conflict = false;
    double margin = started ? 1.3 : 2.2;
    for (auto& t : th) {
      // keep-out ellipse around the other hull, grown by our own hull projected for this heading (Minkowski sum)
      double ca = std::fabs(std::cos((h - t.o->psi * R2D) * D2R)), sa = std::sqrt(std::max(0.0, 1 - ca * ca));
      double mg = t.lineUp && !penaltyNow ? 1.0 + (t.giveWay ? 0.25 * loa : 0) : margin + (t.giveWay || penaltyNow ? (t.abreast >= 0 && !penaltyNow ? clampd(0.6 * t.abreast - t.hb - b->spec->beam / 2, 0.4 * loa, 2.6 * loa) : 2.6 * loa) : 0);   // the keep-clear boat gives a generous berth
      double La = t.hl + mg + ca * loa / 2 + sa * b->spec->beam / 2, Lb = t.hb + mg + sa * loa / 2 + ca * b->spec->beam / 2;
      auto norm = [&](double px, double pz) { double a = (px * t.f.x + pz * t.f.z) / La, q = (px * t.sd.x + pz * t.sd.z) / Lb; return std::sqrt(a * a + q * q); };
      double nNow = norm(t.dx, t.dz);
      if (nNow < 1) {  // already inside: prefer headings that open the distance
        double dnow = std::max(0.5, std::hypot(t.dx, t.dz)), away = -(t.dx * vx + t.dz * vz) / (dnow * std::max(0.5, std::hypot(vx, vz)));
        c += (1 - nNow) * (t.giveWay || penaltyNow ? 14 : 5) * (1 - away); conflict = true;
      }
      double rvx = t.ovx - vx, rvz = t.ovz - vz, rv2 = rvx * rvx + rvz * rvz + 1e-6;
      double tc = clampd(-(t.dx * rvx + t.dz * rvz) / rv2, 0, horizon), cx = t.dx + rvx * tc, cz = t.dz + rvz * tc, nc = norm(cx, cz);
      if (nc >= 1) continue;
      double sev = (1 - nc) / (1 + tc / 8);
      if (t.giveWay || penaltyNow) { c += 6 + 10 * sev; conflict = true; }       // keep-clear: any conflict is unacceptable
      else if (t.o->race.penalty > 0 && tc < 7 && nc < 0.95) { c += 3 + 7 * sev; conflict = true; }   // a boat doing turns is unpredictable: give it room (rule 14)
      else if (tc < 3 && nc < 0.6) { c += 5 * sev; conflict = true; }  // rule 14: avoid contact anyway
    }
    for (auto& o : obs) {
      double ex = o.x - b->x, ez = o.z - b->z, along = (ex * vx + ez * vz) / vme;
      if (along < 0 || along > vme * 10) continue;
      double perp = std::fabs(ex * vz - ez * vx) / vme;
      if (perp < o.r) { c += 9 + 8 * (o.r - perp) / o.r; conflict = true; }
    }
    if (shallow(h, std::max(50.0, b->u * 20))) c += 8;
    return c;
  };
  bool cf = false; double best = hdgDeg, bc = cost(hdgDeg, cf);
  if (std::getenv("LFX_AVOID") && b->id == std::atoi(std::getenv("LFX_AVOID")) && std::fmod(sim->t, 1.0) < 0.2) {
    for (auto& t : th) { double vx = std::sin(hdgDeg * D2R) * vme, vz = -std::cos(hdgDeg * D2R) * vme, rvx = t.ovx - vx, rvz = t.ovz - vz, rv2 = rvx * rvx + rvz * rvz + 1e-6;
      double tc = -(t.dx * rvx + t.dz * rvz) / rv2; std::printf("      avoid t%.1f id%d hdg %.0f vs %d dist %.1f tc %.1f cpa %.1f gw %d cost %.2f cf %d\n", sim->t, b->id, hdgDeg, t.o->id, std::hypot(t.dx, t.dz), tc, std::hypot(t.dx + rvx * tc, t.dz + rvz * tc), t.giveWay, bc, cf); }
  }
  if (!cf && bc < 1) return hdgDeg;
  bool baseConflict = cf;
  for (double o : {5.0, -5.0, 10.0, -10.0, 15.0, -15.0, 20.0, -20.0, 27.0, -27.0, 35.0, -35.0, 45.0, -45.0, 60.0, -60.0, 75.0, -75.0, 90.0, -90.0}) {
    // an evasive turn through the wind is a tack: only into clear water (rule 13)
    if (started && sgn(w180(hdgDeg + o - twdS)) != sgn(w180(b->psi * R2D - twdS)) && std::fabs(w180(hdgDeg + o - twdS)) < 90 && !maneuverClear(twdS + sgn(w180(hdgDeg + o - twdS)) * P.up)) continue;
    bool c2; double cc = cost(hdgDeg + o, c2);
    if (cc < bc - 0.05) { bc = cc; best = hdgDeg + o; }
  }
  // close-hauled and still conflicted: consider tacking away (costs a tack)
  double relB = w180(hdgDeg - twdS);
  if (bc > 3 && std::fabs(relB) < P.up + 12 && started) {
    double other = twdS - sgn(relB) * P.up * -1.0;  // the close-hauled heading on the other tack
    other = twdS + (relB > 0 ? -P.up : P.up);
    bool c2; double cc = cost(other, c2) - std::fabs(w180(other - hdgDeg)) / 25.0 + 2.5;
    if (cc < bc && maneuverClear(other)) { bc = cc; best = other; }
  }
  // overtaking from astern or squeezed: slow down instead of turning across the wind
  if (baseConflict && started) {
    for (auto& t : th) if (t.giveWay) {
      V2 of = t.o->fwd(); double ahead = t.dx * of.x + t.dz * of.z;  // < 0: they are ahead of us along their course
      if (ahead < 0 && std::fabs(w180(t.o->psi * R2D - b->psi * R2D)) < 40) { luff = true; break; }
    }
  }
  (void)now;
  return best;
}

// ---------------- helm ----------------
void AIController::forceManeuver() {
  int s = b->tack(); double ta = std::fabs(b->twa()) * R2D;
  if (ta < 90) { useTwa = true; wantTwa = -s * P.up; } else { useTwa = true; wantTwa = -s * P.dn; }
  planSide = -s; lastManeuver = sim->t;
  wantHdg = (twdS - wantTwa) * D2R;
}

void AIController::holdAngle(int side) {
  double ta = std::fabs(b->twa()) * R2D;
  if (ta < 75) { useTwa = true; wantTwa = side * P.up; }
  else if (ta > 125) { useTwa = true; wantTwa = side * P.dn; }
  else useTwa = false;
  if (useTwa) wantHdg = (twdS - wantTwa) * D2R;
}

void AIController::helm(double dt) {
  const BoatSpec& S = *b->spec; double now = sim->t, maxR = S.rudder.maxAngle * D2R;
  if (b->capsized) { b->rudder += clampd(-b->rudder, -dt, dt); return; }
  if (penaltyTurn) {  // keep turning one way through tacks and gybes
    double astern = b->u < -0.05 ? -1 : 1;   // caught in irons and making sternway: the rudder works backwards, reverse it to keep the bow swinging the same way
    b->rudder += clampd(penaltyDir * astern * maxR * (S.isDinghy() || S.isCat() ? 0.75 : 0.55) - b->rudder, -dt * 1.5, dt * 1.5); turnDir = 0; return;   // keelboats: less rudder or it stalls
  }
  double toWind = wrapPi(b->twdW * D2R - b->psi);  // TWA (rad)
  double err = wrapPi(wantHdg - b->psi);
  double vT = std::max(0.6, P.vUp);
  if (now < recoverUntil) {  // failed tack: bear away on the current tack to build speed
    double h = (twdS - fromSide * (P.up + 25)) * D2R; err = wrapPi(h - b->psi); turnDir = 0;
  } else if (turnDir && std::fabs(wrapPi(wantHdg - turnTarget)) > 0.6 && !(maneuverKind == 1 && std::fabs(toWind) < 30 * D2R)) {
    turnDir = 0; maneuverKind = 0;  // the plan changed: choose the turn again
  }
  if (now >= recoverUntil && turnDir) {
    if (turnDir > 0 && err < -0.2) err += 2 * PI; else if (turnDir < 0 && err > 0.2) err -= 2 * PI;
    if (std::fabs(err) < 0.12) { turnDir = 0; maneuverKind = 0; }
    else if (maneuverKind == 1 && sgn(toWind) == fromSide && now - maneuverT0 > 3 + S.loa * 0.25 && b->u < 0.25 * vT) {
      // stuck head to wind: abort and bear away on the old tack, try again later
      turnDir = 0; maneuverKind = 0; recoverUntil = now + 5 + S.loa * 0.3; noTackUntil = now + 10;
    }
  } else if (now >= recoverUntil) {
    turnTarget = wantHdg;
    bool crossHead = sgn(toWind) == sgn(err) && std::fabs(err) > std::fabs(toWind);
    double tail = toWind - sgn(toWind) * PI;  // angle to dead downwind
    bool crossTail = sgn(tail) == sgn(err) && std::fabs(err) > std::fabs(tail);
    if (crossHead) {
      // A light boat loses two thirds of her way in a tack: started at 45 % of target speed she comes out stopped,
      // bears away, crawls back to 45 % and stops again. So light boats want about 65 % (keelboats carry their way:
      // 50 %) - unless she has been waiting 15 s, when the old threshold applies so a boat in bad air still gets about.
      double heavyB = clampd(std::log10(std::max(100.0, S.mass) / 150) / 1.5, 0, 1);
      double needU = (0.45 + 0.20 * (1 - heavyB)) * vT;
      if (b->u > 0.45 * vT && b->u <= needU) { if (slowTackT0 < 0) slowTackT0 = now; if (now - slowTackT0 > 15) needU = 0.45 * vT; }
      else slowTackT0 = -1;
      bool canTack = now >= noTackUntil && b->u > needU;
      if (canTack && !maneuverClear(wantHdg * R2D)) {   // rule 13: don't tack into someone; wait (briefly) for a gap
        if (blockedSince < 0) blockedSince = now;
        if (now - blockedSince < 7) { canTack = false; err = wrapPi((twdS - sgn(toWind) * P.up) * D2R - b->psi); }
      } else if (canTack) blockedSince = -1;
      if (canTack) { blockedSince = -1; turnDir = (int)sgn(err); maneuverKind = 1; maneuverT0 = now; fromSide = (int)sgn(toWind); }
      else if (b->u < 0.2 * vT || std::fabs(err) > 140 * D2R) {  // too slow to tack: go round the other way (gybe)
        if (std::fabs(err) > 100 * D2R) { err -= sgn(err) * 2 * PI; turnDir = (int)sgn(err); maneuverKind = 2; maneuverT0 = now; fromSide = (int)sgn(toWind); }
        else err = wrapPi((twdS - sgn(toWind) * (P.up + 15)) * D2R - b->psi);  // build speed first
      } else err = wrapPi((twdS - sgn(toWind) * (P.up + 8)) * D2R - b->psi);
    } else if (crossTail && !maneuverClear(wantHdg * R2D) && (blockedSince < 0 ? (blockedSince = now, true) : now - blockedSince < 6)) {
      err = wrapPi((twdS - sgn(toWind) * P.dn) * D2R - b->psi);   // hold the gybe until it's clear
    } else if (crossTail) { blockedSince = -1; turnDir = (int)sgn(err); maneuverKind = 2; maneuverT0 = now; fromSide = (int)sgn(toWind); }
    else if (std::fabs(err) > 0.7) { turnDir = (int)sgn(err); maneuverKind = 3; maneuverT0 = now; fromSide = (int)sgn(toWind); }
  }
  // Badly slow on the wind (after dodging someone, a bad tack, a hole in the breeze): she will not accelerate from a
  // standstill pointing close-hauled - the foils are stalled and she just slides sideways. Foot off to a close reach
  // until she has half her speed back, then come up again. (Not before the start, where boats hold back on purpose.)
  if (!turnDir && now >= recoverUntil && !penaltyTurn && targetSpeed <= 0 && b->race.started && std::fabs(toWind) < 80 * D2R) {
    if (b->u < 0.36 * vT && std::fabs(wrapPi(wantHdg - b->psi)) < 45 * D2R && std::fabs(wrapPi(wantHdg - (twdS - sgn(toWind) * P.up) * D2R)) < 25 * D2R) footing = true;
    else if (b->u > 0.55 * vT || std::fabs(wrapPi(wantHdg - (twdS - sgn(toWind) * P.up) * D2R)) > 40 * D2R) footing = false;
    if (footing) err = wrapPi((twdS - sgn(toWind) * (P.up + 17)) * D2R - b->psi);
  } else footing = false;
  // rudder: PD on heading error, gains scaled by speed; yaw-rate limited turns for manoeuvres
  double sp = std::max(0.5, std::fabs(b->u));
  double heavy = clampd(std::log10(std::max(100.0, S.mass) / 150) / 1.5, 0, 1);   // 0 dinghy .. 1 big boat
  double rMax = (turnDir ? (maneuverKind == 1 ? 22 : 16) : 12) * (1 - 0.45 * heavy) * D2R * (0.75 + 0.25 * std::min(1.0, skill));
  double rWant = clampd(err * (0.9 + 0.6 * (1 - heavy)), -rMax, rMax);
  double kr = clampd(2.2 / sp, 0.25, 2.0) * (1 + heavy * 0.8);
  static const double TL = std::getenv("LFX_TLIM") ? atof(std::getenv("LFX_TLIM")) : 0.85;
  double lim = (turnDir ? TL : 0.55) * maxR;
  // integral term trims out steady weather/lee helm on a straight course
  if (!turnDir && std::fabs(err) < 0.25 && b->u > 0.5) helmI = clampd(helmI + err * dt * 0.25, -0.25, 0.25); else helmI *= 1 - std::min(1.0, dt * 0.5);
  double want = clampd(err * clampd(1.6 / sp, 0.2, 1.4) + (rWant - b->r) * kr + helmI, -lim, lim);
  if (b->u < -0.05) want = -want;                                      // going backwards: rudder reversed
  if (b->u < 0.35 && std::fabs(toWind) < 38 * D2R && !(turnDir && maneuverKind == 1 && now - maneuverT0 < 4)) {
    // in irons: turn the bow off the wind on the side it is already falling (rudder reversed when sternway)
    double dir = -sgn(toWind == 0 ? 1 : toWind);
    want = dir * maxR * 0.8 * (b->u < -0.05 ? -1 : 1);
    if (!ironsT0) ironsT0 = now;
  } else ironsT0 = 0;
  b->rudder += clampd(want - b->rudder, -dt * 1.6, dt * 1.6);
}

// ---------------- trim ----------------
void AIController::trim(double dt) {
  if (b->capsized) { b->righting(); return; }
  double heelT = b->heelTarget(), ta = std::fabs(b->twa()) * R2D;
  double err = wrapPi(wantHdg - b->psi), toWind = wrapPi(b->twdW * D2R - b->psi);
  // (not the second half of a tack: there the sheet stays at its close-hauled trim so the sail fills as soon as the
  // bow is 25 degrees off on the new side - dumping it left the sail flogging until 40 and cost a dinghy most of her way)
  bool bearingAway = std::fabs(err) > 0.3 && sgn(err) != sgn(toWind) && ta < 140 && !penaltyTurn && !(turnDir && maneuverKind == 1);
  bool inIrons = std::fabs(b->u) < 0.4 && ta < 40;
  // a rookie's sails are never quite right: she gets nine tenths of what the boat can do on her point of sail
  if (persona == 4 && b->race.started && targetSpeed <= 0 && !inIrons && b->u > 0.5) targetSpeed = 0.9 * polarSpeed(b->spec->id, std::max(2.0, twsS / KN), std::fabs(b->twa()) * R2D) * KN;
  if (luff && !inIrons) {
    b->autoTrim(dt, heelT, trimErr);
    b->mainSheet = std::min(1.0, b->mainSheet + dt * 0.9); if (b->spec->jib.present) b->jibSheet = std::min(1.0, b->jibSheet + dt * 0.6);
  } else if (inIrons && !b->spec->jib.present && ta > 24) b->autoTrim(dt, heelT, trimErr);   // single sail, bow far enough off: sheet in and get her moving
  else if (inIrons) { b->mainSheet = std::min(1.0, b->mainSheet + dt * 1.5); b->jibSheet = std::max(0.0, b->jibSheet - dt * 0.5); }
  else if (bearingAway) {  // ease a little ahead of the turn to unload the helm, but keep the sail drawing
    b->autoTrim(dt, heelT + 10, trimErr);
    if (b->u > 0.5 * std::max(0.6, P.vUp)) b->mainSheet = std::min(1.0, b->mainSheet + 4.5 * dt);   // (per second, not per step)
    else if (b->spec->jib.present) { b->mainSheet = std::max(b->mainSheet, 0.9); b->jibSheet = std::min(b->jibSheet, 0.3); }   // slow: dump the main and back the jib so the bow falls off
    // (a single-sail boat has no jib to push the bow round: with the main dumped she has no drive at all, weathercocks
    // back head to wind, sheets in, bears off, dumps again... so she keeps the sail drawing and sails herself round)
  }
  else b->autoTrim(dt, heelT + 2.5 * (1 - std::min(1.0, skill)), trimErr);
  if (targetSpeed > 0 && !luff && !inIrons) {  // speed control by easing the sheets (keeps steerage way)
    double vT = std::max(0.6, P.vUp), over = (b->u - targetSpeed) / (0.25 * vT);
    easeI = clampd(easeI + over * dt * 0.4, 0, 1); double e = clampd(over * 0.5 + easeI, 0, 1);
    b->mainSheet = std::max(b->mainSheet, b->mainSheet + (1 - b->mainSheet) * e * 0.9);
    if (b->spec->jib.present) b->jibSheet = std::max(b->jibSheet, b->jibSheet + (1 - b->jibSheet) * e * 0.7);
  } else easeI *= 1 - std::min(1.0, dt);
  b->autoHike(dt, heelT);
  b->autoBoard(dt);
  if (b->spec->hasKite()) {
    bool w = wantKite && !penaltyTurn && ta > 65 && maneuverKind != 1;
    b->kiteUp = w;
  }
}

// ---------------- gates, match racing, team racing ----------------
int AIController::chooseGate(const Leg& leg) {
  Course& c = *sim->course; V2 up = upVec(twdS); double loa = b->spec->loa;
  int best = leg.mark; double bs = -1e18;
  for (int m : {leg.mark, leg.mark2}) {
    const Mark& mk = c.marks[m]; double d = std::hypot(mk.x - b->x, mk.z - b->z);
    double upGain = mk.x * up.x + mk.z * up.z;   // the more upwind gate mark is closer to the next windward mark
    int traffic = 0;
    for (auto& op : sim->boats) { const Boat* o = op.get(); if (o == b || o->race.finished || o->race.leg != b->race.leg) continue; if (std::hypot(o->x - mk.x, o->z - mk.z) < loa * 6 + 15 && std::hypot(o->x - mk.x, o->z - mk.z) < d) traffic++; }
    double sc = -d + upGain * 1.5 - traffic * loa * 3 + (frand() - 0.5) * loa * (1.5 - std::min(1.0, skill));
    if (sc > bs) { bs = sc; best = m; }
  }
  return best;
}
// Match racing pre-start: enter at our own end after the preparatory signal, then fight for control
// (get on the opponent's tail; circle to shake one off) until it's time for the final approach.
bool AIController::matchPreStart(double rc) {
  if (rc >= -70) return false;
  const StartLine& st = sim->course->start; V2 up = st.up, rt = rightOf(up); double loa = b->spec->loa, half = len(st.cb - st.pin) / 2;
  RaceExtra& E = sim->X(*b); int sideSign = E.team == 0 ? -1 : 1; V2 end = sideSign < 0 ? st.pin : st.cb;
  Boat* o = nullptr; for (auto& op : sim->boats) if (op.get() != b) o = op.get();
  if (!o) return false;
  double side = sim->lineSide(*b);
  if (rc < -240) {  // waiting outside our end on the course side for the entry signal
    V2 W = end + rt * (sideSign * loa * 7) + up * (loa * 3);
    navTo(W, 3, false); targetSpeed = P.vUp * 0.35; mode = "wait"; reason = "Waiting to enter at our end";
  } else if (!E.entered) {   // entry: cross the extension of the line at our end, from the course side
    V2 T = end + rt * (sideSign * loa * 3) - up * (loa * 4);
    navTo(T, 3, false); mode = "entry"; reason = "Entry: cross the line extension at our end";
  } else {
    V2 of = o->fwd(); V2 rel{b->x - o->x, b->z - o->z}; double d = len(rel), behind = dot(rel, of);
    V2 ofRel{-rel.x, -rel.z}; V2 mf = b->fwd(); double heBehind = dot(ofRel, mf);
    double distLine = -side;
    if (distLine > 260 || side > -loa) {   // too far from the line, or over it: come back into the box
      navTo(st.mid - up * (loa * 6) + rt * (sideSign * half * 0.3), 3, false); mode = "box"; reason = "Back into the pre-start box";
    } else if (heBehind < -loa * 0.3 && heBehind > -loa * 4 && d < loa * 4) {   // he's on our tail: circle to shake him off (the committee boat helps)
      useTwa = false; baseHdgDeg = b->psi * R2D + circleDir * 70; mode = "circle"; reason = "Circling to shake off the opponent";
      if (frand() < 0.01) circleDir = -circleDir;
    } else {   // hunt: get to a controlling position astern and slightly to leeward of the opponent
      V2 lee = rightOf(of) * (double)(o->tack() > 0 ? 1 : -1);   // leeward side of his boat
      V2 T = V2{o->x, o->z} - of * (loa * 1.8) + lee * (loa * 0.6);
      if (behind < -loa * 0.5 && d < loa * 4) targetSpeed = std::max(0.5, o->u);   // in control: match his speed
      navTo(T, 3, false); mode = "hunt"; reason = "Hunting: get on the opponent's tail";
    }
  }
  wantHdg = avoid(baseHdgDeg) * D2R; if (useTwa) wantTwa = w180(twdS - wantHdg * R2D);
  return true;
}
// Team racing: when the team's combination is losing, a boat ahead of an opponent who is ahead of a team-mate
// slows that opponent (sits on his wind) so the team-mate can pass.
bool AIController::teamTactics(const Leg& leg) {
  if (!b->race.started || b->race.penalty > 0) { coverId = -1; return false; }
  RaceExtra& E = sim->X(*b); int n = (int)sim->boats.size(), k = n / 2;
  double sum = 0; for (auto& op : sim->boats) if (sim->X(*op).team == E.team) sum += op->race.rank;
  double total = n * (n + 1) / 2.0; bool losing = sum > total / 2 - 0.01;
  if (!losing) { coverId = -1; return false; }
  (void)k;
  Boat* target = nullptr; double loa = b->spec->loa;
  for (auto& op : sim->boats) {
    Boat* o = op.get(); if (sim->X(*o).team == E.team || o->race.finished || o->race.rank < b->race.rank) continue;
    if (std::hypot(o->x - b->x, o->z - b->z) > loa * 10 + 30) continue;
    bool mateBehind = false; for (auto& mp : sim->boats) if (mp.get() != b && sim->X(*mp).team == E.team && !mp->race.finished && mp->race.rank > o->race.rank) mateBehind = true;
    if (mateBehind && (!target || o->race.rank < target->race.rank)) target = o;
  }
  if (!target || leg.type == "finish") { coverId = -1; return false; }
  coverId = target->id;
  V2 up = upVec(twdS); V2 T = V2{target->x, target->z} + up * (loa * 2.2);   // sit on his wind: our shadow falls on him
  navTo(T, 2, false); targetSpeed = std::max(0.6, target->u * 0.95);
  mode = "cover"; reason = "Team racing: slowing " + target->sailNo + " so a team-mate can pass";
  wantHdg = avoid(baseHdgDeg) * D2R; if (useTwa) wantTwa = w180(twdS - wantHdg * R2D);
  return true;
}

}  // namespace lfx

// Sailing physics — data-driven boat classes and a 4-DOF force model.
//
// Hydrodynamics: ITTC-57 friction on a Delft-series wetted-area estimate, residuary resistance from a
// slenderness-dependent Froude curve with dynamic lift for planing hulls, heel and wave added resistance,
// lifting-line foils (Helmbold lift slope, stall, induced drag, ventilation), hull cross-flow.
// Aerodynamics: per-sail lift/drag vs angle of attack with flatten/twist depower, log-law wind gradient,
// heel-corrected apparent wind (Kerwin), roll-rate damping, windage.
// Hydrostatics: hull/ballast/rig/crew mass positions + buoyancy shift (metacentric with deck-edge fade);
// catamarans shift buoyancy to the leeward hull and fly the windward one.
#include "physics.h"
#include "json.hpp"
#include <map>
#include <cstdio>

namespace lfx {
using json = nlohmann::json;

static const double RHO_A = 1.225, RHO_W = 1000, GRAV = 9.81, NU_W = 1.14e-6;  // fresh water (Great Lakes / Finger Lakes)

// ---------------- sail coefficient tables (angle of attack, deg) ----------------
static const double SAIL_A[18] = {0, 3, 6, 10, 15, 20, 25, 30, 40, 50, 60, 70, 80, 90, 100, 120, 150, 180};
static const double MAIN_CL[18] = {0, 0.38, 0.75, 1.12, 1.42, 1.56, 1.58, 1.5, 1.3, 1.15, 1.0, 0.85, 0.6, 0.32, 0.1, -0.2, -0.3, 0};
static const double MAIN_CD[18] = {0.03, 0.035, 0.045, 0.07, 0.11, 0.17, 0.25, 0.33, 0.5, 0.7, 0.86, 1.0, 1.12, 1.2, 1.22, 1.1, 0.8, 0.6};
static const double JIB_CL[18] = {0, 0.42, 0.85, 1.26, 1.56, 1.68, 1.66, 1.55, 1.32, 1.12, 0.95, 0.8, 0.55, 0.3, 0.1, -0.1, -0.2, 0};
// headsail: clean leading edge on the stay (no mast ahead of it), so less profile drag at working angles of attack
static const double JIB_CD[18] = {0.025, 0.028, 0.034, 0.045, 0.07, 0.115, 0.18, 0.26, 0.45, 0.66, 0.84, 0.98, 1.08, 1.14, 1.15, 1.0, 0.7, 0.5};
static const double KITE_CL[18] = {0, 0.3, 0.6, 0.95, 1.25, 1.45, 1.55, 1.55, 1.45, 1.3, 1.1, 0.9, 0.65, 0.4, 0.2, 0, -0.1, 0};
static const double KITE_CD[18] = {0.08, 0.1, 0.13, 0.18, 0.26, 0.35, 0.45, 0.55, 0.72, 0.88, 1.0, 1.1, 1.18, 1.25, 1.3, 1.25, 1.1, 1.0};
struct SailCoef { const double *cl, *cd; double clK, cdAdd; };
static SailCoef coefFor(SailType t) {
  switch (t) {
    case SailType::Jib: case SailType::Genoa: return {JIB_CL, JIB_CD, 1.0, 0};
    case SailType::Asym: return {KITE_CL, KITE_CD, 1.0, 0};
    case SailType::Sym: return {KITE_CL, KITE_CD, 1.02, 0.03};
    case SailType::Lateen: return {MAIN_CL, MAIN_CD, 0.97, 0.012};  // two-spar lateen: slightly lower max lift, extra drag from spars
    case SailType::Sprit: return {MAIN_CL, MAIN_CD, 0.97, 0.012};
    default: return {MAIN_CL, MAIN_CD, 1.0, 0};
  }
}

// ---------------- residuary resistance: Rr / (Delta g) vs Froude number ----------------
// Anchor curves for slenderness ratio Lwl / vol^(1/3) of 5.0 (heavy) and 7.5 (light), shaped after
// Delft Systematic Yacht Hull Series results; interpolated/extrapolated in SR. Planing dynamic lift is applied on top.
static const double RR_FN[17] = {0, 0.1, 0.15, 0.2, 0.25, 0.3, 0.35, 0.4, 0.45, 0.5, 0.55, 0.6, 0.7, 0.8, 1.0, 1.4, 2.0};
static const double RR_HEAVY[17] = {0, 0.0002, 0.0005, 0.0011, 0.0022, 0.0042, 0.0082, 0.017, 0.036, 0.064, 0.090, 0.108, 0.125, 0.132, 0.135, 0.135, 0.135};
static const double RR_LIGHT[17] = {0, 0.0001, 0.0003, 0.0007, 0.0014, 0.0028, 0.0055, 0.011, 0.020, 0.031, 0.040, 0.046, 0.050, 0.050, 0.046, 0.040, 0.034};
// Spray and pressure drag once a hull is up and planing, as a drag coefficient on its wetted area (friction itself is
// about 0.003). By kind of hull; a class can carry its own in hull.planeDrag.
static const double PD_DINGHY = 0.0031, PD_DINGHY_SEMI = 0.0048, PD_KEEL = 0.0013, PD_KEEL_SEMI = 0.0010, PD_CAT = 0.0020;
static double rrBase(double fn, double sr) {
  double h = interp(RR_FN, RR_HEAVY, 17, fn), l = interp(RR_FN, RR_LIGHT, 17, fn);
  double t = (sr - 5.0) / 2.5;  // 0 heavy, 1 light
  // geometric interpolation (resistance falls roughly exponentially with slenderness)
  if (h <= 0 || l <= 0) return 0;
  double v = h * std::pow(l / h, clampd(t, -0.4, 1.6));
  return v;
}

double windAtHeight(double tws10, double z) {
  const double z0 = 0.0005;  // open-water roughness length
  z = std::max(0.5, z);
  return tws10 * std::log(z / z0) / std::log(10.0 / z0);
}

// ---------------- foils ----------------
static double liftSlope(double ar) { return 2 * PI * ar / (2 + std::sqrt(ar * ar + 4)); }  // Helmbold, per rad
struct FoilOut { double cl, cd; bool stalled; };
static FoilOut foilCoef(double alpha, double ar, double cd0) {
  double a = std::fabs(alpha), as = (10 + 8 / std::max(0.6, ar)) * D2R, k = liftSlope(ar), cl, cd;
  bool st = a > as;
  if (!st) cl = k * a;
  else { double cls = k * as; cl = cls * (0.62 + 0.38 * std::exp(-(a - as) / 0.12)); cl *= std::max(0.0, std::cos(std::max(0.0, a - 0.9))); }
  cd = cd0 + cl * cl / (PI * ar * 0.9) + (st ? 1.1 * std::pow(std::sin(a - as), 2) + 0.05 : 0);
  return {sgn(alpha) * cl, cd, st};
}

// ---------------- boat database ----------------
static std::map<std::string, BoatSpec> g_specs;
static std::vector<std::string> g_ids;
static std::map<std::string, std::string> g_alias;
static bool g_loaded = false;

static SailType sailTypeOf(const std::string& s) {
  if (s == "lateen") return SailType::Lateen; if (s == "sprit") return SailType::Sprit; if (s == "genoa") return SailType::Genoa;
  if (s == "jib") return SailType::Jib; if (s == "asym") return SailType::Asym; if (s == "sym") return SailType::Sym; return SailType::Main;
}

// Derive hull form, appendages, rig geometry, mass distribution, stability and inertia from the class data.
static void derive(BoatSpec& S) {
  bool dinghy = S.group == "dinghy", cat = S.hulls == 2, big = S.isBig();
  double volT = S.mass / RHO_W, volH = volT / S.hulls;
  S.vol = volT;
  S.cm = cat ? 0.78 : dinghy ? 0.70 : 0.68;
  S.bwl = cat ? S.hullBeam * 0.9 : S.beam * (dinghy ? 0.80 : S.hullType == "planing" ? 0.80 : 0.82);
  S.tc = volH / (S.lwl * S.bwl * S.cp * S.cm);
  S.sr = S.lwl / std::cbrt(volH);
  // Delft-series canoe-body wetted area, per hull
  double sc = (1.97 + 0.171 * S.bwl / S.tc) * std::cbrt(0.65 / S.cm) * std::sqrt(volH * S.lwl);
  S.wetted = sc * S.hulls;
  // appendages
  auto foilSetup = [&](FoilSpec& f, bool isRudder) {
    f.area = f.span * f.chord * f.count;
    if (S.keelType == "hull" && !isRudder) {  // catamaran: lateral resistance from the immersed (asymmetric) hulls
      f.span = S.tc + 0.12; f.chord = S.lwl * 0.7; f.area = f.span * f.chord * 1.3; f.ar = 2 * f.span * f.span / (f.span * f.chord) * 1.2;
    } else f.ar = (isRudder ? 1.7 : 2.0) * f.span * f.span / (f.span * f.chord);
    f.depth = S.tc + f.span;
  };
  foilSetup(S.keel, false); foilSetup(S.rudder, true);
  S.rudder.maxAngle = dinghy || cat ? 38 : 34;
  double bulbWet = 0;
  if (S.keelType == "bulb" && S.ballast > 0) {
    double vb = S.ballast * 0.7 / 11340.0, d = std::cbrt(vb * 4 / (PI * 6.0)), L = 6 * d;
    bulbWet = PI * d * L * 0.75;
  }
  S.wettedApp = 2.04 * (S.keel.area + S.rudder.area) + bulbWet;
  if (S.keelType == "hull") S.wettedApp = 2.04 * S.rudder.area;
  S.draft = std::max(S.draft, S.keel.depth);
  // ---- rig geometry (x measured from mid-LWL, + forward) ----
  double bowX = S.loa / 2, boomH = dinghy ? 0.7 : cat ? 0.45 : big ? 1.35 : 0.95;
  double mastFromBow = S.rig == "sloop" ? std::max(S.J * 1.02, S.loa * 0.3) : S.rig == "lateen" ? S.loa * 0.24 : S.rig == "sprit" ? 0.35 : S.loa * 0.22;
  if (cat) mastFromBow = S.loa * 0.45;
  double mastX = bowX - mastFromBow;
  S.main.mastX = mastX;
  if (S.rig == "lateen") {
    S.main.luff = 4.6; S.main.foot = 4.4; S.main.ce = 1.75; S.main.ceX = mastX - 1.0; S.main.minAngle = 9; S.main.maxAngle = 88;
    // effective aspect ratio as for the other mainsails (2 h^2 / area x 0.8, the sea surface mirroring the sail): the yard
    // carries the peak about 3.8 m above the boom
    S.main.ar = 2 * 3.8 * 3.8 / S.main.area * 0.8;
  } else if (S.rig == "sprit") {
    S.main.luff = S.P; S.main.foot = S.E; S.main.ce = 1.05; S.main.ceX = mastX - 0.7; S.main.minAngle = 8; S.main.maxAngle = 88;
    S.main.ar = 2 * std::pow(std::max(S.mastHeight, S.P), 2) / S.main.area * 0.8;   // the sprit holds the peak about level with the masthead
  } else {
    S.main.luff = S.P; S.main.foot = S.E; S.main.ce = boomH + 0.39 * S.P; S.main.ceX = mastX - 0.38 * S.E;
    S.main.minAngle = dinghy ? (S.rig == "cat" ? 7 : 3) : cat ? 2 : 2; S.main.maxAngle = dinghy || cat ? 88 : 80;
    S.main.ar = 2 * S.P * S.P / S.main.area * 0.8;
  }
  S.main.present = true;
  if (S.jib.present) {
    bool gen = S.jib.type == SailType::Genoa;
    S.jib.luff = std::sqrt(S.I * S.I + S.J * S.J) * 0.95; S.jib.foot = S.J * (gen ? 1.45 : 1.0) * 0.95;
    S.jib.tackX = bowX - 0.08; S.jib.ce = 0.39 * S.I; S.jib.ceX = S.jib.tackX - 0.38 * S.jib.foot;
    S.jib.minAngle = gen ? 10 : dinghy ? 11 : 9; S.jib.maxAngle = 55;
    S.jib.ar = 2 * S.jib.luff * S.jib.luff / S.jib.area * (gen ? 0.7 : 0.8);
  }
  if (S.kite.present) {
    bool sym = S.kite.type == SailType::Sym;
    S.kite.tackX = sym ? mastX + S.J * 0.95 : bowX + S.bowsprit;
    S.kite.luff = std::sqrt(S.I * S.I + std::pow(S.kite.tackX - mastX, 2)) * 0.95; S.kite.foot = std::sqrt(S.kite.area) * 1.05;
    S.kite.ce = 0.55 * S.I; S.kite.ceX = (S.kite.tackX + mastX) / 2;
    S.kite.minAngle = sym ? 30 : 22; S.kite.maxAngle = sym ? 168 : 115; S.kite.ar = 1.6;
  }
  // ---- masses and vertical positions (z up from waterline) ----
  double rigK = dinghy ? 0.25 : cat ? 0.3 : big ? 0.65 : 0.5;
  double rigMass = rigK * S.mastHeight * S.mastHeight, zRig = S.freeboard + 0.42 * S.mastHeight;
  double gear = S.mass - S.boatMass - S.crewMass;
  double mShell = std::max(S.boatMass * 0.25, S.boatMass - S.ballast - (dinghy ? 0 : rigMass)), zShell = (dinghy ? 0.18 : 0.35) * S.freeboard;
  double zBal = -(S.tc + S.keel.span * (S.keelType == "bulb" ? 0.93 : 0.55));
  double mH = mShell + S.ballast + (dinghy ? 0 : rigMass) + gear;
  S.zGhull = (mShell * zShell + S.ballast * zBal + (dinghy ? 0 : rigMass) * zRig + gear * 0.1 * S.freeboard) / mH;
  if (dinghy || cat) S.zGhull = (S.boatMass * zShell + rigMass * zRig + gear * 0.1) / (S.boatMass + gear);  // dinghy boatMass is hull only; rig in gear
  S.zB = -0.38 * S.tc;
  double cw = 0.52;  // transverse waterplane inertia coefficient (I_T = cw/12 * Lwl * Bwl^3)
  S.BM = cat ? 2 * (S.lwl * S.bwl * 0.7) * std::pow(S.hullSep / 2, 2) / volT : cw * S.lwl * std::pow(S.bwl, 3) / 12 / volT;
  S.deckEdge = std::atan2(S.freeboard + S.tc * 0.5, S.beam * 0.5);
  S.zCrew = dinghy ? S.freeboard * 0.8 : cat ? 0.6 : S.freeboard + 0.25;
  double zG = (mH * S.zGhull + S.crewMass * S.zCrew) / S.mass;
  S.gm = S.zB + S.BM - zG;
  S.capsize = cat ? 80 : dinghy ? 62 : 999;
  // ---- inertia, added mass, damping ----
  double r2 = std::pow(0.24 * S.loa, 2);
  // yaw inertia: hull, rig and keel spread along the boat (gyradius 0.24 Loa); the crew sit together near the pivot
  // (gyradius ~0.1 Loa) - in a dinghy they are more than half the weight, which is why it spins so much more readily
  S.Iz = (S.mass - S.crewMass) * r2 + S.crewMass * std::pow(0.10 * S.loa, 2) + (cat ? S.mass * std::pow(S.hullSep / 2, 2) * 0.6 : 0);
  double crewArm = std::max(std::fabs(S.hikeMax), 0.3);
  S.Ix = mShell * std::pow(0.3 * S.beam, 2) + rigMass * zRig * zRig + S.ballast * zBal * zBal + S.crewMass * (crewArm * crewArm * 0.6 + S.zCrew * S.zCrew) +
         (cat ? S.boatMass * std::pow(S.hullSep / 2, 2) : 0);
  S.Ix *= 1.25;  // added inertia in roll
  S.addSurge = 0.06; S.addSway = dinghy ? 0.45 : cat ? 0.5 : 0.75; S.addYaw = dinghy ? 0.3 : 0.45;
  double K = GRAV * S.mass * std::max(0.2, std::min(S.gm, cat ? 1.0 : 3.0)) + GRAV * S.crewMass * crewArm * 2;
  S.rollDamp = 2 * 0.2 * std::sqrt(K * S.Ix);
  S.lateralHull = 1;
  S.eyeH = S.freeboard + (dinghy ? 0.62 : 0.95);
}

bool loadBoats(const std::string& path) {
  json J;
  try { J = json::parse(readFile(path)); } catch (...) { return false; }
  g_specs.clear(); g_ids.clear(); g_alias.clear();
  for (auto& e : J["boats"]) {
    BoatSpec S;
    S.id = e["id"]; S.name = e.value("name", S.id); S.desc = e.value("desc", ""); S.group = e.value("group", "keelboat");
    S.klass = S.group == "dinghy" ? "Dinghy" : S.group == "keelboat" ? "One-design keelboat" : S.group == "bigboat" ? "Racer-cruiser" : S.group == "offshore" ? "Offshore racer" : "Catamaran";
    for (auto& a : e.value("aliases", json::array())) S.aliases.push_back(a);
    auto& h = e["hull"]; auto& c = e["crew"]; auto& rg = e["rig"]; auto& f = e["foils"];
    S.hullType = h.value("type", "displacement"); S.loa = h["loa"]; S.lwl = h["lwl"]; S.beam = h["beam"]; S.freeboard = h["freeboard"]; S.cp = h.value("cp", 0.55);
    S.hulls = h.value("hulls", 1); S.hullSep = h.value("hullSep", 0.0); S.hullBeam = h.value("hullBeam", 0.0);
    {  // (the group is read further down; the JSON has it already)
      std::string grp = e.value("group", std::string("keelboat")); bool din = grp == "dinghy", cat2 = S.hulls == 2;
      double pd = cat2 ? PD_CAT : din ? (S.hullType == "planing" ? PD_DINGHY : PD_DINGHY_SEMI) : S.hullType == "planing" ? PD_KEEL : S.hullType == "semi" ? PD_KEEL_SEMI : 0.0;
      S.planeDrag = h.value("planeDrag", pd);
      if (const char* ev = std::getenv("LFX_PD")) S.planeDrag *= std::atof(ev);   // (for tuning with tools/vpp: scales it)
    }
    S.boatMass = h["boatMass"]; S.ballast = h.value("ballast", 0.0); S.mass = h["sailingMass"]; S.draft = h.value("draft", 1.0);
    S.crew = c["n"]; S.crewMass = c["mass"]; S.trapeze = c.value("trapeze", 0); S.hikeMin = c["hikeMin"]; S.hikeMax = c["hikeMax"];
    S.rig = rg.value("type", "sloop");
    auto num = [](const json& j, const char* k) { return j.contains(k) && j[k].is_number() ? j[k].get<double>() : 0.0; };
    S.I = num(rg, "I"); S.J = num(rg, "J"); S.P = num(rg, "P"); S.E = num(rg, "E"); S.mastHeight = num(rg, "mast"); S.bowsprit = num(rg, "bowsprit");
    S.main.area = num(rg, "main"); S.main.type = sailTypeOf(S.rig == "lateen" ? "lateen" : S.rig == "sprit" ? "sprit" : "main");
    if (num(rg, "jib") > 0) { S.jib.present = true; S.jib.area = num(rg, "jib"); S.jib.type = sailTypeOf(rg.value("jibKind", std::string("jib")) == "genoa" ? "genoa" : "jib"); }
    if (num(rg, "kite") > 0) { S.kite.present = true; S.kite.area = num(rg, "kite"); S.kiteType = rg.value("kiteType", std::string("sym")); S.kite.type = sailTypeOf(S.kiteType); }
    auto& k = f["keel"]; S.keelType = k.value("type", "fin"); S.keel.span = k["span"]; S.keel.chord = k["chord"]; S.keel.x = k.value("x", 0.0);
    auto& ru = f["rudder"]; S.rudder.span = ru["span"]; S.rudder.chord = ru["chord"]; S.rudder.x = ru["x"]; S.rudder.count = ru.value("count", 1);
    if (S.keelType == "hull") S.keel.count = 1;
    if (e.contains("waterBallast")) { S.waterBallast = e["waterBallast"].value("perSide", 0.0); S.wbArm = e["waterBallast"].value("arm", 0.0); }
    if (e.contains("hydrofoils")) { auto& hf = e["hydrofoils"]; S.foilArea = hf.value("area", 0.0); S.foilArm = hf.value("arm", 0.0); S.foilCL = hf.value("cl", 0.3); }
    auto& rt = e["rating"]; S.phrf = num(rt, "phrf"); S.dpn = num(rt, "dpn"); S.gph = num(rt, "gph");
    auto& rd = e["render"]; S.color = rd.value("color", 0xffffffu); S.deckColor = rd.value("deck", 0xddddddu); S.sailColor = rd.value("sail", 0xf4f2ecu); S.eyeX = rd.value("eyeX", -1.0);
    if (e.contains("cal")) { auto& cl = e["cal"]; S.cal.rrLow = cl.value("rrLow", 1.0); S.cal.rrHigh = cl.value("rrHigh", 1.0); S.cal.sail = cl.value("sail", 1.0); S.cal.kite = cl.value("kite", 1.0); S.cal.rms = cl.value("rms", -1.0); }
    derive(S);
    g_ids.push_back(S.id); g_alias[S.id] = S.id;
    for (auto& a : S.aliases) g_alias[a] = S.id;
    g_specs[S.id] = S;
  }
  g_loaded = !g_specs.empty();
  return g_loaded;
}
static void ensureLoaded() {
  if (g_loaded) return;
  if (!loadBoats(dataPath("boats.json"))) { std::fprintf(stderr, "lfx: could not load data/boats.json\n"); std::abort(); }
}
std::string canonicalBoatId(const std::string& id) { ensureLoaded(); auto it = g_alias.find(id); return it == g_alias.end() ? g_ids.front() : it->second; }
const BoatSpec& boatSpec(const std::string& id) { ensureLoaded(); return g_specs.at(canonicalBoatId(id)); }
BoatSpec& mutableBoatSpec(const std::string& id) { ensureLoaded(); return g_specs.at(canonicalBoatId(id)); }
const std::vector<std::string>& boatIds() { ensureLoaded(); return g_ids; }

Boat::Boat(const std::string& specId) : spec(&boatSpec(specId)) {}

// ---------------- automation ----------------
// Optimal angle of attack for a sail at a given apparent wind angle: maximise drive minus a heel penalty.
// A soft sail cannot be feathered below the angle at which its entry lines up with the flow: the luff lifts and backwinds.
// That angle grows with the camber (a full sail needs a wider angle of attack than a flat one), which is why flattening is
// what lets a boat be sailed at a small angle of attack - high lift/drag - when it is overpowered. (Marchaj, Sail Performance)
// Twist spreads the angle of attack up the sail (the head sits at a smaller angle than the foot), so a twisted sail starts to
// luff aloft while the mean angle is still large: it cannot be feathered as finely as a sail with a firm leech.
static inline double luffOnset(double fl, double tw) { return 2.0 + 7.0 * fl + 6.0 * tw; }
static inline void camberCoef(double alpha, double fl, double tw, double& cl, double& cd) {
  cl *= (0.55 + 0.45 * fl) * (1 - 0.15 * tw);
  cd *= 0.75 + 0.25 * fl;                       // profile drag grows with camber
  double x = alpha / luffOnset(fl, tw);
  if (x < 1) { x = std::max(0.0, x); cl *= std::pow(x, 0.7); cd += 0.05 * (1 - x); }   // the front of the sail lifts: less lift, a little flutter drag
}
// Sheeting angle of attack that maximises drive less a penalty on the heeling force, for the sail as it is set (camber, twist):
// includes the induced drag, which is most of the drag of a low-aspect sail close-hauled.
static double optimalAlpha(const SailSpec& sl, double awaDeg, double heelPen, double fl, double tw) {
  SailCoef c = coefFor(sl.type); bool kite = sl.type == SailType::Asym || sl.type == SailType::Sym;
  double a = awaDeg * D2R, best = 15, bestV = -1e9, arE = std::max(0.5, sl.ar * (kite ? 1 : 1 - 0.25 * tw));
  for (double al = 3; al <= 40; al += 0.5) {
    double cl = interp(SAIL_A, c.cl, 18, al) * c.clK, cd = interp(SAIL_A, c.cd, 18, al) + c.cdAdd;
    if (!kite) camberCoef(al, fl, tw, cl, cd);
    cd += cl * cl / (PI * arE);
    double drive = cl * std::sin(a) - cd * std::cos(a), heel = cl * std::cos(a) + cd * std::sin(a);
    double v = drive - heelPen * heel;
    if (v > bestV) { bestV = v; best = al; }
  }
  return best;
}
double Boat::heelTarget() const {
  const BoatSpec& S = *spec; double ta = std::fabs(twa()) * R2D;
  if (S.isCat()) return ta < 70 ? 7 : ta < 120 ? 6 : 0;  // fly a hull a little, flat downwind
  if (S.isDinghy()) return ta < 70 ? 6 : ta < 120 ? 4 : 2;
  double up = S.group == "bigboat" || (S.isBig() && S.hullType != "planing") ? 20 : S.hullType == "planing" ? 15 : 18;
  return ta < 70 ? up : ta < 120 ? up * 0.7 : 6;
}
void Boat::autoTrim(double dt, double heelTarget, double skillErr) {
  const BoatSpec& S = *spec;
  double heel = -phi * (mainSide ? mainSide : tack()) * R2D;  // heel to leeward, deg
  double awaD = std::fabs(awa) * R2D;
  // depower state: flatten first, then twist, then ease the sheet (penalty in the alpha optimiser)
  bool crewMaxed = hike > 0.93 || S.hikeMax <= 0.3;
  double excess = heel - heelTarget;
  double want = excess > 0 && crewMaxed ? clampd(excess / 9, 0, 1) : excess < -3 ? 0 : -1;
  if (want >= 0) depowerState += clampd(want - depowerState, -0.5 * dt, 0.5 * dt);
  else depowerState = std::max(0.0, depowerState - 0.25 * dt);
  double dp = depowerState;
  {  // depower: flatten (outhaul, cunningham, backstay/mast bend) and feather, then twist (vang/traveller)
    double ta = std::fabs(twa()) * R2D, kn = twsW / KN;
    double flatT = 1 - 0.6 * clampd((dp - 0.12) / 0.45, 0, 1), twistT = 0.25 + 0.7 * clampd((dp - 0.35) / 0.4, 0, 1);
    if (ta > 110) flatT = std::max(flatT, 1.06);                                   // off the wind: outhaul eased, fuller sail
    else if (dp <= 0) flatT = 1.04;                                                // not overpowered: a touch fuller for power
    if (!manualControls) autoControls(dt, flatT, twistT);
  }
  // overpowered: the heeling force is what limits the boat, so the sheets are trimmed for drive per unit of heeling force
  // (a smaller angle of attack) as the sails are flattened, not only once everything else has been used up
  double pen = clampd(dp / 0.8, 0, 1) * 0.9;
  // dinghies and cats near capsize: dump the sheets (ease fast and hard)
  double rate = 0.6 * (0.5 + 0.5 * crewFactor);  // fewer hands: slower trimming after a manoeuvre
  if (S.capsize < 900 && heel > S.capsize - 22) { pen = 2.5 + (heel - (S.capsize - 22)) * 0.5; rate = 2.0; }
  SailControls av = controlsFor(S);
  auto setSheet = [&](const SailSpec& s, double cur, double rate) {
    if (!s.present) return cur;
    bool isM = &s == &S.main, isJ = &s == &S.jib;
    double aT = optimalAlpha(s, awaD, pen, isM ? flat : isJ ? flatJib : 1, isM ? twist : isJ ? twistJib : 0) + skillErr;
    double off = &s == &S.main && av.traveller ? -6 * traveller : &s == &S.jib && av.barber ? -4 * barber : 0;   // traveller/inhauler shift the sheeting angle
    double chord = clampd(awaD - aT, s.minAngle + off, s.maxAngle);
    double v = clampd((chord - s.minAngle - off) / (s.maxAngle - s.minAngle), 0, 1);
    return cur + clampd(v - cur, -rate * dt, rate * dt);
  };
  mainSheet = setSheet(S.main, mainSheet, rate);
  jibSheet = setSheet(S.jib, jibSheet, rate);
  if (S.kite.present) kiteSheet = setSheet(S.kite, kiteSheet, rate);
}
void Boat::autoHike(double dt, double heelTargetDeg, double gain) {
  // keelboat crews sit on the rail whenever the boat heels past a modest angle: heeling further costs speed
  // (the larger heelTarget is the point where the trimmers start to depower). Dinghy targets are already small.
  if (!spec->isDinghy() && !spec->isCat()) { double ta = std::fabs(twa()) * R2D; heelTargetDeg = std::min(heelTargetDeg, ta < 70 ? 8.0 : ta < 120 ? 6.0 : 3.0); }
  int ws = mainSide ? mainSide : tack();
  double heelToLee = -phi * ws;
  double err = heelToLee * R2D - heelTargetDeg + p * -ws * R2D * 0.5;
  hike = clampd(hike + clampd(err * gain, -0.7, 0.7) * dt, 0, 1);
}
void Boat::autoBoard(double dt) {
  autoBallast(dt);
  if (!spec->hasBoard()) { board = 1; return; }
  double ta = std::fabs(twa()) * R2D, want = ta < 75 ? 1.0 : ta < 120 ? 0.6 : 0.35;
  board += clampd(want - board, -0.4 * dt, 0.4 * dt);
}

void Boat::autoBallast(double dt) {
  const BoatSpec& S = *spec; if (S.waterBallast <= 0) { wbFill = 0; return; }
  double ta = std::fabs(twa()) * R2D, kn = twsW / KN; int ws = tack();
  double want = (ta < 125 && kn > 7) ? ws * clampd((kn - 7) / 5, 0, 1) : 0;   // windward tank, more as it breezes up
  double rate = 1.0 / 70 * (0.6 + 0.4 * crewFactor);                            // pumps/gravity transfer: about a minute side to side
  wbFill += clampd(want - wbFill, -rate * dt, rate * dt);
}

// ---------------- sail controls ----------------
// Sources for the control effects: North Sails / Quantum trim guides (outhaul and cunningham flatten and move the draft,
// backstay bends the mast and tightens the forestay, vang/sheet set leech tension, traveller sets the boom angle without
// changing twist, jib lead aft flattens the foot and opens the leech, inhaul narrows the sheeting angle), the ILCA/Laser
// tuning guides (vang bends the unstayed mast in a breeze), Marchaj "Sail Performance" (camber, twist and lift/drag).
static bool hasBackstayRig(const BoatSpec& S) {
  if (S.isDinghy() || S.isCat() || S.rig != "sloop") return false;
  static const char* noBs[] = {"j70", "melges20", "melges24", "viper640"};   // swept-spreader sportboats: no backstay
  for (auto n : noBs) if (S.id == n) return false;
  return true;
}
SailControls controlsFor(const BoatSpec& S) {
  SailControls c;
  bool jib = S.jib.present;
  c.vang = !S.isCat();                              // Hobie 16: loose-footed main, leech set by the sheet
  c.cunningham = true; c.outhaul = true;
  c.traveller = !S.isDinghy() || S.isCat() || S.id == "lightning" || S.id == "thistle" || S.id == "flyingscot" || S.id == "snipe" || S.id == "comet";
  c.backstay = hasBackstayRig(S);
  c.jibLead = jib; c.barber = jib && (S.id != "optimist");
  if (S.rig == "lateen") { c.vang = false; c.traveller = false; }   // Sunfish: sheet, outhaul and gooseneck position only
  return c;
}
std::vector<SailCtlItem> sailControlItems(Boat& b) {
  SailControls c = controlsFor(*b.spec); std::vector<SailCtlItem> v;
  if (c.vang) v.push_back({"Vang", &b.vang, 0, 1, "eased", "on hard"});
  if (c.cunningham) v.push_back({"Cunningham", &b.cunningham, 0, 1, "off", "on"});
  if (c.outhaul) v.push_back({"Outhaul", &b.outhaul, 0, 1, "eased", "tight"});
  if (c.traveller) v.push_back({"Traveller", &b.traveller, -1, 1, "down", "up"});
  if (c.backstay) v.push_back({"Backstay", &b.backstay, 0, 1, "off", "on"});
  if (c.jibLead) v.push_back({"Jib lead", &b.jibLead, 0, 1, "forward", "aft"});
  if (c.barber) v.push_back({"Jib inhaul", &b.barber, 0, 1, "out", "in"});
  return v;
}
void Boat::sailShape() {
  const BoatSpec& S = *spec; SailControls av = controlsFor(S);
  bool bendy = S.isDinghy() && (S.rig == "cat" || S.rig == "lateen");
  double ts = 1 - clampd(mainSheet / 0.35, 0, 1);                      // mainsheet tension: high when sheeted in hard
  double vg = av.vang ? vang : 0.85 * ts;
  double leech = 0.7 * vg + 0.3 * std::max(vg, ts);
  double cun = av.cunningham ? cunningham : 0, out = av.outhaul ? outhaul : 0.5;
  double bend = bendy ? clampd((vg - 0.8) * 3, 0, 0.6) + 0.4 * cun : av.backstay ? backstay : 0;
  bend = clampd(bend, 0, 1); mastBend = bend; draftFwd = cun;
  double F = 0.45 * std::max(0.0, (out - 0.5) / 0.5) + 0.25 * cun + 0.35 * bend;
  double deep = 0.15 * std::max(0.0, (0.5 - out) / 0.5);
  flat = clampd(1 - 0.6 * std::min(1.0, F) + deep, 0.4, 1.15);
  twist = clampd(0.15 + 0.7 * (1 - leech) + 0.15 * cun + 0.12 * bend, 0, 1);
  if (S.jib.present) {
    double jts = 1 - clampd(jibSheet / 0.35, 0, 1);
    double ft = av.backstay ? backstay : 0.6 * leech, ftBase = av.backstay ? 0.0 : 0.5;   // forestay tension
    double lead = av.jibLead ? jibLead : 0.5;
    flatJib = clampd(1 - 0.5 * std::max(0.0, ft - ftBase) - 0.3 * (lead - 0.5), 0.4, 1.15);
    twistJib = clampd(0.25 + 0.5 * (lead - 0.5) + 0.25 * (1 - jts), 0, 1);
  } else { flatJib = flat; twistJib = twist; }
}
void Boat::autoControls(double dt, double flatT, double twistT) {
  const BoatSpec& S = *spec; SailControls av = controlsFor(S);
  double ta = std::fabs(twa()) * R2D, kn = twsW / KN; bool up = ta < 80;
  // the crew's preferred settings, then a few passes of coordinate search towards the target shape
  double pref[7] = {up ? 0.7 : 0.35, 0.0, up ? 0.5 : 0.3, up && kn < 8 ? 0.3 : 0.0, up ? 0.15 : 0.0, up ? 0.5 : 0.65, up ? 0.4 : 0.0};
  double* ctl[7] = {&vang, &cunningham, &outhaul, &traveller, &backstay, &jibLead, &barber};
  bool on[7] = {av.vang, av.cunningham, av.outhaul, av.traveller, av.backstay, av.jibLead, av.barber};
  double cur[7]; for (int k = 0; k < 7; k++) cur[k] = *ctl[k];
  auto cost = [&]() {
    sailShape();
    double c = std::pow(flat - flatT, 2) * 4 + std::pow(twist - twistT, 2) * 4;
    if (S.jib.present) c += std::pow(flatJib - flatT, 2) * 3 + std::pow(twistJib - twistT, 2) * 3;
    for (int k = 0; k < 7; k++) if (on[k]) c += 0.01 * std::pow(*ctl[k] - pref[k], 2);
    return c;
  };
  double best = cost();
  for (int pass = 0; pass < 3; pass++) for (int k = 0; k < 7; k++) {
    if (!on[k]) continue;
    double lo = k == 3 ? -1 : 0;
    for (double d : {0.1, -0.1, 0.03, -0.03}) {
      double old = *ctl[k]; *ctl[k] = clampd(old + d, lo, 1);
      double c = cost(); if (c < best - 1e-7) best = c; else *ctl[k] = old;
    }
  }
  // crews pull strings at human speed
  double rate = 0.6 * (0.5 + 0.5 * crewFactor) * dt;
  for (int k = 0; k < 7; k++) { double want = on[k] ? *ctl[k] : cur[k]; *ctl[k] = cur[k] + clampd(want - cur[k], -rate, rate); }
  sailShape();
}

// ---------------- dynamics ----------------
void Boat::step(double dt, double hs) {
  const BoatSpec& S = *spec;
  const Calibration& C = S.cal;
  t += dt;
  if (capsized) {
    capsizeT += dt; u *= 1 - 0.8 * dt; v *= 1 - 0.8 * dt; r *= 1 - 2 * dt; kiteDeploy = std::max(0.0, kiteDeploy - dt);
    integratePos(dt); return;
  }
  sailShape();
  V2 f = fwd(), s = stb();
  double gvx = u * f.x + v * s.x + curX, gvz = u * f.z + v * s.z + curZ;  // velocity over ground
  double cphi = std::cos(phi), sphi = std::sin(phi);
  double tws10 = std::hypot(windX, windZ);
  double wdx = tws10 > 1e-6 ? windX / tws10 : 0, wdz = tws10 > 1e-6 ? windZ / tws10 : 0;
  // apparent wind at height h above waterline, in the boat frame, heel-corrected (Kerwin) and including roll motion
  auto apparent = [&](double h, double& fromF, double& fromSe, double& V, double rollCouple = 1.0) {
    double w = windAtHeight(tws10, h * std::max(0.3, cphi));
    double ax = wdx * w - gvx, az = wdz * w - gvz;
    fromF = -(ax * f.x + az * f.z);
    double fromS = -(ax * s.x + az * s.z);
    fromSe = fromS * cphi + p * h * rollCouple;
    V = std::hypot(fromF, fromSe);
  };
  double FX = 0, FY = 0, MZ = 0, MX = 0;  // MX: roll moment (+ heels to starboard)
  dbgFx[0] = 0;
  bool kiteActive = S.kite.present && kiteDeploy > 0.05;
  {  // reported apparent wind at the mainsail centre of effort
    double fF, fS, V; apparent(S.freeboard + S.main.ce, fF, fS, V); aws = V; awa = std::atan2(fS, fF);
  }
  double awaDeg = std::fabs(awa) * R2D; int side = awa >= 0 ? 1 : -1;
  double driveSum = 0, sideSum = 0, clSum = 0;
  // sailSide: which side the wind is on for this sail (+1 starboard). Sails stay on their side until the wind
  // crosses the bow (tack) or gets far enough by the lee (gybe): no flip-flopping dead downwind.
  auto sailForce = [&](const SailSpec& sl, double sheet, double& alphaOut, double areaMul, double blanket, bool isKite, int& sailSide, double gybeLee) {
    bool isMain = &sl == &S.main, isJib = &sl == &S.jib;
    double fl = isMain ? flat : flatJib, tw = isMain ? twist : twistJib;
    SailControls av = controlsFor(S);
    double minA = sl.minAngle - (isJib && av.barber ? 4 * barber : 0);         // inhauler: tighter sheeting angle
    double travOff = isMain && av.traveller ? 6 * traveller : 0;                // traveller to windward: boom nearer the centreline
    double h = S.freeboard + sl.ce * (1 - 0.12 * tw * (isKite ? 0 : 1));
    double fF, fS, V; apparent(h, fF, fS, V, isKite ? 0.3 : 1.0);  // a free-flying kite only partly follows the mast's roll
    double aSigned = std::atan2(fS, fF) * R2D;
    int ws = aSigned >= 0 ? 1 : -1;
    // which side the sail sets on follows the steady flow (wind and boat speed), not the rocking of the mast: otherwise
    // a boat drifting in a calm flips the boom (and the crew with it) every half roll and pumps itself into a sustained rock
    double fF0, fS0, V0; apparent(h, fF0, fS0, V0, 0.0);
    double a0 = std::atan2(fS0, fF0) * R2D; int ws0 = a0 >= 0 ? 1 : -1;
    if (sailSide == 0) sailSide = ws0;
    if (ws0 != sailSide && V0 > 0.6) {
      double fa = std::fabs(a0);
      if (fa < 100 || 180 - fa > gybeLee) sailSide = ws0;  // tacked, or gybed (crash gybe if by the lee too far)
    }
    int sd = sailSide;
    double aDeg = ws == sd ? std::fabs(aSigned) : 360 - std::fabs(aSigned);  // > 180: sailing by the lee
    // wind ahead of the beam on the "wrong" side is not by the lee: the bow has just come through the wind (or the mast is
    // rolling through it) and the sail has not filled on the new side yet - it shakes, it is not a plate set square to the wind
    bool aback = ws != sd && std::fabs(aSigned) < 90;
    if (aback) aDeg = 0;
    double lim = isKite ? sl.minAngle + sheet * (sl.maxAngle - sl.minAngle) : std::max(0.0, minA + sheet * (sl.maxAngle - sl.minAngle) - travOff);
    double ang = std::min(aDeg, lim), alpha = std::min(180.0, aDeg - ang); alphaOut = alpha;
    SailCoef co = coefFor(sl.type);
    double cl = interp(SAIL_A, co.cl, 18, alpha) * co.clK, cd = interp(SAIL_A, co.cd, 18, alpha) + co.cdAdd;
    if (aback || (ang >= aDeg - 0.01 && aDeg < lim)) { cl = 0; cd = 0.12 + 0.05 * std::sin(t * 25); }  // luffing / flogging: a flapping sail is draggy (flag-like Cd ~0.1-0.15 on its area)
    if (!isKite) {
      // a main behind a headsail works in the jib's slot flow: the mast wake and leading-edge separation matter less
      // than on an unstayed cat rig (whose coefficients come from Flay's Laser wind-tunnel tests)
      if (&sl == &S.main && S.jib.present) cd = 0.03 + (cd - 0.03) * lerpd(0.72, 1.0, smooth(25, 45, alpha));
      camberCoef(alpha, fl, tw, cl, cd);
      if (isMain && S.jib.present && av.barber) cl *= 1 - 0.04 * barber * (1 - smooth(60, 90, aDeg));   // a jib sheeted inboard backwinds the main
      // entry/mast interference: sails stop working at small apparent angles (later for unstayed cat rigs);
      // cunningham pulls the draft forward: a rounder entry, a wider groove but a little less pointing
      double a0 = (S.rig == "sloop" ? 10 : 14) + (isMain ? 1.5 * draftFwd : 0), a1 = (S.rig == "sloop" ? 22 : 28) + (isMain ? 1.5 * draftFwd : 0);
      double tt = clampd((aDeg - a0) / (a1 - a0), 0, 1); cl *= tt * tt * (3 - 2 * tt);
      // unstayed bendy masts (ILCA/Laser, Finn, RS Aero, Melges 14) and the Sunfish lateen spars: the rig bends and the leech twists off as the
      // apparent wind builds, flattening the sail automatically - about 15% less lift at 20 kn apparent
      if ((S.rig == "cat" || S.rig == "lateen") && S.isDinghy()) { double ex = std::max(0.0, V - 6.0); cl /= 1 + 0.0095 * ex * ex; }
    }
    cl *= blanket * (isKite ? C.kite : C.sail); cd *= std::max(0.35, blanket);
    if (!isKite && !S.kite.present) cd *= lerpd(1.0, C.kite, smooth(95, 150, aDeg));  // no-kite classes: 'kite' factor calibrates running drag
    double arE = sl.ar * (isKite ? 1 : (1 - 0.25 * tw));
    cd += cl * cl / (PI * arE);
    double q = 0.5 * RHO_A * V * V, area = sl.area * areaMul;
    // force directions in the heeled sail plane: flow (unit, towards which air moves) and lift (perpendicular, to leeward)
    double flF = V > 1e-4 ? -fF / V : 0, flS = V > 1e-4 ? -fS / V : 0;
    // lift is perpendicular to the flow, on the side the chord lies (sail on the leeward side, chord luff->leech)
    double chordDir = (180 + sd * ang) * D2R, flowDir = std::atan2(flS, flF);
    double dd = wrapPi(chordDir - flowDir);
    double lx = dd < 0 ? -flS : flS, ly = dd < 0 ? flF : -flF;
    double FL = q * area * cl, FD = q * area * cd;
    double fx = FL * lx + FD * flF, fsail = FL * ly + FD * flS;  // fsail: perpendicular to the mast in the heeled plane
    dbgFx[0] += fx; FX += fx; FY += fsail * cphi; MX += fsail * h; MZ += sl.ceX * fsail * cphi - fx * h * sphi;
    driveSum += fx; sideSum += fsail; clSum += cl * area;
    return -sd * ang;
  };
  double runBlanket = clampd((awaDeg - 125) / 45, 0, 1);
  boomAngle = sailForce(S.main, mainSheet, alphaMain, 1, 1, false, mainSide, 16);
  if (S.jib.present) jibAngle = sailForce(S.jib, kiteActive ? 0.2 : jibSheet, alphaJib, kiteActive ? 0.25 : 1, 1 - 0.7 * runBlanket, false, jibSide, 4);
  if (S.kite.present) {
    if (kiteActive) {
      bool sym = S.kite.type == SailType::Sym;
      double eff = kiteDeploy * (sym ? 0.15 + 0.85 * smooth(55, 80, awaDeg) : 0.15 + 0.85 * smooth(32, 50, awaDeg));
      if (!sym) eff *= 1 - 0.55 * smooth(150, 178, awaDeg);  // an asymmetric can't be projected dead downwind: it collapses behind the main
      kiteAngle = sailForce(S.kite, kiteSheet, alphaKite, eff, 1, true, kiteSide, sym ? 30 : 12);
    } else alphaKite = 0;
    kiteDeploy = clampd(kiteDeploy + (kiteUp ? 0.35 : -0.5) * (0.45 + 0.55 * crewFactor) * dt, 0, 1);  // short-handed sets and drops are slower
  }
  sailCL = S.main.area > 0 ? clSum / (S.main.area + (S.jib.present ? S.jib.area : 0)) : 0;
  // windage: hull, crew, mast (at ~half mast height)
  {
    double fF, fS, V; apparent(S.freeboard + S.mastHeight * 0.4, fF, fS, V);
    double q = 0.5 * RHO_A * V * V, flF = V > 1e-4 ? -fF / V : 0, flS = V > 1e-4 ? -fS / V : 0;
    // topsides: a yawed slender body - beam-on and bow-on areas combine as sin^2 / cos^2 of the wind angle, and bow-on the
    // hull is a faired shape (drag coefficient ~0.35 on beam x freeboard against ~0.5 on length x freeboard beam-on)
    double hullA = S.freeboard * (S.loa * 0.65 * flS * flS + S.beam * 0.44 * flF * flF) * (S.isCat() ? 0.6 : 1);
    double crewA = 0.25 * S.crew * std::pow(clampd(S.crewMass / std::max(1, S.crew) / 80.0, 0.3, 1.5), 2.0 / 3),   /* a 45 kg child presents less area than an adult */ mastA = (0.008 * S.loa + 0.03) * S.mastHeight * 0.6;  // mast partly inside the sail's own flow
    // sleeved or laced single sails (ILCA, Finn, Sunfish, Optimist): the spar is the sail's leading edge and its drag is
    // already in the sail coefficients (Flay's Laser wind-tunnel data; the lateen/sprit spar allowance)
    if (!S.jib.present && S.isDinghy()) mastA = 0;
    double Fh = q * (hullA * 0.8 + crewA * 1.0), Fm = q * mastA * 1.0;
    dbgFx[1] = (Fh + Fm) * flF; FX += (Fh + Fm) * flF; FY += (Fh + Fm) * flS * cphi;
    MX += Fh * flS * S.freeboard * 0.7 + Fm * flS * (S.freeboard + S.mastHeight * 0.5);
    // bow windage blows the bow off: the yawing moment of a slender body in a cross wind goes with sin x cos of the wind
    // angle (it is not the drag area times an arm), so it is already strong a few degrees off head to wind
    double bowA = S.freeboard * S.loa * 0.65 * std::fabs(flS) * (S.isCat() ? 0.6 : 1);
    MZ += -side * q * bowA * 0.25 * S.loa * std::max(0.0, std::cos(awa)) * clampd(1.2 - std::fabs(u) / 1.5, 0, 1);
  }
  drive = driveSum; this->side = sideSum;
  // ---------------- hydrodynamics ----------------
  double au = std::fabs(u), U = std::hypot(u, v);
  double Fn = au / std::sqrt(GRAV * S.lwl);
  double volH = S.vol / S.hulls;
  double Fv = au / std::sqrt(GRAV * std::cbrt(volH));
  double planeK = S.hullType == "planing" ? 0.32 : S.hullType == "semi" ? 0.14 : S.isCat() ? 0.10 : 0.0;
  double lift = planeK * smooth(1.3, 3.4, Fv);
  // lifting foil (leeward one in the water): vertical lift carries some weight and adds righting moment
  double foilLv = 0;
  if (S.foilArea > 0) {
    double imm = clampd(std::fabs(phi) * R2D / 8, 0.3, 1.0);   // the leeward foil digs in as she heels
    foilLv = 0.5 * RHO_W * au * au * S.foilArea * S.foilCL * imm;
    foilLv = std::min(foilLv, 0.25 * S.mass * GRAV);
    lift = std::min(0.6, lift + 0.6 * foilLv / (S.mass * GRAV));
  }
  double wbMass = S.waterBallast * std::fabs(wbFill), massK = 1 + wbMass / S.mass;
  planing = planeK > 0 ? lift / planeK : 0;
  double heelA = std::fabs(phi);
  double kh = S.isDinghy() ? 0.9 : S.hullType == "planing" ? 0.5 : 0.3;
  double heelFac = 1 + kh * heelA * heelA;
  // sailing over-heeled costs more than the canoe body says: asymmetric heeled waterlines, immersed transom and chines,
  // the board/keel losing effective span. Past ~7 deg for dinghies and ~15 deg for keelboats the drag climbs quickly.
  double heelX = S.isCat() ? 0.0 : S.isDinghy() ? 7.0 * std::pow(std::max(0.0, heelA - 0.12), 2) : 3.0 * std::pow(std::max(0.0, heelA - 0.26), 2);
  double calRr = lerpd(C.rrLow, C.rrHigh, smooth(0.28, 0.5, Fn));
  double Rf, Rr;
  if (S.isCat()) {
    // weight shared between hulls; flying the windward hull puts it all on the leeward one
    double wL = 0.5 + 0.5 * flyHull, wW = 1 - wL;
    auto hullR = [&](double w, double& rf, double& rr) {
      if (w < 0.02) { rf = rr = 0; return; }
      double vh = S.vol * w, sr = S.lwl / std::cbrt(vh), fn = Fn;
      double sw = S.wetted / 2 * std::sqrt(w / 0.5) * (1 - 0.4 * lift);
      double Re = std::max(1e4, au * S.lwl * 0.7 / NU_W), Cf = 0.075 / std::pow(std::log10(Re) - 2, 2);
      rf = 0.5 * RHO_W * u * u * sw * Cf * 1.08;
      rr = S.mass * w * GRAV * rrBase(fn, sr) * (1 - lift);
    };
    double rf1, rr1, rf2, rr2; hullR(wL, rf1, rr1); hullR(wW, rf2, rr2);
    Rf = rf1 + rf2; Rr = (rr1 + rr2) * calRr;
    // the loaded leeward hull drags more than the light windward one: lee helm as the windward hull lifts
    MZ += sgn(phi) * ((rf1 + rr1 * calRr) - (rf2 + rr2 * calRr)) * S.hullSep / 2 * sgn(u);
  } else {
    double Re = std::max(1e4, au * S.lwl * 0.7 / NU_W), Cf = 0.075 / std::pow(std::log10(Re) - 2, 2);
    double Sw = S.wetted * (1 - 0.55 * lift) * (1 + 0.1 * heelA * heelA);
    Rf = 0.5 * RHO_W * u * u * Sw * Cf * 1.08;
    Rr = S.mass * GRAV * rrBase(Fn, S.sr) * (1 - lift) * (1 - lift) * calRr * heelFac * massK * massK;
    Rf *= 1 + 0.6 * (massK - 1);
  }
  if (foilLv > 0) {  // foil drag: profile + induced (span ~ 2.5 x chord)
    double qf = 0.5 * RHO_W * au * au; Rf += qf * S.foilArea * 0.008 + (qf > 1 ? foilLv * foilLv / (qf * S.foilArea * PI * 2.5) : 0);
  }
  // added resistance in waves (head/bow seas): peaks when wavelength ~ 1.2 Lwl
  double Raw = 0;
  if (hs > 0.02) {
    double lam = std::max(1.0, seaLp) / S.lwl;
    double sigma = 3 * std::exp(-std::pow((lam - 1.2) / 0.9, 2)) + 0.6 / (1 + lam);  // spectrum-averaged added-resistance coefficient
    double head = std::max(0.0, std::cos(twa()));  // waves travel downwind; beating = head seas
    Raw = RHO_W * GRAV * hs * hs / 16 * S.bwl * S.bwl / S.lwl * sigma * (0.25 + 0.75 * head * head) * clampd(au / 1.5, 0, 1) * S.hulls;
  }
  Rf *= 1 + heelX; Rr *= 1 + heelX;
  // On the plane: the residual-resistance curve falls away past the hump, and friction alone then let small boats run
  // away in a breeze (a Laser at 17 knots in 25, an Optimist at 12 in 20). A planing hull throws spray and carries its
  // weight on a trimmed bottom; both cost about as the square of the speed.
  double Rs = S.planeDrag > 0 ? 0.5 * RHO_W * u * u * S.wetted * S.planeDrag * smooth(1.5, 3.2, Fv) : 0;
  resist = Rf + Rr + Raw + Rs;
  dbgFx[2] = -resist * sgn(u); FX -= resist * sgn(u);
  // foils: keel/centreboard and rudder with local inflow (yaw rate), heel tilt and keel downwash on the rudder
  double ue = std::max(0.08, au), sgnU = u < -0.05 ? -1 : 1;
  double brd = S.hasBoard() ? (0.3 + 0.7 * board) : 1;
  // keel/board + hull as one lifting system: effective span from the waterline (hull end-plate and carry-over),
  // hull contribution centred forward (that, plus heel, is where weather helm comes from)
  double hullLat = S.keelType == "hull" ? 0 : 0.4 * S.lwl * S.tc * S.hulls;
  double kArea = S.keel.area * brd + hullLat;
  double kSpan = (S.keelType == "hull" ? S.keel.span : S.tc + S.keel.span * brd);
  double kAr = std::min(7.0, (S.keelType == "hull" ? S.keel.ar : 2.5 * kSpan * kSpan / kArea));  // hull end-plate + free-surface reflection
  double kX = (S.keel.area * brd * S.keel.x + hullLat * 0.18 * S.lwl) / kArea;
  double kDepth = S.keelType == "hull" ? S.tc * 0.6 : (S.tc * 0.5 + S.keel.span * brd * 0.45);
  double vk = (v + r * kX - p * kDepth) * cphi;  // includes roll motion: the keel sweeps sideways as the boat rolls (roll damping)
  double ak = std::atan2(vk, ue);
  double akE = ak, cfN = 0;
  if (S.keelType == "hull") {
    // boardless catamaran (Hobie 16): the hulls are asymmetric - flat outside, cambered inside - so each lifts towards the
    // other. Level, the two cancel; as the boat heels the load moves to the leeward hull, whose camber then lifts the boat
    // to windward even with no leeway (about 5 deg of zero-lift offset with all the weight on it).
    double lim = S.hullSep / 2 * cphi, share = clampd(S.BM * sphi / std::max(0.05, lim), -1, 1);
    akE = ak + 5.0 * D2R * share;
    // deep-V slender hulls also make vortex (cross-flow) lift that grows with the square of the leeway (Jones/Bollay
    // low-aspect theory): normal force coefficient ~1.3 sin^2
    double sa = std::sin(clampd(akE, -0.35, 0.35));   // (beyond ~20 deg the hull is simply stalled: see the cross-flow drag below)
    cfN = 1.3 * sa * std::fabs(sa);
  }
  FoilOut fk = foilCoef(akE, kAr, 0.0095);
  double Uk2 = ue * ue + vk * vk, qk = 0.5 * RHO_W * Uk2, Uk = std::sqrt(Uk2);
  {
    double L = qk * kArea * (fk.cl + cfN * std::cos(akE)) * (S.isCat() ? (0.7 + 0.3 * flyHull) : 1), D = S.keelType == "hull" ? qk * kArea * (fk.cl * fk.cl / (PI * kAr * 0.9) + std::fabs(cfN * std::sin(akE)))   // drag due to lift only: the hulls' friction is in the resistance, their broadside drag in the cross-flow term below
                                : qk * (S.keel.area * brd * fk.cd + hullLat * (fk.cd - 0.0095));
    double fxk = L * vk / Uk - D * ue / Uk, fyk = -L * ue / Uk - D * vk / Uk;
    dbgFx[3] = fxk * sgnU; FX += fxk * sgnU; FY += fyk * cphi; MZ += kX * fyk * cphi; MX += fyk * (-kDepth);
  }
  leeway = std::atan2(v, ue);
  // hull cross-flow drag at large drift angles
  {
    double beta = std::atan2(v, ue);
    double Fh = 0.5 * RHO_W * (ue * ue + v * v) * S.lwl * S.tc * S.hulls * 0.9 * std::sin(beta) * std::fabs(std::sin(beta));
    FY -= Fh; MX += Fh * S.tc * 0.5;
  }
  // rudder
  {
    double immerse = 1;
    double vent = S.isCat() ? 25 : S.isDinghy() ? 28 : 32;
    immerse = clampd(1 - (heelA * R2D - vent) / 35, 0.12, 1);
    if (S.isCat()) immerse *= 1 - 0.45 * flyHull;  // windward rudder out of the water
    double vr = (v + r * S.rudder.x - p * (S.tc + S.rudder.span * 0.4)) * cphi;
    double down = 1.4 * fk.cl / (PI * std::max(0.5, kAr)) * 0.6;  // downwash from the keel (rad)
    double ar = std::atan2(vr, ue) - down + rudder * sgnU;
    FoilOut fr = foilCoef(ar, S.rudder.ar, 0.0095);
    rudderStall = fr.stalled ? 1 : 0;
    double qr = 0.5 * RHO_W * (ue * ue + vr * vr), Ur = std::sqrt(ue * ue + vr * vr);
    double A = S.rudder.area * immerse;
    double L = qr * A * fr.cl, D = qr * A * fr.cd;
    double fxr = L * vr / Ur - D * ue / Ur, fyr = -L * ue / Ur - D * vr / Ur;
    dbgFx[4] = fxr * sgnU; FX += fxr * sgnU; FY += fyr * cphi; MZ += S.rudder.x * fyr * cphi; MX += fyr * -(S.tc + S.rudder.span * 0.4);
  }
  // yaw damping (hull) and heeled-hull asymmetry (weather helm grows with heel and speed)
  MZ -= (0.5 * RHO_W * std::pow(S.lwl, 3) * S.tc * 0.03 * au + S.Iz * 0.25) * r;
  if (!S.isCat()) MZ += -0.5 * RHO_W * u * au * S.lwl * S.lwl * S.tc * 0.05 * sphi * (S.isDinghy() ? 1.5 : 1);
  // ---------------- hydrostatics and crew ----------------
  double hikeArm = S.hikeMin + (S.hikeMax - S.hikeMin) * hike;
  double yCrew = (mainSide ? mainSide : side) * hikeArm;  // crew sit opposite the boom
  double Mcrew = GRAV * S.crewMass * crewFactor * (yCrew * cphi + S.zCrew * sphi) + GRAV * S.crewMass * (1 - crewFactor) * S.zCrew * sphi;
  double Mwb = GRAV * S.waterBallast * wbFill * S.wbArm * cphi;                 // the filled tank's weight to windward
  double Mfoil = foilLv * S.foilArm * (mainSide ? mainSide : side) * cphi;  // leeward foil pushes up: like weight to windward
  rmBallast = Mwb; rmFoil = Mfoil;
  double mHull = S.mass - S.crewMass;
  double Mweight = GRAV * mHull * S.zGhull * sphi;
  double yB;
  if (S.isCat()) {
    double lim = S.hullSep / 2 * cphi, raw = S.BM * sphi;
    yB = clampd(raw, -lim, lim) + S.zB * sphi;
    flyHull = clampd((std::fabs(raw) - lim) / (0.3 * lim) + (std::fabs(raw) > lim ? 0.5 : 0), 0, 1);
    if (std::fabs(raw) > lim) flyHull = std::max(flyHull, 0.5);
  } else {
    double fade = heelA < S.deckEdge ? 1 : std::max(0.18, std::cos((heelA - S.deckEdge) * 1.3));
    yB = S.zB * sphi + S.BM * sphi * fade;
    flyHull = 0;
  }
  double Mbuoy = -GRAV * S.mass * yB;
  rmCrew = Mcrew; rmHull = Mweight + Mbuoy;
  heelM = MX;
  double MrollTot = MX + Mcrew + Mwb + Mfoil + Mweight + Mbuoy - S.rollDamp * p - 0.5 * RHO_W * std::pow(S.beam, 3) * S.lwl * 0.15 * p * std::fabs(p);
  // semi-implicit damping: the foils' roll/yaw/sway damping grows with speed and would make explicit steps unstable
  double qU = 0.5 * RHO_W * ue, aK = liftSlope(kAr), aR = liftSlope(S.rudder.ar);
  double cRoll = S.rollDamp + qU * (kArea * aK * kDepth * kDepth + S.rudder.area * aR * std::pow(S.tc + S.rudder.span * 0.4, 2)) * cphi * cphi;
  double cYaw = qU * (kArea * aK * kX * kX + S.rudder.area * aR * S.rudder.x * S.rudder.x) + 0.5 * RHO_W * std::pow(S.lwl, 3) * S.tc * 0.03 * au + S.Iz * 0.25;
  double cSway = qU * (kArea * aK + S.rudder.area * aR);
  p += MrollTot / S.Ix * dt / (1 + dt * cRoll / S.Ix);  // increment scaled: same equilibrium, stable at any speed
  phi += p * dt;
  if (S.capsize > 900) { if (heelA > 95 * D2R) { phi = sgn(phi) * 95 * D2R; p = std::min(0.0, p * sgn(phi)) * sgn(phi); } }
  else if (std::fabs(phi) > S.capsize * D2R) { capsized = true; capsizeT = 0; phi = sgn(phi) * 85 * D2R; p = 0; kiteUp = false; }
  // pitchpole / nosedive (dinghies and cats driven hard downwind)
  // bow buries in a wave while bearing off hard in a breeze: sustained over-drive downwind in waves
  if ((S.isDinghy() || S.isCat()) && u > 0.8 * std::sqrt(GRAV * S.lwl) && std::fabs(twa()) > 110 * D2R && hs > 0.4) {
    double hCE = S.freeboard + S.main.ce;
    double ratio = driveSum * hCE / (S.mass * GRAV * S.lwl * (S.isCat() ? 0.21 : 0.24));
    pitchT = ratio > 1.6 ? pitchT + dt : std::max(0.0, pitchT - dt);
    if (pitchT > 1.0) { capsized = true; pitchpoled = true; capsizeT = 0; phi = sgn(phi + 1e-6) * 85 * D2R; p = 0; kiteUp = false; pitchT = 0; }
  } else pitchT = std::max(0.0, pitchT - dt);
  // ---------------- the waves ----------------
  // Surge: the weight component down the slope of the sea under the hull (the Froude-Krylov force, ~0.8 of it once
  // the pressure is averaged over the hull's depth). On the face of a following sea it drives the boat forward: a boat
  // already near the waves' speed is carried along - surfing. Upwind it alternately slows and helps.
  // The orbital motion of the water moves with the wave; through-water speed u is what the hull feels, so the hull's
  // resistance sees u while over the ground the boat also moves with the orbital velocity (in integratePos).
  if (!capsized) {
    surfF = -S.mass * GRAV * waveSx * 0.8;
    FX += surfF;
    // Roll: the hull rights itself toward the sea surface, not toward the horizontal: on a slope rising to starboard
    // (+waveSy) the upright position is tilted the same way as a positive heel. Long waves roll a boat; waves short
    // against the beam average out across it. 0.6: the pressure under a moving wave is less than the static slope says.
    double stiff = GRAV * S.mass * clampd(S.gm, 0.2, S.isCat() ? 1.0 : 3.0);
    MX += stiff * std::sin(std::atan(waveSy)) * 0.6;
    // Yaw: on the face of a following sea the bow is held in slower water while the stern is pushed on: a boat
    // running at an angle to the waves is turned beam-on to them (broaching), harder the steeper the face.
    double wd = std::sin(twa());   // waves travel with the wind: sideways component across the boat
    if (std::fabs(twa()) > 100 * D2R && waveSx < 0) MZ += -S.mass * GRAV * waveSx * S.lwl * 0.05 * wd * clampd(u / std::sqrt(GRAV * S.lwl), 0, 1.5);
  } else surfF = 0;
  // ---------------- integrate surge/sway/yaw ----------------
  double mx = S.mass * (1 + S.addSurge), my = S.mass * (1 + S.addSway);
  double du = ((FX + my * v * r) / mx) * dt, dv = ((FY - mx * u * r) / my) * dt;
  u += du; v += dv / (1 + dt * cSway / my);
  double Izt = S.Iz * (1 + S.addYaw);
  r += MZ / Izt * dt / (1 + dt * cYaw / Izt); r = clampd(r, -1.5, 1.5);
  integratePos(dt);
}
void Boat::integratePos(double dt) {
  V2 f = fwd(), s = stb();
  double vx = u * f.x + v * s.x + curX + waveU * f.x, vz = u * f.z + v * s.z + curZ + waveU * f.z;
  x += vx * dt; z += vz * dt;
  double dpsi = r * dt; psi = wrapPi(psi + dpsi); headingTurn += dpsi;
  sog = std::hypot(vx, vz); cog = std::atan2(vx, -vz);
}
void Boat::setWind(double tws, double twdDeg) { twsW = tws; twdW = twdDeg; double a = twdDeg * D2R; windX = -std::sin(a) * tws; windZ = std::cos(a) * tws; }
void Boat::righting() {
  if (capsized && capsizeT > 3) { capsized = false; pitchpoled = false; phi = 0.2 * sgn(phi); p = 0; u = 0.2; v = 0; r = 0; mainSheet = 1; jibSheet = 1; kiteUp = false; kiteDeploy = 0; }
}

}  // namespace lfx

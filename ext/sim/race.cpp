#include "race.h"
#include "terrainwind.h"
#include "geo.h"
#include "env.h"
#include "../third_party/json.hpp"
#include <fstream>
#include <cstdio>

using json = nlohmann::json;
namespace lfx {

// ---------------- polars ----------------
static json POL;
bool loadPolars(const std::string& path) { try { POL = json::parse(readFile(path)); return true; } catch (...) { return false; } }
// polar lookups fall back to the closest-sized class if a class is missing from polars.json
static const json& polarOf(const std::string& id) {
  auto& B = POL["boats"];
  std::string cid = canonicalBoatId(id);
  if (B.contains(cid)) return B[cid];
  if (B.contains(id)) return B[id];
  const BoatSpec& S = boatSpec(id); std::string best; double bd = 1e9;
  for (auto it = B.begin(); it != B.end(); ++it) { const BoatSpec& o = boatSpec(it.key()); double d = std::fabs(o.loa - S.loa) + (o.group == S.group ? 0 : 5); if (d < bd) { bd = d; best = it.key(); } }
  return B[best];
}
Polar polar(const std::string& id, double twsKn) {
  auto& P = polarOf(id); auto& T = POL["TWS"]; int n = (int)T.size();
  int i = 0; while (i < n - 2 && twsKn > T[i + 1].get<double>()) i++;
  double f = clampd((twsKn - T[i].get<double>()) / (T[i + 1].get<double>() - T[i].get<double>()), 0, 1);
  return {P["up"][i][0].get<double>() * (1 - f) + P["up"][i + 1][0].get<double>() * f, P["dn"][i][0].get<double>() * (1 - f) + P["dn"][i + 1][0].get<double>() * f};
}
static double polarUpVmg(const std::string& id, double twsKn) {
  auto& P = polarOf(id); auto& T = POL["TWS"]; int n = (int)T.size();
  int i = 0; while (i < n - 2 && twsKn > T[i + 1].get<double>()) i++;
  double f = clampd((twsKn - T[i].get<double>()) / (T[i + 1].get<double>() - T[i].get<double>()), 0, 1);
  return P["up"][i][1].get<double>() * (1 - f) + P["up"][i + 1][1].get<double>() * f;
}
double polarSpeed(const std::string& id, double twsKn, double twaDeg, bool* kite) {
  auto& P = polarOf(id); auto& T = POL["TWS"]; auto& A = POL["TWA"]; int n = (int)T.size(), na = (int)A.size();
  int i = 0; while (i < n - 2 && twsKn > T[i + 1].get<double>()) i++;
  double f = clampd((twsKn - T[i].get<double>()) / (T[i + 1].get<double>() - T[i].get<double>()), 0, 1);
  double a = clampd(std::fabs(twaDeg), 30, 180); int j = 0; while (j < na - 2 && a > A[j + 1].get<double>()) j++;
  double g = (a - A[j].get<double>()) / (A[j + 1].get<double>() - A[j].get<double>());
  auto v = [&](int r) { return P["bsp"][r][j].get<double>() * (1 - g) + P["bsp"][r][j + 1].get<double>() * g; };
  if (kite) { int r = f < 0.5 ? i : i + 1; *kite = P["kite"][r][g < 0.5 ? j : j + 1].get<int>() == 1; }
  return v(i) * (1 - f) + v(i + 1) * f;
}

// ---------------- helpers ----------------
V2 upVec(double twd) { return {std::sin(twd * D2R), -std::cos(twd * D2R)}; }
std::string fmtTime(double s) {
  bool neg = s < 0; s = std::fabs(s); int h = (int)(s / 3600), m = (int)std::fmod(s, 3600) / 60, ss = (int)std::fmod(s, 60);
  char buf[32]; if (h) std::snprintf(buf, 32, "%s%d:%02d:%02d", neg ? "-" : "", h, m, ss); else std::snprintf(buf, 32, "%s%d:%02d", neg ? "-" : "", m, ss);
  return buf;
}
std::string ordinal(int n) { int v = n % 100; const char* suf = (v >= 11 && v <= 13) ? "th" : (n % 10 == 1 ? "st" : n % 10 == 2 ? "nd" : n % 10 == 3 ? "rd" : "th"); return std::to_string(n) + suf; }
static int segCross(V2 p1, V2 p2, V2 a, V2 b) {
  auto d = [](V2 p, V2 q, V2 r) { return (q.x - p.x) * (r.z - p.z) - (q.z - p.z) * (r.x - p.x); };
  double d1 = d(a, b, p1), d2 = d(a, b, p2), d3 = d(p1, p2, a), d4 = d(p1, p2, b);
  return (d1 * d2 < 0) && (d3 * d4 < 0) ? (d1 < 0 ? 1 : -1) : 0;
}
struct PSD { double dist, nx, nz; };
static PSD pointSegDist(V2 p, V2 a, V2 b) {
  double dx = b.x - a.x, dz = b.z - a.z, L2 = dx * dx + dz * dz; if (L2 == 0) L2 = 1;
  double t = clampd(((p.x - a.x) * dx + (p.z - a.z) * dz) / L2, 0, 1);
  double qx = a.x + t * dx, qz = a.z + t * dz, ex = p.x - qx, ez = p.z - qz, d = std::hypot(ex, ez); if (d == 0) d = 1e-6;
  return {d, -ex / d, -ez / d};
}
static PSD segSegDist(V2 a0, V2 a1, V2 b0, V2 b1) {
  PSD best{1e9, 0, 0};
  auto tryP = [&](V2 p, V2 s0, V2 s1, bool flip) { PSD r = pointSegDist(p, s0, s1); if (r.dist < best.dist) best = {r.dist, flip ? r.nx : -r.nx, flip ? r.nz : -r.nz}; };
  tryP(a0, b0, b1, false); tryP(a1, b0, b1, false); tryP(b0, a0, a1, true); tryP(b1, a0, a1, true);
  for (int k = 1; k < 4; k++) tryP({a0.x + (a1.x - a0.x) * k / 4, a0.z + (a1.z - a0.z) * k / 4}, b0, b1, false);
  return best;
}

const std::vector<DistanceRace>& distanceRaces() {
  static std::vector<DistanceRace> v = {
      {"niag_roch", "Niagara to Rochester", "Lake Ontario", "Youngstown Yacht Club", "Start off the Niagara River mouth, along the south shore past Olcott and Point Breeze, finish off the Genesee River. About 66 nm.", {{43.300, -79.070}, {43.385, -78.72}, {43.405, -78.19}, {43.375, -77.80}, {43.290, -77.62}}},
      {"tor_niag", "Toronto-Niagara Crossing", "Lake Ontario", "Royal Canadian Yacht Club", "Start south of the Toronto Islands, cross the lake and finish off Fort Niagara. About 22 nm.", {{43.595, -79.375}, {43.298, -79.068}}},
      {"roch_sodus", "Rochester to Sodus Bay", "Lake Ontario", "Rochester Yacht Club", "East along the south shore past Pultneyville to Sodus Point. About 28 nm.", {{43.290, -77.610}, {43.325, -77.15}, {43.300, -76.980}}},
      {"cayuga_ld", "Cayuga Long Distance", "Cayuga Lake", "Ithaca Yacht Club", "Up the lake from Ithaca to a turning mark off Sheldrake Point and back. About 28 nm.", {{42.500, -76.523}, {42.545, -76.559}, {42.595, -76.640}, {42.645, -76.674}, {42.695, -76.699}, {42.645, -76.674}, {42.595, -76.640}, {42.545, -76.559}, {42.500, -76.523}}, 4},
      {"lo300", "Lake Ontario 300", "Lake Ontario", "Port Credit", "Port Credit Yacht Club's classic: start off Port Credit, down to the Niagara bar, east along the US shore, round Main Duck Island to port, past Point Petre to Scotch Bonnet Island and back up the north shore. Simplified course, about 280 nm.", {{43.535, -79.5650}, {43.285, -79.0750}, {43.470, -78.4000}, {43.420, -77.6000}, {43.600, -76.9000}, {43.910, -76.6650}, {43.780, -77.1500}, {43.885, -77.5350}, {43.620, -78.7000}, {43.535, -79.5650}}, 5},
      {"susan_hood", "Susan Hood Trophy Race", "Lake Ontario", "Port Credit", "Overnight race from Port Credit to a turning mark off the Niagara River, back past Burlington and home to Port Credit. Simplified course, about 66 nm.", {{43.535, -79.5650}, {43.300, -79.0750}, {43.330, -79.7000}, {43.535, -79.5650}}, 1},
      {"ham_tor", "Hamilton to Toronto", "Lake Ontario", "Royal Hamilton Yacht Club", "Start outside the Burlington canal, reach up the western end of the lake and finish off the Toronto Islands. About 25 nm.", {{43.302, -79.7700}, {43.450, -79.5500}, {43.600, -79.3850}}},
      {"hend_mainduck", "Henderson Harbor - Main Duck Island", "Lake Ontario", "Henderson Harbor Yacht Club", "Out of Henderson Bay, north of Stony and Horse islands, round Main Duck Island and back to Henderson Harbor. About 41 nm.", {{43.925, -76.2900}, {43.955, -76.3600}, {43.935, -76.4800}, {43.910, -76.6650}, {43.935, -76.4800}, {43.955, -76.3600}, {43.925, -76.2900}}, 3},
      {"erie_dunkirk", "Erie to Dunkirk", "Lake Erie", "Erie Yacht Club", "Start off Presque Isle, Erie PA, and race up the shore to the Dunkirk harbour breakwall. About 36 nm.", {{42.200, -80.0600}, {42.350, -79.7000}, {42.500, -79.3500}}},
      {"champlain", "Shelburne to Plattsburgh", "Lake Champlain", "Lake Champlain Yacht Club", "From Shelburne Bay up the broad lake, inside Valcour Island to a finish off Plattsburgh. About 18 nm.", {{44.425, -73.2850}, {44.500, -73.3300}, {44.600, -73.3850}, {44.660, -73.3800}, {44.690, -73.4200}}},
      {"seneca_ld", "Seneca Lake Long Distance", "Seneca Lake", "Watkins Glen", "The whole length of Seneca Lake, from Watkins Glen to Geneva. Steep shores and big wind bends. About 28 nm.", {{42.395, -76.8720}, {42.450, -76.8875}, {42.500, -76.9050}, {42.550, -76.9050}, {42.600, -76.8990}, {42.650, -76.8870}, {42.700, -76.9216}, {42.750, -76.9440}, {42.800, -76.9590}, {42.845, -76.9620}}},
      // ---- whole-world regions (data/world) ----
      {"newport_bermuda", "Newport Bermuda Race", "Atlantic Ocean", "New York Yacht Club - Harbour Court", "The 'thrash to the onion patch': start off Castle Hill, Newport, across the Gulf Stream to a finish off St. David's Head, Bermuda, approaching past Kitchen Shoal clear of the northern reefs. About 635 nm.", {{41.455, -71.3700}, {41.300, -71.3000}, {32.430, -64.6200}, {32.375, -64.6350}}},
      {"annapolis_newport", "Annapolis to Newport Race", "Atlantic Ocean", "Annapolis Yacht Club", "Down the Chesapeake from Annapolis, out between the capes past Chesapeake Light, up the coast of New Jersey and Long Island and in past Block Island to a finish off Castle Hill, Newport. About 475 nm.", {{38.955, -76.4300}, {38.650, -76.4200}, {38.300, -76.3000}, {37.950, -76.2000}, {37.550, -76.1500}, {37.150, -76.0500}, {37.020, -76.0000}, {36.920, -75.7500}, {37.600, -75.2000}, {38.700, -74.6000}, {39.900, -73.7500}, {40.500, -72.5000}, {41.050, -71.4500}, {41.450, -71.3700}}},
      {"block_island", "Block Island Race", "Long Island Sound", "Stamford Yacht Club", "Stamford Yacht Club's Memorial Day classic: east down Long Island Sound, out through The Race, around Block Island and back to Stamford. Simplified course, about 186 nm.", {{41.000, -73.5200}, {41.080, -73.1000}, {41.150, -72.6000}, {41.220, -72.0900}, {41.250, -71.5200}, {41.130, -71.5000}, {41.100, -71.6500}, {41.250, -71.7000}, {41.220, -72.0900}, {41.150, -72.6000}, {41.080, -73.1000}, {41.010, -73.5100}}},
      {"chicago_mackinac", "Race to Mackinac (Chicago)", "Lake Michigan", "Chicago Yacht Club", "Chicago Yacht Club's Race to Mackinac: the length of Lake Michigan, east of Door County and the Manitou and Fox islands, through Grays Reef Passage and under the Mackinac Bridge to Mackinac Island. About 333 nm.", {{41.900, -87.5700}, {42.900, -87.6500}, {44.200, -86.9000}, {45.050, -86.4500}, {45.300, -86.2000}, {45.700, -85.3000}, {45.780, -85.1200}, {45.815, -84.7300}, {45.845, -84.5850}}},
      {"bayview_mackinac", "Bayview Mackinac Race (Shore Course)", "Lake Huron", "Port Huron - Bayview Mackinac start", "Bayview Yacht Club's Port Huron to Mackinac race: north up Lake Huron off the Thumb, past Thunder Bay and Presque Isle, then west through the Straits to Mackinac Island. Shore course, about 204 nm.", {{43.080, -82.3900}, {43.700, -82.3500}, {44.200, -82.6000}, {45.000, -82.9500}, {45.500, -83.4000}, {45.860, -84.2500}, {45.845, -84.5850}}},
  };
  return v;
}
static const char* SAIL_NUMS[] = {"USA 2214", "CAN 187", "USA 61", "USA 1302", "CAN 44", "USA 908", "USA 77", "CAN 312", "USA 1550", "USA 23", "CAN 9", "USA 480", "USA 3", "CAN 701", "USA 116"};
static const char* SKIPPERS[] = {"Harper", "Okafor", "Lindqvist", "Moreau", "Tanaka", "Brennan", "Castillo", "Novak", "Reyes", "Whitfield", "Ivanova", "Adeyemi", "Kowalski", "Duarte", "Fitzgerald"};
static const uint32_t HULLS[] = {0xc8102e, 0x0b6e4f, 0xf2a900, 0x2c5aa0, 0x6b2d5c, 0x1b1b1b, 0xe86a17, 0x5c9ead, 0x8a9a5b, 0xb33951, 0x3d405b, 0xd4a373, 0x264653, 0x9d0208, 0x457b9d};

// ---------------- course builders ----------------
static double NEED_DEPTH = 3;
static bool findOpenWater(double px, double pz, double need, V2& out, double& outSd, double maxSearch = 9000) {
  bool found = false; double bestScore = -1e9;
  for (double r = 0; r <= maxSearch; r += 300) {
    int n = r == 0 ? 1 : std::max(8, (int)(r / 300) * 6);
    for (int k = 0; k < n; k++) {
      double a = (double)k / n * 2 * PI, x = px + std::cos(a) * r, z = pz + std::sin(a) * r;
      double sd = Geo::signedDist(x, z).sd; if (sd <= 0) continue;
      double score = std::min(sd, need) - r * 0.08;
      if (score > bestScore) { bestScore = score; out = {x, z}; outSd = sd; found = true; }
    }
    if (found && outSd >= need && r > 600) break;
  }
  return found;
}
static bool legClear(V2 a, V2 b, double margin) {
  double L = len(b - a);
  for (double s = 0; s <= L; s += 40) {
    double x = a.x + (b.x - a.x) * s / L, z = a.z + (b.z - a.z) * s / L;
    if (Geo::signedDist(x, z).sd < margin) return false;
    if (Geo::depthAt(x, z).depth < NEED_DEPTH) return false;
  }
  for (double s = 0; s <= L; s += 10) if (Geo::structureAt(a.x + (b.x - a.x) * s / L, a.z + (b.z - a.z) * s / L)) return false;   // breakwaters and piers are narrow
  return true;
}
static std::unique_ptr<Course> buildBuoyCourse(const Port& port, const BoatSpec& spec, double twd, int laps, int fleetN, double courseScale, const std::string& courseType, double tws = 12) {
  V2 up = upVec(twd), rt = rightOf(up);
  // leg length from the class's upwind speed: about 9 minutes per beat at 12 knots for a medium course
  // The race committee sets the legs for the breeze it has: about nine minutes' beat. In light air that is a short course
  // (a third of the length at 4 knots), so the race still ends inside its time limit.
  double wk = std::getenv("LFX_FIXLEG") ? 12 : clampd(tws, 3.5, 12);
  double L = clampd(polarUpVmg(spec.id, wk) * KN * 560 / 0.8, wk < 7 ? 300 : 600, 2600) * (courseScale > 0 ? courseScale : 1);
  NEED_DEPTH = spec.draft * 2 + 1.5;
  double lineLen = std::max(80.0, fleetN * spec.loa * 2.3 + 40);
  V2 lw = Geo::findWater(port.lx, port.lz, spec.draft + 1.2);
  V2 ctr0; double ctrSd = 300; if (!findOpenWater(lw.x, lw.z, L * 0.7 + 200, ctr0, ctrSd)) ctr0 = lw;
  bool ok = false; V2 S0, Wm, Lm, cb, pin;
  // Lay the course in the nearest water with room for it: candidates on rings round the launch, the full-size course
  // preferred, smaller ones tried when the water is confined (a bay, a harbour basin, a narrow lake).
  {
    auto valid = [&](V2 c, double LL) {
      if (Geo::signedDist(c.x, c.z).sd < 100 || Geo::depthAt(c.x, c.z).depth < NEED_DEPTH) return false;
      V2 s0 = c - up * (LL * 0.5), wm = s0 + up * LL, lm = s0 - up * 120.0, cbb = s0 + rt * (lineLen / 2), pn = s0 - rt * (lineLen / 2);
      if (Geo::signedDist(wm.x, wm.z).sd < 150 || !legClear(lm, wm, 90) || !legClear(cbb + rt * 60.0, pn - rt * 60.0, 90)) return false;
      for (double f : {0.15, 0.5, 0.85}) {   // room to beat out to both sides, and no walls across it
        V2 m = s0 + up * (LL * f); if (!legClear(m - rt * (LL * 0.42), m + rt * (LL * 0.42), 40)) return false;
      }
      { V2 m = wm + up * 70.0; if (!legClear(m - rt * (LL * 0.2), m + rt * (LL * 0.2), 40)) return false; }   // rounding room above the windward mark
      for (double back : {360.0, 470.0}) { double hw = std::max(260.0, LL * 0.4); if (!legClear(s0 - up * back - rt * hw, s0 - up * back + rt * hw, 35)) return false; }   // leeward mark, gate and the downwind finish
      // the pre-start area: boats line up below the line and up to ~500 m down their starboard approach tracks (to the right)
      for (double back : {90.0, 180.0, 270.0}) if (!legClear(s0 - up * back - rt * (lineLen * 0.5 + 40), s0 - up * back + rt * (lineLen * 0.5 + 60 + back * 1.9), 35)) return false;
      // finally the whole course box: no breakwater, pier or shoal anywhere the fleet will sail
      double hw = std::max(260.0, LL * 0.42);
      for (double al = -480; al <= LL + 80; al += 35) for (double ac = -hw; ac <= hw; ac += 12) {
        V2 q = s0 + up * al + rt * ac; if (Geo::structureAt(q.x, q.z)) return false;
        if (std::fmod(std::fabs(ac), 48.0) < 12 && Geo::depthAt(q.x, q.z).depth < NEED_DEPTH) return false;
      }
      return true;
    };
    double bestCost = 1e18, L0 = L;
    for (double sc : {1.0, 0.85, 0.72, 0.6, 0.5, 0.42, 0.35}) {
      double LL = std::max(320.0, L0 * sc), pen = (1 - sc) * 2600; if (pen >= bestCost) break;
      for (double r = 0; r <= 3600; r += 150) {
        if (r + pen - LL * 0.5 - 150 > bestCost) break;   // (lower bound on the cost at this ring)
        int n = r == 0 ? 1 : std::max(8, (int)(r / 150) * 4); bool hit = false;
        for (int k = 0; k < n; k++) {
          double a = (double)k / n * 2 * PI; V2 c = lw + V2{std::cos(a), std::sin(a)} * r;
          V2 wmc = c + up * (LL * 0.5);
          double cost = len(c - up * (LL * 0.5) - lw) + pen + std::max(0.0, 600 - Geo::signedDist(c.x, c.z).sd) * 0.8 + std::max(0.0, 550 - Geo::signedDist(wmc.x, wmc.z).sd) * 1.2
                        + (1 - clampd(std::min(Env::shoreFactor(wmc.x, wmc.z, twd), TW::at(wmc.x, wmc.z, twd, 0).spd), 0, 1)) * 1800;   // nor in the wind shadow of a high shore: a mark in half the breeze costs as much as 900 m of sailing out   // (the windward mark not tucked under the weather shore)   // near the launch, but out of the lee of the shore
          if (cost >= bestCost || !valid(c, LL)) continue;
          bestCost = cost; hit = true; ok = true; L = LL;
          S0 = c - up * (LL * 0.5); Wm = S0 + up * LL; Lm = S0 - up * 120.0; cb = S0 + rt * (lineLen / 2); pin = S0 - rt * (lineLen / 2);
        }
        if (hit && r >= 300 && bestCost < r + pen - LL * 0.5) break;   // the next rings can't beat it
      }
    }
  }
  for (int tries = 0; tries < 14 && !ok; tries++) {
    for (double shift : {0.0, 0.25, -0.25, 0.5, -0.5}) {
      V2 c = ctr0 + up * (L * shift);
      V2 s0 = c - up * (L * 0.5), wm = s0 + up * L, lm = s0 - up * 120.0;
      V2 cbb = s0 + rt * (lineLen / 2), pn = s0 - rt * (lineLen / 2);
      auto okSide = [&](V2 p) { return Geo::signedDist(p.x + rt.x * L * 0.35, p.z + rt.z * L * 0.35).sd > 40 && Geo::signedDist(p.x - rt.x * L * 0.35, p.z - rt.z * L * 0.35).sd > 40; };
      if (legClear(lm, wm, 90) && legClear(cbb, pn, 90) && Geo::signedDist(wm.x, wm.z).sd > 150 && okSide(c) &&
          Geo::depthAt(c.x + rt.x * L * 0.3, c.z + rt.z * L * 0.3).depth > NEED_DEPTH && Geo::depthAt(c.x - rt.x * L * 0.3, c.z - rt.z * L * 0.3).depth > NEED_DEPTH) {
        S0 = s0; Wm = wm; Lm = lm; cb = cbb; pin = pn; ok = true; break;
      }
    }
    if (!ok) L *= 0.85;
  }
  if (!ok) { L = 400; S0 = ctr0 - up * 200.0; Wm = S0 + up * L; Lm = S0 - up * 80.0; cb = S0 + rt * (lineLen / 2); pin = S0 - rt * (lineLen / 2); }
  auto c = std::make_unique<Course>();
  c->type = "buoy"; c->twd = twd; c->length = L;
  double finHalf = std::max(30.0, spec.loa * 4);
  auto deepAt = [&](V2 p) { return Geo::depthAt(p.x, p.z).depth >= NEED_DEPTH && Geo::signedDist(p.x, p.z).sd > 40; };
  std::string kind = courseType.empty() ? "wl" : courseType;
  // marks 0 and 1 are always the windward and the (right-hand) leeward mark; the start and finish boats follow; extras after that
  auto addMark = [&](const char* id, const char* label, V2 p, uint32_t col) { c->marks.push_back({id, "buoy", label, p.x, p.z, 0.8, col}); return (int)c->marks.size() - 1; };
  std::vector<V2> extra; bool fits = true;
  double off = clampd(spec.loa * 10, 35, 90), gw = clampd(spec.loa * 7, 25, 70);
  V2 OFF = Wm - rt * off - up * (off * 0.2);
  V2 WING = S0 + up * (L * 0.5) - rt * (L * 0.5);
  V2 M2 = Wm - rt * (L * 0.55) - up * (L * 0.18), G3 = M2 - up * (L * 0.7), G4 = Wm - up * (L * 0.72);
  double Lt = L, Lr = std::max(80.0, L * 0.3);
  V2 T1 = S0 + up * Lt - rt * (lineLen * 0.7), T2 = T1 - rt * Lr, T3 = T2 - up * (Lt * 0.85), T4 = T1 - up * (Lt * 0.85);
  auto chk = [&](std::initializer_list<V2> ps) { for (V2 p : ps) if (!deepAt(p)) return false; return true; };
  if (kind == "wlo" || kind == "wlog") fits = chk({OFF});
  if ((kind == "wlg" || kind == "wlog") && fits) fits = chk({Lm + rt * (gw / 2), Lm - rt * (gw / 2)});
  if (kind == "tri") fits = chk({WING}) && legClear(Wm, WING, 60) && legClear(WING, Lm, 60);
  if (kind == "trap_o" || kind == "trap_i") fits = chk({M2, G3 + rt * (gw / 2), G3 - rt * (gw / 2), G4 + rt * (gw / 2), G4 - rt * (gw / 2)}) && legClear(Wm, M2, 60) && legClear(M2, G3, 60);
  if (kind == "dig_n" || kind == "dig_s") fits = chk({T1, T2, T3, T4}) && legClear(T1, T2, 40) && legClear(T2, T3, 40);
  if (!fits) kind = "wl";
  bool gate = kind == "wlg" || kind == "wlog", offset = kind == "wlo" || kind == "wlog";
  V2 L1 = gate ? Lm + rt * (gw / 2) : Lm;
  if (kind == "dig_n" || kind == "dig_s") { Wm = T1; L1 = T3; }
  c->marks = {{"W", "buoy", kind.rfind("dig", 0) == 0 ? "Mark 1" : "Windward", Wm.x, Wm.z, 0.8, 0xff7a00}, {"L", "buoy", gate ? "Leeward gate (right)" : kind.rfind("dig", 0) == 0 ? "Mark 3" : "Leeward", L1.x, L1.z, 0.8, 0xffd400},
              {"CB", "committee", "Committee boat", cb.x, cb.z, 4.5, 0xffffff}, {"PIN", "pin", "Pin", pin.x, pin.z, 0.55, 0xff7a00}};
  // finish line (FB = finish boat, FP = finish pin) for each shape
  V2 finA, finB;
  if (kind == "trap_o" || kind == "trap_i") { V2 fc = G3 + rt * (L * 0.35); finA = fc - up * finHalf; finB = fc + up * finHalf; }
  else if (kind == "dig_n") { V2 fc = T4 + up * (Lt * 0.5) + rt * (Lr * 0.4); finA = fc - rt * finHalf; finB = fc + rt * finHalf; }
  else if (kind == "dig_s") { V2 fc = (T3 + T4) * 0.5; finA = fc - up * finHalf; finB = fc + up * finHalf; }
  else {  // downwind finish: a line below the leeward mark, clear of the roundings
    double finBelow = std::max(40.0, spec.loa * 5);
    if (Geo::depthAt((Lm - up * finBelow).x, (Lm - up * finBelow).z).depth < NEED_DEPTH) finBelow = 25;
    V2 fin = Lm - up * finBelow + rt * (finHalf + std::max(20.0, spec.loa * 3) + (gate ? gw / 2 : 0)); finA = fin - rt * finHalf; finB = fin + rt * finHalf;
  }
  c->marks.push_back({"FB", "finboat", "Finish boat", finB.x, finB.z, 3, 0xffffff}); c->marks.push_back({"FP", "pin", "Finish pin", finA.x, finA.z, 0.9, 0x2f6fde});
  auto round = [&](int m, const std::string& name) { Leg l; l.type = "round"; l.mark = m; l.name = name; c->legs.push_back(l); };
  auto gateLeg = [&](int mr, int ml, const std::string& name) { Leg l; l.type = "gate"; l.mark = mr; l.mark2 = ml; l.name = name; c->legs.push_back(l); };
  std::string board, lapsTxt = std::to_string(laps) + (laps == 1 ? " lap" : " laps");
  if (kind == "tri") {
    int wing = addMark("WG", "Wing mark", WING, 0xff7a00);
    for (int i = 0; i < laps; i++) { round(0, "Windward " + std::to_string(i + 1)); round(wing, "Wing " + std::to_string(i + 1)); if (i + 1 < laps) round(1, "Leeward " + std::to_string(i + 1)); }
    board = "Triangle, " + lapsTxt + ": windward - wing - leeward, all to port. Finish downwind.";
  } else if (kind == "trap_o" || kind == "trap_i") {
    int m2 = addMark("2", "Mark 2", M2, 0xff7a00), g3l = addMark("3P", "Gate 3 (left)", G3 - rt * (gw / 2), 0xffd400);
    c->marks[1].x = (G3 + rt * (gw / 2)).x; c->marks[1].z = (G3 + rt * (gw / 2)).z; c->marks[1].label = "Gate 3 (right)";
    if (kind == "trap_o") {
      round(0, "Mark 1"); round(m2, "Mark 2"); gateLeg(1, g3l, "Gate 3"); round(m2, "Mark 2"); gateLeg(1, g3l, "Gate 3");
      board = "Trapezoid, outer loop: 1 - 2 - 3 gate - 2 - 3 gate - finish (reach).";
    } else {
      int g4r = addMark("4S", "Gate 4 (right)", G4 + rt * (gw / 2), 0xffd400), g4l = addMark("4P", "Gate 4 (left)", G4 - rt * (gw / 2), 0xffd400);
      round(0, "Mark 1"); gateLeg(g4r, g4l, "Gate 4"); round(0, "Mark 1"); round(m2, "Mark 2"); gateLeg(1, g3l, "Gate 3");
      board = "Trapezoid, inner loop: 1 - 4 gate - 1 - 2 - 3 gate - finish (reach).";
    }
  } else if (kind == "dig_n" || kind == "dig_s") {
    int m2 = addMark("2", "Mark 2", T2, 0xff7a00);
    round(0, "Mark 1"); round(m2, "Mark 2"); round(1, "Mark 3");
    if (kind == "dig_n") { int m4 = addMark("4", "Mark 4", T4, 0xff7a00); round(m4, "Mark 4"); board = "Digital N: 1 - 2 - 3 - 4 - finish upwind, all to port."; }
    else board = "Digital S: 1 - 2 - 3 - finish on the reach, all to port.";
  } else {
    int offM = offset ? addMark("1A", "Offset mark", OFF, 0xff7a00) : -1, l2 = gate ? addMark("LP", "Leeward gate (left)", Lm - rt * (gw / 2), 0xffd400) : -1;
    for (int i = 0; i < laps; i++) {
      round(0, "Windward " + std::to_string(i + 1));
      if (offset) round(offM, "Offset " + std::to_string(i + 1));
      if (i + 1 < laps) { if (gate) gateLeg(1, l2, "Leeward gate " + std::to_string(i + 1)); else round(1, "Leeward " + std::to_string(i + 1)); }
    }
    board = "Windward-leeward, " + lapsTxt + (offset ? ", offset mark" : "") + (gate ? ", leeward gate" : "") + ". Marks to port. Finish downwind.";
  }
  Leg f; f.type = "finish"; f.a = finA; f.b = finB; f.name = "Finish"; c->legs.push_back(f);
  c->start = {pin, cb, S0, up}; c->finA = finA; c->finB = finB; c->center = (Wm + Lm) * 0.5;
  c->kind = kind; c->board = board;
  {  // expected race time for the leaders: legs at upwind VMG (beats) or about 1.5x that (reaches and runs)
    double vmg = std::max(0.5, polarUpVmg(spec.id, 12) * KN), tt = 0; V2 p = S0;
    for (auto& l : c->legs) {
      V2 q = l.type == "finish" ? (l.a + l.b) * 0.5 : V2{c->marks[l.mark].x, c->marks[l.mark].z};
      if (l.type == "gate") q = (q + V2{c->marks[l.mark2].x, c->marks[l.mark2].z}) * 0.5;
      double d = len(q - p), upc = d > 1 ? dot(q - p, up) / d : 0; tt += d / (upc > 0.7 ? vmg : vmg * 1.5); p = q;
    }
    c->estTime = tt;
  }
  return c;
}
static std::unique_ptr<Course> buildDistanceCourse(const DistanceRace& def, double twd, int fleetN, const BoatSpec& spec) {
  std::vector<V2> pts; for (auto& p : def.pts) pts.push_back(Geo::toXZ(p.first, p.second));
  V2 S0 = pts[0], up = upVec(twd), rt = rightOf(up);
  double lineLen = std::max(140.0, fleetN * spec.loa * 2 + 60);
  V2 cb = S0 + rt * (lineLen / 2), pin = S0 - rt * (lineLen / 2);
  V2 last = pts.back(), prev = pts[pts.size() - 2], d = last - prev; double dl = len(d); V2 perp = {-d.z / dl, d.x / dl};
  V2 finA = last - perp * 120.0, finB = last + perp * 120.0;
  auto c = std::make_unique<Course>();
  c->type = "distance"; c->twd = twd;
  c->marks = {{"CB", "committee", "Committee boat", cb.x, cb.z, 4.5, 0xffffff}, {"PIN", "pin", "Pin", pin.x, pin.z, 0.55, 0xff7a00}, {"FB", "finboat", "Finish boat", finB.x, finB.z, 3, 0xffffff}, {"FP", "pin", "Finish pin", finA.x, finA.z, 0.9, 0x2f6fde}};
  for (int i = 1; i < (int)pts.size() - 1; i++) {
    bool isTurn = def.turn == i;
    c->marks.push_back({"WP" + std::to_string(i), isTurn ? "buoy" : "waypoint", isTurn ? "Turning mark" : "Waypoint " + std::to_string(i), pts[i].x, pts[i].z, isTurn ? 1.4 : 0.0, isTurn ? 0xff7a00u : 0x23a36bu});
    Leg l; l.mark = (int)c->marks.size() - 1;
    if (isTurn) { l.type = "round"; l.name = "Turning mark"; } else { l.type = "pass"; l.radius = 500; l.name = "Waypoint " + std::to_string(i); }
    c->legs.push_back(l);
  }
  Leg f; f.type = "finish"; f.a = finA; f.b = finB; f.name = "Finish"; c->legs.push_back(f);
  c->start = {pin, cb, S0, up}; c->finA = finA; c->finB = finB; c->center = S0; c->route = pts;
  return c;
}

// PHRF time-on-time (650 / (550 + rating)) for keelboats, Portsmouth (100 / D-PN) for dinghies and cats
double handicapFactor(const BoatSpec& s) {
  if ((s.isDinghy() || s.isCat()) && s.dpn > 0) return 100.0 / s.dpn;
  if (s.phrf != 0) return 650.0 / (550.0 + s.phrf);
  if (s.dpn > 0) return 100.0 / s.dpn;
  return 1.0;
}

// ---------------- Sim ----------------
Sim::Sim(const SimConfig& c) : cfg(c) {
  spec = &boatSpec(cfg.boat);
  if (cfg.mode == "trial") { trial = true; char k[160]; std::snprintf(k, 160, "ghost_%d_%s_%d_%.2f_%.0f.json", cfg.port, cfg.boat.c_str(), cfg.laps, cfg.courseScale, cfg.tws); ghostKey = k; loadGhost(); }
  {  // switch to the geography region that covers this venue (and the whole route of a distance race)
    const DistanceRace* dr = nullptr;
    if (cfg.mode == "distance") for (auto& d : distanceRaces()) if (d.id == cfg.distanceRace) dr = &d;
    Geo::regionFor(cfg.port, dr ? &dr->pts : nullptr, dr ? dr->lake : std::string());
  }
  port = &Geo::ports[cfg.port];
  Env::S.tws = cfg.tws * KN; Env::S.twd = cfg.twd; Env::S.gustiness = cfg.gustiness; Env::S.shiftiness = cfg.shiftiness; Env::S.oscPeriod = 360 + frand() * 300;
  Env::S.tod = cfg.tod - (cfg.mode == "free" ? 0 : cfg.seqLen / 3600.0); Env::S.dayOfYear = Env::dayOfYear(cfg.season); Env::S.latitude = port->lat;   // sun height and day length for the venue (southern hemisphere too)
  Env::S.seaBreeze = cfg.seaBreeze; Env::S.front = false; Env::clearClimate();
  if (cfg.front) {  // a front arrives some time after the start, from the north-west quadrant
    double eta = (cfg.mode == "distance" ? 3600 : 900) + frand() * 900 + cfg.seqLen;
    Env::scheduleFront(0, eta, port->lx, port->lz, wrap360(285 + frand() * 50));
  }
  if (cfg.climate) Env::applyClimate(Env::forecast, port->lx, port->lz, 0, cfg.mode == "distance");
  if (cfg.live && Env::live.valid) {   // today's (or another day's) real forecast: the weather follows its hourly timeline
    double idx0 = cfg.liveIdx - (cfg.mode == "free" ? 0 : cfg.seqLen / 3600.0);
    int ii = (int)clampd(idx0, 0, (double)Env::live.h.size() - 1), mon = ii < (int)Env::live.time.size() ? std::max(0, std::min(11, std::atoi(Env::live.time[ii].substr(5, 2).c_str()) - 1)) : 6;
    int reg = Env::regionFor(port->lake, port->lat, port->lon);
    double wt = reg >= 0 ? Env::regions[reg].water[mon] : Env::live.h[ii].temp - 2;
    Env::S.front = false;
    Env::applyTimeline(Env::live, idx0, port->lx, port->lz, cfg.mode == "distance" ? 48 : 3, wt);
    cfg.tws = Env::S.tws / KN; cfg.twd = Env::S.twd; cfg.gustiness = Env::S.gustiness; cfg.shiftiness = Env::S.shiftiness;
  }
  // a set shift pattern replaces the natural shifts (and the breeze and front, which would muddle it)
  Env::S.pattern = cfg.windPattern; Env::S.patT0 = cfg.seqLen;
  if (cfg.windPattern > 0) {   // (the random draws only when a pattern is set, so races without one replay exactly as before)
    Env::S.patPhase = frand() * 2 * PI; Env::S.patSign = frand() < 0.5 ? -1 : 1; Env::S.patShiftT = 300 + frand() * 300; Env::S.seaBreeze = false; Env::S.front = false;
  }
  { // the race committee lays the course to the wind actually blowing on the course area
    Env::Wind mw = Env::meanWindAt(port->lx, port->lz, cfg.seqLen);
    if (cfg.mode == "buoy" || cfg.mode == "trial" || cfg.mode == "match" || cfg.mode == "team") cfg.twd = mw.twd;
  }
  bool match = cfg.mode == "match", team = cfg.mode == "team", buoyLike = cfg.mode == "buoy" || cfg.mode == "trial" || match || team;
  int fleetN = (cfg.mode == "buoy" || cfg.mode == "distance") ? cfg.fleet : match ? 1 : team ? std::max(2, std::min(4, cfg.teamSize)) * 2 - 1 : 0;
  if (team && (cfg.courseType.rfind("dig", 0) != 0)) cfg.courseType = "dig_n";
  if (match && cfg.courseType != "wl" && cfg.courseType != "wlg") cfg.courseType = "wl";
  if (match) cfg.seqLen = 300;   // match racing: warning at 5:00, entry at the preparatory signal (4:00)
  if (buoyLike) course = buildBuoyCourse(*port, *spec, cfg.twd, cfg.mode == "trial" ? cfg.laps : cfg.laps, fleetN + 1, cfg.courseScale * (match ? 0.6 : team ? 0.55 : 1), cfg.mode == "trial" ? std::string("wl") : cfg.courseType, cfg.tws);
  if (buoyLike && course) {   // re-lay it to the wind on the course area itself (terrain bends the wind away from the harbour's)
    for (int it = 0; it < 3; it++) {
      const StartLine& sl = course->start; V2 c2 = sl.mid + sl.up * (course->length > 0 ? std::min(400.0, course->length * 0.3) : 150.0);
      double sx = 0, sz = 0; for (V2 q : {sl.mid, sl.pin, sl.cb, c2}) { double a = Env::meanWindAt(q.x, q.z, cfg.seqLen).twd * D2R; sx += std::sin(a); sz += std::cos(a); }
      double w = wrap360(std::atan2(sx, sz) * R2D);
      if (std::fabs(wrapPi((w - cfg.twd) * D2R)) * R2D < 4) break;
      cfg.twd = w;
      course = buildBuoyCourse(*port, *spec, cfg.twd, cfg.mode == "trial" ? cfg.laps : cfg.laps, fleetN + 1, cfg.courseScale * (match ? 0.6 : team ? 0.55 : 1), cfg.mode == "trial" ? std::string("wl") : cfg.courseType, cfg.tws);
    }
  }
  if (cfg.mode == "distance") for (auto& d : distanceRaces()) if (d.id == cfg.distanceRace) course = buildDistanceCourse(d, cfg.twd, fleetN + 1, *spec);
  if (course && course->type == "buoy") course->estTime *= polarUpVmg(spec->id, 12) / std::max(0.2, polarUpVmg(spec->id, std::max(4.0, cfg.tws)));
  seqLen = cfg.mode == "trial" ? 30 : cfg.mode == "free" ? 0 : cfg.seqLen;
  if (!cfg.situation.empty()) seqLen = 0;
  gunT = seqLen;
  for (int i = 0; i <= fleetN; i++) {
    std::string cls = cfg.boat;
    if (cfg.mixed && i > 0) {  // a handicap fleet: classes from the same group, similar size
      std::vector<std::string> pool; const BoatSpec& me = *spec;
      for (auto& id : boatIds()) { const BoatSpec& o = boatSpec(id); if (o.group == me.group && (o.phrf != 0 || o.dpn > 0) && std::fabs(o.loa - me.loa) < me.loa * 0.45 && !o.isCat() == !me.isCat()) pool.push_back(id); }
      if (!pool.empty()) cls = pool[(i * 7 + (int)(frand() * 3)) % pool.size()];
    }
    auto b = std::make_unique<Boat>(cls);
    b->id = i; b->isPlayer = i == 0; b->name = i == 0 ? "You" : SKIPPERS[(i - 1) % 15]; b->sailNo = i == 0 ? "USA 1" : SAIL_NUMS[(i - 1) % 15];
    b->hullColor = i == 0 ? 0xf4f1e8 : HULLS[(i - 1) % 15];
    if (spec->isDinghy() || spec->isCat()) { const uint32_t d[4] = {0xf7f7f2, 0xe8eef2, 0xdfe7ea, 0xf2efe6}; b->hullColor = i == 0 ? 0xf7f7f2 : d[i % 4]; }
    if (i == 0 && cfg.playerHull) b->hullColor = cfg.playerHull;
    b->kiteColor = i == 0 ? 0xd7263d : HULLS[(i + 4) % 15];
    b->envT = frand() * 0.25;
    if (cfg.crewMode > 0 && !b->spec->isDinghy() && !b->spec->isCat()) b->crewFactor = std::min(1.0, (cfg.crewMode == 1 ? 2.0 : 1.0) / std::max(1, b->spec->crew));  // short-handed division
    boats.push_back(std::move(b));
  }
  player = boats[0].get();
  rx.assign(boats.size(), RaceExtra()); legT.assign(boats.size(), {});
  startFlag = cfg.startFlag.empty() ? "P" : cfg.startFlag;
  umpired = match || team || !cfg.protests;
  if (match || team) {  // sides: the player's team is blue (match racing: the player is yellow, entering at the port end)
    int n = (int)boats.size();
    for (int i = 0; i < n; i++) {
      Boat& b = *boats[i]; rx[i].team = i < n / 2 ? 0 : 1;
      if (match) { b.hullColor = i == 0 ? 0xf2c200 : 0x1f5fbf; b.kiteColor = i == 0 ? 0xf2c200 : 0x1f5fbf; b.sailNo = i == 0 ? "Yellow" : "Blue"; b.name = i == 0 ? "You" : SKIPPERS[2]; }
      else { b.hullColor = rx[i].team == 0 ? 0x1f5fbf : 0xd7263d; b.kiteColor = b.hullColor; if (i > 0) b.sailNo = (rx[i].team == 0 ? "BLU " : "RED ") + std::to_string(i % (n / 2) + 1); }
    }
  }
  placeBoats();
  // (the kind of sailor is settled before the helm is built, because a helm's reactions and trim are set from its skill)
  const bool deal = cfg.aiShifts && cfg.situation.empty() && boats.size() >= 4 && cfg.mode != "match" && cfg.mode != "team" && cfg.windPattern == 0 && !std::getenv("LFX_NOPERSONA");
  static const int DEAL[10] = {0, 0, 0, 0, 0, 1, 1, 2, 3, 4};
  for (auto& b : boats) if (!b->isPlayer) {
    int pn = deal ? DEAL[(unsigned)(b->id * 2654435761u >> 7) % 10] : 0;
    b->ai = new AIController(b.get(), this, cfg.skill * (0.82 + frand() * 0.36) * (pn == 1 ? 1.06 : pn == 4 ? 0.55 : 1)); b->ai->persona = pn;
  }
  for (auto& b : boats) if (b->ai) b->ai->playShifts = cfg.aiShifts;
  // A fleet is not five copies of one sailor. In fleet races (four boats or more, shift play on) each helm gets a way
  // of sailing: about half are steady all-rounders, the rest hunt shifts, chase the breeze, bang a corner, or are new to
  // it. Drills, rules situations, match and team races keep even opponents.
  for (auto& b : boats) if (b->ai) b->ai->seekWind = cfg.aiShifts;
  for (auto& b : boats) if (b->ai && !b->isPlayer && b->ai->persona) {
    AIController& a = *b->ai;
    if (a.persona == 1) a.seekWind = false;
    else if (a.persona == 2) { a.playShifts = false; a.pressThr = 0.08; }
    else if (a.persona == 3) { a.playShifts = false; a.seekWind = false; }
    else if (a.persona == 4) { a.playShifts = false; a.seekWind = false; a.layOver = 8; a.pointBias = 3; }
  }
  if (!cfg.situation.empty() && course) { umpired = cfg.situation != "cover"; placeSituation(); }
  for (auto& b : boats) updateEnv(*b, 0, true);
}
Sim::~Sim() { for (auto& b : boats) delete b->ai; }
void Sim::placeBoats() {
  if (!course) {
    V2 w = Geo::findWater(port->lx, port->lz, spec->draft + 1.2); player->x = w.x; player->z = w.z; player->psi = port->out;
    double twa = wrapPi(cfg.twd * D2R - port->out);
    if (std::fabs(twa) < 50 * D2R) player->psi = wrapPi(cfg.twd * D2R - (twa >= 0 ? 1 : -1) * 80 * D2R);
    player->u = 1.0; return;
  }
  V2 mid = course->start.mid, up = course->start.up, rt = rightOf(up);
  double lineLen = len(course->start.cb - course->start.pin); int n = (int)boats.size();
  if (cfg.mode == "match") {  // before the entry signal: each boat waits outside its end of the line, on the course side
    for (int i = 0; i < n; i++) {
      Boat& b = *boats[i]; V2 p = i == 0 ? course->start.pin - rt * (spec->loa * 7) + up * (spec->loa * 3) : course->start.cb + rt * (spec->loa * 7) + up * (spec->loa * 3);
      b.x = p.x; b.z = p.z; b.psi = wrapPi(cfg.twd * D2R - (i == 0 ? 95 : -95) * D2R); b.u = 1.0; b.mainSheet = 0.7; b.jibSheet = 0.7;
    }
    return;
  }
  for (int i = 0; i < n; i++) {
    // all level on their starboard close-hauled approach tracks, far enough back to creep up at ~40% speed and arrive one acceleration run from the line
    Polar pl = polar(spec->id, std::max(4.0, cfg.tws)); pl.up = std::min(pl.up, 50.0); double vUp = polarSpeed(spec->id, std::max(4.0, cfg.tws), pl.up) * KN * 0.93;   // (start approach no wider than 50 deg, as the AI sails it)
    double tauA = clampd(0.36 * std::pow(std::max(60.0, spec->mass), 0.38) * std::pow(10.6 / std::max(3.0, cfg.tws * 0.9), 1.8), 1.5, 30), TgoA = clampd(3 * tauA + 4, 10, 45);
    double pathBack = vUp * TgoA - 0.6 * vUp * tauA + 0.4 * vUp * std::max(0.0, std::max(30.0, seqLen) - TgoA - 2);
    Boat& b = *boats[i]; double across = (0.12 + 0.76 * (i + 0.5) / n - 0.5) * 0.9, back = clampd(pathBack * std::cos((pl.up + 3) * D2R), 40, 260);
    double slip = back * std::tan((pl.up + 3 + 13) * D2R);   // boats crab to leeward while creeping at low speed: start them up-track of where the geometry says   // on the boat's starboard close-hauled approach track to its slot on the line
    b.x = mid.x + rt.x * (across * lineLen + slip) - up.x * back; b.z = mid.z + rt.z * (across * lineLen + slip) - up.z * back;
    b.psi = wrapPi(cfg.twd * D2R - 50 * D2R); b.u = 1.2; b.mainSheet = 0.6; b.jibSheet = 0.6;
  }
}
// Rules situations: the player and one other boat are put down already racing, on courses that bring them together in
// about twenty seconds. The other boat sails a set piece (AIController::script) so the meeting happens every time.
//   port / stbd      opposite tacks on the beat (rule 10): the player on port / on starboard
//   windward / leeward   same tack, overlapped (rule 11): the player to windward of a boat that luffs / to leeward of one bearing away
//   astern           catching a slower boat from clear astern (rule 12)
//   portlay          the player on port meets a starboard-tack boat at the windward mark (rule 10 still; rule 18 does not apply)
//   markin / markout overlapped into the zone at the leeward mark (rule 18): the player inside / outside
void Sim::placeSituation() {
  const std::string& id = cfg.situation; Boat& me = *player; if (boats.size() < 2) return; Boat& ot = *boats[1];
  double tws = std::max(4.0, cfg.tws); Polar pl = polar(spec->id, tws); double upA = std::min(pl.up, 50.0), v = polarSpeed(spec->id, tws, upA) * KN, loa = spec->loa, T = 22;
  V2 up = course->start.up; const Mark& W = course->marks[course->legs[0].mark];
  V2 C = course->start.mid + (V2{W.x, W.z} - course->start.mid) * 0.45;
  double twd = Env::windAt(C.x, C.z, 0).twd;                           // the wind where they meet (the shore bends it away from the course wind)
  double hS = twd - upA, hP = twd + upA;                       // close-hauled headings: starboard tack, port tack
  auto dir = [](double h) { return V2{std::sin(h * D2R), -std::cos(h * D2R)}; };
  auto put = [&](Boat& b, V2 p, double h, double u, int leg) {
    b.x = p.x; b.z = p.z; b.psi = wrapPi(h * D2R); b.u = u; b.v = 0; b.r = 0; b.mainSheet = b.jibSheet = leg % 2 ? 0.85 : 0.12;
    b.race.started = true; b.race.ocsChecked = true; b.race.startT = 0; b.race.leg = leg; b.race.lastPos = p; b.race.hasPrevAng = false;
  };
  auto hold = [&](double twa, double speed, bool avoid, double until) { if (ot.ai) { ot.ai->script.on = true; ot.ai->script.twa = twa; ot.ai->script.speed = speed; ot.ai->script.avoid = avoid; ot.ai->script.until = until; ot.ai->playShifts = false; } };
  if (id == "port" || id == "stbd") {
    Boat& onP = id == "port" ? me : ot; Boat& onS = id == "port" ? ot : me;
    put(onP, C - dir(hP) * (v * T), hP, v, 0); put(onS, C - dir(hS) * (v * T), hS, v, 0); hold(0, 0, true, 60);
  } else if (id == "windward" || id == "leeward") {
    // both on starboard tack, a length and a half apart; the boat to windward is the one on the right looking along the course
    V2 f = dir(hS), wv = rightOf(f); Boat& wb = id == "windward" ? me : ot; Boat& lb = id == "windward" ? ot : me;
    put(lb, C, hS, v, 0); put(wb, C + wv * (loa * 0.8 + spec->beam) - f * (loa * 0.25), hS, v, 0);
    if (id == "windward") hold(upA - 13, 0, false, 45); else hold(upA + 12, 0, true, 45);
  } else if (id == "cover") {
    // the covering drill: the player a few lengths ahead and to windward of one boat, both beating on starboard; she
    // sails her own race from here (and will tack away when she is in dirty air)
    V2 f = dir(hS), wv = rightOf(f); put(me, C, hS, v, 0); put(ot, C - f * (loa * 3.0) - wv * (loa * 1.0), hS, v, 0);
  } else if (id == "astern") {
    V2 f = dir(hS); put(ot, C, hS, v * 0.6, 0); put(me, C - f * (loa * 4.5), hS, v, 0); hold(0, 0.55, false, 70);
  } else if (id == "portlay") {
    V2 M = V2{W.x, W.z} - dir(hS) * (loa * 3.5) + rightOf(dir(hS)) * (W.r + spec->beam + 2);   // on the starboard layline, 3.5 lengths short of the mark
    put(ot, M - dir(hS) * (v * T), hS, v, 0); put(me, M - dir(hP) * (v * T), hP, v, 0); hold(0, 0, true, 16);
  } else if (id == "markin" || id == "markout") {
    int li = (int)course->legs.size() > 1 && course->legs[1].mark >= 0 ? 1 : 0; const Leg& lg = course->legs[li]; const Mark& L = course->marks[lg.mark];
    V2 d = V2{L.x - W.x, L.z - W.z}; d = d * (1.0 / std::max(1.0, len(d))); V2 r = rightOf(d) * (lg.portRounding ? 1.0 : -1.0);   // toward the side the boats pass on
    double dn = std::min(pl.dn, 165.0), vd = polarSpeed(spec->id, tws, dn) * KN, hd = std::atan2(d.x, -d.z) * R2D;
    V2 base = V2{L.x, L.z} - d * (loa * 12) + r * (L.r + loa * 0.9);
    Boat& in = id == "markin" ? me : ot; Boat& out = id == "markin" ? ot : me;
    put(in, base, hd, vd, li); put(out, base + r * (spec->beam * 2.2 + 2.0), hd, vd, li);
    (void)up;
  }
}
void Sim::msg(const std::string& text, const std::string& kind) { messages.push_back({text, kind, t}); if (messages.size() > 30) messages.erase(messages.begin()); }
void Sim::updateEnv(Boat& b, double dt, bool force) {
  b.envT -= dt;
  Env::Wind w = Env::windAt(b.x, b.z, t);
  if (b.envT <= 0 || force) {
    b.envT = 0.25;
    b.shore = Env::shoreFactor(b.x, b.z, w.twd);
    DepthInfo d = Geo::depthAt(b.x, b.z); b.depth = d.depth; b.sd = d.sd; b.lake = d.lake; b.depthSrc = d.src;
    V2 c = Env::currentAt(b.x, b.z, t); b.curX = c.x; b.curZ = c.z;
    if (b.isPlayer || force) { V2 up = upVec(w.twd); b.fetchM = Geo::fetch(b.x, b.z, up.x, up.z); Env::Sea s = Env::seaStateAt(b.x, b.z, w.tws * b.shore, b.fetchM, w.twd, t); b.seaHs = s.hs; b.seaLp = s.lp; b.hasSea = true; }
  }
  b.setWind(w.tws * b.shore * (course ? 1 - shadowAt(b) : 1.0), w.twd - (course ? b.tack() * bendAt(b) : 0.0)); b.gust = w.gust;
}
void Sim::step(double dt, const std::function<void(Boat&, double)>& input) {
  t += dt;
  Boat& ps = *player;
  if (ps.hasSea) {
    double hs = Env::waveHs + (ps.seaHs - Env::waveHs) * std::min(1.0, dt * 0.2), lp = Env::waveLp + (ps.seaLp - Env::waveLp) * std::min(1.0, dt * 0.2);
    Env::waveRefX = ps.x; Env::waveRefZ = ps.z; Env::waveRefT = t;
    double dd = std::fabs(wrapPi((wrap360(ps.twdW + 180) - Env::waveDir) * D2R)) * R2D;
    if (std::fabs(hs - Env::waveHs) > 0.004 || std::fabs(lp - Env::waveLp) > 0.03 || dd > 0.5) Env::setWaves(hs, lp, dd > 0.5 ? Env::waveDir + clampd(wrapPi((wrap360(ps.twdW + 180) - Env::waveDir) * D2R) * R2D, -0.5, 0.5) : Env::waveDir);
  }
  for (auto& bp : boats) {
    Boat& b = *bp;
    updateEnv(b, dt, false);
    if ((b.race.finished || rx[b.id].excluded) && !b.isPlayer) { if (cfg.mode == "distance" || rx[b.id].excluded) b.ai->update(dt); b.mainSheet = std::max(b.mainSheet, 0.85); b.jibSheet = std::max(b.jibSheet, 0.85); b.kiteUp = false; }
    else if (b.isPlayer) { if (input) input(b, dt); }
    else b.ai->update(dt);
    waveUnder(b);
    b.step(dt, Env::waveHs);
    groundCheck(b, dt);
    trackTack(b);
  }
  if (course) { collisions(dt); if (umpired || cfg.mode == "buoy") nearMisses(); raceLogic(dt); startChecks(raceClock()); committee(raceClock()); }
  sequence();
  if (trial && raceClock() >= 0 && !ps.race.finished && (recT < 0 || t - recT > 0.25)) { recT = t; record.push_back({(float)raceClock(), (float)ps.x, (float)ps.z, (float)ps.psi, (float)ps.phi, (float)ps.boomAngle}); }
}
// The sea surface under a boat: the same waves the renderer draws, sampled at the bow, the stern and either side
// (over most of the waterline: waves much shorter than the boat average out along it).
void Sim::waveUnder(Boat& b) {
  if (Env::waveHs < 0.03 || b.capsized) { b.waveSx = b.waveSy = b.waveU = 0; return; }
  const BoatSpec& S = *b.spec; V2 f = b.fwd(), s = b.stb(); double L = S.lwl * 0.42, B = std::max(0.5, S.bwl * 0.45);
  double hB = Env::waveHeight(b.x + f.x * L, b.z + f.z * L, t), hS = Env::waveHeight(b.x - f.x * L, b.z - f.z * L, t);
  double hP = Env::waveHeight(b.x - s.x * B, b.z - s.z * B, t), hR = Env::waveHeight(b.x + s.x * B, b.z + s.z * B, t);
  b.waveSx = (hB - hS) / (2 * L); b.waveSy = (hR - hP) / (2 * B);
  V2 o = Env::waveOrbital(b.x, b.z, t); b.waveU = o.x * f.x + o.z * f.z;
}
void Sim::groundCheck(Boat& b, double dt) {
  double draft = b.spec->draft;
  auto grad = [&](double& gx, double& gz) { double e = 20; gx = Geo::depthAt(b.x + e, b.z).depth - Geo::depthAt(b.x - e, b.z).depth; gz = Geo::depthAt(b.x, b.z + e).depth - Geo::depthAt(b.x, b.z - e).depth; double gl = std::hypot(gx, gz); if (gl == 0) gl = 1; gx /= gl; gz /= gl; };
  bool light = b.spec->isDinghy() || b.spec->isCat();
  if (b.depth >= 0 && b.depth < draft + 0.3 && std::hypot(b.u, b.v) < 0.5) b.groundT += dt; else if (b.depth > draft + 0.6 || b.depth < 0) b.groundT = 0;
  if (b.groundT > 20 && b.depth >= 0) {  // stuck on a flat shoal: the crew pushes/kedges off toward the deepest water nearby
    double best = b.depth, bx = 0, bz = 0;
    for (double rr : {30.0, 80.0, 200.0}) for (int k = 0; k < 16; k++) { double h = k * 22.5 * D2R, x = b.x + std::sin(h) * rr, z = b.z - std::cos(h) * rr; double dd = Geo::depthAt(x, z).depth; if (dd > best + 0.05) { best = dd; bx = std::sin(h); bz = -std::cos(h); } }
    b.x += bx * 0.8 * dt; b.z += bz * 0.8 * dt;
  }
  if (b.depth >= 0 && b.depth < draft && !(light && b.depth > 0.12)) {  // boards and rudders kick up; a dinghy hull floats in a few inches
    if (!b.aground) { b.aground = true; stats.groundings++; if (b.isPlayer) msg("Aground! Steer for deeper water.", "warn"); }
    // the keel drags: motion toward shallower water stops, motion toward deeper water is only slowed
    double gx, gz; grad(gx, gz);
    V2 f = b.fwd(), sd = b.stb(); double vx = f.x * b.u + sd.x * b.v, vz = f.z * b.u + sd.z * b.v, vd = vx * gx + vz * gz;
    if (vd < 0) { vx -= vd * gx; vz -= vd * gz; }
    vx *= std::max(0.0, 1 - 0.8 * dt); vz *= std::max(0.0, 1 - 0.8 * dt);
    b.u = vx * f.x + vz * f.z; b.v = vx * sd.x + vz * sd.z; b.r *= std::max(0.0, 1 - 2 * dt);
    b.x += gx * 0.4 * dt; b.z += gz * 0.4 * dt;
  } else if (b.depth < 0) {
    // on the beach: slide back toward open water. Land reads as a flat -1 m (no gradient to follow) and a thin strip of it
    // can wall in a pocket of charted water, so the boat is moved toward the deepest water within a few hundred metres
    // (a Laser sat on the Ithaca flats for 75 minutes, and then shuttled between a pocket and its wall)
    b.aground = true; double gx = 0, gz = 0, bestD = 0;
    for (double rr : {40.0, 100.0, 250.0, 600.0}) {
      for (int k = 0; k < 16; k++) { double h = k * 22.5 * D2R, x = b.x + std::sin(h) * rr, z = b.z - std::cos(h) * rr; double dd = Geo::depthAt(x, z).depth; if (dd > bestD + 0.05) { bestD = dd; gx = std::sin(h); gz = -std::cos(h); } }
      if (bestD > 3) break;
    }
    b.x += gx * 2 * dt; b.z += gz * 2 * dt; b.u *= 0.9; b.v *= 0.9;
  } else b.aground = false;
}
void Sim::trackTack(Boat& b) {
  double twa = b.twa() * R2D;
  if (b.hasPrevTwa && sgn(twa) != sgn(b.prevTwa) && std::fabs(twa) < 60) b.tacking = true;
  if (b.tacking && std::fabs(twa) >= 36) b.tacking = false;
  b.prevTwa = twa; b.hasPrevTwa = true;
}
static const char* flagName(const std::string& f) {
  if (f == "P") return "P flag"; if (f == "I") return "I flag (round-an-end rule)"; if (f == "Z") return "Z flag (20% penalty)";
  if (f == "U") return "U flag (disqualification)"; if (f == "black") return "black flag (disqualification)"; return "P flag";
}
void Sim::sequence() {
  if (!course) return;
  double rc = raceClock();
  bool longSeq = seqLen >= 180;
  double warn = -seqLen, prep = longSeq ? -seqLen + 60 : -seqLen;
  auto once = [&](double at) { if (rc >= at && rc - at < 2 && std::find(signalsDone.begin(), signalsDone.end(), at) == signalsDone.end()) { signalsDone.push_back(at); return true; } return false; };
  auto setFlag = [&](const std::string& f, bool up) { auto it = std::find(cbFlags.begin(), cbFlags.end(), f); if (up && it == cbFlags.end()) cbFlags.push_back(f); if (!up && it != cbFlags.end()) cbFlags.erase(it); };
  if (fsDownT > 0 && t >= fsDownT) { fsDownT = -1; setFlag("FS", false); msg("First Substitute down - new warning signal in one minute", "signal"); events.push_back({"horn"}); }
  if (fsDownT > 0) return;
  if (longSeq) {
    if (once(warn)) { setFlag("class", true); msg("Warning signal - class flag up", "signal"); events.push_back({"horn"}); if (!course->board.empty()) msg("Course board: " + course->board, "info"); }
    if (once(prep)) { setFlag(startFlag, true); msg(std::string("Preparatory signal - ") + flagName(startFlag) + " up" + (cfg.mode == "match" ? ": enter the pre-start area now" : ""), "signal"); events.push_back({"horn"}); }
    if (once(-60)) { setFlag(startFlag, false); msg(std::string("One minute - ") + flagName(startFlag) + " down" + (startFlag != "P" ? ": stay out of the triangle!" : ""), "signal"); events.push_back({"horn", true}); }
  } else {
    if (once(warn)) { setFlag("class", true); setFlag(startFlag, true); msg(std::string("Sequence started - ") + flagName(startFlag), "signal"); events.push_back({"horn"}); if (!course->board.empty()) msg("Course board: " + course->board, "info"); }
    if (once(-60)) { setFlag(startFlag, false); msg("One minute", "signal"); events.push_back({"horn", true}); }
    if (once(-30)) { msg("30 seconds", "signal"); events.push_back({"horn"}); }
  }
  if (once(0)) {
    setFlag("class", false); msg("Start!", "signal"); events.push_back({"horn"});
    // over the line at the gun: individual recall (X), or a general recall if too many to identify
    int over = 0, racing = 0;
    for (auto& bp : boats) { if (X(*bp).excluded) continue; racing++; if (lineSide(*bp) > 0 && !bp->race.started) over++; }
    if (cfg.mode != "match" && racing >= 4 && over >= std::max(3, (int)std::ceil(racing * 0.35)) && generalRecalls < 2) { generalRecall(); return; }
  }
  if (xFlagUntil > 0) {
    bool anyOcs = false; for (auto& bp : boats) if (bp->race.ocs || X(*bp).mustRoundEnd) anyOcs = true;
    if (!anyOcs || rc > 240 || t > xFlagUntil) { xFlagUntil = -1; setFlag("X", false); }
  }
}
void Sim::generalRecall() {
  generalRecalls++;
  cbFlags = {"FS"}; fsDownT = t + 30;
  std::string prev = startFlag;
  startFlag = startFlag == "P" ? "I" : startFlag == "I" ? "Z" : "black";
  msg("General recall - First Substitute (two horns). Next start under the " + std::string(flagName(startFlag)), "penalty"); events.push_back({"recall", true});
  gunT = t + 30 + 60 + seqLen; signalsDone.clear(); xFlagUntil = -1;
  for (auto& bp : boats) {
    RaceState& R = bp->race; RaceExtra& E = X(*bp);
    R.started = false; R.ocs = false; R.ocsChecked = false; R.hasPreSide = false; R.startT = 0;
    E.mustRoundEnd = false; E.inTriT = -1; E.entered = false;
    if (E.code == "UFD") { E.code.clear(); E.excluded = false; }   // RRS 30.3: U flag penalties lapse when the race is restarted
    if (bp->ai) bp->ai->resetStart();
  }
}
bool Sim::inTriangle(const Boat& b) const {
  if (!course || course->marks.empty()) return false;
  V2 f = b.fwd(); V2 p{b.x + f.x * b.spec->loa / 2, b.z + f.z * b.spec->loa / 2};
  V2 a = course->start.pin, c = course->start.cb, m{course->marks[0].x, course->marks[0].z};
  auto cr = [](V2 o, V2 u, V2 v) { return (u.x - o.x) * (v.z - o.z) - (u.z - o.z) * (v.x - o.x); };
  double d1 = cr(p, a, c), d2 = cr(p, c, m), d3 = cr(p, m, a);
  bool neg = d1 < 0 || d2 < 0 || d3 < 0, pos = d1 > 0 || d2 > 0 || d3 > 0;
  return !(neg && pos);
}
// start-flag rules in the last minute (RRS 30) and match-race entry (C3.1)
void Sim::startChecks(double rc) {
  if (!course || fsDownT > 0) return;
  if (rc >= -60 && rc < 0 && startFlag != "P") {
    for (auto& bp : boats) {
      Boat& b = *bp; RaceExtra& E = X(b); if (E.excluded || !inTriangle(b)) continue;
      if (startFlag == "I" && !E.mustRoundEnd) { E.mustRoundEnd = true; if (b.isPlayer) msg("I flag: you were in the triangle - return round an end of the line to start", "penalty"); }
      if (startFlag == "Z" && !E.zfp) { E.zfp = true; msg(b.isPlayer ? std::string("Z flag: you were in the triangle - 20% scoring penalty") : b.sailNo + " - Z flag penalty", "penalty"); }
      if ((startFlag == "U" || startFlag == "black") && E.code.empty()) {
        E.code = startFlag == "U" ? "UFD" : "BFD"; E.excluded = true;
        msg(b.isPlayer ? "You were in the triangle in the last minute: " + E.code + " - disqualified without a hearing" : b.sailNo + " " + E.code + " (sail number posted)", "penalty");
      }
    }
  }
  if (cfg.mode == "match") {
    V2 rt = rightOf(course->start.up); double half = len(course->start.cb - course->start.pin) / 2;
    for (auto& bp : boats) {
      Boat& b = *bp; RaceExtra& E = X(b); double side = lineSide(b), lat = dot(V2{b.x - course->start.mid.x, b.z - course->start.mid.z}, rt);
      bool ownEnd = E.team == 0 ? lat < -half : lat > half;
      if (rc >= -240 && rc < -120 && !E.entered && E.hasSide && E.lastSide > 0 && side <= 0 && ownEnd) { E.entered = true; if (b.isPlayer) msg("Entered the pre-start area", "good"); }
      E.lastSide = side; E.hasSide = true;
      if (rc >= -120 && rc < -118 && !E.entered) { E.entered = true; penalize(b, "C3.1 - late entry", nullptr, 1); }
    }
  }
}
double Sim::lineSide(const Boat& b) const {
  const StartLine& c = course->start; V2 f = b.fwd();
  double bx = b.x + f.x * b.spec->loa / 2, bz = b.z + f.z * b.spec->loa / 2;
  return (bx - c.mid.x) * c.up.x + (bz - c.mid.z) * c.up.z;
}
bool Sim::withinLine(const Boat& b) const {
  const StartLine& c = course->start; V2 rt = rightOf(c.up);
  double s = (b.x - c.mid.x) * rt.x + (b.z - c.mid.z) * rt.z;
  return std::fabs(s) <= len(c.cb - c.pin) / 2 + 2;
}
void Sim::raceLogic(double) {
  double rc = raceClock(); Course& c = *course;
  // once the fleet is away, the start line ends stop being obstacles on later legs (the committee lifts the pin)
  if (rc > 25 && c.type == "buoy") for (auto& m : c.marks) if ((m.id == "PIN" || m.id == "CB") && m.r > 0) {
    bool anyUnstarted = false; for (auto& bp : boats) if (!bp->race.started && !bp->race.finished && !X(*bp).excluded) anyUnstarted = true;
    if ((!anyUnstarted && rc > 75) || (!anyUnstarted && m.id == "PIN") || rc > 300) m.r = 0;
  }
  for (auto& bp : boats) {
    Boat& b = *bp; RaceState& R = b.race; RaceExtra& E = X(b);
    if (R.finished || E.excluded) continue;
    V2 prev = R.lastPos, cur{b.x, b.z};
    if (!R.started) {
      double side = lineSide(b);
      if (rc < 0 || fsDownT > 0) { R.preSide = side; R.hasPreSide = true; }
      else {
        if (rc < 1.5 && !R.ocsChecked) {
          R.ocsChecked = true;
          if (side > 0) {
            R.ocs = true; stats.ocs++; if (startFlag == "I") E.mustRoundEnd = true;
            if (b.isPlayer) msg(E.mustRoundEnd ? "OCS under the I flag - go back round an end of the line and restart." : "OCS - you were over the line at the gun. Dip back below the line and restart.", "penalty"); else msg(b.sailNo + " is OCS");
            events.push_back({"recall"});
            if (std::find(cbFlags.begin(), cbFlags.end(), "X") == cbFlags.end()) { cbFlags.push_back("X"); xFlagUntil = t + 240; msg("Individual recall - X flag", "signal"); }
          }
        }
        bool wasAbove = (R.hasPreSide ? R.preSide : -1) > 0;
        if (E.mustRoundEnd) {   // RRS 30.1: back to the pre-start side across an extension of the line
          if (wasAbove && side <= 0 && !withinLine(b)) { E.mustRoundEnd = false; R.ocs = false; if (b.isPlayer) msg("Back round the end - now start.", "good"); }
        } else if (R.ocs) { if (side < -1) { R.ocs = false; if (b.isPlayer) msg("Cleared - now start properly."); } }
        else if (side > 0 && !wasAbove && withinLine(b)) { R.started = true; R.startT = rc; if (b.isPlayer) { char s[64]; std::snprintf(s, 64, "Started +%.1f s", rc); msg(s, "good"); } }
        R.preSide = side; R.hasPreSide = true;
      }
      R.lastPos = cur; continue;
    }
    const Leg& leg = c.legs[R.leg];
    auto sweepRound = [&](const Mark& m, bool port, double& sw, double& pa, bool& hp) {
      double rx2 = b.x - m.x, rz = b.z - m.z, d = std::hypot(rx2, rz), ang = std::atan2(-rz, rx2), nearR = std::max(60.0, b.spec->loa * 8);
      if (d < nearR) {
        if (hp) sw += wrapPi(ang - pa);
        pa = ang; hp = true;
        return (port && sw >= 150 * D2R) || (!port && sw <= -150 * D2R);
      }
      if (d > nearR * 2.5) sw = 0; hp = false; return false;
    };
    if (leg.type == "round") {
      if (sweepRound(c.marks[leg.mark], leg.portRounding, R.sweep, R.prevAng, R.hasPrevAng)) advanceLeg(b);
    } else if (leg.type == "gate") {  // either gate mark: the right-hand one (looking upwind) to port, the left-hand one to starboard
      bool a = sweepRound(c.marks[leg.mark], true, R.sweep, R.prevAng, R.hasPrevAng), b2 = sweepRound(c.marks[leg.mark2], false, E.sweep2, E.prevAng2, E.hasPrev2);
      if (a || b2) { E.sweep2 = 0; E.hasPrev2 = false; advanceLeg(b); }
    } else if (leg.type == "pass") {
      const Mark& m = c.marks[leg.mark];
      if (std::hypot(b.x - m.x, b.z - m.z) < leg.radius) advanceLeg(b);
    } else if (leg.type == "finish") {
      if (segCross(prev, cur, leg.a, leg.b)) {
        if (umpired && R.penalty > 0) { if (b.isPlayer) msg("Umpires: you can't finish with a penalty outstanding - do your turn and cross again", "penalty"); }
        else finishBoat(b);
      }
    }
    R.lastPos = cur;
  }
  for (auto& bp : boats) {
    Boat& b = *bp; RaceState& R = b.race;
    if (R.penalty > 0 && std::fabs(b.headingTurn - R.penaltyStart) >= R.penalty * 2 * PI - 0.35) {
      R.penalty = 0; if (b.isPlayer) msg("Penalty turns completed.", "good"); else msg(b.sailNo + " completed penalty turns");
      for (auto& in : incidents) if (in.fouler == b.id && !in.heard && in.t <= R.penaltyT + 0.5 && in.t >= R.penaltyT - 120) in.penaltyTaken = true;   // exonerated for the incident(s) this penalty was for (RRS 44.1)
    }
  }
  std::vector<std::pair<double, Boat*>> sc;
  for (auto& bp : boats) sc.push_back({progressScore(*bp), bp.get()});
  std::sort(sc.begin(), sc.end(), [](auto& a, auto& b) { return a.first > b.first; });
  for (size_t i = 0; i < sc.size(); i++) sc[i].second->race.rank = (int)i + 1;
  if (!heardAll) { bool all = true; for (auto& bp : boats) if (!bp->race.finished && !X(*bp).excluded) all = false; if (all) hearings(); }
}
double Sim::progressScore(Boat& b) {
  RaceState& R = b.race;
  if (R.finished) return 1e9 - R.finishT;
  if (X(b).excluded) return -2e6;
  if (!R.started) return -1e6 + lineSide(b);
  const Leg& leg = course->legs[std::min(R.leg, (int)course->legs.size() - 1)];
  V2 tg = leg.type == "finish" ? (leg.a + leg.b) * 0.5 : V2{course->marks[leg.mark].x, course->marks[leg.mark].z};
  if (leg.type == "gate") tg = (tg + V2{course->marks[leg.mark2].x, course->marks[leg.mark2].z}) * 0.5;
  double d = std::hypot(b.x - tg.x, b.z - tg.z); R.dist = d;
  return R.leg * 1e6 - d;
}
void Sim::advanceLeg(Boat& b) {
  RaceState& R = b.race; const Leg& leg = course->legs[R.leg];
  R.leg++; R.sweep = 0; R.hasPrevAng = false;
  if (legT.size() != boats.size()) legT.assign(boats.size(), {});
  legT[b.id].push_back(raceClock());
  if (b.isPlayer) { msg(leg.name + " rounded - " + course->legs[R.leg].name + " next", "good"); events.push_back({"mark"}); }
}
void Sim::finishBoat(Boat& b) {
  RaceState& R = b.race; R.finished = true; R.finishT = raceClock();
  if (legT.size() != boats.size()) legT.assign(boats.size(), {});
  legT[b.id].push_back(R.finishT);
  R.corrected = R.finishT * (cfg.mixed ? handicapFactor(*b.spec) : 1.0);
  int place = 0; for (auto& o : boats) if (o->race.finished) place++;
  R.place = place;
  if (std::find(cbFlags.begin(), cbFlags.end(), "blue") == cbFlags.end()) cbFlags.push_back("blue");
  if (b.isPlayer) {
    events.push_back({"finish"});
    bool open = false; for (auto& in : incidents) if (in.fouler == b.id && in.protested && !in.penaltyTaken && !in.heard) open = true;
    msg("Finished " + ordinal(place) + " in " + fmtTime(R.finishT) + (open ? " - there is a protest against you, to be heard after racing" : ""), open ? "penalty" : "good");
    if (trial && !R.dsq && (ghost.empty() || R.finishT < ghostTime)) { ghostTime = R.finishT; saveGhost(); newBest = true; msg("New personal best! Ghost saved.", "good"); }
  } else events.push_back({"other-finish"});
}
std::pair<Boat*, std::string> Sim::whoKeepsClear(Boat* A, Boat* B) {
  RaceState &RA = A->race, &RB = B->race;
  if (RA.penalty > 0 && !(RB.penalty > 0)) return {A, "Rule 21 - taking a penalty"};
  if (RB.penalty > 0 && !(RA.penalty > 0)) return {B, "Rule 21 - taking a penalty"};
  // a boat that hasn't started (or is returning after OCS) keeps clear of boats that have, after the gun
  if (course && raceClock() > 0 && RA.started != RB.started) return RA.started ? std::make_pair(B, std::string("Rule 21 - returning to start")) : std::make_pair(A, std::string("Rule 21 - returning to start"));
  auto astern = [](Boat* X, Boat* Y) { V2 f = Y->fwd(); V2 sternY{Y->x - f.x * Y->spec->loa / 2, Y->z - f.z * Y->spec->loa / 2}; V2 fx = X->fwd(); V2 bowX{X->x + fx.x * X->spec->loa / 2, X->z + fx.z * X->spec->loa / 2}; return (bowX.x - sternY.x) * f.x + (bowX.z - sternY.z) * f.z < 0; };
  // rule 18 mark-room: in the zone, the inside overlapped boat (or the boat clear ahead) is given room,
  // except between boats on opposite tacks on a beat to windward
  if (course && RA.leg == RB.leg && RA.started && RB.started && RA.leg < (int)course->legs.size()) {
    const Leg& leg = course->legs[RA.leg];
    if (leg.type == "round") {
      const Mark& m = course->marks[leg.mark]; double zone = 3 * std::max(A->spec->loa, B->spec->loa) + 6;
      double dA = std::hypot(A->x - m.x, A->z - m.z), dB = std::hypot(B->x - m.x, B->z - m.z);
      bool beatOpp = A->tack() != B->tack() && std::fabs(A->twa()) < 80 * D2R && std::fabs(B->twa()) < 80 * D2R;
      if (dA < zone && dB < zone && !beatOpp) {
        if (astern(A, B)) return {A, "Rule 18 - mark-room (clear astern)"};
        if (astern(B, A)) return {B, "Rule 18 - mark-room (clear astern)"};
        return dA > dB ? std::make_pair(A, std::string("Rule 18 - mark-room")) : std::make_pair(B, std::string("Rule 18 - mark-room"));
      }
    }
  }
  if (A->tacking && !B->tacking) return {A, "Rule 13 - while tacking"};
  if (B->tacking && !A->tacking) return {B, "Rule 13 - while tacking"};
  if (A->tack() != B->tack()) return A->tack() < 0 ? std::make_pair(A, std::string("Rule 10 - port/starboard")) : std::make_pair(B, std::string("Rule 10 - port/starboard"));
  if (astern(A, B)) return {A, "Rule 12 - clear astern"};
  if (astern(B, A)) return {B, "Rule 12 - clear astern"};
  V2 up = upVec(A->twdW); double wA = A->x * up.x + A->z * up.z, wB = B->x * up.x + B->z * up.z;
  return wA > wB ? std::make_pair(A, std::string("Rule 11 - windward boat")) : std::make_pair(B, std::string("Rule 11 - windward boat"));
}
static double& lastContact(Boat& b, const std::string& key) { for (auto& p : b.lastContact) if (p.first == key) return p.second; b.lastContact.push_back({key, -1e9}); return b.lastContact.back().second; }
void Sim::collisions(double) {
  auto capsule = [](Boat& b, V2& a, V2& c, double& r) { double L = b.spec->loa / 2 * 0.92; V2 f = b.fwd(); a = {b.x + f.x * L, b.z + f.z * L}; c = {b.x - f.x * L, b.z - f.z * L}; r = b.spec->beam / 2 * 0.8; };
  for (size_t i = 0; i < boats.size(); i++) for (size_t j = i + 1; j < boats.size(); j++) {
    Boat &A = *boats[i], &B = *boats[j];
    if (A.race.finished || B.race.finished || rx[A.id].excluded || rx[B.id].excluded) continue;
    double dx = A.x - B.x, dz = A.z - B.z, lim = (A.spec->loa + B.spec->loa) / 2 + 2;
    if (dx * dx + dz * dz > lim * lim) continue;
    V2 a0, a1, b0, b1; double ra, rb; capsule(A, a0, a1, ra); capsule(B, b0, b1, rb);
    PSD d = segSegDist(a0, a1, b0, b1); double gap = d.dist - ra - rb;
    if (gap < 0.0) {
      double& last = lastContact(A, std::to_string(B.id));
      if (cfg.rules && t - last > 8 && (A.race.started || raceClock() < 0)) {
        last = t; auto g = whoKeepsClear(&A, &B);
        if (!(g.first->race.penalty > 0)) foul(*g.first, g.first == &A ? &B : &A, g.second, true);
      }
      if (gap < 0) {
        double& lc = lastContact(A, "c" + std::to_string(B.id));
        if (t - lc > 5) { lc = t; stats.contacts++;
          if (std::getenv("LFX_CONTACT")) { auto g = whoKeepsClear(&A, &B); std::printf("    CONTACT rc %6.1f %d(%s u%.1f twa%4.0f pen%.0f) x %d(%s u%.1f twa%4.0f pen%.0f) keepclear=%d %s dist %.1f\n", raceClock(), A.id, A.ai ? A.ai->mode.c_str() : "-", A.u, A.twa() * R2D, A.race.penalty, B.id, B.ai ? B.ai->mode.c_str() : "-", B.u, B.twa() * R2D, B.race.penalty, g.first->id, g.second.c_str(), std::hypot(A.x - B.x, A.z - B.z)); } }
        double push = -gap / 2 + 0.02;
        A.x += d.nx * push; A.z += d.nz * push; B.x -= d.nx * push; B.z -= d.nz * push;
        {  // inelastic impulse along the contact normal so hulls bounce apart instead of sticking together
          V2 fa = A.fwd(), sa = A.stb(), fb = B.fwd(), sb = B.stb();
          double vax = fa.x * A.u + sa.x * A.v, vaz = fa.z * A.u + sa.z * A.v, vbx = fb.x * B.u + sb.x * B.v, vbz = fb.z * B.u + sb.z * B.v;
          double vn = (vax - vbx) * d.nx + (vaz - vbz) * d.nz;
          if (vn < 0.25) {
            double mA = A.spec->mass, mB = B.spec->mass, j = (0.25 - vn) * 1.3;
            double dA = j * mB / (mA + mB), dB = j * mA / (mA + mB);
            A.u += dA * (d.nx * fa.x + d.nz * fa.z); A.v += dA * (d.nx * sa.x + d.nz * sa.z);
            B.u -= dB * (d.nx * fb.x + d.nz * fb.z); B.v -= dB * (d.nx * sb.x + d.nz * sb.z);
          }
          A.u *= 0.98; B.u *= 0.98;
        }
        if (A.isPlayer || B.isPlayer) events.push_back({"bump"});
      }
    }
  }
  for (auto& bp : boats) {
    Boat& b = *bp; if (b.race.finished || rx[b.id].excluded) continue;
    for (auto& m : course->marks) {
      if (m.r <= 0) continue;
      double dx = b.x - m.x, dz = b.z - m.z; if (dx * dx + dz * dz > std::pow(b.spec->loa + m.r + 2, 2)) continue;
      V2 a0, a1; double r; capsule(b, a0, a1, r);
      PSD dd = pointSegDist({m.x, m.z}, a0, a1); double gap = dd.dist - r - m.r;
      if (gap < 0) {
        b.x -= dd.nx * gap * 1.05; b.z -= dd.nz * gap * 1.05;
        {  // remove the velocity component into the mark (slide off it rather than sticking)
          double ex = b.x - m.x, ez = b.z - m.z, el = std::max(0.01, std::hypot(ex, ez)); ex /= el; ez /= el;
          V2 f = b.fwd(), sd = b.stb(); double vx = f.x * b.u + sd.x * b.v, vz = f.z * b.u + sd.z * b.v, vn = vx * ex + vz * ez;
          if (vn < 0) { vx -= vn * ex * 1.2; vz -= vn * ez * 1.2; b.u = vx * f.x + vz * f.z; b.v = vx * sd.x + vz * sd.z; }
          b.u *= 0.97;
        }
        double& last = lastContact(b, "m" + m.id);
        double& lt = lastContact(b, "t" + m.id);
        if (t - lt > 8 && (m.kind == "buoy" || m.kind == "pin")) { lt = t; stats.markTouches++;
          if (std::getenv("LFX_MT")) { std::printf("    MT rc %6.1f id%d mark %s mode %s leg %d u %.1f twa %.0f pen %.0f |", raceClock(), b.id, m.id.c_str(), b.ai ? b.ai->mode.c_str() : "-", b.race.leg, b.u, b.twa() * R2D, b.race.penalty);
            for (auto& o : boats) if (o.get() != &b && std::hypot(o->x - b.x, o->z - b.z) < 25) std::printf(" [%d %s d%.0f twa%.0f]", o->id, o->ai ? o->ai->mode.c_str() : "-", std::hypot(o->x - b.x, o->z - b.z), o->twa() * R2D);
            std::printf("\n"); } }
        // one penalty per mark per minute: a boat pinned against a mark isn't penalised over and over
        if (cfg.rules && t - last > 60 && b.race.started && !(b.race.penalty > 0) && (m.kind == "buoy" || m.kind == "pin")) { last = t; foul(b, nullptr, "Rule 31 - touching a mark", true); }
        if (b.isPlayer) events.push_back({"bump"});
      }
    }
  }
}
void Sim::penalize(Boat& b, const std::string& rule, Boat* other, int turns) {
  int n = turns ? turns : cfg.penaltyTurns; RaceState& R = b.race;
  stats.penalties++; stats.rule(rule.substr(0, rule.find(" - "))); stats.lastFoulA = b.id; stats.lastFoulB = other ? other->id : -1;
  if (std::getenv("LFX_FOUL")) std::printf("    FOUL rc %6.1f %d(%s u%.1f twa%4.0f leg%d) %s vs %d(%s u%.1f twa%4.0f)\n", raceClock(), b.id, b.ai ? b.ai->mode.c_str() : "-", b.u, b.twa() * R2D, b.race.leg, rule.c_str(), other ? other->id : -1, other && other->ai ? other->ai->mode.c_str() : "-", other ? other->u : 0, other ? other->twa() * R2D : 0);
  R.penalty = std::min(std::max(R.penalty, 0.0) + n, n * 2.0); R.penaltyStart = b.headingTurn; R.penaltyT = t; R.penaltyRule = rule;
  std::string shortRule = rule.substr(rule.find(" - ") == std::string::npos ? 0 : rule.find(" - ") + 3);
  if (b.isPlayer) {
    msg("Penalty: " + rule + ". Sail clear and do " + (R.penalty == 1 ? std::string("one turn") : std::to_string((int)R.penalty) + " turns") + ".", "penalty"); events.push_back({"whistle"});
    // why, in plain words (the sailing school teaches the same sentences)
    static const std::pair<const char*, const char*> WHY[] = {
      {"Rule 10", "you were on port tack (wind over your left side), and port keeps clear of starboard"},
      {"Rule 11", "you were the windward boat - the one nearer the wind - and windward keeps clear of leeward"},
      {"Rule 12", "you were behind on the same tack, and the boat astern keeps clear of the boat ahead"},
      {"Rule 13", "you were still tacking, and a tacking boat keeps clear until it is sailing again"},
      {"Rule 18", "at the mark the other boat was entitled to room: it was inside you, or ahead, at the three-length zone"},
      {"Rule 21", "a boat doing penalty turns or going back to start keeps clear of the others"},
      {"Rule 31", "you touched a mark"}};
    for (auto& w : WHY) if (rule.rfind(w.first, 0) == 0) { msg(std::string("Why: ") + w.second + ".", "tip"); break; }
  }
  else if (other && other->isPlayer) msg(b.sailNo + " fouled you (" + shortRule + ") and must do turns.");
  else msg(b.sailNo + ": " + shortRule + " penalty");
}
// ---------------- fouls, protests and the hearing ----------------
void Sim::foul(Boat& f, Boat* o, const std::string& rule, bool contact) {
  if (!cfg.rules) return;
  bool mark = o == nullptr;
  Incident in; in.t = t; in.rc = raceClock(); in.fouler = f.id; in.other = o ? o->id : -1; in.rule = rule; in.contact = contact;
  incidents.push_back(in); Incident& I = incidents.back();
  std::string shortRule = rule.substr(rule.find(" - ") == std::string::npos ? 0 : rule.find(" - ") + 3);
  if (umpired) {  // on-the-water umpires decide at once (match and team racing: Y flag protests, penalty signalled with a flag)
    I.protested = true; I.heard = true; I.decision = "Umpire penalty";
    if (cfg.mode == "match" || cfg.mode == "team") msg(std::string(o && o->isPlayer ? "You hail Y - " : "") + "Umpires: penalty " + f.sailNo + " (" + shortRule + ")", "penalty");
    penalize(f, rule, o, cfg.mode == "match" ? 1 : mark ? 1 : 0);
    return;
  }
  double sk = f.ai ? std::min(1.0, f.ai->skill) : 1;
  if (f.isPlayer) {   // the player chooses: take the penalty (turns / V for a scoring penalty) or face a protest
    if (cfg.penaltyKind == "scp") msg("You fouled " + (o ? o->sailNo : std::string("a mark")) + " (" + shortRule + "). Press V for a scoring penalty or you may be protested.", "penalty");
    else penalize(f, rule, o, mark ? 1 : 0);
    Boat* prot = o;
    if (mark) { double best = 80; for (auto& bp : boats) if (bp.get() != &f && !bp->race.finished) { double d = std::hypot(bp->x - f.x, bp->z - f.z); if (d < best) { best = d; prot = bp.get(); } } }
    if (prot && frand() < (mark ? 0.7 : contact ? 0.95 : 0.6)) { I.protested = true; I.protestor = prot->id; msg(prot->sailNo + " hails \"Protest!\"" + (prot->spec->loa > 6 ? " and shows a red flag" : ""), "penalty"); }
    return;
  }
  // an AI sailor usually owns up and takes the penalty
  double pTake = (contact ? 0.72 : 0.45) + 0.2 * sk;
  if (frand() < pTake) {
    if (cfg.penaltyKind == "scp") { X(f).scp++; I.penaltyTaken = true; msg(f.sailNo + " shows a yellow flag: scoring penalty (" + shortRule + ")"); }
    else penalize(f, rule, o, mark ? 1 : 0);
    return;
  }
  if (o && o->isPlayer) { msg(f.sailNo + " fouled you (" + shortRule + ") and is not taking a penalty - press Y to protest", "penalty"); return; }
  if (o && frand() < (contact ? 0.9 : 0.5)) { I.protested = true; I.protestor = o->id; msg(o->sailNo + " protests " + f.sailNo + " (" + shortRule + ")"); }
  else if (mark && frand() < 0.4) {
    for (auto& bp : boats) if (bp.get() != &f && !bp->isPlayer && std::hypot(bp->x - f.x, bp->z - f.z) < 80) { I.protested = true; I.protestor = bp->id; msg(bp->sailNo + " protests " + f.sailNo + " for touching a mark"); break; }
  }
}
bool Sim::playerProtest() {
  Boat& p = *player;
  for (int k = (int)incidents.size() - 1; k >= 0; k--) {
    Incident& in = incidents[k];
    if (t - in.t > 150) break;
    if (in.other == p.id && !in.penaltyTaken && !in.protested && !in.heard) {
      in.protested = true; in.protestor = p.id;
      msg("\"Protest!\" - you protest " + boats[in.fouler]->sailNo + (p.spec->loa > 6 ? " (red flag)" : "") + "; it will be heard after racing", "good");
      return true;
    }
  }
  if (umpired) {  // match/team racing: Y flag about the current situation; the umpires look at it now
    Boat* nb = nullptr; double best = 1e9;
    for (auto& bp : boats) if (bp.get() != &p && !bp->race.finished) { double d = std::hypot(bp->x - p.x, bp->z - p.z); if (d < best) { best = d; nb = bp.get(); } }
    if (nb && best < p.spec->loa * 2.5 + 3) {
      auto g = whoKeepsClear(&p, nb);
      if (g.first == nb && !(nb->race.penalty > 0)) { foul(*nb, &p, g.second + " (Y flag)", false); return true; }
    }
    msg("Y flag - umpires: green flag, no penalty", "info"); return false;
  }
  msg("No incident to protest", "info"); return false;
}
void Sim::playerTakePenalty() {
  Boat& p = *player; RaceExtra& E = X(p);
  if (cfg.penaltyKind == "scp") {
    E.scp++; msg("Yellow flag: scoring penalty taken (20%)", "penalty");
    for (int k = (int)incidents.size() - 1; k >= 0; k--) if (incidents[k].fouler == p.id && !incidents[k].penaltyTaken && !incidents[k].heard) { incidents[k].penaltyTaken = true; break; }
    return;
  }
  if (p.race.penalty > 0) { msg("You are already doing penalty turns", "info"); return; }
  penalize(p, "Voluntary penalty - RRS 44", nullptr, 0);
}
void Sim::retire(Boat& b) {
  RaceExtra& E = X(b); if (E.excluded || b.race.finished) return;
  E.code = "RET"; E.excluded = true; msg(b.isPlayer ? "You retired from the race" : b.sailNo + " retired", "info");
  for (auto& in : incidents) if (in.fouler == b.id) in.penaltyTaken = true;   // retiring is the penalty (RRS 44.1)
}
void Sim::hearings() {
  heardAll = true;
  for (auto& in : incidents) {
    if (in.heard || !in.protested) continue;
    in.heard = true;
    Boat& f = *boats[in.fouler];
    if (in.penaltyTaken) { in.decision = "Penalty taken on the water - no further action"; continue; }
    // the jury replays the incident: the logged rules situation stands
    if (X(f).code.empty() || X(f).code == "DNF") { X(f).code = "DSQ"; f.race.dsq = true; }
    in.decision = f.sailNo + " broke " + in.rule.substr(0, in.rule.find(" - ")) + " - disqualified";
    std::string who = in.protestor >= 0 ? boats[in.protestor]->sailNo : std::string("?");
    msg("Protest " + who + " v " + f.sailNo + ": " + in.decision, f.isPlayer || (in.protestor == player->id) ? "penalty" : "info");
  }
}
// near misses: no contact, but the right-of-way boat had to dodge (umpires call these; in fleet racing they can be protested)
void Sim::nearMisses() {
  if (!cfg.rules || raceClock() < (cfg.mode == "match" ? -240 : -60)) return;
  auto capsule = [](Boat& b, V2& a, V2& c, double& r) { double L = b.spec->loa / 2 * 0.92; V2 f = b.fwd(); a = {b.x + f.x * L, b.z + f.z * L}; c = {b.x - f.x * L, b.z - f.z * L}; r = b.spec->beam / 2 * 0.8; };
  for (size_t i = 0; i < boats.size(); i++) for (size_t j = i + 1; j < boats.size(); j++) {
    Boat &A = *boats[i], &B = *boats[j];
    if (A.race.finished || B.race.finished || rx[i].excluded || rx[j].excluded) continue;
    if (!umpired && !A.isPlayer && !B.isPlayer) continue;   // fleet racing: only incidents involving the player can be protested
    double dx = A.x - B.x, dz = A.z - B.z, lim = (A.spec->loa + B.spec->loa) / 2 + 2;
    if (dx * dx + dz * dz > lim * lim) continue;
    V2 a0, a1, b0, b1; double ra, rb; capsule(A, a0, a1, ra); capsule(B, b0, b1, rb);
    PSD d = segSegDist(a0, a1, b0, b1); double gap = d.dist - ra - rb;
    if (gap <= 0 || gap > 0.5) continue;
    V2 fa = A.fwd(), sa = A.stb(), fb = B.fwd(), sb = B.stb();
    double vn = (fa.x * A.u + sa.x * A.v - fb.x * B.u - sb.x * B.v) * d.nx + (fa.z * A.u + sa.z * A.v - fb.z * B.u - sb.z * B.v) * d.nz;
    if (vn > -0.6) continue;   // not closing fast: overlapped boats sailing side by side are fine
    double& last = lastContact(A, "n" + std::to_string(B.id)); if (t - last < 20) continue; last = t;
    if (t - lastContact(A, std::to_string(B.id)) < 8) continue;
    auto g = whoKeepsClear(&A, &B); Boat* other = g.first == &A ? &B : &A;
    if (g.first->race.penalty > 0) continue;
    if (umpired) { if (frand() < 0.8) foul(*g.first, other, g.second + " (no contact)", false); }
    else if (other->isPlayer) {
      Incident in; in.t = t; in.rc = raceClock(); in.fouler = g.first->id; in.other = other->id; in.rule = g.second; in.contact = false; incidents.push_back(in);
      msg(g.first->sailNo + " didn't keep clear (" + g.second.substr(g.second.find(" - ") + 3) + ") - press Y to protest", "info");
    } else if (g.first->isPlayer) foul(*g.first, other, g.second + " (no contact)", false);
  }
}
bool Sim::leaderOn(int leg) const { for (auto& bp : boats) if (bp->race.started && !bp->race.finished && bp->race.leg >= leg) return true; return false; }
// race committee: move the windward mark for a big wind shift (C flag), shorten a slow race (S flag)
void Sim::committee(double rc) {
  if (!course || course->type != "buoy" || rc < 60) return;
  Course& c = *course;
  auto racing = [&](Boat& b) { return b.race.started && !b.race.finished && !X(b).excluded; };
  if (cfg.courseChanges && c.changes < 2 && (c.kind == "wl" || c.kind == "wlo" || c.kind == "wlg" || c.kind == "wlog")) {
    V2 Lp{c.marks[1].x, c.marks[1].z};
    for (auto& l : c.legs) if (l.type == "gate") { Lp = (Lp + V2{c.marks[l.mark2].x, c.marks[l.mark2].z}) * 0.5; break; }
    double mean = Env::meanWindAt(Lp.x, Lp.z, t).twd, shift = wrapPi((mean - c.twd) * D2R) * R2D;
    bool anyBeating = false, anyAhead = false;
    for (auto& bp : boats) if (racing(*bp)) {
      const Leg& l = c.legs[bp->race.leg];
      if (l.type == "round" && (c.marks[l.mark].id == "W" || c.marks[l.mark].id == "1A")) anyBeating = true;
      for (size_t k = bp->race.leg; k < c.legs.size(); k++) if (c.legs[k].type == "round" && c.marks[c.legs[k].mark].id == "W") anyAhead = true;
    }
    if (std::fabs(shift) > 20 && !anyBeating && anyAhead) {
      V2 oldW{c.marks[0].x, c.marks[0].z}; double Lw = len(oldW - Lp); V2 up = upVec(mean), rt = rightOf(up);
      V2 nw = Lp + up * Lw;
      if (Geo::depthAt(nw.x, nw.z).depth > (spec->draft * 2 + 1.5) && Geo::signedDist(nw.x, nw.z).sd > 60) {
        c.marks[0].x = nw.x; c.marks[0].z = nw.z;
        for (auto& m : c.marks) if (m.id == "1A") { double off = std::max(35.0, std::min(90.0, spec->loa * 10)); V2 o = nw - rt * off - up * (off * 0.2); m.x = o.x; m.z = o.z; }
        c.twd = mean; c.changes++;
        if (std::find(cbFlags.begin(), cbFlags.end(), "C") == cbFlags.end()) cbFlags.push_back("C");
        char buf[160]; std::snprintf(buf, 160, "C flag at the leeward mark: course change - the next windward mark is moved to %03.0f deg (%s %.0f deg)", wrap360(mean), shift > 0 ? "wind veered" : "wind backed", std::fabs(shift));
        msg(buf, "signal"); events.push_back({"horn"});
      }
    }
  }
  if (cfg.shorten && !c.shortened && c.estTime > 0 && rc > c.estTime * 1.5) {
    Boat* lead = nullptr; for (auto& bp : boats) if (racing(*bp) && (!lead || bp->race.rank < lead->race.rank)) lead = bp.get();
    if (lead && lead->race.leg >= 1 && lead->race.leg < (int)c.legs.size() && c.legs[lead->race.leg].type != "finish") {
      int k = lead->race.leg; const Leg& l = c.legs[k];
      V2 mp{c.marks[l.mark].x, c.marks[l.mark].z}, from = k > 0 && c.legs[k - 1].mark >= 0 ? V2{c.marks[c.legs[k - 1].mark].x, c.marks[c.legs[k - 1].mark].z} : c.start.mid;
      V2 a, b;
      if (l.type == "gate") { a = mp; b = {c.marks[l.mark2].x, c.marks[l.mark2].z}; }
      else { V2 d = mp - from; double dl = std::max(1.0, len(d)); d = d * (1.0 / dl); V2 sd = rightOf(d) * (l.portRounding ? 1.0 : -1.0); a = mp + sd * 3.0; b = mp + sd * std::max(40.0, spec->loa * 6); }
      Leg f; f.type = "finish"; f.name = "Finish (shortened)"; f.a = a; f.b = b;
      c.legs.resize(k); c.legs.push_back(f); c.finA = a; c.finB = b; c.shortened = true;
      for (auto& m : c.marks) { if (m.id == "FB") { m.x = b.x; m.z = b.z; } if (m.id == "FP") m.r = 0; }
      cbFlags.push_back("S"); msg("S flag, two horns: course shortened - finish at the next mark", "signal"); events.push_back({"horn", true});
    }
  }
}
// dirty air: the wind shadow streams off each boat's sails along its apparent wind
double Sim::shadowAt(const Boat& b) const {
  double red = 0;
  for (auto& op : boats) {
    const Boat& o = *op; if (&o == &b || o.capsized) continue;
    double H = std::max(3.0, o.spec->mastHeight), dx = b.x - o.x, dz = b.z - o.z;
    if (dx * dx + dz * dz > std::pow(H * 9, 2)) continue;
    double ad = o.psi + o.awa + PI;  // direction the air leaves the sails towards (world compass, rad)
    V2 ax{std::sin(ad), -std::cos(ad)};
    double along = dx * ax.x + dz * ax.z, lat = dx * -ax.z + dz * ax.x;
    if (along <= 0) continue;
    double w = H * 0.45 + along * 0.18, f = std::exp(-(lat * lat) / (w * w)) * std::max(0.0, 1 - along / (H * 8));
    double area = std::sqrt(std::max(0.1, (o.spec->main.area + o.spec->jib.area) / std::max(1.0, b.spec->main.area + b.spec->jib.area)));
    red = 1 - (1 - red) * (1 - clampd(0.3 * f * std::min(1.5, area), 0, 0.45));
  }
  return red;
}
// Backwind. A sail turns the air it works in: close to windward of a boat, and from abeam of her back to her quarter,
// the wind is bent aft - a header for a boat sailing there on the same tack. It is why a boat tucked just ahead and to
// leeward (the "lee-bow" position) squeezes out the boat on her windward hip. A few degrees at one length, gone by three.
double Sim::bendAt(const Boat& b) const {
  if (std::fabs(b.twa()) > 75 * D2R || b.capsized || !b.race.started) return 0;   // (not in the pre-start line-up: boats sit side by side there by design)
  double bend = 0; int tk = b.tack();
  for (auto& op : boats) {
    const Boat& o = *op; if (&o == &b || o.capsized || o.tack() != tk || std::fabs(o.twa()) > 75 * D2R || o.u < 0.5 || !o.race.started) continue;
    double L = o.spec->loa, dx = b.x - o.x, dz = b.z - o.z, d2 = dx * dx + dz * dz;
    if (d2 > 10.24 * L * L) continue;
    V2 f = o.fwd(), s = o.stb(); double fa = (dx * f.x + dz * f.z) / L, wa = (dx * s.x + dz * s.z) * tk / L;   // lengths ahead of her, lengths to windward of her
    if (wa < 0.25 || fa > 0.6 || fa < -3) continue;
    double g = smooth(0.6, -0.2, fa) * smooth(-3.0, -1.6, fa), fall = std::max(0.0, 1 - std::sqrt(d2) / (3.2 * L));
    double area = std::sqrt(std::max(0.1, (o.spec->main.area + o.spec->jib.area) / std::max(1.0, b.spec->main.area + b.spec->jib.area)));
    bend = std::max(bend, 4.5 * g * fall * std::min(1.3, area));
  }
  return bend;
}
std::vector<ScoreRow> Sim::scores() {
  std::vector<ScoreRow> rows; int n = (int)boats.size();
  bool team = cfg.mode == "team";
  std::vector<Boat*> fin, other;
  for (auto& bp : boats) { RaceExtra& E = X(*bp); if (bp->race.finished && E.code.empty() && !bp->race.dsq) fin.push_back(bp.get()); else other.push_back(bp.get()); }
  std::sort(fin.begin(), fin.end(), [&](Boat* a, Boat* b) { return (cfg.mixed ? a->race.corrected : a->race.finishT) < (cfg.mixed ? b->race.corrected : b->race.finishT); });
  std::sort(other.begin(), other.end(), [](Boat* a, Boat* b) { return a->race.rank < b->race.rank; });
  int pen = std::max(1, (int)std::floor(n * 0.2 + 0.5)), worst = team ? n : n + 1;
  for (size_t k = 0; k < fin.size(); k++) {
    Boat* b = fin[k]; RaceExtra& E = X(*b); double pts = (double)(k + 1) + pen * ((E.zfp ? 1 : 0) + E.scp);
    std::string code = E.zfp ? "ZFP" : E.scp ? "SCP" : "";
    rows.push_back({b, (int)k + 1, code, std::min(pts, (double)worst), cfg.mixed ? b->race.corrected : b->race.finishT});
  }
  for (Boat* b : other) {
    RaceExtra& E = X(*b); std::string code = E.code;
    if (b->race.dsq && code.empty()) code = "DSQ";
    if (code.empty()) code = b->race.finished ? "DSQ" : !b->race.started ? (b->race.ocs || E.mustRoundEnd ? "OCS" : "DNS") : "DNF";
    rows.push_back({b, 0, code, (double)worst, 0});
  }
  if (team) {
    double s0 = 0, s1 = 0; bool first0 = false;
    for (auto& r : rows) { (X(*r.b).team == 0 ? s0 : s1) += r.points; if (r.place == 1) first0 = X(*r.b).team == 0; }
    bool win0 = s0 < s1 || (s0 == s1 && !first0);
    char buf[160]; std::snprintf(buf, 160, "%s team wins: %.0f points to %.0f%s", win0 ? "Blue (your)" : "Red", win0 ? s0 : s1, win0 ? s1 : s0, s0 == s1 ? " (tie: the team without first place wins)" : "");
    teamResult = buf;
  }
  if (cfg.mode == "match") {
    Boat* w = nullptr; for (auto& r : rows) if (r.place == 1) w = r.b;
    teamResult = w ? (w->isPlayer ? "You win the match" : "Blue wins the match") + std::string(rows.size() > 1 && rows[1].place == 2 ? " by " + fmtTime(rows[1].time - rows[0].time) : "") : "No result";
  }
  return rows;
}
void Sim::loadGhost() {
  try {
    json g = json::parse(readFile(userPath("ghosts/" + ghostKey)));
    ghostTime = g["time"]; if (g.contains("twd")) cfg.twd = g["twd"];
    for (auto& s : g["rec"]) ghost.push_back({s[0], s[1], s[2], s[3], s[4], s[5]});
  } catch (...) { ghost.clear(); }
}
void Sim::saveGhost() {
  json g; g["time"] = ghostTime; g["twd"] = cfg.twd; json rec = json::array();
  for (auto& s : record) rec.push_back({s.t, s.x, s.z, s.psi, s.phi, s.boom});
  g["rec"] = rec;
  std::ofstream f(userPath("ghosts/" + ghostKey)); if (f) f << g.dump();
}

}  // namespace lfx

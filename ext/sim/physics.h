// Sailing physics: data-driven boat classes (data/boats.json) and a 4-DOF (surge, sway, yaw, roll) force model.
// Body frame: x forward, y starboard. Heading psi: compass radians (0 = N, clockwise). World: x east, z south.
// Roll phi > 0 = heeled to starboard. Units SI; boat speeds in m/s.
#pragma once
#include "common.h"

namespace lfx {

enum class SailType { Main, Jib, Genoa, Asym, Sym, Lateen, Sprit };
struct SailSpec {
  bool present = false; SailType type = SailType::Main;
  double area = 0;        // m2
  double luff = 0, foot = 0;  // m (geometry for rendering and aspect ratio)
  double ce = 0;          // centre of effort height above deck (m)
  double ceX = 0;         // centre of effort fore/aft from the yaw centre (m, + forward)
  double minAngle = 0, maxAngle = 0;  // sheeting limits: angle of the chord to the centreline (deg)
  double mastX = 0, tackX = 0;        // geometry: mast position aft of bow-centre reference, tack forward of centre
  double ar = 1.6;        // effective aspect ratio for induced drag
};
struct FoilSpec {
  double area = 0, ar = 1, x = 0, depth = 0, maxAngle = 0;  // area m2, effective AR, x from yaw centre (+fwd), tip depth below WL, max deflection (deg, rudder)
  double span = 0, chord = 0; int count = 1;
};
struct Calibration { double rrLow = 1, rrHigh = 1, sail = 1, kite = 1, rms = -1; };

struct BoatSpec {
  std::string id, name, klass, desc, group;  // group: dinghy | keelboat | bigboat | offshore | multihull
  std::vector<std::string> aliases;
  double planeDrag = 0;                      // spray and pressure drag on the plane, as a drag coefficient on the wetted area (hull.planeDrag, or by type)
  std::string rig, hullType, keelType;       // rig: cat|sloop|lateen|sprit; hullType: planing|semi|displacement|cat; keelType: dagger|centre|fin|bulb|hull
  // hull
  double loa = 4, lwl = 3.8, beam = 1.4, bwl = 1.2, tc = 0.12, draft = 0.8, freeboard = 0.4, cp = 0.55, cm = 0.72;
  int hulls = 1; double hullSep = 0, hullBeam = 0;
  double mass = 150;     // sailing displacement incl. crew and gear (kg)
  double boatMass = 60, ballast = 0, crewMass = 80; int crew = 1, trapeze = 0;
  double wetted = 3, wettedApp = 0.5;  // canoe body and appendage wetted area (m2)
  double vol = 0.15, sr = 7;           // displaced volume, slenderness Lwl / vol^(1/3)
  // rig
  double I = 0, J = 0, P = 0, E = 0, mastHeight = 6, bowsprit = 0; std::string kiteType;
  SailSpec main, jib, kite;
  FoilSpec keel, rudder;
  // stability (derived)
  double zB = 0, BM = 1, zGhull = 0, zCrew = 0.3, deckEdge = 0.6, gm = 1;
  double hikeMax = 1, hikeMin = 0, capsize = 999;  // capsize: heel angle (deg) beyond which a dinghy/cat capsizes; 999 = keelboat
  // inertia (derived)
  double Iz = 100, Ix = 50, addSurge = 0.05, addSway = 0.6, addYaw = 0.3, rollDamp = 1, lateralHull = 1;
  // ratings, render
  double phrf = 0, dpn = 0, gph = 0;
  double waterBallast = 0, wbArm = 0;            // water ballast per side (kg) and its lever from the centreline (m)
  double foilArea = 0, foilArm = 0, foilCL = 0;   // DSS/Chistera-style lifting foil (leeward one immersed): area m2, lever m, working CL
  uint32_t color = 0xffffff, deckColor = 0xdddddd, sailColor = 0xf4f2ec; double eyeX = -1, eyeH = 1.2;
  Calibration cal;
  bool hasKite() const { return kite.present; }
  bool isDinghy() const { return group == "dinghy"; }
  bool isCat() const { return hulls == 2; }
  bool isBig() const { return group == "bigboat" || group == "offshore"; }
  bool hasBoard() const { return keelType == "dagger" || keelType == "centre"; }
};
struct SailControls { bool vang = true, cunningham = true, outhaul = true, traveller = false, backstay = false, jibLead = false, barber = false; };
SailControls controlsFor(const BoatSpec& s);   // which sail controls this class really has
struct Boat;
struct SailCtlItem { const char* name; double* v; double lo, hi; const char* easeWord; const char* pullWord; };
std::vector<SailCtlItem> sailControlItems(Boat& b);   // the controls this boat has, in display order (pointers into the boat)
bool loadBoats(const std::string& path);   // data/boats.json (called once at start; boatSpec() loads lazily otherwise)
const BoatSpec& boatSpec(const std::string& id);  // accepts ids and aliases (dinghy, sportboat, cruiser, laser...)
const std::vector<std::string>& boatIds();        // canonical ids in menu order
std::string canonicalBoatId(const std::string& id);
BoatSpec& mutableBoatSpec(const std::string& id); // for the calibration tool

struct RaceState {
  int leg = 0; bool finished = false, ocs = false, ocsChecked = false, started = false, dsq = false;
  double finishT = 0, startT = 0, sweep = 0, prevAng = 0; bool hasPrevAng = false;
  double penalty = 0, penaltyStart = 0, penaltyT = -1e9; std::string penaltyRule;
  V2 lastPos; int rank = 0, place = 0; double dist = 0, preSide = -1; bool hasPreSide = false;
  double finishWall = -1, corrected = 0;
};

class AIController;
struct Boat {
  const BoatSpec* spec;
  int id = 0; std::string name, sailNo; bool isPlayer = false;
  uint32_t hullColor = 0xffffff, kiteColor = 0xd7263d;
  double x = 0, z = 0, psi = 0, u = 0, v = 0, r = 0, phi = 0, p = 0;
  // controls (0..1 unless noted)
  double rudder = 0;                 // rad, + = turn to starboard
  double mainSheet = 0.5, jibSheet = 0.5, kiteSheet = 0.5;  // 0 = sheeted hard, 1 = fully eased
  double flat = 1.0;                 // 1 = full sail shape, 0.4 = fully flattened (outhaul/cunningham/backstay)
  // individual sail controls (0..1 unless noted). Fork A maps them onto flat/twist and the force model; the renderer reads them for sail shape.
  double vang = 0.5;        // kicker/vang tension: 1 = boom held down hard (tight leech), 0 = slack (boom lifts, leech twists off)
  double cunningham = 0.0;  // luff tension: 1 = draft pulled forward, top flattened and twisted
  double outhaul = 0.5;     // foot tension: 1 = flat lower main, 0 = deep
  double traveller = 0.0;   // main car position, -1 (to leeward) .. +1 (to windward)
  double backstay = 0.3;    // 1 = mast bent hard, forestay tight: flatter main and jib, more twist (no effect on unstayed/no-backstay rigs except mast bend via vang)
  double jibLead = 0.5;     // jib car 0 = forward (deeper, tighter leech) .. 1 = aft (flatter foot, open leech)
  double barber = 0.0;      // jib barber hauler / inhauler: 0 = car outboard on the track, 1 = sheeted inboard (higher pointing)
  bool manualControls = false;  // false: the trim assist sets these; true: the player owns them
  // sail shape derived from the controls every step (flat/twist above are the mainsail's; the renderer may use these too)
  double flatJib = 1.0, twistJib = 0.3, mastBend = 0.0, draftFwd = 0.0;
  double twist = 0.3;                // 0 = tight leech (vang/traveller), 1 = open/twisted leech
  double board = 1.0;                // centreboard/daggerboard down fraction (dinghies)
  bool kiteUp = false; double kiteDeploy = 0, hike = 0.6;
  double depowerState = 0;
  double wbFill = 0;                 // water ballast: -1 port tank full .. +1 starboard tank full (transfer takes about a minute)
  double crewFactor = 1;             // short-handed: fraction of the class's normal crew aboard (1 = full crew)
  int mainSide = 0, jibSide = 0, kiteSide = 0;  // which side the wind is on for each sail (+1 starboard); 0 = unset           // auto-trim depower progression 0..1
  double boomAngle = 0, jibAngle = 0, kiteAngle = 0;
  bool capsized = false, aground = false; double groundT = 0; double capsizeT = 0; bool pitchpoled = false; double pitchT = 0;
  double t = 0;
  double twsW = 0, twdW = 0, windX = 0, windZ = 0;  // true wind at boat (10 m reference height)
  double aws = 0, awa = 0;                           // apparent wind at the rig centre of effort (heel-corrected angle)
  double alphaMain = 0, alphaJib = 0, alphaKite = 0; // angle of attack (deg); < ~4 luffing, > ~28 stalled
  double sog = 0, cog = 0, depth = 10, sd = 100, fetchM = 1000, shore = 1, gust = 0; int lake = 0, depthSrc = 0;
  double curX = 0, curZ = 0;
  double drive = 0, side = 0, heelM = 0, headingTurn = 0, envT = 0;
  double seaHs = 0.2, seaLp = 8; bool hasSea = false;
  // the sea surface under the hull this step (Sim::waveUnder): slope along the boat (+ = bow higher) and across it
  // (+ = starboard side higher), and the wave orbital velocity along the boat (m/s, + = water moving forward)
  double waveSx = 0, waveSy = 0, waveU = 0, surfF = 0;
  // diagnostics (for HUD/coach/VPP)
  double dbgFx[5] = {0, 0, 0, 0, 0};   // drive along the boat by source: sails, windage, hull resistance, keel/board, rudder (N)
  double leeway = 0, rudderStall = 0, planing = 0, resist = 0, rmCrew = 0, rmHull = 0, rmBallast = 0, rmFoil = 0, flyHull = 0, sailCL = 0;
  RaceState race;
  bool tacking = false; double prevTwa = 0; bool hasPrevTwa = false;
  std::vector<std::pair<std::string, double>> lastContact;
  AIController* ai = nullptr;

  explicit Boat(const std::string& specId);
  V2 fwd() const { return {std::sin(psi), -std::cos(psi)}; }
  V2 stb() const { return {std::cos(psi), std::sin(psi)}; }
  double twa() const { return wrapPi(twdW * D2R - psi); }
  int tack() const { return twa() >= 0 ? 1 : -1; }
  double hdgDeg() const { return wrap360(psi * R2D); }
  // automation used by assists, AI and the VPP
  void autoTrim(double dt, double heelTarget, double skillErr = 0);
  void autoHike(double dt, double heelTarget = 4, double gain = 0.06);  // gain: how quickly the crew reacts (per deg of heel error)
  void autoBoard(double dt);
  void autoBallast(double dt);
  void sailShape();                  // controls -> flat/twist/flatJib/twistJib/mastBend (called each step)
  void autoControls(double dt, double flatT, double twistT);  // trim assist: set the sail controls for a target shape       // fill the windward tank upwind/reaching in a breeze, empty downwind and in light air
  double heelTarget() const;  // class-appropriate target heel (deg) for the current point of sail and wind
  void step(double dt, double hs);
  void integratePos(double dt);
  void setWind(double tws, double twdDeg);
  void righting();
};

// Steady-state helpers used by the VPP tool and tests
double windAtHeight(double tws10, double z);  // log-law wind gradient over water

}  // namespace lfx

// Simulation: courses, start sequence, racing rules, AI fleet
#pragma once
#include "physics.h"
#include "geo.h"
#include <memory>

namespace lfx {

struct Mark { std::string id, kind, label; double x, z, r; uint32_t color; };
// type: round (a mark, portRounding) | gate (two marks: mark = right-hand mark looking upwind, rounded to port; mark2 = left-hand, rounded to starboard)
//       | pass (waypoint within radius) | finish (cross a..b)
struct Leg { std::string type, name; int mark = -1; bool portRounding = true; double radius = 0; V2 a, b; int mark2 = -1; };
struct StartLine { V2 pin, cb, mid, up; };
struct Course {
  std::string type;  // buoy | distance
  std::string kind = "wl", board;   // course shape (see SimConfig::courseType) and the course board text shown on the committee boat
  double twd = 0, length = 0, estTime = 0;   // estTime: expected race time for the leaders (s), for the shortened-course decision
  bool shortened = false; int changes = 0;
  std::vector<Mark> marks; std::vector<Leg> legs;
  StartLine start; V2 finA, finB, center; std::vector<V2> route;
};
struct DistanceRace { std::string id, name, lake, port, desc; std::vector<std::pair<double, double>> pts; int turn = -1; };
const std::vector<DistanceRace>& distanceRaces();

struct SimConfig {
  std::string mode = "buoy", boat = "dinghy", distanceRace = "niag_roch", season = "summer";
  int port = 0, fleet = 7, laps = 2, penaltyTurns = 2;
  double tws = 12, twd = 240, gustiness = 0.5, shiftiness = 0.5, skill = 0.75, courseScale = 0.8, seqLen = 120, tod = 14;
  bool rules = true;
  bool seaBreeze = true, front = false;   // weather: afternoon lake breeze, a cold front passing during the race
  bool mixed = false;                     // mixed-class fleet scored on handicap (PHRF / Portsmouth)
  int crewMode = 0;                       // keelboats: 0 full crew, 1 double-handed, 2 solo (whole fleet)
  bool live = false; double liveIdx = 0;  // live forecast: run on Env::live, the start gun at this (fractional) hour index of it
  bool climate = false;                   // real weather for the month: apply Env::forecast (drawn by the game) - stability, fog, storms, swell, pressure systems
  // racing format
  std::string courseType = "wl";          // wl | wlo (offset) | wlg (leeward gate) | wlog (both) | tri | trap_o | trap_i | dig_n | dig_s
  std::string startFlag = "P";            // preparatory flag: P | I | Z | U | black (RRS 30)
  std::string penaltyKind = "turns";      // turns (penaltyTurns) | scp (scoring penalty, RRS 44.3)
  int teamSize = 3;                       // team racing: 2 or 3 boats a side
  bool protests = true;                   // fleet racing: fouls are settled by protests and a hearing (false: on-the-spot penalties, as with umpires)
  bool shorten = true, courseChanges = true;   // the committee may shorten (S flag) or move the windward mark (C flag)
  std::string situation;                  // a set rules situation (Sim::placeSituation): boats start under way, already racing
  uint32_t playerHull = 0;                // the player's hull colour (0xRRGGBB); 0 = the class colour
  bool aiShifts = true;                   // the AI boats tack on headers and gybe on lifts (false: they sail to the laylines, as before alpha 22)
  int windPattern = 0;                    // a set shift pattern (Env::Conditions::pattern); 0 = natural shifts
};
double handicapFactor(const BoatSpec& s);  // corrected = elapsed * factor (PHRF time-on-time, or 100/D-PN)
struct Message { std::string text, kind; double t; };
struct Event { std::string type; bool flag = false; };
struct SimStats { int lastFoulA = -1, lastFoulB = -1; int contacts = 0, markTouches = 0, penalties = 0, ocs = 0, groundings = 0; std::vector<std::pair<std::string, int>> rules; void rule(const std::string& r) { for (auto& p : rules) if (p.first == r) { p.second++; return; } rules.push_back({r, 1}); } };
struct GhostSample { float t, x, z, psi, phi, boom; };
// per-boat racing state beyond RaceState: scoring codes, start-flag penalties, team, gates
struct RaceExtra {
  std::string code;        // "" or DNF DNS OCS DSQ UFD BFD RET DNE (scored as boats + 1)
  bool zfp = false;        // Z flag: 20% scoring penalty
  int scp = 0;             // scoring penalties taken (RRS 44.3), 20% each
  bool mustRoundEnd = false;   // I flag: return to the pre-start side across an extension of the line
  bool excluded = false;   // BFD/UFD/RET: out of the race (stops sailing the course)
  int team = -1;           // team racing / match racing side (0 = player's team)
  double sweep2 = 0, prevAng2 = 0; bool hasPrev2 = false;   // gates: sweep round the second mark
  double inTriT = -1;      // last time seen in the start triangle during the last minute
  bool entered = false;    // match racing: crossed the line extension at its own end after the entry signal
  double lastSide = 0; bool hasSide = false;
};
// a rules incident between two boats, for protests and the hearing
struct Incident { double t, rc; int fouler, other; std::string rule; bool contact = true, penaltyTaken = false, protested = false; int protestor = -1; bool heard = false; std::string decision; };
struct ScoreRow { Boat* b; int place; std::string code; double points; double time; };

class Sim;
class AIController {
 public:
  AIController(Boat* b, Sim* s, double skill);
  // Full autonomy: tactics + helm + trim. The game can also call the layers separately for player assists.
  void update(double dt);
  void tactics(double dt);   // decide the plan (heading / wind angle, luff, spinnaker, manoeuvres); never touches the controls
  void helm(double dt);      // steer to the plan, executing tacks and gybes
  void trim(double dt);      // sheets, hiking, board, spinnaker, righting
  void forceManeuver();      // tack or gybe now (player request through the helm assist)
  void resetStart() { goNow = false; mode = "pre"; prestartPhase = 0; }
  void holdAngle(int side);  // steering assist: target the polar angle on the given tack/gybe (beats and runs), keep heading on reaches
  double upAngle() const { return P.up; } double dnAngle() const { return P.dn; } double upSpeed() const { return P.vUp; } double windDir() const { return twdS; }
  // plan (outputs of tactics)
  double wantHdg = 0;        // rad
  bool useTwa = false; double wantTwa = 0;   // steer to a true wind angle (deg, + = starboard tack) instead of a heading
  bool luff = false, wantKite = false, penaltyTurn = false; int penaltyDir = 1;
  double targetSpeed = 0;    // m/s: ease sheets to sail no faster than this (0 = full speed)
  std::string mode = "pre", reason;          // reason: why the plan wants what it wants (coach)
  int planSide = 1;                          // tack/gybe the plan wants (+1 starboard)
  double startEta = 0, startTimeLeft = 0;    // pre-start timing (coach)
  double skill;
  bool dry = false;                          // true: plan only (player boat with assists)
  // a set piece (rules situations): hold a wind angle and/or a speed for a while instead of racing the course
  struct Script { bool on = false, avoid = true; double until = 0, twa = 0, speed = 0, dodge = 0; } script;   // twa: degrees off the wind (0: the best upwind angle); speed: fraction of full speed (0: all of it); dodge: the most she has had to turn off her course to miss someone
  bool playShifts = true;                    // tack on headers / gybe on lifts (off: sail to the laylines only)
  // the kind of sailor at this helm: 0 steady, 1 shift hunter (tacks on every header), 2 wind seeker (goes where the
  // breeze is), 3 corner banger (one long tack to the layline), 4 rookie (slower hands, overstands the laylines)
  int persona = 0; bool seekWind = true; double pressThr = 0.12, layOver = 0, pointBias = 0;   // pointBias: degrees she sails off her best angles (a rookie pinches upwind and runs too deep)
  const char* personaName() const { static const char* N[] = {"", "shift hunter", "wind seeker", "corner banger", "rookie"}; return N[persona >= 0 && persona < 5 ? persona : 0]; }
 private:
  Boat* b; Sim* sim;
  double react, thinkT = 0, twdS = 0, twsS = 0, meanTwd = 0, trimErr = 0, angleNoise = 0, noiseT = 0;
  double hdrT = 0, hdrLast = 0, devPosT = -1e9, devNegT = -1e9, pressT = 0, pressLast = -1e9, pressGain = 0;   // how long the present header has lasted; when the wind was last right / left of its mean
  int turnTo = 0; double turnT = -100; std::string turnWhy;   // a tack/gybe decided on and not yet made
  double lastManeuver = -100, noTackUntil = 0, maneuverT0 = 0, recoverUntil = 0, leeAvg = 3, kiteChangeT = -100;
  int turnDir = 0, fromSide = 0, maneuverKind = 0;  // 1 tack, 2 gybe, 3 big turn
  int layLeg = -1; double layExtra = 0, layFailT = -1e9;   // windward-mark approach: extra layline angle learned from failed fetches on this leg
  bool footing = false;     // footing off to rebuild speed after being stopped on the wind
  double slowTackT0 = -1;   // since when a tack has been wanted but the boat is short of the speed to carry it
  int lastLeg = -2, prestartPhase = 0, exitMark = -1, roundLeg = -1; bool holdSide = false; double phaseT = 0; bool goNow = false;
  double baseHdgDeg = 0, helmI = 0, easeI = 0, turnTarget = 0, ironsT0 = 0; V2 roundPass; double roundProg = 0, roundTh = 0, rsSweep = 0, rsTh = 0; int rsLeg = -1; bool rsHas = false; double rzT = 0, rzLast = -1; int rzLeg = -1; bool rzEscape = false;
  struct Polar2 { double up, dn, vUp, vDn; } P{40, 150, 2, 2};
  void updatePolar();
  double brgTo(V2 T) const;
  void navTo(V2 T, double layMargin, bool allowShiftTacks);
  void legPlan();
  void roundPlan(const Leg& leg, const Mark& m, bool& active);
  void preStartPlan(double rc);
  void finishPlan(const Leg& leg);
  bool matchPreStart(double rc);           // match racing: entry, dial-up, hunting and circling (false: use the normal approach)
  bool teamTactics(const Leg& leg);        // team racing: slow an opponent so a team-mate can pass
  int chooseGate(const Leg& leg);
  int gateLeg = -1, gateChoice = -1, coverId = -1; double circleDir = 1, blockedSince = -1, waitTackT = -1, waitTackLast = -9, dirtyT = 0, dirtyLast = 0;
  double avoid(double hdgDeg);
  bool shallow(double hdgDeg, double ahead) const;
  // distance-race pilotage: grid A* round islands and shoals
  std::vector<V2> path; V2 pathGoal{0, 0}; double pathT = -1e9, clearT = -1e9; bool clearOk = true, pathFail = false; V2 clearGoal{0, 0};
  double needDepth() const; bool clearLine(V2 a, V2 c) const; bool planPath(V2 goal); V2 routeTarget(V2 T);
  bool clearOfOthers(double r) const;
  bool maneuverClear(double hdgDeg, const Boat** blocker = nullptr) const;
  double accelTau() const;
};
struct Polar { double up, dn; };
Polar polar(const std::string& id, double twsKn);
double polarSpeed(const std::string& id, double twsKn, double twaDeg, bool* kite = nullptr);
bool loadPolars(const std::string& path);

class Sim {
 public:
  explicit Sim(const SimConfig& cfg);
  ~Sim();
  SimConfig cfg;
  double t = 0, gunT = 0, seqLen = 0;
  std::vector<std::unique_ptr<Boat>> boats;
  Boat* player = nullptr;
  std::unique_ptr<Course> course;
  std::vector<Message> messages; std::vector<Event> events;
  std::vector<double> signalsDone;
  SimStats stats;
  // racing format state
  std::vector<RaceExtra> rx;               // by boat id
  std::vector<Incident> incidents;
  std::vector<std::string> cbFlags;        // flags flying on the committee boat now (class, P/I/Z/U/black, X, FS, C, S, blue)
  std::string startFlag;                   // current preparatory flag (escalates after general recalls)
  int generalRecalls = 0; double xFlagUntil = -1, fsDownT = -1; bool umpired = false;
  std::string teamResult;                  // team racing: the result line
  bool heardAll = false;
  RaceExtra& X(const Boat& b) { return rx[b.id]; }
  std::vector<ScoreRow> scores();          // places, codes and low-point scores (RRS A4); mixed fleets on corrected time
  void hearings();                         // decide the open protests (end of race)
  bool playerProtest();                    // the player hails "Protest" about the latest incident against them
  void playerTakePenalty();                // voluntary penalty turns (or a scoring penalty)
  void retire(Boat& b);
  bool inTriangle(const Boat& b) const;    // bow inside the triangle formed by the start line ends and the first mark
  double shadowAt(const Boat& b) const;
  double bendAt(const Boat& b) const;       // degrees the wind at b is headed by a boat close ahead and to leeward (backwind, the lee-bow effect)
  std::vector<std::vector<double>> legT;   // by boat id: the race clock at each mark rounded, then at the finish    // wind reduction (0..1) from other boats' sails upwind (dirty air)
  const BoatSpec* spec; const Port* port;
  // time trial ghost
  bool trial = false, newBest = false; std::string ghostKey; std::vector<GhostSample> ghost, record; double ghostTime = 0; double recT = -1;

  double raceClock() const { return t - gunT; }
  void step(double dt, const std::function<void(Boat&, double)>& input);
  void msg(const std::string& text, const std::string& kind = "info");
  double lineSide(const Boat& b) const;
  std::pair<Boat*, std::string> whoKeepsClear(Boat* A, Boat* B);
 private:
  void placeBoats();
  void placeSituation();
  void updateEnv(Boat& b, double dt, bool force);
  void groundCheck(Boat& b, double dt);
  void waveUnder(Boat& b);
  void trackTack(Boat& b);
  void sequence();
  bool withinLine(const Boat& b) const;
  void raceLogic(double dt);
  double progressScore(Boat& b);
  void advanceLeg(Boat& b);
  void finishBoat(Boat& b);
  void collisions(double dt);
  void penalize(Boat& b, const std::string& rule, Boat* other, int turns = 0);
  void foul(Boat& fouler, Boat* other, const std::string& rule, bool contact);   // a rules breach: umpire penalty or a protest situation
  void generalRecall();
  void startChecks(double rc);
  void committee(double rc);               // course changes (C flag) and shortening (S flag)
  void nearMisses();
  bool leaderOn(int leg) const;
  void loadGhost(); void saveGhost();
};
std::string fmtTime(double s);
std::string ordinal(int n);
V2 upVec(double twd);
inline V2 rightOf(V2 v) { return {-v.z, v.x}; }

}  // namespace lfx

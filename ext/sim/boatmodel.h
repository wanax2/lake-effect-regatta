// Parametric 3D boat models: hull lines from sections (bow/stern profile, rocker, flare, chines), deck layout
// (cockpits, cabins, hardware), appendages (foil-section keels, bulbs, boards, rudders) and rigs, driven by
// the class dimensions in boats.json and the class look in data/boatgeom.json.
#pragma once
#include "meshgen.h"
#include "physics.h"
#include <functional>
#include <string>
#include <vector>

namespace lfx {

struct BoatLook {
  std::string bow = "raked";          // plumb | raked | spoon | scow | pram
  double bowOverhang = 0.04, sternOverhang = 0, bowW = 0, transomW = 0.62, transomRake = 0, maxBeamAt = 0.58;
  double fbBow = 1.15, fbAft = 0.85, bilge = 2.4, deadrise = 12;
  bool chine = false; double chineH = 0.45, chineW = 0.92, chineFrom = 0;
  std::string deck = "keelboat";      // board | well | open | keelboat | flush | cat
  double cockLen = 0.36, cockW = 0.62, cockAft = 0, cockDepth = 0.42;
  bool cabin = false; double cabFrom = 0.3, cabLen = 0.22, cabW = 0.55, cabH = 0.32; std::string cabStyle = "cuddy";
  bool openTransom = false, lifelines = false, twinRudders = false;
  std::string steer = "tiller", rudder = "spade", sprit, foils, cloth = "dacron";
  bool carbon = false, unstayed = false, joint = false, backstay = true; int spreaders = 1; double sweep = 18;
  double mainHead = 0.04, mainRoach = 0.14; int battens = 4; bool fullBattens = false, window = false;
  std::vector<uint32_t> hullColors{0xffffff}; uint32_t deckColor = 0xf8f8f8, nonskid = 0xcccccc, bottom = 0, stripe = 0;
  std::vector<uint32_t> sailStripes;
};
const BoatLook& boatLook(const BoatSpec& S);

// What the renderer needs to know about a built model (local frame: x starboard, y up from the waterline, z aft;
// stations s = 0 at the transom .. 1 at the bow).
struct BoatFrame {
  double L = 4, Bh = 0.7;                  // LOA, max half-beam at deck
  std::function<double(double)> halfBeam;   // deck half-beam at station s (cat: half the hull spacing)
  std::function<double(double)> sheer;      // deck-edge height at station s
  std::function<double(double)> deckAt;     // centreline deck height at station s (sheer + camber)
  double mastZ = 0, mastBase = 0, mastTop = 0, hound = 0, boomH = 0, boomLen = 2, mastDepth = 0.06, mastWidth = 0.04;
  double jibTackZ = 0, jibTackY = 0, kiteTackZ = 0, kiteTackY = 0, bowZ = -2, bowY = 0.5, sternZ = 2;
  double soleAt(double s) const;            // cockpit sole height (or deck where there is no cockpit)
  double cockS0 = 0, cockS1 = 0, cockHalfW = 0, cockDepth = 0;
  // steering gear and winches, for the crew (crew.cpp)
  int tillers = 0;                          // 0 = wheel(s), 1 = one tiller (drawn with the crew, it follows the rudder), 2 = twin tillers with a bar (static)
  Vec3 tillerPivot{0, 0, 0}, tillerTip{0, 0, 0}; double tillerR = 0.02; Vec3 tillerCol{0.55f, 0.42f, 0.24f}; double extLen = 0;
  int wheels = 0; Vec3 wheelC[2]; double wheelR = 0.5;
  std::vector<Vec3> winches;                // starboard-side positions (mirror x for port)
  double zAt(double s) const { return sternZ + (bowZ - sternZ) * s; }
  double sAt(double z) const { return (z - sternZ) / (bowZ - sternZ); }
};

// When rudderSink is set, buildBoatGeometry() puts each rudder blade in its own Geom there (with its pivot, x and z, in
// rudderPivots) instead of the hull, so the renderer can turn it.
extern std::vector<Geom>* rudderSink; extern std::vector<Vec3> rudderPivots;
// Build the static model (hull, deck, appendages, standing rig); hullColor picks the fleet colour.
void buildBoatGeometry(const BoatSpec& S, const BoatLook& look, uint32_t hullColor, Geom& out, BoatFrame& F);
// Boom (in the boom frame: origin at the gooseneck, +z along the boom) incl. the vang strut down to the mast.
Geom buildBoom(const BoatSpec& S, const BoatLook& look, const BoatFrame& F);
// Cylinder between two points.
Geom sparBetween(Vec3 a, Vec3 c, float r, Vec3 col, int seg = 6);

}  // namespace lfx

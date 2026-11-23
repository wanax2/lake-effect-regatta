// Articulated sailors: a low-poly human (torso, head, two-bone arms and legs solved with IK) posed from the boat
// state - hiking, sitting in, trapezing, crossing in tacks, steering with the tiller extension or wheel, trimming,
// grinding, sitting on the rail, working the foredeck, and righting a capsized dinghy.
// Boat frame: x starboard, y up from the waterline, z aft.
#pragma once
#include "boatmodel.h"
#include "physics.h"

namespace lfx {

struct CrewState {
  bool init = false; double t = -1;
  double side = 0;                      // -1 port .. +1 starboard: where the crew sit (lags the boom in tacks and gybes)
  double sheetPrev = 0, jibPrev = 0, kitePrev = 0;
  double pump = 0, grind = 0, bow = 0, light = 0, sheetPhase = 0;
};

// Appends the crew (and the tiller with its extension, which follows the rudder) to g, in the boat frame.
// lod 0: full detail, 1: fewer segments, no hands/feet detail. helmView hides the helm's torso and head.
void buildCrew(const Boat& b, const BoatFrame& F, const BoatLook& look, CrewState& st, double t, bool helmView, int lod, Geom& g);
// Simple seated figure for boats far from the camera.
Geom farCrewFigure();

}  // namespace lfx

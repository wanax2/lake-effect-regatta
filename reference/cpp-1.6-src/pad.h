// Gamepad input (XInput, loaded at runtime: no link dependency). Poll once per frame.
//
// Suggested in-game mapping (Xbox layout):
//   Left stick X ......... steer (proportional rudder; apply the same 0.35 fine factor as Shift if LB held in menus)
//   RT / LT .............. sheet in / sheet out (main; hold Back+RT/LT for the jib on boats with one)
//   A .................... tack / gybe (assisted manoeuvre)
//   B .................... hoist / drop spinnaker
//   X .................... autopilot on/off
//   Y .................... cycle camera (chase / helm / overhead)
//   LB / RB .............. hike in / hike out (RB also rights a capsized dinghy)
//   Right stick .......... look around (helm view) / orbit camera (chase view); click (R3) recentres
//   Start ................ pause / resume
//   Back ................. chart large/small
//   D-pad up/down ........ menu navigation; in race: time warp faster/slower
//   D-pad left/right ..... menu values (selector arrows); in race: laylines toggle (left) / gust view (right)
//   Rumble ............... call Pad::rumble(0.6, 0.6, 0.25) on a "bump" event, (0.3, 0.1, 0.15) on a penalty whistle
#pragma once

namespace lfx {
namespace Pad {

enum Button : unsigned {
  DPAD_UP = 0x0001, DPAD_DOWN = 0x0002, DPAD_LEFT = 0x0004, DPAD_RIGHT = 0x0008,
  START = 0x0010, BACK = 0x0020, LTHUMB = 0x0040, RTHUMB = 0x0080,
  LB = 0x0100, RB = 0x0200, A = 0x1000, B = 0x2000, X = 0x4000, Y = 0x8000
};

struct State {
  bool connected = false;
  float lx = 0, ly = 0, rx = 0, ry = 0;  // -1..1 after radial deadzone (y up = +1)
  float lt = 0, rt = 0;                   // 0..1 after trigger deadzone
  unsigned held = 0;                      // Button bits currently down
  unsigned pressed = 0;                   // Button bits that went down this poll
  unsigned released = 0;                  // Button bits that went up this poll
  bool down(unsigned b) const { return (held & b) != 0; }
  bool hit(unsigned b) const { return (pressed & b) != 0; }
};

// Poll the first connected controller (slots 0..3). Cheap; re-scans for a newly plugged pad every ~2 s.
const State& poll(double dt);
const State& state();     // last polled state
// Vibrate: low/high frequency motors 0..1 for `seconds` (cleared automatically by poll()).
void rumble(float low, float high, double seconds);
bool available();         // an XInput DLL was found

}  // namespace Pad
}  // namespace lfx

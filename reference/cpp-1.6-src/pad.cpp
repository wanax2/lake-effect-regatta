#include "pad.h"
#include <algorithm>
#include <cmath>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace lfx {
namespace Pad {
namespace {
State st;

#ifdef _WIN32
double rumbleLeft = 0, rescanT = 0;
int slot = -1;
struct XGamepad { WORD wButtons; BYTE bLeftTrigger, bRightTrigger; SHORT sThumbLX, sThumbLY, sThumbRX, sThumbRY; };
struct XState { DWORD dwPacketNumber; XGamepad Gamepad; };
struct XVibration { WORD wLeftMotorSpeed, wRightMotorSpeed; };
typedef DWORD(WINAPI* GetStateFn)(DWORD, XState*);
typedef DWORD(WINAPI* SetStateFn)(DWORD, XVibration*);
HMODULE dll = nullptr; GetStateFn getState = nullptr; SetStateFn setState = nullptr; bool tried = false;

void load() {
  if (tried) return;
  tried = true;
  for (const char* n : {"xinput1_4.dll", "xinput1_3.dll", "xinput9_1_0.dll"}) { dll = LoadLibraryA(n); if (dll) break; }
  if (!dll) return;
  getState = (GetStateFn)(void*)GetProcAddress(dll, "XInputGetState");
  setState = (SetStateFn)(void*)GetProcAddress(dll, "XInputSetState");
}
void stick(SHORT x, SHORT y, float dz, float& ox, float& oy) {
  float fx = x / 32767.0f, fy = y / 32767.0f, m = std::sqrt(fx * fx + fy * fy);
  if (m < dz) { ox = oy = 0; return; }
  float k = std::min(1.0f, (m - dz) / (1 - dz)) / m;
  ox = std::max(-1.0f, std::min(1.0f, fx * k)); oy = std::max(-1.0f, std::min(1.0f, fy * k));
}
float trig(BYTE v) { const float dz = 30 / 255.0f; float f = v / 255.0f; return f < dz ? 0 : (f - dz) / (1 - dz); }
#endif
}  // namespace

bool available() {
#ifdef _WIN32
  load(); return getState != nullptr;
#else
  return false;
#endif
}
const State& state() { return st; }

const State& poll(double dt) {
  unsigned prev = st.held;
#ifdef _WIN32
  load();
  if (!getState) { st = State{}; return st; }
  rescanT -= dt;
  XState xs{};
  bool ok = false;
  if (slot >= 0) ok = getState((DWORD)slot, &xs) == 0;
  if (!ok && rescanT <= 0) {  // probing empty slots is slow on some systems: only every 2 s
    rescanT = 2; slot = -1;
    for (int i = 0; i < 4; i++) if (getState((DWORD)i, &xs) == 0) { slot = i; ok = true; break; }
  }
  if (!ok) { slot = -1; st = State{}; st.released = prev; return st; }
  st.connected = true;
  stick(xs.Gamepad.sThumbLX, xs.Gamepad.sThumbLY, 7849 / 32767.0f, st.lx, st.ly);
  stick(xs.Gamepad.sThumbRX, xs.Gamepad.sThumbRY, 8689 / 32767.0f, st.rx, st.ry);
  st.lt = trig(xs.Gamepad.bLeftTrigger); st.rt = trig(xs.Gamepad.bRightTrigger);
  st.held = xs.Gamepad.wButtons;
  if (rumbleLeft > 0) { rumbleLeft -= dt; if (rumbleLeft <= 0 && setState) { XVibration v{0, 0}; setState((DWORD)slot, &v); } }
#else
  (void)dt; st = State{};
#endif
  st.pressed = st.held & ~prev; st.released = prev & ~st.held;
  return st;
}

void rumble(float low, float high, double seconds) {
#ifdef _WIN32
  load();
  if (!setState || slot < 0) return;
  auto cl = [](float v) { return (WORD)(std::max(0.0f, std::min(1.0f, v)) * 65535); };
  XVibration v{cl(low), cl(high)}; setState((DWORD)slot, &v); rumbleLeft = seconds;
#else
  (void)low; (void)high; (void)seconds;
#endif
}

}  // namespace Pad
}  // namespace lfx

// Weather you can see: squall lines and thunderstorm cloud, rain shafts and rain on the camera, lightning, fog banks,
// gale spray. Reads the weather from Env (front / storm / fog / wind) - nothing here changes the wind.
#pragma once
#include "gl.h"

namespace lfx {
struct Camera;

extern const char* WX_GLSL;   // shared GLSL: uniforms + wxFrontD / wxSquall / wxRain / wxFogSigma (needs sampler2D uNoise and uCam declared before it)

struct WeatherFx {
  // state for this frame (camera position)
  bool frontOn = false, storm = false;
  float nx = 0, nz = 1, dCam = -1e9f, squall = 0, rainW = 0;
  float rainCam = 0;        // 0..1 rain rate at the camera
  float gloom = 0;          // 0..1 darkening from the squall line / rain / storm cloud overhead (feeds World::setSky)
  float flash = 0, flashL = 0; int flashSerial = 0; float flashDist = 0;   // lightning: brightness now, lateral position, counter + distance (m) for the thunder
  float fogBase = 0, fogCam = 0, fogAdvX = 0, fogAdvZ = 0;   // fog banks: base visibility (0 = none) and drift offset
  float camL = 0;           // camera position along the front line (keeps the storm towers fixed in the world)
  void update(double camX, double camZ, double t, double dt);
  void uniforms(const Shader& s) const;
  // rain streaks round the camera
  Shader rain; GLuint rainVao = 0, rainVbo = 0; int rainN = 0;
  bool initGL();
  void drawRain(const Camera& cam, double t, int quality);   // call after World::common(rain, ...)
 private:
  double nextFlash = -1, flashT = -1e9; uint32_t rng = 2463534242u;
  double rnd() { rng ^= rng << 13; rng ^= rng >> 17; rng ^= rng << 5; return (rng & 0xffffff) / 16777216.0; }
};

}  // namespace lfx

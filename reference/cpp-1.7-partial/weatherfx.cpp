#include "weatherfx.h"
#include "env.h"
#include "geo.h"
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <vector>

namespace lfx {

// Mirrors Env::squallAt / Env::rainProfile / Env::visibility's patch field so the picture matches the wind.
const char* WX_GLSL = R"(
uniform vec4 uFront;    // travel direction (x,z), metres the line is past the camera (<0: still coming), rain width (m)
uniform vec4 uWx;       // squall strength (0 = no front), thunderstorm 0/1, lightning flash 0..1, rain at the camera 0..1
uniform vec4 uFogBank;  // base visibility (m, 0 = no fog), drift offset x,z, slab height (m)
uniform vec4 uWx2;      // camera coordinate along the line, flash position along the line, fog extinction at the camera (1/m), unused
float wxFrontD(vec2 relxz){ return uFront.z - dot(relxz, uFront.xy); }
float wxSquall(float d){ return uWx.x*exp(-pow((d - 300.0)/600.0, 2.0)); }
float wxRain(float d){ return clamp(uWx.x*1.5, 0.0, 1.0)*smoothstep(60.0, 450.0, d)*(1.0 - smoothstep(uFront.w*0.55, uFront.w, d)); }
float wxFogSigma(vec2 wxz){ if (uFogBank.x <= 0.0) return 0.0;
  float fpatch = texture(uNoise, ((wxz + uFogBank.yz)/6000.0 + vec2(13.3, 41.7))/256.0).r;
  float off = 3.0/(uFogBank.x*(0.45 + 3.5*smoothstep(0.45, 0.85, fpatch)));           // out on the open water
  return mix(uWx2.z, off, smoothstep(200.0, 2500.0, length(wxz - uCam.xz))); }           // round the camera: what Env says the visibility is here (burnt off inshore...)
)";

void WeatherFx::update(double cx, double cz, double t, double dt) {
  (void)dt;
  Env::FrontInfo f = Env::frontInfo(cx, cz, t);
  frontOn = f.on; storm = f.storm; nx = (float)f.nx; nz = (float)f.nz; dCam = (float)f.dist; squall = f.on ? (float)f.squall : 0; rainW = (float)f.rainWidth;
  rainCam = f.on ? (float)Env::rainProfile(f.dist, f.rainWidth, f.squall) : 0;
  camL = (float)std::fmod(-cx * f.nz + cz * f.nx, 65536.0);
  // darkness: the shelf cloud arrives ~2 km ahead of the gust front and the gloom lasts through the rain
  gloom = 0;
  if (f.on) {
    double under = smooth(-2500, -300, f.dist) * (1 - smooth(f.rainWidth * 0.7, f.rainWidth + 1500, f.dist));
    gloom = (float)clampd(under * (0.35 + 0.65 * clampd(f.squall * 1.4, 0, 1)) * (f.storm ? 1.0 : 0.8), 0, 1);
  }
  // lightning: flashes somewhere in the storm every 5-18 s while it is within ~25 km
  flash = 0;
  if (f.on && f.storm && f.dist > -25000 && f.dist < f.rainWidth + 6000) {
    if (nextFlash < 0 || nextFlash > t + 40) nextFlash = t + 2 + rnd() * 8;
    if (t >= nextFlash) {
      flashT = t; nextFlash = t + 5 + rnd() * 13; flashSerial++;
      double along = rnd() * f.rainWidth * 0.6, lat = (rnd() - 0.5) * 9000;   // where in the storm: behind the gust front, somewhere along the line
      flashL = (float)lat; flashDist = (float)std::max(600.0, std::hypot(f.dist - along, lat));
    }
    double a = t - flashT;
    if (a >= 0 && a < 0.7) flash = (float)(std::exp(-a * 5.0) * (0.55 + 0.45 * std::sin(a * 70.0) * std::sin(a * 23.0 + 1.0)) + (a > 0.22 && a < 0.3 ? 0.5 : 0.0));
    flash = (float)clampd(flash, 0, 1);
    if (std::getenv("LFX_FLASH")) { flash = (float)std::atof(std::getenv("LFX_FLASH")); flashL = 1500; }   // headless check
  } else nextFlash = -1;
  // fog banks: the visibility at the camera divided by the patch term there gives the day's base visibility
  fogBase = 0; fogCam = 0;
  double vis = Env::visibility(cx, cz, t);
  if (Env::S.fogVis > 0 && Env::S.climate) {
    double a = Env::S.twd * D2R, adv = Env::S.tws * 0.8 * t; fogAdvX = (float)std::fmod(std::sin(a) * adv, 6000.0 * 256); fogAdvZ = (float)std::fmod(-std::cos(a) * adv, 6000.0 * 256);
    double px = cx + std::sin(a) * adv, pz = cz - std::cos(a) * adv;
    double patch = Env::N(px / 6000 + 13.3, pz / 6000 + 41.7), term = 0.45 + 3.5 * smooth(0.45, 0.85, patch);
    (void)patch; (void)term; (void)px; (void)pz;
    double h = Env::clockHours(t), sun = smooth(10, 13.5, h) * (1 - smooth(17, 20, h));
    double base = Env::S.fogVis * (1 + 0.6 * sun) * (Env::S.tws > 7 ? 1 + (Env::S.tws - 7) * 0.9 : 1.0);   // Env::visibility without the patch and inshore burn-off terms
    fogBase = base > 15000 ? 0 : (float)std::max(30.0, base);
    fogCam = vis < 1e8 ? (float)(3.0 / vis) : 0.0f;
  }
}

void WeatherFx::uniforms(const Shader& s) const {
  GLint l = s.loc("uFront"); if (l >= 0) glUniform4f(l, nx, nz, frontOn ? dCam : -1e9f, std::max(1.0f, rainW));
  l = s.loc("uWx"); if (l >= 0) glUniform4f(l, frontOn ? squall : 0.0f, storm ? 1.0f : 0.0f, flash, rainCam);
  l = s.loc("uFogBank"); if (l >= 0) glUniform4f(l, fogBase, fogAdvX, fogAdvZ, 110.0f);
  l = s.loc("uWx2"); if (l >= 0) glUniform4f(l, camL, flashL, fogCam, 0);
}

// ---------------- rain streaks ----------------
static const char* VS_RAIN = R"(#version 330 core
uniform mat4 uVP; uniform vec3 uCam; uniform float uTime; uniform vec3 uFall; uniform float uFc;
layout(location=0) in vec4 aSeed;   // xyz in 0..1, w = 0 head / 1 tail
out float vA; out float vFlogz;
void main(){
  const vec3 B = vec3(26.0, 16.0, 26.0);
  vec3 p = aSeed.xyz*B + uFall*uTime*(0.85 + 0.3*fract(aSeed.x*37.0 + aSeed.z*11.0)) - vec3(uCam.x, 0.0, uCam.z);
  p = mod(p, B) - 0.5*B;
  p -= normalize(uFall)*aSeed.w*(0.10 + 0.16*fract(aSeed.y*53.0));
  float d = length(p); vA = (1.0 - smoothstep(7.0, 13.0, d))*smoothstep(0.4, 1.5, d)*(0.35 + 0.65*fract(aSeed.z*91.0));
  gl_Position = uVP*vec4(p, 1.0); vFlogz = 1.0 + gl_Position.w; })";
static const char* FS_RAIN = R"(#version 330 core
uniform vec3 uLight; uniform float uFc; uniform float uA; in float vA; in float vFlogz; out vec4 o;
void main(){ o = vec4(vec3(0.80, 0.84, 0.90)*mix(0.12, 1.0, uLight.y), vA*uA); gl_FragDepth = log2(vFlogz)*uFc; })";

bool WeatherFx::initGL() {
  if (!rain.build(VS_RAIN, FS_RAIN, "rain")) return false;
  rainN = 9000; std::vector<float> v; v.reserve(rainN * 8);
  for (int i = 0; i < rainN; i++) { float x = (float)rnd(), y = (float)rnd(), z = (float)rnd(); v.insert(v.end(), {x, y, z, 0.f, x, y, z, 1.f}); }
  glGenVertexArrays(1, &rainVao); glGenBuffers(1, &rainVbo); glBindVertexArray(rainVao); glBindBuffer(GL_ARRAY_BUFFER, rainVbo);
  glBufferData(GL_ARRAY_BUFFER, v.size() * 4, v.data(), GL_STATIC_DRAW);
  glEnableVertexAttribArray(0); glVertexAttribPointer(0, 4, GL_FLOAT, GL_FALSE, 16, (void*)0); glBindVertexArray(0);
  return true;
}
void WeatherFx::drawRain(const Camera& cam, double t, int quality) {
  (void)cam;
  if (rainCam < 0.02f || !rainVao) return;
  int n = (int)((quality >= 2 ? 9000 : quality == 1 ? 4500 : 1800) * std::min(1.0f, 0.25f + rainCam));
  double a = Env::S.twd * D2R, w = std::min(14.0, Env::S.tws * (1 + 0.8 * squall));   // rain slants with the wind
  glUniform3f(rain.loc("uFall"), (float)(-std::sin(a) * w), -8.5f, (float)(std::cos(a) * w));
  glUniform1f(rain.loc("uA"), 0.12f + 0.22f * rainCam);
  glEnable(GL_BLEND); glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA); glDepthMask(GL_FALSE);
  glBindVertexArray(rainVao); glDrawArrays(GL_LINES, 0, n * 2); glBindVertexArray(0);
  glDepthMask(GL_TRUE); glDisable(GL_BLEND);
  (void)t;
}

}  // namespace lfx

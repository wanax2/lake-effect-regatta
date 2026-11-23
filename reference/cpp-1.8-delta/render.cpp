#include "render.h"
#include "perf.h"
#include "geo.h"
#include "env.h"
#include "depth.h"
#include "boatmodel.h"
#include "scenery.h"
#include "crew.h"
#include <chrono>
#include <unordered_map>
#include <algorithm>
#include <cstdio>
#include "../third_party/json.hpp"

namespace lfx {
using json = nlohmann::json;

static const char* HDR = R"(#version 330 core
uniform mat4 uVP; uniform vec3 uCam; uniform vec3 uSun; uniform vec3 uFog; uniform float uFogD; uniform float uFc; uniform vec3 uLight; uniform vec3 uFog2; uniform float uFogD2;
vec3 fog2(vec3 c, float d){ return mix(c, uFog2, 1.0 - exp(-pow(uFogD2*d, 2.0))); }
)";
static const char* SHADOW = R"(
uniform sampler2DShadow uShadow; uniform mat4 uShadowVP; uniform float uShadowOn; uniform float uShadowRes;
float sunShadow(vec3 rel){
  if (uShadowOn < 0.5) return 1.0;
  if (rel.y + uCam.y < -0.35) return 1.0;   // the lake bed: light under the surface is scattered, no crisp boat shadows down there
  vec4 p = uShadowVP*vec4(rel,1.0); vec3 q = p.xyz*0.5+0.5;
  if (q.x<0.0||q.x>1.0||q.y<0.0||q.y>1.0||q.z>1.0) return 1.0;
  float s = 0.0, ts = 1.0/uShadowRes;
  for (int i=0;i<2;i++) for (int j=0;j<2;j++) s += texture(uShadow, vec3(q.xy + (vec2(float(i),float(j)) - 0.5)*ts*1.5, q.z - 0.0008));
  s *= 0.25;
  vec2 e = min(q.xy, 1.0-q.xy); return mix(1.0, s, smoothstep(0.0, 0.06, min(e.x,e.y)));
})";
static const char* LIGHT = R"(
uniform vec3 uLightCol; uniform float uGloss; uniform float uTrans;
vec3 shade(vec3 col, vec3 n, vec3 rel){
  float sh = sunShadow(rel);
  float nd = dot(n, uSun), d = max(nd, 0.0)*sh;
  vec3 amb = mix(vec3(0.30,0.33,0.27), vec3(0.62,0.70,0.80), n.y*0.5+0.5);
  vec3 c = col * (amb*0.75*uLight.y + uLightCol*d*0.95*uLight.x);
  c += col * uLightCol * max(-nd, 0.0) * uTrans * sh * uLight.x;            // thin sails: sunlight shining through the cloth
  if (uGloss > 0.0) { vec3 V = normalize(-rel); vec3 h = normalize(V + uSun); c += uLightCol * pow(max(dot(n,h),0.0), 60.0) * uGloss * sh * uLight.x; }
  float f = 1.0 - exp(-pow(uFogD*length(rel), 2.0));
  return fog2(mix(c, uFog, clamp(f,0.0,1.0)), length(rel));
})";

// ---------------- shaders ----------------
static std::string vsObj(bool instanced) {
  std::string s = HDR;
  s += "layout(location=0) in vec3 aPos; layout(location=1) in vec3 aN; layout(location=2) in vec3 aC;\n";
  if (instanced) s += "layout(location=4) in vec4 iM0; layout(location=5) in vec4 iM1; layout(location=6) in vec4 iM2; layout(location=7) in vec4 iM3; layout(location=8) in vec3 iC;\n";
  else s += "uniform mat4 uModel;\n";
  s += "uniform vec3 uTint; out vec3 vRel; out vec3 vN; out vec3 vC; out float vFlogz;\nvoid main(){\n";
  if (instanced) s += " mat4 M = mat4(iM0,iM1,iM2,iM3); vec4 w = M*vec4(aPos,1.0); vRel = w.xyz - uCam; vN = normalize(mat3(M)*aN); vC = aC*iC;\n";
  else s += " vec4 w = uModel*vec4(aPos,1.0); vRel = w.xyz; vN = normalize(mat3(uModel)*aN); vC = aC*uTint;\n";
  s += " gl_Position = uVP*vec4(vRel,1.0); vFlogz = 1.0 + gl_Position.w; }\n";
  return s;
}
static std::string fsObj() {
  std::string s = HDR; s += SHADOW; s += LIGHT;
  s += R"(
in vec3 vRel; in vec3 vN; in vec3 vC; in float vFlogz; uniform float uAlpha; uniform float uEmit; uniform float uFacade; uniform float uNightWin; out vec4 o;
void main(){ vec3 n = normalize(vN); if(!gl_FrontFacing) n = -n; vec3 col = vC; vec3 glow = vec3(0.0);
  if (uFacade > 0.5 && abs(n.y) < 0.3) {   // building walls: a procedural window grid (3.2 m bays, 3.3 m storeys), lit at night
    vec3 wp = vRel + uCam; vec2 tg = normalize(vec2(-n.z, n.x) + vec2(1e-5, 0.0)); vec2 cell = vec2(dot(wp.xz, tg)/3.2, wp.y/3.3); vec2 f = fract(cell), id = floor(cell);
    float win = step(0.2,f.x)*step(f.x,0.8)*step(0.32,f.y)*step(f.y,0.82);
    float near = 1.0 - smoothstep(250.0, 900.0, length(vRel));
    float hsh = fract(sin(dot(id, vec2(12.9898,78.233)))*43758.5453);
    float cover = mix(0.26, win, near);
    col = mix(col, vec3(0.13,0.18,0.24) + 0.10*hsh, cover*0.8);
    glow = vec3(1.0,0.82,0.52) * cover * step(0.62, mix(0.8, hsh, near)) * uNightWin * (0.55 + 0.45*hsh);
  }
  vec3 c = mix(shade(col, n, vRel), col, uEmit) + glow; o = vec4(c, uAlpha); gl_FragDepth = log2(vFlogz)*uFc; })";
  return s;
}
static std::string vsTerrain() {
  std::string s = HDR;
  s += R"(layout(location=0) in vec3 aPos; layout(location=1) in vec3 aN; layout(location=2) in vec3 aC;
uniform vec3 uOrig; out vec3 vRel; out vec3 vN; out vec3 vC; out vec2 vW; out float vFlogz;
void main(){ vRel = aPos + uOrig; vN = aN; vC = aC; vW = vRel.xz + uCam.xz; gl_Position = uVP*vec4(vRel,1.0); vFlogz = 1.0 + gl_Position.w; })";
  return s;
}
static std::string fsTerrain() {
  std::string s = HDR; s += SHADOW; s += LIGHT;
  s += R"(
in vec3 vRel; in vec3 vN; in vec3 vC; in vec2 vW; in float vFlogz; uniform vec4 uHole; out vec4 o;
float th(vec2 p){ return fract(sin(dot(p, vec2(127.1,311.7)))*43758.5453); }
float tn(vec2 p){ vec2 i = floor(p), f = fract(p); f = f*f*(3.0-2.0*f); return mix(mix(th(i), th(i+vec2(1,0)), f.x), mix(th(i+vec2(0,1)), th(i+vec2(1,1)), f.x), f.y); }
void main(){ if (vW.x > uHole.x && vW.x < uHole.z && vW.y > uHole.y && vW.y < uHole.w) discard;
  vec3 n = normalize(vN); vec3 col = vC; float dist = length(vRel), y = vRel.y + uCam.y;
  if (y > 0.2) {   // land: ground texture close up, broad mottling far away, strata on steep faces
    float fine = tn(vW*0.9)*0.5 + tn(vW*0.23)*0.5, broad = tn(vW*0.035)*0.6 + tn(vW*0.009)*0.4;
    float kf = 1.0 - smoothstep(120.0, 700.0, dist);
    col *= 0.86 + 0.20*broad + 0.16*(fine - 0.5)*kf;
    float steep = smoothstep(0.80, 0.55, n.y);
    float band = tn(vec2(y*1.7 + tn(vW*0.02)*3.0, 0.5 + tn(vW*0.004)*4.0));
    col = mix(col, col*(0.72 + 0.5*band), steep*0.85);
  }
  o = vec4(shade(col, n, vRel), 1.0); gl_FragDepth = log2(vFlogz)*uFc; })";
  return s;
}
static std::string vsWater() {
  std::string s = HDR;
  s += R"(layout(location=0) in vec3 aPos;
uniform vec2 uSnap; uniform vec2 uSnapRel; uniform vec2 wDir[14]; uniform float wK[14]; uniform float wPh[14]; uniform float wA[14]; uniform float wQ[14];
out vec3 vRel; out vec3 vW; out vec2 vP0; out float vDist; out float vFlogz; out float vH;
void main(){
  vec3 wp = vec3(aPos.x + uSnap.x, 0.0, aPos.z + uSnap.y); vec2 rp = aPos.xz + uSnapRel;   // rp: position relative to the wave reference point
  float dist = length(aPos.xz); float sp = max(0.5, dist*0.045);                           // mesh spacing out here
  vec3 p = wp;
  for (int i=0;i<14;i++){ float ph = wK[i]*dot(wDir[i], rp) + wPh[i];
    float A = wA[i]*(1.0 - smoothstep(0.2, 0.4, sp*wK[i]*0.159155));                        // a wave is only drawn in the mesh where the mesh can carry it
    float sn = sin(ph), cs = cos(ph);
    p.y += A*sn; p.x -= wQ[i]*A*wDir[i].x*cs; p.z -= wQ[i]*A*wDir[i].y*cs; }
  vW = p; vRel = p - uCam; vDist = dist; vH = p.y; vP0 = rp;
  gl_Position = uVP*vec4(vRel,1.0); vFlogz = 1.0 + gl_Position.w; })";
  return s;
}
static std::string fsWater() {
  std::string s = HDR; s += SHADOW; s += "uniform sampler2D uNoise;\n"; s += WX_GLSL;
  s += R"(
in vec3 vRel; in vec3 vW; in vec2 vP0; in float vDist; in float vFlogz; in float vH; out vec4 o;
uniform vec2 wDir[14]; uniform float wK[14]; uniform float wPh[14]; uniform float wA[14]; uniform float wQ[14]; uniform sampler2D uRip; uniform float uQual;
uniform float uTime; uniform sampler2D uSdf; uniform vec4 uSdfInfo; uniform vec2 uAdv; uniform float uGustK, uPuffK, uPuffW, uGustShow, uGustiness, uChop, uHs, uWind0, uCp; uniform vec2 uWDir; uniform sampler2D uWF; uniform vec4 uWFInfo;
uniform vec3 uDeep, uShallow, uSkyTop, uSkyHor; uniform float uCloudW;
float N(vec2 uv){ return texture(uNoise, uv/256.0).r; }
void main(){
  vec3 V = normalize(-vRel); vec2 q = vW.xz; float rd = 1.0 - 0.85*smoothstep(60.0, 1600.0, vDist);
  // local mean wind: the gradient wind times the terrain/breeze factor (wind shadows under high shores, funnelling)
  vec2 wfuv = (vW.xz - uWFInfo.xy)/uWFInfo.zw; float wfk = (wfuv.x > 0.0 && wfuv.x < 1.0 && wfuv.y > 0.0 && wfuv.y < 1.0) ? texture(uWF, wfuv).r : 1.0;
  float uWind = uWind0*wfk;
  // two scrolling ripple normal layers + a fine capillary layer close to the camera
  // wind ripples: crests run across the wind and travel downwind, so their grain shows the wind direction
  vec2 wd = uWDir, wp = vec2(-wd.y, wd.x);
  vec2 qw = vec2(dot(q, wd), dot(q, wp));                       // (downwind, across) coordinates
  float cs = 0.6 + 0.25*sqrt(max(uWind0, 0.0));                  // ripple phase speed, m/s
  // the waves' own slopes, per pixel (the mesh only carries their height): each train fades out where a pixel covers too much of
  // its wavelength, and what is filtered away comes back as roughness - so no moire or sparkle crawl toward the horizon
  float fw = max(length(dFdx(vP0)), length(dFdy(vP0))), nx = 0.0, nz = 0.0, vCrest = 0.0, lost = 0.0, tot = 1e-6;
  float grp1 = N(q*0.019 + vec2(3.1, 8.7)), grp2 = N(q*0.031 + vec2(57.3, 21.9));       // the short chop comes in patches (breaks up the regular criss-cross of a few wave trains)
  for (int i=0;i<14;i++){ float ka = wK[i]*wA[i], fd0 = 1.0 - smoothstep(0.25, 0.7, fw*wK[i]*0.159155); lost += ka*ka*(1.0 - fd0*fd0); tot += ka*ka;
    if (i >= 6 && i < 12) ka *= 0.35 + 1.3*((i & 1) == 0 ? grp1 : grp2);
    if (fd0 > 0.0) { float ph = wK[i]*dot(wDir[i], vP0) + wPh[i]; float c0 = cos(ph)*ka*fd0; nx += wDir[i].x*c0; nz += wDir[i].y*c0; vCrest += wQ[i]*ka*fd0*sin(ph); } }
  vec3 vN = normalize(vec3(-nx, 1.0 - vCrest, -nz));
  // wind ripples riding on them: three scales from a pre-differentiated (mipmapped) noise texture, one tap each
  vec2 a1 = vec2((qw.x - uTime*cs)*2.3, qw.y*0.9), a2 = vec2((qw.x - uTime*cs*0.8)*5.3, qw.y*2.4 + 17.0), a3 = vec2((qw.x - uTime*cs*0.6)*12.5, qw.y*6.1 + 41.0);
  vec2 rr = (texture(uRip, a1/256.0).rg - 0.5)*1.3;
  if (uQual > 0.5) rr += (texture(uRip, a2/256.0).rg - 0.5)*0.6 - rr*0.23;      // (low quality: one ripple layer)
  if (uQual > 0.5 && vDist < 120.0) rr += (texture(uRip, a3/256.0).rg - 0.5)*0.35*(1.0 - smoothstep(10.0, 120.0, vDist));
  rr = wd*rr.x*1.6 + wp*rr.y*0.8;    // mostly tilted along the wind
  vec2 g0 = q - uAdv; g0 = vec2(dot(g0, uWDir) / 1.2, dot(g0, vec2(-uWDir.y, uWDir.x)));   // along / across the wind, as Env::gustAt
  float g = N(g0*uGustK + vec2(31.7,7.3)), cp = N(g0*uPuffK + vec2(211.9,17.7));
  float l = mix(N(g0*uGustK/0.7 + vec2(101.3,55.1)), N(g0*uGustK/0.7 + vec2(17.9,143.3)), uPuffW);
  float gust = ((g - 0.5)*1.6 + 0.8*smoothstep(0.6,0.72,l) + (cp - 0.5)*0.8 - 0.16)*uGustiness;
  // weather at this patch of water: the squall line's gust spike (the dark wind line racing ahead of the rain) and the rain itself
  float fd = wxFrontD(vRel.xz), sq = wxSquall(fd), rain = wxRain(fd);
  // local wind on the water: puffs are ruffled (dark), lulls go glassy (bright with sky reflection)
  float edge = smoothstep(0.0, 0.2, gust)*(1.0 - smoothstep(0.25, 0.6, gust));          // cat's-paws: the leading edge of a puff breaks into fingers
  float paws = (N(g0/7.0 + vec2(71.3, 9.1)) - 0.5)*edge;
  float wl = max(0.0, uWind*(1.0 + gust*0.9 + paws*0.9)*(1.0 + 1.2*sq));
  float ruff = smoothstep(0.6, 4.5, wl) * (0.55 + 0.45*smoothstep(4.0, 10.0, wl));
  rr *= 1.0 - 0.5*rain;                                                                    // heavy rain knocks the small chop flat...
  if (rain > 0.01 && vDist < 90.0) { vec2 rq = q*5.0; float tt = uTime*6.0; vec2 dr = vec2(N(rq + vec2(tt, 1.3*tt)) - N(rq + vec2(0.4 + tt, 1.3*tt)), N(rq + vec2(-tt, 0.7*tt)) - N(rq + vec2(-tt, 0.4 + 0.7*tt)));
    rr += dr*rain*1.6*(1.0 - smoothstep(30.0, 90.0, vDist)); }                             // ...and pocks it with drop rings
  vec3 n = normalize(vN + vec3(rr.x, 0.0, rr.y)*(0.08 + ruff*(0.55 + uChop*0.5))*rd);
  // How a sailor reads the water (Cox & Munk 1954): wind raises the mean square slope of the capillary waves, and at a
  // low eye height you only see the facets tilted toward you. Those reflect sky from well above the bright horizon and
  // let more of the dark water body show (lower Fresnel) - so puffs are dark and lulls are glassy, bright mirrors.
  // This works at any range: the roughness changes brightness even where single ripples are far too small to see.
  // (slope spread about 1.6x Cox-Munk's, so the contrast survives on a screen)
  float sg = (0.015 + 0.045*wl*smoothstep(0.5, 2.0, wl))*clamp(1.0 + 0.9*uGustShow*clamp(gust + paws, -0.7, 1.0), 0.25, 2.2) + 0.08*rain;
  sg = sqrt(sg*sg*mix(0.3, 1.0, lost/tot) + 0.5*lost);   // where the waves are drawn they carry much of the slope themselves; beyond, it is all roughness                                            // slopes of the waves too small to draw at this range
  float mss = sg*sg, sv = max(V.y, 0.0);
  float bias = mss/(sv + sg);
  vec2 vh = normalize(V.xz + vec2(1e-5));
  vec3 ne = normalize(n + vec3(vh.x, 0.0, vh.y)*bias);
  float fres = 0.02 + 0.98*pow(1.0 - max(dot(ne,V),0.0), 5.0);
  fres = mix(fres, 1.0, 0.06*pow(1.0 - sv, 3.0)*smoothstep(0.0, 0.6, -(gust + paws)*uGustShow*1.6)*(1.0 - smoothstep(3.0, 9.0, wl)));   // lulls: a glassy sheen
  vec3 R = reflect(-V, ne); R.y = abs(R.y);
  float ry = max(R.y, 0.0);
  vec3 sky = mix(uSkyHor, uSkyTop, pow(ry,0.5)); sky = mix(sky, uSkyHor*1.06, exp(-ry*14.0)*0.35);
  sky = mix(sky, mix(uSkyHor, vec3(0.62,0.64,0.68), 0.6)*(0.25 + 0.75*uLight.y), smoothstep(0.65, 1.0, uCloudW)*0.85*smoothstep(0.0, 0.25, ry));   // overcast deck, as the sky shader
  if (uWx.x > 0.0) { float cR = dot(R.xz, uFront.xy), fdr = fd - cR*700.0/max(ry, 0.02);            // does the reflected ray end under the storm cloud?
    float under = smoothstep(-2600.0, -1500.0, fdr)*(1.0 - smoothstep(uFront.w, uFront.w + 2500.0, fdr));
    sky = mix(sky, mix(uSkyHor, uSkyTop, 0.4)*vec3(0.22,0.24,0.29)*(0.5 + 0.5*uLight.y) + vec3(0.7,0.76,0.9)*uWx.z*0.6, under*0.9); }
  float sd = texture(uSdf, (vW.xz - uSdfInfo.xy)/uSdfInfo.zw).r*1000.0;
  vec3 body = mix(uDeep, uShallow, (1.0 - smoothstep(0.0,900.0,sd))*0.7); body *= clamp(1.0 - 0.9*(gust + paws)*uGustShow - 0.12*ruff*uGustShow - 0.3*sq, 0.3, 1.25);
  // light passing through thin wave crests (subsurface glow on the faces facing the sun)
  float thin = clamp(vH/max(0.05,uHs*0.6), 0.0, 1.0);
  float sss = pow(max(dot(V, -vec3(uSun.x, 0.0, uSun.z)*0.9 + vec3(0.0,0.25,0.0)), 0.0), 3.0) * thin * uLight.x;
  body += uShallow*vec3(0.55,1.15,1.0)*sss*0.55;
  float wsh = sunShadow(vRel); body *= mix(0.78, 1.0, wsh);
  vec3 col = mix(body, sky, fres*(0.98 - 0.1*(1.0 - wsh)));
  float sp = max(dot(R, uSun),0.0); { vec3 Rg = reflect(-V, n); float sp2 = max(dot(Rg, uSun), 0.0); float ex = mix(600.0, 60.0, clamp(sg*4.0, 0.0, 1.0)); col += vec3(1.0,0.92,0.75)*(pow(sp2, ex)*(0.6 + ex*0.012) + pow(sp,18.0)*0.10)*uLight.x*wsh*(1.0 - 0.7*rain)*(1.0 - 0.8*clamp(uFogD2*3000.0,0.0,1.0)); } col *= mix(0.25, 1.0, uLight.y);
  // whitecaps: random breaking patches in strong wind plus foam streaks on the steepest crests
  // whitecap coverage after Monahan & O'Muircheartaigh (1980): W = 3.84e-6 U10^3.41 (1% at 20 kn, 4% at 30 kn, 10% at 40 kn)
  float Wc = 3.84e-6*pow(max(wl, 0.1), 3.41);
  // breakers ride the crests: the pattern travels downwind with the dominant waves and (near the eye) only shows on the crests
  float wc = 0.0, crest = 0.0, surf = 0.0, lane = 0.0; vec2 qc = vec2(qw.x - uTime*uCp*0.8, qw.y);
  if (wl > 3.5) {
    float wn = N(qc*vec2(1.3, 2.6))*N(qc*vec2(0.5, 0.9) + vec2(uTime*0.25, 0.0))*2.2*(0.72 + 0.56*N(qc*0.23 + vec2(0.0, 3.0)));   // individual breakers a few metres across, grouped loosely
    float th = mix(1.5, 0.8, clamp(pow(Wc/0.12, 0.33), 0.0, 1.0));
    float onCrest = mix(smoothstep(-0.02, 0.22, vCrest)*1.5, 1.0, smoothstep(120.0, 500.0, vDist));
    wc = smoothstep(th, th + 0.22, wn*mix(0.75, 1.15, clamp(onCrest, 0.0, 1.0))) * smoothstep(3.5, 6.5, wl) * (0.35 + 0.65*rd) * min(onCrest, 1.0);
    if (vDist < 150.0) wc *= mix(1.0, smoothstep(0.3, 0.6, N(qc*2.3 + vec2(uTime*0.3, 0.0))), 1.0 - smoothstep(20.0, 150.0, vDist));   // broken, lacy foam up close
    if (uWind > 6.0) crest = smoothstep(0.3, 0.6, vCrest) * smoothstep(6.0, 14.0, uWind) * (0.45 + 0.55*N(qc*1.7));
    // wind streaks: long foam lanes along the wind in a strong breeze (and stronger in the puffs)
    if (wl > 8.0 && vDist < 1500.0) lane = smoothstep(0.62, 0.8, N(vec2(qw.x*0.012 - uTime*0.02, qw.y*0.35))) * smoothstep(8.0, 13.0, wl) * (1.0 - smoothstep(200.0, 1500.0, vDist));
  }
  // surf line where waves meet the shore: a broken band that pulses with the swell
  if (sd < 9.0 + 6.0*uHs) surf = (1.0 - smoothstep(2.0, 9.0 + 6.0*uHs, sd)) * smoothstep(0.15, 0.8, uHs + 0.02*uWind) * (0.45 + 0.55*N(q*0.9 + vec2(uTime*0.3, uTime*0.17))) * (0.6 + 0.4*sin(uTime*1.3 + sd*0.6));
  float foam = clamp(wc*0.7 + crest*0.8*(1.0 - smoothstep(300.0, 2500.0, vDist)) + surf*0.8 + lane*0.35, 0.0, 1.0);
  col = mix(col, vec3(0.92,0.95,0.97)*mix(0.06,1.0,uLight.y), foam*0.85);
  float f = 1.0 - exp(-pow(uFogD*length(vRel),2.0)); col = mix(col, uFog, f);
  float dl = length(vRel);
  float f2 = 1.0 - exp(-pow(uFogD2*dl,2.0));
  if (uFogBank.x > 0.0) {   // fog banks: thicker or thinner along the line of sight, so a bank shows as a pale wall on the water
    float so = (wxFogSigma(uCam.xz) + wxFogSigma(uCam.xz + vRel.xz*0.5) + wxFogSigma(vW.xz))/3.0;
    f2 = max(f2*0.5, 1.0 - exp(-so*dl));
  }
  col = mix(col, uFog2, f2);
  // rain between us and this water: a grey veil that thickens with distance through the shower
  float rv = 1.0 - exp(-(0.4*uWx.w + 0.6*rain)*dl*4.5e-4); col = mix(col, mix(uFog, vec3(0.55,0.58,0.62)*mix(0.1,1.0,uLight.y), 0.5), rv);
  col += vec3(0.75,0.82,1.0)*uWx.z*0.25*(1.0 - smoothstep(2000.0, 20000.0, dl));   // lightning lights the water
  o = vec4(col, mix(0.78, 0.97, fres) * mix(0.72, 1.0, smoothstep(0.0, 45.0, sd))); gl_FragDepth = log2(vFlogz)*uFc; })";   // clearer water in the shallows near the shore
  return s;
}
static std::string vsSky() { std::string s = HDR; s += "layout(location=0) in vec3 aPos; out vec3 vD; out float vFlogz; void main(){ vD = aPos; gl_Position = uVP*vec4(aPos,1.0); vFlogz = 1.0 + gl_Position.w; }"; return s; }
static std::string fsSky() {
  std::string s = HDR; s += "uniform sampler2D uNoise;\n"; s += WX_GLSL;
  s += R"(
in vec3 vD; in float vFlogz; uniform float uTime; uniform vec3 uTop; uniform vec3 uHor; uniform float uCloud; uniform vec3 uLightCol; uniform vec2 uCloudWind; uniform int uSteps; uniform float uMoon; uniform sampler2D uSkyN; out vec4 o;
float h(vec2 p){ return fract(sin(dot(p, vec2(127.1,311.7)))*43758.5453); }
// value noise from a white-noise texture (one bilinear tap; the old sin-hash cost four hashes a call and breaks up into
// stripes on GPUs whose sin() loses precision)
float nn(vec2 p){ vec2 i=floor(p), f=fract(p); f=f*f*(3.0-2.0*f); return textureLod(uSkyN, (i + f + 0.5)/256.0, 0.0).r; }
float gClear = 1.0;                                             // how much of the bare sky (sun disc, moon, stars) still shows through
vec3 MX(vec3 c, vec3 x, float a){ gClear *= 1.0 - a; return mix(c, x, a); }
float fbm(vec2 p){ float s=0.0, a=0.5; for(int i=0;i<6;i++){ s+=a*nn(p); p=p*2.03+vec2(1.7,9.2); a*=0.5; } return s; }
float fbm4(vec2 p){ float s=0.0, a=0.5; for(int i=0;i<4;i++){ s+=a*nn(p); p=p*2.03+vec2(1.7,9.2); a*=0.5; } return s*1.07; }
// the same, band-limited: octaves finer than the march can sample (fp = step length in noise units) fade to their mean,
// so long steps toward the horizon do not turn fine cloud detail into dither noise
float fbm4L(vec2 p, float fp){ float s=0.0, a=0.5, f=1.0; for(int i=0;i<4;i++){ float w = 1.0 - smoothstep(0.3, 0.8, fp*f); s+=a*(w > 0.0 ? mix(0.5, nn(p), w) : 0.5); p=p*2.03+vec2(1.7,9.2); a*=0.5; f*=2.03; } return s*1.07; }
void main(){ vec3 d = normalize(vD); float y = max(d.y,0.0);
  // sky: zenith to horizon gradient, brighter haze band at the horizon, Mie glow round the sun
  vec3 col = mix(uHor, uTop, pow(y,0.5)); col = mix(col, uHor*1.06, exp(-y*14.0)*0.35);
  float s = max(dot(d,uSun),0.0);
  col += vec3(1.0,0.86,0.62)*(pow(s,40.0)*0.22 + pow(s,6.0)*0.10)*uLight.x;     // (the disc itself, the moon and the stars are drawn sharp by the composite pass)
  if (uMoon > 0.0) col += vec3(0.92,0.94,1.0)*(pow(s, 60.0)*0.05)*uMoon;
  // clouds: a raymarched cumulus layer (base 1100 m, tops to ~2600 m) whose cover follows the weather; Beer-Lambert
  // extinction, a short march toward the sun for self-shadowing, powder darkening, silver linings, and a stratus deck
  // that thickens as the cover goes overcast. Drifts with the wind aloft.
  if (d.y > 0.004) {
    float cover = clamp(uCloud, 0.0, 1.0);
    float b0 = 1100.0, b1 = 1100.0 + mix(900.0, 1500.0, cover);
    float t0 = b0 / d.y, t1 = b1 / d.y; t1 = min(t1, t0 + 6000.0);
    const int NS = 12; int ns = clamp(uSteps, 4, NS); float dt = (t1 - t0) / float(ns);
    vec2 drift = uCloudWind * uTime;
    float T = 1.0; vec3 L = vec3(0.0);
    vec3 sunC = mix(vec3(1.0,0.98,0.95), uLightCol, 0.6) * (0.35 + 1.1*uLight.x);
    vec3 ambC = mix(uHor, uTop, 0.35) * (0.75 + 0.35*uLight.y);
    float ign = fract(52.9829189*fract(dot(gl_FragCoord.xy, vec2(0.06711056, 0.00583715))));   // interleaved gradient noise: no stripes, blurs away when stretched
    float jit = (0.25 + 0.5*ign) * dt;
    float fp = dt * length(d.xz) / 2600.0;
    if (uSteps < 1) {   // low quality: one flat layer, shaded by how deep into the cloud we are - no march
      vec3 p = d * ((b0 + b1) * 0.5 / d.y); vec2 q = (p.xz + drift) / 2600.0;
      float base = fbm4(q) - mix(0.62, 0.22, cover), a = smoothstep(0.0, 0.3, base);
      vec3 Sc = sunC * mix(1.0, 0.45, smoothstep(0.05, 0.45, base)) * (0.55 + 0.9 * pow(max(dot(d, uSun), 0.0), 6.0)) + ambC * 0.75;
      L = a * Sc; T = 1.0 - a;
    } else
    for (int k = 0; k < NS; k++) {
      if (k >= ns) break;
      float tt = t0 + jit + dt * float(k); vec3 p = d * tt; float hh = (p.y - b0) / (b1 - b0);
      vec2 q = (p.xz + drift) / 2600.0;
      float base = fbm4L(q, fp) - mix(0.62, 0.22, cover);
      float prof = smoothstep(0.0, 0.18, hh) * (1.0 - smoothstep(0.35 + 0.5*base, 1.0, hh));
      float den = clamp(base * 3.0, 0.0, 1.0) * prof;
      if (den > 0.01) {
        if (fp*6.0 < 0.8) den *= mix(1.0, 0.85 + 0.3*nn(q * 6.0), 1.0 - smoothstep(0.3, 0.8, fp*6.0));   // billowy edges
        // light: two samples toward the sun
        float ls = 0.0;
        { vec3 lp = p + uSun * 260.0; float lh = (lp.y - b0) / (b1 - b0); vec2 lq = (lp.xz + drift) / 2600.0;
          ls = 2.0 * clamp((fbm4L(lq, fp) - mix(0.62, 0.22, cover)) * 3.0, 0.0, 1.0) * smoothstep(0.0, 0.18, lh) * (1.0 - smoothstep(0.6, 1.0, lh)); }
        float sigma = den * 0.0045;
        float sunT = exp(-ls * 0.7) * (1.0 - exp(-den * 2.0) * 0.35);   // self-shadow + powder
        float phase = 0.55 + 0.9 * pow(max(dot(d, uSun), 0.0), 6.0);
        vec3 Sc = sunC * sunT * phase + ambC * (0.55 + 0.45 * hh);
        float a = 1.0 - exp(-sigma * dt);
        L += T * a * Sc; T *= 1.0 - a;
        if (T < 0.03) break;
      }
    }
    float fade = smoothstep(0.004, 0.08, d.y);
    vec3 cc = mix(vec3(0.03,0.035,0.05), L / max(1.0 - T, 1e-3), clamp(uLight.y * 1.1, 0.0, 1.0));
    col = MX(col, cc, (1.0 - T) * fade);
    // overcast: a uniform grey stratus deck that greys the whole sky
    col = MX(col, mix(uHor, vec3(0.62,0.64,0.68), 0.6) * (0.25 + 0.75*uLight.y), smoothstep(0.65, 1.0, cover) * 0.85 * smoothstep(0.0, 0.25, d.y));
  }
  // squall line / thunderstorm: a wall of cumulonimbus along the gust front - dark shelf cloud leading it, towers to 7-10 km
  // with an anvil spreading ahead, lit from inside by lightning - and the grey rain shaft hanging under it.
  if (uWx.x > 0.0 && d.y > 0.0015) {
    float c = dot(d.xz, uFront.xy); vec2 perp = vec2(-uFront.y, uFront.x);
    float top = mix(5200.0, 9800.0, uWx.y)*(0.6 + 0.4*clamp(uWx.x*1.4, 0.0, 1.0)), hb = mix(900.0, 650.0, uWx.y);
    float A = 6000.0, B = uFront.w + 2500.0;                       // cloud from A ahead of the gust front to B behind it
    float ta = 0.0, tb = 70000.0;
    if (abs(c) > 1e-4) { float x0 = (uFront.z - B)/c, x1 = (uFront.z + A)/c; ta = max(ta, min(x0, x1)); tb = min(tb, max(x0, x1)); }
    else if (uFront.z < -A || uFront.z > B) tb = -1.0;
    float tr0 = ta, tr1 = min(tb, hb/d.y);                          // rain: the part of the ray under the cloud base
    ta = max(ta, hb/d.y); tb = min(tb, top/d.y);
    if (tb > ta) {
      int ns = uSteps >= 12 ? 10 : uSteps >= 8 ? 7 : 4; float dt = (tb - ta)/float(ns), T = 1.0; vec3 L = vec3(0.0);
      float jit = (fract(52.9829189*fract(dot(gl_FragCoord.xy + 3.0, vec2(0.06711056, 0.00583715)))) - 0.5)*0.6;
      for (int k = 0; k < 10; k++) { if (k >= ns) break;
        float tt = ta + dt*(float(k) + 0.5 + jit); vec3 p = d*tt; float fdp = uFront.z - c*tt, lat = dot(p.xz, perp) + uWx2.x;
        float tw = smoothstep(0.3, 0.7, fbm4(vec2(lat/5200.0, 3.7)));                    // tower heights along the line
        float fde = fdp + 2200.0*(nn(vec2(lat/1900.0, p.y/2600.0)) - 0.5);               // the bulging leading face
        float topL = top*mix(0.38, 1.0, tw);
        float body = (1.0 - smoothstep(topL*0.84, topL, p.y))*smoothstep(-1300.0, -200.0, fde);
        float anvil = smoothstep(0.45, 0.6, tw)*smoothstep(top*0.84, top*0.88, p.y)*smoothstep(-5200.0, -3600.0, fde)*uWx.y;   // anvil spreading ahead of the tallest towers
        float shelf = (1.0 - smoothstep(hb + 250.0, hb + 700.0, p.y))*smoothstep(-2400.0, -1700.0, fde);                     // low shelf cloud leading the gust front
        float back = 1.0 - smoothstep(uFront.w, B, fdp);
        float den = max(max(body, shelf), anvil*0.5)*back;
        float er = fbm4(vec2(lat, p.y*1.3)/1700.0 + vec2(fdp/3100.0, 1.0));
        den *= smoothstep(0.36, 0.56, er + den*0.38);
        if (den > 0.01) {
          float hy = clamp((p.y - hb)/(top - hb), 0.0, 1.0);
          float mott = 0.75 + 0.5*nn(vec2(lat, fdp)/1300.0);                                // mottled underside
          vec3 base = mix(uHor, uTop, 0.4)*vec3(0.20,0.22,0.27)*(0.5 + 0.5*uLight.y)*mott;  // the dark, bruised base
          float face = 0.7 + 0.3*clamp(dot(normalize(uSun.xz + vec2(1e-4)), uFront.xy*sign(-uFront.z - 1.0)), -1.0, 1.0);   // is the sun on the side we see?
          float bump = clamp(1.0 + 2.2*(er - fbm4(vec2(lat + 260.0*uSun.x, (p.y + 260.0*uSun.y)*1.3)/1700.0 + vec2(fdp/3100.0, 1.0))), 0.55, 1.5);
          vec3 lit = (mix(vec3(1.0,0.98,0.95), uLightCol, 0.6)*(0.2 + 1.0*uLight.x)*face*bump + mix(uHor, uTop, 0.35)*0.85)*(0.8 + 0.2*tw);
          vec3 Sc = mix(base, lit, smoothstep(0.10, 0.55, hy)*(0.35 + 0.65*step(-900.0, -fde + 0.0*hy) ));
          Sc = mix(Sc, lit*0.9, anvil*0.6);
          Sc += vec3(0.80,0.86,1.0)*uWx.z*1.1*exp(-pow((lat - uWx2.x - uWx2.y)/1700.0, 2.0))*exp(-pow((fdp - 1200.0)/2500.0, 2.0))*(0.35 + 0.65*(1.0 - hy));   // lightning inside the cloud
          float a = 1.0 - exp(-den*0.0016*dt); L += T*a*Sc; T *= 1.0 - a; if (T < 0.03) break; }
      }
      col = MX(col, L/max(1.0 - T, 1e-3)*mix(0.12, 1.0, clamp(uLight.y*1.1 + uWx.z, 0.0, 1.0)), (1.0 - T)*smoothstep(0.0015, 0.02, d.y));
    }
    if (tr1 > tr0) {   // rain shaft: grey streaked veil between the cloud base and the water
      float od = 0.0; for (int k = 0; k < 5; k++) { float tt = tr0 + (tr1 - tr0)*(float(k) + 0.5)/5.0; float fdp = uFront.z - c*tt, lat = dot(d.xz*tt, perp) + uWx2.x;
        od += wxRain(fdp)*(0.55 + 0.9*nn(vec2(lat/900.0 + fdp/2500.0, 2.0))); }
      od *= (tr1 - tr0)/5.0*5.0e-4;
      col = MX(col, mix(uHor, vec3(0.30,0.33,0.38), 0.8)*(0.2 + 0.8*uLight.y) + vec3(0.6,0.66,0.8)*uWx.z*0.5, 1.0 - exp(-od));
    }
  }
  col = MX(col, uHor, smoothstep(0.05,-0.02,d.y));
  // fog banks standing off on the water: integrate the patchy fog along the sight line through the low fog layer
  if (uFogBank.x > 0.0 && d.y < 0.35) {
    float tmax = min(uFogBank.w/max(d.y, 0.004), 16000.0), od = 0.0; vec2 dh = normalize(d.xz + vec2(1e-6));
    for (int k = 0; k < 6; k++) { float tt = tmax*(float(k) + 0.5)/6.0; od += wxFogSigma(uCam.xz + dh*tt); }
    od *= tmax/6.0; col = MX(col, uFog2, 1.0 - exp(-od));
  }
  col = MX(col, uFog2, clamp(uFogD2*2500.0,0.0,1.0)*(1.0 - 0.45*smoothstep(0.0,0.6,d.y))); o = vec4(col, gClear); })";
  return s;
}
// The sky is rendered small (clouds are soft) and stretched over the window by this pass, which adds the sharp things:
// the sun's disc, the moon and the stars, dimmed by whatever cloud is in front of them.
static std::string fsSkyBlit() {
  std::string s = HDR;
  s += R"(
in vec3 vD; in float vFlogz; uniform sampler2D uSkyTex; uniform vec2 uInvRes; uniform vec2 uSkyTexel; uniform float uMoon; out vec4 o;
float h(vec2 p){ return fract(sin(dot(p, vec2(127.1,311.7)))*43758.5453); }
void main(){ vec3 d = normalize(vD); vec2 uv = gl_FragCoord.xy*uInvRes; vec2 e = uSkyTexel*0.75;
  vec4 t = 0.25*(texture(uSkyTex, uv + e) + texture(uSkyTex, uv - e) + texture(uSkyTex, uv + vec2(e.x, -e.y)) + texture(uSkyTex, uv + vec2(-e.x, e.y)));   // a small tent filter: hides the march's dither
  vec3 col = t.rgb;
  float s = max(dot(d,uSun),0.0); vec3 add = vec3(1.0,0.86,0.62)*pow(s,700.0)*7.0*uLight.x;
  if (uMoon > 0.0) add += vec3(0.92,0.94,1.0)*(smoothstep(0.99990, 0.99996, s)*1.2 + pow(s, 900.0)*0.25)*uMoon;
  if (uLight.y < 0.35 && d.y > 0.0) { vec2 g = floor(d.xz/(d.y+0.3)*420.0); float st = step(0.9975, h(g)) * (0.4 + 0.6*h(g+7.0)); add += vec3(st)*(1.0 - smoothstep(0.08,0.35,uLight.y))*smoothstep(0.0,0.2,d.y); }
  o = vec4(col + add*t.a, 1.0); gl_FragDepth = log2(vFlogz)*uFc; })";
  return s;
}
static std::string vsWake() { std::string s = HDR; s += "layout(location=0) in vec3 aPos; layout(location=1) in float aA; out float vA; out float vFlogz; out float vD; void main(){ vA = aA; vec3 r = aPos - uCam; vD = length(r); gl_Position = uVP*vec4(r,1.0); vFlogz = 1.0 + gl_Position.w; }"; return s; }
static std::string fsWake() { std::string s = HDR; s += "in float vA; in float vFlogz; in float vD; out vec4 o; void main(){ float f = 1.0 - exp(-pow(uFogD*vD,2.0)) ; float f2 = 1.0 - exp(-pow(uFogD2*vD,2.0)); vec3 c = vec3(0.93,0.96,0.98)*mix(0.08,1.0,uLight.y*min(1.0,uLight.x+0.3)); o = vec4(c, vA*0.55*(1.0-max(f,f2))); gl_FragDepth = log2(vFlogz)*uFc; }"; return s; }
static std::string vsSpray() { std::string s = HDR; s += "layout(location=0) in vec3 aPos; layout(location=1) in vec2 aSA; uniform float uPx; out float vA; out float vFlogz; void main(){ vec3 r = aPos - uCam; vA = aSA.y; gl_Position = uVP*vec4(r,1.0); gl_PointSize = clamp(aSA.x*uPx/max(gl_Position.w,0.5), 1.0, 64.0); vFlogz = 1.0 + gl_Position.w; }"; return s; }
static std::string fsSpray() { std::string s = HDR; s += "in float vA; in float vFlogz; out vec4 o; void main(){ vec2 d = gl_PointCoord*2.0-1.0; float r = dot(d,d); if (r > 1.0) discard; vec3 c = mix(vec3(0.93,0.96,0.99), uFog, 0.15)*mix(0.08,1.0,uLight.y); o = vec4(c, vA*(1.0-r)); gl_FragDepth = log2(vFlogz)*uFc; }"; return s; }
static std::string vsLines() { std::string s = HDR; s += "layout(location=0) in vec3 aPos; layout(location=1) in vec3 aC; out vec3 vC; out float vFlogz; void main(){ vC = aC; gl_Position = uVP*vec4(aPos - uCam,1.0); vFlogz = 1.0 + gl_Position.w; }"; return s; }
static std::string fsLines() { std::string s = HDR; s += "in vec3 vC; in float vFlogz; out vec4 o; void main(){ o = vec4(vC,0.85); gl_FragDepth = log2(vFlogz)*uFc; }"; return s; }

static Mesh upload(const Geom& g) { Mesh m; m.upload(g.v, g.i); return m; }
void TiledMesh::free() { for (auto& t : tiles) t.m.free(); tiles.clear(); }
void TiledMesh::build(const Geom& g, float tile) {
  free(); if (g.i.empty()) return;
  struct B { Geom g; std::unordered_map<uint32_t, uint32_t> remap; float lo[3] = {1e30f, 1e30f, 1e30f}, hi[3] = {-1e30f, -1e30f, -1e30f}; };
  std::map<std::pair<int, int>, B> bins;
  for (size_t k = 0; k + 2 < g.i.size(); k += 3) {
    const float *a = &g.v[(size_t)g.i[k] * 9], *b = &g.v[(size_t)g.i[k + 1] * 9], *c = &g.v[(size_t)g.i[k + 2] * 9];
    B& bin = bins[{(int)std::floor((a[0] + b[0] + c[0]) / 3 / tile), (int)std::floor((a[2] + b[2] + c[2]) / 3 / tile)}];
    for (int q = 0; q < 3; q++) { uint32_t src = g.i[k + q]; auto it = bin.remap.find(src); uint32_t dst;
      if (it == bin.remap.end()) { dst = (uint32_t)(bin.g.v.size() / 9); const float* p = &g.v[(size_t)src * 9]; bin.g.v.insert(bin.g.v.end(), p, p + 9); bin.remap[src] = dst;
        for (int d = 0; d < 3; d++) { bin.lo[d] = std::min(bin.lo[d], p[d]); bin.hi[d] = std::max(bin.hi[d], p[d]); } }
      else dst = it->second;
      bin.g.i.push_back(dst); }
  }
  for (auto& kv : bins) { Tile t; t.m = upload(kv.second.g); for (int d = 0; d < 3; d++) { t.lo[d] = kv.second.lo[d]; t.hi[d] = kv.second.hi[d]; } tiles.push_back(t); }
}
// ox, oz: where the mesh's origin is relative to the camera. Tiles out of view are skipped, and so are tiles that would be
// about a pixel tall (pier decks and piles several km off).
void World::drawTiled(const TiledMesh& tm, const Camera& cam, double ox, double oz) {
  for (auto& t : tm.tiles) {
    float x0 = t.lo[0] + (float)ox, x1 = t.hi[0] + (float)ox, z0 = t.lo[2] + (float)oz, z1 = t.hi[2] + (float)oz, y0 = t.lo[1] - (float)cam.y, y1 = t.hi[1] - (float)cam.y;
    if (!frustum.box(x0, y0, z0, x1, y1, z1)) continue;
    double dx = std::max({(double)x0, (double)-x1, 0.0}), dz = std::max({(double)z0, (double)-z1, 0.0}), dy = std::max({(double)y0, (double)-y1, 0.0}), d = std::sqrt(dx * dx + dy * dy + dz * dz);
    double hgt = std::max(0.0f, t.hi[1]) - std::max(0.0f, t.lo[1]), flat = std::min(40.0, (double)std::max(x1 - x0, z1 - z0)) * dy / std::max(d, 1.0);   // seen from above, its footprint counts
    if (std::max(hgt, flat) < d * (rq >= 2 ? 0.0009 : rq == 1 ? 0.0013 : 0.002)) continue;
    t.m.draw();
  }
}

// ---------------- World ----------------
// Race committee boat: a ~12 m motor yacht. Local frame: z = length (bow toward -z), x = beam, y up from the waterline.
static Geom committeeBoatGeom() {
  Geom g; const float L = 12.0f, B = 4.1f; const int N = 14;
  Vec3 white{0.95f, 0.95f, 0.93f}, deck{0.82f, 0.80f, 0.74f}, boot{0.15f, 0.22f, 0.35f}, glass{0.12f, 0.16f, 0.2f};
  auto half = [&](float s) { float b = s < 0.65f ? 1.0f : std::sqrt(std::max(0.0f, 1 - std::pow((s - 0.65f) / 0.35f, 2.0f))); return B / 2 * (0.86f + 0.14f * (s < 0.65f ? 1 : 0)) * std::max(0.03f, b); };   // s: 0 transom .. 1 bow
  auto sheer = [&](float s) { return 1.25f + 0.55f * s * s; };
  auto keel = [&](float s) { return -0.75f + 0.55f * std::pow(std::max(0.0f, s - 0.55f) / 0.45f, 1.6f); };
  std::vector<uint32_t> top[2], bot[2];
  for (int k = 0; k <= N; k++) {
    float s = (float)k / N, z = L / 2 - s * L, hb = half(s), sh = sheer(s), kl = keel(s);
    for (int sd = 0; sd < 2; sd++) {
      float x = (sd ? 1 : -1) * hb;
      top[sd].push_back(g.vert({x, sh, z}, {x > 0 ? 1.0f : -1.0f, 0.2f, 0}, white));
      bot[sd].push_back(g.vert({x * 0.92f, -0.05f, z}, {x > 0 ? 1.0f : -1.0f, -0.3f, 0}, boot));
    }
    g.vert({0, kl, z}, {0, -1, 0}, boot);
  }
  // topsides (sheer to waterline), bottom (waterline to keel), deck
  for (int k = 0; k < N; k++) {
    for (int sd = 0; sd < 2; sd++) {
      uint32_t a = top[sd][k], b = top[sd][k + 1], c = bot[sd][k], d = bot[sd][k + 1];
      g.tri(a, c, b); g.tri(b, c, d);
      uint32_t ka = (uint32_t)(k * 5 + 4), kb = (uint32_t)((k + 1) * 5 + 4);
      g.tri(c, ka, d); g.tri(d, ka, kb);
    }
    uint32_t c0 = g.vert({0, sheer(k / (float)N) + 0.08f, L / 2 - k * L / N}, {0, 1, 0}, deck), c1 = g.vert({0, sheer((k + 1) / (float)N) + 0.08f, L / 2 - (k + 1) * L / N}, {0, 1, 0}, deck);
    for (int sd = 0; sd < 2; sd++) {
      uint32_t a = g.vert(Vec3{g.v[top[sd][k] * 9], g.v[top[sd][k] * 9 + 1], g.v[top[sd][k] * 9 + 2]}, {0, 1, 0}, deck);
      uint32_t b = g.vert(Vec3{g.v[top[sd][k + 1] * 9], g.v[top[sd][k + 1] * 9 + 1], g.v[top[sd][k + 1] * 9 + 2]}, {0, 1, 0}, deck);
      g.tri(a, b, c0); g.tri(b, c1, c0);
    }
  }
  // transom
  { uint32_t a = g.vert({-half(0), sheer(0), L / 2}, {0, 0, 1}, white), b = g.vert({half(0), sheer(0), L / 2}, {0, 0, 1}, white), c = g.vert({half(0) * 0.92f, -0.05f, L / 2}, {0, 0, 1}, white), d = g.vert({-half(0) * 0.92f, -0.05f, L / 2}, {0, 0, 1}, white); g.tri(a, b, c); g.tri(a, c, d); }
  // deckhouse with windows, flybridge with a bimini, signal mast with the orange RC flag
  g.append(box({3.2f, 1.7f, 4.6f}, white, {0, 1.25f + 0.85f, -0.6f}));
  g.append(box({3.25f, 0.6f, 4.0f}, glass, {0, 2.35f, -0.6f}));
  g.append(box({3.0f, 0.12f, 3.2f}, white, {0, 3.05f, 0.2f}));
  g.append(box({2.6f, 0.06f, 2.4f}, {0.15f, 0.25f, 0.45f}, {0, 4.1f, 0.4f}));
  for (float xx : {-1.2f, 1.2f}) for (float zz : {-0.7f, 1.5f}) g.append(cylinder(0.025f, 0.025f, 1.05f, 5, {0.8f, 0.8f, 0.8f}, {xx, 3.6f, zz}));
  g.append(cylinder(0.05f, 0.06f, 4.2f, 6, {0.85f, 0.85f, 0.85f}, {0, 3.0f + 2.1f, -1.6f}));
  g.append(box({1.6f, 0.04f, 0.04f}, {0.85f, 0.85f, 0.85f}, {0, 6.3f, -1.6f}));
  g.append(box({0.02f, 0.65f, 0.95f}, {1.0f, 0.48f, 0.0f}, {0.75f, 5.9f, -1.6f + 0.5f}));
  // rails
  for (int sd = -1; sd <= 1; sd += 2) for (int k = 1; k < N; k += 2) { float s = (float)k / N; g.append(cylinder(0.02f, 0.02f, 0.7f, 4, {0.8f, 0.8f, 0.8f}, {sd * half(s) * 0.95f, sheer(s) + 0.35f, L / 2 - s * L})); }
  g.computeNormals();
  return g;
}
bool World::init() {
  bool ok = obj.build(vsObj(false).c_str(), fsObj().c_str(), "object") && inst.build(vsObj(true).c_str(), fsObj().c_str(), "instanced") &&
            terrain.build(vsTerrain().c_str(), fsTerrain().c_str(), "terrain") && water.build(vsWater().c_str(), fsWater().c_str(), "water") &&
            sky.build(vsSky().c_str(), fsSky().c_str(), "sky") && skyBlit.build(vsSky().c_str(), fsSkyBlit().c_str(), "skyblit") && wake.build(vsWake().c_str(), fsWake().c_str(), "wake") && lines.build(vsLines().c_str(), fsLines().c_str(), "lines") && sprayShader.build(vsSpray().c_str(), fsSpray().c_str(), "spray") && depthSh.build(vsObj(false).c_str(), "#version 330 core\nvoid main(){}\n", "depth");
  if (!ok) return false;
  if (!wx.initGL()) return false;
  skyMesh = upload(sphere(140000, 32, 16, {1, 1, 1}));
  navLight = upload(sphere(1, 8, 6, {1, 1, 1}));
  // water: radial grid around the camera
  {
    std::vector<float> rings; rings.push_back(0); double r = 0.5;                  // 0.5 m rings near the eye, so short lake chop has real shape
    while (r < 90000) { rings.push_back((float)r); r = r < 30 ? r + 0.5 : r * 1.045; }
    const int segs = 256; Geom g;
    g.vert({0, 0, 0}, {0, 1, 0}, {1, 1, 1});
    for (size_t i = 1; i < rings.size(); i++) for (int s = 0; s < segs; s++) { float a = (float)s / segs * 6.2831853f; g.vert({std::cos(a) * rings[i], 0, std::sin(a) * rings[i]}, {0, 1, 0}, {1, 1, 1}); }
    for (int s = 0; s < segs; s++) g.tri(0, 1 + (s + 1) % segs, 1 + s);
    for (size_t i = 1; i + 1 < rings.size(); i++) for (int s = 0; s < segs; s++) {
      uint32_t a = 1 + (uint32_t)(i - 1) * segs + s, b = 1 + (uint32_t)(i - 1) * segs + (s + 1) % segs, c = 1 + (uint32_t)i * segs + s, d = 1 + (uint32_t)i * segs + (s + 1) % segs;
      g.tri(a, b, c); g.tri(b, d, c);
    }
    waterMesh = upload(g);
  }
  glGenTextures(1, &noiseTex); glBindTexture(GL_TEXTURE_2D, noiseTex);
  glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
  glTexImage2D(GL_TEXTURE_2D, 0, GL_R8, Env::NS, Env::NS, 0, GL_RED, GL_UNSIGNED_BYTE, Env::noise);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_REPEAT); glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_REPEAT);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR); glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
  glGenerateMipmap(GL_TEXTURE_2D); glTexParameterf(GL_TEXTURE_2D, 0x84FE /*MAX_ANISOTROPY*/, 4.0f);
  {  // white noise for the sky shader's value noise
    std::vector<uint8_t> wn(256 * 256); uint32_t r = 2463534242u; for (auto& v : wn) { r ^= r << 13; r ^= r >> 17; r ^= r << 5; v = (uint8_t)(r >> 11); }
    glGenTextures(1, &skyNoiseTex); glBindTexture(GL_TEXTURE_2D, skyNoiseTex);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_R8, 256, 256, 0, GL_RED, GL_UNSIGNED_BYTE, wn.data());
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_REPEAT); glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_REPEAT);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR); glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
  }
  {  // ripple slopes: the gradient of two octaves of the noise, pre-differentiated so the water shader needs one tap per layer;
     // mipmapped, so ripples too fine to see average out to a flat (rough) surface instead of sparkling
    const int RN = 512; std::vector<uint8_t> rp((size_t)RN * RN * 2);
    auto nz = [](double x, double y) { int N = Env::NS; double fx = std::floor(x), fy = std::floor(y); int x0 = (((int)fx % N) + N) % N, y0 = (((int)fy % N) + N) % N, x1 = (x0 + 1) % N, y1 = (y0 + 1) % N; double u = x - fx, v = y - fy;
      u = u * u * (3 - 2 * u); v = v * v * (3 - 2 * v);
      return ((Env::noise[y0 * N + x0] * (1 - u) + Env::noise[y0 * N + x1] * u) * (1 - v) + (Env::noise[y1 * N + x0] * (1 - u) + Env::noise[y1 * N + x1] * u) * v) / 255.0; };
    auto hgt = [&](double x, double y) { return nz(x, y) + 0.45 * nz(2 * x + 37.5, 2 * y + 11.5); };
    for (int y = 0; y < RN; y++) for (int x = 0; x < RN; x++) { double u = x * 0.5, v = y * 0.5, e = 0.25;
      double gx = (hgt(u - e, v) - hgt(u + e, v)) * 0.37 / (2 * e), gy = (hgt(u, v - e) - hgt(u, v + e)) * 0.37 / (2 * e);
      rp[((size_t)y * RN + x) * 2] = (uint8_t)std::max(0, std::min(255, (int)std::lround(127.5 + gx * 255))); rp[((size_t)y * RN + x) * 2 + 1] = (uint8_t)std::max(0, std::min(255, (int)std::lround(127.5 + gy * 255))); }
    glGenTextures(1, &ripTex); glBindTexture(GL_TEXTURE_2D, ripTex);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RG8, RN, RN, 0, GL_RG, GL_UNSIGNED_BYTE, rp.data());
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_REPEAT); glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_REPEAT);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR); glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glGenerateMipmap(GL_TEXTURE_2D); glTexParameterf(GL_TEXTURE_2D, 0x84FE /*MAX_ANISOTROPY*/, 8.0f);
  }
  {
    auto G = Geo::grid(); std::vector<uint8_t> f((size_t)G.NX * G.NZ);
    for (size_t i = 0; i < f.size(); i++) f[i] = (uint8_t)std::max(0, std::min(255, (int)std::lround(G.SDF[i] / 1000.0 * 255)));
    glGenTextures(1, &sdfTex); glBindTexture(GL_TEXTURE_2D, sdfTex);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_R8, G.NX, G.NZ, 0, GL_RED, GL_UNSIGNED_BYTE, f.data());
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE); glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR); glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
  }
  // marks
  {  // inflatable racing mark: ~1.5 m diameter, ~1.8 m above the water (drawn 0.3 m sunk), rounded top, dark anchor-line collar
    Geom g = cylinder(0.74f, 0.76f, 1.75f, 24, {1, 1, 1}, {0, 0.875f, 0});
    Geom top = sphere(0.74f, 24, 8, {1, 1, 1}); top.transform(Mat4::translate(0, 1.75f, 0) * Mat4::scale(1, 0.38f, 1)); g.append(top);
    g.append(cylinder(0.77f, 0.77f, 0.08f, 24, {0.85f, 0.85f, 0.85f}, {0, 0.55f, 0}));
    markBuoy = upload(g);
  }
  { Geom g = sphere(0.5f, 16, 10, {1, 1, 1}, {0, 0.35f, 0}); g.append(cylinder(0.025f, 0.03f, 2.6f, 6, {0.2f, 0.2f, 0.2f}, {0, 1.6f, 0})); g.append(box({0.55f, 0.38f, 0.02f}, {1, 1, 1}, {0.29f, 2.7f, 0})); markPin = upload(g); }   // pin: small ball with a 2.6 m flag pole
  markCommittee = upload(committeeBoatGeom());   // ~12 m motor yacht with a deckhouse, flybridge and signal mast
  { Geom g = cylinder(0.45f, 0.6f, 2.4f, 12, {0.14f, 0.64f, 0.42f}, {0, 0.9f, 0}); g.append(cylinder(0.0f, 0.5f, 0.8f, 12, {0.14f, 0.64f, 0.42f}, {0, 2.5f, 0})); markWay = upload(g); }
  // vegetation, houses, aids (instanced)
  treeCone = upload(cylinder(0.0f, 4.5f, 14, 6, {1, 1, 1}, {0, 9, 0}));
  treeBall = upload(sphere(5.5f, 6, 4, {1, 1, 1}, {0, 8, 0}));
  house = upload(box({9, 6, 12}, {1, 1, 1}, {0, 3, 0}));
  { Geom g = cylinder(0.0f, 8.5f, 4, 4, {1, 1, 1}, {0, 8, 0}); g.transform(Mat4::rotY(0.785f) * Mat4::scale(1, 1, 1.35f)); roof = upload(g); }
  aidCan = upload(cylinder(0.55f, 0.6f, 1.8f, 10, {1, 1, 1}, {0, 0.6f, 0}));
  aidNun = upload(cylinder(0.0f, 0.7f, 2.0f, 10, {1, 1, 1}, {0, 0.8f, 0}));
  aidSpar = upload(cylinder(0.3f, 0.45f, 2.4f, 8, {1, 1, 1}, {0, 0.9f, 0}));
  { Geom g = cylinder(0.12f, 0.15f, 5, 6, {0.4f, 0.35f, 0.3f}, {0, 2.5f, 0}); g.append(box({1.1f, 1.1f, 0.1f}, {1, 1, 1}, {0, 4.6f, 0})); aidPost = upload(g); }
  { Geom g = cylinder(0.5f, 0.8f, 8, 8, {1, 1, 1}, {0, 4, 0}); g.append(cylinder(0.6f, 0.6f, 1.2f, 8, {1.0f, 0.96f, 0.75f}, {0, 8.6f, 0})); aidLight = upload(g); }
  buildLandmarks();
  glGenVertexArrays(1, &wakeVao); glGenBuffers(1, &wakeVbo); glGenVertexArrays(1, &sprayVao); glGenBuffers(1, &sprayVbo);
  glGenVertexArrays(1, &lineVao); glGenBuffers(1, &lineVbo);
  return true;
}
void World::setSun(double el, double az, uint32_t fog) {
  double e = el * D2R, a = az * D2R;
  sunDir = Vec3{(float)(std::sin(a) * std::cos(e)), (float)std::sin(e), (float)(-std::cos(a) * std::cos(e))}.norm();
  fogColor = hexColor(fog);
}
void World::setSky(const Env::Sky& k, double squall) {
  double e = k.sunElev * D2R, a = k.sunAz * D2R;
  // below the horizon the "sun" light comes from the moon-lit sky: keep a weak direction from above
  if (k.sunElev < 2) e = 25 * D2R;
  sunDir = Vec3{(float)(std::sin(a) * std::cos(e)), (float)std::sin(e), (float)(-std::cos(a) * std::cos(e))}.norm();
  float sq = (float)clampd(std::max((float)squall, wx.gloom), 0, 1);   // the squall line itself, then the gloom under the storm cloud and in the rain
  cloudCover = (float)clampd(std::max(0.28, k.cloud) + sq * 0.6, 0, 1);
  auto mixc = [](Vec3 c, Vec3 g, float f) { return c * (1 - f) + g * f; };
  Vec3 grey{0.32f, 0.34f, 0.37f};
  fogColor = mixc({k.fog.r, k.fog.g, k.fog.b}, grey, sq * 0.7f);
  skyTop = mixc({k.skyTop.r, k.skyTop.g, k.skyTop.b}, grey * 0.8f, sq * 0.8f);
  skyHor = mixc({k.skyHorizon.r, k.skyHorizon.g, k.skyHorizon.b}, grey, sq * 0.8f);
  sunCol = {k.sun.r, k.sun.g, k.sun.b};
  lightSun = (float)(k.sunIntensity * (1 - 0.8 * sq));
  lightAmb = (float)std::max(0.06, k.ambient * (1 - 0.45 * sq)) + wx.flash * 0.3f;   // lightning lights the scene for an instant
  fogDensity = (float)(5.5e-5 * (1 + 3 * sq) * (k.night ? 1.4 : 1.0) + 7.5e-4 * wx.rainCam);   // heavy rain: about 2 km visibility
  night = k.night;
  // thick fog / haze (visibility), set by the weather; 0 = none
  fog2Density = (float)std::max(0.0, k.fogDensity); fog2Color = {k.fogColor.r * (float)std::max(0.08, k.ambient), k.fogColor.g * (float)std::max(0.08, k.ambient), k.fogColor.b * (float)std::max(0.09, k.ambient)};
}
void World::setLakeColors(const std::string& lake) {
  bool finger = lake.find("Cayuga") != std::string::npos || lake.find("Seneca") != std::string::npos || lake.find("Keuka") != std::string::npos || lake.find("Canandaigua") != std::string::npos || lake.find("Skaneateles") != std::string::npos || lake.find("Owasco") != std::string::npos;
  deep = hexColor(finger ? 0x123f48 : 0x0d3550); shallow = hexColor(finger ? 0x3a7f6e : 0x2f7f86);
}

// ---------------- terrain ----------------
Vec3 World::terrainColor(double h, double sd, double x, double z, double slope, bool structure) {
  bool autumn = season == "autumn";
  Vec3 sand = hexColor(0xc8b68a), grass = hexColor(autumn ? 0x7d8a4a : 0x6f8f45), field = hexColor(autumn ? 0xb09a5a : 0xa0a35a), forest = hexColor(autumn ? 0x8a4a22 : 0x355e2b), forest2 = hexColor(autumn ? 0x9a6a25 : 0x47702f), rock = hexColor(0x7d7568), bottom = hexColor(0x6c705a);
  auto mix = [](Vec3 a, Vec3 b, float t) { return a + (b - a) * t; };
  double fn = Geo::fbm(x / 2500, z / 2500), fn2 = Geo::vnoise(x / 400, z / 400);
  if (sd > 0 && h > 0.3) sd = -30;   // charted land the coarse coastline puts in the water: it is land
  if (sd > 0) { float t = (float)(1 - std::exp(std::min(0.0, h) / 2.2)); return mix(bottom, deep, t); }   // the bottom fades out within a few metres of depth
  if (structure) { double v = Geo::vnoise(x / 6, z / 6); return hexColor(0x8d8a84) * (float)(0.8 + 0.3 * v); }   // rubble-mound / concrete breakwater
  double dist = -sd;
  if (sd > -1.5 && sd <= -0.5 && h >= 0.55) dist = 60;   // charted land beyond the coarse coastline carries sd = -1: its real distance from the water is unknown
  if (int lu = Scenery::landuse(x, z)) {   // mapped land use decides the ground
    Vec3 c;
    switch (lu) {
      case Scenery::L_FOREST: c = mix(forest, forest2, (float)fn2); break;
      case Scenery::L_PARK: c = grass * 1.06f; break;
      case Scenery::L_RESIDENTIAL: c = mix(grass, field, 0.3f) * 0.97f; break;
      case Scenery::L_INDUSTRIAL: c = hexColor(0x8f8b82) * (float)(0.9 + 0.2 * fn2); break;
      case Scenery::L_BEACH: c = sand; break;
      case Scenery::L_WETLAND: c = hexColor(autumn ? 0x8a8448 : 0x6c7a44); break;
      case Scenery::L_FARM: c = fn2 > 0.5 ? field : hexColor(autumn ? 0xa39552 : 0x8fa052); break;
      case Scenery::L_GOLF: c = hexColor(0x5e9a48); break;
      case Scenery::L_SCRUB: c = mix(grass, forest, 0.45f); break;
      default: c = rock; break;
    }
    if (dist < 7 && lu != Scenery::L_WETLAND && lu != Scenery::L_BEACH) c = mix(c, hexColor(0x9a958a), 0.7f);   // stony edge
    if (slope > 0.45) c = mix(c, rock, (float)std::min(1.0, (slope - 0.45) * 2));
    return c;
  }
  if (Scenery::covers(x, z)) {   // mapped venue, no land use drawn here: grass and rough ground, beaches only where they are mapped
    float fa = (float)clampd((fn - 0.42) * 2.8, 0, 1);
    Vec3 c = mix(fn2 > 0.55 ? mix(grass, field, 0.45f) : grass, forest2, fa * 0.8f);
    if (dist < 7) c = mix(c, hexColor(0x9a958a), 0.7f);
    if (slope > 0.45) c = mix(c, rock, (float)std::min(1.0, (slope - 0.45) * 2));
    return c;
  }
  if (h < 1.6 && dist < 24) return sand;   // a narrow strand; mapped beaches come from the land-use data
  float fa = (float)clampd((fn - 0.42) * 4, 0, 1) * (dist > 25 ? 1 : 0);
  Vec3 c = mix(fn2 > 0.5 ? field : grass, fn2 > 0.7 ? forest2 : forest, fa);
  if (slope > 0.45) c = mix(c, rock, (float)std::min(1.0, (slope - 0.45) * 2));
  return c;
}
// Breakwaters, piers and jetties: thin charted land on the ENC raster becomes a narrow rubble-mound wall
// (about 16 m at the base, 7 m on top, 2.6 m above the water) joining neighbouring cells.
static void moundSegment(Geom& g, Vec3 a, Vec3 b, float baseW, float topW, float top, float bot, uint32_t seed) {
  Vec3 d = b - a; d.y = 0; float L = d.length(); if (L < 1e-3f) { d = {1, 0, 0}; L = 0; } else d = d * (1.0f / L);
  Vec3 sd{-d.z, 0, d.x};
  auto rockCol = [&](float f) { float v = 0.85f + 0.15f * f; return Vec3{0.80f * v, 0.78f * v, 0.73f * v}; };   // light limestone / concrete armour
  float ext = 4.0f;   // overlap with the next segment so joints close
  Vec3 A = a - d * ext, B = b + d * ext;
  Vec3 pts[8] = {A - sd * baseW * 0.5f, A - sd * topW * 0.5f, A + sd * topW * 0.5f, A + sd * baseW * 0.5f,
                 B - sd * baseW * 0.5f, B - sd * topW * 0.5f, B + sd * topW * 0.5f, B + sd * baseW * 0.5f};
  float ys[4] = {bot, top, top, bot};
  float f = ((seed * 2654435761u) >> 8 & 255) / 255.0f;
  for (int k = 0; k < 3; k++) {   // left slope, top, right slope
    Vec3 p0 = pts[k], p1 = pts[k + 1], p2 = pts[k + 5], p3 = pts[k + 4];
    p0.y = ys[k]; p1.y = ys[k + 1]; p2.y = ys[k + 1]; p3.y = ys[k];
    Vec3 n = (p1 - p0).cross(p3 - p0).norm(); if (n.y < 0) n = n * -1.0f;
    Vec3 c = k == 1 ? rockCol(0.6f + 0.4f * f) * 1.08f : rockCol(f);
    uint32_t i0 = g.vert(p0, n, c), i1 = g.vert(p1, n, c), i2 = g.vert(p2, n, c), i3 = g.vert(p3, n, c);
    g.tri(i0, i1, i2); g.tri(i0, i2, i3); g.tri(i0, i2, i1); g.tri(i0, i3, i2);   // two-sided
  }
}
void World::addBreakwaters(Geom& g, double x0, double z0, double size) {
  double r = Depth::encRes(); if (r <= 0) return;
  double cx0 = std::floor(x0 / r) * r + r / 2, cz0 = std::floor(z0 / r) * r + r / 2;
  int nx = (int)(size / r) + 2, nz = nx;
  std::vector<char> thin((size_t)nx * nz, 0); bool any = false;
  for (int j = 0; j < nz; j++) for (int i = 0; i < nx; i++) {
    double x = cx0 + i * r, z = cz0 + j * r;
    if (x < x0 - r || z < z0 - r || x > x0 + size + r || z > z0 + size + r) continue;
    if (Geo::signedDist(x, z).sd < -2) continue;   // the coastline already has it (mainland)
    if (Depth::thinLand(x, z)) {
      bool osm = Geo::structureAt(x, z); for (int k = 0; k < 8 && !osm; k++) osm = Geo::structureAt(x + std::cos(k * PI / 4) * 30, z + std::sin(k * PI / 4) * 30);
      if (!osm) { thin[(size_t)j * nx + i] = 1; any = true; }   // OpenStreetMap draws the mapped ones exactly
    }
  }
  if (!any) return;
  auto T = [&](int i, int j) { return i >= 0 && j >= 0 && i < nx && j < nz && thin[(size_t)j * nx + i]; };
  for (int j = 0; j < nz; j++) for (int i = 0; i < nx; i++) {
    if (!T(i, j)) continue;
    double x = cx0 + i * r, z = cz0 + j * r;
    if (x < x0 || z < z0 || x >= x0 + size || z >= z0 + size) continue;   // each cell belongs to one chunk
    Vec3 a{(float)(x - x0), 0, (float)(z - z0)};
    int links = 0;
    const int N[4][2] = {{1, 0}, {0, 1}, {1, 1}, {-1, 1}};
    for (auto& d : N) if (T(i + d[0], j + d[1])) {
      if (d[0] && d[1] && (T(i + d[0], j) || T(i, j + d[1]))) continue;   // diagonal only where there is no straight link
      Vec3 b{(float)(x - x0 + d[0] * r), 0, (float)(z - z0 + d[1] * r)};
      moundSegment(g, a, b, 16, 7, 2.6f, -2.5f, (uint32_t)(i * 7919 + j * 104729)); links++;
    }
    bool incoming = T(i - 1, j) || T(i, j - 1) || T(i - 1, j - 1) || T(i + 1, j - 1);
    if (!links && !incoming) moundSegment(g, a, a + Vec3{0, 0, 0.01f}, 16, 7, 2.6f, -2.5f, (uint32_t)(i * 31 + j));
  }
}
std::unique_ptr<World::Chunk> World::buildChunk(int level, int ci, int cj) {
  double size = level == 0 ? 2000 : 8000, res = level == 0 ? 20 : 160;   // near terrain at 20 m so harbour walls and shorelines keep their shape
  int n = (int)std::lround(size / res) + 1;
  double x0 = ci * size, z0 = cj * size;
  std::vector<double> H(n * n), SD(n * n); std::vector<char> ST(n * n, 0);
  for (int j = 0; j < n; j++) for (int i = 0; i < n; i++) {
    double x = x0 + i * res, z = z0 + j * res; Elev e;
    if (level == 0) e = Geo::elevation(x, z);
    else { double c = Geo::coarseSD(x, z); if (std::fabs(c) < 2600) e = Geo::elevation(x, z); else { int lk = Geo::lakeAt(x, z); e = {c >= 0 ? -Geo::depthFrom(c, lk) : Geo::landHeight(-c, lk, x, z), c, lk, 0}; } }
    H[j * n + i] = e.h; SD[j * n + i] = e.sd; ST[j * n + i] = e.structure;
  }
  Geom g; g.v.reserve(n * n * 9); g.i.reserve((n - 1) * (n - 1) * 6);
  for (int j = 0; j < n; j++) for (int i = 0; i < n; i++) {
    int k = j * n + i;
    double hx = H[j * n + std::min(n - 1, i + 1)] - H[j * n + std::max(0, i - 1)], hz = H[std::min(n - 1, j + 1) * n + i] - H[std::max(0, j - 1) * n + i];
    double slope = std::hypot(hx, hz) / (2 * res);
    Vec3 nn = Vec3{(float)(-hx / (2 * res)), 1.0f, (float)(-hz / (2 * res))}.norm();
    g.vert({(float)(i * res), (float)(H[k] - (level == 1 ? 0.6 : 0)), (float)(j * res)}, nn, terrainColor(H[k], SD[k], x0 + i * res, z0 + j * res, slope, ST[k]));
  }
  for (int j = 0; j < n - 1; j++) for (int i = 0; i < n - 1; i++) { uint32_t a = j * n + i, b = a + 1, c = a + n, d = c + 1; g.tri(a, c, b); g.tri(b, c, d); }
  if (level == 0) addBreakwaters(g, x0, z0, size);
  auto ch = std::make_unique<Chunk>(); ch->x0 = x0; ch->z0 = z0; ch->level = level; ch->size = size;
  { double lo = 1e9, hi = -1e9; for (double h : H) { lo = std::min(lo, h); hi = std::max(hi, h); } ch->ymin = (float)lo - 6; ch->ymax = (float)hi + 4; }
  ch->mesh.upload(g.v, g.i);
  if (level == 0) {
    // trees & cottages
    uint32_t seed = (uint32_t)((int)std::floor(x0) * 73856093) ^ (uint32_t)((int)std::floor(z0) * 19349663);
    auto rnd = [&]() { seed = seed * 1103515245u + 12345u; return (seed & 0x7fffffff) / 2147483647.0; };
    auto sample = [&](double x, double z, double& h, double& sd) {
      int i = std::min(n - 2, std::max(0, (int)((x - x0) / res))), j = std::min(n - 2, std::max(0, (int)((z - z0) / res)));
      double tx = (x - x0) / res - i, tz = (z - z0) / res - j; int k = j * n + i;
      h = (H[k] * (1 - tx) + H[k + 1] * tx) * (1 - tz) + (H[k + n] * (1 - tx) + H[k + n + 1] * tx) * tz; sd = SD[k];
    };
    bool autumn = season == "autumn";
    const uint32_t TS[] = {0x2f5a27, 0x3b6b2c, 0x295024, 0x4a7a35}, TA[] = {0xb5531d, 0xd08a25, 0x8f2f1c, 0x5a6b2c, 0xc9a02a, 0x2f5a27};
    std::vector<float> hs, rs;
    const uint32_t walls[] = {0xe8e2d4, 0xd9cbb0, 0xb9c4c9, 0xf0ece4, 0xa8432f, 0x6d7f8c}, roofsC[] = {0x4a4a4a, 0x6b3a2a, 0x3d4a52, 0x2f2f2f};
    auto push = [](std::vector<float>& v, const Mat4& m, Vec3 c) { v.insert(v.end(), m.m, m.m + 16); v.push_back(c.x); v.push_back(c.y); v.push_back(c.z); };
    std::vector<float> tv[7];   // 0 conifer, 1 round broadleaf, 2 tall oval, 3 bush/small tree, 4 shore rocks, 5 reeds, 6 cottage docks
    bool mapped = Scenery::loaded() && Scenery::covers(x0 + size / 2, z0 + size / 2), osmHouses = mapped && Scenery::hasBuildings();
    int attempts = quality >= 2 ? 2600 : quality == 1 ? 1500 : 800;
    for (int k = 0; k < attempts; k++) {
      double x = x0 + rnd() * size, z = z0 + rnd() * size, h, sd; sample(x, z, h, sd);
      if ((sd > -18 && !(sd > -1.5 && sd <= -0.5 && h >= 0.9)) || h < 0.9) continue;   // (charted land beyond the coarse coastline carries sd = -1)
      double f = Geo::fbm(x / 2500, z / 2500), p = (f - 0.42) * 3.5, r2 = rnd(); bool bushy = false;
      int lu = mapped ? Scenery::landuse(x, z) : 0;
      if (mapped) {
        if (Scenery::occupied(x, z)) continue;
        switch (lu) {
          case Scenery::L_FOREST: p = 0.92; break; case Scenery::L_PARK: p = 0.13; break; case Scenery::L_RESIDENTIAL: p = 0.11; break; case Scenery::L_GOLF: p = 0.05; break;
          case Scenery::L_SCRUB: p = 0.3; bushy = true; break; case Scenery::L_WETLAND: p = 0.05; bushy = true; break;
          case Scenery::L_INDUSTRIAL: case Scenery::L_BEACH: case Scenery::L_FARM: case Scenery::L_ROCK: p = 0; break;
          default: p *= 0.7; break;
        }
      }
      if (rnd() < p) {
        // species: conifers more on high/steep ground and in the noise's "dark" patches; sizes 8-25 m
        double sp = Geo::vnoise(x / 700 + 13, z / 700 + 7); int type = bushy ? 3 : sp < 0.3 ? 0 : sp < 0.72 ? 1 : (r2 < 0.5 ? 2 : 1); if (!bushy && r2 > 0.93) type = 3;
        double s = type == 3 ? 0.6 + rnd() * 0.5 : 0.62 + rnd() * rnd() * 1.0;
        Vec3 c = hexColor(autumn && type != 0 ? TA[(int)(r2 * 97) % 6] : TS[(int)(r2 * 97) % 4]) * (float)(0.85 + r2 * 0.3); if (type == 0) c = c * 0.82f;
        Mat4 m = Mat4::translate((float)x, (float)(h - 0.3), (float)z) * Mat4::rotY((float)(r2 * 6.28)) * Mat4::scale((float)(s * (0.85 + 0.3 * rnd())), (float)s, (float)(s * (0.85 + 0.3 * rnd())));
        push(tv[type], m, c);
      } else if (!osmHouses && rnd() < 0.02 && -sd < 600) {
        double a = rnd() * PI;
        Mat4 m = Mat4::translate((float)x, (float)(h - 0.5), (float)z) * Mat4::rotY((float)a);
        push(hs, m, hexColor(walls[(int)(r2 * 60) % 6])); push(rs, m, hexColor(roofsC[(int)(r2 * 40) % 4]));
      }
    }
    // the water's edge: rocks on steep or stony shores, reeds in marsh and quiet shallows, cottage docks on the small lakes
    {
      int lk = Geo::lakeAt(x0 + size / 2, z0 + size / 2); std::string ln = lk >= 0 && lk < (int)Geo::lakes.size() ? Geo::lakes[lk].name : "";
      bool small = !Geo::worldRegion() && !ln.empty() && ln.find("Ontario") == std::string::npos && ln.find("Erie") == std::string::npos && ln.find("Huron") == std::string::npos && ln.find("Michigan") == std::string::npos && ln.find("Niagara") == std::string::npos;
      int stepc = quality >= 1 ? 1 : 2;
      for (int j = 1; j < n - 1; j += stepc) for (int i = 1; i < n - 1; i += stepc) {
        int k = j * n + i; if (SD[k] > 0 || ST[k]) continue;
        double gx = SD[k + 1] - SD[k - 1], gz = SD[k + n] - SD[k - n]; bool edge = SD[k + 1] > 0 || SD[k - 1] > 0 || SD[k + n] > 0 || SD[k - n] > 0; if (!edge) continue;
        double gl = std::hypot(gx, gz); if (gl < 1e-6) continue; V2 out{gx / gl, gz / gl};   // toward the water
        double x = x0 + i * res, z = z0 + j * res; V2 sh = V2{x, z} + out * std::min(res, std::max(0.0, -SD[k]));   // about the waterline
        double hh = Geo::vnoise(x * 0.37 + 5, z * 0.37 + 9), h2 = Geo::vnoise(x * 0.11 + 31, z * 0.11 + 3);
        double slope = std::hypot(H[k + 1] - H[k - 1], H[k + n] - H[k - n]) / (2 * res);
        int lu = mapped ? Scenery::landuse(x, z) : 0;
        bool marsh = lu == Scenery::L_WETLAND || (small && slope < 0.05 && h2 > 0.72 && lu == 0);
        if (marsh) {
          for (int q = 0; q < 5; q++) { V2 w = sh + out * (1 + rnd() * 9) + V2{-out.z, out.x} * ((rnd() - 0.5) * res); double s = 0.7 + rnd() * 0.8;
            push(tv[5], Mat4::translate((float)w.x, -0.25f, (float)w.z) * Mat4::scale((float)s, (float)s, (float)s), hexColor(autumn ? 0xa89a52 : 0x6f8a3c) * (float)(0.8 + 0.4 * rnd())); }
        } else if (slope > 0.22 || hh > 0.62 || lu == Scenery::L_INDUSTRIAL) {
          int nr = slope > 0.22 ? 4 : 2;
          for (int q = 0; q < nr; q++) { V2 w = sh + out * (rnd() * 3 - 1.2) + V2{-out.z, out.x} * ((rnd() - 0.5) * res); double s = 0.45 + rnd() * rnd() * 1.6;
            push(tv[4], Mat4::translate((float)w.x, (float)(0.05 * s), (float)w.z) * Mat4::rotY((float)(rnd() * 6.28)) * Mat4::scale((float)(s * 1.3), (float)(s * 0.7), (float)s), hexColor(0x8a857c) * (float)(0.7 + 0.5 * rnd())); }
        }
        if (small && !marsh && slope < 0.6 && hh < 0.3 && (lu == 0 || lu == Scenery::L_RESIDENTIAL) && Geo::depthAt(sh.x + out.x * 9, sh.z + out.z * 9).depth > 0.5 && !Geo::structureAt(sh.x + out.x * 5, sh.z + out.z * 5)) {
          float ang = (float)std::atan2(out.x, -out.z);   // the dock runs out from the bank (prototype along -z)
          push(tv[6], Mat4::translate((float)sh.x, 0, (float)sh.z) * Mat4::rotY(-ang), Vec3{1, 1, 1});
        }
      }
    }
    // instanced prototypes (colour = prototype x instance): trees with trunks, rocks, reeds, docks
    static const Vec3 TRUNK{1.75f, 0.72f, 0.95f};
    static Geom gT[7] = {
      [] { Geom g = cylinder(0.22f, 0.3f, 4, 5, TRUNK, {0, 2, 0}); g.append(cylinder(0.0f, 3.6f, 9, 7, {0.92f, 0.92f, 0.92f}, {0, 7.5f, 0})); g.append(cylinder(0.0f, 2.6f, 7, 7, {1, 1, 1}, {0, 12.5f, 0})); return g; }(),
      [] { Geom g = cylinder(0.28f, 0.4f, 5, 5, TRUNK, {0, 2.5f, 0}); Geom c = sphere(5.2f, 7, 5, {1, 1, 1}); c.transform(Mat4::translate(0, 8.6f, 0) * Mat4::scale(1, 0.82f, 1)); g.append(c);
           Geom c2 = sphere(3.2f, 6, 4, {0.9f, 0.9f, 0.9f}); c2.transform(Mat4::translate(2.4f, 6.6f, 1.2f)); g.append(c2); return g; }(),
      [] { Geom g = cylinder(0.26f, 0.36f, 6, 5, TRUNK, {0, 3, 0}); Geom c = sphere(3.6f, 7, 5, {1, 1, 1}); c.transform(Mat4::translate(0, 11.5f, 0) * Mat4::scale(1, 1.9f, 1)); g.append(c); return g; }(),
      [] { Geom g = cylinder(0.12f, 0.16f, 1.6f, 4, TRUNK, {0, 0.8f, 0}); Geom c = sphere(2.6f, 6, 4, {1, 1, 1}); c.transform(Mat4::translate(0, 3.2f, 0) * Mat4::scale(1, 0.85f, 1)); g.append(c); return g; }(),
      [] { Geom g = sphere(1.0f, 6, 4, {1, 1, 1}); return g; }(),
      [] { Geom g; for (int q = 0; q < 7; q++) { float a = q * 0.9f, r = 0.25f + 0.12f * q; Geom c = cylinder(0.0f, 0.07f, 2.0f + 0.25f * (q % 3), 3, {1, 1, 1}, {std::cos(a) * r, 1.0f, std::sin(a) * r}); g.append(c); } return g; }(),
      [] { Vec3 wood{0.60f, 0.50f, 0.38f}, dark{0.3f, 0.27f, 0.24f}; Geom g = box({1.7f, 0.18f, 11}, wood, {0, 0.55f, -5.0f});
           for (float z : {-1.5f, -5.5f, -10.0f}) for (float x : {-0.8f, 0.8f}) g.append(cylinder(0.09f, 0.09f, 2.4f, 5, dark, {x, -0.3f, z}));
           g.append(box({2.6f, 0.18f, 3.2f}, wood, {2.1f, 0.55f, -9.0f})); return g; }()};
    if (std::getenv("LFX_HDBG")) fprintf(stderr, "chunk props: trees %zu %zu %zu %zu rocks %zu reeds %zu docks %zu\n", tv[0].size() / 19, tv[1].size() / 19, tv[2].size() / 19, tv[3].size() / 19, tv[4].size() / 19, tv[5].size() / 19, tv[6].size() / 19);
    for (int q = 0; q < 7; q++) if (!tv[q].empty()) { ch->trees[q].upload(gT[q].v, gT[q].i); ch->trees[q].setInstances(tv[q]); }
    // far-away versions of the four tree shapes: a 5-sided cone or a 5x3 blob (10-25 triangles instead of 60-150)
    static Geom gL[4] = {
      [] { Geom g = cylinder(0.0f, 3.5f, 13.5f, 5, {0.95f, 0.95f, 0.95f}, {0, 8.2f, 0}); return g; }(),
      [] { Geom c = sphere(5.6f, 5, 3, {0.97f, 0.97f, 0.97f}); c.transform(Mat4::translate(0.6f, 8.0f, 0.3f) * Mat4::scale(1.08f, 0.85f, 1.0f)); return c; }(),
      [] { Geom c = sphere(3.7f, 5, 3, {1, 1, 1}); c.transform(Mat4::translate(0, 11.0f, 0) * Mat4::scale(1, 2.0f, 1)); return c; }(),
      [] { Geom c = sphere(2.6f, 5, 3, {1, 1, 1}); c.transform(Mat4::translate(0, 2.9f, 0) * Mat4::scale(1, 0.95f, 1)); return c; }()};
    for (int q = 0; q < 4; q++) if (!tv[q].empty()) { ch->treesLod[q].upload(gL[q].v, gL[q].i); ch->treesLod[q].shareInstances(ch->trees[q]); }
    static Geom gHouse = box({9, 6, 12}, {1, 1, 1}, {0, 3, 0});
    static Geom gRoof = [] { Geom g = cylinder(0.0f, 8.5f, 4, 4, {1, 1, 1}, {0, 8, 0}); g.transform(Mat4::rotY(0.785f) * Mat4::scale(1, 1, 1.35f)); return g; }();
    if (!hs.empty()) { ch->houses.upload(gHouse.v, gHouse.i); ch->houses.setInstances(hs); ch->roofs.upload(gRoof.v, gRoof.i); ch->roofs.setInstances(rs); }
  }
  return ch;
}
void World::buildFar() {
  auto G = Geo::grid(); int step = 2; int nx = G.NX / step, nz = G.NZ / step;
  Geom g;
  for (int j = 0; j < nz; j++) for (int i = 0; i < nx; i++) {
    double x = G.X0 + i * step * G.CELL, z = G.Z0 + j * step * G.CELL;
    double h = Geo::coarseElevation(x, z), sd = Geo::coarseSD(x, z);
    g.vert({(float)x, (float)(h - 3), (float)z}, {0, 1, 0}, terrainColor(h, sd, x, z, 0));
  }
  for (int j = 0; j < nz - 1; j++) for (int i = 0; i < nx - 1; i++) { uint32_t a = j * nx + i, b = a + 1, c = a + nx, d = c + 1; g.tri(a, c, b); g.tri(b, c, d); }
  g.computeNormals();
  farMesh.free(); farMesh.upload(g.v, g.i); farBuilt = true;
}
void World::initTerrain(const std::string& s) {
  season = s;
  for (auto& c : chunks) { c.second->freeAll(); }
  chunks.clear();
  for (auto& h : hole) { h[0] = h[1] = 1e9f; h[2] = h[3] = -1e9f; }
  buildFar();
}
void World::updateTerrain(double cx, double cz, double budgetMs, bool force) {
  struct W { int level, i, j; double d; };
  std::vector<W> want; int ci[2], cj[2], R[2] = {2, 3}; double size[2] = {2000, 8000};
  for (int l = 0; l < 2; l++) {
    ci[l] = (int)std::floor(cx / size[l]); cj[l] = (int)std::floor(cz / size[l]);
    for (int j = cj[l] - R[l]; j <= cj[l] + R[l]; j++) for (int i = ci[l] - R[l]; i <= ci[l] + R[l]; i++) want.push_back({l, i, j, (double)((i - ci[l]) * (i - ci[l]) + (j - cj[l]) * (j - cj[l]))});
  }
  auto key = [](int l, int i, int j) { char b[48]; std::snprintf(b, 48, "%d:%d:%d", l, i, j); return std::string(b); };
  std::map<std::string, bool> wantSet; for (auto& w : want) wantSet[key(w.level, w.i, w.j)] = true;
  for (auto it = chunks.begin(); it != chunks.end();) {
    if (!wantSet.count(it->first)) { it->second->freeAll(); it = chunks.erase(it); }
    else ++it;
  }
  std::sort(want.begin(), want.end(), [](const W& a, const W& b) { return a.level != b.level ? a.level < b.level : a.d < b.d; });
  auto t0 = std::chrono::steady_clock::now();
  for (auto& w : want) {
    std::string k = key(w.level, w.i, w.j); if (chunks.count(k)) continue;
    if (!force && std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count() > budgetMs) break;
    auto tb = std::chrono::steady_clock::now();
    chunks[k] = buildChunk(w.level, w.i, w.j);
    if (std::getenv("LFX_HDBG")) fprintf(stderr, "chunk L%d %.1f ms\n", w.level, std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - tb).count());
  }
  for (int l = 0; l < 2; l++) {
    bool all = true;
    for (int j = cj[l] - R[l]; j <= cj[l] + R[l] && all; j++) for (int i = ci[l] - R[l]; i <= ci[l] + R[l]; i++) if (!chunks.count(key(l, i, j))) { all = false; break; }
    if (all) { float* h = hole[l + 1]; h[0] = (float)((ci[l] - R[l]) * size[l]); h[1] = (float)((cj[l] - R[l]) * size[l]); h[2] = (float)((ci[l] + R[l] + 1) * size[l]); h[3] = (float)((cj[l] + R[l] + 1) * size[l]); }
  }
}

// ---------------- landmarks ----------------
static Geom spar(Vec3 a, Vec3 c, float r, Vec3 col);
// Moored keelboats (static hull, deck and standing rig + boom), a few classes built once.
static std::vector<Geom> mooredLodGeoms;   // the same boats as ~60 triangles each (hull blob, deck, mast), for anything not close by
static const std::vector<Geom>& mooredBoats() {
  static std::vector<Geom> moored;
  if (moored.empty()) {
    const char* cls[] = {"j24", "j30", "j35", "j105", "tartan10", "j22", "shark24", "j109"};
    const uint32_t hcol[] = {0xffffff, 0xf0eee8, 0x1d3b64, 0xf4f1e8, 0xffffff, 0x8a1c1c, 0xffffff, 0x2a4a3a};
    for (int c = 0; c < 8; c++) {
      const BoatSpec& S = boatSpec(cls[c]); BoatFrame F; Geom hull; buildBoatGeometry(S, boatLook(S), hcol[c], hull, F);
      Geom bm = buildBoom(S, boatLook(S), F); bm.transform(Mat4::translate(0, (float)F.boomH, (float)F.mastZ)); hull.append(bm);
      if (F.tillers == 1) hull.append(sparBetween(F.tillerPivot, F.tillerTip, (float)F.tillerR, F.tillerCol));   // the sailing boats' tillers are drawn with their crews; moored boats get a fixed one
      moored.push_back(std::move(hull));
      Geom lo = sphere(1.0f, 7, 3, hexColor(hcol[c])); lo.transform(Mat4::translate(0, (float)(S.freeboard * 0.25), (float)(-S.loa * 0.02)) * Mat4::scale((float)(S.beam * 0.52), (float)(S.freeboard * 0.8), (float)(S.loa * 0.5)));
      lo.append(box({(float)(S.beam * 0.62), 0.5f, (float)(S.loa * 0.5)}, {0.93f, 0.93f, 0.9f}, {0, (float)(S.freeboard + 0.1), (float)(S.loa * 0.06)}));
      lo.append(cylinder(0.05f, 0.08f, (float)S.mastHeight, 4, {0.75f, 0.76f, 0.78f}, {0, (float)(S.freeboard + S.mastHeight * 0.5), (float)F.mastZ}));
      lo.append(box({0.12f, 0.22f, (float)std::max(1.0, S.E * 0.95)}, {0.82f, 0.84f, 0.86f}, {0, (float)F.boomH, (float)(F.mastZ + std::max(1.0, S.E * 0.95) * 0.5)}));
      mooredLodGeoms.push_back(std::move(lo));
    }
  }
  return moored;
}
static double geomHalfLen(const Geom& g) { double h = 0; for (size_t q = 2; q < g.v.size(); q += 9) h = std::max(h, (double)std::fabs(g.v[q])); return h; }
static bool inPoly(const std::vector<V2>& P, V2 q) {
  bool in = false; for (size_t i = 0, j = P.size() - 1; i < P.size(); j = i++) if (((P[i].z > q.z) != (P[j].z > q.z)) && (q.x < (P[j].x - P[i].x) * (q.z - P[i].z) / (P[j].z - P[i].z + 1e-12) + P[i].x)) in = !in; return in;
}
// A flat-topped slab (pier deck / quay) along a segment, local to world coordinates.
static void deckSegment(Geom& g, V2 a, V2 b, float w, float top, float bot, Vec3 col) {
  V2 d = b - a; double L = len(d); if (L < 0.2) return; d = d * (1.0 / L); V2 sd{-d.z, d.x};
  float h = (top - bot); Geom bx = box({w, h, (float)L + 0.6f}, col, {0, bot + h / 2, 0});
  float ang = (float)std::atan2(d.x, -d.z); bx.transform(Mat4::translate((float)((a.x + b.x) / 2), 0, (float)((a.z + b.z) / 2)) * Mat4::rotY(-ang)); g.append(bx); (void)sd;
}
// Fill a simple polygon (ear clipping) as a flat slab at height top, with a skirt down to bot.
static void fillPolygon(Geom& g, std::vector<V2> P, float top, float bot, Vec3 col) {
  if (P.size() > 2 && len(P.front() - P.back()) < 0.01) P.pop_back();
  int n = (int)P.size(); if (n < 3 || n > 4000) return;
  double area = 0; for (int i = 0; i < n; i++) { const V2 &a = P[i], &b = P[(i + 1) % n]; area += a.x * b.z - b.x * a.z; }
  if (area < 0) std::reverse(P.begin(), P.end());
  std::vector<int> idx(n); for (int i = 0; i < n; i++) idx[i] = i;
  std::vector<uint32_t> vt(n); for (int i = 0; i < n; i++) vt[i] = g.vert({(float)P[i].x, top, (float)P[i].z}, {0, 1, 0}, col);
  auto cross = [](V2 a, V2 b, V2 c) { return (b.x - a.x) * (c.z - a.z) - (b.z - a.z) * (c.x - a.x); };
  int guard = 0;
  while (idx.size() > 3 && guard++ < 20000) {
    bool cut = false; int m = (int)idx.size();
    for (int k = 0; k < m; k++) {
      int i0 = idx[(k + m - 1) % m], i1 = idx[k], i2 = idx[(k + 1) % m];
      if (cross(P[i0], P[i1], P[i2]) <= 0) continue;
      bool inside = false;
      for (int q = 0; q < m && !inside; q++) { int j = idx[q]; if (j == i0 || j == i1 || j == i2) continue; if (cross(P[i0], P[i1], P[j]) >= 0 && cross(P[i1], P[i2], P[j]) >= 0 && cross(P[i2], P[i0], P[j]) >= 0) inside = true; }
      if (inside) continue;
      g.tri(vt[i0], vt[i1], vt[i2]); g.tri(vt[i0], vt[i2], vt[i1]); idx.erase(idx.begin() + k); cut = true; break;
    }
    if (!cut) break;
  }
  if (idx.size() == 3) { g.tri(vt[idx[0]], vt[idx[1]], vt[idx[2]]); g.tri(vt[idx[0]], vt[idx[2]], vt[idx[1]]); }
  for (int i = 0; i < n; i++) {   // skirt
    V2 a = P[i], b = P[(i + 1) % n]; V2 d = b - a; double L = len(d); if (L < 0.01) continue; Vec3 nn{(float)(d.z / L), 0, (float)(-d.x / L)};
    Vec3 c2 = col * 0.85f;
    uint32_t q0 = g.vert({(float)a.x, top, (float)a.z}, nn, c2), q1 = g.vert({(float)b.x, top, (float)b.z}, nn, c2), q2 = g.vert({(float)b.x, bot, (float)b.z}, nn, c2), q3 = g.vert({(float)a.x, bot, (float)a.z}, nn, c2);
    g.tri(q0, q1, q2); g.tri(q0, q2, q3); g.tri(q0, q2, q1); g.tri(q0, q3, q2);
  }
}
// Breakwaters, groynes, piers (with marina finger docks and moored boats), quays and seawalls from OpenStreetMap.
// Returns how many structures it drew near each port (index = port), so the procedural marina can step aside.
std::vector<int> World::buildHarbours(Geom& g, bool boatsOnly, V2 focus, int boatCap) {
  std::vector<int> nearPort(Geo::ports.size(), 0);
  if (Geo::harbours.empty()) Geo::structureAt(0, 0);   // loads data/harbours.json
  const auto& H = Geo::harbours; if (H.empty()) return nearPort;
  std::vector<V2> portXZ; for (auto& p : Geo::ports) portXZ.push_back({p.x, p.z});
  auto closePort = [&](V2 q, double R) { int best = -1; double bd = R; for (size_t i = 0; i < portXZ.size(); i++) { double d = len(q - portXZ[i]); if (d < bd) { bd = d; best = (int)i; } } return best; };
  // marinas in this region (polygons), for the moored boats
  std::vector<std::vector<V2>> marinas;
  for (size_t i = 0; i < H.size(); i++) if (H[i].type == "marina") { const auto& v = Geo::harbourXZ(i); if (v.size() > 2 && Geo::inRegion(v[0].x, v[0].z) && closePort(v[0], 12000) >= 0) marinas.push_back(v); }
  if (std::getenv("LFX_HDBG")) fprintf(stderr, "harbours: %zu features, %zu marinas in region\n", H.size(), marinas.size());
  const auto& moored = mooredBoats(); int boats = 0; uint32_t rs = 12345; auto rnd = [&]() { rs = rs * 1103515245u + 12345u; return (rs & 0x7fffffff) / 2147483647.0; };
  Vec3 wood = hexColor(0x8c7a62), conc = hexColor(0xa8a49c), dark = hexColor(0x4a4844);
  for (size_t i = 0; i < H.size(); i++) {
    const auto& h = H[i]; if (h.type == "marina") continue;
    const auto& v = Geo::harbourXZ(i); if (v.size() < 2 || !Geo::inRegion(v[0].x, v[0].z)) continue;
    int pi = closePort(v[0], 12000); if (pi < 0) continue;   // only around the venues
    nearPort[pi]++;
    if (boatsOnly && len(v[0] - focus) > 6000) continue;   // moored boats: just around the venue in use
    double w = h.width > 0 ? h.width : 3;
    if (h.area && h.type == "pier" && !boatsOnly) { fillPolygon(g, v, 1.3f, -0.4f, wood); }
    if (h.area && h.type == "pier") continue;   // (moored boats need line piers)
    for (size_t k = 0; k + 1 < v.size(); k++) {
      V2 a = v[k], b = v[k + 1]; double L = len(b - a); if (L < 0.3 || L > 3000) continue;
      if (boatsOnly) { if (h.type != "pier") continue; }
      else if (h.type == "breakwater" || h.type == "groyne") {
        float top = h.type == "breakwater" ? 2.6f : 1.6f, ww = (float)std::max(5.0, w);
        moundSegment(g, {(float)a.x, 0, (float)a.z}, {(float)b.x, 0, (float)b.z}, ww * 1.7f, ww * 0.6f, top, -3.0f, (uint32_t)(i * 31 + k));
      }
      if (h.type == "pier") {
        bool wide = w > 5; float ww = (float)std::max(1.6, w);
        if (!boatsOnly) deckSegment(g, a, b, ww, wide ? 1.6f : 1.0f, wide ? -2.5f : 0.6f, wide ? conc : wood);
        if (!wide && !boatsOnly) {   // piles under fixed wooden piers
          V2 d = (b - a) * (1.0 / L), sd{-d.z, d.x};
          for (double t = 0; t <= L; t += 5) for (int s2 : {-1, 1}) { V2 q = a + d * t + sd * (ww * 0.45 * s2); Geom pl = cylinder(0.14f, 0.14f, 3.2f, 5, dark, {(float)q.x, -0.9f, (float)q.z}); g.append(pl); }
        }
        // moored boats along finger docks inside a marina
        V2 mid = (a + b) * 0.5; bool inMarina = false; for (auto& m : marinas) if (inPoly(m, mid)) { inMarina = true; break; }
        if (boatsOnly && inMarina && boats < boatCap) {
          V2 d = (b - a) * (1.0 / L), sd{-d.z, d.x};
          if (L >= 6 && L <= 22) {   // a finger: one boat alongside, bow toward the main pier (point a)
            if (rnd() < 0.75) {
              const Geom& src = moored[(int)(rnd() * moored.size()) % moored.size()]; double hl = geomHalfLen(src);
              if (hl * 2 < L + 4) {
                int side = rnd() < 0.5 ? -1 : 1; V2 c = a + d * std::max(hl + 1.0, L * 0.5) + sd * (side * (ww * 0.5 + 1.8));
                float ang = (float)std::atan2(-d.x, d.z);   // boat z (aft) along +d
                moorVenue.push_back({(int)(&src - &moored[0]), Mat4::translate((float)c.x, 0, (float)c.z) * Mat4::rotY(-ang)}); boats++;
              }
            }
          } else if (L > 22) {   // a long main pier with no fingers mapped: boats bow-on along it
            for (double t = 6; t < L - 4 && boats < 450; t += 4.6) for (int side : {-1, 1}) {
              if (rnd() > 0.45) continue;
              const Geom& src = moored[(int)(rnd() * moored.size()) % moored.size()]; double hl = geomHalfLen(src);
              V2 c = a + d * t + sd * (side * (ww * 0.5 + hl + 1.2));
              V2 aft = sd * (double)side; float ang = (float)std::atan2(-aft.x, aft.z);
              moorVenue.push_back({(int)(&src - &moored[0]), Mat4::translate((float)c.x, 0, (float)c.z) * Mat4::rotY(-ang)}); boats++;
            }
          }
        }
      } else if (!boatsOnly && h.type != "breakwater" && h.type != "groyne") {   // quay or seawall: a vertical concrete face
        deckSegment(g, a, b, (float)std::max(1.5, std::min(w, 6.0)), 1.9f, -3.5f, conc);
      }
    }
  }
  if (std::getenv("LFX_HDBG")) fprintf(stderr, "harbours: %d moored boats\n", boats);
  return nearPort;
}
void World::buildLandmarks() {
  moorLand.clear();
  Geom g, sky; uint32_t rs = 99; auto rnd = [&]() { rs = (uint32_t)(((uint64_t)rs * 16807) % 2147483647); return rs / 2147483647.0; };
  lanterns.clear();
  auto G = Geo::grid(); double gx0 = G.X0 - 20000, gz0 = G.Z0 - 20000, gx1 = G.X0 + G.CELL * G.NX + 20000, gz1 = G.Z0 + G.CELL * G.NZ + 20000;
  auto inWorld = [&](V2 p) { return p.x > gx0 && p.x < gx1 && p.z > gz0 && p.z < gz1; };
  const uint32_t cols[] = {0x9aa5ae, 0xb9c1c7, 0x6f7f8c, 0xd5d0c5, 0x8d9aa3, 0x44505a};
  auto place = [&](double x, double z, double w, double d, double h, uint32_t col) {
    Elev e = Geo::elevation(x, z); if (e.sd > -15) return false;
    Geom bx = box({(float)w, (float)h, (float)d}, hexColor(col), {0, (float)(h / 2), 0});
    bx.transform(Mat4::translate((float)x, (float)(e.h - 1), (float)z) * Mat4::rotY((float)(rnd() * 0.3)));
    g.append(bx); return true;
  };
  json L;
  try { L = json::parse(readFile(dataPath("landmarks.json"))); } catch (...) { L = json::object(); }
  auto hex = [](const json& j, const char* k, uint32_t def) { if (!j.contains(k)) return def; return (uint32_t)std::stoul(j[k].get<std::string>(), nullptr, 16); };
  for (auto& l : L.value("landmarks", json::array())) {
    std::string type = l.value("type", "light");
    V2 p = Geo::toXZ(l.value("lat", 0.0), l.value("lon", 0.0)); if (!inWorld(p) || !Geo::inRegion(p.x, p.z)) continue;
    double ground = std::max(0.0, Geo::elevation(p.x, p.z).h);
    if (type == "skyline") {
      double R = l.value("r", 1000.0), hmax = l.value("hmax", 60.0); int n = l.value("n", 50);
      for (int i = 0; i < n * 3 && n > 0; i++) {
        double a = rnd() * 2 * PI, r = std::sqrt(rnd()) * R, x = p.x + std::cos(a) * r, z = p.z + std::sin(a) * r;
        double tall = std::pow(1 - r / R, 2.2) * hmax * (0.3 + rnd() * 0.9) + 8;
        size_t v0 = g.v.size(), i0 = g.i.size();
        if (place(x, z, 18 + rnd() * 25, 18 + rnd() * 25, tall, cols[(int)(rnd() * 6) % 6])) {   // generic skylines live in their own mesh: hidden where real buildings are mapped
          n--; uint32_t base = (uint32_t)(sky.v.size() / 9), old0 = (uint32_t)(v0 / 9);
          sky.v.insert(sky.v.end(), g.v.begin() + v0, g.v.end()); for (size_t q = i0; q < g.i.size(); q++) sky.i.push_back(g.i[q] - old0 + base);
          g.v.resize(v0); g.i.resize(i0);
        }
      }
      continue;
    }
    Geom m; double H = l.value("height", 15.0), base = l.value("base", 0.0); if (base > 0) ground = std::max(ground, base);
    if (type == "tower") {  // tall concrete needle with a pod: generic broadcast tower
      m = cylinder(3, 14, (float)(H * 0.62), 6, hexColor(0xc9c5bb), {0, (float)(H * 0.31), 0}); m.append(cylinder(20, 16, 22, 16, hexColor(0xa9a59b), {0, (float)(H * 0.62), 0})); m.append(cylinder(1.2f, 3, (float)(H * 0.38), 6, hexColor(0xe6e2da), {0, (float)(H * 0.81), 0}));
    } else if (type == "fort") {
      m = box({60, 9, 45}, hexColor(0xa79b86), {0, 3, 0}); m.append(box({22, 16, 22}, hexColor(0xbfb3a0), {10, 8, -5}));
    } else if (type == "bridge") {  // suspension bridge: two towers, deck, main cables
      V2 q = Geo::toXZ(l.value("lat2", 0.0), l.value("lon2", 0.0)); double span = l.value("span", 1000.0), deck = l.value("deck", 50.0);
      V2 d = q - p; double Ltot = len(d); V2 u = d * (1.0 / std::max(1.0, Ltot)), mid = p + d * 0.5; V2 t1 = mid - u * (span / 2), t2 = mid + u * (span / 2);
      Vec3 steel = hexColor(0xd8d4c6), rd = hexColor(0x6c7a5a);
      g.append(spar({(float)p.x, (float)deck * 0.4f, (float)p.z}, {(float)t1.x, (float)deck, (float)t1.z}, 6, steel));
      g.append(spar({(float)t1.x, (float)deck, (float)t1.z}, {(float)t2.x, (float)deck, (float)t2.z}, 6, steel));
      g.append(spar({(float)t2.x, (float)deck, (float)t2.z}, {(float)q.x, (float)deck * 0.4f, (float)q.z}, 6, steel));
      for (V2 tw : {t1, t2}) for (int sd = -1; sd <= 1; sd += 2) { V2 o{-u.z * sd * 10, u.x * sd * 10}; g.append(spar({(float)(tw.x + o.x), -2, (float)(tw.z + o.z)}, {(float)(tw.x + o.x), (float)H, (float)(tw.z + o.z)}, 3, rd)); }
      for (int sd = -1; sd <= 1; sd += 2) {  // main cables as a sagging polyline, plus back spans
        V2 o{-u.z * sd * 10, u.x * sd * 10}; Vec3 prev{(float)(t1.x + o.x), (float)H, (float)(t1.z + o.z)};
        for (int k = 1; k <= 16; k++) { double f = k / 16.0; V2 pp = t1 + (t2 - t1) * f + o; double y = deck + 4 + (H - deck - 4) * std::pow(2 * f - 1, 2); Vec3 cur{(float)pp.x, (float)y, (float)pp.z}; g.append(spar(prev, cur, 0.8f, steel)); prev = cur; }
        g.append(spar({(float)(t1.x + o.x), (float)H, (float)(t1.z + o.z)}, {(float)(p.x + o.x + d.x * 0.15), (float)deck * 0.5f, (float)(p.z + o.z + d.z * 0.15)}, 0.8f, steel));
        g.append(spar({(float)(t2.x + o.x), (float)H, (float)(t2.z + o.z)}, {(float)(q.x + o.x - d.x * 0.15), (float)deck * 0.5f, (float)(q.z + o.z - d.z * 0.15)}, 0.8f, steel));
      }
      continue;
    } else if (type == "screwpile") {  // hexagonal cottage lighthouse on iron piles
      Vec3 pile = hexColor(0x2b2b2b);
      for (int k = 0; k < 6; k++) { double a = k * PI / 3; g.append(spar({(float)(p.x + std::cos(a) * 6), -3, (float)(p.z + std::sin(a) * 6)}, {(float)(p.x + std::cos(a) * 5), 6, (float)(p.z + std::sin(a) * 5)}, 0.35f, pile)); }
      m = cylinder(6.2f, 6.2f, 0.6f, 6, hexColor(0x8a8a8a), {0, 6.3f, 0});
      m.append(cylinder(4.8f, 4.8f, 3.4f, 6, hexColor(0xf4f1ea), {0, 8.3f, 0}));
      m.append(cylinder(1.0f, 5.6f, 2.2f, 6, hexColor(0xb3302a), {0, 11.1f, 0}));
      m.append(cylinder(0.9f, 0.9f, 1.4f, 8, hexColor(0xfff6c8), {0, 12.9f, 0}));
      m.append(cylinder(0, 1.2f, 1.0f, 8, hexColor(0x222222), {0, 14.1f, 0}));
      H = 13;
    } else {  // lighthouse tower: tapered tower, band, lantern room, cap
      uint32_t c1 = hex(l, "color", 0xf4f1ea), c2 = hex(l, "band", 0xb3302a); float r0 = (float)std::max(1.4, H * 0.12), r1 = r0 * 0.62f;
      m = cylinder(r1, r0, (float)(H * 0.62), 12, hexColor(c1), {0, (float)(H * 0.31), 0});
      m.append(cylinder(r1 * 0.98f, r1 * 1.0f, (float)(H * 0.2), 12, hexColor(c2), {0, (float)(H * 0.72), 0}));
      m.append(cylinder(r1 * 1.3f, r1 * 1.3f, 0.35f, 12, hexColor(0x30343a), {0, (float)(H * 0.83), 0}));
      m.append(cylinder(r1 * 0.8f, r1 * 0.8f, (float)(H * 0.1), 10, hexColor(0xfff6c8), {0, (float)(H * 0.885), 0}));
      m.append(cylinder(0, r1 * 1.05f, (float)(H * 0.08), 10, hexColor(0x222222), {0, (float)(H * 0.975), 0}));
    }
    m.transform(Mat4::translate((float)p.x, (float)ground, (float)p.z)); g.append(m);
    if (type == "light" || type == "screwpile") {
      double ly = ground + (type == "screwpile" ? 12.9 : H * 0.885);
      lanterns.push_back({p.x, ly, p.z, l.value("flash", 0.0), hexColor(hex(l, "lantern", 0xfff1c8)), rnd() * 10});
    }
  }
  std::vector<int> osmNear = buildHarbours(g, false, V2{0, 0}, 0);
  for (size_t pidx = 0; pidx < Geo::ports.size(); pidx++) {
    const Port& p = Geo::ports[pidx];
    if (!Geo::inRegion(p.lx, p.lz)) continue;
    int placed = Scenery::available((int)pidx) ? 30 : 0;   // real buildings are mapped here: no generic ones
    for (int i = 0; i < 60 && placed < 30; i++) {
      double a = rnd() * 2 * PI, r = 150 + rnd() * 900;
      const uint32_t hc[] = {0xe8e2d4, 0xd9cbb0, 0xb9c4c9, 0xa8432f, 0x6d7f8c};
      if (place(p.x + std::cos(a) * r, p.z + std::sin(a) * r, 8 + rnd() * 10, 10 + rnd() * 14, 5 + rnd() * 9, hc[(int)(rnd() * 5) % 5])) placed++;
    }
    // marina docks: only where OpenStreetMap has no harbour structures mapped near the club
    { int osmClose = 0; for (size_t i = 0; i < Geo::harbours.size(); i++) { if (Geo::harbours[i].type != "pier") continue; const auto& v = Geo::harbourXZ(i); if (!v.empty() && std::hypot(v[0].x - p.x, v[0].z - p.z) < 700) { osmClose++; if (osmClose > 3) break; } } if (osmClose > 3) continue; }
    // the shore next to the club: nearest charted land (incl. waterfront fill and piers) to the launch point
    auto isLand = [](double x, double z) { Elev e = Geo::elevation(x, z); return e.h > 0 || e.structure; };
    V2 s{p.lx, p.lz}; bool found = false;
    { double dx = p.x - p.lx, dz = p.z - p.lz, L = std::max(1.0, std::hypot(dx, dz));
      for (double t = 0; t <= L + 400 && !found; t += 4) { double x = p.lx + dx / L * t, z = p.lz + dz / L * t; if (isLand(x, z)) { s = {x, z}; found = true; } } }
    for (double r = 10; r <= 700 && !found; r += 10) for (int k = 0; k < 48 && !found; k++) { double a = k * PI / 24, x = p.lx + std::cos(a) * r, z = p.lz + std::sin(a) * r; if (isLand(x, z)) { s = {x, z}; found = true; } }
    // outward shore normal: the average direction to open water around the shore point
    V2 nrm{0, 0};
    for (int k = 0; k < 16; k++) { double a = k * PI / 8; V2 u{std::cos(a), std::sin(a)}; int w = 0; for (double d : {30.0, 60.0, 100.0}) w += isLand(s.x + u.x * d, s.z + u.z * d) ? 0 : 1; nrm = nrm + u * (double)w; }
    if (len(nrm) < 1e-6) nrm = V2{p.lx - s.x, p.lz - s.z};
    nrm = nrm * (1.0 / std::max(1e-6, len(nrm)));
    s = s - nrm * 3.0;   // dock heads start at the bank
    if (!Scenery::available((int)pidx)) { // clubhouse just inland of the docks (venues with mapped scenery get theirs from scenery.cpp)
      double ch = std::max(0.0, Geo::elevation(s.x - nrm.x * 30, s.z - nrm.z * 30).h);
      float a = (float)std::atan2(nrm.x, -nrm.z);
      Geom cb = box({28, 7, 14}, hexColor(0xe9e4d8), {0, 3.5f, 0}); cb.append(box({30, 0.6f, 16}, hexColor(0x4d5560), {0, 7.3f, 0}));
      cb.append(box({24, 0.3f, 6}, hexColor(0x9a8468), {0, 1.2f, -10}));   // deck facing the water
      cb.append(cylinder(0.08f, 0.1f, 14, 6, hexColor(0xf0f0f0), {14, 7, -14}));   // flagpole
      cb.transform(Mat4::translate((float)(s.x - nrm.x * 30), (float)ch, (float)(s.z - nrm.z * 30)) * Mat4::rotY(-a)); g.append(cb);
    }
    s = s + nrm * 3.0;
    float ang = (float)std::atan2(nrm.x, -nrm.z);
    Mat4 base = Mat4::translate((float)s.x, 0.6f, (float)s.z) * Mat4::rotY(-ang);
    // three floating docks with real-looking moored keelboats, bows to the dock, sails furled (mast and boom only)
    const std::vector<Geom>& moored = mooredBoats();
    for (int k = 0; k < 3; k++) {
      Geom d = box({2.4f, 0.45f, 60}, hexColor(0x8c7a62), {(float)((k - 1) * 24), 0, -30}); d.transform(base); g.append(d);
      for (int m = 0; m < 6; m++) for (int sg : {-1, 1}) {
        if (rnd() < 0.25) continue;
        const Geom& src = moored[(int)(rnd() * moored.size()) % moored.size()];
        // boat frame: x starboard, z aft; moor bow-in, perpendicular to the dock (along the dock frame's x)
        double half = geomHalfLen(src);
        float off = (float)((k - 1) * 24 + sg * (half + 1.6));
        moorLand.push_back({(int)(&src - &moored[0]), base * Mat4::translate(off, -0.6f, (float)(-8 - m * 8.5)) * Mat4::rotY(sg > 0 ? (float)(-PI / 2) : (float)(PI / 2))});
      }
    }
  }
  landmarks.build(g, 1000); skylineMesh.free(); if (!sky.v.empty()) skylineMesh = upload(sky);
}

// ---------------- boats ----------------
static void paint(Geom& g, Vec3 c) { for (size_t k = 0; k < g.v.size(); k += 9) { g.v[k + 6] = c.x; g.v[k + 7] = c.y; g.v[k + 8] = c.z; } }
static Geom spar(Vec3 a, Vec3 c, float r, Vec3 col) {  // cylinder between two points
  Vec3 d = c - a; float L = d.length(); Geom w = cylinder(r, r, L, 5, col); Vec3 dn = d.norm(); Vec3 up{0, 1, 0}; Vec3 ax = up.cross(dn);
  float ang = std::acos(std::max(-1.0f, std::min(1.0f, up.dot(dn)))); Mat4 rot = Mat4::identity();
  if (ax.length() > 1e-5f) { ax = ax.norm(); float cs = std::cos(ang), sn = std::sin(ang), tt = 1 - cs; rot.m[0] = tt * ax.x * ax.x + cs; rot.m[1] = tt * ax.x * ax.y + sn * ax.z; rot.m[2] = tt * ax.x * ax.z - sn * ax.y; rot.m[4] = tt * ax.x * ax.y - sn * ax.z; rot.m[5] = tt * ax.y * ax.y + cs; rot.m[6] = tt * ax.y * ax.z + sn * ax.x; rot.m[8] = tt * ax.x * ax.z + sn * ax.y; rot.m[9] = tt * ax.y * ax.z - sn * ax.x; rot.m[10] = tt * ax.z * ax.z + cs; }
  else if (dn.y < 0) rot = Mat4::rotX((float)PI);
  Vec3 mid = (a + c) * 0.5f; w.transform(Mat4::translate(mid.x, mid.y, mid.z) * rot); return w;
}

void BoatModel::build(const Boat& b, bool gh) {
  ghost = gh; const BoatSpec& S = *b.spec;
  look = boatLook(S);
  Geom all; buildBoatGeometry(S, look, b.hullColor, all, frame);
  halfBeam = frame.halfBeam; sheer = frame.sheer; mastZ = frame.mastZ; boomH = frame.boomH; mastTop = frame.mastTop;
  hull.upload(all.v, all.i);
  Geom bm = buildBoom(S, look, frame); boom.upload(bm.v, bm.i);
  { Geom p = farCrewFigure(); crew.upload(p.v, p.i); }   // simple figure for distant boats (crew.cpp)
  crewState = CrewState(); crewBuiltT = -1e9;
  sailSeg = 0; sailVerts.clear(); sailIdx.clear();
}

// ---- tiny stroke font for sail numbers (digits and the letters used in nationality codes) ----
static const std::vector<std::vector<float>>& strokeGlyph(char ch) {
  static std::map<char, std::vector<std::vector<float>>> F = {
    {'0', {{0, 0, 2, 0, 2, 4, 0, 4, 0, 0}}}, {'1', {{1, 0, 1, 4}, {0.3f, 3.3f, 1, 4}}}, {'2', {{0, 4, 2, 4, 2, 2, 0, 2, 0, 0, 2, 0}}},
    {'3', {{0, 4, 2, 4, 2, 0, 0, 0}, {0.4f, 2, 2, 2}}}, {'4', {{0, 4, 0, 2, 2, 2}, {2, 4, 2, 0}}}, {'5', {{2, 4, 0, 4, 0, 2, 2, 2, 2, 0, 0, 0}}},
    {'6', {{2, 4, 0, 4, 0, 0, 2, 0, 2, 2, 0, 2}}}, {'7', {{0, 4, 2, 4, 0.8f, 0}}}, {'8', {{0, 0, 2, 0, 2, 4, 0, 4, 0, 0}, {0, 2, 2, 2}}},
    {'9', {{2, 2, 0, 2, 0, 4, 2, 4, 2, 0, 0, 0}}}, {'A', {{0, 0, 1, 4, 2, 0}, {0.5f, 2, 1.5f, 2}}}, {'C', {{2, 4, 0, 4, 0, 0, 2, 0}}},
    {'N', {{0, 0, 0, 4, 2, 0, 2, 4}}}, {'S', {{2, 4, 0, 4, 0, 2, 2, 2, 2, 0, 0, 0}}}, {'U', {{0, 4, 0, 0, 2, 0, 2, 4}}},
    {'G', {{2, 4, 0, 4, 0, 0, 2, 0, 2, 2, 1, 2}}}, {'B', {{0, 0, 0, 4, 1.6f, 4, 1.6f, 2, 0, 2}, {1.6f, 2, 2, 2, 2, 0, 0, 0}}}, {'R', {{0, 0, 0, 4, 2, 4, 2, 2, 0, 2, 2, 0}}},
    {'E', {{2, 4, 0, 4, 0, 0, 2, 0}, {0, 2, 1.5f, 2}}}, {'I', {{1, 0, 1, 4}}}, {'T', {{0, 4, 2, 4}, {1, 4, 1, 0}}}, {'L', {{0, 4, 0, 0, 2, 0}}}};
  static const std::vector<std::vector<float>> none;
  auto it = F.find(ch); return it == F.end() ? none : it->second;
}
// Lay text onto a sail surface f(u,v): strokes become thin dark quads just off the cloth on one side.
static void sailText(Geom& g, const std::string& txt, const std::function<Vec3(double, double)>& f, double u0, double u1, double v0, double v1, double side, bool mirror, Vec3 col) {
  int n = (int)txt.size(); if (!n) return;
  double cw = (u1 - u0) / n, gw = cw * 0.62, gh = v1 - v0, lw = std::min(gw, gh) * 0.09;
  for (int k = 0; k < n; k++) {
    double cu = u0 + cw * (k + 0.5);
    for (auto& st : strokeGlyph(txt[k])) {
      for (size_t i = 0; i + 3 < st.size(); i += 2) {
        double ua = cu + (st[i] - 1) / 2 * gw, va = v0 + st[i + 1] / 4 * gh, ub = cu + (st[i + 2] - 1) / 2 * gw, vb = v0 + st[i + 3] / 4 * gh;
        if (mirror) { ua = u0 + u1 - ua; ub = u0 + u1 - ub; }
        double du = ub - ua, dv = vb - va, l = std::max(1e-6, std::hypot(du, dv)), pu = -dv / l * lw, pv = du / l * lw * 1.6;
        Vec3 p[4] = {f(ua + pu, va + pv), f(ub + pu, vb + pv), f(ub - pu, vb - pv), f(ua - pu, va - pv)};
        Vec3 n = (p[1] - p[0]).cross(p[3] - p[0]).norm() * (float)(0.012 * side);
        uint32_t a = g.vert(p[0] + n, {0, 1, 0}, col), b2 = g.vert(p[1] + n, {0, 1, 0}, col), c = g.vert(p[2] + n, {0, 1, 0}, col), d = g.vert(p[3] + n, {0, 1, 0}, col);
        g.tri(a, b2, c); g.tri(a, c, d);
      }
    }
  }
}
// Boom lift: with the vang slack and the boom eased the end of the boom rises under load (radians, + = up)
static double boomLiftOf(const Boat& b) {
  if (b.spec->rig == "lateen") return 0;
  double eased = clampd((std::fabs(b.boomAngle) - 15) / 45, 0, 1), load = clampd(b.aws / 9, 0, 1.2);
  return (1 - b.vang) * eased * load * 7 * D2R;
}
void BoatModel::shapeSails(const Boat& b, double t) {
  const BoatSpec& S = *b.spec; Geom g;
  // colour of each sail vertex: cloth, panels/stripes, window
  std::function<Vec3(double, double)> tint;
  auto addSail = [&](int nu, int nv, Vec3 col, std::function<Vec3(double, double)> f, std::function<Vec3(double, double)> cf = nullptr) {
    uint32_t base = (uint32_t)(g.v.size() / 9);
    for (int j = 0; j <= nv; j++) for (int i = 0; i <= nu; i++) { double u = (double)i / nu, v = (double)j / nv; g.vert(f(u, v), {0, 1, 0}, cf ? cf(u, v) : col); }
    for (int j = 0; j < nv; j++) for (int i = 0; i < nu; i++) { uint32_t a = base + j * (nu + 1) + i, c = a + nu + 1; g.tri(a, a + 1, c); g.tri(a + 1, c + 1, c); }
  };
  bool cat = S.isCat(), lateen = S.rig == "lateen", sprit = S.rig == "sprit";
  const BoatFrame& F = frame;
  // cloth colours
  Vec3 cloth = hexColor(S.sailColor), clothB = cloth;
  if (look.cloth == "laminate") { cloth = hexColor(0x5a5e63); clothB = hexColor(0x8d8f8c); }
  else if (look.cloth == "dark") { cloth = hexColor(0x26292d); clothB = hexColor(0x3a3d42); }
  else if (look.cloth == "mylar") { cloth = hexColor(0xe7e2cf); clothB = hexColor(0xd2cdb8); }
  if (ghost) cloth = clothB = Vec3{0.75f, 0.9f, 1.0f};
  auto sailFn = [&](bool isMain) {
    const SailSpec& sail = isMain ? S.main : S.jib;
    double alpha = isMain ? b.alphaMain : b.alphaJib, ang = (isMain ? b.boomAngle : b.jibAngle) * D2R, side = ang >= 0 ? 1 : -1;
    // flow: alpha < 0 = flogging (whole sail), 0..4 = luff lifting (a bubble from the luff that grows aft as alpha drops), else drawing
    double limDeg = sail.minAngle + (isMain ? b.mainSheet : b.jibSheet) * (sail.maxAngle - sail.minAngle);
    double over = limDeg - std::fabs(b.awa) * R2D;                         // sheet eased past the point where the sail just luffs
    double flog = std::max(clampd(-alpha / 6, 0, 1), clampd(over / 9, 0, 1)), lift = clampd((5 - alpha) / 5, 0, 1);
    double aws = std::max(1.0, b.aws), flapF = 7 + 2.4 * aws;   // flutter frequency rises with the apparent wind
    bool stayed = S.rig != "cat" && S.rig != "lateen" && S.rig != "sprit", bendy = !stayed || look.backstay;
    // sail controls: draft position (cunningham pulls it forward), lower camber (outhaul / jib lead), mast bend (backstay, or vang on unstayed rigs)
    double draftPos = isMain ? 0.47 - 0.09 * b.cunningham + 0.03 * (1 - b.backstay) : 0.40 - 0.03 * b.cunningham + 0.04 * (b.jibLead - 0.5);
    double camber = (isMain ? 0.085 : 0.105) * (0.55 + 0.45 * b.flat) * (1 - 0.75 * flog);
    double footK = isMain ? 1.2 - 0.5 * b.outhaul : 1.15 - 0.3 * b.jibLead;   // deeper or flatter lower sections
    double bend = isMain && bendy ? clampd(stayed ? b.backstay : 0.65 * b.vang + 0.35 * b.cunningham, 0, 1) : 0;
    double pw = std::log(0.5) / std::log(draftPos);  // sin(pi*u^pw) peaks at the draft position
    double jibHead = F.hound - (cat ? 0.1 : 0.15);
    Vec3 tack = isMain ? Vec3{0, (float)(F.boomH + 0.03), (float)(mastZ + F.mastDepth * 0.5)} : Vec3{0, (float)(F.jibTackY + (S.isDinghy() ? 0.05 : 0.12)), (float)F.jibTackZ};
    Vec3 head = isMain ? Vec3{0, (float)(mastTop - (cat ? 0.05 : 0.12)), (float)(mastZ + F.mastDepth * 0.5)} : Vec3{0, (float)jibHead, (float)(mastZ - F.mastDepth * 0.6)};
    double foot = isMain ? F.boomLen * 0.97 : sail.foot;
    double twistMax = (isMain ? 6 + 14 * b.twist : 5 + 12 * b.jibLead) * D2R;
    if (!isMain) ang -= side * b.barber * 3.5 * D2R;            // barber hauler pulls the clew inboard
    double headW = isMain ? look.mainHead : 0.0, roach = isMain ? look.mainRoach : 0.0, luffLen = (head - tack).length();
    double lift0 = isMain ? boomLiftOf(b) : 0;
    // over-twisted / over-eased: the upper leech flutters; a jib sheeted much harder than the main backwinds the main's luff
    double leechFl = clampd((b.twist - 0.65) / 0.35, 0, 1) * clampd(aws / 6, 0, 1) * (1 - flog);
    double backwind = isMain && S.jib.present ? clampd((b.alphaJib - b.alphaMain - 10) / 10, 0, 1) * (1 - flog) * (1 - lift) : 0;
    return [=](double u, double v) {
      Vec3 lp = tack + (head - tack) * (float)v;
      if (bend > 0) lp.z -= (float)(bend * 0.022 * luffLen * std::sin(PI * v));          // mast bends forward in the middle
      double chord;
      if (!isMain) chord = foot * (1 - v) * (1 - 0.06 * v);
      else if (sprit) chord = foot * (1 - 0.12 * v);
      else chord = foot * ((1 - v) * (1 - 0.06 * v) + headW * std::pow(v, 1.5) + roach * std::sin(PI * std::pow(v, 0.85)) * (1 - 0.35 * v));
      double a = ang + side * twistMax * v * v, dx = std::sin(a), dz = std::cos(a), c = chord * u;
      double vk = 1 + 0.2 * v;
      vk *= 1 + (footK - 1) * (1 - v) * (1 - v);                                          // outhaul / jib lead on the lower sections
      vk *= 1 - 0.35 * bend * v;                                                           // bend flattens the upper main
      vk *= 1 - 0.25 * b.cunningham * v * v;                                               // and so does luff tension up high
      double off = camber * chord * std::sin(PI * std::pow(std::max(u, 1e-6), pw)) * vk;
      // luff bubble: the front of the sail backs (camber reverses) over a region that grows aft as alpha falls
      double reach = 0.05 + 0.55 * lift * lift, inBubble = 1 - std::min(1.0, u / std::max(0.02, reach));
      double bubble = lift * inBubble * inBubble * (1 - flog);
      off *= 1 - 1.6 * bubble;
      if (backwind > 0) off *= 1 - 1.4 * backwind * std::exp(-u * 7) * std::sin(PI * std::min(1.0, v * 1.3 + 0.1));
      double ph = t * flapF;
      double rip = std::sin(ph + u * 9 - v * 4) * 0.5 + std::sin(ph * 1.61 - u * 13 + v * 7) * 0.5;
      off += rip * chord * (0.05 * bubble + 0.1 * flog * std::sin(PI * u) * (0.5 + u));
      off += std::sin(ph * 1.3 + v * 9) * chord * 0.03 * leechFl * std::pow(u, 6) * v;     // leech flutter
      double y = lp.y - (isMain ? 0 : u * 0.02) + (isMain ? c * std::sin(lift0) * (1 - v) * (1 - v) : 0);
      return Vec3{(float)(lp.x + dx * c + dz * off * side), (float)y, (float)(lp.z + dz * c - dx * off * side)};
    };
  };
  // horizontal panels (cross-cut look) or laminate bands, a window low on dinghy mains, coloured stripes (Sunfish, Hobie)
  auto clothCol = [&](bool isMain) {
    return [=](double u, double v) -> Vec3 {
      if (ghost) return cloth;
      if (!look.sailStripes.empty()) {
        int n = (int)look.sailStripes.size(); double k = isMain ? (cat ? u * 6 : (u * 0.6 + v * 0.8) * 4) : u * 4;
        return ((int)std::floor(k) % 2 == 1) ? hexColor(look.sailStripes[((int)std::floor(k) / 2) % n]) : cloth;
      }
      if (isMain && look.window && u > 0.18 && u < 0.42 && v > 0.1 && v < 0.24) return hexColor(0xa9bccb);
      double band = std::fmod(v * (isMain ? 9.0 : 7.0), 1.0);
      if (look.cloth == "laminate" || look.cloth == "dark") return std::fmod(u * 5 + v * 2, 2.0) < 1.0 ? cloth : clothB;
      return band < 0.06 ? cloth * 0.94f : cloth;
    };
  };
  // battens: thin darker strips from the leech inwards
  auto battens = [&](const std::function<Vec3(double, double)>& f, int n, bool full, int sideFlag) {
    Vec3 bc = look.cloth == "dacron" || look.cloth == "mylar" ? cloth * 0.82f : cloth * 1.35f;
    for (int k = 1; k <= n; k++) {
      double v = (double)k / (n + 1) * (1.0 + 0.03 * k) * 0.92; if (v > 0.97) continue;
      double u0 = full ? 0.04 : 0.72 - 0.06 * (k == n), u1 = 0.985;
      Vec3 a = f(u0, v), c = f(u1, v), up = (f(u0, std::min(1.0, v + 0.01)) - a).norm() * 0.03f;
      Vec3 nrm = (c - a).cross(up).norm() * (float)(0.01 * sideFlag);
      uint32_t i0 = g.vert(a - up + nrm, {0, 1, 0}, bc), i1 = g.vert(c - up + nrm, {0, 1, 0}, bc), i2 = g.vert(c + up + nrm, {0, 1, 0}, bc), i3 = g.vert(a + up + nrm, {0, 1, 0}, bc);
      g.tri(i0, i1, i2); g.tri(i0, i2, i3);
    }
  };
  // telltales: short ribbons each side of the sail; windward ones lift when pinching/under-trimmed, leeward ones stall when over-trimmed
  auto telltales = [&](const std::function<Vec3(double, double)>& f, double alpha0, double u, std::initializer_list<double> vs, bool leech, double twistDeg) {
    double len = std::max(0.14, 0.12 * std::sqrt(S.loa / 4)), w = len * 0.13;
    for (double v : vs) {
      double alpha = alpha0 - twistDeg * v * v * 0.6 + 3 * v;   // local angle of attack: the twisted top sees less, the wind gradient gives it a little more
      Vec3 P = f(u, v), T = (f(std::min(1.0, u + 0.03), v) - f(std::max(0.0, u - 0.03), v)).norm(), U = (f(u, std::min(1.0, v + 0.03)) - f(u, std::max(0.0, v - 0.03))).norm();
      Vec3 mid = (f(0, v) + f(1, v)) * 0.5f, Lw = (f(0.45, v) - mid); if (Lw.length() < 1e-4) Lw = T.cross(U); Lw = Lw.norm();
      for (int sgn_ : {1, -1}) {  // +1 leeward, -1 windward
        double k = leech ? clampd((alpha - 18) / 8 + (0.3 - b.twist) * 1.5, 0, 1) : sgn_ < 0 ? clampd((6 - alpha) / 6, 0, 1) : clampd((alpha - 20) / 10, 0, 1);
        double wig = std::sin(t * 26 + v * 11 + sgn_) * (0.15 + 0.6 * k);
        Vec3 dir = (T * (float)(1 - k) + U * (float)((sgn_ < 0 && !leech ? 0.8 : -0.7) * k) + Lw * (float)(wig * sgn_)).norm();
        Vec3 base = P + Lw * (float)(0.012 * sgn_), Wd = U * (float)w, mid2 = base + dir * (float)(len * 0.5), tip = base + (dir + Lw * (float)(0.3 * wig * sgn_)).norm() * (float)len;
        Vec3 col = hexColor(sgn_ > 0 ? 0x1f9d4c : 0xd0262b);
        uint32_t i0 = (uint32_t)(g.v.size() / 9);
        g.vert(base, {0, 1, 0}, col); g.vert(base + Wd, {0, 1, 0}, col); g.vert(mid2, {0, 1, 0}, col); g.vert(mid2 + Wd, {0, 1, 0}, col); g.vert(tip, {0, 1, 0}, col); g.vert(tip + Wd, {0, 1, 0}, col);
        g.tri(i0, i0 + 1, i0 + 2); g.tri(i0 + 1, i0 + 3, i0 + 2); g.tri(i0 + 2, i0 + 3, i0 + 4); g.tri(i0 + 3, i0 + 5, i0 + 4);
      }
    }
  };
  Vec3 sparC = hexColor(look.carbon ? 0x1c1d20 : 0xb9c0c7);
  if (lateen) {
    // Sunfish: triangle between the tack (forward, low), the clew (aft end of the boom) and the peak (top of the yard)
    double ang = b.boomAngle * D2R, side = ang >= 0 ? 1 : -1, alpha = b.alphaMain; bool luff = alpha < 4;
    Vec3 tackP{0, (float)(F.mastBase + 0.45), (float)(mastZ - 1.2)};
    double boomL = 4.2, yardL = 4.6, yardA = 62 * D2R;
    auto lf = [=](double u, double v) {
      double dx = std::sin(ang), dz = std::cos(ang);
      Vec3 clew{(float)(tackP.x + dx * boomL), tackP.y, (float)(tackP.z + dz * boomL)};
      Vec3 peak{(float)(tackP.x + dx * yardL * std::cos(yardA)), (float)(tackP.y + yardL * std::sin(yardA)), (float)(tackP.z + dz * yardL * std::cos(yardA))};
      Vec3 pnt = tackP + (clew - tackP) * (float)(u * (1 - v)) + (peak - tackP) * (float)v;
      double off = (luff ? std::sin(t * 20 + u * 6) * 0.06 : 0.25) * 4 * u * (1 - u) * (1 - v) * side;
      return Vec3{(float)(pnt.x + dz * off), pnt.y, (float)(pnt.z - dx * off)};
    };
    addSail(16, 12, cloth, lf, [&](double u, double v) -> Vec3 {
      if (ghost || look.sailStripes.empty()) return cloth;
      double k = (u * (1 - v) * 1.0 + v * 0.35) * 9; int ki = (int)std::floor(k);
      return (ki % 3 == 1) ? hexColor(look.sailStripes[(ki / 3) % look.sailStripes.size()]) : cloth;
    });
    if (!ghost && !b.sailNo.empty()) { std::string num = b.sailNo; auto sp = num.find(' '); if (sp != std::string::npos) num = num.substr(sp + 1); sailText(g, num, lf, 0.25, 0.7, 0.42, 0.52, 1, false, hexColor(0x1b2a3a)); }
  } else {
    auto mf = sailFn(true);
    addSail(10, 16, cloth, mf, clothCol(true));
    if (!ghost) battens(mf, look.battens, look.fullBattens, 1), battens(mf, look.battens, look.fullBattens, -1);
    if (!ghost && !b.sailNo.empty() && S.main.area > 4) {  // sail number on both sides, starboard side higher (as on real sails)
      std::string num = b.sailNo; auto sp = num.find(' '); if (sp != std::string::npos) num = num.substr(sp + 1);
      double luffLen = mastTop - F.boomH, hgt = clampd(0.055 * luffLen, 0.3, 0.75), dv = hgt / luffLen;
      double uw = std::min(0.75, num.size() * hgt * 0.95 / std::max(0.5, S.main.foot * 0.6));
      Vec3 ink = look.cloth == "dark" || look.cloth == "laminate" ? hexColor(0xe8e8e8) : hexColor(0x1b2a3a);
      sailText(g, num, mf, 0.15, 0.15 + uw, 0.6, 0.6 + dv, 1, false, ink);
      sailText(g, num, mf, 0.15, 0.15 + uw, 0.6 - dv * 1.5, 0.6 - dv * 0.5, -1, true, ink);
    }
    if (S.jib.present) addSail(8, 12, cloth, sailFn(false), clothCol(false));
    if (!ghost) {
      if (S.jib.present) telltales(sailFn(false), b.alphaJib, 0.07, {0.25, 0.5, 0.72}, false, 5 + 12 * b.jibLead);
      else telltales(mf, b.alphaMain, 0.07, {0.3, 0.55}, false, 6 + 14 * b.twist);
      if (S.main.area > 4) telltales(mf, b.alphaMain, 0.985, {0.35, 0.6, 0.82}, true, 6 + 14 * b.twist);
    }
    if (sprit) {  // Optimist sprit: from low on the mast up to the peak of the sail
      Vec3 lo{0, (float)(F.boomH + 0.55), (float)(mastZ + 0.03)}, peak = mf(0.97, 0.98);
      g.append(sparBetween(lo, peak, 0.018f, hexColor(0xb9c0c7), 6));
    }
  }
  if (!ghost) {  // apparent-wind instruments: a masthead wind vane (Windex) and wool tufts on the shrouds
    double awa = b.awa, fs = std::sin(awa), fc = std::cos(awa);   // wind comes from the bow rotated toward +x (starboard) by awa
    Vec3 from{(float)fs, 0, (float)-fc}, flow = from * -1.0f;
    double droop = clampd(1.2 / std::max(0.5, b.aws), 0, 0.9);
    Vec3 blk = hexColor(0x1c1c1c), red = hexColor(0xd0262b);
    {  // Windex: a pointer into the wind with a fin behind, on a short rod above the masthead
      float vl = (float)(S.isDinghy() ? 0.32 : 0.55); Vec3 top{0, (float)(mastTop + 0.05), (float)(mastZ + F.mastDepth * 0.5)};
      g.append(sparBetween(top, top + Vec3{0, vl * 0.5f, 0}, 0.006f, blk, 4));
      Vec3 pivot = top + Vec3{0, vl * 0.5f, 0}, tip = pivot + from * (vl * 0.6f), tail = pivot - from * (vl * 0.45f);
      g.append(sparBetween(tail, tip, 0.006f, blk, 4));
      Vec3 up{0, 1, 0}; uint32_t i0 = g.vert(tail, {0, 1, 0}, red), i1 = g.vert(tail + from * (vl * 0.2f), {0, 1, 0}, red), i2 = g.vert(tail + up * (vl * 0.18f), {0, 1, 0}, red); g.tri(i0, i1, i2);
      for (int sd = -1; sd <= 1; sd += 2) {   // reference tabs (the close-hauled angles)
        double ta = sd * 32 * D2R; Vec3 tdir{(float)std::sin(ta), 0, (float)std::cos(ta)};
        g.append(sparBetween(pivot - Vec3{0, 0.02f, 0}, pivot - Vec3{0, 0.02f, 0} + tdir * (vl * 0.35f), 0.004f, hexColor(0xe8e8e8), 3));
      }
    }
    if (S.rig != "cat" && S.rig != "lateen" && S.rig != "sprit") {   // shroud tufts, about head height above the deck
      double sm = 0.55; for (double s2 = 0.3; s2 < 0.8; s2 += 0.01) if (std::fabs(F.sternZ + (F.bowZ - F.sternZ) * s2 - mastZ) < 0.2) { sm = s2; break; }
      double hb = F.halfBeam(sm) * 0.92, deckY = F.sheer(sm);
      for (int sd = -1; sd <= 1; sd += 2) for (double hh : {1.25, 1.65}) {
        Vec3 a{(float)(sd * hb * (1 - hh / (mastTop - deckY + 1e-3) * 0.8)), (float)(deckY + hh), (float)(mastZ + 0.05)};
        double wig = std::sin(t * (9 + b.aws) + hh * 5 + sd) * 0.25;
        Vec3 dir = (flow + Vec3{(float)(wig * fc), (float)-droop, (float)(wig * fs)}).norm();
        Vec3 m = a + dir * 0.06f, e = a + (dir + Vec3{0, (float)(-droop * 0.4), 0}).norm() * 0.13f;
        g.append(sparBetween(a, m, 0.006f, red, 3)); g.append(sparBetween(m, e, 0.006f, red, 3));
      }
    }
  }
  // retractable sprit: out while the kite is up
  if (look.sprit == "retract" && S.bowsprit > 0) {
    double ext = clampd(b.kiteDeploy * 3, 0, 1);
    Vec3 a{0, (float)(F.bowY + 0.05), (float)(F.bowZ + 0.8)}, e{0, (float)(F.bowY + 0.1), (float)(F.bowZ - S.bowsprit * ext - 0.05)};
    g.append(sparBetween(a, e, 0.04f, sparC, 8));
  }
  if (S.kite.present && b.kiteDeploy > 0.05) {
    double ang = b.kiteAngle * D2R, side = ang >= 0 ? 1 : -1, dep = b.kiteDeploy;
    bool sym = S.kite.type == SailType::Sym;
    Vec3 tack = sym ? Vec3{(float)(-side * std::min(S.J * 0.9, 1.0 + S.J * 0.6) * dep), (float)(F.mastBase + 1.0), (float)(mastZ - S.J * 0.55)}
                    : Vec3{0, (float)(F.kiteTackY), (float)F.kiteTackZ};
    Vec3 head{0, (float)(sym || look.carbon ? mastTop - 0.2 : F.hound + 0.15), (float)mastZ};
    double foot = std::sqrt(S.kite.area) * 1.05, curl = clampd((7 - b.alphaKite) / 7, 0, 1), collapse = b.alphaKite < 0 ? clampd(-b.alphaKite / 8, 0, 1) : 0;
    double kph = t * (5 + 1.2 * std::max(1.0, b.aws));
    Vec3 kc = ghost ? cloth : hexColor(b.kiteColor);
    addSail(10, 12, kc, [=](double u, double v) {
      Vec3 lp = tack + (head - tack) * (float)(v * dep + (1 - dep) * 0.95); lp.z -= (float)(std::sin(PI * v) * foot * 0.35);
      double chord = foot * (1 - v * 0.85) * (0.4 + 0.6 * dep), dx = std::sin(ang), dz = std::cos(ang), c = chord * u;
      double off = 0.28 * (1 - 0.6 * collapse) * chord * 4 * u * (1 - u) * std::sin(PI * std::min(1.0, v * 1.1 + 0.05));
      double reach = 0.1 + 0.5 * curl * curl, inC = 1 - std::min(1.0, u / reach);   // the luff curls in from the edge when eased too far
      off *= 1 - 1.8 * curl * inC * inC;
      off += std::sin(kph + u * 7 + v * 3) * chord * (0.04 * curl * inC + 0.12 * collapse * std::sin(PI * u));
      return Vec3{(float)(lp.x + dx * c + dz * off * side), (float)(lp.y - u * chord * 0.15), (float)(lp.z + dz * c - dx * off * side)};
    }, [=](double u, double v) -> Vec3 { return std::fmod(v * 6, 2.0) < 1.0 || ghost ? kc : kc * 0.85f + Vec3{0.12f, 0.12f, 0.12f}; });
    if (sym) {  // spinnaker pole from the mast to the tack
      Geom pole = sparBetween({0, (float)(F.mastBase + 1.0), (float)mastZ}, tack, 0.025f, hexColor(0xb8bfc6)); g.append(pole);
    }
  }
  if (lateen) {  // the two spars move with the sail
    double ang = b.boomAngle * D2R, dx = std::sin(ang), dz = std::cos(ang), yardA = 62 * D2R;
    Vec3 tackP{0, (float)(F.mastBase + 0.45), (float)(mastZ - 1.2)};
    g.append(sparBetween(tackP, {(float)(tackP.x + dx * 4.6 * std::cos(yardA)), (float)(tackP.y + 4.6 * std::sin(yardA)), (float)(tackP.z + dz * 4.6 * std::cos(yardA))}, 0.03f, hexColor(0xc0c4c8)));
  }
  g.computeNormals();
  int seg = (int)g.i.size();
  if (seg != sailSeg) { sails.free(); sails.upload(g.v, g.i, false, true); sailSeg = seg; }
  else sails.updateVerts(g.v);
}
void BoatModel::draw(const Boat& b, const Camera& cam, double t, const Shader& sh, bool hideHelm, std::function<double(double, double)> wave, bool depthOnly) {
  const BoatSpec& S = *b.spec;
  V2 f = b.fwd(), s = b.stb(); double L = S.loa * 0.4, Bm = S.beam * 0.45;
  double hB = wave(b.x + f.x * L, b.z + f.z * L), hS = wave(b.x - f.x * L, b.z - f.z * L), hP = wave(b.x - s.x * Bm, b.z - s.z * Bm), hR = wave(b.x + s.x * Bm, b.z + s.z * Bm);
  double heavy = clampd(S.mass / 6000, 0, 1);
  double heave = (hB + hS + hP + hR) / 4, pitch = std::atan2(hB - hS, 2 * L) * (0.9 - 0.3 * heavy), wroll = std::atan2(hR - hP, 2 * Bm) * 0.25;
  double sink = S.tc * 0.15 - b.planing * S.tc * 0.4;
  double roll = b.capsized ? -sgn(b.phi) * 1.45 : -(b.phi + wroll);
  Mat4 pose = poseMatrix((float)(b.x - cam.x), (float)(heave - sink - cam.y), (float)(b.z - cam.z), (float)-b.psi, (float)(pitch + b.planing * 0.035 + clampd(b.u, 0, 8) * 0.002), (float)roll);
  float alpha = ghost ? 0.3f : 1.0f;
  glUniform1f(sh.loc("uAlpha"), alpha); glUniform1f(sh.loc("uEmit"), ghost ? 0.6f : 0.0f);
  Vec3 tint = ghost ? Vec3{0.75f, 0.9f, 1.0f} : Vec3{1, 1, 1};
  glUniform3f(sh.loc("uTint"), tint.x, tint.y, tint.z);
  glUniformMatrix4fv(sh.loc("uModel"), 1, GL_FALSE, pose.m); hull.draw();
  bool lateen = S.rig == "lateen";
  Mat4 bm = pose * Mat4::translate(0, (float)(lateen ? frame.mastBase + 0.45 : boomH), (float)(lateen ? mastZ - 1.2 : mastZ + frame.mastDepth * 0.5)) * Mat4::rotY((float)(b.boomAngle * D2R)) * Mat4::rotX((float)-boomLiftOf(b));
  glUniformMatrix4fv(sh.loc("uModel"), 1, GL_FALSE, bm.m); boom.draw();
  if (!depthOnly) shapeSails(b, t);
  glUniform1f(sh.loc("uTrans"), 0.55f); glUniform1f(sh.loc("uGloss"), 0.08f);
  glUniformMatrix4fv(sh.loc("uModel"), 1, GL_FALSE, pose.m); sails.draw();
  glUniform1f(sh.loc("uTrans"), 0); glUniform1f(sh.loc("uGloss"), 0.35f);
  if (!ghost) {
    double dcam = std::hypot(b.x - cam.x, b.z - cam.z);
    if (dcam < 250) {  // articulated crew and the tiller (crew.cpp); simple figures further away
      if (t != crewBuiltT || (!depthOnly && hideHelm != crewBuiltHide)) {   // the shadow pass and the main pass share one build per frame (helm view rebuilds without the helm's body)
        crewBuiltT = t; crewBuiltHide = hideHelm; Geom g; buildCrew(b, frame, look, crewState, t, hideHelm, dcam < 70 ? 0 : 1, g);
        int seg = (int)g.i.size(); crewEmpty = g.v.empty();
        if (!crewEmpty) { if (seg != crewSeg) { crewDyn.free(); crewDyn.upload(g.v, g.i, false, true); crewSeg = seg; } else crewDyn.updateVerts(g.v); }
      }
      if (!crewEmpty) { glUniformMatrix4fv(sh.loc("uModel"), 1, GL_FALSE, pose.m); crewDyn.draw(); }
    } else {
      int side = b.mainSide ? b.mainSide : b.tack(); bool cat = S.isCat();
      for (int i = 0; i < S.crew; i++) {
        double z = std::fabs(S.eyeX) - i * std::min(0.8, S.loa * 0.09); if (S.isDinghy() && S.crew == 1) z = S.loa * 0.08;
        double x = side * ((cat ? S.hullSep : S.beam) / 2 - 0.1), y = (cat ? S.freeboard : sheer(0.4)) - 0.05;
        Mat4 cm = pose * Mat4::translate((float)x, (float)y, (float)z);
        glUniformMatrix4fv(sh.loc("uModel"), 1, GL_FALSE, cm.m); crew.draw();
      }
    }
  }
}

void World::setVenue(int portIdx) {
  Scenery::load(portIdx);
  if (Scenery::version() == sceneryVer) return;
  sceneryVer = Scenery::version(); sceneryMesh.free();
  if (Scenery::loaded()) {
    Geom g; Scenery::Stats st; Scenery::build(g, quality, &st); sceneryOrigin = Scenery::origin();
    if (!g.v.empty()) sceneryMesh.build(g, 500);
    if (std::getenv("LFX_HDBG")) fprintf(stderr, "scenery: %d boxes %d polys, drew %d buildings, %d roads, %d bridges, clubhouse %s, %.0f ms, %zu verts\n", st.boxes, st.polys, st.drawnBuildings, st.roads, st.bridges, st.clubhouseFromMap ? "mapped" : "generated", st.ms, g.v.size() / 9);
  }
  // land use changes the ground colour and the trees: rebuild the near terrain
  for (auto& c : chunks) { c.second->freeAll(); }
  chunks.clear();
}
void World::setupRace(Sim* sim) {
  clearRace();
  if (sim->port) setVenue((int)(sim->port - &Geo::ports[0]));
  { moorVenue.clear(); Geom mg; if (sim->port) buildHarbours(mg, true, V2{sim->port->x, sim->port->z}, quality >= 2 ? 360 : quality == 1 ? 200 : 90); }
  for (auto& b : sim->boats) { auto m = std::make_unique<BoatModel>(); m->build(*b, false); boatModels.push_back(std::move(m)); }
  if (!sim->ghost.empty()) { ghostBoat = new Boat(sim->cfg.boat); ghostBoat->sailNo = ""; ghostModel = std::make_unique<BoatModel>(); ghostModel->build(*ghostBoat, true); }
  fx.clear(); spray.clear(); aidT = -10;
}
// Moored boats: instanced, full detail only close by and in view, a ~60-triangle stand-in out to a few km, nothing beyond.
// (They used to be baked into one mesh at full detail: 3.4 million triangles every frame at a venue with a big marina.)
void World::drawMoored(const Camera& cam) {
  if (moorVenue.empty() && moorLand.empty()) return;
  const auto& full = mooredBoats(); const int NC = (int)full.size();
  if (moorMesh.empty()) { moorMesh.resize(NC * 2); moorLast.resize(NC * 2); for (int c = 0; c < NC; c++) { moorMesh[c] = upload(full[c]); moorMesh[NC + c] = upload(mooredLodGeoms[c]); } }
  double fullD = rq >= 2 ? 260 : rq == 1 ? 170 : 110, maxD = rq >= 2 ? 6000 : rq == 1 ? 4000 : 2000;
  std::vector<std::vector<float>> lists(NC * 2);
  double ox = std::round(cam.x / 2000) * 2000, oz = std::round(cam.z / 2000) * 2000;   // instances are kept relative to a nearby origin for precision
  for (auto* L : {&moorVenue, &moorLand}) for (auto& b : *L) {
    float x = b.m.m[12] - (float)cam.x, y = b.m.m[13] - (float)cam.y, z = b.m.m[14] - (float)cam.z; double d = std::sqrt((double)x * x + (double)z * z);
    if (d > maxD || b.cls < 0 || b.cls >= NC) continue;
    bool close = d < fullD; if (close && !frustum.sphere(x, y + 6, z, 16)) continue;
    auto& v = lists[close ? b.cls : NC + b.cls]; size_t at = v.size(); v.insert(v.end(), b.m.m, b.m.m + 16); v[at + 12] -= (float)ox; v[at + 14] -= (float)oz; v.push_back(1); v.push_back(1); v.push_back(1);
  }
  glUniform3f(inst.loc("uCam"), (float)(cam.x - ox), (float)cam.y, (float)(cam.z - oz));
  for (int k = 0; k < NC * 2; k++) {
    if (lists[k] != moorLast[k]) { if (lists[k].empty()) moorMesh[k].instCount = 0; else moorMesh[k].setInstances(lists[k]); moorLast[k].swap(lists[k]); }
    if (moorMesh[k].inst) moorMesh[k].draw();
  }
  glUniform3f(inst.loc("uCam"), (float)cam.x, (float)cam.y, (float)cam.z);
}
void World::clearRace() { boatModels.clear(); ghostModel.reset(); delete ghostBoat; ghostBoat = nullptr; }

void World::common(const Shader& s, const Camera& cam, double t) {
  s.use();
  Mat4 vp = cam.proj * cam.viewRot;
  glUniformMatrix4fv(s.loc("uVP"), 1, GL_FALSE, vp.m);
  glUniform3f(s.loc("uCam"), (float)cam.x, (float)cam.y, (float)cam.z);
  glUniform3f(s.loc("uSun"), sunDir.x, sunDir.y, sunDir.z);
  glUniform3f(s.loc("uFog"), fogColor.x, fogColor.y, fogColor.z);
  glUniform1f(s.loc("uFogD"), fogDensity);
  glUniform3f(s.loc("uFog2"), fog2Color.x, fog2Color.y, fog2Color.z); glUniform1f(s.loc("uFogD2"), fog2Density);
  glUniform1f(s.loc("uFc"), (float)(1.0 / std::log2(160000.0 + 1.0)));
  glUniform1f(s.loc("uTime"), (float)t);
  glUniform3f(s.loc("uLight"), lightSun, lightAmb, 0);
  glUniform3f(s.loc("uLightCol"), sunCol.x, sunCol.y, sunCol.z);
  GLint ls = s.loc("uShadow");
  if (ls >= 0) {
    glUniform1i(ls, 7); glUniformMatrix4fv(s.loc("uShadowVP"), 1, GL_FALSE, shadowVP.m);
    glUniform1f(s.loc("uShadowOn"), shadowOn ? 1.0f : 0.0f); glUniform1f(s.loc("uShadowRes"), (float)std::max(1, shadowRes));
  }
  glUniform1f(s.loc("uGloss"), 0); glUniform1f(s.loc("uTrans"), 0);
}
// view frustum in camera-relative coordinates (the four side planes; nothing is culled by distance here)
void World::Frustum::set(const Mat4& m) {
  for (int k = 0; k < 4; k++) { int r = k / 2; float sg = k % 2 ? -1.0f : 1.0f; for (int c = 0; c < 4; c++) p[k][c] = m.m[c * 4 + 3] + sg * m.m[c * 4 + r]; }
}
bool World::Frustum::box(float x0, float y0, float z0, float x1, float y1, float z1) const {
  for (auto& q : p) if (q[0] * (q[0] > 0 ? x1 : x0) + q[1] * (q[1] > 0 ? y1 : y0) + q[2] * (q[2] > 0 ? z1 : z0) + q[3] < 0) return false;
  return true;
}
// profiler sections: closes the running CPU/GPU section and opens the next (-1: none)
static int secCpu = -1, secGpu = -1, secTris = 0, secDraws = 0; static double secT0 = 0;
static void perfSec(int cpu, int gpu) {
  double n = Perf::nowMs(); if (secCpu >= 0) Perf::cpuAcc[secCpu] += n - secT0;
  if (secGpu >= 0) { Perf::passTris[secGpu] += Perf::tris - secTris; Perf::passDraws[secGpu] += Perf::draws - secDraws; }
  Perf::gpuEnd(); secCpu = cpu; secGpu = gpu; secT0 = n; secTris = Perf::tris; secDraws = Perf::draws; if (gpu >= 0) Perf::gpuBegin(gpu);
}
void World::syncQuality() {
  rq = std::max(0, std::min(2, quality - (autoDrop >= 3 ? 1 : 0) - (autoDrop >= 5 ? 1 : 0)));
  static const float SC[6] = {1.0f, 0.85f, 0.75f, 0.75f, 0.6f, 0.5f};
  effScale = std::max(0.4f, std::min(1.0f, renderScale * SC[std::max(0, std::min(5, autoDrop))]));
}
// The 3D scene is drawn into an offscreen buffer when it needs anti-aliasing or a reduced render scale, then resolved /
// stretched onto the window; the UI is drawn on top at full resolution.
void World::beginScene(int w, int h) {
  syncQuality(); msActive = false; winW = w; winH = h; vpW = w; vpH = h; defaultFbo = 0;
  int samples = rq >= 2 ? 4 : rq == 1 ? 2 : 0;
  int rw = std::max(16, (int)std::lround(w * effScale)), rh = std::max(16, (int)std::lround(h * effScale));
  Perf::info.w = w; Perf::info.h = h; Perf::info.rw = w; Perf::info.rh = h; Perf::info.msaa = 0; Perf::info.scale = 1; Perf::info.quality = rq; Perf::info.shadowRes = rq >= 1 ? (rq >= 2 ? 2048 : 1024) : 0;
  if ((samples == 0 && rw == w && rh == h) || msFailed || w <= 0 || h <= 0) return;
  if (!msFbo || msW != rw || msH != rh || msSamples != samples) {
    if (!msFbo) { glGenFramebuffers(1, &msFbo); glGenRenderbuffers(1, &msCol); glGenRenderbuffers(1, &msDep); glGenFramebuffers(1, &rsFbo); glGenRenderbuffers(1, &rsCol); }
    glBindRenderbuffer(GL_RENDERBUFFER, msCol); glRenderbufferStorageMultisample(GL_RENDERBUFFER, samples, GL_RGBA8, rw, rh);
    glBindRenderbuffer(GL_RENDERBUFFER, msDep); glRenderbufferStorageMultisample(GL_RENDERBUFFER, samples, GL_DEPTH24_STENCIL8, rw, rh);
    glBindFramebuffer(GL_FRAMEBUFFER, msFbo);
    glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_RENDERBUFFER, msCol);
    glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_STENCIL_ATTACHMENT, GL_RENDERBUFFER, msDep);
    if (glCheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE) { msFailed = true; glBindFramebuffer(GL_FRAMEBUFFER, 0); return; }
    // a multisampled buffer cannot be stretched while it is resolved: resolve into this one first
    glBindRenderbuffer(GL_RENDERBUFFER, rsCol); glRenderbufferStorage(GL_RENDERBUFFER, GL_RGBA8, rw, rh);
    glBindFramebuffer(GL_FRAMEBUFFER, rsFbo); glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_RENDERBUFFER, rsCol);
    msW = rw; msH = rh; msSamples = samples;
  }
  glBindFramebuffer(GL_FRAMEBUFFER, msFbo); defaultFbo = msFbo; msActive = true; vpW = rw; vpH = rh;
  Perf::info.rw = rw; Perf::info.rh = rh; Perf::info.msaa = samples; Perf::info.scale = effScale;
  glViewport(0, 0, rw, rh); glClearColor(0.79f, 0.84f, 0.87f, 1); glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
}
void World::endScene() {
  if (!msActive) return;
  Perf::gpuBegin(Perf::G_POST);
  bool scaled = msW != winW || msH != winH;
  if (scaled && msSamples > 0) {
    glBindFramebuffer(GL_READ_FRAMEBUFFER, msFbo); glBindFramebuffer(GL_DRAW_FRAMEBUFFER, rsFbo);
    glBlitFramebuffer(0, 0, msW, msH, 0, 0, msW, msH, GL_COLOR_BUFFER_BIT, GL_NEAREST);
    glBindFramebuffer(GL_READ_FRAMEBUFFER, rsFbo);
  } else glBindFramebuffer(GL_READ_FRAMEBUFFER, msFbo);
  glBindFramebuffer(GL_DRAW_FRAMEBUFFER, 0);
  glBlitFramebuffer(0, 0, msW, msH, 0, 0, winW, winH, GL_COLOR_BUFFER_BIT, scaled ? GL_LINEAR : GL_NEAREST);
  glBindFramebuffer(GL_FRAMEBUFFER, 0); defaultFbo = 0; msActive = false; vpW = winW; vpH = winH; glViewport(0, 0, winW, winH);
  Perf::gpuEnd();
}
void World::shadowPass(const Camera& cam, Sim* sim, double t) {
  shadowOn = false;
  if (rq < 1 && !shadowTex) return;
  int res = rq >= 2 ? 2048 : 1024;
  if (!shadowTex || shadowRes != res) {
    if (!shadowTex) { glGenTextures(1, &shadowTex); glGenFramebuffers(1, &shadowFbo); }
    glActiveTexture(GL_TEXTURE7); glBindTexture(GL_TEXTURE_2D, shadowTex);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_DEPTH_COMPONENT24, res, res, 0, GL_DEPTH_COMPONENT, GL_FLOAT, nullptr);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR); glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE); glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_COMPARE_MODE, GL_COMPARE_REF_TO_TEXTURE); glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_COMPARE_FUNC, GL_LEQUAL);
    glBindFramebuffer(GL_FRAMEBUFFER, shadowFbo); glFramebufferTexture2D(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_TEXTURE_2D, shadowTex, 0);
    glDrawBuffer(GL_NONE); glReadBuffer(GL_NONE);
    glBindFramebuffer(GL_FRAMEBUFFER, defaultFbo); glActiveTexture(GL_TEXTURE0);
    shadowRes = res;
  }
  glActiveTexture(GL_TEXTURE7); glBindTexture(GL_TEXTURE_2D, shadowTex); glActiveTexture(GL_TEXTURE0);
  if (rq < 1 || !sim || sim->boats.empty() || boatModels.empty() || sunDir.y < 0.06f || lightSun < 0.05f) return;
  // fit the map round the boat nearest the camera's line of sight (normally the player)
  Boat* pb = sim->boats[0].get();
  double R = clampd(pb->spec->mastHeight * 1.7 + pb->spec->loa * 1.2, 22, 110);
  Vec3 c{(float)(pb->x - cam.x), (float)(pb->spec->mastHeight * 0.35 - cam.y), (float)(pb->z - cam.z)};
  Vec3 sd = sunDir.norm(), eye = c + sd * (float)(R * 4), up = std::fabs(sd.y) > 0.97f ? Vec3{0, 0, 1} : Vec3{0, 1, 0};
  Mat4 V = Mat4::lookAt(eye, c, up), P = Mat4::identity();
  float n = (float)(R * 1.0), f = (float)(R * 7.5);
  P.m[0] = (float)(1 / R); P.m[5] = (float)(1 / R); P.m[10] = -2 / (f - n); P.m[14] = -(f + n) / (f - n);
  shadowVP = P * V;
  glBindFramebuffer(GL_FRAMEBUFFER, shadowFbo); glViewport(0, 0, res, res); glClear(GL_DEPTH_BUFFER_BIT);
  depthSh.use(); glUniformMatrix4fv(depthSh.loc("uVP"), 1, GL_FALSE, shadowVP.m);
  glEnable(GL_POLYGON_OFFSET_FILL); glPolygonOffset(1.5f, 3.0f);
  auto wave = [t](double x, double z) { return Env::waveHeight(x, z, t); };
  for (size_t i = 0; i < sim->boats.size() && i < boatModels.size(); i++) {
    Boat& b = *sim->boats[i];
    if (std::hypot(b.x - pb->x, b.z - pb->z) > R * 1.6) continue;
    boatModels[i]->draw(b, cam, t, depthSh, false, wave, true);
  }
  glDisable(GL_POLYGON_OFFSET_FILL);
  glBindFramebuffer(GL_FRAMEBUFFER, defaultFbo); glViewport(0, 0, vpW, vpH);
  shadowOn = true;
}
void World::drawWater(const Camera& cam, double t) {
  common(water, cam, t);
  // the mesh is centred on the camera; wave phases come from Env relative to its reference point, so nothing depends on
  // absolute world coordinates (no float trouble far from the origin, no jumps when the sea state changes)
  glUniform2f(water.loc("uSnap"), (float)cam.x, (float)cam.z); glUniform2f(water.loc("uSnapRel"), (float)(cam.x - Env::waveRefX), (float)(cam.z - Env::waveRefZ));
  float dir[28] = {0}, K[14] = {0}, Ph[14] = {0}, A[14] = {0}, Q[14] = {0};   // 12 wind-sea components + 2 swell
  for (int i = 0; i < 14; i++) { K[i] = 1; dir[i * 2] = 1; }
  for (int i = 0; i < 14 && i < (int)Env::comps.size(); i++) { auto& c = Env::comps[i]; dir[i * 2] = (float)c.dx; dir[i * 2 + 1] = (float)c.dz; K[i] = (float)c.k; Ph[i] = (float)c.ph; A[i] = (float)c.A; Q[i] = (float)c.Q; }
  glUniform2fv(water.loc("wDir"), 14, dir); glUniform1fv(water.loc("wK"), 14, K); glUniform1fv(water.loc("wPh"), 14, Ph); glUniform1fv(water.loc("wA"), 14, A); glUniform1fv(water.loc("wQ"), 14, Q);
  glUniform1f(water.loc("uQual"), (float)rq);
  glUniform1f(water.loc("uCp"), (float)std::sqrt(9.81 * std::max(0.5, Env::waveLp) / (2 * PI)));
  glActiveTexture(GL_TEXTURE5); glBindTexture(GL_TEXTURE_2D, ripTex); glUniform1i(water.loc("uRip"), 5);
  wx.uniforms(water);
  glActiveTexture(GL_TEXTURE0); glBindTexture(GL_TEXTURE_2D, noiseTex); glUniform1i(water.loc("uNoise"), 0);
  glActiveTexture(GL_TEXTURE1); glBindTexture(GL_TEXTURE_2D, sdfTex); glUniform1i(water.loc("uSdf"), 1);
  auto G = Geo::grid(); glUniform4f(water.loc("uSdfInfo"), (float)G.X0, (float)G.Z0, (float)(G.CELL * G.NX), (float)(G.CELL * G.NZ));
  double a = Env::S.twd * D2R, adv = Env::S.tws * 0.85 * t;
  glUniform2f(water.loc("uAdv"), (float)(-std::sin(a) * adv), (float)(std::cos(a) * adv));
  glUniform1f(water.loc("uGustK"), (float)(1.0 / Env::GUST_SCALE)); glUniform1f(water.loc("uPuffK"), (float)(1.0 / Env::PUFF_SCALE)); glUniform1f(water.loc("uPuffW"), (float)Env::puffWeight(t)); glUniform1f(water.loc("uGustShow"), gustShow); glUniform1f(water.loc("uGustiness"), (float)Env::S.gustiness);
  glUniform1f(water.loc("uChop"), (float)std::min(1.0, Env::waveHs / 1.2)); glUniform1f(water.loc("uHs"), (float)std::max(0.05, Env::waveHs)); glUniform1f(water.loc("uWind0"), (float)Env::S.tws); glUniform2f(water.loc("uWDir"), (float)-std::sin(a), (float)std::cos(a));
  glUniform3f(water.loc("uDeep"), deep.x, deep.y, deep.z); glUniform3f(water.loc("uShallow"), shallow.x, shallow.y, shallow.z);
  glUniform1f(water.loc("uCloudW"), cloudCover); glUniform3f(water.loc("uSkyTop"), skyTop.x, skyTop.y, skyTop.z); glUniform3f(water.loc("uSkyHor"), skyHor.x, skyHor.y, skyHor.z);
  {  // refresh the local wind-factor texture around the camera about once a second (or after a big move)
    const int WN = 32; const double WC = 110;
    if (!windTex) { glGenTextures(1, &windTex); glBindTexture(GL_TEXTURE_2D, windTex); glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR); glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR); glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE); glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE); }
    if (std::fabs(t - windTexT) > 1.0 || std::hypot(cam.x - windTexX, cam.z - windTexZ) > 300 || windTexReg != Geo::regionVersion()) {
      windTexT = t; windTexX = std::round(cam.x / WC) * WC; windTexZ = std::round(cam.z / WC) * WC; windTexReg = Geo::regionVersion();
      double pt0 = Perf::nowMs();
      std::vector<float> wf(WN * WN); Env::windFactorGrid(windTexX, windTexZ, WC, WN, wf.data(), t);
      { double d = Perf::nowMs() - pt0; Perf::cpuAcc[Perf::C_WIND] += d; secT0 += d; }
      glBindTexture(GL_TEXTURE_2D, windTex); glTexImage2D(GL_TEXTURE_2D, 0, GL_R32F, WN, WN, 0, GL_RED, GL_FLOAT, wf.data());
    }
    double half = WC * WN * 0.5;
    glActiveTexture(GL_TEXTURE2); glBindTexture(GL_TEXTURE_2D, windTex); glUniform1i(water.loc("uWF"), 2);
    glUniform4f(water.loc("uWFInfo"), (float)(windTexX - half), (float)(windTexZ - half), (float)(WC * WN), (float)(WC * WN));
  }
  glEnable(GL_BLEND); glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
  waterMesh.draw();
  glDisable(GL_BLEND);
  glActiveTexture(GL_TEXTURE0);
}
// Wakes for every boat near the camera: a turbulent stern track plus the two arms of the Kelvin wave pattern
// (19.5 deg either side of the track, spreading from the bow), and bow spray when driving hard into waves.
void World::drawWake(const Camera& cam, Sim* sim, double dt) {
  double t = sim->t;
  if (fx.size() != sim->boats.size()) fx.assign(sim->boats.size(), BoatFx{});
  auto rnd = [&]() { fxRng = fxRng * 1664525u + 1013904223u; return (fxRng >> 8) / 16777216.0; };
  std::vector<float> v;  // triangles: x y z alpha
  auto quad = [&](double ax, double az, double bx, double bz, double cx, double cz, double dx, double dz, double a0, double a1) {
    auto y = [&](double x, double z) { return (float)(Env::waveHeight(x, z, t) + 0.07); };
    float A[4] = {(float)ax, y(ax, az), (float)az, (float)a0}, B[4] = {(float)bx, y(bx, bz), (float)bz, (float)a0}, C[4] = {(float)cx, y(cx, cz), (float)cz, (float)a1}, D[4] = {(float)dx, y(dx, dz), (float)dz, (float)a1};
    for (float* p : {A, B, C, B, D, C}) v.insert(v.end(), p, p + 4);
  };
  for (size_t bi = 0; bi < sim->boats.size(); bi++) {
    Boat& b = *sim->boats[bi]; const BoatSpec& S = *b.spec; BoatFx& F = fx[bi];
    double dist = std::hypot(b.x - cam.x, b.z - cam.z);
    if (dist > 1800) { F.pts.clear(); F.has = false; continue; }
    V2 f = b.fwd(), sd = b.stb(); double spd = std::max(0.0, b.u), vh = std::max(1.0, 1.25 * std::sqrt(S.lwl));  // hull speed m/s
    F.acc += dt;
    double step = 0.18;
    if (F.acc >= step) {
      F.acc = 0;
      if (!F.pts.empty() && std::hypot(F.pts[0].x - b.x, F.pts[0].z - b.z) > S.loa * 8) F.pts.clear();
      F.pts.insert(F.pts.begin(), {b.x, b.z, f.x, f.z, spd, 0});
      if (F.pts.size() > 70) F.pts.pop_back();
    }
    for (auto& p : F.pts) p.age += dt;
    // stern track (turbulent, white) and Kelvin arms
    double halfB = (S.isCat() ? S.hullSep / 2 + S.hullBeam / 2 : S.beam * 0.42);
    for (size_t i = 0; i + 1 < F.pts.size(); i++) {
      auto &p = F.pts[i], &q = F.pts[i + 1];
      double ap = clampd(p.u / vh, 0, 1.3), aq = clampd(q.u / vh, 0, 1.3);
      double fadeP = std::pow(std::max(0.0, 1 - p.age / 7), 1.6) * std::min(1.0, i / 2.0), fadeQ = std::pow(std::max(0.0, 1 - q.age / 7), 1.6);
      // stern track: starts at the transom, widens slowly
      double sp_ = S.loa * 0.48;
      double pxs = p.x - p.fx * sp_, pzs = p.z - p.fz * sp_, qxs = q.x - q.fx * sp_, qzs = q.z - q.fz * sp_;
      double wp = halfB * 0.55 + p.age * 0.08, wq = halfB * 0.55 + q.age * 0.08;
      double npx = -p.fz, npz = p.fx, nqx = -q.fz, nqz = q.fx;
      quad(pxs + npx * wp, pzs + npz * wp, pxs - npx * wp, pzs - npz * wp, qxs + nqx * wq, qzs + nqz * wq, qxs - nqx * wq, qzs - nqz * wq, ap * 0.5 * fadeP, aq * 0.5 * fadeQ);
      // Kelvin arms: start at the bow, spread at u*age*tan(19.5 deg)
      double bp = S.loa * 0.42, kp = halfB + p.u * p.age * 0.354, kq = halfB + q.u * q.age * 0.354, aw = 0.12 + p.age * 0.035;
      double bxp = p.x + p.fx * bp - p.fx * p.u * p.age, bzp = p.z + p.fz * bp - p.fz * p.u * p.age;   // where the bow was, measured back along the track
      double bxq = q.x + q.fx * bp - q.fx * q.u * q.age, bzq = q.z + q.fz * bp - q.fz * q.u * q.age;
      (void)bxp; (void)bzp; (void)bxq; (void)bzq;
      double ka = 0.3 * std::min(1.0, ap * ap * 1.4), kb = 0.3 * std::min(1.0, aq * aq * 1.4);
      for (int sgn_ : {-1, 1}) {
        double ox = p.x + p.fx * bp + npx * kp * sgn_, oz = p.z + p.fz * bp + npz * kp * sgn_, qx2 = q.x + q.fx * bp + nqx * kq * sgn_, qz2 = q.z + q.fz * bp + nqz * kq * sgn_;
        quad(ox + p.fx * aw, oz + p.fz * aw, ox - p.fx * aw, oz - p.fz * aw, qx2 + q.fx * aw, qz2 + q.fz * aw, qx2 - q.fx * aw, qz2 - q.fz * aw, ka * fadeP * 0.8, kb * fadeQ * 0.8);
      }
    }
    // bow spray: driving fast, slamming into a rising wave, or planing
    if (dist < 700 && spd > 0.5) {
      double bx = b.x + f.x * S.loa * 0.45, bz = b.z + f.z * S.loa * 0.45, bh = Env::waveHeight(bx, bz, t);
      double rise = F.has ? (bh - F.lastBowH) / std::max(1e-3, dt) : 0; F.lastBowH = bh; F.has = true;
      double slam = clampd(rise * 0.6 + spd * 0.08 - 0.2, 0, 3) * clampd(Env::waveHs / 0.4, 0, 2);
      double rate = (std::pow(clampd(spd / vh, 0, 2), 3) * 25 + slam * 90 + b.planing * 30) * std::sqrt(S.beam);
      int n = (int)(rate * dt + rnd());
      for (int k = 0; k < n && spray.size() < 4000; k++) {
        int side = rnd() < 0.5 ? -1 : 1; double up = 1.0 + rnd() * (1.5 + slam * 1.5), out = 0.6 + rnd() * 1.6 + spd * 0.15;
        Spray pp; pp.x = (float)(bx + sd.x * side * 0.15); pp.y = (float)(bh + 0.1); pp.z = (float)(bz + sd.z * side * 0.15);
        pp.vx = (float)(sd.x * side * out + f.x * spd * 0.5); pp.vy = (float)up; pp.vz = (float)(sd.z * side * out + f.z * spd * 0.5);
        pp.age = 0; pp.life = (float)(0.5 + rnd() * 0.9); pp.size = (float)(0.10 + rnd() * 0.18 + slam * 0.05); spray.push_back(pp);
      }
    }
  }
  if (!v.empty()) {
    common(wake, cam, t);
    glBindVertexArray(wakeVao); glBindBuffer(GL_ARRAY_BUFFER, wakeVbo); glBufferData(GL_ARRAY_BUFFER, v.size() * 4, v.data(), GL_STREAM_DRAW);
    glEnableVertexAttribArray(0); glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 16, (void*)0);
    glEnableVertexAttribArray(1); glVertexAttribPointer(1, 1, GL_FLOAT, GL_FALSE, 16, (void*)12);
    glEnable(GL_BLEND); glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA); glDepthMask(GL_FALSE);
    glDrawArrays(GL_TRIANGLES, 0, (GLsizei)(v.size() / 4)); Perf::draws++;
    glDepthMask(GL_TRUE); glDisable(GL_BLEND); glBindVertexArray(0);
  }
  drawSpray(cam, t, dt);
}
void World::drawSpray(const Camera& cam, double t, double dt) {
  std::vector<float> v; v.reserve(spray.size() * 5);
  for (auto& p : spray) {
    p.age += (float)dt; p.vy -= (float)(9.81 * dt); float drag = (float)std::max(0.0, 1 - 1.2 * dt); p.vx *= drag; p.vz *= drag;
    p.x += p.vx * (float)dt; p.y += p.vy * (float)dt; p.z += p.vz * (float)dt;
  }
  spray.erase(std::remove_if(spray.begin(), spray.end(), [&](const Spray& p) { return p.age > p.life || p.y < Env::waveHeight(p.x, p.z, t) - 0.2; }), spray.end());
  for (auto& p : spray) { float a = 0.75f * (1 - p.age / p.life); v.insert(v.end(), {p.x, p.y, p.z, p.size * (1 + p.age * 1.5f), a}); }
  if (v.empty()) return;
  common(sprayShader, cam, t);
  glUniform1f(sprayShader.loc("uPx"), (float)(vpH / (2 * std::tan(cam.fov * 0.5 * D2R))));
  glBindVertexArray(sprayVao); glBindBuffer(GL_ARRAY_BUFFER, sprayVbo); glBufferData(GL_ARRAY_BUFFER, v.size() * 4, v.data(), GL_STREAM_DRAW);
  glEnableVertexAttribArray(0); glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 20, (void*)0);
  glEnableVertexAttribArray(1); glVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, 20, (void*)12);
  glEnable(GL_PROGRAM_POINT_SIZE); glEnable(GL_BLEND); glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA); glDepthMask(GL_FALSE);
  glDrawArrays(GL_POINTS, 0, (GLsizei)(v.size() / 5)); Perf::draws++;
  glDepthMask(GL_TRUE); glDisable(GL_BLEND); glDisable(GL_PROGRAM_POINT_SIZE); glBindVertexArray(0);
}
void World::drawLines(const Camera& cam, Sim* sim, bool showLay) {
  std::vector<float> v; Boat& b = *sim->player; Course* c = sim->course.get(); if (!c) return;
  auto add = [&](V2 a, V2 e, uint32_t col) { Vec3 cc = hexColor(col); v.insert(v.end(), {(float)a.x, 0.4f, (float)a.z, cc.x, cc.y, cc.z, (float)e.x, 0.4f, (float)e.z, cc.x, cc.y, cc.z}); };
  if (!b.race.started) add(c->start.pin, c->start.cb, b.race.ocs ? 0xe5484d : 0xf2a03d);
  if (showLay && b.race.started && !b.race.finished && b.race.leg < (int)c->legs.size()) {
    const Leg& leg = c->legs[b.race.leg];
    if (leg.type != "finish") {
      const Mark& m = c->marks[leg.mark]; Polar pol = polar(b.spec->id, b.twsW / KN); double twd = b.twdW;
      double rel = wrapPi((std::atan2(m.x - b.x, -(m.z - b.z)) * R2D - twd) * D2R) * R2D;
      double offs[2] = {std::fabs(rel) < 90 ? pol.up : pol.dn, std::fabs(rel) < 90 ? -pol.up : -pol.dn};
      for (double off : offs) { double back = (twd + off + 180) * D2R; add({m.x, m.z}, {m.x + std::sin(back) * 600, m.z - std::cos(back) * 600}, off > 0 ? 0xe5484d : 0x3cc47c); }
    } else add(leg.a, leg.b, 0x5aa9e6);
  }
  if (v.empty()) return;
  common(lines, cam, sim->t);
  glBindVertexArray(lineVao); glBindBuffer(GL_ARRAY_BUFFER, lineVbo); glBufferData(GL_ARRAY_BUFFER, v.size() * 4, v.data(), GL_STREAM_DRAW);
  glEnableVertexAttribArray(0); glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 24, (void*)0);
  glEnableVertexAttribArray(1); glVertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, 24, (void*)12);
  glEnable(GL_BLEND); glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA); glLineWidth(2);
  glDrawArrays(GL_LINES, 0, (GLsizei)(v.size() / 6)); Perf::draws++;
  glDisable(GL_BLEND); glBindVertexArray(0);
}
void World::updateAids(const Camera& cam) {
  if (!Depth::ready()) return;
  std::vector<float> can, nun, spar, post, light;
  auto push = [](std::vector<float>& v, double x, double y, double z, Vec3 c) { Mat4 m = Mat4::translate((float)x, (float)y, (float)z); v.insert(v.end(), m.m, m.m + 16); v.push_back(c.x); v.push_back(c.y); v.push_back(c.z); };
  auto col = [](int c) { switch (c) { case 1: return hexColor(0xf2f2f2); case 2: return hexColor(0x222222); case 3: return hexColor(0xc8202a); case 4: return hexColor(0x1b8a3c); case 6: return hexColor(0xe8c21a); case 11: return hexColor(0xe07b1a); default: return hexColor(0xc8202a); } };
  for (auto& a : Depth::aids) {
    if (std::fabs(a.p.x - cam.x) > 3500 || std::fabs(a.p.z - cam.z) > 3500) continue;
    if (a.type == "LIGHTS") {
      bool onBuoy = false; for (auto& o : Depth::aids) if (&o != &a && o.type != "LIGHTS" && std::hypot(o.p.x - a.p.x, o.p.z - a.p.z) < 8) { onBuoy = true; break; }
      if (!onBuoy) push(light, a.p.x, std::max(0.0, Geo::elevation(a.p.x, a.p.z).h), a.p.z, hexColor(0xf4f1ea));
      continue;
    }
    if (a.type.rfind("BCN", 0) == 0) push(post, a.p.x, std::max(0.0, Geo::elevation(a.p.x, a.p.z).h), a.p.z, col(a.colour));
    else if (a.shape == 1) push(can, a.p.x, -0.2, a.p.z, col(a.colour));
    else if (a.shape == 2) push(nun, a.p.x, -0.2, a.p.z, col(a.colour));
    else push(spar, a.p.x, -0.2, a.p.z, col(a.colour));
  }
  aidCan.setInstances(can); aidNun.setInstances(nun); aidSpar.setInstances(spar); aidPost.setInstances(post); aidLight.setInstances(light);
}

void World::draw(const Camera& cam, Sim* sim, double t, bool helmView, bool showLay, bool gustView) {
  Env::waveSync(t, cam.x, cam.z);
  if (!msActive) { syncQuality(); if (defaultFbo != 0 || vpW <= 0) { GLint vp[4]; glGetIntegerv(GL_VIEWPORT, vp); vpW = vp[2]; vpH = vp[3]; } }   // (headless tools draw straight into their own buffer)
  double dt = std::max(0.0, std::min(0.1, t - lastT)); lastT = t;
  gustShow = gustView ? 1.6f : 0.95f;
  glEnable(GL_DEPTH_TEST); glDisable(GL_CULL_FACE);
  perfSec(Perf::C_BOATS, Perf::G_SHADOW);
  shadowPass(cam, sim, t);
  perfSec(Perf::C_SCENE, Perf::G_SKY);
  glEnable(GL_DEPTH_TEST); glDepthFunc(GL_LEQUAL); glDisable(GL_CULL_FACE);
  wx.update(cam.x, cam.z, t, dt);
  // sky: the expensive part (clouds, storm, fog banks) at a fraction of the resolution, then stretched over the window
  {
    int div = rq >= 2 ? 2 : rq == 1 ? 3 : 4, sw = std::max(8, vpW / div), sh = std::max(8, vpH / div);
    if (!skyFbo || skyW != sw || skyH != sh) {
      if (!skyFbo) { glGenFramebuffers(1, &skyFbo); glGenTextures(1, &skyTex); }
      glActiveTexture(GL_TEXTURE3); glBindTexture(GL_TEXTURE_2D, skyTex); glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, sw, sh, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
      glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR); glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
      glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE); glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
      glBindFramebuffer(GL_FRAMEBUFFER, skyFbo); glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, skyTex, 0);
      skyW = sw; skyH = sh; glActiveTexture(GL_TEXTURE0);
    }
    float moon = night ? (float)clampd(1.0 - lightAmb * 2.0, 0.0, 1.0) : 0.0f;
    glBindFramebuffer(GL_FRAMEBUFFER, skyFbo); glViewport(0, 0, sw, sh); glDisable(GL_DEPTH_TEST); glDisable(GL_BLEND);
    common(sky, cam, t);
    wx.uniforms(sky); glActiveTexture(GL_TEXTURE0); glBindTexture(GL_TEXTURE_2D, noiseTex); glUniform1i(sky.loc("uNoise"), 0);
    glActiveTexture(GL_TEXTURE4); glBindTexture(GL_TEXTURE_2D, skyNoiseTex); glUniform1i(sky.loc("uSkyN"), 4); glActiveTexture(GL_TEXTURE0);
    glUniform1i(sky.loc("uSteps"), rq >= 2 ? 12 : rq == 1 ? 8 : 0); glUniform1f(sky.loc("uMoon"), moon);
    glUniform3f(sky.loc("uTop"), skyTop.x, skyTop.y, skyTop.z); glUniform1f(sky.loc("uCloud"), cloudCover); { double a = (Env::S.twd + 20) * D2R, w = 4 + Env::S.tws * 1.5; glUniform2f(sky.loc("uCloudWind"), (float)(-std::sin(a) * w), (float)(std::cos(a) * w)); } glUniform3f(sky.loc("uHor"), skyHor.x, skyHor.y, skyHor.z);
    skyMesh.draw();
    glBindFramebuffer(GL_FRAMEBUFFER, defaultFbo); glViewport(0, 0, vpW, vpH); glEnable(GL_DEPTH_TEST);
    common(skyBlit, cam, t);
    glActiveTexture(GL_TEXTURE3); glBindTexture(GL_TEXTURE_2D, skyTex); glUniform1i(skyBlit.loc("uSkyTex"), 3); glActiveTexture(GL_TEXTURE0);
    glUniform2f(skyBlit.loc("uInvRes"), 1.0f / vpW, 1.0f / vpH); glUniform2f(skyBlit.loc("uSkyTexel"), 1.0f / sw, 1.0f / sh); glUniform1f(skyBlit.loc("uMoon"), moon);
    glDepthMask(GL_FALSE); skyMesh.draw(); glDepthMask(GL_TRUE);
  }
  // terrain
  perfSec(Perf::C_SCENE, Perf::G_LAND);
  common(terrain, cam, t);
  frustum.set(cam.proj * cam.viewRot);
  // chunks in view (the camera's surroundings are streamed all round, but only what the frustum covers is drawn)
  std::vector<Chunk*> vis; vis.reserve(chunks.size());
  for (auto& c : chunks) { Chunk& ch = *c.second;
    if (frustum.box((float)(ch.x0 - cam.x), ch.ymin - (float)cam.y, (float)(ch.z0 - cam.z), (float)(ch.x0 + ch.size - cam.x), ch.ymax + 30 - (float)cam.y, (float)(ch.z0 + ch.size - cam.z))) vis.push_back(&ch); }
  glUniform4f(terrain.loc("uHole"), 1e9f, 1e9f, -1e9f, -1e9f);
  for (Chunk* c : vis) { if (c->level != 0) continue; glUniform3f(terrain.loc("uOrig"), (float)(c->x0 - cam.x), (float)(-cam.y), (float)(c->z0 - cam.z)); c->mesh.draw(); }
  glUniform4f(terrain.loc("uHole"), hole[1][0], hole[1][1], hole[1][2], hole[1][3]);
  for (Chunk* c : vis) { if (c->level != 1) continue; glUniform3f(terrain.loc("uOrig"), (float)(c->x0 - cam.x), (float)(-cam.y), (float)(c->z0 - cam.z)); c->mesh.draw(); }
  if (farBuilt) { glUniform4f(terrain.loc("uHole"), hole[2][0], hole[2][1], hole[2][2], hole[2][3]); glUniform3f(terrain.loc("uOrig"), (float)-cam.x, (float)-cam.y, (float)-cam.z); farMesh.draw(); }
  // instanced: trees, houses, aids
  common(inst, cam, t);
  glUniform1f(inst.loc("uAlpha"), 1); glUniform1f(inst.loc("uEmit"), 0); glUniform3f(inst.loc("uTint"), 1, 1, 1);
  { double lodD = rq >= 2 ? 900 : rq == 1 ? 600 : 350, smallD = rq >= 1 ? 1500 : 800;   // full-detail trees / rocks+reeds out to here
    for (Chunk* c : vis) { if (c->level) continue;
      double dx = std::max({c->x0 - cam.x, cam.x - (c->x0 + c->size), 0.0}), dz = std::max({c->z0 - cam.z, cam.z - (c->z0 + c->size), 0.0}), d = std::hypot(dx, dz);
      for (int q = 0; q < 4; q++) (d > lodD ? c->treesLod[q] : c->trees[q]).draw();
      if (d < smallD) { c->trees[4].draw(); c->trees[5].draw(); }
      c->trees[6].draw(); c->houses.draw(); c->roofs.draw(); } }
  drawMoored(cam);
  if (sim && (t - aidT > 2 || t < aidT)) { aidT = t; updateAids(cam); }
  aidCan.draw(); aidNun.draw(); aidSpar.draw(); aidPost.draw(); aidLight.draw();
  // static landmarks & marks
  common(obj, cam, t);
  glUniform1f(obj.loc("uAlpha"), 1); glUniform1f(obj.loc("uEmit"), 0); glUniform3f(obj.loc("uTint"), 1, 1, 1);
  { Mat4 m = Mat4::translate((float)-cam.x, (float)-cam.y, (float)-cam.z); glUniformMatrix4fv(obj.loc("uModel"), 1, GL_FALSE, m.m); drawTiled(landmarks, cam, -cam.x, -cam.z); if (!Scenery::hasTowers()) skylineMesh.draw(); }
  if (Scenery::loaded()) {   // mapped buildings, roads and bridges (own origin for precision; walls get procedural windows)
    Mat4 m = Mat4::translate((float)(sceneryOrigin.x - cam.x), (float)-cam.y, (float)(sceneryOrigin.z - cam.z)); glUniformMatrix4fv(obj.loc("uModel"), 1, GL_FALSE, m.m);
    glUniform1f(obj.loc("uFacade"), 1); glUniform1f(obj.loc("uNightWin"), night ? 1.0f : (float)std::max(0.0, 0.5 - lightAmb) * 1.2f);
    drawTiled(sceneryMesh, cam, sceneryOrigin.x - cam.x, sceneryOrigin.z - cam.z); glUniform1f(obj.loc("uFacade"), 0);
  }
  if (sim && sim->course) {
    for (auto& mk : sim->course->marks) {
      double y = mk.kind == "buoy" ? Env::waveHeight(mk.x, mk.z, t) - 0.3 : 0;
      Mat4 m = Mat4::translate((float)(mk.x - cam.x), (float)(y - cam.y), (float)(mk.z - cam.z));
      if (mk.kind == "committee" || mk.kind == "finboat") m = m * Mat4::rotY((float)(-sim->cfg.twd * D2R));
      glUniformMatrix4fv(obj.loc("uModel"), 1, GL_FALSE, m.m);
      Vec3 c = hexColor(mk.color); glUniform3f(obj.loc("uTint"), c.x, c.y, c.z);
      if (mk.kind == "buoy") markBuoy.draw(); else if (mk.kind == "pin") markPin.draw(); else if (mk.kind == "waypoint") { glUniform3f(obj.loc("uTint"), 1, 1, 1); markWay.draw(); }
      else { glUniform3f(obj.loc("uTint"), 1, 1, 1); markCommittee.draw(); }
    }
    glUniform3f(obj.loc("uTint"), 1, 1, 1);
  }
  perfSec(Perf::C_BOATS, Perf::G_BOATS);
  if (sim) {
    auto wave = [t](double x, double z) { return Env::waveHeight(x, z, t); };
    for (size_t i = 0; i < sim->boats.size() && i < boatModels.size(); i++) {
      Boat& b = *sim->boats[i];
      if (std::hypot(b.x - cam.x, b.z - cam.z) > 3000) continue;
      glUniform1f(obj.loc("uGloss"), 0.35f);
      boatModels[i]->draw(b, cam, t, obj, i == 0 && helmView, wave);
    }
    glUniform1f(obj.loc("uGloss"), 0);
  }
  if (sim && night) {  // navigation lights: red port and green starboard sidelights, white stern light
    common(obj, cam, t); glUniform1f(obj.loc("uEmit"), 1); glUniform1f(obj.loc("uAlpha"), 1);
    for (auto& bp : sim->boats) {
      Boat& b = *bp; double dist = std::hypot(b.x - cam.x, b.z - cam.z); if (dist > 6000) continue;
      V2 f = b.fwd(), sd = b.stb(); const BoatSpec& S = *b.spec; float r = (float)std::max(0.07, dist * 0.0018);
      double y = (S.isCat() ? S.freeboard : S.freeboard + 0.15) + Env::waveHeight(b.x, b.z, t);
      struct L { double along, across; uint32_t col; } ls[3] = {{S.loa * 0.42, -S.beam * 0.3, 0xff2020}, {S.loa * 0.42, S.beam * 0.3, 0x20ff40}, {-S.loa * 0.48, 0, 0xffffff}};
      for (auto& l : ls) {
        Mat4 m = Mat4::translate((float)(b.x + f.x * l.along + sd.x * l.across - cam.x), (float)(y - cam.y), (float)(b.z + f.z * l.along + sd.z * l.across - cam.z)) * Mat4::scale(r, r, r);
        Vec3 c = hexColor(l.col); glUniform3f(obj.loc("uTint"), c.x, c.y, c.z); glUniformMatrix4fv(obj.loc("uModel"), 1, GL_FALSE, m.m); navLight.draw();
      }
    }
    glUniform1f(obj.loc("uEmit"), 0); glUniform3f(obj.loc("uTint"), 1, 1, 1);
  }
  if (night || fog2Density > 2e-4f) {  // lighthouse lanterns: flash with their period, visible from far away
    common(obj, cam, t); glUniform1f(obj.loc("uEmit"), 1); glUniform1f(obj.loc("uAlpha"), 1);
    for (auto& ln : lanterns) {
      double dist = std::hypot(ln.x - cam.x, ln.z - cam.z); if (dist > 40000) continue;
      bool on = ln.period <= 0 || std::fmod(t + ln.phase, ln.period) < std::min(1.0, ln.period * 0.3);
      if (!on) continue;
      float r = (float)std::max(0.8, dist * 0.0035);
      Mat4 m = Mat4::translate((float)(ln.x - cam.x), (float)(ln.y - cam.y), (float)(ln.z - cam.z)) * Mat4::scale(r, r, r);
      glUniform3f(obj.loc("uTint"), ln.col.x, ln.col.y, ln.col.z); glUniformMatrix4fv(obj.loc("uModel"), 1, GL_FALSE, m.m); navLight.draw();
    }
    glUniform1f(obj.loc("uEmit"), 0); glUniform3f(obj.loc("uTint"), 1, 1, 1);
  }
  // water after opaque geometry (transparent), then wake & lines
  perfSec(Perf::C_SCENE, Perf::G_WATER);
  if (!debugNoWater) drawWater(cam, t);
  perfSec(Perf::C_FX, Perf::G_FX);
  if (sim) {
    common(obj, cam, t);
    if (ghostModel && ghostBoat && sim->raceClock() >= 0 && sim->ghost.size() > 1) {
      auto& g = sim->ghost; double rc = sim->raceClock(); size_t i = 0;
      while (i + 2 < g.size() && g[i + 1].t < rc) i++;
      auto &a = g[i], &c = g[i + 1]; double f = clampd((rc - a.t) / std::max(0.01, (double)(c.t - a.t)), 0, 1);
      ghostBoat->x = a.x + (c.x - a.x) * f; ghostBoat->z = a.z + (c.z - a.z) * f; ghostBoat->psi = a.psi + wrapPi(c.psi - a.psi) * f; ghostBoat->phi = a.phi; ghostBoat->boomAngle = a.boom; ghostBoat->jibAngle = a.boom; ghostBoat->alphaMain = 15; ghostBoat->alphaJib = 15;
      glEnable(GL_BLEND); glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA); glDepthMask(GL_FALSE);
      ghostModel->draw(*ghostBoat, cam, t, obj, false, [t](double x, double z) { return Env::waveHeight(x, z, t); });
      glDepthMask(GL_TRUE); glDisable(GL_BLEND);
    }
    galeSpray(cam, t, dt);
    drawWake(cam, sim, dt);
    drawLines(cam, sim, showLay);
  }
  if (wx.rainCam > 0.02f) { common(wx.rain, cam, t); wx.drawRain(cam, t, rq); }
  perfSec(-1, -1);
}

// Spindrift: in a gale the wind tears spray off the wave crests near the camera.
void World::galeSpray(const Camera& cam, double t, double dt) {
  double U = Env::S.tws * (1 + 1.2 * wx.squall * std::exp(-std::pow((wx.dCam - 300) / 600, 2)));
  if (U < 11.5 || Env::waveHs < 0.35 || rq == 0) return;
  auto rnd = [&]() { fxRng = fxRng * 1664525u + 1013904223u; return (fxRng >> 8) / 16777216.0; };
  double rate = clampd((U - 11.5) * 14, 0, 160) * (rq >= 2 ? 1.0 : 0.5), n = rate * dt; int cnt = (int)n + (rnd() < n - (int)n ? 1 : 0);
  double a = Env::S.twd * D2R, wxv = -std::sin(a), wzv = std::cos(a);
  for (int k = 0; k < cnt * 4 && spray.size() < 4000; k++) {
    double r = 6 + rnd() * 110, th = rnd() * 2 * PI, x = cam.x + std::cos(th) * r, z = cam.z + std::sin(th) * r, h = Env::waveHeight(x, z, t);
    if (h < Env::waveHs * 0.33 || Geo::coarseSD(x, z) < 20) continue;   // only off the crests, only over water
    for (int j = 0; j < 3; j++) spray.push_back({(float)(x + rnd() - 0.5), (float)(h + 0.05), (float)(z + rnd() - 0.5), (float)(wxv * U * (0.35 + 0.3 * rnd())), (float)(0.6 + rnd() * 1.4), (float)(wzv * U * (0.35 + 0.3 * rnd())), 0.f, (float)(0.5 + rnd() * 0.6), (float)(0.10 + rnd() * 0.16)});
  }
}

// ---------------- region switch ----------------
void World::regionChanged() {
  auto G = Geo::grid(); std::vector<uint8_t> f((size_t)G.NX * G.NZ);
  for (size_t i = 0; i < f.size(); i++) f[i] = (uint8_t)std::max(0, std::min(255, (int)std::lround(G.SDF[i] / 1000.0 * 255)));
  if (!sdfTex) glGenTextures(1, &sdfTex);
  glBindTexture(GL_TEXTURE_2D, sdfTex); glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
  glTexImage2D(GL_TEXTURE_2D, 0, GL_R8, G.NX, G.NZ, 0, GL_RED, GL_UNSIGNED_BYTE, f.data());
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE); glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR); glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
  landmarks.free(); buildLandmarks();
  sceneryVer = -1;   // the venue's scenery is rebuilt in the new projection
}

}  // namespace lfx

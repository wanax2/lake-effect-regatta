// Environment: wind field (gradient + gust cells + shifts + lake breeze + fronts), shore shadow,
// waves, Niagara River current, and sky/lighting by time of day.
#pragma once
#include "common.h"
#include <cmath>
#include <string>
#include <vector>

namespace lfx {
namespace Env {
constexpr int NS = 256;
constexpr double GUST_SCALE = 95, PUFF_SCALE = 32, SHIFT_SCALE = 3500;

// All weather knobs. Everything is optional: defaults reproduce the original v1 wind field
// (lake breeze and fronts off) so existing code behaves the same until a caller opts in.
struct Conditions {
  // gradient wind
  double tws = 10 * KN;     // gradient (synoptic) wind speed, m/s
  double twd = 270;         // gradient wind direction it blows FROM, degrees true
  double gustiness = 0.5;   // 0..1 puff/lull amplitude
  double shiftiness = 0.5;  // 0..1 oscillating + persistent shift amplitude
  double oscPeriod = 420, oscAmp = 6;  // oscillating shift period (s) and amplitude (deg at shiftiness 1)
  // a set pattern of shifts for drills and practice (0 = the natural mix above). Times are from patT0 (the gun).
  //   1 fast oscillating, 2 slow oscillating, 3 sea-breeze veer, 4 frontal shift, 5 persistent shift
  int pattern = 0; double patT0 = 0, patPhase = 0, patSign = 1, patShiftT = 420;
  double puffVeer = 6;      // deg the wind veers (clockwise) in a full puff, backs in a lull (N hemisphere)
  // clock: local time (hours) at sim t = 0; sim time advances it (time warp included)
  double tod = 14;
  int dayOfYear = 196;      // 196 = mid July; use dayOfYear("autumn") etc.
  double latitude = 43.2;   // degrees N, for the sun
  // thermal lake/sea breeze (onshore, perpendicular to the local shore)
  bool seaBreeze = false;
  double seaBreezeMax = 6.0;   // m/s at full strength right at the shoreline on a hot summer afternoon
  double seaBreezeRange = 9000; // e-folding distance offshore (m) for big lakes; smaller water bodies scale it down
  // terrain- and obstacle-aware wind (terrainwind.cpp): hills, trees, towns, the shoreline and valleys shape the wind on the water
  bool terrainWind = true;
  // cold front / squall line
  bool front = false;
  double frontT = 1800;        // sim time (s) the front reaches (frontX, frontZ)
  double frontX = 0, frontZ = 0;  // reference point (use the course centre)
  double frontFrom = 300;      // direction the front advances FROM (deg); post-frontal wind is from about here
  double frontSpeed = 9;       // m/s ground speed of the front line
  double frontVeer = 45;       // deg the wind veers at the line (30..60 typical); post-frontal twd = twd + frontVeer
  double frontBack = 15;       // deg the wind backs ahead of the front
  double preFrontLight = 0.7;  // speed factor in the lull ahead of the front
  double postFrontSpeed = 1.2; // speed factor behind the front (steadier: gusts x0.6, shifts x0.5)
  double squall = 0.6;         // 0..1 gust spike at the line (1 = up to 2.2x the wind for ~1 km)
  double frontRecover = 0;     // >0: thunderstorm outflow rather than a cold front - the wind returns towards the old one this far (m) behind the gust front
  // climatology (data/climate.json). Off by default: nothing below changes the wind unless climate = true.
  bool climate = false;
  int region = -1, month = 6;  // month 0 = January
  double waterT = 20, airHi = 25, airLo = 15;  // deg C: surface water, afternoon high and early-morning low over land
  double fogVis = 0;           // metres; 0 = no fog today. Patchy, burns off near shore on warm afternoons, lifts in strong wind
  double cloud = 0;            // 0..1 overcast (dims the sky)
  bool synoptic = false;       // moving pressure systems for long races (set up by applyClimate)
  double swellHs = 0, swellTp = 8, swellFrom = 180;  // ocean swell (separate from the local wind sea)
  double tideSeed = 0;         // phase of the semidiurnal tide (hours)
  // live forecast timeline (set every few seconds by the timeline while it is on; 0 otherwise)
  double rain = 0;             // mm/h at the venue right now
  bool thunder = false;        // thunderstorm in the forecast hour
};
extern Conditions S;
extern uint8_t noise[NS * NS];
void init();
double N(double u, double v);
double gustAt(double x, double z, double t);
double puffWeight(double t);   // puff life-cycle cross-fade (the water shader uses it to draw the same puffs)
struct Wind { double tws, twd, gust; };
Wind windAt(double x, double z, double t);          // full local wind (gusts, shifts, breeze, front)
Wind meanWindAt(double x, double z, double t);      // no puffs/oscillations: use for laying out courses
double patternShift(double t);                      // the set shift pattern (Conditions::pattern) at sim time t, degrees
double shoreFactor(double x, double z, double twd);  // old shore shadow; returns 1 while S.terrainWind is on (windAt includes it)
// local mean-wind speed factor (relative to S.tws) on an n x n grid centred on (cx,cz) - for water shading / overlays
void windFactorGrid(double cx, double cz, double cell, int n, float* out, double t);
struct Sea { double hs, tp, lp; };
Sea seaState(double U, double fetchM);
struct WaveComp { double dx, dz, k, w, A, Q, ph = 0; };   // height += A sin(k (dx x + dz z) - w t + ph)
extern std::vector<WaveComp> comps;
extern double waveHs, waveLp, waveDir;
void setWaves(double hs, double lp, double travelDirDeg);
// The point and time where a change of sea state must not make the surface jump (the player; set by the Sim each step):
// setWaves() keeps every component's phase continuous there.
extern double waveRefX, waveRefZ, waveRefT;
double waveHeight(double x, double z, double t);
V2 waveOrbital(double x, double z, double t);   // horizontal water velocity at the surface under the waves (m/s)
V2 currentAt(double x, double z);              // uses the last sim time passed to windAt()
V2 currentAt(double x, double z, double t);    // Niagara River + (in the ocean) Gulf Stream, rings and tidal streams
Sea seaStateAt(double x, double z, double U, double fetchM, double windFromDeg, double t);  // wind sea steepened by an opposing current

// --- climatology ---
bool loadClimate(const std::string& path);         // data/climate.json; safe to call more than once
struct Region { std::string id, name; bool ocean = false; std::vector<std::string> lakes; double lat0, lat1, lon0, lon1; double spd[12], gust[12], dirs[12][8], water[12], air[12], fog[12], storm[12], fronts[12], gale[12], swell[12][3]; bool hasSwell = false; };
extern std::vector<Region> regions;
int regionFor(const std::string& lake, double lat, double lon);   // by lake/water name first, then by position; -1 if none
int monthOf(const std::string& season);            // "jan".."dec", "may".., or "spring"/"summer"/"autumn"/"fall"/"winter"
std::string foliage(const std::string& season);    // "spring" | "summer" | "autumn" for the terrain colours
std::string monthName(int m);
// A day's weather drawn from the climatology. tws in knots, twd degrees (from).
struct Forecast {
  bool valid = false; int region = -1, month = 6;
  double tws = 10, twd = 240, gust = 0.5, shift = 0.5;
  bool front = false, storm = false, gale = false; double frontHours = 2;  // front/storm arrives this many hours after the start
  double fogVis = 0, cloud = 0, waterT = 20, airHi = 25;
  double swellHs = 0, swellTp = 8, swellFrom = 180;
  std::string summary;   // one line for the menu, e.g. "July on Lake Ontario: SW 11 kn, gusts 14, water 20 C. Thunderstorms possible late afternoon."
};
Forecast drawForecast(int region, int month, double todHours, double raceHours, uint32_t seed);
extern Forecast forecast;   // the forecast the game drew for the next race (used by applyClimate)
// Called by the Sim after S.tws/twd/front are set from the config: switches on stability, fog, storms,
// swell and (for long races) moving pressure systems for the forecast's region and month.
void clearClimate();                               // back to the plain (v1) wind model; the Sim calls this before applying a forecast
int dayOfYearM(int month);
void applyClimate(const Forecast& f, double portX, double portZ, double startT, bool longRace);
double stability(double x, double z, double t);    // -1 unstable (cold air over warm water: gusty) .. +1 stable (warm air over cold water: light, steady)
double visibility(double x, double z, double t);   // metres (1e9 = clear)
double airTemp(double t);                          // deg C over land at this time of day

// --- live forecast timeline (liveweather.cpp fills it from Open-Meteo; the Sim runs the race on it) ---
// One sample per hour. Speeds m/s, directions degrees true (from), temperatures deg C. NaN = not in the data.
struct WxHour {
  double tws = 5, twd = 240, gust = 7;       // 10 m mean wind, direction, gust speed
  double temp = 20, cloud = 0, rain = 0, vis = 1e9; int code = 0;   // air temperature, cloud 0..1, precipitation mm/h, visibility m, WMO weather code
  double waveHs = NAN, waveTp = NAN, waveDir = NAN, swellHs = NAN, swellTp = NAN, swellDir = NAN, sst = NAN;   // marine model (sea areas only)
  bool thunder() const { return code >= 95; }
};
struct Timeline {
  bool valid = false; std::vector<WxHour> h; std::vector<std::string> time;   // time[i]: venue-local "YYYY-MM-DDTHH:MM"
  double lat = 0, lon = 0, utcOffset = 0; bool marine = false, cached = false; std::string fetched;   // fetched: when the data was downloaded (local text)
  int indexOf(const std::string& date, int hour) const;    // index of "YYYY-MM-DD" at that local hour, or -1
  WxHour at(double idx) const;                             // interpolated (direction the short way round, through north)
};
extern Timeline live;                               // the forecast the game fetched for the next race
// Run the weather on a timeline: sim time 0 is hour index idx0 (fractional). The mean wind, gust factor, cloud, air
// temperature, rain, visibility and swell then follow the hourly values as sim time passes. Terrain wind, puffs and
// shifts still apply on top; the lake breeze only as a spatial modulation about the reference point (the forecast's
// wind at the venue already contains the breeze the weather model resolved), and stability only shapes the gusts.
void applyTimeline(const Timeline& tl, double idx0, double refX, double refZ, double raceHours, double waterTFallback);
void clearTimeline();
bool timelineOn();
WxHour timelineNow(double t);                       // the interpolated forecast at sim time t
int dayOfYearDate(const std::string& isoDate);      // "YYYY-MM-DD..." -> 1..366

// --- weather helpers ---
int dayOfYear(const std::string& season);           // "spring" 135, "summer" 196, "autumn"/"fall" 275
double clockHours(double t);                        // local time of day at sim time t (wraps at 24)
double seaBreezeStrength(double t);                 // 0..1 thermal drive right now (time of day, season, gradient)
// Schedule a front to arrive at (x,z) etaSec from sim time t0. Veer/back/strength keep their S.* values.
void scheduleFront(double t0, double etaSec, double x, double z, double fromDeg);
double frontETA(double x, double z, double t);      // seconds until the front reaches (x,z); <0 once it has passed; 1e9 if no front
double squallAt(double x, double z, double t);      // 0..1 squall intensity (rain/darkening for the renderer)
// --- accessors for the weather visuals (no effect on the wind) ---
struct FrontInfo { bool on = false, storm = false; double nx = 0, nz = 1, dist = -1e9, squall = 0, rainWidth = 0; };  // n: unit travel direction; dist: m the line is past (x,z), <0 = still coming
FrontInfo frontInfo(double x, double z, double t);
double rainAt(double x, double z, double t);        // 0..1 rain rate behind the gust front / squall line
double rainProfile(double frontDist, double width, double squall);   // the same profile from a front distance (the shaders mirror it)

// --- sky & lighting ---
struct RGB { float r, g, b; };
struct Sky {
  double sunElev, sunAz;   // degrees; azimuth compass (0 N, 90 E)
  RGB skyTop, skyHorizon, fog, sun;  // linear-ish 0..1 colours
  double ambient;          // 0.04 (night) .. 1 (day) scale for ambient/diffuse light
  double sunIntensity;     // 0 below the horizon .. 1
  bool night;              // sun below -6 deg (civil dusk): show navigation lights
  double visibility = 1e9; // metres at the viewer (fog); 1e9 = clear
  // fog / haze for the renderer: extra exp^2 fog density per metre (about 1.7 / visibility in m; 0 = clear) and its colour in daylight
  double fogDensity = 0; RGB fogColor{0.76f, 0.79f, 0.81f};
  double cloud = 0;        // 0..1 overcast
};
Sky sky(double todHours);   // uses S.dayOfYear and S.latitude
inline Sky skyAt(double t) { return sky(clockHours(t)); }
Sky skyAt(double t, double x, double z);   // plus fog and cloud from the weather at the viewer
bool isNight(double t);
}  // namespace Env
}  // namespace lfx

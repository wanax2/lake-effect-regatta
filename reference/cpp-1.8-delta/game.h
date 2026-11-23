// Game layer: menus, race setup, player controls, cameras, HUD, chart, audio cues
#pragma once
#include "render.h"
#include "ui.h"
#include "chart.h"
#include <memory>

namespace lfx {

// Key codes (Windows virtual-key values)
enum Key : int {
  K_SHIFT = 0x10, K_ESC = 0x1B, K_SPACE = 0x20, K_LEFT = 0x25, K_UP = 0x26, K_RIGHT = 0x27, K_DOWN = 0x28,
  K_LBRACKET = 0xDB, K_RBRACKET = 0xDD, K_F1 = 0x70, K_F3 = 0x72, K_F11 = 0x7A
};

struct MenuCfg {
  std::string mode = "buoy", boat = "dinghy", season = "summer", distanceRace = "niag_roch";
  int port = -1, windDir = 0;  // windDir: 0 auto, 1..8 = N..NW, 9 random
  double tws = 12, gust = 0.5, shift = 0.5, fleet = 7, skill = 0.75; int clen = 1, laps = 2, tod = 0;
  bool rules = true, twoTurns = true, aTrim = true, aHike = true, aHelm = true, aLay = true;
  bool aiWatch = false, aiSteer = false, aiTactics = false, aiStart = false, coach = true;   // AI helpers for your own boat
  bool seaBreeze = true, front = false, mixed = false;
  bool climate = true;   // real weather for the month (data/climate.json)
  bool liveWx = false; int liveDay = 0, liveHour = 14;   // live forecast (Open-Meteo): day offset from today (-1 yesterday .. 6) and local start hour
  int seasonRaces = 6, crewMode = 0, gfx = 1;   // gfx: graphics quality 0 low .. 2 high (default medium);   // crewMode: 0 full crew, 1 double-handed, 2 solo
  bool autoQ = true; int rscale = 0;            // automatic quality (lowers resolution/effects when frames run slow); render scale 0: 100%, 1: 75%, 2: 50%
  std::string courseType = "wl", teamCourse = "dig_n", startFlag = "P"; bool scp = false, protests = true; int teamSize = 3;
  void load(); void save() const;
};
struct SeasonData {  // a club series: low-point scoring, one discard from race 4
  bool active = false; std::string boat; int port = 0, planned = 6;
  std::vector<std::string> names;              // sail numbers, index = boat id in every race
  std::vector<std::vector<int>> points;        // points[race][boat]
  void load(); void save() const; void reset(const std::string& boat, int port, int planned);
  std::vector<std::pair<int, double>> standings() const;  // (boat id, net points) sorted
};

class Game {
 public:
  bool init();  // GL context must be current
  void frame(double dt, int w, int h, float uiScale);
  void key(int vk, bool down, bool repeat);
  void focusLost();
  UI ui;
  bool wantQuit = false, toggleFullscreen = false;
 private:
  enum class St { Boot, Menu, Help, Loading, Play, Paused, Results } st = St::Boot, helpBack = St::Menu;
  int bootStep = 0; std::string bootMsg = "Loading charts...";
  World world; Camera cam;
  std::unique_ptr<Sim> sim; SimConfig lastCfg; bool haveLast = false;
  MenuCfg mc; std::vector<int> venueOrder; SeasonData season; int menuTab = 0; bool seasonScored = false;
  int sailSel = 0;   // selected sail control (Z/X), adjusted with , and .
  int assistSide = 1; std::string coachText; double coachT = 0, padLookT = 0;
  bool keys[256] = {};
  double acc = 0, timeScale = 1, menuT = 0, wall = 0;
  bool autopilot = false; bool hasHold = false; double helmHold = 0, manualTrimT = -1e9;
  struct Maneuver { bool on = false; double target = 0; int dir = 1; } man;
  enum Cam { Chase, Helm, Top } camMode = Chase;
  double camYaw = 0, camPitch = 0.28, camDist = 1, lookYaw = 0, lookPitch = -0.05; bool camInit = false; double csx = 0, csy = 0, csz = 0;
  bool showLay = true, gustView = false, bigMap = false;
  bool showPerf = false; int autoDrop = 0; double aqSlow = 0, aqFast = 0, aqHold = 0, aqWait = 12, aqSinceUp = 1e9;   // F3 overlay; automatic quality state
  void autoQuality(double dt); void drawPerf();
  // chart
  ChartRaster raster; struct { bool follow = true; double cx = 0, cz = 0, span = 22000; } cv; bool chartDrag = false; float dragX = 0, dragY = 0;
  bool viewDrag = false; float vdx = 0, vdy = 0;
  double shoalT = -99, finishWall = -1; bool resultsShown = false;
  int loadingFrames = 0;

  SimConfig resolve();
  void startRace(const SimConfig& c);
  void toMenu();
  void stepSim(double dt);
  void playerInput(Boat& b, double dt);
  void startManeuver(Boat& b);
  void toast(const std::string& t, const std::string& kind = "tip");
  void setWarp(int d);
  void updateCamera(double dt, int w, int h);
  void menuCamera(int w, int h);
  void handleEvents();
  void audio();
  // drawing
  void drawMenu(); void drawHelp(); void drawHUD(double dt); void drawPause(); void drawResults(); void drawBoot();
  void drawChart(Rect r, bool big);
  void drawDial(float cx, float cy, float R);
  void drawFlag(float x, float y, float w, float h, const std::string& f);
  float drawFlags(float x, float y, float h);
  void updateCoach(double dt);
  void scoreSeason();
  void padInput(double dt);
  void sailControlInput(Boat& b, double dt);
  // weather forecast drawn from the climatology for the selected venue, month and time of day
  Env::Forecast fc; std::string fcKey; void refreshForecast(bool force);
  // live forecast for the selected venue (liveweather.cpp); liveIndex() = hour index of the chosen day and start time, or -1
  Env::Timeline liveTl; bool liveReady(); int liveIndex(); int livePort() const; float drawLiveStrip(float x, float y, float w);
  void syncRegion(bool gl = true);
  int regionSeen = -1;
  Rect panel(float w, float h);
  Rect chartRect() const;
};

}  // namespace lfx

#include "game.h"
#include "perf.h"
#include "liveweather.h"
#include "audio.h"
#include "depth.h"
#include "env.h"
#include "geo.h"
#include "pad.h"
#include "json.hpp"
#include <chrono>
#include <cstdio>
#include <fstream>
#include <map>

namespace lfx {
using json = nlohmann::json;

// ---------------- palette ----------------
static const Col C_PANEL = rgba(0x0b1722, 0.86f), C_PANEL2 = rgba(0x0b1722, 0.72f), C_LINE = rgba(0x2c4153), C_TXT = rgba(0xe9eef2), C_DIM = rgba(0x9fb0bd),
                 C_ACC = rgba(0xf2a03d), C_BLUE = rgba(0x5aa9e6), C_BAD = rgba(0xe5484d), C_GOOD = rgba(0x3cc47c), C_WARN = rgba(0xf2c94c);

static std::string fmt(const char* f, double v) { char b[64]; std::snprintf(b, 64, f, v); return b; }
static std::string pad3(double deg) { char b[8]; std::snprintf(b, 8, "%03d", (int)std::lround(wrap360(deg)) % 360); return b; }

static const std::map<std::string, std::string> VENUE_INFO = {
    {"Cayuga Lake", "Finger Lakes dinghy country: a 60 km glacial trench, steep shores, and wind that funnels up and down the lake."},
    {"Lake Ontario", "Big open water. Long fetch builds real waves in a breeze; the land heats up on summer afternoons and bends the gradient wind near shore."},
    {"Lake Erie", "Shallow and quick to build steep chop. Racing off Buffalo at the head of the Niagara River."},
};
static const std::map<std::string, double> AUTO_WIND = {{"Lake Ontario", 240}, {"Lake Erie", 240}, {"Cayuga Lake", 190}, {"Seneca Lake", 190}, {"Keuka Lake", 200}, {"Canandaigua Lake", 190},
                                                        {"Skaneateles Lake", 185}, {"Owasco Lake", 190}, {"Oneida Lake", 260}, {"Chautauqua Lake", 230}, {"Lake Simcoe", 250},
                                                        {"Lake Champlain", 190}, {"Lake George", 200}};
static const char* LAKE_ORDER[] = {"Lake Ontario", "Cayuga Lake", "Seneca Lake", "Keuka Lake", "Canandaigua Lake", "Skaneateles Lake", "Owasco Lake", "Lake Erie", "Oneida Lake", "Chautauqua Lake", "Lake George", "Lake Champlain", "Lake Simcoe"};
static const char* DIRS[] = {"Typical for venue", "N (000)", "NE (045)", "E (090)", "SE (135)", "S (180)", "SW (225)", "W (270)", "NW (315)", "Random"};
static const double CLEN[] = {0.55, 0.8, 1.15}; static const char* CLEN_N[] = {"Short", "Medium", "Long"};
static const double TOD[] = {14, 10, 18.5, 12, 20.3, 22}; static const char* TOD_N[] = {"Afternoon", "Morning", "Evening", "Midday", "Sunset", "Night"}; static const int NTOD = 6;
static const char* MODES[] = {"buoy", "season", "distance", "trial", "free", "match", "team"}; static const char* MODE_N[] = {"Buoy", "Season", "Distance", "Trial", "Free", "Match", "Team"};
static const int NMODES = 7;
static const char* CTYPES[] = {"wl", "wlo", "wlg", "wlog", "tri", "trap_o", "trap_i"}; static const char* CTYPE_N[] = {"Windward-leeward", "W-L, offset mark", "W-L, leeward gate", "W-L, offset + gate", "Triangle", "Trapezoid outer", "Trapezoid inner"};
static const char* FLAGS[] = {"P", "I", "Z", "U", "black"}; static const char* FLAG_N[] = {"P flag", "I flag (round an end)", "Z flag (20% penalty)", "U flag (UFD)", "Black flag (BFD)"};
static const double WARPS[] = {1, 2, 4, 8, 16, 32, 60};

// ---------------- settings ----------------
void MenuCfg::load() {
  std::string s; try { s = readFile(userPath("settings.json")); } catch (...) { return; } if (s.empty()) return;
  try {
    json j = json::parse(s);
    mode = j.value("mode", mode); boat = j.value("boat", boat); season = j.value("season", season); distanceRace = j.value("distanceRace", distanceRace);
    port = j.value("port", port); windDir = j.value("windDir", windDir); tws = j.value("tws", tws); gust = j.value("gust", gust); shift = j.value("shift", shift);
    fleet = j.value("fleet", fleet); skill = j.value("skill", skill); clen = j.value("clen", clen); laps = j.value("laps", laps); tod = j.value("tod", tod);
    rules = j.value("rules", rules); twoTurns = j.value("twoTurns", twoTurns); aTrim = j.value("aTrim", aTrim); aHike = j.value("aHike", aHike); aHelm = j.value("aHelm", aHelm); aLay = j.value("aLay", aLay);
    aiWatch = j.value("aiWatch", aiWatch); aiSteer = j.value("aiSteer", aiSteer); aiTactics = j.value("aiTactics", aiTactics); aiStart = j.value("aiStart", aiStart); coach = j.value("coach", coach);
    seaBreeze = j.value("seaBreeze", seaBreeze); front = j.value("front", front); mixed = j.value("mixed", mixed); seasonRaces = j.value("seasonRaces", seasonRaces); crewMode = j.value("crewMode", crewMode); climate = j.value("climate", climate); 
    courseType = j.value("courseType", courseType); teamCourse = j.value("teamCourse", teamCourse); startFlag = j.value("startFlag", startFlag); scp = j.value("scp", scp); protests = j.value("protests", protests); teamSize = j.value("teamSize", teamSize);
    gfx = std::max(0, std::min(2, j.value("gfx2", gfx))); autoQ = j.value("autoQ", autoQ); rscale = std::max(0, std::min(2, j.value("rscale", rscale)));   // ("gfx" was the old key, default High: not carried over)
    liveWx = j.value("liveWx", liveWx); liveDay = j.value("liveDay", liveDay); liveHour = j.value("liveHour", liveHour);
    liveDay = std::max(-1, std::min(6, liveDay)); liveHour = std::max(0, std::min(23, liveHour));
    if (tod < 0 || tod >= NTOD) tod = 0;
  } catch (...) {}
}
void MenuCfg::save() const {
  json j = {{"mode", mode}, {"boat", boat}, {"season", season}, {"distanceRace", distanceRace}, {"port", port}, {"windDir", windDir}, {"tws", tws}, {"gust", gust}, {"shift", shift},
            {"fleet", fleet}, {"skill", skill}, {"clen", clen}, {"laps", laps}, {"tod", tod}, {"rules", rules}, {"twoTurns", twoTurns}, {"aTrim", aTrim}, {"aHike", aHike}, {"aHelm", aHelm}, {"aLay", aLay},
            {"aiWatch", aiWatch}, {"aiSteer", aiSteer}, {"aiTactics", aiTactics}, {"aiStart", aiStart}, {"coach", coach}, {"seaBreeze", seaBreeze}, {"front", front}, {"mixed", mixed}, {"seasonRaces", seasonRaces}, {"crewMode", crewMode}, {"climate", climate},
            {"courseType", courseType}, {"teamCourse", teamCourse}, {"startFlag", startFlag}, {"scp", scp}, {"protests", protests}, {"teamSize", teamSize}, {"gfx2", gfx}, {"autoQ", autoQ}, {"rscale", rscale}, {"liveWx", liveWx}, {"liveDay", liveDay}, {"liveHour", liveHour}};
  std::ofstream f(userPath("settings.json")); f << j.dump(1);
}

// ---------------- season series ----------------
void SeasonData::load() {
  std::string s; try { s = readFile(userPath("season.json")); } catch (...) { return; } if (s.empty()) return;
  try {
    json j = json::parse(s); active = j.value("active", false); boat = j.value("boat", std::string()); port = j.value("port", 0); planned = j.value("planned", 6);
    names = j.value("names", std::vector<std::string>()); points = j.value("points", std::vector<std::vector<int>>());
  } catch (...) { active = false; }
}
void SeasonData::save() const {
  json j = {{"active", active}, {"boat", boat}, {"port", port}, {"planned", planned}, {"names", names}, {"points", points}};
  std::ofstream f(userPath("season.json")); f << j.dump(1);
}
void SeasonData::reset(const std::string& b, int p, int n) { active = true; boat = b; port = p; planned = n; names.clear(); points.clear(); save(); }
std::vector<std::pair<int, double>> SeasonData::standings() const {
  std::vector<std::pair<int, double>> r;
  for (size_t i = 0; i < names.size(); i++) {
    std::vector<int> ps; for (auto& race : points) if (i < race.size()) ps.push_back(race[i]);
    double tot = 0; for (int x : ps) tot += x;
    if (ps.size() >= 4) tot -= *std::max_element(ps.begin(), ps.end());  // one discard
    r.push_back({(int)i, tot});
  }
  std::sort(r.begin(), r.end(), [](auto& a, auto& b) { return a.second < b.second; });
  return r;
}

// ---------------- boot ----------------
bool Game::init() {
  if (!ui.init()) return false;
  return true;
}
void Game::drawBoot() {
  ui.rect({0, 0, (float)ui.W, (float)ui.H}, rgba(0x0b1722));
  float S = ui.S, cx = ui.W / 2.f, cy = ui.H / 2.f;
  ui.text(cx, cy - 60 * S, "Lake Effect Regatta", 46, C_TXT, 1, true);
  ui.text(cx, cy + 10 * S, bootMsg, 18, C_DIM, 1);
}

// ---------------- frame ----------------
void Game::frame(double dt, int w, int h, float uiScale) {
  wall += dt;
  ui.S = std::max(0.6f, std::min(uiScale, std::min(w / 1060.f, h / 700.f)));
  glViewport(0, 0, w, h);
  glClearColor(0.79f, 0.84f, 0.87f, 1); glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
  if (st == St::Boot) {
    ui.begin(w, h, ui.S); drawBoot(); ui.end();
    if (bootStep == 1) {
      bool ok = false; try { ok = Geo::load(dataPath("world.json")); } catch (...) { ok = false; }
      if (!ok) { bootMsg = "Could not read data/world.json. Keep the data folder next to LakeEffectRegatta.exe."; bootStep = 99; return; }
      bool dok = Depth::load(dataPath("depth"));
      if (!dok) bootMsg = "Survey depth data missing: using estimated depths.";
      Env::init(); Env::loadClimate(dataPath("climate.json")); loadPolars(dataPath("polars.json"));
      mc.load(); season.load();
      if (mc.port < 0 || mc.port >= (int)Geo::ports.size()) { mc.port = 0; for (size_t i = 0; i < Geo::ports.size(); i++) if (Geo::ports[i].name == "Ithaca Yacht Club") mc.port = (int)i; }
      for (const char* lk : LAKE_ORDER) for (size_t i = 0; i < Geo::ports.size(); i++) if (Geo::ports[i].lake == lk) venueOrder.push_back((int)i);
      for (size_t i = 0; i < Geo::ports.size(); i++) if (std::find(venueOrder.begin(), venueOrder.end(), (int)i) == venueOrder.end()) venueOrder.push_back((int)i);
      showLay = mc.aLay;
      syncRegion(false);
      bootMsg = "Building the shoreline...";
    } else if (bootStep == 2) {
      if (!world.init()) { bootMsg = "OpenGL shader setup failed."; bootStep = 99; return; }
      world.setLakeColors(Geo::ports[mc.port].lake); world.initTerrain(Env::foliage(mc.season)); world.setSun(40, 205, 0xc9d6df);
      Audio::start();
      st = St::Menu;
    }
    if (bootStep < 99) bootStep++;
    return;
  }
  if (st == St::Loading) {
    ui.begin(w, h, ui.S); drawBoot(); ui.end();
    if (++loadingFrames >= 2) startRace(lastCfg);
    return;
  }
  padInput(dt);
  // simulation
  autoQuality(dt);
  if (st == St::Play && sim) { stepSim(dt); handleEvents(); audio(); updateCoach(dt); }
  else { Audio::setBeds(0, 600, 0, 0); Audio::setBeds2(0, 600, 0, 900); Audio::ratchet(0); Audio::setRain(0); }
  // time-of-day light, squalls
  if (sim) world.setSky(Env::skyAt(sim->t, cam.x, cam.z), Env::squallAt(cam.x, cam.z, sim->t));
  else if (mc.liveWx && liveReady() && liveIndex() >= 0) { Env::S.dayOfYear = Env::dayOfYearDate(liveTl.time[liveIndex()]); Env::Sky k = Env::sky(mc.liveHour); k.cloud = liveTl.h[liveIndex()].cloud; world.setSky(k, 0); }
  else { Env::S.dayOfYear = Env::dayOfYear(mc.season); world.setSky(Env::sky(TOD[std::max(0, std::min(NTOD - 1, mc.tod))]), 0); }
  // 3D
  bool helm = false;
  { static const float RS[3] = {1.0f, 0.75f, 0.5f}; world.quality = mc.gfx; world.renderScale = RS[std::max(0, std::min(2, mc.rscale))]; world.autoDrop = mc.autoQ ? autoDrop : 0; Perf::info.autoQ = mc.autoQ; }
  world.beginScene(w, h);
  if (sim && st != St::Menu && st != St::Help) {
    updateCamera(dt, w, h); helm = camMode == Helm;
    { Perf::Scope ps(Perf::C_TERRAIN); world.updateTerrain(cam.x, cam.z, st == St::Play ? 3 : 2, false); }
    world.draw(cam, sim.get(), sim->t, helm, showLay, gustView);
  } else if (st == St::Help && sim) {
    updateCamera(dt, w, h); world.draw(cam, sim.get(), sim->t, camMode == Helm, showLay, gustView);
  } else {
    menuT += dt; menuCamera(w, h);
    { Perf::Scope ps(Perf::C_TERRAIN); world.updateTerrain(cam.x, cam.z, 4, false); }
    world.draw(cam, nullptr, menuT, false, false, false);
  }
  world.endScene();
  // 2D
  Perf::Scope uiScope(Perf::C_UI); Perf::gpuBegin(Perf::G_UI);
  ui.begin(w, h, ui.S);
  switch (st) {
    case St::Menu: drawMenu(); break;
    case St::Help: drawHelp(); break;
    case St::Play: drawHUD(dt); break;
    case St::Paused: drawHUD(0); drawPause(); break;
    case St::Results: drawHUD(0); drawResults(); break;
    default: break;
  }
  // 3D view mouse look (only when no widget/chart took the mouse)
  if (st == St::Play) {
    Rect cr = chartRect();
    if (ui.in.pressed && !ui.mouseUsed && !cr.has(ui.in.mx, ui.in.my)) { viewDrag = true; vdx = ui.in.mx; vdy = ui.in.my; }
    if (!ui.in.down) viewDrag = false;
    if (viewDrag) {
      float dx = ui.in.mx - vdx, dy = ui.in.my - vdy; vdx = ui.in.mx; vdy = ui.in.my;
      if (camMode == Helm) { lookYaw -= dx * 0.004; lookPitch = clampd(lookPitch - dy * 0.003, -0.9, 0.9); }
      else { camYaw -= dx * 0.005; camPitch = clampd(camPitch + dy * 0.004, 0.03, 1.45); }
    }
    if (ui.in.wheel != 0 && !cr.has(ui.in.mx, ui.in.my)) camDist = clampd(camDist * std::exp(-ui.in.wheel * 0.12), 0.25, camMode == Top ? 40 : 12);
  }
  if (showPerf) drawPerf();
  ui.end();
  Perf::gpuEnd();
  ui.in.endFrame();
}

// ---------------- race setup ----------------
SimConfig Game::resolve() {
  SimConfig c; c.mode = mc.mode == "season" ? "buoy" : mc.mode; c.boat = mc.boat; int port = mc.port;
  if (mc.mode == "season") {
    if (!season.active || season.boat != mc.boat || season.port != mc.port || season.points.size() >= (size_t)season.planned) season.reset(mc.boat, mc.port, mc.seasonRaces);
    c.boat = season.boat; port = season.port;
  }
  c.seaBreeze = mc.seaBreeze; c.front = mc.front; c.mixed = mc.mixed && mc.mode != "trial" && mc.mode != "free";
  c.crewMode = mc.crewMode;
  syncRegion();
  const DistanceRace* dr = nullptr;
  if (c.mode == "distance") { for (auto& d : distanceRaces()) if (d.id == mc.distanceRace) dr = &d; if (!dr) dr = &distanceRaces()[0]; for (size_t i = 0; i < Geo::ports.size(); i++) if (Geo::ports[i].name == dr->port) port = (int)i; }
  const std::string& lake = Geo::ports[port].lake;
  double twd;
  if (mc.windDir == 0) {   // typical for the venue: the month's real direction frequencies when we have them
    auto it = AUTO_WIND.find(lake); twd = (it == AUTO_WIND.end() ? 240 : it->second) + (frand() - 0.5) * 30;
    double lat = Geo::ports[port].lat, lon = Geo::ports[port].lon;
    Env::Forecast d = Env::drawForecast(Env::regionFor(lake, lat, lon), Env::monthOf(mc.season), TOD[std::max(0, std::min(NTOD - 1, mc.tod))], 1.3, (uint32_t)(frand() * 4e9));
    if (d.valid) twd = d.twd;
  }
  else if (mc.windDir == 9) twd = frand() * 360;
  else twd = (mc.windDir - 1) * 45;
  if (dr && mc.windDir == 0) {
    V2 a = Geo::toXZ(dr->pts.front().first, dr->pts.front().second), b = Geo::toXZ(dr->pts.back().first, dr->pts.back().second);
    double brg = std::atan2(b.x - a.x, -(b.z - a.z)) * R2D; twd = brg + 70 + frand() * 60;
  }
  c.port = port; c.tws = mc.tws; c.twd = wrap360(twd); c.gustiness = mc.gust; c.shiftiness = mc.shift;
  c.fleet = (c.mode == "trial" || c.mode == "free") ? 0 : (int)mc.fleet; c.skill = mc.skill; c.laps = mc.laps; c.courseScale = CLEN[std::max(0, std::min(2, mc.clen))];
  c.rules = mc.rules; c.penaltyTurns = mc.twoTurns ? 2 : 1;
  c.seqLen = c.mode == "distance" ? 120 : (boatSpec(c.boat).isDinghy() || boatSpec(c.boat).isCat()) && mc.startFlag == "P" ? 120 : 180;
  c.courseType = c.mode == "team" ? mc.teamCourse : mc.courseType; c.startFlag = mc.startFlag; c.penaltyKind = mc.scp ? "scp" : "turns"; c.protests = mc.protests; c.teamSize = mc.teamSize;
  if (c.mode == "match" || c.mode == "team") { c.mixed = false; c.penaltyKind = "turns"; c.penaltyTurns = 1; c.startFlag = c.mode == "match" ? "P" : c.startFlag; }
  if (dr) c.distanceRace = dr->id;
  c.season = mc.season; c.tod = TOD[std::max(0, std::min(NTOD - 1, mc.tod))];
  bool liveUsed = false;
  if (mc.liveWx && liveReady() && liveIndex() >= 0) {   // the real forecast for the chosen day and start time
    static const char* M3[] = {"jan", "feb", "mar", "apr", "may", "jun", "jul", "aug", "sep", "oct", "nov", "dec"};
    int idx = liveIndex(); const Env::WxHour& w = liveTl.h[idx];
    c.live = true; c.liveIdx = idx; c.tod = mc.liveHour; c.front = false; c.climate = false;
    c.season = M3[std::max(0, std::min(11, std::atoi(liveTl.time[idx].substr(5, 2).c_str()) - 1))];
    c.tws = w.tws / KN; c.twd = w.twd;
    Env::live = liveTl; liveUsed = true;
  }
  if ((mc.climate || mc.liveWx) && !liveUsed) {   // real weather for the month: the forecast shown in the menu (also the fallback when the live forecast is not available)
    refreshForecast(false);
    if (fc.valid) {
      c.climate = true; c.tws = fc.tws; c.gustiness = fc.gust; c.shiftiness = fc.shift; c.front = fc.front || fc.storm;
      if (mc.windDir == 0) c.twd = fc.twd;
      Env::forecast = fc;
      fcKey.clear();   // the next race gets a new day's weather
    }
  }
  return c;
}
int Game::livePort() const {
  int port = mc.port;
  if (mc.mode == "distance") for (auto& d : distanceRaces()) if (d.id == mc.distanceRace) for (size_t i = 0; i < Geo::ports.size(); i++) if (Geo::ports[i].name == d.port) port = (int)i;
  return port >= 0 && port < (int)Geo::ports.size() ? port : -1;
}
// Ask for (or pick up) the forecast for the selected venue. Never blocks: the download runs on a worker thread.
bool Game::liveReady() {
  int port = livePort(); if (port < 0) return false;
  const Port& P = Geo::ports[port];
  if (!Live::matches(P.lat, P.lon)) { liveTl = Env::Timeline(); Live::request(P.lat, P.lon); }
  if (Live::state() == Live::State::Ready) { if (!liveTl.valid) Live::result(liveTl); return liveTl.valid; }
  liveTl = Env::Timeline(); return false;
}
int Game::liveIndex() {
  if (!liveTl.valid) return -1;
  return liveTl.indexOf(Live::localDate(liveTl.utcOffset, mc.liveDay), mc.liveHour);
}
static const char* compass8(double d) { static const char* N[] = {"N", "NE", "E", "SE", "S", "SW", "W", "NW"}; return N[(int)std::floor(wrap360(d + 22.5) / 45) % 8]; }
// The chosen day hour by hour: wind arrows (pointing the way the wind blows) on speed bars with gust ticks, cloud and
// rain marks above, the start hour highlighted. Returns the height used.
float Game::drawLiveStrip(float x, float y, float w) {
  float S = ui.S; int i0 = liveTl.indexOf(Live::localDate(liveTl.utcOffset, mc.liveDay), 0); if (i0 < 0) return 0;
  float cwid = w / 24, H = 96 * S, base = y + H - 16 * S; double mx = 6;
  for (int h = 0; h < 24 && i0 + h < (int)liveTl.h.size(); h++) mx = std::max(mx, liveTl.h[i0 + h].gust / KN);
  mx = std::ceil(mx / 5) * 5; float barH = 46 * S;
  ui.roundRect({x - 4 * S, y - 4 * S, w + 8 * S, H + 8 * S}, 6 * S, rgba(0x0b1722, 0.55f));
  for (int h = 0; h < 24 && i0 + h < (int)liveTl.h.size(); h++) {
    const Env::WxHour& a = liveTl.h[i0 + h]; float cx = x + (h + 0.5f) * cwid; bool sel = h == mc.liveHour;
    Rect cell{x + h * cwid, y, cwid, H};
    if (sel) ui.rect(cell, rgba(0xf2a03d, 0.22f));
    if (ui.hot(cell) && ui.in.pressed && !ui.mouseUsed) { mc.liveHour = h; ui.mouseUsed = true; }
    // sky: cloud cover as a grey pill, rain as blue drops, thunder as a yellow mark
    float sy = y + 8 * S;
    if (a.thunder()) ui.tri(cx - 3 * S, sy - 5 * S, cx + 3 * S, sy - 1 * S, cx - 1 * S, sy + 6 * S, C_WARN);
    else if (a.cloud > 0.15) ui.roundRect({cx - 5 * S, sy - 3 * S, 10 * S, 6 * S}, 3 * S, rgba(0xc7d0d8, (float)(0.25 + 0.7 * a.cloud)));
    else ui.circle(cx, sy, 3.2f * S, h >= 6 && h <= 19 ? C_WARN : rgba(0x8fa3b5), 12);
    if (a.rain > 0.1) for (int k = 0; k < (a.rain > 2 ? 3 : a.rain > 0.6 ? 2 : 1); k++) ui.line(cx - 4 * S + k * 4 * S, sy + 7 * S, cx - 5.5f * S + k * 4 * S, sy + 12 * S, 1.3f * S, C_BLUE);
    if (a.vis < 1500) ui.line(cx - 5 * S, sy + 9 * S, cx + 5 * S, sy + 9 * S, 1.5f * S, rgba(0xc7d0d8, 0.8f));
    // wind: bar to the mean speed, tick at the gust
    float bh = (float)(a.tws / KN / mx) * barH, gh = (float)(a.gust / KN / mx) * barH;
    Col wc = a.tws / KN < 6 ? rgba(0x6f8ea6) : a.tws / KN < 16 ? C_GOOD : a.tws / KN < 24 ? C_ACC : C_BAD;
    ui.rect({cx - cwid * 0.3f, base - bh, cwid * 0.6f, bh}, wc); ui.rect({cx - cwid * 0.3f, base - gh, cwid * 0.6f, 1.5f * S}, C_TXT);
    // arrow just above the gust tick, pointing where the wind is going
    double ar = (a.twd + 180) * D2R; float ax = (float)std::sin(ar), az = (float)-std::cos(ar), ay = base - gh - 9 * S, L = 5.5f * S;
    ui.line(cx - ax * L, ay - az * L, cx + ax * L, ay + az * L, 1.4f * S, C_TXT);
    ui.tri(cx + ax * L, ay + az * L, cx + ax * L * 0.2f - az * L * 0.55f, ay + az * L * 0.2f + ax * L * 0.55f, cx + ax * L * 0.2f + az * L * 0.55f, ay + az * L * 0.2f - ax * L * 0.55f, C_TXT);
    if (h % 3 == 0) ui.text(cx, base + 2 * S, fmt("%02.0f", h), 10, sel ? C_ACC : C_DIM, 1);
  }
  ui.text(x + w, y - 2 * S, fmt("%.0f kn", mx), 10, C_DIM, 2);
  return H + 10 * S;
}
void Game::refreshForecast(bool force) {
  int port = mc.port; bool dist = mc.mode == "distance";
  if (dist) for (auto& d : distanceRaces()) if (d.id == mc.distanceRace) for (size_t i = 0; i < Geo::ports.size(); i++) if (Geo::ports[i].name == d.port) port = (int)i;
  if (port < 0 || port >= (int)Geo::ports.size()) return;
  const Port& P = Geo::ports[port];
  double tod = TOD[std::max(0, std::min(NTOD - 1, mc.tod))];
  std::string key = std::to_string(port) + "|" + mc.season + "|" + std::to_string(mc.tod) + "|" + (dist ? "d" : "b");
  if (!force && key == fcKey && fc.valid) return;
  double lat = P.lat, lon = P.lon;
  int reg = Env::regionFor(P.lake, lat, lon);
  fc = Env::drawForecast(reg, Env::monthOf(mc.season), tod, dist ? 10 : mc.mode == "free" ? 2 : 1.3, (uint32_t)(frand() * 4e9));
  fcKey = key;
}
void Game::startRace(const SimConfig& c) {
  aqHold = 0; aqSlow = 0; aqFast = 0;
  lastCfg = c; haveLast = true; loadingFrames = 0;
  world.clearRace(); sim.reset();
  try { sim = std::make_unique<Sim>(c); } catch (std::exception& e) { sim.reset(); st = St::Menu; bootMsg = e.what(); return; }
  if (Geo::regionVersion() != regionSeen) { regionSeen = Geo::regionVersion(); world.regionChanged(); }
  Boat& p = *sim->player;
  int lk = Geo::lakeAt(p.x, p.z);
  world.setLakeColors(lk >= 0 && lk < (int)Geo::lakes.size() ? Geo::lakes[lk].name : Geo::ports[c.port].lake);
  world.initTerrain(Env::foliage(c.season));
  double az = c.tod < 12 ? 110 : c.tod < 16 ? 205 : 265, el = c.tod < 12 ? 32 : c.tod < 16 ? 52 : 12;
  world.setSun(el, az, c.tod > 18 ? 0xe3c9b0 : 0xc9d6df);
  world.updateTerrain(p.x, p.z, 0, true);
  world.setupRace(sim.get());
  if (!p.ai) p.ai = new AIController(&p, sim.get(), 1.0);   // the player's own AI: helpers, coach and autopilot
  assistSide = p.tack(); coachText.clear(); seasonScored = false;
  timeScale = 1; autopilot = mc.aiWatch; hasHold = false; man.on = false; manualTrimT = -1e9; acc = 0;
  camYaw = 0; camPitch = 0.25; camDist = 1; lookYaw = 0; lookPitch = -0.05; camInit = false;
  showLay = mc.aLay; bigMap = false; cv.follow = true; finishWall = -1; resultsShown = false; shoalT = -99;
  st = St::Play;
}
// Keep the geography region in step with the venue / race picked in the menu (the world outside the Great Lakes is built on demand)
void Game::syncRegion(bool gl) {
  int pi = mc.port; const DistanceRace* dr = nullptr;
  if (mc.mode == "distance") for (auto& d : distanceRaces()) if (d.id == mc.distanceRace) { dr = &d; for (size_t i = 0; i < Geo::ports.size(); i++) if (Geo::ports[i].name == d.port) pi = (int)i; }
  if (mc.mode == "season" && season.active) pi = season.port;
  Geo::regionFor(pi, dr ? &dr->pts : nullptr, dr ? dr->lake : std::string());
  if (Geo::regionVersion() != regionSeen) {
    regionSeen = Geo::regionVersion();
    if (gl) { world.regionChanged(); world.setLakeColors(Geo::ports[pi].lake); world.initTerrain(mc.season); }
  }
  if (gl) world.setVenue(pi);   // mapped buildings, roads and land use around the venue in view
}
void Game::toMenu() {
  world.clearRace(); sim.reset(); st = St::Menu;
  syncRegion();
  world.setLakeColors(Geo::ports[mc.port].lake); world.initTerrain(Env::foliage(mc.season)); world.setSun(40, 205, 0xc9d6df);
}
void Game::toast(const std::string& t, const std::string& kind) { if (sim) sim->msg(t, kind); }

// ---------------- input ----------------
void Game::focusLost() { for (auto& k : keys) k = false; ui.in.down = false; }
void Game::key(int vk, bool down, bool repeat) {
  if (vk >= 0 && vk < 256) keys[vk] = down;
  if (!down || repeat) return;
  if (vk == K_F11) { toggleFullscreen = true; return; }
  if (vk == K_F3) { showPerf = !showPerf; if (!showPerf) Perf::writeLog(userPath("perf.log")); return; }
  switch (st) {
    case St::Menu:
      if (vk == 0x0D) { mc.save(); lastCfg = resolve(); st = St::Loading; loadingFrames = 0; bootMsg = "Building the shoreline..."; }
      else if (vk == K_F1) { helpBack = St::Menu; st = St::Help; }
      return;
    case St::Help: if (vk == K_ESC || vk == 0x0D) st = helpBack; return;
    case St::Paused: if (vk == K_ESC || vk == 'P') st = St::Play; return;
    case St::Results: if (vk == K_ESC) toMenu(); return;
    case St::Play: break;
    default: return;
  }
  if (!sim) return;
  Boat& b = *sim->player;
  switch (vk) {
    case K_ESC: case 'P': st = St::Paused; break;
    case 'C': camMode = camMode == Chase ? Helm : camMode == Helm ? Top : Chase; break;
    case '1': camMode = Chase; break; case '2': camMode = Helm; break; case '3': camMode = Top; break;
    case 'M': bigMap = !bigMap; if (bigMap) { cv.follow = true; cv.span = sim->course && sim->course->type == "distance" ? 60000 : 9000; } break;
    case 'F': if (bigMap) cv.follow = true; break;
    case 'L': showLay = !showLay; break;
    case 'G': gustView = !gustView; toast(gustView ? "Gust view on - darker water is more wind" : "Gust view off"); break;
    case 'T': mc.aTrim = !mc.aTrim; toast(mc.aTrim ? "Auto-trim on" : std::string("Auto-trim off - trim with W/S") + (b.spec->jib.present ? " and Q/E" : "")); break;
    case 'Y': if (sim->course) sim->playerProtest(); break;
    case 'V': if (sim->course && b.race.started) sim->playerTakePenalty(); break;
    case 'K': if (b.spec->kite.present) { b.kiteUp = !b.kiteUp; toast(b.kiteUp ? "Hoisting spinnaker" : "Dropping spinnaker"); } break;
    case 'O':
      autopilot = !autopilot;
      if (autopilot) { if (!b.ai) b.ai = new AIController(&b, sim.get(), 1.0); }
      toast(autopilot ? "Autopilot on - the AI is sailing your boat" : "Autopilot off - you have the helm"); break;
    case K_SPACE: if (mc.aiSteer && !mc.aiTactics && b.ai) { assistSide = -b.tack(); b.ai->forceManeuver(); } else startManeuver(b); break;
    case K_RBRACKET: setWarp(1); break; case K_LBRACKET: setWarp(-1); break;
    case 'R': if (b.capsized) { b.righting(); toast("Righting the boat..."); } break;
    case 'Z': case 'X': {   // pick a sail control
      auto items = sailControlItems(b); if (items.empty()) break;
      sailSel = ((sailSel + (vk == 'X' ? 1 : -1)) % (int)items.size() + (int)items.size()) % (int)items.size();
      auto& it = items[sailSel]; char m[120]; std::snprintf(m, 120, "%s: %.0f%%   , ease  . pull  N = trim assist", it.name, (*it.v - it.lo) / (it.hi - it.lo) * 100); toast(m); break;
    }
    case 'N': b.manualControls = false; toast("Sail controls back on the trim assist"); break;
  }
}
// sail controls held with , and . (or Back + D-pad up/down on a gamepad)
void Game::sailControlInput(Boat& b, double dt) {
  const Pad::State& pad = Pad::state();
  double d = (keys[0xBE] ? 1 : 0) - (keys[0xBC] ? 1 : 0);
  if (pad.connected && pad.down(Pad::BACK)) d += (pad.down(Pad::DPAD_UP) ? 1 : 0) - (pad.down(Pad::DPAD_DOWN) ? 1 : 0);
  if (d == 0) return;
  auto items = sailControlItems(b); if (items.empty()) return;
  sailSel = std::min(sailSel, (int)items.size() - 1); auto& it = items[sailSel];
  if (!b.manualControls) { b.manualControls = true; toast("Sail controls: yours now (N gives them back to the trim assist)"); }
  double before = *it.v; *it.v = clampd(*it.v + d * 0.45 * (it.hi - it.lo) / 2 * dt, it.lo, it.hi);
  if (std::floor(before * 10) != std::floor(*it.v * 10)) { char m[120]; std::snprintf(m, 120, "%s %.0f%% (%s)", it.name, (*it.v - it.lo) / (it.hi - it.lo) * 100, d > 0 ? it.pullWord : it.easeWord); toast(m); }
}
void Game::setWarp(int d) {
  double mx = sim->cfg.mode == "distance" ? 60 : sim->cfg.mode == "free" ? 32 : 4;
  int i = 0; for (int k = 0; k < 7; k++) if (WARPS[k] == timeScale) i = k;
  i = std::max(0, std::min(6, i + d)); timeScale = std::min(WARPS[i], mx);
  if (timeScale > 4 && !autopilot) toast("Tip: press O for autopilot while time-warping");
}
void Game::startManeuver(Boat& b) {
  double twd = b.twdW, twa = wrapPi(twd * D2R - b.psi) * R2D;
  man.on = true; man.target = wrap360(twd + twa) * D2R; man.dir = std::fabs(twa) < 90 ? (int)sgn(twa) : -(int)sgn(twa); if (!man.dir) man.dir = 1;
  hasHold = false;
}
void Game::playerInput(Boat& b, double dt) {
  AIController* ai = b.ai;
  if (ai) ai->tactics(dt);   // the plan is always kept current: helpers and the coach read it
  bool startHelp = mc.aiStart && !b.race.started && sim->course;
  if ((autopilot || startHelp) && ai) { ai->helm(dt); ai->trim(dt); return; }
  const BoatSpec& S = *b.spec; double maxR = S.rudder.maxAngle * D2R;
  const Pad::State& pad = Pad::state();
  double steer = (keys[K_RIGHT] || keys['D'] ? 1 : 0) - (keys[K_LEFT] || keys['A'] ? 1 : 0);
  if (pad.connected && std::fabs(pad.lx) > 0.05) steer += pad.lx;
  if (keys[K_SHIFT]) steer *= 0.35;
  steer = clampd(steer, -1, 1);
  if (steer != 0) {
    man.on = false; hasHold = false; b.rudder += clampd(steer * maxR - b.rudder, -1.6 * dt, 1.6 * dt);
    assistSide = b.tack();
  } else if (ai && mc.aiTactics) {
    ai->helm(dt);                                        // the AI chooses the course, tacks and gybes
  } else if (ai && mc.aiSteer && !man.on) {
    double ta = std::fabs(b.twa()) * R2D;
    if (ta > 75 && ta < 125) { if (!hasHold) { hasHold = true; helmHold = b.psi; } ai->useTwa = false; ai->wantHdg = helmHold; }
    else { hasHold = false; ai->holdAngle(assistSide); }
    ai->helm(dt);                                        // target speed angles on the tack you choose (Space to change)
  } else if (man.on) {
    double err = wrapPi(man.target - b.psi);
    if (sgn(err) != man.dir && std::fabs(err) > 0.4) err = man.dir * (2 * PI - std::fabs(err));
    double want = clampd(err * 1.4 - b.r * 1.2, -maxR * 0.7, maxR * 0.7) * (b.u < 0 ? -1 : 1);
    b.rudder += clampd(want - b.rudder, -1.5 * dt, 1.5 * dt);
    if (std::fabs(err) < 4 * D2R) { man.on = false; hasHold = true; helmHold = b.psi; assistSide = b.tack(); }
  } else if (mc.aHelm) {
    if (!hasHold) { hasHold = true; helmHold = b.psi; }
    double err = wrapPi(helmHold - b.psi), sp = std::max(0.6, std::fabs(b.u));
    double want = clampd(err * clampd(2 / sp, 0.3, 1.8) - b.r * clampd(2.5 / sp, 0.4, 2.2), -maxR * 0.6, maxR * 0.6);
    b.rudder += clampd(want - b.rudder, -1.2 * dt, 1.2 * dt);
  } else b.rudder += clampd(-b.rudder, -0.8 * dt, 0.8 * dt);
  double sh = (keys[K_DOWN] || keys['S'] ? 1 : 0) - (keys[K_UP] || keys['W'] ? 1 : 0), jsh = (keys['E'] ? 1 : 0) - (keys['Q'] ? 1 : 0);
  if (pad.connected) { double tr = pad.lt - pad.rt; if (std::fabs(tr) < 0.08) tr = 0; if (pad.down(Pad::BACK)) jsh += tr; else sh += tr; }
  if (sh != 0 || jsh != 0) {
    manualTrimT = sim->t;
    if (mc.aTrim) { mc.aTrim = false; toast("Auto-trim off - the sheets stay where you set them (T turns it back on)"); }
  }
  if (sh != 0) b.mainSheet = clampd(b.mainSheet + sh * 0.32 * dt, 0, 1);
  if (jsh != 0) b.jibSheet = clampd(b.jibSheet + jsh * 0.32 * dt, 0, 1);
  if (mc.aTrim && sim->t - manualTrimT > 4) b.autoTrim(dt, b.heelTarget());
  bool hikeOut = keys['R'] || (pad.connected && pad.down(Pad::RB)), hikeIn = (keys['F'] && !bigMap) || (pad.connected && pad.down(Pad::LB));
  if (hikeOut && !b.capsized) b.hike = clampd(b.hike + 0.8 * dt, 0, 1);
  else if (hikeIn) b.hike = clampd(b.hike - 0.8 * dt, 0, 1);
  else if (mc.aHike) b.autoHike(dt, b.heelTarget(), 0.035);   // human reaction: puffs heel the boat before you hike harder
  b.autoBoard(dt);
  sailControlInput(b, dt);
  if (ai && (mc.aiTactics) && S.hasKite()) b.kiteUp = ai->wantKite && std::fabs(b.twa()) * R2D > 65;
}

// gamepad: buttons that act once per press (continuous controls are read in playerInput)
void Game::padInput(double dt) {
  const Pad::State& p = Pad::poll(dt);
  if (!p.connected) return;
  if (st == St::Menu) { if (p.hit(Pad::START) || p.hit(Pad::A)) key(0x0D, true, false), key(0x0D, false, false); return; }
  if (st == St::Paused || st == St::Help) { if (p.hit(Pad::START) || p.hit(Pad::B)) { st = st == St::Help ? helpBack : St::Play; } return; }
  if (st == St::Results) { if (p.hit(Pad::A)) st = St::Play; if (p.hit(Pad::B)) toMenu(); return; }
  if (st != St::Play || !sim) return;
  auto tap = [&](int vk) { key(vk, true, false); key(vk, false, false); };
  if (p.hit(Pad::START)) tap('P');
  if (p.hit(Pad::A)) tap(K_SPACE);
  if (p.hit(Pad::B)) tap('K');
  if (p.hit(Pad::X)) tap('O');
  if (p.hit(Pad::Y)) tap('C');
  if (p.hit(Pad::LTHUMB)) tap('M');   // chart on the left-stick click (Back is the modifier for the jib sheet and sail controls)
  if (p.down(Pad::BACK)) {   // Back held: D-pad left/right picks a sail control, up/down adjusts it (in sailControlInput)
    if (p.hit(Pad::DPAD_LEFT)) tap('Z');
    if (p.hit(Pad::DPAD_RIGHT)) tap('X');
  } else {
    if (p.hit(Pad::DPAD_UP)) setWarp(1);
    if (p.hit(Pad::DPAD_DOWN)) setWarp(-1);
    if (p.hit(Pad::DPAD_LEFT)) tap('L');
    if (p.hit(Pad::DPAD_RIGHT)) tap('G');
  }
  if (p.hit(Pad::RB) && sim->player->capsized) tap('R');
  if (std::fabs(p.rx) > 0.1 || std::fabs(p.ry) > 0.1) {  // right stick looks around / orbits
    if (camMode == Helm) { lookYaw -= p.rx * dt * 1.6; lookPitch = clampd(lookPitch + p.ry * dt * 1.0, -0.9, 0.9); }
    else { camYaw -= p.rx * dt * 1.8; camPitch = clampd(camPitch - p.ry * dt * 1.2, 0.03, 1.45); }
  }
  if (p.hit(Pad::RTHUMB)) { lookYaw = 0; lookPitch = -0.05; camYaw = 0; }
}

// Coach: one short hint at a time from the AI's view of your race
void Game::updateCoach(double dt) {
  coachT -= dt; if (coachT > 0 || !sim) return; coachT = 0.5;
  coachText.clear();
  Boat& b = *sim->player; AIController* ai = b.ai; if (!mc.coach || !ai || autopilot) return;
  const BoatSpec& S = *b.spec; double ta = std::fabs(b.twa()) * R2D, rc = sim->raceClock();
  // 1. rules: someone we must keep clear of on a collision course
  for (auto& op : sim->boats) {
    Boat* o = op.get(); if (o == &b || o->race.finished) continue;
    double dx = o->x - b.x, dz = o->z - b.z, d = std::hypot(dx, dz); if (d > S.loa * 8 + 30) continue;
    V2 f = b.fwd(), of = o->fwd(); double rvx = of.x * o->u - f.x * b.u, rvz = of.z * o->u - f.z * b.u, rv2 = rvx * rvx + rvz * rvz + 1e-6;
    double tc = -(dx * rvx + dz * rvz) / rv2; if (tc < 0 || tc > 15) continue;
    double cpa = std::hypot(dx + rvx * tc, dz + rvz * tc); if (cpa > (S.loa + o->spec->loa) * 0.6 + 2) continue;
    auto g = sim->whoKeepsClear(&b, o);
    if (g.first == &b) { std::string r = g.second.substr(g.second.find(" - ") + 3); coachText = "Keep clear of " + o->sailNo + " (" + r + ")"; return; }
  }
  // 2. the start
  if (sim->course && !b.race.started) {
    if (rc < 0 && sim->cfg.mode == "match" && rc < -70) { coachText = "Match pre-start: " + (ai->reason.empty() ? std::string("enter at your end, then get on the opponent's tail") : ai->reason); return; }
    if (rc < 0 && rc > -60 && sim->startFlag != "P" && sim->lineSide(b) > -S.loa * 2) { coachText = "Flag start (" + sim->startFlag + "): keep your bow behind the line until the gun"; return; }
    if (rc < 0) {
      double early = ai->startTimeLeft - ai->startEta;
      if (ai->mode == "go" || ai->startTimeLeft < 40) {
        if (early > 6) coachText = fmt("Early by %.0f s: ease the sheets and slow down", early);
        else if (early < -2) coachText = fmt("Late by %.0f s: sheet in and go for the line", -early);
        else coachText = "On time: build speed and hit the line at the gun";
      } else coachText = "Pre-start: hold a few lengths below the line and watch the clock";
    } else coachText = b.race.ocs ? "You're over: dip back below the line" : "Cross the start line";
    return;
  }
  // 3. tactics
  if ((ai->mode == "beat" || ai->mode == "run") && ai->planSide != b.tack() && !ai->reason.empty()) { coachText = ai->reason; return; }
  if (!ai->reason.empty() && ai->reason.find("layline") != std::string::npos && ai->planSide != b.tack()) { coachText = ai->reason; return; }
  // 3b. the wind coming down the course: look upwind along our own track for the next puff or lull (the puff field drifts
  //     downwind, so sample it where the boat will be, when it will be there) and say what it will do to the wind angle
  if (b.race.started || !sim->course) {
    double t = sim->t, gs = Env::S.gustiness, g0 = Env::gustAt(b.x, b.z, t) * gs; V2 f = b.fwd(), sd = b.stb();
    double vx = f.x * b.u + sd.x * b.v, vz = f.z * b.u + sd.z * b.v, best = 0, bt = 0;
    for (double tau = 4; tau <= 30; tau += 2) {
      double g = Env::gustAt(b.x + vx * tau, b.z + vz * tau, t + tau) * gs, d = (g - g0) * 0.65;   // change in wind speed, as a fraction (Env::windAt)
      if (std::fabs(d) > std::fabs(best) + 0.03 || (bt == 0 && std::fabs(d) > 0.1)) { best = d; bt = tau; if (std::fabs(d) > 0.14) break; }
    }
    if (bt > 0 && std::fabs(best) > 0.1) {
      double kn = best * b.twsW / KN, veer = Env::S.puffVeer * best / 0.65;   // deg clockwise in a puff (northern hemisphere), backing in a lull
      // which side has more of it when it arrives
      double gl = Env::gustAt(b.x + vx * bt - sd.x * 40, b.z + vz * bt - sd.z * 40, t + bt), gr = Env::gustAt(b.x + vx * bt + sd.x * 40, b.z + vz * bt + sd.z * 40, t + bt);
      std::string side = std::fabs(gl - gr) * gs < 0.06 ? "" : ((gl > gr) == (best > 0) ? ", more to port" : ", more to starboard");
      std::string shift; if (ta < 75 && std::fabs(veer) > 1.5) shift = ((veer > 0) == (b.tack() > 0)) ? " - expect a lift" : " - expect a header";
      char buf[160];
      if (best > 0) std::snprintf(buf, 160, "Puff in %.0f s (+%.0f kn%s)%s: %s", bt, std::max(1.0, kn), side.c_str(), shift.c_str(), ta < 75 ? "hike, feather up, ease if overpowered" : "bear away with it and ride it");
      else std::snprintf(buf, 160, "Lull in %.0f s (%.0f kn%s)%s: %s", bt, std::min(-1.0, kn), side.c_str(), shift.c_str(), ta < 75 ? "ease a touch, foot for speed, weight in" : "head up to keep the apparent wind");
      coachText = buf; return;
    }
  }
  // 4. spinnaker
  if (S.hasKite() && !mc.aiTactics) {
    if (ai->wantKite && !b.kiteUp && ta > 80) { coachText = "Hoist the spinnaker (K)"; return; }
    if (!ai->wantKite && b.kiteUp) { coachText = "Drop the spinnaker (K)"; return; }
  }
  // 5. angles and trim
  if (ta < 80) {
    if (ta < ai->upAngle() - 5 && b.u > 0.3) { coachText = "Pinching: bear away a few degrees for speed"; return; }
    if (ta > ai->upAngle() + 8 && ai->mode == "beat") { coachText = "Sailing low: head up to the close-hauled angle"; return; }
  } else if (ta > 120 && ai->mode == "run") {
    if (std::fabs(ta - ai->dnAngle()) > 12) { coachText = ta < ai->dnAngle() ? "Too high downwind: bear away for VMG" : "Too low downwind: head up a little for speed"; return; }
  }
  if (!mc.aTrim || sim->t - manualTrimT < 4) {
    if (b.alphaMain > 28 && b.mainSheet < 0.95) { coachText = "Main is stalled: ease the sheet (S)"; return; }
    if (b.alphaMain < 4 && b.u > 0.3) { coachText = "Main is luffing: trim in (W)"; return; }
  }
  double heel = std::fabs(b.phi) * R2D;
  if (S.isDinghy() && heel > b.heelTarget() + 12 && !mc.aHike) { coachText = "Heeling too much: hike out (R) or ease the main"; return; }
}

// The simulation advances by exactly the time of the frame being drawn, in equal sub-steps no longer than 1/60 s. (It used to
// take fixed 1/60 s steps from an accumulator: on a 144 or 240 Hz display most frames then showed no movement and every
// third or fourth showed a full step - judder.)
void Game::stepSim(double dt) {
  Perf::Scope ps(Perf::C_SIM);
  acc += dt * timeScale;
  double maxStep = timeScale > 8 ? 1.0 / 30 : 1.0 / 60; int maxN = timeScale > 8 ? 400 : 120;
  if (acc < 5e-4) return;                                    // (absurdly high frame rates: gather at least half a millisecond)
  int n = (int)std::ceil(acc / maxStep - 1e-9); if (n > maxN) { n = maxN; acc = n * maxStep; }   // cannot keep up: let time slip
  double step = acc / n; acc = 0;
  auto in = [this](Boat& b, double d) { playerInput(b, d); };
  for (int i = 0; i < n; i++) sim->step(step, in);
}
// Automatic quality: when frames run slow for a couple of seconds, lower the 3D resolution and then the effects, a notch at a
// time; when there is clearly room again, climb back slowly (and more reluctantly each time a climb had to be undone).
void Game::autoQuality(double dt) {
  Perf::gpuOn = showPerf || mc.autoQ;
  if (!mc.autoQ) { autoDrop = 0; aqSlow = aqFast = 0; return; }
  if (st != St::Play || !sim || dt <= 0) return;
  aqHold += dt; aqSinceUp += dt; if (aqHold < 2.5) return;                  // let a change (or a fresh race) settle first
  double ms = Perf::avgFrameMs(), gpu = Perf::gpuTotalMs(), cpu = Perf::cpuTotalMs();
  if (ms > 20.5) aqSlow += dt; else aqSlow = std::max(0.0, aqSlow - dt * 2);
  // room to climb: the measured work fits a 60 Hz frame with a third to spare (the frame time itself says little under vsync)
  bool room = ms < 18.5 && cpu < 7 && (gpu >= 0 ? gpu < 7.5 : ms < 12);
  if (room) aqFast += dt; else aqFast = 0;
  if (aqSlow > 2 && autoDrop < 5) { autoDrop++; aqSlow = 0; aqFast = 0; aqHold = 0; if (aqSinceUp < 20) aqWait = std::min(180.0, aqWait * 2); }
  else if (aqFast > aqWait && autoDrop > 0) { autoDrop--; aqFast = 0; aqHold = 0; aqSinceUp = 0; }
}
void Game::drawPerf() {
  float S = ui.S; auto L = Perf::lines(); float w = 0; for (auto& l : L) w = std::max(w, ui.textWidth(l, 12));
  float x = 12 * S, y = ui.H * 0.5f - (L.size() * 17 + 14) * S * 0.5f;
  ui.rect({x, y, w + 20 * S, (L.size() * 17 + 14) * S}, rgba(0x05090d, 0.78f));
  for (size_t i = 0; i < L.size(); i++) ui.text(x + 10 * S, y + (8 + i * 17) * S, L[i], 12, i == 0 ? rgba(0xffe08a) : C_TXT);
}
void Game::handleEvents() {
  for (auto& e : sim->events) {
    if (e.type == "horn") Audio::horn(e.flag);
    else if (e.type == "mark") { Audio::blip(880); Audio::blip(1320, 0.18f); }
    else if (e.type == "finish" || e.type == "recall") Audio::horn(false);
    else if (e.type == "whistle") { Audio::blip(2400, 0.4f, 1, 0.08f); Pad::rumble(0.3f, 0.1f, 0.15); }
    else if (e.type == "bump") { Audio::blip(90, 0.2f, 2, 0.3f); Pad::rumble(0.6f, 0.6f, 0.25); }
  }
  sim->events.clear();
}
void Game::audio() {
  Boat& b = *sim->player;
  float wind = (float)std::min(0.5, std::pow(b.aws / 12, 2) * 0.4), water = (float)std::min(0.6, std::fabs(b.u) / 6 * 0.5);
  float luff = (b.alphaMain < 3 ? 1.f : 0.f) * (float)std::min(1.0, b.aws / 6) * 0.3f;
  Audio::setBeds(wind, (float)(400 + b.aws * 40), water, luff);
  // bow wash rises in pitch and level with speed; rigging whistles in a breeze on bigger rigs
  const BoatSpec& S = *b.spec; double vh = std::max(1.0, 1.25 * std::sqrt(S.lwl)), sl = clampd(std::fabs(b.u) / vh, 0, 1.5);
  float wash = (float)std::min(0.55, sl * sl * 0.45 + b.planing * 0.15), rig = (float)clampd((b.aws - 9) / 10, 0, 1) * (S.isDinghy() ? 0.25f : 0.6f);
  Audio::setBeds2(wash, (float)(350 + sl * 900), rig, (float)(700 + b.aws * 35));
  // hull slap: the bow meeting a rising wave face
  { static double lastBow = 0, lastT = -1, cool = 0; double t = sim->t; V2 f = b.fwd();
    double bh = Env::waveHeight(b.x + f.x * S.loa * 0.45, b.z + f.z * S.loa * 0.45, t), dtt = t - lastT;
    if (lastT >= 0 && dtt > 0 && dtt < 0.5) { double rise = (bh - lastBow) / dtt; cool -= dtt;
      if (rise > 0.35 && cool <= 0 && std::fabs(b.u) > 1.0) { Audio::slap((float)clampd(rise * 0.4 * std::sqrt(std::fabs(b.u) / 3), 0.15, 1)); cool = 0.6; } }
    lastBow = bh; lastT = t; }
  // ratchet blocks / winches clicking while trimming in
  { static double lm = -1, lj = -1, lt = -1; double t = sim->t, d = t - lt; float rate = 0;
    if (lt >= 0 && d > 0 && d < 0.5) { double in = std::max(0.0, (lm - b.mainSheet) / d) + std::max(0.0, (lj - b.jibSheet) / d); rate = (float)std::min(40.0, in * (S.isDinghy() ? 60 : 120)); if (rate < 3) rate = 0; }
    Audio::ratchet(rate); lm = b.mainSheet; lj = b.jibSheet; lt = t; }
  // weather: rain on the water and deck, thunder arriving after the flash, fog signals
  { static int lastFlash = 0; static double hornT = -1e9;
    Audio::setRain(world.wx.rainCam);
    if (world.wx.flashSerial != lastFlash) { lastFlash = world.wx.flashSerial; Audio::thunder((float)clampd(1.15 - world.wx.flashDist / 16000.0, 0.12, 1.0), (float)(world.wx.flashDist / 343.0)); }
    double vis = Env::visibility(b.x, b.z, sim->t);
    if (vis < 1800 && (sim->t - hornT > 55 || sim->t < hornT)) { hornT = sim->t; Audio::fogHorn(); }   // one prolonged blast about every minute, as a vessel under sail's neighbours would
  }
}

// ---------------- cameras ----------------
static Mat4 transpose3(const Mat4& m) { Mat4 r = Mat4::identity(); for (int i = 0; i < 3; i++) for (int j = 0; j < 3; j++) r.m[i * 4 + j] = m.m[j * 4 + i]; return r; }
void Game::updateCamera(double dt, int w, int h) {
  Boat& b = *sim->player; const BoatSpec& S = *b.spec; float fov = 55;
  if (camMode == Helm) {
    int side = b.mainSide ? b.mainSide : b.tack(); double hikeX = S.hikeMin + (S.hikeMax - S.hikeMin) * b.hike;
    Vec3 local{(float)(side * std::max(0.2, std::min(S.beam / 2 + 0.15, hikeX + 0.1))), (float)(S.freeboard + (S.isDinghy() ? 0.62 : 0.95)), (float)(std::fabs(S.eyeX) + 0.1)};
    double heave = Env::waveHeight(b.x, b.z, sim->t), sink = S.tc * 0.15;
    double roll = b.capsized ? -sgn(b.phi) * 1.45 : -b.phi;
    Mat4 pose = poseMatrix(0, (float)(heave - sink), 0, (float)-b.psi, 0, (float)roll);
    Vec3 o = pose.xform(local);
    cam.x = b.x + o.x; cam.y = o.y; cam.z = b.z + o.z;
    Mat4 R = Mat4::rotY((float)(-b.psi + lookYaw)) * Mat4::rotX((float)lookPitch) * Mat4::rotZ((float)(roll * 0.35));
    cam.viewRot = transpose3(R); fov = 62; camInit = false;   // roughly what the eye takes in without turning the head
  } else if (camMode == Top) {
    double hh = 80 * camDist * std::sqrt(S.loa / 4);
    cam.x = b.x; cam.y = hh; cam.z = b.z;
    cam.viewRot = Mat4::lookAt({0, 0, 0}, {0, -1, 0}, {0, 0, -1}); fov = 55; camInit = false;
  } else {
    double d = (S.loa * 3.2 + 6) * camDist, ty = S.mastHeight * 0.35;
    double wx = b.x - std::sin(b.psi - camYaw) * d * std::cos(camPitch), wy = ty + d * std::sin(camPitch), wz = b.z + std::cos(b.psi - camYaw) * d * std::cos(camPitch);
    if (!camInit || std::hypot(csx - wx, csz - wz) > 150) { csx = wx; csy = wy; csz = wz; camInit = true; }
    double k = 1 - std::exp(-dt * 4); csx += (wx - csx) * k; csy += (wy - csy) * k; csz += (wz - csz) * k;
    cam.x = csx; cam.z = csz; cam.y = std::max(csy, 1.2);
    double ground = Geo::elevation(cam.x, cam.z).h; if (ground > 0) cam.y = std::max(cam.y, ground + 3);
    cam.viewRot = Mat4::lookAt({0, 0, 0}, {(float)(b.x - cam.x), (float)(ty - cam.y), (float)(b.z - cam.z)}, {0, 1, 0});
  }
  cam.fov = fov; cam.aspect = (float)w / std::max(1, h);
  cam.proj = Mat4::perspective((float)(fov * D2R), cam.aspect, 0.3f, 400000.f);
}
void Game::menuCamera(int w, int h) {
  int pi = mc.port;
  if (mc.mode == "distance") for (auto& d : distanceRaces()) if (d.id == mc.distanceRace) for (size_t i = 0; i < Geo::ports.size(); i++) if (Geo::ports[i].name == d.port) pi = (int)i;
  const Port& p = Geo::ports[pi];
  double a = menuT * 0.03;
  cam.x = p.lx + std::sin(a) * 900; cam.y = 140; cam.z = p.lz + std::cos(a) * 900;
  cam.viewRot = Mat4::lookAt({0, 0, 0}, {(float)(p.lx - cam.x), (float)-cam.y, (float)(p.lz - cam.z)}, {0, 1, 0});
  cam.aspect = (float)w / std::max(1, h); cam.proj = Mat4::perspective((float)(60 * D2R), cam.aspect, 0.3f, 400000.f);
}

// ---------------- menu ----------------
Rect Game::panel(float w, float h) {
  float S = ui.S; Rect r{(ui.W - w * S) / 2, (ui.H - h * S) / 2, w * S, h * S};
  ui.roundRect(r, 12 * S, C_PANEL); return r;
}
static const char* level(double x) { return x < 0.2 ? "Steady" : x < 0.45 ? "Light" : x < 0.7 ? "Moderate" : "Heavy"; }
void Game::drawMenu() {
  float S = ui.S; Rect P = panel(1000, 660);
  float x0 = P.x + 28 * S, y0 = P.y + 22 * S, cw = 450 * S, x1 = P.x + 522 * S;
  bool changed = false;
  ui.text(x0, y0, "Lake Effect Regatta", 30, C_TXT, 0, true);
  ui.text(x0, y0 + 40 * S, "Sail and race the Great Lakes, the Niagara River and the Finger Lakes", 13, C_DIM);
  // modes
  for (int i = 0; i < NMODES; i++) {
    Rect r{x0 + i * 65 * S, y0 + 72 * S, 61 * S, 34 * S};
    if (ui.button(r, MODE_N[i], mc.mode == MODES[i])) { mc.mode = MODES[i]; changed = true; }
  }
  bool dist = mc.mode == "distance";
  ui.text(x0, y0 + 122 * S, dist ? "Race" : "Venue", 13, C_DIM, 0, true);
  Rect sel{x0, y0 + 142 * S, cw, 34 * S};
  std::string note;
  if (dist) {
    auto& R = distanceRaces(); int i = 0; for (size_t k = 0; k < R.size(); k++) if (R[k].id == mc.distanceRace) i = (int)k;
    int d = ui.selector(sel, R[i].name + "  (" + R[i].lake + ")");
    if (d) { i = (i + d + (int)R.size()) % (int)R.size(); mc.distanceRace = R[i].id; changed = true; }
    note = R[i].desc;
  } else {
    int vi = 0; for (size_t k = 0; k < venueOrder.size(); k++) if (venueOrder[k] == mc.port) vi = (int)k;
    const Port& p = Geo::ports[mc.port];
    int d = ui.selector(sel, p.name + " - " + p.place);
    if (d) { vi = (vi + d + (int)venueOrder.size()) % (int)venueOrder.size(); mc.port = venueOrder[vi]; changed = true; world.setLakeColors(Geo::ports[mc.port].lake); }
    const Port& q = Geo::ports[mc.port];
    auto it = VENUE_INFO.find(q.lake);
    note = !q.desc.empty() ? q.desc : q.lake + ". " + (it != VENUE_INFO.end() ? it->second : std::string("A sheltered inland lake for dinghy racing."));
    if (q.name.find("Youngstown") != std::string::npos || q.name.find("Niagara") != std::string::npos) note += " The lower Niagara River runs north at up to 2 knots past the club and out into the lake.";
  }
  if (mc.mode == "season") {
    bool same = season.active && season.boat == mc.boat && season.port == mc.port && season.points.size() < (size_t)season.planned;
    if (same && !season.points.empty()) {
      auto stg = season.standings(); std::string line = "Series after " + std::to_string(season.points.size()) + " of " + std::to_string(season.planned) + " races:  ";
      for (size_t k = 0; k < stg.size() && k < 4; k++) { int id = stg[k].first; line += std::to_string(k + 1) + ". " + (id == 0 ? std::string("You") : season.names[id]) + fmt(" %.0f", stg[k].second) + (k < 3 ? "   " : ""); }
      note = line;
    } else note = "A " + std::to_string(mc.seasonRaces) + "-race club series with this boat at this venue, the same fleet each race. Low-point scoring with one discard after four races.";
  }
  ui.wrapText({x0, y0 + 188 * S, cw, 80 * S}, note, 13, C_DIM);
  if (!bootMsg.empty() && bootMsg != "Building the shoreline...") ui.wrapText({x0, y0 + 262 * S, cw, 20 * S}, bootMsg, 12, C_WARN);
  // boats: class group tabs, then a class selector with description and particulars
  ui.text(x0, y0 + 290 * S, "Boat", 13, C_DIM, 0, true);
  {
    static const char* GROUPS[] = {"dinghy", "keelboat", "bigboat", "offshore", "multihull"};
    static const char* GROUP_N[] = {"Dinghies", "Keelboats", "Big boats", "Offshore", "Multihull"};
    const BoatSpec& cur = boatSpec(mc.boat);
    if (mc.boat != cur.id) mc.boat = cur.id;  // store canonical ids (old saves used dinghy/sportboat/cruiser)
    for (int g = 0; g < 5; g++) {
      float gw = (cw + 6 * S) / 5;
      Rect r{x0 + g * gw, y0 + 308 * S, gw - 6 * S, 30 * S};
      if (ui.button(r, GROUP_N[g], cur.group == GROUPS[g])) {
        for (auto& id : boatIds()) if (boatSpec(id).group == GROUPS[g]) { if (cur.group != GROUPS[g]) { mc.boat = id; changed = true; } break; }
      }
    }
    std::vector<std::string> inGroup; for (auto& id : boatIds()) if (boatSpec(id).group == boatSpec(mc.boat).group) inGroup.push_back(id);
    int bi = 0; for (size_t k = 0; k < inGroup.size(); k++) if (inGroup[k] == mc.boat) bi = (int)k;
    const BoatSpec& B = boatSpec(mc.boat);
    int d = ui.selector({x0, y0 + 346 * S, cw, 34 * S}, B.name + "   (" + std::to_string(bi + 1) + "/" + std::to_string(inGroup.size()) + ")");
    if (d) { bi = (bi + d + (int)inGroup.size()) % (int)inGroup.size(); mc.boat = inGroup[bi]; changed = true; }
    const BoatSpec& C = boatSpec(mc.boat);
    Rect card{x0, y0 + 388 * S, cw, 150 * S};
    ui.roundRect(card, 8 * S, rgba(0x1d2f3e, 0.95f));
    ui.wrapText({card.x + 12 * S, card.y + 10 * S, card.w - 24 * S, 60 * S}, C.desc, 12, C_TXT, 1.3f);
    double area = C.main.area + (C.jib.present ? C.jib.area : 0);
    char l1[160], l2[160], l3[160];
    std::snprintf(l1, 160, "LOA %.2f m   beam %.2f m   draft %.2f m   crew %d", C.loa, C.beam, C.draft, C.crew);
    std::snprintf(l2, 160, "%s %.0f kg   sail %.1f m2%s%s", C.isDinghy() || C.isCat() ? "Hull" : "Displacement", C.boatMass, area,
                  C.kite.present ? (C.kiteType == "asym" ? "  + asym kite" : "  + spinnaker") : "",
                  C.waterBallast > 0 ? fmt("   water ballast 2x%.0f L", C.waterBallast).c_str() : C.foilArea > 0 ? "   lifting foils" : "");
    if (C.dpn > 0) std::snprintf(l3, 160, "Portsmouth D-PN %.1f%s", C.dpn, C.cal.rms >= 0 ? "" : "");
    else if (C.phrf != 0) std::snprintf(l3, 160, "PHRF %.0f   %s", C.phrf, C.gph > 0 ? ("ORC GPH " + fmt("%.0f", C.gph)).c_str() : "");
    else l3[0] = 0;
    ui.text(card.x + 12 * S, card.y + 78 * S, l1, 12, C_DIM);
    ui.text(card.x + 12 * S, card.y + 98 * S, l2, 12, C_DIM);
    ui.text(card.x + 12 * S, card.y + 118 * S, l3, 12, C_ACC);
  }
  // start
  float by = P.y + P.h - 70 * S;
  bool go = ui.button({x0, by, 180 * S, 46 * S}, "Set sail", false, true);
  if (ui.button({x0 + 192 * S, by, 120 * S, 46 * S}, "Controls")) { helpBack = St::Menu; st = St::Help; }
  if (ui.button({x0 + 324 * S, by, 100 * S, 46 * S}, "Quit")) wantQuit = true;
  ui.text(x0, by + 52 * S, "Enter to start  -  F11 full screen", 11, C_DIM);
  // right column
  float y = y0;
  auto header = [&](const char* t) { ui.text(x1, y, t, 15, C_ACC, 0, true); ui.rect({x1, y + 24 * S, cw, 1 * S}, C_LINE); y += 34 * S; };
  auto srow = [&](const char* lab, double& v, double lo, double hi, double st, const std::string& val, bool enabled = true) {
    ui.text(x1, y + 6 * S, lab, 13, enabled ? C_TXT : C_DIM);
    if (enabled && ui.slider({x1 + 150 * S, y, 220 * S, 30 * S}, v, lo, hi, st)) changed = true;
    ui.text(x1 + cw, y + 6 * S, val, 13, C_TXT, 2, true); y += 38 * S;
  };
  auto selRow = [&](const char* lab, const std::string& val) { ui.text(x1, y + 7 * S, lab, 13, C_TXT); int d = ui.selector({x1 + 150 * S, y, cw - 150 * S, 30 * S}, val); y += 38 * S; if (d) changed = true; return d; };
  {
    static const char* TABS[] = {"Conditions", "Race", "Helpers"};
    for (int k = 0; k < 3; k++) if (ui.button({x1 + k * 152 * S, y, 146 * S, 32 * S}, TABS[k], menuTab == k)) menuTab = k;
    y += 46 * S;
  }
  if (menuTab == 0) {
    {  // weather source: your own sliders, the venue's monthly climate, or the real forecast
      int src = mc.liveWx ? 2 : mc.climate ? 1 : 0; static const char* SRC[] = {"Custom", "Monthly climate", "Live forecast"};
      int d = selRow("Weather", SRC[src]);
      if (d) { src = (src + d + 3) % 3; mc.liveWx = src == 2; mc.climate = src >= 1; fcKey.clear(); }
    }
    if (mc.liveWx) {
      bool ready = liveReady(); Live::State lst = Live::state();
      static const char* DAYN[] = {"Yesterday", "Today", "Tomorrow", "In 2 days", "In 3 days", "In 4 days", "In 5 days", "In 6 days"};
      std::string dl = DAYN[mc.liveDay + 1]; if (ready) dl += "  (" + Live::localDate(liveTl.utcOffset, mc.liveDay).substr(5) + ")";
      { int d = selRow("Day", dl); if (d) mc.liveDay = (mc.liveDay + 1 + d + 8) % 8 - 1; }
      { int d = selRow("Start time", fmt("%02.0f:00", mc.liveHour) + (ready && mc.liveDay == 0 && mc.liveHour == Live::localHourNow(liveTl.utcOffset) ? "  (now)" : "")); if (d) mc.liveHour = (mc.liveHour + d + 24) % 24; }
      if (ui.checkbox({x1, y, 260 * S, 28 * S}, "Lake / sea breeze detail", mc.seaBreeze)) changed = true;
      if (ui.button({x1 + cw - 150 * S, y - 2 * S, 150 * S, 30 * S}, "Refresh", false, false, lst != Live::State::Loading)) { int lp = livePort(); if (lp >= 0) { liveTl = Env::Timeline(); Live::request(Geo::ports[lp].lat, Geo::ports[lp].lon, true); } }
      y += 40 * S;
      if (ready) {
        int idx = liveIndex();
        y += drawLiveStrip(x1, y, cw);
        if (idx >= 0) {
          const Env::WxHour& w = liveTl.h[idx];
          std::string t = fmt("%02.0f:00  ", mc.liveHour) + compass8(w.twd) + fmt(" %.0f kn", w.tws / KN) + fmt(", gusts %.0f", w.gust / KN) + fmt(".  %.0f C, ", w.temp) + Live::codeText(w.code);
          if (w.rain > 0.1) t += fmt(", rain %.1f mm/h", w.rain);
          if (w.vis < 5000) t += fmt(", visibility %.1f km", w.vis / 1000);
          if (!std::isnan(w.waveHs)) t += fmt(".  Sea %.1f m", w.waveHs);
          if (!std::isnan(w.sst)) t += fmt(", water %.0f C", w.sst);
          if (w.tws / KN < 3) t += ".  Very light: expect a slow race";
          if (w.gust / KN > 28) t += ".  Gale-force gusts";
          ui.wrapText({x1, y, cw, 40 * S}, t, 12, C_TXT); y += 40 * S;
        } else { ui.wrapText({x1, y, cw, 40 * S}, "That day is outside the forecast: the monthly climate will be used.", 12, C_WARN); y += 40 * S; }
        ui.wrapText({x1, y, cw, 60 * S}, std::string("Weather data by Open-Meteo.com (CC BY 4.0), downloaded ") + liveTl.fetched + (liveTl.cached ? " - offline copy" : "") + ". Only the venue's position is sent. The race follows the forecast hour by hour; hills, shores, puffs and shifts are added on the water. Click an hour to start then.", 11, C_DIM);
      } else if (lst == Live::State::Loading) {
        ui.wrapText({x1, y, cw, 40 * S}, "Fetching the forecast" + std::string(1 + (int)(wall * 2) % 3, '.'), 13, C_TXT); y += 30 * S;
        ui.wrapText({x1, y, cw, 40 * S}, "Weather data by Open-Meteo.com. Only the venue's position is sent.", 11, C_DIM);
      } else {
        std::string e = Live::error(); if (e.empty()) e = "No connection";
        ui.wrapText({x1, y, cw, 40 * S}, e + " - using the monthly climate instead.", 13, C_WARN); y += 44 * S;
        refreshForecast(false);
        if (fc.valid) ui.wrapText({x1, y, cw, 70 * S}, "Climate forecast - " + fc.summary, 12, C_TXT);
      }
    } else {
    { int m = Env::monthOf(mc.season); int d = selRow("Month", Env::monthName(m)); if (d) { static const char* M3[] = {"jan", "feb", "mar", "apr", "may", "jun", "jul", "aug", "sep", "oct", "nov", "dec"}; m = (m - 3 + d + 8) % 8 + 3; mc.season = M3[m]; } }   // April..November
    { int d = selRow("Time of day", TOD_N[mc.tod]); if (d) mc.tod = (mc.tod + d + NTOD) % NTOD; }
    { int d = selRow("Wind direction", DIRS[mc.windDir]); if (d) mc.windDir = (mc.windDir + d + 10) % 10; }
    if (mc.climate) {
      refreshForecast(false);
      if (ui.checkbox({x1, y, 220 * S, 28 * S}, "Lake / sea breeze", mc.seaBreeze)) changed = true;
      if (ui.button({x1 + cw - 150 * S, y - 2 * S, 150 * S, 30 * S}, "New forecast")) refreshForecast(true);
      y += 38 * S;
      ui.wrapText({x1, y, cw, 70 * S}, fc.valid ? "Forecast - " + fc.summary : "No climate data for this venue: using the sliders.", 12, C_TXT);
      y += 74 * S;
      ui.wrapText({x1, y, cw, 60 * S}, "Winds, gusts, fronts, thunderstorms, fog, water temperature and swell are drawn from the venue's real monthly climate. Cold spring water makes light, steady wind and strong lake breezes; warm autumn water under cold air makes it gusty, with November gales.", 11, C_DIM);
    } else {
      srow("Wind speed", mc.tws, 4, 25, 1, fmt("%.0f kn", mc.tws));
      srow("Gusts", mc.gust, 0, 1, 0.05, level(mc.gust));
      srow("Wind shifts", mc.shift, 0, 1, 0.05, level(mc.shift));
      if (ui.checkbox({x1, y, 220 * S, 28 * S}, "Afternoon lake breeze", mc.seaBreeze)) changed = true;
      if (ui.checkbox({x1 + 240 * S, y, 210 * S, 28 * S}, "A cold front passes", mc.front)) changed = true;
      y += 34 * S;
      ui.wrapText({x1, y, cw, 60 * S}, "The lake breeze fills in on warm afternoons and swings the wind onshore near the coast. A front brings a lull, then a sharp shift and a squall, then a steady north-westerly.", 11, C_DIM);
    }
    }
  } else if (menuTab == 1) {
    if (mc.mode == "free") ui.wrapText({x1, y, cw, 40 * S}, "Free sail has no race: explore the lake, the charts and the depths.", 13, C_DIM);
    else {
      bool trial = mc.mode == "trial", match = mc.mode == "match", team = mc.mode == "team";
      if (match) { ui.wrapText({x1, y, cw, 40 * S}, "Match racing: you (yellow) against one boat (blue), umpired. Enter at the port end of the line at the 4-minute signal, then fight for control.", 12, C_DIM); y += 44 * S; }
      else if (team) {
        ui.text(x1, y + 7 * S, "Teams", 13, C_TXT);
        int d = ui.selector({x1 + 150 * S, y, 160 * S, 30 * S}, std::to_string(mc.teamSize) + "v" + std::to_string(mc.teamSize)); if (d) { mc.teamSize = (mc.teamSize - 2 + d + 3) % 3 + 2; changed = true; }
        y += 38 * S;
      } else srow("Fleet", mc.fleet, 1, 14, 1, trial ? "solo" : fmt("%.0f boats", mc.fleet), !trial);
      srow("Opposition", mc.skill, 0.3, 1, 0.05, mc.skill < 0.5 ? "Novice" : mc.skill < 0.8 ? "Club" : mc.skill < 0.97 ? "National" : "Olympic", !trial);
      if (!dist) {
        ui.text(x1, y + 7 * S, "Course", 13, C_TXT);
        int d = ui.selector({x1 + 150 * S, y, 140 * S, 30 * S}, CLEN_N[mc.clen]); if (d) { mc.clen = (mc.clen + d + 3) % 3; changed = true; }
        ui.text(x1 + 304 * S, y + 7 * S, "Laps", 13, C_TXT);
        d = ui.selector({x1 + 350 * S, y, 100 * S, 30 * S}, std::to_string(mc.laps)); if (d) { mc.laps = (mc.laps - 1 + d + 3) % 3 + 1; changed = true; }
        y += 38 * S;
        if (!trial) {   // course shape and starting flag
          ui.text(x1, y + 7 * S, "Course type", 13, C_TXT);
          if (team) { int d2 = ui.selector({x1 + 150 * S, y, 300 * S, 30 * S}, mc.teamCourse == "dig_s" ? "Digital S (finish on the reach)" : "Digital N (finish upwind)"); if (d2) { mc.teamCourse = mc.teamCourse == "dig_s" ? "dig_n" : "dig_s"; changed = true; } }
          else {
            int n = match ? 3 : 7, ci = 0; for (int k = 0; k < 7; k++) if (mc.courseType == CTYPES[k]) ci = k;
            if (match && ci != 0 && ci != 2) ci = 0;
            int d2 = ui.selector({x1 + 150 * S, y, 300 * S, 30 * S}, CTYPE_N[ci]);
            if (d2) { ci = match ? (ci == 0 ? 2 : 0) : (ci + d2 + n) % n; mc.courseType = CTYPES[ci]; changed = true; }
          }
          y += 38 * S;
          if (!match) {
            int fi = 0; for (int k = 0; k < 5; k++) if (mc.startFlag == FLAGS[k]) fi = k;
            ui.text(x1, y + 7 * S, "Start flag", 13, C_TXT);
            int d3 = ui.selector({x1 + 150 * S, y, 300 * S, 30 * S}, FLAG_N[fi]); if (d3) { mc.startFlag = FLAGS[(fi + d3 + 5) % 5]; changed = true; }
            y += 38 * S;
          }
        }
      }
      if (ui.checkbox({x1, y, 220 * S, 28 * S}, "Racing rules & penalties", mc.rules)) changed = true;
      if (!match && !team && !mc.scp && ui.checkbox({x1 + 240 * S, y, 210 * S, 28 * S}, "Two-turns penalty", mc.twoTurns)) changed = true;
      y += 34 * S;
      if (!match && !team && !trial) {
        if (ui.checkbox({x1, y, 220 * S, 28 * S}, "Protests & hearing", mc.protests)) changed = true;
        bool sc = mc.scp; if (ui.checkbox({x1 + 240 * S, y, 210 * S, 28 * S}, "Scoring penalties", sc)) { mc.scp = sc; changed = true; }
        y += 34 * S;
        if (ui.checkbox({x1, y, 450 * S, 28 * S}, "Mixed fleet on handicap (PHRF / Portsmouth)", mc.mixed)) changed = true;
        y += 34 * S;
      }
      { const BoatSpec& cb = boatSpec(mc.boat);
        if (!cb.isDinghy() && !cb.isCat()) {
          static const char* CREW_N[] = {"Full crew", "Double-handed", "Solo"};
          ui.text(x1, y + 7 * S, "Crew", 13, C_TXT);
          int d = ui.selector({x1 + 150 * S, y, 200 * S, 30 * S}, CREW_N[mc.crewMode % 3]); if (d) { mc.crewMode = (mc.crewMode + d + 3) % 3; changed = true; }
          y += 38 * S;
        } }
      if (mc.mode == "season") {
        double nr = mc.seasonRaces; srow("Races in series", nr, 3, 10, 1, fmt("%.0f", nr)); mc.seasonRaces = (int)nr;
        if (ui.button({x1, y, 200 * S, 32 * S}, "Start a new series")) { season.reset(mc.boat, mc.port, mc.seasonRaces); changed = true; }
        y += 40 * S;
      }
    }
  } else {
    if (ui.checkbox({x1, y, 220 * S, 28 * S}, "Auto-trim sails", mc.aTrim)) changed = true;
    if (ui.checkbox({x1 + 240 * S, y, 210 * S, 28 * S}, "Auto-hike", mc.aHike)) changed = true;
    y += 32 * S;
    if (ui.checkbox({x1, y, 220 * S, 28 * S}, "Steady helm", mc.aHelm)) changed = true;
    if (ui.checkbox({x1 + 240 * S, y, 210 * S, 28 * S}, "Laylines", mc.aLay)) changed = true;
    y += 40 * S;
    ui.text(x1, y, "AI help for your boat", 13, C_ACC, 0, true); y += 26 * S;
    if (ui.checkbox({x1, y, 450 * S, 28 * S}, "AI sails my boat (watch; press O to take the helm)", mc.aiWatch)) changed = true; y += 32 * S;
    if (ui.checkbox({x1, y, 450 * S, 28 * S}, "AI steers to the best angles (you call the tacks)", mc.aiSteer)) changed = true; y += 32 * S;
    if (ui.checkbox({x1, y, 450 * S, 28 * S}, "AI tactics: it picks the tacks, gybes and laylines", mc.aiTactics)) changed = true; y += 32 * S;
    if (ui.checkbox({x1, y, 450 * S, 28 * S}, "AI handles the start, then hands over", mc.aiStart)) changed = true; y += 32 * S;
    if (ui.checkbox({x1, y, 450 * S, 28 * S}, "Coach hints on screen", mc.coach)) changed = true; y += 40 * S;
    { static const char* GQ[] = {"Low (fastest)", "Medium", "High"};
      ui.text(x1, y + 7 * S, "Graphics", 13, C_TXT);
      int d = ui.selector({x1 + 150 * S, y, 220 * S, 30 * S}, GQ[std::max(0, std::min(2, mc.gfx))]); if (d) { mc.gfx = (mc.gfx + d + 3) % 3; changed = true; }
      y += 36 * S;
      static const char* RSN[] = {"100%", "75%", "50% (fastest)"};
      ui.text(x1, y + 7 * S, "3D resolution", 13, C_TXT);
      d = ui.selector({x1 + 150 * S, y, 220 * S, 30 * S}, RSN[std::max(0, std::min(2, mc.rscale))]); if (d) { mc.rscale = (mc.rscale + d + 3) % 3; changed = true; }
      y += 34 * S;
      if (ui.checkbox({x1, y, 450 * S, 28 * S}, "Auto quality: ease off when frames run slow   (F3: performance)", mc.autoQ)) changed = true;
      y += 34 * S; }
  }
  ui.text(x1, P.y + P.h - 30 * S, "Depths: NOAA ENC charts, NOAA NCEI Great Lakes bathymetry, NYSDEC Seneca survey", 11, C_DIM);
  if (changed) { mc.save(); syncRegion(); }
  if (go) { mc.save(); bootMsg = "Building the shoreline..."; lastCfg = resolve(); st = St::Loading; loadingFrames = 0; }
}
void Game::drawHelp() {
  float S = ui.S; Rect P = panel(860, 680);
  float x = P.x + 30 * S, y = P.y + 24 * S;
  ui.text(x, y, "Controls", 30, C_TXT, 0, true); y += 44 * S;
  ui.text(x, y, "Keyboard. Drag with the mouse to look around, wheel to zoom.", 13, C_DIM); y += 30 * S;
  const char* rows[][2] = {{"Steer port / starboard", "A D  or  Left Right"}, {"Fine steering", "hold Shift"}, {"Tack or gybe (assisted)", "Space"}, {"Mainsheet in / out", "W S  or  Up Down"},
                           {"Jib sheet in / out", "Q E"}, {"Auto-trim on / off", "T"}, {"Hike out / in", "R F"}, {"Hoist / drop spinnaker", "K"},
                           {"Right a capsized dinghy", "R"}, {"Autopilot", "O"}, {"Camera chase / helm / overhead", "C  or  1 2 3"}, {"Chart large / small", "M  (F: follow boat)"},
                           {"Laylines  /  gust view", "L  /  G"}, {"Time warp slower / faster", "[  ]"}, {"Pause", "P  or  Esc"}, {"Full screen", "F11"},
                           {"Sail control: previous / next", "Z  X"}, {"Ease / pull the control", ",  ."}, {"Sail controls back to the assist", "N"}, {"Protest  /  take a penalty", "Y  /  V"}};
  for (int i = 0; i < 20; i++) {
    float cx = x + (i % 2) * 410 * S, cy = y + (i / 2) * 30 * S;
    ui.text(cx, cy, rows[i][0], 14, C_TXT); ui.text(cx + 390 * S, cy, rows[i][1], 14, C_ACC, 2, true);
    ui.rect({cx, cy + 24 * S, 390 * S, 1 * S}, C_LINE);
  }
  y += 10 * 30 * S + 10 * S;
  ui.wrapText({x, y, P.w - 60 * S, 120 * S},
              "Racing rules modelled: port/starboard (10), windward/leeward (11), clear astern (12), tacking (13), mark-room (18), taking a penalty (21) and touching a mark (31). "
              "After contact, the boat that had to keep clear owes a penalty turn: sail clear and turn through a full circle (two with the two-turns option). Over the line at the gun? Dip back below it and start again. "
              "Sail controls (vang, cunningham, outhaul, traveller, backstay, jib lead, jib inhaul - whichever the class has) shape the sails: pull them on to flatten and depower in a breeze, ease them for power in light air and off the wind. "
              "Dinghies capsize when overpowered: hike harder or ease the main. Watch the depth readout: the bottom comes from NOAA charts and surveys, and a keelboat will run aground on real shoals.",
              13, C_DIM);
  if (ui.button({x, P.y + P.h - 66 * S, 140 * S, 44 * S}, "Back", false, true)) st = helpBack;
}
void Game::drawPause() {
  float S = ui.S; Rect P = panel(460, 250);
  ui.text(P.x + P.w / 2, P.y + 26 * S, "Paused", 30, C_TXT, 1, true);
  float x = P.x + 30 * S, y = P.y + 100 * S, w = 190 * S, h = 44 * S;
  if (ui.button({x, y, w, h}, "Resume", false, true)) st = St::Play;
  if (ui.button({x + w + 20 * S, y, w, h}, "Restart")) { SimConfig c = resolve(); if (haveLast) { c = lastCfg; } lastCfg = c; st = St::Loading; loadingFrames = 0; bootMsg = "Building the shoreline..."; }
  if (ui.button({x, y + 56 * S, w, h}, "Controls")) { helpBack = St::Paused; st = St::Help; }
  if (ui.button({x + w + 20 * S, y + 56 * S, w, h}, "Main menu")) toMenu();
}
// final order: finishers by (corrected) time, DSQ after them, then unfinished boats by position
static std::vector<Boat*> finishOrder(Sim& sim) {
  std::vector<Boat*> rows; for (auto& x : sim.boats) rows.push_back(x.get());
  bool mixed = sim.cfg.mixed;
  auto key = [&](Boat* a) { double t = mixed ? a->race.corrected : a->race.finishT; return a->race.finished ? t + (a->race.dsq ? 1e6 : 0) : 1e9 + a->race.rank; };
  std::sort(rows.begin(), rows.end(), [&](Boat* a, Boat* c) { return key(a) < key(c); });
  return rows;
}
// signal flags (International Code of Signals), drawn small: used for the committee boat's flags in the HUD
void Game::drawFlag(float x, float y, float w, float h, const std::string& f) {
  Col bl = rgba(0x1d4fa0), ye = rgba(0xf2c200), rd = rgba(0xc8102e), wh = rgba(0xffffff), bk = rgba(0x111111);
  ui.rect({x - 1, y - 1, w + 2, h + 2}, rgba(0x000000, 0.5f));
  if (f == "P") { ui.rect({x, y, w, h}, bl); ui.rect({x + w * 0.3f, y + h * 0.3f, w * 0.4f, h * 0.4f}, wh); }
  else if (f == "I") { ui.rect({x, y, w, h}, ye); ui.rect({x + w * 0.33f, y + h * 0.25f, w * 0.34f, h * 0.5f}, bk); }
  else if (f == "Z") { ui.rect({x, y, w / 2, h / 2}, bk); ui.rect({x + w / 2, y, w / 2, h / 2}, ye); ui.rect({x, y + h / 2, w / 2, h / 2}, bl); ui.rect({x + w / 2, y + h / 2, w / 2, h / 2}, rd); }
  else if (f == "U") { ui.rect({x, y, w / 2, h / 2}, rd); ui.rect({x + w / 2, y, w / 2, h / 2}, wh); ui.rect({x, y + h / 2, w / 2, h / 2}, wh); ui.rect({x + w / 2, y + h / 2, w / 2, h / 2}, rd); }
  else if (f == "black") ui.rect({x, y, w, h}, bk);
  else if (f == "X") { ui.rect({x, y, w, h}, wh); ui.rect({x + w * 0.4f, y, w * 0.2f, h}, bl); ui.rect({x, y + h * 0.4f, w, h * 0.2f}, bl); }
  else if (f == "FS") { ui.rect({x, y, w, h}, ye); ui.rect({x + w * 0.25f, y + h * 0.25f, w * 0.5f, h * 0.5f}, bl); }
  else if (f == "C") { for (int k = 0; k < 5; k++) ui.rect({x, y + h * k / 5, w, h / 5}, k == 0 || k == 4 ? bl : k == 2 ? rd : wh); }
  else if (f == "S") { ui.rect({x, y, w, h}, wh); ui.rect({x + w * 0.3f, y + h * 0.3f, w * 0.4f, h * 0.4f}, bl); }
  else if (f == "blue") ui.rect({x, y, w, h}, bl);
  else { ui.rect({x, y, w, h}, rgba(0xe86a17)); ui.text(x + w / 2, y + h * 0.1f, "CL", 9, wh, 1, true); }   // class flag
}
// the flags flying on the committee boat, right-aligned at (xr, y); returns the left edge
float Game::drawFlags(float xr, float y, float h) {
  if (!sim) return xr;
  float w = h * 1.4f, x = xr;
  for (int i = (int)sim->cbFlags.size() - 1; i >= 0; i--) { x -= w + 5; drawFlag(x, y, w, h, sim->cbFlags[i]); }
  return x;
}
void Game::scoreSeason() {
  if (!sim || seasonScored || mc.mode != "season" || !season.active) return;
  seasonScored = true;
  auto rows = sim->scores(); int n = (int)rows.size();
  if (season.names.size() != (size_t)n) { season.names.clear(); for (auto& bp : sim->boats) season.names.push_back(bp->isPlayer ? "You" : bp->sailNo + " " + bp->name); }
  std::vector<int> pts(n, n + 1);
  for (auto& r : rows) pts[r.b->id] = (int)std::lround(r.points);
  season.points.push_back(pts); season.save();
}
void Game::drawResults() {
  if (!sim) return;
  scoreSeason();
  float S = ui.S; Boat& b = *sim->player; bool mixed = sim->cfg.mixed;
  auto rows = sim->scores();
  int myPlace = 0; std::string myCode; for (auto& r : rows) if (r.b->isPlayer) { myPlace = r.place; myCode = r.code; }
  bool ser = mc.mode == "season" && season.active && !season.points.empty();
  std::vector<std::string> decisions; for (auto& in : sim->incidents) if (in.heard && in.protested && !in.decision.empty() && in.decision != "Umpire penalty") decisions.push_back(in.decision);
  bool pending = !sim->heardAll; for (auto& in : sim->incidents) if (in.protested && !in.heard) pending = pending && true;
  int extra = (int)std::min<size_t>(decisions.size(), 3) + (sim->teamResult.empty() ? 0 : 1) + 1;
  float h = 230 + std::min<size_t>(rows.size(), 15) * 26 + (ser ? 40 : 0) + extra * 20; Rect P = panel(ser ? 900 : 680, h);
  float x = P.x + 30 * S, y = P.y + 22 * S;
  std::string title = myPlace > 0 ? ordinal(myPlace) + " place" + (mixed ? " on handicap" : "") + (myCode.empty() ? "" : " (" + myCode + ")")
                    : myCode == "DSQ" ? "Disqualified" : myCode == "DNF" && !b.race.finished ? "Racing" : myCode;
  ui.text(x, y, title, 30, C_TXT, 0, true); y += 44 * S;
  std::string sub;
  if (sim->cfg.mode == "trial") sub = sim->newBest ? "New personal best - your ghost will race you next time." : (!sim->ghost.empty() ? "Your best is " + fmtTime(sim->ghostTime) + "." : "");
  else { int lk = Geo::lakeAt(b.x, b.z); sub = (lk >= 0 ? Geo::lakes[lk].name : std::string("")) + "  -  " + b.spec->name + "  -  " + fmt("%.0f kn", sim->cfg.tws); }
  if (ser) sub += "  -  series race " + std::to_string(season.points.size()) + " of " + std::to_string(season.planned);
  ui.text(x, y, sub, 13, C_DIM); y += 24 * S;
  if (!sim->teamResult.empty()) { ui.text(x, y, sim->teamResult, 14, C_ACC, 0, true); y += 20 * S; }
  for (size_t k = 0; k < decisions.size() && k < 3; k++) { ui.text(x, y, "Jury: " + decisions[k], 12, C_WARN); y += 20 * S; }
  if (!sim->heardAll && !sim->umpired) { bool any = false; for (auto& in : sim->incidents) if (in.protested && !in.heard) any = true; if (any) { ui.text(x, y, "Protests will be heard when the fleet has finished.", 12, C_DIM); y += 20 * S; } }
  (void)pending;
  y += 6 * S;
  float cols[] = {0, 36, 116, 250, 380, 470, 550};
  const char* hd[] = {"#", "Sail", "Skipper", "Boat", "Elapsed", mixed ? "Corrected" : "", "Points"};
  for (int i = 0; i < 7; i++) ui.text(x + cols[i] * S, y, hd[i], 12, C_DIM, 0, true);
  float y0 = y; y += 24 * S;
  for (size_t i = 0; i < rows.size() && i < 15; i++) {
    const ScoreRow& sr = rows[i]; Boat* r = sr.b;
    bool racing = sr.code == "DNF" && !r->race.finished && !sim->X(*r).excluded && !sim->heardAll;
    if (r->isPlayer) ui.rect({x - 6 * S, y - 3 * S, 620 * S, 24 * S}, rgba(0xf2a03d, 0.18f));
    ui.text(x, y, sr.place > 0 ? std::to_string(sr.place) : "-", 13, C_TXT); ui.text(x + cols[1] * S, y, r->sailNo, 13, sim->cfg.mode == "team" ? (sim->X(*r).team == 0 ? C_BLUE : C_BAD) : C_TXT);
    ui.text(x + cols[2] * S, y, r->isPlayer ? "You" : r->name, 13, C_TXT, 0, r->isPlayer);
    ui.text(x + cols[3] * S, y, r->spec->name, 12, C_DIM);
    ui.text(x + cols[4] * S, y, r->race.finished ? fmtTime(r->race.finishT) : racing ? "racing" : "", 13, C_TXT);
    if (mixed && r->race.finished) ui.text(x + cols[5] * S, y, fmtTime(r->race.corrected), 13, C_ACC);
    ui.text(x + cols[6] * S, y, racing ? "" : (sr.code.empty() ? fmt("%.0f", sr.points) : sr.code + " " + fmt("%.0f", sr.points)), 13, sr.code.empty() ? C_TXT : C_BAD);
    y += 26 * S;
  }
  if (ser) {  // series standings beside the race results
    float sx = x + 640 * S, sy = y0;
    ui.text(sx, sy, "Series", 12, C_DIM, 0, true); sy += 24 * S;
    auto stg = season.standings();
    for (size_t k = 0; k < stg.size() && k < 15; k++) {
      int id = stg[k].first; bool me = id == 0;
      ui.text(sx, sy, std::to_string(k + 1) + ". " + (me ? std::string("You") : season.names[id].substr(0, season.names[id].find(' '))), 13, me ? C_ACC : C_TXT, 0, me);
      ui.text(sx + 210 * S, sy, fmt("%.0f", stg[k].second), 13, me ? C_ACC : C_TXT, 2, me);
      sy += 26 * S;
    }
  }
  float by = P.y + P.h - 66 * S;
  bool more = ser && season.points.size() < (size_t)season.planned;
  if (ui.button({x, by, 170 * S, 44 * S}, ser ? (more ? "Next race" : "New series") : "Race again", false, true)) {
    if (ser && !more) season.reset(mc.boat, mc.port, mc.seasonRaces);
    lastCfg = resolve(); st = St::Loading; loadingFrames = 0;
  }
  if (ui.button({x + 182 * S, by, 170 * S, 44 * S}, "Keep sailing")) st = St::Play;
  if (ui.button({x + 364 * S, by, 170 * S, 44 * S}, "Main menu")) toMenu();
}

// ---------------- HUD ----------------
Rect Game::chartRect() const {
  float S = ui.S;
  if (bigMap) return {40 * S, 90 * S, ui.W - 80 * S, ui.H - 130 * S};
  float sz = 250 * S; return {ui.W - sz - 16 * S, ui.H - sz - 16 * S, sz, sz};
}
void Game::drawHUD(double dt) {
  if (!sim) return;
  float S = ui.S; Boat& b = *sim->player; const BoatSpec& Sp = *b.spec;
  double twa = b.twa() * R2D, tws = b.twsW / KN;
  // VMG / VMC
  std::string vmgL = "VMG"; double vmg = b.sog * std::cos(b.cog - b.twdW * D2R) / KN;
  Course* c = sim->course.get();
  auto legTarget = [&](V2& T) {
    if (!c || b.race.finished) return false;
    if (!b.race.started) { T = c->start.mid; return true; }
    if (b.race.leg >= (int)c->legs.size()) return false;
    const Leg& leg = c->legs[b.race.leg];
    T = leg.type == "finish" ? V2{(leg.a.x + leg.b.x) / 2, (leg.a.z + leg.b.z) / 2} : V2{c->marks[leg.mark].x, c->marks[leg.mark].z}; return true;
  };
  V2 T;
  if (legTarget(T)) { double brg = std::atan2(T.x - b.x, -(T.z - b.z)); vmg = b.sog * std::cos(b.cog - brg) / KN; vmgL = "VMC"; }
  double pbsp = polarSpeed(Sp.id, tws, std::fabs(twa));
  double pct = pbsp > 0.3 ? b.u / KN / pbsp * 100 : 0;
  // instruments
  struct Ins { std::string k, v, u; Col c; };
  bool shoal = b.depth >= 0 && b.depth < Sp.draft + 1.5;
  Ins ins[8] = {{"BOAT SPEED", fmt("%.1f", b.u / KN), "kn", C_TXT}, {"TARGET", fmt("%.0f", pct), "%", C_TXT}, {vmgL, fmt("%.1f", vmg), "kn", C_TXT},
                {"HEADING", pad3(b.hdgDeg()), "deg", C_TXT}, {"TWA", fmt("%.0f", std::fabs(twa)), twa >= 0 ? "S" : "P", twa >= 0 ? C_GOOD : C_BAD},
                {"TWS", fmt("%.1f", tws), "kn", C_TXT}, {"HEEL", fmt("%.0f", std::fabs(b.phi * R2D)), "deg", C_TXT},
                {"DEPTH", b.depth > 0 ? fmt(b.depth < 10 ? "%.1f" : "%.0f", b.depth) : "-", "m", shoal ? C_BAD : C_TXT}};
  float iw = 104 * S, ih = 58 * S, gap = 6 * S, tot = 8 * iw + 7 * gap, ix = (ui.W - tot) / 2, iy = 12 * S;
  if (tot > ui.W - 20 * S) { iw = (ui.W - 20 * S - 7 * gap) / 8; tot = 8 * iw + 7 * gap; ix = 10 * S; }
  for (int i = 0; i < 8; i++) {
    Rect r{ix + i * (iw + gap), iy, iw, ih};
    ui.roundRect(r, 6 * S, C_PANEL2);
    ui.text(r.x + 8 * S, r.y + 6 * S, ins[i].k, 10, C_DIM, 0, true);
    float vw = ui.text(r.x + 8 * S, r.y + 20 * S, ins[i].v, 22, ins[i].c, 0, true);
    ui.text(r.x + 12 * S + vw, r.y + 30 * S, ins[i].u, 11, C_DIM);
  }
  if (b.depth >= 0 && b.depth < Sp.draft + 1.0 && !b.aground && sim->t - shoalT > 6) {
    shoalT = sim->t; toast("Shoal water - " + fmt("%.1f", b.depth) + " m under you, you draw " + fmt("%.1f", Sp.draft) + " m", "warn"); Audio::blip(1600, 0.15f, 1, 0.06f);
  }
  if (timeScale > 1) ui.text(16 * S, 16 * S, fmt("x%.0f", timeScale), 30, C_ACC, 0, true);
  // trim panel
  {
    bool stay = Sp.rig != "cat" && Sp.rig != "lateen" && Sp.rig != "sprit";
    int ctlRows = 3 + (Sp.jib.present ? 1 : 0);
    float pw = 300 * S, ph = (Sp.jib.present ? 26 : 0) * S + (Sp.kite.present ? 26 : 0) * S + 186 * S + (24 + 18 * ctlRows) * S + 20 * S, px = 16 * S, py = ui.H - ph - 16 * S;
    ui.roundRect({px, py, pw, ph}, 8 * S, C_PANEL2);
    float y = py + 10 * S;
    ui.text(px + 12 * S, y + 3 * S, "Tell-tales", 12, C_DIM);
    // each sail: a little luff with a windward (red) and leeward (green) ribbon at two heights, drawn as they fly
    auto tell = [&](float x, double a, bool active, const char* name, double sheet) {
      bool eased = sheet > 0.96 && a > 28;
      float bx = x + 6 * S, by = y - 2 * S, hgt = 34 * S;
      ui.line(bx, by, bx + 4 * S, by + hgt, 2 * S, active ? rgba(0xcdd7df) : C_LINE);   // the luff
      double tt = sim->t;
      for (int k = 0; k < 2; k++) {
        float ly = by + hgt * (0.3f + 0.42f * k), lx = bx + 4 * S * (0.3f + 0.42f * k);
        double al = a - k * 2.5;   // higher up the sail is twisted open: a little less angle of attack
        for (int sd = -1; sd <= 1; sd += 2) {   // -1 windward, +1 leeward
          double lift = sd < 0 ? clampd((6 - al) / 6, 0, 1) : 0, stall = sd > 0 ? clampd((al - 20) / 10, 0, 1) : 0;
          if (!active) lift = stall = 0;
          if (eased) stall = 0.6;
          double wig = std::sin(tt * 14 + k * 2 + sd) * (0.15 + 0.85 * std::max(lift, stall));
          float L = 22 * S, ang = (float)(sd < 0 ? -lift * 1.3 + wig * 0.4 : stall * 1.9 + wig * 0.5);
          float yy = ly + sd * 3 * S;
          float x1 = lx + L * 0.5f * std::cos(ang * 0.5f), y1 = yy + L * 0.5f * std::sin(ang * 0.5f) * (sd < 0 ? 1 : 1);
          float x2 = x1 + L * 0.5f * std::cos(ang), y2 = y1 + L * 0.5f * std::sin(ang);
          Col rc = !active ? C_LINE : sd < 0 ? rgba(0xd0262b) : rgba(0x1f9d4c);
          ui.line(lx, yy, x1, y1, 2.2f * S, rc); ui.line(x1, y1, x2, y2, 2.2f * S, rc);
        }
      }
      Col cc = !active ? C_LINE : a < 4 ? C_WARN : eased ? C_GOOD : a > 28 ? C_BAD : C_GOOD;
      std::string t = !active ? "-" : a < 4 ? "LUFF" : eased ? "EASED" : a > 28 ? "STALL" : a < 8 ? "LIGHT" : a > 20 ? "TIGHT" : "FLOW";
      ui.text(x + 56 * S, y + 2 * S, std::string(name), 10, C_DIM, 1, true);
      ui.text(x + 56 * S, y + 18 * S, t, 11, cc, 1, true);
    };
    y += 18 * S;
    tell(px + 14 * S, b.alphaMain, true, "main", b.mainSheet);
    if (Sp.jib.present) tell(px + 104 * S, b.alphaJib, true, "jib", b.jibSheet);
    if (Sp.kite.present) tell(px + 194 * S, b.alphaKite, b.kiteDeploy > 0.3, "kite", b.kiteSheet);
    y += 34 * S;
    y += 32 * S;
    auto bar = [&](const char* l, double v, Col col) {
      ui.text(px + 12 * S, y, l, 12, C_DIM); Rect tr{px + 70 * S, y + 5 * S, 170 * S, 8 * S}; ui.roundRect(tr, 4 * S, C_LINE);
      ui.roundRect({tr.x, tr.y, (float)(tr.w * clampd(v, 0, 1)), tr.h}, 4 * S, col); ui.text(px + pw - 14 * S, y, fmt("%.0f", v * 100), 12, C_TXT, 2); y += 26 * S;
    };
    bar("Main", 1 - b.mainSheet, rgba(0xcdd7df));
    if (Sp.jib.present) bar("Jib", 1 - b.jibSheet, rgba(0xcdd7df));
    if (Sp.kite.present) bar("Kite", b.kiteDeploy, C_BAD);
    bar("Hike", b.hike, C_ACC);
    bar("Rudder", 0.5 + b.rudder / (Sp.rudder.maxAngle * D2R) / 2, C_BLUE);
    y += 4 * S; float cx = px + 12 * S;
    auto chip = [&](const std::string& t, bool on, Col oc = rgba(0xf2a03d)) { float w = ui.textWidth(t, 11, true) + 16 * S; ui.roundRect({cx, y, w, 22 * S}, 11 * S, on ? oc : C_LINE); ui.text(cx + w / 2, y + 4 * S, t, 11, on ? rgba(0x10202c) : C_DIM, 1, true); cx += w + 6 * S; };
    chip("Auto-trim", mc.aTrim && sim->t - manualTrimT > 4); chip("Auto-hike", mc.aHike); chip("Autopilot", autopilot);
    y += 28 * S;
    {  // sail controls (fork A drives them; read-only display here)
      ui.text(px + 12 * S, y, b.manualControls ? "Sail controls (manual)" : "Sail controls (auto)", 11, C_DIM); y += 16 * S;
      int col = 0; float colW = (pw - 24 * S) / 2;
      auto mini = [&](const char* l, double v, bool centred) {
        float x = px + 12 * S + col * colW; ui.text(x, y, l, 11, C_TXT);
        Rect tr{x + 74 * S, y + 4 * S, colW - 80 * S, 6 * S}; ui.roundRect(tr, 3 * S, C_LINE);
        if (centred) { float c = tr.x + tr.w / 2, e = c + (float)(clampd(v, -1, 1) * tr.w / 2); ui.rect({std::min(c, e), tr.y, std::fabs(e - c) + 1, tr.h}, C_ACC); ui.rect({c - 0.5f * S, tr.y - 2 * S, 1 * S, tr.h + 4 * S}, C_TXT); }
        else ui.roundRect({tr.x, tr.y, (float)(tr.w * clampd(v, 0, 1)), tr.h}, 3 * S, C_ACC);
        if (++col == 2) { col = 0; y += 18 * S; }
      };
      mini("Vang", b.vang, false); mini("Cunningham", b.cunningham, false);
      mini("Outhaul", b.outhaul, false); mini(stay ? "Backstay" : "Mast bend", stay ? b.backstay : b.vang * 0.7 + b.cunningham * 0.3, false);
      mini("Traveller", b.traveller, true);
      if (Sp.jib.present) { mini("Jib lead", b.jibLead, false); mini("Barber", b.barber, false); }
      if (col) { col = 0; y += 18 * S; }
    }
    y += 2 * S; cx = px + 12 * S;
    if (b.capsized) chip("Capsized - press R", true, C_BAD);
    if (b.aground) chip("Aground", true, C_WARN);
    if (b.kiteUp) chip("Spinnaker", true, C_BLUE);
  }
  // race box
  {
    float pw = 300 * S, px = ui.W - pw - 16 * S, py = 82 * S; float y = py + 12 * S;
    float ph = 0;
    int nRows = sim->boats.size() > 1 ? (int)std::min<size_t>(8, sim->boats.size()) : 0;
    ph = c ? 120 * S + nRows * 22 * S + (sim->ghost.empty() ? 0 : 22 * S) : 110 * S;
    ui.roundRect({px, py, pw, ph}, 8 * S, C_PANEL2);
    float x = px + 14 * S;
    if (c) {
      double rc = sim->raceClock(); RaceState& R = b.race;
      ui.text(x, y, fmtTime(rc), 30, rc < 0 ? C_ACC : C_TXT, 0, true); drawFlags(px + pw - 12 * S, py + 14 * S, 18 * S); y += 42 * S;
      if (rc < 0) {
        double side = sim->lineSide(b); const StartLine& stl = c->start;
        double half = std::hypot(stl.cb.x - stl.pin.x, stl.cb.z - stl.pin.z) / 2, ttl = b.u > 0.3 ? -side / b.u : -1;
        double lineBrg = std::atan2(stl.cb.x - stl.pin.x, -(stl.cb.z - stl.pin.z)) * R2D, bias = wrapPi((b.twdW - (lineBrg - 90)) * D2R) * R2D;
        ui.text(x, y, "To line " + fmt("%.0f m", std::max(0.0, -side)) + (ttl > 0 ? "  -  " + fmt("%.0f s at this speed", ttl) : ""), 13, C_TXT); y += 20 * S;
        ui.text(x, y, "Line " + fmt("%.0f m", half * 2) + "  -  " + (std::fabs(bias) < 2 ? std::string("square") : std::string(bias > 0 ? "committee boat" : "pin") + " end favoured " + fmt("%.0f", std::fabs(bias)) + " deg"), 13, C_DIM); y += 22 * S;
      } else if (R.finished) { ui.text(x, y, (R.dsq ? std::string("DSQ") : "Finished " + ordinal(R.place)) + "  -  " + fmtTime(R.finishT), 14, C_GOOD, 0, true); y += 42 * S; }
      else if (!R.started) { ui.text(x, y, R.ocs ? "OCS - dip below the line" : "Cross the start line", 14, C_BAD, 0, true); y += 42 * S; }
      else if (R.leg < (int)c->legs.size()) {
        const Leg& leg = c->legs[R.leg];
        ui.text(x, y, "Leg " + std::to_string(R.leg + 1) + "/" + std::to_string(c->legs.size()) + ": " + leg.name, 14, C_TXT, 0, true); y += 20 * S;
        std::string ds = R.dist > 1852 ? fmt("%.2f nm", R.dist / 1852) : fmt("%.0f m", R.dist);
        ui.text(x, y, ds + " to go  -  position " + std::to_string(R.rank) + "/" + std::to_string(sim->boats.size()), 13, C_DIM); y += 22 * S;
        if (R.penalty > 0) { ui.text(x, y - 2 * S, fmt("Penalty: %.0f turn(s) owed", R.penalty) + fmt(" (%.0f deg done)", std::fabs(b.headingTurn - R.penaltyStart) * R2D), 13, C_BAD, 0, true); }
      }
      if (nRows) {
        std::vector<Boat*> rk; for (auto& o : sim->boats) rk.push_back(o.get());
        std::sort(rk.begin(), rk.end(), [](Boat* a, Boat* bb) { return a->race.rank < bb->race.rank; });
        y = py + 120 * S;
        for (int i = 0; i < nRows; i++) {
          Boat* o = rk[i]; Col tc = o->isPlayer ? C_ACC : C_TXT;
          ui.text(x, y, std::to_string(o->race.rank), 12, C_DIM); ui.text(x + 26 * S, y, o->sailNo, 12, tc); ui.text(x + 104 * S, y, o->isPlayer ? "You" : o->name, 12, tc, 0, o->isPlayer);
          std::string st = o->race.finished ? (o->race.dsq ? "DSQ" : fmtTime(o->race.finishT)) : o->race.penalty > 0 ? "penalty" : !o->race.started ? (o->race.ocs ? "OCS" : "") : "";
          ui.text(px + pw - 14 * S, y, st, 12, o->race.penalty > 0 || o->race.ocs ? C_WARN : C_DIM, 2);
          y += 22 * S;
        }
      }
      if (!sim->ghost.empty()) ui.text(x, y, "Ghost best " + fmtTime(sim->ghostTime), 12, C_BLUE);
    } else {
      double la, lo; Geo::toLL(b.x, b.z, la, lo);
      int lk = Geo::lakeAt(b.x, b.z);
      ui.text(x, y, lk >= 0 ? Geo::lakes[lk].name : "Open water", 22, C_TXT, 0, true); y += 32 * S;
      ui.text(x, y, fmt("%.4f N  ", la) + fmt("%.4f W", -lo), 13, C_DIM); y += 20 * S;
      ui.text(x, y, fmt("Fetch %.1f km  -  ", b.fetchM / 1000) + fmt("waves %.1f m", Env::waveHs), 13, C_DIM); y += 20 * S;
      double cs = std::hypot(b.curX, b.curZ);
      if (cs > 0.05) ui.text(x, y, fmt("Current %.1f kn toward ", cs / KN) + pad3(std::atan2(b.curX, -b.curZ) * R2D), 13, C_BLUE);
      else ui.text(x, y, std::string("Depth source: ") + Geo::srcName(b.depthSrc), 12, C_DIM);
    }
  }
  // messages
  {
    std::vector<const Message*> rec;
    for (auto& m : sim->messages) {
      double age = sim->t - m.t;
      if (age < 0 || age > (m.kind == "penalty" ? 9 : 5)) continue;
      if (m.kind == "info" && m.text.find("fouled") == std::string::npos) continue;
      rec.push_back(&m);
    }
    if (rec.size() > 3) rec.erase(rec.begin(), rec.end() - 3);
    float y = 82 * S;
    for (auto* m : rec) {
      Col cc = m->kind == "good" ? C_GOOD : m->kind == "penalty" ? C_BAD : m->kind == "warn" ? C_WARN : m->kind == "signal" ? C_ACC : C_TXT;
      float w = ui.textWidth(m->text, 15, true) + 28 * S;
      ui.roundRect({(ui.W - w) / 2, y, w, 32 * S}, 6 * S, C_PANEL); ui.rect({(ui.W - w) / 2, y, 4 * S, 32 * S}, cc);
      ui.text(ui.W / 2.f, y + 7 * S, m->text, 15, C_TXT, 1, true); y += 38 * S;
    }
  }
  // dial + chart
  Rect cr = chartRect();
  if (!bigMap) drawDial(cr.x - 100 * S, ui.H - 118 * S, 70 * S);
  drawChart(cr, bigMap);
  if (!bigMap) ui.text(ui.W / 2.f, ui.H - 22 * S, "A/D steer  -  W/S main  -  Space tack/gybe  -  Y protest  -  V penalty  -  C camera  -  M chart  -  O autopilot  -  [ ] warp  -  Esc pause", 11, rgba(0xffffff, 0.75f), 1);
  if (!coachText.empty() && !bigMap) {
    float w = ui.textWidth("Coach: " + coachText, 15, true) + 30 * S, cy = ui.H - 64 * S;
    ui.roundRect({(ui.W - w) / 2, cy, w, 30 * S}, 6 * S, rgba(0x0b1722, 0.8f)); ui.rect({(ui.W - w) / 2, cy, 4 * S, 30 * S}, C_BLUE);
    ui.text(ui.W / 2.f, cy + 6 * S, "Coach: " + coachText, 15, C_TXT, 1, true);
  }
  {  // weather notes: lake breeze and an approaching front
    std::string wx; double eta = Env::frontETA(b.x, b.z, sim->t);
    if (eta < 1e8 && eta > 0 && eta < 1800) wx = fmt("Front in %.0f min: expect a lull, then a big shift to the ", eta / 60) + (Env::S.frontFrom > 315 || Env::S.frontFrom < 45 ? "north" : "north-west");
    else if (eta <= 0 && eta > -600) wx = "Front passing: squalls and a big wind shift";
    else if (Env::S.seaBreeze && Env::seaBreezeStrength(sim->t) > 0.3) wx = "Lake breeze filling in near shore";
    if (Env::S.climate) {
      auto add = [&](const std::string& t) { wx += wx.empty() ? t : "  -  " + t; };
      if (Env::timelineOn()) {   // live forecast: what the real forecast says for this hour
        Env::WxHour w = Env::timelineNow(sim->t); static const char* C8[] = {"N", "NE", "E", "SE", "S", "SW", "W", "NW"};
        wx.clear(); add(fmt("Forecast %02.0f:00  ", std::floor(Env::clockHours(sim->t))) + C8[(int)std::floor(wrap360(w.twd + 22.5) / 45) % 8] + fmt(" %.0f kn", w.tws / KN) + fmt(", gusts %.0f", w.gust / KN));
        if (eta < 1e8 && eta > 0 && eta < 2700) add(fmt("Thunderstorm in %.0f min: gust front, then heavy rain", eta / 60));
        else if (w.thunder()) add("Thunderstorm"); else if (w.rain > 2) add("Heavy rain"); else if (w.rain > 0.2) add("Rain");
      }
      if (eta < 1e8 && eta > 0 && eta < 1800 && Env::S.frontRecover > 0) { wx.clear(); add(fmt("Thunderstorm in %.0f min: gust front, then heavy rain", eta / 60)); }
      double vis = Env::visibility(b.x, b.z, sim->t);
      if (vis < 1e8) add(vis < 400 ? fmt("Thick fog: visibility %.0f m", vis) : fmt("Fog: visibility %.1f km", vis / 1000));
      double stb = Env::stability(b.x, b.z, sim->t);
      if (stb > 0.5) add("Cold water: stable air, steadier wind inshore"); else if (stb < -0.5) add("Cold air over warm water: big puffs");
      double cur = std::hypot(b.curX, b.curZ);
      if (cur > 0.4 * KN) add(fmt("Current %.1f kn setting ", cur / KN) + fmt("%03.0f", wrap360(std::atan2(b.curX, -b.curZ) * R2D)));
      if (Env::S.swellHs > 0.4) add(fmt("Swell %.1f m", Env::S.swellHs));
      add(fmt("Water %.0f C", Env::S.waterT));
    }
    if (Env::isNight(sim->t)) wx += wx.empty() ? "Night: navigation lights on" : "  -  night";
    if (!wx.empty()) ui.text(16 * S, 80 * S, wx, 12, rgba(0xffffff, 0.85f));
  }
  // results
  if (c && b.race.finished && !resultsShown) {
    if (finishWall < 0) finishWall = wall;
    if (wall - finishWall > 3) { resultsShown = true; st = St::Results; }
  }
  (void)dt;
}
void Game::drawDial(float cx, float cy, float R) {
  Boat& b = *sim->player; float S = ui.S;
  ui.circle(cx, cy, R + 14 * S, C_PANEL2, 40);
  ui.ring(cx, cy, R, 2 * S, rgba(0xc8d7e1, 0.3f), 48);
  for (int a = 0; a < 360; a += 30) { double r = a * D2R; ui.line(cx + (float)std::sin(r) * R * 0.88f, cy - (float)std::cos(r) * R * 0.88f, cx + (float)std::sin(r) * R, cy - (float)std::cos(r) * R, 2 * S, rgba(0xc8d7e1, 0.3f)); }
  Polar pol = polar(b.spec->id, b.twsW / KN); double twa = b.twa();
  ui.sector(cx, cy, R, (float)(twa - pol.up * D2R - PI / 2), (float)(twa + pol.up * D2R - PI / 2), rgba(0xe5484d, 0.2f), 16);
  // boat
  std::vector<float> hull;
  for (int i = 0; i <= 12; i++) { double t = i / 12.0, yy = -0.42 + t * 0.8, w = 0.13 * std::sqrt(std::max(0.0, std::min(1.0, (yy + 0.42) / 0.3))) * (yy > 0.25 ? 1 - (yy - 0.25) * 0.6 : 1); hull.push_back(cx + (float)(w * R)); hull.push_back(cy + (float)(yy * R)); }
  for (int i = 12; i >= 0; i--) { double t = i / 12.0, yy = -0.42 + t * 0.8, w = 0.13 * std::sqrt(std::max(0.0, std::min(1.0, (yy + 0.42) / 0.3))) * (yy > 0.25 ? 1 - (yy - 0.25) * 0.6 : 1); hull.push_back(cx - (float)(w * R)); hull.push_back(cy + (float)(yy * R)); }
  // fan from bow point works for this convex outline
  ui.poly(hull, rgba(0xe9eef2));
  auto arrow = [&](double ang, Col col, double len, float w) {
    float sx = (float)std::sin(ang), sy = (float)-std::cos(ang);
    float ox = cx + sx * R, oy = cy + sy * R, ix = cx + sx * R * (float)(1 - len), iy = cy + sy * R * (float)(1 - len);
    ui.line(ox, oy, ix, iy, w, col);
    float px = -sy, py = sx; float hx = ix + sx * 16 * S, hy = iy + sy * 16 * S;
    ui.tri(ix - sx * 2 * S, iy - sy * 2 * S, hx + px * 9 * S, hy + py * 9 * S, hx - px * 9 * S, hy - py * 9 * S, col);
  };
  arrow(twa, C_ACC, 0.42, 6 * S);
  arrow(b.awa, C_BLUE, 0.32, 4 * S);
  ui.text(cx, cy + R + 16 * S, "TWD " + pad3(b.twdW), 12, C_DIM, 1, true);
  ui.rect({cx - R - 40 * S, cy + R - 2 * S, 14 * S, 5 * S}, C_ACC); ui.text(cx - R - 22 * S, cy + R - 8 * S, "true", 10, C_DIM);
  ui.rect({cx - R - 40 * S, cy + R + 12 * S, 14 * S, 5 * S}, C_BLUE); ui.text(cx - R - 22 * S, cy + R + 6 * S, "app", 10, C_DIM);
}
void Game::drawChart(Rect r, bool big) {
  float S = ui.S; Boat& b = *sim->player; Course* c = sim->course.get();
  // interaction
  if (big) {
    if (ui.hot(r) && ui.in.wheel != 0) { cv.span = clampd(cv.span * std::exp(-ui.in.wheel * 0.18), 600, 300000); }
    if (ui.hot(r) && ui.in.pressed && !ui.mouseUsed) { chartDrag = true; dragX = ui.in.mx; dragY = ui.in.my; ui.mouseUsed = true; }
  } else if (ui.hot(r) && ui.in.pressed && !ui.mouseUsed) { bigMap = true; cv.follow = true; cv.span = c && c->type == "distance" ? 60000 : 9000; ui.mouseUsed = true; return; }
  if (!ui.in.down) chartDrag = false;
  double cxw = b.x, czw = b.z, span;
  if (big) {
    if (chartDrag) { double sc0 = std::min(r.w, r.h) / cv.span; cv.cx -= (ui.in.mx - dragX) / sc0; cv.cz -= (ui.in.my - dragY) / sc0; dragX = ui.in.mx; dragY = ui.in.my; cv.follow = false; }
    if (cv.follow) { cv.cx = b.x; cv.cz = b.z; }
    cxw = cv.cx; czw = cv.cz; span = cv.span;
  } else span = c && c->type == "buoy" ? c->length * 2.3 : c && c->type == "distance" ? 9000 : 6000;
  double sc = std::min(r.w, r.h) / span;
  auto tx = [&](double wx) { return (float)(r.x + r.w / 2 + (wx - cxw) * sc); };
  auto tz = [&](double wz) { return (float)(r.y + r.h / 2 + (wz - czw) * sc); };
  double aspect = std::max(r.w, r.h) / std::min(r.w, r.h), rspan = span * std::max(1.3, aspect * 1.12);
  int res = big ? (int)std::min(900.0, std::min(r.w, r.h) * 0.8 * rspan / span) : 170;
  double drift = raster.span > 0 ? std::hypot(raster.cx - cxw, raster.cz - czw) / span : 1;
  if (raster.span <= 0 || drift > 0.12 || std::fabs(raster.span - rspan) / span > 0.05 || raster.res != res) {
    double g = span * 0.1; raster.request(std::round(cxw / g) * g, std::round(czw / g) * g, rspan, res);
  }
  raster.work(big ? 10 : 3);
  ui.roundRect({r.x - 3 * S, r.y - 3 * S, r.w + 6 * S, r.h + 6 * S}, 6 * S, C_PANEL);
  ui.clip(r);
  ui.rect(r, rgba(0xf0e3be));
  raster.draw(ui, r, cxw, czw, span);
  double hw = r.w / 2 / sc, hh = r.h / 2 / sc;
  drawChartOverlays(ui, tx, tz, sc, span, cxw - hw, czw - hh, cxw + hw, czw + hh);
  if (c) {
    if (c->route.size() > 1) for (size_t i = 1; i < c->route.size(); i++) ui.dashed(tx(c->route[i - 1].x), tz(c->route[i - 1].z), tx(c->route[i].x), tz(c->route[i].z), 1.5f * S, 6 * S, 5 * S, rgba(0x1e3c5a, 0.5f));
    ui.line(tx(c->start.pin.x), tz(c->start.pin.z), tx(c->start.cb.x), tz(c->start.cb.z), 2 * S, rgba(0xd97a1f));
    ui.line(tx(c->finA.x), tz(c->finA.z), tx(c->finB.x), tz(c->finB.z), 2 * S, rgba(0x2f6fde));
    const Leg* next = b.race.leg < (int)c->legs.size() ? &c->legs[b.race.leg] : nullptr;
    for (size_t i = 0; i < c->marks.size(); i++) {
      const Mark& m = c->marks[i]; bool isNext = next && next->type != "finish" && next->mark == (int)i;
      Col mcol = m.kind == "committee" || m.kind == "finboat" ? rgba(0xffffff) : rgba(m.color ? m.color : 0xff7a00);
      if (isNext) ui.circle(tx(m.x), tz(m.z), 6.5f * S, rgba(0x111111), 14);
      ui.circle(tx(m.x), tz(m.z), (isNext ? 5 : 3.5f) * S, mcol, 14);
    }
    if (showLay && next && b.race.started && !b.race.finished) {
      V2 Tm = next->type == "finish" ? V2{(next->a.x + next->b.x) / 2, (next->a.z + next->b.z) / 2} : V2{c->marks[next->mark].x, c->marks[next->mark].z};
      Polar pol = polar(b.spec->id, b.twsW / KN);
      for (double off : {pol.up, -pol.up, pol.dn, -pol.dn}) { double back = (b.twdW + off + 180) * D2R; ui.dashed(tx(Tm.x), tz(Tm.z), tx(Tm.x + std::sin(back) * span), tz(Tm.z - std::cos(back) * span), S, 3 * S, 4 * S, rgba(0x1e1e1e, 0.45f)); }
    }
  }
  for (auto& o : sim->boats) {
    float s = (float)std::max(4.0 * S, o->spec->loa * sc), cs = (float)std::cos(o->psi), sn = (float)std::sin(o->psi), X = tx(o->x), Z = tz(o->z);
    auto P = [&](float lx, float ly, float& ox, float& oy) { ox = X + lx * cs - ly * sn; oy = Z + lx * sn + ly * cs; };
    float ax, ay, bx, by, qx, qy; P(0, -s * 0.6f, ax, ay); P(s * 0.3f, s * 0.45f, bx, by); P(-s * 0.3f, s * 0.45f, qx, qy);
    ui.tri(ax, ay, bx, by, qx, qy, o->isPlayer ? C_BAD : o->race.penalty > 0 ? C_WARN : rgba(0x223344));
  }
  if (Boat* g = world.ghost()) if (sim->raceClock() >= 0 && sim->ghost.size() > 1) ui.circle(tx(g->x), tz(g->z), 3 * S, rgba(0xffffff, 0.85f), 10);
  // wind arrow & scale bar
  {
    float ax = r.x + r.w - 22 * S, ay = r.y + 22 * S; double wa = b.twdW * D2R; float sx = (float)std::sin(wa), sy = (float)-std::cos(wa);
    // arrow points downwind: from upwind side (tail) to downwind (head)
    ui.line(ax + sx * 12 * S, ay + sy * 12 * S, ax - sx * 12 * S, ay - sy * 12 * S, 2 * S, rgba(0x1b2b3a));
    float hx = ax - sx * 14 * S, hy = ay - sy * 14 * S, bx2 = ax - sx * 4 * S, by2 = ay - sy * 4 * S;
    ui.tri(hx, hy, bx2 - sy * 5 * S, by2 + sx * 5 * S, bx2 + sy * 5 * S, by2 - sx * 5 * S, rgba(0x1b2b3a));
    ui.text(ax, ay + 18 * S, "wind", 10, rgba(0x1b2b3a), 1, true);
    double nm = span > 30000 ? 10 : span > 8000 ? 1 : 0.25; float px = (float)(nm * 1852 * sc);
    ui.rect({r.x + r.w - 12 * S - px, r.y + r.h - 14 * S, px, 2 * S}, rgba(0x1b2b3a));
    ui.text(r.x + r.w - 12 * S, r.y + r.h - 32 * S, (nm < 1 ? fmt("%.2f", nm) : fmt("%.0f", nm)) + " nm", 10, rgba(0x1b2b3a), 2, true);
  }
  if (big) {
    float lx = r.x + 12 * S, ly = r.y + r.h - 78 * S;
    ui.rect({lx - 4 * S, ly - 6 * S, 270 * S, 70 * S}, rgba(0xffffff, 0.88f));
    ui.text(lx, ly - 2 * S, "Depths in metres (chart datum)", 11, rgba(0x1b2b3a), 0, true);
    const char* labs[] = {"0-2", "2-5", "5-10", "10-20", "20-50", "50+"};
    for (int i = 0; i < 6; i++) { ui.rect({lx + i * 42 * S, ly + 16 * S, 40 * S, 12 * S}, rgba((CHART_FILL[i][0] << 16) | (CHART_FILL[i][1] << 8) | CHART_FILL[i][2])); ui.text(lx + i * 42 * S + 2 * S, ly + 30 * S, labs[i], 10, rgba(0x1b2b3a)); }
    ui.text(lx, ly + 46 * S, "NOAA ENC - NOAA NCEI - NYSDEC multibeam - grey = estimated", 10, rgba(0x4a5a68));
    if (ui.hot(r)) {
      double wx = cxw + (ui.in.mx - (r.x + r.w / 2)) / sc, wz = czw + (ui.in.my - (r.y + r.h / 2)) / sc;
      DepthInfo d = Geo::depthAt(wx, wz); double la, lo; Geo::toLL(wx, wz, la, lo);
      std::string t = d.depth < 0 ? std::string("Land") : fmt("%.1f m", d.depth) + fmt("  (%.0f ft)  ", d.depth * 3.2808) + Geo::srcName(d.src);
      float bx = ui.in.mx + 14 * S, by = ui.in.my - 36 * S, bw = std::max(ui.textWidth(t, 13, true), 180 * S) + 16 * S;
      if (bx + bw > r.x + r.w) bx = ui.in.mx - bw - 14 * S;
      ui.rect({bx, by, bw, 40 * S}, rgba(0x0b1722, 0.88f));
      ui.text(bx + 8 * S, by + 3 * S, t, 13, rgba(0xffffff), 0, true);
      ui.text(bx + 8 * S, by + 21 * S, fmt("%.4f N  ", la) + fmt("%.4f W", -lo), 11, C_DIM);
    }
  }
  ui.noClip();
  ui.text(r.x + 4 * S, r.y - 20 * S, big ? (cv.follow ? "Chart - wheel zoom - drag to pan - M to close" : "Chart - F to follow boat - M to close") : "Chart - M or click to enlarge", 11, rgba(0xffffff, 0.85f));
}

}  // namespace lfx

// LfxGame: the game shell's rules side - menu settings and their storage, the club series, the weather forecast for the
// menu (monthly climate or the live forecast), starting and running a race with the player's controls and helpers, the
// coach, and everything the HUD, the chart, the results and the sound read each frame. Ported from v1.6 game.cpp with
// the drawing left to the Godot scripts.
#include "lfx_common.h"
#include <godot_cpp/classes/image.hpp>
#include <godot_cpp/variant/packed_byte_array.hpp>

#include "sim/depth.h"
#include "sim/env.h"
#include "sim/geo.h"
#include "sim/liveweather.h"
#include "sim/scenery.h"
#include "json.hpp"
#include <algorithm>
#include <cstdio>
#include <fstream>
#include <map>
#include <set>
#include <deque>

namespace lfxg {
using namespace lfx;
using json = nlohmann::json;
Ref<RefCounted> wrapSim(const std::shared_ptr<Sim>& s);   // lfx_ext.cpp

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
static const double CLEN[] = {0.55, 0.8, 1.15};
static const double TOD[] = {14, 10, 18.5, 12, 20.3, 22}; static const int NTOD = 6;
static const double WARPS[] = {1, 2, 4, 8, 16, 32, 60};
static const char* M3[] = {"jan", "feb", "mar", "apr", "may", "jun", "jul", "aug", "sep", "oct", "nov", "dec"};
static const char* MONTH_N[] = {"January", "February", "March", "April", "May", "June", "July", "August", "September", "October", "November", "December"};
static const char* compass8(double d) { static const char* N[] = {"N", "NE", "E", "SE", "S", "SW", "W", "NW"}; return N[(int)std::floor(wrap360(d + 22.5) / 45) % 8]; }

template <typename... A> static std::string fv(const char* f, A... a) { char b[240]; std::snprintf(b, sizeof b, f, a...); return b; }
static double w180(double a) { a = std::fmod(a + 180.0, 360.0); if (a < 0) a += 360; return a - 180; }
// ---------------------------------------------------------------- drills
// Short practice races built round one lesson: a set pattern of wind shifts (Env pattern 1-5), one coach boat or a fleet,
// one lap, and a tip. The game keeps score of how much of each leg was sailed on the favoured tack or gybe.
struct Drill { const char* id; const char* title; const char* tip; int pattern; int fleet; const char* focus; const char* why = nullptr; };
static const Drill DRILLS[] = {
  {"headers", "Tack on the headers", "The wind swings 10 degrees each way every minute or two. Tack when you are headed.", 1, 1, "up",
   "on the lifted tack your bow points closer to the mark, so every metre sailed takes you further toward it. When the wind heads you, the other tack has become the lifted one. Tacking on each header keeps you on the short side of a zigzag; staying on a headed tack sails the long side."},
  {"slow", "Play the slow swing", "Each swing takes a whole beat: start on the lifted tack and stay on it until it heads you.", 2, 1, "up",
   "a slow swing is still an oscillation, only there is time for just one or two tacks. The lifted tack is the one to be on, and the tack comes when the wind has swung through its average and starts to head you - not at every wobble."},
  {"persistent", "Sail into the new wind", "The wind will keep turning one way all beat. Go first toward the side it is turning to.", 5, 1, "up",
   "when the wind keeps turning one way and does not come back, the boat nearer the new wind is lifted more and more on her final tack to the mark, while the boat that stayed on the 'lifted' tack sails a great circle round the outside. Take the header first, toward the shift, and come back on the lift."},
  {"seabreeze", "Sea breeze: go right", "The breeze flickers but keeps veering, turning to the right. Favour the right side of the beat.", 3, 1, "up",
   "a sea breeze veers through the afternoon (in the northern hemisphere) as the turning of the Earth catches up with it. That is a persistent shift to the right, so the right-hand side of the beat gains, whatever the small flickers say."},
  {"front", "The front", "A front will swing the wind 35 degrees early in the race. Stay near the middle, then take the lifted tack.", 4, 1, "up",
   "nobody knows the minute a front arrives. A boat out in a corner wins big or loses big; a boat near the middle can take the new lifted tack at once whichever way it goes. When you cannot predict a shift, keep your options open."},
  {"gybe", "Gybe on the lifts", "Downwind it is the other way round: when a shift points you above the mark, gybe.", 1, 1, "down",
   "downwind you want the gybe that lets you point lowest toward the mark at full speed, and that is the headed one. A lift forces you to sail higher, away from the mark, so a lift is the signal to gybe - the mirror image of the beat."},
  {"start", "Hit the line at the gun", "Seven boats. Be on the line at full speed when the gun goes.", 0, 7, "start",
   "a boat that crosses two seconds late at full speed loses a length; a boat on time but stopped loses five while she accelerates, and sails in everyone's dirty air afterwards. Speed at the gun matters more than the perfect spot on the line."},
  {"laylines", "Call the layline", "Steady wind, no hints. Tack for the windward mark when you can just lay it: not early, not late.", 0, 1, "lay",
   "the layline is where the other tack just fetches the mark. Past it, every metre is sailed for nothing and any header is a pure loss, because you can no longer use it. Short of it you need two more tacks. From a distance, tack when the mark is square abeam on the windward side; closer in, a little before."},
  {"cover", "Cover the boat behind", "You start the beat just ahead of one boat. Stay between her and the mark, and tack when she tacks.", 0, 1, "cover",
   "the boat ahead cannot be passed while she stays between her rival and the mark, because both then sail in the same wind and whatever shift helps one helps the other. Tack when she tacks. Sitting on her wind as well slows her and usually makes her tack away - so stay with her."},
  {"puffs", "Ride the puffs downwind", "Gusty wind. On the run, steer for the dark patches and stay in them as long as you can.", 0, 1, "puff",
   "downwind you sail with the puffs, so a gust that would pass in thirty seconds on a beat can carry you for minutes. Look back upwind for dark water, gybe to meet it, and bear away in it to stay with it longer; in the lulls head up a little to reach the next one."},
  {"finish", "Finish at the favoured end", "The finish line is not square to the course. Cross it at the end that is nearer to you.", 0, 1, "finish",
   "a finish line is rarely square. The race ends the moment any part of the boat crosses any part of the line, so the nearer end is simply a shorter race. On the last leg look at both ends early and aim for the one that is closer along your course."},
  // rules situations (Sim::placeSituation): you and one other boat, already racing and about to meet
  {"sit_port", "Port tack meets starboard", "You are on port tack. The boat coming from your right is on starboard and has right of way: pass behind her, or tack.", 0, 1, "sit"},
  {"sit_stbd", "Starboard tack: hold your course", "You are on starboard tack. The boat on port must keep clear of you: hold a steady course and watch her.", 0, 1, "sit"},
  {"sit_windward", "Windward boat keeps clear", "Same tack, side by side. You are the windward boat and she is turning up toward you: keep clear of her.", 0, 1, "sit"},
  {"sit_leeward", "Leeward boat's rights", "Same tack, side by side. You are the leeward boat: the boat to windward must keep clear of you. Hold your course.", 0, 1, "sit"},
  {"sit_astern", "Catching a boat from astern", "You are faster and right behind her. A boat clear astern keeps clear: steer round her, do not touch.", 0, 1, "sit"},
  {"sit_portlay", "Port tack at the windward mark", "You are coming in to the windward mark on port. The starboard-tack boat still has right of way here.", 0, 1, "sit"},
  {"sit_markin", "Leeward mark: inside boat", "You are the inside boat going into the zone. She must give you room to round: take it, close to the mark.", 0, 1, "sit"},
  {"sit_markout", "Leeward mark: outside boat", "You are the outside boat going into the zone. Give the inside boat room to round the mark.", 0, 1, "sit"},
};
static const int NDRILLS = (int)(sizeof(DRILLS) / sizeof(DRILLS[0]));
static const Drill* findDrill(const std::string& id) { for (auto& d : DRILLS) if (id == d.id) return &d; return nullptr; }

// ---------------------------------------------------------------- settings
struct MenuCfg {
  std::string mode = "buoy", boat = "ilca7", season = "jul", distanceRace = "niag_roch";
  int port = -1, windDir = 0;
  double tws = 12, gust = 0.5, shift = 0.5, fleet = 7, skill = 0.75; int clen = 1, laps = 2, tod = 0;
  bool rules = true, twoTurns = true, aTrim = true, aHike = true, aHelm = true, aLay = true;
  bool aiWatch = false, aiSteer = false, aiTactics = false, aiStart = false, coach = true;
  bool seaBreeze = true, front = false, mixed = false, climate = true, autoQ = true;
  bool liveWx = false; int liveDay = 0, liveHour = 14;
  int seasonRaces = 6, crewMode = 0;
  std::string courseType = "wl", teamCourse = "dig_n", startFlag = "P"; bool scp = false, protests = true, aiShifts = true; int teamSize = 3;
  int windPattern = 0; std::string drill = "headers";
  int hullPaint = 0, stripePaint = 0; std::string boatName;   // the player's own livery: hull and stripe colours (0xRRGGBB, 0 = as the class comes / none) and a name for the transom
  std::string extra = "{}";   // the Godot shell's own settings (graphics, audio, keys), kept as JSON text
  json toJson() const {
    return {{"mode", mode}, {"boat", boat}, {"season", season}, {"distanceRace", distanceRace}, {"port", port}, {"windDir", windDir}, {"tws", tws}, {"gust", gust}, {"shift", shift},
            {"fleet", fleet}, {"skill", skill}, {"clen", clen}, {"laps", laps}, {"tod", tod}, {"rules", rules}, {"twoTurns", twoTurns}, {"aTrim", aTrim}, {"aHike", aHike}, {"aHelm", aHelm}, {"aLay", aLay},
            {"aiWatch", aiWatch}, {"aiSteer", aiSteer}, {"aiTactics", aiTactics}, {"aiStart", aiStart}, {"coach", coach}, {"seaBreeze", seaBreeze}, {"front", front}, {"mixed", mixed}, {"seasonRaces", seasonRaces}, {"crewMode", crewMode}, {"climate", climate},
            {"courseType", courseType}, {"teamCourse", teamCourse}, {"startFlag", startFlag}, {"scp", scp}, {"protests", protests}, {"aiShifts", aiShifts}, {"teamSize", teamSize}, {"liveWx", liveWx}, {"liveDay", liveDay}, {"liveHour", liveHour}, {"autoQ", autoQ}, {"windPattern", windPattern}, {"drill", drill},
            {"hullPaint", hullPaint}, {"stripePaint", stripePaint}, {"boatName", boatName}};
  }
  void fromJson(const json& j) {
    auto S = [&](const char* k, std::string& v) { if (j.contains(k) && j[k].is_string()) v = j[k].get<std::string>(); };
    auto D = [&](const char* k, double& v) { if (j.contains(k) && j[k].is_number()) v = j[k].get<double>(); };
    auto I = [&](const char* k, int& v) { if (j.contains(k) && j[k].is_number()) v = (int)std::lround(j[k].get<double>()); };
    auto B = [&](const char* k, bool& v) { if (j.contains(k) && j[k].is_boolean()) v = j[k].get<bool>(); };
    S("mode", mode); S("boat", boat); S("season", season); S("distanceRace", distanceRace); I("port", port); I("windDir", windDir); D("tws", tws); D("gust", gust); D("shift", shift);
    D("fleet", fleet); D("skill", skill); I("clen", clen); I("laps", laps); I("tod", tod); B("rules", rules); B("twoTurns", twoTurns); B("aTrim", aTrim); B("aHike", aHike); B("aHelm", aHelm); B("aLay", aLay);
    B("aiWatch", aiWatch); B("aiSteer", aiSteer); B("aiTactics", aiTactics); B("aiStart", aiStart); B("coach", coach); B("seaBreeze", seaBreeze); B("front", front); B("mixed", mixed); I("seasonRaces", seasonRaces); I("crewMode", crewMode); B("climate", climate);
    S("courseType", courseType); S("teamCourse", teamCourse); S("startFlag", startFlag); B("scp", scp); B("protests", protests); B("aiShifts", aiShifts); I("teamSize", teamSize); B("liveWx", liveWx); I("liveDay", liveDay); I("liveHour", liveHour); B("autoQ", autoQ); I("windPattern", windPattern); S("drill", drill);
    I("hullPaint", hullPaint); I("stripePaint", stripePaint); S("boatName", boatName);
    hullPaint &= 0xffffff; stripePaint &= 0xffffff; if (boatName.size() > 20) boatName.resize(20);
    windPattern = std::max(0, std::min(5, windPattern)); if (!findDrill(drill)) drill = "headers";
    liveDay = std::max(-1, std::min(6, liveDay)); liveHour = std::max(0, std::min(23, liveHour)); if (tod < 0 || tod >= NTOD) tod = 0;
    if (Env::monthOf(season) < 0 || season.size() != 3) { int m = Env::monthOf(season); season = M3[m >= 0 && m < 12 ? m : 6]; }
    clen = std::max(0, std::min(2, clen)); laps = std::max(1, std::min(3, laps)); fleet = std::max(1.0, std::min(14.0, fleet));
  }
  void load() {
    std::string s; try { s = readFile(userPath("settings.json")); } catch (...) { return; } if (s.empty()) return;
    try { json j = json::parse(s); fromJson(j); if (j.contains("godot")) extra = j["godot"].dump(); } catch (...) {}
  }
  void save() const {
    json j = toJson(); try { j["godot"] = json::parse(extra); } catch (...) {}
    std::ofstream f(userPath("settings.json")); f << j.dump(1);
  }
};

struct SeasonData {   // a club series: low-point scoring, one discard from race 4
  bool active = false; std::string boat; int port = 0, planned = 6;
  std::vector<std::string> names; std::vector<std::vector<int>> points; std::string file = "season.json";
  void load() {
    std::string s; try { s = readFile(userPath(file)); } catch (...) { return; } if (s.empty()) return;
    try { json j = json::parse(s); active = j.value("active", false); boat = j.value("boat", std::string()); port = j.value("port", 0); planned = j.value("planned", 6);
          names = j.value("names", std::vector<std::string>()); points = j.value("points", std::vector<std::vector<int>>()); } catch (...) { active = false; }
  }
  void save() const { json j = {{"active", active}, {"boat", boat}, {"port", port}, {"planned", planned}, {"names", names}, {"points", points}}; std::ofstream f(userPath(file)); f << j.dump(1); }
  void reset(const std::string& b, int p, int n) { active = true; boat = b; port = p; planned = n; names.clear(); points.clear(); save(); }
  std::vector<std::pair<int, double>> standings() const {
    std::vector<std::pair<int, double>> r;
    for (size_t i = 0; i < names.size(); i++) {
      std::vector<int> ps; for (auto& race : points) if (i < race.size()) ps.push_back(race[i]);
      double tot = 0; for (int x : ps) tot += x;
      if (ps.size() >= 4) tot -= *std::max_element(ps.begin(), ps.end());
      r.push_back({(int)i, tot});
    }
    std::sort(r.begin(), r.end(), [](auto& a, auto& b) { return a.second < b.second; });
    return r;
  }
};

// ---------------------------------------------------------------- career
// A ladder of five series, each a step up in boat, fleet and opposition. A series is scored like the club series
// (low points, one discard from race four); a place in the top three moves you up, anything else sails it again.
struct CareerStage { const char* title; const char* boat; const char* venue; int races, fleet; double skill; int need; const char* blurb; };
static const CareerStage CAREER[] = {
  {"Club dinghy series", "ilca7", "", 4, 5, 0.55, 3, "Lasers at your home club: a small fleet of club sailors, and nobody to blame but yourself."},
  {"Club keelboats", "j24", "", 5, 7, 0.68, 3, "J/24s at your home club: more boats on the line, a crew to move about, a spinnaker to fly."},
  {"Sportboat circuit", "j70", "Royal Canadian Yacht Club", 5, 9, 0.80, 3, "The J/70 fleet at Toronto: quick boats, sharp starts, and sailors who play the shifts."},
  {"Offshore one-designs", "j105", "New York Yacht Club", 6, 9, 0.90, 3, "J/105s off Newport: a sea breeze, a tide, and a deep fleet."},
  {"Grand prix", "tp52", "Royal Yacht Squadron", 6, 9, 1.0, 3, "TP52s on the Solent: the top of the sport."}};
static const int NCAREER = (int)(sizeof(CAREER) / sizeof(CAREER[0]));
struct CareerData {
  int stage = 0, home = -1, tries = 0; bool won = false; std::string last;
  void load() { try { json j = json::parse(readFile(userPath("career.json"))); stage = clampd(j.value("stage", 0), 0, NCAREER - 1); home = j.value("home", -1); tries = j.value("tries", 0); won = j.value("won", false); last = j.value("last", std::string()); } catch (...) {} }
  void save() const { json j = {{"stage", stage}, {"home", home}, {"tries", tries}, {"won", won}, {"last", last}}; std::ofstream f(userPath("career.json")); f << j.dump(1); }
};

// ---------------------------------------------------------------- chart raster (progressive, CPU)
static const double CHART_BANDS[6] = {0, 2, 5, 10, 20, 50};
static const uint8_t CHART_FILL[6][3] = {{126, 182, 222}, {154, 201, 234}, {186, 220, 242}, {214, 235, 248}, {236, 245, 251}, {250, 252, 253}};
static const uint8_t LAND[3] = {240, 227, 190};
static void depthColor(double x, double z, uint8_t* o, int8_t& b) {
  DepthInfo d = Geo::depthAt(x, z);
  if (d.depth < 0) { o[0] = LAND[0]; o[1] = LAND[1]; o[2] = LAND[2]; b = -1; }
  else {
    b = 0; while (b < 5 && d.depth >= CHART_BANDS[b + 1]) b++;
    for (int k = 0; k < 3; k++) o[k] = (d.src == 0 || d.src == 3) ? (uint8_t)(CHART_FILL[b][k] * 0.92 + 18) : CHART_FILL[b][k];
  }
  o[3] = 255;
}
static Ref<Image> makeImage(int n, const std::vector<uint8_t>& px) {
  PackedByteArray a; a.resize((int64_t)px.size()); std::memcpy(a.ptrw(), px.data(), px.size());
  return Image::create_from_data(n, n, false, Image::FORMAT_RGBA8, a);
}
// The map (the tactics view's background): land coloured by what is on it, shaded by its slope, with roads, buildings
// and harbour walls drawn in. Alpha 0 marks land, 255 water (the view's shaders colour the two differently).
static const uint8_t MAP_LAND[11][3] = {{217, 211, 184}, {166, 196, 146}, {190, 216, 160}, {222, 208, 192}, {205, 197, 204}, {241, 229, 178}, {180, 206, 190}, {223, 219, 168}, {184, 218, 154}, {199, 206, 160}, {193, 189, 178}};
static void mapLand(double x, double z, uint8_t* o) {
  int lu = Scenery::loaded() ? Scenery::landuse(x, z) : 0; if (lu < 0 || lu > 10) lu = 0;
  o[0] = MAP_LAND[lu][0]; o[1] = MAP_LAND[lu][1]; o[2] = MAP_LAND[lu][2]; o[3] = 0;
}
struct Raster {
  std::string key; double cx = 0, cz = 0, span = 0; int res = 0, row = 0; bool done = true, detail = false;
  std::vector<uint8_t> img; std::vector<int8_t> band; std::vector<float> elev;
  void finishMap() {
    double step = span / res, x0 = cx - span / 2, z0 = cz - span / 2;
    // hill shading: the light comes from the north-west, so slopes facing it are lighter and the far sides darker
    for (int j = 0; j < res - 1; j++) for (int i = 0; i < res - 1; i++) {
      size_t a = (size_t)j * res + i; if (band[a] != -1 || band[a + res + 1] != -1) continue;
      double sl = (elev[a + res + 1] - elev[a]) / (step * 1.414), k = clampd(1.0 + 1.6 * std::atan(sl * 3.0) / 1.5708 * 0.35, 0.72, 1.16);
      uint8_t* d = &img[a * 4]; for (int c = 0; c < 3; c++) d[c] = (uint8_t)clampd(d[c] * k, 0, 255);
    }
    // harbour walls, piers and breakwaters
    static const uint8_t STONE[3] = {120, 116, 110}, DECK[3] = {150, 132, 110};
    double w = res * step;
    if (step < 40) for (size_t h = 0; h < Geo::harbours.size(); h++) {
      const Geo::Harbour& H = Geo::harbours[h]; if (H.area) continue; const std::vector<V2>& P = Geo::harbourXZ(h); if (P.size() < 2) continue;
      bool pier = H.type == "pier"; double wd = std::max(H.width > 0 ? H.width : (pier ? 2.5 : 6.0), step), r = std::max(0.5, wd / step * 0.5);
      for (size_t k = 0; k + 1 < P.size(); k++) {
        V2 a = P[k], b = P[k + 1];
        if (std::max(a.x, b.x) < x0 || std::min(a.x, b.x) > x0 + w || std::max(a.z, b.z) < z0 || std::min(a.z, b.z) > z0 + w) continue;
        double ax = (a.x - x0) / step, az = (a.z - z0) / step, bx = (b.x - x0) / step, bz = (b.z - z0) / step; int n = std::max(1, (int)std::ceil(std::hypot(bx - ax, bz - az) * 2));
        for (int q = 0; q <= n; q++) {
          double x = ax + (bx - ax) * q / n, z = az + (bz - az) * q / n;
          for (int j = (int)std::floor(z - r); j <= (int)std::floor(z + r); j++) for (int i = (int)std::floor(x - r); i <= (int)std::floor(x + r); i++) {
            if (i < 0 || j < 0 || i >= res || j >= res) continue;
            if (r > 0.75 && (i + 0.5 - x) * (i + 0.5 - x) + (j + 0.5 - z) * (j + 0.5 - z) > r * r) continue;
            uint8_t* d = &img[((size_t)j * res + i) * 4]; const uint8_t* c = pier ? DECK : STONE; d[0] = c[0]; d[1] = c[1]; d[2] = c[2]; d[3] = 0;
          }
        }
      }
    }
    Scenery::drawMap(img.data(), res, x0, z0, step);
  }
  Ref<Image> request(double ncx, double ncz, double nspan, int nres) {
    char k[96]; std::snprintf(k, 96, "%.0f:%.0f:%.0f:%d:%d", ncx, ncz, nspan, nres, Geo::regionVersion());
    if (key == k) return Ref<Image>();
    key = k; cx = ncx; cz = ncz; span = nspan; res = std::max(16, std::min(1200, nres)); row = 0; done = false;
    img.assign((size_t)res * res * 4, 0); band.assign((size_t)res * res, 0); if (detail) elev.assign((size_t)res * res, 0);
    const int r = 64; std::vector<uint8_t> p((size_t)r * r * 4); double st = span / r; int8_t b;   // quick preview so the chart is never blank
    for (int j = 0; j < r; j++) for (int i = 0; i < r; i++) {
      double x = cx - span / 2 + (i + 0.5) * st, z = cz - span / 2 + (j + 0.5) * st; uint8_t* o = &p[((size_t)j * r + i) * 4];
      depthColor(x, z, o, b); if (detail && b == -1) mapLand(x, z, o);
    }
    return makeImage(r, p);
  }
  Ref<Image> work(double budgetMs) {
    if (done || res == 0) return Ref<Image>();
    double t0 = nowMs(), step = span / res, x0 = cx - span / 2, z0 = cz - span / 2;
    while (row < res && nowMs() - t0 < budgetMs) {
      int j = row;
      for (int i = 0; i < res; i++) {
        double x = x0 + (i + 0.5) * step, z = z0 + (j + 0.5) * step; size_t a = (size_t)j * res + i;
        depthColor(x, z, &img[a * 4], band[a]);
        if (detail && band[a] == -1) { mapLand(x, z, &img[a * 4]); elev[a] = (float)Geo::elevation(x, z).h; }
      }
      row++;
    }
    if (row < res) return Ref<Image>();
    if (detail) finishMap();
    for (int j = 1; j < res; j++) for (int i = 1; i < res; i++) {   // depth contours and the shoreline
      int8_t a = band[j * res + i], l = band[j * res + i - 1], u = band[(j - 1) * res + i];
      if (a != l || a != u) {
        uint8_t* d = &img[((size_t)j * res + i) * 4];
        if (a == -1 || l == -1 || u == -1) { d[0] = 90; d[1] = 80; d[2] = 60; if (detail) d[3] = 0; }
        else { d[0] = (uint8_t)std::max(0, d[0] - 70); d[1] = (uint8_t)std::max(0, d[1] - 55); d[2] = (uint8_t)std::max(0, d[2] - 30); }
      }
    }
    done = true; return makeImage(res, img);
  }
};
static std::string shortName(std::string n) {
  for (const char* s : {" Lighted Buoy", " Lighted Bell Buoy", " Lighted Whistle Buoy", " Buoy", " Light", " Daybeacon"}) { auto p = n.find(s); if (p != std::string::npos) n = n.substr(0, p); }
  return n;
}

// ---------------------------------------------------------------- the game
class LfxGame : public RefCounted {
  GDCLASS(LfxGame, RefCounted)
  MenuCfg mc; SeasonData season, cseason; CareerData career;
  bool careerOn() const { return mc.mode == "career"; }
  bool seriesMode() const { return mc.mode == "season" || mc.mode == "career"; }
  SeasonData& series() { return careerOn() ? cseason : season; }
  const SeasonData& series() const { return careerOn() ? cseason : season; }
  const CareerStage& stage() const { return CAREER[std::max(0, std::min(NCAREER - 1, career.stage))]; }
  int stagePort() const {
    const char* v = stage().venue;
    if (v[0]) for (size_t i = 0; i < Geo::ports.size(); i++) if (Geo::ports[i].name.find(v) != std::string::npos) return (int)i;
    return career.home >= 0 && career.home < (int)Geo::ports.size() ? career.home : mc.port;
  } std::vector<int> venueOrder; bool booted = false; std::string lastError;
  std::shared_ptr<Sim> sim; SimConfig lastCfg; bool haveLast = false; bool seasonScored = false;
  std::weak_ptr<Sim> backdrop;
  // player controls (set_input) and helpers
  double inSteer = 0, inSheet = 0, inJib = 0, inHike = 0, inCtl = 0; bool chartOpen = false;
  double acc = 0, timeScale = 1, manualTrimT = -1e9, helmHold = 0, shoalT = -99, coachT = 0;
  // Race review: every boat's position and heading, sampled every `dt` seconds of race time from a minute before
  // the gun. Long races halve the sample rate instead of growing without bound.
  // ---- drills: favoured tack / gybe bookkeeping ----
  const Drill* drillOn = nullptr;
  struct DrillStats { double upFav = 0, upAll = 0, dnFav = 0, dnAll = 0, startDelay = -1, startSpeed = 0; int tacks = 0, gybes = 0, lastTack = 0; std::string cue;
    double layReach = -1, layTackT = -1, over = -1; int afterLay = 0;                                  // laylines: when the layline was reached, metres sailed past it, tacks after
    double covAll = 0, covShadow = 0, covSame = 0, covAhead = 0; int covWon = 0;                         // covering
    double pfAll = 0, pfSum = 0, pfAllC = 0, pfSumC = 0;                                               // puffs: wind had / mean wind, you and the coach boat
    double finT = -1, finGain = 0; int finEnd = 0; bool finDone = false; } ds;                         // finishing: where on the line, which end was nearer and by how much
  // Which tack (upwind) or gybe (downwind) points closer to the next mark, and by how much (degrees; > 0 = the one you're on)
  // The wind's average direction over the last few minutes (a unit vector): what a shift is measured against
  double wavX = 0, wavZ = 0; bool wavOn = false;
  void windTrack(double dt) {
    if (!sim || dt <= 0) return; double a = sim->player->twdW * D2R, k = wavOn ? std::min(1.0, dt / 240.0) : 1.0;
    wavX += (std::sin(a) - wavX) * k; wavZ += (std::cos(a) - wavZ) * k; wavOn = true;
  }
  // Is the player on the better tack (upwind) or gybe (downwind)? margin > 0: yes, by that many degrees.
  //   Between the laylines it is the shift that decides: the wind against its recent average. Upwind the lifted tack is
  //   the better one; downwind the headed gybe is. lay = +1 when this tack already fetches the mark, -1 when the other does.
  PackedFloat32Array tacWind; double tacWindAt = -1e18, tacWindSpan = 0, tacWindX = 0, tacWindZ = 0;   // tactics(): the wind grid and when / where it was made
  double bendTipT = -1e9;
  double surfT = 0;                          // > 0 while the player is being carried by a wave (HUD)
  int trendPref = 0; double trendDeg = 0;   // set by favoured(): the tack toward a wind that keeps turning (+1 starboard)
  bool favoured(const Boat& b, bool& up, double& margin, int* lay = nullptr) {
    V2 T; if (lay) *lay = 0;
    if (!sim->course || !b.race.started || b.race.finished || !legTarget(b, T)) return false;
    double twd = b.twdW, brg = std::atan2(T.x - b.x, -(T.z - b.z)) * R2D; up = std::fabs(w180(brg - twd)) < 90;
    double shift = wavOn ? w180(twd - std::atan2(wavX, wavZ) * R2D) : 0; int s = b.tack();
    margin = (up ? 1 : -1) * s * shift;
    // A wind that keeps turning one way (sea breeze, persistent shift) turns the rule over: upwind the tack to be on is
    // the one heading toward the side it is turning to, even though that tack is the headed one. The game knows the
    // pattern, so the score uses where the wind is going over the next five minutes.
    trendPref = 0;
    if (up && (Env::S.pattern == 3 || Env::S.pattern == 5)) {
      double tr = Env::patternShift(sim->t + 300) - Env::patternShift(sim->t);
      if (std::fabs(tr) > 2) { trendPref = tr > 0 ? -1 : 1; trendDeg = tr; margin = (s == trendPref ? 1 : -1) * std::max(5.0, std::fabs(tr)); }
    }
    Polar pol = polar(b.spec->id, std::max(2.0, b.twsW / KN)); double ang = up ? pol.up : std::min(pol.dn, 165.0);
    // which side of each layline the mark lies: positive = the mark is inside (to leeward of) that tack's course, so it cannot be fetched yet
    auto need = [&](int tk) { return -(up ? 1 : -1) * tk * w180(twd - tk * ang - brg); };
    double cur = need(s), oth = need(-s), dist = std::hypot(T.x - b.x, T.z - b.z);
    if (dist > b.spec->loa * 3) {
      if (cur <= 2) { if (lay) *lay = 1; margin = std::max(margin, 5.0); }
      else if (oth <= 2) { if (lay) *lay = -1; margin = std::min(margin, -5.0 - cur * 0.2); }
    }
    return true;
  }
  // ---- rules situations: what happened when the two boats met ----
  struct Sit { bool on = false, done = false, tacked = false; double t = 0, dmin = 1e9, tmin = 0, hdg0 = 0, turn = 0, endT = -1, cross = 0; int tack0 = 0, leg0 = 0; bool good = false; std::vector<std::string> lines; } sit;
  void sitTrack(double dt) {
    if (!sit.on || sit.done || !sim || sim->boats.size() < 2 || dt <= 0) return;
    Boat& b = *sim->player; Boat& o = *sim->boats[1]; double loa = b.spec->loa;
    if (sit.t == 0) { sit.hdg0 = b.hdgDeg(); sit.tack0 = b.tack(); sit.leg0 = b.race.leg; }
    sit.t += dt; double d = std::hypot(b.x - o.x, b.z - o.z);
    if (d < sit.dmin) { sit.dmin = d; sit.tmin = sit.t; V2 f = o.fwd(); sit.cross = (b.x - o.x) * f.x + (b.z - o.z) * f.z; sit.turn = std::max(sit.turn, std::fabs(w180(b.hdgDeg() - sit.hdg0))); if (b.tack() != sit.tack0) sit.tacked = true; }
    ds.cue = drillOn->tip;
    bool mark = std::string(drillOn->id).rfind("sit_mark", 0) == 0;
    if (sit.endT < 0) {
      if (!b.race.penaltyRule.empty() || !o.race.penaltyRule.empty()) sit.endT = sit.t + 3.5;
      else if (mark ? b.race.leg > sit.leg0 && o.race.leg > sit.leg0 : sit.t > sit.tmin + 7 && d > sit.dmin + loa * 3) sit.endT = sit.t + (mark ? 5 : 1);
      else if (sit.t > (mark ? 100 : 75)) sit.endT = sit.t;
    }
    if (sit.endT >= 0 && sit.t >= sit.endT) sitJudge();
  }
  void sitJudge() {
    Boat& b = *sim->player; Boat& o = *sim->boats[1]; std::string id = std::string(drillOn->id).substr(4); auto& L = sit.lines; L.clear();
    std::string mine = b.race.penaltyRule, hers = o.race.penaltyRule; double gap = std::max(0.0, sit.dmin - b.spec->beam), dodge = o.ai ? o.ai->script.dodge : 0;
    auto rule = [](const std::string& r) { size_t k = r.find(" ("); return k == std::string::npos ? r : r.substr(0, k); };
    bool keep = id == "port" || id == "windward" || id == "astern" || id == "portlay" || id == "markout"; sit.good = false;
    if (keep) {
      if (!mine.empty()) {
        L.push_back("You did not keep clear: " + rule(mine) + ".");
        L.push_back(id == "port" || id == "portlay" ? "A port-tack boat keeps clear of a starboard-tack boat. Decide early: bear away and pass behind her stern, or tack well before you reach her." :
                    id == "windward" ? "The windward boat keeps clear of the leeward boat. When she turns up toward you, turn up too, or tack away." :
                    id == "astern" ? "A boat clear astern keeps clear of the boat ahead. Pick a side and steer round her with room to spare." :
                    "The outside boat gives the inside boat room to sail to the mark and round it. Swing wide before the zone and let her in.");
      } else if (!hers.empty()) { L.push_back("She was penalised (" + rule(hers) + "), not you: you kept clear."); sit.good = true; }
      else if ((id == "port" || id == "portlay") && dodge > 12) {
        L.push_back(fv("No contact - but she had to turn %.0f degrees to miss you. Keeping clear means she can sail her course without doing anything about you. In a race she would protest and win.", dodge));
        L.push_back("Cross ahead only when you are sure; otherwise bear away early and pass close behind her stern.");
      } else {
        sit.good = true;
        if (id == "port" || id == "portlay") L.push_back(sit.tacked ? fv("You kept clear by tacking away (closest %.0f m).", gap) : sit.cross > 0 ? fv("You crossed ahead of her with %.0f m to spare. Legal - she did not have to alter course - but only try it when you are sure.", gap) : fv("You kept clear by passing behind her stern (%.0f m away). The closer you shave it, the less ground you lose.", gap));
        else if (id == "windward") L.push_back(fv("You kept clear of the leeward boat (never closer than %.0f m). She may luff you, but must give you room to respond.", gap));
        else if (id == "astern") L.push_back(sit.cross > 0 ? fv("You sailed round her without touching (%.0f m clear). Once you are overlapped to leeward you have right of way; overlapped to windward you still keep clear.", gap) : fv("You stayed clear behind her (%.0f m). To get past, pick a side and steer round.", gap));
        else L.push_back("You gave her room and both boats got round. Next time slow a little early and turn in close behind her: wide in, tight out.");
        if (id == "portlay") L.push_back("Remember: rule 18 (mark-room) does not apply between boats on opposite tacks on a beat. At the windward mark port still gives way to starboard.");
      }
    } else {
      if (!hers.empty()) { L.push_back("She broke a rule (" + rule(hers) + ") - you were in the right. In a race you would hail \"Protest\"."); sit.good = true; }
      else if (!mine.empty()) {
        L.push_back("You were penalised: " + rule(mine) + ".");
        L.push_back(id == "markin" ? "You are owed room to round - but you must still not touch the mark, and room is only what you need to round it." : "Right of way is not a licence to hit her: if you change course you must give her room to keep clear (rule 16), and avoid contact if you can (rule 14).");
      } else if ((id == "stbd" || id == "leeward") && (sit.tacked || sit.turn > 20)) {
        L.push_back(sit.tacked ? "You had right of way but tacked away." : fv("You had right of way but turned %.0f degrees away from her.", sit.turn));
        L.push_back("No rule against that, but you gave away ground you were owed. Hold a steady course and let her do the avoiding - and keep it steady: a right-of-way boat that alters course must give the other room to keep clear (rule 16).");
      } else {
        sit.good = true;
        if (id == "stbd") L.push_back(fv("You held your course and the port-tack boat kept clear (she passed %.0f m away). Exactly right.", gap));
        else if (id == "leeward") L.push_back(fv("You held your course and the windward boat kept clear (never closer than %.0f m). You may also luff her - slowly enough that she can respond.", gap));
        else L.push_back("You took your room and rounded inside her. She had to give it: you were overlapped inside when the first of you reached the zone.");
      }
    }
    sit.done = true; double rc = sim->raceClock();
    for (auto& q : sim->boats) if (!q->race.finished) { q->race.finished = true; q->race.finishT = rc + (q->isPlayer ? 0 : 1); }
  }
  Dictionary drillReport() {
    if (sit.on) { Dictionary d; d["title"] = S8(std::string(drillOn->title)); Array L; for (auto& l : sit.lines) L.push_back(S8(l)); d["lines"] = L; d["plain"] = true; return d; }
    Dictionary d; d["title"] = S8(std::string("Drill: ") + drillOn->title); Array L; Boat& b = *sim->player; std::string focus = drillOn->focus;
    auto pct = [](double a, double n) { return n > 1 ? a / n * 100 : -1.0; };
    double up = pct(ds.upFav, ds.upAll), dn = pct(ds.dnFav, ds.dnAll);
    bool own = focus == "lay" || focus == "cover" || focus == "puff" || focus == "finish"; double loa = b.spec->loa;
    if (focus == "lay") {
      if (ds.over >= 0) {
        L.push_back(S8(fv("You tacked for the mark %.0f m past the layline (%.1f boat lengths)", ds.over, ds.over / loa)));
        if (ds.afterLay > 0) L.push_back(S8(fv("and still needed %d more tack%s to get round", ds.afterLay, ds.afterLay == 1 ? "" : "s")));
        L.push_back(S8(ds.afterLay > 0 ? std::string("Not laid: you tacked onto a course that did not fetch. Go a little further before the tack") :
                       ds.over <= loa * 2.5 ? std::string("Spot on: you laid the mark with next to nothing wasted") :
                       ds.over <= loa * 6 ? std::string("A little late: a few lengths sailed for nothing") : std::string("Overstood: all of that was distance sailed for nothing. Tack sooner")));
      } else L.push_back(S8(fv("You got to the mark in %d tack%s without sailing out to the layline. That keeps your options open in a shifty wind; in a steady one each extra tack costs about three lengths", ds.tacks, ds.tacks == 1 ? "" : "s")));
    } else if (focus == "cover") {
      if (ds.covAll > 5) {
        L.push_back(S8(fv("You stayed upwind of her %.0f%% of the beat and on the same tack as her %.0f%%", ds.covAhead / ds.covAll * 100, ds.covSame / ds.covAll * 100)));
        L.push_back(S8(fv("She was in your dirty air %.0f%% of the time", ds.covShadow / ds.covAll * 100)));
      }
      L.push_back(S8(ds.covWon > 0 ? std::string("You rounded the windward mark ahead: the cover held") : ds.covWon < 0 ? std::string("She got to the windward mark first: when she tacked away you let her go") : std::string("Neither boat reached the windward mark")));
    } else if (focus == "puff") {
      if (ds.pfAll > 5) {
        double mine = ds.pfSum / ds.pfAll; L.push_back(S8(fv("On the run your wind averaged %.0f%% of the mean breeze", mine * 100)));
        if (ds.pfAllC > 5) L.push_back(S8(fv("The coach boat's averaged %.0f%%", ds.pfSumC / ds.pfAllC * 100)));
        L.push_back(S8(mine >= 1.06 ? std::string("Good: you spent the run in the puffs") : mine >= 1.0 ? std::string("About average: look back upwind for the dark patches and gybe to meet them") : std::string("You sailed in the lulls: when the water ahead is pale and smooth, gybe toward the dark water")));
      } else L.push_back(S8(std::string("You did not get far enough downwind to score the run")));
    } else if (focus == "finish") {
      if (ds.finDone) {
        const char* end = ds.finEnd < 0 ? "pin" : "committee boat"; bool right = ds.finEnd < 0 ? ds.finT <= 0.35 : ds.finT >= 0.65; double cost = ds.finGain * std::fabs((ds.finEnd < 0 ? 0.0 : 1.0) - ds.finT);
        L.push_back(S8(fv("You crossed %.0f%% of the way along the line from the pin to the committee boat", ds.finT * 100)));
        L.push_back(S8(fv("The %s end was favoured: it was %.0f m nearer", end, ds.finGain)));
        L.push_back(S8(right ? std::string("The right end: nothing given away") : fv("That cost you about %.0f m. Pick the end as you come down the last leg, not at the line", cost)));
      } else L.push_back(S8(std::string("You did not finish")));
    }
    if (!own) {
    if (focus == "start") {
      if (ds.startDelay >= 0) L.push_back(S8(fv("You crossed the line %.1f s after the gun at %.0f%% of your upwind speed", ds.startDelay, ds.startSpeed * 100)));
      L.push_back(S8(ds.startDelay < 0 ? std::string("You did not start") : ds.startDelay <= 3 && ds.startSpeed > 0.8 ? std::string("A sharp start: on time and at speed") :
                     ds.startDelay <= 3 ? std::string("On time, but slow: sheet in sooner so you hit the line at full speed") : std::string("Late: hold closer to the line and pull the trigger earlier")));
    }
    bool persist = Env::S.pattern == 3 || Env::S.pattern == 5;
    if (up >= 0) L.push_back(S8(persist ? fv("Upwind you were heading toward the new wind %.0f%% of the time (%d tacks)", up, ds.tacks) : fv("Upwind you were on the lifted tack %.0f%% of the time (%d tacks)", up, ds.tacks)));
    if (dn >= 0) L.push_back(S8(fv("Downwind you were on the better gybe %.0f%% of the time (%d gybes)", dn, ds.gybes)));
    double main = focus == "down" ? dn : focus == "start" ? -1 : up;
    if (main >= 0 && persist && focus == "up") L.push_back(S8(main >= 75 ? std::string("Sharp: you went toward the new wind early and stayed with it") : main >= 55 ? std::string("Good: you found the new wind, but a little late - commit to that side as soon as the turn shows") :
                                  std::string("Keep at it: when the wind keeps turning one way, the lifted tack is a trap - head toward the side it is turning to")));
    else if (main >= 0) L.push_back(S8(main >= 80 ? std::string("Sharp: you were on the right side of the shifts nearly all the time") : main >= 60 ? std::string("Good: a few shifts got away - tack (or gybe) a little sooner") :
                                  std::string("Keep at it: when the other ") + (focus == "down" ? "gybe" : "tack") + " points closer to the mark, change over"));
    }
    for (auto& o : sim->boats) if (!o->isPlayer && o->race.finished && b.race.finished && sim->boats.size() == 2) {
      double dt = b.race.finishT - o->race.finishT; L.push_back(S8(dt <= 0 ? fv("You beat the coach boat by %.0f s", -dt) : fv("The coach boat finished %.0f s ahead", dt)));
    }
    if (drillOn->why) L.push_back(S8(std::string("Why: ") + drillOn->why));
    d["lines"] = L; return d;
  }
  void drillTrack(double dt) {
    if (!drillOn || !sim || dt <= 0) return; Boat& b = *sim->player;
    if (sit.on) { sitTrack(dt); return; }
    std::string fo = drillOn->focus; double nowR = sim->raceClock(); Boat* ot = sim->boats.size() > 1 ? sim->boats[1].get() : nullptr;
    if (fo == "cover" && ot && ds.covWon == 0) {
      if (b.race.leg == 0 && ot->race.leg == 0) {
        ds.covAll += dt; if (sim->shadowAt(*ot) > 0.05) ds.covShadow += dt; if (ot->tack() == b.tack()) ds.covSame += dt;
        double a = b.twdW * D2R; if ((b.x - ot->x) * std::sin(a) - (b.z - ot->z) * std::cos(a) > 0) ds.covAhead += dt;
      } else ds.covWon = b.race.leg > 0 ? 1 : -1;
    }
    if (fo == "puff") {
      auto ride = [&](Boat& q, double& all, double& sum) { if (!q.race.started || q.race.finished || std::fabs(q.twa()) * R2D < 110) return; double mw = Env::meanWindAt(q.x, q.z, sim->t).tws; if (mw > 0.3) { all += dt; sum += dt * q.twsW / mw; } };
      ride(b, ds.pfAll, ds.pfSum); if (ot) ride(*ot, ds.pfAllC, ds.pfSumC);
    }
    if (fo == "finish" && b.race.finished && !ds.finDone && sim->course && !sim->course->legs.empty()) {
      ds.finDone = true; const Course& C = *sim->course; const Leg& L = C.legs.back(); V2 ab = L.b - L.a; double l2 = ab.x * ab.x + ab.z * ab.z;
      V2 pin = C.finA; bool aPin = std::hypot(L.a.x - pin.x, L.a.z - pin.z) < 6;
      double t = l2 > 1 ? clampd(((b.x - L.a.x) * ab.x + (b.z - L.a.z) * ab.z) / l2, 0, 1) : 0.5; ds.finT = aPin ? t : 1 - t;   // 0 at the pin, 1 at the committee boat
      V2 from = C.start.mid; int n = (int)C.legs.size(); if (n >= 2 && C.legs[n - 2].mark >= 0) { const Mark& M = C.marks[C.legs[n - 2].mark]; from = {M.x, M.z}; }
      double dp = std::hypot(C.finA.x - from.x, C.finA.z - from.z), dc = std::hypot(C.finB.x - from.x, C.finB.z - from.z); ds.finEnd = dp < dc ? -1 : 1; ds.finGain = std::fabs(dp - dc);
    }
    if (b.race.started && ds.startDelay < 0) { ds.startDelay = std::max(0.0, sim->raceClock()); Polar pol = polar(b.spec->id, std::max(2.0, b.twsW / KN)); double tgt = polarSpeed(b.spec->id, b.twsW / KN, pol.up); ds.startSpeed = tgt > 0.3 ? b.u / KN / tgt : 0; }
    bool up; double m; int lay = 0; ds.cue.clear();
    if (!favoured(b, up, m, &lay)) return;
    // (running dead downwind the wind flicks from one quarter to the other: a gybe only counts once the boat is clearly on the new one)
    int tk = b.tack(); double ta = std::fabs(b.twa()) * R2D;
    if (ta < 165 || ds.lastTack == 0) {
      if (ds.lastTack != 0 && tk != ds.lastTack) {
        if (up) ds.tacks++; else ds.gybes++;
        if (fo == "lay" && up && b.race.leg == 0) {   // the first tack made from on or past the layline is the layline call; tacks after it are repairs
          if (ds.over < 0 && ds.layReach >= 0) { ds.over = (nowR - ds.layReach) * std::max(0.5, b.u); ds.layTackT = nowR; } else if (ds.layTackT >= 0) ds.afterLay++;
        }
      }
      ds.lastTack = tk;
    }
    if (fo == "lay" && up && b.race.leg == 0 && ds.over < 0) { if (lay < 0) { if (ds.layReach < 0) ds.layReach = nowR; } else ds.layReach = -1; }
    if (std::fabs(m) >= 4) { if (up) { ds.upAll += dt; if (m > 0) ds.upFav += dt; } else { ds.dnAll += dt; if (m > 0) ds.dnFav += dt; } }
    const char* turn = up ? "tack" : "gybe";
    if (fo == "lay" && up && lay <= 0) { ds.cue = "Your call: tack when you think you can just lay the mark"; return; }
    if (fo == "cover" || fo == "puff" || fo == "finish") { ds.cue = fo == "cover" ? "Stay between her and the mark: tack when she tacks" : fo == "puff" ? "Steer for the dark water and stay in it" : "Which end of the finish line is nearer?"; return; }
    if (lay > 0) ds.cue = fv("You are laying the mark on this %s: sail for it", turn);
    else if (lay < 0) ds.cue = fv("You have reached the layline: %s for the mark", turn);
    else if (trendPref != 0) {
      // (the drill does not say which way the wind will go: the cue waits until the shift so far shows it)
      double sofar = wavOn ? w180(b.twdW - sim->cfg.twd) : 0; bool seen = std::fabs(sofar) >= 5 && (sofar > 0) == (trendDeg > 0);
      const char* side = trendPref < 0 ? "right" : "left"; const char* way = trendDeg > 0 ? "veering (turning right)" : "backing (turning left)";
      if (!seen) ds.cue = "Watch the wind: is it swinging back and forth, or turning one way?";
      else if (m < 0) ds.cue = fv("The wind keeps %s: tack and head %s, toward the new wind", way, side);
      else ds.cue = fv("The wind keeps %s: keep heading %s, toward the new wind", way, side);
    }
    else if (m <= -4) ds.cue = up ? fv("Headed %.0f degrees: tack", -m) : fv("Lifted %.0f degrees: gybe", -m);
    else if (m >= 4) ds.cue = up ? fv("Lifted %.0f degrees: stay on this tack", m) : fv("Headed %.0f degrees: stay on this gybe", m);
    else ds.cue = "Wind near its average: either " + std::string(turn) + " will do";
  }
  // ---- your tacks and gybes: was each one a good call on the wind? ----
  // Every second the favoured-tack margin is sampled; when the player settles on a new tack or gybe, the sample from
  // just before the turn says whether it was a header (good), a layline (good), a lift given away (poor), or about even.
  //   kind 0 good (header / the better gybe), 1 layline, 2 even, 3 poor (left a lift), 4 at a mark (not scored)
  struct TurnEv { double rc, x, z, margin; bool up; int kind; };
  struct MSample { double rc, m; int lay, leg; bool up, ok; };
  std::vector<TurnEv> turns; std::deque<MSample> msHist; int turnLastTack = 0, turnPending = -1; double turnSampleT = -1e9;
  void turnTrack() {
    if (!sim || !sim->course || sit.on) return; Boat& b = *sim->player; double rc = sim->raceClock();
    if (!b.race.started || b.race.finished) { turnLastTack = 0; msHist.clear(); return; }
    if (rc - turnSampleT >= 1) {
      turnSampleT = rc; bool up = true; double m = 0; int lay = 0; int keepTP = trendPref; double keepTD = trendDeg;
      bool ok = favoured(b, up, m, &lay); trendPref = keepTP; trendDeg = keepTD;
      msHist.push_back({rc, m, lay, b.race.leg, up, ok}); while (msHist.size() > 40) msHist.pop_front();
      // a turn that left the boat laying the mark was a layline call, whatever the shift said a few seconds earlier
      if (turnPending >= 0 && turnPending < (int)turns.size() && ok) { TurnEv& e = turns[turnPending]; if (lay > 0 && e.kind != 4 && rc - e.rc < 12) e.kind = 1; if (rc - e.rc >= 3) turnPending = -1; }
    }
    int tk = b.tack(); double ta = std::fabs(b.twa()) * R2D;
    if (ta >= 165 || b.tacking) return;                 // (dead downwind the wind flicks from quarter to quarter)
    if (turnLastTack != 0 && tk != turnLastTack) {
      // the plan just before the turn began: the newest sample at least 6 s old
      const MSample* q = nullptr; for (auto& m : msHist) if (m.rc <= rc - 6) q = &m;
      TurnEv e{rc, b.x, b.z, q ? q->m : 0, q ? q->up : true, 4};
      bool nearMark = false; for (auto& mk : sim->course->marks) if (mk.r > 0 && std::hypot(mk.x - b.x, mk.z - b.z) < b.spec->loa * 6 + 30) nearMark = true;
      if (q && q->ok && q->leg == b.race.leg && !nearMark) {
        e.kind = q->lay < 0 ? 1 : q->m <= -4 ? 0 : q->m >= 4 ? 3 : 2;
        // (the layline is reached during the last seconds before the helm goes down: any look in that time counts)
        for (auto& m : msHist) if (m.rc >= rc - 16 && m.ok && m.leg == b.race.leg && m.lay < 0) e.kind = 1;
      }
      turns.push_back(e); turnPending = (int)turns.size() - 1;
    }
    turnLastTack = tk;
  }
  // where the player stood at each mark: place and seconds behind the first boat round it
  String legLine() {
    if (!sim || !sim->course || sim->boats.size() < 2) return String();
    const auto& mine = sim->legT[sim->player->id]; if (mine.empty()) return String();
    std::string out = "At the marks: ";
    for (size_t k = 0; k < mine.size(); k++) {
      int place = 1; double first = mine[k];
      for (auto& o : sim->boats) { const auto& v = sim->legT[o->id]; if (o->isPlayer || v.size() <= k) continue; if (v[k] < mine[k]) place++; first = std::min(first, v[k]); }
      bool fin = sim->player->race.finished && k + 1 == mine.size();
      out += (k ? ",  " : "") + std::string(fin ? "finish " : "") + ordinal(place) + (mine[k] - first > 0.5 ? fv(" (+%.0f s)", mine[k] - first) : std::string(place == 1 ? " (leading)" : ""));
    }
    return S8(out + ".");
  }
  Array turnLines() {
    Array L; { String ll = legLine(); if (!ll.is_empty()) L.push_back(ll); } int n[5] = {0, 0, 0, 0, 0}, up = 0, dn = 0;
    for (auto& e : turns) { if (e.kind == 4) continue; n[e.kind]++; (e.up ? up : dn)++; }
    int scored = n[0] + n[1] + n[2] + n[3]; if (scored == 0) return L;
    (void)0;
    std::string w = up && dn ? "tacks and gybes" : up ? (up == 1 ? "tack" : "tacks") : (dn == 1 ? "gybe" : "gybes");
    L.push_back(S8(fv("Your %d %s away from the marks: %d on a shift the right way, %d at a layline, %d about even, %d giving away a lift.", scored, w.c_str(), n[0], n[1], n[2], n[3])));
    if (n[3] > 0) L.push_back(S8(std::string("A tack or gybe that gives away a lift costs ground twice: the turn itself, and the worse heading after it. Review race shows each one on the chart.")));
    else if (n[0] + n[1] == scored) L.push_back(S8(std::string("Every one of them was a good call on the wind.")));
    return L;
  }
  struct Review { double rc0 = 0, dt = 2, next = -1e18; int n = 0; std::vector<std::vector<float>> xzp; std::vector<double> twd; void clear() { rc0 = 0; dt = 2; next = -1e18; n = 0; xzp.clear(); twd.clear(); } } rev;
  void recordReview() {
    if (!sim || !sim->course) return; double rc = sim->raceClock(); if (rc < -60) return;
    if (rev.n == 0) { rev.rc0 = rc; rev.next = rc; rev.xzp.assign(sim->boats.size(), {}); }
    if (rev.xzp.size() != sim->boats.size()) return;
    while (rc >= rev.next) {
      for (size_t i = 0; i < sim->boats.size(); i++) { const Boat& o = *sim->boats[i]; auto& v = rev.xzp[i]; v.push_back((float)o.x); v.push_back((float)o.z); v.push_back((float)o.psi); }
      rev.twd.push_back(sim->player->twdW); rev.n++; rev.next += rev.dt;
      if (rev.n >= 6000) {   // keep every other sample
        for (auto& v : rev.xzp) { std::vector<float> w; w.reserve(v.size() / 2 + 3); for (size_t k = 0; k + 2 < v.size(); k += 6) { w.push_back(v[k]); w.push_back(v[k + 1]); w.push_back(v[k + 2]); } v.swap(w); }
        std::vector<double> tw; for (size_t k = 0; k < rev.twd.size(); k += 2) tw.push_back(rev.twd[k]); rev.twd.swap(tw);
        rev.n = (int)rev.twd.size(); rev.dt *= 2; rev.next = rev.rc0 + rev.n * rev.dt;
      }
    }
  }
  bool autopilot = false, hasHold = false; int assistSide = 1, sailSel = 0; std::string coachText;
  struct Maneuver { bool on = false; double target = 0; int dir = 1; } man;
  // forecasts
  Env::Forecast fc; std::string fcKey; Env::Timeline liveTl;
  // audio memory
  double aLastBow = 0, aLastT = -1, aCool = 0, aLm = -1, aLj = -1, aLt = -1, hornT = -1e9;
  Raster raster[4];   // 0 small chart, 1 big chart, 2 menu preview, 3 the tactics view's background

 protected:
  static void _bind_methods() {
    ClassDB::bind_method(D_METHOD("boot", "data_dir"), &LfxGame::boot);
    ClassDB::bind_method(D_METHOD("menu_info"), &LfxGame::menu_info);
    ClassDB::bind_method(D_METHOD("get_cfg"), &LfxGame::get_cfg);
    ClassDB::bind_method(D_METHOD("review"), &LfxGame::review);
    ClassDB::bind_method(D_METHOD("hud_set", "what", "index", "value"), &LfxGame::hud_set);
    ClassDB::bind_method(D_METHOD("set_cfg", "values"), &LfxGame::set_cfg);
    ClassDB::bind_method(D_METHOD("get_extra"), &LfxGame::get_extra);
    ClassDB::bind_method(D_METHOD("set_extra", "json_text"), &LfxGame::set_extra);
    ClassDB::bind_method(D_METHOD("venue_note"), &LfxGame::venue_note);
    ClassDB::bind_method(D_METHOD("venue_pos"), &LfxGame::venue_pos);
    ClassDB::bind_method(D_METHOD("forecast", "redraw"), &LfxGame::forecast);
    ClassDB::bind_method(D_METHOD("live_status"), &LfxGame::live_status);
    ClassDB::bind_method(D_METHOD("live_refresh"), &LfxGame::live_refresh);
    ClassDB::bind_method(D_METHOD("season_info"), &LfxGame::season_info);
    ClassDB::bind_method(D_METHOD("season_reset"), &LfxGame::season_reset);
    ClassDB::bind_method(D_METHOD("start_race"), &LfxGame::start_race);
    ClassDB::bind_method(D_METHOD("restart_race"), &LfxGame::restart_race);
    ClassDB::bind_method(D_METHOD("end_race"), &LfxGame::end_race);
    ClassDB::bind_method(D_METHOD("get_sim"), &LfxGame::get_sim);
    ClassDB::bind_method(D_METHOD("backdrop_sim"), &LfxGame::backdrop_sim);
    ClassDB::bind_method(D_METHOD("last_error"), &LfxGame::last_error);
    ClassDB::bind_method(D_METHOD("origin"), &LfxGame::origin);
    ClassDB::bind_method(D_METHOD("set_input", "steer", "sheet", "jib", "hike", "control", "chart_open"), &LfxGame::set_input);
    ClassDB::bind_method(D_METHOD("step", "dt"), &LfxGame::step);
    ClassDB::bind_method(D_METHOD("action", "name"), &LfxGame::action);
    ClassDB::bind_method(D_METHOD("toast_msg", "text", "kind"), &LfxGame::toast_msg);
    ClassDB::bind_method(D_METHOD("hud"), &LfxGame::hud);
    ClassDB::bind_method(D_METHOD("audio_state"), &LfxGame::audio_state);
    ClassDB::bind_method(D_METHOD("camera_info"), &LfxGame::camera_info);
    ClassDB::bind_method(D_METHOD("ground_height", "pos"), &LfxGame::ground_height);
    ClassDB::bind_method(D_METHOD("results"), &LfxGame::results);
    ClassDB::bind_method(D_METHOD("chart_request", "slot", "cx", "cz", "span", "res"), &LfxGame::chart_request);
    ClassDB::bind_method(D_METHOD("chart_work", "slot", "budget_ms"), &LfxGame::chart_work);
    ClassDB::bind_method(D_METHOD("chart_overlays", "x0", "z0", "x1", "z1", "span"), &LfxGame::chart_overlays);
    ClassDB::bind_method(D_METHOD("map_labels", "x0", "z0", "x1", "z1", "span"), &LfxGame::map_labels);
    ClassDB::bind_method(D_METHOD("chart_race", "span"), &LfxGame::chart_race);
    ClassDB::bind_method(D_METHOD("tactics", "cx", "cz", "span", "n"), &LfxGame::tactics);
    ClassDB::bind_method(D_METHOD("depth_info", "x", "z"), &LfxGame::depth_info);
    ClassDB::bind_method(D_METHOD("time_scale"), &LfxGame::time_scale);
  }

  // ---- helpers ----
  int racePort() const {
    int p = mc.port;
    if (mc.mode == "distance") for (auto& d : distanceRaces()) if (d.id == mc.distanceRace) for (size_t i = 0; i < Geo::ports.size(); i++) if (Geo::ports[i].name == d.port) p = (int)i;
    if (seriesMode() && series().active && series().boat == mc.boat) p = series().port == mc.port ? p : p;
    return p >= 0 && p < (int)Geo::ports.size() ? p : -1;
  }
  const DistanceRace* raceDef() const {
    if (mc.mode != "distance") return nullptr;
    for (auto& d : distanceRaces()) if (d.id == mc.distanceRace) return &d;
    return &distanceRaces()[0];
  }
  void syncRegion() {
    int pi = racePort(); if (pi < 0) return; const DistanceRace* dr = raceDef();
    Geo::regionFor(pi, dr ? &dr->pts : nullptr, dr ? dr->lake : std::string());
  }
  double ox() const { return session().ox; }
  double oz() const { return session().oz; }
  void toast(const std::string& t, const std::string& kind = "tip") { if (sim) sim->msg(t, kind); }
  bool liveReady() {
    int port = racePort(); if (port < 0) return false;
    const Port& P = Geo::ports[port];
    if (!Live::matches(P.lat, P.lon)) { liveTl = Env::Timeline(); Live::request(P.lat, P.lon); }
    if (Live::state() == Live::State::Ready) { if (!liveTl.valid) Live::result(liveTl); return liveTl.valid; }
    liveTl = Env::Timeline(); return false;
  }
  int liveIndex() { if (!liveTl.valid) return -1; return liveTl.indexOf(Live::localDate(liveTl.utcOffset, mc.liveDay), mc.liveHour); }
  void refreshForecast(bool force) {
    int port = racePort(); if (port < 0) return; bool dist = mc.mode == "distance";
    const Port& P = Geo::ports[port]; double tod = TOD[std::max(0, std::min(NTOD - 1, mc.tod))];
    std::string key = std::to_string(port) + "|" + mc.season + "|" + std::to_string(mc.tod) + "|" + (dist ? "d" : "b");
    if (!force && key == fcKey && fc.valid) return;
    fc = Env::drawForecast(Env::regionFor(P.lake, P.lat, P.lon), Env::monthOf(mc.season), tod, dist ? 10 : mc.mode == "free" ? 2 : 1.3, (uint32_t)(frand() * 4e9));
    fcKey = key;
  }
  SimConfig resolve() {
    SimConfig c; c.mode = seriesMode() || mc.mode == "drill" ? "buoy" : mc.mode; c.boat = mc.boat; int port = mc.port;
    if (seriesMode()) {
      std::string sb = mc.boat; int sp = mc.port, sr = mc.seasonRaces;
      if (careerOn()) { if (career.home < 0 || career.home >= (int)Geo::ports.size()) { career.home = mc.port; career.save(); } sb = stage().boat; sp = stagePort(); sr = stage().races; }
      if (!series().active || series().boat != sb || series().port != sp || series().points.size() >= (size_t)series().planned) series().reset(sb, sp, sr);
      c.boat = series().boat; port = series().port;
    }
    c.seaBreeze = mc.seaBreeze; c.front = mc.front; c.mixed = mc.mixed && mc.mode != "trial" && mc.mode != "free"; c.crewMode = mc.crewMode;
    syncRegion();
    const DistanceRace* dr = raceDef();
    if (dr) for (size_t i = 0; i < Geo::ports.size(); i++) if (Geo::ports[i].name == dr->port) port = (int)i;
    const std::string& lake = Geo::ports[port].lake;
    double twd;
    if (mc.windDir == 0) {
      auto it = AUTO_WIND.find(lake); twd = (it == AUTO_WIND.end() ? 240 : it->second) + (frand() - 0.5) * 30;
      Env::Forecast d = Env::drawForecast(Env::regionFor(lake, Geo::ports[port].lat, Geo::ports[port].lon), Env::monthOf(mc.season), TOD[std::max(0, std::min(NTOD - 1, mc.tod))], 1.3, (uint32_t)(frand() * 4e9));
      if (d.valid) twd = d.twd;
    } else if (mc.windDir == 9) twd = frand() * 360;
    else twd = (mc.windDir - 1) * 45;
    if (dr && mc.windDir == 0) {
      V2 a = Geo::toXZ(dr->pts.front().first, dr->pts.front().second), b = Geo::toXZ(dr->pts.back().first, dr->pts.back().second);
      twd = std::atan2(b.x - a.x, -(b.z - a.z)) * R2D + 70 + frand() * 60;
    }
    c.port = port; c.tws = mc.tws; c.twd = wrap360(twd); c.gustiness = mc.gust; c.shiftiness = mc.shift;
    c.fleet = (c.mode == "trial" || c.mode == "free") ? 0 : (int)mc.fleet; c.skill = mc.skill; c.laps = mc.laps; c.courseScale = CLEN[std::max(0, std::min(2, mc.clen))];
    if (careerOn()) { c.fleet = stage().fleet; c.skill = stage().skill; c.mixed = false; c.aiShifts = true; c.laps = career.stage == 0 ? 1 : 2; if (career.stage < 2) c.courseScale = CLEN[0]; }   // club racing: short courses
    c.rules = mc.rules; c.penaltyTurns = mc.twoTurns ? 2 : 1;
    c.seqLen = c.mode == "distance" ? 120 : (boatSpec(c.boat).isDinghy() || boatSpec(c.boat).isCat()) && mc.startFlag == "P" ? 120 : 180;
    c.courseType = c.mode == "team" ? mc.teamCourse : mc.courseType; c.startFlag = mc.startFlag; c.penaltyKind = mc.scp ? "scp" : "turns"; c.protests = mc.protests; c.teamSize = mc.teamSize; c.aiShifts = mc.aiShifts; c.playerHull = (uint32_t)mc.hullPaint;
    if (c.mode == "match" || c.mode == "team") { c.mixed = false; c.penaltyKind = "turns"; c.penaltyTurns = 1; c.startFlag = c.mode == "match" ? "P" : c.startFlag; }
    if (dr) c.distanceRace = dr->id;
    c.season = mc.season; c.tod = TOD[std::max(0, std::min(NTOD - 1, mc.tod))];
    bool liveUsed = false;
    if (mc.liveWx && liveReady() && liveIndex() >= 0) {
      int idx = liveIndex(); const Env::WxHour& w = liveTl.h[idx];
      c.live = true; c.liveIdx = idx; c.tod = mc.liveHour; c.front = false; c.climate = false;
      c.season = M3[std::max(0, std::min(11, std::atoi(liveTl.time[idx].substr(5, 2).c_str()) - 1))];
      c.tws = w.tws / KN; c.twd = w.twd; Env::live = liveTl; liveUsed = true;
    }
    if ((mc.climate || mc.liveWx) && !liveUsed) {
      refreshForecast(false);
      if (fc.valid) {
        c.climate = true; c.tws = fc.tws; c.gustiness = fc.gust; c.shiftiness = fc.shift; c.front = fc.front || fc.storm;
        if (mc.windDir == 0) c.twd = fc.twd;
        Env::forecast = fc; fcKey.clear();
      }
    }
    c.windPattern = mc.mode == "free" || mc.mode == "distance" ? 0 : mc.windPattern;
    if (const Drill* d = mc.mode == "drill" ? findDrill(mc.drill) : nullptr) {
      // a drill: one lap of a windward-leeward, its own shift pattern, light puffs so the shifts stand out, no weather extras
      c.windPattern = d->pattern; c.fleet = d->fleet; c.laps = 1; c.courseType = "wl"; c.startFlag = "P"; c.mixed = false;
      c.climate = false; c.live = false; c.front = false; c.seaBreeze = false; c.gustiness = std::min(c.gustiness, 0.3);
      c.shorten = false; c.courseChanges = false; if (d->fleet <= 1) c.skill = std::max(c.skill, 0.85); c.aiShifts = true;
      if (c.tws < 6) c.tws = 8;
      std::string fo = d->focus;
      if (fo == "puff") { c.gustiness = 0.9; c.shiftiness = std::min(c.shiftiness, 0.3); }
      if (fo == "lay" || fo == "finish" || fo == "cover") { c.gustiness = std::min(c.gustiness, 0.2); c.shiftiness = std::min(c.shiftiness, 0.15); }
      if (fo == "cover") { c.situation = "cover"; c.protests = false; }
      if (std::string(d->focus) == "sit") {   // a rules situation: two boats put down already racing, steady wind, penalties on the spot
        c.situation = d->id + 4; c.windPattern = 0; c.laps = 2; c.protests = false; c.gustiness = std::min(c.gustiness, 0.15); c.shiftiness = std::min(c.shiftiness, 0.15);
        c.tws = clampd(c.tws, 7, 12); c.rules = true;
      }
    }
    return c;
  }
  bool startWith(const SimConfig& c) {
    end_race();
    try { Geo::regionFor(c.port, raceDef() ? &raceDef()->pts : nullptr, raceDef() ? raceDef()->lake : std::string()); sim = std::make_shared<Sim>(c); }
    catch (std::exception& e) { sim.reset(); lastError = e.what(); return false; }
    catch (...) { sim.reset(); lastError = "the race could not be set up"; return false; }
    lastCfg = c; haveLast = true;
    if (const Drill* dq = mc.mode == "drill" ? findDrill(mc.drill) : nullptr) if (std::string(dq->focus) == "finish" && sim->course && !sim->course->legs.empty() && sim->course->legs.back().type == "finish") {
      // the finishing drill: the line is swung 28 degrees off square, one way or the other
      Course& C = *sim->course; Leg& L = C.legs.back(); V2 m = (L.a + L.b) * 0.5, h = (L.b - L.a) * 0.5; double ang = (((long long)nowMs() & 1) ? 1 : -1) * 28 * D2R, cs = std::cos(ang), sn = std::sin(ang);
      V2 h2{h.x * cs - h.z * sn, h.x * sn + h.z * cs}, na = m - h2, nb = m + h2;
      for (auto& mk : C.marks) { if (std::hypot(mk.x - L.a.x, mk.z - L.a.z) < 6) { mk.x = na.x; mk.z = na.z; } else if (std::hypot(mk.x - L.b.x, mk.z - L.b.z) < 6) { mk.x = nb.x; mk.z = nb.z; } }
      if (std::hypot(C.finA.x - L.a.x, C.finA.z - L.a.z) < 6) { C.finA = na; C.finB = nb; } else { C.finA = nb; C.finB = na; }
      L.a = na; L.b = nb;
    }
    Boat& p = *sim->player; if (!p.ai) p.ai = new AIController(&p, sim.get(), 1.0);
    assistSide = p.tack(); coachText.clear(); seasonScored = false;
    timeScale = 1; autopilot = mc.aiWatch; hasHold = false; man.on = false; manualTrimT = -1e9; acc = 0; shoalT = -99; aLastT = aLt = -1; rev.clear(); turns.clear(); msHist.clear(); turnLastTack = 0; turnPending = -1; turnSampleT = -1e9;
    drillOn = mc.mode == "drill" && findDrill(mc.drill) ? findDrill(mc.drill) : nullptr; ds = DrillStats(); wavOn = false; sit = Sit(); sit.on = drillOn && std::string(drillOn->focus) == "sit";
    if (drillOn) toast(std::string("Drill: ") + drillOn->title + ". " + drillOn->tip);
    inSteer = inSheet = inJib = inHike = inCtl = 0;
    return true;
  }

  // ---- player input (from v1.6 Game::playerInput; the keys arrive through set_input) ----
  void startManeuver(Boat& b) {
    double twd = b.twdW, twa = wrapPi(twd * D2R - b.psi) * R2D;
    man.on = true; man.target = wrap360(twd + twa) * D2R; man.dir = std::fabs(twa) < 90 ? (int)sgn(twa) : -(int)sgn(twa); if (!man.dir) man.dir = 1;
    hasHold = false;
  }
  void playerInput(Boat& b, double dt) {
    AIController* ai = b.ai;
    if (ai) ai->tactics(dt);
    bool startHelp = mc.aiStart && !b.race.started && sim->course;
    if ((autopilot || startHelp) && ai) { ai->helm(dt); ai->trim(dt); return; }
    const BoatSpec& S = *b.spec; double maxR = S.rudder.maxAngle * D2R;
    double steer = clampd(inSteer, -1, 1);
    if (std::fabs(steer) > 0.02) {
      man.on = false; hasHold = false; b.rudder += clampd(steer * maxR - b.rudder, -1.6 * dt, 1.6 * dt);
      assistSide = b.tack();
    } else if (ai && mc.aiTactics) {
      ai->helm(dt);
    } else if (ai && mc.aiSteer && !man.on) {
      double ta = std::fabs(b.twa()) * R2D;
      if (ta > 75 && ta < 125) { if (!hasHold) { hasHold = true; helmHold = b.psi; } ai->useTwa = false; ai->wantHdg = helmHold; }
      else { hasHold = false; ai->holdAngle(assistSide); }
      ai->helm(dt);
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
    double sh = clampd(inSheet, -1, 1), jsh = clampd(inJib, -1, 1);
    if (std::fabs(sh) > 0.02 || std::fabs(jsh) > 0.02) {
      manualTrimT = sim->t;
      if (mc.aTrim) { mc.aTrim = false; toast("Auto-trim off - the sheets stay where you set them (T turns it back on)"); }
    }
    if (std::fabs(sh) > 0.02) b.mainSheet = clampd(b.mainSheet + sh * 0.32 * dt, 0, 1);
    if (std::fabs(jsh) > 0.02) b.jibSheet = clampd(b.jibSheet + jsh * 0.32 * dt, 0, 1);
    if (mc.aTrim && sim->t - manualTrimT > 4) b.autoTrim(dt, b.heelTarget());
    bool hikeOut = inHike > 0.5, hikeIn = inHike < -0.5 && !chartOpen;
    if (hikeOut && !b.capsized) b.hike = clampd(b.hike + 0.8 * dt, 0, 1);
    else if (hikeIn) b.hike = clampd(b.hike - 0.8 * dt, 0, 1);
    else if (mc.aHike) b.autoHike(dt, b.heelTarget(), 0.035);
    b.autoBoard(dt);
    sailControlInput(b, dt);
    if (ai && mc.aiTactics && S.hasKite()) b.kiteUp = ai->wantKite && std::fabs(b.twa()) * R2D > 65;
  }
  void sailControlInput(Boat& b, double dt) {
    double d = clampd(inCtl, -1, 1); if (std::fabs(d) < 0.05) return;
    auto items = sailControlItems(b); if (items.empty()) return;
    sailSel = std::min(sailSel, (int)items.size() - 1); auto& it = items[sailSel];
    if (!b.manualControls) { b.manualControls = true; toast("Sail controls: yours now (N gives them back to the trim assist)"); }
    double before = *it.v; *it.v = clampd(*it.v + d * 0.45 * (it.hi - it.lo) / 2 * dt, it.lo, it.hi);
    if (std::floor(before * 10) != std::floor(*it.v * 10)) { char m[120]; std::snprintf(m, 120, "%s %.0f%% (%s)", it.name, (*it.v - it.lo) / (it.hi - it.lo) * 100, d > 0 ? it.pullWord : it.easeWord); toast(m); }
  }
  void setWarp(int d) {
    double mx = sim->cfg.mode == "distance" ? 60 : sim->cfg.mode == "free" ? 32 : 4;
    int i = 0; for (int k = 0; k < 7; k++) if (WARPS[k] == timeScale) i = k;
    i = std::max(0, std::min(6, i + d)); timeScale = std::min(WARPS[i], mx);
    if (timeScale > 4 && !autopilot) toast("Tip: press O for autopilot while time-warping");
  }

  // ---- coach (from v1.6 Game::updateCoach) ----
  void updateCoach(double dt) {
    coachT -= dt; if (coachT > 0 || !sim) return; coachT = 0.5;
    coachText.clear();
    Boat& b = *sim->player; AIController* ai = b.ai; if ((!mc.coach && !drillOn) || !ai || autopilot) return;
    const BoatSpec& S = *b.spec; double ta = std::fabs(b.twa()) * R2D, rc = sim->raceClock();
    for (auto& op : sim->boats) {
      Boat* o = op.get(); if (o == &b || o->race.finished) continue;
      double dx = o->x - b.x, dz = o->z - b.z, d = std::hypot(dx, dz); if (d > S.loa * 8 + 30) continue;
      V2 f = b.fwd(), of = o->fwd(); double rvx = of.x * o->u - f.x * b.u, rvz = of.z * o->u - f.z * b.u, rv2 = rvx * rvx + rvz * rvz + 1e-6;
      double tc = -(dx * rvx + dz * rvz) / rv2; if (tc < 0 || tc > 15) continue;
      double cpa = std::hypot(dx + rvx * tc, dz + rvz * tc); if (cpa > (S.loa + o->spec->loa) * 0.6 + 2) continue;
      auto g = sim->whoKeepsClear(&b, o);
      if (g.first == &b) { auto p = g.second.find(" - "); std::string r = p == std::string::npos ? g.second : g.second.substr(p + 3); coachText = "Keep clear of " + o->sailNo + " (" + r + ")"; return; }
    }
    if (sim->course && !b.race.started) {
      if (rc < 0 && sim->cfg.mode == "match" && rc < -70) { coachText = "Match pre-start: " + (ai->reason.empty() ? std::string("enter at your end, then get on the opponent's tail") : ai->reason); return; }
      if (rc < 0 && rc > -60 && sim->startFlag != "P" && sim->lineSide(b) > -S.loa * 2) { coachText = "Flag start (" + sim->startFlag + "): keep your bow behind the line until the gun"; return; }
      if (rc < 0) {
        double early = ai->startTimeLeft - ai->startEta;
        if (ai->mode == "go" || ai->startTimeLeft < 40) {
          if (early > 6) coachText = fmt("Early by %.0f s: ease the sheets and slow down", early);
          else if (early < -2) coachText = fmt("Late by %.0f s: sheet in and go for the line", -early);
          else coachText = "On time: build speed and hit the line at the gun";
        } else coachText = drillOn ? std::string(drillOn->tip) : std::string("Pre-start: hold a few lengths below the line and watch the clock");
      } else coachText = b.race.ocs ? "You're over: dip back below the line" : "Cross the start line";
      return;
    }
    if (drillOn && !ds.cue.empty()) { coachText = ds.cue; return; }
    if ((ai->mode == "beat" || ai->mode == "run") && ai->planSide != b.tack() && !ai->reason.empty()) { coachText = ai->reason; return; }
    if (!ai->reason.empty() && ai->reason.find("layline") != std::string::npos && ai->planSide != b.tack()) { coachText = ai->reason; return; }
    if (b.race.started || !sim->course) {
      double t = sim->t, gs = Env::S.gustiness, g0 = Env::gustAt(b.x, b.z, t) * gs; V2 f = b.fwd(), sd = b.stb();
      double vx = f.x * b.u + sd.x * b.v, vz = f.z * b.u + sd.z * b.v, best = 0, bt = 0;
      for (double tau = 4; tau <= 30; tau += 2) {
        double g = Env::gustAt(b.x + vx * tau, b.z + vz * tau, t + tau) * gs, d = (g - g0) * 0.65;
        if (std::fabs(d) > std::fabs(best) + 0.03 || (bt == 0 && std::fabs(d) > 0.1)) { best = d; bt = tau; if (std::fabs(d) > 0.14) break; }
      }
      if (bt > 0 && std::fabs(best) > 0.1) {
        double kn = best * b.twsW / KN, veer = Env::S.puffVeer * best / 0.65;
        double gl = Env::gustAt(b.x + vx * bt - sd.x * 40, b.z + vz * bt - sd.z * 40, t + bt), gr = Env::gustAt(b.x + vx * bt + sd.x * 40, b.z + vz * bt + sd.z * 40, t + bt);
        std::string side = std::fabs(gl - gr) * gs < 0.06 ? "" : ((gl > gr) == (best > 0) ? ", more to port" : ", more to starboard");
        std::string shift; if (ta < 75 && std::fabs(veer) > 1.5) shift = ((veer > 0) == (b.tack() > 0)) ? " - expect a lift" : " - expect a header";
        char buf[200];
        if (best > 0) std::snprintf(buf, 200, "Puff in %.0f s (+%.0f kn%s)%s: %s", bt, std::max(1.0, kn), side.c_str(), shift.c_str(), ta < 75 ? "hike, feather up, ease if overpowered" : "bear away with it and ride it");
        else std::snprintf(buf, 200, "Lull in %.0f s (%.0f kn%s)%s: %s", bt, std::min(-1.0, kn), side.c_str(), shift.c_str(), ta < 75 ? "ease a touch, foot for speed, weight in" : "head up to keep the apparent wind");
        coachText = buf; return;
      }
    }
    if (S.hasKite() && !mc.aiTactics) {
      if (ai->wantKite && !b.kiteUp && ta > 80) { coachText = "Hoist the spinnaker (K)"; return; }
      if (!ai->wantKite && b.kiteUp) { coachText = "Drop the spinnaker (K)"; return; }
    }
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
    if (S.isDinghy() && std::fabs(b.phi) * R2D > b.heelTarget() + 12 && !mc.aHike) { coachText = "Heeling too much: hike out (R) or ease the main"; return; }
  }

  std::vector<Boat*> rankOrder() const {
    std::vector<Boat*> rk; for (auto& o : sim->boats) rk.push_back(o.get());
    std::sort(rk.begin(), rk.end(), [](Boat* a, Boat* b) { return a->race.rank < b->race.rank; });
    return rk;
  }
  bool legTarget(const Boat& b, V2& T) const {
    Course* c = sim->course.get(); if (!c || b.race.finished) return false;
    if (!b.race.started) { T = c->start.mid; return true; }
    if (b.race.leg >= (int)c->legs.size()) return false;
    const Leg& leg = c->legs[b.race.leg];
    T = leg.type == "finish" ? V2{(leg.a.x + leg.b.x) / 2, (leg.a.z + leg.b.z) / 2} : V2{c->marks[leg.mark].x, c->marks[leg.mark].z};
    if (leg.type == "gate" && leg.mark2 >= 0) T = (T + V2{c->marks[leg.mark2].x, c->marks[leg.mark2].z}) * 0.5;
    return true;
  }
  void scoreSeason() {
    if (!sim || seasonScored || !seriesMode() || !series().active) return;
    seasonScored = true;
    auto rows = sim->scores(); int n = (int)rows.size();
    if (series().names.size() != (size_t)n) { series().names.clear(); for (auto& bp : sim->boats) series().names.push_back(bp->isPlayer ? "You" : bp->sailNo + " " + bp->name); }
    std::vector<int> pts(n, n + 1);
    for (auto& r : rows) pts[r.b->id] = (int)std::lround(r.points);
    series().points.push_back(pts); series().save();
    if (careerOn() && series().points.size() >= (size_t)series().planned) {   // the series is over: up a step, or sail it again
      auto stg = series().standings(); int place = 0; for (size_t k = 0; k < stg.size(); k++) if (stg[k].first == sim->player->id) place = (int)k + 1;
      const CareerStage& S = stage(); std::string msg;
      if (place > 0 && place <= S.need) {
        if (career.stage + 1 < NCAREER) { career.stage++; career.tries = 0; msg = ordinal(place) + " in the " + S.title + ": you move up to the " + CAREER[career.stage].title; }
        else { career.won = true; msg = ordinal(place) + " in the " + S.title + ": that is the top of the ladder. Well sailed"; }
      } else { career.tries++; msg = ordinal(place) + " in the " + S.title + ": the top " + std::to_string(S.need) + " move up. The series starts again"; }
      career.last = msg; career.save(); toast(msg, "good");
    }
  }

 public:
  ~LfxGame() { end_race(); }

  // ---------------------------------------------------------------- boot / menu
  Dictionary boot(const String& dir) {
    Dictionary r; r["ok"] = false; r["msg"] = "";
    if (booted) { r["ok"] = true; return r; }
    std::string d = U8(dir); setDataDir(d);
    bool ok = false; try { ok = Geo::load(dataPath("world.json")); } catch (...) { ok = false; }
    if (!ok) { r["msg"] = "Could not read data/world.json. Keep the data folder next to the game."; return r; }
    bool dok = Depth::load(dataPath("depth"));
    Env::init(); Env::loadClimate(dataPath("climate.json")); loadPolars(dataPath("polars.json")); loadBoats(dataPath("boats.json"));
    mc.load(); season.load(); cseason.file = "career_series.json"; cseason.load(); career.load();
    if (mc.port < 0 || mc.port >= (int)Geo::ports.size()) { mc.port = 0; for (size_t i = 0; i < Geo::ports.size(); i++) if (Geo::ports[i].name == "Ithaca Yacht Club") mc.port = (int)i; }
    mc.boat = canonicalBoatId(mc.boat); bool known = false; for (auto& id : boatIds()) if (id == mc.boat) known = true; if (!known) mc.boat = "ilca7";
    venueOrder.clear();
    for (const char* lk : LAKE_ORDER) for (size_t i = 0; i < Geo::ports.size(); i++) if (Geo::ports[i].lake == lk) venueOrder.push_back((int)i);
    for (size_t i = 0; i < Geo::ports.size(); i++) if (std::find(venueOrder.begin(), venueOrder.end(), (int)i) == venueOrder.end()) venueOrder.push_back((int)i);
    syncRegion(); booted = true;
    r["ok"] = true; r["msg"] = dok ? "" : "Survey depth data missing: using estimated depths."; r["user_dir"] = S8(userPath(""));
    return r;
  }
  Dictionary menu_info() {
    Dictionary r; if (!booted) return r;
    Array venues;
    for (int i : venueOrder) { const Port& p = Geo::ports[i]; Dictionary d; d["id"] = i; d["name"] = S8(p.name); d["place"] = S8(p.place); d["lake"] = S8(p.lake); d["world"] = p.world; d["lat"] = p.lat; d["lon"] = p.lon; venues.push_back(d); }
    r["venues"] = venues;
    Array boats;
    for (auto& id : boatIds()) {
      const BoatSpec& C = boatSpec(id); Dictionary d; d["id"] = S8(id); d["name"] = S8(C.name); d["group"] = S8(C.group); d["desc"] = S8(C.desc);
      double area = C.main.area + (C.jib.present ? C.jib.area : 0); char l1[160], l2[200], l3[160];
      std::snprintf(l1, 160, "LOA %.2f m   beam %.2f m   draft %.2f m   crew %d", C.loa, C.beam, C.draft, C.crew);
      std::snprintf(l2, 200, "%s %.0f kg   sail %.1f m2%s%s", C.isDinghy() || C.isCat() ? "Hull" : "Displacement", C.boatMass, area, C.kite.present ? (C.kiteType == "asym" ? "  + asym kite" : "  + spinnaker") : "",
                    C.waterBallast > 0 ? fmt("   water ballast 2x%.0f L", C.waterBallast).c_str() : C.foilArea > 0 ? "   lifting foils" : "");
      if (C.dpn > 0) std::snprintf(l3, 160, "Portsmouth D-PN %.1f", C.dpn);
      else if (C.phrf != 0) std::snprintf(l3, 160, "PHRF %.0f   %s", C.phrf, C.gph > 0 ? ("ORC GPH " + fmt("%.0f", C.gph)).c_str() : "");
      else l3[0] = 0;
      d["particulars"] = S8(l1); d["rig"] = S8(l2); d["rating"] = S8(l3); d["loa"] = C.loa; d["crewed"] = !C.isDinghy() && !C.isCat(); d["kite"] = C.kite.present; d["jib"] = C.jib.present;
      boats.push_back(d);
    }
    r["boats"] = boats;
    Array races; for (auto& d : distanceRaces()) { Dictionary q; q["id"] = S8(d.id); q["name"] = S8(d.name); q["lake"] = S8(d.lake); q["port"] = S8(d.port); q["desc"] = S8(d.desc); races.push_back(q); }
    r["races"] = races;
    Array months; for (int m = 0; m < 12; m++) { Dictionary q; q["id"] = M3[m]; q["name"] = MONTH_N[m]; months.push_back(q); }
    r["months"] = months;
    return r;
  }
  Dictionary get_cfg() {
    Dictionary d; json j = mc.toJson();
    for (auto it = j.begin(); it != j.end(); ++it) {
      if (it->is_boolean()) d[it.key().c_str()] = it->get<bool>();
      else if (it->is_number_integer()) d[it.key().c_str()] = (int64_t)it->get<long long>();
      else if (it->is_number()) d[it.key().c_str()] = it->get<double>();
      else if (it->is_string()) d[it.key().c_str()] = S8(it->get<std::string>());
    }
    d["month"] = S8(mc.season);
    return d;
  }
  void set_cfg(const Dictionary& v) {
    json j = mc.toJson(); Array keys = v.keys();
    for (int i = 0; i < keys.size(); i++) {
      std::string k = U8(keys[i]); Variant x = v[keys[i]];
      switch (x.get_type()) {
        case Variant::BOOL: j[k] = (bool)x; break;
        case Variant::INT: j[k] = (long long)(int64_t)x; break;
        case Variant::FLOAT: j[k] = (double)x; break;
        case Variant::STRING: case Variant::STRING_NAME: j[k] = U8(x); break;
        default: break;
      }
    }
    std::string oldMode = mc.mode, oldRace = mc.distanceRace; int oldPort = mc.port;
    mc.fromJson(j);
    if (mc.mode != oldMode || mc.distanceRace != oldRace || mc.port != oldPort) syncRegion();
    mc.save();
  }
  String get_extra() { return S8(mc.extra); }
  void set_extra(const String& t) { mc.extra = U8(t); try { (void)json::parse(mc.extra); } catch (...) { mc.extra = "{}"; } mc.save(); }
  String venue_note() {
    if (!booted) return "";
    if (const DistanceRace* dr = raceDef()) return S8(dr->desc);
    const Port& q = Geo::ports[mc.port]; auto it = VENUE_INFO.find(q.lake);
    std::string note = !q.desc.empty() ? q.desc : q.lake + ". " + (it != VENUE_INFO.end() ? it->second : std::string("A sheltered inland lake for dinghy racing."));
    if (q.name.find("Youngstown") != std::string::npos || q.name.find("Niagara") != std::string::npos) note += " The lower Niagara River runs north at up to 2 knots past the club and out into the lake.";
    return S8(note);
  }
  Dictionary venue_pos() {
    Dictionary d; int pi = racePort(); if (pi < 0) return d; syncRegion();
    const Port& p = Geo::ports[pi]; d["x"] = p.lx; d["z"] = p.lz; d["name"] = S8(p.name); d["lake"] = S8(p.lake); d["region"] = Geo::regionVersion();
    if (const DistanceRace* dr = raceDef()) { PackedVector2Array r; for (auto& q : dr->pts) { V2 a = Geo::toXZ(q.first, q.second); r.push_back(Vector2((float)a.x, (float)a.z)); } d["route"] = r; }
    return d;
  }
  Dictionary forecast(bool redraw) {
    Dictionary d; refreshForecast(redraw);
    d["valid"] = fc.valid; d["summary"] = S8(fc.summary); d["tws"] = fc.tws; d["twd"] = fc.twd; d["front"] = fc.front; d["storm"] = fc.storm; d["fog"] = fc.fogVis;
    return d;
  }
  Dictionary live_status() {
    Dictionary d; static const char* SN[] = {"idle", "loading", "ready", "failed"};
    bool ready = mc.liveWx && liveReady();
    d["state"] = SN[(int)Live::state()]; d["ready"] = ready; d["error"] = S8(Live::error());
    if (!ready) return d;
    int idx = liveIndex(); d["index"] = idx; d["fetched"] = S8(liveTl.fetched); d["cached"] = liveTl.cached;
    d["date"] = S8(Live::localDate(liveTl.utcOffset, mc.liveDay)); d["hour_now"] = Live::localHourNow(liveTl.utcOffset);
    if (idx >= 0) {
      const Env::WxHour& w = liveTl.h[idx];
      d["text"] = S8(fmt("%02.0f:00  ", mc.liveHour) + compass8(w.twd) + fmt(" %.0f kn", w.tws / KN) + fmt(", gusts %.0f", w.gust / KN) + fmt(".  %.0f C, ", w.temp) + Live::codeText(w.code) +
                     (w.vis < 5000 ? fmt(".  Visibility %.1f km", w.vis / 1000) : std::string("")) + (std::isfinite(w.waveHs) ? fmt(".  Waves %.1f m", w.waveHs) : std::string("")));
    } else d["text"] = "That day is not in the forecast.";
    Array hours; int i0 = liveTl.indexOf(Live::localDate(liveTl.utcOffset, mc.liveDay), 0);
    for (int h = 0; i0 >= 0 && h < 24 && i0 + h < (int)liveTl.h.size(); h++) {
      const Env::WxHour& a = liveTl.h[i0 + h]; Dictionary q;
      q["tws"] = a.tws / KN; q["gust"] = a.gust / KN; q["twd"] = a.twd; q["cloud"] = a.cloud; q["rain"] = a.rain; q["thunder"] = a.thunder(); q["vis"] = a.vis;
      hours.push_back(q);
    }
    d["hours"] = hours;
    return d;
  }
  void live_refresh() { int lp = racePort(); if (lp >= 0) { liveTl = Env::Timeline(); Live::request(Geo::ports[lp].lat, Geo::ports[lp].lon, true); } }
  Dictionary season_info() {
    if (careerOn()) {
      Dictionary d; const CareerStage& S = stage(); int sp = stagePort(); const BoatSpec& B = boatSpec(S.boat);
      bool run = cseason.active && cseason.boat == S.boat && cseason.port == sp && cseason.points.size() < (size_t)cseason.planned;
      std::string note = "Career, step " + std::to_string(career.stage + 1) + " of " + std::to_string(NCAREER) + ": " + S.title + " - " + B.name + " at " + Geo::ports[sp].name + ". " + S.blurb + " " +
                         std::to_string(S.races) + " races against " + std::to_string(S.fleet) + " boats; finish the series in the top " + std::to_string(S.need) + " to move up.";
      if (run && !cseason.points.empty()) {
        auto stg = cseason.standings(); note += "  After " + std::to_string(cseason.points.size()) + " of " + std::to_string(cseason.planned) + ":  ";
        for (size_t k = 0; k < stg.size() && k < 4; k++) { int id = stg[k].first; note += std::to_string(k + 1) + ". " + (id == 0 ? std::string("You") : cseason.names[id]) + fmt(" %.0f", stg[k].second) + (k < 3 ? ",  " : ""); }
      } else if (!career.last.empty()) note += "  Last series: " + career.last + ".";
      if (career.won) note += "  You have won the Grand prix.";
      d["note"] = S8(note); d["active"] = run; d["races"] = (int)cseason.points.size(); d["planned"] = S.races; d["stage"] = career.stage; d["boat"] = S8(std::string(S.boat)); d["port"] = sp;
      return d;
    }
    Dictionary d; bool same = series().active && series().boat == mc.boat && series().port == mc.port && series().points.size() < (size_t)series().planned;
    std::string note;
    if (same && !series().points.empty()) {
      auto stg = series().standings(); note = "Series after " + std::to_string(series().points.size()) + " of " + std::to_string(series().planned) + " races:  ";
      for (size_t k = 0; k < stg.size() && k < 4; k++) { int id = stg[k].first; note += std::to_string(k + 1) + ". " + (id == 0 ? std::string("You") : series().names[id]) + fmt(" %.0f", stg[k].second) + (k < 3 ? "   " : ""); }
    } else note = "A " + std::to_string(mc.seasonRaces) + "-race club series with this boat at this venue, the same fleet each race. Low-point scoring with one discard after four races.";
    d["note"] = S8(note); d["active"] = same; d["races"] = (int)series().points.size(); d["planned"] = series().planned;
    return d;
  }
  void season_reset() {
    if (careerOn()) { career = CareerData(); career.home = mc.port; career.save(); cseason.reset(stage().boat, stagePort(), stage().races); return; }
    series().reset(mc.boat, mc.port, mc.seasonRaces);
  }

  // ---------------------------------------------------------------- race
  bool start_race() { if (!booted) return false; mc.save(); return startWith(resolve()); }
  bool restart_race() { if (!haveLast) return start_race(); return startWith(lastCfg); }
  void end_race() { if (sim) { unbindSession(sim.get()); sim.reset(); } timeScale = 1; }
  Ref<RefCounted> get_sim() { if (!sim) return Ref<RefCounted>(); return wrapSim(sim); }
  // A light free-sail session at the selected venue with the selected class, for the menu backdrop.
  Ref<RefCounted> backdrop_sim() {
    if (!booted || sim) return Ref<RefCounted>();
    int port = racePort(); if (port < 0) return Ref<RefCounted>(); syncRegion();
    SimConfig c; c.mode = "free"; c.boat = mc.boat; c.port = port; c.fleet = 0; c.mixed = false; c.front = false; c.seaBreeze = false; c.protests = false;
    c.playerHull = (uint32_t)mc.hullPaint;
    auto it = AUTO_WIND.find(Geo::ports[port].lake); c.twd = mc.windDir >= 1 && mc.windDir <= 8 ? (mc.windDir - 1) * 45 : (it == AUTO_WIND.end() ? 240 : it->second);
    c.tws = clampd(mc.tws, 6, 14); c.gustiness = mc.gust; c.shiftiness = mc.shift; c.season = mc.season; c.tod = TOD[std::max(0, std::min(NTOD - 1, mc.tod))]; c.skill = 0.8;
    std::shared_ptr<Sim> s;
    try { s = std::make_shared<Sim>(c); } catch (std::exception& e) { lastError = e.what(); return Ref<RefCounted>(); } catch (...) { return Ref<RefCounted>(); }
    Boat& p = *s->player; if (!p.ai) p.ai = new AIController(&p, s.get(), 1.0);
    backdrop = s;
    return wrapSim(s);
  }
  String last_error() { return S8(lastError); }
  Vector2 origin() { return Vector2((float)ox(), (float)oz()); }
  double time_scale() { return timeScale; }
  void set_input(double steer, double sheet, double jib, double hike, double control, bool chart) { inSteer = steer; inSheet = sheet; inJib = jib; inHike = hike; inCtl = control; chartOpen = chart; }
  // Advance by the frame time (times the warp) in equal sub-steps; returns the sim events (horn, mark, finish, recall, whistle, bump).
  Array step(double dt) {
    Array ev; if (!sim) return ev;
    acc += dt * timeScale;
    double maxStep = timeScale > 8 ? 1.0 / 30 : 1.0 / 60; int maxN = timeScale > 8 ? 400 : 120;
    if (acc >= 5e-4) {
      int n = (int)std::ceil(acc / maxStep - 1e-9); if (n > maxN) { n = maxN; acc = n * maxStep; }
      double h = acc / n;
      auto in = [this](Boat& b, double d) { playerInput(b, d); };
      for (int k = 0; k < n; k++) { sim->step(h, in); for (auto& b : sim->boats) if (!b->isPlayer && b->capsized && b->capsizeT > 4) b->righting(); }
      acc = 0;
    }
    recordReview();
    windTrack(dt * timeScale); drillTrack(dt * timeScale); turnTrack();
    if (sim->course && sim->player->race.started && !sim->player->race.finished && sim->bendAt(*sim->player) > 2.5 && sim->t - bendTipT > 90) {
      bendTipT = sim->t; toast("Backwind: the boat close ahead to leeward is bending your wind (you are headed and slow). Tack away, or foot off for clear air.", "tip");
    }
    { Boat& pb = *sim->player; bool on = !pb.capsized && pb.surfF > 0.035 * pb.spec->mass * 9.81 && std::fabs(pb.twa()) > 100 * D2R && pb.u > 1.5;   // riding the face of a wave
      surfT = on ? std::min(1.0, surfT + dt * timeScale * 2.5) : std::max(0.0, surfT - dt * timeScale * 0.8); }
    for (auto& e : sim->events) { Dictionary d; d["type"] = S8(e.type); d["flag"] = e.flag; ev.push_back(d); }
    sim->events.clear();
    if (sim->messages.size() > 200) sim->messages.erase(sim->messages.begin(), sim->messages.end() - 60);
    Boat& b = *sim->player; const BoatSpec& Sp = *b.spec;
    if (b.depth >= 0 && b.depth < Sp.draft + 1.0 && !b.aground && sim->t - shoalT > 6) {
      shoalT = sim->t; toast("Shoal water - " + fmt("%.1f", b.depth) + " m under you, you draw " + fmt("%.1f", Sp.draft) + " m", "warn");
      Dictionary d; d["type"] = "shoal"; d["flag"] = false; ev.push_back(d);
    }
    updateCoach(dt);
    return ev;
  }
  void action(const String& name) {
    if (!sim) return; std::string a = U8(name); Boat& b = *sim->player;
    if (a == "tack") { if (mc.aiSteer && !mc.aiTactics && b.ai) { assistSide = -b.tack(); b.ai->forceManeuver(); } else startManeuver(b); }
    else if (a == "autotrim") { mc.aTrim = !mc.aTrim; manualTrimT = -1e9; toast(mc.aTrim ? "Auto-trim on" : std::string("Auto-trim off - trim with W/S") + (b.spec->jib.present ? " and Q/E" : "")); }
    else if (a == "kite") { if (b.spec->kite.present) { b.kiteUp = !b.kiteUp; toast(b.kiteUp ? "Hoisting spinnaker" : "Dropping spinnaker"); } }
    else if (a == "autopilot") { autopilot = !autopilot; if (autopilot && !b.ai) b.ai = new AIController(&b, sim.get(), 1.0); toast(autopilot ? "Autopilot on - the AI is sailing your boat" : "Autopilot off - you have the helm"); }
    else if (a == "coach") {   // the coach's line, on or off from the water (kept for next time; a drill is coached whatever this says)
      mc.coach = !mc.coach; mc.save(); if (!mc.coach && !drillOn) coachText.clear();
      toast(mc.coach ? "Coach on" : drillOn ? "Coach off after this drill - a drill is always coached" : "Coach off");
    }
    else if (a == "warp_up") setWarp(1);
    else if (a == "warp_down") setWarp(-1);
    else if (a == "right") { if (b.capsized) { b.righting(); toast("Righting the boat..."); } }
    else if (a == "protest") { if (sim->course) sim->playerProtest(); }
    else if (a == "penalty") { if (sim->course && b.race.started) sim->playerTakePenalty(); }
    else if (a == "ctl_prev" || a == "ctl_next") {
      auto items = sailControlItems(b); if (items.empty()) return;
      sailSel = ((sailSel + (a == "ctl_next" ? 1 : -1)) % (int)items.size() + (int)items.size()) % (int)items.size();
      auto& it = items[sailSel]; char m[120]; std::snprintf(m, 120, "%s: %.0f%%   , ease  . pull  N = trim assist", it.name, (*it.v - it.lo) / (it.hi - it.lo) * 100); toast(m);
    } else if (a == "ctl_reset") { b.manualControls = false; toast("Sail controls back on the trim assist"); }
    else if (a == "ctl_auto") { b.manualControls = !b.manualControls; toast(b.manualControls ? "Sail controls: yours now" : "Sail controls back on the trim assist"); }
    else if (a == "autohike") { mc.aHike = !mc.aHike; toast(mc.aHike ? "Auto-hike on" : "Auto-hike off - hike with the keys or the Hike bar"); }
  }
  // Set something on the trim panel directly (the mouse on the HUD): "main", "jib", "hike" take the bar's 0..1;
  // "control" sets sail control `index` to 0..1 of its range. Whatever is set by hand comes off its automatic helper.
  void hud_set(const String& what, int index, double v) {
    if (!sim) return; std::string w = U8(what); Boat& b = *sim->player; v = clampd(v, 0, 1);
    if (w == "main" || w == "jib") {
      if (w == "main") b.mainSheet = 1 - v; else if (b.spec->jib.present) b.jibSheet = 1 - v;
      manualTrimT = sim->t;
      if (mc.aTrim) { mc.aTrim = false; toast("Auto-trim off - the sheets stay where you set them"); }
    } else if (w == "hike") {
      if (!b.capsized) b.hike = v;
      if (mc.aHike) { mc.aHike = false; toast("Auto-hike off - the crew stays where you put them"); }
    } else if (w == "control") {
      auto items = sailControlItems(b); if (index < 0 || index >= (int)items.size()) return;
      sailSel = index; auto& it = items[index];
      if (!b.manualControls) { b.manualControls = true; toast("Sail controls: yours now (click Auto to give them back)"); }
      *it.v = it.lo + v * (it.hi - it.lo);
    }
  }
  void toast_msg(const String& text, const String& kind) { toast(U8(text), U8(kind)); }

  // ---------------------------------------------------------------- HUD
  Dictionary hud() {
    Dictionary h; if (!sim) return h;
    Boat& b = *sim->player; const BoatSpec& Sp = *b.spec; Course* c = sim->course.get();
    double twa = b.twa() * R2D, tws = b.twsW / KN;
    // (with no mark to aim at, VMG is ground made along the wind: up it on the wind, down it off the wind, and a positive
    // number either way - "-3.5" on a broad reach read like something was wrong)
    double vmg = b.sog * std::cos(b.cog - b.twdW * D2R) / KN; std::string vmgL = std::fabs(twa) > 90 ? "VMG DOWN" : "VMG UP"; if (std::fabs(twa) > 90) vmg = -vmg;
    V2 T; if (legTarget(b, T)) { double brg = std::atan2(T.x - b.x, -(T.z - b.z)); vmg = b.sog * std::cos(b.cog - brg) / KN; vmgL = "VMC"; }
    double pbsp = polarSpeed(Sp.id, tws, std::fabs(twa)), pct = pbsp > 0.3 ? b.u / KN / pbsp * 100 : 0;
    Polar pol = polar(Sp.id, std::max(2.0, tws));
    h["mode"] = S8(sim->cfg.mode); h["time"] = sim->t; h["warp"] = timeScale;
    h["surf"] = surfT > 0.35;
    h["speed"] = b.u / KN; h["target_pct"] = pct; h["vmg"] = vmg; h["vmg_label"] = S8(vmgL); h["heading"] = S8(pad3(b.hdgDeg()));
    h["twa"] = twa; h["tws"] = tws; h["twd"] = wrap360(b.twdW); h["heel"] = std::fabs(b.phi * R2D); h["depth"] = b.depth;
    h["shoal"] = b.depth >= 0 && b.depth < Sp.draft + 1.5;
    h["awa"] = b.awa; h["twa_rad"] = b.twa(); h["polar_up"] = pol.up; h["polar_dn"] = pol.dn; h["boat_name"] = S8(Sp.name);
    // tell-tales
    Array tells;
    auto tell = [&](const char* name, double a, bool active, double sheet) {
      bool eased = sheet > 0.96 && a > 28; Dictionary d; d["name"] = name; d["alpha"] = a; d["active"] = active; d["eased"] = eased;
      d["state"] = !active ? "-" : a < 4 ? "LUFF" : eased ? "EASED" : a > 28 ? "STALL" : a < 8 ? "LIGHT" : a > 20 ? "TIGHT" : "FLOW";
      d["level"] = !active ? 0 : a < 4 ? 2 : eased ? 1 : a > 28 ? 3 : 1; tells.push_back(d);
    };
    tell("main", b.alphaMain, true, b.mainSheet);
    if (Sp.jib.present) tell("jib", b.alphaJib, true, b.jibSheet);
    if (Sp.kite.present) tell("kite", b.alphaKite, b.kiteDeploy > 0.3, b.kiteSheet);
    h["tells"] = tells;
    Array bars; auto bar = [&](const char* n, double v, int col) { Dictionary d; d["name"] = n; d["v"] = clampd(v, 0, 1); d["col"] = col; bars.push_back(d); };
    bar("Main", 1 - b.mainSheet, 0); if (Sp.jib.present) bar("Jib", 1 - b.jibSheet, 0); if (Sp.kite.present) bar("Kite", b.kiteDeploy, 3);
    bar("Hike", b.hike, 1); bar("Rudder", 0.5 + b.rudder / (Sp.rudder.maxAngle * D2R) / 2, 2);
    h["bars"] = bars;
    h["auto_trim"] = mc.aTrim && sim->t - manualTrimT > 4; h["auto_hike"] = mc.aHike; h["autopilot"] = autopilot;
    h["capsized"] = b.capsized; h["aground"] = b.aground; h["kite_up"] = b.kiteUp; h["manual_controls"] = b.manualControls;
    Array ctl; auto items = sailControlItems(b); sailSel = items.empty() ? 0 : std::min(sailSel, (int)items.size() - 1);
    for (size_t i = 0; i < items.size(); i++) {
      auto& it = items[i]; Dictionary d; bool centred = it.lo < 0;
      d["name"] = it.name; d["raw"] = *it.v; d["v"] = (*it.v - it.lo) / (it.hi - it.lo); d["centred"] = centred; d["sel"] = (int)i == sailSel; ctl.push_back(d);
    }
    h["controls"] = ctl;
    // race box
    h["has_course"] = c != nullptr;
    if (c) {
      double rc = sim->raceClock(); RaceState& R = b.race;
      Array flags; for (auto& f : sim->cbFlags) flags.push_back(S8(f)); h["flags"] = flags;
      h["clock"] = rc; h["clock_text"] = S8(fmtTime(rc)); h["finished"] = R.finished; h["started"] = R.started; h["rank"] = R.rank;
      std::string l1, l2; int level = 0;
      if (rc < 0) {
        double side = sim->lineSide(b); const StartLine& stl = c->start;
        double half = std::hypot(stl.cb.x - stl.pin.x, stl.cb.z - stl.pin.z) / 2, ttl = b.u > 0.3 ? -side / b.u : -1;
        double lineBrg = std::atan2(stl.cb.x - stl.pin.x, -(stl.cb.z - stl.pin.z)) * R2D, bias = wrapPi((b.twdW - (lineBrg - 90)) * D2R) * R2D;
        l1 = "To line " + fmt("%.0f m", std::max(0.0, -side)) + (ttl > 0 ? "  -  " + fmt("%.0f s at this speed", ttl) : "");
        l2 = "Line " + fmt("%.0f m", half * 2) + "  -  " + (std::fabs(bias) < 2 ? std::string("square") : std::string(bias > 0 ? "committee boat" : "pin") + " end favoured " + fmt("%.0f", std::fabs(bias)) + " deg");
        h["line_dist"] = std::max(0.0, -side); h["line_time"] = ttl;
      } else if (R.finished) { l1 = (R.dsq ? std::string("DSQ") : "Finished " + ordinal(R.place)) + "  -  " + fmtTime(R.finishT); level = 1; }
      else if (!R.started) { l1 = R.ocs ? "OCS - dip below the line" : "Cross the start line"; level = 3; }
      else if (R.leg < (int)c->legs.size()) {
        const Leg& leg = c->legs[R.leg];
        l1 = "Leg " + std::to_string(R.leg + 1) + "/" + std::to_string(c->legs.size()) + ": " + leg.name;
        std::string ds = R.dist > 1852 ? fmt("%.2f nm", R.dist / 1852) : fmt("%.0f m", R.dist);
        l2 = ds + " to go  -  position " + std::to_string(R.rank) + "/" + std::to_string(sim->boats.size());
      }
      if (R.penalty > 0 && !R.finished) h["penalty"] = S8(fmt("Penalty: %.0f turn(s) owed", R.penalty) + fmt(" (%.0f deg done)", std::fabs(b.headingTurn - R.penaltyStart) * R2D));
      h["race_line1"] = S8(l1); h["race_line2"] = S8(l2); h["race_level"] = level;
      Array rows;
      if (sim->boats.size() > 1) {
        auto rk = rankOrder(); bool team = sim->cfg.mode == "team" || sim->cfg.mode == "match";
        for (size_t i = 0; i < rk.size() && i < 8; i++) {
          Boat* o = rk[i]; Dictionary d;
          std::string st = o->race.finished ? (o->race.dsq ? "DSQ" : fmtTime(o->race.finishT)) : o->race.penalty > 0 ? "penalty" : !o->race.started ? (o->race.ocs ? "OCS" : "") : "";
          d["rank"] = o->race.rank; d["sail"] = S8(o->sailNo); d["name"] = S8(o->isPlayer ? std::string("You") : o->name); d["status"] = S8(st);
          d["me"] = o->isPlayer; d["team"] = team ? sim->X(*o).team : -1; d["warn"] = o->race.penalty > 0 || o->race.ocs; rows.push_back(d);
        }
      }
      h["leaderboard"] = rows;
      if (!sim->ghost.empty()) h["ghost"] = S8("Ghost best " + fmtTime(sim->ghostTime));
    } else {
      double la, lo; Geo::toLL(b.x, b.z, la, lo); int lk = Geo::lakeAt(b.x, b.z);
      h["free_title"] = S8(lk >= 0 && lk < (int)Geo::lakes.size() ? Geo::lakes[lk].name : std::string("Open water"));
      h["free_line1"] = S8(fmt("%.4f ", std::fabs(la)) + (la >= 0 ? "N  " : "S  ") + fmt("%.4f ", std::fabs(lo)) + (lo >= 0 ? "E" : "W"));
      h["free_line2"] = S8(fmt("Fetch %.1f km  -  ", b.fetchM / 1000) + fmt("waves %.1f m", Env::waveHs));
      double cs = std::hypot(b.curX, b.curZ);
      h["free_line3"] = S8(cs > 0.05 ? fmt("Current %.1f kn toward ", cs / KN) + pad3(std::atan2(b.curX, -b.curZ) * R2D) : std::string("Depth source: ") + Geo::srcName(b.depthSrc));
    }
    // messages: the last three still showing
    Array msgs; std::vector<const Message*> rec;
    for (auto& m : sim->messages) {
      double age = sim->t - m.t; if (age < 0 || age > (m.kind == "penalty" ? 9 : 5)) continue;
      if (m.kind == "info" && m.text.find("fouled") == std::string::npos) continue;
      rec.push_back(&m);
    }
    if (rec.size() > 3) rec.erase(rec.begin(), rec.end() - 3);
    for (auto* m : rec) { Dictionary d; d["text"] = S8(m->text); d["kind"] = S8(m->kind); msgs.push_back(d); }
    h["messages"] = msgs;
    h["coach"] = S8(coachText);
    // weather notes
    std::string wx; double eta = Env::frontETA(b.x, b.z, sim->t);
    if (eta < 1e8 && eta > 0 && eta < 1800) wx = fmt("Front in %.0f min: expect a lull, then a big shift to the ", eta / 60) + (Env::S.frontFrom > 315 || Env::S.frontFrom < 45 ? "north" : "north-west");
    else if (eta <= 0 && eta > -600) wx = "Front passing: squalls and a big wind shift";
    else if (Env::S.seaBreeze && Env::seaBreezeStrength(sim->t) > 0.3) { bool sea = Geo::worldRegion() && mc.port >= 0 && mc.port < (int)Geo::ports.size() && Geo::ports[mc.port].lake.find("Lake") == std::string::npos;
      wx = sea ? "Sea breeze filling in near shore" : "Lake breeze filling in near shore"; }
    if (Env::S.climate) {
      auto add = [&](const std::string& t) { wx += wx.empty() ? t : "  -  " + t; };
      if (Env::timelineOn()) {
        Env::WxHour w = Env::timelineNow(sim->t);
        wx.clear(); add(fmt("Forecast %02.0f:00  ", std::floor(Env::clockHours(sim->t))) + compass8(w.twd) + fmt(" %.0f kn", w.tws / KN) + fmt(", gusts %.0f", w.gust / KN));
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
    h["weather"] = S8(wx);
    return h;
  }

  Dictionary audio_state() {
    Dictionary d; if (!sim) return d;
    Boat& b = *sim->player; const BoatSpec& S = *b.spec; double t = sim->t;
    d["wind"] = std::min(0.5, std::pow(b.aws / 12, 2) * 0.4); d["wind_f"] = 400 + b.aws * 40;
    d["water"] = std::min(0.6, std::fabs(b.u) / 6 * 0.5);
    d["luff"] = (b.alphaMain < 3 ? 1.0 : 0.0) * std::min(1.0, b.aws / 6) * 0.3;
    double vh = std::max(1.0, 1.25 * std::sqrt(S.lwl)), sl = clampd(std::fabs(b.u) / vh, 0, 1.5);
    d["wash"] = std::min(0.55, sl * sl * 0.45 + b.planing * 0.15); d["wash_f"] = 350 + sl * 900;
    d["rig"] = clampd((b.aws - 9) / 10, 0, 1) * (S.isDinghy() ? 0.25 : 0.6); d["rig_f"] = 700 + b.aws * 35;
    double slap = 0; V2 f = b.fwd();
    double bh = Env::waveHeight(b.x + f.x * S.loa * 0.45, b.z + f.z * S.loa * 0.45, t), dtt = t - aLastT;
    if (aLastT >= 0 && dtt > 0 && dtt < 0.5) { double rise = (bh - aLastBow) / dtt; aCool -= dtt; if (rise > 0.35 && aCool <= 0 && std::fabs(b.u) > 1.0) { slap = clampd(rise * 0.4 * std::sqrt(std::fabs(b.u) / 3), 0.15, 1); aCool = 0.6; } }
    aLastBow = bh; aLastT = t; d["slap"] = slap;
    double rate = 0, dd = t - aLt;
    if (aLt >= 0 && dd > 0 && dd < 0.5) { double in = std::max(0.0, (aLm - b.mainSheet) / dd) + std::max(0.0, (aLj - b.jibSheet) / dd); rate = std::min(40.0, in * (S.isDinghy() ? 60 : 120)); if (rate < 3) rate = 0; }
    aLm = b.mainSheet; aLj = b.jibSheet; aLt = t; d["ratchet"] = rate;
    double vis = Env::visibility(b.x, b.z, t); bool horn = false;
    if (vis < 1800 && (t - hornT > 55 || t < hornT)) { hornT = t; horn = true; }
    d["fog_horn"] = horn;
    d["squall"] = Env::squallAt(b.x, b.z, t); d["rain"] = clampd(Env::squallAt(b.x, b.z, t) * 1.2, 0, 1);
    return d;
  }
  Dictionary camera_info() {
    Dictionary d; if (!sim) return d;
    Boat& b = *sim->player; const BoatSpec& S = *b.spec;
    d["pos"] = Vector3((float)(b.x - ox()), 0.0f, (float)(b.z - oz())); d["psi"] = b.psi; d["phi"] = b.phi; d["capsized"] = b.capsized;
    d["loa"] = S.loa; d["beam"] = S.beam; d["freeboard"] = S.freeboard; d["dinghy"] = S.isDinghy() || S.isCat(); d["eye_x"] = std::fabs(S.eyeX);
    d["side"] = b.mainSide ? b.mainSide : b.tack(); d["hike_x"] = S.hikeMin + (S.hikeMax - S.hikeMin) * b.hike;
    d["heave"] = Env::waveHeight(b.x, b.z, sim->t); d["tc"] = S.tc; d["mast"] = S.mastHeight;
    return d;
  }
  double ground_height(const Vector3& p) { return Geo::elevation(p.x + ox(), p.z + oz()).h; }

  Dictionary results() {
    Dictionary r; if (!sim) return r;
    scoreSeason();
    Boat& b = *sim->player; bool mixed = sim->cfg.mixed;
    auto rows = sim->scores();
    int myPlace = 0; std::string myCode; for (auto& q : rows) if (q.b->isPlayer) { myPlace = q.place; myCode = q.code; }
    bool ser = seriesMode() && series().active && !series().points.empty();
    std::string title = myPlace > 0 ? ordinal(myPlace) + " place" + (mixed ? " on handicap" : "") + (myCode.empty() ? "" : " (" + myCode + ")")
                      : myCode == "DSQ" ? "Disqualified" : myCode == "DNF" && !b.race.finished ? "Racing" : myCode;
    std::string sub;
    if (sim->cfg.mode == "trial") sub = sim->newBest ? "New personal best - your ghost will race you next time." : (!sim->ghost.empty() ? "Your best is " + fmtTime(sim->ghostTime) + "." : "");
    else { int lk = Geo::lakeAt(b.x, b.z); sub = (lk >= 0 && lk < (int)Geo::lakes.size() ? Geo::lakes[lk].name : std::string("")) + "  -  " + b.spec->name + "  -  " + fmt("%.0f kn", sim->cfg.tws); }
    if (drillOn) r["drill"] = drillReport();
    if (!sit.on) r["notes"] = turnLines();
    if (drillOn && sit.on) { title = !sit.done ? "Still sailing" : sit.good ? "Well sailed" : "Have another go"; sub = "Rules situation"; }
    r["title"] = S8(title); r["sub"] = S8(sub); r["team"] = S8(sim->teamResult); r["mixed"] = mixed; r["place"] = myPlace; r["code"] = S8(myCode); r["new_best"] = sim->newBest;
    Array dec; for (auto& in : sim->incidents) if (in.heard && in.protested && !in.decision.empty() && in.decision != "Umpire penalty") dec.push_back(S8("Jury: " + in.decision));
    r["decisions"] = dec;
    bool pending = false; if (!sim->heardAll && !sim->umpired) for (auto& in : sim->incidents) if (in.protested && !in.heard) pending = true;
    r["pending"] = pending;
    Array out;
    for (auto& sr : rows) {
      Boat* o = sr.b; bool racing = sr.code == "DNF" && !o->race.finished && !sim->X(*o).excluded && !sim->heardAll;
      Dictionary q; q["place"] = sr.place; q["sail"] = S8(o->sailNo); q["name"] = o->isPlayer ? String("You") : S8(o->ai && o->ai->persona ? o->name + " (" + o->ai->personaName() + ")" : o->name); q["me"] = o->isPlayer; q["boat"] = S8(o->spec->name);
      q["team"] = sim->cfg.mode == "team" ? sim->X(*o).team : -1;
      q["elapsed"] = S8(o->race.finished ? fmtTime(o->race.finishT) : racing ? "racing" : "");
      q["corrected"] = S8(mixed && o->race.finished ? fmtTime(o->race.corrected) : "");
      q["points"] = S8(racing ? "" : (sr.code.empty() ? fmt("%.0f", sr.points) : sr.code + " " + fmt("%.0f", sr.points))); q["code"] = S8(racing ? "" : sr.code); q["pts"] = sr.points;
      out.push_back(q);
    }
    r["rows"] = out;
    r["series"] = ser;
    if (ser) {
      r["series_race"] = (int)series().points.size(); r["series_planned"] = series().planned; r["series_more"] = series().points.size() < (size_t)series().planned;
      Array st; for (auto& s : series().standings()) { Dictionary q; q["name"] = S8(s.first == 0 ? std::string("You") : series().names[s.first].substr(0, series().names[s.first].find(' '))); q["points"] = s.second; q["me"] = s.first == 0; st.push_back(q); }
      r["standings"] = st;
    }
    return r;
  }

  // ---------------------------------------------------------------- chart
  Ref<Image> chart_request(int slot, double cx, double cz, double span, int res) { raster[3].detail = true; if (slot == 3 && sim) Scenery::load(sim->cfg.port); return raster[std::max(0, std::min(3, slot))].request(cx, cz, span, res); }
  Ref<Image> chart_work(int slot, double budget) { return raster[std::max(0, std::min(3, slot))].work(budget); }
  // Names for the map: venues, clubs, lights, towns, islands and waters inside a rectangle.
  //   kind 0 venue, 1 club or marina, 2 light, 3 town, 4 water, 5 island / point / landmark
  struct MapName { std::string name; double lat, lon; int kind; };
  std::vector<MapName> mapNames; bool mapNamesLoaded = false;
  void loadMapNames() {
    mapNamesLoaded = true;
    static const struct { const char* n; double la, lo; int k; } PLACES[] = {
#include "places.inc"
    };
    for (auto& p : PLACES) mapNames.push_back({p.n, p.la, p.lo, p.k});
    try {
      json h = json::parse(readFile(dataPath("harbours.json")));
      for (auto& c : h.value("clubs", json::array())) if (c.contains("n") && c.contains("p")) mapNames.push_back({c["n"].get<std::string>(), c["p"][0].get<double>(), c["p"][1].get<double>(), 1});
      for (auto& c : h.value("lights", json::array())) if (c.contains("n") && c.contains("p")) mapNames.push_back({c["n"].get<std::string>(), c["p"][0].get<double>(), c["p"][1].get<double>(), 2});
    } catch (...) {}
    try {
      json L = json::parse(readFile(dataPath("landmarks.json")));
      for (auto& l : L.value("landmarks", json::array())) { std::string t = l.value("type", ""), n = l.value("name", ""); if (n.empty() || t == "skyline") continue; mapNames.push_back({n, l.value("lat", 0.0), l.value("lon", 0.0), t == "light" || t == "screwpile" ? 2 : 5}); }
    } catch (...) {}
  }
  Array map_labels(double x0, double z0, double x1, double z1, double span) {
    Array out; if (!mapNamesLoaded) loadMapNames();
    auto add = [&](const std::string& n, V2 p, int kind) { if (p.x < x0 || p.x > x1 || p.z < z0 || p.z > z1) return; Dictionary q; q["x"] = p.x; q["z"] = p.z; q["name"] = S8(n); q["kind"] = kind; out.push_back(q); };
    bool worldR = Geo::worldRegion();
    for (auto& m : mapNames) {
      if ((m.kind == 1 || m.kind == 2) && span > 9000) continue;
      // (the detailed lake charts are one map; anywhere else the map is centred on the venue, so only what is near it projects sensibly)
      V2 p = Geo::toXZ(m.lat, m.lon); if (!Geo::inRegion(p.x, p.z)) continue;
      add(m.name, p, m.kind);
    }
    for (size_t i = 0; i < Geo::ports.size(); i++) { const Port& P = Geo::ports[i]; if (P.world != worldR) continue; if (worldR && sim && (int)i != sim->cfg.port) continue; add(P.name, {P.x, P.z}, 0); }
    if (span < 9000) for (auto& n : Scenery::names()) add(n.name, n.p, 1);
    if (span < 60000) for (auto& lk : Geo::lakes) {   // a lake's name, where its middle is in view
      if (lk.rings.empty() || lk.rings[0].empty() || lk.name.empty()) continue; V2 c{0, 0}; for (auto& q : lk.rings[0]) c = c + q; c = c * (1.0 / lk.rings[0].size());
      if (Geo::depthAt(c.x, c.z).depth > 0) add(lk.name, c, 4);
    }
    return out;
  }
  Dictionary chart_overlays(double x0, double z0, double x1, double z1, double span) {
    Dictionary d; Array snd, haz, aids;
    auto inV = [&](V2 p) { return p.x > x0 && p.x < x1 && p.z > z0 && p.z < z1; };
    if (span < 7000) {
      std::set<long long> used; double sep = span / 30;
      for (auto& s : Depth::soundings) {
        if (!inV(s.p)) continue; long long k = (long long)std::floor(s.p.x / sep) * 1000003LL + (long long)std::floor(s.p.z / sep);
        if (!used.insert(k).second) continue;
        snd.push_back(Vector3((float)s.p.x, (float)s.depth, (float)s.p.z));
      }
    }
    if (span < 15000) for (auto& h : Depth::hazards) {
      if (!inV(h.p)) continue; Dictionary q; q["x"] = h.p.x; q["z"] = h.p.z; q["type"] = h.type == "WRECKS" ? 0 : h.type == "UWTROC" ? 1 : 2; haz.push_back(q);
    }
    if (span < 40000) for (auto& a : Depth::aids) {
      if (!inV(a.p)) continue; Dictionary q; q["x"] = a.p.x; q["z"] = a.p.z; q["light"] = a.type == "LIGHTS"; q["beacon"] = a.type.rfind("BCN", 0) == 0;
      q["colour"] = a.colour; q["shape"] = a.shape; q["name"] = S8(shortName(a.name)); aids.push_back(q);
    }
    d["soundings"] = snd; d["hazards"] = haz; d["aids"] = aids;
    return d;
  }
  // What the chart and the 3D view draw of the race, in sim coordinates (the chart's frame).
  // The recorded race for the review screen: {rc0, dt, n, twd: [deg], boats: [{sail, name, me, team, loa, finished, x, z, psi}]} (sim coordinates, as the chart uses)
  Dictionary review() {
    Dictionary d; d["n"] = 0; if (!sim || rev.n < 2 || rev.xzp.size() != sim->boats.size()) return d;
    d["rc0"] = rev.rc0; d["dt"] = rev.dt; d["n"] = rev.n;
    PackedFloat32Array tw; for (double v : rev.twd) tw.push_back((float)v); d["twd"] = tw;
    Array boats;
    for (size_t i = 0; i < sim->boats.size(); i++) {
      const Boat& o = *sim->boats[i]; const auto& v = rev.xzp[i]; Dictionary q;
      q["sail"] = S8(o.sailNo); q["name"] = o.isPlayer ? String("You") : S8(o.name); q["me"] = o.isPlayer; q["loa"] = o.spec->loa;
      q["team"] = sim->cfg.mode == "team" ? sim->X(o).team : -1; q["finished"] = o.race.finished;
      PackedFloat32Array x, z, p; int n = (int)(v.size() / 3); x.resize(n); z.resize(n); p.resize(n);
      for (int k = 0; k < n; k++) { x[k] = v[k * 3]; z[k] = v[k * 3 + 1]; p[k] = v[k * 3 + 2]; }
      q["x"] = x; q["z"] = z; q["psi"] = p; boats.push_back(q);
    }
    d["boats"] = boats;
    Array tv; for (auto& e : turns) { Dictionary q; q["rc"] = e.rc; q["x"] = e.x; q["z"] = e.z; q["kind"] = e.kind; q["up"] = e.up; q["margin"] = e.margin; tv.push_back(q); }
    d["turns"] = tv;
    return d;
  }
  // What the top-down tactics view draws beyond chart_race: every boat with its sail, the wind over the area as a grid,
  // who must keep clear between the player and the boats round it, and whether the player is on the favoured tack.
  //   wind: n*n pairs (direction it blows from in degrees, speed in knots), row by row from (cx - span/2, cz - span/2)
  Dictionary tactics(double cx, double cz, double span, int n) {
    Dictionary d; if (!sim) return d;
    Boat& b = *sim->player; Course* c = sim->course.get(); double t = sim->t;
    d["time"] = t; d["twd"] = wrap360(b.twdW); d["tws"] = b.twsW / KN; d["axis"] = wrap360(sim->cfg.twd); d["racing"] = c != nullptr; d["clock"] = c ? sim->raceClock() : 0.0;
    n = std::max(2, std::min(24, n));
    // The wind grid costs about a millisecond (441 wind and depth look-ups), so it is refreshed five times a second,
    // not every frame; the view moves a metre or two in between, which a 70 m grid does not show.
    PackedFloat32Array& w = tacWind; double wall = nowMs();
    if (w.size() != n * n * 2 || wall - tacWindAt > 200 || std::fabs(span - tacWindSpan) > 1e-6 || std::hypot(cx - tacWindX, cz - tacWindZ) > span * 0.02) {
      w.resize(n * n * 2); tacWindAt = wall; tacWindSpan = span; tacWindX = cx; tacWindZ = cz;
      for (int j = 0; j < n; j++) for (int i = 0; i < n; i++) {
        double gx = cx + (i / (n - 1.0) - 0.5) * span, gz = cz + (j / (n - 1.0) - 0.5) * span; Env::Wind q = Env::windAt(gx, gz, t);
        w[(j * n + i) * 2] = (float)q.twd; w[(j * n + i) * 2 + 1] = Geo::depthAt(gx, gz).depth < 0 ? -1.0f : (float)(q.tws / KN);   // -1: on land (no patch, no arrow)
      }
    }
    d["wind_x"] = tacWindX; d["wind_z"] = tacWindZ;
    d["wind"] = w; d["wind_n"] = n; d["wind_mean"] = Env::meanWindAt(cx, cz, t).tws / KN;
    Array boats;
    for (auto& o : sim->boats) {
      Dictionary q; q["x"] = o->x; q["z"] = o->z; q["psi"] = o->psi; q["loa"] = o->spec->loa; q["beam"] = o->spec->beam; q["boom"] = std::fabs(o->boomAngle); q["trim"] = o->alphaMain < 4 ? 1 : (o->alphaMain > 28 && o->mainSheet <= 0.96 && std::fabs(o->twa()) * R2D < 120) ? 2 : 0;
      q["tack"] = o->tack(); q["twa"] = o->twa() * R2D; q["me"] = o->isPlayer; q["sail"] = S8(o->sailNo); q["name"] = o->isPlayer ? String("You") : S8(o->name);
      q["penalty"] = o->race.penalty > 0; q["finished"] = o->race.finished; q["started"] = o->race.started; q["rank"] = o->race.rank; q["kn"] = o->u / KN;
      q["kite"] = o->kiteUp; q["shadow"] = sim->shadowAt(*o); q["team"] = sim->cfg.mode == "team" ? sim->X(*o).team : -1;
      boats.push_back(q);
    }
    d["boats"] = boats;
    // right of way between the player and each boat close enough to matter
    Array pairs;
    if (c && !b.race.finished) for (size_t i = 0; i < sim->boats.size(); i++) {
      Boat* o = sim->boats[i].get(); if (o == &b || o->race.finished) continue;
      double dist = std::hypot(o->x - b.x, o->z - b.z); if (dist > (b.spec->loa + o->spec->loa) * 4 + 30) continue;
      auto g = sim->whoKeepsClear(&b, o); if (!g.first) continue;
      Dictionary q; q["i"] = (int)i; q["mine"] = g.first == &b; q["rule"] = S8(g.second); q["dist"] = dist; pairs.push_back(q);
    }
    d["pairs"] = pairs;
    bool up = true; double m = 0;
    int lay = 0; if (favoured(b, up, m, &lay)) { d["fav"] = m; d["up"] = up; d["lay"] = lay; }
    if (trendPref != 0 && lay == 0 && !ds.cue.empty()) d["fav_text"] = S8(ds.cue);   // a wind turning one way: say so, not "headed"
    if (drillOn && !ds.cue.empty()) { std::string fo = drillOn->focus; if (fo == "cover" || fo == "puff" || fo == "finish" || (fo == "lay" && lay <= 0)) d["fav_text"] = S8(ds.cue); }   // these drills are not about the shifts
    if (sit.on && drillOn) { d["cue"] = S8(sit.done ? std::string("Done") : std::string(drillOn->tip)); d["sit"] = true; }
    if (c && b.race.started && !b.race.finished && b.race.leg < (int)c->legs.size()) {
      const Leg& leg = c->legs[b.race.leg];
      if (leg.type == "round" && leg.mark >= 0) { d["zone_x"] = c->marks[leg.mark].x; d["zone_z"] = c->marks[leg.mark].z; d["zone_r"] = 3 * b.spec->loa; }
    }
    return d;
  }
  Dictionary chart_race(double span) {
    Dictionary d; if (!sim) return d;
    Boat& b = *sim->player; Course* c = sim->course.get();
    d["px"] = b.x; d["pz"] = b.z; d["twd"] = b.twdW; d["type"] = S8(c ? c->type : std::string("free")); d["length"] = c ? c->length : 0.0;
    Array boats;
    for (auto& o : sim->boats) { Dictionary q; q["x"] = o->x; q["z"] = o->z; q["psi"] = o->psi; q["loa"] = o->spec->loa; q["me"] = o->isPlayer; q["penalty"] = o->race.penalty > 0; boats.push_back(q); }
    d["boats"] = boats;
    if (c) {
      PackedVector2Array route; for (auto& p : c->route) route.push_back(Vector2((float)p.x, (float)p.z)); d["route"] = route;
      PackedVector2Array lines; lines.push_back(Vector2((float)c->start.pin.x, (float)c->start.pin.z)); lines.push_back(Vector2((float)c->start.cb.x, (float)c->start.cb.z));
      lines.push_back(Vector2((float)c->finA.x, (float)c->finA.z)); lines.push_back(Vector2((float)c->finB.x, (float)c->finB.z)); d["lines"] = lines;
      const Leg* next = b.race.leg < (int)c->legs.size() ? &c->legs[b.race.leg] : nullptr;
      Array marks;
      for (size_t i = 0; i < c->marks.size(); i++) {
        const Mark& m = c->marks[i]; bool isNext = next && next->type != "finish" && (next->mark == (int)i || (next->type == "gate" && next->mark2 == (int)i));
        Dictionary q; q["x"] = m.x; q["z"] = m.z; q["next"] = isNext; q["kind"] = S8(m.kind);
        q["color"] = m.kind == "committee" || m.kind == "finboat" ? Color(1, 1, 1) : colOf(m.color ? m.color : 0xff7a00); marks.push_back(q);
      }
      d["marks"] = marks;
      if (next && b.race.started && !b.race.finished) {
        V2 Tm = next->type == "finish" ? V2{(next->a.x + next->b.x) / 2, (next->a.z + next->b.z) / 2} : V2{c->marks[next->mark].x, c->marks[next->mark].z};
        Polar pol = polar(b.spec->id, b.twsW / KN); PackedVector2Array lay; lay.push_back(Vector2((float)Tm.x, (float)Tm.z));
        for (double off : {pol.up, -pol.up, pol.dn, -pol.dn}) { double back = (b.twdW + off + 180) * D2R; lay.push_back(Vector2((float)(Tm.x + std::sin(back) * span), (float)(Tm.z - std::cos(back) * span))); }
        d["laylines"] = lay;
      }
    }
    if (sim->trial && sim->ghost.size() > 1 && sim->raceClock() >= 0) {
      double rc = sim->raceClock(); const auto& G = sim->ghost; size_t k = 0;
      while (k + 1 < G.size() && G[k + 1].t < rc) k++;
      if (k + 1 < G.size()) {
        double f = clampd((rc - G[k].t) / std::max(1e-3, (double)(G[k + 1].t - G[k].t)), 0, 1);
        double gx = G[k].x + (G[k + 1].x - G[k].x) * f, gz = G[k].z + (G[k + 1].z - G[k].z) * f, gp = G[k].psi + wrapPi(G[k + 1].psi - G[k].psi) * f;
        d["ghost"] = Vector3((float)gx, (float)gp, (float)gz);
      }
    }
    return d;
  }
  Dictionary depth_info(double x, double z) {
    Dictionary d; DepthInfo di = Geo::depthAt(x, z); double la, lo; Geo::toLL(x, z, la, lo);
    d["text"] = S8(di.depth < 0 ? std::string("Land") : fmt("%.1f m", di.depth) + fmt("  (%.0f ft)  ", di.depth * 3.2808) + Geo::srcName(di.src));
    d["pos"] = S8(fmt("%.4f ", std::fabs(la)) + (la >= 0 ? "N  " : "S  ") + fmt("%.4f ", std::fabs(lo)) + (lo >= 0 ? "E" : "W"));
    d["depth"] = di.depth;
    return d;
  }
};

void registerGame() { GDREGISTER_CLASS(LfxGame); }
}  // namespace lfxg

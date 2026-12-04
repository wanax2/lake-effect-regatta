#include "depth.h"
#include "geo.h"
#include "../third_party/json.hpp"
#include <unordered_map>
#define STB_IMAGE_IMPLEMENTATION
#define STBI_ONLY_PNG
#include "../third_party/stb_image.h"

using json = nlohmann::json;
namespace lfx {
namespace Depth {

std::vector<NavAid> aids;
std::vector<Hazard> hazards;
std::vector<Sounding> soundings;

struct Img { int w = 0, h = 0; std::vector<int16_t> d; };
struct LLPatch { std::string name; double lon0, lat0, dlon, dlat; int nx, ny; Img img; };
struct TileRef { int col, row, code; };
struct TileSet { std::string name; double T = 10000, res = 25; int n = 400, cols = 10; Img img; std::unordered_map<long long, TileRef> map; };
static std::vector<LLPatch> patches;
static TileSet enc;                 // NOAA ENC + NYSDEC Seneca (code 1; may contain land)
static std::vector<TileSet> extra;  // inland surveys (codes 4+) and modelled lakes (code 3); water only
static std::unordered_map<int, std::string> srcNames;
static bool isReady = false;

static bool loadPng16(const std::string& path, Img& out) {
  int w, h, c;
  unsigned char* p = stbi_load(path.c_str(), &w, &h, &c, 3);
  if (!p) return false;
  out.w = w; out.h = h; out.d.resize((size_t)w * h);
  for (size_t i = 0; i < out.d.size(); i++) {
    const unsigned char* q = p + i * 3;
    out.d[i] = q[2] < 128 ? (int16_t)NODATA : (int16_t)(((q[0] << 8) | q[1]) - 32768);
  }
  stbi_image_free(p);
  return true;
}

bool load(const std::string& dir) {
  try {
    json idx = json::parse(readFile(dir + "/depth_index.json"));
    for (auto& p : idx["patches"]) {
      std::string file = p["file"].get<std::string>();
      file = file.substr(file.find_last_of('/') + 1);
      if (p["type"] == "tiles") {
        TileSet ts; ts.name = p.value("name", std::string("enc")); ts.T = p["T"]; ts.res = p["res"]; ts.n = p["n"]; ts.cols = p["cols"];
        if (!loadPng16(dir + "/" + file, ts.img)) return false;
        for (auto& t : p["tiles"]) ts.map[(long long)t[0].get<int>() * 100003LL + t[1].get<int>()] = {t[2].get<int>(), t[3].get<int>(), t.size() > 4 ? t[4].get<int>() : 1};
        if (ts.name == "enc") enc = std::move(ts); else extra.push_back(std::move(ts));
      } else {
        LLPatch L; L.name = p["name"]; L.lon0 = p["lon0"]; L.lat0 = p["lat0"]; L.dlon = p["dlon"]; L.dlat = p["dlat"]; L.nx = p["nx"]; L.ny = p["ny"];
        if (!loadPng16(dir + "/" + file, L.img)) return false;
        patches.push_back(std::move(L));
      }
    }
    if (idx.contains("srcNames")) for (auto& kv : idx["srcNames"].items()) srcNames[std::stoi(kv.key())] = kv.value().get<std::string>();
    json f = json::parse(readFile(dir + "/enc_features.json"));
    for (auto& a : f["aids"]) {
      NavAid n; n.type = a["t"]; n.name = a.value("n", ""); n.p = {a["p"][0], a["p"][1]};
      if (a.contains("c") && a["c"].size()) n.colour = a["c"][0];
      n.cat = a.value("cat", 0); n.shape = a.value("shp", 0);
      aids.push_back(n);
    }
    for (auto& h : f["hazards"]) { Hazard z; z.type = h["t"]; z.p = {h["p"][0], h["p"][1]}; z.depth = h["d"].is_null() ? -1.0 : h["d"].get<double>(); hazards.push_back(z); }
    for (auto& s : f["soundings"]) soundings.push_back({{s[0], s[1]}, s[2]});
  } catch (...) { return false; }
  isReady = true;
  return true;
}
bool ready() { return isReady; }
std::string sourceName(int src) {
  auto it = srcNames.find(src);
  if (it != srcNames.end()) return it->second;
  return src == 1 ? "NOAA chart" : src == 2 ? "NOAA NCEI" : "estimated";
}

static double bil(int a, int b, int c, int e, double tx, double tz, bool landGuard) {
  bool va = a != NODATA, vb = b != NODATA, vc = c != NODATA, ve = e != NODATA;
  int nearest = tx < 0.5 ? (tz < 0.5 ? a : c) : (tz < 0.5 ? b : e);
  if (va && vb && vc && ve) {
    if (landGuard && (((a > 0) != (b > 0)) || ((a > 0) != (c > 0)) || ((a > 0) != (e > 0)))) return nearest;
    return (a * (1 - tx) + b * tx) * (1 - tz) + (c * (1 - tx) + e * tx) * tz;
  }
  if (nearest != NODATA) return nearest;
  return va ? a : vb ? b : vc ? c : ve ? e : NODATA;
}
static double tileAt(const TileSet& enc, double x, double z, int* code = nullptr) {
  if (enc.img.d.empty()) return NODATA;
  int i = (int)std::floor(x / enc.T), j = (int)std::floor(z / enc.T);
  auto it = enc.map.find((long long)i * 100003LL + j);
  if (it == enc.map.end()) return NODATA;
  if (code) *code = it->second.code;
  int n = enc.n; double res = enc.res;
  double fx = (x - i * enc.T) / res - 0.5, fz = (z - j * enc.T) / res - 0.5;
  int ix = std::max(0, std::min(n - 2, (int)std::floor(fx))), iz = std::max(0, std::min(n - 2, (int)std::floor(fz)));
  double tx = clampd(fx - ix, 0, 1), tz = clampd(fz - iz, 0, 1);
  int W = enc.img.w; size_t base = (size_t)(it->second.row * n + iz) * W + it->second.col * n + ix;
  const auto& d = enc.img.d;
  return bil(d[base], d[base + 1], d[base + W], d[base + W + 1], tx, tz, true);
}
static double llAt(double x, double z) {
  if (patches.empty()) return NODATA;
  double lat, lon; Geo::toLL(x, z, lat, lon);
  for (auto& p : patches) {
    double fx = (lon - p.lon0) / p.dlon, fz = (lat - p.lat0) / p.dlat;
    if (fx < 0 || fz < 0 || fx > p.nx - 1 || fz > p.ny - 1) continue;
    int ix = std::min(p.nx - 2, (int)std::floor(fx)), iz = std::min(p.ny - 2, (int)std::floor(fz));
    size_t k = (size_t)iz * p.nx + ix; const auto& d = p.img.d;
    double v = bil(d[k], d[k + 1], d[k + p.nx], d[k + p.nx + 1], fx - ix, fz - iz, false);
    if (v != NODATA) return v;
  }
  return NODATA;
}
int encCell(double x, double z) {
  if (!isReady || enc.img.d.empty()) return -1;
  int i = (int)std::floor(x / enc.T), j = (int)std::floor(z / enc.T);
  auto it = enc.map.find((long long)i * 100003LL + j);
  if (it == enc.map.end()) return -1;
  int n = enc.n; int ix = std::max(0, std::min(n - 1, (int)std::floor((x - i * enc.T) / enc.res))), iz = std::max(0, std::min(n - 1, (int)std::floor((z - j * enc.T) / enc.res)));
  int v = enc.img.d[(size_t)(it->second.row * n + iz) * enc.img.w + it->second.col * n + ix];
  return v == NODATA ? -1 : v > 0 ? 1 : 0;
}
double encRes() { return enc.res; }
bool thinLand(double x, double z) {
  if (encCell(x, z) != 1) return false;
  double r = enc.res;
  static const int D[4][2] = {{1, 0}, {0, 1}, {1, 1}, {1, -1}};
  for (auto& d : D) {
    double dl = (d[0] && d[1]) ? 0.7071 : 1.0;
    int a = -1, b = -1;
    for (int k = 1; k <= 2 && a < 0; k++) if (encCell(x + d[0] * k * r * dl, z + d[1] * k * r * dl) == 0) a = k;
    for (int k = 1; k <= 2 && b < 0; k++) if (encCell(x - d[0] * k * r * dl, z - d[1] * k * r * dl) == 0) b = k;
    if (a > 0 && b > 0) return true;   // water on both sides within two cells: at most ~3 cells (75 m) wide
  }
  return false;
}
bool surveyed(double x, double z, const std::string& lakeName, double& h, bool& land, bool& known, int& src) {
  if (!isReady) return false;
  double e = tileAt(enc, x, z);
  if (e != NODATA) {
    src = 1;
    if (e > 0) { double l = llAt(x, z); land = true; known = l != NODATA && l > 0; h = known ? l / 10 : 0; return true; }
    // A charted depth of nothing at all: the chart's drying areas, and islands whose land the chart left as a 0 m
    // depth area (the Toronto Islands). Where the lake survey has land there too, it is land.
    if (e > -0.5) { double l = llAt(x, z); if (l != NODATA && l >= 0) { land = true; known = l > 0; h = l / 10; return true; } }
    land = false; known = true; h = e / 10; return true;
  }
  for (auto& ts : extra) {
    int code = 0; double v = tileAt(ts, x, z, &code);
    if (v != NODATA && v < 0) { src = code; land = false; known = true; h = v / 10; return true; }
  }
  if (!lakeName.empty() && lakeName != "Lake Ontario" && lakeName != "Lake Erie") return false;
  double l = llAt(x, z);
  // (the lake survey gives water as negative decimetres; exactly 0 is ground it did not measure: land - the Toronto
  //  Islands are 0 in it, and with no other chart there they used to be a 5 cm deep lagoon)
  if (l != NODATA) { src = 2; h = l / 10; land = l >= 0; known = l > 0; return true; }
  return false;
}

}  // namespace Depth
}  // namespace lfx

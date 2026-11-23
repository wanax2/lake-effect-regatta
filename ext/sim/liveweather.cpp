#include "liveweather.h"
#include <cstring>
#include "../third_party/json.hpp"
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <fstream>
#include <sstream>
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <winhttp.h>
#else
#include <sys/stat.h>   // stat for file ages
#endif

namespace lfx {
namespace Live {
using nlohmann::json;

static std::string coord(double v) { char b[32]; std::snprintf(b, 32, "%.2f", std::round(v * 100) / 100); return b; }
static const char* HOST_FC = "api.open-meteo.com";
static const char* HOST_MAR = "marine-api.open-meteo.com";
static std::string fcPath(double lat, double lon) {
  return "/v1/forecast?latitude=" + coord(lat) + "&longitude=" + coord(lon) +
         "&hourly=temperature_2m,precipitation,weather_code,cloud_cover,visibility,wind_speed_10m,wind_direction_10m,wind_gusts_10m"
         "&wind_speed_unit=ms&timezone=auto&past_days=1&forecast_days=7";
}
static std::string marPath(double lat, double lon) {
  return "/v1/marine?latitude=" + coord(lat) + "&longitude=" + coord(lon) +
         "&hourly=wave_height,wave_period,wave_direction,swell_wave_height,swell_wave_period,swell_wave_direction,sea_surface_temperature"
         "&timezone=auto&past_days=1&forecast_days=7";
}
std::string forecastUrl(double lat, double lon) { return std::string("https://") + HOST_FC + fcPath(lat, lon); }
std::string marineUrl(double lat, double lon) { return std::string("https://") + HOST_MAR + marPath(lat, lon); }

static double num(const json& a, size_t i) { if (!a.is_array() || i >= a.size() || !a[i].is_number()) return NAN; return a[i].get<double>(); }
// convert a speed in the unit the reply declares to m/s (we ask for m/s; this guards against a changed default)
static double speedK(const json& units, const char* key) {
  std::string u = units.is_object() ? units.value(key, std::string("m/s")) : std::string("m/s");
  if (u == "km/h") return 1 / 3.6; if (u == "kn") return 0.514444; if (u == "mp/h" || u == "mph") return 0.44704; return 1;
}
bool parse(const std::string& fcJson, const std::string& marJson, Env::Timeline& out, std::string& err) {
  out = Env::Timeline();
  json j;
  try { j = json::parse(fcJson); } catch (...) { err = "The weather service sent an unreadable reply"; return false; }
  if (!j.is_object()) { err = "The weather service sent an unreadable reply"; return false; }
  if (j.value("error", false)) { err = "Weather service: " + j.value("reason", std::string("request refused")); return false; }
  if (!j.contains("hourly") || !j["hourly"].contains("time")) { err = "The forecast has no hourly data"; return false; }
  const json& H = j["hourly"]; const json& U = j.contains("hourly_units") ? j["hourly_units"] : json();
  const json& T = H["time"]; size_t n = T.size();
  auto arr = [&](const char* k) -> const json& { static const json none; return H.contains(k) ? H[k] : none; };
  const json &ws = arr("wind_speed_10m"), &wd = arr("wind_direction_10m"), &wg = arr("wind_gusts_10m"), &tt = arr("temperature_2m"),
             &cc = arr("cloud_cover"), &pr = arr("precipitation"), &wc = arr("weather_code"), &vv = arr("visibility");
  if (!ws.is_array() || !wd.is_array()) { err = "The forecast has no wind data"; return false; }
  double ks = speedK(U, "wind_speed_10m"), kg = speedK(U, "wind_gusts_10m");
  std::string tu = U.is_object() ? U.value("temperature_2m", std::string("C")) : std::string("C"); bool fahr = tu.find('F') != std::string::npos;
  std::string vu = U.is_object() ? U.value("visibility", std::string("m")) : std::string("m"); double kv = vu == "ft" ? 0.3048 : 1;
  Env::WxHour last;
  for (size_t i = 0; i < n; i++) {
    Env::WxHour w; double s = num(ws, i), d = num(wd, i);
    if (std::isnan(s) || std::isnan(d)) { if (out.h.empty()) continue; w = last; }   // gaps: hold the last good hour
    else {
      w.tws = s * ks; w.twd = d; double g = num(wg, i); w.gust = std::isnan(g) ? w.tws * 1.4 : std::max(w.tws, g * kg);
      double t = num(tt, i); if (!std::isnan(t)) w.temp = fahr ? (t - 32) / 1.8 : t; else w.temp = last.temp;
      double c = num(cc, i); w.cloud = std::isnan(c) ? 0 : std::min(1.0, std::max(0.0, c / 100));
      double p = num(pr, i); w.rain = std::isnan(p) ? 0 : std::max(0.0, p);
      double v = num(vv, i); w.vis = std::isnan(v) ? 1e9 : v * kv;
      double k = num(wc, i); w.code = std::isnan(k) ? 0 : (int)k;
    }
    out.h.push_back(w); out.time.push_back(T[i].get<std::string>()); last = w;
  }
  if (out.h.size() < 2) { err = "The forecast has no usable hours"; out = Env::Timeline(); return false; }
  out.lat = j.value("latitude", 0.0); out.lon = j.value("longitude", 0.0); out.utcOffset = j.value("utc_offset_seconds", 0.0);
  out.valid = true;
  // marine model: optional, sea areas only (inland lakes come back as nulls or an error)
  if (!marJson.empty()) {
    try {
      json m = json::parse(marJson);
      if (m.is_object() && !m.value("error", false) && m.contains("hourly") && m["hourly"].contains("time")) {
        const json& MH = m["hourly"]; const json& MT = MH["time"];
        auto ma = [&](const char* k) -> const json& { static const json none; return MH.contains(k) ? MH[k] : none; };
        const json &hs = ma("wave_height"), &tp = ma("wave_period"), &dr = ma("wave_direction"), &sh = ma("swell_wave_height"), &st = ma("swell_wave_period"), &sd = ma("swell_wave_direction"), &ss = ma("sea_surface_temperature");
        size_t k = 0;
        for (size_t i = 0; i < out.h.size(); i++) {
          while (k < MT.size() && MT[k].get<std::string>() < out.time[i]) k++;
          if (k >= MT.size() || MT[k].get<std::string>() != out.time[i]) continue;
          Env::WxHour& w = out.h[i];
          w.waveHs = num(hs, k); w.waveTp = num(tp, k); w.waveDir = num(dr, k); w.swellHs = num(sh, k); w.swellTp = num(st, k); w.swellDir = num(sd, k); w.sst = num(ss, k);
          if (!std::isnan(w.waveHs) || !std::isnan(w.sst)) out.marine = true;
        }
      }
    } catch (...) {}
  }
  return true;
}

std::string localDate(double utcOffsetSec, int dayOffset) {
  std::time_t t = std::time(nullptr) + (std::time_t)utcOffsetSec + (std::time_t)dayOffset * 86400;
  std::tm g; 
#ifdef _WIN32
  gmtime_s(&g, &t);
#else
  gmtime_r(&t, &g);
#endif
  char b[16]; std::strftime(b, 16, "%Y-%m-%d", &g); return b;
}
int localHourNow(double utcOffsetSec) { std::time_t t = std::time(nullptr) + (std::time_t)utcOffsetSec; return (int)((t % 86400 + 86400) % 86400 / 3600); }
const char* codeText(int c) {
  if (c == 0) return "Clear"; if (c <= 2) return "Partly cloudy"; if (c == 3) return "Overcast"; if (c == 45 || c == 48) return "Fog";
  if (c >= 51 && c <= 57) return "Drizzle"; if (c >= 61 && c <= 67) return "Rain"; if (c >= 71 && c <= 77) return "Snow";
  if (c >= 80 && c <= 82) return "Showers"; if (c == 85 || c == 86) return "Snow showers"; if (c >= 95) return "Thunderstorm";
  return "Cloudy";
}

// ---------------- fetching ----------------
static std::string readAll(const std::string& p) { std::ifstream f(p, std::ios::binary); if (!f) return ""; std::stringstream ss; ss << f.rdbuf(); return ss.str(); }
static void writeAll(const std::string& p, const std::string& s) { std::ofstream f(p, std::ios::binary); f << s; }
static double fileAgeSec(const std::string& p) {
#ifdef _WIN32
  WIN32_FILE_ATTRIBUTE_DATA a; if (!GetFileAttributesExA(p.c_str(), GetFileExInfoStandard, &a)) return 1e18;
  FILETIME now; GetSystemTimeAsFileTime(&now);
  ULARGE_INTEGER x, y; x.LowPart = a.ftLastWriteTime.dwLowDateTime; x.HighPart = a.ftLastWriteTime.dwHighDateTime; y.LowPart = now.dwLowDateTime; y.HighPart = now.dwHighDateTime;
  return (double)(y.QuadPart - x.QuadPart) / 1e7;
#else
  struct stat st; if (stat(p.c_str(), &st) != 0) return 1e18; return std::difftime(std::time(nullptr), st.st_mtime);
#endif
}
static std::string cacheFile(const char* kind, double lat, double lon) {
  static bool made = false;
  if (!made) {
    made = true;
#ifdef _WIN32
    CreateDirectoryA(userPath("weather").c_str(), nullptr);
#endif
  }
  return userPath("weather/") + kind + "_" + coord(lat) + "_" + coord(lon) + ".json";
}
static std::string ageText(double sec) {
  char b[64];
  if (sec < 5400) std::snprintf(b, 64, "%.0f min ago", std::max(1.0, sec / 60)); else if (sec < 172800) std::snprintf(b, 64, "%.0f h ago", sec / 3600); else std::snprintf(b, 64, "%.0f days ago", sec / 86400);
  return b;
}

struct Job { double lat = 1e9, lon = 1e9; State st = State::Idle; std::string err; Env::Timeline tl; };
static Job J;   // guarded by lock() on Windows (worker thread writes st/err/tl once, at the end)

#ifdef _WIN32
static CRITICAL_SECTION CS; static bool csInit = false; static HANDLE worker = nullptr;
static void lock() { if (!csInit) { InitializeCriticalSection(&CS); csInit = true; } EnterCriticalSection(&CS); }
static void unlock() { LeaveCriticalSection(&CS); }
// HTTPS GET; returns false (with why) on any failure. 8 s to connect, 12 s to receive.
static bool httpGet(const char* host, const std::string& path, std::string& body, std::string& why) {
  body.clear();
  HINTERNET ses = WinHttpOpen(L"LakeEffectRegatta/1.6", WINHTTP_ACCESS_TYPE_DEFAULT_PROXY, WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
  if (!ses) { why = "No connection"; return false; }
  WinHttpSetTimeouts(ses, 6000, 8000, 8000, 12000);
  std::wstring wh(host, host + std::strlen(host)), wp(path.begin(), path.end());
  bool ok = false; HINTERNET con = WinHttpConnect(ses, wh.c_str(), INTERNET_DEFAULT_HTTPS_PORT, 0), req = nullptr;
  if (con) req = WinHttpOpenRequest(con, L"GET", wp.c_str(), nullptr, WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES, WINHTTP_FLAG_SECURE);
  if (req && WinHttpSendRequest(req, WINHTTP_NO_ADDITIONAL_HEADERS, 0, WINHTTP_NO_REQUEST_DATA, 0, 0, 0) && WinHttpReceiveResponse(req, nullptr)) {
    DWORD code = 0, sz = sizeof(code);
    WinHttpQueryHeaders(req, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, WINHTTP_HEADER_NAME_BY_INDEX, &code, &sz, WINHTTP_NO_HEADER_INDEX);
    for (;;) {
      DWORD avail = 0; if (!WinHttpQueryDataAvailable(req, &avail) || avail == 0) break;
      std::string buf(avail, 0); DWORD got = 0; if (!WinHttpReadData(req, &buf[0], avail, &got) || got == 0) break;
      body.append(buf, 0, got); if (body.size() > (4u << 20)) break;
    }
    if (code == 200 && !body.empty()) ok = true;
    else if (code == 429) why = "The weather service is busy (too many requests)";
    else if (code == 400 && !body.empty()) ok = true;   // an error reply with a reason: let the parser report it
    else why = "The weather service did not answer (HTTP " + std::to_string(code) + ")";
  } else why = "No connection";
  if (req) WinHttpCloseHandle(req); if (con) WinHttpCloseHandle(con); WinHttpCloseHandle(ses);
  return ok;
}
#else
static void lock() {} static void unlock() {}
static bool httpGet(const char* host, const std::string&, std::string& body, std::string& why) {
  const char* f = std::getenv(std::string(host) == HOST_FC ? "LFX_WX_FILE" : "LFX_WX_MARINE");
  body = f ? readAll(f) : std::string();
  if (body.empty()) { why = "No connection"; return false; }
  return true;
}
#endif

static void runJob(double lat, double lon, bool force) {
  std::string fcF = cacheFile("fc", lat, lon), maF = cacheFile("marine", lat, lon);
  std::string fc, ma, why, err; Env::Timeline tl; bool ok = false, cached = false; double age = fileAgeSec(fcF);
#ifndef _WIN32
  age = 1e18;   // headless builds: no cache, the files named by LFX_WX_FILE / LFX_WX_MARINE stand in for the network
#endif
  if (!force && age < 3600) { fc = readAll(fcF); ma = readAll(maF); ok = parse(fc, ma, tl, err); cached = ok; }
  if (!ok) {
    if (httpGet(HOST_FC, fcPath(lat, lon), fc, why)) {
      std::string w2; if (!httpGet(HOST_MAR, marPath(lat, lon), ma, w2)) ma.clear();
      ok = parse(fc, ma, tl, err);
#ifdef _WIN32
      if (ok) { writeAll(fcF, fc); writeAll(maF, ma); }
#endif
      if (ok) age = 0; else why = err;
    }
    if (!ok && age < 6 * 86400) {   // offline: an older download still covers some of the week
      fc = readAll(fcF); ma = readAll(maF); std::string e2;
      if (parse(fc, ma, tl, e2)) { ok = true; cached = true; }
    }
  }
  if (ok) { tl.cached = cached && age >= 3600; tl.fetched = age < 90 ? "just now" : ageText(age); }
  lock();
  if (J.lat == lat && J.lon == lon) { J.tl = tl; J.err = ok ? "" : (why.empty() ? "No connection" : why); J.st = ok ? State::Ready : State::Failed; }
  unlock();
}
#ifdef _WIN32
struct Arg { double lat, lon; bool force; };
static DWORD WINAPI threadMain(LPVOID p) { Arg* a = (Arg*)p; runJob(a->lat, a->lon, a->force); delete a; return 0; }
#endif
void request(double lat, double lon, bool force) {
  lat = std::round(lat * 100) / 100; lon = std::round(lon * 100) / 100;
  lock();
  bool same = J.lat == lat && J.lon == lon;
  if (same && (J.st == State::Loading || (J.st == State::Ready && !force))) { unlock(); return; }
  J.lat = lat; J.lon = lon; J.st = State::Loading; J.err.clear();
  unlock();
#ifdef _WIN32
  if (worker) { if (WaitForSingleObject(worker, 0) == WAIT_OBJECT_0) { CloseHandle(worker); worker = nullptr; } else { CloseHandle(worker); worker = nullptr; } }   // an old fetch finishes on its own and is ignored (venue changed)
  worker = CreateThread(nullptr, 0, threadMain, new Arg{lat, lon, force}, 0, nullptr);
  if (!worker) { lock(); J.st = State::Failed; J.err = "No connection"; unlock(); }
#else
  runJob(lat, lon, force);
#endif
}
State state() { lock(); State s = J.st; unlock(); return s; }
std::string error() { lock(); std::string e = J.err; unlock(); return e; }
bool result(Env::Timeline& out) { lock(); bool ok = J.st == State::Ready; if (ok) out = J.tl; unlock(); return ok; }
bool matches(double lat, double lon) { lat = std::round(lat * 100) / 100; lon = std::round(lon * 100) / 100; lock(); bool m = J.lat == lat && J.lon == lon; unlock(); return m; }
}  // namespace Live
}  // namespace lfx

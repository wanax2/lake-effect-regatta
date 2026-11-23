// Live weather: fetches the hourly forecast for a venue from Open-Meteo (https://open-meteo.com, CC BY 4.0) and turns
// it into an Env::Timeline the race can run on. Only the venue's coordinates (rounded to 0.01 deg) are sent.
// Windows: WinHTTP on a worker thread. Other platforms (headless tests): reads the files named by LFX_WX_FILE and
// (optional) LFX_WX_MARINE instead of the network.
#pragma once
#include "env.h"
#include <string>

namespace lfx {
namespace Live {
enum class State { Idle, Loading, Ready, Failed };
std::string forecastUrl(double lat, double lon);   // api.open-meteo.com/v1/forecast?...
std::string marineUrl(double lat, double lon);     // marine-api.open-meteo.com/v1/marine?...
// Parse the two JSON replies (marine may be empty or an error reply) into a timeline. false + err on failure.
bool parse(const std::string& forecastJson, const std::string& marineJson, Env::Timeline& out, std::string& err);
// Start (or reuse) a fetch for this venue. A reply cached less than an hour ago is used without touching the network;
// if the network fails an older cached reply is used and marked cached. Never blocks on Windows.
void request(double lat, double lon, bool force = false);
State state();
std::string error();                               // why it failed, in plain words
bool result(Env::Timeline& out);                   // the timeline of the last finished request (true when Ready)
bool matches(double lat, double lon);              // is the current request/result for this venue?
// venue-local calendar date `dayOffset` days from today (0 today, 1 tomorrow, -1 yesterday): "YYYY-MM-DD"
std::string localDate(double utcOffsetSec, int dayOffset);
int localHourNow(double utcOffsetSec);
const char* codeText(int wmoCode);                 // "Clear", "Rain", "Thunderstorm"...
}  // namespace Live
}  // namespace lfx

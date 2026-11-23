// Surveyed depths: NOAA NCEI Great Lakes grids, NOAA ENC-derived tiles, NYSDEC Seneca multibeam
#pragma once
#include "common.h"

namespace lfx {

struct NavAid { std::string type, name; V2 p; int colour = 0, cat = 0, shape = 0; };
struct Hazard { std::string type; V2 p; double depth = -1; };
struct Sounding { V2 p; double depth; };

namespace Depth {
constexpr int NODATA = -32768;
bool load(const std::string& dir);  // dir containing depth_index.json
bool ready();
// Human-readable name of a depth source code (0 estimated, 1 NOAA chart, 2 NOAA NCEI, 3 modelled from published depths, 4+ inland surveys).
std::string sourceName(int src);
// Best surveyed elevation in metres (negative = water depth). Returns false if no survey covers the point.
// src: 1 = NOAA ENC/NYSDEC tile, 2 = NOAA NCEI grid. landHeightKnown false => land with unknown height.
bool surveyed(double x, double z, const std::string& lakeName, double& h, bool& land, bool& landHeightKnown, int& src);
// Charted land/water on the NOAA ENC raster (nearest cell): 1 land, 0 water, -1 no chart here.
int encCell(double x, double z);
double encRes();
// Thin charted land (breakwater, pier, jetty, seawall spit): a land cell with water within ~2 cells on two opposite sides.
bool thinLand(double x, double z);
extern std::vector<NavAid> aids;
extern std::vector<Hazard> hazards;
extern std::vector<Sounding> soundings;
}  // namespace Depth
}  // namespace lfx

// Geography: lake polygons, shoreline distance field, depth, terrain heights
#pragma once
#include "common.h"

namespace lfx {

struct Lake {
  std::string name;
  double maxDepth, depthL, bank, rise, riseDist;
  std::vector<std::vector<V2>> rings;  // exterior then holes (x east, z south, metres)
};
struct Port {
  std::string name, lake, place;
  double x, z, lx, lz, out;  // real position, launch point, heading to open water (rad), in the active region's projection
  double lat = 0, lon = 0, llat = 0, llon = 0;  // the same in degrees (valid in every region)
  bool world = false;        // true: lives in the whole-world data (data/world), false: the detailed Great Lakes region
  std::string desc;          // venue description for the menu (world ports)
};
struct SignedDist { double sd; int lake; };
struct Elev { double h; double sd; int lake; int src; bool structure = false; };  // structure: a breakwater, pier or wall (charted land the coastline doesn't have)  // src: 0 model, 1 NOAA ENC, 2 NOAA NCEI
struct DepthInfo { double depth; double sd; int lake; int src; };

namespace Geo {
bool load(const std::string& worldJsonPath);
extern std::vector<Lake> lakes;
extern std::vector<Port> ports;
extern double lat0, lon0, kx, kz;
SignedDist signedDist(double x, double z);
double coarseSD(double x, double z);
Elev elevation(double x, double z);
DepthInfo depthAt(double x, double z);
double coarseElevation(double x, double z);
double fetch(double x, double z, double dx, double dz, double maxD = 150000);
int lakeAt(double x, double z);
double landHeight(double d, int lake, double x, double z);
double depthFrom(double sd, int lake);
double fbm(double x, double z);
double vnoise(double x, double z);
V2 toXZ(double lat, double lon);
void toLL(double x, double z, double& lat, double& lon);
V2 findWater(double x, double z, double minDepth, double maxR = 3000);
struct Grid { int NX, NZ; double X0, Z0, CELL; const int16_t* SDF; const uint8_t* LAKE; };
Grid grid();
const char* srcName(int src);
// ---- regions ----
// The detailed Great Lakes / Finger Lakes data (world.json + survey depths) is one region with its own projection.
// Anywhere else a region is built on demand from the whole-world pack (data/world: GSHHG shorelines, land/sea mask,
// Natural Earth bathymetry) with an azimuthal-equidistant projection centred on the venue or race.
// regionFor() switches to the region that covers a port (and optional race waypoints); returns true if it changed.
bool regionFor(int port, const std::vector<std::pair<double, double>>* pts = nullptr, const std::string& waterName = "");
bool regionForLL(double lat, double lon, double radiusM, const std::string& waterName = "");
// Harbour structures from OpenStreetMap (data/harbours.json): breakwaters, piers, groynes, quays/seawalls and marinas.
struct Harbour { std::string type, name; double width = 0; bool area = false; std::vector<std::pair<double, double>> ll; };   // ll: lat/lon polyline (marina: polygon)
extern std::vector<Harbour> harbours;
// Is (x,z) on a solid harbour structure (breakwater, groyne, quay, seawall, pier deck)? hw = its half-width.
bool structureAt(double x, double z, double* topH = nullptr);
const std::vector<V2>& harbourXZ(size_t i);   // the structure's polyline in the current map projection
int regionVersion();        // bumps on every switch (renderer / chart caches key on it)
bool worldRegion();         // true while a whole-world region is active
bool inRegion(double x, double z);
bool worldLoaded();
}  // namespace Geo
}  // namespace lfx

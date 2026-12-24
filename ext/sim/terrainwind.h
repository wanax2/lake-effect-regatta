// Terrain- and obstacle-aware surface wind over the water.
//
// For each 2.4 km tile of the active region and each 10-degree wind sector a small grid (80 m cells) is built on
// demand from the terrain (Copernicus GLO-30 surface model where we have it: ground + trees + buildings; the modelled
// shore profile elsewhere) and the land/water geometry. Per cell it stores the ingredients of the local wind:
//   * the over-water fetch since the last land upwind and that land's roughness (internal boundary layer recovery),
//   * the shelter (lee-wake deficit) behind upwind hills, bluffs, tree lines and towns,
//   * deflection by blocking terrain to either side (flow bending round points and through gaps),
//   * the slow-down in front of a high windward shore,
// plus, independent of direction, the axis and depth of any valley the water lies in (channelling, cross-valley
// shelter). Env::windAt combines them with the gradient wind, the lake breeze and the atmospheric stability.
#pragma once
#include "common.h"

namespace lfx {
namespace TW {
struct Mod {
  double spd = 1;      // speed factor relative to the undisturbed (open-water) wind
  double ddir = 0;     // deg added to the direction the wind blows from (+ = veered, clockwise)
  double gust = 1;     // multiplier for the puff/lull amplitude (offshore and lee winds are gustier)
  double shift = 1;    // multiplier for the shift amplitude
  double fetch = 1e9;  // m of open water upwind (1e9 = more than 15 km)
  double shelter = 0;  // 0..1 lee-wake deficit
  double channel = 0;  // 0..1 valley channelling strength here
};
// fromDeg: direction the (gradient + breeze) wind blows from; stability -1 (unstable) .. +1 (stable)
Mod at(double x, double z, double fromDeg, double stability);
void reset();                           // forget cached tiles (called automatically when the Geo region changes)
// terrain surface (ground + trees + buildings) above the local water level, m; dem: true if from the surveyed DEM
double surfaceAt(double x, double z, bool* dem = nullptr);
double roughnessAt(double x, double z);  // aerodynamic roughness length z0 (m); 0.0002 on water
bool hasDEM(double x, double z);
// bare ground above the nearest water, m, from the DEM (tree canopy taken off); false where there is no DEM.
// Safe to call from the terrain builder's thread.
// cover (optional): 1 well inside the DEM, falling to 0 at the edge of what it covers.
bool ground(double x, double z, double& h, double* cover = nullptr);
int cachedTiles();
std::string explain(double x, double z, double fromDeg);   // debug: the ingredients at a point
}  // namespace TW
}  // namespace lfx

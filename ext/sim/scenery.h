// Venue scenery from OpenStreetMap (data/scenery/*): real building footprints with heights, land use, roads and bridges
// around each venue. The terrain builder asks it for land use and occupied ground; the renderer draws its mesh.
// Data (c) OpenStreetMap contributors, ODbL 1.0. Fetched and reduced by tools/osm_scenery.py + tools/build_scenery.py.
#pragma once
#include "meshgen.h"
#include "geo.h"

namespace lfx {
namespace Scenery {

enum Land { L_NONE = 0, L_FOREST = 1, L_PARK = 2, L_RESIDENTIAL = 3, L_INDUSTRIAL = 4, L_BEACH = 5, L_WETLAND = 6, L_FARM = 7, L_GOLF = 8, L_SCRUB = 9, L_ROCK = 10 };

bool load(int portIdx);        // load the scenery for this venue (no-op if it is the one loaded); false: none for it
bool available(int portIdx);   // scenery data exists for this venue
void clear();
bool loaded();
int version();                 // bumps whenever the loaded venue changes (terrain chunks key on it)
bool covers(double x, double z);     // inside the mapped area
int landuse(double x, double z);     // Land class at a world point (L_NONE outside or unmapped)
bool occupied(double x, double z);   // a building or road stands here (no trees)
bool hasBuildings();           // enough mapped buildings that generated cottages should be left out
bool hasTowers();              // real tall buildings are mapped: leave the generic skyline out

struct Stats { int boxes = 0, polys = 0, roads = 0, bridges = 0, drawnBuildings = 0; bool clubhouseFromMap = false; double ms = 0; };
// Geometry in world coordinates minus origin() (keeps float precision). quality 0..2 caps the building count.
void build(Geom& g, int quality, Stats* st = nullptr, Geom* roadsOut = nullptr);   // roadsOut: roads and bridges separately
V2 origin();

// For the map under the tactics view: draw the venue's roads, bridges and buildings into an RGBA picture whose pixel
// (i, j) is centred on world point (x0 + (i + 0.5) * step, z0 + (j + 0.5) * step). Alpha is set to 0 where it draws
// (the picture's "this is land, not water" mark). Nothing is drawn where a pixel is too coarse to show it.
void drawMap(unsigned char* rgba, int res, double x0, double z0, double step);
struct Label { std::string name; V2 p; };
std::vector<Label> names();    // named places in the loaded scenery (clubs, lighthouses)

}  // namespace Scenery
}  // namespace lfx

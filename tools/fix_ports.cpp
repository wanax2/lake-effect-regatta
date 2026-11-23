// Re-site Great Lakes / NY-lake clubs: put the club on the shore at its real (OpenStreetMap) position and the launch
// point 80-900 m off it in >= 3 m of water along the outward shore normal. Prints a JSON patch for data/world.json.
// usage: fix_ports "Name|lat|lon" ...   (lat/lon 0 = keep the current club position, just re-snap)
#include "../src/geo.h"
#include "../src/depth.h"
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
using namespace lfx;
static bool isLand(double x, double z) { Elev e = Geo::elevation(x, z); return e.h > 0 || Geo::depthAt(x, z).depth < 0; }
int main(int argc, char** argv) {
  Geo::load(dataPath("world.json")); Depth::load(dataPath("depth"));
  printf("{\n"); bool first = true;
  for (int a = 1; a < argc; a++) {
    std::string s = argv[a]; size_t p1 = s.find('|'), p2 = s.find('|', p1 + 1);
    std::string name = s.substr(0, p1); double la = atof(s.substr(p1 + 1, p2 - p1 - 1).c_str()), lo = atof(s.substr(p2 + 1).c_str());
    const Port* P = nullptr; for (auto& q : Geo::ports) if (q.name == name) P = &q;
    if (!P) { fprintf(stderr, "no port %s\n", name.c_str()); continue; }
    V2 c = la != 0 ? Geo::toXZ(la, lo) : V2{P->x, P->z};
    // the waterline nearest the club, and the outward direction (from the land side to the water side)
    auto nearest = [&](V2 from, bool wantLand, V2& hit) { for (double r = 3; r <= 4000; r += 3) for (int k = 0; k < 96; k++) { double an = k * PI / 48; V2 q{from.x + std::cos(an) * r, from.z + std::sin(an) * r}; if (isLand(q.x, q.z) == wantLand) { hit = q; return true; } } return false; };
    bool onLand = isLand(c.x, c.z); V2 hit = c; nearest(c, !onLand, hit);
    V2 n = onLand ? hit - c : c - hit; if (len(n) < 1e-6) n = {1, 0};
    n = n * (1.0 / len(n));
    // refine the normal with the local shape of the shore
    V2 edge = onLand ? hit : c; V2 land = onLand ? c : hit; if (!onLand) { for (double d = 0; d < 3000; d += 2) { V2 q = hit + n * d; if (!isLand(q.x, q.z)) { edge = q; break; } } }
    { V2 m{0, 0}; for (int k = 0; k < 36; k++) { double an = k * PI / 18; V2 u{std::cos(an), std::sin(an)}; double w = 0; for (double d : {60.0, 150.0, 300.0}) w += isLand(edge.x + u.x * d, edge.z + u.z * d) ? 0 : 1; m = m + u * w; } if (len(m) > 1e-6 && dot(m, n) > 0) n = (n + m * (1.0 / len(m))) * 0.5, n = n * (1.0 / len(n)); }
    (void)land;
    V2 L = edge + n * 120.0; double best = -1;
    for (double d = 60; d <= 2500; d += 10) {   // first point >= 3 m deep with 60 m clear around it
      V2 q = edge + n * d; double dep = Geo::depthAt(q.x, q.z).depth; if (dep < 3) continue;
      bool ok = true; for (int k = 0; k < 8 && ok; k++) { double an = k * PI / 4; if (Geo::depthAt(q.x + std::cos(an) * 60, q.z + std::sin(an) * 60).depth < 1.5) ok = false; }
      if (ok) { L = q; best = d; break; }
    }
    double out = std::atan2(n.x, -n.z);
    V2 club = edge - n * 25.0;   // the clubhouse just ashore
    double cla, clo, lla, llo; Geo::toLL(club.x, club.z, cla, clo); Geo::toLL(L.x, L.z, lla, llo);
    fprintf(stderr, "%-34s club %.5f,%.5f launch %.5f,%.5f (%.0f m out, depth %.1f)\n", name.c_str(), cla, clo, lla, llo, best, Geo::depthAt(L.x, L.z).depth);
    printf("%s \"%s\": {\"x\": %.0f, \"z\": %.0f, \"lx\": %.0f, \"lz\": %.0f, \"out\": %.3f}\n", first ? "" : ",", name.c_str(), club.x, club.z, L.x, L.z, out); first = false;
  }
  printf("}\n");
}

// Sail-control effects: steady-state speed, VMG and heel with fixed manual settings vs the trim assist.
#include "../tools/vpp_core.h"
using namespace vppcore;
static void row(const char* cls, double tws, double twa, const char* label, std::function<void(Boat&)> f) {
  const BoatSpec& S = boatSpec(cls); Pt p = sailPoint(S, tws, twa, false, 4, 40, f);
  double vmg = p.bsp * std::cos(twa * D2R);
  printf("  %-8s %4.0f kn twa %4.0f  %-34s bsp %5.2f  vmg %5.2f  heel %5.1f  flat %.2f twist %.2f%s\n", cls, tws, twa, label, p.bsp, vmg, p.heel, p.flat, p.twist, p.capsized ? " CAPSIZE" : "");
}
int main() {
  loadBoats(dataPath("boats.json"));
  if (std::getenv("CT_SWEEP")) {   // assist vs full-power sails across the wind range (the assist should never lose)
    for (const char* c : {"ilca7", "j105", "j70", "sunfish", "melges24"}) for (double tws : {12.0, 16.0, 20.0, 25.0}) {
      const BoatSpec& S = boatSpec(c); double twa = S.isDinghy() ? 45 : 42;
      Pt a = sailPoint(S, tws, twa, false, 4, 40, nullptr), m = sailPoint(S, tws, twa, false, 4, 40, [](Boat& b) { b.manualControls = true; b.vang = 0; b.cunningham = 0; b.outhaul = 0; b.traveller = 0; b.backstay = 0; b.jibLead = .5; b.barber = 0; });
      printf("  %-8s %2.0f kn: assist %5.2f (heel %4.1f flat %.2f twist %.2f)  slack %5.2f (heel %4.1f)  %+.1f%%\n", c, tws, a.bsp, a.heel, a.flat, a.twist, m.bsp, m.heel, (a.bsp / m.bsp - 1) * 100);
    }
    return 0;
  }
  auto man = [](double vang, double cun, double out, double trav, double bs, double lead, double barb) {
    return [=](Boat& b) { b.manualControls = true; b.vang = vang; b.cunningham = cun; b.outhaul = out; b.traveller = trav; b.backstay = bs; b.jibLead = lead; b.barber = barb; };
  };
  for (double tws : {8.0, 16.0}) {
    printf("ILCA 7, %.0f kn upwind\n", tws);
    row("ilca7", tws, 45, "assist", nullptr);
    row("ilca7", tws, 45, "all slack (vang 0, cun 0, out 0)", man(0, 0, 0, 0, 0, .5, 0));
    row("ilca7", tws, 45, "vang hard only", man(1, 0, .5, 0, 0, .5, 0));
    row("ilca7", tws, 45, "vang+cun+outhaul hard", man(1, 1, 1, 0, 0, .5, 0));
  }
  printf("ILCA 7, 12 kn reach (100)\n");
  row("ilca7", 12, 100, "assist", nullptr);
  row("ilca7", 12, 100, "upwind settings left on", man(1, 1, 1, 0, 0, .5, 0));
  row("ilca7", 12, 100, "vang eased, outhaul eased", man(0.35, 0, 0.3, 0, 0, .5, 0));
  for (double tws : {8.0, 18.0}) {
    printf("J/105, %.0f kn upwind\n", tws);
    row("j105", tws, 42, "assist", nullptr);
    row("j105", tws, 42, "backstay off, trav centre", man(.7, 0, .5, 0, 0, .5, .4));
    row("j105", tws, 42, "backstay hard", man(.7, .3, .8, 0, 1, .6, .4));
    row("j105", tws, 42, "traveller up (+1)", man(.7, 0, .5, 1, .2, .5, .4));
    row("j105", tws, 42, "traveller down (-1)", man(.7, 0, .5, -1, .2, .5, .4));
    row("j105", tws, 42, "jib lead aft, no inhaul", man(.7, 0, .5, 0, .2, 1, 0));
    row("j105", tws, 42, "jib inhauled hard", man(.7, 0, .5, 0, .2, .5, 1));
  }
}

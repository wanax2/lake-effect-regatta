// GDExtension entry point, the shared session, and LfxSim: a handle on one running simulation (the race the game runs,
// or the menu backdrop), giving the scene what it needs every frame (origin, waves, gusts, environment, boat state).
#include "lfx_common.h"
#include <godot_cpp/godot.hpp>
#include <godot_cpp/core/defs.hpp>

#include "sim/env.h"
#include "sim/geo.h"
#include "sim/depth.h"
#include <chrono>
#include <map>
#include <cstdio>

namespace lfxg {
using namespace lfx;

static Session g_session;
Session& session() { return g_session; }
void bindSession(const std::shared_ptr<Sim>& s, double ox, double oz) { g_session.sim = s; g_session.ox = ox; g_session.oz = oz; g_session.gen++; }
void unbindSession(const Sim* s) { if (g_session.sim.get() == s) { g_session.sim.reset(); g_session.gen++; } }

Transform3D xf(const Mat4& m) {
  return Transform3D(Basis(Vector3(m.m[0], m.m[1], m.m[2]), Vector3(m.m[4], m.m[5], m.m[6]), Vector3(m.m[8], m.m[9], m.m[10])), Vector3(m.m[12], m.m[13], m.m[14]));   // (as the alpha builds had it)
}
double nowMs() { return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now().time_since_epoch()).count(); }
std::string fmt(const char* f, double v) { char b[96]; std::snprintf(b, 96, f, v); return b; }

Dictionary geomDict(const Geom& g, const std::vector<float>* uvk, float alpha) {
  PackedVector3Array v, n; PackedColorArray c; PackedInt32Array idx; PackedVector2Array uv;
  size_t nv = g.v.size() / 9; v.resize(nv); n.resize(nv); c.resize(nv); idx.resize(g.i.size()); if (uvk) uv.resize(nv);
  Vector3* vp = v.ptrw(); Vector3* np = n.ptrw(); Color* cp = c.ptrw(); int32_t* ip = idx.ptrw(); Vector2* up = uvk ? uv.ptrw() : nullptr;
  Vector3 lo(1e9f, 1e9f, 1e9f), hi(-1e9f, -1e9f, -1e9f);
  for (size_t k = 0; k < nv; k++) {
    const float* p = &g.v[k * 9]; vp[k] = Vector3(p[0], p[1], p[2]); np[k] = Vector3(p[3], p[4], p[5]);
    float a = alpha; if (uvk && k * 3 + 2 < uvk->size()) { up[k] = Vector2((*uvk)[k * 3], (*uvk)[k * 3 + 1]); a = (*uvk)[k * 3 + 2]; }
    cp[k] = Color(p[6], p[7], p[8], a);
    lo.x = std::min(lo.x, p[0]); lo.y = std::min(lo.y, p[1]); lo.z = std::min(lo.z, p[2]); hi.x = std::max(hi.x, p[0]); hi.y = std::max(hi.y, p[1]); hi.z = std::max(hi.z, p[2]);
  }
  // the game's triangles are counter-clockwise seen from outside (OpenGL); Godot's front faces are clockwise
  for (size_t k = 0; k + 2 < g.i.size(); k += 3) { ip[k] = (int32_t)g.i[k]; ip[k + 1] = (int32_t)g.i[k + 2]; ip[k + 2] = (int32_t)g.i[k + 1]; }
  Dictionary d; d["v"] = v; d["n"] = n; d["c"] = c; d["i"] = idx; if (uvk) d["uv"] = uv;
  if (nv) { d["lo"] = lo; d["hi"] = hi; }
  return d;
}

Array tiledArrays(const Geom& g, double tile) {
  Array out; size_t nt = g.i.size() / 3; if (!nt) return out;
  std::map<long long, Geom> tiles; std::map<long long, std::vector<int>> remap;
  for (size_t t = 0; t < nt; t++) {
    uint32_t a = g.i[t * 3], b = g.i[t * 3 + 1], c = g.i[t * 3 + 2];
    double cx = (g.v[a * 9] + g.v[b * 9] + g.v[c * 9]) / 3, cz = (g.v[a * 9 + 2] + g.v[b * 9 + 2] + g.v[c * 9 + 2]) / 3;
    long long key = (long long)std::floor(cx / tile) * 1000003LL + (long long)std::floor(cz / tile);
    Geom& T = tiles[key]; std::vector<int>& M = remap[key]; if (M.empty()) M.assign(g.v.size() / 9, -1);
    uint32_t q[3] = {a, b, c};
    for (int k = 0; k < 3; k++) {
      if (M[q[k]] < 0) { M[q[k]] = (int)(T.v.size() / 9); T.v.insert(T.v.end(), g.v.begin() + q[k] * 9, g.v.begin() + q[k] * 9 + 9); }
      T.i.push_back((uint32_t)M[q[k]]);
    }
  }
  for (auto& kv : tiles) out.push_back(geomDict(kv.second));
  return out;
}

// ------------------------------------------------------------------------------------------------------------------
class LfxSim : public RefCounted {
  GDCLASS(LfxSim, RefCounted)
  std::shared_ptr<Sim> sim; double ox = 0, oz = 0;
  bool aTrim = true, aHike = true, aHelm = true, aPilot = true;

 protected:
  static void _bind_methods() {
    ClassDB::bind_method(D_METHOD("load_data", "data_dir"), &LfxSim::load_data);
    ClassDB::bind_method(D_METHOD("ports"), &LfxSim::ports);
    ClassDB::bind_method(D_METHOD("boat_classes"), &LfxSim::boat_classes);
    ClassDB::bind_method(D_METHOD("start", "cfg"), &LfxSim::start);
    ClassDB::bind_method(D_METHOD("origin"), &LfxSim::origin);
    ClassDB::bind_method(D_METHOD("origin_x"), &LfxSim::origin_x);
    ClassDB::bind_method(D_METHOD("origin_z"), &LfxSim::origin_z);
    ClassDB::bind_method(D_METHOD("time"), &LfxSim::time);
    ClassDB::bind_method(D_METHOD("step", "dt"), &LfxSim::step);
    ClassDB::bind_method(D_METHOD("set_assists", "auto_trim", "auto_hike", "auto_helm", "autopilot"), &LfxSim::set_assists);
    ClassDB::bind_method(D_METHOD("boat_count"), &LfxSim::boat_count);
    ClassDB::bind_method(D_METHOD("boat_state", "i"), &LfxSim::boat_state);
    ClassDB::bind_method(D_METHOD("waves", "cam_pos"), &LfxSim::waves);
    ClassDB::bind_method(D_METHOD("wave_height", "pos"), &LfxSim::wave_height);
    ClassDB::bind_method(D_METHOD("gust_grid", "cx", "cz", "size", "n"), &LfxSim::gust_grid);
    ClassDB::bind_method(D_METHOD("gust_rows", "cx", "cz", "size", "n", "row0", "rows"), &LfxSim::gust_rows);
    ClassDB::bind_method(D_METHOD("env"), &LfxSim::env);
  }

 public:
  ~LfxSim() { if (sim) unbindSession(sim.get()); }
  // Take over a sim made by LfxGame (race or backdrop) and make it the scene's session.
  void adopt(const std::shared_ptr<Sim>& s) {
    sim = s; ox = s->player->x; oz = s->player->z; bindSession(sim, ox, oz);
  }
  std::shared_ptr<Sim> shared() const { return sim; }

  // ---- stand-alone use (tests) ----
  bool load_data(const String& dir) {
    std::string d = U8(dir); if (!d.empty() && d.back() != '/') d += "/";
#ifdef _WIN32
    _putenv_s("LFX_DATA", d.c_str());
#else
    setenv("LFX_DATA", d.c_str(), 1);
#endif
    try {
      if (!Geo::load(dataPath("world.json"))) return false;
      Depth::load(dataPath("depth")); Env::init(); Env::loadClimate(dataPath("climate.json")); loadPolars(dataPath("polars.json")); loadBoats(dataPath("boats.json"));
    } catch (...) { return false; }
    return true;
  }
  Array ports() { Array a; for (auto& p : Geo::ports) { Dictionary d; d["name"] = S8(p.name); d["lake"] = S8(p.lake); a.push_back(d); } return a; }
  Array boat_classes() { Array a; for (auto& id : boatIds()) { Dictionary d; d["id"] = S8(id); d["name"] = S8(boatSpec(id).name); a.push_back(d); } return a; }
  bool start(const Dictionary& c) {
    SimConfig cfg;
    if (c.has("port")) {
      Variant p = c["port"];
      if (p.get_type() == Variant::STRING) { std::string n = U8(p); for (size_t i = 0; i < Geo::ports.size(); i++) if (Geo::ports[i].name.find(n) != std::string::npos) { cfg.port = (int)i; break; } }
      else cfg.port = (int)p;
    }
    if (c.has("boat")) cfg.boat = U8(c["boat"]);
    if (c.has("mode")) cfg.mode = U8(c["mode"]);
    if (c.has("fleet")) cfg.fleet = (int)c["fleet"];
    if (c.has("tws")) cfg.tws = (double)c["tws"];
    if (c.has("twd")) cfg.twd = (double)c["twd"];
    if (c.has("tod")) cfg.tod = (double)c["tod"];
    if (c.has("laps")) cfg.laps = (int)c["laps"];
    if (c.has("skill")) cfg.skill = (double)c["skill"];
    if (c.has("shift")) cfg.shiftiness = (double)c["shift"];
    try {
      Geo::regionFor(cfg.port, nullptr, std::string());
      if (sim) unbindSession(sim.get());
      std::shared_ptr<Sim> s = std::make_shared<Sim>(cfg);
      for (auto& b : s->boats) if (!b->ai) b->ai = new AIController(b.get(), s.get(), b->isPlayer ? 1.0 : cfg.skill);
      adopt(s);
    } catch (...) { return false; }
    return true;
  }

  // ---- per-frame ----
  Vector2 origin() const { return Vector2((float)ox, (float)oz); }
  double origin_x() const { return ox; }
  double origin_z() const { return oz; }
  double time() const { return sim ? sim->t : 0.0; }
  void set_assists(bool trim, bool hike, bool helm, bool pilot) { aTrim = trim; aHike = hike; aHelm = helm; aPilot = pilot; }
  // Advance a session this handle owns (the backdrop, tests): every boat sails itself. The race is stepped by LfxGame.
  void step(double dt) {
    if (!sim) return;
    double acc = dt; int n = 0;
    while (acc > 1e-6 && n < 120) {
      double h = std::min(acc, 1.0 / 30); acc -= h; n++;
      sim->step(h, [this](Boat& b, double d) {
        if (aPilot && b.ai) { b.ai->update(d); return; }
        if (aTrim) b.autoTrim(d, b.heelTarget());
        if (aHike) b.autoHike(d, b.heelTarget(), 0.03);
        b.autoBoard(d);
      });
      for (auto& b : sim->boats) if (b->capsized && b->capsizeT > 4) b->righting();
      sim->events.clear();
      if (sim->messages.size() > 50) sim->messages.erase(sim->messages.begin(), sim->messages.end() - 20);
    }
  }
  int boat_count() const { return sim ? (int)sim->boats.size() : 0; }
  Dictionary boat_state(int i) const {
    Dictionary d; if (!sim || i < 0 || i >= (int)sim->boats.size()) return d;
    const Boat& b = *sim->boats[i];
    d["pos"] = Vector3((float)(b.x - ox), 0.0f, (float)(b.z - oz)); d["psi"] = b.psi; d["phi"] = b.phi; d["speed"] = b.u;
    d["capsized"] = b.capsized; d["player"] = b.isPlayer;
    return d;
  }
  // Wave components for the water shader, phases relative to the camera: h(p) = sum a sin(k dir.p + ph), p = scene pos - cam
  Dictionary waves(const Vector3& cam) const {
    Dictionary d; PackedVector2Array dir; PackedFloat32Array k, a, ph, w;
    double t = sim ? sim->t : 0, cx = cam.x + ox, cz = cam.z + oz;
    for (auto& c : Env::comps) {
      dir.push_back(Vector2((float)c.dx, (float)c.dz)); k.push_back((float)c.k); a.push_back((float)c.A); w.push_back((float)c.w);
      double p = c.k * (c.dx * cx + c.dz * cz) - c.w * t + c.ph;
      ph.push_back((float)std::fmod(p, 2 * PI));
    }
    d["n"] = (int)Env::comps.size(); d["dir"] = dir; d["k"] = k; d["a"] = a; d["ph"] = ph; d["w"] = w; d["hs"] = Env::waveHs;
    return d;
  }
  double wave_height(const Vector3& p) const { return Env::waveHeight(p.x + ox, p.z + oz, sim ? sim->t : 0); }
  // Local mean wind relative to the gradient wind on an n x n grid (scene coordinates), for the water's gust shading.
  PackedFloat32Array gust_grid(double cx, double cz, double size, int n) const {
    PackedFloat32Array out; if (!sim || n <= 0) return out; out.resize((int64_t)n * n);
    double t = sim->t, cell = size / n, base = std::max(0.5, Env::S.tws);
    float* o = out.ptrw();
    for (int j = 0; j < n; j++) for (int i = 0; i < n; i++) {
      double x = cx + ox - size / 2 + (i + 0.5) * cell, z = cz + oz - size / 2 + (j + 0.5) * cell;
      DepthInfo dd = Geo::depthAt(x, z);
      o[j * n + i] = dd.depth < 0 ? 1.0f : (float)clampd(Env::windAt(x, z, t).tws / base, 0.2, 2.2);
    }
    return out;
  }
  // Rows row0 .. row0+rows-1 of the same grid, so the water can build it a few rows per frame (no hitch).
  PackedFloat32Array gust_rows(double cx, double cz, double size, int n, int row0, int rows) const {
    PackedFloat32Array out; if (!sim || n <= 0) return out;
    row0 = std::max(0, std::min(n, row0)); rows = std::max(0, std::min(n - row0, rows)); out.resize((int64_t)n * rows);
    double t = sim->t, cell = size / n, base = std::max(0.5, Env::S.tws);
    float* o = out.ptrw();
    for (int j = row0; j < row0 + rows; j++) for (int i = 0; i < n; i++) {
      double x = cx + ox - size / 2 + (i + 0.5) * cell, z = cz + oz - size / 2 + (j + 0.5) * cell;
      DepthInfo dd = Geo::depthAt(x, z);
      o[(j - row0) * n + i] = dd.depth < 0 ? 1.0f : (float)clampd(Env::windAt(x, z, t).tws / base, 0.2, 2.2);
    }
    return out;
  }
  Dictionary env() const {
    Dictionary d; d["hs"] = Env::waveHs; d["lp"] = Env::waveLp; d["wave_dir"] = Env::waveDir;
    d["tws"] = Env::S.tws; d["twd"] = Env::S.twd; d["time"] = sim ? sim->t : 0.0;
    return d;
  }
};

// the game shell hands its sims over through this
Ref<RefCounted> wrapSim(const std::shared_ptr<Sim>& s) {
  Ref<LfxSim> r; r.instantiate(); r->adopt(s); return r;
}

void registerGame();   // lfx_game.cpp
void registerWorld();  // lfx_world.cpp
void registerBoats();  // lfx_boats.cpp

}  // namespace lfxg

using namespace godot;
static void initialize(ModuleInitializationLevel level) {
  if (level != MODULE_INITIALIZATION_LEVEL_SCENE) return;
  GDREGISTER_CLASS(lfxg::LfxSim);
  lfxg::registerGame(); lfxg::registerWorld(); lfxg::registerBoats();
}
static void uninitialize(ModuleInitializationLevel level) {
  if (level != MODULE_INITIALIZATION_LEVEL_SCENE) return;
  lfxg::session().sim.reset();
}
extern "C" GDExtensionBool GDE_EXPORT lfx_library_init(GDExtensionInterfaceGetProcAddress get_proc, GDExtensionClassLibraryPtr lib, GDExtensionInitialization* init) {
  GDExtensionBinding::InitObject o(get_proc, lib, init);
  o.register_initializer(initialize); o.register_terminator(uninitialize);
  o.set_minimum_library_initialization_level(MODULE_INITIALIZATION_LEVEL_SCENE);
  return o.init();
}

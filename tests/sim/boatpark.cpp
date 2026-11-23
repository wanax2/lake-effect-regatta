// Headless renderer (Linux, EGL + Mesa): draws boats and scenes to PNG files so the models and lighting can be checked
// without Windows. Usage: boatpark <scene> <out.ppm> [width height] [classes...]
//   scenes: park (a row of classes, broadside), parkbow (bow quarter), day, sunset, night, fog, closeup
#include "../src/render.h"
#include "../src/geo.h"
#include "../src/depth.h"
#include "../src/env.h"
#include "../src/race.h"
#include <EGL/egl.h>
#include <EGL/eglext.h>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>
using namespace lfx;

static void* eglProc(const char* n) { return (void*)eglGetProcAddress(n); }

static bool makeContext() {
  auto getPlat = (PFNEGLGETPLATFORMDISPLAYEXTPROC)eglGetProcAddress("eglGetPlatformDisplayEXT");
  EGLDisplay d = getPlat ? getPlat(EGL_PLATFORM_SURFACELESS_MESA, EGL_DEFAULT_DISPLAY, nullptr) : eglGetDisplay(EGL_DEFAULT_DISPLAY);
  EGLint maj, min; if (!eglInitialize(d, &maj, &min)) { std::fprintf(stderr, "eglInitialize failed\n"); return false; }
  eglBindAPI(EGL_OPENGL_API);
  EGLint ca[] = {EGL_RENDERABLE_TYPE, EGL_OPENGL_BIT, EGL_NONE}; EGLConfig cfg; EGLint n = 0;
  if (!eglChooseConfig(d, ca, &cfg, 1, &n) || n < 1) cfg = (EGLConfig)0;   // EGL_KHR_no_config_context
  EGLint xa[] = {EGL_CONTEXT_MAJOR_VERSION, 3, EGL_CONTEXT_MINOR_VERSION, 3, EGL_CONTEXT_OPENGL_PROFILE_MASK, EGL_CONTEXT_OPENGL_CORE_PROFILE_BIT, EGL_NONE};
  EGLContext c = eglCreateContext(d, cfg, EGL_NO_CONTEXT, xa); if (c == EGL_NO_CONTEXT) { std::fprintf(stderr, "no GL 3.3 context\n"); return false; }
  if (!eglMakeCurrent(d, EGL_NO_SURFACE, EGL_NO_SURFACE, c)) { std::fprintf(stderr, "eglMakeCurrent failed\n"); return false; }
  lfxgl::hostGetProc = eglProc; return lfxgl::load();
}

int main(int argc, char** argv) {
  std::string scene = argc > 1 ? argv[1] : "park", out = argc > 2 ? argv[2] : "/tmp/M/park.ppm";
  int W = argc > 4 ? std::atoi(argv[3]) : 1600, H = argc > 4 ? std::atoi(argv[4]) : 900;
  std::vector<std::string> classes;
  for (int i = 5; i < argc; i++) classes.push_back(argv[i]);
  if (classes.empty()) classes = {"ilca7", "sunfish", "optimist", "lightning", "j24", "j70", "j105", "tp52", "class40", "hobie16"};
  Geo::load(dataPath("world.json")); Depth::load(dataPath("depth")); Env::init(); loadPolars(dataPath("polars.json")); loadBoats(dataPath("boats.json"));
  if (!makeContext()) return 1;
  std::printf("GL %s\n", (const char*)glGetString(GL_VERSION));
  // framebuffer
  GLuint fbo, col, dep; glGenFramebuffers(1, &fbo); glBindFramebuffer(GL_FRAMEBUFFER, fbo);
  glGenRenderbuffers(1, &col); glBindRenderbuffer(GL_RENDERBUFFER, col); glRenderbufferStorage(GL_RENDERBUFFER, GL_RGBA8, W, H); glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_RENDERBUFFER, col);
  glGenRenderbuffers(1, &dep); glBindRenderbuffer(GL_RENDERBUFFER, dep); glRenderbufferStorage(GL_RENDERBUFFER, GL_DEPTH24_STENCIL8, W, H); glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_STENCIL_ATTACHMENT, GL_RENDERBUFFER, dep);
  if (glCheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE) { std::fprintf(stderr, "fbo incomplete\n"); return 1; }
  World world; world.defaultFbo = fbo; if (std::getenv("LFX_Q")) world.quality = std::atoi(std::getenv("LFX_Q")); if (!world.init()) return 1;

  const char* pn = std::getenv("LFX_PORT") ? std::getenv("LFX_PORT") : "Ithaca";
  int port = 11; for (size_t i = 0; i < Geo::ports.size(); i++) if (Geo::ports[i].name.find(pn) != std::string::npos) { port = (int)i; break; }
  SimConfig cfg; cfg.port = port; cfg.boat = classes[0]; cfg.mode = std::getenv("LFX_MODE") ? std::getenv("LFX_MODE") : "free"; cfg.fleet = 0; cfg.tws = scene == "night" || scene == "fog" ? 9 : 13; cfg.twd = 200; cfg.gustiness = std::getenv("LFX_GUST") ? std::atof(std::getenv("LFX_GUST")) : 0.2; cfg.shiftiness = 0; if (std::getenv("LFX_TWS")) cfg.tws = std::atof(std::getenv("LFX_TWS"));
  if (scene == "sunset") cfg.tod = 19.9; else if (scene == "night") cfg.tod = 22.5; else cfg.tod = 14;
  Sim sim(cfg);
  sim.player->ai = new AIController(sim.player, &sim, 1.0);
  for (size_t i = 1; i < classes.size(); i++) {
    auto b = std::make_unique<Boat>(classes[i]); b->id = (int)i; b->name = classes[i];
    char sn[16]; std::snprintf(sn, 16, "USA %d", 100 + (int)i * 37); b->sailNo = sn;
    static const uint32_t HC[] = {0xffffff, 0xc8102e, 0x0b6e4f, 0x2c5aa0, 0xf2f2f2, 0x1b1b1b, 0xe6e1d3, 0x6b2d5c, 0xffffff, 0x3d405b};
    b->hullColor = HC[i % 10];
    sim.boats.push_back(std::move(b));
    sim.boats.back()->ai = new AIController(sim.boats.back().get(), &sim, 1.0);
  }
  sim.player->sailNo = "USA 61";
  // all on the same heading (a close reach on starboard), settle the sails and heel, then line them up
  V2 c0{sim.player->x, sim.player->z};
  if (std::getenv("LFX_AT")) { double la, lo; std::sscanf(std::getenv("LFX_AT"), "%lf,%lf", &la, &lo); c0 = Geo::toXZ(la, lo); }
  else if (scene != "chase") {  // move out into open water, away from docks and moorings
    double best = -1; V2 bp = c0;
    for (int r = 200; r <= 3000; r += 200) for (int k = 0; k < 24; k++) { double a = k * PI / 12; V2 p{c0.x + std::cos(a) * r, c0.z + std::sin(a) * r}; double sd = Geo::depthAt(p.x, p.z).sd; if (sd > best) { best = sd; bp = p; } }
    c0 = bp;
  }
  double twa = std::getenv("LFX_TWA") ? std::atof(std::getenv("LFX_TWA")) : scene == "run" ? 150 : 60, hdg = cfg.twd - twa;
  for (auto& b : sim.boats) { b->psi = hdg * D2R; b->u = 2; b->x = c0.x; b->z = c0.z; if (b->spec->hasKite() && scene == "run") b->kiteUp = true; }
  for (int k = 0; k < 600; k++) {
    sim.step(1.0 / 30, [&](Boat& b, double dt) { b.ai->update(dt); if (std::getenv("LFX_SHEET")) { b.mainSheet = b.jibSheet = std::atof(std::getenv("LFX_SHEET")); } if (std::getenv("LFX_TWIST")) b.twist = std::atof(std::getenv("LFX_TWIST")); if (std::getenv("LFX_VANG")) b.vang = std::atof(std::getenv("LFX_VANG")); });
    for (auto& b : sim.boats) { b->psi = hdg * D2R; b->r = 0; if (b->spec->hasKite() && scene == "run") b->kiteUp = true; }
  }
  // row along the heading, spaced by length, in deep water
  V2 f{std::sin(hdg * D2R), -std::cos(hdg * D2R)}, side{std::cos(hdg * D2R), std::sin(hdg * D2R)};
  double along = 0; std::vector<double> pos;
  for (auto& b : sim.boats) { pos.push_back(along + b->spec->loa / 2); along += b->spec->loa + 5; }
  bool close = scene.rfind("close", 0) == 0 || scene == "profile";
  if (close) { pos[0] = along / 2; }
  for (size_t i = 0; i < sim.boats.size(); i++) { Boat& b = *sim.boats[i]; double a = pos[i] - along / 2; b.x = c0.x + f.x * a; b.z = c0.z + f.z * a; }
  if (sim.course && std::getenv("LFX_MARK")) {   // bring a buoy, the pin and the committee boat alongside for a scale check
    Boat& b0 = *sim.boats[0]; int nb = 0;
    for (auto& mk : sim.course->marks) {
      if (mk.kind == "buoy" && nb++ == 0) { mk.x = b0.x + side.x * 10 + f.x * 4; mk.z = b0.z + side.z * 10 + f.z * 4; }
      else if (mk.kind == "pin") { mk.x = b0.x + side.x * 10 - f.x * 10; mk.z = b0.z + side.z * 10 - f.z * 10; mk.r = 1; }
      else if (mk.kind == "committee") { mk.x = b0.x + side.x * 22 + f.x * 18; mk.z = b0.z + side.z * 22 + f.z * 18; mk.r = 4; }
    }
  }
  world.setLakeColors(Geo::ports[port].lake); world.initTerrain("summer"); world.setupRace(&sim);
  Camera cam; cam.aspect = (float)W / H;
  double tgtY = 4, dist = along * 0.62 + 10;
  // broadside from leeward (port side, sails curve toward us)
  V2 view = side * -1.0; double camH = 3.5;
  if (scene == "parkbow") { view = (f * 0.8 + side * -0.6); view = view * (1.0 / len(view)); }
  if (scene == "closeup" || scene == "closebow" || scene == "closestern" || scene == "profile") { dist = std::max(sim.boats[0]->spec->loa * 1.35, sim.boats[0]->spec->mastHeight * 1.05) + 2; tgtY = sim.boats[0]->spec->mastHeight * 0.36; camH = 2 + sim.boats[0]->spec->loa * 0.15; if (scene == "closebow") { view = (f * 0.85 + side * -0.5); view = view * (1.0 / len(view)); } if (scene == "profile") { view = side * -1.0; camH = 0.6; dist *= 2.2; } if (scene == "closestern") { view = (f * -0.8 + side * -0.6); view = view * (1.0 / len(view)); camH += 2; } }
  if (scene == "day" || scene == "sunset" || scene == "night" || scene == "fog") { view = (f * 0.5 + side * -0.85); view = view * (1.0 / len(view)); dist = along * 0.5 + 20; camH = 6; }
  if (scene == "chase") {   // like the game's chase camera, looking along the heading from behind
    view = f * -1.0; dist = sim.boats[0]->spec->loa * 3 + 12; camH = 5; tgtY = 2; c0 = {sim.boats[0]->x, sim.boats[0]->z};
    if (std::getenv("LFX_DIST")) dist = std::atof(std::getenv("LFX_DIST"));
    if (std::getenv("LFX_CAMH")) camH = std::atof(std::getenv("LFX_CAMH"));
    if (std::getenv("LFX_HDG")) { double h = std::atof(std::getenv("LFX_HDG")) * D2R; f = {std::sin(h), -std::cos(h)}; view = f * -1.0; }
  }
  if (scene == "closecrew") {   // crew check: LFX_VIEW = angle round the boat (0 astern, 90 starboard beam), LFX_DIST, LFX_CAMH, LFX_TGTY
    double a = (std::getenv("LFX_VIEW") ? std::atof(std::getenv("LFX_VIEW")) : 55) * D2R; view = f * -std::cos(a) + side * std::sin(a);
    dist = sim.boats[0]->spec->loa * 0.75 + 2.2; camH = 1.8; tgtY = 0.9;
    if (std::getenv("LFX_DIST")) dist = std::atof(std::getenv("LFX_DIST"));
    if (std::getenv("LFX_CAMH")) camH = std::atof(std::getenv("LFX_CAMH"));
    if (std::getenv("LFX_TGTY")) tgtY = std::atof(std::getenv("LFX_TGTY"));
  }
  cam.x = c0.x + view.x * dist; cam.z = c0.z + view.z * dist; cam.y = camH;
  if (close) { Boat& b = *sim.boats[0]; cam.x = b.x + view.x * dist; cam.z = b.z + view.z * dist; c0 = {b.x, b.z}; }
  cam.viewRot = Mat4::lookAt({0, 0, 0}, {(float)(c0.x - cam.x), (float)(tgtY - cam.y), (float)(c0.z - cam.z)}, {0, 1, 0});
  if (std::getenv("LFX_EYE")) {   // a sailor's eye: LFX_EYE=<height m>, looking along LFX_HDG from just ahead of the boat, slightly down
    cam.x = c0.x + f.x * 12; cam.z = c0.z + f.z * 12; cam.y = std::atof(std::getenv("LFX_EYE"));
    double pitch = std::getenv("LFX_PITCH") ? std::atof(std::getenv("LFX_PITCH")) : -0.03;
    cam.viewRot = Mat4::lookAt({0, 0, 0}, {(float)f.x, (float)pitch, (float)f.z}, {0, 1, 0});
  }
  cam.fov = scene == "closecrew" ? 45 : scene == "profile" ? 26 : scene.rfind("close", 0) == 0 ? 55 : 40;
  world.debugNoWater = std::getenv("LFX_NOWATER") != nullptr; cam.proj = Mat4::perspective((float)(cam.fov * D2R), cam.aspect, 0.3f, 400000.f);
  Env::Sky sk = Env::skyAt(sim.t, cam.x, cam.z);
  if (scene == "fog") { sk.visibility = 600; sk.fogDensity = 1.73 / 600; }
  if (std::getenv("LFX_CLOUD")) sk.cloud = std::atof(std::getenv("LFX_CLOUD"));
  // weather switches: LFX_FRONT=<m the squall line is past the camera, negative = still coming> [LFX_STORM=1] [LFX_SQ=0..1] [LFX_FFROM=deg],
  // LFX_FOGVIS=<m>, LFX_TOD=<hours>, LFX_SKIP=<sim steps before drawing>
  if (std::getenv("LFX_TOD")) Env::S.tod = std::atof(std::getenv("LFX_TOD"));
  for (int k = 0, n = std::getenv("LFX_SKIP") ? std::atoi(std::getenv("LFX_SKIP")) : 0; k < n; k++) sim.t += 1.0 / 30;
  if (std::getenv("LFX_FRONT")) {
    Env::S.front = true; Env::S.frontFrom = std::getenv("LFX_FFROM") ? std::atof(std::getenv("LFX_FFROM")) : 290; Env::S.frontSpeed = 9; Env::S.frontX = cam.x; Env::S.frontZ = cam.z;
    Env::S.frontT = sim.t - std::atof(std::getenv("LFX_FRONT")) / Env::S.frontSpeed; Env::S.squall = std::getenv("LFX_SQ") ? std::atof(std::getenv("LFX_SQ")) : 0.8; Env::S.frontRecover = std::getenv("LFX_STORM") ? 5000 : 0;
  }
  if (std::getenv("LFX_FOGVIS")) { Env::S.climate = true; Env::S.fogVis = std::atof(std::getenv("LFX_FOGVIS")); }
  bool liveSky = std::getenv("LFX_FRONT") || std::getenv("LFX_FOGVIS") || std::getenv("LFX_TOD");
  world.updateTerrain(cam.x, cam.z, 0, true);
  glViewport(0, 0, W, H);
  int nfr = std::getenv("LFX_FRAMES") ? std::atoi(std::getenv("LFX_FRAMES")) : 3;
  for (int fr = 0; fr < nfr; fr++) {   // a few frames so wakes and dynamic meshes exist
    sim.step(1.0 / 30, [&](Boat& b, double dt) { b.ai->update(dt); if (std::getenv("LFX_SHEET")) { b.mainSheet = b.jibSheet = std::atof(std::getenv("LFX_SHEET")); } if (std::getenv("LFX_TWIST")) b.twist = std::atof(std::getenv("LFX_TWIST")); if (std::getenv("LFX_VANG")) b.vang = std::atof(std::getenv("LFX_VANG")); });
    for (size_t i = 0; i < sim.boats.size(); i++) { Boat& b = *sim.boats[i]; double a = pos[i] - along / 2; b.x = c0.x + f.x * a; b.z = c0.z + f.z * a; b.psi = hdg * D2R; }
    {  // crew checks: LFX_HIKE forces the hike, LFX_FLIPF tacks that many frames before the end, LFX_CAPS capsizes, LFX_KITE hoists, LFX_RUD sets the rudder (deg)
      Boat& b = *sim.boats[0];
      if (std::getenv("LFX_FLIPF") && fr >= nfr - std::atoi(std::getenv("LFX_FLIPF"))) b.psi = (cfg.twd + twa) * D2R;
      if (std::getenv("LFX_HIKE")) b.hike = std::atof(std::getenv("LFX_HIKE"));
      if (std::getenv("LFX_HEEL")) { b.phi = -std::atof(std::getenv("LFX_HEEL")) * D2R * (b.mainSide ? b.mainSide : 1); b.p = 0; }   // heel to leeward, deg
      if (std::getenv("LFX_CAPS")) { b.capsized = true; b.phi = 1.4; b.capsizeT = 1; }
      if (std::getenv("LFX_KITE")) b.kiteUp = true;
      if (std::getenv("LFX_RUD")) b.rudder = std::atof(std::getenv("LFX_RUD")) * D2R;
    }
    if (close) { Boat& b = *sim.boats[0]; c0 = {b.x, b.z}; }
    if (liveSky) { sk = Env::skyAt(sim.t, cam.x, cam.z); if (std::getenv("LFX_CLOUD")) sk.cloud = std::atof(std::getenv("LFX_CLOUD")); }
    world.setSky(sk, Env::squallAt(cam.x, cam.z, sim.t));
    glBindFramebuffer(GL_FRAMEBUFFER, fbo); glViewport(0, 0, W, H);
    glClearColor(0.5f, 0.6f, 0.7f, 1); glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    world.draw(cam, &sim, sim.t, std::getenv("LFX_HELM") != nullptr, false, std::getenv("LFX_GV") != nullptr);
    if (fr == 0 && std::getenv("LFX_GPRINT")) { for (int d = 0; d <= 1500; d += 100) { double gx = cam.x + std::sin(20 * D2R) * d, gz = cam.z - std::cos(20 * D2R) * d; std::printf("d %d gust %.2f\n", d, Env::gustAt(gx, gz, sim.t)); } }
  }
  std::vector<unsigned char> px((size_t)W * H * 4);
  glBindFramebuffer(GL_FRAMEBUFFER, fbo); glReadPixels(0, 0, W, H, GL_RGBA, GL_UNSIGNED_BYTE, px.data());
  FILE* fp = std::fopen(out.c_str(), "wb"); std::fprintf(fp, "P6\n%d %d\n255\n", W, H);
  for (int y = H - 1; y >= 0; y--) for (int x = 0; x < W; x++) std::fwrite(&px[((size_t)y * W + x) * 4], 1, 3, fp);
  std::fclose(fp);
  std::printf("hike %.2f heel %.1f tws %.1f u %.1f\n", sim.boats[0]->hike, sim.boats[0]->phi * R2D, sim.boats[0]->twsW / KN, sim.boats[0]->u / KN);
  std::printf("wrote %s (%s) alphaMain %.1f alphaJib %.1f boom %.1f twist %.2f aws %.1f\n", out.c_str(), glErrorString().c_str(), sim.boats[0]->alphaMain, sim.boats[0]->alphaJib, sim.boats[0]->boomAngle, sim.boats[0]->twist, sim.boats[0]->aws);
  return 0;
}

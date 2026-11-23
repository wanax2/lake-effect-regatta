// 3D world renderer: sky, water, terrain LOD chunks, boats, marks, landmarks, aids to navigation, wake
#pragma once
#include "gl.h"
#include "math3d.h"
#include "meshgen.h"
#include "race.h"
#include "env.h"
#include "boatmodel.h"
#include "crew.h"
#include <map>
#include <memory>

namespace lfx {

struct Camera { double x = 0, y = 10, z = 0; Mat4 viewRot; Mat4 proj; float fov = 60, aspect = 1.6f; };

}  // namespace lfx
#include "weatherfx.h"
namespace lfx {
class BoatModel {
 public:
  void build(const Boat& b, bool ghost);
  void draw(const Boat& b, const Camera& cam, double t, const Shader& sh, bool hideHelm, std::function<double(double, double)> wave, bool depthOnly = false);
  bool ghost = false;
 private:
  Mesh hull, boom, crew, sails, crewDyn; int crewSeg = 0; CrewState crewState; double crewBuiltT = -1e9; bool crewEmpty = true, crewBuiltHide = false;
  std::vector<float> sailVerts; std::vector<uint32_t> sailIdx;
  double mastZ = 0, boomH = 0, mastTop = 0; float t0 = 0;
  std::function<double(double)> halfBeam, sheer;
  BoatLook look; BoatFrame frame;
  int sailSeg = 0;
  void shapeSails(const Boat& b, double t);
};

// A big static mesh cut into ground tiles, so only the tiles in view (and big enough on screen to matter) are drawn.
struct TiledMesh {
  struct Tile { Mesh m; float lo[3], hi[3]; }; std::vector<Tile> tiles;
  void build(const struct Geom& g, float tile); void free(); bool empty() const { return tiles.empty(); }
};
class World {
 public:
  WeatherFx wx;                 // squalls, rain, lightning, fog banks (weatherfx.cpp)
  void galeSpray(const Camera& cam, double t, double dt);   // spindrift blown off the crests in a gale

 public:
  bool init();
  void setSun(double elevDeg, double azDeg, uint32_t fog);
  void setSky(const Env::Sky& sky, double squall);   // time-of-day lighting, colours and fog (call every frame)
  void setLakeColors(const std::string& lake);
  void initTerrain(const std::string& season);
  void regionChanged();  // the geography region switched: rebuild the shoreline texture and landmarks
  void updateTerrain(double cx, double cz, double budgetMs, bool force);
  void setupRace(Sim* sim);  // boat models, marks
  void setVenue(int portIdx);  // OpenStreetMap scenery (buildings, roads, land use) for the venue in view
  void clearRace();
  void draw(const Camera& cam, Sim* sim, double t, bool helmView, bool showLay, bool gustView);
  float gustShow = 0.35f;
  unsigned defaultFbo = 0;
  int quality = 1;             // the chosen tier: 0 low (no shadows, no MSAA, flat clouds), 1 medium (1024 shadows, 2x MSAA), 2 high (2048 shadows, 4x MSAA)
  float renderScale = 1;       // 3D resolution as a fraction of the window (the UI stays sharp)
  int autoDrop = 0;            // automatic quality: 0 = as chosen .. 5 = half resolution and two tiers down (set by the game from frame times)
  int rq = 1; float effScale = 1;   // what is in effect this frame (after autoDrop)
  void syncQuality();
  void beginScene(int w, int h);   // render the 3D scene into a multisampled buffer (anti-aliasing)
  void endScene();                 // resolve it to the window
  bool debugNoWater = false;   // headless model checks: show the hull below the waterline   // framebuffer to draw the scene into (0 = window; headless tools use their own)
 private:
  Shader obj, inst, terrain, water, sky, skyBlit, wake, lines, depthSh;
  GLuint rsFbo = 0, rsCol = 0, skyFbo = 0, skyTex = 0; int skyW = 0, skyH = 0, winW = 0, winH = 0, vpW = 0, vpH = 0;
  GLuint msFbo = 0, msCol = 0, msDep = 0; int msW = 0, msH = 0, msSamples = 0; bool msActive = false, msFailed = false;
  GLuint shadowFbo = 0, shadowTex = 0; int shadowRes = 0; bool shadowOn = false; Mat4 shadowVP = Mat4::identity();
  void shadowPass(const Camera& cam, Sim* sim, double t);
  TiledMesh landmarks, sceneryMesh; void drawTiled(const TiledMesh& tm, const Camera& cam, double ox, double oz);
  Mesh skyMesh, waterMesh, markBuoy, markPin, markCommittee, markWay, treeCone, treeBall, house, roof, aidCan, aidNun, aidSpar, aidPost, aidLight;
  GLuint noiseTex = 0, sdfTex = 0, ripTex = 0, skyNoiseTex = 0;
  GLuint windTex = 0; double windTexT = -1e9, windTexX = 0, windTexZ = 0; int windTexReg = -1;   // local wind-speed factor around the camera (terrain shelter, breezes)
  Vec3 sunDir{0.3f, 0.6f, -0.5f}, fogColor{0.79f, 0.84f, 0.87f}, deep{0.06f, 0.23f, 0.31f}, shallow{0.18f, 0.5f, 0.53f};
  float fog2Density = 0; Vec3 fog2Color{0.75f, 0.78f, 0.8f};
  float fogDensity = 5.5e-5f, lightSun = 1, lightAmb = 1; Vec3 skyTop{0.24f, 0.47f, 0.76f}, skyHor{0.81f, 0.87f, 0.91f}, sunCol{1.0f, 0.96f, 0.88f}; bool night = false; float cloudCover = 0.3f; Mesh navLight;
  std::string season = "summer";
  struct Chunk { Mesh mesh; Mesh trees[7], houses, roofs;   // trees[0..3] tree shapes, [4] shore rocks, [5] reeds, [6] cottage docks
  Mesh treesLod[4];                                         // the same trees as a few triangles each, for the far chunks
  double x0, z0, size; float ymin = 0, ymax = 0; int level;
  void freeAll() { mesh.free(); for (auto& t : treesLod) t.free(); for (auto& t : trees) t.free(); houses.free(); roofs.free(); } };
  struct Frustum { float p[4][4]; void set(const Mat4& vp); bool box(float x0, float y0, float z0, float x1, float y1, float z1) const; bool sphere(float x, float y, float z, float r) const { return box(x - r, y - r, z - r, x + r, y + r, z + r); } } frustum;
  std::map<std::string, std::unique_ptr<Chunk>> chunks;
  float hole[3][4];
  Mesh farMesh; bool farBuilt = false;
  std::vector<std::unique_ptr<BoatModel>> boatModels; std::unique_ptr<BoatModel> ghostModel; Boat* ghostBoat = nullptr;
  // wake
  struct WP { double x, z, fx, fz, u, age; };
  struct BoatFx { std::vector<WP> pts; double acc = 0, lastBowH = 0; bool has = false; };
  std::vector<BoatFx> fx; GLuint wakeVao = 0, wakeVbo = 0;
  struct Spray { float x, y, z, vx, vy, vz, age, life, size; };
  std::vector<Spray> spray; Shader sprayShader; GLuint sprayVao = 0, sprayVbo = 0; uint32_t fxRng = 777;
  void drawSpray(const Camera& cam, double t, double dt);
  GLuint lineVao = 0, lineVbo = 0;
  double aidT = -10;
  struct Lantern { double x, y, z, period; Vec3 col; double phase; }; std::vector<Lantern> lanterns;
  void buildFar();
  std::unique_ptr<Chunk> buildChunk(int level, int ci, int cj);
  void buildLandmarks();
  void common(const Shader& s, const Camera& cam, double t);
  void drawWater(const Camera& cam, double t);
  void drawWake(const Camera& cam, Sim* sim, double dt);
  void drawLines(const Camera& cam, Sim* sim, bool showLay);
  void updateAids(const Camera& cam);
  Vec3 terrainColor(double h, double sd, double x, double z, double slope, bool structure = false);
  void addBreakwaters(Geom& g, double x0, double z0, double size);
  std::vector<int> buildHarbours(Geom& g, bool boatsOnly, V2 focus, int boatCap);
  struct MoorInst { int cls; Mat4 m; }; std::vector<MoorInst> moorVenue, moorLand; std::vector<Mesh> moorMesh; std::vector<std::vector<float>> moorLast;
  void drawMoored(const Camera& cam);
  Mesh skylineMesh; int sceneryVer = -1; V2 sceneryOrigin;
  double lastT = 0;
 public:
  Boat* ghost() { return ghostBoat; }
};

}  // namespace lfx

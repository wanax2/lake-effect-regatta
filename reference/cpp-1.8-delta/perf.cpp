#include "perf.h"
#include <algorithm>
#include <cstdio>
#include <ctime>
#include "gl.h"

namespace lfx {
namespace Perf {
Info info;
static const char* CPU_NAMES[NCPU] = {"sim", "(ai)", "boats", "wakes/fx", "terrain", "wind", "scene", "ui"};
static const char* GPU_NAMES[NGPU] = {"shadow", "sky", "land", "boats", "water", "fx", "ui", "resolve"};
static const int RING = 4;
static GLuint q[NGPU][RING]; static bool qUsed[NGPU][RING]; static bool qInit = false; static int qFrame = 0, qOpen = -1;
static double cpuAvg[NCPU], gpuAvg[NGPU], drawsAvg = 0, trisAvg = 0, pTris[NGPU], pDraws[NGPU]; static bool gpuSeen[NGPU];
static std::vector<float> hist; static size_t histAt = 0; static const size_t HIST = 600;
static double frameAvg = 16.7, total = 0; static long frames = 0;

void gpuBegin(int pass) {
  if (!gpuOn || qOpen >= 0) return;
  if (!qInit) { for (auto& r : q) glGenQueries(RING, r); qInit = true; }
  int s = qFrame % RING; if (qUsed[pass][s]) return;
  glBeginQuery(GL_TIME_ELAPSED, q[pass][s]); qUsed[pass][s] = true; qOpen = pass;
}
void gpuEnd() { if (qOpen >= 0) { glEndQuery(GL_TIME_ELAPSED); qOpen = -1; } }
void frameEnd(double ms) {
  if (qOpen >= 0) gpuEnd();
  const double k = 0.06;
  for (int i = 0; i < NCPU; i++) { cpuAvg[i] += (cpuAcc[i] - cpuAvg[i]) * k; cpuAcc[i] = 0; }
  drawsAvg += (draws - drawsAvg) * 0.2; trisAvg += (tris - trisAvg) * 0.2; draws = tris = 0;
  for (int i = 0; i < NGPU; i++) { pTris[i] += (passTris[i] - pTris[i]) * 0.2; pDraws[i] += (passDraws[i] - pDraws[i]) * 0.2; passTris[i] = passDraws[i] = 0; }
  if (hist.size() < HIST) hist.push_back((float)ms); else { hist[histAt] = (float)ms; histAt = (histAt + 1) % HIST; }
  frameAvg += (ms - frameAvg) * std::min(1.0, ms / 2000.0 * 2.5);   // ~0.8 s time constant whatever the frame rate
  total += ms; frames++;
  if (qInit) {   // collect the oldest ring slot (3 frames old: never stalls the pipeline waiting for the GPU)
    int s = (qFrame + 1) % RING;
    for (int p = 0; p < NGPU; p++) if (qUsed[p][s]) {
      GLuint ok = 0; glGetQueryObjectuiv(q[p][s], GL_QUERY_RESULT_AVAILABLE, &ok);
      if (ok) { GLuint64 ns = 0; glGetQueryObjectui64v(q[p][s], GL_QUERY_RESULT, &ns); double v = ns * 1e-6; gpuAvg[p] = gpuSeen[p] ? gpuAvg[p] + (v - gpuAvg[p]) * k : v; gpuSeen[p] = true; qUsed[p][s] = false; }
      else if (!gpuOn) qUsed[p][s] = false;
    }
    qFrame++;
  }
}
double avgFrameMs() { return frameAvg; }
double gpuTotalMs() { double g = 0; bool any = false; for (int i = 0; i < NGPU; i++) if (gpuSeen[i]) { g += gpuAvg[i]; any = true; } return any ? g : -1; }
double cpuTotalMs() { double c = 0; for (int i = 0; i < NCPU; i++) if (i != C_AI) c += cpuAvg[i]; return c; }
static void stats(double& avg, double& low1) {
  avg = 0; low1 = 0; if (hist.empty()) return;
  std::vector<float> h = hist; for (float v : h) avg += v; avg /= h.size();
  size_t n = std::max<size_t>(1, h.size() / 100); std::nth_element(h.begin(), h.end() - n, h.end());
  double s = 0; for (size_t i = h.size() - n; i < h.size(); i++) s += h[i]; low1 = s / n;      // mean of the slowest 1% of frames
}
std::vector<std::string> lines() {
  std::vector<std::string> L; char b[256]; double avg, low; stats(avg, low);
  std::snprintf(b, sizeof b, "%.0f fps   frame %.1f ms   1%% low %.0f fps (%.1f ms)", avg > 0 ? 1000 / avg : 0, avg, low > 0 ? 1000 / low : 0, low); L.push_back(b);
  double cpu = 0; for (int i = 0; i < NCPU; i++) if (i != C_AI) cpu += cpuAvg[i];
  std::snprintf(b, sizeof b, "CPU %.2f ms:", cpu); std::string s = b;
  for (int i = 0; i < NCPU; i++) { std::snprintf(b, sizeof b, "  %s %.2f", CPU_NAMES[i], cpuAvg[i]); s += b; }
  L.push_back(s);
  double gpu = 0; bool any = false; for (int i = 0; i < NGPU; i++) if (gpuSeen[i]) { gpu += gpuAvg[i]; any = true; }
  if (any) { std::snprintf(b, sizeof b, "GPU %.2f ms:", gpu); s = b; for (int i = 0; i < NGPU; i++) if (gpuSeen[i]) { std::snprintf(b, sizeof b, "  %s %.2f", GPU_NAMES[i], gpuAvg[i]); s += b; } L.push_back(s); }
  else L.push_back("GPU: waiting for timer queries...");
  std::snprintf(b, sizeof b, "%.0f draw calls  %.0fk triangles:", drawsAvg, trisAvg / 1000); s = b;
  for (int i = 0; i < NGPU; i++) if (pDraws[i] > 0.5) { std::snprintf(b, sizeof b, "  %s %.0f/%.0fk", GPU_NAMES[i], pDraws[i], pTris[i] / 1000); s += b; }
  L.push_back(s);
  static const char* QN[3] = {"Low", "Medium", "High"};
  std::snprintf(b, sizeof b, "%dx%d  render %dx%d (%.0f%%)  MSAA %dx  shadows %d  quality %s%s  vsync %s", info.w, info.h, info.rw, info.rh, info.scale * 100, info.msaa, info.shadowRes,
                QN[std::max(0, std::min(2, info.quality))], info.autoQ ? " (auto)" : "", info.vsync ? "on" : "off"); L.push_back(b);
  L.push_back(info.renderer + "   GL " + info.version);
  return L;
}
void writeLog(const std::string& path) {
  FILE* f = std::fopen(path.c_str(), "a"); if (!f) return;
  std::time_t t = std::time(nullptr); char ts[64]; std::strftime(ts, sizeof ts, "%Y-%m-%d %H:%M:%S", std::localtime(&t));
  std::fprintf(f, "--- %s   %ld frames, %.1f s\n", ts, frames, total / 1000);
  for (auto& l : lines()) std::fprintf(f, "%s\n", l.c_str());
  std::fclose(f);
}
}  // namespace Perf
}  // namespace lfx

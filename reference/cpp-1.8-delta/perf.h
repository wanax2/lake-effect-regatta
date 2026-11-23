// Frame profiler: CPU section timers, GPU pass timers (GL timer queries), draw-call / triangle counters.
// The CPU part is header-only so the simulation core can use it without linking the renderer.
#pragma once
#include <chrono>
#include <string>
#include <vector>

namespace lfx {
namespace Perf {
enum Cpu { C_SIM, C_AI, C_BOATS, C_FX, C_TERRAIN, C_WIND, C_SCENE, C_UI, NCPU };            // C_AI is part of C_SIM
enum Gpu { G_SHADOW, G_SKY, G_LAND, G_BOATS, G_WATER, G_FX, G_UI, G_POST, NGPU };
inline double cpuAcc[NCPU] = {0};       // ms this frame
inline int draws = 0, tris = 0;         // this frame
inline int passTris[NGPU] = {0}, passDraws[NGPU] = {0};   // this frame, per pass
inline bool noDraw = false;             // profiling aid (headless bench): skip the GL draw calls so only the CPU-side work is timed
inline bool gpuOn = false;              // timer queries run only while the overlay is up
inline double nowMs() { return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now().time_since_epoch()).count(); }
struct Scope { int id; double t0; explicit Scope(int i) : id(i), t0(nowMs()) {} ~Scope() { cpuAcc[id] += nowMs() - t0; } };

// --- renderer side (perf.cpp) ---
void gpuBegin(int pass);                // passes must not nest; a pass may be opened once per frame
void gpuEnd();
void frameEnd(double frameMs);          // call once per frame after the swap: rolls counters into the averages
struct Info { std::string renderer, version; int w = 0, h = 0, rw = 0, rh = 0, msaa = 0, quality = 0, shadowRes = 0; float scale = 1; bool autoQ = false, vsync = false; };
extern Info info;
double avgFrameMs();                    // smoothed over about a second
double gpuTotalMs();                    // sum of the pass timers, or -1 while no timer results have arrived
double cpuTotalMs();
std::vector<std::string> lines();       // the overlay text
void writeLog(const std::string& path); // append a snapshot to perf.log
}  // namespace Perf
}  // namespace lfx

// Lake Effect Regatta — shared math and helpers
#pragma once
#include <cmath>
#include <cstdint>
#include <string>
#include <vector>
#include <algorithm>
#include <functional>

namespace lfx {

constexpr double PI = 3.14159265358979323846;
constexpr double D2R = PI / 180.0, R2D = 180.0 / PI;
constexpr double KN = 0.514444;  // m/s per knot

inline double clampd(double v, double a, double b) { return v < a ? a : (v > b ? b : v); }
inline double lerpd(double a, double b, double t) { return a + (b - a) * t; }
inline double wrapPi(double a) { while (a > PI) a -= 2 * PI; while (a < -PI) a += 2 * PI; return a; }
inline double wrap360(double a) { a = std::fmod(a, 360.0); return a < 0 ? a + 360.0 : a; }
inline double sgn(double v) { return v > 0 ? 1.0 : (v < 0 ? -1.0 : 0.0); }
inline double smooth(double a, double b, double x) { double t = clampd((x - a) / (b - a), 0, 1); return t * t * (3 - 2 * t); }

// linear table interpolation (xs ascending)
inline double interp(const double* xs, const double* ys, int n, double x) {
  if (x <= xs[0]) return ys[0];
  for (int i = 1; i < n; i++) if (x <= xs[i]) { double t = (x - xs[i - 1]) / (xs[i] - xs[i - 1]); return ys[i - 1] + (ys[i] - ys[i - 1]) * t; }
  return ys[n - 1];
}

struct V2 { double x = 0, z = 0; V2() {} V2(double a, double b) : x(a), z(b) {} };
inline V2 operator+(V2 a, V2 b) { return {a.x + b.x, a.z + b.z}; }
inline V2 operator-(V2 a, V2 b) { return {a.x - b.x, a.z - b.z}; }
inline V2 operator*(V2 a, double s) { return {a.x * s, a.z * s}; }
inline double dot(V2 a, V2 b) { return a.x * b.x + a.z * b.z; }
inline double len(V2 a) { return std::hypot(a.x, a.z); }

// Deterministic small RNG
struct Rng {
  uint32_t s;
  explicit Rng(uint32_t seed = 1337) : s(seed) {}
  double next() { s = s * 1664525u + 1013904223u; return s / 4294967296.0; }
};
double frand();  // global convenience RNG (0..1)
void frandSeed(unsigned s);  // restart the global RNG (tests: the same wind for two runs)

std::string readFile(const std::string& path);
void setDataDir(const std::string& dir);         // the game shell says where the data folder is (overrides the default)
std::string dataPath(const std::string& rel);  // resolves data/ next to the executable (read-only game data)
std::string userPath(const std::string& rel);  // writable per-user folder: %LOCALAPPDATA%\\LakeEffectRegatta\\ on Windows, the data dir elsewhere (settings, ghosts)

}  // namespace lfx

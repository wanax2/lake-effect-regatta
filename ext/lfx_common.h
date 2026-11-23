// Shared by the extension classes: the active simulation session, coordinate conversion and Geom -> Godot arrays.
// Scene coordinates = sim coordinates minus the session origin (the player's start), so floats stay precise.
#pragma once
#include <godot_cpp/classes/ref_counted.hpp>
#include <godot_cpp/core/class_db.hpp>
#include <godot_cpp/variant/array.hpp>
#include <godot_cpp/variant/dictionary.hpp>
#include <godot_cpp/variant/packed_color_array.hpp>
#include <godot_cpp/variant/packed_float32_array.hpp>
#include <godot_cpp/variant/packed_int32_array.hpp>
#include <godot_cpp/variant/packed_vector2_array.hpp>
#include <godot_cpp/variant/packed_vector3_array.hpp>
#include <godot_cpp/variant/transform3d.hpp>
#include <godot_cpp/variant/string.hpp>
#include <memory>
#include <string>
#include <vector>

#include "sim/meshgen.h"
#include "sim/race.h"

namespace lfxg {
using namespace godot;

// The session the scene draws: the race sim (LfxGame) or the menu backdrop (LfxGame::backdrop_sim). Exactly one at a time.
struct Session {
  std::shared_ptr<lfx::Sim> sim;
  double ox = 0, oz = 0;
  int gen = 0;          // bumps on every bind / unbind: per-boat caches key on it
};
Session& session();
void bindSession(const std::shared_ptr<lfx::Sim>& s, double ox, double oz);
void unbindSession(const lfx::Sim* s);
inline lfx::Sim* activeSim() { return session().sim.get(); }

inline String S8(const std::string& s) { return String::utf8(s.c_str()); }
inline std::string U8(const String& s) { return std::string(s.utf8().get_data()); }
inline Color colOf(uint32_t h, float a = 1.0f) { return Color(((h >> 16) & 255) / 255.0f, ((h >> 8) & 255) / 255.0f, (h & 255) / 255.0f, a); }
Transform3D xf(const lfx::Mat4& m);
// Geom (pos3 nrm3 col3, counter-clockwise from outside) -> {v, n, c, i[, uv]} with Godot's clockwise winding.
// uvk: optional 3 floats per vertex (u, v, kind): kind goes in the colour's alpha.
Dictionary geomDict(const lfx::Geom& g, const std::vector<float>* uvk = nullptr, float alpha = 1.0f);
// Split a big Geom into tiles of about `tile` metres (by triangle centroid): an Array of geomDicts.
Array tiledArrays(const lfx::Geom& g, double tile);
double nowMs();
std::string fmt(const char* f, double v);
}  // namespace lfxg

// CPU geometry builders (interleaved pos3 normal3 color3)
#pragma once
#include "math3d.h"
#include <vector>
#include <cstdint>

namespace lfx {
struct Geom {
  std::vector<float> v; std::vector<uint32_t> i;
  uint32_t vert(Vec3 p, Vec3 n, Vec3 c) { uint32_t k = (uint32_t)(v.size() / 9); v.insert(v.end(), {p.x, p.y, p.z, n.x, n.y, n.z, c.x, c.y, c.z}); return k; }
  void tri(uint32_t a, uint32_t b, uint32_t c) { i.insert(i.end(), {a, b, c}); }
  void computeNormals();
  void transform(const Mat4& m);  // positions and normals (normals assume rotation/uniform scale)
  void append(const Geom& g);
};
Geom box(Vec3 size, Vec3 color, Vec3 offset = {});
Geom cylinder(float rTop, float rBot, float h, int seg, Vec3 color, Vec3 offset = {});  // base at offset.y - h/2
Geom sphere(float r, int seg, int rings, Vec3 color, Vec3 offset = {});
}  // namespace lfx

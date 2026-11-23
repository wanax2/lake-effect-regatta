#include "meshgen.h"
#include <cmath>

namespace lfx {
void Geom::computeNormals() {
  size_t n = v.size() / 9;
  std::vector<Vec3> acc(n);
  for (size_t k = 0; k + 2 < i.size(); k += 3) {
    uint32_t a = i[k], b = i[k + 1], c = i[k + 2];
    Vec3 pa{v[a * 9], v[a * 9 + 1], v[a * 9 + 2]}, pb{v[b * 9], v[b * 9 + 1], v[b * 9 + 2]}, pc{v[c * 9], v[c * 9 + 1], v[c * 9 + 2]};
    Vec3 nn = (pb - pa).cross(pc - pa);
    acc[a] = acc[a] + nn; acc[b] = acc[b] + nn; acc[c] = acc[c] + nn;
  }
  for (size_t k = 0; k < n; k++) { Vec3 nn = acc[k].norm(); v[k * 9 + 3] = nn.x; v[k * 9 + 4] = nn.y; v[k * 9 + 5] = nn.z; }
}
void Geom::transform(const Mat4& m) {
  for (size_t k = 0; k < v.size(); k += 9) {
    Vec3 p = m.xform({v[k], v[k + 1], v[k + 2]});
    Vec3 nn{m.m[0] * v[k + 3] + m.m[4] * v[k + 4] + m.m[8] * v[k + 5], m.m[1] * v[k + 3] + m.m[5] * v[k + 4] + m.m[9] * v[k + 5], m.m[2] * v[k + 3] + m.m[6] * v[k + 4] + m.m[10] * v[k + 5]};
    nn = nn.norm();
    v[k] = p.x; v[k + 1] = p.y; v[k + 2] = p.z; v[k + 3] = nn.x; v[k + 4] = nn.y; v[k + 5] = nn.z;
  }
}
void Geom::append(const Geom& g) {
  uint32_t base = (uint32_t)(v.size() / 9);
  v.insert(v.end(), g.v.begin(), g.v.end());
  for (uint32_t k : g.i) i.push_back(k + base);
}
Geom box(Vec3 s, Vec3 c, Vec3 o) {
  Geom g; Vec3 h = s * 0.5f;
  const Vec3 N[6] = {{1, 0, 0}, {-1, 0, 0}, {0, 1, 0}, {0, -1, 0}, {0, 0, 1}, {0, 0, -1}};
  for (int f = 0; f < 6; f++) {
    Vec3 n = N[f], u = std::fabs(n.y) > 0.5f ? Vec3{1, 0, 0} : Vec3{0, 1, 0}, w = n.cross(u);
    Vec3 cc{o.x + n.x * h.x, o.y + n.y * h.y, o.z + n.z * h.z};
    auto P = [&](float a, float b) { return Vec3{cc.x + (u.x * h.x * a + w.x * h.x * b), cc.y + (u.y * h.y * a + w.y * h.y * b), cc.z + (u.z * h.z * a + w.z * h.z * b)}; };
    uint32_t a = g.vert(P(-1, -1), n, c), b = g.vert(P(1, -1), n, c), d = g.vert(P(1, 1), n, c), e = g.vert(P(-1, 1), n, c);
    g.tri(a, b, d); g.tri(a, d, e);
    // fix winding if needed
    Vec3 pa{g.v[a * 9], g.v[a * 9 + 1], g.v[a * 9 + 2]}, pb{g.v[b * 9], g.v[b * 9 + 1], g.v[b * 9 + 2]}, pd{g.v[d * 9], g.v[d * 9 + 1], g.v[d * 9 + 2]};
    if ((pb - pa).cross(pd - pa).dot(n) < 0) { size_t k = g.i.size(); std::swap(g.i[k - 6 + 1], g.i[k - 6 + 2]); std::swap(g.i[k - 3 + 1], g.i[k - 3 + 2]); }
  }
  return g;
}
Geom cylinder(float rt, float rb, float h, int seg, Vec3 c, Vec3 o) {
  Geom g;
  for (int k = 0; k <= seg; k++) {
    float a = (float)k / seg * 6.2831853f, ca = std::cos(a), sa = std::sin(a);
    Vec3 n = Vec3{ca, (rb - rt) / h, sa}.norm();
    g.vert({o.x + ca * rt, o.y + h / 2, o.z + sa * rt}, n, c);
    g.vert({o.x + ca * rb, o.y - h / 2, o.z + sa * rb}, n, c);
  }
  for (int k = 0; k < seg; k++) { uint32_t a = k * 2, b = a + 1, d = a + 2, e = a + 3; g.tri(a, d, b); g.tri(b, d, e); }
  uint32_t top = g.vert({o.x, o.y + h / 2, o.z}, {0, 1, 0}, c), bot = g.vert({o.x, o.y - h / 2, o.z}, {0, -1, 0}, c);
  for (int k = 0; k < seg; k++) {
    float a0 = (float)k / seg * 6.2831853f, a1 = (float)(k + 1) / seg * 6.2831853f;
    if (rt > 0) { uint32_t p = g.vert({o.x + std::cos(a0) * rt, o.y + h / 2, o.z + std::sin(a0) * rt}, {0, 1, 0}, c), q = g.vert({o.x + std::cos(a1) * rt, o.y + h / 2, o.z + std::sin(a1) * rt}, {0, 1, 0}, c); g.tri(top, q, p); }
    if (rb > 0) { uint32_t p = g.vert({o.x + std::cos(a0) * rb, o.y - h / 2, o.z + std::sin(a0) * rb}, {0, -1, 0}, c), q = g.vert({o.x + std::cos(a1) * rb, o.y - h / 2, o.z + std::sin(a1) * rb}, {0, -1, 0}, c); g.tri(bot, p, q); }
  }
  return g;
}
Geom sphere(float r, int seg, int rings, Vec3 c, Vec3 o) {
  Geom g;
  for (int j = 0; j <= rings; j++) {
    float t = (float)j / rings * 3.14159265f;
    for (int k = 0; k <= seg; k++) {
      float a = (float)k / seg * 6.2831853f;
      Vec3 n{std::sin(t) * std::cos(a), std::cos(t), std::sin(t) * std::sin(a)};
      g.vert(o + n * r, n, c);
    }
  }
  for (int j = 0; j < rings; j++) for (int k = 0; k < seg; k++) { uint32_t a = j * (seg + 1) + k, b = a + 1, d = a + seg + 1, e = d + 1; g.tri(a, b, d); g.tri(b, e, d); }
  return g;
}
}  // namespace lfx

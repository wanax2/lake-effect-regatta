// Small 3D math for rendering (column-major matrices for OpenGL)
#pragma once
#include <cmath>
#include <cstring>

namespace lfx {
struct Vec3 {
  float x = 0, y = 0, z = 0;
  Vec3() {}
  Vec3(float a, float b, float c) : x(a), y(b), z(c) {}
  Vec3 operator+(const Vec3& o) const { return {x + o.x, y + o.y, z + o.z}; }
  Vec3 operator-(const Vec3& o) const { return {x - o.x, y - o.y, z - o.z}; }
  Vec3 operator*(float s) const { return {x * s, y * s, z * s}; }
  float dot(const Vec3& o) const { return x * o.x + y * o.y + z * o.z; }
  Vec3 cross(const Vec3& o) const { return {y * o.z - z * o.y, z * o.x - x * o.z, x * o.y - y * o.x}; }
  float length() const { return std::sqrt(x * x + y * y + z * z); }
  Vec3 norm() const { float l = length(); return l > 0 ? *this * (1.0f / l) : *this; }
};
struct Mat4 {
  float m[16];
  static Mat4 identity() { Mat4 r; std::memset(r.m, 0, sizeof r.m); r.m[0] = r.m[5] = r.m[10] = r.m[15] = 1; return r; }
  Mat4 operator*(const Mat4& b) const {
    Mat4 r;
    for (int c = 0; c < 4; c++) for (int rr = 0; rr < 4; rr++) { float s = 0; for (int k = 0; k < 4; k++) s += m[k * 4 + rr] * b.m[c * 4 + k]; r.m[c * 4 + rr] = s; }
    return r;
  }
  Vec3 xform(const Vec3& v) const { return {m[0] * v.x + m[4] * v.y + m[8] * v.z + m[12], m[1] * v.x + m[5] * v.y + m[9] * v.z + m[13], m[2] * v.x + m[6] * v.y + m[10] * v.z + m[14]}; }
  static Mat4 translate(float x, float y, float z) { Mat4 r = identity(); r.m[12] = x; r.m[13] = y; r.m[14] = z; return r; }
  static Mat4 scale(float x, float y, float z) { Mat4 r = identity(); r.m[0] = x; r.m[5] = y; r.m[10] = z; return r; }
  static Mat4 rotX(float a) { Mat4 r = identity(); float c = std::cos(a), s = std::sin(a); r.m[5] = c; r.m[6] = s; r.m[9] = -s; r.m[10] = c; return r; }
  static Mat4 rotY(float a) { Mat4 r = identity(); float c = std::cos(a), s = std::sin(a); r.m[0] = c; r.m[2] = -s; r.m[8] = s; r.m[10] = c; return r; }
  static Mat4 rotZ(float a) { Mat4 r = identity(); float c = std::cos(a), s = std::sin(a); r.m[0] = c; r.m[1] = s; r.m[4] = -s; r.m[5] = c; return r; }
  static Mat4 perspective(float fovy, float aspect, float n, float f) {
    Mat4 r; std::memset(r.m, 0, sizeof r.m); float t = 1.0f / std::tan(fovy / 2);
    r.m[0] = t / aspect; r.m[5] = t; r.m[10] = (f + n) / (n - f); r.m[11] = -1; r.m[14] = 2 * f * n / (n - f); return r;
  }
  static Mat4 lookAt(Vec3 eye, Vec3 at, Vec3 up) {
    Vec3 f = (at - eye).norm(), s = f.cross(up).norm(), u = s.cross(f);
    Mat4 r = identity();
    r.m[0] = s.x; r.m[4] = s.y; r.m[8] = s.z; r.m[1] = u.x; r.m[5] = u.y; r.m[9] = u.z; r.m[2] = -f.x; r.m[6] = -f.y; r.m[10] = -f.z;
    r.m[12] = -s.dot(eye); r.m[13] = -u.dot(eye); r.m[14] = f.dot(eye); return r;
  }
  static Mat4 ortho(float l, float r, float b, float t) { Mat4 o = identity(); o.m[0] = 2 / (r - l); o.m[5] = 2 / (t - b); o.m[10] = -1; o.m[12] = -(r + l) / (r - l); o.m[13] = -(t + b) / (t - b); return o; }
};
// Boat/world pose: yaw (heading psi, clockwise from north), pitch, roll — matches the browser build's 'YXZ' Euler order.
inline Mat4 poseMatrix(float x, float y, float z, float yaw, float pitch, float roll) {
  return Mat4::translate(x, y, z) * Mat4::rotY(yaw) * Mat4::rotX(pitch) * Mat4::rotZ(roll);
}
inline Vec3 hexColor(unsigned h) { return {((h >> 16) & 255) / 255.0f, ((h >> 8) & 255) / 255.0f, (h & 255) / 255.0f}; }
}  // namespace lfx

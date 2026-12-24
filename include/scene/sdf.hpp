#pragma once

#include "math/vec3.hpp"

#include <algorithm>
#include <cmath>

namespace aphelio::scene {

// Signed distance to a sphere centered at the origin with radius `r`.
inline float sd_sphere(const math::Vec3& p, float r) noexcept {
    return p.length() - r;
}

// Signed distance to a torus centered at the origin lying in the XZ plane.
// `major_r`: ring radius, `minor_r`: tube thickness.
inline float sd_torus(const math::Vec3& p, float major_r, float minor_r) noexcept {
    const float qx = std::sqrt(p.x * p.x + p.z * p.z) - major_r;
    return std::sqrt(qx * qx + p.y * p.y) - minor_r;
}

// Polynomial smooth minimum: blends two SDFs together organically.
inline float op_smooth_union(float d1, float d2, float k) noexcept {
    const float h = std::clamp(0.5f + 0.5f * (d2 - d1) / k, 0.0f, 1.0f);
    return (d2 * (1.0f - h) + d1 * h) - k * h * (1.0f - h);
}

// Phase 2 demo scene: rotating torus smoothly blended with an orbiting sphere.
inline float map_basic_scene(const math::Vec3& p, float t) noexcept {
    math::Vec3 tp = math::rotate_y(p, t * 0.65f);
    tp = math::rotate_x(tp, t * 0.42f);
    const float torus = sd_torus(tp, 1.15f, 0.36f);

    const math::Vec3 sphere_pos{
        std::cos(t * 1.1f) * 1.1f,
        std::sin(t * 0.8f) * 0.6f,
        std::sin(t * 1.1f) * 0.8f,
    };
    const float sphere = sd_sphere(p - sphere_pos, 0.46f);

    return op_smooth_union(torus, sphere, 0.35f);
}

// Estimates the outward surface normal using central finite differences.
template <typename MapFn>
inline math::Vec3 estimate_normal(const math::Vec3& p, MapFn&& map_fn) noexcept {
    constexpr float eps = 0.002f;
    const float dx = map_fn(p + math::Vec3{eps, 0.0f, 0.0f}) - map_fn(p - math::Vec3{eps, 0.0f, 0.0f});
    const float dy = map_fn(p + math::Vec3{0.0f, eps, 0.0f}) - map_fn(p - math::Vec3{0.0f, eps, 0.0f});
    const float dz = map_fn(p + math::Vec3{0.0f, 0.0f, eps}) - map_fn(p - math::Vec3{0.0f, 0.0f, eps});
    return math::Vec3{dx, dy, dz}.normalized();
}

}  // namespace aphelio::scene

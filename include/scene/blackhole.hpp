#pragma once

#include "math/vec3.hpp"
#include "render/camera.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace aphelio::scene {

struct RayState {
    math::Vec3 pos;
    math::Vec3 vel;
};

struct BlackHoleParams {
    float rs = 1.0f;          // Schwarzschild radius (event horizon).
    float disk_inner = 1.7f;  // Inner edge of the accretion disk.
    float disk_outer = 5.4f;  // Outer edge of the accretion disk.
    float disk_half_h = 0.08f;
    float escape_r = 26.0f;
    int max_steps = 96;
};

namespace detail {

// Schwarzschild null geodesic acceleration in Cartesian coordinates:
//   a(r) = -(3/2) * rs * h^2 * r / |r|^5
// where h = |r x v| is the ray's conserved specific angular momentum.
inline math::Vec3 geodesic_accel(const math::Vec3& pos, float rs, float h_sq) noexcept {
    const float r2 = pos.length_sq();
    const float r = std::sqrt(std::max(r2, 1e-4f));
    const float r5 = r2 * r2 * r;
    const float factor = -1.5f * rs * h_sq / std::max(r5, 1e-5f);
    return pos * factor;
}

inline RayState rk4_step(const RayState& state, float dt, float rs, float h_sq) noexcept {
    const math::Vec3 k1_p = state.vel;
    const math::Vec3 k1_v = geodesic_accel(state.pos, rs, h_sq);

    const math::Vec3 k2_p = state.vel + k1_v * (0.5f * dt);
    const math::Vec3 k2_v = geodesic_accel(state.pos + k1_p * (0.5f * dt), rs, h_sq);

    const math::Vec3 k3_p = state.vel + k2_v * (0.5f * dt);
    const math::Vec3 k3_v = geodesic_accel(state.pos + k2_p * (0.5f * dt), rs, h_sq);

    const math::Vec3 k4_p = state.vel + k3_v * dt;
    const math::Vec3 k4_v = geodesic_accel(state.pos + k3_p * dt, rs, h_sq);

    return RayState{
        .pos = state.pos + (k1_p + 2.0f * k2_p + 2.0f * k3_p + k4_p) * (dt / 6.0f),
        .vel = state.vel + (k1_v + 2.0f * k2_v + 2.0f * k3_v + k4_v) * (dt / 6.0f),
    };
}

// Color ramp from inner white-hot plasma to outer deep crimson.
inline math::Vec3 blackbody_disk_color(float t) noexcept {
    // t in [0 (inner hot), 1 (outer cool)]
    const math::Vec3 hot{1.0f, 0.96f, 0.86f};
    const math::Vec3 mid{1.0f, 0.52f, 0.14f};
    const math::Vec3 cool{0.42f, 0.08f, 0.04f};
    if (t < 0.42f) {
        const float k = t / 0.42f;
        return hot * (1.0f - k) + mid * k;
    }
    const float k = std::clamp((t - 0.42f) / 0.58f, 0.0f, 1.0f);
    return mid * (1.0f - k) + cool * k;
}

// Evaluates disk emission & opacity at a point crossing the XZ disk plane.
inline void sample_disk(
    const math::Vec3& hit_pos,
    const math::Vec3& ray_dir,
    float time,
    const BlackHoleParams& params,
    math::Vec3& out_color,
    float& out_alpha
) noexcept {
    const float r = std::sqrt(hit_pos.x * hit_pos.x + hit_pos.z * hit_pos.z);
    if (r < params.disk_inner || r > params.disk_outer) {
        out_alpha = 0.0f;
        return;
    }

    const float u = (r - params.disk_inner) / (params.disk_outer - params.disk_inner);
    const float angle = std::atan2(hit_pos.z, hit_pos.x);

    // Kepler-like differential rotation: inner rings spin faster than outer rings.
    const float angular_speed = 1.9f / std::max(std::sqrt(r), 0.6f);
    const float swirl = angle + time * angular_speed + r * 2.1f;

    const float rings = 0.62f + 0.38f * std::sin(swirl * 3.0f);
    const float streaks = 0.72f + 0.28f * std::cos(r * 9.0f - time * 1.4f + angle * 2.0f);
    const float density = rings * streaks;

    // Soft fade-in at inner edge and fade-out at outer edge.
    const float edge_fade = std::sin(std::clamp(u, 0.0f, 1.0f) * 3.14159265f);
    const float inner_boost = 1.0f + 0.9f * std::pow(1.0f - u, 2.2f);

    // Mild relativistic Doppler beaming: approaching plasma looks brighter and hotter.
    const math::Vec3 tangent{-hit_pos.z / std::max(r, 1e-4f), 0.0f, hit_pos.x / std::max(r, 1e-4f)};
    const float approach = math::dot(tangent, -ray_dir);
    const float doppler = 0.72f + 0.45f * approach;

    const math::Vec3 base = blackbody_disk_color(u);
    const math::Vec3 tint = approach > 0.0f ? math::Vec3{0.92f, 0.96f, 1.05f} : math::Vec3{1.05f, 0.86f, 0.72f};

    out_alpha = std::clamp(edge_fade * density * 0.92f, 0.0f, 0.95f);
    out_color = math::hadamard(base, tint) * (inner_boost * doppler * density * 1.25f);
}

inline std::uint32_t hash_u32(std::uint32_t x) noexcept {
    x ^= x >> 16;
    x *= 0x7FEB352Du;
    x ^= x >> 15;
    x *= 0x846CA68Bu;
    x ^= x >> 16;
    return x;
}

// Deterministic starfield warped naturally by the bent outgoing ray direction.
inline math::Vec3 sample_starfield(const math::Vec3& dir) noexcept {
    const math::Vec3 d = dir.normalized();

    // Subtle deep-space Milky Way band glow.
    const float band = std::exp(-std::pow((d.y * 0.85f + d.x * 0.25f) * 4.5f, 2.0f));
    math::Vec3 color = math::Vec3{0.012f, 0.014f, 0.028f} + math::Vec3{0.03f, 0.035f, 0.06f} * band;

    // Sparse crisp stars on a quantized direction grid.
    const auto sx = static_cast<std::int32_t>(std::floor(d.x * 70.0f));
    const auto sy = static_cast<std::int32_t>(std::floor(d.y * 70.0f));
    const auto sz = static_cast<std::int32_t>(std::floor(d.z * 70.0f));

    const std::uint32_t h = hash_u32(
        static_cast<std::uint32_t>(sx) * 73856093u ^
        static_cast<std::uint32_t>(sy) * 19349663u ^
        static_cast<std::uint32_t>(sz) * 83492791u
    );

    if ((h & 0xFFu) > 251u) {
        const float brightness = 0.55f + 0.45f * static_cast<float>((h >> 8) & 0xFFu) / 255.0f;
        const float warmth = static_cast<float>((h >> 16) & 0xFFu) / 255.0f;
        color += math::Vec3{
            brightness * (0.85f + 0.15f * warmth),
            brightness * (0.88f + 0.08f * warmth),
            brightness * (1.0f - 0.18f * warmth),
        };
    }

    return color;
}

}  // namespace detail

inline math::Vec3 trace_blackhole_ray(
    const render::Ray& ray,
    float time,
    const BlackHoleParams& params = {}
) noexcept {
    RayState state{.pos = ray.origin, .vel = ray.direction.normalized()};
    const math::Vec3 h_vec = math::cross(state.pos, state.vel);
    const float h_sq = h_vec.length_sq();

    const float rs2 = params.rs * params.rs;
    const float escape2 = params.escape_r * params.escape_r;

    math::Vec3 accum_color{};
    float transmittance = 1.0f;
    bool captured = false;

    for (int i = 0; i < params.max_steps; ++i) {
        const float r2 = state.pos.length_sq();
        if (r2 <= rs2) {
            captured = true;
            break;
        }
        if (r2 >= escape2 && i > 4) {
            break;
        }

        const float r = std::sqrt(r2);
        // Smaller steps near the photon sphere (1.5 * rs) for crisp lensing,
        // larger steps farther away to keep CPU frame rate high.
        const float dt = std::clamp(0.065f * r, 0.045f, 0.65f);

        const RayState next = detail::rk4_step(state, dt, params.rs, h_sq);

        // Detect crossing of the thin accretion disk plane (y = 0).
        if ((state.pos.y <= 0.0f && next.pos.y > 0.0f) ||
            (state.pos.y >= 0.0f && next.pos.y < 0.0f)) {
            const float denom = state.pos.y - next.pos.y;
            const float frac = std::abs(denom) > 1e-6f
                ? std::clamp(state.pos.y / denom, 0.0f, 1.0f)
                : 0.5f;
            const math::Vec3 hit_pos = state.pos + (next.pos - state.pos) * frac;

            math::Vec3 disk_color{};
            float disk_alpha = 0.0f;
            detail::sample_disk(hit_pos, state.vel.normalized(), time, params, disk_color, disk_alpha);

            if (disk_alpha > 0.001f) {
                accum_color += disk_color * (transmittance * disk_alpha);
                transmittance *= (1.0f - disk_alpha * 0.72f);
                if (transmittance < 0.02f) {
                    break;
                }
            }
        }

        state = next;
    }

    if (!captured && transmittance > 0.01f) {
        accum_color += detail::sample_starfield(state.vel) * transmittance;
    }

    return accum_color;
}

}  // namespace aphelio::scene

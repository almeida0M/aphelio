#pragma once

#include "math/vec3.hpp"

#include <algorithm>
#include <cmath>

namespace aphelio::scene {

struct FractalSample {
    float distance = 0.0f;
    float trap = 1.0f;  // Orbit trap used for rich surface coloring.
};

// Classic 3D Mandelbulb Distance Estimator (power = 8).
inline FractalSample mandelbulb_de(const math::Vec3& p, int max_iterations = 8, float power = 8.0f) noexcept {
    math::Vec3 z = p;
    float dr = 1.0f;
    float r = 0.0f;
    float min_r = 1e6f;

    for (int i = 0; i < max_iterations; ++i) {
        r = z.length();
        if (r > 2.0f) {
            break;
        }
        min_r = std::min(min_r, r);

        // Guard against division by zero near the origin.
        const float safe_r = std::max(r, 1e-6f);
        float theta = std::acos(std::clamp(z.z / safe_r, -1.0f, 1.0f));
        float phi = std::atan2(z.y, z.x);

        // Running derivative for the distance estimate.
        dr = std::pow(safe_r, power - 1.0f) * power * dr + 1.0f;

        // Scale and rotate the point in spherical coordinates.
        const float zr = std::pow(safe_r, power);
        theta *= power;
        phi *= power;

        const float sin_theta = std::sin(theta);
        z = math::Vec3{
            sin_theta * std::cos(phi),
            sin_theta * std::sin(phi),
            std::cos(theta),
        } * zr + p;
    }

    const float safe_r = std::max(r, 1e-6f);
    const float dist = 0.5f * std::log(safe_r) * safe_r / std::max(dr, 1e-6f);
    return FractalSample{.distance = dist, .trap = std::clamp(min_r, 0.0f, 1.0f)};
}

}  // namespace aphelio::scene

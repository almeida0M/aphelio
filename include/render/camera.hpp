#pragma once

#include "math/vec3.hpp"

#include <cmath>

namespace aphelio::render {

struct Ray {
    math::Vec3 origin;
    math::Vec3 direction;  // Always normalized.
};

class Camera {
public:
    Camera(math::Vec3 origin, math::Vec3 target, math::Vec3 up, float fov_deg = 50.0f) noexcept
        : origin_(origin),
          forward_((target - origin).normalized()),
          right_(math::cross(forward_, up).normalized()),
          up_(math::cross(right_, forward_).normalized()),
          focal_length_(1.0f / std::tan(fov_deg * 0.5f * 0.017453292519943295f)) {}

    // `ndc_x` in [-aspect, +aspect], `ndc_y` in [-1, +1] (Y pointing up).
    [[nodiscard]] Ray generate_ray(float ndc_x, float ndc_y) const noexcept {
        const math::Vec3 dir = (right_ * ndc_x + up_ * ndc_y + forward_ * focal_length_).normalized();
        return Ray{.origin = origin_, .direction = dir};
    }

    [[nodiscard]] const math::Vec3& origin() const noexcept { return origin_; }

private:
    math::Vec3 origin_;
    math::Vec3 forward_;
    math::Vec3 right_;
    math::Vec3 up_;
    float focal_length_ = 1.0f;
};

}  // namespace aphelio::render

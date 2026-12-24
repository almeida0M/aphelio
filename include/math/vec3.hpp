#pragma once

#include <algorithm>
#include <cmath>

namespace aphelio::math {

struct Vec3 {
    float x = 0.0f;
    float y = 0.0f;
    float z = 0.0f;

    constexpr Vec3() = default;
    constexpr Vec3(float x_, float y_, float z_) : x(x_), y(y_), z(z_) {}

    constexpr Vec3 operator+(const Vec3& o) const noexcept { return {x + o.x, y + o.y, z + o.z}; }
    constexpr Vec3 operator-(const Vec3& o) const noexcept { return {x - o.x, y - o.y, z - o.z}; }
    constexpr Vec3 operator-() const noexcept { return {-x, -y, -z}; }
    constexpr Vec3 operator*(float s) const noexcept { return {x * s, y * s, z * s}; }
    constexpr Vec3 operator/(float s) const noexcept { return {x / s, y / s, z / s}; }

    constexpr Vec3& operator+=(const Vec3& o) noexcept {
        x += o.x;
        y += o.y;
        z += o.z;
        return *this;
    }

    constexpr Vec3& operator-=(const Vec3& o) noexcept {
        x -= o.x;
        y -= o.y;
        z -= o.z;
        return *this;
    }

    constexpr Vec3& operator*=(float s) noexcept {
        x *= s;
        y *= s;
        z *= s;
        return *this;
    }

    [[nodiscard]] constexpr float length_sq() const noexcept { return x * x + y * y + z * z; }
    [[nodiscard]] float length() const noexcept { return std::sqrt(length_sq()); }

    [[nodiscard]] Vec3 normalized() const noexcept {
        const float len = length();
        return len > 1e-6f ? (*this / len) : Vec3{0.0f, 0.0f, 0.0f};
    }
};

constexpr Vec3 operator*(float s, const Vec3& v) noexcept {
    return v * s;
}

constexpr float dot(const Vec3& a, const Vec3& b) noexcept {
    return a.x * b.x + a.y * b.y + a.z * b.z;
}

constexpr Vec3 cross(const Vec3& a, const Vec3& b) noexcept {
    return {
        a.y * b.z - a.z * b.y,
        a.z * b.x - a.x * b.z,
        a.x * b.y - a.y * b.x,
    };
}

constexpr Vec3 hadamard(const Vec3& a, const Vec3& b) noexcept {
    return {a.x * b.x, a.y * b.y, a.z * b.z};
}

constexpr Vec3 clamp01(const Vec3& v) noexcept {
    return {
        std::clamp(v.x, 0.0f, 1.0f),
        std::clamp(v.y, 0.0f, 1.0f),
        std::clamp(v.z, 0.0f, 1.0f),
    };
}

inline Vec3 reflect(const Vec3& incident, const Vec3& normal) noexcept {
    return incident - 2.0f * dot(incident, normal) * normal;
}

inline Vec3 rotate_x(const Vec3& p, float angle) noexcept {
    const float c = std::cos(angle);
    const float s = std::sin(angle);
    return {p.x, p.y * c - p.z * s, p.y * s + p.z * c};
}

inline Vec3 rotate_y(const Vec3& p, float angle) noexcept {
    const float c = std::cos(angle);
    const float s = std::sin(angle);
    return {p.x * c + p.z * s, p.y, -p.x * s + p.z * c};
}

}  // namespace aphelio::math

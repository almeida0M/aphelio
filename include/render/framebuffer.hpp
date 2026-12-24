#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>

namespace aphelio::render {

struct ColorRGB {
    std::uint8_t r = 0;
    std::uint8_t g = 0;
    std::uint8_t b = 0;

    constexpr bool operator==(const ColorRGB&) const = default;
};

class Framebuffer {
public:
    Framebuffer(std::size_t width, std::size_t height);

    [[nodiscard]] std::size_t width() const noexcept { return width_; }
    [[nodiscard]] std::size_t height() const noexcept { return height_; }

    void resize(std::size_t width, std::size_t height);
    void clear(ColorRGB color = {});

    void set_pixel(std::size_t x, std::size_t y, ColorRGB color) noexcept;
    [[nodiscard]] ColorRGB get_pixel(std::size_t x, std::size_t y) const noexcept;

    // Back buffer holds the frame being drawn; front buffer holds the last completed frame.
    void swap() noexcept;

    [[nodiscard]] const std::vector<ColorRGB>& front() const noexcept { return front_; }
    [[nodiscard]] std::vector<ColorRGB>& back() noexcept { return back_; }

private:
    std::size_t width_ = 0;
    std::size_t height_ = 0;
    std::vector<ColorRGB> front_;
    std::vector<ColorRGB> back_;
};

}  // namespace aphelio::render

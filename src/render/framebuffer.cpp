#include "render/framebuffer.hpp"

#include <algorithm>

namespace aphelio::render {

Framebuffer::Framebuffer(std::size_t width, std::size_t height) {
    resize(width, height);
}

void Framebuffer::resize(std::size_t width, std::size_t height) {
    width_ = width;
    height_ = height;
    const std::size_t total = width_ * height_;
    front_.assign(total, ColorRGB{});
    back_.assign(total, ColorRGB{});
}

void Framebuffer::clear(ColorRGB color) {
    std::fill(back_.begin(), back_.end(), color);
}

void Framebuffer::set_pixel(std::size_t x, std::size_t y, ColorRGB color) noexcept {
    if (x >= width_ || y >= height_) {
        return;
    }
    back_[y * width_ + x] = color;
}

ColorRGB Framebuffer::get_pixel(std::size_t x, std::size_t y) const noexcept {
    if (x >= width_ || y >= height_) {
        return {};
    }
    return front_[y * width_ + x];
}

void Framebuffer::swap() noexcept {
    front_.swap(back_);
}

}  // namespace aphelio::render

#include "render/terminal.hpp"

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdio>
#include <unistd.h>
#include <sys/ioctl.h>

namespace aphelio::render {

namespace {

// Bit mapping for a 2x4 Braille cell (row-major lookup: [dy][dx]).
constexpr std::array<std::array<std::uint8_t, 2>, 4> kBrailleBits = {{
    {0x01, 0x08},  // row 0: dot 1, dot 4
    {0x02, 0x10},  // row 1: dot 2, dot 5
    {0x04, 0x20},  // row 2: dot 3, dot 6
    {0x40, 0x80},  // row 3: dot 7, dot 8
}};

constexpr int luminance(ColorRGB c) noexcept {
    // Fast integer approximation of perceived brightness (Rec. 709 weights).
    return (2126 * c.r + 7152 * c.g + 722 * c.b) / 10000;
}

void append_uint8(std::string& out, std::uint8_t value) {
    char buf[3];
    int len = 0;
    if (value >= 100) {
        buf[len++] = static_cast<char>('0' + value / 100);
        value %= 100;
        buf[len++] = static_cast<char>('0' + value / 10);
        buf[len++] = static_cast<char>('0' + value % 10);
    } else if (value >= 10) {
        buf[len++] = static_cast<char>('0' + value / 10);
        buf[len++] = static_cast<char>('0' + value % 10);
    } else {
        buf[len++] = static_cast<char>('0' + value);
    }
    out.append(buf, static_cast<std::size_t>(len));
}

void append_fg_color(std::string& out, ColorRGB c) {
    out.append("\x1b[38;2;");
    append_uint8(out, c.r);
    out.push_back(';');
    append_uint8(out, c.g);
    out.push_back(';');
    append_uint8(out, c.b);
    out.push_back('m');
}

void append_bg_color(std::string& out, ColorRGB c) {
    out.append("\x1b[48;2;");
    append_uint8(out, c.r);
    out.push_back(';');
    append_uint8(out, c.g);
    out.push_back(';');
    append_uint8(out, c.b);
    out.push_back('m');
}

void write_all(const char* data, std::size_t size) {
    while (size > 0) {
        const ssize_t written = ::write(STDOUT_FILENO, data, size);
        if (written <= 0) {
            break;
        }
        data += written;
        size -= static_cast<std::size_t>(written);
    }
}

}  // namespace

TerminalRenderer::TerminalRenderer() {
    frame_buffer_.reserve(1 << 18);  // 256 KB pre-allocated to avoid per-frame allocations.
}

TerminalRenderer::~TerminalRenderer() {
    leave();
}

void TerminalRenderer::enter() {
    if (active_) {
        return;
    }
    // Alternate screen + hide cursor + clear screen.
    constexpr std::string_view kEnterSeq = "\x1b[?1049h\x1b[?25l\x1b[2J\x1b[H";
    write_all(kEnterSeq.data(), kEnterSeq.size());
    active_ = true;
}

void TerminalRenderer::leave() {
    if (!active_) {
        return;
    }
    // Reset attributes + show cursor + leave alternate screen.
    constexpr std::string_view kLeaveSeq = "\x1b[0m\x1b[?25h\x1b[?1049l";
    write_all(kLeaveSeq.data(), kLeaveSeq.size());
    active_ = false;
}

TerminalSize TerminalRenderer::query_size() {
    struct winsize ws {};
    if (::ioctl(STDOUT_FILENO, TIOCGWINSZ, &ws) == 0 && ws.ws_col > 0 && ws.ws_row > 0) {
        return TerminalSize{
            .cols = static_cast<std::size_t>(ws.ws_col),
            .rows = static_cast<std::size_t>(ws.ws_row),
        };
    }
    return TerminalSize{.cols = 80, .rows = 24};
}

void TerminalRenderer::append_braille_utf8(std::string& out, std::uint8_t mask) {
    // Unicode Braille block is U+2800..U+28FF.
    // UTF-8 encoding of 0x2800 | mask is always 3 bytes:
    //   11100010 101000xx 10xxxxxx
    const char bytes[3] = {
        static_cast<char>(0xE2),
        static_cast<char>(0xA0 | (mask >> 6)),
        static_cast<char>(0x80 | (mask & 0x3F)),
    };
    out.append(bytes, 3);
}

void TerminalRenderer::present(const Framebuffer& fb, std::string_view hud_line) {
    frame_buffer_.clear();
    // Move cursor to top-left without clearing the whole screen (avoids flicker).
    frame_buffer_.append("\x1b[H");

    const std::size_t cells_x = fb.width() / 2;
    const std::size_t cells_y = fb.height() / 4;

    bool has_fg = false;
    bool has_bg = false;
    ColorRGB last_fg{};
    ColorRGB last_bg{};

    for (std::size_t cy = 0; cy < cells_y; ++cy) {
        const std::size_t py0 = cy * 4;

        for (std::size_t cx = 0; cx < cells_x; ++cx) {
            const std::size_t px0 = cx * 2;

            std::array<ColorRGB, 8> colors{};
            std::array<int, 8> lumas{};
            int luma_sum = 0;
            int idx = 0;

            for (std::size_t dy = 0; dy < 4; ++dy) {
                for (std::size_t dx = 0; dx < 2; ++dx) {
                    const ColorRGB c = fb.get_pixel(px0 + dx, py0 + dy);
                    colors[idx] = c;
                    const int l = luminance(c);
                    lumas[idx] = l;
                    luma_sum += l;
                    ++idx;
                }
            }

            // Threshold at cell average so subtle gradients keep sharp Braille detail.
            const int threshold = std::max(12, luma_sum / 8);

            std::uint8_t mask = 0;
            int on_r = 0, on_g = 0, on_b = 0, on_count = 0;
            int off_r = 0, off_g = 0, off_b = 0, off_count = 0;

            idx = 0;
            for (std::size_t dy = 0; dy < 4; ++dy) {
                for (std::size_t dx = 0; dx < 2; ++dx) {
                    const ColorRGB c = colors[idx];
                    if (lumas[idx] >= threshold) {
                        mask |= kBrailleBits[dy][dx];
                        on_r += c.r;
                        on_g += c.g;
                        on_b += c.b;
                        ++on_count;
                    } else {
                        off_r += c.r;
                        off_g += c.g;
                        off_b += c.b;
                        ++off_count;
                    }
                    ++idx;
                }
            }

            const ColorRGB fg = on_count > 0
                ? ColorRGB{
                      static_cast<std::uint8_t>(on_r / on_count),
                      static_cast<std::uint8_t>(on_g / on_count),
                      static_cast<std::uint8_t>(on_b / on_count),
                  }
                : ColorRGB{0, 0, 0};

            const ColorRGB bg = off_count > 0
                ? ColorRGB{
                      static_cast<std::uint8_t>(off_r / off_count),
                      static_cast<std::uint8_t>(off_g / off_count),
                      static_cast<std::uint8_t>(off_b / off_count),
                  }
                : fg;

            if (!has_fg || fg != last_fg) {
                append_fg_color(frame_buffer_, fg);
                last_fg = fg;
                has_fg = true;
            }
            if (!has_bg || bg != last_bg) {
                append_bg_color(frame_buffer_, bg);
                last_bg = bg;
                has_bg = true;
            }

            append_braille_utf8(frame_buffer_, mask);
        }

        frame_buffer_.append("\x1b[0m");
        has_fg = false;
        has_bg = false;
        if (cy + 1 < cells_y || !hud_line.empty()) {
            frame_buffer_.append("\r\n");
        }
    }

    if (!hud_line.empty()) {
        frame_buffer_.append("\x1b[0m");
        frame_buffer_.append(hud_line);
        frame_buffer_.append("\x1b[K");  // Clear remainder of HUD line.
    }

    write_all(frame_buffer_.data(), frame_buffer_.size());
}

}  // namespace aphelio::render

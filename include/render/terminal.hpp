#pragma once

#include "render/framebuffer.hpp"

#include <cstddef>
#include <string>
#include <string_view>

namespace aphelio::render {

struct TerminalSize {
    std::size_t cols = 80;
    std::size_t rows = 24;
};

class TerminalRenderer {
public:
    TerminalRenderer();
    ~TerminalRenderer();

    TerminalRenderer(const TerminalRenderer&) = delete;
    TerminalRenderer& operator=(const TerminalRenderer&) = delete;

    // Enters alternate screen buffer and hides the cursor.
    void enter();
    // Restores cursor and main screen buffer (safe to call multiple times).
    void leave();

    [[nodiscard]] static TerminalSize query_size();

    // Renders the front buffer of `fb` into an internal string and flushes it once to stdout.
    void present(const Framebuffer& fb, std::string_view hud_line = {});

    // Pure helper exposed for clarity and future unit tests.
    static void append_braille_utf8(std::string& out, std::uint8_t mask);

private:
    bool active_ = false;
    std::string frame_buffer_;
};

}  // namespace aphelio::render

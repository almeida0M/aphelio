#pragma once

#include <termios.h>

namespace aphelio::render {

enum class InputAction {
    None,
    RotateLeft,
    RotateRight,
    RotateUp,
    RotateDown,
    ZoomIn,
    ZoomOut,
    ToggleAutoOrbit,
    ResetCamera,
    Quit,
};

class TerminalInput {
public:
    TerminalInput();
    ~TerminalInput();

    TerminalInput(const TerminalInput&) = delete;
    TerminalInput& operator=(const TerminalInput&) = delete;

    void enable();
    void disable();

    // Non-blocking read; returns InputAction::None if no key is pending.
    [[nodiscard]] InputAction poll();

private:
    bool enabled_ = false;
    bool is_tty_ = false;
    termios original_{};
    int original_flags_ = 0;
};

}  // namespace aphelio::render

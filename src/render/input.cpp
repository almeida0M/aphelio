#include "render/input.hpp"

#include <fcntl.h>
#include <unistd.h>

namespace aphelio::render {

TerminalInput::TerminalInput() = default;

TerminalInput::~TerminalInput() {
    disable();
}

void TerminalInput::enable() {
    if (enabled_) {
        return;
    }
    is_tty_ = ::isatty(STDIN_FILENO) == 1;
    if (!is_tty_) {
        return;
    }

    if (::tcgetattr(STDIN_FILENO, &original_) != 0) {
        is_tty_ = false;
        return;
    }

    termios raw = original_;
    raw.c_lflag &= static_cast<tcflag_t>(~(ICANON | ECHO));
    raw.c_cc[VMIN] = 0;
    raw.c_cc[VTIME] = 0;
    ::tcsetattr(STDIN_FILENO, TCSANOW, &raw);

    original_flags_ = ::fcntl(STDIN_FILENO, F_GETFL, 0);
    if (original_flags_ >= 0) {
        ::fcntl(STDIN_FILENO, F_SETFL, original_flags_ | O_NONBLOCK);
    }

    enabled_ = true;
}

void TerminalInput::disable() {
    if (!enabled_) {
        return;
    }
    if (is_tty_) {
        ::tcsetattr(STDIN_FILENO, TCSANOW, &original_);
        if (original_flags_ >= 0) {
            ::fcntl(STDIN_FILENO, F_SETFL, original_flags_);
        }
    }
    enabled_ = false;
}

InputAction TerminalInput::poll() {
    if (!enabled_) {
        return InputAction::None;
    }

    char ch = 0;
    const ssize_t n = ::read(STDIN_FILENO, &ch, 1);
    if (n <= 0) {
        return InputAction::None;
    }

    if (ch == '\x1b') {
        char seq[2] = {0, 0};
        const ssize_t n1 = ::read(STDIN_FILENO, &seq[0], 1);
        const ssize_t n2 = ::read(STDIN_FILENO, &seq[1], 1);
        if (n1 == 1 && n2 == 1 && seq[0] == '[') {
            switch (seq[1]) {
                case 'A': return InputAction::RotateUp;
                case 'B': return InputAction::RotateDown;
                case 'C': return InputAction::RotateRight;
                case 'D': return InputAction::RotateLeft;
                default:  return InputAction::None;
            }
        }
        return InputAction::Quit;
    }

    switch (ch) {
        case 'a':
        case 'A': return InputAction::RotateLeft;
        case 'd':
        case 'D': return InputAction::RotateRight;
        case 'w':
        case 'W': return InputAction::RotateUp;
        case 's':
        case 'S': return InputAction::RotateDown;
        case '+':
        case '=':
        case 'e':
        case 'E': return InputAction::ZoomIn;
        case '-':
        case '_':
        case 'q':
        case 'Q': return InputAction::ZoomOut;
        case ' ': return InputAction::ToggleAutoOrbit;
        case 'r':
        case 'R': return InputAction::ResetCamera;
        case 'x':
        case 'X': return InputAction::Quit;
        default:  return InputAction::None;
    }
}

}  // namespace aphelio::render
